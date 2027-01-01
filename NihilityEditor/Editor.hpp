#pragma once

#include "Defines.hpp"
#include "Nihility.hpp"
#include "Physics/Tilemap.hpp"
#include "Physics/Tileset.hpp"
#include "Components/Registry.hpp"
#include "Components/Reflection.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Rendering/UI.hpp"
#include "Platform/Input.hpp"
#include "EditorModalManager.hpp"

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

struct EditorToolDef
{
	EditorTool tool = EditorTool::Brush;
	const char* name = "Unknown";
	const char* sidebarLabel = nullptr;
	ButtonCode shortcut = ButtonCode::B;
	I32 rightTabIndex = 0;
	bool isTileTool = true;
};

constexpr EditorToolDef GetEditorToolDef(EditorTool tool) noexcept
{
	switch (tool)
	{
	case EditorTool::Brush:   return { EditorTool::Brush,   "Brush",   "Brush (B)",   ButtonCode::B, 0, true  };
	case EditorTool::Eraser:  return { EditorTool::Eraser,  "Eraser",  "Eraser (E)",  ButtonCode::E, 0, true  };
	case EditorTool::Fill:    return { EditorTool::Fill,    "Fill",    "Fill (G)",    ButtonCode::G, 0, true  };
	case EditorTool::Rect:    return { EditorTool::Rect,    "Rect",    "Rect (U)",    ButtonCode::U, 0, true  };
	case EditorTool::Line:    return { EditorTool::Line,    "Line",    "Line (K)",    ButtonCode::K, 0, true  };
	case EditorTool::Ellipse: return { EditorTool::Ellipse, "Ellipse", "Ellipse (O)", ButtonCode::O, 0, true  };
	case EditorTool::Stamp:   return { EditorTool::Stamp,   "Stamp",   "Stamp (M)",   ButtonCode::M, 0, true  };
	case EditorTool::Select:  return { EditorTool::Select,  "Picker",  "Picker (I)",  ButtonCode::I, 0, true  };
	case EditorTool::Light:   return { EditorTool::Light,   "Light",   nullptr,       ButtonCode::L, 2, false };
	case EditorTool::Entity:  return { EditorTool::Entity,  "Entity",  nullptr,       ButtonCode::P, 1, false };
	default:                  return {};
	}
}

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
	static void OpenUIEditor(bool createNew, StringView virtualPath = {});
	static void OpenViewportTab(I32 tabIndex);
	static void OpenAddComponentModal();
	static void BuildAddComponentModal();

	static void Undo();
	static void Redo();
	static bool CanUndo();
	static bool CanRedo();
	static void ClearUndoHistory();
	static bool IsSceneDirty();
	static void MarkSceneDirty();
	static void MarkSceneClean();

	struct AssetDropTarget
	{
		Entity targetEntity;
		AssetType acceptedType = AssetType::Unknown;
		Function<void(const AssetEntry&)> onDrop;
	};
	static void ClearAssetDropTargets();
	static void RegisterAssetDropTarget(Entity targetEntity, AssetType acceptedType, Function<void(const AssetEntry&)> onDrop);
	static bool IsAssetDragActive();
	static void ResetAssetBrowserState(bool clearUIOnly = false);
	static void ResetTilesetState();
	static void CancelHierarchyDrag();
	static void ResizeProjectHub(F32 winW, F32 winH);
	static void HideNewProjectModal();
	static void BringContextMenuToFront();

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
	static void OpenImportModal();
	static void BuildImportModal();
	static void StageImportPath(const Path& sourcePath, StringView subFolder);
	static void BuildProjectHub();
	static void BuildNewProjectModal();
	static void RebuildRecentProjectsList();

	static void LaunchRuntime();
	static void ReloadGameModule();
	static void ExecuteExportGame();
	static void SyncDiscordPresence();
	static void SetStatusToast(const String& message, bool isError = false, F64 durationSec = 6.0);

	static void UpdateResponsiveLayout(bool force = false);
	static void OnWindowResized(const struct WindowResizeEvent&);
	static void SyncModeVisibility();
	static void SelectTool(EditorTool tool);
	static void AdjustTileBrushSize(I32 delta);
	static Vector2 GetViewportCenterWorldPos();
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
	static void BuildUIEditorModal();
	static void UpdateUIEditorCanvas();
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
	static bool HandleViewportTabContextMenu();
	static bool HandleHierarchyContextMenu();
	static bool HandleEntityPanelContextMenu();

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

	static Color CategoryAccentColor(StringView category, bool isAddedOverride = false);
	static String GetEntityDisplayName(U32 entityId);
	static Vector2 GetEntityVisualHalfExtents(U32 entityId);
	static void BuildReflectedComponentFields(
		Entity parentContent,
		const ComponentMeta& meta,
		U32 targetEntityId,
		PrefabComponentData* prefabComp,
		F32 x,
		F32& y,
		F32 width,
		const String& actionPrefix,
		Function<void(StringView fieldName, const String& newTextValue)> onFieldChangedIn,
		Function<void(StringView fieldName)> onRevertFieldIn,
		const PrefabInstance* prefabInst);

	static void GetLevelPaths(const String& levelName, String& outTilemap, String& outEntities);

	static PendingPlayAction pendingPlayAction;

	static Entity editorRoot;

	static TabBarEntities leftSidebarTabBar;
	static Entity showCollisionCheckbox;

	static ScrollAreaEntities hierarchyWindowScroll;
	static bool hierarchyWindowDirty;
	static F32 lastLeftSidebarWidth;

	static constexpr I32 kTabEditor   = 0;
	static constexpr I32 kTabPreview  = 1;
	static constexpr I32 kTabAnimator = 2;
	static constexpr I32 kTabUIEditor = 3;

	static Entity viewportContainer;
	static TabBarEntities viewportTabBar;
	static Entity viewportPanel;
	static Entity previewViewportPanel;
	static Entity animatorTabContent;
	static Entity uiEditorTabContent;
	static bool isPreviewViewport;

	static Entity rightPalettePanel;
	static TabBarEntities rightSidebarTabBar;
	static Entity rightTilesHeaderText;
	static Entity visualPaletteRoot;
	static Entity collisionPaletteRoot;
	static Entity paletteSourceLabel;
	static ScrollAreaEntities visualPaletteScroll;
	static ScrollAreaEntities collisionPaletteScroll;
	static ScrollAreaEntities lightPaletteScroll;
	static TabBarEntities entityTabBar;
	static ScrollAreaEntities entityPaletteScroll;
	static ScrollAreaEntities prefabListScroll;
	static Entity lightPosXInput;
	static Entity lightPosYInput;


	static Entity assetBrowserPanel;
	static bool assetBrowserCollapsed;
	static bool assetBrowserDirty;
	static F32 lastAssetBrowserWidth;

	static Entity exportStatusText;
	static bool uiEditorDirty;


	static Entity projectHubRoot;


	static bool hubListDirty;
	static bool paletteDirty;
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


	static Entity cameraEntity;
	static Vector<StagedImportItem> stagedImports;
	static bool showGrid;
	static bool showUILayouts;

	static U32 selectedLightEntity;
	static bool draggingLight;
	static bool lightPaletteDirty;
	static Vector3 defaultLightColor;
	static F32 defaultLightRadius;
	static F32 defaultLightIntensity;


	static AssetId activePrefabId;
	static U32 selectedEntityId;
	static Vector<U32> selectedEntityIds;
	static bool draggingEntity;
	static GizmoMode gizmoMode;
	static GizmoAxis activeGizmoAxis;
	static Vector<std::pair<U32, Transform2D>> gizmoInitialTransforms;
	static bool marqueeSelecting;
	static bool entityPaletteDirty;


	static bool animatorEditorDirty;

	static Path pendingExportDir;
	static Path lastExportedPackageDir;

	STATIC_CLASS(Editor);
};

