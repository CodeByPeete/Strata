#include "Graphics.h"
#include "Files.h"

#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>

#include <algorithm>
#include <iostream>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace Strata
{
	void CheckVulkan(VkResult result)
	{
		if (result != VK_SUCCESS)
			throw std::runtime_error(std::string("Vulkan: ") + nvrhi::vulkan::resultToString(result));
	}

	void Graphics::message(nvrhi::MessageSeverity, const char* text)
	{
		std::cerr << "NVRHI: " << text << '\n';
	}

	Graphics::Graphics(GLFWwindow* window)
	{
		try
		{
			CreateDevice(window);
			if (window)
				CreatePresentation();
		}
		catch (...)
		{
			Shutdown();
			throw;
		}
	}

	void Graphics::CreateDevice(GLFWwindow* window)
	{
		VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
		app.pApplicationName = "Strata";
		app.apiVersion = VK_API_VERSION_1_3;
		std::vector<const char*> extensions;
		if (window)
		{
			uint32_t count;
			const char** names = glfwGetRequiredInstanceExtensions(&count);
			if (!names)
				throw std::runtime_error("GLFW cannot find the Vulkan window system");
			extensions.assign(names, names + count);
		}

		VkInstanceCreateInfo info{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
#ifdef __APPLE__
		extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
		info.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif
		info.pApplicationInfo = &app;
		info.enabledExtensionCount = uint32_t(extensions.size());
		info.ppEnabledExtensionNames = extensions.data();
		CheckVulkan(vkCreateInstance(&info, nullptr, &Instance));
		if (window)
			CheckVulkan(glfwCreateWindowSurface(Instance, window, nullptr, &m_Surface));

		uint32_t count = 0;
		CheckVulkan(vkEnumeratePhysicalDevices(Instance, &count, nullptr));
		std::vector<VkPhysicalDevice> devices(count);
		CheckVulkan(vkEnumeratePhysicalDevices(Instance, &count, devices.data()));
		int best = 0;
		for (auto gpu : devices)
		{
			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(gpu, &properties);
			if (properties.apiVersion < VK_API_VERSION_1_3)
				continue;
			VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
			VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
			VkPhysicalDeviceFeatures2 features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
			vkGetPhysicalDeviceFeatures2(gpu, &features);
			if (!f13.dynamicRendering || !f13.synchronization2 || !f12.timelineSemaphore)
				continue;
			vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
			std::vector<VkQueueFamilyProperties> families(count);
			vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
			for (uint32_t i = 0; i < count; i++)
			{
				VkBool32 present = true;
				if (window)
					CheckVulkan(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, m_Surface, &present));
				int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 :
					properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
				if (present && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && score > best)
				{
					PhysicalDevice = gpu;
					QueueFamily = i;
					best = score;
				}
			}
		}
		if (!PhysicalDevice)
			throw std::runtime_error("No compatible Vulkan 1.3 device with dynamic rendering, synchronization2 and timeline semaphores");

		float priority = 1;
		VkDeviceQueueCreateInfo queueInfo{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
		queueInfo.queueFamilyIndex = QueueFamily;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &priority;
		std::vector<const char*> deviceExtensions;
		if (window)
			deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
#ifdef __APPLE__
		deviceExtensions.push_back("VK_KHR_portability_subset");
#endif
		VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		f13.dynamicRendering = VK_TRUE;
		f13.synchronization2 = VK_TRUE;
		VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
		f12.timelineSemaphore = VK_TRUE;
		VkPhysicalDeviceFeatures supported;
		vkGetPhysicalDeviceFeatures(PhysicalDevice, &supported);
		VkPhysicalDeviceFeatures features{};
		features.samplerAnisotropy = supported.samplerAnisotropy;
		features.independentBlend = supported.independentBlend;
		VkDeviceCreateInfo deviceInfo{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f12 };
		deviceInfo.queueCreateInfoCount = 1;
		deviceInfo.pQueueCreateInfos = &queueInfo;
		deviceInfo.enabledExtensionCount = uint32_t(deviceExtensions.size());
		deviceInfo.ppEnabledExtensionNames = deviceExtensions.data();
		deviceInfo.pEnabledFeatures = &features;
		CheckVulkan(vkCreateDevice(PhysicalDevice, &deviceInfo, nullptr, &Device));
		vkGetDeviceQueue(Device, QueueFamily, 0, &Queue);

		VULKAN_HPP_DEFAULT_DISPATCHER.init(Instance, vkGetInstanceProcAddr, Device);
		nvrhi::vulkan::DeviceDesc desc{};
		desc.errorCB = this;
		desc.instance = Instance;
		desc.physicalDevice = PhysicalDevice;
		desc.device = Device;
		desc.graphicsQueue = Queue;
		desc.graphicsQueueIndex = int(QueueFamily);
		desc.instanceExtensions = extensions.data();
		desc.numInstanceExtensions = extensions.size();
		desc.deviceExtensions = deviceExtensions.data();
		desc.numDeviceExtensions = deviceExtensions.size();
		RHI = nvrhi::vulkan::createDevice(desc);
		if (!RHI)
			throw std::runtime_error("Could not initialize NVRHI");
	}

	Graphics::~Graphics()
	{
		Shutdown();
	}

	void Graphics::Shutdown()
	{
		if (Device)
		{
			vkDeviceWaitIdle(Device);
			RHI = nullptr;
			DestroySwapchain();
			vkDestroyRenderPass(Device, RenderPass, nullptr);
			vkDestroyCommandPool(Device, m_Pool, nullptr);
			vkDestroySemaphore(Device, m_Acquired, nullptr);
			vkDestroyFence(Device, m_Complete, nullptr);
			vkDestroyDevice(Device, nullptr);
		}
		if (m_Surface)
			vkDestroySurfaceKHR(Instance, m_Surface, nullptr);
		if (Instance)
			vkDestroyInstance(Instance, nullptr);
	}

	nvrhi::TextureHandle Graphics::CreateTarget(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			throw std::invalid_argument("Viewport dimensions must be positive");
		auto desc = nvrhi::TextureDesc().setWidth(width).setHeight(height).setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true).setInitialState(nvrhi::ResourceStates::ShaderResource)
			.setKeepInitialState(true).setDebugName("Scene output");
		auto target = RHI->createTexture(desc);
		if (!target)
			throw std::runtime_error("Cannot allocate viewport");
		return target;
	}

	void Graphics::SavePNG(nvrhi::ITexture* target, const std::filesystem::path& path)
	{
		const auto& desc = target->getDesc();
		auto staging = RHI->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		auto commands = RHI->createCommandList();
		if (!staging || !commands)
			throw std::runtime_error("Unable to allocate readback resources");
		commands->open();
		commands->copyTexture(staging, {}, target, {});
		commands->close();
		RHI->executeCommandList(commands);
		Wait();
		size_t pitch;
		auto pixels = RHI->mapStagingTexture(staging, {}, nvrhi::CpuAccessMode::Read, &pitch);
		if (!pixels)
			throw std::runtime_error("Cannot read viewport");
		std::vector<char> encoded;
		encoded.reserve(desc.width * size_t(desc.height) * 4);
		auto append = [](void* context, void* data, int length)
		{
			auto& bytes = *static_cast<std::vector<char>*>(context);
			auto* begin = static_cast<const char*>(data);
			bytes.insert(bytes.end(), begin, begin + length);
		};
		bool written = stbi_write_png_to_func(append, &encoded, desc.width, desc.height, 4, pixels, int(pitch));
		RHI->unmapStagingTexture(staging);
		if (!written)
			throw std::runtime_error("Cannot encode " + path.string());
		WriteAtomic(path, encoded);
	}

	void Graphics::Wait()
	{
		CheckVulkan(vkDeviceWaitIdle(Device));
		RHI->runGarbageCollection();
	}
}
