#include "Simulation/Simulation.h"
#include "Scene/Scene.h"

#include <GLFW/glfw3.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using namespace Strata;

namespace
{
	constexpr float Step = 1.0f / 60.0f;

	void Expect(bool condition, std::string_view message)
	{
		if (!condition)
			throw std::runtime_error(std::string(message));
	}

	template<typename Function>
	void ExpectFailure(Function action, std::string_view message)
	{
		try
		{
			action();
		}
		catch (const std::exception& error)
		{
			if (std::string_view(error.what()).find(message) != std::string_view::npos)
				return;
			throw;
		}
		throw std::runtime_error("Expected error containing " + std::string(message));
	}

	struct Project
	{
		fs::path Path = "SimulationTest-" + std::to_string(std::random_device{}());
		Scene World;
		Simulation Session{ World, Path, false };

		Project()
		{
			Expect(fs::create_directory(Path), "Cannot create isolated test project");
		}

		~Project()
		{
			std::error_code ignored;
			fs::remove_all(Path, ignored);
		}

		Entity& Script(const std::string& filename, const std::string& source)
		{
			std::ofstream out;
			out.exceptions(std::ios::failbit | std::ios::badbit);
			out.open(Path / filename);
			out << source;
			out.close();
			auto& entity = World.Create(filename);
			entity.Script = ScriptComponent{ filename };
			return entity;
		}
	};

	void Timesteps()
	{
		Project project;
		auto& entity = project.Script("Clock.lua", R"(
			local ticks = 0
			function on_update(self, dt)
				assert(math.abs(dt - 1 / 60) < 1e-6)
				ticks = ticks + 1
				scene.set(self, "transform", {position = {ticks, 0, 0}})
			end
		)");
		auto& session = project.Session;
		ExpectFailure([&] { session.Update(Step); }, "Start");
		session.Start();
		ExpectFailure([&] { session.Start(); }, "already");
		ExpectFailure([&] { session.Update(-1); }, "timestep");
		ExpectFailure([&] { session.Update(std::numeric_limits<float>::quiet_NaN()); }, "timestep");
		session.Update(Step / 2);
		Expect(entity.Transform.Position.x == 0, "Partial timestep advanced simulation");
		session.Update(Step / 2);
		Expect(entity.Transform.Position.x == 1, "Did not accumulate partial timestep");
		session.Update(1.0f);
		Expect(entity.Transform.Position.x == 16, "Debugger stall should advance at most 15 ticks");
	}

	void Physics()
	{
		Project project;
		auto& floor = project.World.Create("Floor");
		floor.Transform.Position.y = -0.5f;
		floor.Transform.Scale = { 10, 1, 10 };
		floor.RigidBody.emplace().Dynamic = false;

		auto& ball = project.World.Create("Ball");
		ball.Transform.Position = { 2, 3, 0 };
		ball.RigidBody.emplace().Sphere = true;
		ball.RigidBody->Restitution = 0;

		auto& box = project.World.Create("Box");
		box.Transform.Position = { -2, 4, 0 };
		box.Transform.Scale = { 1, 2, 1 };
		box.RigidBody.emplace().Restitution = 0;
		project.Session.Start();
		project.Session.Update(Step);
		Expect(ball.Transform.Position.y < 3 && ball.RigidBody->Velocity.y < 0, "No gravity");
		for (int tick = 0; tick < 240; ++tick)
			project.Session.Update(Step);

		Expect(std::abs(ball.Transform.Position.y - 0.5f) < 0.03f, "Sphere did not settle on floor");
		Expect(std::abs(box.Transform.Position.y - 1.0f) < 0.03f, "Box did not settle on floor");
		Expect(floor.Transform.Position.y == -0.5f, "Static body moved");
		auto ballID = ball.ID;
		project.World.Destroy(ballID);
		floor.RigidBody.reset();
		project.Session.Update(Step);
		box.Transform.Position.y = 3;
		box.Transform.Scale = { 1, 1, 1 };
		box.RigidBody->Sphere = true;
		box.RigidBody->Velocity = { 1, 3, 0 };
		project.Session.Update(Step);
		Expect(box.Transform.Position.y > 3 && box.Transform.Position.x > -2, "Rebuilt body ignored pose or velocity");
		for (int tick = 0; tick < 120; ++tick)
			project.Session.Update(Step);
		Expect(box.Transform.Position.y < 0, "Removed collider is still active");
		box.RigidBody->Friction = -1;
		ExpectFailure([&] { project.Session.Update(Step); }, "RigidBody");
	}

	void Input()
	{
		Project project;
		auto& entity = project.Script("Input.lua", R"(
			local x, y = 0, 0
			function on_update(self)
				if input.pressed("Space") then x = x + 1 end
				if input.down(32) then y = y + 1 end
				scene.set(self, "transform", {position = {x, y, 0}})
			end
		)");
		project.Session.Start();
		project.Session.SetKey(GLFW_KEY_SPACE, true);
		project.Session.Update(Step / 2);
		project.Session.SetKey(GLFW_KEY_SPACE, true);
		project.Session.Update(Step * 2);
		Expect(entity.Transform.Position == glm::vec3(1, 2, 0), "Key repeat leaked as a new press");
		project.Session.SetKey(GLFW_KEY_SPACE, false);
		project.Session.SetKey(GLFW_KEY_SPACE, true);
		project.Session.SetKey(GLFW_KEY_SPACE, false);
		project.Session.Update(Step);
		Expect(entity.Transform.Position == glm::vec3(2, 2, 0), "Lost fast tap");
		project.Session.SetPaused(true);
		project.Session.SetKey(GLFW_KEY_SPACE, true);
		project.Session.Update(2 * Step);
		Expect(entity.Transform.Position == glm::vec3(2, 2, 0), "Simulation advanced during pause");
		project.Session.SetPaused(false);
		project.Session.Update(Step);
		Expect(entity.Transform.Position == glm::vec3(2, 3, 0), "Paused press was queued or held state lost");
	}

	void ScriptLifecycle()
	{
		Project project;
		project.Script("Parent.lua", R"(
			function on_create(self)
				scene.destroy(scene.find("Deleted.lua"))
				local child = scene.create("Child")
				scene.set(child, "script", {source = "Child.lua"})
				scene.destroy(self)
			end
			function on_update() error("Deleted entity received update") end
		)");
		project.Script("Deleted.lua", "error('Removed before launch')");
		project.Script("SelfDeleting.lua", R"(
			scene.destroy(scene.find("SelfDeleting.lua"))
			function on_create() error("Deleted entity received on_create") end
		)");
		auto& sibling = project.Script("Child.lua", R"(
			local x = 0
			function on_create(self)
				assert(not io and not os and not require and not debug and not loadfile and not load)
				scene.set(self, "mesh", {source = "Sphere", color = {0, 0.2, 1}, visible = true})
			end
			function on_update(self)
				x = x + 1
				scene.set(self, "transform", {position = {x, 0, 0}})
			end
		)");
		project.Session.Start();
		Expect(project.World.Entities.size() == 2, "Spawn or destruction failed");
		auto& child = project.World.Entities.rbegin()->second;
		Expect(!child.Mesh && sibling.Mesh, "New script ran before next tick");
		project.Session.Update(Step);
		Expect(child.Mesh && child.Mesh->Source == "Sphere", "Spawned script did not start");
		Expect(child.Transform.Position.x == 1 && sibling.Transform.Position.x == 1, "Lua state leaked across entities");
		child.Script.reset();
		project.Session.Update(Step);
		Expect(child.Transform.Position.x == 1 && sibling.Transform.Position.x == 2, "Removed script still running");
	}

	void ScriptPhysics()
	{
		Project project;
		auto& floor = project.World.Create("Floor");
		floor.RigidBody.emplace().Dynamic = false;
		auto& ball = project.Script("Ball.lua", R"(
			local ticks = 0
			function on_create(self)
				scene.set(self, "body", {mass = 2, dynamic = true, sphere = true, restitution = 0})
				scene.set(self, "transform", {position = {0, 0.9, 0}})
			end
			function on_update(self)
				ticks = ticks + 1
				if ticks == 2 then
					assert(scene.overlaps(self, scene.find("Floor")))
					scene.impulse(self, 0, 10, 0)
				end
			end
		)");
		project.Session.Start();
		project.Session.Update(Step * 2);
		Expect(ball.RigidBody->Velocity.y > 4.5f && ball.RigidBody->Velocity.y < 5.2f, "Impulse should divide by mass");
	}

	void ScriptErrors()
	{
		const std::pair<const char*, const char*> failures[] = {
			{ "while true do end", "budget" },
			{ "local x = string.rep('a', 20000000)", "memory" },
			{ "function broken(", "Bad.lua" },
			{ "error({})", "Lua error" },
			{ "on_create = 2", "must be a function" },
			{ "scene.set(1, 'body', {mass = 0})", "RigidBody" },
			{ "scene.set(1, 'mesh', {colour = {1,1,1}})", "Unknown field" },
			{ "scene.get(1, 'bad')", "Unknown component" },
			{ "scene.get(4294967297, 'body')", "Invalid entity" },
			{ "scene.get('1', 'body')", "number" },
			{ "scene.set(1, 'transform', nil)", "Cannot remove" },
			{ "scene.set(1, 'transform', {scale = {1, 2}})", "three vector" },
			{ "scene.set(1, 'transform', {scale = {1, 2, 0/0}})", "finite" },
			{ "scene.set(1, 'mesh', {visible = 'yes'})", "boolean" },
			{ "scene.impulse(1, 1, 2, 3)", "dynamic body" },
			{ "scene.spawn('../Other.prefab.json')", "outside project" },
			{ "scene.play(1)", "No audio" },
			{ "input.down('NoKey')", "Unknown key" },
			{ "input.pressed(4294967328)", "Unknown key" },
			{ "function on_update(self) error('inside update') end", "inside update" },
		};
		for (const auto& [source, expected] : failures)
		{
			Project project;
			auto& entity = project.Script("Bad.lua", source);
			ExpectFailure([&]
			{
				project.Session.Start();
				project.Session.Update(Step);
			}, expected);
			Expect(!entity.Mesh && !entity.RigidBody && entity.Transform.Scale == glm::vec3(1), "Partial component mutation");
			ExpectFailure([&] { project.Session.Update(Step); }, "failed session");
		}
	}

	void AudioErrors()
	{
		Project project;
		auto& entity = project.World.Create("Invalid audio");
		entity.Audio = AudioComponent{ "Invalid.wav" };
		std::ofstream(project.Path / "Invalid.wav") << "Invalid data";
		ExpectFailure([&] { project.Session.Start(); }, "Invalid.wav");
	}

	void Showcase(const fs::path& sandbox)
	{
		Scene world;
		auto& entity = world.Create("Orb");
		entity.Mesh.emplace().Source = "Sphere";
		entity.RigidBody.emplace().Sphere = true;
		entity.Script = ScriptComponent{ "Scripts/Showcase.lua" };
		entity.Audio = AudioComponent{ "Audio/Chime.wav", 0.3f, true, true };
		Simulation simulation(world, sandbox, false);
		simulation.Start();
		simulation.SetKey(GLFW_KEY_SPACE, true);
		simulation.SetKey(GLFW_KEY_D, true);
		simulation.Update(Step);
		Expect(world.Entities.size() == 1, "Showcase leaked transient entities");
		Expect(entity.Transform.Position.y > 0 && entity.Transform.Position.x > 0, "Showcase controls failed");
		simulation.SetKey(GLFW_KEY_D, false);
		simulation.SetKey(GLFW_KEY_R, true);
		simulation.Update(Step);
		Expect(entity.Transform.Position.x == 0 && entity.Transform.Position.y < 0, "Reset failed");
		for (int tick = 0; tick < 60; ++tick)
			simulation.Update(Step);
		world.Destroy(entity.ID);
		simulation.Update(Step);
	}
}

int main(int argc, char** argv)
{
	try
	{
		Expect(argc == 3, "Usage: SimulationTests <test> <sandbox>");
		const std::map<std::string, void (*)()> tests{
			{ "Timesteps", Timesteps }, { "Physics", Physics }, { "Input", Input },
			{ "ScriptLifecycle", ScriptLifecycle }, { "ScriptPhysics", ScriptPhysics },
			{ "ScriptErrors", ScriptErrors }, { "AudioErrors", AudioErrors }
		};
		if (std::string_view(argv[1]) == "Showcase")
			Showcase(argv[2]);
		else
			tests.at(argv[1])();
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
