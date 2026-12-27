#pragma once

#include "Vectors.hpp"

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

// ============================================================================
// FloatRange (1D interval [min, max])
// ============================================================================

struct FloatRange
{
	F32 min = 0.0f;
	F32 max = 0.0f;

	constexpr FloatRange() noexcept = default;
	constexpr FloatRange(F32 minVal, F32 maxVal) noexcept : min(minVal), max(maxVal) {}

	constexpr F32 Length() const noexcept { return max - min; }
	constexpr F32 Center() const noexcept { return (min + max) * 0.5f; }
	constexpr bool Contains(F32 value) const noexcept { return value >= min && value <= max; }
	constexpr bool Overlaps(const FloatRange& other) const noexcept { return min <= other.max && max >= other.min; }
	constexpr F32 Clamp(F32 value) const noexcept { return Math::Clamp(value, min, max); }
	constexpr F32 Lerp(F32 t) const noexcept { return Math::Lerp(min, max, t); }
	constexpr F32 InvLerp(F32 value) const noexcept { return Math::InvLerp(min, max, value); }
};

// ============================================================================
// AABB2D / Rect (2D Axis-Aligned Bounding Box)
// ============================================================================

struct AABB2D
{
	Vector2 min{ 0.0f, 0.0f };
	Vector2 max{ 0.0f, 0.0f };

	constexpr AABB2D() noexcept = default;
	constexpr AABB2D(const Vector2& minPt, const Vector2& maxPt) noexcept : min(minPt), max(maxPt) {}
	constexpr AABB2D(F32 minX, F32 minY, F32 maxX, F32 maxY) noexcept : min(minX, minY), max(maxX, maxY) {}

	static constexpr AABB2D FromCenterHalfExtents(const Vector2& center, const Vector2& halfExtents) noexcept
	{
		return { center - halfExtents, center + halfExtents };
	}
	static constexpr AABB2D FromPositionSize(const Vector2& pos, const Vector2& size) noexcept
	{
		return { pos, pos + size };
	}

	constexpr Vector2 Size() const noexcept { return max - min; }
	constexpr Vector2 HalfExtents() const noexcept { return (max - min) * 0.5f; }
	constexpr Vector2 Center() const noexcept { return (min + max) * 0.5f; }
	constexpr F32 Width() const noexcept { return max.x - min.x; }
	constexpr F32 Height() const noexcept { return max.y - min.y; }
	constexpr F32 Area() const noexcept { return Math::Max(0.0f, Width()) * Math::Max(0.0f, Height()); }
	constexpr bool Valid() const noexcept { return min.x <= max.x && min.y <= max.y; }

	constexpr bool Contains(const Vector2& pt) const noexcept
	{
		return pt.x >= min.x && pt.x <= max.x && pt.y >= min.y && pt.y <= max.y;
	}
	constexpr bool Contains(const AABB2D& other) const noexcept
	{
		return other.min.x >= min.x && other.max.x <= max.x && other.min.y >= min.y && other.max.y <= max.y;
	}
	constexpr bool Intersects(const AABB2D& other) const noexcept
	{
		return min.x <= other.max.x && max.x >= other.min.x && min.y <= other.max.y && max.y >= other.min.y;
	}

	constexpr Vector2 ClosestPoint(const Vector2& pt) const noexcept { return pt.Clamped(min, max); }
	constexpr F32 SqrDistance(const Vector2& pt) const noexcept { return (pt - ClosestPoint(pt)).SqrMagnitude(); }
	constexpr F32 Distance(const Vector2& pt) const noexcept { return Math::Sqrt(SqrDistance(pt)); }

	constexpr AABB2D& Expand(const Vector2& pt) noexcept
	{
		min = min.Min(pt);
		max = max.Max(pt);
		return *this;
	}
	constexpr AABB2D& Expand(F32 margin) noexcept
	{
		min -= margin;
		max += margin;
		return *this;
	}
	constexpr AABB2D Expanded(F32 margin) const noexcept { return { min - margin, max + margin }; }

	static constexpr AABB2D Union(const AABB2D& a, const AABB2D& b) noexcept
	{
		return { a.min.Min(b.min), a.max.Max(b.max) };
	}
	static constexpr AABB2D Intersection(const AABB2D& a, const AABB2D& b) noexcept
	{
		return { a.min.Max(b.min), a.max.Min(b.max) };
	}
};

// ============================================================================
// Circle
// ============================================================================

struct Circle
{
	Vector2 center{ 0.0f, 0.0f };
	F32 radius = 0.0f;

	constexpr Circle() noexcept = default;
	constexpr Circle(const Vector2& c, F32 r) noexcept : center(c), radius(r) {}

	constexpr F32 Area() const noexcept { return static_cast<F32>(Pi) * radius * radius; }
	constexpr F32 Circumference() const noexcept { return static_cast<F32>(TwoPi) * radius; }
	constexpr AABB2D Bounds() const noexcept { return AABB2D::FromCenterHalfExtents(center, { radius, radius }); }

	constexpr bool Contains(const Vector2& pt) const noexcept { return (pt - center).SqrMagnitude() <= radius * radius; }
	constexpr bool Intersects(const Circle& other) const noexcept
	{
		F32 rSum = radius + other.radius;
		return (other.center - center).SqrMagnitude() <= rSum * rSum;
	}
	constexpr bool Intersects(const AABB2D& box) const noexcept
	{
		return box.SqrDistance(center) <= radius * radius;
	}
};

// ============================================================================
// Ray2D & Segment2D
// ============================================================================

struct Ray2D
{
	Vector2 origin{ 0.0f, 0.0f };
	Vector2 direction{ 1.0f, 0.0f };

	constexpr Ray2D() noexcept = default;
	constexpr Ray2D(const Vector2& orig, const Vector2& dir) noexcept : origin(orig), direction(dir.Normalized()) {}

	constexpr Vector2 PointAt(F32 t) const noexcept { return origin + direction * t; }

	constexpr bool Intersects(const AABB2D& box, F32& outTMin, F32 maxDist = F32_MAX) const noexcept
	{
		F32 tMin = 0.0f;
		F32 tMax = maxDist;

		for (U64 axis = 0; axis < 2; ++axis)
		{
			F32 o = origin[axis];
			F32 d = direction[axis];
			if (Math::IsZero(d))
			{
				if (o < box.min[axis] || o > box.max[axis]) { return false; }
			}
			else
			{
				F32 invD = 1.0f / d;
				F32 t1 = (box.min[axis] - o) * invD;
				F32 t2 = (box.max[axis] - o) * invD;
				if (t1 > t2) { F32 tmp = t1; t1 = t2; t2 = tmp; }
				tMin = Math::Max(tMin, t1);
				tMax = Math::Min(tMax, t2);
				if (tMin > tMax) { return false; }
			}
		}

		outTMin = tMin;
		return true;
	}

	constexpr bool Intersects(const Circle& circle, F32& outT, F32 maxDist = F32_MAX) const noexcept
	{
		Vector2 oc = origin - circle.center;
		F32 b = oc.Dot(direction);
		F32 c = oc.SqrMagnitude() - circle.radius * circle.radius;
		F32 disc = b * b - c;
		if (disc < 0.0f) { return false; }

		F32 sqrtD = Math::Sqrt(disc);
		F32 t = -b - sqrtD;
		if (t < 0.0f) { t = -b + sqrtD; }
		if (t < 0.0f || t > maxDist) { return false; }

		outT = t;
		return true;
	}
};

struct Segment2D
{
	Vector2 a{ 0.0f, 0.0f };
	Vector2 b{ 0.0f, 0.0f };

	constexpr Segment2D() noexcept = default;
	constexpr Segment2D(const Vector2& start, const Vector2& end) noexcept : a(start), b(end) {}

	constexpr F32 SqrLength() const noexcept { return (b - a).SqrMagnitude(); }
	constexpr F32 Length() const noexcept { return (b - a).Magnitude(); }
	constexpr Vector2 PointAt(F32 t) const noexcept { return a + (b - a) * t; }

	constexpr Vector2 ClosestPoint(const Vector2& pt) const noexcept
	{
		Vector2 ab = b - a;
		F32 lenSq = ab.SqrMagnitude();
		if (Math::IsZero(lenSq)) { return a; }
		F32 t = Math::Saturate((pt - a).Dot(ab) / lenSq);
		return a + ab * t;
	}

	constexpr bool Intersects(const Segment2D& other, Vector2& outPoint) const noexcept
	{
		Vector2 r = b - a;
		Vector2 s = other.b - other.a;
		F32 denom = r.Cross(s);
		if (Math::IsZero(denom)) { return false; }

		Vector2 qp = other.a - a;
		F32 t = qp.Cross(s) / denom;
		F32 u = qp.Cross(r) / denom;
		if (t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f)
		{
			outPoint = a + r * t;
			return true;
		}
		return false;
	}
};
