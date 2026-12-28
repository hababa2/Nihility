#include "Renderer.hpp"
#include "RenderGraph.hpp"

#include "VulkanInclude.hpp"
#include "Nihility.hpp"
#include "Shader.hpp"
#include "UI.hpp"

#include "Core/Settings.hpp"
#include "Core/Time.hpp"
#include "Core/Profiler.hpp"
#include "Platform/Platform.hpp"
#include "Components/Registry.hpp"
#include "Physics/Tilemap.hpp"
#include "Resources/Scene.hpp"

#include "shaders/includes/ShaderTypes.h"

#define VMA_VULKAN_VERSION 1003000
#define VMA_IMPLEMENTATION

#ifdef NH_DEBUG
#define VMA_DEBUG_LOG_ENABLED 1
#define VMA_DEBUG_ALWAYS_DEDICATED_MEMORY 0
#define VMA_RECORDING_ENABLED 1
#endif

#include "vma/vk_mem_alloc.h"
#include "enkiTS/TaskScheduler.h"

#include <algorithm>

RenderPacket::RenderPacket(U64 arenaSize, U64 maxSpriteCapacity) : arena(arenaSize), spriteCount(0), maxSprites(maxSpriteCapacity)
{
	sprites = static_cast<SpriteData*>(arena.Allocate(sizeof(SpriteData) * maxSprites, alignof(SpriteData)));
}

void RenderPacket::PushSprite(const SpriteData& instance)
{
	U64 index = spriteCount.fetch_add(1, std::memory_order_relaxed);
	if (index < maxSprites) { sprites[index] = instance; }
}

void RenderPacket::Clear()
{
	spriteCount.store(0, std::memory_order_relaxed);
}

std::span<const SpriteData> RenderPacket::GetActiveSprites() const
{
	U64 count = spriteCount.load(std::memory_order_relaxed);
	if (count > maxSprites) { count = maxSprites; }
	return { sprites, count };
}

RenderExtractor::RenderExtractor() : bufferedPackets{ RenderPacket(Megabytes(16), 50000), RenderPacket(Megabytes(16), 50000) } {}

void RenderExtractor::BeginExtraction()
{
	std::swap(writeIndex, readIndex);

	GetWritePacket().Clear();
}

void RenderExtractor::SubmitSprite(const SpriteData& sprite)
{
	GetWritePacket().PushSprite(sprite);
}

void RenderExtractor::FinishExtraction()
{
	U64 currentCount = GetWritePacket().spriteCount.load(std::memory_order_relaxed);
	if (currentCount > GetWritePacket().maxSprites) { currentCount = GetWritePacket().maxSprites; }
	SpriteData* currentSprites = GetWritePacket().sprites;

	std::sort(currentSprites, currentSprites + currentCount,
		[](const SpriteData& a, const SpriteData& b)
	{
		return a.zIndex < b.zIndex;
	});
}

void RenderExtractor::ClearAll()
{
	bufferedPackets[0].Clear();
	bufferedPackets[1].Clear();
}

RenderPacket& RenderExtractor::GetWritePacket() { return bufferedPackets[writeIndex]; }
const RenderPacket& RenderExtractor::GetReadPacket() const { return bufferedPackets[readIndex]; }

void WorkerCommandContext::Create(Device& device, const VkAllocationCallbacks* allocator, U32 graphicsQueueIndex, U32 transferQueueIndex, U32 preallocateCount)
{
	vkDevice = static_cast<VkDevice>(device);

	VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	poolInfo.queueFamilyIndex = graphicsQueueIndex;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		vkCreateCommandPool(device, &poolInfo, allocator, &graphicsPools[i]);

		if (preallocateCount > 0)
		{
			commandBuffers[i].Resize(preallocateCount);
			VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			allocInfo.commandPool = graphicsPools[i];
			allocInfo.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
			allocInfo.commandBufferCount = preallocateCount;

			vkAllocateCommandBuffers(device, &allocInfo, commandBuffers[i].Data());
		}
	}

	poolInfo.queueFamilyIndex = transferQueueIndex;

	vkCreateCommandPool(device, &poolInfo, allocator, &transferPool);
}

void WorkerCommandContext::Destroy(Device& device, const VkAllocationCallbacks* allocator)
{
	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		commandBuffers[i].Clear();
		vkDestroyCommandPool(device, graphicsPools[i], allocator);
		graphicsPools[i] = VK_NULL_HANDLE;
	}
	vkDestroyCommandPool(device, transferPool, allocator);
	transferPool = VK_NULL_HANDLE;
	vkDevice = nullptr;
}

void WorkerCommandContext::ResetFrame(Device& device, U32 frameIndex)
{
	vkResetCommandPool(device, graphicsPools[frameIndex], 0);
	currentBufferIndex = 0;
}

VkCommandBuffer_T* WorkerCommandContext::GetNextCommandBuffer(U32 frameIndex)
{
	if (currentBufferIndex >= commandBuffers[frameIndex].Size())
	{
		const U64 oldSize = commandBuffers[frameIndex].Size();
		commandBuffers[frameIndex].Resize(oldSize + SecondaryBufferGrowthStep);

		VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		allocInfo.commandPool = graphicsPools[frameIndex];
		allocInfo.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
		allocInfo.commandBufferCount = SecondaryBufferGrowthStep;

		vkAllocateCommandBuffers(vkDevice, &allocInfo, commandBuffers[frameIndex].Data() + oldSize);
	}
	return commandBuffers[frameIndex][currentBufferIndex++];
}

Instance Renderer::instance;
Device Renderer::device;
Swapchain Renderer::swapchain;
Shader Renderer::lightInjectionShader;
Shader Renderer::spriteShader;
Shader Renderer::spriteOverlayShader;
Shader Renderer::spriteShadowShader;
Shader Renderer::jfaInitShader;
Shader Renderer::jfaStepShader;
Shader Renderer::radianceCascadeShader;
Shader Renderer::compositeShader;
Shader Renderer::vBlurShader;
Shader Renderer::hBlurShader;
Shader Renderer::textureReadbackShader;

VkDescriptorSetLayout Renderer::globalBindlessSetLayout;
VkDescriptorPool Renderer::globalDescriptorPool;
VkDescriptorSet_T* Renderer::globalBindlessSet;

VkDescriptorSetLayout Renderer::ssboSetLayout;
VkDescriptorSet Renderer::ssboDescriptorSets[MaxFramesInFlight];

VkBuffer Renderer::spriteBuffers[MaxFramesInFlight];
VmaAllocation Renderer::spriteAllocations[MaxFramesInFlight];
void* Renderer::spriteMappedData[MaxFramesInFlight];

Buffer Renderer::lightStorageBuffers[MaxFramesInFlight];
Vector<PointLightGPU> Renderer::lightDataCache;

VkCommandPool_T* Renderer::primaryPools[MaxFramesInFlight];
VkCommandBuffer_T* Renderer::primaryBuffers[MaxFramesInFlight];
VkCommandPool_T* Renderer::uploadCommandPool = nullptr;
VkCommandBuffer_T* Renderer::uploadCommandBuffers[Renderer::UploadRingSize]{};
VkFence_T* Renderer::uploadFences[Renderer::UploadRingSize]{};
U32 Renderer::uploadRingCursor = 0;
std::mutex Renderer::uploadMutex;
std::mutex Renderer::queueMutex;
bool Renderer::deviceLost = false;

RenderTarget Renderer::giMaterialTarget;
RenderTarget Renderer::emissiveTarget;
RenderTarget Renderer::jfaBufferA;
RenderTarget Renderer::jfaBufferB;
RenderTarget Renderer::rcAtlas;
RenderTarget Renderer::giShTargets[3];
RenderTarget Renderer::giShBlurTargets[3];
RenderTarget Renderer::albedoTarget;
RenderTarget Renderer::normalTarget;
RenderTarget* Renderer::finalSDF;
Sampler Renderer::nearSampler;
Sampler Renderer::linearSampler;

U32 Renderer::surfaceFormat;
U32 Renderer::surfaceColorSpace;
U32 Renderer::imageCount;
U32 Renderer::presentMode;
U32 Renderer::surfaceWidth;
U32 Renderer::surfaceHeight;

U32 Renderer::imageIndex = 0;
U64 Renderer::currentFrameNumber = 1;
bool Renderer::frameActive = false;
VkSemaphore Renderer::frameTimelineSemaphore;
VkSemaphore Renderer::imageAcquiredSemaphores[MaxFramesInFlight];
Vector<VkSemaphore> Renderer::renderFinishedSemaphores;

U32 Renderer::workerThreadCount;
Vector<WorkerCommandContext> Renderer::workerContexts;
RenderExtractor Renderer::extractor;
Vector<SpriteData> Renderer::shadowSprites;
std::mutex Renderer::shadowSpritesMutex;
Vector<SpriteData> Renderer::debugSprites;
std::mutex Renderer::debugSpritesMutex;

VmaAllocator Renderer::vmaAllocator;
VkAllocationCallbacks* Renderer::allocationCallbacks;

std::mutex Renderer::bindlessMutex;
U32 Renderer::nextBindlessSlot = 0;
Vector<U32> Renderer::freeBindlessSlots;

Vector<Function<void()>> Renderer::pendingDeletions;
Vector<Function<void()>> Renderer::deletionQueues[MaxFramesInFlight];
static std::mutex deletionQueueMutex;

Entity Renderer::activeCamera;

RenderTarget Renderer::viewportTarget;
RenderTarget Renderer::postProcessA;
RenderTarget Renderer::postProcessB;
Shader Renderer::gridShader;
bool Renderer::hasViewportTarget = false;
bool Renderer::editorLightingPreview = false;

bool Renderer::Initialize(const StringView& name, U32 version)
{
	Logger::Trace("Initializing Renderer...");
	deviceLost = false;

	workerThreadCount = Nihility::scheduler.GetNumTaskThreads();

	if (!instance.Create(name, version)) { Logger::Fatal("Failed To Create Vulkan Instance!"); return false; }
	if (!device.Create()) { Logger::Fatal("Failed To Create Vulkan Device!"); return false; }
	if (!InitializeVma()) { Logger::Fatal("Failed To Initialize Vma!"); return false; }
	if (!CreateSurfaceInfo()) { Logger::Fatal("Failed To Create Surface Info!"); return false; }
	if (!swapchain.Create()) { Logger::Fatal("Failed To Create Swapchain!"); return false; }
	if (!Shader::Initialize()) { Logger::Fatal("Failed To Initialize Shader System!"); return false; }
	if (!CreateDescriptorSet()) { Logger::Fatal("Failed To Create Pipeline Layout!"); return false; }
	if (!CreateShaders()) { Logger::Fatal("Failed To Create Shaders!"); return false; }
	if (!CreateStorageBuffers()) { Logger::Fatal("Failed To Create Storage Buffers!"); return false; }
	if (!CreateSynchronization()) { Logger::Fatal("Failed To Create Synchronization Objects!"); return false; }
	if (!CreateCommandBuffers()) { Logger::Fatal("Failed To Create Command Buffers!"); return false; }

	nearSampler = {};
	nearSampler.filterMode = FilterMode::Point;
	nearSampler.mipMapSampleMode = MipMapSampleMode::Nearest;
	nearSampler.edgeSampleMode = EdgeSampleMode::ClampToEdge;
	nearSampler.Create();

	linearSampler = {};
	linearSampler.filterMode = FilterMode::Linear;
	linearSampler.mipMapSampleMode = MipMapSampleMode::Linear;
	linearSampler.edgeSampleMode = EdgeSampleMode::ClampToEdge;
	linearSampler.Create();

	giMaterialTarget.Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R8G8B8A8_UNORM, nearSampler, false, true);
	jfaBufferA.Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R16G16B16A16_SFLOAT, nearSampler, true, true);
	jfaBufferB.Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R16G16B16A16_SFLOAT, nearSampler, true, true);

	emissiveTarget.Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R16G16B16A16_SFLOAT, linearSampler, true, true);
	for (U32 i = 0; i < 3; ++i)
	{
		giShTargets[i].Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R16G16B16A16_SFLOAT, linearSampler, true, true);
		giShBlurTargets[i].Create(GIWorldGridWidth, GIWorldGridHeight, VK_FORMAT_R16G16B16A16_SFLOAT, linearSampler, true, true);
	}
	rcAtlas.Create(GIWorldGridWidth * BaseRayCount, GIWorldGridHeight * 2, VK_FORMAT_R16G16B16A16_SFLOAT, nearSampler, true, true);

	albedoTarget.Create(TargetRenderWidth, TargetRenderHeight, (VkFormat)surfaceFormat, nearSampler);
	normalTarget.Create(TargetRenderWidth, TargetRenderHeight, VK_FORMAT_R8G8B8A8_UNORM, nearSampler);
	postProcessA.Create(TargetRenderWidth, TargetRenderHeight, (VkFormat)surfaceFormat, linearSampler);
	postProcessB.Create(TargetRenderWidth, TargetRenderHeight, (VkFormat)surfaceFormat, linearSampler);

	RenderGraph::Initialize();

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		lightStorageBuffers[i] = Renderer::CreateBuffer(
			sizeof(PointLightGPU) * MaxPointLights,
			VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
			VMA_MEMORY_USAGE_CPU_TO_GPU
		);
	}

	BindStaticGIDescriptors();

	if (Nihility::IsEditorMode())
	{
		viewportTarget.Create(Math::Max(1u, surfaceWidth), Math::Max(1u, surfaceHeight), (VkFormat)surfaceFormat, nearSampler);
		gridShader.Create("engine://shaders/grid.slang");
		hasViewportTarget = true;
	}

	Profiler::InitializeGPU(device, device.physicalDevice.timestampPeriod, device.physicalDevice.graphicsTimestampValidBits, MaxFramesInFlight);

	return true;
}

void Renderer::Stop()
{
	if (device.vkDevice && !deviceLost)
	{
		vkDeviceWaitIdle(device);
	}
	extractor.ClearAll();
}

void Renderer::Shutdown()
{
	Logger::Trace("Shutting Down Renderer...");

	for (WorkerCommandContext& ctx : workerContexts)
	{
		ctx.Destroy(device, allocationCallbacks);
	}

	for (U32 i = 0; i < UploadRingSize; ++i)
	{
		if (uploadFences[i] != VK_NULL_HANDLE)
		{
			vkDestroyFence(device, uploadFences[i], allocationCallbacks);
			uploadFences[i] = VK_NULL_HANDLE;
		}
		uploadCommandBuffers[i] = VK_NULL_HANDLE;
	}
	uploadRingCursor = 0;

	if (uploadCommandPool != VK_NULL_HANDLE)
	{
		vkDestroyCommandPool(device, uploadCommandPool, allocationCallbacks);
		uploadCommandPool = VK_NULL_HANDLE;
	}

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		vkDestroyCommandPool(device, primaryPools[i], allocationCallbacks);
	}

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		DestroyBuffer(lightStorageBuffers[i]);
	}

	for (auto& func : pendingDeletions) { func(); }
	pendingDeletions.Clear();

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		for (auto& func : deletionQueues[i]) { func(); }
		deletionQueues[i].Clear();
	}

	giMaterialTarget.Destroy();
	emissiveTarget.Destroy();
	jfaBufferA.Destroy();
	jfaBufferB.Destroy();
	rcAtlas.Destroy();
	for (U32 i = 0; i < 3; ++i)
	{
		giShTargets[i].Destroy();
		giShBlurTargets[i].Destroy();
	}
	RenderGraph::Shutdown();
	albedoTarget.Destroy();
	normalTarget.Destroy();
	postProcessA.Destroy();
	postProcessB.Destroy();

	nearSampler.Destroy();
	linearSampler.Destroy();

	if (hasViewportTarget)
	{
		viewportTarget.Destroy();
		gridShader.Destroy();
		hasViewportTarget = false;
	}

	freeBindlessSlots.Clear();
	nextBindlessSlot = 0;

	vkDestroySemaphore(device, frameTimelineSemaphore, allocationCallbacks);

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		vkDestroySemaphore(device, imageAcquiredSemaphores[i], allocationCallbacks);
	}

	for (VkSemaphore sem : renderFinishedSemaphores)
	{
		if (sem != VK_NULL_HANDLE)
		{
			vkDestroySemaphore(device, sem, allocationCallbacks);
		}
	}
	renderFinishedSemaphores.Clear();

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		if (spriteBuffers[i] != nullptr)
		{
			vmaDestroyBuffer(vmaAllocator, spriteBuffers[i], spriteAllocations[i]);
		}
	}

	spriteShader.Destroy();
	spriteOverlayShader.Destroy();
	spriteShadowShader.Destroy();
	lightInjectionShader.Destroy();
	jfaInitShader.Destroy();
	jfaStepShader.Destroy();
	radianceCascadeShader.Destroy();
	compositeShader.Destroy();
	vBlurShader.Destroy();
	hBlurShader.Destroy();
	textureReadbackShader.Destroy();

	vkDestroyDescriptorPool(device, globalDescriptorPool, allocationCallbacks);
	vkDestroyDescriptorSetLayout(device, globalBindlessSetLayout, allocationCallbacks);

	Shader::Shutdown();

	swapchain.Destroy();

	// Final flush of any deferred destructions queued during shutdown
	{
		std::lock_guard<std::mutex> lock(deletionQueueMutex);
		for (auto& func : pendingDeletions) { func(); }
		pendingDeletions.Clear();
	}
	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		for (auto& func : deletionQueues[i]) { func(); }
		deletionQueues[i].Clear();
	}

#if defined(NH_DEBUG)
	{
		VmaTotalStatistics stats{};
		vmaCalculateStatistics(vmaAllocator, &stats);
		if (stats.total.statistics.allocationCount > 0)
		{
			C* statsString = nullptr;
			vmaBuildStatsString(vmaAllocator, &statsString, VK_TRUE);
			Logger::Error("VMA Memory Leak Dump (", stats.total.statistics.allocationCount, " leaked allocations):\n", statsString);
			vmaFreeStatsString(vmaAllocator, statsString);
		}
	}
#endif

	vmaDestroyAllocator(vmaAllocator);

	Profiler::ShutdownGPU(device);

	device.Destroy();

	instance.Destroy();
}

bool Renderer::BeginFrame()
{
	frameActive = false;
	if (deviceLost)
	{
		return false;
	}
	U64 frameIndex = currentFrameNumber % MaxFramesInFlight;

	if (Platform::Resizing())
	{
		return false;
	}

	if (Platform::Resized())
	{
		Platform::resized = false;
		RecreateSwapchain();
		return false;
	}

	if (swapchain.vkSwapchain == nullptr || surfaceWidth == 0 || surfaceHeight == 0)
	{
		RecreateSwapchain();
		return false;
	}

	if (currentFrameNumber > MaxFramesInFlight)
	{
		NH_PROFILE_CPU_SCOPE("GPU Fence Wait", ProfilerColors::Orange);
		U64 waitValue = currentFrameNumber - MaxFramesInFlight;
		VkSemaphoreWaitInfo waitInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
		waitInfo.semaphoreCount = 1;
		waitInfo.pSemaphores = &frameTimelineSemaphore;
		waitInfo.pValues = &waitValue;

		VkResult waitResult = vkWaitSemaphores(device, &waitInfo, UINT64_MAX);
		if (waitResult == VK_ERROR_DEVICE_LOST)
		{
			deviceLost = true;
			Logger::Fatal("Renderer: GPU device lost during vkWaitSemaphores.");
			Platform::Close();
			return false;
		}

		Profiler::CollectGPUFrame((U32)frameIndex);
	}

	FlushDeletionQueue();

	VkResult result = VK_SUCCESS;
	{
		NH_PROFILE_CPU_SCOPE("Acquire Swapchain", ProfilerColors::SunFlower);
		result = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, imageAcquiredSemaphores[frameIndex], nullptr, &imageIndex);
	}

	if (result == VK_ERROR_DEVICE_LOST)
	{
		deviceLost = true;
		Logger::Fatal("Renderer: GPU device lost during vkAcquireNextImageKHR.");
		Platform::Close();
		return false;
	}
	if (result == VK_ERROR_OUT_OF_DATE_KHR)
	{
		RecreateSwapchain();
		return false;
	}
	else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
	{
		Logger::Error("Failed To Acquire Swapchain Image!");
		return false;
	}

	VkValidateFR(result);

	{
		NH_PROFILE_CPU_SCOPE("Reset Cmd Pools", ProfilerColors::Concrete);
		vkResetCommandPool(device, primaryPools[frameIndex], 0);

		for (WorkerCommandContext& ctx : workerContexts)
		{
			ctx.ResetFrame(device, (U32)frameIndex);
		}
	}

	extractor.BeginExtraction();
	frameActive = true;

	return true;
}

void Renderer::EndFrame()
{
	if (deviceLost)
	{
		frameActive = false;
		return;
	}
	U64 frameIndex = currentFrameNumber % MaxFramesInFlight;
	VkCommandBuffer primaryCmd = primaryBuffers[frameIndex];

	extractor.FinishExtraction();
	const RenderPacket& renderData = extractor.GetReadPacket();
	std::span<const SpriteData> activeSprites = renderData.GetActiveSprites();
	U32 spriteCount = (U32)activeSprites.size();

	const EngineState state = SceneManager::CurrentState();
	const bool inProjectHub = (state == EngineState::ProjectHub);
	const bool editorMode = Nihility::IsEditorMode();
	const bool inEditorState = (editorMode && state == EngineState::Editor);
	const bool isEditorCanvas = (inEditorState && !editorLightingPreview);
	const U32 sceneLightCount =
		Registry::View<PointLight>().Size() +
		Registry::View<SpotLight>().Size() +
		Registry::View<DirectionalLight>().Size();
	const bool runGI = !inProjectHub && sceneLightCount > 0 && !isEditorCanvas;

	if (editorMode && hasViewportTarget && !inProjectHub && Nihility::EditorHooks().getViewportSize)
	{
		Vector2 vpSize{};
		if (Nihility::EditorHooks().getViewportSize(vpSize))
		{
			U32 width = (U32)Math::Max(1.0f, vpSize.x);
			U32 height = (U32)Math::Max(1.0f, vpSize.y);

			if (width != viewportTarget.Width() || height != viewportTarget.Height())
			{
				vkDeviceWaitIdle(device);
				viewportTarget.Recreate(width, height, (VkFormat)surfaceFormat, nearSampler);
			}
		}
	}

	if (spriteCount > 0)
	{
		NH_PROFILE_CPU_SCOPE("Sprite Upload", ProfilerColors::Emerald);
		memcpy(spriteMappedData[frameIndex], activeSprites.data(), spriteCount * sizeof(SpriteData));
	}

	U32 shadowSpriteCount = 0;
	{
		std::lock_guard<std::mutex> lock(shadowSpritesMutex);
		const U32 maxShadow = (spriteCount < 50000u) ? (50000u - spriteCount) : 0u;
		shadowSpriteCount = Math::Min(static_cast<U32>(shadowSprites.Size()), maxShadow);
		if (shadowSpriteCount > 0)
		{
			SpriteData* dst = static_cast<SpriteData*>(spriteMappedData[frameIndex]) + spriteCount;
			memcpy(dst, shadowSprites.Data(), shadowSpriteCount * sizeof(SpriteData));
		}
		shadowSprites.Clear();
	}

	const U32 debugSpriteOffset = spriteCount + shadowSpriteCount;
	U32 debugSpriteCount = 0;
	{
		std::lock_guard<std::mutex> lock(debugSpritesMutex);
		const U32 maxDebug = (debugSpriteOffset < 50000u) ? (50000u - debugSpriteOffset) : 0u;
		debugSpriteCount = Math::Min(static_cast<U32>(debugSprites.Size()), maxDebug);
		if (debugSpriteCount > 0)
		{
			SpriteData* dst = static_cast<SpriteData*>(spriteMappedData[frameIndex]) + debugSpriteOffset;
			memcpy(dst, debugSprites.Data(), debugSpriteCount * sizeof(SpriteData));
		}
		debugSprites.Clear();
	}

	const U32 totalUploadedSprites = debugSpriteOffset + debugSpriteCount;
	if (totalUploadedSprites > 0)
	{
		vmaFlushAllocation(vmaAllocator, spriteAllocations[frameIndex], 0, totalUploadedSprites * sizeof(SpriteData));
	}

	const Matrix4 mainViewProj = GetViewProjectionMatrix();
	const Matrix4 giWorldViewProj = GetGIWorldMatrix();
	const Vector2 giWorldOrigin = GetGIWorldOrigin();
	Vector2 screenWorldMin{ 0.0f, 0.0f };
	Vector2 screenWorldSize{ (F32)TargetRenderWidth, (F32)TargetRenderHeight };
	GetScreenWorldBounds(screenWorldMin, screenWorldSize);

	auto DrawSpritesWithShader = [&](const Shader& shader, const Matrix4& viewProj, U32 countOverride = U32_MAX)
	{
		const U32 drawCount = (countOverride == U32_MAX) ? spriteCount : countOverride;
		if (drawCount == 0 || !shader.IsValid()) { return; }

		vkCmdBindPipeline(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shader.vkPipeline);
		VkDescriptorSet sets[] = { globalBindlessSet, shader.GetDescriptorSet(1, (U32)frameIndex) };
		vkCmdBindDescriptorSets(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shader.vkPipelineLayout, 0, CountOf32(sets), sets, 0, nullptr);
		vkCmdPushConstants(primaryCmd, shader.vkPipelineLayout, VK_SHADER_STAGE_ALL, 0, sizeof(Matrix4), &viewProj);
		vkCmdDraw(primaryCmd, 4, drawCount, 0, 0);
	};

	auto DrawOverlaySpriteRange = [&](const Matrix4& viewProj, U32 offset, U32 count)
	{
		if (count == 0 || !spriteOverlayShader.IsValid()) { return; }

		struct OverlayPush
		{
			Matrix4 viewProj;
			U32 spriteOffset;
			U32 pad[3]{};
		} push{ viewProj, offset };

		vkCmdBindPipeline(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spriteOverlayShader.vkPipeline);
		VkDescriptorSet sets[] = { globalBindlessSet, spriteOverlayShader.GetDescriptorSet(1, (U32)frameIndex) };
		vkCmdBindDescriptorSets(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spriteOverlayShader.vkPipelineLayout, 0, CountOf32(sets), sets, 0, nullptr);
		vkCmdPushConstants(primaryCmd, spriteOverlayShader.vkPipelineLayout, VK_SHADER_STAGE_ALL, 0, sizeof(OverlayPush), &push);
		vkCmdDraw(primaryCmd, 4, count, 0, 0);
	};

	struct CompositePushConstants
	{
		U32 albedoId;
		U32 normalId;
		U32 giShRId;
		U32 giShGId;
		U32 giShBId;
		U32 jfaId;
		U32 materialId;
		U32 lightCount;
		Vector2 screenWorldMin;
		Vector2 screenWorldSize;
		Vector2 giWorldOrigin;
		Vector2 giWorldExtent;
		F32 wallPenetrationWorld;
		F32 pad0;
	};

	auto BuildCompositePush = [&]() -> CompositePushConstants
	{
		return CompositePushConstants{
			albedoTarget.Id(),
			normalTarget.Id(),
			giShTargets[0].Id(),
			giShTargets[1].Id(),
			giShTargets[2].Id(),
			finalSDF ? finalSDF->Id() : 0u,
			giMaterialTarget.Id(),
			runGI ? sceneLightCount : 0u,
			screenWorldMin,
			screenWorldSize,
			giWorldOrigin,
			{ GIWorldExtentX, GIWorldExtentY },
			WallPenetrationWorld,
			0.0f
		};
	};

	VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(primaryCmd, &beginInfo);

	Profiler::BeginGPUFrame(primaryCmd, (U32)frameIndex);

	if (!inProjectHub)
	{
		if (runGI)
		{
			{
				NH_PROFILE_GPU_SCOPE(primaryCmd, "GI Material & Shadows", ProfilerColors::Amethyst);
				giMaterialTarget.StartRender(primaryCmd, { 0.0f, 0.0f, 0.0f, 0.0f });
				Tilemap::CreateCollisionMask(primaryCmd);
				DrawSpritesWithShader(spriteShadowShader, giWorldViewProj, spriteCount + shadowSpriteCount);
				giMaterialTarget.EndRender(primaryCmd);
			}

			RunHRC(primaryCmd);
		}

		{
			NH_PROFILE_CPU_SCOPE("Record Tilemap & Sprites", ProfilerColors::Emerald);
			NH_PROFILE_GPU_SCOPE(primaryCmd, "Tilemap & Sprites", ProfilerColors::Emerald);
			RenderTarget::StartRenderMRT(primaryCmd, albedoTarget, normalTarget);
			Tilemap::RenderTilemaps(primaryCmd);
			if (!isEditorCanvas)
			{
				DrawSpritesWithShader(spriteShader, mainViewProj);
			}
			RenderTarget::EndRenderMRT(primaryCmd, albedoTarget, normalTarget);
		}

		const bool usePostProcess = !isEditorCanvas && RenderGraph::HasActivePasses();
		const RenderTarget* finalPostTarget = nullptr;

		if (usePostProcess)
		{
			NH_PROFILE_CPU_SCOPE("Record Composite & Post", ProfilerColors::Turquoise);
			{
				NH_PROFILE_GPU_SCOPE(primaryCmd, "Composite", ProfilerColors::PeterRiver);
				postProcessA.StartRender(primaryCmd);

				vkCmdBindPipeline(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.Pipeline());
				vkCmdBindDescriptorSets(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.PipelineLayout(), 0, 1, &globalBindlessSet, 0, nullptr);

				CompositePushConstants push = BuildCompositePush();
				vkCmdPushConstants(primaryCmd, compositeShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);
				vkCmdDraw(primaryCmd, 3, 1, 0, 0);

				postProcessA.EndRender(primaryCmd);
			}

			{
				NH_PROFILE_GPU_SCOPE(primaryCmd, "Post-Process Graph", ProfilerColors::Turquoise);
				RenderGraph::RegisterNamedTarget("Albedo", &albedoTarget);
				RenderGraph::RegisterNamedTarget("Normal", &normalTarget);
				RenderGraph::RegisterNamedTarget("GI", &giShTargets[0]);
				finalPostTarget = RenderGraph::Execute(
					primaryCmd, postProcessA, postProcessB,
					albedoTarget.Id(), normalTarget.Id(), giShTargets[0].Id(), (U32)frameIndex
				);
				RenderGraph::RegisterNamedTarget("FinalPostProcess", finalPostTarget);
			}
		}

		if (editorMode && hasViewportTarget)
		{
			NH_PROFILE_CPU_SCOPE("Record Editor Viewport", ProfilerColors::BelizeHole);
			NH_PROFILE_GPU_SCOPE(primaryCmd, "Editor Viewport", ProfilerColors::BelizeHole);
			viewportTarget.StartRender(primaryCmd);

			if (usePostProcess && finalPostTarget)
			{
				RenderGraph::BlitToActiveTarget(primaryCmd, *finalPostTarget);
			}
			else
			{
				vkCmdBindPipeline(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.Pipeline());
				vkCmdBindDescriptorSets(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.PipelineLayout(), 0, 1, &globalBindlessSet, 0, nullptr);

				CompositePushConstants push = BuildCompositePush();
				vkCmdPushConstants(primaryCmd, compositeShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);

				vkCmdDraw(primaryCmd, 3, 1, 0, 0);
			}

			if (isEditorCanvas)
			{
				Tilemap::RenderCollisionDebug(primaryCmd);
				DrawOverlaySpriteRange(mainViewProj, 0, spriteCount);
				if (Nihility::EditorHooks().onRenderViewportOverlay)
				{
					Nihility::EditorHooks().onRenderViewportOverlay(primaryCmd);
				}
			}
			if (debugSpriteCount > 0)
			{
				DrawOverlaySpriteRange(mainViewProj, debugSpriteOffset, debugSpriteCount);
			}
			viewportTarget.EndRender(primaryCmd);
		}
	}

	TransitionImageLayout(primaryCmd, swapchain.images[imageIndex],
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

	if (editorMode)
	{
		VkViewport viewport{};
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = static_cast<F32>(surfaceWidth);
		viewport.height = static_cast<F32>(surfaceHeight);
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		vkCmdSetViewport(primaryCmd, 0, 1, &viewport);

		VkRect2D scissor{};
		scissor.offset = { 0, 0 };
		scissor.extent = { surfaceWidth, surfaceHeight };
		vkCmdSetScissor(primaryCmd, 0, 1, &scissor);
	}
	else
	{
		Vector4 area = Renderer::RenderArea();

		VkViewport viewport{};
		viewport.x = area.x;
		viewport.y = area.y;
		viewport.width = area.z;
		viewport.height = area.w;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		vkCmdSetViewport(primaryCmd, 0, 1, &viewport);

		VkRect2D scissor{};
		scissor.offset = { (I32)area.x, (I32)area.y };
		scissor.extent = { (U32)area.z, (U32)area.w };
		vkCmdSetScissor(primaryCmd, 0, 1, &scissor);
	}

	VkRenderingAttachmentInfo swapchainAttachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	swapchainAttachment.imageView = swapchain.imageViews[imageIndex];
	swapchainAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	swapchainAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	swapchainAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	swapchainAttachment.clearValue = { { 0.0116f, 0.0116f, 0.0137f, 1.0f } };

	VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
	renderingInfo.renderArea = { 0, 0, surfaceWidth, surfaceHeight };
	renderingInfo.layerCount = 1;
	renderingInfo.colorAttachmentCount = 1;
	renderingInfo.pColorAttachments = &swapchainAttachment;
	renderingInfo.flags = 0;

	{
		NH_PROFILE_CPU_SCOPE("Record Swapchain & UI", ProfilerColors::Pomegranate);
		NH_PROFILE_GPU_SCOPE(primaryCmd, "Swapchain & UI", ProfilerColors::Pomegranate);
		vkCmdBeginRendering(primaryCmd, &renderingInfo);

		if (!editorMode && !inProjectHub)
		{
			if (RenderGraph::HasActivePasses())
			{
				const RenderTarget* srcOut = RenderGraph::GetNamedTarget("FinalPostProcess");
				if (srcOut)
				{
					RenderGraph::BlitToActiveTarget(primaryCmd, *srcOut);
				}
			}
			else
			{
				vkCmdBindPipeline(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.Pipeline());
				vkCmdBindDescriptorSets(primaryCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compositeShader.PipelineLayout(), 0, 1, &globalBindlessSet, 0, nullptr);

				CompositePushConstants push = BuildCompositePush();
				vkCmdPushConstants(primaryCmd, compositeShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);

				vkCmdDraw(primaryCmd, 3, 1, 0, 0);
			}

			if (debugSpriteCount > 0)
			{
				DrawOverlaySpriteRange(mainViewProj, debugSpriteOffset, debugSpriteCount);
			}
		}

		UI::Render(primaryCmd);

		vkCmdEndRendering(primaryCmd);
	}

	TransitionImageLayout(primaryCmd, swapchain.images[imageIndex],
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);

	Profiler::EndGPUFrame((U32)frameIndex);

	vkEndCommandBuffer(primaryCmd);

	VkCommandBufferSubmitInfo cmdSubmitInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	cmdSubmitInfo.commandBuffer = primaryCmd;

	VkSemaphoreSubmitInfo waitInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	waitInfo.semaphore = imageAcquiredSemaphores[frameIndex];
	waitInfo.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

	VkSemaphoreSubmitInfo signalPresentInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	signalPresentInfo.semaphore = renderFinishedSemaphores[imageIndex];
	signalPresentInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

	VkSemaphoreSubmitInfo signalTimelineInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	signalTimelineInfo.semaphore = frameTimelineSemaphore;
	signalTimelineInfo.value = currentFrameNumber;
	signalTimelineInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

	VkSemaphoreSubmitInfo signalInfos[] = { signalPresentInfo, signalTimelineInfo };

	VkSubmitInfo2 submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.waitSemaphoreInfoCount = 1;
	submitInfo.pWaitSemaphoreInfos = &waitInfo;
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &cmdSubmitInfo;
	submitInfo.signalSemaphoreInfoCount = 2;
	submitInfo.pSignalSemaphoreInfos = signalInfos;

	VkResult submitResult = VK_SUCCESS;
	{
		NH_PROFILE_CPU_SCOPE("Queue Submit", ProfilerColors::Carrot);
		std::lock_guard<std::mutex> queueLock(queueMutex);
		submitResult = vkQueueSubmit2(device.graphicsQueue, 1, &submitInfo, nullptr);
	}
	frameActive = false;
	if (submitResult == VK_ERROR_DEVICE_LOST)
	{
		deviceLost = true;
		Logger::Fatal("Renderer: GPU device lost during vkQueueSubmit2.");
		Platform::Close();
		return;
	}

	VkPresentInfoKHR presentInfo{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = &renderFinishedSemaphores[imageIndex];
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = &swapchain;
	presentInfo.pImageIndices = &imageIndex;

	VkResult presentResult = VK_SUCCESS;
	{
		NH_PROFILE_CPU_SCOPE("Queue Present", ProfilerColors::Pomegranate);
		std::lock_guard<std::mutex> queueLock(queueMutex);
		presentResult = vkQueuePresentKHR(device.presentQueue, &presentInfo);
	}

	if (presentResult == VK_ERROR_DEVICE_LOST)
	{
		deviceLost = true;
		Logger::Fatal("Renderer: GPU device lost during vkQueuePresentKHR.");
		Platform::Close();
		return;
	}
	else if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR || Platform::Resized())
	{
		if (!Platform::Resizing())
		{
			Platform::resized = false;
			RecreateSwapchain();
		}
	}
	else
	{
		VkValidateF(presentResult);
	}

	{
		std::lock_guard<std::mutex> lock(deletionQueueMutex);
		for (auto& func : pendingDeletions)
		{
			deletionQueues[frameIndex].Push(Move(func));
		}
		pendingDeletions.Clear();
	}

	++currentFrameNumber;
}

void Renderer::UpdateLightBuffer(U32 frameIndex)
{
	lightDataCache.Clear();

	// 1. Point lights (type = 0)
	ComponentView<PointLight> pointView = Registry::View<PointLight>();
	for (U32 i = 0; i < pointView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = pointView.GetEntity(i);
		auto [light] = pointView.Get(id);
		Transform2D transform = Registry::GetInterpolatedTransform(id);

		PointLightGPU gpuLight{};
		gpuLight.position = transform.position;
		gpuLight.radius = light.radius;
		gpuLight.intensity = light.intensity;
		gpuLight.color = Vector4(light.color, 0.0f);
		gpuLight.direction = { 1.0f, 0.0f };
		gpuLight.cosInner = -1.0f;
		gpuLight.cosOuter = -1.0f;

		lightDataCache.Push(gpuLight);
	}

	// 2. Spot / Cone lights (type = 1)
	ComponentView<SpotLight> spotView = Registry::View<SpotLight>();
	for (U32 i = 0; i < spotView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = spotView.GetEntity(i);
		auto [light] = spotView.Get(id);
		if (!light.enabled || light.intensity <= 0.001f) { continue; }
		Transform2D transform = Registry::GetInterpolatedTransform(id);

		constexpr F32 DegToRad = 3.14159265f / 180.0f;
		const F32 angleRad = transform.rotation + light.directionAngle * DegToRad;
		const F32 innerDeg = Math::Clamp(light.innerAngle, 1.0f, 89.0f);
		const F32 outerDeg = Math::Clamp(Math::Max(light.outerAngle, innerDeg + 1.0f), 2.0f, 90.0f);

		PointLightGPU gpuLight{};
		gpuLight.position = transform.position;
		gpuLight.radius = light.radius;
		gpuLight.intensity = light.intensity;
		gpuLight.color = Vector4(light.color, 1.0f);
		gpuLight.direction = { std::cos(angleRad), std::sin(angleRad) };
		gpuLight.cosInner = std::cos(innerDeg * DegToRad);
		gpuLight.cosOuter = std::cos(outerDeg * DegToRad);

		lightDataCache.Push(gpuLight);
	}

	// 3. Directional lights (type = 2)
	ComponentView<DirectionalLight> dirView = Registry::View<DirectionalLight>();
	for (U32 i = 0; i < dirView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = dirView.GetEntity(i);
		auto [light] = dirView.Get(id);
		if (!light.enabled || light.intensity <= 0.001f) { continue; }

		constexpr F32 DegToRad = 3.14159265f / 180.0f;
		const F32 angleRad = light.directionAngle * DegToRad;
		const F32 angRad = Math::Clamp(light.angularRadius, 0.5f, 45.0f) * DegToRad;
		const F32 outerRad = Math::Min(angRad * 1.6f, 65.0f * DegToRad);
		const F32 arcFraction = Math::Max(angRad / 3.14159265f, 0.03f);

		PointLightGPU gpuLight{};
		gpuLight.position = { 0.0f, 0.0f };
		gpuLight.radius = 0.0f;
		gpuLight.intensity = light.intensity * (0.28f / arcFraction);
		gpuLight.color = Vector4(light.color, 2.0f);
		gpuLight.direction = { std::cos(angleRad), std::sin(angleRad) };
		gpuLight.cosInner = std::cos(angRad);
		gpuLight.cosOuter = std::cos(outerRad);

		lightDataCache.Push(gpuLight);
	}

	if (!lightDataCache.Empty())
	{
		U64 bytesToWrite = lightDataCache.Size() * sizeof(PointLightGPU);
		Buffer& lightBuf = lightStorageBuffers[frameIndex];

		memcpy(lightBuf.mappedData, lightDataCache.Data(), bytesToWrite);

		vmaFlushAllocation(Renderer::vmaAllocator, lightBuf.allocation, 0, bytesToWrite);
	}
}

void Renderer::BindStaticGIDescriptors()
{
	// Determine which JFA ping-pong buffer holds the final SDF (deterministic from grid dims)
	const I32 maxDim = (I32)Math::Max(GIWorldGridWidth, GIWorldGridHeight);
	I32 stepSize = 1;
	while (stepSize * 2 < maxDim) { stepSize *= 2; }
	I32 isPing = 1;
	while (stepSize >= 1)
	{
		stepSize /= 2;
		isPing = (isPing == 1) ? 0 : 1;
	}
	finalSDF = !isPing ? &jfaBufferB : &jfaBufferA;

	for (U32 frameIndex = 0; frameIndex < MaxFramesInFlight; ++frameIndex)
	{
		if (lightInjectionShader.IsValid())
		{
			lightInjectionShader.UpdateStorageBuffer(0, 0, frameIndex, lightStorageBuffers[frameIndex].vkBuffer, lightStorageBuffers[frameIndex].size);
			lightInjectionShader.UpdateStorageImage(0, 1, frameIndex, emissiveTarget.imageView);
		}
		if (jfaInitShader.IsValid())
		{
			jfaInitShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			jfaInitShader.UpdateStorageImage(0, 1, frameIndex, jfaBufferA.imageView);
		}
		if (jfaStepShader.IsValid())
		{
			jfaStepShader.UpdateStorageImage(0, 0, frameIndex, jfaBufferA.imageView);
			jfaStepShader.UpdateStorageImage(0, 1, frameIndex, jfaBufferB.imageView);
		}
		if (radianceCascadeShader.IsValid())
		{
			radianceCascadeShader.UpdateSampledImage(0, 0, frameIndex, finalSDF->imageView, finalSDF->vkSampler);
			radianceCascadeShader.UpdateSampledImage(0, 1, frameIndex, emissiveTarget.imageView, emissiveTarget.vkSampler);
			radianceCascadeShader.UpdateSampledImage(0, 2, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			radianceCascadeShader.UpdateStorageImage(0, 3, frameIndex, rcAtlas.imageView);
			radianceCascadeShader.UpdateStorageImage(0, 4, frameIndex, giShTargets[0].imageView);
			radianceCascadeShader.UpdateStorageImage(0, 5, frameIndex, giShTargets[1].imageView);
			radianceCascadeShader.UpdateStorageImage(0, 6, frameIndex, giShTargets[2].imageView);
			radianceCascadeShader.UpdateStorageBuffer(0, 7, frameIndex, lightStorageBuffers[frameIndex].vkBuffer, lightStorageBuffers[frameIndex].size);
		}
		if (hBlurShader.IsValid())
		{
			hBlurShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			hBlurShader.UpdateSampledImage(0, 1, frameIndex, giShTargets[0].imageView, giShTargets[0].vkSampler);
			hBlurShader.UpdateSampledImage(0, 2, frameIndex, giShTargets[1].imageView, giShTargets[1].vkSampler);
			hBlurShader.UpdateSampledImage(0, 3, frameIndex, giShTargets[2].imageView, giShTargets[2].vkSampler);
			hBlurShader.UpdateStorageImage(0, 4, frameIndex, giShBlurTargets[0].imageView);
			hBlurShader.UpdateStorageImage(0, 5, frameIndex, giShBlurTargets[1].imageView);
			hBlurShader.UpdateStorageImage(0, 6, frameIndex, giShBlurTargets[2].imageView);
		}
		if (vBlurShader.IsValid())
		{
			vBlurShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			vBlurShader.UpdateSampledImage(0, 1, frameIndex, giShBlurTargets[0].imageView, giShBlurTargets[0].vkSampler);
			vBlurShader.UpdateSampledImage(0, 2, frameIndex, giShBlurTargets[1].imageView, giShBlurTargets[1].vkSampler);
			vBlurShader.UpdateSampledImage(0, 3, frameIndex, giShBlurTargets[2].imageView, giShBlurTargets[2].vkSampler);
			vBlurShader.UpdateStorageImage(0, 4, frameIndex, giShTargets[0].imageView);
			vBlurShader.UpdateStorageImage(0, 5, frameIndex, giShTargets[1].imageView);
			vBlurShader.UpdateStorageImage(0, 6, frameIndex, giShTargets[2].imageView);
		}
	}
}

void Renderer::RunHRC(VkCommandBuffer_T* cmd)
{
	NH_PROFILE_CPU_SCOPE("Record GI", ProfilerColors::Amethyst);
	U32 frameIndex = (U32)(currentFrameNumber % MaxFramesInFlight);

	// Re-bind static GI descriptors only if any GI shader hot-reloaded
	static VkPipeline cachedPipelines[6]{};
	if (cachedPipelines[0] != lightInjectionShader.Pipeline() ||
		cachedPipelines[1] != jfaInitShader.Pipeline() ||
		cachedPipelines[2] != jfaStepShader.Pipeline() ||
		cachedPipelines[3] != radianceCascadeShader.Pipeline() ||
		cachedPipelines[4] != hBlurShader.Pipeline() ||
		cachedPipelines[5] != vBlurShader.Pipeline())
	{
		BindStaticGIDescriptors();
		cachedPipelines[0] = lightInjectionShader.Pipeline();
		cachedPipelines[1] = jfaInitShader.Pipeline();
		cachedPipelines[2] = jfaStepShader.Pipeline();
		cachedPipelines[3] = radianceCascadeShader.Pipeline();
		cachedPipelines[4] = hBlurShader.Pipeline();
		cachedPipelines[5] = vBlurShader.Pipeline();
	}

	UpdateLightBuffer(frameIndex);

	const Vector2 giWorldOrigin = GetGIWorldOrigin();
	const U32 gridDispatchX = (GIWorldGridWidth + 15) / 16;
	const U32 gridDispatchY = (GIWorldGridHeight + 15) / 16;

	{
		NH_PROFILE_GPU_SCOPE(cmd, "Light Injection", ProfilerColors::SunFlower);
		emissiveTarget.TransitionToStorage(cmd);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightInjectionShader.Pipeline());
		VkDescriptorSet lightInjectionSet = lightInjectionShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightInjectionShader.PipelineLayout(), 0, 1, &lightInjectionSet, 0, nullptr);

		struct LightPushConstants
		{
			Vector2 giWorldOrigin;
			F32 unitsPerTexel;
			U32 count;
		} lightPush = { giWorldOrigin, GIWorldUnitsPerTexel, (U32)lightDataCache.Size() };

		vkCmdPushConstants(cmd, lightInjectionShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(lightPush), &lightPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);
	}

	I32 isPing = 1;
	{
		NH_PROFILE_GPU_SCOPE(cmd, "Jump Flood SDF", ProfilerColors::Carrot);
		jfaBufferA.TransitionToStorage(cmd);
		jfaBufferB.TransitionToStorage(cmd);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaInitShader.Pipeline());
		VkDescriptorSet initSet = jfaInitShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaInitShader.PipelineLayout(), 0, 1, &initSet, 0, nullptr);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);

		I32 maxDim = (I32)Math::Max(GIWorldGridWidth, GIWorldGridHeight);
		I32 stepSize = 1;
		while (stepSize * 2 < maxDim) { stepSize *= 2; }

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaStepShader.Pipeline());
		VkDescriptorSet stepSet = jfaStepShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaStepShader.PipelineLayout(), 0, 1, &stepSet, 0, nullptr);

		while (stepSize >= 1)
		{
			struct { I32 size; I32 ping; } jfaPush{ stepSize, isPing };
			vkCmdPushConstants(cmd, jfaStepShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(jfaPush), &jfaPush);
			vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);
			ComputeMemoryBarrier(cmd);

			stepSize /= 2;
			isPing = isPing == 1 ? 0 : 1;
		}

		jfaBufferA.TransitionToSampled(cmd);
		jfaBufferB.TransitionToSampled(cmd);
		emissiveTarget.TransitionToSampled(cmd);
	}

	{
		NH_PROFILE_GPU_SCOPE(cmd, "Radiance Cascades", ProfilerColors::Alizarin);
		rcAtlas.TransitionToStorage(cmd);
		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, radianceCascadeShader.Pipeline());

		finalSDF = !isPing ? &jfaBufferB : &jfaBufferA;

		VkDescriptorSet giSet = radianceCascadeShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, radianceCascadeShader.PipelineLayout(), 0, 1, &giSet, 0, nullptr);

		static constexpr const C* kCascadeNames[6] = {
			"RC Cascade 0", "RC Cascade 1", "RC Cascade 2",
			"RC Cascade 3", "RC Cascade 4", "RC Cascade 5"
		};
		static constexpr Color kCascadeColors[6] = {
			ProfilerColors::Alizarin, ProfilerColors::Carrot, ProfilerColors::SunFlower,
			ProfilerColors::Emerald, ProfilerColors::PeterRiver, ProfilerColors::Amethyst
		};

		for (I32 c = (I32)GIMaxCascades - 1; c >= 0; --c)
		{
			NH_PROFILE_GPU_SCOPE(cmd, kCascadeNames[c], kCascadeColors[c]);
			struct
			{
				U32 cascade;
				U32 maxCascades;
				F32 baseLength;
				F32 unitsPerTexel;
				U32 lightCount;
				U32 pad0;
				U32 pad1;
				U32 pad2;
			} rcPush = {
				(U32)c, GIMaxCascades, 2.5f, GIWorldUnitsPerTexel, (U32)lightDataCache.Size(), 0u, 0u, 0u
			};
			vkCmdPushConstants(cmd, radianceCascadeShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(rcPush), &rcPush);

			const U32 dispatchH = (GIWorldGridHeight >> c);
			// Cascades c > 0 dispatch 1 thread per (probe, ray) for full GPU occupancy & coalesced writes!
			const U32 dispatchW = (c > 0) ? (GIWorldGridWidth * BaseRayCount) : GIWorldGridWidth;

			vkCmdDispatch(cmd, (dispatchW + 15) / 16, (dispatchH + 15) / 16, 1);
			ComputeMemoryBarrier(cmd);
		}

		rcAtlas.TransitionToSampled(cmd);
	}

	{
		NH_PROFILE_GPU_SCOPE(cmd, "GI Spatial Blur", ProfilerColors::Wisteria);
		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToSampled(cmd);
			giShBlurTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, hBlurShader.Pipeline());
		VkDescriptorSet hBlurSet = hBlurShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, hBlurShader.PipelineLayout(), 0, 1, &hBlurSet, 0, nullptr);

		struct BlurPush { Vector2Int direction; } hPush = { { 1, 0 } };
		vkCmdPushConstants(cmd, hBlurShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(hPush), &hPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);

		for (U32 i = 0; i < 3; ++i)
		{
			giShBlurTargets[i].TransitionToSampled(cmd);
			giShTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, vBlurShader.Pipeline());
		VkDescriptorSet vBlurSet = vBlurShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, vBlurShader.PipelineLayout(), 0, 1, &vBlurSet, 0, nullptr);

		BlurPush vPush = { { 0, 1 } };
		vkCmdPushConstants(cmd, vBlurShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(vPush), &vPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToSampled(cmd);
		}
	}
}

bool Renderer::InitializeVma()
{
	VmaAllocatorCreateInfo allocatorInfo{
		.flags = 0,
		.physicalDevice = device.physicalDevice,
		.device = device,
		.preferredLargeHeapBlockSize = 0,
		.pAllocationCallbacks = allocationCallbacks,
		.pDeviceMemoryCallbacks = nullptr,
		.pHeapSizeLimit = nullptr,
		.pVulkanFunctions = nullptr,
		.instance = instance,
		.vulkanApiVersion = VK_API_VERSION_1_3,
		.pTypeExternalMemoryHandleTypes = nullptr
	};

	VkValidateFR(vmaCreateAllocator(&allocatorInfo, &vmaAllocator));

	return true;
}

bool Renderer::CreateSurfaceInfo()
{
	VkSurfaceCapabilitiesKHR capabilities;
	VkValidateFR(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &capabilities));

	imageCount = capabilities.minImageCount + 1;
	if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
	{
		imageCount = capabilities.maxImageCount;
	}

	if (capabilities.currentExtent.width != U32_MAX)
	{
		surfaceWidth = capabilities.currentExtent.width;
		surfaceHeight = capabilities.currentExtent.height;
	}
	else
	{
		VkExtent2D actualExtent = { 0, 0 };

		actualExtent.width = Math::Max(capabilities.minImageExtent.width, Math::Min(capabilities.maxImageExtent.width, actualExtent.width));
		actualExtent.height = Math::Max(capabilities.minImageExtent.height, Math::Min(capabilities.maxImageExtent.height, actualExtent.height));

		surfaceWidth = actualExtent.width;
		surfaceHeight = actualExtent.height;
	}

	U32 presentModeCount;
	VkValidateFR(vkGetPhysicalDeviceSurfacePresentModesKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &presentModeCount, nullptr));
	Vector<VkPresentModeKHR> presentModes(presentModeCount, {});
	VkValidateFR(vkGetPhysicalDeviceSurfacePresentModesKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &presentModeCount, presentModes.Data()));

	presentMode = VK_PRESENT_MODE_FIFO_KHR;

	if (imageCount >= 3)
	{
		for (const VkPresentModeKHR& mode : presentModes)
		{
			if (mode == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = mode; break; }
		}
	}

	U32 formatCount;
	VkValidateFR(vkGetPhysicalDeviceSurfaceFormatsKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &formatCount, nullptr));
	Vector<VkSurfaceFormatKHR> formats(formatCount, {});
	VkValidateFR(vkGetPhysicalDeviceSurfaceFormatsKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &formatCount, formats.Data()));

	Vector<VkSurfaceFormatKHR> desiredFormats = {
		{ VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
		{ VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
		{ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
		{ VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR }
	};

	for (const VkSurfaceFormatKHR& desiredFormat : desiredFormats)
	{
		for (const VkSurfaceFormatKHR& availableFormat : formats)
		{
			if (desiredFormat.format == availableFormat.format && desiredFormat.colorSpace == availableFormat.colorSpace)
			{
				surfaceFormat = desiredFormat.format;
				surfaceColorSpace = desiredFormat.colorSpace;
				return true;
			}
		}
	}

	surfaceFormat = formats[0].format;
	surfaceColorSpace = formats[0].colorSpace;
	return true;
}

bool Renderer::CreateDescriptorSet()
{
	VkDescriptorSetLayoutBinding textureBind{};
	textureBind.binding = 0;
	textureBind.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	textureBind.descriptorCount = MaxBindlessTextures;
	textureBind.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	textureBind.pImmutableSamplers = nullptr;

	VkDescriptorBindingFlags bindlessFlags =
		VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
		VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
		VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;

	VkDescriptorSetLayoutBindingFlagsCreateInfo extendedInfo{};
	extendedInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
	extendedInfo.bindingCount = 1;
	extendedInfo.pBindingFlags = &bindlessFlags;

	VkDescriptorSetLayoutCreateInfo layoutInfo{};
	layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	layoutInfo.bindingCount = 1;
	layoutInfo.pBindings = &textureBind;
	layoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
	layoutInfo.pNext = &extendedInfo;

	VkValidateFR(vkCreateDescriptorSetLayout(device, &layoutInfo, allocationCallbacks, &globalBindlessSetLayout));

	VkDescriptorPoolSize poolSizes[] = {
		{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MaxBindlessTextures + 512 },
		{ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 512 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 512 },
		{ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 512 },
	};

	VkDescriptorPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.poolSizeCount = CountOf32(poolSizes);
	poolInfo.pPoolSizes = poolSizes;
	poolInfo.maxSets = 512;
	poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;

	VkValidateFR(vkCreateDescriptorPool(device, &poolInfo, allocationCallbacks, &globalDescriptorPool));

	VkDescriptorSetAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorPool = globalDescriptorPool;
	allocInfo.descriptorSetCount = 1;
	allocInfo.pSetLayouts = &globalBindlessSetLayout;

	VkValidateFR(vkAllocateDescriptorSets(device, &allocInfo, &globalBindlessSet));

	return true;
}

bool Renderer::CreateShaders()
{
	lightInjectionShader.Create("engine://shaders/light_injection.slang");
	spriteShader.Create("engine://shaders/sprite.slang", { (VkFormat)surfaceFormat, VK_FORMAT_R8G8B8A8_UNORM }, true);
	spriteOverlayShader.Create("engine://shaders/sprite_overlay.slang");
	spriteShadowShader.Create("engine://shaders/sprite_shadow.slang", { VK_FORMAT_R8G8B8A8_UNORM }, false);
	jfaInitShader.Create("engine://shaders/jfa_init.slang");
	jfaStepShader.Create("engine://shaders/jfa_step.slang");
	radianceCascadeShader.Create("engine://shaders/radiance_cascade.slang");
	compositeShader.Create("engine://shaders/composite.slang");
	vBlurShader.Create("engine://shaders/blur.slang");
	hBlurShader.Create("engine://shaders/blur.slang");
	textureReadbackShader.Create("engine://shaders/texture_readback.slang");

	return true;
}

bool Renderer::CreateStorageBuffers()
{
	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = sizeof(SpriteData) * 50000;
	bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

	VmaAllocationCreateInfo allocCreateInfo{};
	allocCreateInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
	allocCreateInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		VmaAllocationInfo vmaInfo;
		vmaCreateBuffer(vmaAllocator, &bufferInfo, &allocCreateInfo, &spriteBuffers[i], &spriteAllocations[i], &vmaInfo);
		NameAllocation(spriteAllocations[i], "SpriteBuffer");
		spriteMappedData[i] = vmaInfo.pMappedData;

		spriteShader.UpdateStorageBuffer(1, 0, i, spriteBuffers[i], sizeof(SpriteData) * 50000);
		spriteOverlayShader.UpdateStorageBuffer(1, 0, i, spriteBuffers[i], sizeof(SpriteData) * 50000);
		spriteShadowShader.UpdateStorageBuffer(1, 0, i, spriteBuffers[i], sizeof(SpriteData) * 50000);
	}

	auto RebindSpriteBuffers = [](Shader& sh)
	{
		for (U32 i = 0; i < MaxFramesInFlight; ++i)
		{
			sh.UpdateStorageBuffer(1, 0, i, spriteBuffers[i], sizeof(SpriteData) * 50000);
		}
	};
	spriteShader.SetReloadCallback(RebindSpriteBuffers);
	spriteOverlayShader.SetReloadCallback(RebindSpriteBuffers);
	spriteShadowShader.SetReloadCallback(RebindSpriteBuffers);

	return true;
}

bool Renderer::CreateSynchronization()
{
	VkSemaphoreTypeCreateInfo typeCreateInfo{};
	typeCreateInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
	typeCreateInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	typeCreateInfo.initialValue = 0;

	VkSemaphoreCreateInfo createInfo{};
	createInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	createInfo.pNext = &typeCreateInfo;

	VkValidateFR(vkCreateSemaphore(device, &createInfo, allocationCallbacks, &frameTimelineSemaphore));

	typeCreateInfo.semaphoreType = VK_SEMAPHORE_TYPE_BINARY;

	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		VkValidateFR(vkCreateSemaphore(device, &createInfo, allocationCallbacks, &imageAcquiredSemaphores[i]));
	}

	return RecreateRenderFinishedSemaphores();
}

bool Renderer::RecreateRenderFinishedSemaphores()
{
	for (VkSemaphore sem : renderFinishedSemaphores)
	{
		if (sem != VK_NULL_HANDLE)
		{
			vkDestroySemaphore(device, sem, allocationCallbacks);
		}
	}
	renderFinishedSemaphores.Clear();

	VkSemaphoreCreateInfo createInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
	renderFinishedSemaphores.Resize(swapchain.images.Size(), VK_NULL_HANDLE);
	for (U64 i = 0; i < renderFinishedSemaphores.Size(); ++i)
	{
		VkValidateFR(vkCreateSemaphore(device, &createInfo, allocationCallbacks, &renderFinishedSemaphores[i]));
	}

	return true;
}

bool Renderer::CreateCommandBuffers()
{
	for (U32 i = 0; i < MaxFramesInFlight; ++i)
	{
		VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
		poolInfo.queueFamilyIndex = device.physicalDevice.graphicsQueueIndex;
		poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
		vkCreateCommandPool(device, &poolInfo, allocationCallbacks, &primaryPools[i]);

		VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		allocInfo.commandPool = primaryPools[i];
		allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocInfo.commandBufferCount = 1;
		vkAllocateCommandBuffers(device, &allocInfo, &primaryBuffers[i]);
	}

	VkCommandPoolCreateInfo uploadPoolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	uploadPoolInfo.queueFamilyIndex = device.physicalDevice.graphicsQueueIndex;
	uploadPoolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	VkValidateFR(vkCreateCommandPool(device, &uploadPoolInfo, allocationCallbacks, &uploadCommandPool));

	VkCommandBufferAllocateInfo uploadAllocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	uploadAllocInfo.commandPool = uploadCommandPool;
	uploadAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	uploadAllocInfo.commandBufferCount = UploadRingSize;
	VkValidateFR(vkAllocateCommandBuffers(device, &uploadAllocInfo, uploadCommandBuffers));

	VkFenceCreateInfo uploadFenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	for (U32 i = 0; i < UploadRingSize; ++i)
	{
		VkValidateFR(vkCreateFence(device, &uploadFenceInfo, allocationCallbacks, &uploadFences[i]));
	}
	uploadRingCursor = 0;

	workerContexts.Resize(workerThreadCount);
	for (WorkerCommandContext& ctx : workerContexts)
	{
		ctx.Create(device, allocationCallbacks, device.physicalDevice.graphicsQueueIndex, device.physicalDevice.transferQueueIndex);
	}

	return true;
}

void Renderer::DeferDestruction(Function<void()>&& function)
{
	std::lock_guard<std::mutex> lock(deletionQueueMutex);
	pendingDeletions.Push(Move(function));
}

void Renderer::FlushDeletionQueue()
{
	U32 frameIndex = FrameIndex();
	for (auto& func : deletionQueues[frameIndex]) { func(); }

	deletionQueues[frameIndex].Clear();
}

void Renderer::DestroyTexture(Texture& texture)
{
	U32 bindlessSlot = texture.bindlessIndex;
	VkSampler sampler = texture.sampler.vkSampler;
	VkImageView imageView = texture.imageView;
	VkImage image = texture.image;
	VmaAllocation allocation = texture.allocation;

	texture.bindlessIndex = InvalidBindlessIndex;
	texture.sampler.vkSampler = VK_NULL_HANDLE;
	texture.imageView = VK_NULL_HANDLE;
	texture.image = VK_NULL_HANDLE;
	texture.allocation = VK_NULL_HANDLE;

	if (bindlessSlot == InvalidBindlessIndex &&
		sampler == VK_NULL_HANDLE &&
		imageView == VK_NULL_HANDLE &&
		image == VK_NULL_HANDLE)
	{
		return;
	}

	DeferDestruction([bindlessSlot, sampler, imageView, image, allocation]()
	{
		if (bindlessSlot != InvalidBindlessIndex)
		{
			FreeBindlessSlot(bindlessSlot);
		}
		if (sampler != VK_NULL_HANDLE)
		{
			vkDestroySampler(device, sampler, allocationCallbacks);
		}
		if (imageView != VK_NULL_HANDLE)
		{
			vkDestroyImageView(device, imageView, allocationCallbacks);
		}
		if (image != VK_NULL_HANDLE)
		{
			vmaDestroyImage(vmaAllocator, image, allocation);
		}
	});
}

VkCommandBuffer Renderer::RecordSecondaryCommandBuffer(U32 threadId, U32 frameIndex, std::span<const SpriteData> sprites)
{
	WorkerCommandContext& context = workerContexts[threadId];
	VkCommandBuffer cmd = workerContexts[threadId].GetNextCommandBuffer(frameIndex);

	VkCommandBufferInheritanceRenderingInfo inheritanceRenderingInfo{};
	inheritanceRenderingInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO;
	inheritanceRenderingInfo.colorAttachmentCount = 1;
	inheritanceRenderingInfo.pColorAttachmentFormats = (VkFormat*)&surfaceFormat;
	inheritanceRenderingInfo.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkCommandBufferInheritanceInfo inheritanceInfo{};
	inheritanceInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
	inheritanceInfo.pNext = &inheritanceRenderingInfo;

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
	beginInfo.pInheritanceInfo = &inheritanceInfo;

	vkBeginCommandBuffer(cmd, &beginInfo);

	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spriteShader.vkPipelineLayout,
		0, 1, &globalBindlessSet, 0, nullptr);

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, spriteShader.vkPipeline);

	VkViewport viewport{};
	viewport.x = 0.0f;
	viewport.y = 0.0f;
	viewport.width = static_cast<F32>(Settings::WindowWidth());
	viewport.height = static_cast<F32>(Settings::WindowHeight());
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(cmd, 0, 1, &viewport);

	VkRect2D scissor{};
	scissor.offset = { 0, 0 };
	scissor.extent = { Settings::WindowWidth(), Settings::WindowHeight() };
	vkCmdSetScissor(cmd, 0, 1, &scissor);

	for (const SpriteData& sprite : sprites)
	{
		vkCmdPushConstants(cmd, spriteShader.vkPipelineLayout,
			VK_SHADER_STAGE_ALL,
			0, sizeof(SpriteData), &sprite);

		vkCmdDraw(cmd, 4, 1, 0, 0);
	}

	vkEndCommandBuffer(cmd);
	return cmd;
}

void Renderer::RecreateSwapchain()
{
	if (deviceLost || Platform::Resizing()) { return; }

	vkDeviceWaitIdle(device);

	CreateSurfaceInfo();
	if (surfaceWidth == 0 || surfaceHeight == 0)
	{
		return;
	}

	swapchain.Recreate();
	RecreateRenderFinishedSemaphores();
}

void Renderer::ComputeMemoryBarrier(VkCommandBuffer_T* cmd)
{
	VkMemoryBarrier2 memoryBarrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	memoryBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	memoryBarrier.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
	memoryBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	memoryBarrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

	VkDependencyInfo depInfo{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	depInfo.memoryBarrierCount = 1;
	depInfo.pMemoryBarriers = &memoryBarrier;

	vkCmdPipelineBarrier2(cmd, &depInfo);
}

void Renderer::TransitionImageLayout(VkCommandBuffer_T* cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
	U64 srcStageMask, U64 srcAccessMask, U64 dstStageMask, U64 dstAccessMask)
{
	VkImageMemoryBarrier2 barrier{};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	barrier.oldLayout = oldLayout;
	barrier.newLayout = newLayout;
	barrier.srcStageMask = srcStageMask;
	barrier.srcAccessMask = srcAccessMask;
	barrier.dstStageMask = dstStageMask;
	barrier.dstAccessMask = dstAccessMask;
	barrier.image = image;

	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	VkDependencyInfo depInfo{};
	depInfo.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	depInfo.imageMemoryBarrierCount = 1;
	depInfo.pImageMemoryBarriers = &barrier;

	vkCmdPipelineBarrier2(cmd, &depInfo);
}

VkCommandBuffer Renderer::BeginSingleTimeCommands(VkCommandPool commandPool)
{
	VkCommandBuffer commandBuffer = VK_NULL_HANDLE;

	if (commandPool == uploadCommandPool)
	{
		const U32 slot = uploadRingCursor % UploadRingSize;
		uploadRingCursor = (slot + 1) % UploadRingSize;
		commandBuffer = uploadCommandBuffers[slot];
		vkResetCommandBuffer(commandBuffer, 0);
	}
	else
	{
		VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocInfo.commandPool = commandPool;
		allocInfo.commandBufferCount = 1;
		vkAllocateCommandBuffers(device, &allocInfo, &commandBuffer);
	}

	VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	vkBeginCommandBuffer(commandBuffer, &beginInfo);

	return commandBuffer;
}

bool Renderer::EndSingleTimeCommands(VkCommandPool commandPool, VkCommandBuffer commandBuffer, VkQueue_T* queue)
{
	vkEndCommandBuffer(commandBuffer);

	if (deviceLost)
	{
		return false;
	}

	VkCommandBufferSubmitInfo cmdSubmitInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	cmdSubmitInfo.commandBuffer = commandBuffer;

	VkSubmitInfo2 submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &cmdSubmitInfo;

	const bool isPooledUpload = (commandPool == uploadCommandPool);
	VkFence fence = VK_NULL_HANDLE;
	if (isPooledUpload)
	{
		for (U32 i = 0; i < UploadRingSize; ++i)
		{
			if (uploadCommandBuffers[i] == commandBuffer)
			{
				fence = uploadFences[i];
				vkResetFences(device, 1, &fence);
				break;
			}
		}
	}

	const bool ownsFence = (fence == VK_NULL_HANDLE);
	if (ownsFence)
	{
		VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		vkCreateFence(device, &fenceInfo, allocationCallbacks, &fence);
	}

	VkQueue targetQueue = queue ? queue : device.transferQueue;
	VkResult submitRes = VK_SUCCESS;
	{
		std::lock_guard<std::mutex> queueLock(queueMutex);
		submitRes = vkQueueSubmit2(targetQueue, 1, &submitInfo, fence);
	}

	bool completed = false;
	if (submitRes == VK_SUCCESS)
	{
		VkResult waitRes = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
		if (waitRes == VK_SUCCESS)
		{
			completed = true;
		}
		else if (waitRes == VK_ERROR_DEVICE_LOST)
		{
			deviceLost = true;
			Logger::Fatal("Renderer::EndSingleTimeCommands: GPU device lost during vkWaitForFences.");
			Platform::Close();
		}
		else
		{
			Logger::Error("Renderer::EndSingleTimeCommands: vkWaitForFences failed: ", ResultString(waitRes));
		}
	}
	else
	{
		Logger::Fatal("Renderer::EndSingleTimeCommands: vkQueueSubmit2 failed: ", ResultString(submitRes));
		if (submitRes == VK_ERROR_DEVICE_LOST)
		{
			deviceLost = true;
			Platform::Close();
		}
	}

	if (ownsFence)
	{
		vkDestroyFence(device, fence, allocationCallbacks);
	}
	if (completed && !isPooledUpload)
	{
		vkFreeCommandBuffers(device, commandPool, 1, &commandBuffer);
	}
	return completed;
}

bool Renderer::UploadTexture(std::shared_ptr<Texture> texture, void* data, U32 threadId)
{
	if (deviceLost || !texture || !data || texture->size == 0)
	{
		return false;
	}

	std::lock_guard<std::mutex> uploadLock(uploadMutex);
	if (deviceLost) { return false; }

	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = texture->size;
	bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

	VmaAllocationCreateInfo allocInfo{};
	allocInfo.usage = VMA_MEMORY_USAGE_CPU_ONLY;
	allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;

	VkBuffer stagingBuffer = nullptr;
	VmaAllocation stagingAllocation = nullptr;
	VmaAllocationInfo stagingAllocInfo{};
	VkValidateFR(vmaCreateBuffer(vmaAllocator, &bufferInfo, &allocInfo, &stagingBuffer, &stagingAllocation, &stagingAllocInfo));
	NameAllocation(stagingAllocation, "StagingBuffer");

	memcpy(stagingAllocInfo.pMappedData, data, texture->size);
	vmaFlushAllocation(vmaAllocator, stagingAllocation, 0, texture->size);

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.extent.width = texture->width;
	imageInfo.extent.height = texture->height;
	imageInfo.extent.depth = 1;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = (VkFormat)texture->format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	VmaAllocationCreateInfo vmaAllocInfo{};
	vmaAllocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;

	VkResult imgRes = vmaCreateImage(vmaAllocator, &imageInfo, &vmaAllocInfo, &texture->image, &texture->allocation, nullptr);
	if (imgRes != VK_SUCCESS)
	{
		vmaDestroyBuffer(vmaAllocator, stagingBuffer, stagingAllocation);
		Logger::Error("Renderer::UploadTexture: vmaCreateImage failed: ", ResultString(imgRes));
		return false;
	}
	NameAllocation(texture->allocation, texture->name);

	VkCommandBuffer cmd = BeginSingleTimeCommands(uploadCommandPool);

	TransitionImageLayout(cmd, texture->image,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_2_NONE, 0,
		VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

	VkBufferImageCopy region{};
	region.bufferOffset = 0;
	region.bufferRowLength = 0;
	region.bufferImageHeight = 0;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = 0;
	region.imageSubresource.baseArrayLayer = 0;
	region.imageSubresource.layerCount = 1;
	region.imageOffset = { 0, 0, 0 };
	region.imageExtent = { texture->width, texture->height, 1 };

	vkCmdCopyBufferToImage(cmd, stagingBuffer, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

	TransitionImageLayout(cmd, texture->image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);

	const bool uploaded = EndSingleTimeCommands(uploadCommandPool, cmd, device.graphicsQueue);
	vmaDestroyBuffer(vmaAllocator, stagingBuffer, stagingAllocation);
	if (!uploaded)
	{
		vmaDestroyImage(vmaAllocator, texture->image, texture->allocation);
		texture->image = VK_NULL_HANDLE;
		texture->allocation = VK_NULL_HANDLE;
		return false;
	}

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = texture->image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = (VkFormat)texture->format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	VkValidateFR(vkCreateImageView(device, &viewInfo, allocationCallbacks, &texture->imageView));

	VkBorderColor vkBorder = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	switch ((U32)texture->sampler.borderColor)
	{
	case 0: case 1: vkBorder = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK; break;
	case 2: case 3: vkBorder = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK; break;
	case 4: case 5: vkBorder = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE; break;
	default:        vkBorder = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK; break;
	}

	VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	samplerInfo.magFilter = (VkFilter)texture->sampler.filterMode;
	samplerInfo.minFilter = (VkFilter)texture->sampler.filterMode;
	samplerInfo.addressModeU = (VkSamplerAddressMode)texture->sampler.edgeSampleMode;
	samplerInfo.addressModeV = (VkSamplerAddressMode)texture->sampler.edgeSampleMode;
	samplerInfo.addressModeW = (VkSamplerAddressMode)texture->sampler.edgeSampleMode;
	samplerInfo.anisotropyEnable = VK_FALSE;
	samplerInfo.maxAnisotropy = 1.0f;
	samplerInfo.borderColor = vkBorder;
	samplerInfo.unnormalizedCoordinates = VK_FALSE;
	samplerInfo.compareEnable = VK_FALSE;
	samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
	samplerInfo.mipmapMode = (VkSamplerMipmapMode)texture->sampler.mipMapSampleMode;
	samplerInfo.mipLodBias = 0.0f;
	samplerInfo.minLod = 0.0f;
	samplerInfo.maxLod = 0.0f;

	VkValidateFR(vkCreateSampler(device, &samplerInfo, allocationCallbacks, &texture->sampler));

	if (texture->bindlessIndex == InvalidBindlessIndex)
	{
		texture->bindlessIndex = AllocateBindlessSlot();
		if (texture->bindlessIndex == InvalidBindlessIndex)
		{
			DestroyTexture(*texture);
			return false;
		}
	}

	UpdateBindlessSlot(texture->bindlessIndex, texture->imageView, texture->sampler);
	return true;
}

bool Renderer::ReadTextureLinearRGBA(std::shared_ptr<Texture> texture, Vector<Vector4>& outPixels)
{
	if (deviceLost || !texture || !texture->imageView || texture->width == 0 || texture->height == 0 || !textureReadbackShader.IsValid())
	{
		return false;
	}

	std::lock_guard<std::mutex> uploadLock(uploadMutex);
	if (deviceLost) { return false; }

	const U32 w = texture->width;
	const U32 h = texture->height;
	const U64 pixelCount = (U64)w * (U64)h;
	const U64 bufferBytes = pixelCount * sizeof(Vector4);

	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = bufferBytes;
	bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

	VmaAllocationCreateInfo allocInfo{};
	allocInfo.usage = VMA_MEMORY_USAGE_GPU_TO_CPU;
	allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;

	VkBuffer readbackBuffer = VK_NULL_HANDLE;
	VmaAllocation readbackAlloc = nullptr;
	VmaAllocationInfo readbackAllocInfo{};
	if (vmaCreateBuffer(vmaAllocator, &bufferInfo, &allocInfo, &readbackBuffer, &readbackAlloc, &readbackAllocInfo) != VK_SUCCESS)
	{
		Logger::Error("Renderer::ReadTextureLinearRGBA: failed to create readback buffer.");
		return false;
	}
	NameAllocation(readbackAlloc, "TextureReadbackBuffer");

	textureReadbackShader.UpdateSampledImage(0, 0, 0, texture->imageView, nearSampler.vkSampler);
	textureReadbackShader.UpdateStorageBuffer(0, 1, 0, readbackBuffer, bufferBytes);

	VkCommandBuffer cmd = BeginSingleTimeCommands(uploadCommandPool);

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, textureReadbackShader.Pipeline());
	VkDescriptorSet set = textureReadbackShader.GetDescriptorSet(0, 0);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, textureReadbackShader.PipelineLayout(), 0, 1, &set, 0, nullptr);

	struct { U32 width; U32 height; } push{ w, h };
	vkCmdPushConstants(cmd, textureReadbackShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);
	vkCmdDispatch(cmd, (w + 15) / 16, (h + 15) / 16, 1);

	VkMemoryBarrier2 hostBarrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	hostBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	hostBarrier.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
	hostBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
	hostBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;

	VkDependencyInfo depInfo{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	depInfo.memoryBarrierCount = 1;
	depInfo.pMemoryBarriers = &hostBarrier;
	vkCmdPipelineBarrier2(cmd, &depInfo);

	const bool ok = EndSingleTimeCommands(uploadCommandPool, cmd, device.graphicsQueue);
	if (ok)
	{
		vmaInvalidateAllocation(vmaAllocator, readbackAlloc, 0, bufferBytes);
		outPixels.Resize(pixelCount);
		std::memcpy(outPixels.Data(), readbackAllocInfo.pMappedData, bufferBytes);
	}

	vmaDestroyBuffer(vmaAllocator, readbackBuffer, readbackAlloc);
	return ok;
}

U32 Renderer::AllocateBindlessSlot()
{
	std::lock_guard<std::mutex> lock(bindlessMutex);

	if (!freeBindlessSlots.Empty())
	{
		U32 slot = freeBindlessSlots.Back();
		freeBindlessSlots.Pop();
		return slot;
	}

	if (nextBindlessSlot >= MaxBindlessTextures)
	{
		Logger::Error("Renderer: global bindless descriptor table exhausted (max {})!", MaxBindlessTextures);
		return InvalidBindlessIndex;
	}

	return nextBindlessSlot++;
}

void Renderer::FreeBindlessSlot(U32 slot)
{
	if (slot == InvalidBindlessIndex || slot >= MaxBindlessTextures) { return; }

	std::lock_guard<std::mutex> lock(bindlessMutex);
	freeBindlessSlots.Push(slot);
}

void Renderer::UpdateBindlessSlot(U32 slot, VkImageView_T* imageView, VkSampler_T* sampler)
{
	if (slot == InvalidBindlessIndex || slot >= MaxBindlessTextures) { return; }

	std::lock_guard<std::mutex> lock(bindlessMutex);

	VkDescriptorImageInfo descriptorImageInfo{};
	descriptorImageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	descriptorImageInfo.imageView = imageView;
	descriptorImageInfo.sampler = sampler;

	VkWriteDescriptorSet descriptorWrite{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
	descriptorWrite.dstSet = globalBindlessSet;
	descriptorWrite.dstBinding = 0;
	descriptorWrite.dstArrayElement = slot;
	descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	descriptorWrite.descriptorCount = 1;
	descriptorWrite.pImageInfo = &descriptorImageInfo;

	vkUpdateDescriptorSets(device, 1, &descriptorWrite, 0, nullptr);
}

Buffer Renderer::CreateBuffer(U64 size, U64 usage, VmaMemoryUsage memoryUsage)
{
	Buffer buffer{};
	buffer.size = size;

	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = size;
	bufferInfo.usage = (VkBufferUsageFlags)usage;

	VmaAllocationCreateInfo allocInfo{};
	allocInfo.usage = memoryUsage;

	if (memoryUsage == VMA_MEMORY_USAGE_AUTO_PREFER_HOST || memoryUsage == VMA_MEMORY_USAGE_CPU_TO_GPU)
	{
		allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
	}

	VmaAllocationInfo vmaInfo{};
	vmaCreateBuffer(vmaAllocator, &bufferInfo, &allocInfo, &buffer.vkBuffer, &buffer.allocation, &vmaInfo);
	NameAllocation(buffer.allocation, "Buffer");

	buffer.mappedData = vmaInfo.pMappedData;

	return buffer;
}

void Renderer::DestroyBuffer(Buffer& buffer)
{
	if (buffer.vkBuffer == nullptr) { return; }

	VkBuffer vkBuf = buffer.vkBuffer;
	VmaAllocation alloc = buffer.allocation;

	DeferDestruction([vkBuf, alloc]()
	{
		vmaDestroyBuffer(vmaAllocator, vkBuf, alloc);
	});

	buffer.vkBuffer = nullptr;
	buffer.allocation = nullptr;
}

void Renderer::UploadToBuffer(Buffer& dstBuffer, const void* data, U64 size, U32 threadId)
{
	WorkerCommandContext& context = workerContexts[threadId];

	Buffer stagingBuffer = CreateBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU);
	stagingBuffer.Write(data, size);

	VkCommandBuffer cmd = BeginSingleTimeCommands(context.transferPool);

	VkBufferCopy copyRegion{};
	copyRegion.size = size;
	vkCmdCopyBuffer(cmd, stagingBuffer.vkBuffer, dstBuffer.vkBuffer, 1, &copyRegion);

	EndSingleTimeCommands(context.transferPool, cmd);

	DestroyBuffer(stagingBuffer);
}

VkDescriptorSet_T* Renderer::GlobalBindlessSet()
{
	return globalBindlessSet;
}

U32 Renderer::FrameIndex()
{
	return currentFrameNumber % MaxFramesInFlight;
}

bool Renderer::IsFrameActive()
{
	return frameActive;
}

U32 Renderer::ViewportTextureId()
{
	return hasViewportTarget ? viewportTarget.Id() : InvalidBindlessIndex;
}

void Renderer::DrawViewportGrid(VkCommandBuffer_T* cmd, Vector2 camPos, Vector2 camZoom, F32 tileSize, F32 chunkMult)
{
	if (!hasViewportTarget || !gridShader.IsValid()) { return; }

	Vector4 area = Renderer::RenderArea();
	if (area.z <= 0.0f) { return; }

	const F32 safeZoomX = Math::Max(0.05f, camZoom.x);
	const F32 safeZoomY = Math::Max(0.05f, camZoom.y);

	GridPushConstants pc{};
	pc.camPos = GetSnappedCameraPosition(camPos, safeZoomX);
	pc.camZoom = Vector2(1.0f / safeZoomX, 1.0f / safeZoomY);
	pc.offset = Vector2(area.x, area.y);
	pc.scale = (F32)TargetRenderWidth / area.z;
	pc.tileSize = tileSize;
	pc.chunkMult = chunkMult;

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gridShader.Pipeline());
	vkCmdPushConstants(cmd, gridShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(GridPushConstants), &pc);
	vkCmdDraw(cmd, 6, 1, 0, 0);
}

void Renderer::SubmitSprite(const SpriteData& sprite)
{
	extractor.SubmitSprite(sprite);
}

void Renderer::SubmitShadowSprite(const SpriteData& sprite)
{
	std::lock_guard<std::mutex> lock(shadowSpritesMutex);
	shadowSprites.Push(sprite);
}

void Renderer::SubmitDebugSprite(const SpriteData& sprite)
{
	std::lock_guard<std::mutex> lock(debugSpritesMutex);
	debugSprites.Push(sprite);
}

void Renderer::SetActiveCamera(Entity camera)
{
	activeCamera = camera;
}

Entity Renderer::ActiveCamera()
{
	return activeCamera;
}

void Renderer::ShakeActiveCamera(F32 trauma)
{
	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()) && Registry::HasComponent<Camera>(activeCamera.Id()))
	{
		Registry::GetComponent<Camera>(activeCamera.Id()).AddShake(trauma);
	}
}

void Renderer::SetActiveCameraZoom(F32 targetZoom, bool instant)
{
	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()) && Registry::HasComponent<Camera>(activeCamera.Id()))
	{
		Camera& cam = Registry::GetComponent<Camera>(activeCamera.Id());
		cam.SetZoom(targetZoom, instant);
		if (instant)
		{
			const F32 unitPx = Math::Max(1.0f, Tilemap::UnitSize());
			const F32 viewH = Math::Clamp(cam.orthoHeight, 1.0f, 200.0f);
			const F32 effZoom = Math::Max(0.05f, (static_cast<F32>(TargetRenderHeight) / (viewH * unitPx)) * cam.zoom);
			Registry::GetTransform(activeCamera.Id()).scale = { effZoom, effZoom };
		}
	}
}

void Renderer::SetActiveCameraBounds(const Vector2& minBound, const Vector2& maxBound)
{
	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()) && Registry::HasComponent<Camera>(activeCamera.Id()))
	{
		Registry::GetComponent<Camera>(activeCamera.Id()).SetBounds(minBound, maxBound);
	}
}

void Renderer::ClearActiveCameraBounds()
{
	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()) && Registry::HasComponent<Camera>(activeCamera.Id()))
	{
		Registry::GetComponent<Camera>(activeCamera.Id()).ClearBounds();
	}
}

Vector2 Renderer::ScreenToWorld(const Vector2& logicalScreenPos)
{
	Vector2 worldMin{ 0.0f, 0.0f };
	Vector2 worldSize{ (F32)TargetRenderWidth, (F32)TargetRenderHeight };
	GetScreenWorldBounds(worldMin, worldSize);
	return worldMin + (logicalScreenPos / Vector2((F32)TargetRenderWidth, (F32)TargetRenderHeight)) * worldSize;
}

Vector2 Renderer::WorldToScreen(const Vector2& worldPos)
{
	Vector2 worldMin{ 0.0f, 0.0f };
	Vector2 worldSize{ (F32)TargetRenderWidth, (F32)TargetRenderHeight };
	GetScreenWorldBounds(worldMin, worldSize);
	if (worldSize.x <= 1e-5f || worldSize.y <= 1e-5f) { return { 0.0f, 0.0f }; }
	return ((worldPos - worldMin) / worldSize) * Vector2((F32)TargetRenderWidth, (F32)TargetRenderHeight);
}

void Renderer::SetEditorLightingPreview(bool enabled)
{
	editorLightingPreview = enabled;
}

bool Renderer::EditorLightingPreview()
{
	return editorLightingPreview;
}

Vector2 Renderer::GetSnappedCameraPosition(Vector2 camPos, F32 zoom)
{
	const F32 safeZoom = Math::Max(0.05f, zoom);
	return Math::Round(camPos * safeZoom) / safeZoom;
}

Matrix4 Renderer::GetViewProjectionMatrix()
{
	Matrix4 viewMatrix = Matrix4(1.0f);

	F32 width = (F32)TargetRenderWidth;
	F32 height = (F32)TargetRenderHeight;

	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()))
	{
		const bool inEditorState = (Nihility::IsEditorMode() && SceneManager::CurrentState() == EngineState::Editor);
		const bool isEditorCam = (inEditorState && !editorLightingPreview);
		const Transform2D camTrans = (!isEditorCam && Registry::GetParent(activeCamera.Id()) != U32_MAX)
			? (inEditorState ? Registry::GetWorldTransform(activeCamera.Id()) : Registry::GetInterpolatedTransform(activeCamera.Id()))
			: Registry::GetTransform(activeCamera.Id());

		F32 zoom = Math::Max(0.05f, camTrans.scale.x);
		Vector2 shakeOffset{ 0.0f, 0.0f };
		F32 shakeAngle = 0.0f;

		if (!isEditorCam && Registry::HasComponent<Camera>(activeCamera.Id()))
		{
			const Camera& cam = Registry::GetComponent<Camera>(activeCamera.Id());
			if (inEditorState)
			{
				const F32 unitPx = Math::Max(1.0f, Tilemap::UnitSize());
				const F32 orthoH = Math::Clamp(cam.orthoHeight, 1.0f, 200.0f);
				const F32 baseScale = static_cast<F32>(TargetRenderHeight) / (orthoH * unitPx);
				zoom = Math::Max(0.05f, baseScale * Math::Clamp(cam.targetZoom, 0.1f, 8.0f));
			}
			else
			{
				shakeOffset = cam.currentShakeOffset;
				shakeAngle = cam.currentShakeAngle;
			}
		}

		Vector2 snappedPos = GetSnappedCameraPosition(camTrans.position + shakeOffset, zoom);

		Vector2 halfScreen = isEditorCam
			? Vector2(0.0f)
			: Vector2(width, height) / 2.0f;

		viewMatrix = Matrix4::Translate(Matrix4(1.0f), Vector3(halfScreen, 0.0f));
		if (shakeAngle != 0.0f)
		{
			viewMatrix = Matrix4::RotateRadians(viewMatrix, shakeAngle, Vector3(0.0f, 0.0f, 1.0f));
		}
		viewMatrix = Matrix4::Scale(viewMatrix, Vector3(zoom, zoom, 1.0f));
		viewMatrix = Matrix4::Translate(viewMatrix, Vector3(-snappedPos, 0.0f));
	}

	Matrix4 projection = Matrix4::Orthographic(0.0f, width, 0.0f, height, -1.0f, 1.0f);
	return projection * viewMatrix;
}

void Renderer::GetScreenWorldBounds(Vector2& outWorldMin, Vector2& outWorldSize)
{
	const F32 width = (F32)TargetRenderWidth;
	const F32 height = (F32)TargetRenderHeight;

	if (activeCamera.Valid() && Registry::IsAlive(activeCamera.Id()))
	{
		const bool inEditorState = (Nihility::IsEditorMode() && SceneManager::CurrentState() == EngineState::Editor);
		const bool isEditorCam = (inEditorState && !editorLightingPreview);
		const Transform2D camTrans = (!isEditorCam && Registry::GetParent(activeCamera.Id()) != U32_MAX)
			? (inEditorState ? Registry::GetWorldTransform(activeCamera.Id()) : Registry::GetInterpolatedTransform(activeCamera.Id()))
			: Registry::GetTransform(activeCamera.Id());

		F32 zoom = Math::Max(0.05f, camTrans.scale.x);
		Vector2 shakeOffset{ 0.0f, 0.0f };
		if (!isEditorCam && Registry::HasComponent<Camera>(activeCamera.Id()))
		{
			const Camera& cam = Registry::GetComponent<Camera>(activeCamera.Id());
			if (inEditorState)
			{
				const F32 unitPx = Math::Max(1.0f, Tilemap::UnitSize());
				const F32 orthoH = Math::Clamp(cam.orthoHeight, 1.0f, 200.0f);
				const F32 baseScale = static_cast<F32>(TargetRenderHeight) / (orthoH * unitPx);
				zoom = Math::Max(0.05f, baseScale * Math::Clamp(cam.targetZoom, 0.1f, 8.0f));
			}
			else
			{
				shakeOffset = cam.currentShakeOffset;
			}
		}

		Vector2 snappedPos = GetSnappedCameraPosition(camTrans.position + shakeOffset, zoom);
		Vector2 halfScreen = isEditorCam
			? Vector2(0.0f)
			: Vector2(width, height) * 0.5f;

		outWorldMin = snappedPos - halfScreen / zoom;
		outWorldSize = Vector2(width, height) / zoom;
		return;
	}

	outWorldMin = { 0.0f, 0.0f };
	outWorldSize = { width, height };
}

Vector2 Renderer::GetGIWorldOrigin()
{
	Vector2 screenMin{ 0.0f, 0.0f };
	Vector2 screenSize{ (F32)TargetRenderWidth, (F32)TargetRenderHeight };
	GetScreenWorldBounds(screenMin, screenSize);

	Vector2 center = screenMin + screenSize * 0.5f;
	constexpr F32 snapWorld = (F32)(1u << (GIMaxCascades - 1)) * GIWorldUnitsPerTexel;
	Vector2 rawOrigin = center - Vector2(GIWorldExtentX * 0.5f, GIWorldExtentY * 0.5f);
	return Math::FloorF(rawOrigin / snapWorld) * snapWorld;
}

Matrix4 Renderer::GetGIWorldMatrix()
{
	Vector2 origin = GetGIWorldOrigin();
	return Matrix4::Orthographic(origin.x, origin.x + GIWorldExtentX, origin.y, origin.y + GIWorldExtentY, -1.0f, 1.0f);
}

Vector4 Renderer::RenderArea()
{
	static constexpr F32 targetAspectRatio = 16.0f / 9.0f;
	F32 width = (F32)Math::Max(1u, surfaceWidth);
	F32 height = (F32)Math::Max(1u, surfaceHeight);

	if (Nihility::IsEditorMode() && Nihility::EditorHooks().getViewportSize)
	{
		Vector2 vpSize{};
		if (Nihility::EditorHooks().getViewportSize(vpSize))
		{
			width = Math::Max(1.0f, Math::FloorF(vpSize.x));
			height = Math::Max(1.0f, Math::FloorF(vpSize.y));
		}
	}

	F32 currentAspectRatio = width / height;

	F32 viewWidth = width;
	F32 viewHeight = height;
	F32 offsetX = 0.0f;
	F32 offsetY = 0.0f;

	if (currentAspectRatio > targetAspectRatio)
	{
		viewWidth = Math::Max(1.0f, Math::FloorF(height * targetAspectRatio));
		offsetX = Math::FloorF((width - viewWidth) * 0.5f);
	}
	else
	{
		viewHeight = Math::Max(1.0f, Math::FloorF(width / targetAspectRatio));
		offsetY = Math::FloorF((height - viewHeight) * 0.5f);
	}

	return { offsetX, offsetY, viewWidth, viewHeight };
}

void Renderer::NameAllocation(VmaAllocation_T* allocation, const WString& name)
{
#ifdef NH_DEBUG
	vmaSetAllocationName(vmaAllocator, allocation, ConvertString<C>(name).CStr());
#endif
}

void Renderer::NameAllocation(VmaAllocation_T* allocation, const String& name)
{
#ifdef NH_DEBUG
	vmaSetAllocationName(vmaAllocator, allocation, name.CStr());
#endif
}