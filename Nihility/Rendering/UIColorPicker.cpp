#include "UI.hpp"

#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

void UIColorPicker::RGBToHSV(F32 r, F32 g, F32 b, F32& outH, F32& outS, F32& outV)
{
	r = Math::Clamp(r, 0.0f, 1.0f);
	g = Math::Clamp(g, 0.0f, 1.0f);
	b = Math::Clamp(b, 0.0f, 1.0f);

	const F32 maxC = Math::Max(r, Math::Max(g, b));
	const F32 minC = Math::Min(r, Math::Min(g, b));
	const F32 delta = maxC - minC;

	outV = maxC;
	outS = (maxC > 1e-5f) ? (delta / maxC) : 0.0f;

	if (delta <= 1e-5f)
	{
		return; // Preserve existing hue when achromatic
	}

	F32 h = 0.0f;
	if (maxC == r)
	{
		h = (g - b) / delta + ((g < b) ? 6.0f : 0.0f);
	}
	else if (maxC == g)
	{
		h = (b - r) / delta + 2.0f;
	}
	else
	{
		h = (r - g) / delta + 4.0f;
	}
	outH = h / 6.0f;
}

void UIColorPicker::HSVToRGB(F32 h, F32 s, F32 v, F32& outR, F32& outG, F32& outB)
{
	h = h - std::floor(h);
	s = Math::Clamp(s, 0.0f, 1.0f);
	v = Math::Clamp(v, 0.0f, 1.0f);

	const F32 h6 = h * 6.0f;
	const I32 sector = static_cast<I32>(std::floor(h6)) % 6;
	const F32 f = h6 - std::floor(h6);
	const F32 p = v * (1.0f - s);
	const F32 q = v * (1.0f - s * f);
	const F32 t = v * (1.0f - s * (1.0f - f));

	switch (sector)
	{
	case 0: outR = v; outG = t; outB = p; break;
	case 1: outR = q; outG = v; outB = p; break;
	case 2: outR = p; outG = v; outB = t; break;
	case 3: outR = p; outG = q; outB = v; break;
	case 4: outR = t; outG = p; outB = v; break;
	default: outR = v; outG = p; outB = q; break;
	}
}

String UIColorPicker::FormatHex(const Color& c, bool includeAlpha)
{
	const U32 ri = static_cast<U32>(Math::Clamp(std::round(c.r * 255.0f), 0.0f, 255.0f));
	const U32 gi = static_cast<U32>(Math::Clamp(std::round(c.g * 255.0f), 0.0f, 255.0f));
	const U32 bi = static_cast<U32>(Math::Clamp(std::round(c.b * 255.0f), 0.0f, 255.0f));
	const U32 ai = static_cast<U32>(Math::Clamp(std::round(c.a * 255.0f), 0.0f, 255.0f));
	char buf[16]{};
	if (includeAlpha)
	{
		std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", ri, gi, bi, ai);
	}
	else
	{
		std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", ri, gi, bi);
	}
	return String(buf);
}

bool UIColorPicker::TryParseHex(StringView hex, Color& outColor, bool preserveAlphaIfShort)
{
	U64 start = 0;
	while (start < hex.Length() && (hex[start] == ' ' || hex[start] == '#')) { ++start; }
	U64 end = hex.Length();
	while (end > start && hex[end - 1] == ' ') { --end; }
	const U64 len = end - start;
	if (len != 6 && len != 8) { return false; }

	auto HexNib = [](C ch) -> I32 {
		if (ch >= '0' && ch <= '9') { return ch - '0'; }
		if (ch >= 'a' && ch <= 'f') { return 10 + (ch - 'a'); }
		if (ch >= 'A' && ch <= 'F') { return 10 + (ch - 'A'); }
		return -1;
	};
	auto ReadByte = [&](U64 idx, U8& outByte) -> bool {
		const I32 hi = HexNib(hex[start + idx]);
		const I32 lo = HexNib(hex[start + idx + 1]);
		if (hi < 0 || lo < 0) { return false; }
		outByte = static_cast<U8>((hi << 4) | lo);
		return true;
	};

	U8 r = 0, g = 0, b = 0, a = 255;
	if (!ReadByte(0, r) || !ReadByte(2, g) || !ReadByte(4, b)) { return false; }
	if (len == 8)
	{
		if (!ReadByte(6, a)) { return false; }
		outColor.a = static_cast<F32>(a) / 255.0f;
	}
	else if (!preserveAlphaIfShort)
	{
		outColor.a = 1.0f;
	}
	outColor.r = static_cast<F32>(r) / 255.0f;
	outColor.g = static_cast<F32>(g) / 255.0f;
	outColor.b = static_cast<F32>(b) / 255.0f;
	return true;
}

enum class ColorPopupDrag : U8
{
	None = 0,
	SV,
	Hue,
	Alpha
};

struct ColorPickerPopupState
{
	Entity root{};
	U32 targetPickerId = U32_MAX;
	bool showAlpha = true;
	bool openedThisFrame = false;
	ColorPopupDrag drag = ColorPopupDrag::None;

	Entity svPanel{};
	Entity svReticle{};
	Entity huePanel{};
	Entity hueThumb{};
	Entity alphaPanel{};
	Entity alphaThumb{};
	Entity previewSwatch{};
	Entity hexInput{};
	Entity rgbaInputs[4]{};
	bool suppressInputCallbacks = false;
};

static ColorPickerPopupState gColorPopup{};


static bool PointInEntityIdRect(U32 id, const Vector2& pt)
{
	if (id == U32_MAX || !Registry::IsAlive(id) || !Registry::HasComponent<UIRect>(id)) { return false; }
	const Vector2 pos = UI::GetAbsoluteUIPosition(id);
	const Vector2 sz = Registry::GetComponent<UIRect>(id).resolvedSize;
	return pt.x >= pos.x && pt.x <= (pos.x + sz.x) && pt.y >= pos.y && pt.y <= (pos.y + sz.y);
}

static void SyncColorPickerVisuals(U32 pickerId)
{
	if (pickerId == U32_MAX || !Registry::IsAlive(pickerId) || !Registry::HasComponent<UIColorPicker>(pickerId)) { return; }
	const UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(pickerId);
	if (cp.swatchEntity != U32_MAX && Registry::IsAlive(cp.swatchEntity) && Registry::HasComponent<UIPanel>(cp.swatchEntity))
	{
		UIPanel& sp = Registry::GetComponent<UIPanel>(cp.swatchEntity);
		sp.color = cp.showAlpha ? cp.color : Color{ cp.color.r, cp.color.g, cp.color.b, 1.0f };
	}
	if (cp.labelEntity != U32_MAX && Registry::IsAlive(cp.labelEntity) && Registry::HasComponent<UIText>(cp.labelEntity))
	{
		UIText& t = Registry::GetComponent<UIText>(cp.labelEntity);
		t.text = UIColorPicker::FormatHex(cp.color, cp.showAlpha);
		t.cachedLayoutWidth = -1.0f;
	}
}

static void SyncColorPopupVisuals(bool syncHex = true, bool syncRgba = true)
{
	if (!gColorPopup.root.Valid() || !Registry::IsAlive(gColorPopup.root.Id())) { return; }
	if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId) ||
		!Registry::HasComponent<UIColorPicker>(gColorPopup.targetPickerId))
	{
		return;
	}

	const UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId);

	if (gColorPopup.svPanel.Valid() && Registry::IsAlive(gColorPopup.svPanel.Id()))
	{
		Registry::GetComponent<UIPanel>(gColorPopup.svPanel.Id()).color = { cp.hue, 1.0f, 1.0f, 1.0f };
	}
	if (gColorPopup.svReticle.Valid() && Registry::IsAlive(gColorPopup.svReticle.Id()) &&
		gColorPopup.svPanel.Valid() && Registry::IsAlive(gColorPopup.svPanel.Id()))
	{
		const Vector2 svSz = Registry::GetComponent<UIRect>(gColorPopup.svPanel.Id()).resolvedSize;
		const F32 w = (svSz.x > 1.0f) ? svSz.x : 224.0f;
		const F32 h = (svSz.y > 1.0f) ? svSz.y : 132.0f;
		UIRect& rr = Registry::GetComponent<UIRect>(gColorPopup.svReticle.Id());
		rr.pos = { UIValue(cp.saturation * w - 5.0f), UIValue((1.0f - cp.value) * h - 5.0f) };
	}
	if (gColorPopup.hueThumb.Valid() && Registry::IsAlive(gColorPopup.hueThumb.Id()) &&
		gColorPopup.huePanel.Valid() && Registry::IsAlive(gColorPopup.huePanel.Id()))
	{
		const Vector2 hSz = Registry::GetComponent<UIRect>(gColorPopup.huePanel.Id()).resolvedSize;
		const F32 w = (hSz.x > 1.0f) ? hSz.x : 224.0f;
		Registry::GetComponent<UIRect>(gColorPopup.hueThumb.Id()).pos.x = UIValue(Math::Clamp(cp.hue, 0.0f, 1.0f) * w - 3.0f);
	}
	if (gColorPopup.showAlpha && gColorPopup.alphaPanel.Valid() && Registry::IsAlive(gColorPopup.alphaPanel.Id()))
	{
		Registry::GetComponent<UIPanel>(gColorPopup.alphaPanel.Id()).color = { cp.color.r, cp.color.g, cp.color.b, 1.0f };
		if (gColorPopup.alphaThumb.Valid() && Registry::IsAlive(gColorPopup.alphaThumb.Id()))
		{
			const Vector2 aSz = Registry::GetComponent<UIRect>(gColorPopup.alphaPanel.Id()).resolvedSize;
			const F32 w = (aSz.x > 1.0f) ? aSz.x : 224.0f;
			Registry::GetComponent<UIRect>(gColorPopup.alphaThumb.Id()).pos.x = UIValue(Math::Clamp(cp.color.a, 0.0f, 1.0f) * w - 3.0f);
		}
	}
	if (gColorPopup.previewSwatch.Valid() && Registry::IsAlive(gColorPopup.previewSwatch.Id()))
	{
		Registry::GetComponent<UIPanel>(gColorPopup.previewSwatch.Id()).color = cp.showAlpha ? cp.color : Color{ cp.color.r, cp.color.g, cp.color.b, 1.0f };
	}

	gColorPopup.suppressInputCallbacks = true;
	if (syncHex && gColorPopup.hexInput.Valid() && Registry::IsAlive(gColorPopup.hexInput.Id()) &&
		!Registry::GetComponent<UITextInput>(gColorPopup.hexInput.Id()).isFocused)
	{
		UI::SetTextInputText(gColorPopup.hexInput, UIColorPicker::FormatHex(cp.color, cp.showAlpha));
	}
	if (syncRgba)
	{
		const F32 vals[4] = { cp.color.r, cp.color.g, cp.color.b, cp.color.a };
		const U32 count = cp.showAlpha ? 4u : 3u;
		for (U32 c = 0; c < count; ++c)
		{
			Entity inp = gColorPopup.rgbaInputs[c];
			if (inp.Valid() && Registry::IsAlive(inp.Id()) &&
				!Registry::GetComponent<UITextInput>(inp.Id()).isFocused)
			{
				UI::SetTextInputText(inp, UI::FormatFloat(vals[c], 2));
			}
		}
	}
	gColorPopup.suppressInputCallbacks = false;
}

void UI::NotifyColorPickerPopupChanged()
{
	if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId) ||
		!Registry::HasComponent<UIColorPicker>(gColorPopup.targetPickerId))
	{
		return;
	}
	SyncColorPickerVisuals(gColorPopup.targetPickerId);
	String act = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId).onColorChangedName;
	if (!act.Empty())
	{
		TriggerAction(act);
	}
}

Entity UI::CreateColorPicker(const UIRectDef& def, const Color& initialColor, bool showAlpha, Entity parent, bool noSerialization, bool showHexLabel)
{
	Entity root = CreatePanel(def, { 0.14f, 0.15f, 0.19f, 1.0f }, parent);
	if (noSerialization) { root.AddComponent<NoSerialization>(); }
	SetBorder(root, 1.0f, { 0.26f, 0.28f, 0.34f, 1.0f }, 4.0f);

	UIInteractable& inter = root.AddComponent<UIInteractable>();
	inter.hoverHighlight = true;

	Color clamped{
		Math::Clamp(initialColor.r, 0.0f, 1.0f),
		Math::Clamp(initialColor.g, 0.0f, 1.0f),
		Math::Clamp(initialColor.b, 0.0f, 1.0f),
		showAlpha ? Math::Clamp(initialColor.a, 0.0f, 1.0f) : 1.0f
	};

	const UIRectDef swatchDef = showHexLabel
		? UIRectDef{ { 3_px, 3_px }, { 26_px, 100_ph }, { 0.0f, 0.0f }, 0_px, 0_px, 6_px, 0_px }
		: UIRectDef{ { 2_px, 2_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 0_px, 4_px, 4_px, 0_px };

	Entity swatch = CreatePanel(swatchDef, clamped, root);
	if (noSerialization) { swatch.AddComponent<NoSerialization>(); }
	UIPanel& swPanel = swatch.GetComponent<UIPanel>();
	swPanel.SetRuntimeTexture(UIPanel::SpecialColorSwatch);
	SetBorder(swatch, 1.0f, { 0.32f, 0.34f, 0.42f, 1.0f }, 3.0f);
	swatch.AddComponent<UIIgnoreHitTest>();

	Entity lbl{};
	if (showHexLabel)
	{
		lbl = CreateText(
			{ { 34_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 0_px, 38_px, 0_px, 0_px },
			UIColorPicker::FormatHex(clamped, showAlpha),
			11_px, false, true, { 0.90f, 0.92f, 0.96f, 1.0f }, root
		);
		if (noSerialization) { lbl.AddComponent<NoSerialization>(); }
		lbl.GetComponent<UIText>().verticalCenter = true;
		lbl.AddComponent<UIIgnoreHitTest>();
	}

	UIColorPicker& cp = root.AddComponent<UIColorPicker>();
	cp.color = clamped;
	cp.showAlpha = showAlpha;
	cp.showHexLabel = showHexLabel;
	cp.swatchEntity = swatch.Id();
	cp.labelEntity = lbl.Valid() ? lbl.Id() : U32_MAX;
	cp.SyncHSVFromColor();

	return root;
}

Entity UI::CreateColorPicker(const UIRectDef& def, const Color& initialColor, bool showAlpha, Function<void(const Color&)> onColor, Entity parent, bool noSerialization, bool showHexLabel)
{
	Entity picker = CreateColorPicker(def, initialColor, showAlpha, parent, noSerialization, showHexLabel);
	if (onColor)
	{
		const String act = GenerateActionName("__UICP");
		Registry::GetComponent<UIColorPicker>(picker.Id()).onColorChangedName = act;
		auto cb = std::make_shared<Function<void(const Color&)>>(Move(onColor));
		RegisterAction(act, [picker, cb]() {
			if (Registry::IsAlive(picker.Id()) && Registry::HasComponent<UIColorPicker>(picker.Id()) && *cb)
			{
				(*cb)(Registry::GetComponent<UIColorPicker>(picker.Id()).color);
			}
		});
	}
	return picker;
}

void UI::SetColorPickerColorById(U32 pickerId, const Color& color, bool triggerCallback)
{
	if (pickerId == U32_MAX || !Registry::IsAlive(pickerId) || !Registry::HasComponent<UIColorPicker>(pickerId)) { return; }
	UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(pickerId);
	cp.color = {
		Math::Clamp(color.r, 0.0f, 1.0f),
		Math::Clamp(color.g, 0.0f, 1.0f),
		Math::Clamp(color.b, 0.0f, 1.0f),
		cp.showAlpha ? Math::Clamp(color.a, 0.0f, 1.0f) : 1.0f
	};
	cp.SyncHSVFromColor();
	SyncColorPickerVisuals(pickerId);

	if (gColorPopup.targetPickerId == pickerId)
	{
		SyncColorPopupVisuals(true, true);
	}
	if (triggerCallback && !cp.onColorChangedName.Empty())
	{
		String act = cp.onColorChangedName;
		TriggerAction(act);
	}
}

void UI::SetColorPickerColor(Entity pickerEntity, const Color& color, bool triggerCallback)
{
	if (!pickerEntity.Valid()) { return; }
	SetColorPickerColorById(pickerEntity.Id(), color, triggerCallback);
}

Color UI::GetColorPickerColor(Entity pickerEntity)
{
	if (!pickerEntity.Valid() || !Registry::IsAlive(pickerEntity.Id()) || !Registry::HasComponent<UIColorPicker>(pickerEntity.Id()))
	{
		return { 1.0f, 1.0f, 1.0f, 1.0f };
	}
	return Registry::GetComponent<UIColorPicker>(pickerEntity.Id()).color;
}

void UI::CloseColorPickerPopup()
{
	if (gColorPopup.root.Valid() && Registry::IsAlive(gColorPopup.root.Id()))
	{
		DestroyChildren(gColorPopup.root);
		Registry::DestroyEntity(gColorPopup.root);
	}
	gColorPopup = {};
}

bool UI::IsColorPickerPopupOpen()
{
	return gColorPopup.root.Valid() && Registry::IsAlive(gColorPopup.root.Id());
}

void UI::OpenColorPickerPopup(Entity pickerEntity)
{
	if (!pickerEntity.Valid()) { return; }
	OpenColorPickerPopupById(pickerEntity.Id());
}

void UI::OpenColorPickerPopupById(U32 targetId)
{
	if (targetId == U32_MAX || !Registry::IsAlive(targetId) || !Registry::HasComponent<UIColorPicker>(targetId))
	{
		return;
	}

	if (IsColorPickerPopupOpen() && gColorPopup.targetPickerId == targetId)
	{
		CloseColorPickerPopup();
		return;
	}

	CloseColorPickerPopup();

	const UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(targetId);
	const bool isEdElem = IsEditorEntity(targetId);

	constexpr F32 popW = 248.0f;
	const F32 popH = cp.showAlpha ? 302.0f : 278.0f;

	Vector2 boundsOrigin{ 0.0f, 0.0f };
	Vector2 boundsSize = WindowSize();
	GetViewportBoundsForEntity(targetId, boundsOrigin, boundsSize);

	const Vector2 anchorAbs = GetAbsoluteUIPosition(targetId);
	const Vector2 anchorSz = Registry::GetComponent<UIRect>(targetId).resolvedSize;
	Vector2 localPos = (anchorAbs - boundsOrigin) + Vector2(0.0f, anchorSz.y + 4.0f);
	if (localPos.y + popH > boundsSize.y - 8.0f)
	{
		localPos.y = (anchorAbs.y - boundsOrigin.y) - popH - 4.0f;
	}
	localPos.x = Math::Clamp(localPos.x, 8.0f, Math::Max(8.0f, boundsSize.x - popW - 8.0f));
	localPos.y = Math::Clamp(localPos.y, 8.0f, Math::Max(8.0f, boundsSize.y - popH - 8.0f));

	gColorPopup.targetPickerId = targetId;
	gColorPopup.showAlpha = cp.showAlpha;
	gColorPopup.openedThisFrame = true;
	gColorPopup.drag = ColorPopupDrag::None;

	gColorPopup.root = CreatePanel({ { localPos.x, localPos.y }, { popW, popH } }, { 0.11f, 0.12f, 0.15f, 0.98f }, {});
	SetBorder(gColorPopup.root, 1.0f, { 0.30f, 0.34f, 0.44f, 1.0f }, 6.0f);

	constexpr F32 pad = 12.0f;
	constexpr F32 innerW = popW - pad * 2.0f;
	F32 cy = pad;

	// 1. 2D SV Square
	constexpr F32 svH = 132.0f;
	gColorPopup.svPanel = CreatePanel({ { pad, cy }, { innerW, svH } }, { cp.hue, 1.0f, 1.0f, 1.0f }, gColorPopup.root);
	gColorPopup.svPanel.GetComponent<UIPanel>().SetRuntimeTexture(UIPanel::SpecialColorSV);
	SetBorder(gColorPopup.svPanel, 1.0f, { 0.25f, 0.27f, 0.34f, 1.0f }, 4.0f);

	gColorPopup.svReticle = CreatePanel({ { cp.saturation * innerW - 5.0f, (1.0f - cp.value) * svH - 5.0f }, { 10_px, 10_px } }, { 1.0f, 1.0f, 1.0f, 0.0f }, gColorPopup.svPanel);
	SetBorder(gColorPopup.svReticle, 2.0f, { 1.0f, 1.0f, 1.0f, 1.0f }, 5.0f);
	gColorPopup.svReticle.AddComponent<UIIgnoreHitTest>();
	cy += svH + 10.0f;

	// 2. Hue Rainbow Bar
	constexpr F32 barH = 16.0f;
	gColorPopup.huePanel = CreatePanel({ { pad, cy }, { innerW, barH } }, { 1.0f, 1.0f, 1.0f, 1.0f }, gColorPopup.root);
	gColorPopup.huePanel.GetComponent<UIPanel>().SetRuntimeTexture(UIPanel::SpecialColorHue);
	SetBorder(gColorPopup.huePanel, 1.0f, { 0.25f, 0.27f, 0.34f, 1.0f }, 4.0f);

	gColorPopup.hueThumb = CreatePanel({ { cp.hue * innerW - 3.0f, -2_px }, { 6_px, barH + 4.0f } }, { 0.96f, 0.97f, 1.0f, 1.0f }, gColorPopup.huePanel);
	SetBorder(gColorPopup.hueThumb, 1.0f, { 0.08f, 0.08f, 0.10f, 1.0f }, 2.0f);
	gColorPopup.hueThumb.AddComponent<UIIgnoreHitTest>();
	cy += barH + 8.0f;

	// 3. Optional Alpha Bar
	if (cp.showAlpha)
	{
		gColorPopup.alphaPanel = CreatePanel({ { pad, cy }, { innerW, barH } }, { cp.color.r, cp.color.g, cp.color.b, 1.0f }, gColorPopup.root);
		gColorPopup.alphaPanel.GetComponent<UIPanel>().SetRuntimeTexture(UIPanel::SpecialColorAlpha);
		SetBorder(gColorPopup.alphaPanel, 1.0f, { 0.25f, 0.27f, 0.34f, 1.0f }, 4.0f);

		gColorPopup.alphaThumb = CreatePanel({ { cp.color.a * innerW - 3.0f, -2_px }, { 6_px, barH + 4.0f } }, { 0.96f, 0.97f, 1.0f, 1.0f }, gColorPopup.alphaPanel);
		SetBorder(gColorPopup.alphaThumb, 1.0f, { 0.08f, 0.08f, 0.10f, 1.0f }, 2.0f);
		gColorPopup.alphaThumb.AddComponent<UIIgnoreHitTest>();
		cy += barH + 8.0f;
	}

	// 4. Preview Swatch + Hex Input
	gColorPopup.previewSwatch = CreatePanel({ { pad, cy }, { 44_px, 24_px } }, cp.color, gColorPopup.root);
	gColorPopup.previewSwatch.GetComponent<UIPanel>().SetRuntimeTexture(UIPanel::SpecialColorSwatch);
	SetBorder(gColorPopup.previewSwatch, 1.0f, { 0.32f, 0.34f, 0.42f, 1.0f }, 4.0f);
	gColorPopup.previewSwatch.AddComponent<UIIgnoreHitTest>();

	gColorPopup.hexInput = CreateTextInput({ { pad + 52.0f, cy }, { innerW - 52.0f, 24_px } }, gColorPopup.root, true);
	UITextInput& hexComp = Registry::GetComponent<UITextInput>(gColorPopup.hexInput.Id());
	hexComp.hintText = cp.showAlpha ? "#RRGGBBAA" : "#RRGGBB";
	SetTextInputText(gColorPopup.hexInput, UIColorPicker::FormatHex(cp.color, cp.showAlpha));
	hexComp.onChangeName = "__UICP_Hex";
	RegisterAction("__UICP_Hex", []() {
		if (gColorPopup.suppressInputCallbacks || !gColorPopup.hexInput.Valid() || !Registry::IsAlive(gColorPopup.hexInput.Id())) { return; }
		if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId)) { return; }
		UIColorPicker& t = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId);
		Color parsed = t.color;
		if (UIColorPicker::TryParseHex(Registry::GetComponent<UITextInput>(gColorPopup.hexInput.Id()).text.View(), parsed, true))
		{
			if (!t.showAlpha) { parsed.a = 1.0f; }
			t.color = parsed;
			t.SyncHSVFromColor();
			SyncColorPopupVisuals(false, true);
			UI::NotifyColorPickerPopupChanged();
		}
	});
	cy += 30.0f;

	// 5. R / G / B / (A) drag-to-edit inputs
	const U32 chCount = cp.showAlpha ? 4u : 3u;
	constexpr F32 chGap = 4.0f;
	const F32 chW = (innerW - chGap * static_cast<F32>(chCount - 1)) / static_cast<F32>(chCount);
	const F32 initVals[4] = { cp.color.r, cp.color.g, cp.color.b, cp.color.a };
	const char* chHints[4] = { "R", "G", "B", "A" };
	for (U32 c = 0; c < chCount; ++c)
	{
		Entity inp = CreateTextInput({ { pad + (chW + chGap) * static_cast<F32>(c), cy }, { chW, 24_px } }, gColorPopup.root, true);
		UITextInput& ti = Registry::GetComponent<UITextInput>(inp.Id());
		ti.type = UITextInput::InputType::Float;
		ti.dragSpeed = 0.008f;
		ti.hintText = chHints[c];
		SetTextInputText(inp, UI::FormatFloat(initVals[c], 2));
		const String act(FORMAT, "__UICP_Ch_", c);
		ti.onChangeName = act;
		gColorPopup.rgbaInputs[c] = inp;
		RegisterAction(act, [c]() {
			if (gColorPopup.suppressInputCallbacks) { return; }
			Entity inEnt = gColorPopup.rgbaInputs[c];
			if (!inEnt.Valid() || !Registry::IsAlive(inEnt.Id())) { return; }
			if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId)) { return; }
			F32 parsed = 0.0f;
			if (UI::TryParseFloat(Registry::GetComponent<UITextInput>(inEnt.Id()).text, parsed))
			{
				UIColorPicker& t = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId);
				parsed = Math::Clamp(parsed, 0.0f, 1.0f);
				if (c == 0) t.color.r = parsed;
				else if (c == 1) t.color.g = parsed;
				else if (c == 2) t.color.b = parsed;
				else t.color.a = parsed;
				t.SyncHSVFromColor();
				SyncColorPopupVisuals(true, false);
				UI::NotifyColorPickerPopupChanged();
			}
		});
	}
	cy += 30.0f;

	// 6. Quick Color Preset Swatches (12 chips)
	static constexpr Color kPresets[12] = {
		{ 1.00f, 1.00f, 1.00f, 1.0f },
		{ 0.72f, 0.74f, 0.78f, 1.0f },
		{ 0.30f, 0.32f, 0.38f, 1.0f },
		{ 0.06f, 0.06f, 0.08f, 1.0f },
		{ 0.94f, 0.26f, 0.28f, 1.0f },
		{ 1.00f, 0.56f, 0.18f, 1.0f },
		{ 1.00f, 0.84f, 0.28f, 1.0f },
		{ 0.28f, 0.84f, 0.44f, 1.0f },
		{ 0.24f, 0.82f, 0.96f, 1.0f },
		{ 0.30f, 0.56f, 0.98f, 1.0f },
		{ 0.74f, 0.40f, 0.98f, 1.0f },
		{ 1.00f, 0.86f, 0.65f, 1.0f }
	};
	constexpr F32 chipGap = 3.0f;
	const F32 chipW = (innerW - chipGap * 11.0f) / 12.0f;
	for (U32 pi = 0; pi < 12; ++pi)
	{
		const Color pc = kPresets[pi];
		Button chip = CreateButton({ { pad + (chipW + chipGap) * static_cast<F32>(pi), cy }, { chipW, 18_px } }, "", [pc]() {
			if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId)) { return; }
			UIColorPicker& t = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId);
			t.color.r = pc.r;
			t.color.g = pc.g;
			t.color.b = pc.b;
			if (!t.showAlpha) { t.color.a = 1.0f; }
			t.SyncHSVFromColor();
			SyncColorPopupVisuals(true, true);
			UI::NotifyColorPickerPopupChanged();
		}, pc, gColorPopup.root, true, true);
		SetBorder(chip.entity, 1.0f, { 0.28f, 0.30f, 0.38f, 1.0f }, 3.0f);
	}

	MarkNoSerialization(gColorPopup.root, isEdElem);
	BringOverlayToFront(gColorPopup.root.Id());
	ResolveUnits();
}

void UI::ProcessColorPicker(U32 id)
{
	if (!Registry::IsAlive(id) || !Registry::HasComponent<UIColorPicker>(id)) { return; }
	if (id == hoveredEntity)
	{
		cursorChanged = true;
		Platform::SetCursorType(CursorType::Hand);
	}
	if (Input::OnButtonDown(ButtonCode::LeftMouse) && id == hoveredEntity)
	{
		OpenColorPickerPopupById(id);
	}
}

void UI::UpdateColorPickerPopup()
{
	if (!IsColorPickerPopupOpen()) { return; }

	if (gColorPopup.targetPickerId == U32_MAX || !Registry::IsAlive(gColorPopup.targetPickerId) ||
		!Registry::HasComponent<UIColorPicker>(gColorPopup.targetPickerId))
	{
		CloseColorPickerPopup();
		return;
	}

	if (Input::OnButtonDown(ButtonCode::Escape))
	{
		CloseColorPickerPopup();
		return;
	}

	const Vector2 mouse = Input::MousePosition();

	if (gColorPopup.openedThisFrame)
	{
		gColorPopup.openedThisFrame = false;
		return;
	}

	if (IsPointInEntity(gColorPopup.svPanel, mouse) ||
		IsPointInEntity(gColorPopup.huePanel, mouse) ||
		(gColorPopup.showAlpha && IsPointInEntity(gColorPopup.alphaPanel, mouse)))
	{
		cursorChanged = true;
		Platform::SetCursorType(CursorType::Hand);
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		if (IsPointInEntity(gColorPopup.svPanel, mouse))
		{
			gColorPopup.drag = ColorPopupDrag::SV;
			ClearFocus();
		}
		else if (IsPointInEntity(gColorPopup.huePanel, mouse))
		{
			gColorPopup.drag = ColorPopupDrag::Hue;
			ClearFocus();
		}
		else if (gColorPopup.showAlpha && IsPointInEntity(gColorPopup.alphaPanel, mouse))
		{
			gColorPopup.drag = ColorPopupDrag::Alpha;
			ClearFocus();
		}
		else if (!IsPointInEntity(gColorPopup.root, mouse) &&
			!PointInEntityIdRect(gColorPopup.targetPickerId, mouse))
		{
			CloseColorPickerPopup();
			return;
		}
	}

	if (gColorPopup.drag != ColorPopupDrag::None)
	{
		if (!Input::ButtonDown(ButtonCode::LeftMouse))
		{
			gColorPopup.drag = ColorPopupDrag::None;
		}
		else
		{
			UIColorPicker& cp = Registry::GetComponent<UIColorPicker>(gColorPopup.targetPickerId);
			bool changed = false;

			if (gColorPopup.drag == ColorPopupDrag::SV && gColorPopup.svPanel.Valid() && Registry::IsAlive(gColorPopup.svPanel.Id()))
			{
				const Vector2 p = GetAbsoluteUIPosition(gColorPopup.svPanel.Id());
				const Vector2 sz = Registry::GetComponent<UIRect>(gColorPopup.svPanel.Id()).resolvedSize;
				const F32 s = Math::Clamp((mouse.x - p.x) / Math::Max(1.0f, sz.x), 0.0f, 1.0f);
				const F32 v = 1.0f - Math::Clamp((mouse.y - p.y) / Math::Max(1.0f, sz.y), 0.0f, 1.0f);
				if (s != cp.saturation || v != cp.value)
				{
					cp.saturation = s;
					cp.value = v;
					UIColorPicker::HSVToRGB(cp.hue, cp.saturation, cp.value, cp.color.r, cp.color.g, cp.color.b);
					changed = true;
				}
			}
			else if (gColorPopup.drag == ColorPopupDrag::Hue && gColorPopup.huePanel.Valid() && Registry::IsAlive(gColorPopup.huePanel.Id()))
			{
				const Vector2 p = GetAbsoluteUIPosition(gColorPopup.huePanel.Id());
				const Vector2 sz = Registry::GetComponent<UIRect>(gColorPopup.huePanel.Id()).resolvedSize;
				const F32 h = Math::Clamp((mouse.x - p.x) / Math::Max(1.0f, sz.x), 0.0f, 0.9999f);
				if (h != cp.hue)
				{
					cp.hue = h;
					UIColorPicker::HSVToRGB(cp.hue, cp.saturation, cp.value, cp.color.r, cp.color.g, cp.color.b);
					changed = true;
				}
			}
			else if (gColorPopup.drag == ColorPopupDrag::Alpha && gColorPopup.alphaPanel.Valid() && Registry::IsAlive(gColorPopup.alphaPanel.Id()))
			{
				const Vector2 p = GetAbsoluteUIPosition(gColorPopup.alphaPanel.Id());
				const Vector2 sz = Registry::GetComponent<UIRect>(gColorPopup.alphaPanel.Id()).resolvedSize;
				const F32 a = Math::Clamp((mouse.x - p.x) / Math::Max(1.0f, sz.x), 0.0f, 1.0f);
				if (a != cp.color.a)
				{
					cp.color.a = a;
					changed = true;
				}
			}

			if (changed)
			{
				SyncColorPopupVisuals(true, true);
				NotifyColorPickerPopupChanged();
			}
		}
	}
}
