#pragma once

#include "Assets/Model.h"
#include "Scene/Scene.h"

#include <imgui.h>

#include <deque>
#include <unordered_map>

namespace Strata
{
	class Editor
	{
	public:
		Editor(const std::filesystem::path& projectRoot, const std::filesystem::path& editorAssetsDirectory, const Scene& scene);

		void Draw(Scene& scene, ImTextureID viewportTexture, bool playing, float dt);
		void RequestClose() { (IsDirty() ? m_ConfirmExit : ExitRequested) = true; }
		void OnSaved();
		void OnReloaded(const Scene& scene);
		bool IsDirty() const { return m_Revision != m_SavedRevision; }
		EntityID GetSelection() const { return m_Selection; }

		ViewCamera Camera;
		glm::uvec2 ViewportSize{ 1000, 700 };
		std::string Status;
		bool PlayRequested = false;
		bool PauseRequested = false;
		bool Paused = false;
		bool StopRequested = false;
		bool SaveRequested = false;
		bool RefreshRequested = false;
		bool ReloadRequested = false;
		bool ExportRequested = false;
		bool ExitRequested = false;
	private:
		enum class Tool { Select, Translate, Rotate, Scale };
		enum class AssetType { Mesh, Prefab, Script, Audio, Environment };

		struct Asset
		{
			AssetType Type;
			std::string Source;
			std::string Name;
		};

		struct Snapshot
		{
			Scene Content;
			EntityID Selection;
			uint64_t Revision;
		};

		void BeginEdit(const Scene& scene, bool continuous = false);
		void Restore(Scene& scene, std::deque<Snapshot>& from, std::deque<Snapshot>& to);
		void Duplicate(Scene& scene);
		void Delete(Scene& scene);
		void SavePrefab(const Scene& scene);
		void NewEntityMenu(Scene& scene);

		void ScanAssets();
		bool ValidateAsset(AssetType type, const std::string& source);
		void UseAsset(Scene& scene, const Asset& asset);
		void DrawAssets(Scene& scene, bool playing);
		void DrawInspector(Scene& scene);
		void DrawEnvironment(Scene& scene);
		bool SourceField(const char* label, std::string& value, AssetType type);
		void DrawHierarchy(Scene& scene);
		void DrawToolbar(Scene& scene, bool playing);
		void DrawStatus(bool playing);
		void DrawViewport(Scene& scene, ImTextureID viewportTexture, bool playing, float dt);
		void HandleShortcuts(Scene& scene, bool playing);

		EntityID Pick(const Scene& scene, const glm::vec2& ndc, float aspect);
		void Frame(const Entity& entity);
		void Navigate(float dt);

		std::filesystem::path m_ProjectRoot;
		std::vector<Asset> m_Assets;
		std::unordered_map<std::string, Model> m_PickingModels;
		std::deque<Snapshot> m_Undo, m_Redo;
		uint64_t m_Revision = 0, m_SavedRevision = 0, m_NextRevision = 1;
		EntityID m_Selection = 0;
		EntityID m_PrePlaySelection = 0;
		std::string m_EntityFilter, m_AssetFilter;
		bool m_WasPlaying = false;
		bool m_Editing = false;
		bool m_Snapping = false;
		bool m_Local = false;
		bool m_Grid = false;
		bool m_FullViewport = false;
		bool m_ShowHelp = false;
		bool m_ShowConsole = false;
		bool m_ShowEnvironment = false;
		bool m_ConfirmReload = false;
		bool m_ConfirmExit = false;
		Tool m_Tool = Tool::Translate;
		ImFont* m_Bold = nullptr;
		ImFont* m_Title = nullptr;
		ImFont* m_FileIcon = nullptr;
		std::deque<std::string> m_Messages;
	};
}
