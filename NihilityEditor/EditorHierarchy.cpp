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

static U32 hierarchyDragEntity = U32_MAX;
static bool hierarchyDraggingActive = false;

static F32 savedHierarchyScrollY = 0.0f;
static U32 hierarchyDropTarget = U32_MAX;
static U8 hierarchyDropMode = 0;
static Vector2 hierarchyDragStartPos{ 0.0f, 0.0f };
static Vector<std::pair<U32, Entity>> hierarchyRowEntities{};
static Entity hierarchyDropIndicator{};



static void AppendEntitySubtree(U32 entityId, U32 depth, Vector<std::pair<U32, U32>>& outOrdered, Hashset<U32>& visited)
{
	if (!Registry::IsAlive(entityId) || visited.Contains(entityId) || depth > 16u) { return; }
	visited.Insert(entityId);
	outOrdered.Push({ entityId, depth });
	const Vector<U32>& children = Registry::GetChildren(entityId);
	for (U32 childId : children)
	{
		AppendEntitySubtree(childId, depth + 1u, outOrdered, visited);
	}
}

static Vector<std::pair<U32, U32>> BuildHierarchicalEntityList(const Vector<U32>& sceneEnts)
{
	Vector<std::pair<U32, U32>> ordered;
	ordered.Reserve(sceneEnts.Size());
	Hashset<U32> visited;

	SparseSet<EntityHierarchy>& hierSet = Registry::GetSet<EntityHierarchy>();
	Vector<U32> roots;
	roots.Reserve(sceneEnts.Size());
	for (U32 id : sceneEnts)
	{
		if (Registry::GetParent(id) == U32_MAX)
		{
			roots.Push(id);
		}
	}

	std::sort(roots.begin(), roots.end(), [&hierSet](U32 a, U32 b) {
		const I32 oa = hierSet.Has(a) ? hierSet.Get(a).sortOrder : I32_MAX;
		const I32 ob = hierSet.Has(b) ? hierSet.Get(b).sortOrder : I32_MAX;
		if (oa != ob) { return oa < ob; }
		return a < b;
	});

	for (U32 id : roots)
	{
		AppendEntitySubtree(id, 0u, ordered, visited);
	}
	for (U32 id : sceneEnts)
	{
		if (!visited.Contains(id))
		{
			AppendEntitySubtree(id, 0u, ordered, visited);
		}
	}
	return ordered;
}


void Editor::UpdateHierarchyDragDrop()
{
	enum : U8
	{
		DropNone    = 0,
		DropBefore  = 1,
		DropInto    = 2,
		DropAfter   = 3,
		DropRootEnd = 4
	};

	const Vector2 mousePos = Input::MousePosition();

	auto PointInUIEntity = [&](Entity uiEnt) -> bool { return UI::IsPointInEntity(uiEnt, mousePos, true); };

	auto HideIndicator = []()
	{
		if (hierarchyDropIndicator.Valid() && Registry::IsAlive(hierarchyDropIndicator.Id()))
		{
			UI::SetHidden(hierarchyDropIndicator, true);
		}
	};

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		hierarchyDragEntity = U32_MAX;
		hierarchyDropTarget = U32_MAX;
		hierarchyDropMode = DropNone;
		hierarchyDraggingActive = false;
		HideIndicator();

		for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
		{
			if (PointInUIEntity(hierarchyRowEntities[i].second))
			{
				hierarchyDragEntity = hierarchyRowEntities[i].first;
				hierarchyDragStartPos = mousePos;
				break;
			}
		}
	}

	if (hierarchyDragEntity != U32_MAX && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		if (!hierarchyDraggingActive && mousePos.Distance(hierarchyDragStartPos) > 5.0f)
		{
			hierarchyDraggingActive = true;
		}

		if (hierarchyDraggingActive)
		{
			hierarchyDropTarget = U32_MAX;
			hierarchyDropMode = DropNone;
			Entity hitRowEntity{};

			const bool inViewport = PointInUIEntity(hierarchyWindowScroll.viewport);
			if (inViewport)
			{
				constexpr F32 HalfRowGap = 2.5f;
				F32 lastRowBottom = -1e9f;

				for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
				{
					const Entity rowEnt = hierarchyRowEntities[i].second;
					if (!rowEnt.Valid() || !Registry::IsAlive(rowEnt.Id()) || !Registry::HasComponent<UIRect>(rowEnt.Id())) { continue; }

					const Vector2 rowPos = UI::GetAbsoluteUIPosition(rowEnt.Id());
					const F32 rowH = Math::Max(1.0f, Registry::GetComponent<UIRect>(rowEnt.Id()).resolvedSize.y);
					lastRowBottom = Math::Max(lastRowBottom, rowPos.y + rowH);

					if (mousePos.y >= (rowPos.y - HalfRowGap) && mousePos.y <= (rowPos.y + rowH + HalfRowGap))
					{
						const U32 candId = hierarchyRowEntities[i].first;
						if (candId == hierarchyDragEntity || Registry::IsDescendantOf(candId, hierarchyDragEntity)) { continue; }

						const F32 relY = (mousePos.y - rowPos.y) / rowH;
						hierarchyDropTarget = candId;
						hitRowEntity = rowEnt;
						if (relY < 0.25f)      { hierarchyDropMode = DropBefore; }
						else if (relY > 0.75f) { hierarchyDropMode = DropAfter; }
						else                   { hierarchyDropMode = DropInto; }
						break;
					}
				}

				// Only unparent to RootEnd when mouse is actually below all rows
				if (hierarchyDropMode == DropNone && (hierarchyRowEntities.Empty() || mousePos.y > (lastRowBottom + HalfRowGap)))
				{
					hierarchyDropMode = DropRootEnd;
				}
			}

			// Update insertion line indicator
			if (hierarchyDropIndicator.Valid() && Registry::IsAlive(hierarchyDropIndicator.Id()))
			{
				if ((hierarchyDropMode == DropBefore || hierarchyDropMode == DropAfter) &&
					hitRowEntity.Valid() && Registry::IsAlive(hitRowEntity.Id()))
				{
					const UIRect& targetRect = Registry::GetComponent<UIRect>(hitRowEntity.Id());
					UIRect& indRect = Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id());
					const F32 lineY = (hierarchyDropMode == DropBefore)
						? (targetRect.resolvedPos.y - 2.0f)
						: (targetRect.resolvedPos.y + targetRect.resolvedSize.y + 1.0f);
					indRect.pos.x = UIValue(targetRect.resolvedPos.x);
					indRect.pos.y = UIValue(lineY);
					indRect.size.x = UIValue(targetRect.resolvedSize.x);
					UI::SetHidden(hierarchyDropIndicator, false);
				}
				else if (hierarchyDropMode == DropRootEnd)
				{
					F32 endY = 32.0f;
					F32 endW = 160.0f;
					if (!hierarchyRowEntities.Empty())
					{
						const Entity lastRow = hierarchyRowEntities.Back().second;
						if (lastRow.Valid() && Registry::IsAlive(lastRow.Id()))
						{
							const UIRect& lr = Registry::GetComponent<UIRect>(lastRow.Id());
							endY = lr.resolvedPos.y + lr.resolvedSize.y + 3.0f;
							endW = Math::Max(80.0f, lr.resolvedPos.x + lr.resolvedSize.x - 8.0f);
						}
					}
					UIRect& indRect = Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id());
					indRect.pos.x = 8_px;
					indRect.pos.y = UIValue(endY);
					indRect.size.x = UIValue(endW);
					UI::SetHidden(hierarchyDropIndicator, false);
				}
				else
				{
					UI::SetHidden(hierarchyDropIndicator, true);
				}
			}

			for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
			{
				const U32 entId = hierarchyRowEntities[i].first;
				const Entity rowEnt = hierarchyRowEntities[i].second;
				const bool isDropInto = (hierarchyDropMode == DropInto && entId == hierarchyDropTarget);
				const bool isDragged = (entId == hierarchyDragEntity);
				const bool isSel = IsEntitySelected(entId);

				if (isDropInto)
				{
					UI::SetBorder(rowEnt, 2.0f, EditorTheme::AccentBlue, 3.0f);
				}
				else if (isDragged)
				{
					UI::SetBorder(rowEnt, 1.5f, EditorTheme::SelectionGold, 3.0f);
				}
				else
				{
					UI::SetBorder(rowEnt, isSel ? 1.5f : 1.0f, isSel ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle, 3.0f);
				}
			}
		}
	}

	if (Input::OnButtonUp(ButtonCode::LeftMouse) && hierarchyDragEntity != U32_MAX)
	{
		HideIndicator();

		if (hierarchyDraggingActive && Registry::IsAlive(hierarchyDragEntity) && hierarchyDropMode != DropNone)
		{
			U32 newParentId = U32_MAX;
			I32 insertIndex = -1;
			String txLabel = "Reorder Entity";

			if (hierarchyDropMode == DropInto && hierarchyDropTarget != U32_MAX && Registry::IsAlive(hierarchyDropTarget))
			{
				newParentId = hierarchyDropTarget;
				insertIndex = -1;
				txLabel = "Reparent Entity";
			}
			else if (hierarchyDropMode == DropRootEnd)
			{
				newParentId = U32_MAX;
				insertIndex = -1;
				txLabel = (Registry::GetParent(hierarchyDragEntity) != U32_MAX) ? "Unparent Entity" : "Reorder Entity";
			}
			else if ((hierarchyDropMode == DropBefore || hierarchyDropMode == DropAfter) &&
				hierarchyDropTarget != U32_MAX && Registry::IsAlive(hierarchyDropTarget))
			{
				newParentId = Registry::GetParent(hierarchyDropTarget);
				Vector<U32> siblings;
				if (newParentId != U32_MAX)
				{
					const Vector<U32>& kids = Registry::GetChildren(newParentId);
					siblings.Reserve(kids.Size());
					for (U32 cid : kids)
					{
						if (cid != hierarchyDragEntity) { siblings.Push(cid); }
					}
				}
				else
				{
					Vector<U32> worldEnts = GetWorldSceneEntities();
					SparseSet<EntityHierarchy>& hierSet = Registry::GetSet<EntityHierarchy>();
					for (U32 wid : worldEnts)
					{
						if (wid != hierarchyDragEntity && Registry::GetParent(wid) == U32_MAX)
						{
							siblings.Push(wid);
						}
					}
					std::sort(siblings.begin(), siblings.end(), [&hierSet](U32 a, U32 b) {
						const I32 oa = hierSet.Has(a) ? hierSet.Get(a).sortOrder : I32_MAX;
						const I32 ob = hierSet.Has(b) ? hierSet.Get(b).sortOrder : I32_MAX;
						if (oa != ob) { return oa < ob; }
						return a < b;
					});
				}

				const U64 pos = siblings.Find(hierarchyDropTarget);
				if (pos != U64_MAX)
				{
					insertIndex = static_cast<I32>(pos) + ((hierarchyDropMode == DropAfter) ? 1 : 0);
				}

				if (Registry::GetParent(hierarchyDragEntity) != newParentId)
				{
					txLabel = (newParentId == U32_MAX) ? "Unparent Entity" : "Reparent Entity";
				}
			}

			BeginEntityTransaction(txLabel);
			if (Registry::ReorderEntity(hierarchyDragEntity, newParentId, insertIndex, true))
			{
				EndEntityTransaction();
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
			else
			{
				CancelEntityTransaction();
			}
		}

		hierarchyDragEntity = U32_MAX;
		hierarchyDropTarget = U32_MAX;
		hierarchyDropMode = DropNone;
		hierarchyDraggingActive = false;
	}
}

bool Editor::HandleHierarchyContextMenu()
{
	if (!Input::OnButtonDown(ButtonCode::RightMouse)) { return false; }

	const Vector2 mousePos = Input::MousePosition();
	auto PointInUI = [&](Entity uiEnt) -> bool { return UI::IsPointInEntity(uiEnt, mousePos, true); };

	if (!PointInUI(hierarchyWindowScroll.viewport))
	{
		return false;
	}

	U32 hitEntId = U32_MAX;
	for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
	{
		if (PointInUI(hierarchyRowEntities[i].second))
		{
			hitEntId = hierarchyRowEntities[i].first;
			break;
		}
	}

	Vector<ContextMenuItem> items;
	if (hitEntId != U32_MAX && Registry::IsAlive(hitEntId))
	{
		if (!IsEntitySelected(hitEntId))
		{
			SelectSingleEntity(hitEntId);
		}
		else
		{
			selectedEntityId = hitEntId;
		}
		if (activeTool != EditorTool::Entity)
		{
			SelectTool(EditorTool::Entity);
		}
		UI::SetActiveTab(entityTabBar.root, 0, false);
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;

		const U64 selCount = selectedEntityIds.Size();
		items.Push({ "Focus in Viewport", "", [hitEntId]() {
			if (!Registry::IsAlive(hitEntId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
			Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			camT.position = Registry::GetWorldTransform(hitEntId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		} });
		items.Push({ selCount > 1 ? String(FORMAT, "Duplicate (", selCount, ")") : String("Duplicate"), "Ctrl+D", DuplicateSelectedEntity });
		if (selCount == 1)
		{
			items.Push({ "Add Child Entity", "", [hitEntId]() {
				if (!Registry::IsAlive(hitEntId)) { return; }
				BeginEntityTransaction("Add Child Entity");
				Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
				child.AddComponent<EntityName>().name = "Child";
				Registry::SetParent(child.Id(), hitEntId, false);
				SelectSingleEntity(child.Id());
				EndEntityTransaction();
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			} });
			if (Registry::GetParent(hitEntId) != U32_MAX)
			{
				items.Push({ "Unparent to Root", "", [hitEntId]() {
					if (!Registry::IsAlive(hitEntId)) { return; }
					BeginEntityTransaction("Unparent Entity");
					Registry::RemoveParent(hitEntId, true);
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				} });
			}
			if (Registry::HasComponent<PrefabInstance>(hitEntId))
			{
				const AssetId pfId = Registry::GetComponent<PrefabInstance>(hitEntId).prefabId;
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
		auto SpawnCenter = [](const char* name, U32 presetKind)
		{
			BeginEntityTransaction(String(FORMAT, "Create ", name));
			Entity created = Registry::CreateEntity(GetViewportCenterWorldPos(), { 1.0f, 1.0f }, 0.0f);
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
			if (activeTool != EditorTool::Entity)
			{
				SelectTool(EditorTool::Entity);
			}
			UI::SetActiveTab(entityTabBar.root, 0, false);
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			lightPaletteDirty = true;
		};

		items.Push({ "+ Empty Entity",    "", [SpawnCenter]() { SpawnCenter("NewEntity", 0); } });
		items.Push({ "+ Point Light",     "", [SpawnCenter]() { SpawnCenter("PointLight", 1); } });
		items.Push({ "+ Camera",          "", [SpawnCenter]() { SpawnCenter("Camera", 2); } });
		items.Push(ContextMenuItem::Separator());
		items.Push({ "Select All", "Ctrl+A", []() {
			Vector<U32> allEnts = GetWorldSceneEntities();
			selectedEntityIds.Clear();
			for (U32 id : allEnts) { selectedEntityIds.Push(id); }
			selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
		} });
	}

	OpenContextMenu(mousePos, Move(items));
	return true;
}

void Editor::RebuildHierarchyWindow()
{
	hierarchyWindowDirty = false;
	hierarchyRowEntities.Clear();
	hierarchyDropIndicator = {};

	if (!hierarchyWindowScroll.content.Valid() || !Registry::IsAlive(hierarchyWindowScroll.content.Id())) { return; }

	EditorUI::SaveScrollOffset(hierarchyWindowScroll.viewport, savedHierarchyScrollY);

	UI::DestroyChildren(hierarchyWindowScroll.content);

	const Vector<U32> sceneEnts = GetWorldSceneEntities();
	constexpr F32 SidePad = 8.0f;
	const F32 winW = (lastLeftSidebarWidth > 60.0f) ? lastLeftSidebarWidth : 224.0f;
	const F32 usableW = Math::Max(110.0f, winW - SidePad * 2.0f - 14.0f);
	F32 y = 4.0f;

	String listHdr(FORMAT, "ENTITIES (", sceneEnts.Size(), ")");
	Entity listHdrTxt = UI::CreateText({ { SidePad, y }, { Math::Max(60.0f, usableW - 28.0f), 24_px } }, listHdr, 11_px, false, true, EditorTheme::TextMuted, hierarchyWindowScroll.content);
	listHdrTxt.GetComponent<UIText>().verticalCenter = true;
	listHdrTxt.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton({ { SidePad + usableW - 24.0f, y }, { 24_px, 24_px } }, "+", []() {
		BeginEntityTransaction("Create Entity");
		Entity created = Registry::CreateEntity(GetViewportCenterWorldPos(), { 1.0f, 1.0f }, 0.0f);
		created.AddComponent<EntityName>().name = "NewEntity";
		Registry::ReorderEntity(created.Id(), U32_MAX, -1, false);
		selectedEntityId = created.Id();
		EndEntityTransaction();
		SelectTool(EditorTool::Entity);
		UI::SetActiveTab(entityTabBar.root, 0, false);
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
	}, EditorTheme::PlayActive, hierarchyWindowScroll.content, true, true);
	y += 28.0f;

	if (sceneEnts.Empty())
	{
		Entity emptyTxt = UI::CreateText({ { SidePad, y }, { usableW, 34_px } }, "No entities in this level yet.", 11_px, true, false, EditorTheme::TextMuted, hierarchyWindowScroll.content);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		y += 38.0f;
	}
	else
	{
		Vector<std::pair<U32, U32>> orderedEnts = BuildHierarchicalEntityList(sceneEnts);
		Vector<U32> orderedIds;
		orderedIds.Reserve(orderedEnts.Size());
		for (U32 i = 0; i < static_cast<U32>(orderedEnts.Size()); ++i)
		{
			orderedIds.Push(orderedEnts[i].first);
		}
		for (U32 i = 0; i < static_cast<U32>(orderedEnts.Size()); ++i)
		{
			const U32 id = orderedEnts[i].first;
			const U32 depth = orderedEnts[i].second;
			const F32 indent = Math::Min(static_cast<F32>(depth) * 12.0f, 60.0f);
			const bool isSel = IsEntitySelected(id);
			const bool isPf = Registry::HasComponent<PrefabInstance>(id);

			Button row = UI::CreateButton(
				{ { SidePad + indent, y }, { Math::Max(60.0f, usableW - indent), 26_px } },
				"", isSel ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt, hierarchyWindowScroll.content, true, true
			);
			UI::SetBorder(row.entity, isSel ? 1.5f : 1.0f, isSel ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle, 3.0f);
			hierarchyRowEntities.Push({ id, row.entity });

			String prefix = (depth > 0u) ? String("|- ") : String();
			String rowName = prefix + (isPf ? "[P] " : "") + GetEntityDisplayName(id);
			Entity txt = UI::CreateText({ { 6_px, 0_px }, { Math::Max(40.0f, usableW - 12.0f - indent), 26_px } }, rowName, 11_px, false, true, isPf && !isSel ? EditorTheme::AccentBlue : EditorTheme::TextPrimary, row.entity);
			txt.GetComponent<UIText>().verticalCenter = true;
			txt.AddComponent<UIIgnoreHitTest>();

			row.interactable.onClickName = String(FORMAT, "EntEd_SelE_", i);
			UI::RegisterAction(row.interactable.onClickName, [id, orderedIds]() {
				const bool ctrl = Input::CtrlDown();
				const bool shift = Input::ShiftDown();
				if (ctrl)
				{
					ToggleEntitySelection(id);
				}
				else if (shift && selectedEntityId != U32_MAX)
				{
					const U64 a = orderedIds.Find(selectedEntityId);
					const U64 b = orderedIds.Find(id);
					if (a != U64_MAX && b != U64_MAX)
					{
						const U64 lo = Math::Min(a, b);
						const U64 hi = Math::Max(a, b);
						for (U64 k = lo; k <= hi; ++k)
						{
							AddEntityToSelection(orderedIds[k]);
						}
					}
					else
					{
						AddEntityToSelection(id);
					}
				}
				else
				{
					SelectSingleEntity(id);
				}
				if (activeTool != EditorTool::Entity)
				{
					SelectTool(EditorTool::Entity);
				}
				UI::SetActiveTab(entityTabBar.root, 0, false);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			});

			y += 30.0f;
		}
	}

	hierarchyDropIndicator = UI::CreatePanel({ { SidePad, 0_px }, { usableW, 2_px } }, { 0.32f, 0.72f, 1.0f, 1.0f }, hierarchyWindowScroll.content);
	hierarchyDropIndicator.AddComponent<UIIgnoreHitTest>();
	hierarchyDropIndicator.AddComponent<UIHidden>();
	Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id()).zIndex = 500;

	UI::CreateContainer({ { SidePad, y }, { usableW, 12_px } }, hierarchyWindowScroll.content).AddComponent<UIIgnoreHitTest>();
	UI::MarkNoSerialization(hierarchyWindowScroll.content, true);

	EditorUI::RestoreScrollOffset(hierarchyWindowScroll.viewport, savedHierarchyScrollY);
}

void Editor::CancelHierarchyDrag()
{
	hierarchyDragEntity = U32_MAX;
	hierarchyDraggingActive = false;
}

