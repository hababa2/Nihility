#include "PauseMenu.hpp"

#include "Nihility.hpp"
#include "Core/Events.hpp"
#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Settings.hpp"
#include "Core/SaveSystem.hpp"
#include "Core/DevConsole.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Audio.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Rendering/UI.hpp"
#include "Rendering/UILanguage.hpp"
#include "Resources/Scene.hpp"
#include "Components/Registry.hpp"

#include <cstdio>

namespace
{
	constexpr U32 FpsCapOptions[] = { 60, 90, 120, 144, 165, 240 };

	bool gInitialized = false;
	bool gEnabled = true;
	bool gOpen = false;
	bool gPauseAudio = true;
	bool gPausedWorldAudio = false;
	bool gMutedBeforePause = false;
	F32 gVolumeBeforeMute = 1.0f;

	ButtonCode gToggleKey = ButtonCode::Escape;
	ButtonCode gToggleGamepad = ButtonCode::GamepadMenu;
	String gCustomLayoutPath;

	PauseMenuCallbacks gCallbacks{};
	bool gCallbacksProjectScoped = false;

	UIDocument gDoc{};
	String gRebindingAction;
	U32 gRebindingIndex = 0;

	void SetSubtreeZIndex(Entity root, U32& nextZ)
	{
		if (!root.Valid() || !Registry::IsAlive(root.Id())) { return; }
		if (Registry::HasComponent<UIRect>(root.Id()))
		{
			Registry::GetComponent<UIRect>(root.Id()).zIndex = nextZ++;
		}
		if (Registry::GetSet<UIHierarchy>().Has(root.Id()))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(root.Id()).children)
			{
				SetSubtreeZIndex(child, nextZ);
			}
		}
	}

	String ResolvePauseLayoutPath()
	{
		if (!gCustomLayoutPath.Empty())
		{
			return gCustomLayoutPath;
		}
		Path projectOverride = FileIO::ResolvePath("assets://ui/pause_menu.nhui");
		if (!projectOverride.Empty() && FileSystem::IsFile(projectOverride))
		{
			return "assets://ui/pause_menu.nhui";
		}
		Path projectCompiled = FileIO::ResolvePath("assets://ui/pause_menu.nhuib");
		if (!projectCompiled.Empty() && FileSystem::IsFile(projectCompiled))
		{
			return "assets://ui/pause_menu.nhui";
		}
		return "engine://ui/pause_menu.nhui";
	}

	void SetStatusMessage(StringView msg)
	{
		if (gDoc.Valid() && gDoc.Has("pauseStatus"))
		{
			gDoc.SetText("pauseStatus", String(msg));
		}
	}

	void RefreshSettingsWidgets()
	{
		if (!gDoc.Valid()) { return; }

		const F32 master = Audio::GetMasterVolume();
		const F32 music = Audio::GetChannelVolume(Audio::MusicChannel());
		const F32 sfx = Audio::GetChannelVolume(Audio::SFXChannel());

		if (gDoc.Has("masterVol")) { gDoc.SetSlider("masterVol", master); }
		if (gDoc.Has("musicVol"))  { gDoc.SetSlider("musicVol", music); }
		if (gDoc.Has("sfxVol"))    { gDoc.SetSlider("sfxVol", sfx); }

		C buf[64]{};
		if (gDoc.Has("masterVolLabel"))
		{
			std::snprintf(buf, sizeof(buf), "Master Volume: %d%%", static_cast<I32>(master * 100.0f + 0.5f));
			gDoc.SetText("masterVolLabel", buf);
		}
		if (gDoc.Has("musicVolLabel"))
		{
			std::snprintf(buf, sizeof(buf), "Music Volume: %d%%", static_cast<I32>(music * 100.0f + 0.5f));
			gDoc.SetText("musicVolLabel", buf);
		}
		if (gDoc.Has("sfxVolLabel"))
		{
			std::snprintf(buf, sizeof(buf), "SFX Volume: %d%%", static_cast<I32>(sfx * 100.0f + 0.5f));
			gDoc.SetText("sfxVolLabel", buf);
		}
		if (gDoc.Has("muteAll"))
		{
			gDoc.SetCheckbox("muteAll", master <= 0.001f);
		}
		if (gDoc.Has("fullscreenToggle"))
		{
			gDoc.SetCheckbox("fullscreenToggle", Settings::Fullscreen());
		}
		if (gDoc.Has("fpsCapLabel"))
		{
			std::snprintf(buf, sizeof(buf), "%u FPS", Settings::TargetFramerate());
			gDoc.SetText("fpsCapLabel", buf);
		}
	}

	void RebuildControlsList()
	{
		if (!gDoc.Valid() || !gDoc.Has("controlsScroll")) { return; }
		Entity content = gDoc.GetContent("controlsScroll");
		if (!content.Valid() || !Registry::IsAlive(content.Id())) { return; }

		UI::DestroyChildren(content);

		const Vector<InputActionMap>& actions = Input::GetActionMaps();
		if (actions.Empty())
		{
			Entity emptyLbl = UI::CreateText(
				{ { 0_px, 0_px }, { 100_pw, 24_px } },
				"No input actions configured.",
				12_px, true, true, { 0.60f, 0.64f, 0.72f, 1.0f }, content
			);
			emptyLbl.AddComponent<NoSerialization>();
			return;
		}

		for (U32 i = 0; i < static_cast<U32>(actions.Size()); ++i)
		{
			const InputActionMap& action = actions[i];
			Entity row = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 28_px } }, content);
			row.AddComponent<NoSerialization>();

			Entity nameText = UI::CreateText(
				{ { 0_px, 0_px }, { 54_pw, 28_px } },
				action.name,
				13_px, true, false, { 0.90f, 0.92f, 0.96f, 1.0f }, row
			);
			nameText.AddComponent<NoSerialization>();
			nameText.AddComponent<UIIgnoreHitTest>();

			const bool isCapturingThis = Input::IsRebindCaptureActive() && gRebindingAction == action.name;
			String bindingLabel = isCapturingThis
				? String("Press key...")
				: String(Input::GetActionBindingDisplayName(action.name.View(), 0));
			if (bindingLabel.Empty()) { bindingLabel = "(Unbound)"; }

			const Color btnBg = isCapturingThis
				? Color{ 0.30f, 0.58f, 0.90f, 1.0f }
				: Color{ 0.14f, 0.15f, 0.19f, 1.0f };

			Button bindBtn = UI::CreateButton(
				{ { 56_pw, 1_px }, { 42_pw, 26_px } },
				bindingLabel, btnBg, row, true, true
			);
			bindBtn.entity.AddComponent<NoSerialization>();

			String actionId("Pause_Rebind_");
			actionId.Append(i);
			bindBtn.interactable.onClickName = actionId;

			String capturedName = action.name;
			gDoc.Bind(actionId, [capturedName]() {
				gRebindingAction = capturedName;
				gRebindingIndex = 0;
				Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
				if (gDoc.Has("rebindPrompt"))
				{
					String prompt("Press a key or gamepad button for '");
					prompt.Append(capturedName, "' (Esc cancels)...");
					gDoc.SetText("rebindPrompt", prompt);
				}
				RebuildControlsList();
			});
		}

		// Ensure newly created rows inherit the pause menu's high Z-order
		U32 zBase = 550;
		SetSubtreeZIndex(content, zBase);
	}

	void CycleFpsCap(I32 dir)
	{
		const U32 cur = Settings::TargetFramerate();
		constexpr I32 count = static_cast<I32>(CountOf(FpsCapOptions));
		I32 bestIdx = 2; // 120 default
		for (I32 i = 0; i < count; ++i)
		{
			if (FpsCapOptions[i] == cur) { bestIdx = i; break; }
			if (FpsCapOptions[i] > cur) { bestIdx = i; break; }
		}
		const I32 nextIdx = (bestIdx + dir + count) % count;
		Settings::SetTargetFramerate(FpsCapOptions[nextIdx]);
		RefreshSettingsWidgets();
	}

	void BindDocumentActions()
	{
		gDoc.Bind("Pause_Resume", []() {
			PauseMenu::Close();
		});

		gDoc.Bind("Pause_QuickSave", []() {
			if (SaveSystem::QuickSave())
			{
				SetStatusMessage("Game saved.");
			}
			else
			{
				SetStatusMessage("Save failed.");
			}
		});

		gDoc.Bind("Pause_QuickLoad", []() {
			if (!SaveSystem::SlotExists("quicksave"))
			{
				SetStatusMessage("No quick save found.");
				return;
			}
			PauseMenu::Close();
			SaveSystem::QuickLoad(true);
		});

		gDoc.Bind("Pause_Restart", []() {
			PauseMenu::Close();
			if (gCallbacks.onRestart)
			{
				gCallbacks.onRestart();
				return;
			}
			std::shared_ptr<Scene> active = SceneManager::GetActiveScene();
			if (active && !active->FilePath().Empty())
			{
				SceneManager::RequestLoadScene(active->FilePath().View());
			}
		});

		gDoc.Bind("Pause_Quit", []() {
			PauseMenu::Close();
			if (gCallbacks.onQuit)
			{
				gCallbacks.onQuit();
				return;
			}
			if (Nihility::IsEditorMode())
			{
				SceneManager::StopPlaying();
			}
			else
			{
				Platform::Close();
			}
		});

		gDoc.Bind("Pause_MasterVol", []() {
			if (!gDoc.Has("masterVol")) { return; }
			const F32 v = gDoc.GetSlider("masterVol");
			Audio::SetMasterVolume(v);
			if (v > 0.001f) { gVolumeBeforeMute = v; }
			RefreshSettingsWidgets();
		});

		gDoc.Bind("Pause_MusicVol", []() {
			if (!gDoc.Has("musicVol")) { return; }
			Audio::SetChannelVolume(Audio::MusicChannel(), gDoc.GetSlider("musicVol"));
			RefreshSettingsWidgets();
		});

		gDoc.Bind("Pause_SfxVol", []() {
			if (!gDoc.Has("sfxVol")) { return; }
			Audio::SetChannelVolume(Audio::SFXChannel(), gDoc.GetSlider("sfxVol"));
			RefreshSettingsWidgets();
		});

		gDoc.Bind("Pause_MuteAll", []() {
			if (!gDoc.Has("muteAll")) { return; }
			const bool mute = gDoc.GetCheckbox("muteAll");
			if (mute)
			{
				const F32 cur = Audio::GetMasterVolume();
				if (cur > 0.001f) { gVolumeBeforeMute = cur; }
				Audio::SetMasterVolume(0.0f);
			}
			else
			{
				Audio::SetMasterVolume(gVolumeBeforeMute > 0.001f ? gVolumeBeforeMute : 1.0f);
			}
			RefreshSettingsWidgets();
		});

		gDoc.Bind("Pause_Fullscreen", []() {
			if (!gDoc.Has("fullscreenToggle")) { return; }
			Platform::SetFullscreen(gDoc.GetCheckbox("fullscreenToggle"));
		});

		gDoc.Bind("Pause_FpsPrev", []() { CycleFpsCap(-1); });
		gDoc.Bind("Pause_FpsNext", []() { CycleFpsCap(1); });

		gDoc.Bind("Pause_SaveSettings", []() {
			Settings::Save();
			Input::SaveUserBindings();
			SetStatusMessage("Settings saved.");
		});

		gDoc.Bind("Pause_ResetControls", []() {
			Input::ResetAllToDefaults();
			Input::SaveUserBindings();
			RebuildControlsList();
			if (gDoc.Has("rebindPrompt"))
			{
				gDoc.SetText("rebindPrompt", "Controls reset to defaults.");
			}
		});
	}

	void PauseWorldAudioBuses(bool pause)
	{
		if (pause)
		{
			if (!gPausedWorldAudio)
			{
				Audio::PauseChannel(Audio::MusicChannel());
				Audio::PauseChannel(Audio::SFXChannel());
				Audio::PauseChannel(Audio::AmbientChannel());
				gPausedWorldAudio = true;
			}
		}
		else
		{
			if (gPausedWorldAudio)
			{
				Audio::ResumeChannel(Audio::MusicChannel());
				Audio::ResumeChannel(Audio::SFXChannel());
				Audio::ResumeChannel(Audio::AmbientChannel());
				gPausedWorldAudio = false;
			}
		}
	}
}

void PauseMenu::Initialize()
{
	if (gInitialized) { return; }
	gInitialized = true;
	gEnabled = true;
	gOpen = false;
	gPausedWorldAudio = false;
	gRebindingAction.Clear();
}

void PauseMenu::Shutdown()
{
	if (!gInitialized) { return; }
	Close();
	ClearCallbacks();
	gCustomLayoutPath.Clear();
	gInitialized = false;
}

void PauseMenu::SetEnabled(bool enabled)
{
	gEnabled = enabled;
	if (!gEnabled && gOpen)
	{
		Close();
	}
}

bool PauseMenu::IsEnabled()
{
	return gEnabled;
}

bool PauseMenu::IsOpen()
{
	return gOpen;
}

void PauseMenu::SetLayoutPath(StringView virtualPath)
{
	gCustomLayoutPath = String(virtualPath);
}

String PauseMenu::GetLayoutPath()
{
	return ResolvePauseLayoutPath();
}

void PauseMenu::SetToggleKey(ButtonCode key)
{
	gToggleKey = key;
}

void PauseMenu::SetToggleGamepadButton(ButtonCode button)
{
	gToggleGamepad = button;
}

void PauseMenu::SetPauseAudio(bool pauseWorldAudio)
{
	gPauseAudio = pauseWorldAudio;
}

bool PauseMenu::DoesPauseAudio()
{
	return gPauseAudio;
}

void PauseMenu::SetCallbacks(PauseMenuCallbacks&& callbacks, bool isProjectScoped)
{
	gCallbacks = Move(callbacks);
	gCallbacksProjectScoped = isProjectScoped;
}

void PauseMenu::ClearCallbacks()
{
	gCallbacks = {};
	gCallbacksProjectScoped = false;
}

void PauseMenu::UnloadModuleCallbacks(void* nativeModuleHandle)
{
	if (gCallbacksProjectScoped)
	{
		ClearCallbacks();
		return;
	}
	if (!nativeModuleHandle) { return; }

	const HMODULE targetModule = static_cast<HMODULE>(nativeModuleHandle);
	auto ClearIfOwned = [targetModule](Function<void()>& fn) {
		const void* addr = fn.CodeAddress();
		if (!addr) { return; }
		HMODULE ownerModule = nullptr;
		if (GetModuleHandleExW(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(addr),
			&ownerModule) && ownerModule == targetModule)
		{
			fn = {};
		}
	};

	ClearIfOwned(gCallbacks.onOpen);
	ClearIfOwned(gCallbacks.onClose);
	ClearIfOwned(gCallbacks.onRestart);
	ClearIfOwned(gCallbacks.onQuit);
}

void PauseMenu::Open()
{
	if (!gEnabled || gOpen) { return; }
	if (SceneManager::CurrentState() == EngineState::Editor) { return; }

	gOpen = true;
	gRebindingAction.Clear();
	SceneManager::SetState(EngineState::Paused);

	if (gPauseAudio)
	{
		PauseWorldAudioBuses(true);
	}

	const String layoutPath = ResolvePauseLayoutPath();
	gDoc = UILayout::Load(layoutPath.View(), {}, true);
	if (gDoc.Valid())
	{
		U32 zBase = 500;
		for (Entity root : gDoc.Roots())
		{
			SetSubtreeZIndex(root, zBase);
		}
		BindDocumentActions();
		RefreshSettingsWidgets();
		RebuildControlsList();

		gDoc.SetReloadCallback([](UIDocument&) {
			U32 z = 500;
			for (Entity root : gDoc.Roots()) { SetSubtreeZIndex(root, z); }
			BindDocumentActions();
			RefreshSettingsWidgets();
			RebuildControlsList();
		});
	}
	else
	{
		Logger::Warn("PauseMenu: failed to load layout '", layoutPath, "'");
	}

	Events::Emit(GamePausedEvent{});
	if (gCallbacks.onOpen) { gCallbacks.onOpen(); }
}

void PauseMenu::Close()
{
	if (!gOpen) { return; }
	gOpen = false;

	if (Input::IsRebindCaptureActive() && !gRebindingAction.Empty())
	{
		Input::CancelRebindCapture();
	}
	gRebindingAction.Clear();

	gDoc.Destroy();

	if (gPausedWorldAudio)
	{
		PauseWorldAudioBuses(false);
	}

	if (SceneManager::CurrentState() == EngineState::Paused)
	{
		SceneManager::SetState(EngineState::Playing);
	}

	Events::Emit(GameResumedEvent{});
	if (gCallbacks.onClose) { gCallbacks.onClose(); }
}

void PauseMenu::Toggle()
{
	if (gOpen) { Close(); }
	else { Open(); }
}

void PauseMenu::Update()
{
	if (!gInitialized) { return; }

	const EngineState state = SceneManager::CurrentState();

	// If we left play mode (e.g. Editor Stop button), cleanly tear down the pause menu
	if (state == EngineState::Editor)
	{
		if (gOpen)
		{
			gOpen = false;
			gRebindingAction.Clear();
			gDoc.Destroy();
			if (gPausedWorldAudio) { PauseWorldAudioBuses(false); }
		}
		return;
	}

	// Poll active key rebinding inside the Controls tab
	if (gOpen && !gRebindingAction.Empty())
	{
		InputCaptureResult res{};
		if (Input::PollRebindCapture(res))
		{
			if (res.captured && !res.cancelled && !res.isAxis)
			{
				const InputActionMap* existing = Input::FindActionMap(gRebindingAction.View());
				if (existing && !existing->bindings.Empty())
				{
					Input::ReplaceActionBinding(gRebindingAction.View(), gRebindingIndex, res.button);
				}
				else
				{
					Input::BindAction(gRebindingAction.View(), res.button);
				}
				Input::SaveUserBindings();
				if (gDoc.Has("rebindPrompt"))
				{
					String msg("Bound '");
					msg.Append(gRebindingAction, "' to ", Input::ButtonCodeToName(res.button));
					gDoc.SetText("rebindPrompt", msg);
				}
			}
			else if (res.cancelled && gDoc.Has("rebindPrompt"))
			{
				gDoc.SetText("rebindPrompt", "Rebind cancelled.");
			}
			gRebindingAction.Clear();
			RebuildControlsList();
		}
		return;
	}

	if (!gEnabled) { return; }
	if (DevConsole::IsOpen() || UI::HasTextFocus() || SceneManager::IsTransitioning()) { return; }

	const bool togglePressed =
		(gToggleKey != ButtonCode::COUNT && Input::OnButtonDown(gToggleKey)) ||
		(gToggleGamepad != ButtonCode::COUNT && Input::OnButtonDown(gToggleGamepad));

	if (togglePressed)
	{
		Toggle();
	}
}

