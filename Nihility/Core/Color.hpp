#pragma once

#include "Defines.hpp"
#include "Math/MathLib.hpp"

struct NH_API Color
{
public:
	constexpr Color() noexcept = default;
	constexpr Color(F32 red, F32 green, F32 blue, F32 alpha = 1.0f) noexcept :
		r(Math::Clamp(red, 0.0f, 1.0f)),
		g(Math::Clamp(green, 0.0f, 1.0f)),
		b(Math::Clamp(blue, 0.0f, 1.0f)),
		a(Math::Clamp(alpha, 0.0f, 1.0f))
	{}

	constexpr Vector4 ToVec4() const noexcept { return { r, g, b, a }; }
	constexpr operator Vector4() const noexcept { return { r, g, b, a }; }

	static constexpr Color FromHSV(F32 h, F32 s, F32 v, F32 alpha = 1.0f) noexcept
	{
		Color out(0.0f, 0.0f, 0.0f, alpha);
		s = Math::Clamp(s, 0.0f, 1.0f);
		v = Math::Clamp(v, 0.0f, 1.0f);

		if (s <= 0.0f) { return Color(v, v, v, alpha); }

		h = Math::Mod(h, 360.0f);
		if (h < 0.0f) { h += 360.0f; }
		h /= 60.0f;

		I32 i = static_cast<I32>(Math::Floor(h));
		F32 f = h - static_cast<F32>(i);
		F32 p = v * (1.0f - s);
		F32 q = v * (1.0f - s * f);
		F32 t = v * (1.0f - s * (1.0f - f));

		switch (i)
		{
		case 0: { out.r = v; out.g = t; out.b = p; } break;
		case 1: { out.r = q; out.g = v; out.b = p; } break;
		case 2: { out.r = p; out.g = v; out.b = t; } break;
		case 3: { out.r = p; out.g = q; out.b = v; } break;
		case 4: { out.r = t; out.g = p; out.b = v; } break;
		default: { out.r = v; out.g = p; out.b = q; } break;
		}

		return out;
	}

	static constexpr Color FromHSV(const Vector4& hsv) noexcept
	{
		return FromHSV(hsv.x, hsv.y, hsv.z, hsv.w);
	}

	constexpr Vector4 ToHSV() const noexcept
	{
		Vector4 hsv{};
		hsv.w = a;

		F32 minVal = Math::Min(r, g, b);
		F32 maxVal = Math::Max(r, g, b);
		F32 delta = maxVal - minVal;

		hsv.z = maxVal;

		if (delta < 0.00001f)
		{
			hsv.x = 0.0f;
			hsv.y = 0.0f;
			return hsv;
		}

		hsv.y = maxVal > 0.0f ? (delta / maxVal) : 0.0f;

		if (r >= maxVal) { hsv.x = (g - b) / delta; }
		else if (g >= maxVal) { hsv.x = 2.0f + (b - r) / delta; }
		else { hsv.x = 4.0f + (r - g) / delta; }

		hsv.x *= 60.0f;
		if (hsv.x < 0.0f) { hsv.x += 360.0f; }

		return hsv;
	}

	constexpr Color MultiplySaturation(F32 percentMultiplier) const noexcept
	{
		Vector4 hsv = ToHSV();
		hsv.y *= percentMultiplier;
		return FromHSV(hsv);
	}

	constexpr Color MultiplyValue(F32 percentMultiplier) const noexcept
	{
		Vector4 hsv = ToHSV();
		hsv.z *= percentMultiplier;
		return FromHSV(hsv);
	}

	constexpr F32 PerceivedBrightness() const noexcept
	{
		return Math::Sqrt(0.299f * r * r + 0.587f * g * g + 0.114f * b * b);
	}

	constexpr Color GetContrastTextColor() const noexcept
	{
		return PerceivedBrightness() > 0.65f ? Color(0.0f, 0.0f, 0.0f, 1.0f) : Color(1.0f, 1.0f, 1.0f, 1.0f);
	}

	static constexpr Color Lerp(const Color& a, const Color& b, F32 t) noexcept
	{
		Vector4 hsvA = a.ToHSV();
		Vector4 hsvB = b.ToHSV();

		F32 diff = hsvB.x - hsvA.x;
		if (diff > 180.0f) { hsvA.x += 360.0f; }
		else if (diff < -180.0f) { hsvB.x += 360.0f; }

		F32 h = Math::Mod(Math::Lerp(hsvA.x, hsvB.x, t), 360.0f);
		F32 s = Math::Lerp(hsvA.y, hsvB.y, t);
		F32 v = Math::Lerp(hsvA.z, hsvB.z, t);
		F32 alpha = Math::Lerp(a.a, b.a, t);

		return FromHSV(h, s, v, alpha);
	}

	F32 r = 0.0f;
	F32 g = 0.0f;
	F32 b = 0.0f;
	F32 a = 1.0f;
};