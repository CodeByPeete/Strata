#include "Renderer/HudRenderer.h"
#include "Scene/Hud.h"

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace Strata
{
	namespace
	{
		using namespace nvrhi;
		using Path = std::filesystem::path;
		constexpr int AtlasSize = 1024;
		constexpr float FontSize = 60.0f;

		struct HudVertex
		{
			glm::vec2 Position, Coord;
			glm::vec3 Shape;
			glm::vec4 Color;
		};

		std::vector<unsigned char> Load(const Path& path)
		{
			std::ifstream stream(path, std::ios::binary | std::ios::ate);
			std::streamoff length = stream.tellg();
			if (length <= 0 || length > 16 * 1024 * 1024)
				throw std::runtime_error("Missing or invalid HUD resource " + path.string());
			std::vector<unsigned char> bytes(static_cast<size_t>(length));
			if (!stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length))
				throw std::runtime_error("Cannot read HUD resource " + path.string());
			return bytes;
		}

		ShaderHandle Shader(IDevice* device, const Path& file, ShaderType type)
		{
			auto bytes = Load(file);
			if (bytes.size() < 20 || bytes.size() % 4)
				throw std::runtime_error("Invalid HUD shader " + file.string());
			auto shader = device->createShader(ShaderDesc().setShaderType(type), bytes.data(), bytes.size());
			if (!shader)
				throw std::runtime_error("Cannot create HUD shader " + file.string());
			return shader;
		}

		// Consume a Latin-1 code point encoded as UTF-8. Collapse longer sequences
		// to one fallback glyph rather than indexing the atlas with raw bytes.
		unsigned int NextGlyph(std::string_view& text)
		{
			auto byte = static_cast<unsigned char>(text.front());
			text.remove_prefix(1);
			if (byte >= 32 && byte < 127)
				return byte;
			if ((byte == 0xc2 || byte == 0xc3) && !text.empty() && (text.front() & 0xc0) == 0x80)
			{
				unsigned int code = ((byte & 3) << 6) | (text.front() & 63);
				text.remove_prefix(1);
				if (code >= 160)
					return code;
			}
			else if (byte >= 0xc0)
			{
				while (!text.empty() && (text.front() & 0xc0) == 0x80)
					text.remove_prefix(1);
			}
			return '?';
		}

		struct Batch
		{
			std::vector<HudVertex> Vertices;
			glm::vec2 ClipScale;
			float Pixel;

			void Quad(glm::vec2 center, glm::vec2 axis, glm::vec2 extent, glm::vec2 uv0, glm::vec2 uv1,
				glm::vec3 shape, glm::vec4 color)
			{
				const glm::vec2 right = extent.x * axis;
				const glm::vec2 down = extent.y * glm::vec2(-axis.y, axis.x);
				const glm::vec2 origin(HudCanvas::Width * 0.5f, HudCanvas::Height * 0.5f);
				auto add = [&](glm::vec2 p, glm::vec2 uv)
				{
					Vertices.push_back({ (p - origin) * ClipScale, uv, shape, color });
				};
				add(center - right - down, uv0);
				add(center + right - down, { uv1.x, uv0.y });
				add(center + right + down, uv1);
				add(center - right - down, uv0);
				add(center + right + down, uv1);
				add(center - right + down, { uv0.x, uv1.y });
			}

			void Shape(const HudCommand& command)
			{
				glm::vec2 half = command.Size * 0.5f;
				glm::vec2 axis(1, 0), center = command.Position + half;
				float radius = command.Radius;
				if (command.Shape == HudShape::Circle)
				{
					center = command.Position;
					half = glm::vec2(radius);
				}
				else if (command.Shape == HudShape::Line)
				{
					auto delta = command.Size - command.Position;
					float length = glm::length(delta);
					if (length > 0)
						axis = delta / length;
					radius *= 0.5f;
					half = { length * 0.5f + radius, radius };
					center = command.Position + delta * 0.5f;
				}
				if (half.x <= 0 || half.y <= 0)
					return;
				const auto padded = half + Pixel;
				Quad(center, axis, padded, -padded, padded, { half, std::min({ radius, half.x, half.y }) }, command.Color);
			}
		};
	}

	struct HudRenderer::Data
	{
		std::array<stbtt_bakedchar, 224> Glyphs{};
		float Baseline = 0;
		Batch Geometry;
		TextureHandle Atlas;
		BindingLayoutHandle Layout;
		BindingSetHandle Bindings;
		GraphicsPipelineHandle Pipeline;
		FramebufferHandle Target;
		BufferHandle Buffer;

		void Bake(IDevice* device, const Path& directory);
		void Initialize(IDevice* device, const Path& directory);
		void Text(const HudCommand& command);
	};

	void HudRenderer::Data::Bake(IDevice* device, const Path& directory)
	{
		auto font = Load(directory.parent_path() / "Fonts/Inter-SemiBold.ttf");
		stbtt_fontinfo info{};
		std::vector<unsigned char> pixels(AtlasSize * AtlasSize);
		if (!stbtt_InitFont(&info, font.data(), 0) ||
			stbtt_BakeFontBitmap(font.data(), 0, FontSize, pixels.data(), AtlasSize, AtlasSize, 32,
				static_cast<int>(Glyphs.size()), Glyphs.data()) <= 0)
			throw std::runtime_error("Unable to bake HUD font atlas");
		int ascent;
		stbtt_GetFontVMetrics(&info, &ascent, nullptr, nullptr);
		Baseline = ascent * stbtt_ScaleForPixelHeight(&info, FontSize);

		Atlas = device->createTexture(TextureDesc().setFormat(Format::R8_UNORM).setWidth(AtlasSize)
			.setHeight(AtlasSize).enableAutomaticStateTracking(ResourceStates::ShaderResource).setDebugName("HUD atlas"));
		auto sampler = device->createSampler(SamplerDesc());
		auto upload = device->createCommandList();
		if (!Atlas || !sampler || !upload)
			throw std::runtime_error("Cannot allocate HUD atlas");
		upload->open();
		upload->writeTexture(Atlas, 0, 0, pixels.data(), AtlasSize);
		upload->close();
		device->executeCommandList(upload);
		auto bindings = BindingSetDesc().addItem(BindingSetItem::Texture_SRV(0, Atlas))
			.addItem(BindingSetItem::Sampler(0, sampler));
		if (!utils::CreateBindingSetAndLayout(device, ShaderType::Pixel, 0, bindings, Layout, Bindings))
			throw std::runtime_error("Cannot bind HUD atlas");
	}

	void HudRenderer::Data::Initialize(IDevice* device, const Path& directory)
	{
		auto vs = Shader(device, directory / "Hud.vert.spv", ShaderType::Vertex);
		auto ps = Shader(device, directory / "Hud.frag.spv", ShaderType::Pixel);
		Bake(device, directory);
		auto attribute = [](const char* name, Format format, uint32_t offset)
		{
			return VertexAttributeDesc().setName(name).setFormat(format).setOffset(offset).setElementStride(sizeof(HudVertex));
		};
		VertexAttributeDesc attributes[] = {
			attribute("POSITION", Format::RG32_FLOAT, offsetof(HudVertex, Position)),
			attribute("TEXCOORD", Format::RG32_FLOAT, offsetof(HudVertex, Coord)),
			attribute("SHAPE", Format::RGB32_FLOAT, offsetof(HudVertex, Shape)),
			attribute("COLOR", Format::RGBA32_FLOAT, offsetof(HudVertex, Color))
		};
		auto input = device->createInputLayout(attributes, std::size(attributes));
		if (!input)
			throw std::runtime_error("Cannot create HUD vertex layout");
		auto desc = GraphicsPipelineDesc().setVertexShader(vs).setPixelShader(ps).setInputLayout(input).addBindingLayout(Layout);
		desc.renderState.rasterState.setCullNone();
		desc.renderState.depthStencilState.disableDepthTest().disableDepthWrite();
		desc.renderState.blendState.targets[0].enableBlend().setSrcBlend(BlendFactor::SrcAlpha)
			.setDestBlend(BlendFactor::InvSrcAlpha).setSrcBlendAlpha(BlendFactor::One).setDestBlendAlpha(BlendFactor::InvSrcAlpha);
		Pipeline = device->createGraphicsPipeline(desc, Target->getFramebufferInfo());
		if (!Pipeline)
			throw std::runtime_error("Cannot create HUD pipeline");
	}

	void HudRenderer::Data::Text(const HudCommand& command)
	{
		float scale = command.Radius / FontSize;
		float y = command.Position.y + Baseline * scale;
		std::string_view remaining = command.Text;
		while (!remaining.empty())
		{
			auto line = remaining.substr(0, remaining.find('\n'));
			remaining.remove_prefix(std::min(line.size() + 1, remaining.size()));
			float x = command.Position.x;
			if (command.Align != TextAlign::Left)
			{
				auto measure = line;
				float width = 0;
				while (!measure.empty())
					width += Glyphs[NextGlyph(measure) - 32].xadvance;
				x -= width * scale * (command.Align == TextAlign::Right ? 1.0f : 0.5f);
			}
			while (!line.empty())
			{
				auto& glyph = Glyphs[NextGlyph(line) - 32];
				glm::vec2 a(glyph.x0, glyph.y0), b(glyph.x1, glyph.y1);
				glm::vec2 half = (b - a) * (scale * 0.5f);
				if (half.x > 0 && half.y > 0)
				{
					auto center = glm::vec2(x, y) + glm::vec2(glyph.xoff, glyph.yoff) * scale + half;
					Geometry.Quad(center, { 1, 0 }, half, a / float(AtlasSize), b / float(AtlasSize), { 0, 0, -1 }, command.Color);
				}
				x += glyph.xadvance * scale;
			}
			y += command.Radius * 1.15f;
		}
	}

	HudRenderer::HudRenderer() = default;
	HudRenderer::~HudRenderer() = default;

	void HudRenderer::Prepare(IDevice* device, ITexture* output, const HudCanvas& canvas, const Path& shaderDirectory)
	{
		if (canvas.Commands.empty())
		{
			if (m_Data)
				m_Data->Target = nullptr;
			return;
		}
		if (!m_Data)
			m_Data = std::make_unique<Data>();
		auto& data = *m_Data;
		if (!data.Target || data.Target->getDesc().colorAttachments[0].texture != output)
		{
			data.Target = device->createFramebuffer(FramebufferDesc().addColorAttachment(output));
			if (!data.Target)
				throw std::runtime_error("Cannot create HUD framebuffer");
		}
		if (!data.Pipeline)
			data.Initialize(device, shaderDirectory);
		auto& batch = data.Geometry;
		auto& desc = output->getDesc();
		float scale = std::min(desc.width / HudCanvas::Width, desc.height / HudCanvas::Height);
		batch.ClipScale = { 2 * scale / desc.width, -2 * scale / desc.height };
		batch.Pixel = 1.0f / scale;
		batch.Vertices.clear();
		for (auto& command : canvas.Commands)
		{
			if (command.Shape == HudShape::Text)
				data.Text(command);
			else
				batch.Shape(command);
		}
		size_t bytes = batch.Vertices.size() * sizeof(HudVertex);
		if (bytes && (!data.Buffer || data.Buffer->getDesc().byteSize < bytes))
		{
			data.Buffer = device->createBuffer(BufferDesc().setDebugName("HUD vertices").setIsVertexBuffer(true)
				.setByteSize(std::bit_ceil(bytes)).enableAutomaticStateTracking(ResourceStates::VertexBuffer));
			if (!data.Buffer)
				throw std::runtime_error("Cannot allocate HUD vertices");
		}
	}

	void HudRenderer::Draw(ICommandList* commands, const HudCanvas& canvas)
	{
		if (canvas.Commands.empty() || m_Data->Geometry.Vertices.empty())
			return;
		auto& data = *m_Data;
		const auto& vertices = data.Geometry.Vertices;
		commands->writeBuffer(data.Buffer, vertices.data(), vertices.size() * sizeof(HudVertex));
		auto state = GraphicsState().setFramebuffer(data.Target).setPipeline(data.Pipeline)
			.addBindingSet(data.Bindings).addVertexBuffer({ data.Buffer, 0, 0 })
			.setViewport(ViewportState().addViewportAndScissorRect(data.Target->getFramebufferInfo().getViewport()));
		commands->setGraphicsState(state);
		commands->draw(DrawArguments().setVertexCount(static_cast<uint32_t>(vertices.size())));
	}
}
