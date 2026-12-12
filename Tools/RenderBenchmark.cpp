#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Scene.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace
{
	using namespace Strata;
	using Json = nlohmann::json;

	constexpr int Warmup = 60;
	constexpr int Frames = 240;
	constexpr int Width = 1920;
	constexpr int Height = 1080;

	Scene MakeGrid()
	{
		Scene scene;
		for (int y = 0; y < 50; ++y)
		{
			for (int x = 0; x < 100; ++x)
			{
				auto& entity = scene.Create("Marker");
				entity.Mesh.emplace().Color = { float(x) / 99, float(y) / 49, 0.2f };
				entity.Transform.Scale = glm::vec3(0.135f);
				entity.Transform.Position = { 0.16f * (x - 49.5f), 0.16f * (y - 24.5f), 0 };
			}
		}
		scene.Create("Sun").Light.emplace();
		return scene;
	}

	void AddLights(Scene& scene)
	{
		for (int y = 0; y < 8; ++y)
		{
			for (int x = 0; x < 16; ++x)
			{
				auto& entity = scene.Create("Lamp");
				auto& lamp = entity.Light.emplace();
				lamp.Type = LightType::Point;
				lamp.Range = 1.5f;
				lamp.Intensity = 1;
				entity.Transform.Position = { x - 7.5f, y - 3.5f, 0.5f };
			}
		}
	}

	Json Measure(Graphics& graphics, SceneRenderer& renderer, nvrhi::ITexture* output,
		const Scene& scene, const ViewCamera& camera)
	{
		using Clock = std::chrono::steady_clock;
		std::array<double, Frames> samples;
		for (int i = -Warmup; i < Frames; ++i)
		{
			const auto start = Clock::now();
			renderer.Render(scene, camera, output);
			graphics.Wait();
			const auto elapsed = Clock::now() - start;
			if (i >= 0)
				samples[i] = std::chrono::duration<double, std::milli>(elapsed).count();
		}
		const auto stats = renderer.GetStats();
		std::sort(samples.begin(), samples.end());
		return {
			{ "MedianMs", (samples[Frames / 2] + samples[Frames / 2 - 1]) / 2 },
			{ "P95Ms", samples[(Frames * 95 + 99) / 100 - 1] },
			{ "DrawCalls", stats.DrawCalls }, { "VisibleInstances", stats.VisibleInstances },
			{ "CulledInstances", stats.CulledInstances }, { "ShadowDrawCalls", stats.ShadowDrawCalls },
			{ "ShadowInstances", stats.ShadowInstances }, { "Triangles", stats.Triangles },
			{ "LocalLights", stats.LocalLights }, { "DirectionalLights", stats.DirectionalLights }
		};
	}

	Json Run(const char* root, const char* shaders)
	{
		auto demo = Scene::Load(ResolveAsset(root, "Scenes/Observatory.scene.json"));
		Graphics graphics;
		VkPhysicalDeviceProperties props;
		vkGetPhysicalDeviceProperties(graphics.PhysicalDevice, &props);
		SceneRenderer renderer(graphics.RHI, shaders, root);
		auto output = graphics.CreateTarget(Width, Height);
		Json results = {
			{ "Device", std::string(props.deviceName) }, { "Warmup", Warmup },
			{ "Frames", Frames }, { "Width", Width }, { "Height", Height }
		};

		results["Skywatch"] = Measure(graphics, renderer, output, demo, ViewCamera::FromScene(demo));
		auto scene = MakeGrid();
		ViewCamera camera{ { 0, 0, 12 }, { 0, 0, 0 }, 45 };
		results["Grid"] = Measure(graphics, renderer, output, scene, camera);
		AddLights(scene);
		results["LitGrid"] = Measure(graphics, renderer, output, scene, camera);
		camera.Position.z = 6;
		results["CloseGrid"] = Measure(graphics, renderer, output, scene, camera);
		return results;
	}
}

int main(int argc, char** argv)
{
	try
	{
		if (argc != 3)
			throw std::invalid_argument("Usage: RenderBenchmark <sandbox> <shader-directory>");
		std::cout << Run(argv[1], argv[2]).dump(2) << '\n';
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
