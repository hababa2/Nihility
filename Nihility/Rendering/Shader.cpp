#include "Shader.hpp"

#include "VulkanInclude.hpp"
#include "Renderer.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Projects/ProjectManager.hpp"
#include "Platform/WindowsInclude.hpp"

#include <cstring>

namespace
{
	constexpr U32 kPrecompiledShaderMagic = 0x4853484Eu; // "NHSH"
	constexpr U32 kPrecompiledShaderVersion = 2;

	using SlangCreateGlobalSession2Fn = SlangResult (*)(const SlangGlobalSessionDesc*, slang::IGlobalSession**);
	using SlangShutdownFn = void (*)();

	SlangCreateGlobalSession2Fn gSlangCreateGlobalSession2 = nullptr;
	SlangShutdownFn gSlangShutdown = nullptr;

	void LogSlangDiagnostics(slang::IBlob* diagnostics, StringView context, bool isError)
	{
		if (!diagnostics || diagnostics->getBufferSize() == 0) { return; }

		const C* msg = static_cast<const C*>(diagnostics->getBufferPointer());
		if (isError)
		{
			Logger::Error("Slang (", context, "):\n", msg);
		}
		else
		{
			Logger::Warn("Slang (", context, "):\n", msg);
		}
	}

	String MakePrecompiledVirtualPath(StringView virtualPath)
	{
		if (virtualPath.EndsWith(".nhshader")) { return String(virtualPath); }
		if (virtualPath.EndsWith(".slang"))
		{
			return String(virtualPath.SubString(0, virtualPath.Size() - 6)) + ".nhshader";
		}
		return String(virtualPath) + ".nhshader";
	}
}

struct CompiledShader
{
	Vector<U32> spirvWords;
	String entryPoint;
	VkShaderStageFlagBits stage = VK_SHADER_STAGE_VERTEX_BIT;
};

struct PipelineConfig
{
	VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkCullModeFlags cullMode = VK_CULL_MODE_NONE;
	VkPolygonMode polygonMode = VK_POLYGON_MODE_FILL;
	bool depthTestEnable = false;
	bool depthWriteEnable = false;
};

struct ShaderLayoutInfo
{
	Vector<CompiledShader> stages;
	VkPushConstantRange pushConstantRange{};
	bool hasPushConstant = false;

	U32 globalTexturesSet = U32_MAX;
	U32 globalTexturesBinding = U32_MAX;

	Hashmap<U32, Vector<VkDescriptorSetLayoutBinding>> setBindings;

	Vector<VkVertexInputBindingDescription> vertexBindings;
	Vector<VkVertexInputAttributeDescription> vertexAttributes;

	PipelineConfig config;
};

void* Shader::slangModuleHandle = nullptr;
Slang::ComPtr<slang::IGlobalSession> Shader::globalSession;
Slang::ComPtr<slang::ISession> Shader::session;
Vector<Shader*> Shader::liveShaders{};
F64 Shader::lastHotReloadPollTime = 0.0;
U64 Shader::lastIncludesFingerprint = 0;
ShaderCacheStats Shader::cacheStats{};

Shader::~Shader()
{
	UnregisterLive();
}

Shader::Shader(Shader&& other) noexcept
	: vkDescriptorSetLayouts(Move(other.vkDescriptorSetLayouts))
	, vkDescriptorSets(Move(other.vkDescriptorSets))
	, descriptorBindingTypes(Move(other.descriptorBindingTypes))
	, vkPipelineLayout(other.vkPipelineLayout)
	, vkPipeline(other.vkPipeline)
	, isComputePipeline(other.isComputePipeline)
	, globalTexturesSet(other.globalTexturesSet)
	, globalTexturesBinding(other.globalTexturesBinding)
	, sourceVirtualPath(Move(other.sourceVirtualPath))
	, resolvedSourcePath(Move(other.resolvedSourcePath))
	, lastWriteTime(other.lastWriteTime)
	, createdColorFormats(Move(other.createdColorFormats))
	, createdEnableBlend(other.createdEnableBlend)
	, isRegisteredLive(false)
	, onReloadCallback(Move(other.onReloadCallback))
{
	const bool wasReg = other.isRegisteredLive;
	other.UnregisterLive();
	other.vkPipelineLayout = nullptr;
	other.vkPipeline = nullptr;
	other.isComputePipeline = false;
	other.globalTexturesSet = U32_MAX;
	other.globalTexturesBinding = U32_MAX;
	if (wasReg) { RegisterLive(); }
}

Shader& Shader::operator=(Shader&& other) noexcept
{
	if (this != &other)
	{
		Destroy();
		const bool wasReg = other.isRegisteredLive;
		other.UnregisterLive();

		vkDescriptorSetLayouts = Move(other.vkDescriptorSetLayouts);
		vkDescriptorSets = Move(other.vkDescriptorSets);
		descriptorBindingTypes = Move(other.descriptorBindingTypes);
		vkPipelineLayout = other.vkPipelineLayout;
		vkPipeline = other.vkPipeline;
		isComputePipeline = other.isComputePipeline;
		globalTexturesSet = other.globalTexturesSet;
		globalTexturesBinding = other.globalTexturesBinding;
		sourceVirtualPath = Move(other.sourceVirtualPath);
		resolvedSourcePath = Move(other.resolvedSourcePath);
		lastWriteTime = other.lastWriteTime;
		createdColorFormats = Move(other.createdColorFormats);
		createdEnableBlend = other.createdEnableBlend;
		onReloadCallback = Move(other.onReloadCallback);

		other.vkPipelineLayout = nullptr;
		other.vkPipeline = nullptr;
		other.isComputePipeline = false;
		other.globalTexturesSet = U32_MAX;
		other.globalTexturesBinding = U32_MAX;

		if (wasReg) { RegisterLive(); }
	}
	return *this;
}

void Shader::RegisterLive()
{
	if (!isRegisteredLive)
	{
		liveShaders.Push(this);
		isRegisteredLive = true;
	}
}

void Shader::UnregisterLive()
{
	if (isRegisteredLive)
	{
		U64 idx = liveShaders.Find(this);
		if (idx != U64_MAX) { liveShaders.RemoveSwap(idx); }
		isRegisteredLive = false;
	}
}

void Shader::SetReloadCallback(Function<void(Shader&)> callback)
{
	onReloadCallback = Move(callback);
}

ShaderCacheStats Shader::CacheStats()
{
	return cacheStats;
}

U64 Shader::ComputeIncludesFingerprint()
{
	Hashing::XXHash64Stream hasher;
	auto HashIncludeDir = [&](StringView virtualDir)
	{
		Path dir = FileIO::ResolvePath(virtualDir);
		if (dir.Empty() || !FileSystem::IsDirectory(dir)) { return; }
		Vector<DirectoryEntry> entries = FileSystem::ListDirectory(dir);
		for (const DirectoryEntry& entry : entries)
		{
			if (!entry.isRegularFile) { continue; }
			const Path& p = entry.path;
			const U64 wt = FileSystem::LastWriteTime(p);
			hasher.UpdateString(p.View());
			hasher.UpdateValue(wt);
		}
	};
	HashIncludeDir("engine://shaders/includes");
	if (ProjectManager::HasActiveProject())
	{
		HashIncludeDir("assets://shaders/includes");
	}
	return hasher.Digest();
}

U64 Shader::ComputeShaderSourceHash(const String& source)
{
	Hashing::XXHash64Stream hasher;
	hasher.Update(source.Data(), source.Size());
	hasher.UpdateValue(ComputeIncludesFingerprint());
	hasher.UpdateValue(kPrecompiledShaderVersion);
	return hasher.Digest();
}

Path Shader::GetDiskCachePath(StringView virtualPath)
{
	Path cacheRoot;
	if (ProjectManager::HasActiveProject())
	{
		cacheRoot = FileIO::ResolvePath("cache://shaders");
	}
	if (cacheRoot.Empty())
	{
		Path engineDir = FileIO::ResolvePath("engine://shaders");
		if (!engineDir.Empty() && engineDir.HasParentPath())
		{
			cacheRoot = engineDir.ParentPath() / "cache" / "shaders";
		}
	}
	if (cacheRoot.Empty()) { return {}; }

	String stem = Path(virtualPath).Stem().Str();
	if (stem.Empty()) { stem = "shader"; }
	const U64 pathHash = Hashing::XXHash64(virtualPath.Data(), virtualPath.Size());
	String fileName(FORMAT, stem, "_", pathHash, ".nhshader");
	return cacheRoot / fileName;
}

void Shader::ClearDiskCache()
{
	if (ProjectManager::HasActiveProject())
	{
		Path cacheDir = FileIO::ResolvePath("cache://shaders");
		if (!cacheDir.Empty() && FileSystem::IsDirectory(cacheDir))
		{
			for (const DirectoryEntry& entry : FileSystem::ListDirectory(cacheDir))
			{
				if (entry.isRegularFile && entry.path.Extension().View() == ".nhshader")
				{
					FileSystem::Remove(entry.path);
				}
			}
		}
	}
	Path engineDir = FileIO::ResolvePath("engine://shaders");
	if (!engineDir.Empty() && engineDir.HasParentPath())
	{
		Path engineCache = engineDir.ParentPath() / "cache" / "shaders";
		if (FileSystem::IsDirectory(engineCache))
		{
			for (const DirectoryEntry& entry : FileSystem::ListDirectory(engineCache))
			{
				if (entry.isRegularFile && entry.path.Extension().View() == ".nhshader")
				{
					FileSystem::Remove(entry.path);
				}
			}
		}
	}
	cacheStats = {};
	Logger::Info("Shader: cleared disk shader cache.");
}

namespace
{
	void AddSearchPathIfValid(Vector<String>& storage, StringView virtualDir)
	{
		Path resolved = FileIO::ResolvePath(virtualDir);
		if (!resolved.Empty() && FileSystem::IsDirectory(resolved))
		{
			storage.Push(resolved.Str());
		}
	}
}

bool Shader::IsCompilerAvailable()
{
	return globalSession != nullptr && session != nullptr;
}

bool Shader::Initialize()
{
	Logger::Trace("Initializing Shader System...");

	HMODULE mod = LoadLibraryW(L"slang.dll");
	if (!mod)
	{
		Logger::Trace("Shader::Initialize: slang.dll not found; running in precompiled shader mode.");
		return true;
	}

	gSlangCreateGlobalSession2 = reinterpret_cast<SlangCreateGlobalSession2Fn>(GetProcAddress(mod, "slang_createGlobalSession2"));
	gSlangShutdown = reinterpret_cast<SlangShutdownFn>(GetProcAddress(mod, "slang_shutdown"));

	if (!gSlangCreateGlobalSession2)
	{
		Logger::Warn("Shader::Initialize: slang.dll missing slang_createGlobalSession2; falling back to precompiled shader mode.");
		FreeLibrary(mod);
		return true;
	}

	slangModuleHandle = mod;

	SlangGlobalSessionDesc globalDesc{};
	if (SLANG_FAILED(gSlangCreateGlobalSession2(&globalDesc, globalSession.writeRef())))
	{
		Logger::Error("Shader::Initialize: failed to create Slang global session.");
		FreeLibrary(mod);
		slangModuleHandle = nullptr;
		gSlangCreateGlobalSession2 = nullptr;
		gSlangShutdown = nullptr;
		return false;
	}

	return RefreshSession(false);
}

bool Shader::RefreshSession(bool includeProjectPaths)
{
	if (!globalSession) { return false; }

	session = nullptr;

	slang::TargetDesc targetDesc{};
	targetDesc.format = SLANG_SPIRV;
	targetDesc.profile = globalSession->findProfile("spirv_1_6");
	if (targetDesc.profile == SLANG_PROFILE_UNKNOWN)
	{
		targetDesc.profile = globalSession->findProfile("spirv_1_5");
	}

	slang::CompilerOptionEntry options[] = {
		{
			slang::CompilerOptionName::DisableWarning,
			{ slang::CompilerOptionValueKind::String, 0, 0, "41012", nullptr }
		},
		{
			slang::CompilerOptionName::VulkanUseEntryPointName,
			{ slang::CompilerOptionValueKind::Int, 1, 0, nullptr, nullptr }
		}
	};

	Vector<String> searchPathStorage;
	AddSearchPathIfValid(searchPathStorage, "engine://shaders");
	AddSearchPathIfValid(searchPathStorage, "engine://shaders/includes");

	if (includeProjectPaths)
	{
		AddSearchPathIfValid(searchPathStorage, "assets://shaders");
		AddSearchPathIfValid(searchPathStorage, "assets://shaders/includes");
	}

	Vector<const C*> searchPathPtrs;
	searchPathPtrs.Reserve(searchPathStorage.Size());
	for (const String& dir : searchPathStorage)
	{
		searchPathPtrs.Push(dir.CStr());
	}

	slang::SessionDesc sessionDesc{};
	sessionDesc.targets = &targetDesc;
	sessionDesc.targetCount = 1;
	sessionDesc.searchPaths = searchPathPtrs.Empty() ? nullptr : searchPathPtrs.Data();
	sessionDesc.searchPathCount = static_cast<SlangInt>(searchPathPtrs.Size());
	sessionDesc.defaultMatrixLayoutMode = SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
	sessionDesc.compilerOptionEntries = options;
	sessionDesc.compilerOptionEntryCount = CountOf32(options);

	if (SLANG_FAILED(globalSession->createSession(sessionDesc, session.writeRef())))
	{
		Logger::Error("Shader::RefreshSession: failed to create Slang session.");
		return false;
	}

	return true;
}

void Shader::Shutdown()
{
	Logger::Trace("Shutting Down Shader System...");

	session = nullptr;
	globalSession = nullptr;

	if (gSlangShutdown)
	{
		gSlangShutdown();
		gSlangShutdown = nullptr;
	}
	gSlangCreateGlobalSession2 = nullptr;

	if (slangModuleHandle)
	{
		FreeLibrary(static_cast<HMODULE>(slangModuleHandle));
		slangModuleHandle = nullptr;
	}
}

bool Shader::SavePrecompiled(const Path& outputPath, const ShaderLayoutInfo& info, U64 sourceHash)
{
	DataWriter writer;
	writer.Write(kPrecompiledShaderMagic);
	writer.Write(kPrecompiledShaderVersion);
	writer.Write(sourceHash);
	writer.Write(info.globalTexturesSet);
	writer.Write(info.globalTexturesBinding);

	U8 hasPush = info.hasPushConstant ? 1 : 0;
	writer.Write(hasPush);
	writer.Write((U32)info.pushConstantRange.stageFlags);
	writer.Write(info.pushConstantRange.offset);
	writer.Write(info.pushConstantRange.size);

	writer.Write((U32)info.config.topology);
	writer.Write((U32)info.config.cullMode);
	writer.Write((U32)info.config.polygonMode);
	writer.Write((U8)(info.config.depthTestEnable ? 1 : 0));
	writer.Write((U8)(info.config.depthWriteEnable ? 1 : 0));

	writer.Write((U32)info.setBindings.Size());
	for (const auto& [setIndex, bindings] : info.setBindings)
	{
		writer.Write(setIndex);
		writer.Write((U32)bindings.Size());
		for (const VkDescriptorSetLayoutBinding& b : bindings)
		{
			writer.Write(b.binding);
			writer.Write((U32)b.descriptorType);
			writer.Write(b.descriptorCount);
			writer.Write((U32)b.stageFlags);
		}
	}

	writer.Write((U32)info.vertexBindings.Size());
	for (const VkVertexInputBindingDescription& vb : info.vertexBindings)
	{
		writer.Write(vb.binding);
		writer.Write(vb.stride);
		writer.Write((U32)vb.inputRate);
	}

	writer.Write((U32)info.vertexAttributes.Size());
	for (const VkVertexInputAttributeDescription& va : info.vertexAttributes)
	{
		writer.Write(va.location);
		writer.Write(va.binding);
		writer.Write((U32)va.format);
		writer.Write(va.offset);
	}

	writer.Write((U32)info.stages.Size());
	for (const CompiledShader& stage : info.stages)
	{
		writer.Write((U32)stage.stage);
		writer.Write(stage.entryPoint);
		writer.Write((U32)stage.spirvWords.Size());
		if (!stage.spirvWords.Empty())
		{
			writer.Write(stage.spirvWords.Data(), stage.spirvWords.Size() * sizeof(U32));
		}
	}

	if (outputPath.HasParentPath())
	{
		FileSystem::CreateDirectories(outputPath.ParentPath());
	}

	return FileIO::WriteFileSync(outputPath.View(), writer.Data(), writer.Size());
}

bool Shader::LoadPrecompiled(const Path& precompiledPath, ShaderLayoutInfo& outInfo, U64* outSourceHash)
{
	FileData data = FileIO::ReadFileSync(precompiledPath.View());
	if (!data.buffer || data.dataSize < sizeof(U32) * 2)
	{
		FileIO::FreeData(data);
		return false;
	}

	DataReader reader(data);
	U32 magic = 0;
	U32 version = 0;
	reader.Read(magic);
	reader.Read(version);

	if (magic != kPrecompiledShaderMagic || (version != kPrecompiledShaderVersion && version != 1))
	{
		FileIO::FreeData(data);
		return false;
	}

	U64 storedHash = 0;
	if (version >= 2)
	{
		reader.Read(storedHash);
	}
	if (outSourceHash) { *outSourceHash = storedHash; }

	ShaderLayoutInfo info{};
	reader.Read(info.globalTexturesSet);
	reader.Read(info.globalTexturesBinding);

	U8 hasPush = 0;
	reader.Read(hasPush);
	info.hasPushConstant = (hasPush != 0);
	U32 pushStageFlags = 0;
	reader.Read(pushStageFlags);
	info.pushConstantRange.stageFlags = (VkShaderStageFlags)pushStageFlags;
	reader.Read(info.pushConstantRange.offset);
	reader.Read(info.pushConstantRange.size);

	U32 topology = 0, cullMode = 0, polygonMode = 0;
	U8 depthTest = 0, depthWrite = 0;
	reader.Read(topology);
	reader.Read(cullMode);
	reader.Read(polygonMode);
	reader.Read(depthTest);
	reader.Read(depthWrite);
	info.config.topology = (VkPrimitiveTopology)topology;
	info.config.cullMode = (VkCullModeFlags)cullMode;
	info.config.polygonMode = (VkPolygonMode)polygonMode;
	info.config.depthTestEnable = (depthTest != 0);
	info.config.depthWriteEnable = (depthWrite != 0);

	U32 setCount = 0;
	reader.Read(setCount);
	for (U32 s = 0; s < setCount; ++s)
	{
		U32 setIndex = 0;
		U32 bindingCount = 0;
		reader.Read(setIndex);
		reader.Read(bindingCount);
		Vector<VkDescriptorSetLayoutBinding>& bindings = info.setBindings[setIndex];
		bindings.Resize(bindingCount);
		for (U32 b = 0; b < bindingCount; ++b)
		{
			U32 descType = 0, stageFlags = 0;
			reader.Read(bindings[b].binding);
			reader.Read(descType);
			reader.Read(bindings[b].descriptorCount);
			reader.Read(stageFlags);
			bindings[b].descriptorType = (VkDescriptorType)descType;
			bindings[b].stageFlags = (VkShaderStageFlags)stageFlags;
			bindings[b].pImmutableSamplers = nullptr;
		}
	}

	U32 vbCount = 0;
	reader.Read(vbCount);
	info.vertexBindings.Resize(vbCount);
	for (U32 i = 0; i < vbCount; ++i)
	{
		U32 inputRate = 0;
		reader.Read(info.vertexBindings[i].binding);
		reader.Read(info.vertexBindings[i].stride);
		reader.Read(inputRate);
		info.vertexBindings[i].inputRate = (VkVertexInputRate)inputRate;
	}

	U32 vaCount = 0;
	reader.Read(vaCount);
	info.vertexAttributes.Resize(vaCount);
	for (U32 i = 0; i < vaCount; ++i)
	{
		U32 format = 0;
		reader.Read(info.vertexAttributes[i].location);
		reader.Read(info.vertexAttributes[i].binding);
		reader.Read(format);
		reader.Read(info.vertexAttributes[i].offset);
		info.vertexAttributes[i].format = (VkFormat)format;
	}

	U32 stageCount = 0;
	reader.Read(stageCount);
	info.stages.Resize(stageCount);
	for (U32 i = 0; i < stageCount; ++i)
	{
		U32 stageFlag = 0;
		U32 wordCount = 0;
		reader.Read(stageFlag);
		info.stages[i].stage = (VkShaderStageFlagBits)stageFlag;
		reader.Read(info.stages[i].entryPoint);
		reader.Read(wordCount);
		info.stages[i].spirvWords.Resize(wordCount);
		if (wordCount > 0)
		{
			reader.Read(info.stages[i].spirvWords.Data(), wordCount * sizeof(U32));
		}
	}

	FileIO::FreeData(data);
	outInfo = Move(info);
	return !outInfo.stages.Empty();
}

bool Shader::PrecompileToFile(StringView virtualPath, const Path& outputPath)
{
	Path resolved = FileIO::ResolvePath(virtualPath);
	if (resolved.Empty())
	{
		Logger::Error("Shader::PrecompileToFile: failed to resolve '", virtualPath, "'");
		return false;
	}

	return PrecompileFileToFile(resolved, outputPath);
}

bool Shader::PrecompileFileToFile(const Path& sourceSlangPath, const Path& outputPath)
{
	if (!IsCompilerAvailable())
	{
		Logger::Error("Shader::PrecompileFileToFile: Slang compiler is not available.");
		return false;
	}

	FileData data = FileIO::ReadFileSync(sourceSlangPath.View());
	if (!data.buffer || data.dataSize == 0)
	{
		Logger::Error("Shader::PrecompileFileToFile: failed to read '", sourceSlangPath, "'");
		FileIO::FreeData(data);
		return false;
	}

	String source(data.buffer, data.dataSize);
	FileIO::FreeData(data);

	ShaderLayoutInfo layoutInfo{};
	String moduleName = sourceSlangPath.Filename().Str();
	if (!CompileAndReflect(source, moduleName, sourceSlangPath, layoutInfo) || layoutInfo.stages.Empty())
	{
		Logger::Error("Shader::PrecompileFileToFile: failed to compile '", sourceSlangPath, "'");
		return false;
	}

	return SavePrecompiled(outputPath, layoutInfo);
}

bool Shader::Create(StringView virtualPath, std::span<const VkFormat> colorFormats, bool enableBlend)
{
	if (vkPipeline != VK_NULL_HANDLE || vkPipelineLayout != VK_NULL_HANDLE)
	{
		DestroyVulkanObjects();
	}

	sourceVirtualPath = String(virtualPath);
	resolvedSourcePath = FileIO::ResolvePath(virtualPath);
	createdColorFormats.Clear();
	createdColorFormats.Reserve(colorFormats.size());
	for (VkFormat fmt : colorFormats) { createdColorFormats.Push(static_cast<U32>(fmt)); }
	createdEnableBlend = enableBlend;

	String precompiledVirtual = MakePrecompiledVirtualPath(virtualPath);
	Path precompiledPath = FileIO::ResolvePath(precompiledVirtual);

	const bool hasSource = !resolvedSourcePath.Empty() && FileSystem::IsFile(resolvedSourcePath) && !virtualPath.EndsWith(".nhshader");
	const bool hasPrecompiled = !precompiledPath.Empty() && FileSystem::IsFile(precompiledPath);

	bool usePrecompiled = false;
	if (hasPrecompiled)
	{
		if (!IsCompilerAvailable() || !hasSource)
		{
			usePrecompiled = true;
		}
		else
		{
			U64 preTime = FileSystem::LastWriteTime(precompiledPath);
			U64 srcTime = FileSystem::LastWriteTime(resolvedSourcePath);
			if (preTime > 0 && srcTime > 0 && preTime >= srcTime)
			{
				usePrecompiled = true;
			}
		}
	}

	ShaderLayoutInfo layoutInfo{};
	if (usePrecompiled)
	{
		if (!LoadPrecompiled(precompiledPath, layoutInfo))
		{
			Logger::Error("Shader::Create: failed to load precompiled shader '", precompiledVirtual, "'");
			return false;
		}
		++cacheStats.hits;
	}
	else
	{
		if (!hasSource)
		{
			Logger::Error("Shader::Create: failed to read '", virtualPath, "'");
			return false;
		}

		FileData data = FileIO::ReadFileSync(virtualPath);
		if (!data.buffer || data.dataSize == 0)
		{
			Logger::Error("Shader::Create: failed to read '", virtualPath, "'");
			FileIO::FreeData(data);
			return false;
		}

		String shaderSource(data.buffer, data.dataSize);
		FileIO::FreeData(data);

		const U64 srcHash = ComputeShaderSourceHash(shaderSource);
		const Path cachePath = GetDiskCachePath(virtualPath);

		bool loadedFromCache = false;
		if (!cachePath.Empty() && FileSystem::IsFile(cachePath))
		{
			U64 cachedHash = 0;
			if (LoadPrecompiled(cachePath, layoutInfo, &cachedHash) && cachedHash == srcHash && !layoutInfo.stages.Empty())
			{
				loadedFromCache = true;
				++cacheStats.hits;
			}
		}

		if (!loadedFromCache)
		{
			if (!IsCompilerAvailable())
			{
				Logger::Error("Shader::Create: Slang compiler unavailable and no valid cached/precompiled shader for '", virtualPath, "'");
				return false;
			}

			layoutInfo = {};
			if (!CompileAndReflect(shaderSource, virtualPath, resolvedSourcePath, layoutInfo) || layoutInfo.stages.Empty())
			{
				Logger::Error("Shader::Create: compilation failed for '", virtualPath, "'");
				return false;
			}

			++cacheStats.misses;
			if (!cachePath.Empty())
			{
				SavePrecompiled(cachePath, layoutInfo, srcHash);
			}
		}
	}

	if (!BuildPipelineFromLayout(layoutInfo, colorFormats, enableBlend))
	{
		return false;
	}

	lastWriteTime = hasSource ? FileSystem::LastWriteTime(resolvedSourcePath) : 0;
	if (lastIncludesFingerprint == 0)
	{
		lastIncludesFingerprint = ComputeIncludesFingerprint();
	}
	RegisterLive();
	return true;
}

bool Shader::BuildPipelineFromLayout(const ShaderLayoutInfo& layoutInfo, std::span<const VkFormat> colorFormats, bool enableBlend)
{
	globalTexturesSet = layoutInfo.globalTexturesSet;
	globalTexturesBinding = layoutInfo.globalTexturesBinding;

	for (const auto& [setIndex, bindings] : layoutInfo.setBindings)
	{
		for (const VkDescriptorSetLayoutBinding& b : bindings)
		{
			descriptorBindingTypes[((U64)setIndex << 32) | b.binding] = (U32)b.descriptorType;
		}

		VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;

		VkDescriptorSetLayoutCreateInfo layoutCreateInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		layoutCreateInfo.bindingCount = static_cast<U32>(bindings.Size());
		layoutCreateInfo.pBindings = bindings.Data();

		vkCreateDescriptorSetLayout(Renderer::device, &layoutCreateInfo, Renderer::allocationCallbacks, &setLayout);

		if (setIndex >= vkDescriptorSetLayouts.Size())
		{
			vkDescriptorSetLayouts.Resize(setIndex + 1, VK_NULL_HANDLE);
			vkDescriptorSets.Resize(setIndex + 1);
		}

		vkDescriptorSetLayouts[setIndex] = setLayout;
		vkDescriptorSets[setIndex].Resize(MaxFramesInFlight, VK_NULL_HANDLE);

		Vector<VkDescriptorSetLayout> layouts(MaxFramesInFlight, setLayout);

		VkDescriptorSetAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
		allocInfo.descriptorPool = Renderer::globalDescriptorPool;
		allocInfo.descriptorSetCount = MaxFramesInFlight;
		allocInfo.pSetLayouts = layouts.Data();

		if (vkAllocateDescriptorSets(Renderer::device, &allocInfo, vkDescriptorSets[setIndex].Data()) != VK_SUCCESS)
		{
			Logger::Error("Shader::BuildPipelineFromLayout: failed to allocate descriptor sets for '", sourceVirtualPath, "'");
			DestroyVulkanObjects();
			return false;
		}
	}

	if (globalTexturesSet != U32_MAX)
	{
		if (globalTexturesSet >= vkDescriptorSetLayouts.Size())
		{
			vkDescriptorSetLayouts.Resize(globalTexturesSet + 1, VK_NULL_HANDLE);
		}
		vkDescriptorSetLayouts[globalTexturesSet] = Renderer::globalBindlessSetLayout;
	}

	for (VkDescriptorSetLayout& layout : vkDescriptorSetLayouts)
	{
		if (layout == VK_NULL_HANDLE)
		{
			VkDescriptorSetLayoutCreateInfo emptyInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			vkCreateDescriptorSetLayout(Renderer::device, &emptyInfo, Renderer::allocationCallbacks, &layout);
		}
	}

	VkPipelineLayoutCreateInfo pipelineLayoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	pipelineLayoutInfo.setLayoutCount = static_cast<U32>(vkDescriptorSetLayouts.Size());
	pipelineLayoutInfo.pSetLayouts = vkDescriptorSetLayouts.Empty() ? nullptr : vkDescriptorSetLayouts.Data();

	if (layoutInfo.hasPushConstant)
	{
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &layoutInfo.pushConstantRange;
	}

	vkCreatePipelineLayout(Renderer::device, &pipelineLayoutInfo, Renderer::allocationCallbacks, &vkPipelineLayout);

	Vector<VkPipelineShaderStageCreateInfo> shaderStages(layoutInfo.stages.Size(), {});

	bool isCompute = false;
	for (U32 i = 0; i < shaderStages.Size(); ++i)
	{
		VkShaderModuleCreateInfo shaderModuleInfo{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		shaderModuleInfo.codeSize = layoutInfo.stages[i].spirvWords.Size() * sizeof(U32);
		shaderModuleInfo.pCode = layoutInfo.stages[i].spirvWords.Data();

		shaderStages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStages[i].stage = layoutInfo.stages[i].stage;
		shaderStages[i].pName = layoutInfo.stages[i].entryPoint.Empty() ? "main" : layoutInfo.stages[i].entryPoint.CStr();
		vkCreateShaderModule(Renderer::device, &shaderModuleInfo, Renderer::allocationCallbacks, &shaderStages[i].module);

		isCompute |= (shaderStages[i].stage == VK_SHADER_STAGE_COMPUTE_BIT);
	}
	isComputePipeline = isCompute;

	if (isCompute)
	{
		VkComputePipelineCreateInfo pipelineInfo{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		pipelineInfo.stage = shaderStages[0];
		pipelineInfo.layout = vkPipelineLayout;

		VkValidateFR(vkCreateComputePipelines(Renderer::device, VK_NULL_HANDLE, 1, &pipelineInfo, Renderer::allocationCallbacks, &vkPipeline));
	}
	else
	{
		VkPipelineVertexInputStateCreateInfo vertexInputInfo{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
		vertexInputInfo.vertexBindingDescriptionCount = static_cast<U32>(layoutInfo.vertexBindings.Size());
		vertexInputInfo.pVertexBindingDescriptions = layoutInfo.vertexBindings.Empty() ? nullptr : layoutInfo.vertexBindings.Data();
		vertexInputInfo.vertexAttributeDescriptionCount = static_cast<U32>(layoutInfo.vertexAttributes.Size());
		vertexInputInfo.pVertexAttributeDescriptions = layoutInfo.vertexAttributes.Empty() ? nullptr : layoutInfo.vertexAttributes.Data();

		VkPipelineInputAssemblyStateCreateInfo inputAssembly{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
		inputAssembly.topology = layoutInfo.config.topology;
		inputAssembly.primitiveRestartEnable = VK_FALSE;

		Vector<VkDynamicState> dynamicStates = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		VkPipelineDynamicStateCreateInfo dynamicState{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
		dynamicState.dynamicStateCount = static_cast<U32>(dynamicStates.Size());
		dynamicState.pDynamicStates = dynamicStates.Data();

		VkPipelineViewportStateCreateInfo viewportState{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
		viewportState.viewportCount = 1;
		viewportState.scissorCount = 1;

		VkPipelineRasterizationStateCreateInfo rasterizer{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
		rasterizer.depthClampEnable = VK_FALSE;
		rasterizer.rasterizerDiscardEnable = VK_FALSE;
		rasterizer.polygonMode = layoutInfo.config.polygonMode;
		rasterizer.lineWidth = 1.0f;
		rasterizer.cullMode = layoutInfo.config.cullMode;
		rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;

		VkPipelineMultisampleStateCreateInfo multisampling{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
		multisampling.sampleShadingEnable = VK_FALSE;
		multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

		Vector<VkFormat> attachmentFormats;
		if (!colorFormats.empty())
		{
			attachmentFormats.Reserve(colorFormats.size());
			for (VkFormat fmt : colorFormats) { attachmentFormats.Push(fmt); }
		}
		else
		{
			attachmentFormats.Push((VkFormat)Renderer::surfaceFormat);
		}

		VkPipelineColorBlendAttachmentState blendAttachment{};
		blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
		blendAttachment.blendEnable = enableBlend ? VK_TRUE : VK_FALSE;
		blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
		blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
		blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

		Vector<VkPipelineColorBlendAttachmentState> colorBlendAttachments(attachmentFormats.Size(), blendAttachment);

		VkPipelineColorBlendStateCreateInfo colorBlending{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
		colorBlending.logicOpEnable = VK_FALSE;
		colorBlending.attachmentCount = static_cast<U32>(colorBlendAttachments.Size());
		colorBlending.pAttachments = colorBlendAttachments.Data();

		VkPipelineRenderingCreateInfo pipelineRenderingCreateInfo{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
		pipelineRenderingCreateInfo.colorAttachmentCount = static_cast<U32>(attachmentFormats.Size());
		pipelineRenderingCreateInfo.pColorAttachmentFormats = attachmentFormats.Data();

		VkGraphicsPipelineCreateInfo pipelineInfo{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
		pipelineInfo.pNext = &pipelineRenderingCreateInfo;
		pipelineInfo.stageCount = (U32)shaderStages.Size();
		pipelineInfo.pStages = shaderStages.Data();
		pipelineInfo.pVertexInputState = &vertexInputInfo;
		pipelineInfo.pInputAssemblyState = &inputAssembly;
		pipelineInfo.pViewportState = &viewportState;
		pipelineInfo.pRasterizationState = &rasterizer;
		pipelineInfo.pMultisampleState = &multisampling;
		pipelineInfo.pColorBlendState = &colorBlending;
		pipelineInfo.pDynamicState = &dynamicState;
		pipelineInfo.layout = vkPipelineLayout;
		pipelineInfo.renderPass = VK_NULL_HANDLE;
		pipelineInfo.subpass = 0;

		VkValidateFR(vkCreateGraphicsPipelines(Renderer::device, VK_NULL_HANDLE, 1, &pipelineInfo, Renderer::allocationCallbacks, &vkPipeline));
	}

	for (U32 i = 0; i < shaderStages.Size(); ++i)
	{
		vkDestroyShaderModule(Renderer::device, shaderStages[i].module, Renderer::allocationCallbacks);
	}

	return true;
}

void Shader::DestroyVulkanObjects()
{
	if (vkPipeline != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(Renderer::device, vkPipeline, Renderer::allocationCallbacks);
		vkPipeline = VK_NULL_HANDLE;
	}

	if (vkPipelineLayout != VK_NULL_HANDLE)
	{
		vkDestroyPipelineLayout(Renderer::device, vkPipelineLayout, Renderer::allocationCallbacks);
		vkPipelineLayout = VK_NULL_HANDLE;
	}

	for (Vector<VkDescriptorSet>& sets : vkDescriptorSets)
	{
		if (!sets.Empty() && Renderer::globalDescriptorPool != VK_NULL_HANDLE)
		{
			vkFreeDescriptorSets(Renderer::device, Renderer::globalDescriptorPool, static_cast<U32>(sets.Size()), sets.Data());
		}
	}

	for (VkDescriptorSetLayout& layout : vkDescriptorSetLayouts)
	{
		if (layout != VK_NULL_HANDLE && layout != Renderer::globalBindlessSetLayout)
		{
			vkDestroyDescriptorSetLayout(Renderer::device, layout, Renderer::allocationCallbacks);
		}
	}

	vkDescriptorSetLayouts.Clear();
	vkDescriptorSets.Clear();
	descriptorBindingTypes.Clear();
	globalTexturesSet = U32_MAX;
	globalTexturesBinding = U32_MAX;
	isComputePipeline = false;
}

void Shader::Destroy()
{
	UnregisterLive();
	DestroyVulkanObjects();
	sourceVirtualPath.Clear();
	resolvedSourcePath = Path();
	lastWriteTime = 0;
	createdColorFormats.Clear();
	onReloadCallback = {};
}

bool Shader::Reload()
{
	if (sourceVirtualPath.Empty() || !IsCompilerAvailable()) { return false; }

	resolvedSourcePath = FileIO::ResolvePath(sourceVirtualPath);
	if (resolvedSourcePath.Empty() || !FileSystem::IsFile(resolvedSourcePath)) { return false; }

	FileData data = FileIO::ReadFileSync(sourceVirtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return false;
	}

	String shaderSource(data.buffer, data.dataSize);
	FileIO::FreeData(data);

	ShaderLayoutInfo layoutInfo{};
	if (!CompileAndReflect(shaderSource, sourceVirtualPath, resolvedSourcePath, layoutInfo) || layoutInfo.stages.Empty())
	{
		Logger::Error("Shader::Reload: failed to recompile '", sourceVirtualPath, "' (keeping previous pipeline)");
		lastWriteTime = FileSystem::LastWriteTime(resolvedSourcePath);
		return false;
	}

	const U64 srcHash = ComputeShaderSourceHash(shaderSource);
	const Path cachePath = GetDiskCachePath(sourceVirtualPath);
	if (!cachePath.Empty())
	{
		SavePrecompiled(cachePath, layoutInfo, srcHash);
	}

	DestroyVulkanObjects();
	Vector<VkFormat> fmts;
	fmts.Reserve(createdColorFormats.Size());
	for (U32 rawFmt : createdColorFormats) { fmts.Push(static_cast<VkFormat>(rawFmt)); }
	std::span<const VkFormat> fmtSpan(fmts.Data(), fmts.Size());
	if (!BuildPipelineFromLayout(layoutInfo, fmtSpan, createdEnableBlend))
	{
		Logger::Error("Shader::Reload: failed to rebuild pipeline for '", sourceVirtualPath, "'");
		return false;
	}

	lastWriteTime = FileSystem::LastWriteTime(resolvedSourcePath);
	if (onReloadCallback) { onReloadCallback(*this); }

	Logger::Info("Shader hot-reloaded: '", sourceVirtualPath, "'");
	Events::EmplaceEmit<ShaderReloadedEvent>(sourceVirtualPath);
	return true;
}

U32 Shader::PollHotReload(F64 pollIntervalSeconds)
{
	if (!IsCompilerAvailable() || liveShaders.Empty()) { return 0; }

	const F64 now = Time::AbsoluteTime();
	if (now - lastHotReloadPollTime < pollIntervalSeconds) { return 0; }
	lastHotReloadPollTime = now;

	const U64 curIncludesFp = ComputeIncludesFingerprint();
	const bool includesChanged = (lastIncludesFingerprint != 0 && curIncludesFp != lastIncludesFingerprint);

	Vector<Shader*> dirty;
	for (Shader* s : liveShaders)
	{
		if (!s || s->resolvedSourcePath.Empty()) { continue; }
		if (includesChanged)
		{
			dirty.Push(s);
			continue;
		}
		U64 wt = FileSystem::LastWriteTime(s->resolvedSourcePath);
		if (wt > 0 && wt != s->lastWriteTime)
		{
			dirty.Push(s);
		}
	}

	if (includesChanged) { lastIncludesFingerprint = curIncludesFp; }
	if (dirty.Empty()) { return 0; }

	RefreshSession(ProjectManager::HasActiveProject());
	Renderer::Stop();

	U32 reloadedCount = 0;
	for (Shader* s : dirty)
	{
		if (s && s->Reload()) { ++reloadedCount; }
	}
	return reloadedCount;
}

U32 Shader::ReloadAll()
{
	if (!IsCompilerAvailable() || liveShaders.Empty()) { return 0; }

	lastIncludesFingerprint = ComputeIncludesFingerprint();
	RefreshSession(ProjectManager::HasActiveProject());
	Renderer::Stop();

	U32 reloadedCount = 0;
	Vector<Shader*> snapshot = liveShaders;
	for (Shader* s : snapshot)
	{
		if (s && s->Reload()) { ++reloadedCount; }
	}
	return reloadedCount;
}

bool Shader::CompileAndReflect(const String& source, StringView moduleName, const Path& resolvedPath, ShaderLayoutInfo& outInfo)
{
	if (!session) { return false; }

	String modName(moduleName);
	const String& pathStr = resolvedPath.Str();

	Slang::ComPtr<slang::IBlob> diagnostics;
	slang::IModule* module = session->loadModuleFromSourceString(
		modName.CStr(),
		pathStr.CStr(),
		source.CStr(),
		diagnostics.writeRef()
	);

	LogSlangDiagnostics(diagnostics, moduleName, module == nullptr);
	if (!module) { return false; }

	Vector<slang::IComponentType*> componentTypes;
	componentTypes.Push(module);

	I32 entryPointCount = module->getDefinedEntryPointCount();
	if (entryPointCount <= 0)
	{
		Logger::Error("Shader::CompileAndReflect: no entry points defined in '", moduleName, "'");
		return false;
	}

	outInfo.stages.Resize(entryPointCount);
	Vector<Slang::ComPtr<slang::IEntryPoint>> entryPoints(entryPointCount, {});

	for (I32 i = 0; i < entryPointCount; ++i)
	{
		module->getDefinedEntryPoint(i, entryPoints[i].writeRef());

		slang::FunctionReflection* reflection = entryPoints[i]->getFunctionReflection();
		outInfo.stages[i].entryPoint = reflection->getName();

		slang::Attribute* attribute = reflection->findAttributeByName(globalSession, "shader");
		if (attribute)
		{
			StringView stage = attribute->getArgumentValueString(0, nullptr);

			switch (HashCI(stage))
			{
			case "vertex"_HashCI: { outInfo.stages[i].stage = VK_SHADER_STAGE_VERTEX_BIT; } break;
			case "fragment"_HashCI: { outInfo.stages[i].stage = VK_SHADER_STAGE_FRAGMENT_BIT; } break;
			case "compute"_HashCI: { outInfo.stages[i].stage = VK_SHADER_STAGE_COMPUTE_BIT; } break;
			default: { BreakPoint; } break;
			}
		}

		slang::Attribute* pipelineAttr = reflection->findAttributeByName(globalSession, "PipelineState");
		if (pipelineAttr)
		{
			StringView topologyStr = pipelineAttr->getArgumentValueString(0, nullptr);
			switch (HashCI(topologyStr))
			{
			case "TriangleList"_HashCI: { outInfo.config.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; } break;
			case "TriangleStrip"_HashCI: { outInfo.config.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; } break;
			case "PointList"_HashCI: { outInfo.config.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; } break;
			case "LineList"_HashCI: { outInfo.config.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; } break;
			}

			StringView cullStr = pipelineAttr->getArgumentValueString(1, nullptr);
			switch (HashCI(cullStr))
			{
			case "None"_HashCI: { outInfo.config.cullMode = VK_CULL_MODE_NONE; } break;
			case "Front"_HashCI: { outInfo.config.cullMode = VK_CULL_MODE_FRONT_BIT; } break;
			case "Back"_HashCI: { outInfo.config.cullMode = VK_CULL_MODE_BACK_BIT; } break;
			}
		}

		componentTypes.Push(entryPoints[i].get());
	}

	Slang::ComPtr<slang::IComponentType> linkedProgram;
	SlangResult res = session->createCompositeComponentType(
		componentTypes.Data(),
		componentTypes.Size(),
		linkedProgram.writeRef(),
		diagnostics.writeRef()
	);
	LogSlangDiagnostics(diagnostics, moduleName, SLANG_FAILED(res) || !linkedProgram);
	if (SLANG_FAILED(res) || !linkedProgram) { return false; }

	Slang::ComPtr<slang::IComponentType> program;
	res = linkedProgram->link(program.writeRef(), diagnostics.writeRef());
	LogSlangDiagnostics(diagnostics, moduleName, SLANG_FAILED(res) || !program);
	if (SLANG_FAILED(res) || !program) { return false; }

	slang::ProgramLayout* programLayout = program->getLayout(0, diagnostics.writeRef());
	LogSlangDiagnostics(diagnostics, moduleName, programLayout == nullptr);
	if (!programLayout) { return false; }

	for (I32 i = 0; i < entryPointCount; ++i)
	{
		Slang::ComPtr<slang::IBlob> spirvBlob;
		res = program->getEntryPointCode(i, 0, spirvBlob.writeRef(), diagnostics.writeRef());
		LogSlangDiagnostics(diagnostics, moduleName, SLANG_FAILED(res) || !spirvBlob);
		if (SLANG_FAILED(res) || !spirvBlob) { return false; }

		U64 byteSize = spirvBlob->getBufferSize();
		U64 wordCount = byteSize / sizeof(U32);
		outInfo.stages[i].spirvWords.Resize(wordCount);
		if (wordCount > 0)
		{
			std::memcpy(outInfo.stages[i].spirvWords.Data(), spirvBlob->getBufferPointer(), wordCount * sizeof(U32));
		}
	}

	U32 parameterCount = programLayout->getParameterCount();
	for (U32 i = 0; i < parameterCount; ++i)
	{
		slang::VariableLayoutReflection* variableLayout = programLayout->getParameterByIndex(i);
		ProcessSlangParameter(variableLayout, outInfo);
	}

	for (I32 i = 0; i < entryPointCount; ++i)
	{
		if (outInfo.stages[i].stage == VK_SHADER_STAGE_VERTEX_BIT)
		{
			slang::EntryPointLayout* entryLayout = programLayout->getEntryPointByIndex(i);
			U32 paramCount = entryLayout->getParameterCount();

			for (U32 p = 0; p < paramCount; ++p)
			{
				slang::VariableLayoutReflection* varLayout = entryLayout->getParameterByIndex(p);

				if (varLayout->getCategory() == slang::ParameterCategory::VaryingInput)
				{
					slang::TypeLayoutReflection* typeLayout = varLayout->getTypeLayout();

					if (typeLayout->getKind() == slang::TypeReflection::Kind::Struct)
					{
						U32 fieldCount = typeLayout->getFieldCount();
						U32 currentByteOffset = 0;

						for (U32 f = 0; f < fieldCount; ++f)
						{
							slang::VariableLayoutReflection* fieldLayout = typeLayout->getFieldByIndex(f);

							VkVertexInputAttributeDescription attr{};
							attr.binding = 0;
							attr.location = (U32)fieldLayout->getBindingIndex();
							attr.format = MapSlangTypeToVkFormat(fieldLayout->getTypeLayout()->getType());
							attr.offset = currentByteOffset;

							outInfo.vertexAttributes.Push(attr);
							currentByteOffset += GetVkFormatSize(attr.format);
						}

						VkVertexInputBindingDescription binding{};
						binding.binding = 0;
						binding.stride = currentByteOffset;
						binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
						outInfo.vertexBindings.Push(binding);
					}
				}
			}
		}
	}

	return true;
}

void Shader::ProcessSlangParameter(slang::VariableLayoutReflection* variableLayout, ShaderLayoutInfo& info)
{
	slang::VariableReflection* variable = variableLayout->getVariable();
	U32 attributeCount = variable->getUserAttributeCount();

	for (U32 i = 0; i < attributeCount; ++i)
	{
		slang::UserAttribute* attribute = variable->getUserAttributeByIndex(i);

		if (std::strcmp(attribute->getName(), "GlobalTextures") == 0)
		{
			info.globalTexturesSet = variableLayout->getBindingSpace();
			return;
		}
	}

	slang::ParameterCategory category = variableLayout->getCategory();
	slang::TypeLayoutReflection* typeLayout = variableLayout->getTypeLayout();

	if (category == slang::ParameterCategory::PushConstantBuffer)
	{
		info.hasPushConstant = true;
		info.pushConstantRange.stageFlags = VK_SHADER_STAGE_ALL;
		info.pushConstantRange.offset = (U32)variableLayout->getOffset();

		slang::TypeLayoutReflection* elementType = typeLayout->getElementTypeLayout();
		info.pushConstantRange.size = elementType ? (U32)elementType->getSize() : (U32)typeLayout->getSize();
		return;
	}

	if (category == slang::ParameterCategory::DescriptorTableSlot ||
		category == slang::ParameterCategory::Uniform ||
		category == slang::ParameterCategory::ShaderResource ||
		category == slang::ParameterCategory::UnorderedAccess)
	{
		VkDescriptorSetLayoutBinding binding{};
		binding.binding = variableLayout->getBindingIndex();
		binding.stageFlags = VK_SHADER_STAGE_ALL;

		slang::TypeReflection::Kind kind = typeLayout->getKind();

		if (kind == slang::TypeReflection::Kind::Array)
		{
			U32 elemCount = (U32)typeLayout->getElementCount();
			binding.descriptorCount = elemCount;

			typeLayout = typeLayout->getElementTypeLayout();
			kind = typeLayout->getKind();
		}
		else
		{
			binding.descriptorCount = 1;
		}

		if (kind == slang::TypeReflection::Kind::Resource)
		{
			slang::TypeReflection* type = typeLayout->getType();

			SlangResourceShape shape = type->getResourceShape();
			SlangResourceAccess access = type->getResourceAccess();

			if ((shape & SLANG_RESOURCE_BASE_SHAPE_MASK) == SLANG_STRUCTURED_BUFFER)
			{
				binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
			}
			else if (access == SLANG_RESOURCE_ACCESS_READ_WRITE)
			{
				binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			}
			else if ((shape & SLANG_TEXTURE_COMBINED_FLAG) != 0)
			{
				binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			}
			else
			{
				binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			}
		}
		else if (kind == slang::TypeReflection::Kind::ConstantBuffer)
		{
			binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		}

		U32 setIndex = variableLayout->getBindingSpace();
		info.setBindings[setIndex].Push(binding);
	}
}

VkFormat Shader::MapSlangTypeToVkFormat(slang::TypeReflection* type)
{
	slang::TypeReflection::Kind kind = type->getKind();
	slang::TypeReflection::ScalarType scalarType = slang::TypeReflection::ScalarType::None;
	U32 rowCount = 1;

	if (kind == slang::TypeReflection::Kind::Vector)
	{
		scalarType = type->getElementType()->getScalarType();
		rowCount = (U32)type->getElementCount();
	}
	else if (kind == slang::TypeReflection::Kind::Scalar)
	{
		scalarType = type->getScalarType();
		rowCount = 1;
	}

	if (scalarType == slang::TypeReflection::ScalarType::Float32)
	{
		if (rowCount == 1) { return VK_FORMAT_R32_SFLOAT; }
		if (rowCount == 2) { return VK_FORMAT_R32G32_SFLOAT; }
		if (rowCount == 3) { return VK_FORMAT_R32G32B32_SFLOAT; }
		if (rowCount == 4) { return VK_FORMAT_R32G32B32A32_SFLOAT; }
	}
	else if (scalarType == slang::TypeReflection::ScalarType::UInt32)
	{
		if (rowCount == 1) { return VK_FORMAT_R32_UINT; }
		if (rowCount == 2) { return VK_FORMAT_R32G32_UINT; }
		if (rowCount == 3) { return VK_FORMAT_R32G32B32_UINT; }
		if (rowCount == 4) { return VK_FORMAT_R32G32B32A32_UINT; }
	}
	else if (scalarType == slang::TypeReflection::ScalarType::Int32)
	{
		if (rowCount == 1) { return VK_FORMAT_R32_SINT; }
		if (rowCount == 2) { return VK_FORMAT_R32G32_SINT; }
		if (rowCount == 3) { return VK_FORMAT_R32G32B32_SINT; }
		if (rowCount == 4) { return VK_FORMAT_R32G32B32A32_SINT; }
	}

	return VK_FORMAT_UNDEFINED;
}

U32 Shader::GetVkFormatSize(VkFormat format)
{
	switch (format)
	{
	case VK_FORMAT_R32_SFLOAT:
	case VK_FORMAT_R32_UINT:
	case VK_FORMAT_R32_SINT: { return 4; }
	case VK_FORMAT_R32G32_SFLOAT:
	case VK_FORMAT_R32G32_UINT:
	case VK_FORMAT_R32G32_SINT: { return 8; }
	case VK_FORMAT_R32G32B32_SFLOAT:
	case VK_FORMAT_R32G32B32_UINT:
	case VK_FORMAT_R32G32B32_SINT: { return 12; }
	case VK_FORMAT_R32G32B32A32_SFLOAT:
	case VK_FORMAT_R32G32B32A32_UINT:
	case VK_FORMAT_R32G32B32A32_SINT: { return 16; }
	default: { return 0; }
	}
}

VkDescriptorSet_T* Shader::GetDescriptorSet(U32 setIndex, U32 frameIndex) const
{
	return vkDescriptorSets[setIndex][frameIndex];
}

void Shader::UpdateStorageBuffer(U32 setIndex, U32 binding, U32 frameIndex, VkBuffer_T* buffer, U64 size)
{
	VkDescriptorBufferInfo bufferInfo{};
	bufferInfo.buffer = buffer;
	bufferInfo.offset = 0;
	bufferInfo.range = size;

	VkWriteDescriptorSet descriptorWrite{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	descriptorWrite.dstSet = vkDescriptorSets[setIndex][frameIndex];
	descriptorWrite.dstBinding = binding;
	descriptorWrite.dstArrayElement = 0;
	descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	descriptorWrite.descriptorCount = 1;
	descriptorWrite.pBufferInfo = &bufferInfo;

	vkUpdateDescriptorSets(Renderer::device, 1, &descriptorWrite, 0, nullptr);
}

void Shader::UpdateStorageImage(U32 setIndex, U32 binding, U32 frameIndex, VkImageView_T* imageView)
{
	VkDescriptorImageInfo imageInfo{};
	imageInfo.imageView = imageView;
	imageInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
	imageInfo.sampler = VK_NULL_HANDLE;

	VkWriteDescriptorSet descriptorWrite{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	descriptorWrite.dstSet = vkDescriptorSets[setIndex][frameIndex];
	descriptorWrite.dstBinding = binding;
	descriptorWrite.dstArrayElement = 0;
	descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
	descriptorWrite.descriptorCount = 1;
	descriptorWrite.pImageInfo = &imageInfo;

	vkUpdateDescriptorSets(Renderer::device, 1, &descriptorWrite, 0, nullptr);
}

void Shader::UpdateSampledImage(U32 setIndex, U32 binding, U32 frameIndex, VkImageView_T* imageView, VkSampler_T* sampler)
{
	VkDescriptorType descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	if (const U32* found = descriptorBindingTypes.Get(((U64)setIndex << 32) | binding))
	{
		descriptorType = static_cast<VkDescriptorType>(*found);
	}

	VkDescriptorImageInfo imageInfo{};
	imageInfo.imageView = imageView;
	imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	imageInfo.sampler = (descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) ? VK_NULL_HANDLE : sampler;

	VkWriteDescriptorSet descriptorWrite{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	descriptorWrite.dstSet = vkDescriptorSets[setIndex][frameIndex];
	descriptorWrite.dstBinding = binding;
	descriptorWrite.dstArrayElement = 0;
	descriptorWrite.descriptorType = descriptorType;
	descriptorWrite.descriptorCount = 1;
	descriptorWrite.pImageInfo = &imageInfo;

	vkUpdateDescriptorSets(Renderer::device, 1, &descriptorWrite, 0, nullptr);
}