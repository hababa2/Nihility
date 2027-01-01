#include "UI.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>


static String ResolveActionKey(const String& actionKey, StringView fallbackPrefix)
{
	return actionKey.Empty() ? UI::GenerateActionName(fallbackPrefix) : actionKey;
}

// Places the field label (stacked above or inline left) and returns the control's X and width.
static void PlaceFieldLabel(
	UIPropertyLayout& layout,
	const String& label,
	const UIFieldOpts& opts,
	bool allowInlineInStacked,
	F32& outCtrlX,
	F32& outCtrlW)
{
	const F32 usableW = Math::Max(60.0f, layout.width - opts.rightReserve);
	if (layout.stacked)
	{
		if (allowInlineInStacked)
		{
			const F32 lblW = Math::Min(90.0f, usableW * 0.45f);
			outCtrlX = layout.x + lblW + 4.0f;
			outCtrlW = (opts.fixedControlWidth > 0.0f) ? opts.fixedControlWidth : Math::Max(44.0f, usableW - lblW - 4.0f);
			UI::CreateLabel({ { layout.x, layout.y }, { lblW, layout.rowHeight } }, label, 11.0f, opts.labelColor, layout.parent, false, true, layout.noSerialization);
		}
		else
		{
			UI::CreateLabel({ { layout.x, layout.y }, { usableW, 15_px } }, label, 11.0f, opts.labelColor, layout.parent, false, false, layout.noSerialization);
			layout.y += 16.0f;
			outCtrlX = layout.x;
			outCtrlW = layout.width;
		}
	}
	else
	{
		UI::CreateLabel({ { layout.x, layout.y }, { layout.labelWidth, layout.rowHeight } }, label, 11.0f, opts.labelColor, layout.parent, false, true, layout.noSerialization);
		outCtrlX = layout.CtrlX();
		outCtrlW = (opts.fixedControlWidth > 0.0f) ? opts.fixedControlWidth : layout.CtrlW(opts.rightReserve);
	}
}

template<typename VecT, U32 N>
static void BuildVectorField(
	UIPropertyLayout& layout,
	const String& label,
	const VecT& value,
	const String& actionKey,
	Function<void(const VecT&)> onValue,
	const UIFieldOpts& opts)
{
	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, false, ctrlX, ctrlW);

	auto state = std::make_shared<VecT>(value);
	auto cb = std::make_shared<Function<void(const VecT&)>>(Move(onValue));
	const String baseKey = ResolveActionKey(actionKey, "__UIVec");
	const F32 gap = (N == 2) ? 6.0f : 4.0f;
	const F32 subW = (ctrlW - gap * static_cast<F32>(N - 1)) / static_cast<F32>(N);
	const bool hasRange = opts.hasRange;
	const F32 minVal = opts.minVal;
	const F32 maxVal = opts.maxVal;

	for (U32 c = 0; c < N; ++c)
	{
		UI::CreateFloatInput(
			{ { ctrlX + (subW + gap) * static_cast<F32>(c), layout.y }, { subW, layout.rowHeight } },
			(*state)[c], opts.decimals, String(FORMAT, baseKey, "_V", N, "_", c),
			[state, cb, c, hasRange, minVal, maxVal](F32 v) {
				if (hasRange) { v = Math::Clamp(v, minVal, maxVal); }
				(*state)[c] = v;
				if (*cb) { (*cb)(*state); }
			},
			layout.parent, opts.axisHints[c] ? opts.axisHints[c] : "", opts.dragSpeed, layout.noSerialization
		);
	}
	layout.Advance();
}

// ---- Direct-callback additive overloads ----

Button UI::CreateButton(const UIRectDef& def, const String& text, Function<void()> onClick, const Color& color, Entity parent, bool defaultHoverEffect, bool noSerialization)
{
	Button btn = CreateButton(def, text, color, parent, defaultHoverEffect, noSerialization);
	if (onClick)
	{
		const String act = GenerateActionName("__UIBtn");
		btn.interactable.onClickName = act;
		RegisterAction(act, Move(onClick));
	}
	return btn;
}

Entity UI::CreateCheckbox(const UIRectDef& def, const String& label, bool initialChecked, Function<void(bool)> onToggle, Entity parent, bool noSerialization)
{
	Entity cb = CreateCheckbox(def, label, initialChecked, parent, noSerialization);
	if (onToggle)
	{
		const String act = GenerateActionName("__UIChk");
		Registry::GetComponent<UICheckbox>(cb.Id()).onToggleName = act;
		auto fn = std::make_shared<Function<void(bool)>>(Move(onToggle));
		RegisterAction(act, [cb, fn]() {
			if (Registry::IsAlive(cb.Id()) && *fn) { (*fn)(Registry::GetComponent<UICheckbox>(cb.Id()).checked); }
		});
	}
	return cb;
}

Entity UI::CreateSlider(const UIRectDef& def, F32 minVal, F32 maxVal, F32 initialVal, Function<void(F32)> onValue, Entity parent, bool noSerialization)
{
	Entity sl = CreateSlider(def, minVal, maxVal, initialVal, parent, noSerialization);
	if (onValue)
	{
		const String act = GenerateActionName("__UISld");
		Registry::GetComponent<UISlider>(sl.Id()).onValueChangedName = act;
		auto fn = std::make_shared<Function<void(F32)>>(Move(onValue));
		RegisterAction(act, [sl, fn]() {
			if (Registry::IsAlive(sl.Id()) && *fn) { (*fn)(Registry::GetComponent<UISlider>(sl.Id()).value); }
		});
	}
	return sl;
}

Entity UI::CreateTextInput(const UIRectDef& def, Function<void(const String&)> onChange, Function<void(const String&)> onSubmit, Entity parent, bool noSerialization)
{
	Entity inp = CreateTextInput(def, parent, noSerialization);
	if (onChange)
	{
		const String act = GenerateActionName("__UITxtC");
		Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = act;
		auto fn = std::make_shared<Function<void(const String&)>>(Move(onChange));
		RegisterAction(act, [inp, fn]() {
			if (Registry::IsAlive(inp.Id()) && *fn) { (*fn)(Registry::GetComponent<UITextInput>(inp.Id()).text); }
		});
	}
	if (onSubmit)
	{
		const String act = GenerateActionName("__UITxtS");
		Registry::GetComponent<UITextInput>(inp.Id()).onSubmitName = act;
		auto fn = std::make_shared<Function<void(const String&)>>(Move(onSubmit));
		RegisterAction(act, [inp, fn]() {
			if (Registry::IsAlive(inp.Id()) && *fn) { (*fn)(Registry::GetComponent<UITextInput>(inp.Id()).text); }
		});
	}
	return inp;
}

CollapsibleSectionEntities UI::CreateCollapsibleSection(
	const UIRectDef& def,
	const String& title,
	Function<void(bool)> onToggle,
	Entity parent,
	bool initiallyCollapsed,
	bool autoLayoutBody,
	const Color& accentColor,
	bool noSerialization)
{
	CollapsibleSectionEntities sec = CreateCollapsibleSection(def, title, parent, initiallyCollapsed, autoLayoutBody, accentColor, noSerialization);
	if (onToggle)
	{
		const String act = GenerateActionName("__UISec");
		Registry::GetComponent<UICollapsibleSection>(sec.root.Id()).onToggleName = act;
		auto fn = std::make_shared<Function<void(bool)>>(Move(onToggle));
		Entity rootEnt = sec.root;
		RegisterAction(act, [rootEnt, fn]() {
			if (Registry::IsAlive(rootEnt.Id()) && *fn)
			{
				(*fn)(Registry::GetComponent<UICollapsibleSection>(rootEnt.Id()).collapsed);
			}
		});
	}
	return sec;
}

TabBarEntities UI::CreateTabBar(const UIRectDef& def, Function<void(I32)> onTabChanged, Entity parent, F32 tabBarHeight, bool noSerialization)
{
	TabBarEntities tb = CreateTabBar(def, parent, tabBarHeight, noSerialization);
	if (onTabChanged)
	{
		const String act = GenerateActionName("__UITab");
		Registry::GetComponent<UITabBar>(tb.root.Id()).onTabChangedName = act;
		auto fn = std::make_shared<Function<void(I32)>>(Move(onTabChanged));
		Entity rootEnt = tb.root;
		RegisterAction(act, [rootEnt, fn]() {
			if (Registry::IsAlive(rootEnt.Id()) && *fn)
			{
				(*fn)(GetActiveTab(rootEnt));
			}
		});
	}
	return tb;
}

// ---- PropertyLayout & Reusable Field Widgets ----

Entity UIPropertyLayout::Divider(F32 topPad, F32 bottomPad, const Color& color)
{
	y += topPad;
	Entity line = UI::CreateDivider({ { x, y }, { width, 1_px } }, color, parent, noSerialization);
	y += 1.0f + bottomPad;
	return line;
}

Entity UIPropertyLayout::SectionHeader(const String& title, const Color& color)
{
	Entity lbl = UI::CreateLabel({ { x, y }, { width, 18_px } }, title, 11.0f, color, parent, false, true, noSerialization);
	y += 22.0f;
	return lbl;
}

Entity UI::CreateFloatInput(const UIRectDef& def, F32 value, I32 decimals, const String& actionName, Function<void(F32)> onValue, Entity parent, const String& hint, F32 dragSpeed, bool noSerialization)
{
	Entity inp = CreateTextInput(def, parent, noSerialization);
	UITextInput& ti = Registry::GetComponent<UITextInput>(inp.Id());
	ti.type = UITextInput::InputType::Float;
	ti.dragSpeed = dragSpeed;
	if (!hint.Empty()) { ti.hintText = hint; }
	SetTextInputText(inp, UI::FormatFloat(value, decimals));
	const String act = ResolveActionKey(actionName, "__UIFlt");
	ti.onChangeName = act;
	auto cb = std::make_shared<Function<void(F32)>>(Move(onValue));
	RegisterAction(act, [inp, cb]() {
		F32 parsed = 0.0f;
		if (Registry::IsAlive(inp.Id()) && UI::TryParseFloat(Registry::GetComponent<UITextInput>(inp.Id()).text, parsed) && *cb)
		{
			(*cb)(parsed);
		}
	});
	return inp;
}

Entity UI::CreateIntInput(const UIRectDef& def, I32 value, const String& actionName, Function<void(I32)> onValue, Entity parent, const String& hint, bool noSerialization)
{
	Entity inp = CreateTextInput(def, parent, noSerialization);
	UITextInput& ti = Registry::GetComponent<UITextInput>(inp.Id());
	ti.type = UITextInput::InputType::Integer;
	if (!hint.Empty()) { ti.hintText = hint; }
	SetTextInputText(inp, String(FORMAT, value));
	const String act = ResolveActionKey(actionName, "__UIInt");
	ti.onChangeName = act;
	auto cb = std::make_shared<Function<void(I32)>>(Move(onValue));
	RegisterAction(act, [inp, cb]() {
		if (Registry::IsAlive(inp.Id()) && *cb)
		{
			const String& txt = Registry::GetComponent<UITextInput>(inp.Id()).text;
			if (!txt.Empty() && txt != "-")
			{
				(*cb)(static_cast<I32>(std::strtol(txt.CStr(), nullptr, 10)));
			}
		}
	});
	return inp;
}

void UI::CreateCyclePicker(const UIRectDef& def, const String& label, const String& prevAction, const String& nextAction, Function<void()> onPrev, Function<void()> onNext, Entity parent, bool noSerialization)
{
	const F32 x = def.pos.x.value;
	const F32 y = def.pos.y.value;
	const F32 w = def.size.x.value;
	const F32 h = def.size.y.value;
	constexpr F32 btnW = 24.0f;

	Button prevBtn = CreateButton({ { x, y }, { btnW, h } }, "<", { 0.21f, 0.21f, 0.25f, 1.0f }, parent, true, noSerialization);
	prevBtn.interactable.onClickName = ResolveActionKey(prevAction, "__UICycP");
	RegisterAction(prevBtn.interactable.onClickName, Move(onPrev));

	CreateLabel({ { x + btnW + 2.0f, y }, { Math::Max(24.0f, w - btnW * 2.0f - 4.0f), h } }, label, 11.0f, { 0.93f, 0.93f, 0.96f, 1.0f }, parent, true, true, noSerialization);

	Button nextBtn = CreateButton({ { x + w - btnW, y }, { btnW, h } }, ">", { 0.21f, 0.21f, 0.25f, 1.0f }, parent, true, noSerialization);
	nextBtn.interactable.onClickName = ResolveActionKey(nextAction, "__UICycN");
	RegisterAction(nextBtn.interactable.onClickName, Move(onNext));
}

Entity UI::FloatField(UIPropertyLayout& layout, const String& label, F32 value, const String& actionKey, Function<void(F32)> onValue, const UIFieldOpts& opts)
{
	auto cb = std::make_shared<Function<void(F32)>>(Move(onValue));
	const String baseKey = ResolveActionKey(actionKey, "__UIFlt");

	if (opts.useSlider && opts.hasRange)
	{
		const F32 usableW = Math::Max(60.0f, layout.width - opts.rightReserve);
		CreateLabel({ { layout.x, layout.y }, { usableW * 0.58f, 16_px } }, label, 11.0f, opts.labelColor, layout.parent, false, false, layout.noSerialization);
		Entity valTxt = CreateLabel({ { layout.x + usableW * 0.58f, layout.y }, { usableW * 0.42f, 16_px } }, UI::FormatFloat(value, opts.decimals), 11.0f, { 0.93f, 0.93f, 0.96f, 1.0f }, layout.parent, false, false, layout.noSerialization);
		valTxt.GetComponent<UIText>().alignment = TextAlignment::Right;
		layout.y += 17.0f;

		Entity sl = CreateSlider({ { layout.x, layout.y }, { layout.width, 12_px } }, opts.minVal, opts.maxVal, Math::Clamp(value, opts.minVal, opts.maxVal), layout.parent, layout.noSerialization);
		const String slAct = baseKey + "_Sl";
		Registry::GetComponent<UISlider>(sl.Id()).onValueChangedName = slAct;
		const I32 decimals = opts.decimals;
		RegisterAction(slAct, [sl, valTxt, cb, decimals]() {
			if (!Registry::IsAlive(sl.Id())) { return; }
			const F32 v = Registry::GetComponent<UISlider>(sl.Id()).value;
			if (Registry::IsAlive(valTxt.Id())) { Registry::GetComponent<UIText>(valTxt.Id()).text = UI::FormatFloat(v, decimals); }
			if (*cb) { (*cb)(v); }
		});
		layout.y += 18.0f;
		return sl;
	}

	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, true, ctrlX, ctrlW);

	const bool hasRange = opts.hasRange;
	const F32 minVal = opts.minVal;
	const F32 maxVal = opts.maxVal;
	Entity inp = CreateFloatInput(
		{ { ctrlX, layout.y }, { ctrlW, layout.rowHeight } },
		value, opts.decimals, baseKey,
		[cb, hasRange, minVal, maxVal](F32 v) {
			if (hasRange) { v = Math::Clamp(v, minVal, maxVal); }
			if (*cb) { (*cb)(v); }
		},
		layout.parent, opts.hint, opts.dragSpeed, layout.noSerialization
	);
	layout.Advance();
	return inp;
}

Entity UI::IntField(UIPropertyLayout& layout, const String& label, I32 value, const String& actionKey, Function<void(I32)> onValue, const UIFieldOpts& opts)
{
	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, true, ctrlX, ctrlW);

	auto cb = std::make_shared<Function<void(I32)>>(Move(onValue));
	const bool hasRange = opts.hasRange;
	const I32 minI = static_cast<I32>(opts.minVal);
	const I32 maxI = static_cast<I32>(opts.maxVal);
	Entity inp = CreateIntInput(
		{ { ctrlX, layout.y }, { ctrlW, layout.rowHeight } },
		value, ResolveActionKey(actionKey, "__UIInt"),
		[cb, hasRange, minI, maxI](I32 v) {
			if (hasRange) { v = Math::Clamp(v, minI, maxI); }
			if (*cb) { (*cb)(v); }
		},
		layout.parent, opts.hint, layout.noSerialization
	);
	layout.Advance();
	return inp;
}

Entity UI::TextField(UIPropertyLayout& layout, const String& label, const String& value, const String& actionKey, Function<void(const String&)> onChange, Function<void(const String&)> onSubmit, const UIFieldOpts& opts)
{
	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, false, ctrlX, ctrlW);

	const String baseKey = ResolveActionKey(actionKey, "__UITxt");
	Entity inp = CreateTextInput({ { ctrlX, layout.y }, { ctrlW, layout.rowHeight } }, layout.parent, layout.noSerialization);
	if (!opts.hint.Empty()) { Registry::GetComponent<UITextInput>(inp.Id()).hintText = opts.hint; }
	SetTextInputText(inp, value);
	if (onChange)
	{
		auto cb = std::make_shared<Function<void(const String&)>>(Move(onChange));
		const String act = baseKey + "_Chg";
		Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = act;
		RegisterAction(act, [inp, cb]() {
			if (Registry::IsAlive(inp.Id()) && *cb) { (*cb)(Registry::GetComponent<UITextInput>(inp.Id()).text); }
		});
	}
	if (onSubmit)
	{
		auto subCb = std::make_shared<Function<void(const String&)>>(Move(onSubmit));
		const String act = baseKey + "_Sub";
		Registry::GetComponent<UITextInput>(inp.Id()).onSubmitName = act;
		RegisterAction(act, [inp, subCb]() {
			if (Registry::IsAlive(inp.Id()) && *subCb) { (*subCb)(Registry::GetComponent<UITextInput>(inp.Id()).text); }
		});
	}
	layout.Advance();
	return inp;
}

Entity UI::BoolField(UIPropertyLayout& layout, const String& label, bool value, const String& actionKey, Function<void(bool)> onToggle, const UIFieldOpts& opts)
{
	Entity cb{};
	if (layout.stacked)
	{
		cb = CreateCheckbox({ { layout.x, layout.y }, { 18_px, 18_px } }, label, value, layout.parent, layout.noSerialization);
	}
	else
	{
		CreateLabel({ { layout.x, layout.y }, { layout.labelWidth, layout.rowHeight } }, label, 11.0f, opts.labelColor, layout.parent, false, true, layout.noSerialization);
		cb = CreateCheckbox({ { layout.CtrlX(), layout.y + (layout.rowHeight - 18.0f) * 0.5f }, { 18_px, 18_px } }, "", value, layout.parent, layout.noSerialization);
	}
	if (opts.highlightBorder) { SetBorder(cb, 1.5f, opts.highlightColor, 3.0f); }

	const String act = ResolveActionKey(actionKey, "__UIBool");
	auto fn = std::make_shared<Function<void(bool)>>(Move(onToggle));
	Registry::GetComponent<UICheckbox>(cb.Id()).onToggleName = act;
	RegisterAction(act, [cb, fn]() {
		if (Registry::IsAlive(cb.Id()) && *fn) { (*fn)(Registry::GetComponent<UICheckbox>(cb.Id()).checked); }
	});
	layout.Advance(layout.stacked ? 20.0f : layout.rowHeight);
	return cb;
}

void UI::Vec2Field(UIPropertyLayout& layout, const String& label, const Vector2& value, const String& actionKey, Function<void(const Vector2&)> onValue, const UIFieldOpts& opts)
{
	BuildVectorField<Vector2, 2>(layout, label, value, actionKey, Move(onValue), opts);
}

void UI::Vec3Field(UIPropertyLayout& layout, const String& label, const Vector3& value, const String& actionKey, Function<void(const Vector3&)> onValue, const UIFieldOpts& opts)
{
	BuildVectorField<Vector3, 3>(layout, label, value, actionKey, Move(onValue), opts);
}

void UI::Vec4Field(UIPropertyLayout& layout, const String& label, const Vector4& value, const String& actionKey, Function<void(const Vector4&)> onValue, const UIFieldOpts& opts)
{
	BuildVectorField<Vector4, 4>(layout, label, value, actionKey, Move(onValue), opts);
}

Entity UI::ColorField(UIPropertyLayout& layout, const String& label, const Color& value, bool showAlpha, const String& actionKey, Function<void(const Color&)> onValue, const UIFieldOpts& opts)
{
	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, true, ctrlX, ctrlW);

	Entity picker = CreateColorPicker({ { ctrlX, layout.y }, { ctrlW, layout.rowHeight } }, value, showAlpha, layout.parent, layout.noSerialization, true);
	if (opts.highlightBorder) { SetBorder(picker, 1.5f, opts.highlightColor); }

	const String act = ResolveActionKey(actionKey, "__UICol");
	auto cb = std::make_shared<Function<void(const Color&)>>(Move(onValue));
	Registry::GetComponent<UIColorPicker>(picker.Id()).onColorChangedName = act;
	RegisterAction(act, [picker, cb]() {
		if (Registry::IsAlive(picker.Id()) && Registry::HasComponent<UIColorPicker>(picker.Id()) && *cb)
		{
			(*cb)(Registry::GetComponent<UIColorPicker>(picker.Id()).color);
		}
	});
	layout.Advance();
	return picker;
}

void UI::EnumField(UIPropertyLayout& layout, const String& label, U32 currentIndex, const Vector<String>& options, const String& actionKey, Function<void(U32)> onSelect, const UIFieldOpts& opts)
{
	F32 ctrlX = 0.0f, ctrlW = 0.0f;
	PlaceFieldLabel(layout, label, opts, false, ctrlX, ctrlW);

	const U32 count = static_cast<U32>(options.Size());
	const String curLabel = (currentIndex < count && !options[currentIndex].Empty())
		? options[currentIndex]
		: String(FORMAT, currentIndex);

	constexpr F32 btnW = 24.0f;
	const F32 midW = Math::Max(44.0f, ctrlW - btnW * 2.0f - 6.0f);
	const String baseKey = ResolveActionKey(actionKey, "__UIEnum");
	auto cb = std::make_shared<Function<void(U32)>>(Move(onSelect));

	auto Cycle = [currentIndex, count, cb](I32 dir) {
		if (count == 0 || !(*cb)) { return; }
		const U32 nextIdx = static_cast<U32>((static_cast<I32>(currentIndex) + dir + static_cast<I32>(count)) % static_cast<I32>(count));
		(*cb)(nextIdx);
	};

	Button prevBtn = CreateButton({ { ctrlX, layout.y }, { btnW, layout.rowHeight } }, "<", { 0.21f, 0.21f, 0.25f, 1.0f }, layout.parent, true, layout.noSerialization);
	prevBtn.interactable.onClickName = baseKey + "_EPrev";
	RegisterAction(prevBtn.interactable.onClickName, [Cycle]() { Cycle(-1); });

	Button midBtn = CreateButton({ { ctrlX + btnW + 3.0f, layout.y }, { midW, layout.rowHeight } }, curLabel, { 0.16f, 0.18f, 0.23f, 1.0f }, layout.parent, true, layout.noSerialization);
	midBtn.interactable.onClickName = baseKey + "_ECyc";
	RegisterAction(midBtn.interactable.onClickName, [Cycle]() { Cycle(1); });

	Button nextBtn = CreateButton({ { ctrlX + ctrlW - btnW, layout.y }, { btnW, layout.rowHeight } }, ">", { 0.21f, 0.21f, 0.25f, 1.0f }, layout.parent, true, layout.noSerialization);
	nextBtn.interactable.onClickName = baseKey + "_ENext";
	RegisterAction(nextBtn.interactable.onClickName, [Cycle]() { Cycle(1); });

	layout.Advance();
}

