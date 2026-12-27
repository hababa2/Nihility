#pragma once

#if defined(_WIN32)
#	define NH_PLATFORM_WINDOWS
#elif defined(__APPLE__)
#	include <TargetConditionals.h>
#	if TARGET_IPHONE_SIMULATOR
#		define NH_PLATFORM_IOS_SIM
#		define NH_PLATFORM_IOS
#	elif TARGET_OS_IPHONE
#		define NH_PLATFORM_IOS
#	elif TARGET_OS_MAC
#		define NH_PLATFORM_MAC
#	elif TARGET_OS_MACCATALYST
#		define NH_PLATFORM_MACCATALYST
#	else
#		error "Unknown Apple platform"
#	endif
#elif defined(__ANDROID__)
#	define NH_PLATFORM_ANDROID
#elif defined(__linux__)
#	define NH_PLATFORM_LINUX
#elif defined(__unix__)
#	define NH_PLATFORM_UNIX
#elif defined(_POSIX_VERSION)
#	define NH_PLATFORM_POSIX
#else
#	error "Unknown Platform"
#endif

#if defined (NH_PLATFORM_WINDOWS) || defined (__LITTLE_ENDIAN__) || (defined (__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#	define NH_LITTLE_ENDIAN
#elif defined (__BIG_ENDIAN__) || (defined (__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#	define NH_BIG_ENDIAN
#else
#	warning "Could not determine endianness! Falling back to little endian..."
#	define NH_LITTLE_ENDIAN
#endif

#ifdef _DEBUG
#	define NH_DEBUG
#	define ASSERTIONS_ENABLED
#else
#	define NH_RELEASE
#endif

#ifdef ASSERTIONS_ENABLED
#	define BreakPoint __debugbreak()	// Halts the execution of the program when reached
/// <summary>
/// Halts the execution of the program if expr is false
/// </summary>
/// <param name="expr:">The expression to check</param>
#	define ASSERT(expr) if (expr) { } else { BreakPoint; }
#else
#	define BreakPoint
#	define ASSERT(expr) expr;
#endif

#ifdef NH_EXPORT
#	define NH_API __declspec(dllexport)
#else
#	define NH_API __declspec(dllimport)
#endif

#define FUNCTION_NAME __FUNCTION__	// Replaced by the name of this function ex. namespace::Class::Function<template args>
#define FILE_NAME __FILE__			// Replaced by the name of this file ex. C:/file.cpp
#define LINE_NUMBER __LINE__		// Replaced by the line number ex. 123

#define NH_INLINE __forceinline				// Tries to force the compiler to inline a function
#define NH_NOINLINE __declspec(noinline)	// Tries to force the compiler to not inline a function

#define NH_NODISCARD [[nodiscard]]							// Issues a warning when the return value of a function isn't captured
#define NH_NODISCARD_MSG(message) [[nodiscard(message)]]	// Issues a warning when the return value of a function isn't captured

/// <summary>
/// Deletes a class's constructor, assignment operators, and destructor
/// </summary>
/// <param name="class">The class to make static</param>
#define STATIC_CLASS(class)			\
class() = delete;					\
~class() = delete;					\
class(class&) = delete;				\
class(class&&) = delete;			\
class& operator=(class&) = delete;	\
class& operator=(class&&) = delete;	

typedef unsigned char U8;		//Unsigned 8-bit integer
typedef unsigned short U16;		//Unsigned 16-bit integer
typedef unsigned int U32;		//Unsigned 32-bit integer
typedef unsigned long UL32;		//Unsigned 32-bit integer
typedef unsigned long long U64;	//Unsigned 64-bit integer

typedef signed char I8;			//Signed 8-bit integer
typedef signed short I16;		//Signed 16-bit integer
typedef signed int I32;			//Signed 32-bit integer
typedef signed long L32;		//Signed 32-bit integer
typedef signed long long I64;	//Signed 64-bit integer

typedef float F32;				//32-bit floating point number
typedef double F64;				//64-bit floating point number
typedef long double LF64;		//64-bit floating point number on window, 80 or 128-bit on other platforms

typedef char C;					//8-bit ascii character
typedef char8_t C8;				//8-bit ascii character
typedef char16_t C16;			//16-bit unicode character
typedef wchar_t CW;				//Platform defined wide character, WINDOWS: 16-bit, OTHER: 32-bit
typedef char32_t C32;			//32-bit unicode character

typedef decltype(nullptr) NullPointer; //Nullptr type

static constexpr inline U64 U64_MAX = static_cast<U64>(0xFFFFFFFFFFFFFFFFUi64);	//Maximum value of an unsigned 64-bit integer
static constexpr inline U64 U64_MIN = static_cast<U64>(0x0000000000000000Ui64);	//Minimum value of an unsigned 64-bit integer
static constexpr inline I64 I64_MAX = static_cast<I64>(0x7FFFFFFFFFFFFFFFi64);	//Maximum value of a signed 64-bit integer
static constexpr inline I64 I64_MIN = static_cast<I64>(0x8000000000000000i64);	//Minimum value of a signed 64-bit integer
static constexpr inline U32 U32_MAX = static_cast<U32>(0xFFFFFFFFU);			//Maximum value of an unsigned 32-bit integer
static constexpr inline U32 U32_MIN = static_cast<U32>(0x00000000U);			//Minimum value of an unsigned 32-bit integer
static constexpr inline I32 I32_MAX = static_cast<I32>(0x7FFFFFFF);				//Maximum value of a signed 32-bit integer
static constexpr inline I32 I32_MIN = static_cast<I32>(0x80000000);				//Minimum value of a signed 32-bit integer
static constexpr inline UL32 UL32_MAX = static_cast<UL32>(0xFFFFFFFFUL);		//Maximum value of an unsigned 32-bit integer
static constexpr inline UL32 UL32_MIN = static_cast<UL32>(0x00000000UL);		//Minimum value of an unsigned 32-bit integer
static constexpr inline L32 L32_MAX = static_cast<L32>(0x7FFFFFFFL);			//Maximum value of a signed 32-bit integer
static constexpr inline L32 L32_MIN = static_cast<L32>(0x80000000L);			//Minimum value of a signed 32-bit integer
static constexpr inline U16 U16_MAX = static_cast<U16>(0xFFFFU);				//Maximum value of an unsigned 16-bit integer
static constexpr inline U16 U16_MIN = static_cast<U16>(0x0000U);				//Minimum value of an unsigned 16-bit integer
static constexpr inline I16 I16_MAX = static_cast<I16>(0x7FFF);					//Maximum value of a signed 16-bit integer
static constexpr inline I16 I16_MIN = static_cast<I16>(0x8000);					//Minimum value of a signed 16-bit integer
static constexpr inline U8 U8_MAX = static_cast<U8>(0xFFU);						//Maximum value of an unsigned 8-bit integer
static constexpr inline U8 U8_MIN = static_cast<U8>(0x00U);						//Minimum value of an unsigned 8-bit integer
static constexpr inline I8 I8_MAX = static_cast<I8>(0x7F);						//Maximum value of a signed 8-bit integer
static constexpr inline I8 I8_MIN = static_cast<I8>(0x80);						//Minimum value of a signed 8-bit integer
static constexpr inline F32 F32_MAX = static_cast<F32>(3.402823466e+38F);		//Maximum value of a 32-bit float
static constexpr inline F32 F32_MIN = static_cast<F32>(1.175494351e-38F);		//Minimum value of a 32-bit float
static constexpr inline F64 F64_MAX = static_cast<F64>(1.7976931348623158e+308);//Maximum value of a 64-bit float
static constexpr inline F64 F64_MIN = static_cast<F64>(2.2250738585072014e-308);//Minimum value of a 64-bit float

/// <summary>
/// Gets the element count of a static array
/// </summary>
/// <returns>The count of elements</returns>
template<class Type, U64 Count> constexpr U64 CountOf(Type(&)[Count]) { return Count; }

/// <summary>
/// Gets the element count of a static array
/// </summary>
/// <returns>The count of elements</returns>
template<class Type, U32 Count> constexpr U32 CountOf32(Type(&)[Count]) { return Count; }

/// <summary>
/// Creates a number that represents a version
/// </summary>
/// <param name="major">The major version</param>
/// <param name="minor">The minor version</param>
/// <param name="patch">The patch version</param>
/// <returns>The version number</returns>
constexpr U32 MakeVersionNumber(U8 major, U8 minor, U8 patch)
{
	return (major << 16) | (minor << 8) | patch;
}

/// <summary>
/// Extracts the patch number from a version number
/// </summary>
/// <param name="versionNumber">The version number to get the patch number from</param>
/// <returns>The patch number</returns>
constexpr U32 GetPatchVersion(U32 versionNumber)
{
	constexpr U32 PATCH_MASK = 0b11111111;
	return versionNumber & PATCH_MASK;
}

/// <summary>
/// Extracts the minor number from a version number
/// </summary>
/// <param name="versionNumber">The version number to get the minor number from</param>
/// <returns>The minor number</returns>
constexpr U32 GetMinorVersion(U32 versionNumber)
{
	constexpr U32 MINOR_MASK = 0b1111111100000000;
	return (versionNumber & MINOR_MASK) >> 8;
}

/// <summary>
/// Extracts the major number from a version number
/// </summary>
/// <param name="versionNumber">The version number to get the major number from</param>
/// <returns>The major number</returns>
constexpr U32 GetMajorVersion(U32 versionNumber)
{
	constexpr U32 MAJOR_MASK = 0b111111110000000000000000;
	return (versionNumber & MAJOR_MASK) >> 16;
}

#include "TypeTraits.hpp"
#include <cfloat>
#include <bit>

namespace TypeTraits
{
	static inline constexpr unsigned long long U64_MAX = 0xFFFFFFFFFFFFFFFFULL;	//Maximum value of an unsigned 64-bit integer
	static inline constexpr unsigned long long U64_MIN = 0x0000000000000000ULL;	//Minimum value of an unsigned 64-bit integer
	static inline constexpr signed long long I64_MAX = 0x7FFFFFFFFFFFFFFFLL;	//Maximum value of a signed 64-bit integer
	static inline constexpr signed long long I64_MIN = 0x8000000000000000LL;	//Minimum value of a signed 64-bit integer
	static inline constexpr unsigned int U32_MAX = 0xFFFFFFFFU;					//Maximum value of an unsigned 32-bit integer
	static inline constexpr unsigned int U32_MIN = 0x00000000U;					//Minimum value of an unsigned 32-bit integer
	static inline constexpr signed int I32_MAX = 0x7FFFFFFFI32;					//Maximum value of a signed 32-bit integer
	static inline constexpr signed int I32_MIN = 0x80000000I32;					//Minimum value of a signed 32-bit integer
	static inline constexpr unsigned long UL32_MAX = 0xFFFFFFFFUL;				//Maximum value of an unsigned 32-bit integer
	static inline constexpr unsigned long UL32_MIN = 0x00000000UL;				//Minimum value of an unsigned 32-bit integer
	static inline constexpr signed long L32_MAX = 0x7FFFFFFFL;					//Maximum value of a signed 32-bit integer
	static inline constexpr signed long L32_MIN = 0x80000000L;					//Minimum value of a signed 32-bit integer
	static inline constexpr unsigned short U16_MAX = 0xFFFFUI16;				//Maximum value of an unsigned 16-bit integer
	static inline constexpr unsigned short U16_MIN = 0x0000UI16;				//Minimum value of an unsigned 16-bit integer
	static inline constexpr signed short I16_MAX = 0x7FFFI16;					//Maximum value of a signed 16-bit integer
	static inline constexpr signed short I16_MIN = 0x8000I16;					//Minimum value of a signed 16-bit integer
	static inline constexpr unsigned char U8_MAX = 0xFFUI8;						//Maximum value of an unsigned 8-bit integer
	static inline constexpr unsigned char U8_MIN = 0x00UI8;						//Minimum value of an unsigned 8-bit integer
	static inline constexpr signed char I8_MAX = 0x7FI8;						//Maximum value of a signed 8-bit integer
	static inline constexpr signed char I8_MIN = 0x80I8;						//Minimum value of a signed 8-bit integer
	static inline constexpr float F32_MAX = 3.402823466e+38F;					//Maximum value of a 32-bit float
	static inline constexpr float F32_MIN = 1.175494351e-38F;					//Minimum value of a 32-bit float
	static inline constexpr double F64_MAX = 1.7976931348623158e+308;			//Maximum value of a 64-bit float
	static inline constexpr double F64_MIN = 2.2250738585072014e-308;			//Minimum value of a 64-bit float
	static inline constexpr long double LDBL_MAX_VAL = LDBL_MAX;				//Maximum value of a long double
	static inline constexpr long double LDBL_MIN_VAL = LDBL_MIN;				//Minimum positive value of a long double
}

template <class Type> struct Traits
{
	using Base = RemoveQuals<Type>;

private:
	static constexpr Base GetMaxValue()
	{
		if constexpr (IsSame<Base, char>) { return TypeTraits::U8_MAX; }
		if constexpr (IsSame<Base, unsigned char>) { return TypeTraits::U8_MAX; }
		if constexpr (IsSame<Base, signed char>) { return TypeTraits::I8_MAX; }
		if constexpr (IsSame<Base, char8_t>) { return TypeTraits::U8_MAX; }

#ifdef NH_PLATFORM_WINDOWS
		if constexpr (IsSame<Base, wchar_t>) { return TypeTraits::U16_MAX; }
#else
		if constexpr (IsSame<Base, wchar_t>) { return TypeTraits::U32_MAX; }
#endif
		if constexpr (IsSame<Base, char16_t>) { return TypeTraits::U16_MAX; }
		if constexpr (IsSame<Base, short>) { return TypeTraits::I16_MAX; }
		if constexpr (IsSame<Base, unsigned short>) { return TypeTraits::U16_MAX; }
		if constexpr (IsSame<Base, signed short>) { return TypeTraits::I16_MAX; }

		if constexpr (IsSame<Base, char32_t>) { return TypeTraits::U32_MAX; }
		if constexpr (IsSame<Base, int>) { return TypeTraits::I32_MAX; }
		if constexpr (IsSame<Base, unsigned int>) { return TypeTraits::U32_MAX; }
		if constexpr (IsSame<Base, signed int>) { return TypeTraits::I32_MAX; }
		if constexpr (IsSame<Base, long>) { return TypeTraits::I32_MAX; }
		if constexpr (IsSame<Base, unsigned long>) { return TypeTraits::U32_MAX; }
		if constexpr (IsSame<Base, signed long>) { return TypeTraits::I32_MAX; }

		if constexpr (IsSame<Base, long long>) { return TypeTraits::I64_MAX; }
		if constexpr (IsSame<Base, unsigned long long>) { return TypeTraits::U64_MAX; }
		if constexpr (IsSame<Base, signed long long>) { return TypeTraits::I64_MAX; }

		if constexpr (IsSame<Base, float>) { return TypeTraits::F32_MAX; }
		if constexpr (IsSame<Base, double>) { return TypeTraits::F64_MAX; }
		if constexpr (IsSame<Base, long double>) { return TypeTraits::LDBL_MAX_VAL; }
	}

	static constexpr Base GetMinValue()
	{
		if constexpr (IsSame<Base, char>) { return TypeTraits::U8_MIN; }
		if constexpr (IsSame<Base, unsigned char>) { return TypeTraits::U8_MIN; }
		if constexpr (IsSame<Base, signed char>) { return TypeTraits::I8_MIN; }
		if constexpr (IsSame<Base, char8_t>) { return TypeTraits::U8_MIN; }

#ifdef NH_PLATFORM_WINDOWS
		if constexpr (IsSame<Base, wchar_t>) { return TypeTraits::U16_MIN; }
#else
		if constexpr (IsSame<Base, wchar_t>) { return TypeTraits::U32_MIN; }
#endif
		if constexpr (IsSame<Base, char16_t>) { return TypeTraits::U16_MIN; }
		if constexpr (IsSame<Base, short>) { return TypeTraits::I16_MIN; }
		if constexpr (IsSame<Base, unsigned short>) { return TypeTraits::U16_MIN; }
		if constexpr (IsSame<Base, signed short>) { return TypeTraits::I16_MIN; }

		if constexpr (IsSame<Base, char32_t>) { return TypeTraits::U32_MIN; }
		if constexpr (IsSame<Base, int>) { return TypeTraits::I32_MIN; }
		if constexpr (IsSame<Base, unsigned int>) { return TypeTraits::U32_MIN; }
		if constexpr (IsSame<Base, signed int>) { return TypeTraits::I32_MIN; }
		if constexpr (IsSame<Base, long>) { return TypeTraits::I32_MIN; }
		if constexpr (IsSame<Base, unsigned long>) { return TypeTraits::U32_MIN; }
		if constexpr (IsSame<Base, signed long>) { return TypeTraits::I32_MIN; }

		if constexpr (IsSame<Base, long long>) { return TypeTraits::I64_MIN; }
		if constexpr (IsSame<Base, unsigned long long>) { return TypeTraits::U64_MIN; }
		if constexpr (IsSame<Base, signed long long>) { return TypeTraits::I64_MIN; }

		if constexpr (IsSame<Base, float>) { return TypeTraits::F32_MIN; }
		if constexpr (IsSame<Base, double>) { return TypeTraits::F64_MIN; }
		if constexpr (IsSame<Base, long double>) { return TypeTraits::LDBL_MIN_VAL; }
	}

	static constexpr unsigned long long GetNumericalBits()
	{
		if constexpr (IsSame<Base, char>) { return 8; }
		if constexpr (IsSame<Base, unsigned char>) { return 8; }
		if constexpr (IsSame<Base, signed char>) { return 7; }
		if constexpr (IsSame<Base, char8_t>) { return 8; }

#ifdef NH_PLATFORM_WINDOWS
		if constexpr (IsSame<Base, wchar_t>) { return 16; }
#else
		if constexpr (IsSame<Base, wchar_t>) { return 32; }
#endif
		if constexpr (IsSame<Base, char16_t>) { return 16; }
		if constexpr (IsSame<Base, short>) { return 15; }
		if constexpr (IsSame<Base, unsigned short>) { return 16; }
		if constexpr (IsSame<Base, signed short>) { return 15; }

		if constexpr (IsSame<Base, char32_t>) { return 32; }
		if constexpr (IsSame<Base, int>) { return 31; }
		if constexpr (IsSame<Base, unsigned int>) { return 32; }
		if constexpr (IsSame<Base, signed int>) { return 31; }
		if constexpr (IsSame<Base, long>) { return 31; }
		if constexpr (IsSame<Base, unsigned long>) { return 32; }
		if constexpr (IsSame<Base, signed long>) { return 31; }

		if constexpr (IsSame<Base, long long>) { return 63; }
		if constexpr (IsSame<Base, unsigned long long>) { return 64; }
		if constexpr (IsSame<Base, signed long long>) { return 63; }

		if constexpr (IsSame<Base, float>) { return 24; }
		if constexpr (IsSame<Base, double>) { return 53; }
		if constexpr (IsSame<Base, long double>) { return static_cast<unsigned long long>(LDBL_MANT_DIG); }

		if constexpr (IsSame<Base, bool>) { return 1; }
	}

	static constexpr Base GetInfinity()
	{
		if constexpr (IsSame<Base, float>) { return __builtin_huge_valf(); }
		if constexpr (IsSame<Base, double>) { return __builtin_huge_val(); }
		if constexpr (IsSame<Base, long double>) { return static_cast<long double>(__builtin_huge_val()); }

		return 0;
	}

	static constexpr Base GetNaN()
	{
		if constexpr (IsSame<Base, float>) { return __builtin_nanf("0"); }
		if constexpr (IsSame<Base, double>) { return __builtin_nan("0"); }
		if constexpr (IsSame<Base, long double>) { return static_cast<long double>(__builtin_nan("0")); }

		return 0;
	}

	static constexpr Base GetEpsilon()
	{
		if constexpr (IsSame<Base, float>) { return 1.192092896e-06F; }
		if constexpr (IsSame<Base, double>) { return 2.22045e-16; }
		if constexpr (IsSame<Base, long double>) { return LDBL_EPSILON; }

		return 0;
	}

	static constexpr Base GetMaxPrecision()
	{
		if constexpr (IsSame<Base, float>) { return (float)(1i64 << 23); }
		if constexpr (IsSame<Base, double>) { return (double)(1i64 << 52); }
		if constexpr (IsSame<Base, long double>) { return static_cast<long double>(1ULL << (LDBL_MANT_DIG - 1)); }

		return 0;
	}

public:
	static constexpr inline Base MaxValue = GetMaxValue();
	static constexpr inline Base MinValue = GetMinValue();
	static constexpr inline unsigned long long NumericalBits = GetNumericalBits();
	static constexpr inline Base Infinity = GetInfinity();
	static constexpr inline Base NaN = GetNaN();
	static constexpr inline Base Epsilon = GetEpsilon();
	static constexpr inline Base MaxPrecision = GetMaxPrecision();
};

template<Unsigned T>
NH_NODISCARD constexpr T BitCeiling(const T val) noexcept
{
	if (val <= 1u) { return T{ 1 }; }

	return static_cast<T>(T{ 1 } << (Traits<T>::NumericalBits - std::countl_zero(static_cast<T>(val - 1))));
}

template<Unsigned T>
NH_NODISCARD constexpr T BitFloor(const T val) noexcept
{
	if (val == 0u) { return val; }

	return static_cast<T>(T{ 1 } << (Traits<T>::NumericalBits - 1 - std::countl_zero(val)));
}

template<Unsigned T>
NH_NODISCARD constexpr T DegreeOfTwo(const T val) noexcept
{
	if (val <= 1u) { return T{ 0 }; }

	return static_cast<T>(Traits<T>::NumericalBits - 1 - std::countl_zero(val));
}

template<Enum Type>
NH_NODISCARD constexpr UnderlyingType<Type> operator*(Type value) noexcept
{
	return ToUnderlying(value);
}

#include "Math/Hashing.hpp"