#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Components/Registry.hpp"
#include "Rendering/UI.hpp"
#include "Resources/AssetRegistry.hpp"

namespace EditorTheme
{
	inline const Color BgDark        = { 0.09f, 0.09f, 0.10f, 1.0f };
	inline const Color Surface       = { 0.13f, 0.13f, 0.15f, 1.0f };
	inline const Color SurfaceAlt    = { 0.16f, 0.16f, 0.19f, 1.0f };
	inline const Color SurfaceDark   = { 0.08f, 0.08f, 0.10f, 1.0f };
	inline const Color BorderSubtle  = { 0.22f, 0.22f, 0.26f, 1.0f };
	inline const Color ButtonIdle    = { 0.21f, 0.21f, 0.25f, 1.0f };
	inline const Color ButtonActive  = { 0.24f, 0.48f, 0.78f, 1.0f };
	inline const Color PlayActive    = { 0.22f, 0.56f, 0.34f, 1.0f };
	inline const Color PauseActive   = { 0.68f, 0.50f, 0.16f, 1.0f };
	inline const Color StopActive    = { 0.65f, 0.24f, 0.24f, 1.0f };
	inline const Color DangerBg      = { 0.36f, 0.20f, 0.22f, 1.0f };
	inline const Color TextPrimary   = { 0.93f, 0.93f, 0.96f, 1.0f };
	inline const Color TextMuted     = { 0.60f, 0.62f, 0.68f, 1.0f };
	inline const Color SelectionGold = { 1.00f, 0.80f, 0.24f, 1.0f };
	inline const Color AccentGreen   = { 0.28f, 0.80f, 0.44f, 1.0f };
	inline const Color AccentBlue    = { 0.35f, 0.70f, 1.00f, 1.0f };
	inline const Color EventBadge    = { 0.95f, 0.62f, 0.22f, 1.0f };
}

namespace EditorUI
{
	void SetHidden(Entity entity, bool hidden);
	void MarkNoSerialization(Entity root);
	void SetRectPixels(Entity entity, F32 x, F32 y, F32 w, F32 h);
	void SetBorder(Entity entity, F32 thickness, const Color& color, F32 radius = -1.0f);
	void SetInputValue(Entity inputEntity, const String& value, const String& hint = "");
	void SetButtonColor(Entity btnEntity, const Color& bgColor);
	void SetCheckboxVisual(Entity cbEntity, bool checked);

	String FormatFloat(F32 value, I32 decimals = 1);
	bool TryParseFloat(const String& s, F32& outVal);
	bool IsValidFileName(StringView name);
	String ShortAssetLabel(const String& key);
	String CycleAssetKey(AssetType type, const String& currentKey, I32 dir);

	Entity CreateDivider(Entity parent, F32 x, F32 y, F32 width);
	Entity CreateLabel(Entity parent, F32 x, F32 y, F32 w, F32 h, const String& text, F32 fontSize, const Color& color, bool center = false, bool vCenter = true);

	void CreateCyclePicker(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		const String& label,
		const String& prevAction, const String& nextAction,
		Function<void()> onPrev, Function<void()> onNext);

	Entity CreateFloatInput(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		F32 value, I32 decimals,
		const String& actionName,
		Function<void(F32)> onValue,
		const String& hint = "");

	Entity CreateIntInput(
		Entity parent, F32 x, F32 y, F32 w, F32 h,
		I32 value,
		const String& actionName,
		Function<void(I32)> onValue,
		const String& hint = "");
}
