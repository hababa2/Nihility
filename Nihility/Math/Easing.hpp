#pragma once

#include "Math.hpp"

enum class Ease : U8
{
	Linear = 0,
	Smoothstep,

	InQuad,
	OutQuad,
	InOutQuad,

	InCubic,
	OutCubic,
	InOutCubic,

	InQuart,
	OutQuart,
	InOutQuart,

	InSine,
	OutSine,
	InOutSine,

	InExpo,
	OutExpo,
	InOutExpo,

	InCirc,
	OutCirc,
	InOutCirc,

	InBack,
	OutBack,
	InOutBack,

	InElastic,
	OutElastic,
	InOutElastic,

	InBounce,
	OutBounce,
	InOutBounce
};

// ============================================================================
// Constexpr Easing Functions (t in [0, 1])
// ============================================================================

class Easing
{
public:
	NH_NODISCARD static constexpr F32 Linear(F32 t) noexcept { return t; }
	NH_NODISCARD static constexpr F32 Smoothstep(F32 t) noexcept { return t * t * (3.0f - 2.0f * t); }

	NH_NODISCARD static constexpr F32 InQuad(F32 t) noexcept { return t * t; }
	NH_NODISCARD static constexpr F32 OutQuad(F32 t) noexcept { return 1.0f - (1.0f - t) * (1.0f - t); }
	NH_NODISCARD static constexpr F32 InOutQuad(F32 t) noexcept
	{
		return (t < 0.5f) ? (2.0f * t * t) : (1.0f - (-2.0f * t + 2.0f) * (-2.0f * t + 2.0f) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 InCubic(F32 t) noexcept { return t * t * t; }
	NH_NODISCARD static constexpr F32 OutCubic(F32 t) noexcept { const F32 inv = 1.0f - t; return 1.0f - inv * inv * inv; }
	NH_NODISCARD static constexpr F32 InOutCubic(F32 t) noexcept
	{
		const F32 u = -2.0f * t + 2.0f;
		return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - (u * u * u) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 InQuart(F32 t) noexcept { return t * t * t * t; }
	NH_NODISCARD static constexpr F32 OutQuart(F32 t) noexcept { const F32 inv = 1.0f - t; return 1.0f - inv * inv * inv * inv; }
	NH_NODISCARD static constexpr F32 InOutQuart(F32 t) noexcept
	{
		const F32 u = -2.0f * t + 2.0f;
		return (t < 0.5f) ? (8.0f * t * t * t * t) : (1.0f - (u * u * u * u) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 InQuint(F32 t) noexcept { return t * t * t * t * t; }
	NH_NODISCARD static constexpr F32 OutQuint(F32 t) noexcept { const F32 inv = 1.0f - t; return 1.0f - inv * inv * inv * inv * inv; }
	NH_NODISCARD static constexpr F32 InOutQuint(F32 t) noexcept
	{
		const F32 u = -2.0f * t + 2.0f;
		return (t < 0.5f) ? (16.0f * t * t * t * t * t) : (1.0f - (u * u * u * u * u) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 InSine(F32 t) noexcept { return 1.0f - Math::Cos(t * static_cast<F32>(HalfPi)); }
	NH_NODISCARD static constexpr F32 OutSine(F32 t) noexcept { return Math::Sin(t * static_cast<F32>(HalfPi)); }
	NH_NODISCARD static constexpr F32 InOutSine(F32 t) noexcept { return 0.5f * (1.0f - Math::Cos(static_cast<F32>(Pi) * t)); }

	NH_NODISCARD static constexpr F32 InExpo(F32 t) noexcept { return (t <= 0.0f) ? 0.0f : Math::Pow(2.0f, 10.0f * t - 10.0f); }
	NH_NODISCARD static constexpr F32 OutExpo(F32 t) noexcept { return (t >= 1.0f) ? 1.0f : (1.0f - Math::Pow(2.0f, -10.0f * t)); }
	NH_NODISCARD static constexpr F32 InOutExpo(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		return (t < 0.5f)
			? (Math::Pow(2.0f, 20.0f * t - 10.0f) * 0.5f)
			: ((2.0f - Math::Pow(2.0f, -20.0f * t + 10.0f)) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 InCirc(F32 t) noexcept { return 1.0f - Math::Sqrt(Math::Max(0.0f, 1.0f - t * t)); }
	NH_NODISCARD static constexpr F32 OutCirc(F32 t) noexcept { const F32 v = t - 1.0f; return Math::Sqrt(Math::Max(0.0f, 1.0f - v * v)); }
	NH_NODISCARD static constexpr F32 InOutCirc(F32 t) noexcept
	{
		if (t < 0.5f) { return (1.0f - Math::Sqrt(Math::Max(0.0f, 1.0f - 4.0f * t * t))) * 0.5f; }
		const F32 v = -2.0f * t + 2.0f;
		return (Math::Sqrt(Math::Max(0.0f, 1.0f - v * v)) + 1.0f) * 0.5f;
	}

	NH_NODISCARD static constexpr F32 InBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c3 = c1 + 1.0f;
		return c3 * t * t * t - c1 * t * t;
	}

	NH_NODISCARD static constexpr F32 OutBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c3 = c1 + 1.0f;
		const F32 v = t - 1.0f;
		return 1.0f + c3 * v * v * v + c1 * v * v;
	}

	NH_NODISCARD static constexpr F32 InOutBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c2 = c1 * 1.525f;
		if (t < 0.5f)
		{
			const F32 s = 2.0f * t;
			return (s * s * ((c2 + 1.0f) * s - c2)) * 0.5f;
		}
		const F32 s = 2.0f * t - 2.0f;
		return (s * s * ((c2 + 1.0f) * s + c2) + 2.0f) * 0.5f;
	}

	NH_NODISCARD static constexpr F32 InElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c4 = static_cast<F32>(TwoPi / 3.0);
		return -Math::Pow(2.0f, 10.0f * t - 10.0f) * Math::Sin((t * 10.0f - 10.75f) * c4);
	}

	NH_NODISCARD static constexpr F32 OutElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c4 = static_cast<F32>(TwoPi / 3.0);
		return Math::Pow(2.0f, -10.0f * t) * Math::Sin((t * 10.0f - 0.75f) * c4) + 1.0f;
	}

	NH_NODISCARD static constexpr F32 InOutElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c5 = static_cast<F32>(TwoPi / 4.5);
		return (t < 0.5f)
			? (-(Math::Pow(2.0f, 20.0f * t - 10.0f) * Math::Sin((20.0f * t - 11.125f) * c5)) * 0.5f)
			: ((Math::Pow(2.0f, -20.0f * t + 10.0f) * Math::Sin((20.0f * t - 11.125f) * c5)) * 0.5f + 1.0f);
	}

	NH_NODISCARD static constexpr F32 OutBounce(F32 t) noexcept
	{
		constexpr F32 n1 = 7.5625f;
		constexpr F32 d1 = 2.75f;
		if (t < 1.0f / d1) { return n1 * t * t; }
		if (t < 2.0f / d1) { t -= 1.5f / d1; return n1 * t * t + 0.75f; }
		if (t < 2.5f / d1) { t -= 2.25f / d1; return n1 * t * t + 0.9375f; }
		t -= 2.625f / d1;
		return n1 * t * t + 0.984375f;
	}

	NH_NODISCARD static constexpr F32 InBounce(F32 t) noexcept { return 1.0f - OutBounce(1.0f - t); }

	NH_NODISCARD static constexpr F32 InOutBounce(F32 t) noexcept
	{
		return (t < 0.5f)
			? ((1.0f - OutBounce(1.0f - 2.0f * t)) * 0.5f)
			: ((1.0f + OutBounce(2.0f * t - 1.0f)) * 0.5f);
	}

	NH_NODISCARD static constexpr F32 Evaluate(Ease ease, F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }

		switch (ease)
		{
		case Ease::Linear:       return Linear(t);
		case Ease::Smoothstep:   return Smoothstep(t);
		case Ease::InQuad:       return InQuad(t);
		case Ease::OutQuad:      return OutQuad(t);
		case Ease::InOutQuad:    return InOutQuad(t);
		case Ease::InCubic:      return InCubic(t);
		case Ease::OutCubic:     return OutCubic(t);
		case Ease::InOutCubic:   return InOutCubic(t);
		case Ease::InQuart:      return InQuart(t);
		case Ease::OutQuart:     return OutQuart(t);
		case Ease::InOutQuart:   return InOutQuart(t);
		case Ease::InSine:       return InSine(t);
		case Ease::OutSine:      return OutSine(t);
		case Ease::InOutSine:    return InOutSine(t);
		case Ease::InExpo:       return InExpo(t);
		case Ease::OutExpo:      return OutExpo(t);
		case Ease::InOutExpo:    return InOutExpo(t);
		case Ease::InCirc:       return InCirc(t);
		case Ease::OutCirc:      return OutCirc(t);
		case Ease::InOutCirc:    return InOutCirc(t);
		case Ease::InBack:       return InBack(t);
		case Ease::OutBack:      return OutBack(t);
		case Ease::InOutBack:    return InOutBack(t);
		case Ease::InElastic:    return InElastic(t);
		case Ease::OutElastic:   return OutElastic(t);
		case Ease::InOutElastic: return InOutElastic(t);
		case Ease::InBounce:     return InBounce(t);
		case Ease::OutBounce:    return OutBounce(t);
		case Ease::InOutBounce:  return InOutBounce(t);
		default:                 return t;
		}
	}

private:
	STATIC_CLASS(Easing);
};
