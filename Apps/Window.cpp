#include "Application.h"
#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Simulation/Simulation.h"

#include <GLFW/glfw3.h>

#ifdef STRATA_EDITOR
#include "Editor.h"
#include <stb_image.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#endif

#include <exception>
#include <iostream>
#include <utility>

namespace Strata
{
	namespace
	{
		// If play fails (for example, on a LAN disconnect), finish pending
		// presentation work before releasing the UI, target and renderer.
		struct WaitOnFailure
		{
			VkDevice Device;

			~WaitOnFailure()
			{
				if (std::uncaught_exceptions())
					vkDeviceWaitIdle(Device);
			}
		};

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
#ifndef STRATA_EDITOR
					if (window->Multiplayer)
					{
						window->Multiplayer->SetKey(key, action != GLFW_RELEASE);
						return;
					}
#endif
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
#ifndef STRATA_EDITOR
			std::unique_ptr<Network::Session> Multiplayer;
#endif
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

			void LoadCovers(Editor& editor, const std::filesystem::path& directory)
			{
				auto commands = m_Graphics.RHI->createCommandList();
				if (!commands)
					throw std::runtime_error("Cannot initialize the game gallery");
				commands->open();
				for (auto& game : editor.Games)
				{
					int width, height;
					auto path = directory / (std::string(game.Name) + ".png");
					std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> image(
						stbi_load(path.string().c_str(), &width, &height, nullptr, 4), stbi_image_free);
					if (!image)
						continue;
					auto texture = m_Graphics.RHI->createTexture(nvrhi::TextureDesc().setFormat(nvrhi::Format::RGBA8_UNORM)
						.setWidth(width).setHeight(height).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
					if (!texture)
						continue;
					commands->writeTexture(texture, 0, 0, image.get(), width * 4);
					auto view = texture->getNativeView(nvrhi::ObjectTypes::VK_ImageView);
					auto descriptor = ImGui_ImplVulkan_AddTexture(m_Sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
					game.Preview = reinterpret_cast<ImTextureID>(descriptor);
					m_Covers.emplace_back(texture, descriptor);
				}
				commands->close();
				m_Graphics.RHI->executeCommandList(commands);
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
				for (const auto& cover : m_Covers)
					ImGui_ImplVulkan_RemoveTexture(cover.second);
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
			std::vector<std::pair<nvrhi::TextureHandle, VkDescriptorSet>> m_Covers;
		};

		void ProcessActions(Project& project, Editor& editor, std::unique_ptr<SceneRenderer>& renderer,
			Graphics& graphics, Window& window,
			Scene& scene, Scene& preview, float dt)
		{
			try
			{
				if (!editor.OpenRequested.empty())
				{
					auto name = std::exchange(editor.OpenRequested, std::string());
					if (editor.IsDirty() || window.Session)
						throw std::runtime_error("Stop play and save edits before switching games");
					Project next = project;
					next.Root = ResolveAsset(project.Examples, name == "Sandbox" ? name : "Games/" + name);
					Scene loaded;
					LoadScene(next, loaded);
					ValidateAssets(next, loaded);
					graphics.Wait();
					auto replacement = std::make_unique<SceneRenderer>(graphics.RHI, project.Bin / "Shaders", next.Root);
					editor.OpenProject(next.Root, loaded);
					renderer = std::move(replacement);
					project = std::move(next);
					scene = std::move(loaded);
					preview = {};
					glfwSetWindowTitle(window.Handle, ("Strata  |  " + scene.Name).c_str());
					dt = 0;
				}
				if (std::exchange(editor.RefreshRequested, false))
					renderer->ClearAssetCache();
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
					window.Session = std::make_unique<Simulation>(preview, project.Root, project.Audio, project.Seed);
					window.Session->Start();
					editor.Status.clear();
				}
				bool step = std::exchange(editor.StepRequested, false);
				if (window.Session)
				{
					if (step && editor.Paused)
						window.Session->Step();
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
					renderer->ClearAssetCache();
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
				editor.PlayRequested = false;
				editor.Status = e.what();
				std::cerr << editor.Status << '\n';
			}
		}
#endif
	}

	int RunWindow(const Project& initial, Scene& scene)
	{
		Project project = initial;
#ifdef STRATA_EDITOR
		Scene preview;
		Window window(project, "Strata  |  " + scene.Name);
		glfwSetWindowSizeLimits(window.Handle, 720, 440, GLFW_DONT_CARE, GLFW_DONT_CARE);
#else
		Window window(project, scene.Name);
		auto role = project.Multiplayer.Role;
		window.Session = std::make_unique<Simulation>(scene, project.Root, project.Audio, project.Seed);
		window.Session->Start();
#endif
		Graphics graphics(window.Handle);
		window.Resize(graphics);
		auto renderer = std::make_unique<SceneRenderer>(graphics.RHI, project.Bin / "Shaders", project.Root);
		nvrhi::TextureHandle target;
#ifdef STRATA_EDITOR
		Interface ui(graphics);
		Editor editor(project.Root, project.Bin / "EditorAssets", scene);
		ui.Init(window.Handle);
		ui.LoadCovers(editor, project.Bin / "EditorAssets/Games");
#else
		if (role != Network::Mode::Offline)
		{
			window.Multiplayer = std::make_unique<Network::Session>(project.Multiplayer, scene, *window.Session, project.Root);
			std::string title = role == Network::Mode::Host ? "  |  Waiting for guest" : "  |  Joining host";
			glfwSetWindowTitle(window.Handle, (scene.Name + title).c_str());
			std::cerr << scene.Name << title << " at " << project.Multiplayer.Address << ':' << project.Multiplayer.Port << '\n';
		}
#endif
		WaitOnFailure waitOnFailure{ graphics.Device };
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
			ProcessActions(project, editor, renderer, graphics, window, scene, preview, dt);
			auto& displayed = window.Session ? preview : scene;
			auto camera = window.Session ? ViewCamera::FromScene(preview) : editor.Camera;
			auto size = editor.ViewportSize;
#else
			if (glfwWindowShouldClose(window.Handle))
				break;
			if (window.Multiplayer)
			{
				bool before = window.Multiplayer->Connected();
				window.Multiplayer->Update(dt);
				if (before != window.Multiplayer->Connected())
				{
					std::string status = role == Network::Mode::Join ? "LAN guest" : "LAN host";
					status += window.Multiplayer->Connected() ? " connected" : " waiting for guest";
					glfwSetWindowTitle(window.Handle, (scene.Name + "  |  " + status).c_str());
					std::cerr << status << '\n';
				}
			}
			else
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
				double start = glfwGetTime();
				renderer->Render(displayed, camera, target);
				editor.SubmissionMs = float((glfwGetTime() - start) * 1000.0);
				editor.Stats = renderer->GetStats();
			}
			catch (const std::exception& e)
			{
				editor.Status = e.what();
				renderer->Render(Scene{}, camera, target);
			}
			ui.Draw(editor, displayed, window.Session != nullptr, dt);
			graphics.Present(target, [](VkCommandBuffer commands)
			{
				ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commands);
			});
#else
			renderer->Render(displayed, camera, target);
			graphics.Present(target);
#endif
		}
		graphics.Wait();
		return 0;
	}
}
