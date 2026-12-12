#include "Network/Session.h"
#include "Network/Snapshot.h"
#include "Scene/Scene.h"
#include "Simulation/Simulation.h"

#include <enet/enet.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace Strata::Network
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using HostHandle = std::unique_ptr<ENetHost, decltype(&enet_host_destroy)>;
		using PacketHandle = std::unique_ptr<ENetPacket, decltype(&enet_packet_destroy)>;
		constexpr std::array Keys{ GLFW_KEY_LEFT, GLFW_KEY_RIGHT, GLFW_KEY_UP, GLFW_KEY_DOWN };
		constexpr uint32_t Incompatible = 1;
		constexpr double PublishInterval = 1.0 / 30;
		constexpr double InputHeartbeat = 0.25;

		struct Library
		{
			Library()
			{
				if (enet_initialize() != 0)
					throw std::runtime_error("Cannot initialize ENet");
			}

			~Library()
			{
				enet_deinitialize();
			}
		};

		uint16_t ParseNumber(std::string_view text, unsigned limit)
		{
			unsigned number = 0;
			auto end = text.data() + text.size();
			auto result = std::from_chars(text.data(), end, number);
			if (text.empty() || (text.size() > 1 && text.front() == '0') ||
				result.ec != std::errc{} || result.ptr != end || number > limit)
				throw std::runtime_error("Expected a numeric IPv4 endpoint such as 127.0.0.1:24680");
			return static_cast<uint16_t>(number);
		}

		void Send(ENetPeer* peer, std::span<const uint8_t> bytes, uint32_t flags, uint8_t channel = 0)
		{
			PacketHandle packet(enet_packet_create(bytes.data(), bytes.size(), flags), enet_packet_destroy);
			if (!packet || enet_peer_send(peer, channel, packet.get()) != 0)
				throw std::runtime_error("Cannot queue LAN packet");
			packet.release(); // ENet owns queued packets.
		}
	}

	Config ParseEndpoint(Mode role, std::string_view endpoint)
	{
		auto colon = endpoint.find(':');
		if (role == Mode::Offline || colon == std::string_view::npos)
			throw std::runtime_error("Expected an IPv4 address and port");
		auto address = endpoint.substr(0, colon);
		auto port = ParseNumber(endpoint.substr(colon + 1), 65535);
		if (!port)
			throw std::runtime_error("A nonzero port is required");

		auto remaining = address;
		for (int i = 0; i < 4; ++i)
		{
			auto dot = remaining.find('.');
			if ((dot == std::string_view::npos) != (i == 3))
				throw std::runtime_error("Expected four IPv4 address components");
			auto octet = ParseNumber(remaining.substr(0, dot), 255);
			if (!i && (octet == 0 || octet >= 224))
				throw std::runtime_error("Specify an explicit unicast IPv4 address for LAN play");
			if (i < 3)
				remaining.remove_prefix(dot + 1);
		}
		return { role, std::string(address), port };
	}

	struct Session::State
	{
		Scene& World;
		Simulation& Game;
		const SnapshotCodec Snapshots;
		const bool Hosting;
		HostHandle Host{ nullptr, enet_host_destroy };
		ENetPeer* Peer = nullptr;
		bool Ready = false;
		uint8_t Held = 0;
		uint8_t Pressed = 0;
		bool Dirty = false;
		double Elapsed = 0;
		Clock::time_point LastPacket = Clock::now();

		State(const Config& config, Scene& scene, Simulation& simulation, const std::filesystem::path& projectRoot)
			: World(scene), Game(simulation), Snapshots(scene, projectRoot), Hosting(config.Role == Mode::Host)
		{
			static const Library library;
			ENetAddress address{};
			address.port = config.Port;
			if (config.Role == Mode::Offline || enet_address_set_host_ip(&address, config.Address.c_str()) != 0 ||
				address.host == ENET_HOST_ANY || address.host == ENET_HOST_BROADCAST)
				throw std::runtime_error("Invalid LAN address");

			Host.reset(enet_host_create(Hosting ? &address : nullptr, 1, 2, 0, 0));
			if (!Host)
				throw std::runtime_error("Cannot open LAN socket on " + config.Address + ":" + std::to_string(config.Port));
			Host->maximumPacketSize = MaxPacketSize;
			Host->maximumWaitingData = MaxPacketSize * 4;
			if (!Hosting)
			{
				Peer = enet_host_connect(Host.get(), &address, 2, Snapshots.Signature());
				if (!Peer)
					throw std::runtime_error("Cannot initiate LAN connection");
			}
		}

		~State()
		{
			if (Peer)
				enet_peer_disconnect_now(Peer, 0);
			if (Hosting && Ready)
				Game.SetRemoteConnected(false);
		}

		void Disconnect()
		{
			if (Peer)
				enet_peer_disconnect_now(Peer, 0);
			Peer = nullptr;
			Ready = false;
			Game.SetRemoteConnected(false);
		}

		void SendSounds()
		{
			// Only the final command on each monophonic source affects the next mix.
			auto changes = Game.TakeSoundChanges();
			if (changes.empty())
				return;
			std::vector<uint8_t> bytes;
			for (auto [id, play] : changes)
			{
				const auto* original = Snapshots.Initial.Find(id);
				const auto* entity = World.Find(id);
				if (!original || !original->Audio || !entity || !entity->Audio ||
					entity->Audio->Source != original->Audio->Source)
					throw std::runtime_error("Network play requires a fixed audio roster");
				for (int i = 0; i < 32; i += 8)
					bytes.push_back(static_cast<uint8_t>(id >> i));
				bytes.push_back(play);
			}
			Send(Peer, bytes, ENET_PACKET_FLAG_RELIABLE, 1);
		}

		void ReceiveSounds(std::span<const uint8_t> bytes)
		{
			if (bytes.empty() || bytes.size() % 5 || bytes.size() / 5 > Snapshots.Initial.Entities.size())
				throw std::runtime_error("Invalid sound command packet");
			std::map<EntityID, bool> changes;
			for (size_t i = 0; i < bytes.size(); i += 5)
			{
				EntityID id = 0;
				for (size_t j = 0; j < 4; ++j)
					id |= uint32_t(bytes[i + j]) << (8 * j);
				const auto* source = Snapshots.Initial.Find(id);
				if (!source || !source->Audio || bytes[i + 4] > 1 || changes.contains(id))
					throw std::runtime_error("Unknown or invalid sound command");
				changes.emplace(id, bytes[i + 4] != 0);
			}
			Game.SyncRemoteAudio(changes);
		}

		void Receive(uint8_t channel, std::span<const uint8_t> bytes)
		{
			if (Hosting)
			{
				if (channel || bytes.size() != 2 || bytes[0] > 15 || bytes[1] > 15)
				{
					Disconnect();
					return;
				}
				for (size_t i = 0; i < Keys.size(); ++i)
				{
					const int bit = 1 << i;
					if (bytes[1] & bit)
					{
						// A release and a new press may share one guest poll.
						Game.SetKey(Keys[i], false);
						Game.SetKey(Keys[i], true);
					}
					Game.SetKey(Keys[i], (bytes[0] & bit) != 0);
				}
			}
			else if (channel == 1)
				ReceiveSounds(bytes);
			else
			{
				World = Snapshots.Decode(bytes);
				Game.SyncRemoteAudio({});
				Ready = true;
			}
			LastPacket = Clock::now();
		}

		void Connect(const ENetEvent& event)
		{
			if (Hosting && (event.data != Snapshots.Signature() || event.peer->channelCount != 2))
			{
				enet_peer_disconnect_now(event.peer, Incompatible);
				return;
			}
			Peer = event.peer;
			enet_peer_timeout(Peer, 8, 1500, 5000);
			LastPacket = Clock::now();
			if (Hosting)
			{
				Ready = true;
				Game.SetRemoteConnected(true);
				Elapsed = PublishInterval;
			}
		}

		void Poll()
		{
			// Limit work per rendered frame. Never process input on ENet callbacks.
			for (int i = 0; i < 64; ++i)
			{
				ENetEvent event{};
				int result = enet_host_service(Host.get(), &event, 0);
				if (result < 0)
					throw std::runtime_error("LAN session service failed");
				if (!result)
					break;
				if (event.type == ENET_EVENT_TYPE_CONNECT)
					Connect(event);
				else if (event.type == ENET_EVENT_TYPE_RECEIVE)
				{
					PacketHandle packet(event.packet, enet_packet_destroy);
					if (event.peer == Peer)
						Receive(event.channelID, { packet->data, packet->dataLength });
				}
				else if (event.type == ENET_EVENT_TYPE_DISCONNECT)
				{
					Peer = nullptr;
					Disconnect();
					if (!Hosting)
						throw std::runtime_error(event.data == Incompatible ?
							"LAN host rejected the scene or protocol version" : "Disconnected from LAN host");
				}
			}
			if (Peer && Clock::now() - LastPacket > std::chrono::seconds(5))
			{
				Disconnect();
				if (!Hosting)
					throw std::runtime_error("LAN host timed out");
			}
		}

		void Publish()
		{
			if (Hosting && Elapsed >= PublishInterval)
			{
				auto snapshot = Snapshots.Encode(World);
				Send(Peer, snapshot, ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT);
				Elapsed = std::fmod(Elapsed, PublishInterval);
			}
			else if (!Hosting && (Dirty || Elapsed >= InputHeartbeat))
			{
				std::array keys{ Held, Pressed };
				Send(Peer, keys, ENET_PACKET_FLAG_RELIABLE);
				Pressed = 0;
				Dirty = false;
				Elapsed = 0;
			}
			if (Hosting)
				SendSounds();
			enet_host_flush(Host.get());
		}
	};

	Session::Session(const Config& config, Scene& scene, Simulation& simulation, const std::filesystem::path& projectRoot)
		: m_State(std::make_unique<State>(config, scene, simulation, projectRoot))
	{
	}

	Session::~Session() = default;

	bool Session::Connected() const
	{
		return m_State->Ready;
	}

	uint16_t Session::Port() const
	{
		return m_State->Host->address.port;
	}

	void Session::SetKey(int key, bool down)
	{
		auto& state = *m_State;
		auto it = std::find(Keys.begin(), Keys.end(), key);
		if (state.Hosting)
		{
			if (!state.Ready || it == Keys.end())
				state.Game.SetKey(key, down);
			return;
		}
		if (it == Keys.end())
			return;
		auto bit = static_cast<uint8_t>(1 << (it - Keys.begin()));
		if (down == ((state.Held & bit) != 0))
			return;
		state.Dirty = true;
		if (down)
		{
			state.Pressed |= bit;
			state.Held |= bit;
		}
		else
			state.Held &= ~bit;
	}

	void Session::Update(float deltaSeconds)
	{
		if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
			throw std::runtime_error("Invalid LAN timestep");
		auto& state = *m_State;
		if (!state.Hosting && !state.Peer)
			throw std::runtime_error("LAN session closed");
		state.Poll();
		if (state.Hosting)
			state.Game.Update(deltaSeconds);
		if (state.Ready)
		{
			state.Elapsed += deltaSeconds;
			state.Publish();
		}
	}
}
