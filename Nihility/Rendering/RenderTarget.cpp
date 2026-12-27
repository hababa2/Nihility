#include "RenderTarget.hpp"

#include "VulkanInclude.hpp"
#include "Renderer.hpp"

#include "vma/vk_mem_alloc.h"

void RenderTarget::Create(U32 width, U32 height, VkFormat format, Sampler sampler, bool storage, bool ignoreAspect)
{
	static U32 targetCounter = 0;
	String targetName(FORMAT, "Render_Target_", targetCounter++);

	this->width = width;
	this->height = height;
	this->storage = storage;
	this->ignoreAspect = ignoreAspect;

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.extent = { width, height, 1 };
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;

	if (storage) { imageInfo.usage |= VK_IMAGE_USAGE_STORAGE_BIT; }

	VmaAllocationCreateInfo allocInfo{};
	allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
	allocInfo.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

	VkResult imgRes = vmaCreateImage(Renderer::vmaAllocator, &imageInfo, &allocInfo, &image, &allocation, nullptr);
	if (imgRes != VK_SUCCESS)
	{
		Logger::Fatal("RenderTarget::Create: vmaCreateImage failed (", width, "x", height, "): ", ResultString(imgRes));
		return;
	}
	Renderer::NameAllocation(allocation, targetName);

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	VkValidateF(vkCreateImageView(Renderer::device, &viewInfo, Renderer::allocationCallbacks, &imageView));

	if (sampler.vkSampler)
	{
		vkSampler = sampler.vkSampler;
		externalSampler = true;
	}
	else
	{
		VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		samplerInfo.magFilter = VK_FILTER_LINEAR;
		samplerInfo.minFilter = VK_FILTER_LINEAR;
		samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.anisotropyEnable = VK_FALSE;
		samplerInfo.maxAnisotropy = 1.0f;
		samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
		samplerInfo.unnormalizedCoordinates = VK_FALSE;
		samplerInfo.compareEnable = VK_FALSE;
		samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
		samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
		samplerInfo.mipLodBias = 0.0f;
		samplerInfo.minLod = 0.0f;
		samplerInfo.maxLod = 0.0f;

		vkCreateSampler(Renderer::device, &samplerInfo, Renderer::allocationCallbacks, &vkSampler);
	}

	this->id = Renderer::AllocateBindlessSlot();

	Renderer::UpdateBindlessSlot(this->id, imageView, vkSampler);
}

void RenderTarget::Recreate(U32 width, U32 height, VkFormat format, Sampler sampler, bool storage, bool ignoreAspect)
{
	this->width = width;
	this->height = height;
	this->storage = storage;
	this->ignoreAspect = ignoreAspect;

	if (imageView != VK_NULL_HANDLE)
	{
		vkDestroyImageView(Renderer::device, imageView, Renderer::allocationCallbacks);
		imageView = VK_NULL_HANDLE;
	}
	if (image != VK_NULL_HANDLE)
	{
		vmaDestroyImage(Renderer::vmaAllocator, image, allocation);
		image = VK_NULL_HANDLE;
		allocation = VK_NULL_HANDLE;
	}

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.extent = { width, height, 1 };
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;

	if (storage) { imageInfo.usage |= VK_IMAGE_USAGE_STORAGE_BIT; }

	VmaAllocationCreateInfo allocInfo{};
	allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
	allocInfo.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

	VkResult imgRes = vmaCreateImage(Renderer::vmaAllocator, &imageInfo, &allocInfo, &image, &allocation, nullptr);
	if (imgRes != VK_SUCCESS)
	{
		Logger::Fatal("RenderTarget::Recreate: vmaCreateImage failed (", width, "x", height, "): ", ResultString(imgRes));
		return;
	}
	Renderer::NameAllocation(allocation, "RenderTarget");

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	VkValidateF(vkCreateImageView(Renderer::device, &viewInfo, Renderer::allocationCallbacks, &imageView));

	if (sampler.vkSampler)
	{
		vkSampler = sampler.vkSampler;
		externalSampler = true;
	}

	Renderer::UpdateBindlessSlot(id, imageView, vkSampler);
}

void RenderTarget::Destroy()
{
	if (id != Renderer::InvalidBindlessIndex)
	{
		Renderer::FreeBindlessSlot(id);
		id = Renderer::InvalidBindlessIndex;
	}

	if (!externalSampler && vkSampler != VK_NULL_HANDLE)
	{
		vkDestroySampler(Renderer::device, vkSampler, Renderer::allocationCallbacks);
		vkSampler = VK_NULL_HANDLE;
	}

	if (imageView != VK_NULL_HANDLE)
	{
		vkDestroyImageView(Renderer::device, imageView, Renderer::allocationCallbacks);
		imageView = VK_NULL_HANDLE;
	}

	if (image != VK_NULL_HANDLE)
	{
		vmaDestroyImage(Renderer::vmaAllocator, image, allocation);
		image = VK_NULL_HANDLE;
		allocation = VK_NULL_HANDLE;
	}
}

void RenderTarget::TransitionToStorage(VkCommandBuffer_T* commandBuffer) const
{
	Renderer::TransitionImageLayout(commandBuffer, image,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_GENERAL,
		VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

void RenderTarget::TransitionToSampled(VkCommandBuffer_T* commandBuffer) const
{
	Renderer::TransitionImageLayout(commandBuffer, image,
		VK_IMAGE_LAYOUT_GENERAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		VK_ACCESS_2_SHADER_READ_BIT);
}

void RenderTarget::StartRender(VkCommandBuffer_T* commandBuffer, Vector4 clearColor) const
{
	static constexpr F32 targetAspectRatio = 16.0f / 9.0f;


	F32 viewWidth = (F32)width;
	F32 viewHeight = (F32)height;
	F32 offsetX = 0.0f;
	F32 offsetY = 0.0f;

	if (!ignoreAspect)
	{
		F32 currentAspectRatio = (F32)width / (F32)height;
		if (currentAspectRatio > targetAspectRatio)
		{
			viewWidth = Math::Max(1.0f, Math::FloorF((F32)height * targetAspectRatio));
			offsetX = Math::FloorF(((F32)width - viewWidth) * 0.5f);
		}
		else
		{
			viewHeight = Math::Max(1.0f, Math::FloorF((F32)width / targetAspectRatio));
			offsetY = Math::FloorF(((F32)height - viewHeight) * 0.5f);
		}
	}

	VkViewport viewport{};
	viewport.x = offsetX;
	viewport.y = offsetY;
	viewport.width = viewWidth;
	viewport.height = viewHeight;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

	VkRect2D scissor{};
	scissor.offset = { (I32)offsetX, (I32)offsetY };
	scissor.extent = { (U32)viewWidth, (U32)viewHeight };
	vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

	Renderer::TransitionImageLayout(commandBuffer, image,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

	VkRenderingAttachmentInfo viewportAttachment{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	viewportAttachment.imageView = imageView;
	viewportAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	viewportAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	viewportAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	viewportAttachment.clearValue = { { clearColor.x, clearColor.y, clearColor.z, clearColor.w } };

	VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
	renderingInfo.renderArea = { { 0, 0 },{ width, height } };
	renderingInfo.layerCount = 1;
	renderingInfo.colorAttachmentCount = 1;
	renderingInfo.pColorAttachments = &viewportAttachment;
	renderingInfo.flags = 0;

	vkCmdBeginRendering(commandBuffer, &renderingInfo);
}

void RenderTarget::EndRender(VkCommandBuffer_T* commandBuffer) const
{
	vkCmdEndRendering(commandBuffer);

	Renderer::TransitionImageLayout(commandBuffer, image,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, storage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | (storage ? VK_ACCESS_2_SHADER_WRITE_BIT : 0));
}

void RenderTarget::StartRenderMRT(VkCommandBuffer_T* commandBuffer, const RenderTarget& albedo, const RenderTarget& normal)
{
	static constexpr F32 targetAspectRatio = 16.0f / 9.0f;

	F32 viewWidth = (F32)albedo.width;
	F32 viewHeight = (F32)albedo.height;
	F32 offsetX = 0.0f;
	F32 offsetY = 0.0f;

	if (!albedo.ignoreAspect)
	{
		F32 currentAspectRatio = (F32)albedo.width / (F32)albedo.height;
		if (currentAspectRatio > targetAspectRatio)
		{
			viewWidth = Math::Max(1.0f, Math::FloorF((F32)albedo.height * targetAspectRatio));
			offsetX = Math::FloorF(((F32)albedo.width - viewWidth) * 0.5f);
		}
		else
		{
			viewHeight = Math::Max(1.0f, Math::FloorF((F32)albedo.width / targetAspectRatio));
			offsetY = Math::FloorF(((F32)albedo.height - viewHeight) * 0.5f);
		}
	}

	VkViewport viewport{};
	viewport.x = offsetX;
	viewport.y = offsetY;
	viewport.width = viewWidth;
	viewport.height = viewHeight;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

	VkRect2D scissor{};
	scissor.offset = { (I32)offsetX, (I32)offsetY };
	scissor.extent = { (U32)viewWidth, (U32)viewHeight };
	vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

	Renderer::TransitionImageLayout(commandBuffer, albedo.image,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

	Renderer::TransitionImageLayout(commandBuffer, normal.image,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

	VkRenderingAttachmentInfo attachments[2]{};
	attachments[0].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	attachments[0].imageView = albedo.imageView;
	attachments[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachments[0].clearValue = { { 0.0f, 0.0f, 0.0f, 1.0f } };

	attachments[1].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	attachments[1].imageView = normal.imageView;
	attachments[1].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachments[1].clearValue = { { 0.5f, 0.5f, 1.0f, 1.0f } };

	VkRenderingInfo renderingInfo{ VK_STRUCTURE_TYPE_RENDERING_INFO };
	renderingInfo.renderArea = { { 0, 0 }, { albedo.width, albedo.height } };
	renderingInfo.layerCount = 1;
	renderingInfo.colorAttachmentCount = 2;
	renderingInfo.pColorAttachments = attachments;
	renderingInfo.flags = 0;

	vkCmdBeginRendering(commandBuffer, &renderingInfo);
}

void RenderTarget::EndRenderMRT(VkCommandBuffer_T* commandBuffer, const RenderTarget& albedo, const RenderTarget& normal)
{
	vkCmdEndRendering(commandBuffer);

	Renderer::TransitionImageLayout(commandBuffer, albedo.image,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, albedo.storage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | (albedo.storage ? VK_ACCESS_2_SHADER_WRITE_BIT : 0));

	Renderer::TransitionImageLayout(commandBuffer, normal.image,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, normal.storage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		VK_ACCESS_2_SHADER_READ_BIT | (normal.storage ? VK_ACCESS_2_SHADER_WRITE_BIT : 0));
}

U32 RenderTarget::Width() const
{
	return width;
}

U32 RenderTarget::Height() const
{
	return height;
}

U32 RenderTarget::Id() const
{
	return id;
}