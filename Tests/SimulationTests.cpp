#include "Simulation/Simulation.h"
#include "Simulation/WaveRecorder.h"
#include "Scene/Scene.h"

#include <GLFW/glfw3.h>

#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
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

	void SingleStep()
	{
		Project project;
		auto& entity = project.Script("Count.lua", R"(
			local ticks = 0
			function on_update(self)
				ticks = ticks + 1
				scene.set(self, "transform", {position = {ticks, 0, 0}})
			end
		)");
		auto& session = project.Session;
		ExpectFailure([&] { session.Step(); }, "Start");
		session.Start();
		session.Update(Step * 0.75f);
		session.SetPaused(true);
		session.Step();
		session.Update(1);
		Expect(entity.Transform.Position.x == 1, "Manual step consumed time or unpaused the session");
		session.SetPaused(false);
		session.Update(Step * 0.5f);
		Expect(entity.Transform.Position.x == 2, "Manual step lost the fractional accumulator");
		// 32-bit dt passed to Update repeatedly would eventually accumulate an extra tick.
		for (int i = 0; i < 50; ++i)
			session.Step();
		Expect(entity.Transform.Position.x == 52, "Manual stepping advanced the wrong number of ticks");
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

	void ScriptPropertiesTest()
	{
		Project project;
		auto& first = project.Script("Move.lua", R"(
			function on_create(self)
				local p = scene.get(self, "script").properties
				assert(p.banner == "hello" and p.precise == 0.123456789)
				p.precise = 0
				scene.set(self, "script", {properties = {calls = 1}})
			end
			function on_update(self)
				local p = scene.get(self, "script").properties
				assert(p.calls == 1 and p.precise == 0.123456789 and p.banner == "hello")
				if p.enabled then
					scene.set(self, "transform", {position = {p.speed, 0, 0}})
				end
			end
		)");
		first.Script->Properties = { { "speed", 3.5 }, { "enabled", true },
			{ "banner", std::string("hello") }, { "precise", 0.123456789 } };
		auto& second = project.World.Create("Second");
		second.Script = first.Script;
		second.Script->Properties["enabled"] = false;
		project.Session.Start();
		project.Session.Step();
		Expect(first.Transform.Position.x == 3.5f && second.Transform.Position.x == 0,
			"Properties shared between script instances");
		first.Script->Properties["speed"] = 6.0;
		project.Session.Step();
		Expect(first.Transform.Position.x == 6, "Runtime property change was not visible");
	}

	void ScriptPropertyErrors()
	{
		Project project;
		auto& entity = project.Script("Types.lua", R"(
			function on_update(self)
				scene.set(self, "script", {properties = {enabled = 1, speed = 5}})
			end
		)");
		entity.Script->Properties["enabled"] = false;
		project.Session.Start();
		ExpectFailure([&] { project.Session.Step(); }, "Type mismatch");
		Expect(entity.Script->Properties.size() == 1 && !std::get<bool>(entity.Script->Properties.at("enabled")),
			"Invalid patch changed script properties");
		ExpectFailure([&] { project.Session.Step(); }, "failed session");
	}

	void BodyControls()
	{
		Project project;
		auto& entity = project.Script("Spin.lua", R"(
			function on_create(self)
				scene.set(self, "body", {gravity = false, angular_velocity = {0, math.pi, 0}})
			end
			function on_update(self)
				local body = scene.get(self, "body")
				if input.pressed("L") then
					assert(body.angular_velocity[2] > 3 and not body.gravity)
					scene.set(self, "body", {gravity = true, angular_velocity = {0, 0, 0}, lock_rotation = true})
				end
			end
		)");
		project.Session.Start();
		project.Session.Step();
		Expect(entity.Transform.Position.y == 0, "Disabled gravity affected position");
		float angle = entity.Transform.Rotation.y;
		Expect(std::abs(angle - 3) < 0.01f, "Wrong angular velocity units");
		project.Session.SetKey(GLFW_KEY_L, true);
		project.Session.Step();
		Expect(entity.Transform.Position.y < 0 && entity.RigidBody->LockRotation, "Gravity or lock was ignored");
		Expect(std::abs(angle - entity.Transform.Rotation.y) < 0.01f, "Locked body rotated");
	}

	void Raycasts()
	{
		Project project;
		for (int i = 0; i < 3; ++i)
		{
			auto& entity = project.World.Create("Collider");
			entity.Transform.Position = { 0, 0, float(-2 - 2 * i) };
			entity.RigidBody.emplace().Dynamic = false;
			entity.RigidBody->Trigger = i == 0;
			entity.RigidBody->Sphere = i == 2;
		}
		project.Script("Trace.lua", R"(
			local start, finish = {0,0,0}, {0,0,-10}
			local tick = 0
			function on_update()
				tick = tick + 1
				if tick == 1 then
					assert(scene.raycast(start, finish) == nil)
				else
					local hit = scene.raycast(start, finish)
					assert(hit.id == 2 and math.abs(hit.fraction - 0.35) < 1e-5)
					assert(hit.normal[3] == 1 and math.abs(hit.point[3] + 3.5) < 1e-5)
					assert(scene.raycast(start, finish, nil, true).id == 1)
					assert(scene.raycast(start, finish, 2).id == 3)
					assert(not scene.raycast(start, {0, 0, -3}))
					scene.destroy(2)
					assert(scene.raycast(start, finish).id == 3)
					scene.set(3, 'body', nil)
					assert(not scene.raycast(start, finish))
				end
			end
		)");
		project.Session.Start();
		project.Session.Step();
		project.Session.Step();
	}

	void Triggers()
	{
		Project project;
		for (int i = 0; i < 2; ++i)
		{
			auto& sensor = project.World.Create("Sensor");
			sensor.RigidBody.emplace().Dynamic = false;
			sensor.RigidBody->Trigger = true;
		}
		auto& entity = project.Script("Probe.lua", R"(
			local tick = 0
			function on_create(self)
				scene.set(self, "body", {gravity = false, velocity = {0.6, 0, 0}, sphere = true})
			end
			function on_update(self)
				tick = tick + 1
				local contacts = scene.contacts(self)
				if tick == 1 then
					assert(not scene.entered(self, 1) and #contacts == 0)
				elseif tick == 2 then
					assert(#contacts == 2 and contacts[1] == 1 and contacts[2] == 2)
					assert(scene.entered(self, 1) and scene.entered(2, self))
					assert(scene.overlaps(self, 1) and scene.get(1, "body").trigger)
					scene.set(self, "body", {mass = 2})
				elseif tick == 3 then
					assert(#contacts == 2 and not scene.entered(2, self) and not scene.exited(self, 2))
					scene.destroy(1)
					assert(#scene.contacts(self) == 1)
					scene.set(2, "transform", {position = {10, 0, 0}})
				elseif tick == 4 then
					assert(#contacts == 0 and scene.exited(2, self) and scene.exited(self, 1))
				elseif tick == 5 then
					assert(not scene.exited(2, self))
				end
			end
		)");
		project.Session.Start();
		for (int i = 0; i < 5; ++i)
			project.Session.Step();
		Expect(std::abs(entity.Transform.Position.x - 0.05f) < 1e-5f, "Sensor incorrectly deflected moving body");
	}

	void Contacts()
	{
		Project project;
		auto& floor = project.World.Create("Floor");
		floor.RigidBody.emplace().Dynamic = false;
		auto& ball = project.Script("Contacts.lua", R"(
			local tick = 0
			function on_update(self)
				tick = tick + 1
				if tick == 1 then return end
				if tick <= 240 then
					assert(scene.entered(self, 1) == (tick == 2))
					assert(scene.contacts(self)[1] == 1 and scene.contacts(1)[1] == self)
					if tick == 240 then
						scene.set(self, "transform", {position = {0, 8, 0}})
					end
				elseif tick == 241 then
					assert(scene.exited(1, self) and #scene.contacts(1) == 0)
				end
			end
		)");
		ball.RigidBody.emplace().Sphere = true;
		ball.RigidBody->Restitution = 0;
		ball.Transform.Position.y = 0.99f;
		project.Session.Start();
		for (int i = 0; i < 241; ++i)
			project.Session.Step();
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
			{ "scene.set(1, 'body', {lock_rotation = true, angular_velocity = {0, 2, 0}})", "RigidBody" },
			{ "scene.set(1, 'script', {properties = {nested = {}}})", "number, boolean or string" },
			{ "scene.set(1, 'script', {properties = {[''] = 1}})", "property name" },
			{ "scene.set(1, 'script', {properties = {n = 0/0}})", "Non-finite" },
			{ "scene.set(1, 'script', {properties = {1, 2}})", "string" },
			{ "scene.set(1, 'audio', {source = 'test.wav', min_distance = 30})", "Audio" },
			{ "scene.raycast({0,0,0},{0,0,0})", "endpoints" },
			{ "scene.raycast({0,0,0},{0,0,1}, nil, 1)", "boolean" },
			{ "scene.raycast({0,0,0},{0,0,1/0})", "finite" },
			{ "scene.contacts(2)", "no longer exists" },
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

	std::array<float, 2> MixEnergy(Simulation& session)
	{
		// Allow one complete block for the mixer to smooth a changed spatial gain.
		session.Step();
		session.Step();
		auto samples = session.GetOfflineAudio();
		Expect(samples.size() == 1600, "Incorrect offline block length");
		std::array<float, 2> energy{};
		for (size_t i = 0; i < samples.size(); ++i)
		{
			Expect(std::isfinite(samples[i]), "Non-finite audio sample");
			energy[i % 2] += samples[i] * samples[i];
		}
		return energy;
	}

	void SpatialAudio(const fs::path& sandbox)
	{
		Scene scene;
		auto& camera = scene.Create("Camera");
		camera.Camera.emplace().Target = { 0, 0, -1 };
		auto& source = scene.Create("Chime");
		source.Transform.Position = { 2, 0, 0 };
		source.Audio = AudioComponent{ "Audio/Chime.wav", 0.3f, true, true, true, 1, 10 };
		Simulation session(scene, sandbox, false);
		session.Start();
		Expect(session.GetOfflineAudio().empty(), "Offline output before first tick");
		auto right = MixEnergy(session);
		Expect(right[1] > 1e-5f && right[1] > 2 * right[0], "Right spatial source not panned to the right");
		camera.Camera->Target.z = 1;
		auto left = MixEnergy(session);
		Expect(left[0] > 1e-5f && left[0] > 2 * left[1], "Moving listener did not reverse panning");
		auto& rig = scene.Create("Rig");
		source.Parent = rig.ID;
		rig.Transform.Position.x = 9;
		auto distant = MixEnergy(session);
		Expect(distant[0] + distant[1] < 1e-8f, "Source beyond max distance was audible");
		source.Audio->Spatial = false;
		auto centered = MixEnergy(session);
		Expect(centered[0] > 1e-5f && std::abs(centered[0] - centered[1]) < 1e-6f,
			"Switching spatialization off did not restore centered playback");
		source.Audio.reset();
		auto silence = MixEnergy(session);
		Expect(silence[0] == 0 && silence[1] == 0, "Last voice leaked into a later block");
	}

	void WaveOutput()
	{
		Project project;
		auto output = project.Path / "Test.wav";
		std::array<float, Simulation::AudioFramesPerTick * 2> samples{};
		RecordWave(output, 2, [&](int tick)
		{
			samples[0] = tick ? 0.0f : 2.0f;
			samples[1] = -1.0f;
			return std::span(samples);
		});
		std::ifstream stream(output, std::ios::binary);
		std::string bytes(std::istreambuf_iterator<char>{ stream }, {});
		Expect(bytes.size() == 44 + 6400 && bytes.starts_with("RIFF") && bytes.substr(8, 8) == "WAVEfmt " &&
			bytes.substr(36, 4) == "data", "Invalid PCM header");
		Expect(bytes.substr(24, 4) == std::string("\x80\xbb\0\0", 4), "Wrong sample rate");
		Expect(bytes.substr(44, 4) == "\xff\x7f\x01\x80" && bytes[3244] == 0 && bytes[3245] == 0,
			"Incorrect WAV sample order, endianness or clipping");
	}

	void WaveFailures()
	{
		Project project;
		auto output = project.Path / "Existing.wav";
		std::ofstream(output) << "previous";
		AudioTick advance = [&](int tick)
		{
			if (tick == 1)
				throw std::runtime_error("Script failed");
			project.Session.Step();
			return project.Session.GetOfflineAudio();
		};
		project.Session.Start();
		ExpectFailure([&] { RecordWave(project.Path / "Game.json", 1, advance); }, ".wav");
		ExpectFailure([&] { RecordWave(output, 10000000, advance); }, "duration");
		ExpectFailure([&] { RecordWave(output, 0, advance); }, "duration");
		ExpectFailure([&] { RecordWave(output, 2, advance); }, "Script failed");
		ExpectFailure([&] { RecordWave(output, 1, [](int) { return std::span<const float>{}; }); }, "complete tick");
		std::string contents;
		std::ifstream(output) >> contents;
		Expect(contents == "previous", "Failed capture replaced the last successful file");
		for (const auto& entry : fs::directory_iterator(project.Path))
			Expect(entry.path() == output, "Failed capture left a temporary file");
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
			{ "Timesteps", Timesteps }, { "SingleStep", SingleStep }, { "Physics", Physics }, { "Input", Input },
			{ "BodyControls", BodyControls }, { "Raycasts", Raycasts }, { "Triggers", Triggers }, { "Contacts", Contacts },
			{ "ScriptProperties", ScriptPropertiesTest }, { "ScriptPropertyErrors", ScriptPropertyErrors },
			{ "ScriptLifecycle", ScriptLifecycle }, { "ScriptPhysics", ScriptPhysics },
			{ "ScriptErrors", ScriptErrors }, { "AudioErrors", AudioErrors },
			{ "WaveOutput", WaveOutput }, { "WaveFailures", WaveFailures }
		};
		if (std::string_view(argv[1]) == "Showcase")
			Showcase(argv[2]);
		else if (std::string_view(argv[1]) == "SpatialAudio")
			SpatialAudio(argv[2]);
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
