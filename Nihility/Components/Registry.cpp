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
#include "Rendering/Renderer.hpp"
#include "Rendering/UI.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Platform/Input.hpp"
#include "Platform/Audio.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"

#include "shaders/includes/ShaderTypes.h"

#include "enkiTS/TaskScheduler.h"

#undef max
#undef min

void UpdateSprites()
{
	if (SceneManager::CurrentState() == EngineState::ProjectHub) { return; }

	SparseSet<SpriteComponent>& spriteSet = Registry::GetSet<SpriteComponent>();
	std::span<SpriteComponent> sprites = spriteSet.GetDenseData();

	if (!sprites.empty())
	{
		std::span<const U32> entities = spriteSet.GetDenseEntities();
		const U32 defaultWhiteSlot = Resources::GetDefaultWhiteBindlessIndex();
		const bool isPlaying = (SceneManager::CurrentState() == EngineState::Playing);
		const F32 dt = (F32)Time::DeltaTime();

		Vector2 screenWorldMin{ 0.0f, 0.0f };
		Vector2 screenWorldSize{ (F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight };
		Renderer::GetScreenWorldBounds(screenWorldMin, screenWorldSize);
		const Vector2 camCenter = screenWorldMin + screenWorldSize * 0.5f;

		enki::TaskSet updateTask((U32)sprites.size(), [&](enki::TaskSetPartition range, U32 threadnum)
		{
			const U32 start = static_cast<const volatile U32&>(range.start);
			const U32 end = static_cast<const volatile U32&>(range.end);
			for (U32 i = start; i < end; ++i)
			{
				U32 id = entities[i];

				Transform2D transform = Registry::GetInterpolatedTransform(id);
				if (isPlaying && Registry::HasComponent<PlayerController>(id) && Registry::GetComponent<PlayerController>(id).snapSpriteToPixel)
				{
					transform.position.x = Math::Round(transform.position.x);
					transform.position.y = Math::Round(transform.position.y);
				}
				SpriteComponent& sprite = sprites[i];

				F32 u0 = sprite.uvRect.x;
				F32 v0 = sprite.uvRect.y;
				F32 u1 = sprite.uvRect.z;
				F32 v1 = sprite.uvRect.w;
				if (sprite.flipX) { F32 tmp = u0; u0 = u1; u1 = tmp; }
				if (sprite.flipY) { F32 tmp = v0; v0 = v1; v1 = tmp; }

				SpriteData baseData{};
				baseData.color = sprite.color;
				baseData.shadowMaterial = { 0.0f, 0.0f, 0.0f, 1.0f };
				baseData.uvRect = { u0, v0, u1, v1 };
				baseData.textureIndex = (sprite.textureId == InvalidAssetId) ? defaultWhiteSlot : Resources::GetTextureBindlessIndex(sprite.textureId);
				baseData.normalTextureIndex = (sprite.normalTextureId == InvalidAssetId)
					? Renderer::InvalidBindlessIndex
					: Resources::GetTextureBindlessIndex(sprite.normalTextureId);
				baseData.zIndex = sprite.zIndex;
				baseData.castShadow = 0;

				if (Registry::HasComponent<ShadowCaster>(id))
				{
					const ShadowCaster& sc = Registry::GetComponent<ShadowCaster>(id);
					if (sc.enabled && sc.opacity > 0.001f)
					{
						baseData.castShadow = 1;
						baseData.shadowMaterial = Vector4(sc.absorption, Math::Clamp(sc.opacity, 0.0f, 1.0f));
					}
				}

				const F32 unitPx = Tilemap::UnitSize();
				const Vector2 pixelScale = transform.scale * unitPx;

				auto SubmitAt = [&](const Vector2& pos)
				{
					Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(pos, 0.0f));
					if (transform.rotation != 0.0f)
					{
						model = Matrix4::RotateRadians(model, transform.rotation, Vector3(0.0f, 0.0f, 1.0f));
					}
					model = Matrix4::Scale(model, Vector3(pixelScale, 1.0f));
					baseData.model = model;
					Renderer::SubmitSprite(baseData);
				};

				if (isPlaying && Registry::HasComponent<ParallaxLayer>(id))
				{
					ParallaxLayer& pl = Registry::GetComponent<ParallaxLayer>(id);
					pl.driftOffset += pl.autoScrollSpeed * dt;

					const Vector2 basePos = transform.position +
						camCenter * (Vector2(1.0f) - pl.scrollFactor) +
						pl.driftOffset;

					const F32 tileW = std::abs(pixelScale.x);
					const F32 tileH = std::abs(pixelScale.y);
					const bool doRepX = pl.repeatX && tileW > 1.0f;
					const bool doRepY = pl.repeatY && tileH > 1.0f;

					if (doRepX || doRepY)
					{
						I32 minIx = 0, maxIx = 0;
						I32 minIy = 0, maxIy = 0;
						if (doRepX)
						{
							minIx = (I32)std::floor((screenWorldMin.x - basePos.x) / tileW) - 1;
							maxIx = (I32)std::ceil((screenWorldMin.x + screenWorldSize.x - basePos.x) / tileW) + 1;
							if (maxIx - minIx > 16) { maxIx = minIx + 16; }
						}
						if (doRepY)
						{
							minIy = (I32)std::floor((screenWorldMin.y - basePos.y) / tileH) - 1;
							maxIy = (I32)std::ceil((screenWorldMin.y + screenWorldSize.y - basePos.y) / tileH) + 1;
							if (maxIy - minIy > 16) { maxIy = minIy + 16; }
						}
						for (I32 iy = minIy; iy <= maxIy; ++iy)
						{
							for (I32 ix = minIx; ix <= maxIx; ++ix)
							{
								SubmitAt(basePos + Vector2(ix * tileW, iy * tileH));
							}
						}
					}
					else
					{
						SubmitAt(basePos);
					}
				}
				else
				{
					SubmitAt(transform.position);
				}
			}
		});

		Nihility::scheduler.AddTaskSetToPipe(&updateTask);
		Nihility::scheduler.WaitforTask(&updateTask);
	}

	// Submit custom LightOccluder entities (shadow-only pass, never drawn to visible albedo)
	ComponentView<LightOccluder> occView = Registry::View<LightOccluder>();
	if (occView.Size() > 0)
	{
		const F32 unitPx = Tilemap::UnitSize();
		for (U32 i = 0; i < occView.Size(); ++i)
		{
			const U32 id = occView.GetEntity(i);
			const LightOccluder& occ = Registry::GetComponent<LightOccluder>(id);
			if (!occ.enabled || occ.opacity <= 0.001f) { continue; }

			const Transform2D transform = Registry::GetInterpolatedTransform(id);
			const Vector2 scaledOff = occ.offset * transform.scale * unitPx;
			Vector2 worldPos = transform.position;
			if (transform.rotation != 0.0f)
			{
				const F32 c = std::cos(transform.rotation);
				const F32 s = std::sin(transform.rotation);
				worldPos.x += scaledOff.x * c - scaledOff.y * s;
				worldPos.y += scaledOff.x * s + scaledOff.y * c;
			}
			else
			{
				worldPos += scaledOff;
			}

			const Vector2 fullSize = Vector2(
				Math::Max(1.0f, Math::Abs(occ.halfExtents.x * 2.0f * transform.scale.x * unitPx)),
				Math::Max(1.0f, Math::Abs(occ.halfExtents.y * 2.0f * transform.scale.y * unitPx))
			);

			Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(worldPos, 0.0f));
			if (transform.rotation != 0.0f)
			{
				model = Matrix4::RotateRadians(model, transform.rotation, Vector3(0.0f, 0.0f, 1.0f));
			}
			model = Matrix4::Scale(model, Vector3(fullSize, 1.0f));

			SpriteData occData{};
			occData.model = model;
			occData.color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
			occData.shadowMaterial = Vector4(occ.absorption, Math::Clamp(occ.opacity, 0.0f, 1.0f));
			occData.uvRect = Vector4(0.0f, 0.0f, 1.0f, 1.0f);
			occData.textureIndex = 0u;
			occData.normalTextureIndex = Renderer::InvalidBindlessIndex;
			occData.zIndex = 0u;
			occData.castShadow = (occ.shape == LightOccluderShape::Circle) ? 3u : 2u;

			Renderer::SubmitShadowSprite(occData);
		}
	}
}

namespace
{
	void EmitPlayerEvent(U32 id, PlayerEventType type, const Transform2D& trans, const Rigidbody2D& body, const PlayerController& pc, I32 jumpIndex = 0)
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

	bool HasSolidOverlap(const Vector<OverlapResult>& overlaps)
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

	void ApplyCornerCorrection(U32 id, const PlayerController& controller, Transform2D& transform, const Rigidbody2D& body, F32 dt, F32 unitPx)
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

void UpdateCameras()
{
	const EngineState state = SceneManager::CurrentState();
	if (state != EngineState::Playing && state != EngineState::Paused) { return; }

	ComponentView<Camera> camView = Registry::View<Camera>();
	const F32 dt = (F32)Time::DeltaTime();
	const F32 unscaledDt = (F32)Time::UnscaledDeltaTime();

	for (U32 i = 0; i < camView.Size(); ++i)
	{
		U32 id = camView.GetEntity(i);
		auto [camera] = camView.Get(id);
		Transform2D& camTrans = Registry::GetTransform(id);

		const F32 unitPx = Math::Max(1.0f, Tilemap::UnitSize());
		camera.orthoHeight = Math::Clamp(camera.orthoHeight, 1.0f, 200.0f);
		camera.targetZoom = Math::Clamp(camera.targetZoom, 0.1f, 8.0f);

		const F32 baseScale = static_cast<F32>(Renderer::TargetRenderHeight) / (camera.orthoHeight * unitPx);

		if (state == EngineState::Paused)
		{
			camera.zoom = camera.targetZoom;
			const F32 effZoom = Math::Max(0.05f, baseScale * camera.zoom);
			camTrans.scale = { effZoom, effZoom };
			continue;
		}

		const F32 zt = 1.0f - std::exp(-Math::Max(0.1f, camera.zoomSmoothSpeed) * dt);
		camera.zoom = Math::Clamp(Math::Mix(camera.zoom, camera.targetZoom, zt), 0.1f, 8.0f);
		const F32 effectiveZoom = Math::Max(0.05f, baseScale * camera.zoom);
		camTrans.scale = { effectiveZoom, effectiveZoom };

		CameraTarget* followerPtr = nullptr;
		U32 targetId = U32_MAX;

		if (Registry::HasComponent<CameraTarget>(id))
		{
			CameraTarget& camFollower = Registry::GetComponent<CameraTarget>(id);
			if (camFollower.targetEntity != U32_MAX && Registry::IsAlive(camFollower.targetEntity))
			{
				followerPtr = &camFollower;
				targetId = camFollower.targetEntity;
			}
		}

		if (!followerPtr)
		{
			ComponentView<CameraTarget> targetView = Registry::View<CameraTarget>();
			for (U32 ti = 0; ti < targetView.Size(); ++ti)
			{
				const U32 candId = targetView.GetEntity(ti);
				if (candId == id || !Registry::IsAlive(candId) || Registry::HasComponent<Camera>(candId)) { continue; }
				followerPtr = &Registry::GetComponent<CameraTarget>(candId);
				targetId = candId;
				break;
			}
		}

		if (followerPtr && targetId != U32_MAX && Registry::IsAlive(targetId))
		{
			CameraTarget& follower = *followerPtr;
			Transform2D targetTrans = Registry::GetInterpolatedTransform(targetId);

			Vector2 desiredLookahead{ 0.0f, 0.0f };
			if (follower.enableLookahead)
			{
				Vector2 dir{ 0.0f, 0.0f };
				if (Registry::HasComponent<Rigidbody2D>(targetId))
				{
					const Vector2& vel = Registry::GetComponent<Rigidbody2D>(targetId).velocity;
					if (std::abs(vel.x) > 15.0f) { dir.x = (vel.x > 0.0f) ? 1.0f : -1.0f; }
					if (std::abs(vel.y) > 40.0f) { dir.y = Math::Clamp(vel.y / 300.0f, -1.0f, 1.0f); }
				}
				if (dir.x == 0.0f && Registry::HasComponent<SpriteAnimator>(targetId))
				{
					dir.x = Registry::GetComponent<SpriteAnimator>(targetId).facingRight ? 1.0f : -1.0f;
				}
				desiredLookahead = dir * follower.lookaheadDistance;
			}
			const F32 lt = 1.0f - std::exp(-Math::Max(0.1f, follower.lookaheadSmoothSpeed) * dt);
			follower.currentLookahead = Math::Mix(follower.currentLookahead, desiredLookahead, lt);

			const Vector2 desiredPos = targetTrans.position + follower.offset + follower.currentLookahead;
			Vector2 goalPos = camTrans.position;

			const Vector2 delta = desiredPos - camTrans.position;
			if (std::abs(delta.x) > follower.deadzone.x)
			{
				goalPos.x = desiredPos.x - ((delta.x > 0.0f) ? follower.deadzone.x : -follower.deadzone.x);
			}
			if (std::abs(delta.y) > follower.deadzone.y)
			{
				goalPos.y = desiredPos.y - ((delta.y > 0.0f) ? follower.deadzone.y : -follower.deadzone.y);
			}

			const F32 ft = 1.0f - std::exp(-Math::Max(0.1f, follower.smoothSpeed) * dt);
			camTrans.position = Math::Mix(camTrans.position, goalPos, ft);
		}

		if (camera.clampToBounds)
		{
			const F32 safeZoom = Math::Max(0.05f, effectiveZoom);
			const Vector2 halfView = Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / safeZoom);
			const Vector2 span = camera.boundsMax - camera.boundsMin;

			if (span.x <= halfView.x * 2.0f)
			{
				camTrans.position.x = (camera.boundsMin.x + camera.boundsMax.x) * 0.5f;
			}
			else
			{
				camTrans.position.x = Math::Clamp(camTrans.position.x, camera.boundsMin.x + halfView.x, camera.boundsMax.x - halfView.x);
			}

			if (span.y <= halfView.y * 2.0f)
			{
				camTrans.position.y = (camera.boundsMin.y + camera.boundsMax.y) * 0.5f;
			}
			else
			{
				camTrans.position.y = Math::Clamp(camTrans.position.y, camera.boundsMin.y + halfView.y, camera.boundsMax.y - halfView.y);
			}
		}

		if (camera.shakeTrauma > 0.0f)
		{
			camera.shakeTime += unscaledDt * camera.shakeFrequency;
			const F32 shake = camera.shakeTrauma * camera.shakeTrauma;
			const F32 t = camera.shakeTime;
			const F32 ox = Noise::Simplex(t, 101u);
			const F32 oy = Noise::Simplex(t, 202u);
			const F32 oa = Noise::Simplex(t, 303u);

			camera.currentShakeOffset = Vector2(ox, oy) * (camera.maxShakeOffset * shake);
			camera.currentShakeAngle = oa * Math::DegreesToRadians(camera.maxShakeAngleDeg) * shake;
			camera.shakeTrauma = Math::Max(0.0f, camera.shakeTrauma - camera.shakeDecay * unscaledDt);
		}
		else
		{
			camera.currentShakeOffset = { 0.0f, 0.0f };
			camera.currentShakeAngle = 0.0f;
		}

		if (Renderer::ActiveCamera().Id() == id)
		{
			Audio::SetListener({ camTrans.position, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f });
		}
	}
}

void UpdateAudioEmitters()
{
	const EngineState engState = SceneManager::CurrentState();
	ComponentView<AudioEmitter> view = Registry::View<AudioEmitter>();

	if (engState != EngineState::Playing)
	{
		if (engState == EngineState::Editor || engState == EngineState::ProjectHub)
		{
			for (U32 i = 0; i < view.Size(); ++i)
			{
				const U32 id = view.GetEntity(i);
				AudioEmitter& emitter = Registry::GetComponent<AudioEmitter>(id);
				if (emitter.handle != U32_MAX)
				{
					Audio::Stop(emitter.handle, 0.02f);
					emitter.handle = U32_MAX;
				}
				emitter.started = false;
			}
		}
		return;
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		const U32 id = view.GetEntity(i);
		AudioEmitter& emitter = Registry::GetComponent<AudioEmitter>(id);
		const Transform2D transform = Registry::GetInterpolatedTransform(id);

		if (emitter.playOnStart && !emitter.started && emitter.clipId != InvalidAssetId)
		{
			emitter.started = true;
			std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(emitter.clipId);
			if (clip)
			{
				AudioClipConfig cfg{};
				cfg.channel = emitter.channelName.Empty() ? Audio::SFXChannel() : Audio::GetChannel(emitter.channelName);
				cfg.volume = emitter.volume;
				cfg.pitch = emitter.pitch;
				cfg.pitchVariance = emitter.pitchVariance;
				cfg.loop = emitter.loop;
				cfg.is3D = emitter.spatial;
				cfg.minDistance = emitter.minDistance;
				cfg.maxDistance = emitter.maxDistance;
				cfg.rolloff = emitter.rolloff;
				emitter.handle = Audio::Play(clip, cfg);
				emitter.prevPosition = transform.position;
			}
		}

		if (emitter.handle != U32_MAX)
		{
			if (!Audio::IsPlaying(emitter.handle))
			{
				emitter.handle = U32_MAX;
			}
			else if (emitter.spatial)
			{
				Audio::SetClipPosition(emitter.handle, { transform.position, 0.0f }, { transform.position - emitter.prevPosition, 0.0f });
			}
		}

		emitter.prevPosition = transform.position;
	}
}

Transform2D& Entity::Transform()
{
	return Registry::GetTransform(id);
}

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

namespace
{
	void ExecuteWaves(const Vector<ComponentExecutionWave>& waves)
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

namespace
{
	Vector2 RotateVec2(const Vector2& v, F32 radians)
	{
		if (std::abs(radians) < 1e-6f) { return v; }
		const F32 c = std::cos(radians);
		const F32 s = std::sin(radians);
		return { v.x * c - v.y * s, v.x * s + v.y * c };
	}

	Transform2D ComposeWorldTransform(const Transform2D& parentWorld, const Transform2D& local)
	{
		Transform2D world{};
		world.position = parentWorld.position + RotateVec2(local.position, parentWorld.rotation);
		world.scale = local.scale; // 2D sprite pixel dimensions stay independent of parent quad size
		world.rotation = parentWorld.rotation + local.rotation;
		return world;
	}

	Transform2D InterpolateLocalTransform(const Transform2D& prev, const Transform2D& curr, F32 alpha)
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