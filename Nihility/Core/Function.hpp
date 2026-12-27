#pragma once

#include "Defines.hpp"

#include <cstddef>
#include <cstdlib>
#include <memory>

template <typename Signature, U64 InlineSize = 128>
class Function;

template <typename Ret, typename... Args, U64 InlineSize>
class Function<Ret(Args...), InlineSize>
{
	enum class Op { Destroy, Move };

	using InvokeFn = Ret(*)(void*, Args&&...);
	using ManagerFn = void (*)(void* destState, void* srcState, void* destSbo, void* srcSbo, Op op);

	static Ret EmptyInvoke(void*, Args&&...)
	{
		if constexpr (!IsVoid<Ret>)
		{
			BreakPoint;
			if constexpr (IsDefaultConstructible<Ret>)
			{
				return Ret{};
			}
			else
			{
				std::abort();
			}
		}
	}

public:
	Function() = default;
	Function(NullPointer) noexcept {}

	template <typename T>
		requires (!SameAs<Decayed<T>, Function>) &&
		IsInvocableR<Ret, Decayed<T>&, Args...>
	Function(T&& callable)
	{
		using DecayedT = Decayed<T>;

		if constexpr (IsPointer<DecayedT> || IsMemberPointer<DecayedT>)
		{
			if (!callable) { return; }
		}

		if constexpr (IsEmpty<DecayedT> && IsTriviallyDefaultConstructible<DecayedT>)
		{
			invoke = &InvokeCallable<DecayedT>;
			return;
		}

		invoke = &InvokeCallable<DecayedT>;
		manager = &Manage<DecayedT>;

		if constexpr (IsInline<DecayedT>())
		{
			std::construct_at(reinterpret_cast<DecayedT*>(sboBuffer), Forward<T>(callable));
			state = sboBuffer;
		}
		else
		{
			state = new DecayedT(Forward<T>(callable));
		}
	}

	~Function()
	{
		if (manager)
		{
			manager(nullptr, state, nullptr, nullptr, Op::Destroy);
		}
	}

	Function(const Function&) = delete;
	Function& operator=(const Function&) = delete;

	Function(Function&& other) noexcept : invoke(other.invoke), manager(other.manager)
	{
		if (manager)
		{
			manager(&state, other.state, sboBuffer, nullptr, Op::Move);
			other.manager = nullptr;
			other.state = nullptr;
		}
		other.invoke = &EmptyInvoke;
	}

	Function& operator=(Function&& other) noexcept
	{
		if (this != &other)
		{
			this->~Function();
			std::construct_at(this, Move(other));
		}
		return *this;
	}

	Function& operator=(NullPointer) noexcept
	{
		this->~Function();
		invoke = &EmptyInvoke;
		manager = nullptr;
		state = nullptr;

		return *this;
	}

	NH_NODISCARD bool IsValid() const noexcept
	{
		return invoke != &EmptyInvoke;
	}

	NH_NODISCARD explicit operator bool() const noexcept
	{
		return IsValid();
	}

	NH_NODISCARD const void* CodeAddress() const noexcept
	{
		if (manager) { return reinterpret_cast<const void*>(manager); }
		return (invoke != &EmptyInvoke) ? reinterpret_cast<const void*>(invoke) : nullptr;
	}

	Ret operator()(Args... args) const
	{
		return invoke(state, Forward<Args>(args)...);
	}

private:
	template <typename T>
	static constexpr bool IsInline()
	{
		return sizeof(T) <= InlineSize &&
			alignof(T) <= alignof(std::max_align_t) &&
			IsNothrowMoveConstructible<T>;
	}

	template <typename T>
	static void Manage(void* destState, void* srcState, void* destSbo, void* srcSbo, Op op)
	{
		T* src = static_cast<T*>(srcState);
		switch (op)
		{
		case Op::Destroy: {
			if constexpr (IsInline<T>()) { std::destroy_at(src); }
			else { delete src; }
		} break;
		case Op::Move: {
			if constexpr (IsInline<T>())
			{
				std::construct_at(static_cast<T*>(destSbo), Move(*src));
				std::destroy_at(src);
				*static_cast<void**>(destState) = destSbo;
			}
			else
			{
				*static_cast<void**>(destState) = src;
			}
		} break;
		}
	}

	template <typename T>
	static Ret InvokeCallable(void* state, Args&&... args)
	{
		if constexpr (IsEmpty<T> && IsTriviallyDefaultConstructible<T>)
		{
			T stateless{};
			if constexpr (IsVoid<Ret>)
			{
				Invoke(stateless, Forward<Args>(args)...);
			}
			else
			{
				return Invoke(stateless, Forward<Args>(args)...);
			}
		}
		else
		{
			if constexpr (IsVoid<Ret>)
			{
				Invoke(*static_cast<T*>(state), Forward<Args>(args)...);
			}
			else
			{
				return Invoke(*static_cast<T*>(state), Forward<Args>(args)...);
			}
		}
	}

	InvokeFn invoke = &EmptyInvoke;
	ManagerFn manager = nullptr;

	void* state = nullptr;

	alignas(std::max_align_t) std::byte sboBuffer[InlineSize];
};