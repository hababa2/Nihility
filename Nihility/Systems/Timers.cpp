#include "Timers.hpp"

#include "Components/Registry.hpp"
#include "Core/Logger.hpp"

Vector<Timers::Entry> Timers::entries{};
Vector<Timers::Entry> Timers::pendingEntries{};
TimerHandle Timers::nextHandle = 1;
bool Timers::updating = false;

bool Timers::Initialize()
{
	entries.Clear();
	pendingEntries.Clear();
	nextHandle = 1;
	updating = false;
	return true;
}

void Timers::Shutdown()
{
	entries.Clear();
	pendingEntries.Clear();
	updating = false;
}

TimerHandle Timers::AddEntry(Entry&& entry)
{
	if (!entry.callback) { return InvalidTimerHandle; }
	const TimerHandle handle = nextHandle++;
	if (nextHandle == InvalidTimerHandle) { nextHandle = 1; }
	entry.handle = handle;

	if (updating)
	{
		pendingEntries.Push(Move(entry));
	}
	else
	{
		entries.Push(Move(entry));
	}
	return handle;
}

TimerHandle Timers::After(F32 delaySeconds, Function<void()> callback, bool unscaled, U32 boundEntity)
{
	Entry e{};
	e.remaining = Math::Max(0.0f, delaySeconds);
	e.interval = e.remaining;
	e.repeatsLeft = 1;
	e.boundEntity = boundEntity;
	e.unscaled = unscaled;
	e.callback = Move(callback);
	return AddEntry(Move(e));
}

TimerHandle Timers::Every(F32 intervalSeconds, Function<void()> callback, I32 repeatCount, bool unscaled, U32 boundEntity)
{
	if (repeatCount == 0) { return InvalidTimerHandle; }
	Entry e{};
	e.interval = Math::Max(0.0001f, intervalSeconds);
	e.remaining = e.interval;
	e.repeatsLeft = repeatCount;
	e.boundEntity = boundEntity;
	e.unscaled = unscaled;
	e.callback = Move(callback);
	return AddEntry(Move(e));
}

TimerHandle Timers::NextFrame(Function<void()> callback, bool unscaled, U32 boundEntity)
{
	Entry e{};
	e.remaining = 0.0f;
	e.interval = 0.0f;
	e.repeatsLeft = 1;
	e.boundEntity = boundEntity;
	e.unscaled = unscaled;
	e.nextFrame = true;
	e.callback = Move(callback);
	return AddEntry(Move(e));
}

void Timers::Cancel(TimerHandle handle)
{
	if (handle == InvalidTimerHandle) { return; }
	for (Entry& e : entries)
	{
		if (e.handle == handle) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.handle == handle) { e.cancelled = true; }
	}
}

void Timers::CancelForEntity(U32 entityId)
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
}

void Timers::Pause(TimerHandle handle)
{
	if (handle == InvalidTimerHandle) { return; }
	for (Entry& e : entries)
	{
		if (e.handle == handle) { e.paused = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.handle == handle) { e.paused = true; }
	}
}

void Timers::Resume(TimerHandle handle)
{
	if (handle == InvalidTimerHandle) { return; }
	for (Entry& e : entries)
	{
		if (e.handle == handle) { e.paused = false; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.handle == handle) { e.paused = false; }
	}
}

bool Timers::IsActive(TimerHandle handle)
{
	if (handle == InvalidTimerHandle) { return false; }
	for (const Entry& e : entries)
	{
		if (e.handle == handle && !e.cancelled) { return true; }
	}
	for (const Entry& e : pendingEntries)
	{
		if (e.handle == handle && !e.cancelled) { return true; }
	}
	return false;
}

F32 Timers::Remaining(TimerHandle handle)
{
	if (handle == InvalidTimerHandle) { return 0.0f; }
	for (const Entry& e : entries)
	{
		if (e.handle == handle && !e.cancelled) { return Math::Max(0.0f, e.remaining); }
	}
	for (const Entry& e : pendingEntries)
	{
		if (e.handle == handle && !e.cancelled) { return Math::Max(0.0f, e.remaining); }
	}
	return 0.0f;
}

U32 Timers::ActiveCount()
{
	U32 count = 0;
	for (const Entry& e : entries)
	{
		if (!e.cancelled) { ++count; }
	}
	for (const Entry& e : pendingEntries)
	{
		if (!e.cancelled) { ++count; }
	}
	return count;
}

void Timers::ClearGameplay()
{
	for (Entry& e : entries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	if (!updating)
	{
		entries.RemoveAll([](const Entry& e) { return e.cancelled; });
		pendingEntries.RemoveAll([](const Entry& e) { return e.cancelled; });
	}
}

void Timers::ClearAll()
{
	if (updating)
	{
		for (Entry& e : entries) { e.cancelled = true; }
		for (Entry& e : pendingEntries) { e.cancelled = true; }
	}
	else
	{
		entries.Clear();
		pendingEntries.Clear();
	}
}

void Timers::Update(F32 scaledDt, F32 unscaledDt)
{
	if (entries.Empty() && pendingEntries.Empty()) { return; }

	updating = true;

	const U64 count = entries.Size();
	for (U64 i = 0; i < count; ++i)
	{
		Entry& e = entries[i];
		if (e.cancelled || e.paused) { continue; }

		if (e.boundEntity != U32_MAX && !Registry::IsAlive(e.boundEntity))
		{
			e.cancelled = true;
			continue;
		}

		const F32 dt = e.unscaled ? unscaledDt : scaledDt;
		if (e.nextFrame)
		{
			if (!e.unscaled && scaledDt <= 0.0f) { continue; }
			e.cancelled = true;
			if (e.callback) { e.callback(); }
			continue;
		}

		if (dt <= 0.0f) { continue; }

		e.remaining -= dt;
		if (e.remaining <= 0.0f)
		{
			// Fire once per frame even on hitch, keeping phase for repeating timers
			if (e.repeatsLeft > 0)
			{
				--e.repeatsLeft;
				if (e.repeatsLeft == 0)
				{
					e.cancelled = true;
				}
				else
				{
					e.remaining += e.interval;
					if (e.remaining < 0.0f) { e.remaining = e.interval; }
				}
			}
			else
			{
				e.remaining += e.interval;
				if (e.remaining < 0.0f) { e.remaining = e.interval; }
			}

			if (e.callback) { e.callback(); }
		}
	}

	updating = false;

	entries.RemoveAll([](const Entry& e) { return e.cancelled; });

	if (!pendingEntries.Empty())
	{
		for (U64 i = 0; i < pendingEntries.Size(); ++i)
		{
			if (!pendingEntries[i].cancelled)
			{
				entries.Push(Move(pendingEntries[i]));
			}
		}
		pendingEntries.Clear();
	}
}

