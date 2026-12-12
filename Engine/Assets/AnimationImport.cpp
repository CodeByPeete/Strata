#include "AnimationImport.h"

#include <cgltf.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		void Require(bool valid, const char* message)
		{
			if (!valid)
				throw std::runtime_error(message);
		}

		bool Finite(const float* values, size_t count)
		{
			return std::all_of(values, values + count, [](float v) { return std::isfinite(v); });
		}

		void ReadValues(const cgltf_accessor* source, size_t index, float* values, size_t count)
		{
			Require(cgltf_accessor_read_float(source, index, values, count) && Finite(values, count),
				"Invalid glTF animation sample");
		}

		bool ValidOutput(const cgltf_accessor& output, bool rotation)
		{
			if (output.type != (rotation ? cgltf_type_vec4 : cgltf_type_vec3))
				return false;
			if (!output.normalized)
				return output.component_type == cgltf_component_type_r_32f;
			return rotation && (output.component_type == cgltf_component_type_r_8 ||
				output.component_type == cgltf_component_type_r_8u ||
				output.component_type == cgltf_component_type_r_16 ||
				output.component_type == cgltf_component_type_r_16u);
		}

		AnimationTrack ReadTrack(const cgltf_animation_channel& channel, const cgltf_data& data)
		{
			Require(channel.target_node && !channel.target_node->has_matrix && channel.sampler,
				"glTF animation requires a target node with TRS transforms");
			AnimationTrack track;
			track.Node = uint32_t(cgltf_node_index(&data, channel.target_node));
			switch (channel.target_path)
			{
				case cgltf_animation_path_type_translation: track.Property = AnimationTrack::Target::Translation; break;
				case cgltf_animation_path_type_rotation: track.Property = AnimationTrack::Target::Rotation; break;
				case cgltf_animation_path_type_scale: track.Property = AnimationTrack::Target::Scale; break;
				default: throw std::runtime_error("Only translation, rotation and scale channels are supported");
			}

			const auto& sampler = *channel.sampler;
			switch (sampler.interpolation)
			{
				case cgltf_interpolation_type_linear: track.Mode = AnimationTrack::Interpolation::Linear; break;
				case cgltf_interpolation_type_step: track.Mode = AnimationTrack::Interpolation::Step; break;
				case cgltf_interpolation_type_cubic_spline: track.Mode = AnimationTrack::Interpolation::Cubic; break;
				default: throw std::runtime_error("Unsupported glTF interpolation mode");
			}

			const auto* input = sampler.input;
			const auto* output = sampler.output;
			const bool cubic = track.Mode == AnimationTrack::Interpolation::Cubic;
			const bool rotation = track.Property == AnimationTrack::Target::Rotation;
			Require(input && output && input->count && input->type == cgltf_type_scalar &&
				!input->normalized && input->component_type == cgltf_component_type_r_32f &&
				ValidOutput(*output, rotation) &&
				output->count == input->count * (cubic ? 3 : 1), "Invalid glTF keyframe layout");
			track.Times.resize(input->count);
			for (size_t i = 0; i < input->count; ++i)
			{
				ReadValues(input, i, &track.Times[i], 1);
				Require(track.Times[i] >= 0 && (!i || track.Times[i] > track.Times[i - 1]),
					"glTF key times must increase strictly from a nonnegative start");
			}
			track.Samples.resize(output->count);
			for (size_t i = 0; i < output->count; ++i)
			{
				auto& value = track.Samples[i];
				ReadValues(output, i, &value.x, rotation ? 4 : 3);
				if (rotation && (!cubic || i % 3 == 1))
					Require(std::abs(glm::length(value) - 1.0f) < 0.01f, "Invalid rotation key");
			}
			return track;
		}

		void ReadHierarchy(AnimationRig& rig, const cgltf_data& data)
		{
			Require(data.nodes_count < UINT32_MAX, "Too many animated nodes");
			rig.Nodes.resize(data.nodes_count);
			rig.Rest.resize(data.nodes_count);
			for (size_t i = 0; i < data.nodes_count; ++i)
			{
				const auto& node = data.nodes[i];
				if (node.parent)
					rig.Nodes[i].Parent = uint32_t(cgltf_node_index(&data, node.parent));
				if (node.has_matrix)
				{
					Require(Finite(node.matrix, 16), "Invalid glTF node matrix");
					rig.Nodes[i].Matrix = glm::make_mat4(node.matrix);
				}
				else
				{
					auto rotation = glm::make_vec4(node.rotation);
					Require(Finite(node.translation, 3) && std::abs(glm::length(rotation) - 1.0f) < 0.01f &&
						Finite(node.scale, 3),
						"Invalid animated node transform");
					rig.Rest[i] = { glm::make_vec3(node.translation), rotation, glm::make_vec3(node.scale) };
				}
			}
			// Node indices need not be topologically sorted. Visit each parent first, once.
			std::vector<bool> ordered(data.nodes_count);
			auto visit = [&](auto& recurse, uint32_t index, int depth) -> void
			{
				if (ordered[index])
					return;
				Require(depth <= 256, "Cyclic or excessive glTF node hierarchy");
				if (auto parent = rig.Nodes[index].Parent; parent != UINT32_MAX)
					recurse(recurse, parent, depth + 1);
				rig.ParentFirst.push_back(index);
				ordered[index] = true;
			};
			for (uint32_t i = 0; i < data.nodes_count; ++i)
				visit(visit, i, 0);
		}

		void ReadJoints(AnimationRig& rig, const cgltf_skin& skin, const cgltf_data& data)
		{
			auto* inverse = skin.inverse_bind_matrices;
			Require(skin.joints_count && skin.joints_count <= 65536 && rig.Joints.size() + skin.joints_count <= 1048576,
				"Invalid glTF joint count");
			Require(!inverse || (!inverse->normalized && inverse->type == cgltf_type_mat4 && inverse->count == skin.joints_count &&
				inverse->component_type == cgltf_component_type_r_32f), "Invalid inverse bind matrices");
			for (size_t i = 0; i < skin.joints_count; ++i)
			{
				Require(skin.joints[i] != nullptr, "Missing glTF joint node");
				Joint joint{ uint32_t(cgltf_node_index(&data, skin.joints[i])), glm::mat4(1) };
				if (inverse)
					ReadValues(inverse, i, glm::value_ptr(joint.InverseBind), 16);
				rig.Joints.push_back(joint);
			}
		}
	}

	void ReadRig(AnimationRig& rig, const cgltf_data& data)
	{
		if (!data.animations_count && !data.skins_count)
			return;
		ReadHierarchy(rig, data);
		for (size_t i = 0; i < data.skins_count; ++i)
			ReadJoints(rig, data.skins[i], data);
		std::set<std::string> names;
		for (size_t i = 0; i < data.animations_count; ++i)
		{
			const auto& source = data.animations[i];
			auto& clip = rig.Clips.emplace_back();
			clip.Name = source.name && *source.name ? source.name : "Clip " + std::to_string(i + 1);
			if (!names.insert(clip.Name).second)
			{
				clip.Name += " #" + std::to_string(i + 1);
				while (!names.insert(clip.Name).second)
					clip.Name += "#";
			}

			std::set<std::pair<uint32_t, AnimationTrack::Target>> channels;
			for (size_t j = 0; j < source.channels_count; ++j)
			{
				auto track = ReadTrack(source.channels[j], data);
				Require(channels.emplace(track.Node, track.Property).second, "Duplicate glTF animation channel");
				clip.Duration = std::max(clip.Duration, track.Times.back());
				clip.Tracks.push_back(std::move(track));
			}
			Require(!clip.Tracks.empty(), "Empty glTF animation clip");
		}
	}

	void ReadInfluences(Primitive& mesh, const cgltf_node& node, const cgltf_primitive& source,
		const cgltf_data& data)
	{
		if (!node.skin)
		{
			mesh.Node = uint32_t(cgltf_node_index(&data, &node));
			return;
		}

		auto* joints = cgltf_find_accessor(&source, cgltf_attribute_type_joints, 0);
		auto* weights = cgltf_find_accessor(&source, cgltf_attribute_type_weights, 0);
		Require(joints && weights && joints->type == cgltf_type_vec4 && weights->type == cgltf_type_vec4 &&
			joints->count == mesh.Vertices.size() && weights->count == mesh.Vertices.size() &&
			!joints->normalized &&
			(joints->component_type == cgltf_component_type_r_8u || joints->component_type == cgltf_component_type_r_16u) &&
			((weights->component_type == cgltf_component_type_r_32f && !weights->normalized) ||
				(weights->normalized && (weights->component_type == cgltf_component_type_r_8u ||
					weights->component_type == cgltf_component_type_r_16u))),
			"Skinned glTF primitive requires JOINTS_0 and WEIGHTS_0 vectors");
		Require(!cgltf_find_accessor(&source, cgltf_attribute_type_joints, 1) &&
			!cgltf_find_accessor(&source, cgltf_attribute_type_weights, 1), "At most four joint influences per vertex");

		for (size_t i = 0; i < cgltf_skin_index(&data, node.skin); ++i)
			mesh.FirstJoint += uint32_t(data.skins[i].joints_count);
		mesh.JointCount = uint32_t(node.skin->joints_count);
		mesh.Influences.resize(mesh.Vertices.size());
		for (size_t i = 0; i < mesh.Influences.size(); ++i)
		{
			auto& value = mesh.Influences[i];
			Require(cgltf_accessor_read_uint(joints, i, &value.Joints.x, 4), "Invalid glTF joint index");
			ReadValues(weights, i, &value.Weights.x, 4);
			Require(glm::all(glm::lessThan(value.Joints, glm::uvec4(mesh.JointCount))), "Joint index outside skin");
			value.Joints += mesh.FirstJoint;
			float sum = glm::dot(value.Weights, glm::vec4(1));
			Require(glm::all(glm::greaterThanEqual(value.Weights, glm::vec4(0))) && sum > 0 && std::isfinite(sum),
				"Invalid skin weights");
			value.Weights /= sum;
		}
	}
}
