#include "DebugDraw.hpp"

#include "Rendering/Renderer.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Scene.hpp"
#include "Components/Registry.hpp"
#include "Components/Components.hpp"
#include "Physics/Physics.hpp"
#include "Physics/Tilemap.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"

Vector<DebugDraw::DebugQuad> DebugDraw::quads{};
std::mutex DebugDraw::quadsMutex{};
bool DebugDraw::enabled = true;
bool DebugDraw::showColliders = false;
bool DebugDraw::showVelocities = false;
bool DebugDraw::showCameraBounds = false;

void DebugDraw::SetEnabled(bool value) { enabled = value; }
bool DebugDraw::IsEnabled() { return enabled; }

void DebugDraw::SetShowColliders(bool show) { showColliders = show; }
bool DebugDraw::ShowColliders() { return showColliders; }

void DebugDraw::SetShowVelocities(bool show) { showVelocities = show; }
bool DebugDraw::ShowVelocities() { return showVelocities; }

void DebugDraw::SetShowCameraBounds(bool show) { showCameraBounds = show; }
bool DebugDraw::ShowCameraBounds() { return showCameraBounds; }

void DebugDraw::PushQuad(const Vector2& center, const Vector2& size, F32 rotation, const Color& color, F32 duration)
{
	if (!enabled) { return; }
	std::lock_guard<std::mutex> lock(quadsMutex);
	if (quads.Size() >= 16384u) { return; }
	quads.Push({ center, size, rotation, color, Math::Max(0.0f, duration), duration <= 0.0f });
}

void DebugDraw::Line(const Vector2& a, const Vector2& b, const Color& color, F32 thickness, F32 duration)
{
	if (!enabled) { return; }
	const Vector2 d = b - a;
	const F32 len = Math::Length(d);
	if (len <= 0.0001f) { return; }
	const Vector2 mid = (a + b) * 0.5f;
	const F32 angle = std::atan2(d.y, d.x);
	PushQuad(mid, { len, Math::Max(0.5f, thickness) }, angle, color, duration);
}

void DebugDraw::Arrow(const Vector2& from, const Vector2& to, const Color& color, F32 headSize, F32 thickness, F32 duration)
{
	if (!enabled) { return; }
	const Vector2 d = to - from;
	const F32 len = Math::Length(d);
	if (len <= 0.0001f) { return; }

	Line(from, to, color, thickness, duration);

	const Vector2 dir = d / len;
	const Vector2 perp{ -dir.y, dir.x };
	const F32 hs = Math::Min(headSize, len * 0.45f);
	const Vector2 base = to - dir * hs;
	Line(to, base + perp * (hs * 0.55f), color, thickness, duration);
	Line(to, base - perp * (hs * 0.55f), color, thickness, duration);
}

void DebugDraw::Rect(const Vector2& center, const Vector2& halfExtents, const Color& color, F32 thickness, F32 duration)
{
	if (!enabled) { return; }
	const F32 t = Math::Max(0.5f, thickness);
	const F32 w = halfExtents.x * 2.0f + t;
	const F32 h = halfExtents.y * 2.0f + t;
	PushQuad({ center.x, center.y - halfExtents.y }, { w, t }, 0.0f, color, duration);
	PushQuad({ center.x, center.y + halfExtents.y }, { w, t }, 0.0f, color, duration);
	PushQuad({ center.x - halfExtents.x, center.y }, { t, h }, 0.0f, color, duration);
	PushQuad({ center.x + halfExtents.x, center.y }, { t, h }, 0.0f, color, duration);
}

void DebugDraw::FilledRect(const Vector2& center, const Vector2& halfExtents, const Color& color, F32 duration)
{
	if (!enabled) { return; }
	PushQuad(center, halfExtents * 2.0f, 0.0f, color, duration);
}

void DebugDraw::Box(const Vector2& minPt, const Vector2& maxPt, const Color& color, F32 thickness, F32 duration)
{
	const Vector2 center = (minPt + maxPt) * 0.5f;
	const Vector2 half = Math::Abs(maxPt - minPt) * 0.5f;
	Rect(center, half, color, thickness, duration);
}

void DebugDraw::Circle(const Vector2& center, F32 radius, const Color& color, U32 segments, F32 thickness, F32 duration)
{
	if (!enabled || radius <= 0.001f) { return; }
	const U32 segs = Math::Clamp(segments, 6u, 64u);
	constexpr F32 TwoPi = 6.28318530718f;
	const F32 step = TwoPi / static_cast<F32>(segs);

	Vector2 prev{ center.x + radius, center.y };
	for (U32 i = 1; i <= segs; ++i)
	{
		const F32 a = step * static_cast<F32>(i);
		Vector2 next{ center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
		Line(prev, next, color, thickness, duration);
		prev = next;
	}
}

void DebugDraw::Point(const Vector2& pos, const Color& color, F32 size, F32 duration)
{
	if (!enabled) { return; }
	const F32 h = Math::Max(1.0f, size * 0.5f);
	const F32 t = Math::Max(1.0f, size * 0.25f);
	PushQuad(pos, { h * 2.0f, t }, 0.0f, color, duration);
	PushQuad(pos, { t, h * 2.0f }, 0.0f, color, duration);
}

void DebugDraw::Polygon(std::span<const Vector2> points, const Color& color, bool closed, F32 thickness, F32 duration)
{
	if (!enabled || points.size() < 2) { return; }
	for (U64 i = 0; i + 1 < points.size(); ++i)
	{
		Line(points[i], points[i + 1], color, thickness, duration);
	}
	if (closed && points.size() >= 3)
	{
		Line(points.back(), points.front(), color, thickness, duration);
	}
}

void DebugDraw::Raycast(
	const Vector2& origin,
	const Vector2& direction,
	F32 maxDistance,
	bool hit,
	const Vector2& hitPoint,
	const Vector2& hitNormal,
	F32 duration)
{
	if (!enabled) { return; }
	const F32 len = Math::Length(direction);
	if (len <= 0.0001f) { return; }
	const Vector2 normDir = direction / len;

	if (hit)
	{
		Line(origin, hitPoint, { 0.96f, 0.28f, 0.28f, 1.0f }, 1.5f, duration);
		Point(hitPoint, { 1.0f, 0.88f, 0.20f, 1.0f }, 6.0f, duration);
		if (Math::Length(hitNormal) > 0.01f)
		{
			Arrow(hitPoint, hitPoint + hitNormal * 12.0f, { 0.25f, 0.85f, 1.0f, 1.0f }, 4.5f, 1.25f, duration);
		}
	}
	else
	{
		Line(origin, origin + normDir * maxDistance, { 0.25f, 0.92f, 0.45f, 0.85f }, 1.25f, duration);
	}
}

void DebugDraw::Clear()
{
	std::lock_guard<std::mutex> lock(quadsMutex);
	quads.Clear();
}

void DebugDraw::BeginStepFrame()
{
	std::lock_guard<std::mutex> lock(quadsMutex);
	quads.RemoveAll([](const DebugQuad& q) { return q.oneFrame; });
}

void DebugDraw::SubmitBuiltInOverlays()
{
	const EngineState state = SceneManager::CurrentState();
	if (state == EngineState::ProjectHub) { return; }

	const F32 unitPx = Tilemap::UnitSize();

	if (showColliders)
	{
		ComponentView<ColliderAABB> cols = Registry::View<ColliderAABB>();
		for (U32 i = 0; i < cols.Size(); ++i)
		{
			const U32 id = cols.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			const Vector2 c = t.position + col.offset * t.scale * unitPx;
			const Vector2 h = col.halfExtents * Math::Abs(t.scale) * unitPx;
			const Color color = col.isTrigger
				? Color{ 0.98f, 0.72f, 0.20f, 0.92f }
				: (col.isStatic ? Color{ 0.35f, 0.75f, 0.98f, 0.85f } : Color{ 0.25f, 0.95f, 0.45f, 0.92f });
			Rect(c, h, color, 1.5f, 0.0f);
		}

		ComponentView<ColliderCircle> circles = Registry::View<ColliderCircle>();
		for (U32 i = 0; i < circles.Size(); ++i)
		{
			const U32 id = circles.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const ColliderCircle& col = Registry::GetComponent<ColliderCircle>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			const Vector2 c = t.position + col.offset * t.scale * unitPx;
			const F32 scaleMax = Math::Max(Math::Abs(t.scale.x), Math::Abs(t.scale.y));
			const F32 r = Math::Max(0.5f, col.radius * scaleMax * unitPx);
			const Color color = col.isTrigger
				? Color{ 0.98f, 0.72f, 0.20f, 0.92f }
				: (col.isStatic ? Color{ 0.35f, 0.75f, 0.98f, 0.85f } : Color{ 0.25f, 0.95f, 0.45f, 0.92f });
			Circle(c, r, color, 24, 1.5f, 0.0f);
		}

		ComponentView<ColliderCapsule> capsules = Registry::View<ColliderCapsule>();
		for (U32 i = 0; i < capsules.Size(); ++i)
		{
			const U32 id = capsules.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const ColliderCapsule& col = Registry::GetComponent<ColliderCapsule>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			const Vector2 c = t.position + col.offset * t.scale * unitPx;
			const Color color = col.isTrigger
				? Color{ 0.98f, 0.72f, 0.20f, 0.92f }
				: (col.isStatic ? Color{ 0.35f, 0.75f, 0.98f, 0.85f } : Color{ 0.25f, 0.95f, 0.45f, 0.92f });

			constexpr U32 ArcSegs = 12;
			constexpr F32 Pi = 3.14159265f;
			if (col.direction == CapsuleDirection::Horizontal)
			{
				const F32 r = Math::Max(0.5f, col.radius * Math::Abs(t.scale.y) * unitPx);
				const F32 totalHalfW = Math::Max(r, (col.height * 0.5f) * Math::Abs(t.scale.x) * unitPx);
				const F32 segHalf = Math::Max(0.0f, totalHalfW - r);
				if (segHalf <= 0.01f)
				{
					Circle(c, r, color, 24, 1.5f, 0.0f);
				}
				else
				{
					const Vector2 pL{ c.x - segHalf, c.y };
					const Vector2 pR{ c.x + segHalf, c.y };
					Line({ pL.x, c.y - r }, { pR.x, c.y - r }, color, 1.5f, 0.0f);
					Line({ pL.x, c.y + r }, { pR.x, c.y + r }, color, 1.5f, 0.0f);
					for (U32 s = 0; s < ArcSegs; ++s)
					{
						const F32 a0 = (Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
						const F32 a1 = (Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
						Line(
							{ pL.x + std::cos(a0) * r, pL.y + std::sin(a0) * r },
							{ pL.x + std::cos(a1) * r, pL.y + std::sin(a1) * r },
							color, 1.5f, 0.0f
						);
						const F32 b0 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
						const F32 b1 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
						Line(
							{ pR.x + std::cos(b0) * r, pR.y + std::sin(b0) * r },
							{ pR.x + std::cos(b1) * r, pR.y + std::sin(b1) * r },
							color, 1.5f, 0.0f
						);
					}
				}
			}
			else
			{
				const F32 r = Math::Max(0.5f, col.radius * Math::Abs(t.scale.x) * unitPx);
				const F32 totalHalfH = Math::Max(r, (col.height * 0.5f) * Math::Abs(t.scale.y) * unitPx);
				const F32 segHalf = Math::Max(0.0f, totalHalfH - r);
				if (segHalf <= 0.01f)
				{
					Circle(c, r, color, 24, 1.5f, 0.0f);
				}
				else
				{
					const Vector2 pTop{ c.x, c.y - segHalf };
					const Vector2 pBot{ c.x, c.y + segHalf };
					Line({ c.x - r, pTop.y }, { c.x - r, pBot.y }, color, 1.5f, 0.0f);
					Line({ c.x + r, pTop.y }, { c.x + r, pBot.y }, color, 1.5f, 0.0f);
					for (U32 s = 0; s < ArcSegs; ++s)
					{
						const F32 a0 = Pi + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
						const F32 a1 = Pi + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
						Line(
							{ pTop.x + std::cos(a0) * r, pTop.y + std::sin(a0) * r },
							{ pTop.x + std::cos(a1) * r, pTop.y + std::sin(a1) * r },
							color, 1.5f, 0.0f
						);
						const F32 b0 = (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
						const F32 b1 = (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
						Line(
							{ pBot.x + std::cos(b0) * r, pBot.y + std::sin(b0) * r },
							{ pBot.x + std::cos(b1) * r, pBot.y + std::sin(b1) * r },
							color, 1.5f, 0.0f
						);
					}
				}
			}
		}

		ComponentView<Hitbox> hitboxes = Registry::View<Hitbox>();
		for (U32 i = 0; i < hitboxes.Size(); ++i)
		{
			const U32 id = hitboxes.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const Hitbox& hb = Registry::GetComponent<Hitbox>(id);
			if (!hb.isActive) { continue; }
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			Rect(t.position + hb.offset * t.scale * unitPx, hb.halfExtents * Math::Abs(t.scale) * unitPx, { 0.98f, 0.24f, 0.24f, 0.95f }, 1.5f, 0.0f);
		}

		ComponentView<Hurtbox> hurtboxes = Registry::View<Hurtbox>();
		for (U32 i = 0; i < hurtboxes.Size(); ++i)
		{
			const U32 id = hurtboxes.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const Hurtbox& hb = Registry::GetComponent<Hurtbox>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			Rect(t.position + hb.offset * t.scale * unitPx, hb.halfExtents * Math::Abs(t.scale) * unitPx, { 0.22f, 0.88f, 0.96f, 0.90f }, 1.25f, 0.0f);
		}

		ComponentView<ScenePortal> portals = Registry::View<ScenePortal>();
		for (U32 i = 0; i < portals.Size(); ++i)
		{
			const U32 id = portals.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const ScenePortal& p = Registry::GetComponent<ScenePortal>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			Rect(t.position + p.offset * t.scale * unitPx, p.halfExtents * Math::Abs(t.scale) * unitPx, { 0.88f, 0.36f, 0.98f, 0.92f }, 1.5f, 0.0f);
		}

		ComponentView<MovingPlatform> platforms = Registry::View<MovingPlatform>();
		for (U32 i = 0; i < platforms.Size(); ++i)
		{
			const U32 id = platforms.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const MovingPlatform& plat = Registry::GetComponent<MovingPlatform>(id);
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			const Vector2 startPos = plat.initialized ? plat.originPosition : t.position;
			const Vector2 endPos = startPos + plat.moveOffset * unitPx;
			const Color pathCol = plat.oneWay
				? Color{ 0.98f, 0.78f, 0.24f, 0.90f }
				: Color{ 0.25f, 0.92f, 0.92f, 0.90f };
			Arrow(startPos, endPos, pathCol, 1.5f, 6.0f, 0.0f);
			Circle(startPos, 3.0f, pathCol, 12, 1.5f, 0.0f);
			Circle(endPos, 3.0f, pathCol, 12, 1.5f, 0.0f);
		}
	}

	if (showColliders)
	{
		ComponentView<LightOccluder> occluders = Registry::View<LightOccluder>();
		for (U32 i = 0; i < occluders.Size(); ++i)
		{
			const U32 id = occluders.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const LightOccluder& occ = Registry::GetComponent<LightOccluder>(id);
			if (!occ.enabled) { continue; }

			const Transform2D t = Registry::GetInterpolatedTransform(id);
			const Vector2 center = t.position + occ.offset * t.scale * unitPx;
			const Vector2 half = occ.halfExtents * Math::Abs(t.scale) * unitPx;
			const Color col = (occ.opacity < 0.99f)
				? Color{ 0.45f, 0.85f, 1.0f, 0.85f }
				: Color{ 0.95f, 0.42f, 0.85f, 0.90f };

			if (occ.shape == LightOccluderShape::Circle)
			{
				Circle(center, Math::Max(half.x, half.y), col, 20, 1.5f, 0.0f);
			}
			else
			{
				Rect(center, half, col, 1.5f, 0.0f);
			}
		}

		ComponentView<SpotLight> spots = Registry::View<SpotLight>();
		for (U32 i = 0; i < spots.Size(); ++i)
		{
			const U32 id = spots.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const SpotLight& sl = Registry::GetComponent<SpotLight>(id);
			if (!sl.enabled) { continue; }

			const Transform2D t = Registry::GetInterpolatedTransform(id);
			constexpr F32 DegToRad = 3.14159265f / 180.0f;
			const F32 baseRad = t.rotation + sl.directionAngle * DegToRad;
			const F32 outerRad = Math::Clamp(sl.outerAngle, 2.0f, 90.0f) * DegToRad;
			const Color col{ 1.0f, 0.86f, 0.35f, 0.85f };
			const Vector2 leftEnd = t.position + Vector2(std::cos(baseRad - outerRad), std::sin(baseRad - outerRad)) * sl.radius;
			const Vector2 rightEnd = t.position + Vector2(std::cos(baseRad + outerRad), std::sin(baseRad + outerRad)) * sl.radius;
			const Vector2 midEnd = t.position + Vector2(std::cos(baseRad), std::sin(baseRad)) * (sl.radius * 0.65f);
			Line(t.position, leftEnd, col, 1.25f, 0.0f);
			Line(t.position, rightEnd, col, 1.25f, 0.0f);
			Arrow(t.position, midEnd, col, 6.0f, 1.25f, 0.0f);
		}
	}

	if (showVelocities)
	{
		ComponentView<Rigidbody2D> bodies = Registry::View<Rigidbody2D>();
		for (U32 i = 0; i < bodies.Size(); ++i)
		{
			const U32 id = bodies.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const Rigidbody2D& rb = Registry::GetComponent<Rigidbody2D>(id);
			if (Math::Length(rb.velocity) < 1.0f) { continue; }
			const Transform2D t = Registry::GetInterpolatedTransform(id);
			Arrow(t.position, t.position + rb.velocity * 0.15f, { 1.0f, 0.88f, 0.18f, 0.95f }, 6.0f, 1.5f, 0.0f);
		}
	}

	if (showCameraBounds)
	{
		ComponentView<Camera> cams = Registry::View<Camera>();
		for (U32 i = 0; i < cams.Size(); ++i)
		{
			const U32 id = cams.GetEntity(i);
			if (!Registry::IsAlive(id) || Registry::HasComponent<NoSerialization>(id)) { continue; }
			const Camera& cam = Registry::GetComponent<Camera>(id);
			if (cam.clampToBounds)
			{
				Box(cam.boundsMin, cam.boundsMax, { 0.95f, 0.52f, 0.16f, 0.85f }, 2.0f, 0.0f);
			}
			if (Registry::HasComponent<CameraTarget>(id))
			{
				const CameraTarget& ct = Registry::GetComponent<CameraTarget>(id);
				if (ct.deadzone.x > 0.1f || ct.deadzone.y > 0.1f)
				{
					const Transform2D t = Registry::GetInterpolatedTransform(id);
					Rect(t.position, ct.deadzone, { 0.95f, 0.82f, 0.25f, 0.75f }, 1.25f, 0.0f);
				}
			}
		}
	}
}

void DebugDraw::FlushAndSubmit(F32 dt, bool advanceTimers)
{
	if (!enabled)
	{
		if (advanceTimers) { Clear(); }
		return;
	}

	const U64 overlayStartIndex = [&]() {
		std::lock_guard<std::mutex> lock(quadsMutex);
		return quads.Size();
	}();

	SubmitBuiltInOverlays();

	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();

	std::lock_guard<std::mutex> lock(quadsMutex);
	for (const DebugQuad& q : quads)
	{
		Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(q.center, 0.0f));
		if (q.rotation != 0.0f)
		{
			model = Matrix4::RotateRadians(model, q.rotation, Vector3(0.0f, 0.0f, 1.0f));
		}
		model = Matrix4::Scale(model, Vector3(q.size, 1.0f));

		SpriteData data{};
		data.model = model;
		data.color = { q.color.r, q.color.g, q.color.b, q.color.a };
		data.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.textureIndex = whiteSlot;
		data.normalTextureIndex = Renderer::InvalidBindlessIndex;
		data.zIndex = 9500;
		data.castShadow = 0;
		Renderer::SubmitDebugSprite(data);
	}

	if (quads.Size() > overlayStartIndex)
	{
		quads.Resize(overlayStartIndex);
	}

	if (advanceTimers)
	{
		Vector<DebugQuad> survivors;
		survivors.Reserve(quads.Size());
		for (DebugQuad& q : quads)
		{
			if (q.oneFrame) { continue; }
			q.remaining -= dt;
			if (q.remaining > 0.0f)
			{
				survivors.Push(q);
			}
		}
		quads = Move(survivors);
	}
}
