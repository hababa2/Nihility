#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Resources/AssetHash.hpp"

#include <memory>

enum class AutotileMode : U8
{
	Bitmask4 = 0,
	Blob47
};

namespace NeighborBit
{
	inline constexpr U8 N  = 1u << 0;
	inline constexpr U8 NE = 1u << 1;
	inline constexpr U8 E  = 1u << 2;
	inline constexpr U8 SE = 1u << 3;
	inline constexpr U8 S  = 1u << 4;
	inline constexpr U8 SW = 1u << 5;
	inline constexpr U8 W  = 1u << 6;
	inline constexpr U8 NW = 1u << 7;
	inline constexpr U8 CardinalMask = N | E | S | W;
}

enum class StandardTilesetPreset : U8
{
	Grid3x3 = 0,
	Cardinal4x4,
	Blob12x4
};

struct NH_API TerrainRuleSet
{
	String name = "Terrain";
	AutotileMode mode = AutotileMode::Blob47;
	U16 iconTile = 0;
	U32 collisionType = U32_MAX;
	bool autoCollision = false;

	Hashmap<U8, U16> maskToTile;

	static U8 CanonicalizeMask(U8 rawMask, AutotileMode mode);
	U16 ResolveTileIndex(U8 rawMask) const;
	bool TryFindMaskForTile(U16 tileIndex, U8& outMask) const;
};

struct NH_API Tileset
{
	U32 formatVersion = 1;
	AssetId id = InvalidAssetId;
	String name = "Untitled";
	String assetKey;

	String textureKey;
	AssetId textureId = InvalidAssetId;

	String normalTextureKey;
	AssetId normalTextureId = InvalidAssetId;

	U32 tileWidth = 16;
	U32 tileHeight = 16;
	U32 columns = 1;
	U32 rows = 1;
	U32 margin = 0;
	U32 spacing = 0;

	Hashmap<U16, U32> tileCollisions;

	Vector<TerrainRuleSet> terrains;

	U32 TileCount() const { return columns * rows; }
	void RecomputeGridFromTexture();
	void GetTileUV(U16 tileIndex, Vector2& outUvMin, Vector2& outUvMax) const;
	U32 GetTileCollision(U16 tileIndex) const;
	void ApplyStandardPreset(U16 terrainIndex, StandardTilesetPreset preset);
};

class NH_API TilesetManager
{
public:
	static std::shared_ptr<Tileset> Load(AssetId tilesetId);
	static std::shared_ptr<Tileset> Load(StringView virtualPath);
	static std::shared_ptr<Tileset> Get(AssetId tilesetId);
	static bool Save(const Tileset& tileset, StringView virtualPath);
	static void RegisterInMemory(std::shared_ptr<Tileset> tileset);

	static Vector<std::shared_ptr<Tileset>> GetAllLoaded();
	static void LoadAllProjectTilesets();
	static void Clear();

	static String SerializeToString(const Tileset& tileset);
	static bool DeserializeFromString(StringView text, Tileset& outTileset);

private:
	static Hashmap<AssetId, std::shared_ptr<Tileset>> tilesets;

	STATIC_CLASS(TilesetManager);
};

