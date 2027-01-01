#pragma once

#include "Defines.hpp"
#include "Core/Color.hpp"
#include "Core/Containers.hpp"

#ifdef NH_DEBUG
#	define NH_PROFILER_ENABLED 1
#else
#	define NH_PROFILER_ENABLED 0
#endif

struct VkDevice_T;
struct VkCommandBuffer_T;

namespace ProfilerColors
{
	inline constexpr Color Turquoise   = { 0.102f, 0.737f, 0.612f, 1.0f };
	inline constexpr Color GreenSea    = { 0.086f, 0.627f, 0.522f, 1.0f };
	inline constexpr Color Emerald     = { 0.180f, 0.800f, 0.443f, 1.0f };
	inline constexpr Color Nephritis   = { 0.153f, 0.682f, 0.376f, 1.0f };
	inline constexpr Color PeterRiver  = { 0.204f, 0.596f, 0.859f, 1.0f };
	inline constexpr Color BelizeHole  = { 0.161f, 0.502f, 0.725f, 1.0f };
	inline constexpr Color Amethyst    = { 0.608f, 0.349f, 0.714f, 1.0f };
	inline constexpr Color Wisteria    = { 0.557f, 0.267f, 0.678f, 1.0f };
	inline constexpr Color SunFlower   = { 0.945f, 0.769f, 0.059f, 1.0f };
	inline constexpr Color Orange      = { 0.953f, 0.612f, 0.071f, 1.0f };
	inline constexpr Color Carrot      = { 0.902f, 0.494f, 0.133f, 1.0f };
	inline constexpr Color Pumpkin     = { 0.827f, 0.329f, 0.000f, 1.0f };
	inline constexpr Color Alizarin    = { 0.906f, 0.298f, 0.235f, 1.0f };
	inline constexpr Color Pomegranate = { 0.753f, 0.224f, 0.169f, 1.0f };
	inline constexpr Color Clouds      = { 0.925f, 0.941f, 0.945f, 1.0f };
	inline constexpr Color Silver      = { 0.741f, 0.765f, 0.780f, 1.0f };
	inline constexpr Color Concrete    = { 0.584f, 0.647f, 0.651f, 1.0f };
	inline constexpr Color Asbestos    = { 0.498f, 0.549f, 0.553f, 1.0f };

	inline constexpr Color Palette[] = {
		Turquoise, Emerald, PeterRiver, Amethyst, SunFlower,
		Carrot, Alizarin, GreenSea, Nephritis, BelizeHole,
		Wisteria, Orange, Pumpkin, Pomegranate
	};

	NH_NODISCARD inline constexpr Color FromName(StringView name) noexcept
	{
		const U64 h = Hash(name);
		return Palette[h % CountOf(Palette)];
	}
}

struct ProfilerTask
{
	const C* name = nullptr;
	F64 startTimeSec = 0.0;
	F64 endTimeSec = 0.0;
	Color color = ProfilerColors::PeterRiver;
	U32 depth = 0;

	NH_NODISCARD constexpr F64 DurationSec() const noexcept
	{
		return (endTimeSec > startTimeSec) ? (endTimeSec - startTimeSec) : 0.0;
	}

	NH_NODISCARD constexpr F64 DurationMs() const noexcept
	{
		return DurationSec() * 1000.0;
	}
};

struct ProfilerOverlayDrawer
{
	using DrawRectFn  = void(*)(void* ctx, Vector2 pos, Vector2 size, const Color& color, F32 cornerRadius, F32 borderThickness, const Color& borderColor);
	using DrawTextFn  = void(*)(void* ctx, Vector2 pos, Vector2 size, StringView text, F32 fontSize, const Color& color, U8 alignment, bool vCenter);
	using SetClipFn   = void(*)(void* ctx, Vector2 pos, Vector2 size);
	using ResetClipFn = void(*)(void* ctx);

	void* ctx = nullptr;
	Vector2 windowSize{ 0.0f, 0.0f };
	DrawRectFn drawRect = nullptr;
	DrawTextFn drawText = nullptr;
	SetClipFn setClip = nullptr;
	ResetClipFn resetClip = nullptr;
};

class NH_API Profiler
{
public:
	static void Initialize();
	static void Shutdown();

	// GPU Vulkan Timestamp Query lifecycle
	static void InitializeGPU(VkDevice_T* device, F32 timestampPeriodNs, U32 timestampValidBits, U32 framesInFlight);
	static void ShutdownGPU(VkDevice_T* device);
	static void ResetGPUHistory();

	// Frame boundaries
	static void BeginCPUFrame();
	static void EndCPUFrame();
	static void CollectGPUFrame(U32 frameSlot);
	static void BeginGPUFrame(VkCommandBuffer_T* cmd, U32 frameSlot);
	static void EndGPUFrame(U32 frameSlot);

	// Scoped CPU/GPU markers
	static U32 PushCPUScope(const C* name, const Color& color);
	static void PopCPUScope(U32 scopeIndex);
	static U32 PushGPUScope(VkCommandBuffer_T* cmd, const C* name, const Color& color);
	static void PopGPUScope(VkCommandBuffer_T* cmd, U32 scopeIndex);

	// Intern dynamic names (returns stable pointer valid until Shutdown)
	static const C* InternName(StringView name);

	// Overlay controls & rendering
	static void SetVisible(bool visible);
	static bool IsVisible();
	static void ToggleVisible();
	static void SetPaused(bool paused);
	static bool IsPaused();
	static bool WantsMouseInput();
	static void UpdateInput();
	static void RenderOverlay(const ProfilerOverlayDrawer& drawer);

	// Summary metrics (ms)
	static F64 LastCPUFrameMs();
	static F64 LastGPUFrameMs();

	STATIC_CLASS(Profiler);
};

#if NH_PROFILER_ENABLED

struct ScopedCPUProfilerTask
{
	U32 scopeIndex = U32_MAX;

	ScopedCPUProfilerTask(const C* name, const Color& color) noexcept
		: scopeIndex(Profiler::PushCPUScope(name, color))
	{}

	~ScopedCPUProfilerTask() noexcept
	{
		Profiler::PopCPUScope(scopeIndex);
	}

	ScopedCPUProfilerTask(const ScopedCPUProfilerTask&) = delete;
	ScopedCPUProfilerTask& operator=(const ScopedCPUProfilerTask&) = delete;
};

struct ScopedGPUProfilerTask
{
	VkCommandBuffer_T* cmd = nullptr;
	U32 scopeIndex = U32_MAX;

	ScopedGPUProfilerTask(VkCommandBuffer_T* commandBuffer, const C* name, const Color& color) noexcept
		: cmd(commandBuffer), scopeIndex(Profiler::PushGPUScope(commandBuffer, name, color))
	{}

	~ScopedGPUProfilerTask() noexcept
	{
		if (cmd && scopeIndex != U32_MAX)
		{
			Profiler::PopGPUScope(cmd, scopeIndex);
		}
	}

	ScopedGPUProfilerTask(const ScopedGPUProfilerTask&) = delete;
	ScopedGPUProfilerTask& operator=(const ScopedGPUProfilerTask&) = delete;
};

#	define NH_PROFILE_CONCAT_IMPL(a, b) a##b
#	define NH_PROFILE_CONCAT(a, b) NH_PROFILE_CONCAT_IMPL(a, b)

#	define NH_PROFILE_CPU_SCOPE(name, color) \
		ScopedCPUProfilerTask NH_PROFILE_CONCAT(_nhCpuProf_, __LINE__)(name, color)
#	define NH_PROFILE_CPU_SCOPE_AUTO(name) \
		ScopedCPUProfilerTask NH_PROFILE_CONCAT(_nhCpuProf_, __LINE__)(name, ProfilerColors::FromName(name))
#	define NH_PROFILE_CPU_FUNC() \
		ScopedCPUProfilerTask NH_PROFILE_CONCAT(_nhCpuProf_, __LINE__)(__FUNCTION__, ProfilerColors::FromName(__FUNCTION__))

#	define NH_PROFILE_GPU_SCOPE(cmd, name, color) \
		ScopedGPUProfilerTask NH_PROFILE_CONCAT(_nhGpuProf_, __LINE__)(cmd, name, color)
#	define NH_PROFILE_GPU_SCOPE_AUTO(cmd, name) \
		ScopedGPUProfilerTask NH_PROFILE_CONCAT(_nhGpuProf_, __LINE__)(cmd, name, ProfilerColors::FromName(name))

#else

#	define NH_PROFILE_CPU_SCOPE(name, color)      ((void)0)
#	define NH_PROFILE_CPU_SCOPE_AUTO(name)        ((void)0)
#	define NH_PROFILE_CPU_FUNC()                  ((void)0)
#	define NH_PROFILE_GPU_SCOPE(cmd, name, color) ((void)0)
#	define NH_PROFILE_GPU_SCOPE_AUTO(cmd, name)   ((void)0)

#endif

