#include "AssetRegistry.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"

#include <algorithm>

Hashmap<AssetId, AssetEntry> AssetRegistry::entries{};
std::shared_mutex AssetRegistry::registryMutex;
std::atomic<U64> AssetRegistry::changeGeneration{ 0 };

static bool BuildEntryFromDisk(const Path& assetsRoot, const DirectoryEntry& dirEntry, AssetEntry& outEntry)
{
	if (!dirEntry.isRegularFile) { return false; }

	const Path& absPath = dirEntry.path;

	StringView filename = absPath.FilenameView();
	if (filename.Empty() || filename[0] == '.') { return false; }

	String ext(absPath.ExtensionView());
	ext.ToLower();
	if (ext == ".tmp") { return false; }

	AssetType type = AssetRegistry::ClassifyExtension(ext);
	if (type == AssetType::Unknown) { return false; }

	Path rel = FileSystem::Relative(absPath, assetsRoot);
	if (rel.Empty()) { return false; }

	String key = rel.Normalize().GenericString();
	AssetId id = HashAssetKey(key);

	outEntry.id = id;
	outEntry.type = type;
	outEntry.assetKey = Move(key);
	outEntry.virtualPath = "assets://" + outEntry.assetKey;
	outEntry.fileSize = dirEntry.fileSize;
	outEntry.lastWriteTime = dirEntry.lastWriteTime;
	return true;
}

String AssetRegistry::CleanAssetKey(StringView virtualPath)
{
	StringView key = virtualPath;
	if (key.StartsWith("assets://")) { key = key.SubString(9); }
	while (!key.Empty() && (key.Front() == '/' || key.Front() == '\\'))
	{
		key = key.SubString(1);
	}
	return Path(key).Normalize().GenericString();
}

AssetType AssetRegistry::ClassifyExtension(StringView extension)
{
	switch (HashCI(extension))
	{
	case ".jpg"_HashCI:
	case ".jpeg"_HashCI:
	case ".png"_HashCI:
	case ".bmp"_HashCI:
	case ".tga"_HashCI:
	case ".jfif"_HashCI:
	case ".tiff"_HashCI:
	case ".ktx"_HashCI:
	case ".ktx2"_HashCI:
	case ".pnm"_HashCI:
	case ".ppm"_HashCI:
	case ".pgm"_HashCI:
	case ".sbsar"_HashCI:
	case ".nhtex"_HashCI: return AssetType::Texture;

	case ".ogg"_HashCI:
	case ".opus"_HashCI:
	case ".wav"_HashCI:
	case ".flac"_HashCI:
	case ".mp3"_HashCI:
	case ".nhaud"_HashCI: return AssetType::Audio;

	case ".ttf"_HashCI:
	case ".otf"_HashCI:
	case ".nhfont"_HashCI: return AssetType::Font;

	case ".slang"_HashCI:
	case ".spv"_HashCI: return AssetType::Shader;

	case ".tilemap"_HashCI:
	case ".tmap"_HashCI: return AssetType::Tilemap;

	case ".nhtileset"_HashCI:
	case ".tileset"_HashCI: return AssetType::Tileset;

	case ".scene"_HashCI: return AssetType::Scene;

	case ".nhprefab"_HashCI:
	case ".prefab"_HashCI: return AssetType::Prefab;

	case ".nhanim"_HashCI:
	case ".anim"_HashCI: return AssetType::Animation;

	case ".nhui"_HashCI:
	case ".nhuib"_HashCI: return AssetType::UILayout;

	default: return AssetType::Unknown;
	}
}

const AssetTypeInfo& AssetRegistry::GetTypeInfo(AssetType type)
{
	static constexpr AssetTypeInfo kTable[] = {
		/* Unknown   */ { "Unknown",   "FILE", "All", "[File]", "",           "",           { 0.44f, 0.46f, 0.52f, 1.0f }, false },
		/* Texture   */ { "Texture",   "TEX",  "Tex", "[Tex]",  "textures",   ".nhtex",     { 0.24f, 0.56f, 0.86f, 1.0f }, true  },
		/* Tilemap   */ { "Tilemap",   "MAP",  "Map", "[Map]",  "tilemaps",   ".tilemap",   { 0.34f, 0.64f, 0.36f, 1.0f }, false },
		/* Tileset   */ { "Tileset",   "SET",  "Set", "[Set]",  "tilesets",   ".nhtileset", { 0.18f, 0.70f, 0.72f, 1.0f }, true  },
		/* Scene     */ { "Scene",     "SCN",  "Scn", "[Scn]",  "scenes",     ".scene",     { 0.24f, 0.72f, 0.44f, 1.0f }, true  },
		/* Audio     */ { "Audio",     "AUD",  "Aud", "[Aud]",  "audio",      ".nhaud",     { 0.64f, 0.36f, 0.86f, 1.0f }, true  },
		/* Shader    */ { "Shader",    "SHD",  "Shd", "[Shd]",  "shaders",    ".spv",       { 0.84f, 0.34f, 0.48f, 1.0f }, true  },
		/* Font      */ { "Font",      "FNT",  "Fnt", "[Font]", "fonts",      ".nhfont",    { 0.74f, 0.66f, 0.30f, 1.0f }, false },
		/* Prefab    */ { "Prefab",    "PFB",  "Pfb", "[Pfb]",  "prefabs",    ".nhprefab",  { 0.22f, 0.58f, 0.94f, 1.0f }, true  },
		/* Animation */ { "Animation", "ANM",  "Anm", "[Anm]",  "animations", ".nhanim",    { 0.90f, 0.54f, 0.22f, 1.0f }, true  },
		/* UILayout  */ { "UILayout",  "UI",   "UI",  "[UI]",   "ui",         ".nhuib",     { 0.42f, 0.74f, 0.86f, 1.0f }, true  },
	};
	static_assert(CountOf32(kTable) == static_cast<U32>(AssetType::Count), "AssetTypeInfo table out of sync with AssetType");

	const U32 idx = static_cast<U32>(type);
	return (idx < CountOf32(kTable)) ? kTable[idx] : kTable[0];
}

Hashmap<AssetId, AssetEntry> AssetRegistry::ScanAssetsDirectory()
{
	Hashmap<AssetId, AssetEntry> scanned;

	Path assetsRoot = FileIO::ResolvePath("assets://");
	if (assetsRoot.Empty() || !FileSystem::IsDirectory(assetsRoot)) { return scanned; }

	Vector<DirectoryEntry> allEntries = FileSystem::WalkDirectory(assetsRoot, true);
	for (const DirectoryEntry& dirEntry : allEntries)
	{
		if (!dirEntry.isRegularFile) { continue; }

		AssetEntry entry{};
		if (BuildEntryFromDisk(assetsRoot, dirEntry, entry))
		{
			if (AssetEntry* existing = scanned.Get(entry.id); existing && existing->assetKey != entry.assetKey)
			{
				Logger::Error("AssetRegistry: FNV-1a 32-bit hash collision! '", existing->assetKey, "' and '", entry.assetKey, "' both hash to ", entry.id);
			}
			else
			{
				scanned.Emplace(entry.id, Move(entry));
			}
		}
	}

	return scanned;
}

U32 AssetRegistry::Rebuild()
{
	Hashmap<AssetId, AssetEntry> scanned = ScanAssetsDirectory();
	U32 count = static_cast<U32>(scanned.Size());

	{
		std::unique_lock lock(registryMutex);
		entries = Move(scanned);
	}

	changeGeneration.fetch_add(1, std::memory_order_release);
	Logger::Trace("AssetRegistry: indexed ", count, " project assets.");
	return count;
}

void AssetRegistry::Clear()
{
	std::unique_lock lock(registryMutex);
	entries.Clear();
	changeGeneration.fetch_add(1, std::memory_order_release);
}

AssetRefreshDiff AssetRegistry::Refresh()
{
	Hashmap<AssetId, AssetEntry> scanned = ScanAssetsDirectory();
	AssetRefreshDiff diff{};

	std::unique_lock lock(registryMutex);

	for (const auto& [id, newEntry] : scanned)
	{
		const AssetEntry* existing = entries.Get(id);
		if (!existing)
		{
			diff.added.Push(id);
		}
		else if (existing->lastWriteTime != newEntry.lastWriteTime ||
			existing->fileSize != newEntry.fileSize)
		{
			diff.modified.Push(id);
		}
	}

	for (const auto& [id, oldEntry] : entries)
	{
		if (!scanned.Contains(id))
		{
			diff.removed.Push(id);
		}
	}

	if (diff.HasChanges())
	{
		changeGeneration.fetch_add(1, std::memory_order_release);
	}

	entries = Move(scanned);
	return diff;
}

AssetId AssetRegistry::RegisterFile(StringView virtualOrAbsolutePath)
{
	Path resolved = FileIO::ResolvePath(virtualOrAbsolutePath);
	Path assetsRoot = FileIO::ResolvePath("assets://");
	if (resolved.Empty() || assetsRoot.Empty()) { return InvalidAssetId; }

	Path rel = FileSystem::Relative(resolved, assetsRoot);
	if (rel.Empty()) { return InvalidAssetId; }
	String relStr = rel.Normalize().GenericString();
	if (relStr == ".." || relStr.StartsWith("../")) { return InvalidAssetId; }

	DirectoryEntry dirEntry{};
	if (!FileSystem::TryGetEntry(resolved, dirEntry)) { return InvalidAssetId; }

	AssetEntry entry{};
	if (!BuildEntryFromDisk(assetsRoot, dirEntry, entry)) { return InvalidAssetId; }

	AssetId id = entry.id;
	std::unique_lock lock(registryMutex);
	entries[id] = Move(entry);
	changeGeneration.fetch_add(1, std::memory_order_release);
	return id;
}

void AssetRegistry::UnregisterFile(AssetId id)
{
	std::unique_lock lock(registryMutex);
	entries.Remove(id);
	changeGeneration.fetch_add(1, std::memory_order_release);
}

bool AssetRegistry::Exists(AssetId id)
{
	if (id == InvalidAssetId) { return false; }
	std::shared_lock lock(registryMutex);
	return entries.Contains(id);
}

bool AssetRegistry::TryGet(AssetId id, AssetEntry& outEntry)
{
	if (id == InvalidAssetId) { return false; }
	std::shared_lock lock(registryMutex);
	const AssetEntry* found = entries.Get(id);
	if (!found) { return false; }
	outEntry = *found;
	return true;
}

String AssetRegistry::GetAssetKey(AssetId id)
{
	if (id == InvalidAssetId) { return {}; }
	std::shared_lock lock(registryMutex);
	const AssetEntry* found = entries.Get(id);
	return found ? found->assetKey : String{};
}

String AssetRegistry::GetVirtualPath(AssetId id)
{
	if (id == InvalidAssetId) { return {}; }
	std::shared_lock lock(registryMutex);
	const AssetEntry* found = entries.Get(id);
	return found ? found->virtualPath : String{};
}

AssetId AssetRegistry::GetIdFromPath(StringView path)
{
	String key = FileIO::ToAssetKey(path);
	if (key.Empty()) { return InvalidAssetId; }
	return HashAssetKey(key);
}

Vector<AssetEntry> AssetRegistry::GetAssetsByType(AssetType type)
{
	Vector<AssetEntry> result;

	{
		std::shared_lock lock(registryMutex);
		for (const auto& [id, entry] : entries)
		{
			if (entry.type == type)
			{
				result.Push(entry);
			}
		}
	}

	std::sort(result.begin(), result.end(), [](const AssetEntry& a, const AssetEntry& b) {
		return a.assetKey < b.assetKey;
	});

	return result;
}

U32 AssetRegistry::AssetCount()
{
	std::shared_lock lock(registryMutex);
	return static_cast<U32>(entries.Size());
}

U64 AssetRegistry::Generation()
{
	return changeGeneration.load(std::memory_order_acquire);
}