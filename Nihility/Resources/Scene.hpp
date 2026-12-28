#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Components/Registry.hpp"

#include <memory>

enum class EngineState : U8
{
	Editor,
	ProjectHub,
	Playing,
	Paused
};

enum class TransitionType : U8
{
	None = 0,
	Fade,
	Iris,
	WipeLeft,
	WipeRight,
	WipeUp,
	WipeDown,
	Diamond,
	Pixelate,
	Count
};

enum class TransitionPhase : U8
{
	Idle = 0,
	FadeOut,
	Hold,
	FadeIn
};

enum class TransitionEase : U8
{
	Linear = 0,
	SmoothStep,
	EaseInOutQuad,
	EaseInOutCubic
};

struct SceneTransitionConfig
{
	TransitionType type = TransitionType::Fade;
	TransitionEase ease = TransitionEase::SmoothStep;
	F32 outDuration = 0.35f;
	F32 holdDuration = 0.05f;
	F32 inDuration = 0.35f;
	Vector3 color{ 0.0f, 0.0f, 0.0f };
	F32 softness = 0.04f;
	F32 scale = 12.0f;
	bool focusOnPlayer = true;
	Vector2 focalUV{ 0.5f, 0.5f };
	bool pauseSimulation = true;
	String customShaderPath;

	static SceneTransitionConfig Fade(F32 duration = 0.35f, Vector3 col = { 0.0f, 0.0f, 0.0f })
	{
		SceneTransitionConfig c{};
		c.type = TransitionType::Fade;
		c.outDuration = duration;
		c.inDuration = duration;
		c.color = col;
		return c;
	}

	static SceneTransitionConfig Iris(F32 duration = 0.45f, bool focusPlayer = true, Vector3 col = { 0.0f, 0.0f, 0.0f })
	{
		SceneTransitionConfig c{};
		c.type = TransitionType::Iris;
		c.outDuration = duration;
		c.inDuration = duration;
		c.focusOnPlayer = focusPlayer;
		c.color = col;
		return c;
	}

	static SceneTransitionConfig Wipe(TransitionType dir = TransitionType::WipeLeft, F32 duration = 0.35f, Vector3 col = { 0.0f, 0.0f, 0.0f })
	{
		SceneTransitionConfig c{};
		c.type = dir;
		c.outDuration = duration;
		c.inDuration = duration;
		c.color = col;
		return c;
	}

	static SceneTransitionConfig Diamond(F32 duration = 0.45f, F32 density = 12.0f, Vector3 col = { 0.0f, 0.0f, 0.0f })
	{
		SceneTransitionConfig c{};
		c.type = TransitionType::Diamond;
		c.outDuration = duration;
		c.inDuration = duration;
		c.scale = density;
		c.color = col;
		return c;
	}

	static SceneTransitionConfig Pixelate(F32 duration = 0.40f, F32 minBlocks = 10.0f, Vector3 col = { 0.0f, 0.0f, 0.0f })
	{
		SceneTransitionConfig c{};
		c.type = TransitionType::Pixelate;
		c.outDuration = duration;
		c.inDuration = duration;
		c.scale = minBlocks;
		c.color = col;
		return c;
	}
};

struct SceneConfig
{
	String name = "Untitled";
	String type = "Default";
	String tilemapPath;
	String entitiesPath;
};

struct SceneAssetInfo
{
	String name;
	String stem;
	String virtualPath;
	String relativePath;
	SceneConfig config;
	bool hasSceneFile = true;
	bool isStartScene = false;
};

struct SaveData;

struct NH_API Scene
{
public:
	virtual ~Scene() = default;

	virtual void OnStart() {}
	virtual void OnUpdate() {}
	virtual void OnFixedUpdate(F32 fixedDt) {}
	virtual void OnStop() {}
	virtual void OnSave(SaveData& data) {}
	virtual void OnLoad(const SaveData& data) {}

	Entity CreateSceneEntity(Vector2 position = Vector2(0.0f, 0.0f), Vector2 scale = Vector2(1.0f, 1.0f), F32 rotation = 0.0f);
	void AddToScene(const Entity& entity);
	Entity SpawnPlayer(Vector2 spawnPosition);
	Entity FindSceneCamera() const;
	Entity SetupCamera(const Entity& target = {});
	void LoadTilemap(StringView virtualPath);
	void LoadEntities(StringView virtualPath);
	void ClearScene(bool immediateTilemapUnload = true);

	const SceneConfig& Config() const { return config; }
	const String& FilePath() const { return sceneFilePath; }
	
protected:
	SceneConfig config;
	String sceneFilePath;

private:
	Vector<Entity> sceneEntities;
	bool hasStarted = false;

	friend class SceneManager;
};

class NH_API SceneManager
{
public:
	using SceneFactory = Function<std::shared_ptr<Scene>()>;

	template<typename T>
	static void RegisterSceneType(StringView typeName)
	{
		sceneFactories[String(typeName)] = []() { return std::make_shared<T>(); };
	}

	static void RequestChangeScene(std::shared_ptr<Scene> newScene);
	static void RequestLoadScene(StringView virtualScenePath);
	static void RequestLoadSceneByName(StringView sceneNameOrPath);
	static void RequestLoadSceneWithSpawn(StringView sceneNameOrPath, StringView spawnTag = {}, bool useSpawnPos = false, Vector2 spawnPos = { 0.0f, 0.0f });
	static void ClearSceneFactories();

	// Animated Scene Transitions
	static void SetDefaultTransition(const SceneTransitionConfig& config);
	static const SceneTransitionConfig& GetDefaultTransition();
	static StringView TransitionTypeName(TransitionType type);

	static void RequestTransition(StringView sceneNameOrPath, const SceneTransitionConfig& config);
	static void RequestTransition(StringView sceneNameOrPath);
	static void RequestTransitionWithSpawn(
		StringView sceneNameOrPath,
		const SceneTransitionConfig& config,
		StringView spawnTag = {},
		bool useSpawnPos = false,
		Vector2 spawnPos = { 0.0f, 0.0f }
	);
	static void RequestTransitionToScene(std::shared_ptr<Scene> newScene, const SceneTransitionConfig& config);
	static void PlayOverlayTransition(const SceneTransitionConfig& config, Function<void()> onMidpoint = {});

	static void UpdateTransition(F32 unscaledDt);
	static void CancelTransition();
	static bool IsTransitioning();
	static TransitionPhase CurrentTransitionPhase();
	static F32 TransitionProgress();
	static bool ShouldPauseForTransition();

	static Vector<String> GetRegisteredSceneTypes();
	static bool ReadSceneConfig(StringView virtualScenePath, SceneConfig& outConfig);
	static String ResolveScenePath(StringView sceneNameOrPath);
	static Vector<SceneAssetInfo> ListProjectScenes();

	static bool CreateScene(StringView sceneName, StringView sceneType = "Default", String* outVirtualPath = nullptr);
	static bool DuplicateScene(StringView sourceVirtualPath, StringView newSceneName, String* outVirtualPath = nullptr);
	static bool RenameScene(StringView sourceVirtualPath, StringView newSceneName, String* outVirtualPath = nullptr);
	static bool DeleteScene(StringView virtualScenePath, bool deleteDataFiles = true);
	static bool SetStartScene(StringView relativeOrVirtualScenePath);

	static void ChangeScene(std::shared_ptr<Scene> newScene);
	static bool LoadScene(StringView virtualScenePath);
	static bool LoadSceneWithSnapshot(StringView virtualScenePath, const Vector<U8>& entitySnapshot);
	static bool LoadSceneByName(StringView sceneNameOrPath);
	static bool SaveActiveScene(StringView virtualScenePath = {});
	static bool WriteSceneFile(StringView virtualScenePath, const SceneConfig& config);
	static void UnloadActiveScene();

	static void ProcessPendingTransition();

	static void StartPlaying();
	static void StopPlaying();

	// Single-frame stepping while Paused
	static void RequestStepFrame(U32 count = 1);
	static bool ConsumeStepFrame();
	static U32 PendingStepFrames();
	static U64 TotalStepCount();

	static void SetPlayOverridePaths(StringView tilemapPath, StringView entitiesPath);
	static void ClearPlayOverridePaths();

	static void Update();
	static void FixedUpdate(F32 fixedDt);
	static std::shared_ptr<Scene> GetActiveScene();
	static EngineState CurrentState();
	static void SetState(EngineState newState);

private:
	static bool ParseSceneConfig(StringView text, SceneConfig& outConfig);
	static String SerializeSceneConfig(const SceneConfig& config);
	static void UpdatePortals();
	static void ApplyPendingSpawn(Scene& scene);
	static void PushTransitionRenderState();
	static Vector2 ResolveTransitionFocalUV(const SceneTransitionConfig& cfg);

	static std::shared_ptr<Scene> activeScene;
	static std::shared_ptr<Scene> pendingScene;
	static String pendingScenePath;
	static bool hasPendingTransition;

	static SceneTransitionConfig defaultTransition;
	static SceneTransitionConfig activeTransitionConfig;
	static TransitionPhase transitionPhase;
	static F32 transitionTimer;
	static F32 transitionProgress;
	static String transitionTargetPath;
	static std::shared_ptr<Scene> transitionTargetScene;
	static bool transitionHasSceneTarget;
	static bool transitionMidpointExecuted;
	static Function<void()> transitionMidpointCallback;
	static Vector2 transitionCurrentFocalUV;

	static String pendingSpawnTag;
	static bool hasPendingSpawnPosition;
	static Vector2 pendingSpawnPosition;
	static F32 portalGraceTimer;

	static bool hasPlayOverride;
	static String playOverrideTilemapPath;
	static String playOverrideEntitiesPath;

	static Hashmap<String, SceneFactory> sceneFactories;
	static EngineState state;
	static U32 pendingStepFrames;
	static U64 totalStepCount;

	friend class Nihility;
	friend class ProjectManager;

	STATIC_CLASS(SceneManager);
};