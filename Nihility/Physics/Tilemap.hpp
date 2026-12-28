#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Components/Registry.hpp"
#include "Components/Components.hpp"
#include "Physics/Tileset.hpp"
#include "Rendering/Buffer.hpp"
#include "Rendering/Shader.hpp"

#include <mutex>

static constexpr U32 ChunkSize = 32;

enum class TileLayer
{
	Background,
	Midground,
	Foreground,
	Collision,

	Count
};

enum class CollisionType : U32
{
	None = U32_MAX,
	Solid = 1,
	OneWay = 2,
	Climbable = 3,
	Fluid = 4,
	Slippery = 5,
	Hazard = 6,
	Trigger = 7,
	HalfBottom = 8,
	HalfTop = 9,
	HalfLeft = 10,
	HalfRight = 11,
	SlopeUpRight = 12,      // '/' floor slope (low left, high right)
	SlopeUpLeft = 13,       // '\' floor slope (high left, low right)
	SlopeCeilingRight = 14, // Top-left ceiling wedge
	SlopeCeilingLeft = 15,  // Top-right ceiling wedge

	Count
};

inline constexpr bool IsSolidTileCollision(U32 col) noexcept
{
	return col == (U32)CollisionType::Solid ||
		col == (U32)CollisionType::Slippery ||
		(col >= (U32)CollisionType::HalfBottom && col <= (U32)CollisionType::SlopeCeilingLeft);
}

static constexpr U16 LegacySingleTextureTile = 0xFFFF;
static constexpr U16 InvalidTerrainId = 0xFFFF;

struct Tile
{
	U32 data = U32_MAX;
	U16 tileIndex = LegacySingleTextureTile;
	U16 terrainId = InvalidTerrainId;

	bool IsEmpty() const { return data == U32_MAX; }
	bool IsTilesetTile() const { return data != U32_MAX && tileIndex != LegacySingleTextureTile; }
	bool HasTerrain() const { return IsTilesetTile() && terrainId != InvalidTerrainId; }

	bool operator==(const Tile& other) const
	{
		return data == other.data && tileIndex == other.tileIndex && terrainId == other.terrainId;
	}
	bool operator!=(const Tile& other) const { return !(*this == other); }
};

struct NH_API TilemapChunk
{
	TilemapChunk();

	Vector2Int gridPosition{ 0, 0 };

	Array<Array<Tile, ChunkSize * ChunkSize>, (U32)TileLayer::Count> layers{};

	bool isDirty = true;

	void Serialize(DataWriter& writer) const {}

	void Deserialize(DataReader& reader) {}
};

struct TileVertex
{
	Vector3 position;
	Vector2 uv;
	Vector4 color;
	AssetId textureId{ InvalidAssetId };
	AssetId normalTextureId{ InvalidAssetId };
};

struct DebugVertex
{
	Vector3 position;
	U32 typeData;
};

struct NH_API TilemapRenderData
{
	Buffer vertexBuffer;
	Buffer indexBuffer;
	U32 indexCount = 0;
	U32 vertexCount = 0;
	U32 maxVertexCount = 0;
	Buffer collisionVertexBuffer;
	Buffer collisionIndexBuffer;
	U32 collisionIndexCount = 0;
	U32 collisionMaxVertexCount = 0;
	bool isInitialized = false;

	void Serialize(DataWriter& writer) const { }

	void Deserialize(DataReader& reader) { }
};

struct LoadedChunkData
{
	I32 chunkX;
	I32 chunkY;
	Array<Array<Tile, ChunkSize* ChunkSize>, (U32)TileLayer::Count> layers;
};

struct ColliderAABB;
struct VkCommandBuffer_T;

class NH_API Tilemap
{
public:
	static F32 UnitSize();
	static void SetUnitSize(F32 pixelsPerUnit);

	static U32 GetTileCollision(I32 x, I32 y);
	static Entity GetOrCreateChunk(I32 chunkX, I32 chunkY);
	static Entity GetChunk(I32 chunkX, I32 chunkY);
	static Tile& GetTileAtGlobal(I32 gridX, I32 gridY, U32 layer, bool write = false);

	static void SetTile(I32 gridX, I32 gridY, U32 layer, const Tile& tile);
	static void PaintTerrain(I32 gridX, I32 gridY, U32 layer, AssetId tilesetId, U16 terrainId);
	static void EraseTile(I32 gridX, I32 gridY, U32 layer);
	static void RefreshAutotileAt(I32 gridX, I32 gridY, U32 layer);
	static void RefreshAutotileRegion(I32 centerX, I32 centerY, U32 layer, I32 radius = 1);
	static void RefreshAllAutotiles();
	static void MarkAllChunksDirty();

	static bool SweepX(Transform2D& transform, const ColliderAABB& aabb, Vector2& velocity, F32 dt = -1.0f, U32* outHitType = nullptr);
	static bool SweepY(Transform2D& transform, const ColliderAABB& aabb, Vector2& velocity, F32 dt = -1.0f, bool ignoreOneWay = false, U32* outHitType = nullptr);
	static bool ProbeGround(Transform2D& transform, const ColliderAABB& aabb, bool ignoreOneWay, bool allowSlopeSnap, F32 maxSnapDistance, U32* outHitType = nullptr);

	static Vector<String> CreateManifest(U32& bufferSize);
	static void Save(const String& filepath);
	static void SaveSync(const String& filepath);
	static void Load(const String& filepath);

	static void Unload();
	static void UnloadImmediate();

	static void SetShowCollision(bool show);
	static bool ShowCollision();

private:
	static bool Initialize();
	static void Shutdown();
	static void Update();

	static void RenderTilemaps(VkCommandBuffer_T* cmd);
	static void RenderCollisionDebug(VkCommandBuffer_T* cmd);
	static void CreateCollisionMask(VkCommandBuffer_T* cmd);

	static void EnsureRenderDataExists(U32 entityId, U32 requiredVertices, U32 requiredIndices, U32 debugVertices, U32 debugIndices);

	static Shader tilemapShader;
	static Shader collisionMaskShader;
	static Shader debugShader;
	static bool showCollision;
	static F32 unitSizePx;

	static std::mutex taskMutex;
	static Vector<Function<void()>> mainThreadTasks;

	static Hashmap<U64, Entity> chunkMap;

	friend class Nihility;
	friend class Renderer;

	STATIC_CLASS(Tilemap);
};
