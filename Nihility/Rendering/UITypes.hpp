#pragma once

#include "Defines.hpp"
#include "Core/Color.hpp"
#include "Core/Containers.hpp"

enum class NH_API TextAlignment
{
	Left,
	Center,
	Right
};

enum class UIDrawType
{
	None,
	Panel,
	Text
};

enum class UIUnit : U8
{
	Pixel,			// Absolute physical pixels
	Percent,		// 1 percent of the parent's matching axis
	ParentWidth,	// 1 percent of the parent's width
	ParentHeight,	// 1 percent of the parent's height
	ParentMin,		// 1 percent of the parent's smaller dimension
	ParentMax,		// 1 percent of the parent's larger dimension
	ViewportWidth,	// 1 percent of the OS window's width
	ViewportHeight,	// 1 percent of the OS window's height
	ViewportMin,	// 1 percent of the OS window's smaller dimension
	ViewportMax,	// 1 percent of the OS window's larger dimension
	Inch,			// Physical screen inches
	Centimeters,	// Physical screen centimeters
	Millimeters,	// Physical screen millimeters
	Em,				// Relative to the parent element's font size
	Rem,			// Relative to the root OS window's font size
};

struct UIValue
{
	constexpr UIValue() : value(0.0f), unit(UIUnit::Pixel) {}
	constexpr UIValue(F32 value) : value(value), unit(UIUnit::Pixel) {}
	constexpr UIValue(F32 value, UIUnit unit) : value(value), unit(unit) {}

	constexpr UIValue& operator-() { value = -value; return *this; }

	F32 value = 0.0f;
	UIUnit unit = UIUnit::Pixel;
};

constexpr UIValue operator"" _px(LF64 value) { return { (F32)value, UIUnit::Pixel }; } // Absolute physical pixels
constexpr UIValue operator"" _per(LF64 value) { return { (F32)value, UIUnit::Percent }; } // 1 percent of the parent's matching axis
constexpr UIValue operator"" _pw(LF64 value) { return { (F32)value, UIUnit::ParentWidth }; } // 1 percent of the parent's width
constexpr UIValue operator"" _ph(LF64 value) { return { (F32)value, UIUnit::ParentHeight }; } // 1 percent of the parent's height
constexpr UIValue operator"" _pmin(LF64 value) { return { (F32)value, UIUnit::ParentMin }; } // 1 percent of the parent's smaller dimension
constexpr UIValue operator"" _pmax(LF64 value) { return { (F32)value, UIUnit::ParentMax }; } // 1 percent of the parent's larger dimension
constexpr UIValue operator"" _vw(LF64 value) { return { (F32)value, UIUnit::ViewportWidth }; } // 1 percent of the OS window's width
constexpr UIValue operator"" _vh(LF64 value) { return { (F32)value, UIUnit::ViewportHeight }; } // 1 percent of the OS window's height
constexpr UIValue operator"" _vmin(LF64 value) { return { (F32)value, UIUnit::ViewportMin }; } // 1 percent of the OS window's smaller dimension
constexpr UIValue operator"" _vmax(LF64 value) { return { (F32)value, UIUnit::ViewportMax }; } // 1 percent of the OS window's larger dimension
constexpr UIValue operator"" _in(LF64 value) { return { (F32)value, UIUnit::Inch }; } // Physical screen inches
constexpr UIValue operator"" _cm(LF64 value) { return { (F32)value, UIUnit::Centimeters }; } // Physical screen centimeters
constexpr UIValue operator"" _mm(LF64 value) { return { (F32)value, UIUnit::Millimeters }; } // Physical screen millimeters
constexpr UIValue operator"" _em(LF64 value) { return { (F32)value, UIUnit::Em }; } // Relative to the parent element's font size
constexpr UIValue operator"" _rem(LF64 value) { return { (F32)value, UIUnit::Rem }; } // Relative to the root OS window's font size

constexpr UIValue operator"" _px(U64 value) { return { (F32)value, UIUnit::Pixel }; } // Absolute physical pixels
constexpr UIValue operator"" _per(U64 value) { return { (F32)value, UIUnit::Percent }; } // 1 percent of the parent's matching axis
constexpr UIValue operator"" _pw(U64 value) { return { (F32)value, UIUnit::ParentWidth }; } // 1 percent of the parent's width
constexpr UIValue operator"" _ph(U64 value) { return { (F32)value, UIUnit::ParentHeight }; } // 1 percent of the parent's height
constexpr UIValue operator"" _pmin(U64 value) { return { (F32)value, UIUnit::ParentMin }; } // 1 percent of the parent's smaller dimension
constexpr UIValue operator"" _pmax(U64 value) { return { (F32)value, UIUnit::ParentMax }; } // 1 percent of the parent's larger dimension
constexpr UIValue operator"" _vw(U64 value) { return { (F32)value, UIUnit::ViewportWidth }; } // 1 percent of the OS window's width
constexpr UIValue operator"" _vh(U64 value) { return { (F32)value, UIUnit::ViewportHeight }; } // 1 percent of the OS window's height
constexpr UIValue operator"" _vmin(U64 value) { return { (F32)value, UIUnit::ViewportMin }; } // 1 percent of the OS window's smaller dimension
constexpr UIValue operator"" _vmax(U64 value) { return { (F32)value, UIUnit::ViewportMax }; } // 1 percent of the OS window's larger dimension
constexpr UIValue operator"" _in(U64 value) { return { (F32)value, UIUnit::Inch }; } // Physical screen inches
constexpr UIValue operator"" _cm(U64 value) { return { (F32)value, UIUnit::Centimeters }; } // Physical screen centimeters
constexpr UIValue operator"" _mm(U64 value) { return { (F32)value, UIUnit::Millimeters }; } // Physical screen millimeters
constexpr UIValue operator"" _em(U64 value) { return { (F32)value, UIUnit::Em }; } // Relative to the parent element's font size
constexpr UIValue operator"" _rem(U64 value) { return { (F32)value, UIUnit::Rem }; } // Relative to the root OS window's font size

struct NH_API UIVector
{
	UIValue x = 0_px;
	UIValue y = 0_px;
};

struct NH_API UIFieldOpts
{
	Color labelColor{ 0.65f, 0.68f, 0.74f, 1.0f };
	F32 dragSpeed = 0.1f;
	I32 decimals = 2;
	bool hasRange = false;
	F32 minVal = 0.0f;
	F32 maxVal = 1.0f;
	bool useSlider = false;
	bool highlightBorder = false;
	Color highlightColor{ 0.35f, 0.70f, 1.00f, 1.0f };
	F32 rightReserve = 0.0f;
	F32 fixedControlWidth = 0.0f;
	String hint;
	const char* axisHints[4] = { "X", "Y", "Z", "W" };
};

struct Scissor
{
	Vector2UInt extent;
	Vector2Int offset;
};

struct UIDrawCmd
{
	UIDrawType type = UIDrawType::None;
	U32 indexCount = 0;
	U32 indexOffset = 0;
	Scissor scissor;
};

struct UIVertex
{
	Vector2 position;
	Vector2 uv;
	Vector2 texUv;
	Vector4 color;
	U32 textureIndex = U32_MAX;
	Vector2 rectSize{ 0.0f, 0.0f };
	F32 cornerRadius = 0.0f;
	F32 borderThickness = 0.0f;
	Vector4 borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
};

struct TextVertex
{
	Vector2 position;
	Vector2 uv;
	Vector4 color;
	F32 boldness;
	U32 textureIndex;
};

