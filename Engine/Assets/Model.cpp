#include "Model.h"
#include "AnimationImport.h"
#include "Scene/Scene.h"

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <glm/gtc/type_ptr.hpp>
#include <climits>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace fs = std::filesystem;

namespace Strata
{
	Primitive MakeCube();
	Primitive MakeRoundMesh(bool sphere);

	namespace
	{
		cgltf_result ReadBuffer(const cgltf_memory_options* memory, const cgltf_file_options* file,
			const char* path, cgltf_size* size, void** data)
		{
			try
			{
				const auto& root = *static_cast<const fs::path*>(file->user_data);
				auto safe = ResolveAsset(root, fs::path(path).lexically_relative(root).generic_string());
				return cgltf_default_file_read(memory, file, safe.string().c_str(), size, data);
			}
			catch (const std::exception&)
			{
				return cgltf_result_io_error;
			}
		}

		class MaterialLoader
		{
		public:
			MaterialLoader(const fs::path& root, const fs::path& directory)
				: m_Root(root), m_Directory(directory.lexically_relative(root)) {}

			std::shared_ptr<Image> Load(const cgltf_texture_view& view)
			{
				if (!view.texture)
					return {};
				auto* source = view.texture->image;
				if (!source || view.texcoord != 0)
					throw std::runtime_error("Expected a PNG or JPEG with TEXCOORD_0");
				if (m_Images.contains(source))
					return m_Images.at(source);

				auto image = std::make_shared<Image>();
				int channels;
				stbi_uc* pixels = nullptr;
				if (source->buffer_view)
				{
					auto bytes = cgltf_buffer_view_data(source->buffer_view);
					if (!bytes || !source->buffer_view->size || source->buffer_view->size > INT_MAX)
						throw std::runtime_error("Invalid image buffer");
					pixels = stbi_load_from_memory(bytes, int(source->buffer_view->size),
						&image->Width, &image->Height, &channels, 4);
				}
				else if (source->uri && std::strncmp(source->uri, "data:", 5) == 0)
				{
					const char* encoded = std::strstr(source->uri, ";base64,");
					if (!encoded)
						throw std::runtime_error("Unsupported image data URI");
					encoded += 8;
					size_t length = std::strlen(encoded);
					while (length && encoded[length - 1] == '=')
						length--;
					size_t bytes = length * 6 / 8;
					void* decoded = nullptr;
					cgltf_options options{};
					if (cgltf_load_buffer_base64(&options, bytes, encoded, &decoded) != cgltf_result_success)
						throw std::runtime_error("Invalid base64 image");
					pixels = stbi_load_from_memory(static_cast<stbi_uc*>(decoded), int(bytes),
						&image->Width, &image->Height, &channels, 4);
					std::free(decoded);
				}
				else if (source->uri)
				{
					std::string uri(source->uri);
					uri.resize(cgltf_decode_uri(uri.data()));
					auto path = ResolveAsset(m_Root, (m_Directory / uri).generic_string());
					pixels = stbi_load(path.string().c_str(), &image->Width, &image->Height, &channels, 4);
				}
				if (!pixels)
					throw std::runtime_error("Cannot decode glTF texture");
				std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> storage(pixels, stbi_image_free);
				image->Pixels.assign(pixels, pixels + size_t(image->Width) * image->Height * 4);
				m_Images.emplace(source, image);
				return image;
			}

		private:
			fs::path m_Root, m_Directory;
			std::unordered_map<const cgltf_image*, std::shared_ptr<Image>> m_Images;
		};

		// cgltf reads native scalar pointers during validation, including the index bounds check.
		// Validate alignment and ranges with subtraction before those reads can take place.
		void ValidateBuffers(const cgltf_data& data)
		{
			for (size_t i = 0; i < data.buffers_count; ++i)
				if (!data.buffers[i].data)
					throw std::runtime_error("Unresolved glTF buffer");
			for (size_t i = 0; i < data.buffer_views_count; ++i)
			{
				const auto& view = data.buffer_views[i];
				if (view.has_meshopt_compression)
					throw std::runtime_error("Meshopt-compressed glTF is unsupported");
				if (!view.buffer || view.offset > view.buffer->size || view.size > view.buffer->size - view.offset)
					throw std::runtime_error("Out-of-range glTF buffer view");
			}
			for (size_t i = 0; i < data.accessors_count; ++i)
			{
				const auto& accessor = data.accessors[i];
				auto size = cgltf_component_size(accessor.component_type);
				auto element = cgltf_calc_size(accessor.type, accessor.component_type);
				if (accessor.is_sparse)
					throw std::runtime_error("Sparse glTF accessors are unsupported");
				if (!size || !element || !accessor.count || accessor.count > UINT32_MAX)
					throw std::runtime_error("Invalid glTF accessor layout");
				const auto* view = accessor.buffer_view;
				if (!view)
					continue;
				if (reinterpret_cast<uintptr_t>(cgltf_buffer_view_data(view)) % size ||
					accessor.offset % size || accessor.stride % size || accessor.stride < element ||
					accessor.offset > view->size || element > view->size - accessor.offset ||
					accessor.count - 1 > (view->size - accessor.offset - element) / accessor.stride)
					throw std::runtime_error("Misaligned or out-of-range glTF accessor");
			}
		}

		Primitive ReadPrimitive(const cgltf_primitive& input, const glm::mat4& world, MaterialLoader& materials)
		{
			if (input.type != cgltf_primitive_type_triangles || input.has_draco_mesh_compression)
				throw std::runtime_error("Only uncompressed glTF triangles are supported");
			Primitive mesh;
			const auto* positions = cgltf_find_accessor(&input, cgltf_attribute_type_position, 0);
			const auto* normals = cgltf_find_accessor(&input, cgltf_attribute_type_normal, 0);
			const auto* uv = cgltf_find_accessor(&input, cgltf_attribute_type_texcoord, 0);
			if (!positions || positions->count > UINT32_MAX || positions->type != cgltf_type_vec3 ||
				(normals && normals->type != cgltf_type_vec3) || (uv && uv->type != cgltf_type_vec2))
				throw std::runtime_error("Invalid glTF vertex attributes");
			const glm::mat3 basis(world);
			const bool mirror = glm::determinant(basis) < 0;
			// A planar surface may still render when the third axis has zero scale.
			glm::mat3 normalMatrix(glm::cross(basis[1], basis[2]), glm::cross(basis[2], basis[0]),
				glm::cross(basis[0], basis[1]));
			if (mirror)
				normalMatrix = -normalMatrix;
			mesh.Vertices.resize(positions->count);
			for (size_t i = 0; i < positions->count; i++)
			{
				auto& vertex = mesh.Vertices[i];
				vertex = { glm::vec3(0), glm::vec3(0), glm::vec2(0) };
				if (!cgltf_accessor_read_float(positions, i, &vertex.Position.x, 3) ||
					(normals && !cgltf_accessor_read_float(normals, i, &vertex.Normal.x, 3)) ||
					(uv && !cgltf_accessor_read_float(uv, i, &vertex.UV.x, 2)))
					throw std::runtime_error("Cannot read glTF vertex data");
				vertex.Position = world * glm::vec4(vertex.Position, 1);
				vertex.Normal = normalMatrix * vertex.Normal;
			}
			if (input.indices && (!input.indices->buffer_view || input.indices->is_sparse))
				throw std::runtime_error("Expected a dense glTF index buffer");
			const auto count = input.indices ? input.indices->count : positions->count;
			if (count < 3 || count > UINT32_MAX || count % 3 != 0)
				throw std::runtime_error("Invalid glTF index count");
			mesh.Indices.reserve(count);
			for (size_t i = 0; i < count; i++)
			{
				auto index = input.indices ? cgltf_accessor_read_index(input.indices, i) : i;
				if (index >= mesh.Vertices.size())
					throw std::runtime_error("Out of range glTF index");
				mesh.Indices.push_back(uint32_t(index));
			}
			for (size_t i = 0; i < count; i += 3)
			{
				if (mirror)
					std::swap(mesh.Indices[i], mesh.Indices[i + 1]);
				if (!normals)
				{
					auto& a = mesh.Vertices[mesh.Indices[i]];
					auto& b = mesh.Vertices[mesh.Indices[i + 1]];
					auto& c = mesh.Vertices[mesh.Indices[i + 2]];
					auto normal = glm::cross(b.Position - a.Position, c.Position - a.Position);
					a.Normal += normal;
					b.Normal += normal;
					c.Normal += normal;
				}
			}
			for (auto& vertex : mesh.Vertices)
			{
				// Cofactors and generated face normals scale with area. Preserve
				// the direction of small triangles before normalizing.
				float length = glm::length(vertex.Normal);
				vertex.Normal = std::isfinite(length) && length > 1e-15f ?
					vertex.Normal / length : glm::vec3(0, 1, 0);
			}
			if (input.material)
			{
				mesh.AlphaBlend = input.material->alpha_mode == cgltf_alpha_mode_blend;
				mesh.DoubleSided = input.material->double_sided;
				if (input.material->alpha_mode == cgltf_alpha_mode_mask)
					mesh.AlphaCutoff = input.material->alpha_cutoff;
				auto& pbr = input.material->pbr_metallic_roughness;
				mesh.BaseColor = glm::make_vec4(pbr.base_color_factor);
				if (!(mesh.BaseColor.a >= 0.0f && mesh.BaseColor.a <= 1.0f))
					throw std::runtime_error("Expected glTF base color alpha in [0,1]");
				mesh.Metallic = pbr.metallic_factor;
				mesh.Roughness = pbr.roughness_factor;
				mesh.Emission = glm::make_vec3(input.material->emissive_factor);
				mesh.Albedo = materials.Load(pbr.base_color_texture);
				mesh.MetallicRoughness = materials.Load(pbr.metallic_roughness_texture);
				mesh.NormalMap = materials.Load(input.material->normal_texture);
			}
			return mesh;
		}

		void ReadNode(Model& model, const cgltf_data& data, const cgltf_node& node, MaterialLoader& materials, int depth)
		{
			if (depth > 256)
				throw std::runtime_error("Excessive glTF node depth");
			if (node.mesh)
			{
				// Bake static transforms once. Animated primitives retain their local positions.
				glm::mat4 transform(1);
				if (model.Rig.Nodes.empty())
					cgltf_node_transform_world(&node, glm::value_ptr(transform));
				for (size_t i = 0; i < node.mesh->primitives_count; i++)
				{
					const auto& primitive = node.mesh->primitives[i];
					auto mesh = ReadPrimitive(primitive, transform, materials);
					if (!model.Rig.Nodes.empty())
						ReadInfluences(mesh, node, primitive, data);
					model.Primitives.push_back(std::move(mesh));
				}
			}
			for (size_t i = 0; i < node.children_count; i++)
				ReadNode(model, data, *node.children[i], materials, depth + 1);
		}
	}

	Model LoadModel(const fs::path& projectRoot, const std::string& source)
	{
		Model result;
		if (source == "Cube" || source == "Sphere" || source == "Cylinder")
		{
			result.Primitives.push_back(source == "Cube" ? MakeCube() : MakeRoundMesh(source == "Sphere"));
			return result;
		}

		auto root = fs::canonical(projectRoot);
		auto path = ResolveAsset(root, source);
		cgltf_options options{};
		options.file.read = ReadBuffer;
		options.file.user_data = &root;
		cgltf_data* data = nullptr;
		if (cgltf_parse_file(&options, path.string().c_str(), &data) != cgltf_result_success)
			throw std::runtime_error("Cannot parse glTF: " + source);
		std::unique_ptr<cgltf_data, decltype(&cgltf_free)> storage(data, cgltf_free);
		if (cgltf_load_buffers(&options, data, path.string().c_str()) != cgltf_result_success)
			throw std::runtime_error("Invalid glTF or missing buffers: " + source);
		ValidateBuffers(*data);
		if (cgltf_validate(data) != cgltf_result_success)
			throw std::runtime_error("Invalid glTF: " + source);

		MaterialLoader materials(root, path.parent_path());
		ReadRig(result.Rig, *data);
		auto* scene = data->scene ? data->scene : data->scenes;
		if (scene)
		{
			for (size_t i = 0; i < scene->nodes_count; i++)
				ReadNode(result, *data, *scene->nodes[i], materials, 0);
		}
		else
		{
			for (size_t i = 0; i < data->nodes_count; i++)
				if (!data->nodes[i].parent)
					ReadNode(result, *data, data->nodes[i], materials, 0);
		}
		if (result.Primitives.empty())
			throw std::runtime_error("glTF contains no meshes: " + source);
		return result;
	}
}
