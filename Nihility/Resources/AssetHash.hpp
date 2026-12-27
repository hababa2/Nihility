#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"

using AssetId = U32;

inline constexpr AssetId InvalidAssetId = 0;

constexpr AssetId HashAssetKey(StringView canonicalKey) noexcept
{
	U32 hash = Hashing::FNV1a32CanonicalPath(canonicalKey.Data(), canonicalKey.Size());

	if (hash == InvalidAssetId || hash == U32_MAX)
	{
		hash ^= 1u;
	}

	return hash;
}