#include "Network/Snapshot.h"
#include "Assets/Model.h"
#include "Scene/Serialization.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace Strata::Network
{
	namespace
	{
		constexpr uint8_t Pose = 1, Surface = 2, Camera = 4, Animation = 8, Light = 16;
		constexpr size_t MaxEntities = 4096;
		constexpr float MaxMagnitude = 1e6f;
		using ClipList = std::vector<std::string>;
		using ClipCatalog = std::map<std::string, ClipList>;

		void Require(bool valid)
		{
			if (!valid)
				throw std::runtime_error("Invalid network snapshot");
		}

		// Fixed-width little-endian data, independent of host ABI and GLM alignment.
		struct Writer
		{
			std::vector<uint8_t> Bytes;

			void Byte(uint8_t value)
			{
				if (Bytes.size() >= MaxPacketSize)
					throw std::runtime_error("Network snapshot exceeds packet budget");
				Bytes.push_back(value);
			}

			void Integer(uint32_t value)
			{
				for (int i = 0; i < 32; i += 8)
					Byte(static_cast<uint8_t>(value >> i));
			}

			void Number(float value)
			{
				Integer(std::bit_cast<uint32_t>(value));
			}

			template<typename T>
			void Vector(const T& value)
			{
				for (int i = 0; i < value.length(); ++i)
				{
					if (!(value[i] >= -MaxMagnitude && value[i] <= MaxMagnitude))
						throw std::runtime_error("Network vector component exceeds the 1,000,000 limit");
					Number(value[i]);
				}
			}
		};

		struct Reader
		{
			std::span<const uint8_t> Bytes;

			uint8_t Byte()
			{
				Require(!Bytes.empty());
				auto value = Bytes.front();
				Bytes = Bytes.subspan(1);
				return value;
			}

			uint32_t Integer()
			{
				uint32_t value = 0;
				for (int i = 0; i < 32; i += 8)
					value |= uint32_t(Byte()) << i;
				return value;
			}

			float Number(float min, float max)
			{
				float value = std::bit_cast<float>(Integer());
				Require(value >= min && value <= max);
				return value;
			}

			bool Flag()
			{
				auto value = Byte();
				Require(value <= 1);
				return value != 0;
			}

			template<typename T>
			void Vector(T& value, float min = -MaxMagnitude, float max = MaxMagnitude)
			{
				for (int i = 0; i < value.length(); ++i)
					value[i] = Number(min, max);
			}
		};

		uint16_t ClipIndex(const ClipList& clips, const std::string& name)
		{
			// Slot zero means the model's rest pose.
			if (name.empty())
				return 0;
			auto it = std::find(clips.begin(), clips.end(), name);
			if (it == clips.end())
				throw std::runtime_error("Unknown animation clip for LAN mesh: " + name);
			return static_cast<uint16_t>(1 + (it - clips.begin()));
		}

		void EncodeAnimation(Writer& out, const MeshComponent& mesh, const ClipList& clips)
		{
			uint16_t clip = ClipIndex(clips, mesh.Animation);
			Require(std::isfinite(mesh.AnimationTime) && std::abs(mesh.AnimationSpeed) <= MaxMagnitude);
			out.Byte(static_cast<uint8_t>(clip));
			out.Byte(static_cast<uint8_t>(clip >> 8));
			auto clock = std::bit_cast<uint64_t>(mesh.AnimationTime);
			out.Integer(static_cast<uint32_t>(clock));
			out.Integer(static_cast<uint32_t>(clock >> 32));
			out.Number(mesh.AnimationSpeed);
			out.Byte(mesh.AnimationLoop);
		}

		void DecodeAnimation(Reader& in, MeshComponent& mesh, const ClipList& clips)
		{
			uint16_t clip = in.Byte();
			clip |= uint16_t(in.Byte()) << 8;
			Require(clip <= clips.size());
			mesh.Animation = clip ? clips[clip - 1] : std::string{};
			uint64_t clock = in.Integer();
			clock |= uint64_t(in.Integer()) << 32;
			mesh.AnimationTime = std::bit_cast<double>(clock);
			Require(std::isfinite(mesh.AnimationTime));
			mesh.AnimationSpeed = in.Number(-MaxMagnitude, MaxMagnitude);
			mesh.AnimationLoop = in.Flag();
		}

		bool LightChanged(const std::optional<LightComponent>& base, const std::optional<LightComponent>& light)
		{
			if (!base || !light)
				return bool(base) != bool(light);
			return base->Type != light->Type || base->Color != light->Color || base->Intensity != light->Intensity ||
				base->Direction != light->Direction || base->Range != light->Range ||
				base->InnerAngle != light->InnerAngle || base->OuterAngle != light->OuterAngle;
		}

		void EncodeLight(Writer& out, const std::optional<LightComponent>& light)
		{
			if (!light)
			{
				out.Byte(0);
				return;
			}
			Require(light->Type >= LightType::Directional && light->Type <= LightType::Spot);
			Require(light->Intensity <= MaxMagnitude && light->Range <= MaxMagnitude);
			out.Byte(1 + static_cast<uint8_t>(light->Type));
			out.Vector(light->Color);
			out.Number(light->Intensity);
			out.Vector(light->Direction);
			out.Number(light->Range);
			out.Number(light->InnerAngle);
			out.Number(light->OuterAngle);
		}

		void DecodeLight(Reader& in, std::optional<LightComponent>& light)
		{
			auto type = in.Byte();
			if (!type)
			{
				light.reset();
				return;
			}
			Require(type <= 1 + static_cast<uint8_t>(LightType::Spot));
			light.emplace().Type = static_cast<LightType>(type - 1);
			in.Vector(light->Color, 0);
			light->Intensity = in.Number(0, MaxMagnitude);
			in.Vector(light->Direction);
			light->Range = in.Number(0, MaxMagnitude);
			light->InnerAngle = in.Number(0, 90);
			light->OuterAngle = in.Number(0, 90);
		}

		void EncodeEntity(Writer& out, const Entity& base, const Entity& entity, const ClipCatalog& clips)
		{
			if (base.ID != entity.ID || base.Parent != entity.Parent || base.Audio != entity.Audio ||
				bool(base.Mesh) != bool(entity.Mesh) || bool(base.Camera) != bool(entity.Camera) ||
				(base.Mesh && base.Mesh->Source != entity.Mesh->Source))
				throw std::runtime_error("Network play requires a fixed entity and asset roster");
			const auto& t = entity.Transform;
			uint8_t mask = 0;
			if (base.Transform.Position != t.Position || base.Transform.Rotation != t.Rotation || base.Transform.Scale != t.Scale)
				mask |= Pose;
			if (const auto& mesh = entity.Mesh)
			{
				if (base.Mesh->Visible != mesh->Visible || base.Mesh->Color != mesh->Color ||
					base.Mesh->Emission != mesh->Emission || base.Mesh->Metallic != mesh->Metallic ||
					base.Mesh->Roughness != mesh->Roughness)
					mask |= Surface;
				if (base.Mesh->Animation != mesh->Animation || base.Mesh->AnimationTime != mesh->AnimationTime ||
					base.Mesh->AnimationSpeed != mesh->AnimationSpeed || base.Mesh->AnimationLoop != mesh->AnimationLoop)
					mask |= Animation;
			}
			if (entity.Camera && (base.Camera->Target != entity.Camera->Target || base.Camera->FOV != entity.Camera->FOV ||
				base.Camera->Primary != entity.Camera->Primary || base.Camera->MinAspect != entity.Camera->MinAspect))
				mask |= Camera;
			if (LightChanged(base.Light, entity.Light))
				mask |= Light;
			if (mask & (Light | Surface | Camera))
				ValidateEntity(entity);
			out.Byte(mask);
			if (mask & Pose)
			{
				out.Vector(t.Position);
				out.Vector(t.Rotation);
				out.Vector(t.Scale);
			}
			if (mask & Surface)
			{
				out.Byte(entity.Mesh->Visible);
				out.Vector(entity.Mesh->Color);
				out.Vector(entity.Mesh->Emission);
				out.Number(entity.Mesh->Metallic);
				out.Number(entity.Mesh->Roughness);
			}
			if (mask & Camera)
			{
				out.Vector(entity.Camera->Target);
				out.Number(entity.Camera->FOV);
				out.Number(entity.Camera->MinAspect);
				out.Byte(entity.Camera->Primary);
			}
			if (mask & Animation)
				EncodeAnimation(out, *entity.Mesh, clips.at(entity.Mesh->Source));
			if (mask & Light)
				EncodeLight(out, entity.Light);
		}

		void DecodeEntity(Reader& in, Entity& entity, const ClipCatalog& clips)
		{
			auto mask = in.Byte();
			Require((mask & ~(Pose | Surface | Camera | Animation | Light)) == 0);
			if (mask & Pose)
			{
				in.Vector(entity.Transform.Position);
				in.Vector(entity.Transform.Rotation);
				in.Vector(entity.Transform.Scale, 0);
			}
			if (mask & Surface)
			{
				Require(entity.Mesh.has_value());
				entity.Mesh->Visible = in.Flag();
				in.Vector(entity.Mesh->Color, 0);
				in.Vector(entity.Mesh->Emission, 0);
				entity.Mesh->Metallic = in.Number(0, 1);
				entity.Mesh->Roughness = in.Number(0, 1);
			}
			if (mask & Camera)
			{
				Require(entity.Camera.has_value());
				in.Vector(entity.Camera->Target);
				entity.Camera->FOV = in.Number(0, 179);
				entity.Camera->MinAspect = in.Number(0, 8);
				entity.Camera->Primary = in.Flag();
			}
			if (mask & Animation)
			{
				Require(entity.Mesh.has_value());
				DecodeAnimation(in, *entity.Mesh, clips.at(entity.Mesh->Source));
			}
			if (mask & Light)
				DecodeLight(in, entity.Light);
		}

		void EncodeHud(Writer& out, const HudCanvas& hud)
		{
			Require(hud.Commands.size() <= 2048);
			out.Integer(static_cast<uint32_t>(hud.Commands.size()));
			for (const auto& command : hud.Commands)
			{
				out.Byte(static_cast<uint8_t>(command.Shape));
				out.Vector(command.Position);
				out.Vector(command.Size);
				out.Vector(command.Color);
				out.Number(command.Radius);
				if (command.Shape == HudShape::Text)
				{
					Require(command.Text.size() <= 16384);
					out.Byte(static_cast<uint8_t>(command.Align));
					out.Integer(static_cast<uint32_t>(command.Text.size()));
					for (char c : command.Text)
						out.Byte(static_cast<uint8_t>(c));
				}
			}
		}

		void DecodeHud(Reader& in, HudCanvas& hud)
		{
			hud.Clear();
			auto count = in.Integer();
			Require(count <= 2048);
			for (uint32_t i = 0; i < count; ++i)
			{
				auto& command = hud.Commands.emplace_back();
				auto shape = in.Byte();
				Require(shape <= static_cast<uint8_t>(HudShape::Text));
				command.Shape = static_cast<HudShape>(shape);
				in.Vector(command.Position, -16384, 16384);
				in.Vector(command.Size, command.Shape == HudShape::Line ? -16384 : 0, 16384);
				in.Vector(command.Color, 0, 1);
				if (command.Shape != HudShape::Text)
				{
					command.Radius = in.Number(0, 16384);
					continue;
				}
				command.Radius = in.Number(1, 512);
				auto align = in.Byte();
				Require(align <= static_cast<uint8_t>(TextAlign::Right));
				command.Align = static_cast<TextAlign>(align);
				auto length = in.Integer();
				Require(length <= 16384 - hud.TextBytes && length <= in.Bytes.size());
				command.Text.assign(reinterpret_cast<const char*>(in.Bytes.data()), length);
				hud.TextBytes += length;
				in.Bytes = in.Bytes.subspan(length);
			}
		}
	}

	SnapshotCodec::SnapshotCodec(const Scene& initial, const std::filesystem::path& projectRoot)
		: Initial(initial)
	{
		if (Initial.Entities.size() > MaxEntities)
			throw std::runtime_error("Network games support at most 4096 entities");
		auto startup = Serialize(Initial);
		for (const auto& [id, entity] : Initial.Entities)
		{
			if (!entity.Mesh)
				continue;
			const auto& mesh = *entity.Mesh;
			auto [it, added] = m_Clips.try_emplace(mesh.Source);
			if (added)
			{
				// Discard model data after collecting the local clip names.
				auto model = LoadModel(projectRoot, mesh.Source);
				if (model.Rig.Clips.size() > UINT16_MAX)
					throw std::runtime_error("Network models support at most 65535 animation clips");
				for (const auto& clip : model.Rig.Clips)
					it->second.push_back(clip.Name);
			}
			ClipIndex(it->second, mesh.Animation);
		}
		// FNV-1a is a compatibility check only. LAN peers must trust each other.
		startup["Clips"] = m_Clips;
		for (unsigned char c : "Strata-LAN-2/" + startup.dump())
			m_Signature = (m_Signature ^ c) * 16777619u;
	}

	std::vector<uint8_t> SnapshotCodec::Encode(const Scene& frame) const
	{
		if (frame.Entities.size() != Initial.Entities.size())
			throw std::runtime_error("Network play requires a fixed entity roster");
		Writer out;
		out.Integer(m_Signature);
		auto base = Initial.Entities.begin();
		for (const auto& [id, entity] : frame.Entities)
		{
			if (base->first != id)
				throw std::runtime_error("Network play requires a fixed entity roster");
			EncodeEntity(out, base->second, entity, m_Clips);
			++base;
		}
		EncodeHud(out, frame.Hud);
		return std::move(out.Bytes);
	}

	Scene SnapshotCodec::Decode(std::span<const uint8_t> bytes) const
	{
		Require(bytes.size() <= MaxPacketSize);
		Reader in{ bytes };
		Require(in.Integer() == m_Signature);
		Scene frame = Initial;
		for (auto& [id, entity] : frame.Entities)
			DecodeEntity(in, entity, m_Clips);
		DecodeHud(in, frame.Hud);
		Require(in.Bytes.empty());
		frame.Validate();
		return frame;
	}
}
