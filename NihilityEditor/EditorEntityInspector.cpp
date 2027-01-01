#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Prefab.hpp"
#include "Physics/Physics.hpp"
#include "Rendering/Renderer.hpp"
#include "Platform/Input.hpp"
#include "Core/Logger.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>

static F32 savedPrefabTabScrollY = 0.0f;
static String addComponentSearch;
static Entity entityPosXInput;
static Entity entityPosYInput;
static Vector2 entityDragOffset{ 0.0f, 0.0f };
static GizmoAxis hoveredGizmoAxis = GizmoAxis::None;
static Vector2 gizmoDragStartMouse{ 0.0f, 0.0f };
static Vector2 gizmoDragStartPivot{ 0.0f, 0.0f };
static F32 gizmoDragStartAngle = 0.0f;
static Vector2 marqueeStartWorld{ 0.0f, 0.0f };
static Vector2 marqueeEndWorld{ 0.0f, 0.0f };
static bool marqueeAdditive = false;
static F32 savedEntityPaletteScrollY = 0.0f;
static Hashset<String> collapsedInspectorSections{};
static Vector<std::pair<AssetId, Entity>> prefabRowEntities{};



Vector<U32> Editor::GetWorldSceneEntities()
{
	Vector<U32> all = Registry::GetGameEntities();
	Vector<U32> world;
	world.Reserve(all.Size());

	SparseSet<UIRect>& uiRectSet = Registry::GetSet<UIRect>();
	SparseSet<UIHierarchy>& uiHierSet = Registry::GetSet<UIHierarchy>();

	for (U32 id : all)
	{
		if (!uiRectSet.Has(id) && !uiHierSet.Has(id))
		{
			world.Push(id);
		}
	}
	return world;
}

void Editor::ClearEntitySelection()
{
	selectedEntityId = U32_MAX;
	selectedEntityIds.Clear();
	draggingEntity = false;
	activeGizmoAxis = GizmoAxis::None;
	hoveredGizmoAxis = GizmoAxis::None;
	gizmoInitialTransforms.Clear();
	marqueeSelecting = false;
}

void Editor::SelectSingleEntity(U32 id)
{
	selectedEntityIds.Clear();
	if (id != U32_MAX && Registry::IsAlive(id))
	{
		selectedEntityId = id;
		selectedEntityIds.Push(id);
	}
	else
	{
		selectedEntityId = U32_MAX;
	}
}

void Editor::ToggleEntitySelection(U32 id)
{
	if (id == U32_MAX || !Registry::IsAlive(id)) { return; }
	const U64 idx = selectedEntityIds.Find(id);
	if (idx != U64_MAX)
	{
		selectedEntityIds.Remove(idx);
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds.Back();
	}
	else
	{
		selectedEntityIds.Push(id);
		selectedEntityId = id;
	}
}

void Editor::AddEntityToSelection(U32 id)
{
	if (id == U32_MAX || !Registry::IsAlive(id)) { return; }
	if (selectedEntityIds.Find(id) == U64_MAX)
	{
		selectedEntityIds.Push(id);
	}
	selectedEntityId = id;
}

bool Editor::IsEntitySelected(U32 id)
{
	if (id == U32_MAX) { return false; }
	return (selectedEntityIds.Find(id) != U64_MAX) || (selectedEntityId == id);
}

void Editor::PruneDeadSelection()
{
	if (selectedEntityIds.Empty() && selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		selectedEntityIds.Push(selectedEntityId);
	}
	selectedEntityIds.RemoveAll([](U32 id) { return !Registry::IsAlive(id); });
	if (selectedEntityId != U32_MAX && (!Registry::IsAlive(selectedEntityId) || selectedEntityIds.Find(selectedEntityId) == U64_MAX))
	{
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds.Back();
	}
}

Vector2 Editor::GetSelectionPivot()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return { 0.0f, 0.0f }; }
	Vector2 sum{ 0.0f, 0.0f };
	for (U32 id : selectedEntityIds)
	{
		sum += Registry::GetWorldTransform(id).position;
	}
	return sum / static_cast<F32>(selectedEntityIds.Size());
}

void Editor::FinalizeMarqueeSelection()
{
	marqueeSelecting = false;
	const Vector2 minPt{ Math::Min(marqueeStartWorld.x, marqueeEndWorld.x), Math::Min(marqueeStartWorld.y, marqueeEndWorld.y) };
	const Vector2 maxPt{ Math::Max(marqueeStartWorld.x, marqueeEndWorld.x), Math::Max(marqueeStartWorld.y, marqueeEndWorld.y) };
	if ((maxPt.x - minPt.x) < 2.0f && (maxPt.y - minPt.y) < 2.0f)
	{
		return;
	}

	if (!marqueeAdditive)
	{
		selectedEntityIds.Clear();
		selectedEntityId = U32_MAX;
	}

	Vector<U32> entities = GetWorldSceneEntities();
	for (U32 id : entities)
	{
		const Transform2D t = Registry::GetWorldTransform(id);
		const Vector2 half = GetEntityVisualHalfExtents(id);
		if ((t.position.x + half.x) >= minPt.x && (t.position.x - half.x) <= maxPt.x &&
			(t.position.y + half.y) >= minPt.y && (t.position.y - half.y) <= maxPt.y)
		{
			AddEntityToSelection(id);
		}
	}

	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
}

void Editor::DeleteSelectedEntity()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return; }

	const bool multi = selectedEntityIds.Size() > 1;
	BeginEntityTransaction(multi ? "Delete Entities" : "Delete Entity");
	Vector<U32> toDelete = selectedEntityIds;
	for (U32 idToDelete : toDelete)
	{
		if (!Registry::IsAlive(idToDelete)) { continue; }
		Entity e = Registry::GetEntity(idToDelete);
		if (e.Valid())
		{
			Registry::DestroyEntity(e);
		}

		if (selectedLightEntity == idToDelete)
		{
			selectedLightEntity = U32_MAX;
			draggingLight = false;
			lightPaletteDirty = true;
		}
	}

	ClearEntitySelection();
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	EndEntityTransaction();
}

void Editor::DuplicateSelectedEntity()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return; }

	const bool multi = selectedEntityIds.Size() > 1;
	BeginEntityTransaction(multi ? "Duplicate Entities" : "Duplicate Entity");
	Vector<U32> origIds = selectedEntityIds;
	Vector<U32> newIds;
	newIds.Reserve(origIds.Size());

	for (U32 id : origIds)
	{
		if (!Registry::IsAlive(id)) { continue; }
		Entity dup = PrefabManager::DuplicateEntity(id, { Tilemap::UnitSize(), 0.0f });
		if (dup.Valid())
		{
			newIds.Push(dup.Id());
		}
	}

	if (!newIds.Empty())
	{
		selectedEntityIds = Move(newIds);
		selectedEntityId = selectedEntityIds.Back();
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
		lightPaletteDirty = true;
		if (selectedEntityIds.Size() > 1)
		{
			SetStatusToast(String(FORMAT, "Duplicated ", selectedEntityIds.Size(), " entities."), false, 3.0);
		}
		else
		{
			SetStatusToast("Duplicated '" + GetEntityDisplayName(selectedEntityId) + "'.", false, 3.0);
		}
	}
	EndEntityTransaction();
}

void Editor::HandleEntityViewportInput(const Vector2& worldMouse, F32 camZoom)
{
	PruneDeadSelection();

	auto SnapshotSelectionTransforms = [&]()
	{
		gizmoInitialTransforms.Clear();
		gizmoInitialTransforms.Reserve(selectedEntityIds.Size());
		for (U32 id : selectedEntityIds)
		{
			if (Registry::IsAlive(id))
			{
				Transform2D w = Registry::GetWorldTransform(id);
				w.scale = Registry::GetTransform(id).scale;
				gizmoInitialTransforms.Push({ id, w });
			}
		}
	};

	auto HitTestGizmo = [&](const Vector2& pt, const Vector2& pivot) -> GizmoAxis
	{
		const F32 armLen = 46.0f / Math::Max(0.15f, camZoom);
		const F32 tol = 9.0f / Math::Max(0.15f, camZoom);
		const F32 centerHalf = 8.0f / Math::Max(0.15f, camZoom);
		const F32 ringR = 42.0f / Math::Max(0.15f, camZoom);
		const Vector2 d = pt - pivot;

		if (gizmoMode == GizmoMode::Move || gizmoMode == GizmoMode::Scale)
		{
			if (std::abs(d.x) <= centerHalf && std::abs(d.y) <= centerHalf) { return GizmoAxis::XY; }
			if (d.x >= 0.0f && d.x <= (armLen + tol) && std::abs(d.y) <= tol) { return GizmoAxis::X; }
			if (d.y >= 0.0f && d.y <= (armLen + tol) && std::abs(d.x) <= tol) { return GizmoAxis::Y; }
		}
		else if (gizmoMode == GizmoMode::Rotate)
		{
			const F32 dist = Math::Length(d);
			if (std::abs(dist - ringR) <= tol) { return GizmoAxis::RotateRing; }
		}
		return GizmoAxis::None;
	};

	auto PickEntityAt = [&](const Vector2& pt) -> U32
	{
		Vector<U32> entities = GetWorldSceneEntities();
		U32 bestId = U32_MAX;
		I64 bestZ = -1000000;
		F32 bestDistSq = 1e18f;
		const F32 minPickPad = 12.0f / Math::Max(0.25f, camZoom);

		for (U32 id : entities)
		{
			const Transform2D t = Registry::GetWorldTransform(id);
			Vector2 half = GetEntityVisualHalfExtents(id);
			half.x = Math::Max(half.x, minPickPad);
			half.y = Math::Max(half.y, minPickPad);

			Vector2 delta = pt - t.position;
			if (std::abs(delta.x) <= half.x && std::abs(delta.y) <= half.y)
			{
				I64 z = Registry::HasComponent<SpriteComponent>(id)
					? static_cast<I64>(Registry::GetComponent<SpriteComponent>(id).zIndex)
					: (Registry::HasComponent<PointLight>(id) ? 5000ll : 0ll);
				F32 dSq = Math::Dot(delta, delta);

				if (bestId == U32_MAX || z > bestZ || (z == bestZ && dSq < bestDistSq))
				{
					bestId = id;
					bestZ = z;
					bestDistSq = dSq;
				}
			}
		}
		return bestId;
	};

	const bool hasSelection = !selectedEntityIds.Empty();
	const Vector2 pivot = hasSelection ? GetSelectionPivot() : Vector2{ 0.0f, 0.0f };
	hoveredGizmoAxis = (hasSelection && !draggingEntity && !marqueeSelecting) ? HitTestGizmo(worldMouse, pivot) : GizmoAxis::None;

	if (Input::OnButtonDown(ButtonCode::RightMouse))
	{
		UI::ClearFocus();
		const Vector2 screenMouse = Input::MousePosition();
		U32 hitId = PickEntityAt(worldMouse);

		auto SpawnPresetAt = [](const Vector2& pos, const char* name, U32 presetKind)
		{
			BeginEntityTransaction(String(FORMAT, "Create ", name));
			Entity created = Registry::CreateEntity(pos, { 1.0f, 1.0f }, 0.0f);
			created.AddComponent<EntityName>().name = name;
			if (presetKind == 1)
			{
				PointLight& pl = created.AddComponent<PointLight>();
				pl.color = defaultLightColor;
				pl.radius = defaultLightRadius;
				pl.intensity = defaultLightIntensity;
			}
			else if (presetKind == 2)
			{
				created.AddComponent<Camera>();
			}
			SelectSingleEntity(created.Id());
			EndEntityTransaction();
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			lightPaletteDirty = true;
		};

		Vector<ContextMenuItem> items;
		if (hitId != U32_MAX)
		{
			if (!IsEntitySelected(hitId))
			{
				SelectSingleEntity(hitId);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
			else
			{
				selectedEntityId = hitId;
			}

			const U64 selCount = selectedEntityIds.Size();
			items.Push({ "Move Gizmo",   "W", []() { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; } });
			items.Push({ "Rotate Gizmo", "E", []() { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; } });
			items.Push({ "Scale Gizmo",  "R", []() { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; } });
			items.Push(ContextMenuItem::Separator());

			items.Push({ "Focus in Viewport", "", [hitId]() {
				if (!Registry::IsAlive(hitId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
				Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
				F32 zoom = Math::Max(0.1f, camT.scale.x);
				camT.position = Registry::GetWorldTransform(hitId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
			} });

			items.Push({ selCount > 1 ? String(FORMAT, "Duplicate (", selCount, ")") : String("Duplicate"), "Ctrl+D", DuplicateSelectedEntity });

			if (selCount == 1)
			{
				items.Push({ "Add Child Entity", "", [hitId]() {
					if (!Registry::IsAlive(hitId)) { return; }
					BeginEntityTransaction("Add Child Entity");
					Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
					child.AddComponent<EntityName>().name = "Child";
					Registry::SetParent(child.Id(), hitId, false);
					SelectSingleEntity(child.Id());
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				} });

				if (Registry::GetParent(hitId) != U32_MAX)
				{
					items.Push({ "Unparent to Root", "", [hitId]() {
						if (!Registry::IsAlive(hitId)) { return; }
						BeginEntityTransaction("Unparent Entity");
						Registry::RemoveParent(hitId, true);
						EndEntityTransaction();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
					} });
				}

				if (Registry::HasComponent<PrefabInstance>(hitId))
				{
					const AssetId pfId = Registry::GetComponent<PrefabInstance>(hitId).prefabId;
					items.Push({ "Edit Linked Prefab...", "", [pfId]() {
						if (pfId != InvalidAssetId) { OpenPrefabEditor(false, pfId); }
					} });
				}
			}

			items.Push(ContextMenuItem::Separator());
			items.Push({
				selCount > 1 ? String(FORMAT, "Delete (", selCount, ")") : String("Delete"),
				"Del",
				DeleteSelectedEntity,
				false, true, false
			});
		}
		else
		{
			const Vector2 spawnPos = worldMouse;
			if (activePrefabId != InvalidAssetId)
			{
				items.Push({ "Place Armed Prefab Here", "", [spawnPos]() {
					BeginEntityTransaction("Place Prefab");
					Entity placed = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
					if (placed.Valid())
					{
						SelectSingleEntity(placed.Id());
						EndEntityTransaction();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						lightPaletteDirty = true;
					}
					else { CancelEntityTransaction(); }
				} });
				items.Push({ "Clear Armed Prefab", "", []() {
					activePrefabId = InvalidAssetId;
					entityPaletteDirty = true;
				} });
				items.Push(ContextMenuItem::Separator());
			}

			items.Push({ "+ Empty Entity Here",    "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "NewEntity", 0); } });
			items.Push({ "+ Point Light Here",     "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "PointLight", 1); } });
			items.Push({ "+ Camera Here",          "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "Camera", 2); } });
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Select All Entities", "Ctrl+A", []() {
				Vector<U32> allEnts = GetWorldSceneEntities();
				selectedEntityIds.Clear();
				for (U32 id : allEnts) { selectedEntityIds.Push(id); }
				selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			} });
		}

		OpenContextMenu(screenMouse, Move(items));
		return;
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		UI::ClearFocus();
		const bool ctrl = Input::CtrlDown();
		const bool shift = Input::ShiftDown();

		if (hasSelection && hoveredGizmoAxis != GizmoAxis::None && !ctrl)
		{
			activeGizmoAxis = hoveredGizmoAxis;
			gizmoDragStartMouse = worldMouse;
			gizmoDragStartPivot = pivot;
			gizmoDragStartAngle = std::atan2(worldMouse.y - pivot.y, worldMouse.x - pivot.x);
			SnapshotSelectionTransforms();
			const char* txName = (gizmoMode == GizmoMode::Rotate) ? "Rotate Selection" : ((gizmoMode == GizmoMode::Scale) ? "Scale Selection" : "Move Selection");
			BeginEntityTransaction(txName);
			draggingEntity = true;
			return;
		}

		U32 hitId = PickEntityAt(worldMouse);
		if (hitId != U32_MAX)
		{
			if (ctrl)
			{
				ToggleEntitySelection(hitId);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				return;
			}
			if (shift)
			{
				AddEntityToSelection(hitId);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				return;
			}

			if (!IsEntitySelected(hitId))
			{
				SelectSingleEntity(hitId);
			}
			else
			{
				selectedEntityId = hitId;
			}

			activeGizmoAxis = GizmoAxis::XY;
			gizmoDragStartMouse = worldMouse;
			gizmoDragStartPivot = GetSelectionPivot();
			entityDragOffset = Registry::GetWorldTransform(hitId).position - worldMouse;
			SnapshotSelectionTransforms();
			BeginEntityTransaction(selectedEntityIds.Size() > 1 ? "Move Entities" : "Move Entity");
			draggingEntity = true;
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
		}
		else if (activePrefabId != InvalidAssetId)
		{
			Vector2 spawnPos = worldMouse;
			if (shift)
			{
				const F32 u = Tilemap::UnitSize();
				spawnPos = (Math::FloorF(spawnPos / u) + Vector2(0.5f)) * u;
			}
			BeginEntityTransaction("Place Prefab");
			Entity placed = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
			if (placed.Valid())
			{
				SelectSingleEntity(placed.Id());
				activeGizmoAxis = GizmoAxis::XY;
				gizmoDragStartMouse = spawnPos;
				gizmoDragStartPivot = spawnPos;
				entityDragOffset = { 0.0f, 0.0f };
				SnapshotSelectionTransforms();
				draggingEntity = true;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				lightPaletteDirty = true;
			}
			else
			{
				CancelEntityTransaction();
			}
		}
		else
		{
			marqueeSelecting = true;
			marqueeStartWorld = worldMouse;
			marqueeEndWorld = worldMouse;
			marqueeAdditive = (ctrl || shift);
			if (!marqueeAdditive && !selectedEntityIds.Empty())
			{
				selectedEntityIds.Clear();
				selectedEntityId = U32_MAX;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
		}
	}

	if (marqueeSelecting && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		marqueeEndWorld = worldMouse;
		return;
	}

	if (draggingEntity && Input::ButtonDown(ButtonCode::LeftMouse) && !gizmoInitialTransforms.Empty())
	{
		const F32 unitPx = Tilemap::UnitSize();
		const bool snap = Input::ShiftDown();

		if (gizmoMode == GizmoMode::Rotate && activeGizmoAxis == GizmoAxis::RotateRing)
		{
			const F32 curAngle = std::atan2(worldMouse.y - gizmoDragStartPivot.y, worldMouse.x - gizmoDragStartPivot.x);
			F32 deltaAngle = curAngle - gizmoDragStartAngle;
			if (snap)
			{
				constexpr F32 SnapStep = 15.0f * (3.14159265f / 180.0f);
				deltaAngle = std::round(deltaAngle / SnapStep) * SnapStep;
			}
			const F32 cs = std::cos(deltaAngle);
			const F32 sn = std::sin(deltaAngle);

			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				const Transform2D& initT = pair.second;
				const Vector2 rel = initT.position - gizmoDragStartPivot;
				const Vector2 rotRel{ rel.x * cs - rel.y * sn, rel.x * sn + rel.y * cs };
				Registry::SetWorldPosition(id, gizmoDragStartPivot + rotRel);
				Registry::SetWorldRotation(id, initT.rotation + deltaAngle);
			}
		}
		else if (gizmoMode == GizmoMode::Scale && activeGizmoAxis != GizmoAxis::None)
		{
			const F32 armLen = Math::Max(1.0f, 46.0f / Math::Max(0.15f, camZoom));
			const Vector2 d = worldMouse - gizmoDragStartMouse;
			F32 sx = 1.0f;
			F32 sy = 1.0f;
			if (activeGizmoAxis == GizmoAxis::X)
			{
				sx = Math::Max(0.05f, 1.0f + d.x / armLen);
			}
			else if (activeGizmoAxis == GizmoAxis::Y)
			{
				sy = Math::Max(0.05f, 1.0f + d.y / armLen);
			}
			else
			{
				const F32 u = Math::Max(0.05f, 1.0f + (d.x - d.y) * 0.5f / armLen);
				sx = u;
				sy = u;
			}
			if (snap)
			{
				sx = Math::Max(0.25f, std::round(sx * 4.0f) * 0.25f);
				sy = Math::Max(0.25f, std::round(sy * 4.0f) * 0.25f);
			}
			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				Registry::GetTransform(id).scale = { pair.second.scale.x * sx, pair.second.scale.y * sy };
			}
		}
		else
		{
			Vector2 delta = worldMouse - gizmoDragStartMouse;
			if (activeGizmoAxis == GizmoAxis::X) { delta.y = 0.0f; }
			else if (activeGizmoAxis == GizmoAxis::Y) { delta.x = 0.0f; }

			if (snap)
			{
				if (gizmoInitialTransforms.Size() == 1 && activeGizmoAxis == GizmoAxis::XY)
				{
					const Vector2 snapped = (Math::FloorF((gizmoInitialTransforms[0].second.position + delta) / unitPx) + Vector2(0.5f)) * unitPx;
					delta = snapped - gizmoInitialTransforms[0].second.position;
				}
				else
				{
					delta.x = std::round(delta.x / unitPx) * unitPx;
					delta.y = std::round(delta.y / unitPx) * unitPx;
				}
			}

			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				const Vector2 newPos = pair.second.position + delta;
				Registry::SetWorldPosition(id, newPos);

				if (Registry::HasComponent<PlayerController>(id))
				{
					bool spawnOverridden = Registry::HasComponent<PrefabInstance>(id) &&
						Registry::GetComponent<PrefabInstance>(id).IsFieldOverridden("PlayerController", "spawnPosition");
					if (!spawnOverridden)
					{
						Registry::GetComponent<PlayerController>(id).spawnPosition = newPos;
					}
				}
			}

			if (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId) && !UI::HasTextFocus())
			{
				const Vector2 localPos = Registry::GetTransform(selectedEntityId).position;
				if (entityPosXInput.Valid() && Registry::IsAlive(entityPosXInput.Id()))
				{
					UI::SetTextInputText(entityPosXInput, UI::FormatFloat(localPos.x, 1));
				}
				if (entityPosYInput.Valid() && Registry::IsAlive(entityPosYInput.Id()))
				{
					UI::SetTextInputText(entityPosYInput, UI::FormatFloat(localPos.y, 1));
				}
			}
		}
	}
}

void Editor::SubmitEditorEntityGizmos()
{
	if (SceneManager::CurrentState() != EngineState::Editor) { return; }

	F32 camZoom = 1.0f;
	if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
	{
		camZoom = Math::Max(0.1f, Registry::GetTransform(cameraEntity.Id()).scale.x);
	}

	const bool entityToolActive = (activeTool == EditorTool::Entity);
	auto SubmitQuad = EditorUI::SubmitWorldQuad;
	auto SubmitWireBox = EditorUI::SubmitWorldWireBox;
	auto SubmitLine = EditorUI::SubmitWorldLine;

	auto SubmitWireCircle = [&](const Vector2& center, F32 radius, U32 segs, F32 thick, const Vector4& color, U32 zIndex)
	{
		if (radius <= 0.25f) { return; }
		constexpr F32 TwoPi = 6.28318530718f;
		const F32 step = TwoPi / static_cast<F32>(segs);
		Vector2 prev{ center.x + radius, center.y };
		for (U32 s = 1; s <= segs; ++s)
		{
			const F32 a = step * static_cast<F32>(s);
			const Vector2 next{ center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
			SubmitLine(prev, next, thick, color, zIndex);
			prev = next;
		}
	};

	auto SubmitWireCapsule = [&](const Vector2& c, F32 r, F32 halfTotal, bool horizontal, F32 thick, const Vector4& color, U32 zIndex)
	{
		const F32 segHalf = Math::Max(0.0f, halfTotal - r);
		if (segHalf <= 0.01f)
		{
			SubmitWireCircle(c, r, 24, thick, color, zIndex);
			return;
		}
		constexpr U32 ArcSegs = 12;
		constexpr F32 Pi = 3.14159265f;
		if (horizontal)
		{
			const Vector2 pL{ c.x - segHalf, c.y };
			const Vector2 pR{ c.x + segHalf, c.y };
			SubmitLine({ pL.x, c.y - r }, { pR.x, c.y - r }, thick, color, zIndex);
			SubmitLine({ pL.x, c.y + r }, { pR.x, c.y + r }, thick, color, zIndex);
			for (U32 s = 0; s < ArcSegs; ++s)
			{
				const F32 a0 = (Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 a1 = (Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pL.x + std::cos(a0) * r, pL.y + std::sin(a0) * r }, { pL.x + std::cos(a1) * r, pL.y + std::sin(a1) * r }, thick, color, zIndex);
				const F32 b0 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 b1 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pR.x + std::cos(b0) * r, pR.y + std::sin(b0) * r }, { pR.x + std::cos(b1) * r, pR.y + std::sin(b1) * r }, thick, color, zIndex);
			}
		}
		else
		{
			const Vector2 pT{ c.x, c.y - segHalf };
			const Vector2 pB{ c.x, c.y + segHalf };
			SubmitLine({ c.x - r, pT.y }, { c.x - r, pB.y }, thick, color, zIndex);
			SubmitLine({ c.x + r, pT.y }, { c.x + r, pB.y }, thick, color, zIndex);
			for (U32 s = 0; s < ArcSegs; ++s)
			{
				const F32 a0 = Pi + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 a1 = Pi + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pT.x + std::cos(a0) * r, pT.y + std::sin(a0) * r }, { pT.x + std::cos(a1) * r, pT.y + std::sin(a1) * r }, thick, color, zIndex);
				const F32 b0 = (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 b1 = (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pB.x + std::cos(b0) * r, pB.y + std::sin(b0) * r }, { pB.x + std::cos(b1) * r, pB.y + std::sin(b1) * r }, thick, color, zIndex);
			}
		}
	};

	PruneDeadSelection();
	Vector<U32> gameEntities = GetWorldSceneEntities();
	const F32 lineThick = 2.0f / camZoom;
	const F32 unitPx = Tilemap::UnitSize();

	for (U32 id : gameEntities)
	{
		const Transform2D t = Registry::GetWorldTransform(id);
		const bool hasSprite = Registry::HasComponent<SpriteComponent>(id);
		const bool hasLight = Registry::HasComponent<PointLight>(id);
		const bool isPrefab = Registry::HasComponent<PrefabInstance>(id);
		const bool isSelected = entityToolActive && IsEntitySelected(id);

		if (!hasSprite && !hasLight)
		{
			const F32 sz = (isSelected ? 16.0f : 12.0f) / camZoom;
			const Vector4 fill = isPrefab
				? Vector4(0.28f, 0.62f, 0.96f, entityToolActive ? 0.92f : 0.60f)
				: Vector4(0.76f, 0.78f, 0.84f, entityToolActive ? 0.88f : 0.55f);
			SubmitQuad(t.position, { sz + 3.0f / camZoom, sz + 3.0f / camZoom }, 0.785398f, { 0.06f, 0.06f, 0.08f, 0.85f }, 8900);
			SubmitQuad(t.position, { sz, sz }, 0.785398f, fill, 8901);
		}

		// Always-visible subtle gizmos for ScenePortal, MovingPlatform, and SpotLight
		if (Registry::HasComponent<ScenePortal>(id))
		{
			const ScenePortal& portal = Registry::GetComponent<ScenePortal>(id);
			const Vector2 absScale = Math::Abs(t.scale);
			const Vector2 pCenter = t.position + portal.offset * t.scale * unitPx;
			const Vector2 pHalf = portal.halfExtents * absScale * unitPx;
			const F32 fillAlpha = isSelected ? 0.24f : (entityToolActive ? 0.14f : 0.08f);
			const F32 lineAlpha = isSelected ? 0.95f : (entityToolActive ? 0.72f : 0.42f);
			const Vector4 portalFill = portal.enabled
				? Vector4(0.18f, 0.86f, 0.92f, fillAlpha)
				: Vector4(0.55f, 0.55f, 0.60f, fillAlpha);
			const Vector4 portalLine = portal.enabled
				? Vector4(0.22f, 0.92f, 0.98f, lineAlpha)
				: Vector4(0.60f, 0.60f, 0.65f, lineAlpha);
			SubmitQuad(pCenter, pHalf * 2.0f, 0.0f, portalFill, 8890);
			SubmitWireBox(pCenter, pHalf, (isSelected ? 2.0f : 1.5f) / camZoom, portalLine, 9048);
		}

		if (Registry::HasComponent<MovingPlatform>(id))
		{
			const MovingPlatform& plat = Registry::GetComponent<MovingPlatform>(id);
			const Vector2 startPos = plat.initialized ? plat.originPosition : t.position;
			const Vector2 endPos = startPos + plat.moveOffset * unitPx;
			const F32 alpha = isSelected ? 0.95f : (entityToolActive ? 0.58f : 0.30f);
			const Vector4 pathCol = plat.oneWay
				? Vector4(0.98f, 0.78f, 0.24f, alpha)
				: Vector4(0.25f, 0.92f, 0.92f, alpha);
			SubmitLine(startPos, endPos, (isSelected ? 2.0f : 1.4f) / camZoom, pathCol, 9046);
			SubmitWireCircle(startPos, 4.0f / camZoom, 12, 1.5f / camZoom, pathCol, 9047);
			SubmitWireCircle(endPos, 4.5f / camZoom, 12, 1.5f / camZoom, pathCol, 9047);
			// Arrowhead at endPos
			const Vector2 dir = endPos - startPos;
			const F32 len = Math::Length(dir);
			if (len > 4.0f)
			{
				const Vector2 n = dir / len;
				const Vector2 perp{ -n.y, n.x };
				const F32 hs = 8.0f / camZoom;
				SubmitLine(endPos, endPos - n * hs + perp * (hs * 0.55f), 1.6f / camZoom, pathCol, 9047);
				SubmitLine(endPos, endPos - n * hs - perp * (hs * 0.55f), 1.6f / camZoom, pathCol, 9047);
			}
		}

		if (Registry::HasComponent<SpotLight>(id))
		{
			const SpotLight& sl = Registry::GetComponent<SpotLight>(id);
			const F32 alpha = isSelected ? 0.90f : (entityToolActive ? 0.40f : 0.20f);
			const Vector4 coneCol{ sl.color.x, sl.color.y, sl.color.z, alpha };
			constexpr F32 Deg2Rad = 3.14159265f / 180.0f;
			const F32 baseRad = t.rotation + sl.directionAngle * Deg2Rad;
			const F32 outerRad = Math::Clamp(sl.outerAngle, 2.0f, 90.0f) * Deg2Rad;
			const F32 r = Math::Max(8.0f, sl.radius);
			const Vector2 pL{ t.position.x + std::cos(baseRad - outerRad) * r, t.position.y + std::sin(baseRad - outerRad) * r };
			const Vector2 pR{ t.position.x + std::cos(baseRad + outerRad) * r, t.position.y + std::sin(baseRad + outerRad) * r };
			SubmitLine(t.position, pL, 1.5f / camZoom, coneCol, 9045);
			SubmitLine(t.position, pR, 1.5f / camZoom, coneCol, 9045);
			constexpr U32 ConeSegs = 12;
			Vector2 prev = pL;
			for (U32 s = 1; s <= ConeSegs; ++s)
			{
				const F32 a = (baseRad - outerRad) + (2.0f * outerRad) * (static_cast<F32>(s) / static_cast<F32>(ConeSegs));
				const Vector2 next{ t.position.x + std::cos(a) * r, t.position.y + std::sin(a) * r };
				SubmitLine(prev, next, 1.5f / camZoom, coneCol, 9045);
				prev = next;
			}
		}

		if (isSelected)
		{
			const Vector2 half = GetEntityVisualHalfExtents(id);
			const bool isPrimary = (id == selectedEntityId);
			const Vector4 boxCol = isPrefab
				? Vector4(0.35f, 0.72f, 1.0f, isPrimary ? 0.98f : 0.75f)
				: Vector4(EditorTheme::SelectionGold.r, EditorTheme::SelectionGold.g, EditorTheme::SelectionGold.b, isPrimary ? 0.98f : 0.75f);
			SubmitWireBox(t.position, half + Vector2(2.0f / camZoom), lineThick, boxCol, 9050);

			const Vector2 absScale = Math::Abs(t.scale);
			if (Registry::HasComponent<ColliderAABB>(id))
			{
				const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				SubmitWireBox(t.position + col.offset * t.scale * unitPx, col.halfExtents * absScale * unitPx, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<ColliderCircle>(id))
			{
				const ColliderCircle& col = Registry::GetComponent<ColliderCircle>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				const F32 r = Math::Max(1.0f, col.radius * Math::Max(absScale.x, absScale.y) * unitPx);
				SubmitWireCircle(t.position + col.offset * t.scale * unitPx, r, 24, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<ColliderCapsule>(id))
			{
				const ColliderCapsule& col = Registry::GetComponent<ColliderCapsule>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				const bool horiz = (col.direction == CapsuleDirection::Horizontal);
				const F32 r = Math::Max(1.0f, col.radius * (horiz ? absScale.y : absScale.x) * unitPx);
				const F32 halfTot = Math::Max(r, (col.height * 0.5f) * (horiz ? absScale.x : absScale.y) * unitPx);
				SubmitWireCapsule(t.position + col.offset * t.scale * unitPx, r, halfTot, horiz, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<Hurtbox>(id))
			{
				const Hurtbox& hb = Registry::GetComponent<Hurtbox>(id);
				SubmitWireBox(t.position + hb.offset * t.scale * unitPx, hb.halfExtents * absScale * unitPx, 1.5f / camZoom, { 0.25f, 0.82f, 0.96f, 0.80f }, 9052);
			}
			if (Registry::HasComponent<Hitbox>(id))
			{
				const Hitbox& hit = Registry::GetComponent<Hitbox>(id);
				SubmitWireBox(t.position + hit.offset * t.scale * unitPx, hit.halfExtents * absScale * unitPx, 1.5f / camZoom, { 0.96f, 0.30f, 0.30f, 0.80f }, 9053);
			}
			if (Registry::HasComponent<LightOccluder>(id))
			{
				const LightOccluder& occ = Registry::GetComponent<LightOccluder>(id);
				const Vector2 occC = t.position + occ.offset * t.scale * unitPx;
				const Vector2 occH = occ.halfExtents * absScale * unitPx;
				const Vector4 occCol = (occ.opacity < 0.99f)
					? Vector4(0.45f, 0.85f, 1.0f, 0.85f)
					: Vector4(0.95f, 0.42f, 0.85f, 0.90f);
				if (occ.shape == LightOccluderShape::Circle) { SubmitWireCircle(occC, Math::Max(occH.x, occH.y), 20, 1.5f / camZoom, occCol, 9054); }
				else { SubmitWireBox(occC, occH, 1.5f / camZoom, occCol, 9054); }
			}
			if (Registry::HasComponent<Camera>(id))
			{
				const Camera& cam = Registry::GetComponent<Camera>(id);
				const F32 z = Math::Max(0.05f, cam.zoom);
				const Vector2 viewHalf = Vector2(static_cast<F32>(Renderer::TargetRenderWidth), static_cast<F32>(Renderer::TargetRenderHeight)) * (0.5f / z);
				SubmitWireBox(t.position, viewHalf, 1.8f / camZoom, { 0.95f, 0.95f, 0.98f, 0.85f }, 9055);
				if (cam.clampToBounds)
				{
					const Vector2 bCenter = (cam.boundsMin + cam.boundsMax) * 0.5f;
					const Vector2 bHalf = Math::Abs(cam.boundsMax - cam.boundsMin) * 0.5f;
					SubmitWireBox(bCenter, bHalf, 1.5f / camZoom, { 0.95f, 0.62f, 0.22f, 0.65f }, 9054);
				}
			}
			if (Registry::HasComponent<DirectionalLight>(id))
			{
				const DirectionalLight& dl = Registry::GetComponent<DirectionalLight>(id);
				constexpr F32 Deg2Rad = 3.14159265f / 180.0f;
				const F32 rad = dl.directionAngle * Deg2Rad;
				const Vector2 dir{ std::cos(rad), std::sin(rad) };
				const Vector2 perp{ -dir.y, dir.x };
				const Vector4 col{ dl.color.x, dl.color.y, dl.color.z, 0.92f };
				const F32 len = 36.0f / camZoom;
				const F32 sp = 10.0f / camZoom;
				for (I32 k = -1; k <= 1; ++k)
				{
					const Vector2 a = t.position + perp * (sp * static_cast<F32>(k)) - dir * (len * 0.35f);
					const Vector2 b = a + dir * len;
					SubmitLine(a, b, 1.6f / camZoom, col, 9055);
					SubmitLine(b, b - dir * (6.0f / camZoom) + perp * (3.5f / camZoom), 1.6f / camZoom, col, 9055);
					SubmitLine(b, b - dir * (6.0f / camZoom) - perp * (3.5f / camZoom), 1.6f / camZoom, col, 9055);
				}
			}
			if (Registry::HasComponent<AudioEmitter>(id))
			{
				const AudioEmitter& ae = Registry::GetComponent<AudioEmitter>(id);
				if (ae.spatial)
				{
					SubmitWireCircle(t.position, ae.minDistance, 24, 1.4f / camZoom, { 0.35f, 0.88f, 0.96f, 0.85f }, 9054);
					SubmitWireCircle(t.position, ae.maxDistance, 32, 1.2f / camZoom, { 0.35f, 0.88f, 0.96f, 0.42f }, 9054);
				}
			}
		}
	}

	// Interactive Move / Rotate / Scale Gizmo at selection centroid
	if (entityToolActive && !selectedEntityIds.Empty())
	{
		const Vector2 pivot = GetSelectionPivot();
		const F32 armLen = 46.0f / camZoom;
		const F32 thick = 2.6f / camZoom;
		const GizmoAxis hi = (activeGizmoAxis != GizmoAxis::None) ? activeGizmoAxis : hoveredGizmoAxis;

		const Vector4 colX = (hi == GizmoAxis::X) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.95f, 0.28f, 0.28f, 0.96f);
		const Vector4 colY = (hi == GizmoAxis::Y) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.28f, 0.92f, 0.42f, 0.96f);
		const Vector4 colC = (hi == GizmoAxis::XY) ? Vector4(1.0f, 0.98f, 0.72f, 1.0f) : Vector4(0.98f, 0.82f, 0.26f, 0.95f);

		if (gizmoMode == GizmoMode::Move)
		{
			const Vector2 tipX{ pivot.x + armLen, pivot.y };
			const Vector2 tipY{ pivot.x, pivot.y + armLen };
			const F32 hs = 8.0f / camZoom;
			SubmitLine(pivot, tipX, thick, colX, 9100);
			SubmitLine(tipX, { tipX.x - hs, tipX.y - hs * 0.55f }, thick, colX, 9100);
			SubmitLine(tipX, { tipX.x - hs, tipX.y + hs * 0.55f }, thick, colX, 9100);

			SubmitLine(pivot, tipY, thick, colY, 9100);
			SubmitLine(tipY, { tipY.x - hs * 0.55f, tipY.y - hs }, thick, colY, 9100);
			SubmitLine(tipY, { tipY.x + hs * 0.55f, tipY.y - hs }, thick, colY, 9100);

			SubmitQuad(pivot, { 11.0f / camZoom, 11.0f / camZoom }, 0.0f, colC, 9102);
		}
		else if (gizmoMode == GizmoMode::Rotate)
		{
			const F32 ringR = 42.0f / camZoom;
			const Vector4 ringCol = (hi == GizmoAxis::RotateRing) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.28f, 0.86f, 0.98f, 0.95f);
			SubmitWireCircle(pivot, ringR, 36, thick, ringCol, 9100);
			const F32 angle = (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
				? Registry::GetWorldTransform(selectedEntityId).rotation
				: 0.0f;
			const Vector2 handlePt{ pivot.x + std::cos(angle) * ringR, pivot.y + std::sin(angle) * ringR };
			SubmitLine(pivot, handlePt, 1.8f / camZoom, ringCol, 9101);
			SubmitQuad(handlePt, { 9.0f / camZoom, 9.0f / camZoom }, 0.785398f, ringCol, 9102);
			SubmitQuad(pivot, { 6.0f / camZoom, 6.0f / camZoom }, 0.0f, colC, 9102);
		}
		else if (gizmoMode == GizmoMode::Scale)
		{
			const Vector2 tipX{ pivot.x + armLen, pivot.y };
			const Vector2 tipY{ pivot.x, pivot.y + armLen };
			const F32 tipSz = 9.0f / camZoom;
			SubmitLine(pivot, tipX, thick, colX, 9100);
			SubmitQuad(tipX, { tipSz, tipSz }, 0.0f, colX, 9101);

			SubmitLine(pivot, tipY, thick, colY, 9100);
			SubmitQuad(tipY, { tipSz, tipSz }, 0.0f, colY, 9101);

			SubmitQuad(pivot, { 11.0f / camZoom, 11.0f / camZoom }, 0.0f, colC, 9102);
		}
	}

	// Marquee selection box overlay
	if (marqueeSelecting)
	{
		const Vector2 mCenter = (marqueeStartWorld + marqueeEndWorld) * 0.5f;
		const Vector2 mHalf = Math::Abs(marqueeEndWorld - marqueeStartWorld) * 0.5f;
		if (mHalf.x > 1.0f || mHalf.y > 1.0f)
		{
			SubmitQuad(mCenter, mHalf * 2.0f, 0.0f, { 0.24f, 0.56f, 0.96f, 0.18f }, 9120);
			SubmitWireBox(mCenter, mHalf, 1.6f / camZoom, { 0.36f, 0.74f, 1.0f, 0.95f }, 9121);
		}
	}
}

void Editor::RebuildEntityPalette()
{
	entityPaletteDirty = false;
	hierarchyWindowDirty = true;
	entityPosXInput = {};
	entityPosYInput = {};
	ClearAssetDropTargets();

	if (!entityPaletteScroll.content.Valid() || !prefabListScroll.content.Valid()) { return; }

	EditorUI::SaveScrollOffset(entityPaletteScroll.viewport, savedEntityPaletteScrollY);
	EditorUI::SaveScrollOffset(prefabListScroll.viewport, savedPrefabTabScrollY);

	UI::DestroyChildren(entityPaletteScroll.content);
	UI::DestroyChildren(prefabListScroll.content);

	if (selectedEntityId != U32_MAX &&
		(!Registry::IsAlive(selectedEntityId) ||
			Registry::HasComponent<UIRect>(selectedEntityId) ||
			Registry::HasComponent<NoSerialization>(selectedEntityId)))
	{
		selectedEntityId = U32_MAX;
		draggingEntity = false;
	}
	if (activePrefabId != InvalidAssetId && !PrefabManager::Get(activePrefabId))
	{
		activePrefabId = InvalidAssetId;
	}

	constexpr F32 SidePad = 10.0f;
	const F32 panelW = (lastPaletteWidth > 40.0f) ? lastPaletteWidth : 240.0f;
	const F32 usableW = Math::Max(130.0f, panelW - SidePad * 2.0f - 10.0f);
	const F32 halfW = (usableW - 6.0f) * 0.5f;

	// ---- PREFABS TAB ----
	{
		F32 py = 6.0f;
		Vector<std::shared_ptr<Prefab>> prefabs = PrefabManager::GetAllLoaded();
		std::sort(prefabs.begin(), prefabs.end(), [](const std::shared_ptr<Prefab>& a, const std::shared_ptr<Prefab>& b) {
			return a->name < b->name;
		});

		String pfHdr(FORMAT, "PREFABS (", prefabs.Size(), ")");
		UI::CreateText({ { SidePad, py }, { usableW, 18_px } }, pfHdr, 12_px, false, false, EditorTheme::TextMuted, prefabListScroll.content).AddComponent<UIIgnoreHitTest>();
		py += 20.0f;

		prefabRowEntities.Clear();
		if (prefabs.Empty())
		{
			Entity emptyPf = UI::CreateText(
				{ { SidePad, py }, { usableW, 40_px } },
				"No prefabs yet. Click '+ New' above to create a reusable prefab.",
				11_px, true, false, EditorTheme::TextMuted, prefabListScroll.content
			);
			emptyPf.AddComponent<UIIgnoreHitTest>();
			py += 44.0f;
		}
		else
		{
			for (U32 i = 0; i < static_cast<U32>(prefabs.Size()); ++i)
			{
				const std::shared_ptr<Prefab>& pf = prefabs[i];
				const bool isBrush = (pf->id == activePrefabId);

				const AssetId pfId = pf->id;
				Button row = UI::CreateButton(
					{ { SidePad, py }, { usableW, 30_px } },
					"",
					[pfId]() {
						activePrefabId = (activePrefabId == pfId) ? InvalidAssetId : pfId;
						entityPaletteDirty = true;
					},
					isBrush ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt, prefabListScroll.content, true, true
				);
				UI::SetBorder(row.entity, isBrush ? 1.5f : 1.0f, isBrush ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle, 4.0f);
				prefabRowEntities.Push({ pf->id, row.entity });

				Entity icon = UI::CreatePanel({ { 5_px, 5_px }, { 20_px, 20_px } }, EditorTheme::PrefabBlue, row.entity);
				UI::SetBorder(icon, 1.0f, EditorTheme::BorderSubtle, 3.0f);
				if (const PrefabComponentData* sp = pf->FindComponent("SpriteComponent"))
				{
					Color tint{ 1.0f, 1.0f, 1.0f, 1.0f };
					if (const String* cStr = sp->fields.Get("color"))
					{
						SpriteComponent tmp{};
						if (const ComponentMeta* sm = ComponentReflection::FindByName("SpriteComponent"))
						{
							if (const FieldDesc* cf = sm->FindField("color"))
							{
								ComponentReflection::TextToField(&tmp, *cf, *cStr);
								tint = { tmp.color.x, tmp.color.y, tmp.color.z, tmp.color.w };
							}
						}
					}
					Registry::GetComponent<UIPanel>(icon.Id()).color = tint;
					if (const String* tStr = sp->fields.Get("textureId"); tStr && !tStr->Empty())
					{
						AssetId texId = HashAssetKey(tStr->View());
						if (AssetRegistry::Exists(texId))
						{
							Resources::Load<Texture>(texId);
							Registry::GetComponent<UIPanel>(icon.Id()).SetTexture(texId);
						}
					}
				}
				else if (pf->FindComponent("PointLight"))
				{
					Registry::GetComponent<UIPanel>(icon.Id()).color = { 1.0f, 0.85f, 0.45f, 1.0f };
				}
				icon.AddComponent<UIIgnoreHitTest>();

				Entity lbl = UI::CreateText({ { 30_px, 0_px }, { Math::Max(40.0f, usableW - 38.0f), 30_px } }, pf->name, 12_px, false, true, EditorTheme::TextPrimary, row.entity);
				lbl.GetComponent<UIText>().verticalCenter = true;
				lbl.AddComponent<UIIgnoreHitTest>();

				py += 34.0f;
			}
		}

		UI::CreateButton(
			{ { SidePad, py }, { halfW, 26_px } },
			activePrefabId != InvalidAssetId ? "Place Center" : "+ Empty Entity",
			[]() {
			Vector2 spawnPos{ 128.0f, 128.0f };
			if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
			{
				const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
				F32 zoom = Math::Max(0.1f, camT.scale.x);
				spawnPos = camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
			}
			Entity created{};
			if (activePrefabId != InvalidAssetId)
			{
				created = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
			}
			else
			{
				created = Registry::CreateEntity(spawnPos, { 1.0f, 1.0f }, 0.0f);
				created.AddComponent<EntityName>().name = "NewEntity";
			}
			if (created.Valid())
			{
				SelectSingleEntity(created.Id());
				UI::SetActiveTab(entityTabBar.root, 0, false);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				lightPaletteDirty = true;
			}
		},
			EditorTheme::PlayActive,
			prefabListScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { SidePad + halfW + 6.0f, py }, { halfW, 26_px } },
			activePrefabId != InvalidAssetId ? "Clear Brush" : "+ New Prefab",
			[]() {
			if (activePrefabId != InvalidAssetId)
			{
				activePrefabId = InvalidAssetId;
				entityPaletteDirty = true;
			}
			else
			{
				OpenPrefabEditor(true);
			}
		},
			EditorTheme::ButtonIdle,
			prefabListScroll.content,
			true,
			true
		);
		py += 32.0f;

		Entity hintTxt = UI::CreateText(
			{ { SidePad, py }, { usableW, 30_px } },
			"LMB: Select / Drag / Place  |  Shift: Snap\nCtrl+D: Duplicate  |  RMB / Del: Delete",
			10_px, true, false, EditorTheme::TextMuted, prefabListScroll.content
		);
		hintTxt.AddComponent<UIIgnoreHitTest>();
		py += 34.0f;

		UI::CreateContainer({ { SidePad, py }, { usableW, 10_px } }, prefabListScroll.content).AddComponent<UIIgnoreHitTest>();
		UI::MarkNoSerialization(prefabListScroll.content, true);

		EditorUI::RestoreScrollOffset(prefabListScroll.viewport, savedPrefabTabScrollY);
	}

	// ---- INSPECTOR TAB ----
	PruneDeadSelection();
	F32 y = 6.0f;

	// Gizmo Mode Bar (Move / Rotate / Scale)
	{
		const F32 gGap = 4.0f;
		const F32 gW = (usableW - gGap * 2.0f) / 3.0f;
		UI::CreateButton({ { SidePad, y }, { gW, 22_px } }, "Move (W)", []() { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; }, gizmoMode == GizmoMode::Move ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle, entityPaletteScroll.content, true, true);

		UI::CreateButton({ { SidePad + (gW + gGap), y }, { gW, 22_px } }, "Rot (E)", []() { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; }, gizmoMode == GizmoMode::Rotate ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle, entityPaletteScroll.content, true, true);

		UI::CreateButton({ { SidePad + (gW + gGap) * 2.0f, y }, { gW, 22_px } }, "Scale (R)", []() { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; }, gizmoMode == GizmoMode::Scale ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle, entityPaletteScroll.content, true, true);
		y += 28.0f;
	}

	if (selectedEntityIds.Size() > 1)
	{
		Entity multiBanner = UI::CreatePanel({ { SidePad, y }, { usableW, 56_px } }, EditorTheme::SurfaceAlt, entityPaletteScroll.content);
		UI::SetBorder(multiBanner, 1.0f, EditorTheme::SelectionGold, 4.0f);

		Entity multiLbl = UI::CreateText(
			{ { 8_px, 4_px }, { usableW - 16.0f, 18_px } },
			String(FORMAT, selectedEntityIds.Size(), " Entities Selected (Right-Click for actions)"),
			11_px, false, true, EditorTheme::SelectionGold, multiBanner
		);
		multiLbl.AddComponent<UIIgnoreHitTest>();

		const F32 aGap = 4.0f;
		const F32 aW = (usableW - 16.0f - aGap * 5.0f) / 6.0f;
		const char* alignLabels[6] = { "L", "CX", "R", "T", "CY", "B" };
		for (U32 ai = 0; ai < 6; ++ai)
		{
			UI::CreateButton(
				{ { 8.0f + (aW + aGap) * (F32)ai, 26_px }, { aW, 22_px } },
				alignLabels[ai],
				[ai]() {
				PruneDeadSelection();
				if (selectedEntityIds.Size() < 2) { return; }
				F32 minX = 1e18f, maxX = -1e18f, minY = 1e18f, maxY = -1e18f;
				for (U32 id : selectedEntityIds)
				{
					const Vector2 p = Registry::GetWorldTransform(id).position;
					minX = Math::Min(minX, p.x); maxX = Math::Max(maxX, p.x);
					minY = Math::Min(minY, p.y); maxY = Math::Max(maxY, p.y);
				}
				BeginEntityTransaction("Align Entities");
				for (U32 id : selectedEntityIds)
				{
					Vector2 p = Registry::GetWorldTransform(id).position;
					if (ai == 0)      { p.x = minX; }
					else if (ai == 1) { p.x = (minX + maxX) * 0.5f; }
					else if (ai == 2) { p.x = maxX; }
					else if (ai == 3) { p.y = minY; }
					else if (ai == 4) { p.y = (minY + maxY) * 0.5f; }
					else if (ai == 5) { p.y = maxY; }
					Registry::SetWorldPosition(id, p);
				}
				EndEntityTransaction();
				entityPaletteDirty = true;
			},
				EditorTheme::ButtonIdle,
				multiBanner,
				true,
				true
			);
		}

		y += 62.0f;
	}

	if (selectedEntityId == U32_MAX || !Registry::IsAlive(selectedEntityId))
	{
		Entity emptyTxt = UI::CreateText(
			{ { SidePad, y + 6.0f }, { usableW, 48_px } },
			"No entity selected.\nSelect in Hierarchy, click, or drag a box in the viewport.",
			11_px, true, false, EditorTheme::TextMuted, entityPaletteScroll.content
		);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		UI::MarkNoSerialization(entityPaletteScroll.content, true);
		return;
	}

	if (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		const U32 selId = selectedEntityId;

		Entity secHdr = UI::CreateText({ { SidePad, y }, { Math::Max(60.0f, usableW - 134.0f), 22_px } }, String(FORMAT, "INSPECTOR  #", selId), 11.5_px, false, false, EditorTheme::TextMuted, entityPaletteScroll.content);
		secHdr.GetComponent<UIText>().verticalCenter = true;
		secHdr.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton({ { SidePad + usableW - 130.0f, y }, { 46_px, 22_px } }, "Focus", [selId]() {
			if (!Registry::IsAlive(selId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
			Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			camT.position = Registry::GetWorldTransform(selId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		}, EditorTheme::ButtonIdle, entityPaletteScroll.content, true, true);

		UI::CreateButton({ { SidePad + usableW - 80.0f, y }, { 38_px, 22_px } }, "Dup", []() {
			DuplicateSelectedEntity();
		}, EditorTheme::ButtonIdle, entityPaletteScroll.content, true, true);

		UI::CreateButton({ { SidePad + usableW - 38.0f, y }, { 38_px, 22_px } }, "Del", []() {
			DeleteSelectedEntity();
		}, EditorTheme::DangerBg, entityPaletteScroll.content, true, true);
		y += 26.0f;

		Entity nameIn = UI::CreateTextInput({ { SidePad, y }, { usableW, 28_px } }, [selId](const String& txt) {
			if (!Registry::IsAlive(selId)) { return; }
			BeginEntityTransaction("Rename Entity", String(FORMAT, "Name_", selId));
			Registry::AddComponent<EntityName>(selId).name = txt;
			EndEntityTransaction();
			hierarchyWindowDirty = true;
		}, {}, entityPaletteScroll.content, true);
		UI::SetTextInputText(nameIn, GetEntityDisplayName(selId), "Entity name...");
		y += 32.0f;

		// Hierarchy Parent / Child controls
		{
			const U32 curParent = Registry::GetParent(selId);
			String parentLbl = (curParent != U32_MAX) ? ("Parent: " + GetEntityDisplayName(curParent)) : String("Parent: (Root)");

			UI::CreateCyclePicker(
				{ { SidePad, y }, { usableW - 58.0f, 24_px } },
				parentLbl, "EntEd_ParPrev", "EntEd_ParNext",
				[selId]() {
					Vector<U32> candidates;
					candidates.Push(U32_MAX);
					for (U32 cid : GetWorldSceneEntities())
					{
						if (cid != selId && !Registry::IsDescendantOf(cid, selId)) { candidates.Push(cid); }
					}
					U32 cur = Registry::GetParent(selId);
					I32 idx = 0;
					for (I32 i = 0; i < static_cast<I32>(candidates.Size()); ++i) { if (candidates[i] == cur) { idx = i; break; } }
					I32 prev = (idx - 1 + static_cast<I32>(candidates.Size())) % static_cast<I32>(candidates.Size());
					BeginEntityTransaction("Reparent Entity");
					Registry::SetParent(selId, candidates[prev], true);
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				},
				[selId]() {
					Vector<U32> candidates;
					candidates.Push(U32_MAX);
					for (U32 cid : GetWorldSceneEntities())
					{
						if (cid != selId && !Registry::IsDescendantOf(cid, selId)) { candidates.Push(cid); }
					}
					U32 cur = Registry::GetParent(selId);
					I32 idx = 0;
					for (I32 i = 0; i < static_cast<I32>(candidates.Size()); ++i) { if (candidates[i] == cur) { idx = i; break; } }
					I32 next = (idx + 1) % static_cast<I32>(candidates.Size());
					BeginEntityTransaction("Reparent Entity");
					Registry::SetParent(selId, candidates[next], true);
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				},
				entityPaletteScroll.content, true
			);

			UI::CreateButton(
				{ { SidePad + usableW - 54.0f, y }, { 54_px, 24_px } },
				"+Child",
				[selId]() {
				if (!Registry::IsAlive(selId)) { return; }
				BeginEntityTransaction("Create Child Entity");
				Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
				child.AddComponent<EntityName>().name = "Child";
				Registry::SetParent(child.Id(), selId, false);
				SelectSingleEntity(child.Id());
				EndEntityTransaction();
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			},
				EditorTheme::PlayActive,
				entityPaletteScroll.content,
				true,
				true
			);
			y += 28.0f;
		}

		const bool isLinkedPrefab = Registry::HasComponent<PrefabInstance>(selId);
		const PrefabInstance* prefabInstPtr = isLinkedPrefab ? &Registry::GetComponent<PrefabInstance>(selId) : nullptr;

		if (isLinkedPrefab)
		{
			const AssetId linkedId = prefabInstPtr->prefabId;
			std::shared_ptr<Prefab> linkedPf = PrefabManager::Get(linkedId);
			String pfLabel = linkedPf ? ("Prefab: " + linkedPf->name) : String("Prefab: (Missing)");
			if (prefabInstPtr->HasAnyOverrides())
			{
				pfLabel += " *";
			}

			Entity banner = UI::CreatePanel({ { SidePad, y }, { usableW, 56_px } }, EditorTheme::PrefabBanner, entityPaletteScroll.content);
			UI::SetBorder(banner, 1.0f, EditorTheme::PrefabBlue, 4.0f);

			Entity pfLbl = UI::CreateText({ { 8_px, 4_px }, { usableW - 16.0f, 18_px } }, pfLabel, 11_px, false, true, EditorTheme::AccentBlue, banner);
			pfLbl.AddComponent<UIIgnoreHitTest>();

			const F32 bGap = 4.0f;
			const F32 bW = (usableW - 16.0f - bGap * 3.0f) * 0.25f;

			UI::CreateButton(
				{ { 8_px, 26_px }, { bW, 24_px } },
				"Edit",
				[linkedId]() {
				if (linkedId != InvalidAssetId) { OpenPrefabEditor(false, linkedId); }
			},
				EditorTheme::ButtonActive,
				banner,
				true,
				true
			);

			UI::CreateButton(
				{ { 8.0f + (bW + bGap), 26_px }, { bW, 24_px } },
				"Apply",
				[selId]() {
				if (PrefabManager::ApplyInstanceToPrefab(selId))
				{
					SetStatusToast("Applied overrides to prefab and synced instances.");
					entityPaletteDirty = true;
				}
			},
				EditorTheme::PlayActive,
				banner,
				true,
				true
			);

			UI::CreateButton(
				{ { 8.0f + (bW + bGap) * 2.0f, 26_px }, { bW, 24_px } },
				"Revert",
				[selId]() {
				if (PrefabManager::RevertInstanceToPrefab(selId))
				{
					SetStatusToast("Reverted instance to prefab defaults.");
					entityPaletteDirty = true;
				}
			},
				EditorTheme::ButtonIdle,
				banner,
				true,
				true
			);

			UI::CreateButton(
				{ { 8.0f + (bW + bGap) * 3.0f, 26_px }, { bW, 24_px } },
				"Unpack",
				[selId]() {
				PrefabManager::UnpackInstance(selId);
				SetStatusToast("Unpacked prefab instance.");
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			},
				{ 0.36f, 0.22f, 0.24f, 1.0f },
				banner,
				true,
				true
			);

			y += 62.0f;
		}
		else
		{
			UI::CreateButton(
				{ { SidePad, y }, { usableW, 26_px } },
				"Save Entity as Prefab",
				[selId]() {
				if (!Registry::IsAlive(selId)) { return; }
				String pfName = GetEntityDisplayName(selId);
				if (!EditorUI::IsValidFileName(pfName)) { pfName = "NewPrefab"; }
				String path = "assets://prefabs/" + pfName + ".nhprefab";
				if (PrefabManager::CreatePrefabFromEntity(selId, pfName, path, true))
				{
					activePrefabId = AssetRegistry::GetIdFromPath(path);
					SetStatusToast("Saved prefab '" + pfName + "'.");
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				}
				else
				{
					SetStatusToast("Failed to save prefab.", true);
				}
			},
				EditorTheme::ButtonActive,
				entityPaletteScroll.content,
				true,
				true
			);
			y += 32.0f;
		}

		// ---- TRANSFORM (Collapsible Card) ----
		{
			const String transKey = "__Transform";
			const bool isCollapsed = collapsedInspectorSections.Contains(transKey);
			CollapsibleSectionEntities transSec = UI::CreateCollapsibleSection(
				{ { SidePad, y }, { usableW, 26_px } },
				"Transform",
				[transKey](bool collapsed) {
					if (collapsed) { collapsedInspectorSections.Insert(transKey); }
					else { collapsedInspectorSections.Remove(transKey); }
					entityPaletteDirty = true;
				},
				entityPaletteScroll.content,
				isCollapsed,
				false,
				{ 0.30f, 0.58f, 0.90f, 1.0f },
				true
			);

			UI::CreateButton({ { usableW - 24.0f, 3_px }, { 20_px, 20_px } }, "R", [selId]() {
				if (!Registry::IsAlive(selId)) { return; }
				BeginEntityTransaction("Reset Transform");
				Transform2D& t = Registry::GetTransform(selId);
				t.position = { 0.0f, 0.0f };
				t.scale = { 1.0f, 1.0f };
				t.rotation = 0.0f;
				EndEntityTransaction();
				entityPaletteDirty = true;
			}, EditorTheme::ButtonIdle, transSec.header, true, true);

			if (!isCollapsed)
			{
				Transform2D& selTrans = Registry::GetTransform(selId);
				const bool scaleOverridden = prefabInstPtr && prefabInstPtr->IsFieldOverridden("Transform2D", "scale");
				constexpr F32 InnerPad = 8.0f;
				const F32 innerW = Math::Max(80.0f, usableW - InnerPad * 2.0f);
				const F32 innerHalfW = (innerW - 6.0f) * 0.5f;
				F32 by = 6.0f;

				UI::CreateText({ { InnerPad, by }, { innerHalfW, 14_px } }, "Pos X", 10_px, false, false, EditorTheme::TextMuted, transSec.body).AddComponent<UIIgnoreHitTest>();
				UI::CreateText({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 14_px } }, "Pos Y", 10_px, false, false, EditorTheme::TextMuted, transSec.body).AddComponent<UIIgnoreHitTest>();
				by += 15.0f;

				entityPosXInput = UI::CreateFloatInput({ { InnerPad, by }, { innerHalfW, 24_px } }, selTrans.position.x, 1, "EntEd_PosX", [selId](F32 v) {
					if (Registry::IsAlive(selId))
					{
						BeginEntityTransaction("Edit Position X", String(FORMAT, "PosX_", selId));
						Registry::GetTransform(selId).position.x = v;
						EndEntityTransaction();
					}
				}, transSec.body, "X", 1.0f, true);

				entityPosYInput = UI::CreateFloatInput({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 24_px } }, selTrans.position.y, 1, "EntEd_PosY", [selId](F32 v) {
					if (Registry::IsAlive(selId))
					{
						BeginEntityTransaction("Edit Position Y", String(FORMAT, "PosY_", selId));
						Registry::GetTransform(selId).position.y = v;
						EndEntityTransaction();
					}
				}, transSec.body, "Y", 1.0f, true);
				by += 28.0f;

				const Color scaleLblCol = scaleOverridden ? EditorTheme::AccentBlue : EditorTheme::TextMuted;
				UI::CreateText({ { InnerPad, by }, { innerHalfW, 14_px } }, "Scale X", 10_px, false, false, scaleLblCol, transSec.body).AddComponent<UIIgnoreHitTest>();
				UI::CreateText({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW - (scaleOverridden ? 22.0f : 0.0f), 14_px } }, "Scale Y", 10_px, false, false, scaleLblCol, transSec.body).AddComponent<UIIgnoreHitTest>();
				if (scaleOverridden)
				{
					UI::CreateButton(
						{ { InnerPad + innerW - 20.0f, by - 2.0f }, { 20_px, 16_px } },
						"R",
						[selId]() {
						BeginEntityTransaction("Revert Scale");
						PrefabManager::RevertFieldToPrefab(selId, "Transform2D", "scale");
						EndEntityTransaction();
						entityPaletteDirty = true;
					},
						{ 0.18f, 0.32f, 0.48f, 1.0f },
						transSec.body,
						true,
						true
					);
				}
				by += 15.0f;

				UI::CreateFloatInput({ { InnerPad, by }, { innerHalfW, 24_px } }, selTrans.scale.x, 1, "EntEd_ScaleX", [selId](F32 v) {
					if (Registry::IsAlive(selId))
					{
						BeginEntityTransaction("Edit Scale X", String(FORMAT, "ScaleX_", selId));
						Registry::GetTransform(selId).scale.x = v;
						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden("Transform2D", "scale");
						}
						EndEntityTransaction();
					}
				}, transSec.body, "W", 0.05f, true);

				UI::CreateFloatInput({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 24_px } }, selTrans.scale.y, 1, "EntEd_ScaleY", [selId](F32 v) {
					if (Registry::IsAlive(selId))
					{
						BeginEntityTransaction("Edit Scale Y", String(FORMAT, "ScaleY_", selId));
						Registry::GetTransform(selId).scale.y = v;
						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden("Transform2D", "scale");
						}
						EndEntityTransaction();
					}
				}, transSec.body, "H", 0.05f, true);
				by += 28.0f;

				Entity rotLbl = UI::CreateText({ { InnerPad, by }, { 84_px, 24_px } }, "Rotation (deg)", 11_px, false, false, EditorTheme::TextMuted, transSec.body);
				rotLbl.GetComponent<UIText>().verticalCenter = true;
				rotLbl.AddComponent<UIIgnoreHitTest>();

				UI::CreateFloatInput({ { InnerPad + 88.0f, by }, { Math::Max(40.0f, innerW - 88.0f), 24_px } }, (F32)(selTrans.rotation * RadToDeg), 1, "EntEd_Rot", [selId](F32 deg) {
					if (Registry::IsAlive(selId))
					{
						BeginEntityTransaction("Edit Rotation", String(FORMAT, "Rot_", selId));
						Registry::GetTransform(selId).rotation = (F32)(deg * DegToRad);
						EndEntityTransaction();
					}
				}, transSec.body, "", 1.0f, true);
				by += 30.0f;

				Registry::GetComponent<UIRect>(transSec.body.Id()).size.y = UIValue(by);
				y += 26.0f + by + 8.0f;
			}
			else
			{
				y += 26.0f + 8.0f;
			}
		}

		// ---- COMPONENTS (Collapsible Cards with Category Accent Headers) ----
		const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
		for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
		{
			const ComponentMeta& meta = allMetas[mi];
			if (!meta.editableInInspector || !meta.has || !meta.has(selId)) { continue; }

			const bool isAddedOverride = prefabInstPtr && prefabInstPtr->IsComponentAdded(meta.name);
			const bool isCollapsed = collapsedInspectorSections.Contains(meta.name);
			const Color accent = CategoryAccentColor(meta.category, isAddedOverride);
			String compTitle = isAddedOverride ? (meta.displayName + " (+)") : meta.displayName;
			String compNameCopy = meta.name;

			CollapsibleSectionEntities compSec = UI::CreateCollapsibleSection(
				{ { SidePad, y }, { usableW, 26_px } },
				compTitle,
				[compNameCopy](bool collapsed) {
					if (collapsed) { collapsedInspectorSections.Insert(compNameCopy); }
					else { collapsedInspectorSections.Remove(compNameCopy); }
					entityPaletteDirty = true;
				},
				entityPaletteScroll.content,
				isCollapsed,
				false,
				accent,
				true
			);

			String reqBlocker;
			const bool canRemove = ComponentReflection::CanRemove(selId, meta.typeHash, &reqBlocker);
			const F32 removeBtnW = canRemove ? 20.0f : 32.0f;
			if (!meta.fields.Empty() && meta.createDefault && meta.destroyInstance && meta.getRaw)
			{
				UI::CreateButton({ { usableW - removeBtnW - 28.0f, 3_px }, { 20_px, 20_px } }, "R", [selId, compNameCopy]() {
					if (!Registry::IsAlive(selId)) { return; }
					const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
					if (!m || !m->createDefault || !m->destroyInstance || !m->getRaw) { return; }
					void* dst = m->getRaw(selId);
					if (!dst) { return; }
					void* def = m->createDefault();
					if (!def) { return; }
					BeginEntityTransaction(String(FORMAT, "Reset ", m->displayName));
					for (U32 fi = 0; fi < static_cast<U32>(m->fields.Size()); ++fi)
					{
						ComponentReflection::CopyField(dst, def, m->fields[fi]);
					}
					m->destroyInstance(def);
					EndEntityTransaction();
					entityPaletteDirty = true;
					lightPaletteDirty = true;
				}, EditorTheme::ButtonIdle, compSec.header, true, true);
			}
			if (canRemove)
			{
				UI::CreateButton(
					{ { usableW - 24.0f, 3_px }, { 20_px, 20_px } },
					"x",
					[selId, compNameCopy]() {
					if (!Registry::IsAlive(selId)) { return; }
					const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
					if (!m || !m->remove) { return; }
					String blocker;
					if (!ComponentReflection::CanRemove(selId, m->typeHash, &blocker))
					{
						SetStatusToast(String(FORMAT, "Cannot remove ", m->displayName, " (required by ", blocker, ")"), true);
						return;
					}
					BeginEntityTransaction(String(FORMAT, "Remove ", compNameCopy));
					m->remove(selId);
					if (Registry::HasComponent<PrefabInstance>(selId))
					{
						PrefabInstance& pi = Registry::GetComponent<PrefabInstance>(selId);
						if (pi.IsComponentAdded(compNameCopy)) { pi.ClearComponentAdded(compNameCopy); }
						else { pi.MarkComponentRemoved(compNameCopy); }
					}
					EndEntityTransaction();
					entityPaletteDirty = true;
					lightPaletteDirty = true;
				},
					{ 0.36f, 0.20f, 0.22f, 1.0f },
					compSec.header,
					true,
					true
				);
			}
			else
			{
				String dispNameCopy = meta.displayName;
				UI::CreateButton({ { usableW - 36.0f, 3_px }, { 32_px, 20_px } }, "Req", [dispNameCopy, reqBlocker]() {
					SetStatusToast(String(FORMAT, "Cannot remove ", dispNameCopy, " (required by ", reqBlocker, ")"), true);
				}, { 0.24f, 0.26f, 0.32f, 1.0f }, compSec.header, true, true);
			}

			if (!isCollapsed)
			{
				constexpr F32 InnerPad = 8.0f;
				F32 by = 6.0f;
				BuildReflectedComponentFields(
					compSec.body,
					meta,
					selId,
					nullptr,
					InnerPad,
					by,
					Math::Max(80.0f, usableW - InnerPad * 2.0f),
					String(FORMAT, "EntEd_F_", mi),
					[selId, compNameCopy](StringView fieldName, const String& newVal) {
						if (!Registry::IsAlive(selId)) { return; }
						const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
						if (!m || !m->getRaw) { return; }
						const FieldDesc* f = m->FindField(fieldName);
						void* ptr = m->getRaw(selId);
						if (!f || !ptr) { return; }
						BeginEntityTransaction(
							String(FORMAT, "Edit ", compNameCopy, ".", fieldName),
							String(FORMAT, "F_", selId, "_", compNameCopy, "_", fieldName)
						);
						ComponentReflection::TextToField(ptr, *f, newVal);

						const FieldTypeTraits fTraits = GetFieldTypeTraits(f->type);
						if (fTraits.isAsset)
						{
							const AssetId assetId = *reinterpret_cast<const AssetId*>(static_cast<const U8*>(ptr) + f->offset);
							switch (fTraits.assetType)
							{
							case AssetType::Texture:
								if (assetId != InvalidAssetId) { Resources::Load<Texture>(assetId); }
								break;
							case AssetType::Audio:
								if (assetId != InvalidAssetId) { Resources::Load<AudioClip>(assetId); }
								break;
							case AssetType::Animation:
								if (assetId != InvalidAssetId) { AnimationManager::Load(assetId); }
								if (Registry::HasComponent<SpriteAnimator>(selId))
								{
									Registry::GetComponent<SpriteAnimator>(selId).ResetRuntime();
								}
								break;
							case AssetType::UILayout:
								if (Registry::HasComponent<UILayoutComponent>(selId))
								{
									UILayoutComponent& uc = Registry::GetComponent<UILayoutComponent>(selId);
									String vPath = (uc.layoutId != InvalidAssetId) ? AssetRegistry::GetVirtualPath(uc.layoutId) : String();
									if (!vPath.Empty()) { uc.layoutPath = Move(vPath); }
									else if (uc.layoutId == InvalidAssetId) { uc.layoutPath.Clear(); }
								}
								break;
							default:
								break;
							}
						}
						if (fTraits.triggersInspectorRebuild)
						{
							entityPaletteDirty = true;
						}

						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden(compNameCopy, fieldName);
						}
						EndEntityTransaction();
					},
					[selId, compNameCopy](StringView fieldName) {
						BeginEntityTransaction(String(FORMAT, "Revert ", compNameCopy, ".", fieldName));
						PrefabManager::RevertFieldToPrefab(selId, compNameCopy, fieldName);
						EndEntityTransaction();
						entityPaletteDirty = true;
					},
					prefabInstPtr
				);
				by += 4.0f;
				Registry::GetComponent<UIRect>(compSec.body.Id()).size.y = UIValue(by);
				y += 26.0f + by + 8.0f;
			}
			else
			{
				y += 26.0f + 8.0f;
			}
		}

		UI::CreateButton(
			{ { SidePad, y }, { usableW, 28_px } },
			"+ Add Component...",
			[]() { OpenAddComponentModal(); },
			EditorTheme::ButtonActive,
			entityPaletteScroll.content, true, true
		);
		y += 36.0f;
	}

	UI::CreateContainer({ { SidePad, y }, { usableW, 12_px } }, entityPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	UI::MarkNoSerialization(entityPaletteScroll.content, true);

	EditorUI::RestoreScrollOffset(entityPaletteScroll.viewport, savedEntityPaletteScrollY);
}

static String gAddCompCategoryFilter;
static F32 gSavedAddCompScrollY = 0.0f;
static Entity gAddCompScrollViewport{};
static bool gRefocusAddCompFilter = false;

void Editor::OpenAddComponentModal()
{
	if (selectedEntityId == U32_MAX || !Registry::IsAlive(selectedEntityId))
	{
		SetStatusToast("Select an entity first.", true);
		return;
	}
	addComponentSearch.Clear();
	gAddCompCategoryFilter.Clear();
	gSavedAddCompScrollY = 0.0f;
	gRefocusAddCompFilter = true;
	EditorModalManager::Open(EditorModalId::AddComponent);
}

void Editor::BuildAddComponentModal()
{
	Entity backdrop = EditorModalManager::Backdrop();
	if (!backdrop.Valid() || !Registry::IsAlive(backdrop.Id())) { return; }

	EditorUI::SaveScrollOffset(gAddCompScrollViewport, gSavedAddCompScrollY);
	gAddCompScrollViewport = {};

	if (selectedEntityId == U32_MAX || !Registry::IsAlive(selectedEntityId))
	{
		EditorModalManager::Close();
		return;
	}

	const U32 selId = selectedEntityId;
	const EditorUI::ModalFrame mf = EditorUI::BeginModal(
		backdrop,
		"Add Component",
		400.0f, 480.0f,
		380.0f, 560.0f,
		18.0f, 18.0f
	);
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;
	F32 y = mf.contentY - 6.0f;

	UI::CreateLabel(
		{ { pad, y }, { innerW, 18_px } },
		String(FORMAT, "Entity: ", GetEntityDisplayName(selId), "  (#", selId, ")"),
		11.5f, EditorTheme::TextMuted, mf.card, false, true, true
	);
	y += 22.0f;

	// Search bar + clear button
	const bool hasSearch = !addComponentSearch.Empty();
	const F32 searchW = hasSearch ? (innerW - 28.0f) : innerW;
	Entity filterIn = UI::CreateTextInput({ { pad, y }, { searchW, 28_px } }, [](const String& txt) {
		addComponentSearch = txt;
		gSavedAddCompScrollY = 0.0f;
		gRefocusAddCompFilter = true;
		EditorModalManager::MarkDirty(EditorModalId::AddComponent);
	}, {}, mf.card, true);
	UI::SetTextInputText(filterIn, addComponentSearch, "Search components by name or category...");
	if (hasSearch)
	{
		UI::CreateButton({ { pad + searchW + 4.0f, y }, { 24_px, 28_px } }, "x", []() {
			addComponentSearch.Clear();
			gSavedAddCompScrollY = 0.0f;
			gRefocusAddCompFilter = true;
			EditorModalManager::MarkDirty(EditorModalId::AddComponent);
		}, EditorTheme::ButtonIdle, mf.card, true, true);
	}
	if (gRefocusAddCompFilter)
	{
		gRefocusAddCompFilter = false;
		UI::SetFocusedEntity(filterIn.Id(), true);
		UITextInput& fti = Registry::GetComponent<UITextInput>(filterIn.Id());
		fti.caretIndex = static_cast<U32>(fti.text.Size());
		fti.selectionAnchor = fti.caretIndex;
	}
	y += 34.0f;

	// Collect all available (not yet attached) components and their categories
	const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
	Vector<String> allCategories;
	Vector<String> presentNames;
	for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
	{
		const ComponentMeta& meta = allMetas[mi];
		if (!meta.editableInInspector || !meta.has) { continue; }
		if (meta.has(selId))
		{
			presentNames.Push(meta.name);
			continue;
		}
		String cat = meta.category.Empty() ? String("Other") : meta.category;
		bool exists = false;
		for (U32 ci = 0; ci < static_cast<U32>(allCategories.Size()); ++ci)
		{
			if (allCategories[ci] == cat) { exists = true; break; }
		}
		if (!exists) { allCategories.Push(cat); }
	}

	// Category filter pills (wrapping row)
	{
		F32 cx = pad;
		F32 cy = y;
		auto AddPill = [&](const String& label, const String& filterVal, const Color& activeCol)
		{
			const F32 pillW = Math::Clamp(static_cast<F32>(label.Size()) * 7.2f + 16.0f, 44.0f, 120.0f);
			if (cx + pillW > pad + innerW && cx > pad)
			{
				cx = pad;
				cy += 24.0f;
			}
			const bool isActive = (gAddCompCategoryFilter == filterVal);
			Button b = UI::CreateButton(
				{ { cx, cy }, { pillW, 20_px } },
				label,
				[filterVal]() {
					gAddCompCategoryFilter = filterVal;
					gSavedAddCompScrollY = 0.0f;
					EditorModalManager::MarkDirty(EditorModalId::AddComponent);
				},
				isActive ? activeCol : EditorTheme::SurfaceAlt,
				mf.card, true, true
			);
			UI::SetBorder(b.entity, 1.0f, isActive ? activeCol : EditorTheme::BorderSubtle, 3.0f);
			cx += pillW + 4.0f;
		};

		AddPill("All", "", EditorTheme::ButtonActive);
		for (U32 ci = 0; ci < static_cast<U32>(allCategories.Size()); ++ci)
		{
			AddPill(allCategories[ci], allCategories[ci], CategoryAccentColor(allCategories[ci]));
		}
		y = cy + 26.0f;
	}

	// Scrollable component list
	const F32 footerH = 42.0f;
	const F32 listH = Math::Max(120.0f, mf.cardH - y - footerH - pad);
	Entity listBox = UI::CreatePanel({ { pad, y }, { innerW, listH } }, EditorTheme::SurfaceDark, mf.card);
	UI::SetBorder(listBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	ScrollAreaEntities scroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, listBox, true);
	gAddCompScrollViewport = scroll.viewport;
	EditorUI::RestoreScrollOffset(scroll.viewport, gSavedAddCompScrollY);

	String qLower = addComponentSearch;
	qLower.ToLower();

	Vector<String> filteredCats;
	Vector<Vector<U32>> filteredIndices;
	for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
	{
		const ComponentMeta& meta = allMetas[mi];
		if (!meta.editableInInspector || !meta.has || meta.has(selId)) { continue; }

		String cat = meta.category.Empty() ? String("Other") : meta.category;
		if (!gAddCompCategoryFilter.Empty() && cat != gAddCompCategoryFilter) { continue; }

		if (!qLower.Empty())
		{
			String dLower = meta.displayName; dLower.ToLower();
			String nLower = meta.name; nLower.ToLower();
			String cLower = cat; cLower.ToLower();
			if (dLower.Find(qLower) == String::Npos && nLower.Find(qLower) == String::Npos && cLower.Find(qLower) == String::Npos)
			{
				continue;
			}
		}

		I32 found = -1;
		for (I32 ci = 0; ci < static_cast<I32>(filteredCats.Size()); ++ci)
		{
			if (filteredCats[ci] == cat) { found = ci; break; }
		}
		if (found < 0)
		{
			found = static_cast<I32>(filteredCats.Size());
			filteredCats.Push(cat);
			filteredIndices.Push({});
		}
		filteredIndices[found].Push(mi);
	}

	const F32 rowPad = 8.0f;
	const F32 rowW = Math::Max(160.0f, innerW - rowPad * 2.0f - 12.0f);
	F32 ry = 8.0f;

	if (filteredCats.Empty())
	{
		UI::CreateLabel(
			{ { rowPad, ry + 8.0f }, { rowW, 22_px } },
			allCategories.Empty() ? "All available components are already attached." : "No components match your filter.",
			12.0f, EditorTheme::TextMuted, scroll.content, true, true, true
		);
		ry += 36.0f;
	}
	else
	{
		for (U32 ci = 0; ci < static_cast<U32>(filteredCats.Size()); ++ci)
		{
			const Color catAccent = CategoryAccentColor(filteredCats[ci]);
			UI::CreateLabel({ { rowPad, ry }, { rowW, 18_px } }, filteredCats[ci], 10.5f, catAccent, scroll.content, false, true, true);
			ry += 20.0f;

			for (U32 mi : filteredIndices[ci])
			{
				const ComponentMeta& meta = allMetas[mi];
				Vector<const ComponentMeta*> missingReqs = ComponentReflection::GetMissingRequirements(presentNames, meta.typeHash);
				const bool hasReqs = !missingReqs.Empty();
				const F32 btnH = hasReqs ? 40.0f : 28.0f;

				String compNameCopy = meta.name;
				String dispNameCopy = meta.displayName;

				Button cb = UI::CreateButton(
					{ { rowPad, ry }, { rowW, btnH } },
					"",
					[selId, compNameCopy, dispNameCopy]() {
						if (!Registry::IsAlive(selId)) { return; }
						BeginEntityTransaction(String(FORMAT, "Add ", dispNameCopy));
						const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
						Vector<String> autoAddedNames;
						if (m)
						{
							Vector<String> curNames;
							const Vector<ComponentMeta>& metasRef = ComponentReflection::All();
							for (U32 k = 0; k < static_cast<U32>(metasRef.Size()); ++k)
							{
								if (metasRef[k].has && metasRef[k].has(selId)) { curNames.Push(metasRef[k].name); }
							}
							Vector<const ComponentMeta*> missing = ComponentReflection::GetMissingRequirements(curNames, m->typeHash);
							for (U32 k = 0; k < static_cast<U32>(missing.Size()); ++k)
							{
								autoAddedNames.Push(missing[k]->name);
							}
							if (m->addDefault) { m->addDefault(selId); }
						}
						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							PrefabInstance& pi = Registry::GetComponent<PrefabInstance>(selId);
							auto markAdded = [&pi, selId](const String& cName) {
								if (pi.IsComponentRemoved(cName))
								{
									pi.ClearComponentRemoved(cName);
									PrefabManager::SyncInstance(selId);
								}
								else
								{
									pi.MarkComponentAdded(cName);
								}
							};
							for (U32 k = 0; k < static_cast<U32>(autoAddedNames.Size()); ++k)
							{
								markAdded(autoAddedNames[k]);
							}
							markAdded(compNameCopy);
						}
						EndEntityTransaction();
						EditorModalManager::Close();
						addComponentSearch.Clear();
						entityPaletteDirty = true;
						lightPaletteDirty = true;
						SetStatusToast("Added " + dispNameCopy + ".", false, 2.5);
					},
					EditorTheme::SurfaceAlt,
					scroll.content, true, true
				);
				UI::SetBorder(cb.entity, 1.0f, EditorTheme::BorderSubtle, 4.0f);

				Entity stripe = UI::CreatePanel({ { 0_px, 0_px }, { 4_px, btnH } }, catAccent, cb.entity);
				stripe.AddComponent<UIIgnoreHitTest>();

				UI::CreateLabel(
					{ { 12_px, hasReqs ? 3.0f : 0.0f }, { rowW - 20.0f, hasReqs ? 18.0f : btnH } },
					meta.displayName,
					12.0f, EditorTheme::TextPrimary, cb.entity, false, true, true
				);

				if (hasReqs)
				{
					String reqStr = "Also adds: ";
					for (U32 ri = 0; ri < static_cast<U32>(missingReqs.Size()); ++ri)
					{
						if (ri > 0) { reqStr += ", "; }
						reqStr += missingReqs[ri]->displayName;
					}
					UI::CreateLabel(
						{ { 12_px, 21.0f }, { rowW - 20.0f, 16.0f } },
						reqStr,
						10.0f, EditorTheme::TextMuted, cb.entity, false, true, true
					);
				}

				ry += btnH + 5.0f;
			}
			ry += 4.0f;
		}
	}

	UI::CreateContainer({ { rowPad, ry }, { rowW, 8_px } }, scroll.content).AddComponent<UIIgnoreHitTest>();

	// Footer
	const F32 footY = mf.cardH - pad - 30.0f;
	UI::CreateButton({ { mf.cardW - pad - 88.0f, footY }, { 88_px, 30_px } }, "Close", []() {
		EditorModalManager::Close();
	}, EditorTheme::ButtonIdle, mf.card, true, true);
}

bool Editor::HandleEntityPanelContextMenu()
{
	if (!Input::OnButtonDown(ButtonCode::RightMouse)) { return false; }

	const Vector2 mousePos = Input::MousePosition();
	auto PointInUI = [&](Entity uiEnt) -> bool { return UI::IsPointInEntity(uiEnt, mousePos, true); };

	// 1. Prefab List rows
	if (PointInUI(prefabListScroll.viewport))
	{
		AssetId hitPfId = InvalidAssetId;
		for (U32 i = 0; i < static_cast<U32>(prefabRowEntities.Size()); ++i)
		{
			if (PointInUI(prefabRowEntities[i].second))
			{
				hitPfId = prefabRowEntities[i].first;
				break;
			}
		}

		if (hitPfId != InvalidAssetId)
		{
			const bool isArmed = (activePrefabId == hitPfId);
			Vector<ContextMenuItem> items;
			items.Push({ isArmed ? "Disarm Brush" : "Arm Brush for Placement", "", [hitPfId, isArmed]() {
				activePrefabId = isArmed ? InvalidAssetId : hitPfId;
				entityPaletteDirty = true;
			} });
			items.Push({ "Place at Viewport Center", "", [hitPfId]() {
				BeginEntityTransaction("Place Prefab");
				Entity created = PrefabManager::Instantiate(hitPfId, GetViewportCenterWorldPos(), 0.0f, true);
				if (created.Valid())
				{
					SelectSingleEntity(created.Id());
					EndEntityTransaction();
					UI::SetActiveTab(entityTabBar.root, 0, false);
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
					lightPaletteDirty = true;
				}
				else { CancelEntityTransaction(); }
			} });
			items.Push({ "Edit Prefab...", "", [hitPfId]() {
				OpenPrefabEditor(false, hitPfId);
			} });
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Delete Prefab", "", [hitPfId]() {
				PrefabManager::DeletePrefab(hitPfId);
				if (activePrefabId == hitPfId) { activePrefabId = InvalidAssetId; }
				SetStatusToast("Deleted prefab and unpacked live instances.");
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}, false, true, false });

			OpenContextMenu(mousePos, Move(items));
		}
		return true;
	}

	// 2. Entity Inspector panel
	if (PointInUI(entityPaletteScroll.viewport) && selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		const U32 selId = selectedEntityId;
		Vector<ContextMenuItem> items;

		items.Push({ "+ Add Component...", "", []() {
			OpenAddComponentModal();
		} });
		items.Push(ContextMenuItem::Separator());

		items.Push({ "Expand All Components", "", [selId]() {
			collapsedInspectorSections.Remove("__Transform");
			const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
			for (U32 k = 0; k < static_cast<U32>(allMetas.Size()); ++k)
			{
				const ComponentMeta& m = allMetas[k];
				if (m.editableInInspector && m.has && m.has(selId))
				{
					collapsedInspectorSections.Remove(m.name);
				}
			}
			entityPaletteDirty = true;
		} });

		items.Push({ "Collapse All Components", "", [selId]() {
			collapsedInspectorSections.Insert("__Transform");
			const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
			for (U32 k = 0; k < static_cast<U32>(allMetas.Size()); ++k)
			{
				const ComponentMeta& m = allMetas[k];
				if (m.editableInInspector && m.has && m.has(selId))
				{
					collapsedInspectorSections.Insert(m.name);
				}
			}
			entityPaletteDirty = true;
		} });

		items.Push(ContextMenuItem::Separator());
		items.Push({ "Duplicate Entity", "Ctrl+D", []() {
			DuplicateSelectedEntity();
		} });
		items.Push({ "Delete Entity", "Del", []() {
			DeleteSelectedEntity();
		}, false, true, false });

		OpenContextMenu(mousePos, Move(items));
		return true;
	}

	return false;
}

