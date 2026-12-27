#pragma once

#include "Math.hpp"
#include "Hashing.hpp"
#include "Vectors.hpp"
#include "Geometry.hpp"

#include <atomic>
#include <bit>
#include <chrono>
#include <random>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#	include <intrin.h>
#	include <immintrin.h>
#endif

// ============================================================================
// Nihility Randomness Library
//
// Full spectrum from deterministic constexpr seeded PRNGs to hardware/CPU-clock
// true randomness:
//   - Seeded PRNGs (constexpr):
//       * RandomSplitMix64 : 64-bit state, ultra-fast lightweight stream & seeder
//       * RandomPCG32      : 128-bit state (state + stream), BigCrush-grade game RNG
//       * RandomXoshiro256 : 256-bit state (2^256-1 period), Jump()/LongJump() parallel streams
//   - Stateless Deterministic RNG (constexpr):
//       * Random::StatelessU32 / StatelessFloat01 / StatelessRange / Stateless2D / Stateless3D
//   - True Randomness & Entropy Sources:
//       * Random::CpuClockSeed() (RDTSC + high_resolution_clock + SplitMix64)
//       * Random::HardwareU32() / HardwareU64() (CPU RDRAND when available + OS CSPRNG)
//       * Random::TrueSeed64() (Hardware/OS + CPU clock + atomic counter)
//       * TrueRandom generator (fresh entropy per call)
//   - Global Thread-Local Facade:
//       * Random::Global() (thread-local RandomXoshiro256 auto-seeded from TrueSeed64)
//       * Random::Float01(), Range(), Bool(), Chance(), InUnitCircle(), Gaussian(), Shuffle(), ...
// ============================================================================

namespace RandomEntropy
{
	inline U64 ReadCpuClock() noexcept
	{
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
		return static_cast<U64>(__rdtsc());
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
		return static_cast<U64>(__builtin_ia32_rdtsc());
#else
		return static_cast<U64>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
#endif
	}

	inline bool CpuSupportsRdRand() noexcept
	{
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
		static const bool supported = []() noexcept -> bool
		{
			int info[4]{};
			__cpuid(info, 1);
			return (info[2] & (1 << 30)) != 0;
		}();
		return supported;
#else
		return false;
#endif
	}

	// Fast non-blocking seed derived from CPU timestamp counter, high-res clock,
	// atomic call counter, and stack/thread entropy.
	inline U64 CpuClockSeed() noexcept
	{
		static std::atomic<U64> counter{ 0x9E3779B97F4A7C15ULL };
		const U64 seq = counter.fetch_add(0xD1B54A32D192ED03ULL, std::memory_order_relaxed);
		const U64 tsc = ReadCpuClock();
		const U64 hiRes = static_cast<U64>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
		const U64 stackAddr = reinterpret_cast<U64>(&seq);

		U64 h = Hashing::SplitMix64(tsc ^ seq);
		h = Hashing::Combine(h, hiRes);
		h = Hashing::Combine(h, stackAddr);
		return Hashing::SplitMix64(h);
	}

	// Hardware TRNG (CPU RDRAND when supported) with automatic OS CSPRNG fallback.
	inline U32 HardwareU32() noexcept
	{
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
		if (CpuSupportsRdRand())
		{
			U32 val = 0;
			for (U32 attempt = 0; attempt < 8; ++attempt)
			{
				if (_rdrand32_step(&val) != 0)
				{
					return val;
				}
			}
		}
#endif
		try
		{
			thread_local std::random_device rd;
			return static_cast<U32>(rd());
		}
		catch (...)
		{
			return static_cast<U32>(CpuClockSeed() >> 32);
		}
	}

	inline U64 HardwareU64() noexcept
	{
#if defined(_MSC_VER) && defined(_M_X64)
		if (CpuSupportsRdRand())
		{
			U64 val = 0;
			for (U32 attempt = 0; attempt < 8; ++attempt)
			{
				if (_rdrand64_step(&val) != 0)
				{
					return val;
				}
			}
		}
#endif
		const U64 lo = static_cast<U64>(HardwareU32());
		const U64 hi = static_cast<U64>(HardwareU32());
		return (hi << 32) | lo;
	}

	// Combines hardware/OS entropy + CPU clock + atomic counter into a high-entropy 64-bit seed.
	inline U64 TrueSeed64() noexcept
	{
		return Hashing::Combine(HardwareU64(), CpuClockSeed());
	}
} // namespace RandomEntropy

// ============================================================================
// Common Distribution Mixin (CRTP) — Shared by all Seeded & True Generators
// ============================================================================

template<class Derived>
class RandomBase
{
public:
	NH_NODISCARD constexpr U32 NextU32() noexcept
	{
		return static_cast<Derived*>(this)->GenerateU32();
	}

	NH_NODISCARD constexpr U64 NextU64() noexcept
	{
		return static_cast<Derived*>(this)->GenerateU64();
	}

	// Uniform U32 in [0, bound) without modulo bias (Lemire multiply-high rejection).
	NH_NODISCARD constexpr U32 BoundedU32(U32 bound) noexcept
	{
		if (bound <= 1u) { return 0u; }
		U64 product = static_cast<U64>(NextU32()) * static_cast<U64>(bound);
		U32 low = static_cast<U32>(product);
		if (low < bound)
		{
			const U32 threshold = (0u - bound) % bound;
			while (low < threshold)
			{
				product = static_cast<U64>(NextU32()) * static_cast<U64>(bound);
				low = static_cast<U32>(product);
			}
		}
		return static_cast<U32>(product >> 32);
	}

	// Uniform U64 in [0, bound) without modulo bias.
	NH_NODISCARD constexpr U64 BoundedU64(U64 bound) noexcept
	{
		if (bound <= 1ULL) { return 0ULL; }
		const U64 threshold = (0ULL - bound) % bound;
		for (;;)
		{
			const U64 r = NextU64();
			if (r >= threshold) { return r % bound; }
		}
	}

	// Uniform index in [0, count).
	NH_NODISCARD constexpr U64 Index(U64 count) noexcept
	{
		return BoundedU64(count);
	}

	// Uniform inclusive integer ranges [minVal, maxVal].
	NH_NODISCARD constexpr U32 Range(U32 minVal, U32 maxVal) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		const U64 span = static_cast<U64>(maxVal) - static_cast<U64>(minVal) + 1ULL;
		if (span > 0xFFFFFFFFULL) { return NextU32(); }
		return minVal + BoundedU32(static_cast<U32>(span));
	}

	NH_NODISCARD constexpr I32 Range(I32 minVal, I32 maxVal) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		const U64 span = static_cast<U64>(static_cast<I64>(maxVal) - static_cast<I64>(minVal)) + 1ULL;
		if (span > 0xFFFFFFFFULL) { return static_cast<I32>(NextU32()); }
		return static_cast<I32>(static_cast<I64>(minVal) + static_cast<I64>(BoundedU32(static_cast<U32>(span))));
	}

	NH_NODISCARD constexpr I64 Range(I64 minVal, I64 maxVal) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		const U64 diff = static_cast<U64>(maxVal) - static_cast<U64>(minVal);
		if (diff == U64_MAX) { return static_cast<I64>(NextU64()); }
		return static_cast<I64>(static_cast<U64>(minVal) + BoundedU64(diff + 1ULL));
	}

	// Uniform F32 in [0, 1) using exact 24-bit IEEE-754 mantissa.
	NH_NODISCARD constexpr F32 Float01() noexcept
	{
		return static_cast<F32>(NextU32() >> 8) * (1.0f / 16777216.0f);
	}

	// Uniform F32 in [-1, 1].
	NH_NODISCARD constexpr F32 FloatSigned() noexcept
	{
		return static_cast<F32>(static_cast<I32>(NextU32() >> 8) - 8388608) * (1.0f / 8388608.0f);
	}

	// Uniform F64 in [0, 1) using exact 53-bit IEEE-754 mantissa.
	NH_NODISCARD constexpr F64 Double01() noexcept
	{
		return static_cast<F64>(NextU64() >> 11) * (1.0 / 9007199254740992.0);
	}

	NH_NODISCARD constexpr F32 Range(F32 minVal, F32 maxVal) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		return minVal + Float01() * (maxVal - minVal);
	}

	NH_NODISCARD constexpr F64 Range(F64 minVal, F64 maxVal) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		return minVal + Double01() * (maxVal - minVal);
	}

	// Booleans, probabilities, and signs.
	NH_NODISCARD constexpr bool Bool() noexcept
	{
		return (NextU32() & 1u) != 0u;
	}

	NH_NODISCARD constexpr bool Chance(F32 probability) noexcept
	{
		if (probability <= 0.0f) { return false; }
		if (probability >= 1.0f) { return true; }
		return Float01() < probability;
	}

	NH_NODISCARD constexpr F32 Sign() noexcept
	{
		return Bool() ? 1.0f : -1.0f;
	}

	// Angles (Degrees default, radians helper included).
	NH_NODISCARD constexpr F32 AngleDeg() noexcept
	{
		return Float01() * 360.0f;
	}

	NH_NODISCARD constexpr F32 AngleRad() noexcept
	{
		return Float01() * static_cast<F32>(TwoPi);
	}

	// 2D & 3D Geometric distributions.
	NH_NODISCARD constexpr Vector2 OnUnitCircle() noexcept
	{
		const F32 a = AngleRad();
		return { Math::Cos(a), Math::Sin(a) };
	}

	NH_NODISCARD constexpr Vector2 InUnitCircle() noexcept
	{
		const F32 a = AngleRad();
		const F32 r = Math::Sqrt(Float01());
		return { Math::Cos(a) * r, Math::Sin(a) * r };
	}

	NH_NODISCARD constexpr Vector2 InAnnulus(F32 innerRadius, F32 outerRadius) noexcept
	{
		const F32 rMin = Math::Max(0.0f, Math::Min(innerRadius, outerRadius));
		const F32 rMax = Math::Max(rMin, outerRadius);
		const F32 a = AngleRad();
		const F32 r = Math::Sqrt(Math::Lerp(rMin * rMin, rMax * rMax, Float01()));
		return { Math::Cos(a) * r, Math::Sin(a) * r };
	}

	NH_NODISCARD constexpr Vector2 InBox(const Vector2& halfExtents) noexcept
	{
		return { FloatSigned() * halfExtents.x, FloatSigned() * halfExtents.y };
	}

	NH_NODISCARD constexpr Vector2 InAABB(const AABB2D& box) noexcept
	{
		return { Range(box.min.x, box.max.x), Range(box.min.y, box.max.y) };
	}

	NH_NODISCARD constexpr Vector3 OnUnitSphere() noexcept
	{
		const F32 z = FloatSigned();
		const F32 a = AngleRad();
		const F32 r = Math::Sqrt(Math::Max(0.0f, 1.0f - z * z));
		return { r * Math::Cos(a), r * Math::Sin(a), z };
	}

	NH_NODISCARD constexpr Vector3 InUnitSphere() noexcept
	{
		const Vector3 dir = OnUnitSphere();
		const F32 r = Math::Pow(Float01(), 1.0f / 3.0f);
		return dir * r;
	}

	// Statistical distributions.
	NH_NODISCARD constexpr F32 Gaussian(F32 mean = 0.0f, F32 stdDev = 1.0f) noexcept
	{
		F32 u1 = Float01();
		if (u1 < 1e-7f) { u1 = 1e-7f; }
		const F32 u2 = Float01();
		const F32 mag = Math::Sqrt(-2.0f * Math::Log(u1));
		const F32 z0 = mag * Math::Cos(static_cast<F32>(TwoPi) * u2);
		return mean + z0 * stdDev;
	}

	NH_NODISCARD constexpr F32 Exponential(F32 lambda = 1.0f) noexcept
	{
		if (lambda <= 0.0f) { return 0.0f; }
		F32 u = 1.0f - Float01();
		if (u < 1e-7f) { u = 1e-7f; }
		return -Math::Log(u) / lambda;
	}

	NH_NODISCARD constexpr F32 Triangular(F32 minVal, F32 maxVal, F32 mode) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		const F32 m = Math::Clamp(mode, minVal, maxVal);
		const F32 u = Float01();
		const F32 fc = (m - minVal) / (maxVal - minVal);
		if (u < fc)
		{
			return minVal + Math::Sqrt(u * (maxVal - minVal) * (m - minVal));
		}
		return maxVal - Math::Sqrt((1.0f - u) * (maxVal - minVal) * (maxVal - m));
	}

	// Random colors (RGBA Vector4, directly usable with Color).
	NH_NODISCARD constexpr Vector4 ColorRGB(F32 alpha = 1.0f) noexcept
	{
		return { Float01(), Float01(), Float01(), alpha };
	}

	NH_NODISCARD constexpr Vector4 ColorHSV(
		F32 minH = 0.0f, F32 maxH = 360.0f,
		F32 minS = 0.5f, F32 maxS = 1.0f,
		F32 minV = 0.7f, F32 maxV = 1.0f,
		F32 alpha = 1.0f) noexcept
	{
		const F32 h = Math::Mod(Range(minH, maxH), 360.0f);
		const F32 s = Math::Clamp(Range(minS, maxS), 0.0f, 1.0f);
		const F32 v = Math::Clamp(Range(minV, maxV), 0.0f, 1.0f);
		const F32 c = v * s;
		const F32 x = c * (1.0f - Math::Abs(Math::Mod(h / 60.0f, 2.0f) - 1.0f));
		const F32 m = v - c;
		F32 r = 0.0f, g = 0.0f, b = 0.0f;
		if (h < 60.0f)       { r = c; g = x; b = 0.0f; }
		else if (h < 120.0f) { r = x; g = c; b = 0.0f; }
		else if (h < 180.0f) { r = 0.0f; g = c; b = x; }
		else if (h < 240.0f) { r = 0.0f; g = x; b = c; }
		else if (h < 300.0f) { r = x; g = 0.0f; b = c; }
		else                 { r = c; g = 0.0f; b = x; }
		return { r + m, g + m, b + m, alpha };
	}

	// Fisher-Yates in-place shuffle for raw arrays or containers with Data()/Size().
	template<typename T>
	constexpr void Shuffle(T* data, U64 count) noexcept
	{
		if (!data || count <= 1ULL) { return; }
		for (U64 i = count - 1ULL; i > 0ULL; --i)
		{
			const U64 j = BoundedU64(i + 1ULL);
			if (i != j)
			{
				T tmp = Move(data[i]);
				data[i] = Move(data[j]);
				data[j] = Move(tmp);
			}
		}
	}

	template<class Container>
	requires requires(Container& c) { c.Data(); c.Size(); }
	constexpr void Shuffle(Container& container) noexcept
	{
		Shuffle(container.Data(), static_cast<U64>(container.Size()));
	}

	template<class Container>
	requires requires(const Container& c) { c.Data(); c.Size(); }
	NH_NODISCARD constexpr const auto& Pick(const Container& container) noexcept
	{
		ASSERT(container.Size() > 0);
		return container.Data()[BoundedU64(static_cast<U64>(container.Size()))];
	}

	// Weighted index selection (returns U64_MAX if count == 0 or total weight <= 0).
	NH_NODISCARD constexpr U64 WeightedIndex(const F32* weights, U64 count) noexcept
	{
		if (!weights || count == 0ULL) { return U64_MAX; }
		F32 total = 0.0f;
		for (U64 i = 0; i < count; ++i)
		{
			if (weights[i] > 0.0f) { total += weights[i]; }
		}
		if (total <= 0.0f) { return U64_MAX; }

		F32 r = Float01() * total;
		for (U64 i = 0; i < count; ++i)
		{
			const F32 w = (weights[i] > 0.0f) ? weights[i] : 0.0f;
			if (r < w) { return i; }
			r -= w;
		}
		return count - 1ULL;
	}

	template<class Container>
	requires requires(const Container& c) { c.Data(); c.Size(); }
	NH_NODISCARD constexpr U64 WeightedIndex(const Container& weights) noexcept
	{
		return WeightedIndex(weights.Data(), static_cast<U64>(weights.Size()));
	}
};

// ============================================================================
// 1. RandomSplitMix64 — Fast 64-bit state PRNG & Seeder (constexpr)
// ============================================================================

class RandomSplitMix64 : public RandomBase<RandomSplitMix64>
{
public:
	constexpr explicit RandomSplitMix64(U64 seed = 0x9E3779B97F4A7C15ULL) noexcept
		: state(seed)
	{}

	static RandomSplitMix64 FromClock() noexcept { return RandomSplitMix64(RandomEntropy::CpuClockSeed()); }
	static RandomSplitMix64 FromHardware() noexcept { return RandomSplitMix64(RandomEntropy::TrueSeed64()); }

	constexpr void Seed(U64 seed) noexcept { state = seed; }
	NH_NODISCARD constexpr U64 State() const noexcept { return state; }

	NH_NODISCARD constexpr U64 GenerateU64() noexcept
	{
		state += 0x9E3779B97F4A7C15ULL;
		return Hashing::SplitMix64(state);
	}

	NH_NODISCARD constexpr U32 GenerateU32() noexcept
	{
		return static_cast<U32>(GenerateU64() >> 32);
	}

private:
	U64 state = 0x9E3779B97F4A7C15ULL;
};

// ============================================================================
// 2. RandomPCG32 — PCG-XSH-RR 64->32 with Independent Streams (constexpr)
//    Compact 16-byte state, BigCrush-grade, ideal for gameplay & per-entity RNG.
// ============================================================================

class RandomPCG32 : public RandomBase<RandomPCG32>
{
public:
	constexpr explicit RandomPCG32(U64 seed = 0x853C49E6748FEA9BULL, U64 stream = 0xDA3E39CB94B95BDBULL) noexcept
	{
		Seed(seed, stream);
	}

	static RandomPCG32 FromClock() noexcept
	{
		const U64 s0 = RandomEntropy::CpuClockSeed();
		return RandomPCG32(s0, Hashing::SplitMix64(s0 ^ 0xA24BAED4963EE407ULL));
	}

	static RandomPCG32 FromHardware() noexcept
	{
		return RandomPCG32(RandomEntropy::TrueSeed64(), RandomEntropy::TrueSeed64());
	}

	constexpr void Seed(U64 initState, U64 initSeq = 0xDA3E39CB94B95BDBULL) noexcept
	{
		state = 0ULL;
		inc = (initSeq << 1ULL) | 1ULL;
		(void)GenerateU32();
		state += initState;
		(void)GenerateU32();
	}

	NH_NODISCARD constexpr U32 GenerateU32() noexcept
	{
		const U64 oldState = state;
		state = oldState * 6364136223846793005ULL + inc;
		const U32 xorShifted = static_cast<U32>(((oldState >> 18u) ^ oldState) >> 27u);
		const U32 rot = static_cast<U32>(oldState >> 59u);
		return std::rotr(xorShifted, static_cast<I32>(rot));
	}

	NH_NODISCARD constexpr U64 GenerateU64() noexcept
	{
		const U64 hi = static_cast<U64>(GenerateU32());
		const U64 lo = static_cast<U64>(GenerateU32());
		return (hi << 32) | lo;
	}

	constexpr void Advance(U64 delta) noexcept
	{
		U64 accMult = 1ULL;
		U64 accPlus = 0ULL;
		U64 curMult = 6364136223846793005ULL;
		U64 curPlus = inc;
		while (delta > 0ULL)
		{
			if ((delta & 1ULL) != 0ULL)
			{
				accMult *= curMult;
				accPlus = accPlus * curMult + curPlus;
			}
			curPlus = (curMult + 1ULL) * curPlus;
			curMult *= curMult;
			delta >>= 1ULL;
		}
		state = accMult * state + accPlus;
	}

	NH_NODISCARD constexpr U64 State() const noexcept { return state; }
	NH_NODISCARD constexpr U64 Stream() const noexcept { return inc >> 1ULL; }

private:
	U64 state = 0ULL;
	U64 inc = 1ULL;
};

// ============================================================================
// 3. RandomXoshiro256 — xoshiro256** (2^256-1 period, Jumpable, constexpr)
//    Fastest high-period 64-bit PRNG, ideal for parallel jobs & default engine RNG.
// ============================================================================

class RandomXoshiro256 : public RandomBase<RandomXoshiro256>
{
public:
	constexpr explicit RandomXoshiro256(U64 seed = 0x243F6A8885A308D3ULL) noexcept
	{
		Seed(seed);
	}

	static RandomXoshiro256 FromClock() noexcept { return RandomXoshiro256(RandomEntropy::CpuClockSeed()); }
	static RandomXoshiro256 FromHardware() noexcept
	{
		RandomXoshiro256 rng;
		rng.s[0] = RandomEntropy::TrueSeed64();
		rng.s[1] = RandomEntropy::TrueSeed64();
		rng.s[2] = RandomEntropy::TrueSeed64();
		rng.s[3] = RandomEntropy::TrueSeed64();
		if ((rng.s[0] | rng.s[1] | rng.s[2] | rng.s[3]) == 0ULL) { rng.Seed(1ULL); }
		return rng;
	}

	constexpr void Seed(U64 seed) noexcept
	{
		RandomSplitMix64 sm(seed);
		s[0] = sm.GenerateU64();
		s[1] = sm.GenerateU64();
		s[2] = sm.GenerateU64();
		s[3] = sm.GenerateU64();
		if ((s[0] | s[1] | s[2] | s[3]) == 0ULL) { s[0] = 0x9E3779B97F4A7C15ULL; }
	}

	NH_NODISCARD constexpr U64 GenerateU64() noexcept
	{
		const U64 result = std::rotl(s[1] * 5ULL, 7) * 9ULL;
		const U64 t = s[1] << 17;

		s[2] ^= s[0];
		s[3] ^= s[1];
		s[1] ^= s[2];
		s[0] ^= s[3];

		s[2] ^= t;
		s[3] = std::rotl(s[3], 45);
		return result;
	}

	NH_NODISCARD constexpr U32 GenerateU32() noexcept
	{
		return static_cast<U32>(GenerateU64() >> 32);
	}

	// Advances state by 2^128 calls — creates non-overlapping streams for worker threads.
	constexpr void Jump() noexcept
	{
		constexpr U64 kJump[4] = {
			0x180EC6D33CFD0ABAULL, 0xD5A61266F0C9392CULL,
			0xA9582618E03FC9AAULL, 0x39ABDC4529B1661CULL
		};
		U64 s0 = 0, s1 = 0, s2 = 0, s3 = 0;
		for (U32 i = 0; i < 4; ++i)
		{
			for (U32 b = 0; b < 64; ++b)
			{
				if ((kJump[i] & (1ULL << b)) != 0ULL)
				{
					s0 ^= s[0]; s1 ^= s[1]; s2 ^= s[2]; s3 ^= s[3];
				}
				(void)GenerateU64();
			}
		}
		s[0] = s0; s[1] = s1; s[2] = s2; s[3] = s3;
	}

	// Advances state by 2^192 calls — creates non-overlapping streams across processes/runs.
	constexpr void LongJump() noexcept
	{
		constexpr U64 kLongJump[4] = {
			0x76E15D3EFEFDCBBFULL, 0xC5004E441C522FB3ULL,
			0x77710069854EE241ULL, 0x39109BB02ACBE635ULL
		};
		U64 s0 = 0, s1 = 0, s2 = 0, s3 = 0;
		for (U32 i = 0; i < 4; ++i)
		{
			for (U32 b = 0; b < 64; ++b)
			{
				if ((kLongJump[i] & (1ULL << b)) != 0ULL)
				{
					s0 ^= s[0]; s1 ^= s[1]; s2 ^= s[2]; s3 ^= s[3];
				}
				(void)GenerateU64();
			}
		}
		s[0] = s0; s[1] = s1; s[2] = s2; s[3] = s3;
	}

private:
	U64 s[4]{};
};

// ============================================================================
// 4. TrueRandom — Non-Deterministic Entropy Generator (RDRAND / OS + CPU Clock)
// ============================================================================

class TrueRandom : public RandomBase<TrueRandom>
{
public:
	NH_NODISCARD U32 GenerateU32() noexcept
	{
		return RandomEntropy::HardwareU32() ^ static_cast<U32>(RandomEntropy::CpuClockSeed() >> 32);
	}

	NH_NODISCARD U64 GenerateU64() noexcept
	{
		return RandomEntropy::TrueSeed64();
	}
};

// ============================================================================
// 5. Random — Unified Global Facade (Thread-Local PRNG, True Random, Stateless)
// ============================================================================

class Random
{
public:
	// Thread-local Xoshiro256 stream, automatically seeded from CPU clock + hardware entropy.
	static RandomXoshiro256& Global() noexcept
	{
		thread_local RandomXoshiro256 instance = RandomXoshiro256::FromHardware();
		return instance;
	}

	static void Seed(U64 seed) noexcept { Global().Seed(seed); }
	static void SeedFromClock() noexcept { Global().Seed(RandomEntropy::CpuClockSeed()); }
	static void SeedFromHardware() noexcept { Global() = RandomXoshiro256::FromHardware(); }

	// Fast thread-local PRNG shortcuts
	NH_NODISCARD static U32 NextU32() noexcept { return Global().NextU32(); }
	NH_NODISCARD static U64 NextU64() noexcept { return Global().NextU64(); }
	NH_NODISCARD static U64 Index(U64 count) noexcept { return Global().Index(count); }
	NH_NODISCARD static U32 Range(U32 minVal, U32 maxVal) noexcept { return Global().Range(minVal, maxVal); }
	NH_NODISCARD static I32 Range(I32 minVal, I32 maxVal) noexcept { return Global().Range(minVal, maxVal); }
	NH_NODISCARD static I64 Range(I64 minVal, I64 maxVal) noexcept { return Global().Range(minVal, maxVal); }
	NH_NODISCARD static F32 Float01() noexcept { return Global().Float01(); }
	NH_NODISCARD static F32 FloatSigned() noexcept { return Global().FloatSigned(); }
	NH_NODISCARD static F64 Double01() noexcept { return Global().Double01(); }
	NH_NODISCARD static F32 Range(F32 minVal, F32 maxVal) noexcept { return Global().Range(minVal, maxVal); }
	NH_NODISCARD static F64 Range(F64 minVal, F64 maxVal) noexcept { return Global().Range(minVal, maxVal); }
	NH_NODISCARD static bool Bool() noexcept { return Global().Bool(); }
	NH_NODISCARD static bool Chance(F32 probability) noexcept { return Global().Chance(probability); }
	NH_NODISCARD static F32 Sign() noexcept { return Global().Sign(); }
	NH_NODISCARD static F32 AngleDeg() noexcept { return Global().AngleDeg(); }
	NH_NODISCARD static F32 AngleRad() noexcept { return Global().AngleRad(); }
	NH_NODISCARD static Vector2 OnUnitCircle() noexcept { return Global().OnUnitCircle(); }
	NH_NODISCARD static Vector2 InUnitCircle() noexcept { return Global().InUnitCircle(); }
	NH_NODISCARD static Vector2 InAnnulus(F32 innerR, F32 outerR) noexcept { return Global().InAnnulus(innerR, outerR); }
	NH_NODISCARD static Vector2 InBox(const Vector2& halfExtents) noexcept { return Global().InBox(halfExtents); }
	NH_NODISCARD static Vector2 InAABB(const AABB2D& box) noexcept { return Global().InAABB(box); }
	NH_NODISCARD static Vector3 OnUnitSphere() noexcept { return Global().OnUnitSphere(); }
	NH_NODISCARD static Vector3 InUnitSphere() noexcept { return Global().InUnitSphere(); }
	NH_NODISCARD static F32 Gaussian(F32 mean = 0.0f, F32 stdDev = 1.0f) noexcept { return Global().Gaussian(mean, stdDev); }
	NH_NODISCARD static F32 Exponential(F32 lambda = 1.0f) noexcept { return Global().Exponential(lambda); }
	NH_NODISCARD static F32 Triangular(F32 minVal, F32 maxVal, F32 mode) noexcept { return Global().Triangular(minVal, maxVal, mode); }
	NH_NODISCARD static Vector4 ColorRGB(F32 alpha = 1.0f) noexcept { return Global().ColorRGB(alpha); }
	NH_NODISCARD static Vector4 ColorHSV(
		F32 minH = 0.0f, F32 maxH = 360.0f,
		F32 minS = 0.5f, F32 maxS = 1.0f,
		F32 minV = 0.7f, F32 maxV = 1.0f,
		F32 alpha = 1.0f) noexcept
	{
		return Global().ColorHSV(minH, maxH, minS, maxS, minV, maxV, alpha);
	}

	template<class Container>
	requires requires(Container& c) { c.Data(); c.Size(); }
	static void Shuffle(Container& container) noexcept { Global().Shuffle(container); }

	template<class Container>
	requires requires(const Container& c) { c.Data(); c.Size(); }
	NH_NODISCARD static const auto& Pick(const Container& container) noexcept { return Global().Pick(container); }

	template<class Container>
	requires requires(const Container& c) { c.Data(); c.Size(); }
	NH_NODISCARD static U64 WeightedIndex(const Container& weights) noexcept { return Global().WeightedIndex(weights); }

	// True / Entropy-backed randomness shortcuts (CPU clock + RDRAND / OS CSPRNG)
	NH_NODISCARD static U64 CpuClockSeed() noexcept { return RandomEntropy::CpuClockSeed(); }
	NH_NODISCARD static U64 TrueSeed64() noexcept { return RandomEntropy::TrueSeed64(); }
	NH_NODISCARD static U32 TrueU32() noexcept { TrueRandom tr; return tr.NextU32(); }
	NH_NODISCARD static U64 TrueU64() noexcept { TrueRandom tr; return tr.NextU64(); }
	NH_NODISCARD static F32 TrueFloat01() noexcept { TrueRandom tr; return tr.Float01(); }
	NH_NODISCARD static F32 TrueFloatSigned() noexcept { TrueRandom tr; return tr.FloatSigned(); }
	NH_NODISCARD static I32 TrueRange(I32 minVal, I32 maxVal) noexcept { TrueRandom tr; return tr.Range(minVal, maxVal); }
	NH_NODISCARD static F32 TrueRange(F32 minVal, F32 maxVal) noexcept { TrueRandom tr; return tr.Range(minVal, maxVal); }

	// Stateless position/index-based deterministic RNG (100% constexpr — great for replays & worldgen)
	NH_NODISCARD static constexpr U32 StatelessU32(I32 index, U32 seed = 0) noexcept
	{
		return Hashing::Mix32(static_cast<U32>(index) ^ Hashing::Mix32(seed + 0x9E3779B9u));
	}

	NH_NODISCARD static constexpr U32 StatelessU32(I32 x, I32 y, U32 seed = 0) noexcept
	{
		return Hashing::Mix32(static_cast<U32>(x) ^ Hashing::Mix32(static_cast<U32>(y) ^ Hashing::Mix32(seed + 0x9E3779B9u)));
	}

	NH_NODISCARD static constexpr U32 StatelessU32(I32 x, I32 y, I32 z, U32 seed = 0) noexcept
	{
		return Hashing::Mix32(
			static_cast<U32>(x) ^
			Hashing::Mix32(static_cast<U32>(y) ^
			Hashing::Mix32(static_cast<U32>(z) ^ Hashing::Mix32(seed + 0x9E3779B9u))));
	}

	NH_NODISCARD static constexpr F32 StatelessFloat01(I32 index, U32 seed = 0) noexcept
	{
		return static_cast<F32>(StatelessU32(index, seed) >> 8) * (1.0f / 16777216.0f);
	}

	NH_NODISCARD static constexpr F32 StatelessFloat01(I32 x, I32 y, U32 seed = 0) noexcept
	{
		return static_cast<F32>(StatelessU32(x, y, seed) >> 8) * (1.0f / 16777216.0f);
	}

	NH_NODISCARD static constexpr F32 StatelessFloat01(I32 x, I32 y, I32 z, U32 seed = 0) noexcept
	{
		return static_cast<F32>(StatelessU32(x, y, z, seed) >> 8) * (1.0f / 16777216.0f);
	}

	NH_NODISCARD static constexpr F32 StatelessRange(I32 index, F32 minVal, F32 maxVal, U32 seed = 0) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		return minVal + StatelessFloat01(index, seed) * (maxVal - minVal);
	}

	NH_NODISCARD static constexpr I32 StatelessRange(I32 index, I32 minVal, I32 maxVal, U32 seed = 0) noexcept
	{
		if (maxVal <= minVal) { return minVal; }
		const U64 span = static_cast<U64>(static_cast<I64>(maxVal) - static_cast<I64>(minVal)) + 1ULL;
		return static_cast<I32>(static_cast<I64>(minVal) + static_cast<I64>(StatelessU32(index, seed) % span));
	}

	STATIC_CLASS(Random);
};

// ============================================================================
// Compile-Time Constexpr Verification (Seeded PRNGs & Stateless RNG)
// ============================================================================
namespace RandomDetail
{
	consteval bool VerifyConstexprRandom() noexcept
	{
		// Determinism & range checks for PCG32
		RandomPCG32 a(12345ULL, 1ULL);
		RandomPCG32 b(12345ULL, 1ULL);
		const U32 v0 = a.NextU32();
		const U32 v1 = b.NextU32();
		if (v0 != v1) { return false; }

		const F32 f0 = a.Float01();
		if (f0 < 0.0f || f0 >= 1.0f) { return false; }

		const I32 r0 = a.Range(-10, 10);
		if (r0 < -10 || r0 > 10) { return false; }

		// Xoshiro256 determinism & Jump
		RandomXoshiro256 x0(999ULL);
		RandomXoshiro256 x1(999ULL);
		if (x0.NextU64() != x1.NextU64()) { return false; }
		x1.Jump();
		if (x0.NextU64() == x1.NextU64()) { return false; }

		// SplitMix64 & Stateless RNG
		RandomSplitMix64 sm(42ULL);
		const F32 sf = sm.FloatSigned();
		if (sf < -1.0f || sf > 1.0f) { return false; }

		const F32 st = Random::StatelessFloat01(7, 13, 42u);
		if (st < 0.0f || st >= 1.0f) { return false; }

		return true;
	}

	static_assert(VerifyConstexprRandom(), "Constexpr Random verification failed");
}
