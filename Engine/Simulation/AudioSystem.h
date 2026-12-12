#pragma once

#include "Scene/Scene.h"

#include <miniaudio.h>
#include <memory>
#include <span>

namespace Strata
{
	class AudioSystem
	{
	public:
		AudioSystem(const std::filesystem::path& root, bool useDevice);
		void Sync(const Scene& scene);
		void Play(const Scene& scene, const Entity& entity);
		void Stop(EntityID id);
		bool MixOffline(std::span<float> samples);
		void SetPaused(bool paused);

	private:
		struct Voice
		{
			std::string Source;
			ma_sound Sound{};

			Voice(ma_engine* engine, const std::filesystem::path& root, const AudioComponent& audio);
			~Voice();
			Voice(const Voice&) = delete;
			Voice& operator=(const Voice&) = delete;
		};

		ma_sound& GetSound(const Scene& scene, const Entity& entity);
		static void Start(ma_sound& sound);

		std::filesystem::path m_Root;
		bool m_UseDevice;
		bool m_Paused = false;
		glm::mat4 m_ListenerView{ 1.0f };
		struct EngineDeleter
		{
			void operator()(ma_engine* engine) const;
		};
		std::unique_ptr<ma_engine, EngineDeleter> m_Engine;
		std::map<EntityID, Voice> m_Voices;
	};
}
