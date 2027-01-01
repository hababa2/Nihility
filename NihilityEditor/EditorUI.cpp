#include "EditorUI.hpp"
#include "Editor.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Resources.hpp"
#include "../Assets/shaders/includes/ShaderTypes.h"

#include <cmath>
#include <algorithm>
#include <memory>

namespace EditorUI
{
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

	// ---- Modal Card Scaffolding ----

	ModalFrame BeginModal(
		Entity backdrop,
		const String& title,
		F32 minW, F32 maxW,
		F32 minH, F32 maxH,
		F32 pad,
		F32 titleFontSize,
		F32 viewportMargin)
	{
		UI::DestroyChildren(backdrop);

		const Vector2 vp = UI::WindowSize();
		ModalFrame mf{};
		mf.backdrop = backdrop;
		mf.pad = pad;
		mf.cardW = Math::Clamp(vp.x - viewportMargin, minW, maxW);
		mf.cardH = Math::Clamp(vp.y - viewportMargin, minH, maxH);
		mf.innerW = mf.cardW - pad * 2.0f;

		mf.card = UI::CreatePanel(
			{ { (vp.x - mf.cardW) * 0.5f, (vp.y - mf.cardH) * 0.5f }, { mf.cardW, mf.cardH } },
			EditorTheme::SurfaceAlt, backdrop
		);
		UI::SetBorder(mf.card, 1.0f, EditorTheme::BorderSubtle, 8.0f);

		if (!title.Empty())
		{
			UI::CreateLabel({ { pad, 14_px }, { mf.innerW, 26_px } }, title, titleFontSize, EditorTheme::TextPrimary, mf.card, false, false, true);
			mf.contentY = 48.0f;
		}
		else
		{
			mf.contentY = pad;
		}
		return mf;
	}

	void SaveScrollOffset(Entity scrollViewport, F32& outSavedY)
	{
		if (scrollViewport.Valid() && Registry::IsAlive(scrollViewport.Id()) &&
			Registry::HasComponent<UIScrollArea>(scrollViewport.Id()))
		{
			outSavedY = Registry::GetComponent<UIScrollArea>(scrollViewport.Id()).scrollOffset.y;
		}
	}

	void RestoreScrollOffset(Entity scrollViewport, F32 savedY)
	{
		if (savedY != 0.0f && scrollViewport.Valid() && Registry::IsAlive(scrollViewport.Id()) &&
			Registry::HasComponent<UIScrollArea>(scrollViewport.Id()))
		{
			Registry::GetComponent<UIScrollArea>(scrollViewport.Id()).scrollOffset.y = savedY;
		}
	}

	// ---- Shared World-Space Editor Overlay Primitives ----

	void SubmitWorldQuad(const Vector2& pos, const Vector2& size, F32 rotationRad, const Vector4& color, U32 zIndex)
	{
		Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(pos, 0.0f));
		if (rotationRad != 0.0f)
		{
			model = Matrix4::RotateRadians(model, rotationRad, Vector3(0.0f, 0.0f, 1.0f));
		}
		model = Matrix4::Scale(model, Vector3(size, 1.0f));

		SpriteData data{};
		data.model = model;
		data.color = color;
		data.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.textureIndex = Resources::GetDefaultWhiteBindlessIndex();
		data.normalTextureIndex = Renderer::InvalidBindlessIndex;
		data.zIndex = zIndex;
		data.castShadow = 0;
		Renderer::SubmitSprite(data);
	}

	void SubmitWorldWireBox(const Vector2& center, const Vector2& halfExtents, F32 thickness, const Vector4& color, U32 zIndex)
	{
		const F32 w = halfExtents.x * 2.0f + thickness;
		const F32 h = halfExtents.y * 2.0f + thickness;
		SubmitWorldQuad({ center.x, center.y - halfExtents.y }, { w, thickness }, 0.0f, color, zIndex);
		SubmitWorldQuad({ center.x, center.y + halfExtents.y }, { w, thickness }, 0.0f, color, zIndex);
		SubmitWorldQuad({ center.x - halfExtents.x, center.y }, { thickness, h }, 0.0f, color, zIndex);
		SubmitWorldQuad({ center.x + halfExtents.x, center.y }, { thickness, h }, 0.0f, color, zIndex);
	}

	void SubmitWorldLine(const Vector2& a, const Vector2& b, F32 thickness, const Vector4& color, U32 zIndex)
	{
		const Vector2 d = b - a;
		const F32 len = d.Length();
		if (len < 1e-4f) { return; }
		const Vector2 mid = (a + b) * 0.5f;
		const F32 angle = std::atan2(d.y, d.x);
		SubmitWorldQuad(mid, { len, thickness }, angle, color, zIndex);
	}

	// ---- Editor Asset Drop-Target Field ----

	void AssetField(
		UIPropertyLayout& layout,
		const String& label,
		AssetType assetType,
		AssetId currentId,
		const String& actionKey,
		Function<void(const String& assetKey)> onSelectKey,
		const UIFieldOpts& opts)
	{
		const F32 usableW = Math::Max(60.0f, layout.width - opts.rightReserve);
		F32 ctrlX = layout.CtrlX();
		F32 ctrlW = layout.CtrlW(opts.rightReserve);
		if (layout.stacked)
		{
			UI::CreateLabel({ { layout.x, layout.y }, { usableW, 15_px } }, label, 11.0f, opts.labelColor, layout.parent, false, false, true);
			layout.y += 16.0f;
			ctrlX = layout.x;
			ctrlW = layout.width;
		}
		else
		{
			UI::CreateLabel({ { layout.x, layout.y }, { layout.labelWidth, layout.rowHeight } }, label, 11.0f, opts.labelColor, layout.parent, false, true, true);
		}

		String curName = "(None)";
		if (currentId != InvalidAssetId)
		{
			const String key = AssetRegistry::GetAssetKey(currentId);
			curName = !key.Empty() ? ShortAssetLabel(key) : String(FORMAT, "0x{:08X}", currentId);
		}

		auto cb = std::make_shared<Function<void(const String&)>>(Move(onSelectKey));

		Entity dropSlot = UI::CreatePanel({ { ctrlX, layout.y - 1.0f }, { ctrlW, layout.rowHeight + 2.0f } }, { 0.13f, 0.14f, 0.17f, 0.90f }, layout.parent);
		UI::SetBorder(dropSlot, 1.0f, EditorTheme::BorderSubtle, 4.0f);
		dropSlot.AddComponent<UIIgnoreHitTest>();
		Editor::RegisterAssetDropTarget(dropSlot, assetType, [cb](const AssetEntry& dropped) {
			if (*cb) { (*cb)(dropped.assetKey); }
		});

		F32 thumbOff = 0.0f;
		if (assetType == AssetType::Texture)
		{
			Entity thumb = UI::CreatePanel({ { ctrlX, layout.y }, { layout.rowHeight, layout.rowHeight } }, { 1.0f, 1.0f, 1.0f, 1.0f }, layout.parent);
			UI::SetBorder(thumb, 1.0f, EditorTheme::BorderSubtle, 3.0f);
			if (currentId != InvalidAssetId)
			{
				Resources::Load<Texture>(currentId);
				Registry::GetComponent<UIPanel>(thumb.Id()).SetTexture(currentId);
			}
			else
			{
				Registry::GetComponent<UIPanel>(thumb.Id()).color = { 0.25f, 0.25f, 0.28f, 1.0f };
			}
			thumb.AddComponent<UIIgnoreHitTest>();
			thumbOff = layout.rowHeight + 4.0f;
		}

		const F32 btnW = 22.0f;
		const F32 clrW = 26.0f;
		const F32 nameW = Math::Max(40.0f, ctrlW - thumbOff - btnW * 2.0f - clrW - 10.0f);

		const String curKey = (currentId != InvalidAssetId) ? AssetRegistry::GetAssetKey(currentId) : String();
		auto CycleAsset = [assetType, curKey, cb](I32 dir) {
			if (!(*cb)) { return; }
			const String nextKey = CycleAssetKey(assetType, curKey, dir);
			if (!nextKey.Empty()) { (*cb)(nextKey); }
		};

		UI::CreateButton({ { ctrlX + thumbOff, layout.y }, { btnW, layout.rowHeight } }, "<", [CycleAsset]() { CycleAsset(-1); }, EditorTheme::ButtonIdle, layout.parent, true, true);

		UI::CreateLabel({ { ctrlX + thumbOff + btnW + 3.0f, layout.y }, { nameW, layout.rowHeight } }, curName, 11.0f, EditorTheme::TextPrimary, layout.parent, true, true, true);

		UI::CreateButton({ { ctrlX + thumbOff + btnW + nameW + 6.0f, layout.y }, { btnW, layout.rowHeight } }, ">", [CycleAsset]() { CycleAsset(1); }, EditorTheme::ButtonIdle, layout.parent, true, true);

		UI::CreateButton({ { ctrlX + ctrlW - clrW, layout.y }, { clrW, layout.rowHeight } }, "x", [cb]() {
			if (*cb) { (*cb)(""); }
		}, EditorTheme::DangerBg, layout.parent, true, true);

		layout.Advance();
	}
}
