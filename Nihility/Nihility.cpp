#include "Nihility.hpp"

#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"
#include "Platform/Audio.hpp"
#include "Platform/DiscordRPC.hpp"
#include "Core/Time.hpp"
#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/CrashHandler.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"
#include "Systems/DevConsole.hpp"
#include "Systems/SaveSystem.hpp"
#include "Systems/Timers.hpp"
#include "Systems/Tween.hpp"
#include "Systems/Coroutines.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Texture.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Animation.hpp"
#include "Rendering/UI.hpp"
#include "Rendering/UILanguage.hpp"
#include "Rendering/PauseMenu.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Rendering/Particles.hpp"
#include "Components/Registry.hpp"
#include "Components/Components.hpp"
#include "Projects/ProjectManager.hpp"
#include "Projects/Project.hpp"


#include <clocale>
#include <thread>
#include <chrono>

enki::TaskScheduler Nihility::scheduler;
EngineLaunchConfig Nihility::config;

bool Nihility::IsEditorMode() { return config.editorMode; }
const EngineEditorHooks& Nihility::EditorHooks() { return config.editorHooks; }

int Nihility::Run(const EngineLaunchConfig& launchConfig)
{
	std::setlocale(LC_ALL, ".UTF8");

	config = launchConfig;
	const String crashAppName = config.editorMode
		? String("Nihility Editor")
		: ConvertString<C>(config.applicationName);
	CrashHandler::Install(crashAppName.View(), true);
	scheduler.Initialize();

	bool fileIOStarted = false;
	auto FailBoot = [&]() -> int
	{
		if (fileIOStarted) { FileIO::Shutdown(); }
		scheduler.WaitforAllAndShutdown();
		return 1;
	};

	if (!Time::Initialize()) { return FailBoot(); }
	if (!Logger::Initialize()) { return FailBoot(); }
	DevConsole::Initialize();
	PauseMenu::Initialize();
	Profiler::Initialize();
	if (!Events::Initialize()) { return FailBoot(); }
	Timers::Initialize();
	Tweens::Initialize();
	Coroutines::Initialize();

	const bool useEditor = config.editorMode;

	String userAppName = useEditor
		? String("Nihility")
		: ConvertString<C>(config.applicationName);

	if (!FileIO::Initialize(userAppName, config.engineRootOverride)) { return FailBoot(); }
	fileIOStarted = true;

	if (!Settings::Initialize()) { return FailBoot(); }
	if (!Input::Initialize()) { return FailBoot(); }
	if (!Platform::Initialize(config.applicationName)) { return FailBoot(); }
	Platform::SetAcceptFileDrops(useEditor);
	if (!Audio::Initialize()) { return FailBoot(); }
	if (!Renderer::Initialize(ConvertString<C>(config.applicationName), config.versionNumber)) { return FailBoot(); }
	if (!Resources::Initialize()) { return FailBoot(); }
	if (!Registry::Initialize()) { return FailBoot(); }
	if (!UI::Initialize()) { return FailBoot(); }
	if (!Physics::Initialize()) { return FailBoot(); }
	if (!AnimationSystem::Initialize()) { return FailBoot(); }
	if (!ParticleSystem::Initialize()) { return FailBoot(); }
	if (!Tilemap::Initialize()) { return FailBoot(); }

	if (useEditor)
	{
		DiscordRPC::Initialize(DiscordRPC::EngineAppId, DiscordRPC::EnginePublicKey);
		SceneManager::state = EngineState::ProjectHub;
		if (config.editorHooks.onInitialize) { config.editorHooks.onInitialize(); }
	}

	Registry::LockEngineComponents();
	Events::LockEngineSubscribers();
	if (!Registry::CompileComponentGraph()) { return FailBoot(); }

	if (useEditor)
	{
		if (!config.startupProjectPath.Empty())
		{
			ProjectManager::Open(config.startupProjectPath);
		}
	}
	else
	{
		const bool opened = !config.startupProjectPath.Empty()
			? ProjectManager::Open(config.startupProjectPath)
			: ProjectManager::OpenBundled();

		if (!opened)
		{
			Shutdown();
			return 1;
		}
	}

	bool render = true;
	while (Platform::running)
	{
		render = true;

		Time::Update();
		Profiler::BeginCPUFrame();

		{
			NH_PROFILE_CPU_SCOPE("Platform & Input", ProfilerColors::Turquoise);
			Platform::Update();
			if (!IsEditorMode())
			{
				Vector4 area = Renderer::RenderArea();
				Input::SetMouseOffset(area.x, area.y);
			}
			else
			{
				Input::SetMouseOffset(0.0f, 0.0f);
			}
			Input::Update();
			DevConsole::UpdateInput();
			Profiler::UpdateInput();
		}

		if (Input::OnButtonDown(ButtonCode::F11))
		{
			Platform::SetFullscreen(!Settings::Fullscreen());
		}

		if (!UI::HasTextFocus() && Input::OnButtonDown(ButtonCode::F4))
		{
			DebugDraw::SetEnabled(!DebugDraw::IsEnabled());
		}

		PauseMenu::Update();

		{
			NH_PROFILE_CPU_SCOPE("HotReload & Transitions", ProfilerColors::Silver);
			ProjectManager::ProcessPendingTransition();
			if (useEditor && config.editorHooks.onProcessPendingTransition)
			{
				config.editorHooks.onProcessPendingTransition();
			}
			SceneManager::ProcessPendingTransition();
			if (SceneManager::state == EngineState::Playing ||
				(SceneManager::state == EngineState::Editor && SceneManager::IsTransitioning()))
			{
				SceneManager::UpdateTransition(static_cast<F32>(Time::UnscaledDeltaTime()));
			}

			Shader::PollHotReload(0.25);
			UILayout::PollHotReload(0.25);
		}

		const bool isMinimised = Platform::Minimised();
		render = false;
		if (!isMinimised)
		{
			NH_PROFILE_CPU_SCOPE("Render BeginFrame", ProfilerColors::SunFlower);
			render = Renderer::BeginFrame();
		}

		if (useEditor && config.editorHooks.onUpdate)
		{
			NH_PROFILE_CPU_SCOPE("Editor Update", ProfilerColors::Amethyst);
			config.editorHooks.onUpdate();
		}

		bool steppedThisFrame = false;
		if (SceneManager::state == EngineState::Playing)
		{
			if (!SceneManager::ShouldPauseForTransition())
			{
				SaveSystem::AccumulatePlayTime(Time::DeltaTime());
				Time::AccumulateFixedTime(Time::DeltaTime());
				if (Time::ConsumeFixedStep())
				{
					NH_PROFILE_CPU_SCOPE("Fixed Update", ProfilerColors::Carrot);
					do
					{
						Input::BeginFixedStep();
						Registry::FixedUpdate();
						SceneManager::FixedUpdate((F32)Time::FixedDeltaTime());
						Coroutines::FixedUpdate();
						Input::EndFixedStep();
					} while (Time::ConsumeFixedStep());
				}

				{
					NH_PROFILE_CPU_SCOPE("Game Logic", ProfilerColors::Emerald);
					ProjectManager::UpdateGameModule();
					SceneManager::Update();
				}
			}
			else
			{
				Time::ResetFixedAccumulator();
				Input::ClearFixedLatches();
			}
		}
		else if (SceneManager::state == EngineState::Paused)
		{
			if (SceneManager::ConsumeStepFrame())
			{
				steppedThisFrame = true;
				DebugDraw::BeginStepFrame();
				const F32 fixedDt = static_cast<F32>(Time::FixedDeltaTime());
				SaveSystem::AccumulatePlayTime(fixedDt);

				// Temporarily enter Playing so Physics, PlayerController, Scene, Animation, Particles & Camera advance 1 tick
				SceneManager::state = EngineState::Playing;

				{
					NH_PROFILE_CPU_SCOPE("Fixed Update (Step)", ProfilerColors::Carrot);
					Input::BeginFixedStep();
					Registry::FixedUpdate();
					SceneManager::FixedUpdate(fixedDt);
					Coroutines::FixedUpdate();
					Input::EndFixedStep();
				}

				{
					NH_PROFILE_CPU_SCOPE("Game Logic (Step)", ProfilerColors::Emerald);
					ProjectManager::UpdateGameModule();
					SceneManager::Update();
				}
				Registry::SnapshotPreviousTransforms();
			}
			else
			{
				Input::ClearFixedLatches();
			}
		}
		else
		{
			Time::ResetFixedAccumulator();
			Input::ClearFixedLatches();
		}

		{
			NH_PROFILE_CPU_SCOPE("Timers, Tweens & Coroutines", ProfilerColors::Emerald);
			const bool advanceGameplay = (SceneManager::state == EngineState::Playing && !SceneManager::ShouldPauseForTransition());
			const F32 scaledDt = advanceGameplay
				? (steppedThisFrame ? static_cast<F32>(Time::FixedDeltaTime()) : static_cast<F32>(Time::DeltaTime()))
				: 0.0f;
			const F32 unscaledDt = static_cast<F32>(Time::UnscaledDeltaTime());
			Timers::Update(scaledDt, unscaledDt);
			Tweens::Update(scaledDt, unscaledDt);
			Coroutines::Update(scaledDt, unscaledDt);
		}

		{
			NH_PROFILE_CPU_SCOPE("Registry Update", ProfilerColors::PeterRiver);
			Registry::Update();
		}

		if (steppedThisFrame && SceneManager::state == EngineState::Playing)
		{
			SceneManager::state = EngineState::Paused;
		}

		{
			const bool advanceDebugTimers = (SceneManager::state == EngineState::Playing && !SceneManager::ShouldPauseForTransition()) ||
				(SceneManager::state == EngineState::Editor);
			const F32 debugDt = steppedThisFrame ? static_cast<F32>(Time::FixedDeltaTime()) : static_cast<F32>(Time::DeltaTime());
			DebugDraw::FlushAndSubmit(debugDt, advanceDebugTimers);
		}

		{
			NH_PROFILE_CPU_SCOPE("Events & Audio", ProfilerColors::Wisteria);
			Events::Flush();
			Audio::Update();
			DiscordRPC::Update();
		}

		if (render)
		{
			NH_PROFILE_CPU_SCOPE("Render EndFrame", ProfilerColors::Alizarin);
			Renderer::EndFrame();
		}

		Profiler::EndCPUFrame();

		const F64 targetFrameTime = Settings::TargetFrametime();
		if (targetFrameTime > 0.0)
		{
			F64 remainingFrameTime = targetFrameTime - Time::FrameUpTime();
			while (remainingFrameTime > 0.003)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
				remainingFrameTime = targetFrameTime - Time::FrameUpTime();
			}
			while (remainingFrameTime > 0.0)
			{
				_mm_pause();
				remainingFrameTime = targetFrameTime - Time::FrameUpTime();
			}
		}
	}

	Shutdown();
	return 0;
}

void Nihility::Shutdown()
{
	ProjectManager::CloseProject();

	Renderer::Stop();

	if (config.editorMode && config.editorHooks.onShutdown)
	{
		config.editorHooks.onShutdown();
	}

	Tilemap::Shutdown();
	ParticleSystem::Shutdown();
	AnimationSystem::Shutdown();
	Physics::Shutdown();
	Coroutines::Shutdown();
	Tweens::Shutdown();
	Timers::Shutdown();
	UI::Shutdown();
	Registry::Shutdown();
	Resources::Shutdown();
	Audio::Shutdown();
	DiscordRPC::Shutdown();
	PauseMenu::Shutdown();
	Renderer::Shutdown();
	Profiler::Shutdown();
	DevConsole::Shutdown();
	Platform::Shutdown();
	Input::Shutdown();
	Settings::Shutdown();
	Events::Shutdown();
	FileIO::Shutdown();
	Logger::Shutdown();
	Memory::Shutdown();
	Time::Shutdown();

	scheduler.WaitforAllAndShutdown();
}