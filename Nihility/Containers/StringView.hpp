#pragma once

#include "Defines.hpp"
#include "Containers/Hash.hpp"

#include <compare>
#include <cstring>

template <Character Ch>
NH_NODISCARD constexpr U64 Length(const Ch* str) noexcept
{
	if (!str) { return 0; }

	const Ch* it = str;
	while (*it != static_cast<Ch>(0)) { ++it; }
	return static_cast<U64>(it - str);
}

template <Character Ch>
NH_NODISCARD constexpr bool WhiteSpace(Ch c) noexcept
{
	return c == static_cast<Ch>(' ') ||
		c == static_cast<Ch>('\t') ||
		c == static_cast<Ch>('\v') ||
		c == static_cast<Ch>('\r') ||
		c == static_cast<Ch>('\n') ||
		c == static_cast<Ch>('\f');
}

template <Character Ch>
NH_NODISCARD constexpr bool NotWhiteSpace(Ch c) noexcept
{
	return !WhiteSpace(c);
}

template <Character Ch>
NH_NODISCARD constexpr bool Numerical(Ch c) noexcept
{
	return c >= static_cast<Ch>('0') && c <= static_cast<Ch>('9');
}

template <Character Ch>
NH_NODISCARD constexpr bool Alphabetic(Ch c) noexcept
{
	return (c >= static_cast<Ch>('A') && c <= static_cast<Ch>('Z')) ||
		(c >= static_cast<Ch>('a') && c <= static_cast<Ch>('z'));
}

template <Character Ch>
NH_NODISCARD constexpr bool AlphaNumeric(Ch c) noexcept
{
	return Alphabetic(c) || Numerical(c);
}

template <Character Ch>
NH_NODISCARD constexpr bool HexDigit(Ch c) noexcept
{
	return Numerical(c) ||
		(c >= static_cast<Ch>('A') && c <= static_cast<Ch>('F')) ||
		(c >= static_cast<Ch>('a') && c <= static_cast<Ch>('f'));
}

template <Character Ch>
NH_NODISCARD constexpr Ch ToLowerChar(Ch c) noexcept
{
	if (c >= static_cast<Ch>('A') && c <= static_cast<Ch>('Z'))
	{
		return static_cast<Ch>(c + 32);
	}
	return c;
}

template <Character Ch>
NH_NODISCARD constexpr Ch ToUpperChar(Ch c) noexcept
{
	if (c >= static_cast<Ch>('a') && c <= static_cast<Ch>('z'))
	{
		return static_cast<Ch>(c - 32);
	}
	return c;
}

template <Character Ch>
NH_NODISCARD constexpr bool CompareString(const Ch* a, const Ch* b, U64 length) noexcept
{
	if (length == 0) { return true; }
	if (!a || !b) { return a == b; }
	if (a == b) { return true; }

	if !consteval
	{
		return memcmp(a, b, length * sizeof(Ch)) == 0;
	}

	for (U64 i = 0; i < length; ++i)
	{
		if (a[i] != b[i]) { return false; }
	}
	return true;
}

template <Character Ch>
NH_NODISCARD constexpr bool CompareString(const Ch* a, const Ch* b) noexcept
{
	if (a == b) { return true; }
	if (!a || !b) { return false; }

	while (*a != static_cast<Ch>(0) && *a == *b)
	{
		++a;
		++b;
	}
	return *a == *b;
}

template <Character Ch>
NH_NODISCARD constexpr bool CompareStringCI(const Ch* a, const Ch* b, U64 length) noexcept
{
	if (length == 0) { return true; }
	if (!a || !b) { return a == b; }
	if (a == b) { return true; }

	for (U64 i = 0; i < length; ++i)
	{
		if (ToLowerChar(a[i]) != ToLowerChar(b[i])) { return false; }
	}
	return true;
}

template <Character Ch>
NH_NODISCARD constexpr I32 ThreeWayCompareChars(const Ch* a, U64 lenA, const Ch* b, U64 lenB) noexcept
{
	const U64 minLen = lenA < lenB ? lenA : lenB;
	if (minLen > 0 && a != b)
	{
		for (U64 i = 0; i < minLen; ++i)
		{
			const UnsignedOf<Ch> ua = static_cast<UnsignedOf<Ch>>(a[i]);
			const UnsignedOf<Ch> ub = static_cast<UnsignedOf<Ch>>(b[i]);
			if (ua < ub) { return -1; }
			if (ua > ub) { return 1; }
		}
	}

	if (lenA < lenB) { return -1; }
	if (lenA > lenB) { return 1; }
	return 0;
}

template <Character Ch>
NH_NODISCARD constexpr I32 ThreeWayCompareCharsCI(const Ch* a, U64 lenA, const Ch* b, U64 lenB) noexcept
{
	const U64 minLen = lenA < lenB ? lenA : lenB;
	if (minLen > 0 && a != b)
	{
		for (U64 i = 0; i < minLen; ++i)
		{
			const UnsignedOf<Ch> ua = static_cast<UnsignedOf<Ch>>(ToLowerChar(a[i]));
			const UnsignedOf<Ch> ub = static_cast<UnsignedOf<Ch>>(ToLowerChar(b[i]));
			if (ua < ub) { return -1; }
			if (ua > ub) { return 1; }
		}
	}

	if (lenA < lenB) { return -1; }
	if (lenA > lenB) { return 1; }
	return 0;
}

template <Character Ch>
struct StringViewBase;

template <class Type>
inline constexpr bool IsStringViewType = IsSpecializationOf<RemoveQualsReference<Type>, StringViewBase>;

template <class Type>
concept StringViewType = IsStringViewType<Type>;

template <class T, class Ch>
concept ForeignStdStringLike =
	!IsStringViewType<T> &&
	requires(const RemoveQualsReference<T>& s)
	{
		typename RemoveQualsReference<T>::traits_type;
		{ s.data() } -> Convertible<const Ch*>;
		{ s.size() } -> Convertible<U64>;
	};

template <Character Ch>
struct StringViewBase
{
	using CharType = Ch;
	static constexpr U64 Npos = U64_MAX;

	constexpr StringViewBase() noexcept = default;
	constexpr StringViewBase(NullPointer) noexcept : string(nullptr), length(0) {}
	constexpr StringViewBase(const Ch* str) noexcept : string(str), length(::Length(str)) {}
	constexpr StringViewBase(const Ch* str, U64 count) noexcept : string(str), length(str ? count : 0) {}

	template <class StdStr>
		requires ForeignStdStringLike<StdStr, Ch> && (!IsSame<RemoveQualsReference<StdStr>, StringViewBase>)
	constexpr StringViewBase(const StdStr& str) noexcept
		: string(str.data()), length(static_cast<U64>(str.size()))
	{
	}

	constexpr StringViewBase(const StringViewBase&) noexcept = default;
	constexpr StringViewBase(StringViewBase&&) noexcept = default;
	constexpr StringViewBase& operator=(const StringViewBase&) noexcept = default;
	constexpr StringViewBase& operator=(StringViewBase&&) noexcept = default;

	NH_NODISCARD constexpr const Ch* Data() const noexcept { return string; }
	NH_NODISCARD constexpr U64 Size() const noexcept { return length; }
	NH_NODISCARD constexpr U64 Length() const noexcept { return length; }
	NH_NODISCARD constexpr bool Empty() const noexcept { return length == 0; }

	NH_NODISCARD constexpr bool Blank() const noexcept
	{
		for (U64 i = 0; i < length; ++i)
		{
			if (!WhiteSpace(string[i])) { return false; }
		}
		return true;
	}

	NH_NODISCARD constexpr const Ch& operator[](U64 index) const noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(index < length);
#endif
		return string[index];
	}

	NH_NODISCARD constexpr const Ch& Get(U64 index) const noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(index < length);
#endif
		return string[index];
	}

	NH_NODISCARD constexpr const Ch& Front() const noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(length > 0);
#endif
		return string[0];
	}

	NH_NODISCARD constexpr const Ch& Back() const noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(length > 0);
#endif
		return string[length - 1];
	}

	NH_NODISCARD constexpr const Ch* begin() const noexcept { return string; }
	NH_NODISCARD constexpr const Ch* end() const noexcept { return string + length; }
	NH_NODISCARD constexpr const Ch* cbegin() const noexcept { return string; }
	NH_NODISCARD constexpr const Ch* cend() const noexcept { return string + length; }

	NH_NODISCARD constexpr explicit operator bool() const noexcept { return length != 0; }

	NH_NODISCARD constexpr StringViewBase SubString(U64 offset = 0, U64 count = U64_MAX) const noexcept
	{
		if (offset >= length) { return {}; }
		const U64 maxCount = length - offset;
		const U64 actualCount = count < maxCount ? count : maxCount;
		return { string + offset, actualCount };
	}

	constexpr void RemovePrefix(U64 count) noexcept
	{
		if (count >= length)
		{
			string += length;
			length = 0;
		}
		else
		{
			string += count;
			length -= count;
		}
	}

	constexpr void RemoveSuffix(U64 count) noexcept
	{
		if (count >= length) { length = 0; }
		else { length -= count; }
	}

	NH_NODISCARD constexpr StringViewBase TrimStart() const noexcept
	{
		U64 start = 0;
		while (start < length && WhiteSpace(string[start])) { ++start; }
		return { string + start, length - start };
	}

	NH_NODISCARD constexpr StringViewBase TrimEnd() const noexcept
	{
		U64 endIdx = length;
		while (endIdx > 0 && WhiteSpace(string[endIdx - 1])) { --endIdx; }
		return { string, endIdx };
	}

	NH_NODISCARD constexpr StringViewBase Trim() const noexcept
	{
		U64 start = 0;
		while (start < length && WhiteSpace(string[start])) { ++start; }
		U64 endIdx = length;
		while (endIdx > start && WhiteSpace(string[endIdx - 1])) { --endIdx; }
		return { string + start, endIdx - start };
	}

	NH_NODISCARD constexpr I32 Compare(StringViewBase other) const noexcept
	{
		return ThreeWayCompareChars(string, length, other.string, other.length);
	}

	NH_NODISCARD constexpr I32 CompareCI(StringViewBase other) const noexcept
	{
		return ThreeWayCompareCharsCI(string, length, other.string, other.length);
	}

	NH_NODISCARD constexpr bool Equals(StringViewBase other) const noexcept
	{
		return length == other.length && CompareString(string, other.string, length);
	}

	NH_NODISCARD constexpr bool EqualsCI(StringViewBase other) const noexcept
	{
		return length == other.length && CompareStringCI(string, other.string, length);
	}

	NH_NODISCARD constexpr bool StartsWith(StringViewBase prefix) const noexcept
	{
		if (prefix.length > length) { return false; }
		return CompareString(string, prefix.string, prefix.length);
	}

	NH_NODISCARD constexpr bool StartsWith(Ch c) const noexcept
	{
		return length > 0 && string[0] == c;
	}

	NH_NODISCARD constexpr bool EndsWith(StringViewBase suffix) const noexcept
	{
		if (suffix.length > length) { return false; }
		return CompareString(string + (length - suffix.length), suffix.string, suffix.length);
	}

	NH_NODISCARD constexpr bool EndsWith(Ch c) const noexcept
	{
		return length > 0 && string[length - 1] == c;
	}

	NH_NODISCARD constexpr bool Contains(StringViewBase needle) const noexcept
	{
		return Find(needle) != Npos;
	}

	NH_NODISCARD constexpr bool Contains(Ch c) const noexcept
	{
		return Find(c) != Npos;
	}

	NH_NODISCARD constexpr U64 Find(Ch c, U64 start = 0) const noexcept
	{
		for (U64 i = start; i < length; ++i)
		{
			if (string[i] == c) { return i; }
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 Find(StringViewBase needle, U64 start = 0) const noexcept
	{
		if (needle.length == 0) { return start <= length ? start : Npos; }
		if (needle.length > length || start > length - needle.length) { return Npos; }

		const U64 lastStart = length - needle.length;
		const Ch first = needle.string[0];
		for (U64 i = start; i <= lastStart; ++i)
		{
			if (string[i] == first && CompareString(string + i, needle.string, needle.length))
			{
				return i;
			}
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindLast(Ch c, U64 pos = Npos) const noexcept
	{
		if (length == 0) { return Npos; }
		U64 i = pos < length ? pos : (length - 1);
		for (;;)
		{
			if (string[i] == c) { return i; }
			if (i == 0) { break; }
			--i;
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindLast(StringViewBase needle, U64 pos = Npos) const noexcept
	{
		if (needle.length == 0) { return pos < length ? pos : length; }
		if (needle.length > length) { return Npos; }

		const U64 maxStart = length - needle.length;
		U64 i = pos < maxStart ? pos : maxStart;
		const Ch first = needle.string[0];
		for (;;)
		{
			if (string[i] == first && CompareString(string + i, needle.string, needle.length))
			{
				return i;
			}
			if (i == 0) { break; }
			--i;
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindFirstOf(StringViewBase chars, U64 start = 0) const noexcept
	{
		for (U64 i = start; i < length; ++i)
		{
			if (chars.Find(string[i]) != Npos) { return i; }
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindFirstNotOf(StringViewBase chars, U64 start = 0) const noexcept
	{
		for (U64 i = start; i < length; ++i)
		{
			if (chars.Find(string[i]) == Npos) { return i; }
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindFirstNotOf(Ch c, U64 start = 0) const noexcept
	{
		for (U64 i = start; i < length; ++i)
		{
			if (string[i] != c) { return i; }
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindLastOf(StringViewBase chars, U64 pos = Npos) const noexcept
	{
		if (length == 0) { return Npos; }
		U64 i = pos < length ? pos : (length - 1);
		for (;;)
		{
			if (chars.Find(string[i]) != Npos) { return i; }
			if (i == 0) { break; }
			--i;
		}
		return Npos;
	}

	NH_NODISCARD constexpr U64 FindLastNotOf(StringViewBase chars, U64 pos = Npos) const noexcept
	{
		if (length == 0) { return Npos; }
		U64 i = pos < length ? pos : (length - 1);
		for (;;)
		{
			if (chars.Find(string[i]) == Npos) { return i; }
			if (i == 0) { break; }
			--i;
		}
		return Npos;
	}

	NH_NODISCARD constexpr I64 IndexOf(Ch find, U64 start = 0) const noexcept
	{
		const U64 idx = Find(find, start);
		return idx == Npos ? -1 : static_cast<I64>(idx);
	}

	NH_NODISCARD constexpr I64 IndexOf(StringViewBase find, U64 start = 0) const noexcept
	{
		const U64 idx = Find(find, start);
		return idx == Npos ? -1 : static_cast<I64>(idx);
	}

	NH_NODISCARD constexpr I64 LastIndexOf(Ch find, U64 startFromEnd = 0) const noexcept
	{
		if (startFromEnd >= length) { return -1; }
		const U64 idx = FindLast(find, length - 1 - startFromEnd);
		return idx == Npos ? -1 : static_cast<I64>(idx);
	}

	NH_NODISCARD constexpr I64 LastIndexOf(StringViewBase find, U64 startFromEnd = 0) const noexcept
	{
		if (find.length > length || startFromEnd > length - find.length) { return -1; }
		const U64 idx = FindLast(find, length - find.length - startFromEnd);
		return idx == Npos ? -1 : static_cast<I64>(idx);
	}

	NH_NODISCARD constexpr I64 IndexOfNot(Ch find, U64 start = 0) const noexcept
	{
		const U64 idx = FindFirstNotOf(find, start);
		return idx == Npos ? -1 : static_cast<I64>(idx);
	}

	NH_NODISCARD constexpr U64 Hash() const noexcept
	{
		return Hashing::StringChars(string, length);
	}

	NH_NODISCARD friend constexpr bool operator==(StringViewBase lhs, StringViewBase rhs) noexcept
	{
		return lhs.Equals(rhs);
	}

	NH_NODISCARD friend constexpr std::strong_ordering operator<=>(StringViewBase lhs, StringViewBase rhs) noexcept
	{
		const I32 cmp = lhs.Compare(rhs);
		if (cmp < 0) { return std::strong_ordering::less; }
		if (cmp > 0) { return std::strong_ordering::greater; }
		return std::strong_ordering::equal;
	}

private:
	const Ch* string = nullptr;
	U64 length = 0;
};

using StringView = StringViewBase<C>;
using StringView8 = StringViewBase<C8>;
using StringView16 = StringViewBase<C16>;
using StringView32 = StringViewBase<C32>;
using WStringView = StringViewBase<CW>;
using StringViewW = WStringView;

NH_NODISCARD constexpr StringView operator""_sv(const C* str, U64 len) noexcept { return { str, len }; }
NH_NODISCARD constexpr StringView8 operator""_sv(const C8* str, U64 len) noexcept { return { str, len }; }
NH_NODISCARD constexpr StringView16 operator""_sv(const C16* str, U64 len) noexcept { return { str, len }; }
NH_NODISCARD constexpr StringView32 operator""_sv(const C32* str, U64 len) noexcept { return { str, len }; }
NH_NODISCARD constexpr WStringView operator""_sv(const CW* str, U64 len) noexcept { return { str, len }; }
