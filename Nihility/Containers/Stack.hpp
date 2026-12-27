#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"

template <class Type>
struct Stack
{
	using ValueType = Type;

	constexpr Stack() noexcept = default;
	explicit Stack(U64 capacity);
	Stack(const Stack& other) requires CopyConstructible<Type>;
	Stack(Stack&& other) noexcept;

	Stack& operator=(const Stack& other) requires CopyConstructible<Type>;
	Stack& operator=(Stack&& other) noexcept;

	~Stack();
	void Destroy() noexcept;
	void Clear() noexcept;

	Type& Push(const Type& value) requires CopyConstructible<Type>;
	Type& Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>);

	template <class... Parameters>
	Type& Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>);

	template <class Self>
	NH_NODISCARD constexpr auto&& Peek(this Self&& self) noexcept
	{
		if (self.size == 0) { BreakPoint; }
		return ForwardLike<Self>(self.array[self.size - 1]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Top(this Self&& self) noexcept
	{
		return Forward<Self>(self).Peek();
	}

	void Pop() noexcept;
	bool Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>);

	void Reserve(U64 newCapacity);

	NH_NODISCARD constexpr U64 Capacity() const noexcept { return capacity; }
	NH_NODISCARD constexpr U64 Size() const noexcept { return size; }
	NH_NODISCARD constexpr bool Empty() const noexcept { return size == 0; }
	NH_NODISCARD constexpr bool Full() const noexcept { return size == capacity; }

private:
	void GrowFor(U64 minCapacity);

	U64 size = 0;
	U64 capacity = 0;
	Type* array = nullptr;
};

template <class Type>
inline Stack<Type>::Stack(U64 cap)
{
	if (cap > 0)
	{
		array = AllocateElements<Type>(cap);
		capacity = cap;
	}
}

template <class Type>
inline Stack<Type>::Stack(const Stack& other)
	requires CopyConstructible<Type>
{
	if (other.size > 0)
	{
		array = AllocateElements<Type>(other.size);
		capacity = other.size;
		size = other.size;
		CopyData(array, other.array, size);
	}
}

template <class Type>
inline Stack<Type>::Stack(Stack&& other) noexcept
	: size(other.size), capacity(other.capacity), array(other.array)
{
	other.size = 0;
	other.capacity = 0;
	other.array = nullptr;
}

template <class Type>
inline Stack<Type>& Stack<Type>::operator=(const Stack& other)
	requires CopyConstructible<Type>
{
	if (this == &other) { return *this; }

	Clear();
	if (other.size > capacity)
	{
		FreeElements(array);
		array = AllocateElements<Type>(other.size);
		capacity = other.size;
	}

	if (other.size > 0)
	{
		CopyData(array, other.array, other.size);
		size = other.size;
	}

	return *this;
}

template <class Type>
inline Stack<Type>& Stack<Type>::operator=(Stack&& other) noexcept
{
	if (this == &other) { return *this; }

	Destroy();
	size = other.size;
	capacity = other.capacity;
	array = other.array;

	other.size = 0;
	other.capacity = 0;
	other.array = nullptr;

	return *this;
}

template <class Type>
inline Stack<Type>::~Stack()
{
	Destroy();
}

template <class Type>
inline void Stack<Type>::Destroy() noexcept
{
	if (array)
	{
		DestructElements(array, size);
		FreeElements(array);
		array = nullptr;
	}
	size = 0;
	capacity = 0;
}

template <class Type>
inline void Stack<Type>::Clear() noexcept
{
	if (array && size > 0)
	{
		DestructElements(array, size);
	}
	size = 0;
}

template <class Type>
inline void Stack<Type>::GrowFor(U64 minCapacity)
{
	if (minCapacity <= capacity) { return; }

	U64 grown = (capacity == 0) ? 8ULL : (capacity * 2ULL);
	if (grown < minCapacity) { grown = minCapacity; }
	Reserve(grown);
}

template <class Type>
inline Type& Stack<Type>::Push(const Type& value)
	requires CopyConstructible<Type>
{
	if (size == capacity)
	{
		if (array && &value >= array && &value < array + size)
		{
			U64 idx = static_cast<U64>(&value - array);
			GrowFor(size + 1);
			return Construct<Type>(array + size++, array[idx]);
		}
		GrowFor(size + 1);
	}

	return Construct<Type>(array + size++, value);
}

template <class Type>
inline Type& Stack<Type>::Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>)
{
	if (size == capacity)
	{
		if (array && &value >= array && &value < array + size)
		{
			U64 idx = static_cast<U64>(&value - array);
			GrowFor(size + 1);
			return Construct<Type>(array + size++, Move(array[idx]));
		}
		GrowFor(size + 1);
	}

	return Construct<Type>(array + size++, Move(value));
}

template <class Type>
template <class... Parameters>
inline Type& Stack<Type>::Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>)
{
	if (size == capacity) { GrowFor(size + 1); }
	return Construct<Type, Parameters...>(array + size++, Forward<Parameters>(parameters)...);
}

template <class Type>
inline void Stack<Type>::Pop() noexcept
{
	if (size > 0)
	{
		--size;
		if constexpr (!IsTriviallyDestructible<Type>)
		{
			array[size].~Type();
		}
	}
}

template <class Type>
inline bool Stack<Type>::Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>)
{
	if (size == 0) { return false; }

	--size;
	outValue = Move(array[size]);
	if constexpr (!IsTriviallyDestructible<Type>)
	{
		array[size].~Type();
	}
	return true;
}

template <class Type>
inline void Stack<Type>::Reserve(U64 newCapacity)
{
	if (newCapacity <= capacity) { return; }

	Type* newArray = AllocateElements<Type>(newCapacity);
	if (array)
	{
		RelocateElements(newArray, array, size);
		FreeElements(array);
	}

	array = newArray;
	capacity = newCapacity;
}

