#pragma once

#include "Defines.hpp"
#include "Platform/Memory.hpp"
#include "Containers/Array.hpp"
#include "Containers/StringView.hpp"

#include <charconv>
#include <cmath>
#include <compare>
#include <cstring>

namespace StringDetail
{
	template <Character Ch>
	consteval Array<Ch, 3000> BuildDecimalLookup() noexcept
	{
		Array<Ch, 3000> table{};
		for (U64 i = 0; i < 1000; ++i)
		{
			table[i * 3 + 0] = static_cast<Ch>('0' + (i / 100));
			table[i * 3 + 1] = static_cast<Ch>('0' + ((i / 10) % 10));
			table[i * 3 + 2] = static_cast<Ch>('0' + (i % 10));
		}
		return table;
	}

	template <Character Ch>
	inline constexpr Array<Ch, 3000> DecimalLookupTable = BuildDecimalLookup<Ch>();

	template <Character Ch>
	consteval Array<Ch, 16> BuildHexLookup(bool upper) noexcept
	{
		Array<Ch, 16> table{};
		for (U64 i = 0; i < 10; ++i)
		{
			table[i] = static_cast<Ch>('0' + i);
		}
		const C base = upper ? 'A' : 'a';
		for (U64 i = 0; i < 6; ++i)
		{
			table[10 + i] = static_cast<Ch>(base + i);
		}
		return table;
	}

	template <Character Ch>
	inline constexpr Array<Ch, 16> HexLowerTable = BuildHexLookup<Ch>(false);

	template <Character Ch>
	inline constexpr Array<Ch, 16> HexUpperTable = BuildHexLookup<Ch>(true);
}

template <Character Ch> inline constexpr const Ch* DecimalLookup = StringDetail::DecimalLookupTable<Ch>.Data();

template <Character Ch> inline constexpr Ch TrueStrArr[5] = { static_cast<Ch>('t'), static_cast<Ch>('r'), static_cast<Ch>('u'), static_cast<Ch>('e'), static_cast<Ch>(0) };
template <Character Ch> inline constexpr Ch FalseStrArr[6] = { static_cast<Ch>('f'), static_cast<Ch>('a'), static_cast<Ch>('l'), static_cast<Ch>('s'), static_cast<Ch>('e'), static_cast<Ch>(0) };
template <Character Ch> inline constexpr const Ch* TrueStr = TrueStrArr<Ch>;
template <Character Ch> inline constexpr const Ch* FalseStr = FalseStrArr<Ch>;

template <Character Ch> inline constexpr Ch NegativeChar = static_cast<Ch>('-');
template <Character Ch> inline constexpr Ch PlusChar = static_cast<Ch>('+');
template <Character Ch> inline constexpr Ch DecimalChar = static_cast<Ch>('.');
template <Character Ch> inline constexpr Ch ForwardSlashChar = static_cast<Ch>('/');
template <Character Ch> inline constexpr Ch BackSlashChar = static_cast<Ch>('\\');

template <FloatingPoint F>
inline constexpr F PowersOfTen[16] = {
	static_cast<F>(1.0),
	static_cast<F>(10.0),
	static_cast<F>(100.0),
	static_cast<F>(1000.0),
	static_cast<F>(10000.0),
	static_cast<F>(100000.0),
	static_cast<F>(1000000.0),
	static_cast<F>(10000000.0),
	static_cast<F>(100000000.0),
	static_cast<F>(1000000000.0),
	static_cast<F>(10000000000.0),
	static_cast<F>(100000000000.0),
	static_cast<F>(1000000000000.0),
	static_cast<F>(10000000000000.0),
	static_cast<F>(100000000000000.0),
	static_cast<F>(1000000000000000.0)
};

namespace Unicode
{
	inline constexpr C32 ReplacementChar = U'\uFFFD';

	template <Character From>
	NH_NODISCARD constexpr U64 DecodeCodePoint(const From* ptr, const From* end, C32& outCodePoint) noexcept
	{
		if (ptr >= end)
		{
			outCodePoint = 0;
			return 0;
		}

		if constexpr (sizeof(From) == 1)
		{
			const U8 b0 = static_cast<U8>(ptr[0]);
			if (b0 < 0x80u)
			{
				outCodePoint = static_cast<C32>(b0);
				return 1;
			}
			if ((b0 & 0xE0u) == 0xC0u)
			{
				if (ptr + 1 < end)
				{
					const U8 b1 = static_cast<U8>(ptr[1]);
					if ((b1 & 0xC0u) == 0x80u)
					{
						const C32 cp = (static_cast<C32>(b0 & 0x1Fu) << 6) | static_cast<C32>(b1 & 0x3Fu);
						if (cp >= 0x80u)
						{
							outCodePoint = cp;
							return 2;
						}
					}
				}
				outCodePoint = ReplacementChar;
				return 1;
			}
			if ((b0 & 0xF0u) == 0xE0u)
			{
				if (ptr + 2 < end)
				{
					const U8 b1 = static_cast<U8>(ptr[1]);
					const U8 b2 = static_cast<U8>(ptr[2]);
					if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u)
					{
						const C32 cp =
							(static_cast<C32>(b0 & 0x0Fu) << 12) |
							(static_cast<C32>(b1 & 0x3Fu) << 6) |
							static_cast<C32>(b2 & 0x3Fu);
						if (cp >= 0x800u && (cp < 0xD800u || cp > 0xDFFFu))
						{
							outCodePoint = cp;
							return 3;
						}
					}
				}
				outCodePoint = ReplacementChar;
				return 1;
			}
			if ((b0 & 0xF8u) == 0xF0u)
			{
				if (ptr + 3 < end)
				{
					const U8 b1 = static_cast<U8>(ptr[1]);
					const U8 b2 = static_cast<U8>(ptr[2]);
					const U8 b3 = static_cast<U8>(ptr[3]);
					if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u)
					{
						const C32 cp =
							(static_cast<C32>(b0 & 0x07u) << 18) |
							(static_cast<C32>(b1 & 0x3Fu) << 12) |
							(static_cast<C32>(b2 & 0x3Fu) << 6) |
							static_cast<C32>(b3 & 0x3Fu);
						if (cp >= 0x10000u && cp <= 0x10FFFFu)
						{
							outCodePoint = cp;
							return 4;
						}
					}
				}
				outCodePoint = ReplacementChar;
				return 1;
			}

			outCodePoint = ReplacementChar;
			return 1;
		}
		else if constexpr (sizeof(From) == 2)
		{
			const U16 w0 = static_cast<U16>(ptr[0]);
			if (w0 >= 0xD800u && w0 <= 0xDBFFu)
			{
				if (ptr + 1 < end)
				{
					const U16 w1 = static_cast<U16>(ptr[1]);
					if (w1 >= 0xDC00u && w1 <= 0xDFFFu)
					{
						outCodePoint = 0x10000u + ((static_cast<C32>(w0 - 0xD800u) << 10) | static_cast<C32>(w1 - 0xDC00u));
						return 2;
					}
				}
				outCodePoint = ReplacementChar;
				return 1;
			}
			if (w0 >= 0xDC00u && w0 <= 0xDFFFu)
			{
				outCodePoint = ReplacementChar;
				return 1;
			}
			outCodePoint = static_cast<C32>(w0);
			return 1;
		}
		else
		{
			const C32 cp = static_cast<C32>(ptr[0]);
			if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
			{
				outCodePoint = ReplacementChar;
			}
			else
			{
				outCodePoint = cp;
			}
			return 1;
		}
	}

	template <Character To>
	NH_NODISCARD constexpr U64 EncodedCodePointLength(C32 cp) noexcept
	{
		if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) { cp = ReplacementChar; }

		if constexpr (sizeof(To) == 1)
		{
			if (cp < 0x80u) { return 1; }
			if (cp < 0x800u) { return 2; }
			if (cp < 0x10000u) { return 3; }
			return 4;
		}
		else if constexpr (sizeof(To) == 2)
		{
			return cp < 0x10000u ? 1 : 2;
		}
		else
		{
			return 1;
		}
	}

	template <Character To>
	constexpr U64 EncodeCodePoint(C32 cp, To* outBuf) noexcept
	{
		if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) { cp = ReplacementChar; }

		if constexpr (sizeof(To) == 1)
		{
			if (cp < 0x80u)
			{
				outBuf[0] = static_cast<To>(cp);
				return 1;
			}
			if (cp < 0x800u)
			{
				outBuf[0] = static_cast<To>(0xC0u | (cp >> 6));
				outBuf[1] = static_cast<To>(0x80u | (cp & 0x3Fu));
				return 2;
			}
			if (cp < 0x10000u)
			{
				outBuf[0] = static_cast<To>(0xE0u | (cp >> 12));
				outBuf[1] = static_cast<To>(0x80u | ((cp >> 6) & 0x3Fu));
				outBuf[2] = static_cast<To>(0x80u | (cp & 0x3Fu));
				return 3;
			}
			outBuf[0] = static_cast<To>(0xF0u | (cp >> 18));
			outBuf[1] = static_cast<To>(0x80u | ((cp >> 12) & 0x3Fu));
			outBuf[2] = static_cast<To>(0x80u | ((cp >> 6) & 0x3Fu));
			outBuf[3] = static_cast<To>(0x80u | (cp & 0x3Fu));
			return 4;
		}
		else if constexpr (sizeof(To) == 2)
		{
			if (cp < 0x10000u)
			{
				outBuf[0] = static_cast<To>(cp);
				return 1;
			}
			const C32 adjusted = cp - 0x10000u;
			outBuf[0] = static_cast<To>(0xD800u + (adjusted >> 10));
			outBuf[1] = static_cast<To>(0xDC00u + (adjusted & 0x3FFu));
			return 2;
		}
		else
		{
			outBuf[0] = static_cast<To>(cp);
			return 1;
		}
	}

	template <Character To, Character From>
	NH_NODISCARD constexpr U64 EncodedLength(const From* src, U64 srcCount) noexcept
	{
		if (!src || srcCount == 0) { return 0; }
		if constexpr (sizeof(To) == sizeof(From)) { return srcCount; }

		U64 total = 0;
		const From* ptr = src;
		const From* end = src + srcCount;
		while (ptr < end)
		{
			C32 cp = 0;
			ptr += DecodeCodePoint(ptr, end, cp);
			total += EncodedCodePointLength<To>(cp);
		}
		return total;
	}

	template <Character To, Character From>
	constexpr U64 TranscodeInto(To* dst, const From* src, U64 srcCount) noexcept
	{
		if (!src || srcCount == 0) { return 0; }
		if constexpr (sizeof(To) == sizeof(From))
		{
			if !consteval
			{
				memcpy(dst, src, srcCount * sizeof(To));
			}
			else
			{
				for (U64 i = 0; i < srcCount; ++i)
				{
					dst[i] = static_cast<To>(src[i]);
				}
			}
			return srcCount;
		}

		U64 written = 0;
		const From* ptr = src;
		const From* end = src + srcCount;
		while (ptr < end)
		{
			C32 cp = 0;
			ptr += DecodeCodePoint(ptr, end, cp);
			written += EncodeCodePoint<To>(cp, dst + written);
		}
		return written;
	}
}

struct FormatTag {};
inline constexpr FormatTag FORMAT{};

template <Character Ch>
struct StringBase;

template <class Type>
inline constexpr bool IsStringType = IsSpecializationOf<RemoveQualsReference<Type>, StringBase>;

template <class Type>
concept StringType = IsStringType<Type>;

template <class Type>
inline constexpr bool IsNonStringClass = IsClass<RemoveQualsReference<Type>> && !IsStringType<Type> && !IsStringViewType<Type>;

template <class Type>
concept NonStringClass = IsNonStringClass<Type>;

struct FormatSpec
{
	C fill = ' ';
	C align = '\0';
	C sign = '-';
	bool altForm = false;
	bool zeroPad = false;
	U32 width = 0;
	I32 precision = -1;
	C type = '\0';

	NH_NODISCARD constexpr bool HasPadding() const noexcept { return width > 0; }
};

template <Character Ch>
NH_NODISCARD constexpr FormatSpec ParseFormatSpec(StringViewBase<Ch> specStr) noexcept
{
	FormatSpec spec{};
	U64 pos = 0;
	const U64 len = specStr.Size();

	auto isAlign = [](Ch ch) constexpr noexcept
	{
		return ch == static_cast<Ch>('<') || ch == static_cast<Ch>('>') || ch == static_cast<Ch>('^');
	};

	if (pos + 1 < len && isAlign(specStr[pos + 1]))
	{
		spec.fill = static_cast<C>(specStr[pos]);
		spec.align = static_cast<C>(specStr[pos + 1]);
		pos += 2;
	}
	else if (pos < len && isAlign(specStr[pos]))
	{
		spec.align = static_cast<C>(specStr[pos]);
		++pos;
	}

	if (pos < len && (specStr[pos] == static_cast<Ch>('+') || specStr[pos] == static_cast<Ch>('-') || specStr[pos] == static_cast<Ch>(' ')))
	{
		spec.sign = static_cast<C>(specStr[pos]);
		++pos;
	}

	if (pos < len && specStr[pos] == static_cast<Ch>('#'))
	{
		spec.altForm = true;
		++pos;
	}

	if (pos < len && specStr[pos] == static_cast<Ch>('0'))
	{
		spec.zeroPad = true;
		++pos;
	}

	while (pos < len && Numerical(specStr[pos]))
	{
		spec.width = spec.width * 10u + static_cast<U32>(specStr[pos] - static_cast<Ch>('0'));
		++pos;
	}

	if (pos < len && specStr[pos] == static_cast<Ch>('.'))
	{
		++pos;
		spec.precision = 0;
		while (pos < len && Numerical(specStr[pos]))
		{
			spec.precision = spec.precision * 10 + static_cast<I32>(specStr[pos] - static_cast<Ch>('0'));
			++pos;
		}
	}

	if (pos < len)
	{
		spec.type = static_cast<C>(specStr[pos]);
	}

	return spec;
}

/// <summary>
/// Customization point for in-place formatting into StringBase&lt;Ch&gt;.
/// Specialize StringFormatter&lt;MyType, Ch&gt; with:
///   static void FormatTo(StringBase&lt;Ch&gt;&amp; out, const MyType&amp; value, const FormatSpec&amp; spec);
///   static U64 EstimateLength(const MyType&amp; value, const FormatSpec&amp; spec); // optional
/// </summary>
template <class Type, Character Ch>
struct StringFormatter;

template <Character Ch>
struct StringBase
{
	using CharType = Ch;
	static constexpr U64 Npos = U64_MAX;
	static constexpr U64 SsoCapacity = (24 / sizeof(Ch)) - 1;

	constexpr StringBase() noexcept
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
	}

	constexpr StringBase(NullPointer) noexcept
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
	}

	StringBase(const Ch* str)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		if (str) { Assign(str, ::Length(str)); }
	}

	StringBase(const Ch* str, U64 count)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		if (str && count > 0) { Assign(str, count); }
	}

	StringBase(U64 count, Ch fillChar)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		Assign(count, fillChar);
	}

	StringBase(StringViewBase<Ch> view)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		if (!view.Empty()) { Assign(view.Data(), view.Size()); }
	}

	template <class StdStr>
		requires ForeignStdStringLike<StdStr, Ch> && (!IsStringType<StdStr>)
	StringBase(const StdStr& str)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		const U64 count = static_cast<U64>(str.size());
		if (count > 0) { Assign(str.data(), count); }
	}

	StringBase(const StringBase& other)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		const U64 otherSize = other.Size();
		if (otherSize > 0) { Assign(other.Data(), otherSize); }
	}

	StringBase(StringBase&& other) noexcept
	{
		if (other.IsHeap())
		{
			storage.heap = other.storage.heap;
			mode = HeapMode;
			other.storage.sso[0] = static_cast<Ch>(0);
			other.mode = 0;
		}
		else
		{
			const U8 len = other.mode;
			memcpy(storage.sso, other.storage.sso, (static_cast<U64>(len) + 1) * sizeof(Ch));
			mode = len;
			other.storage.sso[0] = static_cast<Ch>(0);
			other.mode = 0;
		}
	}

	template <class... Args>
	explicit StringBase(FormatTag, Args&&... args)
	{
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
		Append(Forward<Args>(args)...);
	}

	StringBase& operator=(NullPointer) noexcept
	{
		Destroy();
		return *this;
	}

	StringBase& operator=(const Ch* str)
	{
		if (!str) { Clear(); }
		else { Assign(str, ::Length(str)); }
		return *this;
	}

	StringBase& operator=(StringViewBase<Ch> view)
	{
		Assign(view.Data(), view.Size());
		return *this;
	}

	template <class StdStr>
		requires ForeignStdStringLike<StdStr, Ch> && (!IsStringType<StdStr>)
	StringBase& operator=(const StdStr& str)
	{
		Assign(str.data(), static_cast<U64>(str.size()));
		return *this;
	}

	StringBase& operator=(const StringBase& other)
	{
		if (this != &other)
		{
			Assign(other.Data(), other.Size());
		}
		return *this;
	}

	StringBase& operator=(StringBase&& other) noexcept
	{
		if (this != &other)
		{
			Destroy();
			if (other.IsHeap())
			{
				storage.heap = other.storage.heap;
				mode = HeapMode;
				other.storage.sso[0] = static_cast<Ch>(0);
				other.mode = 0;
			}
			else
			{
				const U8 len = other.mode;
				memcpy(storage.sso, other.storage.sso, (static_cast<U64>(len) + 1) * sizeof(Ch));
				mode = len;
				other.storage.sso[0] = static_cast<Ch>(0);
				other.mode = 0;
			}
		}
		return *this;
	}

	~StringBase() noexcept
	{
		if (IsHeap())
		{
			FreeElements(storage.heap.data);
		}
	}

	void Destroy() noexcept
	{
		if (IsHeap())
		{
			FreeElements(storage.heap.data);
		}
		storage.sso[0] = static_cast<Ch>(0);
		mode = 0;
	}

	void Clear() noexcept
	{
		if (IsHeap())
		{
			storage.heap.size = 0;
			storage.heap.data[0] = static_cast<Ch>(0);
		}
		else
		{
			mode = 0;
			storage.sso[0] = static_cast<Ch>(0);
		}
	}

	void Reserve(U64 newCapacity)
	{
		const U64 curCap = Capacity();
		if (newCapacity <= curCap) { return; }

		U64 targetCap = curCap + (curCap >> 1);
		if (targetCap < newCapacity) { targetCap = newCapacity; }
		if (targetCap < 31) { targetCap = 31; }

		ReallocateHeap(targetCap);
	}

	void Resize(U64 newSize)
	{
		const U64 curSize = Size();
		if (newSize > curSize)
		{
			Reserve(newSize);
			Ch* buf = MutableData();
			memset(buf + curSize, 0, (newSize - curSize) * sizeof(Ch));
		}
		SetSizeAndTerminate(newSize);
	}

	void Resize(U64 newSize, Ch fillChar)
	{
		const U64 curSize = Size();
		if (newSize > curSize)
		{
			Reserve(newSize);
			Ch* buf = MutableData();
			for (U64 i = curSize; i < newSize; ++i)
			{
				buf[i] = fillChar;
			}
		}
		SetSizeAndTerminate(newSize);
	}

	/// <summary>
	/// Synchronizes stored length to the first NUL terminator in the buffer
	/// </summary>
	void Resize() noexcept
	{
		const U64 actualLen = ::Length(Data());
		const U64 cap = Capacity();
		SetSizeAndTerminate(actualLen < cap ? actualLen : cap);
	}

	void ShrinkToFit()
	{
		if (!IsHeap()) { return; }

		const U64 curSize = storage.heap.size;
		if (curSize <= SsoCapacity)
		{
			Ch* oldPtr = storage.heap.data;
			memcpy(storage.sso, oldPtr, (curSize + 1) * sizeof(Ch));
			mode = static_cast<U8>(curSize);
			FreeElements(oldPtr);
			return;
		}

		if (storage.heap.capacity > curSize)
		{
			ReallocateHeap(curSize);
		}
	}

	void Assign(const Ch* src, U64 count)
	{
		if (!src || count == 0)
		{
			Clear();
			return;
		}

		Ch* curBuf = MutableData();
		const U64 curSize = Size();
		if (IsAliased(src, curBuf, curSize))
		{
			if (src != curBuf)
			{
				memmove(curBuf, src, count * sizeof(Ch));
			}
			SetSizeAndTerminate(count);
			return;
		}

		if (count > Capacity())
		{
			Reserve(count);
			curBuf = MutableData();
		}

		memcpy(curBuf, src, count * sizeof(Ch));
		SetSizeAndTerminate(count);
	}

	void Assign(StringViewBase<Ch> view)
	{
		Assign(view.Data(), view.Size());
	}

	void Assign(U64 count, Ch fillChar)
	{
		if (count > Capacity()) { Reserve(count); }
		Ch* buf = MutableData();
		for (U64 i = 0; i < count; ++i)
		{
			buf[i] = fillChar;
		}
		SetSizeAndTerminate(count);
	}

	void Push(Ch c)
	{
		const U64 curSize = Size();
		if (curSize + 1 > Capacity()) { Reserve(curSize + 1); }
		Ch* buf = MutableData();
		buf[curSize] = c;
		SetSizeAndTerminate(curSize + 1);
	}

	void Pop() noexcept
	{
		const U64 curSize = Size();
		if (curSize > 0)
		{
			SetSizeAndTerminate(curSize - 1);
		}
	}

	bool Pop(Ch& outChar) noexcept
	{
		const U64 curSize = Size();
		if (curSize == 0) { return false; }
		outChar = Data()[curSize - 1];
		SetSizeAndTerminate(curSize - 1);
		return true;
	}

	void AppendRaw(const Ch* src, U64 count)
	{
		if (!src || count == 0) { return; }

		const U64 curSize = Size();
		const Ch* curBuf = Data();
		if (IsAliased(src, curBuf, curSize))
		{
			const U64 offset = static_cast<U64>(src - curBuf);
			if (curSize + count > Capacity()) { Reserve(curSize + count); }
			Ch* dst = MutableData();
			memmove(dst + curSize, dst + offset, count * sizeof(Ch));
			SetSizeAndTerminate(curSize + count);
			return;
		}

		if (curSize + count > Capacity()) { Reserve(curSize + count); }
		Ch* dst = MutableData();
		memcpy(dst + curSize, src, count * sizeof(Ch));
		SetSizeAndTerminate(curSize + count);
	}

	void AppendRaw(StringViewBase<Ch> view)
	{
		AppendRaw(view.Data(), view.Size());
	}

	void AppendChar(U64 count, Ch fillChar)
	{
		if (count == 0) { return; }
		const U64 curSize = Size();
		if (curSize + count > Capacity()) { Reserve(curSize + count); }
		Ch* dst = MutableData() + curSize;
		for (U64 i = 0; i < count; ++i) { dst[i] = fillChar; }
		SetSizeAndTerminate(curSize + count);
	}

	StringBase& Insert(U64 index, Ch c)
	{
		const U64 curSize = Size();
		if (index > curSize) { index = curSize; }
		if (curSize + 1 > Capacity()) { Reserve(curSize + 1); }

		Ch* buf = MutableData();
		if (index < curSize)
		{
			memmove(buf + index + 1, buf + index, (curSize - index) * sizeof(Ch));
		}
		buf[index] = c;
		SetSizeAndTerminate(curSize + 1);
		return *this;
	}

	StringBase& Insert(U64 index, StringViewBase<Ch> text)
	{
		if (text.Empty()) { return *this; }

		const U64 curSize = Size();
		if (index > curSize) { index = curSize; }
		const U64 addLen = text.Size();

		if (IsAliased(text.Data(), Data(), curSize))
		{
			StringBase copy(text);
			return Insert(index, copy.View());
		}

		if (curSize + addLen > Capacity()) { Reserve(curSize + addLen); }
		Ch* buf = MutableData();
		if (index < curSize)
		{
			memmove(buf + index + addLen, buf + index, (curSize - index) * sizeof(Ch));
		}
		memcpy(buf + index, text.Data(), addLen * sizeof(Ch));
		SetSizeAndTerminate(curSize + addLen);
		return *this;
	}

	StringBase& Erase(U64 index, U64 count = 1) noexcept
	{
		const U64 curSize = Size();
		if (index >= curSize || count == 0) { return *this; }

		const U64 maxErase = curSize - index;
		if (count > maxErase) { count = maxErase; }

		Ch* buf = MutableData();
		const U64 tailCount = curSize - (index + count);
		if (tailCount > 0)
		{
			memmove(buf + index, buf + index + count, tailCount * sizeof(Ch));
		}
		SetSizeAndTerminate(curSize - count);
		return *this;
	}

	StringBase& Replace(U64 index, U64 count, StringViewBase<Ch> replacement)
	{
		const U64 curSize = Size();
		if (index > curSize) { index = curSize; }
		const U64 maxRemove = curSize - index;
		if (count > maxRemove) { count = maxRemove; }

		if (IsAliased(replacement.Data(), Data(), curSize))
		{
			StringBase copy(replacement);
			return Replace(index, count, copy.View());
		}

		const U64 repLen = replacement.Size();
		const U64 newSize = curSize - count + repLen;
		if (newSize > Capacity()) { Reserve(newSize); }

		Ch* buf = MutableData();
		const U64 tailCount = curSize - (index + count);
		if (tailCount > 0 && repLen != count)
		{
			memmove(buf + index + repLen, buf + index + count, tailCount * sizeof(Ch));
		}
		if (repLen > 0)
		{
			memcpy(buf + index, replacement.Data(), repLen * sizeof(Ch));
		}
		SetSizeAndTerminate(newSize);
		return *this;
	}

	StringBase& ReplaceAll(StringViewBase<Ch> from, StringViewBase<Ch> to)
	{
		if (from.Empty()) { return *this; }

		U64 pos = 0;
		while ((pos = Find(from, pos)) != Npos)
		{
			Replace(pos, from.Size(), to);
			pos += to.Size();
		}
		return *this;
	}

	StringBase& TrimStart() noexcept
	{
		const U64 curSize = Size();
		Ch* buf = MutableData();
		U64 start = 0;
		while (start < curSize && WhiteSpace(buf[start])) { ++start; }
		if (start > 0)
		{
			const U64 newSize = curSize - start;
			if (newSize > 0)
			{
				memmove(buf, buf + start, newSize * sizeof(Ch));
			}
			SetSizeAndTerminate(newSize);
		}
		return *this;
	}

	StringBase& TrimEnd() noexcept
	{
		U64 newSize = Size();
		const Ch* buf = Data();
		while (newSize > 0 && WhiteSpace(buf[newSize - 1])) { --newSize; }
		SetSizeAndTerminate(newSize);
		return *this;
	}

	StringBase& Trim() noexcept
	{
		const U64 curSize = Size();
		Ch* buf = MutableData();
		U64 start = 0;
		while (start < curSize && WhiteSpace(buf[start])) { ++start; }
		U64 endIdx = curSize;
		while (endIdx > start && WhiteSpace(buf[endIdx - 1])) { --endIdx; }

		const U64 newSize = endIdx - start;
		if (start > 0 && newSize > 0)
		{
			memmove(buf, buf + start, newSize * sizeof(Ch));
		}
		SetSizeAndTerminate(newSize);
		return *this;
	}

	StringBase& ToLower() noexcept
	{
		Ch* buf = MutableData();
		const U64 curSize = Size();
		for (U64 i = 0; i < curSize; ++i)
		{
			buf[i] = ToLowerChar(buf[i]);
		}
		return *this;
	}

	StringBase& ToUpper() noexcept
	{
		Ch* buf = MutableData();
		const U64 curSize = Size();
		for (U64 i = 0; i < curSize; ++i)
		{
			buf[i] = ToUpperChar(buf[i]);
		}
		return *this;
	}

	template <class... Args>
	StringBase& Append(Args&&... args)
	{
		if constexpr (sizeof...(Args) == 1)
		{
			constexpr FormatSpec defaultSpec{};
			(FormatArgInto(*this, Forward<Args>(args), defaultSpec), ...);
		}
		else if constexpr (sizeof...(Args) > 1)
		{
			constexpr FormatSpec defaultSpec{};
			const U64 estimated = (EstimateArgLength(args, defaultSpec) + ...);
			Reserve(Size() + estimated);
			(FormatArgInto(*this, Forward<Args>(args), defaultSpec), ...);
		}
		return *this;
	}

	template <class... Args>
	StringBase& Prepend(Args&&... args)
	{
		if constexpr (sizeof...(Args) > 0)
		{
			StringBase prefix;
			constexpr FormatSpec defaultSpec{};
			const U64 estimated = (EstimateArgLength(args, defaultSpec) + ...);
			prefix.Reserve(estimated);
			(FormatArgInto(prefix, Forward<Args>(args), defaultSpec), ...);
			Insert(0, prefix.View());
		}
		return *this;
	}

	template <class... Args>
	StringBase& FormatAppend(StringViewBase<Ch> fmt, const Args&... args)
	{
		struct ErasedArg
		{
			const void* ptr;
			void (*formatFn)(StringBase&, const void*, const FormatSpec&);
		};

		const U64 argCount = sizeof...(Args);
		ErasedArg argTable[sizeof...(Args) > 0 ? sizeof...(Args) : 1] = {
			ErasedArg{
				static_cast<const void*>(&args),
				[](StringBase& out, const void* p, const FormatSpec& spec)
				{
					FormatArgInto(out, *static_cast<const RemoveQualsReference<Args>*>(p), spec);
				}
			}...
		};

		Reserve(Size() + fmt.Size() + argCount * 8);

		const Ch* ptr = fmt.Data();
		const U64 len = fmt.Size();
		U64 pos = 0;
		U64 runStart = 0;
		U64 nextAutoIndex = 0;

		auto flushRun = [&](U64 upTo)
		{
			if (upTo > runStart)
			{
				AppendRaw(ptr + runStart, upTo - runStart);
			}
		};

		while (pos < len)
		{
			const Ch c = ptr[pos];
			if (c == static_cast<Ch>('{'))
			{
				if (pos + 1 < len && ptr[pos + 1] == static_cast<Ch>('{'))
				{
					flushRun(pos + 1);
					pos += 2;
					runStart = pos;
					continue;
				}

				U64 close = pos + 1;
				while (close < len && ptr[close] != static_cast<Ch>('}')) { ++close; }
				if (close >= len)
				{
					++pos;
					continue;
				}

				flushRun(pos);

				U64 innerPos = pos + 1;
				U64 colonPos = close;
				for (U64 k = innerPos; k < close; ++k)
				{
					if (ptr[k] == static_cast<Ch>(':'))
					{
						colonPos = k;
						break;
					}
				}

				U64 argIndex = nextAutoIndex;
				if (colonPos > innerPos)
				{
					U64 parsed = 0;
					bool validDigits = true;
					for (U64 k = innerPos; k < colonPos; ++k)
					{
						if (!Numerical(ptr[k])) { validDigits = false; break; }
						parsed = parsed * 10 + static_cast<U64>(ptr[k] - static_cast<Ch>('0'));
					}
					if (validDigits)
					{
						argIndex = parsed;
					}
				}
				else
				{
					++nextAutoIndex;
				}

				FormatSpec spec{};
				if (colonPos < close)
				{
					spec = ParseFormatSpec(StringViewBase<Ch>(ptr + colonPos + 1, close - (colonPos + 1)));
				}

				if (argIndex < argCount)
				{
					argTable[argIndex].formatFn(*this, argTable[argIndex].ptr, spec);
				}

				pos = close + 1;
				runStart = pos;
			}
			else if (c == static_cast<Ch>('}'))
			{
				if (pos + 1 < len && ptr[pos + 1] == static_cast<Ch>('}'))
				{
					flushRun(pos + 1);
					pos += 2;
					runStart = pos;
					continue;
				}
				++pos;
			}
			else
			{
				++pos;
			}
		}

		flushRun(len);
		return *this;
	}

	template <class... Args>
	StringBase& FormatAssign(StringViewBase<Ch> fmt, const Args&... args)
	{
		Clear();
		return FormatAppend(fmt, args...);
	}

	template <class... Args>
	NH_NODISCARD static StringBase Format(StringViewBase<Ch> fmt, const Args&... args)
	{
		StringBase result;
		result.FormatAppend(fmt, args...);
		return result;
	}

	template <class Arg>
	NH_NODISCARD static constexpr U64 MaxFormatLength() noexcept
	{
		using T = Decayed<Arg>;
		if constexpr (IsSame<T, U8>) { return 3; }
		else if constexpr (IsSame<T, U16>) { return 5; }
		else if constexpr (IsSame<T, U32> || IsSame<T, UL32>) { return 10; }
		else if constexpr (IsSame<T, U64>) { return 20; }
		else if constexpr (IsSame<T, I8>) { return 4; }
		else if constexpr (IsSame<T, I16>) { return 6; }
		else if constexpr (IsSame<T, I32> || IsSame<T, L32>) { return 11; }
		else if constexpr (IsSame<T, I64>) { return 20; }
		else if constexpr (IsSame<T, F32>) { return 48; }
		else if constexpr (IsSame<T, F64> || IsSame<T, LF64>) { return 328; }
		else if constexpr (IsSame<T, bool>) { return 5; }
		else if constexpr (IsCharacter<T>) { return 4; }
		else if constexpr (IsEnum<T>) { return MaxFormatLength<UnderlyingType<T>>(); }
		else if constexpr (IsPointer<T>) { return 20; }
		else { return 64; }
	}

	template <Integer Type>
	static constexpr U64 Format(Ch* buf, Type t) noexcept
	{
		using T = RemoveQuals<Type>;
		using U = UnsignedOf<T>;

		constexpr U64 maxDigits = 24;
		Ch temp[maxDigits]{};
		Ch* ptr = temp + maxDigits;

		U val = static_cast<U>(t);
		bool neg = false;

		if constexpr (IsSigned<T>)
		{
			if (t < 0)
			{
				*buf = NegativeChar<Ch>;
				val = static_cast<U>(U{ 0 } - static_cast<U>(t));
				neg = true;
			}
		}

		while (val > 999u)
		{
			const U newVal = val / 1000u;
			const U remainder = val % 1000u;
			const Ch* digits = DecimalLookup<Ch> + (remainder * 3);
			*--ptr = digits[2];
			*--ptr = digits[1];
			*--ptr = digits[0];
			val = newVal;
		}

		const Ch* digits = DecimalLookup<Ch> + (val * 3);
		*--ptr = digits[2];
		if (val > 9u) { *--ptr = digits[1]; }
		if (val > 99u) { *--ptr = digits[0]; }

		const U64 digitCount = static_cast<U64>((temp + maxDigits) - ptr);
		if !consteval
		{
			memcpy(buf + (neg ? 1 : 0), ptr, digitCount * sizeof(Ch));
		}
		else
		{
			const U64 offset = neg ? 1 : 0;
			for (U64 i = 0; i < digitCount; ++i) { buf[offset + i] = ptr[i]; }
		}
		return digitCount + (neg ? 1 : 0);
	}

	template <FloatingPoint Type>
	static U64 Format(Ch* buf, Type t, U64 decimalCount = 5) noexcept
	{
		char ascii[64]{};
		const auto res = std::to_chars(
			ascii,
			ascii + sizeof(ascii),
			static_cast<RemoveQuals<Type>>(t),
			std::chars_format::fixed,
			static_cast<int>(decimalCount));
		const U64 count = static_cast<U64>(res.ptr - ascii);
		for (U64 i = 0; i < count; ++i)
		{
			buf[i] = static_cast<Ch>(ascii[i]);
		}
		return count;
	}

	template <Boolean Type>
	static constexpr U64 Format(Ch* buf, Type t) noexcept
	{
		const Ch* src = t ? TrueStr<Ch> : FalseStr<Ch>;
		const U64 count = t ? 4 : 5;
		for (U64 i = 0; i < count; ++i) { buf[i] = src[i]; }
		return count;
	}

	template <Enum Type>
	static constexpr U64 Format(Ch* buf, Type t) noexcept
	{
		return Format(buf, ToUnderlying(t));
	}

	NH_NODISCARD StringBase SubString(U64 start, U64 length = U64_MAX) const
	{
		const StringViewBase<Ch> sub = View().SubString(start, length);
		return StringBase(sub.Data(), sub.Size());
	}

	NH_NODISCARD StringBase FileName() const
	{
		const StringViewBase<Ch> view = View();
		const I64 fSlash = view.LastIndexOf(ForwardSlashChar<Ch>);
		const I64 bSlash = view.LastIndexOf(BackSlashChar<Ch>);
		const I64 slashIdx = bSlash > fSlash ? bSlash : fSlash;
		const U64 nameStart = slashIdx < 0 ? 0 : static_cast<U64>(slashIdx + 1);

		const I64 extIdx = view.LastIndexOf(DecimalChar<Ch>);
		if (extIdx > static_cast<I64>(nameStart))
		{
			return SubString(nameStart, static_cast<U64>(extIdx) - nameStart);
		}
		return SubString(nameStart);
	}

	NH_NODISCARD StringBase FileExtension() const
	{
		const StringViewBase<Ch> view = View();
		const I64 fSlash = view.LastIndexOf(ForwardSlashChar<Ch>);
		const I64 bSlash = view.LastIndexOf(BackSlashChar<Ch>);
		const I64 slashIdx = bSlash > fSlash ? bSlash : fSlash;

		const I64 extIdx = view.LastIndexOf(DecimalChar<Ch>);
		if (extIdx <= slashIdx || extIdx < 0)
		{
			return {};
		}
		return SubString(static_cast<U64>(extIdx + 1));
	}

	NH_NODISCARD I32 Compare(StringViewBase<Ch> other) const noexcept { return View().Compare(other); }
	NH_NODISCARD I32 CompareCI(StringViewBase<Ch> other) const noexcept { return View().CompareCI(other); }
	NH_NODISCARD bool Equals(StringViewBase<Ch> other) const noexcept { return View().Equals(other); }
	NH_NODISCARD bool EqualsCI(StringViewBase<Ch> other) const noexcept { return View().EqualsCI(other); }

	NH_NODISCARD bool CompareN(StringViewBase<Ch> other, U64 start = 0) const noexcept
	{
		return View().SubString(start, other.Size()).Equals(other);
	}

	NH_NODISCARD bool StartsWith(StringViewBase<Ch> prefix) const noexcept { return View().StartsWith(prefix); }
	NH_NODISCARD bool StartsWith(Ch c) const noexcept { return View().StartsWith(c); }
	NH_NODISCARD bool EndsWith(StringViewBase<Ch> suffix) const noexcept { return View().EndsWith(suffix); }
	NH_NODISCARD bool EndsWith(Ch c) const noexcept { return View().EndsWith(c); }
	NH_NODISCARD bool Contains(StringViewBase<Ch> needle) const noexcept { return View().Contains(needle); }
	NH_NODISCARD bool Contains(Ch c) const noexcept { return View().Contains(c); }

	NH_NODISCARD U64 Find(Ch c, U64 start = 0) const noexcept { return View().Find(c, start); }
	NH_NODISCARD U64 Find(StringViewBase<Ch> needle, U64 start = 0) const noexcept { return View().Find(needle, start); }
	NH_NODISCARD U64 FindLast(Ch c, U64 pos = Npos) const noexcept { return View().FindLast(c, pos); }
	NH_NODISCARD U64 FindLast(StringViewBase<Ch> needle, U64 pos = Npos) const noexcept { return View().FindLast(needle, pos); }
	NH_NODISCARD U64 FindFirstOf(StringViewBase<Ch> chars, U64 start = 0) const noexcept { return View().FindFirstOf(chars, start); }
	NH_NODISCARD U64 FindFirstNotOf(StringViewBase<Ch> chars, U64 start = 0) const noexcept { return View().FindFirstNotOf(chars, start); }
	NH_NODISCARD U64 FindFirstNotOf(Ch c, U64 start = 0) const noexcept { return View().FindFirstNotOf(c, start); }
	NH_NODISCARD U64 FindLastOf(StringViewBase<Ch> chars, U64 pos = Npos) const noexcept { return View().FindLastOf(chars, pos); }
	NH_NODISCARD U64 FindLastNotOf(StringViewBase<Ch> chars, U64 pos = Npos) const noexcept { return View().FindLastNotOf(chars, pos); }

	NH_NODISCARD I64 IndexOf(Ch find, U64 start = 0) const noexcept { return View().IndexOf(find, start); }
	NH_NODISCARD I64 IndexOf(StringViewBase<Ch> find, U64 start = 0) const noexcept { return View().IndexOf(find, start); }
	NH_NODISCARD I64 LastIndexOf(Ch find, U64 startFromEnd = 0) const noexcept { return View().LastIndexOf(find, startFromEnd); }
	NH_NODISCARD I64 LastIndexOf(StringViewBase<Ch> find, U64 startFromEnd = 0) const noexcept { return View().LastIndexOf(find, startFromEnd); }
	NH_NODISCARD I64 IndexOfNot(Ch find, U64 start = 0) const noexcept { return View().IndexOfNot(find, start); }

	NH_NODISCARD bool IsHeap() const noexcept { return mode == HeapMode; }
	NH_NODISCARD bool IsSmall() const noexcept { return mode != HeapMode; }

	NH_NODISCARD U64 Size() const noexcept { return IsHeap() ? storage.heap.size : static_cast<U64>(mode); }
	NH_NODISCARD U64 Length() const noexcept { return Size(); }
	NH_NODISCARD U64 Capacity() const noexcept { return IsHeap() ? storage.heap.capacity : SsoCapacity; }
	NH_NODISCARD bool Empty() const noexcept { return Size() == 0; }
	NH_NODISCARD bool Blank() const noexcept { return View().Blank(); }

	NH_NODISCARD const Ch* CStr() const noexcept { return IsHeap() ? storage.heap.data : storage.sso; }

	template <class Self>
	NH_NODISCARD auto* Data(this Self&& self) noexcept
	{
		using RetPtr = Conditional<IsConst<RemoveReference<Self>>, const Ch*, Ch*>;
		return static_cast<RetPtr>(self.IsHeap() ? self.storage.heap.data : self.storage.sso);
	}

	template <class Self>
	NH_NODISCARD auto& operator[](this Self&& self, U64 index) noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(index < self.Size());
#endif
		return self.Data()[index];
	}

	template <class Self>
	NH_NODISCARD auto& Get(this Self&& self, U64 index) noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(index < self.Size());
#endif
		return self.Data()[index];
	}

	template <class Self>
	NH_NODISCARD auto& Front(this Self&& self) noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(self.Size() > 0);
#endif
		return self.Data()[0];
	}

	template <class Self>
	NH_NODISCARD auto& Back(this Self&& self) noexcept
	{
#ifdef ASSERTIONS_ENABLED
		ASSERT(self.Size() > 0);
#endif
		return self.Data()[self.Size() - 1];
	}

	template <class Self>
	NH_NODISCARD auto* begin(this Self&& self) noexcept { return self.Data(); }

	template <class Self>
	NH_NODISCARD auto* end(this Self&& self) noexcept { return self.Data() + self.Size(); }

	NH_NODISCARD const Ch* cbegin() const noexcept { return Data(); }
	NH_NODISCARD const Ch* cend() const noexcept { return Data() + Size(); }

	NH_NODISCARD StringViewBase<Ch> View() const noexcept { return StringViewBase<Ch>(Data(), Size()); }
	NH_NODISCARD operator StringViewBase<Ch>() const noexcept { return View(); }
	NH_NODISCARD explicit operator bool() const noexcept { return !Empty(); }

	NH_NODISCARD U64 Hash() const noexcept { return Hashing::StringChars(Data(), Size()); }

	StringBase& operator+=(Ch c) { Push(c); return *this; }
	StringBase& operator+=(const Ch* str) { if (str) { AppendRaw(str, ::Length(str)); } return *this; }
	StringBase& operator+=(StringViewBase<Ch> view) { AppendRaw(view); return *this; }
	StringBase& operator+=(const StringBase& other) { AppendRaw(other.Data(), other.Size()); return *this; }

	template <class StdStr>
		requires ForeignStdStringLike<StdStr, Ch> && (!IsStringType<StdStr>)
	StringBase& operator+=(const StdStr& str)
	{
		AppendRaw(str.data(), static_cast<U64>(str.size()));
		return *this;
	}

	NH_NODISCARD friend StringBase operator+(const StringBase& lhs, const StringBase& rhs)
	{
		StringBase res;
		res.Reserve(lhs.Size() + rhs.Size());
		res.AppendRaw(lhs.View());
		res.AppendRaw(rhs.View());
		return res;
	}

	NH_NODISCARD friend StringBase operator+(StringBase&& lhs, const StringBase& rhs)
	{
		lhs.AppendRaw(rhs.View());
		return Move(lhs);
	}

	NH_NODISCARD friend StringBase operator+(const StringBase& lhs, StringBase&& rhs)
	{
		rhs.Insert(0, lhs.View());
		return Move(rhs);
	}

	NH_NODISCARD friend StringBase operator+(StringBase&& lhs, StringBase&& rhs)
	{
		lhs.AppendRaw(rhs.View());
		return Move(lhs);
	}

	NH_NODISCARD friend StringBase operator+(const StringBase& lhs, StringViewBase<Ch> rhs)
	{
		StringBase res;
		res.Reserve(lhs.Size() + rhs.Size());
		res.AppendRaw(lhs.View());
		res.AppendRaw(rhs);
		return res;
	}

	NH_NODISCARD friend StringBase operator+(StringBase&& lhs, StringViewBase<Ch> rhs)
	{
		lhs.AppendRaw(rhs);
		return Move(lhs);
	}

	NH_NODISCARD friend StringBase operator+(StringViewBase<Ch> lhs, const StringBase& rhs)
	{
		StringBase res;
		res.Reserve(lhs.Size() + rhs.Size());
		res.AppendRaw(lhs);
		res.AppendRaw(rhs.View());
		return res;
	}

	NH_NODISCARD friend StringBase operator+(StringViewBase<Ch> lhs, StringBase&& rhs)
	{
		rhs.Insert(0, lhs);
		return Move(rhs);
	}

	NH_NODISCARD friend StringBase operator+(const StringBase& lhs, const Ch* rhs)
	{
		const U64 rLen = ::Length(rhs);
		StringBase res;
		res.Reserve(lhs.Size() + rLen);
		res.AppendRaw(lhs.View());
		res.AppendRaw(rhs, rLen);
		return res;
	}

	NH_NODISCARD friend StringBase operator+(StringBase&& lhs, const Ch* rhs)
	{
		if (rhs) { lhs.AppendRaw(rhs, ::Length(rhs)); }
		return Move(lhs);
	}

	NH_NODISCARD friend StringBase operator+(const Ch* lhs, const StringBase& rhs)
	{
		const U64 lLen = ::Length(lhs);
		StringBase res;
		res.Reserve(lLen + rhs.Size());
		res.AppendRaw(lhs, lLen);
		res.AppendRaw(rhs.View());
		return res;
	}

	NH_NODISCARD friend StringBase operator+(const Ch* lhs, StringBase&& rhs)
	{
		if (lhs) { rhs.Insert(0, StringViewBase<Ch>(lhs)); }
		return Move(rhs);
	}

	NH_NODISCARD friend StringBase operator+(const StringBase& lhs, Ch rhs)
	{
		StringBase res;
		res.Reserve(lhs.Size() + 1);
		res.AppendRaw(lhs.View());
		res.Push(rhs);
		return res;
	}

	NH_NODISCARD friend StringBase operator+(StringBase&& lhs, Ch rhs)
	{
		lhs.Push(rhs);
		return Move(lhs);
	}

	NH_NODISCARD friend StringBase operator+(Ch lhs, const StringBase& rhs)
	{
		StringBase res;
		res.Reserve(1 + rhs.Size());
		res.Push(lhs);
		res.AppendRaw(rhs.View());
		return res;
	}

	NH_NODISCARD friend StringBase operator+(Ch lhs, StringBase&& rhs)
	{
		rhs.Insert(0, lhs);
		return Move(rhs);
	}

	NH_NODISCARD friend bool operator==(const StringBase& lhs, const StringBase& rhs) noexcept
	{
		return lhs.View().Equals(rhs.View());
	}

	NH_NODISCARD friend bool operator==(const StringBase& lhs, StringViewBase<Ch> rhs) noexcept
	{
		return lhs.View().Equals(rhs);
	}

	NH_NODISCARD friend bool operator==(const StringBase& lhs, const Ch* rhs) noexcept
	{
		return lhs.View().Equals(StringViewBase<Ch>(rhs));
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const StringBase& lhs, const StringBase& rhs) noexcept
	{
		return lhs.View() <=> rhs.View();
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const StringBase& lhs, StringViewBase<Ch> rhs) noexcept
	{
		return lhs.View() <=> rhs;
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const StringBase& lhs, const Ch* rhs) noexcept
	{
		return lhs.View() <=> StringViewBase<Ch>(rhs);
	}

private:
	static constexpr U8 HeapMode = 0xFFu;

	struct HeapStorage
	{
		Ch* data;
		U64 size;
		U64 capacity;
	};

	union Storage
	{
		HeapStorage heap;
		Ch sso[SsoCapacity + 1];
	};

	Ch* MutableData() noexcept
	{
		return IsHeap() ? storage.heap.data : storage.sso;
	}

	void SetSizeAndTerminate(U64 newSize) noexcept
	{
		if (IsHeap())
		{
			storage.heap.size = newSize;
			storage.heap.data[newSize] = static_cast<Ch>(0);
		}
		else
		{
			mode = static_cast<U8>(newSize);
			storage.sso[newSize] = static_cast<Ch>(0);
		}
	}

	static bool IsAliased(const Ch* ptr, const Ch* buf, U64 len) noexcept
	{
		return ptr >= buf && ptr <= buf + len;
	}

	void ReallocateHeap(U64 newCapacity)
	{
		Ch* newData = AllocateElements<Ch>(newCapacity + 1);
		const U64 curSize = Size();
		const Ch* oldData = Data();
		memcpy(newData, oldData, (curSize + 1) * sizeof(Ch));

		if (IsHeap())
		{
			FreeElements(storage.heap.data);
		}

		storage.heap.data = newData;
		storage.heap.size = curSize;
		storage.heap.capacity = newCapacity;
		mode = HeapMode;
	}

	template <class Arg>
	static U64 EstimateArgLength(const Arg& arg, const FormatSpec& spec) noexcept;

	template <class Arg>
	static void FormatArgInto(StringBase& out, const Arg& arg, const FormatSpec& spec);

	Storage storage{};
	U8 mode = 0;
};

static_assert(sizeof(StringBase<C>) == 32, "StringBase<C> should be 32 bytes with 23-char SSO.");

using String = StringBase<C>;
using String8 = StringBase<C8>;
using String16 = StringBase<C16>;
using String32 = StringBase<C32>;
using WString = StringBase<CW>;
using StringW = WString;

namespace StringDetail
{
	template <Character Ch>
	inline void AppendPadded(StringBase<Ch>& out, typename TypeTraits::TypeIdentityImpl<const Ch*>::TypeResult prefix, U64 prefixLen, typename TypeTraits::TypeIdentityImpl<const Ch*>::TypeResult body, U64 bodyLen, const FormatSpec& spec, bool defaultRightAlign)
	{
		const U64 contentLen = prefixLen + bodyLen;
		if (spec.width <= contentLen)
		{
			if (prefixLen > 0) { out.AppendRaw(prefix, prefixLen); }
			if (bodyLen > 0) { out.AppendRaw(body, bodyLen); }
			return;
		}

		const U64 padCount = spec.width - contentLen;
		const C align = spec.align != '\0' ? spec.align : (defaultRightAlign ? '>' : '<');

		const Ch* curBuf = out.Data();
		const U64 curSize = out.Size();
		const bool aliased = body && body >= curBuf && body <= curBuf + curSize;
		const U64 aliasOffset = aliased ? static_cast<U64>(body - curBuf) : 0;

		out.Reserve(curSize + spec.width);
		if (aliased) { body = out.Data() + aliasOffset; }

		if (spec.zeroPad && spec.align == '\0')
		{
			if (prefixLen > 0) { out.AppendRaw(prefix, prefixLen); }
			out.AppendChar(padCount, static_cast<Ch>('0'));
			if (bodyLen > 0) { out.AppendRaw(body, bodyLen); }
			return;
		}

		const Ch fill = static_cast<Ch>(spec.fill);
		if (align == '<')
		{
			if (prefixLen > 0) { out.AppendRaw(prefix, prefixLen); }
			if (bodyLen > 0) { out.AppendRaw(body, bodyLen); }
			out.AppendChar(padCount, fill);
		}
		else if (align == '^')
		{
			const U64 leftPad = padCount / 2;
			const U64 rightPad = padCount - leftPad;
			out.AppendChar(leftPad, fill);
			if (prefixLen > 0) { out.AppendRaw(prefix, prefixLen); }
			if (bodyLen > 0) { out.AppendRaw(body, bodyLen); }
			out.AppendChar(rightPad, fill);
		}
		else
		{
			out.AppendChar(padCount, fill);
			if (prefixLen > 0) { out.AppendRaw(prefix, prefixLen); }
			if (bodyLen > 0) { out.AppendRaw(body, bodyLen); }
		}
	}

	template <Character Ch, Character OtherCh>
	inline void AppendTranscoded(StringBase<Ch>& out, const OtherCh* src, U64 srcLen, const FormatSpec& spec)
	{
		if constexpr (sizeof(Ch) == sizeof(OtherCh))
		{
			U64 actualLen = srcLen;
			if (spec.precision >= 0 && static_cast<U64>(spec.precision) < actualLen)
			{
				actualLen = static_cast<U64>(spec.precision);
			}

			if constexpr (IsSame<Ch, OtherCh>)
			{
				AppendPadded(out, nullptr, 0, src, actualLen, spec, false);
			}
			else
			{
				const Ch* casted = reinterpret_cast<const Ch*>(src);
				AppendPadded(out, nullptr, 0, casted, actualLen, spec, false);
			}
		}
		else
		{
			const U64 outLen = Unicode::EncodedLength<Ch>(src, srcLen);
			if (!spec.HasPadding() && spec.precision < 0)
			{
				const U64 oldSize = out.Size();
				out.Resize(oldSize + outLen);
				Unicode::TranscodeInto<Ch>(out.Data() + oldSize, src, srcLen);
			}
			else
			{
				StringBase<Ch> tmp;
				tmp.Resize(outLen);
				Unicode::TranscodeInto<Ch>(tmp.Data(), src, srcLen);
				U64 actualLen = tmp.Size();
				if (spec.precision >= 0 && static_cast<U64>(spec.precision) < actualLen)
				{
					actualLen = static_cast<U64>(spec.precision);
				}
				AppendPadded(out, nullptr, 0, tmp.Data(), actualLen, spec, false);
			}
		}
	}

	template <Character Ch, Integer IntT>
	inline void FormatIntegerTo(StringBase<Ch>& out, IntT value, const FormatSpec& spec)
	{
		using T = RemoveQuals<IntT>;
		using U = UnsignedOf<T>;

		Ch prefix[4]{};
		U64 prefixLen = 0;
		U mag = static_cast<U>(value);

		if constexpr (IsSigned<T>)
		{
			if (value < 0)
			{
				prefix[prefixLen++] = NegativeChar<Ch>;
				mag = static_cast<U>(U{ 0 } - static_cast<U>(value));
			}
			else if (spec.sign == '+' || spec.sign == ' ')
			{
				prefix[prefixLen++] = static_cast<Ch>(spec.sign);
			}
		}
		else
		{
			if (spec.sign == '+' || spec.sign == ' ')
			{
				prefix[prefixLen++] = static_cast<Ch>(spec.sign);
			}
		}

		Ch digitsBuf[72]{};
		Ch* ptr = digitsBuf + 72;

		const C fmtType = spec.type;
		if (fmtType == 'x' || fmtType == 'X')
		{
			const bool upper = (fmtType == 'X');
			if (spec.altForm)
			{
				prefix[prefixLen++] = static_cast<Ch>('0');
				prefix[prefixLen++] = static_cast<Ch>(upper ? 'X' : 'x');
			}
			const auto& table = upper ? HexUpperTable<Ch> : HexLowerTable<Ch>;
			if (mag == 0)
			{
				*--ptr = static_cast<Ch>('0');
			}
			else
			{
				while (mag > 0)
				{
					*--ptr = table[mag & 0xFu];
					mag >>= 4;
				}
			}
		}
		else if (fmtType == 'b' || fmtType == 'B')
		{
			if (spec.altForm)
			{
				prefix[prefixLen++] = static_cast<Ch>('0');
				prefix[prefixLen++] = static_cast<Ch>(fmtType);
			}
			if (mag == 0)
			{
				*--ptr = static_cast<Ch>('0');
			}
			else
			{
				while (mag > 0)
				{
					*--ptr = static_cast<Ch>('0' + (mag & 1u));
					mag >>= 1;
				}
			}
		}
		else if (fmtType == 'o')
		{
			if (spec.altForm && mag != 0)
			{
				prefix[prefixLen++] = static_cast<Ch>('0');
			}
			if (mag == 0)
			{
				*--ptr = static_cast<Ch>('0');
			}
			else
			{
				while (mag > 0)
				{
					*--ptr = static_cast<Ch>('0' + (mag & 7u));
					mag >>= 3;
				}
			}
		}
		else
		{
			while (mag > 999u)
			{
				const U next = mag / 1000u;
				const U rem = mag % 1000u;
				const Ch* d = DecimalLookup<Ch> + (rem * 3);
				*--ptr = d[2];
				*--ptr = d[1];
				*--ptr = d[0];
				mag = next;
			}
			const Ch* d = DecimalLookup<Ch> + (mag * 3);
			*--ptr = d[2];
			if (mag > 9u) { *--ptr = d[1]; }
			if (mag > 99u) { *--ptr = d[0]; }
		}

		const U64 digitLen = static_cast<U64>((digitsBuf + 72) - ptr);
		AppendPadded(out, prefix, prefixLen, ptr, digitLen, spec, true);
	}

	template <Character Ch, FloatingPoint FloatT>
	inline void FormatFloatTo(StringBase<Ch>& out, FloatT value, const FormatSpec& spec)
	{
		const double dval = static_cast<double>(value);
		const bool neg = std::signbit(dval);
		const bool upper = (spec.type == 'F' || spec.type == 'E' || spec.type == 'G');

		Ch prefix[2]{};
		U64 prefixLen = 0;
		if (neg) { prefix[prefixLen++] = NegativeChar<Ch>; }
		else if (spec.sign == '+' || spec.sign == ' ') { prefix[prefixLen++] = static_cast<Ch>(spec.sign); }

		if (std::isnan(dval))
		{
			const C* txt = upper ? "NAN" : "nan";
			Ch body[3] = { static_cast<Ch>(txt[0]), static_cast<Ch>(txt[1]), static_cast<Ch>(txt[2]) };
			AppendPadded(out, prefix, prefixLen, body, 3, spec, true);
			return;
		}
		if (std::isinf(dval))
		{
			const C* txt = upper ? "INF" : "inf";
			Ch body[3] = { static_cast<Ch>(txt[0]), static_cast<Ch>(txt[1]), static_cast<Ch>(txt[2]) };
			AppendPadded(out, prefix, prefixLen, body, 3, spec, true);
			return;
		}

		const FloatT absVal = neg ? -value : value;
		char ascii[384]{};
		std::to_chars_result res{};

		if (spec.type == 'f' || spec.type == 'F')
		{
			const int prec = spec.precision >= 0 ? spec.precision : 6;
			res = std::to_chars(ascii, ascii + sizeof(ascii), absVal, std::chars_format::fixed, prec);
		}
		else if (spec.type == 'e' || spec.type == 'E')
		{
			const int prec = spec.precision >= 0 ? spec.precision : 6;
			res = std::to_chars(ascii, ascii + sizeof(ascii), absVal, std::chars_format::scientific, prec);
		}
		else if (spec.type == 'g' || spec.type == 'G')
		{
			if (spec.precision >= 0)
			{
				res = std::to_chars(ascii, ascii + sizeof(ascii), absVal, std::chars_format::general, spec.precision);
			}
			else
			{
				res = std::to_chars(ascii, ascii + sizeof(ascii), absVal, std::chars_format::general);
			}
		}
		else if (spec.precision >= 0)
		{
			res = std::to_chars(ascii, ascii + sizeof(ascii), absVal, std::chars_format::fixed, spec.precision);
		}
		else
		{
			res = std::to_chars(ascii, ascii + sizeof(ascii), absVal);
		}

		const U64 len = static_cast<U64>(res.ptr - ascii);
		if (upper)
		{
			for (U64 i = 0; i < len; ++i)
			{
				if (ascii[i] == 'e') { ascii[i] = 'E'; }
			}
		}

		if constexpr (IsSame<Ch, C>)
		{
			AppendPadded(out, prefix, prefixLen, ascii, len, spec, true);
		}
		else
		{
			Ch wide[384]{};
			for (U64 i = 0; i < len; ++i) { wide[i] = static_cast<Ch>(ascii[i]); }
			AppendPadded(out, prefix, prefixLen, wide, len, spec, true);
		}
	}
}

template <class Type, Character Ch>
struct StringFormatter
{
	static U64 EstimateLength(const Type& value, const FormatSpec& spec) noexcept
	{
		using T = Decayed<Type>;
		U64 est = 16;

		if constexpr (IsStringType<T> || IsStringViewType<T>)
		{
			est = value.Size();
		}
		else if constexpr (IsStringLiteral<T>)
		{
			est = value ? ::Length(value) : 0;
		}
		else if constexpr (requires(const T& s) { typename T::traits_type; s.data(); s.size(); })
		{
			est = static_cast<U64>(value.size());
		}
		else
		{
			est = StringBase<Ch>::template MaxFormatLength<T>();
		}

		return est > spec.width ? est : static_cast<U64>(spec.width);
	}

	static void FormatTo(StringBase<Ch>& out, const Type& value, const FormatSpec& spec)
	{
		using T = Decayed<Type>;

		if constexpr (IsBoolean<T>)
		{
			if (spec.type == 'd' || spec.type == 'x' || spec.type == 'X' || spec.type == 'b' || spec.type == 'o')
			{
				StringDetail::FormatIntegerTo(out, static_cast<U32>(value ? 1u : 0u), spec);
			}
			else
			{
				const Ch* txt = value ? TrueStr<Ch> : FalseStr<Ch>;
				const U64 len = value ? 4 : 5;
				StringDetail::AppendPadded(out, nullptr, 0, txt, len, spec, false);
			}
		}
		else if constexpr (IsCharacter<T>)
		{
			if (spec.type == 'd' || spec.type == 'x' || spec.type == 'X' || spec.type == 'b' || spec.type == 'o')
			{
				StringDetail::FormatIntegerTo(out, static_cast<U32>(static_cast<UnsignedOf<T>>(value)), spec);
			}
			else if constexpr (sizeof(T) == sizeof(Ch))
			{
				const Ch ch = static_cast<Ch>(value);
				StringDetail::AppendPadded(out, nullptr, 0, &ch, 1, spec, false);
			}
			else
			{
				Ch encoded[4]{};
				const U64 len = Unicode::EncodeCodePoint<Ch>(static_cast<C32>(static_cast<UnsignedOf<T>>(value)), encoded);
				StringDetail::AppendPadded(out, nullptr, 0, encoded, len, spec, false);
			}
		}
		else if constexpr (IsInteger<T>)
		{
			StringDetail::FormatIntegerTo(out, value, spec);
		}
		else if constexpr (IsFloatingPoint<T>)
		{
			StringDetail::FormatFloatTo(out, value, spec);
		}
		else if constexpr (IsEnum<T>)
		{
			StringDetail::FormatIntegerTo(out, ToUnderlying(value), spec);
		}
		else if constexpr (IsStringType<T> || IsStringViewType<T>)
		{
			StringDetail::AppendTranscoded(out, value.Data(), value.Size(), spec);
		}
		else if constexpr (IsStringLiteral<T>)
		{
			if (value)
			{
				StringDetail::AppendTranscoded(out, value, ::Length(value), spec);
			}
		}
		else if constexpr (requires(const T& s) { typename T::traits_type; s.data(); s.size(); })
		{
			StringDetail::AppendTranscoded(out, value.data(), static_cast<U64>(value.size()), spec);
		}
		else if constexpr (IsNullPointer<T>)
		{
			const Ch txt[7] = { static_cast<Ch>('n'), static_cast<Ch>('u'), static_cast<Ch>('l'), static_cast<Ch>('l'), static_cast<Ch>('p'), static_cast<Ch>('t'), static_cast<Ch>('r') };
			StringDetail::AppendPadded(out, nullptr, 0, txt, 7, spec, false);
		}
		else if constexpr (IsNonStringPointer<T>)
		{
			FormatSpec ptrSpec = spec;
			if (ptrSpec.type == '\0' || ptrSpec.type == 'p')
			{
				ptrSpec.type = 'x';
				ptrSpec.altForm = true;
			}
			StringDetail::FormatIntegerTo(out, reinterpret_cast<U64>(value), ptrSpec);
		}
		else if constexpr (requires(const T& v) { { v.ToString() }; })
		{
			const auto s = value.ToString();
			StringDetail::AppendTranscoded(out, s.Data(), s.Size(), spec);
		}
		else
		{
			static_assert(False<T>, "No StringFormatter<Type, Ch> specialization found for this type.");
		}
	}
};

template <Character Ch>
template <class Arg>
inline U64 StringBase<Ch>::EstimateArgLength(const Arg& arg, const FormatSpec& spec) noexcept
{
	using CleanT = Decayed<Arg>;
	if constexpr (requires { { StringFormatter<CleanT, Ch>::EstimateLength(arg, spec) } -> Convertible<U64>; })
	{
		return StringFormatter<CleanT, Ch>::EstimateLength(arg, spec);
	}
	else
	{
		return spec.width > 16 ? static_cast<U64>(spec.width) : 16;
	}
}

template <Character Ch>
template <class Arg>
inline void StringBase<Ch>::FormatArgInto(StringBase<Ch>& out, const Arg& arg, const FormatSpec& spec)
{
	using CleanT = Decayed<Arg>;
	if constexpr (IsStringLiteral<RemoveReference<Arg>>)
	{
		if (arg)
		{
			StringDetail::AppendTranscoded(out, arg, ::Length(arg), spec);
		}
	}
	else
	{
		StringFormatter<CleanT, Ch>::FormatTo(out, arg, spec);
	}
}

template <Character Ch = C, class... Args>
NH_NODISCARD inline StringBase<Ch> Format(StringViewBase<Ch> fmt, const Args&... args)
{
	return StringBase<Ch>::Format(fmt, args...);
}

template <Character Ch, class... Args>
NH_NODISCARD inline StringBase<Ch> Format(const Ch* fmt, const Args&... args)
{
	return StringBase<Ch>::Format(StringViewBase<Ch>(fmt), args...);
}

template <Character To, Character From>
NH_NODISCARD inline StringBase<To> ConvertString(StringViewBase<From> input)
{
	if (input.Empty()) { return {}; }
	if constexpr (IsSame<From, To>) { return StringBase<To>(input.Data(), input.Size()); }

	const U64 outLen = Unicode::EncodedLength<To>(input.Data(), input.Size());
	StringBase<To> result;
	result.Resize(outLen);
	Unicode::TranscodeInto<To>(result.Data(), input.Data(), input.Size());
	return result;
}

template <Character To, Character From>
NH_NODISCARD inline StringBase<To> ConvertString(const StringBase<From>& input)
{
	return ConvertString<To>(input.View());
}

template <Character To, Character From>
NH_NODISCARD inline StringBase<To> ConvertString(const From* input)
{
	return ConvertString<To>(StringViewBase<From>(input));
}

template <Character To, Character From>
NH_NODISCARD inline StringViewBase<To> ConvertView(StringViewBase<From> input)
{
	thread_local StringBase<To> scratch;
	scratch = ConvertString<To>(input);
	return scratch.View();
}

template <Character To, Character From>
NH_NODISCARD inline StringViewBase<To> ConvertToView(const StringBase<From>& input)
{
	return ConvertView<To>(input.View());
}
