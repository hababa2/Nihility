#include "UILanguage.hpp"

#include "Core/File.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Projects/ProjectManager.hpp"
#include "Resources/Resources.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Font.hpp"
#include "Resources/Scene.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>

Vector<UIDocument*> UILayout::liveDocuments{};
F64 UILayout::lastHotReloadPollTime = 0.0;
UILayoutCacheStats UILayout::cacheStats{};

static String MakeBinaryVirtualPath(StringView virtualPath)
{
	if (virtualPath.EndsWith(".nhuib")) { return String(virtualPath); }
	if (virtualPath.EndsWith(".nhui"))
	{
		return String(virtualPath.SubString(0, virtualPath.Size() - 5)) + ".nhuib";
	}
	return String(virtualPath) + ".nhuib";
}

// ============================================================================
// UILayout Compiler, Binary Format, Cache & Hot Reload
// ============================================================================

bool UILayout::LoadCompiled(
	StringView virtualPath,
	CompiledUILayout& outLayout,
	Vector<Path>* outDependencies,
	String* outError)
{
	Path resolvedSrc = FileIO::ResolvePath(virtualPath);
	String binVirtual = MakeBinaryVirtualPath(virtualPath);
	Path resolvedBin = FileIO::ResolvePath(binVirtual);

	const bool hasSource = !resolvedSrc.Empty() && FileSystem::IsFile(resolvedSrc) && !virtualPath.EndsWith(".nhuib");
	const bool hasCookedBin = !resolvedBin.Empty() && FileSystem::IsFile(resolvedBin);

	// 1. Release / cooked binary right beside (or in place of) source
	if (hasCookedBin)
	{
		bool useCooked = !hasSource;
		if (hasSource)
		{
			U64 binTime = FileSystem::LastWriteTime(resolvedBin);
			U64 srcTime = FileSystem::LastWriteTime(resolvedSrc);
			if (binTime > 0 && srcTime > 0 && binTime >= srcTime) { useCooked = true; }
		}
		if (useCooked && LoadBinary(resolvedBin, outLayout))
		{
			++cacheStats.hits;
			return true;
		}
	}

	if (!hasSource)
	{
		if (outError) { outError->FormatAssign("UI layout not found: '{}'", virtualPath); }
		Logger::Error("UILayout::LoadCompiled: file not found '", virtualPath, "'");
		return false;
	}

	// 2. Disk cache check (when no external dependencies changed)
	const Path cachePath = GetDiskCachePath(virtualPath);
	FileData srcData = FileIO::ReadFileSync(virtualPath);
	if (!srcData.buffer || srcData.dataSize == 0)
	{
		FileIO::FreeData(srcData);
		return false;
	}
	String source(srcData.buffer, srcData.dataSize);
	FileIO::FreeData(srcData);

	const bool hasImports = source.Find("@use ") != U64_MAX;
	if (!hasImports && !cachePath.Empty() && FileSystem::IsFile(cachePath))
	{
		const U64 expectedHash = Hashing::XXHash64(source.Data(), source.Size());
		U64 cachedHash = 0;
		if (LoadBinary(cachePath, outLayout, &cachedHash) && cachedHash == expectedHash)
		{
			++cacheStats.hits;
			return true;
		}
	}

	// 3. Compile from .nhui source and write to disk cache
	if (!CompileSource(source.View(), resolvedSrc, outLayout, outDependencies, outError))
	{
		return false;
	}

	++cacheStats.misses;
	if (!cachePath.Empty())
	{
		SaveBinary(cachePath, outLayout);
	}
	return true;
}

UIDocument UILayout::Load(StringView virtualPath, Entity parent, bool noSerialization)
{
	UIDocument doc{};
	doc.sourceVirtualPath = String(virtualPath);
	doc.resolvedSourcePath = FileIO::ResolvePath(virtualPath);
	doc.parentEntity = parent;
	doc.noSerialization = noSerialization;

	CompiledUILayout compiled{};
	String err;
	if (!LoadCompiled(virtualPath, compiled, &doc.dependencyPaths, &err))
	{
		return doc;
	}

	if (!doc.InstantiateFromCompiled(compiled))
	{
		return doc;
	}

	doc.lastFingerprint = ComputeFileFingerprint(doc.resolvedSourcePath, doc.dependencyPaths);
	doc.RegisterLive();
	return doc;
}

UIDocument UILayout::LoadFromSource(StringView source, Entity parent, bool noSerialization, String* outError)
{
	UIDocument doc{};
	doc.parentEntity = parent;
	doc.noSerialization = noSerialization;

	CompiledUILayout compiled{};
	if (!CompileSource(source, Path(), compiled, nullptr, outError))
	{
		return doc;
	}

	doc.InstantiateFromCompiled(compiled);
	return doc;
}

U32 UILayout::PollHotReload(F64 pollIntervalSeconds)
{
	if (liveDocuments.Empty()) { return 0; }

	const F64 now = Time::AbsoluteTime();
	if (now - lastHotReloadPollTime < pollIntervalSeconds) { return 0; }
	lastHotReloadPollTime = now;

	U32 reloaded = 0;
	Vector<UIDocument*> snapshot = liveDocuments;
	for (UIDocument* doc : snapshot)
	{
		if (!doc || doc->resolvedSourcePath.Empty()) { continue; }
		const U64 curFp = ComputeFileFingerprint(doc->resolvedSourcePath, doc->dependencyPaths);
		if (curFp != 0 && curFp != doc->lastFingerprint)
		{
			if (doc->Reload()) { ++reloaded; }
		}
	}
	return reloaded;
}

U32 UILayout::ReloadAll()
{
	U32 reloaded = 0;
	Vector<UIDocument*> snapshot = liveDocuments;
	for (UIDocument* doc : snapshot)
	{
		if (doc && !doc->sourceVirtualPath.Empty())
		{
			if (doc->Reload()) { ++reloaded; }
		}
	}
	return reloaded;
}

void UILayout::UnloadModuleCallbacks(void* nativeModuleHandle)
{
	if (!nativeModuleHandle) { return; }
	const HMODULE targetModule = static_cast<HMODULE>(nativeModuleHandle);

	for (UIDocument* doc : liveDocuments)
	{
		if (!doc || !doc->onReloadCallback) { continue; }
		const void* addr = doc->onReloadCallback.CodeAddress();
		if (!addr) { continue; }

		HMODULE ownerModule = nullptr;
		if (GetModuleHandleExW(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(addr),
			&ownerModule))
		{
			if (ownerModule == targetModule)
			{
				doc->onReloadCallback = nullptr;
			}
		}
	}
}

void UILayout::ClearDiskCache()
{
	if (ProjectManager::HasActiveProject())
	{
		Path dir = FileIO::ResolvePath("cache://ui");
		if (!dir.Empty() && FileSystem::IsDirectory(dir))
		{
			for (const DirectoryEntry& entry : FileSystem::ListDirectory(dir))
			{
				if (entry.isRegularFile && entry.path.Extension().View() == ".nhuib")
				{
					FileSystem::Remove(entry.path);
				}
			}
		}
	}
	cacheStats = {};
	Logger::Info("UILayout: cleared UI binary cache.");
}

UILayoutCacheStats UILayout::CacheStats()
{
	return cacheStats;
}

// ============================================================================
// UIDocument
// ============================================================================

UIDocument::~UIDocument()
{
	UnregisterLive();
}

UIDocument::UIDocument(UIDocument&& other) noexcept
	: sourceVirtualPath(Move(other.sourceVirtualPath))
	, resolvedSourcePath(Move(other.resolvedSourcePath))
	, dependencyPaths(Move(other.dependencyPaths))
	, parentEntity(other.parentEntity)
	, noSerialization(other.noSerialization)
	, lastFingerprint(other.lastFingerprint)
	, isRegisteredLive(false)
	, rootEntities(Move(other.rootEntities))
	, namedEntities(Move(other.namedEntities))
	, contentEntities(Move(other.contentEntities))
	, onReloadCallback(Move(other.onReloadCallback))
{
	const bool wasReg = other.isRegisteredLive;
	other.UnregisterLive();
	if (wasReg) { RegisterLive(); }
}

UIDocument& UIDocument::operator=(UIDocument&& other) noexcept
{
	if (this != &other)
	{
		UnregisterLive();
		const bool wasReg = other.isRegisteredLive;
		other.UnregisterLive();

		sourceVirtualPath = Move(other.sourceVirtualPath);
		resolvedSourcePath = Move(other.resolvedSourcePath);
		dependencyPaths = Move(other.dependencyPaths);
		parentEntity = other.parentEntity;
		noSerialization = other.noSerialization;
		lastFingerprint = other.lastFingerprint;
		rootEntities = Move(other.rootEntities);
		namedEntities = Move(other.namedEntities);
		contentEntities = Move(other.contentEntities);
		onReloadCallback = Move(other.onReloadCallback);

		if (wasReg) { RegisterLive(); }
	}
	return *this;
}

void UIDocument::RegisterLive()
{
	if (!isRegisteredLive && !sourceVirtualPath.Empty())
	{
		UILayout::liveDocuments.Push(this);
		isRegisteredLive = true;
	}
}

void UIDocument::UnregisterLive()
{
	if (isRegisteredLive)
	{
		U64 idx = UILayout::liveDocuments.Find(this);
		if (idx != U64_MAX) { UILayout::liveDocuments.RemoveSwap(idx); }
		isRegisteredLive = false;
	}
}

void UIDocument::DestroyEntitiesOnly()
{
	for (Entity& root : rootEntities)
	{
		if (root.Valid() && Registry::IsAlive(root.Id()))
		{
			UI::DestroyChildren(root);
			Registry::DestroyEntity(root);
		}
	}
	rootEntities.Clear();
	namedEntities.Clear();
	contentEntities.Clear();
}

void UIDocument::Destroy()
{
	UnregisterLive();
	DestroyEntitiesOnly();
}

bool UIDocument::Reload()
{
	if (sourceVirtualPath.Empty()) { return false; }

	CompiledUILayout compiled{};
	Vector<Path> newDeps;
	String err;
	if (!UILayout::CompileFile(resolvedSourcePath, compiled, &newDeps, &err))
	{
		Logger::Error("UIDocument::Reload: failed to compile '", sourceVirtualPath, "': ", err);
		lastFingerprint = UILayout::ComputeFileFingerprint(resolvedSourcePath, dependencyPaths);
		return false;
	}

	const Path cachePath = UILayout::GetDiskCachePath(sourceVirtualPath);
	if (!cachePath.Empty())
	{
		UILayout::SaveBinary(cachePath, compiled);
	}

	DestroyEntitiesOnly();
	dependencyPaths = Move(newDeps);
	if (!InstantiateFromCompiled(compiled)) { return false; }

	lastFingerprint = UILayout::ComputeFileFingerprint(resolvedSourcePath, dependencyPaths);
	if (onReloadCallback) { onReloadCallback(*this); }

	Logger::Info("UI layout hot-reloaded: '", sourceVirtualPath, "'");
	Events::EmplaceEmit<UILayoutReloadedEvent>(sourceVirtualPath);
	return true;
}

bool UIDocument::InstantiateFromCompiled(const CompiledUILayout& compiled)
{
	const U64 count = compiled.nodes.Size();
	if (count == 0) { return false; }

	Vector<Entity> created(count);
	Vector<Entity> childHost(count);

	for (U64 i = 0; i < count; ++i)
	{
		const CompiledUINode& n = compiled.nodes[i];
		const bool transient = noSerialization || ((n.flags & UINodeFlags::Transient) != 0);

		Entity parent = parentEntity;
		if (n.parentIndex >= 0 && static_cast<U64>(n.parentIndex) < i)
		{
			parent = childHost[static_cast<U64>(n.parentIndex)];
		}

		const String primaryText(compiled.GetString(n.primaryTextStr));
		Entity ent{};
		Entity host{};

		switch (n.kind)
		{
		case UINodeKind::Container:
		{
			ent = UI::CreateContainer(n.rect, parent);
			host = ent;
		} break;

		case UINodeKind::Panel:
		{
			ent = UI::CreatePanel(n.rect, n.bgColor, parent);
			host = ent;
		} break;

		case UINodeKind::Text:
		{
			Color tc = (n.flags & UINodeFlags::HasTextColor) ? n.textColor : Color{ 1.0f, 1.0f, 1.0f, 1.0f };
			ent = UI::CreateText(
				n.rect, primaryText, n.fontSize,
				(n.flags & UINodeFlags::WrapText) != 0,
				(n.flags & UINodeFlags::AutoFitText) != 0,
				tc, parent
			);
			UIText& t = ent.GetComponent<UIText>();
			t.boldness = n.boldness;
			t.minAutoFitSize = n.minAutoFitSize;
			t.verticalCenter = (n.flags & UINodeFlags::VerticalCenter) != 0;
			if (n.flags & UINodeFlags::HasAlignment) { t.alignment = n.textAlignment; }
			if (n.fontPathStr != U32_MAX)
			{
				std::shared_ptr<Font> customFont = Resources::Load<Font>(compiled.GetString(n.fontPathStr));
				if (customFont) { t.font = customFont; }
			}
			host = ent;
		} break;

		case UINodeKind::Button:
		{
			Button btn = UI::CreateButton(
				n.rect, primaryText, n.bgColor, parent,
				(n.flags & UINodeFlags::HoverEffect) != 0,
				transient
			);
			ent = btn.entity;
			host = ent;
			if (n.onClickStr != U32_MAX) { btn.interactable.onClickName = String(compiled.GetString(n.onClickStr)); }
			if (n.onHoverEnterStr != U32_MAX) { btn.interactable.onHoverEnterName = String(compiled.GetString(n.onHoverEnterStr)); }
			if (n.onHoverExitStr != U32_MAX) { btn.interactable.onHoverExitName = String(compiled.GetString(n.onHoverExitStr)); }
			if ((n.flags & UINodeFlags::HasTextColor) && Registry::GetSet<UIHierarchy>().Has(ent.Id()))
			{
				for (Entity c : Registry::GetComponent<UIHierarchy>(ent.Id()).children)
				{
					if (c.Valid() && Registry::IsAlive(c.Id()) && Registry::HasComponent<UIText>(c.Id()))
					{
						Registry::GetComponent<UIText>(c.Id()).color = n.textColor;
					}
				}
			}
		} break;

		case UINodeKind::Input:
		{
			ent = UI::CreateTextInput(n.rect, parent, transient);
			host = ent;
			UITextInput& inp = ent.GetComponent<UITextInput>();
			inp.type = static_cast<UITextInput::InputType>(n.inputType);
			inp.dragSpeed = n.dragSpeed;
			if (n.hintTextStr != U32_MAX) { inp.hintText = String(compiled.GetString(n.hintTextStr)); }
			if (n.onChangeStr != U32_MAX) { inp.onChangeName = String(compiled.GetString(n.onChangeStr)); }
			if (n.onSubmitStr != U32_MAX) { inp.onSubmitName = String(compiled.GetString(n.onSubmitStr)); }
			UI::SetTextInputText(ent, primaryText);
		} break;

		case UINodeKind::Checkbox:
		{
			ent = UI::CreateCheckbox(n.rect, primaryText, (n.flags & UINodeFlags::Checked) != 0, parent, transient);
			host = ent;
			UICheckbox& cb = ent.GetComponent<UICheckbox>();
			if (n.flags & UINodeFlags::HasCheckedColor) { cb.checkedColor = n.secondaryColorB; }
			if (n.flags & UINodeFlags::HasUnchkColor) { cb.uncheckedColor = n.secondaryColorA; }
			if (Registry::HasComponent<UIPanel>(ent.Id()))
			{
				Registry::GetComponent<UIPanel>(ent.Id()).color = cb.checked ? cb.checkedColor : cb.uncheckedColor;
			}
			if (n.onToggleStr != U32_MAX) { cb.onToggleName = String(compiled.GetString(n.onToggleStr)); }
		} break;

		case UINodeKind::Slider:
		{
			ent = UI::CreateSlider(n.rect, n.sliderMin, n.sliderMax, n.sliderValue, parent, transient);
			host = ent;
			UISlider& sl = ent.GetComponent<UISlider>();
			if (n.flags & UINodeFlags::HasTrackColor) { ent.GetComponent<UIPanel>().color = n.secondaryColorA; }
			if ((n.flags & UINodeFlags::HasFillColor) && Registry::IsAlive(sl.fillEntity))
			{
				Registry::GetComponent<UIPanel>(sl.fillEntity).color = n.secondaryColorB;
			}
			if ((n.flags & UINodeFlags::HasKnobColor) && Registry::IsAlive(sl.knobEntity))
			{
				Registry::GetComponent<UIPanel>(sl.knobEntity).color = n.secondaryColorC;
			}
			if (n.onChangeStr != U32_MAX) { sl.onValueChangedName = String(compiled.GetString(n.onChangeStr)); }
		} break;

		case UINodeKind::ColorPicker:
		{
			const Color initCol = (n.flags & UINodeFlags::HasBg) ? n.bgColor : Color{ 1.0f, 1.0f, 1.0f, 1.0f };
			const bool showAlpha = (n.flags & UINodeFlags::HideAlpha) == 0;
			ent = UI::CreateColorPicker(n.rect, initCol, showAlpha, parent, transient, true);
			host = ent;
			UIColorPicker& cp = ent.GetComponent<UIColorPicker>();
			if (n.onChangeStr != U32_MAX) { cp.onColorChangedName = String(compiled.GetString(n.onChangeStr)); }
		} break;

		case UINodeKind::Scroll:
		{
			ScrollAreaEntities sa = UI::CreateScrollArea(n.rect, parent, transient);
			ent = sa.viewport;
			host = sa.content;
			UIScrollArea& sc = ent.GetComponent<UIScrollArea>();
			sc.scrollSpeed = n.scrollSpeed;
			if (n.padTop > 0.0f) { sc.padding = n.padTop; sc.scrollOffset.y = sc.padding; }
			sc.showScrollbar = (n.flags & UINodeFlags::ShowScrollbar) != 0;

			// Automatically lay out children vertically inside scroll content so they stack cleanly
			UILayoutGroup& contentLayout = sa.content.AddComponent<UILayoutGroup>();
			contentLayout.direction = UILayoutGroup::Direction::Vertical;
			contentLayout.spacing = n.spacing;
			contentLayout.paddingTop = 0.0f;
			contentLayout.paddingBottom = 0.0f;
			contentLayout.paddingLeft = n.padLeft;
			contentLayout.paddingRight = sc.showScrollbar ? Math::Max(n.padRight, 12.0f) : n.padRight;
			contentLayout.stretchCrossAxis = true;
			contentLayout.resizeToFit = true;
		} break;

		case UINodeKind::Window:
		{
			WindowEntities win = UI::CreateFloatingWindow(n.rect, primaryText, (n.flags & UINodeFlags::Resizable) != 0, transient);
			ent = win.root;
			host = win.body;
			if (Registry::HasComponent<UIWindow>(ent.Id()))
			{
				Registry::GetComponent<UIWindow>(ent.Id()).titleBarHeight = n.titleOrTabHeight;
			}
			if ((n.flags & UINodeFlags::HasMinMaxSize) && Registry::HasComponent<UIResizable>(ent.Id()))
			{
				UIResizable& res = Registry::GetComponent<UIResizable>(ent.Id());
				res.minSize = n.minSize;
				res.maxSize = n.maxSize;
			}
		} break;

		case UINodeKind::Section:
		{
			Color acc = (n.flags & UINodeFlags::HasAccentColor) ? n.accentColor : Color{ 0.30f, 0.58f, 0.90f, 1.0f };
			CollapsibleSectionEntities sec = UI::CreateCollapsibleSection(
				n.rect, primaryText, parent,
				(n.flags & UINodeFlags::Collapsed) != 0,
				(n.flags & UINodeFlags::AutoLayout) != 0,
				acc, transient
			);
			ent = sec.root;
			host = sec.body;
			if (n.onToggleStr != U32_MAX)
			{
				Registry::GetComponent<UICollapsibleSection>(ent.Id()).onToggleName = String(compiled.GetString(n.onToggleStr));
			}
		} break;

		case UINodeKind::Tabs:
		{
			TabBarEntities tb = UI::CreateTabBar(n.rect, parent, n.titleOrTabHeight, transient);
			ent = tb.root;
			host = tb.root; // Tab children call UI::AddTab(parent, ...)
			UITabBar& bar = ent.GetComponent<UITabBar>();
			bar.activeTab = n.activeTab;
			if (n.flags & UINodeFlags::HasTabColors)
			{
				bar.inactiveTabColor = n.secondaryColorA;
				bar.activeTabColor = n.secondaryColorB;
			}
			if (n.flags & UINodeFlags::HasAccentColor) { bar.indicatorColor = n.accentColor; }
			if (n.onChangeStr != U32_MAX) { bar.onTabChangedName = String(compiled.GetString(n.onChangeStr)); }
		} break;

		case UINodeKind::Tab:
		{
			if (parent.Valid() && Registry::HasComponent<UITabBar>(parent.Id()))
			{
				ent = UI::AddTab(parent, primaryText.Empty() ? String("Tab") : primaryText, transient);
				host = ent;
			}
			else
			{
				ent = UI::CreateContainer(n.rect, parent);
				host = ent;
			}
		} break;

		case UINodeKind::Column:
		case UINodeKind::Row:
		{
			const UILayoutGroup::Direction dir = (n.kind == UINodeKind::Column)
				? UILayoutGroup::Direction::Vertical
				: UILayoutGroup::Direction::Horizontal;

			if (n.flags & (UINodeFlags::HasBg | UINodeFlags::HasBorder | UINodeFlags::HasRadius))
			{
				ent = UI::CreatePanel(n.rect, (n.flags & UINodeFlags::HasBg) ? n.bgColor : Color{ 0.0f, 0.0f, 0.0f, 0.0f }, parent);
				UILayoutGroup& g = ent.AddComponent<UILayoutGroup>();
				g.direction = dir;
				g.spacing = n.spacing;
			}
			else
			{
				ent = UI::CreateLayoutGroup(n.rect, dir, n.spacing, parent, transient);
			}
			UILayoutGroup& group = ent.GetComponent<UILayoutGroup>();
			group.paddingTop = n.padTop;
			group.paddingRight = n.padRight;
			group.paddingBottom = n.padBottom;
			group.paddingLeft = n.padLeft;
			group.stretchCrossAxis = (n.flags & UINodeFlags::StretchCross) != 0;
			group.resizeToFit = (n.flags & UINodeFlags::ResizeToFit) != 0;
			host = ent;
		} break;
		}

		// Apply common panel visual properties if panel exists
		if (ent.Valid() && Registry::HasComponent<UIPanel>(ent.Id()))
		{
			UIPanel& panel = Registry::GetComponent<UIPanel>(ent.Id());
			if ((n.flags & UINodeFlags::HasBg) && n.kind != UINodeKind::Checkbox && n.kind != UINodeKind::Slider && n.kind != UINodeKind::ColorPicker)
			{
				panel.color = n.bgColor;
			}
			if (n.flags & UINodeFlags::HasBorder)
			{
				panel.borderThickness = n.borderThickness;
				panel.borderColor = n.borderColor;
			}
			if (n.flags & UINodeFlags::HasRadius)
			{
				panel.cornerRadius = n.cornerRadius;
			}
			if (n.flags & UINodeFlags::HasTexture && n.texturePathStr != U32_MAX)
			{
				StringView texPath = compiled.GetString(n.texturePathStr);
				Resources::Load<Texture>(texPath);
				AssetId texId = AssetRegistry::GetIdFromPath(texPath);
				if (texId != InvalidAssetId)
				{
					panel.SetTextureRegion(texId, n.uvMin, n.uvMax);
				}
			}
		}

		// Apply common flags & zIndex
		if (ent.Valid())
		{
			if ((n.flags & UINodeFlags::HasZIndex) && Registry::HasComponent<UIRect>(ent.Id()))
			{
				Registry::GetComponent<UIRect>(ent.Id()).zIndex = n.zIndex;
			}
			if ((n.flags & UINodeFlags::Hidden) && !Registry::HasComponent<UIHidden>(ent.Id()))
			{
				ent.AddComponent<UIHidden>();
			}
			if ((n.flags & UINodeFlags::Ghost) && !Registry::HasComponent<UIIgnoreHitTest>(ent.Id()))
			{
				ent.AddComponent<UIIgnoreHitTest>();
			}
			if ((n.flags & UINodeFlags::Clip) && !Registry::HasComponent<UIClipMask>(ent.Id()))
			{
				ent.AddComponent<UIClipMask>();
			}
			if (transient && !Registry::HasComponent<NoSerialization>(ent.Id()))
			{
				ent.AddComponent<NoSerialization>();
			}
			if (n.kind != UINodeKind::Button && (n.onClickStr != U32_MAX || n.onHoverEnterStr != U32_MAX || n.onHoverExitStr != U32_MAX))
			{
				UIInteractable& inter = Registry::HasComponent<UIInteractable>(ent.Id())
					? Registry::GetComponent<UIInteractable>(ent.Id())
					: ent.AddComponent<UIInteractable>();
				if (n.onClickStr != U32_MAX) { inter.onClickName = String(compiled.GetString(n.onClickStr)); }
				if (n.onHoverEnterStr != U32_MAX) { inter.onHoverEnterName = String(compiled.GetString(n.onHoverEnterStr)); }
				if (n.onHoverExitStr != U32_MAX) { inter.onHoverExitName = String(compiled.GetString(n.onHoverExitStr)); }
			}
		}

		Entity resolvedHost = host.Valid() ? host : ent;
		created.Push(ent);
		childHost.Push(resolvedHost);

		if (n.parentIndex < 0 && ent.Valid())
		{
			rootEntities.Push(ent);
		}
		if (n.idStr != U32_MAX && ent.Valid())
		{
			String idKey(compiled.GetString(n.idStr));
			namedEntities[idKey] = ent;
			contentEntities[idKey] = resolvedHost;
		}
	}

	// Apply initial active tab after all Tab children have been added to their Tabs bars
	for (U64 i = 0; i < count; ++i)
	{
		if (compiled.nodes[i].kind == UINodeKind::Tabs && created[i].Valid())
		{
			UI::SetActiveTab(created[i], compiled.nodes[i].activeTab, false);
		}
	}

	// Assign hierarchical Z-order to this document's own roots without clobbering other UI roots
	auto AssignDocZ = [](auto& self, U32 id, U32 z) -> void
	{
		if (Registry::HasComponent<UIRect>(id))
		{
			UIRect& r = Registry::GetComponent<UIRect>(id);
			if (r.zIndex < z) { r.zIndex = z; }
			z = r.zIndex;
		}
		if (Registry::GetSet<UIHierarchy>().Has(id))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(id).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()))
				{
					self(self, child.Id(), z + 1);
				}
			}
		}
	};

	for (Entity root : rootEntities)
	{
		if (root.Valid() && Registry::IsAlive(root.Id()))
		{
			U32 baseZ = 0;
			if (parentEntity.Valid() && Registry::IsAlive(parentEntity.Id()) && Registry::HasComponent<UIRect>(parentEntity.Id()))
			{
				baseZ = Registry::GetComponent<UIRect>(parentEntity.Id()).zIndex + 1;
			}
			AssignDocZ(AssignDocZ, root.Id(), baseZ);
		}
	}

	return !rootEntities.Empty();
}

Entity UIDocument::Get(StringView id) const
{
	if (const Entity* ptr = namedEntities.Get(String(id)))
	{
		return (*ptr).Valid() && Registry::IsAlive((*ptr).Id()) ? *ptr : Entity{};
	}
	return {};
}

Entity UIDocument::GetContent(StringView id) const
{
	if (const Entity* ptr = contentEntities.Get(String(id)))
	{
		return (*ptr).Valid() && Registry::IsAlive((*ptr).Id()) ? *ptr : Entity{};
	}
	return Get(id);
}

bool UIDocument::Has(StringView id) const
{
	return Get(id).Valid();
}

void UIDocument::SetText(StringView id, const String& text)
{
	Entity e = Get(id);
	if (!e.Valid()) { return; }
	if (Registry::HasComponent<UIText>(e.Id()))
	{
		Registry::GetComponent<UIText>(e.Id()).text = text;
		return;
	}
	if (Registry::GetSet<UIHierarchy>().Has(e.Id()))
	{
		for (Entity c : Registry::GetComponent<UIHierarchy>(e.Id()).children)
		{
			if (c.Valid() && Registry::IsAlive(c.Id()) && Registry::HasComponent<UIText>(c.Id()))
			{
				Registry::GetComponent<UIText>(c.Id()).text = text;
				return;
			}
		}
	}
}

void UIDocument::SetHidden(StringView id, bool hidden)
{
	Entity e = Get(id);
	if (!e.Valid()) { return; }
	const bool has = Registry::HasComponent<UIHidden>(e.Id());
	if (hidden && !has) { Registry::AddComponent<UIHidden>(e.Id()); }
	if (!hidden && has) { Registry::RemoveComponent<UIHidden>(e.Id()); }
}

void UIDocument::SetPanelColor(StringView id, const Color& color)
{
	Entity e = Get(id);
	if (e.Valid() && Registry::HasComponent<UIPanel>(e.Id()))
	{
		Registry::GetComponent<UIPanel>(e.Id()).color = color;
	}
}

void UIDocument::SetInputText(StringView id, const String& text)
{
	Entity e = Get(id);
	if (e.Valid()) { UI::SetTextInputText(e, text); }
}

String UIDocument::GetInputText(StringView id) const
{
	Entity e = Get(id);
	if (e.Valid() && Registry::HasComponent<UITextInput>(e.Id()))
	{
		return Registry::GetComponent<UITextInput>(e.Id()).text;
	}
	return {};
}

void UIDocument::SetCheckbox(StringView id, bool checked)
{
	Entity e = Get(id);
	if (!e.Valid() || !Registry::HasComponent<UICheckbox>(e.Id())) { return; }
	UICheckbox& cb = Registry::GetComponent<UICheckbox>(e.Id());
	cb.checked = checked;
	if (Registry::HasComponent<UIPanel>(e.Id()))
	{
		Registry::GetComponent<UIPanel>(e.Id()).color = checked ? cb.checkedColor : cb.uncheckedColor;
	}
	if (cb.checkMarkEntity != U32_MAX && Registry::IsAlive(cb.checkMarkEntity) && Registry::HasComponent<UIPanel>(cb.checkMarkEntity))
	{
		Registry::GetComponent<UIPanel>(cb.checkMarkEntity).color.a = checked ? 1.0f : 0.0f;
	}
}

bool UIDocument::GetCheckbox(StringView id) const
{
	Entity e = Get(id);
	if (e.Valid() && Registry::HasComponent<UICheckbox>(e.Id()))
	{
		return Registry::GetComponent<UICheckbox>(e.Id()).checked;
	}
	return false;
}

void UIDocument::SetSlider(StringView id, F32 value)
{
	Entity e = Get(id);
	if (e.Valid() && Registry::HasComponent<UISlider>(e.Id()))
	{
		UISlider& sl = Registry::GetComponent<UISlider>(e.Id());
		sl.value = Math::Clamp(value, sl.minValue, sl.maxValue);
	}
}

F32 UIDocument::GetSlider(StringView id) const
{
	Entity e = Get(id);
	if (e.Valid() && Registry::HasComponent<UISlider>(e.Id()))
	{
		return Registry::GetComponent<UISlider>(e.Id()).value;
	}
	return 0.0f;
}

void UIDocument::SetActiveTab(StringView id, I32 tabIndex)
{
	Entity e = Get(id);
	if (e.Valid()) { UI::SetActiveTab(e, tabIndex, true); }
}

void UIDocument::SetSectionCollapsed(StringView id, bool collapsed)
{
	Entity e = Get(id);
	if (e.Valid()) { UI::SetCollapsibleSectionCollapsed(e, collapsed, true); }
}

void UIDocument::Bind(const String& actionName, Function<void()> callback)
{
	UI::RegisterAction(actionName, Move(callback));
}

void UIDocument::SetReloadCallback(Function<void(UIDocument&)> callback)
{
	onReloadCallback = Move(callback);
}

struct UILayoutComponentRuntime
{
	Entity transformRoot{};
	std::unique_ptr<UIDocument> doc;
	String loadedPath;
	I32 appliedZOffset = 0;
	bool appliedVisible = true;
};

static Hashmap<U32, UILayoutComponentRuntime> gLayoutComponentDocs;
static bool gShowLayoutsInEditor = true;

void UILayout::SetShowLayoutsInEditor(bool show)
{
	gShowLayoutsInEditor = show;
}

bool UILayout::ShowLayoutsInEditor()
{
	return gShowLayoutsInEditor;
}

static void DestroyLayoutRuntime(UILayoutComponentRuntime& rt)
{
	if (rt.doc) { rt.doc->Destroy(); rt.doc.reset(); }
	if (rt.transformRoot.Valid() && Registry::IsAlive(rt.transformRoot.Id()))
	{
		UI::DestroyChildren(rt.transformRoot);
		Registry::DestroyEntity(rt.transformRoot);
	}
	rt.transformRoot = {};
}

static void ApplyZOffsetRecursive(Entity node, I32 delta)
{
	if (!node.Valid() || !Registry::IsAlive(node.Id()) || delta == 0) { return; }
	if (Registry::HasComponent<UIRect>(node.Id()))
	{
		UIRect& r = Registry::GetComponent<UIRect>(node.Id());
		const I64 nextZ = static_cast<I64>(r.zIndex) + static_cast<I64>(delta);
		r.zIndex = static_cast<U32>(nextZ < 0 ? 0 : nextZ);
	}
	if (Registry::HasComponent<UIHierarchy>(node.Id()))
	{
		const UIHierarchy& h = Registry::GetComponent<UIHierarchy>(node.Id());
		for (Entity child : h.children)
		{
			ApplyZOffsetRecursive(child, delta);
		}
	}
}

void UILayout::SyncLayoutComponents()
{
	SparseSet<UILayoutComponent>& layoutSet = Registry::GetSet<UILayoutComponent>();
	const bool inEditorState = (SceneManager::CurrentState() == EngineState::Editor);

	// 1. Clean up documents whose owning entity was destroyed or lost UILayoutComponent
	if (!gLayoutComponentDocs.Empty())
	{
		Vector<U32> staleIds;
		for (const auto& kv : gLayoutComponentDocs)
		{
			if (!Registry::IsAlive(kv.key) || !layoutSet.Has(kv.key))
			{
				staleIds.Push(kv.key);
			}
		}
		for (U32 id : staleIds)
		{
			if (UILayoutComponentRuntime* rt = gLayoutComponentDocs.Get(id))
			{
				DestroyLayoutRuntime(*rt);
			}
			gLayoutComponentDocs.Remove(id);
		}
	}

	std::span<const U32> entities = layoutSet.GetDenseEntities();
	std::span<UILayoutComponent> comps = layoutSet.GetDenseData();

	for (U64 i = 0; i < entities.size(); ++i)
	{
		const U32 entId = entities[i];
		if (!Registry::IsAlive(entId)) { continue; }

		UILayoutComponent& comp = comps[i];

		// Resolve target virtual path (prefer AssetRegistry for live layoutId, fallback to stored layoutPath for cooked Release builds)
		String targetPath;
		if (comp.layoutId != InvalidAssetId)
		{
			String vPath = AssetRegistry::GetVirtualPath(comp.layoutId);
			if (!vPath.Empty())
			{
				targetPath = Move(vPath);
				if (comp.layoutPath != targetPath) { comp.layoutPath = targetPath; }
			}
			else if (!comp.layoutPath.Empty())
			{
				targetPath = comp.layoutPath;
			}
		}
		else if (!comp.layoutPath.Empty())
		{
			targetPath = comp.layoutPath;
		}

		const bool shouldLoad = !targetPath.Empty() && (!inEditorState || comp.loadInEditor);
		UILayoutComponentRuntime* rt = gLayoutComponentDocs.Get(entId);

		if (!shouldLoad)
		{
			if (rt)
			{
				DestroyLayoutRuntime(*rt);
				gLayoutComponentDocs.Remove(entId);
			}
			continue;
		}

		const bool effectiveVisible = comp.visible && (!inEditorState || gShowLayoutsInEditor);

		// Reload if path changed or not yet instantiated
		const bool needsLoad = !rt || rt->loadedPath != targetPath ||
			!rt->transformRoot.Valid() || !Registry::IsAlive(rt->transformRoot.Id()) ||
			(rt->doc && rt->doc->Valid() && !Registry::IsAlive(rt->doc->Root().Id()));

		if (needsLoad)
		{
			if (rt) { DestroyLayoutRuntime(*rt); }

			UILayoutComponentRuntime& newRt = gLayoutComponentDocs[entId];
			newRt.loadedPath = targetPath;
			newRt.appliedZOffset = 0;
			newRt.appliedVisible = true;

			Entity wrap = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 100_ph } });
			wrap.AddComponent<NoSerialization>();
			wrap.AddComponent<UIIgnoreHitTest>();
			newRt.transformRoot = wrap;
			newRt.doc = std::make_unique<UIDocument>(UILayout::Load(targetPath.View(), wrap, true));

			if (newRt.doc && newRt.doc->Valid())
			{
				if (comp.zOrderOffset != 0)
				{
					ApplyZOffsetRecursive(newRt.doc->Root(), comp.zOrderOffset);
					newRt.appliedZOffset = comp.zOrderOffset;
				}
				UI::SetHidden(wrap, !effectiveVisible);
				newRt.appliedVisible = effectiveVisible;

				newRt.doc->SetReloadCallback([entId](UIDocument& reloadedDoc) {
					if (!Registry::IsAlive(entId) || !Registry::HasComponent<UILayoutComponent>(entId)) { return; }
					const UILayoutComponent& c = Registry::GetComponent<UILayoutComponent>(entId);
					if (UILayoutComponentRuntime* r = gLayoutComponentDocs.Get(entId))
					{
						if (c.zOrderOffset != 0) { ApplyZOffsetRecursive(reloadedDoc.Root(), c.zOrderOffset); }
						r->appliedZOffset = c.zOrderOffset;
						const bool vis = c.visible && (SceneManager::CurrentState() != EngineState::Editor || gShowLayoutsInEditor);
						if (r->transformRoot.Valid() && Registry::IsAlive(r->transformRoot.Id()))
						{
							UI::SetHidden(r->transformRoot, !vis);
						}
						r->appliedVisible = vis;
					}
				});
			}
			rt = &newRt;
		}
		else if (rt && rt->doc && rt->doc->Valid())
		{
			if (rt->appliedZOffset != comp.zOrderOffset)
			{
				ApplyZOffsetRecursive(rt->doc->Root(), comp.zOrderOffset - rt->appliedZOffset);
				rt->appliedZOffset = comp.zOrderOffset;
			}
			if (rt->appliedVisible != effectiveVisible)
			{
				UI::SetHidden(rt->transformRoot, !effectiveVisible);
				rt->appliedVisible = effectiveVisible;
			}
		}

		// Sync owning entity's Transform2D (position, scale, rotation) onto the layout wrapper
		if (rt && rt->transformRoot.Valid() && Registry::IsAlive(rt->transformRoot.Id()) && Registry::HasComponent<UIRect>(rt->transformRoot.Id()))
		{
			const Transform2D worldT = Registry::GetWorldTransform(entId);
			UIRect& trRect = Registry::GetComponent<UIRect>(rt->transformRoot.Id());
			trRect.pos.x = UIValue(worldT.position.x);
			trRect.pos.y = UIValue(worldT.position.y);
			trRect.layoutScale = worldT.scale;
			trRect.layoutRotation = worldT.rotation;
		}
	}
}

void UILayout::ClearLayoutComponents()
{
	for (auto& kv : gLayoutComponentDocs)
	{
		DestroyLayoutRuntime(kv.value);
	}
	gLayoutComponentDocs.Clear();
}

UIDocument* UILayout::GetComponentDocument(U32 entityId)
{
	if (UILayoutComponentRuntime* rt = gLayoutComponentDocs.Get(entityId))
	{
		return rt->doc.get();
	}
	return nullptr;
}

