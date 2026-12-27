#include "Tileset.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Texture.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdlib>

Hashmap<AssetId, std::shared_ptr<Tileset>> TilesetManager::tilesets{};

namespace
{
	bool ParseU32Value(StringView sv, U32& out)
	{
		sv = sv.Trim();
		if (sv.Empty()) { return false; }
		U32 v = 0;
		const auto [ptr, ec] = std::from_chars(sv.Data(), sv.Data() + sv.Size(), v);
		if (ec != std::errc{} || ptr != sv.Data() + sv.Size()) { return false; }
		out = v;
		return true;
	}
}

U8 TerrainRuleSet::CanonicalizeMask(U8 rawMask, AutotileMode mode)
{
	if (mode == AutotileMode::Bitmask4)
	{
		return rawMask & NeighborBit::CardinalMask;
	}

	U8 mask = rawMask;
	if ((mask & (NeighborBit::N | NeighborBit::E)) != (NeighborBit::N | NeighborBit::E)) { mask &= ~NeighborBit::NE; }
	if ((mask & (NeighborBit::S | NeighborBit::E)) != (NeighborBit::S | NeighborBit::E)) { mask &= ~NeighborBit::SE; }
	if ((mask & (NeighborBit::S | NeighborBit::W)) != (NeighborBit::S | NeighborBit::W)) { mask &= ~NeighborBit::SW; }
	if ((mask & (NeighborBit::N | NeighborBit::W)) != (NeighborBit::N | NeighborBit::W)) { mask &= ~NeighborBit::NW; }
	return mask;
}

U16 TerrainRuleSet::ResolveTileIndex(U8 rawMask) const
{
	if (maskToTile.Empty()) { return iconTile; }

	const U8 target = CanonicalizeMask(rawMask, mode);

	if (const U16* exact = maskToTile.Get(target))
	{
		return *exact;
	}

	const U8 cardinalOnly = target & NeighborBit::CardinalMask;
	if (const U16* cardTile = maskToTile.Get(cardinalOnly))
	{
		return *cardTile;
	}

	U32 bestScore = U32_MAX;
	U16 bestTile = iconTile;
	for (const auto& [ruleMask, tileIdx] : maskToTile)
	{
		const U8 diff = ruleMask ^ target;
		const U32 cardinalDiff = std::popcount(static_cast<U8>(diff & NeighborBit::CardinalMask));
		const U32 diagDiff = std::popcount(static_cast<U8>(diff & ~NeighborBit::CardinalMask));
		const U32 score = cardinalDiff * 4u + diagDiff;
		if (score < bestScore)
		{
			bestScore = score;
			bestTile = tileIdx;
		}
	}

	return bestTile;
}

bool TerrainRuleSet::TryFindMaskForTile(U16 tileIndex, U8& outMask) const
{
	for (const auto& [mask, idx] : maskToTile)
	{
		if (idx == tileIndex)
		{
			outMask = mask;
			return true;
		}
	}
	return false;
}

void Tileset::RecomputeGridFromTexture()
{
	if (tileWidth == 0) { tileWidth = 16; }
	if (tileHeight == 0) { tileHeight = 16; }

	if (textureId == InvalidAssetId && !textureKey.Empty())
	{
		textureId = AssetRegistry::GetIdFromPath(textureKey);
	}

	if (textureId == InvalidAssetId) { return; }

	std::shared_ptr<Texture> tex = Resources::Load<Texture>(textureId);
	if (!tex || tex->Width() == 0 || tex->Height() == 0) { return; }

	const U32 texW = tex->Width();
	const U32 texH = tex->Height();
	const U32 usableW = (texW > margin * 2) ? (texW - margin * 2) : texW;
	const U32 usableH = (texH > margin * 2) ? (texH - margin * 2) : texH;

	columns = Math::Max(1u, (usableW + spacing) / (tileWidth + spacing));
	rows = Math::Max(1u, (usableH + spacing) / (tileHeight + spacing));
}

void Tileset::GetTileUV(U16 tileIndex, Vector2& outUvMin, Vector2& outUvMax) const
{
	outUvMin = { 0.0f, 0.0f };
	outUvMax = { 1.0f, 1.0f };

	if (columns == 0 || rows == 0) { return; }

	const U32 total = columns * rows;
	const U32 clampedIndex = (tileIndex < total) ? tileIndex : 0u;
	const U32 col = clampedIndex % columns;
	const U32 row = clampedIndex / columns;

	F32 texW = (F32)(margin * 2 + columns * tileWidth + (columns > 1 ? (columns - 1) * spacing : 0));
	F32 texH = (F32)(margin * 2 + rows * tileHeight + (rows > 1 ? (rows - 1) * spacing : 0));

	if (textureId != InvalidAssetId)
	{
		std::shared_ptr<Texture> tex = Resources::Load<Texture>(textureId);
		if (tex && tex->Width() > 0 && tex->Height() > 0)
		{
			texW = (F32)tex->Width();
			texH = (F32)tex->Height();
		}
	}

	if (texW <= 0.0f || texH <= 0.0f) { return; }

	const F32 px0 = (F32)(margin + col * (tileWidth + spacing));
	const F32 py0 = (F32)(margin + row * (tileHeight + spacing));
	const F32 px1 = px0 + (F32)tileWidth;
	const F32 py1 = py0 + (F32)tileHeight;

	constexpr F32 kEps = 0.0005f;
	outUvMin = { (px0 + kEps) / texW, (py0 + kEps) / texH };
	outUvMax = { (px1 - kEps) / texW, (py1 - kEps) / texH };
}

U32 Tileset::GetTileCollision(U16 tileIndex) const
{
	const U32* found = tileCollisions.Get(tileIndex);
	return found ? *found : U32_MAX;
}

void Tileset::ApplyStandardPreset(U16 terrainIndex, StandardTilesetPreset preset)
{
	if (terrainIndex >= terrains.Size()) { return; }
	TerrainRuleSet& t = terrains[terrainIndex];
	t.maskToTile.Clear();

	using namespace NeighborBit;
	const U32 cols = Math::Max(1u, columns);
	const U32 maxTiles = Math::Max(1u, TileCount());

	constexpr U8 N  = NeighborBit::N;
	constexpr U8 NE = NeighborBit::NE;
	constexpr U8 E  = NeighborBit::E;
	constexpr U8 SE = NeighborBit::SE;
	constexpr U8 S  = NeighborBit::S;
	constexpr U8 SW = NeighborBit::SW;
	constexpr U8 W  = NeighborBit::W;
	constexpr U8 NW = NeighborBit::NW;

	auto Put = [&](U8 mask, U32 col, U32 row)
	{
		U32 idx = row * cols + col;
		if (idx < maxTiles)
		{
			t.maskToTile[TerrainRuleSet::CanonicalizeMask(mask, t.mode)] = static_cast<U16>(idx);
		}
	};

	if (preset == StandardTilesetPreset::Grid3x3)
	{
		t.mode = AutotileMode::Bitmask4;
		Put(E | S,         0, 0);
		Put(W | E | S,     1, 0);
		Put(W | S,         2, 0);
		Put(N | E | S,     0, 1);
		Put(N | E | S | W, 1, 1);
		Put(N | W | S,     2, 1);
		Put(N | E,         0, 2);
		Put(N | W | E,     1, 2);
		Put(N | W,         2, 2);
		Put(0,             1, 0);
		Put(E,             0, 0);
		Put(W,             2, 0);
		Put(W | E,         1, 0);
		Put(S,             1, 0);
		Put(N,             1, 2);
		Put(N | S,         1, 1);
		t.iconTile = static_cast<U16>(Math::Min(1u * cols + 1u, maxTiles - 1u));
		return;
	}

	if (preset == StandardTilesetPreset::Cardinal4x4)
	{
		t.mode = AutotileMode::Bitmask4;
		const U8 masks[16] = {
			0,             S,             E,             E | S,
			N,             N | S,         N | E,         N | E | S,
			W,             W | S,         W | E,         W | E | S,
			N | W,         N | W | S,     N | W | E,     N | E | S | W
		};
		for (U32 i = 0; i < 16; ++i)
		{
			Put(masks[i], i % 4, i / 4);
		}
		t.iconTile = static_cast<U16>(Math::Min(3u * cols + 3u, maxTiles - 1u));
		return;
	}

	if (preset == StandardTilesetPreset::Blob12x4)
	{
		t.mode = AutotileMode::Blob47;
		struct CellMask { U32 col; U32 row; U8 mask; };
		const CellMask table[] = {
			{ 0, 0, S },
			{ 1, 0, E | SE | S },
			{ 2, 0, E | SE | S | SW | W },
			{ 3, 0, S | SW | W },
			{ 4, 0, E | S },
			{ 5, 0, E | S | W },
			{ 6, 0, S | W },
			{ 7, 0, N | E | SE | S | SW | W | NW },
			{ 8, 0, N | NE | E | SE | S | W | NW },
			{ 9, 0, N | E | SE | S | W },
			{ 10, 0, N | E | S | SW | W },
			{ 11, 0, N | E | S | W },
			{ 0, 1, N | S },
			{ 1, 1, N | NE | E | SE | S },
			{ 2, 1, N | NE | E | SE | S | SW | W | NW },
			{ 3, 1, N | S | SW | W | NW },
			{ 4, 1, N | E | S },
			{ 5, 1, E | SE | S | W },
			{ 6, 1, N | S | W },
			{ 7, 1, N | NE | E | S | SW | W | NW },
			{ 8, 1, N | NE | E | SE | S | SW | W },
			{ 9, 1, N | NE | E | S | W },
			{ 10, 1, N | E | S | W | NW },
			{ 11, 1, N | NE | E | S | SW | W },
			{ 0, 2, N },
			{ 1, 2, N | NE | E },
			{ 2, 2, N | NE | E | W | NW },
			{ 3, 2, N | W | NW },
			{ 4, 2, N | E },
			{ 5, 2, N | E | W },
			{ 6, 2, N | W },
			{ 7, 2, N | NE | E | SE | S | W },
			{ 8, 2, N | E | SE | S | SW | W },
			{ 9, 2, N | NE | E | S },
			{ 10, 2, N | E | SE | S },
			{ 11, 2, N | E | SE | S | W | NW },
			{ 0, 3, 0 },
			{ 1, 3, E },
			{ 2, 3, E | W },
			{ 3, 3, W },
			{ 4, 3, E | S | SW | W },
			{ 5, 3, N | E | W | NW },
			{ 6, 3, N | NE | E | W },
			{ 7, 3, N | S | SW | W },
			{ 8, 3, N | S | W | NW },
			{ 9, 3, N | E | S | SW | W | NW },
			{ 10, 3, N | NE | E | S | W | NW },
		};
		for (const CellMask& cm : table)
		{
			Put(cm.mask, cm.col, cm.row);
		}
		t.iconTile = static_cast<U16>(Math::Min(1u * cols + 2u, maxTiles - 1u));
	}
}

String TilesetManager::SerializeToString(const Tileset& ts)
{
	String out;
	out.Reserve(512);
	out.Append(
		"# Nihility Tileset\n"
		"[Tileset]\n"
		"format_version = ", ts.formatVersion, "\n"
		"name = ", ts.name, "\n"
		"texture = ", ts.textureKey, "\n");
	if (!ts.normalTextureKey.Empty())
	{
		out.Append("normal_texture = ", ts.normalTextureKey, "\n");
	}
	out.Append(
		"tile_width = ", ts.tileWidth, "\n"
		"tile_height = ", ts.tileHeight, "\n"
		"columns = ", ts.columns, "\n"
		"rows = ", ts.rows, "\n"
		"margin = ", ts.margin, "\n"
		"spacing = ", ts.spacing, "\n");

	if (!ts.tileCollisions.Empty())
	{
		out.Append("\n[TileCollision]\n");
		Vector<std::pair<U16, U32>> sorted;
		sorted.Reserve(ts.tileCollisions.Size());
		for (const auto& [tileIdx, colType] : ts.tileCollisions) { sorted.Push({ tileIdx, colType }); }
		std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		for (const auto& [tileIdx, colType] : sorted)
		{
			if (colType == U32_MAX) { continue; }
			out.Append(tileIdx, " = ", colType, "\n");
		}
	}

	for (const TerrainRuleSet& terrain : ts.terrains)
	{
		out.Append(
			"\n[Terrain]\n"
			"name = ", terrain.name, "\n"
			"mode = ", (terrain.mode == AutotileMode::Bitmask4 ? "Bitmask4" : "Blob47"), "\n"
			"icon_tile = ", terrain.iconTile, "\n"
			"collision = ", (terrain.collisionType == U32_MAX ? 0u : terrain.collisionType), "\n"
			"auto_collision = ", (terrain.autoCollision ? 1u : 0u), "\n");

		Vector<std::pair<U8, U16>> sortedRules;
		sortedRules.Reserve(terrain.maskToTile.Size());
		for (const auto& [mask, tileIdx] : terrain.maskToTile) { sortedRules.Push({ mask, tileIdx }); }
		std::sort(sortedRules.begin(), sortedRules.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

		out.Append("rules = ");
		for (U64 i = 0; i < sortedRules.Size(); ++i)
		{
			if (i > 0) { out.Append(", "); }
			out.Append((U32)sortedRules[i].first, ":", (U32)sortedRules[i].second);
		}
		out.Push('\n');
	}

	return out;
}

bool TilesetManager::DeserializeFromString(StringView text, Tileset& outTileset)
{
	Tileset ts{};

	if (text.Size() >= 3 &&
		static_cast<unsigned char>(text[0]) == 0xEF &&
		static_cast<unsigned char>(text[1]) == 0xBB &&
		static_cast<unsigned char>(text[2]) == 0xBF)
	{
		text.RemovePrefix(3);
	}

	enum class Section { None, Tileset, TileCollision, Terrain };
	Section section = Section::None;
	bool sawHeader = false;

	U64 cursor = 0;
	while (cursor <= text.Size())
	{
		const U64 nl = text.Find('\n', cursor);
		const StringView raw = (nl == StringView::Npos) ? text.SubString(cursor) : text.SubString(cursor, nl - cursor);
		cursor = (nl == StringView::Npos) ? text.Size() + 1 : nl + 1;

		const StringView line = raw.Trim();
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			StringView secName = line.SubString(1, line.Size() - 2).Trim();
			switch (Hash(secName))
			{
			case "Tileset"_Hash:       { section = Section::Tileset; sawHeader = true; } break;
			case "TileCollision"_Hash: { section = Section::TileCollision; } break;
			case "Terrain"_Hash:
			{
				section = Section::Terrain;
				ts.terrains.Emplace();
			} break;
			default: { section = Section::None; } break;
			}
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos) { continue; }

		const StringView key = line.SubString(0, eq).Trim();
		const StringView val = line.SubString(eq + 1).Trim();

		if (section == Section::Tileset)
		{
			switch (Hash(key))
			{
			case "format_version"_Hash: { ParseU32Value(val, ts.formatVersion); } break;
			case "name"_Hash:           { ts.name = String(val); } break;
			case "texture"_Hash:        { ts.textureKey = String(val); } break;
			case "normal_texture"_Hash: { ts.normalTextureKey = String(val); } break;
			case "tile_width"_Hash:     { ParseU32Value(val, ts.tileWidth); } break;
			case "tile_height"_Hash:    { ParseU32Value(val, ts.tileHeight); } break;
			case "columns"_Hash:        { ParseU32Value(val, ts.columns); } break;
			case "rows"_Hash:           { ParseU32Value(val, ts.rows); } break;
			case "margin"_Hash:         { ParseU32Value(val, ts.margin); } break;
			case "spacing"_Hash:        { ParseU32Value(val, ts.spacing); } break;
			default: break;
			}
		}
		else if (section == Section::TileCollision)
		{
			U32 tileIdx = 0, colType = 0;
			if (ParseU32Value(key, tileIdx) && ParseU32Value(val, colType) && colType != 0)
			{
				ts.tileCollisions[static_cast<U16>(tileIdx)] = colType;
			}
		}
		else if (section == Section::Terrain && !ts.terrains.Empty())
		{
			TerrainRuleSet& terrain = ts.terrains.Back();
			switch (Hash(key))
			{
			case "name"_Hash: { terrain.name = String(val); } break;
			case "mode"_Hash:
			{
				terrain.mode = (val == "Bitmask4") ? AutotileMode::Bitmask4 : AutotileMode::Blob47;
			} break;
			case "icon_tile"_Hash:
			{
				U32 idx = 0;
				if (ParseU32Value(val, idx)) { terrain.iconTile = static_cast<U16>(idx); }
			} break;
			case "collision"_Hash:
			{
				U32 col = 0;
				if (ParseU32Value(val, col)) { terrain.collisionType = (col == 0) ? U32_MAX : col; }
			} break;
			case "auto_collision"_Hash:
			{
				U32 flag = 0;
				if (ParseU32Value(val, flag)) { terrain.autoCollision = (flag != 0); }
			} break;
			case "rules"_Hash:
			{
				U64 pos = 0;
				while (pos < val.Size())
				{
					U64 comma = val.Find(',', pos);
					StringView token = ((comma == StringView::Npos) ? val.SubString(pos) : val.SubString(pos, comma - pos)).Trim();
					pos = (comma == StringView::Npos) ? val.Size() : comma + 1;

					U64 colon = token.Find(':');
					if (colon == StringView::Npos) { continue; }

					U32 maskVal = 0, tileIdx = 0;
					if (ParseU32Value(token.SubString(0, colon), maskVal) &&
						ParseU32Value(token.SubString(colon + 1), tileIdx))
					{
						terrain.maskToTile[static_cast<U8>(maskVal & 0xFF)] = static_cast<U16>(tileIdx);
					}
				}
			} break;
			default: break;
			}
		}
	}

	if (!sawHeader) { return false; }

	if (!ts.textureKey.Empty())
	{
		String virt = ts.textureKey.StartsWith("assets://") ? ts.textureKey : ("assets://" + ts.textureKey);
		ts.textureId = AssetRegistry::GetIdFromPath(virt);
		if (ts.textureId != InvalidAssetId)
		{
			Resources::Load<Texture>(ts.textureId);
		}
	}

	if (!ts.normalTextureKey.Empty())
	{
		String virt = ts.normalTextureKey.StartsWith("assets://") ? ts.normalTextureKey : ("assets://" + ts.normalTextureKey);
		ts.normalTextureId = AssetRegistry::GetIdFromPath(virt);
		if (ts.normalTextureId != InvalidAssetId)
		{
			Resources::Load<Texture>(ts.normalTextureId);
		}
	}

	if (ts.columns == 0 || ts.rows == 0)
	{
		ts.RecomputeGridFromTexture();
	}

	outTileset = Move(ts);
	return true;
}

std::shared_ptr<Tileset> TilesetManager::Load(AssetId tilesetId)
{
	if (tilesetId == InvalidAssetId) { return nullptr; }

	if (auto* existing = tilesets.Get(tilesetId)) { return *existing; }

	String virtualPath = AssetRegistry::GetVirtualPath(tilesetId);
	if (virtualPath.Empty()) { return nullptr; }

	return Load(virtualPath);
}

std::shared_ptr<Tileset> TilesetManager::Load(StringView virtualPath)
{
	if (virtualPath.Empty()) { return nullptr; }

	AssetId id = AssetRegistry::GetIdFromPath(virtualPath);
	if (id == InvalidAssetId)
	{
		id = AssetRegistry::RegisterFile(virtualPath);
	}

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return nullptr;
	}

	std::shared_ptr<Tileset> ts = std::make_shared<Tileset>();
	bool ok = DeserializeFromString(StringView(data.buffer, data.dataSize), *ts);
	FileIO::FreeData(data);

	if (!ok)
	{
		Logger::Error("TilesetManager::Load: failed to parse '", virtualPath, "'");
		return nullptr;
	}

	ts->id = id;
	ts->assetKey = FileIO::ToAssetKey(virtualPath);
	if (id != InvalidAssetId)
	{
		tilesets[id] = ts;
	}
	return ts;
}

std::shared_ptr<Tileset> TilesetManager::Get(AssetId tilesetId)
{
	if (tilesetId == InvalidAssetId) { return nullptr; }

	if (auto* existing = tilesets.Get(tilesetId)) { return *existing; }

	return Load(tilesetId);
}

bool TilesetManager::Save(const Tileset& tileset, StringView virtualPath)
{
	if (virtualPath.Empty()) { return false; }

	Path resolved = FileIO::ResolvePath(virtualPath);
	if (resolved.Empty()) { return false; }

	if (resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	String serialized = SerializeToString(tileset);
	if (!FileIO::WriteFileSync(virtualPath, serialized.Data(), serialized.Size()))
	{
		Logger::Error("TilesetManager::Save: failed to write '", virtualPath, "'");
		return false;
	}

	AssetId id = AssetRegistry::RegisterFile(virtualPath);
	std::shared_ptr<Tileset> copy = std::make_shared<Tileset>(tileset);
	copy->id = id;
	copy->assetKey = FileIO::ToAssetKey(virtualPath);
	if (copy->normalTextureId != InvalidAssetId)
	{
		Resources::Load<Texture>(copy->normalTextureId);
	}
	if (id != InvalidAssetId)
	{
		tilesets[id] = copy;
	}
	return true;
}

void TilesetManager::RegisterInMemory(std::shared_ptr<Tileset> tileset)
{
	if (tileset && tileset->id != InvalidAssetId)
	{
		tilesets[tileset->id] = Move(tileset);
	}
}

Vector<std::shared_ptr<Tileset>> TilesetManager::GetAllLoaded()
{
	Vector<std::shared_ptr<Tileset>> out;
	out.Reserve(tilesets.Size());
	for (const auto& [id, ts] : tilesets)
	{
		out.Push(ts);
	}
	std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
		return a->name < b->name;
	});
	return out;
}

void TilesetManager::LoadAllProjectTilesets()
{
	Vector<AssetEntry> entries = AssetRegistry::GetAssetsByType(AssetType::Tileset);
	for (const AssetEntry& entry : entries)
	{
		Load(entry.virtualPath);
	}
}

void TilesetManager::Clear()
{
	tilesets.Clear();
}

