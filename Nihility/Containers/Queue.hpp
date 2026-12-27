#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"

template <class Type>
struct Queue
{
	using ValueType = Type;

	constexpr Queue() noexcept = default;
	explicit Queue(U64 capacity);
	Queue(const Queue& other) requires CopyConstructible<Type>;
	Queue(Queue&& other) noexcept;

	Queue& operator=(const Queue& other) requires CopyConstructible<Type>;
	Queue& operator=(Queue&& other) noexcept;

	~Queue();
	void Destroy() noexcept;
	void Clear() noexcept;

	Type& Push(const Type& value) requires CopyConstructible<Type>;
	Type& Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>);

	template <class... Parameters>
	Type& Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>);

	template <class Self>
	NH_NODISCARD constexpr auto&& Front(this Self&& self) noexcept
	{
		if (self.Empty()) { BreakPoint; }
		return ForwardLike<Self>(self.array[self.head & self.capacityMask]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Peek(this Self&& self) noexcept
	{
		return Forward<Self>(self).Front();
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Back(this Self&& self) noexcept
	{
		if (self.Empty()) { BreakPoint; }
		return ForwardLike<Self>(self.array[(self.tail - 1) & self.capacityMask]);
	}

	void Pop() noexcept;
	bool Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>);

	void Reserve(U64 minCapacity);

	NH_NODISCARD constexpr U64 Capacity() const noexcept { return capacity; }
	NH_NODISCARD constexpr U64 Size() const noexcept { return tail - head; }
	NH_NODISCARD constexpr bool Empty() const noexcept { return tail == head; }
	NH_NODISCARD constexpr bool Full() const noexcept { return (tail - head) == capacity; }

private:
	void GrowFor(U64 minCapacity);

	U64 capacity = 0;
	U64 capacityMask = 0;
	U64 head = 0;
	U64 tail = 0;
	Type* array = nullptr;
};

template <class Type>
inline Queue<Type>::Queue(U64 cap)
{
	if (cap > 0)
	{
		Reserve(cap);
	}
}

template <class Type>
inline Queue<Type>::Queue(const Queue& other)
	requires CopyConstructible<Type>
{
	const U64 count = other.Size();
	if (count > 0)
	{
		Reserve(count);
		for (U64 i = 0; i < count; ++i)
		{
			Construct<Type>(array + i, other.array[(other.head + i) & other.capacityMask]);
		}
		head = 0;
		tail = count;
	}
}

template <class Type>
inline Queue<Type>::Queue(Queue&& other) noexcept
	: capacity(other.capacity), capacityMask(other.capacityMask), head(other.head), tail(other.tail), array(other.array)
{
	other.capacity = 0;
	other.capacityMask = 0;
	other.head = 0;
	other.tail = 0;
	other.array = nullptr;
}

template <class Type>
inline Queue<Type>& Queue<Type>::operator=(const Queue& other)
	requires CopyConstructible<Type>
{
	if (this == &other) { return *this; }

	Clear();
	const U64 count = other.Size();
	if (count > capacity)
	{
		FreeElements(array);
		array = nullptr;
		capacity = 0;
		capacityMask = 0;
		Reserve(count);
	}

	for (U64 i = 0; i < count; ++i)
	{
		Construct<Type>(array + i, other.array[(other.head + i) & other.capacityMask]);
	}
	head = 0;
	tail = count;

	return *this;
}

template <class Type>
inline Queue<Type>& Queue<Type>::operator=(Queue&& other) noexcept
{
	if (this == &other) { return *this; }

	Destroy();
	capacity = other.capacity;
	capacityMask = other.capacityMask;
	head = other.head;
	tail = other.tail;
	array = other.array;

	other.capacity = 0;
	other.capacityMask = 0;
	other.head = 0;
	other.tail = 0;
	other.array = nullptr;

	return *this;
}

template <class Type>
inline Queue<Type>::~Queue()
{
	Destroy();
}

template <class Type>
inline void Queue<Type>::Destroy() noexcept
{
	Clear();
	if (array)
	{
		FreeElements(array);
		array = nullptr;
	}
	capacity = 0;
	capacityMask = 0;
}

template <class Type>
inline void Queue<Type>::Clear() noexcept
{
	if constexpr (!IsTriviallyDestructible<Type>)
	{
		for (U64 i = head; i < tail; ++i)
		{
			array[i & capacityMask].~Type();
		}
	}
	head = 0;
	tail = 0;
}

template <class Type>
inline void Queue<Type>::GrowFor(U64 minCapacity)
{
	if (minCapacity <= capacity) { return; }

	U64 grown = (capacity == 0) ? 8ULL : (capacity * 2ULL);
	if (grown < minCapacity) { grown = minCapacity; }
	Reserve(grown);
}

template <class Type>
inline Type& Queue<Type>::Push(const Type& value)
	requires CopyConstructible<Type>
{
	if (Full()) { GrowFor(capacity + 1); }

	Type& slot = Construct<Type>(array + (tail & capacityMask), value);
	++tail;
	return slot;
}

template <class Type>
inline Type& Queue<Type>::Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>)
{
	if (Full()) { GrowFor(capacity + 1); }

	Type& slot = Construct<Type>(array + (tail & capacityMask), Move(value));
	++tail;
	return slot;
}

template <class Type>
template <class... Parameters>
inline Type& Queue<Type>::Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>)
{
	if (Full()) { GrowFor(capacity + 1); }

	Type& slot = Construct<Type, Parameters...>(array + (tail & capacityMask), Forward<Parameters>(parameters)...);
	++tail;
	return slot;
}

template <class Type>
inline void Queue<Type>::Pop() noexcept
{
	if (Empty()) { return; }

	if constexpr (!IsTriviallyDestructible<Type>)
	{
		array[head & capacityMask].~Type();
	}
	++head;
	if (head == tail)
	{
		head = 0;
		tail = 0;
	}
}

template <class Type>
inline bool Queue<Type>::Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>)
{
	if (Empty()) { return false; }

	Type& elem = array[head & capacityMask];
	outValue = Move(elem);
	if constexpr (!IsTriviallyDestructible<Type>)
	{
		elem.~Type();
	}
	++head;
	if (head == tail)
	{
		head = 0;
		tail = 0;
	}
	return true;
}

template <class Type>
inline void Queue<Type>::Reserve(U64 minCapacity)
{
	const U64 targetCap = BitCeiling(minCapacity < 8ULL ? 8ULL : minCapacity);
	if (targetCap <= capacity) { return; }

	Type* newArray = AllocateElements<Type>(targetCap);
	const U64 count = Size();

	if (array && count > 0)
	{
		const U64 startIdx = head & capacityMask;
		const U64 firstRun = capacity - startIdx;
		if (count <= firstRun)
		{
			RelocateElements(newArray, array + startIdx, count);
		}
		else
		{
			RelocateElements(newArray, array + startIdx, firstRun);
			RelocateElements(newArray + firstRun, array, count - firstRun);
		}
	}

	FreeElements(array);
	array = newArray;
	capacity = targetCap;
	capacityMask = targetCap - 1;
	head = 0;
	tail = count;
}

