#include "Resources.hpp"

#include "Nihility.hpp"
#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/DataReader.hpp"
#include "Physics/Tilemap.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/VulkanInclude.hpp"

#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb/stb_image_resize2.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#include "bc7enc_rdo/bc7enc.h"
#include "libsndfile/sndfile.h"
#include "msdfgen/msdfgen.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace
{
	struct ImportJobContext
	{
		String targetVirtualPath;
		AssetImportOptions options;
	};

	String SanitizeSubFolder(StringView subFolder)
	{
		if (subFolder.Empty()) { return {}; }
		String s = Path(subFolder).Normalize().GenericString();
		while (!s.Empty() && s.Front() == '/') { s.Erase(0, 1); }
		while (!s.Empty() && s.Back() == '/') { s.Pop(); }
		if (s == "." || s.Contains("..")) { return {}; }
		return s;
	}

	String BuildTargetVirtualPath(StringView rootDir, StringView subFolder, StringView stem, StringView cookedExt)
	{
		String cleanSub = SanitizeSubFolder(subFolder);
		if (cleanSub.Empty())
		{
			return String(FORMAT, "assets://", rootDir, "/", stem, cookedExt);
		}
		return String(FORMAT, "assets://", rootDir, "/", cleanSub, "/", stem, cookedExt);
	}

	bool CopyCookedAssetToProject(const Path& sourcePath, StringView targetVirtualPath)
	{
		Path dest = FileIO::ResolvePath(targetVirtualPath);
		if (dest.Empty()) { return false; }

		if (dest.HasParentPath())
		{
			FileSystem::CreateDirectories(dest.ParentPath());
		}

		if (!FileSystem::Equivalent(sourcePath, dest))
		{
			if (!FileSystem::Copy(sourcePath, dest, true))
			{
				Logger::Error("Resources::ImportAsset: failed to copy '", sourcePath, "' -> '", dest, "'");
				return false;
			}
		}

		AssetRegistry::RegisterFile(targetVirtualPath);
		return true;
	}
}

std::shared_ptr<Texture> Resources::defaultWhiteTexture = nullptr;
std::shared_ptr<Texture> Resources::missingTexture = nullptr;

ResourcePool<Texture>& Resources::GetTexturePool()
{
	static ResourcePool<Texture> pool;
	return pool;
}

ResourcePool<AudioClip>& Resources::GetAudioPool()
{
	static ResourcePool<AudioClip> pool;
	return pool;
}

ResourcePool<Font>& Resources::GetFontPool()
{
	static ResourcePool<Font> pool;
	return pool;
}

bool Resources::Initialize()
{
	Logger::Trace("Initializing Resource System...");

	bc7enc_compress_block_init();

	defaultWhiteTexture = Resources::Load<Texture>("engine://textures/white.nhtex");
	missingTexture = Resources::Load<Texture>("engine://textures/missing_texture.nhtex");

	return true;
}

void Resources::Shutdown()
{
	Logger::Trace("Shutting Down Resource System...");

	defaultWhiteTexture.reset();
	missingTexture.reset();

	{
		ResourcePool<Texture>& texturePool = GetPool<Texture>();
		std::unique_lock lock(texturePool.poolMutex);
		for (auto& [id, entry] : texturePool.cache)
		{
			Renderer::DestroyTexture(*entry.resource);
		}
		texturePool.cache.Clear();
	}

	{
		ResourcePool<AudioClip>& audioPool = GetPool<AudioClip>();
		std::unique_lock lock(audioPool.poolMutex);
		for (auto& [id, entry] : audioPool.cache)
		{
			if (entry.resource->audioData)
			{
				Memory::Free(&entry.resource->audioData);
			}
		}
		audioPool.cache.Clear();
	}

	{
		ResourcePool<Font>& fontPool = GetPool<Font>();
		std::unique_lock lock(fontPool.poolMutex);
		fontPool.cache.Clear();
	}
}

void Resources::UnloadProjectAssets()
{
	Logger::Trace("Unloading Project Resources...");

	{
		ResourcePool<Texture>& texturePool = GetPool<Texture>();
		std::unique_lock lock(texturePool.poolMutex);

		texturePool.cache.RemoveIf([](const AssetId&, ResourcePool<Texture>::Entry& entry) {
			if (entry.scope == AssetScope::Project)
			{
				Renderer::DestroyTexture(*entry.resource);
				return true;
			}
			return false;
		});
	}

	{
		ResourcePool<AudioClip>& audioPool = GetPool<AudioClip>();
		std::unique_lock lock(audioPool.poolMutex);

		audioPool.cache.RemoveIf([](const AssetId&, ResourcePool<AudioClip>::Entry& entry) {
			if (entry.scope == AssetScope::Project)
			{
				if (entry.resource->audioData)
				{
					Memory::Free(&entry.resource->audioData);
				}
				return true;
			}
			return false;
		});
	}

	{
		ResourcePool<Font>& fontPool = GetPool<Font>();
		std::unique_lock lock(fontPool.poolMutex);

		fontPool.cache.RemoveIf([](const AssetId&, ResourcePool<Font>::Entry& entry) {
			return entry.scope == AssetScope::Project;
		});
	}
}

bool Resources::IsSupportedImportFile(const Path& sourcePath)
{
	if (!FileSystem::IsFile(sourcePath)) { return false; }

	StringView ext = sourcePath.ExtensionView();
	if (ext.Empty()) { return false; }

	switch (HashCI(ext))
	{
	case ".jpg"_HashCI:
	case ".jpeg"_HashCI:
	case ".png"_HashCI:
	case ".bmp"_HashCI:
	case ".tga"_HashCI:
	case ".jfif"_HashCI:
	case ".tiff"_HashCI:
	case ".pnm"_HashCI:
	case ".ppm"_HashCI:
	case ".pgm"_HashCI:
	case ".sbsar"_HashCI:
	case ".ogg"_HashCI:
	case ".opus"_HashCI:
	case ".wav"_HashCI:
	case ".flac"_HashCI:
	case ".mp3"_HashCI:
	case ".ttf"_HashCI:
	case ".otf"_HashCI:
	case ".nhtex"_HashCI:
	case ".nhaud"_HashCI:
	case ".nhfont"_HashCI:
	case ".tilemap"_HashCI:
	case ".nhtileset"_HashCI:
	case ".scene"_HashCI:
		return true;
	default:
		return false;
	}
}

bool Resources::ImportAsset(const Path& sourcePath, StringView subFolder)
{
	AssetImportOptions options{};
	options.subFolder = String(subFolder);
	return ImportAsset(sourcePath, options);
}

bool Resources::ImportAsset(const Path& sourcePath, const AssetImportOptions& options)
{
	if (!FileSystem::IsFile(sourcePath)) { return false; }

	StringView ext = sourcePath.ExtensionView();
	StringView stem = sourcePath.StemView();
	if (stem.Empty()) { return false; }

	switch (HashCI(ext))
	{
	case ".jpg"_HashCI:
	case ".jpeg"_HashCI:
	case ".png"_HashCI:
	case ".bmp"_HashCI:
	case ".tga"_HashCI:
	case ".jfif"_HashCI:
	case ".tiff"_HashCI:
	case ".pnm"_HashCI:
	case ".ppm"_HashCI:
	case ".pgm"_HashCI:
	case ".sbsar"_HashCI: {
		ImportJobContext* ctx = new ImportJobContext{
			BuildTargetVirtualPath("textures", options.subFolder, stem, ".nhtex"),
			options
		};
		if (!FileIO::ReadFileAsync(sourcePath.View(), UploadTexture, ctx))
		{
			delete ctx;
			return false;
		}
		return true;
	}

	case ".ogg"_HashCI:
	case ".opus"_HashCI:
	case ".wav"_HashCI:
	case ".flac"_HashCI:
	case ".mp3"_HashCI: {
		ImportJobContext* ctx = new ImportJobContext{
			BuildTargetVirtualPath("audio", options.subFolder, stem, ".nhaud"),
			options
		};
		if (!FileIO::ReadFileAsync(sourcePath.View(), UploadAudio, ctx))
		{
			delete ctx;
			return false;
		}
		return true;
	}

	case ".ttf"_HashCI:
	case ".otf"_HashCI: {
		ImportJobContext* ctx = new ImportJobContext{
			BuildTargetVirtualPath("fonts", options.subFolder, stem, ".nhfont"),
			options
		};
		if (!FileIO::ReadFileAsync(sourcePath.View(), UploadFont, ctx))
		{
			delete ctx;
			return false;
		}
		return true;
	}

	case ".nhtex"_HashCI:     return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("textures", options.subFolder, stem, ".nhtex"));
	case ".nhaud"_HashCI:     return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("audio", options.subFolder, stem, ".nhaud"));
	case ".nhfont"_HashCI:    return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("fonts", options.subFolder, stem, ".nhfont"));
	case ".tilemap"_HashCI:   return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("tilemaps", options.subFolder, stem, ".tilemap"));
	case ".nhtileset"_HashCI: return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("tilesets", options.subFolder, stem, ".nhtileset"));
	case ".scene"_HashCI:     return CopyCookedAssetToProject(sourcePath, BuildTargetVirtualPath("scenes", options.subFolder, stem, ".scene"));

	default:
		Logger::Warn("Resources::ImportAsset: unsupported extension '", ext, "'");
		return false;
	}
}

void ExtractAndPadBlock(const U8* rgbaPixels, U32 imgWidth, U32 imgHeight, U32 blockX, U32 blockY, U8 outBlock[64])
{
	for (U32 y = 0; y < 4; ++y)
	{
		for (U32 x = 0; x < 4; ++x)
		{
			U32 px = Math::Min(blockX + x, imgWidth - 1);
			U32 py = Math::Min(blockY + y, imgHeight - 1);

			U32 srcIdx = (py * imgWidth + px) * 4;
			U32 dstIdx = (y * 4 + x) * 4;

			outBlock[dstIdx + 0] = rgbaPixels[srcIdx + 0];
			outBlock[dstIdx + 1] = rgbaPixels[srcIdx + 1];
			outBlock[dstIdx + 2] = rgbaPixels[srcIdx + 2];
			outBlock[dstIdx + 3] = rgbaPixels[srcIdx + 3];
		}
	}
}

static bool BuildCookedTextureBuffer(const U8* rgbaPixels, U32 texWidth, U32 texHeight, const TextureImportOptions& texOpts, Vector<U8>& outFileBuffer)
{
	if (!rgbaPixels || texWidth == 0 || texHeight == 0) { return false; }

	const bool isLinear = (texOpts.usage == TextureUsage::NormalMap || texOpts.usage == TextureUsage::DataMask);

	bc7enc_compress_block_params blockParams;
	bc7enc_compress_block_params_init(&blockParams);
	blockParams.m_uber_level = Math::Min(texOpts.compressionQuality, 4u);
	if (isLinear)
	{
		bc7enc_compress_block_params_init_linear_weights(&blockParams);
	}

	U32 currentW = texWidth;
	U32 currentH = texHeight;
	const U8* currentPixels = rgbaPixels;
	U8* ownedPixels = nullptr;

	U32 mipCount = texOpts.generateMipmaps
		? Math::Min(14u, (U32)Math::FloorF(Math::Log2((F32)Math::Max(texWidth, texHeight))) + 1u)
		: 1u;
	Vector<MipLevel> mipChain;
	mipChain.Resize(mipCount);

	for (U32 mipLevel = 0; mipLevel < mipCount; ++mipLevel)
	{
		MipLevel mip;
		mip.width = Math::Max(1u, currentW);
		mip.height = Math::Max(1u, currentH);

		U32 blocksX = Math::Max(1u, (mip.width + 3) / 4);
		U32 blocksY = Math::Max(1u, (mip.height + 3) / 4);
		mip.compressedData.Resize(blocksX * blocksY * 16);

		U32 blockIndex = 0;
		for (U32 by = 0; by < mip.height; by += 4)
		{
			for (U32 bx = 0; bx < mip.width; bx += 4)
			{
				U8 paddedBlock[64];
				ExtractAndPadBlock(currentPixels, mip.width, mip.height, bx, by, paddedBlock);
				bc7enc_compress_block(&mip.compressedData[blockIndex * 16], paddedBlock, &blockParams);
				++blockIndex;
			}
		}

		mipChain[mipLevel] = Move(mip);

		if (mipLevel + 1 >= mipCount || (currentW == 1 && currentH == 1)) { break; }

		U32 nextW = Math::Max(1u, currentW / 2);
		U32 nextH = Math::Max(1u, currentH / 2);
		U8* nextPixels = nullptr;
		Memory::Allocate(&nextPixels, nextW * nextH * 4);

		if (isLinear)
		{
			stbir_resize_uint8_linear(currentPixels, currentW, currentH, 0,
				nextPixels, nextW, nextH, 0, STBIR_RGBA);
		}
		else
		{
			stbir_resize_uint8_srgb(currentPixels, currentW, currentH, 0,
				nextPixels, nextW, nextH, 0, STBIR_RGBA);
		}

		if (ownedPixels) { Memory::Free(&ownedPixels); }
		ownedPixels = nextPixels;
		currentPixels = nextPixels;
		currentW = nextW;
		currentH = nextH;
	}

	if (ownedPixels) { Memory::Free(&ownedPixels); }

	TextureFileHeader header{};
	header.width = texWidth;
	header.height = texHeight;
	header.format = isLinear ? VK_FORMAT_BC7_UNORM_BLOCK : VK_FORMAT_BC7_SRGB_BLOCK;
	header.mipCount = (U32)mipChain.Size();
	header.filterMode = (U32)texOpts.filterMode;
	header.mipMapSampleMode = (U32)texOpts.mipMapSampleMode;
	header.edgeSampleMode = (U32)texOpts.edgeSampleMode;
	header.borderColor = (U32)texOpts.borderColor;
	header.usage = (U8)texOpts.usage;

	U64 currentFileOffset = sizeof(TextureFileHeader);
	for (I32 i = (I32)header.mipCount - 1; i >= 0; --i)
	{
		header.mipOffsets[i] = currentFileOffset;
		header.mipSizes[i] = mipChain[i].compressedData.Size();
		currentFileOffset += header.mipSizes[i];
	}

	header.totalSize = (U32)currentFileOffset;

	outFileBuffer.Resize(header.totalSize);
	U8* writePtr = outFileBuffer.Data();
	std::memcpy(writePtr, &header, sizeof(TextureFileHeader));
	writePtr += sizeof(TextureFileHeader);

	for (I32 i = (I32)header.mipCount - 1; i >= 0; --i)
	{
		std::memcpy(writePtr, mipChain[i].compressedData.Data(), mipChain[i].compressedData.Size());
		writePtr += mipChain[i].compressedData.Size();
	}

	return true;
}

bool Resources::CookAndSaveTextureRGBA(const U8* rgbaPixels, U32 width, U32 height, const TextureImportOptions& options, StringView targetVirtualPath, AssetId* outAssetId)
{
	if (!rgbaPixels || width == 0 || height == 0 || targetVirtualPath.Empty()) { return false; }

	Vector<U8> cookedFile;
	if (!BuildCookedTextureBuffer(rgbaPixels, width, height, options, cookedFile))
	{
		return false;
	}

	Path resolved = FileIO::ResolvePath(targetVirtualPath);
	if (resolved.Empty()) { return false; }
	if (resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	if (!FileIO::WriteFileSync(targetVirtualPath, cookedFile.Data(), cookedFile.Size()))
	{
		Logger::Error("Resources::CookAndSaveTextureRGBA: failed to write '", targetVirtualPath, "'");
		return false;
	}

	AssetId id = AssetRegistry::RegisterFile(targetVirtualPath);
	if (id == InvalidAssetId) { return false; }

	std::shared_ptr<Texture> oldTex;
	{
		ResourcePool<Texture>& texPool = GetPool<Texture>();
		std::unique_lock lock(texPool.poolMutex);
		if (auto* entry = texPool.cache.Get(id); entry && entry->scope == AssetScope::Project)
		{
			oldTex = entry->resource;
			texPool.cache.Remove(id);
		}
	}
	if (oldTex)
	{
		Renderer::Stop();
		Renderer::DestroyTexture(*oldTex);
	}

	Resources::Load<Texture>(id);

	if (outAssetId) { *outAssetId = id; }
	return true;
}

bool Resources::GeneratePixelArtNormalMap(AssetId sourceTextureId, const NormalMapGenOptions& options, StringView outputVirtualPath, AssetId* outAssetId)
{
	if (sourceTextureId == InvalidAssetId || outputVirtualPath.Empty()) { return false; }

	std::shared_ptr<Texture> srcTex = Resources::Load<Texture>(sourceTextureId);
	if (!srcTex || srcTex->Width() == 0 || srcTex->Height() == 0)
	{
		Logger::Error("Resources::GeneratePixelArtNormalMap: source texture could not be loaded.");
		return false;
	}

	Vector<Vector4> linearPixels;
	if (!Renderer::ReadTextureLinearRGBA(srcTex, linearPixels))
	{
		Logger::Error("Resources::GeneratePixelArtNormalMap: GPU texture readback failed.");
		return false;
	}

	const U32 texW = srcTex->Width();
	const U32 texH = srcTex->Height();
	Vector<U8> normalRGBA((U64)texW * (U64)texH * 4u, 0u);

	for (U64 i = 0; i < (U64)texW * (U64)texH; ++i)
	{
		normalRGBA[i * 4 + 0] = 128;
		normalRGBA[i * 4 + 1] = 128;
		normalRGBA[i * 4 + 2] = 255;
		normalRGBA[i * 4 + 3] = 0;
	}

	auto ToPerceptual = [](F32 linear) -> F32
	{
		return std::pow(Math::Clamp(linear, 0.0f, 1.0f), 1.0f / 2.2f);
	};

	auto ProcessRegion = [&](U32 rx0, U32 ry0, U32 rw, U32 rh)
	{
		if (rw == 0 || rh == 0 || rx0 >= texW || ry0 >= texH) { return; }
		const U32 clampedW = Math::Min(rw, texW - rx0);
		const U32 clampedH = Math::Min(rh, texH - ry0);
		const U32 count = clampedW * clampedH;

		Vector<F32> percLums(count, 0.0f);
		Vector<Vector3> percCols(count, Vector3(0.0f));
		Vector<F32> warmths(count, 0.0f);
		Vector<F32> alphas(count, 0.0f);

		F32 minLum = 1.0f;
		F32 maxLum = 0.0f;
		F32 sumWarmth = 0.0f;
		U32 opaqueCount = 0;

		Vector<F32> opaqueLums;
		opaqueLums.Reserve(count);

		for (U32 ly = 0; ly < clampedH; ++ly)
		{
			for (U32 lx = 0; lx < clampedW; ++lx)
			{
				const U32 li = ly * clampedW + lx;
				const Vector4& p = linearPixels[(U64)(ry0 + ly) * texW + (rx0 + lx)];
				const F32 a = Math::Clamp(p.w, 0.0f, 1.0f);
				alphas[li] = a;

				const F32 sr = ToPerceptual(p.x);
				const F32 sg = ToPerceptual(p.y);
				const F32 sb = ToPerceptual(p.z);
				percCols[li] = { sr, sg, sb };

				const F32 linLum = 0.2126f * p.x + 0.7152f * p.y + 0.0722f * p.z;
				const F32 pLum = ToPerceptual(linLum);
				percLums[li] = pLum;

				const F32 w = (sr + 0.55f * sg) - 1.15f * sb;
				warmths[li] = w;

				if (a > 0.1f)
				{
					minLum = Math::Min(minLum, pLum);
					maxLum = Math::Max(maxLum, pLum);
					sumWarmth += w;
					opaqueLums.Push(pLum);
					++opaqueCount;
				}
			}
		}

		if (opaqueCount == 0) { return; }

		const F32 meanWarmth = sumWarmth / (F32)opaqueCount;

		std::sort(opaqueLums.begin(), opaqueLums.end());
		const F32 lowThresh = opaqueLums[(U64)(opaqueLums.Size() * 0.25f)];
		const F32 highThresh = opaqueLums[Math::Min(opaqueLums.Size() - 1, (U64)(opaqueLums.Size() * 0.75f))];

		Vector3 shadowCol(0.0f);
		Vector3 highlightCol(0.0f);
		U32 shadowCount = 0;
		U32 highlightCount = 0;

		for (U32 li = 0; li < count; ++li)
		{
			if (alphas[li] <= 0.1f) { continue; }
			if (percLums[li] <= lowThresh) { shadowCol += percCols[li]; ++shadowCount; }
			if (percLums[li] >= highThresh) { highlightCol += percCols[li]; ++highlightCount; }
		}
		if (shadowCount > 0) { shadowCol /= (F32)shadowCount; }
		if (highlightCount > 0) { highlightCol /= (F32)highlightCount; }

		const Vector3 rampVec = highlightCol - shadowCol;
		const F32 rampLenSq = Math::Dot(rampVec, rampVec);

		const F32 lumSpan = maxLum - minLum;
		const F32 lumRange = Math::Max(lumSpan, 0.06f);
		const F32 contrastScale = Math::Clamp(lumSpan / 0.10f, 0.0f, 1.0f);
		const F32 colorWeight = Math::Clamp(options.colorWeight, 0.0f, 1.0f);
		const F32 edgeBevel = Math::Clamp(options.edgeBevel, 0.0f, 1.0f);

		Vector<F32> heightFine(count, 0.0f);
		for (U32 ly = 0; ly < clampedH; ++ly)
		{
			for (U32 lx = 0; lx < clampedW; ++lx)
			{
				const U32 li = ly * clampedW + lx;
				if (alphas[li] <= 0.1f)
				{
					heightFine[li] = 0.0f;
					continue;
				}

				const F32 hLum = Math::Clamp((percLums[li] - minLum) / lumRange, 0.0f, 1.0f);

				F32 hRamp = hLum;
				if (rampLenSq > 1e-4f)
				{
					hRamp = Math::Clamp(Math::Dot(percCols[li] - shadowCol, rampVec) / rampLenSq, 0.0f, 1.0f);
				}

				const F32 hWarm = Math::Clamp(0.5f + (warmths[li] - meanWarmth) * 0.65f, 0.0f, 1.0f);
				const F32 hColor = 0.72f * hRamp + 0.28f * hWarm;

				F32 h = Math::Mix(hLum, hColor, colorWeight);
				h = Math::Mix(0.5f, h, contrastScale);

				if (options.invertHeight)
				{
					h = 1.0f - h;
				}

				if (edgeBevel > 0.001f && clampedW >= 4 && clampedH >= 4)
				{
					const U32 distX = Math::Min(lx, clampedW - 1 - lx);
					const U32 distY = Math::Min(ly, clampedH - 1 - ly);
					const U32 borderDist = Math::Min(distX, distY);
					if (borderDist == 0) { h *= (1.0f - 0.55f * edgeBevel); }
					else if (borderDist == 1) { h *= (1.0f - 0.20f * edgeBevel); }
				}

				heightFine[li] = h * alphas[li];
			}
		}

		Vector<F32> heightSmooth = heightFine;
		Vector<F32> heightTemp(count, 0.0f);

		auto BlurHeightPass = [&](const Vector<F32>& src, Vector<F32>& dst)
		{
			for (U32 ly = 0; ly < clampedH; ++ly)
			{
				for (U32 lx = 0; lx < clampedW; ++lx)
				{
					const U32 lxL = (lx > 0) ? (lx - 1) : 0;
					const U32 lxR = (lx + 1 < clampedW) ? (lx + 1) : (clampedW - 1);
					heightTemp[ly * clampedW + lx] =
						(src[ly * clampedW + lxL] + 2.0f * src[ly * clampedW + lx] + src[ly * clampedW + lxR]) * 0.25f;
				}
			}

			for (U32 ly = 0; ly < clampedH; ++ly)
			{
				const U32 lyU = (ly > 0) ? (ly - 1) : 0;
				const U32 lyD = (ly + 1 < clampedH) ? (ly + 1) : (clampedH - 1);
				for (U32 lx = 0; lx < clampedW; ++lx)
				{
					dst[ly * clampedW + lx] =
						(heightTemp[lyU * clampedW + lx] + 2.0f * heightTemp[ly * clampedW + lx] + heightTemp[lyD * clampedW + lx]) * 0.25f;
				}
			}
		};

		BlurHeightPass(heightFine, heightSmooth);
		Vector<F32> heightSmooth2(count, 0.0f);
		BlurHeightPass(heightSmooth, heightSmooth2);

		auto SampleH = [&](const Vector<F32>& buf, I32 x, I32 y) -> F32
		{
			x = Math::Clamp(x, 0, (I32)clampedW - 1);
			y = Math::Clamp(y, 0, (I32)clampedH - 1);
			return buf[(U32)y * clampedW + (U32)x];
		};

		auto ScharrGrad = [&](const Vector<F32>& buf, I32 x, I32 y, F32& outGx, F32& outGy)
		{
			const F32 tl = SampleH(buf, x - 1, y - 1);
			const F32 t  = SampleH(buf, x,     y - 1);
			const F32 tr = SampleH(buf, x + 1, y - 1);
			const F32 l  = SampleH(buf, x - 1, y    );
			const F32 r  = SampleH(buf, x + 1, y    );
			const F32 bl = SampleH(buf, x - 1, y + 1);
			const F32 b  = SampleH(buf, x,     y + 1);
			const F32 br = SampleH(buf, x + 1, y + 1);

			outGx = ((3.0f * tr + 10.0f * r + 3.0f * br) - (3.0f * tl + 10.0f * l + 3.0f * bl)) / 32.0f;
			outGy = ((3.0f * bl + 10.0f * b + 3.0f * br) - (3.0f * tl + 10.0f * t + 3.0f * tr)) / 32.0f;
		};

		const F32 strength = Math::Clamp(options.strength, 0.1f, 12.0f);
		const F32 softness = Math::Clamp(options.softness, 0.0f, 1.0f);

		for (U32 ly = 0; ly < clampedH; ++ly)
		{
			for (U32 lx = 0; lx < clampedW; ++lx)
			{
				const U32 li = ly * clampedW + lx;
				const U64 dstIdx = ((U64)(ry0 + ly) * texW + (rx0 + lx)) * 4u;

				if (alphas[li] <= 0.01f)
				{
					normalRGBA[dstIdx + 0] = 128;
					normalRGBA[dstIdx + 1] = 128;
					normalRGBA[dstIdx + 2] = 255;
					normalRGBA[dstIdx + 3] = 0;
					continue;
				}

				F32 gxFine = 0.0f, gyFine = 0.0f;
				F32 gxSmooth = 0.0f, gySmooth = 0.0f;
				ScharrGrad(heightFine, (I32)lx, (I32)ly, gxFine, gyFine);
				ScharrGrad(heightSmooth2, (I32)lx, (I32)ly, gxSmooth, gySmooth);

				const F32 gx = Math::Mix(gxFine, gxSmooth * 1.6f, softness);
				const F32 gy = Math::Mix(gyFine, gySmooth * 1.6f, softness);

				Vector3 n = Math::Normalize(Vector3(-gx * strength, gy * strength, 1.0f));

				normalRGBA[dstIdx + 0] = static_cast<U8>(Math::Clamp(Math::Round((n.x * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
				normalRGBA[dstIdx + 1] = static_cast<U8>(Math::Clamp(Math::Round((n.y * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
				normalRGBA[dstIdx + 2] = static_cast<U8>(Math::Clamp(Math::Round((n.z * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
				normalRGBA[dstIdx + 3] = static_cast<U8>(Math::Clamp(Math::Round(alphas[li] * 255.0f), 0.0f, 255.0f));
			}
		}
	};

	if (options.tileWidth > 0 && options.tileHeight > 0)
	{
		const U32 stepX = options.tileWidth + options.spacing;
		const U32 stepY = options.tileHeight + options.spacing;
		for (U32 py = options.margin; py + options.tileHeight <= texH; py += stepY)
		{
			for (U32 px = options.margin; px + options.tileWidth <= texW; px += stepX)
			{
				ProcessRegion(px, py, options.tileWidth, options.tileHeight);
			}
		}
	}
	else
	{
		ProcessRegion(0, 0, texW, texH);
	}

	TextureImportOptions normalOpts{};
	normalOpts.usage = TextureUsage::NormalMap;
	normalOpts.filterMode = srcTex->GetSampler().filterMode;
	normalOpts.mipMapSampleMode = srcTex->GetSampler().mipMapSampleMode;
	normalOpts.edgeSampleMode = srcTex->GetSampler().edgeSampleMode;
	normalOpts.borderColor = srcTex->GetSampler().borderColor;
	normalOpts.compressionQuality = 4;
	normalOpts.generateMipmaps = true;

	return CookAndSaveTextureRGBA(normalRGBA.Data(), texW, texH, normalOpts, outputVirtualPath, outAssetId);
}

void Resources::UploadTexture(FileData& data, void* userData)
{
	ImportJobContext* ctx = static_cast<ImportJobContext*>(userData);
	const TextureImportOptions& texOpts = ctx->options.texture;

	if (data.dataSize)
	{
		I32 texWidth, texHeight;
		U8* textureData = stbi_load_from_memory((U8*)data.buffer, (I32)data.dataSize, &texWidth, &texHeight, nullptr, STBI_rgb_alpha);

		if (!textureData)
		{
			Logger::Error("Failed To Load Texture Data!");
			stbi_image_free(textureData);
			delete ctx;
			FileIO::FreeData(data);
			return;
		}

		Vector<U8> cookedFile;
		const bool built = BuildCookedTextureBuffer(textureData, (U32)texWidth, (U32)texHeight, texOpts, cookedFile);
		stbi_image_free(textureData);

		if (built && !cookedFile.Empty())
		{
			String* targetPath = new String(ctx->targetVirtualPath);
			if (!FileIO::WriteFileAsync(*targetPath, cookedFile.Data(), cookedFile.Size(), 0, UploadFileFinished, targetPath))
			{
				delete targetPath;
			}
		}
	}
	else { Logger::Error("Failed To Read File: ", ctx->targetVirtualPath, '!'); }

	delete ctx;
	FileIO::FreeData(data);
}

struct EncodeBufferState
{
	U8* buffer;
	I64 capacity;
	I64 currentPosition;
	I64 maxSizeUsed;
};

static I64 EncodeGetFileLen(void* userData)
{
	EncodeBufferState* state = static_cast<EncodeBufferState*>(userData);
	return state->maxSizeUsed;
}

static I64 EncodeSeek(I64 offset, I32 whence, void* userData)
{
	EncodeBufferState* state = static_cast<EncodeBufferState*>(userData);
	switch (whence)
	{
	case SEEK_SET: { state->currentPosition = offset; } break;
	case SEEK_CUR: { state->currentPosition += offset; } break;
	case SEEK_END: { state->currentPosition = state->maxSizeUsed + offset; } break;
	}

	if (state->currentPosition < 0) { state->currentPosition = 0; }
	if (state->currentPosition > state->capacity) { state->currentPosition = state->capacity; }

	return state->currentPosition;
}

static I64 EncodeRead(void* ptr, I64 count, void* userData)
{
	return 0;
}

static I64 EncodeWrite(const void* ptr, I64 count, void* userData)
{
	EncodeBufferState* state = static_cast<EncodeBufferState*>(userData);

	if (state->currentPosition + count > state->capacity)
	{
		count = state->capacity - state->currentPosition;
	}

	if (count > 0)
	{
		std::memcpy(state->buffer + state->currentPosition, ptr, count);
		state->currentPosition += count;

		if (state->currentPosition > state->maxSizeUsed)
		{
			state->maxSizeUsed = state->currentPosition;
		}
	}
	return count;
}

static I64 EncodeTell(void* userData)
{
	EncodeBufferState* state = static_cast<EncodeBufferState*>(userData);
	return state->currentPosition;
}

struct MemoryIOState
{
	const U8* data;
	I64 size;
	I64 position;
};

static I64 MemGetFileLen(void* userData)
{
	MemoryIOState* state = static_cast<MemoryIOState*>(userData);
	return state->size;
}

static I64 MemSeek(I64 offset, I32 whence, void* userData)
{
	MemoryIOState* state = static_cast<MemoryIOState*>(userData);
	switch (whence)
	{
	case SEEK_SET: { state->position = offset; } break;
	case SEEK_CUR: { state->position += offset; } break;
	case SEEK_END: { state->position = state->size + offset; } break;
	}

	if (state->position < 0) { state->position = 0; }
	if (state->position > state->size) { state->position = state->size; }

	return state->position;
}

static I64 MemRead(void* ptr, I64 count, void* userData)
{
	MemoryIOState* state = static_cast<MemoryIOState*>(userData);

	I64 available = state->size - state->position;
	I64 toRead = (count < available) ? count : available;

	if (toRead > 0)
	{
		std::memcpy(ptr, state->data + state->position, toRead);
		state->position += toRead;
	}
	return toRead;
}

static I64 MemWrite(const void* ptr, I64 count, void* userData)
{
	return 0;
}

static I64 MemTell(void* userData)
{
	MemoryIOState* state = static_cast<MemoryIOState*>(userData);
	return state->position;
}

void Resources::UploadAudio(FileData& data, void* userData)
{
	ImportJobContext* ctx = static_cast<ImportJobContext*>(userData);
	const AudioImportOptions& audioOpts = ctx->options.audio;

	if (data.dataSize)
	{
		MemoryIOState memoryState{};
		memoryState.data = (U8*)data.buffer;
		memoryState.size = data.dataSize;
		memoryState.position = 0;

		SF_VIRTUAL_IO virtualIO{};
		virtualIO.get_filelen = MemGetFileLen;
		virtualIO.seek = MemSeek;
		virtualIO.read = MemRead;
		virtualIO.write = MemWrite;
		virtualIO.tell = MemTell;

		SF_INFO sourceInfo{};
		SNDFILE* sourceFile = sf_open_virtual(&virtualIO, SFM_READ, &sourceInfo, &memoryState);

		if (!sourceFile)
		{
			Logger::Error("Failed To Decode Audio File For Upload!");
			delete ctx;
			FileIO::FreeData(data);
			return;
		}

		const bool useVorbis = (audioOpts.mode == AudioImportMode::ForceVorbis) ||
			(audioOpts.mode == AudioImportMode::Auto && data.dataSize > Megabytes(2));

		if (useVorbis)
		{
			U64 worstCaseSize = (sourceInfo.frames * sourceInfo.channels * sizeof(F32)) + Megabytes(1);

			EncodeBufferState encodeState{};
			encodeState.capacity = worstCaseSize;
			Memory::Allocate(&encodeState.buffer, worstCaseSize);

			SF_VIRTUAL_IO virtualIO{};
			virtualIO.get_filelen = EncodeGetFileLen;
			virtualIO.seek = EncodeSeek;
			virtualIO.read = EncodeRead;
			virtualIO.write = EncodeWrite;
			virtualIO.tell = EncodeTell;

			SF_INFO vorbisInfo = sourceInfo;
			vorbisInfo.format = SF_FORMAT_OGG | SF_FORMAT_VORBIS;

			SNDFILE* vorbisOut = sf_open_virtual(&virtualIO, SFM_WRITE, &vorbisInfo, &encodeState);

			F64 quality = Math::Clamp((F64)audioOpts.vorbisQuality, 0.1, 1.0);
			sf_command(vorbisOut, SFC_SET_VBR_ENCODING_QUALITY, &quality, sizeof(quality));

			constexpr U64 ChunkSize = 4096;
			F32 pcmBuffer[ChunkSize];
			I64 readFrames = 0;

			while ((readFrames = sf_readf_float(sourceFile, pcmBuffer, ChunkSize / sourceInfo.channels)) > 0)
			{
				sf_writef_float(vorbisOut, pcmBuffer, readFrames);
			}

			sf_close(vorbisOut);

			AudioFileHeader header{};
			header.format = AudioFormatType::Vorbis;
			header.channelCount = sourceInfo.channels;
			header.sampleRate = sourceInfo.samplerate;
			header.dataSize = encodeState.maxSizeUsed;

			U64 totalFileSize = sizeof(AudioFileHeader) + header.dataSize;
			U8* outBuffer = nullptr;
			Memory::Allocate(&outBuffer, totalFileSize);

			memcpy(outBuffer, &header, sizeof(AudioFileHeader));
			memcpy(outBuffer + sizeof(AudioFileHeader), encodeState.buffer, header.dataSize);

			String* targetPath = new String(ctx->targetVirtualPath);
			if (!FileIO::WriteFileAsync(*targetPath, outBuffer, totalFileSize, 0, UploadFileFinished, targetPath))
			{
				delete targetPath;
			}

			Memory::Free(&outBuffer);
			Memory::Free(&encodeState.buffer);
		}
		else
		{
			AudioFileHeader header{};
			header.format = AudioFormatType::PCM;
			header.channelCount = sourceInfo.channels;
			header.sampleRate = sourceInfo.samplerate;
			header.frameCount = sourceInfo.frames;
			header.dataSize = header.frameCount * header.channelCount * sizeof(F32);

			U64 totalFileSize = sizeof(AudioFileHeader) + header.dataSize;
			U8* outBuffer = nullptr;
			Memory::Allocate(&outBuffer, totalFileSize);

			U8* writePtr = outBuffer;
			memcpy(writePtr, &header, sizeof(AudioFileHeader));
			writePtr += sizeof(AudioFileHeader);

			sf_readf_float(sourceFile, reinterpret_cast<F32*>(writePtr), header.frameCount);

			String* targetPath = new String(ctx->targetVirtualPath);
			if (!FileIO::WriteFileAsync(*targetPath, outBuffer, totalFileSize, 0, UploadFileFinished, targetPath))
			{
				delete targetPath;
			}

			Memory::Free(&outBuffer);
		}

		sf_close(sourceFile);
	}
	else { Logger::Error("Failed To Read File: ", ctx->targetVirtualPath, '!'); }

	delete ctx;
	FileIO::FreeData(data);
}

void Resources::UploadFont(FileData& data, void* userData)
{
	using namespace msdfgen;

	ImportJobContext* ctx = static_cast<ImportJobContext*>(userData);
	const FontImportOptions& fontOpts = ctx->options.font;

	if (data.dataSize)
	{
		Range pxRange(Math::Clamp((F64)fontOpts.pxRange, 2.0, 12.0));
		MSDFGeneratorConfig generatorConfig;
		generatorConfig.overlapSupport = true;
		generatorConfig.errorCorrection.mode = ErrorCorrectionConfig::EDGE_PRIORITY;
		generatorConfig.errorCorrection.distanceCheckMode = ErrorCorrectionConfig::CHECK_DISTANCE_AT_EDGE;

		U8 glyphSize = Math::Clamp(fontOpts.glyphSize, (U8)24, (U8)96);
		U8 padding = 1;

		Font font{};
		font.name = ctx->targetVirtualPath;

		U8* fontData = (U8*)data.buffer;

		stbtt_fontinfo info{};

		stbtt_InitFont(&info, fontData, stbtt_GetFontOffsetForIndex(fontData, 0));

		U32 rowWidth = (glyphSize + padding) * 8 + padding;
		U32 columnHeight = (glyphSize + padding) * 12 + padding;

		font.LoadData(&info, glyphSize);

		F32* atlas = nullptr;
		Memory::Allocate(&atlas, rowWidth * columnHeight * 4);
		memset(atlas, 0, rowWidth * columnHeight * 4 * sizeof(F32));

		Hashmap<I32, C> glyphToCodepoint(128);

		U32 glyphRowSize = rowWidth * (glyphSize + padding) * 4;
		U32 x = padding * 4;
		U32 y = rowWidth * padding * 4;

		for (U32 i = 0; i < 96; ++i)
		{
			C codepoint = static_cast<C>(i + 32);
			Shape shape = font.LoadGlyph(&info, codepoint, nullptr, glyphToCodepoint);
			shape.normalize();
			shape.inverseYAxis = true;

			SDFTransformation transformation(Projection(1.0, msdfgen::Vector2(font.glyphs[i].x, font.glyphs[i].y)), pxRange);

			edgeColoringSimple(shape, 3.0);

			Bitmap<F32, 4> mtsdf(glyphSize, glyphSize);

			generateMTSDF(mtsdf, shape, transformation, generatorConfig);

			U32 start = x + y;

			for (I32 j = 0; j < glyphSize; ++j)
			{
				memcpy(atlas + start + j * rowWidth * 4, mtsdf + j * glyphSize * 4, glyphSize * 4 * sizeof(F32));
			}

			x += (glyphSize + padding) * 4;
			if (x == rowWidth * 4) { x = padding * 4; y += glyphRowSize; }
		}

		font.CreateKerning(&info, glyphToCodepoint);

		U64 textureSize = rowWidth * columnHeight * 4 * sizeof(F32);
		U64 totalFileSize = sizeof(FontFileHeader) + textureSize + sizeof(Glyph) * 96;
		U8* outBuffer = nullptr;
		Memory::Allocate(&outBuffer, totalFileSize);

		FontFileHeader header{};
		header.scale = font.scale;
		header.glyphSize = font.glyphSize;
		header.textureWidth = rowWidth;
		header.textureHeight = columnHeight;

		U8* writePtr = outBuffer;
		memcpy(writePtr, &header, sizeof(FontFileHeader));
		writePtr += sizeof(FontFileHeader);

		memcpy(writePtr, font.glyphs, sizeof(Glyph) * 96);
		writePtr += sizeof(Glyph) * 96;

		memcpy(writePtr, atlas, textureSize);
		writePtr += textureSize;

		String* targetPath = new String(ctx->targetVirtualPath);
		if (!FileIO::WriteFileAsync(*targetPath, outBuffer, totalFileSize, 0, UploadFileFinished, targetPath))
		{
			delete targetPath;
		}

		Memory::Free(&outBuffer);
		Memory::Free(&atlas);
	}
	else { Logger::Error("Failed To Read File: ", ctx->targetVirtualPath, '!'); }

	delete ctx;
	FileIO::FreeData(data);
}

void Resources::UploadFileFinished(FileData& data, void* userData)
{
	if (String* virtualPath = static_cast<String*>(userData))
	{
		AssetId id = AssetRegistry::RegisterFile(*virtualPath);
		if (id != InvalidAssetId)
		{
			std::shared_ptr<Texture> oldTex;
			{
				ResourcePool<Texture>& texPool = GetPool<Texture>();
				std::unique_lock lock(texPool.poolMutex);
				if (auto* entry = texPool.cache.Get(id); entry && entry->scope == AssetScope::Project)
				{
					oldTex = entry->resource;
					texPool.cache.Remove(id);
				}
			}
			if (oldTex)
			{
				Renderer::DestroyTexture(*oldTex);
			}

			{
				ResourcePool<AudioClip>& audioPool = GetPool<AudioClip>();
				std::unique_lock lock(audioPool.poolMutex);
				if (auto* entry = audioPool.cache.Get(id); entry && entry->scope == AssetScope::Project)
				{
					audioPool.cache.Remove(id);
				}
			}

			{
				ResourcePool<Font>& fontPool = GetPool<Font>();
				std::unique_lock lock(fontPool.poolMutex);
				if (auto* entry = fontPool.cache.Get(id); entry && entry->scope == AssetScope::Project)
				{
					fontPool.cache.Remove(id);
				}
			}
		}
		delete virtualPath;
	}

	FileIO::FreeData(data);

	if (Nihility::IsEditorMode() && Nihility::EditorHooks().onAssetImported)
	{
		Nihility::EditorHooks().onAssetImported();
	}
}

AssetId Resources::ResolveResourceId(StringView virtualPath)
{
	if (virtualPath.Empty()) { return InvalidAssetId; }

	if (virtualPath.StartsWith("engine://"))
	{
		return HashAssetKey(virtualPath);
	}

	String assetKey = FileIO::ToAssetKey(virtualPath);
	if (!assetKey.Empty())
	{
		return HashAssetKey(assetKey);
	}

	return HashAssetKey(virtualPath);
}

U32 Resources::GetTextureBindlessIndex(AssetId id)
{
	if (std::shared_ptr<Texture> tex = Get<Texture>(id))
	{
		return tex->bindlessIndex;
	}

	return missingTexture ? missingTexture->bindlessIndex : 0;
}

U32 Resources::GetDefaultWhiteBindlessIndex()
{
	return defaultWhiteTexture ? defaultWhiteTexture->bindlessIndex : 0;
}

std::shared_ptr<Texture> Resources::FetchTexture(StringView virtualPath, AssetId id, AssetScope scope)
{
	ResourcePool<Texture>& pool = GetPool<Texture>();
	if (std::shared_ptr<Texture> existing = pool.Get(id)) { return existing; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || !data.dataSize)
	{
		Logger::Error("Failed To Read File: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	DataReader reader(data);
	TextureFileHeaderV2 baseHeader{};
	reader.Read(baseHeader);

	if (baseHeader.identifier != TextureIdentifier ||
		(baseHeader.version != TextureVersion && baseHeader.version != TextureVersionV2))
	{
		Logger::Error("Invalid or outdated Nihility Texture: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	TextureFileHeader header{};
	if (baseHeader.version == TextureVersion)
	{
		reader.SeekFromStart(0);
		reader.Read(header);
	}
	else
	{
		header.identifier = baseHeader.identifier;
		header.version = baseHeader.version;
		header.width = baseHeader.width;
		header.height = baseHeader.height;
		header.format = baseHeader.format;
		header.mipCount = baseHeader.mipCount;
		header.totalSize = baseHeader.totalSize;
		memcpy(header.mipOffsets, baseHeader.mipOffsets, sizeof(header.mipOffsets));
		memcpy(header.mipSizes, baseHeader.mipSizes, sizeof(header.mipSizes));
	}

	U64 offset = header.mipOffsets[0];
	U64 size = header.mipSizes[0];

	std::shared_ptr<Texture> texturePtr = std::make_shared<Texture>();
	texturePtr->id = id;
	texturePtr->name = String(virtualPath);
	texturePtr->width = header.width;
	texturePtr->height = header.height;
	texturePtr->format = header.format;
	texturePtr->depth = 1;
	texturePtr->size = size;
	texturePtr->mipmapLevels = 1;
	texturePtr->usage = static_cast<TextureUsage>(header.usage);
	texturePtr->sampler.filterMode = static_cast<FilterMode>(header.filterMode);
	texturePtr->sampler.mipMapSampleMode = static_cast<MipMapSampleMode>(header.mipMapSampleMode);
	texturePtr->sampler.edgeSampleMode = static_cast<EdgeSampleMode>(header.edgeSampleMode);
	texturePtr->sampler.borderColor = static_cast<BorderColor>(header.borderColor);

	reader.SeekFromStart(offset);

	U8* textureData = nullptr;
	Memory::Allocate(&textureData, texturePtr->size);
	reader.Read(textureData, texturePtr->size);

	FileIO::FreeData(data);

	if (!Renderer::UploadTexture(texturePtr, textureData, 0))
	{
		Memory::Free(&textureData);
		Logger::Error("Failed To Upload Texture Data: '{}'!", virtualPath);
		return nullptr;
	}

	Memory::Free(&textureData);

	bool inserted = false;
	std::shared_ptr<Texture> cached = pool.InsertOrGet(id, texturePtr, scope, inserted);
	if (!inserted)
	{
		Renderer::DestroyTexture(*texturePtr);
	}

	return cached;
}

std::shared_ptr<AudioClip> Resources::FetchAudioClip(StringView virtualPath, AssetId id, AssetScope scope)
{
	ResourcePool<AudioClip>& pool = GetPool<AudioClip>();
	if (std::shared_ptr<AudioClip> existing = pool.Get(id)) { return existing; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || !data.dataSize)
	{
		Logger::Error("Failed To Read File: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	DataReader reader(data);
	AudioFileHeader header{};
	reader.Read(header);

	if (header.identifier != AudioIdentifier || header.version != AudioVersion)
	{
		Logger::Error("Invalid or outdated Nihility Audio: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	std::shared_ptr<AudioClip> audioPtr = std::make_shared<AudioClip>();
	audioPtr->id = id;
	audioPtr->name = String(virtualPath);
	audioPtr->audioBytes = (U32)header.dataSize;
	Memory::Allocate(&audioPtr->audioData, audioPtr->audioBytes);
	reader.Read(audioPtr->audioData, audioPtr->audioBytes);

	FileIO::FreeData(data);

	audioPtr->format.formatTag = 3; //WAVE_FORMAT_IEEE_FLOAT
	audioPtr->format.channelCount = header.channelCount;
	audioPtr->format.samplesPerSec = header.sampleRate;
	audioPtr->format.bitsPerSample = 32;
	audioPtr->format.blockAlign = (audioPtr->format.channelCount * audioPtr->format.bitsPerSample) / 8;
	audioPtr->format.avgBytesPerSec = audioPtr->format.samplesPerSec * audioPtr->format.blockAlign;
	audioPtr->isStream = header.format != AudioFormatType::PCM;

	bool inserted = false;
	std::shared_ptr<AudioClip> cached = pool.InsertOrGet(id, audioPtr, scope, inserted);
	if (!inserted)
	{
		Memory::Free(&audioPtr->audioData);
	}

	return cached;
}

std::shared_ptr<Font> Resources::FetchFont(StringView virtualPath, AssetId id, AssetScope scope)
{
	ResourcePool<Font>& pool = GetPool<Font>();
	ResourcePool<Texture>& texturePool = GetPool<Texture>();
	if (std::shared_ptr<Font> existing = pool.Get(id)) { return existing; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || !data.dataSize)
	{
		Logger::Error("Failed To Read File: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	DataReader reader(data);
	FontFileHeader header{};
	reader.Read(header);

	if (header.identifier != FontIdentifier || header.version != FontVersion)
	{
		Logger::Error("Invalid or outdated Nihility Font: '{}'!", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	std::shared_ptr<Font> fontPtr = std::make_shared<Font>();
	fontPtr->id = id;
	fontPtr->name = String(virtualPath);
	fontPtr->scale = header.scale;
	fontPtr->glyphSize = header.glyphSize;

	reader.Read(fontPtr->glyphs, sizeof(Glyph) * 96);

	U32 textureSize = header.textureWidth * header.textureHeight * 4 * sizeof(F32);

	std::shared_ptr<Texture> texturePtr = std::make_shared<Texture>();
	texturePtr->id = id;
	texturePtr->name = fontPtr->name;
	texturePtr->width = header.textureWidth;
	texturePtr->height = header.textureHeight;
	texturePtr->format = 109;
	texturePtr->depth = 1;
	texturePtr->size = textureSize;
	texturePtr->mipmapLevels = 1;
	texturePtr->sampler.filterMode = FilterMode::Linear;

	U8* textureData = nullptr;
	Memory::Allocate(&textureData, texturePtr->size);
	reader.Read(textureData, texturePtr->size);

	FileIO::FreeData(data);

	if (!Renderer::UploadTexture(texturePtr, textureData, 0))
	{
		Memory::Free(&textureData);
		Logger::Error("Failed To Upload Texture Data: '{}'!", virtualPath);
		return nullptr;
	}

	Memory::Free(&textureData);

	bool inserted = false;
	std::shared_ptr<Texture> cachedTexture = texturePool.InsertOrGet(id, texturePtr, scope, inserted);
	if (!inserted)
	{
		Renderer::DestroyTexture(*texturePtr);
	}

	fontPtr->texture = cachedTexture;

	inserted = false;
	std::shared_ptr<Font> cached = pool.InsertOrGet(id, fontPtr, scope, inserted);
	return cached;
}