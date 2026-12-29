#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"
#include "Core/DataReader.hpp"
#include "Core/DataWriter.hpp"
#include "Core/Function.hpp"


namespace PhysicsLayer
{
	inline constexpr U32 Default    = 1u << 0;
	inline constexpr U32 Player     = 1u << 1;
	inline constexpr U32 Enemy      = 1u << 2;
	inline constexpr U32 Projectile = 1u << 3;
	inline constexpr U32 Trigger    = 1u << 4;
	inline constexpr U32 Prop       = 1u << 5;
	inline constexpr U32 All        = 0xFFFFFFFFu;
}

enum class QueryMask : U8
{
	None     = 0,
	Tiles    = 1 << 0,
	Entities = 1 << 1,
	Triggers = 1 << 2,
	AllSolid = Tiles | Entities,
	All      = Tiles | Entities | Triggers
};

inline constexpr QueryMask operator|(QueryMask a, QueryMask b)
{
	return static_cast<QueryMask>(static_cast<U8>(a) | static_cast<U8>(b));
}

inline constexpr bool HasQueryFlag(QueryMask mask, QueryMask flag)
{
	return (static_cast<U8>(mask) & static_cast<U8>(flag)) != 0;
}

struct NH_API Rigidbody2D
{
	Vector2 velocity{ 0.0f, 0.0f };
	F32 gravityScale = 1.0f;
	F32 linearDrag = 0.0f;
	F32 mass = 1.0f;
	bool useGravity = false;

	bool isGrounded = false;
	bool isTouchingCeiling = false;
	bool isAgainstWall = false;
	bool isOnSlippery = false;
	bool isInFluid = false;
	bool isOnClimbable = false;
	bool isClimbing = false;
	F32 wallNormalX = 0.0f;
	F32 dropThroughTimer = 0.0f;
	U32 standingPlatformId = U32_MAX;
	Vector2 platformVelocity{ 0.0f, 0.0f };
	bool onOneWayPlatform = false;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(gravityScale);
		writer.Write(linearDrag);
		writer.Write(mass);
		writer.Write(useGravity);
	}

	void Deserialize(DataReader& reader)
	{
		gravityScale = 1.0f;
		linearDrag = 0.0f;
		mass = 1.0f;
		useGravity = false;

		constexpr U64 kBytes = sizeof(F32) * 3 + sizeof(bool);
		if (reader.Position() + kBytes <= static_cast<U64>(reader.Size()))
		{
			reader.Read(gravityScale);
			reader.Read(linearDrag);
			reader.Read(mass);
			reader.Read(useGravity);
		}

		velocity = { 0.0f, 0.0f };
		isGrounded = false;
		isTouchingCeiling = false;
		isAgainstWall = false;
		isOnSlippery = false;
		isInFluid = false;
		isOnClimbable = false;
		isClimbing = false;
		wallNormalX = 0.0f;
		dropThroughTimer = 0.0f;
		standingPlatformId = U32_MAX;
		platformVelocity = { 0.0f, 0.0f };
		onOneWayPlatform = false;
	}
};

struct NH_API ColliderAABB
{
	Vector2 halfExtents{ 0.5f, 0.5f }; // In world units (0.5 = 1x1 unit)
	Vector2 offset{ 0.0f, 0.0f };      // In world units
	bool isTrigger = false;
	bool isStatic = false;
	U32 layer = PhysicsLayer::Default;
	U32 mask = PhysicsLayer::All;
	String tag;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(halfExtents);
		writer.Write(offset);
		writer.Write(isTrigger);
		writer.Write(isStatic);
		writer.Write(layer);
		writer.Write(mask);
		writer.Write(tag);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(halfExtents);
		reader.Read(offset);

		isTrigger = false;
		isStatic = false;
		layer = PhysicsLayer::Default;
		mask = PhysicsLayer::All;
		tag.Clear();

		constexpr U64 kExtHeader = sizeof(bool) * 2 + sizeof(U32) * 2;
		if (reader.Position() + kExtHeader <= static_cast<U64>(reader.Size()))
		{
			reader.Read(isTrigger);
			reader.Read(isStatic);
			reader.Read(layer);
			reader.Read(mask);
			if (reader.Position() < static_cast<U64>(reader.Size()))
			{
				reader.Read(tag);
			}
		}
	}
};

struct NH_API ColliderCircle
{
	F32 radius = 0.5f;            // In world units
	Vector2 offset{ 0.0f, 0.0f }; // In world units
	bool isTrigger = false;
	bool isStatic = false;
	U32 layer = PhysicsLayer::Default;
	U32 mask = PhysicsLayer::All;
	String tag;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(radius);
		writer.Write(offset);
		writer.Write(isTrigger);
		writer.Write(isStatic);
		writer.Write(layer);
		writer.Write(mask);
		writer.Write(tag);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(radius);
		reader.Read(offset);
		reader.Read(isTrigger);
		reader.Read(isStatic);
		reader.Read(layer);
		reader.Read(mask);
		reader.Read(tag);
	}
};

enum class CapsuleDirection : U8
{
	Vertical = 0,
	Horizontal = 1
};

struct NH_API ColliderCapsule
{
	F32 radius = 0.35f;           // Hemisphere radius in world units
	F32 height = 1.2f;            // Total end-to-end height/length in world units (>= 2 * radius)
	Vector2 offset{ 0.0f, 0.0f }; // In world units
	CapsuleDirection direction = CapsuleDirection::Vertical;
	bool isTrigger = false;
	bool isStatic = false;
	U32 layer = PhysicsLayer::Default;
	U32 mask = PhysicsLayer::All;
	String tag;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(radius);
		writer.Write(height);
		writer.Write(offset);
		writer.Write(direction);
		writer.Write(isTrigger);
		writer.Write(isStatic);
		writer.Write(layer);
		writer.Write(mask);
		writer.Write(tag);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(radius);
		reader.Read(height);
		reader.Read(offset);
		reader.Read(direction);
		reader.Read(isTrigger);
		reader.Read(isStatic);
		reader.Read(layer);
		reader.Read(mask);
		reader.Read(tag);
	}
};

enum class PlatformMoveMode : U8
{
	PingPong  = 0,
	Loop      = 1,
	Once      = 2,
	Triggered = 3
};

enum class PlatformEasing : U8
{
	Linear        = 0,
	Smoothstep    = 1,
	EaseInOutSine = 2
};

struct NH_API MovingPlatform
{
	Vector2 moveOffset{ 4.0f, 0.0f }; // Travel offset from start position in world units
	F32 speed = 3.0f;                 // Travel speed in world units per second
	F32 pauseAtEnds = 0.35f;          // Pause duration (seconds) at each endpoint
	PlatformMoveMode moveMode = PlatformMoveMode::PingPong;
	PlatformEasing easing = PlatformEasing::Smoothstep;
	F32 startPhase = 0.0f;            // Normalized [0..1] starting position along path
	bool active = true;               // Whether the platform currently advances
	bool oneWay = false;              // Allow jumping up through from below & drop-through
	bool carryRiders = true;          // Carry Rigidbody2D entities standing on top
	bool inheritVelocityOnJump = true;// Impart platform velocity when jumping off
	F32 jumpVelocityCarryFactor = 1.0f;

	// Runtime state (not serialized)
	bool initialized = false;
	Vector2 originPosition{ 0.0f, 0.0f }; // Pixels
	F32 progress = 0.0f;
	F32 direction = 1.0f;
	F32 pauseTimer = 0.0f;
	bool triggered = false;
	Vector2 lastDelta{ 0.0f, 0.0f };       // Pixels moved in the current fixed step
	Vector2 currentVelocity{ 0.0f, 0.0f }; // Pixels/sec in the current fixed step

	void ResetRuntime()
	{
		initialized = false;
		originPosition = { 0.0f, 0.0f };
		progress = 0.0f;
		direction = 1.0f;
		pauseTimer = 0.0f;
		triggered = false;
		lastDelta = { 0.0f, 0.0f };
		currentVelocity = { 0.0f, 0.0f };
	}

	void Serialize(DataWriter& writer) const
	{
		writer.Write(moveOffset);
		writer.Write(speed);
		writer.Write(pauseAtEnds);
		writer.Write(moveMode);
		writer.Write(easing);
		writer.Write(startPhase);
		writer.Write(active);
		writer.Write(oneWay);
		writer.Write(carryRiders);
		writer.Write(inheritVelocityOnJump);
		writer.Write(jumpVelocityCarryFactor);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(moveOffset);
		reader.Read(speed);
		reader.Read(pauseAtEnds);
		reader.Read(moveMode);
		reader.Read(easing);
		reader.Read(startPhase);
		reader.Read(active);
		reader.Read(oneWay);
		reader.Read(carryRiders);
		reader.Read(inheritVelocityOnJump);
		reader.Read(jumpVelocityCarryFactor);
		ResetRuntime();
	}
};

struct NH_API Hurtbox
{
	Vector2 halfExtents{ 0.5f, 0.5f };
	Vector2 offset{ 0.0f, 0.0f };
	U32 teamId = 0;
	bool isInvincible = false;

	F32 iFrameDuration = 0.5f;
	F32 iFrameTimer = 0.0f;
	F32 stunTimer = 0.0f;

	bool IsStunned() const { return stunTimer > 0.0f; }

	void Serialize(DataWriter& writer) const
	{
		writer.Write(halfExtents);
		writer.Write(offset);
		writer.Write(teamId);
		writer.Write(isInvincible);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(halfExtents);
		reader.Read(offset);
		reader.Read(teamId);
		reader.Read(isInvincible);
		iFrameTimer = 0.0f;
		stunTimer = 0.0f;
	}
};

struct NH_API Hitbox
{
	Vector2 halfExtents{ 0.5f, 0.5f };
	Vector2 offset{ 0.0f, 0.0f };
	U32 teamId = 1;
	U32 damage = 1;

	Vector2 knockback{ 0.0f, 0.0f };

	bool isActive = false;

	F32 stunDuration = 0.2f;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(halfExtents);
		writer.Write(offset);
		writer.Write(teamId);
		writer.Write(damage);
		writer.Write(knockback);
		writer.Write(isActive);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(halfExtents);
		reader.Read(offset);
		reader.Read(teamId);
		reader.Read(damage);
		reader.Read(knockback);
		reader.Read(isActive);
	}
};

struct HitEvent
{
	U32 attackerEntity = U32_MAX;
	U32 defenderEntity = U32_MAX;
	U32 damage = 0;
	Vector2 knockback{ 0.0f, 0.0f };
	Vector2 hitPosition{ 0.0f, 0.0f };
};

struct HazardEvent
{
	U32 entity = U32_MAX;
	Vector2Int tileCoord{ 0, 0 };
	U32 hazardType = 0;
};

enum class TriggerPhase : U8
{
	Enter = 0,
	Stay,
	Exit
};

struct TriggerEvent
{
	U32 triggerEntity = U32_MAX;
	U32 otherEntity = U32_MAX;
	TriggerPhase phase = TriggerPhase::Enter;
	String triggerTag;
};

struct TileTriggerEvent
{
	U32 entity = U32_MAX;
	Vector2Int tileCoord{ 0, 0 };
	TriggerPhase phase = TriggerPhase::Enter;
};

struct CollisionManifold
{
	U32 entityA = U32_MAX;
	U32 entityB = U32_MAX;
	Vector2 normal{ 0.0f, 0.0f };
	F32 penetrationDepth = 0.0f;
	bool isHit = false;
};

struct RaycastHit
{
	bool hit = false;
	bool hitTile = false;
	U32 entity = U32_MAX;
	Vector2Int tileCoord{ 0, 0 };
	U32 tileCollisionType = U32_MAX;
	Vector2 point{ 0.0f, 0.0f };
	Vector2 normal{ 0.0f, 0.0f };
	F32 distance = 0.0f;
	F32 fraction = 1.0f;
};

struct OverlapResult
{
	bool isTile = false;
	U32 entity = U32_MAX;
	Vector2Int tileCoord{ 0, 0 };
	U32 tileCollisionType = U32_MAX;
};

class NH_API Physics
{
public:
	using HitCallback = Function<void(const HitEvent&)>;
	using HazardCallback = Function<bool(const HazardEvent&)>;
	using TriggerCallback = Function<void(const TriggerEvent&)>;
	using TileTriggerCallback = Function<void(const TileTriggerEvent&)>;
	using CollisionCallback = Function<void(const CollisionManifold&)>;

	static bool IntersectCircleCircle(const Vector2& posA, F32 radA, const Vector2& posB, F32 radB);
	static bool IntersectAABBAABB(const Vector2& posA, const Vector2& extA, const Vector2& posB, const Vector2& extB);
	static bool IntersectCircleAABB(const Vector2& circlePos, F32 radius, const Vector2& aabbPos, const Vector2& aabbExtents);

	static RaycastHit Raycast(
		const Vector2& origin,
		const Vector2& direction,
		F32 maxDistance,
		QueryMask queryMask = QueryMask::AllSolid,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static Vector<RaycastHit> RaycastAll(
		const Vector2& origin,
		const Vector2& direction,
		F32 maxDistance,
		QueryMask queryMask = QueryMask::AllSolid,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static RaycastHit Linecast(
		const Vector2& start,
		const Vector2& end,
		QueryMask queryMask = QueryMask::AllSolid,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static bool HasLineOfSight(
		const Vector2& from,
		const Vector2& to,
		U32 ignoreEntityA = U32_MAX,
		U32 ignoreEntityB = U32_MAX,
		U32 layerMask = PhysicsLayer::All);

	static Vector<OverlapResult> OverlapAABB(
		const Vector2& center,
		const Vector2& halfExtents,
		QueryMask queryMask = QueryMask::All,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static Vector<OverlapResult> OverlapCircle(
		const Vector2& center,
		F32 radius,
		QueryMask queryMask = QueryMask::All,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static Vector<OverlapResult> OverlapPoint(
		const Vector2& point,
		QueryMask queryMask = QueryMask::All,
		U32 layerMask = PhysicsLayer::All,
		U32 ignoreEntity = U32_MAX);

	static void SetHitCallback(HitCallback callback);
	static void SetHazardCallback(HazardCallback callback);
	static void SetTriggerCallback(TriggerCallback callback);
	static void SetTileTriggerCallback(TileTriggerCallback callback);
	static void SetCollisionCallback(CollisionCallback callback);
	static void ClearCallbacks();
	static void RespawnEntity(U32 entityId);

private:
	static bool Initialize();
	static void Shutdown();

	static void Update();

	static HitCallback hitCallback;
	static HazardCallback hazardCallback;
	static TriggerCallback triggerCallback;
	static TileTriggerCallback tileTriggerCallback;
	static CollisionCallback collisionCallback;

	static Hashset<U64> activeTriggerPairs;
	static Hashset<U64> activeTileTriggers;

	friend class Nihility;

	STATIC_CLASS(Physics);
};