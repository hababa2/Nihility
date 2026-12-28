#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

#include <cstring>
#include <memory>

struct WindowResizeEvent
{
	U32 width = 0;
	U32 height = 0;
};

struct ShaderReloadedEvent
{
	String virtualPath;
};

struct UILayoutReloadedEvent
{
	String virtualPath;
};

struct SceneLoadedEvent
{
	String sceneName;
	String virtualPath;
};

struct SceneUnloadedEvent
{
	String sceneName;
};

struct SceneTransitionStartedEvent
{
	String targetScene;
	U8 transitionType = 0;
};

struct SceneTransitionMidpointEvent
{
	String targetScene;
};

struct SceneTransitionFinishedEvent
{
	String sceneName;
};

struct GameSavedEvent
{
	String slotName;
	String sceneName;
};

struct GameLoadedEvent
{
	String slotName;
	String sceneName;
};

struct GamePausedEvent
{
};

struct GameResumedEvent
{
};

struct ProjectOpenedEvent
{
	String projectName;
};

struct ProjectClosedEvent
{
	String projectName;
};

struct EventHandle
{
	U32 channelId = U32_MAX;
	U64 subscriberId = 0;

	NH_NODISCARD bool Valid() const noexcept { return channelId != U32_MAX && subscriberId != 0; }
	NH_NODISCARD explicit operator bool() const noexcept { return Valid(); }
};

class ScopedEventSubscription
{
public:
	ScopedEventSubscription() = default;
	explicit ScopedEventSubscription(EventHandle h) noexcept : handle(h) {}
	~ScopedEventSubscription();

	ScopedEventSubscription(const ScopedEventSubscription&) = delete;
	ScopedEventSubscription& operator=(const ScopedEventSubscription&) = delete;

	ScopedEventSubscription(ScopedEventSubscription&& other) noexcept : handle(other.handle)
	{
		other.handle = {};
	}

	ScopedEventSubscription& operator=(ScopedEventSubscription&& other) noexcept;

	void Release();
	NH_NODISCARD bool Valid() const noexcept { return handle.Valid(); }
	NH_NODISCARD EventHandle Handle() const noexcept { return handle; }

private:
	EventHandle handle{};
};

namespace EventDetail
{
	template<typename T>
	consteval U64 EventTypeHash() noexcept
	{
#if defined(_MSC_VER)
		return Hashing::FNV1a64CStr(__FUNCSIG__);
#else
		return Hashing::FNV1a64CStr(__PRETTY_FUNCTION__);
#endif
	}

	using InvokeFn = void(*)(void* storage, const void* eventPtr);
	using DestroyEventFn = void(*)(void* eventPtr);
	using RelocateEventFn = void(*)(void* dst, void* src);

	enum class SubscriberOp : U8
	{
		Destroy = 0,
		Move
	};

	using ManageFn = void(*)(void* dstStorage, void* srcStorage, SubscriberOp op);

	inline constexpr U64 SubscriberSboSize = 32;
	inline constexpr U64 SubscriberSboAlign = 16;

	struct alignas(16) EventSubscriber
	{
		InvokeFn invoke = nullptr;
		ManageFn manage = nullptr;
		U64 id = 0;
		bool isProjectScoped = false;
		alignas(SubscriberSboAlign) U8 storage[SubscriberSboSize]{};

		EventSubscriber() = default;

		~EventSubscriber()
		{
			if (manage) { manage(nullptr, storage, SubscriberOp::Destroy); }
		}

		EventSubscriber(const EventSubscriber&) = delete;
		EventSubscriber& operator=(const EventSubscriber&) = delete;

		EventSubscriber(EventSubscriber&& other) noexcept
			: invoke(other.invoke), manage(other.manage), id(other.id), isProjectScoped(other.isProjectScoped)
		{
			if (manage)
			{
				manage(storage, other.storage, SubscriberOp::Move);
				other.manage = nullptr;
			}
			else
			{
				std::memcpy(storage, other.storage, SubscriberSboSize);
			}
			other.invoke = nullptr;
			other.id = 0;
		}

		EventSubscriber& operator=(EventSubscriber&& other) noexcept
		{
			if (this != &other)
			{
				if (manage) { manage(nullptr, storage, SubscriberOp::Destroy); }
				invoke = other.invoke;
				manage = other.manage;
				id = other.id;
				isProjectScoped = other.isProjectScoped;
				if (manage)
				{
					manage(storage, other.storage, SubscriberOp::Move);
					other.manage = nullptr;
				}
				else
				{
					std::memcpy(storage, other.storage, SubscriberSboSize);
				}
				other.invoke = nullptr;
				other.id = 0;
			}
			return *this;
		}
	};

	template<typename EventT>
	void DestroyEventImpl(void* ptr)
	{
		std::destroy_at(static_cast<EventT*>(ptr));
	}

	template<typename EventT>
	void RelocateEventImpl(void* dst, void* src)
	{
		std::construct_at(static_cast<EventT*>(dst), Move(*static_cast<EventT*>(src)));
		std::destroy_at(static_cast<EventT*>(src));
	}

	template<typename EventT>
	void InvokeFreeFn(void* storage, const void* eventPtr)
	{
		using FnPtr = void(*)(const EventT&);
		FnPtr fn = nullptr;
		std::memcpy(&fn, storage, sizeof(FnPtr));
		fn(*static_cast<const EventT*>(eventPtr));
	}

	template<typename EventT, typename Obj>
	struct MemberBinding
	{
		Obj* instance;
		void (Obj::*method)(const EventT&);
	};

	template<typename EventT, typename Obj>
	void InvokeMemberFn(void* storage, const void* eventPtr)
	{
		MemberBinding<EventT, Obj> binding{};
		std::memcpy(&binding, storage, sizeof(binding));
		(binding.instance->*binding.method)(*static_cast<const EventT*>(eventPtr));
	}

	template<typename EventT, typename Obj>
	struct ConstMemberBinding
	{
		const Obj* instance;
		void (Obj::*method)(const EventT&) const;
	};

	template<typename EventT, typename Obj>
	void InvokeConstMemberFn(void* storage, const void* eventPtr)
	{
		ConstMemberBinding<EventT, Obj> binding{};
		std::memcpy(&binding, storage, sizeof(binding));
		(binding.instance->*binding.method)(*static_cast<const EventT*>(eventPtr));
	}

	template<typename EventT, typename Fn>
	inline constexpr bool FitsInlineSbo = (sizeof(Fn) <= SubscriberSboSize) && (alignof(Fn) <= SubscriberSboAlign);

	template<typename EventT, typename Fn>
	void InvokeInlineCallable(void* storage, const void* eventPtr)
	{
		(*reinterpret_cast<Fn*>(storage))(*static_cast<const EventT*>(eventPtr));
	}

	template<typename EventT, typename Fn>
	void InvokeHeapCallable(void* storage, const void* eventPtr)
	{
		Fn* ptr = nullptr;
		std::memcpy(&ptr, storage, sizeof(Fn*));
		(*ptr)(*static_cast<const EventT*>(eventPtr));
	}

	template<typename Fn>
	void ManageInlineCallable(void* dst, void* src, SubscriberOp op)
	{
		if (op == SubscriberOp::Destroy)
		{
			std::destroy_at(reinterpret_cast<Fn*>(src));
		}
		else if (op == SubscriberOp::Move)
		{
			std::construct_at(reinterpret_cast<Fn*>(dst), Move(*reinterpret_cast<Fn*>(src)));
			std::destroy_at(reinterpret_cast<Fn*>(src));
		}
	}

	template<typename Fn>
	void ManageHeapCallable(void* dst, void* src, SubscriberOp op)
	{
		Fn* ptr = nullptr;
		std::memcpy(&ptr, src, sizeof(Fn*));
		if (op == SubscriberOp::Destroy)
		{
			delete ptr;
		}
		else if (op == SubscriberOp::Move)
		{
			std::memcpy(dst, &ptr, sizeof(Fn*));
			Fn* nullPtr = nullptr;
			std::memcpy(src, &nullPtr, sizeof(Fn*));
		}
	}
}

class NH_API Events
{
public:
	static bool Initialize();
	static void Shutdown();

	static void LockEngineSubscribers();
	static void UnloadProjectSubscribers();

	template<typename EventT>
	static U32 ChannelId() noexcept
	{
		using T = Decayed<EventT>;
		static const U32 id = ResolveChannel(
			EventDetail::EventTypeHash<T>(),
			static_cast<U32>(sizeof(T)),
			static_cast<U32>(alignof(T)),
			IsTriviallyDestructible<T> ? nullptr : &EventDetail::DestroyEventImpl<T>,
			IsTriviallyCopyable<T> ? nullptr : &EventDetail::RelocateEventImpl<T>
		);
		return id;
	}

	template<typename EventT>
	static EventHandle Subscribe(void(*fn)(const Decayed<EventT>&))
	{
		using T = Decayed<EventT>;
		if (!fn) { return {}; }
		EventDetail::EventSubscriber sub{};
		sub.invoke = &EventDetail::InvokeFreeFn<T>;
		sub.manage = nullptr;
		std::memcpy(sub.storage, &fn, sizeof(fn));
		return AddSubscriber(ChannelId<T>(), Move(sub));
	}

	template<typename EventT, typename Obj>
	static EventHandle Subscribe(Obj* instance, void (Obj::*method)(const Decayed<EventT>&))
	{
		using T = Decayed<EventT>;
		using Binding = EventDetail::MemberBinding<T, Obj>;
		static_assert(sizeof(Binding) <= EventDetail::SubscriberSboSize, "Member delegate exceeds SBO");
		if (!instance || !method) { return {}; }
		EventDetail::EventSubscriber sub{};
		sub.invoke = &EventDetail::InvokeMemberFn<T, Obj>;
		sub.manage = nullptr;
		Binding b{ instance, method };
		std::memcpy(sub.storage, &b, sizeof(b));
		return AddSubscriber(ChannelId<T>(), Move(sub));
	}

	template<typename EventT, typename Obj>
	static EventHandle Subscribe(const Obj* instance, void (Obj::*method)(const Decayed<EventT>&) const)
	{
		using T = Decayed<EventT>;
		using Binding = EventDetail::ConstMemberBinding<T, Obj>;
		static_assert(sizeof(Binding) <= EventDetail::SubscriberSboSize, "Const member delegate exceeds SBO");
		if (!instance || !method) { return {}; }
		EventDetail::EventSubscriber sub{};
		sub.invoke = &EventDetail::InvokeConstMemberFn<T, Obj>;
		sub.manage = nullptr;
		Binding b{ instance, method };
		std::memcpy(sub.storage, &b, sizeof(b));
		return AddSubscriber(ChannelId<T>(), Move(sub));
	}

	template<typename EventT, typename Fn>
		requires IsInvocable<Decayed<Fn>&, const Decayed<EventT>&> && (!IsPointer<Decayed<Fn>>)
	static EventHandle Subscribe(Fn&& callable)
	{
		using T = Decayed<EventT>;
		using DecayedFn = Decayed<Fn>;

		EventDetail::EventSubscriber sub{};
		if constexpr (EventDetail::FitsInlineSbo<T, DecayedFn>)
		{
			sub.invoke = &EventDetail::InvokeInlineCallable<T, DecayedFn>;
			std::construct_at(reinterpret_cast<DecayedFn*>(sub.storage), Forward<Fn>(callable));
			if constexpr (IsTriviallyCopyable<DecayedFn> && IsTriviallyDestructible<DecayedFn>)
			{
				sub.manage = nullptr;
			}
			else
			{
				sub.manage = &EventDetail::ManageInlineCallable<DecayedFn>;
			}
		}
		else
		{
			sub.invoke = &EventDetail::InvokeHeapCallable<T, DecayedFn>;
			sub.manage = &EventDetail::ManageHeapCallable<DecayedFn>;
			DecayedFn* heapFn = new DecayedFn(Forward<Fn>(callable));
			std::memcpy(sub.storage, &heapFn, sizeof(DecayedFn*));
		}

		return AddSubscriber(ChannelId<T>(), Move(sub));
	}

	template<typename EventT, typename... Args>
	NH_NODISCARD static ScopedEventSubscription SubscribeScoped(Args&&... args)
	{
		return ScopedEventSubscription(Subscribe<EventT>(Forward<Args>(args)...));
	}

	static void Unsubscribe(EventHandle handle);

	template<typename EventT>
	NH_NODISCARD static bool HasSubscribers() noexcept
	{
		return HasSubscribersByChannel(ChannelId<EventT>());
	}

	template<typename EventT>
	static void Emit(const EventT& event)
	{
		DispatchImmediate(ChannelId<EventT>(), &event);
	}

	template<typename EventT, typename... Args>
	static void EmplaceEmit(Args&&... args)
	{
		using T = Decayed<EventT>;
		const U32 ch = ChannelId<T>();
		if (!HasSubscribersByChannel(ch)) { return; }
		T ev{ Forward<Args>(args)... };
		DispatchImmediate(ch, &ev);
	}

	template<typename EventT>
	static void Enqueue(const EventT& event)
	{
		using T = Decayed<EventT>;
		const U32 ch = ChannelId<T>();
		LockChannelQueue(ch);
		void* slot = AllocateQueuedSlotLocked(ch);
		std::construct_at(static_cast<T*>(slot), event);
		UnlockChannelQueue(ch);
	}

	template<typename EventT>
	static void Enqueue(EventT&& event)
	{
		using T = Decayed<EventT>;
		const U32 ch = ChannelId<T>();
		LockChannelQueue(ch);
		void* slot = AllocateQueuedSlotLocked(ch);
		std::construct_at(static_cast<T*>(slot), Forward<EventT>(event));
		UnlockChannelQueue(ch);
	}

	template<typename EventT, typename... Args>
	static void EmplaceEnqueue(Args&&... args)
	{
		using T = Decayed<EventT>;
		const U32 ch = ChannelId<T>();
		LockChannelQueue(ch);
		void* slot = AllocateQueuedSlotLocked(ch);
		std::construct_at(static_cast<T*>(slot), Forward<Args>(args)...);
		UnlockChannelQueue(ch);
	}

	template<typename EventT, typename... Args>
	static void EnqueueThreadSafe(Args&&... args)
	{
		using T = Decayed<EventT>;
		const U32 ch = ChannelId<T>();
		LockChannelQueue(ch);
		void* slot = AllocateQueuedSlotLocked(ch);
		std::construct_at(static_cast<T*>(slot), Forward<Args>(args)...);
		UnlockChannelQueue(ch);
	}

	static void Flush();

	template<typename EventT>
	static void Flush()
	{
		FlushChannel(ChannelId<EventT>());
	}

	static void ClearQueues();

private:
	static U32 ResolveChannel(U64 typeHash, U32 elemSize, U32 elemAlign, EventDetail::DestroyEventFn destroyFn, EventDetail::RelocateEventFn relocateFn);
	static EventHandle AddSubscriber(U32 channelId, EventDetail::EventSubscriber&& sub);
	static bool HasSubscribersByChannel(U32 channelId) noexcept;
	static void DispatchImmediate(U32 channelId, const void* eventPtr);
	static void* AllocateQueuedSlot(U32 channelId);
	static void LockChannelQueue(U32 channelId);
	static void* AllocateQueuedSlotLocked(U32 channelId);
	static void UnlockChannelQueue(U32 channelId);
	static void FlushChannel(U32 channelId);

	STATIC_CLASS(Events);
};

inline ScopedEventSubscription::~ScopedEventSubscription()
{
	Release();
}

inline ScopedEventSubscription& ScopedEventSubscription::operator=(ScopedEventSubscription&& other) noexcept
{
	if (this != &other)
	{
		Release();
		handle = other.handle;
		other.handle = {};
	}
	return *this;
}

inline void ScopedEventSubscription::Release()
{
	if (handle.Valid())
	{
		Events::Unsubscribe(handle);
		handle = {};
	}
}
