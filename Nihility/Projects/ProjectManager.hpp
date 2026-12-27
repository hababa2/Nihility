#pragma once

#include "Defines.hpp"

#include "Project.hpp"
#include "GameModule.hpp"

class NH_API ProjectManager
{
	enum class PendingAction : U32
	{
		None = 0,
		Open,
		Create,
		Close
	};

public:
	static bool Create(const Path& parentDir, const String& projectName);
	static bool Open(const Path& projFilePath);
	static bool OpenBundled(StringView expectedProjFilename = {});
	static bool SaveActive();
	static void CloseProject();

	static void RequestOpen(const Path& projFilePath);
	static void RequestCreate(const Path& parentDir, const String& projectName);
	static void RequestClose();

	static void ProcessPendingTransition();

	static bool HasActiveProject() { return activeProject.isLoaded; }
	static const Project& Active() { return activeProject; }
	static Project& ActiveMutable() { return activeProject; }

	static void StartGameModule();
	static void UpdateGameModule();
	static void StopGameModule();
	static bool HasGameModule() { return gameModule.IsLoaded(); }
	static bool EnsureGameModuleUpToDate(bool forceRebuild = false);

private:
	static void MountAndActivate(Project&& loadedProject);

	static LoadedGameModule gameModule;
	static bool gameModuleRunning;

	static Project activeProject;

	static PendingAction pendingAction;
	static Path pendingPath;
	static String pendingName;
};