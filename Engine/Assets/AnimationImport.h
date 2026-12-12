#pragma once

#include "Model.h"

struct cgltf_data;
struct cgltf_node;
struct cgltf_primitive;

namespace Strata
{
	void ReadRig(AnimationRig& rig, const cgltf_data& data);
	void ReadInfluences(Primitive& mesh, const cgltf_node& node, const cgltf_primitive& source,
		const cgltf_data& data);
}
