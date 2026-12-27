#pragma once

#include "Math.hpp"
#include "Hashing.hpp"
#include "Vectors.hpp"

// ============================================================================
// Nihility Noise Library
//
// 100% C++23 constexpr-capable procedural noise library:
//   - Basis Noise (1D, 2D, 3D) : Simplex (+ analytic derivatives), Gradient (Perlin),
//                                Value, Cellular (Worley F1/F2/F2-F1), White
//   - ANL-Style Fractals       : FBM, RidgedMulti, Billow, Multi, HybridMulti,
//                                DeCarpentierSwiss (1D, 2D, 3D + FractalConfig)
//   - Vector & Spatial Noise   : DomainWarp (2D/3D), Curl2D, TileableGradient2D,
//                                TileableFBM2D
//   - Shaping Modifiers        : Remap01, Bias, Gain, Terrace, Select
// ============================================================================

enum class NoiseBasis : U8
{
	Simplex = 0,
	Gradient,
	Value,
	Cellular,
	CellularEdge // F2 - F1 Voronoi borders
};

enum class NoiseInterp : U8
{
	None = 0,
	Linear,
	Hermite, // 3t^2 - 2t^3
	Quintic  // 6t^5 - 15t^4 + 10t^3
};

enum class CellularDistance : U8
{
	Euclidean = 0,
	EuclideanSq,
	Manhattan,
	Chebyshev
};

enum class FractalType : U8
{
	FBM = 0,
	RidgedMulti,
	Billow,
	Multi,
	HybridMulti,
	DeCarpentierSwiss
};

struct NoiseDeriv2D
{
	F32 value = 0.0f;
	F32 dx = 0.0f;
	F32 dy = 0.0f;

	NH_NODISCARD constexpr Vector2 Gradient() const noexcept { return { dx, dy }; }
};

struct NoiseDeriv3D
{
	F32 value = 0.0f;
	F32 dx = 0.0f;
	F32 dy = 0.0f;
	F32 dz = 0.0f;

	NH_NODISCARD constexpr Vector3 Gradient() const noexcept { return { dx, dy, dz }; }
};

struct CellularSample
{
	F32 f1 = 0.0f;       // Distance to closest feature point
	F32 f2 = 0.0f;       // Distance to second-closest feature point
	U32 cellHash = 0;    // Deterministic hash of closest cell

	NH_NODISCARD constexpr F32 Edge() const noexcept { return f2 - f1; }
	NH_NODISCARD constexpr F32 CellValue01() const noexcept
	{
		return static_cast<F32>(cellHash & 0x00FFFFFFu) / 16777216.0f;
	}
};

struct FractalConfig
{
	FractalType type = FractalType::FBM;
	NoiseBasis basis = NoiseBasis::Simplex;
	NoiseInterp interp = NoiseInterp::Quintic;
	U32 octaves = 4;
	F32 frequency = 1.0f;
	F32 lacunarity = 2.0f;
	F32 persistence = 0.5f;   // Amplitude decay per octave (gain / H)
	F32 offset = 1.0f;        // Offset for RidgedMulti, Multi, HybridMulti
	F32 ridgeGain = 2.0f;     // Weight feedback gain for RidgedMulti
	F32 warpStrength = 0.15f; // Derivative warp strength for DeCarpentierSwiss
	U32 seed = 0;
};

namespace Noise
{
	namespace Detail
	{
		NH_NODISCARD constexpr I32 FastFloor(F32 x) noexcept
		{
			const I32 xi = static_cast<I32>(x);
			return (x < static_cast<F32>(xi)) ? (xi - 1) : xi;
		}

		NH_NODISCARD constexpr F32 InterpCurve(F32 t, NoiseInterp interp) noexcept
		{
			switch (interp)
			{
			case NoiseInterp::None:    return 0.0f;
			case NoiseInterp::Linear:  return t;
			case NoiseInterp::Hermite: return t * t * (3.0f - 2.0f * t);
			case NoiseInterp::Quintic:
			default:                   return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
			}
		}

		NH_NODISCARD constexpr U32 Hash1(I32 x, U32 seed) noexcept
		{
			return Hashing::Mix32(static_cast<U32>(x) ^ Hashing::Mix32(seed + 0x9E3779B9u));
		}

		NH_NODISCARD constexpr U32 Hash2(I32 x, I32 y, U32 seed) noexcept
		{
			return Hashing::Mix32(static_cast<U32>(x) ^ Hashing::Mix32(static_cast<U32>(y) ^ Hashing::Mix32(seed + 0x9E3779B9u)));
		}

		NH_NODISCARD constexpr U32 Hash3(I32 x, I32 y, I32 z, U32 seed) noexcept
		{
			return Hashing::Mix32(
				static_cast<U32>(x) ^
				Hashing::Mix32(static_cast<U32>(y) ^
				Hashing::Mix32(static_cast<U32>(z) ^ Hashing::Mix32(seed + 0x9E3779B9u))));
		}

		// Maps U32 hash to [0, 1)
		NH_NODISCARD constexpr F32 HashTo01(U32 h) noexcept
		{
			return static_cast<F32>(h & 0x00FFFFFFu) / 16777216.0f;
		}

		// Maps U32 hash to [-1, 1]
		NH_NODISCARD constexpr F32 HashToSigned(U32 h) noexcept
		{
			return (static_cast<F32>(h & 0x00FFFFFFu) / 8388608.0f) - 1.0f;
		}

		// 1D gradient for Simplex (magnitudes 1..8, alternating sign)
		NH_NODISCARD constexpr F32 Grad1(U32 h, F32 x) noexcept
		{
			const U32 idx = h & 15u;
			F32 grad = 1.0f + static_cast<F32>(idx & 7u);
			if ((idx & 8u) != 0u) { grad = -grad; }
			return grad * x;
		}

		// 16 isotropic unit-length 2D gradients on the unit circle
		inline constexpr F32 kGrad2X[16] = {
			 1.00000000f,  0.92387953f,  0.70710678f,  0.38268343f,
			 0.00000000f, -0.38268343f, -0.70710678f, -0.92387953f,
			-1.00000000f, -0.92387953f, -0.70710678f, -0.38268343f,
			 0.00000000f,  0.38268343f,  0.70710678f,  0.92387953f
		};

		inline constexpr F32 kGrad2Y[16] = {
			 0.00000000f,  0.38268343f,  0.70710678f,  0.92387953f,
			 1.00000000f,  0.92387953f,  0.70710678f,  0.38268343f,
			 0.00000000f, -0.38268343f, -0.70710678f, -0.92387953f,
			-1.00000000f, -0.92387953f, -0.70710678f, -0.38268343f
		};

		// 16-entry padded 3D edge-midpoint gradients (classic Perlin/Gustavson)
		inline constexpr F32 kGrad3X[16] = {
			 1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f,
			 0.0f,  0.0f,  0.0f,  0.0f,  1.0f,  0.0f, -1.0f,  0.0f
		};

		inline constexpr F32 kGrad3Y[16] = {
			 1.0f,  1.0f, -1.0f, -1.0f,  0.0f,  0.0f,  0.0f,  0.0f,
			 1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f
		};

		inline constexpr F32 kGrad3Z[16] = {
			 0.0f,  0.0f,  0.0f,  0.0f,  1.0f,  1.0f, -1.0f, -1.0f,
			 1.0f,  1.0f, -1.0f, -1.0f,  0.0f,  1.0f,  0.0f, -1.0f
		};

		NH_NODISCARD constexpr F32 CellDist2D(F32 dx, F32 dy, CellularDistance metric) noexcept
		{
			switch (metric)
			{
			case CellularDistance::EuclideanSq: return dx * dx + dy * dy;
			case CellularDistance::Manhattan:   return Math::Abs(dx) + Math::Abs(dy);
			case CellularDistance::Chebyshev:   return Math::Max(Math::Abs(dx), Math::Abs(dy));
			case CellularDistance::Euclidean:
			default:                            return Math::Sqrt(dx * dx + dy * dy);
			}
		}

		NH_NODISCARD constexpr F32 CellDist3D(F32 dx, F32 dy, F32 dz, CellularDistance metric) noexcept
		{
			switch (metric)
			{
			case CellularDistance::EuclideanSq: return dx * dx + dy * dy + dz * dz;
			case CellularDistance::Manhattan:   return Math::Abs(dx) + Math::Abs(dy) + Math::Abs(dz);
			case CellularDistance::Chebyshev:   return Math::Max(Math::Abs(dx), Math::Max(Math::Abs(dy), Math::Abs(dz)));
			case CellularDistance::Euclidean:
			default:                            return Math::Sqrt(dx * dx + dy * dy + dz * dz);
			}
		}

		NH_NODISCARD constexpr I32 WrapLattice(I32 i, I32 period) noexcept
		{
			if (period <= 0) { return i; }
			const I32 r = i % period;
			return (r < 0) ? (r + period) : r;
		}
	} // namespace Detail

	// ------------------------------------------------------------------------
	// 1. White Noise (Deterministic hash-based uncorrelated noise in [-1, 1])
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 White(I32 x, U32 seed = 0) noexcept
	{
		return Detail::HashToSigned(Detail::Hash1(x, seed));
	}

	NH_NODISCARD constexpr F32 White(I32 x, I32 y, U32 seed = 0) noexcept
	{
		return Detail::HashToSigned(Detail::Hash2(x, y, seed));
	}

	NH_NODISCARD constexpr F32 White(I32 x, I32 y, I32 z, U32 seed = 0) noexcept
	{
		return Detail::HashToSigned(Detail::Hash3(x, y, z, seed));
	}

	NH_NODISCARD constexpr F32 White(const Vector2Int& p, U32 seed = 0) noexcept
	{
		return White(p.x, p.y, seed);
	}

	NH_NODISCARD constexpr F32 White(const Vector3Int& p, U32 seed = 0) noexcept
	{
		return White(p.x, p.y, p.z, seed);
	}

	// ------------------------------------------------------------------------
	// 2. Simplex Noise (1D, 2D, 3D — 100% constexpr, returns [-1, 1])
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 Simplex(F32 x, U32 seed = 0) noexcept
	{
		const I32 i0 = Detail::FastFloor(x);
		const I32 i1 = i0 + 1;
		const F32 x0 = x - static_cast<F32>(i0);
		const F32 x1 = x0 - 1.0f;

		F32 t0 = 1.0f - x0 * x0;
		t0 *= t0;
		const F32 n0 = t0 * t0 * Detail::Grad1(Detail::Hash1(i0, seed), x0);

		F32 t1 = 1.0f - x1 * x1;
		t1 *= t1;
		const F32 n1 = t1 * t1 * Detail::Grad1(Detail::Hash1(i1, seed), x1);

		// Maximum value of n0 + n1 is 2.53125 at x = 0.5 -> 0.395 scales cleanly into [-1, 1].
		return 0.395f * (n0 + n1);
	}

	NH_NODISCARD constexpr NoiseDeriv2D SimplexWithDeriv(F32 x, F32 y, U32 seed = 0) noexcept
	{
		constexpr F32 F2 = 0.3660254037844386f;  // 0.5 * (sqrt(3) - 1)
		constexpr F32 G2 = 0.21132486540518713f; // (3 - sqrt(3)) / 6
		constexpr F32 Scale2D = 99.0f;           // Unit-circle gradients with R^2 = 0.5

		const F32 s = (x + y) * F2;
		const I32 i = Detail::FastFloor(x + s);
		const I32 j = Detail::FastFloor(y + s);

		const F32 t = static_cast<F32>(i + j) * G2;
		const F32 x0 = x - (static_cast<F32>(i) - t);
		const F32 y0 = y - (static_cast<F32>(j) - t);

		const I32 i1 = (x0 > y0) ? 1 : 0;
		const I32 j1 = (x0 > y0) ? 0 : 1;

		const F32 x1 = x0 - static_cast<F32>(i1) + G2;
		const F32 y1 = y0 - static_cast<F32>(j1) + G2;
		const F32 x2 = x0 - 1.0f + 2.0f * G2;
		const F32 y2 = y0 - 1.0f + 2.0f * G2;

		F32 value = 0.0f;
		F32 dx = 0.0f;
		F32 dy = 0.0f;

		const F32 t0 = 0.5f - x0 * x0 - y0 * y0;
		if (t0 > 0.0f)
		{
			const U32 g0 = Detail::Hash2(i, j, seed) & 15u;
			const F32 gx = Detail::kGrad2X[g0];
			const F32 gy = Detail::kGrad2Y[g0];
			const F32 dot = gx * x0 + gy * y0;
			const F32 t02 = t0 * t0;
			const F32 t04 = t02 * t02;
			const F32 temp = -8.0f * t02 * t0 * dot;
			value += t04 * dot;
			dx += temp * x0 + t04 * gx;
			dy += temp * y0 + t04 * gy;
		}

		const F32 t1 = 0.5f - x1 * x1 - y1 * y1;
		if (t1 > 0.0f)
		{
			const U32 g1 = Detail::Hash2(i + i1, j + j1, seed) & 15u;
			const F32 gx = Detail::kGrad2X[g1];
			const F32 gy = Detail::kGrad2Y[g1];
			const F32 dot = gx * x1 + gy * y1;
			const F32 t12 = t1 * t1;
			const F32 t14 = t12 * t12;
			const F32 temp = -8.0f * t12 * t1 * dot;
			value += t14 * dot;
			dx += temp * x1 + t14 * gx;
			dy += temp * y1 + t14 * gy;
		}

		const F32 t2 = 0.5f - x2 * x2 - y2 * y2;
		if (t2 > 0.0f)
		{
			const U32 g2 = Detail::Hash2(i + 1, j + 1, seed) & 15u;
			const F32 gx = Detail::kGrad2X[g2];
			const F32 gy = Detail::kGrad2Y[g2];
			const F32 dot = gx * x2 + gy * y2;
			const F32 t22 = t2 * t2;
			const F32 t24 = t22 * t22;
			const F32 temp = -8.0f * t22 * t2 * dot;
			value += t24 * dot;
			dx += temp * x2 + t24 * gx;
			dy += temp * y2 + t24 * gy;
		}

		return { value * Scale2D, dx * Scale2D, dy * Scale2D };
	}

	NH_NODISCARD constexpr NoiseDeriv2D SimplexWithDeriv(const Vector2& p, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(p.x, p.y, seed);
	}

	NH_NODISCARD constexpr F32 Simplex(F32 x, F32 y, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(x, y, seed).value;
	}

	NH_NODISCARD constexpr F32 Simplex(const Vector2& p, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(p.x, p.y, seed).value;
	}

	NH_NODISCARD constexpr NoiseDeriv3D SimplexWithDeriv(F32 x, F32 y, F32 z, U32 seed = 0) noexcept
	{
		constexpr F32 F3 = 1.0f / 3.0f;
		constexpr F32 G3 = 1.0f / 6.0f;
		constexpr F32 Scale3D = 32.0f;

		const F32 s = (x + y + z) * F3;
		const I32 i = Detail::FastFloor(x + s);
		const I32 j = Detail::FastFloor(y + s);
		const I32 k = Detail::FastFloor(z + s);

		const F32 t = static_cast<F32>(i + j + k) * G3;
		const F32 x0 = x - (static_cast<F32>(i) - t);
		const F32 y0 = y - (static_cast<F32>(j) - t);
		const F32 z0 = z - (static_cast<F32>(k) - t);

		I32 i1 = 0, j1 = 0, k1 = 0;
		I32 i2 = 0, j2 = 0, k2 = 0;

		if (x0 >= y0)
		{
			if (y0 >= z0)      { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
			else if (x0 >= z0) { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 0; k2 = 1; }
			else               { i1 = 0; j1 = 0; k1 = 1; i2 = 1; j2 = 0; k2 = 1; }
		}
		else
		{
			if (y0 < z0)       { i1 = 0; j1 = 0; k1 = 1; i2 = 0; j2 = 1; k2 = 1; }
			else if (x0 < z0)  { i1 = 0; j1 = 1; k1 = 0; i2 = 0; j2 = 1; k2 = 1; }
			else               { i1 = 0; j1 = 1; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
		}

		const F32 x1 = x0 - static_cast<F32>(i1) + G3;
		const F32 y1 = y0 - static_cast<F32>(j1) + G3;
		const F32 z1 = z0 - static_cast<F32>(k1) + G3;

		const F32 x2 = x0 - static_cast<F32>(i2) + 2.0f * G3;
		const F32 y2 = y0 - static_cast<F32>(j2) + 2.0f * G3;
		const F32 z2 = z0 - static_cast<F32>(k2) + 2.0f * G3;

		const F32 x3 = x0 - 1.0f + 3.0f * G3;
		const F32 y3 = y0 - 1.0f + 3.0f * G3;
		const F32 z3 = z0 - 1.0f + 3.0f * G3;

		F32 value = 0.0f;
		F32 dx = 0.0f;
		F32 dy = 0.0f;
		F32 dz = 0.0f;

		auto AccumulateCorner = [&](I32 ci, I32 cj, I32 ck, F32 cx, F32 cy, F32 cz) noexcept
		{
			const F32 tk = 0.6f - cx * cx - cy * cy - cz * cz;
			if (tk > 0.0f)
			{
				const U32 g = Detail::Hash3(ci, cj, ck, seed) & 15u;
				const F32 gx = Detail::kGrad3X[g];
				const F32 gy = Detail::kGrad3Y[g];
				const F32 gz = Detail::kGrad3Z[g];
				const F32 dot = gx * cx + gy * cy + gz * cz;
				const F32 tk2 = tk * tk;
				const F32 tk4 = tk2 * tk2;
				const F32 temp = -8.0f * tk2 * tk * dot;
				value += tk4 * dot;
				dx += temp * cx + tk4 * gx;
				dy += temp * cy + tk4 * gy;
				dz += temp * cz + tk4 * gz;
			}
		};

		AccumulateCorner(i,      j,      k,      x0, y0, z0);
		AccumulateCorner(i + i1, j + j1, k + k1, x1, y1, z1);
		AccumulateCorner(i + i2, j + j2, k + k2, x2, y2, z2);
		AccumulateCorner(i + 1,  j + 1,  k + 1,  x3, y3, z3);

		return { value * Scale3D, dx * Scale3D, dy * Scale3D, dz * Scale3D };
	}

	NH_NODISCARD constexpr NoiseDeriv3D SimplexWithDeriv(const Vector3& p, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(p.x, p.y, p.z, seed);
	}

	NH_NODISCARD constexpr F32 Simplex(F32 x, F32 y, F32 z, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(x, y, z, seed).value;
	}

	NH_NODISCARD constexpr F32 Simplex(const Vector3& p, U32 seed = 0) noexcept
	{
		return SimplexWithDeriv(p.x, p.y, p.z, seed).value;
	}

	// Normalized [0, 1] Simplex convenience helpers
	NH_NODISCARD constexpr F32 Simplex01(F32 x, U32 seed = 0) noexcept
	{
		return Math::Clamp(Simplex(x, seed) * 0.5f + 0.5f, 0.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Simplex01(F32 x, F32 y, U32 seed = 0) noexcept
	{
		return Math::Clamp(Simplex(x, y, seed) * 0.5f + 0.5f, 0.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Simplex01(const Vector2& p, U32 seed = 0) noexcept
	{
		return Simplex01(p.x, p.y, seed);
	}

	NH_NODISCARD constexpr F32 Simplex01(F32 x, F32 y, F32 z, U32 seed = 0) noexcept
	{
		return Math::Clamp(Simplex(x, y, z, seed) * 0.5f + 0.5f, 0.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Simplex01(const Vector3& p, U32 seed = 0) noexcept
	{
		return Simplex01(p.x, p.y, p.z, seed);
	}

	// ------------------------------------------------------------------------
	// 3. Value Noise (1D, 2D, 3D — ANL basis, selectable interpolation, [-1, 1])
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 Value(F32 x, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const F32 u = Detail::InterpCurve(x - static_cast<F32>(x0), interp);
		return Math::Mix(White(x0, seed), White(x0 + 1, seed), u);
	}

	NH_NODISCARD constexpr F32 Value(F32 x, F32 y, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const I32 y0 = Detail::FastFloor(y);
		const F32 u = Detail::InterpCurve(x - static_cast<F32>(x0), interp);
		const F32 v = Detail::InterpCurve(y - static_cast<F32>(y0), interp);

		const F32 a = Math::Mix(White(x0, y0, seed),     White(x0 + 1, y0, seed),     u);
		const F32 b = Math::Mix(White(x0, y0 + 1, seed), White(x0 + 1, y0 + 1, seed), u);
		return Math::Mix(a, b, v);
	}

	NH_NODISCARD constexpr F32 Value(const Vector2& p, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		return Value(p.x, p.y, seed, interp);
	}

	NH_NODISCARD constexpr F32 Value(F32 x, F32 y, F32 z, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const I32 y0 = Detail::FastFloor(y);
		const I32 z0 = Detail::FastFloor(z);
		const F32 u = Detail::InterpCurve(x - static_cast<F32>(x0), interp);
		const F32 v = Detail::InterpCurve(y - static_cast<F32>(y0), interp);
		const F32 w = Detail::InterpCurve(z - static_cast<F32>(z0), interp);

		const F32 c00 = Math::Mix(White(x0, y0,     z0,     seed), White(x0 + 1, y0,     z0,     seed), u);
		const F32 c10 = Math::Mix(White(x0, y0 + 1, z0,     seed), White(x0 + 1, y0 + 1, z0,     seed), u);
		const F32 c01 = Math::Mix(White(x0, y0,     z0 + 1, seed), White(x0 + 1, y0,     z0 + 1, seed), u);
		const F32 c11 = Math::Mix(White(x0, y0 + 1, z0 + 1, seed), White(x0 + 1, y0 + 1, z0 + 1, seed), u);

		return Math::Mix(Math::Mix(c00, c10, v), Math::Mix(c01, c11, v), w);
	}

	NH_NODISCARD constexpr F32 Value(const Vector3& p, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		return Value(p.x, p.y, p.z, seed, interp);
	}

	// ------------------------------------------------------------------------
	// 4. Gradient (Perlin) Noise (1D, 2D, 3D — ANL basis, returns [-1, 1])
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 Gradient(F32 x, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const F32 fx = x - static_cast<F32>(x0);
		const F32 u = Detail::InterpCurve(fx, interp);

		const F32 g0 = ((Detail::Hash1(x0,     seed) & 1u) ? 1.0f : -1.0f) * fx;
		const F32 g1 = ((Detail::Hash1(x0 + 1, seed) & 1u) ? 1.0f : -1.0f) * (fx - 1.0f);
		return Math::Mix(g0, g1, u) * 2.0f;
	}

	NH_NODISCARD constexpr F32 Gradient(F32 x, F32 y, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const I32 y0 = Detail::FastFloor(y);
		const F32 fx = x - static_cast<F32>(x0);
		const F32 fy = y - static_cast<F32>(y0);
		const F32 u = Detail::InterpCurve(fx, interp);
		const F32 v = Detail::InterpCurve(fy, interp);

		auto DotGrad = [seed](I32 ix, I32 iy, F32 dx, F32 dy) noexcept -> F32
		{
			const U32 g = Detail::Hash2(ix, iy, seed) & 15u;
			return Detail::kGrad2X[g] * dx + Detail::kGrad2Y[g] * dy;
		};

		const F32 n00 = DotGrad(x0,     y0,     fx,        fy);
		const F32 n10 = DotGrad(x0 + 1, y0,     fx - 1.0f, fy);
		const F32 n01 = DotGrad(x0,     y0 + 1, fx,        fy - 1.0f);
		const F32 n11 = DotGrad(x0 + 1, y0 + 1, fx - 1.0f, fy - 1.0f);

		// Unit gradients on unit square -> max magnitude is 1 / sqrt(2) ≈ 0.7071 -> scale by sqrt(2).
		return Math::Mix(Math::Mix(n00, n10, u), Math::Mix(n01, n11, u), v) * 1.41421356f;
	}

	NH_NODISCARD constexpr F32 Gradient(const Vector2& p, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		return Gradient(p.x, p.y, seed, interp);
	}

	NH_NODISCARD constexpr F32 Gradient(F32 x, F32 y, F32 z, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 x0 = Detail::FastFloor(x);
		const I32 y0 = Detail::FastFloor(y);
		const I32 z0 = Detail::FastFloor(z);
		const F32 fx = x - static_cast<F32>(x0);
		const F32 fy = y - static_cast<F32>(y0);
		const F32 fz = z - static_cast<F32>(z0);
		const F32 u = Detail::InterpCurve(fx, interp);
		const F32 v = Detail::InterpCurve(fy, interp);
		const F32 w = Detail::InterpCurve(fz, interp);

		auto DotGrad = [seed](I32 ix, I32 iy, I32 iz, F32 dx, F32 dy, F32 dz) noexcept -> F32
		{
			const U32 g = Detail::Hash3(ix, iy, iz, seed) & 15u;
			return Detail::kGrad3X[g] * dx + Detail::kGrad3Y[g] * dy + Detail::kGrad3Z[g] * dz;
		};

		const F32 c000 = DotGrad(x0,     y0,     z0,     fx,        fy,        fz);
		const F32 c100 = DotGrad(x0 + 1, y0,     z0,     fx - 1.0f, fy,        fz);
		const F32 c010 = DotGrad(x0,     y0 + 1, z0,     fx,        fy - 1.0f, fz);
		const F32 c110 = DotGrad(x0 + 1, y0 + 1, z0,     fx - 1.0f, fy - 1.0f, fz);
		const F32 c001 = DotGrad(x0,     y0,     z0 + 1, fx,        fy,        fz - 1.0f);
		const F32 c101 = DotGrad(x0 + 1, y0,     z0 + 1, fx - 1.0f, fy,        fz - 1.0f);
		const F32 c011 = DotGrad(x0,     y0 + 1, z0 + 1, fx,        fy - 1.0f, fz - 1.0f);
		const F32 c111 = DotGrad(x0 + 1, y0 + 1, z0 + 1, fx - 1.0f, fy - 1.0f, fz - 1.0f);

		const F32 x00 = Math::Mix(c000, c100, u);
		const F32 x10 = Math::Mix(c010, c110, u);
		const F32 x01 = Math::Mix(c001, c101, u);
		const F32 x11 = Math::Mix(c011, c111, u);

		return Math::Mix(Math::Mix(x00, x10, v), Math::Mix(x01, x11, v), w);
	}

	NH_NODISCARD constexpr F32 Gradient(const Vector3& p, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		return Gradient(p.x, p.y, p.z, seed, interp);
	}

	// ------------------------------------------------------------------------
	// 5. Cellular (Worley / Voronoi) Noise (1D, 2D, 3D — F1, F2, Edge, CellID)
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr CellularSample CellularEx(F32 x, U32 seed = 0, F32 jitter = 1.0f) noexcept
	{
		const I32 ix = Detail::FastFloor(x);
		F32 f1 = 1e9f;
		F32 f2 = 1e9f;
		U32 bestHash = 0;

		for (I32 dx = -1; dx <= 1; ++dx)
		{
			const I32 cx = ix + dx;
			const U32 h = Detail::Hash1(cx, seed);
			const F32 px = static_cast<F32>(cx) + 0.5f + (Detail::HashTo01(h) - 0.5f) * jitter;
			const F32 dist = Math::Abs(px - x);
			if (dist < f1)
			{
				f2 = f1;
				f1 = dist;
				bestHash = h;
			}
			else if (dist < f2)
			{
				f2 = dist;
			}
		}

		return { f1, f2, bestHash };
	}

	NH_NODISCARD constexpr CellularSample CellularEx(F32 x, F32 y, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean, F32 jitter = 1.0f) noexcept
	{
		const I32 ix = Detail::FastFloor(x);
		const I32 iy = Detail::FastFloor(y);
		F32 f1 = 1e9f;
		F32 f2 = 1e9f;
		U32 bestHash = 0;

		for (I32 dy = -1; dy <= 1; ++dy)
		{
			for (I32 dx = -1; dx <= 1; ++dx)
			{
				const I32 cx = ix + dx;
				const I32 cy = iy + dy;
				const U32 h0 = Detail::Hash2(cx, cy, seed);
				const U32 h1 = Hashing::Mix32(h0 ^ 0xA5A5A5A5u);

				const F32 px = static_cast<F32>(cx) + 0.5f + (Detail::HashTo01(h0) - 0.5f) * jitter;
				const F32 py = static_cast<F32>(cy) + 0.5f + (Detail::HashTo01(h1) - 0.5f) * jitter;
				const F32 dist = Detail::CellDist2D(px - x, py - y, metric);

				if (dist < f1)
				{
					f2 = f1;
					f1 = dist;
					bestHash = h0;
				}
				else if (dist < f2)
				{
					f2 = dist;
				}
			}
		}

		return { f1, f2, bestHash };
	}

	NH_NODISCARD constexpr CellularSample CellularEx(const Vector2& p, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean, F32 jitter = 1.0f) noexcept
	{
		return CellularEx(p.x, p.y, seed, metric, jitter);
	}

	NH_NODISCARD constexpr CellularSample CellularEx(F32 x, F32 y, F32 z, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean, F32 jitter = 1.0f) noexcept
	{
		const I32 ix = Detail::FastFloor(x);
		const I32 iy = Detail::FastFloor(y);
		const I32 iz = Detail::FastFloor(z);
		F32 f1 = 1e9f;
		F32 f2 = 1e9f;
		U32 bestHash = 0;

		for (I32 dz = -1; dz <= 1; ++dz)
		{
			for (I32 dy = -1; dy <= 1; ++dy)
			{
				for (I32 dx = -1; dx <= 1; ++dx)
				{
					const I32 cx = ix + dx;
					const I32 cy = iy + dy;
					const I32 cz = iz + dz;
					const U32 h0 = Detail::Hash3(cx, cy, cz, seed);
					const U32 h1 = Hashing::Mix32(h0 ^ 0xA5A5A5A5u);
					const U32 h2 = Hashing::Mix32(h1 ^ 0x3C6EF372u);

					const F32 px = static_cast<F32>(cx) + 0.5f + (Detail::HashTo01(h0) - 0.5f) * jitter;
					const F32 py = static_cast<F32>(cy) + 0.5f + (Detail::HashTo01(h1) - 0.5f) * jitter;
					const F32 pz = static_cast<F32>(cz) + 0.5f + (Detail::HashTo01(h2) - 0.5f) * jitter;
					const F32 dist = Detail::CellDist3D(px - x, py - y, pz - z, metric);

					if (dist < f1)
					{
						f2 = f1;
						f1 = dist;
						bestHash = h0;
					}
					else if (dist < f2)
					{
						f2 = dist;
					}
				}
			}
		}

		return { f1, f2, bestHash };
	}

	NH_NODISCARD constexpr CellularSample CellularEx(const Vector3& p, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean, F32 jitter = 1.0f) noexcept
	{
		return CellularEx(p.x, p.y, p.z, seed, metric, jitter);
	}

	// Signed [-1, 1] Cellular F1 convenience functions (suitable as fractal basis)
	NH_NODISCARD constexpr F32 Cellular(F32 x, U32 seed = 0) noexcept
	{
		return Math::Clamp(CellularEx(x, seed).f1 * 2.0f - 1.0f, -1.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Cellular(F32 x, F32 y, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean) noexcept
	{
		return Math::Clamp(CellularEx(x, y, seed, metric).f1 * 2.0f - 1.0f, -1.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Cellular(const Vector2& p, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean) noexcept
	{
		return Cellular(p.x, p.y, seed, metric);
	}

	NH_NODISCARD constexpr F32 Cellular(F32 x, F32 y, F32 z, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean) noexcept
	{
		return Math::Clamp(CellularEx(x, y, z, seed, metric).f1 * 2.0f - 1.0f, -1.0f, 1.0f);
	}

	NH_NODISCARD constexpr F32 Cellular(const Vector3& p, U32 seed = 0, CellularDistance metric = CellularDistance::Euclidean) noexcept
	{
		return Cellular(p.x, p.y, p.z, seed, metric);
	}

	// ------------------------------------------------------------------------
	// 6. Basis Evaluator (Dispatches NoiseBasis cleanly for ANL Fractals)
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 SampleBasis(F32 x, NoiseBasis basis, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		switch (basis)
		{
		case NoiseBasis::Gradient:     return Gradient(x, seed, interp);
		case NoiseBasis::Value:        return Value(x, seed, interp);
		case NoiseBasis::Cellular:     return Cellular(x, seed);
		case NoiseBasis::CellularEdge: return Math::Clamp(CellularEx(x, seed).Edge() * 2.0f - 1.0f, -1.0f, 1.0f);
		case NoiseBasis::Simplex:
		default:                       return Simplex(x, seed);
		}
	}

	NH_NODISCARD constexpr F32 SampleBasis(F32 x, F32 y, NoiseBasis basis, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		switch (basis)
		{
		case NoiseBasis::Gradient:     return Gradient(x, y, seed, interp);
		case NoiseBasis::Value:        return Value(x, y, seed, interp);
		case NoiseBasis::Cellular:     return Cellular(x, y, seed);
		case NoiseBasis::CellularEdge: return Math::Clamp(CellularEx(x, y, seed).Edge() * 2.0f - 1.0f, -1.0f, 1.0f);
		case NoiseBasis::Simplex:
		default:                       return Simplex(x, y, seed);
		}
	}

	NH_NODISCARD constexpr F32 SampleBasis(F32 x, F32 y, F32 z, NoiseBasis basis, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		switch (basis)
		{
		case NoiseBasis::Gradient:     return Gradient(x, y, z, seed, interp);
		case NoiseBasis::Value:        return Value(x, y, z, seed, interp);
		case NoiseBasis::Cellular:     return Cellular(x, y, z, seed);
		case NoiseBasis::CellularEdge: return Math::Clamp(CellularEx(x, y, z, seed).Edge() * 2.0f - 1.0f, -1.0f, 1.0f);
		case NoiseBasis::Simplex:
		default:                       return Simplex(x, y, z, seed);
		}
	}

	// ------------------------------------------------------------------------
	// 7. Accidental Noise Library (ANL) Fractal Suite (1D, 2D, 3D — constexpr)
	//    FBM, RidgedMulti, Billow, Multi, HybridMulti, DeCarpentierSwiss
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 Fractal(F32 x, const FractalConfig& cfg = {}) noexcept
	{
		const U32 octaves = (cfg.octaves == 0) ? 1u : cfg.octaves;
		F32 freq = cfg.frequency;
		F32 amp = 1.0f;

		switch (cfg.type)
		{
		case FractalType::FBM:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				sum += SampleBasis(x * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::Billow:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 n = Math::Abs(SampleBasis(x * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp)) * 2.0f - 1.0f;
				sum += n * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::RidgedMulti:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 weight = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				F32 signal = cfg.offset - Math::Abs(SampleBasis(x * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp));
				signal *= signal;
				signal *= weight;
				weight = Math::Clamp(signal * cfg.ridgeGain, 0.0f, 1.0f);
				sum += signal * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			// Normalize into roughly [-1, 1]
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		case FractalType::Multi:
		{
			F32 value = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 signal = SampleBasis(x * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp + cfg.offset;
				value *= signal;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::HybridMulti:
		{
			F32 value = (SampleBasis(x * freq, cfg.basis, cfg.seed, cfg.interp) + cfg.offset) * amp;
			F32 weight = Math::Clamp(value, 0.0f, 1.0f);
			freq *= cfg.lacunarity;
			amp *= cfg.persistence;

			for (U32 i = 1; i < octaves; ++i)
			{
				const F32 signal = (SampleBasis(x * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) + cfg.offset) * amp;
				value += weight * signal;
				weight = Math::Clamp(weight * signal, 0.0f, 1.0f);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::DeCarpentierSwiss:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 dSum = 0.0f;
			constexpr F32 Eps = 0.002f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 px = x * freq + cfg.warpStrength * dSum;
				const U32 octSeed = cfg.seed + i * 1013u;
				const F32 n = SampleBasis(px, cfg.basis, octSeed, cfg.interp);
				const F32 dn = (SampleBasis(px + Eps, cfg.basis, octSeed, cfg.interp) -
					SampleBasis(px - Eps, cfg.basis, octSeed, cfg.interp)) / (2.0f * Eps);
				sum += amp * (1.0f - Math::Abs(n));
				norm += amp;
				dSum += amp * dn * (-n);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence * Math::Clamp(sum, 0.0f, 1.0f);
			}
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		default:
			return SampleBasis(x * freq, cfg.basis, cfg.seed, cfg.interp);
		}
	}

	NH_NODISCARD constexpr F32 Fractal(F32 x, F32 y, const FractalConfig& cfg = {}) noexcept
	{
		const U32 octaves = (cfg.octaves == 0) ? 1u : cfg.octaves;
		F32 freq = cfg.frequency;
		F32 amp = 1.0f;

		switch (cfg.type)
		{
		case FractalType::FBM:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				sum += SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::Billow:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 n = Math::Abs(SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp)) * 2.0f - 1.0f;
				sum += n * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::RidgedMulti:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 weight = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				F32 signal = cfg.offset - Math::Abs(SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp));
				signal *= signal;
				signal *= weight;
				weight = Math::Clamp(signal * cfg.ridgeGain, 0.0f, 1.0f);
				sum += signal * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		case FractalType::Multi:
		{
			F32 value = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 signal = SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp + cfg.offset;
				value *= signal;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::HybridMulti:
		{
			F32 value = (SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed, cfg.interp) + cfg.offset) * amp;
			F32 weight = Math::Clamp(value, 0.0f, 1.0f);
			freq *= cfg.lacunarity;
			amp *= cfg.persistence;

			for (U32 i = 1; i < octaves; ++i)
			{
				const F32 signal = (SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) + cfg.offset) * amp;
				value += weight * signal;
				weight = Math::Clamp(weight * signal, 0.0f, 1.0f);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::DeCarpentierSwiss:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 dSumX = 0.0f;
			F32 dSumY = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 px = x * freq + cfg.warpStrength * dSumX;
				const F32 py = y * freq + cfg.warpStrength * dSumY;
				const NoiseDeriv2D d = SimplexWithDeriv(px, py, cfg.seed + i * 1013u);
				sum += amp * (1.0f - Math::Abs(d.value));
				norm += amp;
				dSumX += amp * d.dx * (-d.value);
				dSumY += amp * d.dy * (-d.value);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence * Math::Clamp(sum, 0.0f, 1.0f);
			}
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		default:
			return SampleBasis(x * freq, y * freq, cfg.basis, cfg.seed, cfg.interp);
		}
	}

	NH_NODISCARD constexpr F32 Fractal(const Vector2& p, const FractalConfig& cfg = {}) noexcept
	{
		return Fractal(p.x, p.y, cfg);
	}

	NH_NODISCARD constexpr F32 Fractal(F32 x, F32 y, F32 z, const FractalConfig& cfg = {}) noexcept
	{
		const U32 octaves = (cfg.octaves == 0) ? 1u : cfg.octaves;
		F32 freq = cfg.frequency;
		F32 amp = 1.0f;

		switch (cfg.type)
		{
		case FractalType::FBM:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				sum += SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::Billow:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 n = Math::Abs(SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp)) * 2.0f - 1.0f;
				sum += n * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? (sum / norm) : 0.0f;
		}

		case FractalType::RidgedMulti:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 weight = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				F32 signal = cfg.offset - Math::Abs(SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp));
				signal *= signal;
				signal *= weight;
				weight = Math::Clamp(signal * cfg.ridgeGain, 0.0f, 1.0f);
				sum += signal * amp;
				norm += amp;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		case FractalType::Multi:
		{
			F32 value = 1.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 signal = SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) * amp + cfg.offset;
				value *= signal;
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::HybridMulti:
		{
			F32 value = (SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed, cfg.interp) + cfg.offset) * amp;
			F32 weight = Math::Clamp(value, 0.0f, 1.0f);
			freq *= cfg.lacunarity;
			amp *= cfg.persistence;

			for (U32 i = 1; i < octaves; ++i)
			{
				const F32 signal = (SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed + i * 1013u, cfg.interp) + cfg.offset) * amp;
				value += weight * signal;
				weight = Math::Clamp(weight * signal, 0.0f, 1.0f);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence;
			}
			return value;
		}

		case FractalType::DeCarpentierSwiss:
		{
			F32 sum = 0.0f;
			F32 norm = 0.0f;
			F32 dSumX = 0.0f;
			F32 dSumY = 0.0f;
			F32 dSumZ = 0.0f;
			for (U32 i = 0; i < octaves; ++i)
			{
				const F32 px = x * freq + cfg.warpStrength * dSumX;
				const F32 py = y * freq + cfg.warpStrength * dSumY;
				const F32 pz = z * freq + cfg.warpStrength * dSumZ;
				const NoiseDeriv3D d = SimplexWithDeriv(px, py, pz, cfg.seed + i * 1013u);
				sum += amp * (1.0f - Math::Abs(d.value));
				norm += amp;
				dSumX += amp * d.dx * (-d.value);
				dSumY += amp * d.dy * (-d.value);
				dSumZ += amp * d.dz * (-d.value);
				freq *= cfg.lacunarity;
				amp *= cfg.persistence * Math::Clamp(sum, 0.0f, 1.0f);
			}
			return (norm > 0.0f) ? ((sum / norm) * 2.0f - 1.0f) : 0.0f;
		}

		default:
			return SampleBasis(x * freq, y * freq, z * freq, cfg.basis, cfg.seed, cfg.interp);
		}
	}

	NH_NODISCARD constexpr F32 Fractal(const Vector3& p, const FractalConfig& cfg = {}) noexcept
	{
		return Fractal(p.x, p.y, p.z, cfg);
	}

	// ------------------------------------------------------------------------
	// 8. Shorthand Fractal Convenience Functions (1D, 2D, 3D)
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 FBM(F32 x, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::FBM;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, cfg);
	}

	NH_NODISCARD constexpr F32 FBM(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::FBM;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 FBM(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		return FBM(p.x, p.y, octaves, lacunarity, persistence, seed);
	}

	NH_NODISCARD constexpr F32 FBM(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::FBM;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 FBM(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		return FBM(p.x, p.y, p.z, octaves, lacunarity, persistence, seed);
	}

	NH_NODISCARD constexpr F32 RidgedMulti(F32 x, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, F32 ridgeGain = 2.0f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::RidgedMulti;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.ridgeGain = ridgeGain;
		cfg.seed = seed;
		return Fractal(x, cfg);
	}

	NH_NODISCARD constexpr F32 RidgedMulti(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, F32 ridgeGain = 2.0f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::RidgedMulti;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.ridgeGain = ridgeGain;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 RidgedMulti(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, F32 ridgeGain = 2.0f, U32 seed = 0) noexcept
	{
		return RidgedMulti(p.x, p.y, octaves, lacunarity, persistence, offset, ridgeGain, seed);
	}

	NH_NODISCARD constexpr F32 RidgedMulti(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, F32 ridgeGain = 2.0f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::RidgedMulti;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.ridgeGain = ridgeGain;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 RidgedMulti(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, F32 ridgeGain = 2.0f, U32 seed = 0) noexcept
	{
		return RidgedMulti(p.x, p.y, p.z, octaves, lacunarity, persistence, offset, ridgeGain, seed);
	}

	NH_NODISCARD constexpr F32 Billow(F32 x, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::Billow;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, cfg);
	}

	NH_NODISCARD constexpr F32 Billow(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::Billow;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 Billow(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		return Billow(p.x, p.y, octaves, lacunarity, persistence, seed);
	}

	NH_NODISCARD constexpr F32 Billow(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::Billow;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 Billow(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		return Billow(p.x, p.y, p.z, octaves, lacunarity, persistence, seed);
	}

	NH_NODISCARD constexpr F32 Multi(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::Multi;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 Multi(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, U32 seed = 0) noexcept
	{
		return Multi(p.x, p.y, octaves, lacunarity, persistence, offset, seed);
	}

	NH_NODISCARD constexpr F32 Multi(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::Multi;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 Multi(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 1.0f, U32 seed = 0) noexcept
	{
		return Multi(p.x, p.y, p.z, octaves, lacunarity, persistence, offset, seed);
	}

	NH_NODISCARD constexpr F32 HybridMulti(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 0.7f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::HybridMulti;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 HybridMulti(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 0.7f, U32 seed = 0) noexcept
	{
		return HybridMulti(p.x, p.y, octaves, lacunarity, persistence, offset, seed);
	}

	NH_NODISCARD constexpr F32 HybridMulti(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 0.7f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::HybridMulti;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.offset = offset;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 HybridMulti(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 offset = 0.7f, U32 seed = 0) noexcept
	{
		return HybridMulti(p.x, p.y, p.z, octaves, lacunarity, persistence, offset, seed);
	}

	NH_NODISCARD constexpr F32 Swiss(F32 x, F32 y, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 warpStrength = 0.15f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::DeCarpentierSwiss;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.warpStrength = warpStrength;
		cfg.seed = seed;
		return Fractal(x, y, cfg);
	}

	NH_NODISCARD constexpr F32 Swiss(const Vector2& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 warpStrength = 0.15f, U32 seed = 0) noexcept
	{
		return Swiss(p.x, p.y, octaves, lacunarity, persistence, warpStrength, seed);
	}

	NH_NODISCARD constexpr F32 Swiss(F32 x, F32 y, F32 z, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 warpStrength = 0.15f, U32 seed = 0) noexcept
	{
		FractalConfig cfg{};
		cfg.type = FractalType::DeCarpentierSwiss;
		cfg.octaves = octaves;
		cfg.lacunarity = lacunarity;
		cfg.persistence = persistence;
		cfg.warpStrength = warpStrength;
		cfg.seed = seed;
		return Fractal(x, y, z, cfg);
	}

	NH_NODISCARD constexpr F32 Swiss(const Vector3& p, U32 octaves = 4, F32 lacunarity = 2.0f, F32 persistence = 0.5f, F32 warpStrength = 0.15f, U32 seed = 0) noexcept
	{
		return Swiss(p.x, p.y, p.z, octaves, lacunarity, persistence, warpStrength, seed);
	}

	// ------------------------------------------------------------------------
	// 9. Domain Warping, Curl Flow Fields, & Seamless Tileable 2D Noise
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr Vector2 DomainWarp(const Vector2& p, F32 amplitude = 1.0f, F32 frequency = 1.0f, U32 octaves = 3, U32 seed = 0) noexcept
	{
		const F32 wx = FBM(p.x * frequency, p.y * frequency, octaves, 2.0f, 0.5f, seed);
		const F32 wy = FBM(p.x * frequency + 5.2f, p.y * frequency + 1.3f, octaves, 2.0f, 0.5f, seed + 7919u);
		return { p.x + wx * amplitude, p.y + wy * amplitude };
	}

	NH_NODISCARD constexpr Vector3 DomainWarp(const Vector3& p, F32 amplitude = 1.0f, F32 frequency = 1.0f, U32 octaves = 3, U32 seed = 0) noexcept
	{
		const F32 wx = FBM(p.x * frequency, p.y * frequency, p.z * frequency, octaves, 2.0f, 0.5f, seed);
		const F32 wy = FBM(p.x * frequency + 5.2f, p.y * frequency + 1.3f, p.z * frequency + 2.8f, octaves, 2.0f, 0.5f, seed + 7919u);
		const F32 wz = FBM(p.x * frequency + 9.7f, p.y * frequency + 4.1f, p.z * frequency + 6.3f, octaves, 2.0f, 0.5f, seed + 15485u);
		return { p.x + wx * amplitude, p.y + wy * amplitude, p.z + wz * amplitude };
	}

	// Divergence-free 2D curl vector field computed analytically from 2D Simplex derivatives.
	NH_NODISCARD constexpr Vector2 Curl2D(const Vector2& p, F32 frequency = 1.0f, U32 seed = 0) noexcept
	{
		const NoiseDeriv2D d = SimplexWithDeriv(p.x * frequency, p.y * frequency, seed);
		return { d.dy, -d.dx };
	}

	// Seamless periodic 2D gradient noise repeating exactly every (periodX, periodY).
	NH_NODISCARD constexpr F32 TileableGradient2D(F32 x, F32 y, I32 periodX, I32 periodY, U32 seed = 0, NoiseInterp interp = NoiseInterp::Quintic) noexcept
	{
		const I32 ix0 = Detail::FastFloor(x);
		const I32 iy0 = Detail::FastFloor(y);
		const F32 fx = x - static_cast<F32>(ix0);
		const F32 fy = y - static_cast<F32>(iy0);
		const F32 u = Detail::InterpCurve(fx, interp);
		const F32 v = Detail::InterpCurve(fy, interp);

		const I32 x0 = Detail::WrapLattice(ix0, periodX);
		const I32 x1 = Detail::WrapLattice(ix0 + 1, periodX);
		const I32 y0 = Detail::WrapLattice(iy0, periodY);
		const I32 y1 = Detail::WrapLattice(iy0 + 1, periodY);

		auto DotGrad = [seed](I32 ix, I32 iy, F32 dx, F32 dy) noexcept -> F32
		{
			const U32 g = Detail::Hash2(ix, iy, seed) & 15u;
			return Detail::kGrad2X[g] * dx + Detail::kGrad2Y[g] * dy;
		};

		const F32 n00 = DotGrad(x0, y0, fx,        fy);
		const F32 n10 = DotGrad(x1, y0, fx - 1.0f, fy);
		const F32 n01 = DotGrad(x0, y1, fx,        fy - 1.0f);
		const F32 n11 = DotGrad(x1, y1, fx - 1.0f, fy - 1.0f);

		return Math::Mix(Math::Mix(n00, n10, u), Math::Mix(n01, n11, u), v) * 1.41421356f;
	}

	// Seamless periodic 2D FBM (doubling integer periods each octave so tiling stays exact).
	NH_NODISCARD constexpr F32 TileableFBM2D(F32 x, F32 y, I32 periodX, I32 periodY, U32 octaves = 4, F32 persistence = 0.5f, U32 seed = 0) noexcept
	{
		const U32 count = (octaves == 0) ? 1u : octaves;
		F32 sum = 0.0f;
		F32 norm = 0.0f;
		F32 amp = 1.0f;
		F32 freq = 1.0f;
		I32 px = (periodX > 0) ? periodX : 1;
		I32 py = (periodY > 0) ? periodY : 1;

		for (U32 i = 0; i < count; ++i)
		{
			sum += TileableGradient2D(x * freq, y * freq, px, py, seed + i * 1013u) * amp;
			norm += amp;
			freq *= 2.0f;
			px *= 2;
			py *= 2;
			amp *= persistence;
		}
		return (norm > 0.0f) ? (sum / norm) : 0.0f;
	}

	// ------------------------------------------------------------------------
	// 10. ANL-Style Shaping & Combiner Modifiers
	// ------------------------------------------------------------------------

	NH_NODISCARD constexpr F32 Remap01(F32 signedNoise) noexcept
	{
		return Math::Clamp(signedNoise * 0.5f + 0.5f, 0.0f, 1.0f);
	}

	// Schlick bias function for [0, 1] values (b in (0, 1), 0.5 = identity).
	NH_NODISCARD constexpr F32 Bias(F32 value01, F32 bias) noexcept
	{
		const F32 t = Math::Clamp(value01, 0.0f, 1.0f);
		const F32 b = Math::Clamp(bias, 0.0001f, 0.9999f);
		return t / ((((1.0f / b) - 2.0f) * (1.0f - t)) + 1.0f);
	}

	// Schlick gain function for [0, 1] values (g in (0, 1), 0.5 = identity).
	NH_NODISCARD constexpr F32 Gain(F32 value01, F32 gain) noexcept
	{
		const F32 t = Math::Clamp(value01, 0.0f, 1.0f);
		if (t < 0.5f) { return Bias(t * 2.0f, gain) * 0.5f; }
		return Bias(t * 2.0f - 1.0f, 1.0f - gain) * 0.5f + 0.5f;
	}

	// Quantizes a [0, 1] value into smooth stepped terraces.
	NH_NODISCARD constexpr F32 Terrace(F32 value01, U32 steps, F32 smoothness = 0.0f) noexcept
	{
		if (steps <= 1u) { return Math::Clamp(value01, 0.0f, 1.0f); }
		const F32 scaled = Math::Clamp(value01, 0.0f, 1.0f) * static_cast<F32>(steps);
		const I32 idx = Detail::FastFloor(scaled);
		const F32 frac = scaled - static_cast<F32>(idx);
		const F32 s = Math::Clamp(smoothness, 0.0f, 1.0f);
		const F32 stepFrac = (s <= 1e-5f) ? 0.0f : Math::SmoothStep(1.0f - s, 1.0f, frac);
		return Math::Clamp((static_cast<F32>(idx) + stepFrac) / static_cast<F32>(steps), 0.0f, 1.0f);
	}

	// ANL Select: smoothly blends between lowVal and highVal based on control vs threshold/falloff.
	NH_NODISCARD constexpr F32 Select(F32 lowVal, F32 highVal, F32 control, F32 threshold = 0.0f, F32 falloff = 0.0f) noexcept
	{
		if (falloff > 0.0f)
		{
			const F32 alpha = Math::SmoothStep(threshold - falloff, threshold + falloff, control);
			return Math::Mix(lowVal, highVal, alpha);
		}
		return (control < threshold) ? lowVal : highVal;
	}
} // namespace Noise

// ============================================================================
// Compile-Time Constexpr Verification (1D / 2D / 3D Simplex, Fractals, Tiling)
// ============================================================================
namespace Noise::Detail
{
	inline constexpr F32 kTestSimplex1D_A = Noise::Simplex(1.25f, 42u);
	inline constexpr F32 kTestSimplex1D_B = Noise::Simplex(2.75f, 42u);
	inline constexpr F32 kTestSimplex2D   = Noise::Simplex(1.37f, -2.19f, 7u);
	inline constexpr F32 kTestSimplex3D   = Noise::Simplex(0.73f, 1.91f, -0.42f, 13u);
	inline constexpr NoiseDeriv2D kTestDeriv2D = Noise::SimplexWithDeriv(0.65f, 0.41f, 3u);
	inline constexpr F32 kTestDerivFDX = (Noise::Simplex(0.651f, 0.41f, 3u) - Noise::Simplex(0.649f, 0.41f, 3u)) / 0.002f;
	inline constexpr F32 kTestFBM2D       = Noise::FBM(1.2f, 3.4f, 4u, 2.0f, 0.5f, 1u);
	inline constexpr F32 kTestRidged2D    = Noise::RidgedMulti(1.2f, 3.4f, 4u);
	inline constexpr F32 kTestBillow3D    = Noise::Billow(0.5f, 1.5f, 2.5f, 3u);
	inline constexpr F32 kTestHybrid2D    = Noise::HybridMulti(0.8f, -1.1f, 3u);
	inline constexpr F32 kTestSwiss2D     = Noise::Swiss(0.8f, -1.1f, 3u);
	inline constexpr F32 kTestTileA       = Noise::TileableGradient2D(1.3f, 2.7f, 4, 4, 9u);
	inline constexpr F32 kTestTileB       = Noise::TileableGradient2D(5.3f, 6.7f, 4, 4, 9u);

	static_assert(kTestSimplex1D_A >= -1.0f && kTestSimplex1D_A <= 1.0f, "Simplex 1D out of [-1, 1]");
	static_assert(kTestSimplex1D_A != kTestSimplex1D_B, "Simplex 1D should vary across coordinates");
	static_assert(kTestSimplex2D >= -1.0f && kTestSimplex2D <= 1.0f, "Simplex 2D out of [-1, 1]");
	static_assert(kTestSimplex3D >= -1.0f && kTestSimplex3D <= 1.0f, "Simplex 3D out of [-1, 1]");
	static_assert(Math::Abs(kTestDeriv2D.dx - kTestDerivFDX) < 0.02f, "Simplex 2D analytic derivative mismatch");
	static_assert(kTestFBM2D >= -1.0f && kTestFBM2D <= 1.0f, "FBM 2D out of [-1, 1]");
	static_assert(kTestRidged2D >= -1.0f && kTestRidged2D <= 1.0f, "RidgedMulti 2D out of [-1, 1]");
	static_assert(kTestBillow3D >= -1.0f && kTestBillow3D <= 1.0f, "Billow 3D out of [-1, 1]");
	static_assert(Math::Abs(kTestTileA - kTestTileB) < 1e-5f, "TileableGradient2D periodicity mismatch");
}

