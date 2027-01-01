#include "UI.hpp"

#include "Nihility.hpp"
#include "Platform/Platform.hpp"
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


static U32 FindMaxSubtreeZ(U32 nodeId, SparseSet<UIRect>& rectSet, SparseSet<UIHierarchy>& hierSet)
{
	U32 maxZ = rectSet.Has(nodeId) ? rectSet.Get(nodeId).zIndex : 0;
	if (hierSet.Has(nodeId))
	{
		const Vector<Entity>& children = hierSet.Get(nodeId).children;
		for (Entity child : children)
		{
			const U32 cid = child.Id();
			if (child.Valid() && Registry::IsAlive(cid))
			{
				maxZ = Math::Max(maxZ, FindMaxSubtreeZ(cid, rectSet, hierSet));
			}
		}
	}
	return maxZ;
}


void UI::UpdateVisuals()
{
	if (!Renderer::IsFrameActive()) { return; }

	U32 frame = Renderer::FrameIndex();
	Vector<UIDrawCmd>& commands = drawCommands[frame];
	commands.Clear();

	SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
	SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
	SparseSet<UIPanel>& panelSet = Registry::GetSet<UIPanel>();
	SparseSet<UIText>& textSet = Registry::GetSet<UIText>();
	SparseSet<UIInteractable>& interactSet = Registry::GetSet<UIInteractable>();
	SparseSet<UIScrollArea>& scrollSet = Registry::GetSet<UIScrollArea>();
	SparseSet<UIEditorElement>& editorElemSet = Registry::GetSet<UIEditorElement>();

	struct RenderItem
	{
		U32 zIndex;
		U8 pass; // 0 = Panel, 1 = Text, 2 = Scrollbar
		U32 id;
	};

	const bool inEditor = Nihility::IsEditorMode();
	static constexpr U32 GameUIBaseZ = 20;

	static Vector<RenderItem> renderItems;
	renderItems.Clear();

	std::span<const U32> rectEntities = rectSet.GetDenseEntities();
	std::span<UIRect> rectData = rectSet.GetDenseData();
	for (U64 i = 0; i < rectEntities.size(); ++i)
	{
		const UIRect& rect = rectData[i];
		if (rect.cascadedHidden) { continue; }
		if (rect.cachedScissor.extent.x == 0 || rect.cachedScissor.extent.y == 0) { continue; }

		const U32 id = rectEntities[i];
		const bool hasPanel = panelSet.Has(id);
		const bool hasText = textSet.Has(id);
		if (!hasPanel && !hasText) { continue; }

		const U32 z = rect.zIndex + ((inEditor && !editorElemSet.Has(id)) ? GameUIBaseZ : 0u);
		if (hasPanel) { renderItems.Push({ z, 0, id }); }
		if (hasText)  { renderItems.Push({ z, 1, id }); }
	}

	std::span<const U32> scrollEntities = scrollSet.GetDenseEntities();
	for (U64 i = 0; i < scrollEntities.size(); ++i)
	{
		const U32 id = scrollEntities[i];
		if (!rectSet.Has(id)) { continue; }

		const UIScrollArea& scroll = scrollSet.Get(id);
		const UIRect& rect = rectSet.Get(id);
		if (!scroll.showScrollbar || rect.cascadedHidden) { continue; }
		if (rect.cachedScissor.extent.x == 0 || rect.cachedScissor.extent.y == 0) { continue; }

		const U32 zOff = (inEditor && !editorElemSet.Has(id)) ? GameUIBaseZ : 0u;
		U32 maxZ = Math::Max(rect.zIndex, FindMaxSubtreeZ(id, rectSet, hierSet)) + zOff;
		renderItems.Push({ maxZ, 2, id });
	}

	std::stable_sort(renderItems.begin(), renderItems.end(), [](const RenderItem& a, const RenderItem& b) {
		if (a.zIndex != b.zIndex) { return a.zIndex < b.zIndex; }
		return a.pass < b.pass;
	});

	static Vector<UIVertex> panelVertices;
	static Vector<U32> panelIndices;
	static Vector<TextVertex> textVertices;
	static Vector<U32> textIndices;
	panelVertices.Clear();
	panelIndices.Clear();
	textVertices.Clear();
	textIndices.Clear();

	Vector2 vp = WindowSize();
	Matrix4 uiProjection = Matrix4::Orthographic(0.0f, vp.x, 0.0f, vp.y, -1.0f, 1.0f);
	const Vector2 projOffset = (uiProjection * Vector4(0.0f, 0.0f, 0.0f, 1.0f)).xy();
	const Vector2 projScale = (uiProjection * Vector4(1.0f, 1.0f, 0.0f, 1.0f)).xy() - projOffset;

	UIDrawCmd currentCmd{};
	currentCmd.scissor = { { (U32)vp.x, (U32)vp.y },{ 0, 0 } };

	auto ProcessBatch = [&](UIDrawType type, const Scissor& clipRect, U32 currentIndexOffset) {
		bool scissorChanged = clipRect.offset.x != currentCmd.scissor.offset.x || clipRect.extent.x != currentCmd.scissor.extent.x ||
			clipRect.offset.y != currentCmd.scissor.offset.y || clipRect.extent.y != currentCmd.scissor.extent.y;
		bool typeChanged = type != currentCmd.type;

		if (scissorChanged || typeChanged)
		{
			if (currentCmd.indexCount > 0) { commands.Push(currentCmd); }
			currentCmd = {};
			currentCmd.type = type;
			currentCmd.scissor = clipRect;
			currentCmd.indexOffset = currentIndexOffset;
		}
	};

	AssetId lastPanelAssetId = InvalidAssetId;
	U32 lastPanelBindlessSlot = U32_MAX;

	for (const RenderItem& item : renderItems)
	{
		const U32 id = item.id;
		const UIRect& rect = rectSet.Get(id);
		const Scissor& clipRect = rect.cachedScissor;
		const Vector2& absPos = rect.cachedAbsPos;

		if (item.pass == 2)
		{
			const UIScrollArea& scroll = scrollSet.Get(id);
			F32 visibleH = (F32)clipRect.extent.y;
			if (scroll.contentHeight <= visibleH + 1.0f) { continue; }

			constexpr F32 BarWidth = UIScrollArea::ScrollbarWidth;
			constexpr F32 BarMargin = UIScrollArea::ScrollbarMargin;
			F32 trackX = absPos.x + rect.resolvedSize.x - BarWidth - BarMargin;
			F32 trackY = absPos.y + BarMargin;
			F32 trackH = Math::Max(1.0f, rect.resolvedSize.y - BarMargin * 2.0f);

			F32 scrollSpan = Math::Max(1.0f, scroll.contentHeight - visibleH);
			F32 frac = Math::Clamp((scroll.padding - scroll.scrollOffset.y) / scrollSpan, 0.0f, 1.0f);

			F32 thumbH = Math::Clamp(trackH * (visibleH / scroll.contentHeight), 24.0f, trackH);
			F32 thumbY = trackY + frac * (trackH - thumbH);

			auto EmitBarQuad = [&](Vector2 pos, Vector2 size, const Vector4& col, F32 radius)
			{
				ProcessBatch(UIDrawType::Panel, clipRect, (U32)panelIndices.Size());
				U32 vOff = (U32)panelVertices.Size();
				const Vector2 bl{ pos.x * projScale.x + projOffset.x, pos.y * projScale.y + projOffset.y };
				const Vector2 tr{ (pos.x + size.x) * projScale.x + projOffset.x, (pos.y + size.y) * projScale.y + projOffset.y };
				Vector4 noBorder{ 0.0f };
				panelVertices.Push({ { bl.x, bl.y }, { 0.0f, 0.0f }, { 0.0f, 0.0f }, col, U32_MAX, size, radius, 0.0f, noBorder });
				panelVertices.Push({ { tr.x, bl.y }, { 1.0f, 0.0f }, { 1.0f, 0.0f }, col, U32_MAX, size, radius, 0.0f, noBorder });
				panelVertices.Push({ { tr.x, tr.y }, { 1.0f, 1.0f }, { 1.0f, 1.0f }, col, U32_MAX, size, radius, 0.0f, noBorder });
				panelVertices.Push({ { bl.x, tr.y }, { 0.0f, 1.0f }, { 0.0f, 1.0f }, col, U32_MAX, size, radius, 0.0f, noBorder });
				panelIndices.Push(vOff + 0);
				panelIndices.Push(vOff + 1);
				panelIndices.Push(vOff + 2);
				panelIndices.Push(vOff + 2);
				panelIndices.Push(vOff + 3);
				panelIndices.Push(vOff + 0);
				currentCmd.indexCount += 6;
			};

			const Vector4 thumbCol = scroll.isDraggingScrollbar
				? Vector4(0.76f, 0.84f, 0.96f, 0.95f)
				: (scroll.isHoveringScrollbar ? Vector4(0.66f, 0.70f, 0.78f, 0.88f) : Vector4(0.52f, 0.54f, 0.60f, 0.72f));
			EmitBarQuad({ trackX, trackY }, { BarWidth, trackH }, { 0.08f, 0.08f, 0.10f, 0.45f }, BarWidth * 0.5f);
			EmitBarQuad({ trackX, thumbY }, { BarWidth, thumbH }, thumbCol, BarWidth * 0.5f);
			continue;
		}

		if (item.pass == 0)
		{
			const F32 clipMinX = (F32)clipRect.offset.x;
			const F32 clipMinY = (F32)clipRect.offset.y;
			const F32 clipMaxX = clipMinX + (F32)clipRect.extent.x;
			const F32 clipMaxY = clipMinY + (F32)clipRect.extent.y;

			const bool isRotated = (Math::Abs(rect.cascadedRotation) > 1e-4f);
			const bool visiblePanel =
				rect.resolvedSize.x > 0.0f && rect.resolvedSize.y > 0.0f &&
				(isRotated || (absPos.x < clipMaxX && absPos.y < clipMaxY &&
				(absPos.x + rect.resolvedSize.x) > clipMinX &&
				(absPos.y + rect.resolvedSize.y) > clipMinY));

			if (visiblePanel)
			{
				ProcessBatch(UIDrawType::Panel, clipRect, (U32)panelIndices.Size());
				const UIPanel& panel = panelSet.Get(id);

				U32 bindlessIndex = U32_MAX;
				if (panel.runtimeTextureIndex != U32_MAX)
				{
					bindlessIndex = panel.runtimeTextureIndex;
				}
				else if (panel.textureAssetId != InvalidAssetId)
				{
					if (panel.textureAssetId != lastPanelAssetId)
					{
						lastPanelAssetId = panel.textureAssetId;
						lastPanelBindlessSlot = Resources::GetTextureBindlessIndex(lastPanelAssetId);
					}
					bindlessIndex = lastPanelBindlessSlot;
				}

				U32 vertexOffset = (U32)panelVertices.Size();

				const Vector2 bl{ absPos.x * projScale.x + projOffset.x, absPos.y * projScale.y + projOffset.y };
				const Vector2 tr{ (absPos.x + rect.resolvedSize.x) * projScale.x + projOffset.x, (absPos.y + rect.resolvedSize.y) * projScale.y + projOffset.y };

				Color drawColor = panel.color;
				F32 bThick = panel.borderThickness;
				Color bColor = panel.borderColor;
				if (interactSet.Has(id))
				{
					const UIInteractable& inter = interactSet.Get(id);
					if (inter.hoverHighlight)
					{
						if (inter.isPressed)
						{
							drawColor.r = Math::Max(0.0f, drawColor.r * 0.84f);
							drawColor.g = Math::Max(0.0f, drawColor.g * 0.84f);
							drawColor.b = Math::Max(0.0f, drawColor.b * 0.84f);
							if (bThick < 1.0f)
							{
								bThick = 1.0f;
								bColor = { 0.45f, 0.72f, 1.0f, 0.72f };
							}
						}
						else if (inter.isHovered)
						{
							const F32 luma = drawColor.r * 0.299f + drawColor.g * 0.587f + drawColor.b * 0.114f;
							if (luma < 0.72f)
							{
								drawColor.r = Math::Min(1.0f, drawColor.r * 1.18f + 0.055f);
								drawColor.g = Math::Min(1.0f, drawColor.g * 1.18f + 0.055f);
								drawColor.b = Math::Min(1.0f, drawColor.b * 1.18f + 0.055f);
							}
							else
							{
								drawColor.r = Math::Max(0.0f, drawColor.r * 0.88f);
								drawColor.g = Math::Max(0.0f, drawColor.g * 0.88f);
								drawColor.b = Math::Max(0.0f, drawColor.b * 0.88f);
							}
							if (bThick < 1.0f)
							{
								bThick = 1.0f;
								bColor = { 1.0f, 1.0f, 1.0f, 0.24f };
							}
						}
					}
				}
				if (navigationActive && id == focusedEntity)
				{
					bThick = Math::Max(bThick, 2.0f);
					bColor = { 0.35f, 0.75f, 1.0f, 1.0f };
				}

				Vector2 p0{ bl.x, bl.y };
				Vector2 p1{ tr.x, bl.y };
				Vector2 p2{ tr.x, tr.y };
				Vector2 p3{ bl.x, tr.y };
				if (isRotated)
				{
					const F32 c = Math::Cos(rect.cascadedRotation);
					const F32 s = Math::Sin(rect.cascadedRotation);
					const Vector2 piv = rect.cascadedPivot;
					auto RotProj = [&](F32 x, F32 y) -> Vector2 {
						const F32 dx = x - piv.x;
						const F32 dy = y - piv.y;
						const F32 rx = piv.x + dx * c - dy * s;
						const F32 ry = piv.y + dx * s + dy * c;
						return { rx * projScale.x + projOffset.x, ry * projScale.y + projOffset.y };
					};
					p0 = RotProj(absPos.x, absPos.y);
					p1 = RotProj(absPos.x + rect.resolvedSize.x, absPos.y);
					p2 = RotProj(absPos.x + rect.resolvedSize.x, absPos.y + rect.resolvedSize.y);
					p3 = RotProj(absPos.x, absPos.y + rect.resolvedSize.y);
				}

				panelVertices.Push({ p0, { 0.0f, 0.0f }, { panel.uvMin.x, panel.uvMin.y }, drawColor, bindlessIndex, rect.resolvedSize, panel.cornerRadius, bThick, bColor });
				panelVertices.Push({ p1, { 1.0f, 0.0f }, { panel.uvMax.x, panel.uvMin.y }, drawColor, bindlessIndex, rect.resolvedSize, panel.cornerRadius, bThick, bColor });
				panelVertices.Push({ p2, { 1.0f, 1.0f }, { panel.uvMax.x, panel.uvMax.y }, drawColor, bindlessIndex, rect.resolvedSize, panel.cornerRadius, bThick, bColor });
				panelVertices.Push({ p3, { 0.0f, 1.0f }, { panel.uvMin.x, panel.uvMax.y }, drawColor, bindlessIndex, rect.resolvedSize, panel.cornerRadius, bThick, bColor });

				panelIndices.Push(vertexOffset + 0);
				panelIndices.Push(vertexOffset + 1);
				panelIndices.Push(vertexOffset + 2);
				panelIndices.Push(vertexOffset + 2);
				panelIndices.Push(vertexOffset + 3);
				panelIndices.Push(vertexOffset + 0);

				currentCmd.indexCount += 6;
			}
		}

		else if (item.pass == 1)
		{
			const UIText& text = textSet.Get(id);
			const String& displayText = text.WrappedOrRawText();
			if (!displayText.Empty() && text.font)
			{
				ProcessBatch(UIDrawType::Text, clipRect, (U32)textIndices.Size());
				const U64 vertStart = textVertices.Size();
				GenerateTextDataView(
					absPos,
					rect.resolvedSize,
					projScale,
					projOffset,
					displayText.View(),
					*text.font,
					text.resolvedFontSize,
					text.color,
					text.boldness,
					text.alignment,
					text.verticalCenter,
					textVertices,
					textIndices,
					currentCmd
				);
				if (Math::Abs(rect.cascadedRotation) > 1e-4f && projScale.x != 0.0f && projScale.y != 0.0f)
				{
					const F32 c = Math::Cos(rect.cascadedRotation);
					const F32 s = Math::Sin(rect.cascadedRotation);
					const Vector2 piv = rect.cascadedPivot;
					for (U64 vi = vertStart; vi < textVertices.Size(); ++vi)
					{
						const F32 px = (textVertices[vi].position.x - projOffset.x) / projScale.x;
						const F32 py = (textVertices[vi].position.y - projOffset.y) / projScale.y;
						const F32 dx = px - piv.x;
						const F32 dy = py - piv.y;
						textVertices[vi].position.x = (piv.x + dx * c - dy * s) * projScale.x + projOffset.x;
						textVertices[vi].position.y = (piv.y + dx * s + dy * c) * projScale.y + projOffset.y;
					}
				}
			}
		}
	}

	{
		struct OverlayCtx
		{
			Vector<UIDrawCmd>& commands;
			UIDrawCmd& currentCmd;
			Vector<UIVertex>& panelVertices;
			Vector<U32>& panelIndices;
			Vector<TextVertex>& textVertices;
			Vector<U32>& textIndices;
			Vector2 projScale;
			Vector2 projOffset;
			Scissor activeClip;
			Scissor fullClip;

			void SwitchBatch(UIDrawType type, U32 indexOffset)
			{
				const bool scissorChanged =
					activeClip.offset.x != currentCmd.scissor.offset.x || activeClip.extent.x != currentCmd.scissor.extent.x ||
					activeClip.offset.y != currentCmd.scissor.offset.y || activeClip.extent.y != currentCmd.scissor.extent.y;
				const bool typeChanged = (type != currentCmd.type);
				if (scissorChanged || typeChanged)
				{
					if (currentCmd.indexCount > 0) { commands.Push(currentCmd); }
					currentCmd = {};
					currentCmd.type = type;
					currentCmd.scissor = activeClip;
					currentCmd.indexOffset = indexOffset;
				}
			}
		};

		const Scissor fullScissor{ { (U32)vp.x, (U32)vp.y }, { 0, 0 } };
		OverlayCtx octx{
			commands, currentCmd, panelVertices, panelIndices, textVertices, textIndices,
			projScale, projOffset, fullScissor, fullScissor
		};

		auto DrawRectOverlay = [](void* raw, Vector2 pos, Vector2 size, const Color& color, F32 cornerRadius, F32 borderThickness, const Color& borderColor)
		{
			if (size.x <= 0.0f || size.y <= 0.0f) { return; }
			OverlayCtx& c = *static_cast<OverlayCtx*>(raw);
			c.SwitchBatch(UIDrawType::Panel, (U32)c.panelIndices.Size());

			const U32 vOff = (U32)c.panelVertices.Size();
			const Vector2 bl{ pos.x * c.projScale.x + c.projOffset.x, pos.y * c.projScale.y + c.projOffset.y };
			const Vector2 tr{ (pos.x + size.x) * c.projScale.x + c.projOffset.x, (pos.y + size.y) * c.projScale.y + c.projOffset.y };

			c.panelVertices.Push({ { bl.x, bl.y }, { 0.0f, 0.0f }, { 0.0f, 0.0f }, color, U32_MAX, size, cornerRadius, borderThickness, borderColor });
			c.panelVertices.Push({ { tr.x, bl.y }, { 1.0f, 0.0f }, { 0.0f, 0.0f }, color, U32_MAX, size, cornerRadius, borderThickness, borderColor });
			c.panelVertices.Push({ { tr.x, tr.y }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, color, U32_MAX, size, cornerRadius, borderThickness, borderColor });
			c.panelVertices.Push({ { bl.x, tr.y }, { 0.0f, 1.0f }, { 0.0f, 0.0f }, color, U32_MAX, size, cornerRadius, borderThickness, borderColor });

			c.panelIndices.Push(vOff + 0);
			c.panelIndices.Push(vOff + 1);
			c.panelIndices.Push(vOff + 2);
			c.panelIndices.Push(vOff + 2);
			c.panelIndices.Push(vOff + 3);
			c.panelIndices.Push(vOff + 0);
			c.currentCmd.indexCount += 6;
		};

		auto DrawTextOverlay = [](void* raw, Vector2 pos, Vector2 size, StringView text, F32 fontSize, const Color& color, U8 alignment, bool vCenter)
		{
			if (text.Empty() || !UI::font) { return; }
			OverlayCtx& c = *static_cast<OverlayCtx*>(raw);
			c.SwitchBatch(UIDrawType::Text, (U32)c.textIndices.Size());

			UI::GenerateTextDataView(
				pos,
				size,
				c.projScale,
				c.projOffset,
				text,
				*UI::font,
				fontSize,
				color,
				0.50f,
				static_cast<TextAlignment>(alignment),
				vCenter,
				c.textVertices,
				c.textIndices,
				c.currentCmd
			);
		};

		auto MeasureTextOverlay = [](void*, StringView text, F32 fontSize) -> F32
		{
			if (text.Empty() || !UI::font) { return 0.0f; }
			Font& f = *UI::font;
			const F32 glyphSizeF = static_cast<F32>(f.GlyphSize());
			if (glyphSizeF <= 0.0f) { return 0.0f; }
			const F32 scale = fontSize / glyphSizeF;
			F32 w = 0.0f;
			U8 prev = 255;
			for (U64 i = 0; i < text.Size(); ++i)
			{
				const C c = text[i];
				if (!UI::IsPrintableAscii(c)) { continue; }
				const U8 idx = static_cast<U8>(c - 32);
				if (prev != 255) { w += f.glyphs[prev - 32].kerning[idx] * scale; }
				w += f.glyphs[idx].advance * scale;
				prev = static_cast<U8>(c);
			}
			return w;
		};

		auto SetClipOverlay = [](void* raw, Vector2 pos, Vector2 size)
		{
			OverlayCtx& c = *static_cast<OverlayCtx*>(raw);
			const I32 x0 = Math::Max(0, (I32)Math::Floor(pos.x));
			const I32 y0 = Math::Max(0, (I32)Math::Floor(pos.y));
			const I32 x1 = Math::Min((I32)c.fullClip.extent.x, (I32)Math::Ceiling(pos.x + size.x));
			const I32 y1 = Math::Min((I32)c.fullClip.extent.y, (I32)Math::Ceiling(pos.y + size.y));
			c.activeClip = { { (U32)Math::Max(0, x1 - x0), (U32)Math::Max(0, y1 - y0) }, { x0, y0 } };
		};

		auto ResetClipOverlay = [](void* raw)
		{
			OverlayCtx& c = *static_cast<OverlayCtx*>(raw);
			c.activeClip = c.fullClip;
		};

#if NH_PROFILER_ENABLED
		{
			NH_PROFILE_CPU_SCOPE("UI::ProfilerOverlay", ProfilerColors::Amethyst);
			ProfilerOverlayDrawer profDrawer{};
			profDrawer.ctx = &octx;
			profDrawer.windowSize = vp;
			profDrawer.drawRect = DrawRectOverlay;
			profDrawer.drawText = DrawTextOverlay;
			profDrawer.setClip = SetClipOverlay;
			profDrawer.resetClip = ResetClipOverlay;
			Profiler::RenderOverlay(profDrawer);
		}
#endif

		{
			octx.activeClip = octx.fullClip;
			DevConsoleOverlayDrawer consoleDrawer{};
			consoleDrawer.ctx = &octx;
			consoleDrawer.windowSize = vp;
			consoleDrawer.drawRect = DrawRectOverlay;
			consoleDrawer.drawText = DrawTextOverlay;
			consoleDrawer.measureText = MeasureTextOverlay;
			consoleDrawer.setClip = SetClipOverlay;
			consoleDrawer.resetClip = ResetClipOverlay;
			DevConsole::RenderOverlay(consoleDrawer);
		}
	}

	if (currentCmd.indexCount > 0) { commands.Push(currentCmd); }

	if (!panelVertices.Empty())
	{
		EnsurePanelBufferCapacity(frame, (U32)(panelVertices.Size() / 4));
		uiVertexBuffers[frame].Write(panelVertices.Data(), panelVertices.Size() * sizeof(UIVertex));
		uiIndexBuffers[frame].Write(panelIndices.Data(), panelIndices.Size() * sizeof(U32));
	}

	if (!textVertices.Empty())
	{
		EnsureTextBufferCapacity(frame, (U32)(textVertices.Size() / 4));
		textVertexBuffers[frame].Write(textVertices.Data(), textVertices.Size() * sizeof(TextVertex));
		textIndexBuffers[frame].Write(textIndices.Data(), textIndices.Size() * sizeof(U32));
	}
}

void UI::GenerateTextData(const Vector2& absPos, const Vector2& containerSize, const Matrix4& uiProjection, const UIText& textComp, Vector<TextVertex>& outVertices, Vector<U32>& outIndices, UIDrawCmd& command)
{
	const String& displayText = textComp.WrappedOrRawText();
	if (displayText.Empty() || !textComp.font) { return; }

	const Vector2 projOffset = (uiProjection * Vector4(0.0f, 0.0f, 0.0f, 1.0f)).xy();
	const Vector2 projScale = (uiProjection * Vector4(1.0f, 1.0f, 0.0f, 1.0f)).xy() - projOffset;

	GenerateTextDataView(
		absPos,
		containerSize,
		projScale,
		projOffset,
		displayText.View(),
		*textComp.font,
		textComp.resolvedFontSize,
		textComp.color,
		textComp.boldness,
		textComp.alignment,
		textComp.verticalCenter,
		outVertices,
		outIndices,
		command
	);
}

void UI::GenerateTextDataView(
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
)
{
	if (displayText.Empty()) { return; }

	U32 vertexOffset = (U32)outVertices.Size();

	const F32 glyphSizeF = (F32)fontRef.GlyphSize();
	const F32 scale = fontSize / glyphSizeF;
	const std::shared_ptr<Texture> tex = fontRef.GetTexture();
	const F32 invAtlasW = 1.0f / (F32)tex->Width();
	const F32 invAtlasH = 1.0f / (F32)tex->Height();
	const Vector2 textPosition{ glyphSizeF * invAtlasW, glyphSizeF * invAtlasH };
	const Vector2 textPadding{ invAtlasW, invAtlasH };
	const U32 texIndex = fontRef.TextureIndex();
	const C* chars = displayText.Data();
	const U64 len = displayText.Size();

	auto MeasureLineWidth = [&](U64 startIdx) -> F32
	{
		F32 w = 0.0f;
		U8 prevChar = 255;
		for (U64 i = startIdx; i < len; ++i)
		{
			C ch = chars[i];
			if (ch == '\n') { break; }
			if (!UI::IsPrintableAscii(ch)) { continue; }
			U8 idx = static_cast<U8>(ch - 32);
			F32 kern = (prevChar != 255) ? fontRef.glyphs[prevChar - 32].kerning[idx] : 0.0f;
			w += (fontRef.glyphs[idx].advance + kern) * scale;
			prevChar = static_cast<U8>(ch);
		}
		return w;
	};

	auto LineStartX = [&](U64 startIdx) -> F32
	{
		if (alignment == TextAlignment::Left) { return absPos.x; }
		F32 lineWidth = MeasureLineWidth(startIdx);
		if (alignment == TextAlignment::Center) { return absPos.x + (containerSize.x - lineWidth) * 0.5f; }
		return absPos.x + containerSize.x - lineWidth;
	};

	F32 cursorX = LineStartX(0);
	F32 cursorY = absPos.y;
	if (verticalCenter && containerSize.y > fontSize)
	{
		U32 lineCount = 1;
		for (U64 i = 0; i < len; ++i) { if (chars[i] == '\n') { ++lineCount; } }
		F32 totalHeight = fontSize * (F32)lineCount;
		cursorY += Math::Max(0.0f, (containerSize.y - totalHeight) * 0.5f);
	}

	U8 prev = 255;

	for (U64 i = 0; i < len; ++i)
	{
		C c = chars[i];
		if (c == '\n')
		{
			cursorX = LineStartX(i + 1);
			cursorY += fontSize;
			prev = 255;
			continue;
		}

		if (!UI::IsPrintableAscii(c)) { continue; }

		U8 index = static_cast<U8>(c - 32);
		const Glyph& glyph = fontRef.glyphs[index];
		F32 kern = (prev != 255) ? fontRef.glyphs[prev - 32].kerning[index] : 0.0f;

		cursorX += kern * scale;

		if (c != ' ')
		{
			const F32 left = cursorX - (glyph.x * scale);
			const F32 right = left + fontSize;
			const F32 top = cursorY + glyph.y * scale;
			const F32 bottom = top + fontSize;

			const F32 ndcL = left * projScale.x + projOffset.x;
			const F32 ndcR = right * projScale.x + projOffset.x;
			const F32 ndcT = top * projScale.y + projOffset.y;
			const F32 ndcB = bottom * projScale.y + projOffset.y;

			const F32 tx = (F32)(index & 7u);
			const F32 ty = (F32)(index >> 3u);
			const F32 u0 = tx * textPosition.x + (tx + 1.0f) * textPadding.x;
			const F32 v0 = ty * textPosition.y + (ty + 1.0f) * textPadding.y;
			const F32 u1 = u0 + textPosition.x;
			const F32 v1 = v0 + textPosition.y;

			outVertices.Push({ { ndcL, ndcT }, { u0, v0 }, color, boldness, texIndex });
			outVertices.Push({ { ndcR, ndcT }, { u1, v0 }, color, boldness, texIndex });
			outVertices.Push({ { ndcR, ndcB }, { u1, v1 }, color, boldness, texIndex });
			outVertices.Push({ { ndcL, ndcB }, { u0, v1 }, color, boldness, texIndex });

			outIndices.Push(vertexOffset + 0);
			outIndices.Push(vertexOffset + 1);
			outIndices.Push(vertexOffset + 2);
			outIndices.Push(vertexOffset + 2);
			outIndices.Push(vertexOffset + 3);
			outIndices.Push(vertexOffset + 0);

			vertexOffset += 4;
			command.indexCount += 6;
		}

		cursorX += glyph.advance * scale;
		prev = static_cast<U8>(c);
	}
}


void UI::Render(VkCommandBuffer cmd)
{
	U32 frame = Renderer::FrameIndex();
	const Vector<UIDrawCmd>& commands = drawCommands[frame];
	if (commands.Empty()) { return; }

	const Vector2 vp = WindowSize();
	I32 vpOffX = 0;
	I32 vpOffY = 0;
	if (!Nihility::IsEditorMode())
	{
		const Vector4 area = Renderer::RenderArea();
		vpOffX = (I32)area.x;
		vpOffY = (I32)area.y;
	}

	bool hasAppliedScissor = false;
	VkRect2D lastPhysicalScissor{};

	auto ApplyScissor = [&](const Scissor& virtualScissor) {
		VkRect2D physicalScissor{};

		physicalScissor.offset.x = Math::Max(0, vpOffX + (I32)virtualScissor.offset.x);
		physicalScissor.offset.y = Math::Max(0, vpOffY + (I32)virtualScissor.offset.y);

		I32 right = Math::Min(vpOffX + (I32)vp.x, vpOffX + (I32)(virtualScissor.offset.x + virtualScissor.extent.x));
		I32 bottom = Math::Min(vpOffY + (I32)vp.y, vpOffY + (I32)(virtualScissor.offset.y + virtualScissor.extent.y));

		physicalScissor.extent.width = Math::Max(0, right - physicalScissor.offset.x);
		physicalScissor.extent.height = Math::Max(0, bottom - physicalScissor.offset.y);

		if (hasAppliedScissor &&
			physicalScissor.offset.x == lastPhysicalScissor.offset.x &&
			physicalScissor.offset.y == lastPhysicalScissor.offset.y &&
			physicalScissor.extent.width == lastPhysicalScissor.extent.width &&
			physicalScissor.extent.height == lastPhysicalScissor.extent.height)
		{
			return;
		}
		lastPhysicalScissor = physicalScissor;
		hasAppliedScissor = true;
		vkCmdSetScissor(cmd, 0, 1, &physicalScissor);
	};

	UIDrawType currentPipeline = UIDrawType::None;

	for (const UIDrawCmd& drawCmd : commands)
	{
		if (drawCmd.type != currentPipeline)
		{
			if (drawCmd.type == UIDrawType::Panel)
			{
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiShader.Pipeline());
				VkDescriptorSet sets[] = { Renderer::GlobalBindlessSet() };
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiShader.PipelineLayout(), 0, 1, sets, 0, nullptr);

				VkDeviceSize offsets[] = { 0 };
				vkCmdBindVertexBuffers(cmd, 0, 1, &uiVertexBuffers[frame].vkBuffer, offsets);
				vkCmdBindIndexBuffer(cmd, uiIndexBuffers[frame].vkBuffer, 0, VK_INDEX_TYPE_UINT32);
			}
			else if (drawCmd.type == UIDrawType::Text)
			{
				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, textShader.Pipeline());
				VkDescriptorSet sets[] = { Renderer::GlobalBindlessSet() };
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, textShader.PipelineLayout(), 0, 1, sets, 0, nullptr);

				VkDeviceSize offsets[] = { 0 };
				vkCmdBindVertexBuffers(cmd, 0, 1, &textVertexBuffers[frame].vkBuffer, offsets);
				vkCmdBindIndexBuffer(cmd, textIndexBuffers[frame].vkBuffer, 0, VK_INDEX_TYPE_UINT32);
			}
			currentPipeline = drawCmd.type;
		}

		ApplyScissor(drawCmd.scissor);
		vkCmdDrawIndexed(cmd, drawCmd.indexCount, 1, drawCmd.indexOffset, 0, 0);
	}
}

