#pragma once

#include <nvrhi/vulkan.h>

#include <filesystem>
#include <functional>
#include <vector>

struct GLFWwindow;

namespace Strata
{
	void CheckVulkan(VkResult result);

	class Graphics final : private nvrhi::IMessageCallback
	{
	public:
		explicit Graphics(GLFWwindow* window = nullptr);
		~Graphics();
		Graphics(const Graphics&) = delete;
		Graphics& operator=(const Graphics&) = delete;

		nvrhi::TextureHandle CreateTarget(uint32_t width, uint32_t height);
		void SavePNG(nvrhi::ITexture* target, const std::filesystem::path& path);
		void Resize(uint32_t width, uint32_t height);
		void Present(nvrhi::ITexture* output, const std::function<void(VkCommandBuffer)>& drawUI = {});
		void Wait();

		VkInstance Instance = nullptr;
		VkPhysicalDevice PhysicalDevice = nullptr;
		VkDevice Device = nullptr;
		VkQueue Queue = nullptr;
		uint32_t QueueFamily = 0;
		VkRenderPass RenderPass = nullptr;
		VkExtent2D Extent{};
		nvrhi::vulkan::DeviceHandle RHI;
		uint32_t ImageCount() const { return static_cast<uint32_t>(m_Images.size()); }
	private:
		void message(nvrhi::MessageSeverity severity, const char* text) override;
		void CreateDevice(GLFWwindow* window);
		void CreatePresentation();
		void DestroySwapchain();
		void Shutdown();
		void Blit(VkImage src, VkImage dst);

		VkSurfaceKHR m_Surface = nullptr;
		VkSwapchainKHR m_Swapchain = nullptr;
		VkSurfaceFormatKHR m_Format{};
		VkCommandPool m_Pool = nullptr;
		VkCommandBuffer m_Command = nullptr;
		VkSemaphore m_Acquired = nullptr;
		VkFence m_Complete = nullptr;
		bool m_Rebuild = false;
		std::vector<VkImage> m_Images;
		std::vector<VkImageView> m_Views;
		std::vector<VkFramebuffer> m_Frames;
		std::vector<VkSemaphore> m_Rendered;
	};
}
