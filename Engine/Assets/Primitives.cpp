#include "Model.h"

#include <glm/gtc/constants.hpp>

namespace Strata
{
	Primitive MakeCube()
	{
		Primitive mesh;
		for (int axis = 0; axis < 3; axis++)
		{
			for (float sign : { -1.0f, 1.0f })
			{
				glm::vec3 normal(0), right(0), up(0);
				normal[axis] = sign;
				right[(axis + 1) % 3] = sign;
				up[(axis + 2) % 3] = 1.0f;
				uint32_t start = uint32_t(mesh.Vertices.size());
				for (int corner = 0; corner < 4; corner++)
				{
					float x = float(corner & 1), y = float(corner >> 1);
					auto p = normal * 0.5f + right * (x - 0.5f) + up * (y - 0.5f);
					mesh.Vertices.push_back({ p, normal, { x, 1.0f - y } });
				}
				for (int i : { 0, 1, 2, 1, 3, 2 })
					mesh.Indices.push_back(start + i);
			}
		}
		return mesh;
	}

	Primitive MakeRoundMesh(bool sphere)
	{
		Primitive mesh;
		constexpr uint32_t slices = 48;
		const uint32_t rings = sphere ? 24 : 1;
		for (uint32_t j = 0; j <= rings; j++)
		{
			float v = float(j) / rings;
			float latitude = (v - 0.5f) * glm::pi<float>();
			for (uint32_t i = 0; i <= slices; i++)
			{
				float u = float(i) / slices;
				float angle = u * glm::two_pi<float>();
				glm::vec3 n(std::cos(angle), 0, std::sin(angle));
				if (sphere)
					n = n * std::cos(latitude) + glm::vec3(0, std::sin(latitude), 0);
				auto p = n * 0.5f;
				if (!sphere)
					p.y = v - 0.5f;
				mesh.Vertices.push_back({ p, n, { u, 1 - v } });
				if (j && i)
				{
					uint32_t a = (j - 1) * (slices + 1) + i - 1, b = a + slices + 1;
					if (!sphere || j > 1)
						mesh.Indices.insert(mesh.Indices.end(), { a, b, a + 1 });
					if (!sphere || j < rings)
						mesh.Indices.insert(mesh.Indices.end(), { a + 1, b, b + 1 });
				}
			}
		}
		if (!sphere)
		{
			for (uint32_t j = 0; j < 2; j++)
			{
				uint32_t center = uint32_t(mesh.Vertices.size());
				glm::vec3 n(0, j ? 1 : -1, 0);
				mesh.Vertices.push_back({ n * 0.5f, n, { 0.5f, 0.5f } });
				for (uint32_t i = 0; i <= slices; i++)
				{
					auto p = mesh.Vertices[j * (slices + 1) + i].Position;
					mesh.Vertices.push_back({ p, n, { 0.5f + p.x, 0.5f + p.z } });
					if (i)
						mesh.Indices.insert(mesh.Indices.end(), { center, center + i + j, center + i + 1 - j });
				}
			}
		}
		return mesh;
	}
}
