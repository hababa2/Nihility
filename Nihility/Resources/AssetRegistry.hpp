#pragma once

#include "Defines.hpp"
#include "Core/Color.hpp"
#include "Resources/AssetHash.hpp"

#include <shared_mutex>

enum class AssetType : U8
{
	Unknown = 0,
	Texture,
	Tilemap,
	Tileset,
	Scene,
	Audio,
	Shader,
	Font,
	Prefab,
	Animation,
	UILayout,
	Count
};

struct AssetTypeInfo
{
	const char* name = "Unknown";
	const char* badge = "FILE";
	const char* filterLabel = "All";
	const char* importBadge = "[File]";
	const char* defaultSubdir = "";
	const char* cookedExtension = "";
	Color accentColor{ 0.44f, 0.46f, 0.52f, 1.0f };
	bool showInFilterBar = false;
};

struct AssetEntry
{
	AssetId id = InvalidAssetId;
	AssetType type = AssetType::Unknown;
	String assetKey;
	String virtualPath;
	U64 fileSize = 0;
	U64 lastWriteTime = 0;
};

struct AssetRefreshDiff
{
	Vector<AssetId> added;
	Vector<AssetId> modified;
	Vector<AssetId> removed;

	bool HasChanges() const
	{
		return !added.Empty() || !modified.Empty() || !removed.Empty();
	}
};

class NH_API AssetRegistry
{
public:
	static U32 Rebuild();
	static void Clear();

	static AssetRefreshDiff Refresh();

	static AssetId RegisterFile(StringView virtualOrAbsolutePath);
	static void UnregisterFile(AssetId id);

	static bool Exists(AssetId id);
	static bool TryGet(AssetId id, AssetEntry& outEntry);
	static String GetAssetKey(AssetId id);
	static String GetVirtualPath(AssetId id);
	static AssetId GetIdFromPath(StringView path);

	static Vector<AssetEntry> GetAssetsByType(AssetType type);
	static U32 AssetCount();

	static AssetType ClassifyExtension(StringView extension);
	static const AssetTypeInfo& GetTypeInfo(AssetType type);
	static String CleanAssetKey(StringView virtualPath);

	static U64 Generation();

private:
	static Hashmap<AssetId, AssetEntry> ScanAssetsDirectory();

	static Hashmap<AssetId, AssetEntry> entries;
	static std::shared_mutex registryMutex;
	static std::atomic<U64> changeGeneration;
};