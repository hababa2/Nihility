#include "Registry.hpp"

#include "Nihility.hpp"

#include "Core/Containers.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Core/File.hpp"
#include "Rendering/UI.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Physics/Physics.hpp"

#include "enkiTS/TaskScheduler.h"

#undef max
#undef min

void UpdateSprites();
void UpdatePlayer();
void UpdateCameras();
void UpdateAudioEmitters();

Transform2D Entity::WorldTransform() const
{
	return Registry::GetWorldTransform(id);
}

bool Entity::SetParent(Entity parent, bool keepWorldTransform)
{
	return Registry::SetParent(id, parent.Id(), keepWorldTransform);
}

void Entity::RemoveParent(bool keepWorldTransform)
{
	Registry::RemoveParent(id, keepWorldTransform);
}

Entity Entity::Parent() const
{
	return Registry::GetEntity(Registry::GetParent(id));
}

const Vector<U32>& Entity::Children() const
{
	return Registry::GetChildren(id);
}

U32 EntityRemapper::Remap(U32 oldId) const
{
	if (oldId == U32_MAX) { return U32_MAX; }
	const U32* mapped = idMap.Get(oldId);
	return mapped ? *mapped : U32_MAX;
}

Entity EntityRemapper::Remap(Entity oldEntity) const
{
	return Entity(Remap(oldEntity.Id()));
}

bool Registry::engineLocked = false;
Vector<U64> Registry::projectComponentHashes;

Vector<Transform2D> Registry::transforms;
Vector<Transform2D> Registry::previousTransforms;
Vector<U32> Registry::activeEntities;
Vector<U32> Registry::freeEntities;
Vector<U8> Registry::aliveFlags;

Vector<ISparseSet*> Registry::componentPools;
Hashmap<U64, void*> Registry::componentSetMap;

Vector<ComponentNode> Registry::registeredComponentUpdates;
Vector<ComponentExecutionWave> Registry::executionWaves;
Vector<ComponentNode> Registry::registeredFixedUpdates;
Vector<ComponentExecutionWave> Registry::fixedExecutionWaves;

bool Registry::Initialize()
{
	Logger::Trace("Initializing Component Registry...");

	transforms.Reserve(10000);
	previousTransforms.Reserve(10000);
	aliveFlags.Reserve(10000);
	activeEntities.Reserve(10000);
	freeEntities.Reserve(10000);

	RegisterComponent<EntityName>();
	RegisterComponent<EntityHierarchy>();
	RegisterComponent<PrefabInstance>();
	RegisterComponent<NoSerialization>();

	ReflectComponent<SpriteComponent>("SpriteComponent", "Sprite", "Rendering")
		.Field("textureId", "Texture", &SpriteComponent::textureId, FieldType::AssetTexture)
		.Field("normalTextureId", "Normal Map", &SpriteComponent::normalTextureId, FieldType::AssetTexture)
		.Field("color", "Color", &SpriteComponent::color, FieldType::Color4)
		.Field("zIndex", "Z-Index", &SpriteComponent::zIndex)
		.Field("flipX", "Flip X", &SpriteComponent::flipX)
		.Field("flipY", "Flip Y", &SpriteComponent::flipY);

	ReflectComponent<PointLight>("PointLight", "Point Light", "Lighting")
		.Field("color", "Color", &PointLight::color, FieldType::Color3)
		.Field("intensity", "Intensity", &PointLight::intensity, 0.1f, 50.0f, 0.5f)
		.Field("radius", "Radius", &PointLight::radius, 8.0f, 512.0f, 4.0f);

	ReflectComponent<ShadowCaster>("ShadowCaster", "Shadow Caster", "Lighting")
		.Require<SpriteComponent>()
		.Field("enabled", "Enabled", &ShadowCaster::enabled)
		.Field("opacity", "Opacity", &ShadowCaster::opacity, 0.0f, 1.0f, 0.05f)
		.Field("absorption", "Absorption", &ShadowCaster::absorption, FieldType::Color3);

	ReflectComponent<SpotLight>("SpotLight", "Spot Light (Cone)", "Lighting")
		.Field("enabled", "Enabled", &SpotLight::enabled)
		.Field("color", "Color", &SpotLight::color, FieldType::Color3)
		.Field("intensity", "Intensity", &SpotLight::intensity, 0.1f, 50.0f, 0.5f)
		.Field("radius", "Radius", &SpotLight::radius, 16.0f, 768.0f, 4.0f)
		.Field("directionAngle", "Direction (deg)", &SpotLight::directionAngle, -360.0f, 360.0f, 1.0f)
		.Field("innerAngle", "Inner Angle (deg)", &SpotLight::innerAngle, 1.0f, 89.0f, 1.0f)
		.Field("outerAngle", "Outer Angle (deg)", &SpotLight::outerAngle, 2.0f, 90.0f, 1.0f);

	ReflectComponent<DirectionalLight>("DirectionalLight", "Directional Light", "Lighting")
		.Field("enabled", "Enabled", &DirectionalLight::enabled)
		.Field("color", "Color", &DirectionalLight::color, FieldType::Color3)
		.Field("intensity", "Intensity", &DirectionalLight::intensity, 0.05f, 20.0f, 0.1f)
		.Field("directionAngle", "Direction (deg)", &DirectionalLight::directionAngle, -360.0f, 360.0f, 1.0f)
		.Field("angularRadius", "Softness (deg)", &DirectionalLight::angularRadius, 0.5f, 45.0f, 0.5f);

	ReflectComponent<LightOccluder>("LightOccluder", "Light Occluder", "Lighting")
		.Field("enabled", "Enabled", &LightOccluder::enabled)
		.EnumField("shape", "Shape", &LightOccluder::shape, { "Box", "Circle" })
		.Field("halfExtents", "Half Extents (u)", &LightOccluder::halfExtents, 0.05f, 32.0f, 0.05f)
		.Field("offset", "Offset (u)", &LightOccluder::offset, -32.0f, 32.0f, 0.05f)
		.Field("opacity", "Opacity", &LightOccluder::opacity, 0.0f, 1.0f, 0.05f)
		.Field("absorption", "Absorption", &LightOccluder::absorption, FieldType::Color3);

	ReflectComponent<PlayerController>("PlayerController", "Player Controller", "Gameplay")
		.Require<Rigidbody2D>()
		.Group("Movement")
		.Field("maxSpeed", "Max Speed (u/s)", &PlayerController::maxSpeed, 0.5f, 40.0f, 0.5f)
		.Field("accelerationTime", "Accel Time", &PlayerController::accelerationTime, 0.0f, 2.0f, 0.02f)
		.Field("decelerationTime", "Decel Time", &PlayerController::decelerationTime, 0.0f, 2.0f, 0.02f)
		.Field("airAccelerationFactor", "Air Accel Mult", &PlayerController::airAccelerationFactor, 0.0f, 2.0f, 0.05f)
		.Field("airDecelerationFactor", "Air Decel Mult", &PlayerController::airDecelerationFactor, 0.0f, 2.0f, 0.05f)
		.Field("turnaroundMultiplier", "Turnaround Mult", &PlayerController::turnaroundMultiplier, 0.0f, 4.0f, 0.1f)
		.Field("snapSpriteToPixel", "Pixel Snap Sprite", &PlayerController::snapSpriteToPixel)
		.Group("Jumping & Gravity")
		.Field("enableJump", "Enable Jump", &PlayerController::enableJump)
		.Field("jumpHeight", "Jump Height (u)", &PlayerController::jumpHeight, 0.5f, 20.0f, 0.25f)
		.Field("maxJumps", "Max Jumps", &PlayerController::maxJumps, 0.0f, 6.0f, 1.0f)
		.Field("airJumpHeightMultiplier", "Air Jump Mult", &PlayerController::airJumpHeightMultiplier, 0.2f, 1.5f, 0.05f)
		.Field("gravity", "Gravity (u/s2)", &PlayerController::gravity, 5.0f, 200.0f, 2.0f)
		.Field("descendingGravityFactor", "Fall Gravity Mult", &PlayerController::descendingGravityFactor, 0.5f, 3.0f, 0.05f)
		.Field("terminalVelocity", "Max Fall Speed", &PlayerController::terminalVelocity, 5.0f, 100.0f, 1.0f)
		.Field("enableVariableJump", "Variable Jump", &PlayerController::enableVariableJump)
		.Field("jumpCutMultiplier", "Jump Cut Mult", &PlayerController::jumpCutMultiplier, 0.1f, 1.0f, 0.05f)
		.Field("enableApexHang", "Apex Hang", &PlayerController::enableApexHang)
		.Field("apexVelocityThreshold", "Apex Threshold", &PlayerController::apexVelocityThreshold, 0.0f, 10.0f, 0.25f)
		.Field("apexGravityFactor", "Apex Gravity Mult", &PlayerController::apexGravityFactor, 0.1f, 1.5f, 0.05f)
		.Field("coyoteTime", "Coyote Time", &PlayerController::coyoteTime, 0.0f, 0.5f, 0.01f)
		.Field("jumpBufferTime", "Jump Buffer", &PlayerController::jumpBufferTime, 0.0f, 0.5f, 0.01f)
		.Field("enableCornerCorrection", "Corner Nudge", &PlayerController::enableCornerCorrection)
		.Field("cornerCorrectionDistance", "Nudge Dist (u)", &PlayerController::cornerCorrectionDistance, 0.05f, 1.0f, 0.05f)
		.Group("Crouching")
		.Field("enableCrouch", "Enable Crouch", &PlayerController::enableCrouch)
		.Field("crouchSpeedMultiplier", "Crouch Speed Mult", &PlayerController::crouchSpeedMultiplier, 0.1f, 1.0f, 0.05f)
		.Field("crouchColliderHeightScale", "Crouch Height", &PlayerController::crouchColliderHeightScale, 0.25f, 0.95f, 0.05f)
		.Group("Dashing")
		.Field("enableDash", "Enable Dash", &PlayerController::enableDash)
		.Field("dashSpeedMultiplier", "Dash Speed Mult", &PlayerController::dashSpeedMultiplier, 1.0f, 6.0f, 0.1f)
		.Field("dashDuration", "Dash Duration", &PlayerController::dashDuration, 0.04f, 0.6f, 0.01f)
		.Field("dashCooldown", "Dash Cooldown", &PlayerController::dashCooldown, 0.0f, 3.0f, 0.05f)
		.Field("maxAirDashes", "Max Air Dashes", &PlayerController::maxAirDashes, 0.0f, 5.0f, 1.0f)
		.Field("dashGravityScale", "Dash Gravity", &PlayerController::dashGravityScale, 0.0f, 1.0f, 0.05f)
		.Field("dashAllowVertical", "8-Way Dash", &PlayerController::dashAllowVertical)
		.Field("dashEndVelocityFactor", "Dash End Keep", &PlayerController::dashEndVelocityFactor, 0.0f, 1.0f, 0.05f)
		.Group("Wall Movement")
		.Field("enableWallSlide", "Enable Wall Slide", &PlayerController::enableWallSlide)
		.Field("wallSlideSpeed", "Slide Speed (u/s)", &PlayerController::wallSlideSpeed, 0.5f, 15.0f, 0.5f)
		.Field("enableWallJump", "Enable Wall Jump", &PlayerController::enableWallJump)
		.Field("wallJumpForce", "Wall Jump (u/s)", &PlayerController::wallJumpForce)
		.Field("wallJumpLockTime", "Wall Lock Sec", &PlayerController::wallJumpLockTime, 0.0f, 0.5f, 0.02f)
		.Group("Climbing & World")
		.Field("enableClimbing", "Enable Climbing", &PlayerController::enableClimbing)
		.Field("climbSpeed", "Climb Speed (u/s)", &PlayerController::climbSpeed, 1.0f, 30.0f, 0.5f)
		.Field("enableDropThrough", "One-Way Drop", &PlayerController::enableDropThrough)
		.Field("enableSwimming", "Fluid Swimming", &PlayerController::enableSwimming)
		.Field("spawnPosition", "Spawn Pos", &PlayerController::spawnPosition)
		.Group("Input Bindings")
		.Field("moveHorizontalAxis", "Horizontal Axis", &PlayerController::moveHorizontalAxis)
		.Field("moveVerticalAxis", "Vertical Axis", &PlayerController::moveVerticalAxis)
		.Field("jumpAction", "Jump Action", &PlayerController::jumpAction)
		.Field("dashAction", "Dash Action", &PlayerController::dashAction)
		.Field("crouchAction", "Crouch Action", &PlayerController::crouchAction);

	ReflectComponent<Camera>("Camera", "Camera", "Rendering")
		.Field("orthoHeight", "View Height (Units)", &Camera::orthoHeight, 2.0f, 80.0f, 0.5f)
		.Field("targetZoom", "Zoom", &Camera::targetZoom, 0.25f, 4.0f, 0.1f)
		.Field("zoomSmoothSpeed", "Zoom Smooth", &Camera::zoomSmoothSpeed, 0.5f, 30.0f, 0.5f)
		.Field("clampToBounds", "Clamp Bounds", &Camera::clampToBounds)
		.Field("boundsMin", "Bounds Min", &Camera::boundsMin)
		.Field("boundsMax", "Bounds Max", &Camera::boundsMax)
		.Field("shakeDecay", "Shake Decay", &Camera::shakeDecay, 0.2f, 10.0f, 0.1f)
		.Field("maxShakeOffset", "Max Shake Px", &Camera::maxShakeOffset, 0.0f, 100.0f, 1.0f)
		.Field("maxShakeAngleDeg", "Max Shake Deg", &Camera::maxShakeAngleDeg, 0.0f, 15.0f, 0.5f);

	ReflectComponent<CameraTarget>("CameraTarget", "Camera Target", "Rendering")
		.Field("offset", "Offset", &CameraTarget::offset)
		.Field("smoothSpeed", "Smooth Speed", &CameraTarget::smoothSpeed, 0.1f, 60.0f, 0.5f)
		.Field("deadzone", "Deadzone", &CameraTarget::deadzone)
		.Field("enableLookahead", "Lookahead", &CameraTarget::enableLookahead)
		.Field("lookaheadDistance", "Lookahead Dist", &CameraTarget::lookaheadDistance)
		.Field("lookaheadSmoothSpeed", "Lookahead Smooth", &CameraTarget::lookaheadSmoothSpeed, 0.5f, 30.0f, 0.5f);

	ReflectComponent<ParallaxLayer>("ParallaxLayer", "Parallax Layer", "Rendering")
		.Require<SpriteComponent>()
		.Field("scrollFactor", "Scroll Factor", &ParallaxLayer::scrollFactor)
		.Field("autoScrollSpeed", "Auto Scroll", &ParallaxLayer::autoScrollSpeed)
		.Field("repeatX", "Repeat X", &ParallaxLayer::repeatX)
		.Field("repeatY", "Repeat Y", &ParallaxLayer::repeatY);

	ReflectComponent<AudioEmitter>("AudioEmitter", "Audio Emitter", "Audio")
		.Field("clipId", "Audio Clip", &AudioEmitter::clipId, FieldType::AssetAudio)
		.Field("channelName", "Bus Channel", &AudioEmitter::channelName)
		.Field("volume", "Volume", &AudioEmitter::volume, 0.0f, 2.0f, 0.05f)
		.Field("pitch", "Pitch", &AudioEmitter::pitch, 0.25f, 3.0f, 0.05f)
		.Field("pitchVariance", "Pitch Variance", &AudioEmitter::pitchVariance, 0.0f, 0.5f, 0.02f)
		.Field("loop", "Loop", &AudioEmitter::loop)
		.Field("playOnStart", "Play On Start", &AudioEmitter::playOnStart)
		.Field("spatial", "3D Spatial", &AudioEmitter::spatial)
		.Field("minDistance", "Min Distance", &AudioEmitter::minDistance, 1.0f, 500.0f, 4.0f)
		.Field("maxDistance", "Max Distance", &AudioEmitter::maxDistance, 32.0f, 2000.0f, 16.0f)
		.Field("rolloff", "Rolloff", &AudioEmitter::rolloff, 0.0f, 4.0f, 0.1f);

	ReflectComponent<ScenePortal>("ScenePortal", "Scene Portal", "Gameplay")
		.Group("Destination")
		.Field("enabled", "Enabled", &ScenePortal::enabled)
		.Field("targetScene", "Target Scene", &ScenePortal::targetScene)
		.Field("targetSpawnTag", "Spawn Entity Name", &ScenePortal::targetSpawnTag)
		.Field("useSpawnPosition", "Use Spawn Pos", &ScenePortal::useSpawnPosition)
		.Field("spawnPosition", "Spawn Pos (px)", &ScenePortal::spawnPosition)
		.Group("Trigger")
		.Field("halfExtents", "Trigger Half (u)", &ScenePortal::halfExtents)
		.Field("offset", "Trigger Offset (u)", &ScenePortal::offset)
		.Field("requireInteract", "Require Interact", &ScenePortal::requireInteract)
		.Field("interactAction", "Interact Action", &ScenePortal::interactAction)
		.Group("Transition")
		.EnumField("transitionType", "Style", &ScenePortal::transitionType, {
			"None", "Fade", "Iris", "Wipe Left", "Wipe Right", "Wipe Up", "Wipe Down", "Diamond", "Pixelate"
		})
		.Field("transitionOutDuration", "Out Sec", &ScenePortal::transitionOutDuration, 0.0f, 4.0f, 0.05f)
		.Field("transitionInDuration", "In Sec", &ScenePortal::transitionInDuration, 0.0f, 4.0f, 0.05f)
		.Field("transitionColor", "Color", &ScenePortal::transitionColor, FieldType::Color3)
		.Field("transitionSoftness", "Softness", &ScenePortal::transitionSoftness, 0.001f, 0.5f, 0.01f)
		.Field("transitionFocusPlayer", "Focus Player", &ScenePortal::transitionFocusPlayer);

	ReflectComponent<UILayoutComponent>("UILayoutComponent", "UI Layout", "UI")
		.Field("layoutId", "UI Layout", &UILayoutComponent::layoutId, FieldType::AssetUILayout)
		.Field("visible", "Visible", &UILayoutComponent::visible)
		.Field("loadInEditor", "Show In Editor", &UILayoutComponent::loadInEditor)
		.Field("zOrderOffset", "Z-Order Offset", &UILayoutComponent::zOrderOffset);

	RegisterFixedComponentUpdate("PlayerController", UpdatePlayer);

	RegisterComponentUpdate("Camera", UpdateCameras, { "UI" });
	RegisterComponentUpdate("AudioEmitter", UpdateAudioEmitters, {}, true);
	RegisterComponentUpdate("Sprite", UpdateSprites, { "Animation", "Camera" });

	return true;
}

void Registry::Shutdown()
{
	Logger::Trace("Shutting Down Component Registry...");

	for (ISparseSet* pool : componentPools)
	{
		delete pool;
	}

	engineLocked = false;
	projectComponentHashes.Clear();
	componentPools.Clear();
	componentSetMap.Clear();
	transforms.Clear();
	previousTransforms.Clear();
	aliveFlags.Clear();
	activeEntities.Clear();
	freeEntities.Clear();
	registeredComponentUpdates.Clear();
	executionWaves.Clear();
	registeredFixedUpdates.Clear();
	fixedExecutionWaves.Clear();
	ComponentReflection::Clear();
}

static void ExecuteWaves(const Vector<ComponentExecutionWave>& waves)
{
	for (U64 wi = 0; wi < waves.Size(); ++wi)
	{
		const ComponentExecutionWave& wave = waves[wi];
		const U32 parCount = static_cast<U32>(wave.parallel.Size());
		const U32 mainCount = static_cast<U32>(wave.mainThread.Size());

		if (parCount > 0 && (mainCount > 0 || parCount > 1))
		{
			enki::TaskSet waveTask(parCount, [&wave](enki::TaskSetPartition range, U32)
			{
				const U32 start = static_cast<const volatile U32&>(range.start);
				const U32 end = static_cast<const volatile U32&>(range.end);
				for (U32 i = start; i < end; ++i)
				{
					wave.parallel[i].updateFunc();
				}
			});

			Nihility::scheduler.AddTaskSetToPipe(&waveTask);

			for (U32 i = 0; i < mainCount; ++i)
			{
				NH_PROFILE_CPU_SCOPE_AUTO(wave.mainThread[i].name.CStr());
				wave.mainThread[i].updateFunc();
			}

			Nihility::scheduler.WaitforTask(&waveTask);
		}
		else
		{
			for (U32 i = 0; i < mainCount; ++i)
			{
				NH_PROFILE_CPU_SCOPE_AUTO(wave.mainThread[i].name.CStr());
				wave.mainThread[i].updateFunc();
			}
			for (U32 i = 0; i < parCount; ++i)
			{
				NH_PROFILE_CPU_SCOPE_AUTO(wave.parallel[i].name.CStr());
				wave.parallel[i].updateFunc();
			}
		}
	}
}

void Registry::Update()
{
	ExecuteWaves(executionWaves);
}

void Registry::FixedUpdate()
{
	SnapshotPreviousTransforms();
	ExecuteWaves(fixedExecutionWaves);
}

Entity Registry::CreateEntity(const Transform2D& transform)
{
	Entity entity;

	if (!freeEntities.Empty())
	{
		entity.id = freeEntities.Back();
		freeEntities.Pop();

		transforms[entity.id] = transform;
		previousTransforms[entity.id] = transform;
		aliveFlags[entity.id] = 1;
	}
	else
	{
		entity.id = (U32)transforms.Size();
		transforms.Push(transform);
		previousTransforms.Push(transform);
		aliveFlags.Push(1);
	}

	activeEntities.Push(entity.id);
	return entity;
}

Entity Registry::CreateEntity(Vector2 position, Vector2 scale, F32 rotation)
{
	Transform2D t{};
	t.position = position;
	t.scale = scale;
	t.rotation = rotation;

	return CreateEntity(t);
}

Entity Registry::CreateEntityWithId(const Transform2D& transform, U32 id)
{
	transforms[id] = transform;
	previousTransforms[id] = transform;
	activeEntities.Push(id);
	return { id };
}

void Registry::DestroyEntity(Entity& entity)
{
	if (entity.id == U32_MAX || !IsAlive(entity.id))
	{
		entity.id = U32_MAX;
		return;
	}

	const U32 targetId = entity.id;
	aliveFlags[targetId] = 0;

	// Detach from parent and collect children before removing components
	Vector<U32> childrenToDestroy;
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	if (hierSet.Has(targetId))
	{
		EntityHierarchy& hier = hierSet.Get(targetId);
		if (hier.parent != U32_MAX && IsAlive(hier.parent) && hierSet.Has(hier.parent))
		{
			Vector<U32>& parentChildren = hierSet.Get(hier.parent).children;
			U64 idx = parentChildren.Find(targetId);
			if (idx != U64_MAX)
			{
				parentChildren.Remove(idx);
			}
		}
		childrenToDestroy = hier.children;
	}

	SparseSet<UIHierarchy>& uiHierSet = GetSet<UIHierarchy>();
	if (uiHierSet.Has(targetId))
	{
		UIHierarchy& uiHier = uiHierSet.Get(targetId);
		if (uiHier.parent.Valid() && IsAlive(uiHier.parent.Id()) && uiHierSet.Has(uiHier.parent.Id()))
		{
			Vector<Entity>& parentChildren = uiHierSet.Get(uiHier.parent.Id()).children;
			for (U64 i = 0; i < parentChildren.Size(); ++i)
			{
				if (parentChildren[i].Id() == targetId)
				{
					parentChildren.Remove(i);
					break;
				}
			}
		}
		for (Entity uiChild : uiHier.children)
		{
			if (uiChild.Valid() && IsAlive(uiChild.Id()))
			{
				childrenToDestroy.Push(uiChild.Id());
			}
		}
	}

	U64 activeIndex = activeEntities.Find(targetId);
	if (activeIndex != U64_MAX)
	{
		activeEntities.RemoveSwap(activeIndex);
	}

	for (ISparseSet* pool : componentPools)
	{
		if (pool->Has(targetId))
		{
			pool->Remove(targetId);
		}
	}

	freeEntities.Push(targetId);
	entity.id = U32_MAX;

	for (U32 childId : childrenToDestroy)
	{
		if (IsAlive(childId))
		{
			Entity child{ childId };
			DestroyEntity(child);
		}
	}
}

Entity Registry::GetEntity(U32 id)
{
	return IsAlive(id) ? Entity(id) : Entity{};
}

static Vector2 RotateVec2(const Vector2& v, F32 radians)
{
	if (std::abs(radians) < 1e-6f) { return v; }
	const F32 c = std::cos(radians);
	const F32 s = std::sin(radians);
	return { v.x * c - v.y * s, v.x * s + v.y * c };
}

static Transform2D ComposeWorldTransform(const Transform2D& parentWorld, const Transform2D& local)
{
	Transform2D world{};
	world.position = parentWorld.position + RotateVec2(local.position, parentWorld.rotation);
	world.scale = local.scale; // 2D sprite pixel dimensions stay independent of parent quad size
	world.rotation = parentWorld.rotation + local.rotation;
	return world;
}

static Transform2D InterpolateLocalTransform(const Transform2D& prev, const Transform2D& curr, F32 alpha)
{
	Transform2D result{};
	result.position = Math::Mix(prev.position, curr.position, alpha);
	result.scale = Math::Mix(prev.scale, curr.scale, alpha);

	constexpr F32 TwoPi = 6.28318530718f;
	constexpr F32 Pi = 3.14159265359f;
	F32 diff = std::fmod(curr.rotation - prev.rotation, TwoPi);
	if (diff > Pi) { diff -= TwoPi; }
	else if (diff < -Pi) { diff += TwoPi; }
	result.rotation = prev.rotation + diff * alpha;
	return result;
}

Transform2D& Registry::GetTransform(U32 id)
{
	return transforms[id];
}

Transform2D Registry::GetWorldTransform(U32 id)
{
	if (id >= transforms.Size()) { return {}; }
	U32 parentId = GetParent(id);
	if (parentId == U32_MAX) { return transforms[id]; }

	// Collect ancestor chain (bounded to guard against any corrupted data)
	U32 chain[32]{};
	U32 depth = 0;
	U32 cur = id;
	while (cur != U32_MAX && depth < 32u)
	{
		chain[depth++] = cur;
		cur = GetParent(cur);
	}

	Transform2D world = transforms[chain[depth - 1]];
	for (I32 i = static_cast<I32>(depth) - 2; i >= 0; --i)
	{
		world = ComposeWorldTransform(world, transforms[chain[i]]);
	}
	return world;
}

void Registry::SetWorldPosition(U32 id, const Vector2& worldPos)
{
	if (id >= transforms.Size()) { return; }
	U32 parentId = GetParent(id);
	if (parentId == U32_MAX)
	{
		transforms[id].position = worldPos;
		return;
	}
	Transform2D parentWorld = GetWorldTransform(parentId);
	transforms[id].position = RotateVec2(worldPos - parentWorld.position, -parentWorld.rotation);
}

void Registry::SetWorldRotation(U32 id, F32 worldRot)
{
	if (id >= transforms.Size()) { return; }
	U32 parentId = GetParent(id);
	if (parentId == U32_MAX)
	{
		transforms[id].rotation = worldRot;
		return;
	}
	Transform2D parentWorld = GetWorldTransform(parentId);
	transforms[id].rotation = worldRot - parentWorld.rotation;
}

Transform2D Registry::GetInterpolatedTransform(U32 id)
{
	if (id >= transforms.Size()) { return {}; }

	const bool interpolate = (SceneManager::CurrentState() == EngineState::Playing && id < previousTransforms.Size());
	const F32 alpha = interpolate ? Time::FixedAlpha() : 1.0f;

	U32 parentId = GetParent(id);
	if (parentId == U32_MAX)
	{
		return interpolate ? InterpolateLocalTransform(previousTransforms[id], transforms[id], alpha) : transforms[id];
	}

	U32 chain[32]{};
	U32 depth = 0;
	U32 cur = id;
	while (cur != U32_MAX && depth < 32u)
	{
		chain[depth++] = cur;
		cur = GetParent(cur);
	}

	U32 rootId = chain[depth - 1];
	Transform2D world = (interpolate && rootId < previousTransforms.Size())
		? InterpolateLocalTransform(previousTransforms[rootId], transforms[rootId], alpha)
		: transforms[rootId];
	for (I32 i = static_cast<I32>(depth) - 2; i >= 0; --i)
	{
		U32 entId = chain[i];
		Transform2D localT = (interpolate && entId < previousTransforms.Size())
			? InterpolateLocalTransform(previousTransforms[entId], transforms[entId], alpha)
			: transforms[entId];
		world = ComposeWorldTransform(world, localT);
	}
	return world;
}

bool Registry::SetParent(U32 childId, U32 parentId, bool keepWorldTransform)
{
	if (!IsAlive(childId)) { return false; }
	if (parentId != U32_MAX)
	{
		if (!IsAlive(parentId) || childId == parentId) { return false; }
		if (IsDescendantOf(parentId, childId)) { return false; } // Prevent cycles
	}

	const U32 oldParent = GetParent(childId);
	if (oldParent == parentId) { return true; }

	const Transform2D oldWorld = keepWorldTransform ? GetWorldTransform(childId) : Transform2D{};

	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();

	// Detach from old parent
	if (oldParent != U32_MAX && IsAlive(oldParent) && hierSet.Has(oldParent))
	{
		Vector<U32>& oldChildren = hierSet.Get(oldParent).children;
		U64 idx = oldChildren.Find(childId);
		if (idx != U64_MAX)
		{
			oldChildren.Remove(idx);
		}
	}

	// Update child's parent pointer
	if (parentId != U32_MAX)
	{
		EntityHierarchy& childHier = hierSet.Has(childId) ? hierSet.Get(childId) : hierSet.Add(childId);
		childHier.parent = parentId;

		EntityHierarchy& parentHier = hierSet.Has(parentId) ? hierSet.Get(parentId) : hierSet.Add(parentId);
		if (parentHier.children.Find(childId) == U64_MAX)
		{
			parentHier.children.Push(childId);
		}
	}
	else if (hierSet.Has(childId))
	{
		hierSet.Get(childId).parent = U32_MAX;
	}

	if (keepWorldTransform)
	{
		if (parentId != U32_MAX)
		{
			const Transform2D parentWorld = GetWorldTransform(parentId);
			transforms[childId].position = RotateVec2(oldWorld.position - parentWorld.position, -parentWorld.rotation);
			transforms[childId].rotation = oldWorld.rotation - parentWorld.rotation;
			transforms[childId].scale = oldWorld.scale;
		}
		else
		{
			transforms[childId] = oldWorld;
		}
		SyncPreviousTransform(childId);
	}

	return true;
}

void Registry::RemoveParent(U32 childId, bool keepWorldTransform)
{
	SetParent(childId, U32_MAX, keepWorldTransform);
}

I32 Registry::GetSortOrder(U32 entityId)
{
	if (!IsAlive(entityId)) { return 0; }
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	if (!hierSet.Has(entityId)) { return 0; }
	return hierSet.Get(entityId).sortOrder;
}

void Registry::SetSortOrder(U32 entityId, I32 order)
{
	if (!IsAlive(entityId)) { return; }
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	EntityHierarchy& h = hierSet.Has(entityId) ? hierSet.Get(entityId) : hierSet.Add(entityId);
	h.sortOrder = order;
}

bool Registry::ReorderEntity(U32 entityId, U32 newParentId, I32 insertIndex, bool keepWorldTransform)
{
	if (!IsAlive(entityId)) { return false; }
	if (newParentId != U32_MAX)
	{
		if (!IsAlive(newParentId) || entityId == newParentId || IsDescendantOf(newParentId, entityId))
		{
			return false;
		}
	}

	if (GetParent(entityId) != newParentId)
	{
		if (!SetParent(entityId, newParentId, keepWorldTransform))
		{
			return false;
		}
	}

	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();

	if (newParentId != U32_MAX)
	{
		EntityHierarchy& parentHier = hierSet.Has(newParentId) ? hierSet.Get(newParentId) : hierSet.Add(newParentId);
		Vector<U32>& kids = parentHier.children;

		const U64 oldIdx = kids.Find(entityId);
		if (oldIdx != U64_MAX)
		{
			kids.Remove(oldIdx);
		}

		U64 targetIdx = (insertIndex < 0) ? kids.Size() : Math::Min(static_cast<U64>(insertIndex), kids.Size());
		kids.Insert(targetIdx, entityId);

		for (U64 i = 0; i < kids.Size(); ++i)
		{
			const U32 cid = kids[i];
			EntityHierarchy& ch = hierSet.Has(cid) ? hierSet.Get(cid) : hierSet.Add(cid);
			ch.sortOrder = static_cast<I32>(i);
		}
		return true;
	}

	// Root-level reordering: collect all root world entities in their current deterministic order
	Vector<U32> gameEnts = GetGameEntities();
	SparseSet<UIRect>& uiRectSet = GetSet<UIRect>();
	SparseSet<UIHierarchy>& uiHierSet = GetSet<UIHierarchy>();

	Vector<U32> roots;
	roots.Reserve(gameEnts.Size());
	for (U32 id : gameEnts)
	{
		if (id == entityId || uiRectSet.Has(id) || uiHierSet.Has(id)) { continue; }
		if (GetParent(id) == U32_MAX)
		{
			roots.Push(id);
		}
	}

	std::sort(roots.begin(), roots.end(), [&hierSet](U32 a, U32 b) {
		const bool ha = hierSet.Has(a);
		const bool hb = hierSet.Has(b);
		const I32 oa = ha ? hierSet.Get(a).sortOrder : I32_MAX;
		const I32 ob = hb ? hierSet.Get(b).sortOrder : I32_MAX;
		if (oa != ob) { return oa < ob; }
		return a < b;
	});

	const U64 targetIdx = (insertIndex < 0) ? roots.Size() : Math::Min(static_cast<U64>(insertIndex), roots.Size());
	roots.Insert(targetIdx, entityId);

	for (U64 i = 0; i < roots.Size(); ++i)
	{
		const U32 rid = roots[i];
		EntityHierarchy& rh = hierSet.Has(rid) ? hierSet.Get(rid) : hierSet.Add(rid);
		rh.parent = U32_MAX;
		rh.sortOrder = static_cast<I32>(i);
	}

	return true;
}

U32 Registry::GetParent(U32 entityId)
{
	if (!IsAlive(entityId)) { return U32_MAX; }
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	if (!hierSet.Has(entityId)) { return U32_MAX; }
	U32 p = hierSet.Get(entityId).parent;
	return (p != U32_MAX && IsAlive(p)) ? p : U32_MAX;
}

const Vector<U32>& Registry::GetChildren(U32 entityId)
{
	static const Vector<U32> kEmptyChildren{};
	if (!IsAlive(entityId)) { return kEmptyChildren; }
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	if (!hierSet.Has(entityId)) { return kEmptyChildren; }
	return hierSet.Get(entityId).children;
}

bool Registry::IsDescendantOf(U32 entityId, U32 potentialAncestorId)
{
	if (entityId == U32_MAX || potentialAncestorId == U32_MAX) { return false; }
	U32 cur = GetParent(entityId);
	U32 guard = 0;
	while (cur != U32_MAX && guard < 64u)
	{
		if (cur == potentialAncestorId) { return true; }
		cur = GetParent(cur);
		++guard;
	}
	return false;
}

U32 Registry::GetHierarchyDepth(U32 entityId)
{
	U32 depth = 0;
	U32 cur = GetParent(entityId);
	while (cur != U32_MAX && depth < 64u)
	{
		++depth;
		cur = GetParent(cur);
	}
	return depth;
}

void Registry::SnapshotPreviousTransforms()
{
	const U64 count = transforms.Size();
	if (previousTransforms.Size() != count)
	{
		previousTransforms.Resize(count);
	}
	if (count > 0)
	{
		std::memcpy(previousTransforms.Data(), transforms.Data(), count * sizeof(Transform2D));
	}
}

void Registry::SyncPreviousTransform(U32 id)
{
	if (id < transforms.Size() && id < previousTransforms.Size())
	{
		previousTransforms[id] = transforms[id];
	}
}

void Registry::RegisterComponentUpdate(const String& name, ComponentUpdateFn func, const Vector<String>& dependencies, bool allowParallel)
{
	registeredComponentUpdates.Push({ name, func, dependencies, engineLocked, allowParallel });
}

void Registry::RegisterFixedComponentUpdate(const String& name, ComponentUpdateFn func, const Vector<String>& dependencies, bool allowParallel)
{
	registeredFixedUpdates.Push({ name, func, dependencies, engineLocked, allowParallel });
}

Vector<U32> Registry::GetGameEntities()
{
	Vector<U32> gameEntities;
	gameEntities.Reserve(activeEntities.Size());

	SparseSet<NoSerialization>& noSerializationSet = GetSet<NoSerialization>();

	for (U32 id : activeEntities)
	{
		if (!noSerializationSet.Has(id))
		{
			gameEntities.Push(id);
		}
	}

	return gameEntities;
}

void Registry::ClearGameEntities()
{
	Vector<U32> toDestroy = GetGameEntities();

	for (U32 id : toDestroy)
	{
		Entity entity{ id };
		DestroyEntity(entity);
	}
}

bool Registry::IsAlive(U32 id)
{
	return id < aliveFlags.Size() && aliveFlags[id] != 0;
}

void Registry::SaveStateToMemory(Vector<U8>& outBytes)
{
	DataWriter writer;

	Vector<U32> entities = GetGameEntities();
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();
	std::sort(entities.begin(), entities.end(), [&hierSet](U32 a, U32 b) {
		const I32 oa = hierSet.Has(a) ? hierSet.Get(a).sortOrder : I32_MAX;
		const I32 ob = hierSet.Has(b) ? hierSet.Get(b).sortOrder : I32_MAX;
		if (oa != ob) { return oa < ob; }
		return a < b;
	});
	writer.Write((U32)entities.Size());

	for (U32 entityId : entities)
	{
		writer.Write(entityId);
		writer.Write(transforms[entityId]);

		U32 componentCount = 0;
		for (ISparseSet* set : componentPools)
		{
			if (set->Has(entityId)) { ++componentCount; }
		}
		writer.Write(componentCount);

		for (ISparseSet* set : componentPools)
		{
			if (set->Has(entityId))
			{
				writer.Write(set->GetTypeHash());

				DataWriter compWriter;
				set->Serialize(entityId, compWriter);

				writer.Write((U64)compWriter.Size());
				writer.Append(compWriter);
			}
		}
	}

	outBytes.Resize(writer.Size());
	if (writer.Size() > 0)
	{
		std::memcpy(outBytes.Data(), writer.Data(), writer.Size());
	}
}

bool Registry::SaveState(StringView virtualPath)
{
	Vector<U8> bytes;
	SaveStateToMemory(bytes);
	return FileIO::WriteFileSync(virtualPath, bytes.Data(), bytes.Size());
}

Vector<Entity> Registry::LoadStateFromMemory(const void* data, U64 size, Hashmap<U32, U32>* outIdRemap)
{
	Vector<Entity> loadedEntities;
	if (!data || size == 0) { return loadedEntities; }

	ClearGameEntities();

	DataReader reader(const_cast<void*>(data), size);

	U32 entityCount = 0;
	reader.Read(entityCount);

	loadedEntities.Reserve(entityCount);
	Hashmap<U32, U32> idRemap;

	for (U32 i = 0; i < entityCount; ++i)
	{
		U32 savedId = 0;
		reader.Read(savedId);

		Transform2D transform{};
		reader.Read(transform);

		Entity entity = CreateEntity(transform);
		U32 liveId = entity.Id();
		idRemap[savedId] = liveId;
		loadedEntities.Push(entity);

		U32 componentCount = 0;
		reader.Read(componentCount);

		for (U32 j = 0; j < componentCount; ++j)
		{
			U64 typeHash = 0;
			reader.Read(typeHash);

			U64 payloadSize = 0;
			reader.Read(payloadSize);

			if (void** setPtr = componentSetMap.Get(typeHash))
			{
				ISparseSet* set = static_cast<ISparseSet*>(*setPtr);
				DataReader compReader(reader.Pointer(), payloadSize);

				set->Deserialize(liveId, compReader);

				U64 bytesRead = compReader.Position();
				if (bytesRead != payloadSize)
				{
					Logger::Error("STREAM MISALIGNMENT DETECTED in Component Hash ", typeHash, "! Expected ", payloadSize, " bytes, read ", bytesRead, "!");
				}
				reader.Seek(static_cast<I64>(payloadSize));
			}
			else
			{
				Logger::Warn("Unregistered Component Hash ", typeHash, " with size ", payloadSize, "!");
				reader.Seek(payloadSize);
			}
		}
	}

	EntityRemapper remapper{ idRemap };
	SparseSet<EntityHierarchy>& hierSet = GetSet<EntityHierarchy>();

	I32 nextSortOrder = 0;
	for (U64 idx = 0; idx < loadedEntities.Size(); ++idx)
	{
		const U32 id = loadedEntities[idx].Id();
		if (hierSet.Has(id))
		{
			nextSortOrder = Math::Max(nextSortOrder, hierSet.Get(id).sortOrder + 1);
		}
	}

	for (U64 idx = 0; idx < loadedEntities.Size(); ++idx)
	{
		U32 id = loadedEntities[idx].Id();

		for (ISparseSet* set : componentPools)
		{
			if (set->Has(id))
			{
				set->RemapEntities(id, remapper);
			}
		}

		// Preserve exact saved order even for entities that had no EntityHierarchy yet
		if (!hierSet.Has(id))
		{
			EntityHierarchy& h = hierSet.Add(id);
			h.parent = U32_MAX;
			h.sortOrder = nextSortOrder++;
		}

		if (HasComponent<SpriteComponent>(id))
		{
			const SpriteComponent& sprite = GetComponent<SpriteComponent>(id);
			if (sprite.textureId != InvalidAssetId)
			{
				Resources::Load<Texture>(sprite.textureId);
			}
			if (sprite.normalTextureId != InvalidAssetId)
			{
				Resources::Load<Texture>(sprite.normalTextureId);
			}
		}

		if (HasComponent<SpriteAnimator>(id))
		{
			const SpriteAnimator& anim = GetComponent<SpriteAnimator>(id);
			if (anim.controllerId != InvalidAssetId)
			{
				AnimationManager::Load(anim.controllerId);
			}
		}

		if (HasComponent<AudioEmitter>(id))
		{
			const AudioEmitter& emitter = GetComponent<AudioEmitter>(id);
			if (emitter.clipId != InvalidAssetId)
			{
				Resources::Load<AudioClip>(emitter.clipId);
			}
		}
	}

	PrefabManager::SyncAllInstances();
	if (outIdRemap) { *outIdRemap = Move(idRemap); }

	return loadedEntities;
}

Vector<Entity> Registry::LoadState(StringView virtualPath)
{
	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || !data.dataSize)
	{
		FileIO::FreeData(data);
		return {};
	}

	Vector<Entity> loaded = LoadStateFromMemory(data.buffer, data.dataSize);
	FileIO::FreeData(data);
	return loaded;
}

bool Registry::CompileComponentGraph()
{
	Logger::Trace("Compiling Component Graph...");

	auto CompileWaves = [](const Vector<ComponentNode>& nodes, Vector<ComponentExecutionWave>& outWaves, const char* label) -> bool
	{
		outWaves.Clear();

		Hashmap<String, U32> inDegree;
		Hashmap<String, Vector<String>> adjacencyList;
		Hashmap<String, U32> nodeIndexMap;

		for (U32 i = 0; i < static_cast<U32>(nodes.Size()); ++i)
		{
			inDegree[nodes[i].name] = 0;
			nodeIndexMap[nodes[i].name] = i;
		}

		for (const ComponentNode& node : nodes)
		{
			for (const String& dep : node.dependencies)
			{
				if (!nodeIndexMap.Contains(dep))
				{
					Logger::Error(label, " system '", node.name, "' depends on unregistered system '", dep, "'!");
					return false;
				}

				adjacencyList[dep].Push(node.name);
				inDegree[node.name]++;
			}
		}

		Vector<String> currentWaveNames;
		for (const ComponentNode& node : nodes)
		{
			if (inDegree[node.name] == 0)
			{
				currentWaveNames.Push(node.name);
			}
		}

		U32 processedCount = 0;
		while (!currentWaveNames.Empty())
		{
			ComponentExecutionWave wave{};
			Vector<String> nextWaveNames;

			for (const String& name : currentWaveNames)
			{
				const ComponentNode& node = nodes[nodeIndexMap[name]];
				ComponentWaveEntry entry{ node.name, node.updateFunc, node.allowParallel };
				if (node.allowParallel) { wave.parallel.Push(Move(entry)); }
				else                    { wave.mainThread.Push(Move(entry)); }
				processedCount++;

				if (Vector<String>* dependents = adjacencyList.Get(name))
				{
					for (const String& dependent : *dependents)
					{
						inDegree[dependent]--;
						if (inDegree[dependent] == 0)
						{
							nextWaveNames.Push(dependent);
						}
					}
				}
			}

			outWaves.Push(Move(wave));
			currentWaveNames = Move(nextWaveNames);
		}

		if (processedCount != nodes.Size())
		{
			Logger::Fatal("Circular dependency detected in ", label, " system graph!");
			return false;
		}

		return true;
	};

	return CompileWaves(registeredComponentUpdates, executionWaves, "Render") &&
		CompileWaves(registeredFixedUpdates, fixedExecutionWaves, "Fixed");
}

void* Registry::InternalGetOrCreateSet(U64 typeHash, void* (*Allocator)())
{
	if (void** existing = componentSetMap.Get(typeHash)) { return *existing; }

	void* newSet = Allocator();
	componentSetMap[typeHash] = newSet;
	componentPools.Push(static_cast<ISparseSet*>(newSet));

	if (engineLocked)
	{
		projectComponentHashes.Push(typeHash);
	}

	return newSet;
}

void Registry::LockEngineComponents()
{
	engineLocked = true;
}

void Registry::UnloadProjectComponents()
{
	for (U64 typeHash : projectComponentHashes)
	{
		void** found = componentSetMap.Get(typeHash);
		if (!found) { continue; }

		ISparseSet* setPtr = static_cast<ISparseSet*>(*found);
		componentSetMap.Remove(typeHash);

		U64 poolIdx = componentPools.Find(setPtr);
		if (poolIdx != U64_MAX)
		{
			componentPools.Remove(poolIdx);
		}

		delete setPtr;
	}
	projectComponentHashes.Clear();

	registeredComponentUpdates.RemoveAll([](const ComponentNode& node) { return node.isProjectScoped; });
	registeredFixedUpdates.RemoveAll([](const ComponentNode& node) { return node.isProjectScoped; });
	ComponentReflection::UnloadProjectComponents();

	CompileComponentGraph();
}