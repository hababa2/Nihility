#pragma once

#include "Defines.hpp"
#include "Nihility.hpp"
#include "Physics/Tilemap.hpp"
#include "Physics/Tileset.hpp"
#include "Components/Registry.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Rendering/UI.hpp"

enum class EditorTool : U8
{
	Brush = 0,
	Eraser,
	Fill,
	Rect,
	Line,
	Ellipse,
	Stamp,
	Select,
	Light,
	Entity,
	Count
};

class Editor
{
	enum class DropZone : U8
	{
		None = 0,
		ProjectHub,
		TilePalette,
		Viewport
	};

	enum class PendingPlayAction : U8
	{
		None = 0,
		Play,
		Pause,
		Step,
		Stop,
		LaunchRuntime,
		ReloadModule,
		ExportGame
	};

	enum class VisualBrushMode : U8
	{
		SingleTexture = 0,
		TilesetTile,
		TilesetTerrain
	};

	struct PendingImport
	{
		Path sourcePath;
		AssetImportOptions options;
	};

	struct StagedImportItem
	{
		Path sourcePath;
		AssetType type = AssetType::Unknown;
		bool isCookedCopy = false;
		AssetImportOptions options{};
	};

public:
	static EngineEditorHooks GetHooks();

	static void RequestPlay();
	static void RequestPause();
	static void RequestStep();
	static void RequestStop();
	static void ProcessPendingTransition();

	static void Play();
	static void Pause();
	static void StepFrame();
	static void Stop();

	static void OnProjectOpened();
	static void OnProjectClosed();
	static void RequestPaletteRefresh();
	static void OpenAnimatorEditor(bool createNew, AssetId controllerId = InvalidAssetId);

	static void Undo();
	static void Redo();
	static bool CanUndo();
	static bool CanRedo();
	static void ClearUndoHistory();

	struct AssetDropTarget
	{
		Entity targetEntity;
		AssetType acceptedType = AssetType::Unknown;
		Function<void(const AssetEntry&)> onDrop;
	};
	static void ClearAssetDropTargets();
	static void RegisterAssetDropTarget(Entity targetEntity, AssetType acceptedType, Function<void(const AssetEntry&)> onDrop);
	static bool IsAssetDragActive();

	struct ContextMenuItem
	{
		String label;
		String shortcut;
		Function<void()> action;
		bool isSeparator = false;
		bool isDanger = false;
		bool disabled = false;

		static ContextMenuItem Separator()
		{
			ContextMenuItem item{};
			item.isSeparator = true;
			return item;
		}
	};

	static void OpenContextMenu(const Vector2& screenPos, Vector<ContextMenuItem> items);
	static void CloseContextMenu();
	static bool IsContextMenuOpen();

private:
	static void Initialize();
	static void Shutdown();
	static void Update();
	static void RenderViewportOverlay(VkCommandBuffer_T* cmd);
	static bool GetViewportSize(Vector2& outSize);
	static bool GetViewportRect(Vector2& outPos, Vector2& outSize);

	static void BuildEditorShell();
	static void BuildTopBar();
	static void BuildLeftSidebar();
	static void BuildRightPalette();
	static void BuildAssetBrowser();
	static void RebuildAssetBrowser();
	static void UpdateAssetBrowserDragDrop();
	static void HandleAssetBrowserContextMenu();
	static void BuildStatusBar();
	static void RebuildHierarchyWindow();

	static void BuildSaveMenu();
	static void BuildLoadMenu();
	static void OpenSceneBrowserModal();
	static void BuildSceneBrowserModal();
	static void BuildProjectSettingsMenu();
	static void BuildExportMenu();
	static void OpenPostProcessModal();
	static void BuildPostProcessModal();
	static void OpenInputMapModal();
	static void BuildInputMapModal();
	static void PollInputMapCapture();
	static void OnShaderReloaded(const struct ShaderReloadedEvent& ev);
	static void OnUILayoutReloaded(const struct UILayoutReloadedEvent& ev);
	static void BuildTilesetEditorModal();
	static void OpenTilesetEditor(bool createNew);
	static void CommitEditingMaskDraft();
	static void OpenImportModal();
	static void BuildImportModal();
	static void StageImportPath(const Path& sourcePath, StringView subFolder);
	static void BuildProjectHub();
	static void BuildNewProjectModal();
	static void RebuildRecentProjectsList();

	static void LaunchRuntime();
	static void ReloadGameModule();
	static void ExecuteExportGame();
	static void UpdateStartSceneFromLevel(const String& levelName);
	static void SyncDiscordPresence();
	static void SetStatusToast(const String& message, bool isError = false, F64 durationSec = 6.0);

	static void UpdateResponsiveLayout(bool force = false);
	static void OnWindowResized(const struct WindowResizeEvent&);
	static void SyncModeVisibility();
	static void SyncRightPaletteMode();
	static void SyncViewportMode();
	static void SyncPreviewCamera();
	static Entity GetActiveViewportPanel();
	static void RefreshButtonHighlights();
	static void UpdateStatusText();

	static void RebuildVisualTilePalette();
	static void RebuildCollisionPalette();
	static void RebuildLightPalette();
	static void RebuildEntityPalette();
	static void ClearVisualTilePalette();
	static void UpdatePaletteSelectionVisuals();

	static void OpenPrefabEditor(bool createNew, AssetId prefabId = InvalidAssetId);
	static void BuildPrefabEditorModal();
	static void BuildAnimatorEditorModal();
	static void UpdateAnimatorPreview();
	static void SubmitEditorEntityGizmos();
	static void HandleEntityViewportInput(const Vector2& worldMouse, F32 camZoom);
	static void UpdateHierarchyDragDrop();
	static void DeleteSelectedEntity();
	static void DuplicateSelectedEntity();
	static Vector<U32> GetWorldSceneEntities();

	static void ClearEntitySelection();
	static void SelectSingleEntity(U32 id);
	static void ToggleEntitySelection(U32 id);
	static void AddEntityToSelection(U32 id);
	static bool IsEntitySelected(U32 id);
	static void PruneDeadSelection();
	static Vector2 GetSelectionPivot();
	static void FinalizeMarqueeSelection();

	static void SubmitEditorLightGizmos();
	static void SubmitEditorTileToolPreview();
	static Entity SpawnPointLightAt(const Vector2& worldPos);
	static void DeletePointLight(U32 entityId);

	static void BuildDropOverlay();
	static DropZone HitTestDropZone(const Vector2& clientPos, Entity& outTargetEntity);
	static void UpdateDropHighlight();
	static void UpdateContextMenu();
	static void HandlePanelContextMenus();

	static void HandleViewportInput();
	static void HandleShortcuts();

	static void BeginTileTransaction(StringView description);
	static void RecordTileCellBefore(I32 gx, I32 gy, U32 layer, bool includeNeighborsAndCollision = true);
	static void EndTileTransaction();
	static void BeginEntityTransaction(StringView description, StringView coalesceKey = {});
	static void EndEntityTransaction();
	static void CancelEntityTransaction();

	static void SaveLevel(const String& levelName);
	static void LoadLevel(const String& levelName);
	static void OpenScene(StringView virtualScenePath);
	static void CreateAndOpenNewScene(const String& sceneName, const String& sceneType);
	static void DeleteLevel(const String& levelName);

	static void ProcessFileDrops();
	static void PumpImportQueue();

	static PendingPlayAction pendingPlayAction;
	static bool hasPieSnapshot;

	static Entity editorRoot;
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

	static Entity leftSidebarPanel;
	static TabBarEntities leftSidebarTabBar;
	static ScrollAreaEntities leftToolsScroll;
	static ScrollAreaEntities leftProjectScroll;
	static Entity toolButtons[(U32)EditorTool::Count];
	static Entity layerButtons[(U32)TileLayer::Count];
	static Entity brushSizeLabel;
	static Entity hollowShapeCheckbox;
	static Entity showGridCheckbox;
	static Entity showCollisionCheckbox;

	static ScrollAreaEntities hierarchyWindowScroll;
	static bool hierarchyWindowDirty;
	static F32 savedHierarchyScrollY;
	static F32 lastLeftSidebarWidth;

	static Entity viewportContainer;
	static TabBarEntities viewportTabBar;
	static Entity viewportPanel;
	static Entity previewViewportPanel;
	static bool isPreviewViewport;

	static Entity rightPalettePanel;
	static TabBarEntities rightSidebarTabBar;
	static Entity rightTilesHeaderText;
	static Entity paletteNewTilesetBtn;
	static Entity paletteEditTilesetBtn;
	static Entity paletteNewPrefabBtn;
	static Entity paletteEditPrefabBtn;
	static Entity visualPaletteRoot;
	static Entity collisionPaletteRoot;
	static Entity lightPaletteRoot;
	static Entity entityPaletteRoot;
	static Entity paletteSourceLabel;
	static ScrollAreaEntities visualPaletteScroll;
	static ScrollAreaEntities collisionPaletteScroll;
	static ScrollAreaEntities lightPaletteScroll;
	static TabBarEntities entityTabBar;
	static ScrollAreaEntities entityPaletteScroll;
	static ScrollAreaEntities prefabListScroll;
	static F32 savedPrefabTabScrollY;
	static Hashset<String> collapsedInspectorSections;
	static Hashset<String> collapsedPrefabSections;
	static Entity entityPosXInput;
	static Entity entityPosYInput;
	static Entity lightPosXInput;
	static Entity lightPosYInput;
	static Entity lightRadiusValueText;
	static Entity lightIntensityValueText;
	static Entity lightColorPreviewPanel;
	static Entity lightColorRValueText;
	static Entity lightColorGValueText;
	static Entity lightColorBValueText;
	static Vector<std::pair<AssetId, Entity>> visualPaletteButtons;
	static Vector<std::pair<U16, Entity>> tilesetTileButtons;
	static Vector<std::pair<U16, Entity>> tilesetTerrainButtons;
	static Vector<std::pair<CollisionType, Entity>> collisionPaletteButtons;

	static Entity statusBarPanel;
	static Entity statusBarText;
	static Entity statusBarToastText;

	static Entity assetBrowserPanel;
	static Entity assetBrowserHeader;
	static Entity assetBrowserBody;
	static Entity assetBrowserFilterBar;
	static Entity assetBrowserSearchInput;
	static Vector<std::pair<AssetType, Entity>> assetBrowserFilterButtons;
	static String assetBrowserSearchQuery;
	static AssetType assetBrowserTypeFilter;
	static ScrollAreaEntities assetBrowserTreeScroll;
	static ScrollAreaEntities assetBrowserGridScroll;
	static bool assetBrowserCollapsed;
	static bool assetBrowserDirty;
	static bool assetBrowserCreatingFolder;
	static String assetBrowserCurrentDir;
	static F32 savedAssetTreeScrollY;
	static F32 savedAssetGridScrollY;
	static F32 lastAssetBrowserWidth;
	static Vector<std::pair<AssetEntry, Entity>> assetBrowserItemCards;
	static Vector<std::pair<String, Entity>> assetBrowserFolderTargets;
	static Vector<AssetDropTarget> assetDropTargets;
	static bool assetDragPressed;
	static bool assetDragActive;
	static Vector2 assetDragStartPos;
	static AssetEntry assetDragEntry;
	static Entity assetDragGhostPanel;
	static Entity assetDragGhostLabel;
	static Vector<std::shared_ptr<Texture>> assetBrowserThumbRefs;

	static Entity saveMenuBackdrop;
	static Entity saveMenuCard;
	static Entity loadMenuBackdrop;
	static Entity loadMenuCard;
	static Entity projectSettingsBackdrop;
	static Entity projectSettingsCard;
	static Entity exportMenuBackdrop;
	static Entity exportMenuCard;
	static Entity exportDirInput;
	static Entity exportStatusText;
	static Entity tilesetEditorBackdrop;
	static Entity tilesetEditorCard;
	static Entity importMenuBackdrop;
	static Entity importMenuCard;
	static Entity prefabEditorBackdrop;
	static Entity prefabEditorCard;
	static Entity animatorEditorBackdrop;
	static Entity animatorEditorCard;
	static Entity postProcessBackdrop;
	static Entity postProcessCard;
	static bool postProcessModalDirty;
	static F32 savedPostProcessScrollY;
	static Entity postProcessScrollViewport;

	static Entity inputMapBackdrop;
	static Entity inputMapCard;
	static bool inputMapModalDirty;
	static F32 savedInputMapScrollY;
	static Entity inputMapScrollViewport;

	static Entity sceneBrowserBackdrop;
	static Entity sceneBrowserCard;
	static bool sceneBrowserModalDirty;
	static F32 savedSceneBrowserScrollY;
	static Entity sceneBrowserScrollViewport;

	static Entity projectHubRoot;
	static Entity hubColumn;
	static Entity hubHeader;
	static Entity hubListBackdrop;
	static ScrollAreaEntities hubRecentScroll;
	static Entity newProjectModalRoot;
	static Entity newProjectCard;
	static Entity newProjectNameInput;
	static Entity newProjectDirInput;
	static Entity hubErrorText;

	static Entity dropOverlayPanel;
	static Entity dropOverlayLabel;

	static EngineState lastUiState;
	static bool hubListDirty;
	static bool paletteDirty;
	static Vector2 lastWindowSize;
	static F32 lastPaletteWidth;

	static EditorTool activeTool;
	static EditorTool lastTileTool;
	static TileLayer activeLayer;
	static VisualBrushMode visualBrushMode;
	static AssetId activeTilesetId;
	static U16 selectedTilesetTileIndex;
	static U16 selectedTerrainId;
	static U32 selectedTextureId;
	static CollisionType activeCollisionType;
	static String currentLevel;
	static String currentScenePath;
	static String currentSceneType;
	static Vector2Int hoveredTileCoord;
	static bool hasHoveredTile;

	// Advanced tilemap tool state
	static I32 tileBrushSize;
	static bool tileShapeHollow;
	static bool tileShapeDragging;
	static bool tileShapeEraseMode;
	static Vector2Int tileShapeStart;
	static Vector2Int tileShapeEnd;
	static bool stampCapturing;
	static Vector2Int stampCaptureStart;
	static Vector2Int stampCaptureEnd;
	static I32 stampWidth;
	static I32 stampHeight;
	static Vector<Tile> stampTiles;

	static Tileset editingTileset;
	static String editingTilesetOriginalKey;
	static U16 editingSelectedTile;
	static I32 editingTerrainIndex;
	static U8 editingMaskDraft;
	static bool editingMaskDirty;
	static U32 editingTilePage;
	static U32 paletteTilePage;
	static Entity tilesetGridScrollViewport;
	static Entity tilesetPropScrollViewport;
	static F32 savedTilesetGridScrollY;
	static F32 savedTilesetPropScrollY;
	static bool tilesetEditorDirty;
	static bool tilesetPreviewNormals;
	static NormalMapGenOptions normGenOptions;

	static Entity cameraEntity;
	static Entity previewCameraEntity;
	static Vector<std::shared_ptr<Texture>> loadedTileTextures;
	static Queue<PendingImport> importQueue;
	static Vector<StagedImportItem> stagedImports;
	static I32 selectedImportIndex;
	static bool importModalDirty;
	static Entity importListScrollViewport;
	static Entity importPropScrollViewport;
	static F32 savedImportListScrollY;
	static F32 savedImportPropScrollY;
	static U64 lastAssetGeneration;
	static bool showGrid;

	static U32 selectedLightEntity;
	static bool draggingLight;
	static Vector2 lightDragOffset;
	static bool lightPaletteDirty;
	static Vector3 defaultLightColor;
	static F32 defaultLightRadius;
	static F32 defaultLightIntensity;

	enum class GizmoMode : U8
	{
		Move   = 0,
		Rotate = 1,
		Scale  = 2
	};

	enum class GizmoAxis : U8
	{
		None       = 0,
		X          = 1,
		Y          = 2,
		XY         = 3,
		RotateRing = 4
	};

	static AssetId activePrefabId;
	static U32 selectedEntityId;
	static Vector<U32> selectedEntityIds;
	static bool draggingEntity;
	static Vector2 entityDragOffset;
	static GizmoMode gizmoMode;
	static GizmoAxis activeGizmoAxis;
	static GizmoAxis hoveredGizmoAxis;
	static Vector2 gizmoDragStartMouse;
	static Vector2 gizmoDragStartPivot;
	static F32 gizmoDragStartAngle;
	static Vector<std::pair<U32, Transform2D>> gizmoInitialTransforms;
	static bool marqueeSelecting;
	static Vector2 marqueeStartWorld;
	static Vector2 marqueeEndWorld;
	static bool marqueeAdditive;
	static bool entityPaletteDirty;
	static bool showAddComponentMenu;
	static F32 savedEntityPaletteScrollY;
	static U32 hierarchyDragEntity;
	static U32 hierarchyDropTarget;
	static U8 hierarchyDropMode;
	static bool hierarchyDraggingActive;
	static Vector2 hierarchyDragStartPos;
	static Vector<std::pair<U32, Entity>> hierarchyRowEntities;
	static Entity hierarchyDropIndicator;

	static Prefab editingPrefab;
	static AssetId editingPrefabOriginalId;
	static bool prefabEditorDirty;
	static Entity prefabListScrollViewport;
	static Entity prefabPropScrollViewport;
	static F32 savedPrefabListScrollY;
	static F32 savedPrefabPropScrollY;

	static AnimationController editingAnimator;
	static AssetId editingAnimatorOriginalId;
	static bool animatorEditorDirty;
	static I32 animatorEditorTab;
	static I32 editingAnimClipIndex;
	static I32 editingAnimFrameIndex;
	static I32 editingAnimStateIndex;
	static U32 editingAnimSheetPage;
	static Entity animLeftScrollViewport;
	static Entity animRightScrollViewport;
	static F32 savedAnimLeftScrollY;
	static F32 savedAnimRightScrollY;
	static Entity animPreviewQuad;
	static Entity animPreviewInfoText;
	static bool animPreviewPlaying;
	static U32 animPreviewFrameCursor;
	static F32 animPreviewTimer;
	static F32 animSimElapsed;
	static bool animSimFinished;
	static String animSimState;
	static Hashmap<String, AnimParamValue> animSimParams;
	static String animNewTrackComp;
	static String animNewTrackField;

	static String toastMessage;
	static bool toastIsError;
	static F64 toastExpireTime;
	static Path pendingExportDir;
	static Path lastExportedPackageDir;

	static Entity contextMenuPanel;
	static bool contextMenuOpen;
	static bool contextMenuOpenedThisFrame;
	static Vector<std::pair<AssetId, Entity>> prefabRowEntities;

	STATIC_CLASS(Editor);
};

