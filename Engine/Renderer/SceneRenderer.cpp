#include "Renderer/SceneRenderer.h"
#include "Renderer/HudRenderer.h"

#include "Renderer/RenderData.h"

#include <glm/gtc/packing.hpp>
#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <stb_image.h>

#include <algorithm>
#include <bit>
#include <cmath>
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

		// Seven per-instance vertex attributes, matching Shaders/Surface.glsl.
		struct SurfaceData
		{
			glm::mat4 Model;
			glm::vec4 BaseColor;
			glm::vec4 Properties;
			glm::vec4 Emission;
		};
		static_assert(sizeof(SurfaceData) == 112);

		struct Instance
		{
			SurfaceData Surface;
			uint32_t Views;
		};

		struct MeshPart
		{
			nvrhi::BufferHandle Vertices, Indices;
			uint32_t IndexCount;
			nvrhi::BindingSetHandle Bindings;
			glm::vec4 BaseColor;
			glm::vec4 Properties;
			glm::vec3 Emission;
			Rendering::Bounds Bounds;
			std::vector<Instance> Instances;
			uint32_t Node, FirstJoint, JointCount;
			bool AlphaBlend, DoubleSided;

			Rendering::Bounds WorldBounds(const glm::mat4& transform, const AnimationPose& pose) const
			{
				if (!JointCount)
					return Bounds.Transform(transform);

				// Skin weights form a convex combination. The union of the transformed boxes
				// encloses every vertex, even when a clip moves joints beyond the rest bounds.
				glm::vec3 lo(std::numeric_limits<float>::max()), hi(-std::numeric_limits<float>::max());
				for (uint32_t j = FirstJoint; j < FirstJoint + JointCount; ++j)
				{
					auto bounds = Bounds.Transform(transform * pose.Palette[j]);
					lo = glm::min(lo, bounds.Center - bounds.Extent);
					hi = glm::max(hi, bounds.Center + bounds.Extent);
				}
				return { (lo + hi) * 0.5f, (hi - lo) * 0.5f };
			}
		};

		struct UploadedModel
		{
			std::vector<MeshPart> Parts;
			AnimationRig Rig;
		};

		struct Draw
		{
			const MeshPart* Part;
			uint32_t First;
			uint32_t Count;
		};

		struct TransparentInstance
		{
			const MeshPart* Part;
			uint32_t Index;
			float Depth;
		};

		struct Pass
		{
			nvrhi::BindingLayoutHandle Layout;
			nvrhi::BindingSetHandle Bindings;
			nvrhi::GraphicsPipelineHandle Pipeline;
			nvrhi::FramebufferHandle Target;

			void Bind(nvrhi::IDevice* device, const nvrhi::BindingSetDesc& bindings, uint32_t space = 0)
			{
				nvrhi::BindingSetHandle set;
				if (!nvrhi::utils::CreateBindingSetAndLayout(device, nvrhi::ShaderType::Pixel, space, bindings, Layout, set))
					throw std::runtime_error("Could not create render pass bindings");
				Bindings = set;
			}

			nvrhi::GraphicsState GraphicsState() const
			{
				auto viewport = Target->getFramebufferInfo().getViewport();
				return nvrhi::GraphicsState().setFramebuffer(Target).setPipeline(Pipeline)
					.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(viewport));
			}

			void Fullscreen(nvrhi::ICommandList* commands, const float* parameter = nullptr) const
			{
				commands->setGraphicsState(GraphicsState().addBindingSet(Bindings));
				if (parameter)
					commands->setPushConstants(parameter, sizeof(float));
				commands->draw(nvrhi::DrawArguments().setVertexCount(3));
			}

			void Geometry(nvrhi::ICommandList* commands, const std::vector<Draw>& draws,
				nvrhi::IBuffer* instances, nvrhi::IBindingSet* palette, uint32_t level = 0,
				nvrhi::IBindingSet* lighting = nullptr) const
			{
				auto state = GraphicsState();
				if (Target->getDesc().colorAttachments.empty())
				{
					const float size = float(Rendering::ShadowResolution);
					const float x = float(level % 2) * size;
					const float y = float(level / 2) * size;
					state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
						nvrhi::Viewport(x, x + size, y, y + size, 0, 1)));
				}
				for (const auto& draw : draws)
				{
					const MeshPart& part = *draw.Part;
					auto drawState = state;
					drawState.addBindingSet(part.Bindings).addBindingSet(palette)
						.addVertexBuffer({ part.Vertices, 0, 0 })
						.addVertexBuffer({ instances, 1, 0 })
						.setIndexBuffer({ part.Indices, Format::R32_UINT, 0 });
					if (lighting)
						drawState.addBindingSet(lighting);
					commands->setGraphicsState(drawState);
					commands->setPushConstants(&level, sizeof(level));
					commands->drawIndexed(nvrhi::DrawArguments().setVertexCount(part.IndexCount)
						.setStartInstanceLocation(draw.First).setInstanceCount(draw.Count));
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
		void SetOutput(nvrhi::ITexture* output, const EnvironmentSettings& settings);
		void ResizeTargets(uint32_t width, uint32_t height);
		void UpdateLighting();
		void SetupBloom(bool enabled);
		void ApplyBloom(float threshold);

		void LoadEnvironment(const std::string& hdri);
		nvrhi::TextureHandle UploadImage(const Image& image, bool sRGB);
		nvrhi::BindingSetHandle Material(nvrhi::ITexture* color, nvrhi::ITexture* metallic, nvrhi::ITexture* normal,
			nvrhi::IBuffer* influences);
		void ReservePalette(size_t joints);
		UploadedModel UploadMesh(Model model);
		void Collect(const Scene& scene, const Rendering::FrameData& frame);
		void BuildBatches(uint32_t viewCount);
		void SortTransparent();

		nvrhi::DeviceHandle Device;
		fs::path Shaders, Root;
		nvrhi::CommandListHandle Commands;
		nvrhi::SamplerHandle Linear, Point, Wrap, Compare, PanoramaSampler;
		nvrhi::BufferHandle Frame, InstanceBuffer, LightTiles, EmptyInfluences, Palette;
		nvrhi::BindingLayoutHandle PaletteLayout;
		nvrhi::BindingSetHandle PaletteBindings;
		AnimationPose Pose;
		std::vector<glm::mat4> Joints;
		std::vector<MeshPart*> ActiveParts;
		std::array<std::vector<Draw>, 1 + Rendering::ShadowLevels> Draws;
		std::vector<TransparentInstance> TransparentInstances;
		std::vector<Draw> TransparentDraws;
		std::vector<SurfaceData> Instances;
		std::vector<uint32_t> LightMasks;
		RenderStats Stats;
		nvrhi::InputLayoutHandle Input;
		nvrhi::TextureHandle White, ShadowMap, Depth, Base, Normal, Emission, Occlusion, HDR;
		nvrhi::TextureHandle Panorama, Diffuse, Specular;
		std::string EnvironmentPath;
		uint32_t ReadyWidth = 0, ReadyHeight = 0;
		Pass Mesh, Shadow, Prefilter, SSAO, Lighting, Transparent, Tonemap;
		nvrhi::BindingLayoutHandle BloomLayout;
		nvrhi::GraphicsPipelineHandle BloomPipeline;
		std::vector<Pass> BloomPasses;
		uint32_t BloomLevels = 0;
		HudRenderer Hud;
		std::unordered_map<std::string, UploadedModel> Models;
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

		auto vertexName = &pass == &Transparent ? "Mesh" : name;
		auto vertex = LoadShader(geometry ? vertexName + ".vert" : "Fullscreen.vert", nvrhi::ShaderType::Vertex);
		auto fragment = LoadShader(name + ".frag", nvrhi::ShaderType::Pixel);
		auto desc = nvrhi::GraphicsPipelineDesc().setVertexShader(vertex).setPixelShader(fragment);
		desc.renderState.rasterState.setCullNone().enableDepthClip();
		if (geometry)
			desc.setInputLayout(Input).addBindingLayout(Mesh.Layout).addBindingLayout(PaletteLayout);
		else
		{
			desc.addBindingLayout(pass.Layout);
			desc.renderState.depthStencilState.disableDepthTest().disableDepthWrite();
		}
		if (&pass == &Shadow)
			desc.renderState.rasterState.setDepthBias(2).setSlopeScaleDepthBias(1.25f);
		if (&pass == &Transparent)
		{
			desc.addBindingLayout(pass.Layout);
			desc.renderState.depthStencilState.disableDepthWrite();
			desc.renderState.rasterState.setFrontCounterClockwise(true);
			desc.renderState.blendState.targets[0].enableBlend().setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
				.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha).setSrcBlendAlpha(nvrhi::BlendFactor::One)
				.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
		}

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
				.setOffset(offsetof(Vertex, UV)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("INSTANCE").setFormat(Format::RGBA32_FLOAT)
				.setBufferIndex(1).setIsInstanced(true).setArraySize(7).setElementStride(sizeof(SurfaceData))
		};
		Input = Require(Device->createInputLayout(attributes, std::size(attributes)), "mesh layout");
		Commands->open();
		White = UploadImage({ 1, 1, { 255, 255, 255, 255 } }, false);
		Commands->close();
		Device->executeCommandList(Commands);
		Panorama = Diffuse = Specular = White;

		EmptyInfluences = Require(Device->createBuffer(nvrhi::BufferDesc().setByteSize(sizeof(Influence))
			.setStructStride(sizeof(Influence)).enableAutomaticStateTracking(State::ShaderResource)), "empty skin");
		ReservePalette(1);
		Mesh.Bindings = Material(White, White, White, EmptyInfluences);
	}

	void SceneRenderer::Data::SetOutput(nvrhi::ITexture* output, const EnvironmentSettings& settings)
	{
		if (!output || output->getDesc().format != Format::RGBA8_UNORM || !output->getDesc().isRenderTarget
			|| !output->getDesc().keepInitialState || output->getDesc().sampleCount != 1)
			throw std::invalid_argument("Expected a single-sample, state-tracked RGBA8_UNORM render target");

		const auto& desc = output->getDesc();
		uint32_t width = desc.width;
		uint32_t height = desc.height;
		if (!Tonemap.Target || Tonemap.Target->getDesc().colorAttachments[0].texture != output)
			Tonemap.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(output));
		const bool bloom = settings.Bloom > 0.0f;
		uint32_t atlasSize = Rendering::ShadowResolution * (settings.Cascades && settings.Shadows ? 2 : 1);
		bool shadowChanged = !ShadowMap || ShadowMap->getDesc().width != atlasSize;
		bool resize = ReadyWidth != width || ReadyHeight != height;
		bool bloomChanged = (BloomLevels > 0) != bloom;
		if (!resize && !shadowChanged && !bloomChanged)
			return;

		// A failed allocation invalidates all dependent targets for the next retry.
		ReadyWidth = ReadyHeight = 0;
		if (shadowChanged)
		{
			auto atlas = Target("Directional shadow atlas", Format::D32, atlasSize, atlasSize);
			Shadow.Target = Framebuffer(nvrhi::FramebufferDesc().setDepthAttachment(atlas));
			ShadowMap = atlas;
		}
		if (resize)
			ResizeTargets(width, height);
		if (resize || bloomChanged)
			SetupBloom(bloom);
		if (resize || shadowChanged)
			UpdateLighting();
		CreatePipeline(Shadow, "Shadow", true);
		CreatePipeline(Mesh, "Mesh", true);
		CreatePipeline(SSAO, "Occlusion");
		CreatePipeline(Lighting, "Lighting");
		CreatePipeline(Transparent, "Transparent", true);
		CreatePipeline(Tonemap, "Tonemap");
		ReadyWidth = width;
		ReadyHeight = height;
	}

	void SceneRenderer::Data::ResizeTargets(uint32_t width, uint32_t height)
	{
		Depth = Target("Scene depth", Format::D32, width, height);
		Base = Target("Base color and metalness", Format::RGBA8_UNORM, width, height);
		Normal = Target("World normal and roughness", Format::RGBA16_FLOAT, width, height);
		Emission = Target("Surface emission", Format::RGBA16_FLOAT, width, height);
		Occlusion = Target("Ambient visibility and distance", Format::RG16_FLOAT, width, height);
		HDR = Target("HDR radiance", Format::RGBA16_FLOAT, width, height);
		constexpr uint32_t tile = Rendering::LightTileSize;
		uint32_t tiles = ((width + tile - 1) / tile) * ((height + tile - 1) / tile);
		LightTiles = Require(Device->createBuffer(nvrhi::BufferDesc().setStructStride(sizeof(uint32_t))
			.setByteSize(tiles * sizeof(uint32_t) * (Rendering::LocalLightLimit / 32))
			.setDebugName("Local light tile masks").enableAutomaticStateTracking(State::ShaderResource)), "light tiles");

		Mesh.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(Base).addColorAttachment(Normal)
			.addColorAttachment(Emission).setDepthAttachment(Depth));
		SSAO.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(Occlusion));
		Lighting.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(HDR));
		Transparent.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(HDR).setDepthAttachment(Depth));
		SSAO.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, Depth)).addItem(Item::Texture_SRV(1, Normal))
			.addItem(Item::Sampler(0, Point)));
	}

	void SceneRenderer::Data::SetupBloom(bool enabled)
	{
		BloomPasses.clear();
		BloomLevels = 0;
		auto source = HDR;
		if (enabled)
		{
			auto step = [&](const nvrhi::TextureHandle& detail, uint32_t width, uint32_t height)
			{
				auto result = Target("Bloom", Format::RGBA16_FLOAT, width, height);
				Pass pass;
				pass.Layout = BloomLayout;
				pass.Pipeline = BloomPipeline;
				pass.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::Texture_SRV(0, source))
					.addItem(Item::Texture_SRV(1, detail)).addItem(Item::Sampler(0, Linear))
					.addItem(Item::PushConstants(0, sizeof(float))));
				pass.Target = Framebuffer(nvrhi::FramebufferDesc().addColorAttachment(result));
				CreatePipeline(pass, "Bloom");
				BloomLayout = pass.Layout;
				BloomPipeline = pass.Pipeline;
				BloomPasses.push_back(std::move(pass));
				source = result;
			};

			std::array<nvrhi::TextureHandle, 5> levels;
			for (auto& level : levels)
			{
				const auto& desc = source->getDesc();
				step(White, (desc.width + 1) / 2, (desc.height + 1) / 2);
				level = source;
				++BloomLevels;
				if (level->getDesc().width == 1 && level->getDesc().height == 1)
					break;
			}
			for (int i = int(BloomLevels) - 2; i >= 0; --i)
			{
				const auto& detail = levels[i];
				step(detail, detail->getDesc().width, detail->getDesc().height);
			}
		}

		Tonemap.Bind(Device, nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, HDR)).addItem(Item::Texture_SRV(1, enabled ? source : White))
			.addItem(Item::Sampler(0, Linear)));
	}

	void SceneRenderer::Data::ApplyBloom(float threshold)
	{
		for (size_t i = 0; i < BloomPasses.size(); ++i)
		{
			float filter = i == 0 ? threshold : (i < BloomLevels ? -1.0f : -2.0f);
			BloomPasses[i].Fullscreen(Commands, &filter);
		}
	}

	void SceneRenderer::Data::UpdateLighting()
	{
		// The forward pass needs the same light data, but its depth texture is an attachment.
		auto lights = nvrhi::BindingSetDesc().addItem(Item::Texture_SRV(5, ShadowMap))
			.addItem(Item::Texture_SRV(6, Panorama)).addItem(Item::Texture_SRV(7, Diffuse))
			.addItem(Item::Texture_SRV(8, Specular)).addItem(Item::StructuredBuffer_SRV(9, LightTiles))
			.addItem(Item::Sampler(0, Point))
			.addItem(Item::Sampler(1, Compare)).addItem(Item::Sampler(2, PanoramaSampler));
		Transparent.Bind(Device, lights, 2);
		Lighting.Bind(Device, lights.addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::Texture_SRV(0, Depth)).addItem(Item::Texture_SRV(1, Normal))
			.addItem(Item::Texture_SRV(2, Base)).addItem(Item::Texture_SRV(3, Emission))
			.addItem(Item::Texture_SRV(4, Occlusion)));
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
		nvrhi::ITexture* metallic, nvrhi::ITexture* normal, nvrhi::IBuffer* influences)
	{
		auto desc = nvrhi::BindingSetDesc().addItem(Item::ConstantBuffer(0, Frame))
			.addItem(Item::PushConstants(1, sizeof(uint32_t))).addItem(Item::Texture_SRV(0, color))
			.addItem(Item::Texture_SRV(1, metallic)).addItem(Item::Texture_SRV(2, normal))
			.addItem(Item::StructuredBuffer_SRV(3, influences)).addItem(Item::Sampler(0, Wrap));
		nvrhi::BindingSetHandle bindings;
		if (!nvrhi::utils::CreateBindingSetAndLayout(Device, nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel,
			0, desc, Mesh.Layout, bindings))
			throw std::runtime_error("Could not bind material");
		return bindings;
	}

	void SceneRenderer::Data::ReservePalette(size_t joints)
	{
		if (Palette && Palette->getDesc().byteSize >= sizeof(glm::mat4) * joints)
			return;
		auto buffer = Require(Device->createBuffer(nvrhi::BufferDesc().setStructStride(sizeof(glm::mat4))
			.setByteSize(sizeof(glm::mat4) * std::bit_ceil(joints)).setDebugName("Joint palettes")
			.enableAutomaticStateTracking(State::ShaderResource)), "joint palettes");
		auto desc = nvrhi::BindingSetDesc().addItem(Item::StructuredBuffer_SRV(0, buffer));
		nvrhi::BindingSetHandle bindings;
		if (!nvrhi::utils::CreateBindingSetAndLayout(Device, nvrhi::ShaderType::Vertex, 1, desc,
			PaletteLayout, bindings))
			throw std::runtime_error("Could not bind joint palette");
		PaletteBindings = bindings;
		Palette = buffer;
	}

	UploadedModel SceneRenderer::Data::UploadMesh(Model model)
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

			glm::vec3 minimum = primitive.Vertices.front().Position;
			glm::vec3 maximum = minimum;
			for (const auto& vertex : primitive.Vertices)
			{
				minimum = glm::min(minimum, vertex.Position);
				maximum = glm::max(maximum, vertex.Position);
			}
			part.Bounds = { (maximum + minimum) * 0.5f, (maximum - minimum) * 0.5f };
			part.IndexCount = static_cast<uint32_t>(primitive.Indices.size());
			part.BaseColor = primitive.BaseColor;
			part.Properties = { primitive.Metallic, primitive.Roughness, primitive.NormalMap ? 1.0f : 0.0f, primitive.AlphaCutoff };
			part.Emission = primitive.Emission;
			part.Node = primitive.Node;
			part.FirstJoint = primitive.FirstJoint;
			part.JointCount = primitive.JointCount;
			part.AlphaBlend = primitive.AlphaBlend;
			part.DoubleSided = primitive.DoubleSided;
			auto influences = EmptyInfluences;
			if (part.JointCount)
			{
				size_t bytes = sizeof(Influence) * primitive.Influences.size();
				influences = Require(Device->createBuffer(nvrhi::BufferDesc().setStructStride(sizeof(Influence))
					.setByteSize(bytes).enableAutomaticStateTracking(State::ShaderResource)), "skin weights");
				Commands->writeBuffer(influences, primitive.Influences.data(), bytes);
			}
			if (part.JointCount || primitive.Albedo || primitive.MetallicRoughness || primitive.NormalMap)
			{
				part.Bindings = Material(texture(primitive.Albedo, true), texture(primitive.MetallicRoughness, false),
					texture(primitive.NormalMap, false), influences);
			}
			else
				part.Bindings = Mesh.Bindings;
		}
		Commands->close();
		Device->executeCommandList(Commands);
		return { std::move(parts), std::move(model.Rig) };
	}

	void SceneRenderer::Data::Collect(const Scene& scene, const Rendering::FrameData& frame)
	{
		for (auto* part : ActiveParts)
			part->Instances.clear();
		ActiveParts.clear();
		TransparentInstances.clear();
		Joints.clear();

		// Cull independently for the camera and every light volume. An object outside the camera
		// may cast a shadow into it, and an object beyond shadow coverage must remain visible.
		const uint32_t viewCount = 1 + frame.Options.y;
		std::array<Rendering::Frustum, 1 + Rendering::ShadowLevels> views = {
			Rendering::Frustum(frame.ViewProjection),
			Rendering::Frustum(frame.LightViewProjection[0]), Rendering::Frustum(frame.LightViewProjection[1]),
			Rendering::Frustum(frame.LightViewProjection[2]), Rendering::Frustum(frame.LightViewProjection[3])
		};

		for (const auto& [id, entity] : scene.Entities)
		{
			if (!entity.Mesh || !entity.Mesh->Visible)
				continue;
			const auto& mesh = *entity.Mesh;
			auto model = Models.find(mesh.Source);
			if (model == Models.end())
				model = Models.emplace(mesh.Source, UploadMesh(LoadModel(Root, mesh.Source))).first;

			auto& uploaded = model->second;
			if (!uploaded.Rig.Nodes.empty() || !mesh.Animation.empty())
				Pose.Evaluate(uploaded.Rig, mesh.Animation, mesh.AnimationTime, mesh.AnimationLoop);
			float palette = 0.0f;
			// Root entities already have world transforms. Avoid a second map lookup for each one.
			auto root = entity.Parent ? scene.WorldMatrix(id) : entity.Transform.Matrix();
			for (auto& part : uploaded.Parts)
			{
				auto transform = part.Node == UINT32_MAX ? root : root * Pose.World[part.Node];
				auto bounds = part.WorldBounds(transform, Pose);
				uint32_t mask = 0;
				const uint32_t limit = part.AlphaBlend ? 1 : viewCount;
				for (uint32_t view = 0; view < limit; ++view)
					if (views[view].Intersects(bounds))
						mask |= 1u << view;
				if ((mask & 1u) == 0)
					++Stats.CulledInstances;
				if (!mask)
					continue;

				if (part.Instances.empty())
					ActiveParts.push_back(&part);
				auto& instance = part.Instances.emplace_back();
				instance.Views = mask;
				auto& surface = instance.Surface;
				surface.Model = transform;
				surface.BaseColor = part.BaseColor * glm::vec4(mesh.Color, 1.0f);
				surface.Properties = part.Properties * glm::vec4(mesh.Metallic, mesh.Roughness, 1.0f, 1.0f);
				if (part.AlphaBlend)
				{
					float depth = (frame.ViewProjection * glm::vec4(bounds.Center, 1)).z;
					if (!std::isfinite(depth))
						throw std::runtime_error("Non-finite transparent mesh depth");
					TransparentInstances.push_back({ &part, uint32_t(part.Instances.size() - 1), depth });
					float winding = glm::determinant(glm::mat3(transform)) < 0 ? -1.0f : 1.0f;
					surface.Properties.w = part.DoubleSided ? 2 * winding : winding;
				}
				if (part.JointCount && palette == 0.0f)
				{
					// Limit the arena to 64 MiB. Float offsets are exact at this capacity.
					if (Joints.size() + Pose.Palette.size() > 1048576)
						throw std::runtime_error("Exceeded one million joint matrices per frame");
					palette = float(Joints.size() + 1);
					Joints.insert(Joints.end(), Pose.Palette.begin(), Pose.Palette.end());
				}
				surface.Emission = glm::vec4(part.Emission + mesh.Emission, part.JointCount ? palette : 0.0f);
			}
		}

		BuildBatches(viewCount);
		SortTransparent();
		ReservePalette(Joints.size());
		const auto bytes = Instances.size() * sizeof(SurfaceData);
		if (bytes && (!InstanceBuffer || InstanceBuffer->getDesc().byteSize < bytes))
			InstanceBuffer = Require(Device->createBuffer(nvrhi::BufferDesc().setIsVertexBuffer(true)
				.setDebugName("Mesh instances").setByteSize(std::bit_ceil(bytes))
				.enableAutomaticStateTracking(State::VertexBuffer)), "instance buffer");
	}

	void SceneRenderer::Data::BuildBatches(uint32_t viewCount)
	{
		Instances.clear();
		for (auto& list : Draws)
			list.clear();

		for (auto* part : ActiveParts)
		{
			if (part->AlphaBlend)
				continue;
			// Camera and shadow passes commonly use exactly the same instance span.
			uint32_t all = UINT32_MAX;
			for (uint32_t view = 0; view < viewCount; ++view)
			{
				uint32_t first = all;
				uint32_t count = uint32_t(part->Instances.size());
				if (all == UINT32_MAX || !std::all_of(part->Instances.begin(), part->Instances.end(),
					[view](const Instance& instance) { return instance.Views & (1u << view); }))
				{
					first = uint32_t(Instances.size());
					for (const auto& instance : part->Instances)
						if (instance.Views & (1u << view))
							Instances.push_back(instance.Surface);
					count = uint32_t(Instances.size()) - first;
					if (count == part->Instances.size())
						all = first;
				}

				if (!count)
					continue;
				Draws[view].push_back({ part, first, count });
				if (view == 0)
				{
					++Stats.DrawCalls;
					Stats.VisibleInstances += count;
					Stats.Triangles += uint64_t(count) * (part->IndexCount / 3);
				}
				else
				{
					++Stats.ShadowDrawCalls;
					Stats.ShadowInstances += count;
				}
			}
		}
	}

	void SceneRenderer::Data::SortTransparent()
	{
		// Clip-space z increases monotonically with view depth. Equal depths keep scene order.
		TransparentDraws.clear();
		std::stable_sort(TransparentInstances.begin(), TransparentInstances.end(),
			[](const auto& a, const auto& b) { return a.Depth > b.Depth; });
		for (const auto& entry : TransparentInstances)
		{
			// Only consecutive instances may share a draw without changing the blend order.
			if (TransparentDraws.empty() || TransparentDraws.back().Part != entry.Part)
			{
				TransparentDraws.push_back({ entry.Part, uint32_t(Instances.size()), 0 });
				++Stats.DrawCalls;
			}
			++TransparentDraws.back().Count;
			Instances.push_back(entry.Part->Instances[entry.Index].Surface);
			++Stats.VisibleInstances;
			Stats.Triangles += entry.Part->IndexCount / 3;
		}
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

	RenderStats SceneRenderer::GetStats() const
	{
		return m_Data->Stats;
	}

	void SceneRenderer::ClearAssetCache()
	{
		m_Data->ActiveParts.clear();
		m_Data->Models.clear();
		if (!m_Data->EnvironmentPath.empty())
			m_Data->LoadEnvironment({});
	}

	void SceneRenderer::Render(const Scene& scene, const ViewCamera& camera, nvrhi::ITexture* output)
	{
		auto& data = *m_Data;
		data.SetOutput(output, scene.Environment);
		data.LoadEnvironment(scene.Environment.HDRI);
		auto frame = Rendering::BuildFrame(scene, camera, data.ReadyWidth, data.ReadyHeight);
		Rendering::BuildLightTiles(frame, data.ReadyWidth, data.ReadyHeight, data.LightMasks);
		data.Stats = {};
		data.Stats.DirectionalLights = frame.Options.x;
		data.Stats.LocalLights = frame.Grid.x;
		data.Stats.BloomLevels = data.BloomLevels;
		data.Collect(scene, frame);

		auto& commands = data.Commands;
		data.Hud.Prepare(data.Device, output, scene.Hud, data.Shaders);
		commands->open();
		commands->writeBuffer(data.Frame, &frame, sizeof(frame));
		if (!data.Joints.empty())
			commands->writeBuffer(data.Palette, data.Joints.data(), data.Joints.size() * sizeof(glm::mat4));
		if (!data.LightMasks.empty())
			commands->writeBuffer(data.LightTiles, data.LightMasks.data(), data.LightMasks.size() * sizeof(uint32_t));
		if (!data.Instances.empty())
			commands->writeBuffer(data.InstanceBuffer, data.Instances.data(), data.Instances.size() * sizeof(SurfaceData));
		if (frame.Options.y)
			nvrhi::utils::ClearDepthStencilAttachment(commands, data.Shadow.Target, 1.0f, 0);
		for (int level = 0; level < frame.Options.y; ++level)
			data.Shadow.Geometry(commands, data.Draws[level + 1], data.InstanceBuffer, data.PaletteBindings, level);
		nvrhi::utils::ClearDepthStencilAttachment(commands, data.Mesh.Target, 1.0f, 0);
		data.Mesh.Geometry(commands, data.Draws[0], data.InstanceBuffer, data.PaletteBindings);
		if (frame.Options.z)
			data.SSAO.Fullscreen(commands);
		data.Lighting.Fullscreen(commands);
		if (!data.TransparentDraws.empty())
			data.Transparent.Geometry(commands, data.TransparentDraws, data.InstanceBuffer,
				data.PaletteBindings, 0, data.Transparent.Bindings);
		data.ApplyBloom(frame.Post.y);
		data.Tonemap.Fullscreen(commands);
		data.Hud.Draw(commands, scene.Hud);
		commands->close();
		data.Device->executeCommandList(commands);
	}
}
