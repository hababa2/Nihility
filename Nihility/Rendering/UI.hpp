#pragma once

#include "Defines.hpp"

#include "Shader.hpp"
#include "Buffer.hpp"
#include "Core/Function.hpp"
#include "Rendering/UIComponents.hpp"

#undef CreateWindow

struct VkCommandBuffer_T;

class NH_API UI
{
public:
	static Entity CreateContainer(const UIRectDef& def, Entity parent = {});
	static Entity CreatePanel(const UIRectDef& def, const Color& color, Entity parent = {});
	static Entity CreateText(const UIRectDef& def, const String& text, UIValue fontSize, bool wrapText = false, bool autoFit = false, const Color& color = { 0.0f, 0.0f, 0.0f, 1.0f }, Entity parent = {});
	static Entity CreateLabel(const UIRectDef& def, const String& text, F32 fontSize, const Color& color = { 0.93f, 0.93f, 0.96f, 1.0f }, Entity parent = {}, bool center = false, bool vCenter = true, bool noSerialization = false);
	static Entity CreateDivider(const UIRectDef& def, const Color& color = { 0.22f, 0.22f, 0.26f, 1.0f }, Entity parent = {}, bool noSerialization = false);
	static Entity CreateTextInput(const UIRectDef& def, Entity parent = {}, bool noSerialization = false);
	static Entity CreateTextInput(const UIRectDef& def, Function<void(const String&)> onChange, Function<void(const String&)> onSubmit = {}, Entity parent = {}, bool noSerialization = false);
	static Button CreateButton(const UIRectDef& def, const String& text, const Color& color = { 0.3f, 0.3f, 0.3f, 1.0f }, Entity parent = {}, bool defaultHoverEffect = true, bool noSerialization = false);
	static Button CreateButton(const UIRectDef& def, const String& text, Function<void()> onClick, const Color& color = { 0.3f, 0.3f, 0.3f, 1.0f }, Entity parent = {}, bool defaultHoverEffect = true, bool noSerialization = false);
	static Entity CreateWindow(const UIRectDef& def, const String& title, bool resizable = false, bool noSerialization = false);
	static WindowEntities CreateFloatingWindow(const UIRectDef& def, const String& title, bool resizable = true, bool noSerialization = false);
	static ScrollAreaEntities CreateScrollArea(const UIRectDef& def, Entity parent = {}, bool noSerialization = false);
	static Entity CreateCheckbox(const UIRectDef& def, const String& label, bool initialChecked = false, Entity parent = {}, bool noSerialization = false);
	static Entity CreateCheckbox(const UIRectDef& def, const String& label, bool initialChecked, Function<void(bool)> onToggle, Entity parent = {}, bool noSerialization = false);
	static Entity CreateSlider(const UIRectDef& def, F32 minVal, F32 maxVal, F32 initialVal, Entity parent = {}, bool noSerialization = false);
	static Entity CreateSlider(const UIRectDef& def, F32 minVal, F32 maxVal, F32 initialVal, Function<void(F32)> onValue, Entity parent = {}, bool noSerialization = false);
	static Entity CreateColorPicker(const UIRectDef& def, const Color& initialColor, bool showAlpha = true, Entity parent = {}, bool noSerialization = false, bool showHexLabel = true);
	static Entity CreateColorPicker(const UIRectDef& def, const Color& initialColor, bool showAlpha, Function<void(const Color&)> onColor, Entity parent = {}, bool noSerialization = false, bool showHexLabel = true);
	static void SetColorPickerColor(Entity pickerEntity, const Color& color, bool triggerCallback = false);
	static Color GetColorPickerColor(Entity pickerEntity);
	static void OpenColorPickerPopup(Entity pickerEntity);
	static void CloseColorPickerPopup();
	static bool IsColorPickerPopupOpen();

	// Common UI styling & geometry helpers (shared across engine, games, and editor)
	static void SetHidden(Entity entity, bool hidden);
	static void SetBorder(Entity entity, F32 thickness, const Color& color, F32 radius = -1.0f);
	static void SetRectPixels(Entity entity, F32 x, F32 y, F32 w, F32 h);
	static void SetButtonColor(Entity btnEntity, const Color& bgColor);
	static void SetCheckboxVisual(Entity cbEntity, bool checked);
	static void MarkNoSerialization(Entity root, bool markAsEditorElement = false);
	static bool IsPointInEntity(Entity entity, const Vector2& point, bool respectScissor = false);
	static bool PointInRect(const Vector2& point, const Vector2& pos, const Vector2& size);
	static String FormatFloat(F32 value, I32 decimals = 2);
	static bool TryParseFloat(StringView text, F32& outValue);
	static constexpr bool IsPrintableAscii(C c) { const U8 uc = static_cast<U8>(c); return uc >= 32 && uc <= 126; }
	static String GenerateActionName(StringView prefix = "__UIAct");

	// Engine-level reusable game & tool field widgets (usable in C++ game UI and editor panels)
	static Entity CreateFloatInput(const UIRectDef& def, F32 value, I32 decimals, const String& actionName, Function<void(F32)> onValue, Entity parent = {}, const String& hint = "", F32 dragSpeed = 0.1f, bool noSerialization = false);
	static Entity CreateIntInput(const UIRectDef& def, I32 value, const String& actionName, Function<void(I32)> onValue, Entity parent = {}, const String& hint = "", bool noSerialization = false);
	static void CreateCyclePicker(const UIRectDef& def, const String& label, const String& prevAction, const String& nextAction, Function<void()> onPrev, Function<void()> onNext, Entity parent = {}, bool noSerialization = false);

	static Entity FloatField(UIPropertyLayout& layout, const String& label, F32 value, const String& actionKey, Function<void(F32)> onValue, const UIFieldOpts& opts = {});
	static Entity IntField(UIPropertyLayout& layout, const String& label, I32 value, const String& actionKey, Function<void(I32)> onValue, const UIFieldOpts& opts = {});
	static Entity TextField(UIPropertyLayout& layout, const String& label, const String& value, const String& actionKey, Function<void(const String&)> onChange, Function<void(const String&)> onSubmit = {}, const UIFieldOpts& opts = {});
	static Entity BoolField(UIPropertyLayout& layout, const String& label, bool value, const String& actionKey, Function<void(bool)> onToggle, const UIFieldOpts& opts = {});
	static void Vec2Field(UIPropertyLayout& layout, const String& label, const Vector2& value, const String& actionKey, Function<void(const Vector2&)> onValue, const UIFieldOpts& opts = {});
	static void Vec3Field(UIPropertyLayout& layout, const String& label, const Vector3& value, const String& actionKey, Function<void(const Vector3&)> onValue, const UIFieldOpts& opts = {});
	static void Vec4Field(UIPropertyLayout& layout, const String& label, const Vector4& value, const String& actionKey, Function<void(const Vector4&)> onValue, const UIFieldOpts& opts = {});
	static Entity ColorField(UIPropertyLayout& layout, const String& label, const Color& value, bool showAlpha, const String& actionKey, Function<void(const Color&)> onValue, const UIFieldOpts& opts = {});
	static void EnumField(UIPropertyLayout& layout, const String& label, U32 currentIndex, const Vector<String>& options, const String& actionKey, Function<void(U32)> onSelect, const UIFieldOpts& opts = {});

	static Entity CreateLayoutGroup(const UIRectDef& def, UILayoutGroup::Direction direction = UILayoutGroup::Direction::Vertical, F32 spacing = 6.0f, Entity parent = {}, bool noSerialization = false);
	static CollapsibleSectionEntities CreateCollapsibleSection(
		const UIRectDef& def,
		const String& title,
		Entity parent = {},
		bool initiallyCollapsed = false,
		bool autoLayoutBody = false,
		const Color& accentColor = { 0.30f, 0.58f, 0.90f, 1.0f },
		bool noSerialization = false
	);
	static CollapsibleSectionEntities CreateCollapsibleSection(
		const UIRectDef& def,
		const String& title,
		Function<void(bool)> onToggle,
		Entity parent = {},
		bool initiallyCollapsed = false,
		bool autoLayoutBody = false,
		const Color& accentColor = { 0.30f, 0.58f, 0.90f, 1.0f },
		bool noSerialization = false
	);
	static void SetCollapsibleSectionCollapsed(Entity sectionRoot, bool collapsed, bool triggerCallback = true);

	static TabBarEntities CreateTabBar(const UIRectDef& def, Entity parent = {}, F32 tabBarHeight = 28.0f, bool noSerialization = false);
	static TabBarEntities CreateTabBar(const UIRectDef& def, Function<void(I32)> onTabChanged, Entity parent = {}, F32 tabBarHeight = 28.0f, bool noSerialization = false);
	static Entity AddTab(Entity tabBarRoot, const String& label, bool noSerialization = false, bool closeable = false, Function<void()> onClose = {});
	static void SetActiveTab(Entity tabBarRoot, I32 tabIndex, bool triggerCallback = true);
	static I32 GetActiveTab(Entity tabBarRoot);
	static void SetTabHidden(Entity tabBarRoot, I32 tabIndex, bool hidden);
	static bool IsTabHidden(Entity tabBarRoot, I32 tabIndex);
	static void SetTabLabel(Entity tabBarRoot, I32 tabIndex, const String& label);

	static void SetTextInputText(Entity inputEntity, const String& text, const String& hint = "");
	static bool HasTextFocus();
	static void ClearFocus();

	static U32 HoveredEntity();
	static U32 ActiveEntity();
	static void BringWindowToFront(U32 windowId);
	static void BringOverlayToFront(U32 rootId);
	static Vector2 WindowSize();

	static void RebuildZOrder();
	static void DestroyChildren(Entity parent);

	static void RegisterAction(const String& name, Function<void()> callback);
	static void UnregisterAction(const String& name);
	static void UnloadModuleActions(void* nativeModuleHandle);

	// Reactive programmatic UI data bindings (auto-synced every frame, auto-cleaned on entity destroy / module unload)
	static void BindCheckbox(Entity checkboxEntity, Function<bool()> getter, bool isProjectScoped = false);
	static void BindSlider(Entity sliderEntity, Function<F32()> getter, bool isProjectScoped = false);
	static void BindText(Entity textEntity, Function<String()> getter, bool isProjectScoped = false);
	static void BindPanelColor(Entity panelEntity, Function<Color()> getter, bool isProjectScoped = false);
	static void BindColorPicker(Entity pickerEntity, Function<Color()> getter, bool isProjectScoped = false);
	static void BindHidden(Entity entity, Function<bool()> getter, bool isProjectScoped = false);
	static void Unbind(Entity entity);
	static void UnloadProjectBindings();

	static bool IsEditorEntity(U32 entityId);
	static bool GetViewportBoundsForEntity(U32 entityId, Vector2& outOrigin, Vector2& outSize);

	static Vector2 GetAbsoluteUIPosition(U32 entityId);
	static Scissor GetAbsoluteScissor(U32 entityId);

	static U32 FocusedEntity();
	static void SetFocusedEntity(U32 entityId, bool showFocusRing = true);
	static bool IsNavigationActive();
	static void ScrollEntityIntoView(U32 entityId);

	static std::shared_ptr<Font> GetFont();

private:
	static bool Initialize();
	static void Shutdown();
	static void Update();

	static void ResolveUnits();
	static void UpdateCachedTransforms();
	static void UpdateInput();
	static void SyncBindingsAndWidgets();
	static void UpdateNavigation();
	static void UpdateLayouts();
	static void UpdateVisuals();

	static void ProcessInteractable(U32 id);
	static void ProcessScrollArea(U32 id);
	static void ProcessTextInput(U32 id);
	static void ProcessCheckbox(U32 id);
	static void ProcessSlider(U32 id);
	static void ProcessColorPicker(U32 id);
	static void UpdateColorPickerPopup();
	static void NotifyColorPickerPopupChanged();
	static void SetColorPickerColorById(U32 pickerId, const Color& color, bool triggerCallback = false);
	static void OpenColorPickerPopupById(U32 pickerId);
	static void ProcessResizable(U32 id);
	static void ProcessWindow(U32 id);

	static void HandleCursor(const UIResizable& resizable, bool onRightEdge, bool onLeftEdge, bool onBottomEdge, bool onTopEdge);
	static void GenerateTextData(const Vector2& absPos, const Vector2& containerSize, const Matrix4& uiProjection, const UIText& textComp, Vector<TextVertex>& outVertices, Vector<U32>& outIndices, UIDrawCmd& command);
	static void GenerateTextDataView(
		const Vector2& absPos,
		const Vector2& containerSize,
		const Vector2& projScale,
		const Vector2& projOffset,
		StringView displayText,
		Font& fontRef,
		F32 fontSize,
		const Color& color,
		F32 boldness,
		TextAlignment alignment,
		bool verticalCenter,
		Vector<TextVertex>& outVertices,
		Vector<U32>& outIndices,
		UIDrawCmd& command
	);
	static F32 GetTextWidth(const UIText& textComp);
	static F32 GetTextWidthUpToIndex(const UIText& textComp, U32 stopIndex);
	static U32 CalculateCursorIndexFromMouse(const UIText& textComp, F32 localMouseX);
	static F32 MeasureTextWidth(std::shared_ptr<Font> font, const String& text, F32 fontSize);
	static String CalculateWrappedText(std::shared_ptr<Font> font, const String& text, F32 fontSize, F32 maxWidth);
	static Vector2 GetParentSize(U32 id);
	static F32 ResolveUIValue(const UIValue& val, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize);
	static void SetUIValueFromPixels(UIValue& val, F32 targetPixels, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize);

	static void TriggerAction(const String& name);
	static void FlushDeferredUnregisters();
	static void UnregisterUnusedActions(Hashset<String>& candidateNames);

	static void Render(VkCommandBuffer_T* cmd);

	static void AttachToParent(Entity child, Entity parent);

	static void EnsurePanelBufferCapacity(U32 frame, U32 requiredPanels);
	static void EnsureTextBufferCapacity(U32 frame, U32 requiredChars);

	static constexpr U32 InitialPanelCapacity = 2048;
	static constexpr U32 InitialCharacterCapacity = 8192;
	static constexpr F32 WindowBorderWidth = 2.0f;
	static constexpr F32 RootFontSize = 16.0f;

	static U32 panelBufferCapacity[MaxFramesInFlight];
	static U32 textBufferCapacity[MaxFramesInFlight];

	static U32 currentGlobalZ;
	static U32 currentOverlayZ;
	static U64 nextAutoActionId;

	static Shader uiShader;
	static Buffer uiVertexBuffers[MaxFramesInFlight];
	static Buffer uiIndexBuffers[MaxFramesInFlight];

	static Shader textShader;
	static Buffer textVertexBuffers[MaxFramesInFlight];
	static Buffer textIndexBuffers[MaxFramesInFlight];

	static Vector<UIDrawCmd> drawCommands[MaxFramesInFlight];

	static std::shared_ptr<Font> font;

	static U32 focusedEntity;
	static U32 hoveredEntity;
	static U32 activeEntity;
	static bool cursorChanged;
	static bool navigationActive;
	static F32 navRepeatTimer;

	static Hashmap<String, Function<void()>> registeredActions;
	static U32 actionDispatchDepth;
	static Vector<String> deferredUnregisters;

	friend class Nihility;
	friend class Renderer;
	STATIC_CLASS(UI);
};