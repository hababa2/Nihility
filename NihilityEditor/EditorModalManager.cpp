#include "EditorModalManager.hpp"

#include "Rendering/UI.hpp"

struct EditorModalEntry
{
	Function<void(Entity backdrop)> buildFn;
	Function<void()> onCloseFn;
	bool rebuildOnResize = true;
	bool registered = false;
};

static constexpr U32 kModalCount = static_cast<U32>(EditorModalId::Count);
static EditorModalEntry gModals[kModalCount]{};
static Entity gBackdrop{};
static EditorModalId gActiveModal = EditorModalId::None;
static bool gActiveDirty = false;

void EditorModalManager::Initialize(Entity editorRoot)
{
	gActiveModal = EditorModalId::None;
	gActiveDirty = false;
	gBackdrop = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.64f }, editorRoot);
	gBackdrop.AddComponent<UIHidden>();
	UI::MarkNoSerialization(gBackdrop, true);
}

void EditorModalManager::Shutdown()
{
	Close();
	for (U32 i = 0; i < kModalCount; ++i)
	{
		gModals[i] = {};
	}
	gBackdrop = {};
}

void EditorModalManager::Register(
	EditorModalId id,
	Function<void(Entity backdrop)> buildFn,
	Function<void()> onCloseFn,
	bool rebuildOnResize)
{
	const U32 idx = static_cast<U32>(id);
	if (idx == 0 || idx >= kModalCount) { return; }
	gModals[idx].buildFn = Move(buildFn);
	gModals[idx].onCloseFn = Move(onCloseFn);
	gModals[idx].rebuildOnResize = rebuildOnResize;
	gModals[idx].registered = true;
}

static void RebuildActiveModalNow()
{
	const U32 idx = static_cast<U32>(gActiveModal);
	if (idx == 0 || idx >= kModalCount || !gModals[idx].registered || !gModals[idx].buildFn)
	{
		EditorModalManager::Close();
		return;
	}
	if (!gBackdrop.Valid() || !Registry::IsAlive(gBackdrop.Id())) { return; }

	const EditorModalId target = gActiveModal;
	gActiveDirty = false;
	gModals[idx].buildFn(gBackdrop);

	// Only bring to front if the build callback didn't close or switch modals
	if (gActiveModal == target && gBackdrop.Valid() && Registry::IsAlive(gBackdrop.Id()))
	{
		UI::MarkNoSerialization(gBackdrop, true);
		UI::SetHidden(gBackdrop, false);
		UI::BringWindowToFront(gBackdrop.Id());
	}
}

void EditorModalManager::Open(EditorModalId id)
{
	const U32 idx = static_cast<U32>(id);
	if (idx == 0 || idx >= kModalCount || !gModals[idx].registered) { return; }
	if (!gBackdrop.Valid() || !Registry::IsAlive(gBackdrop.Id())) { return; }

	if (gActiveModal != EditorModalId::None && gActiveModal != id)
	{
		const U32 prevIdx = static_cast<U32>(gActiveModal);
		if (prevIdx < kModalCount && gModals[prevIdx].onCloseFn)
		{
			gModals[prevIdx].onCloseFn();
		}
	}

	UI::CloseColorPickerPopup();
	gActiveModal = id;
	gActiveDirty = false;
	UI::SetHidden(gBackdrop, false);
	RebuildActiveModalNow();
}

void EditorModalManager::Close()
{
	if (gActiveModal == EditorModalId::None)
	{
		if (gBackdrop.Valid() && Registry::IsAlive(gBackdrop.Id()))
		{
			UI::SetHidden(gBackdrop, true);
		}
		return;
	}

	const U32 prevIdx = static_cast<U32>(gActiveModal);
	gActiveModal = EditorModalId::None;
	gActiveDirty = false;

	if (prevIdx < kModalCount && gModals[prevIdx].onCloseFn)
	{
		gModals[prevIdx].onCloseFn();
	}

	UI::ClearFocus();
	UI::CloseColorPickerPopup();
	if (gBackdrop.Valid() && Registry::IsAlive(gBackdrop.Id()))
	{
		UI::DestroyChildren(gBackdrop);
		UI::SetHidden(gBackdrop, true);
	}
}

void EditorModalManager::MarkDirty(EditorModalId id)
{
	if (gActiveModal == id)
	{
		gActiveDirty = true;
	}
}

void EditorModalManager::OnResize()
{
	if (gActiveModal == EditorModalId::None) { return; }
	const U32 idx = static_cast<U32>(gActiveModal);
	if (idx >= kModalCount || !gModals[idx].registered) { return; }

	if (gModals[idx].rebuildOnResize)
	{
		gActiveDirty = true;
		return;
	}

	// Re-center existing modal card in place without discarding text inputs
	if (gBackdrop.Valid() && Registry::IsAlive(gBackdrop.Id()) && Registry::HasComponent<UIHierarchy>(gBackdrop.Id()))
	{
		const Vector<Entity>& children = Registry::GetComponent<UIHierarchy>(gBackdrop.Id()).children;
		if (!children.Empty() && children[0].Valid() && Registry::IsAlive(children[0].Id()) &&
			Registry::HasComponent<UIRect>(children[0].Id()))
		{
			const Vector2 win = UI::WindowSize();
			UIRect& r = Registry::GetComponent<UIRect>(children[0].Id());
			const F32 cardW = (r.size.x.value > 0.0f) ? r.size.x.value : r.resolvedSize.x;
			const F32 cardH = (r.size.y.value > 0.0f) ? r.size.y.value : r.resolvedSize.y;
			r.pos.x = UIValue(Math::FloorF((win.x - cardW) * 0.5f));
			r.pos.y = UIValue(Math::FloorF((win.y - cardH) * 0.5f));
		}
	}
}

void EditorModalManager::Update()
{
	if (gActiveModal != EditorModalId::None && gActiveDirty)
	{
		RebuildActiveModalNow();
	}
}

bool EditorModalManager::IsOpen()
{
	return gActiveModal != EditorModalId::None;
}

bool EditorModalManager::IsOpen(EditorModalId id)
{
	return gActiveModal == id;
}

EditorModalId EditorModalManager::ActiveModal()
{
	return gActiveModal;
}

Entity EditorModalManager::Backdrop()
{
	return gBackdrop;
}

