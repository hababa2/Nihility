#include "Renderer.hpp"
#include "RenderGraph.hpp"

#include "VulkanInclude.hpp"
#include "Nihility.hpp"
#include "Shader.hpp"
#include "UI.hpp"

#include "Core/Settings.hpp"
#include "Core/Time.hpp"
#include "Systems/Profiler.hpp"
#include "Platform/Platform.hpp"
#include "Components/Registry.hpp"
#include "Physics/Tilemap.hpp"
#include "Resources/Scene.hpp"

#include "shaders/includes/ShaderTypes.h"

#define VMA_VULKAN_VERSION 1003000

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

