#include "Renderer/RenderData.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
	using namespace Strata;
	using namespace Strata::Rendering;

	void Check(bool condition, const char* message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	template<typename Function>
	void CheckInvalid(Function function)
	{
		try
		{
			function();
		}
		catch (const std::invalid_argument&)
		{
			return;
		}
		throw std::runtime_error("Expected std::invalid_argument");
	}

	void TestFrame()
	{
		Scene scene;
		ViewCamera camera;
		CheckInvalid([&] { BuildFrame(scene, camera, 1, 0); });
		CheckInvalid([&] { BuildFrame(scene, camera, 0, 1); });

		CheckInvalid([&] { camera.Projection(0); });
		camera.MinAspect = 1.6f;
		auto portrait = camera.Projection(0.75f);
		auto reference = camera.Projection(1.6f);
		Check(std::abs(portrait[0][0] - reference[0][0]) < 0.0001f &&
			portrait[1][1] < reference[1][1], "Portrait framing lost the horizontal span");
		camera.MinAspect = 0;
		auto frame = BuildFrame(scene, camera, 1600, 900);
		Check(frame.Options == glm::ivec4(0, 0, 1, 0), "Unlit frame toggles");
		glm::vec4 target = frame.ViewProjection * glm::vec4(camera.Target, 1.0f);
		Check(std::abs(target.x) < 0.0001f && std::abs(target.y) < 0.0001f, "View target is centered");
		Check(target.z > 0.0f && target.z < target.w, "Depth must be zero to one");
		glm::vec4 world = frame.InverseViewProjection * (target / target.w);
		Check(glm::distance(glm::vec3(world) / world.w, camera.Target) < 0.001f, "World reconstruction");

		auto& sun = scene.Create("Sun");
		sun.Light = LightComponent{ { 0.25f, 0.5f, 1.0f }, 2.0f, { 0, -4, 0 } };
		scene.Environment.HDRI = "Environments/sky.hdr";
		scene.Environment.SSAO = false;
		scene.Environment.Exposure = 0.7f;
		scene.Environment.Sky = false;
		frame = BuildFrame(scene, camera, 900, 1600);
		Check(frame.Options == glm::ivec4(1, 1, 0, 1), "Shadow and environment settings");
		Check(frame.Environment.y == 0.7f && frame.Background.w == 0.0f, "HDR display parameters");
		Check(frame.Lights[0].Direction == glm::vec4(0, 1, 0, 0), "Direction points toward light");
		Check(frame.Lights[0].Radiance == glm::vec4(0.5f, 1, 2, 0), "Linear light color");

		// Looking straight down must not produce a singular shadow basis.
		for (auto direction : { glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), glm::vec3(1, 2, -3) })
		{
			sun.Light->Direction = direction;
			frame = BuildFrame(scene, camera, 1920, 1080);
			glm::vec4 p = frame.LightViewProjection[0] * glm::vec4(camera.Target, 1);
			Check(std::abs(p.x) < 0.001f && std::abs(p.y) < 0.001f && std::abs(p.z - 0.5f) < 0.001f,
				"Shadow projection center");
			Check(frame.Environment.w > 0.0f, "Positive shadow texel size");
		}

		sun.Light->Intensity = 0.0f;
		Check(BuildFrame(scene, camera, 32, 32).Options.y == 0, "Skip inactive shadow casters");
		scene.Environment.Shadows = false;
		for (int i = 0; i < 10; ++i)
			scene.Create("Fill").Light.emplace();
		frame = BuildFrame(scene, camera, 32, 32);
		Check(frame.Options.x == 8 && frame.Options.y == 0, "Respect light budget and shadow toggle");
	}

	void TestBounds()
	{
		Frustum clip(glm::mat4(1));
		Check(!clip.Intersects({ { 0, 0, -0.02f }, glm::vec3(0.01f) }), "Near plane must use Vulkan depth");
		Check(clip.Intersects({ { 0, 0, -0.02f }, glm::vec3(0.05f) }), "Near straddler was dropped");
		Check(!clip.Intersects({ { 0, 0, 1.5f }, glm::vec3(0.1f) }), "Far plane missed");
		Bounds source{ { 1, 0, 0 }, { 1, 2, 0.1f } };
		TransformComponent transform{ { 0.5f, 0, 0 }, { 0, 0, 90 }, { 2, 3, 1 } };
		auto bounds = source.Transform(transform.Matrix());
		Check(glm::distance(bounds.Center, glm::vec3(0.5f, 2, 0)) < 1e-5f, "Offset center not transformed");
		Check(glm::distance(bounds.Extent, glm::vec3(6, 2, 0.1f)) < 1e-5f, "Incorrect nonuniform bounds");
		Check(clip.Intersects(bounds), "Rotated edge contact disappeared");
	}

	void TestLightTiles()
	{
		Scene parented;
		auto& mount = parented.Create("Mount");
		mount.Transform.Position = { 1, 2, 0 };
		mount.Transform.Rotation.z = 90;
		mount.Transform.Scale.x = 2;
		auto& spot = parented.Create("Spotlight");
		spot.Parent = mount.ID;
		spot.Transform.Position = { 1, 0, 0 };
		spot.Light.emplace().Type = LightType::Spot;
		spot.Light->Direction = { 1, 0, 0 };
		auto& sun = parented.Create("Sun");
		sun.Parent = mount.ID;
		sun.Light.emplace().Direction = { 1, 0, 0 };
		auto transformed = BuildFrame(parented, {}, 256, 256);
		Check(glm::distance(glm::vec3(transformed.Locals[0].Position), glm::vec3(1, 4, 0)) < 1e-5f &&
			glm::distance(glm::vec3(transformed.Locals[0].Direction), glm::vec3(0, 1, 0)) < 1e-5f &&
			glm::distance(glm::vec3(transformed.Lights[0].Direction), glm::vec3(0, -1, 0)) < 1e-5f,
			"Parent transform failed to place or orient lights");

		Scene scene;
		ViewCamera camera{ { 0, 0, 0 }, { 0, 0, -1 }, 90 };
		auto& back = scene.Create("Behind");
		back.Light.emplace().Type = LightType::Point;
		back.Transform.Position.z = 100;
		for (int i = 0; i < 33; ++i)
		{
			auto& entity = scene.Create("Spot");
			entity.Transform.Position = { -3, 3, -5 };
			auto& light = entity.Light.emplace();
			light.Type = LightType::Spot;
			light.Range = 0.15f;
		}
		auto frame = BuildFrame(scene, camera, 129, 129);
		Check(frame.Grid == glm::ivec4(33, 2, 5, 32), "Visible light grid dimensions");
		Check(frame.Options.x == 0 && frame.Options.y == 0, "Local lights consumed sun slots");
		Check(frame.Locals[0].Direction.w < frame.Locals[0].Radiance.w, "Spot cosines reversed");
		std::vector<uint32_t> masks;
		CheckInvalid([&] { BuildLightTiles(frame, 129, 0, masks); });
		CheckInvalid([&] { BuildLightTiles(frame, 0, 129, masks); });
		CheckInvalid([&] { BuildLightTiles(frame, 128, 129, masks); });
		auto invalid = frame;
		invalid.Grid.y = 1;
		CheckInvalid([&] { BuildLightTiles(invalid, 129, 129, masks); });
		BuildLightTiles(frame, 129, 129, masks);
		Check(masks.size() == 50 && masks[0] == UINT32_MAX && masks[1] == 1, "Second mask word lost");
		for (size_t i = 2; i < masks.size(); ++i)
			Check(!masks[i], "Small upper-left spotlight affected distant tiles");
		for (int i = 0; i < 256; ++i)
		{
			auto& point = scene.Create("Eye").Light.emplace();
			point.Type = LightType::Point;
			point.Direction = {};
		}
		scene.Create("Sun").Light.emplace();
		scene.Environment.Cascades = true;
		frame = BuildFrame(scene, camera, 129, 129);
		BuildLightTiles(frame, 129, 129, masks);
		Check(frame.Grid.x == 256 && masks.back() == UINT32_MAX, "Eye-crossing sphere coverage or light limit");
		Check(frame.Options.x == 1 && frame.Options.y == 4, "Local light overflow displaced shadow light");
		for (int i = 1; i < 4; ++i)
		{
			float current = glm::length(glm::vec3(frame.LightViewProjection[i][0]));
			float previous = glm::length(glm::vec3(frame.LightViewProjection[i-1][0]));
			Check(std::abs(3 * current - previous) < 1e-5f, "Cascade footprint did not triple");
		}
	}

	void TestMipmaps()
	{
		CheckInvalid([] { NextMip({}, false); });
		CheckInvalid([] { NextMip({ 2, 1, { 0, 0, 0, 0 } }, true); });
		Image pair{ 2, 1, { 0, 0, 0, 0, 255, 255, 255, 255 } };
		auto linear = NextMip(pair, false);
		auto color = NextMip(pair, true);
		Check(linear.Width == 1 && linear.Height == 1, "Mip extent");
		Check(linear.Pixels == std::vector<uint8_t>{ 128, 128, 128, 128 }, "Linear data downsample");
		Check(color.Pixels == std::vector<uint8_t>{ 188, 188, 188, 128 }, "Linear-light RGB with linear alpha");
		Check(NextMip(color, true).Pixels == color.Pixels, "Single texel stability");

		Image odd{ 1, 3, { 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255 } };
		Check(NextMip(odd, false).Pixels == std::vector<uint8_t>{ 85, 85, 85, 255 }, "Odd height retains last row");
		std::swap(odd.Width, odd.Height);
		Check(NextMip(odd, false).Pixels.front() == 85, "Odd width retains last column");
	}
}

int main()
{
	try
	{
		TestFrame();
		TestBounds();
		TestLightTiles();
		TestMipmaps();
		std::cout << "Renderer frame and mipmap tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
