#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Projects/RecentProjects.hpp"
#include "Projects/ProjectBuild.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Core/Logger.hpp"
#include "Core/File.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"
#include <chrono>
#include <cstdio>

namespace
{
	constexpr F32 TopBarHeight = 44.0f;
	constexpr F32 StatusBarHeight = 26.0f;
	constexpr F32 ViewportPadding = 6.0f;
	constexpr F32 PaletteHeaderHeight = 34.0f;

	const Color& ColBgDark        = EditorTheme::BgDark;
	const Color& ColSurface       = EditorTheme::Surface;
	const Color& ColSurfaceAlt    = EditorTheme::SurfaceAlt;
	const Color& ColBorderSubtle  = EditorTheme::BorderSubtle;
	const Color& ColButtonIdle    = EditorTheme::ButtonIdle;
	const Color& ColButtonActive  = EditorTheme::ButtonActive;
	const Color& ColPlayActive    = EditorTheme::PlayActive;
	const Color& ColPauseActive   = EditorTheme::PauseActive;
	const Color& ColStopActive    = EditorTheme::StopActive;
	const Color& ColTextPrimary   = EditorTheme::TextPrimary;
	const Color& ColTextMuted     = EditorTheme::TextMuted;
	const Color& ColSelectionGold = EditorTheme::SelectionGold;

	inline bool IsValidWindowsFolderName(StringView name) { return EditorUI::IsValidFileName(name); }
	inline void SetEntityHidden(Entity entity, bool hidden) { EditorUI::SetHidden(entity, hidden); }
	inline void MarkSubtreeNoSerialization(Entity root) { EditorUI::MarkNoSerialization(root); }
	inline void SetRectPixels(Entity entity, F32 x, F32 y, F32 w, F32 h) { EditorUI::SetRectPixels(entity, x, y, w, h); }
	inline void SetPanelBorder(Entity entity, F32 thickness, const Color& color, F32 radius = -1.0f) { EditorUI::SetBorder(entity, thickness, color, radius); }
	inline void SetButtonVisual(Entity btnEntity, const Color& bgColor) { EditorUI::SetButtonColor(btnEntity, bgColor); }
	inline void SetCheckboxVisual(Entity cbEntity, bool checked) { EditorUI::SetCheckboxVisual(cbEntity, checked); }
	inline void SetTextInputValue(Entity inputEntity, const String& value, const String& hint = "") { EditorUI::SetInputValue(inputEntity, value, hint); }
	inline String FormatFloat(F32 value, I32 decimals = 1) { return EditorUI::FormatFloat(value, decimals); }

}

void Editor::BuildDropOverlay()
{
	dropOverlayPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 0_px, 0_px } },
		{ 0.30f, 0.58f, 0.95f, 0.22f }
	);
	SetPanelBorder(dropOverlayPanel, 2.0f, { 0.38f, 0.68f, 1.0f, 0.85f }, 6.0f);
	dropOverlayPanel.AddComponent<UIIgnoreHitTest>();
	dropOverlayPanel.AddComponent<NoSerialization>();
	dropOverlayPanel.AddComponent<UIHidden>();

	dropOverlayLabel = UI::CreateText(
		{ { 0_px, 0_px }, { 100_pw, 100_ph } },
		"", 20_px, false, true, { 0.95f, 0.97f, 1.0f, 1.0f }, dropOverlayPanel
	);
	dropOverlayLabel.GetComponent<UIText>().alignment = TextAlignment::Center;
	dropOverlayLabel.GetComponent<UIText>().verticalCenter = true;
	dropOverlayLabel.AddComponent<UIIgnoreHitTest>();
	MarkSubtreeNoSerialization(dropOverlayPanel);
}

Editor::DropZone Editor::HitTestDropZone(const Vector2& clientPos, Entity& outTargetEntity)
{
	auto PointInEntity = [&](Entity entity) -> bool
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIRect>(entity.Id()))
		{
			return false;
		}
		const UIRect& rect = Registry::GetComponent<UIRect>(entity.Id());
		if (rect.cascadedHidden) { return false; }

		Vector2 pos = UI::GetAbsoluteUIPosition(entity.Id());
		return clientPos.x >= pos.x && clientPos.x <= pos.x + rect.resolvedSize.x &&
			clientPos.y >= pos.y && clientPos.y <= pos.y + rect.resolvedSize.y;
	};

	if (SceneManager::CurrentState() == EngineState::ProjectHub)
	{
		if (PointInEntity(projectHubRoot))
		{
			outTargetEntity = projectHubRoot;
			return DropZone::ProjectHub;
		}
		return DropZone::None;
	}

	if (PointInEntity(rightPalettePanel))
	{
		outTargetEntity = rightPalettePanel;
		return DropZone::TilePalette;
	}

	Entity activeVp = GetActiveViewportPanel();
	if (PointInEntity(activeVp))
	{
		outTargetEntity = activeVp;
		return DropZone::Viewport;
	}

	return DropZone::None;
}

void Editor::UpdateDropHighlight()
{
	FileDragState drag = Platform::GetFileDragState();
	if (!drag.isDragging)
	{
		SetEntityHidden(dropOverlayPanel, true);
		return;
	}

	Entity targetEntity{};
	DropZone zone = HitTestDropZone(drag.clientPosition, targetEntity);
	if (zone == DropZone::None || !targetEntity.Valid())
	{
		SetEntityHidden(dropOverlayPanel, true);
		return;
	}

	Vector2 targetPos = UI::GetAbsoluteUIPosition(targetEntity.Id());
	Vector2 targetSize = Registry::GetComponent<UIRect>(targetEntity.Id()).resolvedSize;
	SetRectPixels(dropOverlayPanel, targetPos.x, targetPos.y, targetSize.x, targetSize.y);

	UIPanel& overlayPanel = Registry::GetComponent<UIPanel>(dropOverlayPanel.Id());
	UIText& overlayText = Registry::GetComponent<UIText>(dropOverlayLabel.Id());

	if (drag.containsProjectFile)
	{
		overlayPanel.color = { 0.25f, 0.70f, 0.45f, 0.24f };
		overlayText.text = "Drop to Open Project";
	}
	else if (zone == DropZone::ProjectHub)
	{
		overlayPanel.color = { 0.85f, 0.25f, 0.25f, 0.20f };
		overlayText.text = "Open a Project First to Import Assets";
	}
	else if (zone == DropZone::TilePalette)
	{
		overlayPanel.color = { 0.30f, 0.58f, 0.95f, 0.26f };
		overlayText.text.FormatAssign("Drop to Import Tiles ({})", drag.fileCount);
	}
	else
	{
		overlayPanel.color = { 0.30f, 0.58f, 0.95f, 0.18f };
		overlayText.text.FormatAssign("Drop to Import Assets ({})", drag.fileCount);
	}

	SetEntityHidden(dropOverlayPanel, false);
	UI::BringWindowToFront(dropOverlayPanel.Id());
}


namespace
{
	String ToLowerCopy(StringView sv)
	{
		String out(sv);
		out.ToLower();
		return out;
	}

	bool IsCookedExtension(StringView extLower)
	{
		return extLower == ".nhtex" || extLower == ".nhaud" || extLower == ".nhfont" ||
			extLower == ".tilemap" || extLower == ".nhtileset" || extLower == ".scene";
	}

	const char* ImportTypeBadge(AssetType type, bool isCooked)
	{
		if (isCooked) { return "[Copy]"; }
		switch (type)
		{
		case AssetType::Texture: return "[Tex]";
		case AssetType::Audio:   return "[Aud]";
		case AssetType::Font:    return "[Font]";
		default:                 return "[File]";
		}
	}

	const char* FilterModeName(FilterMode m)
	{
		switch (m)
		{
		case FilterMode::Point:  return "Point (Nearest)";
		case FilterMode::Linear: return "Linear (Smooth)";
		default:                 return "Point";
		}
	}

	const char* MipModeName(MipMapSampleMode m)
	{
		return (m == MipMapSampleMode::Linear) ? "Linear" : "Nearest";
	}

	const char* EdgeModeName(EdgeSampleMode m)
	{
		switch (m)
		{
		case EdgeSampleMode::Repeat:            return "Repeat";
		case EdgeSampleMode::MirroredRepeat:    return "Mirrored Repeat";
		case EdgeSampleMode::ClampToEdge:       return "Clamp To Edge";
		case EdgeSampleMode::ClampToBorder:     return "Clamp To Border";
		case EdgeSampleMode::MirrorClampToEdge: return "Mirror Clamp";
		default:                                return "Clamp To Edge";
		}
	}

	EdgeSampleMode CycleEdgeMode(EdgeSampleMode current, I32 dir)
	{
		constexpr EdgeSampleMode order[] = {
			EdgeSampleMode::ClampToEdge,
			EdgeSampleMode::Repeat,
			EdgeSampleMode::MirroredRepeat,
			EdgeSampleMode::ClampToBorder,
			EdgeSampleMode::MirrorClampToEdge
		};
		constexpr I32 count = (I32)CountOf32(order);
		I32 idx = 0;
		for (I32 i = 0; i < count; ++i)
		{
			if (order[i] == current) { idx = i; break; }
		}
		return order[(idx + dir + count) % count];
	}

	const char* BorderColorName(BorderColor c)
	{
		switch (c)
		{
		case BorderColor::Clear: return "Transparent";
		case BorderColor::Black: return "Black";
		case BorderColor::White: return "White";
		default:                 return "Transparent";
		}
	}

	BorderColor CycleBorderColor(BorderColor current, I32 dir)
	{
		constexpr BorderColor order[] = {
			BorderColor::Clear,
			BorderColor::Black,
			BorderColor::White
		};
		constexpr I32 count = (I32)CountOf32(order);
		I32 idx = 0;
		for (I32 i = 0; i < count; ++i)
		{
			if (order[i] == current) { idx = i; break; }
		}
		return order[(idx + dir + count) % count];
	}

	String BuildPreviewVirtualPath(const Path& sourcePath, AssetType type, StringView subFolder)
	{
		String root = "textures";
		String cookedExt = ".nhtex";

		if (type == AssetType::Audio) { root = "audio"; cookedExt = ".nhaud"; }
		else if (type == AssetType::Font) { root = "fonts"; cookedExt = ".nhfont"; }
		else
		{
			switch (HashCI(sourcePath.ExtensionView()))
			{
			case ".tilemap"_HashCI:   root = "tilemaps"; cookedExt = ".tilemap"; break;
			case ".nhtileset"_HashCI: root = "tilesets"; cookedExt = ".nhtileset"; break;
			case ".scene"_HashCI:     root = "scenes"; cookedExt = ".scene"; break;
			default: break;
			}
		}

		String stem(sourcePath.StemView());
		String cleanSub = subFolder.Empty() ? String{} : Path(subFolder).Normalize().GenericString();
		while (!cleanSub.Empty() && cleanSub.Front() == '/') { cleanSub.Erase(0, 1); }
		while (!cleanSub.Empty() && cleanSub.Back() == '/') { cleanSub.Pop(); }
		if (cleanSub == "." || cleanSub.Contains("..")) { cleanSub.Clear(); }

		if (cleanSub.Empty())
		{
			return String(FORMAT, "assets://", root, "/", stem, cookedExt);
		}
		return String(FORMAT, "assets://", root, "/", cleanSub, "/", stem, cookedExt);
	}
}


void Editor::StageImportPath(const Path& sourcePath, StringView subFolder)
{
	if (!Resources::IsSupportedImportFile(sourcePath)) { return; }

	String extLower = ToLowerCopy(sourcePath.ExtensionView());
	String stemLower = ToLowerCopy(sourcePath.StemView());

	StagedImportItem item{};
	item.sourcePath = sourcePath;
	item.type = AssetRegistry::ClassifyExtension(extLower);
	item.isCookedCopy = IsCookedExtension(extLower);
	item.options.subFolder = String(subFolder);

	if (item.type == AssetType::Texture && !item.isCookedCopy)
	{
		if (stemLower.Contains("_normal") ||
			stemLower.Contains("_norm") ||
			stemLower.Contains("_nrm") ||
			stemLower.Contains("_n") ||
			stemLower.Contains("_bump"))
		{
			item.options.texture.usage = TextureUsage::NormalMap;
		}
		else if (stemLower.Contains("_mask") ||
			stemLower.Contains("_rough") ||
			stemLower.Contains("_metal") ||
			stemLower.Contains("_ao") ||
			stemLower.Contains("_height"))
		{
			item.options.texture.usage = TextureUsage::DataMask;
		}
	}

	stagedImports.Push(Move(item));
}

void Editor::OpenImportModal()
{
	if (!ProjectManager::HasActiveProject() || stagedImports.Empty()) { return; }

	SetEntityHidden(saveMenuBackdrop, true);
	SetEntityHidden(loadMenuBackdrop, true);
	SetEntityHidden(projectSettingsBackdrop, true);
	SetEntityHidden(exportMenuBackdrop, true);
	SetEntityHidden(tilesetEditorBackdrop, true);
	SetEntityHidden(prefabEditorBackdrop, true);
	SetEntityHidden(animatorEditorBackdrop, true);

	selectedImportIndex = Math::Clamp(selectedImportIndex, 0, (I32)stagedImports.Size() - 1);
	savedImportListScrollY = 0.0f;
	savedImportPropScrollY = 0.0f;
	importListScrollViewport = {};
	importPropScrollViewport = {};

	SetEntityHidden(importMenuBackdrop, false);
	importModalDirty = true;
}

void Editor::BuildImportModal()
{
	importModalDirty = false;

	if (importListScrollViewport.Valid() && Registry::IsAlive(importListScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(importListScrollViewport.Id()))
	{
		savedImportListScrollY = Registry::GetComponent<UIScrollArea>(importListScrollViewport.Id()).scrollOffset.y;
	}
	if (importPropScrollViewport.Valid() && Registry::IsAlive(importPropScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(importPropScrollViewport.Id()))
	{
		savedImportPropScrollY = Registry::GetComponent<UIScrollArea>(importPropScrollViewport.Id()).scrollOffset.y;
	}
	importListScrollViewport = {};
	importPropScrollViewport = {};

	UI::DestroyChildren(importMenuBackdrop);
	if (!ProjectManager::HasActiveProject()) { return; }

	if (stagedImports.Empty())
	{
		SetEntityHidden(importMenuBackdrop, true);
		return;
	}

	selectedImportIndex = Math::Clamp(selectedImportIndex, 0, (I32)stagedImports.Size() - 1);

	Vector2 vp = UI::WindowSize();
	F32 cardW = Math::Clamp(vp.x - 32.0f, 600.0f, 820.0f);
	F32 cardH = Math::Clamp(vp.y - 36.0f, 440.0f, 600.0f);
	F32 pad = 16.0f;

	importMenuCard = UI::CreatePanel(
		{ { (vp.x - cardW) * 0.5f, (vp.y - cardH) * 0.5f }, { cardW, cardH } },
		ColSurfaceAlt, importMenuBackdrop
	);
	SetPanelBorder(importMenuCard, 1.0f, ColBorderSubtle, 8.0f);

	String titleStr(FORMAT, "Import Assets (", stagedImports.Size(), " queued)");
	Entity title = UI::CreateText(
		{ { pad, 12_px }, { cardW - pad * 2.0f, 26_px } },
		titleStr, 20_px, false, true, ColTextPrimary, importMenuCard
	);
	title.AddComponent<UIIgnoreHitTest>();

	const F32 bodyTop = 46.0f;
	const F32 footerH = 48.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.40f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity listBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, ColSurface, importMenuCard);
	SetPanelBorder(listBox, 1.0f, ColBorderSubtle, 5.0f);

	const F32 addBtnBarH = 36.0f;
	ScrollAreaEntities listScroll = UI::CreateScrollArea(
		{ { 0_px, 0_px }, { 100_pw, Math::Max(60.0f, bodyH - addBtnBarH) } }, listBox, true
	);
	importListScrollViewport = listScroll.viewport;
	if (savedImportListScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(listScroll.viewport.Id()).scrollOffset.y = savedImportListScrollY;
	}

	const F32 rowW = Math::Max(80.0f, leftW - 22.0f);
	F32 ly = 6.0f;
	for (U32 i = 0; i < (U32)stagedImports.Size(); ++i)
	{
		const StagedImportItem& item = stagedImports[i];
		const bool isSelected = ((I32)i == selectedImportIndex);

		Color rowBg = isSelected ? ColButtonActive : ColSurfaceAlt;
		Button rowBtn = UI::CreateButton({ { 6_px, ly }, { rowW - 28.0f, 32_px } }, "", rowBg, listScroll.content, true, true);
		UIPanel& rp = Registry::GetComponent<UIPanel>(rowBtn.entity.Id());
		rp.borderThickness = isSelected ? 1.5f : 1.0f;
		rp.borderColor = isSelected ? ColSelectionGold : ColBorderSubtle;

		String label(FORMAT, ImportTypeBadge(item.type, item.isCookedCopy), " ", item.sourcePath.FilenameView());
		Entity lbl = UI::CreateText({ { 8_px, 0_px }, { Math::Max(40.0f, rowW - 44.0f), 32_px } },
			label, 12_px, false, true, ColTextPrimary, rowBtn.entity);
		lbl.GetComponent<UIText>().verticalCenter = true;
		lbl.AddComponent<UIIgnoreHitTest>();

		rowBtn.interactable.onClickName = String(FORMAT, "Imp_Sel_", i);
		UI::RegisterAction(rowBtn.interactable.onClickName, [i]() {
			selectedImportIndex = (I32)i;
			savedImportPropScrollY = 0.0f;
			importModalDirty = true;
		});

		Button remBtn = UI::CreateButton({ { 6.0f + rowW - 24.0f, ly + 3.0f }, { 24_px, 26_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, listScroll.content, true, true);
		remBtn.interactable.onClickName = String(FORMAT, "Imp_Rem_", i);
		UI::RegisterAction(remBtn.interactable.onClickName, [i]() {
			if (i < stagedImports.Size())
			{
				stagedImports.Remove(i);
				if (selectedImportIndex >= (I32)stagedImports.Size())
				{
					selectedImportIndex = Math::Max(0, (I32)stagedImports.Size() - 1);
				}
				importModalDirty = true;
			}
		});

		ly += 38.0f;
	}

	Button addMoreBtn = UI::CreateButton(
		{ { 6_px, bodyH - addBtnBarH + 4.0f }, { Math::Max(60.0f, leftW - 12.0f), 28_px } },
		"+ Add Files...", ColButtonIdle, listBox, true, true
	);
	addMoreBtn.interactable.onClickName = "Imp_AddMore";
	UI::RegisterAction("Imp_AddMore", []() {
		Vector<Path> more = Platform::OpenAssetFilesDialog();
		for (const Path& p : more) { StageImportPath(p, {}); }
		if (!more.Empty()) { importModalDirty = true; }
	});

	Entity propBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, ColSurface, importMenuCard);
	SetPanelBorder(propBox, 1.0f, ColBorderSubtle, 5.0f);

	ScrollAreaEntities propScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, propBox, true);
	importPropScrollViewport = propScroll.viewport;
	if (savedImportPropScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(propScroll.viewport.Id()).scrollOffset.y = savedImportPropScrollY;
	}

	StagedImportItem& active = stagedImports[selectedImportIndex];
	const F32 propPad = 12.0f;
	const F32 propW = Math::Max(160.0f, rightW - propPad * 2.0f - 10.0f);
	F32 y = 8.0f;

	Entity fileHdr = UI::CreateText({ { propPad, y }, { propW, 20_px } },
		String(active.sourcePath.FilenameView()), 15_px, false, true, ColTextPrimary, propScroll.content);
	fileHdr.AddComponent<UIIgnoreHitTest>();
	y += 22.0f;

	String dstPreview = "Target: " + BuildPreviewVirtualPath(active.sourcePath, active.type, active.options.subFolder);
	Entity dstTxt = UI::CreateText({ { propPad, y }, { propW, 18_px } },
		dstPreview, 12_px, false, true, ColTextMuted, propScroll.content);
	dstTxt.AddComponent<UIIgnoreHitTest>();
	y += 24.0f;

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Destination Subfolder (optional, e.g. tiles)", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	Entity subIn = UI::CreateTextInput({ { propPad, y }, { propW, 30_px } }, propScroll.content, true);
	SetTextInputValue(subIn, active.options.subFolder, "Root folder (leave empty)...");
	Registry::GetComponent<UITextInput>(subIn.Id()).onChangeName = "Imp_SubFolderChanged";
	UI::RegisterAction("Imp_SubFolderChanged", [subIn]() {
		if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size() && Registry::IsAlive(subIn.Id()))
		{
			stagedImports[selectedImportIndex].options.subFolder = Registry::GetComponent<UITextInput>(subIn.Id()).text;
		}
	});
	y += 38.0f;

	UI::CreatePanel({ { propPad, y }, { propW, 1_px } }, ColBorderSubtle, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 10.0f;

	if (active.isCookedCopy)
	{
		Entity note = UI::CreateText({ { propPad, y }, { propW, 48_px } },
			"Pre-cooked Nihility asset. It will be copied directly into your project's assets folder.",
			13_px, true, false, ColTextMuted, propScroll.content);
		note.AddComponent<UIIgnoreHitTest>();
		y += 56.0f;
	}
	else if (active.type == AssetType::Texture)
	{
		TextureImportOptions& tex = active.options.texture;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Texture Usage & Color Space", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		F32 thirdW = (propW - 12.0f) / 3.0f;
		auto MakeUsageBtn = [&](U32 idx, const char* lbl, TextureUsage u) {
			Button b = UI::CreateButton(
				{ { propPad + (thirdW + 6.0f) * (F32)idx, y }, { thirdW, 28_px } },
				lbl, (tex.usage == u) ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_TexUsage_", idx);
			UI::RegisterAction(b.interactable.onClickName, [u]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.texture.usage = u;
					importModalDirty = true;
				}
			});
		};
		MakeUsageBtn(0, "Color (sRGB)", TextureUsage::Color);
		MakeUsageBtn(1, "Normal Map", TextureUsage::NormalMap);
		MakeUsageBtn(2, "Data / Mask", TextureUsage::DataMask);
		y += 34.0f;

		const char* usageHint = (tex.usage == TextureUsage::Color)
			? "BC7 sRGB with perceptual weights (albedo, sprites, tiles, UI)."
			: (tex.usage == TextureUsage::NormalMap)
				? "BC7 UNORM (linear) with linear weights for tangent-space normal maps."
				: "BC7 UNORM (linear) with linear weights for masks, roughness, or data.";
		UI::CreateText({ { propPad, y }, { propW, 18_px } }, usageHint, 12_px, false, true, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 24.0f;

		F32 halfW = (propW - 6.0f) * 0.5f;
		Button pixPreset = UI::CreateButton({ { propPad, y }, { halfW, 26_px } }, "Preset: Pixel Art", ColButtonIdle, propScroll.content, true, true);
		pixPreset.interactable.onClickName = "Imp_PresetPixel";
		UI::RegisterAction("Imp_PresetPixel", []() {
			if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
			{
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.filterMode = FilterMode::Point;
				t.mipMapSampleMode = MipMapSampleMode::Nearest;
				t.edgeSampleMode = EdgeSampleMode::ClampToEdge;
				importModalDirty = true;
			}
		});

		Button smoothPreset = UI::CreateButton({ { propPad + halfW + 6.0f, y }, { halfW, 26_px } }, "Preset: Smooth / Tiled", ColButtonIdle, propScroll.content, true, true);
		smoothPreset.interactable.onClickName = "Imp_PresetSmooth";
		UI::RegisterAction("Imp_PresetSmooth", []() {
			if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
			{
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.filterMode = FilterMode::Linear;
				t.mipMapSampleMode = MipMapSampleMode::Linear;
				t.edgeSampleMode = EdgeSampleMode::Repeat;
				importModalDirty = true;
			}
		});
		y += 34.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "SAMPLER SETTINGS", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto AddCycleRow = [&](const String& key, const String& label, Function<void()> onPrev, Function<void()> onNext) {
			Button prevBtn = UI::CreateButton({ { propPad, y }, { 26_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
			prevBtn.interactable.onClickName = "Imp_Prev_" + key;
			UI::RegisterAction(prevBtn.interactable.onClickName, Move(onPrev));

			Entity valTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
				label, 12_px, false, true, ColTextPrimary, propScroll.content);
			valTxt.GetComponent<UIText>().verticalCenter = true;
			valTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
			valTxt.AddComponent<UIIgnoreHitTest>();

			Button nextBtn = UI::CreateButton({ { propPad + propW - 26.0f, y }, { 26_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
			nextBtn.interactable.onClickName = "Imp_Next_" + key;
			UI::RegisterAction(nextBtn.interactable.onClickName, Move(onNext));

			y += 32.0f;
		};

		AddCycleRow("Filter", String("Filter: ") + FilterModeName(tex.filterMode),
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.filterMode = (t.filterMode == FilterMode::Point) ? FilterMode::Linear : FilterMode::Point;
				importModalDirty = true;
			},
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.filterMode = (t.filterMode == FilterMode::Point) ? FilterMode::Linear : FilterMode::Point;
				importModalDirty = true;
			});

		AddCycleRow("MipMode", String("Mipmap Filter: ") + MipModeName(tex.mipMapSampleMode),
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.mipMapSampleMode = (t.mipMapSampleMode == MipMapSampleMode::Nearest) ? MipMapSampleMode::Linear : MipMapSampleMode::Nearest;
				importModalDirty = true;
			},
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.mipMapSampleMode = (t.mipMapSampleMode == MipMapSampleMode::Nearest) ? MipMapSampleMode::Linear : MipMapSampleMode::Nearest;
				importModalDirty = true;
			});

		AddCycleRow("EdgeMode", String("Wrap / Edge: ") + EdgeModeName(tex.edgeSampleMode),
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.edgeSampleMode = CycleEdgeMode(t.edgeSampleMode, -1);
				importModalDirty = true;
			},
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.edgeSampleMode = CycleEdgeMode(t.edgeSampleMode, 1);
				importModalDirty = true;
			});

		AddCycleRow("BorderCol", String("Border Color: ") + BorderColorName(tex.borderColor),
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.borderColor = CycleBorderColor(t.borderColor, -1);
				importModalDirty = true;
			},
			[]() {
				TextureImportOptions& t = stagedImports[selectedImportIndex].options.texture;
				t.borderColor = CycleBorderColor(t.borderColor, 1);
				importModalDirty = true;
			});

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "BC7 Compression Quality", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto MakeQualBtn = [&](U32 idx, const char* lbl, U32 uber) {
			Button b = UI::CreateButton(
				{ { propPad + (thirdW + 6.0f) * (F32)idx, y }, { thirdW, 26_px } },
				lbl, (tex.compressionQuality == uber) ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_TexQual_", idx);
			UI::RegisterAction(b.interactable.onClickName, [uber]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.texture.compressionQuality = uber;
					importModalDirty = true;
				}
			});
		};
		MakeQualBtn(0, "Fast", 0);
		MakeQualBtn(1, "Balanced", 2);
		MakeQualBtn(2, "High", 4);
		y += 34.0f;

		Entity mipCb = UI::CreateCheckbox({ { propPad, y }, { 18_px, 18_px } }, "Generate Mipmaps", tex.generateMipmaps, propScroll.content, true);
		Registry::GetComponent<UICheckbox>(mipCb.Id()).onToggleName = "Imp_TexMips";
		UI::RegisterAction("Imp_TexMips", [mipCb]() {
			if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size() && Registry::IsAlive(mipCb.Id()))
			{
				stagedImports[selectedImportIndex].options.texture.generateMipmaps = Registry::GetComponent<UICheckbox>(mipCb.Id()).checked;
			}
		});
		y += 28.0f;
	}
	else if (active.type == AssetType::Audio)
	{
		AudioImportOptions& aud = active.options.audio;
		F32 thirdW = (propW - 12.0f) / 3.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Audio Encoding Mode", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto MakeAudModeBtn = [&](U32 idx, const char* lbl, AudioImportMode m) {
			Button b = UI::CreateButton(
				{ { propPad + (thirdW + 6.0f) * (F32)idx, y }, { thirdW, 28_px } },
				lbl, (aud.mode == m) ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_AudMode_", idx);
			UI::RegisterAction(b.interactable.onClickName, [m]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.audio.mode = m;
					importModalDirty = true;
				}
			});
		};
		MakeAudModeBtn(0, "Auto", AudioImportMode::Auto);
		MakeAudModeBtn(1, "PCM (SFX)", AudioImportMode::ForcePCM);
		MakeAudModeBtn(2, "Vorbis", AudioImportMode::ForceVorbis);
		y += 36.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Vorbis Quality (when streaming)", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto MakeVorbisQBtn = [&](U32 idx, const char* lbl, F32 q) {
			bool activeQ = Math::Abs(aud.vorbisQuality - q) < 0.05f;
			Button b = UI::CreateButton(
				{ { propPad + (thirdW + 6.0f) * (F32)idx, y }, { thirdW, 26_px } },
				lbl, activeQ ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_AudQual_", idx);
			UI::RegisterAction(b.interactable.onClickName, [q]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.audio.vorbisQuality = q;
					importModalDirty = true;
				}
			});
		};
		MakeVorbisQBtn(0, "Low (0.3)", 0.3f);
		MakeVorbisQBtn(1, "Med (0.5)", 0.5f);
		MakeVorbisQBtn(2, "High (0.8)", 0.8f);
		y += 36.0f;
	}
	else if (active.type == AssetType::Font)
	{
		FontImportOptions& fnt = active.options.font;
		F32 thirdW = (propW - 12.0f) / 3.0f;
		F32 halfW = (propW - 6.0f) * 0.5f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "MTSDF Glyph Resolution", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto MakeFontSizeBtn = [&](U32 idx, const char* lbl, U8 sz) {
			Button b = UI::CreateButton(
				{ { propPad + (thirdW + 6.0f) * (F32)idx, y }, { thirdW, 28_px } },
				lbl, (fnt.glyphSize == sz) ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_FontSz_", idx);
			UI::RegisterAction(b.interactable.onClickName, [sz]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.font.glyphSize = sz;
					importModalDirty = true;
				}
			});
		};
		MakeFontSizeBtn(0, "32 px", 32);
		MakeFontSizeBtn(1, "48 px", 48);
		MakeFontSizeBtn(2, "64 px", 64);
		y += 36.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "MTSDF Pixel Range", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		auto MakeFontRangeBtn = [&](U32 idx, const char* lbl, F32 r) {
			bool activeR = Math::Abs(fnt.pxRange - r) < 0.2f;
			Button b = UI::CreateButton(
				{ { propPad + (halfW + 6.0f) * (F32)idx, y }, { halfW, 26_px } },
				lbl, activeR ? ColButtonActive : ColButtonIdle, propScroll.content, true, true
			);
			b.interactable.onClickName = String(FORMAT, "Imp_FontRng_", idx);
			UI::RegisterAction(b.interactable.onClickName, [r]() {
				if (selectedImportIndex >= 0 && selectedImportIndex < (I32)stagedImports.Size())
				{
					stagedImports[selectedImportIndex].options.font.pxRange = r;
					importModalDirty = true;
				}
			});
		};
		MakeFontRangeBtn(0, "4.0 px (Standard)", 4.0f);
		MakeFontRangeBtn(1, "6.0 px (Wide)", 6.0f);
		y += 36.0f;
	}

	if (stagedImports.Size() > 1)
	{
		UI::CreatePanel({ { propPad, y }, { propW, 1_px } }, ColBorderSubtle, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 10.0f;

		Button applyAllBtn = UI::CreateButton({ { propPad, y }, { propW, 28_px } }, "Apply Settings & Subfolder to All Queued", ColButtonIdle, propScroll.content, true, true);
		applyAllBtn.interactable.onClickName = "Imp_ApplyAll";
		UI::RegisterAction("Imp_ApplyAll", []() {
			if (selectedImportIndex < 0 || selectedImportIndex >= (I32)stagedImports.Size()) { return; }
			const StagedImportItem src = stagedImports[selectedImportIndex];
			for (StagedImportItem& dst : stagedImports)
			{
				dst.options.subFolder = src.options.subFolder;
				if (dst.type == src.type)
				{
					dst.options.texture = src.options.texture;
					dst.options.audio = src.options.audio;
					dst.options.font = src.options.font;
				}
			}
			SetStatusToast("Applied import settings to all queued assets.");
			importModalDirty = true;
		});
		y += 36.0f;
	}

	UI::CreateContainer({ { propPad, y }, { propW, 8_px } }, propScroll.content).AddComponent<UIIgnoreHitTest>();

	F32 footY = cardH - footerH + 6.0f;
	F32 footBtnW = 148.0f;

	String importBtnLbl(FORMAT, "Import (", stagedImports.Size(), ")");
	Button confirmBtn = UI::CreateButton({ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 34_px } }, importBtnLbl, ColPlayActive, importMenuCard, true, true);
	confirmBtn.interactable.onClickName = "Imp_Confirm";
	UI::RegisterAction("Imp_Confirm", []() {
		U32 count = (U32)stagedImports.Size();
		for (StagedImportItem& item : stagedImports)
		{
			importQueue.Push({ Move(item.sourcePath), Move(item.options) });
		}
		stagedImports.Clear();
		UI::ClearFocus();
		SetEntityHidden(importMenuBackdrop, true);
		if (count > 0)
		{
			SetStatusToast(String(FORMAT, "Importing ", count, " asset(s)..."));
		}
	});

	Button cancelBtn = UI::CreateButton({ { cardW - pad - footBtnW, footY }, { footBtnW, 34_px } }, "Cancel", ColButtonIdle, importMenuCard, true, true);
	cancelBtn.interactable.onClickName = "Imp_Cancel";
	UI::RegisterAction("Imp_Cancel", []() {
		stagedImports.Clear();
		UI::ClearFocus();
		SetEntityHidden(importMenuBackdrop, true);
	});

	MarkSubtreeNoSerialization(importMenuBackdrop);
	if (!Registry::HasComponent<UIHidden>(importMenuBackdrop.Id()))
	{
		UI::BringWindowToFront(importMenuBackdrop.Id());
	}
}

void Editor::ProcessFileDrops()
{
	Vector<FileDropEvent> drops = Platform::ConsumeFileDrops();
	if (drops.Empty()) { return; }

	const bool hasProject = ProjectManager::HasActiveProject();
	const U64 stagedBefore = stagedImports.Size();

	for (const FileDropEvent& drop : drops)
	{
		Entity targetEntity;
		DropZone zone = HitTestDropZone(drop.clientPosition, targetEntity);

		for (const Path& droppedPath : drop.paths)
		{
			if (FileSystem::IsFile(droppedPath) && droppedPath.ExtensionView() == ".proj")
			{
				ProjectManager::RequestOpen(droppedPath);
				return;
			}

			if (!hasProject)
			{
				Logger::Warn("Editor: open a project before importing '", droppedPath.FilenameView(), "'");
				continue;
			}

			if (FileSystem::IsDirectory(droppedPath))
			{
				String rootFolderName(droppedPath.FilenameView());
				for (const DirectoryEntry& entry : FileSystem::WalkDirectory(droppedPath))
				{
					if (!entry.isRegularFile) { continue; }

					if (zone == DropZone::TilePalette) { StageImportPath(entry.path, "tiles"); }
					else
					{
						Path relParent = FileSystem::Relative(entry.path.ParentPath(), droppedPath);
						String sub = (!relParent.Empty() && relParent != ".")
							? String(FORMAT, rootFolderName, "/", relParent.GenericString())
							: rootFolderName;

						StageImportPath(entry.path, sub);
					}
				}
			}
			else if (FileSystem::IsFile(droppedPath))
			{
				if (zone == DropZone::TilePalette) { StageImportPath(droppedPath, "tiles"); }
				else { StageImportPath(droppedPath, {}); }
			}
		}
	}

	if (stagedImports.Size() > stagedBefore)
	{
		OpenImportModal();
	}
}

void Editor::PumpImportQueue()
{
	if (!ProjectManager::HasActiveProject())
	{
		importQueue.Clear();
		return;
	}

	constexpr U32 MaxImportsPerFrame = 8;
	for (U32 i = 0; i < MaxImportsPerFrame && !importQueue.Empty(); ++i)
	{
		PendingImport item = Move(importQueue.Front());
		importQueue.Pop();
		Resources::ImportAsset(item.sourcePath, item.options);
	}
}
