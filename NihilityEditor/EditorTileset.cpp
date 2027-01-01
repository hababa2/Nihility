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

static Vector<std::pair<AssetId, Entity>> visualPaletteButtons;
static Vector<std::pair<CollisionType, Entity>> collisionPaletteButtons;
static Vector<std::shared_ptr<Texture>> loadedTileTextures;

static Entity lightRadiusValueText;
static Entity lightIntensityValueText;
static Entity lightColorPreviewPanel;
static Entity lightColorRValueText;
static Entity lightColorGValueText;
static Entity lightColorBValueText;
static Vector<std::pair<U16, Entity>> tilesetTileButtons;
static Vector<std::pair<U16, Entity>> tilesetTerrainButtons;
static Tileset editingTileset{};
static String editingTilesetOriginalKey;
static U16 editingSelectedTile = 0;
static I32 editingTerrainIndex = 0;
static U8 editingMaskDraft = 0;
static bool editingMaskDirty = false;
static U32 editingTilePage = 0;
static U32 paletteTilePage = 0;
static Entity tilesetGridScrollViewport{};
static Entity tilesetPropScrollViewport{};
static F32 savedTilesetGridScrollY = 0.0f;
static F32 savedTilesetPropScrollY = 0.0f;
static bool tilesetPreviewNormals = false;
static NormalMapGenOptions normGenOptions{};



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

void Editor::ResetTilesetState()
{
	loadedTileTextures.Clear();
	visualPaletteButtons.Clear();
	tilesetTileButtons.Clear();
	tilesetTerrainButtons.Clear();
	collisionPaletteButtons.Clear();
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
				"AUTOTILE TERRAINS", 12_px, false, false, EditorTheme::TextMuted, visualPaletteScroll.content);
			terrHdr.AddComponent<UIIgnoreHitTest>();
			terrHdr.AddComponent<NoSerialization>();
			y += 22.0f;

			for (U16 ti = 0; ti < (U16)activeTileset->terrains.Size(); ++ti)
			{
				const TerrainRuleSet& terrain = activeTileset->terrains[ti];
				String modeBadge = (terrain.mode == AutotileMode::Bitmask4) ? " [4-bit]" : " [47]";

				Button rowBtn = UI::CreateButton(
					{ { SidePad, y }, { usableW, 38_px } },
					"",
					[ti]() {
					visualBrushMode = VisualBrushMode::TilesetTerrain;
					selectedTerrainId = ti;
					activeTool = EditorTool::Brush;
					UpdatePaletteSelectionVisuals();
					RefreshButtonHighlights();
				},
					EditorTheme::SurfaceAlt,
					visualPaletteScroll.content,
					true,
					true
				);
				UIPanel& rowPanel = Registry::GetComponent<UIPanel>(rowBtn.entity.Id());
				rowPanel.cornerRadius = 4.0f;
				rowPanel.borderThickness = 1.5f;
				rowPanel.borderColor = EditorTheme::BorderSubtle;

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
					terrain.name + modeBadge, 13_px, false, true, EditorTheme::TextPrimary, rowBtn.entity
				);
				nameTxt.GetComponent<UIText>().verticalCenter = true;
				nameTxt.AddComponent<UIIgnoreHitTest>();
				nameTxt.AddComponent<NoSerialization>();


				tilesetTerrainButtons.Push({ ti, rowBtn.entity });
				y += 44.0f;
			}

			y += 6.0f;
		}

		Entity tilesHdr = UI::CreateText({ { SidePad, y }, { usableW, 18_px } },
			"TILESET CELLS", 12_px, false, false, EditorTheme::TextMuted, visualPaletteScroll.content);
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
			UI::CreateButton(
				{ { SidePad, y }, { 26_px, 24_px } },
				"<",
				[]() {
				if (paletteTilePage > 0) { --paletteTilePage; paletteDirty = true; }
			},
				EditorTheme::ButtonIdle,
				visualPaletteScroll.content,
				true,
				true
			);

			String pageLbl(FORMAT, "Page ", paletteTilePage + 1, "/", pageCount);
			Entity pageTxt = UI::CreateText({ { SidePad + 30.0f, y }, { Math::Max(40.0f, usableW - 60.0f), 24_px } },
				pageLbl, 12_px, false, true, EditorTheme::TextMuted, visualPaletteScroll.content);
			pageTxt.GetComponent<UIText>().verticalCenter = true;
			pageTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
			pageTxt.AddComponent<UIIgnoreHitTest>();
			pageTxt.AddComponent<NoSerialization>();

			UI::CreateButton(
				{ { SidePad + usableW - 26.0f, y }, { 26_px, 24_px } },
				">",
				[pageCount]() {
				if (paletteTilePage + 1 < pageCount) { ++paletteTilePage; paletteDirty = true; }
			},
				EditorTheme::ButtonIdle,
				visualPaletteScroll.content,
				true,
				true
			);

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
				"",
				[tileIdx]() {
				visualBrushMode = VisualBrushMode::TilesetTile;
				selectedTilesetTileIndex = tileIdx;
				activeTool = EditorTool::Brush;
				UpdatePaletteSelectionVisuals();
				RefreshButtonHighlights();
			},
				{ 1.0f, 1.0f, 1.0f, 1.0f },
				visualPaletteScroll.content,
				true,
				true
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
			panel.borderColor = EditorTheme::BorderSubtle;


			tilesetTileButtons.Push({ tileIdx, cellBtn.entity });
		}

		UI::MarkNoSerialization(visualPaletteScroll.content, true);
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
			"",
			[assetId]() {
				visualBrushMode = VisualBrushMode::SingleTexture;
				selectedTextureId = assetId;
				activeTool = EditorTool::Brush;
				UpdatePaletteSelectionVisuals();
				RefreshButtonHighlights();
			},
			{ 1.0f, 1.0f, 1.0f, 1.0f }, visualPaletteScroll.content, true, true
		);

		UIPanel& panel = Registry::GetComponent<UIPanel>(tileBtn.entity.Id());
		panel.SetTexture(entry.id);
		panel.cornerRadius = 4.0f;
		panel.borderThickness = 1.5f;
		panel.borderColor = EditorTheme::BorderSubtle;

		String idxStr(FORMAT, tileIndex);
		tileBtn.interactable.onHoverEnterName = "Palette_Tile_Hover_" + idxStr;
		tileBtn.interactable.onHoverExitName = "Palette_Tile_Exit_" + idxStr;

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
			14_px, true, false, EditorTheme::TextMuted, visualPaletteScroll.content
		);
		emptyLabel.AddComponent<UIIgnoreHitTest>();
		emptyLabel.AddComponent<NoSerialization>();
	}

	UI::MarkNoSerialization(visualPaletteScroll.content, true);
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

		CollisionType colType = defs[i].type;
		Button btn = UI::CreateButton(
			{ { x, y }, { btnW, BtnH } },
			defs[i].label,
			[colType]() {
				activeCollisionType = colType;
				activeTool = EditorTool::Brush;
				UpdatePaletteSelectionVisuals();
				RefreshButtonHighlights();
			},
			defs[i].color, collisionPaletteScroll.content, true, true
		);

		collisionPaletteButtons.Push({ colType, btn.entity });
	}

	UI::MarkNoSerialization(collisionPaletteScroll.content, true);
	UpdatePaletteSelectionVisuals();
}

void Editor::SyncRightPaletteMode()
{
	const bool isLight = (activeTool == EditorTool::Light);
	const bool isEntity = (activeTool == EditorTool::Entity);
	const bool isCollision = (activeLayer == TileLayer::Collision);

	UI::SetHidden(visualPaletteRoot, isCollision);
	UI::SetHidden(collisionPaletteRoot, !isCollision);

	if (rightTilesHeaderText.Valid() && Registry::IsAlive(rightTilesHeaderText.Id()))
	{
		Registry::GetComponent<UIText>(rightTilesHeaderText.Id()).text =
			isCollision ? "Collision Palette" : "Tile Palette";
	}

	const I32 desiredRightTab = GetEditorToolDef(activeTool).rightTabIndex;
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
	EditorUI::SaveScrollOffset(lightPaletteScroll.viewport, savedScrollY);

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

	UI::CreateButton(
		{ { SidePad, y }, { usableW, 30_px } },
		"+ Add Point Light",
		[]() {
		Vector2 spawnPos{ 128.0f, 128.0f };
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			spawnPos = camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		}
		SpawnPointLightAt(spawnPos);
	},
		EditorTheme::PlayActive,
		lightPaletteScroll.content,
		true,
		true
	);
	y += 36.0f;

	UI::CreateButton(
		{ { SidePad, y }, { usableW, 26_px } },
		isPreviewViewport ? "Back to Editor Viewport" : "Open Preview Viewport",
		[]() {
		isPreviewViewport = !isPreviewViewport;
		UI::SetActiveTab(viewportTabBar.root, isPreviewViewport ? 1 : 0, false);
		SyncViewportMode();
		lightPaletteDirty = true;
	},
		isPreviewViewport ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
		lightPaletteScroll.content,
		true,
		true
	);
	y += 32.0f;

	Entity hintTxt = UI::CreateText(
		{ { SidePad, y }, { usableW, 32_px } },
		"LMB: Place / Drag  |  Shift: Snap\nRMB or Del: Delete light",
		11_px, true, false, EditorTheme::TextMuted, lightPaletteScroll.content
	);
	hintTxt.AddComponent<UIIgnoreHitTest>();
	y += 36.0f;

	if (selectedLightEntity != U32_MAX && Registry::IsAlive(selectedLightEntity) && Registry::HasComponent<PointLight>(selectedLightEntity))
	{
		const U32 selId = selectedLightEntity;
		Transform2D& selTrans = Registry::GetTransform(selId);
		PointLight& selLight = Registry::GetComponent<PointLight>(selId);

		UI::CreatePanel({ { SidePad, y }, { usableW, 1_px } }, EditorTheme::BorderSubtle, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 8.0f;

		Entity secHdr = UI::CreateText({ { SidePad, y }, { usableW - 56.0f, 22_px } }, "SELECTED LIGHT", 12_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content);
		secHdr.GetComponent<UIText>().verticalCenter = true;
		secHdr.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton(
			{ { SidePad + usableW - 52.0f, y }, { 52_px, 22_px } },
			"Focus",
			[selId]() {
			if (!Registry::IsAlive(selId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
			Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			const Vector2 targetPos = Registry::GetTransform(selId).position;
			camT.position = targetPos - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		},
			EditorTheme::ButtonIdle,
			lightPaletteScroll.content,
			true,
			true
		);
		y += 28.0f;

		const F32 halfW = (usableW - 6.0f) * 0.5f;
		UI::CreateText({ { SidePad, y }, { halfW, 15_px } }, "Pos X", 11_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		UI::CreateText({ { SidePad + halfW + 6.0f, y }, { halfW, 15_px } }, "Pos Y", 11_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 16.0f;

		lightPosXInput = UI::CreateTextInput({ { SidePad, y }, { halfW, 28_px } }, [selId](const String& s) {
			if (!Registry::IsAlive(selId)) { return; }
			if (!s.Empty() && s != "-" && s != "." && s != "-.")
			{
				Registry::GetTransform(selId).position.x = (F32)std::atof(s.CStr());
			}
		}, {}, lightPaletteScroll.content, true);
		Registry::GetComponent<UITextInput>(lightPosXInput.Id()).type = UITextInput::InputType::Float;
		UI::SetTextInputText(lightPosXInput, UI::FormatFloat(selTrans.position.x, 1), "X");

		lightPosYInput = UI::CreateTextInput({ { SidePad + halfW + 6.0f, y }, { halfW, 28_px } }, [selId](const String& s) {
			if (!Registry::IsAlive(selId)) { return; }
			if (!s.Empty() && s != "-" && s != "." && s != "-.")
			{
				Registry::GetTransform(selId).position.y = (F32)std::atof(s.CStr());
			}
		}, {}, lightPaletteScroll.content, true);
		Registry::GetComponent<UITextInput>(lightPosYInput.Id()).type = UITextInput::InputType::Float;
		UI::SetTextInputText(lightPosYInput, UI::FormatFloat(selTrans.position.y, 1), "Y");
		y += 36.0f;

		UI::CreateText({ { SidePad, y }, { usableW * 0.55f, 16_px } }, "Radius", 12_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		lightRadiusValueText = UI::CreateText({ { SidePad + usableW * 0.55f, y }, { usableW * 0.45f, 16_px } }, UI::FormatFloat(selLight.radius, 0) + " px", 12_px, false, true, EditorTheme::TextPrimary, lightPaletteScroll.content);
		lightRadiusValueText.GetComponent<UIText>().alignment = TextAlignment::Right;
		lightRadiusValueText.AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		UI::CreateSlider({ { SidePad, y }, { usableW, 14_px } }, 8.0f, 512.0f, selLight.radius, [selId](F32 v) {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
			Registry::GetComponent<PointLight>(selId).radius = v;
			defaultLightRadius = v;
			if (lightRadiusValueText.Valid() && Registry::IsAlive(lightRadiusValueText.Id()))
			{
				Registry::GetComponent<UIText>(lightRadiusValueText.Id()).text = UI::FormatFloat(v, 0) + " px";
			}
		}, lightPaletteScroll.content, true);
		y += 24.0f;

		UI::CreateText({ { SidePad, y }, { usableW * 0.55f, 16_px } }, "Intensity", 12_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
		lightIntensityValueText = UI::CreateText({ { SidePad + usableW * 0.55f, y }, { usableW * 0.45f, 16_px } }, UI::FormatFloat(selLight.intensity, 1), 12_px, false, true, EditorTheme::TextPrimary, lightPaletteScroll.content);
		lightIntensityValueText.GetComponent<UIText>().alignment = TextAlignment::Right;
		lightIntensityValueText.AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		UI::CreateSlider({ { SidePad, y }, { usableW, 14_px } }, 0.1f, 50.0f, selLight.intensity, [selId](F32 v) {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
			Registry::GetComponent<PointLight>(selId).intensity = v;
			defaultLightIntensity = v;
			if (lightIntensityValueText.Valid() && Registry::IsAlive(lightIntensityValueText.Id()))
			{
				Registry::GetComponent<UIText>(lightIntensityValueText.Id()).text = UI::FormatFloat(v, 1);
			}
		}, lightPaletteScroll.content, true);
		y += 26.0f;

		UIPropertyLayout colorLayout{};
		colorLayout.parent = lightPaletteScroll.content;
		colorLayout.x = SidePad;
		colorLayout.y = y;
		colorLayout.width = usableW;
		colorLayout.stacked = true;
		colorLayout.noSerialization = true;

		UI::ColorField(
			colorLayout, "Color",
			{ selLight.color.x, selLight.color.y, selLight.color.z, 1.0f }, false,
			"LightEd_ColorPicker",
			[selId](const Color& col) {
				if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
				PointLight& pl = Registry::GetComponent<PointLight>(selId);
				pl.color = { col.r, col.g, col.b };
				defaultLightColor = pl.color;
			}
		);
		y = colorLayout.y + 2.0f;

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
			UI::CreateButton(
				{ { px, py }, { presetW, 24_px } },
				presets[p].name,
				[selId, colRgb]() {
				if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
				Registry::GetComponent<PointLight>(selId).color = colRgb;
				defaultLightColor = colRgb;
				lightPaletteDirty = true;
			},
				{ colRgb.x, colRgb.y, colRgb.z, 1.0f },
				lightPaletteScroll.content,
				true,
				true
			);
		}
		y += 62.0f;

		UI::CreateButton(
			{ { SidePad, y }, { halfW, 28_px } },
			"Duplicate",
			[selId]() {
			if (!Registry::IsAlive(selId) || !Registry::HasComponent<PointLight>(selId)) { return; }
			const Vector2 pos = Registry::GetTransform(selId).position + Vector2(Tilemap::UnitSize(), 0.0f);
			const PointLight src = Registry::GetComponent<PointLight>(selId);
			defaultLightColor = src.color;
			defaultLightRadius = src.radius;
			defaultLightIntensity = src.intensity;
			SpawnPointLightAt(pos);
		},
			EditorTheme::ButtonIdle,
			lightPaletteScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { SidePad + halfW + 6.0f, y }, { halfW, 28_px } },
			"Delete",
			[selId]() {
			DeletePointLight(selId);
		},
			EditorTheme::StopActive,
			lightPaletteScroll.content,
			true,
			true
		);
		y += 36.0f;
	}

	UI::CreatePanel({ { SidePad, y }, { usableW, 1_px } }, EditorTheme::BorderSubtle, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 8.0f;

	String listHdr(FORMAT, "SCENE LIGHTS (", lightCount, ")");
	UI::CreateText({ { SidePad, y }, { usableW, 18_px } }, listHdr, 12_px, false, false, EditorTheme::TextMuted, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 22.0f;

	if (lightCount == 0)
	{
		Entity emptyTxt = UI::CreateText(
			{ { SidePad, y }, { usableW, 52_px } },
			"No lights in scene.\nScene renders fullbright until at least one point light is placed.",
			12_px, true, false, EditorTheme::TextMuted, lightPaletteScroll.content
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
				"",
				[id]() {
				selectedLightEntity = id;
				lightPaletteDirty = true;
			},
				isSel ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt,
				lightPaletteScroll.content,
				true,
				true
			);
			UI::SetBorder(rowBtn.entity, isSel ? 1.5f : 1.0f, isSel ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle, 4.0f);

			Entity dot = UI::CreatePanel({ { 6_px, 8_px }, { 14_px, 14_px } }, { pl.color.x, pl.color.y, pl.color.z, 1.0f }, rowBtn.entity);
			UI::SetBorder(dot, 1.0f, EditorTheme::BorderSubtle, 7.0f);
			dot.AddComponent<UIIgnoreHitTest>();

			String rowLbl(FORMAT, "Light #", i + 1, "  (", UI::FormatFloat(trans.position.x, 0), ", ", UI::FormatFloat(trans.position.y, 0), ")");
			Entity txt = UI::CreateText({ { 26_px, 0_px }, { Math::Max(40.0f, usableW - 60.0f), 30_px } }, rowLbl, 12_px, false, true, EditorTheme::TextPrimary, rowBtn.entity);
			txt.GetComponent<UIText>().verticalCenter = true;
			txt.AddComponent<UIIgnoreHitTest>();


			UI::CreateButton(
				{ { SidePad + usableW - 24.0f, y + 2.0f }, { 24_px, 26_px } },
				"x",
				[id]() {
				DeletePointLight(id);
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				lightPaletteScroll.content,
				true,
				true
			);

			y += 35.0f;
		}
	}

	UI::CreateContainer({ { SidePad, y }, { usableW, 8_px } }, lightPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	UI::MarkNoSerialization(lightPaletteScroll.content, true);

	EditorUI::RestoreScrollOffset(lightPaletteScroll.viewport, savedScrollY);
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

	const bool lightToolActive = (activeTool == EditorTool::Light);
	auto SubmitQuad = EditorUI::SubmitWorldQuad;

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
			? Vector4(EditorTheme::SelectionGold.r, EditorTheme::SelectionGold.g, EditorTheme::SelectionGold.b, 1.0f)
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
		UI::SetBorder(entity, selected ? 2.5f : 1.0f, selected ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle);
	}

	for (const auto& [tileIdx, entity] : tilesetTileButtons)
	{
		bool selected = (visualBrushMode == VisualBrushMode::TilesetTile && tileIdx == selectedTilesetTileIndex);
		UI::SetBorder(entity, selected ? 2.5f : 1.0f, selected ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle);
	}

	for (const auto& [terrId, entity] : tilesetTerrainButtons)
	{
		bool selected = (visualBrushMode == VisualBrushMode::TilesetTerrain && terrId == selectedTerrainId);
		UI::SetBorder(entity, selected ? 2.5f : 1.5f, selected ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle);
	}

	for (const auto& [colType, entity] : collisionPaletteButtons)
	{
		bool selected = (colType == activeCollisionType);
		UI::SetBorder(entity, selected ? 2.5f : 1.0f, selected ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle);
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

	EditorModalManager::Open(EditorModalId::TilesetEditor);
}

static void CommitEditingMaskDraft()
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
	EditorUI::SaveScrollOffset(tilesetGridScrollViewport, savedTilesetGridScrollY);
	EditorUI::SaveScrollOffset(tilesetPropScrollViewport, savedTilesetPropScrollY);
	tilesetGridScrollViewport = {};
	tilesetPropScrollViewport = {};

	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	EditorUI::ModalFrame mf = EditorUI::BeginModal(
		EditorModalManager::Backdrop(), "Tileset & Autotile Editor",
		620.0f, 880.0f, 460.0f, 640.0f, 16.0f, 20.0f, 36.0f
	);
	Entity tilesetEditorCard = mf.card;
	const F32 cardW = mf.cardW;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;

	const F32 bodyTop = 46.0f;
	const F32 footerH = 48.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.48f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity gridBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, EditorTheme::Surface, tilesetEditorCard);
	UI::SetBorder(gridBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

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
		UI::CreateButton(
			{ { 8_px, 4_px }, { 28_px, 24_px } },
			"<",
			[]() {
			if (editingTilePage > 0) { --editingTilePage; savedTilesetGridScrollY = 0.0f; EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); }
		},
			EditorTheme::ButtonIdle,
			gridBox,
			true,
			true
		);

		String pageInfo(FORMAT, "Page ", editingTilePage + 1, "/", pageCount,
			"  (#", pageStart, "-", (pageEnd > 0 ? pageEnd - 1 : 0), ")");
		Entity pageLbl = UI::CreateText({ { 40_px, 4_px }, { Math::Max(60.0f, leftW - 80.0f), 24_px } },
			pageInfo, 12_px, false, true, EditorTheme::TextMuted, gridBox);
		pageLbl.GetComponent<UIText>().verticalCenter = true;
		pageLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
		pageLbl.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton(
			{ { leftW - 36.0f, 4_px }, { 28_px, 24_px } },
			">",
			[pageCount]() {
			if (editingTilePage + 1 < pageCount) { ++editingTilePage; savedTilesetGridScrollY = 0.0f; EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); }
		},
			EditorTheme::ButtonIdle,
			gridBox,
			true,
			true
		);
	}

	ScrollAreaEntities gridScroll = UI::CreateScrollArea(
		{ { 0_px, gridScrollTop }, { 100_pw, Math::Max(40.0f, bodyH - gridScrollTop) } }, gridBox, true
	);
	tilesetGridScrollViewport = gridScroll.viewport;
	EditorUI::RestoreScrollOffset(gridScroll.viewport, savedTilesetGridScrollY);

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

		Button cell = UI::CreateButton({ { cx, cy }, { cellSize, cellSize } }, "", [idx]() {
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
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
		}, { 1.0f, 1.0f, 1.0f, 1.0f }, gridScroll.content, true, true);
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
			p.borderColor = EditorTheme::SelectionGold;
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
			p.borderColor = EditorTheme::BorderSubtle;
		}
	}

	Entity propBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, EditorTheme::Surface, tilesetEditorCard);
	UI::SetBorder(propBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);
	ScrollAreaEntities propScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, propBox, true);
	tilesetPropScrollViewport = propScroll.viewport;
	EditorUI::RestoreScrollOffset(propScroll.viewport, savedTilesetPropScrollY);

	const F32 propPad = 10.0f;
	const F32 propW = Math::Max(140.0f, rightW - propPad * 2.0f - 10.0f);
	F32 y = 4.0f;

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Tileset Name", 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;
	Entity tsNameInput = UI::CreateTextInput({ { propPad, y }, { propW, 30_px } }, [](const String& txt) {
		editingTileset.name = txt;
	}, {}, propScroll.content, true);
	UI::SetTextInputText(tsNameInput, editingTileset.name, "Tileset name...");
	y += 38.0f;

	Vector<AssetEntry> textures = AssetRegistry::GetAssetsByType(AssetType::Texture);
	String texLabel = editingTileset.textureKey.Empty() ? "(No textures imported)" : editingTileset.textureKey;
	if (editingTex && editingTex->Width() > 0)
	{
		texLabel.Append(" (", editingTex->Width(), "x", editingTex->Height(), ")");
	}

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Sprite Sheet Texture", 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	UI::CreateButton(
		{ { propPad, y }, { 26_px, 26_px } },
		"<",
		[]() {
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);

	Entity texNameTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		texLabel, 12_px, false, true, EditorTheme::TextPrimary, propScroll.content);
	texNameTxt.GetComponent<UIText>().verticalCenter = true;
	texNameTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	texNameTxt.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { propPad + propW - 26.0f, y }, { 26_px, 26_px } },
		">",
		[]() {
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);
	y += 34.0f;

	String normLabel = editingTileset.normalTextureKey.Empty() ? "(None - Flat Normal)" : editingTileset.normalTextureKey;
	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Normal Map Sheet (Optional)", 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	UI::CreateButton(
		{ { propPad, y }, { 26_px, 26_px } },
		"<",
		[]() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty())
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);

	Entity normNameTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		normLabel, 12_px, false, true, editingTileset.normalTextureId != InvalidAssetId ? EditorTheme::TextPrimary : EditorTheme::TextMuted, propScroll.content);
	normNameTxt.GetComponent<UIText>().verticalCenter = true;
	normNameTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	normNameTxt.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { propPad + propW - 26.0f, y }, { 26_px, 26_px } },
		">",
		[]() {
		Vector<AssetEntry> texs = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (texs.Empty())
		{
			editingTileset.normalTextureKey.Clear();
			editingTileset.normalTextureId = InvalidAssetId;
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);
	y += 32.0f;

	Entity genBox = UI::CreatePanel({ { propPad, y }, { propW, 174_px } }, EditorTheme::SurfaceAlt, propScroll.content);
	UI::SetBorder(genBox, 1.0f, EditorTheme::BorderSubtle, 4.0f);

	const F32 gx = 8.0f;
	const F32 gw = Math::Max(100.0f, propW - 16.0f);
	F32 gy = 6.0f;

	UI::CreateText({ { gx, gy }, { gw, 16_px } }, "Generate Normal Map (Color & Shading)", 12_px, false, false, EditorTheme::TextPrimary, genBox).AddComponent<UIIgnoreHitTest>();
	gy += 20.0f;

	auto AddNormStepper = [&](const char* label, const String& valueStr, Function<void()> onDec, Function<void()> onInc)
	{
		Entity lbl = UI::CreateText({ { gx, gy }, { Math::Max(60.0f, gw - 104.0f), 22_px } }, label, 11_px, false, true, EditorTheme::TextMuted, genBox);
		lbl.GetComponent<UIText>().verticalCenter = true;
		lbl.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton({ { gx + gw - 100.0f, gy }, { 24_px, 22_px } }, "-", Move(onDec), EditorTheme::ButtonIdle, genBox, true, true);

		Entity valTxt = UI::CreateText({ { gx + gw - 74.0f, gy }, { 48_px, 22_px } }, valueStr, 11_px, false, true, EditorTheme::TextPrimary, genBox);
		valTxt.GetComponent<UIText>().verticalCenter = true;
		valTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
		valTxt.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton({ { gx + gw - 24.0f, gy }, { 24_px, 22_px } }, "+", Move(onInc), EditorTheme::ButtonIdle, genBox, true, true);

		gy += 24.0f;
	};

	AddNormStepper("Strength", UI::FormatFloat(normGenOptions.strength, 1),
		[]() { normGenOptions.strength = Math::Max(0.5f, Math::Round((normGenOptions.strength - 0.5f) * 10.0f) / 10.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); },
		[]() { normGenOptions.strength = Math::Min(10.0f, Math::Round((normGenOptions.strength + 0.5f) * 10.0f) / 10.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); });

	AddNormStepper("Smoothness", UI::FormatFloat(normGenOptions.softness, 2),
		[]() { normGenOptions.softness = Math::Max(0.0f, Math::Round((normGenOptions.softness - 0.1f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); },
		[]() { normGenOptions.softness = Math::Min(1.0f, Math::Round((normGenOptions.softness + 0.1f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); });

	AddNormStepper("Color/Hue Weight", UI::FormatFloat(normGenOptions.colorWeight, 2),
		[]() { normGenOptions.colorWeight = Math::Max(0.0f, Math::Round((normGenOptions.colorWeight - 0.1f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); },
		[]() { normGenOptions.colorWeight = Math::Min(1.0f, Math::Round((normGenOptions.colorWeight + 0.1f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); });

	AddNormStepper("Tile Edge Bevel", UI::FormatFloat(normGenOptions.edgeBevel, 2),
		[]() { normGenOptions.edgeBevel = Math::Max(0.0f, Math::Round((normGenOptions.edgeBevel - 0.25f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); },
		[]() { normGenOptions.edgeBevel = Math::Min(1.0f, Math::Round((normGenOptions.edgeBevel + 0.25f) * 100.0f) / 100.0f); EditorModalManager::MarkDirty(EditorModalId::TilesetEditor); });

	const F32 halfBtnW = (gw - 6.0f) * 0.5f;
	UI::CreateButton(
		{ { gx, gy }, { halfBtnW, 22_px } },
		normGenOptions.invertHeight ? "Invert: ON" : "Invert: OFF",
		[]() {
		normGenOptions.invertHeight = !normGenOptions.invertHeight;
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		normGenOptions.invertHeight ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
		genBox,
		true,
		true
	);

	UI::CreateButton(
		{ { gx + halfBtnW + 6.0f, gy }, { halfBtnW, 22_px } },
		tilesetPreviewNormals ? "View: Normals" : "View: Albedo",
		[]() {
		if (editingTileset.normalTextureId == InvalidAssetId)
		{
			tilesetPreviewNormals = false;
			SetStatusToast("Assign or generate a normal map first to preview it.", true);
			return;
		}
		tilesetPreviewNormals = !tilesetPreviewNormals;
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		tilesetPreviewNormals ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
		genBox,
		true,
		true
	);
	gy += 26.0f;

	UI::CreateButton(
		{ { gx, gy }, { gw, 26_px } },
		"Generate Normal Map",
		[]() {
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
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
		}
		else
		{
			SetStatusToast("Failed to generate normal map. Check console.", true);
		}
	},
		EditorTheme::PlayActive,
		genBox,
		true,
		true
	);

	y += 182.0f;

	String gridSummary(FORMAT, "Grid: ", editingTileset.columns, "x", editingTileset.rows, " (", tileCount, " tiles)");
	UI::CreateText({ { propPad, y }, { propW, 16_px } }, gridSummary, 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 18.0f;

	F32 col4W = (propW - 18.0f) / 4.0f;
	Entity twIn = UI::CreateTextInput({ { propPad, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(twIn.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(twIn, String(FORMAT, editingTileset.tileWidth), "W");

	Entity thIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f), y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(thIn.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(thIn, String(FORMAT, editingTileset.tileHeight), "H");

	Entity mgIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f) * 2.0f, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(mgIn.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(mgIn, String(FORMAT, editingTileset.margin), "M");

	Entity spIn = UI::CreateTextInput({ { propPad + (col4W + 6.0f) * 3.0f, y }, { col4W, 28_px } }, propScroll.content, true);
	Registry::GetComponent<UITextInput>(spIn.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(spIn, String(FORMAT, editingTileset.spacing), "S");
	y += 32.0f;

	UI::CreateButton(
		{ { propPad, y }, { propW, 26_px } },
		"Apply Slice (W / H / Margin / Spacing)",
		[twIn, thIn, mgIn, spIn]() {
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);
	y += 34.0f;

	U32 selTileCol = editingTileset.GetTileCollision(editingSelectedTile);
	String tileColLbl(FORMAT, "Tile #", editingSelectedTile, " Collision: ", CollisionTypeLabel(selTileCol));
	UI::CreateButton(
		{ { propPad, y }, { 26_px, 26_px } },
		"<",
		[]() {
		U32 next = CycleCollisionType(editingTileset.GetTileCollision(editingSelectedTile), -1);
		if (next == U32_MAX) { editingTileset.tileCollisions.Remove(editingSelectedTile); }
		else { editingTileset.tileCollisions[editingSelectedTile] = next; }
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);
	Entity tileColTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
		tileColLbl, 12_px, false, true, EditorTheme::TextPrimary, propScroll.content);
	tileColTxt.GetComponent<UIText>().verticalCenter = true;
	tileColTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	tileColTxt.AddComponent<UIIgnoreHitTest>();
	UI::CreateButton(
		{ { propPad + propW - 26.0f, y }, { 26_px, 26_px } },
		">",
		[]() {
		U32 next = CycleCollisionType(editingTileset.GetTileCollision(editingSelectedTile), 1);
		if (next == U32_MAX) { editingTileset.tileCollisions.Remove(editingSelectedTile); }
		else { editingTileset.tileCollisions[editingSelectedTile] = next; }
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);
	y += 34.0f;

	UI::CreatePanel({ { propPad, y }, { propW, 1_px } }, EditorTheme::BorderSubtle, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 8.0f;

	UI::CreateText({ { propPad, y }, { propW, 16_px } }, "AUTOTILE TERRAIN", 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
	y += 20.0f;

	UI::CreateButton(
		{ { propPad, y }, { 24_px, 26_px } },
		"<",
		[]() {
		if (editingTileset.terrains.Empty()) { return; }
		if (editingMaskDirty) { CommitEditingMaskDraft(); }
		editingTerrainIndex = (editingTerrainIndex - 1 + (I32)editingTileset.terrains.Size()) % (I32)editingTileset.terrains.Size();
		editingMaskDraft = 0;
		editingMaskDirty = false;
		editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);

	String terrHeader = editingTileset.terrains.Empty()
		? String("No Terrains")
		: String(FORMAT, editingTerrainIndex + 1, "/", editingTileset.terrains.Size(), " ", editingTileset.terrains[editingTerrainIndex].name);
	Entity terrHdrTxt = UI::CreateText({ { propPad + 28.0f, y }, { Math::Max(60.0f, propW - 154.0f), 26_px } },
		terrHeader, 12_px, false, true, EditorTheme::TextPrimary, propScroll.content);
	terrHdrTxt.GetComponent<UIText>().verticalCenter = true;
	terrHdrTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
	terrHdrTxt.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { propPad + propW - 122.0f, y }, { 24_px, 26_px } },
		">",
		[]() {
		if (editingTileset.terrains.Empty()) { return; }
		if (editingMaskDirty) { CommitEditingMaskDraft(); }
		editingTerrainIndex = (editingTerrainIndex + 1) % (I32)editingTileset.terrains.Size();
		editingMaskDraft = 0;
		editingMaskDirty = false;
		editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::ButtonIdle,
		propScroll.content,
		true,
		true
	);

	UI::CreateButton(
		{ { propPad + propW - 94.0f, y }, { 46_px, 26_px } },
		"+ Add",
		[]() {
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
		EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
	},
		EditorTheme::PlayActive,
		propScroll.content,
		true,
		true
	);

	UI::CreateButton(
		{ { propPad + propW - 44.0f, y }, { 44_px, 26_px } },
		"Del",
		[]() {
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
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
		}
	},
		{ 0.38f, 0.20f, 0.22f, 1.0f },
		propScroll.content,
		true,
		true
	);
	y += 34.0f;

	if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
	{
		TerrainRuleSet& terr = editingTileset.terrains[editingTerrainIndex];

		Entity terrNameIn = UI::CreateTextInput({ { propPad, y }, { propW, 28_px } }, [](const String& txt) {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].name = txt;
			}
		}, {}, propScroll.content, true);
		UI::SetTextInputText(terrNameIn, terr.name, "Terrain name...");
		y += 34.0f;

		F32 halfW = (propW - 6.0f) * 0.5f;
		UI::CreateButton(
			{ { propPad, y }, { halfW, 26_px } },
			"4-Bit (16)",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].mode = AutotileMode::Bitmask4;
				editingMaskDraft &= NeighborBit::CardinalMask;
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			terr.mode == AutotileMode::Bitmask4 ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { propPad + halfW + 6.0f, y }, { halfW, 26_px } },
			"Blob (47)",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].mode = AutotileMode::Blob47;
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			terr.mode == AutotileMode::Blob47 ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);
		y += 32.0f;

		String tColLbl = String("Terrain Collision: ") + CollisionTypeLabel(terr.collisionType);
		UI::CreateButton(
			{ { propPad, y }, { 26_px, 26_px } },
			"<",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.collisionType = CycleCollisionType(t.collisionType, -1);
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);
		Entity tColTxt = UI::CreateText({ { propPad + 30.0f, y }, { Math::Max(60.0f, propW - 60.0f), 26_px } },
			tColLbl, 12_px, false, true, EditorTheme::TextPrimary, propScroll.content);
		tColTxt.GetComponent<UIText>().verticalCenter = true;
		tColTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
		tColTxt.AddComponent<UIIgnoreHitTest>();
		UI::CreateButton(
			{ { propPad + propW - 26.0f, y }, { 26_px, 26_px } },
			">",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.collisionType = CycleCollisionType(t.collisionType, 1);
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);
		y += 32.0f;

		UI::CreateCheckbox({ { propPad, y }, { 18_px, 18_px } }, "Auto-Paint Collision Layer", terr.autoCollision, [](bool checked) {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].autoCollision = checked;
			}
		}, propScroll.content, true);
		y += 28.0f;

		UI::CreateText({ { propPad, y }, { propW, 16_px } }, "Quick Layout Presets", 12_px, false, false, EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
		y += 18.0f;

		F32 thirdW = (propW - 12.0f) / 3.0f;
		UI::CreateButton(
			{ { propPad, y }, { thirdW, 26_px } },
			"3x3 (9)",
			[]() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Grid3x3);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { propPad + thirdW + 6.0f, y }, { thirdW, 26_px } },
			"4x4 (16)",
			[]() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Cardinal4x4);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { propPad + (thirdW + 6.0f) * 2.0f, y }, { thirdW, 26_px } },
			"12x4 (47)",
			[]() {
			if (editingTerrainIndex >= 0)
			{
				editingTileset.ApplyStandardPreset((U16)editingTerrainIndex, StandardTilesetPreset::Blob12x4);
				editingMaskDraft = 0;
				editingMaskDirty = false;
				editingTileset.terrains[editingTerrainIndex].TryFindMaskForTile(editingSelectedTile, editingMaskDraft);
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);
		y += 34.0f;

		U8 existingTileMask = 0;
		bool tileIsBound = terr.TryFindMaskForTile(editingSelectedTile, existingTileMask);
		String ruleStatus = editingMaskDirty ? " [Unsaved]" : (tileIsBound ? " [Bound]" : " [Unbound]");
		String ruleInfo(FORMAT, "Tile #", editingSelectedTile, " Bitmask", ruleStatus, " (Rules: ", terr.maskToTile.Size(), ")");
		UI::CreateText({ { propPad, y }, { propW, 16_px } }, ruleInfo, 12_px, false, true,
			editingMaskDirty ? EditorTheme::SelectionGold : EditorTheme::TextMuted, propScroll.content).AddComponent<UIIgnoreHitTest>();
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
		UI::SetBorder(centerPreview, 2.0f, EditorTheme::SelectionGold, 3.0f);

		for (U32 s = 0; s < CountOf32(slots); ++s)
		{
			const MaskSlot& sl = slots[s];
			bool disabled = (terr.mode == AutotileMode::Bitmask4 && sl.isDiag);
			bool active = (!disabled) && ((editingMaskDraft & sl.bit) != 0);
			Color col = disabled ? Color{ 0.12f, 0.12f, 0.14f, 1.0f } : (active ? EditorTheme::PlayActive : EditorTheme::ButtonIdle);

			U8 bitFlag = sl.bit;
			UI::CreateButton(
				{ { propPad + sl.gx * (MaskCell + MaskGap), y + sl.gy * (MaskCell + MaskGap) }, { MaskCell, MaskCell } },
				sl.label,
				[bitFlag, disabled]() {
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
					EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
				},
				col, propScroll.content, true, true
			);
		}

		F32 actionX = propPad + (MaskCell + MaskGap) * 3.0f + 8.0f;
		F32 actionW = Math::Max(80.0f, propW - ((MaskCell + MaskGap) * 3.0f + 8.0f));

		UI::CreateButton(
			{ { actionX, y }, { actionW, 30_px } },
			"Bind Mask",
			[]() {
			CommitEditingMaskDraft();
			EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
		},
			EditorTheme::ButtonActive,
			propScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { actionX, y + 36.0f }, { actionW, 30_px } },
			"Unbind Tile",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				TerrainRuleSet& t = editingTileset.terrains[editingTerrainIndex];
				t.maskToTile.RemoveIf([](const U8&, U16 tileIdx) { return tileIdx == editingSelectedTile; });
				editingMaskDraft = 0;
				editingMaskDirty = false;
				EditorModalManager::MarkDirty(EditorModalId::TilesetEditor);
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { actionX, y + 72.0f }, { actionW, 30_px } },
			"Set as Icon",
			[]() {
			if (editingTerrainIndex >= 0 && editingTerrainIndex < (I32)editingTileset.terrains.Size())
			{
				editingTileset.terrains[editingTerrainIndex].iconTile = editingSelectedTile;
				SetStatusToast(String(FORMAT, "Set terrain icon to tile #", editingSelectedTile, "."));
			}
		},
			EditorTheme::ButtonIdle,
			propScroll.content,
			true,
			true
		);

		UI::CreateContainer({ { propPad, y + 110.0f }, { propW, 8_px } }, propScroll.content).AddComponent<UIIgnoreHitTest>();
	}

	F32 footY = cardH - footerH + 6.0f;
	F32 footBtnW = 140.0f;

	UI::CreateButton(
		{ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 34_px } },
		"Save Tileset",
		[]() {
		if (editingMaskDirty)
		{
			CommitEditingMaskDraft();
		}
		if (!EditorUI::IsValidFileName(editingTileset.name))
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
			EditorModalManager::Close();
		}
		else
		{
			SetStatusToast("Failed to save tileset file.", true);
		}
	},
		EditorTheme::PlayActive,
		tilesetEditorCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - footBtnW, footY }, { footBtnW, 34_px } },
		"Close",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		tilesetEditorCard,
		true,
		true
	);

}

