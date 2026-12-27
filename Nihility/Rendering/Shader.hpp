#pragma once

#include "RenderingDefines.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"

#include "slang/slang.h"
#include "slang/slang-com-ptr.h"

#include <initializer_list>
#include <span>

enum VkFormat;
struct ShaderLayoutInfo;
struct VkBuffer_T;
struct VkSampler_T;
struct VkPipeline_T;
struct VkImageView_T;
struct VkShaderModule_T;
struct VkDescriptorSet_T;
struct VkPipelineLayout_T;
struct VkDescriptorSetLayout_T;
struct VkSpecializationInfo;

struct ShaderCacheStats
{
	U32 hits = 0;
	U32 misses = 0;
};

struct NH_API Shader
{
public:
	Shader() = default;
	~Shader();

	Shader(const Shader&) = delete;
	Shader& operator=(const Shader&) = delete;

	Shader(Shader&& other) noexcept;
	Shader& operator=(Shader&& other) noexcept;

	bool Create(StringView virtualPath, std::span<const VkFormat> colorFormats = {}, bool enableBlend = true);
	bool Create(StringView virtualPath, std::initializer_list<VkFormat> colorFormats, bool enableBlend = true)
	{
		return Create(virtualPath, std::span<const VkFormat>(colorFormats.begin(), colorFormats.size()), enableBlend);
	}
	void Destroy();

	bool Reload();
	void SetReloadCallback(Function<void(Shader&)> callback);

	static bool RefreshSession(bool includeProjectPaths = false);
	static bool IsCompilerAvailable();
	static bool PrecompileToFile(StringView virtualPath, const Path& outputPath);
	static bool PrecompileFileToFile(const Path& sourceSlangPath, const Path& outputPath);

	static U32 PollHotReload(F64 pollIntervalSeconds = 0.25);
	static U32 ReloadAll();
	static void ClearDiskCache();
	static ShaderCacheStats CacheStats();

	void UpdateStorageImage(U32 setIndex, U32 binding, U32 frameIndex, VkImageView_T* imageView);
	void UpdateSampledImage(U32 setIndex, U32 binding, U32 frameIndex, VkImageView_T* imageView, VkSampler_T* sampler);
	void UpdateStorageBuffer(U32 setIndex, U32 binding, U32 frameIndex, VkBuffer_T* buffer, U64 size);

	bool IsValid() const { return vkPipeline != nullptr; }
	bool IsCompute() const { return isComputePipeline; }
	const String& VirtualPath() const { return sourceVirtualPath; }
	VkPipeline_T* Pipeline() const { return vkPipeline; }
	VkPipelineLayout_T* PipelineLayout() const { return vkPipelineLayout; }
	VkDescriptorSet_T* GetDescriptorSet(U32 setIndex, U32 frameIndex) const;

private:
	static bool Initialize();
	static void Shutdown();

	static bool CompileAndReflect(const String& source, StringView moduleName, const Path& resolvedPath, ShaderLayoutInfo& outInfo);
	static bool SavePrecompiled(const Path& outputPath, const ShaderLayoutInfo& info, U64 sourceHash = 0);
	static bool LoadPrecompiled(const Path& precompiledPath, ShaderLayoutInfo& outInfo, U64* outSourceHash = nullptr);
	static void ProcessSlangParameter(slang::VariableLayoutReflection* param, ShaderLayoutInfo& info);
	static VkFormat MapSlangTypeToVkFormat(slang::TypeReflection* type);
	static U32 GetVkFormatSize(VkFormat format);

	static U64 ComputeShaderSourceHash(const String& source);
	static U64 ComputeIncludesFingerprint();
	static Path GetDiskCachePath(StringView virtualPath);

	bool BuildPipelineFromLayout(const ShaderLayoutInfo& layoutInfo, std::span<const VkFormat> colorFormats, bool enableBlend);
	void DestroyVulkanObjects();
	void RegisterLive();
	void UnregisterLive();

	static void* slangModuleHandle;
	static Slang::ComPtr<slang::IGlobalSession> globalSession;
	static Slang::ComPtr<slang::ISession> session;
	static Vector<Shader*> liveShaders;
	static F64 lastHotReloadPollTime;
	static U64 lastIncludesFingerprint;
	static ShaderCacheStats cacheStats;

	Vector<VkDescriptorSetLayout_T*> vkDescriptorSetLayouts;
	Vector<Vector<VkDescriptorSet_T*>> vkDescriptorSets;
	Hashmap<U64, U32> descriptorBindingTypes;
	VkPipelineLayout_T* vkPipelineLayout = nullptr;
	VkPipeline_T* vkPipeline = nullptr;
	bool isComputePipeline = false;

	U32 globalTexturesSet = U32_MAX;
	U32 globalTexturesBinding = U32_MAX;

	String sourceVirtualPath;
	Path resolvedSourcePath;
	U64 lastWriteTime = 0;
	Vector<U32> createdColorFormats;
	bool createdEnableBlend = true;
	bool isRegisteredLive = false;
	Function<void(Shader&)> onReloadCallback;

	friend class Renderer;
};