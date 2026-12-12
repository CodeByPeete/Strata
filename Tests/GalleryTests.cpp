#include "Readback.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Scene.h"
#include "Simulation/Simulation.h"

#include <stb_image.h>

#include <cmath>
#include <iostream>
#include <memory>

namespace
{
	using namespace Strata;
	using namespace Strata::Test;

	constexpr int Width = 544, Height = 306;

	// The library covers double as reference frames. Permit minor differences in
	// filtering and rasterization but bound both average error and outlier area.
	void Compare(const Pixels& pixels, const char* cover)
	{
		int width, height, channels;
		std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> reference(
			stbi_load(cover, &width, &height, &channels, 4), stbi_image_free);
		Check(reference && width == Width && height == Height, "Missing or incorrectly sized cover");
		int error = 0, outliers = 0;
		for (size_t i = 0; i < pixels.size(); i += 4)
		{
			bool different = false;
			for (int c = 0; c < 3; ++c)
			{
				int delta = std::abs(pixels[i + c] - reference.get()[i + c]);
				error += delta;
				different |= delta > 24;
			}
			outliers += different;
		}
		double mean = double(error) / (Width * Height * 3);
		double fraction = double(outliers) / (Width * Height);
		std::cout << "Mean RGB absolute error " << mean << "/255, outliers " << fraction * 100 << "%\n";
		Check(mean < 2.0 && fraction < 0.02, "Game frame differs from its reference");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Check(argc == 6, "Expected game, shaders, cover, tick count and held key");
		std::filesystem::path root(argv[1]);
		auto scene = Scene::Load(root / "Scenes/Main.scene.json");
		Simulation simulation(scene, root, false);
		simulation.Start();
		simulation.SetKey(std::stoi(argv[5]), true);
		int ticks = std::stoi(argv[4]);
		for (int i = 0; i < ticks; ++i)
			simulation.Step();
		Check(!scene.Hud.Commands.empty(), "Game submitted no HUD");
		scene.Hud.Clear();
		Graphics graphics;
		SceneRenderer renderer(graphics.RHI, argv[2], root);
		auto target = graphics.CreateTarget(Width, Height);
		renderer.Render(scene, ViewCamera::FromScene(scene), target);
		Compare(Readback(graphics, target), argv[3]);
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
