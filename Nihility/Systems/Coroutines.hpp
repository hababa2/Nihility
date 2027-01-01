#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Systems/Timers.hpp"
#include "Systems/Tween.hpp"

#include <coroutine>

using CoroutineHandle = U32;
inline constexpr CoroutineHandle InvalidCoroutineHandle = 0;

// ---- Awaitables for co_await inside a Coroutine ----

struct WaitForSeconds
{
	F32 seconds = 0.0f;
	explicit WaitForSeconds(F32 s) : seconds(s) {}
};

struct WaitForSecondsRealtime
{
	F32 seconds = 0.0f;
	explicit WaitForSecondsRealtime(F32 s) : seconds(s) {}
};

struct WaitNextFrame {};

struct WaitFixedUpdate {};

struct WaitUntil
{
	Function<bool()> predicate;
	explicit WaitUntil(Function<bool()> pred) : predicate(Move(pred)) {}
};

struct WaitWhile
{
	Function<bool()> predicate;
	explicit WaitWhile(Function<bool()> pred) : predicate(Move(pred)) {}
};

struct WaitForTween
{
	TweenHandle handle = InvalidTweenHandle;
	explicit WaitForTween(TweenHandle h) : handle(h) {}
	explicit WaitForTween(const TweenBuilder& builder) : handle(builder.Handle()) {}
};

struct WaitForTimer
{
	TimerHandle handle = InvalidTimerHandle;
	explicit WaitForTimer(TimerHandle h) : handle(h) {}
};

// ---- Native C++23 Coroutine Task Type ----

enum class CoroutineWaitKind : U8
{
	None = 0,
	NextFrame,
	FixedUpdate,
	Seconds,
	SecondsRealtime,
	Until,
	While,
	Tween,
	Timer
};

struct CoroutineWaitState
{
	CoroutineWaitKind kind = CoroutineWaitKind::None;
	F32 remaining = 0.0f;
	U32 handle = 0;
	Function<bool()> predicate;
};

struct Coroutine
{
	struct promise_type
	{
		CoroutineWaitState wait{};

		Coroutine get_return_object()
		{
			return Coroutine{ std::coroutine_handle<promise_type>::from_promise(*this) };
		}

		std::suspend_always initial_suspend() noexcept { return {}; }
		std::suspend_always final_suspend() noexcept { return {}; }
		void return_void() noexcept {}
		void unhandled_exception() noexcept {}

		std::suspend_always await_transform(WaitForSeconds w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::Seconds;
			wait.remaining = w.seconds;
			return {};
		}

		std::suspend_always await_transform(WaitForSecondsRealtime w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::SecondsRealtime;
			wait.remaining = w.seconds;
			return {};
		}

		std::suspend_always await_transform(WaitNextFrame) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::NextFrame;
			return {};
		}

		std::suspend_always await_transform(WaitFixedUpdate) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::FixedUpdate;
			return {};
		}

		std::suspend_always await_transform(WaitUntil w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::Until;
			wait.predicate = Move(w.predicate);
			return {};
		}

		std::suspend_always await_transform(WaitWhile w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::While;
			wait.predicate = Move(w.predicate);
			return {};
		}

		std::suspend_always await_transform(WaitForTween w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::Tween;
			wait.handle = w.handle;
			return {};
		}

		std::suspend_always await_transform(WaitForTimer w) noexcept
		{
			wait = {};
			wait.kind = CoroutineWaitKind::Timer;
			wait.handle = w.handle;
			return {};
		}
	};

	using HandleType = std::coroutine_handle<promise_type>;
	HandleType coro = nullptr;

	Coroutine() = default;
	explicit Coroutine(HandleType h) : coro(h) {}
	Coroutine(const Coroutine&) = delete;
	Coroutine& operator=(const Coroutine&) = delete;

	Coroutine(Coroutine&& other) noexcept : coro(other.coro) { other.coro = nullptr; }
	Coroutine& operator=(Coroutine&& other) noexcept
	{
		if (this != &other)
		{
			if (coro) { coro.destroy(); }
			coro = other.coro;
			other.coro = nullptr;
		}
		return *this;
	}

	~Coroutine()
	{
		if (coro) { coro.destroy(); }
	}

	HandleType Release() noexcept
	{
		HandleType h = coro;
		coro = nullptr;
		return h;
	}
};

class NH_API Coroutines
{
public:
	// Launch a coroutine immediately (runs until its first co_await or completion)
	static CoroutineHandle Start(
		Coroutine&& routine,
		U32 boundEntity = U32_MAX,
		bool unscaled = false
	);

	static void Stop(CoroutineHandle handle);
	static void StopForEntity(U32 entityId);
	static bool IsRunning(CoroutineHandle handle);
	static U32 ActiveCount();

	static void ClearGameplay();
	static void ClearAll();

private:
	struct Entry
	{
		CoroutineHandle handle = InvalidCoroutineHandle;
		Coroutine::HandleType coro = nullptr;
		U32 boundEntity = U32_MAX;
		bool unscaled = false;
		bool cancelled = false;
	};

	static bool Initialize();
	static void Shutdown();
	static void Update(F32 scaledDt, F32 unscaledDt);
	static void FixedUpdate();

	static void DestroyEntry(Entry& e);
	static void SweepFinished();

	static Vector<Entry> entries;
	static Vector<Entry> pendingEntries;
	static CoroutineHandle nextHandle;
	static bool updating;

	friend class Nihility;
	friend class SceneManager;
	friend class ProjectManager;

	STATIC_CLASS(Coroutines);
};

