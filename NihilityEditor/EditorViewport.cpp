#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"

#include <cmath>
#include <cstdlib>

static bool tileShapeDragging = false;
static bool tileShapeEraseMode = false;
static Vector2Int tileShapeStart{ 0, 0 };
static Vector2Int tileShapeEnd{ 0, 0 };
static bool stampCapturing = false;
static Vector2Int stampCaptureStart{ 0, 0 };
static Vector2Int stampCaptureEnd{ 0, 0 };
static I32 stampWidth = 0;
static I32 stampHeight = 0;
static Vector<Tile> stampTiles{};
static Vector2 lightDragOffset{ 0.0f, 0.0f };



static void CollectBrushCells(Vector2Int center, I32 brushSize, Vector<Vector2Int>& out)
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

static void CollectRectCells(Vector2Int a, Vector2Int b, bool hollow, I32 borderThickness, Vector<Vector2Int>& out)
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

static void CollectLineCells(Vector2Int a, Vector2Int b, I32 brushSize, bool snap45, Vector<Vector2Int>& out)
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

static void CollectEllipseCells(Vector2Int a, Vector2Int b, bool hollow, I32 borderThickness, Vector<Vector2Int>& out)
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

	const bool modalOpen = EditorModalManager::IsOpen();

	if (Input::OnButtonDown(ButtonCode::Escape))
	{
		if (Input::IsRebindCaptureActive())
		{
			Input::CancelRebindCapture();
			return;
		}
		if (IsContextMenuOpen())
		{
			CloseContextMenu();
			return;
		}
		if (modalOpen)
		{
			EditorModalManager::Close();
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
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			lightPaletteDirty = true;
			return;
		}
		return;
	}

	if (modalOpen) { return; }

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::O))
	{
		OpenSceneBrowserModal();
		return;
	}

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::Z))
	{
		if (Input::ShiftDown()) { Redo(); }
		else { Undo(); }
		return;
	}

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::Y))
	{
		Redo();
		return;
	}

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::A) && activeTool == EditorTool::Entity)
	{
		Vector<U32> allEnts = GetWorldSceneEntities();
		selectedEntityIds.Clear();
		for (U32 id : allEnts)
		{
			selectedEntityIds.Push(id);
		}
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
		return;
	}

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::D) && activeTool == EditorTool::Entity &&
		(selectedEntityId != U32_MAX || !selectedEntityIds.Empty()))
	{
		DuplicateSelectedEntity();
		return;
	}

	if (Input::CtrlDown() && Input::OnButtonDown(ButtonCode::S))
	{
		if (Input::ShiftDown() || currentLevel.Empty())
		{
			EditorModalManager::Open(EditorModalId::SaveScene);
		}
		else
		{
			SaveLevel(currentLevel);
			SetStatusToast("Saved level '" + currentLevel + "'.");
			UpdateStatusText();
		}
		return;
	}

	if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::W)) { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; return; }
	if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::E)) { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; return; }
	if (activeTool == EditorTool::Entity && Input::OnButtonDown(ButtonCode::R)) { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; return; }

	for (U32 ti = 0; ti < (U32)EditorTool::Count; ++ti)
	{
		const EditorToolDef def = GetEditorToolDef(static_cast<EditorTool>(ti));
		if (Input::OnButtonDown(def.shortcut))
		{
			SelectTool(def.tool);
			return;
		}
	}

	if (Input::OnButtonDown(ButtonCode::OemOBracket))
	{
		AdjustTileBrushSize(-1);
	}
	else if (Input::OnButtonDown(ButtonCode::OemCBracket))
	{
		AdjustTileBrushSize(1);
	}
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
				if (Input::ShiftDown())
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
			if (Input::ShiftDown())
			{
				newPos = (Math::FloorF(newPos / unitPx) + Vector2(0.5f)) * unitPx;
			}
			Registry::GetTransform(selectedLightEntity).position = newPos;

			if (!UI::HasTextFocus())
			{
				if (lightPosXInput.Valid() && Registry::IsAlive(lightPosXInput.Id()))
				{
					UI::SetTextInputText(lightPosXInput, UI::FormatFloat(newPos.x, 1));
				}
				if (lightPosYInput.Valid() && Registry::IsAlive(lightPosYInput.Id()))
				{
					UI::SetTextInputText(lightPosYInput, UI::FormatFloat(newPos.y, 1));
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
					const bool hollow = tileShapeHollow || Input::ShiftDown();
					if (activeTool == EditorTool::Rect)
					{
						CollectRectCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells);
					}
					else if (activeTool == EditorTool::Line)
					{
						CollectLineCells(tileShapeStart, tileShapeEnd, tileBrushSize, Input::ShiftDown(), cells);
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
		if (Input::OnButtonDown(ButtonCode::RightMouse) || (Input::OnButtonDown(ButtonCode::LeftMouse) && Input::ShiftDown()))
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
			const bool overwriteEmpty = Input::CtrlDown();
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

	auto DrawCell = [&](I32 gx, I32 gy, const Vector4& color, U32 zIndex)
	{
		const Vector2 center{ (static_cast<F32>(gx) + 0.5f) * unitPx, (static_cast<F32>(gy) + 0.5f) * unitPx };
		EditorUI::SubmitWorldQuad(center, { unitPx, unitPx }, 0.0f, color, zIndex);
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
		const bool hollow = tileShapeHollow || Input::ShiftDown();
		if (activeTool == EditorTool::Rect)         { CollectRectCells(tileShapeStart, tileShapeEnd, hollow, tileBrushSize, cells); }
		else if (activeTool == EditorTool::Line)    { CollectLineCells(tileShapeStart, tileShapeEnd, tileBrushSize, Input::ShiftDown(), cells); }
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

