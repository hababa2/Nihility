#pragma once

#include "Defines.hpp"

#include "Platform/Audio.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Resources/AssetHash.hpp"


struct EntityRemapper;
struct Rigidbody2D;

struct NH_API Transform2D
{
	Vector2 position{ 0.0f, 0.0f };
	Vector2 scale{ 1.0f, 1.0f };
	F32 rotation{ 0.0f };

	void Serialize(DataWriter& writer) const
	{
		writer.Write(position);
		writer.Write(scale);
		writer.Write(rotation);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(position);
		reader.Read(scale);
		reader.Read(rotation);
	}
};

struct NH_API SpriteComponent
{
	AssetId textureId{ InvalidAssetId };
	AssetId normalTextureId{ InvalidAssetId };
	Vector4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
	Vector4 uvRect{ 0.0f, 0.0f, 1.0f, 1.0f };
	U32 zIndex{ 0 };
	bool flipX{ false };
	bool flipY{ false };

	void Serialize(DataWriter& writer) const
	{
		writer.Write(textureId);
		writer.Write(color);
		writer.Write(zIndex);
		writer.Write(normalTextureId);
		writer.Write(uvRect);
		writer.Write(flipX);
		writer.Write(flipY);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(textureId);
		reader.Read(color);
		reader.Read(zIndex);

		normalTextureId = InvalidAssetId;
		uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		flipX = false;
		flipY = false;

		constexpr U64 kExtendedBytes = sizeof(AssetId) + sizeof(Vector4) + sizeof(bool) * 2;
		if (reader.Position() + kExtendedBytes <= static_cast<U64>(reader.Size()))
		{
			reader.Read(normalTextureId);
			reader.Read(uvRect);
			reader.Read(flipX);
			reader.Read(flipY);
		}
	}
};

struct NH_API PointLight
{
	Vector3 color{ 1.0f, 1.0f, 1.0f };
	F32 intensity = 1.0f;
	F32 radius = 100.0f;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(color);
		writer.Write(intensity);
		writer.Write(radius);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(color);
		reader.Read(intensity);
		reader.Read(radius);
	}
};

struct NH_API ShadowCaster
{
	Vector3 absorption{ 0.0f, 0.0f, 0.0f };
	F32 opacity = 1.0f;
	bool enabled = true;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(absorption);
		writer.Write(opacity);
		writer.Write(enabled);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(absorption);
		reader.Read(opacity);
		reader.Read(enabled);
	}
};

struct NH_API SpotLight
{
	Vector3 color{ 1.0f, 0.95f, 0.85f };
	F32 intensity = 1.5f;
	F32 radius = 160.0f;
	F32 directionAngle = 90.0f; // Degrees (0 = right, 90 = down); added to Transform2D::rotation
	F32 innerAngle = 20.0f;     // Half-angle of full-brightness core (degrees)
	F32 outerAngle = 38.0f;     // Half-angle of outer falloff edge (degrees)
	bool enabled = true;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(color);
		writer.Write(intensity);
		writer.Write(radius);
		writer.Write(directionAngle);
		writer.Write(innerAngle);
		writer.Write(outerAngle);
		writer.Write(enabled);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(color);
		reader.Read(intensity);
		reader.Read(radius);
		reader.Read(directionAngle);
		reader.Read(innerAngle);
		reader.Read(outerAngle);
		reader.Read(enabled);
	}
};

struct NH_API DirectionalLight
{
	Vector3 color{ 1.0f, 0.96f, 0.88f };
	F32 intensity = 1.0f;
	F32 directionAngle = 65.0f; // Degrees: direction light travels (65 = down-right from upper-left)
	F32 angularRadius = 6.0f;   // Degrees: sun/moon disc half-angle (controls shadow softness)
	bool enabled = true;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(color);
		writer.Write(intensity);
		writer.Write(directionAngle);
		writer.Write(angularRadius);
		writer.Write(enabled);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(color);
		reader.Read(intensity);
		reader.Read(directionAngle);
		reader.Read(angularRadius);
		reader.Read(enabled);
	}
};

enum class LightOccluderShape : U8
{
	Box = 0,
	Circle = 1
};

struct NH_API LightOccluder
{
	Vector2 halfExtents{ 0.5f, 0.5f }; // In world units (scaled by Transform2D::scale * UnitSize)
	Vector2 offset{ 0.0f, 0.0f };      // Local offset in world units
	Vector3 absorption{ 0.0f, 0.0f, 0.0f };
	F32 opacity = 1.0f;
	LightOccluderShape shape = LightOccluderShape::Box;
	bool enabled = true;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(halfExtents);
		writer.Write(offset);
		writer.Write(absorption);
		writer.Write(opacity);
		writer.Write(shape);
		writer.Write(enabled);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(halfExtents);
		reader.Read(offset);
		reader.Read(absorption);
		reader.Read(opacity);
		reader.Read(shape);
		reader.Read(enabled);
	}
};

enum class PlayerEventType : U8
{
	Jumped = 0,
	AirJumped,
	WallJumped,
	Landed,
	DashStarted,
	DashEnded,
	CrouchStarted,
	CrouchEnded,
	ClimbStarted,
	ClimbEnded,
	DropThrough
};

struct NH_API PlayerActionEvent
{
	U32 entityId = U32_MAX;
	PlayerEventType type = PlayerEventType::Jumped;
	Vector2 position{ 0.0f, 0.0f };
	Vector2 velocity{ 0.0f, 0.0f };
	bool facingRight = true;
	I32 jumpIndex = 0;
};

struct NH_API PlayerModifiers
{
	F32 speedMultiplier = 1.0f;
	F32 jumpHeightMultiplier = 1.0f;
	F32 gravityMultiplier = 1.0f;
	F32 dashSpeedMultiplier = 1.0f;
	I32 bonusAirJumps = 0;
	I32 bonusAirDashes = 0;

	bool inputLocked = false;
	bool overrideHorizontalControl = false;
	bool overrideVerticalControl = false;
	bool overrideGravity = false;

	void Reset()
	{
		speedMultiplier = 1.0f;
		jumpHeightMultiplier = 1.0f;
		gravityMultiplier = 1.0f;
		dashSpeedMultiplier = 1.0f;
		bonusAirJumps = 0;
		bonusAirDashes = 0;
		inputLocked = false;
		overrideHorizontalControl = false;
		overrideVerticalControl = false;
		overrideGravity = false;
	}
};

struct NH_API PlayerController
{
	using CustomUpdateFn = void(*)(U32 entityId, PlayerController& controller, Rigidbody2D& body, F32 dt, void* userData);

	// ---- Movement (units / seconds) ----
	F32 maxSpeed = 12.0f;
	F32 accelerationTime = 0.15f;
	F32 decelerationTime = 0.12f;
	F32 airAccelerationFactor = 0.85f;
	F32 airDecelerationFactor = 0.65f;
	F32 turnaroundMultiplier = 1.5f;
	bool snapSpriteToPixel = false;

	// ---- Jumping & Gravity (units / seconds) ----
	bool enableJump = true;
	F32 jumpHeight = 3.5f;
	I32 maxJumps = 1;
	F32 airJumpHeightMultiplier = 0.9f;
	F32 gravity = 65.0f;
	F32 descendingGravityFactor = 1.35f;
	F32 terminalVelocity = 32.0f;

	bool enableVariableJump = true;
	F32 jumpCutMultiplier = 0.5f;

	bool enableApexHang = true;
	F32 apexVelocityThreshold = 2.5f;
	F32 apexGravityFactor = 0.55f;

	F32 coyoteTime = 0.1f;
	F32 jumpBufferTime = 0.1f;

	bool enableCornerCorrection = true;
	F32 cornerCorrectionDistance = 0.25f;

	// ---- Crouching ----
	bool enableCrouch = true;
	F32 crouchSpeedMultiplier = 0.5f;
	F32 crouchColliderHeightScale = 0.5f;

	// ---- Dashing ----
	bool enableDash = true;
	F32 dashSpeedMultiplier = 2.5f;
	F32 dashDuration = 0.15f;
	F32 dashCooldown = 0.35f;
	I32 maxAirDashes = 1;
	F32 dashGravityScale = 0.0f;
	bool dashAllowVertical = false;
	F32 dashEndVelocityFactor = 0.5f;

	// ---- Wall Movement ----
	bool enableWallSlide = false;
	F32 wallSlideSpeed = 4.0f;
	bool enableWallJump = false;
	Vector2 wallJumpForce{ 12.0f, 16.0f };
	F32 wallJumpLockTime = 0.12f;

	// ---- Climbing & World Interaction ----
	bool enableClimbing = true;
	F32 climbSpeed = 10.0f;
	bool enableDropThrough = true;
	bool enableSwimming = true;
	Vector2 spawnPosition{ 0.0f, 0.0f };

	// ---- Configurable Input Action / Axis Names ----
	String moveHorizontalAxis = "Horizontal";
	String moveVerticalAxis = "Vertical";
	String jumpAction = "Jump";
	String dashAction = "Dash";
	String crouchAction = "Crouch";

	// ---- Transient Runtime State (not serialized) ----
	bool facingRight = true;
	bool isCrouching = false;
	bool isDashing = false;
	bool isWallSliding = false;
	bool wasGrounded = false;
	bool wasClimbing = false;

	I32 jumpsRemaining = 1;
	I32 airDashesRemaining = 1;
	F32 coyoteTimer = 0.0f;
	F32 jumpBufferTimer = 0.0f;
	F32 dashTimer = 0.0f;
	F32 dashCooldownTimer = 0.0f;
	F32 inputLockTimer = 0.0f;
	Vector2 dashDirection{ 1.0f, 0.0f };

	Vector2 rawMoveInput{ 0.0f, 0.0f };
	bool jumpPressedThisStep = false;
	bool jumpReleasedThisStep = false;
	bool dashPressedThisStep = false;
	bool crouchHeldThisStep = false;

	bool colliderBaselineCaptured = false;
	Vector2 baseColliderHalfExtents{ 0.5f, 0.5f };
	Vector2 baseColliderOffset{ 0.0f, 0.0f };

	// ---- Powers / Gameplay Extensibility Hooks (not serialized) ----
	PlayerModifiers modifiers{};
	CustomUpdateFn customPreUpdate = nullptr;
	CustomUpdateFn customPostUpdate = nullptr;
	void* customUserData = nullptr;

	void LockInput(F32 durationSec)
	{
		inputLockTimer = Math::Max(inputLockTimer, Math::Max(0.0f, durationSec));
	}

	void CancelDash()
	{
		isDashing = false;
		dashTimer = 0.0f;
	}

	void ResetAirResources()
	{
		jumpsRemaining = Math::Max(0, maxJumps + modifiers.bonusAirJumps);
		airDashesRemaining = Math::Max(0, maxAirDashes + modifiers.bonusAirDashes);
	}

	void ResetRuntimeState();
	F32 ComputeJumpSpeedPx(F32 unitPx, F32 heightMultiplier = 1.0f) const;

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
};

struct NH_API Camera
{
	Matrix4 projection{ 1.0f };
	Matrix4 view{ 1.0f };

	F32 orthoHeight = 15.0f;
	F32 zoom = 1.0f;
	F32 targetZoom = 1.0f;
	F32 zoomSmoothSpeed = 8.0f;

	bool clampToBounds = false;
	Vector2 boundsMin{ 0.0f, 0.0f };
	Vector2 boundsMax{ 1920.0f, 1080.0f };

	F32 shakeDecay = 1.8f;
	F32 maxShakeOffset = 22.0f;
	F32 maxShakeAngleDeg = 2.5f;
	F32 shakeFrequency = 28.0f;

	F32 shakeTrauma = 0.0f;
	F32 shakeTime = 0.0f;
	Vector2 currentShakeOffset{ 0.0f, 0.0f };
	F32 currentShakeAngle = 0.0f;

	void AddShake(F32 trauma)
	{
		shakeTrauma = Math::Clamp(shakeTrauma + trauma, 0.0f, 1.0f);
	}

	void SetZoom(F32 newZoom, bool instant = false)
	{
		targetZoom = Math::Clamp(newZoom, 0.1f, 8.0f);
		if (instant) { zoom = targetZoom; }
	}

	void SetBounds(const Vector2& minBound, const Vector2& maxBound)
	{
		clampToBounds = true;
		boundsMin = Math::Min(minBound, maxBound);
		boundsMax = Math::Max(minBound, maxBound);
	}

	void ClearBounds()
	{
		clampToBounds = false;
	}

	void Serialize(DataWriter& writer) const
	{
		writer.Write(projection);
		writer.Write(view);
		writer.Write(zoom);
		writer.Write(targetZoom);
		writer.Write(zoomSmoothSpeed);
		writer.Write(clampToBounds);
		writer.Write(boundsMin);
		writer.Write(boundsMax);
		writer.Write(shakeDecay);
		writer.Write(maxShakeOffset);
		writer.Write(maxShakeAngleDeg);
		writer.Write(shakeFrequency);
		writer.Write(orthoHeight);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(projection);
		reader.Read(view);

		orthoHeight = 15.0f;
		zoom = 1.0f;
		targetZoom = 1.0f;
		zoomSmoothSpeed = 8.0f;
		clampToBounds = false;
		boundsMin = { 0.0f, 0.0f };
		boundsMax = { 1920.0f, 1080.0f };
		shakeDecay = 1.8f;
		maxShakeOffset = 22.0f;
		maxShakeAngleDeg = 2.5f;
		shakeFrequency = 28.0f;

		constexpr U64 kExtBytes = sizeof(F32) * 7 + sizeof(bool) + sizeof(Vector2) * 2;
		if (reader.Position() + kExtBytes <= static_cast<U64>(reader.Size()))
		{
			reader.Read(zoom);
			reader.Read(targetZoom);
			reader.Read(zoomSmoothSpeed);
			reader.Read(clampToBounds);
			reader.Read(boundsMin);
			reader.Read(boundsMax);
			reader.Read(shakeDecay);
			reader.Read(maxShakeOffset);
			reader.Read(maxShakeAngleDeg);
			reader.Read(shakeFrequency);
			zoom = targetZoom;
		}

		if (reader.Position() + sizeof(F32) <= static_cast<U64>(reader.Size()))
		{
			reader.Read(orthoHeight);
		}

		shakeTrauma = 0.0f;
		shakeTime = 0.0f;
		currentShakeOffset = { 0.0f, 0.0f };
		currentShakeAngle = 0.0f;
	}
};

struct NH_API CameraTarget
{
	U32 targetEntity = U32_MAX;
	Vector2 offset{ 0.0f, 0.0f };
	F32 smoothSpeed = 15.0f;

	Vector2 deadzone{ 0.0f, 0.0f };

	bool enableLookahead = false;
	Vector2 lookaheadDistance{ 64.0f, 16.0f };
	F32 lookaheadSmoothSpeed = 4.0f;

	Vector2 currentLookahead{ 0.0f, 0.0f };

	void Serialize(DataWriter& writer) const
	{
		writer.Write(targetEntity);
		writer.Write(offset);
		writer.Write(smoothSpeed);
		writer.Write(deadzone);
		writer.Write(enableLookahead);
		writer.Write(lookaheadDistance);
		writer.Write(lookaheadSmoothSpeed);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(targetEntity);
		reader.Read(offset);
		reader.Read(smoothSpeed);

		deadzone = { 0.0f, 0.0f };
		enableLookahead = false;
		lookaheadDistance = { 64.0f, 16.0f };
		lookaheadSmoothSpeed = 4.0f;
		currentLookahead = { 0.0f, 0.0f };

		constexpr U64 kExtBytes = sizeof(Vector2) * 2 + sizeof(bool) + sizeof(F32);
		if (reader.Position() + kExtBytes <= static_cast<U64>(reader.Size()))
		{
			reader.Read(deadzone);
			reader.Read(enableLookahead);
			reader.Read(lookaheadDistance);
			reader.Read(lookaheadSmoothSpeed);
		}
	}

	void RemapEntities(const EntityRemapper& remapper);
};

struct NH_API ParallaxLayer
{
	Vector2 scrollFactor{ 0.5f, 0.5f };
	Vector2 autoScrollSpeed{ 0.0f, 0.0f };
	bool repeatX = true;
	bool repeatY = false;

	Vector2 driftOffset{ 0.0f, 0.0f };

	void Serialize(DataWriter& writer) const
	{
		writer.Write(scrollFactor);
		writer.Write(autoScrollSpeed);
		writer.Write(repeatX);
		writer.Write(repeatY);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(scrollFactor);
		reader.Read(autoScrollSpeed);
		reader.Read(repeatX);
		reader.Read(repeatY);
		driftOffset = { 0.0f, 0.0f };
	}
};

struct NH_API AudioEmitter
{
	AssetId clipId{ InvalidAssetId };
	String channelName = "SFX"; // "Music", "SFX", "Ambient", "UI", or custom channel
	F32 volume = 1.0f;
	F32 pitch = 1.0f;
	F32 pitchVariance = 0.0f;
	bool loop = true;
	bool playOnStart = true;
	bool spatial = true;
	F32 minDistance = 32.0f;
	F32 maxDistance = 600.0f;
	F32 rolloff = 1.0f;

	// Transient runtime state (not serialized)
	PlaybackHandle handle{ U32_MAX };
	Vector2 prevPosition{ 0.0f, 0.0f };
	bool started{ false };

	void Serialize(DataWriter& writer) const
	{
		writer.Write(clipId);
		writer.Write(prevPosition);
		writer.Write(channelName);
		writer.Write(volume);
		writer.Write(pitch);
		writer.Write(pitchVariance);
		writer.Write(loop);
		writer.Write(playOnStart);
		writer.Write(spatial);
		writer.Write(minDistance);
		writer.Write(maxDistance);
		writer.Write(rolloff);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(clipId);
		reader.Read(prevPosition);

		channelName = "SFX";
		volume = 1.0f;
		pitch = 1.0f;
		pitchVariance = 0.0f;
		loop = true;
		playOnStart = true;
		spatial = true;
		minDistance = 32.0f;
		maxDistance = 600.0f;
		rolloff = 1.0f;

		if (reader.Position() + sizeof(U64) <= static_cast<U64>(reader.Size()))
		{
			reader.Read(channelName);
			if (reader.Position() + sizeof(F32) * 6 + sizeof(bool) * 3 <= static_cast<U64>(reader.Size()))
			{
				reader.Read(volume);
				reader.Read(pitch);
				reader.Read(pitchVariance);
				reader.Read(loop);
				reader.Read(playOnStart);
				reader.Read(spatial);
				reader.Read(minDistance);
				reader.Read(maxDistance);
				reader.Read(rolloff);
			}
		}

		handle = U32_MAX;
		started = false;
	}
};

struct NH_API EntityName
{
	String name = "Entity";

	void Serialize(DataWriter& writer) const
	{
		writer.Write(name);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(name);
	}
};

struct NH_API EntityHierarchy
{
	U32 parent = U32_MAX;
	Vector<U32> children;
	I32 sortOrder = 0;

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
	void RemapEntities(const EntityRemapper& remapper);
};

struct NH_API PrefabInstance
{
	AssetId prefabId = InvalidAssetId;
	Vector<String> overriddenFields;
	Vector<String> removedComponents;
	Vector<String> addedComponents;

	static String MakeFieldKey(StringView componentName, StringView fieldName);

	bool IsFieldOverridden(StringView componentName, StringView fieldName) const;
	void MarkFieldOverridden(StringView componentName, StringView fieldName);
	void ClearFieldOverride(StringView componentName, StringView fieldName);

	bool IsComponentRemoved(StringView componentName) const;
	void MarkComponentRemoved(StringView componentName);
	void ClearComponentRemoved(StringView componentName);

	bool IsComponentAdded(StringView componentName) const;
	void MarkComponentAdded(StringView componentName);
	void ClearComponentAdded(StringView componentName);

	bool HasAnyOverrides() const;
	void ClearAllOverrides();

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
};

struct NH_API NoSerialization
{
	void Serialize(DataWriter& writer) const {}
	void Deserialize(DataReader& reader) {}
};

struct NH_API ScenePortal
{
	String targetScene;
	String targetSpawnTag;
	Vector2 spawnPosition{ 0.0f, 0.0f };
	bool useSpawnPosition = false;
	Vector2 halfExtents{ 0.5f, 0.75f };
	Vector2 offset{ 0.0f, 0.0f };
	bool requireInteract = false;
	String interactAction = "Interact";
	bool enabled = true;

	// Transition settings (0=None, 1=Fade, 2=Iris, 3=WipeLeft, 4=WipeRight, 5=WipeUp, 6=WipeDown, 7=Diamond, 8=Pixelate)
	U8 transitionType = 1;
	F32 transitionOutDuration = 0.35f;
	F32 transitionInDuration = 0.35f;
	Vector3 transitionColor{ 0.0f, 0.0f, 0.0f };
	F32 transitionSoftness = 0.04f;
	bool transitionFocusPlayer = true;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(targetScene);
		writer.Write(targetSpawnTag);
		writer.Write(spawnPosition);
		writer.Write(useSpawnPosition);
		writer.Write(halfExtents);
		writer.Write(offset);
		writer.Write(requireInteract);
		writer.Write(interactAction);
		writer.Write(enabled);

		writer.Write(transitionType);
		writer.Write(transitionOutDuration);
		writer.Write(transitionInDuration);
		writer.Write(transitionColor);
		writer.Write(transitionSoftness);
		writer.Write(transitionFocusPlayer);
	}

	void Deserialize(DataReader& reader)
	{
		*this = ScenePortal{};
		reader.Read(targetScene);
		reader.Read(targetSpawnTag);
		reader.Read(spawnPosition);
		reader.Read(useSpawnPosition);
		reader.Read(halfExtents);
		reader.Read(offset);
		reader.Read(requireInteract);
		reader.Read(interactAction);
		reader.Read(enabled);

		constexpr U64 kTransitionBytes = sizeof(U8) + sizeof(F32) * 3 + sizeof(Vector3) + sizeof(bool);
		if (reader.Position() + kTransitionBytes <= static_cast<U64>(reader.Size()))
		{
			reader.Read(transitionType);
			reader.Read(transitionOutDuration);
			reader.Read(transitionInDuration);
			reader.Read(transitionColor);
			reader.Read(transitionSoftness);
			reader.Read(transitionFocusPlayer);
		}
	}
};

struct NH_API UILayoutComponent
{
	AssetId layoutId = InvalidAssetId;
	String layoutPath;
	bool visible = true;
	bool loadInEditor = true;
	I32 zOrderOffset = 0;

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
};