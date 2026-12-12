#include "Editor.h"
#include "UI.h"

#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Strata
{
	namespace
	{
		bool Intersect(const Primitive& primitive, glm::vec3 origin, glm::vec3 ray, float& closest)
		{
			// Keep the transformed ray unnormalized so distances remain comparable across scales.
			bool hit = false;
			const auto& vertices = primitive.Vertices;
			const auto& indices = primitive.Indices;
			for (size_t i = 0; i + 2 < indices.size(); i += 3)
			{
				auto a = vertices[indices[i]].Position;
				auto e1 = vertices[indices[i + 1]].Position - a;
				auto e2 = vertices[indices[i + 2]].Position - a;
				auto h = glm::cross(ray, e2);
				float determinant = glm::dot(e1, h);
				if (std::abs(determinant) < 1e-10f)
					continue;
				auto s = origin - a;
				float u = glm::dot(s, h) / determinant;
				if (u < 0 || u > 1)
					continue;
				auto q = glm::cross(s, e1);
				float v = glm::dot(ray, q) / determinant;
				if (v < 0 || u + v > 1)
					continue;
				float distance = glm::dot(e2, q) / determinant;
				if (distance >= 0 && distance < closest)
				{
					closest = distance;
					hit = true;
				}
			}
			return hit;
		}

		void Compass(const glm::mat4& view, ImVec2 origin)
		{
			auto* draw = ImGui::GetWindowDrawList();
			const ImU32 colors[] = { UI::Red, UI::Green, UI::Blue };
			const char* labels[] = { "X", "Y", "Z" };
			int axes[] = { 0, 1, 2 };
			std::sort(std::begin(axes), std::end(axes), [&](int a, int b) { return view[a].z < view[b].z; });
			for (int axis : axes)
			{
				ImVec2 tip{ origin.x + 30 * view[axis].x, origin.y - 30 * view[axis].y };
				draw->AddLine(origin, tip, colors[axis], 2.0f);
				draw->AddCircleFilled(tip, 9.0f, colors[axis]);
				draw->AddText({ tip.x - ImGui::CalcTextSize(labels[axis]).x / 2, tip.y - 9 }, UI::Base, labels[axis]);
			}
		}
	}

	EntityID Editor::Pick(const Scene& scene, const glm::vec2& ndc, float aspect)
	{
		const auto inverse = glm::inverse(Camera.Projection(aspect) * Camera.View());
		auto start = inverse * glm::vec4(ndc, 0, 1);
		auto end = inverse * glm::vec4(ndc, 1, 1);
		start /= start.w;
		end /= end.w;
		EntityID selected = 0;
		float closest = 1.0f;
		for (const auto& [id, entity] : scene.Entities)
		{
			if (!entity.Mesh || !entity.Mesh->Visible)
				continue;
			const auto& source = entity.Mesh->Source;
			auto model = m_PickingModels.find(source);
			if (model == m_PickingModels.end())
				model = m_PickingModels.emplace(source, LoadModel(m_ProjectRoot, source)).first;
			auto transform = glm::inverse(entity.Transform.Matrix());
			glm::vec3 origin = transform * start;
			glm::vec3 ray = transform * (end - start);
			for (auto& primitive : model->second.Primitives)
				if (Intersect(primitive, origin, ray, closest))
					selected = id;
		}
		return selected;
	}

	void Editor::Frame(const Entity& entity)
	{
		float distance = std::max(2.0f, glm::length(entity.Transform.Scale) * 1.4f);
		auto offset = glm::normalize(Camera.Position - Camera.Target) * distance;
		Camera.Target = entity.Transform.Position;
		Camera.Position = Camera.Target + offset;
	}

	void Editor::Navigate(float dt)
	{
		auto& io = ImGui::GetIO();
		auto arm = Camera.Position - Camera.Target;
		float radius = glm::length(arm);
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0))
		{
			float yaw = std::atan2(arm.z, arm.x) + 0.006f * io.MouseDelta.x;
			float pitch = std::asin(std::clamp(arm.y / radius, -1.0f, 1.0f)) + 0.006f * io.MouseDelta.y;
			pitch = std::clamp(pitch, -1.52f, 1.52f);
			arm = radius * glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
		}
		if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0))
		{
			auto delta = glm::vec3(-io.MouseDelta.x, io.MouseDelta.y, 0);
			float scale = 2 * radius * std::tan(glm::radians(Camera.FOV) / 2) / ImGui::GetWindowHeight();
			Camera.Target += glm::transpose(glm::mat3(Camera.View())) * delta * scale;
		}
		if (!io.WantTextInput)
		{
			glm::vec3 motion(0);
			if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) motion.z -= 1;
			if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) motion.z += 1;
			if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) motion.x += 1;
			if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) motion.x -= 1;
			Camera.Target += glm::transpose(glm::mat3(Camera.View())) * motion * (radius * dt);
		}
		float zoom = std::clamp(radius * std::exp(-io.MouseWheel * 0.12f), 0.1f, 450.0f);
		Camera.Position = Camera.Target + arm * (zoom / radius);
	}

	void Editor::DrawViewport(Scene& scene, ImTextureID viewportTexture, bool playing, float dt)
	{
		float width = ImGui::GetWindowWidth();
		float height = std::max(1.0f, ImGui::GetWindowHeight() - UI::HeaderHeight);
		auto& io = ImGui::GetIO();
		ViewportSize = { std::max(1.0f, std::round(width * io.DisplayFramebufferScale.x)),
			std::max(1.0f, std::round(height * io.DisplayFramebufferScale.y)) };
		UI::Heading(playing ? Icons::MonitorPlay : Icons::Cube, playing ? "Game" : "Scene", m_Bold);
		ImGui::SetCursorPos({ 101, 6 });
		if (!playing && width >= 301)
		{
			auto tool = [&](Tool mode, const char* icon, const char* hint)
			{
				if (UI::Button(icon, hint, m_Tool == mode))
					m_Tool = mode;
				ImGui::SameLine(0, 3);
			};
			tool(Tool::Select, Icons::Cursor, "Select (Q)");
			tool(Tool::Translate, Icons::ArrowsOutCardinal, "Translate (W)");
			tool(Tool::Rotate, Icons::ArrowClockwise, "Rotate (E)");
			tool(Tool::Scale, Icons::BoundingBox, "Scale (R)");
			if (width >= 483)
			{
				ImGui::SetCursorPosX(236);
				auto space = m_Local ? std::string(Icons::Cube) + "  Local" : std::string(Icons::Globe) + "  World";
				if (UI::Button(space.c_str(), "Toggle world or local space", m_Local, { 82, 28 }))
					m_Local = !m_Local;
				ImGui::SameLine(0, 3);
				if (UI::Button(Icons::MagnetStraight, "Snap transforms (Ctrl)", m_Snapping))
					m_Snapping = !m_Snapping;
			}
			if (width >= 390)
			{
				ImGui::SetCursorPos({ width - 109, 6 });
				if (UI::Button(Icons::GridFour, "Ground grid", m_Grid))
					m_Grid = !m_Grid;
				ImGui::SameLine(0, 6);
				if (UI::Button(Icons::Camera, "Reset view (Home)"))
					Camera = ViewCamera::FromScene(scene);
			}
		}
		ImGui::SetCursorPos({ width - 39, 6 });
		if (UI::Button(m_FullViewport ? Icons::ArrowsIn : Icons::CornersOut, "Expand viewport (F11)"))
			m_FullViewport = !m_FullViewport;

		ImGui::SetCursorPos({ 0, UI::HeaderHeight });
		ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::Image(viewportTexture, { width, height });
		if (playing)
			return;
		if (ImGui::BeginDragDropTarget())
		{
			if (auto* payload = ImGui::AcceptDragDropPayload("STRATA_ASSET"))
			{
				size_t index = *static_cast<const size_t*>(payload->Data);
				if (index < m_Assets.size())
					UseAsset(scene, m_Assets[index]);
			}
			ImGui::EndDragDropTarget();
		}

		bool hovered = ImGui::IsItemHovered();
		if (hovered && !ImGuizmo::IsUsing())
			Navigate(dt);
		float aspect = static_cast<float>(ViewportSize.x) / ViewportSize.y;
		auto view = Camera.View();
		auto projection = Camera.Projection(aspect);

		ImGui::PushClipRect(origin, { origin.x + width, origin.y + height }, true);
		ImGuizmo::SetOrthographic(false);
		ImGuizmo::SetDrawlist();
		ImGuizmo::SetRect(origin.x, origin.y, width, height);
		ImGuizmo::SetGizmoSizeClipSpace(0.135f);
		if (m_Grid)
		{
			glm::mat4 ground(1);
			ImGuizmo::DrawGridCustomColor(glm::value_ptr(view), glm::value_ptr(projection), glm::value_ptr(ground),
				20, 1, 2, IM_COL32(191, 208, 220, 95), IM_COL32(191, 208, 220, 36), IM_COL32(168, 201, 218, 180));
		}

		auto* selected = scene.Find(m_Selection);
		bool gizmo = selected && m_Tool != Tool::Select;
		if (gizmo)
		{
			auto matrix = selected->Transform.Matrix();
			auto op = m_Tool == Tool::Translate ? ImGuizmo::TRANSLATE : m_Tool == Tool::Rotate ? ImGuizmo::ROTATE : ImGuizmo::SCALE;
			glm::vec3 snap(op == ImGuizmo::ROTATE ? 15.0f : op == ImGuizmo::SCALE ? 0.1f : 0.5f);
			auto mode = m_Local || op == ImGuizmo::SCALE ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
			if (ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), op, mode,
				glm::value_ptr(matrix), nullptr, (m_Snapping || io.KeyCtrl) ? glm::value_ptr(snap) : nullptr))
			{
				BeginEdit(scene, true);
				auto& transform = selected->Transform;
				if (op == ImGuizmo::TRANSLATE)
					transform.Position = matrix[3];
				else if (op == ImGuizmo::SCALE)
					for (int axis = 0; axis < 3; ++axis)
						transform.Scale[axis] = std::max(0.001f, glm::length(matrix[axis]));
				else
				{
					glm::mat3 orientation(matrix);
					for (int axis = 0; axis < 3; ++axis)
						orientation[axis] = glm::normalize(orientation[axis]);
					transform.Rotation = glm::degrees(glm::eulerAngles(glm::quat_cast(orientation)));
				}
			}
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (!gizmo || !ImGuizmo::IsOver()))
		{
			glm::vec2 ndc(2 * (io.MousePos.x - origin.x) / width - 1, 1 - 2 * (io.MousePos.y - origin.y) / height);
			try
			{
				m_Selection = Pick(scene, ndc, aspect);
				m_ShowEnvironment = !m_Selection;
			}
			catch (const std::exception& error)
			{
				Status = error.what();
			}
		}
		Compass(view, { origin.x + width - 54, origin.y + 55 });
		ImGui::PopClipRect();
	}
}
