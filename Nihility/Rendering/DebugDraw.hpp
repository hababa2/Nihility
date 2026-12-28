#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Color.hpp"

#include <span>

class NH_API DebugDraw
{
public:
	static void SetEnabled(bool enabled);
	static bool IsEnabled();

	static void SetShowColliders(bool show);
	static bool ShowColliders();

	static void SetShowVelocities(bool show);
	static bool ShowVelocities();

	static void SetShowCameraBounds(bool show);
	static bool ShowCameraBounds();

	// World-space 2D debug primitives (coordinates in world pixels, matching Transform2D::position)
	static void Line(
		const Vector2& a,
		const Vector2& b,
		const Color& color = { 0.25f, 0.95f, 0.45f, 1.0f },
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void Arrow(
		const Vector2& from,
		const Vector2& to,
		const Color& color = { 1.0f, 0.85f, 0.20f, 1.0f },
		F32 headSize = 6.0f,
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void Rect(
		const Vector2& center,
		const Vector2& halfExtents,
		const Color& color = { 0.25f, 0.95f, 0.45f, 1.0f },
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void FilledRect(
		const Vector2& center,
		const Vector2& halfExtents,
		const Color& color = { 0.25f, 0.95f, 0.45f, 0.25f },
		F32 duration = 0.0f
	);

	static void Box(
		const Vector2& minPt,
		const Vector2& maxPt,
		const Color& color = { 0.25f, 0.95f, 0.45f, 1.0f },
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void Circle(
		const Vector2& center,
		F32 radius,
		const Color& color = { 0.25f, 0.85f, 1.0f, 1.0f },
		U32 segments = 24,
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void Point(
		const Vector2& pos,
		const Color& color = { 1.0f, 0.35f, 0.35f, 1.0f },
		F32 size = 5.0f,
		F32 duration = 0.0f
	);

	static void Polygon(
		std::span<const Vector2> points,
		const Color& color = { 0.25f, 0.95f, 0.45f, 1.0f },
		bool closed = true,
		F32 thickness = 1.5f,
		F32 duration = 0.0f
	);

	static void Raycast(
		const Vector2& origin,
		const Vector2& direction,
		F32 maxDistance,
		bool hit,
		const Vector2& hitPoint = { 0.0f, 0.0f },
		const Vector2& hitNormal = { 0.0f, 0.0f },
		F32 duration = 0.0f
	);

	static void Clear();
	static void BeginStepFrame();
	static void FlushAndSubmit(F32 dt, bool advanceTimers);

private:
	struct DebugQuad
	{
		Vector2 center{ 0.0f, 0.0f };
		Vector2 size{ 1.0f, 1.0f };
		F32 rotation = 0.0f;
		Color color{ 1.0f, 1.0f, 1.0f, 1.0f };
		F32 remaining = 0.0f;
		bool oneFrame = true;
	};

	static void PushQuad(const Vector2& center, const Vector2& size, F32 rotation, const Color& color, F32 duration);
	static void SubmitBuiltInOverlays();

	static Vector<DebugQuad> quads;
	static std::mutex quadsMutex;
	static bool enabled;
	static bool showColliders;
	static bool showVelocities;
	static bool showCameraBounds;

	STATIC_CLASS(DebugDraw);
};

