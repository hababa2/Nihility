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
	inline const Color SurfaceCard   = { 0.145f, 0.148f, 0.175f, 1.0f };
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
	inline const Color PrefabBlue    = { 0.26f, 0.56f, 0.92f, 1.0f };
	inline const Color PrefabBanner  = { 0.14f, 0.23f, 0.34f, 1.0f };

	inline constexpr F32 TopBarHeight        = 44.0f;
	inline constexpr F32 StatusBarHeight     = 26.0f;
	inline constexpr F32 ViewportPadding     = 6.0f;
	inline constexpr F32 PaletteHeaderHeight = 34.0f;
}

namespace EditorUI
{
	bool IsValidFileName(StringView name);
	String ShortAssetLabel(const String& key);
	String CycleAssetKey(AssetType type, const String& currentKey, I32 dir);

	// ---- Modal Card Scaffolding ----

	struct ModalFrame
	{
		Entity backdrop{};
		Entity card{};
		F32 cardW = 0.0f;
		F32 cardH = 0.0f;
		F32 pad = 20.0f;
		F32 innerW = 0.0f;
		F32 contentY = 0.0f;
	};

	ModalFrame BeginModal(
		Entity backdrop,
		const String& title,
		F32 minW, F32 maxW,
		F32 minH, F32 maxH,
		F32 pad = 20.0f,
		F32 titleFontSize = 19.0f,
		F32 viewportMargin = 32.0f);

	void SaveScrollOffset(Entity scrollViewport, F32& outSavedY);
	void RestoreScrollOffset(Entity scrollViewport, F32 savedY);

	// ---- Shared World-Space Editor Overlay Primitives ----

	void SubmitWorldQuad(const Vector2& pos, const Vector2& size, F32 rotationRad, const Vector4& color, U32 zIndex);
	void SubmitWorldWireBox(const Vector2& center, const Vector2& halfExtents, F32 thickness, const Vector4& color, U32 zIndex);
	void SubmitWorldLine(const Vector2& a, const Vector2& b, F32 thickness, const Vector4& color, U32 zIndex);

	// ---- Editor Asset Drop-Target Field ----

	void AssetField(
		UIPropertyLayout& layout,
		const String& label,
		AssetType assetType,
		AssetId currentId,
		const String& actionKey,
		Function<void(const String& assetKey)> onSelectKey,
		const UIFieldOpts& opts = {});
}
