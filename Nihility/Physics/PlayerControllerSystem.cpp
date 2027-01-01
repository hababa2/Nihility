#include "Components/Registry.hpp"

#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Animation.hpp"
#include "Rendering/UI.hpp"
#include "Platform/Input.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"

#include <cmath>

static void EmitPlayerEvent(U32 id, PlayerEventType type, const Transform2D& trans, const Rigidbody2D& body, const PlayerController& pc, I32 jumpIndex = 0)
{
	if (Events::HasSubscribers<PlayerActionEvent>())
	{
		Events::Emit(PlayerActionEvent{
			id,
			type,
			trans.position,
			body.velocity,
			pc.facingRight,
			jumpIndex
		});
	}

	if (Registry::HasComponent<SpriteAnimator>(id))
	{
		SpriteAnimator& anim = Registry::GetComponent<SpriteAnimator>(id);
		if (anim.autoDriveFromPhysics && anim.controllerId != InvalidAssetId)
		{
			if (std::shared_ptr<AnimationController> ctrl = AnimationManager::Get(anim.controllerId))
			{
				switch (type)
				{
				case PlayerEventType::Jumped:
				case PlayerEventType::AirJumped:
				case PlayerEventType::WallJumped:
					if (ctrl->FindParameter("Jump")) { anim.SetTrigger("Jump"); }
					break;
				case PlayerEventType::Landed:
					if (ctrl->FindParameter("Land")) { anim.SetTrigger("Land"); }
					break;
				case PlayerEventType::DashStarted:
					if (ctrl->FindParameter("Dash")) { anim.SetTrigger("Dash"); }
					break;
				default:
					break;
				}
			}
		}
	}
}

static bool HasSolidOverlap(const Vector<OverlapResult>& overlaps)
{
	for (const OverlapResult& ov : overlaps)
	{
		if (ov.isTile)
		{
			if (ov.tileCollisionType == (U32)CollisionType::Solid ||
				ov.tileCollisionType == (U32)CollisionType::Slippery)
			{
				return true;
			}
		}
		else if (ov.entity != U32_MAX && Registry::IsAlive(ov.entity) && Registry::HasComponent<ColliderAABB>(ov.entity))
		{
			if (!Registry::GetComponent<ColliderAABB>(ov.entity).isTrigger)
			{
				return true;
			}
		}
	}
	return false;
}

static void ApplyCornerCorrection(U32 id, const PlayerController& controller, Transform2D& transform, const Rigidbody2D& body, F32 dt, F32 unitPx)
{
	if (!controller.enableCornerCorrection || body.velocity.y >= 0.0f || !Registry::HasComponent<ColliderAABB>(id))
	{
		return;
	}

	const ColliderAABB& collider = Registry::GetComponent<ColliderAABB>(id);
	const Vector2 halfPx = collider.halfExtents * Math::Abs(transform.scale) * unitPx;
	const Vector2 offPx = collider.offset * transform.scale * unitPx;
	const F32 centerX = transform.position.x + offPx.x;
	const F32 leftX = centerX - halfPx.x;
	const F32 rightX = centerX + halfPx.x;
	const F32 topY = transform.position.y + offPx.y - halfPx.y;

	const F32 probeDist = Math::Max(2.0f, (-body.velocity.y * dt) + 2.0f);
	const F32 maxNudgePx = Math::Clamp(controller.cornerCorrectionDistance * unitPx, 1.0f, Math::Max(1.0f, halfPx.x * 0.9f));

	const RaycastHit leftHit = Physics::Raycast({ leftX + 0.5f, topY }, { 0.0f, -1.0f }, probeDist, QueryMask::AllSolid, collider.mask, id);
	const RaycastHit midHit = Physics::Raycast({ centerX, topY }, { 0.0f, -1.0f }, probeDist, QueryMask::AllSolid, collider.mask, id);
	const RaycastHit rightHit = Physics::Raycast({ rightX - 0.5f, topY }, { 0.0f, -1.0f }, probeDist, QueryMask::AllSolid, collider.mask, id);

	if (midHit.hit) { return; }

	if (leftHit.hit && !rightHit.hit)
	{
		const RaycastHit innerHit = Physics::Raycast({ leftX + maxNudgePx, topY }, { 0.0f, -1.0f }, probeDist, QueryMask::AllSolid, collider.mask, id);
		if (innerHit.hit) { return; }

		F32 nudge = maxNudgePx * 0.5f;
		if (leftHit.hitTile)
		{
			const F32 tileRight = (leftHit.tileCoord.x + 1) * unitPx;
			nudge = Math::Clamp((tileRight - leftX) + 0.25f, 0.5f, maxNudgePx);
		}

		const Vector2 testCenter{ centerX + nudge, transform.position.y + offPx.y };
		const Vector2 testHalf{ Math::Max(0.5f, halfPx.x - 0.5f), Math::Max(0.5f, halfPx.y - 1.0f) };
		if (!HasSolidOverlap(Physics::OverlapAABB(testCenter, testHalf, QueryMask::AllSolid, collider.mask, id)))
		{
			transform.position.x += nudge;
		}
	}
	else if (rightHit.hit && !leftHit.hit)
	{
		const RaycastHit innerHit = Physics::Raycast({ rightX - maxNudgePx, topY }, { 0.0f, -1.0f }, probeDist, QueryMask::AllSolid, collider.mask, id);
		if (innerHit.hit) { return; }

		F32 nudge = maxNudgePx * 0.5f;
		if (rightHit.hitTile)
		{
			const F32 tileLeft = rightHit.tileCoord.x * unitPx;
			nudge = Math::Clamp((rightX - tileLeft) + 0.25f, 0.5f, maxNudgePx);
		}

		const Vector2 testCenter{ centerX - nudge, transform.position.y + offPx.y };
		const Vector2 testHalf{ Math::Max(0.5f, halfPx.x - 0.5f), Math::Max(0.5f, halfPx.y - 1.0f) };
		if (!HasSolidOverlap(Physics::OverlapAABB(testCenter, testHalf, QueryMask::AllSolid, collider.mask, id)))
		{
			transform.position.x -= nudge;
		}
	}
}

void UpdatePlayer()
{
	if (SceneManager::CurrentState() != EngineState::Playing) { return; }

	const F32 dt = (F32)Time::FixedDeltaTime();
	const F32 unitPx = Math::Max(1.0f, Tilemap::UnitSize());
	const bool uiBlocksInput = UI::HasTextFocus();

	ComponentView<PlayerController, Rigidbody2D> view = Registry::View<PlayerController, Rigidbody2D>();

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		if (!view.Matches(id)) { continue; }
		auto [controller, body] = view.Get(id);
		Transform2D& transform = Registry::GetTransform(id);

		// Capture baseline collider dimensions once for safe crouch resizing
		if (!controller.colliderBaselineCaptured && Registry::HasComponent<ColliderAABB>(id))
		{
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			controller.baseColliderHalfExtents = col.halfExtents;
			controller.baseColliderOffset = col.offset;
			controller.colliderBaselineCaptured = true;
			controller.jumpsRemaining = Math::Max(0, controller.maxJumps + controller.modifiers.bonusAirJumps);
			controller.airDashesRemaining = Math::Max(0, controller.maxAirDashes + controller.modifiers.bonusAirDashes);
		}

		// Sample inputs (fixed-step latched via Input::BeginFixedStep)
		F32 moveX = 0.0f;
		F32 moveY = 0.0f;
		bool jumpPressed = false;
		bool jumpReleased = false;
		bool dashPressed = false;
		bool crouchHeld = false;

		if (!uiBlocksInput)
		{
			if (!controller.moveHorizontalAxis.Empty()) { moveX = Input::GetAxis(controller.moveHorizontalAxis); }
			if (!controller.moveVerticalAxis.Empty())   { moveY = Input::GetAxis(controller.moveVerticalAxis); }
			if (!controller.jumpAction.Empty())
			{
				jumpPressed = Input::GetAction(controller.jumpAction, InputType::Press);
				jumpReleased = Input::GetAction(controller.jumpAction, InputType::Unpress);
			}
			if (!controller.dashAction.Empty())
			{
				dashPressed = Input::GetAction(controller.dashAction, InputType::Press);
			}
			const bool crouchActionDown = !controller.crouchAction.Empty() && Input::GetAction(controller.crouchAction, InputType::Down);
			crouchHeld = crouchActionDown || (moveY > 0.5f);
		}

		controller.rawMoveInput = { moveX, moveY };
		controller.jumpPressedThisStep = jumpPressed;
		controller.jumpReleasedThisStep = jumpReleased;
		controller.dashPressedThisStep = dashPressed;
		controller.crouchHeldThisStep = crouchHeld;

		// Powers / Gameplay Pre-Update Hook
		if (controller.customPreUpdate)
		{
			controller.customPreUpdate(id, controller, body, dt, controller.customUserData);
		}

		const PlayerModifiers& mods = controller.modifiers;
		const bool isStunned = Registry::HasComponent<Hurtbox>(id) && Registry::GetComponent<Hurtbox>(id).IsStunned();

		// Decay timers
		if (controller.dashCooldownTimer > 0.0f) { controller.dashCooldownTimer = Math::Max(0.0f, controller.dashCooldownTimer - dt); }
		if (controller.inputLockTimer > 0.0f)    { controller.inputLockTimer = Math::Max(0.0f, controller.inputLockTimer - dt); }

		const I32 totalMaxJumps = Math::Max(0, controller.maxJumps + mods.bonusAirJumps);
		const I32 totalMaxAirDashes = Math::Max(0, controller.maxAirDashes + mods.bonusAirDashes);

		// Landing detection & resource refresh
		if (body.isGrounded && !controller.wasGrounded)
		{
			controller.jumpsRemaining = totalMaxJumps;
			controller.airDashesRemaining = totalMaxAirDashes;
			EmitPlayerEvent(id, PlayerEventType::Landed, transform, body, controller);
		}
		controller.wasGrounded = body.isGrounded;

		if (body.isGrounded)
		{
			controller.coyoteTimer = controller.coyoteTime;
			controller.jumpsRemaining = totalMaxJumps;
			controller.airDashesRemaining = totalMaxAirDashes;
		}
		else
		{
			controller.coyoteTimer = Math::Max(0.0f, controller.coyoteTimer - dt);
			if (controller.coyoteTimer <= 0.0f)
			{
				controller.jumpsRemaining = Math::Min(controller.jumpsRemaining, Math::Max(0, totalMaxJumps - 1));
			}
		}

		if (jumpPressed && controller.jumpBufferTime > 0.0f)
		{
			controller.jumpBufferTimer = controller.jumpBufferTime;
		}
		else
		{
			controller.jumpBufferTimer = Math::Max(0.0f, controller.jumpBufferTimer - dt);
		}

		const F32 baseGravityPx = controller.gravity * unitPx * Math::Max(0.0f, mods.gravityMultiplier);
		const F32 terminalVelPx = controller.terminalVelocity * unitPx;

		// Stunned state (knockback / hitstun)
		if (isStunned)
		{
			controller.CancelDash();
			controller.isWallSliding = false;
			if (!mods.overrideGravity)
			{
				const F32 g = (body.isInFluid && controller.enableSwimming) ? (baseGravityPx * 0.35f) : baseGravityPx;
				body.velocity.y = Math::Min(body.velocity.y + g * dt, terminalVelPx);
			}
			body.velocity.x *= std::exp(-6.0f * dt);
			if (controller.customPostUpdate) { controller.customPostUpdate(id, controller, body, dt, controller.customUserData); }
			continue;
		}

		const bool inputUnlocked = !mods.inputLocked && (controller.inputLockTimer <= 0.0f);

		// Facing direction
		if (inputUnlocked && !controller.isDashing)
		{
			if (moveX > 0.1f)       { controller.facingRight = true; }
			else if (moveX < -0.1f) { controller.facingRight = false; }
		}

		// ---- Climbing ----
		if (controller.enableClimbing && body.isOnClimbable && inputUnlocked && std::abs(moveY) > 0.25f)
		{
			if (!body.isClimbing)
			{
				body.isClimbing = true;
				controller.CancelDash();
				controller.isWallSliding = false;
				controller.jumpsRemaining = totalMaxJumps;
				controller.airDashesRemaining = totalMaxAirDashes;
				EmitPlayerEvent(id, PlayerEventType::ClimbStarted, transform, body, controller);
			}
		}
		else if (!controller.enableClimbing || !body.isOnClimbable)
		{
			if (body.isClimbing)
			{
				body.isClimbing = false;
				EmitPlayerEvent(id, PlayerEventType::ClimbEnded, transform, body, controller);
			}
		}

		if (body.isClimbing)
		{
			const F32 climbPx = controller.climbSpeed * unitPx * Math::Max(0.0f, mods.speedMultiplier);
			if (!mods.overrideHorizontalControl) { body.velocity.x = moveX * (climbPx * 0.65f); }
			if (!mods.overrideVerticalControl)   { body.velocity.y = moveY * climbPx; }

			if (controller.enableJump && jumpPressed && inputUnlocked)
			{
				body.isClimbing = false;
				EmitPlayerEvent(id, PlayerEventType::ClimbEnded, transform, body, controller);
				body.velocity.y = -controller.ComputeJumpSpeedPx(unitPx, 0.85f);
				controller.jumpBufferTimer = 0.0f;
				controller.coyoteTimer = 0.0f;
				controller.jumpsRemaining = Math::Max(0, totalMaxJumps - 1);
				EmitPlayerEvent(id, PlayerEventType::Jumped, transform, body, controller, 0);
			}
			controller.wasClimbing = body.isClimbing;
			if (controller.customPostUpdate) { controller.customPostUpdate(id, controller, body, dt, controller.customUserData); }
			continue;
		}
		else if (controller.wasClimbing)
		{
			controller.wasClimbing = false;
			EmitPlayerEvent(id, PlayerEventType::ClimbEnded, transform, body, controller);
		}

		// ---- Crouching & Safe Uncrouch Headroom Check ----
		{
			const bool wantsCrouch = controller.enableCrouch && body.isGrounded && crouchHeld && !controller.isDashing && inputUnlocked;
			bool nextCrouch = wantsCrouch;

			if (controller.isCrouching && !wantsCrouch && controller.colliderBaselineCaptured && Registry::HasComponent<ColliderAABB>(id))
			{
				const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
				const Vector2 fullHalfPx = controller.baseColliderHalfExtents * Math::Abs(transform.scale) * unitPx;
				const Vector2 fullOffPx = controller.baseColliderOffset * transform.scale * unitPx;
				const F32 standTopY = transform.position.y + fullOffPx.y - fullHalfPx.y;
				const F32 crouchTopY = transform.position.y + col.offset.y * transform.scale.y * unitPx - col.halfExtents.y * std::abs(transform.scale.y) * unitPx;
				const F32 headroomH = crouchTopY - standTopY;

				if (headroomH > 0.5f)
				{
					const Vector2 headCenter{ transform.position.x + fullOffPx.x, standTopY + headroomH * 0.5f };
					const Vector2 headHalf{ Math::Max(1.0f, fullHalfPx.x - 1.0f), Math::Max(0.5f, headroomH * 0.5f - 0.5f) };
					if (HasSolidOverlap(Physics::OverlapAABB(headCenter, headHalf, QueryMask::AllSolid, col.mask, id)))
					{
						nextCrouch = true; // Ceiling above — remain crouched until clear
					}
				}
			}

			if (nextCrouch != controller.isCrouching)
			{
				controller.isCrouching = nextCrouch;
				if (controller.colliderBaselineCaptured && Registry::HasComponent<ColliderAABB>(id))
				{
					ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
					if (nextCrouch)
					{
						const F32 scaleY = Math::Clamp(controller.crouchColliderHeightScale, 0.2f, 0.95f);
						const F32 newHalfY = controller.baseColliderHalfExtents.y * scaleY;
						const F32 deltaY = controller.baseColliderHalfExtents.y - newHalfY;
						col.halfExtents.y = newHalfY;
						col.offset.y = controller.baseColliderOffset.y + deltaY;
						EmitPlayerEvent(id, PlayerEventType::CrouchStarted, transform, body, controller);
					}
					else
					{
						col.halfExtents = controller.baseColliderHalfExtents;
						col.offset = controller.baseColliderOffset;
						EmitPlayerEvent(id, PlayerEventType::CrouchEnded, transform, body, controller);
					}
				}
			}
		}

		const F32 baseMaxSpeedPx = controller.maxSpeed * unitPx * Math::Max(0.0f, mods.speedMultiplier);

		// ---- Dashing ----
		if (controller.isDashing)
		{
			controller.dashTimer = Math::Max(0.0f, controller.dashTimer - dt);
			if (controller.dashTimer <= 0.0f)
			{
				controller.isDashing = false;
				const F32 endFactor = Math::Clamp(controller.dashEndVelocityFactor, 0.0f, 1.0f);
				if (!mods.overrideHorizontalControl) { body.velocity.x *= endFactor; }
				if (!mods.overrideVerticalControl)   { body.velocity.y *= endFactor; }
				EmitPlayerEvent(id, PlayerEventType::DashEnded, transform, body, controller);
			}
		}

		if (controller.enableDash && inputUnlocked && dashPressed && !controller.isDashing &&
			controller.dashCooldownTimer <= 0.0f && (body.isGrounded || controller.airDashesRemaining > 0))
		{
			const bool blockedByVertInput = !controller.dashAllowVertical && std::abs(moveY) > 0.5f && std::abs(moveX) < 0.25f;
			if (!blockedByVertInput)
			{
				Vector2 dashDir{ 0.0f, 0.0f };
				if (controller.dashAllowVertical)
				{
					dashDir = { moveX, moveY };
					const F32 len = Math::Length(dashDir);
					if (len > 0.15f) { dashDir /= len; }
					else { dashDir = { controller.facingRight ? 1.0f : -1.0f, 0.0f }; }
				}
				else
				{
					F32 dirX = (moveX > 0.1f) ? 1.0f : ((moveX < -0.1f) ? -1.0f : (controller.facingRight ? 1.0f : -1.0f));
					dashDir = { dirX, 0.0f };
				}

				controller.dashDirection = dashDir;
				controller.isDashing = true;
				controller.isWallSliding = false;
				controller.dashTimer = Math::Max(0.02f, controller.dashDuration);
				controller.dashCooldownTimer = controller.dashTimer + Math::Max(0.0f, controller.dashCooldown);
				controller.inputLockTimer = Math::Max(controller.inputLockTimer, controller.dashTimer);
				if (!body.isGrounded)
				{
					controller.airDashesRemaining = Math::Max(0, controller.airDashesRemaining - 1);
				}

				const F32 dashSpeedPx = baseMaxSpeedPx * Math::Max(0.1f, controller.dashSpeedMultiplier) * Math::Max(0.0f, mods.dashSpeedMultiplier);
				if (!mods.overrideHorizontalControl) { body.velocity.x = dashDir.x * dashSpeedPx; }
				if (!mods.overrideVerticalControl)   { body.velocity.y = dashDir.y * dashSpeedPx; }

				EmitPlayerEvent(id, PlayerEventType::DashStarted, transform, body, controller);
			}
		}

		// ---- One-Way Platform Drop-Through ----
		if (controller.enableDropThrough && body.isGrounded && moveY > 0.5f && jumpPressed && inputUnlocked && !controller.isDashing)
		{
			// Only drop through if actually standing on a OneWay tile or OneWay MovingPlatform; otherwise allow normal crouched jump!
			bool standingOnOneWay = body.onOneWayPlatform;
			if (!standingOnOneWay && Registry::HasComponent<ColliderAABB>(id))
			{
				const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
				const Vector2 colOffPx = col.offset * transform.scale * unitPx;
				const Vector2 colHalfPx = col.halfExtents * Math::Abs(transform.scale) * unitPx;
				const F32 footY = transform.position.y + colOffPx.y + colHalfPx.y + 1.0f;
				const F32 leftX = transform.position.x + colOffPx.x - colHalfPx.x + 1.0f;
				const F32 rightX = transform.position.x + colOffPx.x + colHalfPx.x - 1.0f;
				const I32 ty = (I32)Math::FloorF(footY / unitPx);
				const I32 tx0 = (I32)Math::FloorF(leftX / unitPx);
				const I32 tx1 = (I32)Math::FloorF(rightX / unitPx);
				for (I32 tx = tx0; tx <= tx1; ++tx)
				{
					if (Tilemap::GetTileCollision(tx, ty) == (U32)CollisionType::OneWay)
					{
						standingOnOneWay = true;
						break;
					}
				}
			}

			if (standingOnOneWay)
			{
				body.dropThroughTimer = 0.22f;
				body.isGrounded = false;
				body.standingPlatformId = U32_MAX;
				body.onOneWayPlatform = false;
				body.velocity.y = Math::Max(body.velocity.y, 4.0f * unitPx);
				controller.jumpBufferTimer = 0.0f;
				controller.coyoteTimer = 0.0f;
				EmitPlayerEvent(id, PlayerEventType::DropThrough, transform, body, controller);
				if (controller.customPostUpdate) { controller.customPostUpdate(id, controller, body, dt, controller.customUserData); }
				continue;
			}
		}

		// ---- Horizontal Acceleration & Deceleration ----
		if (!mods.overrideHorizontalControl && !controller.isDashing && inputUnlocked)
		{
			F32 effectiveMaxSpeedPx = baseMaxSpeedPx;
			if (controller.isCrouching) { effectiveMaxSpeedPx *= Math::Clamp(controller.crouchSpeedMultiplier, 0.1f, 1.0f); }
			if (body.isInFluid && controller.enableSwimming) { effectiveMaxSpeedPx *= 0.72f; }

			F32 accelRate = (controller.accelerationTime > 0.001f) ? (effectiveMaxSpeedPx / controller.accelerationTime) : 1e9f;
			F32 decelRate = (controller.decelerationTime > 0.001f) ? (effectiveMaxSpeedPx / controller.decelerationTime) : 1e9f;

			if (!body.isGrounded)
			{
				accelRate *= Math::Max(0.0f, controller.airAccelerationFactor);
				decelRate *= Math::Max(0.0f, controller.airDecelerationFactor);
			}
			if (body.isOnSlippery)
			{
				accelRate *= 0.25f;
				decelRate *= 0.12f;
			}
			else if (body.isInFluid && controller.enableSwimming)
			{
				accelRate *= 0.6f;
				decelRate *= 0.6f;
			}

			if (std::abs(moveX) > 0.05f)
			{
				const F32 targetVx = moveX * effectiveMaxSpeedPx;
				const bool reversing = (body.velocity.x * moveX) < -1.0f;
				const bool overSpeedSameDir = (body.velocity.x * moveX > 0.0f) && (std::abs(body.velocity.x) > std::abs(targetVx));

				F32 step = 0.0f;
				if (reversing)
				{
					step = (accelRate + decelRate * Math::Max(0.0f, controller.turnaroundMultiplier)) * dt;
				}
				else if (overSpeedSameDir)
				{
					step = decelRate * dt;
				}
				else
				{
					step = accelRate * dt;
				}

				const F32 diff = targetVx - body.velocity.x;
				if (std::abs(diff) <= step) { body.velocity.x = targetVx; }
				else { body.velocity.x += (diff > 0.0f ? step : -step); }
			}
			else
			{
				const F32 step = decelRate * dt;
				if (std::abs(body.velocity.x) <= step) { body.velocity.x = 0.0f; }
				else { body.velocity.x -= (body.velocity.x > 0.0f ? step : -step); }
			}
		}

		// ---- Gravity & Wall Slide ----
		controller.isWallSliding = false;
		if (!mods.overrideGravity && !mods.overrideVerticalControl)
		{
			if (controller.isDashing)
			{
				if (controller.dashGravityScale > 0.0f)
				{
					body.velocity.y = Math::Min(body.velocity.y + baseGravityPx * controller.dashGravityScale * dt, terminalVelPx);
				}
			}
			else if (body.isInFluid && controller.enableSwimming)
			{
				body.velocity.y = Math::Min(body.velocity.y + (baseGravityPx * 0.35f) * dt, terminalVelPx * 0.4f);
				if (controller.enableJump && jumpPressed && inputUnlocked)
				{
					body.velocity.y = -controller.ComputeJumpSpeedPx(unitPx, 0.45f);
					EmitPlayerEvent(id, PlayerEventType::Jumped, transform, body, controller, 0);
				}
				else if (moveY < -0.25f && inputUnlocked)
				{
					body.velocity.y = Math::Max(body.velocity.y - (baseGravityPx * 0.65f) * dt, -10.0f * unitPx);
				}
			}
			else
			{
				F32 appliedGravityPx = baseGravityPx;
				if (controller.enableApexHang && !body.isGrounded && std::abs(body.velocity.y) < (controller.apexVelocityThreshold * unitPx))
				{
					appliedGravityPx *= Math::Clamp(controller.apexGravityFactor, 0.1f, 2.0f);
				}
				else if (body.velocity.y > 0.0f)
				{
					appliedGravityPx *= Math::Max(0.1f, controller.descendingGravityFactor);
				}

				body.velocity.y = Math::Min(body.velocity.y + appliedGravityPx * dt, terminalVelPx);

				if (controller.enableWallSlide && !body.isGrounded && body.isAgainstWall && body.velocity.y > 0.0f &&
					body.wallNormalX != 0.0f && (moveX * (-body.wallNormalX) > 0.1f))
				{
					controller.isWallSliding = true;
					const F32 slideMaxPx = controller.wallSlideSpeed * unitPx;
					if (body.velocity.y > slideMaxPx) { body.velocity.y = slideMaxPx; }
				}
			}
		}

		// ---- Jumping (Ground / Coyote / Wall / Multi-Jump) ----
		if (controller.enableJump && !mods.overrideVerticalControl && !(body.isInFluid && controller.enableSwimming))
		{
			const bool wantJump = jumpPressed || (controller.jumpBufferTimer > 0.0f);
			if (wantJump && inputUnlocked)
			{
				if (body.isGrounded || controller.coyoteTimer > 0.0f)
				{
					controller.CancelDash();
					body.velocity.y = -controller.ComputeJumpSpeedPx(unitPx, 1.0f);
					if (body.standingPlatformId != U32_MAX && Registry::IsAlive(body.standingPlatformId) &&
						Registry::HasComponent<MovingPlatform>(body.standingPlatformId))
					{
						const MovingPlatform& plat = Registry::GetComponent<MovingPlatform>(body.standingPlatformId);
						if (plat.inheritVelocityOnJump && plat.jumpVelocityCarryFactor > 0.0f)
						{
							const F32 f = plat.jumpVelocityCarryFactor;
							if (!mods.overrideHorizontalControl) { body.velocity.x += body.platformVelocity.x * f; }
							if (body.platformVelocity.y < 0.0f)  { body.velocity.y += body.platformVelocity.y * f; }
						}
					}
					body.isGrounded = false;
					body.standingPlatformId = U32_MAX;
					body.onOneWayPlatform = false;
					body.platformVelocity = { 0.0f, 0.0f };
					controller.coyoteTimer = 0.0f;
					controller.jumpBufferTimer = 0.0f;
					controller.jumpsRemaining = Math::Max(0, totalMaxJumps - 1);
					EmitPlayerEvent(id, PlayerEventType::Jumped, transform, body, controller, 0);
				}
				else if (controller.enableWallJump && body.isAgainstWall && body.wallNormalX != 0.0f)
				{
					controller.CancelDash();
					controller.isWallSliding = false;
					if (!mods.overrideHorizontalControl)
					{
						body.velocity.x = body.wallNormalX * controller.wallJumpForce.x * unitPx;
					}
					body.velocity.y = -controller.wallJumpForce.y * unitPx;
					controller.facingRight = (body.wallNormalX > 0.0f);
					controller.inputLockTimer = Math::Max(controller.inputLockTimer, controller.wallJumpLockTime);
					controller.coyoteTimer = 0.0f;
					controller.jumpBufferTimer = 0.0f;
					EmitPlayerEvent(id, PlayerEventType::WallJumped, transform, body, controller, 0);
				}
				else if (jumpPressed && controller.jumpsRemaining > 0)
				{
					controller.CancelDash();
					body.velocity.y = -controller.ComputeJumpSpeedPx(unitPx, controller.airJumpHeightMultiplier);
					controller.jumpsRemaining -= 1;
					controller.coyoteTimer = 0.0f;
					controller.jumpBufferTimer = 0.0f;
					const I32 jumpNum = Math::Max(1, totalMaxJumps - controller.jumpsRemaining);
					EmitPlayerEvent(id, PlayerEventType::AirJumped, transform, body, controller, jumpNum);
				}
			}

			if (controller.enableVariableJump && jumpReleased && body.velocity.y < 0.0f && !controller.isDashing)
			{
				body.velocity.y *= Math::Clamp(controller.jumpCutMultiplier, 0.05f, 1.0f);
			}
		}

		// ---- Ceiling Corner Correction (3-Raycast Nudge) ----
		if (!mods.overrideHorizontalControl && !mods.overrideVerticalControl)
		{
			ApplyCornerCorrection(id, controller, transform, body, dt, unitPx);
		}

		// Powers / Gameplay Post-Update Hook
		if (controller.customPostUpdate)
		{
			controller.customPostUpdate(id, controller, body, dt, controller.customUserData);
		}
	}
}

