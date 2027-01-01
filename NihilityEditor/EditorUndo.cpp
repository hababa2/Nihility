#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Core/Time.hpp"
#include "Core/Logger.hpp"
#include "Physics/Tilemap.hpp"
#include "Components/Registry.hpp"
#include "Resources/Scene.hpp"

#include <cstring>

static constexpr U32 kMaxUndoHistory = 100;
static constexpr F64 kCoalesceWindowSec = 0.85;

enum class UndoEntryKind : U8
{
	Tiles = 0,
	Entities
};

struct TileUndoDelta
{
	I32 x = 0;
	I32 y = 0;
	U32 layer = 0;
	Tile before{};
	Tile after{};
};

struct UndoEntry
{
	U64 revisionId = 0;
	UndoEntryKind kind = UndoEntryKind::Tiles;
	String description;
	String coalesceKey;
	F64 timestamp = 0.0;

	Vector<TileUndoDelta> tileDeltas;

	Vector<U8> beforeEntityState;
	Vector<U8> afterEntityState;
	U32 beforeSelectedEntity = U32_MAX;
	U32 afterSelectedEntity = U32_MAX;
	Vector<U32> beforeSelectedEntities;
	Vector<U32> afterSelectedEntities;
	U32 beforeSelectedLight = U32_MAX;
	U32 afterSelectedLight = U32_MAX;
};

static Vector<UndoEntry> gUndoStack;
static Vector<UndoEntry> gRedoStack;
static U64 gNextUndoRevision = 1;
static U64 gSavedUndoRevision = 0;
static bool gSceneDirtyManual = false;

static U64 CurrentUndoRevision()
{
	return gUndoStack.Empty() ? 0 : gUndoStack.Back().revisionId;
}

// Active tile stroke transaction
static bool gTileTxActive = false;
static String gTileTxDesc;
static Vector<TileUndoDelta> gTileTxCells;
static Hashmap<U64, U32> gTileTxLookup;

// Active entity snapshot transaction
static bool gEntityTxActive = false;
static String gEntityTxDesc;
static String gEntityTxCoalesceKey;
static Vector<U8> gEntityTxBeforeBytes;
static U32 gEntityTxBeforeSelEntity = U32_MAX;
static Vector<U32> gEntityTxBeforeSelEntities;
static U32 gEntityTxBeforeSelLight = U32_MAX;

static inline U64 PackTileKey(I32 x, I32 y, U32 layer) noexcept
{
	const U64 ux = static_cast<U64>(static_cast<U32>(x)) & 0x3FFFFFFFULL;
	const U64 uy = static_cast<U64>(static_cast<U32>(y)) & 0x3FFFFFFFULL;
	const U64 ul = static_cast<U64>(layer & 0xFu);
	return (ul << 60) | (ux << 30) | uy;
}

static inline bool BytesEqual(const Vector<U8>& a, const Vector<U8>& b) noexcept
{
	if (a.Size() != b.Size()) { return false; }
	if (a.Empty()) { return true; }
	return std::memcmp(a.Data(), b.Data(), a.Size()) == 0;
}

static void RecordSingleCellBefore(I32 gx, I32 gy, U32 layer)
{
	if (layer >= (U32)TileLayer::Count) { return; }
	const U64 key = PackTileKey(gx, gy, layer);
	if (gTileTxLookup.Contains(key)) { return; }

	const Tile existing = Tilemap::GetTileAtGlobal(gx, gy, layer, false);
	gTileTxLookup[key] = static_cast<U32>(gTileTxCells.Size());
	gTileTxCells.Push({ gx, gy, layer, existing, existing });
}

static void ApplyTileDeltas(const Vector<TileUndoDelta>& deltas, bool useBefore)
{
	for (const TileUndoDelta& d : deltas)
	{
		Tile& dst = Tilemap::GetTileAtGlobal(d.x, d.y, d.layer, true);
		dst = useBefore ? d.before : d.after;
	}
	Tilemap::MarkAllChunksDirty();
}

static void PushUndoEntry(UndoEntry&& entry)
{
	entry.revisionId = gNextUndoRevision++;
	if (gUndoStack.Size() >= kMaxUndoHistory)
	{
		if (gUndoStack[0].revisionId == gSavedUndoRevision)
		{
			gSavedUndoRevision = U64_MAX;
		}
		gUndoStack.Remove(0);
	}
	gUndoStack.Push(Move(entry));
	gRedoStack.Clear();
}

bool Editor::CanUndo() { return !gUndoStack.Empty(); }
bool Editor::CanRedo() { return !gRedoStack.Empty(); }

bool Editor::IsSceneDirty()
{
	return gSceneDirtyManual || (CurrentUndoRevision() != gSavedUndoRevision);
}

void Editor::MarkSceneDirty()
{
	if (!gSceneDirtyManual)
	{
		gSceneDirtyManual = true;
		RefreshButtonHighlights();
	}
}

void Editor::MarkSceneClean()
{
	gSceneDirtyManual = false;
	gSavedUndoRevision = CurrentUndoRevision();
	RefreshButtonHighlights();
}

void Editor::ClearUndoHistory()
{
	gUndoStack.Clear();
	gRedoStack.Clear();
	gSavedUndoRevision = 0;
	gSceneDirtyManual = false;
	gTileTxActive = false;
	gTileTxDesc.Clear();
	gTileTxCells.Clear();
	gTileTxLookup.Clear();
	gEntityTxActive = false;
	gEntityTxDesc.Clear();
	gEntityTxCoalesceKey.Clear();
	gEntityTxBeforeBytes.Clear();
	RefreshButtonHighlights();
}

void Editor::BeginTileTransaction(StringView description)
{
	if (gTileTxActive) { EndTileTransaction(); }
	gTileTxActive = true;
	gTileTxDesc = String(description);
	gTileTxCells.Clear();
	gTileTxLookup.Clear();
}

void Editor::RecordTileCellBefore(I32 gx, I32 gy, U32 layer, bool includeNeighborsAndCollision)
{
	if (!gTileTxActive) { return; }

	if (includeNeighborsAndCollision && layer < (U32)TileLayer::Collision)
	{
		for (I32 dy = -1; dy <= 1; ++dy)
		{
			for (I32 dx = -1; dx <= 1; ++dx)
			{
				RecordSingleCellBefore(gx + dx, gy + dy, layer);
			}
		}
		RecordSingleCellBefore(gx, gy, (U32)TileLayer::Collision);
	}
	else
	{
		RecordSingleCellBefore(gx, gy, layer);
	}
}

void Editor::EndTileTransaction()
{
	if (!gTileTxActive) { return; }
	gTileTxActive = false;

	Vector<TileUndoDelta> changed;
	changed.Reserve(gTileTxCells.Size());

	for (TileUndoDelta& cell : gTileTxCells)
	{
		cell.after = Tilemap::GetTileAtGlobal(cell.x, cell.y, cell.layer, false);
		if (cell.before != cell.after)
		{
			changed.Push(cell);
		}
	}

	gTileTxCells.Clear();
	gTileTxLookup.Clear();

	if (changed.Empty()) { return; }

	UndoEntry entry{};
	entry.kind = UndoEntryKind::Tiles;
	entry.description = Move(gTileTxDesc);
	entry.timestamp = Time::AbsoluteTime();
	entry.tileDeltas = Move(changed);

	PushUndoEntry(Move(entry));
	RefreshButtonHighlights();
}

void Editor::BeginEntityTransaction(StringView description, StringView coalesceKey)
{
	if (gEntityTxActive) { EndEntityTransaction(); }

	gEntityTxActive = true;
	gEntityTxDesc = String(description);
	gEntityTxCoalesceKey = String(coalesceKey);
	gEntityTxBeforeSelEntity = selectedEntityId;
	gEntityTxBeforeSelEntities = selectedEntityIds;
	gEntityTxBeforeSelLight = selectedLightEntity;
	gEntityTxBeforeBytes.Clear();
	Registry::SaveStateToMemory(gEntityTxBeforeBytes);
}

void Editor::EndEntityTransaction()
{
	if (!gEntityTxActive) { return; }
	gEntityTxActive = false;

	Vector<U8> afterBytes;
	Registry::SaveStateToMemory(afterBytes);

	if (BytesEqual(gEntityTxBeforeBytes, afterBytes))
	{
		gEntityTxBeforeBytes.Clear();
		return;
	}

	const F64 now = Time::AbsoluteTime();

	// Coalesce consecutive rapid edits to the same inspector field / slider
	if (!gEntityTxCoalesceKey.Empty() && !gUndoStack.Empty())
	{
		UndoEntry& top = gUndoStack.Back();
		if (top.kind == UndoEntryKind::Entities &&
			top.coalesceKey == gEntityTxCoalesceKey &&
			(now - top.timestamp) <= kCoalesceWindowSec)
		{
			top.revisionId = gNextUndoRevision++;
			top.afterEntityState = Move(afterBytes);
			top.afterSelectedEntity = selectedEntityId;
			top.afterSelectedEntities = selectedEntityIds;
			top.afterSelectedLight = selectedLightEntity;
			top.timestamp = now;
			gRedoStack.Clear();
			gEntityTxBeforeBytes.Clear();
			RefreshButtonHighlights();
			return;
		}
	}

	UndoEntry entry{};
	entry.kind = UndoEntryKind::Entities;
	entry.description = Move(gEntityTxDesc);
	entry.coalesceKey = Move(gEntityTxCoalesceKey);
	entry.timestamp = now;
	entry.beforeEntityState = Move(gEntityTxBeforeBytes);
	entry.afterEntityState = Move(afterBytes);
	entry.beforeSelectedEntity = gEntityTxBeforeSelEntity;
	entry.afterSelectedEntity = selectedEntityId;
	entry.beforeSelectedEntities = Move(gEntityTxBeforeSelEntities);
	entry.afterSelectedEntities = selectedEntityIds;
	entry.beforeSelectedLight = gEntityTxBeforeSelLight;
	entry.afterSelectedLight = selectedLightEntity;

	PushUndoEntry(Move(entry));
	RefreshButtonHighlights();
}

void Editor::CancelEntityTransaction()
{
	gEntityTxActive = false;
	gEntityTxDesc.Clear();
	gEntityTxCoalesceKey.Clear();
	gEntityTxBeforeBytes.Clear();
}

void Editor::Undo()
{
	if (SceneManager::CurrentState() != EngineState::Editor) { return; }
	if (gTileTxActive) { EndTileTransaction(); }
	if (gEntityTxActive) { EndEntityTransaction(); }
	if (gUndoStack.Empty()) { return; }

	UndoEntry entry = Move(gUndoStack.Back());
	gUndoStack.Pop();

	const String label = entry.description;

	if (entry.kind == UndoEntryKind::Tiles)
	{
		ApplyTileDeltas(entry.tileDeltas, true);
	}
	else if (entry.kind == UndoEntryKind::Entities)
	{
		Hashmap<U32, U32> idRemap;
		Registry::LoadStateFromMemory(entry.beforeEntityState.Data(), entry.beforeEntityState.Size(), &idRemap);

		ClearEntitySelection();
		for (U32 oldId : entry.beforeSelectedEntities)
		{
			if (const U32* mapped = idRemap.Get(oldId))
			{
				AddEntityToSelection(*mapped);
			}
		}
		if (entry.beforeSelectedEntity != U32_MAX)
		{
			if (const U32* mapped = idRemap.Get(entry.beforeSelectedEntity))
			{
				AddEntityToSelection(*mapped);
			}
		}

		if (entry.beforeSelectedLight != U32_MAX)
		{
			const U32* mapped = idRemap.Get(entry.beforeSelectedLight);
			selectedLightEntity = mapped ? *mapped : U32_MAX;
		}
		else
		{
			selectedLightEntity = U32_MAX;
		}

		draggingEntity = false;
		draggingLight = false;
		entityPaletteDirty = true;
		lightPaletteDirty = true;
		hierarchyWindowDirty = true;
	}

	gRedoStack.Push(Move(entry));
	SetStatusToast("Undo: " + label, false, 2.5);
	RefreshButtonHighlights();
}

void Editor::Redo()
{
	if (SceneManager::CurrentState() != EngineState::Editor) { return; }
	if (gTileTxActive) { EndTileTransaction(); }
	if (gEntityTxActive) { EndEntityTransaction(); }
	if (gRedoStack.Empty()) { return; }

	UndoEntry entry = Move(gRedoStack.Back());
	gRedoStack.Pop();

	const String label = entry.description;

	if (entry.kind == UndoEntryKind::Tiles)
	{
		ApplyTileDeltas(entry.tileDeltas, false);
	}
	else if (entry.kind == UndoEntryKind::Entities)
	{
		Hashmap<U32, U32> idRemap;
		Registry::LoadStateFromMemory(entry.afterEntityState.Data(), entry.afterEntityState.Size(), &idRemap);

		ClearEntitySelection();
		for (U32 oldId : entry.afterSelectedEntities)
		{
			if (const U32* mapped = idRemap.Get(oldId))
			{
				AddEntityToSelection(*mapped);
			}
		}
		if (entry.afterSelectedEntity != U32_MAX)
		{
			if (const U32* mapped = idRemap.Get(entry.afterSelectedEntity))
			{
				AddEntityToSelection(*mapped);
			}
		}

		if (entry.afterSelectedLight != U32_MAX)
		{
			const U32* mapped = idRemap.Get(entry.afterSelectedLight);
			selectedLightEntity = mapped ? *mapped : U32_MAX;
		}
		else
		{
			selectedLightEntity = U32_MAX;
		}

		draggingEntity = false;
		draggingLight = false;
		entityPaletteDirty = true;
		lightPaletteDirty = true;
		hierarchyWindowDirty = true;
	}

	gUndoStack.Push(Move(entry));
	SetStatusToast("Redo: " + label, false, 2.5);
	RefreshButtonHighlights();
}

