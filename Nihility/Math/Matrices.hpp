#pragma once

#include "Quaternions.hpp"

// ============================================================================
// Matrix2 (Column-major: a = col 0, b = col 1)
// ============================================================================

struct Matrix2
{
	Vector2 a, b;

	constexpr Matrix2() noexcept : a(1.0f, 0.0f), b(0.0f, 1.0f) {}
	constexpr Matrix2(F32 ax, F32 ay, F32 bx, F32 by) noexcept : a(ax, ay), b(bx, by) {}
	constexpr Matrix2(const Vector2& diag) noexcept : a(diag.x, 0.0f), b(0.0f, diag.y) {}
	constexpr Matrix2(const Vector2& colA, const Vector2& colB) noexcept : a(colA), b(colB) {}
	constexpr Matrix2(const Matrix2& m) noexcept = default;
	constexpr Matrix2(Matrix2&& m) noexcept = default;

	constexpr Matrix2& operator=(const Matrix2& m) noexcept = default;
	constexpr Matrix2& operator=(Matrix2&& m) noexcept = default;

	constexpr Matrix2& operator+=(const Matrix2& m) noexcept { a += m.a; b += m.b; return *this; }
	constexpr Matrix2& operator-=(const Matrix2& m) noexcept { a -= m.a; b -= m.b; return *this; }
	constexpr Matrix2& operator*=(const Matrix2& m) noexcept { *this = *this * m; return *this; }

	constexpr Matrix2 operator+(const Matrix2& m) const noexcept { return { a + m.a, b + m.b }; }
	constexpr Matrix2 operator-(const Matrix2& m) const noexcept { return { a - m.a, b - m.b }; }
	constexpr Matrix2 operator*(const Matrix2& m) const noexcept
	{
		return {
			a.x * m.a.x + b.x * m.a.y,
			a.y * m.a.x + b.y * m.a.y,
			a.x * m.b.x + b.x * m.b.y,
			a.y * m.b.x + b.y * m.b.y
		};
	}
	constexpr Vector2 operator*(const Vector2& v) const noexcept
	{
		return { a.x * v.x + b.x * v.y, a.y * v.x + b.y * v.y };
	}

	constexpr F32 Determinant() const noexcept { return a.x * b.y - b.x * a.y; }
	constexpr Vector2 Solve(const Vector2& v) const noexcept
	{
		F32 det = Determinant();
		if (Math::IsZero(det)) { return Vector2::Zero; }
		F32 inv = 1.0f / det;
		return { inv * (b.y * v.x - b.x * v.y), inv * (a.x * v.y - a.y * v.x) };
	}

	constexpr Matrix2 Inverse() const noexcept
	{
		F32 det = Determinant();
		if (Math::IsZero(det)) { return Matrix2{}; }
		F32 inv = 1.0f / det;
		return { b.y * inv, -a.y * inv, -b.x * inv, a.x * inv };
	}
	constexpr Matrix2& Inversed() noexcept { *this = Inverse(); return *this; }
	constexpr Matrix2 Transpose() const noexcept { return { a.x, b.x, a.y, b.y }; }
	constexpr Matrix2& Transposed() noexcept { F32 tmp = a.y; a.y = b.x; b.x = tmp; return *this; }

	constexpr Matrix2 operator-() const noexcept { return { -a, -b }; }
	constexpr bool operator==(const Matrix2& m) const noexcept { return a == m.a && b == m.b; }
	constexpr bool operator!=(const Matrix2& m) const noexcept { return !(*this == m); }

	constexpr Vector2& operator[](U8 i) noexcept { return i == 0 ? a : b; }
	constexpr const Vector2& operator[](U8 i) const noexcept { return i == 0 ? a : b; }
	F32* Data() noexcept { return a.Data(); }
	const F32* Data() const noexcept { return a.Data(); }

	static const Matrix2 Identity;
};

inline constexpr Matrix2 Matrix2::Identity{};

// ============================================================================
// Matrix3 (Column-major: a = col 0, b = col 1, c = col 2)
// ============================================================================

struct Matrix3
{
	Vector3 a, b, c;

	constexpr Matrix3() noexcept : a(1.0f, 0.0f, 0.0f), b(0.0f, 1.0f, 0.0f), c(0.0f, 0.0f, 1.0f) {}
	constexpr Matrix3(F32 ax, F32 ay, F32 az, F32 bx, F32 by, F32 bz, F32 cx, F32 cy, F32 cz) noexcept : a(ax, ay, az), b(bx, by, bz), c(cx, cy, cz) {}
	constexpr Matrix3(const Vector3& diag) noexcept : a(diag.x, 0.0f, 0.0f), b(0.0f, diag.y, 0.0f), c(0.0f, 0.0f, diag.z) {}
	constexpr Matrix3(const Vector3& colA, const Vector3& colB, const Vector3& colC) noexcept : a(colA), b(colB), c(colC) {}
	constexpr Matrix3(const Matrix3& m) noexcept = default;
	constexpr Matrix3(Matrix3&& m) noexcept = default;
	constexpr Matrix3(const Vector2& position, F32 rotationDeg, const Vector2& scale) noexcept { Set(position, rotationDeg, scale); }
	constexpr Matrix3(const Vector2& position, const Quaternion2& rotation, const Vector2& scale) noexcept { Set(position, rotation, scale); }

	constexpr Matrix3& operator=(const Matrix3& m) noexcept = default;
	constexpr Matrix3& operator=(Matrix3&& m) noexcept = default;

	constexpr void Set(const Vector2& position, F32 rotationDeg, const Vector2& scale) noexcept
	{
		F32 rad = rotationDeg * static_cast<F32>(DegToRad);
		F32 cs = Math::Cos(rad);
		F32 sn = Math::Sin(rad);
		a = { cs * scale.x,  sn * scale.x, 0.0f };
		b = { -sn * scale.y, cs * scale.y, 0.0f };
		c = { position.x,    position.y,   1.0f };
	}
	constexpr void Set(const Vector2& position, const Quaternion2& rotation, const Vector2& scale) noexcept
	{
		a = { rotation.y * scale.x,  rotation.x * scale.x, 0.0f };
		b = { -rotation.x * scale.y, rotation.y * scale.y, 0.0f };
		c = { position.x,            position.y,           1.0f };
	}

	constexpr Matrix3& operator+=(const Matrix3& m) noexcept { a += m.a; b += m.b; c += m.c; return *this; }
	constexpr Matrix3& operator-=(const Matrix3& m) noexcept { a -= m.a; b -= m.b; c -= m.c; return *this; }
	constexpr Matrix3& operator*=(const Matrix3& m) noexcept { *this = *this * m; return *this; }

	constexpr Matrix3 operator+(const Matrix3& m) const noexcept { return { a + m.a, b + m.b, c + m.c }; }
	constexpr Matrix3 operator-(const Matrix3& m) const noexcept { return { a - m.a, b - m.b, c - m.c }; }
	constexpr Matrix3 operator*(const Matrix3& m) const noexcept
	{
		return {
			a.x * m.a.x + b.x * m.a.y + c.x * m.a.z,
			a.y * m.a.x + b.y * m.a.y + c.y * m.a.z,
			a.z * m.a.x + b.z * m.a.y + c.z * m.a.z,
			a.x * m.b.x + b.x * m.b.y + c.x * m.b.z,
			a.y * m.b.x + b.y * m.b.y + c.y * m.b.z,
			a.z * m.b.x + b.z * m.b.y + c.z * m.b.z,
			a.x * m.c.x + b.x * m.c.y + c.x * m.c.z,
			a.y * m.c.x + b.y * m.c.y + c.y * m.c.z,
			a.z * m.c.x + b.z * m.c.y + c.z * m.c.z
		};
	}
	constexpr Vector3 operator*(const Vector3& v) const noexcept
	{
		return {
			a.x * v.x + b.x * v.y + c.x * v.z,
			a.y * v.x + b.y * v.y + c.y * v.z,
			a.z * v.x + b.z * v.y + c.z * v.z
		};
	}

	constexpr F32 Determinant() const noexcept
	{
		return a.x * (b.y * c.z - c.y * b.z)
			 - b.x * (a.y * c.z - c.y * a.z)
			 + c.x * (a.y * b.z - b.y * a.z);
	}
	constexpr Matrix3 Inverse() const noexcept
	{
		F32 det = Determinant();
		if (Math::IsZero(det)) { return Matrix3{}; }
		F32 f = 1.0f / det;
		return {
			(b.y * c.z - c.y * b.z) * f, (c.y * a.z - a.y * c.z) * f, (a.y * b.z - b.y * a.z) * f,
			(c.x * b.z - b.x * c.z) * f, (a.x * c.z - c.x * a.z) * f, (b.x * a.z - a.x * b.z) * f,
			(b.x * c.y - c.x * b.y) * f, (c.x * a.y - a.x * c.y) * f, (a.x * b.y - b.x * a.y) * f
		};
	}
	constexpr Matrix3& Inversed() noexcept { *this = Inverse(); return *this; }
	constexpr Matrix3 Transpose() const noexcept
	{
		return { a.x, b.x, c.x, a.y, b.y, c.y, a.z, b.z, c.z };
	}
	constexpr Matrix3& Transposed() noexcept { *this = Transpose(); return *this; }

	constexpr Matrix3 operator-() const noexcept { return { -a, -b, -c }; }
	constexpr bool operator==(const Matrix3& m) const noexcept { return a == m.a && b == m.b && c == m.c; }
	constexpr bool operator!=(const Matrix3& m) const noexcept { return !(*this == m); }

	constexpr Vector3& operator[](U8 i) noexcept { return i == 0 ? a : (i == 1 ? b : c); }
	constexpr const Vector3& operator[](U8 i) const noexcept { return i == 0 ? a : (i == 1 ? b : c); }
	F32* Data() noexcept { return a.Data(); }
	const F32* Data() const noexcept { return a.Data(); }

	static const Matrix3 Identity;
};

inline constexpr Matrix3 Matrix3::Identity{};

// ============================================================================
// Matrix4 (Column-major, Vulkan [0, 1] depth for Orthographic & Perspective)
// ============================================================================

struct Matrix4
{
	Vector4 a, b, c, d; // Columns

	constexpr Matrix4() noexcept : a(1.0f, 0.0f, 0.0f, 0.0f), b(0.0f, 1.0f, 0.0f, 0.0f), c(0.0f, 0.0f, 1.0f, 0.0f), d(0.0f, 0.0f, 0.0f, 1.0f) {}
	constexpr explicit Matrix4(F32 diag) noexcept : a(diag, 0.0f, 0.0f, 0.0f), b(0.0f, diag, 0.0f, 0.0f), c(0.0f, 0.0f, diag, 0.0f), d(0.0f, 0.0f, 0.0f, diag) {}
	constexpr Matrix4(F32 ax, F32 ay, F32 az, F32 aw, F32 bx, F32 by, F32 bz, F32 bw, F32 cx, F32 cy, F32 cz, F32 cw, F32 dx, F32 dy, F32 dz, F32 dw) noexcept
		: a(ax, ay, az, aw), b(bx, by, bz, bw), c(cx, cy, cz, cw), d(dx, dy, dz, dw) {}
	constexpr Matrix4(const Vector4& colA, const Vector4& colB, const Vector4& colC, const Vector4& colD) noexcept : a(colA), b(colB), c(colC), d(colD) {}
	constexpr Matrix4(const Matrix4& m) noexcept = default;
	constexpr Matrix4(Matrix4&& m) noexcept = default;
	constexpr Matrix4(const Matrix3& m) noexcept : a(m.a.x, m.a.y, 0.0f, m.a.z), b(m.b.x, m.b.y, 0.0f, m.b.z), c(0.0f, 0.0f, 1.0f, 0.0f), d(m.c.x, m.c.y, 0.0f, m.c.z) {}
	constexpr Matrix4(const Vector3& position, const Vector3& rotationDeg = Vector3::Zero, const Vector3& scale = Vector3::One) noexcept { Set(position, rotationDeg, scale); }
	constexpr Matrix4(const Vector3& position, const Quaternion3& rotation, const Vector3& scale = Vector3::One) noexcept { Set(position, rotation, scale); }

	static constexpr Matrix4 Translate(const Vector3& position) noexcept
	{
		return {
			{ 1.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 1.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f, 0.0f },
			{ position.x, position.y, position.z, 1.0f }
		};
	}
	static constexpr Matrix4 Translate(const Matrix4& m, const Vector3& position) noexcept
	{
		Matrix4 res = m;
		res.d = m.a * position.x + m.b * position.y + m.c * position.z + m.d;
		return res;
	}
	static constexpr Matrix4 Rotate(const Vector3& rotationDeg) noexcept { return Quaternion3(rotationDeg).ToMatrix4(); }
	static constexpr Matrix4 Rotate(const Quaternion3& rotation) noexcept { return rotation.ToMatrix4(); }
	static constexpr Matrix4 Rotate(const Matrix4& m, F32 angleDeg, const Vector3& axis) noexcept
	{
		F32 rad = angleDeg * static_cast<F32>(DegToRad);
		F32 cs = Math::Cos(rad);
		F32 sn = Math::Sin(rad);
		Vector3 ax = axis.Normalized();
		Vector3 temp = ax * (1.0f - cs);

		Matrix4 rot{};
		rot.a.x = cs + temp.x * ax.x;
		rot.a.y = temp.x * ax.y + sn * ax.z;
		rot.a.z = temp.x * ax.z - sn * ax.y;

		rot.b.x = temp.y * ax.x - sn * ax.z;
		rot.b.y = cs + temp.y * ax.y;
		rot.b.z = temp.y * ax.z + sn * ax.x;

		rot.c.x = temp.z * ax.x + sn * ax.y;
		rot.c.y = temp.z * ax.y - sn * ax.x;
		rot.c.z = cs + temp.z * ax.z;

		return {
			m.a * rot.a.x + m.b * rot.a.y + m.c * rot.a.z,
			m.a * rot.b.x + m.b * rot.b.y + m.c * rot.b.z,
			m.a * rot.c.x + m.b * rot.c.y + m.c * rot.c.z,
			m.d
		};
	}
	static constexpr Matrix4 RotateRadians(const Matrix4& m, F32 angleRad, const Vector3& axis) noexcept
	{
		return Rotate(m, angleRad * static_cast<F32>(RadToDeg), axis);
	}
	static constexpr Matrix4 Scale(const Vector3& scale) noexcept
	{
		return {
			{ scale.x, 0.0f, 0.0f, 0.0f },
			{ 0.0f, scale.y, 0.0f, 0.0f },
			{ 0.0f, 0.0f, scale.z, 0.0f },
			{ 0.0f, 0.0f, 0.0f, 1.0f }
		};
	}
	static constexpr Matrix4 Scale(const Matrix4& m, const Vector3& scale) noexcept
	{
		return { m.a * scale.x, m.b * scale.y, m.c * scale.z, m.d };
	}
	static constexpr Matrix4 Orthographic(F32 left, F32 right, F32 bottom, F32 top, F32 nearPlane, F32 farPlane) noexcept
	{
		Matrix4 m{};
		m.SetOrthographic(left, right, bottom, top, nearPlane, farPlane);
		return m;
	}
	static constexpr Matrix4 Perspective(F32 fovDeg, F32 aspect, F32 nearPlane, F32 farPlane) noexcept
	{
		Matrix4 m{};
		m.SetPerspective(fovDeg, aspect, nearPlane, farPlane);
		return m;
	}
	static constexpr Matrix4 Transform2D(const Vector2& position, F32 rotationDeg, const Vector2& scale) noexcept
	{
		F32 rad = rotationDeg * static_cast<F32>(DegToRad);
		F32 cs = Math::Cos(rad);
		F32 sn = Math::Sin(rad);
		return {
			{ cs * scale.x,  sn * scale.x, 0.0f, 0.0f },
			{ -sn * scale.y, cs * scale.y, 0.0f, 0.0f },
			{ 0.0f,          0.0f,         1.0f, 0.0f },
			{ position.x,    position.y,   0.0f, 1.0f }
		};
	}

	constexpr Matrix4& operator=(const Matrix4& m) noexcept = default;
	constexpr Matrix4& operator=(Matrix4&& m) noexcept = default;
	constexpr Matrix4& operator+=(const Matrix4& m) noexcept { a += m.a; b += m.b; c += m.c; d += m.d; return *this; }
	constexpr Matrix4& operator-=(const Matrix4& m) noexcept { a -= m.a; b -= m.b; c -= m.c; d -= m.d; return *this; }
	constexpr Matrix4& operator*=(const Matrix4& m) noexcept { *this = *this * m; return *this; }

	constexpr Matrix4 operator+(const Matrix4& m) const noexcept { return { a + m.a, b + m.b, c + m.c, d + m.d }; }
	constexpr Matrix4 operator-(const Matrix4& m) const noexcept { return { a - m.a, b - m.b, c - m.c, d - m.d }; }
	constexpr Matrix4 operator*(const Matrix4& m) const noexcept
	{
		return {
			a * m.a.x + b * m.a.y + c * m.a.z + d * m.a.w,
			a * m.b.x + b * m.b.y + c * m.b.z + d * m.b.w,
			a * m.c.x + b * m.c.y + c * m.c.z + d * m.c.w,
			a * m.d.x + b * m.d.y + c * m.d.z + d * m.d.w
		};
	}
	constexpr Vector2 operator*(const Vector2& v) const noexcept
	{
		return { a.x * v.x + b.x * v.y + d.x, a.y * v.x + b.y * v.y + d.y };
	}
	constexpr Vector3 operator*(const Vector3& v) const noexcept
	{
		return {
			a.x * v.x + b.x * v.y + c.x * v.z + d.x,
			a.y * v.x + b.y * v.y + c.y * v.z + d.y,
			a.z * v.x + b.z * v.y + c.z * v.z + d.z
		};
	}
	constexpr Vector4 operator*(const Vector4& v) const noexcept
	{
		return {
			a.x * v.x + b.x * v.y + c.x * v.z + d.x * v.w,
			a.y * v.x + b.y * v.y + c.y * v.z + d.y * v.w,
			a.z * v.x + b.z * v.y + c.z * v.z + d.z * v.w,
			a.w * v.x + b.w * v.y + c.w * v.z + d.w * v.w
		};
	}

	constexpr Matrix4 Inverse() const noexcept
	{
		F32 t0  = c.z * d.w, t1  = d.z * c.w;
		F32 t2  = b.z * d.w, t3  = d.z * b.w;
		F32 t4  = b.z * c.w, t5  = c.z * b.w;
		F32 t6  = a.z * d.w, t7  = d.z * a.w;
		F32 t8  = a.z * c.w, t9  = c.z * a.w;
		F32 t10 = a.z * b.w, t11 = b.z * a.w;
		F32 t12 = c.x * d.y, t13 = d.x * c.y;
		F32 t14 = b.x * d.y, t15 = d.x * b.y;
		F32 t16 = b.x * c.y, t17 = c.x * b.y;
		F32 t18 = a.x * d.y, t19 = d.x * a.y;
		F32 t20 = a.x * c.y, t21 = c.x * a.y;
		F32 t22 = a.x * b.y, t23 = b.x * a.y;

		Matrix4 m{};
		m.a.x = (t0 * b.y + t3 * c.y + t4 * d.y) - (t1 * b.y + t2 * c.y + t5 * d.y);
		m.a.y = (t1 * a.y + t6 * c.y + t9 * d.y) - (t0 * a.y + t7 * c.y + t8 * d.y);
		m.a.z = (t2 * a.y + t7 * b.y + t10 * d.y) - (t3 * a.y + t6 * b.y + t11 * d.y);
		m.a.w = (t5 * a.y + t8 * b.y + t11 * c.y) - (t4 * a.y + t9 * b.y + t10 * c.y);

		F32 det = a.x * m.a.x + b.x * m.a.y + c.x * m.a.z + d.x * m.a.w;
		if (Math::IsZero(det)) { return Matrix4{}; }
		F32 f = 1.0f / det;

		m.a *= f;
		m.b.x = f * ((t1 * b.x + t2 * c.x + t5 * d.x) - (t0 * b.x + t3 * c.x + t4 * d.x));
		m.b.y = f * ((t0 * a.x + t7 * c.x + t8 * d.x) - (t1 * a.x + t6 * c.x + t9 * d.x));
		m.b.z = f * ((t3 * a.x + t6 * b.x + t11 * d.x) - (t2 * a.x + t7 * b.x + t10 * d.x));
		m.b.w = f * ((t4 * a.x + t9 * b.x + t10 * c.x) - (t5 * a.x + t8 * b.x + t11 * c.x));
		m.c.x = f * ((t12 * b.w + t15 * c.w + t16 * d.w) - (t13 * b.w + t14 * c.w + t17 * d.w));
		m.c.y = f * ((t13 * a.w + t18 * c.w + t21 * d.w) - (t12 * a.w + t19 * c.w + t20 * d.w));
		m.c.z = f * ((t14 * a.w + t19 * b.w + t22 * d.w) - (t15 * a.w + t18 * b.w + t23 * d.w));
		m.c.w = f * ((t17 * a.w + t20 * b.w + t23 * c.w) - (t16 * a.w + t21 * b.w + t22 * c.w));
		m.d.x = f * ((t14 * c.z + t17 * d.z + t13 * b.z) - (t16 * d.z + t12 * b.z + t15 * c.z));
		m.d.y = f * ((t20 * d.z + t12 * a.z + t19 * c.z) - (t18 * c.z + t21 * d.z + t13 * a.z));
		m.d.z = f * ((t18 * b.z + t23 * d.z + t15 * a.z) - (t22 * d.z + t14 * a.z + t19 * b.z));
		m.d.w = f * ((t22 * c.z + t16 * a.z + t21 * b.z) - (t20 * b.z + t23 * c.z + t17 * a.z));
		return m;
	}
	constexpr Matrix4& Inversed() noexcept { *this = Inverse(); return *this; }
	constexpr Matrix4 Transpose() const noexcept
	{
		return {
			a.x, b.x, c.x, d.x,
			a.y, b.y, c.y, d.y,
			a.z, b.z, c.z, d.z,
			a.w, b.w, c.w, d.w
		};
	}
	constexpr Matrix4& Transposed() noexcept { *this = Transpose(); return *this; }

	constexpr void Set(const Vector3& position, const Vector3& rotationDeg, const Vector3& scale) noexcept
	{
		Set(position, Quaternion3(rotationDeg), scale);
	}
	constexpr void Set(const Vector3& position, const Quaternion3& rotation, const Vector3& scale) noexcept
	{
		Quaternion3 q = rotation.Normalize();
		F32 xx = 2.0f * q.x * q.x, xy = 2.0f * q.x * q.y, xz = 2.0f * q.x * q.z, xw = 2.0f * q.x * q.w;
		F32 yy = 2.0f * q.y * q.y, yz = 2.0f * q.y * q.z, yw = 2.0f * q.y * q.w;
		F32 zz = 2.0f * q.z * q.z, zw = 2.0f * q.z * q.w;

		a = { (1.0f - yy - zz) * scale.x, (xy + zw) * scale.x,        (xz - yw) * scale.x,        0.0f };
		b = { (xy - zw) * scale.y,        (1.0f - xx - zz) * scale.y, (yz + xw) * scale.y,        0.0f };
		c = { (xz + yw) * scale.z,        (yz - xw) * scale.z,        (1.0f - xx - yy) * scale.z, 0.0f };
		d = { position.x,                 position.y,                 position.z,                 1.0f };
	}
	constexpr void SetPerspective(F32 fovDeg, F32 aspect, F32 nearPlane, F32 farPlane) noexcept
	{
		F32 yScale = 1.0f / Math::Tan(fovDeg * static_cast<F32>(DegToRad) * 0.5f);
		F32 xScale = yScale / aspect;
		F32 nearFar = 1.0f / (nearPlane - farPlane);

		a = { xScale, 0.0f,    0.0f,                           0.0f };
		b = { 0.0f,  -yScale,  0.0f,                           0.0f };
		c = { 0.0f,   0.0f,    farPlane * nearFar,            -1.0f };
		d = { 0.0f,   0.0f,    farPlane * nearPlane * nearFar, 0.0f };
	}
	// Vulkan [0, 1] depth range (matches GLM_FORCE_DEPTH_ZERO_TO_ONE glm::ortho)
	constexpr void SetOrthographic(F32 left, F32 right, F32 bottom, F32 top, F32 nearPlane, F32 farPlane) noexcept
	{
		F32 invRL = 1.0f / (right - left);
		F32 invTB = 1.0f / (top - bottom);
		F32 invFN = 1.0f / (farPlane - nearPlane);

		a = { 2.0f * invRL, 0.0f,         0.0f,     0.0f };
		b = { 0.0f,         2.0f * invTB, 0.0f,     0.0f };
		c = { 0.0f,         0.0f,        -invFN,    0.0f };
		d = { -(right + left) * invRL, -(top + bottom) * invTB, -nearPlane * invFN, 1.0f };
	}
	constexpr void SetPosition(const Vector3& position) noexcept { d.x = position.x; d.y = position.y; d.z = position.z; }

	constexpr void LookAt(const Vector3& eye, const Vector3& center, const Vector3& up) noexcept
	{
		Vector3 f = (center - eye).Normalized();
		Vector3 s = f.Cross(up).Normalized();
		Vector3 u = s.Cross(f);

		a = {  s.x, u.x, -f.x, 0.0f };
		b = {  s.y, u.y, -f.y, 0.0f };
		c = {  s.z, u.z, -f.z, 0.0f };
		d = { -s.Dot(eye), -u.Dot(eye), f.Dot(eye), 1.0f };
	}

	constexpr Vector3 Forward() const noexcept { return Vector3(-a.z, -b.z, -c.z).Normalized(); }
	constexpr Vector3 Back() const noexcept { return Vector3(a.z, b.z, c.z).Normalized(); }
	constexpr Vector3 Right() const noexcept { return Vector3(a.x, b.x, c.x).Normalized(); }
	constexpr Vector3 Left() const noexcept { return Vector3(-a.x, -b.x, -c.x).Normalized(); }
	constexpr Vector3 Up() const noexcept { return Vector3(a.y, b.y, c.y).Normalized(); }
	constexpr Vector3 Down() const noexcept { return Vector3(-a.y, -b.y, -c.y).Normalized(); }

	constexpr Matrix4 operator-() const noexcept { return { -a, -b, -c, -d }; }
	constexpr bool operator==(const Matrix4& m) const noexcept { return a == m.a && b == m.b && c == m.c && d == m.d; }
	constexpr bool operator!=(const Matrix4& m) const noexcept { return !(*this == m); }

	constexpr Vector4& operator[](U8 i) noexcept { return i == 0 ? a : (i == 1 ? b : (i == 2 ? c : d)); }
	constexpr const Vector4& operator[](U8 i) const noexcept { return i == 0 ? a : (i == 1 ? b : (i == 2 ? c : d)); }
	F32* Data() noexcept { return a.Data(); }
	const F32* Data() const noexcept { return a.Data(); }

	static const Matrix4 Identity;
	static const Matrix4 Zero;
};

inline constexpr Matrix4 Matrix4::Identity{};
inline constexpr Matrix4 Matrix4::Zero{ Vector4::Zero, Vector4::Zero, Vector4::Zero, Vector4::Zero };

// ============================================================================
// Deferred Quaternion <-> Matrix Methods
// ============================================================================

inline constexpr Quaternion2::Quaternion2(const Matrix2& mat) noexcept : x(mat.a.y), y(mat.a.x) {}

inline constexpr Matrix2 Quaternion2::ToMatrix2() const noexcept
{
	Quaternion2 q = Normalize();
	return { q.y, q.x, -q.x, q.y };
}
inline constexpr Matrix3 Quaternion2::ToMatrix3() const noexcept
{
	Quaternion2 q = Normalize();
	return { q.y, q.x, 0.0f, -q.x, q.y, 0.0f, 0.0f, 0.0f, 1.0f };
}
inline constexpr Matrix4 Quaternion2::RotationMatrix(Vector2 center) const noexcept
{
	Quaternion2 q = Normalize();
	F32 tx = center.x - q.y * center.x + q.x * center.y;
	F32 ty = center.y - q.x * center.x - q.y * center.y;
	return {
		{  q.y, q.x, 0.0f, 0.0f },
		{ -q.x, q.y, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f, 0.0f },
		{ tx,   ty,  0.0f, 1.0f }
	};
}

inline constexpr Matrix3 Quaternion3::ToMatrix3() const noexcept
{
	Quaternion3 q = Normalize();
	F32 xx = 2.0f * q.x * q.x, xy = 2.0f * q.x * q.y, xz = 2.0f * q.x * q.z, xw = 2.0f * q.x * q.w;
	F32 yy = 2.0f * q.y * q.y, yz = 2.0f * q.y * q.z, yw = 2.0f * q.y * q.w;
	F32 zz = 2.0f * q.z * q.z, zw = 2.0f * q.z * q.w;
	return {
		1.0f - yy - zz, xy + zw,        xz - yw,
		xy - zw,        1.0f - xx - zz, yz + xw,
		xz + yw,        yz - xw,        1.0f - xx - yy
	};
}
inline constexpr Matrix4 Quaternion3::ToMatrix4() const noexcept
{
	Quaternion3 q = Normalize();
	F32 xx = 2.0f * q.x * q.x, xy = 2.0f * q.x * q.y, xz = 2.0f * q.x * q.z, xw = 2.0f * q.x * q.w;
	F32 yy = 2.0f * q.y * q.y, yz = 2.0f * q.y * q.z, yw = 2.0f * q.y * q.w;
	F32 zz = 2.0f * q.z * q.z, zw = 2.0f * q.z * q.w;
	return {
		{ 1.0f - yy - zz, xy + zw,        xz - yw,        0.0f },
		{ xy - zw,        1.0f - xx - zz, yz + xw,        0.0f },
		{ xz + yw,        yz - xw,        1.0f - xx - yy, 0.0f },
		{ 0.0f,           0.0f,           0.0f,           1.0f }
	};
}
inline constexpr Matrix4 Quaternion3::RotationMatrix(Vector3 center) const noexcept
{
	Matrix4 r = ToMatrix4();
	Vector3 rotatedCenter = Vector3{
		r.a.x * center.x + r.b.x * center.y + r.c.x * center.z,
		r.a.y * center.x + r.b.y * center.y + r.c.y * center.z,
		r.a.z * center.x + r.b.z * center.y + r.c.z * center.z
	};
	r.SetPosition(center - rotatedCenter);
	return r;
}

