#include "Profiler.hpp"

#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Platform/Input.hpp"
#include "Rendering/VulkanInclude.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#if NH_PROFILER_ENABLED

namespace
{
	using Clock = std::chrono::steady_clock;

	constexpr U32 kHistoryFrames   = 200;
	constexpr U32 kMaxFrameSlots   = 4;
	constexpr U32 kMaxGpuQueries   = 256; // 128 GPU scopes per frame
	constexpr U32 kMaxDepthLevels  = 4;

	struct ProfilerFrame
	{
		Vector<ProfilerTask> tasks;
		F64 totalTimeSec = 0.0;
	};

	struct TaskSummary
	{
		const C* name = nullptr;
		Color color = ProfilerColors::PeterRiver;
		F64 avgMs = 0.0;
		F64 curMs = 0.0;
		F64 maxMs = 0.0;
		U32 depth = 0;
		U32 lastSeenFrame = 0;
	};

	struct ProfilerGraph
	{
		ProfilerFrame frames[kHistoryFrames]{};
		U32 writeCursor = 0;
		U32 frameCount = 0;
		U32 totalFramesLoaded = 0;
		F64 smoothedTotalMs = 0.0;
		F64 lastTotalMs = 0.0;

		Vector<TaskSummary> summaries;
		Hashmap<U64, U32> nameToSummary;

		I32 hoveredFrameOffset = -1; // 0 = newest, 1 = previous, ...
		I32 pinnedFrameOffset = -1;

		void Clear()
		{
			for (U32 i = 0; i < kHistoryFrames; ++i)
			{
				frames[i].tasks.Clear();
				frames[i].totalTimeSec = 0.0;
			}
			writeCursor = 0;
			frameCount = 0;
			totalFramesLoaded = 0;
			smoothedTotalMs = 0.0;
			lastTotalMs = 0.0;
			summaries.Clear();
			nameToSummary.Clear();
			hoveredFrameOffset = -1;
			pinnedFrameOffset = -1;
		}

		void PushFrame(Vector<ProfilerTask>& tasks, F64 totalSec)
		{
			ProfilerFrame& dst = frames[writeCursor];
			std::swap(dst.tasks, tasks);
			tasks.Clear();
			dst.totalTimeSec = totalSec;

			writeCursor = (writeCursor + 1u) % kHistoryFrames;
			if (frameCount < kHistoryFrames) { ++frameCount; }
			++totalFramesLoaded;

			const F64 totalMs = totalSec * 1000.0;
			lastTotalMs = totalMs;
			smoothedTotalMs = (totalFramesLoaded <= 1u) ? totalMs : (smoothedTotalMs * 0.92 + totalMs * 0.08);

			// Reset curMs for this tick, then accumulate durations per task name
			for (TaskSummary& s : summaries) { s.curMs = 0.0; }

			for (const ProfilerTask& t : dst.tasks)
			{
				if (!t.name) { continue; }
				const U64 key = Hash(t.name);
				U32* idxPtr = nameToSummary.Get(key);
				if (!idxPtr)
				{
					const U32 newIdx = static_cast<U32>(summaries.Size());
					TaskSummary sum{};
					sum.name = t.name;
					sum.color = t.color;
					sum.depth = t.depth;
					summaries.Push(sum);
					nameToSummary[key] = newIdx;
					idxPtr = &nameToSummary[key];
				}
				TaskSummary& s = summaries[*idxPtr];
				s.color = t.color;
				s.depth = Math::Min(s.depth, t.depth);
				s.curMs += t.DurationMs();
				s.lastSeenFrame = totalFramesLoaded;
			}

			for (TaskSummary& s : summaries)
			{
				if (s.lastSeenFrame == totalFramesLoaded)
				{
					s.avgMs = (s.avgMs <= 1e-6) ? s.curMs : (s.avgMs * 0.92 + s.curMs * 0.08);
					if (s.curMs > s.maxMs) { s.maxMs = s.curMs; }
				}
				else
				{
					s.avgMs *= 0.95;
				}
			}
		}

		// offset 0 = most recent frame, offset 1 = previous frame, etc.
		const ProfilerFrame* GetFrameByOffset(U32 offset) const noexcept
		{
			if (frameCount == 0 || offset >= frameCount) { return nullptr; }
			const U32 idx = (writeCursor + kHistoryFrames - 1u - offset) % kHistoryFrames;
			return &frames[idx];
		}
	};

	struct PendingGpuScope
	{
		const C* name = nullptr;
		Color color = ProfilerColors::PeterRiver;
		U32 startQuery = 0;
		U32 endQuery = 0;
		U32 depth = 0;
		bool closed = false;
	};

	struct GpuFrameSlot
	{
		VkQueryPool queryPool = VK_NULL_HANDLE;
		Vector<PendingGpuScope> scopes;
		U32 nextQuery = 0;
		U32 activeDepth = 0;
		bool hasSubmittedData = false;
	};

	struct ProfilerState
	{
		bool initialized = false;
		bool visible = true;
		bool paused = false;

		// CPU state
		std::thread::id mainThreadId{};
		Clock::time_point cpuFrameStart{};
		bool cpuFrameActive = false;
		U32 cpuActiveDepth = 0;
		Vector<ProfilerTask> activeCpuTasks;

		// GPU state
		VkDevice gpuDevice = VK_NULL_HANDLE;
		F64 gpuTimestampPeriodSec = 0.0;
		U64 gpuTimestampMask = ~0ULL;
		U32 gpuSlotCount = 0;
		U32 currentGpuSlot = 0;
		bool gpuSupported = false;
		bool gpuFrameActive = false;
		GpuFrameSlot gpuSlots[kMaxFrameSlots]{};

		// Graphs
		ProfilerGraph cpuGraph;
		ProfilerGraph gpuGraph;

		// Interned string storage for dynamic scope names
		std::mutex internMutex;
		Hashmap<U64, String> internedStrings;

		// Interactive UI state
		bool posInitialized = false;
		Vector2 winPos{ 20.0f, 36.0f };
		Vector2 winSize{ 800.0f, 500.0f };
		bool draggingWindow = false;
		Vector2 dragOffset{ 0.0f, 0.0f };
		bool mouseOverProfiler = false;

		// Y-axis scale modes: 0=Auto, 1=4ms, 2=8.33ms, 3=16.67ms, 4=33.33ms
		U32 scaleMode = 3;
	};

	ProfilerState gState{};

	// Clean UI palette
	constexpr Color ColWinBg        = { 0.067f, 0.078f, 0.102f, 0.94f };
	constexpr Color ColHeaderBg     = { 0.102f, 0.122f, 0.165f, 0.98f };
	constexpr Color ColPaneBg       = { 0.048f, 0.056f, 0.075f, 0.96f };
	constexpr Color ColFlameBg      = { 0.038f, 0.045f, 0.062f, 0.98f };
	constexpr Color ColBorder       = { 0.190f, 0.225f, 0.295f, 0.90f };
	constexpr Color ColGridLine     = { 0.220f, 0.255f, 0.330f, 0.42f };
	constexpr Color ColTextPrimary  = { 0.920f, 0.940f, 0.970f, 1.00f };
	constexpr Color ColTextMuted    = { 0.600f, 0.655f, 0.740f, 1.00f };
	constexpr Color ColBtnIdle      = { 0.155f, 0.185f, 0.245f, 1.00f };
	constexpr Color ColBtnHover     = { 0.225f, 0.268f, 0.350f, 1.00f };
	constexpr Color ColBtnPaused    = { 0.780f, 0.440f, 0.110f, 1.00f };
	constexpr Color ColTooltipBg    = { 0.040f, 0.048f, 0.068f, 0.96f };

	bool PointInRect(Vector2 pt, Vector2 pos, Vector2 size) noexcept
	{
		return pt.x >= pos.x && pt.x <= (pos.x + size.x) && pt.y >= pos.y && pt.y <= (pos.y + size.y);
	}

	String FormatFixed(F64 val, I32 decimals)
	{
		C buf[64]{};
		if (decimals == 0)      { std::snprintf(buf, sizeof(buf), "%.0f", val); }
		else if (decimals == 1) { std::snprintf(buf, sizeof(buf), "%.1f", val); }
		else if (decimals == 2) { std::snprintf(buf, sizeof(buf), "%.2f", val); }
		else                    { std::snprintf(buf, sizeof(buf), "%.3f", val); }
		return String(buf);
	}

	F64 GetGraphMaxMs(const ProfilerGraph& graph)
	{
		switch (gState.scaleMode)
		{
		case 1:  return 4.0;
		case 2:  return 8.333;
		case 3:  return 16.667;
		case 4:  return 33.333;
		case 0:
		default:
		{
			F64 peak = 2.0;
			const U32 n = graph.frameCount;
			for (U32 i = 0; i < n; ++i)
			{
				if (const ProfilerFrame* f = graph.GetFrameByOffset(i))
				{
					const F64 ms = f->totalTimeSec * 1000.0;
					if (ms > peak) { peak = ms; }
				}
			}
			// Round up cleanly
			return Math::Max(2.0, peak * 1.15);
		}
		}
	}

	const C* ScaleModeLabel()
	{
		switch (gState.scaleMode)
		{
		case 1:  return "4ms";
		case 2:  return "8.3ms";
		case 3:  return "16.6ms";
		case 4:  return "33.3ms";
		default: return "Auto";
		}
	}

	struct TooltipInfo
	{
		bool active = false;
		String line1;
		String line2;
		Color accent = ProfilerColors::PeterRiver;
	};

	void DrawGraphSection(
		const ProfilerOverlayDrawer& d,
		const C* title,
		ProfilerGraph& graph,
		Vector2 origin,
		Vector2 size,
		Vector2 mousePos,
		bool clicked,
		bool hasData,
		const C* emptyMsg,
		TooltipInfo& outTooltip)
	{
		const F32 pad = 6.0f;
		const F32 subHdrH = 18.0f;
		const F32 flameH = 54.0f;
		const F32 plotGap = 5.0f;
		const F32 plotH = Math::Max(44.0f, size.y - subHdrH - flameH - plotGap * 2.0f);

		// Sub-header row
		const I32 inspectOffset = (graph.hoveredFrameOffset >= 0)
			? graph.hoveredFrameOffset
			: (graph.pinnedFrameOffset >= 0 ? graph.pinnedFrameOffset : 0);
		const ProfilerFrame* inspectedFrame = graph.GetFrameByOffset(static_cast<U32>(Math::Max(0, inspectOffset)));

		const F64 displayMs = inspectedFrame ? (inspectedFrame->totalTimeSec * 1000.0) : graph.smoothedTotalMs;
		const F64 maxMs = GetGraphMaxMs(graph);

		// Main Plot + Legend Row
		const F32 rowY = origin.y + subHdrH + 2.0f;
		const F32 legendW = Math::Clamp(size.x * 0.31f, 175.0f, 250.0f);
		const F32 plotW = Math::Max(120.0f, size.x - legendW - pad);
		const Vector2 plotPos{ origin.x, rowY };
		const Vector2 plotSize{ plotW, plotH };
		const Vector2 legPos{ origin.x + plotW + pad, rowY };
		const Vector2 legSize{ legendW, plotH };
		const Vector2 flamePos{ origin.x, rowY + plotH + plotGap };
		const Vector2 flameSize{ size.x, flameH };

		// ---- Build Legend Rows (reused scratch buffers, zero per-frame heap alloc) ----
		struct LegendRow
		{
			const C* name;
			Color color;
			F64 ms;
			U32 depth;
		};
		static Vector<LegendRow> rows;
		static Hashmap<U64, U32> rowMap;
		rows.Clear();
		rowMap.Clear();

		if (inspectedFrame && !inspectedFrame->tasks.Empty())
		{
			for (const ProfilerTask& t : inspectedFrame->tasks)
			{
				if (!t.name) { continue; }
				const U64 key = Hash(t.name);
				if (U32* idx = rowMap.Get(key))
				{
					rows[*idx].ms += t.DurationMs();
				}
				else
				{
					rowMap[key] = static_cast<U32>(rows.Size());
					rows.Push({ t.name, t.color, t.DurationMs(), t.depth });
				}
			}
		}
		else
		{
			for (const TaskSummary& s : graph.summaries)
			{
				if (s.avgMs > 0.0005)
				{
					rows.Push({ s.name, s.color, s.avgMs, s.depth });
				}
			}
		}

		std::sort(rows.begin(), rows.end(), [](const LegendRow& a, const LegendRow& b) {
			if (a.depth != b.depth) { return a.depth < b.depth; }
			return a.ms > b.ms;
		});

		const F32 rowH = 15.0f;
		const U32 maxRows = static_cast<U32>(Math::Max(1.0f, (legSize.y - 6.0f) / rowH));
		const U32 visibleRows = Math::Min(static_cast<U32>(rows.Size()), maxRows);
		const F64 denomMs = Math::Max(0.001, displayMs);

		// ====================================================================
		// PASS 1: ALL RECTS (batches into minimal Panel draw calls!)
		// ====================================================================
		d.drawRect(d.ctx, plotPos, plotSize, ColPaneBg, 3.0f, 1.0f, ColBorder);
		for (U32 g = 1; g <= 3; ++g)
		{
			const F32 frac = static_cast<F32>(g) * 0.25f;
			const F32 gy = plotPos.y + plotSize.y * (1.0f - frac);
			d.drawRect(d.ctx, { plotPos.x + 1.0f, gy }, { plotSize.x - 2.0f, 1.0f }, ColGridLine, 0.0f, 0.0f, {});
		}
		d.drawRect(d.ctx, legPos, legSize, ColPaneBg, 3.0f, 1.0f, ColBorder);
		d.drawRect(d.ctx, flamePos, flameSize, ColFlameBg, 3.0f, 1.0f, ColBorder);

		// Plot stacked history bars (single clipped Panel batch)
		graph.hoveredFrameOffset = -1;
		if (hasData && graph.frameCount > 0)
		{
			const F32 innerX = plotPos.x + 2.0f;
			const F32 innerY = plotPos.y + 2.0f;
			const F32 innerW = plotSize.x - 4.0f;
			const F32 innerH = plotSize.y - 4.0f;
			const F32 colW = innerW / static_cast<F32>(kHistoryFrames);
			const F32 drawW = Math::Max(1.0f, colW - (colW >= 3.0f ? 0.5f : 0.0f));

			const bool mouseInPlot = PointInRect(mousePos, { innerX, innerY }, { innerW, innerH });
			if (mouseInPlot)
			{
				const F32 relRight = (innerX + innerW) - mousePos.x;
				const I32 off = static_cast<I32>(relRight / colW);
				if (off >= 0 && off < static_cast<I32>(graph.frameCount))
				{
					graph.hoveredFrameOffset = off;
					if (clicked)
					{
						graph.pinnedFrameOffset = (graph.pinnedFrameOffset == off) ? -1 : off;
					}
				}
			}

			d.setClip(d.ctx, { innerX, innerY }, { innerW, innerH });

			for (U32 off = 0; off < graph.frameCount; ++off)
			{
				const ProfilerFrame* frame = graph.GetFrameByOffset(off);
				if (!frame || frame->tasks.Empty()) { continue; }

				const F32 colX = (innerX + innerW) - static_cast<F32>(off + 1u) * colW;
				if (colX + colW < innerX) { break; }

				const bool isCursor = (static_cast<I32>(off) == graph.hoveredFrameOffset || static_cast<I32>(off) == graph.pinnedFrameOffset);
				if (isCursor)
				{
					d.drawRect(d.ctx, { colX, innerY }, { colW, innerH }, { 1.0f, 1.0f, 1.0f, 0.14f }, 0.0f, 0.0f, {});
				}

				F32 curBottom = innerY + innerH;
				for (const ProfilerTask& task : frame->tasks)
				{
					if (task.depth != 0) { continue; }
					const F64 taskMs = task.DurationMs();
					if (taskMs <= 0.0) { continue; }

					F32 barH = static_cast<F32>((taskMs / maxMs) * innerH);
					if (barH < 0.75f) { continue; }
					const F32 topY = Math::Max(innerY, curBottom - barH);
					const F32 clampedH = curBottom - topY;
					if (clampedH > 0.25f)
					{
						Color c = task.color;
						if (isCursor)
						{
							c.r = Math::Min(1.0f, c.r * 1.18f + 0.06f);
							c.g = Math::Min(1.0f, c.g * 1.18f + 0.06f);
							c.b = Math::Min(1.0f, c.b * 1.18f + 0.06f);
						}
						d.drawRect(d.ctx, { colX, topY }, { drawW, clampedH }, c, 0.0f, 0.0f, {});
					}
					curBottom = topY;
					if (curBottom <= innerY) { break; }
				}
			}
		}

		// Legend rects (single clipped Panel batch)
		d.setClip(d.ctx, { legPos.x + 2.0f, legPos.y + 2.0f }, { legSize.x - 4.0f, legSize.y - 4.0f });
		for (U32 i = 0; i < visibleRows; ++i)
		{
			const LegendRow& r = rows[i];
			const F32 ry = legPos.y + 3.0f + static_cast<F32>(i) * rowH;
			const F32 fillFrac = Math::Clamp(static_cast<F32>(r.ms / denomMs), 0.0f, 1.0f);
			if (fillFrac > 0.01f)
			{
				Color bgFill = r.color;
				bgFill.a = 0.14f;
				d.drawRect(d.ctx, { legPos.x + 3.0f, ry }, { (legSize.x - 6.0f) * fillFrac, rowH - 1.0f }, bgFill, 2.0f, 0.0f, {});
			}
			const F32 indent = static_cast<F32>(Math::Min(r.depth, 2u)) * 8.0f;
			d.drawRect(d.ctx, { legPos.x + 5.0f + indent, ry + 3.0f }, { 8.0f, 8.0f }, r.color, 2.0f, 0.0f, {});
		}

		// Flame bar rects (single clipped Panel batch)
		const F32 flameInnerX = flamePos.x + 2.0f;
		const F32 flameInnerY = flamePos.y + 2.0f;
		const F32 flameInnerW = flameSize.x - 4.0f;
		const F32 flameInnerH = flameSize.y - 4.0f;
		F32 flameLaneH = 12.0f;
		F64 flameSafeSpan = 1e-6;
		const bool hasFlame = inspectedFrame && !inspectedFrame->tasks.Empty();

		if (hasFlame)
		{
			U32 maxDepth = 0;
			F64 frameSpanSec = inspectedFrame->totalTimeSec;
			for (const ProfilerTask& t : inspectedFrame->tasks)
			{
				if (t.depth > maxDepth) { maxDepth = t.depth; }
				if (t.endTimeSec > frameSpanSec) { frameSpanSec = t.endTimeSec; }
			}
			const U32 lanes = Math::Clamp(maxDepth + 1u, 1u, kMaxDepthLevels);
			flameLaneH = Math::Max(12.0f, (flameInnerH - static_cast<F32>(lanes - 1u) * 2.0f) / static_cast<F32>(lanes));
			flameSafeSpan = Math::Max(1e-6, frameSpanSec);

			d.setClip(d.ctx, { flameInnerX, flameInnerY }, { flameInnerW, flameInnerH });
			for (const ProfilerTask& t : inspectedFrame->tasks)
			{
				if (t.depth >= kMaxDepthLevels || !t.name) { continue; }
				const F32 x0 = flameInnerX + static_cast<F32>((t.startTimeSec / flameSafeSpan) * flameInnerW);
				const F32 x1 = flameInnerX + static_cast<F32>((t.endTimeSec / flameSafeSpan) * flameInnerW);
				const F32 bw = Math::Max(1.5f, x1 - x0);
				const F32 by = flameInnerY + static_cast<F32>(t.depth) * (flameLaneH + 2.0f);
				const F32 bh = Math::Min(flameLaneH, (flameInnerY + flameInnerH) - by);
				if (bh <= 1.0f) { continue; }

				const bool hovered = PointInRect(mousePos, { x0, by }, { bw, bh }) && PointInRect(mousePos, { flameInnerX, flameInnerY }, { flameInnerW, flameInnerH });
				d.drawRect(
					d.ctx, { x0, by }, { bw, bh }, t.color, 2.0f,
					hovered ? 1.5f : 0.0f, hovered ? Color{ 1.0f, 1.0f, 1.0f, 0.95f } : Color{}
				);

				if (hovered)
				{
					const F64 pct = (t.DurationSec() / flameSafeSpan) * 100.0;
					outTooltip.active = true;
					outTooltip.accent = t.color;
					C tbuf1[128]{};
					C tbuf2[128]{};
					std::snprintf(tbuf1, sizeof(tbuf1), "%s   %.3f ms  (%.1f%%)", t.name, t.DurationMs(), pct);
					std::snprintf(tbuf2, sizeof(tbuf2), "Span: %.2f -> %.2f ms", t.startTimeSec * 1000.0, t.endTimeSec * 1000.0);
					outTooltip.line1 = String(tbuf1);
					outTooltip.line2 = String(tbuf2);
				}
			}
		}

		// ====================================================================
		// PASS 2: ALL TEXTS (zero heap allocations, batched into Text calls!)
		// ====================================================================
		d.resetClip(d.ctx);
		C txtBuf[128]{};
		I32 len = 0;
		if (graph.pinnedFrameOffset >= 0)
		{
			len = std::snprintf(txtBuf, sizeof(txtBuf), "%s   %.2f ms  (avg %.2f ms)  [PINNED -%d]", title, displayMs, graph.smoothedTotalMs, graph.pinnedFrameOffset);
		}
		else
		{
			len = std::snprintf(txtBuf, sizeof(txtBuf), "%s   %.2f ms  (avg %.2f ms)", title, displayMs, graph.smoothedTotalMs);
		}
		d.drawText(d.ctx, { origin.x, origin.y }, { size.x * 0.72f, subHdrH }, StringView(txtBuf, len > 0 ? (U64)len : 0ull), 11.5f, ColTextPrimary, 0, true);

		len = std::snprintf(txtBuf, sizeof(txtBuf), "Scale: %.1f ms", maxMs);
		d.drawText(d.ctx, { origin.x + size.x * 0.72f, origin.y }, { size.x * 0.28f, subHdrH }, StringView(txtBuf, len > 0 ? (U64)len : 0ull), 10.5f, ColTextMuted, 2, true);

		for (U32 g = 1; g <= 3; ++g)
		{
			const F32 frac = static_cast<F32>(g) * 0.25f;
			const F32 gy = plotPos.y + plotSize.y * (1.0f - frac);
			len = std::snprintf(txtBuf, sizeof(txtBuf), "%.1f", maxMs * frac);
			d.drawText(d.ctx, { plotPos.x + 4.0f, gy - 11.0f }, { 46.0f, 11.0f }, StringView(txtBuf, len > 0 ? (U64)len : 0ull), 9.5f, ColTextMuted, 0, false);
		}

		if (!(hasData && graph.frameCount > 0) && emptyMsg)
		{
			d.drawText(d.ctx, plotPos, plotSize, emptyMsg, 11.0f, ColTextMuted, 1, true);
		}

		// Legend text (single clipped Text batch)
		d.setClip(d.ctx, { legPos.x + 2.0f, legPos.y + 2.0f }, { legSize.x - 4.0f, legSize.y - 4.0f });
		const F32 msColW = 50.0f;
		for (U32 i = 0; i < visibleRows; ++i)
		{
			const LegendRow& r = rows[i];
			const F32 ry = legPos.y + 3.0f + static_cast<F32>(i) * rowH;
			const F32 indent = static_cast<F32>(Math::Min(r.depth, 2u)) * 8.0f;
			const F32 nameX = legPos.x + 17.0f + indent;
			const F32 nameW = Math::Max(24.0f, legSize.x - (17.0f + indent + msColW + 4.0f));
			d.drawText(d.ctx, { nameX, ry }, { nameW, rowH }, StringView(r.name), 10.0f, (r.depth == 0) ? ColTextPrimary : ColTextMuted, 0, true);

			len = std::snprintf(txtBuf, sizeof(txtBuf), "%.2fms", r.ms);
			d.drawText(d.ctx, { legPos.x + legSize.x - msColW - 4.0f, ry }, { msColW, rowH }, StringView(txtBuf, len > 0 ? (U64)len : 0ull), 10.0f, ColTextPrimary, 2, true);
		}

		// Flame bar labels
		if (hasFlame)
		{
			for (const ProfilerTask& t : inspectedFrame->tasks)
			{
				if (t.depth >= kMaxDepthLevels || !t.name) { continue; }
				const F32 x0 = flameInnerX + static_cast<F32>((t.startTimeSec / flameSafeSpan) * flameInnerW);
				const F32 x1 = flameInnerX + static_cast<F32>((t.endTimeSec / flameSafeSpan) * flameInnerW);
				const F32 bw = Math::Max(1.5f, x1 - x0);
				const F32 by = flameInnerY + static_cast<F32>(t.depth) * (flameLaneH + 2.0f);
				const F32 bh = Math::Min(flameLaneH, (flameInnerY + flameInnerH) - by);
				if (bw >= 42.0f && bh >= 11.0f)
				{
					d.setClip(d.ctx, { x0 + 2.0f, by }, { bw - 4.0f, bh });
					d.drawText(d.ctx, { x0 + 3.0f, by }, { bw - 6.0f, bh }, StringView(t.name), 10.0f, { 0.04f, 0.05f, 0.07f, 1.0f }, 0, true);
				}
			}
			d.resetClip(d.ctx);
		}
		else
		{
			d.resetClip(d.ctx);
			d.drawText(d.ctx, flamePos, flameSize, "No frame timeline captured yet", 10.0f, ColTextMuted, 1, true);
		}
	}
} // anonymous namespace

void Profiler::Initialize()
{
	if (gState.initialized) { return; }
	gState.initialized = true;
	gState.mainThreadId = std::this_thread::get_id();
	gState.visible = false;
	gState.paused = false;
	gState.cpuGraph.Clear();
	gState.gpuGraph.Clear();
	gState.activeCpuTasks.Reserve(128);
	Logger::Trace("Profiler initialized (CPU + GPU profiler active in Debug).");
}

void Profiler::Shutdown()
{
	if (!gState.initialized) { return; }
	gState.cpuGraph.Clear();
	gState.gpuGraph.Clear();
	gState.activeCpuTasks.Clear();
	{
		std::lock_guard<std::mutex> lock(gState.internMutex);
		gState.internedStrings.Clear();
	}
	gState.initialized = false;
}

void Profiler::InitializeGPU(VkDevice_T* device, F32 timestampPeriodNs, U32 timestampValidBits, U32 framesInFlight)
{
	gState.gpuDevice = device;
	gState.gpuSupported = false;
	gState.gpuSlotCount = Math::Min(framesInFlight, kMaxFrameSlots);

	if (!device || timestampPeriodNs <= 0.0f || timestampValidBits == 0 || gState.gpuSlotCount == 0)
	{
		Logger::Warn("Profiler: GPU timestamp queries unavailable on this physical device.");
		return;
	}

	gState.gpuTimestampPeriodSec = static_cast<F64>(timestampPeriodNs) * 1e-9;
	gState.gpuTimestampMask = (timestampValidBits >= 64u) ? ~0ULL : ((1ULL << timestampValidBits) - 1ULL);

	VkQueryPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
	poolInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
	poolInfo.queryCount = kMaxGpuQueries;

	for (U32 i = 0; i < gState.gpuSlotCount; ++i)
	{
		gState.gpuSlots[i] = {};
		gState.gpuSlots[i].scopes.Reserve(64);
		if (vkCreateQueryPool(device, &poolInfo, nullptr, &gState.gpuSlots[i].queryPool) != VK_SUCCESS)
		{
			Logger::Error("Profiler: failed to create VkQueryPool for GPU timestamp profiling.");
			ShutdownGPU(device);
			return;
		}
	}

	gState.gpuSupported = true;
	Logger::Trace("Profiler: GPU timestamp queries initialized (", timestampPeriodNs, " ns/tick, ", timestampValidBits, " valid bits).");
}

void Profiler::ShutdownGPU(VkDevice_T* device)
{
	VkDevice dev = device ? device : gState.gpuDevice;
	for (U32 i = 0; i < kMaxFrameSlots; ++i)
	{
		if (dev && gState.gpuSlots[i].queryPool != VK_NULL_HANDLE)
		{
			vkDestroyQueryPool(dev, gState.gpuSlots[i].queryPool, nullptr);
		}
		gState.gpuSlots[i].queryPool = VK_NULL_HANDLE;
		gState.gpuSlots[i].scopes.Clear();
		gState.gpuSlots[i].nextQuery = 0;
		gState.gpuSlots[i].hasSubmittedData = false;
	}
	gState.gpuDevice = nullptr;
	gState.gpuSupported = false;
	gState.gpuFrameActive = false;
}

void Profiler::ResetGPUHistory()
{
	for (U32 i = 0; i < kMaxFrameSlots; ++i)
	{
		gState.gpuSlots[i].scopes.Clear();
		gState.gpuSlots[i].nextQuery = 0;
		gState.gpuSlots[i].activeDepth = 0;
		gState.gpuSlots[i].hasSubmittedData = false;
	}
	gState.gpuFrameActive = false;
}

void Profiler::BeginCPUFrame()
{
	if (!gState.initialized) { return; }
	gState.cpuFrameStart = Clock::now();
	gState.cpuFrameActive = true;
	gState.cpuActiveDepth = 0;
	gState.activeCpuTasks.Clear();
}

void Profiler::EndCPUFrame()
{
	if (!gState.initialized || !gState.cpuFrameActive) { return; }
	const F64 totalSec = std::chrono::duration<F64>(Clock::now() - gState.cpuFrameStart).count();
	gState.cpuFrameActive = false;

	if (!gState.paused)
	{
		gState.cpuGraph.PushFrame(gState.activeCpuTasks, totalSec);
	}
	else
	{
		gState.activeCpuTasks.Clear();
	}
}

void Profiler::CollectGPUFrame(U32 frameSlot)
{
	if (!gState.initialized || !gState.gpuSupported || frameSlot >= gState.gpuSlotCount) { return; }

	GpuFrameSlot& slot = gState.gpuSlots[frameSlot];
	if (!slot.hasSubmittedData || slot.nextQuery == 0 || slot.scopes.Empty() || slot.queryPool == VK_NULL_HANDLE)
	{
		slot.hasSubmittedData = false;
		return;
	}

	const U32 queryCount = Math::Min(slot.nextQuery, kMaxGpuQueries);
	U64 rawTicks[kMaxGpuQueries]{};

	const VkResult res = vkGetQueryPoolResults(
		gState.gpuDevice,
		slot.queryPool,
		0,
		queryCount,
		queryCount * sizeof(U64),
		rawTicks,
		sizeof(U64),
		VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT
	);

	slot.hasSubmittedData = false;

	if (res != VK_SUCCESS) { return; }
	if (gState.paused) { return; }

	bool foundBase = false;
	U64 baseTick = 0;
	for (const PendingGpuScope& sc : slot.scopes)
	{
		if (!sc.closed || sc.startQuery >= queryCount || sc.endQuery >= queryCount) { continue; }
		const U64 st = rawTicks[sc.startQuery] & gState.gpuTimestampMask;
		if (!foundBase || st < baseTick)
		{
			baseTick = st;
			foundBase = true;
		}
	}

	if (!foundBase) { return; }

	static Vector<ProfilerTask> resolved;
	resolved.Clear();
	resolved.Reserve(slot.scopes.Size());
	F64 maxEndSec = 0.0;

	for (const PendingGpuScope& sc : slot.scopes)
	{
		if (!sc.closed || sc.startQuery >= queryCount || sc.endQuery >= queryCount) { continue; }
		const U64 st = rawTicks[sc.startQuery] & gState.gpuTimestampMask;
		const U64 en = rawTicks[sc.endQuery] & gState.gpuTimestampMask;
		const U64 relStart = (st - baseTick) & gState.gpuTimestampMask;
		const U64 relEnd = (en - baseTick) & gState.gpuTimestampMask;

		const F64 startSec = static_cast<F64>(relStart) * gState.gpuTimestampPeriodSec;
		const F64 endSec = static_cast<F64>(relEnd) * gState.gpuTimestampPeriodSec;

		if (endSec < startSec || endSec > 5.0) { continue; } // Guard against wraparound/driver glitches

		ProfilerTask task{};
		task.name = sc.name;
		task.color = sc.color;
		task.startTimeSec = startSec;
		task.endTimeSec = endSec;
		task.depth = sc.depth;
		resolved.Push(task);

		if (endSec > maxEndSec) { maxEndSec = endSec; }
	}

	if (!resolved.Empty())
	{
		gState.gpuGraph.PushFrame(resolved, maxEndSec);
	}
}

void Profiler::BeginGPUFrame(VkCommandBuffer_T* cmd, U32 frameSlot)
{
	if (!gState.initialized || !gState.gpuSupported || !cmd || frameSlot >= gState.gpuSlotCount) { return; }

	GpuFrameSlot& slot = gState.gpuSlots[frameSlot];
	slot.scopes.Clear();
	slot.nextQuery = 0;
	slot.activeDepth = 0;
	slot.hasSubmittedData = false;

	gState.currentGpuSlot = frameSlot;
	gState.gpuFrameActive = true;

	vkCmdResetQueryPool(cmd, slot.queryPool, 0, kMaxGpuQueries);
}

void Profiler::EndGPUFrame(U32 frameSlot)
{
	if (!gState.initialized || !gState.gpuSupported || frameSlot >= gState.gpuSlotCount) { return; }

	GpuFrameSlot& slot = gState.gpuSlots[frameSlot];
	slot.hasSubmittedData = (slot.nextQuery > 0 && !slot.scopes.Empty());
	gState.gpuFrameActive = false;
}

U32 Profiler::PushCPUScope(const C* name, const Color& color)
{
	if (!gState.initialized || !gState.cpuFrameActive || !name) { return U32_MAX; }
	if (std::this_thread::get_id() != gState.mainThreadId) { return U32_MAX; }

	const F64 nowSec = std::chrono::duration<F64>(Clock::now() - gState.cpuFrameStart).count();
	const U32 idx = static_cast<U32>(gState.activeCpuTasks.Size());

	ProfilerTask task{};
	task.name = name;
	task.color = color;
	task.startTimeSec = nowSec;
	task.endTimeSec = nowSec;
	task.depth = gState.cpuActiveDepth++;
	gState.activeCpuTasks.Push(task);

	return idx;
}

void Profiler::PopCPUScope(U32 scopeIndex)
{
	if (!gState.initialized || !gState.cpuFrameActive || scopeIndex >= gState.activeCpuTasks.Size()) { return; }
	if (std::this_thread::get_id() != gState.mainThreadId) { return; }

	gState.activeCpuTasks[scopeIndex].endTimeSec = std::chrono::duration<F64>(Clock::now() - gState.cpuFrameStart).count();
	if (gState.cpuActiveDepth > 0) { --gState.cpuActiveDepth; }
}

U32 Profiler::PushGPUScope(VkCommandBuffer_T* cmd, const C* name, const Color& color)
{
	if (!gState.initialized || !gState.gpuSupported || !gState.gpuFrameActive || !cmd || !name) { return U32_MAX; }

	GpuFrameSlot& slot = gState.gpuSlots[gState.currentGpuSlot];
	if (slot.nextQuery + 2u > kMaxGpuQueries) { return U32_MAX; }

	const U32 startQ = slot.nextQuery++;
	const U32 endQ = slot.nextQuery++;
	const U32 idx = static_cast<U32>(slot.scopes.Size());

	PendingGpuScope sc{};
	sc.name = name;
	sc.color = color;
	sc.startQuery = startQ;
	sc.endQuery = endQ;
	sc.depth = slot.activeDepth++;
	sc.closed = false;
	slot.scopes.Push(sc);

	vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, slot.queryPool, startQ);
	return idx;
}

void Profiler::PopGPUScope(VkCommandBuffer_T* cmd, U32 scopeIndex)
{
	if (!gState.initialized || !gState.gpuSupported || !gState.gpuFrameActive || !cmd) { return; }

	GpuFrameSlot& slot = gState.gpuSlots[gState.currentGpuSlot];
	if (scopeIndex >= slot.scopes.Size()) { return; }

	PendingGpuScope& sc = slot.scopes[scopeIndex];
	vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, slot.queryPool, sc.endQuery);
	sc.closed = true;
	if (slot.activeDepth > 0) { --slot.activeDepth; }
}

const C* Profiler::InternName(StringView name)
{
	if (name.Empty()) { return ""; }
	const U64 key = Hash(name);
	std::lock_guard<std::mutex> lock(gState.internMutex);
	if (String* existing = gState.internedStrings.Get(key))
	{
		return existing->CStr();
	}
	gState.internedStrings[key] = String(name);
	return gState.internedStrings[key].CStr();
}

void Profiler::SetVisible(bool visible) { gState.visible = visible; }
bool Profiler::IsVisible() { return gState.visible; }
void Profiler::ToggleVisible() { gState.visible = !gState.visible; }
void Profiler::SetPaused(bool paused) { gState.paused = paused; }
bool Profiler::IsPaused() { return gState.paused; }
bool Profiler::WantsMouseInput() { return gState.initialized && (gState.mouseOverProfiler || gState.draggingWindow); }
F64 Profiler::LastCPUFrameMs() { return gState.cpuGraph.lastTotalMs; }
F64 Profiler::LastGPUFrameMs() { return gState.gpuGraph.lastTotalMs; }

void Profiler::UpdateInput()
{
	if (!gState.initialized) { return; }

	if (Input::OnButtonDown(ButtonCode::F3))
	{
		gState.visible = !gState.visible;
		gState.draggingWindow = false;
	}
}

void Profiler::RenderOverlay(const ProfilerOverlayDrawer& d)
{
	if (!gState.initialized || !d.drawRect || !d.drawText || !d.setClip || !d.resetClip) { return; }
	if (d.windowSize.x < 100.0f || d.windowSize.y < 100.0f) { return; }

	const Vector2 mousePos = Input::MousePosition();
	const bool clicked = Input::OnButtonDown(ButtonCode::LeftMouse);
	const bool held = Input::ButtonDown(ButtonCode::LeftMouse);

	const U32 fps = Time::FrameRate();
	const Color fpsCol = (fps >= 55u) ? ProfilerColors::Emerald : (fps >= 30u ? ProfilerColors::SunFlower : ProfilerColors::Alizarin);

	// ------------------------------------------------------------------------
	// Minimized Mode: Compact Clickable Top-Right Debug HUD Pill
	// ------------------------------------------------------------------------
	if (!gState.visible)
	{
		const Vector2 pillSize{ 306.0f, 24.0f };
		const Vector2 pillPos{ Math::Max(8.0f, d.windowSize.x / 2.0f - pillSize.x / 2.0f),  Math::Max(2.0f, d.windowSize.y - pillSize.y - 2.0f) };
		const bool hovered = PointInRect(mousePos, pillPos, pillSize);
		gState.mouseOverProfiler = hovered;
		gState.draggingWindow = false;

		d.drawRect(d.ctx, pillPos, pillSize, hovered ? ColHeaderBg : ColWinBg, 5.0f, 1.0f, hovered ? ProfilerColors::PeterRiver : ColBorder);

		C buf[96]{};
		I32 n = std::snprintf(buf, sizeof(buf), "%u FPS", fps);
		d.drawText(d.ctx, { pillPos.x + 8.0f, pillPos.y }, { 64.0f, pillSize.y }, StringView(buf, n > 0 ? (U64)n : 0ull), 11.5f, fpsCol, 0, true);

		n = std::snprintf(buf, sizeof(buf), "|  CPU %.2fms  |  GPU %.2fms  [F3]", gState.cpuGraph.smoothedTotalMs, gState.gpuGraph.smoothedTotalMs);
		d.drawText(d.ctx, { pillPos.x + 70.0f, pillPos.y }, { pillSize.x - 76.0f, pillSize.y }, StringView(buf, n > 0 ? (U64)n : 0ull), 11.0f, ColTextPrimary, 0, true);

		if (hovered && clicked)
		{
			gState.visible = true;
		}
		return;
	}

	const F32 targetW = Math::Clamp(d.windowSize.x * 0.56f, 520.0f, 840.0f);
	const F32 targetH = Math::Clamp(d.windowSize.y * 0.62f, 390.0f, 520.0f);
	gState.winSize = { Math::Min(targetW, d.windowSize.x - 16.0f), Math::Min(targetH, d.windowSize.y - 16.0f) };

	if (!gState.posInitialized)
	{
		gState.winPos = { Math::Max(8.0f, d.windowSize.x - gState.winSize.x - 12.0f), 36.0f };
		gState.posInitialized = true;
	}

	// Clamp window within viewport
	gState.winPos.x = Math::Clamp(gState.winPos.x, 4.0f, Math::Max(4.0f, d.windowSize.x - gState.winSize.x - 4.0f));
	gState.winPos.y = Math::Clamp(gState.winPos.y, 4.0f, Math::Max(4.0f, d.windowSize.y - gState.winSize.y - 4.0f));

	const F32 headerH = 28.0f;
	const Vector2 winPos = gState.winPos;
	const Vector2 winSize = gState.winSize;

	// Header buttons (right-to-left)
	const F32 btnH = 20.0f;
	const F32 btnY = winPos.y + 4.0f;
	const Vector2 hideBtnPos{ winPos.x + winSize.x - 32.0f, btnY };
	const Vector2 hideBtnSz{ 26.0f, btnH };
	const Vector2 clearBtnPos{ hideBtnPos.x - 48.0f, btnY };
	const Vector2 clearBtnSz{ 44.0f, btnH };
	const Vector2 scaleBtnPos{ clearBtnPos.x - 62.0f, btnY };
	const Vector2 scaleBtnSz{ 58.0f, btnH };
	const Vector2 pauseBtnPos{ scaleBtnPos.x - 60.0f, btnY };
	const Vector2 pauseBtnSz{ 56.0f, btnH };

	const bool hoverHide  = PointInRect(mousePos, hideBtnPos, hideBtnSz);
	const bool hoverClear = PointInRect(mousePos, clearBtnPos, clearBtnSz);
	const bool hoverScale = PointInRect(mousePos, scaleBtnPos, scaleBtnSz);
	const bool hoverPause = PointInRect(mousePos, pauseBtnPos, pauseBtnSz);
	const bool overAnyBtn = hoverHide || hoverClear || hoverScale || hoverPause;

	// Drag window by title bar
	if (clicked && PointInRect(mousePos, winPos, { winSize.x, headerH }) && !overAnyBtn)
	{
		gState.draggingWindow = true;
		gState.dragOffset = mousePos - winPos;
	}
	if (!held)
	{
		gState.draggingWindow = false;
	}
	if (gState.draggingWindow)
	{
		gState.winPos = mousePos - gState.dragOffset;
		gState.winPos.x = Math::Clamp(gState.winPos.x, 4.0f, Math::Max(4.0f, d.windowSize.x - winSize.x - 4.0f));
		gState.winPos.y = Math::Clamp(gState.winPos.y, 4.0f, Math::Max(4.0f, d.windowSize.y - winSize.y - 4.0f));
	}

	gState.mouseOverProfiler = PointInRect(mousePos, gState.winPos, winSize);

	// Button actions
	if (clicked)
	{
		if (hoverHide)
		{
			gState.visible = false;
			gState.draggingWindow = false;
			return;
		}
		if (hoverPause)
		{
			gState.paused = !gState.paused;
		}
		if (hoverScale)
		{
			gState.scaleMode = (gState.scaleMode + 1u) % 5u;
		}
		if (hoverClear)
		{
			gState.cpuGraph.Clear();
			gState.gpuGraph.Clear();
		}
	}

	// Main window frame + header + header buttons (all Panel rects batched together)
	const F32 dBtnY = gState.winPos.y + 4.0f;
	const Vector2 dHidePos{ gState.winPos.x + winSize.x - 32.0f, dBtnY };
	const Vector2 dClearPos{ dHidePos.x - 48.0f, dBtnY };
	const Vector2 dScalePos{ dClearPos.x - 62.0f, dBtnY };
	const Vector2 dPausePos{ dScalePos.x - 60.0f, dBtnY };

	d.drawRect(d.ctx, gState.winPos, winSize, ColWinBg, 6.0f, 1.0f, ColBorder);
	d.drawRect(d.ctx, gState.winPos, { winSize.x, headerH }, ColHeaderBg, 5.0f, 0.0f, {});
	d.drawRect(d.ctx, { gState.winPos.x, gState.winPos.y + headerH - 1.0f }, { winSize.x, 1.0f }, ColBorder, 0.0f, 0.0f, {});
	d.drawRect(d.ctx, dPausePos, pauseBtnSz, hoverPause ? ColBtnHover : (gState.paused ? ColBtnPaused : ColBtnIdle), 3.0f, 1.0f, ColBorder);
	d.drawRect(d.ctx, dScalePos, scaleBtnSz, hoverScale ? ColBtnHover : ColBtnIdle, 3.0f, 1.0f, ColBorder);
	d.drawRect(d.ctx, dClearPos, clearBtnSz, hoverClear ? ColBtnHover : ColBtnIdle, 3.0f, 1.0f, ColBorder);
	d.drawRect(d.ctx, dHidePos,  hideBtnSz,  hoverHide  ? ColBtnHover : ColBtnIdle, 3.0f, 1.0f, ColBorder);

	// Header texts (all Text batched together)
	const F32 titleMaxW = Math::Max(80.0f, (pauseBtnPos.x - gState.winPos.x) - 12.0f);
	d.setClip(d.ctx, { gState.winPos.x + 8.0f, gState.winPos.y }, { titleMaxW, headerH });
	d.drawText(d.ctx, { gState.winPos.x + 10.0f, gState.winPos.y }, { 112.0f, headerH }, "PROFILER", 12.0f, ProfilerColors::Turquoise, 0, true);

	C hdrBuf[96]{};
	I32 n = std::snprintf(hdrBuf, sizeof(hdrBuf), "%u FPS", fps);
	d.drawText(d.ctx, { gState.winPos.x + 122.0f, gState.winPos.y }, { 64.0f, headerH }, StringView(hdrBuf, n > 0 ? (U64)n : 0ull), 11.5f, fpsCol, 0, true);

	n = std::snprintf(hdrBuf, sizeof(hdrBuf), "|  CPU %.2fms  |  GPU %.2fms", gState.cpuGraph.smoothedTotalMs, gState.gpuGraph.smoothedTotalMs);
	d.drawText(d.ctx, { gState.winPos.x + 184.0f, gState.winPos.y }, { Math::Max(40.0f, titleMaxW - 180.0f), headerH }, StringView(hdrBuf, n > 0 ? (U64)n : 0ull), 11.0f, ColTextPrimary, 0, true);
	d.resetClip(d.ctx);

	d.drawText(d.ctx, dPausePos, pauseBtnSz, gState.paused ? "Resume" : "Pause", 10.5f, ColTextPrimary, 1, true);
	d.drawText(d.ctx, dScalePos, scaleBtnSz, ScaleModeLabel(), 10.5f, ColTextPrimary, 1, true);
	d.drawText(d.ctx, dClearPos, clearBtnSz, "Clear", 10.5f, ColTextPrimary, 1, true);
	d.drawText(d.ctx, dHidePos,  hideBtnSz,  "-", 10.5f, ColTextPrimary, 1, true);

	const F32 pad = 8.0f;
	const F32 sectionGap = 10.0f;
	const F32 contentX = gState.winPos.x + pad;
	const F32 contentY = gState.winPos.y + headerH + pad;
	const F32 contentW = winSize.x - pad * 2.0f;
	const F32 contentH = winSize.y - headerH - pad * 2.0f;
	const F32 sectionH = (contentH - sectionGap) * 0.5f;

	TooltipInfo tooltip{};

	DrawGraphSection(
		d, "CPU", gState.cpuGraph,
		{ contentX, contentY }, { contentW, sectionH },
		mousePos, clicked && !overAnyBtn,
		gState.cpuGraph.frameCount > 0, "Collecting CPU frames...",
		tooltip
	);

	// Divider line between CPU and GPU
	d.drawRect(d.ctx, { contentX, contentY + sectionH + sectionGap * 0.5f }, { contentW, 1.0f }, ColBorder, 0.0f, 0.0f, {});

	DrawGraphSection(
		d, "GPU", gState.gpuGraph,
		{ contentX, contentY + sectionH + sectionGap }, { contentW, sectionH },
		mousePos, clicked && !overAnyBtn,
		gState.gpuSupported && gState.gpuGraph.frameCount > 0,
		gState.gpuSupported ? "Waiting for GPU timestamp frames..." : "GPU timestamp queries unsupported on device",
		tooltip
	);

	// Floating hover tooltip on top of everything
	if (tooltip.active)
	{
		const Vector2 tipSize{ 270.0f, 38.0f };
		Vector2 tipPos{ mousePos.x + 14.0f, mousePos.y - tipSize.y - 8.0f };
		if (tipPos.x + tipSize.x > d.windowSize.x - 6.0f) { tipPos.x = mousePos.x - tipSize.x - 10.0f; }
		if (tipPos.y < 6.0f) { tipPos.y = mousePos.y + 16.0f; }

		d.drawRect(d.ctx, tipPos, tipSize, ColTooltipBg, 4.0f, 1.5f, tooltip.accent);
		d.drawText(d.ctx, { tipPos.x + 8.0f, tipPos.y + 4.0f },  { tipSize.x - 16.0f, 15.0f }, tooltip.line1.View(), 10.5f, ColTextPrimary, 0, true);
		d.drawText(d.ctx, { tipPos.x + 8.0f, tipPos.y + 19.0f }, { tipSize.x - 16.0f, 14.0f }, tooltip.line2.View(), 10.0f, ColTextMuted, 0, true);
	}
}

#else // !NH_PROFILER_ENABLED (Release build: zero-overhead stubs)

void Profiler::Initialize() {}
void Profiler::Shutdown() {}
void Profiler::InitializeGPU(VkDevice_T*, F32, U32, U32) {}
void Profiler::ShutdownGPU(VkDevice_T*) {}
void Profiler::ResetGPUHistory() {}
void Profiler::BeginCPUFrame() {}
void Profiler::EndCPUFrame() {}
void Profiler::CollectGPUFrame(U32) {}
void Profiler::BeginGPUFrame(VkCommandBuffer_T*, U32) {}
void Profiler::EndGPUFrame(U32) {}
U32  Profiler::PushCPUScope(const C*, const Color&) { return U32_MAX; }
void Profiler::PopCPUScope(U32) {}
U32  Profiler::PushGPUScope(VkCommandBuffer_T*, const C*, const Color&) { return U32_MAX; }
void Profiler::PopGPUScope(VkCommandBuffer_T*, U32) {}
const C* Profiler::InternName(StringView) { return ""; }
void Profiler::SetVisible(bool) {}
bool Profiler::IsVisible() { return false; }
void Profiler::ToggleVisible() {}
void Profiler::SetPaused(bool) {}
bool Profiler::IsPaused() { return false; }
bool Profiler::WantsMouseInput() { return false; }
void Profiler::UpdateInput() {}
void Profiler::RenderOverlay(const ProfilerOverlayDrawer&) {}
F64  Profiler::LastCPUFrameMs() { return 0.0; }
F64  Profiler::LastGPUFrameMs() { return 0.0; }

#endif

