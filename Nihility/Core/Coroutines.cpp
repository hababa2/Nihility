#include "Coroutines.hpp"

#include "Components/Registry.hpp"

Vector<Coroutines::Entry> Coroutines::entries{};
Vector<Coroutines::Entry> Coroutines::pendingEntries{};
CoroutineHandle Coroutines::nextHandle = 1;
bool Coroutines::updating = false;

void Coroutines::DestroyEntry(Entry& e)
{
	if (e.coro)
	{
		e.coro.destroy();
		e.coro = nullptr;
	}
	e.cancelled = true;
}

bool Coroutines::Initialize()
{
	ClearAll();
	nextHandle = 1;
	updating = false;
	return true;
}

void Coroutines::Shutdown()
{
	ClearAll();
	updating = false;
}

CoroutineHandle Coroutines::Start(Coroutine&& routine, U32 boundEntity, bool unscaled)
{
	Coroutine::HandleType h = routine.Release();
	if (!h) { return InvalidCoroutineHandle; }

	if (boundEntity != U32_MAX && !Registry::IsAlive(boundEntity))
	{
		h.destroy();
		return InvalidCoroutineHandle;
	}

	// Execute synchronously up to the first co_await
	h.resume();
	if (h.done())
	{
		h.destroy();
		return InvalidCoroutineHandle;
	}

	const CoroutineHandle id = nextHandle++;
	if (nextHandle == InvalidCoroutineHandle) { nextHandle = 1; }

	Entry e{};
	e.handle = id;
	e.coro = h;
	e.boundEntity = boundEntity;
	e.unscaled = unscaled;
	e.cancelled = false;

	if (updating)
	{
		pendingEntries.Push(e);
	}
	else
	{
		entries.Push(e);
	}
	return id;
}

void Coroutines::Stop(CoroutineHandle handle)
{
	if (handle == InvalidCoroutineHandle) { return; }
	for (Entry& e : entries)
	{
		if (e.handle == handle) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.handle == handle) { e.cancelled = true; }
	}
	if (!updating) { SweepFinished(); }
}

void Coroutines::StopForEntity(U32 entityId)
{
	if (entityId == U32_MAX) { return; }
	for (Entry& e : entries)
	{
		if (e.boundEntity == entityId) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.boundEntity == entityId) { e.cancelled = true; }
	}
	if (!updating) { SweepFinished(); }
}

bool Coroutines::IsRunning(CoroutineHandle handle)
{
	if (handle == InvalidCoroutineHandle) { return false; }
	for (const Entry& e : entries)
	{
		if (e.handle == handle && !e.cancelled && e.coro && !e.coro.done()) { return true; }
	}
	for (const Entry& e : pendingEntries)
	{
		if (e.handle == handle && !e.cancelled && e.coro && !e.coro.done()) { return true; }
	}
	return false;
}

U32 Coroutines::ActiveCount()
{
	U32 count = 0;
	for (const Entry& e : entries)
	{
		if (!e.cancelled && e.coro && !e.coro.done()) { ++count; }
	}
	for (const Entry& e : pendingEntries)
	{
		if (!e.cancelled && e.coro && !e.coro.done()) { ++count; }
	}
	return count;
}

void Coroutines::ClearGameplay()
{
	for (Entry& e : entries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	if (!updating) { SweepFinished(); }
}

void Coroutines::ClearAll()
{
	if (updating)
	{
		for (Entry& e : entries) { e.cancelled = true; }
		for (Entry& e : pendingEntries) { e.cancelled = true; }
		return;
	}
	for (Entry& e : entries) { DestroyEntry(e); }
	for (Entry& e : pendingEntries) { DestroyEntry(e); }
	entries.Clear();
	pendingEntries.Clear();
}

void Coroutines::SweepFinished()
{
	for (Entry& e : entries)
	{
		if (e.cancelled || !e.coro || e.coro.done())
		{
			DestroyEntry(e);
		}
	}
	entries.RemoveAll([](const Entry& e) { return e.cancelled || !e.coro; });

	if (!pendingEntries.Empty())
	{
		for (Entry& pe : pendingEntries)
		{
			if (pe.cancelled || !pe.coro || pe.coro.done())
			{
				DestroyEntry(pe);
			}
			else
			{
				entries.Push(pe);
			}
		}
		pendingEntries.Clear();
	}
}

void Coroutines::Update(F32 scaledDt, F32 unscaledDt)
{
	if (entries.Empty() && pendingEntries.Empty()) { return; }

	updating = true;

	const U64 count = entries.Size();
	for (U64 i = 0; i < count; ++i)
	{
		Entry& e = entries[i];
		if (e.cancelled || !e.coro || e.coro.done()) { continue; }

		if (e.boundEntity != U32_MAX && !Registry::IsAlive(e.boundEntity))
		{
			e.cancelled = true;
			continue;
		}

		CoroutineWaitState& wait = e.coro.promise().wait;
		const F32 dt = e.unscaled ? unscaledDt : scaledDt;
		bool ready = false;

		switch (wait.kind)
		{
		case CoroutineWaitKind::None:
		case CoroutineWaitKind::NextFrame:
			ready = e.unscaled || (scaledDt > 0.0f);
			break;

		case CoroutineWaitKind::FixedUpdate:
			ready = false; // Resumed inside Coroutines::FixedUpdate()
			break;

		case CoroutineWaitKind::Seconds:
			if (dt > 0.0f)
			{
				wait.remaining -= dt;
				ready = (wait.remaining <= 0.0f);
			}
			break;

		case CoroutineWaitKind::SecondsRealtime:
			if (unscaledDt > 0.0f)
			{
				wait.remaining -= unscaledDt;
				ready = (wait.remaining <= 0.0f);
			}
			break;

		case CoroutineWaitKind::Until:
			if (e.unscaled || scaledDt > 0.0f)
			{
				ready = (!wait.predicate || wait.predicate());
			}
			break;

		case CoroutineWaitKind::While:
			if (e.unscaled || scaledDt > 0.0f)
			{
				ready = (!wait.predicate || !wait.predicate());
			}
			break;

		case CoroutineWaitKind::Tween:
			ready = !Tweens::IsActive(wait.handle);
			break;

		case CoroutineWaitKind::Timer:
			ready = !Timers::IsActive(wait.handle);
			break;
		}

		if (ready)
		{
			wait = {};
			e.coro.resume();
			if (e.coro.done())
			{
				e.cancelled = true;
			}
		}
	}

	updating = false;
	SweepFinished();
}

void Coroutines::FixedUpdate()
{
	if (entries.Empty()) { return; }

	updating = true;

	const U64 count = entries.Size();
	for (U64 i = 0; i < count; ++i)
	{
		Entry& e = entries[i];
		if (e.cancelled || !e.coro || e.coro.done()) { continue; }

		if (e.boundEntity != U32_MAX && !Registry::IsAlive(e.boundEntity))
		{
			e.cancelled = true;
			continue;
		}

		CoroutineWaitState& wait = e.coro.promise().wait;
		if (wait.kind == CoroutineWaitKind::FixedUpdate)
		{
			wait = {};
			e.coro.resume();
			if (e.coro.done())
			{
				e.cancelled = true;
			}
		}
	}

	updating = false;
	SweepFinished();
}

