#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Platform/Input.hpp"

struct NH_API PauseMenuCallbacks
{
	Function<void()> onOpen;
	Function<void()> onClose;
	Function<void()> onRestart;
	Function<void()> onQuit;
};

class NH_API PauseMenu
{
public:
	static void Initialize();
	static void Shutdown();
	static void Update();

	// Enable/disable automatic in-game pause menu toggling (enabled by default)
	static void SetEnabled(bool enabled);
	static bool IsEnabled();

	// Programmatic open / close / toggle
	static void Open();
	static void Close();
	static void Toggle();
	static bool IsOpen();

	// Customize the .nhui layout virtual path (empty = auto: assets://ui/pause_menu.nhui -> engine://ui/pause_menu.nhui)
	static void SetLayoutPath(StringView virtualPath);
	static String GetLayoutPath();

	// Customize toggle inputs (default: Escape + GamepadMenu)
	static void SetToggleKey(ButtonCode key);
	static void SetToggleGamepadButton(ButtonCode button);

	// Control whether opening the pause menu pauses world audio buses (Music/SFX/Ambient; UI bus stays active)
	static void SetPauseAudio(bool pauseWorldAudio);
	static bool DoesPauseAudio();

	// Optional game-specific overrides for Open, Close, Restart, and Quit
	static void SetCallbacks(PauseMenuCallbacks&& callbacks, bool isProjectScoped = true);
	static void ClearCallbacks();

	// Safely unload project-scoped or game-DLL-owned callbacks on hot-reload / project close
	static void UnloadModuleCallbacks(void* nativeModuleHandle);

	STATIC_CLASS(PauseMenu);
};

