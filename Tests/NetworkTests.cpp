#include "Network/Session.h"
#include "Network/Snapshot.h"
#include "Assets/Model.h"
#include "Scene/Scene.h"
#include "Simulation/Simulation.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace Strata;
namespace net = Strata::Network;

namespace
{
	constexpr float Step = 1.0f / Simulation::TickRate;

	void Expect(bool ok, const char* message)
	{
		if (!ok)
			throw std::runtime_error(message);
	}

	template<typename T>
	void Reject(T action, std::string_view expected)
	{
		try
		{
			action();
		}
		catch (const std::runtime_error& e)
		{
			if (std::string_view(e.what()).find(expected) != std::string_view::npos)
				return;
			throw;
		}
		throw std::runtime_error("Expected failure for " + std::string(expected));
	}

	void Endpoints()
	{
		auto endpoint = net::ParseEndpoint(net::Mode::Join, "127.0.0.1:65535");
		Expect(endpoint.Address == "127.0.0.1" && endpoint.Port == 65535, "Corrupt endpoint");
		for (auto bad : { "", "127:90", "127.0.0.1", "127.0.0.1:", "0.0.0.0:123", "255.255.255.255:6000",
			"localhost:9", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:9a", "127.0.01.0:81", "127.0.1.256:8" })
			Reject([&] { net::ParseEndpoint(net::Mode::Host, bad); }, "");
	}

	Scene MakeScene()
	{
		Scene initial;
		auto& player = initial.Create("Paddle");
		player.Mesh.emplace().Visible = false;
		player.Script.emplace().Source = "Network.lua";
		auto& camera = initial.Create("Camera");
		camera.Camera.emplace().Target = { 0, 0, -4 };
		return initial;
	}

	void Snapshots(const std::filesystem::path& root)
	{
		auto initial = MakeScene();
		initial.Find(1)->Audio.emplace().Source = "sound.wav";
		net::SnapshotCodec codec(initial, root);
		auto world = initial;
		auto& paddle = *world.Find(1);
		paddle.Mesh->Visible = true;
		paddle.Mesh->Color = { 0.25f, 0.5f, 0.7f };
		paddle.Mesh->Emission = { 2, 1, 0 };
		paddle.Mesh->Metallic = 0.25f;
		paddle.Mesh->Roughness = 0.75f;
		paddle.Transform.Position.x = 14;
		paddle.Transform.Scale.y = 2;
		world.Find(2)->Camera->Target.z = -7;
		world.Find(2)->Camera->Primary = false;
		world.Find(2)->Camera->MinAspect = 1.6f;
		auto& spot = paddle.Light.emplace();
		spot.Type = LightType::Spot;
		spot.Color = { 0.5f, 0.75f, 1 };
		spot.Direction = { 0, -1, 0 };
		spot.Intensity = 9;
		spot.Range = 5;
		spot.InnerAngle = 8;
		spot.OuterAngle = 45;
		auto& hud = world.Hud.Commands.emplace_back();
		hud.Shape = HudShape::Text;
		hud.Text = "Space to serve";
		hud.Align = TextAlign::Right;
		hud.Radius = 24;
		world.Hud.TextBytes = hud.Text.size();
		auto wire = codec.Encode(world);
		auto frame = codec.Decode(wire);
		Expect(frame.Find(1)->Transform.Position.x == 14 && frame.Find(1)->Transform.Scale.y == 2, "Pose was lost");
		Expect(frame.Find(1)->Mesh->Visible && frame.Find(1)->Mesh->Emission.x == 2 &&
			frame.Find(1)->Mesh->Color == paddle.Mesh->Color && frame.Find(1)->Mesh->Metallic == 0.25f &&
			frame.Find(1)->Mesh->Roughness == 0.75f, "Surface was lost");
		Expect(frame.Find(1)->Script->Source == "Network.lua", "Local script path changed");
		Expect(frame.Find(2)->Camera->Target.z == -7 && !frame.Find(2)->Camera->Primary &&
			frame.Find(2)->Camera->MinAspect == 1.6f, "Camera was lost");
		auto& lamp = frame.Find(1)->Light;
		Expect(lamp && lamp->Type == spot.Type && lamp->Color == spot.Color && lamp->Intensity == spot.Intensity &&
			lamp->Direction == spot.Direction && lamp->Range == spot.Range && lamp->InnerAngle == spot.InnerAngle &&
			lamp->OuterAngle == spot.OuterAngle, "Spotlight was lost");
		Expect(frame.Hud.Commands.size() == 1 && frame.Hud.Commands[0].Text == hud.Text &&
			frame.Hud.TextBytes == hud.Text.size() && frame.Hud.Commands[0].Align == TextAlign::Right, "Missing HUD text");

		for (size_t size = 0; size < wire.size(); ++size)
			Reject([&] { codec.Decode(std::span(wire).first(size)); }, "snapshot");
		wire[0] ^= 1;
		Reject([&] { codec.Decode(wire); }, "snapshot");
		wire[0] ^= 1;
		wire.push_back(1);
		Reject([&] { codec.Decode(wire); }, "snapshot");
		std::vector<uint8_t> large(net::MaxPacketSize + 1);
		Reject([&] { codec.Decode(large); }, "snapshot");

		hud.Radius = std::numeric_limits<float>::quiet_NaN();
		wire = codec.Encode(world);
		Reject([&] { codec.Decode(wire); }, "snapshot");
		paddle.Audio->PlayOnStart = true;
		Reject([&] { codec.Encode(world); }, "roster");
		paddle.Audio.reset();
		Reject([&] { codec.Encode(world); }, "roster");
		paddle.Audio = initial.Find(1)->Audio;
		paddle.Transform.Position.x = 1000001;
		Reject([&] { codec.Encode(world); }, "limit");
		paddle.Transform.Position.x = 14;
		paddle.Parent = 2;
		Reject([&] { codec.Encode(world); }, "roster");
		paddle.Parent = 0;
		world.Create("New object");
		Reject([&] { codec.Encode(world); }, "roster");
		Expect(!initial.Find(1)->Mesh->Visible && initial.Hud.Commands.empty(), "Snapshot mutated startup scene");
	}

	void AnimationPackets(const std::filesystem::path& root)
	{
		Scene initial;
		auto& mesh = initial.Create("Lighthouse").Mesh.emplace();
		mesh.SetSource("Models/Lighthouse.glb");
		mesh.Animation = "Breeze";
		net::SnapshotCodec codec(initial, root);
		auto world = initial;
		auto& animation = *world.Find(1)->Mesh;
		animation.Animation = "Gale";
		animation.AnimationTime = 0.123456789123;
		animation.AnimationSpeed = -1.5f;
		animation.AnimationLoop = false;
		auto wire = codec.Encode(world);
		auto frame = codec.Decode(wire);
		auto& received = *frame.Find(1)->Mesh;
		auto different = initial;
		different.Find(1)->Mesh->Animation = "Gale";
		net::SnapshotCodec other(different, root);
		Expect(other.Signature() != codec.Signature(), "Initial clip mismatch was ignored");
		Reject([&] { other.Decode(wire); }, "snapshot");
		Expect(received.Animation == animation.Animation && received.AnimationTime == animation.AnimationTime &&
			received.AnimationSpeed == animation.AnimationSpeed && !received.AnimationLoop, "Wrong animation playback");
		auto model = LoadModel(root, mesh.Source);
		AnimationPose host, guest;
		host.Evaluate(model.Rig, animation.Animation, animation.AnimationTime, animation.AnimationLoop);
		guest.Evaluate(model.Rig, received.Animation, received.AnimationTime, received.AnimationLoop);
		Expect(!host.Palette.empty() && guest.Palette == host.Palette && guest.World == host.World,
			"Guest animation pose diverged");

		// Header and mask, then clip (2), clock (8), speed (4), loop (1), empty HUD count (4).
		Expect(wire.size() == 24, "Unexpected animation packet size");
		for (auto [offset, length] : { std::pair{ 5, 2 }, { 7, 8 }, { 15, 4 }, { 19, 1 } })
		{
			auto invalid = wire;
			std::fill_n(invalid.begin() + offset, length, 0xff);
			Reject([&] { codec.Decode(invalid); }, "snapshot");
		}
		animation.Animation = "Unknown";
		Reject([&] { codec.Encode(world); }, "Unknown animation");
		Reject([&] { net::SnapshotCodec invalid(world, root); }, "Unknown animation");
		animation.Animation.clear();
		Expect(codec.Decode(codec.Encode(world)).Find(1)->Mesh->Animation.empty(), "Guest did not return to rest pose");
		animation.AnimationSpeed = std::numeric_limits<float>::infinity();
		Reject([&] { codec.Encode(world); }, "snapshot");

		world = initial;
		world.Find(1)->Light.emplace().Type = LightType::Point;
		wire = codec.Encode(world);
		wire.at(5) = 4;
		Reject([&] { codec.Decode(wire); }, "snapshot");
		wire = codec.Encode(world);
		Expect(wire.size() == 50, "Unexpected point light packet size");
		std::fill_n(wire.begin() + 42, 4, 0); // Outer cone smaller than the inner cone.
		Reject([&] { codec.Decode(wire); }, "Light cone");
		world.Find(1)->Light->OuterAngle = 0;
		Reject([&] { codec.Encode(world); }, "Light cone");
		world.Find(1)->Light->OuterAngle = 60;
		world.Find(1)->Light->Range = 1.1e6f;
		Reject([&] { codec.Encode(world); }, "snapshot");
	}

	template<typename T>
	void Until(T predicate)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
		while (!predicate())
		{
			if (std::chrono::steady_clock::now() >= deadline)
				throw std::runtime_error("Loopback timed out");
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	struct Host
	{
		Scene World = MakeScene();
		Simulation Game;
		std::unique_ptr<net::Session> Server;

		explicit Host(const std::filesystem::path& root) : Game(World, root, false)
		{
			Game.Start();
			net::Config endpoint{ net::Mode::Host, "127.0.0.1", 0 };
			Server = std::make_unique<net::Session>(endpoint, World, Game, root);
		}

		net::Config Endpoint() const
		{
			return { net::Mode::Join, "127.0.0.1", Server->Port() };
		}
	};

	void Loopback(const std::filesystem::path& root)
	{
		Host host(root);
		auto& original = *host.World.Find(1);
		for (int round = 0; round < 2; ++round)
		{
			{
				auto scene = MakeScene();
				Simulation replica(scene, root, false);
				replica.Start();
				net::Session client(host.Endpoint(), scene, replica, root);
				Reject([&] { client.Update(std::numeric_limits<float>::quiet_NaN()); }, "timestep");
				Reject([&] { host.Server->Update(-1); }, "timestep");
				auto pump = [&]
				{
					client.Update(Step);
					host.Server->Update(Step);
				};
				Until([&]
				{
					pump();
					return client.Connected() && host.Server->Connected();
				});
				Expect(scene.Find(1)->Mesh->Visible && scene.Hud.Commands.at(0).Text == "guest", "Join missing on HUD");
				auto start = original.Transform.Position;
				client.SetKey(GLFW_KEY_SPACE, true);
				host.Server->SetKey(GLFW_KEY_UP, true);
				for (int i = 0; i < 10; ++i)
					pump();
				Expect(original.Transform.Position == start, "Peer controls leaked into host keys");
				host.Server->SetKey(GLFW_KEY_SPACE, true);
				host.Server->SetKey(GLFW_KEY_SPACE, false);
				client.SetKey(GLFW_KEY_LEFT, true);
				client.SetKey(GLFW_KEY_LEFT, false);
				client.SetKey(GLFW_KEY_UP, true);
				Until([&]
				{
					pump();
					return scene.Find(1)->Transform.Position.x > start.x + 2;
				});
				Expect(original.Transform.Position.y == start.y + 1 && original.Transform.Position.z == start.z + 1,
					"Missed or repeated input edges");
				client.SetKey(GLFW_KEY_LEFT, true);
				Until([&]
				{
					pump();
					return original.Transform.Position.y == start.y + 2;
				});
				client.SetKey(GLFW_KEY_LEFT, false);
				client.SetKey(GLFW_KEY_LEFT, true);
				Until([&]
				{
					pump();
					return original.Transform.Position.y == start.y + 3;
				});
				Expect(replica.GetOfflineAudio().empty(), "Guest ran local gameplay");
			}
			Until([&]
			{
				host.Server->Update(Step);
				return !host.Server->Connected();
			});
			auto previous = original.Transform.Position;
			host.Server->Update(Step);
			Expect(!original.Mesh->Visible && previous == original.Transform.Position, "Disconnect left a stuck remote key");
			host.Server->SetKey(GLFW_KEY_UP, true);
			host.Server->Update(Step);
			Expect(original.Transform.Position.x == previous.x + 1, "Local input was not restored");
			host.Server->SetKey(GLFW_KEY_UP, false);
		}
		auto scene = MakeScene();
		Simulation replica(scene, root, false);
		replica.Start();
		net::Session client(host.Endpoint(), scene, replica, root);
		Until([&]
		{
			host.Server->Update(Step);
			client.Update(Step);
			return client.Connected();
		});
		host.Server.reset();
		Reject([&]
		{
			Until([&]
			{
				client.Update(Step);
				return !client.Connected();
			});
		}, "Disconnected");
		Expect(!client.Connected(), "Guest remained connected without host");
		client.SetKey(GLFW_KEY_UP, true);
		Reject([&] { client.Update(Step); }, "closed");
	}

	void Mismatch(const std::filesystem::path& root)
	{
		Host host(root);
		auto scene = MakeScene();
		scene.Name = "Different game";
		Simulation replica(scene, root, false);
		replica.Start();
		net::Session client(host.Endpoint(), scene, replica, root);
		Reject([&]
		{
			Until([&]
			{
				host.Server->Update(Step);
				client.Update(Step);
				return client.Connected();
			});
		}, "rejected");
		Expect(!host.Server->Connected() && !host.World.Find(1)->Mesh->Visible, "Incompatible client acquired control");
	}

	EntityID FindID(const Scene& scene, std::string_view name)
	{
		for (const auto& [id, entity] : scene.Entities)
			if (entity.Name == name)
				return id;
		throw std::runtime_error("Missing scene object " + std::string(name));
	}

	void Skywatch(const std::filesystem::path& root)
	{
		auto world = Scene::Load(root / "Scenes/Observatory.scene.json");
		auto scene = world;
		Simulation game(world, root, false);
		Simulation replica(scene, root, false);
		game.Start();
		replica.Start();
		net::SnapshotCodec codec(world, root);
		net::Session host({ net::Mode::Host, "127.0.0.1", 0 }, world, game, root);
		net::Session guest({ net::Mode::Join, "127.0.0.1", host.Port() }, scene, replica, root);
		auto lighthouse = FindID(world, "Lighthouse");
		auto clouds = FindID(world, "Clouds");
		auto beacon = FindID(world, "Beacon");
		auto sun = FindID(world, "Afternoon Sun");
		auto pump = [&]
		{
			host.Update(Step);
			guest.Update(Step);
		};
		Until([&]
		{
			pump();
			return host.Connected() && guest.Connected() && scene.Find(clouds)->Mesh->AnimationTime > 0;
		});
		auto& flag = *world.Find(lighthouse)->Mesh;
		flag.Animation = "Gale";
		flag.AnimationTime = 0.875;
		flag.AnimationLoop = false;
		flag.AnimationSpeed = -0.75f;
		world.Find(beacon)->Light->Type = LightType::Spot;
		world.Find(beacon)->Light->Intensity = 18;
		world.Find(sun)->Light.reset();
		Until([&]
		{
			pump();
			return scene.Find(lighthouse)->Mesh->Animation == "Gale";
		});
		auto received = *scene.Find(lighthouse)->Mesh;
		Expect(!received.AnimationLoop && received.AnimationSpeed == -0.75f && received.AnimationTime < 0.875,
			"LAN guest did not switch to reverse playback");
		Expect(!scene.Find(sun)->Light && scene.Find(beacon)->Light->Type == LightType::Spot &&
			scene.Find(beacon)->Light->Intensity == 18, "LAN light updates missing");
		Expect(replica.GetOfflineAudio().empty(), "Guest ran local gameplay");

		// Pump at a simulated 60 Hz. Report local cost without a wall-clock pass threshold.
		constexpr int ticks = 240;
		int snapshots = 0;
		auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < ticks; ++i)
		{
			double previous = scene.Find(clouds)->Mesh->AnimationTime;
			pump();
			if (scene.Find(clouds)->Mesh->AnimationTime != previous)
				++snapshots;
		}
		std::chrono::duration<double, std::micro> elapsed = std::chrono::steady_clock::now() - start;
		Expect(snapshots > 0 && snapshots <= ticks / 2 + 1 && scene.Find(lighthouse)->Mesh->AnimationTime < 0,
			"Guest animation clocks stopped or exceeded the snapshot rate");
		std::cout << snapshots << " Skywatch updates over " << ticks << " ticks, " << elapsed.count() / ticks
			<< " us per host + guest tick, final snapshot " << codec.Encode(world).size() << " bytes\n";
	}

	void Driftglass(const std::filesystem::path& root)
	{
		auto world = Scene::Load(root / "Scenes/Main.scene.json");
		auto scene = world;
		Simulation game(world, root, false);
		Simulation replica(scene, root, false);
		game.Start();
		replica.Start();
		net::Session host({ net::Mode::Host, "127.0.0.1", 0 }, world, game, root);
		net::Session guest({ net::Mode::Join, "127.0.0.1", host.Port() }, scene, replica, root);
		auto flare = FindID(scene, "Flare");
		auto puck = FindID(scene, "Puck");
		auto pump = [&]
		{
			host.Update(Step);
			guest.Update(Step);
		};
		Until([&]
		{
			pump();
			return host.Connected() && guest.Connected();
		});
		host.SetKey(GLFW_KEY_SPACE, true);
		guest.SetKey(GLFW_KEY_UP, true);
		Until([&]
		{
			pump();
			return scene.Entities.at(flare).Transform.Position.z < -0.5f;
		});
		Expect(!scene.Hud.Commands.empty() && std::abs(scene.Entities.at(puck).Transform.Position.x) > 0.1f,
			"Missing puck or match HUD on guest");
		auto light = FindID(scene, "Puck light");
		auto offset = glm::vec3(scene.WorldMatrix(light)[3] - scene.WorldMatrix(puck)[3]);
		Expect(glm::distance(offset, glm::vec3(0, 0.71f, 0)) < 0.0001f, "Guest puck light lagged behind its parent");
		Expect(replica.GetOfflineAudio().empty(), "Guest ran local gameplay");
		// After the network check, mix the already queued local serve sound. No
		// guest key ever launched a serve, so this cue came from the host.
		replica.Step();
		float energy = 0;
		for (auto sample : replica.GetOfflineAudio())
			energy += sample * sample;
		Expect(energy > 1e-5f, "Guest did not receive the serve sound");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Expect(argc == 3, "Usage: NetworkTests <test> <scripts directory>");
		std::string_view test(argv[1]);
		if (test == "Endpoints") Endpoints();
		else if (test == "Snapshots") Snapshots(argv[2]);
		else if (test == "Loopback") Loopback(argv[2]);
		else if (test == "Mismatch") Mismatch(argv[2]);
		else if (test == "AnimationPackets") AnimationPackets(argv[2]);
		else if (test == "Skywatch") Skywatch(argv[2]);
		else if (test == "Driftglass") Driftglass(argv[2]);
		else throw std::runtime_error("Unknown network test");
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
	return 0;
}
