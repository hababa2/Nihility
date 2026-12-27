#include "EditorUI.hpp"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <memory>

namespace EditorUI
{
	void SetHidden(Entity entity, bool hidden)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { return; }
		const bool has = Registry::HasComponent<UIHidden>(entity.Id());
		if (hidden && !has) { Registry::AddComponent<UIHidden>(entity.Id()); }
		if (!hidden && has) { Registry::RemoveComponent<UIHidden>(entity.Id()); }
	}

	void MarkNoSerialization(Entity root)
	{
		if (!root.Valid() || !Registry::IsAlive(root.Id())) { return; }
		if (!Registry::HasComponent<NoSerialization>(root.Id()))
		{
			Registry::AddComponent<NoSerialization>(root.Id());
		}
		if (!Registry::HasComponent<UIEditorElement>(root.Id()))
		{
			Registry::AddComponent<UIEditorElement>(root.Id());
		}
		if (Registry::GetSet<UIHierarchy>().Has(root.Id()))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(root.Id()).children)
			{
				MarkNoSerialization(child);
			}
		}
	}

	void SetRectPixels(Entity entity, F32 x, F32 y, F32 w, F32 h)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIRect>(entity.Id())) { return; }
		UIRect& r = Registry::GetComponent<UIRect>(entity.Id());
		r.pos = { UIValue(x), UIValue(y) };
		r.size = { UIValue(Math::Max(0.0f, w)), UIValue(Math::Max(0.0f, h)) };
	}

	void SetBorder(Entity entity, F32 thickness, const Color& color, F32 radius)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<UIPanel>(entity.Id())) { return; }
		UIPanel& panel = Registry::GetComponent<UIPanel>(entity.Id());
		panel.borderThickness = thickness;
		panel.borderColor = color;
		if (radius >= 0.0f) { panel.cornerRadius = radius; }
	}

	void SetInputValue(Entity inputEntity, const String& value, const String& hint)
	{
		if (!inputEntity.Valid() || !Registry::IsAlive(inputEntity.Id()) || !Registry::HasComponent<UITextInput>(inputEntity.Id())) { return; }
		UITextInput& input = Registry::GetComponent<UITextInput>(inputEntity.Id());
		if (!hint.Empty()) { input.hintText = hint; }
		UI::SetTextInputText(inputEntity, value);
	}

	void SetButtonColor(Entity btnEntity, const Color& bgColor)
	{
		if (!btnEntity.Valid() || !Registry::IsAlive(btnEntity.Id())) { return; }
		if (Registry::HasComponent<UIPanel>(btnEntity.Id()))
		{
			Registry::GetComponent<UIPanel>(btnEntity.Id()).color = bgColor;
		}
		if (Registry::GetSet<UIHierarchy>().Has(btnEntity.Id()))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(btnEntity.Id()).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
				{
					Registry::GetComponent<UIText>(child.Id()).color = bgColor.GetContrastTextColor();
				}
			}
		}
	}

	void SetCheckboxVisual(Entity cbEntity, bool checked)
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

	String FormatFloat(F32 value, I32 decimals)
	{
		if (std::abs(value) < 1e-5f) { value = 0.0f; }
		char buf[64]{};
		if (decimals <= 0) { std::snprintf(buf, sizeof(buf), "%.0f", value); }
		else if (decimals == 1) { std::snprintf(buf, sizeof(buf), "%.1f", value); }
		else { std::snprintf(buf, sizeof(buf), "%.2f", value); }
		return String(buf);
	}

	bool TryParseFloat(const String& s, F32& outVal)
	{
		if (s.Empty() || s == "-" || s == "." || s == "-.") { return false; }
		char* end = nullptr;
		F32 v = std::strtof(s.CStr(), &end);
		if (end == s.CStr()) { return false; }
		outVal = v;
		return true;
	}

	bool IsValidFileName(StringView name)
	{
		if (name.Empty() || name.Back() == ' ' || name.Back() == '.') { return false; }
		constexpr StringView kIllegal = "<>:\"/\\|?*";
		for (char ch : name)
		{
			if (static_cast<unsigned char>(ch) < 32 || kIllegal.Contains(ch)) { return false; }
		}
		return true;
	}

	String ShortAssetLabel(const String& key)
	{
		if (key.Empty()) { return "(None)"; }
		return String(Path(key.View()).StemView());
	}

	String CycleAssetKey(AssetType type, const String& currentKey, I32 dir)
	{
		Vector<AssetEntry> assets = AssetRegistry::GetAssetsByType(type);
		if (assets.Empty()) { return {}; }
		std::sort(assets.begin(), assets.end(), [](const AssetEntry& a, const AssetEntry& b) {
			return a.assetKey < b.assetKey;
		});
		I32 idx = -1;
		for (I32 i = 0; i < static_cast<I32>(assets.Size()); ++i)
		{
			if (assets[i].assetKey == currentKey) { idx = i; break; }
		}
		const I32 count = static_cast<I32>(assets.Size());
		const I32 nextIdx = (idx < 0)
			? ((dir > 0) ? 0 : count - 1)
			: (idx + dir + count) % count;
		return assets[nextIdx].assetKey;
	}

	Entity CreateDivider(Entity parent, F32 x, F32 y, F32 width)
	{
		Entity line = UI::CreatePanel({ { x, y }, { width, 1_px } }, EditorTheme::BorderSubtle, parent);
		line.AddComponent<UIIgnoreHitTest>();
		return line;
	}

	Entity CreateLabel(Entity parent, F32 x, F32 y, F32 w, F32 h, const String& text, F32 fontSize, const Color& color, bool center, bool vCenter)
	{
		Entity lbl = UI::CreateText({ { x, y }, { w, h } }, text, UIValue(fontSize), false, center, color, parent);
		UIText& t = lbl.GetComponent<UIText>();
		t.verticalCenter = vCenter;
		if (center) { t.alignment = TextAlignment::Center; }
		lbl.AddComponent<UIIgnoreHitTest>();
		return lbl;
	}

	void CreateCyclePicker(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		const String& label,
		const String& prevAction, const String& nextAction,
		Function<void()> onPrev, Function<void()> onNext)
	{
		const F32 btnW = 24.0f;
		Button prevBtn = UI::CreateButton({ { x, y }, { btnW, h } }, "<", EditorTheme::ButtonIdle, parent, true, true);
		prevBtn.interactable.onClickName = prevAction;
		UI::RegisterAction(prevAction, Move(onPrev));

		CreateLabel(parent, x + btnW + 2.0f, y, Math::Max(24.0f, w - btnW * 2.0f - 4.0f), h, label, 11.0f, EditorTheme::TextPrimary, true, true);

		Button nextBtn = UI::CreateButton({ { x + w - btnW, y }, { btnW, h } }, ">", EditorTheme::ButtonIdle, parent, true, true);
		nextBtn.interactable.onClickName = nextAction;
		UI::RegisterAction(nextAction, Move(onNext));
	}

	Entity CreateFloatInput(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		F32 value, I32 decimals,
		const String& actionName,
		Function<void(F32)> onValue,
		const String& hint)
	{
		Entity inp = UI::CreateTextInput({ { x, y }, { w, h } }, parent, true);
		Registry::GetComponent<UITextInput>(inp.Id()).type = UITextInput::InputType::Float;
		SetInputValue(inp, FormatFloat(value, decimals), hint);
		Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = actionName;
		std::shared_ptr<Function<void(F32)>> cb = std::make_shared<Function<void(F32)>>(Move(onValue));
		UI::RegisterAction(actionName, [inp, cb]() {
			F32 parsed = 0.0f;
			if (Registry::IsAlive(inp.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(inp.Id()).text, parsed))
			{
				(*cb)(parsed);
			}
		});
		return inp;
	}

	Entity CreateIntInput(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		I32 value,
		const String& actionName,
		Function<void(I32)> onValue,
		const String& hint)
	{
		Entity inp = UI::CreateTextInput({ { x, y }, { w, h } }, parent, true);
		Registry::GetComponent<UITextInput>(inp.Id()).type = UITextInput::InputType::Integer;
		SetInputValue(inp, String(FORMAT, value), hint);
		Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = actionName;
		std::shared_ptr<Function<void(I32)>> cb = std::make_shared<Function<void(I32)>>(Move(onValue));
		UI::RegisterAction(actionName, [inp, cb]() {
			if (Registry::IsAlive(inp.Id()))
			{
				const I32 parsed = static_cast<I32>(std::strtol(Registry::GetComponent<UITextInput>(inp.Id()).text.CStr(), nullptr, 10));
				(*cb)(parsed);
			}
		});
		return inp;
	}
}
