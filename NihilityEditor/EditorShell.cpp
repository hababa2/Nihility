#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Rendering/UILanguage.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"

#include <cstdio>

static Entity contextMenuPanel;
static bool contextMenuOpen = false;

static Entity topBarPanel;
static Entity topBarTitleText;
static Entity playControlsGroup;
static Entity topRightActionsGroup;
static Entity playButtonEntity;
static Entity pauseButtonEntity;
static Entity stepButtonEntity;
static Entity stopButtonEntity;
static Entity undoButtonEntity;
static Entity redoButtonEntity;
static Entity saveButtonEntity;
static Entity saveButtonTextEntity;
static Entity leftSidebarPanel;
static Entity toolButtons[(U32)EditorTool::Count]{};
static Entity layerButtons[(U32)TileLayer::Count]{};
static Entity brushSizeLabel;
static ScrollAreaEntities leftToolsScroll{};
static ScrollAreaEntities leftProjectScroll{};
static Entity hollowShapeCheckbox;
static Entity showGridCheckbox;
static Entity showUILayoutsCheckbox;
static Entity paletteNewTilesetBtn;
static Entity paletteEditTilesetBtn;
static Entity paletteNewPrefabBtn;
static Entity paletteEditPrefabBtn;
static Entity lightPaletteRoot;
static Entity entityPaletteRoot;
static Entity statusBarPanel;
static Entity statusBarText;
static Entity statusBarToastText;
static Vector2 lastWindowSize{ 0.0f, 0.0f };
static String toastMessage;
static bool toastIsError = false;
static F64 toastExpireTime = 0.0;
static bool contextMenuOpenedThisFrame = false;

static const char* LayerName(TileLayer layer)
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

static const char* StateName(EngineState state)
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

void Editor::BuildEditorShell()
{
	editorRoot = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, EditorTheme::BgDark);

	BuildTopBar();
	BuildLeftSidebar();

	viewportContainer = UI::CreatePanel({ { 224_px, EditorTheme::TopBarHeight }, { 600_px, 400_px } }, EditorTheme::BgDark, editorRoot);
	UI::SetBorder(viewportContainer, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	viewportTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, [](I32 tab) {
		isPreviewViewport = (tab == kTabPreview);
		SyncViewportMode();
		if (tab == kTabAnimator) { animatorEditorDirty = true; }
		else if (tab == kTabUIEditor) { uiEditorDirty = true; }
	}, viewportContainer, 28.0f, true);
	Registry::GetComponent<UITabBar>(viewportTabBar.root.Id()).fixedTabWidth = 128.0f;

	Entity editorVpTab  = UI::AddTab(viewportTabBar.root, "Editor", true, false);
	Entity previewVpTab = UI::AddTab(viewportTabBar.root, "Preview", true, true);
	animatorTabContent  = UI::AddTab(viewportTabBar.root, "Animator", true, true);
	uiEditorTabContent  = UI::AddTab(viewportTabBar.root, "UI Editor", true, true);

	viewportPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding) },
		{ 1.0f, 1.0f, 1.0f, 1.0f },
		editorVpTab
	);
	Registry::GetComponent<UIPanel>(viewportPanel.Id()).SetRuntimeTexture(Renderer::ViewportTextureId());

	previewViewportPanel = UI::CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding), UIValue(EditorTheme::ViewportPadding) },
		{ 1.0f, 1.0f, 1.0f, 1.0f },
		previewVpTab
	);
	Registry::GetComponent<UIPanel>(previewViewportPanel.Id()).SetRuntimeTexture(Renderer::ViewportTextureId());

	BuildRightPalette();
	BuildAssetBrowser();
	BuildStatusBar();

	EditorModalManager::Initialize(editorRoot);
	EditorModalManager::Register(EditorModalId::SaveScene,       [](Entity) { BuildSaveMenu(); }, {}, false);
	EditorModalManager::Register(EditorModalId::LoadScene,       [](Entity) { BuildLoadMenu(); }, {}, false);
	EditorModalManager::Register(EditorModalId::ProjectSettings, [](Entity) { BuildProjectSettingsMenu(); }, {}, false);
	EditorModalManager::Register(EditorModalId::ExportGame,      [](Entity) { BuildExportMenu(); }, {}, false);
	EditorModalManager::Register(EditorModalId::TilesetEditor,   [](Entity) { BuildTilesetEditorModal(); }, {}, true);
	EditorModalManager::Register(EditorModalId::ImportAssets,    [](Entity) { BuildImportModal(); }, {}, true);
	EditorModalManager::Register(EditorModalId::PrefabEditor,    [](Entity) { BuildPrefabEditorModal(); }, {}, true);
	EditorModalManager::Register(EditorModalId::PostProcess,     [](Entity) { BuildPostProcessModal(); }, {}, true);
	EditorModalManager::Register(EditorModalId::InputMap,        [](Entity) { BuildInputMapModal(); }, []() {
		if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
	}, true);
	EditorModalManager::Register(EditorModalId::SceneBrowser,    [](Entity) { BuildSceneBrowserModal(); }, {}, true);
	EditorModalManager::Register(EditorModalId::AddComponent,    [](Entity) { BuildAddComponentModal(); }, {}, true);

	contextMenuPanel = UI::CreatePanel({ { 0_px, 0_px }, { 216_px, 100_px } }, EditorTheme::SurfaceAlt, editorRoot);
	UI::SetBorder(contextMenuPanel, 1.0f, EditorTheme::BorderSubtle, 5.0f);
	contextMenuPanel.AddComponent<UIHidden>();

	UI::MarkNoSerialization(editorRoot, true);
}

void Editor::BuildTopBar()
{
	topBarPanel = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, EditorTheme::TopBarHeight } }, EditorTheme::Surface, editorRoot);
	UI::SetBorder(topBarPanel, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	topBarTitleText = UI::CreateText(
		{ { 14_px, 0_px }, { 280_px, EditorTheme::TopBarHeight } },
		"Nihility Editor",
		16_px, false, true, EditorTheme::TextPrimary, topBarPanel
	);
	topBarTitleText.GetComponent<UIText>().verticalCenter = true;
	topBarTitleText.AddComponent<UIIgnoreHitTest>();

	playControlsGroup = UI::CreateContainer({ { 0_px, 8_px }, { 356_px, 28_px } }, topBarPanel);

	Button playBtn = UI::CreateButton({ { 0_px, 0_px }, { 64_px, 28_px } }, "Play", EditorTheme::ButtonIdle, playControlsGroup, true, true);
	playBtn.interactable.onClickName = "Editor_Play";
	UI::RegisterAction("Editor_Play", Editor::RequestPlay);
	playButtonEntity = playBtn.entity;

	Button pauseBtn = UI::CreateButton({ { 70_px, 0_px }, { 64_px, 28_px } }, "Pause", EditorTheme::ButtonIdle, playControlsGroup, true, true);
	pauseBtn.interactable.onClickName = "Editor_Pause";
	UI::RegisterAction("Editor_Pause", Editor::RequestPause);
	pauseButtonEntity = pauseBtn.entity;

	Button stepBtn = UI::CreateButton({ { 140_px, 0_px }, { 54_px, 28_px } }, "Step", EditorTheme::ButtonIdle, playControlsGroup, true, true);
	stepBtn.interactable.onClickName = "Editor_Step";
	UI::RegisterAction("Editor_Step", Editor::RequestStep);
	stepButtonEntity = stepBtn.entity;

	Button stopBtn = UI::CreateButton({ { 200_px, 0_px }, { 64_px, 28_px } }, "Stop", EditorTheme::ButtonIdle, playControlsGroup, true, true);
	stopBtn.interactable.onClickName = "Editor_Stop";
	UI::RegisterAction("Editor_Stop", Editor::RequestStop);
	stopButtonEntity = stopBtn.entity;

	Button runBtn = UI::CreateButton({ { 274_px, 0_px }, { 82_px, 28_px } }, "Runtime", { 0.18f, 0.36f, 0.52f, 1.0f }, playControlsGroup, true, true);
	runBtn.interactable.onClickName = "Editor_LaunchRuntime";
	UI::RegisterAction("Editor_LaunchRuntime", []() {
		pendingPlayAction = PendingPlayAction::LaunchRuntime;
	});

	topRightActionsGroup = UI::CreateContainer({ { 0_px, 8_px }, { 552_px, 28_px } }, topBarPanel);

	auto OpenSaveAsModal = []()
	{
		EditorModalManager::Open(EditorModalId::SaveScene);
	};

	Button undoBtn = UI::CreateButton({ { 0_px, 0_px }, { 52_px, 28_px } }, "Undo", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	undoButtonEntity = undoBtn.entity;
	undoBtn.interactable.onClickName = "Editor_Undo";
	UI::RegisterAction("Editor_Undo", []() { Undo(); });

	Button redoBtn = UI::CreateButton({ { 56_px, 0_px }, { 52_px, 28_px } }, "Redo", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	redoButtonEntity = redoBtn.entity;
	redoBtn.interactable.onClickName = "Editor_Redo";
	UI::RegisterAction("Editor_Redo", []() { Redo(); });

	Button saveBtn = UI::CreateButton({ { 116_px, 0_px }, { 56_px, 28_px } }, "Save", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	saveButtonEntity = saveBtn.entity;
	if (Registry::HasComponent<UIHierarchy>(saveBtn.entity.Id()) && !Registry::GetComponent<UIHierarchy>(saveBtn.entity.Id()).children.Empty())
	{
		saveButtonTextEntity = Registry::GetComponent<UIHierarchy>(saveBtn.entity.Id()).children[0];
	}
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

	Button saveAsBtn = UI::CreateButton({ { 178_px, 0_px }, { 72_px, 28_px } }, "Save As", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	saveAsBtn.interactable.onClickName = "Editor_OpenSaveMenu";
	UI::RegisterAction("Editor_OpenSaveMenu", OpenSaveAsModal);

	Button scenesBtn = UI::CreateButton({ { 256_px, 0_px }, { 66_px, 28_px } }, "Scenes", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	scenesBtn.interactable.onClickName = "Editor_OpenSceneBrowser";
	UI::RegisterAction("Editor_OpenSceneBrowser", []() {
		OpenSceneBrowserModal();
	});

	Button exportBtn = UI::CreateButton({ { 328_px, 0_px }, { 68_px, 28_px } }, "Export", EditorTheme::PlayActive, topRightActionsGroup, true, true);
	exportBtn.interactable.onClickName = "Editor_OpenExportMenu";
	UI::RegisterAction("Editor_OpenExportMenu", []() {
		EditorModalManager::Open(EditorModalId::ExportGame);
	});

	Button settingsBtn = UI::CreateButton({ { 402_px, 0_px }, { 80_px, 28_px } }, "Settings", EditorTheme::ButtonIdle, topRightActionsGroup, true, true);
	settingsBtn.interactable.onClickName = "Editor_OpenProjectSettings";
	UI::RegisterAction("Editor_OpenProjectSettings", []() {
		EditorModalManager::Open(EditorModalId::ProjectSettings);
	});

	Button closeBtn = UI::CreateButton({ { 488_px, 0_px }, { 64_px, 28_px } }, "Close", { 0.34f, 0.20f, 0.22f, 1.0f }, topRightActionsGroup, true, true);
	closeBtn.interactable.onClickName = "Editor_CloseProject";
	UI::RegisterAction("Editor_CloseProject", ProjectManager::RequestClose);
}

void Editor::BuildLeftSidebar()
{
	leftSidebarPanel = UI::CreatePanel({ { 0_px, EditorTheme::TopBarHeight }, { 224_px, 500_px } }, EditorTheme::Surface, editorRoot);
	UI::SetBorder(leftSidebarPanel, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	leftSidebarTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, [](I32 tab) {
		if (tab == 1) { hierarchyWindowDirty = true; }
	}, leftSidebarPanel, 30.0f, true);
	Entity tileToolsTab = UI::AddTab(leftSidebarTabBar.root, "Tiles", true);
	Entity hierarchyTab = UI::AddTab(leftSidebarTabBar.root, "Hierarchy", true);
	Entity projectTab   = UI::AddTab(leftSidebarTabBar.root, "Project", true);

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

	for (U32 ti = 0; ti < (U32)EditorTool::Count; ++ti)
	{
		const EditorToolDef def = GetEditorToolDef(static_cast<EditorTool>(ti));
		if (!def.sidebarLabel) { continue; }
		const EditorTool tool = def.tool;
		toolButtons[ti] = UI::CreateButton(
			{ { 0_px, 0_px }, { 100_pw, 28_px } },
			def.sidebarLabel,
			[tool]() { SelectTool(tool); },
			EditorTheme::ButtonIdle, toolsSec.body, true, true
		).entity;
	}

	CollapsibleSectionEntities optsSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "TOOL OPTIONS", leftToolsScroll.content,
		false, true, { 0.72f, 0.48f, 0.92f, 1.0f }, true
	);

	{
		Entity sizeRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 26_px } }, optsSec.body);
		UILayoutGroup& sRowLay = sizeRow.AddComponent<UILayoutGroup>();
		sRowLay.direction = UILayoutGroup::Direction::Horizontal;
		sRowLay.spacing = 4.0f;

		UI::CreateButton({ { 0_px, 0_px }, { 26_px, 24_px } }, "-", []() {
			AdjustTileBrushSize(-1);
		}, EditorTheme::ButtonIdle, sizeRow, true, true);

		brushSizeLabel = UI::CreateText({ { 0_px, 0_px }, { 100_px, 24_px } }, "Size: 1x1", 11_px, false, true, EditorTheme::TextPrimary, sizeRow);
		brushSizeLabel.GetComponent<UIText>().verticalCenter = true;
		brushSizeLabel.GetComponent<UIText>().alignment = TextAlignment::Center;
		brushSizeLabel.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton({ { 0_px, 0_px }, { 26_px, 24_px } }, "+", []() {
			AdjustTileBrushSize(1);
		}, EditorTheme::ButtonIdle, sizeRow, true, true);
	}

	hollowShapeCheckbox = UI::CreateCheckbox({ { 0_px, 0_px }, { 18_px, 18_px } }, "Hollow Shape", tileShapeHollow, [](bool checked) {
		tileShapeHollow = checked;
	}, optsSec.body, true);

	CollapsibleSectionEntities layersSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "LAYERS", leftToolsScroll.content,
		false, true, { 0.28f, 0.72f, 0.44f, 1.0f }, true
	);

	auto CreateLayerBtn = [&](const String& name, TileLayer layer)
	{
		Button btn = UI::CreateButton(
			{ { 0_px, 0_px }, { 100_pw, 28_px } },
			name, EditorTheme::ButtonIdle, layersSec.body, true, true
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
			UI::SetCheckboxVisual(showCollisionCheckbox, isCollision);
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
	showGridCheckbox = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Grid", true, [](bool checked) {
		showGrid = checked;
	}, gridRow, true);
	UI::BindCheckbox(showGridCheckbox, []() { return showGrid; });

	Entity colRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, viewSec.body);
	showCollisionCheckbox = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Collisions", false, [](bool checked) {
		Tilemap::SetShowCollision(checked);
	}, colRow, true);

	Entity uiLayoutsRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, viewSec.body);
	showUILayoutsCheckbox = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show UI Layouts", true, [](bool checked) {
		showUILayouts = checked;
		UILayout::SetShowLayoutsInEditor(showUILayouts || isPreviewViewport);
	}, uiLayoutsRow, true);
	UI::BindCheckbox(showUILayoutsCheckbox, []() { return showUILayouts; });

	Button resetCamBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reset View", EditorTheme::ButtonIdle, viewSec.body, true, true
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
	Entity dbgEnCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Debug Draw (F4)", DebugDraw::IsEnabled(),
		[](bool checked) { DebugDraw::SetEnabled(checked); }, dbgEnRow, true);
	UI::BindCheckbox(dbgEnCb, &DebugDraw::IsEnabled);

	Entity dbgColRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgColCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Colliders", DebugDraw::ShowColliders(),
		[](bool checked) { DebugDraw::SetShowColliders(checked); }, dbgColRow, true);
	UI::BindCheckbox(dbgColCb, &DebugDraw::ShowColliders);

	Entity dbgVelRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgVelCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Show Velocities", DebugDraw::ShowVelocities(),
		[](bool checked) { DebugDraw::SetShowVelocities(checked); }, dbgVelRow, true);
	UI::BindCheckbox(dbgVelCb, &DebugDraw::ShowVelocities);

	Entity dbgCamRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 22_px } }, debugSec.body);
	Entity dbgCamCb = UI::CreateCheckbox({ { 2_px, 2_px }, { 18_px, 18_px } }, "Camera Bounds", DebugDraw::ShowCameraBounds(),
		[](bool checked) { DebugDraw::SetShowCameraBounds(checked); }, dbgCamRow, true);
	UI::BindCheckbox(dbgCamCb, &DebugDraw::ShowCameraBounds);

	Entity tsLbl = UI::CreateText({ { 2_px, 0_px }, { 100_pw, 16_px } }, "Time Scale", 12_px, false, false, EditorTheme::TextMuted, debugSec.body);
	tsLbl.AddComponent<UIIgnoreHitTest>();

	Entity tsRow = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 24_px } }, debugSec.body);
	constexpr F64 kTimeScales[] = { 0.25, 0.5, 1.0, 2.0 };
	constexpr const char* kTimeScaleLabels[] = { ".25x", ".5x", "1x", "2x" };
	for (U32 ti = 0; ti < CountOf32(kTimeScales); ++ti)
	{
		F64 sc = kTimeScales[ti];
		Button tb = UI::CreateButton({ { static_cast<F32>(ti) * 44.0f, 0_px }, { 40_px, 24_px } }, kTimeScaleLabels[ti], EditorTheme::ButtonIdle, tsRow, true, true);
		tb.interactable.onClickName = String(FORMAT, "Editor_TimeScale_", ti);
		UI::RegisterAction(tb.interactable.onClickName, [sc]() {
			Time::SetTimeScale(sc);
			SetStatusToast(String(FORMAT, "Time Scale: ", UI::FormatFloat(static_cast<F32>(sc), 2), "x"), false, 2.5);
		});
		UI::BindPanelColor(tb.entity, [sc]() {
			return (Math::Abs(Time::TimeScale() - sc) < 0.01) ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle;
		});
	}

	CollapsibleSectionEntities projectSec = UI::CreateCollapsibleSection(
		{ { 0_px, 0_px }, { 100_pw, 26_px } }, "PROJECT", leftProjectScroll.content,
		false, true, { 0.66f, 0.42f, 0.88f, 1.0f }, true
	);

	Button importBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Import Assets", EditorTheme::ButtonActive, projectSec.body, true, true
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
		"Scene Browser", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	scenesSidebarBtn.interactable.onClickName = "Editor_SidebarScenes";
	UI::RegisterAction("Editor_SidebarScenes", []() {
		OpenSceneBrowserModal();
	});

	Button previewVpBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Preview Viewport", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	previewVpBtn.interactable.onClickName = "Editor_OpenPreviewTab";
	UI::RegisterAction("Editor_OpenPreviewTab", []() {
		OpenViewportTab(kTabPreview);
	});

	Button animatorsBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Animators", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	animatorsBtn.interactable.onClickName = "Editor_OpenAnimators";
	UI::RegisterAction("Editor_OpenAnimators", []() {
		OpenAnimatorEditor(false, InvalidAssetId);
	});

	Button postFxBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Post FX", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	postFxBtn.interactable.onClickName = "Editor_OpenPostFX";
	UI::RegisterAction("Editor_OpenPostFX", []() {
		OpenPostProcessModal();
	});

	Button uiEditorBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"UI Editor", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	uiEditorBtn.interactable.onClickName = "Editor_OpenUIEditor";
	UI::RegisterAction("Editor_OpenUIEditor", []() {
		OpenUIEditor(true);
	});

	Button inputMapBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Input Map", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	inputMapBtn.interactable.onClickName = "Editor_OpenInputMap";
	UI::RegisterAction("Editor_OpenInputMap", []() {
		OpenInputMapModal();
	});

	Button reloadShadersBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reload Shaders", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	reloadShadersBtn.interactable.onClickName = "Editor_ReloadShaders";
	UI::RegisterAction("Editor_ReloadShaders", []() {
		U32 count = Shader::ReloadAll();
		SetStatusToast(String(FORMAT, "Reloaded ", count, " shader(s)."), false, 3.0);
	});

	Button reloadBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Reload C++", EditorTheme::ButtonIdle, projectSec.body, true, true
	);
	reloadBtn.interactable.onClickName = "Editor_ReloadCpp";
	UI::RegisterAction("Editor_ReloadCpp", []() {
		pendingPlayAction = PendingPlayAction::ReloadModule;
	});

	Button openFolderBtn = UI::CreateButton(
		{ { 0_px, 0_px }, { 100_pw, 28_px } },
		"Open Folder", EditorTheme::ButtonIdle, projectSec.body, true, true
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
		"Open IDE", EditorTheme::ButtonIdle, projectSec.body, true, true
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
	rightPalettePanel = UI::CreatePanel({ { 784_px, EditorTheme::TopBarHeight }, { 260_px, 500_px } }, EditorTheme::Surface, editorRoot);
	UI::SetBorder(rightPalettePanel, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	rightSidebarTabBar = UI::CreateTabBar({ { 0_px, 0_px }, { 100_pw, 100_ph } }, [](I32 tab) {
		if (tab == 0)
		{
			if (!GetEditorToolDef(activeTool).isTileTool)
			{
				SelectTool(lastTileTool);
				return;
			}
		}
		else if (tab == 1)
		{
			SelectTool(EditorTool::Entity);
			return;
		}
		else if (tab == 2)
		{
			SelectTool(EditorTool::Light);
			return;
		}
		SyncRightPaletteMode();
		RefreshButtonHighlights();
	}, rightPalettePanel, 30.0f, true);
	Entity tilesTabContent  = UI::AddTab(rightSidebarTabBar.root, "Tiles", true);
	Entity entityTabContent = UI::AddTab(rightSidebarTabBar.root, "Entities", true);
	Entity lightsTabContent = UI::AddTab(rightSidebarTabBar.root, "Lights", true);

	// --- Tab 0: Tilemap Sprites & Tilesets (and Collision Palette) ---
	Entity tilesHeaderBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, EditorTheme::PaletteHeaderHeight } }, EditorTheme::SurfaceAlt, tilesTabContent);
	UI::SetBorder(tilesHeaderBar, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	rightTilesHeaderText = UI::CreateText(
		{ { 10_px, 0_px }, { 100_pw, EditorTheme::PaletteHeaderHeight }, { 0.0f, 0.0f }, 0_px, 108_px, 0_px, 0_px },
		"Tile Palette", 13_px, false, true, EditorTheme::TextPrimary, tilesHeaderBar
	);
	rightTilesHeaderText.GetComponent<UIText>().verticalCenter = true;
	rightTilesHeaderText.AddComponent<UIIgnoreHitTest>();

	Button newTsBtn = UI::CreateButton({ { -102_px, 5_px }, { 48_px, 24_px }, { 1.0f, 0.0f } }, "+ Set", EditorTheme::ButtonActive, tilesHeaderBar, true, true);
	newTsBtn.interactable.onClickName = "Editor_NewTileset";
	UI::RegisterAction("Editor_NewTileset", []() {
		OpenTilesetEditor(true);
	});
	paletteNewTilesetBtn = newTsBtn.entity;

	Button editTsBtn = UI::CreateButton({ { -50_px, 5_px }, { 44_px, 24_px }, { 1.0f, 0.0f } }, "Edit", EditorTheme::ButtonIdle, tilesHeaderBar, true, true);
	editTsBtn.interactable.onClickName = "Editor_EditTileset";
	UI::RegisterAction("Editor_EditTileset", []() {
		OpenTilesetEditor(activeTilesetId == InvalidAssetId);
	});
	paletteEditTilesetBtn = editTsBtn.entity;

	visualPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(EditorTheme::PaletteHeaderHeight), 0_px, 0_px, 0_px },
		tilesTabContent
	);
	collisionPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(EditorTheme::PaletteHeaderHeight), 0_px, 0_px, 0_px },
		tilesTabContent
	);
	collisionPaletteRoot.AddComponent<UIHidden>();

	Entity sourceBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, 32_px } }, EditorTheme::SurfaceAlt, visualPaletteRoot);
	UI::SetBorder(sourceBar, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	Button prevSrcBtn = UI::CreateButton({ { 4_px, 4_px }, { 24_px, 24_px } }, "<", EditorTheme::ButtonIdle, sourceBar, true, true);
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
		"Single Textures", 13_px, false, true, EditorTheme::TextPrimary, sourceBar
	);
	paletteSourceLabel.GetComponent<UIText>().verticalCenter = true;
	paletteSourceLabel.GetComponent<UIText>().alignment = TextAlignment::Center;
	paletteSourceLabel.AddComponent<UIIgnoreHitTest>();

	Button nextSrcBtn = UI::CreateButton({ { -28_px, 4_px }, { 24_px, 24_px }, { 1.0f, 0.0f } }, ">", EditorTheme::ButtonIdle, sourceBar, true, true);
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
	Entity entityHeaderBar = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, EditorTheme::PaletteHeaderHeight } }, EditorTheme::SurfaceAlt, entityTabContent);
	UI::SetBorder(entityHeaderBar, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	Entity entHdrTxt = UI::CreateText(
		{ { 10_px, 0_px }, { 100_pw, EditorTheme::PaletteHeaderHeight }, { 0.0f, 0.0f }, 0_px, 108_px, 0_px, 0_px },
		"Entity Editor", 13_px, false, true, EditorTheme::TextPrimary, entityHeaderBar
	);
	entHdrTxt.GetComponent<UIText>().verticalCenter = true;
	entHdrTxt.AddComponent<UIIgnoreHitTest>();

	Button newPfBtn = UI::CreateButton({ { -102_px, 5_px }, { 48_px, 24_px }, { 1.0f, 0.0f } }, "+ New", EditorTheme::ButtonActive, entityHeaderBar, true, true);
	newPfBtn.interactable.onClickName = "Editor_NewPrefab";
	UI::RegisterAction("Editor_NewPrefab", []() {
		OpenPrefabEditor(true);
	});
	paletteNewPrefabBtn = newPfBtn.entity;

	Button editPfBtn = UI::CreateButton({ { -50_px, 5_px }, { 44_px, 24_px }, { 1.0f, 0.0f } }, "Edit", EditorTheme::ButtonIdle, entityHeaderBar, true, true);
	editPfBtn.interactable.onClickName = "Editor_EditPrefab";
	UI::RegisterAction("Editor_EditPrefab", []() {
		OpenPrefabEditor(activePrefabId == InvalidAssetId, activePrefabId);
	});
	paletteEditPrefabBtn = editPfBtn.entity;

	entityPaletteRoot = UI::CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(EditorTheme::PaletteHeaderHeight), 0_px, 0_px, 0_px },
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
	statusBarPanel = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, EditorTheme::StatusBarHeight } }, EditorTheme::SurfaceAlt, editorRoot);
	UI::SetBorder(statusBarPanel, 1.0f, EditorTheme::BorderSubtle, 0.0f);

	statusBarText = UI::CreateText(
		{ { 12_px, 0_px }, { 55_pw, EditorTheme::StatusBarHeight } },
		"Editor", 13_px, false, true, EditorTheme::TextMuted, statusBarPanel
	);
	statusBarText.GetComponent<UIText>().verticalCenter = true;
	statusBarText.AddComponent<UIIgnoreHitTest>();

	statusBarToastText = UI::CreateText(
		{ { 55_pw, 0_px }, { 45_pw, EditorTheme::StatusBarHeight }, { 0.0f, 0.0f }, 0_px, 12_px, 0_px, 0_px },
		"", 13_px, false, true, EditorTheme::TextPrimary, statusBarPanel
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
	const F32 centerH = Math::Max(80.0f, winH - EditorTheme::TopBarHeight - EditorTheme::StatusBarHeight);
	const F32 centerW = Math::Max(120.0f, winW - leftW - rightW);

	UI::SetRectPixels(topBarPanel, 0.0f, 0.0f, winW, EditorTheme::TopBarHeight);

	const F32 rightActionsW = 552.0f;
	const F32 playGroupW = 356.0f;
	const F32 rightActionsX = Math::FloorF(Math::Max(12.0f, winW - rightActionsW - 12.0f));
	const F32 maxPlayX = Math::FloorF(Math::Max(12.0f, rightActionsX - playGroupW - 12.0f));
	const F32 idealPlayX = Math::FloorF((winW - playGroupW) * 0.5f);
	const F32 playGroupX = Math::Clamp(idealPlayX, 12.0f, maxPlayX);
	const F32 titleMaxW = Math::Max(0.0f, playGroupX - 24.0f);

	UI::SetRectPixels(topBarTitleText, 14.0f, 0.0f, titleMaxW, EditorTheme::TopBarHeight);
	UI::SetRectPixels(playControlsGroup, playGroupX, 8.0f, playGroupW, 28.0f);
	UI::SetRectPixels(topRightActionsGroup, rightActionsX, 8.0f, rightActionsW, 28.0f);

	UI::SetRectPixels(leftSidebarPanel, 0.0f, EditorTheme::TopBarHeight, leftW, centerH);

	const F32 assetH = assetBrowserCollapsed ? 28.0f : Math::FloorF(Math::Clamp(centerH * 0.30f, 160.0f, 226.0f));
	const F32 vpH = Math::Max(80.0f, centerH - assetH);
	UI::SetRectPixels(viewportContainer, leftW, EditorTheme::TopBarHeight, centerW, vpH);
	UI::SetRectPixels(assetBrowserPanel, leftW, EditorTheme::TopBarHeight + vpH, centerW, assetH);
	if (Math::Abs(centerW - lastAssetBrowserWidth) > 4.0f)
	{
		lastAssetBrowserWidth = centerW;
		assetBrowserDirty = true;
	}

	UI::SetRectPixels(rightPalettePanel, leftW + centerW, EditorTheme::TopBarHeight, rightW, centerH);

	UI::SetRectPixels(statusBarPanel, 0.0f, winH - EditorTheme::StatusBarHeight, winW, EditorTheme::StatusBarHeight);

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

	ResizeProjectHub(winW, winH);
	EditorModalManager::OnResize();
	const I32 curVpTab = UI::GetActiveTab(viewportTabBar.root);
	if (curVpTab == kTabUIEditor)
	{
		uiEditorDirty = true;
	}
	if (curVpTab == kTabAnimator)
	{
		animatorEditorDirty = true;
	}
}

void Editor::OnWindowResized(const WindowResizeEvent&)
{
	Editor::UpdateResponsiveLayout(true);
}

void Editor::SelectTool(EditorTool tool)
{
	activeTool = tool;
	if (GetEditorToolDef(tool).isTileTool)
	{
		lastTileTool = tool;
	}
	SyncRightPaletteMode();
	RefreshButtonHighlights();
}

void Editor::AdjustTileBrushSize(I32 delta)
{
	tileBrushSize = Math::Clamp(tileBrushSize + delta, 1, 7);
	if (brushSizeLabel.Valid() && Registry::IsAlive(brushSizeLabel.Id()))
	{
		Registry::GetComponent<UIText>(brushSizeLabel.Id()).text = String(FORMAT, "Size: ", tileBrushSize, "x", tileBrushSize);
	}
}

Vector2 Editor::GetViewportCenterWorldPos()
{
	if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
	{
		const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
		const F32 zoom = Math::Max(0.1f, camT.scale.x);
		return camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
	}
	return { 128.0f, 128.0f };
}

void Editor::RefreshButtonHighlights()
{
	for (U32 i = 0; i < (U32)EditorTool::Count; ++i)
	{
		UI::SetButtonColor(toolButtons[i], ((EditorTool)i == activeTool) ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle);
	}

	for (U32 i = 0; i < (U32)TileLayer::Count; ++i)
	{
		UI::SetButtonColor(layerButtons[i], ((TileLayer)i == activeLayer) ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle);
	}

	EngineState state = SceneManager::CurrentState();
	UI::SetButtonColor(playButtonEntity, (state == EngineState::Playing) ? EditorTheme::PlayActive : EditorTheme::ButtonIdle);
	UI::SetButtonColor(pauseButtonEntity, (state == EngineState::Paused) ? EditorTheme::PauseActive : EditorTheme::ButtonIdle);
	UI::SetButtonColor(stopButtonEntity, (state == EngineState::Playing || state == EngineState::Paused) ? EditorTheme::StopActive : EditorTheme::ButtonIdle);

	const Color disabledBtn{ 0.13f, 0.13f, 0.15f, 1.0f };
	UI::SetButtonColor(undoButtonEntity, (state == EngineState::Editor && CanUndo()) ? EditorTheme::ButtonIdle : disabledBtn);
	UI::SetButtonColor(redoButtonEntity, (state == EngineState::Editor && CanRedo()) ? EditorTheme::ButtonIdle : disabledBtn);

	const bool dirty = ProjectManager::HasActiveProject() && IsSceneDirty();
	if (saveButtonEntity.Valid() && Registry::IsAlive(saveButtonEntity.Id()))
	{
		UI::SetButtonColor(saveButtonEntity, dirty ? Color{ 0.34f, 0.27f, 0.12f, 1.0f } : EditorTheme::ButtonIdle);
		UI::SetBorder(saveButtonEntity, dirty ? 1.5f : 1.0f, dirty ? Color{ 0.94f, 0.76f, 0.32f, 1.0f } : EditorTheme::BorderSubtle, 4.0f);
	}
	if (saveButtonTextEntity.Valid() && Registry::IsAlive(saveButtonTextEntity.Id()))
	{
		Registry::GetComponent<UIText>(saveButtonTextEntity.Id()).text = dirty ? "Save*" : "Save";
	}

	UpdateStatusText();
}

void Editor::UpdateStatusText()
{
	const bool dirty = ProjectManager::HasActiveProject() && IsSceneDirty();
	if (topBarTitleText.Valid() && Registry::IsAlive(topBarTitleText.Id()))
	{
		String title = ProjectManager::HasActiveProject() ? ProjectManager::Active().config.name : String("Nihility Editor");
		if (!currentLevel.Empty())
		{
			title += "  -  " + currentLevel;
		}
		else if (ProjectManager::HasActiveProject())
		{
			title += "  -  Untitled";
		}
		if (dirty)
		{
			title += " *";
		}
		UIText& titleText = Registry::GetComponent<UIText>(topBarTitleText.Id());
		titleText.text = Move(title);
		titleText.color = dirty ? Color{ 0.98f, 0.86f, 0.48f, 1.0f } : EditorTheme::TextPrimary;
	}

	{
		String winTitle = "Nihility Editor";
		if (ProjectManager::HasActiveProject())
		{
			winTitle += " - " + ProjectManager::Active().config.name;
			if (!currentLevel.Empty())
			{
				winTitle += " - " + currentLevel;
			}
			if (dirty)
			{
				winTitle += "*";
			}
		}
		static String lastWindowTitle;
		if (winTitle != lastWindowTitle)
		{
			lastWindowTitle = winTitle;
			Platform::SetWindowTitle(ConvertString<CW>(winTitle));
		}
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
			"   |   Tool: ", GetEditorToolDef(activeTool).name,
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

	F32 y = Pad;
	for (U32 i = 0; i < static_cast<U32>(items.Size()); ++i)
	{
		ContextMenuItem& item = items[i];
		if (item.isSeparator)
		{
			Entity sep = UI::CreatePanel({ { Pad + 4.0f, y + 4.0f }, { MenuW - (Pad + 4.0f) * 2.0f, 1_px } }, EditorTheme::BorderSubtle, contextMenuPanel);
			sep.AddComponent<UIIgnoreHitTest>();
			y += SepH;
			continue;
		}

		const Color bgCol = item.isDanger ? Color{ 0.28f, 0.16f, 0.18f, 1.0f } : EditorTheme::SurfaceAlt;
		const Color txtCol = item.disabled ? EditorTheme::TextMuted : (item.isDanger ? Color{ 0.98f, 0.56f, 0.56f, 1.0f } : EditorTheme::TextPrimary);

		Function<void()> onCtxClick{};
		if (!item.disabled && item.action)
		{
			std::shared_ptr<Function<void()>> act = std::make_shared<Function<void()>>(Move(item.action));
			onCtxClick = [act]() {
				CloseContextMenu();
				if (*act) { (*act)(); }
			};
		}

		Button btn = UI::CreateButton(
			{ { Pad, y }, { MenuW - Pad * 2.0f, RowH - 2.0f } },
			"", Move(onCtxClick), bgCol, contextMenuPanel, !item.disabled, true
		);
		UI::SetBorder(btn.entity, 0.0f, EditorTheme::BorderSubtle, 3.0f);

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
				item.shortcut, 10_px, false, true, EditorTheme::TextMuted, btn.entity
			);
			sc.GetComponent<UIText>().verticalCenter = true;
			sc.GetComponent<UIText>().alignment = TextAlignment::Right;
			sc.AddComponent<UIIgnoreHitTest>();
		}

		y += RowH;
	}

	UI::MarkNoSerialization(contextMenuPanel, true);
	UI::SetHidden(contextMenuPanel, false);
	UI::BringOverlayToFront(contextMenuPanel.Id());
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
		UI::SetHidden(contextMenuPanel, true);
		UI::DestroyChildren(contextMenuPanel);
	}
}

bool Editor::IsContextMenuOpen()
{
	return contextMenuOpen;
}

void Editor::BringContextMenuToFront()
{
	if (contextMenuOpen && contextMenuPanel.Valid() && Registry::IsAlive(contextMenuPanel.Id()))
	{
		UI::BringOverlayToFront(contextMenuPanel.Id());
	}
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

bool Editor::HandleViewportTabContextMenu()
{
	if (!Input::OnButtonDown(ButtonCode::RightMouse)) { return false; }

	const Vector2 mousePos = Input::MousePosition();
	if (!viewportTabBar.tabStrip.Valid() || !UI::IsPointInEntity(viewportTabBar.tabStrip, mousePos, true))
	{
		return false;
	}

	Vector<ContextMenuItem> items;
	if (viewportTabBar.root.Valid() && Registry::HasComponent<UITabBar>(viewportTabBar.root.Id()))
	{
		const UITabBar& tb = Registry::GetComponent<UITabBar>(viewportTabBar.root.Id());
		for (I32 ti = 0; ti < static_cast<I32>(tb.tabs.Size()); ++ti)
		{
			if (tb.tabs[ti].hidden || !tb.tabs[ti].closeable) { continue; }
			Entity btnEnt = Registry::GetEntity(tb.tabs[ti].buttonEntity);
			if (UI::IsPointInEntity(btnEnt, mousePos, true))
			{
				String closeLbl(FORMAT, "Close ", tb.tabs[ti].label, " Tab");
				items.Push({ closeLbl, "", [ti]() {
					UI::SetTabHidden(viewportTabBar.root, ti, true);
				}, false, true, false });
				items.Push(ContextMenuItem::Separator());
				break;
			}
		}
	}

	items.Push({ "Editor Viewport", "", []() {
		OpenViewportTab(kTabEditor);
	} });
	items.Push({ UI::IsTabHidden(viewportTabBar.root, kTabPreview) ? "Open Preview Tab" : "Switch to Preview Tab", "", []() {
		OpenViewportTab(kTabPreview);
	} });
	items.Push({ UI::IsTabHidden(viewportTabBar.root, kTabAnimator) ? "Open Animator Tab" : "Switch to Animator Tab", "", []() {
		OpenViewportTab(kTabAnimator);
	} });
	items.Push({ UI::IsTabHidden(viewportTabBar.root, kTabUIEditor) ? "Open UI Editor Tab" : "Switch to UI Editor Tab", "", []() {
		OpenViewportTab(kTabUIEditor);
	} });
	items.Push(ContextMenuItem::Separator());
	items.Push({ "Restore All Tabs", "", []() {
		UI::SetTabHidden(viewportTabBar.root, kTabPreview, false);
		UI::SetTabHidden(viewportTabBar.root, kTabAnimator, false);
		UI::SetTabHidden(viewportTabBar.root, kTabUIEditor, false);
	} });

	OpenContextMenu(mousePos, Move(items));
	return true;
}

