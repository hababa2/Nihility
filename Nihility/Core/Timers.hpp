#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"

using TimerHandle = U32;
inline constexpr TimerHandle InvalidTimerHandle = 0;

class NH_API Timers
{
public:
	// Fire callback once after delaySeconds
	static TimerHandle After(
		F32 delaySeconds,
		Function<void()> callback,
		bool unscaled = false,
		U32 boundEntity = U32_MAX
	);

	// Fire callback repeatedly every intervalSeconds (repeatCount < 0 = infinite)
	static TimerHandle Every(
		F32 intervalSeconds,
		Function<void()> callback,
		I32 repeatCount = -1,
		bool unscaled = false,
		U32 boundEntity = U32_MAX
	);

	// Fire callback on the next frame
	static TimerHandle NextFrame(
		Function<void()> callback,
		bool unscaled = false,
		U32 boundEntity = U32_MAX
	);

	static void Cancel(TimerHandle handle);
	static void CancelForEntity(U32 entityId);
	static void Pause(TimerHandle handle);
	static void Resume(TimerHandle handle);
	static bool IsActive(TimerHandle handle);
	static F32 Remaining(TimerHandle handle);

	static U32 ActiveCount();
	static void ClearGameplay();
	static void ClearAll();

private:
	struct Entry
	{
		TimerHandle handle = InvalidTimerHandle;
		F32 remaining = 0.0f;
		F32 interval = 0.0f;
		I32 repeatsLeft = 1; // < 0 means infinite
		U32 boundEntity = U32_MAX;
		bool unscaled = false;
		bool paused = false;
		bool nextFrame = false;
		bool cancelled = false;
		Function<void()> callback;
	};

	static bool Initialize();
	static void Shutdown();
	static void Update(F32 scaledDt, F32 unscaledDt);

	static TimerHandle AddEntry(Entry&& entry);

	static Vector<Entry> entries;
	static Vector<Entry> pendingEntries;
	static TimerHandle nextHandle;
	static bool updating;

	friend class Nihility;
	friend class SceneManager;
	friend class ProjectManager;

	STATIC_CLASS(Timers);
};

