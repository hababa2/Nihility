#pragma once

#include "Defines.hpp"
#include "Core/Color.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"

enum class ConsoleLogLevel : U8
{
	Trace = 0,
	Debug,
	Info,
	Warn,
	Error,
	Fatal,
	Command,
	Output
};

struct DevConsoleOverlayDrawer
{
	using DrawRectFn    = void(*)(void* ctx, Vector2 pos, Vector2 size, const Color& color, F32 cornerRadius, F32 borderThickness, const Color& borderColor);
	using DrawTextFn    = void(*)(void* ctx, Vector2 pos, Vector2 size, StringView text, F32 fontSize, const Color& color, U8 alignment, bool vCenter);
	using MeasureTextFn = F32(*)(void* ctx, StringView text, F32 fontSize);
	using SetClipFn     = void(*)(void* ctx, Vector2 pos, Vector2 size);
	using ResetClipFn   = void(*)(void* ctx);

	void* ctx = nullptr;
	Vector2 windowSize{ 0.0f, 0.0f };
	DrawRectFn drawRect = nullptr;
	DrawTextFn drawText = nullptr;
	MeasureTextFn measureText = nullptr;
	SetClipFn setClip = nullptr;
	ResetClipFn resetClip = nullptr;
};

using ConsoleCommandCallback = Function<void(const Vector<String>& args)>;

class NH_API DevConsole
{
public:
	static void Initialize();
	static void Shutdown();

	static void SetOpen(bool open);
	static bool IsOpen();
	static void Toggle();

	static bool WantsMouseInput();
	static bool WantsKeyboardInput();

	static void UpdateInput();
	static void RenderOverlay(const DevConsoleOverlayDrawer& drawer);

	// Logging into the console buffer (thread-safe)
	static void PushLog(ConsoleLogLevel level, StringView text);
	static void Print(StringView text);
	static void PrintError(StringView text);
	static void ClearLog();
	static void CopyRecentLogs(Vector<String>& outLines, U64 maxLines = 80);

	// Execute a command line (supports quoted args and ';' separated commands)
	static bool Execute(StringView commandLine);

	// Command registration (set isProjectScoped = true for game module commands)
	static void RegisterCommand(
		StringView name,
		StringView description,
		StringView usage,
		ConsoleCommandCallback callback,
		bool isProjectScoped = false
	);
	static bool UnregisterCommand(StringView name);

	// CVar registration helpers (reading prints value, passing an arg sets value)
	static void RegisterBoolCVar(
		StringView name,
		StringView description,
		Function<bool()> getter,
		Function<void(bool)> setter,
		bool isProjectScoped = false
	);
	static void RegisterIntCVar(
		StringView name,
		StringView description,
		Function<I32()> getter,
		Function<void(I32)> setter,
		bool isProjectScoped = false
	);
	static void RegisterFloatCVar(
		StringView name,
		StringView description,
		Function<F32()> getter,
		Function<void(F32)> setter,
		bool isProjectScoped = false
	);
	static void RegisterStringCVar(
		StringView name,
		StringView description,
		Function<String()> getter,
		Function<void(StringView)> setter,
		bool isProjectScoped = false
	);

	// Safely unload all commands/cvars owned by a game module DLL or marked project-scoped
	static void UnloadModuleCommands(void* nativeModuleHandle);

	STATIC_CLASS(DevConsole);
};

