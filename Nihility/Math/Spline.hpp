#pragma once

#include "Vectors.hpp"
#include "Containers/Vector.hpp"

// ============================================================================
// Constexpr Parametric Curve Evaluators (Linear, Bezier, Hermite, Catmull-Rom)
// ============================================================================

namespace Curve
{
	template <class VecT>
	constexpr VecT Linear(const VecT& p0, const VecT& p1, F32 t) noexcept
	{
		return p0 + (p1 - p0) * t;
	}

	// Quadratic Bezier
	template <class VecT>
	constexpr VecT BezierQuadratic(const VecT& p0, const VecT& p1, const VecT& p2, F32 t) noexcept
	{
		F32 u = 1.0f - t;
		return p0 * (u * u) + p1 * (2.0f * u * t) + p2 * (t * t);
	}

	template <class VecT>
	constexpr VecT BezierQuadraticTangent(const VecT& p0, const VecT& p1, const VecT& p2, F32 t) noexcept
	{
		F32 u = 1.0f - t;
		return (p1 - p0) * (2.0f * u) + (p2 - p1) * (2.0f * t);
	}

	// Cubic Bezier
	template <class VecT>
	constexpr VecT BezierCubic(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t) noexcept
	{
		F32 u = 1.0f - t;
		F32 u2 = u * u;
		F32 t2 = t * t;
		return p0 * (u2 * u) + p1 * (3.0f * u2 * t) + p2 * (3.0f * u * t2) + p3 * (t2 * t);
	}

	template <class VecT>
	constexpr VecT BezierCubicTangent(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t) noexcept
	{
		F32 u = 1.0f - t;
		return (p1 - p0) * (3.0f * u * u) + (p2 - p1) * (6.0f * u * t) + (p3 - p2) * (3.0f * t * t);
	}

	template <class VecT>
	constexpr VecT BezierCubicAcceleration(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t) noexcept
	{
		F32 u = 1.0f - t;
		return (p2 - p1 * 2.0f + p0) * (6.0f * u) + (p3 - p2 * 2.0f + p1) * (6.0f * t);
	}

	// Cubic Hermite
	template <class VecT>
	constexpr VecT Hermite(const VecT& p0, const VecT& m0, const VecT& p1, const VecT& m1, F32 t) noexcept
	{
		F32 t2 = t * t;
		F32 t3 = t2 * t;
		F32 h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
		F32 h10 = t3 - 2.0f * t2 + t;
		F32 h01 = -2.0f * t3 + 3.0f * t2;
		F32 h11 = t3 - t2;
		return p0 * h00 + m0 * h10 + p1 * h01 + m1 * h11;
	}

	template <class VecT>
	constexpr VecT HermiteTangent(const VecT& p0, const VecT& m0, const VecT& p1, const VecT& m1, F32 t) noexcept
	{
		F32 t2 = t * t;
		F32 h00 = 6.0f * t2 - 6.0f * t;
		F32 h10 = 3.0f * t2 - 4.0f * t + 1.0f;
		F32 h01 = -6.0f * t2 + 6.0f * t;
		F32 h11 = 3.0f * t2 - 2.0f * t;
		return p0 * h00 + m0 * h10 + p1 * h01 + m1 * h11;
	}

	// Uniform Catmull-Rom (alpha = 0)
	template <class VecT>
	constexpr VecT CatmullRomUniform(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t) noexcept
	{
		F32 t2 = t * t;
		F32 t3 = t2 * t;
		return (
			(p1 * 2.0f) +
			(p2 - p0) * t +
			(p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
			(-p0 + p1 * 3.0f - p2 * 3.0f + p3) * t3
		) * 0.5f;
	}

	template <class VecT>
	constexpr VecT CatmullRomUniformTangent(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t) noexcept
	{
		F32 t2 = t * t;
		return (
			(p2 - p0) +
			(p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * (2.0f * t) +
			(-p0 + p1 * 3.0f - p2 * 3.0f + p3) * (3.0f * t2)
		) * 0.5f;
	}

	// Parameterized Catmull-Rom (alpha: 0.0 = Uniform, 0.5 = Centripetal [no cusps], 1.0 = Chordal)
	template <class VecT>
	constexpr VecT CatmullRom(const VecT& p0, const VecT& p1, const VecT& p2, const VecT& p3, F32 t, F32 alpha = 0.5f) noexcept
	{
		if (Math::IsZero(alpha)) { return CatmullRomUniform(p0, p1, p2, p3, t); }

		auto Knot = [alpha](F32 ti, const VecT& a, const VecT& b) constexpr noexcept -> F32
		{
			F32 d2 = (b - a).SqrMagnitude();
			if (Math::IsZero(d2)) { return ti + 1e-4f; }
			return ti + Math::Pow(d2, alpha * 0.5f);
		};

		F32 t0 = 0.0f;
		F32 t1 = Knot(t0, p0, p1);
		F32 t2 = Knot(t1, p1, p2);
		F32 t3 = Knot(t2, p2, p3);
		F32 u = Math::Lerp(t1, t2, t);

		VecT A1 = p0 * ((t1 - u) / (t1 - t0)) + p1 * ((u - t0) / (t1 - t0));
		VecT A2 = p1 * ((t2 - u) / (t2 - t1)) + p2 * ((u - t1) / (t2 - t1));
		VecT A3 = p2 * ((t3 - u) / (t3 - t2)) + p3 * ((u - t2) / (t3 - t2));

		VecT B1 = A1 * ((t2 - u) / (t2 - t0)) + A2 * ((u - t0) / (t2 - t0));
		VecT B2 = A2 * ((t3 - u) / (t3 - t1)) + A3 * ((u - t1) / (t3 - t1));

		return B1 * ((t2 - u) / (t2 - t1)) + B2 * ((u - t1) / (t2 - t1));
	}

	constexpr Vector2 Normal2D(const Vector2& tangent) noexcept
	{
		return tangent.PerpendicularLeft().Normalized();
	}
}

// ============================================================================
// Multi-Segment Spline<VecT> (Open or Closed Loop, Arc-Length Constant-Speed)
// ============================================================================

enum class SplineType : U8
{
	Linear = 0,
	CatmullRom,
	Bezier
};

template <class VecT>
class Spline
{
public:
	SplineType type = SplineType::CatmullRom;
	F32 alpha = 0.5f; // Centripetal Catmull-Rom by default
	bool closed = false;

	void AddPoint(const VecT& pt)
	{
		points.Push(pt);
		lutDirty = true;
	}

	void SetPoints(const Vector<VecT>& newPoints)
	{
		points = newPoints;
		lutDirty = true;
	}

	void Clear()
	{
		points.Clear();
		arcLengthLut.Clear();
		totalLength = 0.0f;
		lutDirty = true;
	}

	U64 PointCount() const noexcept { return points.Size(); }
	const Vector<VecT>& Points() const noexcept { return points; }
	Vector<VecT>& Points() noexcept { lutDirty = true; return points; }

	U64 SegmentCount() const noexcept
	{
		if (points.Size() < 2) { return 0; }
		if (type == SplineType::Bezier)
		{
			return (points.Size() - 1) / 3;
		}
		return closed ? points.Size() : (points.Size() - 1);
	}

	VecT Evaluate(F32 t) const noexcept
	{
		const U64 segs = SegmentCount();
		if (segs == 0) { return points.Empty() ? VecT{} : points[0]; }

		t = closed ? Math::Wrap(t, 0.0f, 1.0f) : Math::Saturate(t);
		F32 scaled = t * static_cast<F32>(segs);
		U64 segIdx = static_cast<U64>(Math::Floor(scaled));
		if (segIdx >= segs) { segIdx = segs - 1; }
		F32 localT = scaled - static_cast<F32>(segIdx);

		return EvaluateSegment(segIdx, localT);
	}

	VecT Tangent(F32 t) const noexcept
	{
		const U64 segs = SegmentCount();
		if (segs == 0) { return VecT{}; }

		constexpr F32 eps = 1e-4f;
		F32 t0 = closed ? Math::Wrap(t - eps, 0.0f, 1.0f) : Math::Max(0.0f, t - eps);
		F32 t1 = closed ? Math::Wrap(t + eps, 0.0f, 1.0f) : Math::Min(1.0f, t + eps);
		F32 dt = t1 - t0;
		if (Math::IsZero(dt)) { return VecT{}; }
		return (Evaluate(t1) - Evaluate(t0)) / dt;
	}

	void RebuildArcLengthTable(U32 samplesPerSegment = 16) const
	{
		arcLengthLut.Clear();
		totalLength = 0.0f;
		lutDirty = false;

		const U64 segs = SegmentCount();
		if (segs == 0) { return; }

		const U32 totalSamples = static_cast<U32>(segs) * Math::Max(2u, samplesPerSegment);
		arcLengthLut.Reserve(totalSamples + 1);
		arcLengthLut.Push(0.0f);

		VecT prev = Evaluate(0.0f);
		for (U32 i = 1; i <= totalSamples; ++i)
		{
			F32 u = static_cast<F32>(i) / static_cast<F32>(totalSamples);
			VecT cur = Evaluate(u);
			totalLength += (cur - prev).Magnitude();
			arcLengthLut.Push(totalLength);
			prev = cur;
		}
	}

	F32 TotalLength() const
	{
		if (lutDirty) { RebuildArcLengthTable(); }
		return totalLength;
	}

	// Maps a world-space distance along the spline to parameter t in [0, 1]
	F32 DistanceToT(F32 distance) const
	{
		if (lutDirty) { RebuildArcLengthTable(); }
		if (arcLengthLut.Size() < 2 || Math::IsZero(totalLength)) { return 0.0f; }

		distance = closed ? Math::Wrap(distance, 0.0f, totalLength) : Math::Clamp(distance, 0.0f, totalLength);

		U64 lo = 0;
		U64 hi = arcLengthLut.Size() - 1;
		while (lo + 1 < hi)
		{
			U64 mid = (lo + hi) >> 1;
			if (arcLengthLut[mid] <= distance) { lo = mid; }
			else { hi = mid; }
		}

		F32 segLen = arcLengthLut[hi] - arcLengthLut[lo];
		F32 frac = Math::IsZero(segLen) ? 0.0f : (distance - arcLengthLut[lo]) / segLen;
		F32 denom = static_cast<F32>(arcLengthLut.Size() - 1);
		return (static_cast<F32>(lo) + frac) / denom;
	}

	VecT EvaluateAtDistance(F32 distance) const
	{
		return Evaluate(DistanceToT(distance));
	}

	// Constant-speed sampling for u in [0, 1]
	VecT EvaluateUniform(F32 u) const
	{
		return EvaluateAtDistance(u * TotalLength());
	}

	F32 ClosestT(const VecT& queryPoint, U32 coarseSamples = 64) const
	{
		if (SegmentCount() == 0) { return 0.0f; }

		U32 steps = Math::Max(8u, coarseSamples);
		F32 bestT = 0.0f;
		F32 bestDistSq = F32_MAX;

		for (U32 i = 0; i <= steps; ++i)
		{
			F32 t = static_cast<F32>(i) / static_cast<F32>(steps);
			F32 d2 = (Evaluate(t) - queryPoint).SqrMagnitude();
			if (d2 < bestDistSq)
			{
				bestDistSq = d2;
				bestT = t;
			}
		}

		// Local golden-section refinement around bestT
		F32 step = 1.0f / static_cast<F32>(steps);
		F32 lo = closed ? (bestT - step) : Math::Max(0.0f, bestT - step);
		F32 hi = closed ? (bestT + step) : Math::Min(1.0f, bestT + step);

		for (U32 iter = 0; iter < 12; ++iter)
		{
			F32 m1 = lo + (hi - lo) * 0.381966f;
			F32 m2 = lo + (hi - lo) * 0.618034f;
			F32 d1 = (Evaluate(m1) - queryPoint).SqrMagnitude();
			F32 d2 = (Evaluate(m2) - queryPoint).SqrMagnitude();
			if (d1 < d2) { hi = m2; }
			else { lo = m1; }
		}

		F32 result = (lo + hi) * 0.5f;
		return closed ? Math::Wrap(result, 0.0f, 1.0f) : Math::Saturate(result);
	}

	VecT ClosestPoint(const VecT& queryPoint, U32 coarseSamples = 64) const
	{
		return Evaluate(ClosestT(queryPoint, coarseSamples));
	}

private:
	VecT EvaluateSegment(U64 segIdx, F32 localT) const noexcept
	{
		const U64 n = points.Size();
		if (type == SplineType::Linear)
		{
			const VecT& p0 = points[segIdx % n];
			const VecT& p1 = points[(segIdx + 1) % n];
			return Curve::Linear(p0, p1, localT);
		}
		if (type == SplineType::Bezier)
		{
			U64 base = segIdx * 3;
			return Curve::BezierCubic(points[base], points[base + 1], points[base + 2], points[base + 3], localT);
		}

		// Catmull-Rom
		auto GetPt = [&](I64 idx) -> VecT
		{
			if (closed)
			{
				I64 wrapped = Math::Wrap(idx, static_cast<I64>(n));
				return points[static_cast<U64>(wrapped)];
			}
			if (idx < 0) { return points[0] * 2.0f - points[1]; }
			if (idx >= static_cast<I64>(n)) { return points[n - 1] * 2.0f - points[n - 2]; }
			return points[static_cast<U64>(idx)];
		};

		I64 s = static_cast<I64>(segIdx);
		return Curve::CatmullRom(GetPt(s - 1), GetPt(s), GetPt(s + 1), GetPt(s + 2), localT, alpha);
	}

	Vector<VecT> points;
	mutable Vector<F32> arcLengthLut;
	mutable F32 totalLength = 0.0f;
	mutable bool lutDirty = true;
};

using Spline2D = Spline<Vector2>;
using Spline3D = Spline<Vector3>;

