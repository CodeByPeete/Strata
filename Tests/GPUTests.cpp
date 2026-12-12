#include "Readback.h"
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
	using namespace Strata::Test;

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

	void TestInstancing(Graphics& graphics, SceneRenderer& renderer)
	{
		auto target = graphics.CreateTarget(321, 241);
		Scene scene;
		scene.Environment.SSAO = false;
		scene.Environment.Intensity = 0;
		scene.Environment.Sky = false;
		scene.Environment.Background = {};
		ViewCamera camera{ { 0, 0, 6 }, { 0, 0, 0 }, 45 };
		for (int i = 0; i < 2; ++i)
		{
			auto& block = scene.Create("Block");
			block.Transform.Position.x = i ? 1.0f : -1.0f;
			block.Mesh.emplace().Emission[i] = 4;
		}
		auto& distant = scene.Create("Offscreen caster");
		distant.Mesh.emplace();
		auto& parent = scene.Create("Platform");
		parent.Transform.Position.x = 6;
		distant.Parent = parent.ID;
		auto& sun = scene.Create("Overhead");
		sun.Light.emplace().Direction = { 0, -1, 0 };
		renderer.Render(scene, camera, target);
		auto stats = renderer.GetStats();
		Check(stats.DrawCalls == 1 && stats.VisibleInstances == 2 && stats.CulledInstances == 1 &&
			stats.Triangles == 24, "Camera culling or instance batching failed");
		Check(stats.ShadowDrawCalls == 1 && stats.ShadowInstances == 3, "Offscreen shadow caster dropped");
		auto image = Readback(graphics, target);
		size_t left = (120 * 321 + 110) * 4;
		size_t right = (120 * 321 + 210) * 4;
		Check(image[left] > 200 && image[left+1] < 15 && image[right+1] > 200 && image[right] < 15,
			"Color or transform was shared between instances");
		parent.Transform.Position.x = 0;
		distant.Mesh->Emission.b = 4;
		renderer.Render(scene, camera, target);
		Check(renderer.GetStats().VisibleInstances == 3 && Readback(graphics, target)[(120 * 321 + 160) * 4 + 2] > 200,
			"Moving a parent did not update child culling and instance transforms");
		parent.Transform.Position.x = 6;

		scene.Environment.Cascades = true;
		scene.Environment.ShadowSoftness = 0.025f;
		for (int i = 0; i < 250; ++i)
		{
			auto& marker = scene.Create("Marker");
			marker.Mesh.emplace();
			marker.Transform.Position = { (i % 25 - 12) * 0.2f, (i / 25) * 0.1f, 0.0f };
			marker.Transform.Scale = glm::vec3(0.06f);
		}
		renderer.Render(scene, camera, target);
		stats = renderer.GetStats();
		Check(stats.VisibleInstances == 252 && stats.DrawCalls == 1 &&
			stats.ShadowInstances == 1012 && stats.ShadowDrawCalls == 4, "Cascade instance growth failed");
		scene.Environment.Cascades = false;
		scene.Environment.Shadows = false;
		renderer.Render(scene, camera, target);
		Check(renderer.GetStats().ShadowDrawCalls == 0, "Disabled shadow draws retained");
	}

	void TestEffects(Graphics& graphics, SceneRenderer& renderer)
	{
		auto target = graphics.CreateTarget(255, 197);
		auto scene = MakeScene();
		scene.Environment.HDRI.clear();
		ViewCamera camera{ { 2, 4, 7 }, { 0, 0.9f, 0 }, 45 };
		auto capture = [&]
		{
			renderer.Render(scene, camera, target);
			return Readback(graphics, target);
		};
		const auto baseline = capture();
		scene.Environment.Cascades = true;
		Check(ChangedPixels(baseline, capture()) < 4, "Near cascade changed when atlas enabled");
		scene.Environment.ShadowSoftness = 0.05f;
		Check(ChangedPixels(baseline, capture()) > 10, "Variable penumbra did not affect the image");
		scene.Environment.Cascades = false;
		scene.Environment.ShadowSoftness = 0;
		scene.Environment.FogDensity = 5;
		scene.Environment.FogColor = { 0, 0, 0 };
		Check(Brightness(capture()) < Brightness(baseline), "Black fog did not absorb surface radiance");
		scene.Environment.FogDensity = 0;
		Check(ChangedPixels(baseline, capture()) < 4, "Stale post effects");

		auto& lamp = scene.Create("Local");
		auto& light = lamp.Light.emplace();
		lamp.Transform.Position = { 0, 3, 0 };
		light.Type = LightType::Point;
		light.Range = 6;
		light.Intensity = 80;
		auto point = capture();
		Check(Brightness(point) > Brightness(baseline) && renderer.GetStats().LocalLights == 1,
			"Point lighting did not reach geometry");
		light.Type = LightType::Spot;
		light.Direction = { 0, -1, 0 };
		auto spot = capture();
		Check(Brightness(spot) > Brightness(baseline) && Brightness(spot) < Brightness(point),
			"Spot cone failed to restrict point lighting");
		light.Direction.y = 1;
		Check(ChangedPixels(baseline, capture()) < 4, "Inverted spotlight leaked light");
		light.Type = LightType::Point;
		light.Range = 0.1f;
		Check(ChangedPixels(baseline, capture()) < 4, "Local range cutoff leaked light");

		scene.Find(2)->Mesh->Emission = { 10, 4, 1 };
		const auto source = capture();
		scene.Environment.Bloom = 0.4f;
		const auto halo = capture();
		Check(renderer.GetStats().BloomLevels == 5 && Brightness(halo) > Brightness(source) &&
			ChangedPixels(source, halo) > 500, "Multiscale bloom missing");
		scene.Environment.BloomThreshold = 500;
		Check(ChangedPixels(source, capture()) < 4, "Bloom threshold did not suppress highlights");
		scene.Environment.Bloom = 0;
		Check(ChangedPixels(source, capture()) < 4 && renderer.GetStats().BloomLevels == 0, "Bloom remained enabled");
		scene.Environment.Bloom = 0.5f;
		target = graphics.CreateTarget(1, 1);
		Check(capture().size() == 4 && renderer.GetStats().BloomLevels == 1, "One-pixel bloom target failed");
	}

	void TestTransparency(Graphics& graphics, SceneRenderer& renderer)
	{
		Scene scene;
		scene.Environment.Sky = false;
		scene.Environment.Background = {};
		scene.Environment.Intensity = 0;
		ViewCamera camera{ { 0, 0, 4 }, { 0, 0, 0 }, 45 };
		auto target = graphics.CreateTarget(255, 255);
		auto center = [&]
		{
			renderer.Render(scene, camera, target);
			const auto image = Readback(graphics, target);
			constexpr int middle = (127 * 255 + 127) * 4;
			return glm::ivec3(image[middle], image[middle + 1], image[middle + 2]);
		};

		// Each pane multiplies 2/3 texture alpha by 3/4 material alpha. Drawing them in reverse
		// scene order produces linear RGB (0.5, 0.25, 0).
		// The range below allows a few quantization steps around the filmic sRGB result.
		auto& red = scene.Create("Red");
		red.Mesh.emplace().SetSource("Models/Glass.glb");
		red.Mesh->Emission.r = 1;
		red.Transform.Position.z = 0.75f;
		auto& green = scene.Create("Green");
		green.Mesh.emplace().SetSource("Models/Glass.glb");
		green.Mesh->Emission.g = 1;
		green.Transform.Position.z = -0.75f;
		auto pair = center();
		Check(std::abs(pair.r - 206) < 4 && std::abs(pair.g - 165) < 4 && pair.b == 0,
			"Transparent layers should composite back to front in linear space");
		Check(renderer.GetStats().VisibleInstances == 2 && renderer.GetStats().DrawCalls == 1,
			"Adjacent transparent instances were not batched");
		std::swap(red.Transform.Position, green.Transform.Position);
		Check(center() == glm::ivec3(pair.g, pair.r, 0), "Moving glass did not reverse the blend order");

		auto& cube = scene.Create("Opaque");
		cube.Mesh.emplace().Emission.b = 1;
		Check(center() == glm::ivec3(0, pair.r, pair.r), "Opaque depth did not reject the far pane");
		cube.Transform.Position.z = 1.5f;
		auto blocked = center();
		Check(!blocked.r && !blocked.g && std::abs(blocked.b - 232) < 4, "Glass was visible through an opaque surface");
		cube.Mesh->Visible = false;
		red.Mesh->Visible = false;
		green.Transform.Rotation.y = 180;
		Check(center() == glm::ivec3(0), "Single-sided pane showed its back face");
		green.Transform.Rotation.y = 0;
		green.Transform.Scale.x = -1;
		Check(center() == glm::ivec3(0, pair.r, 0), "Mirroring changed the front of a pane");

		green.Transform.Position.z = 0;
		green.Mesh->Emission = {};
		auto& lamp = scene.Create("Lamp");
		lamp.Transform.Position = { 1, 0, 1 };
		auto& light = lamp.Light.emplace();
		light.Type = LightType::Point;
		Check(center().g > 80, "Forward material missed tiled point lighting");
		green.Transform.Scale = { 1, 1, 0 };
		Check(center().g > 80, "Flattening a pane produced an undefined surface normal");
		green.Transform.Scale = glm::vec3(1);
		light.Type = LightType::Directional;
		light.Direction = { -1, 0, -1 };
		Check(center().g > 100 && renderer.GetStats().ShadowDrawCalls == 0, "Glass cast an opaque shadow");
		cube.Transform.Position = lamp.Transform.Position;
		cube.Transform.Scale = glm::vec3(0.35f);
		cube.Mesh->Visible = true;
		scene.Environment.Cascades = true;
		scene.Environment.ShadowSoftness = 0.02f;
		Check(center().g < 10 && renderer.GetStats().ShadowDrawCalls == 4, "Glass missed the opaque caster");
		scene.Environment.Shadows = false;
		Check(center().g > 100, "Disabling shadows did not relight the pane");
	}

	void TestAnimation(Graphics& graphics, SceneRenderer& renderer)
	{
		Scene scene;
		scene.Environment.SSAO = false;
		scene.Environment.Sky = false;
		ViewCamera camera{ { 0.33f, 5.6f, 2.5f }, { 0.33f, 5.6f, 0 }, 26 };
		auto target = graphics.CreateTarget(321, 241);
		auto capture = [&]
		{
			renderer.Render(scene, camera, target);
			return Readback(graphics, target);
		};
		auto& first = scene.Create("Port tower");
		first.Mesh.emplace().SetSource("Models/Lighthouse.glb");
		auto rest = capture();
		first.Mesh->Animation = "Breeze";
		first.Mesh->AnimationTime = 0.25f;
		auto wave = capture();
		Check(ChangedPixels(rest, wave) > 200, "First pose upload did not reach the vertex shader");
		first.Mesh->AnimationTime = 0.8f;
		Check(ChangedPixels(wave, capture()) > 200, "Animated vertices froze");
		first.Mesh->AnimationTime = 0.25f;

		auto& second = scene.Create("Starboard tower");
		second.Mesh = first.Mesh;
		second.Transform.Position.x = 0.55f;
		auto paired = capture();
		Check(renderer.GetStats().VisibleInstances > renderer.GetStats().DrawCalls, "Skinning disabled instancing");
		second.Mesh->Animation = "Gale";
		second.Mesh->AnimationTime = 0.62f;
		auto changed = capture();
		Check(ChangedPixels(paired, changed) > 100, "Second animation palette did not change");
		for (int y = 0; y < 241; ++y)
		{
			auto offset = size_t(y) * 321 * 4;
			Check(std::memcmp(changed.data() + offset, paired.data() + offset, 155 * 4) == 0,
				"One clip changed another entity's pose");
		}
		second.Mesh->Visible = false;
		Check(ChangedPixels(wave, capture()) < 4, "Palette reallocation altered first pose");
		first.Mesh->Animation = "Absent";
		bool rejected = false;
		try
		{
			capture();
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		Check(rejected, "Renderer accepted missing clip");
		first.Mesh->Animation = "Breeze";
		Check(ChangedPixels(wave, capture()) < 4, "Renderer did not recover from missing clip");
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

		TestInstancing(graphics, renderer);
		TestEffects(graphics, renderer);
		TestTransparency(graphics, renderer);
		TestAnimation(graphics, renderer);
		const auto baseline = capture();
		Check(ChangedPixels(baseline, capture()) < 4, "Static frames were unstable");
		HudCommand banner{ HudShape::Rectangle };
		banner.Position = { 100, 100 };
		banner.Size = { 1080, 100 };
		banner.Color = { 1, 0, 0, 1 };
		banner.Radius = 24;
		scene.Hud.Commands.push_back(banner);
		const auto overlay = capture();
		const auto first = (68 * 321 + 160) * 4;
		Check(overlay[first] == 255 && !overlay[first + 1] && !overlay[first + 2], "HUD Y axis or aspect fit");
		HudCommand caption{ HudShape::Text };
		caption.Text = "STRATA";
		caption.Position = { 640, 100 };
		caption.Radius = 96;
		caption.Align = TextAlign::Center;
		scene.Hud.Commands.push_back(caption);
		Check(ChangedPixels(overlay, capture()) > 100, "HUD text missing");
		scene.Hud.Clear();
		Check(ChangedPixels(baseline, capture()) < 4, "HUD leaked across ticks");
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
