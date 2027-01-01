#include "Components/Registry.hpp"

#include "Rendering/Renderer.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Resources.hpp"
#include "Platform/Audio.hpp"

void UpdateAudioEmitters()
{
	const EngineState engState = SceneManager::CurrentState();
	ComponentView<AudioEmitter> view = Registry::View<AudioEmitter>();

	if (engState != EngineState::Playing)
	{
		if (engState == EngineState::Editor || engState == EngineState::ProjectHub)
		{
			for (U32 i = 0; i < view.Size(); ++i)
			{
				const U32 id = view.GetEntity(i);
				AudioEmitter& emitter = Registry::GetComponent<AudioEmitter>(id);
				if (emitter.handle != U32_MAX)
				{
					Audio::Stop(emitter.handle, 0.02f);
					emitter.handle = U32_MAX;
				}
				emitter.started = false;
			}
		}
		return;
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		const U32 id = view.GetEntity(i);
		AudioEmitter& emitter = Registry::GetComponent<AudioEmitter>(id);
		const Transform2D transform = Registry::GetInterpolatedTransform(id);

		if (emitter.playOnStart && !emitter.started && emitter.clipId != InvalidAssetId)
		{
			emitter.started = true;
			std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(emitter.clipId);
			if (clip)
			{
				AudioClipConfig cfg{};
				cfg.channel = emitter.channelName.Empty() ? Audio::SFXChannel() : Audio::GetChannel(emitter.channelName);
				cfg.volume = emitter.volume;
				cfg.pitch = emitter.pitch;
				cfg.pitchVariance = emitter.pitchVariance;
				cfg.loop = emitter.loop;
				cfg.is3D = emitter.spatial;
				cfg.minDistance = emitter.minDistance;
				cfg.maxDistance = emitter.maxDistance;
				cfg.rolloff = emitter.rolloff;
				emitter.handle = Audio::Play(clip, cfg);
				emitter.prevPosition = transform.position;
			}
		}

		if (emitter.handle != U32_MAX)
		{
			if (!Audio::IsPlaying(emitter.handle))
			{
				emitter.handle = U32_MAX;
			}
			else if (emitter.spatial)
			{
				Audio::SetClipPosition(emitter.handle, { transform.position, 0.0f }, { transform.position - emitter.prevPosition, 0.0f });
			}
		}

		emitter.prevPosition = transform.position;
	}
}

Transform2D& Entity::Transform()
{
	return Registry::GetTransform(id);
}

