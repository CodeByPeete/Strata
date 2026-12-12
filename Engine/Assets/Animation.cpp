#include "Animation.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		glm::quat Rotation(const glm::vec4& value)
		{
			float length = glm::length(value);
			if (!(length > 1e-8f) || !std::isfinite(length))
				throw std::runtime_error("Invalid animation quaternion");
			return glm::quat(value.w, value.x, value.y, value.z) / length;
		}
	}

	const AnimationClip& AnimationRig::FindClip(std::string_view name) const
	{
		for (const auto& clip : Clips)
			if (clip.Name == name)
				return clip;
		throw std::runtime_error("Unknown animation clip '" + std::string(name) + "'");
	}

	glm::vec4 AnimationTrack::Sample(float seconds) const
	{
		bool cubic = Mode == Interpolation::Cubic;
		if (Times.empty() || Samples.size() != Times.size() * (cubic ? 3 : 1) || !std::isfinite(seconds))
			throw std::invalid_argument("Invalid animation sampler or time");
		if (seconds <= Times.front())
			return Samples[cubic ? 1 : 0];
		if (seconds >= Times.back())
			return Samples[Samples.size() - (cubic ? 2 : 1)];

		size_t next = std::upper_bound(Times.begin(), Times.end(), seconds) - Times.begin();
		size_t prev = next - 1;
		float duration = Times[next] - Times[prev];
		float t = (seconds - Times[prev]) / duration;
		if (Mode == Interpolation::Step)
			return Samples[prev];
		if (cubic)
		{
			// glTF stores [incoming tangent, value, outgoing tangent] at each key.
			float u = 1 - t;
			auto a = Samples[3 * prev + 1] * (u * u * (1 + 2 * t));
			auto b = Samples[3 * next + 1] * (t * t * (1 + 2 * u));
			auto velocity = Samples[3 * prev + 2] * u - Samples[3 * next] * t;
			return a + b + velocity * (t * u * duration);
		}
		if (Property == Target::Rotation)
		{
			auto q = glm::slerp(Rotation(Samples[prev]), Rotation(Samples[next]), t);
			return { q.x, q.y, q.z, q.w };
		}
		return glm::mix(Samples[prev], Samples[next], t);
	}

	void AnimationPose::Evaluate(const AnimationRig& rig, std::string_view clip, double seconds, bool loop)
	{
		if (!std::isfinite(seconds))
			throw std::invalid_argument("Invalid animation sample time");
		m_Local = rig.Rest;
		if (!clip.empty())
		{
			const auto& animation = rig.FindClip(clip);
			if (loop && animation.Duration > 0)
			{
				seconds = std::fmod(seconds, animation.Duration);
				if (seconds < 0)
					seconds += animation.Duration;
			}
			float time = static_cast<float>(std::clamp(seconds, 0.0, double(animation.Duration)));
			for (const auto& track : animation.Tracks)
			{
				auto sample = track.Sample(time);
				auto& pose = m_Local[track.Node];
				switch (track.Property)
				{
					case AnimationTrack::Target::Translation: pose.Translation = sample; break;
					case AnimationTrack::Target::Rotation: pose.Rotation = sample; break;
					case AnimationTrack::Target::Scale: pose.Scale = sample; break;
				}
			}
		}

		World.resize(rig.Nodes.size());
		for (uint32_t index : rig.ParentFirst)
		{
			const auto& node = rig.Nodes[index];
			const auto& trs = m_Local[index];
			auto local = glm::translate(node.Matrix, trs.Translation) * glm::mat4_cast(Rotation(trs.Rotation));
			local = glm::scale(local, trs.Scale);
			World[index] = node.Parent == UINT32_MAX ? local : World[node.Parent] * local;
		}
		Palette.resize(rig.Joints.size());
		for (size_t i = 0; i < rig.Joints.size(); ++i)
		{
			const auto& joint = rig.Joints[i];
			Palette[i] = World[joint.Node] * joint.InverseBind;
		}
	}

	glm::vec3 AnimationPose::Skin(const Influence& influence, glm::vec3 position) const
	{
		glm::vec4 value{};
		for (int i = 0; i < 4; ++i)
			value += Palette[influence.Joints[i]] * glm::vec4(position, 1.0f) * influence.Weights[i];
		return value;
	}
}
