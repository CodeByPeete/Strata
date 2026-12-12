#include "Simulation/AudioSystem.h"
#include "Simulation/Simulation.h"

#include <algorithm>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		void CheckAudio(ma_result result, const std::string& operation)
		{
			if (result != MA_SUCCESS)
				throw std::runtime_error(operation + " failed: " + ma_result_description(result));
		}
	}

	AudioSystem::Voice::Voice(ma_engine* engine, const std::filesystem::path& root, const AudioComponent& audio)
		: Source(audio.Source)
	{
		auto path = ResolveAsset(root, Source);
#ifdef _WIN32
		auto result = ma_sound_init_from_file_w(engine, path.c_str(), MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, nullptr, &Sound);
#else
		auto result = ma_sound_init_from_file(engine, path.c_str(), MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, nullptr, &Sound);
#endif
		CheckAudio(result, "Loading audio " + Source);
		ma_sound_set_positioning(&Sound, ma_positioning_relative);
		ma_sound_set_attenuation_model(&Sound, ma_attenuation_model_linear);
	}

	AudioSystem::Voice::~Voice()
	{
		ma_sound_uninit(&Sound);
	}

	void AudioSystem::EngineDeleter::operator()(ma_engine* engine) const
	{
		ma_engine_uninit(engine);
		delete engine;
	}

	AudioSystem::AudioSystem(const std::filesystem::path& root, bool useDevice)
		: m_Root(root), m_UseDevice(useDevice)
	{
	}

	ma_sound& AudioSystem::GetSound(const Scene& scene, const Entity& entity)
	{
		if (!entity.Audio)
			throw std::runtime_error("No audio on " + entity.Name);

		if (!m_Engine)
		{
			auto engine = std::make_unique<ma_engine>();
			auto config = ma_engine_config_init();
			config.channels = 2;
			config.sampleRate = Simulation::SampleRate;
			config.noAutoStart = m_Paused ? MA_TRUE : MA_FALSE;
			if (!m_UseDevice || ma_engine_init(&config, engine.get()) != MA_SUCCESS)
			{
				m_UseDevice = false;
				config.noDevice = MA_TRUE;
				CheckAudio(ma_engine_init(&config, engine.get()), "Initializing offline audio");
			}
			m_Engine.reset(engine.release());
		}

		auto& audio = *entity.Audio;
		auto it = m_Voices.find(entity.ID);
		if (it != m_Voices.end() && it->second.Source != audio.Source)
			m_Voices.erase(it);

		auto [voice, inserted] = m_Voices.try_emplace(entity.ID, m_Engine.get(), m_Root, audio);
		auto& sound = voice->second.Sound;
		ma_sound_set_volume(&sound, audio.Volume);
		ma_sound_set_looping(&sound, audio.Loop ? MA_TRUE : MA_FALSE);
		if (audio.Spatial)
		{
			// Transform into the exact camera basis, including its alternate up
			// vector for vertical views. Miniaudio uses a right-handed -Z front.
			auto position = m_ListenerView * scene.WorldMatrix(entity.ID)[3];
			ma_sound_set_position(&sound, position.x, position.y, position.z);
			ma_sound_set_min_distance(&sound, audio.MinDistance);
			ma_sound_set_max_distance(&sound, audio.MaxDistance);
		}
		ma_sound_set_spatialization_enabled(&sound, audio.Spatial ? MA_TRUE : MA_FALSE);
		if (inserted && audio.PlayOnStart)
			Start(sound);
		return sound;
	}

	void AudioSystem::Sync(const Scene& scene)
	{
		m_ListenerView = ViewCamera::FromScene(scene).View();
		std::erase_if(m_Voices, [&](const auto& pair)
		{
			auto* entity = scene.Find(pair.first);
			return !entity || !entity->Audio;
		});
		for (const auto& [id, entity] : scene.Entities)
		{
			if (entity.Audio)
				GetSound(scene, entity);
		}
	}

	void AudioSystem::Start(ma_sound& sound)
	{
		CheckAudio(ma_sound_seek_to_pcm_frame(&sound, 0), "Rewinding audio");
		CheckAudio(ma_sound_start(&sound), "Playing audio");
	}

	void AudioSystem::Play(const Scene& scene, const Entity& entity)
	{
		Start(GetSound(scene, entity));
	}

	void AudioSystem::Stop(EntityID id)
	{
		auto it = m_Voices.find(id);
		if (it != m_Voices.end())
			CheckAudio(ma_sound_stop(&it->second.Sound), "Stopping audio");
	}

	void AudioSystem::SetPaused(bool paused)
	{
		if (m_UseDevice && m_Engine)
			CheckAudio(paused ? ma_engine_stop(m_Engine.get()) : ma_engine_start(m_Engine.get()), "Changing audio playback");
		m_Paused = paused;
	}

	bool AudioSystem::MixOffline(std::span<float> samples)
	{
		if (m_UseDevice)
			return false;
		if (!m_Engine)
		{
			std::fill(samples.begin(), samples.end(), 0.0f);
			return true;
		}
		ma_uint64 read = 0;
		CheckAudio(ma_engine_read_pcm_frames(m_Engine.get(), samples.data(), samples.size() / 2, &read), "Mixing audio");
		// Finishing or detaching the last voice can leave part of a tick silent.
		std::fill(samples.begin() + read * 2, samples.end(), 0.0f);
		return true;
	}
}
