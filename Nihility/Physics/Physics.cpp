#include "Physics.hpp"

#include "Nihility.hpp"
#include "Tilemap.hpp"

#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Components/Registry.hpp"
#include "Resources/Scene.hpp"

#include "enkiTS/TaskScheduler.h"

#include <mutex>
#include <cmath>
#include <algorithm>

Physics::HitCallback Physics::hitCallback{};
Physics::HazardCallback Physics::hazardCallback{};
Physics::TriggerCallback Physics::triggerCallback{};
Physics::TileTriggerCallback Physics::tileTriggerCallback{};
Physics::CollisionCallback Physics::collisionCallback{};

Hashset<U64> Physics::activeTriggerPairs{};
Hashset<U64> Physics::activeTileTriggers{};

namespace
{
	constexpr F32 DefaultGravity = 900.0f;

	inline U64 PackPairKey(U32 a, U32 b)
	{
		return (static_cast<U64>(a) << 32) | static_cast<U64>(b);
	}

	inline U64 PackTileTriggerKey(U32 entityId, I32 tx, I32 ty)
	{
		const U64 xBits = static_cast<U64>(static_cast<U16>(tx & 0xFFFF));
		const U64 yBits = static_cast<U64>(static_cast<U16>(ty & 0xFFFF));
		return (static_cast<U64>(entityId) << 32) | (xBits << 16) | yBits;
	}

	inline bool LayersMatch(const ColliderAABB& a, const ColliderAABB& b)
	{
		return ((a.layer & b.mask) != 0u) && ((b.layer & a.mask) != 0u);
	}

	inline bool IsSolidTileType(U32 t)
	{
		return t == (U32)CollisionType::Solid || t == (U32)CollisionType::Slippery;
	}

	bool RayIntersectAABB(
		const Vector2& origin,
		const Vector2& dir,
		F32 maxDist,
		const Vector2& boxMin,
		const Vector2& boxMax,
		F32& outDist,
		Vector2& outNormal)
	{
		F32 tMin = 0.0f;
		F32 tMax = maxDist;
		Vector2 hitNormal{ 0.0f, 0.0f };

		if (std::abs(dir.x) < 1e-8f)
		{
			if (origin.x < boxMin.x || origin.x > boxMax.x) { return false; }
		}
		else
		{
			const F32 invD = 1.0f / dir.x;
			F32 t1 = (boxMin.x - origin.x) * invD;
			F32 t2 = (boxMax.x - origin.x) * invD;
			F32 nx = -1.0f;
			if (t1 > t2) { std::swap(t1, t2); nx = 1.0f; }
			if (t1 > tMin) { tMin = t1; hitNormal = { nx, 0.0f }; }
			tMax = std::min(tMax, t2);
			if (tMin > tMax) { return false; }
		}

		if (std::abs(dir.y) < 1e-8f)
		{
			if (origin.y < boxMin.y || origin.y > boxMax.y) { return false; }
		}
		else
		{
			const F32 invD = 1.0f / dir.y;
			F32 t1 = (boxMin.y - origin.y) * invD;
			F32 t2 = (boxMax.y - origin.y) * invD;
			F32 ny = -1.0f;
			if (t1 > t2) { std::swap(t1, t2); ny = 1.0f; }
			if (t1 > tMin) { tMin = t1; hitNormal = { 0.0f, ny }; }
			tMax = std::min(tMax, t2);
			if (tMin > tMax) { return false; }
		}

		outDist = tMin;
		outNormal = hitNormal;
		return true;
	}

	void RaycastTilesDDA(
		const Vector2& origin,
		const Vector2& dir,
		F32 maxDist,
		bool firstOnly,
		Vector<RaycastHit>& outHits)
	{
		const F32 tileSize = Tilemap::UnitSize();
		I32 tileX = static_cast<I32>(std::floor(origin.x / tileSize));
		I32 tileY = static_cast<I32>(std::floor(origin.y / tileSize));

		U32 startCol = Tilemap::GetTileCollision(tileX, tileY);
		if (IsSolidTileType(startCol))
		{
			RaycastHit h{};
			h.hit = true;
			h.hitTile = true;
			h.tileCoord = { tileX, tileY };
			h.tileCollisionType = startCol;
			h.point = origin;
			h.normal = -dir;
			h.distance = 0.0f;
			h.fraction = 0.0f;
			outHits.Push(h);
			if (firstOnly) { return; }
		}

		const I32 stepX = (dir.x > 0.0f) ? 1 : ((dir.x < 0.0f) ? -1 : 0);
		const I32 stepY = (dir.y > 0.0f) ? 1 : ((dir.y < 0.0f) ? -1 : 0);

		const F32 tDeltaX = (stepX != 0) ? std::abs(tileSize / dir.x) : 1e30f;
		const F32 tDeltaY = (stepY != 0) ? std::abs(tileSize / dir.y) : 1e30f;

		F32 nextBoundaryX = (stepX > 0) ? ((tileX + 1) * tileSize) : (tileX * tileSize);
		F32 nextBoundaryY = (stepY > 0) ? ((tileY + 1) * tileSize) : (tileY * tileSize);

		F32 tMaxX = (stepX != 0) ? ((nextBoundaryX - origin.x) / dir.x) : 1e30f;
		F32 tMaxY = (stepY != 0) ? ((nextBoundaryY - origin.y) / dir.y) : 1e30f;

		constexpr U32 MaxSteps = 1024;
		for (U32 step = 0; step < MaxSteps; ++step)
		{
			F32 t = 0.0f;
			Vector2 normal{ 0.0f, 0.0f };

			if (tMaxX < tMaxY)
			{
				t = tMaxX;
				tMaxX += tDeltaX;
				tileX += stepX;
				normal = { static_cast<F32>(-stepX), 0.0f };
			}
			else
			{
				t = tMaxY;
				tMaxY += tDeltaY;
				tileY += stepY;
				normal = { 0.0f, static_cast<F32>(-stepY) };
			}

			if (t > maxDist) { break; }

			const U32 col = Tilemap::GetTileCollision(tileX, tileY);
			const bool hitSolid = IsSolidTileType(col);
			const bool hitOneWay = (col == (U32)CollisionType::OneWay && normal.y < -0.5f);

			if (hitSolid || hitOneWay)
			{
				RaycastHit h{};
				h.hit = true;
				h.hitTile = true;
				h.tileCoord = { tileX, tileY };
				h.tileCollisionType = col;
				h.point = origin + dir * t;
				h.normal = normal;
				h.distance = t;
				h.fraction = (maxDist > 1e-6f) ? Math::Clamp(t / maxDist, 0.0f, 1.0f) : 0.0f;
				outHits.Push(h);
				if (firstOnly) { return; }
			}
		}
	}
}

bool Physics::Initialize()
{
	Registry::ReflectComponent<Rigidbody2D>("Rigidbody2D", "Rigidbody 2D", "Physics")
		.Field("gravityScale", "Gravity Scale", &Rigidbody2D::gravityScale, 0.0f, 5.0f, 0.1f)
		.Field("linearDrag", "Linear Drag", &Rigidbody2D::linearDrag, 0.0f, 20.0f, 0.1f)
		.Field("mass", "Mass", &Rigidbody2D::mass, 0.1f, 100.0f, 0.5f)
		.Field("useGravity", "Use Gravity", &Rigidbody2D::useGravity);

	Registry::ReflectComponent<ColliderAABB>("ColliderAABB", "Box Collider", "Physics")
		.Field("halfExtents", "Half Extents", &ColliderAABB::halfExtents)
		.Field("offset", "Offset", &ColliderAABB::offset)
		.Field("isTrigger", "Is Trigger", &ColliderAABB::isTrigger)
		.Field("isStatic", "Is Static", &ColliderAABB::isStatic)
		.Field("layer", "Layer Mask", &ColliderAABB::layer)
		.Field("mask", "Collide Mask", &ColliderAABB::mask)
		.Field("tag", "Tag", &ColliderAABB::tag);

	Registry::ReflectComponent<ColliderCircle>("ColliderCircle", "Circle Collider", "Physics")
		.Field("radius", "Radius (u)", &ColliderCircle::radius, 0.05f, 32.0f, 0.05f)
		.Field("offset", "Offset (u)", &ColliderCircle::offset)
		.Field("isTrigger", "Is Trigger", &ColliderCircle::isTrigger)
		.Field("isStatic", "Is Static", &ColliderCircle::isStatic)
		.Field("layer", "Layer Mask", &ColliderCircle::layer)
		.Field("mask", "Collide Mask", &ColliderCircle::mask)
		.Field("tag", "Tag", &ColliderCircle::tag);

	Registry::ReflectComponent<ColliderCapsule>("ColliderCapsule", "Capsule Collider", "Physics")
		.EnumField("direction", "Direction", &ColliderCapsule::direction, { "Vertical", "Horizontal" })
		.Field("radius", "Radius (u)", &ColliderCapsule::radius, 0.05f, 32.0f, 0.05f)
		.Field("height", "Height (u)", &ColliderCapsule::height, 0.1f, 64.0f, 0.05f)
		.Field("offset", "Offset (u)", &ColliderCapsule::offset)
		.Field("isTrigger", "Is Trigger", &ColliderCapsule::isTrigger)
		.Field("isStatic", "Is Static", &ColliderCapsule::isStatic)
		.Field("layer", "Layer Mask", &ColliderCapsule::layer)
		.Field("mask", "Collide Mask", &ColliderCapsule::mask)
		.Field("tag", "Tag", &ColliderCapsule::tag);

	Registry::ReflectComponent<MovingPlatform>("MovingPlatform", "Moving Platform", "Physics")
		.Group("Path")
		.Field("moveOffset", "Move Offset (u)", &MovingPlatform::moveOffset)
		.Field("speed", "Speed (u/s)", &MovingPlatform::speed, 0.0f, 64.0f, 0.25f)
		.Field("pauseAtEnds", "Pause Sec", &MovingPlatform::pauseAtEnds, 0.0f, 10.0f, 0.05f)
		.EnumField("moveMode", "Move Mode", &MovingPlatform::moveMode, { "Ping-Pong", "Loop", "Once", "Triggered" })
		.EnumField("easing", "Easing", &MovingPlatform::easing, { "Linear", "Smoothstep", "Ease In-Out Sine" })
		.Field("startPhase", "Start Phase", &MovingPlatform::startPhase, 0.0f, 1.0f, 0.05f)
		.Group("Behavior")
		.Field("active", "Active", &MovingPlatform::active)
		.Field("oneWay", "One-Way", &MovingPlatform::oneWay)
		.Field("carryRiders", "Carry Riders", &MovingPlatform::carryRiders)
		.Field("inheritVelocityOnJump", "Inherit Jump Vel", &MovingPlatform::inheritVelocityOnJump)
		.Field("jumpVelocityCarryFactor", "Jump Vel Factor", &MovingPlatform::jumpVelocityCarryFactor, 0.0f, 2.0f, 0.1f);

	Registry::ReflectComponent<Hurtbox>("Hurtbox", "Hurtbox", "Combat")
		.Field("halfExtents", "Half Extents", &Hurtbox::halfExtents)
		.Field("offset", "Offset", &Hurtbox::offset)
		.Field("teamId", "Team ID", &Hurtbox::teamId)
		.Field("isInvincible", "Invincible", &Hurtbox::isInvincible)
		.Field("iFrameDuration", "I-Frame Sec", &Hurtbox::iFrameDuration, 0.0f, 5.0f, 0.05f);

	Registry::ReflectComponent<Hitbox>("Hitbox", "Hitbox", "Combat")
		.Field("halfExtents", "Half Extents", &Hitbox::halfExtents)
		.Field("offset", "Offset", &Hitbox::offset)
		.Field("teamId", "Team ID", &Hitbox::teamId)
		.Field("damage", "Damage", &Hitbox::damage)
		.Field("knockback", "Knockback", &Hitbox::knockback)
		.Field("isActive", "Active", &Hitbox::isActive)
		.Field("stunDuration", "Stun Sec", &Hitbox::stunDuration, 0.0f, 5.0f, 0.05f);

	Registry::RegisterFixedComponentUpdate("Physics", Update, { "PlayerController" });

	return true;
}

void Physics::Shutdown()
{
	ClearCallbacks();
	activeTriggerPairs.Clear();
	activeTileTriggers.Clear();
}

void Physics::SetHitCallback(HitCallback callback) { hitCallback = Move(callback); }
void Physics::SetHazardCallback(HazardCallback callback) { hazardCallback = Move(callback); }
void Physics::SetTriggerCallback(TriggerCallback callback) { triggerCallback = Move(callback); }
void Physics::SetTileTriggerCallback(TileTriggerCallback callback) { tileTriggerCallback = Move(callback); }
void Physics::SetCollisionCallback(CollisionCallback callback) { collisionCallback = Move(callback); }

void Physics::ClearCallbacks()
{
	hitCallback = {};
	hazardCallback = {};
	triggerCallback = {};
	tileTriggerCallback = {};
	collisionCallback = {};
	activeTriggerPairs.Clear();
	activeTileTriggers.Clear();
}

void Physics::RespawnEntity(U32 entityId)
{
	if (!Registry::IsAlive(entityId)) { return; }

	if (Registry::HasComponent<PlayerController>(entityId))
	{
		PlayerController& pc = Registry::GetComponent<PlayerController>(entityId);
		Transform2D& transform = Registry::GetTransform(entityId);
		transform.position = pc.spawnPosition;
		Registry::SyncPreviousTransform(entityId);
		if (pc.colliderBaselineCaptured && Registry::HasComponent<ColliderAABB>(entityId))
		{
			ColliderAABB& col = Registry::GetComponent<ColliderAABB>(entityId);
			col.halfExtents = pc.baseColliderHalfExtents;
			col.offset = pc.baseColliderOffset;
		}
		pc.ResetRuntimeState();
	}

	if (Registry::HasComponent<Rigidbody2D>(entityId))
	{
		Rigidbody2D& body = Registry::GetComponent<Rigidbody2D>(entityId);
		body.velocity = { 0.0f, 0.0f };
		body.isGrounded = false;
		body.isTouchingCeiling = false;
		body.isAgainstWall = false;
		body.isOnSlippery = false;
		body.isInFluid = false;
		body.isOnClimbable = false;
		body.isClimbing = false;
		body.wallNormalX = 0.0f;
		body.dropThroughTimer = 0.0f;
		body.standingPlatformId = U32_MAX;
		body.platformVelocity = { 0.0f, 0.0f };
		body.onOneWayPlatform = false;
	}

	if (Registry::HasComponent<Hurtbox>(entityId))
	{
		Hurtbox& hurtbox = Registry::GetComponent<Hurtbox>(entityId);
		hurtbox.stunTimer = 0.0f;
		hurtbox.isInvincible = true;
		hurtbox.iFrameTimer = Math::Max(hurtbox.iFrameDuration, 0.5f);
	}
}

void Physics::Update()
{
	if (SceneManager::CurrentState() != EngineState::Playing)
	{
		if (SceneManager::CurrentState() == EngineState::Editor)
		{
			SparseSet<MovingPlatform>& platSet = Registry::GetSet<MovingPlatform>();
			for (U32 id : platSet.GetDenseEntities())
			{
				MovingPlatform& plat = platSet.Get(id);
				if (plat.initialized) { plat.ResetRuntime(); }
			}
		}
		return;
	}

	const F32 dt = (F32)Time::FixedDeltaTime();
	const F32 unitPx = Tilemap::UnitSize();

	// ---- Advance Moving Platforms & Carry Riders ----
	SparseSet<MovingPlatform>& platSet = Registry::GetSet<MovingPlatform>();
	SparseSet<ColliderAABB>& boxSet = Registry::GetSet<ColliderAABB>();
	SparseSet<ColliderCircle>& circleSet = Registry::GetSet<ColliderCircle>();
	SparseSet<ColliderCapsule>& capsuleSet = Registry::GetSet<ColliderCapsule>();
	SparseSet<Rigidbody2D>& rbSet = Registry::GetSet<Rigidbody2D>();
	std::span<const U32> rbEntities = rbSet.GetDenseEntities();
	std::span<const U32> platEntities = platSet.GetDenseEntities();

	auto BuildSweepProxy = [&](U32 entityId, ColliderAABB& outBox) -> bool {
		if (boxSet.Has(entityId))
		{
			outBox = boxSet.Get(entityId);
			return true;
		}
		if (circleSet.Has(entityId))
		{
			const ColliderCircle& cc = circleSet.Get(entityId);
			outBox.halfExtents = { cc.radius, cc.radius };
			outBox.offset = cc.offset;
			outBox.isTrigger = cc.isTrigger;
			outBox.isStatic = cc.isStatic;
			return true;
		}
		if (capsuleSet.Has(entityId))
		{
			const ColliderCapsule& cap = capsuleSet.Get(entityId);
			const F32 halfLen = Math::Max(cap.radius, cap.height * 0.5f);
			outBox.halfExtents = (cap.direction == CapsuleDirection::Vertical)
				? Vector2(cap.radius, halfLen)
				: Vector2(halfLen, cap.radius);
			outBox.offset = cap.offset;
			outBox.isTrigger = cap.isTrigger;
			outBox.isStatic = cap.isStatic;
			return true;
		}
		return false;
	};

	auto EvalPlatformEase = [](PlatformEasing easing, F32 t) -> F32 {
		switch (easing)
		{
		case PlatformEasing::Smoothstep:    return Easing::Evaluate(Ease::Smoothstep, t);
		case PlatformEasing::EaseInOutSine: return Easing::Evaluate(Ease::InOutSine, t);
		case PlatformEasing::Linear:
		default:                            return Easing::Evaluate(Ease::Linear, t);
		}
	};

	const bool hasPlatforms = !platEntities.empty();
	Hashmap<U32, U32> prevRiderPlatform;
	Hashmap<U32, F32> prevBodyPosY;

	if (hasPlatforms)
	{
		for (U32 id : platEntities)
		{
			if (!Registry::IsAlive(id)) { continue; }
			MovingPlatform& plat = platSet.Get(id);
			Transform2D& trans = Registry::GetTransform(id);

			const Vector2 offsetPx = plat.moveOffset * unitPx;
			const F32 pathDistUnits = Math::Length(plat.moveOffset);

			if (!plat.initialized)
			{
				plat.originPosition = trans.position;
				plat.progress = Math::Clamp(plat.startPhase, 0.0f, 1.0f);
				plat.direction = 1.0f;
				plat.pauseTimer = 0.0f;
				plat.triggered = false;
				plat.initialized = true;
				if (plat.progress > 0.0f)
				{
					trans.position = plat.originPosition + offsetPx * EvalPlatformEase(plat.easing, plat.progress);
					Registry::SyncPreviousTransform(id);
				}
			}

			const Vector2 oldPos = trans.position;
			plat.lastDelta = { 0.0f, 0.0f };
			plat.currentVelocity = { 0.0f, 0.0f };

			const bool canMove = plat.active && pathDistUnits > 1e-4f && plat.speed > 1e-4f &&
				(plat.moveMode != PlatformMoveMode::Triggered || plat.triggered);

			if (canMove)
			{
				if (plat.pauseTimer > 0.0f)
				{
					plat.pauseTimer = Math::Max(0.0f, plat.pauseTimer - dt);
				}
				else
				{
					const F32 dp = (plat.speed / pathDistUnits) * dt;
					plat.progress += dp * plat.direction;

					switch (plat.moveMode)
					{
					case PlatformMoveMode::PingPong:
						if (plat.progress >= 1.0f)
						{
							plat.progress = 1.0f;
							plat.direction = -1.0f;
							plat.pauseTimer = Math::Max(0.0f, plat.pauseAtEnds);
						}
						else if (plat.progress <= 0.0f)
						{
							plat.progress = 0.0f;
							plat.direction = 1.0f;
							plat.pauseTimer = Math::Max(0.0f, plat.pauseAtEnds);
						}
						break;

					case PlatformMoveMode::Loop:
						if (plat.progress >= 1.0f)
						{
							plat.progress = std::fmod(plat.progress, 1.0f);
							if (plat.pauseAtEnds > 0.0f)
							{
								plat.progress = 0.0f;
								plat.pauseTimer = plat.pauseAtEnds;
							}
						}
						break;

					case PlatformMoveMode::Once:
						if (plat.progress >= 1.0f)
						{
							plat.progress = 1.0f;
							plat.active = false;
						}
						break;

					case PlatformMoveMode::Triggered:
						if (plat.progress >= 1.0f)
						{
							plat.progress = 1.0f;
							plat.direction = -1.0f;
							plat.pauseTimer = Math::Max(0.0f, plat.pauseAtEnds);
						}
						else if (plat.progress <= 0.0f)
						{
							plat.progress = 0.0f;
							plat.direction = 1.0f;
							plat.triggered = false;
							plat.pauseTimer = 0.0f;
						}
						break;
					}
				}

				const Vector2 newPos = plat.originPosition + offsetPx * EvalPlatformEase(plat.easing, plat.progress);
				trans.position = newPos;
				plat.lastDelta = newPos - oldPos;
				plat.currentVelocity = (dt > 1e-6f) ? (plat.lastDelta / dt) : Vector2{ 0.0f, 0.0f };
			}
		}

		// Record pre-step rider state and carry riders currently standing on a moving platform
		for (U32 id : rbEntities)
		{
			if (!Registry::IsAlive(id) || platSet.Has(id)) { continue; }
			Rigidbody2D& body = rbSet.Get(id);
			Transform2D& transform = Registry::GetTransform(id);

			prevBodyPosY.Insert(id, transform.position.y);
			if (body.standingPlatformId != U32_MAX)
			{
				prevRiderPlatform.Insert(id, body.standingPlatformId);
			}

			if (body.standingPlatformId != U32_MAX &&
				Registry::IsAlive(body.standingPlatformId) &&
				platSet.Has(body.standingPlatformId) &&
				body.dropThroughTimer <= 0.0f &&
				body.velocity.y >= -1.0f)
			{
				const MovingPlatform& plat = platSet.Get(body.standingPlatformId);
				if (plat.carryRiders && (std::abs(plat.lastDelta.x) > 1e-5f || std::abs(plat.lastDelta.y) > 1e-5f))
				{
					ColliderAABB proxy{};
					if (BuildSweepProxy(id, proxy) && !proxy.isTrigger && !proxy.isStatic)
					{
						Vector2 carryVel = (dt > 1e-6f) ? (plat.lastDelta / dt) : Vector2{ 0.0f, 0.0f };
						if (std::abs(carryVel.x) > 1e-4f)
						{
							Tilemap::SweepX(transform, proxy, carryVel, dt, nullptr);
						}
						if (std::abs(carryVel.y) > 1e-4f)
						{
							Tilemap::SweepY(transform, proxy, carryVel, dt, true, nullptr);
						}
					}
					else
					{
						transform.position += plat.lastDelta;
					}
				}
			}
		}
	}

	ComponentView<Hurtbox> allHurtboxes = Registry::View<Hurtbox>();
	for (U32 i = 0; i < allHurtboxes.Size(); ++i)
	{
		U32 id = allHurtboxes.GetEntity(i);
		auto [hurtbox] = allHurtboxes.Get(id);

		if (hurtbox.iFrameTimer > 0.0f)
		{
			hurtbox.iFrameTimer = Math::Max(0.0f, hurtbox.iFrameTimer - dt);
			if (hurtbox.iFrameTimer <= 0.0f) { hurtbox.isInvincible = false; }
		}

		if (hurtbox.stunTimer > 0.0f)
		{
			hurtbox.stunTimer = Math::Max(0.0f, hurtbox.stunTimer - dt);
		}
	}

	ComponentView<Hitbox> attackers = Registry::View<Hitbox>();
	ComponentView<Hurtbox, Rigidbody2D> defenders = Registry::View<Hurtbox, Rigidbody2D>();
	Vector<HitEvent> pendingHits;

	for (U32 i = 0; i < attackers.Size(); ++i)
	{
		U32 atkId = attackers.GetEntity(i);
		auto [hitbox] = attackers.Get(atkId);
		if (!hitbox.isActive) { continue; }

		const F32 unitPx = Tilemap::UnitSize();
		Transform2D atkTrans = Registry::GetWorldTransform(atkId);
		Vector2 hitboxPos = atkTrans.position + hitbox.offset * atkTrans.scale * unitPx;
		Vector2 hitboxHalf = hitbox.halfExtents * Math::Abs(atkTrans.scale) * unitPx;

		for (U32 j = 0; j < defenders.Size(); ++j)
		{
			U32 defId = defenders.GetEntity(j);
			if (atkId == defId || !defenders.Matches(defId)) { continue; }

			auto [hurtbox, body] = defenders.Get(defId);
			if (hurtbox.isInvincible || hitbox.teamId == hurtbox.teamId) { continue; }

			Transform2D defTrans = Registry::GetWorldTransform(defId);
			Vector2 hurtboxPos = defTrans.position + hurtbox.offset * defTrans.scale * unitPx;
			Vector2 hurtboxHalf = hurtbox.halfExtents * Math::Abs(defTrans.scale) * unitPx;

			if (IntersectAABBAABB(hitboxPos, hitboxHalf, hurtboxPos, hurtboxHalf))
			{
				Vector2 appliedKnockback{ 0.0f, 0.0f };
				if (Math::Length(hitbox.knockback) > 0.0f)
				{
					F32 dir = (hurtboxPos.x >= hitboxPos.x) ? 1.0f : -1.0f;
					appliedKnockback = { hitbox.knockback.x * dir, hitbox.knockback.y };
					body.velocity = appliedKnockback;

					if (hitbox.stunDuration > 0.0f)
					{
						hurtbox.stunTimer = Math::Max(hurtbox.stunTimer, hitbox.stunDuration);
					}
				}

				if (hurtbox.iFrameDuration > 0.0f)
				{
					hurtbox.isInvincible = true;
					hurtbox.iFrameTimer = hurtbox.iFrameDuration;
				}

				pendingHits.Push(HitEvent{
					atkId,
					defId,
					hitbox.damage,
					appliedKnockback,
					(hitboxPos + hurtboxPos) * 0.5f
				});
			}
		}
	}

	if (hitCallback)
	{
		for (const HitEvent& ev : pendingHits)
		{
			if (Registry::IsAlive(ev.defenderEntity)) { hitCallback(ev); }
		}
	}

	std::mutex tileEventMutex;
	Vector<HazardEvent> pendingHazards;
	Hashset<U64> currentTileTriggers;

	if (!rbEntities.empty())
	{
		enki::TaskSet physicsTask((U32)rbEntities.size(), [&](enki::TaskSetPartition range, U32)
		{
			// Workaround MSVC 14.52 x64 optimizer bug: TaskSetPartition {u32 start, u32 end} is passed in RDX
			// and widening range.start directly can retain range.end in the upper 32 bits of the index register.
			const U32 start = static_cast<const volatile U32&>(range.start);
			const U32 end = static_cast<const volatile U32&>(range.end);
			for (U32 i = start; i < end; ++i)
			{
				U32 id = rbEntities[i];
				if (platSet.Has(id)) { continue; }

				ColliderAABB collider{};
				bool hasCollider = BuildSweepProxy(id, collider);

				if (!hasCollider || collider.isTrigger || collider.isStatic) { continue; }

				Rigidbody2D& body = rbSet.Get(id);

				Transform2D& transform = Registry::GetTransform(id);

				if (body.dropThroughTimer > 0.0f)
				{
					body.dropThroughTimer = Math::Max(0.0f, body.dropThroughTimer - dt);
				}

				if (body.useGravity && !body.isClimbing && !Registry::HasComponent<PlayerController>(id))
				{
					F32 gScale = body.isInFluid ? (body.gravityScale * 0.35f) : body.gravityScale;
					body.velocity.y += DefaultGravity * gScale * dt;
				}

				if (body.linearDrag > 0.0f)
				{
					body.velocity *= std::exp(-body.linearDrag * dt);
				}

				if (body.isInFluid)
				{
					body.velocity *= std::exp(-2.8f * dt);
					if (body.velocity.y > 150.0f) { body.velocity.y = 150.0f; }
				}

				const F32 prevVelX = body.velocity.x;
				const F32 prevVelY = body.velocity.y;
				const bool wasGrounded = body.isGrounded;

				body.isGrounded = false;
				body.isTouchingCeiling = false;
				body.isAgainstWall = false;
				body.isOnSlippery = false;
				body.wallNormalX = 0.0f;
				body.standingPlatformId = U32_MAX;
				body.onOneWayPlatform = false;

				U32 hitXType = (U32)CollisionType::None;
				if (Tilemap::SweepX(transform, collider, body.velocity, dt, &hitXType))
				{
					body.isAgainstWall = true;
					body.wallNormalX = (prevVelX > 0.0f) ? -1.0f : 1.0f;
				}

				U32 hitYType = (U32)CollisionType::None;
				const bool ignoreOneWay = (body.dropThroughTimer > 0.0f);
				if (Tilemap::SweepY(transform, collider, body.velocity, dt, ignoreOneWay, &hitYType))
				{
					if (prevVelY > 0.0f)
					{
						body.isGrounded = true;
						body.platformVelocity = { 0.0f, 0.0f };
						if (hitYType == (U32)CollisionType::Slippery) { body.isOnSlippery = true; }
					}
					else if (prevVelY < 0.0f)
					{
						body.isTouchingCeiling = true;
					}
				}

				const Vector2 colOffPx = collider.offset * transform.scale * unitPx;
				const Vector2 colHalfPx = collider.halfExtents * Math::Abs(transform.scale) * unitPx;

				if (!body.isGrounded && body.velocity.y >= -1e-3f)
				{
					const F32 snapDist = Math::Abs(prevVelX) * dt + 4.0f;
					U32 groundHitType = (U32)CollisionType::None;
					if (Tilemap::ProbeGround(transform, collider, ignoreOneWay, wasGrounded, snapDist, &groundHitType))
					{
						body.isGrounded = true;
						body.platformVelocity = { 0.0f, 0.0f };
						if (groundHitType == (U32)CollisionType::Slippery) { body.isOnSlippery = true; }
					}
				}

				const Vector2 minPt = transform.position + colOffPx - colHalfPx + Vector2(1.0f);
				const Vector2 maxPt = transform.position + colOffPx + colHalfPx - Vector2(1.0f);
				const I32 tMinX = (I32)Math::FloorF(minPt.x / unitPx);
				const I32 tMaxX = (I32)Math::FloorF(maxPt.x / unitPx);
				const I32 tMinY = (I32)Math::FloorF(minPt.y / unitPx);
				const I32 tMaxY = (I32)Math::FloorF(maxPt.y / unitPx);

				bool inFluid = false;
				bool onClimbable = false;
				bool hitHazard = false;
				Vector2Int hazardCoord{ 0, 0 };

				for (I32 ty = tMinY; ty <= tMaxY; ++ty)
				{
					for (I32 tx = tMinX; tx <= tMaxX; ++tx)
					{
						const U32 col = Tilemap::GetTileCollision(tx, ty);
						if (col == (U32)CollisionType::Fluid) { inFluid = true; }
						else if (col == (U32)CollisionType::Climbable) { onClimbable = true; }
						else if (col == (U32)CollisionType::Hazard && !hitHazard)
						{
							hitHazard = true;
							hazardCoord = { tx, ty };
						}
						else if (col == (U32)CollisionType::Trigger)
						{
							std::lock_guard<std::mutex> lock(tileEventMutex);
							currentTileTriggers.Insert(PackTileTriggerKey(id, tx, ty));
						}
					}
				}

				body.isInFluid = inFluid;
				body.isOnClimbable = onClimbable;
				if (!onClimbable) { body.isClimbing = false; }

				if (hitHazard)
				{
					std::lock_guard<std::mutex> lock(tileEventMutex);
					pendingHazards.Push(HazardEvent{ id, hazardCoord, (U32)CollisionType::Hazard });
				}
			}
		});

		Nihility::scheduler.AddTaskSetToPipe(&physicsTask);
		Nihility::scheduler.WaitforTask(&physicsTask);
	}

	enum class ColliderShapeKind : U8 { Box = 0, Circle = 1, Capsule = 2 };
	struct ActiveCollider
	{
		U32 entityId = U32_MAX;
		ColliderShapeKind kind = ColliderShapeKind::Box;
		Vector2 center{ 0.0f, 0.0f };
		Vector2 halfExtents{ 0.0f, 0.0f }; // Box
		Vector2 p0{ 0.0f, 0.0f };          // Capsule segment start
		Vector2 p1{ 0.0f, 0.0f };          // Capsule segment end
		F32 radius = 0.0f;                 // Circle / Capsule
		F32 topY = 0.0f;
		F32 bottomY = 0.0f;
		U32 layer = PhysicsLayer::Default;
		U32 mask = PhysicsLayer::All;
		bool isTrigger = false;
		bool isStatic = false;
		bool isPlatform = false;
		bool dynamic = false;
	};

	Vector<ActiveCollider> activeCols;
	activeCols.Reserve(boxSet.GetDenseEntities().size() + circleSet.GetDenseEntities().size() + capsuleSet.GetDenseEntities().size());

	for (U32 id : boxSet.GetDenseEntities())
	{
		if (!Registry::IsAlive(id)) { continue; }
		const ColliderAABB& c = boxSet.Get(id);
		const Transform2D w = Registry::GetWorldTransform(id);
		ActiveCollider ac{};
		ac.entityId = id;
		ac.kind = ColliderShapeKind::Box;
		ac.center = w.position + c.offset * w.scale * unitPx;
		ac.halfExtents = c.halfExtents * Math::Abs(w.scale) * unitPx;
		ac.topY = ac.center.y - ac.halfExtents.y;
		ac.bottomY = ac.center.y + ac.halfExtents.y;
		ac.layer = c.layer;
		ac.mask = c.mask;
		ac.isTrigger = c.isTrigger;
		ac.isStatic = c.isStatic;
		ac.isPlatform = platSet.Has(id);
		ac.dynamic = rbSet.Has(id) && !c.isStatic && !c.isTrigger && !ac.isPlatform;
		activeCols.Push(ac);
	}

	for (U32 id : circleSet.GetDenseEntities())
	{
		if (!Registry::IsAlive(id)) { continue; }
		const ColliderCircle& c = circleSet.Get(id);
		const Transform2D w = Registry::GetWorldTransform(id);
		const F32 maxScale = Math::Max(Math::Abs(w.scale.x), Math::Abs(w.scale.y));
		ActiveCollider ac{};
		ac.entityId = id;
		ac.kind = ColliderShapeKind::Circle;
		ac.center = w.position + c.offset * w.scale * unitPx;
		ac.radius = Math::Max(1.0f, c.radius * maxScale * unitPx);
		ac.topY = ac.center.y - ac.radius;
		ac.bottomY = ac.center.y + ac.radius;
		ac.layer = c.layer;
		ac.mask = c.mask;
		ac.isTrigger = c.isTrigger;
		ac.isStatic = c.isStatic;
		ac.isPlatform = platSet.Has(id);
		ac.dynamic = rbSet.Has(id) && !c.isStatic && !c.isTrigger && !ac.isPlatform;
		activeCols.Push(ac);
	}

	for (U32 id : capsuleSet.GetDenseEntities())
	{
		if (!Registry::IsAlive(id)) { continue; }
		const ColliderCapsule& c = capsuleSet.Get(id);
		const Transform2D w = Registry::GetWorldTransform(id);
		const F32 sx = Math::Abs(w.scale.x);
		const F32 sy = Math::Abs(w.scale.y);
		const Vector2 center = w.position + c.offset * w.scale * unitPx;

		ActiveCollider ac{};
		ac.entityId = id;
		ac.kind = ColliderShapeKind::Capsule;
		ac.center = center;
		if (c.direction == CapsuleDirection::Vertical)
		{
			ac.radius = Math::Max(1.0f, c.radius * sx * unitPx);
			const F32 halfTotal = Math::Max(ac.radius, c.height * 0.5f * sy * unitPx);
			const F32 segHalf = Math::Max(0.0f, halfTotal - ac.radius);
			ac.p0 = { center.x, center.y - segHalf };
			ac.p1 = { center.x, center.y + segHalf };
		}
		else
		{
			ac.radius = Math::Max(1.0f, c.radius * sy * unitPx);
			const F32 halfTotal = Math::Max(ac.radius, c.height * 0.5f * sx * unitPx);
			const F32 segHalf = Math::Max(0.0f, halfTotal - ac.radius);
			ac.p0 = { center.x - segHalf, center.y };
			ac.p1 = { center.x + segHalf, center.y };
		}
		ac.topY = Math::Min(ac.p0.y, ac.p1.y) - ac.radius;
		ac.bottomY = Math::Max(ac.p0.y, ac.p1.y) + ac.radius;
		ac.layer = c.layer;
		ac.mask = c.mask;
		ac.isTrigger = c.isTrigger;
		ac.isStatic = c.isStatic;
		ac.isPlatform = platSet.Has(id);
		ac.dynamic = rbSet.Has(id) && !c.isStatic && !c.isTrigger && !ac.isPlatform;
		activeCols.Push(ac);
	}

	auto ClosestPointOnSeg = [](const Vector2& p, const Vector2& a, const Vector2& b) -> Vector2 {
		const Vector2 ab = b - a;
		const F32 lenSq = Math::Dot(ab, ab);
		if (lenSq <= 1e-6f) { return a; }
		const F32 t = Math::Clamp(Math::Dot(p - a, ab) / lenSq, 0.0f, 1.0f);
		return a + ab * t;
	};

	auto ClosestPointsSegSeg = [&](const Vector2& a0, const Vector2& a1, const Vector2& b0, const Vector2& b1, Vector2& outA, Vector2& outB) {
		const Vector2 d1 = a1 - a0;
		const Vector2 d2 = b1 - b0;
		const Vector2 r = a0 - b0;
		const F32 a = Math::Dot(d1, d1);
		const F32 e = Math::Dot(d2, d2);
		const F32 f = Math::Dot(d2, r);
		F32 s = 0.0f, t = 0.0f;
		if (a <= 1e-6f && e <= 1e-6f) { outA = a0; outB = b0; return; }
		if (a <= 1e-6f)
		{
			t = Math::Clamp(f / e, 0.0f, 1.0f);
		}
		else
		{
			const F32 c = Math::Dot(d1, r);
			if (e <= 1e-6f)
			{
				s = Math::Clamp(-c / a, 0.0f, 1.0f);
			}
			else
			{
				const F32 b = Math::Dot(d1, d2);
				const F32 denom = a * e - b * b;
				s = (denom != 0.0f) ? Math::Clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
				t = (b * s + f) / e;
				if (t < 0.0f) { t = 0.0f; s = Math::Clamp(-c / a, 0.0f, 1.0f); }
				else if (t > 1.0f) { t = 1.0f; s = Math::Clamp((b - c) / a, 0.0f, 1.0f); }
			}
		}
		outA = a0 + d1 * s;
		outB = b0 + d2 * t;
	};

	auto SolveBoxBox = [](const Vector2& cA, const Vector2& hA, const Vector2& cB, const Vector2& hB, Vector2& normal, F32& pen) -> bool {
		const Vector2 delta = cB - cA;
		const F32 ox = (hA.x + hB.x) - std::abs(delta.x);
		if (ox <= 0.0f) { return false; }
		const F32 oy = (hA.y + hB.y) - std::abs(delta.y);
		if (oy <= 0.0f) { return false; }
		if (ox < oy) { pen = ox; normal = { (delta.x >= 0.0f) ? 1.0f : -1.0f, 0.0f }; }
		else         { pen = oy; normal = { 0.0f, (delta.y >= 0.0f) ? 1.0f : -1.0f }; }
		return true;
	};

	auto SolveCircleCircle = [](const Vector2& cA, F32 rA, const Vector2& cB, F32 rB, Vector2& normal, F32& pen) -> bool {
		const Vector2 d = cB - cA;
		const F32 distSq = Math::Dot(d, d);
		const F32 rSum = rA + rB;
		if (distSq >= rSum * rSum) { return false; }
		const F32 dist = std::sqrt(distSq);
		if (dist > 1e-5f) { normal = d / dist; pen = rSum - dist; }
		else { normal = { 0.0f, -1.0f }; pen = rSum; }
		return true;
	};

	// Normal points from Circle -> Box
	auto SolveCircleBox = [](const Vector2& c, F32 r, const Vector2& bC, const Vector2& bH, Vector2& normal, F32& pen) -> bool {
		const Vector2 closest{
			Math::Clamp(c.x, bC.x - bH.x, bC.x + bH.x),
			Math::Clamp(c.y, bC.y - bH.y, bC.y + bH.y)
		};
		const Vector2 d = closest - c;
		const F32 distSq = Math::Dot(d, d);
		if (distSq >= r * r) { return false; }
		if (distSq > 1e-6f)
		{
			const F32 dist = std::sqrt(distSq);
			normal = d / dist;
			pen = r - dist;
		}
		else
		{
			// Circle center is inside box: push out along nearest box face
			const Vector2 rel = bC - c;
			const F32 dx = bH.x - std::abs(rel.x);
			const F32 dy = bH.y - std::abs(rel.y);
			if (dx < dy) { normal = { (rel.x >= 0.0f) ? 1.0f : -1.0f, 0.0f }; pen = dx + r; }
			else         { normal = { 0.0f, (rel.y >= 0.0f) ? 1.0f : -1.0f }; pen = dy + r; }
		}
		return true;
	};

	// Normal points from Capsule -> Box
	auto SolveCapsuleBox = [&](const Vector2& p0, const Vector2& p1, F32 r, const Vector2& bC, const Vector2& bH, Vector2& normal, F32& pen) -> bool {
		// Candidate points along the capsule segment: endpoints, midpoint, and projections of box center
		Vector2 bestSegPt = ClosestPointOnSeg(bC, p0, p1);
		Vector2 boxClamped{
			Math::Clamp(bestSegPt.x, bC.x - bH.x, bC.x + bH.x),
			Math::Clamp(bestSegPt.y, bC.y - bH.y, bC.y + bH.y)
		};
		bestSegPt = ClosestPointOnSeg(boxClamped, p0, p1);
		return SolveCircleBox(bestSegPt, r, bC, bH, normal, pen);
	};

	auto SolvePair = [&](const ActiveCollider& A, const ActiveCollider& B, Vector2& normal, F32& pen) -> bool {
		if (A.kind == ColliderShapeKind::Box && B.kind == ColliderShapeKind::Box)
		{
			return SolveBoxBox(A.center, A.halfExtents, B.center, B.halfExtents, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Circle && B.kind == ColliderShapeKind::Circle)
		{
			return SolveCircleCircle(A.center, A.radius, B.center, B.radius, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Circle && B.kind == ColliderShapeKind::Box)
		{
			return SolveCircleBox(A.center, A.radius, B.center, B.halfExtents, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Box && B.kind == ColliderShapeKind::Circle)
		{
			if (!SolveCircleBox(B.center, B.radius, A.center, A.halfExtents, normal, pen)) { return false; }
			normal = -normal;
			return true;
		}
		if (A.kind == ColliderShapeKind::Capsule && B.kind == ColliderShapeKind::Circle)
		{
			const Vector2 segPt = ClosestPointOnSeg(B.center, A.p0, A.p1);
			return SolveCircleCircle(segPt, A.radius, B.center, B.radius, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Circle && B.kind == ColliderShapeKind::Capsule)
		{
			const Vector2 segPt = ClosestPointOnSeg(A.center, B.p0, B.p1);
			return SolveCircleCircle(A.center, A.radius, segPt, B.radius, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Capsule && B.kind == ColliderShapeKind::Capsule)
		{
			Vector2 ptA, ptB;
			ClosestPointsSegSeg(A.p0, A.p1, B.p0, B.p1, ptA, ptB);
			return SolveCircleCircle(ptA, A.radius, ptB, B.radius, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Capsule && B.kind == ColliderShapeKind::Box)
		{
			return SolveCapsuleBox(A.p0, A.p1, A.radius, B.center, B.halfExtents, normal, pen);
		}
		if (A.kind == ColliderShapeKind::Box && B.kind == ColliderShapeKind::Capsule)
		{
			if (!SolveCapsuleBox(B.p0, B.p1, B.radius, A.center, A.halfExtents, normal, pen)) { return false; }
			normal = -normal;
			return true;
		}
		return false;
	};

	const U64 colCount = activeCols.Size();
	Vector<CollisionManifold> pendingCollisions;
	Hashset<U64> currentTriggerPairs;

	for (U64 i = 0; i < colCount; ++i)
	{
		const ActiveCollider& colA = activeCols[i];
		const U32 idA = colA.entityId;
		const bool dynamicA = colA.dynamic;

		for (U64 j = i + 1; j < colCount; ++j)
		{
			const ActiveCollider& colB = activeCols[j];
			const U32 idB = colB.entityId;
			if (idA == idB) { continue; }

			if ((colA.layer & colB.mask) == 0u || (colB.layer & colA.mask) == 0u) { continue; }

			const bool dynamicB = colB.dynamic;

			Vector2 normal{ 0.0f, 0.0f };
			F32 pen = 0.0f;
			if (!SolvePair(colA, colB, normal, pen)) { continue; }

			if (colA.isTrigger || colB.isTrigger)
			{
				if (colA.isTrigger) { currentTriggerPairs.Insert(PackPairKey(idA, idB)); }
				if (colB.isTrigger) { currentTriggerPairs.Insert(PackPairKey(idB, idA)); }
				continue;
			}

			if (!dynamicA && !dynamicB) { continue; }

			Transform2D& transA = Registry::GetTransform(idA);
			Transform2D& transB = Registry::GetTransform(idB);

			if (dynamicA && dynamicB)
			{
				Rigidbody2D& rbA = Registry::GetComponent<Rigidbody2D>(idA);
				Rigidbody2D& rbB = Registry::GetComponent<Rigidbody2D>(idB);

				const F32 invMassA = 1.0f / Math::Max(0.05f, rbA.mass);
				const F32 invMassB = 1.0f / Math::Max(0.05f, rbB.mass);
				const F32 totalInv = invMassA + invMassB;

				transA.position -= normal * (pen * (invMassA / totalInv));
				transB.position += normal * (pen * (invMassB / totalInv));

				const Vector2 relVel = rbB.velocity - rbA.velocity;
				const F32 velAlongNormal = Math::Dot(relVel, normal);
				if (velAlongNormal < 0.0f)
				{
					const F32 impulse = -velAlongNormal / totalInv;
					rbA.velocity -= normal * (impulse * invMassA);
					rbB.velocity += normal * (impulse * invMassB);
				}

				if (normal.y > 0.5f) { rbA.isGrounded = true; rbB.isTouchingCeiling = true; }
				else if (normal.y < -0.5f) { rbB.isGrounded = true; rbA.isTouchingCeiling = true; }
				if (std::abs(normal.x) > 0.5f)
				{
					rbA.isAgainstWall = true; rbA.wallNormalX = -normal.x;
					rbB.isAgainstWall = true; rbB.wallNormalX = normal.x;
				}
			}
			else if (dynamicA)
			{
				Rigidbody2D& rbA = Registry::GetComponent<Rigidbody2D>(idA);
				const bool bIsPlat = colB.isPlatform;
				if (bIsPlat)
				{
					MovingPlatform& plat = platSet.Get(idB);
					if (plat.oneWay)
					{
						if (rbA.dropThroughTimer > 0.0f) { continue; }
						const bool wasOnThis = (prevRiderPlatform.Contains(idA) && prevRiderPlatform[idA] == idB);
						if (!wasOnThis)
						{
							if (normal.y <= 0.5f) { continue; }
							if (rbA.velocity.y - plat.currentVelocity.y < -25.0f) { continue; }
							const F32 prevPosY = prevBodyPosY.Contains(idA) ? prevBodyPosY[idA] : transA.position.y;
							const F32 prevBottomA = colA.bottomY + (prevPosY - transA.position.y);
							const F32 prevTopB = colB.topY - plat.lastDelta.y;
							if (prevBottomA > prevTopB + Math::Max(4.0f, std::abs(plat.lastDelta.y) + 2.0f)) { continue; }
						}
						else if (normal.y <= 0.5f || rbA.velocity.y < -1.0f)
						{
							continue;
						}
					}
				}

				transA.position -= normal * pen;

				const F32 vn = Math::Dot(rbA.velocity, normal);
				if (vn > 0.0f) { rbA.velocity -= normal * vn; }

				if (normal.y > 0.5f)
				{
					rbA.isGrounded = true;
					if (bIsPlat)
					{
						MovingPlatform& plat = platSet.Get(idB);
						rbA.standingPlatformId = idB;
						rbA.platformVelocity = plat.currentVelocity;
						rbA.onOneWayPlatform = plat.oneWay;
						if (plat.moveMode == PlatformMoveMode::Triggered) { plat.triggered = true; }
					}
				}
				else if (normal.y < -0.5f) { rbA.isTouchingCeiling = true; }
				if (std::abs(normal.x) > 0.5f) { rbA.isAgainstWall = true; rbA.wallNormalX = -normal.x; }
			}
			else if (dynamicB)
			{
				Rigidbody2D& rbB = Registry::GetComponent<Rigidbody2D>(idB);
				const bool aIsPlat = colA.isPlatform;
				if (aIsPlat)
				{
					MovingPlatform& plat = platSet.Get(idA);
					if (plat.oneWay)
					{
						if (rbB.dropThroughTimer > 0.0f) { continue; }
						const bool wasOnThis = (prevRiderPlatform.Contains(idB) && prevRiderPlatform[idB] == idA);
						if (!wasOnThis)
						{
							if (normal.y >= -0.5f) { continue; }
							if (rbB.velocity.y - plat.currentVelocity.y < -25.0f) { continue; }
							const F32 prevPosY = prevBodyPosY.Contains(idB) ? prevBodyPosY[idB] : transB.position.y;
							const F32 prevBottomB = colB.bottomY + (prevPosY - transB.position.y);
							const F32 prevTopA = colA.topY - plat.lastDelta.y;
							if (prevBottomB > prevTopA + Math::Max(4.0f, std::abs(plat.lastDelta.y) + 2.0f)) { continue; }
						}
						else if (normal.y >= -0.5f || rbB.velocity.y < -1.0f)
						{
							continue;
						}
					}
				}

				transB.position += normal * pen;

				const F32 vn = Math::Dot(rbB.velocity, normal);
				if (vn < 0.0f) { rbB.velocity -= normal * vn; }

				if (normal.y < -0.5f)
				{
					rbB.isGrounded = true;
					if (aIsPlat)
					{
						MovingPlatform& plat = platSet.Get(idA);
						rbB.standingPlatformId = idA;
						rbB.platformVelocity = plat.currentVelocity;
						rbB.onOneWayPlatform = plat.oneWay;
						if (plat.moveMode == PlatformMoveMode::Triggered) { plat.triggered = true; }
					}
				}
				else if (normal.y > 0.5f) { rbB.isTouchingCeiling = true; }
				if (std::abs(normal.x) > 0.5f) { rbB.isAgainstWall = true; rbB.wallNormalX = normal.x; }
			}

			if (collisionCallback || Events::HasSubscribers<CollisionManifold>())
			{
				pendingCollisions.Push(CollisionManifold{ idA, idB, normal, pen, true });
			}
		}
	}

	// Keep riders glued to moving platforms across tiny floating-point / zero-gravity gaps
	if (hasPlatforms)
	{
		for (U64 i = 0; i < colCount; ++i)
		{
			const ActiveCollider& dynCol = activeCols[i];
			if (!dynCol.dynamic) { continue; }
			const U32 dynId = dynCol.entityId;
			Rigidbody2D& rb = Registry::GetComponent<Rigidbody2D>(dynId);
			if (rb.isGrounded || rb.velocity.y < -1.0f || rb.dropThroughTimer > 0.0f) { continue; }
			if (!prevRiderPlatform.Contains(dynId)) { continue; }

			const U32 platId = prevRiderPlatform[dynId];
			if (!Registry::IsAlive(platId) || !platSet.Has(platId)) { continue; }

			for (U64 j = 0; j < colCount; ++j)
			{
				const ActiveCollider& platCol = activeCols[j];
				if (platCol.entityId != platId) { continue; }

				const F32 dynHalfX = (dynCol.kind == ColliderShapeKind::Box) ? dynCol.halfExtents.x
					: ((dynCol.kind == ColliderShapeKind::Circle) ? dynCol.radius
					: (Math::Max(std::abs(dynCol.p1.x - dynCol.center.x), std::abs(dynCol.p0.x - dynCol.center.x)) + dynCol.radius));
				const F32 platHalfX = (platCol.kind == ColliderShapeKind::Box) ? platCol.halfExtents.x
					: ((platCol.kind == ColliderShapeKind::Circle) ? platCol.radius
					: (Math::Max(std::abs(platCol.p1.x - platCol.center.x), std::abs(platCol.p0.x - platCol.center.x)) + platCol.radius));

				if (std::abs(dynCol.center.x - platCol.center.x) < (dynHalfX + platHalfX - 0.5f))
				{
					const F32 gap = platCol.topY - dynCol.bottomY;
					if (gap >= -1.0f && gap <= 2.5f)
					{
						Transform2D& dynTrans = Registry::GetTransform(dynId);
						dynTrans.position.y += gap;
						rb.velocity.y = 0.0f;
						rb.isGrounded = true;
						MovingPlatform& plat = platSet.Get(platId);
						rb.standingPlatformId = platId;
						rb.platformVelocity = plat.currentVelocity;
						rb.onOneWayPlatform = plat.oneWay;
					}
				}
				break;
			}
		}
	}

	const bool hasCollisionEv = Events::HasSubscribers<CollisionManifold>();
	if (collisionCallback || hasCollisionEv)
	{
		for (const CollisionManifold& m : pendingCollisions)
		{
			if (collisionCallback) { collisionCallback(m); }
			if (hasCollisionEv) { Events::Emit(m); }
		}
	}

	const bool hasTriggerEv = Events::HasSubscribers<TriggerEvent>();
	if (triggerCallback || hasTriggerEv)
	{
		for (U64 key : currentTriggerPairs)
		{
			const U32 trigId = static_cast<U32>(key >> 32);
			const U32 otherId = static_cast<U32>(key & 0xFFFFFFFFu);
			if (!Registry::IsAlive(trigId) || !Registry::IsAlive(otherId)) { continue; }

			const TriggerPhase phase = activeTriggerPairs.Contains(key) ? TriggerPhase::Stay : TriggerPhase::Enter;
			String tag = Registry::HasComponent<ColliderAABB>(trigId) ? Registry::GetComponent<ColliderAABB>(trigId).tag : String();
			TriggerEvent ev{ trigId, otherId, phase, Move(tag) };
			if (triggerCallback) { triggerCallback(ev); }
			if (hasTriggerEv) { Events::Emit(ev); }
		}

		for (U64 prevKey : activeTriggerPairs)
		{
			if (!currentTriggerPairs.Contains(prevKey))
			{
				const U32 trigId = static_cast<U32>(prevKey >> 32);
				const U32 otherId = static_cast<U32>(prevKey & 0xFFFFFFFFu);
				String tag = (Registry::IsAlive(trigId) && Registry::HasComponent<ColliderAABB>(trigId))
					? Registry::GetComponent<ColliderAABB>(trigId).tag
					: String();
				TriggerEvent ev{ trigId, otherId, TriggerPhase::Exit, Move(tag) };
				if (triggerCallback) { triggerCallback(ev); }
				if (hasTriggerEv) { Events::Emit(ev); }
			}
		}
	}
	activeTriggerPairs = Move(currentTriggerPairs);

	const bool hasTileTrigEv = Events::HasSubscribers<TileTriggerEvent>();
	if (tileTriggerCallback || hasTileTrigEv)
	{
		for (U64 key : currentTileTriggers)
		{
			const U32 entId = static_cast<U32>(key >> 32);
			const I32 tx = static_cast<I32>(static_cast<I16>((key >> 16) & 0xFFFF));
			const I32 ty = static_cast<I32>(static_cast<I16>(key & 0xFFFF));
			const TriggerPhase phase = activeTileTriggers.Contains(key) ? TriggerPhase::Stay : TriggerPhase::Enter;
			TileTriggerEvent ev{ entId, { tx, ty }, phase };
			if (tileTriggerCallback) { tileTriggerCallback(ev); }
			if (hasTileTrigEv) { Events::Emit(ev); }
		}

		for (U64 prevKey : activeTileTriggers)
		{
			if (!currentTileTriggers.Contains(prevKey))
			{
				const U32 entId = static_cast<U32>(prevKey >> 32);
				const I32 tx = static_cast<I32>(static_cast<I16>((prevKey >> 16) & 0xFFFF));
				const I32 ty = static_cast<I32>(static_cast<I16>(prevKey & 0xFFFF));
				TileTriggerEvent ev{ entId, { tx, ty }, TriggerPhase::Exit };
				if (tileTriggerCallback) { tileTriggerCallback(ev); }
				if (hasTileTrigEv) { Events::Emit(ev); }
			}
		}
	}
	activeTileTriggers = Move(currentTileTriggers);

	const bool hasHazardEv = Events::HasSubscribers<HazardEvent>();
	for (const HazardEvent& ev : pendingHazards)
	{
		if (!Registry::IsAlive(ev.entity)) { continue; }

		if (hasHazardEv) { Events::Emit(ev); }
		bool handled = false;
		if (hazardCallback) { handled = hazardCallback(ev); }

		if (!handled && Registry::IsAlive(ev.entity))
		{
			if (Registry::HasComponent<PlayerController>(ev.entity))
			{
				RespawnEntity(ev.entity);
			}
			else
			{
				Entity victim = Registry::GetEntity(ev.entity);
				Registry::DestroyEntity(victim);
			}
		}
	}
}

bool Physics::IntersectCircleCircle(const Vector2& posA, F32 radA, const Vector2& posB, F32 radB)
{
	Vector2 d = posB - posA;
	F32 distSquared = Math::Dot(d, d);
	F32 radiusSum = radA + radB;
	return distSquared < (radiusSum * radiusSum);
}

bool Physics::IntersectAABBAABB(const Vector2& posA, const Vector2& extA, const Vector2& posB, const Vector2& extB)
{
	return std::abs(posA.x - posB.x) <= (extA.x + extB.x) &&
		std::abs(posA.y - posB.y) <= (extA.y + extB.y);
}

bool Physics::IntersectCircleAABB(const Vector2& circlePos, F32 radius, const Vector2& aabbPos, const Vector2& aabbExtents)
{
	Vector2 minBound = aabbPos - aabbExtents;
	Vector2 maxBound = aabbPos + aabbExtents;
	Vector2 closestPoint = Math::Clamp(circlePos, minBound, maxBound);
	Vector2 d = circlePos - closestPoint;
	return Math::Dot(d, d) <= (radius * radius);
}

Vector<RaycastHit> Physics::RaycastAll(
	const Vector2& origin,
	const Vector2& direction,
	F32 maxDistance,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	Vector<RaycastHit> hits;
	const F32 len = Math::Length(direction);
	if (len <= 1e-6f || maxDistance <= 0.0f) { return hits; }

	const Vector2 dir = direction / len;

	if (HasQueryFlag(queryMask, QueryMask::Tiles))
	{
		RaycastTilesDDA(origin, dir, maxDistance, false, hits);
	}

	const bool wantSolidEnts = HasQueryFlag(queryMask, QueryMask::Entities);
	const bool wantTriggers = HasQueryFlag(queryMask, QueryMask::Triggers);
	if (wantSolidEnts || wantTriggers)
	{
		ComponentView<ColliderAABB> colView = Registry::View<ColliderAABB>();
		for (U32 i = 0; i < colView.Size(); ++i)
		{
			const U32 id = colView.GetEntity(i);
			if (id == ignoreEntity || !Registry::IsAlive(id)) { continue; }
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			if ((col.layer & layerMask) == 0u) { continue; }
			if (col.isTrigger && !wantTriggers) { continue; }
			if (!col.isTrigger && !wantSolidEnts) { continue; }

			const F32 unitPx = Tilemap::UnitSize();
			const Transform2D entTrans = Registry::GetWorldTransform(id);
			const Vector2 center = entTrans.position + col.offset * entTrans.scale * unitPx;
			const Vector2 halfPx = col.halfExtents * Math::Abs(entTrans.scale) * unitPx;
			F32 dist = 0.0f;
			Vector2 normal{ 0.0f, 0.0f };
			if (RayIntersectAABB(origin, dir, maxDistance, center - halfPx, center + halfPx, dist, normal))
			{
				RaycastHit h{};
				h.hit = true;
				h.hitTile = false;
				h.entity = id;
				h.point = origin + dir * dist;
				h.normal = normal;
				h.distance = dist;
				h.fraction = Math::Clamp(dist / maxDistance, 0.0f, 1.0f);
				hits.Push(h);
			}
		}
	}

	std::sort(hits.begin(), hits.end(), [](const RaycastHit& a, const RaycastHit& b) {
		return a.distance < b.distance;
	});
	return hits;
}

RaycastHit Physics::Raycast(
	const Vector2& origin,
	const Vector2& direction,
	F32 maxDistance,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	RaycastHit best{};
	const F32 len = Math::Length(direction);
	if (len <= 1e-6f || maxDistance <= 0.0f) { return best; }

	const Vector2 dir = direction / len;
	F32 bestDist = maxDistance;

	if (HasQueryFlag(queryMask, QueryMask::Tiles))
	{
		Vector<RaycastHit> tileHits;
		RaycastTilesDDA(origin, dir, bestDist, true, tileHits);
		if (!tileHits.Empty())
		{
			best = tileHits[0];
			bestDist = best.distance;
		}
	}

	const bool wantSolidEnts = HasQueryFlag(queryMask, QueryMask::Entities);
	const bool wantTriggers = HasQueryFlag(queryMask, QueryMask::Triggers);
	if (wantSolidEnts || wantTriggers)
	{
		ComponentView<ColliderAABB> colView = Registry::View<ColliderAABB>();
		for (U32 i = 0; i < colView.Size(); ++i)
		{
			const U32 id = colView.GetEntity(i);
			if (id == ignoreEntity || !Registry::IsAlive(id)) { continue; }
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			if ((col.layer & layerMask) == 0u) { continue; }
			if (col.isTrigger && !wantTriggers) { continue; }
			if (!col.isTrigger && !wantSolidEnts) { continue; }

			const F32 unitPx = Tilemap::UnitSize();
			const Transform2D entTrans = Registry::GetWorldTransform(id);
			const Vector2 center = entTrans.position + col.offset * entTrans.scale * unitPx;
			const Vector2 halfPx = col.halfExtents * Math::Abs(entTrans.scale) * unitPx;
			F32 dist = 0.0f;
			Vector2 normal{ 0.0f, 0.0f };
			if (RayIntersectAABB(origin, dir, bestDist, center - halfPx, center + halfPx, dist, normal))
			{
				if (!best.hit || dist < bestDist)
				{
					bestDist = dist;
					best = RaycastHit{};
					best.hit = true;
					best.hitTile = false;
					best.entity = id;
					best.point = origin + dir * dist;
					best.normal = normal;
					best.distance = dist;
					best.fraction = Math::Clamp(dist / maxDistance, 0.0f, 1.0f);
				}
			}
		}
	}

	return best;
}

RaycastHit Physics::Linecast(
	const Vector2& start,
	const Vector2& end,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	Vector2 delta = end - start;
	F32 dist = Math::Length(delta);
	if (dist <= 1e-6f) { return {}; }
	return Raycast(start, delta / dist, dist, queryMask, layerMask, ignoreEntity);
}

bool Physics::HasLineOfSight(
	const Vector2& from,
	const Vector2& to,
	U32 ignoreEntityA,
	U32 ignoreEntityB,
	U32 layerMask)
{
	Vector2 delta = to - from;
	F32 dist = Math::Length(delta);
	if (dist <= 1e-6f) { return true; }

	Vector<RaycastHit> hits = RaycastAll(from, delta / dist, dist, QueryMask::AllSolid, layerMask, ignoreEntityA);
	for (const RaycastHit& h : hits)
	{
		if (h.hitTile) { return false; }
		if (h.entity != ignoreEntityB) { return false; }
	}
	return true;
}

Vector<OverlapResult> Physics::OverlapAABB(
	const Vector2& center,
	const Vector2& halfExtents,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	Vector<OverlapResult> results;

	if (HasQueryFlag(queryMask, QueryMask::Tiles))
	{
		const F32 tileSize = Tilemap::UnitSize();
		const Vector2 minPt = center - halfExtents;
		const Vector2 maxPt = center + halfExtents;
		const I32 tMinX = (I32)Math::FloorF(minPt.x / tileSize);
		const I32 tMaxX = (I32)Math::FloorF(maxPt.x / tileSize);
		const I32 tMinY = (I32)Math::FloorF(minPt.y / tileSize);
		const I32 tMaxY = (I32)Math::FloorF(maxPt.y / tileSize);

		for (I32 ty = tMinY; ty <= tMaxY; ++ty)
		{
			for (I32 tx = tMinX; tx <= tMaxX; ++tx)
			{
				const U32 col = Tilemap::GetTileCollision(tx, ty);
				if (col != (U32)CollisionType::None)
				{
					results.Push(OverlapResult{ true, U32_MAX, { tx, ty }, col });
				}
			}
		}
	}

	const bool wantSolidEnts = HasQueryFlag(queryMask, QueryMask::Entities);
	const bool wantTriggers = HasQueryFlag(queryMask, QueryMask::Triggers);
	if (wantSolidEnts || wantTriggers)
	{
		ComponentView<ColliderAABB> colView = Registry::View<ColliderAABB>();
		for (U32 i = 0; i < colView.Size(); ++i)
		{
			const U32 id = colView.GetEntity(i);
			if (id == ignoreEntity || !Registry::IsAlive(id)) { continue; }
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			if ((col.layer & layerMask) == 0u) { continue; }
			if (col.isTrigger && !wantTriggers) { continue; }
			if (!col.isTrigger && !wantSolidEnts) { continue; }

			const F32 unitPx = Tilemap::UnitSize();
			const Transform2D entTrans = Registry::GetWorldTransform(id);
			const Vector2 ePos = entTrans.position + col.offset * entTrans.scale * unitPx;
			if (IntersectAABBAABB(center, halfExtents, ePos, col.halfExtents * Math::Abs(entTrans.scale) * unitPx))
			{
				results.Push(OverlapResult{ false, id, { 0, 0 }, (U32)CollisionType::None });
			}
		}
	}

	return results;
}

Vector<OverlapResult> Physics::OverlapCircle(
	const Vector2& center,
	F32 radius,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	Vector<OverlapResult> results;
	if (radius <= 0.0f) { return results; }

	if (HasQueryFlag(queryMask, QueryMask::Tiles))
	{
		const F32 tileSize = Tilemap::UnitSize();
		const I32 tMinX = (I32)Math::FloorF((center.x - radius) / tileSize);
		const I32 tMaxX = (I32)Math::FloorF((center.x + radius) / tileSize);
		const I32 tMinY = (I32)Math::FloorF((center.y - radius) / tileSize);
		const I32 tMaxY = (I32)Math::FloorF((center.y + radius) / tileSize);
		const Vector2 tileHalf{ tileSize * 0.5f, tileSize * 0.5f };

		for (I32 ty = tMinY; ty <= tMaxY; ++ty)
		{
			for (I32 tx = tMinX; tx <= tMaxX; ++tx)
			{
				const U32 col = Tilemap::GetTileCollision(tx, ty);
				if (col != (U32)CollisionType::None)
				{
					const Vector2 tileCenter{ (tx + 0.5f) * tileSize, (ty + 0.5f) * tileSize };
					if (IntersectCircleAABB(center, radius, tileCenter, tileHalf))
					{
						results.Push(OverlapResult{ true, U32_MAX, { tx, ty }, col });
					}
				}
			}
		}
	}

	const bool wantSolidEnts = HasQueryFlag(queryMask, QueryMask::Entities);
	const bool wantTriggers = HasQueryFlag(queryMask, QueryMask::Triggers);
	if (wantSolidEnts || wantTriggers)
	{
		ComponentView<ColliderAABB> colView = Registry::View<ColliderAABB>();
		for (U32 i = 0; i < colView.Size(); ++i)
		{
			const U32 id = colView.GetEntity(i);
			if (id == ignoreEntity || !Registry::IsAlive(id)) { continue; }
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			if ((col.layer & layerMask) == 0u) { continue; }
			if (col.isTrigger && !wantTriggers) { continue; }
			if (!col.isTrigger && !wantSolidEnts) { continue; }

			const F32 unitPx = Tilemap::UnitSize();
			const Transform2D entTrans = Registry::GetWorldTransform(id);
			const Vector2 ePos = entTrans.position + col.offset * entTrans.scale * unitPx;
			if (IntersectCircleAABB(center, radius, ePos, col.halfExtents * Math::Abs(entTrans.scale) * unitPx))
			{
				results.Push(OverlapResult{ false, id, { 0, 0 }, (U32)CollisionType::None });
			}
		}
	}

	return results;
}

Vector<OverlapResult> Physics::OverlapPoint(
	const Vector2& point,
	QueryMask queryMask,
	U32 layerMask,
	U32 ignoreEntity)
{
	return OverlapAABB(point, { 0.0f, 0.0f }, queryMask, layerMask, ignoreEntity);
}