#pragma once

#include "Defines.hpp"
#include <cmath>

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

namespace Easing
{
	inline F32 OutBounceEval(F32 t)
	{
		constexpr F32 n1 = 7.5625f;
		constexpr F32 d1 = 2.75f;
		if (t < 1.0f / d1)
		{
			return n1 * t * t;
		}
		if (t < 2.0f / d1)
		{
			t -= 1.5f / d1;
			return n1 * t * t + 0.75f;
		}
		if (t < 2.5f / d1)
		{
			t -= 2.25f / d1;
			return n1 * t * t + 0.9375f;
		}
		t -= 2.625f / d1;
		return n1 * t * t + 0.984375f;
	}

	inline F32 Evaluate(Ease ease, F32 t)
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }

		constexpr F32 Pi = 3.14159265359f;
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c2 = c1 * 1.525f;
		constexpr F32 c3 = c1 + 1.0f;
		constexpr F32 c4 = (2.0f * Pi) / 3.0f;
		constexpr F32 c5 = (2.0f * Pi) / 4.5f;

		switch (ease)
		{
		case Ease::Linear:
			return t;
		case Ease::Smoothstep:
			return t * t * (3.0f - 2.0f * t);

		case Ease::InQuad:
			return t * t;
		case Ease::OutQuad:
			return 1.0f - (1.0f - t) * (1.0f - t);
		case Ease::InOutQuad:
			return (t < 0.5f) ? (2.0f * t * t) : (1.0f - (-2.0f * t + 2.0f) * (-2.0f * t + 2.0f) * 0.5f);

		case Ease::InCubic:
			return t * t * t;
		case Ease::OutCubic:
		{
			const F32 u = 1.0f - t;
			return 1.0f - u * u * u;
		}
		case Ease::InOutCubic:
		{
			const F32 u = -2.0f * t + 2.0f;
			return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - (u * u * u) * 0.5f);
		}

		case Ease::InQuart:
			return t * t * t * t;
		case Ease::OutQuart:
		{
			const F32 u = 1.0f - t;
			return 1.0f - u * u * u * u;
		}
		case Ease::InOutQuart:
		{
			const F32 u = -2.0f * t + 2.0f;
			return (t < 0.5f) ? (8.0f * t * t * t * t) : (1.0f - (u * u * u * u) * 0.5f);
		}

		case Ease::InSine:
			return 1.0f - std::cos((t * Pi) * 0.5f);
		case Ease::OutSine:
			return std::sin((t * Pi) * 0.5f);
		case Ease::InOutSine:
			return 0.5f * (1.0f - std::cos(Pi * t));

		case Ease::InExpo:
			return std::pow(2.0f, 10.0f * t - 10.0f);
		case Ease::OutExpo:
			return 1.0f - std::pow(2.0f, -10.0f * t);
		case Ease::InOutExpo:
			return (t < 0.5f)
				? (std::pow(2.0f, 20.0f * t - 10.0f) * 0.5f)
				: ((2.0f - std::pow(2.0f, -20.0f * t + 10.0f)) * 0.5f);

		case Ease::InCirc:
			return 1.0f - std::sqrt(1.0f - t * t);
		case Ease::OutCirc:
		{
			const F32 u = t - 1.0f;
			return std::sqrt(1.0f - u * u);
		}
		case Ease::InOutCirc:
			return (t < 0.5f)
				? ((1.0f - std::sqrt(1.0f - (2.0f * t) * (2.0f * t))) * 0.5f)
				: ((std::sqrt(1.0f - (-2.0f * t + 2.0f) * (-2.0f * t + 2.0f)) + 1.0f) * 0.5f);

		case Ease::InBack:
			return c3 * t * t * t - c1 * t * t;
		case Ease::OutBack:
		{
			const F32 u = t - 1.0f;
			return 1.0f + c3 * u * u * u + c1 * u * u;
		}
		case Ease::InOutBack:
		{
			if (t < 0.5f)
			{
				const F32 u = 2.0f * t;
				return ((u * u) * ((c2 + 1.0f) * u - c2)) * 0.5f;
			}
			const F32 u = 2.0f * t - 2.0f;
			return ((u * u) * ((c2 + 1.0f) * u + c2) + 2.0f) * 0.5f;
		}

		case Ease::InElastic:
			return -std::pow(2.0f, 10.0f * t - 10.0f) * std::sin((t * 10.0f - 10.75f) * c4);
		case Ease::OutElastic:
			return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4) + 1.0f;
		case Ease::InOutElastic:
			return (t < 0.5f)
				? (-(std::pow(2.0f, 20.0f * t - 10.0f) * std::sin((20.0f * t - 11.125f) * c5)) * 0.5f)
				: ((std::pow(2.0f, -20.0f * t + 10.0f) * std::sin((20.0f * t - 11.125f) * c5)) * 0.5f + 1.0f);

		case Ease::InBounce:
			return 1.0f - OutBounceEval(1.0f - t);
		case Ease::OutBounce:
			return OutBounceEval(t);
		case Ease::InOutBounce:
			return (t < 0.5f)
				? ((1.0f - OutBounceEval(1.0f - 2.0f * t)) * 0.5f)
				: ((1.0f + OutBounceEval(2.0f * t - 1.0f)) * 0.5f);

		default:
			return t;
		}
	}
}

