#include "Events.hpp"

#include "Core/Logger.hpp"

#include <atomic>
#include <mutex>

namespace
{
	struct EventChannel
	{
		U64 typeHash = 0;
		U32 id = 0;
		U32 elemSize = 0;
		U32 stride = 0;
		EventDetail::DestroyEventFn destroyEvent = nullptr;
		EventDetail::RelocateEventFn relocateEvent = nullptr;

		Vector<EventDetail::EventSubscriber> subscribers;
		Vector<EventDetail::EventSubscriber> pendingAdds;
		U32 dispatchDepth = 0;
		bool hasTombstones = false;

		Vector<U8> writeQueue;
		Vector<U8> readQueue;
		U32 writeCount = 0;
		bool markedDirty = false;
		std::atomic_flag queueSpinlock = ATOMIC_FLAG_INIT;

		void LockQueue() noexcept
		{
			while (queueSpinlock.test_and_set(std::memory_order_acquire))
			{
				_mm_pause();
			}
		}

		void UnlockQueue() noexcept
		{
			queueSpinlock.clear(std::memory_order_release);
		}

		void DestroyQueueBuffer(Vector<U8>& buf, U32 count)
		{
			if (destroyEvent && count > 0)
			{
				U8* base = buf.Data();
				for (U32 i = 0; i < count; ++i)
				{
					destroyEvent(base + static_cast<U64>(i) * stride);
				}
			}
			buf.Clear();
		}

		void CompactIfNeeded()
		{
			if (dispatchDepth != 0) { return; }

			if (hasTombstones)
			{
				for (U64 i = 0; i < subscribers.Size(); )
				{
					if (subscribers[i].invoke == nullptr)
					{
						subscribers.RemoveSwap(i);
					}
					else
					{
						++i;
					}
				}
				hasTombstones = false;
			}

			if (!pendingAdds.Empty())
			{
				for (U64 i = 0; i < pendingAdds.Size(); ++i)
				{
					subscribers.Push(Move(pendingAdds[i]));
				}
				pendingAdds.Clear();
			}
		}
	};

	struct EventBusState
	{
		Vector<EventChannel*> channels;
		Hashmap<U64, U32> hashToChannel;
		Vector<U32> dirtyChannels;
		Vector<U32> flushScratch;

		std::mutex registryMutex;
		std::atomic_flag dirtyLock = ATOMIC_FLAG_INIT;
		std::atomic<U64> nextSubscriberId{ 1 };
		bool engineLocked = false;
		bool initialized = false;

		void MarkDirty(EventChannel* ch)
		{
			while (dirtyLock.test_and_set(std::memory_order_acquire)) { _mm_pause(); }
			if (!ch->markedDirty)
			{
				ch->markedDirty = true;
				dirtyChannels.Push(ch->id);
			}
			dirtyLock.clear(std::memory_order_release);
		}
	};

	EventBusState& Bus()
	{
		static EventBusState state;
		return state;
	}
}

bool Events::Initialize()
{
	EventBusState& bus = Bus();
	if (bus.initialized) { return true; }
	Logger::Trace("Initializing Event System...");
	bus.channels.Reserve(64);
	bus.dirtyChannels.Reserve(32);
	bus.flushScratch.Reserve(32);
	bus.engineLocked = false;
	bus.initialized = true;
	return true;
}

void Events::Shutdown()
{
	EventBusState& bus = Bus();
	if (!bus.initialized && bus.channels.Empty()) { return; }
	Logger::Trace("Shutting Down Event System...");

	for (EventChannel* ch : bus.channels)
	{
		if (!ch) { continue; }
		ch->DestroyQueueBuffer(ch->writeQueue, ch->writeCount);
		ch->writeCount = 0;
		delete ch;
	}
	bus.channels.Clear();
	bus.hashToChannel.Clear();
	bus.dirtyChannels.Clear();
	bus.flushScratch.Clear();
	bus.engineLocked = false;
	bus.initialized = false;
}

void Events::LockEngineSubscribers()
{
	Bus().engineLocked = true;
}

void Events::UnloadProjectSubscribers()
{
	EventBusState& bus = Bus();
	for (EventChannel* ch : bus.channels)
	{
		if (!ch) { continue; }

		ch->LockQueue();
		ch->DestroyQueueBuffer(ch->writeQueue, ch->writeCount);
		ch->writeCount = 0;
		ch->markedDirty = false;
		ch->UnlockQueue();

		if (ch->dispatchDepth == 0)
		{
			for (U64 i = 0; i < ch->subscribers.Size(); )
			{
				if (ch->subscribers[i].isProjectScoped)
				{
					ch->subscribers.RemoveSwap(i);
				}
				else
				{
					++i;
				}
			}
			for (U64 i = 0; i < ch->pendingAdds.Size(); )
			{
				if (ch->pendingAdds[i].isProjectScoped)
				{
					ch->pendingAdds.RemoveSwap(i);
				}
				else
				{
					++i;
				}
			}
		}
		else
		{
			for (U64 i = 0; i < ch->subscribers.Size(); ++i)
			{
				if (ch->subscribers[i].isProjectScoped)
				{
					ch->subscribers[i].invoke = nullptr;
					ch->hasTombstones = true;
				}
			}
		}
	}

	while (bus.dirtyLock.test_and_set(std::memory_order_acquire)) { _mm_pause(); }
	bus.dirtyChannels.Clear();
	bus.dirtyLock.clear(std::memory_order_release);
}

U32 Events::ResolveChannel(U64 typeHash, U32 elemSize, U32 elemAlign, EventDetail::DestroyEventFn destroyFn, EventDetail::RelocateEventFn relocateFn)
{
	EventBusState& bus = Bus();
	std::lock_guard<std::mutex> lock(bus.registryMutex);

	if (U32* existing = bus.hashToChannel.Get(typeHash))
	{
		return *existing;
	}

	const U32 id = static_cast<U32>(bus.channels.Size());
	EventChannel* ch = new EventChannel();
	ch->typeHash = typeHash;
	ch->id = id;
	ch->elemSize = elemSize;
	const U32 align = (elemAlign < 16u) ? 16u : elemAlign;
	ch->stride = (elemSize + align - 1u) & ~(align - 1u);
	if (ch->stride == 0) { ch->stride = 16u; }
	ch->destroyEvent = destroyFn;
	ch->relocateEvent = relocateFn;

	bus.channels.Push(ch);
	bus.hashToChannel[typeHash] = id;
	return id;
}

EventHandle Events::AddSubscriber(U32 channelId, EventDetail::EventSubscriber&& sub)
{
	EventBusState& bus = Bus();
	if (channelId >= bus.channels.Size()) { return {}; }
	EventChannel* ch = bus.channels[channelId];
	if (!ch) { return {}; }

	const U64 subId = bus.nextSubscriberId.fetch_add(1, std::memory_order_relaxed);
	sub.id = subId;
	sub.isProjectScoped = bus.engineLocked;

	if (ch->dispatchDepth > 0)
	{
		ch->pendingAdds.Push(Move(sub));
	}
	else
	{
		ch->subscribers.Push(Move(sub));
	}

	return EventHandle{ channelId, subId };
}

void Events::Unsubscribe(EventHandle handle)
{
	if (!handle.Valid()) { return; }
	EventBusState& bus = Bus();
	if (handle.channelId >= bus.channels.Size()) { return; }
	EventChannel* ch = bus.channels[handle.channelId];
	if (!ch) { return; }

	for (U64 i = 0; i < ch->subscribers.Size(); ++i)
	{
		if (ch->subscribers[i].id == handle.subscriberId)
		{
			if (ch->dispatchDepth > 0)
			{
				ch->subscribers[i].invoke = nullptr;
				ch->hasTombstones = true;
			}
			else
			{
				ch->subscribers.RemoveSwap(i);
			}
			return;
		}
	}

	for (U64 i = 0; i < ch->pendingAdds.Size(); ++i)
	{
		if (ch->pendingAdds[i].id == handle.subscriberId)
		{
			ch->pendingAdds.RemoveSwap(i);
			return;
		}
	}
}

bool Events::HasSubscribersByChannel(U32 channelId) noexcept
{
	EventBusState& bus = Bus();
	if (channelId >= bus.channels.Size()) { return false; }
	const EventChannel* ch = bus.channels[channelId];
	return ch && (!ch->subscribers.Empty() || !ch->pendingAdds.Empty());
}

void Events::DispatchImmediate(U32 channelId, const void* eventPtr)
{
	EventBusState& bus = Bus();
	if (channelId >= bus.channels.Size()) { return; }
	EventChannel* ch = bus.channels[channelId];
	if (!ch || ch->subscribers.Empty()) { return; }

	const U64 count = ch->subscribers.Size();
	++ch->dispatchDepth;

	EventDetail::EventSubscriber* subs = ch->subscribers.Data();
	for (U64 i = 0; i < count; ++i)
	{
		if (EventDetail::InvokeFn fn = subs[i].invoke)
		{
			fn(subs[i].storage, eventPtr);
		}
	}

	--ch->dispatchDepth;
	ch->CompactIfNeeded();
}

void* Events::AllocateQueuedSlot(U32 channelId)
{
	EventChannel* ch = Bus().channels[channelId];
	const U64 offset = static_cast<U64>(ch->writeCount) * ch->stride;
	const U64 required = offset + ch->stride;
	if (ch->writeQueue.Size() < required)
	{
		if (ch->writeQueue.Capacity() < required)
		{
			const U64 nextCap = (ch->writeQueue.Capacity() == 0) ? (static_cast<U64>(ch->stride) * 16u) : (ch->writeQueue.Capacity() * 2u);
			const U64 allocCap = (nextCap > required) ? nextCap : required;
			if (ch->relocateEvent && ch->writeCount > 0)
			{
				Vector<U8> newBuf;
				newBuf.Reserve(allocCap);
				newBuf.Resize(required);
				U8* oldBase = ch->writeQueue.Data();
				U8* newBase = newBuf.Data();
				for (U32 i = 0; i < ch->writeCount; ++i)
				{
					const U64 byteOff = static_cast<U64>(i) * ch->stride;
					ch->relocateEvent(newBase + byteOff, oldBase + byteOff);
				}
				ch->writeQueue = Move(newBuf);
			}
			else
			{
				ch->writeQueue.Reserve(allocCap);
				ch->writeQueue.Resize(required);
			}
		}
		else
		{
			ch->writeQueue.Resize(required);
		}
	}
	++ch->writeCount;
	if (!ch->markedDirty)
	{
		Bus().MarkDirty(ch);
	}
	return ch->writeQueue.Data() + offset;
}

void Events::LockChannelQueue(U32 channelId)
{
	Bus().channels[channelId]->LockQueue();
}

void* Events::AllocateQueuedSlotLocked(U32 channelId)
{
	return AllocateQueuedSlot(channelId);
}

void Events::UnlockChannelQueue(U32 channelId)
{
	Bus().channels[channelId]->UnlockQueue();
}

void Events::FlushChannel(U32 channelId)
{
	EventBusState& bus = Bus();
	if (channelId >= bus.channels.Size()) { return; }
	EventChannel* ch = bus.channels[channelId];
	if (!ch) { return; }

	ch->LockQueue();
	const U32 count = ch->writeCount;
	if (count == 0)
	{
		ch->markedDirty = false;
		ch->UnlockQueue();
		return;
	}

	Vector<U8> localBuf = Move(ch->writeQueue);
	ch->writeQueue = Move(ch->readQueue);
	ch->writeQueue.Clear();
	ch->writeCount = 0;
	ch->markedDirty = false;
	ch->UnlockQueue();

	const U64 subCount = ch->subscribers.Size();
	if (subCount > 0)
	{
		++ch->dispatchDepth;
		EventDetail::EventSubscriber* subs = ch->subscribers.Data();
		const U8* base = localBuf.Data();

		for (U32 e = 0; e < count; ++e)
		{
			const void* evPtr = base + static_cast<U64>(e) * ch->stride;
			for (U64 s = 0; s < subCount; ++s)
			{
				if (EventDetail::InvokeFn fn = subs[s].invoke)
				{
					fn(subs[s].storage, evPtr);
				}
			}
		}

		--ch->dispatchDepth;
		ch->CompactIfNeeded();
	}

	ch->DestroyQueueBuffer(localBuf, count);
	ch->LockQueue();
	ch->readQueue = Move(localBuf);
	ch->UnlockQueue();
}

void Events::Flush()
{
	EventBusState& bus = Bus();

	while (bus.dirtyLock.test_and_set(std::memory_order_acquire)) { _mm_pause(); }
	if (bus.dirtyChannels.Empty())
	{
		bus.dirtyLock.clear(std::memory_order_release);
		return;
	}
	bus.flushScratch.Clear();
	for (U32 chId : bus.dirtyChannels)
	{
		bus.flushScratch.Push(chId);
	}
	bus.dirtyChannels.Clear();
	bus.dirtyLock.clear(std::memory_order_release);

	for (U32 chId : bus.flushScratch)
	{
		FlushChannel(chId);
	}
}

void Events::ClearQueues()
{
	EventBusState& bus = Bus();
	while (bus.dirtyLock.test_and_set(std::memory_order_acquire)) { _mm_pause(); }
	bus.dirtyChannels.Clear();
	bus.dirtyLock.clear(std::memory_order_release);

	for (EventChannel* ch : bus.channels)
	{
		if (!ch) { continue; }
		ch->LockQueue();
		ch->DestroyQueueBuffer(ch->writeQueue, ch->writeCount);
		ch->writeCount = 0;
		ch->markedDirty = false;
		ch->UnlockQueue();
	}
}
