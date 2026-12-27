#include "UI.hpp"

#include "Nihility.hpp"
#include "Platform/Platform.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Platform/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Font.hpp"
#include "Rendering/VulkanInclude.hpp"
#include "vma/vk_mem_alloc.h"
#include "enkiTS/TaskScheduler.h"

#include <cctype>

void UIText::Deserialize(DataReader& reader)
{
	text = reader.ReadString();

	String fontName = reader.ReadString();
	font = fontName.Empty() ? UI::GetFont() : Resources::Load<Font>(fontName);
	if (!font) { font = UI::GetFont(); }

	reader.Read(color);
	reader.Read(alignment);
	reader.Read(boldness);
	reader.Read(fontSize);
	reader.Read(wrapText);
	reader.Read(autoFit);
	reader.Read(minAutoFitSize);

	wrappedText.Clear();
	cachedLayoutWidth = -1.0f;
}

void UITextInput::Deserialize(DataReader& reader)
{
	text = reader.ReadString();
	hintText = reader.ReadString();

	String fontName = reader.ReadString();
	font = fontName.Empty() ? UI::GetFont() : Resources::Load<Font>(fontName);
	if (!font) { font = UI::GetFont(); }

	reader.Read(textEntity);
	reader.Read(caretEntity);
	reader.Read(caretIndex);
	reader.Read(type);

	caretIndex = Math::Min(caretIndex, (U32)text.Length());
	selectionAnchor = caretIndex;
	selectionEntity = U32_MAX;
	scrollOffset = 0.0f;
	caretBlinkResetTime = 0.0;
	isFocused = false;
	isSelecting = false;
}

U32 UI::panelBufferCapacity[MaxFramesInFlight] = {};
U32 UI::textBufferCapacity[MaxFramesInFlight] = {};

U32 UI::currentGlobalZ = 100;

Shader UI::uiShader;
Buffer UI::uiVertexBuffers[MaxFramesInFlight];
Buffer UI::uiIndexBuffers[MaxFramesInFlight];

Shader UI::textShader;
Buffer UI::textVertexBuffers[MaxFramesInFlight];
Buffer UI::textIndexBuffers[MaxFramesInFlight];

Vector<UIDrawCmd> UI::drawCommands[MaxFramesInFlight];

std::shared_ptr<Font> UI::font;

U32 UI::focusedEntity = U32_MAX;
U32 UI::hoveredEntity = U32_MAX;
U32 UI::activeEntity = U32_MAX;
bool UI::cursorChanged = false;
bool UI::navigationActive = false;
F32 UI::navRepeatTimer = 0.0f;

Hashmap<String, Function<void()>> UI::registeredActions;
U32 UI::actionDispatchDepth = 0;
Vector<String> UI::deferredUnregisters;

bool UI::Initialize()
{
	Logger::Trace("Initializing UI System...");

	font = Resources::Load<Font>("engine://fonts/arial.nhfont");

	uiShader.Create("engine://shaders/ui.slang");
	textShader.Create("engine://shaders/text.slang");

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		panelBufferCapacity[i] = 0;
		textBufferCapacity[i] = 0;
		EnsurePanelBufferCapacity(i, InitialPanelCapacity);
		EnsureTextBufferCapacity(i, InitialCharacterCapacity);
	}

	Registry::RegisterComponent<UIRect>();
	Registry::RegisterComponent<UIHierarchy>();
	Registry::RegisterComponent<UIPanel>();
	Registry::RegisterComponent<UIInteractable>();
	Registry::RegisterComponent<UIIgnoreHitTest>();
	Registry::RegisterComponent<UIHidden>();
	Registry::RegisterComponent<UIEditorElement>();
	Registry::RegisterComponent<UIWindow>();
	Registry::RegisterComponent<UIResizable>();
	Registry::RegisterComponent<UIScrollArea>();
	Registry::RegisterComponent<UIClipMask>();
	Registry::RegisterComponent<UIText>();
	Registry::RegisterComponent<UITextInput>();
	Registry::RegisterComponent<UICheckbox>();
	Registry::RegisterComponent<UISlider>();
	Registry::RegisterComponent<UILayoutGroup>();
	Registry::RegisterComponent<UICollapsibleSection>();
	Registry::RegisterComponent<UITabBar>();
	Registry::RegisterComponentUpdate("UI", Update);

	return true;
}

void UI::EnsurePanelBufferCapacity(U32 frame, U32 requiredPanels)
{
	if (requiredPanels <= panelBufferCapacity[frame]) { return; }

	U32 newCapacity = Math::Max(InitialPanelCapacity, panelBufferCapacity[frame]);
	while (newCapacity < requiredPanels) { newCapacity *= 2; }

	if (panelBufferCapacity[frame] > 0)
	{
		Renderer::DestroyBuffer(uiVertexBuffers[frame]);
		Renderer::DestroyBuffer(uiIndexBuffers[frame]);
	}

	uiVertexBuffers[frame] = Renderer::CreateBuffer(
		sizeof(UIVertex) * 4 * newCapacity,
		VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		VMA_MEMORY_USAGE_CPU_TO_GPU
	);

	uiIndexBuffers[frame] = Renderer::CreateBuffer(
		sizeof(U32) * 6 * newCapacity,
		VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
		VMA_MEMORY_USAGE_CPU_TO_GPU
	);

	panelBufferCapacity[frame] = newCapacity;
}

void UI::EnsureTextBufferCapacity(U32 frame, U32 requiredChars)
{
	if (requiredChars <= textBufferCapacity[frame]) { return; }

	U32 newCapacity = Math::Max(InitialCharacterCapacity, textBufferCapacity[frame]);
	while (newCapacity < requiredChars) { newCapacity *= 2; }

	if (textBufferCapacity[frame] > 0)
	{
		Renderer::DestroyBuffer(textVertexBuffers[frame]);
		Renderer::DestroyBuffer(textIndexBuffers[frame]);
	}

	textVertexBuffers[frame] = Renderer::CreateBuffer(
		sizeof(TextVertex) * 4 * newCapacity,
		VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		VMA_MEMORY_USAGE_CPU_TO_GPU
	);

	textIndexBuffers[frame] = Renderer::CreateBuffer(
		sizeof(U32) * 6 * newCapacity,
		VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
		VMA_MEMORY_USAGE_CPU_TO_GPU
	);

	textBufferCapacity[frame] = newCapacity;
}

void UI::Shutdown()
{
	Logger::Trace("Shutting Down UI System...");

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		Renderer::DestroyBuffer(uiVertexBuffers[i]);
		Renderer::DestroyBuffer(uiIndexBuffers[i]);
		Renderer::DestroyBuffer(textVertexBuffers[i]);
		Renderer::DestroyBuffer(textIndexBuffers[i]);
	}

	font.reset();
	uiShader.Destroy();
	textShader.Destroy();
	registeredActions.Clear();
	deferredUnregisters.Clear();
}

void UI::Update()
{
	{
		NH_PROFILE_CPU_SCOPE("UI::ResolveUnits", ProfilerColors::Carrot);
		ResolveUnits();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::UpdateInput", ProfilerColors::SunFlower);
		UpdateInput();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::UpdateLayouts", ProfilerColors::Orange);
		UpdateLayouts();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::UpdateVisuals", ProfilerColors::Pumpkin);
		UpdateVisuals();
	}
}


namespace
{
	void UpdateWindowZRecursive(U32 id, U32& baseZ)
	{
		if (Registry::HasComponent<UIRect>(id))
		{
			Registry::GetComponent<UIRect>(id).zIndex = baseZ++;
		}

		if (Registry::GetSet<UIHierarchy>().Has(id))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(id).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()))
				{
					UpdateWindowZRecursive(child.Id(), baseZ);
				}
			}
		}
	}

	void AssignZOrderRecursive(SparseSet<UIHierarchy>& hierarchySet, U32 id, U32 z)
	{
		if (Registry::HasComponent<UIRect>(id))
		{
			Registry::GetComponent<UIRect>(id).zIndex = z;
		}

		if (hierarchySet.Has(id))
		{
			for (Entity child : hierarchySet.Get(id).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()))
				{
					AssignZOrderRecursive(hierarchySet, child.Id(), z + 1);
				}
			}
		}
	}
}

void UI::BringWindowToFront(U32 windowId)
{
	currentGlobalZ += 100;
	U32 baseZ = currentGlobalZ;
	UpdateWindowZRecursive(windowId, baseZ);
}

void UI::RegisterAction(const String& name, Function<void()> callback)
{
	if (name.Empty()) { return; }

	if (!deferredUnregisters.Empty())
	{
		deferredUnregisters.RemoveAll([&](const String& pending) { return pending == name; });
	}

	registeredActions[name] = Move(callback);
}

void UI::UnregisterAction(const String& name)
{
	if (name.Empty()) { return; }

	if (actionDispatchDepth > 0)
	{
		deferredUnregisters.Push(name);
	}
	else
	{
		registeredActions.Remove(name);
	}
}

void UI::UnloadModuleActions(void* nativeModuleHandle)
{
	if (!nativeModuleHandle) { return; }

	const HMODULE targetModule = static_cast<HMODULE>(nativeModuleHandle);
	Vector<String> toRemove;

	for (const Hashmap<String, Function<void()>>::Entry& entry : registeredActions)
	{
		const void* addr = entry.value.CodeAddress();
		if (!addr) { continue; }

		HMODULE ownerModule = nullptr;
		if (GetModuleHandleExW(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(addr),
			&ownerModule))
		{
			if (ownerModule == targetModule)
			{
				toRemove.Push(entry.key);
			}
		}
	}

	for (const String& name : toRemove)
	{
		registeredActions.Remove(name);
	}

	if (!deferredUnregisters.Empty() && !toRemove.Empty())
	{
		for (const String& name : toRemove)
		{
			deferredUnregisters.RemoveAll([&](const String& pending) { return pending == name; });
		}
	}
}

bool UI::IsEditorEntity(U32 entityId)
{
	if (entityId == U32_MAX || !Registry::IsAlive(entityId)) { return false; }
	if (Registry::HasComponent<UIEditorElement>(entityId)) { return true; }

	SparseSet<UIHierarchy>& hierarchySet = Registry::GetSet<UIHierarchy>();
	U32 currentId = entityId;
	U32 guard = 0;
	while (hierarchySet.Has(currentId) && guard < 64u)
	{
		++guard;
		Entity parent = hierarchySet.Get(currentId).parent;
		if (!parent.Valid() || parent.Id() == currentId || !Registry::IsAlive(parent.Id())) { break; }
		currentId = parent.Id();
		if (Registry::HasComponent<UIEditorElement>(currentId)) { return true; }
	}

	return false;
}

bool UI::GetViewportBoundsForEntity(U32 entityId, Vector2& outOrigin, Vector2& outSize)
{
	if (Nihility::IsEditorMode() && !IsEditorEntity(entityId))
	{
		if (Nihility::EditorHooks().getViewportRect)
		{
			if (Nihility::EditorHooks().getViewportRect(outOrigin, outSize))
			{
				return outSize.x > 0.0f && outSize.y > 0.0f;
			}
			outOrigin = { 0.0f, 0.0f };
			outSize = { 0.0f, 0.0f };
			return false;
		}
	}

	outOrigin = { 0.0f, 0.0f };
	outSize = WindowSize();
	return outSize.x > 0.0f && outSize.y > 0.0f;
}

void UI::FlushDeferredUnregisters()
{
	for (const String& name : deferredUnregisters)
	{
		registeredActions.Remove(name);
	}
	deferredUnregisters.Clear();
}

void UI::TriggerAction(const String& name)
{
	Function<void()>* action = registeredActions.Get(name);
	if (action && *action)
	{
		++actionDispatchDepth;
		(*action)();
		--actionDispatchDepth;

		if (actionDispatchDepth == 0 && !deferredUnregisters.Empty())
		{
			FlushDeferredUnregisters();
		}
	}
}


void UI::AttachToParent(Entity child, Entity parent)
{
	if (parent.Id() == U32_MAX || !Registry::IsAlive(parent.Id())) { return; }

	UIHierarchy& childHierarchy = child.AddComponent<UIHierarchy>();
	childHierarchy.parent = parent;

	if (!Registry::GetSet<UIHierarchy>().Has(parent.Id()))
	{
		parent.AddComponent<UIHierarchy>();
	}

	UIHierarchy& parentHierarchy = parent.GetComponent<UIHierarchy>();
	parentHierarchy.children.Push(child);

	if (Registry::HasComponent<NoSerialization>(parent.Id()) && !Registry::HasComponent<NoSerialization>(child.Id()))
	{
		child.AddComponent<NoSerialization>();
	}

	if (Registry::HasComponent<UIEditorElement>(parent.Id()) && !Registry::HasComponent<UIEditorElement>(child.Id()))
	{
		child.AddComponent<UIEditorElement>();
	}

	if (Registry::HasComponent<UIRect>(parent.Id()) && Registry::HasComponent<UIRect>(child.Id()))
	{
		U32 parentZ = parent.GetComponent<UIRect>().zIndex;
		child.GetComponent<UIRect>().zIndex = parentZ + 1;
	}
}


bool UI::HasTextFocus()
{
	return focusedEntity != U32_MAX && Registry::IsAlive(focusedEntity) && Registry::HasComponent<UITextInput>(focusedEntity);
}

void UI::ClearFocus()
{
	focusedEntity = U32_MAX;
	navigationActive = false;
}

U32 UI::FocusedEntity() { return focusedEntity; }
bool UI::IsNavigationActive() { return navigationActive; }

void UI::SetFocusedEntity(U32 entityId, bool showFocusRing)
{
	if (entityId != U32_MAX && Registry::IsAlive(entityId))
	{
		focusedEntity = entityId;
		navigationActive = showFocusRing;
		ScrollEntityIntoView(entityId);
	}
	else
	{
		ClearFocus();
	}
}

U32 UI::HoveredEntity() { return hoveredEntity; }
U32 UI::ActiveEntity() { return activeEntity; }

void UI::UnregisterUnusedActions(Hashset<String>& candidateNames)
{
	if (candidateNames.Empty()) { return; }

	ComponentView<UIInteractable> interactView = Registry::View<UIInteractable>();
	for (U32 i = 0; i < interactView.Size(); ++i)
	{
		U32 id = interactView.GetEntity(i);
		UIInteractable& interactable = Registry::GetComponent<UIInteractable>(id);

		if (!interactable.onClickName.Empty()) { candidateNames.Remove(interactable.onClickName); }
		if (!interactable.onHoverEnterName.Empty()) { candidateNames.Remove(interactable.onHoverEnterName); }
		if (!interactable.onHoverExitName.Empty()) { candidateNames.Remove(interactable.onHoverExitName); }

		if (candidateNames.Empty()) { return; }
	}

	ComponentView<UITextInput> inputView = Registry::View<UITextInput>();
	for (U32 i = 0; i < inputView.Size(); ++i)
	{
		UITextInput& inp = Registry::GetComponent<UITextInput>(inputView.GetEntity(i));
		if (!inp.onChangeName.Empty()) { candidateNames.Remove(inp.onChangeName); }
		if (!inp.onSubmitName.Empty()) { candidateNames.Remove(inp.onSubmitName); }
		if (candidateNames.Empty()) { return; }
	}

	ComponentView<UICheckbox> cbView = Registry::View<UICheckbox>();
	for (U32 i = 0; i < cbView.Size(); ++i)
	{
		UICheckbox& cb = Registry::GetComponent<UICheckbox>(cbView.GetEntity(i));
		if (!cb.onToggleName.Empty()) { candidateNames.Remove(cb.onToggleName); }
		if (candidateNames.Empty()) { return; }
	}

	ComponentView<UISlider> sliderView = Registry::View<UISlider>();
	for (U32 i = 0; i < sliderView.Size(); ++i)
	{
		UISlider& sl = Registry::GetComponent<UISlider>(sliderView.GetEntity(i));
		if (!sl.onValueChangedName.Empty()) { candidateNames.Remove(sl.onValueChangedName); }
		if (candidateNames.Empty()) { return; }
	}

	ComponentView<UICollapsibleSection> secView = Registry::View<UICollapsibleSection>();
	for (U32 i = 0; i < secView.Size(); ++i)
	{
		UICollapsibleSection& sec = Registry::GetComponent<UICollapsibleSection>(secView.GetEntity(i));
		if (!sec.onToggleName.Empty()) { candidateNames.Remove(sec.onToggleName); }
		if (candidateNames.Empty()) { return; }
	}

	ComponentView<UITabBar> tabView = Registry::View<UITabBar>();
	for (U32 i = 0; i < tabView.Size(); ++i)
	{
		UITabBar& tb = Registry::GetComponent<UITabBar>(tabView.GetEntity(i));
		if (!tb.onTabChangedName.Empty()) { candidateNames.Remove(tb.onTabChangedName); }
		if (candidateNames.Empty()) { return; }
	}

	for (const String& unusedName : candidateNames)
	{
		UnregisterAction(unusedName);
	}
}

void UI::RebuildZOrder()
{
	SparseSet<UIHierarchy>& hierarchySet = Registry::GetSet<UIHierarchy>();

	ComponentView<UIRect> view = Registry::View<UIRect>();
	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		bool isRoot = !hierarchySet.Has(id) || !hierarchySet.Get(id).parent.Valid();
		if (isRoot)
		{
			if (Registry::HasComponent<UIWindow>(id))
			{
				BringWindowToFront(id);
			}
			else
			{
				AssignZOrderRecursive(hierarchySet, id, 0);
			}
		}
	}
}

void UI::DestroyChildren(Entity parent)
{
	if (!parent.Valid() || !Registry::IsAlive(parent.Id())) { return; }

	Queue<Entity> traversal;
	Vector<Entity> toDestroy;
	Hashset<String> candidateActions;

	traversal.Push(parent);

	SparseSet<UIHierarchy>& hierarchySet = Registry::GetSet<UIHierarchy>();
	SparseSet<UIInteractable>& interactableSet = Registry::GetSet<UIInteractable>();

	while (!traversal.Empty())
	{
		Entity current = traversal.Front();
		traversal.Pop();

		U32 id = current.Id();

		if (hierarchySet.Has(id))
		{
			UIHierarchy& hierarchy = hierarchySet.Get(id);
			for (Entity child : hierarchy.children)
			{
				if (child.Valid())
				{
					traversal.Push(child);
				}
			}
			hierarchy.children.Clear();
		}

		if (id != parent.Id())
		{
			if (interactableSet.Has(id))
			{
				const UIInteractable& interactable = interactableSet.Get(id);
				if (!interactable.onClickName.Empty()) { candidateActions.Insert(interactable.onClickName); }
				if (!interactable.onHoverEnterName.Empty()) { candidateActions.Insert(interactable.onHoverEnterName); }
				if (!interactable.onHoverExitName.Empty()) { candidateActions.Insert(interactable.onHoverExitName); }
			}
			if (Registry::HasComponent<UITextInput>(id))
			{
				const UITextInput& inp = Registry::GetComponent<UITextInput>(id);
				if (!inp.onChangeName.Empty()) { candidateActions.Insert(inp.onChangeName); }
				if (!inp.onSubmitName.Empty()) { candidateActions.Insert(inp.onSubmitName); }
			}
			if (Registry::HasComponent<UICheckbox>(id))
			{
				const UICheckbox& cb = Registry::GetComponent<UICheckbox>(id);
				if (!cb.onToggleName.Empty()) { candidateActions.Insert(cb.onToggleName); }
			}
			if (Registry::HasComponent<UISlider>(id))
			{
				const UISlider& sl = Registry::GetComponent<UISlider>(id);
				if (!sl.onValueChangedName.Empty()) { candidateActions.Insert(sl.onValueChangedName); }
			}
			if (Registry::HasComponent<UICollapsibleSection>(id))
			{
				const UICollapsibleSection& sec = Registry::GetComponent<UICollapsibleSection>(id);
				if (!sec.onToggleName.Empty()) { candidateActions.Insert(sec.onToggleName); }
			}
			if (Registry::HasComponent<UITabBar>(id))
			{
				const UITabBar& tb = Registry::GetComponent<UITabBar>(id);
				if (!tb.onTabChangedName.Empty()) { candidateActions.Insert(tb.onTabChangedName); }
			}

			if (hoveredEntity == id) { hoveredEntity = U32_MAX; }
			if (activeEntity == id) { activeEntity = U32_MAX; }
			if (focusedEntity == id) { focusedEntity = U32_MAX; }

			toDestroy.Push(current);
		}
	}

	for (Entity& entity : toDestroy)
	{
		Registry::DestroyEntity(entity);
	}

	UnregisterUnusedActions(candidateActions);
}

std::shared_ptr<Font> UI::GetFont()
{
	return font;
}


Vector2 UI::WindowSize()
{
	if (Nihility::IsEditorMode())
	{
		return { (F32)Settings::WindowWidth(), (F32)Settings::WindowHeight() };
	}

	Vector4 area = Renderer::RenderArea();
	return { area.z, area.w };
}
