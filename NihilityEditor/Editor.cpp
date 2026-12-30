#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Projects/RecentProjects.hpp"
#include "Projects/ProjectBuild.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/RenderGraph.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Rendering/Shader.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Platform/DiscordRPC.hpp"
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


	void GetLevelPaths(const String& levelName, String& outTilemap, String& outEntities)
	{
		if (levelName == "temp_editor")
		{
			outTilemap = "cache://temp_editor.tilemap";
			outEntities = "cache://temp_editor.entities";
		}
		else
		{
			outTilemap = "assets://tilemaps/" + levelName + ".tilemap";
			outEntities = "assets://scenes/" + levelName + ".entities";
		}
	}

	const char* ToolName(EditorTool tool)
	{
		switch (tool)
		{
		case EditorTool::Brush:   return "Brush";
		case EditorTool::Eraser:  return "Eraser";
		case EditorTool::Fill:    return "Fill";
		case EditorTool::Rect:    return "Rect";
		case EditorTool::Line:    return "Line";
		case EditorTool::Ellipse: return "Ellipse";
		case EditorTool::Stamp:   return "Stamp";
		case EditorTool::Select:  return "Picker";
		case EditorTool::Light:   return "Light";
		case EditorTool::Entity:  return "Entity";
		default:                 return "Unknown";
		}
	}

	void CollectBrushCells(Vector2Int center, I32 brushSize, Vector<Vector2Int>& out)
	{
		const I32 sz = Math::Clamp(brushSize, 1, 7);
		const I32 halfMin = -(sz / 2);
		const I32 halfMax = halfMin + sz - 1;
		for (I32 dy = halfMin; dy <= halfMax; ++dy)
		{
			for (I32 dx = halfMin; dx <= halfMax; ++dx)
			{
				out.Push({ center.x + dx, center.y + dy });
			}
		}
	}

	void CollectRectCells(Vector2Int a, Vector2Int b, bool hollow, I32 borderThickness, Vector<Vector2Int>& out)
	{
		const I32 minX = Math::Min(a.x, b.x);
		const I32 maxX = Math::Max(a.x, b.x);
		const I32 minY = Math::Min(a.y, b.y);
		const I32 maxY = Math::Max(a.y, b.y);
		const I32 t = Math::Clamp(borderThickness, 1, 7);
		for (I32 y = minY; y <= maxY; ++y)
		{
			for (I32 x = minX; x <= maxX; ++x)
			{
				if (hollow && x >= (minX + t) && x <= (maxX - t) && y >= (minY + t) && y <= (maxY - t)) { continue; }
				out.Push({ x, y });
			}
		}
	}

	void CollectLineCells(Vector2Int a, Vector2Int b, I32 brushSize, bool snap45, Vector<Vector2Int>& out)
	{
		if (snap45)
		{
			const I32 dx = b.x - a.x;
			const I32 dy = b.y - a.y;
			const I32 adx = std::abs(dx);
			const I32 ady = std::abs(dy);
			if (adx > ady * 2)      { b.y = a.y; }
			else if (ady > adx * 2) { b.x = a.x; }
			else
			{
				const I32 d = Math::Max(adx, ady);
				b.x = a.x + (dx >= 0 ? d : -d);
				b.y = a.y + (dy >= 0 ? d : -d);
			}
		}

		I32 x0 = a.x, y0 = a.y;
		const I32 x1 = b.x, y1 = b.y;
		const I32 dx = std::abs(x1 - x0);
		const I32 dy = -std::abs(y1 - y0);
		const I32 sx = (x0 < x1) ? 1 : -1;
		const I32 sy = (y0 < y1) ? 1 : -1;
		I32 err = dx + dy;

		while (true)
		{
			CollectBrushCells({ x0, y0 }, brushSize, out);
			if (x0 == x1 && y0 == y1) { break; }
			const I32 e2 = 2 * err;
			if (e2 >= dy) { err += dy; x0 += sx; }
			if (e2 <= dx) { err += dx; y0 += sy; }
		}
	}

	void CollectEllipseCells(Vector2Int a, Vector2Int b, bool hollow, I32 borderThickness, Vector<Vector2Int>& out)
	{
		const I32 minX = Math::Min(a.x, b.x);
		const I32 maxX = Math::Max(a.x, b.x);
		const I32 minY = Math::Min(a.y, b.y);
		const I32 maxY = Math::Max(a.y, b.y);
		const F32 cx = (static_cast<F32>(minX + maxX)) * 0.5f;
		const F32 cy = (static_cast<F32>(minY + maxY)) * 0.5f;
		const F32 rx = Math::Max(0.5f, static_cast<F32>(maxX - minX) * 0.5f + 0.5f);
		const F32 ry = Math::Max(0.5f, static_cast<F32>(maxY - minY) * 0.5f + 0.5f);
		const F32 t = static_cast<F32>(Math::Clamp(borderThickness, 1, 7));
		const F32 innerRx = Math::Max(0.0f, rx - t);
		const F32 innerRy = Math::Max(0.0f, ry - t);

		for (I32 y = minY; y <= maxY; ++y)
		{
			for (I32 x = minX; x <= maxX; ++x)
			{
				const F32 nx = (static_cast<F32>(x) - cx) / rx;
				const F32 ny = (static_cast<F32>(y) - cy) / ry;
				if ((nx * nx + ny * ny) > 1.0f) { continue; }
				if (hollow && innerRx > 0.25f && innerRy > 0.25f)
				{
					const F32 inx = (static_cast<F32>(x) - cx) / innerRx;
					const F32 iny = (static_cast<F32>(y) - cy) / innerRy;
					if ((inx * inx + iny * iny) <= 1.0f) { continue; }
				}
				out.Push({ x, y });
			}
		}
	}

	const char* LayerName(TileLayer layer)
	{
		switch (layer)
		{
		case TileLayer::Background: return "Background";
		case TileLayer::Midground:  return "Midground";
		case TileLayer::Foreground: return "Foreground";
		case TileLayer::Collision:  return "Collision";
		default:                    return "Unknown";
		}
	}

	const char* StateName(EngineState state)
	{
		switch (state)
		{
		case EngineState::ProjectHub: return "Project Hub";
		case EngineState::Editor:     return "Editor";
		case EngineState::Playing:    return "Playing";
		case EngineState::Paused:     return "Paused";
		default:                      return "Unknown";
		}
	}

	bool IsCtrlDown()
	{
		return Input::ButtonDown(ButtonCode::Ctrl) ||
			Input::ButtonDown(ButtonCode::LCtrl) ||
			Input::ButtonDown(ButtonCode::RCtrl);
	}

	bool IsShiftDown()
	{
		return Input::ButtonDown(ButtonCode::Shift) ||
			Input::ButtonDown(ButtonCode::LShift) ||
			Input::ButtonDown(ButtonCode::RShift);
	}
}

void Editor::OnWindowResized(const WindowResizeEvent&)
{
	Editor::UpdateResponsiveLayout(true);
}

Editor::PendingPlayAction Editor::pendingPlayAction = Editor::PendingPlayAction::None;
bool Editor::hasPieSnapshot = false;

Entity Editor::editorRoot;
Entity Editor::topBarPanel;
Entity Editor::topBarTitleText;
Entity Editor::playControlsGroup;
Entity Editor::topRightActionsGroup;
Entity Editor::playButtonEntity;
Entity Editor::pauseButtonEntity;
Entity Editor::stepButtonEntity;
Entity Editor::stopButtonEntity;
Entity Editor::undoButtonEntity;
Entity Editor::redoButtonEntity;

Entity Editor::leftSidebarPanel;
TabBarEntities Editor::leftSidebarTabBar{};
ScrollAreaEntities Editor::leftToolsScroll{};
ScrollAreaEntities Editor::leftProjectScroll{};
Entity Editor::toolButtons[(U32)EditorTool::Count]{};
Entity Editor::layerButtons[(U32)TileLayer::Count]{};
Entity Editor::brushSizeLabel;
Entity Editor::hollowShapeCheckbox;
Entity Editor::showGridCheckbox;
Entity Editor::showCollisionCheckbox;

ScrollAreaEntities Editor::hierarchyWindowScroll{};
bool Editor::hierarchyWindowDirty = true;
F32 Editor::savedHierarchyScrollY = 0.0f;
F32 Editor::lastLeftSidebarWidth = 224.0f;

Entity Editor::viewportContainer;
TabBarEntities Editor::viewportTabBar{};
Entity Editor::viewportPanel;
Entity Editor::previewViewportPanel;
bool Editor::isPreviewViewport = false;

Entity Editor::rightPalettePanel;
TabBarEntities Editor::rightSidebarTabBar{};
Entity Editor::rightTilesHeaderText;
Entity Editor::paletteNewTilesetBtn;
Entity Editor::paletteEditTilesetBtn;
Entity Editor::paletteNewPrefabBtn;
Entity Editor::paletteEditPrefabBtn;
Entity Editor::visualPaletteRoot;
Entity Editor::collisionPaletteRoot;
Entity Editor::lightPaletteRoot;
Entity Editor::entityPaletteRoot;
Entity Editor::paletteSourceLabel;
ScrollAreaEntities Editor::visualPaletteScroll{};
ScrollAreaEntities Editor::collisionPaletteScroll{};
ScrollAreaEntities Editor::lightPaletteScroll{};
TabBarEntities Editor::entityTabBar{};
ScrollAreaEntities Editor::entityPaletteScroll{};
ScrollAreaEntities Editor::prefabListScroll{};
F32 Editor::savedPrefabTabScrollY = 0.0f;
Hashset<String> Editor::collapsedInspectorSections{};
Hashset<String> Editor::collapsedPrefabSections{};
Entity Editor::entityPosXInput;
Entity Editor::entityPosYInput;
Entity Editor::lightPosXInput;
Entity Editor::lightPosYInput;
Entity Editor::lightRadiusValueText;
Entity Editor::lightIntensityValueText;
Entity Editor::lightColorPreviewPanel;
Entity Editor::lightColorRValueText;
Entity Editor::lightColorGValueText;
Entity Editor::lightColorBValueText;
Vector<std::pair<AssetId, Entity>> Editor::visualPaletteButtons;
Vector<std::pair<U16, Entity>> Editor::tilesetTileButtons;
Vector<std::pair<U16, Entity>> Editor::tilesetTerrainButtons;
Vector<std::pair<CollisionType, Entity>> Editor::collisionPaletteButtons;

Entity Editor::statusBarPanel;
Entity Editor::statusBarText;
Entity Editor::statusBarToastText;

Entity Editor::saveMenuBackdrop;
Entity Editor::saveMenuCard;
Entity Editor::loadMenuBackdrop;
Entity Editor::loadMenuCard;
Entity Editor::projectSettingsBackdrop;
Entity Editor::projectSettingsCard;
Entity Editor::exportMenuBackdrop;
Entity Editor::exportMenuCard;
Entity Editor::exportDirInput;
Entity Editor::exportStatusText;
Entity Editor::tilesetEditorBackdrop;
Entity Editor::tilesetEditorCard;
Entity Editor::importMenuBackdrop;
Entity Editor::importMenuCard;
Entity Editor::prefabEditorBackdrop;
Entity Editor::prefabEditorCard;
Entity Editor::animatorEditorBackdrop;
Entity Editor::animatorEditorCard;
Entity Editor::postProcessBackdrop;
Entity Editor::postProcessCard;
bool Editor::postProcessModalDirty = false;
F32 Editor::savedPostProcessScrollY = 0.0f;
Entity Editor::postProcessScrollViewport{};

Entity Editor::inputMapBackdrop;
Entity Editor::inputMapCard;
Entity Editor::contextMenuPanel;
bool Editor::contextMenuOpen = false;
bool Editor::contextMenuOpenedThisFrame = false;
Vector<std::pair<AssetId, Entity>> Editor::prefabRowEntities{};
bool Editor::inputMapModalDirty = false;
F32 Editor::savedInputMapScrollY = 0.0f;
Entity Editor::inputMapScrollViewport{};

Entity Editor::sceneBrowserBackdrop;
Entity Editor::sceneBrowserCard;
bool Editor::sceneBrowserModalDirty = false;
F32 Editor::savedSceneBrowserScrollY = 0.0f;
Entity Editor::sceneBrowserScrollViewport{};

Entity Editor::projectHubRoot;
Entity Editor::hubColumn;
Entity Editor::hubHeader;
Entity Editor::hubListBackdrop;
ScrollAreaEntities Editor::hubRecentScroll{};
Entity Editor::newProjectModalRoot;
Entity Editor::newProjectCard;
Entity Editor::newProjectNameInput;
Entity Editor::newProjectDirInput;
Entity Editor::hubErrorText;

Entity Editor::dropOverlayPanel;
Entity Editor::dropOverlayLabel;

EngineState Editor::lastUiState = EngineState::Editor;
bool Editor::hubListDirty = false;
bool Editor::paletteDirty = false;
Vector2 Editor::lastWindowSize{ 0.0f, 0.0f };
F32 Editor::lastPaletteWidth = 0.0f;

EditorTool Editor::activeTool = EditorTool::Brush;
EditorTool Editor::lastTileTool = EditorTool::Brush;
TileLayer Editor::activeLayer = TileLayer::Midground;
Editor::VisualBrushMode Editor::visualBrushMode = Editor::VisualBrushMode::SingleTexture;
AssetId Editor::activeTilesetId = InvalidAssetId;
U16 Editor::selectedTilesetTileIndex = 0;
U16 Editor::selectedTerrainId = 0;
U32 Editor::selectedTextureId = U32_MAX;
CollisionType Editor::activeCollisionType = CollisionType::Solid;
String Editor::currentLevel;
String Editor::currentScenePath;
String Editor::currentSceneType = "Default";
Vector2Int Editor::hoveredTileCoord{ 0, 0 };
bool Editor::hasHoveredTile = false;

I32 Editor::tileBrushSize = 1;
bool Editor::tileShapeHollow = false;
bool Editor::tileShapeDragging = false;
bool Editor::tileShapeEraseMode = false;
Vector2Int Editor::tileShapeStart{ 0, 0 };
Vector2Int Editor::tileShapeEnd{ 0, 0 };
bool Editor::stampCapturing = false;
Vector2Int Editor::stampCaptureStart{ 0, 0 };
Vector2Int Editor::stampCaptureEnd{ 0, 0 };
I32 Editor::stampWidth = 0;
I32 Editor::stampHeight = 0;
Vector<Tile> Editor::stampTiles{};

Tileset Editor::editingTileset{};
String Editor::editingTilesetOriginalKey;
U16 Editor::editingSelectedTile = 0;
I32 Editor::editingTerrainIndex = 0;
U8 Editor::editingMaskDraft = 0;
bool Editor::editingMaskDirty = false;
U32 Editor::editingTilePage = 0;
U32 Editor::paletteTilePage = 0;
Entity Editor::tilesetGridScrollViewport{};
Entity Editor::tilesetPropScrollViewport{};
F32 Editor::savedTilesetGridScrollY = 0.0f;
F32 Editor::savedTilesetPropScrollY = 0.0f;
bool Editor::tilesetEditorDirty = false;
bool Editor::tilesetPreviewNormals = false;
NormalMapGenOptions Editor::normGenOptions{};

Entity Editor::cameraEntity;
Entity Editor::previewCameraEntity;
Vector<std::shared_ptr<Texture>> Editor::loadedTileTextures;
Queue<Editor::PendingImport> Editor::importQueue{};
Vector<Editor::StagedImportItem> Editor::stagedImports{};
I32 Editor::selectedImportIndex = 0;
bool Editor::importModalDirty = false;
Entity Editor::importListScrollViewport{};
Entity Editor::importPropScrollViewport{};
F32 Editor::savedImportListScrollY = 0.0f;
F32 Editor::savedImportPropScrollY = 0.0f;
U64 Editor::lastAssetGeneration = 0;
bool Editor::showGrid = true;

U32 Editor::selectedLightEntity = U32_MAX;
bool Editor::draggingLight = false;
Vector2 Editor::lightDragOffset{ 0.0f, 0.0f };
bool Editor::lightPaletteDirty = false;
Vector3 Editor::defaultLightColor{ 1.0f, 0.86f, 0.65f };
F32 Editor::defaultLightRadius = 80.0f;
F32 Editor::defaultLightIntensity = 8.0f;

AssetId Editor::activePrefabId = InvalidAssetId;
U32 Editor::selectedEntityId = U32_MAX;
Vector<U32> Editor::selectedEntityIds{};
bool Editor::draggingEntity = false;
Vector2 Editor::entityDragOffset{ 0.0f, 0.0f };
Editor::GizmoMode Editor::gizmoMode = Editor::GizmoMode::Move;
Editor::GizmoAxis Editor::activeGizmoAxis = Editor::GizmoAxis::None;
Editor::GizmoAxis Editor::hoveredGizmoAxis = Editor::GizmoAxis::None;
Vector2 Editor::gizmoDragStartMouse{ 0.0f, 0.0f };
Vector2 Editor::gizmoDragStartPivot{ 0.0f, 0.0f };
F32 Editor::gizmoDragStartAngle = 0.0f;
Vector<std::pair<U32, Transform2D>> Editor::gizmoInitialTransforms{};
bool Editor::marqueeSelecting = false;
Vector2 Editor::marqueeStartWorld{ 0.0f, 0.0f };
Vector2 Editor::marqueeEndWorld{ 0.0f, 0.0f };
bool Editor::marqueeAdditive = false;
bool Editor::entityPaletteDirty = false;
bool Editor::showAddComponentMenu = false;
F32 Editor::savedEntityPaletteScrollY = 0.0f;
U32 Editor::hierarchyDragEntity = U32_MAX;
U32 Editor::hierarchyDropTarget = U32_MAX;
U8 Editor::hierarchyDropMode = 0;
bool Editor::hierarchyDraggingActive = false;
Vector2 Editor::hierarchyDragStartPos{ 0.0f, 0.0f };
Vector<std::pair<U32, Entity>> Editor::hierarchyRowEntities{};
Entity Editor::hierarchyDropIndicator{};

Prefab Editor::editingPrefab{};
AssetId Editor::editingPrefabOriginalId = InvalidAssetId;
bool Editor::prefabEditorDirty = false;
Entity Editor::prefabListScrollViewport{};
Entity Editor::prefabPropScrollViewport{};
F32 Editor::savedPrefabListScrollY = 0.0f;
F32 Editor::savedPrefabPropScrollY = 0.0f;

AnimationController Editor::editingAnimator{};
AssetId Editor::editingAnimatorOriginalId = InvalidAssetId;
bool Editor::animatorEditorDirty = false;
I32 Editor::animatorEditorTab = 0;
I32 Editor::editingAnimClipIndex = 0;
I32 Editor::editingAnimFrameIndex = 0;
I32 Editor::editingAnimStateIndex = 0;
U32 Editor::editingAnimSheetPage = 0;
Entity Editor::animLeftScrollViewport{};
Entity Editor::animRightScrollViewport{};
F32 Editor::savedAnimLeftScrollY = 0.0f;
F32 Editor::savedAnimRightScrollY = 0.0f;
Entity Editor::animPreviewQuad{};
Entity Editor::animPreviewInfoText{};
bool Editor::animPreviewPlaying = true;
U32 Editor::animPreviewFrameCursor = 0;
F32 Editor::animPreviewTimer = 0.0f;
F32 Editor::animSimElapsed = 0.0f;
bool Editor::animSimFinished = false;
String Editor::animSimState{};
Hashmap<String, AnimParamValue> Editor::animSimParams{};
String Editor::animNewTrackComp = "PointLight";
String Editor::animNewTrackField = "intensity";

String Editor::toastMessage;
bool Editor::toastIsError = false;
F64 Editor::toastExpireTime = 0.0;
Path Editor::pendingExportDir;
Path Editor::lastExportedPackageDir;

EngineEditorHooks Editor::GetHooks()
{
	EngineEditorHooks hooks{};
	hooks.onInitialize = &Editor::Initialize;
	hooks.onShutdown = &Editor::Shutdown;
	hooks.onProcessPendingTransition = &Editor::ProcessPendingTransition;
	hooks.onUpdate = &Editor::Update;
	hooks.onProjectOpened = &Editor::OnProjectOpened;
	hooks.onProjectClosed = &Editor::OnProjectClosed;
	hooks.onAssetImported = &Editor::RequestPaletteRefresh;
	hooks.onRenderViewportOverlay = &Editor::RenderViewportOverlay;
	hooks.getViewportSize = &Editor::GetViewportSize;
	hooks.getViewportRect = &Editor::GetViewportRect;
	return hooks;
}

void Editor::Initialize()
{
	Logger::Trace("Initializing Level Editor...");

	RecentProjects::Load();

	BuildEditorShell();
	BuildProjectHub();
	BuildDropOverlay();

	cameraEntity = Registry::CreateEntity(Vector2{ 0.0f, 0.0f });
	cameraEntity.AddComponent<Camera>();
	cameraEntity.AddComponent<NoSerialization>();

	previewCameraEntity = Registry::CreateEntity(Vector2{ 0.0f, 0.0f });
	previewCameraEntity.AddComponent<Camera>();
	previewCameraEntity.AddComponent<NoSerialization>();

	Renderer::SetActiveCamera(cameraEntity);
	Renderer::SetEditorLightingPreview(false);
	showGrid = true;

	Input::SeedBuiltInDefaults();

	lastUiState = (SceneManager::CurrentState() == EngineState::ProjectHub) ? EngineState::Editor : EngineState::ProjectHub;
	SyncModeVisibility();
	Events::Subscribe<WindowResizeEvent>(&Editor::OnWindowResized);
	Events::Subscribe<ShaderReloadedEvent>(&Editor::OnShaderReloaded);
	Events::Subscribe<UILayoutReloadedEvent>(&Editor::OnUILayoutReloaded);
	UpdateResponsiveLayout(true);
	RefreshButtonHighlights();

	if (ProjectManager::HasActiveProject())
	{
		RebuildVisualTilePalette();
	}
	SyncDiscordPresence();
}

void Editor::SyncDiscordPresence()
{
	static U64 sessionStartUnix = 0;
	if (sessionStartUnix == 0)
	{
		sessionStartUnix = Time::SecondsSinceEpoch();
	}

	DiscordActivity act{};
	act.largeImageKey = String(DiscordRPC::EngineLargeImageKey);
	act.largeImageText = "Nihility Engine";
	act.smallImageKey = String(DiscordRPC::EngineSmallImageKey);
	act.smallImageText = "Nihility Editor";
	act.startTimestamp = sessionStartUnix;

	const EngineState st = SceneManager::CurrentState();
	if (st == EngineState::ProjectHub || !ProjectManager::HasActiveProject())
	{
		act.details = "Nihility Engine";
		act.state = "Browsing Project Hub";
	}
	else
	{
		const String& projName = ProjectManager::Active().config.name;
		act.details = "Working on " + projName;

		String sceneLabel = currentLevel.Empty() ? String("Untitled Scene") : currentLevel;
		if (st == EngineState::Playing)
		{
			act.state = "Playtesting " + sceneLabel;
		}
		else if (st == EngineState::Paused)
		{
			act.state = "Paused in " + sceneLabel;
		}
		else
		{
			act.state = "Editing " + sceneLabel;
		}
	}

	DiscordRPC::SetActivity(act);
}

void Editor::Shutdown()
{
	Logger::Trace("Shutting Down Level Editor...");
	loadedTileTextures.Clear();
	assetBrowserThumbRefs.Clear();
	assetBrowserItemCards.Clear();
	assetBrowserFolderTargets.Clear();
	ClearAssetDropTargets();
	visualPaletteButtons.Clear();
	collisionPaletteButtons.Clear();
}

void Editor::BuildEditorShell()
{
	editorRoot = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, ColBgDark);

	BuildTopBar();
	BuildLeftSidebar();

	viewportContainer = UI::CreatePanel({ { 224_px, TopBarHeight }, { 600_px, 400_px } }, ColBgDark, editorRoot);
	SetPanelBorder(viewportContainer, 1.0f, ColBorderSubtle, 0.0f);

	viewportTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, viewportContainer, 28.0f, true);
	Entity editorVpTab  = UI::AddTab(viewportTabBar.root, "Editor", true);
	Entity previewVpTab = UI::AddTab(viewportTabBar.root, "Preview", true);

	UITabBar& vpTabs = Registry::GetComponent<UITabBar>(viewportTabBar.root.Id());
	vpTabs.onTabChangedName = "Editor_ViewportTabChanged";
	UI::RegisterAction("Editor_ViewportTabChanged", []() {
		isPreviewViewport = (UI::GetActiveTab(viewportTabBar.root) == 1);
		SyncViewportMode();
	});

	viewportPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(ViewportPadding), UIValue(ViewportPadding), UIValue(ViewportPadding), UIValue(ViewportPadding) },
		{ 1.0f, 1.0f, 1.0f, 1.0f },
		editorVpTab
	);
	Registry::GetComponent<UIPanel>(viewportPanel.Id()).SetRuntimeTexture(Renderer::ViewportTextureId());

	previewViewportPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(ViewportPadding), UIValue(ViewportPadding), UIValue(ViewportPadding), UIValue(ViewportPadding) },
		{ 1.0f, 1.0f, 1.0f, 1.0f },
		previewVpTab
	);
	Registry::GetComponent<UIPanel>(previewViewportPanel.Id()).SetRuntimeTexture(Renderer::ViewportTextureId());

	BuildRightPalette();
	BuildAssetBrowser();
	BuildStatusBar();

	saveMenuBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.62f }, editorRoot);
	saveMenuBackdrop.AddComponent<UIHidden>();

	loadMenuBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.62f }, editorRoot);
	loadMenuBackdrop.AddComponent<UIHidden>();

	projectSettingsBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.62f }, editorRoot);
	projectSettingsBackdrop.AddComponent<UIHidden>();

	exportMenuBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.62f }, editorRoot);
	exportMenuBackdrop.AddComponent<UIHidden>();

	tilesetEditorBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	tilesetEditorBackdrop.AddComponent<UIHidden>();

	importMenuBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	importMenuBackdrop.AddComponent<UIHidden>();

	prefabEditorBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	prefabEditorBackdrop.AddComponent<UIHidden>();

	animatorEditorBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	animatorEditorBackdrop.AddComponent<UIHidden>();

	postProcessBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	postProcessBackdrop.AddComponent<UIHidden>();

	inputMapBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	inputMapBackdrop.AddComponent<UIHidden>();

	contextMenuPanel = UI::CreatePanel({ { 0_px, 0_px }, { 216_px, 100_px } }, ColSurfaceAlt, editorRoot);
	SetPanelBorder(contextMenuPanel, 1.0f, ColBorderSubtle, 5.0f);
	Registry::GetComponent<UIRect>(contextMenuPanel.Id()).zIndex = 2000;
	contextMenuPanel.AddComponent<UIHidden>();

	sceneBrowserBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.66f }, editorRoot);
	sceneBrowserBackdrop.AddComponent<UIHidden>();

	MarkSubtreeNoSerialization(editorRoot);
}

void Editor::BuildTopBar()
{
	topBarPanel = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, TopBarHeight } }, ColSurface, editorRoot);
	SetPanelBorder(topBarPanel, 1.0f, ColBorderSubtle, 0.0f);

	topBarTitleText = UI::CreateText(
		{ { 14_px, 0_px }, { 280_px, TopBarHeight } },
		"Nihility Editor",
		16_px, false, true, ColTextPrimary, topBarPanel
	);
	topBarTitleText.GetComponent<UIText>().verticalCenter = true;
	topBarTitleText.AddComponent<UIIgnoreHitTest>();

	playControlsGroup = UI::CreateContainer({ { 0_px, 8_px }, { 356_px, 28_px } }, topBarPanel);

	Button playBtn = UI::CreateButton({ { 0_px, 0_px }, { 64_px, 28_px } }, "Play", ColButtonIdle, playControlsGroup, true, true);
	playBtn.interactable.onClickName = "Editor_Play";
	UI::RegisterAction("Editor_Play", Editor::RequestPlay);
	playButtonEntity = playBtn.entity;

	Button pauseBtn = UI::CreateButton({ { 70_px, 0_px }, { 64_px, 28_px } }, "Pause", ColButtonIdle, playControlsGroup, true, true);
	pauseBtn.interactable.onClickName = "Editor_Pause";
	UI::RegisterAction("Editor_Pause", Editor::RequestPause);
	pauseButtonEntity = pauseBtn.entity;

	Button stepBtn = UI::CreateButton({ { 140_px, 0_px }, { 54_px, 28_px } }, "Step", ColButtonIdle, playControlsGroup, true, true);
	stepBtn.interactable.onClickName = "Editor_Step";
	UI::RegisterAction("Editor_Step", Editor::RequestStep);
	stepButtonEntity = stepBtn.entity;

	Button stopBtn = UI::CreateButton({ { 200_px, 0_px }, { 64_px, 28_px } }, "Stop", ColButtonIdle, playControlsGroup, true, true);
	stopBtn.interactable.onClickName = "Editor_Stop";
	UI::RegisterAction("Editor_Stop", Editor::RequestStop);
	stopButtonEntity = stopBtn.entity;

	Button runBtn = UI::CreateButton({ { 274_px, 0_px }, { 82_px, 28_px } }, "Runtime", { 0.18f, 0.36f, 0.52f, 1.0f }, playControlsGroup, true, true);
	runBtn.interactable.onClickName = "Editor_LaunchRuntime";
	UI::RegisterAction("Editor_LaunchRuntime", []() {
		pendingPlayAction = PendingPlayAction::LaunchRuntime;
	});

	topRightActionsGroup = UI::CreateContainer({ { 0_px, 8_px }, { 552_px, 28_px } }, topBarPanel);

	auto CloseAllModals = []()
	{
		SetEntityHidden(saveMenuBackdrop, true);
		SetEntityHidden(loadMenuBackdrop, true);
		SetEntityHidden(projectSettingsBackdrop, true);
		SetEntityHidden(exportMenuBackdrop, true);
		SetEntityHidden(tilesetEditorBackdrop, true);
		SetEntityHidden(importMenuBackdrop, true);
		SetEntityHidden(prefabEditorBackdrop, true);
		SetEntityHidden(animatorEditorBackdrop, true);
		SetEntityHidden(postProcessBackdrop, true);
		SetEntityHidden(inputMapBackdrop, true);
		SetEntityHidden(sceneBrowserBackdrop, true);
		if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
	};

	auto OpenSaveAsModal = [CloseAllModals]()
	{
		CloseAllModals();
		BuildSaveMenu();
		SetEntityHidden(saveMenuBackdrop, false);
		UI::BringWindowToFront(saveMenuBackdrop.Id());
	};

	Button undoBtn = UI::CreateButton({ { 0_px, 0_px }, { 52_px, 28_px } }, "Undo", ColButtonIdle, topRightActionsGroup, true, true);
	undoButtonEntity = undoBtn.entity;
	undoBtn.interactable.onClickName = "Editor_Undo";
	UI::RegisterAction("Editor_Undo", []() { Undo(); });

	Button redoBtn = UI::CreateButton({ { 56_px, 0_px }, { 52_px, 28_px } }, "Redo", ColButtonIdle, topRightActionsGroup, true, true);
	redoButtonEntity = redoBtn.entity;
	redoBtn.interactable.onClickName = "Editor_Redo";
	UI::RegisterAction("Editor_Redo", []() { Redo(); });

	Button saveBtn = UI::CreateButton({ { 116_px, 0_px }, { 56_px, 28_px } }, "Save", ColButtonIdle, topRightActionsGroup, true, true);
	saveBtn.interactable.onClickName = "Editor_SaveQuick";
	UI::RegisterAction("Editor_SaveQuick", [OpenSaveAsModal]() {
		if (!currentLevel.Empty())
		{
			SaveLevel(currentLevel);
			SetStatusToast("Saved scene '" + currentLevel + "'.");
			UpdateStatusText();
		}
		else
		{
			OpenSaveAsModal();
		}
	});

	Button saveAsBtn = UI::CreateButton({ { 178_px, 0_px }, { 72_px, 28_px } }, "Save As", ColButtonIdle, topRightActionsGroup, true, true);
	saveAsBtn.interactable.onClickName = "Editor_OpenSaveMenu";
	UI::RegisterAction("Editor_OpenSaveMenu", OpenSaveAsModal);

	Button scenesBtn = UI::CreateButton({ { 256_px, 0_px }, { 66_px, 28_px } }, "Scenes", ColButtonIdle, topRightActionsGroup, true, true);
	scenesBtn.interactable.onClickName = "Editor_OpenSceneBrowser";
	UI::RegisterAction("Editor_OpenSceneBrowser", []() {
		OpenSceneBrowserModal();
	});

	Button exportBtn = UI::CreateButton({ { 328_px, 0_px }, { 68_px, 28_px } }, "Export", ColPlayActive, topRightActionsGroup, true, true);
	exportBtn.interactable.onClickName = "Editor_OpenExportMenu";
	UI::RegisterAction("Editor_OpenExportMenu", [CloseAllModals]() {
		CloseAllModals();
		BuildExportMenu();
		SetEntityHidden(exportMenuBackdrop, false);
		UI::BringWindowToFront(exportMenuBackdrop.Id());
	});

	Button settingsBtn = UI::CreateButton({ { 402_px, 0_px }, { 80_px, 28_px } }, "Settings", ColButtonIdle, topRightActionsGroup, true, true);
	settingsBtn.interactable.onClickName = "Editor_OpenProjectSettings";
	UI::RegisterAction("Editor_OpenProjectSettings", [CloseAllModals]() {
		CloseAllModals();
		BuildProjectSettingsMenu();
		SetEntityHidden(projectSettingsBackdrop, false);
		UI::BringWindowToFront(projectSettingsBackdrop.Id());
	});

	Button closeBtn = UI::CreateButton({ { 488_px, 0_px }, { 64_px, 28_px } }, "Close", { 0.34f, 0.20f, 0.22f, 1.0f }, topRightActionsGroup, true, true);
	closeBtn.interactable.onClickName = "Editor_CloseProject";
	UI::RegisterAction("Editor_CloseProject", ProjectManager::RequestClose);
}

void Editor::BuildLeftSidebar()
{
	leftSidebarPanel = UI::CreatePanel({ { 0_px, TopBarHeight }, { 224_px, 500_px } }, ColSurface, editorRoot);
	SetPanelBorder(leftSidebarPanel, 1.0f, ColBorderSubtle, 0.0f);

	leftSidebarTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, leftSidebarPanel, 30.0f, true);
	Entity tileToolsTab = UI::AddTab(leftSidebarTabBar.root, "Tiles", true);
	Entity hierarchyTab = UI::AddTab(leftSidebarTabBar.root, "Hierarchy", true);
	Entity projectTab   = UI::AddTab(leftSidebarTabBar.root, "Project", true);

	UITabBar& leftTabs = Registry::GetComponent<UITabBar>(leftSidebarTabBar.root.Id());
	leftTabs.onTabChangedName = "Editor_LeftTabChanged";
	UI::RegisterAction("Editor_LeftTabChanged", []() {
		if (UI::GetActiveTab(leftSidebarTabBar.root) == 1)
		{
			hierarchyWindowDirty = true;
		}
	});

	// --- Tab 0: Tilemap Tools & Layers ---
	leftToolsScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, tileToolsTab, true);
	Registry::GetComponent<UIScrollArea>(leftToolsScroll.viewport.Id()).padding = 6.0f;

	UILayoutGroup& toolsLayout = leftToolsScroll.content.AddComponent<UILayoutGroup>();
	toolsLayout.direction = UILayoutGroup::Direction::Vertical;
	toolsLayout.spacing = 8.0f;
	toolsLayout.paddingTop = 4.0f;
	toolsLayout.paddingBottom = 10.0f;
	toolsLayout.paddingLeft = 6.0f;
	toolsLayout.paddingRight = 14.0f;
	toolsLayout.stretchCrossAxis = true;
	toolsLayout.resizeToFit = true;

	CollapsibleSectionEntities toolsSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "TILEMAP TOOLS", leftToolsScroll.content,
		false, true, { 0.30f, 0.58f, 0.90f, 1.0f }, true
	);

	auto CreateToolBtn = [&](const String& name, EditorTool tool)
	{
		Button btn = UI::CreateButton(
			{ { 0_px, 0_px }, { 100_pw, 28_px } },
			name, ColButtonIdle, toolsSec.body, true, true
		);
		btn.interactable.onClickName = "Editor_Tool_" + name;
		UI::RegisterAction(btn.interactable.onClickName, [tool]() {
			activeTool = tool;
			if (tool != EditorTool::Light && tool != EditorTool::Entity)
			{
				lastTileTool = tool;
			}
			SyncRightPaletteMode();
			RefreshButtonHighlights();
		});
		toolButtons[(U32)tool] = btn.entity;
	};

	CreateToolBtn("Brush (B)", EditorTool::Brush);
	CreateToolBtn("Eraser (E)", EditorTool::Eraser);
	CreateToolBtn("Fill (G)", EditorTool::Fill);
	CreateToolBtn("Rect (U)", EditorTool::Rect);
	CreateToolBtn("Line (K)", EditorTool::Line);
	CreateToolBtn("Ellipse (O)", EditorTool::Ellipse);
	CreateToolBtn("Stamp (M)", EditorTool::Stamp);
	CreateToolBtn("Picker (I)", EditorTool::Select);

	CollapsibleSectionEntities optsSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "TOOL OPTIONS", leftToolsScroll.content,
		false, true, { 0.72f, 0.48f, 0.92f, 1.0f }, true
	);

	{
		Entity sizeRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 26_px } }, optsSec.body);
		UILayoutGroup& sRowLay = sizeRow.AddComponent<UILayoutGroup>();
		sRowLay.direction = UILayoutGroup::Direction::Horizontal;
		sRowLay.spacing = 4.0f;

		Button decBtn = UI::CreateButton({ { 0_px, 0_px }, { 26_px, 24_px } }, "-", ColButtonIdle, sizeRow, true, true);
		decBtn.interactable.onClickName = "Editor_BrushSizeDec";
		UI::RegisterAction("Editor_BrushSizeDec", []() {
			tileBrushSize = Math::Clamp(tileBrushSize - 1, 1, 7);
			if (brushSizeLabel.Valid() && Registry::IsAlive(brushSizeLabel.Id()))
			{
				Registry::GetComponent<UIText>(brushSizeLabel.Id()).text = String(FORMAT, "Size: ", tileBrushSize, "x", tileBrushSize);
			}
		});

		brushSizeLabel = UI::CreateText({ { 0_px, 0_px }, { 100_px, 24_px } }, "Size: 1x1", 11_px, false, true, ColTextPrimary, sizeRow);
		brushSizeLabel.GetComponent<UIText>().verticalCenter = true;
		brushSizeLabel.GetComponent<UIText>().alignment = TextAlignment::Center;
		brushSizeLabel.AddComponent<UIIgnoreHitTest>();

		Button incBtn = UI::CreateButton({ { 0_px, 0_px }, { 26_px, 24_px } }, "+", ColButtonIdle, sizeRow, true, true);
		incBtn.interactable.onClickName = "Editor_BrushSizeInc";
		UI::RegisterAction("Editor_BrushSizeInc", []() {
			tileBrushSize = Math::Clamp(tileBrushSize + 1, 1, 7);
			if (brushSizeLabel.Valid() && Registry::IsAlive(brushSizeLabel.Id()))
			{
				Registry::GetComponent<UIText>(brushSizeLabel.Id()).text = String(FORMAT, "Size: ", tileBrushSize, "x", tileBrushSize);
			}
		});
	}

	hollowShapeCheckbox = UI::CreateCheckbox({ { 0_px, 0_px }, { 18_px, 18_px } }, "Hollow Shape", tileShapeHollow, optsSec.body, true);
	Registry::GetComponent<UICheckbox>(hollowShapeCheckbox.Id()).onToggleName = "Editor_HollowShape";
	UI::RegisterAction("Editor_HollowShape", []() {
		if (hollowShapeCheckbox.Valid() && Registry::IsAlive(hollowShapeCheckbox.Id()))
		{
			tileShapeHollow = Registry::GetComponent<UICheckbox>(hollowShapeCheckbox.Id()).checked;
		}
	});

	CollapsibleSectionEntities layersSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "LAYERS", leftToolsScroll.content,
		false, true, { 0.28f, 0.72f, 0.44f, 1.0f }, true
	);

	auto CreateLayerBtn = [&](const String& name, TileLayer layer)
	{
		Button btn = UI::CreateButton(
			{ { 0_px, 0_px }, { 100_pw, 28_px } },
			name, ColButtonIdle, layersSec.body, true, true
		);
		btn.interactable.onClickName = "Editor_Layer_" + name;
		UI::RegisterAction(btn.interactable.onClickName, [layer]() {
			activeLayer = layer;
			if (activeTool == EditorTool::Light || activeTool == EditorTool::Entity)
			{
				activeTool = lastTileTool;
			}
			SyncRightPaletteMode();
			const bool isCollision = (activeLayer == TileLayer::Collision);
			Tilemap::SetShowCollision(isCollision);
			SetCheckboxVisual(showCollisionCheckbox, isCollision);
			RefreshButtonHighlights();
		});
		layerButtons[(U32)layer] = btn.entity;
	};

	CreateLayerBtn("Background", TileLayer::Background);
	CreateLayerBtn("Midground", TileLayer::Midground);
	CreateLayerBtn("Foreground", TileLayer::Foreground);
	CreateLayerBtn("Collision", TileLayer::Collision);

	// --- Tab 1: Entity Hierarchy ---
	hierarchyWindowScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, hierarchyTab, true);
	Registry::GetComponent<UIScrollArea>(hierarchyWindowScroll.viewport.Id()).padding = 6.0f;

	// --- Tab 2: View & Project ---
	leftProjectScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, projectTab, true);
	Registry::GetComponent<UIScrollArea>(leftProjectScroll.viewport.Id()).padding = 6.0f;

	UILayoutGroup& projectLayout = leftProjectScroll.content.AddComponent<UILayoutGroup>();
	projectLayout.direction = UILayoutGroup::Direction::Vertical;
	projectLayout.spacing = 8.0f;
	projectLayout.paddingTop = 4.0f;
	projectLayout.paddingBottom = 10.0f;
	projectLayout.paddingLeft = 6.0f;
	projectLayout.paddingRight = 14.0f;
	projectLayout.stretchCrossAxis = true;
	projectLayout.resizeToFit = true;

	CollapsibleSectionEntities viewSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "VIEW", leftProjectScroll.content,
		false, true, { 0.88f, 0.62f, 0.26f, 1.0f }, true
	);

	Entity gridRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, viewSec.body);
	showGridCheckbox = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Grid", true, gridRow, true);
	Registry::GetComponent<UICheckbox>(showGridCheckbox.Id()).onToggleName = "Editor_ToggleGrid";
	UI::RegisterAction("Editor_ToggleGrid", []() {
		showGrid = Registry::GetComponent<UICheckbox>(showGridCheckbox.Id()).checked;
	});
	UI::BindCheckbox(showGridCheckbox, []() { return showGrid; });

	Entity colRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, viewSec.body);
	showCollisionCheckbox = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Collisions", false, colRow, true);
	Registry::GetComponent<UICheckbox>(showCollisionCheckbox.Id()).onToggleName = "Editor_ToggleCollision";
	UI::RegisterAction("Editor_ToggleCollision", []() {
		Tilemap::SetShowCollision(Registry::GetComponent<UICheckbox>(showCollisionCheckbox.Id()).checked);
	});

	Button resetCamBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reset View", ColButtonIdle, viewSec.body, true, true
	);
	resetCamBtn.interactable.onClickName = "Editor_ResetCamera";
	UI::RegisterAction("Editor_ResetCamera", []() {
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			Transform2D& t = Registry::GetTransform(cameraEntity.Id());
			t.position = { 0.0f, 0.0f };
			t.scale = { 1.0f, 1.0f };
		}
	});

	CollapsibleSectionEntities debugSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "DEBUG", leftProjectScroll.content,
		false, true, { 0.24f, 0.80f, 0.72f, 1.0f }, true
	);

	Entity dbgEnRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgEnCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Debug Draw (F4)", DebugDraw::IsEnabled(), dbgEnRow, true);
	Registry::GetComponent<UICheckbox>(dbgEnCb.Id()).onToggleName = "Editor_ToggleDebugDraw";
	UI::RegisterAction("Editor_ToggleDebugDraw", [dbgEnCb]() {
		if (Registry::IsAlive(dbgEnCb.Id()))
		{
			DebugDraw::SetEnabled(Registry::GetComponent<UICheckbox>(dbgEnCb.Id()).checked);
		}
	});
	UI::BindCheckbox(dbgEnCb, &DebugDraw::IsEnabled);

	Entity dbgColRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgColCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Colliders", DebugDraw::ShowColliders(), dbgColRow, true);
	Registry::GetComponent<UICheckbox>(dbgColCb.Id()).onToggleName = "Editor_ToggleDebugColliders";
	UI::RegisterAction("Editor_ToggleDebugColliders", [dbgColCb]() {
		if (Registry::IsAlive(dbgColCb.Id()))
		{
			DebugDraw::SetShowColliders(Registry::GetComponent<UICheckbox>(dbgColCb.Id()).checked);
		}
	});
	UI::BindCheckbox(dbgColCb, &DebugDraw::ShowColliders);

	Entity dbgVelRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgVelCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Velocities", DebugDraw::ShowVelocities(), dbgVelRow, true);
	Registry::GetComponent<UICheckbox>(dbgVelCb.Id()).onToggleName = "Editor_ToggleDebugVelocities";
	UI::RegisterAction("Editor_ToggleDebugVelocities", [dbgVelCb]() {
		if (Registry::IsAlive(dbgVelCb.Id()))
		{
			DebugDraw::SetShowVelocities(Registry::GetComponent<UICheckbox>(dbgVelCb.Id()).checked);
		}
	});
	UI::BindCheckbox(dbgVelCb, &DebugDraw::ShowVelocities);

	Entity dbgCamRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgCamCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Camera Bounds", DebugDraw::ShowCameraBounds(), dbgCamRow, true);
	Registry::GetComponent<UICheckbox>(dbgCamCb.Id()).onToggleName = "Editor_ToggleDebugCamBounds";
	UI::RegisterAction("Editor_ToggleDebugCamBounds", [dbgCamCb]() {
		if (Registry::IsAlive(dbgCamCb.Id()))
		{
			DebugDraw::SetShowCameraBounds(Registry::GetComponent<UICheckbox>(dbgCamCb.Id()).checked);
		}
	});
	UI::BindCheckbox(dbgCamCb, &DebugDraw::ShowCameraBounds);

	Entity tsLbl = UI::CreateText({ { 2_px, 0_px }, { 100_pw, 16_px } }, "Time Scale", 12_px, false, false, ColTextMuted, debugSec.body);
	tsLbl.AddComponent<UIIgnoreHitTest>();

	Entity tsRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 24_px } }, debugSec.body);
	constexpr F64 kTimeScales[] = { 0.25, 0.5, 1.0, 2.0 };
	constexpr const char* kTimeScaleLabels[] = { ".25x", ".5x", "1x", "2x" };
	for (U32 ti = 0; ti < CountOf32(kTimeScales); ++ti)
	{
		F64 sc = kTimeScales[ti];
		Button tb = UI::CreateButton({ { static_cast<F32>(ti) * 44.0f, 0_px }, { 40_px, 24_px } }, kTimeScaleLabels[ti], ColButtonIdle, tsRow, true, true);
		tb.interactable.onClickName = String(FORMAT, "Editor_TimeScale_", ti);
		UI::RegisterAction(tb.interactable.onClickName, [sc]() {
			Time::SetTimeScale(sc);
			SetStatusToast(String(FORMAT, "Time Scale: ", EditorUI::FormatFloat(static_cast<F32>(sc), 2), "x"), false, 2.5);
		});
		UI::BindPanelColor(tb.entity, [sc]() {
			return (Math::Abs(Time::TimeScale() - sc) < 0.01) ? ColButtonActive : ColButtonIdle;
		});
	}

	CollapsibleSectionEntities projectSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "PROJECT", leftProjectScroll.content,
		false, true, { 0.66f, 0.42f, 0.88f, 1.0f }, true
	);

	Button importBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Import Assets", ColButtonActive, projectSec.body, true, true
	);
	importBtn.interactable.onClickName = "Editor_ImportAssets";
	UI::RegisterAction("Editor_ImportAssets", []() {
		if (!ProjectManager::HasActiveProject()) { return; }
		Vector<Path> files = Platform::OpenAssetFilesDialog();
		if (files.Empty()) { return; }
		stagedImports.Clear();
		for (const Path& p : files)
		{
			StageImportPath(p, {});
		}
		if (!stagedImports.Empty())
		{
			OpenImportModal();
		}
		else
		{
			SetStatusToast("No supported asset files selected.", true);
		}
	});

	Button scenesSidebarBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Scene Browser", ColButtonIdle, projectSec.body, true, true
	);
	scenesSidebarBtn.interactable.onClickName = "Editor_SidebarScenes";
	UI::RegisterAction("Editor_SidebarScenes", []() {
		OpenSceneBrowserModal();
	});

	Button animatorsBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Animators", ColButtonIdle, projectSec.body, true, true
	);
	animatorsBtn.interactable.onClickName = "Editor_OpenAnimators";
	UI::RegisterAction("Editor_OpenAnimators", []() {
		OpenAnimatorEditor(false, InvalidAssetId);
	});

	Button postFxBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Post FX", ColButtonIdle, projectSec.body, true, true
	);
	postFxBtn.interactable.onClickName = "Editor_OpenPostFX";
	UI::RegisterAction("Editor_OpenPostFX", []() {
		OpenPostProcessModal();
	});

	Button inputMapBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Input Map", ColButtonIdle, projectSec.body, true, true
	);
	inputMapBtn.interactable.onClickName = "Editor_OpenInputMap";
	UI::RegisterAction("Editor_OpenInputMap", []() {
		OpenInputMapModal();
	});

	Button reloadShadersBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reload Shaders", ColButtonIdle, projectSec.body, true, true
	);
	reloadShadersBtn.interactable.onClickName = "Editor_ReloadShaders";
	UI::RegisterAction("Editor_ReloadShaders", []() {
		U32 count = Shader::ReloadAll();
		SetStatusToast(String(FORMAT, "Reloaded ", count, " shader(s)."), false, 3.0);
	});

	Button reloadBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reload C++", ColButtonIdle, projectSec.body, true, true
	);
	reloadBtn.interactable.onClickName = "Editor_ReloadCpp";
	UI::RegisterAction("Editor_ReloadCpp", []() {
		pendingPlayAction = PendingPlayAction::ReloadModule;
	});

	Button openFolderBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Open Folder", ColButtonIdle, projectSec.body, true, true
	);
	openFolderBtn.interactable.onClickName = "Editor_OpenProjectFolder";
	UI::RegisterAction("Editor_OpenProjectFolder", []() {
		if (ProjectManager::HasActiveProject())
		{
			Platform::OpenPathInExplorer(ProjectManager::Active().rootDirectory);
		}
	});

	Button openVcxprojBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Open IDE", ColButtonIdle, projectSec.body, true, true
	);
	openVcxprojBtn.interactable.onClickName = "Editor_OpenVcxproj";
	UI::RegisterAction("Editor_OpenVcxproj", []() {
		if (ProjectManager::HasActiveProject())
		{
			const Project& proj = ProjectManager::Active();
			Path vcxproj = proj.rootDirectory / (proj.config.name + ".vcxproj");
			if (FileSystem::IsFile(vcxproj))
			{
				Platform::OpenPathInExplorer(vcxproj);
			}
			else
			{
				SetStatusToast("No .vcxproj found in project root.", true);
			}
		}
	});
}

void Editor::BuildRightPalette()
{
	rightPalettePanel = UI::CreatePanel({ { 784_px, TopBarHeight }, { 260_px, 500_px } }, ColSurface, editorRoot);
	SetPanelBorder(rightPalettePanel, 1.0f, ColBorderSubtle, 0.0f);

	rightSidebarTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightPalettePanel, 30.0f, true);
	Entity tilesTabContent  = UI::AddTab(rightSidebarTabBar.root, "Tiles", true);
	Entity entityTabContent = UI::AddTab(rightSidebarTabBar.root, "Entities", true);
	Entity lightsTabContent = UI::AddTab(rightSidebarTabBar.root, "Lights", true);

	UITabBar& rightTabs = Registry::GetComponent<UITabBar>(rightSidebarTabBar.root.Id());
	rightTabs.onTabChangedName = "Editor_RightTabChanged";
	UI::RegisterAction("Editor_RightTabChanged", []() {
		const I32 tab = UI::GetActiveTab(rightSidebarTabBar.root);
		if (tab == 0)
		{
			if (activeTool == EditorTool::Entity || activeTool == EditorTool::Light)
			{
				activeTool = lastTileTool;
			}
		}
		else if (tab == 1)
		{
			activeTool = EditorTool::Entity;
		}
		else if (tab == 2)
		{
			activeTool = EditorTool::Light;
		}
		SyncRightPaletteMode();
		RefreshButtonHighlights();
	});

	// --- Tab 0: Tilemap Sprites & Tilesets (and Collision Palette) ---
	Entity tilesHeaderBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, PaletteHeaderHeight } }, ColSurfaceAlt, tilesTabContent);
	SetPanelBorder(tilesHeaderBar, 1.0f, ColBorderSubtle, 0.0f);

	rightTilesHeaderText = UI::CreateText(
		{ { 10_px, 0_px }, { 100_pw, PaletteHeaderHeight }, { 0.0f, 0.0f }, 0_px, 108_px, 0_px, 0_px },
		"Tile Palette", 13_px, false, true, ColTextPrimary, tilesHeaderBar
	);
	rightTilesHeaderText.GetComponent<UIText>().verticalCenter = true;
	rightTilesHeaderText.AddComponent<UIIgnoreHitTest>();

	Button newTsBtn = UI::CreateButton({ { -102_px, 5_px }, { 48_px, 24_px }, { 1.0f, 0.0f } }, "+ Set", ColButtonActive, tilesHeaderBar, true, true);
	newTsBtn.interactable.onClickName = "Editor_NewTileset";
	UI::RegisterAction("Editor_NewTileset", []() {
		OpenTilesetEditor(true);
	});
	paletteNewTilesetBtn = newTsBtn.entity;

	Button editTsBtn = UI::CreateButton({ { -50_px, 5_px }, { 44_px, 24_px }, { 1.0f, 0.0f } }, "Edit", ColButtonIdle, tilesHeaderBar, true, true);
	editTsBtn.interactable.onClickName = "Editor_EditTileset";
	UI::RegisterAction("Editor_EditTileset", []() {
		OpenTilesetEditor(activeTilesetId == InvalidAssetId);
	});
	paletteEditTilesetBtn = editTsBtn.entity;

	visualPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(PaletteHeaderHeight), 0_px, 0_px, 0_px },
		tilesTabContent
	);
	collisionPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(PaletteHeaderHeight), 0_px, 0_px, 0_px },
		tilesTabContent
	);
	collisionPaletteRoot.AddComponent<UIHidden>();

	Entity sourceBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, 32_px } }, ColSurfaceAlt, visualPaletteRoot);
	SetPanelBorder(sourceBar, 1.0f, ColBorderSubtle, 0.0f);

	Button prevSrcBtn = UI::CreateButton({ { 4_px, 4_px }, { 24_px, 24_px } }, "<", ColButtonIdle, sourceBar, true, true);
	prevSrcBtn.interactable.onClickName = "Palette_PrevSource";
	UI::RegisterAction("Palette_PrevSource", []() {
		Vector<std::shared_ptr<Tileset>> sets = TilesetManager::GetAllLoaded();
		if (sets.Empty()) { activeTilesetId = InvalidAssetId; paletteDirty = true; return; }
		if (activeTilesetId == InvalidAssetId)
		{
			activeTilesetId = sets.Back()->id;
		}
		else
		{
			I32 idx = -1;
			for (I32 i = 0; i < (I32)sets.Size(); ++i)
			{
				if (sets[i]->id == activeTilesetId) { idx = i; break; }
			}
			if (idx <= 0) { activeTilesetId = InvalidAssetId; }
			else { activeTilesetId = sets[idx - 1]->id; }
		}
		paletteDirty = true;
	});

	paletteSourceLabel = UI::CreateText(
		{ { 32_px, 0_px }, { 100_pw, 32_px }, { 0.0f, 0.0f }, 0_px, 64_px, 0_px, 0_px },
		"Single Textures", 13_px, false, true, ColTextPrimary, sourceBar
	);
	paletteSourceLabel.GetComponent<UIText>().verticalCenter = true;
	paletteSourceLabel.GetComponent<UIText>().alignment = TextAlignment::Center;
	paletteSourceLabel.AddComponent<UIIgnoreHitTest>();

	Button nextSrcBtn = UI::CreateButton({ { -28_px, 4_px }, { 24_px, 24_px }, { 1.0f, 0.0f } }, ">", ColButtonIdle, sourceBar, true, true);
	nextSrcBtn.interactable.onClickName = "Palette_NextSource";
	UI::RegisterAction("Palette_NextSource", []() {
		Vector<std::shared_ptr<Tileset>> sets = TilesetManager::GetAllLoaded();
		if (sets.Empty()) { activeTilesetId = InvalidAssetId; paletteDirty = true; return; }
		if (activeTilesetId == InvalidAssetId)
		{
			activeTilesetId = sets.Front()->id;
		}
		else
		{
			I32 idx = -1;
			for (I32 i = 0; i < (I32)sets.Size(); ++i)
			{
				if (sets[i]->id == activeTilesetId) { idx = i; break; }
			}
			if (idx < 0 || idx + 1 >= (I32)sets.Size()) { activeTilesetId = InvalidAssetId; }
			else { activeTilesetId = sets[idx + 1]->id; }
		}
		paletteDirty = true;
	});

	visualPaletteScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 32_px, 0_px, 0_px, 0_px }, visualPaletteRoot, true);
	collisionPaletteScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, collisionPaletteRoot, true);

	// --- Tab 1: Entity Editor (Inspector & Prefabs) ---
	Entity entityHeaderBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, PaletteHeaderHeight } }, ColSurfaceAlt, entityTabContent);
	SetPanelBorder(entityHeaderBar, 1.0f, ColBorderSubtle, 0.0f);

	Entity entHdrTxt = UI::CreateText(
		{ { 10_px, 0_px }, { 100_pw, PaletteHeaderHeight }, { 0.0f, 0.0f }, 0_px, 108_px, 0_px, 0_px },
		"Entity Editor", 13_px, false, true, ColTextPrimary, entityHeaderBar
	);
	entHdrTxt.GetComponent<UIText>().verticalCenter = true;
	entHdrTxt.AddComponent<UIIgnoreHitTest>();

	Button newPfBtn = UI::CreateButton({ { -102_px, 5_px }, { 48_px, 24_px }, { 1.0f, 0.0f } }, "+ New", ColButtonActive, entityHeaderBar, true, true);
	newPfBtn.interactable.onClickName = "Editor_NewPrefab";
	UI::RegisterAction("Editor_NewPrefab", []() {
		OpenPrefabEditor(true);
	});
	paletteNewPrefabBtn = newPfBtn.entity;

	Button editPfBtn = UI::CreateButton({ { -50_px, 5_px }, { 44_px, 24_px }, { 1.0f, 0.0f } }, "Edit", ColButtonIdle, entityHeaderBar, true, true);
	editPfBtn.interactable.onClickName = "Editor_EditPrefab";
	UI::RegisterAction("Editor_EditPrefab", []() {
		OpenPrefabEditor(activePrefabId == InvalidAssetId, activePrefabId);
	});
	paletteEditPrefabBtn = editPfBtn.entity;

	entityPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(PaletteHeaderHeight), 0_px, 0_px, 0_px },
		entityTabContent
	);
	entityTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, entityPaletteRoot, 26.0f, true);
	Entity inspectorTabContent = UI::AddTab(entityTabBar.root, "Inspector", true);
	Entity prefabsTabContent = UI::AddTab(entityTabBar.root, "Prefabs", true);
	entityPaletteScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, inspectorTabContent, true);
	prefabListScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, prefabsTabContent, true);

	// --- Tab 2: Light Editor ---
	lightPaletteRoot = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 100_ph } }, lightsTabContent);
	lightPaletteScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, lightPaletteRoot, true);

	RebuildCollisionPalette();
}

void Editor::BuildStatusBar()
{
	statusBarPanel = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, StatusBarHeight } }, ColSurfaceAlt, editorRoot);
	SetPanelBorder(statusBarPanel, 1.0f, ColBorderSubtle, 0.0f);

	statusBarText = UI::CreateText(
		{ { 12_px, 0_px }, { 55_pw, StatusBarHeight } },
		"Editor", 13_px, false, true, ColTextMuted, statusBarPanel
	);
	statusBarText.GetComponent<UIText>().verticalCenter = true;
	statusBarText.AddComponent<UIIgnoreHitTest>();

	statusBarToastText = UI::CreateText(
		{ { 55_pw, 0_px }, { 45_pw, StatusBarHeight }, { 0.0f, 0.0f }, 0_px, 12_px, 0_px, 0_px },
		"", 13_px, false, true, ColTextPrimary, statusBarPanel
	);
	statusBarToastText.GetComponent<UIText>().verticalCenter = true;
	statusBarToastText.GetComponent<UIText>().alignment = TextAlignment::Right;
	statusBarToastText.AddComponent<UIIgnoreHitTest>();
}

void Editor::UpdateResponsiveLayout(bool force)
{
	Vector2 vp = UI::WindowSize();
	if (vp.x < 1.0f || vp.y < 1.0f) { return; }

	if (!force && Math::Abs(vp.x - lastWindowSize.x) < 0.5f && Math::Abs(vp.y - lastWindowSize.y) < 0.5f)
	{
		return;
	}
	lastWindowSize = vp;

	const F32 winW = Math::FloorF(vp.x);
	const F32 winH = Math::FloorF(vp.y);

	const F32 leftW = Math::FloorF(Math::Clamp(winW * 0.18f, 212.0f, 256.0f));
	const F32 rightW = Math::FloorF(Math::Clamp(winW * 0.22f, 216.0f, 290.0f));
	const F32 centerH = Math::Max(80.0f, winH - TopBarHeight - StatusBarHeight);
	const F32 centerW = Math::Max(120.0f, winW - leftW - rightW);

	SetRectPixels(topBarPanel, 0.0f, 0.0f, winW, TopBarHeight);

	const F32 rightActionsW = 552.0f;
	const F32 playGroupW = 356.0f;
	const F32 rightActionsX = Math::FloorF(Math::Max(12.0f, winW - rightActionsW - 12.0f));
	const F32 maxPlayX = Math::FloorF(Math::Max(12.0f, rightActionsX - playGroupW - 12.0f));
	const F32 idealPlayX = Math::FloorF((winW - playGroupW) * 0.5f);
	const F32 playGroupX = Math::Clamp(idealPlayX, 12.0f, maxPlayX);
	const F32 titleMaxW = Math::Max(0.0f, playGroupX - 24.0f);

	SetRectPixels(topBarTitleText, 14.0f, 0.0f, titleMaxW, TopBarHeight);
	SetRectPixels(playControlsGroup, playGroupX, 8.0f, playGroupW, 28.0f);
	SetRectPixels(topRightActionsGroup, rightActionsX, 8.0f, rightActionsW, 28.0f);

	SetRectPixels(leftSidebarPanel, 0.0f, TopBarHeight, leftW, centerH);

	const F32 assetH = assetBrowserCollapsed ? 28.0f : Math::FloorF(Math::Clamp(centerH * 0.30f, 160.0f, 226.0f));
	const F32 vpH = Math::Max(80.0f, centerH - assetH);
	SetRectPixels(viewportContainer, leftW, TopBarHeight, centerW, vpH);
	SetRectPixels(assetBrowserPanel, leftW, TopBarHeight + vpH, centerW, assetH);
	if (Math::Abs(centerW - lastAssetBrowserWidth) > 4.0f)
	{
		lastAssetBrowserWidth = centerW;
		assetBrowserDirty = true;
	}

	SetRectPixels(rightPalettePanel, leftW + centerW, TopBarHeight, rightW, centerH);

	SetRectPixels(statusBarPanel, 0.0f, winH - StatusBarHeight, winW, StatusBarHeight);

	if (Math::Abs(leftW - lastLeftSidebarWidth) > 4.0f)
	{
		lastLeftSidebarWidth = leftW;
		hierarchyWindowDirty = true;
	}

	if (Math::Abs(rightW - lastPaletteWidth) > 4.0f)
	{
		lastPaletteWidth = rightW;
		RebuildCollisionPalette();
		lightPaletteDirty = true;
		entityPaletteDirty = true;
		if (ProjectManager::HasActiveProject())
		{
			paletteDirty = true;
		}
	}

	const F32 hubColW = Math::Clamp(winW - 64.0f, 360.0f, 860.0f);
	const F32 hubColH = Math::Max(220.0f, winH - 72.0f);
	const F32 hubColX = (winW - hubColW) * 0.5f;
	SetRectPixels(hubColumn, hubColX, 36.0f, hubColW, hubColH);
	SetRectPixels(hubHeader, 0.0f, 0.0f, hubColW, 48.0f);
	SetRectPixels(hubListBackdrop, 0.0f, 64.0f, hubColW, Math::Max(120.0f, hubColH - 64.0f));
	hubListDirty = true;

	if (newProjectCard.Valid() && Registry::IsAlive(newProjectCard.Id()))
	{
		F32 cardW = Math::Clamp(winW - 32.0f, 320.0f, 540.0f);
		F32 cardH = 296.0f;
		SetRectPixels(newProjectCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
	if (saveMenuCard.Valid() && Registry::IsAlive(saveMenuCard.Id()))
	{
		F32 cardW = Math::Clamp(winW - 32.0f, 320.0f, 400.0f);
		F32 cardH = 266.0f;
		SetRectPixels(saveMenuCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
	if (!Registry::HasComponent<UIHidden>(sceneBrowserBackdrop.Id()))
	{
		sceneBrowserModalDirty = true;
	}
	if (loadMenuCard.Valid() && Registry::IsAlive(loadMenuCard.Id()))
	{
		F32 cardW = Math::Clamp(winW - 32.0f, 300.0f, 380.0f);
		F32 cardH = Math::Clamp(winH - 48.0f, 220.0f, 400.0f);
		SetRectPixels(loadMenuCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
	if (projectSettingsCard.Valid() && Registry::IsAlive(projectSettingsCard.Id()))
	{
		F32 cardW = Math::Clamp(winW - 32.0f, 380.0f, 520.0f);
		F32 cardH = 560.0f;
		SetRectPixels(projectSettingsCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
	if (exportMenuCard.Valid() && Registry::IsAlive(exportMenuCard.Id()))
	{
		F32 cardW = Math::Clamp(winW - 32.0f, 360.0f, 520.0f);
		F32 cardH = 264.0f;
		SetRectPixels(exportMenuCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
	if (tilesetEditorBackdrop.Valid() && Registry::IsAlive(tilesetEditorBackdrop.Id()) &&
		!Registry::HasComponent<UIHidden>(tilesetEditorBackdrop.Id()))
	{
		tilesetEditorDirty = true;
	}
	if (importMenuBackdrop.Valid() && Registry::IsAlive(importMenuBackdrop.Id()) &&
		!Registry::HasComponent<UIHidden>(importMenuBackdrop.Id()))
	{
		importModalDirty = true;
	}
	if (prefabEditorBackdrop.Valid() && Registry::IsAlive(prefabEditorBackdrop.Id()) &&
		!Registry::HasComponent<UIHidden>(prefabEditorBackdrop.Id()))
	{
		prefabEditorDirty = true;
	}
	if (animatorEditorBackdrop.Valid() && Registry::IsAlive(animatorEditorBackdrop.Id()) &&
		!Registry::HasComponent<UIHidden>(animatorEditorBackdrop.Id()))
	{
		animatorEditorDirty = true;
	}
}


void Editor::RefreshButtonHighlights()
{
	for (U32 i = 0; i < (U32)EditorTool::Count; ++i)
	{
		SetButtonVisual(toolButtons[i], ((EditorTool)i == activeTool) ? ColButtonActive : ColButtonIdle);
	}

	for (U32 i = 0; i < (U32)TileLayer::Count; ++i)
	{
		SetButtonVisual(layerButtons[i], ((TileLayer)i == activeLayer) ? ColButtonActive : ColButtonIdle);
	}

	EngineState state = SceneManager::CurrentState();
	SetButtonVisual(playButtonEntity, (state == EngineState::Playing) ? ColPlayActive : ColButtonIdle);
	SetButtonVisual(pauseButtonEntity, (state == EngineState::Paused) ? ColPauseActive : ColButtonIdle);
	SetButtonVisual(stopButtonEntity, (state == EngineState::Playing || state == EngineState::Paused) ? ColStopActive : ColButtonIdle);

	const Color disabledBtn{ 0.13f, 0.13f, 0.15f, 1.0f };
	SetButtonVisual(undoButtonEntity, (state == EngineState::Editor && CanUndo()) ? ColButtonIdle : disabledBtn);
	SetButtonVisual(redoButtonEntity, (state == EngineState::Editor && CanRedo()) ? ColButtonIdle : disabledBtn);

	UpdateStatusText();
}

void Editor::UpdateStatusText()
{
	if (topBarTitleText.Valid() && Registry::IsAlive(topBarTitleText.Id()))
	{
		String title = ProjectManager::HasActiveProject() ? ProjectManager::Active().config.name : String("Nihility Editor");
		if (!currentLevel.Empty())
		{
			title += "  -  " + currentLevel;
		}
		Registry::GetComponent<UIText>(topBarTitleText.Id()).text = Move(title);
	}

	if (statusBarText.Valid() && Registry::IsAlive(statusBarText.Id()))
	{
		F32 zoomPct = 100.0f;
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			zoomPct = Registry::GetTransform(cameraEntity.Id()).scale.x * 100.0f;
		}

		String status(FORMAT,
			"Mode: ", StateName(SceneManager::CurrentState()),
			"   |   Tool: ", ToolName(activeTool),
			"   |   Layer: ", LayerName(activeLayer),
			"   |   Entities: ", GetWorldSceneEntities().Size(),
			"   |   Lights: ", Registry::View<PointLight>().Size(),
			"   |   Zoom: ", (I32)Math::Round(zoomPct), "%");

		if (hasHoveredTile)
		{
			status.Append("   |   Tile: (", hoveredTileCoord.x, ", ", hoveredTileCoord.y, ")");
		}

		Registry::GetComponent<UIText>(statusBarText.Id()).text = Move(status);
	}
	if (statusBarToastText.Valid() && Registry::IsAlive(statusBarToastText.Id()))
	{
		UIText& toastText = Registry::GetComponent<UIText>(statusBarToastText.Id());
		if (!toastMessage.Empty() && Time::AbsoluteTime() < toastExpireTime)
		{
			toastText.text = toastMessage;
			toastText.color = toastIsError
				? Color{ 0.96f, 0.42f, 0.42f, 1.0f }
				: Color{ 0.45f, 0.88f, 0.58f, 1.0f };
		}
		else
		{
			toastMessage.Clear();
			toastText.text.Clear();
		}
	}
}

void Editor::SetStatusToast(const String& message, bool isError, F64 durationSec)
{
	toastMessage = message;
	toastIsError = isError;
	toastExpireTime = Time::AbsoluteTime() + durationSec;
	UpdateStatusText();
}

void Editor::OpenContextMenu(const Vector2& screenPos, Vector<ContextMenuItem> items)
{
	if (!contextMenuPanel.Valid() || !Registry::IsAlive(contextMenuPanel.Id())) { return; }
	if (items.Empty()) { CloseContextMenu(); return; }

	UI::DestroyChildren(contextMenuPanel);

	constexpr F32 MenuW = 216.0f;
	constexpr F32 Pad = 5.0f;
	constexpr F32 RowH = 26.0f;
	constexpr F32 SepH = 9.0f;

	F32 totalH = Pad * 2.0f;
	for (const ContextMenuItem& it : items)
	{
		totalH += it.isSeparator ? SepH : RowH;
	}

	const Vector2 winSize = UI::WindowSize();
	const F32 mx = Math::Clamp(screenPos.x, 4.0f, Math::Max(4.0f, winSize.x - MenuW - 4.0f));
	const F32 my = Math::Clamp(screenPos.y, 4.0f, Math::Max(4.0f, winSize.y - totalH - 4.0f));

	UIRect& menuRect = Registry::GetComponent<UIRect>(contextMenuPanel.Id());
	menuRect.pos = { UIValue(mx), UIValue(my) };
	menuRect.size = { UIValue(MenuW), UIValue(totalH) };
	menuRect.zIndex = 2000;

	F32 y = Pad;
	for (U32 i = 0; i < static_cast<U32>(items.Size()); ++i)
	{
		ContextMenuItem& item = items[i];
		if (item.isSeparator)
		{
			Entity sep = UI::CreatePanel({ { Pad + 4.0f, y + 4.0f }, { MenuW - (Pad + 4.0f) * 2.0f, 1_px } }, ColBorderSubtle, contextMenuPanel);
			sep.AddComponent<UIIgnoreHitTest>();
			y += SepH;
			continue;
		}

		const Color bgCol = item.isDanger ? Color{ 0.28f, 0.16f, 0.18f, 1.0f } : ColSurfaceAlt;
		const Color txtCol = item.disabled ? ColTextMuted : (item.isDanger ? Color{ 0.98f, 0.56f, 0.56f, 1.0f } : ColTextPrimary);

		Button btn = UI::CreateButton(
			{ { Pad, y }, { MenuW - Pad * 2.0f, RowH - 2.0f } },
			"", bgCol, contextMenuPanel, !item.disabled, true
		);
		SetPanelBorder(btn.entity, 0.0f, ColBorderSubtle, 3.0f);

		const F32 shortcutW = item.shortcut.Empty() ? 0.0f : 56.0f;
		Entity lbl = UI::CreateText(
			{ { 8_px, 0_px }, { MenuW - Pad * 2.0f - 14.0f - shortcutW, RowH - 2.0f } },
			item.label, 12_px, false, true, txtCol, btn.entity
		);
		lbl.GetComponent<UIText>().verticalCenter = true;
		lbl.AddComponent<UIIgnoreHitTest>();

		if (!item.shortcut.Empty())
		{
			Entity sc = UI::CreateText(
				{ { MenuW - Pad * 2.0f - shortcutW - 6.0f, 0_px }, { shortcutW, RowH - 2.0f } },
				item.shortcut, 10_px, false, true, ColTextMuted, btn.entity
			);
			sc.GetComponent<UIText>().verticalCenter = true;
			sc.GetComponent<UIText>().alignment = TextAlignment::Right;
			sc.AddComponent<UIIgnoreHitTest>();
		}

		if (!item.disabled && item.action)
		{
			btn.interactable.onClickName = String(FORMAT, "Editor_CtxItem_", i);
			std::shared_ptr<Function<void()>> act = std::make_shared<Function<void()>>(Move(item.action));
			UI::RegisterAction(btn.interactable.onClickName, [act]() {
				CloseContextMenu();
				if (*act) { (*act)(); }
			});
		}

		y += RowH;
	}

	EditorUI::MarkNoSerialization(contextMenuPanel);
	SetEntityHidden(contextMenuPanel, false);
	UI::BringWindowToFront(contextMenuPanel.Id());
	contextMenuOpen = true;
	contextMenuOpenedThisFrame = true;
}

void Editor::CloseContextMenu()
{
	if (!contextMenuOpen) { return; }
	contextMenuOpen = false;
	contextMenuOpenedThisFrame = false;
	if (contextMenuPanel.Valid() && Registry::IsAlive(contextMenuPanel.Id()))
	{
		SetEntityHidden(contextMenuPanel, true);
		UI::DestroyChildren(contextMenuPanel);
	}
}

bool Editor::IsContextMenuOpen()
{
	return contextMenuOpen;
}

void Editor::UpdateContextMenu()
{
	if (!contextMenuOpen) { return; }
	if (contextMenuOpenedThisFrame)
	{
		contextMenuOpenedThisFrame = false;
		return;
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse) ||
		Input::OnButtonDown(ButtonCode::RightMouse) ||
		Input::OnButtonDown(ButtonCode::MiddleMouse))
	{
		if (contextMenuPanel.Valid() && Registry::IsAlive(contextMenuPanel.Id()) &&
			Registry::HasComponent<UIRect>(contextMenuPanel.Id()))
		{
			const Vector2 m = Input::MousePosition();
			const Vector2 p = UI::GetAbsoluteUIPosition(contextMenuPanel.Id());
			const Vector2 sz = Registry::GetComponent<UIRect>(contextMenuPanel.Id()).resolvedSize;
			const bool inside = (m.x >= p.x && m.x <= (p.x + sz.x) && m.y >= p.y && m.y <= (p.y + sz.y));
			if (!inside)
			{
				CloseContextMenu();
			}
		}
		else
		{
			CloseContextMenu();
		}
	}
}

void Editor::OnProjectOpened()
{
	lastExportedPackageDir.Clear();
	pendingExportDir.Clear();
	currentLevel.Clear();
	currentScenePath.Clear();
	currentSceneType = "Default";

	auto ExtractStemIfValid = [](const String& p) -> String
	{
		if (p.Empty()) { return {}; }
		U64 schemePos = p.Find("://");
		StringView rel = (schemePos != String::Npos) ? p.View().SubString(schemePos + 3) : p.View();
		String stem(Path(rel).StemView());
		return IsValidWindowsFolderName(stem) ? stem : String{};
	};

	if (std::shared_ptr<Scene> activeScene = SceneManager::GetActiveScene())
	{
		const SceneConfig& cfg = activeScene->Config();
		currentScenePath = activeScene->FilePath();
		currentSceneType = cfg.type.Empty() ? String("Default") : cfg.type;
		currentLevel = ExtractStemIfValid(cfg.tilemapPath);
		if (currentLevel.Empty()) { currentLevel = ExtractStemIfValid(cfg.entitiesPath); }
		if (currentLevel.Empty() && cfg.name != "Untitled" && IsValidWindowsFolderName(cfg.name))
		{
			currentLevel = cfg.name;
		}
		if (currentLevel.Empty()) { currentLevel = ExtractStemIfValid(activeScene->FilePath()); }
	}
	if (currentLevel.Empty() && ProjectManager::HasActiveProject())
	{
		const String& startScene = ProjectManager::Active().config.startScene;
		currentLevel = ExtractStemIfValid(startScene);
		if (!startScene.Empty())
		{
			currentScenePath = startScene.StartsWith("assets://") ? startScene : ("assets://" + startScene);
			SceneConfig cfg{};
			if (SceneManager::ReadSceneConfig(currentScenePath, cfg) && !cfg.type.Empty())
			{
				currentSceneType = cfg.type;
			}
		}
	}

	activeTilesetId = InvalidAssetId;
	visualBrushMode = VisualBrushMode::SingleTexture;
	selectedTilesetTileIndex = 0;
	selectedTerrainId = 0;
	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	activePrefabId = InvalidAssetId;
	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	isPreviewViewport = false;
	UI::SetActiveTab(viewportTabBar.root, 0, false);
	SyncViewportMode();
	SyncRightPaletteMode();
	RebuildVisualTilePalette();
	assetBrowserCurrentDir.Clear();
	assetBrowserCreatingFolder = false;
	assetBrowserDirty = true;
	ClearAssetDropTargets();
	ClearUndoHistory();
	SyncDiscordPresence();
}

void Editor::OnProjectClosed()
{
	ClearVisualTilePalette();
	assetBrowserThumbRefs.Clear();
	assetBrowserItemCards.Clear();
	assetBrowserFolderTargets.Clear();
	ClearAssetDropTargets();
	assetDragPressed = false;
	assetDragActive = false;
	SetEntityHidden(assetDragGhostPanel, true);
	assetBrowserCurrentDir.Clear();
	assetBrowserCreatingFolder = false;
	assetBrowserDirty = true;
	currentLevel.Clear();
	currentScenePath.Clear();
	currentSceneType = "Default";
	pendingPlayAction = PendingPlayAction::None;
	hasPieSnapshot = false;
	lastExportedPackageDir.Clear();
	pendingExportDir.Clear();
	activeTilesetId = InvalidAssetId;
	visualBrushMode = VisualBrushMode::SingleTexture;
	tilesetEditorDirty = false;
	importModalDirty = false;
	stagedImports.Clear();
	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	activePrefabId = InvalidAssetId;
	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	prefabEditorDirty = false;

	SetEntityHidden(loadMenuBackdrop, true);
	SetEntityHidden(saveMenuBackdrop, true);
	SetEntityHidden(projectSettingsBackdrop, true);
	SetEntityHidden(exportMenuBackdrop, true);
	SetEntityHidden(tilesetEditorBackdrop, true);
	SetEntityHidden(importMenuBackdrop, true);
	SetEntityHidden(prefabEditorBackdrop, true);
	SetEntityHidden(animatorEditorBackdrop, true);
	SetEntityHidden(postProcessBackdrop, true);
	SetEntityHidden(inputMapBackdrop, true);
	SetEntityHidden(sceneBrowserBackdrop, true);
	CloseContextMenu();
	animatorEditorDirty = false;
	postProcessModalDirty = false;
	inputMapModalDirty = false;
	sceneBrowserModalDirty = false;
	if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
	isPreviewViewport = false;
	UI::SetActiveTab(viewportTabBar.root, 0, false);
	SyncViewportMode();
	Tilemap::SetShowCollision(false);
	SetCheckboxVisual(showCollisionCheckbox, false);
	ClearUndoHistory();
	SyncDiscordPresence();
}

void Editor::RequestPaletteRefresh()
{
	paletteDirty = true;
}


void Editor::Update()
{
	UpdateResponsiveLayout();
	SyncModeVisibility();
	ProcessFileDrops();
	UpdateDropHighlight();

	if (SceneManager::CurrentState() == EngineState::ProjectHub)
	{
		if (hubListDirty) { RebuildRecentProjectsList(); }
		return;
	}

	PumpImportQueue();

	U64 currentAssetGen = AssetRegistry::Generation();
	if (currentAssetGen != lastAssetGeneration || paletteDirty)
	{
		const bool assetsChanged = (currentAssetGen != lastAssetGeneration);
		lastAssetGeneration = currentAssetGen;
		RebuildVisualTilePalette();
		if (assetsChanged)
		{
			Tilemap::MarkAllChunksDirty();
			PrefabManager::LoadAllProjectPrefabs();
			AnimationManager::LoadAllProjectControllers();
			entityPaletteDirty = true;
			assetBrowserDirty = true;
		}
	}

	if (assetBrowserDirty)
	{
		RebuildAssetBrowser();
	}

	if (tilesetEditorDirty)
	{
		BuildTilesetEditorModal();
	}

	if (importModalDirty)
	{
		BuildImportModal();
	}

	if (prefabEditorDirty)
	{
		BuildPrefabEditorModal();
	}

	if (animatorEditorDirty)
	{
		BuildAnimatorEditorModal();
	}

	if (postProcessModalDirty)
	{
		BuildPostProcessModal();
	}

	PollInputMapCapture();

	if (inputMapModalDirty)
	{
		BuildInputMapModal();
	}

	if (sceneBrowserModalDirty)
	{
		BuildSceneBrowserModal();
	}

	UpdateAnimatorPreview();

	const I32 activeRightTab = UI::GetActiveTab(rightSidebarTabBar.root);
	if (lightPaletteDirty && activeRightTab == 2)
	{
		RebuildLightPalette();
	}

	if (entityPaletteDirty && activeRightTab == 1)
	{
		RebuildEntityPalette();
	}

	const bool hierarchyTabActive = (UI::GetActiveTab(leftSidebarTabBar.root) == 1);
	if (hierarchyWindowDirty && hierarchyTabActive)
	{
		RebuildHierarchyWindow();
	}

	if (SceneManager::CurrentState() == EngineState::Editor)
	{
		UpdateContextMenu();
		UpdateAssetBrowserDragDrop();
		if (hierarchyTabActive)
		{
			UpdateHierarchyDragDrop();
		}
		HandlePanelContextMenus();
		HandleAssetBrowserContextMenu();
		HandleShortcuts();
		if (isPreviewViewport)
		{
			SyncPreviewCamera();
			draggingLight = false;
			draggingEntity = false;
			hasHoveredTile = false;
		}
		else if (!IsAssetDragActive() && !contextMenuOpen)
		{
			HandleViewportInput();
			SubmitEditorLightGizmos();
			SubmitEditorEntityGizmos();
			SubmitEditorTileToolPreview();
		}
		else
		{
			SubmitEditorLightGizmos();
			SubmitEditorEntityGizmos();
		}
	}
	else
	{
		if (!UI::HasTextFocus() && Input::OnButtonDown(ButtonCode::F10))
		{
			RequestStep();
		}
		EndTileTransaction();
		EndEntityTransaction();
		draggingLight = false;
		draggingEntity = false;
		hierarchyDragEntity = U32_MAX;
		hierarchyDraggingActive = false;
		hasHoveredTile = false;
	}
	UpdateStatusText();
}

void Editor::HandleShortcuts()
{
	if (UI::HasTextFocus())
	{
		if (Input::OnButtonDown(ButtonCode::Escape))
		{
			UI::ClearFocus();
		}
		return;
	}

	bool modalOpen = !Registry::HasComponent<UIHidden>(saveMenuBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(loadMenuBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(projectSettingsBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(exportMenuBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(tilesetEditorBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(importMenuBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(prefabEditorBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(animatorEditorBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(postProcessBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(inputMapBackdrop.Id()) ||
		!Registry::HasComponent<UIHidden>(sceneBrowserBackdrop.Id());

	if (Input::OnButtonDown(ButtonCode::Escape))
	{
		if (Input::IsRebindCaptureActive())
		{
			Input::CancelRebindCapture();
			return;
		}
		if (contextMenuOpen)
		{
			CloseContextMenu();
			return;
		}
		if (modalOpen)
		{
			SetEntityHidden(saveMenuBackdrop, true);
			SetEntityHidden(loadMenuBackdrop, true);
			SetEntityHidden(projectSettingsBackdrop, true);
			SetEntityHidden(exportMenuBackdrop, true);
			SetEntityHidden(tilesetEditorBackdrop, true);
			SetEntityHidden(importMenuBackdrop, true);
			SetEntityHidden(prefabEditorBackdrop, true);
			SetEntityHidden(animatorEditorBackdrop, true);
			SetEntityHidden(postProcessBackdrop, true);
			SetEntityHidden(inputMapBackdrop, true);
			SetEntityHidden(sceneBrowserBackdrop, true);
			return;
		}
		if (SceneManager::CurrentState() != EngineState::Editor)
		{
			return;
		}
		if (selectedEntityId != U32_MAX || !selectedEntityIds.Empty() || selectedLightEntity != U32_MAX)
		{
			ClearEntitySelection();
			selectedLightEntity = U32_MAX;
			showAddComponentMenu = false;
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			lightPaletteDirty = true;
			return;
		}
		return;
	}

	if (modalOpen) { return; }

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::O))
	{
		OpenSceneBrowserModal();
		return;
	}

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::Z))
	{
		if (IsShiftDown()) { Redo(); }
		else { Undo(); }
		return;
	}

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::Y))
	{
		Redo();
		return;
	}

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::A) && activeTool == EditorTool::Entity)
	{
		Vector<U32> allEnts = GetWorldSceneEntities();
		selectedEntityIds.Clear();
		for (U32 id : allEnts)
		{
			selectedEntityIds.Push(id);
		}
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
		showAddComponentMenu = false;
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
		return;
	}

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::D) && activeTool == EditorTool::Entity &&
		(selectedEntityId != U32_MAX || !selectedEntityIds.Empty()))
	{
		DuplicateSelectedEntity();
		return;
	}

	if (IsCtrlDown() && Input::OnButtonDown(ButtonCode::S))
	{
		if (IsShiftDown() || currentLevel.Empty())
		{
			BuildSaveMenu();
			SetEntityHidden(saveMenuBackdrop, false);
			UI::BringWindowToFront(saveMenuBackdrop.Id());
		}
		else
		{
			SaveLevel(currentLevel);
			SetStatusToast("Saved level '" + currentLevel + "'.");
			UpdateStatusText();
		}
		return;
	}

	if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::W)) { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; }
	else if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::E)) { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; }
	else if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::R)) { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; }
	else if (Input::OnButtonDown(ButtonCode::B)) { activeTool = EditorTool::Brush; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::E)) { activeTool = EditorTool::Eraser; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::G)) { activeTool = EditorTool::Fill; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::U)) { activeTool = EditorTool::Rect; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::K)) { activeTool = EditorTool::Line; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::O)) { activeTool = EditorTool::Ellipse; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::M)) { activeTool = EditorTool::Stamp; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::I)) { activeTool = EditorTool::Select; lastTileTool = activeTool; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::OemOBracket))
	{
		tileBrushSize = Math::Clamp(tileBrushSize - 1, 1, 7);
		if (brushSizeLabel.Valid() && Registry::IsAlive(brushSizeLabel.Id()))
		{
			Registry::GetComponent<UIText>(brushSizeLabel.Id()).text = String(FORMAT, "Size: ", tileBrushSize, "x", tileBrushSize);
		}
	}
	else if (Input::OnButtonDown(ButtonCode::OemCBracket))
	{
		tileBrushSize = Math::Clamp(tileBrushSize + 1, 1, 7);
		if (brushSizeLabel.Valid() && Registry::IsAlive(brushSizeLabel.Id()))
		{
			Registry::GetComponent<UIText>(brushSizeLabel.Id()).text = String(FORMAT, "Size: ", tileBrushSize, "x", tileBrushSize);
		}
	}
	else if (Input::OnButtonDown(ButtonCode::L)) { activeTool = EditorTool::Light; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (Input::OnButtonDown(ButtonCode::P)) { activeTool = EditorTool::Entity; SyncRightPaletteMode(); RefreshButtonHighlights(); }
	else if (activeTool == EditorTool::Light && selectedLightEntity != U32_MAX &&
		(Input::OnButtonDown(ButtonCode::Delete) || Input::OnButtonDown(ButtonCode::Back)))
	{
		BeginEntityTransaction("Delete Light");
		DeletePointLight(selectedLightEntity);
		EndEntityTransaction();
	}
	else if (activeTool == EditorTool::Entity && (selectedEntityId != U32_MAX || !selectedEntityIds.Empty()) &&
		(Input::OnButtonDown(ButtonCode::Delete) || Input::OnButtonDown(ButtonCode::Back)))
	{
		DeleteSelectedEntity();
	}
}

void Editor::HandleViewportInput()
{
	hasHoveredTile = false;

	if (!Input::ButtonDown(ButtonCode::LeftMouse) && !Input::ButtonDown(ButtonCode::RightMouse))
	{
		EndTileTransaction();
	}

	if (draggingLight && !Input::ButtonDown(ButtonCode::LeftMouse))
	{
		draggingLight = false;
		EndEntityTransaction();
		lightPaletteDirty = true;
	}

	if (draggingEntity && !Input::ButtonDown(ButtonCode::LeftMouse))
	{
		draggingEntity = false;
		activeGizmoAxis = GizmoAxis::None;
		gizmoInitialTransforms.Clear();
		EndEntityTransaction();
		entityPaletteDirty = true;
	}

	if (marqueeSelecting && !Input::ButtonDown(ButtonCode::LeftMouse))
	{
		FinalizeMarqueeSelection();
	}

	if (!cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
	Transform2D& camTrans = Registry::GetTransform(cameraEntity.Id());
	F32 camZoom = Math::Max(0.1f, camTrans.scale.x);

	if (UI::HoveredEntity() != viewportPanel.Id() || (UI::ActiveEntity() != U32_MAX && UI::ActiveEntity() != viewportPanel.Id()))
	{
		return;
	}

	Vector2 uiMouse = Input::MousePosition();
	Vector2 vpPos = UI::GetAbsoluteUIPosition(viewportPanel.Id());
	Vector4 area = Renderer::RenderArea();

	F32 wheel = (F32)Input::MouseWheelDelta();
	if (wheel != 0.0f)
	{
		static constexpr F32 kZoomLevels[] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f };
		constexpr I32 kZoomCount = (I32)CountOf32(kZoomLevels);
		I32 bestIdx = 0;
		F32 bestDiff = 1e9f;
		for (I32 i = 0; i < kZoomCount; ++i)
		{
			F32 d = Math::Abs(kZoomLevels[i] - camZoom);
			if (d < bestDiff) { bestDiff = d; bestIdx = i; }
		}
		I32 nextIdx = Math::Clamp(bestIdx + ((wheel > 0.0f) ? 1 : -1), 0, kZoomCount - 1);
		F32 newZoom = kZoomLevels[nextIdx];
		if (newZoom != camZoom && area.z > 0.0f && area.w > 0.0f)
		{
			Vector2 logicalMouse = ((uiMouse - vpPos - Vector2{ area.x, area.y }) / Vector2{ area.z, area.w }) * Vector2{ 1920.0f, 1080.0f };
			Vector2 worldBefore = (logicalMouse / camZoom) + camTrans.position;
			camTrans.position = worldBefore - (logicalMouse / newZoom);
		}
		camTrans.scale = { newZoom, newZoom };
		camZoom = newZoom;
	}

	if (Input::ButtonDragging(ButtonCode::MiddleMouse))
	{
		if (area.z > 0.0f && area.w > 0.0f)
		{
			Vector2 delta = Input::MouseDelta();
			camTrans.position -= (delta / Vector2{ area.z, area.w } * Vector2{ 1920.0f, 1080.0f }) / camZoom;
		}
	}

	if (area.z <= 0.0f || area.w <= 0.0f) { return; }

	bool insideRenderArea = uiMouse.x >= vpPos.x + area.x && uiMouse.x <= vpPos.x + area.x + area.z &&
		uiMouse.y >= vpPos.y + area.y && uiMouse.y <= vpPos.y + area.y + area.w;

	if (!insideRenderArea) { return; }

	Vector2 logicalPos = ((uiMouse - vpPos - Vector2{ area.x, area.y }) / Vector2{ area.z, area.w }) * Vector2{ 1920.0f, 1080.0f };
	Vector2 snappedCamPos = Renderer::GetSnappedCameraPosition(camTrans.position, camZoom);
	Vector2 worldMouse = (logicalPos / camZoom) + snappedCamPos;

	const F32 unitPx = Tilemap::UnitSize();
	I32 gridX = (I32)Math::FloorF(worldMouse.x / unitPx);
	I32 gridY = (I32)Math::FloorF(worldMouse.y / unitPx);
	hoveredTileCoord = { gridX, gridY };
	hasHoveredTile = true;

	if (activeTool == EditorTool::Entity)
	{
		HandleEntityViewportInput(worldMouse, camZoom);
		return;
	}

	if (activeTool == EditorTool::Light)
	{
		auto FindNearestLight = [&](F32 maxDistWorld) -> U32
		{
			ComponentView<PointLight> view = Registry::View<PointLight>();
			U32 bestId = U32_MAX;
			F32 bestDistSq = maxDistWorld * maxDistWorld;
			for (U32 i = 0; i < view.Size(); ++i)
			{
				U32 id = view.GetEntity(i);
				Vector2 d = Registry::GetTransform(id).position - worldMouse;
				F32 distSq = Math::Dot(d, d);
				if (distSq <= bestDistSq)
				{
					bestDistSq = distSq;
					bestId = id;
				}
			}
			return bestId;
		};

		const F32 pickRadius = 22.0f / camZoom;

		if (Input::OnButtonDown(ButtonCode::RightMouse))
		{
			U32 hitId = FindNearestLight(pickRadius);
			if (hitId != U32_MAX)
			{
				BeginEntityTransaction("Delete Light");
				DeletePointLight(hitId);
				EndEntityTransaction();
			}
			return;
		}

		if (Input::OnButtonDown(ButtonCode::LeftMouse))
		{
			UI::ClearFocus();
			U32 hitId = FindNearestLight(pickRadius);
			if (hitId != U32_MAX)
			{
				selectedLightEntity = hitId;
				lightDragOffset = Registry::GetTransform(hitId).position - worldMouse;
				BeginEntityTransaction("Move Light");
				draggingLight = true;
				lightPaletteDirty = true;
			}
			else
			{
				Vector2 spawnPos = worldMouse;
				if (IsShiftDown())
				{
					spawnPos = (Math::FloorF(spawnPos / unitPx) + Vector2(0.5f)) * unitPx;
				}
				BeginEntityTransaction("Place Light");
				SpawnPointLightAt(spawnPos);
				lightDragOffset = { 0.0f, 0.0f };
				draggingLight = true;
			}
		}

		if (draggingLight && Input::ButtonDown(ButtonCode::LeftMouse) &&
			selectedLightEntity != U32_MAX && Registry::IsAlive(selectedLightEntity))
		{
			Vector2 newPos = worldMouse + lightDragOffset;
			if (IsShiftDown())
			{
				newPos = (Math::FloorF(newPos / unitPx) + Vector2(0.5f)) * unitPx;
			}
			Registry::GetTransform(selectedLightEntity).position = newPos;

			if (!UI::HasTextFocus())
			{
				if (lightPosXInput.Valid() && Registry::IsAlive(lightPosXInput.Id()))
				{
					UI::SetTextInputText(lightPosXInput, FormatFloat(newPos.x, 1));
				}
				if (lightPosYInput.Valid() && Registry::IsAlive(lightPosYInput.Id()))
				{
					UI::SetTextInputText(lightPosYInput, FormatFloat(newPos.y, 1));
				}
			}
		}
		return;
	}

	const bool isCollisionLayer = (activeLayer == TileLayer::Collision);

	auto HasValidVisualBrush = [&]() -> bool
	{
		if (isCollisionLayer) { return activeCollisionType != CollisionType::None; }
		switch (visualBrushMode)
		{
		case VisualBrushMode::SingleTexture:  return selectedTextureId != U32_MAX;
		case VisualBrushMode::TilesetTile:    return activeTilesetId != InvalidAssetId;
		case VisualBrushMode::TilesetTerrain: return activeTilesetId != InvalidAssetId;
		default: return false;
		}
	};

	auto PaintAt = [&](I32 gx, I32 gy)
	{
		if (isCollisionLayer)
		{
			Tile colTile{ (U32)activeCollisionType, LegacySingleTextureTile, InvalidTerrainId };
			if (Tilemap::GetTileAtGlobal(gx, gy, (U32)TileLayer::Collision, false) != colTile)
			{
				RecordTileCellBefore(gx, gy, (U32)TileLayer::Collision, false);
				Tilemap::SetTile(gx, gy, (U32)TileLayer::Collision, colTile);
			}
			return;
		}

		if (visualBrushMode == VisualBrushMode::TilesetTerrain)
		{
			const Tile& existing = Tilemap::GetTileAtGlobal(gx, gy, (U32)activeLayer, false);
			if (existing.data != activeTilesetId || existing.terrainId != selectedTerrainId)
			{
				RecordTileCellBefore(gx, gy, (U32)activeLayer, true);
				Tilemap::PaintTerrain(gx, gy, (U32)activeLayer, activeTilesetId, selectedTerrainId);
			}
		}
		else if (visualBrushMode == VisualBrushMode::TilesetTile)
		{
			Tile t{ activeTilesetId, selectedTilesetTileIndex, InvalidTerrainId };
			if (Tilemap::GetTileAtGlobal(gx, gy, (U32)activeLayer, false) != t)
			{
				RecordTileCellBefore(gx, gy, (U32)activeLayer, true);
				Tilemap::SetTile(gx, gy, (U32)activeLayer, t);
			}
		}
		else if (selectedTextureId != U32_MAX)
		{
			Tile t{ selectedTextureId, LegacySingleTextureTile, InvalidTerrainId };
			if (Tilemap::GetTileAtGlobal(gx, gy, (U32)activeLayer, false) != t)
			{
				RecordTileCellBefore(gx, gy, (U32)activeLayer, true);
				Tilemap::SetTile(gx, gy, (U32)activeLayer, t);
			}
		}
	};

	auto EraseAt = [&](I32 gx, I32 gy)
	{
		if (!Tilemap::GetTileAtGlobal(gx, gy, (U32)activeLayer, false).IsEmpty())
		{
			RecordTileCellBefore(gx, gy, (U32)activeLayer, !isCollisionLayer);
			Tilemap::EraseTile(gx, gy, (U32)activeLayer);
		}
	};

	// ---- Shape Tools: Rect, Line, Ellipse ----
	if (activeTool == EditorTool::Rect || activeTool == EditorTool::Line || activeTool == EditorTool::Ellipse)
	{
		const bool leftDown = Input::ButtonDown(ButtonCode::LeftMouse);
		const bool rightDown = Input::ButtonDown(ButtonCode::RightMouse);

		if (Input::OnButtonDown(ButtonCode::LeftMouse))
		{
			tileShapeDragging = true;
			tileShapeEraseMode = false;
			tileShapeStart = { gridX, gridY };
			tileShapeEnd = { gridX, gridY };
		}
		else if (Input::OnButtonDown(ButtonCode::RightMouse))
		{
			tileShapeDragging = true;
			tileShapeEraseMode = true;
			tileShapeStart = { gridX, gridY };
			tileShapeEnd = { gridX, gridY };
		}

		if (tileShapeDragging)
		{
			tileShapeEnd = { gridX, gridY };
			const bool stillHeld = tileShapeEraseMode ? rightDown : leftDown;
			if (!stillHeld)
			{
				tileShapeDragging = false;
				if (tileShapeEraseMode || HasValidVisualBrush())
				{
					Vector<Vector2Int> cells;
					const bool hollow = tileShapeHollow || IsShiftDown();
					if (activeTool == EditorTool::Rect)
					{
						CollectRectCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells);
					}
					else if (activeTool == EditorTool::Line)
					{
						CollectLineCells(tileShapeStart, tileShapeEnd, tileBrushSize, IsShiftDown(), cells);
					}
					else
					{
						CollectEllipseCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells);
					}

					const char* txLabel = tileShapeEraseMode
						? ((activeTool == EditorTool::Rect) ? "Erase Rect" : ((activeTool == EditorTool::Line) ? "Erase Line" : "Carve Ellipse"))
						: ((activeTool == EditorTool::Rect) ? "Paint Rect" : ((activeTool == EditorTool::Line) ? "Paint Line" : "Paint Ellipse"));

					BeginTileTransaction(txLabel);
					for (const Vector2Int& c : cells)
					{
						if (tileShapeEraseMode) { EraseAt(c.x, c.y); }
						else { PaintAt(c.x, c.y); }
					}
					if (!isCollisionLayer)
					{
						for (const Vector2Int& c : cells)
						{
							Tilemap::RefreshAutotileRegion(c.x, c.y, (U32)activeLayer, 1);
						}
					}
					EndTileTransaction();
				}
			}
		}
		return;
	}

	// ---- Stamp Tool: Right-Drag (or Shift+Left-Drag) to Copy, Left-Click to Paste ----
	if (activeTool == EditorTool::Stamp)
	{
		if (Input::OnButtonDown(ButtonCode::RightMouse) || (Input::OnButtonDown(ButtonCode::LeftMouse) && IsShiftDown()))
		{
			stampCapturing = true;
			stampCaptureStart = { gridX, gridY };
			stampCaptureEnd = { gridX, gridY };
		}

		if (stampCapturing)
		{
			stampCaptureEnd = { gridX, gridY };
			if (!Input::ButtonDown(ButtonCode::RightMouse) && !Input::ButtonDown(ButtonCode::LeftMouse))
			{
				stampCapturing = false;
				const I32 minX = Math::Min(stampCaptureStart.x, stampCaptureEnd.x);
				const I32 maxX = Math::Max(stampCaptureStart.x, stampCaptureEnd.x);
				const I32 minY = Math::Min(stampCaptureStart.y, stampCaptureEnd.y);
				const I32 maxY = Math::Max(stampCaptureStart.y, stampCaptureEnd.y);
				stampWidth = Math::Clamp(maxX - minX + 1, 1, 64);
				stampHeight = Math::Clamp(maxY - minY + 1, 1, 64);
				stampTiles.Clear();
				stampTiles.Reserve(static_cast<U64>(stampWidth) * static_cast<U64>(stampHeight));
				for (I32 dy = 0; dy < stampHeight; ++dy)
				{
					for (I32 dx = 0; dx < stampWidth; ++dx)
					{
						stampTiles.Push(Tilemap::GetTileAtGlobal(minX + dx, minY + dy, (U32)activeLayer, false));
					}
				}
				SetStatusToast(String(FORMAT, "Copied ", stampWidth, "x", stampHeight, " tile stamp (Left-Click to place)."), false, 3.5);
			}
			return;
		}

		if (Input::OnButtonDown(ButtonCode::LeftMouse) && stampWidth > 0 && stampHeight > 0 && !stampTiles.Empty())
		{
			const bool overwriteEmpty = IsCtrlDown();
			const I32 baseX = gridX - stampWidth / 2;
			const I32 baseY = gridY - stampHeight / 2;

			BeginTileTransaction("Place Tile Stamp");
			for (I32 dy = 0; dy < stampHeight; ++dy)
			{
				for (I32 dx = 0; dx < stampWidth; ++dx)
				{
					const Tile& src = stampTiles[static_cast<U64>(dy * stampWidth + dx)];
					if (src.IsEmpty() && !overwriteEmpty) { continue; }
					const I32 tx = baseX + dx;
					const I32 ty = baseY + dy;
					RecordTileCellBefore(tx, ty, (U32)activeLayer, !isCollisionLayer);
					if (src.IsEmpty())
					{
						Tilemap::EraseTile(tx, ty, (U32)activeLayer);
					}
					else if (!isCollisionLayer && src.HasTerrain())
					{
						Tilemap::PaintTerrain(tx, ty, (U32)activeLayer, src.data, src.terrainId);
					}
					else
					{
						Tilemap::SetTile(tx, ty, (U32)activeLayer, src);
					}
				}
			}
			if (!isCollisionLayer)
			{
				for (I32 dy = 0; dy < stampHeight; ++dy)
				{
					for (I32 dx = 0; dx < stampWidth; ++dx)
					{
						Tilemap::RefreshAutotileRegion(baseX + dx, baseY + dy, (U32)activeLayer, 1);
					}
				}
			}
			EndTileTransaction();
		}
		return;
	}

	// ---- Right-Click Erasing for Fill, Brush, Eraser, and Picker ----
	if (Input::ButtonDown(ButtonCode::RightMouse))
	{
		if (activeTool == EditorTool::Fill)
		{
			if (Input::OnButtonDown(ButtonCode::RightMouse))
			{
				const Tile targetTile = Tilemap::GetTileAtGlobal(gridX, gridY, (U32)activeLayer, false);
				if (targetTile.IsEmpty()) { return; }

				auto MatchesTarget = [&](const Tile& t) -> bool
				{
					if (targetTile.HasTerrain())
					{
						return t.data == targetTile.data && t.terrainId == targetTile.terrainId;
					}
					return t == targetTile;
				};

				BeginTileTransaction("Flood Erase");

				Vector<Vector2Int> queue;
				Vector<Vector2Int> erased;
				queue.Push({ gridX, gridY });

				U32 iterations = 0;
				constexpr U32 MaxFillLimit = 4096;

				while (!queue.Empty() && iterations < MaxFillLimit)
				{
					Vector2Int curr = queue.Back();
					queue.Pop();

					const Tile& currentTile = Tilemap::GetTileAtGlobal(curr.x, curr.y, (U32)activeLayer, false);
					if (!currentTile.IsEmpty() && MatchesTarget(currentTile))
					{
						EraseAt(curr.x, curr.y);
						erased.Push(curr);

						queue.Push({ curr.x + 1, curr.y });
						queue.Push({ curr.x - 1, curr.y });
						queue.Push({ curr.x, curr.y + 1 });
						queue.Push({ curr.x, curr.y - 1 });
						++iterations;
					}
				}

				if (!isCollisionLayer)
				{
					for (const Vector2Int& cell : erased)
					{
						Tilemap::RefreshAutotileRegion(cell.x, cell.y, (U32)activeLayer, 1);
					}
				}
				EndTileTransaction();
			}
			return;
		}

		if (Input::OnButtonDown(ButtonCode::RightMouse))
		{
			BeginTileTransaction("Erase Tiles");
		}
		Vector<Vector2Int> cells;
		CollectBrushCells({ gridX, gridY }, tileBrushSize, cells);
		for (const Vector2Int& c : cells)
		{
			EraseAt(c.x, c.y);
		}
		return;
	}

	if (!Input::ButtonDown(ButtonCode::LeftMouse)) { return; }

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		if (activeTool == EditorTool::Select)
		{
			const Tile& tile = Tilemap::GetTileAtGlobal(gridX, gridY, (U32)activeLayer, false);
			if (!tile.IsEmpty())
			{
				if (isCollisionLayer)
				{
					activeCollisionType = (CollisionType)tile.data;
				}
				else if (tile.HasTerrain())
				{
					activeTilesetId = tile.data;
					visualBrushMode = VisualBrushMode::TilesetTerrain;
					selectedTerrainId = tile.terrainId;
					paletteDirty = true;
				}
				else if (tile.IsTilesetTile())
				{
					activeTilesetId = tile.data;
					visualBrushMode = VisualBrushMode::TilesetTile;
					selectedTilesetTileIndex = tile.tileIndex;
					paletteDirty = true;
				}
				else
				{
					activeTilesetId = InvalidAssetId;
					visualBrushMode = VisualBrushMode::SingleTexture;
					selectedTextureId = tile.data;
					paletteDirty = true;
				}

				activeTool = EditorTool::Brush;
				UpdatePaletteSelectionVisuals();
				RefreshButtonHighlights();
			}
			return;
		}

		if (activeTool == EditorTool::Fill && HasValidVisualBrush())
		{
			const Tile targetTile = Tilemap::GetTileAtGlobal(gridX, gridY, (U32)activeLayer, false);

			auto MatchesTarget = [&](const Tile& t) -> bool
			{
				if (targetTile.HasTerrain())
				{
					return t.data == targetTile.data && t.terrainId == targetTile.terrainId;
				}
				return t == targetTile;
			};

			if (isCollisionLayer && targetTile.data == (U32)activeCollisionType) { return; }
			if (!isCollisionLayer)
			{
				if (visualBrushMode == VisualBrushMode::SingleTexture && !targetTile.IsTilesetTile() && targetTile.data == selectedTextureId) { return; }
				if (visualBrushMode == VisualBrushMode::TilesetTile && targetTile.data == activeTilesetId && targetTile.tileIndex == selectedTilesetTileIndex && !targetTile.HasTerrain()) { return; }
				if (visualBrushMode == VisualBrushMode::TilesetTerrain && targetTile.data == activeTilesetId && targetTile.terrainId == selectedTerrainId) { return; }
			}

			BeginTileTransaction("Flood Fill");

			Vector<Vector2Int> queue;
			Vector<Vector2Int> filled;
			queue.Push({ gridX, gridY });

			U32 iterations = 0;
			constexpr U32 MaxFillLimit = 4096;

			while (!queue.Empty() && iterations < MaxFillLimit)
			{
				Vector2Int curr = queue.Back();
				queue.Pop();

				const Tile& currentTile = Tilemap::GetTileAtGlobal(curr.x, curr.y, (U32)activeLayer, false);
				if (MatchesTarget(currentTile))
				{
					PaintAt(curr.x, curr.y);
					filled.Push(curr);

					queue.Push({ curr.x + 1, curr.y });
					queue.Push({ curr.x - 1, curr.y });
					queue.Push({ curr.x, curr.y + 1 });
					queue.Push({ curr.x, curr.y - 1 });
					++iterations;
				}
			}

			if (!isCollisionLayer)
			{
				for (const Vector2Int& cell : filled)
				{
					Tilemap::RefreshAutotileRegion(cell.x, cell.y, (U32)activeLayer, 1);
				}
			}
			EndTileTransaction();
			return;
		}

		if (activeTool == EditorTool::Brush && HasValidVisualBrush())
		{
			BeginTileTransaction("Paint Tiles");
		}
		else if (activeTool == EditorTool::Eraser)
		{
			BeginTileTransaction("Erase Tiles");
		}
	}

	if (activeTool == EditorTool::Brush && HasValidVisualBrush())
	{
		Vector<Vector2Int> cells;
		CollectBrushCells({ gridX, gridY }, tileBrushSize, cells);
		for (const Vector2Int& c : cells)
		{
			PaintAt(c.x, c.y);
		}
	}
	else if (activeTool == EditorTool::Eraser)
	{
		Vector<Vector2Int> cells;
		CollectBrushCells({ gridX, gridY }, tileBrushSize, cells);
		for (const Vector2Int& c : cells)
		{
			EraseAt(c.x, c.y);
		}
	}
}

void Editor::SubmitEditorTileToolPreview()
{
	if (SceneManager::CurrentState() != EngineState::Editor || isPreviewViewport) { return; }
	if (activeTool == EditorTool::Entity || activeTool == EditorTool::Light) { return; }
	if (!hasHoveredTile && !tileShapeDragging && !stampCapturing) { return; }

	const F32 unitPx = Tilemap::UnitSize();
	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();

	auto DrawCell = [&](I32 gx, I32 gy, const Vector4& color, U32 zIndex)
	{
		const Vector2 center{ (static_cast<F32>(gx) + 0.5f) * unitPx, (static_cast<F32>(gy) + 0.5f) * unitPx };
		Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(center, 0.0f));
		model = Matrix4::Scale(model, Vector3(unitPx, unitPx, 1.0f));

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

	if (activeTool == EditorTool::Stamp)
	{
		if (stampCapturing)
		{
			Vector<Vector2Int> cells;
			CollectRectCells(stampCaptureStart, stampCaptureEnd, false, 1, cells);
			for (const Vector2Int& c : cells)
			{
				DrawCell(c.x, c.y, { 0.98f, 0.80f, 0.24f, 0.28f }, 9090);
			}
			return;
		}
		if (hasHoveredTile && stampWidth > 0 && stampHeight > 0 && !stampTiles.Empty())
		{
			const I32 baseX = hoveredTileCoord.x - stampWidth / 2;
			const I32 baseY = hoveredTileCoord.y - stampHeight / 2;
			for (I32 dy = 0; dy < stampHeight; ++dy)
			{
				for (I32 dx = 0; dx < stampWidth; ++dx)
				{
					const bool nonEmpty = !stampTiles[static_cast<U64>(dy * stampWidth + dx)].IsEmpty();
					DrawCell(baseX + dx, baseY + dy, nonEmpty ? Vector4(0.24f, 0.86f, 0.96f, 0.36f) : Vector4(0.24f, 0.86f, 0.96f, 0.10f), 9090);
				}
			}
			return;
		}
	}

	if (tileShapeDragging && (activeTool == EditorTool::Rect || activeTool == EditorTool::Line || activeTool == EditorTool::Ellipse))
	{
		Vector<Vector2Int> cells;
		const bool hollow = tileShapeHollow || IsShiftDown();
		if (activeTool == EditorTool::Rect)         { CollectRectCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells); }
		else if (activeTool == EditorTool::Line)    { CollectLineCells(tileShapeStart, tileShapeEnd, tileBrushSize, IsShiftDown(), cells); }
		else                                        { CollectEllipseCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells); }

		const Vector4 previewCol = tileShapeEraseMode
			? Vector4(0.95f, 0.30f, 0.30f, 0.34f)
			: Vector4(0.26f, 0.78f, 0.98f, 0.34f);
		for (const Vector2Int& c : cells)
		{
			DrawCell(c.x, c.y, previewCol, 9090);
		}
		return;
	}

	if (hasHoveredTile)
	{
		const bool rightErase = Input::ButtonDown(ButtonCode::RightMouse);
		if (activeTool == EditorTool::Brush || activeTool == EditorTool::Eraser || activeTool == EditorTool::Line || (rightErase && activeTool == EditorTool::Select))
		{
			Vector<Vector2Int> cells;
			CollectBrushCells(hoveredTileCoord, tileBrushSize, cells);
			const Vector4 col = (activeTool == EditorTool::Eraser || rightErase)
				? Vector4(0.95f, 0.30f, 0.30f, 0.28f)
				: Vector4(0.32f, 0.82f, 1.0f, 0.26f);
			for (const Vector2Int& c : cells)
			{
				DrawCell(c.x, c.y, col, 9090);
			}
		}
		else
		{
			const Vector4 col = rightErase ? Vector4(0.95f, 0.30f, 0.30f, 0.28f) : Vector4(0.32f, 0.82f, 1.0f, 0.24f);
			DrawCell(hoveredTileCoord.x, hoveredTileCoord.y, col, 9090);
		}
	}
}

void Editor::SyncModeVisibility()
{
	EngineState current = SceneManager::CurrentState();
	if (current == lastUiState) { return; }

	lastUiState = current;

	const bool inHub = (current == EngineState::ProjectHub);
	SetEntityHidden(projectHubRoot, !inHub);
	SetEntityHidden(newProjectModalRoot, true);
	SetEntityHidden(editorRoot, inHub);
	if (!inHub)
	{
		hierarchyWindowDirty = true;
	}

	if (inHub)
	{
		RecentProjects::RefreshExistence();
		hubListDirty = true;
	}

	RefreshButtonHighlights();
	SyncDiscordPresence();
}

void Editor::RequestPlay() { pendingPlayAction = PendingPlayAction::Play; }
void Editor::RequestPause() { pendingPlayAction = PendingPlayAction::Pause; }
void Editor::RequestStep() { pendingPlayAction = PendingPlayAction::Step; }
void Editor::RequestStop() { pendingPlayAction = PendingPlayAction::Stop; }

void Editor::ProcessPendingTransition()
{
	if (pendingPlayAction == PendingPlayAction::None) { return; }

	const PendingPlayAction action = pendingPlayAction;
	pendingPlayAction = PendingPlayAction::None;

	switch (action)
	{
	case PendingPlayAction::Play:          { Play(); } break;
	case PendingPlayAction::Pause:         { Pause(); } break;
	case PendingPlayAction::Step:          { StepFrame(); } break;
	case PendingPlayAction::Stop:          { Stop(); } break;
	case PendingPlayAction::LaunchRuntime: { LaunchRuntime(); } break;
	case PendingPlayAction::ReloadModule:  { ReloadGameModule(); } break;
	case PendingPlayAction::ExportGame:    { ExecuteExportGame(); } break;
	default: break;
	}
}

void Editor::LaunchRuntime()
{
	if (!ProjectManager::HasActiveProject()) { return; }

	if (!currentLevel.Empty())
	{
		SaveLevel(currentLevel);
	}

	String err;
	if (ProjectBuilder::LaunchRuntime(ProjectManager::Active(), err))
	{
		SetStatusToast("Launched standalone Runtime.");
	}
	else
	{
		SetStatusToast(err.Empty() ? "Failed to launch Runtime." : err, true, 8.0);
	}
}

void Editor::ReloadGameModule()
{
	if (!ProjectManager::HasActiveProject()) { return; }

	if (SceneManager::CurrentState() == EngineState::Playing || SceneManager::CurrentState() == EngineState::Paused)
	{
		Stop();
	}

	if (ProjectManager::EnsureGameModuleUpToDate(true))
	{
		SetStatusToast("Rebuilt and reloaded C++ game module.");
	}
	else
	{
		SetStatusToast("C++ build/reload failed. Check console log.", true, 8.0);
	}
}

void Editor::ExecuteExportGame()
{
	if (!ProjectManager::HasActiveProject()) { return; }

	if (SceneManager::CurrentState() == EngineState::Playing || SceneManager::CurrentState() == EngineState::Paused)
	{
		Stop();
	}

	if (!currentLevel.Empty())
	{
		SaveLevel(currentLevel);
	}

	Path pkgDir;
	String log;
	bool ok = ProjectBuilder::PackageGame(ProjectManager::Active(), pendingExportDir, pkgDir, log);

	if (ok)
	{
		lastExportedPackageDir = pkgDir;
		SetStatusToast(String(FORMAT, "Export complete: ", pkgDir), false, 8.0);
	}
	else
	{
		SetStatusToast("Export failed. See modal/console.", true, 8.0);
	}

	if (exportStatusText.Valid() && Registry::IsAlive(exportStatusText.Id()))
	{
		UIText& t = Registry::GetComponent<UIText>(exportStatusText.Id());
		t.color = ok ? Color{ 0.45f, 0.88f, 0.58f, 1.0f } : Color{ 0.96f, 0.42f, 0.42f, 1.0f };

		String displayMsg = log;
		if (!ok && log.Size() > 160)
		{
			// Extract the first compiler/linker error line if present
			StringView sv = log.View();
			String errorLine;
			U64 pos = 0;
			while (pos < sv.Size())
			{
				U64 nl = sv.Find('\n', pos);
				if (nl == StringView::Npos) { nl = sv.Size(); }
				StringView line(sv.Data() + pos, nl - pos);
				if (line.Find("error ") != StringView::Npos || line.Find("fatal error") != StringView::Npos)
				{
					errorLine = String(line);
					break;
				}
				pos = nl + 1;
			}
			if (!errorLine.Empty())
			{
				displayMsg = "Export failed: " + errorLine + " (see Dev Console ` for full log)";
			}
			else
			{
				displayMsg = String(sv.Data(), 140) + "... (see Dev Console ` for full log)";
			}
		}
		t.text = Move(displayMsg);
		t.cachedLayoutWidth = -1.0f;
	}
}

void Editor::UpdateStartSceneFromLevel(const String& levelName)
{
	if (!ProjectManager::HasActiveProject() || levelName.Empty()) { return; }

	Project& proj = ProjectManager::ActiveMutable();
	if (proj.config.startScene.Empty())
	{
		proj.config.startScene = "scenes/main.scene";
	}

	String tilemapPath, entitiesPath;
	GetLevelPaths(levelName, tilemapPath, entitiesPath);

	SceneConfig sceneCfg{};
	sceneCfg.name = levelName;
	sceneCfg.type = "DefaultScene";
	sceneCfg.tilemapPath = tilemapPath;
	sceneCfg.entitiesPath = entitiesPath;

	String virtualScenePath = "assets://" + proj.config.startScene;
	if (SceneManager::WriteSceneFile(virtualScenePath, sceneCfg) && ProjectManager::SaveActive())
	{
		SetStatusToast("Updated start scene '" + proj.config.startScene + "' -> level '" + levelName + "'.");
	}
	else
	{
		SetStatusToast("Failed to update start scene file.", true);
	}
}

void Editor::Play()
{
	if (SceneManager::CurrentState() == EngineState::Paused)
	{
		SceneManager::SetState(EngineState::Playing);
	isPreviewViewport = true;
	UI::SetActiveTab(viewportTabBar.root, 1, false);
	Renderer::SetEditorLightingPreview(true);
		RefreshButtonHighlights();
		return;
	}

	if (SceneManager::CurrentState() != EngineState::Editor || !ProjectManager::HasActiveProject())
	{
		return;
	}

	SetEntityHidden(saveMenuBackdrop, true);
	SetEntityHidden(loadMenuBackdrop, true);
	SetEntityHidden(projectSettingsBackdrop, true);
	SetEntityHidden(exportMenuBackdrop, true);
	SetEntityHidden(tilesetEditorBackdrop, true);
	SetEntityHidden(importMenuBackdrop, true);
	SetEntityHidden(prefabEditorBackdrop, true);
	SetEntityHidden(animatorEditorBackdrop, true);
	SetEntityHidden(postProcessBackdrop, true);
	SetEntityHidden(inputMapBackdrop, true);
	SetEntityHidden(sceneBrowserBackdrop, true);
	CloseContextMenu();
	if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
	Tilemap::SetShowCollision(false);

	SaveLevel("temp_editor");
	hasPieSnapshot = true;

	if (ProjectBuilder::NeedsRebuild(ProjectManager::Active()))
	{
		if (!ProjectManager::EnsureGameModuleUpToDate(false))
		{
			Logger::Error("Editor::Play: aborted due to game module build errors.");
			SetStatusToast("Play aborted: C++ build failed. Check console.", true, 8.0);
			LoadLevel("temp_editor");
			FileIO::WaitForAllIO();
			DeleteLevel("temp_editor");
			hasPieSnapshot = false;
			return;
		}
	}

	U64 prevSelectedIndex = U64_MAX;
	if (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		Vector<U32> prePlayEnts = GetWorldSceneEntities();
		prevSelectedIndex = prePlayEnts.Find(selectedEntityId);
	}

	SceneManager::UnloadActiveScene();
	Tilemap::UnloadImmediate();
	Registry::ClearGameEntities();

	String tempTilemapPath, tempEntitiesPath;
	GetLevelPaths("temp_editor", tempTilemapPath, tempEntitiesPath);
	SceneManager::SetPlayOverridePaths(tempTilemapPath, tempEntitiesPath);

	SceneManager::SetState(EngineState::Playing);
	isPreviewViewport = true;
	UI::SetActiveTab(viewportTabBar.root, 1, false);
	Renderer::SetEditorLightingPreview(true);

	if (ProjectManager::HasGameModule())
	{
		ProjectManager::StartGameModule();
	}

	if (!SceneManager::GetActiveScene())
	{
		String targetSceneVirtual = currentScenePath;
		if (targetSceneVirtual.Empty())
		{
			const String& startScene = ProjectManager::Active().config.startScene;
			if (!startScene.Empty())
			{
				targetSceneVirtual = startScene.StartsWith("assets://") ? startScene : ("assets://" + startScene);
			}
		}

		if (!targetSceneVirtual.Empty())
		{
			Path resolved = FileIO::ResolvePath(targetSceneVirtual);
			if (!resolved.Empty() && FileSystem::IsFile(resolved))
			{
				SceneManager::LoadScene(targetSceneVirtual);
			}
		}
	}

	if (!SceneManager::GetActiveScene())
	{
		SceneManager::ChangeScene(std::make_shared<Scene>());
	}

	SceneManager::ClearPlayOverridePaths();

	ClearEntitySelection();
	if (prevSelectedIndex != U64_MAX)
	{
		Vector<U32> postPlayEnts = GetWorldSceneEntities();
		if (prevSelectedIndex < postPlayEnts.Size())
		{
			SelectSingleEntity(postPlayEnts[prevSelectedIndex]);
		}
	}
	selectedLightEntity = U32_MAX;
	draggingEntity = false;
	draggingLight = false;
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	lightPaletteDirty = true;

	RefreshButtonHighlights();
}

void Editor::Pause()
{
	if (SceneManager::CurrentState() == EngineState::Playing)
	{
		SceneManager::SetState(EngineState::Paused);
		RefreshButtonHighlights();
		SyncDiscordPresence();
	}
}

void Editor::StepFrame()
{
	const EngineState st = SceneManager::CurrentState();
	if (st == EngineState::Editor)
	{
		Play();
		if (SceneManager::CurrentState() == EngineState::Playing)
		{
			SceneManager::SetState(EngineState::Paused);
			SceneManager::RequestStepFrame(1);
			RefreshButtonHighlights();
			SyncDiscordPresence();
		}
		return;
	}

	if (st == EngineState::Playing)
	{
		SceneManager::SetState(EngineState::Paused);
		SceneManager::RequestStepFrame(1);
		RefreshButtonHighlights();
		SyncDiscordPresence();
		return;
	}

	if (st == EngineState::Paused)
	{
		SceneManager::RequestStepFrame(1);
	}
}

void Editor::Stop()
{
	if (SceneManager::CurrentState() != EngineState::Playing && SceneManager::CurrentState() != EngineState::Paused)
	{
		return;
	}

	SceneManager::ClearPlayOverridePaths();
	Time::SetTimeScale(1.0);
	ProjectManager::StopGameModule();
	SceneManager::UnloadActiveScene();
	Tilemap::UnloadImmediate();
	Registry::ClearGameEntities();

	SceneManager::SetState(EngineState::Editor);

	if (hasPieSnapshot)
	{
		LoadLevel("temp_editor");
		FileIO::WaitForAllIO();
		DeleteLevel("temp_editor");
		hasPieSnapshot = false;
	}
	else if (!currentLevel.Empty())
	{
		LoadLevel(currentLevel);
	}

	isPreviewViewport = false;
	UI::SetActiveTab(viewportTabBar.root, 0, false);
	SyncViewportMode();
	bool showCol = (activeLayer == TileLayer::Collision) ||
		(showCollisionCheckbox.Valid() && Registry::IsAlive(showCollisionCheckbox.Id()) &&
			Registry::GetComponent<UICheckbox>(showCollisionCheckbox.Id()).checked);
	Tilemap::SetShowCollision(showCol);
	RefreshButtonHighlights();
}

void Editor::SyncViewportMode()
{
	Renderer::SetEditorLightingPreview(isPreviewViewport);
	if (SceneManager::CurrentState() == EngineState::Editor)
	{
		if (isPreviewViewport)
		{
			SyncPreviewCamera();
		}
		else
		{
			Renderer::SetActiveCamera(cameraEntity);
		}
	}
	if (UI::GetActiveTab(rightSidebarTabBar.root) == 2)
	{
		lightPaletteDirty = true;
	}
}

void Editor::SyncPreviewCamera()
{
	ComponentView<Camera> camView = Registry::View<Camera>();
	for (U32 i = 0; i < camView.Size(); ++i)
	{
		U32 id = camView.GetEntity(i);
		if (Registry::IsAlive(id) && !Registry::HasComponent<NoSerialization>(id))
		{
			Renderer::SetActiveCamera(Registry::GetEntity(id));
			return;
		}
	}

	if (previewCameraEntity.Valid() && Registry::IsAlive(previewCameraEntity.Id()))
	{
		Vector2 targetPos{ 0.0f, 0.0f };
		ComponentView<PlayerController> players = Registry::View<PlayerController>();
		for (U32 i = 0; i < players.Size(); ++i)
		{
			U32 pid = players.GetEntity(i);
			if (Registry::IsAlive(pid) && !Registry::HasComponent<NoSerialization>(pid))
			{
				targetPos = Registry::GetWorldTransform(pid).position;
				break;
			}
		}
		Transform2D& t = Registry::GetTransform(previewCameraEntity.Id());
		t.position = targetPos;
		t.scale = { 1.0f, 1.0f };
		Renderer::SetActiveCamera(previewCameraEntity);
	}
}

Entity Editor::GetActiveViewportPanel()
{
	if (isPreviewViewport && previewViewportPanel.Valid() && Registry::IsAlive(previewViewportPanel.Id()))
	{
		return previewViewportPanel;
	}
	return viewportPanel;
}

void Editor::RenderViewportOverlay(VkCommandBuffer_T* cmd)
{
	if (!showGrid || isPreviewViewport || SceneManager::CurrentState() != EngineState::Editor) { return; }
	if (!cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }

	Transform2D& camTrans = Registry::GetTransform(cameraEntity.Id());
	Renderer::DrawViewportGrid(cmd, camTrans.position, camTrans.scale, Tilemap::UnitSize(), (F32)ChunkSize);
}

bool Editor::GetViewportSize(Vector2& outSize)
{
	Entity activeVp = GetActiveViewportPanel();
	if (!activeVp.Valid() || !Registry::IsAlive(activeVp.Id()) || !Registry::HasComponent<UIRect>(activeVp.Id()))
	{
		return false;
	}
	outSize = Registry::GetComponent<UIRect>(activeVp.Id()).resolvedSize;
	return true;
}

bool Editor::GetViewportRect(Vector2& outPos, Vector2& outSize)
{
	if (SceneManager::CurrentState() == EngineState::ProjectHub) { return false; }
	Entity activeVp = GetActiveViewportPanel();
	if (!activeVp.Valid() || !Registry::IsAlive(activeVp.Id()) || !Registry::HasComponent<UIRect>(activeVp.Id()))
	{
		return false;
	}
	const UIRect& rect = Registry::GetComponent<UIRect>(activeVp.Id());
	if (rect.cascadedHidden || rect.resolvedSize.x <= 0.0f || rect.resolvedSize.y <= 0.0f)
	{
		return false;
	}
	outPos = UI::GetAbsoluteUIPosition(activeVp.Id());
	outSize = rect.resolvedSize;
	return true;
}


void Editor::SaveLevel(const String& levelName)
{
	if (!ProjectManager::HasActiveProject())
	{
		Logger::Warn("Editor::SaveLevel: no active project mounted.");
		return;
	}

	if (!IsValidWindowsFolderName(levelName))
	{
		Logger::Warn("Editor::SaveLevel: invalid level name '", levelName, "'");
		return;
	}

	String tilemapPath, entitiesPath;
	GetLevelPaths(levelName, tilemapPath, entitiesPath);

	Path resolvedTilemap = FileIO::ResolvePath(tilemapPath);
	Path resolvedEntities = FileIO::ResolvePath(entitiesPath);
	if (resolvedTilemap.HasParentPath()) { FileSystem::CreateDirectories(resolvedTilemap.ParentPath()); }
	if (resolvedEntities.HasParentPath()) { FileSystem::CreateDirectories(resolvedEntities.ParentPath()); }

	Tilemap::SaveSync(tilemapPath);
	Registry::SaveState(entitiesPath);

	if (levelName != "temp_editor")
	{
		currentLevel = levelName;
		AssetRegistry::RegisterFile(tilemapPath);
		AssetRegistry::RegisterFile(entitiesPath);

		String scenePath = String(FORMAT, "assets://scenes/", levelName, ".scene");
		SceneConfig sceneCfg{};
		SceneConfig existingCfg{};
		if (SceneManager::ReadSceneConfig(scenePath, existingCfg))
		{
			sceneCfg = existingCfg;
		}
		sceneCfg.name = levelName;
		if (!currentSceneType.Empty())
		{
			sceneCfg.type = currentSceneType;
		}
		else if (sceneCfg.type.Empty())
		{
			sceneCfg.type = "Default";
		}
		sceneCfg.tilemapPath = tilemapPath;
		sceneCfg.entitiesPath = entitiesPath;

		SceneManager::WriteSceneFile(scenePath, sceneCfg);
		currentScenePath = scenePath;
		currentSceneType = sceneCfg.type;
	}
}

void Editor::LoadLevel(const String& levelName)
{
	if (!ProjectManager::HasActiveProject() || levelName.Empty()) { return; }

	if (levelName != "temp_editor")
	{
		currentLevel = levelName;
		String candidateScene = String(FORMAT, "assets://scenes/", levelName, ".scene");
		SceneConfig cfg{};
		if (SceneManager::ReadSceneConfig(candidateScene, cfg))
		{
			currentScenePath = candidateScene;
			currentSceneType = cfg.type.Empty() ? String("Default") : cfg.type;
		}
		else
		{
			currentScenePath.Clear();
			currentSceneType = "Default";
		}
		ClearUndoHistory();
	}

	String tilemapPath, entitiesPath;
	GetLevelPaths(levelName, tilemapPath, entitiesPath);

	Tilemap::UnloadImmediate();
	Registry::ClearGameEntities();

	Path resolvedTilemap = FileIO::ResolvePath(tilemapPath);
	Path resolvedEntities = FileIO::ResolvePath(entitiesPath);

	if (!resolvedTilemap.Empty() && FileSystem::IsFile(resolvedTilemap))
	{
		Tilemap::Load(tilemapPath);
	}

	if (!resolvedEntities.Empty() && FileSystem::IsFile(resolvedEntities))
	{
		Registry::LoadState(entitiesPath);
		UI::RebuildZOrder();
	}

	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
}

void Editor::OpenScene(StringView virtualScenePath)
{
	if (!ProjectManager::HasActiveProject() || virtualScenePath.Empty()) { return; }

	SceneConfig cfg{};
	if (!SceneManager::ReadSceneConfig(virtualScenePath, cfg))
	{
		Logger::Warn("Editor::OpenScene: failed to read '", virtualScenePath, "'");
		SetStatusToast("Failed to open scene file.", true);
		return;
	}

	U64 schemePos = virtualScenePath.Find("://");
	StringView rel = (schemePos != StringView::Npos) ? virtualScenePath.SubString(schemePos + 3) : virtualScenePath;
	String stem(Path(rel).StemView());

	currentLevel = stem.Empty() ? cfg.name : stem;
	currentScenePath = String(virtualScenePath);
	currentSceneType = cfg.type.Empty() ? String("Default") : cfg.type;
	ClearUndoHistory();

	Tilemap::UnloadImmediate();
	Registry::ClearGameEntities();

	if (!cfg.tilemapPath.Empty())
	{
		Path resolvedTilemap = FileIO::ResolvePath(cfg.tilemapPath);
		if (!resolvedTilemap.Empty() && FileSystem::IsFile(resolvedTilemap))
		{
			Tilemap::Load(cfg.tilemapPath);
		}
	}

	if (!cfg.entitiesPath.Empty())
	{
		Path resolvedEntities = FileIO::ResolvePath(cfg.entitiesPath);
		if (!resolvedEntities.Empty() && FileSystem::IsFile(resolvedEntities))
		{
			Registry::LoadState(cfg.entitiesPath);
			UI::RebuildZOrder();
		}
	}

	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;

	SetStatusToast("Opened scene '" + currentLevel + "'.");
	UpdateStatusText();
	SyncDiscordPresence();
}

void Editor::CreateAndOpenNewScene(const String& sceneName, const String& sceneType)
{
	if (!ProjectManager::HasActiveProject() || !IsValidWindowsFolderName(sceneName)) { return; }

	// Clear canvas for the new blank scene
	Tilemap::UnloadImmediate();
	Registry::ClearGameEntities();
	ClearUndoHistory();

	currentLevel = sceneName;
	currentSceneType = sceneType.Empty() ? String("Default") : sceneType;
	SaveLevel(sceneName);

	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;

	SetStatusToast("Created scene '" + sceneName + "' (" + currentSceneType + ").");
	UpdateStatusText();
	SyncDiscordPresence();
}

void Editor::DeleteLevel(const String& levelName)
{
	if (!ProjectManager::HasActiveProject() || levelName.Empty()) { return; }

	String tilemapPath, entitiesPath;
	GetLevelPaths(levelName, tilemapPath, entitiesPath);

	FileIO::DeleteFile(tilemapPath);
	FileIO::DeleteFile(entitiesPath);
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

