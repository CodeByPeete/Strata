#include "Graphics.h"

#include <algorithm>
#include <stdexcept>

namespace Strata
{
	void Graphics::CreatePresentation()
	{
		uint32_t count;
		CheckVulkan(vkGetPhysicalDeviceSurfaceFormatsKHR(PhysicalDevice, m_Surface, &count, nullptr));
		std::vector<VkSurfaceFormatKHR> formats(count);
		CheckVulkan(vkGetPhysicalDeviceSurfaceFormatsKHR(PhysicalDevice, m_Surface, &count, formats.data()));
		for (auto format : formats)
		{
			if ((format.format == VK_FORMAT_B8G8R8A8_UNORM || format.format == VK_FORMAT_R8G8B8A8_UNORM) &&
				format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
			{
				m_Format = format;
				break;
			}
		}
		if (m_Format.format == VK_FORMAT_UNDEFINED)
			throw std::runtime_error("No RGBA8 or BGRA8 UNORM presentation surface");

		VkCommandPoolCreateInfo pool{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
		pool.queueFamilyIndex = QueueFamily;
		pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		CheckVulkan(vkCreateCommandPool(Device, &pool, nullptr, &m_Pool));
		VkCommandBufferAllocateInfo allocation{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		allocation.commandPool = m_Pool;
		allocation.commandBufferCount = 1;
		CheckVulkan(vkAllocateCommandBuffers(Device, &allocation, &m_Command));
		VkFenceCreateInfo fence{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		CheckVulkan(vkCreateFence(Device, &fence, nullptr, &m_Complete));
		VkSemaphoreCreateInfo semaphore{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		CheckVulkan(vkCreateSemaphore(Device, &semaphore, nullptr, &m_Acquired));

		VkAttachmentDescription color{};
		color.format = m_Format.format;
		color.samples = VK_SAMPLE_COUNT_1_BIT;
		color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		VkAttachmentReference ref{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
		VkSubpassDescription subpass{};
		subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		subpass.colorAttachmentCount = 1;
		subpass.pColorAttachments = &ref;
		VkRenderPassCreateInfo pass{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
		pass.attachmentCount = 1;
		pass.pAttachments = &color;
		pass.subpassCount = 1;
		pass.pSubpasses = &subpass;
		CheckVulkan(vkCreateRenderPass(Device, &pass, nullptr, &RenderPass));
	}

	void Graphics::DestroySwapchain()
	{
		for (auto frame : m_Frames)
			vkDestroyFramebuffer(Device, frame, nullptr);
		for (auto view : m_Views)
			vkDestroyImageView(Device, view, nullptr);
		for (auto semaphore : m_Rendered)
			vkDestroySemaphore(Device, semaphore, nullptr);
		m_Frames.clear();
		m_Views.clear();
		m_Rendered.clear();
		if (m_Swapchain)
			vkDestroySwapchainKHR(Device, m_Swapchain, nullptr);
		m_Swapchain = nullptr;
	}

	void Graphics::Resize(uint32_t width, uint32_t height)
	{
		if (!m_Rebuild && width == Extent.width && height == Extent.height)
			return;
		Wait();
		VkSurfaceCapabilitiesKHR caps;
		CheckVulkan(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(PhysicalDevice, m_Surface, &caps));
		Extent = caps.currentExtent;
		if (Extent.width == UINT32_MAX)
		{
			Extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
			Extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
		}
		if (!Extent.width || !Extent.height)
			return;
		VkSwapchainCreateInfoKHR info{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
		info.surface = m_Surface;
		info.minImageCount = std::max(2u, caps.minImageCount + 1);
		if (caps.maxImageCount)
			info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
		info.imageFormat = m_Format.format;
		info.imageColorSpace = m_Format.colorSpace;
		info.imageExtent = Extent;
		info.imageArrayLayers = 1;
		info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if ((caps.supportedUsageFlags & info.imageUsage) != info.imageUsage)
			throw std::runtime_error("Surface does not support transfer and color attachment");
		info.preTransform = caps.currentTransform;
		info.compositeAlpha = VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha & (0u - caps.supportedCompositeAlpha));
		info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
		info.clipped = VK_TRUE;
		info.oldSwapchain = m_Swapchain;
		VkSwapchainKHR chain;
		CheckVulkan(vkCreateSwapchainKHR(Device, &info, nullptr, &chain));
		DestroySwapchain();
		m_Swapchain = chain;

		uint32_t count;
		CheckVulkan(vkGetSwapchainImagesKHR(Device, m_Swapchain, &count, nullptr));
		m_Images.resize(count);
		CheckVulkan(vkGetSwapchainImagesKHR(Device, m_Swapchain, &count, m_Images.data()));
		m_Views.resize(count);
		m_Frames.resize(count);
		m_Rendered.resize(count);
		for (uint32_t i = 0; i < count; i++)
		{
			VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
			view.image = m_Images[i];
			view.viewType = VK_IMAGE_VIEW_TYPE_2D;
			view.format = m_Format.format;
			view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			CheckVulkan(vkCreateImageView(Device, &view, nullptr, &m_Views[i]));
			VkFramebufferCreateInfo frame{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
			frame.renderPass = RenderPass;
			frame.attachmentCount = 1;
			frame.pAttachments = &m_Views[i];
			frame.width = Extent.width;
			frame.height = Extent.height;
			frame.layers = 1;
			CheckVulkan(vkCreateFramebuffer(Device, &frame, nullptr, &m_Frames[i]));
			// A present wait can outlive the submission fence. Reuse its semaphore
			// only when the corresponding image has been acquired again.
			VkSemaphoreCreateInfo semaphore{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
			CheckVulkan(vkCreateSemaphore(Device, &semaphore, nullptr, &m_Rendered[i]));
		}
		m_Rebuild = false;
	}

	void Graphics::Blit(VkImage src, VkImage dst)
	{
		auto transition = [&](VkImage image, VkImageLayout before, VkImageLayout after,
			VkAccessFlags previous, VkAccessFlags next)
		{
			VkImageMemoryBarrier barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
			barrier.oldLayout = before;
			barrier.newLayout = after;
			barrier.srcAccessMask = previous;
			barrier.dstAccessMask = next;
			barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = image;
			barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			vkCmdPipelineBarrier(m_Command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
				0, 0, nullptr, 0, nullptr, 1, &barrier);
		};
		transition(src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		transition(dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
		VkImageBlit region{};
		region.srcSubresource = region.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		region.srcOffsets[1] = region.dstOffsets[1] = { int32_t(Extent.width), int32_t(Extent.height), 1 };
		vkCmdBlitImage(m_Command, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);
		transition(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
		transition(dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
	}

	void Graphics::Present(nvrhi::ITexture* output, const std::function<void(VkCommandBuffer)>& drawUI)
	{
		if (!Extent.width || !Extent.height)
			return;
		if (!drawUI && (output->getDesc().width != Extent.width || output->getDesc().height != Extent.height))
			throw std::invalid_argument("Output does not match the surface extent");
		CheckVulkan(vkWaitForFences(Device, 1, &m_Complete, VK_TRUE, UINT64_MAX));
		uint32_t index;
		auto result = vkAcquireNextImageKHR(Device, m_Swapchain, UINT64_MAX, m_Acquired, nullptr, &index);
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
		{
			m_Rebuild = true;
			return;
		}
		if (result != VK_SUBOPTIMAL_KHR)
			CheckVulkan(result);
		CheckVulkan(vkResetCommandBuffer(m_Command, 0));
		VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		CheckVulkan(vkBeginCommandBuffer(m_Command, &begin));
		if (drawUI)
		{
			VkClearValue clear{};
			VkRenderPassBeginInfo pass{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
			pass.renderPass = RenderPass;
			pass.framebuffer = m_Frames[index];
			pass.renderArea.extent = Extent;
			pass.clearValueCount = 1;
			pass.pClearValues = &clear;
			vkCmdBeginRenderPass(m_Command, &pass, VK_SUBPASS_CONTENTS_INLINE);
			drawUI(m_Command);
			vkCmdEndRenderPass(m_Command);
		}
		else
			Blit(output->getNativeObject(nvrhi::ObjectTypes::VK_Image), m_Images[index]);
		CheckVulkan(vkEndCommandBuffer(m_Command));

		VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
		submit.waitSemaphoreCount = 1;
		submit.pWaitSemaphores = &m_Acquired;
		submit.pWaitDstStageMask = &stage;
		submit.commandBufferCount = 1;
		submit.pCommandBuffers = &m_Command;
		submit.signalSemaphoreCount = 1;
		submit.pSignalSemaphores = &m_Rendered[index];
		CheckVulkan(vkResetFences(Device, 1, &m_Complete));
		CheckVulkan(vkQueueSubmit(Queue, 1, &submit, m_Complete));

		VkPresentInfoKHR present{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		present.waitSemaphoreCount = 1;
		present.pWaitSemaphores = &m_Rendered[index];
		present.swapchainCount = 1;
		present.pSwapchains = &m_Swapchain;
		present.pImageIndices = &index;
		result = vkQueuePresentKHR(Queue, &present);
		if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
			m_Rebuild = true;
		else
			CheckVulkan(result);
		RHI->runGarbageCollection();
	}
}
