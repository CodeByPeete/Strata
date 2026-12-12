#include "Renderer/SceneRenderer.h"

#include "Renderer/RenderData.h"

#include <glm/gtc/packing.hpp>
#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <stb_image.h>

#include <algorithm>
#include <bit>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace Strata
{
	namespace
	{
		namespace fs = std::filesystem;
		using Item = nvrhi::BindingSetItem;
		using Format = nvrhi::Format;
		using State = nvrhi::ResourceStates;

		template<typename T>
		T Require(T resource, const std::string& name)
		{
			if (!resource)
				throw std::runtime_error("NVRHI failed to create " + name);
			return resource;
		}

		std::vector<uint8_t> ReadBinary(const fs::path& path)
		{
			std::ifstream stream(path, std::ios::binary | std::ios::ate);
			auto size = stream.tellg();
			if (size <= 0 || size > std::numeric_limits<int>::max())
				throw std::runtime_error("Missing or invalid asset " + path.string());
			std::vector<uint8_t> bytes(static_cast<size_t>(size));
			stream.seekg(0);
			if (!stream.read(reinterpret_cast<char*>(bytes.data()), size))
				throw std::runtime_error("Could not read " + path.string());
			return bytes;
		}

		struct PanoramaData
		{
			int Width;
			int Height;
			std::vector<uint64_t> Pixels;
		};

		PanoramaData DecodePanorama(const fs::path& path)
		{
			auto bytes = ReadBinary(path);
			int size = static_cast<int>(bytes.size());
			int width, height, channels;
			if (!stbi_is_hdr_from_memory(bytes.data(), size)
				|| !stbi_info_from_memory(bytes.data(), size, &width, &height, &channels)
				|| width > 8192 || height > 4096 || width <= 0 || height <= 0)
				throw std::runtime_error("Expected a Radiance HDR panorama up to 8192x4096: " + path.string());

			std::unique_ptr<float, decltype(&stbi_image_free)> pixels(
				stbi_loadf_from_memory(bytes.data(), size, &width, &height, &channels, 3), stbi_image_free);
			if (!pixels)
				throw std::runtime_error("Could not decode HDR panorama " + path.string());

			// RGBA16F allows linear filtering even where float32 textures cannot be filtered.
			PanoramaData image{ width, height, std::vector<uint64_t>(size_t(width) * height) };
			for (size_t i = 0; i < image.Pixels.size(); ++i)
			{
				const float* rgb = pixels.get() + i * 3;
				glm::vec4 value(rgb[0], rgb[1], rgb[2], 1.0f);
				image.Pixels[i] = glm::packHalf4x16(glm::min(value, glm::vec4(65504.0f)));
			}
			return image;
		}

		// Matches the Vulkan push constant block in Shaders/Surface.glsl.
		struct SurfaceData
		{
			glm::mat4 Model;
			glm::vec4 BaseColor;
			glm::vec4 Properties;
			glm::vec4 Emission;
		};
		static_assert(sizeof(SurfaceData) == 112);

		struct MeshPart
		{
			nvrhi::BufferHandle Vertices, Indices;
			uint32_t IndexCount;
			nvrhi::BindingSetHandle Bindings;
			glm::vec4 BaseColor;
			glm::vec4 Properties;
			glm::vec3 Emission;
		};

		struct Draw
		{
			const MeshPart* Part;
			SurfaceData Surface;
		};

		struct Pass
		{
			nvrhi::BindingLayoutHandle Layout;
			nvrhi::BindingSetHandle Bindings;
			nvrhi::GraphicsPipelineHandle Pipeline;
			nvrhi::FramebufferHandle Target;

			void Bind(nvrhi::IDevice* device, const nvrhi::BindingSetDesc& bindings)
			{
				nvrhi::BindingSetHandle set;
				if (!nvrhi::utils::CreateBindingSetAndLayout(device, nvrhi::ShaderType::Pixel, 0, bindings, Layout, set))
					throw std::runtime_error("Could not create fullscreen pass bindings");
				Bindings = set;
			}

			nvrhi::GraphicsState GraphicsState() const
			{
				auto viewport = Target->getFramebufferInfo().getViewport();
				return nvrhi::GraphicsState().setFramebuffer(Target).setPipeline(Pipeline)
					.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(viewport));
			}

			void Fullscreen(nvrhi::ICommandList* commands, const float* roughness = nullptr) const
			{
				commands->setGraphicsState(GraphicsState().addBindingSet(Bindings));
				if (roughness)
					commands->setPushConstants(roughness, sizeof(float));
				commands->draw(nvrhi::DrawArguments().setVertexCount(3));
			}

			void Geometry(nvrhi::ICommandList* commands, const std::vector<Draw>& draws) const
			{
				nvrhi::utils::ClearDepthStencilAttachment(commands, Target, 1.0f, 0);
				auto state = GraphicsState();
				for (const auto& draw : draws)
				{
					const MeshPart& part = *draw.Part;
					auto drawState = state;
					drawState.addBindingSet(part.Bindings)
						.addVertexBuffer({ part.Vertices, 0, 0 })
						.setIndexBuffer({ part.Indices, Format::R32_UINT, 0 });
					commands->setGraphicsState(drawState);
					commands->setPushConstants(&draw.Surface, sizeof(draw.Surface));
					commands->drawIndexed(nvrhi::DrawArguments().setVertexCount(part.IndexCount));
				}
			}
		};
	}

	struct SceneRenderer::Data
	{
		Data(nvrhi::IDevice* device, const fs::path& shaderDirectory, const fs::path& projectRoot);

		nvrhi::ShaderHandle LoadShader(const std::string& name, nvrhi::ShaderType type) const;
		nvrhi::TextureHandle Target(const char* name, Format format, uint32_t width, uint32_t height,
			uint32_t levels = 1) const;
		nvrhi::FramebufferHandle Framebuffer(const nvrhi::FramebufferDesc& desc) const;
		void CreatePipeline(Pass& pass, const std::string& name, bool geometry = false);
		void SetOutput(nvrhi::ITexture* output);
		void UpdateLighting();

		void LoadEnvironment(const std::string& hdri);
		nvrhi::TextureHandle UploadImage(const Image& image, bool sRGB);
		nvrhi::BindingSetHandle Material(nvrhi::ITexture* color, nvrhi::ITexture* metallic, nvrhi::ITexture* normal);
		std::vector<MeshPart> UploadMesh(const Model& model);
		std::vector<Draw> Collect(const Scene& scene);

		nvrhi::DeviceHandle Device;
		fs::path Shaders, Root;
		nvrhi::CommandListHandle Commands;
		nvrhi::SamplerHandle Linear, Point, Wrap, Compare, PanoramaSampler;
		nvrhi::BufferHandle Frame;
		nvrhi::InputLayoutHandle Input;
		nvrhi::TextureHandle White, ShadowMap, Depth, Base, Normal, Emission, Occlusion, HDR;
		nvrhi::TextureHandle Panorama, Diffuse, Specular;
		std::string EnvironmentPath;
		uint32_t ReadyWidth = 0, ReadyHeight = 0;
		Pass Mesh, Shadow, Prefilter, SSAO, Lighting, Tonemap;
		std::unordered_map<std::string, std::vector<MeshPart>> Models;
	};

	nvrhi::ShaderHandle SceneRenderer::Data::LoadShader(const std::string& name, nvrhi::ShaderType type) const
	{
		auto binary = ReadBinary(Shaders / (name + ".spv"));
		if (binary.size() % 4 != 0 || binary.size() < 20)
			throw std::runtime_error("Invalid SPIR-V binary for " + name);
		auto desc = nvrhi::ShaderDesc().setShaderType(type).setDebugName(name);
		return Require(Device->createShader(desc, binary.data(), binary.size()), name);
	}

	nvrhi::TextureHandle SceneRenderer::Data::Target(const char* name, Format format,
		uint32_t width, uint32_t height, uint32_t levels) const
	{
		auto desc = nvrhi::TextureDesc().setDebugName(name).setFormat(format).setWidth(width)
			.setHeight(height).setMipLevels(levels).setIsRenderTarget(true)
			.enableAutomaticStateTracking(State::ShaderResource);
		return Require(Device->createTexture(desc), name);
	}

	nvrhi::FramebufferHandle SceneRenderer::Data::Framebuffer(const nvrhi::FramebufferDesc& desc) const
	{
		return Require(Device->createFramebuffer(desc), "framebuffer");
	}

	void SceneRenderer::Data::CreatePipeline(Pass& pass, const std::string& name, bool geometry)
	{
		if (pass.Pipeline)
			return; // Pass formats and layouts are independent of viewport size.

		auto vertex = LoadShader(geometry ? name + ".vert" : "Fullscreen.vert", nvrhi::ShaderType::Vertex);
		auto fragment = LoadShader(name + ".frag", nvrhi::ShaderType::Pixel);
		auto desc = nvrhi::GraphicsPipelineDesc().setVertexShader(vertex).setPixelShader(fragment)
			.addBindingLayout(pass.Layout);
		desc.renderState.rasterState.setCullNone().enableDepthClip();
		if (geometry)
			desc.setInputLayout(Input);
		else
			desc.renderState.depthStencilState.disableDepthTest().disableDepthWrite();
		if (&pass == &Shadow)
			desc.renderState.rasterState.setDepthBias(2).setSlopeScaleDepthBias(1.25f);

		pass.Pipeline = Require(Device->createGraphicsPipeline(desc, pass.Target->getFramebufferInfo()), name);
	}

	SceneRenderer::Data::Data(nvrhi::IDevice* device, const fs::path& shaderDirectory, const fs::path& projectRoot)
		: Device(device), Shaders(shaderDirectory), Root(projectRoot)
	{
		if (!Device)
			throw std::invalid_argument("SceneRenderer needs an NVRHI device");

		Commands = Require(Device->createCommandList(), "scene command list");
		Linear = Require(Device->createSampler({}), "linear sampler");
		Point = Require(Device->createSampler(nvrhi::SamplerDesc().setAllFilters(false)), "point sampler");
		Wrap = Require(Device->createSampler(nvrhi::SamplerDesc()
			.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap)), "material sampler");
		PanoramaSampler = Require(Device->createSampler(nvrhi::SamplerDesc()
			.setAddressU(nvrhi::SamplerAddressMode::Wrap)), "environment sampler");
		Compare = Require(Device->createSampler(nvrhi::SamplerDesc()
			.setReductionType(nvrhi::SamplerReductionType::Comparison)), "shadow sampler");

		Frame = Require(Device->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(
			sizeof(Rendering::FrameData), "Scene frame", 16)), "frame uniforms");
		nvrhi::VertexAttributeDesc attributes[] = {
			nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(Format::RGB32_FLOAT)
				.setOffset(offsetof(Vertex, Position)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("NORMAL").setFormat(Format::RGB32_FLOAT)
				.setOffset(offsetof(Vertex, Normal)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(Format::RG32_FLOAT)
				.setOffset(offsetof(Vertex, UV)).setElementStride(sizeof(Vertex))
		};
		Input = Require(Device->createInputLayout(attributes, std::size(attributes)), "mesh layout");
		Commands->open();
		White = UploadImage({ 1, 1, { 255, 255, 255, 255 } }, false);
		Commands->close();
		Device->executeCommandList(Commands);
		Panorama = Diffuse = Specular = White;

		Mesh.Bindings = Material(White, White, White);
		Shadow.Layout = Mesh.Layout;
		ShadowMap = Target("Directional shadow map", Format::D32, Rendering::ShadowResolution, Rendering::ShadowResolution);
		Shadow.Target = Framebuffer(nvrhi::FramebufferDesc().setDepthAttachment(ShadowMap));
		CreatePipeline(Shadow, "Shadow", true);
	}

	void SceneRenderer::Data::SetOutput(nvrhi::ITexture* output)
	{
		if (!output || output->getDesc().format != Format::RGBA8_UNORM || !output->getDesc().isRenderTarget
			|| !output->getDesc().keepInitialState || output->getDesc().sampleCount != 1)
			throw std::invalid_argument("Expected a single-sample, state-tracked RGBA8_UNORM render target");

		const auto& desc = output->getDesc();
		uint32_t width = desc.width;
		uint32_t height = desc.height;
		if (!Tonemap.Target || Tonemap.Target->getDesc().colorAttachments[0].texture != output)
			Tonemap.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(output));
		if (ReadyWidth == width && ReadyHeight == height)
			return;

		// An editor retry after a failed allocation or missing shader must rebuild
		// every dependent target, even when the caller supplied the same output.
		ReadyWidth = ReadyHeight = 0;
		Depth = Target("Scene depth", Format::D32, width, height);
		Base = Target("Base color and metalness", Format::RGBA8_UNORM, width, height);
		Normal = Target("World normal and roughness", Format::RGBA16_FLOAT, width, height);
		Emission = Target("Surface emission", Format::RGBA16_FLOAT, width, height);
		Occlusion = Target("Ambient visibility and distance", Format::RG16_FLOAT, width, height);
		HDR = Target("HDR radiance", Format::RGBA16_FLOAT, width, height);

		Mesh.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(Base).addColorAttachment(Normal)
			.addColorAttachment(Emission).setDepthAttachment(Depth));
		SSAO.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(Occlusion));
		Lighting.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(HDR));
		SSAO.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, Depth)).addItem(Item::Texture_SRV(1, Normal))
			.addItem(Item::Sampler(0, Point)));
		Tonemap.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, HDR)).addItem(Item::Sampler(0, Linear)));
		UpdateLighting();
		CreatePipeline(Mesh, "Mesh", true);
		CreatePipeline(SSAO, "Occlusion");
		CreatePipeline(Lighting, "Lighting");
		CreatePipeline(Tonemap, "Tonemap");
		ReadyWidth = width;
		ReadyHeight = height;
	}

	void SceneRenderer::Data::UpdateLighting()
	{
		Lighting.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, Depth)).addItem(Item::Texture_SRV(1, Normal))
			.addItem(Item::Texture_SRV(2, Base)).addItem(Item::Texture_SRV(3, Emission))
			.addItem(Item::Texture_SRV(4, Occlusion)).addItem(Item::Texture_SRV(5, ShadowMap))
			.addItem(Item::Texture_SRV(6, Panorama)).addItem(Item::Texture_SRV(7, Diffuse))
			.addItem(Item::Texture_SRV(8, Specular)).addItem(Item::Sampler(0, Point))
			.addItem(Item::Sampler(1, Compare)).addItem(Item::Sampler(2, PanoramaSampler)));
	}

	void SceneRenderer::Data::LoadEnvironment(const std::string& hdri)
	{
		if (hdri == EnvironmentPath)
			return;

		if (hdri.empty())
		{
			Panorama = Diffuse = Specular = White;
			Prefilter.Bindings = nullptr;
			Prefilter.Target = nullptr;
		}
		else
		{
			auto image = DecodePanorama(ResolveAsset(Root, hdri));
			auto panorama = Require(Device->createTexture(nvrhi::TextureDesc().setFormat(Format::RGBA16_FLOAT)
				.setWidth(image.Width).setHeight(image.Height).setDebugName(hdri)
				.enableAutomaticStateTracking(State::ShaderResource)), hdri);
			auto diffuse = Target("Diffuse irradiance", Format::RGBA16_FLOAT, 64, 32);
			auto specular = Target("GGX radiance", Format::RGBA16_FLOAT, 256, 128, Rendering::SpecularLevels);

			Prefilter.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::Texture_SRV(0, panorama))
				.addItem(Item::Sampler(0, PanoramaSampler)).addItem(Item::PushConstants(0, sizeof(float))));
			Prefilter.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(diffuse));
			CreatePipeline(Prefilter, "Prefilter");

			Commands->open();
			Commands->writeTexture(panorama, 0, 0, image.Pixels.data(), size_t(image.Width) * sizeof(uint64_t));
			float roughness = -1.0f; // Select cosine-weighted diffuse convolution.
			Prefilter.Fullscreen(Commands, &roughness);
			for (uint32_t mip = 0; mip < Rendering::SpecularLevels; ++mip)
			{
				auto attachment = nvrhi::FramebufferAttachment().setTexture(specular).setMipLevel(mip);
				Prefilter.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(attachment));
				roughness = float(mip) / float(Rendering::SpecularLevels - 1);
				Prefilter.Fullscreen(Commands, &roughness);
			}
			Commands->close();
			Device->executeCommandList(Commands);
			Panorama = panorama;
			Diffuse = diffuse;
			Specular = specular;
		}

		UpdateLighting();
		EnvironmentPath = hdri;
	}

	nvrhi::TextureHandle SceneRenderer::Data::UploadImage(const Image& image, bool sRGB)
	{
		if (image.Width <= 0 || image.Height <= 0 || image.Pixels.size() != size_t(image.Width) * image.Height * 4)
			throw std::invalid_argument("Invalid material texture");

		uint32_t levels = std::bit_width(static_cast<uint32_t>(std::max(image.Width, image.Height)));
		auto desc = nvrhi::TextureDesc().setWidth(image.Width).setHeight(image.Height).setMipLevels(levels)
			.setFormat(sRGB ? Format::SRGBA8_UNORM : Format::RGBA8_UNORM).setDebugName("Material map")
			.enableAutomaticStateTracking(State::ShaderResource);
		auto texture = Require(Device->createTexture(desc), "material texture");
		Commands->writeTexture(texture, 0, 0, image.Pixels.data(), size_t(image.Width) * 4);
		Image mip;
		for (uint32_t level = 1; level < levels; ++level)
		{
			mip = Rendering::NextMip(level == 1 ? image : mip, sRGB);
			Commands->writeTexture(texture, 0, level, mip.Pixels.data(), size_t(mip.Width) * 4);
		}
		return texture;
	}

	nvrhi::BindingSetHandle SceneRenderer::Data::Material(nvrhi::ITexture* color,
		nvrhi::ITexture* metallic, nvrhi::ITexture* normal)
	{
		auto desc = nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::PushConstants(1, sizeof(SurfaceData))).addItem(Item::Texture_SRV(0, color))
			.addItem(Item::Texture_SRV(1, metallic)).addItem(Item::Texture_SRV(2, normal))
			.addItem(Item::Sampler(0, Wrap));
		nvrhi::BindingSetHandle bindings;
		if (!nvrhi::utils::CreateBindingSetAndLayout(Device, nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel,
			0, desc, Mesh.Layout, bindings))
			throw std::runtime_error("Could not bind material");
		return bindings;
	}

	std::vector<MeshPart> SceneRenderer::Data::UploadMesh(const Model& model)
	{
		std::unordered_map<const Image*, nvrhi::TextureHandle> colors, maps;
		auto texture = [&](const std::shared_ptr<Image>& image, bool sRGB)
		{
			if (!image)
				return White;
			auto& uploaded = (sRGB ? colors : maps)[image.get()];
			if (!uploaded)
				uploaded = UploadImage(*image, sRGB);
			return uploaded;
		};

		std::vector<MeshPart> parts;
		parts.reserve(model.Primitives.size());
		Commands->open();
		for (const Primitive& primitive : model.Primitives)
		{
			if (primitive.Vertices.empty() || primitive.Indices.empty())
				continue;

			auto& part = parts.emplace_back();
			size_t vertexBytes = primitive.Vertices.size() * sizeof(Vertex);
			size_t indexBytes = primitive.Indices.size() * sizeof(uint32_t);
			part.Vertices = Require(Device->createBuffer(nvrhi::BufferDesc().setIsVertexBuffer(true)
				.setByteSize(vertexBytes).enableAutomaticStateTracking(State::VertexBuffer)), "vertex buffer");
			part.Indices = Require(Device->createBuffer(nvrhi::BufferDesc().setIsIndexBuffer(true)
				.setByteSize(indexBytes).enableAutomaticStateTracking(State::IndexBuffer)), "index buffer");
			Commands->writeBuffer(part.Vertices, primitive.Vertices.data(), vertexBytes);
			Commands->writeBuffer(part.Indices, primitive.Indices.data(), indexBytes);

			part.IndexCount = static_cast<uint32_t>(primitive.Indices.size());
			part.BaseColor = primitive.BaseColor;
			part.Properties = { primitive.Metallic, primitive.Roughness, primitive.NormalMap ? 1.0f : 0.0f, primitive.AlphaCutoff };
			part.Emission = primitive.Emission;
			if (primitive.Albedo || primitive.MetallicRoughness || primitive.NormalMap)
			{
				part.Bindings = Material(texture(primitive.Albedo, true), texture(primitive.MetallicRoughness, false),
					texture(primitive.NormalMap, false));
			}
			else
				part.Bindings = Mesh.Bindings;
		}
		Commands->close();
		Device->executeCommandList(Commands);
		return parts;
	}

	std::vector<Draw> SceneRenderer::Data::Collect(const Scene& scene)
	{
		std::vector<Draw> draws;
		draws.reserve(scene.Entities.size());
		for (const auto& [id, entity] : scene.Entities)
		{
			if (!entity.Mesh || !entity.Mesh->Visible)
				continue;
			const auto& mesh = *entity.Mesh;
			auto model = Models.find(mesh.Source);
			if (model == Models.end())
				model = Models.emplace(mesh.Source, UploadMesh(LoadModel(Root, mesh.Source))).first;

			auto transform = entity.Transform.Matrix();
			for (const auto& part : model->second)
			{
				SurfaceData surface;
				surface.Model = transform;
				surface.BaseColor = part.BaseColor * glm::vec4(mesh.Color, 1.0f);
				surface.Properties = part.Properties * glm::vec4(mesh.Metallic, mesh.Roughness, 1.0f, 1.0f);
				surface.Emission = glm::vec4(part.Emission + mesh.Emission, 0.0f);
				draws.push_back({ &part, surface });
			}
		}
		return draws;
	}

	SceneRenderer::SceneRenderer(nvrhi::IDevice* device, const fs::path& shaderDirectory, const fs::path& projectRoot)
		: m_Data(std::make_unique<Data>(device, shaderDirectory, projectRoot))
	{
	}

	SceneRenderer::~SceneRenderer() = default;

	void SceneRenderer::ValidatePanorama(const fs::path& path)
	{
		DecodePanorama(path);
	}

	void SceneRenderer::ClearAssetCache()
	{
		m_Data->Models.clear();
		if (!m_Data->EnvironmentPath.empty())
			m_Data->LoadEnvironment({});
	}

	void SceneRenderer::Render(const Scene& scene, const ViewCamera& camera, nvrhi::ITexture* output)
	{
		auto& data = *m_Data;
		data.SetOutput(output);
		data.LoadEnvironment(scene.Environment.HDRI);
		auto draws = data.Collect(scene);
		auto frame = Rendering::BuildFrame(scene, camera, output->getDesc().width, output->getDesc().height);

		auto& commands = data.Commands;
		commands->open();
		commands->writeBuffer(data.Frame, &frame, sizeof(frame));
		if (frame.Options.y)
			data.Shadow.Geometry(commands, draws);
		data.Mesh.Geometry(commands, draws);
		if (frame.Options.z)
			data.SSAO.Fullscreen(commands);
		data.Lighting.Fullscreen(commands);
		data.Tonemap.Fullscreen(commands);
		commands->close();
		data.Device->executeCommandList(commands);
	}
}
