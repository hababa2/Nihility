#include "Audio.hpp"

#include "Resources/AudioClip.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "stb/stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio/miniaudio.h"

#define VERBLIB_IMPLEMENTATION
#include "miniaudio/verblib.h"

#include <cmath>

ma_context Audio::context;
ma_device_config Audio::deviceConfig;
ma_device Audio::device;
ma_resource_manager* Audio::resourceManager;
ma_allocation_callbacks Audio::callbacks;

F32 Audio::targetMasterVolume = 1.0f;
F32 Audio::currentMasterVolume = 1.0f;

ma_channel_converter Audio::converter;
ma_spatializer_listener Audio::listener;

Audio::Channel Audio::channels[MaxChannels] = {};
Hashmap<String, ChannelHandle> Audio::channelRegistry;

Audio::AudioInstance Audio::audioInstances[MaxClips + MaxStreams] = {};

CircularQueue<Audio::AudioCommand> Audio::commandQueue;

Vector<ma_device_info> Audio::outputDevices;
Vector<ma_device_info> Audio::inputDevices;

U32 Audio::defaultOutputDevice = U32_MAX;
U32 Audio::defaultInputDevice = U32_MAX;

ChannelHandle Audio::musicChannel = MasterChannel;
ChannelHandle Audio::sfxChannel = MasterChannel;
ChannelHandle Audio::ambientChannel = MasterChannel;
ChannelHandle Audio::uiChannel = MasterChannel;
PlaybackHandle Audio::activeMusicHandle = U32_MAX;
AudioClip* Audio::activeMusicClip = nullptr;

alignas(16) F32 Audio::scratchTemp[4096 * 8] = {};
alignas(16) F32 Audio::scratchResample[8192 * 8] = {};
alignas(16) F32 Audio::scratchSpatial[4096 * 8] = {};

F32 Audio::envelope = 0.0f;
F32 Audio::attackCoeff = 0.0f;
F32 Audio::releaseCoeff = 0.0f;
F32 Audio::ceilingLinear = 0.0f;

#undef C

void* alloc(U64 size, void*)
{
	U8* buffer = nullptr;
	Memory::Allocate(&buffer, size);
	return buffer;
}

void* realloc(void* p, U64 size, void*)
{
	Memory::Reallocate((U8**)&p, size);
	return p;
}

void free(void* p, void*)
{
	Memory::Free(&p);
}

bool Audio::Initialize(const AudioSystemConfig& config)
{
	Logger::Trace("Initializing Audio System...");

	commandQueue.Create(1024);

	callbacks.pUserData = nullptr;
	callbacks.onMalloc = alloc;
	callbacks.onRealloc = realloc;
	callbacks.onFree = free;

	ma_backend backends[] = {
		ma_backend_wasapi,
		ma_backend_dsound,
		ma_backend_pulseaudio,
		ma_backend_alsa
	};

	ma_context_config contextConfig = ma_context_config_init();

	if (ma_context_init(backends, CountOf32(backends), &contextConfig, &context) != MA_SUCCESS)
	{
		Logger::Error("Failed To Initialize Miniaudio Context!");
		return false;
	}

	if (!EnumerateDevices())
	{
		Logger::Error("Failed To Enumerate Audio Devices!");
		return false;
	}

	U32 channelCount = 2;
	U32 sampleRate = 48000;

	if (defaultOutputDevice != U32_MAX && outputDevices[defaultOutputDevice].nativeDataFormatCount > 0)
	{
		const ma_device_info& defaultOutput = outputDevices[defaultOutputDevice];
		channelCount = Math::Clamp(defaultOutput.nativeDataFormats[0].channels, 2u, 8u);
		sampleRate = defaultOutput.nativeDataFormats[0].sampleRate;
	}

	resourceManager = (ma_resource_manager*)ma_malloc(sizeof(ma_resource_manager), nullptr);
	ma_resource_manager_config rmConfig = ma_resource_manager_config_init();
	rmConfig.decodedFormat = ma_format_f32;
	rmConfig.decodedChannels = channelCount;
	rmConfig.decodedSampleRate = sampleRate;

	if (ma_resource_manager_init(&rmConfig, resourceManager) != MA_SUCCESS)
	{
		Logger::Error("Failed To Initialize Audio Resource Manager!");
		return false;
	}

	deviceConfig = ma_device_config_init(ma_device_type_playback);
	//deviceConfig.capture.pDeviceID = defaultInputDevice == U32_MAX ? nullptr : &inputDevices[defaultInputDevice].id;
	//deviceConfig.capture.format = ma_format_f32;
	//deviceConfig.capture.channels = channelCount;
	//deviceConfig.capture.shareMode = ma_share_mode_shared;
	deviceConfig.playback.pDeviceID = defaultOutputDevice == U32_MAX ? nullptr : &outputDevices[defaultOutputDevice].id;
	deviceConfig.playback.format = ma_format_f32;
	deviceConfig.playback.channels = channelCount;
	deviceConfig.sampleRate = sampleRate;
	deviceConfig.dataCallback = DataCallback;
	if (config.useLowLatencyMode)
	{
		deviceConfig.performanceProfile = ma_performance_profile_low_latency;
		deviceConfig.periodSizeInMilliseconds = config.bufferLengthInMs;
		deviceConfig.wasapi.noAutoConvertSRC = true;
	}
	else
	{
		deviceConfig.performanceProfile = ma_performance_profile_conservative;
	}

	if (ma_device_init(&context, &deviceConfig, &device) != MA_SUCCESS)
	{
		Logger::Error("Failed To Initialize Audio Hardware Device!");
		return false;
	}

	attackCoeff = Math::Exp(-1.0f / (0.001f * device.sampleRate));
	releaseCoeff = Math::Exp(-1.0f / (0.1f * device.sampleRate));
	ceilingLinear = Math::Pow(10.0f, -1.0f / 20.0f);

	ma_spatializer_listener_config listenerConfig = ma_spatializer_listener_config_init(deviceConfig.playback.channels);
	ma_spatializer_listener_init(&listenerConfig, &callbacks, &listener);

	ma_spatializer_listener_set_speed_of_sound(&listener, 343.3f);
	ma_spatializer_listener_set_world_up(&listener, 0.0f, -1.0f, 0.0f);

	ma_channel_converter_config converterConfig = ma_channel_converter_config_init(
		ma_format_f32,
		2,
		nullptr,
		device.playback.channels,
		nullptr,
		ma_channel_mix_mode_rectangular
	);

	ma_channel_converter_init(&converterConfig, &callbacks, &converter);

	if (ma_device_start(&device) != MA_SUCCESS)
	{
		Logger::Error("Failed To Start Audio Device!");
		return false;
	}

	// Create standard game mixer buses
	musicChannel = CreateChannel("Music");
	sfxChannel = CreateChannel("SFX");
	ambientChannel = CreateChannel("Ambient");
	uiChannel = CreateChannel("UI");
	activeMusicHandle = U32_MAX;
	activeMusicClip = nullptr;

	return true;
}

bool Audio::EnumerateDevices()
{
	ma_device_info* pPlaybackInfos;
	ma_uint32 playbackCount;
	ma_device_info* pCaptureInfos;
	ma_uint32 captureCount;

	ma_result res = ma_context_get_devices(&context, &pPlaybackInfos, &playbackCount, &pCaptureInfos, &captureCount);
	if (res != MA_SUCCESS) { return false; }

	outputDevices.Clear();
	outputDevices.Reserve(playbackCount);
	for (ma_uint32 idx = 0; idx < playbackCount; ++idx) { outputDevices.Push(pPlaybackInfos[idx]); }

	inputDevices.Clear();
	inputDevices.Reserve(captureCount);
	for (ma_uint32 idx = 0; idx < captureCount; ++idx) { inputDevices.Push(pCaptureInfos[idx]); }

	U32 i = 0;
	for (ma_device_info& device : outputDevices)
	{
		ma_context_get_device_info(&context, ma_device_type_playback, &device.id, &device);

		if (device.isDefault) { defaultOutputDevice = i; }
		++i;
	}

	i = 0;
	for (ma_device_info& device : inputDevices)
	{
		ma_context_get_device_info(&context, ma_device_type_capture, &device.id, &device);

		if (device.isDefault) { defaultInputDevice = i; }
		++i;
	}

	return true;
}

void Audio::Shutdown()
{
	Logger::Trace("Shutting Down Audio System...");

	ma_device_stop(&device);

	for (U32 i = 0; i < MaxClips + MaxStreams; ++i)
	{
		if (audioInstances[i].active.load(std::memory_order_acquire) || audioInstances[i].inUse.load(std::memory_order_acquire))
		{
			CleanupAudioInstance(audioInstances[i]);
		}
		audioInstances[i].clipRef.reset();
		audioInstances[i].pendingRelease.store(false, std::memory_order_release);
		audioInstances[i].inUse.store(false, std::memory_order_release);
	}
	activeMusicHandle = U32_MAX;
	activeMusicClip = nullptr;
	channelRegistry.Clear();
	for (U32 c = 0; c < MaxChannels; ++c)
	{
		channels[c].active.store(false, std::memory_order_release);
	}

	ma_spatializer_listener_uninit(&listener, &callbacks);
	ma_channel_converter_uninit(&converter, &callbacks);

	ma_device_uninit(&device);

	ma_resource_manager_uninit(resourceManager);
	ma_free(resourceManager, &callbacks);

	ma_context_uninit(&context);

	commandQueue.Destroy();
}

void Audio::Update()
{
	// Release finished voice clip references safely on the main thread
	for (U32 i = 0; i < MaxClips + MaxStreams; ++i)
	{
		AudioInstance& inst = audioInstances[i];
		if (inst.pendingRelease.load(std::memory_order_acquire))
		{
			inst.clipRef.reset();
			inst.pendingRelease.store(false, std::memory_order_release);
			inst.inUse.store(false, std::memory_order_release);
			if (activeMusicHandle == i)
			{
				activeMusicHandle = U32_MAX;
				activeMusicClip = nullptr;
			}
		}
	}

	AudioCommand cmd;
	while (commandQueue.Pop(cmd))
	{
		switch (cmd.type)
		{
		case AudioCommandType::PlayClip: {
			AudioInstance& audio = audioInstances[cmd.handle];

			if (cmd.stream)
			{
				ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_f32, cmd.clip->format.channelCount, device.sampleRate);
				decoderConfig.encodingFormat = ma_encoding_format_vorbis;

				if (ma_decoder_init_memory(cmd.clip->audioData, cmd.clip->audioBytes, &decoderConfig, &audio.decoder) != MA_SUCCESS)
				{
					audio.active.store(false, std::memory_order_release);
					audio.pendingRelease.store(true, std::memory_order_release);
					break;
				}

				audio.dataSource = &audio.decoder;
			}
			else
			{
				U32 channelCount = cmd.clip->format.channelCount;
				U64 frames = cmd.clip->audioBytes / (channelCount * sizeof(F32));

				ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(ma_format_f32, channelCount, frames, cmd.clip->audioData, &callbacks);
				ma_audio_buffer_init(&bufferConfig, &audio.buffer);
				audio.dataSource = &audio.buffer;
			}

			audio.isStream = cmd.stream;
			audio.isLooping = cmd.loop;
			audio.isStopping = false;
			audio.isPaused = false;
			audio.channel = cmd.channel;

			audio.targetVolume = cmd.volume;
			const F32 fadeFrames = Math::Max(1.0f, cmd.fadeSeconds * static_cast<F32>(device.sampleRate));
			if (cmd.fadeSeconds <= 0.0001f)
			{
				audio.currentVolume = cmd.volume;
				audio.volumeStepPerFrame = 0.0f;
			}
			else
			{
				audio.currentVolume = 0.0f;
				audio.volumeStepPerFrame = cmd.volume / fadeFrames;
			}
			audio.pitch = Math::Clamp(cmd.pitch, 0.1f, 4.0f);

			U32 channelCount = cmd.clip->format.channelCount;

			ma_resampler_config resampleConfig = ma_resampler_config_init(
				ma_format_f32,
				channelCount,
				device.sampleRate,
				device.sampleRate,
				ma_resample_algorithm_linear
			);

			ma_resampler_init(&resampleConfig, &callbacks, &audio.resampler);

			if (audio.pitch != 1.0f)
			{
				ma_resampler_set_rate(&audio.resampler, (U32)(device.sampleRate * audio.pitch), device.sampleRate);
			}

			audio.channelCount = channelCount;

			audio.reverbInitialized = false;
			if (audio.channel != MasterChannel && audio.channel < MaxChannels && (channels[audio.channel].effects & *AudioEffectType::Reverb))
			{
				const ReverbParameters& rp = channels[audio.channel].reverbParams;
				verblib_initialize(&audio.reverb, device.sampleRate, channelCount);
				verblib_set_room_size(&audio.reverb, rp.roomSize);
				verblib_set_damping(&audio.reverb, rp.damping);
				verblib_set_wet(&audio.reverb, rp.wetDryMix);
				verblib_set_dry(&audio.reverb, 1.0f - rp.wetDryMix);
				verblib_set_width(&audio.reverb, 1.0f);
				audio.reverbInitialized = true;
			}

			audio.is3D = cmd.is3D;

			if (cmd.is3D)
			{
				ma_spatializer_config spatConfig = ma_spatializer_config_init(audio.channelCount, device.playback.channels);
				spatConfig.minDistance = Math::Max(1.0f, cmd.minDistance);
				spatConfig.maxDistance = Math::Max(spatConfig.minDistance + 1.0f, cmd.maxDistance);
				spatConfig.rolloff = Math::Max(0.0f, cmd.rolloff);
				spatConfig.attenuationModel = ma_attenuation_model_linear;

				ma_spatializer_init(&spatConfig, &callbacks, &audio.spatializer);
			}

			audio.active.store(true, std::memory_order_release);
		} break;
		case AudioCommandType::StopClip: {
			AudioInstance& audio = audioInstances[cmd.handle];
			if (audio.active.load(std::memory_order_acquire) && !audio.isStopping)
			{
				audio.isStopping = true;
				audio.isPaused = false;
				audio.targetVolume = 0.0f;
				const F32 fadeFrames = Math::Max(1.0f, cmd.fadeSeconds * static_cast<F32>(device.sampleRate));
				audio.volumeStepPerFrame = -audio.currentVolume / fadeFrames;
			}
		} break;
		case AudioCommandType::PauseClip: {
			AudioInstance& audio = audioInstances[cmd.handle];
			if (audio.active.load(std::memory_order_acquire))
			{
				audio.isPaused = true;
			}
		} break;
		case AudioCommandType::ResumeClip: {
			AudioInstance& audio = audioInstances[cmd.handle];
			if (audio.active.load(std::memory_order_acquire))
			{
				audio.isPaused = false;
			}
		} break;
		case AudioCommandType::SetClipVolume: {
			AudioInstance& audio = audioInstances[cmd.handle];

			if (audio.active.load(std::memory_order_acquire) && !audio.isStopping)
			{
				audio.targetVolume = cmd.volume;
				const F32 fadeFrames = Math::Max(1.0f, cmd.fadeSeconds * static_cast<F32>(device.sampleRate));
				audio.volumeStepPerFrame = (audio.targetVolume - audio.currentVolume) / fadeFrames;
			}
		} break;
		case AudioCommandType::SetClipPitch: {
			AudioInstance& audio = audioInstances[cmd.handle];

			if (audio.active.load(std::memory_order_acquire))
			{
				audio.pitch = Math::Clamp(cmd.pitch, 0.1f, 4.0f);

				ma_resampler_set_rate(&audio.resampler, (U32)(device.sampleRate * audio.pitch), device.sampleRate);
			}
		} break;
		case AudioCommandType::SetChannelVolume: {
			if (cmd.channel == MasterChannel || cmd.channel >= MaxChannels) { targetMasterVolume = cmd.volume; }
			else { channels[cmd.channel].targetVolume = cmd.volume; }
		} break;
		case AudioCommandType::SetChannelMute: {
			if (cmd.channel < MaxChannels) { channels[cmd.channel].muted = cmd.flag; }
		} break;
		case AudioCommandType::SetChannelPause: {
			if (cmd.channel < MaxChannels) { channels[cmd.channel].paused = cmd.flag; }
		} break;
		case AudioCommandType::StopChannel: {
			const F32 fadeFrames = Math::Max(1.0f, cmd.fadeSeconds * static_cast<F32>(device.sampleRate));
			for (U32 i = 0; i < MaxClips + MaxStreams; ++i)
			{
				AudioInstance& audio = audioInstances[i];
				if (audio.active.load(std::memory_order_acquire) && audio.channel == cmd.channel && !audio.isStopping)
				{
					audio.isStopping = true;
					audio.isPaused = false;
					audio.targetVolume = 0.0f;
					audio.volumeStepPerFrame = -audio.currentVolume / fadeFrames;
				}
			}
		} break;
		case AudioCommandType::StopAll: {
			const F32 fadeFrames = Math::Max(1.0f, cmd.fadeSeconds * static_cast<F32>(device.sampleRate));
			for (U32 i = 0; i < MaxClips + MaxStreams; ++i)
			{
				AudioInstance& audio = audioInstances[i];
				if (audio.active.load(std::memory_order_acquire) && !audio.isStopping)
				{
					audio.isStopping = true;
					audio.isPaused = false;
					audio.targetVolume = 0.0f;
					audio.volumeStepPerFrame = -audio.currentVolume / fadeFrames;
				}
			}
		} break;
		case AudioCommandType::AddChannelEffect: {
			Channel& channel = channels[cmd.channel];
			U32 channelCount = device.playback.channels;
			U32 sampleRate = device.sampleRate;

			channel.effects |= *cmd.effect.type;

			switch (cmd.effect.type)
			{
			case AudioEffectType::Reverb: {
				channel.reverbParams.roomSize = cmd.effect.reverb.roomSize;
				channel.reverbParams.damping = cmd.effect.reverb.damping;
				channel.reverbParams.wetDryMix = cmd.effect.reverb.wetDryMix;

				for (U32 i = 0; i < MaxClips; ++i)
				{
					AudioInstance& audio = audioInstances[i];

					if (audio.active.load(std::memory_order_acquire) && audio.channel == cmd.channel)
					{
						verblib_set_room_size(&audio.reverb, cmd.effect.reverb.roomSize);
						verblib_set_damping(&audio.reverb, cmd.effect.reverb.damping);

						verblib_set_wet(&audio.reverb, cmd.effect.reverb.wetDryMix);
						verblib_set_dry(&audio.reverb, 1.0f - cmd.effect.reverb.wetDryMix);
					}
				}
			} break;
			case AudioEffectType::Echo: {
				U32 delayFrames = (U32)(cmd.effect.echo.delay * sampleRate);

				ma_delay_config echoConfig = ma_delay_config_init(channelCount, sampleRate, delayFrames, cmd.effect.echo.decay);
				ma_delay_init(&echoConfig, nullptr, &channel.echo);
			} break;
			case AudioEffectType::EQ: {
				ma_peak2_config eqConfig0 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain0, cmd.effect.eq.bandwidth0, cmd.effect.eq.frequencyCenter0);
				ma_peak2_init(&eqConfig0, nullptr, &channel.eq[0]);

				ma_peak2_config eqConfig1 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain1, cmd.effect.eq.bandwidth1, cmd.effect.eq.frequencyCenter1);
				ma_peak2_init(&eqConfig1, nullptr, &channel.eq[1]);

				ma_peak2_config eqConfig2 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain2, cmd.effect.eq.bandwidth2, cmd.effect.eq.frequencyCenter2);
				ma_peak2_init(&eqConfig2, nullptr, &channel.eq[2]);

				ma_peak2_config eqConfig3 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain3, cmd.effect.eq.bandwidth3, cmd.effect.eq.frequencyCenter3);
				ma_peak2_init(&eqConfig3, nullptr, &channel.eq[3]);
			} break;
			case AudioEffectType::Lowpass: {
				ma_lpf_config lpfConfig = ma_lpf_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.lowpass.cutoffFrequency, 2);
				ma_lpf_init(&lpfConfig, &callbacks, &channel.lowpass);
			} break;
			}
		} break;
		case AudioCommandType::RemoveChannelEffect: {
			Channel& channel = channels[cmd.channel];
			channel.effects &= channel.effects & ~*cmd.effect.type;
		} break;
		case AudioCommandType::UpdateChannelEffect: {
			Channel& channel = channels[cmd.channel];
			U32 channelCount = device.playback.channels;
			U32 sampleRate = device.sampleRate;

			switch (cmd.effect.type)
			{
			case AudioEffectType::Reverb: {
				channel.reverbParams.roomSize = cmd.effect.reverb.roomSize;
				channel.reverbParams.damping = cmd.effect.reverb.damping;
				channel.reverbParams.wetDryMix = cmd.effect.reverb.wetDryMix;

				for (U32 i = 0; i < MaxClips; ++i)
				{
					AudioInstance& audio = audioInstances[i];

					if (audio.active.load(std::memory_order_acquire) && audio.channel == cmd.channel)
					{
						verblib_set_room_size(&audio.reverb, cmd.effect.reverb.roomSize);
						verblib_set_damping(&audio.reverb, cmd.effect.reverb.damping);

						verblib_set_wet(&audio.reverb, cmd.effect.reverb.wetDryMix);
						verblib_set_dry(&audio.reverb, 1.0f - cmd.effect.reverb.wetDryMix);
					}
				}
			} break;
			case AudioEffectType::Echo: {
				U32 delayFrames = (U32)(cmd.effect.echo.delay * sampleRate);

				ma_delay_config echoConfig = ma_delay_config_init(channelCount, sampleRate, delayFrames, cmd.effect.echo.decay);
				ma_delay_init(&echoConfig, nullptr, &channel.echo);
			} break;
			case AudioEffectType::EQ: {
				ma_peak2_config eqConfig0 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain0, cmd.effect.eq.bandwidth0, cmd.effect.eq.frequencyCenter0);
				ma_peak2_init(&eqConfig0, nullptr, &channel.eq[0]);

				ma_peak2_config eqConfig1 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain1, cmd.effect.eq.bandwidth1, cmd.effect.eq.frequencyCenter1);
				ma_peak2_init(&eqConfig1, nullptr, &channel.eq[1]);

				ma_peak2_config eqConfig2 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain2, cmd.effect.eq.bandwidth2, cmd.effect.eq.frequencyCenter2);
				ma_peak2_init(&eqConfig2, nullptr, &channel.eq[2]);

				ma_peak2_config eqConfig3 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.eq.gain3, cmd.effect.eq.bandwidth3, cmd.effect.eq.frequencyCenter3);
				ma_peak2_init(&eqConfig3, nullptr, &channel.eq[3]);
			} break;
			case AudioEffectType::Lowpass: {
				ma_lpf_config lpfConfig = ma_lpf_config_init(ma_format_f32, channelCount, sampleRate, cmd.effect.lowpass.cutoffFrequency, 2);
				ma_lpf_init(&lpfConfig, &callbacks, &channel.lowpass);
			} break;
			}
		} break;
		case AudioCommandType::SetListenerTransform: {
			ma_spatializer_listener_set_position(&listener, cmd.position.x, cmd.position.y, cmd.position.z);
			ma_spatializer_listener_set_direction(&listener, cmd.forward.x, cmd.forward.y, cmd.forward.z);
			ma_spatializer_listener_set_world_up(&listener, cmd.up.x, -cmd.up.y, cmd.up.z);
		} break;
		case AudioCommandType::SetClipPosition: {
			AudioInstance& audio = audioInstances[cmd.handle];
			if (audio.active && audio.is3D)
			{
				ma_spatializer_set_position(&audio.spatializer, cmd.position.x, cmd.position.y, cmd.position.z);
				ma_spatializer_set_velocity(&audio.spatializer, cmd.velocity.x, cmd.velocity.y, cmd.velocity.z);
			}
		} break;
		}
	}
}

void Audio::LogCallback(void* pUserData, U32 level, const C* pMessage)
{
	Logger::Debug(pMessage);
}

void Audio::DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, U32 frameCount)
{
	F32* outputBuffer = (F32*)pOutput;

	for (U32 i = 0; i < frameCount * pDevice->playback.channels; ++i)
	{
		outputBuffer[i] = 0.0f;
	}

	frameCount = Math::Min(frameCount, 4096u);

	for (U32 c = 0; c < MaxChannels; ++c)
	{
		if (channels[c].active.load(std::memory_order_relaxed))
		{
			std::memset(channels[c].mixBuffer, 0, frameCount * pDevice->playback.channels * sizeof(F32));
		}
	}

	ProcessAudio(outputBuffer, frameCount);
	ProcessChannels(outputBuffer, frameCount);
	ProcessMaster(outputBuffer, frameCount);
}

void Audio::ProcessAudio(F32* outputBuffer, U32 frameCount)
{
	U32 channelCount = device.playback.channels;

	F32* tempBuffer = scratchTemp;
	F32* tempResampleBuffer = scratchResample;
	F32* spatializedBuffer = scratchSpatial;

	for (U32 i = 0; i < MaxClips + MaxStreams; ++i)
	{
		AudioInstance& audio = audioInstances[i];

		if (audio.active.load(std::memory_order_acquire))
		{
			if (audio.isPaused) { continue; }
			if (audio.channel != MasterChannel && audio.channel < MaxChannels && channels[audio.channel].paused) { continue; }

			U64 framesToMix = 0;
			const U32 srcChannels = Math::Max(1u, audio.channelCount);

			if (audio.pitch == 1.0f)
			{
				ma_data_source_read_pcm_frames(audio.dataSource, tempBuffer, frameCount, &framesToMix);

				if (framesToMix < frameCount)
				{
					if (audio.isLooping && !audio.isStopping)
					{
						ma_data_source_seek_to_pcm_frame(audio.dataSource, 0);

						U64 framesRead2 = 0;
						ma_data_source_read_pcm_frames(audio.dataSource, tempBuffer + (framesToMix * srcChannels), frameCount - framesToMix, &framesRead2);
						framesToMix += framesRead2;
					}
					else if (framesToMix == 0)
					{
						CleanupAudioInstance(audio);
						continue;
					}
				}
			}
			else
			{
				U64 requiredInputFrames = 0;
				ma_resampler_get_required_input_frame_count(&audio.resampler, frameCount, &requiredInputFrames);

				if (requiredInputFrames > 8192) { requiredInputFrames = 8192; }

				U64 inputFramesRead = 0;
				ma_data_source_read_pcm_frames(audio.dataSource, tempResampleBuffer, requiredInputFrames, &inputFramesRead);

				if (inputFramesRead < requiredInputFrames)
				{
					if (audio.isLooping && !audio.isStopping)
					{
						ma_data_source_seek_to_pcm_frame(audio.dataSource, 0);
						U64 secondRead = 0;
						ma_data_source_read_pcm_frames(audio.dataSource, tempResampleBuffer + (inputFramesRead * srcChannels), requiredInputFrames - inputFramesRead, &secondRead);
						inputFramesRead += secondRead;
					}
					else if (inputFramesRead == 0)
					{
						CleanupAudioInstance(audio);
						continue;
					}
				}

				U64 outputFramesGenerated = frameCount;
				ma_resampler_process_pcm_frames(&audio.resampler, tempResampleBuffer, &inputFramesRead, tempBuffer, &outputFramesGenerated);

				framesToMix = outputFramesGenerated;
			}

			if (audio.reverbInitialized && audio.channel != MasterChannel && audio.channel < MaxChannels && (channels[audio.channel].effects & *AudioEffectType::Reverb))
			{
				verblib_process(&audio.reverb, tempBuffer, tempBuffer, static_cast<I32>(framesToMix));
			}

			if (audio.is3D)
			{
				ma_spatializer_process_pcm_frames(&audio.spatializer, &listener, spatializedBuffer, tempBuffer, framesToMix);
			}
			else
			{
				ma_channel_converter_process_pcm_frames(&converter, spatializedBuffer, tempBuffer, framesToMix);
			}

			F32 volumeStep = audio.volumeStepPerFrame;
			if (audio.currentVolume == audio.targetVolume)
			{
				volumeStep = 0.0f;
			}

			F32* targetBuffer = (audio.channel == MasterChannel || audio.channel >= MaxChannels) ? outputBuffer : channels[audio.channel].mixBuffer;

			for (U32 j = 0; j < framesToMix; ++j)
			{
				if (volumeStep != 0.0f)
				{
					audio.currentVolume += volumeStep;

					if ((volumeStep > 0.0f && audio.currentVolume >= audio.targetVolume) ||
						(volumeStep < 0.0f && audio.currentVolume <= audio.targetVolume))
					{
						audio.currentVolume = audio.targetVolume;
						volumeStep = 0.0f;
						audio.volumeStepPerFrame = 0.0f;
					}
				}

				for (U32 c = 0; c < channelCount; ++c)
				{
					targetBuffer[j * channelCount + c] += spatializedBuffer[j * channelCount + c] * audio.currentVolume;
				}
			}

			if (audio.isStopping && audio.currentVolume <= 0.001f)
			{
				CleanupAudioInstance(audio);
			}
		}
	}
}

void Audio::ProcessChannels(F32* outputBuffer, U32 frameCount)
{
	U32 channelCount = device.playback.channels;

	for (U32 c = 0; c < MaxChannels; ++c)
	{
		Channel& channel = channels[c];
		if (channel.active.load(std::memory_order_acquire))
		{
			const F32 effectiveTarget = channel.muted ? 0.0f : channel.targetVolume;
			F32 volumeStep = 0.0f;
			if (channel.currentVolume != effectiveTarget)
			{
				volumeStep = (effectiveTarget - channel.currentVolume) / 1024.0f;
			}

			F32* mixBuf = channel.mixBuffer;

			if (channel.effects & *AudioEffectType::EQ)
			{
				ma_peak2_process_pcm_frames(&channel.eq[0], mixBuf, mixBuf, frameCount);
				ma_peak2_process_pcm_frames(&channel.eq[1], mixBuf, mixBuf, frameCount);
				ma_peak2_process_pcm_frames(&channel.eq[2], mixBuf, mixBuf, frameCount);
				ma_peak2_process_pcm_frames(&channel.eq[3], mixBuf, mixBuf, frameCount);
			}

			if (channel.effects & *AudioEffectType::Echo)
			{
				ma_delay_process_pcm_frames(&channel.echo, mixBuf, mixBuf, frameCount);
			}

			if (channel.effects & *AudioEffectType::Lowpass)
			{
				ma_lpf_process_pcm_frames(&channel.lowpass, mixBuf, mixBuf, frameCount);
			}

			for (U32 j = 0; j < frameCount; ++j)
			{
				if (volumeStep != 0.0f)
				{
					channel.currentVolume += volumeStep;

					if ((volumeStep > 0 && channel.currentVolume > effectiveTarget) ||
						(volumeStep < 0 && channel.currentVolume < effectiveTarget))
					{
						channel.currentVolume = effectiveTarget;
						volumeStep = 0.0f;
					}
				}

				for (U32 ch = 0; ch < channelCount; ++ch)
				{
					outputBuffer[j * channelCount + ch] += mixBuf[j * channelCount + ch] * channel.currentVolume;
				}
			}
		}
	}
}

void Audio::ProcessMaster(F32* outputBuffer, U32 frameCount)
{
	U32 channelCount = device.playback.channels;

	F32 volumeStep = 0.0f;
	if (currentMasterVolume != targetMasterVolume)
	{
		volumeStep = (targetMasterVolume - currentMasterVolume) / 4800.0f;
	}

	for (U32 j = 0; j < frameCount; ++j)
	{
		if (volumeStep != 0.0f)
		{
			currentMasterVolume += volumeStep;

			if ((volumeStep > 0 && currentMasterVolume > targetMasterVolume) ||
				(volumeStep < 0 && currentMasterVolume < targetMasterVolume))
			{
				currentMasterVolume = targetMasterVolume;
				volumeStep = 0.0f;
			}
		}

		F32 peak = 0.0f;

		for (U32 c = 0; c < channelCount; ++c)
		{
			F32 absSample = Math::Abs(outputBuffer[j * channelCount + c]);

			if (absSample > peak) { peak = absSample; }
		}

		if (peak > envelope) { envelope = attackCoeff * envelope + (1.0f - attackCoeff) * peak; }
		else { envelope = releaseCoeff * envelope; }

		F32 gain = 1.0f;
		if (envelope > ceilingLinear) { gain = ceilingLinear / envelope; }

		for (U32 c = 0; c < device.playback.channels; ++c)
		{
			outputBuffer[j * channelCount + c] *= gain * currentMasterVolume;
		}
	}
}

bool Audio::ValidPlaybackHandle(PlaybackHandle handle)
{
	return handle < (MaxClips + MaxStreams);
}

bool Audio::ValidChannelHandle(ChannelHandle handle)
{
	return handle < MaxChannels;
}

PlaybackHandle Audio::Play(std::shared_ptr<AudioClip> clip, AudioClipConfig config)
{
	if (!clip) { return U32_MAX; }

	F32 finalVolume = config.volume;
	if (config.volumeVariance > 0.0f)
	{
		finalVolume += Random::FloatSigned() * config.volumeVariance;
	}
	finalVolume = Math::Clamp(finalVolume, 0.0f, 4.0f);

	F32 finalPitch = config.pitch;
	if (config.pitchVariance > 0.0f)
	{
		finalPitch += Random::FloatSigned() * config.pitchVariance;
	}
	finalPitch = Math::Clamp(finalPitch, 0.1f, 4.0f);

	AudioCommand cmd{};
	cmd.type = AudioCommandType::PlayClip;
	cmd.clip = clip.get();
	cmd.channel = config.channel;
	cmd.volume = finalVolume;
	cmd.pitch = finalPitch;
	cmd.fadeSeconds = Math::Max(0.0f, config.fadeInSeconds);
	cmd.loop = config.loop;
	cmd.is3D = config.is3D;
	cmd.minDistance = config.minDistance;
	cmd.maxDistance = config.maxDistance;
	cmd.rolloff = config.rolloff;
	cmd.stream = clip->isStream;
	cmd.handle = U32_MAX;

	U32 i = clip->isStream ? MaxClips : 0;
	U32 end = MaxClips + (clip->isStream ? MaxStreams : 0);

	for (; i < end; ++i)
	{
		bool expected = false;
		if (audioInstances[i].inUse.compare_exchange_strong(expected, true, std::memory_order_acquire))
		{
			audioInstances[i].clipRef = Move(clip);
			cmd.handle = i;
			break;
		}
	}

	if (cmd.handle == U32_MAX) { return U32_MAX; }

	commandQueue.Push(cmd);

	return cmd.handle;
}

void Audio::Stop(PlaybackHandle handle, F32 fadeOutSeconds)
{
	if (!ValidPlaybackHandle(handle)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::StopClip;
	cmd.handle = handle;
	cmd.fadeSeconds = Math::Max(0.0f, fadeOutSeconds);

	commandQueue.Push(cmd);
}

void Audio::Pause(PlaybackHandle handle)
{
	if (!ValidPlaybackHandle(handle)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::PauseClip;
	cmd.handle = handle;
	commandQueue.Push(cmd);
}

void Audio::Resume(PlaybackHandle handle)
{
	if (!ValidPlaybackHandle(handle)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::ResumeClip;
	cmd.handle = handle;
	commandQueue.Push(cmd);
}

bool Audio::IsPlaying(PlaybackHandle handle)
{
	if (!ValidPlaybackHandle(handle)) { return false; }
	const AudioInstance& inst = audioInstances[handle];
	return inst.active.load(std::memory_order_acquire) && !inst.isStopping;
}

void Audio::SetClipVolume(PlaybackHandle handle, F32 volume, F32 fadeSeconds)
{
	if (!ValidPlaybackHandle(handle)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetClipVolume;
	cmd.handle = handle;
	cmd.volume = Math::Clamp(volume, 0.0f, 4.0f);
	cmd.fadeSeconds = Math::Max(0.0f, fadeSeconds);

	commandQueue.Push(cmd);
}

void Audio::SetClipPitch(PlaybackHandle handle, F32 pitch)
{
	if (!ValidPlaybackHandle(handle)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetClipPitch;
	cmd.handle = handle;
	cmd.pitch = Math::Clamp(pitch, 0.1f, 4.0f);

	commandQueue.Push(cmd);
}

PlaybackHandle Audio::PlayMusic(std::shared_ptr<AudioClip> clip, F32 fadeSeconds, F32 volume)
{
	if (!clip) { return U32_MAX; }

	// If the exact same track is already playing, just smoothly adjust its volume
	if (activeMusicHandle != U32_MAX && activeMusicClip == clip.get() && IsPlaying(activeMusicHandle))
	{
		SetClipVolume(activeMusicHandle, volume, fadeSeconds);
		return activeMusicHandle;
	}

	if (activeMusicHandle != U32_MAX)
	{
		Stop(activeMusicHandle, fadeSeconds);
	}

	AudioClipConfig cfg{};
	cfg.channel = musicChannel;
	cfg.volume = volume;
	cfg.fadeInSeconds = fadeSeconds;
	cfg.loop = true;
	cfg.is3D = false;

	AudioClip* rawPtr = clip.get();
	PlaybackHandle h = Play(Move(clip), cfg);
	if (h != U32_MAX)
	{
		activeMusicHandle = h;
		activeMusicClip = rawPtr;
	}
	return h;
}

void Audio::StopMusic(F32 fadeSeconds)
{
	if (activeMusicHandle != U32_MAX)
	{
		Stop(activeMusicHandle, fadeSeconds);
		activeMusicHandle = U32_MAX;
		activeMusicClip = nullptr;
	}
}

PlaybackHandle Audio::ActiveMusicHandle() { return activeMusicHandle; }
ChannelHandle Audio::MusicChannel() { return musicChannel; }
ChannelHandle Audio::SFXChannel() { return sfxChannel; }
ChannelHandle Audio::AmbientChannel() { return ambientChannel; }
ChannelHandle Audio::UIChannel() { return uiChannel; }

void Audio::SetMasterVolume(F32 volume)
{
	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetChannelVolume;
	cmd.channel = MasterChannel;
	cmd.volume = Math::Clamp(volume, 0.0f, 2.0f);
	commandQueue.Push(cmd);
}

F32 Audio::GetMasterVolume()
{
	return targetMasterVolume;
}

void Audio::SetChannelVolume(ChannelHandle channel, F32 volume)
{
	if (channel != MasterChannel && !ValidChannelHandle(channel)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetChannelVolume;
	cmd.channel = channel;
	cmd.volume = Math::Clamp(volume, 0.0f, 2.0f);

	commandQueue.Push(cmd);
}

F32 Audio::GetChannelVolume(ChannelHandle channel)
{
	if (channel == MasterChannel) { return targetMasterVolume; }
	if (!ValidChannelHandle(channel)) { return 1.0f; }
	return channels[channel].targetVolume;
}

void Audio::SetChannelMuted(ChannelHandle channel, bool muted)
{
	if (!ValidChannelHandle(channel)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetChannelMute;
	cmd.channel = channel;
	cmd.flag = muted;
	commandQueue.Push(cmd);
}

bool Audio::IsChannelMuted(ChannelHandle channel)
{
	if (!ValidChannelHandle(channel)) { return false; }
	return channels[channel].muted;
}

void Audio::PauseChannel(ChannelHandle channel)
{
	if (!ValidChannelHandle(channel)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetChannelPause;
	cmd.channel = channel;
	cmd.flag = true;
	commandQueue.Push(cmd);
}

void Audio::ResumeChannel(ChannelHandle channel)
{
	if (!ValidChannelHandle(channel)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetChannelPause;
	cmd.channel = channel;
	cmd.flag = false;
	commandQueue.Push(cmd);
}

void Audio::StopChannel(ChannelHandle channel, F32 fadeOutSeconds)
{
	if (!ValidChannelHandle(channel)) { return; }
	AudioCommand cmd{};
	cmd.type = AudioCommandType::StopChannel;
	cmd.channel = channel;
	cmd.fadeSeconds = Math::Max(0.0f, fadeOutSeconds);
	commandQueue.Push(cmd);
}

void Audio::StopAll(F32 fadeOutSeconds)
{
	AudioCommand cmd{};
	cmd.type = AudioCommandType::StopAll;
	cmd.fadeSeconds = Math::Max(0.0f, fadeOutSeconds);
	commandQueue.Push(cmd);
	activeMusicHandle = U32_MAX;
	activeMusicClip = nullptr;
}

void Audio::AddChannelEffect(ChannelHandle channel, EffectConfig config)
{
	if (!ValidChannelHandle(channel)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::AddChannelEffect;
	cmd.channel = channel;
	cmd.effect = config;

	commandQueue.Push(cmd);
}

void Audio::RemoveChannelEffect(ChannelHandle channel, AudioEffectType type)
{
	if (!ValidChannelHandle(channel)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::RemoveChannelEffect;
	cmd.channel = channel;
	cmd.effect = { type };

	commandQueue.Push(cmd);
}

void Audio::UpdateChannelEffect(ChannelHandle channel, EffectConfig config)
{
	if (!ValidChannelHandle(channel)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::UpdateChannelEffect;
	cmd.channel = channel;
	cmd.effect = config;

	commandQueue.Push(cmd);
}

void Audio::SetListener(const Vector3& position, const Vector3& forward, const Vector3& up)
{
	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetListenerTransform;
	cmd.position = position;
	cmd.forward = forward;
	cmd.up = up;

	commandQueue.Push(cmd);
}

void Audio::SetClipPosition(PlaybackHandle handle, const Vector3& position, const Vector3& velocity)
{
	if (!ValidPlaybackHandle(handle)) { return; }

	AudioCommand cmd{};
	cmd.type = AudioCommandType::SetClipPosition;
	cmd.handle = handle;
	cmd.position = position;
	cmd.velocity = velocity;

	commandQueue.Push(cmd);
}

ChannelHandle Audio::CreateChannel(const String& name)
{
	if (ChannelHandle* existing = channelRegistry.Get(name)) { return *existing; }

	U32 index = U32_MAX;
	for (U32 i = 0; i < MaxChannels; ++i)
	{
		bool expected = false;
		if (channels[i].active.compare_exchange_strong(expected, true, std::memory_order_acquire))
		{
			index = i;
			break;
		}
	}

	if (index == U32_MAX) { return U32_MAX; }

	Channel& channel = Audio::channels[index];
	U32 channelCount = device.playback.channels;
	U32 sampleRate = device.sampleRate;

	ma_lpf_config lpfConfig = ma_lpf_config_init(ma_format_f32, channelCount, sampleRate, DefaultLowpass.lowpass.cutoffFrequency, 2);
	ma_lpf_init(&lpfConfig, &callbacks, &channel.lowpass);

	U32 delayFrames = (U32)(DefaultEcho.echo.delay * sampleRate);
	ma_delay_config echoConfig = ma_delay_config_init(channelCount, sampleRate, delayFrames, DefaultEcho.echo.decay);
	ma_delay_init(&echoConfig, &callbacks, &channel.echo);

	ma_peak2_config eqConfig0 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, DefaultEQ.eq.gain0, DefaultEQ.eq.bandwidth0, DefaultEQ.eq.frequencyCenter0);
	ma_peak2_init(&eqConfig0, nullptr, &channel.eq[0]);

	ma_peak2_config eqConfig1 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, DefaultEQ.eq.gain1, DefaultEQ.eq.bandwidth1, DefaultEQ.eq.frequencyCenter1);
	ma_peak2_init(&eqConfig1, nullptr, &channel.eq[1]);

	ma_peak2_config eqConfig2 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, DefaultEQ.eq.gain2, DefaultEQ.eq.bandwidth2, DefaultEQ.eq.frequencyCenter2);
	ma_peak2_init(&eqConfig2, nullptr, &channel.eq[2]);

	ma_peak2_config eqConfig3 = ma_peak2_config_init(ma_format_f32, channelCount, sampleRate, DefaultEQ.eq.gain3, DefaultEQ.eq.bandwidth3, DefaultEQ.eq.frequencyCenter3);
	ma_peak2_init(&eqConfig3, nullptr, &channel.eq[3]);

	std::memset(channel.mixBuffer, 0, sizeof(channel.mixBuffer));

	channel.targetVolume = 1.0f;
	channel.currentVolume = 1.0f;
	channel.effects = *AudioEffectType::None;

	channelRegistry[name] = index;
	return index;
}

ChannelHandle Audio::GetChannel(const String& name)
{
	if (ChannelHandle* existing = channelRegistry.Get(name))
	{
		return *existing;
	}
	return MasterChannel;
}

void Audio::CleanupAudioInstance(AudioInstance& audio)
{
	audio.active.store(false, std::memory_order_release);

	if (audio.dataSource != nullptr)
	{
		if (audio.isStream)
		{
			ma_decoder_uninit(&audio.decoder);
		}

		audio.dataSource = nullptr;
	}

	ma_resampler_uninit(&audio.resampler, &callbacks);

	if (audio.is3D)
	{
		ma_spatializer_uninit(&audio.spatializer, &callbacks);
		audio.is3D = false;
	}

	audio.reverbInitialized = false;
	audio.pendingRelease.store(true, std::memory_order_release);
}

void Audio::ChangeDevice(const U32& inputDeviceId, const U32& outputDeviceId)
{
	ma_device_uninit(&device);

	deviceConfig.capture.pDeviceID = inputDeviceId == U32_MAX ? nullptr : &inputDevices[inputDeviceId].id;
	deviceConfig.playback.pDeviceID = outputDeviceId == U32_MAX ? nullptr : &outputDevices[outputDeviceId].id;

	if (ma_device_init(&context, &deviceConfig, &device) != MA_SUCCESS)
	{
		Logger::Fatal("Failed To Reinitialize Audio Hardware Device!");
		return;
	}

	if (ma_device_start(&device) != MA_SUCCESS)
	{
		Logger::Fatal("Failed To Restart Audio Device!");
	}
}