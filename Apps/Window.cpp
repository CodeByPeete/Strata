#include "Application.h"
#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Simulation/Simulation.h"

#include <GLFW/glfw3.h>

#ifdef STRATA_EDITOR
#include "Editor.h"
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#endif

#include <iostream>
#include <utility>

namespace Strata
{
	namespace
	{
		class Window
		{
		public:
			Window(const Project& project, const std::string& title)
			{
				glfwSetErrorCallback([](int, const char* text) { std::cerr << "GLFW: " << text << '\n'; });
				if (!glfwInit())
					throw std::runtime_error("Cannot initialize GLFW. Use --render for offscreen rendering.");
				glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
				Handle = glfwCreateWindow(project.Width, project.Height, title.c_str(), nullptr, nullptr);
				if (!Handle)
				{
					glfwTerminate();
					throw std::runtime_error("Cannot open window");
				}
				glfwSetWindowUserPointer(Handle, this);
				glfwSetKeyCallback(Handle, [](GLFWwindow* handle, int key, int, int action, int)
				{
					auto* window = static_cast<Window*>(glfwGetWindowUserPointer(handle));
					if (window->Session)
						window->Session->SetKey(key, action != GLFW_RELEASE);
				});
			}

			~Window()
			{
				glfwDestroyWindow(Handle);
				glfwTerminate();
			}

			void Resize(Graphics& graphics)
			{
				int width, height;
				glfwGetFramebufferSize(Handle, &width, &height);
				while ((width == 0 || height == 0) && !glfwWindowShouldClose(Handle))
				{
					glfwWaitEvents();
					glfwGetFramebufferSize(Handle, &width, &height);
				}
				if (width && height)
					graphics.Resize(width, height);
			}

			GLFWwindow* Handle = nullptr;
			std::unique_ptr<Simulation> Session;
		};

#ifdef STRATA_EDITOR
		class Interface
		{
		public:
			explicit Interface(Graphics& graphics)
				: m_Graphics(graphics)
			{
				ImGui::CreateContext();
				ImGui::GetIO().IniFilename = nullptr;
			}

			void Init(GLFWwindow* window)
			{
				if (!ImGui_ImplGlfw_InitForVulkan(window, true))
					throw std::runtime_error("Cannot initialize UI input");
				ImGui_ImplVulkan_InitInfo info{};
				info.ApiVersion = VK_API_VERSION_1_3;
				info.Instance = m_Graphics.Instance;
				info.PhysicalDevice = m_Graphics.PhysicalDevice;
				info.Device = m_Graphics.Device;
				info.QueueFamily = m_Graphics.QueueFamily;
				info.Queue = m_Graphics.Queue;
				info.MinImageCount = 2;
				info.ImageCount = m_Graphics.ImageCount();
				info.RenderPass = m_Graphics.RenderPass;
				info.DescriptorPoolSize = 32;
				info.CheckVkResultFn = CheckVulkan;
				if (!ImGui_ImplVulkan_Init(&info))
					throw std::runtime_error("Cannot initialize UI renderer");
				VkSamplerCreateInfo sampler{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
				sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
				sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
				CheckVulkan(vkCreateSampler(m_Graphics.Device, &sampler, nullptr, &m_Sampler));
			}

			void Bind(nvrhi::ITexture* output)
			{
				if (m_Texture)
					ImGui_ImplVulkan_RemoveTexture(m_Texture);
				m_Texture = ImGui_ImplVulkan_AddTexture(m_Sampler, output->getNativeView(nvrhi::ObjectTypes::VK_ImageView),
					VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			}

			void Draw(Editor& editor, Scene& scene, bool playing, float dt)
			{
				ImGui_ImplVulkan_NewFrame();
				ImGui_ImplGlfw_NewFrame();
				ImGui::NewFrame();
				editor.Draw(scene, reinterpret_cast<ImTextureID>(m_Texture), playing, dt);
				ImGui::Render();
			}

			~Interface()
			{
				vkDeviceWaitIdle(m_Graphics.Device);
				if (m_Texture)
					ImGui_ImplVulkan_RemoveTexture(m_Texture);
				vkDestroySampler(m_Graphics.Device, m_Sampler, nullptr);
				if (ImGui::GetIO().BackendRendererUserData)
					ImGui_ImplVulkan_Shutdown();
				if (ImGui::GetIO().BackendPlatformUserData)
					ImGui_ImplGlfw_Shutdown();
				ImGui::DestroyContext();
			}
		private:
			Graphics& m_Graphics;
			VkSampler m_Sampler = nullptr;
			VkDescriptorSet m_Texture = nullptr;
		};

		void ProcessActions(const Project& project, Editor& editor, SceneRenderer& renderer, Window& window,
			Scene& scene, Scene& preview, float dt)
		{
			try
			{
				if (std::exchange(editor.RefreshRequested, false))
					renderer.ClearAssetCache();
				if (std::exchange(editor.StopRequested, false))
				{
					window.Session.reset();
					editor.Paused = false;
					editor.Status = "Play stopped";
				}
				if (std::exchange(editor.PauseRequested, false) && window.Session)
				{
					editor.Paused = !editor.Paused;
					window.Session->SetPaused(editor.Paused);
				}
				if (std::exchange(editor.PlayRequested, false) && !window.Session)
				{
					ValidateAssets(project, scene);
					preview = scene;
					window.Session = std::make_unique<Simulation>(preview, project.Root, project.Audio);
					window.Session->Start();
					editor.Status.clear();
				}
				if (window.Session)
				{
					if (!editor.Paused)
						window.Session->Update(dt);
					return;
				}
				if (std::exchange(editor.SaveRequested, false))
				{
					ValidateAssets(project, scene);
					scene.Save(project.ScenePath);
					editor.OnSaved();
					editor.Status = "Saved " + scene.Name;
				}
				if (std::exchange(editor.ReloadRequested, false))
				{
					auto loaded = Scene::Load(project.ScenePath);
					ValidateAssets(project, loaded);
					scene = std::move(loaded);
					renderer.ClearAssetCache();
					editor.OnReloaded(scene);
					editor.Status = "Reloaded " + scene.Name;
				}
				if (std::exchange(editor.ExportRequested, false))
				{
					auto parent = project.Root.parent_path() / "Exports";
					auto out = parent / "Game";
					for (int i = 2; std::filesystem::exists(out); i++)
						out = parent / ("Game-" + std::to_string(i));
					Export(project, scene, out);
					editor.Status = "Exported to " + out.string();
				}
			}
			catch (const std::exception& e)
			{
				window.Session.reset();
				editor.Paused = false;
				editor.Status = e.what();
				std::cerr << editor.Status << '\n';
			}
		}
#endif
	}

	int RunWindow(const Project& project, Scene& scene)
	{
#ifdef STRATA_EDITOR
		Scene preview;
		Window window(project, "Strata  |  " + scene.Name);
		glfwSetWindowSizeLimits(window.Handle, 720, 440, GLFW_DONT_CARE, GLFW_DONT_CARE);
#else
		Window window(project, scene.Name);
		window.Session = std::make_unique<Simulation>(scene, project.Root, project.Audio);
		window.Session->Start();
#endif
		Graphics graphics(window.Handle);
		window.Resize(graphics);
		SceneRenderer renderer(graphics.RHI, project.Bin / "Shaders", project.Root);
		nvrhi::TextureHandle target;
#ifdef STRATA_EDITOR
		Interface ui(graphics);
		Editor editor(project.Root, project.Bin / "EditorAssets", scene);
		ui.Init(window.Handle);
#endif
		double previous = glfwGetTime();
		for (int frame = 0; !project.Frames || frame < project.Frames; frame++)
		{
			glfwPollEvents();
			window.Resize(graphics);
			double now = glfwGetTime();
			float dt = float(now - previous);
			previous = now;
#ifdef STRATA_EDITOR
			if (glfwWindowShouldClose(window.Handle))
			{
				glfwSetWindowShouldClose(window.Handle, GLFW_FALSE);
				editor.RequestClose();
			}
			if (editor.ExitRequested)
				break;
			ProcessActions(project, editor, renderer, window, scene, preview, dt);
			auto& displayed = window.Session ? preview : scene;
			auto camera = window.Session ? ViewCamera::FromScene(preview) : editor.Camera;
			auto size = editor.ViewportSize;
#else
			if (glfwWindowShouldClose(window.Handle))
				break;
			window.Session->Update(dt);
			auto& displayed = scene;
			auto camera = ViewCamera::FromScene(scene);
			glm::uvec2 size{ graphics.Extent.width, graphics.Extent.height };
#endif
			if (!size.x || !size.y)
				continue;
			if (!target || target->getDesc().width != size.x || target->getDesc().height != size.y)
			{
				graphics.Wait();
				target = graphics.CreateTarget(size.x, size.y);
#ifdef STRATA_EDITOR
				ui.Bind(target);
#endif
			}
#ifdef STRATA_EDITOR
			try
			{
				renderer.Render(displayed, camera, target);
			}
			catch (const std::exception& e)
			{
				editor.Status = e.what();
				renderer.Render(Scene{}, camera, target);
			}
			ui.Draw(editor, displayed, window.Session != nullptr, dt);
			graphics.Present(target, [](VkCommandBuffer commands)
			{
				ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commands);
			});
#else
			renderer.Render(displayed, camera, target);
			graphics.Present(target);
#endif
		}
		graphics.Wait();
		return 0;
	}
}
