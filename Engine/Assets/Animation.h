#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata
{
	struct LocalPose
	{
		glm::vec3 Translation{};
		glm::vec4 Rotation{ 0, 0, 0, 1 }; // glTF XYZW order
		glm::vec3 Scale{ 1 };
	};

	struct AnimationNode
	{
		uint32_t Parent = UINT32_MAX;
		glm::mat4 Matrix{ 1 };
	};

	struct Joint
	{
		uint32_t Node;
		glm::mat4 InverseBind;
	};

	// Also the std430 vertex influence layout in Surface.glsl.
	struct Influence
	{
		glm::uvec4 Joints{};
		glm::vec4 Weights{};
	};
	static_assert(sizeof(Influence) == 32);

	struct AnimationTrack
	{
		enum class Target
		{
			Translation, Rotation, Scale
		};
		enum class Interpolation
		{
			Step, Linear, Cubic
		};

		uint32_t Node;
		Target Property;
		Interpolation Mode;
		std::vector<float> Times;
		std::vector<glm::vec4> Samples;

		glm::vec4 Sample(float seconds) const;
	};

	struct AnimationClip
	{
		std::string Name;
		float Duration = 0;
		std::vector<AnimationTrack> Tracks;
	};

	struct AnimationRig
	{
		std::vector<AnimationNode> Nodes;
		std::vector<LocalPose> Rest;
		std::vector<uint32_t> ParentFirst;
		std::vector<Joint> Joints;
		std::vector<AnimationClip> Clips;

		const AnimationClip& FindClip(std::string_view name) const;
	};

	// A reusable sampling workspace. Pose data is independent for every evaluated entity.
	struct AnimationPose
	{
		std::vector<glm::mat4> World;
		std::vector<glm::mat4> Palette;

		void Evaluate(const AnimationRig& rig, std::string_view clip, double seconds, bool loop);
		glm::vec3 Skin(const Influence& influence, glm::vec3 position) const;

	private:
		std::vector<LocalPose> m_Local;
	};
}
