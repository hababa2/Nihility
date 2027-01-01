#include "Components/Registry.hpp"

#include "Core/Time.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Animation.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"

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

