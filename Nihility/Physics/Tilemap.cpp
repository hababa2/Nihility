#include "Tilemap.hpp"

#include "Physics.hpp"
#include "Nihility.hpp"

#include "Core/Time.hpp"
#include "Core/File.hpp"
#include "Core/DataReader.hpp"
#include "Core/DataWriter.hpp"
#include "Rendering/VulkanInclude.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Scene.hpp"

#include "vma/vk_mem_alloc.h"

namespace
{
	constexpr U32 TilemapMagicV2 = 0x32504D54u; // "TMP2"
	constexpr U32 TilemapFormatVersion = 2;
}

TilemapChunk::TilemapChunk() {}

Shader Tilemap::tilemapShader;
Shader Tilemap::collisionMaskShader;
Shader Tilemap::debugShader;
bool Tilemap::showCollision = false;
F32 Tilemap::unitSizePx = 16.0f;

F32 Tilemap::UnitSize()
{
	return unitSizePx;
}

void Tilemap::SetUnitSize(F32 pixelsPerUnit)
{
	const F32 clamped = Math::Clamp(pixelsPerUnit, 4.0f, 256.0f);
	if (std::abs(unitSizePx - clamped) > 1e-4f)
	{
		unitSizePx = clamped;
		MarkAllChunksDirty();
	}
}

std::mutex Tilemap::taskMutex;
Vector<Function<void()>> Tilemap::mainThreadTasks;

Hashmap<U64, Entity> Tilemap::chunkMap;

bool Tilemap::Initialize()
{
	Logger::Trace("Initializing Tilemap...");

	tilemapShader.Create("engine://shaders/tilemap.slang", { (VkFormat)Renderer::surfaceFormat, VK_FORMAT_R8G8B8A8_UNORM }, true);
	collisionMaskShader.Create("engine://shaders/collision_mask.slang", { VK_FORMAT_R8G8B8A8_UNORM }, false);
	if (Nihility::IsEditorMode())
	{
		debugShader.Create("engine://shaders/tilemap_debug.slang");
	}

	Registry::RegisterComponent<TilemapChunk>();
	Registry::RegisterComponent<TilemapRenderData>();

	Registry::RegisterComponentUpdate("Tilemap", Update);

	return true;
}

void Tilemap::Shutdown()
{
	Logger::Trace("Shutting Down Tilemap...");

	ComponentView<TilemapRenderData> view = Registry::View<TilemapRenderData>();

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [renderData] = view.Get(id);

		Renderer::DestroyBuffer(renderData.vertexBuffer);
		Renderer::DestroyBuffer(renderData.indexBuffer);
		Renderer::DestroyBuffer(renderData.collisionVertexBuffer);
		Renderer::DestroyBuffer(renderData.collisionIndexBuffer);
	}

	tilemapShader.Destroy();
	collisionMaskShader.Destroy();
	if (debugShader.IsValid())
	{
		debugShader.Destroy();
	}
}

void Tilemap::Update()
{
	std::lock_guard<std::mutex> lock(taskMutex);

	for (auto& task : mainThreadTasks) { task(); }
	mainThreadTasks.Clear();

	ComponentView<TilemapChunk> view = Registry::View<TilemapChunk>();
	if (view.Size() == 0) { return; }

	static Vector<TileVertex> vertices;
	static Vector<U32> indices;
	static Vector<DebugVertex> collisionVertices;
	static Vector<U32> collisionIndices;

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 entityId = view.GetEntity(i);
		if (!view.Matches(entityId)) { continue; }

		auto [chunk] = view.Get(entityId);

		if (!chunk.isDirty) { continue; }

		vertices.Clear();
		indices.Clear();
		U32 vertexOffset = 0;

		const F32 tileSize = unitSizePx;
		Vector2 chunkOrigin = {
			(F32)chunk.gridPosition.x * ChunkSize * tileSize,
			(F32)chunk.gridPosition.y * ChunkSize * tileSize
		};

		AssetId lastTexAssetId = InvalidAssetId;
		U32 lastBindlessSlot = 0;
		AssetId lastNormalAssetId = InvalidAssetId;
		U32 lastNormalBindlessSlot = Renderer::InvalidBindlessIndex;
		AssetId lastTilesetId = InvalidAssetId;
		std::shared_ptr<Tileset> cachedTileset;

		for (U32 layerIdx = 0; layerIdx <= (U32)TileLayer::Foreground; ++layerIdx)
		{
			const auto& layerData = chunk.layers[layerIdx];
			F32 zDepth = -0.5f + (layerIdx * 0.1f);

			for (U32 y = 0; y < ChunkSize; ++y)
			{
				for (U32 x = 0; x < ChunkSize; ++x)
				{
					const Tile& tile = layerData[y * ChunkSize + x];
					if (tile.IsEmpty()) { continue; }

					AssetId drawTextureId = tile.data;
					AssetId drawNormalId = InvalidAssetId;
					Vector2 uvMin{ 0.0f, 0.0f };
					Vector2 uvMax{ 1.0f, 1.0f };

					if (tile.IsTilesetTile())
					{
						if (tile.data != lastTilesetId)
						{
							lastTilesetId = tile.data;
							cachedTileset = TilesetManager::Get(lastTilesetId);
						}

						if (!cachedTileset || cachedTileset->textureId == InvalidAssetId)
						{
							continue;
						}

						drawTextureId = cachedTileset->textureId;
						drawNormalId = cachedTileset->normalTextureId;
						cachedTileset->GetTileUV(tile.tileIndex, uvMin, uvMax);
					}

					if (drawTextureId != lastTexAssetId)
					{
						lastTexAssetId = drawTextureId;
						lastBindlessSlot = Resources::GetTextureBindlessIndex(lastTexAssetId);
					}

					if (drawNormalId != lastNormalAssetId)
					{
						lastNormalAssetId = drawNormalId;
						lastNormalBindlessSlot = (lastNormalAssetId != InvalidAssetId)
							? Resources::GetTextureBindlessIndex(lastNormalAssetId)
							: Renderer::InvalidBindlessIndex;
					}

					Vector3 pos = {
						chunkOrigin.x + (x * tileSize),
						chunkOrigin.y + (y * tileSize),
						zDepth
					};

					Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };

					vertices.Push({ { pos.x, pos.y, pos.z }, { uvMin.x, uvMin.y }, color, lastBindlessSlot, lastNormalBindlessSlot });
					vertices.Push({ { pos.x + tileSize, pos.y, pos.z }, { uvMax.x, uvMin.y }, color, lastBindlessSlot, lastNormalBindlessSlot });
					vertices.Push({ { pos.x + tileSize, pos.y + tileSize, pos.z }, { uvMax.x, uvMax.y }, color, lastBindlessSlot, lastNormalBindlessSlot });
					vertices.Push({ { pos.x, pos.y + tileSize, pos.z }, { uvMin.x, uvMax.y }, color, lastBindlessSlot, lastNormalBindlessSlot });

					indices.Push(vertexOffset + 0);
					indices.Push(vertexOffset + 1);
					indices.Push(vertexOffset + 2);
					indices.Push(vertexOffset + 2);
					indices.Push(vertexOffset + 3);
					indices.Push(vertexOffset + 0);

					vertexOffset += 4;
				}
			}
		}

		collisionVertices.Clear();
		collisionIndices.Clear();
		vertexOffset = 0;

		const auto& layerData = chunk.layers[(U32)TileLayer::Collision];

		F32 zDepth = -0.5f + ((U32)TileLayer::Collision * 0.1f);

		for (U32 y = 0; y < ChunkSize; ++y)
		{
			for (U32 x = 0; x < ChunkSize; ++x)
			{
				I32 coordX = chunk.gridPosition.x * ChunkSize + x;
				I32 coordY = chunk.gridPosition.y * ChunkSize + y;

				U32 collision = GetTileCollision(coordX, coordY);

				if (collision == (U32)CollisionType::None) { continue; }

				U32 edgeMask = 0;

				if (GetTileCollision(coordX, coordY - 1) != collision) { edgeMask |= 1; }
				if (GetTileCollision(coordX + 1, coordY) != collision) { edgeMask |= 2; }
				if (GetTileCollision(coordX, coordY + 1) != collision) { edgeMask |= 4; }
				if (GetTileCollision(coordX - 1, coordY) != collision) { edgeMask |= 8; }

				U32 typeData = (collision << 4) | edgeMask;

				Vector3 pos = {
					chunkOrigin.x + (x * tileSize),
					chunkOrigin.y + (y * tileSize),
					zDepth
				};

				const F32 x0 = pos.x;
				const F32 y0 = pos.y;
				const F32 x1 = pos.x + tileSize;
				const F32 y1 = pos.y + tileSize;
				const F32 xm = pos.x + tileSize * 0.5f;
				const F32 ym = pos.y + tileSize * 0.5f;

				auto EmitQuad = [&](F32 qx0, F32 qy0, F32 qx1, F32 qy1) {
					collisionVertices.Push({ { qx0, qy0, pos.z }, typeData });
					collisionVertices.Push({ { qx1, qy0, pos.z }, typeData });
					collisionVertices.Push({ { qx1, qy1, pos.z }, typeData });
					collisionVertices.Push({ { qx0, qy1, pos.z }, typeData });

					collisionIndices.Push(vertexOffset + 0);
					collisionIndices.Push(vertexOffset + 1);
					collisionIndices.Push(vertexOffset + 2);
					collisionIndices.Push(vertexOffset + 2);
					collisionIndices.Push(vertexOffset + 3);
					collisionIndices.Push(vertexOffset + 0);
					vertexOffset += 4;
				};

				auto EmitTri = [&](F32 ax, F32 ay, F32 bx, F32 by, F32 cx, F32 cy) {
					collisionVertices.Push({ { ax, ay, pos.z }, typeData });
					collisionVertices.Push({ { bx, by, pos.z }, typeData });
					collisionVertices.Push({ { cx, cy, pos.z }, typeData });

					collisionIndices.Push(vertexOffset + 0);
					collisionIndices.Push(vertexOffset + 1);
					collisionIndices.Push(vertexOffset + 2);
					vertexOffset += 3;
				};

				switch (static_cast<CollisionType>(collision))
				{
				case CollisionType::HalfBottom:        EmitQuad(x0, ym, x1, y1); break;
				case CollisionType::HalfTop:           EmitQuad(x0, y0, x1, ym); break;
				case CollisionType::HalfLeft:          EmitQuad(x0, y0, xm, y1); break;
				case CollisionType::HalfRight:         EmitQuad(xm, y0, x1, y1); break;
				case CollisionType::SlopeUpRight:      EmitTri(x0, y1, x1, y0, x1, y1); break;
				case CollisionType::SlopeUpLeft:       EmitTri(x0, y0, x1, y1, x0, y1); break;
				case CollisionType::SlopeCeilingRight: EmitTri(x0, y0, x1, y0, x0, y1); break;
				case CollisionType::SlopeCeilingLeft:  EmitTri(x0, y0, x1, y0, x1, y1); break;
				default:                               EmitQuad(x0, y0, x1, y1); break;
				}
			}
		}

		EnsureRenderDataExists(entityId, (U32)vertices.Size(), (U32)indices.Size(), (U32)collisionVertices.Size(), (U32)collisionIndices.Size());

		TilemapRenderData& renderData = Registry::GetComponent<TilemapRenderData>(entityId);
		renderData.indexCount = (U32)indices.Size();
		renderData.vertexCount = (U32)vertices.Size();

		if (renderData.indexCount > 0)
		{
			renderData.vertexBuffer.Write(vertices.Data(), vertices.Size() * sizeof(TileVertex));
			renderData.indexBuffer.Write(indices.Data(), indices.Size() * sizeof(U32));
		}

		renderData.collisionIndexCount = (U32)collisionIndices.Size();

		if (renderData.collisionIndexCount > 0)
		{
			renderData.collisionVertexBuffer.Write(collisionVertices.Data(), collisionVertices.Size() * sizeof(DebugVertex));
			renderData.collisionIndexBuffer.Write(collisionIndices.Data(), collisionIndices.Size() * sizeof(U32));
		}

		chunk.isDirty = false;
	}
}

void Tilemap::RenderTilemaps(VkCommandBuffer_T* cmd)
{
	Matrix4 viewProj = Renderer::GetViewProjectionMatrix();

	ComponentView<TilemapRenderData> view = Registry::View<TilemapRenderData>();

	if (view.Size())
	{
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tilemapShader.Pipeline());

		VkDescriptorSet sets[] = { Renderer::globalBindlessSet };
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, tilemapShader.PipelineLayout(), 0, CountOf32(sets), sets, 0, nullptr);

		vkCmdPushConstants(cmd, tilemapShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(Matrix4), &viewProj);
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [renderData] = view.Get(id);

		if (renderData.vertexBuffer.vkBuffer == nullptr || renderData.indexBuffer.vkBuffer == nullptr || renderData.indexCount == 0) { continue; }

		VkDeviceSize offsets[] = { 0 };
		vkCmdBindVertexBuffers(cmd, 0, 1, &renderData.vertexBuffer.vkBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, renderData.indexBuffer.vkBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, renderData.indexCount, 1, 0, 0, 0);
	}
}

void Tilemap::RenderCollisionDebug(VkCommandBuffer_T* cmd)
{
	if (!Nihility::IsEditorMode() || !showCollision || !debugShader.IsValid() || SceneManager::CurrentState() != EngineState::Editor)
	{
		return;
	}

	Matrix4 viewProj = Renderer::GetViewProjectionMatrix();

	F32 zoom = 1.0f;
	ComponentView<Camera> cameraView = Registry::View<Camera>();
	if (cameraView.Size() > 0)
	{
		zoom = Registry::GetTransform(cameraView.GetEntity(0)).scale.x;
	}

	ComponentView<TilemapRenderData> view = Registry::View<TilemapRenderData>();
	if (view.Size() == 0) { return; }

	struct DebugPC
	{
		Matrix4 viewProj;
		F32 tileSize;
		F32 cameraZoom;
		I32 padding0;
		I32 padding1;
	} pc{ viewProj, unitSizePx, zoom };

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, debugShader.Pipeline());
	vkCmdPushConstants(cmd, debugShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(DebugPC), &pc);

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [renderData] = view.Get(id);

		if (renderData.collisionVertexBuffer.vkBuffer == nullptr || renderData.collisionIndexBuffer.vkBuffer == nullptr || renderData.collisionIndexCount == 0) { continue; }

		VkDeviceSize offsets[] = { 0 };
		vkCmdBindVertexBuffers(cmd, 0, 1, &renderData.collisionVertexBuffer.vkBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, renderData.collisionIndexBuffer.vkBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, renderData.collisionIndexCount, 1, 0, 0, 0);
	}
}

void Tilemap::CreateCollisionMask(VkCommandBuffer_T* cmd)
{
	Matrix4 viewProj = Renderer::GetGIWorldMatrix();

	ComponentView<TilemapRenderData> view = Registry::View<TilemapRenderData>();

	if (view.Size())
	{
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, collisionMaskShader.Pipeline());
		vkCmdPushConstants(cmd, collisionMaskShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(Matrix4), &viewProj);
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [renderData] = view.Get(id);

		if (renderData.collisionVertexBuffer.vkBuffer == nullptr || renderData.collisionIndexBuffer.vkBuffer == nullptr || renderData.collisionIndexCount == 0) { continue; }

		VkDeviceSize offsets[] = { 0 };
		vkCmdBindVertexBuffers(cmd, 0, 1, &renderData.collisionVertexBuffer.vkBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, renderData.collisionIndexBuffer.vkBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, renderData.collisionIndexCount, 1, 0, 0, 0);
	}
}

void Tilemap::EnsureRenderDataExists(U32 entityId, U32 requiredVertices, U32 requiredIndices, U32 collisionVertices, U32 collisionIndices)
{
	if (!Registry::HasComponent<TilemapRenderData>(entityId))
	{
		Registry::AddComponent<TilemapRenderData>(entityId);
		Registry::AddComponent<NoSerialization>(entityId);
	}

	TilemapRenderData& renderData = Registry::GetComponent<TilemapRenderData>(entityId);

	if (requiredVertices == 0 && collisionVertices == 0)
	{
		if (renderData.isInitialized)
		{
			Renderer::DestroyBuffer(renderData.vertexBuffer);
			Renderer::DestroyBuffer(renderData.indexBuffer);
			Renderer::DestroyBuffer(renderData.collisionVertexBuffer);
			Renderer::DestroyBuffer(renderData.collisionIndexBuffer);
			renderData.maxVertexCount = 0;
			renderData.collisionMaxVertexCount = 0;
			renderData.isInitialized = false;
		}
		return;
	}

	if (renderData.isInitialized)
	{
		Renderer::DestroyBuffer(renderData.vertexBuffer);
		Renderer::DestroyBuffer(renderData.indexBuffer);
		Renderer::DestroyBuffer(renderData.collisionVertexBuffer);
		Renderer::DestroyBuffer(renderData.collisionIndexBuffer);
		renderData.isInitialized = false;
	}

	{
		U32 paddedVertices = requiredVertices + 128;
		U32 paddedIndices = requiredIndices + 192;

		U32 paddedDebugVertices = collisionVertices + 128;
		U32 paddedDebugIndices = collisionIndices + 192;

		renderData.maxVertexCount = paddedVertices;
		renderData.collisionMaxVertexCount = paddedDebugVertices;

		renderData.vertexBuffer = Renderer::CreateBuffer(
			sizeof(TileVertex) * paddedVertices,
			VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_CPU_TO_GPU
		);

		renderData.indexBuffer = Renderer::CreateBuffer(
			sizeof(U32) * paddedIndices,
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_CPU_TO_GPU
		);

		renderData.collisionVertexBuffer = Renderer::CreateBuffer(
			sizeof(DebugVertex) * paddedDebugVertices,
			VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_CPU_TO_GPU
		);

		renderData.collisionIndexBuffer = Renderer::CreateBuffer(
			sizeof(U32) * paddedDebugIndices,
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_CPU_TO_GPU
		);

		renderData.isInitialized = true;
	}
}

U32 Tilemap::GetTileCollision(I32 x, I32 y)
{
	I32 chunkX = (I32)std::floor((F32)x / (F32)ChunkSize);
	I32 chunkY = (I32)std::floor((F32)y / (F32)ChunkSize);

	U64 key = ((U64)(U32)chunkX << 32) | (U32)chunkY;
	Entity* found = chunkMap.Get(key);

	if (!found || !found->Valid() || !Registry::IsAlive(found->Id())) { return (U32)CollisionType::None; }

	TilemapChunk& chunkData = Registry::GetComponent<TilemapChunk>(found->Id());

	U32 localX = (U32)(((x % ChunkSize) + ChunkSize) % ChunkSize);
	U32 localY = (U32)(((y % ChunkSize) + ChunkSize) % ChunkSize);

	return chunkData.layers[(U32)TileLayer::Collision][localY * ChunkSize + localX].data;
}

Entity Tilemap::GetOrCreateChunk(I32 chunkX, I32 chunkY)
{
	U64 key = ((U64)(U32)chunkX << 32) | (U32)chunkY;

	if (Entity* existing = chunkMap.Get(key))
	{
		return *existing;
	}

	Entity chunkEntity = Registry::CreateEntity();
	TilemapChunk& chunkData = chunkEntity.AddComponent<TilemapChunk>();
	chunkEntity.AddComponent<NoSerialization>();

	chunkData.gridPosition = { chunkX, chunkY };
	chunkData.isDirty = true;

	chunkMap[key] = chunkEntity;
	return chunkEntity;
}

Entity Tilemap::GetChunk(I32 chunkX, I32 chunkY)
{
	U64 key = ((U64)(U32)chunkX << 32) | (U32)chunkY;

	if (Entity* existing = chunkMap.Get(key))
	{
		return *existing;
	}

	return {};
}

Tile& Tilemap::GetTileAtGlobal(I32 gridX, I32 gridY, U32 layer, bool write)
{
	I32 chunkX = (I32)Math::FloorF((F32)gridX / (F32)ChunkSize);
	I32 chunkY = (I32)Math::FloorF((F32)gridY / (F32)ChunkSize);

	U32 localX = (U32)(((gridX % ChunkSize) + ChunkSize) % ChunkSize);
	U32 localY = (U32)(((gridY % ChunkSize) + ChunkSize) % ChunkSize);

	Entity chunkEntity = write ? GetOrCreateChunk(chunkX, chunkY) : GetChunk(chunkX, chunkY);

	static Tile emptyTile{};

	if (chunkEntity.Id() == U32_MAX)
	{
		return emptyTile;
	}

	TilemapChunk& chunkData = Registry::GetComponent<TilemapChunk>(chunkEntity.Id());
	if (write) { chunkData.isDirty = true; }

	return chunkData.layers[layer][localY * ChunkSize + localX];
}

void Tilemap::SetTile(I32 gridX, I32 gridY, U32 layer, const Tile& tile)
{
	if (layer >= (U32)TileLayer::Count) { return; }

	Tile& dst = GetTileAtGlobal(gridX, gridY, layer, true);
	dst = tile;

	if (layer == (U32)TileLayer::Collision)
	{
		const I32 offsets[4][2] = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
		for (const auto& off : offsets)
		{
			I32 nx = gridX + off[0];
			I32 ny = gridY + off[1];
			I32 cx = (I32)Math::FloorF((F32)nx / (F32)ChunkSize);
			I32 cy = (I32)Math::FloorF((F32)ny / (F32)ChunkSize);
			Entity neighborChunk = GetChunk(cx, cy);
			if (neighborChunk.Valid())
			{
				Registry::GetComponent<TilemapChunk>(neighborChunk.Id()).isDirty = true;
			}
		}
		return;
	}

	if (tile.IsTilesetTile())
	{
		std::shared_ptr<Tileset> ts = TilesetManager::Get(tile.data);
		if (ts)
		{
			U32 autoCol = ts->GetTileCollision(tile.tileIndex);
			if (autoCol != U32_MAX)
			{
				SetTile(gridX, gridY, (U32)TileLayer::Collision, Tile{ autoCol, LegacySingleTextureTile, InvalidTerrainId });
			}
		}
	}

	RefreshAutotileRegion(gridX, gridY, layer, 1);
}

void Tilemap::PaintTerrain(I32 gridX, I32 gridY, U32 layer, AssetId tilesetId, U16 terrainId)
{
	if (layer >= (U32)TileLayer::Collision || tilesetId == InvalidAssetId) { return; }

	std::shared_ptr<Tileset> ts = TilesetManager::Get(tilesetId);
	if (!ts || terrainId >= ts->terrains.Size()) { return; }

	const TerrainRuleSet& terrain = ts->terrains[terrainId];

	Tile& dst = GetTileAtGlobal(gridX, gridY, layer, true);
	dst.data = tilesetId;
	dst.tileIndex = terrain.iconTile;
	dst.terrainId = terrainId;

	RefreshAutotileRegion(gridX, gridY, layer, 1);

	if (terrain.autoCollision && terrain.collisionType != U32_MAX)
	{
		SetTile(gridX, gridY, (U32)TileLayer::Collision, Tile{ terrain.collisionType, LegacySingleTextureTile, InvalidTerrainId });
	}
}

void Tilemap::EraseTile(I32 gridX, I32 gridY, U32 layer)
{
	if (layer >= (U32)TileLayer::Count) { return; }

	Tile& existing = GetTileAtGlobal(gridX, gridY, layer, false);
	if (existing.IsEmpty()) { return; }

	bool clearAutoCollision = false;
	if (layer < (U32)TileLayer::Collision && existing.IsTilesetTile())
	{
		std::shared_ptr<Tileset> ts = TilesetManager::Get(existing.data);
		if (ts)
		{
			if (existing.HasTerrain() && existing.terrainId < ts->terrains.Size())
			{
				const TerrainRuleSet& terrain = ts->terrains[existing.terrainId];
				if (terrain.autoCollision && terrain.collisionType != U32_MAX)
				{
					clearAutoCollision = true;
				}
			}
			else if (ts->GetTileCollision(existing.tileIndex) != U32_MAX)
			{
				clearAutoCollision = true;
			}
		}
	}

	Tile& dst = GetTileAtGlobal(gridX, gridY, layer, true);
	dst = Tile{};

	if (layer == (U32)TileLayer::Collision)
	{
		const I32 offsets[4][2] = { {0, -1}, {1, 0}, {0, 1}, {-1, 0} };
		for (const auto& off : offsets)
		{
			I32 nx = gridX + off[0];
			I32 ny = gridY + off[1];
			I32 cx = (I32)Math::FloorF((F32)nx / (F32)ChunkSize);
			I32 cy = (I32)Math::FloorF((F32)ny / (F32)ChunkSize);
			Entity neighborChunk = GetChunk(cx, cy);
			if (neighborChunk.Valid())
			{
				Registry::GetComponent<TilemapChunk>(neighborChunk.Id()).isDirty = true;
			}
		}
		return;
	}

	if (clearAutoCollision)
	{
		EraseTile(gridX, gridY, (U32)TileLayer::Collision);
	}

	RefreshAutotileRegion(gridX, gridY, layer, 1);
}

void Tilemap::RefreshAutotileAt(I32 gridX, I32 gridY, U32 layer)
{
	if (layer >= (U32)TileLayer::Collision) { return; }

	const Tile& current = GetTileAtGlobal(gridX, gridY, layer, false);
	if (!current.HasTerrain()) { return; }

	std::shared_ptr<Tileset> ts = TilesetManager::Get(current.data);
	if (!ts || current.terrainId >= ts->terrains.Size()) { return; }

	const AssetId tsId = current.data;
	const U16 terrId = current.terrainId;

	auto Matches = [&](I32 nx, I32 ny) -> bool
	{
		const Tile& n = GetTileAtGlobal(nx, ny, layer, false);
		return n.data == tsId && n.terrainId == terrId;
	};

	U8 mask = 0;
	if (Matches(gridX,     gridY - 1)) { mask |= NeighborBit::N; }
	if (Matches(gridX + 1, gridY - 1)) { mask |= NeighborBit::NE; }
	if (Matches(gridX + 1, gridY    )) { mask |= NeighborBit::E; }
	if (Matches(gridX + 1, gridY + 1)) { mask |= NeighborBit::SE; }
	if (Matches(gridX,     gridY + 1)) { mask |= NeighborBit::S; }
	if (Matches(gridX - 1, gridY + 1)) { mask |= NeighborBit::SW; }
	if (Matches(gridX - 1, gridY    )) { mask |= NeighborBit::W; }
	if (Matches(gridX - 1, gridY - 1)) { mask |= NeighborBit::NW; }

	const U16 resolvedIdx = ts->terrains[terrId].ResolveTileIndex(mask);
	if (current.tileIndex != resolvedIdx)
	{
		Tile& writable = GetTileAtGlobal(gridX, gridY, layer, true);
		writable.tileIndex = resolvedIdx;
	}
}

void Tilemap::RefreshAutotileRegion(I32 centerX, I32 centerY, U32 layer, I32 radius)
{
	for (I32 dy = -radius; dy <= radius; ++dy)
	{
		for (I32 dx = -radius; dx <= radius; ++dx)
		{
			RefreshAutotileAt(centerX + dx, centerY + dy, layer);
		}
	}
}

void Tilemap::RefreshAllAutotiles()
{
	for (const auto& [key, entity] : chunkMap)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { continue; }
		TilemapChunk& chunk = Registry::GetComponent<TilemapChunk>(entity.Id());
		const I32 baseX = chunk.gridPosition.x * (I32)ChunkSize;
		const I32 baseY = chunk.gridPosition.y * (I32)ChunkSize;

		for (U32 layer = 0; layer < (U32)TileLayer::Collision; ++layer)
		{
			for (U32 y = 0; y < ChunkSize; ++y)
			{
				for (U32 x = 0; x < ChunkSize; ++x)
				{
					if (chunk.layers[layer][y * ChunkSize + x].HasTerrain())
					{
						RefreshAutotileAt(baseX + (I32)x, baseY + (I32)y, layer);
					}
				}
			}
		}

		chunk.isDirty = true;
	}
}

void Tilemap::MarkAllChunksDirty()
{
	for (const auto& [key, entity] : chunkMap)
	{
		if (entity.Valid() && Registry::IsAlive(entity.Id()))
		{
			Registry::GetComponent<TilemapChunk>(entity.Id()).isDirty = true;
		}
	}
}

namespace
{
	bool GetSubTileAABB(U32 flags, I32 tx, I32 ty, F32 s, F32& minX, F32& minY, F32& maxX, F32& maxY)
	{
		const F32 x0 = tx * s;
		const F32 y0 = ty * s;
		const F32 x1 = x0 + s;
		const F32 y1 = y0 + s;
		const F32 xm = x0 + s * 0.5f;
		const F32 ym = y0 + s * 0.5f;

		switch (static_cast<CollisionType>(flags))
		{
		case CollisionType::Solid:
		case CollisionType::Slippery:
			minX = x0; minY = y0; maxX = x1; maxY = y1; return true;
		case CollisionType::HalfBottom:
			minX = x0; minY = ym; maxX = x1; maxY = y1; return true;
		case CollisionType::HalfTop:
			minX = x0; minY = y0; maxX = x1; maxY = ym; return true;
		case CollisionType::HalfLeft:
			minX = x0; minY = y0; maxX = xm; maxY = y1; return true;
		case CollisionType::HalfRight:
			minX = xm; minY = y0; maxX = x1; maxY = y1; return true;
		default:
			return false;
		}
	}

	bool IsFloorSlope(U32 flags)
	{
		return flags == (U32)CollisionType::SlopeUpRight || flags == (U32)CollisionType::SlopeUpLeft;
	}

	bool IsCeilingSlope(U32 flags)
	{
		return flags == (U32)CollisionType::SlopeCeilingRight || flags == (U32)CollisionType::SlopeCeilingLeft;
	}

	// Returns floor slope surface Y for a body with horizontal span [bodyLeft, bodyRight]
	bool EvalFloorSlopeY(U32 flags, I32 tx, I32 ty, F32 s, F32 bodyLeft, F32 bodyRight, F32& outSurfaceY)
	{
		const F32 x0 = tx * s;
		const F32 x1 = x0 + s;
		const F32 y0 = ty * s;
		const F32 y1 = y0 + s;

		if (bodyRight <= x0 || bodyLeft >= x1) { return false; }

		if (flags == (U32)CollisionType::SlopeUpRight)
		{
			// '/' slope: highest contact is bodyRight clamped to [x0, x1]
			const F32 sampleX = Math::Clamp(bodyRight, x0, x1);
			const F32 u = (sampleX - x0) / s;
			outSurfaceY = y1 - u * s;
			return true;
		}
		if (flags == (U32)CollisionType::SlopeUpLeft)
		{
			// '\' slope: highest contact is bodyLeft clamped to [x0, x1]
			const F32 sampleX = Math::Clamp(bodyLeft, x0, x1);
			const F32 u = (sampleX - x0) / s;
			outSurfaceY = y0 + u * s;
			return true;
		}
		return false;
	}

	// Returns ceiling slope bottom Y for a body with horizontal span [bodyLeft, bodyRight]
	bool EvalCeilingSlopeY(U32 flags, I32 tx, I32 ty, F32 s, F32 bodyLeft, F32 bodyRight, F32& outCeilY)
	{
		const F32 x0 = tx * s;
		const F32 x1 = x0 + s;
		const F32 y0 = ty * s;
		const F32 y1 = y0 + s;

		if (bodyRight <= x0 || bodyLeft >= x1) { return false; }

		if (flags == (U32)CollisionType::SlopeCeilingRight)
		{
			// Top-left wedge: lowest ceiling contact is bodyLeft clamped to [x0, x1]
			const F32 sampleX = Math::Clamp(bodyLeft, x0, x1);
			const F32 u = (sampleX - x0) / s;
			outCeilY = y1 - u * s;
			return true;
		}
		if (flags == (U32)CollisionType::SlopeCeilingLeft)
		{
			// Top-right wedge: lowest ceiling contact is bodyRight clamped to [x0, x1]
			const F32 sampleX = Math::Clamp(bodyRight, x0, x1);
			const F32 u = (sampleX - x0) / s;
			outCeilY = y0 + u * s;
			return true;
		}
		return false;
	}
}

bool Tilemap::SweepX(Transform2D& transform, const ColliderAABB& aabb, Vector2& velocity, F32 dt, U32* outHitType)
{
	if (outHitType) { *outHitType = (U32)CollisionType::None; }
	const F32 stepDt = (dt >= 0.0f) ? dt : (F32)Time::FixedDeltaTime();
	const F32 amount = velocity.x * stepDt;
	if (amount == 0.0f) { return false; }

	const F32 tileSize = unitSizePx;
	const Vector2 halfPx = aabb.halfExtents * Math::Abs(transform.scale) * tileSize;
	const Vector2 offPx = aabb.offset * transform.scale * tileSize;

	const bool movingRight = amount > 0.0f;
	F32 targetX = transform.position.x + amount;

	static constexpr F32 Inset = 0.05f;
	const F32 prevLeft = transform.position.x + offPx.x - halfPx.x;
	const F32 prevRight = transform.position.x + offPx.x + halfPx.x;
	const F32 bodyTop = transform.position.y + offPx.y - halfPx.y + Inset;
	const F32 bodyBottom = transform.position.y + offPx.y + halfPx.y - Inset;

	// If moving into a floor slope, compute the lifted Y first so we don't snag on an adjacent top-of-slope floor tile
	F32 liftedBottom = bodyBottom;
	if (velocity.y >= -1e-2f)
	{
		const F32 nextLeft = targetX + offPx.x - halfPx.x;
		const F32 nextRight = targetX + offPx.x + halfPx.x;
		const I32 sMinX = (I32)Math::FloorF(nextLeft / tileSize);
		const I32 sMaxX = (I32)Math::FloorF(nextRight / tileSize);
		const I32 footTY = (I32)Math::FloorF((transform.position.y + offPx.y + halfPx.y - 0.05f) / tileSize);

		for (I32 ty = footTY - 1; ty <= footTY; ++ty)
		{
			for (I32 tx = sMinX; tx <= sMaxX; ++tx)
			{
				const U32 flags = GetTileCollision(tx, ty);
				if (!IsFloorSlope(flags)) { continue; }
				F32 surfaceY = 0.0f;
				if (EvalFloorSlopeY(flags, tx, ty, tileSize, nextLeft, nextRight, surfaceY))
				{
					const F32 curBottom = transform.position.y + offPx.y + halfPx.y;
					const F32 tileBottom = (ty + 1) * tileSize;
					if (curBottom >= surfaceY - 0.5f && curBottom <= tileBottom + 2.0f)
					{
						liftedBottom = Math::Min(liftedBottom, surfaceY - Inset);
					}
				}
			}
		}
	}

	const F32 checkTop = bodyTop - (bodyBottom - liftedBottom);
	const I32 startTileY = (I32)Math::FloorF(checkTop / tileSize);
	const I32 endTileY = (I32)Math::FloorF(liftedBottom / tileSize);

	const F32 nextLeft = targetX + offPx.x - halfPx.x;
	const F32 nextRight = targetX + offPx.x + halfPx.x;
	const I32 startTileX = (I32)Math::FloorF((movingRight ? prevRight : prevLeft) / tileSize);
	const I32 endTileX = (I32)Math::FloorF((movingRight ? nextRight : nextLeft) / tileSize);
	const I32 stepX = movingRight ? 1 : -1;

	bool hitWall = false;
	U32 hitFlags = (U32)CollisionType::None;
	F32 bestX = targetX;

	for (I32 x = startTileX; x != endTileX + stepX; x += stepX)
	{
		for (I32 y = startTileY; y <= endTileY; ++y)
		{
			const U32 flags = GetTileCollision(x, y);
			F32 minX, minY, maxX, maxY;
			if (GetSubTileAABB(flags, x, y, tileSize, minX, minY, maxX, maxY))
			{
				// Vertical overlap test against sub-tile AABB
				if (liftedBottom <= minY || checkTop >= maxY) { continue; }

				if (movingRight)
				{
					if (nextRight > minX && prevRight <= minX + 1.0f)
					{
						const F32 resolvedX = minX - halfPx.x - offPx.x;
						if (!hitWall || resolvedX < bestX)
						{
							bestX = resolvedX;
							hitWall = true;
							hitFlags = flags;
						}
					}
				}
				else
				{
					if (nextLeft < maxX && prevLeft >= maxX - 1.0f)
					{
						const F32 resolvedX = maxX + halfPx.x - offPx.x;
						if (!hitWall || resolvedX > bestX)
						{
							bestX = resolvedX;
							hitWall = true;
							hitFlags = flags;
						}
					}
				}
			}
			else if (IsFloorSlope(flags) || IsCeilingSlope(flags))
			{
				// Solid vertical back-wall face of each slope triangle:
				//   SlopeUpLeft (\) & SlopeCeilingRight -> solid left face at x0 (blocks moving right)
				//   SlopeUpRight (/) & SlopeCeilingLeft -> solid right face at x1 (blocks moving left)
				const F32 x0 = x * tileSize;
				const F32 x1 = x0 + tileSize;
				const F32 y0 = y * tileSize;
				const F32 y1 = y0 + tileSize;

				if (liftedBottom <= y0 || checkTop >= y1) { continue; }

				const bool hasLeftWall = (flags == (U32)CollisionType::SlopeUpLeft || flags == (U32)CollisionType::SlopeCeilingRight);
				const bool hasRightWall = (flags == (U32)CollisionType::SlopeUpRight || flags == (U32)CollisionType::SlopeCeilingLeft);

				if (movingRight && hasLeftWall && nextRight > x0 && prevRight <= x0 + 1.0f)
				{
					const F32 resolvedX = x0 - halfPx.x - offPx.x;
					if (!hitWall || resolvedX < bestX)
					{
						bestX = resolvedX;
						hitWall = true;
						hitFlags = flags;
					}
				}
				else if (!movingRight && hasRightWall && nextLeft < x1 && prevLeft >= x1 - 1.0f)
				{
					const F32 resolvedX = x1 + halfPx.x - offPx.x;
					if (!hitWall || resolvedX > bestX)
					{
						bestX = resolvedX;
						hitWall = true;
						hitFlags = flags;
					}
				}
			}
		}
	}

	transform.position.x = bestX;
	if (hitWall)
	{
		if (outHitType) { *outHitType = hitFlags; }
		velocity.x = 0.0f;
	}

	// Apply floor slope lift and ceiling slope push at the final X
	const F32 finalLeft = transform.position.x + offPx.x - halfPx.x;
	const F32 finalRight = transform.position.x + offPx.x + halfPx.x;
	const I32 minTX = (I32)Math::FloorF(finalLeft / tileSize);
	const I32 maxTX = (I32)Math::FloorF(finalRight / tileSize);

	if (velocity.y >= -1e-2f)
	{
		const F32 curBottom = transform.position.y + offPx.y + halfPx.y;
		const I32 footTY = (I32)Math::FloorF((curBottom - 0.05f) / tileSize);
		F32 bestSurfaceY = curBottom;
		bool lifted = false;

		for (I32 ty = footTY - 1; ty <= footTY; ++ty)
		{
			for (I32 tx = minTX; tx <= maxTX; ++tx)
			{
				const U32 flags = GetTileCollision(tx, ty);
				if (!IsFloorSlope(flags)) { continue; }
				F32 surfaceY = 0.0f;
				if (EvalFloorSlopeY(flags, tx, ty, tileSize, finalLeft, finalRight, surfaceY))
				{
					const F32 tileBottom = (ty + 1) * tileSize;
					if (curBottom >= surfaceY && curBottom <= tileBottom + 2.0f)
					{
						if (!lifted || surfaceY < bestSurfaceY)
						{
							bestSurfaceY = surfaceY;
							lifted = true;
						}
					}
				}
			}
		}
		if (lifted)
		{
			transform.position.y = bestSurfaceY - halfPx.y - offPx.y;
		}
	}

	// Ceiling slopes during horizontal movement
	{
		const F32 curTop = transform.position.y + offPx.y - halfPx.y;
		const I32 headTY = (I32)Math::FloorF((curTop + 0.05f) / tileSize);
		F32 lowestCeilY = curTop;
		bool pushedDown = false;

		for (I32 ty = headTY; ty <= headTY + 1; ++ty)
		{
			for (I32 tx = minTX; tx <= maxTX; ++tx)
			{
				const U32 flags = GetTileCollision(tx, ty);
				if (!IsCeilingSlope(flags)) { continue; }
				F32 ceilY = 0.0f;
				if (EvalCeilingSlopeY(flags, tx, ty, tileSize, finalLeft, finalRight, ceilY))
				{
					const F32 tileTop = ty * tileSize;
					if (curTop < ceilY && curTop >= tileTop - 2.0f)
					{
						if (!pushedDown || ceilY > lowestCeilY)
						{
							lowestCeilY = ceilY;
							pushedDown = true;
						}
					}
				}
			}
		}
		if (pushedDown)
		{
			transform.position.y = lowestCeilY + halfPx.y - offPx.y;
			if (velocity.y < 0.0f) { velocity.y = 0.0f; }
		}
	}

	return hitWall;
}

bool Tilemap::SweepY(Transform2D& transform, const ColliderAABB& aabb, Vector2& velocity, F32 dt, bool ignoreOneWay, U32* outHitType)
{
	if (outHitType) { *outHitType = (U32)CollisionType::None; }
	const F32 stepDt = (dt >= 0.0f) ? dt : (F32)Time::FixedDeltaTime();
	const F32 amount = velocity.y * stepDt;
	if (amount == 0.0f) { return false; }

	const F32 tileSize = unitSizePx;
	const Vector2 halfPx = aabb.halfExtents * Math::Abs(transform.scale) * tileSize;
	const Vector2 offPx = aabb.offset * transform.scale * tileSize;

	const bool movingDown = amount > 0.0f;
	const F32 targetY = transform.position.y + amount;

	static constexpr F32 Inset = 0.05f;
	const F32 bodyLeft = transform.position.x + offPx.x - halfPx.x + Inset;
	const F32 bodyRight = transform.position.x + offPx.x + halfPx.x - Inset;
	const F32 fullLeft = transform.position.x + offPx.x - halfPx.x;
	const F32 fullRight = transform.position.x + offPx.x + halfPx.x;

	const F32 prevBottom = transform.position.y + offPx.y + halfPx.y;
	const F32 prevTop = transform.position.y + offPx.y - halfPx.y;
	const F32 nextBottom = targetY + offPx.y + halfPx.y;
	const F32 nextTop = targetY + offPx.y - halfPx.y;

	const I32 startTileX = (I32)Math::FloorF(bodyLeft / tileSize);
	const I32 endTileX = (I32)Math::FloorF(bodyRight / tileSize);
	const I32 startTileY = (I32)Math::FloorF((movingDown ? prevBottom : prevTop) / tileSize);
	const I32 endTileY = (I32)Math::FloorF((movingDown ? nextBottom : nextTop) / tileSize);
	const I32 stepY = movingDown ? 1 : -1;

	bool hit = false;
	U32 hitFlags = (U32)CollisionType::None;
	F32 bestY = targetY;

	for (I32 y = startTileY; y != endTileY + stepY; y += stepY)
	{
		for (I32 x = startTileX; x <= endTileX; ++x)
		{
			const U32 flags = GetTileCollision(x, y);

			F32 minX, minY, maxX, maxY;
			if (GetSubTileAABB(flags, x, y, tileSize, minX, minY, maxX, maxY))
			{
				if (bodyRight <= minX || bodyLeft >= maxX) { continue; }

				if (movingDown)
				{
					if (nextBottom > minY && prevBottom <= minY + 1.0f)
					{
						const F32 resolvedY = minY - halfPx.y - offPx.y;
						if (!hit || resolvedY < bestY)
						{
							bestY = resolvedY;
							hit = true;
							hitFlags = flags;
						}
					}
				}
				else
				{
					if (nextTop < maxY && prevTop >= maxY - 1.0f)
					{
						const F32 resolvedY = maxY + halfPx.y - offPx.y;
						if (!hit || resolvedY > bestY)
						{
							bestY = resolvedY;
							hit = true;
							hitFlags = flags;
						}
					}
				}
			}
			else if (!ignoreOneWay && flags == (U32)CollisionType::OneWay && movingDown)
			{
				const F32 platformTopY = y * tileSize;
				if (nextBottom > platformTopY && prevBottom <= platformTopY + 1.0f)
				{
					const F32 resolvedY = platformTopY - halfPx.y - offPx.y;
					if (!hit || resolvedY < bestY)
					{
						bestY = resolvedY;
						hit = true;
						hitFlags = flags;
					}
				}
			}
			else if (IsFloorSlope(flags))
			{
				if (movingDown)
				{
					F32 surfaceY = 0.0f;
					if (EvalFloorSlopeY(flags, x, y, tileSize, fullLeft, fullRight, surfaceY))
					{
						const F32 tileBottom = (y + 1) * tileSize;
						if (nextBottom >= surfaceY && prevBottom <= tileBottom + 1.5f)
						{
							const F32 resolvedY = surfaceY - halfPx.y - offPx.y;
							if (!hit || resolvedY < bestY)
							{
								bestY = resolvedY;
								hit = true;
								hitFlags = flags;
							}
						}
					}
				}
				else
				{
					// Solid flat underside of floor slope at y1
					const F32 x0 = x * tileSize;
					const F32 x1 = x0 + tileSize;
					const F32 y1 = (y + 1) * tileSize;
					if (bodyRight > x0 && bodyLeft < x1 && nextTop < y1 && prevTop >= y1 - 1.0f)
					{
						const F32 resolvedY = y1 + halfPx.y - offPx.y;
						if (!hit || resolvedY > bestY)
						{
							bestY = resolvedY;
							hit = true;
							hitFlags = flags;
						}
					}
				}
			}
			else if (IsCeilingSlope(flags))
			{
				if (!movingDown)
				{
					F32 ceilY = 0.0f;
					if (EvalCeilingSlopeY(flags, x, y, tileSize, fullLeft, fullRight, ceilY))
					{
						const F32 tileTop = y * tileSize;
						if (nextTop <= ceilY && prevTop >= tileTop - 1.5f)
						{
							const F32 resolvedY = ceilY + halfPx.y - offPx.y;
							if (!hit || resolvedY > bestY)
							{
								bestY = resolvedY;
								hit = true;
								hitFlags = flags;
							}
						}
					}
				}
				else
				{
					// Solid flat top face of ceiling slope at y0
					const F32 x0 = x * tileSize;
					const F32 x1 = x0 + tileSize;
					const F32 y0 = y * tileSize;
					if (bodyRight > x0 && bodyLeft < x1 && nextBottom > y0 && prevBottom <= y0 + 1.0f)
					{
						const F32 resolvedY = y0 - halfPx.y - offPx.y;
						if (!hit || resolvedY < bestY)
						{
							bestY = resolvedY;
							hit = true;
							hitFlags = flags;
						}
					}
				}
			}
		}
	}

	transform.position.y = bestY;
	if (hit)
	{
		if (outHitType) { *outHitType = hitFlags; }
		velocity.y = 0.0f;
		return true;
	}
	return false;
}

bool Tilemap::ProbeGround(Transform2D& transform, const ColliderAABB& aabb, bool ignoreOneWay, bool allowSlopeSnap, F32 maxSnapDistance, U32* outHitType)
{
	if (outHitType) { *outHitType = (U32)CollisionType::None; }

	const F32 tileSize = unitSizePx;
	const Vector2 halfPx = aabb.halfExtents * Math::Abs(transform.scale) * tileSize;
	const Vector2 offPx = aabb.offset * transform.scale * tileSize;

	const F32 bottomY = transform.position.y + offPx.y + halfPx.y;
	const F32 fullLeft = transform.position.x + offPx.x - halfPx.x;
	const F32 fullRight = transform.position.x + offPx.x + halfPx.x;
	const F32 leftX = fullLeft + 0.5f;
	const F32 rightX = fullRight - 0.5f;

	const I32 tx0 = (I32)Math::FloorF(leftX / tileSize);
	const I32 tx1 = (I32)Math::FloorF(rightX / tileSize);
	const I32 tyFoot = (I32)Math::FloorF((bottomY + 0.75f) / tileSize);
	const I32 tyMax = allowSlopeSnap
		? (I32)Math::FloorF((bottomY + Math::Max(1.0f, maxSnapDistance)) / tileSize)
		: tyFoot;

	// 1. Check direct contact with solid/half/one-way/slope surfaces within 0.75px
	for (I32 ty = tyFoot - 1; ty <= tyFoot; ++ty)
	{
		for (I32 tx = tx0; tx <= tx1; ++tx)
		{
			const U32 col = GetTileCollision(tx, ty);
			F32 minX, minY, maxX, maxY;
			if (GetSubTileAABB(col, tx, ty, tileSize, minX, minY, maxX, maxY))
			{
				if (rightX > minX && leftX < maxX && bottomY >= minY - 0.75f && bottomY <= minY + 1.0f)
				{
					if (outHitType) { *outHitType = col; }
					return true;
				}
			}
			else if (!ignoreOneWay && col == (U32)CollisionType::OneWay)
			{
				const F32 topY = ty * tileSize;
				if (bottomY >= topY - 0.75f && bottomY <= topY + 0.75f)
				{
					if (outHitType) { *outHitType = col; }
					return true;
				}
			}
			else if (IsFloorSlope(col))
			{
				F32 surfaceY = 0.0f;
				if (EvalFloorSlopeY(col, tx, ty, tileSize, fullLeft, fullRight, surfaceY))
				{
					if (bottomY >= surfaceY - 1.0f && bottomY <= surfaceY + 1.5f)
					{
						if (outHitType) { *outHitType = col; }
						return true;
					}
				}
			}
			else if (IsCeilingSlope(col))
			{
				const F32 x0 = tx * tileSize;
				const F32 x1 = x0 + tileSize;
				const F32 topY = ty * tileSize;
				if (rightX > x0 && leftX < x1 && bottomY >= topY - 0.75f && bottomY <= topY + 1.0f)
				{
					if (outHitType) { *outHitType = col; }
					return true;
				}
			}
		}
	}

	// 2. Smooth downward slope snap when walking down a slope
	if (allowSlopeSnap && maxSnapDistance > 0.0f)
	{
		F32 bestSnapY = bottomY + maxSnapDistance + 1.0f;
		U32 snapType = (U32)CollisionType::None;
		bool foundSnap = false;

		for (I32 ty = tyFoot; ty <= tyMax; ++ty)
		{
			for (I32 tx = tx0; tx <= tx1; ++tx)
			{
				const U32 col = GetTileCollision(tx, ty);
				if (!IsFloorSlope(col)) { continue; }
				F32 surfaceY = 0.0f;
				if (EvalFloorSlopeY(col, tx, ty, tileSize, fullLeft, fullRight, surfaceY))
				{
					if (surfaceY >= bottomY - 0.5f && surfaceY <= bottomY + maxSnapDistance && surfaceY < bestSnapY)
					{
						bestSnapY = surfaceY;
						snapType = col;
						foundSnap = true;
					}
				}
			}
		}

		if (foundSnap)
		{
			transform.position.y = bestSnapY - halfPx.y - offPx.y;
			if (outHitType) { *outHitType = snapType; }
			return true;
		}
	}

	return false;
}

Vector<String> Tilemap::CreateManifest(U32& bufferSize)
{
	Hashset<AssetId> textureIds;

	for (const auto& [key, entity] : chunkMap)
	{
		TilemapChunk& chunk = Registry::GetComponent<TilemapChunk>(entity.Id());

		for (U32 layer = 0; layer <= (U32)TileLayer::Foreground; ++layer)
		{
			for (U32 i = 0; i < ChunkSize * ChunkSize; ++i)
			{
				const Tile& tile = chunk.layers[layer][i];
				if (tile.IsEmpty() || tile.IsTilesetTile()) { continue; }
				textureIds.Insert(tile.data);
			}
		}
	}

	Vector<String> manifest;
	manifest.Reserve(textureIds.Size());

	for (AssetId id : textureIds)
	{
		String assetKey = AssetRegistry::GetAssetKey(id);
		if (assetKey.Empty())
		{
			Logger::Warn("Tilemap::CreateManifest: skipping unknown texture AssetId 0x{:08X}", id);
			continue;
		}

		bufferSize += (U32)assetKey.Size() + 1;
		manifest.Push(Move(assetKey));
	}

	bufferSize += sizeof(U32);
	return manifest;
}

static DataWriter SerializeTilemapV2(const Hashmap<U64, Entity>& chunks)
{
	Hashset<AssetId> textureIds;
	Hashset<AssetId> tilesetIds;

	Vector<std::pair<U64, Entity>> liveChunks;
	liveChunks.Reserve(chunks.Size());

	for (const auto& [key, entity] : chunks)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id()) || !Registry::HasComponent<TilemapChunk>(entity.Id()))
		{
			continue;
		}
		liveChunks.Push({ key, entity });

		TilemapChunk& chunk = Registry::GetComponent<TilemapChunk>(entity.Id());
		for (U32 layer = 0; layer <= (U32)TileLayer::Foreground; ++layer)
		{
			for (U32 i = 0; i < ChunkSize * ChunkSize; ++i)
			{
				const Tile& tile = chunk.layers[layer][i];
				if (tile.IsEmpty()) { continue; }
				if (tile.IsTilesetTile()) { tilesetIds.Insert(tile.data); }
				else { textureIds.Insert(tile.data); }
			}
		}
	}

	Vector<String> textureKeys;
	for (AssetId id : textureIds)
	{
		String key = AssetRegistry::GetAssetKey(id);
		if (!key.Empty()) { textureKeys.Push(Move(key)); }
	}

	Vector<String> tilesetKeys;
	for (AssetId id : tilesetIds)
	{
		String key = AssetRegistry::GetAssetKey(id);
		if (!key.Empty()) { tilesetKeys.Push(Move(key)); }
	}

	DataWriter writer;
	writer.Write(TilemapMagicV2);
	writer.Write(TilemapFormatVersion);

	writer.Write((U32)textureKeys.Size());
	for (const String& k : textureKeys) { writer.Write(k); }

	writer.Write((U32)tilesetKeys.Size());
	for (const String& k : tilesetKeys) { writer.Write(k); }

	writer.Write((U32)liveChunks.Size());
	for (const auto& [key, entity] : liveChunks)
	{
		writer.Write(key);
		TilemapChunk& chunk = Registry::GetComponent<TilemapChunk>(entity.Id());
		writer.Write(&chunk.layers, sizeof(chunk.layers));
	}

	return writer;
}

void Tilemap::Save(const String& filepath)
{
	DataWriter writer = SerializeTilemapV2(chunkMap);
	FileIO::WriteFileAsync(filepath, writer.Data(), writer.Size(), 0, [filepath](FileData& data, void*) {
		AssetRegistry::RegisterFile(filepath);
		FileIO::FreeData(data);
	});
}

void Tilemap::SaveSync(const String& filepath)
{
	DataWriter writer = SerializeTilemapV2(chunkMap);
	FileIO::WriteFileSync(filepath, writer.Data(), writer.Size());
	AssetRegistry::RegisterFile(filepath);
}

void Tilemap::Load(const String& filepath)
{
	auto FinishLoad = [](FileData& data, void*)
	{
		if (!data.buffer || data.dataSize == 0)
		{
			FileIO::FreeData(data);
			return;
		}

		DataReader reader(data);

		U32 firstWord = 0;
		reader.Read(firstWord);

		Vector<String> manifestTextures;
		Vector<String> manifestTilesets;
		Vector<LoadedChunkData> parsedChunks;

		if (firstWord == TilemapMagicV2)
		{
			U32 version = 0;
			reader.Read(version);

			U32 textureCount = 0;
			reader.Read(textureCount);
			manifestTextures.Reserve(textureCount);
			for (U32 i = 0; i < textureCount; ++i)
			{
				manifestTextures.Push(reader.ReadString());
			}

			U32 tilesetCount = 0;
			reader.Read(tilesetCount);
			manifestTilesets.Reserve(tilesetCount);
			for (U32 i = 0; i < tilesetCount; ++i)
			{
				manifestTilesets.Push(reader.ReadString());
			}

			U32 chunkCount = 0;
			reader.Read(chunkCount);
			parsedChunks.Resize(chunkCount);
			for (U32 i = 0; i < chunkCount; ++i)
			{
				U64 key = 0;
				reader.Read(key);

				parsedChunks[i].chunkX = (I32)(key >> 32);
				parsedChunks[i].chunkY = (I32)(key & 0xFFFFFFFF);
				reader.Read(&parsedChunks[i].layers, sizeof(parsedChunks[i].layers));
			}
		}
		else
		{
			U32 textureCount = firstWord;
			manifestTextures.Reserve(textureCount);
			for (U32 i = 0; i < textureCount; ++i)
			{
				manifestTextures.Push(reader.ReadString());
			}

			U32 chunkCount = 0;
			reader.Read(chunkCount);
			parsedChunks.Resize(chunkCount);

			Vector<U32> legacyLayerBuf;
			legacyLayerBuf.Resize(ChunkSize * ChunkSize * (U32)TileLayer::Count);
			for (U32 i = 0; i < chunkCount; ++i)
			{
				U64 key = 0;
				reader.Read(key);

				parsedChunks[i].chunkX = (I32)(key >> 32);
				parsedChunks[i].chunkY = (I32)(key & 0xFFFFFFFF);
				reader.Read(legacyLayerBuf.Data(), legacyLayerBuf.Size() * sizeof(U32));

				for (U32 layer = 0; layer < (U32)TileLayer::Count; ++layer)
				{
					for (U32 idx = 0; idx < ChunkSize * ChunkSize; ++idx)
					{
						U32 rawVal = legacyLayerBuf[layer * ChunkSize * ChunkSize + idx];
						parsedChunks[i].layers[layer][idx] = Tile{ rawVal, LegacySingleTextureTile, InvalidTerrainId };
					}
				}
			}
		}

		FileIO::FreeData(data);

		std::lock_guard<std::mutex> lock(taskMutex);
		mainThreadTasks.Push([textures = Move(manifestTextures), tilesets = Move(manifestTilesets), chunks = Move(parsedChunks)]()
		{
			for (const String& assetKey : textures)
			{
				String virtualPath = assetKey.StartsWith("assets://")
					? assetKey
					: ("assets://" + assetKey);

				Resources::Load<Texture>(virtualPath);
			}

			for (const String& assetKey : tilesets)
			{
				String virtualPath = assetKey.StartsWith("assets://")
					? assetKey
					: ("assets://" + assetKey);

				TilesetManager::Load(virtualPath);
			}

			for (auto& [key, entity] : chunkMap)
			{
				if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { continue; }
				if (Registry::HasComponent<TilemapRenderData>(entity.Id()))
				{
					TilemapRenderData& rd = Registry::GetComponent<TilemapRenderData>(entity.Id());
					if (rd.isInitialized)
					{
						Renderer::DestroyBuffer(rd.vertexBuffer);
						Renderer::DestroyBuffer(rd.indexBuffer);
						Renderer::DestroyBuffer(rd.collisionVertexBuffer);
						Renderer::DestroyBuffer(rd.collisionIndexBuffer);
					}
				}
				Registry::DestroyEntity(entity);
			}
			chunkMap.Clear();

			for (const LoadedChunkData& loadedChunk : chunks)
			{
				Entity chunkEntity = GetOrCreateChunk(loadedChunk.chunkX, loadedChunk.chunkY);
				TilemapChunk& chunk = Registry::GetComponent<TilemapChunk>(chunkEntity.Id());
				chunk.layers = loadedChunk.layers;
				chunk.isDirty = true;
			}
		});
	};

	FileIO::ReadFileAsync(filepath, FinishLoad);
}

void Tilemap::Unload()
{
	std::lock_guard<std::mutex> lock(taskMutex);

	mainThreadTasks.Push([]() {

		for (auto& [key, entity] : chunkMap)
		{
			if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { continue; }
			if (Registry::HasComponent<TilemapRenderData>(entity.Id()))
			{
				TilemapRenderData& rd = Registry::GetComponent<TilemapRenderData>(entity.Id());
				if (rd.isInitialized)
				{
					Renderer::DestroyBuffer(rd.vertexBuffer);
					Renderer::DestroyBuffer(rd.indexBuffer);
					Renderer::DestroyBuffer(rd.collisionVertexBuffer);
					Renderer::DestroyBuffer(rd.collisionIndexBuffer);
				}
			}

			Registry::DestroyEntity(entity);
		}

		chunkMap.Clear();
	});
}

void Tilemap::UnloadImmediate()
{
	{
		std::lock_guard<std::mutex> lock(taskMutex);
		mainThreadTasks.Clear();
	}

	for (auto& [key, entity] : chunkMap)
	{
		if (!entity.Valid() || !Registry::IsAlive(entity.Id())) { continue; }
		if (Registry::HasComponent<TilemapRenderData>(entity.Id()))
		{
			TilemapRenderData& rd = Registry::GetComponent<TilemapRenderData>(entity.Id());
			if (rd.isInitialized)
			{
				Renderer::DestroyBuffer(rd.vertexBuffer);
				Renderer::DestroyBuffer(rd.indexBuffer);
				Renderer::DestroyBuffer(rd.collisionVertexBuffer);
				Renderer::DestroyBuffer(rd.collisionIndexBuffer);
			}
		}

		Registry::DestroyEntity(entity);
	}

	chunkMap.Clear();
}

void Tilemap::SetShowCollision(bool show) { showCollision = show; }
bool Tilemap::ShowCollision() { return showCollision; }