#include "Editor.h"

#include <iostream>
#include <stdexcept>

namespace
{
	using namespace Strata;

	void Require(bool passed, const char* message)
	{
		if (!passed)
			throw std::runtime_error(message);
	}

	struct ImGuiSession
	{
		ImGuiSession()
		{
			IMGUI_CHECKVERSION();
			ImGui::CreateContext();
			ImGui::GetIO().IniFilename = nullptr;
		}

		~ImGuiSession() { ImGui::DestroyContext(); }
	};

	void Run(const std::filesystem::path& project, const std::filesystem::path& assets)
	{
		ImGuiSession session;
		auto& io = ImGui::GetIO();
		io.DisplaySize = { 1280, 800 };
		io.DeltaTime = 1.0f / 60;

		Scene scene;
		auto& far = scene.Create("Far cube");
		far.Mesh.emplace();
		far.Transform.Scale = glm::vec3(3);
		auto& near = scene.Create("Near cube");
		near.Mesh.emplace();
		near.Transform.Position = { 0, 0, 3 };
		near.Transform.Rotation.y = 25.0f;
		auto& hidden = scene.Create("Invisible cube");
		hidden.Mesh.emplace().Visible = false;
		hidden.Transform.Position.z = 5;

		const auto farID = far.ID;
		const auto nearID = near.ID;
		Editor editor(project, assets, scene);
		editor.Camera = { { 0, 0, 7 }, { 0, 0, 0 }, 40 };
		Require(io.Fonts->Build(), "Editor fonts failed to load");
		constexpr ImTextureID image = 42;
		auto frame = [&](bool playing = false)
		{
			ImGui::NewFrame();
			editor.Draw(scene, image, playing, io.DeltaTime);
			ImGui::Render();
			Require(ImGui::GetDrawData()->TotalVtxCount > 0, "Editor submitted no geometry");
		};
		auto press = [&](ImGuiKey key, bool control = false, bool playing = false)
		{
			if (control) io.AddKeyEvent(ImGuiMod_Ctrl, true);
			io.AddKeyEvent(key, true);
			frame(playing);
			io.AddKeyEvent(key, false);
			if (control) io.AddKeyEvent(ImGuiMod_Ctrl, false);
			frame(playing);
		};

		frame();
		Require(editor.GetSelection() == farID, "Initial selection did not choose a visible mesh");
		Require(!editor.IsDirty(), "Opening a scene marked it dirty");
		constexpr ImTextureID cover = 57;
		editor.Games[0].Preview = cover;
		auto clickCover = [&]
		{
			press(ImGuiKey_O, true);
			frame();
			bool visible = false;
			for (auto* list : ImGui::GetDrawData()->CmdLists)
				for (const auto& command : list->CmdBuffer)
					if (command.GetTexID() == cover)
					{
						auto p = list->VtxBuffer[list->IdxBuffer[command.IdxOffset] + command.VtxOffset].pos;
						io.AddMousePosEvent(p.x + 30, p.y + 30);
						visible = true;
					}
			Require(visible, "Library did not show a game preview");
			frame();
			io.AddMouseButtonEvent(0, true);
			frame();
			io.AddMouseButtonEvent(0, false);
			frame();
			frame();
		};
		clickCover();
		Require(editor.OpenRequested == editor.Games[0].Name && !editor.PlayRequested, "Cover did not request editing");
		editor.OpenRequested.clear();
		press(ImGuiKey_D, true);
		clickCover();
		Require(editor.OpenRequested.empty() && editor.IsDirty(), "Game switch discarded unsaved edits");
		press(ImGuiKey_Escape);
		press(ImGuiKey_Z, true);
		Require(!editor.IsDirty() && editor.GetSelection() == farID, "Library corrupted undo or selection");
		press(ImGuiKey_F3);
		Require(editor.IsProfilerVisible(), "Profiler did not open");
		press(ImGuiKey_F3);
		Require(!editor.IsProfilerVisible(), "Profiler did not close");
		press(ImGuiKey_Q);

		// Find the viewport in the submitted draw list instead of depending on fixed panel sizes.
		ImVec2 center;
		bool found = false;
		for (auto* list : ImGui::GetDrawData()->CmdLists)
			for (auto& command : list->CmdBuffer)
				if (command.GetTexID() == image)
				{
					auto first = list->VtxBuffer[list->IdxBuffer[command.IdxOffset] + command.VtxOffset].pos;
					center = { first.x + editor.ViewportSize.x / 2.0f, first.y + editor.ViewportSize.y / 2.0f };
					io.AddMousePosEvent(center.x, center.y);
					found = true;
				}
		Require(found, "No viewport image in draw data");
		frame();
		io.AddMouseButtonEvent(0, true);
		frame();
		io.AddMouseButtonEvent(0, false);
		frame();
		Require(editor.GetSelection() == nearID, "Ray selection ignored occlusion, visibility or transforms");
		float distance = glm::distance(editor.Camera.Position, editor.Camera.Target);
		io.AddMouseWheelEvent(0, 1);
		frame();
		Require(glm::distance(editor.Camera.Position, editor.Camera.Target) < distance, "Wheel did not dolly the camera");

		press(ImGuiKey_W);
		io.AddMousePosEvent(center.x + 25, center.y);
		frame();
		io.AddMouseButtonEvent(0, true);
		frame();
		for (int offset : { 40, 50, 60 })
		{
			io.AddMousePosEvent(center.x + static_cast<float>(offset), center.y);
			frame();
		}
		io.AddMouseButtonEvent(0, false);
		frame();
		Require(scene.Find(nearID)->Transform.Position.x > 0 && editor.IsDirty(), "Translation gizmo did not move the entity");
		press(ImGuiKey_Z, true);
		Require(!editor.IsDirty() && scene.Find(nearID)->Transform.Position.x == 0, "One drag was split across undo steps");
		press(ImGuiKey_D, true);
		EntityID copy = editor.GetSelection();
		Require(scene.Entities.size() == 4 && copy != nearID && editor.IsDirty(), "Duplicate failed");
		Require(scene.Find(copy)->Mesh.has_value(), "Duplicate lost a component");
		press(ImGuiKey_S, true);
		Require(editor.SaveRequested, "Save shortcut did not reach host");
		editor.OnSaved();
		Require(!editor.IsDirty(), "Saved revision is dirty");
		press(ImGuiKey_Delete);
		Require(!scene.Find(copy) && editor.IsDirty(), "Delete failed");
		press(ImGuiKey_Z, true);
		Require(scene.Find(copy) && editor.GetSelection() == copy && !editor.IsDirty(), "Undo failed to restore saved revision");
		press(ImGuiKey_Y, true);
		Require(!scene.Find(copy) && editor.IsDirty(), "Redo failed");
		press(ImGuiKey_Z, true);
		press(ImGuiKey_D, true);
		press(ImGuiKey_Y, true);
		Require(scene.Entities.size() == 5, "Editing a new branch retained stale redo history");
		scene.Validate();
		editor.RequestClose();
		frame();
		Require(!editor.ExitRequested, "Dirty close skipped the confirmation");
		press(ImGuiKey_Escape);
		Require(!editor.ExitRequested, "Cancel discarded unsaved changes");

		press(ImGuiKey_F5);
		Require(editor.PlayRequested, "Play shortcut did not reach host");
		press(ImGuiKey_Delete, false, true);
		Require(scene.Entities.size() == 5, "Simulation allowed destructive edits");
		press(ImGuiKey_Escape, false, true);
		Require(editor.StopRequested, "Stop shortcut did not reach host");
		frame();

		editor.OnReloaded(scene);
		press(ImGuiKey_Z, true);
		Require(scene.Entities.size() == 5 && !editor.IsDirty(), "Reload retained history");
		auto normal = editor.ViewportSize;
		press(ImGuiKey_F11);
		Require(editor.ViewportSize.x > normal.x && editor.ViewportSize.y > normal.y, "Expanded viewport did not reclaim panels");
		press(ImGuiKey_F11);
		io.DisplaySize = { 640, 380 };
		frame();
		Require(editor.ViewportSize.x == 640 && editor.ViewportSize.y > 0, "Compact layout clipped viewport");
		io.DisplaySize = { 1440, 900 };
		io.DisplayFramebufferScale = { 2, 2 };
		frame();
		Require(editor.ViewportSize.x > 1440, "Viewport did not respect framebuffer scale");
		scene = Scene();
		editor.OnReloaded(scene);
		frame();
		Require(editor.GetSelection() == 0, "Empty scene retained dangling selection");

		// Exercise the same drop targets, shortcuts and gizmos used by a desktop session.
		io.DisplaySize = { 1280, 800 };
		io.DisplayFramebufferScale = { 1, 1 };
		auto& pivot = scene.Create("Pivot");
		pivot.Transform.Position = { 2, -2, 0 };
		pivot.Transform.Rotation.z = 90;
		pivot.Transform.Scale = { 2, 3, 1 };
		auto& child = scene.Create("Marker");
		child.Transform.Position.x = 1;
		child.Mesh.emplace();
		auto& camera = scene.Create("Lens");
		camera.Camera.emplace().Target = { 0, 0, -1 };
		camera.Parent = child.ID;
		scene.Create("Rigid").RigidBody.emplace();
		editor.OnReloaded(scene);
		press(ImGuiKey_Q);
		auto drag = [&](ImVec2 from, ImVec2 to)
		{
			io.AddMousePosEvent(from.x, from.y);
			frame();
			io.AddMouseButtonEvent(0, true);
			frame();
			io.AddMousePosEvent(from.x + 10, from.y);
			frame();
			io.AddMousePosEvent(to.x, to.y);
			frame();
			frame();
			io.AddMouseButtonEvent(0, false);
			frame();
			frame();
		};
		auto row = [](int index) { return ImVec2(90, 155.0f + 31 * index); };
		auto click = [&](ImVec2 position)
		{
			io.AddMousePosEvent(position.x, position.y);
			frame();
			io.AddMouseButtonEvent(0, true);
			frame();
			io.AddMouseButtonEvent(0, false);
			frame();
		};

		drag(row(2), row(1));
		Require(scene.Find(2)->Parent == 1 && scene.Find(2)->Transform.Position.x == 1 &&
			editor.GetSelection() == 2 && editor.IsDirty(), "Attach did not retain the local transform");
		press(ImGuiKey_Z, true);
		Require(!scene.Find(2)->Parent && !editor.IsDirty(), "Undo did not detach the subtree");
		drag(row(4), row(1));
		Require(!scene.Find(4)->Parent && !editor.IsDirty(), "Invalid rigid body drop changed the scene");
		press(ImGuiKey_Y, true);
		Require(scene.Find(2)->Parent == 1, "Rejected drop discarded redo history");
		editor.OnSaved();
		drag(row(1), row(3));
		Require(!scene.Find(1)->Parent && !editor.IsDirty(), "Cycle edit changed the scene or history");

		click(row(1));
		Require(editor.GetSelection() == 1, "Could not select the root");
		editor.Camera = { { 2, 0, 7 }, { 2, 0, 0 }, 40 };
		click(center);
		Require(editor.GetSelection() == 2, "Picking did not include inherited transforms");
		press(ImGuiKey_F);
		Require(glm::distance(editor.Camera.Target, glm::vec3(2, 0, 0)) < 1e-4f &&
			glm::distance(editor.Camera.Position, editor.Camera.Target) > 5, "Framing ignored inherited position or size");
		press(ImGuiKey_W);
		drag({ center.x + 25, center.y }, { center.x + 60, center.y });
		const auto moved = scene.Find(2)->Transform.Position;
		Require(std::abs(moved.x - 1) < 1e-4f && moved.y < 0 && scene.WorldMatrix(2)[3].x > 2,
			"World translation did not map back to local axes");
		press(ImGuiKey_Z, true);
		Require(!editor.IsDirty(), "Parented gizmo drag split across multiple undo steps");
		drag(row(2), row(0));
		Require(!scene.Find(2)->Parent && scene.Find(3)->Parent == 2, "Drop on scene did not detach subtree");
		press(ImGuiKey_Z, true);
		press(ImGuiKey_D, true);
		const auto branch = editor.GetSelection();
		Require(scene.Entities.size() == 6 && scene.Find(branch)->Parent == 1 &&
			scene.Find(branch + 1)->Parent == branch && !scene.Find(branch + 1)->Camera->Primary,
			"Duplicate lost descendants, parent or camera activation policy");
		press(ImGuiKey_Delete);
		Require(scene.Entities.size() == 4 && !scene.Find(branch + 1), "Delete retained a descendant");
		press(ImGuiKey_Z, true);
		Require(editor.GetSelection() == branch && scene.Entities.size() == 6, "Undo lost duplicate subtree");
		press(ImGuiKey_Z, true);
		Require(!editor.IsDirty() && editor.GetSelection() == 2, "Undo lost original subtree selection");
		scene.Validate();
		editor.RequestClose();
		Require(editor.ExitRequested, "Closing a saved scene was blocked");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Require(argc == 3, "Expected project and editor asset directories");
		Run(argv[1], argv[2]);
		std::cout << "Editor tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
