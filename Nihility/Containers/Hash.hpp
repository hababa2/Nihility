#pragma once

#include "Defines.hpp"
#include "Math/Hashing.hpp"

namespace Hashing
{
	// General-purpose fast hash-table byte hashing (WyHash64: SMHasher 100%, 48B/iter).
	NH_NODISCARD inline U64 Bytes(const void* data, U64 length) noexcept
	{
		return WyHash64(data, length);
	}

	// General-purpose fast hash-table string hashing (WyHash64Chars: transparent across String/StringView/const char*).
	template <Character Ch>
	NH_NODISCARD constexpr U64 StringChars(const Ch* data, U64 count) noexcept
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
	NH_NODISCARD constexpr U64 Any(const Key& key) noexcept
	{
		return Hasher<Decayed<Key>>{}(key);
	}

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
}
