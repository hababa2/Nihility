#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Texture.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Resources/Scene.hpp"
#include "Physics/Tileset.hpp"
#include "Physics/Tilemap.hpp"
#include "Rendering/Renderer.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Audio.hpp"
#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"

#include <algorithm>

Entity Editor::assetBrowserPanel{};
bool Editor::assetBrowserCollapsed = false;
bool Editor::assetBrowserDirty = true;
F32 Editor::lastAssetBrowserWidth = 0.0f;

using namespace EditorTheme;

static bool assetBrowserCreatingFolder = false;
static String assetBrowserCurrentDir{};
static Vector<std::pair<AssetEntry, Entity>> assetBrowserItemCards{};
static Vector<std::pair<String, Entity>> assetBrowserFolderTargets{};
static bool assetDragPressed = false;
static bool assetDragActive = false;
static Entity assetDragGhostPanel{};
static Vector<std::shared_ptr<Texture>> assetBrowserThumbRefs{};

static Entity assetBrowserHeader{};
static Entity assetBrowserBody{};
static Entity assetBrowserFilterBar{};
static Entity assetBrowserSearchInput{};
static Vector<std::pair<AssetType, Entity>> assetBrowserFilterButtons{};
static String assetBrowserSearchQuery{};
static AssetType assetBrowserTypeFilter = AssetType::Unknown;
static ScrollAreaEntities assetBrowserTreeScroll{};
static ScrollAreaEntities assetBrowserGridScroll{};
static F32 savedAssetTreeScrollY = 0.0f;
static F32 savedAssetGridScrollY = 0.0f;
static Vector<Editor::AssetDropTarget> assetDropTargets{};
static Vector2 assetDragStartPos{ 0.0f, 0.0f };
static AssetEntry assetDragEntry{};
static Entity assetDragGhostLabel{};


static constexpr F32 AssetHeaderH = 28.0f;
static constexpr F32 AssetFilterBarH = 28.0f;
static constexpr F32 AssetTreeW = 164.0f;

static bool ContainsCaseInsensitive(StringView haystack, StringView needle)
{
	if (needle.Empty()) { return true; }
	if (haystack.Size() < needle.Size()) { return false; }
	auto ToLow = [](char c) -> char { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
	for (U64 i = 0; i + needle.Size() <= haystack.Size(); ++i)
	{
		bool ok = true;
		for (U64 j = 0; j < needle.Size(); ++j)
		{
			if (ToLow(haystack[i + j]) != ToLow(needle[j])) { ok = false; break; }
		}
		if (ok) { return true; }
	}
	return false;
}

static AssetId gLastClickedAssetId = InvalidAssetId;
static F64 gLastClickedAssetTime = 0.0;
static Entity gHoveredDropHighlightEntity{};

static String NormalizeRelDir(StringView dir)
{
	String out(dir);
	for (U64 i = 0; i < out.Size(); ++i)
	{
		if (out[i] == '\\') { out[i] = '/'; }
	}
	while (!out.Empty() && out.Front() == '/') { out.Erase(0, 1); }
	while (!out.Empty() && out.Back() == '/') { out.Pop(); }
	if (out == ".") { out.Clear(); }
	return out;
}

static String JoinRelDir(StringView base, StringView child)
{
	String b = NormalizeRelDir(base);
	String c = NormalizeRelDir(child);
	if (b.Empty()) { return c; }
	if (c.Empty()) { return b; }
	return b + "/" + c;
}

static String ParentRelDir(StringView dir)
{
	String d = NormalizeRelDir(dir);
	U64 slash = d.FindLast('/');
	if (slash == String::Npos) { return {}; }
	return String(d.View().SubString(0, slash));
}

struct FolderTreeNode
{
	String relPath;
	String displayName;
	U32 depth = 0;
};

static void CollectFoldersRecursive(const Path& absDir, const String& relDir, U32 depth, Vector<FolderTreeNode>& outNodes)
{
	if (depth > 8u || absDir.Empty() || !FileSystem::IsDirectory(absDir)) { return; }

	Vector<DirectoryEntry> entries = FileSystem::ListDirectory(absDir);
	Vector<String> subNames;
	for (const DirectoryEntry& e : entries)
	{
		if (!e.isDirectory) { continue; }
		String name(e.path.FilenameView());
		if (name.Empty() || name.Front() == '.') { continue; }
		subNames.Push(Move(name));
	}
	std::sort(subNames.begin(), subNames.end());

	for (const String& name : subNames)
	{
		String childRel = JoinRelDir(relDir, name);
		outNodes.Push({ childRel, name, depth + 1u });
		CollectFoldersRecursive(absDir / name, childRel, depth + 1u, outNodes);
	}
}

static bool IsEntityVisibleAtPoint(Entity entity, const Vector2& pt)
{
	if (!UI::IsPointInEntity(entity, pt)) { return false; }
	// Ensure ancestor scroll viewports also contain the point so clipped items aren't matched
	Entity cur = entity;
	for (U32 guard = 0; guard < 16u && cur.Valid() && Registry::IsAlive(cur.Id()); ++guard)
	{
		if (!Registry::HasComponent<UIHierarchy>(cur.Id())) { break; }
		Entity parent = Registry::GetComponent<UIHierarchy>(cur.Id()).parent;
		if (!parent.Valid() || !Registry::IsAlive(parent.Id())) { break; }
		if (Registry::HasComponent<UIScrollArea>(parent.Id()))
		{
			if (!UI::IsPointInEntity(parent, pt)) { return false; }
		}
		cur = parent;
	}
	return true;
}

void Editor::ClearAssetDropTargets()
{
	assetDropTargets.Clear();
	gHoveredDropHighlightEntity = {};
}

void Editor::RegisterAssetDropTarget(Entity targetEntity, AssetType acceptedType, Function<void(const AssetEntry&)> onDrop)
{
	if (!targetEntity.Valid() || !onDrop) { return; }
	assetDropTargets.Push({ targetEntity, acceptedType, Move(onDrop) });
}

bool Editor::IsAssetDragActive()
{
	return assetDragActive;
}

void Editor::ResetAssetBrowserState(bool clearUIOnly)
{
	assetBrowserThumbRefs.Clear();
	assetBrowserItemCards.Clear();
	assetBrowserFolderTargets.Clear();
	ClearAssetDropTargets();
	if (!clearUIOnly)
	{
		assetDragPressed = false;
		assetDragActive = false;
		if (assetDragGhostPanel.Valid() && Registry::IsAlive(assetDragGhostPanel.Id()))
		{
			UI::SetHidden(assetDragGhostPanel, true);
		}
		assetBrowserCurrentDir.Clear();
		assetBrowserCreatingFolder = false;
		assetBrowserDirty = true;
	}
}

void Editor::BuildAssetBrowser()
{
	assetBrowserPanel = UI::CreatePanel({ { 224_px, 400_px }, { 600_px, 216_px } }, Surface, editorRoot);
	UI::SetBorder(assetBrowserPanel, 1.0f, BorderSubtle, 0.0f);

	assetBrowserHeader = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, AssetHeaderH } }, SurfaceAlt, assetBrowserPanel);
	UI::SetBorder(assetBrowserHeader, 1.0f, BorderSubtle, 0.0f);

	assetBrowserBody = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(AssetHeaderH), 0_px, 0_px, 0_px },
		assetBrowserPanel
	);

	// Left folder tree pane
	Entity treePane = UI::CreatePanel(
		{ { 0_px, 0_px }, { AssetTreeW, 100_ph } },
		{ 0.105f, 0.115f, 0.135f, 1.0f },
		assetBrowserBody
	);
	UI::SetBorder(treePane, 1.0f, BorderSubtle, 0.0f);
	assetBrowserTreeScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, treePane, true);

	// Right asset grid pane
	Entity gridPane = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 0_px, 0_px, 0_px, UIValue(AssetTreeW) },
		assetBrowserBody
	);

	// Persistent search & type-filter toolbar (never destroyed while typing)
	assetBrowserFilterBar = UI::CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, AssetFilterBarH } },
		{ 0.12f, 0.125f, 0.15f, 1.0f },
		gridPane
	);
	UI::SetBorder(assetBrowserFilterBar, 1.0f, BorderSubtle, 0.0f);

	assetBrowserSearchInput = UI::CreateTextInput(
		{ { 6_px, 3_px }, { 170_px, 22_px } },
		[](const String& txt) {
			assetBrowserSearchQuery = txt;
			savedAssetGridScrollY = 0.0f;
			assetBrowserDirty = true;
		},
		{}, assetBrowserFilterBar, true
	);
	UI::SetTextInputText(assetBrowserSearchInput, "", "Search assets...");

	UI::CreateButton(
		{ { 180_px, 3_px }, { 22_px, 22_px } },
		"x",
		[]() {
		assetBrowserSearchQuery.Clear();
		assetBrowserTypeFilter = AssetType::Unknown;
		if (assetBrowserSearchInput.Valid() && Registry::IsAlive(assetBrowserSearchInput.Id()))
		{
			UI::SetTextInputText(assetBrowserSearchInput, "");
		}
		savedAssetGridScrollY = 0.0f;
		assetBrowserDirty = true;
	},
		ButtonIdle,
		assetBrowserFilterBar,
		true,
		true
	);

	struct FilterDef { AssetType type; F32 width; };
	constexpr FilterDef kFilters[] = {
		{ AssetType::Unknown,   32.0f },
		{ AssetType::Texture,   34.0f },
		{ AssetType::Audio,     34.0f },
		{ AssetType::Scene,     34.0f },
		{ AssetType::Prefab,    34.0f },
		{ AssetType::Tileset,   34.0f },
		{ AssetType::Animation, 36.0f },
		{ AssetType::Shader,    34.0f },
		{ AssetType::UILayout,  28.0f },
	};

	assetBrowserFilterButtons.Clear();
	F32 fx = 210.0f;
	for (U32 fi = 0; fi < CountOf32(kFilters); ++fi)
	{
		const FilterDef f = kFilters[fi];
		const AssetType filterType = f.type;
		Button fb = UI::CreateButton(
			{ { fx, 3_px }, { UIValue(f.width), 22_px } },
			AssetRegistry::GetTypeInfo(filterType).filterLabel,
			[filterType]() {
				assetBrowserTypeFilter = (assetBrowserTypeFilter == filterType && filterType != AssetType::Unknown)
					? AssetType::Unknown
					: filterType;
				savedAssetGridScrollY = 0.0f;
				assetBrowserDirty = true;
			},
			(filterType == assetBrowserTypeFilter) ? ButtonActive : ButtonIdle,
			assetBrowserFilterBar, true, true
		);
		assetBrowserFilterButtons.Push({ filterType, fb.entity });
		fx += f.width + 4.0f;
	}

	assetBrowserGridScroll = UI::CreateScrollArea(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(AssetFilterBarH), 0_px, 0_px, 0_px },
		gridPane, true
	);

	// Floating drag ghost pill (follows cursor during asset drag)
	assetDragGhostPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 184_px, 28_px } },
		{ 0.14f, 0.24f, 0.36f, 0.94f },
		editorRoot
	);
	UI::SetBorder(assetDragGhostPanel, 1.5f, AccentBlue, 5.0f);
	assetDragGhostPanel.AddComponent<UIIgnoreHitTest>();
	assetDragGhostPanel.AddComponent<UIHidden>();

	assetDragGhostLabel = UI::CreateText(
		{ { 8_px, 0_px }, { 168_px, 28_px } },
		"", 12_px, false, true, TextPrimary, assetDragGhostPanel
	);
	assetDragGhostLabel.GetComponent<UIText>().verticalCenter = true;
	assetDragGhostLabel.AddComponent<UIIgnoreHitTest>();
}

void Editor::RebuildAssetBrowser()
{
	assetBrowserDirty = false;
	assetBrowserItemCards.Clear();
	assetBrowserFolderTargets.Clear();
	assetBrowserThumbRefs.Clear();

	if (!assetBrowserHeader.Valid() || !Registry::IsAlive(assetBrowserHeader.Id())) { return; }

	EditorUI::SaveScrollOffset(assetBrowserTreeScroll.viewport, savedAssetTreeScrollY);
	EditorUI::SaveScrollOffset(assetBrowserGridScroll.viewport, savedAssetGridScrollY);

	UI::DestroyChildren(assetBrowserHeader);
	UI::DestroyChildren(assetBrowserTreeScroll.content);
	UI::DestroyChildren(assetBrowserGridScroll.content);

	// ---- Header Bar ----
	UI::CreateButton(
		{ { 4_px, 3_px }, { 78_px, 22_px } },
		assetBrowserCollapsed ? "> Assets" : "v Assets",
		[]() {
		assetBrowserCollapsed = !assetBrowserCollapsed;
		UI::SetHidden(assetBrowserBody, assetBrowserCollapsed);
		UpdateResponsiveLayout(true);
		assetBrowserDirty = true;
	},
		ButtonIdle,
		assetBrowserHeader,
		true,
		true
	);

	if (!ProjectManager::HasActiveProject())
	{
		UI::MarkNoSerialization(assetBrowserPanel, true);
		return;
	}

	assetBrowserCurrentDir = NormalizeRelDir(assetBrowserCurrentDir);
	const Path assetsRoot = FileIO::ResolvePath("assets://");
	Path currentAbsDir = assetBrowserCurrentDir.Empty() ? assetsRoot : (assetsRoot / assetBrowserCurrentDir);
	if (!FileSystem::IsDirectory(currentAbsDir))
	{
		assetBrowserCurrentDir.Clear();
		currentAbsDir = assetsRoot;
	}

	// Breadcrumb trail in header
	F32 bx = 88.0f;
	{
		UI::CreateButton(
			{ { bx, 3_px }, { 52_px, 22_px } },
			"Assets",
			[]() {
			assetBrowserCurrentDir.Clear();
			assetBrowserCreatingFolder = false;
			savedAssetGridScrollY = 0.0f;
			assetBrowserDirty = true;
		},
			assetBrowserCurrentDir.Empty() ? ButtonActive : ButtonIdle,
			assetBrowserHeader,
			true,
			true
		);
		bx += 56.0f;

		if (!assetBrowserCurrentDir.Empty())
		{
			String accum;
			U64 start = 0;
			while (start <= assetBrowserCurrentDir.Size())
			{
				U64 slash = assetBrowserCurrentDir.Find('/', start);
				StringView seg = (slash == String::Npos)
					? assetBrowserCurrentDir.View().SubString(start)
					: assetBrowserCurrentDir.View().SubString(start, slash - start);
				if (!seg.Empty())
				{
					Entity sep = UI::CreateText({ { bx, 3_px }, { 10_px, 22_px } }, "/", 12_px, false, true, TextMuted, assetBrowserHeader);
					sep.GetComponent<UIText>().verticalCenter = true;
					sep.AddComponent<UIIgnoreHitTest>();
					bx += 12.0f;

					accum = accum.Empty() ? String(seg) : (accum + "/" + String(seg));
					const F32 segW = Math::Clamp(static_cast<F32>(seg.Size()) * 7.5f + 16.0f, 44.0f, 130.0f);
					const bool isLast = (slash == String::Npos);
					String targetDir = accum;
					UI::CreateButton(
						{ { bx, 3_px }, { segW, 22_px } },
						String(seg),
						[targetDir]() {
							assetBrowserCurrentDir = targetDir;
							assetBrowserCreatingFolder = false;
							savedAssetGridScrollY = 0.0f;
							assetBrowserDirty = true;
						},
						isLast ? ButtonActive : ButtonIdle,
						assetBrowserHeader, true, true
					);
					bx += segW + 4.0f;
				}
				if (slash == String::Npos) { break; }
				start = slash + 1;
			}
		}
	}

	// Right-aligned header action buttons
	if (!assetBrowserCollapsed)
	{
		UI::CreateButton(
			{ { -74_px, 3_px }, { 68_px, 22_px }, { 1.0f, 0.0f } },
			"Refresh",
			[]() {
			AssetRegistry::Refresh();
			assetBrowserDirty = true;
			paletteDirty = true;
		},
			ButtonIdle,
			assetBrowserHeader,
			true,
			true
		);

		UI::CreateButton(
			{ { -142_px, 3_px }, { 64_px, 22_px }, { 1.0f, 0.0f } },
			"Import",
			[]() {
			if (!ProjectManager::HasActiveProject()) { return; }
			Vector<Path> files = Platform::OpenAssetFilesDialog();
			if (files.Empty()) { return; }
			stagedImports.Clear();
			// Strip leading top-level type folder if user is inside e.g. textures/enemies -> subFolder = enemies
			String sub = assetBrowserCurrentDir;
			U64 slash = sub.Find('/');
			if (slash != String::Npos)
			{
				StringView head = sub.View().SubString(0, slash);
				if (head == "textures" || head == "audio" || head == "fonts" || head == "tilemaps" || head == "tilesets" || head == "scenes")
				{
					sub = String(sub.View().SubString(slash + 1));
				}
			}
			else if (sub == "textures" || sub == "audio" || sub == "fonts" || sub == "tilemaps" || sub == "tilesets" || sub == "scenes")
			{
				sub.Clear();
			}

			for (const Path& p : files)
			{
				StageImportPath(p, sub);
			}
			if (!stagedImports.Empty())
			{
				OpenImportModal();
			}
		},
			ButtonIdle,
			assetBrowserHeader,
			true,
			true
		);

		UI::CreateButton(
			{ { -222_px, 3_px }, { 76_px, 22_px }, { 1.0f, 0.0f } },
			"+ Folder",
			[]() {
			assetBrowserCreatingFolder = !assetBrowserCreatingFolder;
			assetBrowserDirty = true;
		},
			assetBrowserCreatingFolder ? ButtonActive : PlayActive,
			assetBrowserHeader,
			true,
			true
		);

		if (!assetBrowserCurrentDir.Empty())
		{
			UI::CreateButton(
				{ { -258_px, 3_px }, { 32_px, 22_px }, { 1.0f, 0.0f } },
				"..",
				[]() {
				assetBrowserCurrentDir = ParentRelDir(assetBrowserCurrentDir);
				assetBrowserCreatingFolder = false;
				savedAssetGridScrollY = 0.0f;
				assetBrowserDirty = true;
			},
				ButtonIdle,
				assetBrowserHeader,
				true,
				true
			);
		}
	}

	UI::SetHidden(assetBrowserBody, assetBrowserCollapsed);
	if (assetBrowserCollapsed)
	{
		UI::MarkNoSerialization(assetBrowserPanel, true);
		return;
	}

	// ---- Left Folder Tree ----
	Vector<FolderTreeNode> treeNodes;
	treeNodes.Push({ String{}, String("Assets"), 0u });
	CollectFoldersRecursive(assetsRoot, String{}, 0u, treeNodes);

	F32 ty = 4.0f;
	for (U32 i = 0; i < static_cast<U32>(treeNodes.Size()); ++i)
	{
		const FolderTreeNode& node = treeNodes[i];
		const bool selected = (node.relPath == assetBrowserCurrentDir);
		const F32 indent = static_cast<F32>(node.depth) * 12.0f;
		const F32 rowW = Math::Max(60.0f, AssetTreeW - 22.0f - indent);

		String targetRel = node.relPath;
		Button fBtn = UI::CreateButton(
			{ { 4.0f + indent, ty }, { rowW, 22_px } },
			node.displayName,
			[targetRel]() {
				assetBrowserCurrentDir = targetRel;
				assetBrowserCreatingFolder = false;
				savedAssetGridScrollY = 0.0f;
				assetBrowserDirty = true;
			},
			selected ? ButtonActive : Color{ 0.14f, 0.15f, 0.18f, 1.0f },
			assetBrowserTreeScroll.content, true, true
		);

		assetBrowserFolderTargets.Push({ node.relPath, fBtn.entity });
		ty += 24.0f;
	}

	// ---- Right Asset Grid ----
	F32 gridW = Math::Max(200.0f, lastAssetBrowserWidth - AssetTreeW - 22.0f);
	F32 gy = 6.0f;

	// Inline "+ Folder" creation strip
	if (assetBrowserCreatingFolder)
	{
		Entity bar = UI::CreatePanel({ { 6_px, gy }, { gridW - 12.0f, 34_px } }, SurfaceAlt, assetBrowserGridScroll.content);
		UI::SetBorder(bar, 1.0f, AccentBlue, 4.0f);

		const F32 inputW = Math::Max(80.0f, gridW - 166.0f);
		auto ConfirmCreateFolder = [](const String& folderName) {
			if (!EditorUI::IsValidFileName(folderName))
			{
				SetStatusToast("Invalid folder name.", true);
				return;
			}
			String newRel = JoinRelDir(assetBrowserCurrentDir, folderName);
			Path newAbs = FileIO::ResolvePath("assets://") / newRel;
			if (FileSystem::CreateDirectories(newAbs))
			{
				SetStatusToast("Created folder '" + newRel + "'.");
				assetBrowserCreatingFolder = false;
				assetBrowserDirty = true;
			}
			else
			{
				SetStatusToast("Failed to create folder.", true);
			}
		};
		Entity nameInput = UI::CreateTextInput({ { 6_px, 4_px }, { inputW, 26_px } }, {}, ConfirmCreateFolder, bar, true);
		UI::SetTextInputText(nameInput, "", "New folder name...");

		UI::CreateButton({ { inputW + 12.0f, 4_px }, { 64_px, 26_px } }, "Create", [nameInput, ConfirmCreateFolder]() {
			if (!Registry::IsAlive(nameInput.Id())) { return; }
			ConfirmCreateFolder(Registry::GetComponent<UITextInput>(nameInput.Id()).text);
		}, PlayActive, bar, true, true);

		UI::CreateButton(
			{ { inputW + 80.0f, 4_px }, { 58_px, 26_px } },
			"Cancel",
			[]() {
			assetBrowserCreatingFolder = false;
			assetBrowserDirty = true;
		},
			ButtonIdle,
			bar,
			true,
			true
		);

		gy += 40.0f;
	}

	// Update filter chip highlight visuals
	for (U32 fi = 0; fi < static_cast<U32>(assetBrowserFilterButtons.Size()); ++fi)
	{
		const bool active = (assetBrowserFilterButtons[fi].first == assetBrowserTypeFilter);
		UI::SetButtonColor(assetBrowserFilterButtons[fi].second, active ? ButtonActive : ButtonIdle);
	}

	// Collect subdirectories and files (recursive when searching or type-filtering!)
	const bool isFiltering = !assetBrowserSearchQuery.Empty() || (assetBrowserTypeFilter != AssetType::Unknown);
	Vector<String> subFolders;
	Vector<AssetEntry> files;
	if (FileSystem::IsDirectory(currentAbsDir))
	{
		if (isFiltering)
		{
			for (const DirectoryEntry& de : FileSystem::WalkDirectory(currentAbsDir))
			{
				if (!de.isRegularFile) { continue; }
				String fname(de.path.FilenameView());
				if (fname.Empty() || fname.Front() == '.') { continue; }
				Path relToRoot = FileSystem::Relative(de.path, assetsRoot);
				String relFile = NormalizeRelDir(relToRoot.GenericString());
				if (!ContainsCaseInsensitive(relFile.View(), assetBrowserSearchQuery.View())) { continue; }

				String vpath = "assets://" + relFile;
				AssetId id = AssetRegistry::GetIdFromPath(vpath);
				AssetEntry entry{};
				if (id != InvalidAssetId && AssetRegistry::TryGet(id, entry))
				{
					if (assetBrowserTypeFilter != AssetType::Unknown && entry.type != assetBrowserTypeFilter) { continue; }
					files.Push(Move(entry));
				}
				else
				{
					entry.id = id;
					entry.type = AssetRegistry::ClassifyExtension(de.path.ExtensionView());
					if (assetBrowserTypeFilter != AssetType::Unknown && entry.type != assetBrowserTypeFilter) { continue; }
					entry.assetKey = relFile;
					entry.virtualPath = vpath;
					files.Push(Move(entry));
				}
			}
		}
		else
		{
			for (const DirectoryEntry& de : FileSystem::ListDirectory(currentAbsDir))
			{
				String fname(de.path.FilenameView());
				if (fname.Empty() || fname.Front() == '.') { continue; }
				if (de.isDirectory)
				{
					subFolders.Push(Move(fname));
				}
				else if (de.isRegularFile)
				{
					String relFile = JoinRelDir(assetBrowserCurrentDir, fname);
					String vpath = "assets://" + relFile;
					AssetId id = AssetRegistry::GetIdFromPath(vpath);
					AssetEntry entry{};
					if (id != InvalidAssetId && AssetRegistry::TryGet(id, entry))
					{
						files.Push(Move(entry));
					}
					else
					{
						entry.id = id;
						entry.type = AssetRegistry::ClassifyExtension(de.path.ExtensionView());
						entry.assetKey = relFile;
						entry.virtualPath = vpath;
						files.Push(Move(entry));
					}
				}
			}
		}
	}

	std::sort(subFolders.begin(), subFolders.end());
	std::sort(files.begin(), files.end(), [](const AssetEntry& a, const AssetEntry& b) {
		if (a.type != b.type) { return static_cast<U8>(a.type) < static_cast<U8>(b.type); }
		return a.assetKey < b.assetKey;
	});

	constexpr F32 CardW = 92.0f;
	constexpr F32 CardH = 82.0f;
	constexpr F32 Gap = 6.0f;
	const U32 cols = Math::Max(1u, static_cast<U32>((gridW - 12.0f + Gap) / (CardW + Gap)));

	U32 cellIdx = 0;

	// Folder cards first
	for (U32 fi = 0; fi < static_cast<U32>(subFolders.Size()); ++fi)
	{
		const String& fname = subFolders[fi];
		const String childRel = JoinRelDir(assetBrowserCurrentDir, fname);
		const U32 col = cellIdx % cols;
		const U32 row = cellIdx / cols;
		++cellIdx;

		const F32 cx = 6.0f + static_cast<F32>(col) * (CardW + Gap);
		const F32 cy = gy + static_cast<F32>(row) * (CardH + Gap);

		Button card = UI::CreateButton(
			{ { cx, cy }, { CardW, CardH } },
			"",
			[childRel]() {
			assetBrowserCurrentDir = childRel;
			assetBrowserCreatingFolder = false;
			savedAssetGridScrollY = 0.0f;
			assetBrowserDirty = true;
		},
			{ 0.16f, 0.17f, 0.20f, 1.0f },
			assetBrowserGridScroll.content,
			true,
			true
		);
		UI::SetBorder(card.entity, 1.0f, { 0.72f, 0.56f, 0.22f, 0.85f }, 5.0f);

		Entity badge = UI::CreatePanel({ { 22_px, 10_px }, { 48_px, 34_px } }, { 0.76f, 0.58f, 0.20f, 0.90f }, card.entity);
		UI::SetBorder(badge, 1.0f, { 0.94f, 0.78f, 0.36f, 1.0f }, 4.0f);
		badge.AddComponent<UIIgnoreHitTest>();

		Entity badgeTxt = UI::CreateText({ { 0_px, 0_px }, { 48_px, 34_px } }, "DIR", 12_px, false, true, { 0.08f, 0.08f, 0.10f, 1.0f }, badge);
		badgeTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
		badgeTxt.GetComponent<UIText>().verticalCenter = true;
		badgeTxt.AddComponent<UIIgnoreHitTest>();

		Entity lbl = UI::CreateText({ { 4_px, 50_px }, { CardW - 8.0f, 28_px } }, fname, 11_px, true, true, TextPrimary, card.entity);
		lbl.GetComponent<UIText>().alignment = TextAlignment::Center;
		lbl.AddComponent<UIIgnoreHitTest>();

		assetBrowserFolderTargets.Push({ childRel, card.entity });
	}

	// Asset cards
	for (U32 ai = 0; ai < static_cast<U32>(files.Size()); ++ai)
	{
		const AssetEntry& entry = files[ai];
		const U32 col = cellIdx % cols;
		const U32 row = cellIdx / cols;
		++cellIdx;

		const F32 cx = 6.0f + static_cast<F32>(col) * (CardW + Gap);
		const F32 cy = gy + static_cast<F32>(row) * (CardH + Gap);

		const AssetTypeInfo& typeInfo = AssetRegistry::GetTypeInfo(entry.type);
		const Color typeCol = typeInfo.accentColor;
		const String stem(Path(entry.assetKey.View()).StemView());

		AssetEntry entryCopy = entry;
		Button card = UI::CreateButton(
			{ { cx, cy }, { CardW, CardH } },
			"",
			[entryCopy]() {
				if (assetDragActive) { return; }
				const F64 now = Time::AbsoluteTime();
				const bool isDoubleClick = (entryCopy.id != InvalidAssetId && entryCopy.id == gLastClickedAssetId && (now - gLastClickedAssetTime) < 0.35);
				gLastClickedAssetId = entryCopy.id;
				gLastClickedAssetTime = now;

				if (entryCopy.type == AssetType::Texture)
				{
					std::shared_ptr<Texture> tex = Resources::Load<Texture>(entryCopy.id);
					if (tex)
					{
						activeTilesetId = InvalidAssetId;
						visualBrushMode = VisualBrushMode::SingleTexture;
						selectedTextureId = tex->Id();
						paletteDirty = true;
					}
				}

				if (isDoubleClick)
				{
					switch (entryCopy.type)
					{
					case AssetType::Scene:
						OpenScene(entryCopy.virtualPath);
						break;
					case AssetType::Prefab:
						OpenPrefabEditor(false, entryCopy.id);
						break;
					case AssetType::Tileset:
						activeTilesetId = entryCopy.id;
						OpenTilesetEditor(false);
						break;
					case AssetType::Animation:
						OpenAnimatorEditor(false, entryCopy.id);
						break;
					case AssetType::UILayout:
						OpenUIEditor(false, entryCopy.virtualPath);
						break;
					case AssetType::Audio:
					{
						std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(entryCopy.id);
						if (clip) { Audio::Play(clip); }
						break;
					}
					default:
						break;
					}
				}
			},
			SurfaceAlt, assetBrowserGridScroll.content, true, true
		);
		UI::SetBorder(card.entity, 1.0f, BorderSubtle, 5.0f);

		if (entry.type == AssetType::Texture && entry.id != InvalidAssetId)
		{
			std::shared_ptr<Texture> tex = Resources::Load<Texture>(entry.id);
			if (tex) { assetBrowserThumbRefs.Push(tex); }

			Entity thumb = UI::CreatePanel({ { 22_px, 6_px }, { 48_px, 44_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, card.entity);
			UI::SetBorder(thumb, 1.0f, BorderSubtle, 3.0f);
			Registry::GetComponent<UIPanel>(thumb.Id()).SetTexture(entry.id);
			thumb.AddComponent<UIIgnoreHitTest>();
		}
		else
		{
			Entity badge = UI::CreatePanel({ { 22_px, 10_px }, { 48_px, 34_px } }, typeCol, card.entity);
			UI::SetBorder(badge, 1.0f, { 1.0f, 1.0f, 1.0f, 0.25f }, 4.0f);
			badge.AddComponent<UIIgnoreHitTest>();

			Entity badgeTxt = UI::CreateText({ { 0_px, 0_px }, { 48_px, 34_px } }, typeInfo.badge, 12_px, false, true, { 0.06f, 0.06f, 0.08f, 1.0f }, badge);
			badgeTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
			badgeTxt.GetComponent<UIText>().verticalCenter = true;
			badgeTxt.AddComponent<UIIgnoreHitTest>();
		}

		Entity lbl = UI::CreateText({ { 4_px, 52_px }, { CardW - 8.0f, 26_px } }, stem, 11_px, true, true, TextPrimary, card.entity);
		lbl.GetComponent<UIText>().alignment = TextAlignment::Center;
		lbl.AddComponent<UIIgnoreHitTest>();

		assetBrowserItemCards.Push({ entry, card.entity });
	}

	if (cellIdx == 0)
	{
		Entity empty = UI::CreateText(
			{ { 12_px, gy + 8.0f }, { gridW - 24.0f, 24_px } },
			"Empty folder. Click '+ Folder' to organize or 'Import' to add assets.",
			12_px, false, true, TextMuted, assetBrowserGridScroll.content
		);
		empty.AddComponent<UIIgnoreHitTest>();
	}
	else
	{
		const U32 totalRows = (cellIdx + cols - 1u) / cols;
		const F32 endY = gy + static_cast<F32>(totalRows) * (CardH + Gap) + 6.0f;
		UI::CreateContainer({ { 6_px, endY }, { 10_px, 6_px } }, assetBrowserGridScroll.content).AddComponent<UIIgnoreHitTest>();
	}

	EditorUI::RestoreScrollOffset(assetBrowserTreeScroll.viewport, savedAssetTreeScrollY);
	EditorUI::RestoreScrollOffset(assetBrowserGridScroll.viewport, savedAssetGridScrollY);

	UI::MarkNoSerialization(assetBrowserPanel, true);
}

void Editor::UpdateAssetBrowserDragDrop()
{
	if (!ProjectManager::HasActiveProject() || SceneManager::CurrentState() != EngineState::Editor)
	{
		assetDragPressed = false;
		assetDragActive = false;
		UI::SetHidden(assetDragGhostPanel, true);
		return;
	}

	const Vector2 mouse = Input::MousePosition();

	// 1. Detect initial press on an asset card
	if (!assetDragPressed && !assetDragActive && !assetBrowserCollapsed && Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		if (UI::IsPointInEntity(assetBrowserGridScroll.viewport, mouse))
		{
			for (const auto& pair : assetBrowserItemCards)
			{
				if (UI::IsPointInEntity(pair.second, mouse))
				{
					assetDragPressed = true;
					assetDragStartPos = mouse;
					assetDragEntry = pair.first;
					break;
				}
			}
		}
	}

	if (!assetDragPressed && !assetDragActive) { return; }

	// Cancel drag on Escape or Right Mouse
	if (Input::OnButtonDown(ButtonCode::Escape) || Input::OnButtonDown(ButtonCode::RightMouse))
	{
		assetDragPressed = false;
		assetDragActive = false;
		UI::SetHidden(assetDragGhostPanel, true);
		if (gHoveredDropHighlightEntity.Valid() && Registry::IsAlive(gHoveredDropHighlightEntity.Id()))
		{
			UI::SetBorder(gHoveredDropHighlightEntity, 1.0f, BorderSubtle, 4.0f);
		}
		gHoveredDropHighlightEntity = {};
		return;
	}

	// 2. Activate drag once mouse moves > 5px
	if (assetDragPressed && !assetDragActive && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		const Vector2 d = mouse - assetDragStartPos;
		if (d.x * d.x + d.y * d.y >= 25.0f)
		{
			assetDragActive = true;
			UI::SetHidden(assetDragGhostPanel, false);
			UI::BringWindowToFront(assetDragGhostPanel.Id());
			if (Registry::IsAlive(assetDragGhostLabel.Id()))
			{
				String stem(Path(assetDragEntry.assetKey.View()).StemView());
				Registry::GetComponent<UIText>(assetDragGhostLabel.Id()).text =
					String(FORMAT, "[", AssetRegistry::GetTypeInfo(assetDragEntry.type).badge, "] ", stem);
			}
		}
	}

	// 3. While dragging, update ghost position and highlight compatible drop targets
	if (assetDragActive && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		UI::SetRectPixels(assetDragGhostPanel, mouse.x + 14.0f, mouse.y + 10.0f, 184.0f, 28.0f);

		Entity newHighlight{};
		bool overValidTarget = false;

		for (const AssetDropTarget& target : assetDropTargets)
		{
			if (target.acceptedType == assetDragEntry.type && IsEntityVisibleAtPoint(target.targetEntity, mouse))
			{
				newHighlight = target.targetEntity;
				overValidTarget = true;
				break;
			}
		}

		if (!overValidTarget)
		{
			for (const auto& folder : assetBrowserFolderTargets)
			{
				if (IsEntityVisibleAtPoint(folder.second, mouse))
				{
					overValidTarget = true;
					break;
				}
			}
		}

		if (!overValidTarget && UI::IsPointInEntity(viewportPanel, mouse))
		{
			if (assetDragEntry.type == AssetType::UILayout)
			{
				overValidTarget = true;
			}
			else if (!isPreviewViewport &&
				(assetDragEntry.type == AssetType::Texture ||
				assetDragEntry.type == AssetType::Audio ||
				assetDragEntry.type == AssetType::Prefab ||
				assetDragEntry.type == AssetType::Scene))
			{
				overValidTarget = true;
			}
		}

		if (gHoveredDropHighlightEntity.Id() != newHighlight.Id())
		{
			if (gHoveredDropHighlightEntity.Valid() && Registry::IsAlive(gHoveredDropHighlightEntity.Id()))
			{
				UI::SetBorder(gHoveredDropHighlightEntity, 1.0f, BorderSubtle, 4.0f);
			}
			gHoveredDropHighlightEntity = newHighlight;
			if (gHoveredDropHighlightEntity.Valid() && Registry::IsAlive(gHoveredDropHighlightEntity.Id()))
			{
				UI::SetBorder(gHoveredDropHighlightEntity, 2.0f, { 0.30f, 0.90f, 0.56f, 1.0f }, 4.0f);
			}
		}

		UI::SetBorder(
			assetDragGhostPanel,
			1.5f,
			overValidTarget ? Color{ 0.30f, 0.92f, 0.56f, 1.0f } : AccentBlue,
			5.0f
		);
		return;
	}

	// 4. Mouse released: resolve drop
	if (!Input::ButtonDown(ButtonCode::LeftMouse))
	{
		const bool wasDragging = assetDragActive;
		const AssetEntry dropped = assetDragEntry;
		assetDragPressed = false;
		assetDragActive = false;
		UI::SetHidden(assetDragGhostPanel, true);

		if (gHoveredDropHighlightEntity.Valid() && Registry::IsAlive(gHoveredDropHighlightEntity.Id()))
		{
			UI::SetBorder(gHoveredDropHighlightEntity, 1.0f, BorderSubtle, 4.0f);
		}
		gHoveredDropHighlightEntity = {};

		if (!wasDragging) { return; }

		// A. Drop onto an Inspector / Prefab Editor asset field
		for (const AssetDropTarget& target : assetDropTargets)
		{
			if (target.acceptedType == dropped.type && IsEntityVisibleAtPoint(target.targetEntity, mouse))
			{
				if (target.onDrop)
				{
					target.onDrop(dropped);
					String stem(Path(dropped.assetKey.View()).StemView());
					SetStatusToast("Assigned '" + stem + "'.", false, 3.0);
				}
				return;
			}
		}

		// B. Drop onto a folder in the Asset Browser (moves the asset file)
		for (const auto& folder : assetBrowserFolderTargets)
		{
			if (IsEntityVisibleAtPoint(folder.second, mouse))
			{
				Path srcAbs = FileIO::ResolvePath(dropped.virtualPath);
				if (!srcAbs.Empty() && FileSystem::IsFile(srcAbs))
				{
					String fname(srcAbs.FilenameView());
					String dstRel = JoinRelDir(folder.first, fname);
					Path dstAbs = FileIO::ResolvePath("assets://") / dstRel;
					if (dstAbs != srcAbs)
					{
						if (dstAbs.HasParentPath()) { FileSystem::CreateDirectories(dstAbs.ParentPath()); }
						if (FileSystem::Rename(srcAbs, dstAbs))
						{
							AssetRegistry::Refresh();
							assetBrowserDirty = true;
							paletteDirty = true;
							SetStatusToast("Moved '" + fname + "' -> " + (folder.first.Empty() ? String("Assets") : folder.first));
						}
						else
						{
							SetStatusToast("Failed to move '" + fname + "'.", true);
						}
					}
				}
				return;
			}
		}

		// C. Drop onto the Editor / Preview Viewport
		if (dropped.type == AssetType::UILayout && UI::IsPointInEntity(viewportPanel, mouse))
		{
			const String stem(Path(dropped.assetKey.View()).StemView());
			BeginEntityTransaction("Drop UI Layout");
			Entity e = Registry::CreateEntity();
			e.AddComponent<EntityName>().name = stem;
			UILayoutComponent& uiComp = e.AddComponent<UILayoutComponent>();
			uiComp.layoutId = dropped.id;
			uiComp.layoutPath = dropped.virtualPath;
			uiComp.visible = true;
			uiComp.loadInEditor = true;
			SelectSingleEntity(e.Id());
			EndEntityTransaction();
			SelectTool(EditorTool::Entity);
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			SetStatusToast("Added UI Layout '" + stem + "' to scene.");
			return;
		}

		Vector2 vpPos{}, vpSize{};
		if (!isPreviewViewport && GetViewportRect(vpPos, vpSize) && UI::IsPointInEntity(viewportPanel, mouse))
		{
			Vector4 area = Renderer::RenderArea();
			if (area.z > 0.0f && area.w > 0.0f && cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
			{
				const Transform2D& camTrans = Registry::GetTransform(cameraEntity.Id());
				const F32 camZoom = Math::Max(0.05f, camTrans.scale.x);
				const Vector2 logicalPos = ((mouse - vpPos - Vector2{ area.x, area.y }) / Vector2{ area.z, area.w }) * Vector2{ 1920.0f, 1080.0f };
				const Vector2 snappedCamPos = Renderer::GetSnappedCameraPosition(camTrans.position, camZoom);
				const Vector2 worldPos = (logicalPos / camZoom) + snappedCamPos;

				const String stem(Path(dropped.assetKey.View()).StemView());

				// Helper to find an entity under the cursor
				auto FindHoveredEntity = [&]() -> U32
				{
					Vector<U32> ents = GetWorldSceneEntities();
					const F32 unitPx = Tilemap::UnitSize();
					for (I64 i = static_cast<I64>(ents.Size()) - 1; i >= 0; --i)
					{
						U32 id = ents[static_cast<U64>(i)];
						const Transform2D t = Registry::GetWorldTransform(id);
						const Vector2 half = Math::Max(Math::Abs(t.scale) * unitPx * 0.5f, Vector2(12.0f / camZoom));
						if (Math::Abs(worldPos.x - t.position.x) <= half.x &&
							Math::Abs(worldPos.y - t.position.y) <= half.y)
						{
							return id;
						}
					}
					return U32_MAX;
				};

				if (dropped.type == AssetType::Texture && dropped.id != InvalidAssetId)
				{
					Resources::Load<Texture>(dropped.id);
					U32 hitEnt = FindHoveredEntity();
					if (hitEnt != U32_MAX && Registry::HasComponent<SpriteComponent>(hitEnt))
					{
						BeginEntityTransaction("Assign Sprite Texture");
						Registry::GetComponent<SpriteComponent>(hitEnt).textureId = dropped.id;
						selectedEntityId = hitEnt;
						EndEntityTransaction();
						entityPaletteDirty = true;
						SetStatusToast("Assigned texture '" + stem + "' to entity.");
					}
					else
					{
						BeginEntityTransaction("Drop Sprite");
						Entity e = Registry::CreateEntity(worldPos);
						e.AddComponent<EntityName>().name = stem;
						SpriteComponent& spr = e.AddComponent<SpriteComponent>();
						spr.textureId = dropped.id;
						selectedEntityId = e.Id();
						EndEntityTransaction();
						SelectTool(EditorTool::Entity);
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						SetStatusToast("Created Sprite '" + stem + "'.");
					}
				}
				else if (dropped.type == AssetType::Audio && dropped.id != InvalidAssetId)
				{
					Resources::Load<AudioClip>(dropped.id);
					U32 hitEnt = FindHoveredEntity();
					if (hitEnt != U32_MAX)
					{
						BeginEntityTransaction("Assign Audio Clip");
						AudioEmitter& em = Registry::HasComponent<AudioEmitter>(hitEnt)
							? Registry::GetComponent<AudioEmitter>(hitEnt)
							: Registry::AddComponent<AudioEmitter>(hitEnt);
						em.clipId = dropped.id;
						selectedEntityId = hitEnt;
						EndEntityTransaction();
						entityPaletteDirty = true;
						SetStatusToast("Assigned audio '" + stem + "' to entity.");
					}
					else
					{
						BeginEntityTransaction("Drop Audio Emitter");
						Entity e = Registry::CreateEntity(worldPos);
						e.AddComponent<EntityName>().name = stem;
						AudioEmitter& em = e.AddComponent<AudioEmitter>();
						em.clipId = dropped.id;
						selectedEntityId = e.Id();
						EndEntityTransaction();
						SelectTool(EditorTool::Entity);
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						SetStatusToast("Created Audio Emitter '" + stem + "'.");
					}
				}
				else if (dropped.type == AssetType::Prefab && dropped.id != InvalidAssetId)
				{
					BeginEntityTransaction("Drop Prefab");
					Entity inst = PrefabManager::Instantiate(dropped.id, worldPos);
					if (inst.Valid())
					{
						selectedEntityId = inst.Id();
						EndEntityTransaction();
						SelectTool(EditorTool::Entity);
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						SetStatusToast("Spawned prefab '" + stem + "'.");
					}
					else
					{
						CancelEntityTransaction();
					}
				}
				else if (dropped.type == AssetType::Scene)
				{
					OpenScene(dropped.virtualPath);
				}
			}
		}
	}
}

void Editor::HandleAssetBrowserContextMenu()
{
	if (!Input::OnButtonDown(ButtonCode::RightMouse)) { return; }
	if (assetBrowserCollapsed || !ProjectManager::HasActiveProject()) { return; }
	if (IsAssetDragActive()) { return; }

	const Vector2 mousePos = Input::MousePosition();
	if (!UI::IsPointInEntity(assetBrowserBody, mousePos)) { return; }

	// 1. Right-click on an asset card
	for (U32 i = 0; i < static_cast<U32>(assetBrowserItemCards.Size()); ++i)
	{
		if (!IsEntityVisibleAtPoint(assetBrowserItemCards[i].second, mousePos)) { continue; }

		const AssetEntry entry = assetBrowserItemCards[i].first;
		Vector<ContextMenuItem> items;

		if (entry.type == AssetType::Prefab && entry.id != InvalidAssetId)
		{
			const AssetId pfId = entry.id;
			items.Push({ "Arm Prefab Brush", "", [pfId]() {
				activePrefabId = pfId;
				SelectTool(EditorTool::Entity);
				entityPaletteDirty = true;
			} });
			items.Push({ "Edit Prefab...", "", [pfId]() { OpenPrefabEditor(false, pfId); } });
		}
		else if (entry.type == AssetType::Scene)
		{
			String vp = entry.virtualPath;
			items.Push({ "Open Scene", "", [vp]() { OpenScene(vp); } });
		}
		else if (entry.type == AssetType::Tileset && entry.id != InvalidAssetId)
		{
			const AssetId tsId = entry.id;
			items.Push({ "Use Tileset", "", [tsId]() {
				activeTilesetId = tsId;
				visualBrushMode = VisualBrushMode::TilesetTile;
				paletteDirty = true;
			} });
			items.Push({ "Edit Tileset...", "", [tsId]() {
				activeTilesetId = tsId;
				OpenTilesetEditor(false);
			} });
		}
		else if (entry.type == AssetType::Animation && entry.id != InvalidAssetId)
		{
			const AssetId animId = entry.id;
			items.Push({ "Edit Animator...", "", [animId]() { OpenAnimatorEditor(false, animId); } });
		}
		else if (entry.type == AssetType::Audio && entry.id != InvalidAssetId)
		{
			const AssetId audId = entry.id;
			items.Push({ "Preview Audio", "", [audId]() {
				if (std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(audId))
				{
					Audio::Play(clip);
				}
			} });
		}
		else if (entry.type == AssetType::Texture && entry.id != InvalidAssetId)
		{
			const AssetId texId = entry.id;
			items.Push({ "Use as Tile Brush", "", [texId]() {
				if (std::shared_ptr<Texture> tex = Resources::Load<Texture>(texId))
				{
					activeTilesetId = InvalidAssetId;
					visualBrushMode = VisualBrushMode::SingleTexture;
					selectedTextureId = tex->Id();
					paletteDirty = true;
				}
			} });
		}
		else if (entry.type == AssetType::UILayout)
		{
			String vp = entry.virtualPath;
			items.Push({ "Edit in Visual UI Editor...", "", [vp]() { OpenUIEditor(false, vp); } });
			items.Push({ "Open in External Editor", "", [vp]() {
				Path p = FileIO::ResolvePath(vp);
				if (!p.Empty()) { Platform::OpenPathInExplorer(p); }
			} });
		}
		else if (entry.type == AssetType::Shader)
		{
			String vp = entry.virtualPath;
			items.Push({ "Open in External Editor", "", [vp]() {
				Path p = FileIO::ResolvePath(vp);
				if (!p.Empty()) { Platform::OpenPathInExplorer(p); }
			} });
		}

		if (!items.Empty()) { items.Push(ContextMenuItem::Separator()); }

		String vpath = entry.virtualPath;
		items.Push({ "Copy Virtual Path", "", [vpath]() {
			Platform::SetClipboardText(vpath.View());
			SetStatusToast("Copied '" + vpath + "' to clipboard.", false, 2.5);
		} });
		items.Push({ "Show in Explorer", "", [vpath]() {
			Path p = FileIO::ResolvePath(vpath);
			if (!p.Empty()) { Platform::OpenPathInExplorer(p); }
		} });

		items.Push(ContextMenuItem::Separator());
		items.Push({ "Delete Asset", "", [vpath]() {
			if (FileIO::DeleteFile(vpath))
			{
				AssetRegistry::Refresh();
				assetBrowserDirty = true;
				paletteDirty = true;
				entityPaletteDirty = true;
				SetStatusToast("Deleted '" + vpath + "'.");
			}
			else
			{
				SetStatusToast("Failed to delete '" + vpath + "'.", true);
			}
		}, false, true, false });

		OpenContextMenu(mousePos, Move(items));
		return;
	}

	// 2. Right-click on a folder in tree or grid
	for (U32 i = 0; i < static_cast<U32>(assetBrowserFolderTargets.Size()); ++i)
	{
		if (!IsEntityVisibleAtPoint(assetBrowserFolderTargets[i].second, mousePos)) { continue; }

		const String targetRel = assetBrowserFolderTargets[i].first;
		Vector<ContextMenuItem> items;

		items.Push({ "Open Folder", "", [targetRel]() {
			assetBrowserCurrentDir = targetRel;
			assetBrowserCreatingFolder = false;
			savedAssetGridScrollY = 0.0f;
			assetBrowserDirty = true;
		} });
		items.Push({ "+ New Subfolder", "", [targetRel]() {
			assetBrowserCurrentDir = targetRel;
			assetBrowserCreatingFolder = true;
			savedAssetGridScrollY = 0.0f;
			assetBrowserDirty = true;
		} });
		items.Push({ "Show in Explorer", "", [targetRel]() {
			const Path root = FileIO::ResolvePath("assets://");
			Path abs = targetRel.Empty() ? root : (root / targetRel);
			if (!abs.Empty()) { Platform::OpenPathInExplorer(abs); }
		} });

		if (!targetRel.Empty())
		{
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Delete Empty Folder", "", [targetRel]() {
				const Path root = FileIO::ResolvePath("assets://");
				Path abs = root / targetRel;
				if (!FileSystem::ListDirectory(abs).Empty())
				{
					SetStatusToast("Folder is not empty.", true);
					return;
				}
				if (FileSystem::Remove(abs))
				{
					if (assetBrowserCurrentDir == targetRel)
					{
						assetBrowserCurrentDir = ParentRelDir(targetRel);
					}
					AssetRegistry::Refresh();
					assetBrowserDirty = true;
					SetStatusToast("Deleted folder '" + targetRel + "'.");
				}
				else
				{
					SetStatusToast("Failed to delete folder.", true);
				}
			}, false, true, false });
		}

		OpenContextMenu(mousePos, Move(items));
		return;
	}

	// 3. Right-click on empty grid space
	if (UI::IsPointInEntity(assetBrowserGridScroll.viewport, mousePos))
	{
		Vector<ContextMenuItem> items;
		items.Push({ "+ New Folder", "", []() {
			assetBrowserCreatingFolder = true;
			assetBrowserDirty = true;
		} });
		items.Push({ "+ New UI Layout (.nhui)", "", []() {
			OpenUIEditor(true);
		} });
		items.Push({ "Refresh Assets", "", []() {
			AssetRegistry::Refresh();
			assetBrowserDirty = true;
			paletteDirty = true;
		} });
		items.Push({ "Show Folder in Explorer", "", []() {
			const Path root = FileIO::ResolvePath("assets://");
			Path abs = assetBrowserCurrentDir.Empty() ? root : (root / assetBrowserCurrentDir);
			if (!abs.Empty()) { Platform::OpenPathInExplorer(abs); }
		} });

		if (!assetBrowserSearchQuery.Empty() || assetBrowserTypeFilter != AssetType::Unknown)
		{
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Clear Search & Filter", "", []() {
				assetBrowserSearchQuery.Clear();
				assetBrowserTypeFilter = AssetType::Unknown;
				if (assetBrowserSearchInput.Valid() && Registry::IsAlive(assetBrowserSearchInput.Id()))
				{
					UI::SetTextInputText(assetBrowserSearchInput, "");
				}
				assetBrowserDirty = true;
			} });
		}

		OpenContextMenu(mousePos, Move(items));
	}
}

