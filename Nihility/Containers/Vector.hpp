#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"

#include <initializer_list>

template <class Type>
struct Vector
{
	using ValueType = Type;

	/// <summary>
	/// Creates an empty Vector with zero size and capacity
	/// </summary>
	constexpr Vector() noexcept = default;

	/// <summary>
	/// Creates an empty Vector with at least capacity elements reserved
	/// </summary>
	explicit Vector(U64 capacity);

	/// <summary>
	/// Creates a Vector with size copies of value
	/// </summary>
	Vector(U64 size, const Type& value) requires CopyConstructible<Type>;

	/// <summary>
	/// Creates a Vector from an initializer list
	/// </summary>
	Vector(std::initializer_list<Type> list) requires CopyConstructible<Type>;

	/// <summary>
	/// Copy constructor
	/// </summary>
	Vector(const Vector& other) requires CopyConstructible<Type>;

	/// <summary>
	/// Move constructor
	/// </summary>
	Vector(Vector&& other) noexcept;

	/// <summary>
	/// Copy assignment operator
	/// </summary>
	Vector& operator=(const Vector& other) requires CopyConstructible<Type>;

	/// <summary>
	/// Move assignment operator
	/// </summary>
	Vector& operator=(Vector&& other) noexcept;

	~Vector();

	/// <summary>
	/// Destroys all elements and frees backing storage (size = 0, capacity = 0)
	/// </summary>
	void Destroy() noexcept;

	/// <summary>
	/// Appends a copy of value to the back of the Vector
	/// </summary>
	Type& Push(const Type& value) requires CopyConstructible<Type>;

	/// <summary>
	/// Appends a moved value to the back of the Vector
	/// </summary>
	Type& Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>);

	/// <summary>
	/// Increases size by one without constructing an object at the new slot
	/// </summary>
	Type* PushEmpty();

	/// <summary>
	/// Constructs a new element in-place at the back of the Vector
	/// </summary>
	template <class... Parameters>
	Type& Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>);

	/// <summary>
	/// Replaces the element at index in-place using the given parameters
	/// </summary>
	template <Unsigned I, class... Parameters>
	Type& EmplaceAt(I index, Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>);

	/// <summary>
	/// Removes and destroys the last element
	/// </summary>
	void Pop() noexcept;

	/// <summary>
	/// Moves the last element into outValue and removes it
	/// </summary>
	bool Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>);

	/// <summary>
	/// Inserts a copy of value at index, shifting subsequent elements right
	/// </summary>
	template <Unsigned I>
	Type& Insert(I index, const Type& value) requires CopyConstructible<Type>;

	/// <summary>
	/// Inserts a moved value at index, shifting subsequent elements right
	/// </summary>
	template <Unsigned I>
	Type& Insert(I index, Type&& value);

	/// <summary>
	/// Inserts copies of all elements from other at index
	/// </summary>
	template <Unsigned I>
	void Insert(I index, const Vector& other) requires CopyConstructible<Type>;

	/// <summary>
	/// Moves all elements from other into index and destroys other
	/// </summary>
	template <Unsigned I>
	void Insert(I index, Vector&& other);

	/// <summary>
	/// Removes the element at index, preserving order
	/// </summary>
	void Remove(U64 index);

	/// <summary>
	/// Moves the element at index into outValue and removes it, preserving order
	/// </summary>
	void Remove(U64 index, Type& outValue);

	/// <summary>
	/// Removes the element at index in O(1) by moving the last element into its slot.
	/// Returns the old last index if swapped, or U64_MAX if index was already the last element.
	/// </summary>
	U64 RemoveSwap(U64 index);

	/// <summary>
	/// Moves the element at index into outValue and removes it in O(1) via swap with last.
	/// </summary>
	U64 RemoveSwap(U64 index, Type& outValue);

	/// <summary>
	/// Removes elements in the half-open range [index0, index1)
	/// </summary>
	void Erase(U64 index0, U64 index1);

	/// <summary>
	/// Moves elements in [index0, index1) into outErased and removes them from this Vector
	/// </summary>
	void Erase(U64 index0, U64 index1, Vector& outErased);

	/// <summary>
	/// Splits the Vector at index, moving [index, size) into outTail
	/// </summary>
	void Split(U64 index, Vector& outTail);

	/// <summary>
	/// Appends copies of all elements from other
	/// </summary>
	void Merge(const Vector& other) requires CopyConstructible<Type>;

	/// <summary>
	/// Appends moved elements from other and destroys other
	/// </summary>
	void Merge(Vector&& other);

	Vector& operator+=(const Vector& other) requires CopyConstructible<Type>;
	Vector& operator+=(Vector&& other);

	/// <summary>
	/// Copies all elements satisfying predicate into outMatches
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&> && CopyConstructible<Type>
	void SearchFor(Predicate&& predicate, Vector& outMatches) const;

	/// <summary>
	/// Collects indices of all elements satisfying predicate into outIndices
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&>
	void SearchForIndices(Predicate&& predicate, Vector<U64>& outIndices) const;

	/// <summary>
	/// Counts elements satisfying predicate
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&>
	NH_NODISCARD U64 SearchCount(Predicate&& predicate) const;

	/// <summary>
	/// Removes all elements satisfying predicate in O(N) while preserving order
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&>
	U64 RemoveAll(Predicate&& predicate);

	/// <summary>
	/// Moves all elements satisfying predicate into outRemoved and removes them from this Vector
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&>
	void RemoveAll(Predicate&& predicate, Vector& outRemoved);

	/// <summary>
	/// Finds the first element satisfying predicate and returns a pointer to it, or nullptr
	/// </summary>
	template <class Self, class Predicate>
		requires InvocableR<bool, Predicate&, const Type&>
	NH_NODISCARD auto* Find(this Self&& self, Predicate&& predicate);

	/// <summary>
	/// Inserts value at the first position where predicate(value, element) is true
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&, const Type&> && CopyConstructible<Type>
	U64 SortedInsert(Predicate&& predicate, const Type& value);

	/// <summary>
	/// Inserts moved value at the first position where predicate(value, element) is true
	/// </summary>
	template <class Predicate>
		requires InvocableR<bool, Predicate&, const Type&, const Type&>
	U64 SortedInsert(Predicate&& predicate, Type&& value);

	/// <summary>
	/// Ensures capacity is at least newCapacity without shrinking
	/// </summary>
	void Reserve(U64 newCapacity);

	/// <summary>
	/// Resizes the Vector, default-constructing new elements or destroying trailing elements
	/// </summary>
	void Resize(U64 newSize) requires DefaultConstructible<Type>;

	/// <summary>
	/// Resizes the Vector, copy-constructing new elements with value or destroying trailing elements
	/// </summary>
	void Resize(U64 newSize, const Type& value) requires CopyConstructible<Type>;

	/// <summary>
	/// Reallocates storage to exactly match current size
	/// </summary>
	void ShrinkToFit();

	/// <summary>
	/// Destroys all elements while retaining allocated capacity
	/// </summary>
	void Clear() noexcept;

	NH_NODISCARD bool Contains(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; };

	NH_NODISCARD U64 Count(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; };

	NH_NODISCARD U64 Find(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; };

	NH_NODISCARD U64 Index(const Type* value) const noexcept;

	NH_NODISCARD constexpr U64 Size() const noexcept { return size; }
	NH_NODISCARD constexpr U64 Capacity() const noexcept { return capacity; }
	NH_NODISCARD constexpr bool Empty() const noexcept { return size == 0; }
	NH_NODISCARD constexpr bool Full() const noexcept { return size == capacity; }

	template <class Self>
	NH_NODISCARD constexpr auto* Data(this Self&& self) noexcept
	{
		using RetPtr = Conditional<IsConst<RemoveReference<Self>>, const Type*, Type*>;
		return static_cast<RetPtr>(self.array);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Get(this Self&& self, U64 i) noexcept
	{
		if (i >= self.size) { BreakPoint; }
		return ForwardLike<Self>(self.array[i]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& operator[](this Self&& self, U64 i) noexcept
	{
		if (i >= self.size) { BreakPoint; }
		return ForwardLike<Self>(self.array[i]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Front(this Self&& self) noexcept
	{
		if (self.size == 0) { BreakPoint; }
		return ForwardLike<Self>(self.array[0]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Back(this Self&& self) noexcept
	{
		if (self.size == 0) { BreakPoint; }
		return ForwardLike<Self>(self.array[self.size - 1]);
	}

	NH_NODISCARD bool operator==(const Vector& other) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; };

	NH_NODISCARD Type* begin() noexcept { return array; }
	NH_NODISCARD Type* end() noexcept { return array + size; }
	NH_NODISCARD const Type* begin() const noexcept { return array; }
	NH_NODISCARD const Type* end() const noexcept { return array + size; }
	NH_NODISCARD const Type* cbegin() const noexcept { return array; }
	NH_NODISCARD const Type* cend() const noexcept { return array + size; }

private:
	void GrowFor(U64 minCapacity);

	U64 size = 0;
	U64 capacity = 0;
	Type* array = nullptr;
};

template <class Type>
inline Vector<Type>::Vector(U64 cap)
{
	if (cap > 0)
	{
		array = AllocateElements<Type>(cap);
		capacity = cap;
	}
}

template <class Type>
inline Vector<Type>::Vector(U64 count, const Type& value)
	requires CopyConstructible<Type>
{
	if (count > 0)
	{
		array = AllocateElements<Type>(count);
		capacity = count;
		size = count;
		for (U64 i = 0; i < count; ++i)
		{
			Construct<Type>(array + i, value);
		}
	}
}

template <class Type>
inline Vector<Type>::Vector(std::initializer_list<Type> list)
	requires CopyConstructible<Type>
{
	const U64 count = static_cast<U64>(list.size());
	if (count > 0)
	{
		array = AllocateElements<Type>(count);
		capacity = count;
		size = count;
		CopyData(array, list.begin(), count);
	}
}

template <class Type>
inline Vector<Type>::Vector(const Vector& other)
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
inline Vector<Type>::Vector(Vector&& other) noexcept
	: size(other.size), capacity(other.capacity), array(other.array)
{
	other.size = 0;
	other.capacity = 0;
	other.array = nullptr;
}

template <class Type>
inline Vector<Type>& Vector<Type>::operator=(const Vector& other)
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
inline Vector<Type>& Vector<Type>::operator=(Vector&& other) noexcept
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
inline Vector<Type>::~Vector()
{
	Destroy();
}

template <class Type>
inline void Vector<Type>::Destroy() noexcept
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
inline void Vector<Type>::GrowFor(U64 minCapacity)
{
	if (minCapacity <= capacity) { return; }

	U64 grown = (capacity == 0) ? 8ULL : (capacity * 2ULL);
	if (grown < minCapacity) { grown = minCapacity; }
	Reserve(grown);
}

template <class Type>
inline Type& Vector<Type>::Push(const Type& value)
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
inline Type& Vector<Type>::Push(Type&& value) noexcept(IsNothrowMoveConstructible<Type>)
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
inline Type* Vector<Type>::PushEmpty()
{
	if (size == capacity) { GrowFor(size + 1); }
	return array + size++;
}

template <class Type>
template <class... Parameters>
inline Type& Vector<Type>::Emplace(Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>)
{
	if (size == capacity) { GrowFor(size + 1); }
	return Construct<Type, Parameters...>(array + size++, Forward<Parameters>(parameters)...);
}

template <class Type>
template <Unsigned I, class... Parameters>
inline Type& Vector<Type>::EmplaceAt(I index, Parameters&&... parameters) noexcept(IsNothrowConstructible<Type, Parameters...>)
{
	const U64 idx = static_cast<U64>(index);
	if (idx >= size) { BreakPoint; }

	if constexpr (!IsTriviallyDestructible<Type>)
	{
		array[idx].~Type();
	}
	return Construct<Type, Parameters...>(array + idx, Forward<Parameters>(parameters)...);
}

template <class Type>
inline void Vector<Type>::Pop() noexcept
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
inline bool Vector<Type>::Pop(Type& outValue) noexcept(IsNothrowMoveAssignable<Type>)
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
template <Unsigned I>
inline Type& Vector<Type>::Insert(I index, const Type& value)
	requires CopyConstructible<Type>
{
	const U64 idx = static_cast<U64>(index);
	if (idx > size) { BreakPoint; }

	if (idx == size) { return Push(value); }

	Type copy(value);
	return Insert(idx, Move(copy));
}

template <class Type>
template <Unsigned I>
inline Type& Vector<Type>::Insert(I index, Type&& value)
{
	const U64 idx = static_cast<U64>(index);
	if (idx > size) { BreakPoint; }

	if (idx == size) { return Push(Move(value)); }

	if (size == capacity)
	{
		if (array && &value >= array && &value < array + size)
		{
			U64 aliasIdx = static_cast<U64>(&value - array);
			GrowFor(size + 1);
			return Insert(idx, Move(array[aliasIdx]));
		}
		GrowFor(size + 1);
	}

	if constexpr (IsTriviallyCopyable<Type>)
	{
		memmove(array + idx + 1, array + idx, (size - idx) * sizeof(Type));
		array[idx] = Move(value);
	}
	else
	{
		Construct<Type>(array + size, Move(array[size - 1]));
		for (U64 i = size - 1; i > idx; --i)
		{
			array[i] = Move(array[i - 1]);
		}
		array[idx] = Move(value);
	}

	++size;
	return array[idx];
}

template <class Type>
template <Unsigned I>
inline void Vector<Type>::Insert(I index, const Vector& other)
	requires CopyConstructible<Type>
{
	const U64 idx = static_cast<U64>(index);
	if (idx > size) { BreakPoint; }
	if (other.size == 0) { return; }

	if (this == &other)
	{
		Vector copy(other);
		Insert(idx, Move(copy));
		return;
	}

	const U64 count = other.size;
	GrowFor(size + count);

	if constexpr (IsTriviallyCopyable<Type>)
	{
		if (idx < size)
		{
			memmove(array + idx + count, array + idx, (size - idx) * sizeof(Type));
		}
		memcpy(array + idx, other.array, count * sizeof(Type));
	}
	else
	{
		for (U64 i = size; i > idx; --i)
		{
			const U64 src = i - 1;
			const U64 dst = src + count;
			if (dst >= size)
			{
				Construct<Type>(array + dst, Move(array[src]));
			}
			else
			{
				array[dst] = Move(array[src]);
			}
		}
		for (U64 i = 0; i < count; ++i)
		{
			const U64 dst = idx + i;
			if (dst >= size)
			{
				Construct<Type>(array + dst, other.array[i]);
			}
			else
			{
				array[dst] = other.array[i];
			}
		}
	}

	size += count;
}

template <class Type>
template <Unsigned I>
inline void Vector<Type>::Insert(I index, Vector&& other)
{
	const U64 idx = static_cast<U64>(index);
	if (idx > size) { BreakPoint; }
	if (other.size == 0 || this == &other) { return; }

	const U64 count = other.size;
	GrowFor(size + count);

	if constexpr (IsTriviallyCopyable<Type>)
	{
		if (idx < size)
		{
			memmove(array + idx + count, array + idx, (size - idx) * sizeof(Type));
		}
		memcpy(array + idx, other.array, count * sizeof(Type));
	}
	else
	{
		for (U64 i = size; i > idx; --i)
		{
			const U64 src = i - 1;
			const U64 dst = src + count;
			if (dst >= size)
			{
				Construct<Type>(array + dst, Move(array[src]));
			}
			else
			{
				array[dst] = Move(array[src]);
			}
		}
		for (U64 i = 0; i < count; ++i)
		{
			const U64 dst = idx + i;
			if (dst >= size)
			{
				Construct<Type>(array + dst, Move(other.array[i]));
			}
			else
			{
				array[dst] = Move(other.array[i]);
			}
		}
	}

	size += count;
	other.Destroy();
}

template <class Type>
inline void Vector<Type>::Remove(U64 index)
{
	if (index >= size) { BreakPoint; return; }

	const U64 tailCount = size - index - 1;
	if constexpr (IsTriviallyCopyable<Type>)
	{
		if (tailCount > 0)
		{
			memmove(array + index, array + index + 1, tailCount * sizeof(Type));
		}
	}
	else
	{
		for (U64 i = index; i + 1 < size; ++i)
		{
			array[i] = Move(array[i + 1]);
		}
		if constexpr (!IsTriviallyDestructible<Type>)
		{
			array[size - 1].~Type();
		}
	}

	--size;
}

template <class Type>
inline void Vector<Type>::Remove(U64 index, Type& outValue)
{
	if (index >= size) { BreakPoint; return; }

	outValue = Move(array[index]);
	Remove(index);
}

template <class Type>
inline U64 Vector<Type>::RemoveSwap(U64 index)
{
	if (index >= size) { BreakPoint; return U64_MAX; }

	const U64 last = size - 1;
	if (index < last)
	{
		array[index] = Move(array[last]);
		if constexpr (!IsTriviallyDestructible<Type>)
		{
			array[last].~Type();
		}
		--size;
		return last;
	}

	if constexpr (!IsTriviallyDestructible<Type>)
	{
		array[last].~Type();
	}
	--size;
	return U64_MAX;
}

template <class Type>
inline U64 Vector<Type>::RemoveSwap(U64 index, Type& outValue)
{
	if (index >= size) { BreakPoint; return U64_MAX; }

	outValue = Move(array[index]);
	return RemoveSwap(index);
}

template <class Type>
inline void Vector<Type>::Erase(U64 index0, U64 index1)
{
	if (index0 >= index1 || index0 >= size) { return; }
	if (index1 > size) { index1 = size; }

	const U64 removed = index1 - index0;
	const U64 tailCount = size - index1;

	if constexpr (IsTriviallyCopyable<Type>)
	{
		if (tailCount > 0)
		{
			memmove(array + index0, array + index1, tailCount * sizeof(Type));
		}
	}
	else
	{
		for (U64 i = 0; i < tailCount; ++i)
		{
			array[index0 + i] = Move(array[index1 + i]);
		}
		DestructElements(array + (size - removed), removed);
	}

	size -= removed;
}

template <class Type>
inline void Vector<Type>::Erase(U64 index0, U64 index1, Vector& outErased)
{
	outErased.Clear();
	if (index0 >= index1 || index0 >= size) { return; }
	if (index1 > size) { index1 = size; }

	const U64 removed = index1 - index0;
	outErased.Reserve(removed);
	for (U64 i = index0; i < index1; ++i)
	{
		outErased.Push(Move(array[i]));
	}

	Erase(index0, index1);
}

template <class Type>
inline void Vector<Type>::Split(U64 index, Vector& outTail)
{
	outTail.Clear();
	if (index >= size) { return; }

	const U64 tailCount = size - index;
	outTail.Reserve(tailCount);
	for (U64 i = index; i < size; ++i)
	{
		outTail.Push(Move(array[i]));
	}

	DestructElements(array + index, tailCount);
	size = index;
}

template <class Type>
inline void Vector<Type>::Merge(const Vector& other)
	requires CopyConstructible<Type>
{
	if (other.size == 0) { return; }
	if (this == &other)
	{
		Vector copy(other);
		Merge(Move(copy));
		return;
	}

	GrowFor(size + other.size);
	CopyData(array + size, other.array, other.size);
	size += other.size;
}

template <class Type>
inline void Vector<Type>::Merge(Vector&& other)
{
	if (other.size == 0 || this == &other) { return; }

	GrowFor(size + other.size);
	RelocateElements(array + size, other.array, other.size);
	size += other.size;

	FreeElements(other.array);
	other.array = nullptr;
	other.size = 0;
	other.capacity = 0;
}

template <class Type>
inline Vector<Type>& Vector<Type>::operator+=(const Vector& other)
	requires CopyConstructible<Type>
{
	Merge(other);
	return *this;
}

template <class Type>
inline Vector<Type>& Vector<Type>::operator+=(Vector&& other)
{
	Merge(Move(other));
	return *this;
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&> && CopyConstructible<Type>
inline void Vector<Type>::SearchFor(Predicate&& predicate, Vector& outMatches) const
{
	outMatches.Clear();
	for (U64 i = 0; i < size; ++i)
	{
		if (Invoke(predicate, array[i])) { outMatches.Push(array[i]); }
	}
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&>
inline void Vector<Type>::SearchForIndices(Predicate&& predicate, Vector<U64>& outIndices) const
{
	outIndices.Clear();
	for (U64 i = 0; i < size; ++i)
	{
		if (Invoke(predicate, array[i])) { outIndices.Push(i); }
	}
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&>
inline U64 Vector<Type>::SearchCount(Predicate&& predicate) const
{
	U64 count = 0;
	for (U64 i = 0; i < size; ++i)
	{
		if (Invoke(predicate, array[i])) { ++count; }
	}
	return count;
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&>
inline U64 Vector<Type>::RemoveAll(Predicate&& predicate)
{
	U64 write = 0;
	for (U64 read = 0; read < size; ++read)
	{
		if (!Invoke(predicate, array[read]))
		{
			if (write != read)
			{
				array[write] = Move(array[read]);
			}
			++write;
		}
	}

	const U64 removed = size - write;
	if (removed > 0)
	{
		DestructElements(array + write, removed);
		size = write;
	}
	return removed;
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&>
inline void Vector<Type>::RemoveAll(Predicate&& predicate, Vector& outRemoved)
{
	outRemoved.Clear();
	U64 write = 0;
	for (U64 read = 0; read < size; ++read)
	{
		if (Invoke(predicate, array[read]))
		{
			outRemoved.Push(Move(array[read]));
		}
		else
		{
			if (write != read)
			{
				array[write] = Move(array[read]);
			}
			++write;
		}
	}

	if (write < size)
	{
		DestructElements(array + write, size - write);
		size = write;
	}
}

template <class Type>
template <class Self, class Predicate>
	requires InvocableR<bool, Predicate&, const Type&>
inline auto* Vector<Type>::Find(this Self&& self, Predicate&& predicate)
{
	using RetPtr = Conditional<IsConst<RemoveReference<Self>>, const Type*, Type*>;
	for (U64 i = 0; i < self.size; ++i)
	{
		if (Invoke(predicate, self.array[i])) { return static_cast<RetPtr>(self.array + i); }
	}
	return static_cast<RetPtr>(nullptr);
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&, const Type&> && CopyConstructible<Type>
inline U64 Vector<Type>::SortedInsert(Predicate&& predicate, const Type& value)
{
	for (U64 i = 0; i < size; ++i)
	{
		if (Invoke(predicate, value, array[i]))
		{
			Insert(i, value);
			return i;
		}
	}

	const U64 index = size;
	Push(value);
	return index;
}

template <class Type>
template <class Predicate>
	requires InvocableR<bool, Predicate&, const Type&, const Type&>
inline U64 Vector<Type>::SortedInsert(Predicate&& predicate, Type&& value)
{
	for (U64 i = 0; i < size; ++i)
	{
		if (Invoke(predicate, value, array[i]))
		{
			Insert(i, Move(value));
			return i;
		}
	}

	const U64 index = size;
	Push(Move(value));
	return index;
}

template <class Type>
inline void Vector<Type>::Reserve(U64 newCapacity)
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

template <class Type>
inline void Vector<Type>::Resize(U64 newSize)
	requires DefaultConstructible<Type>
{
	if (newSize > capacity)
	{
		Reserve(newSize);
	}

	if (newSize > size)
	{
		for (U64 i = size; i < newSize; ++i)
		{
			Construct<Type>(array + i);
		}
	}
	else if (newSize < size)
	{
		DestructElements(array + newSize, size - newSize);
	}

	size = newSize;
}

template <class Type>
inline void Vector<Type>::Resize(U64 newSize, const Type& value)
	requires CopyConstructible<Type>
{
	if (newSize > capacity)
	{
		Type copy(value);
		Reserve(newSize);
		for (U64 i = size; i < newSize; ++i)
		{
			Construct<Type>(array + i, copy);
		}
		size = newSize;
		return;
	}

	if (newSize > size)
	{
		for (U64 i = size; i < newSize; ++i)
		{
			Construct<Type>(array + i, value);
		}
	}
	else if (newSize < size)
	{
		DestructElements(array + newSize, size - newSize);
	}

	size = newSize;
}

template <class Type>
inline void Vector<Type>::ShrinkToFit()
{
	if (size == capacity) { return; }

	if (size == 0)
	{
		Destroy();
		return;
	}

	Type* newArray = AllocateElements<Type>(size);
	RelocateElements(newArray, array, size);
	FreeElements(array);

	array = newArray;
	capacity = size;
}

template <class Type>
inline void Vector<Type>::Clear() noexcept
{
	if (array && size > 0)
	{
		DestructElements(array, size);
	}
	size = 0;
}

template <class Type>
inline bool Vector<Type>::Contains(const Type& value) const
	requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
{
	return Find(value) != U64_MAX;
}

template <class Type>
inline U64 Vector<Type>::Count(const Type& value) const
	requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
{
	U64 count = 0;
	for (U64 i = 0; i < size; ++i)
	{
		if (array[i] == value) { ++count; }
	}
	return count;
}

template <class Type>
inline U64 Vector<Type>::Find(const Type& value) const
	requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
{
	for (U64 i = 0; i < size; ++i)
	{
		if (array[i] == value) { return i; }
	}
	return U64_MAX;
}

template <class Type>
inline U64 Vector<Type>::Index(const Type* value) const noexcept
{
	if (!array || value < array || value >= array + size) { return U64_MAX; }
	return static_cast<U64>(value - array);
}

template <class Type>
inline bool Vector<Type>::operator==(const Vector& other) const
	requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
{
	if (this == &other) { return true; }
	if (size != other.size) { return false; }

	for (U64 i = 0; i < size; ++i)
	{
		if (!(array[i] == other.array[i])) { return false; }
	}
	return true;
}
