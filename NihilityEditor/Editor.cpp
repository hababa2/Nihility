#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Projects/RecentProjects.hpp"
#include "Projects/ProjectBuild.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/UILanguage.hpp"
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

#include <cstdio>

static bool hasPieSnapshot = false;
static EngineState lastUiState = EngineState::Editor;
static Entity previewCameraEntity;
static U64 lastAssetGeneration = 0;


Editor::PendingPlayAction Editor::pendingPlayAction = Editor::PendingPlayAction::None;

Entity Editor::editorRoot;

TabBarEntities Editor::leftSidebarTabBar{};
Entity Editor::showCollisionCheckbox;

ScrollAreaEntities Editor::hierarchyWindowScroll{};
bool Editor::hierarchyWindowDirty = true;
F32 Editor::lastLeftSidebarWidth = 224.0f;

Entity Editor::viewportContainer;
TabBarEntities Editor::viewportTabBar{};
Entity Editor::viewportPanel;
Entity Editor::previewViewportPanel;
Entity Editor::animatorTabContent;
Entity Editor::uiEditorTabContent;
bool Editor::isPreviewViewport = false;

Entity Editor::rightPalettePanel;
TabBarEntities Editor::rightSidebarTabBar{};
Entity Editor::rightTilesHeaderText;
Entity Editor::visualPaletteRoot;
Entity Editor::collisionPaletteRoot;
Entity Editor::paletteSourceLabel;
ScrollAreaEntities Editor::visualPaletteScroll{};
ScrollAreaEntities Editor::collisionPaletteScroll{};
ScrollAreaEntities Editor::lightPaletteScroll{};
TabBarEntities Editor::entityTabBar{};
ScrollAreaEntities Editor::entityPaletteScroll{};
ScrollAreaEntities Editor::prefabListScroll{};
Entity Editor::lightPosXInput;
Entity Editor::lightPosYInput;


Entity Editor::exportStatusText;
bool Editor::uiEditorDirty = false;


Entity Editor::projectHubRoot;


bool Editor::hubListDirty = false;
bool Editor::paletteDirty = false;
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


Entity Editor::cameraEntity;
Vector<Editor::StagedImportItem> Editor::stagedImports{};
bool Editor::showGrid = true;
bool Editor::showUILayouts = true;

U32 Editor::selectedLightEntity = U32_MAX;
bool Editor::draggingLight = false;
bool Editor::lightPaletteDirty = false;
Vector3 Editor::defaultLightColor{ 1.0f, 0.86f, 0.65f };
F32 Editor::defaultLightRadius = 80.0f;
F32 Editor::defaultLightIntensity = 8.0f;

AssetId Editor::activePrefabId = InvalidAssetId;
U32 Editor::selectedEntityId = U32_MAX;
Vector<U32> Editor::selectedEntityIds{};
bool Editor::draggingEntity = false;
GizmoMode Editor::gizmoMode = GizmoMode::Move;
GizmoAxis Editor::activeGizmoAxis = GizmoAxis::None;
Vector<std::pair<U32, Transform2D>> Editor::gizmoInitialTransforms{};
bool Editor::marqueeSelecting = false;
bool Editor::entityPaletteDirty = false;


bool Editor::animatorEditorDirty = false;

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
	EditorModalManager::Shutdown();
	ResetTilesetState();
	ResetAssetBrowserState(true);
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
		return EditorUI::IsValidFileName(stem) ? stem : String{};
	};

	if (std::shared_ptr<Scene> activeScene = SceneManager::GetActiveScene())
	{
		const SceneConfig& cfg = activeScene->Config();
		currentScenePath = activeScene->FilePath();
		currentSceneType = cfg.type.Empty() ? String("Default") : cfg.type;
		currentLevel = ExtractStemIfValid(cfg.tilemapPath);
		if (currentLevel.Empty()) { currentLevel = ExtractStemIfValid(cfg.entitiesPath); }
		if (currentLevel.Empty() && cfg.name != "Untitled" && EditorUI::IsValidFileName(cfg.name))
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
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	isPreviewViewport = false;
	UI::SetActiveTab(viewportTabBar.root, 0, false);
	SyncViewportMode();
	SyncRightPaletteMode();
	RebuildVisualTilePalette();
	ResetAssetBrowserState(false);
	ClearUndoHistory();
	SyncDiscordPresence();
}

void Editor::OnProjectClosed()
{
	ClearVisualTilePalette();
	ResetAssetBrowserState(false);
	currentLevel.Clear();
	currentScenePath.Clear();
	currentSceneType = "Default";
	pendingPlayAction = PendingPlayAction::None;
	hasPieSnapshot = false;
	lastExportedPackageDir.Clear();
	pendingExportDir.Clear();
	activeTilesetId = InvalidAssetId;
	visualBrushMode = VisualBrushMode::SingleTexture;
	stagedImports.Clear();
	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	activePrefabId = InvalidAssetId;
	ClearEntitySelection();
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;

	EditorModalManager::Close();
	CloseContextMenu();
	animatorEditorDirty = false;
	uiEditorDirty = false;
	isPreviewViewport = false;
	UI::SetActiveTab(viewportTabBar.root, 0, false);
	SyncViewportMode();
	Tilemap::SetShowCollision(false);
	UI::SetCheckboxVisual(showCollisionCheckbox, false);
	ClearUndoHistory();
	SyncDiscordPresence();
}

void Editor::OpenViewportTab(I32 tabIndex)
{
	if (!viewportTabBar.root.Valid() || !Registry::IsAlive(viewportTabBar.root.Id())) { return; }
	UI::SetTabHidden(viewportTabBar.root, tabIndex, false);
	UI::SetActiveTab(viewportTabBar.root, tabIndex, true);
	if (tabIndex == kTabAnimator) { animatorEditorDirty = true; }
	else if (tabIndex == kTabUIEditor) { uiEditorDirty = true; }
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

	if (assetBrowserDirty) { RebuildAssetBrowser(); }
	if (animatorEditorDirty) { BuildAnimatorEditorModal(); }
	if (uiEditorDirty) { BuildUIEditorModal(); }
	const I32 activeVpTab = UI::GetActiveTab(viewportTabBar.root);
	if (activeVpTab == kTabUIEditor)
	{
		UpdateUIEditorCanvas();
	}

	PollInputMapCapture();
	EditorModalManager::Update();

	UpdateAnimatorPreview();

	const I32 activeRightTab = UI::GetActiveTab(rightSidebarTabBar.root);
	if (lightPaletteDirty && activeRightTab == 2) { RebuildLightPalette(); }
	if (entityPaletteDirty && activeRightTab == 1) { RebuildEntityPalette(); }

	const bool hierarchyTabActive = (UI::GetActiveTab(leftSidebarTabBar.root) == 1);
	if (hierarchyWindowDirty && hierarchyTabActive) { RebuildHierarchyWindow(); }

	if (SceneManager::CurrentState() == EngineState::Editor)
	{
		UpdateContextMenu();
		UpdateAssetBrowserDragDrop();
		if (hierarchyTabActive) { UpdateHierarchyDragDrop(); }
		if (!HandleViewportTabContextMenu() &&
			!HandleHierarchyContextMenu() &&
			!HandleEntityPanelContextMenu())
		{
			HandleAssetBrowserContextMenu();
		}
		HandleShortcuts();
		if (activeVpTab == kTabPreview)
		{
			SyncPreviewCamera();
			draggingLight = false;
			draggingEntity = false;
			hasHoveredTile = false;
		}
		else if (activeVpTab == kTabEditor)
		{
			if (!IsAssetDragActive() && !IsContextMenuOpen())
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
			draggingLight = false;
			draggingEntity = false;
			hasHoveredTile = false;
		}
	}
	else
	{
		if (!UI::HasTextFocus() && Input::OnButtonDown(ButtonCode::F10)) { RequestStep(); }
		EndTileTransaction();
		EndEntityTransaction();
		draggingLight = false;
		draggingEntity = false;
		CancelHierarchyDrag();
		hasHoveredTile = false;
	}
	UpdateStatusText();
}

void Editor::SyncModeVisibility()
{
	EngineState current = SceneManager::CurrentState();
	if (current == lastUiState) { return; }

	lastUiState = current;

	const bool inHub = (current == EngineState::ProjectHub);
	UI::SetHidden(projectHubRoot, !inHub);
	HideNewProjectModal();
	UI::SetHidden(editorRoot, inHub);
	if (!inHub) { hierarchyWindowDirty = true; }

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
	if (!currentLevel.Empty()) { SaveLevel(currentLevel); }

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
	if (SceneManager::CurrentState() == EngineState::Playing || SceneManager::CurrentState() == EngineState::Paused) { Stop(); }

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
	if (SceneManager::CurrentState() == EngineState::Playing || SceneManager::CurrentState() == EngineState::Paused) { Stop(); }
	if (!currentLevel.Empty()) { SaveLevel(currentLevel); }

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
			if (!errorLine.Empty()) { displayMsg = "Export failed: " + errorLine + " (see Dev Console ` for full log)"; }
			else { displayMsg = String(sv.Data(), 140) + "... (see Dev Console ` for full log)"; }
		}
		t.text = Move(displayMsg);
		t.cachedLayoutWidth = -1.0f;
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

	if (SceneManager::CurrentState() != EngineState::Editor || !ProjectManager::HasActiveProject()) { return; }

	EditorModalManager::Close();
	CloseContextMenu();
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

	if (ProjectManager::HasGameModule()) { ProjectManager::StartGameModule(); }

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
			if (!resolved.Empty() && FileSystem::IsFile(resolved)) { SceneManager::LoadScene(targetSceneVirtual); }
		}
	}

	if (!SceneManager::GetActiveScene()) { SceneManager::ChangeScene(std::make_shared<Scene>()); }

	SceneManager::ClearPlayOverridePaths();

	ClearEntitySelection();
	if (prevSelectedIndex != U64_MAX)
	{
		Vector<U32> postPlayEnts = GetWorldSceneEntities();
		if (prevSelectedIndex < postPlayEnts.Size()) { SelectSingleEntity(postPlayEnts[prevSelectedIndex]); }
	}
	selectedLightEntity = U32_MAX;
	draggingEntity = false;
	draggingLight = false;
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
	if (st == EngineState::Paused) { SceneManager::RequestStepFrame(1); }
}

void Editor::Stop()
{
	if (SceneManager::CurrentState() != EngineState::Playing && SceneManager::CurrentState() != EngineState::Paused) { return; }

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
	UILayout::SetShowLayoutsInEditor(showUILayouts || isPreviewViewport);
	if (SceneManager::CurrentState() == EngineState::Editor)
	{
		if (isPreviewViewport) { SyncPreviewCamera(); }
		else { Renderer::SetActiveCamera(cameraEntity); }
	}
	if (UI::GetActiveTab(rightSidebarTabBar.root) == 2) { lightPaletteDirty = true; }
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
	if (!activeVp.Valid() || !Registry::IsAlive(activeVp.Id()) || !Registry::HasComponent<UIRect>(activeVp.Id())) { return false; }
	outSize = Registry::GetComponent<UIRect>(activeVp.Id()).resolvedSize;
	return true;
}

bool Editor::GetViewportRect(Vector2& outPos, Vector2& outSize)
{
	if (SceneManager::CurrentState() == EngineState::ProjectHub) { return false; }
	Entity activeVp = GetActiveViewportPanel();
	if (!activeVp.Valid() || !Registry::IsAlive(activeVp.Id()) || !Registry::HasComponent<UIRect>(activeVp.Id())) { return false; }
	const UIRect& rect = Registry::GetComponent<UIRect>(activeVp.Id());
	if (rect.cascadedHidden || rect.resolvedSize.x <= 0.0f || rect.resolvedSize.y <= 0.0f) { return false; }
	outPos = UI::GetAbsoluteUIPosition(activeVp.Id());
	outSize = rect.resolvedSize;
	return true;
}

void Editor::SaveLevel(const String& levelName)
{
	if (!ProjectManager::HasActiveProject()) { Logger::Warn("Editor::SaveLevel: no active project mounted."); return; }
	if (!EditorUI::IsValidFileName(levelName)) { Logger::Warn("Editor::SaveLevel: invalid level name '", levelName, "'"); return; }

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
		if (SceneManager::ReadSceneConfig(scenePath, existingCfg)) { sceneCfg = existingCfg; }
		sceneCfg.name = levelName;
		if (!currentSceneType.Empty()) { sceneCfg.type = currentSceneType; }
		else if (sceneCfg.type.Empty()) { sceneCfg.type = "Default"; }
		sceneCfg.tilemapPath = tilemapPath;
		sceneCfg.entitiesPath = entitiesPath;

		SceneManager::WriteSceneFile(scenePath, sceneCfg);
		currentScenePath = scenePath;
		currentSceneType = sceneCfg.type;
		MarkSceneClean();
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

	if (!resolvedTilemap.Empty() && FileSystem::IsFile(resolvedTilemap)) { Tilemap::Load(tilemapPath); }
	if (!resolvedEntities.Empty() && FileSystem::IsFile(resolvedEntities))
	{
		Registry::LoadState(entitiesPath);
		UI::RebuildZOrder();
	}

	selectedLightEntity = U32_MAX;
	draggingLight = false;
	lightPaletteDirty = true;
	ClearEntitySelection();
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
		if (!resolvedTilemap.Empty() && FileSystem::IsFile(resolvedTilemap)) { Tilemap::Load(cfg.tilemapPath); }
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
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;

	SetStatusToast("Opened scene '" + currentLevel + "'.");
	UpdateStatusText();
	SyncDiscordPresence();
}

void Editor::CreateAndOpenNewScene(const String& sceneName, const String& sceneType)
{
	if (!ProjectManager::HasActiveProject() || !EditorUI::IsValidFileName(sceneName)) { return; }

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

void Editor::GetLevelPaths(const String& levelName, String& outTilemap, String& outEntities)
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
