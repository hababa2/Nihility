#pragma once

#include "Vectors.hpp"

// ============================================================================
// Quaternion2 (2D Rotor: x = sin(angle), y = cos(angle), degrees by default)
// ============================================================================

struct Quaternion2
{
	F32 x, y; // sin, cos

	constexpr Quaternion2() noexcept : x(0.0f), y(1.0f) {}
	constexpr Quaternion2(F32 sinVal, F32 cosVal) noexcept : x(sinVal), y(cosVal) {}
	constexpr Quaternion2(F32 angleDeg) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		x = Math::Sin(rad);
		y = Math::Cos(rad);
	}
	constexpr Quaternion2(const Matrix2& mat) noexcept;
	constexpr Quaternion2(const Quaternion2& q) noexcept = default;
	constexpr Quaternion2(Quaternion2&& q) noexcept = default;

	constexpr Quaternion2& operator=(F32 angleDeg) noexcept { Set(angleDeg); return *this; }
	constexpr Quaternion2& operator=(const Quaternion2& q) noexcept = default;
	constexpr Quaternion2& operator=(Quaternion2&& q) noexcept = default;

	constexpr Quaternion2& operator+=(const Quaternion2& q) noexcept { x += q.x; y += q.y; return *this; }
	constexpr Quaternion2& operator-=(const Quaternion2& q) noexcept { x -= q.x; y -= q.y; return *this; }
	constexpr Quaternion2& operator*=(const Quaternion2& q) noexcept
	{
		F32 nx = x * q.y + y * q.x;
		F32 ny = y * q.y - x * q.x;
		x = nx;
		y = ny;
		return *this;
	}
	constexpr Quaternion2& operator/=(const Quaternion2& q) noexcept
	{
		F32 n2 = 1.0f / q.SqrNormal();
		F32 nx = (x * q.y - y * q.x) * n2;
		F32 ny = (y * q.y + x * q.x) * n2;
		x = nx;
		y = ny;
		return *this;
	}

	constexpr Quaternion2 operator*(F32 f) const noexcept { return { x * f, y * f }; }
	constexpr Quaternion2 operator/(F32 f) const noexcept { return { x / f, y / f }; }
	constexpr Quaternion2 operator+(const Quaternion2& q) const noexcept { return { x + q.x, y + q.y }; }
	constexpr Quaternion2 operator-(const Quaternion2& q) const noexcept { return { x - q.x, y - q.y }; }
	constexpr Quaternion2 operator*(const Quaternion2& q) const noexcept { return { x * q.y + y * q.x, y * q.y - x * q.x }; }
	constexpr Quaternion2 operator^(const Quaternion2& q) const noexcept { return { y * q.x - x * q.y, y * q.y + x * q.x }; }
	constexpr Quaternion2 operator/(const Quaternion2& q) const noexcept
	{
		F32 n2 = 1.0f / q.SqrNormal();
		return { (x * q.y - y * q.x) * n2, (y * q.y + x * q.x) * n2 };
	}

	constexpr bool operator==(const Quaternion2& q) const noexcept { return Math::IsZero(x - q.x) && Math::IsZero(y - q.y); }
	constexpr bool operator!=(const Quaternion2& q) const noexcept { return !(*this == q); }

	constexpr void Set(F32 angleDeg) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		x = Math::Sin(rad);
		y = Math::Cos(rad);
	}
	constexpr void Rotate(F32 deltaAngleDeg) noexcept { *this *= Quaternion2(deltaAngleDeg); }
	constexpr F32 Angle() const noexcept { return Math::ATan2(x, y) * static_cast<F32>(RadToDeg); }
	constexpr F32 AngleRadians() const noexcept { return Math::ATan2(x, y); }

	constexpr Matrix2 ToMatrix2() const noexcept;
	constexpr Matrix3 ToMatrix3() const noexcept;
	constexpr Matrix4 RotationMatrix(Vector2 center) const noexcept;

	constexpr Quaternion2 Slerp(const Quaternion2& q, F32 t) const noexcept
	{
		constexpr F32 DotThreshold = 0.9995f;
		Quaternion2 v0 = Normalize();
		Quaternion2 v1 = q.Normalize();
		F32 dot = v0.Dot(v1);

		if (dot < 0.0f)
		{
			v1.x = -v1.x;
			v1.y = -v1.y;
			dot = -dot;
		}
		if (dot > DotThreshold)
		{
			return Quaternion2{ v0.x + (v1.x - v0.x) * t, v0.y + (v1.y - v0.y) * t }.Normalize();
		}

		F32 theta0 = Math::ACos(Math::Clamp(dot, -1.0f, 1.0f));
		F32 theta = theta0 * t;
		F32 sinTheta = Math::Sin(theta);
		F32 sinTheta0 = Math::Sin(theta0);
		F32 s0 = Math::Cos(theta) - dot * sinTheta / sinTheta0;
		F32 s1 = sinTheta / sinTheta0;
		return { v0.x * s0 + v1.x * s1, v0.y * s0 + v1.y * s1 };
	}
	constexpr Quaternion2& Slerped(const Quaternion2& q, F32 t) noexcept { *this = Slerp(q, t); return *this; }
	constexpr Quaternion2 NLerp(const Quaternion2& q, F32 t) const noexcept
	{
		F32 omt = 1.0f - t;
		return Quaternion2{ omt * x + t * q.x, omt * y + t * q.y }.Normalize();
	}
	constexpr Quaternion2& NLerped(const Quaternion2& q, F32 t) noexcept { *this = NLerp(q, t); return *this; }

	constexpr F32 RelativeAngle(const Quaternion2& q) const noexcept { return (*this ^ q).Angle(); }
	constexpr F32 Dot(const Quaternion2& q) const noexcept { return x * q.x + y * q.y; }
	constexpr F32 SqrNormal() const noexcept { return x * x + y * y; }
	constexpr F32 Normal() const noexcept { return Math::Sqrt(x * x + y * y); }
	constexpr Quaternion2 Normalize() const noexcept
	{
		F32 n = Normal();
		if (Math::IsZero(n)) { return Identity; }
		F32 inv = 1.0f / n;
		return { x * inv, y * inv };
	}
	constexpr Quaternion2& Normalized() noexcept { *this = Normalize(); return *this; }
	constexpr Quaternion2 Conjugate() const noexcept { return { -x, y }; }
	constexpr Quaternion2& Conjugated() noexcept { x = -x; return *this; }
	constexpr Quaternion2 Inverse() const noexcept
	{
		F32 n2 = SqrNormal();
		if (Math::IsZero(n2)) { return Identity; }
		F32 inv = 1.0f / n2;
		return { -x * inv, y * inv };
	}
	constexpr Quaternion2& Inversed() noexcept { *this = Inverse(); return *this; }
	constexpr Quaternion2 Integrate(F32 deltaAngleRad) const noexcept
	{
		Quaternion2 q2 = { x + deltaAngleRad * y, y - deltaAngleRad * x };
		return q2.Normalize();
	}
	constexpr Quaternion2& Integrated(F32 deltaAngleRad) noexcept { *this = Integrate(deltaAngleRad); return *this; }

	constexpr F32& operator[](U8 i) noexcept { return i == 0 ? x : y; }
	constexpr const F32& operator[](U8 i) const noexcept { return i == 0 ? x : y; }
	F32* Data() noexcept { return &x; }
	const F32* Data() const noexcept { return &x; }

	constexpr explicit operator Quaternion3() const noexcept;

	static const Quaternion2 Identity;
};

inline constexpr Quaternion2 Quaternion2::Identity{ 0.0f, 1.0f };

// ============================================================================
// Quaternion3 (3D Quaternion: x, y, z imaginary, w real; degrees by default)
// ============================================================================

struct Quaternion3
{
	F32 x, y, z, w;

	constexpr Quaternion3() noexcept : x(0.0f), y(0.0f), z(0.0f), w(1.0f) {}
	constexpr Quaternion3(F32 x, F32 y, F32 z, F32 w) noexcept : x(x), y(y), z(z), w(w) {}
	constexpr Quaternion3(const Vector3& eulerDeg) noexcept
	{
		SetEuler(eulerDeg);
	}
	constexpr Quaternion3(const Vector3& axis, F32 angleDeg) noexcept
	{
		F32 halfRad = angleDeg * static_cast<F32>(DegToRad) * 0.5f;
		F32 s = Math::Sin(halfRad);
		F32 c = Math::Cos(halfRad);
		Vector3 a = axis.Normalized();
		x = s * a.x;
		y = s * a.y;
		z = s * a.z;
		w = c;
	}
	constexpr Quaternion3(const Quaternion3& q) noexcept = default;
	constexpr Quaternion3(const Quaternion2& q) noexcept : x(0.0f), y(0.0f), z(q.x), w(q.y) {}
	constexpr Quaternion3(Quaternion3&& q) noexcept = default;

	constexpr Quaternion3& operator=(const Vector3& eulerDeg) noexcept { SetEuler(eulerDeg); return *this; }
	constexpr Quaternion3& operator=(const Quaternion3& q) noexcept = default;
	constexpr Quaternion3& operator=(Quaternion3&& q) noexcept = default;

	constexpr void SetEuler(const Vector3& eulerDeg) noexcept
	{
		F32 hx = eulerDeg.x * static_cast<F32>(DegToRad) * 0.5f;
		F32 hy = eulerDeg.y * static_cast<F32>(DegToRad) * 0.5f;
		F32 hz = eulerDeg.z * static_cast<F32>(DegToRad) * 0.5f;

		F32 cx = Math::Cos(hx);
		F32 sx = Math::Sin(hx);
		F32 cy = Math::Cos(hy);
		F32 sy = Math::Sin(hy);
		F32 cz = Math::Cos(hz);
		F32 sz = Math::Sin(hz);

		F32 cycx = cx * cy;
		F32 sxcy = sx * cy;
		F32 cxsy = cx * sy;
		F32 sxsy = sx * sy;

		w = cycx * cz + sxsy * sz;
		x = sxcy * cz - cxsy * sz;
		y = cxsy * cz + sxcy * sz;
		z = cycx * sz - sxsy * cz;
	}

	constexpr Quaternion3& operator+=(const Quaternion3& q) noexcept { x += q.x; y += q.y; z += q.z; w += q.w; return *this; }
	constexpr Quaternion3& operator-=(const Quaternion3& q) noexcept { x -= q.x; y -= q.y; z -= q.z; w -= q.w; return *this; }
	constexpr Quaternion3& operator*=(const Quaternion3& q) noexcept
	{
		F32 tx = w * q.x + x * q.w + y * q.z - z * q.y;
		F32 ty = w * q.y - x * q.z + y * q.w + z * q.x;
		F32 tz = w * q.z + x * q.y - y * q.x + z * q.w;
		F32 tw = w * q.w - x * q.x - y * q.y - z * q.z;
		x = tx; y = ty; z = tz; w = tw;
		return *this;
	}
	constexpr Quaternion3& operator/=(const Quaternion3& q) noexcept
	{
		F32 n2 = 1.0f / q.SqrNormal();
		F32 tx = -w * q.x + x * q.w - y * q.z + z * q.y;
		F32 ty = -w * q.y + x * q.z + y * q.w - z * q.x;
		F32 tz = -w * q.z - x * q.y + y * q.x + z * q.w;
		F32 tw =  w * q.w + x * q.x + y * q.y + z * q.z;
		x = tx * n2; y = ty * n2; z = tz * n2; w = tw * n2;
		return *this;
	}

	constexpr Quaternion3 operator+(const Quaternion3& q) const noexcept { return { x + q.x, y + q.y, z + q.z, w + q.w }; }
	constexpr Quaternion3 operator-(const Quaternion3& q) const noexcept { return { x - q.x, y - q.y, z - q.z, w - q.w }; }
	constexpr Quaternion3 operator*(const Quaternion3& q) const noexcept
	{
		return {
			w * q.x + x * q.w + y * q.z - z * q.y,
			w * q.y - x * q.z + y * q.w + z * q.x,
			w * q.z + x * q.y - y * q.x + z * q.w,
			w * q.w - x * q.x - y * q.y - z * q.z
		};
	}
	constexpr Quaternion3 operator/(const Quaternion3& q) const noexcept
	{
		F32 n2 = 1.0f / q.SqrNormal();
		return {
			(-w * q.x + x * q.w - y * q.z + z * q.y) * n2,
			(-w * q.y + x * q.z + y * q.w - z * q.x) * n2,
			(-w * q.z - x * q.y + y * q.x + z * q.w) * n2,
			( w * q.w + x * q.x + y * q.y + z * q.z) * n2
		};
	}

	constexpr bool operator==(const Quaternion3& q) const noexcept { return Math::IsZero(x - q.x) && Math::IsZero(y - q.y) && Math::IsZero(z - q.z) && Math::IsZero(w - q.w); }
	constexpr bool operator!=(const Quaternion3& q) const noexcept { return !(*this == q); }

	constexpr Matrix3 ToMatrix3() const noexcept;
	constexpr Matrix4 ToMatrix4() const noexcept;
	constexpr Matrix4 RotationMatrix(Vector3 center) const noexcept;

	constexpr Vector3 Euler() const noexcept
	{
		F32 sinrCosp = 2.0f * (w * x + y * z);
		F32 cosrCosp = 1.0f - 2.0f * (x * x + y * y);
		F32 roll = Math::ATan2(sinrCosp, cosrCosp);

		F32 sinp = 2.0f * (w * y - z * x);
		F32 pitch = (Math::Abs(sinp) >= 1.0f) ? (Math::Sign(sinp) * static_cast<F32>(HalfPi)) : Math::ASin(sinp);

		F32 sinyCosp = 2.0f * (w * z + x * y);
		F32 cosyCosp = 1.0f - 2.0f * (y * y + z * z);
		F32 yaw = Math::ATan2(sinyCosp, cosyCosp);

		return {
			roll * static_cast<F32>(RadToDeg),
			pitch * static_cast<F32>(RadToDeg),
			yaw * static_cast<F32>(RadToDeg)
		};
	}

	constexpr Quaternion3 Slerp(const Quaternion3& q, F32 t) const noexcept
	{
		constexpr F32 DotThreshold = 0.9995f;
		Quaternion3 v0 = Normalize();
		Quaternion3 v1 = q.Normalize();
		F32 dot = v0.Dot(v1);

		if (dot < 0.0f)
		{
			v1.x = -v1.x; v1.y = -v1.y; v1.z = -v1.z; v1.w = -v1.w;
			dot = -dot;
		}
		if (dot > DotThreshold)
		{
			return Quaternion3{
				v0.x + (v1.x - v0.x) * t,
				v0.y + (v1.y - v0.y) * t,
				v0.z + (v1.z - v0.z) * t,
				v0.w + (v1.w - v0.w) * t
			}.Normalize();
		}

		F32 theta0 = Math::ACos(Math::Clamp(dot, -1.0f, 1.0f));
		F32 theta = theta0 * t;
		F32 sinTheta = Math::Sin(theta);
		F32 sinTheta0 = Math::Sin(theta0);
		F32 s0 = Math::Cos(theta) - dot * sinTheta / sinTheta0;
		F32 s1 = sinTheta / sinTheta0;
		return {
			v0.x * s0 + v1.x * s1,
			v0.y * s0 + v1.y * s1,
			v0.z * s0 + v1.z * s1,
			v0.w * s0 + v1.w * s1
		};
	}
	constexpr Quaternion3& Slerped(const Quaternion3& q, F32 t) noexcept { *this = Slerp(q, t); return *this; }

	constexpr F32 Dot(const Quaternion3& q) const noexcept { return x * q.x + y * q.y + z * q.z + w * q.w; }
	constexpr F32 Dot(const Vector3& v) const noexcept { return x * v.x + y * v.y + z * v.z; }
	constexpr F32 SqrNormal() const noexcept { return x * x + y * y + z * z + w * w; }
	constexpr F32 Normal() const noexcept { return Math::Sqrt(x * x + y * y + z * z + w * w); }
	constexpr Quaternion3 Cross(const Quaternion3& q) const noexcept
	{
		Vector3 v = Vector3{ x, y, z }.Cross({ q.x, q.y, q.z });
		return { v.x, v.y, v.z, -w * q.w };
	}
	constexpr Quaternion3 Normalize() const noexcept
	{
		F32 n = Normal();
		if (Math::IsZero(n)) { return Identity; }
		F32 inv = 1.0f / n;
		return { x * inv, y * inv, z * inv, w * inv };
	}
	constexpr Quaternion3& Normalized() noexcept { *this = Normalize(); return *this; }
	constexpr Quaternion3 Conjugate() const noexcept { return { -x, -y, -z, w }; }
	constexpr Quaternion3& Conjugated() noexcept { x = -x; y = -y; z = -z; return *this; }
	constexpr Quaternion3 Inverse() const noexcept
	{
		F32 n2 = SqrNormal();
		if (Math::IsZero(n2)) { return Identity; }
		F32 inv = 1.0f / n2;
		return { -x * inv, -y * inv, -z * inv, w * inv };
	}
	constexpr Quaternion3& Inversed() noexcept { *this = Inverse(); return *this; }

	constexpr F32& operator[](U8 i) noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	constexpr const F32& operator[](U8 i) const noexcept { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
	F32* Data() noexcept { return &x; }
	const F32* Data() const noexcept { return &x; }

	constexpr explicit operator Quaternion2() const noexcept { return { z, w }; }
	constexpr explicit operator Vector3() const noexcept { return { x, y, z }; }

	static const Quaternion3 Identity;
};

inline constexpr Quaternion3 Quaternion3::Identity{ 0.0f, 0.0f, 0.0f, 1.0f };

// ============================================================================
// Deferred Vector <-> Quaternion Methods
// ============================================================================

inline constexpr Quaternion2::operator Quaternion3() const noexcept { return { 0.0f, 0.0f, x, y }; }

inline constexpr Vector2& Vector2::operator*=(const Quaternion2& q) noexcept
{
	F32 nx = q.y * x - q.x * y;
	F32 ny = q.x * x + q.y * y;
	x = nx; y = ny;
	return *this;
}
inline constexpr Vector2& Vector2::operator^=(const Quaternion2& q) noexcept
{
	F32 nx = q.y * x + q.x * y;
	F32 ny = q.y * y - q.x * x;
	x = nx; y = ny;
	return *this;
}
inline constexpr Vector2 Vector2::operator*(const Quaternion2& q) const noexcept { return { q.y * x - q.x * y, q.x * x + q.y * y }; }
inline constexpr Vector2 Vector2::operator^(const Quaternion2& q) const noexcept { return { q.y * x + q.x * y, q.y * y - q.x * x }; }
inline constexpr Vector2& Vector2::Rotate(const Vector2& center, const Quaternion2& quat) noexcept
{
	F32 dx = x - center.x;
	F32 dy = y - center.y;
	x = quat.y * dx - quat.x * dy + center.x;
	y = quat.x * dx + quat.y * dy + center.y;
	return *this;
}
inline constexpr Vector2 Vector2::Rotated(const Vector2& center, const Quaternion2& quat) const noexcept
{
	F32 dx = x - center.x;
	F32 dy = y - center.y;
	return { quat.y * dx - quat.x * dy + center.x, quat.x * dx + quat.y * dy + center.y };
}
inline constexpr Vector2& Vector2::Rotate(const Quaternion2& quat) noexcept { return (*this *= quat); }
inline constexpr Vector2 Vector2::Rotated(const Quaternion2& quat) const noexcept { return (*this * quat); }

inline constexpr Vector3 Vector3::operator*(const Quaternion3& q) const noexcept
{
	Vector3 qv{ q.x, q.y, q.z };
	Vector3 t = qv.Cross(*this) * 2.0f;
	return *this + t * q.w + qv.Cross(t);
}
inline constexpr Vector3& Vector3::operator*=(const Quaternion3& q) noexcept { *this = *this * q; return *this; }
inline constexpr Vector3& Vector3::Rotate(const Quaternion3& quat) noexcept { *this = *this * quat; return *this; }
inline constexpr Vector3 Vector3::Rotated(const Quaternion3& quat) const noexcept { return *this * quat; }
inline constexpr Vector3& Vector3::Rotate(const Vector3& center, const Quaternion3& quat) noexcept
{
	*this = ((*this - center) * quat) + center;
	return *this;
}
inline constexpr Vector3 Vector3::Rotated(const Vector3& center, const Quaternion3& quat) const noexcept
{
	return ((*this - center) * quat) + center;
}

