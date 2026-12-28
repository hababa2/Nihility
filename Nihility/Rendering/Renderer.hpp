#pragma once

#include "RenderingDefines.hpp"

#include "RenderTarget.hpp"
#include "FrameArena.hpp"
#include "Instance.hpp"
#include "Device.hpp"
#include "Swapchain.hpp"
#include "Shader.hpp"
#include "Buffer.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Resources/Texture.hpp"
#include "Components/Registry.hpp"

struct SpriteData;

struct RenderPacket
{
	RenderPacket(U64 arenaSize, U64 maxSpriteCapacity);

	void PushSprite(const SpriteData& instance);
	void Clear();
	std::span<const SpriteData> GetActiveSprites() const;

	FrameArena arena;

	SpriteData* sprites;
	std::atomic<U64> spriteCount;
	U64 maxSprites;
};

struct RenderExtractor
{
public:
	RenderExtractor();

	void BeginExtraction();
	void SubmitSprite(const SpriteData& sprite);
	void FinishExtraction();
	void ClearAll();

	RenderPacket& GetWritePacket();
	const RenderPacket& GetReadPacket() const;

private:
	Array<RenderPacket, 2> bufferedPackets;

	U32 writeIndex = 0;
	U32 readIndex = 1;
};

struct VkCommandPool_T;
struct VkCommandBuffer_T;
struct VkDevice_T;
struct VkFence_T;
struct VkAllocationCallbacks;

struct WorkerCommandContext
{
	static constexpr U32 InitialSecondaryBufferCount = 4;
	static constexpr U32 SecondaryBufferGrowthStep = 4;

	VkDevice_T* vkDevice = nullptr;
	VkCommandPool_T* graphicsPools[MaxFramesInFlight]{};
	Vector<VkCommandBuffer_T*> commandBuffers[MaxFramesInFlight];

	VkCommandPool_T* transferPool = nullptr;

	U32 currentBufferIndex = 0;

	void Create(Device& device, const VkAllocationCallbacks* allocator, U32 graphicsQueueIndex, U32 transferQueueIndex, U32 preallocateCount = InitialSecondaryBufferCount);
	void Destroy(Device& device, const VkAllocationCallbacks* allocator);

	void ResetFrame(Device& device, U32 frameIndex);

	VkCommandBuffer_T* GetNextCommandBuffer(U32 frameIndex);
};

struct PointLightGPU
{
	Vector2 position;
	F32 radius;
	F32 intensity;
	Vector4 color;      // rgb + a = type (0 = Point, 1 = Spot, 2 = Directional)
	Vector2 direction;  // normalized world direction
	F32 cosInner;       // cos(innerAngle) / cos(angularRadius)
	F32 cosOuter;       // cos(outerAngle) / cos(outerAngularRadius)
};

enum VkFormat;
enum VkImageLayout;
enum VmaMemoryUsage;
struct VmaAllocation_T;
struct VmaAllocator_T;
struct VkQueue_T;
struct VkImage_T;
struct VkBuffer_T;
struct VkPipeline_T;
struct VkSemaphore_T;
struct VkDescriptorSet_T;
struct VkPipelineLayout_T;
struct VkDescriptorPool_T;
struct VkDescriptorSetLayout_T;

class NH_API Renderer
{
public:
	static void Stop();

	static Buffer CreateBuffer(U64 size, U64 usage, VmaMemoryUsage memoryUsage);
	static void DestroyBuffer(Buffer& buffer);
	static void UploadToBuffer(Buffer& dstBuffer, const void* data, U64 size, U32 threadId = 0);

	static VkDescriptorSet_T* GlobalBindlessSet();
	static U32 FrameIndex();
	static bool IsFrameActive();
	static U32 ViewportTextureId();
	static void DrawViewportGrid(VkCommandBuffer_T* cmd, Vector2 camPos, Vector2 camZoom, F32 tileSize, F32 chunkMult);

	static void SubmitSprite(const SpriteData& sprite);
	static void SubmitShadowSprite(const SpriteData& sprite);
	static void SubmitDebugSprite(const SpriteData& sprite);

	static void SetActiveCamera(Entity camera);
	static Entity ActiveCamera();
	static void ShakeActiveCamera(F32 trauma);
	static void SetActiveCameraZoom(F32 targetZoom, bool instant = false);
	static void SetActiveCameraBounds(const Vector2& minBound, const Vector2& maxBound);
	static void ClearActiveCameraBounds();

	static Vector2 ScreenToWorld(const Vector2& logicalScreenPos);
	static Vector2 WorldToScreen(const Vector2& worldPos);

	static void SetEditorLightingPreview(bool enabled);
	static bool EditorLightingPreview();
	static Vector2 GetSnappedCameraPosition(Vector2 camPos, F32 zoom);
	static Matrix4 GetViewProjectionMatrix();
	static void GetScreenWorldBounds(Vector2& outWorldMin, Vector2& outWorldSize);
	static Vector2 GetGIWorldOrigin();
	static Matrix4 GetGIWorldMatrix();
	static Vector4 RenderArea();

	static void NameAllocation(VmaAllocation_T* allocation, const WString& name);
	static void NameAllocation(VmaAllocation_T* allocation, const String& name);

	static constexpr U32 TargetRenderWidth = 1920;
	static constexpr U32 TargetRenderHeight = 1080;

	static constexpr U32 GIWorldGridWidth = 768;
	static constexpr U32 GIWorldGridHeight = 512;
	static constexpr F32 GIWorldUnitsPerTexel = 4.0f;
	static constexpr F32 GIWorldExtentX = (F32)GIWorldGridWidth * GIWorldUnitsPerTexel;
	static constexpr F32 GIWorldExtentY = (F32)GIWorldGridHeight * GIWorldUnitsPerTexel;
	static constexpr U32 GIMaxCascades = 5;
	static constexpr U32 BaseRayCount = 16;
	static constexpr F32 WallPenetrationWorld = 16.0f;

	static constexpr U32 MaxBindlessTextures = 100000;
	static constexpr U32 InvalidBindlessIndex = U32_MAX;

private:
	static bool Initialize(const StringView& name, U32 version);
	static void Shutdown();

	static bool BeginFrame();
	static void EndFrame();
	static void UpdateLightBuffer(U32 frameIndex);
	static void BindStaticGIDescriptors();
	static void RunHRC(VkCommandBuffer_T* cmd);

	static bool InitializeVma();
	static bool CreateSurfaceInfo();
	static bool CreateDescriptorSet();
	static bool CreateShaders();
	static bool CreateStorageBuffers();
	static bool CreateSynchronization();
	static bool CreateCommandBuffers();

	static void DestroyTexture(Texture& texture);

	static void DeferDestruction(Function<void()>&& function);
	static void FlushDeletionQueue();

	static void RecreateSwapchain();
	static void ComputeMemoryBarrier(VkCommandBuffer_T* cmd);
	static void TransitionImageLayout(VkCommandBuffer_T* cmd, VkImage_T* image, VkImageLayout oldLayout, VkImageLayout newLayout,
		U64 srcStageMask, U64 srcAccessMask, U64 dstStageMask, U64 dstAccessMask);
	static VkCommandBuffer_T* RecordSecondaryCommandBuffer(U32 threadId, U32 frameIndex, std::span<const SpriteData> sprites);
	static VkCommandBuffer_T* BeginSingleTimeCommands(VkCommandPool_T* commandPool);
	static bool EndSingleTimeCommands(VkCommandPool_T* commandPool, VkCommandBuffer_T* commandBuffer, VkQueue_T* queue = nullptr);
	static bool UploadTexture(std::shared_ptr<Texture> texture, void* data, U32 threadId);
	static bool ReadTextureLinearRGBA(std::shared_ptr<Texture> texture, Vector<Vector4>& outPixels);
	static bool RecreateRenderFinishedSemaphores();

	static U32 AllocateBindlessSlot();
	static void FreeBindlessSlot(U32 slot);
	static void UpdateBindlessSlot(U32 slot, VkImageView_T* imageView, VkSampler_T* sampler);

	static Instance instance;
	static Device device;
	static Swapchain swapchain;
	static Shader lightInjectionShader;
	static Shader spriteShader;
	static Shader spriteOverlayShader;
	static Shader spriteShadowShader;
	static Shader jfaInitShader;
	static Shader jfaStepShader;
	static Shader radianceCascadeShader;
	static Shader compositeShader;
	static Shader vBlurShader;
	static Shader hBlurShader;
	static Shader textureReadbackShader;

	static VkDescriptorSetLayout_T* globalBindlessSetLayout;
	static VkDescriptorPool_T* globalDescriptorPool;
	static VkDescriptorSet_T* globalBindlessSet;

	static VkDescriptorSetLayout_T* ssboSetLayout;
	static VkDescriptorSet_T* ssboDescriptorSets[MaxFramesInFlight];

	static VkBuffer_T* spriteBuffers[MaxFramesInFlight];
	static VmaAllocation_T* spriteAllocations[MaxFramesInFlight];
	static void* spriteMappedData[MaxFramesInFlight];

	static constexpr U32 MaxPointLights = 1024;
	static Buffer lightStorageBuffers[MaxFramesInFlight];
	static Vector<PointLightGPU> lightDataCache;

	static constexpr U32 UploadRingSize = 8;
	static VkCommandPool_T* primaryPools[MaxFramesInFlight];
	static VkCommandBuffer_T* primaryBuffers[MaxFramesInFlight];
	static VkCommandPool_T* uploadCommandPool;
	static VkCommandBuffer_T* uploadCommandBuffers[UploadRingSize];
	static VkFence_T* uploadFences[UploadRingSize];
	static U32 uploadRingCursor;
	static std::mutex uploadMutex;
	static std::mutex queueMutex;
	static bool deviceLost;

	static RenderTarget giMaterialTarget;
	static RenderTarget emissiveTarget;
	static RenderTarget jfaBufferA;
	static RenderTarget jfaBufferB;
	static RenderTarget rcAtlas;
	static RenderTarget giShTargets[3];
	static RenderTarget giShBlurTargets[3];
	static RenderTarget albedoTarget;
	static RenderTarget normalTarget;
	static RenderTarget postProcessA;
	static RenderTarget postProcessB;
	static RenderTarget* finalSDF;
	static Sampler nearSampler;
	static Sampler linearSampler;

	static U32 surfaceFormat;
	static U32 surfaceColorSpace;
	static U32 imageCount;
	static U32 presentMode;
	static U32 surfaceWidth;
	static U32 surfaceHeight;

	static U32 imageIndex;
	static U64 currentFrameNumber;
	static bool frameActive;
	static VkSemaphore_T* frameTimelineSemaphore;
	static VkSemaphore_T* imageAcquiredSemaphores[MaxFramesInFlight];
	static Vector<VkSemaphore_T*> renderFinishedSemaphores;

	static U32 workerThreadCount;
	static Vector<WorkerCommandContext> workerContexts;
	static RenderExtractor extractor;
	static Vector<SpriteData> shadowSprites;
	static std::mutex shadowSpritesMutex;
	static Vector<SpriteData> debugSprites;
	static std::mutex debugSpritesMutex;

	static VmaAllocator_T* vmaAllocator;
	static VkAllocationCallbacks* allocationCallbacks;

	static std::mutex bindlessMutex;
	static U32 nextBindlessSlot;
	static Vector<U32> freeBindlessSlots;

	static Vector<Function<void()>> pendingDeletions;
	static Vector<Function<void()>> deletionQueues[MaxFramesInFlight];

	static Entity activeCamera;

	static RenderTarget viewportTarget;
	static Shader gridShader;
	static bool hasViewportTarget;
	static bool editorLightingPreview;

	friend class Nihility;
	friend class Resources;
	friend class Tilemap;
	friend class ProjectManager;
	friend struct RenderTarget;
	friend class RenderGraph;
	friend struct Swapchain;
	friend struct Instance;
	friend struct Sampler;
	friend struct Device;
	friend struct Buffer;
	friend struct Shader;

	STATIC_CLASS(Renderer);
};