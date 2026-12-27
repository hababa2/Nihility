#pragma once

#include "Defines.hpp"
#include "TypeTraits.hpp"

#include <cmath>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

static constexpr inline F64 E = 2.71828182845904523536;
static constexpr inline F64 Pi = 3.14159265358979323846;
static constexpr inline F64 Phi = 1.61803398874989484820;
static constexpr inline F64 LogTwo = 0.69314718055994530942;
static constexpr inline F64 LogTen = 2.30258509299404568402;
static constexpr inline F64 TwoPi = Pi * 2.0;
static constexpr inline F64 HalfPi = Pi * 0.5;
static constexpr inline F64 QuarterPi = Pi * 0.25;
static constexpr inline F64 PiReciprocal = 1.0 / Pi;
static constexpr inline F64 TwoPiReciprocal = 1.0 / TwoPi;
static constexpr inline F64 SqrtTwo = 1.41421356237309504880;
static constexpr inline F64 SqrtTwoReciprocal = 1.0 / SqrtTwo;
static constexpr inline F64 DegToRad = Pi / 180.0;
static constexpr inline F64 RadToDeg = 180.0 / Pi;
static constexpr inline F64 OneThird = 1.0 / 3.0;
static constexpr inline F64 TwoThirds = 2.0 / 3.0;

namespace MathDetail
{
	constexpr F64 ConstexprAbs(F64 x) noexcept { return x < 0.0 ? -x : x; }

	constexpr F64 ConstexprFloor(F64 x) noexcept
	{
		if (x >= Traits<F64>::MaxPrecision || x <= -Traits<F64>::MaxPrecision) { return x; }
		I64 i = static_cast<I64>(x);
		return (x < static_cast<F64>(i)) ? static_cast<F64>(i - 1) : static_cast<F64>(i);
	}

	constexpr F64 ConstexprSqrt(F64 x) noexcept
	{
		if (x < 0.0) { return Traits<F64>::NaN; }
		if (x == 0.0 || x == Traits<F64>::Infinity) { return x; }

		F64 guess = x;
		if (guess > 1.0)
		{
			F64 scale = 1.0;
			F64 tmp = guess;
			while (tmp > 4.0) { tmp *= 0.25; scale *= 2.0; }
			guess = scale * (0.5 + 0.5 * tmp);
		}
		else if (guess < 1.0)
		{
			F64 scale = 1.0;
			F64 tmp = guess;
			while (tmp < 0.25) { tmp *= 4.0; scale *= 0.5; }
			guess = scale * (0.5 + 0.5 * tmp);
		}

		for (U32 i = 0; i < 16; ++i)
		{
			F64 next = 0.5 * (guess + x / guess);
			if (ConstexprAbs(next - guess) <= 1e-15 * next) { return next; }
			guess = next;
		}
		return guess;
	}

	constexpr F64 ConstexprExp(F64 x) noexcept
	{
		if (x != x) { return x; }
		if (x > 709.78) { return Traits<F64>::Infinity; }
		if (x < -745.13) { return 0.0; }

		// Range reduction: e^x = 2^k * e^r, |r| <= ln(2)/2
		I64 k = static_cast<I64>(ConstexprFloor(x / LogTwo + 0.5));
		F64 r = x - static_cast<F64>(k) * LogTwo;

		F64 sum = 1.0;
		F64 term = 1.0;
		for (U32 i = 1; i <= 24; ++i)
		{
			term *= r / static_cast<F64>(i);
			sum += term;
			if (ConstexprAbs(term) < 1e-16) { break; }
		}

		if (k > 0)
		{
			for (I64 i = 0; i < k; ++i) { sum *= 2.0; }
		}
		else if (k < 0)
		{
			for (I64 i = 0; i < -k; ++i) { sum *= 0.5; }
		}
		return sum;
	}

	constexpr F64 ConstexprLog(F64 x) noexcept
	{
		if (x < 0.0 || x != x) { return Traits<F64>::NaN; }
		if (x == 0.0) { return -Traits<F64>::Infinity; }
		if (x == Traits<F64>::Infinity) { return x; }

		// Range reduction into [sqrt(0.5), sqrt(2)]
		I64 k = 0;
		while (x > SqrtTwo) { x *= 0.5; ++k; }
		while (x < SqrtTwoReciprocal) { x *= 2.0; --k; }

		// atanh series: ln(x) = 2 * (y + y^3/3 + y^5/5 + ...) where y = (x-1)/(x+1)
		F64 y = (x - 1.0) / (x + 1.0);
		F64 y2 = y * y;
		F64 term = y;
		F64 sum = y;
		for (U32 i = 3; i <= 35; i += 2)
		{
			term *= y2;
			F64 add = term / static_cast<F64>(i);
			sum += add;
			if (ConstexprAbs(add) < 1e-16) { break; }
		}
		return 2.0 * sum + static_cast<F64>(k) * LogTwo;
	}

	constexpr F64 ConstexprPow(F64 base, F64 exp) noexcept
	{
		if (exp == 0.0) { return 1.0; }
		if (base == 0.0) { return exp > 0.0 ? 0.0 : Traits<F64>::Infinity; }
		if (base == 1.0) { return 1.0; }

		// Exact integer exponent path (supports negative bases)
		F64 fl = ConstexprFloor(exp);
		if (fl == exp && ConstexprAbs(exp) < 1e9)
		{
			I64 n = static_cast<I64>(fl);
			bool neg = n < 0;
			U64 un = static_cast<U64>(neg ? -n : n);
			F64 res = 1.0;
			F64 cur = base;
			while (un > 0)
			{
				if (un & 1ULL) { res *= cur; }
				cur *= cur;
				un >>= 1;
			}
			return neg ? (1.0 / res) : res;
		}

		if (base < 0.0) { return Traits<F64>::NaN; }
		return ConstexprExp(exp * ConstexprLog(base));
	}

	constexpr F64 ConstexprReduceAngle(F64 x) noexcept
	{
		F64 k = ConstexprFloor((x + Pi) / TwoPi);
		return x - k * TwoPi;
	}

	constexpr F64 ConstexprSin(F64 x) noexcept
	{
		x = ConstexprReduceAngle(x);
		// Fold into [-pi/2, pi/2]
		if (x > HalfPi) { x = Pi - x; }
		else if (x < -HalfPi) { x = -Pi - x; }

		F64 x2 = x * x;
		F64 term = x;
		F64 sum = x;
		for (U32 i = 1; i <= 14; ++i)
		{
			term *= -x2 / static_cast<F64>((2 * i) * (2 * i + 1));
			sum += term;
			if (ConstexprAbs(term) < 1e-16) { break; }
		}
		return sum;
	}

	constexpr F64 ConstexprCos(F64 x) noexcept
	{
		x = ConstexprReduceAngle(x);
		F64 sign = 1.0;
		if (x > HalfPi) { x = Pi - x; sign = -1.0; }
		else if (x < -HalfPi) { x = -Pi - x; sign = -1.0; }

		F64 x2 = x * x;
		F64 term = 1.0;
		F64 sum = 1.0;
		for (U32 i = 1; i <= 14; ++i)
		{
			term *= -x2 / static_cast<F64>((2 * i - 1) * (2 * i));
			sum += term;
			if (ConstexprAbs(term) < 1e-16) { break; }
		}
		return sign * sum;
	}

	constexpr F64 ConstexprTan(F64 x) noexcept
	{
		return ConstexprSin(x) / ConstexprCos(x);
	}

	constexpr F64 ConstexprATan(F64 x) noexcept
	{
		if (x != x) { return x; }
		bool neg = x < 0.0;
		if (neg) { x = -x; }

		// Range reduction: atan(x) = pi/2 - atan(1/x) for x > 1, and half-angle for x > tan(pi/12)
		bool inv = false;
		if (x > 1.0)
		{
			x = 1.0 / x;
			inv = true;
		}

		// Two half-angle reductions: atan(x) = 2 * atan(x / (1 + sqrt(1 + x^2)))
		F64 scale = 1.0;
		for (U32 r = 0; r < 3; ++r)
		{
			if (x <= 0.25) { break; }
			x = x / (1.0 + ConstexprSqrt(1.0 + x * x));
			scale *= 2.0;
		}

		F64 x2 = x * x;
		F64 term = x;
		F64 sum = x;
		for (U32 i = 3; i <= 31; i += 2)
		{
			term *= -x2;
			F64 add = term / static_cast<F64>(i);
			sum += add;
			if (ConstexprAbs(add) < 1e-16) { break; }
		}

		F64 res = sum * scale;
		if (inv) { res = HalfPi - res; }
		return neg ? -res : res;
	}

	constexpr F64 ConstexprATan2(F64 y, F64 x) noexcept
	{
		if (x > 0.0) { return ConstexprATan(y / x); }
		if (x < 0.0) { return (y >= 0.0) ? (ConstexprATan(y / x) + Pi) : (ConstexprATan(y / x) - Pi); }
		if (y > 0.0) { return HalfPi; }
		if (y < 0.0) { return -HalfPi; }
		return 0.0;
	}

	constexpr F64 ConstexprASin(F64 x) noexcept
	{
		if (x < -1.0 || x > 1.0) { return Traits<F64>::NaN; }
		if (x == 1.0) { return HalfPi; }
		if (x == -1.0) { return -HalfPi; }
		return ConstexprATan2(x, ConstexprSqrt(1.0 - x * x));
	}

	constexpr F64 ConstexprACos(F64 x) noexcept
	{
		if (x < -1.0 || x > 1.0) { return Traits<F64>::NaN; }
		return HalfPi - ConstexprASin(x);
	}
}

class Math
{
public:
	template <class Type> static constexpr Type Min(const Type& a) noexcept { return a; }
	template <class Type> static constexpr Type Min(const Type& a, const Type& b) noexcept
	{
		if constexpr (requires { a.Min(b); }) { return a.Min(b); }
		else { return a > b ? b : a; }
	}
	template <class Type, typename... Args> static constexpr Type Min(const Type& a, const Type& b, Args&&... args) noexcept { return Min(Min(a, b), Forward<Args>(args)...); }

	template <class Type> static constexpr Type Max(const Type& a) noexcept { return a; }
	template <class Type> static constexpr Type Max(const Type& a, const Type& b) noexcept
	{
		if constexpr (requires { a.Max(b); }) { return a.Max(b); }
		else { return a < b ? b : a; }
	}
	template <class Type, typename... Args> static constexpr Type Max(const Type& a, const Type& b, Args&&... args) noexcept { return Max(Max(a, b), Forward<Args>(args)...); }

	template <class Type> static constexpr Type Abs(const Type& n) noexcept
	{
		if constexpr (requires { n.Abs(); }) { return n.Abs(); }
		else if constexpr (IsFloatingPoint<Type>)
		{
			if consteval { return n < static_cast<Type>(0) ? static_cast<Type>(-n) : n; }
			else { return std::abs(n); }
		}
		else { return n < static_cast<Type>(0) ? static_cast<Type>(-n) : n; }
	}

	template <class Type> static constexpr Type Clamp(const Type& n, const Type& minVal, const Type& maxVal) noexcept
	{
		if constexpr (requires { n.Clamped(minVal, maxVal); }) { return n.Clamped(minVal, maxVal); }
		else { return n < minVal ? minVal : (n > maxVal ? maxVal : n); }
	}

	template <class Type> static constexpr auto Dot(const Type& a, const Type& b) noexcept requires requires { a.Dot(b); } { return a.Dot(b); }
	template <class Type> static constexpr auto Length(const Type& v) noexcept requires requires { v.Magnitude(); } { return v.Magnitude(); }
	template <class Type> static constexpr auto Normalize(const Type& v) noexcept requires requires { v.Normalized(); } { return v.Normalized(); }

	template <FloatingPoint Type> static constexpr Type Saturate(Type n) noexcept
	{
		return Clamp(n, static_cast<Type>(0), static_cast<Type>(1));
	}

	template <class Type> static constexpr Type Sign(const Type& n) noexcept
	{
		return static_cast<Type>((n > static_cast<Type>(0)) - (n < static_cast<Type>(0)));
	}

	template <class Type> static constexpr Type NonZeroSign(const Type& n) noexcept
	{
		return static_cast<Type>(2 * (n >= static_cast<Type>(0)) - 1);
	}

	template <FloatingPoint Type> static constexpr Type FloorF(Type n) noexcept
	{
		if consteval
		{
			const I64 i = static_cast<I64>(n);
			return static_cast<Type>(n < static_cast<Type>(i) ? (i - 1) : i);
		}
		else { return std::floor(n); }
	}
	template <FloatingPoint Type> static constexpr I64 Floor(Type n) noexcept { return static_cast<I64>(FloorF(n)); }
	template <class Type> static constexpr Type FloorF(const Type& v) noexcept requires requires { v.Floor(); } { return v.Floor(); }
	template <FloatingPoint Type> static constexpr Type CeilingF(Type n) noexcept
	{
		if consteval
		{
			const I64 i = static_cast<I64>(n);
			return static_cast<Type>(n > static_cast<Type>(i) ? (i + 1) : i);
		}
		else { return std::ceil(n); }
	}
	template <FloatingPoint Type> static constexpr I64 Ceiling(Type n) noexcept { return static_cast<I64>(CeilingF(n)); }
	template <class Type> static constexpr Type CeilingF(const Type& v) noexcept requires requires { v.Ceil(); } { return v.Ceil(); }
	template <FloatingPoint Type> static constexpr Type Round(Type n) noexcept
	{
		if consteval
		{
			return (n >= static_cast<Type>(0))
				? FloorF(n + static_cast<Type>(0.5))
				: CeilingF(n - static_cast<Type>(0.5));
		}
		else { return std::round(n); }
	}
	template <class Type> static constexpr Type Round(const Type& v) noexcept requires requires { v.Round(); } { return v.Round(); }
	template <FloatingPoint Type> static constexpr I64 RoundI(Type n) noexcept { return static_cast<I64>(Round(n)); }
	template <FloatingPoint Type> static constexpr Type Trunc(Type n) noexcept
	{
		if consteval { return static_cast<Type>(static_cast<I64>(n)); }
		else { return std::trunc(n); }
	}
	template <FloatingPoint Type> static constexpr Type Fract(Type n) noexcept { return n - FloorF(n); }
	template <FloatingPoint Type> static constexpr Type Mod(Type n, Type d) noexcept { return n - d * FloorF(n / d); }
	template <FloatingPoint Type> static constexpr Type FMod(Type n, Type d) noexcept
	{
		if consteval { return n - Trunc(n / d) * d; }
		else { return std::fmod(n, d); }
	}

	template <FloatingPoint Type> static constexpr Type Closest(Type n, Type a, Type b) noexcept { return n < (b + a) * static_cast<Type>(0.5) ? a : b; }
	template <Integer Type> static constexpr Type Closest(Type n, Type a, Type b) noexcept { return n < ((b + a) >> 1) ? a : b; }

	// Negative-safe integer floor division and wrap (useful for tilemap chunk coordinates)
	template <Signed Type> static constexpr Type FloorDiv(Type a, Type b) noexcept
	{
		Type q = a / b;
		Type r = a % b;
		return (r != 0 && ((r < 0) != (b < 0))) ? (q - 1) : q;
	}

	template <Signed Type> static constexpr Type Wrap(Type n, Type modulus) noexcept
	{
		Type r = n % modulus;
		return r < 0 ? r + modulus : r;
	}

	template <FloatingPoint Type> static constexpr Type Wrap(Type n, Type minVal, Type maxVal) noexcept
	{
		Type range = maxVal - minVal;
		if (IsZero(range)) { return minVal; }
		return minVal + Mod(n - minVal, range);
	}

	// Power-of-two & alignment utilities
	template <Unsigned Type> static constexpr bool IsPowerOfTwo(Type n) noexcept { return n != 0 && (n & (n - 1)) == 0; }
	template <Unsigned Type> static constexpr Type NextPowerOfTwo(Type n) noexcept { return BitCeiling(n); }
	template <Unsigned Type> static constexpr Type AlignUp(Type value, Type alignment) noexcept
	{
		if (alignment == 0) { return value; }
		return ((value + alignment - 1) / alignment) * alignment;
	}

	// Angles (Degrees default for high-level APIs; trig functions operate in radians)
	template <FloatingPoint Type> static constexpr Type DegreesToRadians(Type deg) noexcept { return deg * static_cast<Type>(DegToRad); }
	template <FloatingPoint Type> static constexpr Type RadiansToDegrees(Type rad) noexcept { return rad * static_cast<Type>(RadToDeg); }
	template <FloatingPoint Type> static constexpr Type NormalizeAngle(Type rad) noexcept { return static_cast<Type>(rad - (TwoPi * FloorF((rad + Pi) / TwoPi))); }
	template <FloatingPoint Type> static constexpr Type NormalizeAngleDegrees(Type deg) noexcept
	{
		Type wrapped = Mod(deg + static_cast<Type>(180.0), static_cast<Type>(360.0));
		return wrapped - static_cast<Type>(180.0);
	}
	template <FloatingPoint Type> static constexpr Type DeltaAngle(Type currentDeg, Type targetDeg) noexcept
	{
		return NormalizeAngleDegrees(targetDeg - currentDeg);
	}
	template <FloatingPoint Type> static constexpr Type LerpAngle(Type currentDeg, Type targetDeg, Type t) noexcept
	{
		return currentDeg + DeltaAngle(currentDeg, targetDeg) * t;
	}
	template <FloatingPoint Type> static constexpr Type MoveTowardsAngle(Type currentDeg, Type targetDeg, Type maxDeltaDeg) noexcept
	{
		Type delta = DeltaAngle(currentDeg, targetDeg);
		if (Abs(delta) <= maxDeltaDeg) { return targetDeg; }
		return currentDeg + Sign(delta) * maxDeltaDeg;
	}

	// Floating-point classification
	template <FloatingPoint Type> static constexpr bool IsZero(Type f, Type epsilon = Traits<Type>::Epsilon) noexcept { return f < epsilon && f > -epsilon; }
	template <FloatingPoint Type> static constexpr bool NearlyEqual(Type a, Type b, Type epsilon = Traits<Type>::Epsilon) noexcept { return Abs(a - b) <= epsilon; }
	template <FloatingPoint Type> static constexpr bool IsNaN(Type f) noexcept
	{
		if consteval { return f != f; }
		else { return std::isnan(f); }
	}
	template <FloatingPoint Type> static constexpr bool IsInf(Type f) noexcept
	{
		if consteval { return f == Traits<Type>::Infinity; }
		else { return std::isinf(f) && f > static_cast<Type>(0); }
	}
	template <FloatingPoint Type> static constexpr bool IsNegInf(Type f) noexcept
	{
		if consteval { return f == -Traits<Type>::Infinity; }
		else { return std::isinf(f) && f < static_cast<Type>(0); }
	}
	template <FloatingPoint Type> static constexpr bool IsValid(Type f) noexcept
	{
		if consteval { return !IsNaN(f) && !IsInf(f) && !IsNegInf(f); }
		else { return std::isfinite(f); }
	}

	// Interpolation & smoothing
	template <class Type, FloatingPoint FP> static constexpr Type Lerp(const Type& a, const Type& b, FP t) noexcept { return static_cast<Type>(a + (b - a) * t); }
	template <class Type, FloatingPoint FP> static constexpr Type Mix(const Type& a, const Type& b, FP t) noexcept { return a * (static_cast<FP>(1) - t) + b * t; }
	template <FloatingPoint Type> static constexpr Type InvLerp(Type a, Type b, Type value) noexcept { return IsZero(b - a) ? static_cast<Type>(0) : (value - a) / (b - a); }
	template <FloatingPoint Type> static constexpr Type Remap(Type iMin, Type iMax, Type oMin, Type oMax, Type value) noexcept { return Lerp(oMin, oMax, InvLerp(iMin, iMax, value)); }
	template <FloatingPoint Type> static constexpr Type MoveTowards(Type current, Type target, Type maxDelta) noexcept
	{
		return Abs(target - current) <= maxDelta ? target : current + Sign(target - current) * maxDelta;
	}
	template <FloatingPoint Type> static constexpr Type SmoothStep(Type edge0, Type edge1, Type x) noexcept
	{
		Type t = Saturate(InvLerp(edge0, edge1, x));
		return t * t * (static_cast<Type>(3) - static_cast<Type>(2) * t);
	}
	template <FloatingPoint Type> static constexpr Type SmootherStep(Type edge0, Type edge1, Type x) noexcept
	{
		Type t = Saturate(InvLerp(edge0, edge1, x));
		return t * t * t * (t * (t * static_cast<Type>(6) - static_cast<Type>(15)) + static_cast<Type>(10));
	}
	template <class Type, FloatingPoint FP> static constexpr Type Damp(const Type& current, const Type& target, FP lambda, FP dt) noexcept
	{
		return Lerp(current, target, static_cast<FP>(1) - Exp(-lambda * dt));
	}

	// Transcendentals (constexpr via if consteval, hardware <cmath> at runtime)
	template <class Type> static constexpr auto Sqrt(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprSqrt(static_cast<F64>(n)));
		}
		else
		{
			return std::sqrt(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto InvSqrt(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		return static_cast<FType>(1) / Sqrt(static_cast<FType>(n));
	}

	template <class Base, class Degree> static constexpr auto Pow(Base base, Degree degree) noexcept
	{
		using RawCommon = CommonType<Base, Degree>;
		using FType = Conditional<IsFloatingPoint<RawCommon>, RawCommon, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprPow(static_cast<F64>(base), static_cast<F64>(degree)));
		}
		else
		{
			return std::pow(static_cast<FType>(base), static_cast<FType>(degree));
		}
	}

	template <class Type> static constexpr auto Exp(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprExp(static_cast<F64>(n)));
		}
		else
		{
			return std::exp(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Log(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprLog(static_cast<F64>(n)));
		}
		else
		{
			return std::log(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Log2(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprLog(static_cast<F64>(n)) / LogTwo);
		}
		else
		{
			return std::log2(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Log10(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprLog(static_cast<F64>(n)) / LogTen);
		}
		else
		{
			return std::log10(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Cos(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprCos(static_cast<F64>(n)));
		}
		else
		{
			return std::cos(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Sin(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprSin(static_cast<F64>(n)));
		}
		else
		{
			return std::sin(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto Tan(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprTan(static_cast<F64>(n)));
		}
		else
		{
			return std::tan(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ACos(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprACos(static_cast<F64>(n)));
		}
		else
		{
			return std::acos(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ASin(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprASin(static_cast<F64>(n)));
		}
		else
		{
			return std::asin(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ATan(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprATan(static_cast<F64>(n)));
		}
		else
		{
			return std::atan(static_cast<FType>(n));
		}
	}

	template <class T1, class T2> static constexpr auto ATan2(T1 y, T2 x) noexcept
	{
		using RawCommon = CommonType<T1, T2>;
		using FType = Conditional<IsFloatingPoint<RawCommon>, RawCommon, F64>;
		if consteval
		{
			return static_cast<FType>(MathDetail::ConstexprATan2(static_cast<F64>(y), static_cast<F64>(x)));
		}
		else
		{
			return std::atan2(static_cast<FType>(y), static_cast<FType>(x));
		}
	}

	template <class Type> static constexpr auto CosH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 ep = MathDetail::ConstexprExp(static_cast<F64>(n));
			F64 em = MathDetail::ConstexprExp(-static_cast<F64>(n));
			return static_cast<FType>(0.5 * (ep + em));
		}
		else
		{
			return std::cosh(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto SinH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 ep = MathDetail::ConstexprExp(static_cast<F64>(n));
			F64 em = MathDetail::ConstexprExp(-static_cast<F64>(n));
			return static_cast<FType>(0.5 * (ep - em));
		}
		else
		{
			return std::sinh(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto TanH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 x = static_cast<F64>(n);
			if (x > 20.0) { return static_cast<FType>(1.0); }
			if (x < -20.0) { return static_cast<FType>(-1.0); }
			F64 e2x = MathDetail::ConstexprExp(2.0 * x);
			return static_cast<FType>((e2x - 1.0) / (e2x + 1.0));
		}
		else
		{
			return std::tanh(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ACosH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 x = static_cast<F64>(n);
			if (x < 1.0) { return static_cast<FType>(Traits<F64>::NaN); }
			return static_cast<FType>(MathDetail::ConstexprLog(x + MathDetail::ConstexprSqrt(x * x - 1.0)));
		}
		else
		{
			return std::acosh(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ASinH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 x = static_cast<F64>(n);
			return static_cast<FType>(MathDetail::ConstexprLog(x + MathDetail::ConstexprSqrt(x * x + 1.0)));
		}
		else
		{
			return std::asinh(static_cast<FType>(n));
		}
	}

	template <class Type> static constexpr auto ATanH(Type n) noexcept
	{
		using FType = Conditional<IsFloatingPoint<Type>, Type, F64>;
		if consteval
		{
			F64 x = static_cast<F64>(n);
			if (x <= -1.0 || x >= 1.0) { return static_cast<FType>(Traits<F64>::NaN); }
			return static_cast<FType>(0.5 * MathDetail::ConstexprLog((1.0 + x) / (1.0 - x)));
		}
		else
		{
			return std::atanh(static_cast<FType>(n));
		}
	}

private:
	STATIC_CLASS(Math);
};

// ============================================================================
// Constexpr Easing Functions (t in [0, 1])
// ============================================================================

namespace Easing
{
	constexpr F32 Linear(F32 t) noexcept { return t; }

	constexpr F32 InQuad(F32 t) noexcept { return t * t; }
	constexpr F32 OutQuad(F32 t) noexcept { return 1.0f - (1.0f - t) * (1.0f - t); }
	constexpr F32 InOutQuad(F32 t) noexcept { return t < 0.5f ? 2.0f * t * t : 1.0f - Math::Pow(-2.0f * t + 2.0f, 2.0f) * 0.5f; }

	constexpr F32 InCubic(F32 t) noexcept { return t * t * t; }
	constexpr F32 OutCubic(F32 t) noexcept { F32 inv = 1.0f - t; return 1.0f - inv * inv * inv; }
	constexpr F32 InOutCubic(F32 t) noexcept { return t < 0.5f ? 4.0f * t * t * t : 1.0f - Math::Pow(-2.0f * t + 2.0f, 3.0f) * 0.5f; }

	constexpr F32 InQuart(F32 t) noexcept { return t * t * t * t; }
	constexpr F32 OutQuart(F32 t) noexcept { F32 inv = 1.0f - t; return 1.0f - inv * inv * inv * inv; }
	constexpr F32 InOutQuart(F32 t) noexcept { return t < 0.5f ? 8.0f * t * t * t * t : 1.0f - Math::Pow(-2.0f * t + 2.0f, 4.0f) * 0.5f; }

	constexpr F32 InQuint(F32 t) noexcept { return t * t * t * t * t; }
	constexpr F32 OutQuint(F32 t) noexcept { F32 inv = 1.0f - t; return 1.0f - inv * inv * inv * inv * inv; }
	constexpr F32 InOutQuint(F32 t) noexcept { return t < 0.5f ? 16.0f * t * t * t * t * t : 1.0f - Math::Pow(-2.0f * t + 2.0f, 5.0f) * 0.5f; }

	constexpr F32 InSine(F32 t) noexcept { return 1.0f - Math::Cos(t * static_cast<F32>(HalfPi)); }
	constexpr F32 OutSine(F32 t) noexcept { return Math::Sin(t * static_cast<F32>(HalfPi)); }
	constexpr F32 InOutSine(F32 t) noexcept { return -(Math::Cos(static_cast<F32>(Pi) * t) - 1.0f) * 0.5f; }

	constexpr F32 InExpo(F32 t) noexcept { return t <= 0.0f ? 0.0f : Math::Pow(2.0f, 10.0f * t - 10.0f); }
	constexpr F32 OutExpo(F32 t) noexcept { return t >= 1.0f ? 1.0f : 1.0f - Math::Pow(2.0f, -10.0f * t); }
	constexpr F32 InOutExpo(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		return t < 0.5f ? Math::Pow(2.0f, 20.0f * t - 10.0f) * 0.5f : (2.0f - Math::Pow(2.0f, -20.0f * t + 10.0f)) * 0.5f;
	}

	constexpr F32 InCirc(F32 t) noexcept { return 1.0f - Math::Sqrt(Math::Max(0.0f, 1.0f - t * t)); }
	constexpr F32 OutCirc(F32 t) noexcept { F32 v = t - 1.0f; return Math::Sqrt(Math::Max(0.0f, 1.0f - v * v)); }
	constexpr F32 InOutCirc(F32 t) noexcept
	{
		if (t < 0.5f) { return (1.0f - Math::Sqrt(Math::Max(0.0f, 1.0f - 4.0f * t * t))) * 0.5f; }
		F32 v = -2.0f * t + 2.0f;
		return (Math::Sqrt(Math::Max(0.0f, 1.0f - v * v)) + 1.0f) * 0.5f;
	}

	constexpr F32 InBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c3 = c1 + 1.0f;
		return c3 * t * t * t - c1 * t * t;
	}
	constexpr F32 OutBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c3 = c1 + 1.0f;
		F32 v = t - 1.0f;
		return 1.0f + c3 * v * v * v + c1 * v * v;
	}
	constexpr F32 InOutBack(F32 t) noexcept
	{
		constexpr F32 c1 = 1.70158f;
		constexpr F32 c2 = c1 * 1.525f;
		if (t < 0.5f) { F32 s = 2.0f * t; return (s * s * ((c2 + 1.0f) * s - c2)) * 0.5f; }
		F32 s = 2.0f * t - 2.0f;
		return (s * s * ((c2 + 1.0f) * s + c2) + 2.0f) * 0.5f;
	}

	constexpr F32 InElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c4 = static_cast<F32>(TwoPi / 3.0);
		return -Math::Pow(2.0f, 10.0f * t - 10.0f) * Math::Sin((t * 10.0f - 10.75f) * c4);
	}
	constexpr F32 OutElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c4 = static_cast<F32>(TwoPi / 3.0);
		return Math::Pow(2.0f, -10.0f * t) * Math::Sin((t * 10.0f - 0.75f) * c4) + 1.0f;
	}
	constexpr F32 InOutElastic(F32 t) noexcept
	{
		if (t <= 0.0f) { return 0.0f; }
		if (t >= 1.0f) { return 1.0f; }
		constexpr F32 c5 = static_cast<F32>(TwoPi / 4.5);
		return t < 0.5f
			? -(Math::Pow(2.0f, 20.0f * t - 10.0f) * Math::Sin((20.0f * t - 11.125f) * c5)) * 0.5f
			: (Math::Pow(2.0f, -20.0f * t + 10.0f) * Math::Sin((20.0f * t - 11.125f) * c5)) * 0.5f + 1.0f;
	}

	constexpr F32 OutBounce(F32 t) noexcept
	{
		constexpr F32 n1 = 7.5625f;
		constexpr F32 d1 = 2.75f;
		if (t < 1.0f / d1) { return n1 * t * t; }
		if (t < 2.0f / d1) { t -= 1.5f / d1; return n1 * t * t + 0.75f; }
		if (t < 2.5f / d1) { t -= 2.25f / d1; return n1 * t * t + 0.9375f; }
		t -= 2.625f / d1;
		return n1 * t * t + 0.984375f;
	}
	constexpr F32 InBounce(F32 t) noexcept { return 1.0f - OutBounce(1.0f - t); }
	constexpr F32 InOutBounce(F32 t) noexcept
	{
		return t < 0.5f ? (1.0f - OutBounce(1.0f - 2.0f * t)) * 0.5f : (1.0f + OutBounce(2.0f * t - 1.0f)) * 0.5f;
	}
}
