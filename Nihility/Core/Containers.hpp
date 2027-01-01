#pragma once

#include "Defines.hpp"

#include "Platform/Memory.hpp"
#include "Math/Hashing.hpp"
#include "Containers/Array.hpp"
#include "Containers/Vector.hpp"
#include "Containers/Stack.hpp"
#include "Containers/Queue.hpp"
#include "Containers/Hashmap.hpp"
#include "Containers/Hashset.hpp"
#include "Containers/StringView.hpp"
#include "Containers/String.hpp"
#include "Containers/Path.hpp"

#include "Math/MathLib.hpp"

#include <span>

template <Character Ch>
struct StringFormatter<Vector2, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector2& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<F32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector3, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector3& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<F32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector4, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector4& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<F32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, v.w, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector2Int, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector2Int& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<I32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector3Int, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector3Int& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<I32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector4Int, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector4Int& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<I32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<I32, Ch>::FormatTo(out, v.w, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector2UInt, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector2UInt& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<U32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector3UInt, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector3UInt& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<U32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Vector4UInt, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Vector4UInt& v, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<U32, Ch>::FormatTo(out, v.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.z, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<U32, Ch>::FormatTo(out, v.w, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Quaternion2, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Quaternion2& q, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<F32, Ch>::FormatTo(out, q.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, q.y, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Quaternion3, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Quaternion3& q, const FormatSpec&)
	{
		out.Push(static_cast<Ch>('('));
		StringFormatter<F32, Ch>::FormatTo(out, q.x, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, q.y, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, q.z, {});
		out.Push(static_cast<Ch>(','));
		out.Push(static_cast<Ch>(' '));
		StringFormatter<F32, Ch>::FormatTo(out, q.w, {});
		out.Push(static_cast<Ch>(')'));
	}
};

template <Character Ch>
struct StringFormatter<Hashing::Hash128, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Hashing::Hash128& h, const FormatSpec&)
	{
		C hex[33]{};
		h.ToHex(hex);
		for (U32 i = 0; i < 32; ++i) { out.Push(static_cast<Ch>(hex[i])); }
	}
};

template <Character Ch>
struct StringFormatter<Hashing::Hash256, Ch>
{
	static void FormatTo(StringBase<Ch>& out, const Hashing::Hash256& h, const FormatSpec&)
	{
		C hex[65]{};
		h.ToHex(hex);
		for (U32 i = 0; i < 64; ++i) { out.Push(static_cast<Ch>(hex[i])); }
	}
};

template <>
struct Hashing::Hasher<Vector2Int>
{
	NH_NODISCARD constexpr U64 operator()(const Vector2Int& v) const noexcept
	{
		return Hashing::Spatial2D(v.x, v.y);
	}
};

template <>
struct Hashing::Hasher<Vector3Int>
{
	NH_NODISCARD constexpr U64 operator()(const Vector3Int& v) const noexcept
	{
		return Hashing::Spatial3D(v.x, v.y, v.z);
	}
};

template <>
struct Hashing::Hasher<Vector4Int>
{
	NH_NODISCARD constexpr U64 operator()(const Vector4Int& v) const noexcept
	{
		return Hashing::Combine(Hashing::Spatial3D(v.x, v.y, v.z), static_cast<U64>(static_cast<U32>(v.w)));
	}
};

template <>
struct Hashing::Hasher<Vector2UInt>
{
	NH_NODISCARD constexpr U64 operator()(const Vector2UInt& v) const noexcept
	{
		return Hashing::Spatial2D(static_cast<I32>(v.x), static_cast<I32>(v.y));
	}
};

template <>
struct Hashing::Hasher<Vector3UInt>
{
	NH_NODISCARD constexpr U64 operator()(const Vector3UInt& v) const noexcept
	{
		return Hashing::Spatial3D(static_cast<I32>(v.x), static_cast<I32>(v.y), static_cast<I32>(v.z));
	}
};

template <>
struct Hashing::Hasher<Vector4UInt>
{
	NH_NODISCARD constexpr U64 operator()(const Vector4UInt& v) const noexcept
	{
		return Hashing::Combine(Hashing::Spatial3D(static_cast<I32>(v.x), static_cast<I32>(v.y), static_cast<I32>(v.z)), static_cast<U64>(v.w));
	}
};

template <>
struct Hashing::Hasher<Vector2>
{
	NH_NODISCARD constexpr U64 operator()(const Vector2& v) const noexcept
	{
		const U32 bx = (v.x == 0.0f) ? 0u : TypePun<U32>(v.x);
		const U32 by = (v.y == 0.0f) ? 0u : TypePun<U32>(v.y);
		return Hashing::Spatial2D(static_cast<I32>(bx), static_cast<I32>(by));
	}
};

template <>
struct Hashing::Hasher<Vector3>
{
	NH_NODISCARD constexpr U64 operator()(const Vector3& v) const noexcept
	{
		const U32 bx = (v.x == 0.0f) ? 0u : TypePun<U32>(v.x);
		const U32 by = (v.y == 0.0f) ? 0u : TypePun<U32>(v.y);
		const U32 bz = (v.z == 0.0f) ? 0u : TypePun<U32>(v.z);
		return Hashing::Spatial3D(static_cast<I32>(bx), static_cast<I32>(by), static_cast<I32>(bz));
	}
};

template <>
struct Hashing::Hasher<Vector4>
{
	NH_NODISCARD constexpr U64 operator()(const Vector4& v) const noexcept
	{
		const U32 bx = (v.x == 0.0f) ? 0u : TypePun<U32>(v.x);
		const U32 by = (v.y == 0.0f) ? 0u : TypePun<U32>(v.y);
		const U32 bz = (v.z == 0.0f) ? 0u : TypePun<U32>(v.z);
		const U32 bw = (v.w == 0.0f) ? 0u : TypePun<U32>(v.w);
		return Hashing::Combine(Hashing::Spatial3D(static_cast<I32>(bx), static_cast<I32>(by), static_cast<I32>(bz)), static_cast<U64>(bw));
	}
};
