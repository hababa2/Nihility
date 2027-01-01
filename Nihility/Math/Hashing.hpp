#pragma once

#include "Defines.hpp"

#include <bit>
#include <compare>
#include <cstring>

#if defined(_MSC_VER) && defined(_M_X64)
#	include <intrin.h>
#endif

// ============================================================================
// Nihility Hashing Library
//
// Specialized, C++23 constexpr-capable hash functions organized by use case:
//   - Integer / Bit Mixers : Mix32, SplitMix64 (Mix64), WyMix, FibonacciHash, Combine
//   - Spatial / Grid       : Spatial2D, Spatial3D, MortonEncode2D, MortonDecode2D
//   - Compile-time / IDs   : FNV1a32, FNV1a64, FNV1a32CI, FNV1a64CI, FNV1a32CanonicalPath
//   - Hash Tables / Fast   : WyHash64 (fastest general-purpose 64-bit hash, SMHasher 100%)
//   - Streaming / Cache    : XXHash64, XXHash64Stream (high-throughput bulk content & caches)
//   - Seeded / 128-bit     : Murmur3_32, Murmur3_128 (32-bit seeded & 128-bit fingerprints)
//   - Checksums / Packets  : CRC32 (IEEE 802.3), CRC32C (Castagnoli)
//   - Cryptographic        : SHA256, SHA256Stream (256-bit tamper-resistant digests)
//   - Switch-Case Strings  : Hash, HashCI, Hash32, HashCI32, _Hash, _HashCI, _Hash32, _HashCI32
// ============================================================================

class Hashing
{
public:
	// ------------------------------------------------------------------------
	// Digest Types
	// ------------------------------------------------------------------------

	struct Hash128
	{
		U64 low = 0;
		U64 high = 0;

		NH_NODISCARD constexpr bool operator==(const Hash128& other) const noexcept = default;
		NH_NODISCARD constexpr auto operator<=>(const Hash128& other) const noexcept = default;

		NH_NODISCARD constexpr U64 Fold64() const noexcept
		{
			U64 x = low ^ (high * 0x9E3779B97F4A7C15ULL);
			x ^= x >> 30;
			x *= 0xBF58476D1CE4E5B9ULL;
			x ^= x >> 27;
			x *= 0x94D049BB133111EBULL;
			x ^= x >> 31;
			return x;
		}

		NH_NODISCARD constexpr U64 Hash() const noexcept { return Fold64(); }

		constexpr void ToHex(C out[33]) const noexcept
		{
			constexpr C hex[] = "0123456789abcdef";
			for (U32 i = 0; i < 16; ++i)
			{
				out[i] = hex[(high >> (60 - i * 4)) & 0xFULL];
				out[16 + i] = hex[(low >> (60 - i * 4)) & 0xFULL];
			}
			out[32] = '\0';
		}
	};

	struct Hash256
	{
		U8 bytes[32]{};

		NH_NODISCARD constexpr bool operator==(const Hash256& other) const noexcept
		{
			for (U32 i = 0; i < 32; ++i)
			{
				if (bytes[i] != other.bytes[i]) { return false; }
			}
			return true;
		}

		NH_NODISCARD constexpr bool operator!=(const Hash256& other) const noexcept
		{
			return !(*this == other);
		}

		NH_NODISCARD constexpr U64 Fold64() const noexcept
		{
			U64 h = 0xCBF29CE484222325ULL;
			for (U32 i = 0; i < 4; ++i)
			{
				U64 lane = 0;
				for (U32 b = 0; b < 8; ++b)
				{
					lane |= static_cast<U64>(bytes[i * 8 + b]) << (b * 8);
				}
				h ^= lane;
				h *= 0x9E3779B97F4A7C15ULL;
				h ^= h >> 31;
			}
			return h;
		}

		NH_NODISCARD constexpr U64 Hash() const noexcept { return Fold64(); }

		constexpr void ToHex(C out[65]) const noexcept
		{
			constexpr C hex[] = "0123456789abcdef";
			for (U32 i = 0; i < 32; ++i)
			{
				out[i * 2] = hex[(bytes[i] >> 4) & 0x0Fu];
				out[i * 2 + 1] = hex[bytes[i] & 0x0Fu];
			}
			out[64] = '\0';
		}
	};

	// ------------------------------------------------------------------------
	// Low-Level Bit & Endianness Helpers
	// ------------------------------------------------------------------------

private:
	NH_NODISCARD static constexpr U32 ReadU32LE(const U8* p) noexcept
	{
		if consteval
		{
			return static_cast<U32>(p[0])
				| (static_cast<U32>(p[1]) << 8)
				| (static_cast<U32>(p[2]) << 16)
				| (static_cast<U32>(p[3]) << 24);
		}
		else
		{
#ifdef NH_LITTLE_ENDIAN
			U32 v = 0;
			std::memcpy(&v, p, sizeof(U32));
			return v;
#else
			return static_cast<U32>(p[0])
				| (static_cast<U32>(p[1]) << 8)
				| (static_cast<U32>(p[2]) << 16)
				| (static_cast<U32>(p[3]) << 24);
#endif
		}
	}

	NH_NODISCARD static constexpr U64 ReadU64LE(const U8* p) noexcept
	{
		if consteval
		{
			return static_cast<U64>(p[0])
				| (static_cast<U64>(p[1]) << 8)
				| (static_cast<U64>(p[2]) << 16)
				| (static_cast<U64>(p[3]) << 24)
				| (static_cast<U64>(p[4]) << 32)
				| (static_cast<U64>(p[5]) << 40)
				| (static_cast<U64>(p[6]) << 48)
				| (static_cast<U64>(p[7]) << 56);
		}
		else
		{
#ifdef NH_LITTLE_ENDIAN
			U64 v = 0;
			std::memcpy(&v, p, sizeof(U64));
			return v;
#else
			return static_cast<U64>(p[0])
				| (static_cast<U64>(p[1]) << 8)
				| (static_cast<U64>(p[2]) << 16)
				| (static_cast<U64>(p[3]) << 24)
				| (static_cast<U64>(p[4]) << 32)
				| (static_cast<U64>(p[5]) << 40)
				| (static_cast<U64>(p[6]) << 48)
				| (static_cast<U64>(p[7]) << 56);
#endif
		}
	}

	NH_NODISCARD static constexpr U32 ReadU32BE(const U8* p) noexcept
	{
		return (static_cast<U32>(p[0]) << 24)
			| (static_cast<U32>(p[1]) << 16)
			| (static_cast<U32>(p[2]) << 8)
			| static_cast<U32>(p[3]);
	}

	NH_NODISCARD static constexpr U64 ReadU24LE(const U8* p, U64 k) noexcept
	{
		return (static_cast<U64>(p[0]) << 16)
			| (static_cast<U64>(p[k >> 1]) << 8)
			| static_cast<U64>(p[k - 1]);
	}

	static constexpr void Mul128(U64 a, U64 b, U64& outLo, U64& outHi) noexcept
	{
		if consteval
		{
			const U64 aLo = a & 0xFFFFFFFFULL;
			const U64 aHi = a >> 32;
			const U64 bLo = b & 0xFFFFFFFFULL;
			const U64 bHi = b >> 32;

			const U64 p0 = aLo * bLo;
			const U64 p1 = aLo * bHi;
			const U64 p2 = aHi * bLo;
			const U64 p3 = aHi * bHi;

			const U64 mid = (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
			outLo = (p0 & 0xFFFFFFFFULL) | (mid << 32);
			outHi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
		}
		else
		{
#if defined(_MSC_VER) && defined(_M_X64)
			outLo = _umul128(a, b, &outHi);
#elif defined(__SIZEOF_INT128__)
			const unsigned __int128 prod = static_cast<unsigned __int128>(a) * static_cast<unsigned __int128>(b);
			outLo = static_cast<U64>(prod);
			outHi = static_cast<U64>(prod >> 64);
#else
			const U64 aLo = a & 0xFFFFFFFFULL;
			const U64 aHi = a >> 32;
			const U64 bLo = b & 0xFFFFFFFFULL;
			const U64 bHi = b >> 32;

			const U64 p0 = aLo * bLo;
			const U64 p1 = aLo * bHi;
			const U64 p2 = aHi * bLo;
			const U64 p3 = aHi * bHi;

			const U64 mid = (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
			outLo = (p0 & 0xFFFFFFFFULL) | (mid << 32);
			outHi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
#endif
		}
	}

	template<Character Ch>
	NH_NODISCARD static constexpr Ch ToLowerAscii(Ch c) noexcept
	{
		if (c >= static_cast<Ch>('A') && c <= static_cast<Ch>('Z'))
		{
			return static_cast<Ch>(c + (static_cast<Ch>('a') - static_cast<Ch>('A')));
		}
		return c;
	}

	template<U32 ReflectedPoly>
	struct CRCTable
	{
		U32 entries[256]{};

		consteval CRCTable() noexcept
		{
			for (U32 i = 0; i < 256; ++i)
			{
				U32 crc = i;
				for (U32 bit = 0; bit < 8; ++bit)
				{
					crc = (crc & 1u) ? ((crc >> 1) ^ ReflectedPoly) : (crc >> 1);
				}
				entries[i] = crc;
			}
		}
	};

	static constexpr CRCTable<0xEDB88320u> kCRC32Table{};
	static constexpr CRCTable<0x82F63B78u> kCRC32CTable{};

	static constexpr U64 kWySecret0 = 0x2D358DCCAA6C78A5ULL;
	static constexpr U64 kWySecret1 = 0x8BB84B93962EACC9ULL;
	static constexpr U64 kWySecret2 = 0x4B33A62ED433D4A3ULL;
	static constexpr U64 kWySecret3 = 0x4D5A2DA51DE1AA47ULL;

	static constexpr U64 kXXPrime1 = 0x9E3779B185EBCA87ULL;
	static constexpr U64 kXXPrime2 = 0xC2B2AE3D27D4EB4FULL;
	static constexpr U64 kXXPrime3 = 0x165667B19E3779F9ULL;
	static constexpr U64 kXXPrime4 = 0x85EBCA77C2B2AE63ULL;
	static constexpr U64 kXXPrime5 = 0x27D4EB2F165667C5ULL;

	NH_NODISCARD static constexpr U64 XXRound(U64 acc, U64 input) noexcept
	{
		acc += input * kXXPrime2;
		acc = std::rotl(acc, 31);
		acc *= kXXPrime1;
		return acc;
	}

	NH_NODISCARD static constexpr U64 XXMergeRound(U64 acc, U64 val) noexcept
	{
		val = XXRound(0, val);
		acc ^= val;
		acc = acc * kXXPrime1 + kXXPrime4;
		return acc;
	}

	NH_NODISCARD static constexpr U64 XXAvalanche(U64 h) noexcept
	{
		h ^= h >> 33;
		h *= kXXPrime2;
		h ^= h >> 29;
		h *= kXXPrime3;
		h ^= h >> 32;
		return h;
	}

	NH_NODISCARD static constexpr U32 MurmurFMix32(U32 h) noexcept
	{
		h ^= h >> 16;
		h *= 0x85EBCA6Bu;
		h ^= h >> 13;
		h *= 0xC2B2AE35u;
		h ^= h >> 16;
		return h;
	}

	NH_NODISCARD static constexpr U64 MurmurFMix64(U64 k) noexcept
	{
		k ^= k >> 33;
		k *= 0xFF51AFD7ED558CCDULL;
		k ^= k >> 33;
		k *= 0xC4CEB9FE1A85EC53ULL;
		k ^= k >> 33;
		return k;
	}

	static constexpr U32 kSHA256K[64] = {
		0x428A2F98u, 0x71374491u, 0xB5C0FBCFu, 0xE9B5DBA5u, 0x3956C25Bu, 0x59F111F1u, 0x923F82A4u, 0xAB1C5ED5u,
		0xD807AA98u, 0x12835B01u, 0x243185BEu, 0x550C7DC3u, 0x72BE5D74u, 0x80DEB1FEu, 0x9BDC06A7u, 0xC19BF174u,
		0xE49B69C1u, 0xEFBE4786u, 0x0FC19DC6u, 0x240CA1CCu, 0x2DE92C6Fu, 0x4A7484AAu, 0x5CB0A9DCu, 0x76F988DAu,
		0x983E5152u, 0xA831C66Du, 0xB00327C8u, 0xBF597FC7u, 0xC6E00BF3u, 0xD5A79147u, 0x06CA6351u, 0x14292967u,
		0x27B70A85u, 0x2E1B2138u, 0x4D2C6DFCu, 0x53380D13u, 0x650A7354u, 0x766A0ABBu, 0x81C2C92Eu, 0x92722C85u,
		0xA2BFE8A1u, 0xA81A664Bu, 0xC24B8B70u, 0xC76C51A3u, 0xD192E819u, 0xD6990624u, 0xF40E3585u, 0x106AA070u,
		0x19A4C116u, 0x1E376C08u, 0x2748774Cu, 0x34B0BCB5u, 0x391C0CB3u, 0x4ED8AA4Au, 0x5B9CCA4Fu, 0x682E6FF3u,
		0x748F82EEu, 0x78A5636Fu, 0x84C87814u, 0x8CC70208u, 0x90BEFFFAu, 0xA4506CEBu, 0xBEF9A3F7u, 0xC67178F2u
	};

	NH_NODISCARD static constexpr U64 SpreadBits2D(U32 v) noexcept
	{
		U64 x = static_cast<U64>(v);
		x = (x | (x << 16)) & 0x0000FFFF0000FFFFULL;
		x = (x | (x << 8))  & 0x00FF00FF00FF00FFULL;
		x = (x | (x << 4))  & 0x0F0F0F0F0F0F0F0FULL;
		x = (x | (x << 2))  & 0x3333333333333333ULL;
		x = (x | (x << 1))  & 0x5555555555555555ULL;
		return x;
	}

	NH_NODISCARD static constexpr U32 CompactBits2D(U64 x) noexcept
	{
		x &= 0x5555555555555555ULL;
		x = (x | (x >> 1))  & 0x3333333333333333ULL;
		x = (x | (x >> 2))  & 0x0F0F0F0F0F0F0F0FULL;
		x = (x | (x >> 4))  & 0x00FF00FF00FF00FFULL;
		x = (x | (x >> 8))  & 0x0000FFFF0000FFFFULL;
		x = (x | (x >> 16)) & 0x00000000FFFFFFFFULL;
		return static_cast<U32>(x);
	}
public:

	// ------------------------------------------------------------------------
	// 1. Integer & Bit Mixers (Entity IDs, pointers, enums, hash combining)
	// ------------------------------------------------------------------------

	// Low-bias bijective 32-bit integer mixer (triple32 / Prospector).
	NH_NODISCARD static constexpr U32 Mix32(U32 x) noexcept
	{
		x ^= x >> 17;
		x *= 0xED5AD4BBu;
		x ^= x >> 11;
		x *= 0xAC4C1B51u;
		x ^= x >> 15;
		x *= 0x31848BABu;
		x ^= x >> 14;
		return x;
	}

	// SplitMix64 bijective 64-bit integer finalizer.
	NH_NODISCARD static constexpr U64 SplitMix64(U64 value) noexcept
	{
		value ^= value >> 30;
		value *= 0xBF58476D1CE4E5B9ULL;
		value ^= value >> 27;
		value *= 0x94D049BB133111EBULL;
		value ^= value >> 31;
		return value;
	}

	NH_NODISCARD static constexpr U64 Mix64(U64 value) noexcept
	{
		return SplitMix64(value);
	}

	// 128-bit folded multiply mixer (core building block of WyHash).
	NH_NODISCARD static constexpr U64 WyMix(U64 a, U64 b) noexcept
	{
		U64 lo = 0;
		U64 hi = 0;
		Hashing::Mul128(a, b, lo, hi);
		return lo ^ hi;
	}

	// Fast golden-ratio multiplicative hash for power-of-two table sizing (2^(64 - shift) buckets).
	NH_NODISCARD static constexpr U64 FibonacciHash(U64 value, U32 shift) noexcept
	{
		return ((value ^ (value >> shift)) * 11400714819323198485ULL) >> shift;
	}

	// Order-dependent hash combiner (golden ratio + SplitMix64).
	NH_NODISCARD static constexpr U64 Combine(U64 seed, U64 value) noexcept
	{
		return seed ^ (SplitMix64(value) + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2));
	}

	template<typename... Rest>
	NH_NODISCARD static constexpr U64 CombineAll(U64 first, U64 second, Rest... rest) noexcept
	{
		U64 acc = Combine(first, second);
		if constexpr (sizeof...(rest) > 0)
		{
			return CombineAll(acc, static_cast<U64>(rest)...);
		}
		else
		{
			return acc;
		}
	}

	// ------------------------------------------------------------------------
	// 2. Spatial & Coordinate Hashing (Tilemap chunks, broadphase grids, Morton)
	// ------------------------------------------------------------------------

	NH_NODISCARD static constexpr U64 Spatial2D(I32 x, I32 y) noexcept
	{
		const U64 packed = (static_cast<U64>(static_cast<U32>(x)) << 32) | static_cast<U64>(static_cast<U32>(y));
		return SplitMix64(packed ^ 0x9E3779B97F4A7C15ULL);
	}

	NH_NODISCARD static constexpr U64 Spatial3D(I32 x, I32 y, I32 z) noexcept
	{
		const U64 hx = static_cast<U64>(static_cast<U32>(x)) * 0x9E3779B185EBCA87ULL;
		const U64 hy = static_cast<U64>(static_cast<U32>(y)) * 0xC2B2AE3D27D4EB4FULL;
		const U64 hz = static_cast<U64>(static_cast<U32>(z)) * 0x165667B19E3779F9ULL;
		return SplitMix64(hx ^ std::rotl(hy, 21) ^ std::rotl(hz, 43));
	}

	// Interleaves bits of (x, y) into a 64-bit Z-order (Morton) curve code.
	NH_NODISCARD static constexpr U64 MortonEncode2D(U32 x, U32 y) noexcept
	{
		return Hashing::SpreadBits2D(x) | (Hashing::SpreadBits2D(y) << 1);
	}

	// Decodes a 64-bit Z-order (Morton) curve code back into (x, y).
	static constexpr void MortonDecode2D(U64 code, U32& outX, U32& outY) noexcept
	{
		outX = Hashing::CompactBits2D(code);
		outY = Hashing::CompactBits2D(code >> 1);
	}

	// ------------------------------------------------------------------------
	// 3. FNV-1a (Compile-time string switches, type hashes, AssetIds)
	// ------------------------------------------------------------------------

	static constexpr U32 FNV32OffsetBasis = 0x811C9DC5u;
	static constexpr U32 FNV32Prime       = 0x01000193u;
	static constexpr U64 FNV64OffsetBasis = 0xCBF29CE484222325ULL;
	static constexpr U64 FNV64Prime       = 0x00000100000001B3ULL;

	NH_NODISCARD static constexpr U32 FNV1a32(const U8* data, U64 length, U32 seed = FNV32OffsetBasis) noexcept
	{
		U32 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			h ^= static_cast<U32>(data[i]);
			h *= FNV32Prime;
		}
		return h;
	}

	NH_NODISCARD static inline U32 FNV1a32(const void* data, U64 length, U32 seed = FNV32OffsetBasis) noexcept
	{
		return FNV1a32(static_cast<const U8*>(data), length, seed);
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U32 FNV1a32(const Ch* str, U64 length, U32 seed = FNV32OffsetBasis) noexcept
	{
		U32 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U32>(static_cast<U8>(str[i]));
				h *= FNV32Prime;
			}
			else
			{
				const U32 v = static_cast<U32>(static_cast<UnsignedOf<Ch>>(str[i]));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFu;
					h *= FNV32Prime;
				}
			}
		}
		return h;
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U32 FNV1a32CI(const Ch* str, U64 length, U32 seed = FNV32OffsetBasis) noexcept
	{
		U32 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			const Ch c = Hashing::ToLowerAscii(str[i]);
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U32>(static_cast<U8>(c));
				h *= FNV32Prime;
			}
			else
			{
				const U32 v = static_cast<U32>(static_cast<UnsignedOf<Ch>>(c));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFu;
					h *= FNV32Prime;
				}
			}
		}
		return h;
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U32 FNV1a32CStr(const Ch* str, U32 seed = FNV32OffsetBasis) noexcept
	{
		if (!str) { return seed; }
		U32 h = seed;
		while (*str != static_cast<Ch>(0))
		{
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U32>(static_cast<U8>(*str));
				h *= FNV32Prime;
			}
			else
			{
				const U32 v = static_cast<U32>(static_cast<UnsignedOf<Ch>>(*str));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFu;
					h *= FNV32Prime;
				}
			}
			++str;
		}
		return h;
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U32 FNV1a32CanonicalPath(const Ch* str, U64 length, U32 seed = FNV32OffsetBasis) noexcept
	{
		U32 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			Ch ch = str[i];
			if (ch == static_cast<Ch>('\\')) { ch = static_cast<Ch>('/'); }
			else { ch = Hashing::ToLowerAscii(ch); }

			h ^= static_cast<U32>(static_cast<U8>(ch));
			h *= FNV32Prime;
		}
		return h;
	}

	NH_NODISCARD static constexpr U64 FNV1a64(const U8* data, U64 length, U64 seed = FNV64OffsetBasis) noexcept
	{
		U64 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			h ^= static_cast<U64>(data[i]);
			h *= FNV64Prime;
		}
		return h;
	}

	NH_NODISCARD static inline U64 FNV1a64(const void* data, U64 length, U64 seed = FNV64OffsetBasis) noexcept
	{
		return FNV1a64(static_cast<const U8*>(data), length, seed);
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U64 FNV1a64(const Ch* str, U64 length, U64 seed = FNV64OffsetBasis) noexcept
	{
		U64 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U64>(static_cast<U8>(str[i]));
				h *= FNV64Prime;
			}
			else
			{
				const U64 v = static_cast<U64>(static_cast<UnsignedOf<Ch>>(str[i]));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFULL;
					h *= FNV64Prime;
				}
			}
		}
		return h;
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U64 FNV1a64CI(const Ch* str, U64 length, U64 seed = FNV64OffsetBasis) noexcept
	{
		U64 h = seed;
		for (U64 i = 0; i < length; ++i)
		{
			const Ch c = Hashing::ToLowerAscii(str[i]);
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U64>(static_cast<U8>(c));
				h *= FNV64Prime;
			}
			else
			{
				const U64 v = static_cast<U64>(static_cast<UnsignedOf<Ch>>(c));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFULL;
					h *= FNV64Prime;
				}
			}
		}
		return h;
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U64 FNV1a64CStr(const Ch* str, U64 seed = FNV64OffsetBasis) noexcept
	{
		if (!str) { return seed; }
		U64 h = seed;
		while (*str != static_cast<Ch>(0))
		{
			if constexpr (sizeof(Ch) == 1)
			{
				h ^= static_cast<U64>(static_cast<U8>(*str));
				h *= FNV64Prime;
			}
			else
			{
				const U64 v = static_cast<U64>(static_cast<UnsignedOf<Ch>>(*str));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					h ^= (v >> (b * 8)) & 0xFFULL;
					h *= FNV64Prime;
				}
			}
			++str;
		}
		return h;
	}

	// ------------------------------------------------------------------------
	// 4. WyHash64 (Fastest general-purpose 64-bit hash — Hashmap / Hashset)
	//    Passes SMHasher 100%, 48-byte unrolled loop, constexpr-capable.
	// ------------------------------------------------------------------------

	NH_NODISCARD static constexpr U64 WyHash64(const U8* data, U64 len, U64 seed = 0) noexcept
	{
		seed ^= WyMix(seed ^ Hashing::kWySecret0, Hashing::kWySecret1);
		U64 a = 0;
		U64 b = 0;

		if (len <= 16)
		{
			if (len >= 4)
			{
				a = (static_cast<U64>(Hashing::ReadU32LE(data)) << 32) | Hashing::ReadU32LE(data + ((len >> 3) << 2));
				b = (static_cast<U64>(Hashing::ReadU32LE(data + len - 4)) << 32) | Hashing::ReadU32LE(data + len - 4 - ((len >> 3) << 2));
			}
			else if (len > 0)
			{
				a = Hashing::ReadU24LE(data, len);
				b = 0;
			}
		}
		else
		{
			U64 i = len;
			const U8* p = data;
			if (i > 48)
			{
				U64 see1 = seed;
				U64 see2 = seed;
				do
				{
					seed = WyMix(Hashing::ReadU64LE(p)      ^ Hashing::kWySecret1, Hashing::ReadU64LE(p + 8)  ^ seed);
					see1 = WyMix(Hashing::ReadU64LE(p + 16) ^ Hashing::kWySecret2, Hashing::ReadU64LE(p + 24) ^ see1);
					see2 = WyMix(Hashing::ReadU64LE(p + 32) ^ Hashing::kWySecret3, Hashing::ReadU64LE(p + 40) ^ see2);
					p += 48;
					i -= 48;
				} while (i > 48);
				seed ^= see1 ^ see2;
			}
			while (i > 16)
			{
				seed = WyMix(Hashing::ReadU64LE(p) ^ Hashing::kWySecret1, Hashing::ReadU64LE(p + 8) ^ seed);
				i -= 16;
				p += 16;
			}
			a = Hashing::ReadU64LE(p + i - 16);
			b = Hashing::ReadU64LE(p + i - 8);
		}

		a ^= Hashing::kWySecret1;
		b ^= seed;
		U64 lo = 0;
		U64 hi = 0;
		Hashing::Mul128(a, b, lo, hi);
		return WyMix(lo ^ Hashing::kWySecret0 ^ len, hi ^ Hashing::kWySecret1);
	}

	NH_NODISCARD static inline U64 WyHash64(const void* data, U64 len, U64 seed = 0) noexcept
	{
		return WyHash64(static_cast<const U8*>(data), len, seed);
	}

	template<Character Ch>
	NH_NODISCARD static constexpr U64 WyHash64Chars(const Ch* data, U64 count, U64 seed = 0) noexcept
	{
		if (!data || count == 0)
		{
			return WyHash64(static_cast<const U8*>(nullptr), 0, seed);
		}

		if consteval
		{
			if constexpr (sizeof(Ch) == 1)
			{
				// Build a tiny constexpr byte view in chunks when needed, or direct FNV/WyMix fold for wide/consteval
				if (count <= 64)
				{
					U8 buf[64]{};
					for (U64 i = 0; i < count; ++i) { buf[i] = static_cast<U8>(data[i]); }
					return WyHash64(buf, count, seed);
				}
			}
			// Fallback for large consteval character buffers: stream via WyMix in 8-byte lanes
			U64 h = seed ^ WyMix(seed ^ Hashing::kWySecret0, Hashing::kWySecret1);
			U64 lane = 0;
			U32 shift = 0;
			for (U64 i = 0; i < count; ++i)
			{
				const U64 v = static_cast<U64>(static_cast<UnsignedOf<Ch>>(data[i]));
				for (U32 b = 0; b < sizeof(Ch); ++b)
				{
					lane |= ((v >> (b * 8)) & 0xFFULL) << shift;
					shift += 8;
					if (shift == 64)
					{
						h = WyMix(lane ^ Hashing::kWySecret1, h ^ Hashing::kWySecret2);
						lane = 0;
						shift = 0;
					}
				}
			}
			if (shift > 0)
			{
				h = WyMix(lane ^ Hashing::kWySecret1, h ^ Hashing::kWySecret3);
			}
			return WyMix(h ^ (count * sizeof(Ch)), Hashing::kWySecret0);
		}
		else
		{
			return WyHash64(reinterpret_cast<const U8*>(data), count * sizeof(Ch), seed);
		}
	}

	// ------------------------------------------------------------------------
	// 5. XXHash64 (High-throughput bulk data & incremental streaming caches)
	//    Ideal for shader sources, UI layouts, asset content fingerprints.
	// ------------------------------------------------------------------------

	NH_NODISCARD static constexpr U64 XXHash64(const U8* data, U64 len, U64 seed = 0) noexcept
	{
		U64 h64 = 0;
		U64 idx = 0;

		if (len >= 32)
		{
			const U64 limit = len - 32;
			U64 v1 = seed + Hashing::kXXPrime1 + Hashing::kXXPrime2;
			U64 v2 = seed + Hashing::kXXPrime2;
			U64 v3 = seed + 0;
			U64 v4 = seed - Hashing::kXXPrime1;

			do
			{
				v1 = Hashing::XXRound(v1, Hashing::ReadU64LE(data + idx));      idx += 8;
				v2 = Hashing::XXRound(v2, Hashing::ReadU64LE(data + idx));      idx += 8;
				v3 = Hashing::XXRound(v3, Hashing::ReadU64LE(data + idx));      idx += 8;
				v4 = Hashing::XXRound(v4, Hashing::ReadU64LE(data + idx));      idx += 8;
			} while (idx <= limit);

			h64 = std::rotl(v1, 1) + std::rotl(v2, 7) + std::rotl(v3, 12) + std::rotl(v4, 18);
			h64 = Hashing::XXMergeRound(h64, v1);
			h64 = Hashing::XXMergeRound(h64, v2);
			h64 = Hashing::XXMergeRound(h64, v3);
			h64 = Hashing::XXMergeRound(h64, v4);
		}
		else
		{
			h64 = seed + Hashing::kXXPrime5;
		}

		h64 += len;

		while (idx + 8 <= len)
		{
			const U64 k1 = Hashing::XXRound(0, Hashing::ReadU64LE(data + idx));
			h64 ^= k1;
			h64 = std::rotl(h64, 27) * Hashing::kXXPrime1 + Hashing::kXXPrime4;
			idx += 8;
		}

		if (idx + 4 <= len)
		{
			h64 ^= static_cast<U64>(Hashing::ReadU32LE(data + idx)) * Hashing::kXXPrime1;
			h64 = std::rotl(h64, 23) * Hashing::kXXPrime2 + Hashing::kXXPrime3;
			idx += 4;
		}

		while (idx < len)
		{
			h64 ^= static_cast<U64>(data[idx]) * Hashing::kXXPrime5;
			h64 = std::rotl(h64, 11) * Hashing::kXXPrime1;
			++idx;
		}

		return Hashing::XXAvalanche(h64);
	}

	NH_NODISCARD static inline U64 XXHash64(const void* data, U64 len, U64 seed = 0) noexcept
	{
		return XXHash64(static_cast<const U8*>(data), len, seed);
	}

	class XXHash64Stream
	{
	public:
		constexpr explicit XXHash64Stream(U64 seed = 0) noexcept
		{
			Reset(seed);
		}

		constexpr void Reset(U64 seed = 0) noexcept
		{
			totalLen = 0;
			v1 = seed + Hashing::kXXPrime1 + Hashing::kXXPrime2;
			v2 = seed + Hashing::kXXPrime2;
			v3 = seed;
			v4 = seed - Hashing::kXXPrime1;
			memSize = 0;
			seedValue = seed;
		}

		constexpr void Update(const U8* data, U64 len) noexcept
		{
			if (!data || len == 0) { return; }

			const U8* p = data;
			const U8* const end = data + len;
			totalLen += len;

			if (memSize + len < 32)
			{
				for (U64 i = 0; i < len; ++i) { mem[memSize + i] = p[i]; }
				memSize += static_cast<U32>(len);
				return;
			}

			if (memSize > 0)
			{
				const U32 fill = 32 - memSize;
				for (U32 i = 0; i < fill; ++i) { mem[memSize + i] = p[i]; }
				v1 = Hashing::XXRound(v1, Hashing::ReadU64LE(mem));
				v2 = Hashing::XXRound(v2, Hashing::ReadU64LE(mem + 8));
				v3 = Hashing::XXRound(v3, Hashing::ReadU64LE(mem + 16));
				v4 = Hashing::XXRound(v4, Hashing::ReadU64LE(mem + 24));
				p += fill;
				memSize = 0;
			}

			if (p + 32 <= end)
			{
				const U8* const limit = end - 32;
				do
				{
					v1 = Hashing::XXRound(v1, Hashing::ReadU64LE(p));      p += 8;
					v2 = Hashing::XXRound(v2, Hashing::ReadU64LE(p));      p += 8;
					v3 = Hashing::XXRound(v3, Hashing::ReadU64LE(p));      p += 8;
					v4 = Hashing::XXRound(v4, Hashing::ReadU64LE(p));      p += 8;
				} while (p <= limit);
			}

			if (p < end)
			{
				memSize = static_cast<U32>(end - p);
				for (U32 i = 0; i < memSize; ++i) { mem[i] = p[i]; }
			}
		}

		inline void Update(const void* data, U64 len) noexcept
		{
			Update(static_cast<const U8*>(data), len);
		}

		template<typename T>
		requires IsTriviallyCopyable<T>
		inline void UpdateValue(const T& value) noexcept
		{
			Update(reinterpret_cast<const U8*>(&value), sizeof(T));
		}

		template<class Str>
		requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
		inline void UpdateString(const Str& str) noexcept
		{
			const U64 len = static_cast<U64>(str.Size());
			UpdateValue(len);
			if (len > 0)
			{
				Update(str.Data(), len * sizeof(RemoveQualsReference<decltype(*str.Data())>));
			}
		}

		NH_NODISCARD constexpr U64 Digest() const noexcept
		{
			U64 h64 = 0;
			if (totalLen >= 32)
			{
				h64 = std::rotl(v1, 1) + std::rotl(v2, 7) + std::rotl(v3, 12) + std::rotl(v4, 18);
				h64 = Hashing::XXMergeRound(h64, v1);
				h64 = Hashing::XXMergeRound(h64, v2);
				h64 = Hashing::XXMergeRound(h64, v3);
				h64 = Hashing::XXMergeRound(h64, v4);
			}
			else
			{
				h64 = seedValue + Hashing::kXXPrime5;
			}

			h64 += totalLen;

			U32 idx = 0;

			while (idx + 8 <= memSize)
			{
				const U64 k1 = Hashing::XXRound(0, Hashing::ReadU64LE(mem + idx));
				h64 ^= k1;
				h64 = std::rotl(h64, 27) * Hashing::kXXPrime1 + Hashing::kXXPrime4;
				idx += 8;
			}

			if (idx + 4 <= memSize)
			{
				h64 ^= static_cast<U64>(Hashing::ReadU32LE(mem + idx)) * Hashing::kXXPrime1;
				h64 = std::rotl(h64, 23) * Hashing::kXXPrime2 + Hashing::kXXPrime3;
				idx += 4;
			}

			while (idx < memSize)
			{
				h64 ^= static_cast<U64>(mem[idx]) * Hashing::kXXPrime5;
				h64 = std::rotl(h64, 11) * Hashing::kXXPrime1;
				++idx;
			}

			return Hashing::XXAvalanche(h64);
		}

	private:
		U64 totalLen = 0;
		U64 v1 = 0;
		U64 v2 = 0;
		U64 v3 = 0;
		U64 v4 = 0;
		U64 seedValue = 0;
		U8 mem[32]{};
		U32 memSize = 0;
	};

	// ------------------------------------------------------------------------
	// 6. MurmurHash3 (32-bit seeded hashing & 128-bit low-collision fingerprints)
	// ------------------------------------------------------------------------

	NH_NODISCARD static constexpr U32 Murmur3_32(const U8* data, U64 len, U32 seed = 0) noexcept
	{
		constexpr U32 c1 = 0xCC9E2D51u;
		constexpr U32 c2 = 0x1B873593u;

		U32 h1 = seed;
		const U64 nblocks = len / 4;

		for (U64 i = 0; i < nblocks; ++i)
		{
			U32 k1 = Hashing::ReadU32LE(data + i * 4);
			k1 *= c1;
			k1 = std::rotl(k1, 15);
			k1 *= c2;

			h1 ^= k1;
			h1 = std::rotl(h1, 13);
			h1 = h1 * 5u + 0xE6546B64u;
		}

		const U8* tail = data + nblocks * 4;
		U32 k1 = 0;
		switch (len & 3ULL)
		{
		case 3: k1 ^= static_cast<U32>(tail[2]) << 16; [[fallthrough]];
		case 2: k1 ^= static_cast<U32>(tail[1]) << 8;  [[fallthrough]];
		case 1: k1 ^= static_cast<U32>(tail[0]);
			k1 *= c1;
			k1 = std::rotl(k1, 15);
			k1 *= c2;
			h1 ^= k1;
			break;
		default: break;
		}

		h1 ^= static_cast<U32>(len);
		return Hashing::MurmurFMix32(h1);
	}

	NH_NODISCARD static inline U32 Murmur3_32(const void* data, U64 len, U32 seed = 0) noexcept
	{
		return Murmur3_32(static_cast<const U8*>(data), len, seed);
	}

	NH_NODISCARD static constexpr Hash128 Murmur3_128(const U8* data, U64 len, U64 seed = 0) noexcept
	{
		constexpr U64 c1 = 0x87C37B91114253D5ULL;
		constexpr U64 c2 = 0x4CF5AD432745937FULL;

		U64 h1 = seed;
		U64 h2 = seed;
		const U64 nblocks = len / 16;

		for (U64 i = 0; i < nblocks; ++i)
		{
			U64 k1 = Hashing::ReadU64LE(data + i * 16);
			U64 k2 = Hashing::ReadU64LE(data + i * 16 + 8);

			k1 *= c1; k1 = std::rotl(k1, 31); k1 *= c2; h1 ^= k1;
			h1 = std::rotl(h1, 27); h1 += h2; h1 = h1 * 5ULL + 0x52DCE729ULL;

			k2 *= c2; k2 = std::rotl(k2, 33); k2 *= c1; h2 ^= k2;
			h2 = std::rotl(h2, 31); h2 += h1; h2 = h2 * 5ULL + 0x38495AB5ULL;
		}

		const U8* tail = data + nblocks * 16;
		U64 k1 = 0;
		U64 k2 = 0;

		switch (len & 15ULL)
		{
		case 15: k2 ^= static_cast<U64>(tail[14]) << 48; [[fallthrough]];
		case 14: k2 ^= static_cast<U64>(tail[13]) << 40; [[fallthrough]];
		case 13: k2 ^= static_cast<U64>(tail[12]) << 32; [[fallthrough]];
		case 12: k2 ^= static_cast<U64>(tail[11]) << 24; [[fallthrough]];
		case 11: k2 ^= static_cast<U64>(tail[10]) << 16; [[fallthrough]];
		case 10: k2 ^= static_cast<U64>(tail[9])  << 8;  [[fallthrough]];
		case 9:  k2 ^= static_cast<U64>(tail[8]);
			k2 *= c2; k2 = std::rotl(k2, 33); k2 *= c1; h2 ^= k2;
			[[fallthrough]];
		case 8:  k1 ^= static_cast<U64>(tail[7])  << 56; [[fallthrough]];
		case 7:  k1 ^= static_cast<U64>(tail[6])  << 48; [[fallthrough]];
		case 6:  k1 ^= static_cast<U64>(tail[5])  << 40; [[fallthrough]];
		case 5:  k1 ^= static_cast<U64>(tail[4])  << 32; [[fallthrough]];
		case 4:  k1 ^= static_cast<U64>(tail[3])  << 24; [[fallthrough]];
		case 3:  k1 ^= static_cast<U64>(tail[2])  << 16; [[fallthrough]];
		case 2:  k1 ^= static_cast<U64>(tail[1])  << 8;  [[fallthrough]];
		case 1:  k1 ^= static_cast<U64>(tail[0]);
			k1 *= c1; k1 = std::rotl(k1, 31); k1 *= c2; h1 ^= k1;
			break;
		default: break;
		}

		h1 ^= len;
		h2 ^= len;

		h1 += h2;
		h2 += h1;

		h1 = Hashing::MurmurFMix64(h1);
		h2 = Hashing::MurmurFMix64(h2);

		h1 += h2;
		h2 += h1;

		return { h1, h2 };
	}

	NH_NODISCARD static inline Hash128 Murmur3_128(const void* data, U64 len, U64 seed = 0) noexcept
	{
		return Murmur3_128(static_cast<const U8*>(data), len, seed);
	}

	// ------------------------------------------------------------------------
	// 7. CRC32 (IEEE 802.3) & CRC32C (Castagnoli)
	//    Hardware/HID packet checksums (DualSense/DS4) & binary file integrity.
	// ------------------------------------------------------------------------

	NH_NODISCARD static constexpr U32 CRC32(const U8* data, U64 len, U32 previousCrc = 0) noexcept
	{
		U32 crc = ~previousCrc;
		for (U64 i = 0; i < len; ++i)
		{
			crc = (crc >> 8) ^ Hashing::kCRC32Table.entries[(crc ^ data[i]) & 0xFFu];
		}
		return ~crc;
	}

	NH_NODISCARD static inline U32 CRC32(const void* data, U64 len, U32 previousCrc = 0) noexcept
	{
		return CRC32(static_cast<const U8*>(data), len, previousCrc);
	}

	NH_NODISCARD static constexpr U32 CRC32C(const U8* data, U64 len, U32 previousCrc = 0) noexcept
	{
		U32 crc = ~previousCrc;
		for (U64 i = 0; i < len; ++i)
		{
			crc = (crc >> 8) ^ Hashing::kCRC32CTable.entries[(crc ^ data[i]) & 0xFFu];
		}
		return ~crc;
	}

	NH_NODISCARD static inline U32 CRC32C(const void* data, U64 len, U32 previousCrc = 0) noexcept
	{
		return CRC32C(static_cast<const U8*>(data), len, previousCrc);
	}

	// ------------------------------------------------------------------------
	// 8. SHA-256 (FIPS 180-4 cryptographic digest — manifests, verification)
	// ------------------------------------------------------------------------

	class SHA256Stream
	{
	public:
		constexpr SHA256Stream() noexcept { Reset(); }

		constexpr void Reset() noexcept
		{
			state[0] = 0x6A09E667u;
			state[1] = 0xBB67AE85u;
			state[2] = 0x3C6EF372u;
			state[3] = 0xA54FF53Au;
			state[4] = 0x510E527Fu;
			state[5] = 0x9B05688Cu;
			state[6] = 0x1F83D9ABu;
			state[7] = 0x5BE0CD19u;
			bitCount = 0;
			bufferLen = 0;
		}

		constexpr void Update(const U8* data, U64 len) noexcept
		{
			if (!data || len == 0) { return; }

			bitCount += len * 8ULL;
			U64 offset = 0;

			if (bufferLen > 0)
			{
				const U64 take = (64 - bufferLen < len) ? (64 - bufferLen) : len;
				for (U64 i = 0; i < take; ++i) { buffer[bufferLen + i] = data[i]; }
				bufferLen += static_cast<U32>(take);
				offset += take;
				if (bufferLen == 64)
				{
					Transform(buffer);
					bufferLen = 0;
				}
			}

			while (offset + 64 <= len)
			{
				Transform(data + offset);
				offset += 64;
			}

			while (offset < len)
			{
				buffer[bufferLen++] = data[offset++];
			}
		}

		inline void Update(const void* data, U64 len) noexcept
		{
			Update(static_cast<const U8*>(data), len);
		}

		NH_NODISCARD constexpr Hash256 Digest() const noexcept
		{
			SHA256Stream copy = *this;
			U8 pad[64]{};
			pad[0] = 0x80u;

			const U32 padLen = (copy.bufferLen < 56) ? (56 - copy.bufferLen) : (120 - copy.bufferLen);
			const U64 totalBits = copy.bitCount;
			copy.UpdateRaw(pad, padLen);

			U8 lenBytes[8]{};
			for (U32 i = 0; i < 8; ++i)
			{
				lenBytes[i] = static_cast<U8>((totalBits >> (56 - i * 8)) & 0xFFULL);
			}
			copy.UpdateRaw(lenBytes, 8);

			Hash256 out{};
			for (U32 i = 0; i < 8; ++i)
			{
				out.bytes[i * 4 + 0] = static_cast<U8>((copy.state[i] >> 24) & 0xFFu);
				out.bytes[i * 4 + 1] = static_cast<U8>((copy.state[i] >> 16) & 0xFFu);
				out.bytes[i * 4 + 2] = static_cast<U8>((copy.state[i] >> 8)  & 0xFFu);
				out.bytes[i * 4 + 3] = static_cast<U8>(copy.state[i] & 0xFFu);
			}
			return out;
		}

	private:
		constexpr void UpdateRaw(const U8* data, U64 len) noexcept
		{
			U64 offset = 0;
			while (offset < len)
			{
				buffer[bufferLen++] = data[offset++];
				if (bufferLen == 64)
				{
					Transform(buffer);
					bufferLen = 0;
				}
			}
		}

		constexpr void Transform(const U8 block[64]) noexcept
		{
			U32 w[64]{};
			for (U32 i = 0; i < 16; ++i)
			{
				w[i] = Hashing::ReadU32BE(block + i * 4);
			}
			for (U32 i = 16; i < 64; ++i)
			{
				const U32 s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
				const U32 s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
				w[i] = w[i - 16] + s0 + w[i - 7] + s1;
			}

			U32 a = state[0];
			U32 b = state[1];
			U32 c = state[2];
			U32 d = state[3];
			U32 e = state[4];
			U32 f = state[5];
			U32 g = state[6];
			U32 h = state[7];

			for (U32 i = 0; i < 64; ++i)
			{
				const U32 S1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
				const U32 ch = (e & f) ^ ((~e) & g);
				const U32 temp1 = h + S1 + ch + Hashing::kSHA256K[i] + w[i];
				const U32 S0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
				const U32 maj = (a & b) ^ (a & c) ^ (b & c);
				const U32 temp2 = S0 + maj;

				h = g;
				g = f;
				f = e;
				e = d + temp1;
				d = c;
				c = b;
				b = a;
				a = temp1 + temp2;
			}

			state[0] += a;
			state[1] += b;
			state[2] += c;
			state[3] += d;
			state[4] += e;
			state[5] += f;
			state[6] += g;
			state[7] += h;
		}

		U32 state[8]{};
		U64 bitCount = 0;
		U8 buffer[64]{};
		U32 bufferLen = 0;
	};

	NH_NODISCARD static constexpr Hash256 SHA256(const U8* data, U64 len) noexcept
	{
		SHA256Stream stream;
		stream.Update(data, len);
		return stream.Digest();
	}

	NH_NODISCARD static inline Hash256 SHA256(const void* data, U64 len) noexcept
	{
		return SHA256(static_cast<const U8*>(data), len);
	}

	// ------------------------------------------------------------------------
	// 9. Compile-Time & Runtime Hashed String Wrappers
	// ------------------------------------------------------------------------

	struct StringHash
	{
		U64 value = 0;

		constexpr StringHash() noexcept = default;
		constexpr explicit StringHash(U64 h) noexcept : value(h) {}

		template<U64 N>
		consteval StringHash(const C(&lit)[N]) noexcept
			: value(FNV1a64(lit, N - 1))
		{}

		template<class Str>
		requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
		constexpr explicit StringHash(const Str& str) noexcept
			: value(FNV1a64(str.Data(), static_cast<U64>(str.Size())))
		{}

		NH_NODISCARD constexpr operator U64() const noexcept { return value; }
		NH_NODISCARD constexpr U64 Hash() const noexcept { return value; }
		NH_NODISCARD constexpr bool operator==(const StringHash&) const noexcept = default;
		NH_NODISCARD constexpr auto operator<=>(const StringHash&) const noexcept = default;
	};

	struct StringHashCI
	{
		U64 value = 0;

		constexpr StringHashCI() noexcept = default;
		constexpr explicit StringHashCI(U64 h) noexcept : value(h) {}

		template<U64 N>
		consteval StringHashCI(const C(&lit)[N]) noexcept
			: value(FNV1a64CI(lit, N - 1))
		{}

		template<class Str>
		requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
		constexpr explicit StringHashCI(const Str& str) noexcept
			: value(FNV1a64CI(str.Data(), static_cast<U64>(str.Size())))
		{}

		NH_NODISCARD constexpr operator U64() const noexcept { return value; }
		NH_NODISCARD constexpr U64 Hash() const noexcept { return value; }
		NH_NODISCARD constexpr bool operator==(const StringHashCI&) const noexcept = default;
		NH_NODISCARD constexpr auto operator<=>(const StringHashCI&) const noexcept = default;
	};

	// ------------------------------------------------------------------------
	// 8. Generic Container Hashing (merged from Containers/Hash.hpp)
	// ------------------------------------------------------------------------

	// General-purpose fast hash-table byte hashing (WyHash64: SMHasher 100%, 48B/iter).
	NH_NODISCARD static inline U64 Bytes(const void* data, U64 length) noexcept
	{
		return WyHash64(data, length);
	}

	// General-purpose fast hash-table string hashing (WyHash64Chars: transparent across String/StringView/const char*).
	template <Character Ch>
	NH_NODISCARD static constexpr U64 StringChars(const Ch* data, U64 count) noexcept
	{
		return WyHash64Chars(data, count);
	}

	template <class Key>
	struct Hasher
	{
		NH_NODISCARD constexpr U64 operator()(const Key& key) const noexcept
		{
			if constexpr (IsIntegral<Key>)
			{
				return SplitMix64(static_cast<U64>(key));
			}
			else if constexpr (IsEnum<Key>)
			{
				return SplitMix64(static_cast<U64>(ToUnderlying(key)));
			}
			else if constexpr (IsFloatingPoint<Key>)
			{
				if (key == static_cast<Key>(0)) { return SplitMix64(0); }
				if constexpr (sizeof(Key) == sizeof(U32))
				{
					return SplitMix64(static_cast<U64>(TypePun<U32>(key)));
				}
				else if constexpr (sizeof(Key) == sizeof(U64))
				{
					return SplitMix64(TypePun<U64>(key));
				}
				else
				{
					return Bytes(&key, sizeof(Key));
				}
			}
			else if constexpr (IsPointer<Key>)
			{
				return SplitMix64(reinterpret_cast<U64>(key));
			}
			else if constexpr (requires(const Key& k) { { k.Hash() } -> Convertible<U64>; })
			{
				return static_cast<U64>(key.Hash());
			}
			else if constexpr (requires(const Key& k) { k.data(); k.size(); typename Key::value_type; } &&
				IsCharacter<typename Key::value_type>)
			{
				return StringChars(key.data(), static_cast<U64>(key.size()));
			}
			else if constexpr (requires(const Key& k) { k.Data(); k.Size(); })
			{
				using ElemT = RemoveQualsReference<decltype(*key.Data())>;
				if constexpr (IsCharacter<ElemT>)
				{
					return StringChars(key.Data(), static_cast<U64>(key.Size()));
				}
				else
				{
					return Bytes(key.Data(), static_cast<U64>(key.Size()) * sizeof(ElemT));
				}
			}
			else if constexpr (requires(const Key& k) { k.native(); })
			{
				const auto& n = key.native();
				return StringChars(n.data(), static_cast<U64>(n.size()));
			}
			else if constexpr (requires(const Key& k) { k.first; k.second; })
			{
				return Combine(Hasher<Decayed<decltype(key.first)>>{}(key.first),
					Hasher<Decayed<decltype(key.second)>>{}(key.second));
			}
			else
			{
				static_assert(IsTriviallyCopyable<Key>, "Provide a Hashing::Hasher<Key> specialization or a .Hash() method for this key type.");
				return Bytes(&key, sizeof(Key));
			}
		}
	};

	template <Character Ch>
	struct Hasher<const Ch*>
	{
		NH_NODISCARD constexpr U64 operator()(const Ch* str) const noexcept
		{
			if (!str) { return 0; }
			U64 len = 0;
			while (str[len] != static_cast<Ch>(0)) { ++len; }
			return StringChars(str, len);
		}
	};

	template <Character Ch>
	struct Hasher<Ch*>
	{
		NH_NODISCARD constexpr U64 operator()(const Ch* str) const noexcept
		{
			return Hasher<const Ch*>{}(str);
		}
	};

	struct DefaultHasher
	{
		template <class Key>
		NH_NODISCARD constexpr U64 operator()(const Key& key) const noexcept
		{
			return Hasher<Decayed<Key>>{}(key);
		}
	};

	template <class Key>
	NH_NODISCARD static constexpr U64 Any(const Key& key) noexcept
	{
		return Hasher<Decayed<Key>>{}(key);
	}

private:
	STATIC_CLASS(Hashing);
};

template <class LookupKey, class Key, class HasherType>
concept TransparentLookupKey =
	!IsSame<Decayed<LookupKey>, Decayed<Key>> &&
	!IsArithmetic<Key> &&
	!IsEnum<Key> &&
	!IsPointer<Key> &&
	requires(const Key& a, const LookupKey& b, const HasherType& hasher)
	{
		{ a == b } -> Convertible<bool>;
		{ hasher(b) } -> Convertible<U64>;
	};

// ============================================================================
// Global Compile-Time / Runtime Switch-Case String Hashing (FNV-1a backed)
// ============================================================================

template<Character Ch>
NH_NODISCARD constexpr U64 Hash(const Ch* str, U64 length) noexcept
{
	return Hashing::FNV1a64(str, length);
}

template<Character Ch>
NH_NODISCARD constexpr U64 Hash(const Ch* str) noexcept
{
	return Hashing::FNV1a64CStr(str);
}

template<class Str>
requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
NH_NODISCARD constexpr U64 Hash(const Str& str) noexcept
{
	return Hashing::FNV1a64(str.Data(), static_cast<U64>(str.Size()));
}

template<class PathLike>
requires (!requires(const PathLike& s) { s.Data(); s.Size(); } && requires(const PathLike& p) { p.View(); })
NH_NODISCARD constexpr U64 Hash(const PathLike& path) noexcept
{
	const auto view = path.View();
	return Hashing::FNV1a64(view.Data(), static_cast<U64>(view.Size()));
}

template<Character Ch>
NH_NODISCARD constexpr U64 HashCI(const Ch* str, U64 length) noexcept
{
	return Hashing::FNV1a64CI(str, length);
}

template<Character Ch>
NH_NODISCARD constexpr U64 HashCI(const Ch* str) noexcept
{
	if (!str) { return Hashing::FNV64OffsetBasis; }
	U64 len = 0;
	while (str[len] != static_cast<Ch>(0)) { ++len; }
	return Hashing::FNV1a64CI(str, len);
}

template<class Str>
requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
NH_NODISCARD constexpr U64 HashCI(const Str& str) noexcept
{
	return Hashing::FNV1a64CI(str.Data(), static_cast<U64>(str.Size()));
}

template<class PathLike>
requires (!requires(const PathLike& s) { s.Data(); s.Size(); } && requires(const PathLike& p) { p.View(); })
NH_NODISCARD constexpr U64 HashCI(const PathLike& path) noexcept
{
	const auto view = path.View();
	return Hashing::FNV1a64CI(view.Data(), static_cast<U64>(view.Size()));
}

template<Character Ch>
NH_NODISCARD constexpr U32 Hash32(const Ch* str, U64 length) noexcept
{
	return Hashing::FNV1a32(str, length);
}

template<Character Ch>
NH_NODISCARD constexpr U32 Hash32(const Ch* str) noexcept
{
	return Hashing::FNV1a32CStr(str);
}

template<class Str>
requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
NH_NODISCARD constexpr U32 Hash32(const Str& str) noexcept
{
	return Hashing::FNV1a32(str.Data(), static_cast<U64>(str.Size()));
}

template<Character Ch>
NH_NODISCARD constexpr U32 HashCI32(const Ch* str, U64 length) noexcept
{
	return Hashing::FNV1a32CI(str, length);
}

template<class Str>
requires requires(const Str& s) { s.Data(); s.Size(); requires IsCharacter<RemoveQualsReference<decltype(*s.Data())>>; }
NH_NODISCARD constexpr U32 HashCI32(const Str& str) noexcept
{
	return Hashing::FNV1a32CI(str.Data(), static_cast<U64>(str.Size()));
}

NH_NODISCARD consteval U64 operator""_Hash(const C* str, U64 length) noexcept
{
	return Hashing::FNV1a64(str, length);
}

NH_NODISCARD consteval U64 operator""_HashCI(const C* str, U64 length) noexcept
{
	return Hashing::FNV1a64CI(str, length);
}

NH_NODISCARD consteval U32 operator""_Hash32(const C* str, U64 length) noexcept
{
	return Hashing::FNV1a32(str, length);
}

NH_NODISCARD consteval U32 operator""_HashCI32(const C* str, U64 length) noexcept
{
	return Hashing::FNV1a32CI(str, length);
}

// ============================================================================
// Compile-Time Standard Test Vector Verification
// ============================================================================
static_assert(Hashing::FNV1a32("", 0) == 0x811C9DC5u, "FNV1a32 empty vector mismatch");
static_assert(Hashing::FNV1a32("foobar", 6) == 0xBF9CF968u, "FNV1a32 'foobar' vector mismatch");
static_assert(Hashing::FNV1a64("", 0) == 0xCBF29CE484222325ULL, "FNV1a64 empty vector mismatch");
static_assert(Hashing::FNV1a64("foobar", 6) == 0x85944171F73967E8ULL, "FNV1a64 'foobar' vector mismatch");
static_assert("Hello"_HashCI == "hello"_HashCI, "Case-insensitive _HashCI mismatch");
static_assert([]() consteval { constexpr U8 k[] = { '1','2','3','4','5','6','7','8','9' }; return Hashing::CRC32(k, 9); }() == 0xCBF43926u, "CRC32 IEEE 802.3 check value mismatch");
static_assert([]() consteval { constexpr U8 k[] = { '1','2','3','4','5','6','7','8','9' }; return Hashing::CRC32C(k, 9); }() == 0xE3069283u, "CRC32C Castagnoli check value mismatch");
static_assert(Hashing::XXHash64(static_cast<const U8*>(nullptr), 0, 0) == 0xEF46DB3751D8E999ULL, "XXHash64 empty vector mismatch");
static_assert([]() consteval { constexpr U8 k[] = { 'h','e','l','l','o' }; return Hashing::Murmur3_32(k, 5, 0); }() == 0x248BFA47u, "Murmur3_32 'hello' vector mismatch");
static_assert(Hashing::SHA256(static_cast<const U8*>(nullptr), 0).bytes[0] == 0xE3u &&
              Hashing::SHA256(static_cast<const U8*>(nullptr), 0).bytes[1] == 0xB0u &&
              Hashing::SHA256(static_cast<const U8*>(nullptr), 0).bytes[2] == 0xC4u &&
              Hashing::SHA256(static_cast<const U8*>(nullptr), 0).bytes[3] == 0x42u, "SHA256 empty vector mismatch");
