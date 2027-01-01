#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Systems/Profiler.hpp"

#include "enkiTS/TaskScheduler.h"

struct VkCommandBuffer_T;

struct EngineEditorHooks
{
	void (*onInitialize)() = nullptr;
	void (*onShutdown)() = nullptr;
	void (*onProcessPendingTransition)() = nullptr;
	void (*onUpdate)() = nullptr;
	void (*onProjectOpened)() = nullptr;
	void (*onProjectClosed)() = nullptr;
	void (*onAssetImported)() = nullptr;
	void (*onRenderViewportOverlay)(VkCommandBuffer_T* cmd) = nullptr;
	bool (*getViewportSize)(Vector2& outSize) = nullptr;
	bool (*getViewportRect)(Vector2& outPos, Vector2& outSize) = nullptr;
};

struct EngineLaunchConfig
{
	WString applicationName = L"Nihility";
	U32 versionNumber = MakeVersionNumber(0, 1, 0);
	Path startupProjectPath;
	Path engineRootOverride;
	bool editorMode = false;
	EngineEditorHooks editorHooks{};
};

class NH_API Nihility
{
public:
	static int Run(const EngineLaunchConfig& launchConfig);
	static bool IsEditorMode();
	static const EngineEditorHooks& EditorHooks();

	static enki::TaskScheduler scheduler;

private:
	static void Shutdown();

	static EngineLaunchConfig config;

	friend class Renderer;
	friend class FileIO;
	friend class ProjectManager;
	friend class Resources;

	STATIC_CLASS(Nihility);
};