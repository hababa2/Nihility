#pragma once

#include "Defines.hpp"

#include "AssetHash.hpp"
#include "AssetRegistry.hpp"
#include "Texture.hpp"
#include "AudioClip.hpp"
#include "Font.hpp"
#include "Platform/Multithreading.hpp"
#include "Core/Logger.hpp"

#include <shared_mutex>

enum class AssetScope : U8
{
	Engine = 0,
	Project
};

template<typename T>
struct ResourcePool
{
	struct Entry
	{
		std::shared_ptr<T> resource;
		AssetScope scope = AssetScope::Project;
	};

private:
	using MapType = Hashmap<AssetId, Entry>;

	MapType cache;
	std::shared_mutex poolMutex;

	std::shared_ptr<T> Get(AssetId key)
	{
		std::shared_lock lock(poolMutex);
		Entry* entry = cache.Get(key);
		return entry ? entry->resource : nullptr;
	}

	std::shared_ptr<T> InsertOrGet(AssetId key, std::shared_ptr<T> value, AssetScope scope, bool& outInserted)
	{
		std::unique_lock lock(poolMutex);
		if (Entry* existing = cache.Get(key))
		{
			outInserted = false;
			return existing->resource;
		}
		Entry* inserted = cache.TryEmplace(key, Entry{ Move(value), scope });
		outInserted = true;
		return inserted->resource;
	}

	friend class Resources;
};

struct FileData;

enum class AudioImportMode : U8
{
	Auto = 0,
	ForcePCM = 1,
	ForceVorbis = 2
};

struct TextureImportOptions
{
	TextureUsage usage = TextureUsage::Color;
	FilterMode filterMode = FilterMode::Point;
	MipMapSampleMode mipMapSampleMode = MipMapSampleMode::Nearest;
	EdgeSampleMode edgeSampleMode = EdgeSampleMode::ClampToEdge;
	BorderColor borderColor = BorderColor::Clear;
	U32 compressionQuality = 4;
	bool generateMipmaps = true;
};

struct NormalMapGenOptions
{
	F32 strength = 2.5f;
	F32 softness = 0.45f;
	F32 colorWeight = 0.35f;
	F32 edgeBevel = 0.0f;
	bool invertHeight = false;
	U32 tileWidth = 0;
	U32 tileHeight = 0;
	U32 margin = 0;
	U32 spacing = 0;
};

struct AudioImportOptions
{
	AudioImportMode mode = AudioImportMode::Auto;
	F32 vorbisQuality = 0.5f;
};

struct FontImportOptions
{
	U8 glyphSize = 48;
	F32 pxRange = 4.0f;
};

struct AssetImportOptions
{
	String subFolder;
	TextureImportOptions texture{};
	AudioImportOptions audio{};
	FontImportOptions font{};
};

class NH_API Resources
{
public:
	template<typename T>
	static std::shared_ptr<T> Load(StringView virtualPath)
	{
		AssetId id = ResolveResourceId(virtualPath);
		if (id == InvalidAssetId) { return nullptr; }

		static ResourcePool<T>& pool = GetPool<T>();
		if (std::shared_ptr<T> res = pool.Get(id)) { return res; }

		AssetScope scope = virtualPath.StartsWith("engine://") ? AssetScope::Engine : AssetScope::Project;
		return FetchResource<T>(virtualPath, id, scope);
	}

	template<typename T>
	static std::shared_ptr<T> Load(AssetId id)
	{
		if (id == InvalidAssetId) { return nullptr; }

		static ResourcePool<T>& pool = GetPool<T>();
		if (std::shared_ptr<T> res = pool.Get(id)) { return res; }

		String virtualPath = AssetRegistry::GetVirtualPath(id);
		if (virtualPath.Empty())
		{
			Logger::Error("Resources::Load: AssetId 0x{:08X} not found in AssetRegistry.", id);
			return nullptr;
		}

		return FetchResource<T>(virtualPath, id, AssetScope::Project);
	}

	template<typename T>
	static std::shared_ptr<T> Get(AssetId id)
	{
		if (id == InvalidAssetId) { return nullptr; }
		static ResourcePool<T>& pool = GetPool<T>();
		return pool.Get(id);
	}

	static bool ImportAsset(const Path& sourcePath, StringView subFolder = {});
	static bool ImportAsset(const Path& sourcePath, const AssetImportOptions& options);
	static bool IsSupportedImportFile(const Path& sourcePath);

	static bool CookAndSaveTextureRGBA(const U8* rgbaPixels, U32 width, U32 height, const TextureImportOptions& options, StringView targetVirtualPath, AssetId* outAssetId = nullptr);
	static bool GeneratePixelArtNormalMap(AssetId sourceTextureId, const NormalMapGenOptions& options, StringView outputVirtualPath, AssetId* outAssetId = nullptr);

	static U32 GetTextureBindlessIndex(AssetId id);
	static U32 GetDefaultWhiteBindlessIndex();
	static void UnloadProjectAssets();
	static AssetId ResolveResourceId(StringView virtualPath);

private:
	static bool Initialize();
	static void Shutdown();

	static ResourcePool<Texture>& GetTexturePool();
	static ResourcePool<AudioClip>& GetAudioPool();
	static ResourcePool<Font>& GetFontPool();

	template<typename T>
	static ResourcePool<T>& GetPool()
	{
		if constexpr (IsSame<T, Texture>) { return GetTexturePool(); }
		else if constexpr (IsSame<T, AudioClip>) { return GetAudioPool(); }
		else if constexpr (IsSame<T, Font>) { return GetFontPool(); }
	}

	static void UploadTexture(FileData& data, void* userData);
	static void UploadAudio(FileData& data, void* userData);
	static void UploadFont(FileData& data, void* userData);
	static void UploadFileFinished(FileData& data, void* userData);

	template<typename T>
	static std::shared_ptr<T> FetchResource(StringView virtualPath, AssetId id, AssetScope scope);
	static std::shared_ptr<Texture> FetchTexture(StringView virtualPath, AssetId id, AssetScope scope);
	static std::shared_ptr<AudioClip> FetchAudioClip(StringView virtualPath, AssetId id, AssetScope scope);
	static std::shared_ptr<Font> FetchFont(StringView virtualPath, AssetId id, AssetScope scope);

	static std::shared_ptr<Texture> defaultWhiteTexture;
	static std::shared_ptr<Texture> missingTexture;

	friend struct RenderTarget;
	friend class Renderer;
	friend class Platform;
	friend class Nihility;
	friend class ProjectManager;

	STATIC_CLASS(Resources);
};

template<typename T>
inline std::shared_ptr<T> Resources::FetchResource(StringView virtualPath, AssetId id, AssetScope scope)
{
	if constexpr (IsSame<T, Texture>) { return FetchTexture(virtualPath, id, scope); }
	else if constexpr (IsSame<T, AudioClip>) { return FetchAudioClip(virtualPath, id, scope); }
	else if constexpr (IsSame<T, Font>) { return FetchFont(virtualPath, id, scope); }
	else { return nullptr; }
}