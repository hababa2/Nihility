#pragma once

#include "Defines.hpp"

template <class Type, U64 Count>
struct Array
{
	using ValueType = Type;

	Type elements[Count > 0 ? Count : 1];

	NH_NODISCARD static constexpr U64 Size() noexcept { return Count; }
	NH_NODISCARD static constexpr bool Empty() noexcept { return Count == 0; }

	template <class Self>
	NH_NODISCARD constexpr auto* Data(this Self&& self) noexcept
	{
		if constexpr (Count == 0) { return static_cast<Conditional<IsConst<RemoveReference<Self>>, const Type*, Type*>>(nullptr); }
		else { return self.elements; }
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Get(this Self&& self, U64 i) noexcept
	{
		if (i >= Count) { BreakPoint; }
		return ForwardLike<Self>(self.elements[i]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& operator[](this Self&& self, U64 i) noexcept
	{
		if (i >= Count) { BreakPoint; }
		return ForwardLike<Self>(self.elements[i]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Front(this Self&& self) noexcept
	{
		static_assert(Count > 0, "Cannot call Front() on an empty Array");
		return ForwardLike<Self>(self.elements[0]);
	}

	template <class Self>
	NH_NODISCARD constexpr auto&& Back(this Self&& self) noexcept
	{
		static_assert(Count > 0, "Cannot call Back() on an empty Array");
		return ForwardLike<Self>(self.elements[Count - 1]);
	}

	constexpr void Fill(const Type& value)
	{
		for (U64 i = 0; i < Count; ++i)
		{
			elements[i] = value;
		}
	}

	NH_NODISCARD constexpr bool Contains(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
	{
		return Find(value) != U64_MAX;
	}

	NH_NODISCARD constexpr U64 CountOfValue(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
	{
		U64 n = 0;
		for (U64 i = 0; i < Count; ++i)
		{
			if (elements[i] == value) { ++n; }
		}
		return n;
	}

	NH_NODISCARD constexpr U64 Find(const Type& value) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
	{
		for (U64 i = 0; i < Count; ++i)
		{
			if (elements[i] == value) { return i; }
		}
		return U64_MAX;
	}

	NH_NODISCARD constexpr bool operator==(const Array& other) const
		requires requires(const Type& a, const Type& b) { { a == b } -> Convertible<bool>; }
	{
		for (U64 i = 0; i < Count; ++i)
		{
			if (!(elements[i] == other.elements[i])) { return false; }
		}
		return true;
	}

	NH_NODISCARD constexpr Type* begin() noexcept { return Data(); }
	NH_NODISCARD constexpr Type* end() noexcept { return Data() + Count; }
	NH_NODISCARD constexpr const Type* begin() const noexcept { return Data(); }
	NH_NODISCARD constexpr const Type* end() const noexcept { return Data() + Count; }
	NH_NODISCARD constexpr const Type* cbegin() const noexcept { return Data(); }
	NH_NODISCARD constexpr const Type* cend() const noexcept { return Data() + Count; }
};

