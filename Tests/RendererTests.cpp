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
			glm::vec4 p = frame.LightViewProjection * glm::vec4(camera.Target, 1);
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
