#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace
{
	using namespace Strata;
	using Pixels = std::vector<uint8_t>;

	void Check(bool condition, const char* message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	Pixels Readback(Graphics& graphics, nvrhi::ITexture* texture)
	{
		const auto& desc = texture->getDesc();
		auto& device = graphics.RHI;
		auto staging = device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		auto commands = device->createCommandList();
		Check(staging && commands, "Staging allocation failed");
		commands->open();
		commands->copyTexture(staging, {}, texture, {});
		commands->close();
		device->executeCommandList(commands);
		graphics.Wait();

		const size_t rowSize = size_t(desc.width) * 4;
		Pixels pixels(rowSize * desc.height);
		size_t pitch;
		auto source = static_cast<uint8_t*>(device->mapStagingTexture(staging, {}, nvrhi::CpuAccessMode::Read, &pitch));
		Check(source && pitch >= rowSize, "Invalid staging map");
		for (uint32_t y = 0; y < desc.height; ++y)
			std::memcpy(&pixels[y * rowSize], source + y * pitch, rowSize);
		device->unmapStagingTexture(staging);
		for (size_t i = 3; i < pixels.size(); i += 4)
			Check(pixels[i] == 255, "Output alpha must be opaque");
		return pixels;
	}

	// Feature comparisons avoid vendor-specific reference images. Ignore rounding noise.
	size_t ChangedPixels(const Pixels& a, const Pixels& b)
	{
		Check(a.size() == b.size(), "Cannot compare different frame sizes");
		size_t changed = 0;
		for (size_t i = 0; i < a.size(); i += 4)
		{
			for (int c = 0; c < 3; ++c)
			{
				if (std::abs(a[i + c] - b[i + c]) > 2)
				{
					++changed;
					break;
				}
			}
		}
		return changed;
	}

	uint64_t Brightness(const Pixels& pixels)
	{
		uint64_t sum = 0;
		for (size_t i = 0; i < pixels.size(); i += 4)
			sum += pixels[i] + pixels[i + 1] + pixels[i + 2];
		return sum;
	}

	Scene MakeScene()
	{
		Scene scene;
		auto& ground = scene.Create("Ground");
		ground.Transform.Position.y = -0.5f;
		ground.Transform.Scale = { 9.0f, 1.0f, 9.0f };
		ground.Mesh.emplace().Color = glm::vec3(0.35f);

		auto& ball = scene.Create("Copper");
		ball.Transform.Position = { -0.9f, 1.0f, 0.0f };
		ball.Transform.Scale = glm::vec3(2.0f);
		ball.Mesh = MeshComponent{ "Sphere", { 0.7f, 0.3f, 0.1f }, 0.95f, 0.18f };

		auto& pillar = scene.Create("Ceramic");
		pillar.Transform.Position = { 0.95f, 1.0f, 0.0f };
		pillar.Transform.Scale = { 1.5f, 2.0f, 1.5f };
		pillar.Mesh = MeshComponent{ "Cylinder", { 0.15f, 0.5f, 0.7f } };

		auto& sun = scene.Create("Sun");
		sun.Light.emplace().Direction = { 0.5f, -1.0f, 0.4f };
		scene.Environment.HDRI = "Environments/Kloppenheim.hdr";
		scene.Environment.Sky = false;
		return scene;
	}

	void TestRenderer(const char* root, const char* shaders)
	{
		Graphics graphics;
		SceneRenderer renderer(graphics.RHI, shaders, root);
		Scene scene = MakeScene();
		ViewCamera camera{ { 2, 4, 7 }, { 0, 0.9f, 0 }, 45 };
		auto target = graphics.CreateTarget(321, 241);
		auto capture = [&]
		{
			renderer.Render(scene, camera, target);
			return Readback(graphics, target);
		};

		try
		{
			graphics.CreateTarget(0, 100);
			throw std::runtime_error("Accepted a zero-width viewport");
		}
		catch (const std::invalid_argument&) {}

		auto wrong = graphics.RHI->createTexture(nvrhi::TextureDesc().setFormat(nvrhi::Format::RGBA16_FLOAT)
			.setWidth(32).setHeight(32).setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
		Check(wrong != nullptr, "Could not create test texture");
		for (nvrhi::ITexture* invalid : { wrong.Get(), static_cast<nvrhi::ITexture*>(nullptr) })
		{
			try
			{
				renderer.Render(scene, camera, invalid);
				throw std::runtime_error("Renderer accepted invalid target");
			}
			catch (const std::invalid_argument&) {}
		}

		const auto baseline = capture();
		Check(ChangedPixels(baseline, capture()) < 4, "Static frames were unstable");
		scene.Environment.HDRI = "Environments/missing.hdr";
		bool rejected = false;
		try
		{
			renderer.Render(scene, camera, target);
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		Check(rejected, "Missing panorama was accepted");
		scene.Environment.HDRI = "Environments/Kloppenheim.hdr";
		Check(ChangedPixels(baseline, capture()) < 4, "Render did not recover from a failed panorama load");

		scene.Environment.SSAO = false;
		auto noAO = capture();
		Check(ChangedPixels(baseline, noAO) > 50 && Brightness(noAO) > Brightness(baseline),
			"SSAO should darken surface contacts");
		scene.Environment.SSAO = true;
		scene.Environment.Shadows = false;
		auto noShadows = capture();
		Check(ChangedPixels(baseline, noShadows) > 100 && Brightness(noShadows) > Brightness(baseline),
			"Directional shadow map did not occlude light");
		scene.Environment.Shadows = true;
		scene.Environment.Sky = true;
		Check(ChangedPixels(baseline, capture()) > 1000, "Sky toggle did not affect the background");
		scene.Environment.Sky = false;
		scene.Environment.Exposure = 0.25f;
		Check(Brightness(capture()) < Brightness(baseline), "Exposure should scale linear HDR radiance");
		scene.Environment.Exposure = 1.0f;
		scene.Environment.HDRI.clear();
		Check(ChangedPixels(baseline, capture()) > 1000, "HDR lighting was absent when the sky was hidden");
		scene.Environment.HDRI = "Environments/Kloppenheim.hdr";
		renderer.ClearAssetCache();
		Check(ChangedPixels(baseline, capture()) < 4, "Reload changed scene output");
		camera.Position.x *= -1.0f;
		Check(ChangedPixels(baseline, capture()) > 1000, "Moving the camera did not update the image");
		camera.Position.x *= -1.0f;

		// Record consecutive frames before waiting, then replace the output at the same
		// dimensions. A renderer retaining the old framebuffer would leave this one blank.
		renderer.Render(scene, camera, target);
		target = graphics.CreateTarget(321, 241);
		Check(ChangedPixels(baseline, capture()) < 4, "Switching output at fixed size failed");
		target = graphics.CreateTarget(137, 199);
		Check(capture().size() == 137 * 199 * 4, "Viewport resize failed");

		scene = {};
		scene.Environment.Sky = false;
		scene.Environment.Background = { 0.0f, 0.5f, 0.0f };
		const auto clear = capture();
		for (size_t i = 0; i < clear.size(); i += 4)
			Check(clear[i] == 0 && clear[i + 1] > 128 && clear[i + 2] == 0, "Stale geometry in empty scene");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Check(argc == 3, "Expected project root and shader directory");
		TestRenderer(argv[1], argv[2]);
		std::cout << "Vulkan rendering and readback tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
