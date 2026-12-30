#include "Scene.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Timers.hpp"
#include "Core/Tween.hpp"
#include "Core/Coroutines.hpp"
#include "Math/Easing.hpp"
#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Physics/Tilemap.hpp"
#include "Physics/Physics.hpp"
#include "Platform/Audio.hpp"
#include "Platform/Input.hpp"
#include "Projects/ProjectManager.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/RenderGraph.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Rendering/UI.hpp"
#include "Rendering/PauseMenu.hpp"
#include "Rendering/Particles.hpp"
#include "Resources/AssetRegistry.hpp"

#include <algorithm>

std::shared_ptr<Scene> SceneManager::activeScene = nullptr;
std::shared_ptr<Scene> SceneManager::pendingScene = nullptr;
String SceneManager::pendingScenePath{};
bool SceneManager::hasPendingTransition = false;

SceneTransitionConfig SceneManager::defaultTransition{};
SceneTransitionConfig SceneManager::activeTransitionConfig{};
TransitionPhase SceneManager::transitionPhase = TransitionPhase::Idle;
F32 SceneManager::transitionTimer = 0.0f;
F32 SceneManager::transitionProgress = 0.0f;
String SceneManager::transitionTargetPath{};
std::shared_ptr<Scene> SceneManager::transitionTargetScene = nullptr;
bool SceneManager::transitionHasSceneTarget = false;
bool SceneManager::transitionMidpointExecuted = false;
Function<void()> SceneManager::transitionMidpointCallback{};
Vector2 SceneManager::transitionCurrentFocalUV{ 0.5f, 0.5f };

String SceneManager::pendingSpawnTag{};
bool SceneManager::hasPendingSpawnPosition = false;
Vector2 SceneManager::pendingSpawnPosition{ 0.0f, 0.0f };
F32 SceneManager::portalGraceTimer = 0.0f;

bool SceneManager::hasPlayOverride = false;
String SceneManager::playOverrideTilemapPath{};
String SceneManager::playOverrideEntitiesPath{};

Hashmap<String, SceneManager::SceneFactory> SceneManager::sceneFactories{};
EngineState SceneManager::state = EngineState::Editor;
U32 SceneManager::pendingStepFrames = 0;
U64 SceneManager::totalStepCount = 0;

Entity Scene::CreateSceneEntity(Vector2 position, Vector2 scale, F32 rotation)
{
	Entity entity = Registry::CreateEntity(position, scale, rotation);
	sceneEntities.Push(entity);
	return entity;
}

void Scene::AddToScene(const Entity& entity)
{
	if (entity.Valid())
	{
		sceneEntities.Push(entity);
	}
}

Entity Scene::SpawnPlayer(Vector2 spawnPosition)
{
	Entity playerEntity = CreateSceneEntity(spawnPosition, { 1.0f, 1.0f }, 0.0f);
	playerEntity.AddComponent<EntityName>().name = "Player";

	PlayerController& pc = playerEntity.AddComponent<PlayerController>();
	pc.spawnPosition = spawnPosition;

	Rigidbody2D& body = playerEntity.AddComponent<Rigidbody2D>();
	body.velocity = { 0.0f, 0.0f };

	ColliderAABB& aabb = playerEntity.AddComponent<ColliderAABB>();
	aabb.halfExtents = { 0.5f, 0.5f };
	aabb.offset = { 0.0f, 0.0f };

	Hurtbox& hurtbox = playerEntity.AddComponent<Hurtbox>();
	hurtbox.halfExtents = { 0.35f, 0.35f };
	hurtbox.teamId = 0;

	SpriteComponent& sprite = playerEntity.AddComponent<SpriteComponent>();
	sprite.color = { 0.0f, 1.0f, 0.0f, 1.0f };
	sprite.zIndex = 10;

	ShadowCaster& shadow = playerEntity.AddComponent<ShadowCaster>();
	shadow.opacity = 1.0f;
	shadow.enabled = true;

	return playerEntity;
}

Entity Scene::FindSceneCamera() const
{
	for (const Entity& entity : sceneEntities)
	{
		if (entity.Valid() && Registry::IsAlive(entity.Id()) &&
			Registry::HasComponent<Camera>(entity.Id()) &&
			!Registry::HasComponent<NoSerialization>(entity.Id()))
		{
			return entity;
		}
	}

	ComponentView<Camera> camView = Registry::View<Camera>();
	for (U32 i = 0; i < camView.Size(); ++i)
	{
		U32 id = camView.GetEntity(i);
		if (Registry::IsAlive(id) && !Registry::HasComponent<NoSerialization>(id))
		{
			return Registry::GetEntity(id);
		}
	}

	return {};
}

Entity Scene::SetupCamera(const Entity& target)
{
	Entity existingCamera = FindSceneCamera();
	if (existingCamera.Valid())
	{
		if (target.Valid() && Registry::HasComponent<CameraTarget>(existingCamera.Id()))
		{
			CameraTarget& camTarget = Registry::GetComponent<CameraTarget>(existingCamera.Id());
			if (camTarget.targetEntity == U32_MAX || !Registry::IsAlive(camTarget.targetEntity))
			{
				camTarget.targetEntity = target.Id();
			}
		}
		return existingCamera;
	}

	Vector2 initialPos{ 0.0f, 0.0f };
	if (target.Valid() && Registry::IsAlive(target.Id()))
	{
		initialPos = Registry::GetWorldTransform(target.Id()).position;
	}

	Entity cameraEntity = CreateSceneEntity(initialPos);
	cameraEntity.AddComponent<Camera>();

	if (target.Valid())
	{
		CameraTarget& cameraTarget = cameraEntity.AddComponent<CameraTarget>();
		cameraTarget.targetEntity = target.Id();
		cameraTarget.smoothSpeed = 12.0f;
	}

	return cameraEntity;
}

void Scene::LoadTilemap(StringView virtualPath)
{
	if (virtualPath.Empty()) { return; }
	config.tilemapPath = String(virtualPath);
	Tilemap::Load(config.tilemapPath);
}

void Scene::LoadEntities(StringView virtualPath)
{
	if (virtualPath.Empty()) { return; }
	config.entitiesPath = String(virtualPath);

	Vector<Entity> loaded = Registry::LoadState(config.entitiesPath);
	for (const Entity& entity : loaded)
	{
		AddToScene(entity);
	}
	UI::RebuildZOrder();
}

void Scene::ClearScene(bool immediateTilemapUnload)
{
	if (hasStarted)
	{
		OnStop();
		hasStarted = false;
	}

	for (Entity entity : sceneEntities)
	{
		if (entity.Valid())
		{
			Registry::DestroyEntity(entity);
		}
	}
	sceneEntities.Clear();

	if (immediateTilemapUnload)
	{
		Tilemap::UnloadImmediate();
	}
	else
	{
		Tilemap::Unload();
	}
}

void SceneManager::RequestChangeScene(std::shared_ptr<Scene> newScene)
{
	pendingScene = Move(newScene);
	pendingScenePath.Clear();
	hasPendingTransition = true;
}

void SceneManager::RequestLoadScene(StringView virtualScenePath)
{
	pendingScene.reset();
	pendingScenePath = String(virtualScenePath);
	hasPendingTransition = true;
}

void SceneManager::RequestLoadSceneByName(StringView sceneNameOrPath)
{
	String resolved = ResolveScenePath(sceneNameOrPath);
	if (resolved.Empty())
	{
		Logger::Warn("SceneManager::RequestLoadSceneByName: could not find scene '", sceneNameOrPath, "'");
		return;
	}
	RequestLoadScene(resolved);
}

void SceneManager::RequestLoadSceneWithSpawn(StringView sceneNameOrPath, StringView spawnTag, bool useSpawnPos, Vector2 spawnPos)
{
	String resolved = ResolveScenePath(sceneNameOrPath);
	if (resolved.Empty())
	{
		Logger::Warn("SceneManager::RequestLoadSceneWithSpawn: could not find scene '", sceneNameOrPath, "'");
		return;
	}
	pendingSpawnTag = String(spawnTag);
	hasPendingSpawnPosition = useSpawnPos;
	pendingSpawnPosition = spawnPos;
	RequestLoadScene(resolved);
}

void SceneManager::ClearSceneFactories()
{
	sceneFactories.Clear();
}

namespace
{
	F32 EvaluateTransitionEase(TransitionEase ease, F32 t)
	{
		switch (ease)
		{
		case TransitionEase::Linear:         return Easing::Evaluate(Ease::Linear, t);
		case TransitionEase::SmoothStep:     return Easing::Evaluate(Ease::Smoothstep, t);
		case TransitionEase::EaseInOutQuad:  return Easing::Evaluate(Ease::InOutQuad, t);
		case TransitionEase::EaseInOutCubic: return Easing::Evaluate(Ease::InOutCubic, t);
		default:                             return Easing::Evaluate(Ease::Linear, t);
		}
	}
}

void SceneManager::SetDefaultTransition(const SceneTransitionConfig& config)
{
	defaultTransition = config;
}

const SceneTransitionConfig& SceneManager::GetDefaultTransition()
{
	return defaultTransition;
}

StringView SceneManager::TransitionTypeName(TransitionType type)
{
	switch (type)
	{
	case TransitionType::None:      return "None";
	case TransitionType::Fade:      return "Fade";
	case TransitionType::Iris:      return "Iris";
	case TransitionType::WipeLeft:  return "Wipe Left";
	case TransitionType::WipeRight: return "Wipe Right";
	case TransitionType::WipeUp:    return "Wipe Up";
	case TransitionType::WipeDown:  return "Wipe Down";
	case TransitionType::Diamond:   return "Diamond";
	case TransitionType::Pixelate:  return "Pixelate";
	default:                        return "Fade";
	}
}

Vector2 SceneManager::ResolveTransitionFocalUV(const SceneTransitionConfig& cfg)
{
	if (!cfg.focusOnPlayer)
	{
		return cfg.focalUV;
	}

	ComponentView<PlayerController> players = Registry::View<PlayerController>();
	if (players.Size() > 0)
	{
		const U32 pid = players.GetEntity(0);
		if (Registry::IsAlive(pid))
		{
			const Vector2 worldPos = Registry::GetWorldTransform(pid).position;
			Vector2 worldMin{}, worldSize{};
			Renderer::GetScreenWorldBounds(worldMin, worldSize);
			if (worldSize.x > 0.001f && worldSize.y > 0.001f)
			{
				return {
					Math::Clamp((worldPos.x - worldMin.x) / worldSize.x, 0.05f, 0.95f),
					Math::Clamp((worldPos.y - worldMin.y) / worldSize.y, 0.05f, 0.95f)
				};
			}
		}
	}
	return { 0.5f, 0.5f };
}

void SceneManager::PushTransitionRenderState()
{
	if (transitionPhase == TransitionPhase::Idle || activeTransitionConfig.type == TransitionType::None)
	{
		RenderGraph::ClearTransitionOverlay();
		return;
	}

	TransitionRenderParams params{};
	params.active = true;
	params.type = static_cast<U32>(activeTransitionConfig.type);
	params.progress = transitionProgress;
	params.softness = activeTransitionConfig.softness;
	params.color = activeTransitionConfig.color;
	params.focalUV = transitionCurrentFocalUV;
	params.scale = activeTransitionConfig.scale;
	params.fadingIn = (transitionPhase == TransitionPhase::FadeIn);
	params.customShaderPath = activeTransitionConfig.customShaderPath;
	RenderGraph::SetTransitionOverlay(params);
}

void SceneManager::RequestTransition(StringView sceneNameOrPath)
{
	RequestTransition(sceneNameOrPath, defaultTransition);
}

void SceneManager::RequestTransition(StringView sceneNameOrPath, const SceneTransitionConfig& config)
{
	RequestTransitionWithSpawn(sceneNameOrPath, config, {}, false, { 0.0f, 0.0f });
}

void SceneManager::RequestTransitionWithSpawn(
	StringView sceneNameOrPath,
	const SceneTransitionConfig& config,
	StringView spawnTag,
	bool useSpawnPos,
	Vector2 spawnPos)
{
	if (transitionPhase != TransitionPhase::Idle) { return; }

	String resolved = ResolveScenePath(sceneNameOrPath);
	if (resolved.Empty())
	{
		Logger::Warn("SceneManager::RequestTransitionWithSpawn: could not find scene '", sceneNameOrPath, "'");
		return;
	}

	if (config.type == TransitionType::None || (config.outDuration <= 0.0001f && config.inDuration <= 0.0001f))
	{
		RequestLoadSceneWithSpawn(resolved, spawnTag, useSpawnPos, spawnPos);
		return;
	}

	pendingSpawnTag = String(spawnTag);
	hasPendingSpawnPosition = useSpawnPos;
	pendingSpawnPosition = spawnPos;

	activeTransitionConfig = config;
	transitionTargetPath = Move(resolved);
	transitionTargetScene.reset();
	transitionHasSceneTarget = true;
	transitionMidpointExecuted = false;
	transitionMidpointCallback = {};
	transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);

	transitionPhase = (config.outDuration > 0.0001f) ? TransitionPhase::FadeOut : TransitionPhase::Hold;
	transitionTimer = 0.0f;
	transitionProgress = (transitionPhase == TransitionPhase::Hold) ? 1.0f : 0.0f;
	PushTransitionRenderState();

	Events::EmplaceEmit<SceneTransitionStartedEvent>(transitionTargetPath, static_cast<U8>(activeTransitionConfig.type));
}

void SceneManager::RequestTransitionToScene(std::shared_ptr<Scene> newScene, const SceneTransitionConfig& config)
{
	if (transitionPhase != TransitionPhase::Idle) { return; }

	if (config.type == TransitionType::None || (config.outDuration <= 0.0001f && config.inDuration <= 0.0001f))
	{
		RequestChangeScene(Move(newScene));
		return;
	}

	activeTransitionConfig = config;
	transitionTargetPath.Clear();
	transitionTargetScene = Move(newScene);
	transitionHasSceneTarget = true;
	transitionMidpointExecuted = false;
	transitionMidpointCallback = {};
	transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);

	transitionPhase = (config.outDuration > 0.0001f) ? TransitionPhase::FadeOut : TransitionPhase::Hold;
	transitionTimer = 0.0f;
	transitionProgress = (transitionPhase == TransitionPhase::Hold) ? 1.0f : 0.0f;
	PushTransitionRenderState();

	Events::EmplaceEmit<SceneTransitionStartedEvent>(String{}, static_cast<U8>(activeTransitionConfig.type));
}

void SceneManager::PlayOverlayTransition(const SceneTransitionConfig& config, Function<void()> onMidpoint)
{
	if (transitionPhase != TransitionPhase::Idle) { return; }

	if (config.type == TransitionType::None || (config.outDuration <= 0.0001f && config.inDuration <= 0.0001f))
	{
		if (onMidpoint) { onMidpoint(); }
		return;
	}

	activeTransitionConfig = config;
	transitionTargetPath.Clear();
	transitionTargetScene.reset();
	transitionHasSceneTarget = false;
	transitionMidpointExecuted = false;
	transitionMidpointCallback = Move(onMidpoint);
	transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);

	transitionPhase = (config.outDuration > 0.0001f) ? TransitionPhase::FadeOut : TransitionPhase::Hold;
	transitionTimer = 0.0f;
	transitionProgress = (transitionPhase == TransitionPhase::Hold) ? 1.0f : 0.0f;
	PushTransitionRenderState();

	Events::EmplaceEmit<SceneTransitionStartedEvent>(String{}, static_cast<U8>(activeTransitionConfig.type));
}

void SceneManager::UpdateTransition(F32 unscaledDt)
{
	if (transitionPhase == TransitionPhase::Idle) { return; }

	const F32 dt = Math::Clamp(unscaledDt, 0.0f, 0.1f);

	if (transitionPhase == TransitionPhase::FadeOut)
	{
		transitionTimer += dt;
		const F32 dur = Math::Max(0.0001f, activeTransitionConfig.outDuration);
		const F32 rawT = Math::Clamp(transitionTimer / dur, 0.0f, 1.0f);
		transitionProgress = EvaluateTransitionEase(activeTransitionConfig.ease, rawT);
		transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);
		PushTransitionRenderState();

		if (rawT >= 1.0f)
		{
			transitionPhase = TransitionPhase::Hold;
			transitionTimer = 0.0f;
			transitionProgress = 1.0f;
			PushTransitionRenderState();
		}
		return;
	}

	if (transitionPhase == TransitionPhase::Hold)
	{
		if (!transitionMidpointExecuted)
		{
			transitionMidpointExecuted = true;
			String targetLabel = transitionTargetPath;

			if (transitionHasSceneTarget)
			{
				if (!transitionTargetPath.Empty())
				{
					String pathToLoad = Move(transitionTargetPath);
					transitionTargetPath.Clear();
					LoadScene(pathToLoad);
				}
				else if (transitionTargetScene)
				{
					std::shared_ptr<Scene> sc = Move(transitionTargetScene);
					transitionTargetScene.reset();
					ChangeScene(Move(sc));
				}
			}

			if (transitionMidpointCallback)
			{
				Function<void()> cb = Move(transitionMidpointCallback);
				transitionMidpointCallback = {};
				cb();
			}

			Events::EmplaceEmit<SceneTransitionMidpointEvent>(Move(targetLabel));

			// Re-evaluate focal UV in the newly loaded scene for the reveal
			transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);
			PushTransitionRenderState();
			return;
		}

		transitionTimer += dt;
		if (transitionTimer >= activeTransitionConfig.holdDuration)
		{
			if (activeTransitionConfig.inDuration > 0.0001f)
			{
				transitionPhase = TransitionPhase::FadeIn;
				transitionTimer = 0.0f;
				transitionProgress = 1.0f;
				transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);
				PushTransitionRenderState();
			}
			else
			{
				String finishedName = activeScene ? activeScene->config.name : String{};
				CancelTransition();
				Events::EmplaceEmit<SceneTransitionFinishedEvent>(Move(finishedName));
			}
		}
		return;
	}

	if (transitionPhase == TransitionPhase::FadeIn)
	{
		transitionTimer += dt;
		const F32 dur = Math::Max(0.0001f, activeTransitionConfig.inDuration);
		const F32 rawT = Math::Clamp(transitionTimer / dur, 0.0f, 1.0f);
		transitionProgress = 1.0f - EvaluateTransitionEase(activeTransitionConfig.ease, rawT);
		transitionCurrentFocalUV = ResolveTransitionFocalUV(activeTransitionConfig);
		PushTransitionRenderState();

		if (rawT >= 1.0f)
		{
			String finishedName = activeScene ? activeScene->config.name : String{};
			CancelTransition();
			Events::EmplaceEmit<SceneTransitionFinishedEvent>(Move(finishedName));
		}
	}
}

void SceneManager::CancelTransition()
{
	transitionPhase = TransitionPhase::Idle;
	transitionTimer = 0.0f;
	transitionProgress = 0.0f;
	transitionTargetPath.Clear();
	transitionTargetScene.reset();
	transitionHasSceneTarget = false;
	transitionMidpointExecuted = false;
	transitionMidpointCallback = {};
	RenderGraph::ClearTransitionOverlay();
}

bool SceneManager::IsTransitioning() { return transitionPhase != TransitionPhase::Idle; }
TransitionPhase SceneManager::CurrentTransitionPhase() { return transitionPhase; }
F32 SceneManager::TransitionProgress() { return transitionProgress; }

bool SceneManager::ShouldPauseForTransition()
{
	return activeTransitionConfig.pauseSimulation &&
		(transitionPhase == TransitionPhase::FadeOut || transitionPhase == TransitionPhase::Hold);
}

namespace
{
	String NormalizeRelativeScenePath(StringView p)
	{
		String out;
		if (p.StartsWith("assets://"))
		{
			out = String(p.SubString(9));
		}
		else
		{
			out = String(p);
		}
		for (U64 i = 0; i < out.Size(); ++i)
		{
			if (out[i] == '\\') { out[i] = '/'; }
		}
		while (!out.Empty() && out.Front() == '/') { out.Erase(0, 1); }
		return out;
	}

	String NormalizeVirtualScenePath(StringView p)
	{
		if (p.Empty()) { return {}; }
		if (p.Contains("://"))
		{
			String out(p);
			for (U64 i = 0; i < out.Size(); ++i)
			{
				if (out[i] == '\\') { out[i] = '/'; }
			}
			return out;
		}
		return "assets://" + NormalizeRelativeScenePath(p);
	}

	bool PathsMatchCI(StringView a, StringView b)
	{
		String la = NormalizeRelativeScenePath(a);
		String lb = NormalizeRelativeScenePath(b);
		la.ToLower();
		lb.ToLower();
		return !la.Empty() && la == lb;
	}

	bool CopyFileSync(StringView srcVirtual, StringView dstVirtual)
	{
		Path srcPhys = FileIO::ResolvePath(srcVirtual);
		if (srcPhys.Empty() || !FileSystem::IsFile(srcPhys)) { return false; }

		FileData data = FileIO::ReadFileSync(srcVirtual);
		if (!data.buffer) { FileIO::FreeData(data); return false; }

		Path dstPhys = FileIO::ResolvePath(dstVirtual);
		if (dstPhys.HasParentPath()) { FileSystem::CreateDirectories(dstPhys.ParentPath()); }

		bool ok = FileIO::WriteFileSync(dstVirtual, data.buffer, data.dataSize);
		FileIO::FreeData(data);
		if (ok) { AssetRegistry::RegisterFile(dstVirtual); }
		return ok;
	}
}

Vector<String> SceneManager::GetRegisteredSceneTypes()
{
	Vector<String> types;
	bool hasDefault = false;
	for (auto it = sceneFactories.begin(); it != sceneFactories.end(); ++it)
	{
		const String& name = it.GetKey();
		if (name == "Default") { hasDefault = true; }
		types.Push(name);
	}
	if (!hasDefault)
	{
		types.Push("Default");
	}
	std::sort(types.begin(), types.end());
	return types;
}

bool SceneManager::ReadSceneConfig(StringView virtualScenePath, SceneConfig& outConfig)
{
	if (virtualScenePath.Empty()) { return false; }
	FileData data = FileIO::ReadFileSync(virtualScenePath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return false;
	}
	bool ok = ParseSceneConfig(StringView(data.buffer, data.dataSize), outConfig);
	FileIO::FreeData(data);
	return ok;
}

String SceneManager::ResolveScenePath(StringView sceneNameOrPath)
{
	if (sceneNameOrPath.Empty()) { return {}; }

	// 1. Direct virtual path (e.g. "assets://scenes/dungeon.scene")
	if (sceneNameOrPath.Contains("://"))
	{
		String vpath = NormalizeVirtualScenePath(sceneNameOrPath);
		Path phys = FileIO::ResolvePath(vpath);
		if (!phys.Empty() && FileSystem::IsFile(phys)) { return vpath; }
	}

	// 2. Relative path under assets:// (e.g. "scenes/dungeon.scene")
	{
		String candidate = "assets://" + NormalizeRelativeScenePath(sceneNameOrPath);
		Path phys = FileIO::ResolvePath(candidate);
		if (!phys.Empty() && FileSystem::IsFile(phys)) { return candidate; }
	}

	// 3. Stem under assets://scenes/<name>.scene
	{
		String candidate = String(FORMAT, "assets://scenes/", sceneNameOrPath, ".scene");
		Path phys = FileIO::ResolvePath(candidate);
		if (!phys.Empty() && FileSystem::IsFile(phys)) { return candidate; }
	}

	// 4. Match by [Scene] name or case-insensitive stem across project scenes
	String targetLower(sceneNameOrPath);
	targetLower.ToLower();
	Vector<SceneAssetInfo> all = ListProjectScenes();
	for (const SceneAssetInfo& info : all)
	{
		if (!info.hasSceneFile) { continue; }
		String nameLower = info.name;
		nameLower.ToLower();
		String stemLower = info.stem;
		stemLower.ToLower();
		if (nameLower == targetLower || stemLower == targetLower)
		{
			return info.virtualPath;
		}
	}

	return {};
}

Vector<SceneAssetInfo> SceneManager::ListProjectScenes()
{
	Vector<SceneAssetInfo> results;
	if (!ProjectManager::HasActiveProject()) { return results; }

	const String& startSceneRel = ProjectManager::Active().config.startScene;
	Hashset<String> seenStems;

	// 1. Scan assets://scenes/*.scene
	Path scenesDir = FileIO::ResolvePath("assets://scenes");
	if (!scenesDir.Empty() && FileSystem::IsDirectory(scenesDir))
	{
		for (const DirectoryEntry& entry : FileSystem::ListDirectory(scenesDir))
		{
			if (!entry.isRegularFile) { continue; }
			if (entry.path.ExtensionView() != ".scene") { continue; }

			String stem(entry.path.StemView());
			if (stem == "temp_editor") { continue; }

			SceneAssetInfo info{};
			info.stem = stem;
			info.relativePath = String(FORMAT, "scenes/", stem, ".scene");
			info.virtualPath = "assets://" + info.relativePath;
			info.hasSceneFile = true;

			if (!ReadSceneConfig(info.virtualPath, info.config))
			{
				info.config.name = stem;
				info.config.type = "Default";
			}
			info.name = info.config.name.Empty() ? stem : info.config.name;
			info.isStartScene = PathsMatchCI(info.relativePath, startSceneRel);

			String stemLower = stem;
			stemLower.ToLower();
			seenStems.Insert(stemLower);
			results.Push(Move(info));
		}
	}

	// 2. Also surface legacy orphan .tilemap / .entities levels that don't have a .scene yet
	auto CollectLegacyStems = [&](StringView virtualDir, StringView ext)
	{
		Path dir = FileIO::ResolvePath(virtualDir);
		if (dir.Empty() || !FileSystem::IsDirectory(dir)) { return; }

		for (const DirectoryEntry& entry : FileSystem::ListDirectory(dir))
		{
			if (!entry.isRegularFile || entry.path.ExtensionView() != ext) { continue; }
			String stem(entry.path.StemView());
			if (stem == "temp_editor") { continue; }

			String stemLower = stem;
			stemLower.ToLower();
			if (!seenStems.Insert(stemLower)) { continue; }

			SceneAssetInfo info{};
			info.name = stem;
			info.stem = stem;
			info.relativePath = String(FORMAT, "scenes/", stem, ".scene");
			info.virtualPath = "assets://" + info.relativePath;
			info.config.name = stem;
			info.config.type = "Default";
			info.config.tilemapPath = String(FORMAT, "assets://tilemaps/", stem, ".tilemap");
			info.config.entitiesPath = String(FORMAT, "assets://scenes/", stem, ".entities");
			info.hasSceneFile = false;
			info.isStartScene = false;
			results.Push(Move(info));
		}
	};

	CollectLegacyStems("assets://tilemaps", ".tilemap");
	CollectLegacyStems("assets://scenes", ".entities");

	std::sort(results.begin(), results.end(), [](const SceneAssetInfo& a, const SceneAssetInfo& b) {
		if (a.isStartScene != b.isStartScene) { return a.isStartScene; }
		if (a.hasSceneFile != b.hasSceneFile) { return a.hasSceneFile; }
		return a.name < b.name;
	});

	return results;
}

bool SceneManager::CreateScene(StringView sceneName, StringView sceneType, String* outVirtualPath)
{
	if (!ProjectManager::HasActiveProject() || sceneName.Empty()) { return false; }

	String stem(sceneName);
	String virtualPath = String(FORMAT, "assets://scenes/", stem, ".scene");
	Path physScene = FileIO::ResolvePath(virtualPath);
	if (!physScene.Empty() && FileSystem::IsFile(physScene))
	{
		Logger::Warn("SceneManager::CreateScene: scene '{}' already exists.", virtualPath);
		return false;
	}

	if (physScene.HasParentPath()) { FileSystem::CreateDirectories(physScene.ParentPath()); }

	SceneConfig cfg{};
	cfg.name = stem;
	cfg.type = sceneType.Empty() ? String("Default") : String(sceneType);
	cfg.tilemapPath = String(FORMAT, "assets://tilemaps/", stem, ".tilemap");
	cfg.entitiesPath = String(FORMAT, "assets://scenes/", stem, ".entities");

	if (!WriteSceneFile(virtualPath, cfg))
	{
		return false;
	}

	if (outVirtualPath) { *outVirtualPath = virtualPath; }
	return true;
}

bool SceneManager::DuplicateScene(StringView sourceVirtualPath, StringView newSceneName, String* outVirtualPath)
{
	if (!ProjectManager::HasActiveProject() || sourceVirtualPath.Empty() || newSceneName.Empty()) { return false; }

	String dstVirtual = String(FORMAT, "assets://scenes/", newSceneName, ".scene");
	Path dstPhys = FileIO::ResolvePath(dstVirtual);
	if (!dstPhys.Empty() && FileSystem::IsFile(dstPhys))
	{
		Logger::Warn("SceneManager::DuplicateScene: target '{}' already exists.", dstVirtual);
		return false;
	}

	SceneConfig srcCfg{};
	if (!ReadSceneConfig(sourceVirtualPath, srcCfg))
	{
		String srcStem(Path(NormalizeRelativeScenePath(sourceVirtualPath)).StemView());
		srcCfg.name = srcStem;
		srcCfg.type = "Default";
		srcCfg.tilemapPath = String(FORMAT, "assets://tilemaps/", srcStem, ".tilemap");
		srcCfg.entitiesPath = String(FORMAT, "assets://scenes/", srcStem, ".entities");
	}

	SceneConfig newCfg = srcCfg;
	newCfg.name = String(newSceneName);
	newCfg.tilemapPath = String(FORMAT, "assets://tilemaps/", newSceneName, ".tilemap");
	newCfg.entitiesPath = String(FORMAT, "assets://scenes/", newSceneName, ".entities");

	if (!srcCfg.tilemapPath.Empty())
	{
		CopyFileSync(srcCfg.tilemapPath, newCfg.tilemapPath);
	}
	if (!srcCfg.entitiesPath.Empty())
	{
		CopyFileSync(srcCfg.entitiesPath, newCfg.entitiesPath);
	}

	if (!WriteSceneFile(dstVirtual, newCfg))
	{
		return false;
	}

	if (outVirtualPath) { *outVirtualPath = dstVirtual; }
	return true;
}

bool SceneManager::RenameScene(StringView sourceVirtualPath, StringView newSceneName, String* outVirtualPath)
{
	if (!ProjectManager::HasActiveProject() || sourceVirtualPath.Empty() || newSceneName.Empty()) { return false; }

	String srcRel = NormalizeRelativeScenePath(sourceVirtualPath);
	String srcVirtual = "assets://" + srcRel;
	String dstRel = String(FORMAT, "scenes/", newSceneName, ".scene");
	String dstVirtual = "assets://" + dstRel;

	if (PathsMatchCI(srcRel, dstRel))
	{
		if (outVirtualPath) { *outVirtualPath = dstVirtual; }
		return true;
	}

	Path dstPhys = FileIO::ResolvePath(dstVirtual);
	if (!dstPhys.Empty() && FileSystem::IsFile(dstPhys))
	{
		Logger::Warn("SceneManager::RenameScene: target '{}' already exists.", dstVirtual);
		return false;
	}

	SceneConfig cfg{};
	const bool hadSceneFile = ReadSceneConfig(srcVirtual, cfg);
	String oldStem(Path(srcRel).StemView());
	if (!hadSceneFile)
	{
		cfg.type = "Default";
		cfg.tilemapPath = String(FORMAT, "assets://tilemaps/", oldStem, ".tilemap");
		cfg.entitiesPath = String(FORMAT, "assets://scenes/", oldStem, ".entities");
	}

	String oldTilemap = cfg.tilemapPath;
	String oldEntities = cfg.entitiesPath;
	String newTilemap = String(FORMAT, "assets://tilemaps/", newSceneName, ".tilemap");
	String newEntities = String(FORMAT, "assets://scenes/", newSceneName, ".entities");

	if (!oldTilemap.Empty() && CopyFileSync(oldTilemap, newTilemap))
	{
		FileIO::DeleteFile(oldTilemap);
	}
	if (!oldEntities.Empty() && CopyFileSync(oldEntities, newEntities))
	{
		FileIO::DeleteFile(oldEntities);
	}

	cfg.name = String(newSceneName);
	cfg.tilemapPath = newTilemap;
	cfg.entitiesPath = newEntities;

	if (!WriteSceneFile(dstVirtual, cfg))
	{
		return false;
	}

	if (hadSceneFile)
	{
		FileIO::DeleteFile(srcVirtual);
	}

	if (PathsMatchCI(srcRel, ProjectManager::Active().config.startScene))
	{
		SetStartScene(dstRel);
	}

	if (activeScene && PathsMatchCI(activeScene->sceneFilePath, srcRel))
	{
		activeScene->sceneFilePath = dstVirtual;
		activeScene->config = cfg;
	}

	if (outVirtualPath) { *outVirtualPath = dstVirtual; }
	return true;
}

bool SceneManager::DeleteScene(StringView virtualScenePath, bool deleteDataFiles)
{
	if (!ProjectManager::HasActiveProject() || virtualScenePath.Empty()) { return false; }

	String vpath = NormalizeVirtualScenePath(virtualScenePath);
	SceneConfig cfg{};
	const bool hadSceneFile = ReadSceneConfig(vpath, cfg);

	if (deleteDataFiles)
	{
		String tilemapToDel = cfg.tilemapPath;
		String entitiesToDel = cfg.entitiesPath;
		if (!hadSceneFile)
		{
			String stem(Path(NormalizeRelativeScenePath(vpath)).StemView());
			tilemapToDel = String(FORMAT, "assets://tilemaps/", stem, ".tilemap");
			entitiesToDel = String(FORMAT, "assets://scenes/", stem, ".entities");
		}

		// Only delete data files if no OTHER .scene file references them
		bool tilemapReferenced = false;
		bool entitiesReferenced = false;
		Vector<SceneAssetInfo> all = ListProjectScenes();
		for (const SceneAssetInfo& other : all)
		{
			if (!other.hasSceneFile || PathsMatchCI(other.virtualPath, vpath)) { continue; }
			if (!tilemapToDel.Empty() && PathsMatchCI(other.config.tilemapPath, tilemapToDel)) { tilemapReferenced = true; }
			if (!entitiesToDel.Empty() && PathsMatchCI(other.config.entitiesPath, entitiesToDel)) { entitiesReferenced = true; }
		}

		if (!tilemapToDel.Empty() && !tilemapReferenced) { FileIO::DeleteFile(tilemapToDel); }
		if (!entitiesToDel.Empty() && !entitiesReferenced) { FileIO::DeleteFile(entitiesToDel); }
	}

	if (hadSceneFile)
	{
		FileIO::DeleteFile(vpath);
	}

	return true;
}

bool SceneManager::SetStartScene(StringView relativeOrVirtualScenePath)
{
	if (!ProjectManager::HasActiveProject() || relativeOrVirtualScenePath.Empty()) { return false; }

	String rel = NormalizeRelativeScenePath(relativeOrVirtualScenePath);
	ProjectManager::ActiveMutable().config.startScene = rel;
	return ProjectManager::SaveActive();
}

bool SceneManager::LoadSceneByName(StringView sceneNameOrPath)
{
	String resolved = ResolveScenePath(sceneNameOrPath);
	if (resolved.Empty())
	{
		Logger::Error("SceneManager::LoadSceneByName: could not find scene '", sceneNameOrPath, "'");
		return false;
	}
	return LoadScene(resolved);
}

void SceneManager::ProcessPendingTransition()
{
	if (!hasPendingTransition) { return; }

	hasPendingTransition = false;
	std::shared_ptr<Scene> nextScene = Move(pendingScene);
	String nextPath = Move(pendingScenePath);

	if (!nextPath.Empty())
	{
		LoadScene(nextPath);
	}
	else
	{
		ChangeScene(Move(nextScene));
	}
}

namespace
{
	void EnsurePlayCamera(Scene& scene)
	{
		Entity activeCam = Renderer::ActiveCamera();
		const bool hasValidPlayCam = activeCam.Valid() &&
			Registry::IsAlive(activeCam.Id()) &&
			Registry::HasComponent<Camera>(activeCam.Id()) &&
			!Registry::HasComponent<NoSerialization>(activeCam.Id());

		if (hasValidPlayCam) { return; }

		Entity existingCam = scene.FindSceneCamera();
		if (existingCam.Valid())
		{
			Renderer::SetActiveCamera(existingCam);
			return;
		}

		Entity target{};
		ComponentView<PlayerController> players = Registry::View<PlayerController>();
		if (players.Size() > 0)
		{
			target = Registry::GetEntity(players.GetEntity(0));
		}

		Renderer::SetActiveCamera(scene.SetupCamera(target));
	}
}

void SceneManager::ChangeScene(std::shared_ptr<Scene> newScene)
{
	if (activeScene)
	{
		Renderer::Stop();
		activeScene->ClearScene(true);
	}

	activeScene = Move(newScene);

	if (activeScene)
	{
		if (hasPlayOverride && state == EngineState::Playing)
		{
			activeScene->config.tilemapPath = playOverrideTilemapPath;
			activeScene->config.entitiesPath = playOverrideEntitiesPath;
			ClearPlayOverridePaths();
		}

		if (!activeScene->config.tilemapPath.Empty())
		{
			activeScene->LoadTilemap(activeScene->config.tilemapPath);
		}
		if (!activeScene->config.entitiesPath.Empty())
		{
			activeScene->LoadEntities(activeScene->config.entitiesPath);
		}

		if (state == EngineState::Playing)
		{
			Time::ResetFixedAccumulator();
			activeScene->OnStart();
			activeScene->hasStarted = true;
			ApplyPendingSpawn(*activeScene);
			EnsurePlayCamera(*activeScene);
			Registry::SnapshotPreviousTransforms();
			portalGraceTimer = 0.35f;
		}
	}
}

void SceneManager::ApplyPendingSpawn(Scene& scene)
{
	if (pendingSpawnTag.Empty() && !hasPendingSpawnPosition) { return; }

	Vector2 targetPos = pendingSpawnPosition;
	bool foundPos = hasPendingSpawnPosition;

	if (!pendingSpawnTag.Empty())
	{
		ComponentView<EntityName> names = Registry::View<EntityName>();
		for (U32 i = 0; i < names.Size(); ++i)
		{
			U32 id = names.GetEntity(i);
			if (Registry::IsAlive(id) && Registry::GetComponent<EntityName>(id).name == pendingSpawnTag)
			{
				targetPos = Registry::GetWorldTransform(id).position;
				foundPos = true;
				break;
			}
		}
	}

	pendingSpawnTag.Clear();
	hasPendingSpawnPosition = false;
	pendingSpawnPosition = { 0.0f, 0.0f };

	if (!foundPos) { return; }

	ComponentView<PlayerController> players = Registry::View<PlayerController>();
	for (U32 i = 0; i < players.Size(); ++i)
	{
		U32 pid = players.GetEntity(i);
		if (!Registry::IsAlive(pid)) { continue; }
		Registry::SetWorldPosition(pid, targetPos);
		Registry::GetComponent<PlayerController>(pid).spawnPosition = targetPos;
		if (Registry::HasComponent<Rigidbody2D>(pid))
		{
			Registry::GetComponent<Rigidbody2D>(pid).velocity = { 0.0f, 0.0f };
		}
	}

	Entity cam = scene.FindSceneCamera();
	if (cam.Valid() && Registry::IsAlive(cam.Id()))
	{
		Registry::SetWorldPosition(cam.Id(), targetPos);
	}
}

void SceneManager::UpdatePortals()
{
	if (state != EngineState::Playing || hasPendingTransition || IsTransitioning()) { return; }

	if (portalGraceTimer > 0.0f)
	{
		portalGraceTimer = Math::Max(0.0f, portalGraceTimer - static_cast<F32>(Time::DeltaTime()));
		return;
	}

	ComponentView<ScenePortal> portals = Registry::View<ScenePortal>();
	if (portals.Size() == 0) { return; }

	ComponentView<PlayerController> players = Registry::View<PlayerController>();
	if (players.Size() == 0) { return; }

	const F32 unitPx = Tilemap::UnitSize();

	for (U32 pi = 0; pi < portals.Size(); ++pi)
	{
		const U32 portalId = portals.GetEntity(pi);
		if (!Registry::IsAlive(portalId)) { continue; }
		const ScenePortal& portal = Registry::GetComponent<ScenePortal>(portalId);
		if (!portal.enabled || portal.targetScene.Empty()) { continue; }

		const Transform2D pTrans = Registry::GetWorldTransform(portalId);
		const Vector2 pHalf = portal.halfExtents * Math::Abs(pTrans.scale) * unitPx;
		const Vector2 pCenter = pTrans.position + portal.offset * pTrans.scale * unitPx;

		for (U32 i = 0; i < players.Size(); ++i)
		{
			const U32 playerId = players.GetEntity(i);
			if (!Registry::IsAlive(playerId)) { continue; }

			const Transform2D plTrans = Registry::GetWorldTransform(playerId);
			Vector2 plCenter = plTrans.position;
			Vector2 plHalf{ 0.5f * unitPx, 0.5f * unitPx };
			if (Registry::HasComponent<ColliderAABB>(playerId))
			{
				const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(playerId);
				plCenter += col.offset * plTrans.scale * unitPx;
				plHalf = col.halfExtents * Math::Abs(plTrans.scale) * unitPx;
			}

			const bool overlaps =
				Math::Abs(plCenter.x - pCenter.x) <= (plHalf.x + pHalf.x) &&
				Math::Abs(plCenter.y - pCenter.y) <= (plHalf.y + pHalf.y);

			if (!overlaps) { continue; }

			if (portal.requireInteract)
			{
				const StringView action = portal.interactAction.Empty() ? StringView("Interact") : portal.interactAction.View();
				if (!Input::GetAction(action, InputType::Press)) { continue; }
			}

			if (portal.transitionType > 0 && portal.transitionType < static_cast<U8>(TransitionType::Count))
			{
				SceneTransitionConfig cfg = defaultTransition;
				cfg.type = static_cast<TransitionType>(portal.transitionType);
				cfg.outDuration = Math::Max(0.0f, portal.transitionOutDuration);
				cfg.inDuration = Math::Max(0.0f, portal.transitionInDuration);
				cfg.color = portal.transitionColor;
				cfg.softness = Math::Clamp(portal.transitionSoftness, 0.001f, 0.5f);
				cfg.focusOnPlayer = portal.transitionFocusPlayer;
				RequestTransitionWithSpawn(portal.targetScene, cfg, portal.targetSpawnTag, portal.useSpawnPosition, portal.spawnPosition);
			}
			else
			{
				RequestLoadSceneWithSpawn(portal.targetScene, portal.targetSpawnTag, portal.useSpawnPosition, portal.spawnPosition);
			}
			return;
		}
	}
}

bool SceneManager::LoadScene(StringView virtualScenePath)
{
	FileData data = FileIO::ReadFileSync(virtualScenePath);
	if (!data.buffer || data.dataSize == 0)
	{
		Logger::Error("SceneManager::LoadScene: failed to read '{}'", virtualScenePath);
		FileIO::FreeData(data);
		return false;
	}

	SceneConfig cfg{};
	bool ok = ParseSceneConfig(StringView(data.buffer, data.dataSize), cfg);
	FileIO::FreeData(data);

	if (!ok)
	{
		Logger::Error("SceneManager::LoadScene: failed to parse '{}'", virtualScenePath);
		return false;
	}

	std::shared_ptr<Scene> scene;
	if (SceneFactory* factory = sceneFactories.Get(cfg.type))
	{
		scene = (*factory)();
	}
	else
	{
		scene = std::make_shared<Scene>();
	}

	scene->config = Move(cfg);
	scene->sceneFilePath = String(virtualScenePath);

	String loadedName = scene->config.name;
	String loadedPath = scene->sceneFilePath;
	ChangeScene(Move(scene));
	Events::EmplaceEmit<SceneLoadedEvent>(Move(loadedName), Move(loadedPath));
	return true;
}

bool SceneManager::LoadSceneWithSnapshot(StringView virtualScenePath, const Vector<U8>& entitySnapshot)
{
	FileData data = FileIO::ReadFileSync(virtualScenePath);
	if (!data.buffer || data.dataSize == 0)
	{
		Logger::Error("SceneManager::LoadSceneWithSnapshot: failed to read '{}'", virtualScenePath);
		FileIO::FreeData(data);
		return false;
	}

	SceneConfig cfg{};
	bool ok = ParseSceneConfig(StringView(data.buffer, data.dataSize), cfg);
	FileIO::FreeData(data);
	if (!ok)
	{
		Logger::Error("SceneManager::LoadSceneWithSnapshot: failed to parse '{}'", virtualScenePath);
		return false;
	}

	std::shared_ptr<Scene> scene;
	if (SceneFactory* factory = sceneFactories.Get(cfg.type))
	{
		scene = (*factory)();
	}
	else
	{
		scene = std::make_shared<Scene>();
	}

	scene->config = Move(cfg);
	scene->sceneFilePath = String(virtualScenePath);

	if (activeScene)
	{
		Renderer::Stop();
		activeScene->ClearScene(true);
	}

	activeScene = Move(scene);

	if (!activeScene->config.tilemapPath.Empty())
	{
		activeScene->LoadTilemap(activeScene->config.tilemapPath);
	}

	if (!entitySnapshot.Empty())
	{
		Vector<Entity> loaded = Registry::LoadStateFromMemory(entitySnapshot.Data(), entitySnapshot.Size());
		for (const Entity& entity : loaded)
		{
			activeScene->AddToScene(entity);
		}
		UI::RebuildZOrder();
	}
	else if (!activeScene->config.entitiesPath.Empty())
	{
		activeScene->LoadEntities(activeScene->config.entitiesPath);
	}

	if (state == EngineState::Playing)
	{
		Time::ResetFixedAccumulator();
		activeScene->OnStart();
		activeScene->hasStarted = true;
		EnsurePlayCamera(*activeScene);
		Registry::SnapshotPreviousTransforms();
		portalGraceTimer = 0.35f;
	}

	Events::EmplaceEmit<SceneLoadedEvent>(activeScene->config.name, activeScene->sceneFilePath);
	return true;
}

bool SceneManager::SaveActiveScene(StringView virtualScenePath)
{
	if (!activeScene) { return false; }

	String targetPath = virtualScenePath.Empty()
		? activeScene->sceneFilePath
		: String(virtualScenePath);

	if (targetPath.Empty()) { return false; }

	activeScene->sceneFilePath = targetPath;
	String serialized = SerializeSceneConfig(activeScene->config);

	if (!FileIO::WriteFileSync(targetPath, serialized.Data(), serialized.Size()))
	{
		Logger::Error("SceneManager::SaveActiveScene: failed to write '{}'", targetPath);
		return false;
	}

	AssetRegistry::RegisterFile(targetPath);
	return true;
}

bool SceneManager::WriteSceneFile(StringView virtualScenePath, const SceneConfig& config)
{
	if (virtualScenePath.Empty()) { return false; }

	String serialized = SerializeSceneConfig(config);
	if (!FileIO::WriteFileSync(virtualScenePath, serialized.Data(), serialized.Size()))
	{
		Logger::Error("SceneManager::WriteSceneFile: failed to write '{}'", virtualScenePath);
		return false;
	}

	AssetRegistry::RegisterFile(virtualScenePath);
	return true;
}

void SceneManager::UnloadActiveScene()
{
	CancelTransition();
	Coroutines::ClearGameplay();
	Tweens::ClearGameplay();
	Timers::ClearGameplay();
	DebugDraw::Clear();
	pendingStepFrames = 0;
	hasPendingTransition = false;
	pendingScene.reset();
	pendingScenePath.Clear();
	pendingSpawnTag.Clear();
	hasPendingSpawnPosition = false;
	pendingSpawnPosition = { 0.0f, 0.0f };
	portalGraceTimer = 0.0f;

	if (activeScene)
	{
		String unloadedName = activeScene->config.name;
		activeScene->ClearScene(true);
		activeScene.reset();
		ParticleSystem::Clear();
		Audio::StopAll(0.05f);
		Events::EmplaceEmit<SceneUnloadedEvent>(Move(unloadedName));
	}
	else
	{
		Tilemap::UnloadImmediate();
		ParticleSystem::Clear();
		Audio::StopAll(0.05f);
	}
}

void SceneManager::StartPlaying()
{
	state = EngineState::Playing;
	Time::ResetFixedAccumulator();
	Registry::SnapshotPreviousTransforms();
	if (activeScene && !activeScene->hasStarted)
	{
		activeScene->OnStart();
		activeScene->hasStarted = true;
		EnsurePlayCamera(*activeScene);
	}
}

void SceneManager::StopPlaying()
{
	PauseMenu::Close();
	CancelTransition();
	Coroutines::ClearGameplay();
	Tweens::ClearGameplay();
	Timers::ClearGameplay();
	DebugDraw::Clear();
	pendingStepFrames = 0;
	ClearPlayOverridePaths();
	Time::ResetFixedAccumulator();
	if (activeScene && activeScene->hasStarted)
	{
		activeScene->OnStop();
		activeScene->hasStarted = false;
	}
	state = EngineState::Editor;
}

void SceneManager::RequestStepFrame(U32 count)
{
	pendingStepFrames += count;
}

bool SceneManager::ConsumeStepFrame()
{
	if (pendingStepFrames == 0) { return false; }
	--pendingStepFrames;
	++totalStepCount;
	return true;
}

U32 SceneManager::PendingStepFrames() { return pendingStepFrames; }
U64 SceneManager::TotalStepCount() { return totalStepCount; }

void SceneManager::SetPlayOverridePaths(StringView tilemapPath, StringView entitiesPath)
{
	playOverrideTilemapPath = String(tilemapPath);
	playOverrideEntitiesPath = String(entitiesPath);
	hasPlayOverride = true;
}

void SceneManager::ClearPlayOverridePaths()
{
	hasPlayOverride = false;
	playOverrideTilemapPath.Clear();
	playOverrideEntitiesPath.Clear();
}

void SceneManager::Update()
{
	if (activeScene && state == EngineState::Playing)
	{
		activeScene->OnUpdate();
		UpdatePortals();
	}
}

void SceneManager::FixedUpdate(F32 fixedDt)
{
	if (activeScene && state == EngineState::Playing)
	{
		activeScene->OnFixedUpdate(fixedDt);
	}
}

std::shared_ptr<Scene> SceneManager::GetActiveScene() { return activeScene; }
EngineState SceneManager::CurrentState() { return state; }
void SceneManager::SetState(EngineState newState) { state = newState; }

bool SceneManager::ParseSceneConfig(StringView text, SceneConfig& outConfig)
{
	SceneConfig cfg{};
	StringView section;
	U64 cursor = 0;

	while (cursor <= text.Size())
	{
		const U64 nl = text.Find('\n', cursor);
		const StringView raw = (nl == StringView::Npos) ? text.SubString(cursor) : text.SubString(cursor, nl - cursor);
		cursor = (nl == StringView::Npos) ? text.Size() + 1 : nl + 1;

		const StringView line = raw.Trim();
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			section = line.SubString(1, line.Size() - 2).Trim();
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos || section != "Scene") { continue; }

		const StringView key = line.SubString(0, eq).Trim();
		const StringView val = line.SubString(eq + 1).Trim();

		switch (Hash(key))
		{
		case "name"_Hash:     { cfg.name = String(val); } break;
		case "type"_Hash:     { cfg.type = String(val); } break;
		case "tilemap"_Hash:  { cfg.tilemapPath = String(val); } break;
		case "entities"_Hash: { cfg.entitiesPath = String(val); } break;
		default: break;
		}
	}

	outConfig = Move(cfg);
	return true;
}

String SceneManager::SerializeSceneConfig(const SceneConfig& config)
{
	return String(FORMAT,
		"[Scene]\n"
		"name = ", config.name, "\n"
		"type = ", config.type, "\n"
		"tilemap = ", config.tilemapPath, "\n"
		"entities = ", config.entitiesPath, "\n");
}