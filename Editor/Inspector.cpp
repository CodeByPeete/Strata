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

		bool AddProperty(ScriptProperties& properties, std::string& name)
		{
			if (properties.size() == ScriptComponent::MaxProperties)
				return false;
			if (UI::Action(Icons::Plus, "Add script property", false, -1))
			{
				name.clear();
				ImGui::OpenPopup("New property");
			}
			if (!ImGui::BeginPopup("New property"))
				return false;

			ImGui::SetNextItemWidth(204);
			ImGui::InputTextWithHint("##Name", "Property name", &name);
			bool valid = ScriptComponent::ValidKey(name);
			if (!valid)
				ImGui::TextDisabled("Use a Lua identifier, up to 64 bytes");
			else if (properties.contains(name))
				ImGui::TextDisabled("Name already in use");
			ImGui::BeginDisabled(!valid || properties.contains(name));
			auto add = [&](const char* label, ScriptProperty value)
			{
				if (!ImGui::MenuItem(label))
					return false;
				properties.emplace(name, std::move(value));
				return true;
			};
			bool edited = add("Number", 0.0);
			edited |= add("Boolean", false);
			edited |= add("Text", std::string{});
			ImGui::EndDisabled();
			ImGui::EndPopup();
			return edited;
		}

		bool EditProperties(ScriptProperties& properties, std::string& name)
		{
			bool edited = false;
			ImGui::PushID("Properties");
			for (auto it = properties.begin(); it != properties.end();)
			{
				auto& [key, property] = *it;
				ImGui::PushID(key.c_str());
				ImGui::AlignTextToFramePadding();
				UI::Truncate(key, UI::Muted, 77);
				UI::Tooltip(key.c_str());
				ImGui::SameLine(83);
				float width = std::max(32.0f, ImGui::GetContentRegionAvail().x - 34);
				ImGui::SetNextItemWidth(width);
				if (auto* value = std::get_if<double>(&property))
					edited |= ImGui::InputDouble("##Value", value, 0, 0, "%.9g");
				else if (auto* pressed = std::get_if<bool>(&property))
					edited |= ImGui::Checkbox("##Value", pressed);
				else
					edited |= ImGui::InputText("##Value", &std::get<std::string>(property));
				ImGui::SameLine(88 + width);
				if (UI::Button(Icons::X, "Remove property", false, { 24, 24 }))
				{
					it = properties.erase(it);
					edited = true;
				}
				else
					++it;
				ImGui::PopID();
			}
			edited |= AddProperty(properties, name);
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
			if (settings.Shadows)
			{
				edited |= Check("Cascades", settings.Cascades);
				edited |= Scalar("Softness", settings.ShadowSoftness, 0, 0.1f);
			}
			edited |= Check("SSAO", settings.SSAO);
			edited |= Scalar("Bloom", settings.Bloom, 0, 2);
			if (settings.Bloom > 0)
				edited |= Scalar("Threshold", settings.BloomThreshold, 0, 8);
			edited |= Scalar("Fog", settings.FogDensity, 0, 0.5f);
			if (settings.FogDensity > 0)
				edited |= Color("Fog color", settings.FogColor, true);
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
		if (UI::Button(Icons::Package, "Save entity and children as prefab"))
			SavePrefab(scene);

		if (auto* parent = scene.Find(entity.Parent))
		{
			Field("Parent");
			UI::Truncate(parent->Name, UI::Accent, ImGui::GetContentRegionAvail().x);
			UI::Tooltip("Position, rotation, scale, camera target and light direction are relative to this parent");
		}
		if (Section(entity.Parent ? "Local transform" : "Transform", Icons::ArrowsOutCardinal, m_Bold))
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
			if (!m_PickingModels.contains(mesh.Source))
				ValidateAsset(AssetType::Mesh, mesh.Source);
			if (auto model = m_PickingModels.find(mesh.Source); model != m_PickingModels.end())
			{
				const auto& clips = model->second.Rig.Clips;
				if (clips.empty() && mesh.Animation.empty())
					return;
				Field("Clip");
				if (ImGui::BeginCombo("##Clip", mesh.Animation.empty() ? "Rest pose" : mesh.Animation.c_str()))
				{
					auto choose = [&](const std::string& name)
					{
						if (ImGui::Selectable(name.empty() ? "Rest pose" : name.c_str(), mesh.Animation == name))
						{
							mesh.Animation = name;
							mesh.AnimationTime = 0;
							edited = true;
						}
					};
					choose({});
					for (const auto& clip : clips)
						choose(clip.Name);
					ImGui::EndCombo();
				}
				for (const auto& clip : clips)
				{
					if (clip.Name != mesh.Animation)
						continue;
					if (clip.Duration > 0)
					{
						float time = float(std::clamp(mesh.AnimationTime, 0.0, double(clip.Duration)));
						if (Scalar("Time (s)", time, 0, clip.Duration))
						{
							mesh.AnimationTime = time;
							edited = true;
						}
					}
					edited |= Scalar("Speed", mesh.AnimationSpeed, -4, 4);
					edited |= Check("Loop", mesh.AnimationLoop);
				}
			}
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
			edited |= Check("Trigger", body.Trigger);
			if (body.Dynamic)
			{
				edited |= Check("Gravity", body.Gravity);
				if (Check("Lock spin", body.LockRotation))
				{
					body.AngularVelocity = glm::vec3(0);
					edited = true;
				}
			}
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
			if (body.Dynamic && !body.LockRotation)
				edited |= Vector("Spin rad/s", body.AngularVelocity);
		});
		component("Camera", Icons::VideoCamera, entity.Camera, [&](CameraComponent& camera)
		{
			edited |= Check("Primary", camera.Primary);
			edited |= Vector(entity.Parent ? "Local aim" : "Target", camera.Target);
			edited |= Scalar("FOV", camera.FOV, 1, 178);
			edited |= Scalar("Min aspect", camera.MinAspect, 0, 8);
			UI::Tooltip("Keep this width / height ratio in view on narrower displays. Zero disables.");
			if (UI::Action(Icons::Camera, "Match editor view", false, -1))
			{
				const auto inverse = glm::inverse(scene.WorldMatrix(entity.Parent));
				camera.Target = inverse * glm::vec4(Camera.Target, 1);
				camera.FOV = Camera.FOV;
				camera.MinAspect = Camera.MinAspect;
				entity.Transform.Position = inverse * glm::vec4(Camera.Position, 1);
				edited = true;
			}
		});
		component("Light", Icons::Sun, entity.Light, [&](LightComponent& light)
		{
			Field("Type");
			if (ImGui::BeginCombo("##LightType", LightTypeName(light.Type)))
			{
				for (auto type : { LightType::Directional, LightType::Point, LightType::Spot })
				{
					if (ImGui::Selectable(LightTypeName(type), light.Type == type))
					{
						light.Type = type;
						edited = true;
					}
				}
				ImGui::EndCombo();
			}
			edited |= Color("Color", light.Color);
			edited |= Scalar("Intensity", light.Intensity, 0, light.Type == LightType::Directional ? 24 : 200);
			if (light.Type != LightType::Point)
				edited |= Vector(entity.Parent ? "Local dir." : "Direction", light.Direction);
			if (light.Type != LightType::Directional)
				edited |= Scalar("Range", light.Range, 0.01f, 100);
			if (light.Type == LightType::Spot)
			{
				if (Scalar("Inner", light.InnerAngle, 0, 89))
				{
					light.OuterAngle = std::max(light.InnerAngle + 0.1f, light.OuterAngle);
					edited = true;
				}
				if (Scalar("Outer", light.OuterAngle, 0.1f, 89.9f))
				{
					light.InnerAngle = std::min(light.InnerAngle, light.OuterAngle - 0.1f);
					edited = true;
				}
			}
		});
		component("Lua script", Icons::FileCode, entity.Script, [&](ScriptComponent& script)
		{
			auto previous = script.Source;
			edited |= SourceField("Source", script.Source, AssetType::Script);
			if (script.Source != previous)
				script.Properties.clear();
			edited |= EditProperties(script.Properties, m_PropertyName);
		});
		component("Audio source", Icons::SpeakerHigh, entity.Audio, [&](AudioComponent& audio)
		{
			edited |= SourceField("Source", audio.Source, AssetType::Audio);
			edited |= Scalar("Volume", audio.Volume);
			edited |= Check("Loop", audio.Loop);
			edited |= Check("Auto play", audio.PlayOnStart);
			edited |= Check("Spatial", audio.Spatial);
			if (audio.Spatial)
			{
				Field("Near (m)");
				edited |= ImGui::DragFloat("##Near", &audio.MinDistance, 0.05f, 0.001f, audio.MaxDistance - 0.001f,
					"%.3f", ImGuiSliderFlags_AlwaysClamp);
				Field("Far (m)");
				edited |= ImGui::DragFloat("##Far", &audio.MaxDistance, 0.1f, audio.MinDistance + 0.001f, 1e6f,
					"%.3f", ImGuiSliderFlags_AlwaysClamp);
			}
		});

		ImGui::Dummy({ 1, 2 });
		if (UI::Action(Icons::Plus, "Add component", false, -1))
			ImGui::OpenPopup("Component list");
		if (ImGui::BeginPopup("Component list"))
		{
			if (ImGui::MenuItem("Mesh", nullptr, false, !entity.Mesh)) entity.Mesh.emplace();
			if (ImGui::MenuItem("Rigid body", nullptr, false, !entity.RigidBody && entity.Parent == 0))
				entity.RigidBody.emplace();
			if (entity.Parent && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("Detach to scene before adding a rigid body");
			if (ImGui::MenuItem("Camera", nullptr, false, !entity.Camera))
				entity.Camera = { entity.Transform.Position + glm::vec3(0, 0, -1), Camera.FOV, false };
			if (ImGui::MenuItem("Light", nullptr, false, !entity.Light)) entity.Light.emplace();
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
