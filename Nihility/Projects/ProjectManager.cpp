#include "ProjectManager.hpp"

#include "Nihility.hpp"
#include "RecentProjects.hpp"
#include "ProjectBuild.hpp"

#include "Core/File.hpp"
#include "Core/Time.hpp"
#include "Core/Logger.hpp"
#include "Core/Events.hpp"
#include "Systems/SaveSystem.hpp"
#include "Systems/DevConsole.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"
#include "Platform/DiscordRPC.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"
#include "Physics/Tileset.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/RenderGraph.hpp"
#include "Rendering/Particles.hpp"
#include "Rendering/UI.hpp"
#include "Rendering/UILanguage.hpp"
#include "Rendering/PauseMenu.hpp"
#include "Resources/Resources.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Components/Registry.hpp"

LoadedGameModule ProjectManager::gameModule{};
bool ProjectManager::gameModuleRunning = false;

Project ProjectManager::activeProject{};

ProjectManager::PendingAction ProjectManager::pendingAction = ProjectManager::PendingAction::None;
Path ProjectManager::pendingPath{};
String ProjectManager::pendingName{};

bool ProjectManager::Create(const Path& parentDir, const String& projectName)
{
	Project created{};
	if (!ProjectSerializer::Create(parentDir, projectName, created))
	{
		Logger::Error("ProjectManager: failed to create project '", projectName, "'");
		return false;
	}

	MountAndActivate(Move(created));
	return true;
}

bool ProjectManager::Open(const Path& projFilePath)
{
	if (!FileSystem::Exists(projFilePath))
	{
		Logger::Error("ProjectManager: project file does not exist: '", projFilePath, "'");
		return false;
	}

	Project loaded{};
	if (!ProjectSerializer::Load(projFilePath, loaded))
	{
		Logger::Error("ProjectManager: failed to parse project file: '", projFilePath, "'");
		return false;
	}

	MountAndActivate(Move(loaded));
	return true;
}

bool ProjectManager::OpenBundled(StringView expectedProjFilename)
{
	Path searchRoots[2] = {
		FileIO::GetExecutableDirectory(),
		FileIO::ResolvePath("engine://")
	};

	if (!expectedProjFilename.Empty())
	{
		for (const Path& root : searchRoots)
		{
			if (root.Empty()) { continue; }
			Path candidate = root / expectedProjFilename;
			if (FileSystem::IsFile(candidate))
			{
				return Open(candidate);
			}
		}

		Logger::Error("ProjectManager::OpenBundled: could not find '", expectedProjFilename, "' next to executable or in engine://");
		return false;
	}

	for (const Path& root : searchRoots)
	{
		if (root.Empty() || !FileSystem::IsDirectory(root)) { continue; }

		Path foundProj;
		U32 matchCount = 0;

		for (const DirectoryEntry& entry : FileSystem::ListDirectory(root))
		{
			if (!entry.isRegularFile) { continue; }
			if (entry.path.Extension() == ".proj")
			{
				foundProj = entry.path;
				++matchCount;
			}
		}

		if (matchCount > 0)
		{
			if (matchCount > 1)
			{
				Logger::Warn("ProjectManager::OpenBundled: multiple .proj files found in '", root, "', opening '", foundProj.Filename(), "'");
			}
			return Open(foundProj);
		}
	}

	Logger::Error("ProjectManager::OpenBundled: no .proj file found next to executable or in engine://");
	return false;
}

bool ProjectManager::SaveActive()
{
	if (!activeProject.isLoaded) { return false; }
	return ProjectSerializer::Save(activeProject);
}

void ProjectManager::StartGameModule()
{
	if (!gameModule.IsLoaded() || gameModuleRunning) { return; }

	gameModuleRunning = true;
	if (gameModule.api.OnGameStart)
	{
		gameModule.api.OnGameStart();
	}
}

void ProjectManager::UpdateGameModule()
{
	if (!gameModule.IsLoaded() || !gameModuleRunning) { return; }

	if (gameModule.api.OnGameUpdate)
	{
		gameModule.api.OnGameUpdate();
	}
}

void ProjectManager::StopGameModule()
{
	Physics::ClearCallbacks();
	AnimationSystem::ClearEventCallback();
	AnimationSystem::ClearParticles();
	if (!gameModule.IsLoaded() || !gameModuleRunning) { return; }

	if (gameModule.api.OnGameStop)
	{
		gameModule.api.OnGameStop();
	}
	gameModuleRunning = false;
}

bool ProjectManager::EnsureGameModuleUpToDate(bool forceRebuild)
{
	if (!activeProject.isLoaded || activeProject.config.moduleBinary.Empty()) { return false; }

	const bool needsBuild = forceRebuild || ProjectBuilder::NeedsRebuild(activeProject);
	if (!needsBuild && gameModule.IsLoaded())
	{
		return true;
	}

	if (needsBuild)
	{
		if (!ProjectBuilder::BuildGameModule(activeProject, gameModule.generation + 1, forceRebuild))
		{
			return false;
		}
	}

	if (gameModule.IsLoaded())
	{
		FileIO::WaitForAllIO();
		Renderer::Stop();

		StopGameModule();
		SceneManager::UnloadActiveScene();
		SceneManager::ClearSceneFactories();
		Registry::ClearGameEntities();
		Registry::UnloadProjectComponents();
		Events::UnloadProjectSubscribers();
		SaveSystem::UnloadProjectSections();
		UI::UnloadModuleActions(gameModule.nativeHandle);
		UILayout::UnloadModuleCallbacks(gameModule.nativeHandle);
		PauseMenu::UnloadModuleCallbacks(gameModule.nativeHandle);
		DevConsole::UnloadModuleCommands(gameModule.nativeHandle);
		RenderGraph::ClearCustomPasses(true);

		UnloadGameModule(gameModule);
	}

	Path dllPath = FileIO::ResolvePath("project://" + activeProject.config.moduleBinary);
	if (!LoadGameModule(dllPath, gameModule))
	{
		if (!forceRebuild && ProjectBuilder::BuildGameModule(activeProject, gameModule.generation + 1, true))
		{
			if (!LoadGameModule(dllPath, gameModule))
			{
				return false;
			}
		}
		else
		{
			return false;
		}
	}

	Registry::CompileComponentGraph();
	return true;
}

void ProjectManager::CloseProject()
{
	if (!activeProject.isLoaded) { return; }

	Logger::Trace("Closing project '", activeProject.config.name, "'...");

	FileIO::WaitForAllIO();
	Renderer::Stop();

	StopGameModule();
	SceneManager::UnloadActiveScene();
	SceneManager::ClearSceneFactories();
	Registry::ClearGameEntities();
	Registry::UnloadProjectComponents();
	Events::UnloadProjectSubscribers();
	PauseMenu::Close();
	UI::UnloadModuleActions(gameModule.nativeHandle);
	UILayout::UnloadModuleCallbacks(gameModule.nativeHandle);
	PauseMenu::UnloadModuleCallbacks(gameModule.nativeHandle);
	DevConsole::UnloadModuleCommands(gameModule.nativeHandle);
	RenderGraph::ClearCustomPasses(true);

	UnloadGameModule(gameModule);

	const String closedName = activeProject.config.name;
	if (Nihility::IsEditorMode() && Nihility::EditorHooks().onProjectClosed)
	{
		Nihility::EditorHooks().onProjectClosed();
	}
	Events::Emit(ProjectClosedEvent{ closedName });

	TilesetManager::Clear();
	PrefabManager::Clear();
	AnimationManager::Clear();
	AnimationSystem::ClearParticles();
	ParticleSystem::Clear();
	RenderGraph::ClearPostProcesses();
	RenderGraph::ClearCustomPasses(true);
	Resources::UnloadProjectAssets();
	AssetRegistry::Clear();
	Input::ClearAllBindings();
	SaveSystem::ClearData();
	SaveSystem::SetPlayTimeSeconds(0.0);
	FileIO::UnmountProject();
	Shader::RefreshSession(false);
	RecentProjects::RefreshExistence();

	activeProject = {};
	Tilemap::SetUnitSize(16.0f);

	if (Nihility::IsEditorMode())
	{
		Platform::SetWindowTitle(L"Nihility Editor");
		SceneManager::state = EngineState::ProjectHub;
	}
	else
	{
		DiscordRPC::Shutdown();
		Renderer::SetActiveCamera({});
	}
}

void ProjectManager::MountAndActivate(Project&& loadedProject)
{
	if (activeProject.isLoaded) { CloseProject(); }

	activeProject = Move(loadedProject);
	Tilemap::SetUnitSize(static_cast<F32>(activeProject.config.unitSize));
	FileIO::MountProject(
		activeProject.rootDirectory,
		activeProject.assetDirectory,
		activeProject.configDirectory,
		activeProject.cacheDirectory
	);
	Shader::RefreshSession(true);
	RenderGraph::LoadProjectConfig();
	Input::LoadProjectDefaults("config://input.cfg", true);
	if (!Nihility::IsEditorMode())
	{
		Input::LoadUserBindings("user://input_overrides.cfg");
	}

	Logger::Trace("Opened project '", activeProject.config.name, "' at '", activeProject.rootDirectory, "'");

	AssetRegistry::Rebuild();
	TilesetManager::LoadAllProjectTilesets();
	PrefabManager::LoadAllProjectPrefabs();
	AnimationManager::LoadAllProjectControllers();
	RecentProjects::Record(activeProject);

	if (Nihility::IsEditorMode())
	{
		Platform::SetWindowTitle(L"Nihility Editor - " + ConvertString<CW>(activeProject.config.name));
		EnsureGameModuleUpToDate(false);
		SceneManager::state = EngineState::Editor;

		if (!activeProject.config.startScene.Empty())
		{
			String sceneVirtualPath = "assets://" + activeProject.config.startScene;
			Path resolvedScene = FileIO::ResolvePath(sceneVirtualPath);
			if (!resolvedScene.Empty() && FileSystem::IsFile(resolvedScene))
			{
				SceneManager::LoadScene(sceneVirtualPath);
			}
		}

		if (Nihility::EditorHooks().onProjectOpened)
		{
			Nihility::EditorHooks().onProjectOpened();
		}
		Events::Emit(ProjectOpenedEvent{ activeProject.config.name });
	}
	else
	{
		Platform::SetWindowTitle(ConvertString<CW>(activeProject.config.name));
		if (!activeProject.config.iconPath.Empty())
		{
			Path customIcon = activeProject.ResolveAssetPath(activeProject.config.iconPath);
			Platform::SetWindowIcon(customIcon);
		}
		if (activeProject.config.discordEnabled && !activeProject.config.discordAppId.Empty())
		{
			DiscordRPC::Initialize(activeProject.config.discordAppId, activeProject.config.discordPublicKey);
			DiscordActivity act{};
			act.details = activeProject.config.discordDetails.Empty()
				? activeProject.config.name
				: activeProject.config.discordDetails;
			act.state = activeProject.config.discordState;
			act.largeImageKey = activeProject.config.discordLargeImageKey;
			act.largeImageText = activeProject.config.discordLargeImageText.Empty()
				? activeProject.config.name
				: activeProject.config.discordLargeImageText;
			act.smallImageKey = activeProject.config.discordSmallImageKey;
			act.smallImageText = activeProject.config.discordSmallImageText;
			act.startTimestamp = Time::SecondsSinceEpoch();
			DiscordRPC::SetActivity(act);
		}
		if (!activeProject.config.moduleBinary.Empty())
		{
			Path dllPath = FileIO::ResolvePath("project://" + activeProject.config.moduleBinary);
			if (LoadGameModule(dllPath, gameModule, false))
			{
				Registry::CompileComponentGraph();
			}
		}
		SceneManager::state = EngineState::Playing;
		StartGameModule();

		if (!SceneManager::GetActiveScene() && !activeProject.config.startScene.Empty())
		{
			String sceneVirtualPath = "assets://" + activeProject.config.startScene;
			Path resolvedScene = FileIO::ResolvePath(sceneVirtualPath);
			if (!resolvedScene.Empty() && FileSystem::IsFile(resolvedScene))
			{
				SceneManager::LoadScene(sceneVirtualPath);
			}
		}
		Events::Emit(ProjectOpenedEvent{ activeProject.config.name });
	}
}

void ProjectManager::RequestOpen(const Path& projFilePath)
{
	pendingAction = PendingAction::Open;
	pendingPath = projFilePath;
	pendingName.Clear();
}

void ProjectManager::RequestCreate(const Path& parentDir, const String& projectName)
{
	pendingAction = PendingAction::Create;
	pendingPath = parentDir;
	pendingName = projectName;
}

void ProjectManager::RequestClose()
{
	pendingAction = PendingAction::Close;
	pendingPath.Clear();
	pendingName.Clear();
}

void ProjectManager::ProcessPendingTransition()
{
	if (pendingAction == PendingAction::None) { return; }

	const PendingAction action = pendingAction;
	Path path = Move(pendingPath);
	String name = Move(pendingName);
	pendingAction = PendingAction::None;

	switch (action)
	{
	case PendingAction::Open: { Open(path); } break;
	case PendingAction::Create: { Create(path, name); } break;
	case PendingAction::Close: { CloseProject(); } break;
	default: break;
	}
}