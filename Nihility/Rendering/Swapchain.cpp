#include "Swapchain.hpp"

#include "VulkanInclude.hpp"
#include "Renderer.hpp"

struct SwapchainSupportDetails
{
	VkSurfaceCapabilitiesKHR capabilities;
	Vector<VkSurfaceFormatKHR> formats;
	Vector<VkPresentModeKHR> presentModes;
};

bool Swapchain::Create()
{
	VkSurfaceCapabilitiesKHR capabilities{};
	VkExtent2D extent{};
	U32 imageCount = 0;

	bool sameQueue = Renderer::device.physicalDevice.graphicsQueueIndex == Renderer::device.physicalDevice.presentQueueIndex;
	U32 queueFamilyIndices[]{ Renderer::device.physicalDevice.graphicsQueueIndex, Renderer::device.physicalDevice.presentQueueIndex };

	VkResult createRes = VK_ERROR_OUT_OF_DATE_KHR;
	for (U32 attempt = 0; attempt < 3; ++attempt)
	{
		VkValidateFR(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &capabilities));

		extent = capabilities.currentExtent;
		if (extent.width == U32_MAX || extent.height == U32_MAX)
		{
			extent.width = Math::Clamp(Renderer::surfaceWidth, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
			extent.height = Math::Clamp(Renderer::surfaceHeight, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
		}
		else
		{
			extent.width = Math::Clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
			extent.height = Math::Clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
		}

		if (extent.width == 0 || extent.height == 0)
		{
			return false;
		}

		imageCount = capabilities.minImageCount + 1;
		if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
		{
			imageCount = capabilities.maxImageCount;
		}

		VkSwapchainCreateInfoKHR createInfo{};
		createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
		createInfo.surface = Renderer::device.vkSurface;
		createInfo.minImageCount = imageCount;
		createInfo.imageFormat = (VkFormat)Renderer::surfaceFormat;
		createInfo.imageColorSpace = (VkColorSpaceKHR)Renderer::surfaceColorSpace;
		createInfo.imageExtent = extent;
		createInfo.imageArrayLayers = 1;
		createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		createInfo.imageSharingMode = sameQueue ? VK_SHARING_MODE_EXCLUSIVE : VK_SHARING_MODE_CONCURRENT;
		createInfo.queueFamilyIndexCount = sameQueue ? 0 : CountOf32(queueFamilyIndices);
		createInfo.pQueueFamilyIndices = sameQueue ? nullptr : queueFamilyIndices;
		createInfo.preTransform = capabilities.currentTransform;
#ifdef NH_PLATFORM_ANDROID
		createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
#else
		createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
#endif
		createInfo.presentMode = (VkPresentModeKHR)Renderer::presentMode;
		createInfo.clipped = VK_TRUE;
		createInfo.oldSwapchain = vkSwapchain;

		createRes = vkCreateSwapchainKHR(Renderer::device, &createInfo, Renderer::allocationCallbacks, &vkSwapchain);
		if (createRes == VK_SUCCESS)
		{
			break;
		}
		if (createRes != VK_ERROR_OUT_OF_DATE_KHR)
		{
			VkValidateFR(createRes);
		}
	}

	if (createRes != VK_SUCCESS)
	{
		return false;
	}

	Renderer::surfaceWidth = extent.width;
	Renderer::surfaceHeight = extent.height;

	vkGetSwapchainImagesKHR(Renderer::device, vkSwapchain, &imageCount, nullptr);
	images.Resize(imageCount, {});
	vkGetSwapchainImagesKHR(Renderer::device, vkSwapchain, &imageCount, images.Data());
	Renderer::imageCount = imageCount;

	imageViews.Resize(imageCount, {});

	for (U64 i = 0; i < images.Size(); ++i)
	{
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = images[i];
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = (VkFormat)Renderer::surfaceFormat;

		viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		viewInfo.subresourceRange.baseMipLevel = 0;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.baseArrayLayer = 0;
		viewInfo.subresourceRange.layerCount = 1;

		VkValidateFR(vkCreateImageView(Renderer::device, &viewInfo, Renderer::allocationCallbacks, &imageViews[i]));
	}

	return true;
}

void Swapchain::Recreate()
{
	VkSurfaceCapabilitiesKHR capabilities{};
	if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(Renderer::device.physicalDevice, Renderer::device.vkSurface, &capabilities) != VK_SUCCESS)
	{
		return;
	}
	if (capabilities.currentExtent.width == 0 || capabilities.currentExtent.height == 0)
	{
		return;
	}

	if (vkSwapchain)
	{
		for (VkImageView view : imageViews)
		{
			vkDestroyImageView(Renderer::device, view, Renderer::allocationCallbacks);
		}
		imageViews.Clear();
		images.Clear();

		vkDestroySwapchainKHR(Renderer::device, vkSwapchain, Renderer::allocationCallbacks);

		vkSwapchain = nullptr;
	}

	Create();
}

void Swapchain::Destroy()
{
	for (VkImageView view : imageViews)
	{
		vkDestroyImageView(Renderer::device, view, Renderer::allocationCallbacks);
	}

	vkDestroySwapchainKHR(Renderer::device, vkSwapchain, Renderer::allocationCallbacks);
}

SwapchainSupportDetails Swapchain::QuerySwapChainSupport(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface)
{
	SwapchainSupportDetails details;

	vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &details.capabilities);

	U32 formatCount;
	vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, nullptr);
	if (formatCount != 0)
	{
		details.formats.Resize(formatCount);
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, details.formats.Data());
	}

	U32 presentModeCount;
	vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, nullptr);
	if (presentModeCount != 0)
	{
		details.presentModes.Resize(presentModeCount);
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, details.presentModes.Data());
	}

	return details;
}

Swapchain::operator VkSwapchainKHR_T* () const
{
	return vkSwapchain;
}

VkSwapchainKHR_T* const* Swapchain::operator&() const
{
	return &vkSwapchain;
}