#include "UI.hpp"
#include "UILanguage.hpp"

#include "Nihility.hpp"
#include "Platform/Platform.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Platform/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Systems/DevConsole.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Font.hpp"
#include "Rendering/VulkanInclude.hpp"
#include "vma/vk_mem_alloc.h"
#include "enkiTS/TaskScheduler.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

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
U32 UI::currentOverlayZ = 100000;
U64 UI::nextAutoActionId = 1;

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
	Registry::RegisterComponent<UIColorPicker>();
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

enum class UIBindingKind : U8
{
	Checkbox = 0,
	Slider,
	Text,
	PanelColor,
	ColorPicker,
	Hidden
};

struct UIBinding
{
	U32 entityId = U32_MAX;
	UIBindingKind kind = UIBindingKind::Checkbox;
	bool isProjectScoped = false;
	Function<bool()> boolGetter;
	Function<F32()> floatGetter;
	Function<String()> textGetter;
	Function<Color()> colorGetter;
};

static Vector<UIBinding> gUIBindings;

void UI::Shutdown()
{
	Logger::Trace("Shutting Down UI System...");
	CloseColorPickerPopup();
	UILayout::ClearLayoutComponents();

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
	gUIBindings.Clear();
}

void UI::BindCheckbox(Entity checkboxEntity, Function<bool()> getter, bool isProjectScoped)
{
	if (!checkboxEntity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == checkboxEntity.Id() && b.kind == UIBindingKind::Checkbox)
		{
			b.boolGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = checkboxEntity.Id();
	b.kind = UIBindingKind::Checkbox;
	b.isProjectScoped = isProjectScoped;
	b.boolGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::BindSlider(Entity sliderEntity, Function<F32()> getter, bool isProjectScoped)
{
	if (!sliderEntity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == sliderEntity.Id() && b.kind == UIBindingKind::Slider)
		{
			b.floatGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = sliderEntity.Id();
	b.kind = UIBindingKind::Slider;
	b.isProjectScoped = isProjectScoped;
	b.floatGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::BindText(Entity textEntity, Function<String()> getter, bool isProjectScoped)
{
	if (!textEntity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == textEntity.Id() && b.kind == UIBindingKind::Text)
		{
			b.textGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = textEntity.Id();
	b.kind = UIBindingKind::Text;
	b.isProjectScoped = isProjectScoped;
	b.textGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::BindPanelColor(Entity panelEntity, Function<Color()> getter, bool isProjectScoped)
{
	if (!panelEntity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == panelEntity.Id() && b.kind == UIBindingKind::PanelColor)
		{
			b.colorGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = panelEntity.Id();
	b.kind = UIBindingKind::PanelColor;
	b.isProjectScoped = isProjectScoped;
	b.colorGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::BindColorPicker(Entity pickerEntity, Function<Color()> getter, bool isProjectScoped)
{
	if (!pickerEntity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == pickerEntity.Id() && b.kind == UIBindingKind::ColorPicker)
		{
			b.colorGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = pickerEntity.Id();
	b.kind = UIBindingKind::ColorPicker;
	b.isProjectScoped = isProjectScoped;
	b.colorGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::BindHidden(Entity entity, Function<bool()> getter, bool isProjectScoped)
{
	if (!entity.Valid() || !getter) { return; }
	for (UIBinding& b : gUIBindings)
	{
		if (b.entityId == entity.Id() && b.kind == UIBindingKind::Hidden)
		{
			b.boolGetter = Move(getter);
			b.isProjectScoped = isProjectScoped;
			return;
		}
	}
	UIBinding b{};
	b.entityId = entity.Id();
	b.kind = UIBindingKind::Hidden;
	b.isProjectScoped = isProjectScoped;
	b.boolGetter = Move(getter);
	gUIBindings.Push(Move(b));
}

void UI::Unbind(Entity entity)
{
	if (!entity.Valid()) { return; }
	const U32 targetId = entity.Id();
	gUIBindings.RemoveAll([targetId](const UIBinding& b) { return b.entityId == targetId; });
}

void UI::UnloadProjectBindings()
{
	gUIBindings.RemoveAll([](const UIBinding& b) { return b.isProjectScoped; });
}

void UI::SyncBindingsAndWidgets()
{
	// 1. Evaluate programmatic data bindings and prune dead entities
	for (I64 i = static_cast<I64>(gUIBindings.Size()) - 1; i >= 0; --i)
	{
		UIBinding& b = gUIBindings[static_cast<U64>(i)];
		if (!Registry::IsAlive(b.entityId))
		{
			gUIBindings.RemoveSwap(static_cast<U64>(i));
			continue;
		}

		switch (b.kind)
		{
		case UIBindingKind::Checkbox:
			if (b.boolGetter && Registry::HasComponent<UICheckbox>(b.entityId))
			{
				Registry::GetComponent<UICheckbox>(b.entityId).checked = b.boolGetter();
			}
			break;
		case UIBindingKind::Slider:
			if (b.floatGetter && Registry::HasComponent<UISlider>(b.entityId))
			{
				UISlider& sl = Registry::GetComponent<UISlider>(b.entityId);
				if (!sl.isDragging)
				{
					sl.value = Math::Clamp(b.floatGetter(), sl.minValue, sl.maxValue);
				}
			}
			break;
		case UIBindingKind::Text:
			if (b.textGetter && Registry::HasComponent<UIText>(b.entityId))
			{
				UIText& txt = Registry::GetComponent<UIText>(b.entityId);
				String next = b.textGetter();
				if (txt.text != next)
				{
					txt.text = Move(next);
					txt.cachedLayoutWidth = -1.0f;
				}
			}
			break;
		case UIBindingKind::PanelColor:
			if (b.colorGetter && Registry::HasComponent<UIPanel>(b.entityId))
			{
				const Color nextColor = b.colorGetter();
				UIPanel& panel = Registry::GetComponent<UIPanel>(b.entityId);
				const bool colorChanged =
					panel.color.r != nextColor.r || panel.color.g != nextColor.g ||
					panel.color.b != nextColor.b || panel.color.a != nextColor.a;
				if (colorChanged)
				{
					panel.color = nextColor;
					if (Registry::HasComponent<UIInteractable>(b.entityId) &&
						Registry::GetSet<UIHierarchy>().Has(b.entityId))
					{
						const Color textColor = nextColor.GetContrastTextColor();
						for (Entity child : Registry::GetComponent<UIHierarchy>(b.entityId).children)
						{
							if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
							{
								Registry::GetComponent<UIText>(child.Id()).color = textColor;
							}
						}
					}
				}
			}
			break;
		case UIBindingKind::ColorPicker:
			if (b.colorGetter && Registry::HasComponent<UIColorPicker>(b.entityId))
			{
				const Color nextColor = b.colorGetter();
				const Color curColor = Registry::GetComponent<UIColorPicker>(b.entityId).color;
				if (curColor.r != nextColor.r || curColor.g != nextColor.g ||
					curColor.b != nextColor.b || curColor.a != nextColor.a)
				{
					SetColorPickerColorById(b.entityId, nextColor, false);
				}
			}
			break;
		case UIBindingKind::Hidden:
			if (b.boolGetter)
			{
				const bool shouldHide = b.boolGetter();
				const bool isHidden = Registry::HasComponent<UIHidden>(b.entityId);
				if (shouldHide && !isHidden) { Registry::AddComponent<UIHidden>(b.entityId); }
				else if (!shouldHide && isHidden) { Registry::RemoveComponent<UIHidden>(b.entityId); }
			}
			break;
		}
	}

	// 2. Keep all UICheckbox visuals automatically in sync with their checked state
	ComponentView<UICheckbox> cbView = Registry::View<UICheckbox>();
	for (U32 i = 0; i < cbView.Size(); ++i)
	{
		const U32 id = cbView.GetEntity(i);
		const UICheckbox& cb = Registry::GetComponent<UICheckbox>(id);
		if (Registry::HasComponent<UIPanel>(id))
		{
			Registry::GetComponent<UIPanel>(id).color = cb.checked ? cb.checkedColor : cb.uncheckedColor;
		}
		if (cb.checkMarkEntity != U32_MAX && Registry::IsAlive(cb.checkMarkEntity) &&
			Registry::HasComponent<UIPanel>(cb.checkMarkEntity))
		{
			Registry::GetComponent<UIPanel>(cb.checkMarkEntity).color.a = cb.checked ? 1.0f : 0.0f;
		}
	}
}

void UI::Update()
{
	{
		NH_PROFILE_CPU_SCOPE("UI::SyncLayoutComponents", ProfilerColors::Amethyst);
		UILayout::SyncLayoutComponents();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::ResolveUnits", ProfilerColors::Carrot);
		ResolveUnits();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::UpdateInput", ProfilerColors::SunFlower);
		UpdateInput();
	}
	{
		NH_PROFILE_CPU_SCOPE("UI::SyncWidgets", ProfilerColors::Turquoise);
		SyncBindingsAndWidgets();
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


static void UpdateWindowZRecursive(U32 id, U32& baseZ)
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

static void AssignZOrderRecursive(SparseSet<UIHierarchy>& hierarchySet, U32 id, U32 z)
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

void UI::BringWindowToFront(U32 windowId)
{
	currentGlobalZ += 100;
	U32 baseZ = currentGlobalZ;
	UpdateWindowZRecursive(windowId, baseZ);
	currentGlobalZ = baseZ;
}

void UI::BringOverlayToFront(U32 rootId)
{
	currentOverlayZ = Math::Max(currentOverlayZ + 100u, currentGlobalZ + 100000u);
	U32 baseZ = currentOverlayZ;
	UpdateWindowZRecursive(rootId, baseZ);
	currentOverlayZ = baseZ;
	if (currentOverlayZ > 1000000000u) { currentOverlayZ = Math::Max(100000u, currentGlobalZ + 100000u); }
}

String UI::GenerateActionName(StringView prefix)
{
	return String(FORMAT, prefix, "_", nextAutoActionId++);
}

void UI::SetHidden(Entity entity, bool hidden)
{
	if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { return; }
	const bool has = Registry::HasComponent<UIHidden>(entity.Id());
	if (hidden && !has) { Registry::AddComponent<UIHidden>(entity.Id()); }
	if (!hidden && has) { Registry::RemoveComponent<UIHidden>(entity.Id()); }
}

void UI::SetBorder(Entity entity, F32 thickness, const Color& color, F32 radius)
{
	if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIPanel>(entity.Id())) { return; }
	UIPanel& panel = Registry::GetComponent<UIPanel>(entity.Id());
	panel.borderThickness = thickness;
	panel.borderColor = color;
	if (radius >= 0.0f) { panel.cornerRadius = radius; }
}

void UI::SetRectPixels(Entity entity, F32 x, F32 y, F32 w, F32 h)
{
	if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIRect>(entity.Id())) { return; }
	UIRect& r = Registry::GetComponent<UIRect>(entity.Id());
	r.pos = { UIValue(x), UIValue(y) };
	r.size = { UIValue(Math::Max(0.0f, w)), UIValue(Math::Max(0.0f, h)) };
}

void UI::SetButtonColor(Entity btnEntity, const Color& bgColor)
{
	if (!btnEntity.Valid() || !Registry::IsAlive(btnEntity.Id())) { return; }
	if (Registry::HasComponent<UIPanel>(btnEntity.Id()))
	{
		Registry::GetComponent<UIPanel>(btnEntity.Id()).color = bgColor;
	}
	if (Registry::GetSet<UIHierarchy>().Has(btnEntity.Id()))
	{
		const Color contrast = bgColor.GetContrastTextColor();
		for (Entity child : Registry::GetComponent<UIHierarchy>(btnEntity.Id()).children)
		{
			if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
			{
				Registry::GetComponent<UIText>(child.Id()).color = contrast;
			}
		}
	}
}

void UI::SetCheckboxVisual(Entity cbEntity, bool checked)
{
	if (!cbEntity.Valid() || !Registry::IsAlive(cbEntity.Id()) || !Registry::HasComponent<UICheckbox>(cbEntity.Id())) { return; }
	UICheckbox& cb = Registry::GetComponent<UICheckbox>(cbEntity.Id());
	cb.checked = checked;
	if (Registry::HasComponent<UIPanel>(cbEntity.Id()))
	{
		Registry::GetComponent<UIPanel>(cbEntity.Id()).color = checked ? cb.checkedColor : cb.uncheckedColor;
	}
	if (cb.checkMarkEntity != U32_MAX && Registry::IsAlive(cb.checkMarkEntity) && Registry::HasComponent<UIPanel>(cb.checkMarkEntity))
	{
		Registry::GetComponent<UIPanel>(cb.checkMarkEntity).color.a = checked ? 1.0f : 0.0f;
	}
}

void UI::MarkNoSerialization(Entity root, bool markAsEditorElement)
{
	if (!root.Valid() || !Registry::IsAlive(root.Id())) { return; }
	if (!Registry::HasComponent<NoSerialization>(root.Id()))
	{
		Registry::AddComponent<NoSerialization>(root.Id());
	}
	if (markAsEditorElement && !Registry::HasComponent<UIEditorElement>(root.Id()))
	{
		Registry::AddComponent<UIEditorElement>(root.Id());
	}
	if (Registry::GetSet<UIHierarchy>().Has(root.Id()))
	{
		for (Entity child : Registry::GetComponent<UIHierarchy>(root.Id()).children)
		{
			MarkNoSerialization(child, markAsEditorElement);
		}
	}
}

bool UI::IsPointInEntity(Entity entity, const Vector2& point, bool respectScissor)
{
	if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIRect>(entity.Id())) { return false; }
	const UIRect& rect = Registry::GetComponent<UIRect>(entity.Id());
	if (rect.cascadedHidden || rect.resolvedSize.x <= 0.0f || rect.resolvedSize.y <= 0.0f) { return false; }
	if (respectScissor)
	{
		const Scissor sc = GetAbsoluteScissor(entity.Id());
		if (point.x < sc.offset.x || point.x > sc.offset.x + sc.extent.x ||
			point.y < sc.offset.y || point.y > sc.offset.y + sc.extent.y)
		{
			return false;
		}
	}
	const Vector2 pos = GetAbsoluteUIPosition(entity.Id());
	return point.x >= pos.x && point.x <= (pos.x + rect.resolvedSize.x) &&
		point.y >= pos.y && point.y <= (pos.y + rect.resolvedSize.y);
}

bool UI::PointInRect(const Vector2& point, const Vector2& pos, const Vector2& size)
{
	return point.x >= pos.x && point.x <= (pos.x + size.x) &&
		point.y >= pos.y && point.y <= (pos.y + size.y);
}

String UI::FormatFloat(F32 value, I32 decimals)
{
	if (std::abs(value) < 1e-5f) { value = 0.0f; }
	char buf[64]{};
	if (decimals <= 0) { std::snprintf(buf, sizeof(buf), "%.0f", value); }
	else if (decimals == 1) { std::snprintf(buf, sizeof(buf), "%.1f", value); }
	else if (decimals == 2) { std::snprintf(buf, sizeof(buf), "%.2f", value); }
	else { std::snprintf(buf, sizeof(buf), "%.3f", value); }
	return String(buf);
}

bool UI::TryParseFloat(StringView text, F32& outValue)
{
	if (text.Empty() || text == "-" || text == "." || text == "-.") { return false; }
	String tmp(text);
	char* end = nullptr;
	const F32 v = std::strtof(tmp.CStr(), &end);
	if (end == tmp.CStr()) { return false; }
	outValue = v;
	return true;
}

Entity UI::CreateLabel(const UIRectDef& def, const String& text, F32 fontSize, const Color& color, Entity parent, bool center, bool vCenter, bool noSerialization)
{
	Entity lbl = CreateText(def, text, UIValue(fontSize), false, center, color, parent);
	if (noSerialization) { lbl.AddComponent<NoSerialization>(); }
	UIText& t = lbl.GetComponent<UIText>();
	t.verticalCenter = vCenter;
	if (center) { t.alignment = TextAlignment::Center; }
	lbl.AddComponent<UIIgnoreHitTest>();
	return lbl;
}

Entity UI::CreateDivider(const UIRectDef& def, const Color& color, Entity parent, bool noSerialization)
{
	Entity line = CreatePanel(def, color, parent);
	if (noSerialization) { line.AddComponent<NoSerialization>(); }
	line.AddComponent<UIIgnoreHitTest>();
	return line;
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

	gUIBindings.RemoveAll([targetModule](const UIBinding& b) {
		if (b.isProjectScoped) { return true; }
		const void* addrs[4] = {
			b.boolGetter.CodeAddress(),
			b.floatGetter.CodeAddress(),
			b.textGetter.CodeAddress(),
			b.colorGetter.CodeAddress()
		};
		for (const void* addr : addrs)
		{
			if (!addr) { continue; }
			HMODULE ownerModule = nullptr;
			if (GetModuleHandleExW(
				GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCWSTR>(addr),
				&ownerModule) && ownerModule == targetModule)
			{
				return true;
			}
		}
		return false;
	});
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
	if (DevConsole::WantsKeyboardInput()) { return true; }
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

	ComponentView<UIColorPicker> colorView = Registry::View<UIColorPicker>();
	for (U32 i = 0; i < colorView.Size(); ++i)
	{
		UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(colorView.GetEntity(i));
		if (!cp.onColorChangedName.Empty()) { candidateNames.Remove(cp.onColorChangedName); }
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
			if (Registry::HasComponent<UIColorPicker>(id))
			{
				const UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(id);
				if (!cp.onColorChangedName.Empty()) { candidateActions.Insert(cp.onColorChangedName); }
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
