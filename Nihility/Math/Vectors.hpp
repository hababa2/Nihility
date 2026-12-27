#pragma once

#include "Math.hpp"

struct Vector2;
struct Vector3;
struct Vector4;
struct Vector2Int;
struct Vector3Int;
struct Vector4Int;
struct Vector2UInt;
struct Vector3UInt;
struct Vector4UInt;

struct Matrix2;
struct Matrix3;
struct Matrix4;

struct Quaternion2;
struct Quaternion3;

// ============================================================================
// Vector2 (F32)
// ============================================================================

struct Vector2
{
	F32 x, y;

	constexpr Vector2() noexcept : x(0.0f), y(0.0f) {}
	constexpr Vector2(F32 f) noexcept : x(f), y(f) {}
	constexpr Vector2(F32 x, F32 y) noexcept : x(x), y(y) {}
	constexpr Vector2(const Vector2& v) noexcept = default;
	constexpr Vector2(Vector2&& v) noexcept = default;

	constexpr Vector2& operator=(F32 f) noexcept { x = f; y = f; return *this; }
	constexpr Vector2& operator=(const Vector2& v) noexcept = default;
	constexpr Vector2& operator=(Vector2&& v) noexcept = default;

	constexpr Vector2& operator+=(F32 f) noexcept { x += f; y += f; return *this; }
	constexpr Vector2& operator-=(F32 f) noexcept { x -= f; y -= f; return *this; }
	constexpr Vector2& operator*=(F32 f) noexcept { x *= f; y *= f; return *this; }
	constexpr Vector2& operator/=(F32 f) noexcept { x /= f; y /= f; return *this; }
	constexpr Vector2& operator%=(F32 f) noexcept { x = Math::Mod(x, f); y = Math::Mod(y, f); return *this; }
	constexpr Vector2& operator+=(const Vector2& v) noexcept { x += v.x; y += v.y; return *this; }
	constexpr Vector2& operator-=(const Vector2& v) noexcept { x -= v.x; y -= v.y; return *this; }
	constexpr Vector2& operator*=(const Vector2& v) noexcept { x *= v.x; y *= v.y; return *this; }
	constexpr Vector2& operator/=(const Vector2& v) noexcept { x /= v.x; y /= v.y; return *this; }
	constexpr Vector2& operator%=(const Vector2& v) noexcept { x = Math::Mod(x, v.x); y = Math::Mod(y, v.y); return *this; }
	constexpr Vector2& operator*=(const Quaternion2& q) noexcept;
	constexpr Vector2& operator^=(const Quaternion2& q) noexcept;

	constexpr Vector2 operator+(F32 f) const noexcept { return { x + f, y + f }; }
	constexpr Vector2 operator-(F32 f) const noexcept { return { x - f, y - f }; }
	constexpr Vector2 operator*(F32 f) const noexcept { return { x * f, y * f }; }
	constexpr Vector2 operator/(F32 f) const noexcept { return { x / f, y / f }; }
	constexpr Vector2 operator%(F32 f) const noexcept { return { Math::Mod(x, f), Math::Mod(y, f) }; }
	constexpr Vector2 operator+(const Vector2& v) const noexcept { return { x + v.x, y + v.y }; }
	constexpr Vector2 operator-(const Vector2& v) const noexcept { return { x - v.x, y - v.y }; }
	constexpr Vector2 operator*(const Vector2& v) const noexcept { return { x * v.x, y * v.y }; }
	constexpr Vector2 operator/(const Vector2& v) const noexcept { return { x / v.x, y / v.y }; }
	constexpr Vector2 operator%(const Vector2& v) const noexcept { return { Math::Mod(x, v.x), Math::Mod(y, v.y) }; }
	constexpr Vector2 operator*(const Quaternion2& q) const noexcept;
	constexpr Vector2 operator^(const Quaternion2& q) const noexcept;

	constexpr bool operator==(const Vector2& v) const noexcept { return Math::IsZero(x - v.x) && Math::IsZero(y - v.y); }
	constexpr bool operator!=(const Vector2& v) const noexcept { return !(*this == v); }
	constexpr bool operator>(const Vector2& v) const noexcept { return SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<(const Vector2& v) const noexcept { return SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool operator>=(const Vector2& v) const noexcept { return *this == v || SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<=(const Vector2& v) const noexcept { return *this == v || SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool IsZero() const noexcept { return Math::IsZero(x) && Math::IsZero(y); }

	constexpr Vector2 operator-() const noexcept { return { -x, -y }; }
	constexpr Vector2 operator~() const noexcept { return { -x, -y }; }
	constexpr Vector2 operator!() const noexcept { return { -x, -y }; }

	constexpr F32 SqrMagnitude() const noexcept { return x * x + y * y; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(x * x + y * y); }
	constexpr F32 Length() const noexcept { return Magnitude(); }
	constexpr F32 Dot(const Vector2& v) const noexcept { return x * v.x + y * v.y; }
	constexpr F32 Dot(F32 vx, F32 vy) const noexcept { return x * vx + y * vy; }
	constexpr F32 SqrDistance(const Vector2& v) const noexcept { return (*this - v).SqrMagnitude(); }
	constexpr F32 Distance(const Vector2& v) const noexcept { return (*this - v).Magnitude(); }
	constexpr Vector2& Normalize() noexcept { *this = Normalized(); return *this; }
	constexpr Vector2 Normalized() const noexcept { F32 m = Magnitude(); return Math::IsZero(m) ? Vector2{ 0.0f, 0.0f } : (*this) / m; }
	constexpr Vector2& Normalize(F32& magnitude) noexcept { *this = Normalized(magnitude); return *this; }
	constexpr Vector2 Normalized(F32& magnitude) const noexcept { magnitude = Magnitude(); return Math::IsZero(magnitude) ? Vector2{ 0.0f, 0.0f } : (*this) / magnitude; }
	constexpr F32 Angle() const noexcept { return Math::ATan2(y, x) * static_cast<F32>(RadToDeg); }
	constexpr F32 AngleRadians() const noexcept { return Math::ATan2(y, x); }
	constexpr F32 AngleBetween(const Vector2& v) const noexcept
	{
		F32 denom = Math::Sqrt(SqrMagnitude() * v.SqrMagnitude());
		if (Math::IsZero(denom)) { return 0.0f; }
		return Math::ACos(Math::Clamp(Dot(v) / denom, -1.0f, 1.0f)) * static_cast<F32>(RadToDeg);
	}
	constexpr Vector2 Projection(const Vector2& v) const noexcept { F32 d = v.SqrMagnitude(); return Math::IsZero(d) ? Vector2{ 0.0f } : v * (Dot(v) / d); }
	constexpr Vector2 OrthoProjection(const Vector2& v) const noexcept { return *this - Projection(v); }
	constexpr Vector2 Reflect(const Vector2& normal) const noexcept { return *this - normal * (2.0f * Dot(normal)); }
	constexpr F32 Cross(const Vector2& v) const noexcept { return x * v.y - y * v.x; }
	constexpr Vector2 Cross(F32 f) const noexcept { return { y * f, -x * f }; }
	constexpr Vector2 CrossInv(F32 f) const noexcept { return { -f * y, f * x }; }
	constexpr Vector2 PerpendicularLeft() const noexcept { return { -y, x }; }
	constexpr Vector2 PerpendicularRight() const noexcept { return { y, -x }; }
	constexpr Vector2 Normal(const Vector2& v) const noexcept { return Vector2(-(v.y - y), v.x - x).Normalized(); }

	// Rotation (degrees by default)
	constexpr Vector2& Rotate(const Vector2& center, F32 angleDeg) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		F32 c = Math::Cos(rad);
		F32 s = Math::Sin(rad);
		F32 dx = x - center.x;
		F32 dy = y - center.y;
		x = c * dx - s * dy + center.x;
		y = s * dx + c * dy + center.y;
		return *this;
	}
	constexpr Vector2 Rotated(const Vector2& center, F32 angleDeg) const noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		F32 c = Math::Cos(rad);
		F32 s = Math::Sin(rad);
		F32 dx = x - center.x;
		F32 dy = y - center.y;
		return { c * dx - s * dy + center.x, s * dx + c * dy + center.y };
	}
	constexpr Vector2& Rotate(F32 angleDeg) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		F32 c = Math::Cos(rad);
		F32 s = Math::Sin(rad);
		F32 nx = c * x - s * y;
		F32 ny = s * x + c * y;
		x = nx;
		y = ny;
		return *this;
	}
	constexpr Vector2 Rotated(F32 angleDeg) const noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		F32 c = Math::Cos(rad);
		F32 s = Math::Sin(rad);
		return { c * x - s * y, s * x + c * y };
	}
	constexpr Vector2& Rotate(const Vector2& center, const Quaternion2& quat) noexcept;
	constexpr Vector2 Rotated(const Vector2& center, const Quaternion2& quat) const noexcept;
	constexpr Vector2& Rotate(const Quaternion2& quat) noexcept;
	constexpr Vector2 Rotated(const Quaternion2& quat) const noexcept;

	constexpr Vector2& Clamp(const Vector2& minVal, const Vector2& maxVal) noexcept { x = Math::Clamp(x, minVal.x, maxVal.x); y = Math::Clamp(y, minVal.y, maxVal.y); return *this; }
	constexpr Vector2 Clamped(const Vector2& minVal, const Vector2& maxVal) const noexcept { return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y) }; }
	constexpr Vector2& SetClosest(const Vector2& minVal, const Vector2& maxVal) noexcept { x = Math::Closest(x, minVal.x, maxVal.x); y = Math::Closest(y, minVal.y, maxVal.y); return *this; }
	constexpr Vector2 Closest(const Vector2& minVal, const Vector2& maxVal) const noexcept { return { Math::Closest(x, minVal.x, maxVal.x), Math::Closest(y, minVal.y, maxVal.y) }; }

	constexpr Vector2 Abs() const noexcept { return { Math::Abs(x), Math::Abs(y) }; }
	constexpr Vector2 Floor() const noexcept { return { Math::FloorF(x), Math::FloorF(y) }; }
	constexpr Vector2 Ceil() const noexcept { return { Math::CeilingF(x), Math::CeilingF(y) }; }
	constexpr Vector2 Round() const noexcept { return { Math::Round(x), Math::Round(y) }; }
	constexpr Vector2 Min(const Vector2& other) const noexcept { return { Math::Min(x, other.x), Math::Min(y, other.y) }; }
	constexpr Vector2 Max(const Vector2& other) const noexcept { return { Math::Max(x, other.x), Math::Max(y, other.y) }; }
	constexpr bool Valid() const noexcept { return Math::IsValid(x) && Math::IsValid(y); }

	static constexpr Vector2 FromAngle(F32 angleDeg) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		return { Math::Cos(rad), Math::Sin(rad) };
	}
	static constexpr Vector2 FromAngleRadians(F32 angleRad) noexcept { return { Math::Cos(angleRad), Math::Sin(angleRad) }; }
	static constexpr Vector2 Lerp(const Vector2& a, const Vector2& b, F32 t) noexcept { return a + (b - a) * t; }
	static constexpr Vector2 MoveTowards(const Vector2& current, const Vector2& target, F32 maxDelta) noexcept
	{
		Vector2 diff = target - current;
		F32 sqrDist = diff.SqrMagnitude();
		if (sqrDist == 0.0f || (maxDelta >= 0.0f && sqrDist <= maxDelta * maxDelta)) { return target; }
		return current + diff * (maxDelta / Math::Sqrt(sqrDist));
	}

	constexpr F32& operator[](U64 i) noexcept { return i == 0 ? x : y; }
	constexpr const F32& operator[](U64 i) const noexcept { return i == 0 ? x : y; }
	F32* Data() noexcept { return &x; }
	const F32* Data() const noexcept { return &x; }

	constexpr Vector2 xx() const noexcept { return { x, x }; }
	constexpr Vector2 xy() const noexcept { return { x, y }; }
	constexpr Vector2 yx() const noexcept { return { y, x }; }
	constexpr Vector2 yy() const noexcept { return { y, y }; }

	constexpr explicit operator Vector3() const noexcept;
	constexpr explicit operator Vector4() const noexcept;
	constexpr explicit operator Vector2Int() const noexcept;
	constexpr explicit operator Vector3Int() const noexcept;
	constexpr explicit operator Vector4Int() const noexcept;
	constexpr explicit operator Vector2UInt() const noexcept;

	static const Vector2 Zero;
	static const Vector2 One;
	static const Vector2 Up;
	static const Vector2 Down;
	static const Vector2 Left;
	static const Vector2 Right;
};

inline constexpr Vector2 Vector2::Zero{ 0.0f, 0.0f };
inline constexpr Vector2 Vector2::One{ 1.0f, 1.0f };
inline constexpr Vector2 Vector2::Up{ 0.0f, 1.0f };
inline constexpr Vector2 Vector2::Down{ 0.0f, -1.0f };
inline constexpr Vector2 Vector2::Left{ -1.0f, 0.0f };
inline constexpr Vector2 Vector2::Right{ 1.0f, 0.0f };

constexpr Vector2 operator+(F32 f, const Vector2& v) noexcept { return { f + v.x, f + v.y }; }
constexpr Vector2 operator-(F32 f, const Vector2& v) noexcept { return { f - v.x, f - v.y }; }
constexpr Vector2 operator*(F32 f, const Vector2& v) noexcept { return { f * v.x, f * v.y }; }
constexpr Vector2 operator/(F32 f, const Vector2& v) noexcept { return { f / v.x, f / v.y }; }

// ============================================================================
// Vector3 (F32)
// ============================================================================

struct Vector3
{
	F32 x, y, z;

	constexpr Vector3() noexcept : x(0.0f), y(0.0f), z(0.0f) {}
	constexpr Vector3(F32 f) noexcept : x(f), y(f), z(f) {}
	constexpr Vector3(F32 x, F32 y, F32 z) noexcept : x(x), y(y), z(z) {}
	constexpr Vector3(const Vector2& v) noexcept : x(v.x), y(v.y), z(0.0f) {}
	constexpr Vector3(const Vector2& v, F32 z) noexcept : x(v.x), y(v.y), z(z) {}
	constexpr Vector3(F32 x, const Vector2& v) noexcept : x(x), y(v.x), z(v.y) {}
	constexpr Vector3(const Vector3& v) noexcept = default;
	constexpr Vector3(Vector3&& v) noexcept = default;

	constexpr Vector3& operator=(F32 f) noexcept { x = f; y = f; z = f; return *this; }
	constexpr Vector3& operator=(const Vector3& v) noexcept = default;
	constexpr Vector3& operator=(Vector3&& v) noexcept = default;

	constexpr Vector3& operator+=(F32 f) noexcept { x += f; y += f; z += f; return *this; }
	constexpr Vector3& operator-=(F32 f) noexcept { x -= f; y -= f; z -= f; return *this; }
	constexpr Vector3& operator*=(F32 f) noexcept { x *= f; y *= f; z *= f; return *this; }
	constexpr Vector3& operator/=(F32 f) noexcept { x /= f; y /= f; z /= f; return *this; }
	constexpr Vector3& operator%=(F32 f) noexcept { x = Math::Mod(x, f); y = Math::Mod(y, f); z = Math::Mod(z, f); return *this; }
	constexpr Vector3& operator+=(const Vector3& v) noexcept { x += v.x; y += v.y; z += v.z; return *this; }
	constexpr Vector3& operator-=(const Vector3& v) noexcept { x -= v.x; y -= v.y; z -= v.z; return *this; }
	constexpr Vector3& operator*=(const Vector3& v) noexcept { x *= v.x; y *= v.y; z *= v.z; return *this; }
	constexpr Vector3& operator/=(const Vector3& v) noexcept { x /= v.x; y /= v.y; z /= v.z; return *this; }
	constexpr Vector3& operator%=(const Vector3& v) noexcept { x = Math::Mod(x, v.x); y = Math::Mod(y, v.y); z = Math::Mod(z, v.z); return *this; }
	constexpr Vector3& operator*=(const Quaternion3& q) noexcept;

	constexpr Vector3 operator+(F32 f) const noexcept { return { x + f, y + f, z + f }; }
	constexpr Vector3 operator-(F32 f) const noexcept { return { x - f, y - f, z - f }; }
	constexpr Vector3 operator*(F32 f) const noexcept { return { x * f, y * f, z * f }; }
	constexpr Vector3 operator/(F32 f) const noexcept { return { x / f, y / f, z / f }; }
	constexpr Vector3 operator%(F32 f) const noexcept { return { Math::Mod(x, f), Math::Mod(y, f), Math::Mod(z, f) }; }
	constexpr Vector3 operator+(const Vector3& v) const noexcept { return { x + v.x, y + v.y, z + v.z }; }
	constexpr Vector3 operator-(const Vector3& v) const noexcept { return { x - v.x, y - v.y, z - v.z }; }
	constexpr Vector3 operator*(const Vector3& v) const noexcept { return { x * v.x, y * v.y, z * v.z }; }
	constexpr Vector3 operator/(const Vector3& v) const noexcept { return { x / v.x, y / v.y, z / v.z }; }
	constexpr Vector3 operator%(const Vector3& v) const noexcept { return { Math::Mod(x, v.x), Math::Mod(y, v.y), Math::Mod(z, v.z) }; }
	constexpr Vector3 operator*(const Quaternion3& q) const noexcept;

	constexpr bool operator==(const Vector3& v) const noexcept { return Math::IsZero(x - v.x) && Math::IsZero(y - v.y) && Math::IsZero(z - v.z); }
	constexpr bool operator!=(const Vector3& v) const noexcept { return !(*this == v); }
	constexpr bool operator>(const Vector3& v) const noexcept { return SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<(const Vector3& v) const noexcept { return SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool operator>=(const Vector3& v) const noexcept { return *this == v || SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<=(const Vector3& v) const noexcept { return *this == v || SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool IsZero() const noexcept { return Math::IsZero(x) && Math::IsZero(y) && Math::IsZero(z); }

	constexpr Vector3 operator-() const noexcept { return { -x, -y, -z }; }
	constexpr Vector3 operator~() const noexcept { return { -x, -y, -z }; }
	constexpr Vector3 operator!() const noexcept { return { -x, -y, -z }; }

	constexpr F32 SqrMagnitude() const noexcept { return x * x + y * y + z * z; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(x * x + y * y + z * z); }
	constexpr F32 Length() const noexcept { return Magnitude(); }
	constexpr F32 Dot() const noexcept { return x * x + y * y + z * z; }
	constexpr F32 Dot(const Vector3& v) const noexcept { return x * v.x + y * v.y + z * v.z; }
	constexpr F32 Dot(F32 vx, F32 vy, F32 vz) const noexcept { return x * vx + y * vy + z * vz; }
	constexpr F32 SqrDistance(const Vector3& v) const noexcept { return (*this - v).SqrMagnitude(); }
	constexpr F32 Distance(const Vector3& v) const noexcept { return (*this - v).Magnitude(); }
	constexpr Vector3& Normalize() noexcept { *this = Normalized(); return *this; }
	constexpr Vector3 Normalized() const noexcept { F32 m = Magnitude(); return Math::IsZero(m) ? Vector3{ 0.0f } : (*this) / m; }
	constexpr Vector3& Normalize(F32& magnitude) noexcept { *this = Normalized(magnitude); return *this; }
	constexpr Vector3 Normalized(F32& magnitude) const noexcept { magnitude = Magnitude(); return Math::IsZero(magnitude) ? Vector3{ 0.0f } : (*this) / magnitude; }
	constexpr F32 AngleBetween(const Vector3& v) const noexcept
	{
		F32 denom = Math::Sqrt(SqrMagnitude() * v.SqrMagnitude());
		if (Math::IsZero(denom)) { return 0.0f; }
		return Math::ACos(Math::Clamp(Dot(v) / denom, -1.0f, 1.0f)) * static_cast<F32>(RadToDeg);
	}
	constexpr Vector3 Projection(const Vector3& v) const noexcept { F32 d = v.SqrMagnitude(); return Math::IsZero(d) ? Vector3{ 0.0f } : v * (Dot(v) / d); }
	constexpr Vector3 OrthoProjection(const Vector3& v) const noexcept { return *this - Projection(v); }
	constexpr Vector3 Reflect(const Vector3& normal) const noexcept { return *this - normal * (2.0f * Dot(normal)); }
	constexpr Vector3 Cross(const Vector3& v) const noexcept { return { y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x }; }
	constexpr Vector3 Normal(const Vector3& v) const noexcept { return Cross(v).Normalized(); }

	constexpr Vector3& Rotate(const Vector3& center, const Quaternion3& quat) noexcept;
	constexpr Vector3 Rotated(const Vector3& center, const Quaternion3& quat) const noexcept;
	constexpr Vector3& Rotate(const Quaternion3& quat) noexcept;
	constexpr Vector3 Rotated(const Quaternion3& quat) const noexcept;

	constexpr Vector3& Clamp(const Vector3& minVal, const Vector3& maxVal) noexcept
	{
		x = Math::Clamp(x, minVal.x, maxVal.x);
		y = Math::Clamp(y, minVal.y, maxVal.y);
		z = Math::Clamp(z, minVal.z, maxVal.z);
		return *this;
	}
	constexpr Vector3 Clamped(const Vector3& minVal, const Vector3& maxVal) const noexcept
	{
		return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y), Math::Clamp(z, minVal.z, maxVal.z) };
	}
	constexpr Vector3& SetClosest(const Vector3& minVal, const Vector3& maxVal) noexcept
	{
		x = Math::Closest(x, minVal.x, maxVal.x);
		y = Math::Closest(y, minVal.y, maxVal.y);
		z = Math::Closest(z, minVal.z, maxVal.z);
		return *this;
	}
	constexpr Vector3 Closest(const Vector3& minVal, const Vector3& maxVal) const noexcept
	{
		return { Math::Closest(x, minVal.x, maxVal.x), Math::Closest(y, minVal.y, maxVal.y), Math::Closest(z, minVal.z, maxVal.z) };
	}

	constexpr Vector3 Abs() const noexcept { return { Math::Abs(x), Math::Abs(y), Math::Abs(z) }; }
	constexpr Vector3 Floor() const noexcept { return { Math::FloorF(x), Math::FloorF(y), Math::FloorF(z) }; }
	constexpr Vector3 Ceil() const noexcept { return { Math::CeilingF(x), Math::CeilingF(y), Math::CeilingF(z) }; }
	constexpr Vector3 Round() const noexcept { return { Math::Round(x), Math::Round(y), Math::Round(z) }; }
	constexpr Vector3 Min(const Vector3& other) const noexcept { return { Math::Min(x, other.x), Math::Min(y, other.y), Math::Min(z, other.z) }; }
	constexpr Vector3 Max(const Vector3& other) const noexcept { return { Math::Max(x, other.x), Math::Max(y, other.y), Math::Max(z, other.z) }; }
	constexpr bool Valid() const noexcept { return Math::IsValid(x) && Math::IsValid(y) && Math::IsValid(z); }

	static constexpr Vector3 Lerp(const Vector3& a, const Vector3& b, F32 t) noexcept { return a + (b - a) * t; }
	static constexpr Vector3 MoveTowards(const Vector3& current, const Vector3& target, F32 maxDelta) noexcept
	{
		Vector3 diff = target - current;
		F32 sqrDist = diff.SqrMagnitude();
		if (sqrDist == 0.0f || (maxDelta >= 0.0f && sqrDist <= maxDelta * maxDelta)) { return target; }
		return current + diff * (maxDelta / Math::Sqrt(sqrDist));
	}

	constexpr F32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	constexpr const F32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	F32* Data() noexcept { return &x; }
	const F32* Data() const noexcept { return &x; }

	constexpr Vector2 xx() const noexcept { return { x, x }; }
	constexpr Vector2 xy() const noexcept { return { x, y }; }
	constexpr Vector2 xz() const noexcept { return { x, z }; }
	constexpr Vector2 yx() const noexcept { return { y, x }; }
	constexpr Vector2 yy() const noexcept { return { y, y }; }
	constexpr Vector2 yz() const noexcept { return { y, z }; }
	constexpr Vector2 zx() const noexcept { return { z, x }; }
	constexpr Vector2 zy() const noexcept { return { z, y }; }
	constexpr Vector2 zz() const noexcept { return { z, z }; }
	constexpr Vector3 xxx() const noexcept { return { x, x, x }; }
	constexpr Vector3 xxy() const noexcept { return { x, x, y }; }
	constexpr Vector3 xxz() const noexcept { return { x, x, z }; }
	constexpr Vector3 xyx() const noexcept { return { x, y, x }; }
	constexpr Vector3 xyy() const noexcept { return { x, y, y }; }
	constexpr Vector3 xyz() const noexcept { return { x, y, z }; }
	constexpr Vector3 xzx() const noexcept { return { x, z, x }; }
	constexpr Vector3 xzy() const noexcept { return { x, z, y }; }
	constexpr Vector3 xzz() const noexcept { return { x, z, z }; }
	constexpr Vector3 yxx() const noexcept { return { y, x, x }; }
	constexpr Vector3 yxy() const noexcept { return { y, x, y }; }
	constexpr Vector3 yxz() const noexcept { return { y, x, z }; }
	constexpr Vector3 yyx() const noexcept { return { y, y, x }; }
	constexpr Vector3 yyy() const noexcept { return { y, y, y }; }
	constexpr Vector3 yyz() const noexcept { return { y, y, z }; }
	constexpr Vector3 yzx() const noexcept { return { y, z, x }; }
	constexpr Vector3 yzy() const noexcept { return { y, z, y }; }
	constexpr Vector3 yzz() const noexcept { return { y, z, z }; }
	constexpr Vector3 zxx() const noexcept { return { z, x, x }; }
	constexpr Vector3 zxy() const noexcept { return { z, x, y }; }
	constexpr Vector3 zxz() const noexcept { return { z, x, z }; }
	constexpr Vector3 zyx() const noexcept { return { z, y, x }; }
	constexpr Vector3 zyy() const noexcept { return { z, y, y }; }
	constexpr Vector3 zyz() const noexcept { return { z, y, z }; }
	constexpr Vector3 zzx() const noexcept { return { z, z, x }; }
	constexpr Vector3 zzy() const noexcept { return { z, z, y }; }
	constexpr Vector3 zzz() const noexcept { return { z, z, z }; }

	constexpr explicit operator Vector2() const noexcept { return { x, y }; }
	constexpr explicit operator Vector4() const noexcept;
	constexpr explicit operator Vector2Int() const noexcept;
	constexpr explicit operator Vector3Int() const noexcept;
	constexpr explicit operator Vector4Int() const noexcept;
	constexpr explicit operator Vector3UInt() const noexcept;

	static const Vector3 Zero;
	static const Vector3 One;
	static const Vector3 Left;
	static const Vector3 Right;
	static const Vector3 Up;
	static const Vector3 Down;
	static const Vector3 Forward;
	static const Vector3 Back;
};

inline constexpr Vector3 Vector3::Zero{ 0.0f, 0.0f, 0.0f };
inline constexpr Vector3 Vector3::One{ 1.0f, 1.0f, 1.0f };
inline constexpr Vector3 Vector3::Left{ -1.0f, 0.0f, 0.0f };
inline constexpr Vector3 Vector3::Right{ 1.0f, 0.0f, 0.0f };
inline constexpr Vector3 Vector3::Up{ 0.0f, 1.0f, 0.0f };
inline constexpr Vector3 Vector3::Down{ 0.0f, -1.0f, 0.0f };
inline constexpr Vector3 Vector3::Forward{ 0.0f, 0.0f, -1.0f };
inline constexpr Vector3 Vector3::Back{ 0.0f, 0.0f, 1.0f };

constexpr Vector3 operator+(F32 f, const Vector3& v) noexcept { return { f + v.x, f + v.y, f + v.z }; }
constexpr Vector3 operator-(F32 f, const Vector3& v) noexcept { return { f - v.x, f - v.y, f - v.z }; }
constexpr Vector3 operator*(F32 f, const Vector3& v) noexcept { return { f * v.x, f * v.y, f * v.z }; }
constexpr Vector3 operator/(F32 f, const Vector3& v) noexcept { return { f / v.x, f / v.y, f / v.z }; }

// ============================================================================
// Vector4 (F32)
// ============================================================================

struct Vector4
{
	F32 x, y, z, w;

	constexpr Vector4() noexcept : x(0.0f), y(0.0f), z(0.0f), w(0.0f) {}
	constexpr Vector4(F32 f) noexcept : x(f), y(f), z(f), w(f) {}
	constexpr Vector4(F32 x, F32 y, F32 z, F32 w) noexcept : x(x), y(y), z(z), w(w) {}
	constexpr Vector4(const Vector2& a, const Vector2& b) noexcept : x(a.x), y(a.y), z(b.x), w(b.y) {}
	constexpr Vector4(const Vector2& a, F32 z, F32 w) noexcept : x(a.x), y(a.y), z(z), w(w) {}
	constexpr Vector4(F32 x, const Vector2& a, F32 w) noexcept : x(x), y(a.x), z(a.y), w(w) {}
	constexpr Vector4(const Vector3& v, F32 w) noexcept : x(v.x), y(v.y), z(v.z), w(w) {}
	constexpr Vector4(const Vector4& v) noexcept = default;
	constexpr Vector4(Vector4&& v) noexcept = default;

	constexpr Vector4& operator=(F32 f) noexcept { x = f; y = f; z = f; w = f; return *this; }
	constexpr Vector4& operator=(const Vector4& v) noexcept = default;
	constexpr Vector4& operator=(Vector4&& v) noexcept = default;

	constexpr Vector4& operator+=(F32 f) noexcept { x += f; y += f; z += f; w += f; return *this; }
	constexpr Vector4& operator-=(F32 f) noexcept { x -= f; y -= f; z -= f; w -= f; return *this; }
	constexpr Vector4& operator*=(F32 f) noexcept { x *= f; y *= f; z *= f; w *= f; return *this; }
	constexpr Vector4& operator/=(F32 f) noexcept { x /= f; y /= f; z /= f; w /= f; return *this; }
	constexpr Vector4& operator%=(F32 f) noexcept { x = Math::Mod(x, f); y = Math::Mod(y, f); z = Math::Mod(z, f); w = Math::Mod(w, f); return *this; }
	constexpr Vector4& operator+=(const Vector4& v) noexcept { x += v.x; y += v.y; z += v.z; w += v.w; return *this; }
	constexpr Vector4& operator-=(const Vector4& v) noexcept { x -= v.x; y -= v.y; z -= v.z; w -= v.w; return *this; }
	constexpr Vector4& operator*=(const Vector4& v) noexcept { x *= v.x; y *= v.y; z *= v.z; w *= v.w; return *this; }
	constexpr Vector4& operator/=(const Vector4& v) noexcept { x /= v.x; y /= v.y; z /= v.z; w /= v.w; return *this; }
	constexpr Vector4& operator%=(const Vector4& v) noexcept { x = Math::Mod(x, v.x); y = Math::Mod(y, v.y); z = Math::Mod(z, v.z); w = Math::Mod(w, v.w); return *this; }

	constexpr Vector4 operator+(F32 f) const noexcept { return { x + f, y + f, z + f, w + f }; }
	constexpr Vector4 operator-(F32 f) const noexcept { return { x - f, y - f, z - f, w - f }; }
	constexpr Vector4 operator*(F32 f) const noexcept { return { x * f, y * f, z * f, w * f }; }
	constexpr Vector4 operator/(F32 f) const noexcept { return { x / f, y / f, z / f, w / f }; }
	constexpr Vector4 operator%(F32 f) const noexcept { return { Math::Mod(x, f), Math::Mod(y, f), Math::Mod(z, f), Math::Mod(w, f) }; }
	constexpr Vector4 operator+(const Vector4& v) const noexcept { return { x + v.x, y + v.y, z + v.z, w + v.w }; }
	constexpr Vector4 operator-(const Vector4& v) const noexcept { return { x - v.x, y - v.y, z - v.z, w - v.w }; }
	constexpr Vector4 operator*(const Vector4& v) const noexcept { return { x * v.x, y * v.y, z * v.z, w * v.w }; }
	constexpr Vector4 operator/(const Vector4& v) const noexcept { return { x / v.x, y / v.y, z / v.z, w / v.w }; }
	constexpr Vector4 operator%(const Vector4& v) const noexcept { return { Math::Mod(x, v.x), Math::Mod(y, v.y), Math::Mod(z, v.z), Math::Mod(w, v.w) }; }

	constexpr bool operator==(const Vector4& v) const noexcept { return Math::IsZero(x - v.x) && Math::IsZero(y - v.y) && Math::IsZero(z - v.z) && Math::IsZero(w - v.w); }
	constexpr bool operator!=(const Vector4& v) const noexcept { return !(*this == v); }
	constexpr bool operator>(const Vector4& v) const noexcept { return SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<(const Vector4& v) const noexcept { return SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool operator>=(const Vector4& v) const noexcept { return *this == v || SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<=(const Vector4& v) const noexcept { return *this == v || SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool IsZero() const noexcept { return Math::IsZero(x) && Math::IsZero(y) && Math::IsZero(z) && Math::IsZero(w); }

	constexpr Vector4 operator-() const noexcept { return { -x, -y, -z, -w }; }
	constexpr Vector4 operator~() const noexcept { return { -x, -y, -z, -w }; }
	constexpr Vector4 operator!() const noexcept { return { -x, -y, -z, -w }; }

	constexpr F32 SqrMagnitude() const noexcept { return x * x + y * y + z * z + w * w; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(x * x + y * y + z * z + w * w); }
	constexpr F32 Length() const noexcept { return Magnitude(); }
	constexpr F32 Dot(const Vector4& v) const noexcept { return x * v.x + y * v.y + z * v.z + w * v.w; }
	constexpr F32 Dot(F32 vx, F32 vy, F32 vz, F32 vw) const noexcept { return x * vx + y * vy + z * vz + w * vw; }
	constexpr F32 SqrDistance(const Vector4& v) const noexcept { return (*this - v).SqrMagnitude(); }
	constexpr F32 Distance(const Vector4& v) const noexcept { return (*this - v).Magnitude(); }
	constexpr Vector4& Normalize() noexcept { *this = Normalized(); return *this; }
	constexpr Vector4 Normalized() const noexcept { F32 m = Magnitude(); return Math::IsZero(m) ? Vector4{ 0.0f } : (*this) / m; }
	constexpr Vector4 Projection(const Vector4& v) const noexcept { F32 d = v.SqrMagnitude(); return Math::IsZero(d) ? Vector4{ 0.0f } : v * (Dot(v) / d); }
	constexpr Vector4 OrthoProjection(const Vector4& v) const noexcept { return *this - Projection(v); }
	constexpr Vector4& Clamp(const Vector4& minVal, const Vector4& maxVal) noexcept
	{
		x = Math::Clamp(x, minVal.x, maxVal.x);
		y = Math::Clamp(y, minVal.y, maxVal.y);
		z = Math::Clamp(z, minVal.z, maxVal.z);
		w = Math::Clamp(w, minVal.w, maxVal.w);
		return *this;
	}
	constexpr Vector4 Clamped(const Vector4& minVal, const Vector4& maxVal) const noexcept
	{
		return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y), Math::Clamp(z, minVal.z, maxVal.z), Math::Clamp(w, minVal.w, maxVal.w) };
	}
	constexpr Vector4& SetClosest(const Vector4& minVal, const Vector4& maxVal) noexcept
	{
		x = Math::Closest(x, minVal.x, maxVal.x);
		y = Math::Closest(y, minVal.y, maxVal.y);
		z = Math::Closest(z, minVal.z, maxVal.z);
		w = Math::Closest(w, minVal.w, maxVal.w);
		return *this;
	}
	constexpr Vector4 Closest(const Vector4& minVal, const Vector4& maxVal) const noexcept
	{
		return { Math::Closest(x, minVal.x, maxVal.x), Math::Closest(y, minVal.y, maxVal.y), Math::Closest(z, minVal.z, maxVal.z), Math::Closest(w, minVal.w, maxVal.w) };
	}

	constexpr Vector4 Abs() const noexcept { return { Math::Abs(x), Math::Abs(y), Math::Abs(z), Math::Abs(w) }; }
	constexpr Vector4 Floor() const noexcept { return { Math::FloorF(x), Math::FloorF(y), Math::FloorF(z), Math::FloorF(w) }; }
	constexpr Vector4 Ceil() const noexcept { return { Math::CeilingF(x), Math::CeilingF(y), Math::CeilingF(z), Math::CeilingF(w) }; }
	constexpr Vector4 Round() const noexcept { return { Math::Round(x), Math::Round(y), Math::Round(z), Math::Round(w) }; }
	constexpr Vector4 Min(const Vector4& other) const noexcept { return { Math::Min(x, other.x), Math::Min(y, other.y), Math::Min(z, other.z), Math::Min(w, other.w) }; }
	constexpr Vector4 Max(const Vector4& other) const noexcept { return { Math::Max(x, other.x), Math::Max(y, other.y), Math::Max(z, other.z), Math::Max(w, other.w) }; }
	constexpr bool Valid() const noexcept { return Math::IsValid(x) && Math::IsValid(y) && Math::IsValid(z) && Math::IsValid(w); }

	static constexpr Vector4 Lerp(const Vector4& a, const Vector4& b, F32 t) noexcept { return a + (b - a) * t; }

	constexpr F32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	constexpr const F32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	F32* Data() noexcept { return &x; }
	const F32* Data() const noexcept { return &x; }

	constexpr Vector2 xx() const noexcept { return { x, x }; }
	constexpr Vector2 xy() const noexcept { return { x, y }; }
	constexpr Vector2 xz() const noexcept { return { x, z }; }
	constexpr Vector2 xw() const noexcept { return { x, w }; }
	constexpr Vector2 yx() const noexcept { return { y, x }; }
	constexpr Vector2 yy() const noexcept { return { y, y }; }
	constexpr Vector2 yz() const noexcept { return { y, z }; }
	constexpr Vector2 yw() const noexcept { return { y, w }; }
	constexpr Vector2 zx() const noexcept { return { z, x }; }
	constexpr Vector2 zy() const noexcept { return { z, y }; }
	constexpr Vector2 zz() const noexcept { return { z, z }; }
	constexpr Vector2 zw() const noexcept { return { z, w }; }
	constexpr Vector2 wx() const noexcept { return { w, x }; }
	constexpr Vector2 wy() const noexcept { return { w, y }; }
	constexpr Vector2 wz() const noexcept { return { w, z }; }
	constexpr Vector2 ww() const noexcept { return { w, w }; }
	constexpr Vector3 xyz() const noexcept { return { x, y, z }; }
	constexpr Vector3 xzy() const noexcept { return { x, z, y }; }
	constexpr Vector3 yxz() const noexcept { return { y, x, z }; }
	constexpr Vector3 zyx() const noexcept { return { z, y, x }; }
	constexpr Vector4 xyzw() const noexcept { return { x, y, z, w }; }
	constexpr Vector4 wzyx() const noexcept { return { w, z, y, x }; }

	constexpr explicit operator Vector2() const noexcept { return { x, y }; }
	constexpr explicit operator Vector3() const noexcept { return { x, y, z }; }
	constexpr explicit operator Vector2Int() const noexcept;
	constexpr explicit operator Vector3Int() const noexcept;
	constexpr explicit operator Vector4Int() const noexcept;
	constexpr explicit operator Vector4UInt() const noexcept;

	static const Vector4 Zero;
	static const Vector4 One;
	static const Vector4 Left;
	static const Vector4 Right;
	static const Vector4 Up;
	static const Vector4 Down;
	static const Vector4 Forward;
	static const Vector4 Back;
	static const Vector4 In;
	static const Vector4 Out;
};

inline constexpr Vector4 Vector4::Zero{ 0.0f, 0.0f, 0.0f, 0.0f };
inline constexpr Vector4 Vector4::One{ 1.0f, 1.0f, 1.0f, 1.0f };
inline constexpr Vector4 Vector4::Left{ -1.0f, 0.0f, 0.0f, 0.0f };
inline constexpr Vector4 Vector4::Right{ 1.0f, 0.0f, 0.0f, 0.0f };
inline constexpr Vector4 Vector4::Up{ 0.0f, 1.0f, 0.0f, 0.0f };
inline constexpr Vector4 Vector4::Down{ 0.0f, -1.0f, 0.0f, 0.0f };
inline constexpr Vector4 Vector4::Forward{ 0.0f, 0.0f, -1.0f, 0.0f };
inline constexpr Vector4 Vector4::Back{ 0.0f, 0.0f, 1.0f, 0.0f };
inline constexpr Vector4 Vector4::In{ 0.0f, 0.0f, 0.0f, 1.0f };
inline constexpr Vector4 Vector4::Out{ 0.0f, 0.0f, 0.0f, -1.0f };

constexpr Vector4 operator+(F32 f, const Vector4& v) noexcept { return { f + v.x, f + v.y, f + v.z, f + v.w }; }
constexpr Vector4 operator-(F32 f, const Vector4& v) noexcept { return { f - v.x, f - v.y, f - v.z, f - v.w }; }
constexpr Vector4 operator*(F32 f, const Vector4& v) noexcept { return { f * v.x, f * v.y, f * v.z, f * v.w }; }
constexpr Vector4 operator/(F32 f, const Vector4& v) noexcept { return { f / v.x, f / v.y, f / v.z, f / v.w }; }

// ============================================================================
// Vector2Int / Vector3Int / Vector4Int (I32)
// ============================================================================

struct Vector2Int
{
	I32 x, y;

	constexpr Vector2Int() noexcept : x(0), y(0) {}
	constexpr Vector2Int(I32 i) noexcept : x(i), y(i) {}
	constexpr Vector2Int(I32 x, I32 y) noexcept : x(x), y(y) {}
	constexpr Vector2Int(const Vector2Int& v) noexcept = default;
	constexpr Vector2Int(Vector2Int&& v) noexcept = default;

	constexpr Vector2Int& operator=(I32 i) noexcept { x = i; y = i; return *this; }
	constexpr Vector2Int& operator=(const Vector2Int& v) noexcept = default;
	constexpr Vector2Int& operator=(Vector2Int&& v) noexcept = default;

	constexpr Vector2Int& operator+=(I32 i) noexcept { x += i; y += i; return *this; }
	constexpr Vector2Int& operator-=(I32 i) noexcept { x -= i; y -= i; return *this; }
	constexpr Vector2Int& operator*=(I32 i) noexcept { x *= i; y *= i; return *this; }
	constexpr Vector2Int& operator/=(I32 i) noexcept { x /= i; y /= i; return *this; }
	constexpr Vector2Int& operator%=(I32 i) noexcept { x %= i; y %= i; return *this; }
	constexpr Vector2Int& operator+=(const Vector2Int& v) noexcept { x += v.x; y += v.y; return *this; }
	constexpr Vector2Int& operator-=(const Vector2Int& v) noexcept { x -= v.x; y -= v.y; return *this; }
	constexpr Vector2Int& operator*=(const Vector2Int& v) noexcept { x *= v.x; y *= v.y; return *this; }
	constexpr Vector2Int& operator/=(const Vector2Int& v) noexcept { x /= v.x; y /= v.y; return *this; }
	constexpr Vector2Int& operator%=(const Vector2Int& v) noexcept { x %= v.x; y %= v.y; return *this; }

	constexpr Vector2Int operator+(I32 i) const noexcept { return { x + i, y + i }; }
	constexpr Vector2Int operator-(I32 i) const noexcept { return { x - i, y - i }; }
	constexpr Vector2Int operator*(I32 i) const noexcept { return { x * i, y * i }; }
	constexpr Vector2Int operator/(I32 i) const noexcept { return { x / i, y / i }; }
	constexpr Vector2Int operator%(I32 i) const noexcept { return { x % i, y % i }; }
	constexpr Vector2Int operator+(const Vector2Int& v) const noexcept { return { x + v.x, y + v.y }; }
	constexpr Vector2Int operator-(const Vector2Int& v) const noexcept { return { x - v.x, y - v.y }; }
	constexpr Vector2Int operator*(const Vector2Int& v) const noexcept { return { x * v.x, y * v.y }; }
	constexpr Vector2Int operator/(const Vector2Int& v) const noexcept { return { x / v.x, y / v.y }; }
	constexpr Vector2Int operator%(const Vector2Int& v) const noexcept { return { x % v.x, y % v.y }; }

	constexpr bool operator==(const Vector2Int& v) const noexcept { return x == v.x && y == v.y; }
	constexpr bool operator!=(const Vector2Int& v) const noexcept { return x != v.x || y != v.y; }
	constexpr bool operator>(const Vector2Int& v) const noexcept { return SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<(const Vector2Int& v) const noexcept { return SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool operator>=(const Vector2Int& v) const noexcept { return *this == v || SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<=(const Vector2Int& v) const noexcept { return *this == v || SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool IsZero() const noexcept { return x == 0 && y == 0; }

	constexpr Vector2Int operator-() const noexcept { return { -x, -y }; }
	constexpr Vector2Int operator~() const noexcept { return { ~x, ~y }; }
	constexpr Vector2Int operator!() const noexcept { return { !x, !y }; }

	constexpr I32 SqrMagnitude() const noexcept { return x * x + y * y; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(static_cast<F32>(x * x + y * y)); }
	constexpr I32 Dot(const Vector2Int& v) const noexcept { return x * v.x + y * v.y; }
	constexpr I32 Dot(I32 vx, I32 vy) const noexcept { return x * vx + y * vy; }
	constexpr Vector2Int Abs() const noexcept { return { Math::Abs(x), Math::Abs(y) }; }
	constexpr Vector2Int Min(const Vector2Int& other) const noexcept { return { Math::Min(x, other.x), Math::Min(y, other.y) }; }
	constexpr Vector2Int Max(const Vector2Int& other) const noexcept { return { Math::Max(x, other.x), Math::Max(y, other.y) }; }
	constexpr Vector2Int& Clamp(const Vector2Int& minVal, const Vector2Int& maxVal) noexcept { x = Math::Clamp(x, minVal.x, maxVal.x); y = Math::Clamp(y, minVal.y, maxVal.y); return *this; }
	constexpr Vector2Int Clamped(const Vector2Int& minVal, const Vector2Int& maxVal) const noexcept { return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y) }; }
	constexpr Vector2Int& SetClosest(const Vector2Int& minVal, const Vector2Int& maxVal) noexcept { x = Math::Closest(x, minVal.x, maxVal.x); y = Math::Closest(y, minVal.y, maxVal.y); return *this; }
	constexpr Vector2Int Closest(const Vector2Int& minVal, const Vector2Int& maxVal) const noexcept { return { Math::Closest(x, minVal.x, maxVal.x), Math::Closest(y, minVal.y, maxVal.y) }; }

	constexpr I32& operator[](U64 i) noexcept { return i == 0 ? x : y; }
	constexpr const I32& operator[](U64 i) const noexcept { return i == 0 ? x : y; }
	I32* Data() noexcept { return &x; }
	const I32* Data() const noexcept { return &x; }

	constexpr Vector2Int xx() const noexcept { return { x, x }; }
	constexpr Vector2Int xy() const noexcept { return { x, y }; }
	constexpr Vector2Int yx() const noexcept { return { y, x }; }
	constexpr Vector2Int yy() const noexcept { return { y, y }; }

	constexpr explicit operator Vector2() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y) }; }
	constexpr explicit operator Vector3() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), 0.0f }; }
	constexpr explicit operator Vector4() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), 0.0f, 0.0f }; }
	constexpr explicit operator Vector3Int() const noexcept;
	constexpr explicit operator Vector4Int() const noexcept;
	constexpr explicit operator Vector2UInt() const noexcept;

	static const Vector2Int Zero;
	static const Vector2Int One;
	static const Vector2Int Left;
	static const Vector2Int Right;
	static const Vector2Int Up;
	static const Vector2Int Down;
};

inline constexpr Vector2Int Vector2Int::Zero{ 0, 0 };
inline constexpr Vector2Int Vector2Int::One{ 1, 1 };
inline constexpr Vector2Int Vector2Int::Left{ -1, 0 };
inline constexpr Vector2Int Vector2Int::Right{ 1, 0 };
inline constexpr Vector2Int Vector2Int::Up{ 0, 1 };
inline constexpr Vector2Int Vector2Int::Down{ 0, -1 };

constexpr Vector2Int operator+(I32 i, const Vector2Int& v) noexcept { return { i + v.x, i + v.y }; }
constexpr Vector2Int operator-(I32 i, const Vector2Int& v) noexcept { return { i - v.x, i - v.y }; }
constexpr Vector2Int operator*(I32 i, const Vector2Int& v) noexcept { return { i * v.x, i * v.y }; }

struct Vector3Int
{
	I32 x, y, z;

	constexpr Vector3Int() noexcept : x(0), y(0), z(0) {}
	constexpr Vector3Int(I32 i) noexcept : x(i), y(i), z(i) {}
	constexpr Vector3Int(I32 x, I32 y, I32 z) noexcept : x(x), y(y), z(z) {}
	constexpr Vector3Int(const Vector2Int& v, I32 z = 0) noexcept : x(v.x), y(v.y), z(z) {}
	constexpr Vector3Int(const Vector3Int& v) noexcept = default;
	constexpr Vector3Int(Vector3Int&& v) noexcept = default;

	constexpr Vector3Int& operator=(I32 i) noexcept { x = i; y = i; z = i; return *this; }
	constexpr Vector3Int& operator=(const Vector3Int& v) noexcept = default;
	constexpr Vector3Int& operator=(Vector3Int&& v) noexcept = default;

	constexpr Vector3Int& operator+=(I32 i) noexcept { x += i; y += i; z += i; return *this; }
	constexpr Vector3Int& operator-=(I32 i) noexcept { x -= i; y -= i; z -= i; return *this; }
	constexpr Vector3Int& operator*=(I32 i) noexcept { x *= i; y *= i; z *= i; return *this; }
	constexpr Vector3Int& operator/=(I32 i) noexcept { x /= i; y /= i; z /= i; return *this; }
	constexpr Vector3Int& operator%=(I32 i) noexcept { x %= i; y %= i; z %= i; return *this; }
	constexpr Vector3Int& operator+=(const Vector3Int& v) noexcept { x += v.x; y += v.y; z += v.z; return *this; }
	constexpr Vector3Int& operator-=(const Vector3Int& v) noexcept { x -= v.x; y -= v.y; z -= v.z; return *this; }
	constexpr Vector3Int& operator*=(const Vector3Int& v) noexcept { x *= v.x; y *= v.y; z *= v.z; return *this; }
	constexpr Vector3Int& operator/=(const Vector3Int& v) noexcept { x /= v.x; y /= v.y; z /= v.z; return *this; }
	constexpr Vector3Int& operator%=(const Vector3Int& v) noexcept { x %= v.x; y %= v.y; z %= v.z; return *this; }

	constexpr Vector3Int operator+(I32 i) const noexcept { return { x + i, y + i, z + i }; }
	constexpr Vector3Int operator-(I32 i) const noexcept { return { x - i, y - i, z - i }; }
	constexpr Vector3Int operator*(I32 i) const noexcept { return { x * i, y * i, z * i }; }
	constexpr Vector3Int operator/(I32 i) const noexcept { return { x / i, y / i, z / i }; }
	constexpr Vector3Int operator%(I32 i) const noexcept { return { x % i, y % i, z % i }; }
	constexpr Vector3Int operator+(const Vector3Int& v) const noexcept { return { x + v.x, y + v.y, z + v.z }; }
	constexpr Vector3Int operator-(const Vector3Int& v) const noexcept { return { x - v.x, y - v.y, z - v.z }; }
	constexpr Vector3Int operator*(const Vector3Int& v) const noexcept { return { x * v.x, y * v.y, z * v.z }; }
	constexpr Vector3Int operator/(const Vector3Int& v) const noexcept { return { x / v.x, y / v.y, z / v.z }; }
	constexpr Vector3Int operator%(const Vector3Int& v) const noexcept { return { x % v.x, y % v.y, z % v.z }; }

	constexpr bool operator==(const Vector3Int& v) const noexcept { return x == v.x && y == v.y && z == v.z; }
	constexpr bool operator!=(const Vector3Int& v) const noexcept { return !(*this == v); }
	constexpr bool operator>(const Vector3Int& v) const noexcept { return SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<(const Vector3Int& v) const noexcept { return SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool operator>=(const Vector3Int& v) const noexcept { return *this == v || SqrMagnitude() > v.SqrMagnitude(); }
	constexpr bool operator<=(const Vector3Int& v) const noexcept { return *this == v || SqrMagnitude() < v.SqrMagnitude(); }
	constexpr bool IsZero() const noexcept { return x == 0 && y == 0 && z == 0; }

	constexpr Vector3Int operator-() const noexcept { return { -x, -y, -z }; }
	constexpr Vector3Int operator~() const noexcept { return { ~x, ~y, ~z }; }
	constexpr Vector3Int operator!() const noexcept { return { !x, !y, !z }; }

	constexpr I32 SqrMagnitude() const noexcept { return x * x + y * y + z * z; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(static_cast<F32>(x * x + y * y + z * z)); }
	constexpr I32 Dot(const Vector3Int& v) const noexcept { return x * v.x + y * v.y + z * v.z; }
	constexpr I32 Dot(I32 vx, I32 vy, I32 vz) const noexcept { return x * vx + y * vy + z * vz; }
	constexpr Vector3Int Abs() const noexcept { return { Math::Abs(x), Math::Abs(y), Math::Abs(z) }; }
	constexpr Vector3Int Min(const Vector3Int& other) const noexcept { return { Math::Min(x, other.x), Math::Min(y, other.y), Math::Min(z, other.z) }; }
	constexpr Vector3Int Max(const Vector3Int& other) const noexcept { return { Math::Max(x, other.x), Math::Max(y, other.y), Math::Max(z, other.z) }; }
	constexpr Vector3Int& Clamp(const Vector3Int& minVal, const Vector3Int& maxVal) noexcept { x = Math::Clamp(x, minVal.x, maxVal.x); y = Math::Clamp(y, minVal.y, maxVal.y); z = Math::Clamp(z, minVal.z, maxVal.z); return *this; }
	constexpr Vector3Int Clamped(const Vector3Int& minVal, const Vector3Int& maxVal) const noexcept { return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y), Math::Clamp(z, minVal.z, maxVal.z) }; }

	constexpr I32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	constexpr const I32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	I32* Data() noexcept { return &x; }
	const I32* Data() const noexcept { return &x; }

	constexpr Vector2Int xy() const noexcept { return { x, y }; }
	constexpr Vector2Int xz() const noexcept { return { x, z }; }
	constexpr Vector2Int yz() const noexcept { return { y, z }; }
	constexpr Vector3Int xyz() const noexcept { return { x, y, z }; }

	constexpr explicit operator Vector2() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y) }; }
	constexpr explicit operator Vector3() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z) }; }
	constexpr explicit operator Vector4() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z), 0.0f }; }
	constexpr explicit operator Vector2Int() const noexcept { return { x, y }; }
	constexpr explicit operator Vector4Int() const noexcept;
	constexpr explicit operator Vector3UInt() const noexcept;

	static const Vector3Int Zero;
	static const Vector3Int One;
	static const Vector3Int Left;
	static const Vector3Int Right;
	static const Vector3Int Up;
	static const Vector3Int Down;
	static const Vector3Int Forward;
	static const Vector3Int Back;
};

inline constexpr Vector3Int Vector3Int::Zero{ 0, 0, 0 };
inline constexpr Vector3Int Vector3Int::One{ 1, 1, 1 };
inline constexpr Vector3Int Vector3Int::Left{ -1, 0, 0 };
inline constexpr Vector3Int Vector3Int::Right{ 1, 0, 0 };
inline constexpr Vector3Int Vector3Int::Up{ 0, 1, 0 };
inline constexpr Vector3Int Vector3Int::Down{ 0, -1, 0 };
inline constexpr Vector3Int Vector3Int::Forward{ 0, 0, -1 };
inline constexpr Vector3Int Vector3Int::Back{ 0, 0, 1 };

struct Vector4Int
{
	I32 x, y, z, w;

	constexpr Vector4Int() noexcept : x(0), y(0), z(0), w(0) {}
	constexpr Vector4Int(I32 i) noexcept : x(i), y(i), z(i), w(i) {}
	constexpr Vector4Int(I32 x, I32 y, I32 z, I32 w) noexcept : x(x), y(y), z(z), w(w) {}
	constexpr Vector4Int(const Vector4Int& v) noexcept = default;
	constexpr Vector4Int(Vector4Int&& v) noexcept = default;

	constexpr Vector4Int& operator=(I32 i) noexcept { x = i; y = i; z = i; w = i; return *this; }
	constexpr Vector4Int& operator=(const Vector4Int& v) noexcept = default;
	constexpr Vector4Int& operator=(Vector4Int&& v) noexcept = default;

	constexpr Vector4Int& operator+=(I32 i) noexcept { x += i; y += i; z += i; w += i; return *this; }
	constexpr Vector4Int& operator-=(I32 i) noexcept { x -= i; y -= i; z -= i; w -= i; return *this; }
	constexpr Vector4Int& operator*=(I32 i) noexcept { x *= i; y *= i; z *= i; w *= i; return *this; }
	constexpr Vector4Int& operator/=(I32 i) noexcept { x /= i; y /= i; z /= i; w /= i; return *this; }
	constexpr Vector4Int& operator%=(I32 i) noexcept { x %= i; y %= i; z %= i; w %= i; return *this; }
	constexpr Vector4Int& operator+=(const Vector4Int& v) noexcept { x += v.x; y += v.y; z += v.z; w += v.w; return *this; }
	constexpr Vector4Int& operator-=(const Vector4Int& v) noexcept { x -= v.x; y -= v.y; z -= v.z; w -= v.w; return *this; }
	constexpr Vector4Int& operator*=(const Vector4Int& v) noexcept { x *= v.x; y *= v.y; z *= v.z; w *= v.w; return *this; }
	constexpr Vector4Int& operator/=(const Vector4Int& v) noexcept { x /= v.x; y /= v.y; z /= v.z; w /= v.w; return *this; }
	constexpr Vector4Int& operator%=(const Vector4Int& v) noexcept { x %= v.x; y %= v.y; z %= v.z; w %= v.w; return *this; }

	constexpr Vector4Int operator+(I32 i) const noexcept { return { x + i, y + i, z + i, w + i }; }
	constexpr Vector4Int operator-(I32 i) const noexcept { return { x - i, y - i, z - i, w - i }; }
	constexpr Vector4Int operator*(I32 i) const noexcept { return { x * i, y * i, z * i, w * i }; }
	constexpr Vector4Int operator/(I32 i) const noexcept { return { x / i, y / i, z / i, w / i }; }
	constexpr Vector4Int operator%(I32 i) const noexcept { return { x % i, y % i, z % i, w % i }; }
	constexpr Vector4Int operator+(const Vector4Int& v) const noexcept { return { x + v.x, y + v.y, z + v.z, w + v.w }; }
	constexpr Vector4Int operator-(const Vector4Int& v) const noexcept { return { x - v.x, y - v.y, z - v.z, w - v.w }; }
	constexpr Vector4Int operator*(const Vector4Int& v) const noexcept { return { x * v.x, y * v.y, z * v.z, w * v.w }; }
	constexpr Vector4Int operator/(const Vector4Int& v) const noexcept { return { x / v.x, y / v.y, z / v.z, w / v.w }; }
	constexpr Vector4Int operator%(const Vector4Int& v) const noexcept { return { x % v.x, y % v.y, z % v.z, w % v.w }; }

	constexpr bool operator==(const Vector4Int& v) const noexcept { return x == v.x && y == v.y && z == v.z && w == v.w; }
	constexpr bool operator!=(const Vector4Int& v) const noexcept { return !(*this == v); }
	constexpr bool IsZero() const noexcept { return x == 0 && y == 0 && z == 0 && w == 0; }

	constexpr Vector4Int operator-() const noexcept { return { -x, -y, -z, -w }; }
	constexpr Vector4Int operator~() const noexcept { return { ~x, ~y, ~z, ~w }; }
	constexpr Vector4Int operator!() const noexcept { return { !x, !y, !z, !w }; }

	constexpr I32 SqrMagnitude() const noexcept { return x * x + y * y + z * z + w * w; }
	constexpr F32 Magnitude() const noexcept { return Math::Sqrt(static_cast<F32>(x * x + y * y + z * z + w * w)); }
	constexpr I32 Dot(const Vector4Int& v) const noexcept { return x * v.x + y * v.y + z * v.z + w * v.w; }
	constexpr Vector4Int& Clamp(const Vector4Int& minVal, const Vector4Int& maxVal) noexcept { x = Math::Clamp(x, minVal.x, maxVal.x); y = Math::Clamp(y, minVal.y, maxVal.y); z = Math::Clamp(z, minVal.z, maxVal.z); w = Math::Clamp(w, minVal.w, maxVal.w); return *this; }
	constexpr Vector4Int Clamped(const Vector4Int& minVal, const Vector4Int& maxVal) const noexcept { return { Math::Clamp(x, minVal.x, maxVal.x), Math::Clamp(y, minVal.y, maxVal.y), Math::Clamp(z, minVal.z, maxVal.z), Math::Clamp(w, minVal.w, maxVal.w) }; }

	constexpr I32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	constexpr const I32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	I32* Data() noexcept { return &x; }
	const I32* Data() const noexcept { return &x; }

	constexpr Vector2Int xy() const noexcept { return { x, y }; }
	constexpr Vector3Int xyz() const noexcept { return { x, y, z }; }

	constexpr explicit operator Vector2() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y) }; }
	constexpr explicit operator Vector3() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z) }; }
	constexpr explicit operator Vector4() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z), static_cast<F32>(w) }; }
	constexpr explicit operator Vector2Int() const noexcept { return { x, y }; }
	constexpr explicit operator Vector3Int() const noexcept { return { x, y, z }; }

	static const Vector4Int Zero;
	static const Vector4Int One;
};

inline constexpr Vector4Int Vector4Int::Zero{ 0, 0, 0, 0 };
inline constexpr Vector4Int Vector4Int::One{ 1, 1, 1, 1 };

// ============================================================================
// Vector2UInt / Vector3UInt / Vector4UInt (U32)
// ============================================================================

struct Vector2UInt
{
	U32 x, y;

	constexpr Vector2UInt() noexcept : x(0u), y(0u) {}
	constexpr Vector2UInt(U32 u) noexcept : x(u), y(u) {}
	constexpr Vector2UInt(U32 x, U32 y) noexcept : x(x), y(y) {}
	constexpr Vector2UInt(const Vector2UInt& v) noexcept = default;
	constexpr Vector2UInt(Vector2UInt&& v) noexcept = default;

	constexpr Vector2UInt& operator=(U32 u) noexcept { x = u; y = u; return *this; }
	constexpr Vector2UInt& operator=(const Vector2UInt& v) noexcept = default;
	constexpr Vector2UInt& operator=(Vector2UInt&& v) noexcept = default;

	constexpr Vector2UInt& operator+=(U32 u) noexcept { x += u; y += u; return *this; }
	constexpr Vector2UInt& operator-=(U32 u) noexcept { x -= u; y -= u; return *this; }
	constexpr Vector2UInt& operator*=(U32 u) noexcept { x *= u; y *= u; return *this; }
	constexpr Vector2UInt& operator/=(U32 u) noexcept { x /= u; y /= u; return *this; }
	constexpr Vector2UInt& operator%=(U32 u) noexcept { x %= u; y %= u; return *this; }
	constexpr Vector2UInt& operator+=(const Vector2UInt& v) noexcept { x += v.x; y += v.y; return *this; }
	constexpr Vector2UInt& operator-=(const Vector2UInt& v) noexcept { x -= v.x; y -= v.y; return *this; }
	constexpr Vector2UInt& operator*=(const Vector2UInt& v) noexcept { x *= v.x; y *= v.y; return *this; }
	constexpr Vector2UInt& operator/=(const Vector2UInt& v) noexcept { x /= v.x; y /= v.y; return *this; }
	constexpr Vector2UInt& operator%=(const Vector2UInt& v) noexcept { x %= v.x; y %= v.y; return *this; }

	constexpr Vector2UInt operator+(U32 u) const noexcept { return { x + u, y + u }; }
	constexpr Vector2UInt operator-(U32 u) const noexcept { return { x - u, y - u }; }
	constexpr Vector2UInt operator*(U32 u) const noexcept { return { x * u, y * u }; }
	constexpr Vector2UInt operator/(U32 u) const noexcept { return { x / u, y / u }; }
	constexpr Vector2UInt operator%(U32 u) const noexcept { return { x % u, y % u }; }
	constexpr Vector2UInt operator+(const Vector2UInt& v) const noexcept { return { x + v.x, y + v.y }; }
	constexpr Vector2UInt operator-(const Vector2UInt& v) const noexcept { return { x - v.x, y - v.y }; }
	constexpr Vector2UInt operator*(const Vector2UInt& v) const noexcept { return { x * v.x, y * v.y }; }
	constexpr Vector2UInt operator/(const Vector2UInt& v) const noexcept { return { x / v.x, y / v.y }; }
	constexpr Vector2UInt operator%(const Vector2UInt& v) const noexcept { return { x % v.x, y % v.y }; }

	constexpr bool operator==(const Vector2UInt& v) const noexcept { return x == v.x && y == v.y; }
	constexpr bool operator!=(const Vector2UInt& v) const noexcept { return x != v.x || y != v.y; }
	constexpr bool IsZero() const noexcept { return x == 0u && y == 0u; }

	constexpr U32& operator[](U64 i) noexcept { return i == 0 ? x : y; }
	constexpr const U32& operator[](U64 i) const noexcept { return i == 0 ? x : y; }
	U32* Data() noexcept { return &x; }
	const U32* Data() const noexcept { return &x; }

	constexpr explicit operator Vector2() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y) }; }
	constexpr explicit operator Vector2Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y) }; }

	static const Vector2UInt Zero;
	static const Vector2UInt One;
};

inline constexpr Vector2UInt Vector2UInt::Zero{ 0u, 0u };
inline constexpr Vector2UInt Vector2UInt::One{ 1u, 1u };

struct Vector3UInt
{
	U32 x, y, z;

	constexpr Vector3UInt() noexcept : x(0u), y(0u), z(0u) {}
	constexpr Vector3UInt(U32 u) noexcept : x(u), y(u), z(u) {}
	constexpr Vector3UInt(U32 x, U32 y, U32 z) noexcept : x(x), y(y), z(z) {}
	constexpr Vector3UInt(const Vector3UInt& v) noexcept = default;
	constexpr Vector3UInt(Vector3UInt&& v) noexcept = default;

	constexpr Vector3UInt& operator=(const Vector3UInt& v) noexcept = default;
	constexpr Vector3UInt& operator=(Vector3UInt&& v) noexcept = default;

	constexpr bool operator==(const Vector3UInt& v) const noexcept { return x == v.x && y == v.y && z == v.z; }
	constexpr bool operator!=(const Vector3UInt& v) const noexcept { return !(*this == v); }
	constexpr bool IsZero() const noexcept { return x == 0u && y == 0u && z == 0u; }

	constexpr U32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	constexpr const U32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : z); }
	U32* Data() noexcept { return &x; }
	const U32* Data() const noexcept { return &x; }

	constexpr explicit operator Vector3() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z) }; }
	constexpr explicit operator Vector3Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z) }; }

	static const Vector3UInt Zero;
	static const Vector3UInt One;
};

inline constexpr Vector3UInt Vector3UInt::Zero{ 0u, 0u, 0u };
inline constexpr Vector3UInt Vector3UInt::One{ 1u, 1u, 1u };

struct Vector4UInt
{
	U32 x, y, z, w;

	constexpr Vector4UInt() noexcept : x(0u), y(0u), z(0u), w(0u) {}
	constexpr Vector4UInt(U32 u) noexcept : x(u), y(u), z(u), w(u) {}
	constexpr Vector4UInt(U32 x, U32 y, U32 z, U32 w) noexcept : x(x), y(y), z(z), w(w) {}
	constexpr Vector4UInt(const Vector4UInt& v) noexcept = default;
	constexpr Vector4UInt(Vector4UInt&& v) noexcept = default;

	constexpr Vector4UInt& operator=(const Vector4UInt& v) noexcept = default;
	constexpr Vector4UInt& operator=(Vector4UInt&& v) noexcept = default;

	constexpr bool operator==(const Vector4UInt& v) const noexcept { return x == v.x && y == v.y && z == v.z && w == v.w; }
	constexpr bool operator!=(const Vector4UInt& v) const noexcept { return !(*this == v); }
	constexpr bool IsZero() const noexcept { return x == 0u && y == 0u && z == 0u && w == 0u; }

	constexpr U32& operator[](U64 i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	constexpr const U32& operator[](U64 i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	U32* Data() noexcept { return &x; }
	const U32* Data() const noexcept { return &x; }

	constexpr explicit operator Vector4() const noexcept { return { static_cast<F32>(x), static_cast<F32>(y), static_cast<F32>(z), static_cast<F32>(w) }; }
	constexpr explicit operator Vector4Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z), static_cast<I32>(w) }; }

	static const Vector4UInt Zero;
	static const Vector4UInt One;
};

inline constexpr Vector4UInt Vector4UInt::Zero{ 0u, 0u, 0u, 0u };
inline constexpr Vector4UInt Vector4UInt::One{ 1u, 1u, 1u, 1u };

// ============================================================================
// Deferred Vector Conversion Operators
// ============================================================================

inline constexpr Vector2::operator Vector3() const noexcept { return { x, y, 0.0f }; }
inline constexpr Vector2::operator Vector4() const noexcept { return { x, y, 0.0f, 0.0f }; }
inline constexpr Vector2::operator Vector2Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y) }; }
inline constexpr Vector2::operator Vector3Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), 0 }; }
inline constexpr Vector2::operator Vector4Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), 0, 0 }; }
inline constexpr Vector2::operator Vector2UInt() const noexcept { return { static_cast<U32>(x), static_cast<U32>(y) }; }

inline constexpr Vector3::operator Vector4() const noexcept { return { x, y, z, 0.0f }; }
inline constexpr Vector3::operator Vector2Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y) }; }
inline constexpr Vector3::operator Vector3Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z) }; }
inline constexpr Vector3::operator Vector4Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z), 0 }; }
inline constexpr Vector3::operator Vector3UInt() const noexcept { return { static_cast<U32>(x), static_cast<U32>(y), static_cast<U32>(z) }; }

inline constexpr Vector4::operator Vector2Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y) }; }
inline constexpr Vector4::operator Vector3Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z) }; }
inline constexpr Vector4::operator Vector4Int() const noexcept { return { static_cast<I32>(x), static_cast<I32>(y), static_cast<I32>(z), static_cast<I32>(w) }; }
inline constexpr Vector4::operator Vector4UInt() const noexcept { return { static_cast<U32>(x), static_cast<U32>(y), static_cast<U32>(z), static_cast<U32>(w) }; }

inline constexpr Vector2Int::operator Vector3Int() const noexcept { return { x, y, 0 }; }
inline constexpr Vector2Int::operator Vector4Int() const noexcept { return { x, y, 0, 0 }; }
inline constexpr Vector2Int::operator Vector2UInt() const noexcept { return { static_cast<U32>(x), static_cast<U32>(y) }; }

inline constexpr Vector3Int::operator Vector4Int() const noexcept { return { x, y, z, 0 }; }
inline constexpr Vector3Int::operator Vector3UInt() const noexcept { return { static_cast<U32>(x), static_cast<U32>(y), static_cast<U32>(z) }; }

