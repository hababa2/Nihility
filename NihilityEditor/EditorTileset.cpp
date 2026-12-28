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

void Editor::ClearVisualTilePalette()
{
	if (visualPaletteScroll.content.Valid())
	{
		UI::DestroyChildren(visualPaletteScroll.content);
	}

	if (visualPaletteScroll.viewport.Valid() && Registry::HasComponent<UIScrollArea>(visualPaletteScroll.viewport.Id()))
	{
		UIScrollArea& scroll = Registry::GetComponent<UIScrollArea>(visualPaletteScroll.viewport.Id());
		scroll.scrollOffset = { 0.0f, scroll.padding };
	}

	visualPaletteButtons.Clear();
	tilesetTileButtons.Clear();
	tilesetTerrainButtons.Clear();
	loadedTileTextures.Clear();
	paletteDirty = false;
}

void Editor::RebuildVisualTilePalette()
{
	AssetId previousTextureSelection = selectedTextureId;
	ClearVisualTilePalette();

	if (!visualPaletteScroll.content.Valid() || !ProjectManager::HasActiveProject()) { return; }

	TilesetManager::LoadAllProjectTilesets();

	std::shared_ptr<Tileset> activeTileset;
	if (activeTilesetId != InvalidAssetId)
	{
		activeTileset = TilesetManager::Get(activeTilesetId);
		if (!activeTileset)
		{
			activeTilesetId = InvalidAssetId;
		}
	}

	if (paletteSourceLabel.Valid() && Registry::IsAlive(paletteSourceLabel.Id()))
	{
		Registry::GetComponent<UIText>(paletteSourceLabel.Id()).text =
			activeTileset ? activeTileset->name : String("Single Textures");
	}

	constexpr F32 Gap = 6.0f;
	constexpr F32 SidePad = 10.0f;

	F32 panelW = (lastPaletteWidth > 40.0f) ? lastPaletteWidth : 240.0f;
	F32 usableW = Math::Max(56.0f, panelW - SidePad * 2.0f - 10.0f);

	if (activeTileset)
	{
		std::shared_ptr<Texture> sheetTex = Resources::Load<Texture>(activeTileset->textureId);
		if (sheetTex) { loadedTileTextures.Push(sheetTex); }

		F32 y = 4.0f;

		if (!activeTileset->terrains.Empty())
		{
			Entity terrHdr = UI::CreateText({ { SidePad, y }, { usableW, 18_px } },
				"AUTOTILE TERRAINS", 12_px, false, false, ColTextMuted, visualPaletteScroll.content);
			terrHdr.AddComponent<UIIgnoreHitTest>();
			terrHdr.AddComponent<NoSerialization>();
			y += 22.0f;

			for (U16 ti = 0; ti < (U16)activeTileset->terrains.Size(); ++ti)
			{
				const TerrainRuleSet& terrain = activeTileset->terrains[ti];
				String modeBadge = (terrain.mode == AutotileMode::Bitmask4) ? " [4-bit]" : " [47]";

				Button rowBtn = UI::CreateButton(
					{ { SidePad, y }, { usableW, 38_px } },
					"", ColSurfaceAlt, visualPaletteScroll.content, true, true
				);
				UIPanel& rowPanel = Registry::GetComponent<UIPanel>(rowBtn.entity.Id());
				rowPanel.cornerRadius = 4.0f;
				rowPanel.borderThickness = 1.5f;
				rowPanel.borderColor = ColBorderSubtle;

				Entity iconPanel = UI::CreatePanel({ { 5_px, 5_px }, { 28_px, 28_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, rowBtn.entity);
				iconPanel.AddComponent<UIIgnoreHitTest>();
				iconPanel.AddComponent<NoSerialization>();
				if (activeTileset->textureId != InvalidAssetId)
				{
					Vector2 uvMin, uvMax;
					activeTileset->GetTileUV(terrain.iconTile, uvMin, uvMax);
					UIPanel& ip = Registry::GetComponent<UIPanel>(iconPanel.Id());
					ip.SetTextureRegion(activeTileset->textureId, uvMin, uvMax);
					ip.cornerRadius = 2.0f;
				}

				Entity nameTxt = UI::CreateText(
					{ { 40_px, 0_px }, { Math::Max(40.0f, usableW - 46.0f), 38_px } },
					terrain.name + modeBadge, 13_px, false, true, ColTextPrimary, rowBtn.entity
				);
				nameTxt.GetComponent<UIText>().verticalCenter = true;
				nameTxt.AddComponent<UIIgnoreHitTest>();
				nameTxt.AddComponent<NoSerialization>();

				rowBtn.interactable.onClickName = String(FORMAT, "Palette_Terrain_", ti);
				UI::RegisterAction(rowBtn.interactable.onClickName, [ti]() {
					visualBrushMode = VisualBrushMode::TilesetTerrain;
					selectedTerrainId = ti;
					activeTool = EditorTool::Brush;
					UpdatePaletteSelectionVisuals();
					RefreshButtonHighlights();
				});

				tilesetTerrainButtons.Push({ ti, rowBtn.entity });
				y += 44.0f;
			}

			y += 6.0f;
		}

		Entity tilesHdr = UI::CreateText({ { SidePad, y }, { usableW, 18_px } },
			"TILESET CELLS", 12_px, false, false, ColTextMuted, visualPaletteScroll.content);
		tilesHdr.AddComponent<UIIgnoreHitTest>();
		tilesHdr.AddComponent<NoSerialization>();
		y += 22.0f;

		constexpr F32 CellPx = 42.0f;
		constexpr U32 PalettePageSize = 192;
		U32 cols = Math::Max(1u, (U32)Math::FloorF((usableW + Gap) / (CellPx + Gap)));
		U32 count = activeTileset->TileCount();
		U32 pageCount = (count == 0) ? 1u : ((count + PalettePageSize - 1) / PalettePageSize);
		paletteTilePage = Math::Min(paletteTilePage, pageCount - 1);
		U32 pageStart = paletteTilePage * PalettePageSize;
		U32 pageEnd = Math::Min(count, pageStart + PalettePageSize);

		if (pageCount > 1)
		{
			Button prevPage = UI::CreateButton({ { SidePad, y }, { 26_px, 24_px } }, "<", ColButtonIdle, visualPaletteScroll.content, true, true);
			prevPage.interactable.onClickName = "Palette_TSPagePrev";
			UI::RegisterAction("Palette_TSPagePrev", []() {
				if (paletteTilePage > 0) { --paletteTilePage; paletteDirty = true; }
			});

			String pageLbl(FORMAT, "Page ", paletteTilePage + 1, "/", pageCount);
			Entity pageTxt = UI::CreateText({ { SidePad + 30.0f, y }, { Math::Max(40.0f, usableW - 60.0f), 24_px } },
				pageLbl, 12_px, false, true, ColTextMuted, visualPaletteScroll.content);
			pageTxt.GetComponent<UIText>().verticalCenter = true;
			pageTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
			pageTxt.AddComponent<UIIgnoreHitTest>();
			pageTxt.AddComponent<NoSerialization>();

			Button nextPage = UI::CreateButton({ { SidePad + usableW - 26.0f, y }, { 26_px, 24_px } }, ">", ColButtonIdle, visualPaletteScroll.content, true, true);
			nextPage.interactable.onClickName = "Palette_TSPageNext";
			UI::RegisterAction("Palette_TSPageNext", [pageCount]() {
				if (paletteTilePage + 1 < pageCount) { ++paletteTilePage; paletteDirty = true; }
			});

			y += 28.0f;
		}

		for (U32 idx = pageStart; idx < pageEnd; ++idx)
		{
			U32 localIdx = idx - pageStart;
			U32 c = localIdx % cols;
			U32 r = localIdx / cols;
			F32 x = SidePad + c * (CellPx + Gap);
			F32 cy = y + r * (CellPx + Gap);

			U16 tileIdx = static_cast<U16>(idx);
			Button cellBtn = UI::CreateButton(
				{ { x, cy }, { CellPx, CellPx } },
				"", { 1.0f, 1.0f, 1.0f, 1.0f }, visualPaletteScroll.content, true, true
			);

			Vector2 uvMin, uvMax;
			activeTileset->GetTileUV(tileIdx, uvMin, uvMax);
			UIPanel& panel = Registry::GetComponent<UIPanel>(cellBtn.entity.Id());
			if (activeTileset->textureId != InvalidAssetId)
			{
				panel.SetTextureRegion(activeTileset->textureId, uvMin, uvMax);
			}
			panel.cornerRadius = 3.0f;
			panel.borderThickness = 1.0f;
			panel.borderColor = ColBorderSubtle;

			cellBtn.interactable.onClickName = String(FORMAT, "Palette_TSCell_", idx);
			UI::RegisterAction(cellBtn.interactable.onClickName, [tileIdx]() {
				visualBrushMode = VisualBrushMode::TilesetTile;
				selectedTilesetTileIndex = tileIdx;
				activeTool = EditorTool::Brush;
				UpdatePaletteSelectionVisuals();
				RefreshButtonHighlights();
			});

			tilesetTileButtons.Push({ tileIdx, cellBtn.entity });
		}

		MarkSubtreeNoSerialization(visualPaletteScroll.content);
		UpdatePaletteSelectionVisuals();
		return;
	}

	selectedTextureId = U32_MAX;
	Vector<AssetEntry> textureAssets = AssetRegistry::GetAssetsByType(AssetType::Texture);

	constexpr F32 TileSizePx = 56.0f;
	U32 cols = Math::Max(1u, (U32)Math::FloorF((usableW + Gap) / (TileSizePx + Gap)));

	U32 tileIndex = 0;
	for (const AssetEntry& entry : textureAssets)
	{
		std::shared_ptr<Texture> tex = Resources::Load<Texture>(entry.id);
		if (!tex) { continue; }

		loadedTileTextures.Push(tex);

		U32 col = tileIndex % cols;
		U32 row = tileIndex / cols;
		F32 x = SidePad + col * (TileSizePx + Gap);
		F32 y = 4.0f + row * (TileSizePx + Gap);

		const AssetId assetId = entry.id;
		Button tileBtn = UI::CreateButton(
			{ { x, y }, { TileSizePx, TileSizePx } },
			"", { 1.0f, 1.0f, 1.0f, 1.0f }, visualPaletteScroll.content, true, true
		);

		UIPanel& panel = Registry::GetComponent<UIPanel>(tileBtn.entity.Id());
		panel.SetTexture(entry.id);
		panel.cornerRadius = 4.0f;
		panel.borderThickness = 1.5f;
		panel.borderColor = ColBorderSubtle;

		String idxStr(FORMAT, tileIndex);
		tileBtn.interactable.onClickName = "Palette_Tile_Click_" + idxStr;
		tileBtn.interactable.onHoverEnterName = "Palette_Tile_Hover_" + idxStr;
		tileBtn.interactable.onHoverExitName = "Palette_Tile_Exit_" + idxStr;

		UI::RegisterAction(tileBtn.interactable.onClickName, [assetId]() {
			visualBrushMode = VisualBrushMode::SingleTexture;
			selectedTextureId = assetId;
			activeTool = EditorTool::Brush;
			UpdatePaletteSelectionVisuals();
			RefreshButtonHighlights();
		});

		Entity btnEntity = tileBtn.entity;
		UI::RegisterAction(tileBtn.interactable.onHoverEnterName, [btnEntity]() {
			if (Registry::IsAlive(btnEntity.Id()))
			{
				Registry::GetComponent<UIPanel>(btnEntity.Id()).color = { 0.84f, 0.84f, 0.88f, 1.0f };
			}
		});

		UI::RegisterAction(tileBtn.interactable.onHoverExitName, [btnEntity]() {
			if (Registry::IsAlive(btnEntity.Id()))
			{
				Registry::GetComponent<UIPanel>(btnEntity.Id()).color = { 1.0f, 1.0f, 1.0f, 1.0f };
			}
		});

		visualPaletteButtons.Push({ assetId, tileBtn.entity });
		if (assetId == previousTextureSelection)
		{
			selectedTextureId = previousTextureSelection;
		}
		++tileIndex;
	}

	if (tileIndex == 0)
	{
		Entity emptyLabel = UI::CreateText(
			{ { SidePad, 8_px }, { usableW, 60_px } },
			"No textures yet. Drag & drop PNG/JPG files here to import, or click '+ Set' to create a tileset.",
			14_px, true, false, ColTextMuted, visualPaletteScroll.content
		);
		emptyLabel.AddComponent<UIIgnoreHitTest>();
		emptyLabel.AddComponent<NoSerialization>();
	}

	MarkSubtreeNoSerialization(visualPaletteScroll.content);
	UpdatePaletteSelectionVisuals();
}

void Editor::RebuildCollisionPalette()
{
	if (!collisionPaletteScroll.content.Valid()) { return; }

	UI::DestroyChildren(collisionPaletteScroll.content);
	collisionPaletteButtons.Clear();

	constexpr F32 Gap = 8.0f;
	constexpr F32 SidePad = 10.0f;
	F32 panelW = (lastPaletteWidth > 40.0f) ? lastPaletteWidth : 240.0f;
	F32 usableW = Math::Max(100.0f, panelW - SidePad * 2.0f - 10.0f);
	U32 cols = (usableW >= 180.0f) ? 2u : 1u;
	F32 btnW = (usableW - Gap * (F32)(cols - 1)) / (F32)cols;
	constexpr F32 BtnH = 38.0f;

	struct ColDef { CollisionType type; Color color; const char* label; };
	const ColDef defs[] = {
		{ CollisionType::Solid,             { 0.16f, 0.65f, 0.28f, 1.0f }, "Solid" },
		{ CollisionType::OneWay,            { 0.78f, 0.72f, 0.16f, 1.0f }, "One-Way" },
		{ CollisionType::Climbable,         { 0.20f, 0.44f, 0.85f, 1.0f }, "Climbable" },
		{ CollisionType::Fluid,             { 0.14f, 0.68f, 0.76f, 1.0f }, "Fluid" },
		{ CollisionType::Slippery,          { 0.78f, 0.82f, 0.88f, 1.0f }, "Slippery" },
		{ CollisionType::Hazard,            { 0.80f, 0.22f, 0.22f, 1.0f }, "Hazard" },
		{ CollisionType::Trigger,           { 0.68f, 0.24f, 0.76f, 1.0f }, "Trigger" },
		{ CollisionType::HalfBottom,        { 0.20f, 0.76f, 0.45f, 1.0f }, "Half Bot" },
		{ CollisionType::HalfTop,           { 0.20f, 0.76f, 0.45f, 1.0f }, "Half Top" },
		{ CollisionType::HalfLeft,          { 0.20f, 0.76f, 0.45f, 1.0f }, "Half Left" },
		{ CollisionType::HalfRight,         { 0.20f, 0.76f, 0.45f, 1.0f }, "Half Right" },
		{ CollisionType::SlopeUpRight,      { 0.46f, 0.78f, 0.22f, 1.0f }, "Slope /" },
		{ CollisionType::SlopeUpLeft,       { 0.46f, 0.78f, 0.22f, 1.0f }, "Slope \\" },
		{ CollisionType::SlopeCeilingRight, { 0.46f, 0.78f, 0.22f, 1.0f }, "Ceil /" },
		{ CollisionType::SlopeCeilingLeft,  { 0.46f, 0.78f, 0.22f, 1.0f }, "Ceil \\" }
	};

	for (U32 i = 0; i < CountOf32(defs); ++i)
	{
		U32 col = i % cols;
		U32 row = i / cols;
		F32 x = SidePad + col * (btnW + Gap);
		F32 y = 4.0f + row * (BtnH + Gap);

		Button btn = UI::CreateButton({ { x, y }, { btnW, BtnH } }, defs[i].label, defs[i].color, collisionPaletteScroll.content, true, true);
		btn.interactable.onClickName = String("Palette_Col_") + defs[i].label;

		CollisionType colType = defs[i].type;
		UI::RegisterAction(btn.interactable.onClickName, [colType]() {
			activeCollisionType = colType;
			activeTool = EditorTool::Brush;
			UpdatePaletteSelectionVisuals();
			RefreshButtonHighlights();
		});

		collisionPaletteButtons.Push({ colType, btn.entity });
	}

	MarkSubtreeNoSerialization(collisionPaletteScroll.content);
	UpdatePaletteSelectionVisuals();
}

void Editor::SyncRightPaletteMode()
{
	const bool isLight = (activeTool == EditorTool::Light);
	const bool isEntity = (activeTool == EditorTool::Entity);
	const bool isCollision = (activeLayer == TileLayer::Collision);

	SetEntityHidden(visualPaletteRoot, isCollision);
	SetEntityHidden(collisionPaletteRoot, !isCollision);

	if (rightTilesHeaderText.Valid() && Registry::IsAlive(rightTilesHeaderText.Id()))
	{
		Registry::GetComponent<UIText>(rightTilesHeaderText.Id()).text =
			isCollision ? "Collision Palette" : "Tile Palette";
	}

	const I32 desiredRightTab = isEntity ? 1 : (isLight ? 2 : 0);
	if (rightSidebarTabBar.root.Valid() && UI::GetActiveTab(rightSidebarTabBar.root) != desiredRightTab)
	{
		UI::SetActiveTab(rightSidebarTabBar.root, desiredRightTab, false);
	}

	if (isLight)
	{
		lightPaletteDirty = true;
	}
	if (isEntity)
	{
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
	}
}

Entity Editor::SpawnPointLightAt(const Vector2& worldPos)
{
	Entity lightEnt = Registry::CreateEntity(worldPos);
	PointLight& pl = lightEnt.AddComponent<PointLight>();
	pl.color = defaultLightColor;
	pl.radius = defaultLightRadius;
	pl.intensity = defaultLightIntensity;

	selectedLightEntity = lightEnt.Id();
	lightPaletteDirty = true;
	return lightEnt;
}

void Editor::DeletePointLight(U32 entityId)
{
	if (entityId == U32_MAX || !Registry::IsAlive(entityId) || !Registry::HasComponent<PointLight>(entityId))
	{
		return;
	}

	Entity e = Registry::GetEntity(entityId);
	if (e.Valid())
	{
		Registry::DestroyEntity(e);
	}

	if (selectedLightEntity == entityId)
	{
		selectedLightEntity = U32_MAX;
		draggingLight = false;
		ComponentView<PointLight> view = Registry::View<PointLight>();
		if (view.Size() > 0)
		{
			selectedLightEntity = view.GetEntity(0);
		}
	}

	lightPaletteDirty = true;
}

void Editor::RebuildLightPalette()
{
	lightPaletteDirty = false;
	lightPosXInput = {};
	lightPosYInput = {};
	lightRadiusValueText = {};
	lightIntensityValueText = {};
	lightColorPreviewPanel = {};
	lightColorRValueText = {};
	lightColorGValueText = {};
	lightColorBValueText = {};

	if (!lightPaletteScroll.content.Valid()) { return; }

	F32 savedScrollY = 0.0f;
	if (lightPaletteScroll.viewport.Valid() && Registry::IsAlive(lightPaletteScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(lightPaletteScroll.viewport.Id()))
	{
		savedScrollY = Registry::GetComponent<UIScrollArea>(lightPaletteScroll.viewport.Id()).scrollOffset.y;
	}

	UI::DestroyChildren(lightPaletteScroll.content);

	ComponentView<PointLight> view = Registry::View<PointLight>();
	const U32 lightCount = view.Size();

	if (selectedLightEntity != U32_MAX &&
		(!Registry::IsAlive(selectedLightEntity) || !Registry::HasComponent<PointLight>(selectedLightEntity)))
	{
		selectedLightEntity = U32_MAX;
	}
	if (selectedLightEntity == U32_MAX && lightCount > 0)
	{
		selectedLightEntity = view.GetEntity(0);
	}

	constexpr F32 SidePad = 10.0f;
	const F32 panelW = (lastPaletteWidth > 40.0f) ? lastPaletteWidth : 240.0f;
	const F32 usableW = Math::Max(120.0f, panelW - SidePad * 2.0f - 10.0f);
	F32 y = 6.0f;

	Button addBtn = UI::CreateButton({ { SidePad, y }, { usableW, 30_px } }, "+ Add Point Light", ColPlayActive, lightPaletteScroll.content, true, true);
	addBtn.interactable.onClickName = "LightEd_AddCenter";
	UI::RegisterAction("LightEd_AddCenter", []() {
		Vector2 spawnPos{ 128.0f, 128.0f };
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			spawnPos = camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		}
		SpawnPointLightAt(spawnPos);
	});
	y += 36.0f;

	Button giBtn = UI::CreateButton(
		{ { SidePad, y }, { usableW, 26_px } },
		isPreviewViewport ? "Back to Editor Viewport" : "Open Preview Viewport",
		isPreviewViewport ? ColButtonActive : ColButtonIdle,
		lightPaletteScroll.content, true, true
	);
	giBtn.interactable.onClickName = "LightEd_ToggleGI";
	UI::RegisterAction("LightEd_ToggleGI", []() {
		isPreviewViewport = !isPreviewViewport;
		UI::SetActiveTab(viewportTabBar.root, isPreviewViewport ? 1 : 0, false);
		SyncViewportMode();
		lightPaletteDirty = true;
	});
	y += 32.0f;

	Entity hintTxt = UI::CreateText(
		{ { SidePad, y }, { usableW, 32_px } },
		"LMB: Place / Drag  |  Shift: Snap\nRMB or Del: Delete light",
		11_px, true, false, ColTextMuted, lightPaletteScroll.content
	);
	hintTxt.AddComponent<UIIgnoreHitTest>();
	y += 36.0f;

	if (selectedLightEntity != U32_MAX && Registry::IsAlive(selectedLightEntity) && Registry::HasComponent<PointLight>(selectedLightEntity))
	{
		const U32 selId = selectedLightEntity;
		Transform2D& selTrans = Registry::GetTransform(selId);
		PointLight& selLight = Registry::GetComponent<PointLight>(selId);

		UI::CreatePanel({ { SidePad, y }, { usableW, 1_px } }, ColBorderSubtle, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 8.0f;

		Entity secHdr = UI::CreateText({ { SidePad, y }, { usableW - 56.0f, 22_px } }, "SELECTED LIGHT", 12_px, false, false, ColTextMuted, lightPaletteScroll.content);
		secHdr.GetComponent<UIText>().verticalCenter = true;
		secHdr.AddComponent<UIIgnoreHitTest>();

		Button focusBtn = UI::CreateButton({ { SidePad + usableW - 52.0f, y }, { 52_px, 22_px } }, "Focus", ColButtonIdle, lightPaletteScroll.content, true, true);
		focusBtn.interactable.onClickName = "LightEd_Focus";
		UI::RegisterAction("LightEd_Focus", [selId]() {
			if (!Registry::IsAlive(selId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
			Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			const Vector2 targetPos = Registry::GetTransform(selId).position;
			camT.position = targetPos - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		});
		y += 28.0f;

		const F32 halfW = (usableW - 6.0f) * 0.5f;
		UI::CreateText({ { SidePad, y }, { halfW, 15_px } }, "Pos X", 11_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		UI::CreateText({ { SidePad + halfW + 6.0f, y }, { halfW, 15_px } }, "Pos Y", 11_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 16.0f;

		lightPosXInput = UI::CreateTextInput({ { SidePad, y }, { halfW, 28_px } }, lightPaletteScroll.content, true);
		Registry::GetComponent<UITextInput>(lightPosXInput.Id()).type = UITextInput::InputType::Float;
		SetTextInputValue(lightPosXInput, FormatFloat(selTrans.position.x, 1), "X");
		Registry::GetComponent<UITextInput>(lightPosXInput.Id()).onChangeName = "LightEd_PosX";
		UI::RegisterAction("LightEd_PosX", [selId]() {
			if (!Registry::IsAlive(selId) || !lightPosXInput.Valid() || !Registry::IsAlive(lightPosXInput.Id())) { return; }
			const String& s = Registry::GetComponent<UITextInput>(lightPosXInput.Id()).text;
			if (!s.Empty() && s != "-" && s != "." && s != "-.")
			{
				Registry::GetTransform(selId).position.x = (F32)std::atof(s.CStr());
			}
		});

		lightPosYInput = UI::CreateTextInput({ { SidePad + halfW + 6.0f, y }, { halfW, 28_px } }, lightPaletteScroll.content, true);
		Registry::GetComponent<UITextInput>(lightPosYInput.Id()).type = UITextInput::InputType::Float;
		SetTextInputValue(lightPosYInput, FormatFloat(selTrans.position.y, 1), "Y");
		Registry::GetComponent<UITextInput>(lightPosYInput.Id()).onChangeName = "LightEd_PosY";
		UI::RegisterAction("LightEd_PosY", [selId]() {
			if (!Registry::IsAlive(selId) || !lightPosYInput.Valid() || !Registry::IsAlive(lightPosYInput.Id())) { return; }
			const String& s = Registry::GetComponent<UITextInput>(lightPosYInput.Id()).text;
			if (!s.Empty() && s != "-" && s != "." && s != "-.")
			{
				Registry::GetTransform(selId).position.y = (F32)std::atof(s.CStr());
			}
		});
		y += 36.0f;

		UI::CreateText({ { SidePad, y }, { usableW * 0.55f, 16_px } }, "Radius", 12_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		lightRadiusValueText = UI::CreateText({ { SidePad + usableW * 0.55f, y }, { usableW * 0.45f, 16_px } }, FormatFloat(selLight.radius, 0) + " px", 12_px, false, true, ColTextPrimary, lightPaletteScroll.content);
		lightRadiusValueText.GetComponent<UIText>().alignment = TextAlignment::Right;
		lightRadiusValueText.AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		Entity radiusSlider = UI::CreateSlider({ { SidePad, y }, { usableW, 14_px } }, 8.0f, 512.0f, selLight.radius, lightPaletteScroll.content, true);
		Registry::GetComponent<UISlider>(radiusSlider.Id()).onValueChangedName = "LightEd_Radius";
		UI::RegisterAction("LightEd_Radius", [selId, radiusSlider]() {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId) || !Registry::IsAlive(radiusSlider.Id())) { return; }
			F32 v = Registry::GetComponent<UISlider>(radiusSlider.Id()).value;
			Registry::GetComponent<PointLight>(selId).radius = v;
			defaultLightRadius = v;
			if (lightRadiusValueText.Valid() && Registry::IsAlive(lightRadiusValueText.Id()))
			{
				Registry::GetComponent<UIText>(lightRadiusValueText.Id()).text = FormatFloat(v, 0) + " px";
			}
		});
		y += 24.0f;

		UI::CreateText({ { SidePad, y }, { usableW * 0.55f, 16_px } }, "Intensity", 12_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		lightIntensityValueText = UI::CreateText({ { SidePad + usableW * 0.55f, y }, { usableW * 0.45f, 16_px } }, FormatFloat(selLight.intensity, 1), 12_px, false, true, ColTextPrimary, lightPaletteScroll.content);
		lightIntensityValueText.GetComponent<UIText>().alignment = TextAlignment::Right;
		lightIntensityValueText.AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		Entity intensitySlider = UI::CreateSlider({ { SidePad, y }, { usableW, 14_px } }, 0.1f, 50.0f, selLight.intensity, lightPaletteScroll.content, true);
		Registry::GetComponent<UISlider>(intensitySlider.Id()).onValueChangedName = "LightEd_Intensity";
		UI::RegisterAction("LightEd_Intensity", [selId, intensitySlider]() {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId) || !Registry::IsAlive(intensitySlider.Id())) { return; }
			F32 v = Registry::GetComponent<UISlider>(intensitySlider.Id()).value;
			Registry::GetComponent<PointLight>(selId).intensity = v;
			defaultLightIntensity = v;
			if (lightIntensityValueText.Valid() && Registry::IsAlive(lightIntensityValueText.Id()))
			{
				Registry::GetComponent<UIText>(lightIntensityValueText.Id()).text = FormatFloat(v, 1);
			}
		});
		y += 26.0f;

		UI::CreateText({ { SidePad, y }, { usableW * 0.45f, 18_px } }, "Color", 12_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		lightColorPreviewPanel = UI::CreatePanel(
			{ { SidePad + usableW * 0.45f, y }, { usableW * 0.55f, 18_px } },
			{ selLight.color.x, selLight.color.y, selLight.color.z, 1.0f },
			lightPaletteScroll.content
		);
		SetPanelBorder(lightColorPreviewPanel, 1.0f, ColBorderSubtle, 4.0f);
		lightColorPreviewPanel.AddComponent<UIIgnoreHitTest>();
		y += 24.0f;

		auto AddColorChannelSlider = [&](const char* chLabel, const String& actionName, F32 initialVal, U32 channelIdx, const Color& fillCol, Entity& outValText)
		{
			Entity chTxt = UI::CreateText({ { SidePad, y }, { 16_px, 16_px } }, chLabel, 12_px, false, false, ColTextMuted, lightPaletteScroll.content);
			chTxt.GetComponent<UIText>().verticalCenter = true;
			chTxt.AddComponent<UIIgnoreHitTest>();

			const F32 sliderW = Math::Max(40.0f, usableW - 56.0f);
			Entity sl = UI::CreateSlider({ { SidePad + 18.0f, y + 2.0f }, { sliderW, 12_px } }, 0.0f, 1.0f, initialVal, lightPaletteScroll.content, true);
			UISlider& sComp = Registry::GetComponent<UISlider>(sl.Id());
			if (sComp.fillEntity != U32_MAX && Registry::IsAlive(sComp.fillEntity))
			{
				Registry::GetComponent<UIPanel>(sComp.fillEntity).color = fillCol;
			}
			sComp.onValueChangedName = actionName;

			outValText = UI::CreateText({ { SidePad + usableW - 34.0f, y }, { 34_px, 16_px } }, FormatFloat(initialVal, 2), 11_px, false, true, ColTextPrimary, lightPaletteScroll.content);
			outValText.GetComponent<UIText>().alignment = TextAlignment::Right;
			outValText.GetComponent<UIText>().verticalCenter = true;
			outValText.AddComponent<UIIgnoreHitTest>();

			Entity valTxtEntity = outValText;
			UI::RegisterAction(actionName, [selId, sl, channelIdx, valTxtEntity]() {
				if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId) || !Registry::IsAlive(sl.Id())) { return; }
				F32 v = Registry::GetComponent<UISlider>(sl.Id()).value;
				PointLight& pl = Registry::GetComponent<PointLight>(selId);
				pl.color[channelIdx] = v;
				defaultLightColor = pl.color;
				if (valTxtEntity.Valid() && Registry::IsAlive(valTxtEntity.Id()))
				{
					Registry::GetComponent<UIText>(valTxtEntity.Id()).text = FormatFloat(v, 2);
				}
				if (lightColorPreviewPanel.Valid() && Registry::IsAlive(lightColorPreviewPanel.Id()))
				{
					Registry::GetComponent<UIPanel>(lightColorPreviewPanel.Id()).color = { pl.color.x, pl.color.y, pl.color.z, 1.0f };
				}
			});
			y += 22.0f;
		};

		AddColorChannelSlider("R", "LightEd_ColorR", selLight.color.x, 0, { 0.88f, 0.28f, 0.28f, 1.0f }, lightColorRValueText);
		AddColorChannelSlider("G", "LightEd_ColorG", selLight.color.y, 1, { 0.28f, 0.82f, 0.36f, 1.0f }, lightColorGValueText);
		AddColorChannelSlider("B", "LightEd_ColorB", selLight.color.z, 2, { 0.30f, 0.58f, 0.96f, 1.0f }, lightColorBValueText);
		y += 4.0f;

		struct LightPreset { const char* name; Vector3 color; };
		const LightPreset presets[] = {
			{ "Warm",   { 1.00f, 0.86f, 0.65f } },
			{ "White",  { 1.00f, 1.00f, 1.00f } },
			{ "Ember",  { 1.00f, 0.45f, 0.22f } },
			{ "Cyan",   { 0.35f, 0.85f, 1.00f } },
			{ "Green",  { 0.35f, 0.95f, 0.52f } },
			{ "Violet", { 0.78f, 0.42f, 1.00f } }
		};
		const F32 presetGap = 5.0f;
		const F32 presetW = (usableW - presetGap * 2.0f) / 3.0f;
		for (U32 p = 0; p < CountOf32(presets); ++p)
		{
			U32 col = p % 3;
			U32 row = p / 3;
			F32 px = SidePad + col * (presetW + presetGap);
			F32 py = y + row * 28.0f;
			Vector3 colRgb = presets[p].color;
			Button pb = UI::CreateButton({ { px, py }, { presetW, 24_px } }, presets[p].name, { colRgb.x, colRgb.y, colRgb.z, 1.0f }, lightPaletteScroll.content, true, true);
			pb.interactable.onClickName = String(FORMAT, "LightEd_Preset_", p);
			UI::RegisterAction(pb.interactable.onClickName, [selId, colRgb]() {
				if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
				Registry::GetComponent<PointLight>(selId).color = colRgb;
				defaultLightColor = colRgb;
				lightPaletteDirty = true;
			});
		}
		y += 62.0f;

		Button dupBtn = UI::CreateButton({ { SidePad, y }, { halfW, 28_px } }, "Duplicate", ColButtonIdle, lightPaletteScroll.content, true, true);
		dupBtn.interactable.onClickName = "LightEd_Duplicate";
		UI::RegisterAction("LightEd_Duplicate", [selId]() {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
			const Vector2 pos = Registry::GetTransform(selId).position + Vector2(Tilemap::UnitSize(), 0.0f);
			const PointLight src = Registry::GetComponent<PointLight>(selId);
			defaultLightColor = src.color;
			defaultLightRadius = src.radius;
			defaultLightIntensity = src.intensity;
			SpawnPointLightAt(pos);
		});

		Button delBtn = UI::CreateButton({ { SidePad + halfW + 6.0f, y }, { halfW, 28_px } }, "Delete", ColStopActive, lightPaletteScroll.content, true, true);
		delBtn.interactable.onClickName = "LightEd_DeleteSelected";
		UI::RegisterAction("LightEd_DeleteSelected", [selId]() {
			DeletePointLight(selId);
		});
		y += 36.0f;
	}

	UI::CreatePanel({ { SidePad, y }, { usableW, 1_px } }, ColBorderSubtle, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 8.0f;

	String listHdr(FORMAT, "SCENE LIGHTS (", lightCount, ")");
	UI::CreateText({ { SidePad, y }, { usableW, 18_px } }, listHdr, 12_px, false, false, ColTextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 22.0f;

	if (lightCount == 0)
	{
		Entity emptyTxt = UI::CreateText(
			{ { SidePad, y }, { usableW, 52_px } },
			"No lights in scene.\nScene renders fullbright until at least one point light is placed.",
			12_px, true, false, ColTextMuted, lightPaletteScroll.content
		);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		y += 56.0f;
	}
	else
	{
		for (U32 i = 0; i < lightCount; ++i)
		{
			U32 id = view.GetEntity(i);
			auto [pl] = view.Get(id);
			const Transform2D& trans = Registry::GetTransform(id);
			const bool isSel = (id == selectedLightEntity);

			Button rowBtn = UI::CreateButton(
				{ { SidePad, y }, { usableW - 28.0f, 30_px } },
				"", isSel ? ColButtonActive : ColSurfaceAlt, lightPaletteScroll.content, true, true
			);
			SetPanelBorder(rowBtn.entity, isSel ? 1.5f : 1.0f, isSel ? ColSelectionGold : ColBorderSubtle, 4.0f);

			Entity dot = UI::CreatePanel({ { 6_px, 8_px }, { 14_px, 14_px } }, { pl.color.x, pl.color.y, pl.color.z, 1.0f }, rowBtn.entity);
			SetPanelBorder(dot, 1.0f, ColBorderSubtle, 7.0f);
			dot.AddComponent<UIIgnoreHitTest>();

			String rowLbl(FORMAT, "Light #", i + 1, "  (", FormatFloat(trans.position.x, 0), ", ", FormatFloat(trans.position.y, 0), ")");
			Entity txt = UI::CreateText({ { 26_px, 0_px }, { Math::Max(40.0f, usableW - 60.0f), 30_px } }, rowLbl, 12_px, false, true, ColTextPrimary, rowBtn.entity);
			txt.GetComponent<UIText>().verticalCenter = true;
			txt.AddComponent<UIIgnoreHitTest>();

			rowBtn.interactable.onClickName = String(FORMAT, "LightEd_Sel_", i);
			UI::RegisterAction(rowBtn.interactable.onClickName, [id]() {
				selectedLightEntity = id;
				lightPaletteDirty = true;
			});

			Button xBtn = UI::CreateButton({ { SidePad + usableW - 24.0f, y + 2.0f }, { 24_px, 26_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, lightPaletteScroll.content, true, true);
			xBtn.interactable.onClickName = String(FORMAT, "LightEd_Del_", i);
			UI::RegisterAction(xBtn.interactable.onClickName, [id]() {
				DeletePointLight(id);
			});

			y += 35.0f;
		}
	}

	UI::CreateContainer({ { SidePad, y }, { usableW, 8_px } }, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	MarkSubtreeNoSerialization(lightPaletteScroll.content);

	if (savedScrollY != 0.0f && lightPaletteScroll.viewport.Valid() && Registry::IsAlive(lightPaletteScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(lightPaletteScroll.viewport.Id()))
	{
		Registry::GetComponent<UIScrollArea>(lightPaletteScroll.viewport.Id()).scrollOffset.y = savedScrollY;
	}
}

void Editor::SubmitEditorLightGizmos()
{
	if (SceneManager::CurrentState() != EngineState::Editor) { return; }

	ComponentView<PointLight> view = Registry::View<PointLight>();
	const U32 lightCount = view.Size();
	if (lightCount == 0) { return; }

	F32 camZoom = 1.0f;
	if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
	{
		camZoom = Math::Max(0.1f, Registry::GetTransform(cameraEntity.Id()).scale.x);
	}

	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();
	const bool lightToolActive = (activeTool == EditorTool::Light);

	auto SubmitQuad = [&](const Vector2& pos, const Vector2& size, F32 rotation, const Vector4& color, U32 zIndex)
	{
		Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(pos, 0.0f));
		if (rotation != 0.0f)
		{
			model = Matrix4::RotateRadians(model, rotation, Vector3(0.0f, 0.0f, 1.0f));
		}
		model = Matrix4::Scale(model, Vector3(size, 1.0f));

		SpriteData data{};
		data.model = model;
		data.color = color;
		data.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.textureIndex = whiteSlot;
		data.normalTextureIndex = Renderer::InvalidBindlessIndex;
		data.zIndex = zIndex;
		data.castShadow = 0;
		Renderer::SubmitSprite(data);
	};

	for (U32 i = 0; i < lightCount; ++i)
	{
		const U32 id = view.GetEntity(i);
		auto [light] = view.Get(id);
		const Vector2 pos = Registry::GetTransform(id).position;
		const bool isSelected = (id == selectedLightEntity);

		const F32 outerSz = (isSelected ? 22.0f : 16.0f) / camZoom;
		const F32 innerSz = (isSelected ? 14.0f : 10.0f) / camZoom;
		const F32 coreSz = 4.0f / camZoom;

		Vector4 borderCol = isSelected
			? Vector4(ColSelectionGold.r, ColSelectionGold.g, ColSelectionGold.b, 1.0f)
			: Vector4(0.08f, 0.08f, 0.11f, lightToolActive ? 0.95f : 0.72f);

		SubmitQuad(pos, { outerSz, outerSz }, 0.785398f, borderCol, 9000);
		SubmitQuad(pos, { innerSz, innerSz }, 0.785398f, { light.color.x, light.color.y, light.color.z, lightToolActive ? 1.0f : 0.80f }, 9001);
		SubmitQuad(pos, { coreSz, coreSz }, 0.0f, { 1.0f, 1.0f, 1.0f, lightToolActive ? 0.95f : 0.70f }, 9002);

		if (isSelected && lightToolActive)
		{
			constexpr U32 Segments = 28;
			const F32 r = Math::Max(8.0f, light.radius);
			const F32 segLen = Math::Max(4.0f / camZoom, (2.0f * 3.14159265f * r / (F32)Segments) * 0.55f);
			const F32 segThick = 2.0f / camZoom;
			const Vector4 ringCol{ light.color.x, light.color.y, light.color.z, 0.85f };

			for (U32 s = 0; s < Segments; ++s)
			{
				F32 angle = (F32)s * (2.0f * 3.14159265f / (F32)Segments);
				Vector2 pt = pos + Vector2(Math::Cos(angle), Math::Sin(angle)) * r;
				SubmitQuad(pt, { segThick, segLen }, angle, ringCol, 8999);
			}
		}
	}
}

void Editor::UpdatePaletteSelectionVisuals()
{
	for (const auto& [assetId, entity] : visualPaletteButtons)
	{
		bool selected = (visualBrushMode == VisualBrushMode::SingleTexture && assetId == selectedTextureId);
		SetPanelBorder(entity, selected ? 2.5f : 1.0f, selected ? ColSelectionGold : ColBorderSubtle);
	}

	for (const auto& [tileIdx, entity] : tilesetTileButtons)
	{
		bool selected = (visualBrushMode == VisualBrushMode::TilesetTile && tileIdx == selectedTilesetTileIndex);
		SetPanelBorder(entity, selected ? 2.5f : 1.0f, selected ? ColSelectionGold : ColBorderSubtle);
	}

	for (const auto& [terrId, entity] : tilesetTerrainButtons)
	{
		bool selected = (visualBrushMode == VisualBrushMode::TilesetTerrain && terrId == selectedTerrainId);
		SetPanelBorder(entity, selected ? 2.5f : 1.5f, selected ? ColSelectionGold : ColBorderSubtle);
	}

	for (const auto& [colType, entity] : collisionPaletteButtons)
	{
		bool selected = (colType == activeCollisionType);
		SetPanelBorder(entity, selected ? 2.5f : 1.0f, selected ? ColSelectionGold : ColBorderSubtle);
	}
}

static const char* CollisionTypeLabel(U32 col)
{
	switch ((CollisionType)col)
	{
	case CollisionType::Solid:     return "Solid";
	case CollisionType::OneWay:    return "One-Way";
	case CollisionType::Climbable: return "Climbable";
	case CollisionType::Fluid:     return "Fluid";
	case CollisionType::Slippery:  return "Slippery";
	case CollisionType::Hazard:            return "Hazard";
	case CollisionType::Trigger:           return "Trigger";
	case CollisionType::HalfBottom:        return "Half Bottom";
	case CollisionType::HalfTop:           return "Half Top";
	case CollisionType::HalfLeft:          return "Half Left";
	case CollisionType::HalfRight:         return "Half Right";
	case CollisionType::SlopeUpRight:      return "Slope /";
	case CollisionType::SlopeUpLeft:       return "Slope \\";
	case CollisionType::SlopeCeilingRight: return "Ceil /";
	case CollisionType::SlopeCeilingLeft:  return "Ceil \\";
	default:                               return "None";
	}
}

static U32 CycleCollisionType(U32 current, I32 dir)
{
	constexpr U32 order[] = {
		U32_MAX,
		(U32)CollisionType::Solid,
		(U32)CollisionType::OneWay,
		(U32)CollisionType::Climbable,
		(U32)CollisionType::Fluid,
		(U32)CollisionType::Slippery,
		(U32)CollisionType::Hazard,
		(U32)CollisionType::Trigger,
		(U32)CollisionType::HalfBottom,
		(U32)CollisionType::HalfTop,
		(U32)CollisionType::HalfLeft,
		(U32)CollisionType::HalfRight,
		(U32)CollisionType::SlopeUpRight,
		(U32)CollisionType::SlopeUpLeft,
		(U32)CollisionType::SlopeCeilingRight,
		(U32)CollisionType::SlopeCeilingLeft
	};
	constexpr I32 count = (I32)CountOf32(order);
	I32 idx = 0;
	for (I32 i = 0; i < count; ++i)
	{
		if (order[i] == current) { idx = i; break; }
	}
	idx = (idx + dir + count) % count;
	return order[idx];
}

void Editor::OpenTilesetEditor(bool createNew)
{
	if (!ProjectManager::HasActiveProject()) { return; }

	SetEntityHidden(saveMenuBackdrop, true);
	SetEntityHidden(loadMenuBackdrop, true);
	SetEntityHidden(projectSettingsBackdrop, true);
	SetEntityHidden(exportMenuBackdrop, true);
	SetEntityHidden(importMenuBackdrop, true);
	SetEntityHidden(prefabEditorBackdrop, true);
	SetEntityHidden(animatorEditorBackdrop, true);

	if (!createNew && activeTilesetId != InvalidAssetId)
	{
		std::shared_ptr<Tileset> existing = TilesetManager::Get(activeTilesetId);
		if (existing)
		{
			editingTileset = *existing;
			editingTilesetOriginalKey = existing->assetKey;
		}
		else
		{
			createNew = true;
		}
	}

	if (createNew)
	{
		editingTileset = Tileset{};
		editingTileset.name = "NewTileset";
		editingTileset.tileWidth = 16;
		editingTileset.tileHeight = 16;
		editingTilesetOriginalKey.Clear();

		Vector<AssetEntry> textures = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (!textures.Empty())
		{
			editingTileset.textureKey = textures[0].assetKey;
			editingTileset.textureId = textures[0].id;
			std::shared_ptr<Texture> tex = Resources::Load<Texture>(editingTileset.textureId);
			if (tex && tex->Width() > 0 && tex->Height() > 0)
			{
				U32 maxDim = Math::Max(tex->Width(), tex->Height());
				U32 smartTile = (maxDim >= 1024) ? 64u : ((maxDim >= 512) ? 32u : 16u);
				editingTileset.tileWidth = Math::Max(4u, Math::Min(smartTile, tex->Width()));
				editingTileset.tileHeight = Math::Max(4u, Math::Min(smartTile, tex->Height()));
			}
			editingTileset.RecomputeGridFromTexture();
		}

		TerrainRuleSet defaultTerrain{};
		defaultTerrain.name = "Ground";
		defaultTerrain.mode = AutotileMode::Blob47;
		defaultTerrain.collisionType = (U32)CollisionType::Solid;
		defaultTerrain.autoCollision = true;
		editingTileset.terrains.Push(Move(defaultTerrain));
	}

	editingSelectedTile = 0;
	editingTilePage = 0;
	editingTerrainIndex = editingTileset.terrains.Empty() ? -1 : 0;
	editingMaskDraft = 0;
	editingMaskDirty = false;
	savedTilesetGridScrollY = 0.0f;
	savedTilesetPropScrollY = 0.0f;
	tilesetGridScrollViewport = {};
	tilesetPropScrollViewport = {};
	tilesetPreviewNormals = false;
	if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
	{
		editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
	}

	SetEntityHidden(tilesetEditorBackdrop, false);
	tilesetEditorDirty = true;
}

void Editor::CommitEditingMaskDraft()
{
	if (editingTerrainIndex < 0 || editingTerrainIndex >= (I32)editingTileset.terrains.Size())
	{
		editingMaskDirty = false;
		return;
	}

	TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
	U8 canonical = TerrainRuleSet::CanonicalizeMask(editingMaskDraft, t.mode);

	t.maskToTile.RemoveIf([](const U8&, U16 tileIdx) { return tileIdx == editingSelectedTile; });

	t.maskToTile[canonical] = editingSelectedTile;
	editingMaskDraft = canonical;
	editingMaskDirty = false;
}

void Editor::BuildTilesetEditorModal()
{
	tilesetEditorDirty = false;

	if (tilesetGridScrollViewport.Valid() && Registry::IsAlive(tilesetGridScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(tilesetGridScrollViewport.Id()))
	{
		savedTilesetGridScrollY = Registry::GetComponent<UIScrollArea>(tilesetGridScrollViewport.Id()).scrollOffset.y;
	}
	if (tilesetPropScrollViewport.Valid() && Registry::IsAlive(tilesetPropScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(tilesetPropScrollViewport.Id()))
	{
		savedTilesetPropScrollY = Registry::GetComponent<UIScrollArea>(tilesetPropScrollViewport.Id()).scrollOffset.y;
	}
	tilesetGridScrollViewport = {};
	tilesetPropScrollViewport = {};

	UI::DestroyChildren(tilesetEditorBackdrop);
	if (!ProjectManager::HasActiveProject()) { return; }

	Vector2 vp = UI::WindowSize();
	F32 cardW = Math::Clamp(vp.x - 32.0f, 620.0f, 880.0f);
	F32 cardH = Math::Clamp(vp.y - 36.0f, 460.0f, 640.0f);
	F32 pad = 16.0f;

	tilesetEditorCard = UI::CreatePanel(
		{ { (vp.x - cardW) * 0.5f, (vp.y - cardH) * 0.5f }, { cardW, cardH } },
		ColSurfaceAlt, tilesetEditorBackdrop
	);
	SetPanelBorder(tilesetEditorCard, 1.0f, ColBorderSubtle, 8.0f);

	Entity title = UI::CreateText(
		{ { pad, 12_px }, { cardW - pad * 2.0f, 26_px } },
		"Tileset & Autotile Editor", 20_px, false, false, ColTextPrimary, tilesetEditorCard
	);
	title.AddComponent<UIIgnoreHitTest>();

	const F32 bodyTop = 46.0f;
	const F32 footerH = 48.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.48f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity gridBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, ColSurface, tilesetEditorCard);
	SetPanelBorder(gridBox, 1.0f, ColBorderSubtle, 5.0f);

	std::shared_ptr<Texture> editingTex = nullptr;
	if (editingTileset.textureId != InvalidAssetId)
	{
		editingTex = Resources::Load<Texture>(editingTileset.textureId);
	}

	const U32 tileCount = editingTileset.TileCount();
	constexpr U32 TilesetGridPageSize = 192;
	const U32 pageCount = (tileCount == 0) ? 1u : ((tileCount + TilesetGridPageSize - 1) / TilesetGridPageSize);
	editingTilePage = Math::Min(editingTilePage, pageCount - 1);
	const U32 pageStart = editingTilePage * TilesetGridPageSize;
	const U32 pageEnd = Math::Min(tileCount, pageStart + TilesetGridPageSize);

	F32 gridScrollTop = 0.0f;
	if (pageCount > 1)
	{
		gridScrollTop = 32.0f;
		Button prevPageBtn = UI::CreateButton({ { 8_px, 4_px }, { 28_px, 24_px } }, "<", ColButtonIdle, gridBox, true, true);
		prevPageBtn.interactable.onClickName = "TSEdit_PagePrev";
		UI::RegisterAction("TSEdit_PagePrev", []() {
			if (editingTilePage > 0) { --editingTilePage; savedTilesetGridScrollY = 0.0f; tilesetEditorDirty = true; }
		});

		String pageInfo(FORMAT, "Page ", editingTilePage + 1, "/", pageCount,
			"  (#", pageStart, "-", (pageEnd > 0 ? pageEnd - 1 : 0), ")");
		Entity pageLbl = UI::CreateText({ { 40_px, 4_px }, { Math::Max(60.0f, leftW - 80.0f), 24_px } },
			pageInfo, 12_px, false, true, ColTextMuted, gridBox);
		pageLbl.GetComponent<UIText>().verticalCenter = true;
		pageLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
		pageLbl.AddComponent<UIIgnoreHitTest>();

		Button nextPageBtn = UI::CreateButton({ { leftW - 36.0f, 4_px }, { 28_px, 24_px } }, ">", ColButtonIdle, gridBox, true, true);
		nextPageBtn.interactable.onClickName = "TSEdit_PageNext";
		UI::RegisterAction("TSEdit_PageNext", [pageCount]() {
			if (editingTilePage + 1 < pageCount) { ++editingTilePage; savedTilesetGridScrollY = 0.0f; tilesetEditorDirty = true; }
		});
	}

	ScrollAreaEntities gridScroll = UI::CreateScrollArea(
		{ { 0_px, gridScrollTop }, { 100_pw, Math::Max(40.0f, bodyH - gridScrollTop) } }, gridBox, true
	);
	tilesetGridScrollViewport = gridScroll.viewport;
	if (savedTilesetGridScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(gridScroll.viewport.Id()).scrollOffset.y = savedTilesetGridScrollY;
	}

	const U32 tsCols = Math::Max(1u, editingTileset.columns);
	constexpr F32 GridGap = 4.0f;
	constexpr F32 GridPad = 8.0f;
	const F32 innerGridW = Math::Max(64.0f, leftW - GridPad * 2.0f - 10.0f);
	F32 cellSize = Math::Clamp((innerGridW - GridGap * (F32)(tsCols - 1)) / (F32)tsCols, 24.0f, 52.0f);
	U32 displayCols = Math::Max(1u, (U32)Math::FloorF((innerGridW + GridGap) / (cellSize + GridGap)));

	const TerrainRuleSet* activeTerrain = (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
		? &editingTileset.terrains[editingTerrainIndex]
		: nullptr;

	for (U32 i = pageStart; i < pageEnd; ++i)
	{
		U16 idx = static_cast<U16>(i);
		U32 localI = i - pageStart;
		U32 c = localI % displayCols;
		U32 r = localI / displayCols;
		F32 cx = GridPad + c * (cellSize + GridGap);
		F32 cy = 4.0f + r * (cellSize + GridGap);

		Button cell = UI::CreateButton({ { cx, cy }, { cellSize, cellSize } }, "", { 1.0f, 1.0f, 1.0f, 1.0f }, gridScroll.content, true, true);
		UIPanel& p = Registry::GetComponent<UIPanel>(cell.entity.Id());
		const AssetId previewTexId = (tilesetPreviewNormals && editingTileset.normalTextureId != InvalidAssetId)
			? editingTileset.normalTextureId
			: editingTileset.textureId;
		if (previewTexId != InvalidAssetId)
		{
			Vector2 uvMin, uvMax;
			editingTileset.GetTileUV(idx, uvMin, uvMax);
			p.SetTextureRegion(previewTexId, uvMin, uvMax);
		}
		p.cornerRadius = 2.0f;

		U8 dummyMask = 0;
		bool mappedInTerrain = activeTerrain && activeTerrain->TryFindMaskForTile(idx, dummyMask);
		bool hasColOverride = editingTileset.GetTileCollision(idx) != U32_MAX;

		if (idx == editingSelectedTile)
		{
			p.borderThickness = 2.5f;
			p.borderColor = ColSelectionGold;
		}
		else if (mappedInTerrain)
		{
			p.borderThickness = 2.0f;
			p.borderColor = { 0.28f, 0.80f, 0.44f, 1.0f };
		}
		else if (hasColOverride)
		{
			p.borderThickness = 1.5f;
			p.borderColor = { 0.25f, 0.65f, 0.92f, 1.0f };
		}
		else
		{
			p.borderThickness = 1.0f;
			p.borderColor = ColBorderSubtle;
		}

		cell.interactable.onClickName = String(FORMAT, "TSEdit_Cell_", i);
		UI::RegisterAction(cell.interactable.onClickName, [idx]() {
			if (editingMaskDirty && idx != editingSelectedTile)
			{
				CommitEditingMaskDraft();
			}
			editingSelectedTile = idx;
			editingMaskDraft = 0;
			editingMaskDirty = false;
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(idx, editingMaskDraft);
			}
			tilesetEditorDirty = true;
		});
	}

	Entity propBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, ColSurface, tilesetEditorCard);
	SetPanelBorder(propBox, 1.0f, ColBorderSubtle, 5.0f);
	ScrollAreaEntities propScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, propBox, true);
	tilesetPropScrollViewport = propScroll.viewport;
	if (savedTilesetPropScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(propScroll.viewport.Id()).scrollOffset.y = savedTilesetPropScrollY;
	}

	const F32 propPad = 10.0f;
	const F32 propW = Math::Max(140.0f, rightW - propPad * 2.0f - 10.0f);
	F32 y = 4.0f;

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Tileset Name", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;
	Entity tsNameInput = UI::CreateTextInput({ { propPad, y }, { propW, 30_px } }, propScroll.content, true);
	SetTextInputValue(tsNameInput, editingTileset.name, "Tileset name...");
	Registry::GetComponent<UITextInput>(tsNameInput.Id()).onChangeName = "TSEdit_NameChanged";
	UI::RegisterAction("TSEdit_NameChanged", [tsNameInput]() {
		if (Registry::IsAlive(tsNameInput.Id()))
		{
			editingTileset.name = Registry::GetComponent<UITextInput>(tsNameInput.Id()).text;
		}
	});
	y += 38.0f;

	Vector<AssetEntry> textures = AssetRegistry::GetAssetsByType(AssetType::Texture);
	String texLabel = editingTileset.textureKey.Empty() ? "(No textures imported)" : editingTileset.textureKey;
	if (editingTex && editingTex->Width() > 0)
	{
		texLabel.Append(" (", editingTex->Width(), "x", editingTex->Height(), ")");
	}

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Sprite Sheet Texture", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	Button prevTexBtn = UI::CreateButton({ { propPad, y }, { 26_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
	prevTexBtn.interactable.onClickName = "TSEdit_PrevTex";
	UI::RegisterAction("TSEdit_PrevTex", []() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty()) { return; }
		I32 idx = 0;
		for (I32 i = 0; i < (I32)texs.Size(); ++i)
		{
			if (texs[i].id == editingTileset.textureId) { idx = i; break; }
		}
		idx = (idx - 1 + (I32)texs.Size()) % (I32)texs.Size();
		editingTileset.textureKey = texs[idx].assetKey;
		editingTileset.textureId = texs[idx].id;
		editingTileset.RecomputeGridFromTexture();
		editingSelectedTile = 0;
		editingTilePage = 0;
		tilesetEditorDirty = true;
	});

	Entity texNameTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		texLabel, 12_px, false, true, ColTextPrimary, propScroll.content);
	texNameTxt.GetComponent<UIText>().verticalCenter = true;
	texNameTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	texNameTxt.AddComponent<UIIgnoreHitTest>();

	Button nextTexBtn = UI::CreateButton({ { propPad + propW - 26.0f, y }, { 26_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
	nextTexBtn.interactable.onClickName = "TSEdit_NextTex";
	UI::RegisterAction("TSEdit_NextTex", []() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty()) { return; }
		I32 idx = 0;
		for (I32 i = 0; i < (I32)texs.Size(); ++i)
		{
			if (texs[i].id == editingTileset.textureId) { idx = i; break; }
		}
		idx = (idx + 1) % (I32)texs.Size();
		editingTileset.textureKey = texs[idx].assetKey;
		editingTileset.textureId = texs[idx].id;
		editingTileset.RecomputeGridFromTexture();
		editingSelectedTile = 0;
		editingTilePage = 0;
		tilesetEditorDirty = true;
	});
	y += 34.0f;

	String normLabel = editingTileset.normalTextureKey.Empty() ? "(None - Flat Normal)" : editingTileset.normalTextureKey;
	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Normal Map Sheet (Optional)", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	Button prevNormBtn = UI::CreateButton({ { propPad, y }, { 26_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
	prevNormBtn.interactable.onClickName = "TSEdit_PrevNorm";
	UI::RegisterAction("TSEdit_PrevNorm", []() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty())
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
			tilesetEditorDirty = true;
			return;
		}
		I32 total = (I32)texs.Size() + 1;
		I32 cur = 0;
		if (editingTileset.normalTextureId != InvalidAssetId)
		{
			for (I32 i = 0; i < (I32)texs.Size(); ++i)
			{
				if (texs[i].id == editingTileset.normalTextureId) { cur = i + 1; break; }
			}
		}
		cur = (cur - 1 + total) % total;
		if (cur == 0)
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
		}
		else
		{
			editingTileset.normalTextureKey = texs[cur - 1].assetKey;
			editingTileset.normalTextureId = texs[cur - 1].id;
			Resources::Load<Texture>(editingTileset.normalTextureId);
		}
		tilesetEditorDirty = true;
	});

	Entity normNameTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		normLabel, 12_px, false, true, editingTileset.normalTextureId != InvalidAssetId ? ColTextPrimary : ColTextMuted, propScroll.content);
	normNameTxt.GetComponent<UIText>().verticalCenter = true;
	normNameTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	normNameTxt.AddComponent<UIIgnoreHitTest>();

	Button nextNormBtn = UI::CreateButton({ { propPad + propW - 26.0f, y }, { 26_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
	nextNormBtn.interactable.onClickName = "TSEdit_NextNorm";
	UI::RegisterAction("TSEdit_NextNorm", []() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty())
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
			tilesetEditorDirty = true;
			return;
		}
		I32 total = (I32)texs.Size() + 1;
		I32 cur = 0;
		if (editingTileset.normalTextureId != InvalidAssetId)
		{
			for (I32 i = 0; i < (I32)texs.Size(); ++i)
			{
				if (texs[i].id == editingTileset.normalTextureId) { cur = i + 1; break; }
			}
		}
		cur = (cur + 1) % total;
		if (cur == 0)
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
		}
		else
		{
			editingTileset.normalTextureKey = texs[cur - 1].assetKey;
			editingTileset.normalTextureId = texs[cur - 1].id;
			Resources::Load<Texture>(editingTileset.normalTextureId);
		}
		tilesetEditorDirty = true;
	});
	y += 32.0f;

	Entity genBox = UI::CreatePanel({ { propPad, y }, { propW, 174_px } }, ColSurfaceAlt, propScroll.content);
	SetPanelBorder(genBox, 1.0f, ColBorderSubtle, 4.0f);

	const F32 gx = 8.0f;
	const F32 gw = Math::Max(100.0f, propW - 16.0f);
	F32 gy = 6.0f;

	UI::CreateText({ { gx, gy }, { gw, 16_px } }, "Generate Normal Map (Color & Shading)", 12_px, false, false, ColTextPrimary, genBox).AddComponent<UIIgnoreHitTest>();
	gy += 20.0f;

	auto AddNormStepper = [&](const char* label, const String& valueStr, const char* decAction, const char* incAction, Function<void()> onDec, Function<void()> onInc)
	{
		Entity lbl = UI::CreateText({ { gx, gy }, { Math::Max(60.0f, gw - 104.0f), 22_px } }, label, 11_px, false, true, ColTextMuted, genBox);
		lbl.GetComponent<UIText>().verticalCenter = true;
		lbl.AddComponent<UIIgnoreHitTest>();

		Button decBtn = UI::CreateButton({ { gx + gw - 100.0f, gy }, { 24_px, 22_px } }, "-", ColButtonIdle, genBox, true, true);
		decBtn.interactable.onClickName = decAction;
		UI::RegisterAction(decAction, Move(onDec));

		Entity valTxt = UI::CreateText({ { gx + gw - 74.0f, gy }, { 48_px, 22_px } }, valueStr, 11_px, false, true, ColTextPrimary, genBox);
		valTxt.GetComponent<UIText>().verticalCenter = true;
		valTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
		valTxt.AddComponent<UIIgnoreHitTest>();

		Button incBtn = UI::CreateButton({ { gx + gw - 24.0f, gy }, { 24_px, 22_px } }, "+", ColButtonIdle, genBox, true, true);
		incBtn.interactable.onClickName = incAction;
		UI::RegisterAction(incAction, Move(onInc));

		gy += 24.0f;
	};

	AddNormStepper("Strength", FormatFloat(normGenOptions.strength, 1), "TSEdit_NG_StrDec", "TSEdit_NG_StrInc",
		[]() { normGenOptions.strength = Math::Max(0.5f, Math::Round((normGenOptions.strength - 0.5f) * 10.0f) / 10.0f); tilesetEditorDirty = true; },
		[]() { normGenOptions.strength = Math::Min(10.0f, Math::Round((normGenOptions.strength + 0.5f) * 10.0f) / 10.0f); tilesetEditorDirty = true; });

	AddNormStepper("Smoothness", FormatFloat(normGenOptions.softness, 2), "TSEdit_NG_SoftDec", "TSEdit_NG_SoftInc",
		[]() { normGenOptions.softness = Math::Max(0.0f, Math::Round((normGenOptions.softness - 0.1f) * 100.0f) / 100.0f); tilesetEditorDirty = true; },
		[]() { normGenOptions.softness = Math::Min(1.0f, Math::Round((normGenOptions.softness + 0.1f) * 100.0f) / 100.0f); tilesetEditorDirty = true; });

	AddNormStepper("Color/Hue Weight", FormatFloat(normGenOptions.colorWeight, 2), "TSEdit_NG_ColDec", "TSEdit_NG_ColInc",
		[]() { normGenOptions.colorWeight = Math::Max(0.0f, Math::Round((normGenOptions.colorWeight - 0.1f) * 100.0f) / 100.0f); tilesetEditorDirty = true; },
		[]() { normGenOptions.colorWeight = Math::Min(1.0f, Math::Round((normGenOptions.colorWeight + 0.1f) * 100.0f) / 100.0f); tilesetEditorDirty = true; });

	AddNormStepper("Tile Edge Bevel", FormatFloat(normGenOptions.edgeBevel, 2), "TSEdit_NG_BevDec", "TSEdit_NG_BevInc",
		[]() { normGenOptions.edgeBevel = Math::Max(0.0f, Math::Round((normGenOptions.edgeBevel - 0.25f) * 100.0f) / 100.0f); tilesetEditorDirty = true; },
		[]() { normGenOptions.edgeBevel = Math::Min(1.0f, Math::Round((normGenOptions.edgeBevel + 0.25f) * 100.0f) / 100.0f); tilesetEditorDirty = true; });

	const F32 halfBtnW = (gw - 6.0f) * 0.5f;
	Button invBtn = UI::CreateButton({ { gx, gy }, { halfBtnW, 22_px } },
		normGenOptions.invertHeight ? "Invert: ON" : "Invert: OFF",
		normGenOptions.invertHeight ? ColButtonActive : ColButtonIdle, genBox, true, true);
	invBtn.interactable.onClickName = "TSEdit_NG_Invert";
	UI::RegisterAction("TSEdit_NG_Invert", []() {
		normGenOptions.invertHeight = !normGenOptions.invertHeight;
		tilesetEditorDirty = true;
	});

	Button prevNormGridBtn = UI::CreateButton({ { gx + halfBtnW + 6.0f, gy }, { halfBtnW, 22_px } },
		tilesetPreviewNormals ? "View: Normals" : "View: Albedo",
		tilesetPreviewNormals ? ColButtonActive : ColButtonIdle, genBox, true, true);
	prevNormGridBtn.interactable.onClickName = "TSEdit_NG_TogglePreview";
	UI::RegisterAction("TSEdit_NG_TogglePreview", []() {
		if (editingTileset.normalTextureId == InvalidAssetId)
		{
			tilesetPreviewNormals = false;
			SetStatusToast("Assign or generate a normal map first to preview it.", true);
			return;
		}
		tilesetPreviewNormals = !tilesetPreviewNormals;
		tilesetEditorDirty = true;
	});
	gy += 26.0f;

	Button genNormBtn = UI::CreateButton({ { gx, gy }, { gw, 26_px } }, "Generate Normal Map", ColPlayActive, genBox, true, true);
	genNormBtn.interactable.onClickName = "TSEdit_NG_Generate";
	UI::RegisterAction("TSEdit_NG_Generate", []() {
		if (editingTileset.textureId == InvalidAssetId || editingTileset.textureKey.Empty())
		{
			SetStatusToast("Select a sprite sheet texture first.", true);
			return;
		}

		Path texPath(editingTileset.textureKey.View());
		String stem(texPath.StemView());
		String parentDir = texPath.HasParentPath() ? texPath.ParentPath().GenericString() : String("textures");
		String outVirt(FORMAT, "assets://", parentDir, "/", stem, "_normal.nhtex");

		NormalMapGenOptions opts = normGenOptions;
		opts.tileWidth = editingTileset.tileWidth;
		opts.tileHeight = editingTileset.tileHeight;
		opts.margin = editingTileset.margin;
		opts.spacing = editingTileset.spacing;

		AssetId generatedId = InvalidAssetId;
		if (Resources::GeneratePixelArtNormalMap(editingTileset.textureId, opts, outVirt, &generatedId) && generatedId != InvalidAssetId)
		{
			editingTileset.normalTextureId = generatedId;
			editingTileset.normalTextureKey = FileIO::ToAssetKey(outVirt);
			tilesetPreviewNormals = true;
			Tilemap::MarkAllChunksDirty();
			SetStatusToast(String(FORMAT, "Generated normal map: ", editingTileset.normalTextureKey));
			tilesetEditorDirty = true;
		}
		else
		{
			SetStatusToast("Failed to generate normal map. Check console.", true);
		}
	});

	y += 182.0f;

	String gridSummary(FORMAT, "Grid: ", editingTileset.columns, "x", editingTileset.rows, " (", tileCount, " tiles)");
	UI::CreateText({ { propPad, y }, { propW, 16_px } }, gridSummary, 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	F32 col4W = (propW - 18.0f) / 4.0f;
	Entity twIn = UI::CreateTextInput({ { propPad, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(twIn.Id()).type = UITextInput::InputType::Integer;
	SetTextInputValue(twIn, String(FORMAT, editingTileset.tileWidth), "W");

	Entity thIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f), y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(thIn.Id()).type = UITextInput::InputType::Integer;
	SetTextInputValue(thIn, String(FORMAT, editingTileset.tileHeight), "H");

	Entity mgIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f) * 2.0f, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(mgIn.Id()).type = UITextInput::InputType::Integer;
	SetTextInputValue(mgIn, String(FORMAT, editingTileset.margin), "M");

	Entity spIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f) * 3.0f, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(spIn.Id()).type = UITextInput::InputType::Integer;
	SetTextInputValue(spIn, String(FORMAT, editingTileset.spacing), "S");
	y += 32.0f;

	Button sliceBtn = UI::CreateButton({ { propPad, y }, { propW, 26_px } }, "Apply Slice (W / H / Margin / Spacing)", ColButtonIdle, propScroll.content, true, true);
	sliceBtn.interactable.onClickName = "TSEdit_ApplySlice";
	UI::RegisterAction("TSEdit_ApplySlice", [twIn, thIn, mgIn, spIn]() {
		auto ReadPos = [](Entity e, U32 fallback, U32 minVal) -> U32 {
			if (!Registry::IsAlive(e.Id())) { return fallback; }
			const String& s = Registry::GetComponent<UITextInput>(e.Id()).text;
			if (s.Empty()) { return fallback; }
			I32 v = std::atoi(s.CStr());
			return (v >= (I32)minVal) ? (U32)v : minVal;
		};
		editingTileset.tileWidth = ReadPos(twIn, editingTileset.tileWidth, 4);
		editingTileset.tileHeight = ReadPos(thIn, editingTileset.tileHeight, 4);
		editingTileset.margin = ReadPos(mgIn, 0, 0);
		editingTileset.spacing = ReadPos(spIn, 0, 0);
		editingTileset.RecomputeGridFromTexture();
		if (editingSelectedTile >= editingTileset.TileCount()) { editingSelectedTile = 0; }
		editingTilePage = 0;
		tilesetEditorDirty = true;
	});
	y += 34.0f;

	U32 selTileCol = editingTileset.GetTileCollision(editingSelectedTile);
	String tileColLbl(FORMAT, "Tile #", editingSelectedTile, " Collision: ", CollisionTypeLabel(selTileCol));
	Button tileColPrev = UI::CreateButton({ { propPad, y }, { 26_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
	tileColPrev.interactable.onClickName = "TSEdit_TileColPrev";
	UI::RegisterAction("TSEdit_TileColPrev", []() {
		U32 next = CycleCollisionType(editingTileset.GetTileCollision(editingSelectedTile), -1);
		if (next == U32_MAX) { editingTileset.tileCollisions.Remove(editingSelectedTile); }
		else { editingTileset.tileCollisions[editingSelectedTile] = next; }
		tilesetEditorDirty = true;
	});
	Entity tileColTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		tileColLbl, 12_px, false, true, ColTextPrimary, propScroll.content);
	tileColTxt.GetComponent<UIText>().verticalCenter = true;
	tileColTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	tileColTxt.AddComponent<UIIgnoreHitTest>();
	Button tileColNext = UI::CreateButton({ { propPad + propW - 26.0f, y }, { 26_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
	tileColNext.interactable.onClickName = "TSEdit_TileColNext";
	UI::RegisterAction("TSEdit_TileColNext", []() {
		U32 next = CycleCollisionType(editingTileset.GetTileCollision(editingSelectedTile), 1);
		if (next == U32_MAX) { editingTileset.tileCollisions.Remove(editingSelectedTile); }
		else { editingTileset.tileCollisions[editingSelectedTile] = next; }
		tilesetEditorDirty = true;
	});
	y += 34.0f;

	UI::CreatePanel({ { propPad, y }, { propW, 1_px } }, ColBorderSubtle, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 8.0f;

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "AUTOTILE TERRAIN", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 20.0f;

	Button prevTerrBtn = UI::CreateButton({ { propPad, y }, { 24_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
	prevTerrBtn.interactable.onClickName = "TSEdit_PrevTerrain";
	UI::RegisterAction("TSEdit_PrevTerrain", []() {
		if (editingTileset.terrains.Empty()) { return; }
		if (editingMaskDirty) { CommitEditingMaskDraft(); }
		editingTerrainIndex = (editingTerrainIndex - 1 + (I32)editingTileset.terrains.Size()) % (I32)editingTileset.terrains.Size();
		editingMaskDraft = 0;
		editingMaskDirty = false;
		editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
		tilesetEditorDirty = true;
	});

	String terrHeader = editingTileset.terrains.Empty()
		? String("No Terrains")
		: String(FORMAT, editingTerrainIndex + 1, "/", editingTileset.terrains.Size(), " ", editingTileset.terrains[editingTerrainIndex].name);
	Entity terrHdrTxt = UI::CreateText({ { propPad + 28.0f, y }, { Math::Max(60.0f, propW - 154.0f), 26_px } },
		terrHeader, 12_px, false, true, ColTextPrimary, propScroll.content);
	terrHdrTxt.GetComponent<UIText>().verticalCenter = true;
	terrHdrTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	terrHdrTxt.AddComponent<UIIgnoreHitTest>();

	Button nextTerrBtn = UI::CreateButton({ { propPad + propW - 122.0f, y }, { 24_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
	nextTerrBtn.interactable.onClickName = "TSEdit_NextTerrain";
	UI::RegisterAction("TSEdit_NextTerrain", []() {
		if (editingTileset.terrains.Empty()) { return; }
		if (editingMaskDirty) { CommitEditingMaskDraft(); }
		editingTerrainIndex = (editingTerrainIndex + 1) % (I32)editingTileset.terrains.Size();
		editingMaskDraft = 0;
		editingMaskDirty = false;
		editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
		tilesetEditorDirty = true;
	});

	Button addTerrBtn = UI::CreateButton({ { propPad + propW - 94.0f, y }, { 46_px, 26_px } }, "+ Add", ColPlayActive, propScroll.content, true, true);
	addTerrBtn.interactable.onClickName = "TSEdit_AddTerrain";
	UI::RegisterAction("TSEdit_AddTerrain", []() {
		if (editingMaskDirty) { CommitEditingMaskDraft(); }
		TerrainRuleSet t{};
		t.name = String(FORMAT, "Terrain_", editingTileset.terrains.Size() + 1);
		t.mode = AutotileMode::Blob47;
		t.iconTile = editingSelectedTile;
		t.collisionType = (U32)CollisionType::Solid;
		t.autoCollision = true;
		editingTileset.terrains.Push(Move(t));
		editingTerrainIndex = (I32)editingTileset.terrains.Size() - 1;
		editingMaskDraft = 0;
		editingMaskDirty = false;
		tilesetEditorDirty = true;
	});

	Button delTerrBtn = UI::CreateButton({ { propPad + propW - 44.0f, y }, { 44_px, 26_px } }, "Del", { 0.38f, 0.20f, 0.22f, 1.0f }, propScroll.content, true, true);
	delTerrBtn.interactable.onClickName = "TSEdit_DelTerrain";
	UI::RegisterAction("TSEdit_DelTerrain", []() {
		if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
		{
			editingTileset.terrains.Remove((U64)editingTerrainIndex);
			if (editingTileset.terrains.Empty()) { editingTerrainIndex = -1; }
			else if (editingTerrainIndex >= (I32)editingTileset.terrains.Size()) { editingTerrainIndex = (I32)editingTileset.terrains.Size() - 1; }
			editingMaskDraft = 0;
			editingMaskDirty = false;
			if (editingTerrainIndex >= 0)
			{
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
			}
			tilesetEditorDirty = true;
		}
	});
	y += 34.0f;

	if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
	{
		TerrainRuleSet& terr = editingTileset.terrains[editingTerrainIndex];

		Entity terrNameIn = UI::CreateTextInput({ { propPad, y }, { propW, 28_px } }, propScroll.content, true);
		SetTextInputValue(terrNameIn, terr.name, "Terrain name...");
		Registry::GetComponent<UITextInput>(terrNameIn.Id()).onChangeName = "TSEdit_TerrNameChanged";
		UI::RegisterAction("TSEdit_TerrNameChanged", [terrNameIn]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size() && Registry::IsAlive(terrNameIn.Id()))
			{
				editingTileset.terrains[editingTerrainIndex].name = Registry::GetComponent<UITextInput>(terrNameIn.Id()).text;
			}
		});
		y += 34.0f;

		F32 halfW = (propW - 6.0f) * 0.5f;
		Button mode4Btn = UI::CreateButton({ { propPad, y }, { halfW, 26_px } }, "4-Bit (16)",
			terr.mode == AutotileMode::Bitmask4 ? ColButtonActive : ColButtonIdle, propScroll.content, true, true);
		mode4Btn.interactable.onClickName = "TSEdit_Mode4";
		UI::RegisterAction("TSEdit_Mode4", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].mode = AutotileMode::Bitmask4;
				editingMaskDraft &= NeighborBit::CardinalMask;
				tilesetEditorDirty = true;
			}
		});

		Button mode47Btn = UI::CreateButton({ { propPad + halfW + 6.0f, y }, { halfW, 26_px } }, "Blob (47)",
			terr.mode == AutotileMode::Blob47 ? ColButtonActive : ColButtonIdle, propScroll.content, true, true);
		mode47Btn.interactable.onClickName = "TSEdit_Mode47";
		UI::RegisterAction("TSEdit_Mode47", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].mode = AutotileMode::Blob47;
				tilesetEditorDirty = true;
			}
		});
		y += 32.0f;

		String tColLbl = String("Terrain Collision: ") + CollisionTypeLabel(terr.collisionType);
		Button tColPrev = UI::CreateButton({ { propPad, y }, { 26_px, 26_px } }, "<", ColButtonIdle, propScroll.content, true, true);
		tColPrev.interactable.onClickName = "TSEdit_TerrColPrev";
		UI::RegisterAction("TSEdit_TerrColPrev", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.collisionType = CycleCollisionType(t.collisionType, -1);
				tilesetEditorDirty = true;
			}
		});
		Entity tColTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
			tColLbl, 12_px, false, true, ColTextPrimary, propScroll.content);
		tColTxt.GetComponent<UIText>().verticalCenter = true;
		tColTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
		tColTxt.AddComponent<UIIgnoreHitTest>();
		Button tColNext = UI::CreateButton({ { propPad + propW - 26.0f, y }, { 26_px, 26_px } }, ">", ColButtonIdle, propScroll.content, true, true);
		tColNext.interactable.onClickName = "TSEdit_TerrColNext";
		UI::RegisterAction("TSEdit_TerrColNext", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.collisionType = CycleCollisionType(t.collisionType, 1);
				tilesetEditorDirty = true;
			}
		});
		y += 32.0f;

		Entity autoColCb = UI::CreateCheckbox({ { propPad, y }, { 18_px, 18_px } }, "Auto-Paint Collision Layer", terr.autoCollision, propScroll.content, true);
		Registry::GetComponent<UICheckbox>(autoColCb.Id()).onToggleName = "TSEdit_AutoColToggle";
		UI::RegisterAction("TSEdit_AutoColToggle", [autoColCb]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size() && Registry::IsAlive(autoColCb.Id()))
			{
				editingTileset.terrains[editingTerrainIndex].autoCollision = Registry::GetComponent<UICheckbox>(autoColCb.Id()).checked;
			}
		});
		y += 28.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Quick Layout Presets", 12_px, false, false, ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		F32 thirdW = (propW - 12.0f) / 3.0f;
		Button p3Btn = UI::CreateButton({ { propPad, y }, { thirdW, 26_px } }, "3x3 (9)", ColButtonIdle, propScroll.content, true, true);
		p3Btn.interactable.onClickName = "TSEdit_Preset3x3";
		UI::RegisterAction("TSEdit_Preset3x3", []() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Grid3x3);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				tilesetEditorDirty = true;
			}
		});

		Button p4Btn = UI::CreateButton({ { propPad + thirdW + 6.0f, y }, { thirdW, 26_px } }, "4x4 (16)", ColButtonIdle, propScroll.content, true, true);
		p4Btn.interactable.onClickName = "TSEdit_Preset4x4";
		UI::RegisterAction("TSEdit_Preset4x4", []() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Cardinal4x4);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				tilesetEditorDirty = true;
			}
		});

		Button p47Btn = UI::CreateButton({ { propPad + (thirdW + 6.0f) * 2.0f, y }, { thirdW, 26_px } }, "12x4 (47)", ColButtonIdle, propScroll.content, true, true);
		p47Btn.interactable.onClickName = "TSEdit_Preset12x4";
		UI::RegisterAction("TSEdit_Preset12x4", []() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Blob12x4);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				tilesetEditorDirty = true;
			}
		});
		y += 34.0f;

		U8 existingTileMask = 0;
		bool tileIsBound = terr.TryFindMaskForTile(editingSelectedTile, existingTileMask);
		String ruleStatus = editingMaskDirty ? " [Unsaved]" : (tileIsBound ? " [Bound]" : " [Unbound]");
		String ruleInfo(FORMAT, "Tile #", editingSelectedTile, " Bitmask", ruleStatus, " (Rules: ", terr.maskToTile.Size(), ")");
		UI::CreateText({ { propPad, y }, { propW, 16_px } }, ruleInfo, 12_px, false, true,
			editingMaskDirty ? ColSelectionGold : ColTextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 20.0f;

		constexpr F32 MaskCell = 32.0f;
		constexpr F32 MaskGap = 4.0f;
		struct MaskSlot { I32 gx; I32 gy; U8 bit; const char* label; bool isDiag; };
		const MaskSlot slots[] = {
			{ 0, 0, NeighborBit::NW, "NW", true  },
			{ 1, 0, NeighborBit::N,  "N",  false },
			{ 2, 0, NeighborBit::NE, "NE", true  },
			{ 0, 1, NeighborBit::W,  "W",  false },
			{ 2, 1, NeighborBit::E,  "E",  false },
			{ 0, 2, NeighborBit::SW, "SW", true  },
			{ 1, 2, NeighborBit::S,  "S",  false },
			{ 2, 2, NeighborBit::SE, "SE", true  },
		};

		Entity centerPreview = UI::CreatePanel(
			{ { propPad + (MaskCell + MaskGap), y + (MaskCell + MaskGap) }, { MaskCell, MaskCell } },
			{ 1.0f, 1.0f, 1.0f, 1.0f }, propScroll.content
		);
		centerPreview.AddComponent<UIIgnoreHitTest>();
		if (editingTileset.textureId != InvalidAssetId)
		{
			Vector2 uvMin, uvMax;
			editingTileset.GetTileUV(editingSelectedTile, uvMin, uvMax);
			Registry::GetComponent<UIPanel>(centerPreview.Id()).SetTextureRegion(editingTileset.textureId, uvMin, uvMax);
		}
		SetPanelBorder(centerPreview, 2.0f, ColSelectionGold, 3.0f);

		for (U32 s = 0; s < CountOf32(slots); ++s)
		{
			const MaskSlot& sl = slots[s];
			bool disabled = (terr.mode == AutotileMode::Bitmask4 && sl.isDiag);
			bool active = (!disabled) && ((editingMaskDraft & sl.bit) != 0);
			Color col = disabled ? Color{ 0.12f, 0.12f, 0.14f, 1.0f } : (active ? ColPlayActive : ColButtonIdle);

			Button mb = UI::CreateButton(
				{ { propPad + sl.gx * (MaskCell + MaskGap), y + sl.gy * (MaskCell + MaskGap) }, { MaskCell, MaskCell } },
				sl.label, col, propScroll.content, true, true
			);
			U8 bitFlag = sl.bit;
			mb.interactable.onClickName = String(FORMAT, "TSEdit_MaskBit_", s);
			UI::RegisterAction(mb.interactable.onClickName, [bitFlag, disabled]() {
				if (disabled) { return; }
				const bool turningOn = (editingMaskDraft & bitFlag) == 0;
				editingMaskDraft ^= bitFlag;
				if (turningOn)
				{
					if (bitFlag == NeighborBit::NE) { editingMaskDraft |= (NeighborBit::N | NeighborBit::E); }
					else if (bitFlag == NeighborBit::SE) { editingMaskDraft |= (NeighborBit::S | NeighborBit::E); }
					else if (bitFlag == NeighborBit::SW) { editingMaskDraft |= (NeighborBit::S | NeighborBit::W); }
					else if (bitFlag == NeighborBit::NW) { editingMaskDraft |= (NeighborBit::N | NeighborBit::W); }
				}
				else
				{
					if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
					{
						editingMaskDraft = TerrainRuleSet::CanonicalizeMask(editingMaskDraft, editingTileset.terrains[editingTerrainIndex].mode);
					}
				}
				editingMaskDirty = true;
				tilesetEditorDirty = true;
			});
		}

		F32 actionX = propPad + (MaskCell + MaskGap) * 3.0f + 8.0f;
		F32 actionW = Math::Max(80.0f, propW - ((MaskCell + MaskGap) * 3.0f + 8.0f));

		Button bindBtn = UI::CreateButton({ { actionX, y }, { actionW, 30_px } }, "Bind Mask", ColButtonActive, propScroll.content, true, true);
		bindBtn.interactable.onClickName = "TSEdit_BindMask";
		UI::RegisterAction("TSEdit_BindMask", []() {
			CommitEditingMaskDraft();
			tilesetEditorDirty = true;
		});

		Button clearBtn = UI::CreateButton({ { actionX, y + 36.0f }, { actionW, 30_px } }, "Unbind Tile", ColButtonIdle, propScroll.content, true, true);
		clearBtn.interactable.onClickName = "TSEdit_UnbindMask";
		UI::RegisterAction("TSEdit_UnbindMask", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.maskToTile.RemoveIf([](const U8&, U16 tileIdx) { return tileIdx == editingSelectedTile; });
				editingMaskDraft = 0;
				editingMaskDirty = false;
				tilesetEditorDirty = true;
			}
		});

		Button iconBtn = UI::CreateButton({ { actionX, y + 72.0f }, { actionW, 30_px } }, "Set as Icon", ColButtonIdle, propScroll.content, true, true);
		iconBtn.interactable.onClickName = "TSEdit_SetIcon";
		UI::RegisterAction("TSEdit_SetIcon", []() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].iconTile = editingSelectedTile;
				SetStatusToast(String(FORMAT, "Set terrain icon to tile #", editingSelectedTile, "."));
			}
		});

		UI::CreateContainer({ { propPad, y + 110.0f }, { propW, 8_px } }, propScroll.content).AddComponent<UIIgnoreHitTest>();
	}

	F32 footY = cardH - footerH + 6.0f;
	F32 footBtnW = 140.0f;

	Button saveTsBtn = UI::CreateButton({ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 34_px } }, "Save Tileset", ColPlayActive, tilesetEditorCard, true, true);
	saveTsBtn.interactable.onClickName = "TSEdit_Save";
	UI::RegisterAction("TSEdit_Save", []() {
		if (editingMaskDirty)
		{
			CommitEditingMaskDraft();
		}
		if (!IsValidWindowsFolderName(editingTileset.name))
		{
			SetStatusToast("Enter a valid tileset name.", true);
			return;
		}
		if (editingTileset.textureId == InvalidAssetId)
		{
			SetStatusToast("Import a texture first before saving a tileset.", true);
			return;
		}

		String virtualPath = "assets://tilesets/" + editingTileset.name + ".nhtileset";
		if (TilesetManager::Save(editingTileset, virtualPath))
		{
			AssetId savedId = AssetRegistry::GetIdFromPath(virtualPath);
			activeTilesetId = savedId;
			if (!editingTileset.terrains.Empty())
			{
				visualBrushMode = VisualBrushMode::TilesetTerrain;
				selectedTerrainId = 0;
			}
			else
			{
				visualBrushMode = VisualBrushMode::TilesetTile;
				selectedTilesetTileIndex = 0;
			}
			Tilemap::RefreshAllAutotiles();
			Tilemap::MarkAllChunksDirty();
			paletteDirty = true;
			SetStatusToast("Saved tileset '" + editingTileset.name + "'.");
			UI::ClearFocus();
			SetEntityHidden(tilesetEditorBackdrop, true);
		}
		else
		{
			SetStatusToast("Failed to save tileset file.", true);
		}
	});

	Button closeTsBtn = UI::CreateButton({ { cardW - pad - footBtnW, footY }, { footBtnW, 34_px } }, "Close", ColButtonIdle, tilesetEditorCard, true, true);
	closeTsBtn.interactable.onClickName = "TSEdit_Close";
	UI::RegisterAction("TSEdit_Close", []() {
		UI::ClearFocus();
		SetEntityHidden(tilesetEditorBackdrop, true);
	});

	MarkSubtreeNoSerialization(tilesetEditorBackdrop);
	if (!Registry::HasComponent<UIHidden>(tilesetEditorBackdrop.Id()))
	{
		UI::BringWindowToFront(tilesetEditorBackdrop.Id());
	}
}

