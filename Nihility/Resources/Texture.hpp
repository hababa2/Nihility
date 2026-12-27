#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

static constexpr U32 TextureVersionV2 = MakeVersionNumber(2, 0, 0);
static constexpr U32 TextureVersion = MakeVersionNumber(3, 0, 0);
static constexpr U32 TextureIdentifier = 'NHT';

enum class NH_API TextureUsage : U8
{
	Color = 0,
	NormalMap = 1,
	DataMask = 2
};

enum class NH_API FilterMode
{
	Point = 0,
	Linear = 1,
	Cubic = 1000015000
};

enum class NH_API MipMapSampleMode
{
	Nearest = 0,
	Linear = 1,
};

enum class NH_API EdgeSampleMode
{
	Repeat = 0,
	MirroredRepeat = 1,
	ClampToEdge = 2,
	ClampToBorder = 3,
	MirrorClampToEdge = 4,
};

enum class NH_API BorderColor
{
	Clear = 0,
	Black = 2,
	White = 4,
};

struct VmaAllocation_T;
struct VkImage_T;
struct VkImageView_T;
struct VkSampler_T;

struct TextureFileHeaderV2
{
	U32 identifier = TextureIdentifier;
	U32 version = TextureVersionV2;
	U32 width = 0;
	U32 height = 0;
	U32 format = 0;
	U32 mipCount = 0;
	U32 totalSize = 0;

	U64 mipOffsets[14] = {};
	U64 mipSizes[14] = {};
};

struct TextureFileHeader
{
	U32 identifier = TextureIdentifier;
	U32 version = TextureVersion;
	U32 width = 0;
	U32 height = 0;
	U32 format = 0;
	U32 mipCount = 0;
	U32 totalSize = 0;

	U64 mipOffsets[14] = {};
	U64 mipSizes[14] = {};

	U32 filterMode = (U32)FilterMode::Point;
	U32 mipMapSampleMode = (U32)MipMapSampleMode::Nearest;
	U32 edgeSampleMode = (U32)EdgeSampleMode::ClampToEdge;
	U32 borderColor = (U32)BorderColor::Clear;
	U8 usage = (U8)TextureUsage::Color;
	U8 reserved[3] = {};
};

struct MipLevel
{
	U32 width;
	U32 height;
	Vector<U8> compressedData;
};

struct NH_API Sampler
{
	bool Create();
	void Destroy();

	operator VkSampler_T* () const;
	VkSampler_T** operator&() const;

	FilterMode filterMode = FilterMode::Point;
	MipMapSampleMode mipMapSampleMode = MipMapSampleMode::Nearest;
	EdgeSampleMode edgeSampleMode = EdgeSampleMode::ClampToEdge;
	BorderColor borderColor = BorderColor::Clear;

	VkSampler_T* vkSampler = nullptr;
};

struct NH_API Texture
{
	Texture() = default;
	Texture(const Texture& other);
	Texture(Texture&& other);

	const String& Name() const { return name; }
	const U32& Width() const { return width; }
	const U32& Height() const { return height; }
	const U64& Size() const { return size; }
	const U32& Id() const { return id; }
	const U32& BindlessIndex() const { return bindlessIndex; }
	const U8& MipmapLevels() const { return mipmapLevels; }
	const Sampler& GetSampler() const { return sampler; }
	TextureUsage Usage() const { return usage; }

private:
	String name = "";
	U32	id = 0;
	U32	bindlessIndex = U32_MAX;
	U32 width = 0;
	U32 height = 0;
	U32	depth = 0;
	U64	size = 0;
	U8 mipmapLevels = 0;
	TextureUsage usage = TextureUsage::Color;

	U32 format = 0;
	Sampler sampler = {};
	VkImage_T* image = nullptr;
	VkImageView_T* imageView = nullptr;
	VmaAllocation_T* allocation = nullptr;

	friend class Resources;
	friend class Renderer;
};

struct MipLoadContext
{
	std::shared_ptr<Texture> texture;
	U32 targetMipLevel;
	U32 mipWidth;
	U32 mipHeight;
};