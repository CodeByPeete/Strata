#include "Editor.h"
#include "UI.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <limits>

namespace Strata
{
	namespace
	{
		bool Section(const char* label, const char* icon, ImFont* font, bool* remove = nullptr)
		{
			ImGui::PushID(label);
			float width = ImGui::GetContentRegionAvail().x;
			float top = ImGui::GetCursorPosY() + 4;
			ImGui::SetCursorPosY(top);
			if (ImGui::InvisibleButton("Header", { width - (remove ? 28 : 0), 30 }))
				ImGui::GetStateStorage()->SetBool(ImGui::GetID("Open"), !ImGui::GetStateStorage()->GetBool(ImGui::GetID("Open"), true));
			bool open = ImGui::GetStateStorage()->GetBool(ImGui::GetID("Open"), true);
			bool hovered = ImGui::IsItemHovered();
			auto* draw = ImGui::GetWindowDrawList();
			ImVec2 p = ImGui::GetItemRectMin();
			draw->AddLine(p, { p.x + width, p.y }, UI::Border);
			draw->AddText({ p.x, p.y + 8 }, hovered ? UI::Accent : UI::Muted, open ? Icons::CaretDown : Icons::CaretRight);
			draw->AddText({ p.x + 23, p.y + 8 }, UI::Muted, icon);
			draw->AddText(font, font->FontSize, { p.x + 48, p.y + 8 }, UI::Text, label);
			if (remove)
			{
				ImGui::SetCursorPos({ width - 25, top + 2 });
				*remove = UI::Button(Icons::X, "Remove component", false, { 25, 26 });
			}
			ImGui::SetCursorPos({ 0, top + 35 });
			ImGui::PopID();
			return open;
		}

		void Field(const char* label)
		{
			ImGui::AlignTextToFramePadding();
			UI::Label(label, UI::Muted);
			ImGui::SameLine(83);
			ImGui::SetNextItemWidth(-1);
		}

		bool Vector(const char* label, glm::vec3& value, float speed = 0.02f, bool positive = false)
		{
			Field(label);
			ImGui::PushID(label);
			const ImU32 colors[] = { UI::Red, UI::Green, UI::Blue };
			const char* axes[] = { "X", "Y", "Z" };
			float width = (ImGui::GetContentRegionAvail().x - 9) / 3;
			float x = ImGui::GetCursorPosX();
			bool edited = false;
			for (int axis = 0; axis < 3; ++axis)
			{
				ImGui::PushID(axis);
				if (axis) ImGui::SameLine(x + axis * (width + 4));
				auto p = ImGui::GetCursorScreenPos();
				ImGui::GetWindowDrawList()->AddRectFilled(p, { p.x + width, p.y + ImGui::GetFrameHeight() }, UI::Field, 5);
				ImGui::GetWindowDrawList()->AddText({ p.x + 5, p.y + 5 }, colors[axis], axes[axis]);
				ImGui::SetCursorPosX(x + axis * (width + 4) + 15);
				ImGui::SetNextItemWidth(width - 15);
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 1, 5 });
				if (ImGui::DragFloat("##Value", &value[axis], speed, positive ? 0.001f : 0.0f,
					positive ? std::numeric_limits<float>::max() : 0.0f, width < 66 ? "%.1f" : "%.2f",
					ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat))
					edited = true;
				UI::Tooltip("Drag to adjust or Ctrl+click to type");
				ImGui::PopStyleVar();
				ImGui::PopID();
			}
			ImGui::PopID();
			return edited;
		}

		bool Scalar(const char* label, float& value, float min = 0, float max = 1)
		{
			Field(label);
			ImGui::PushID(label);
			float width = std::max(40.0f, ImGui::GetContentRegionAvail().x - 69);
			ImGui::SetNextItemWidth(width);
			ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f);
			bool edited = ImGui::SliderFloat("##Slider", &value, min, max, "%.2f", ImGuiSliderFlags_NoInput);
			ImGui::PopStyleVar();
			auto* draw = ImGui::GetWindowDrawList();
			auto p = ImGui::GetItemRectMin();
			float normalized = std::clamp((value - min) / (max - min), 0.0f, 1.0f);
			float center = p.y + ImGui::GetFrameHeight() * 0.5f;
			float thumb = p.x + 7 + normalized * (width - 14);
			draw->AddRectFilled({ p.x, center - 2 }, { p.x + width, center + 2 }, UI::Border, 2);
			draw->AddRectFilled({ p.x, center - 2 }, { thumb, center + 2 }, UI::Accent, 2);
			draw->AddCircleFilled({ thumb, center }, 5.5f, ImGui::IsItemHovered() ? UI::Text : UI::Accent);
			ImGui::SameLine(0, 8);
			ImGui::SetNextItemWidth(-1);
			edited |= ImGui::DragFloat("##Numeric", &value, (max - min) * 0.005f, min, max, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::PopID();
			return edited;
		}

		bool Color(const char* label, glm::vec3& value, bool hdr = false)
		{
			Field(label);
			ImGui::PushID(label);
			ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float;
			if (hdr)
				flags |= ImGuiColorEditFlags_HDR;
			bool edited = ImGui::ColorEdit3("##Value", glm::value_ptr(value), flags);
			if (edited)
				value = glm::max(value, glm::vec3(0));
			ImGui::PopID();
			return edited;
		}

		bool Check(const char* label, bool& value)
		{
			Field(label);
			ImGui::PushID(label);
			bool edited = ImGui::Checkbox("##Value", &value);
			ImGui::PopID();
			return edited;
		}
	}

	bool Editor::SourceField(const char* label, std::string& value, AssetType type)
	{
		bool edited = false;
		Field(label);
		ImGui::PushID(label);
		std::string name = value.empty() ? "None" : std::filesystem::path(value).filename().string();
		if (ImGui::BeginCombo("##Asset", name.c_str()))
		{
			if (type == AssetType::Environment && ImGui::Selectable("None", value.empty()))
			{
				value.clear();
				edited = true;
			}
			for (auto& asset : m_Assets)
			{
				if (asset.Type == type && ImGui::Selectable(asset.Source.c_str(), asset.Source == value) && ValidateAsset(type, asset.Source))
				{
					value = asset.Source;
					edited = true;
				}
			}
			ImGui::EndCombo();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (auto* payload = ImGui::AcceptDragDropPayload("STRATA_ASSET"))
			{
				size_t index = *static_cast<const size_t*>(payload->Data);
				if (index < m_Assets.size() && m_Assets[index].Type == type && ValidateAsset(type, m_Assets[index].Source))
				{
					value = m_Assets[index].Source;
					edited = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		UI::Tooltip(value.c_str());
		ImGui::PopID();
		return edited;
	}

	void Editor::DrawEnvironment(Scene& scene)
	{
		auto settings = scene.Environment;
		auto name = scene.Name;
		Field("Scene");
		bool edited = ImGui::InputText("##SceneName", &name);
		if (Section("Environment", Icons::Mountains, m_Bold))
		{
			edited |= SourceField("HDRI", settings.HDRI, AssetType::Environment);
			edited |= Scalar("Intensity", settings.Intensity, 0, 10);
			edited |= Scalar("Exposure", settings.Exposure, 0.01f, 5);
			edited |= Color("Backdrop", settings.Background);
			edited |= Check("Sky", settings.Sky);
			if (!settings.Sky)
				edited |= Check("Gradient", settings.Gradient);
			edited |= Check("Shadows", settings.Shadows);
			edited |= Check("SSAO", settings.SSAO);
		}
		if (edited)
		{
			BeginEdit(scene, ImGui::IsAnyItemActive());
			scene.Name = std::move(name);
			scene.Environment = std::move(settings);
		}
	}

	void Editor::DrawInspector(Scene& scene)
	{
		float width = ImGui::GetWindowWidth();
		auto* selected = scene.Find(m_Selection);
		UI::Heading(Icons::SlidersHorizontal, "Inspector", m_Bold);
		ImGui::SetCursorPos({ width - 74, 6 });
		ImGui::BeginDisabled(!selected);
		if (UI::Button(Icons::Cube, "Selected entity", !m_ShowEnvironment && selected))
			m_ShowEnvironment = false;
		ImGui::EndDisabled();
		ImGui::SameLine(0, 3);
		if (UI::Button(Icons::Globe, "Scene environment", m_ShowEnvironment || !selected))
			m_ShowEnvironment = true;
		ImGui::SetCursorPos({ 12, 53 });
		ImGui::BeginChild("Components", { width - 22, -1 });
		if (m_ShowEnvironment || !selected)
		{
			DrawEnvironment(scene);
			ImGui::Dummy({ 1, 1 });
			ImGui::EndChild();
			return;
		}

		Entity entity = *selected;
		ImGui::PushID(static_cast<int>(entity.ID));
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 37);
		ImGui::PushFont(m_Bold);
		bool edited = ImGui::InputText("##Name", &entity.Name);
		ImGui::PopFont();
		ImGui::SameLine();
		if (UI::Button(Icons::Package, "Save as prefab"))
			SavePrefab(scene);

		if (Section("Transform", Icons::ArrowsOutCardinal, m_Bold))
		{
			edited |= Vector("Position", entity.Transform.Position);
			edited |= Vector("Rotation", entity.Transform.Rotation, 0.5f);
			edited |= Vector("Scale", entity.Transform.Scale, 0.01f, true);
		}

		auto component = [&](const char* title, const char* icon, auto& data, auto controls)
		{
			if (!data)
				return;
			ImGui::PushID(title);
			bool remove = false;
			if (Section(title, icon, m_Bold, &remove))
				controls(*data);
			if (remove)
			{
				data.reset();
				edited = true;
			}
			ImGui::PopID();
		};
		component("Mesh", Icons::Cube, entity.Mesh, [&](MeshComponent& mesh)
		{
			if (SourceField("Source", mesh.Source, AssetType::Mesh))
			{
				mesh.SetSource(mesh.Source);
				edited = true;
			}
			edited |= Check("Visible", mesh.Visible);
		});
		if (entity.Mesh && Section("Material", Icons::Palette, m_Bold))
		{
			auto& mesh = *entity.Mesh;
			edited |= Color("Base color", mesh.Color);
			edited |= Scalar("Metallic", mesh.Metallic);
			edited |= Scalar("Roughness", mesh.Roughness);
			edited |= Color("Emission", mesh.Emission, true);
		}
		component("Rigid body", Icons::Atom, entity.RigidBody, [&](RigidBodyComponent& body)
		{
			edited |= Check("Dynamic", body.Dynamic);
			Field("Collider");
			int shape = body.Sphere ? 1 : 0;
			if (ImGui::Combo("##Shape", &shape, "Box\0Sphere\0"))
			{
				body.Sphere = shape == 1;
				edited = true;
			}
			Field("Mass");
			edited |= ImGui::DragFloat("##Mass", &body.Mass, 0.05f, 0.001f, 1e6f, "%.2f kg", ImGuiSliderFlags_AlwaysClamp);
			edited |= Scalar("Friction", body.Friction, 0, 2);
			edited |= Scalar("Bounce", body.Restitution);
			edited |= Vector("Velocity", body.Velocity);
		});
		component("Camera", Icons::VideoCamera, entity.Camera, [&](CameraComponent& camera)
		{
			edited |= Check("Primary", camera.Primary);
			edited |= Vector("Target", camera.Target);
			edited |= Scalar("FOV", camera.FOV, 1, 178);
			if (UI::Action(Icons::Camera, "Match editor view", false, -1))
			{
				camera.Target = Camera.Target;
				camera.FOV = Camera.FOV;
				entity.Transform.Position = Camera.Position;
				edited = true;
			}
		});
		component("Directional light", Icons::Sun, entity.Light, [&](LightComponent& light)
		{
			edited |= Color("Color", light.Color);
			edited |= Scalar("Intensity", light.Intensity, 0, 24);
			edited |= Vector("Direction", light.Direction);
		});
		component("Lua script", Icons::FileCode, entity.Script, [&](ScriptComponent& script)
		{
			edited |= SourceField("Source", script.Source, AssetType::Script);
		});
		component("Audio source", Icons::SpeakerHigh, entity.Audio, [&](AudioComponent& audio)
		{
			edited |= SourceField("Source", audio.Source, AssetType::Audio);
			edited |= Scalar("Volume", audio.Volume);
			edited |= Check("Loop", audio.Loop);
			edited |= Check("Auto play", audio.PlayOnStart);
		});

		ImGui::Dummy({ 1, 2 });
		if (UI::Action(Icons::Plus, "Add component", false, -1))
			ImGui::OpenPopup("Component list");
		if (ImGui::BeginPopup("Component list"))
		{
			if (ImGui::MenuItem("Mesh", nullptr, false, !entity.Mesh)) entity.Mesh.emplace();
			if (ImGui::MenuItem("Rigid body", nullptr, false, !entity.RigidBody)) entity.RigidBody.emplace();
			if (ImGui::MenuItem("Camera", nullptr, false, !entity.Camera))
				entity.Camera = { entity.Transform.Position + glm::vec3(0, 0, -1), Camera.FOV, false };
			if (ImGui::MenuItem("Directional light", nullptr, false, !entity.Light)) entity.Light.emplace();
			auto source = [&](const char* title, AssetType type, bool enabled)
			{
				if (ImGui::BeginMenu(title, enabled))
				{
					bool found = false;
					for (auto& asset : m_Assets)
					{
						if (asset.Type != type) continue;
						found = true;
						if (ImGui::MenuItem(asset.Source.c_str()) && ValidateAsset(type, asset.Source))
						{
							if (type == AssetType::Script) entity.Script = { asset.Source };
							else entity.Audio = { asset.Source };
						}
					}
					if (!found) ImGui::TextDisabled("No compatible files in the project");
					ImGui::EndMenu();
				}
			};
			source("Lua script", AssetType::Script, !entity.Script);
			source("Audio source", AssetType::Audio, !entity.Audio);
			edited |= entity.Mesh.has_value() != selected->Mesh.has_value() ||
				entity.RigidBody.has_value() != selected->RigidBody.has_value() ||
				entity.Camera.has_value() != selected->Camera.has_value() ||
				entity.Light.has_value() != selected->Light.has_value() ||
				entity.Script.has_value() != selected->Script.has_value() ||
				entity.Audio.has_value() != selected->Audio.has_value();
			ImGui::EndPopup();
		}
		if (edited)
		{
			BeginEdit(scene, ImGui::IsAnyItemActive());
			if (entity.Camera && entity.Camera->Primary)
				for (auto& [id, other] : scene.Entities)
					if (other.Camera) other.Camera->Primary = false;
			*selected = std::move(entity);
		}
		ImGui::PopID();
		ImGui::EndChild();
	}
}
