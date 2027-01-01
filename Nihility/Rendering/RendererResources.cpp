#include "Renderer.hpp"

#include "VulkanInclude.hpp"
#include "Nihility.hpp"
#include "Shader.hpp"
#include "Platform/Platform.hpp"

#include "shaders/includes/ShaderTypes.h"

#define VMA_VULKAN_VERSION 1003000
#define VMA_IMPLEMENTATION

#ifdef NH_DEBUG
#define VMA_DEBUG_LOG_ENABLED 1
#define VMA_DEBUG_ALWAYS_DEDICATED_MEMORY 0
#define VMA_RECORDING_ENABLED 1
#endif

#include "vma/vk_mem_alloc.h"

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