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
		Require(editor.GetSelection() == far.ID, "Initial selection did not choose a visible mesh");
		Require(!editor.IsDirty(), "Opening a scene marked it dirty");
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
		Require(editor.GetSelection() == near.ID, "Ray selection ignored occlusion, visibility or transforms");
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
