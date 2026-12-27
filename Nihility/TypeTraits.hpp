#pragma once

namespace TypeTraits
{
	template <class Type, Type Val>
	struct IntegralConstant
	{
		using ValueType = Type;
		using ThisType = IntegralConstant;
		static inline constexpr Type Value = Val;

		constexpr operator ValueType() const noexcept { return Value; }
		NH_NODISCARD constexpr ValueType operator()() const noexcept { return Value; }
	};

	template <bool Val>
	using BoolConstant = IntegralConstant<bool, Val>;

	template <class Type>
	struct TypeIdentityImpl
	{
		using TypeResult = Type;
	};

	template <class...>
	using VoidImpl = void;

	template <bool Condition, class TrueResult, class FalseResult>
	struct ConditionalImpl { using TypeResult = TrueResult; };

	template <class TrueResult, class FalseResult>
	struct ConditionalImpl<false, TrueResult, FalseResult> { using TypeResult = FalseResult; };

	template <bool Test, class Type = void>
	struct EnableImpl {};

	template <class Type>
	struct EnableImpl<true, Type> { using TypeResult = Type; };

	template <class Type, Type... Values>
	struct Sequence
	{
		using ValueType = Type;

		NH_NODISCARD static constexpr unsigned long long Size() noexcept
		{
			return sizeof...(Values);
		}
	};

	template <class Type> struct RemoveConstImpl { using TypeResult = Type; };
	template <class Type> struct RemoveConstImpl<const Type> { using TypeResult = Type; };

	template <class Type> struct RemoveVolatileImpl { using TypeResult = Type; };
	template <class Type> struct RemoveVolatileImpl<volatile Type> { using TypeResult = Type; };

	template <class Type> struct RemoveQualsImpl { using TypeResult = Type; };
	template <class Type> struct RemoveQualsImpl<const Type> { using TypeResult = Type; };
	template <class Type> struct RemoveQualsImpl<volatile Type> { using TypeResult = Type; };
	template <class Type> struct RemoveQualsImpl<const volatile Type> { using TypeResult = Type; };

	template <class From, class To> struct CopyQualsImpl { using TypeResult = To; };
	template <class From, class To> struct CopyQualsImpl<const From, To> { using TypeResult = const To; };
	template <class From, class To> struct CopyQualsImpl<volatile From, To> { using TypeResult = volatile To; };
	template <class From, class To> struct CopyQualsImpl<const volatile From, To> { using TypeResult = const volatile To; };

	template <class Type> struct RemoveReferenceImpl { using TypeResult = Type; };
	template <class Type> struct RemoveReferenceImpl<Type&> { using TypeResult = Type; };
	template <class Type> struct RemoveReferenceImpl<Type&&> { using TypeResult = Type; };

	template <class Type> struct AddLvalRefImpl { using TypeResult = Type; };
	template <class Type> requires requires { typename TypeIdentityImpl<Type&>::TypeResult; }
	struct AddLvalRefImpl<Type> { using TypeResult = Type&; };

	template <class Type> struct AddRvalRefImpl { using TypeResult = Type; };
	template <class Type> requires requires { typename TypeIdentityImpl<Type&&>::TypeResult; }
	struct AddRvalRefImpl<Type> { using TypeResult = Type&&; };

	template <class Type> struct RemovePointerImpl { using TypeResult = Type; };
	template <class Type> struct RemovePointerImpl<Type*> { using TypeResult = Type; };
	template <class Type> struct RemovePointerImpl<Type* const> { using TypeResult = Type; };
	template <class Type> struct RemovePointerImpl<Type* volatile> { using TypeResult = Type; };
	template <class Type> struct RemovePointerImpl<Type* const volatile> { using TypeResult = Type; };

	template <class Type> struct RemovePointerAllImpl { using TypeResult = Type; };
	template <class Type> struct RemovePointerAllImpl<Type*> : RemovePointerAllImpl<Type> {};
	template <class Type> struct RemovePointerAllImpl<Type* const> : RemovePointerAllImpl<Type> {};
	template <class Type> struct RemovePointerAllImpl<Type* volatile> : RemovePointerAllImpl<Type> {};
	template <class Type> struct RemovePointerAllImpl<Type* const volatile> : RemovePointerAllImpl<Type> {};

	template <class Type> struct AddPointerImpl { using TypeResult = Type; };
	template <class Type> requires requires { typename TypeIdentityImpl<typename RemoveReferenceImpl<Type>::TypeResult*>::TypeResult; }
	struct AddPointerImpl<Type> { using TypeResult = typename RemoveReferenceImpl<Type>::TypeResult*; };

	template <class Type, unsigned long long Count> struct GetPointerCountImpl { static inline constexpr unsigned long long Value = Count; };
	template <class Type, unsigned long long Count> struct GetPointerCountImpl<Type*, Count> : GetPointerCountImpl<Type, Count + 1> {};
	template <class Type, unsigned long long Count> struct GetPointerCountImpl<Type* const, Count> : GetPointerCountImpl<Type, Count + 1> {};
	template <class Type, unsigned long long Count> struct GetPointerCountImpl<Type* volatile, Count> : GetPointerCountImpl<Type, Count + 1> {};
	template <class Type, unsigned long long Count> struct GetPointerCountImpl<Type* const volatile, Count> : GetPointerCountImpl<Type, Count + 1> {};

	template <class Type, unsigned long long Count>
	struct ApplyPointersImpl { using TypeResult = typename ApplyPointersImpl<Type*, Count - 1>::TypeResult; };
	template <class Type>
	struct ApplyPointersImpl<Type, 0> { using TypeResult = Type; };

	template <class Type> struct RemoveArrayImpl { using TypeResult = Type; };
	template <class Type> struct RemoveArrayImpl<Type[]> { using TypeResult = Type; };
	template <class Type, unsigned long long N> struct RemoveArrayImpl<Type[N]> { using TypeResult = Type; };

	template <class Type> struct RemoveArraysImpl { using TypeResult = Type; };
	template <class Type> struct RemoveArraysImpl<Type[]> : RemoveArraysImpl<Type> {};
	template <class Type, unsigned long long N> struct RemoveArraysImpl<Type[N]> : RemoveArraysImpl<Type> {};

	template <class Type> struct ArrayRankImpl { static inline constexpr unsigned long long Value = 0; };
	template <class Type> struct ArrayRankImpl<Type[]> { static inline constexpr unsigned long long Value = ArrayRankImpl<Type>::Value + 1; };
	template <class Type, unsigned long long N> struct ArrayRankImpl<Type[N]> { static inline constexpr unsigned long long Value = ArrayRankImpl<Type>::Value + 1; };

	template <class Type, unsigned int Dim> struct ArrayExtentImpl { static inline constexpr unsigned long long Value = 0; };
	template <class Type> struct ArrayExtentImpl<Type[], 0> { static inline constexpr unsigned long long Value = 0; };
	template <class Type, unsigned int Dim> struct ArrayExtentImpl<Type[], Dim> : ArrayExtentImpl<Type, Dim - 1> {};
	template <class Type, unsigned long long N> struct ArrayExtentImpl<Type[N], 0> { static inline constexpr unsigned long long Value = N; };
	template <class Type, unsigned long long N, unsigned int Dim> struct ArrayExtentImpl<Type[N], Dim> : ArrayExtentImpl<Type, Dim - 1> {};
}

template <class Type, Type Val>
using IntegralConstant = TypeTraits::IntegralConstant<Type, Val>;

template <bool Val>
using BoolConstant = TypeTraits::BoolConstant<Val>;

using TrueConstant = BoolConstant<true>;
using FalseConstant = BoolConstant<false>;

template <class Type>
using TypeIdentity = typename TypeTraits::TypeIdentityImpl<Type>::TypeResult;

template <class... Types>
using VoidType = TypeTraits::VoidImpl<Types...>;

template <class> inline constexpr bool True = true;
template <class> inline constexpr bool False = false;

template <bool Condition, class TrueResult, class FalseResult>
using Conditional = typename TypeTraits::ConditionalImpl<Condition, TrueResult, FalseResult>::TypeResult;

template <bool Test, class Type = void>
using Enable = typename TypeTraits::EnableImpl<Test, Type>::TypeResult;

template <unsigned long long... Values>
using IndexSequence = TypeTraits::Sequence<unsigned long long, Values...>;

#if defined(_MSC_VER) || defined(__clang__)
template <class Type, Type Size>
using MakeSequence = __make_integer_seq<TypeTraits::Sequence, Type, Size>;
template <unsigned long long Size>
using MakeIndexSequence = __make_integer_seq<TypeTraits::Sequence, unsigned long long, Size>;
#else
template <class Type, Type Size>
using MakeSequence = TypeTraits::Sequence<Type, __integer_pack(Size)...>;
template <unsigned long long Size>
using MakeIndexSequence = TypeTraits::Sequence<unsigned long long, __integer_pack(Size)...>;
#endif

template <class Type> inline constexpr unsigned long long Alignment = alignof(Type);

NH_NODISCARD constexpr bool ConstantEvaluation() noexcept
{
	if consteval { return true; }
	else { return false; }
}

[[noreturn]] NH_INLINE void Unreachable() noexcept
{
#if defined(_MSC_VER) && !defined(__clang__)
	__assume(false);
#else
	__builtin_unreachable();
#endif
}

template <class Type> using RemoveConst = typename TypeTraits::RemoveConstImpl<Type>::TypeResult;
template <class Type> using RemoveVolatile = typename TypeTraits::RemoveVolatileImpl<Type>::TypeResult;
template <class Type> using RemoveQuals = typename TypeTraits::RemoveQualsImpl<Type>::TypeResult;

template <class Type> using AddConst = const Type;
template <class Type> using AddVolatile = volatile Type;
template <class Type> using AddQuals = const volatile Type;
template <class From, class To> using CopyQuals = typename TypeTraits::CopyQualsImpl<From, To>::TypeResult;

template <class Type> using RemoveReference = typename TypeTraits::RemoveReferenceImpl<Type>::TypeResult;
template <class Type> using RemoveQualsReference = RemoveQuals<RemoveReference<Type>>;
template <class Type> using AddLvalReference = typename TypeTraits::AddLvalRefImpl<Type>::TypeResult;
template <class Type> using AddRvalReference = typename TypeTraits::AddRvalRefImpl<Type>::TypeResult;

template <class Type> using RemovePointer = typename TypeTraits::RemovePointerImpl<Type>::TypeResult;
template <class Type> using RemovePointers = typename TypeTraits::RemovePointerAllImpl<Type>::TypeResult;
template <class Type> using AddPointer = typename TypeTraits::AddPointerImpl<Type>::TypeResult;
template <class Type, unsigned long long Count> using AddPointers = typename TypeTraits::ApplyPointersImpl<Type, Count>::TypeResult;
template <class Type> inline constexpr unsigned long long PointerCount = TypeTraits::GetPointerCountImpl<Type, 0>::Value;

template <class Type> using RemoveArray = typename TypeTraits::RemoveArrayImpl<Type>::TypeResult;
template <class Type> using RemoveArrays = typename TypeTraits::RemoveArraysImpl<Type>::TypeResult;
template <class Type> inline constexpr unsigned long long ArrayRank = TypeTraits::ArrayRankImpl<Type>::Value;
template <class Type, unsigned int Dim = 0> inline constexpr unsigned long long ArrayExtent = TypeTraits::ArrayExtentImpl<Type, Dim>::Value;

template <class Type> using BaseType = RemoveQualsReference<RemovePointers<RemoveArrays<Type>>>;

template <class, class> inline constexpr bool IsSame = false;
template <class Type> inline constexpr bool IsSame<Type, Type> = true;
template <class A, class B> concept SameAs = IsSame<A, B>;

template <class Type, class... Rest> inline constexpr bool AnyOf = (IsSame<Type, Rest> || ...);
template <class Type, class... Rest> inline constexpr bool NoneOf = (!IsSame<Type, Rest> && ...);
template <class... Traits> inline constexpr bool Conjunction = (static_cast<bool>(Traits::Value) && ...);
template <class... Traits> inline constexpr bool Disjunction = (static_cast<bool>(Traits::Value) || ...);
template <class Trait> inline constexpr bool Negation = !static_cast<bool>(Trait::Value);

template <class> inline constexpr bool IsConst = false;
template <class Type> inline constexpr bool IsConst<const Type> = true;
template <class Type> concept ConstType = IsConst<Type>;

template <class> inline constexpr bool IsVolatile = false;
template <class Type> inline constexpr bool IsVolatile<volatile Type> = true;
template <class Type> concept VolatileType = IsVolatile<Type>;

template <class> inline constexpr bool IsConstVolatile = false;
template <class Type> inline constexpr bool IsConstVolatile<const volatile Type> = true;

template <class Type> inline constexpr bool IsVoid = IsSame<RemoveQuals<Type>, void>;
template <class Type> concept Void = IsVoid<Type>;

template <class Type> inline constexpr bool IsNullPointer = IsSame<RemoveQuals<Type>, decltype(nullptr)>;
template <class Type> concept NullPointerType = IsNullPointer<Type>;

template <class> inline constexpr bool IsLReference = false;
template <class Type> inline constexpr bool IsLReference<Type&> = true;
template <class Type> concept LvalReference = IsLReference<Type>;

template <class> inline constexpr bool IsRReference = false;
template <class Type> inline constexpr bool IsRReference<Type&&> = true;
template <class Type> concept RvalReference = IsRReference<Type>;

template <class Type> inline constexpr bool IsReference = IsLReference<Type> || IsRReference<Type>;
template <class Type> concept Reference = IsReference<Type>;

template <class Type> inline constexpr bool IsFunction = !IsConst<const Type> && !IsReference<Type>;
template <class Type> concept FunctionType = IsFunction<Type>;

namespace TypeTraits
{
	template <class Type> inline constexpr bool IsPointerUnqual = false;
	template <class Type> inline constexpr bool IsPointerUnqual<Type*> = true;

	template <class Type> struct MemberPtrInfo { static inline constexpr bool IsMemberPtr = false; static inline constexpr bool IsMemberFunc = false; };
	template <class Member, class Owner> struct MemberPtrInfo<Member Owner::*>
	{
		static inline constexpr bool IsMemberPtr = true;
		static inline constexpr bool IsMemberFunc = IsFunction<Member>;
	};
}

template <class Type> inline constexpr bool IsPointer = TypeTraits::IsPointerUnqual<RemoveQuals<Type>>;
template <class Type> concept Pointer = IsPointer<Type>;
template <class Type> concept NonPointer = !IsPointer<Type>;

template <class Type> inline constexpr bool IsSinglePointer = IsPointer<Type> && !IsPointer<RemovePointer<Type>>;
template <class Type> concept SinglePointer = IsSinglePointer<Type>;

template <class Type> inline constexpr bool IsFunctionPtr = IsPointer<Type> && IsFunction<RemovePointer<Type>>;
template <class Type> concept FunctionPtr = IsFunctionPtr<Type>;

template <class Type> inline constexpr bool IsMemberPointer = TypeTraits::MemberPtrInfo<RemoveQuals<Type>>::IsMemberPtr;
template <class Type> concept MemberPointer = IsMemberPointer<Type>;

template <class Type> inline constexpr bool IsMemberFunctionPtr = TypeTraits::MemberPtrInfo<RemoveQuals<Type>>::IsMemberFunc;
template <class Type> concept MemberFunctionPtr = IsMemberFunctionPtr<Type>;

template <class Type> inline constexpr bool IsMemberObjectPtr = IsMemberPointer<Type> && !IsMemberFunctionPtr<Type>;
template <class Type> concept MemberObjectPtr = IsMemberObjectPtr<Type>;

template <class> inline constexpr bool IsBoundedArray = false;
template <class Type, unsigned long long N> inline constexpr bool IsBoundedArray<Type[N]> = true;
template <class Type> concept BoundedArray = IsBoundedArray<Type>;

template <class> inline constexpr bool IsUnboundedArray = false;
template <class Type> inline constexpr bool IsUnboundedArray<Type[]> = true;
template <class Type> concept UnboundedArray = IsUnboundedArray<Type>;

template <class Type> inline constexpr bool IsArray = IsBoundedArray<Type> || IsUnboundedArray<Type>;
template <class Type> concept ArrayType = IsArray<Type>;

template <class Type> inline constexpr bool IsSingleArray = IsArray<Type> && !IsArray<RemoveArray<Type>>;
template <class Type> concept SingleArray = IsSingleArray<Type>;

template <class Type> inline constexpr bool IsCharacter = AnyOf<RemoveQuals<Type>, char, wchar_t, char8_t, char16_t, char32_t>;
template <class Type> concept Character = IsCharacter<Type>;

template <class Type> inline constexpr bool IsBoolean = IsSame<RemoveQuals<Type>, bool>;
template <class Type> concept Boolean = IsBoolean<Type>;

template <class Type> inline constexpr bool IsSigned = AnyOf<RemoveQuals<Type>, signed char, short, int, long, long long>;
template <class Type> concept Signed = IsSigned<Type>;

template <class Type> inline constexpr bool IsUnsigned = AnyOf<RemoveQuals<Type>, unsigned char, unsigned short, unsigned int, unsigned long, unsigned long long>;
template <class Type> concept Unsigned = IsUnsigned<Type>;

template <class Type> inline constexpr bool IsInteger = IsSigned<Type> || IsUnsigned<Type>;
template <class Type> concept Integer = IsInteger<Type>;

template <class Type> inline constexpr bool IsIntegral = IsInteger<Type> || IsCharacter<Type> || IsBoolean<Type>;
template <class Type> concept Integral = IsIntegral<Type>;

template <class Type> inline constexpr bool IsFloatingPoint = AnyOf<RemoveQuals<Type>, float, double, long double>;
template <class Type> concept FloatingPoint = IsFloatingPoint<Type>;

template <class Type> inline constexpr bool IsNumber = IsInteger<Type> || IsFloatingPoint<Type>;
template <class Type> concept Number = IsNumber<Type>;

template <class Type> inline constexpr bool IsArithmetic = IsIntegral<Type> || IsFloatingPoint<Type>;
template <class Type> concept Arithmetic = IsArithmetic<Type>;

template <class Type> inline constexpr bool IsFundamental = IsArithmetic<Type> || IsVoid<Type> || IsNullPointer<Type>;
template <class Type> concept Fundamental = IsFundamental<Type>;

template <class Type> inline constexpr bool IsCompound = !IsFundamental<Type>;
template <class Type> concept Compound = IsCompound<Type>;

template <class Type> inline constexpr bool IsEnum = __is_enum(Type);
template <class Type> concept Enum = IsEnum<Type>;

template <class Type> inline constexpr bool IsClass = __is_class(Type);
template <class Type> concept Class = IsClass<Type>;

template <class Type> inline constexpr bool IsUnion = __is_union(Type);
template <class Type> concept Union = IsUnion<Type>;

template <class Type> inline constexpr bool IsNonPrimitive = IsClass<Type> || IsUnion<Type>;
template <class Type> concept NonPrimitive = IsNonPrimitive<Type>;

template <class Type> inline constexpr bool IsScalar = IsArithmetic<Type> || IsEnum<Type> || IsPointer<Type> || IsMemberPointer<Type> || IsNullPointer<Type>;
template <class Type> concept Scalar = IsScalar<Type>;

template <class Type> inline constexpr bool IsObject = IsScalar<Type> || IsArray<Type> || IsUnion<Type> || IsClass<Type>;
template <class Type> concept Object = IsObject<Type>;

template <class Type> inline constexpr bool IsStringLiteral = AnyOf<BaseType<Type>, char, wchar_t, char8_t, char16_t, char32_t> && (IsSinglePointer<Type> || IsSingleArray<Type>);
template <class Type> concept StringLiteral = IsStringLiteral<Type>;

template <class Type> inline constexpr bool IsNonStringPointer = IsPointer<Type> && !IsStringLiteral<Type>;
template <class Type> concept NonStringPointer = IsNonStringPointer<Type>;

namespace TypeTraits
{
	template <class Type> struct UnderlyingTypeImpl {};
	template <class Type> requires IsEnum<Type>
	struct UnderlyingTypeImpl<Type> { using TypeResult = __underlying_type(Type); };

	template <class Type> struct ScopedEnumImpl { static inline constexpr bool Value = false; };
	template <class Type> requires IsEnum<Type>
	struct ScopedEnumImpl<Type>
	{
		static inline constexpr bool Value = !__is_convertible_to(Type, __underlying_type(Type));
	};
}

template <class Type> using UnderlyingType = typename TypeTraits::UnderlyingTypeImpl<Type>::TypeResult;

template <class Type> inline constexpr bool IsScopedEnum = TypeTraits::ScopedEnumImpl<Type>::Value;
template <class Type> concept ScopedEnum = IsScopedEnum<Type>;

template <class Type> inline constexpr bool IsUnscopedEnum = IsEnum<Type> && !IsScopedEnum<Type>;
template <class Type> concept UnscopedEnum = IsUnscopedEnum<Type>;

template <Enum Type>
NH_NODISCARD constexpr UnderlyingType<Type> ToUnderlying(Type value) noexcept
{
	return static_cast<UnderlyingType<Type>>(value);
}

namespace TypeTraits
{
	template <class Type>
	struct DecayImpl
	{
	private:
		using U = RemoveReference<Type>;
	public:
		using TypeResult = Conditional<
			IsArray<U>,
			AddPointer<RemoveArray<U>>,
			Conditional<IsFunction<U>, AddPointer<U>, RemoveQuals<U>>
		>;
	};

	template <unsigned long long Size> struct SignedBySize {};
	template <> struct SignedBySize<1> { using TypeResult = signed char; };
	template <> struct SignedBySize<2> { using TypeResult = short; };
	template <> struct SignedBySize<4> { using TypeResult = int; };
	template <> struct SignedBySize<8> { using TypeResult = long long; };

	template <unsigned long long Size> struct UnsignedBySize {};
	template <> struct UnsignedBySize<1> { using TypeResult = unsigned char; };
	template <> struct UnsignedBySize<2> { using TypeResult = unsigned short; };
	template <> struct UnsignedBySize<4> { using TypeResult = unsigned int; };
	template <> struct UnsignedBySize<8> { using TypeResult = unsigned long long; };

	template <class Type>
	struct MakeSignedUnqual { using TypeResult = typename SignedBySize<sizeof(Type)>::TypeResult; };
	template <> struct MakeSignedUnqual<signed char> { using TypeResult = signed char; };
	template <> struct MakeSignedUnqual<unsigned char> { using TypeResult = signed char; };
	template <> struct MakeSignedUnqual<short> { using TypeResult = short; };
	template <> struct MakeSignedUnqual<unsigned short> { using TypeResult = short; };
	template <> struct MakeSignedUnqual<int> { using TypeResult = int; };
	template <> struct MakeSignedUnqual<unsigned int> { using TypeResult = int; };
	template <> struct MakeSignedUnqual<long> { using TypeResult = long; };
	template <> struct MakeSignedUnqual<unsigned long> { using TypeResult = long; };
	template <> struct MakeSignedUnqual<long long> { using TypeResult = long long; };
	template <> struct MakeSignedUnqual<unsigned long long> { using TypeResult = long long; };

	template <class Type>
	struct MakeUnsignedUnqual { using TypeResult = typename UnsignedBySize<sizeof(Type)>::TypeResult; };
	template <> struct MakeUnsignedUnqual<signed char> { using TypeResult = unsigned char; };
	template <> struct MakeUnsignedUnqual<unsigned char> { using TypeResult = unsigned char; };
	template <> struct MakeUnsignedUnqual<short> { using TypeResult = unsigned short; };
	template <> struct MakeUnsignedUnqual<unsigned short> { using TypeResult = unsigned short; };
	template <> struct MakeUnsignedUnqual<int> { using TypeResult = unsigned int; };
	template <> struct MakeUnsignedUnqual<unsigned int> { using TypeResult = unsigned int; };
	template <> struct MakeUnsignedUnqual<long> { using TypeResult = unsigned long; };
	template <> struct MakeUnsignedUnqual<unsigned long> { using TypeResult = unsigned long; };
	template <> struct MakeUnsignedUnqual<long long> { using TypeResult = unsigned long long; };
	template <> struct MakeUnsignedUnqual<unsigned long long> { using TypeResult = unsigned long long; };
}

template <class Type> using Decayed = typename TypeTraits::DecayImpl<Type>::TypeResult;

template <class Type>
	requires ((IsIntegral<Type> && !IsBoolean<Type>) || IsEnum<Type>)
using SignedOf = CopyQuals<Type, typename TypeTraits::MakeSignedUnqual<RemoveQuals<Type>>::TypeResult>;

template <class Type>
	requires ((IsIntegral<Type> && !IsBoolean<Type>) || IsEnum<Type>)
using UnsignedOf = CopyQuals<Type, typename TypeTraits::MakeUnsignedUnqual<RemoveQuals<Type>>::TypeResult>;

template <class Type> inline constexpr bool IsEmpty = __is_empty(Type);
template <class Type> concept Empty = IsEmpty<Type>;

template <class Type> inline constexpr bool IsPolymorphic = __is_polymorphic(Type);
template <class Type> concept Polymorphic = IsPolymorphic<Type>;

template <class Type> inline constexpr bool IsAbstract = __is_abstract(Type);
template <class Type> concept Abstract = IsAbstract<Type>;

template <class Type> inline constexpr bool IsFinal = __is_final(Type);
template <class Type> concept Final = IsFinal<Type>;

template <class Type> inline constexpr bool IsAggregate = __is_aggregate(Type);
template <class Type> concept Aggregate = IsAggregate<Type>;

template <class Type> inline constexpr bool IsStandardLayout = __is_standard_layout(Type);
template <class Type> concept StandardLayout = IsStandardLayout<Type>;

template <class Type> inline constexpr bool IsTrivial = __is_trivial(Type);
template <class Type> concept Trivial = IsTrivial<Type>;

template <class Type> inline constexpr bool IsTriviallyCopyable = __is_trivially_copyable(Type);
template <class Type> concept TriviallyCopyable = IsTriviallyCopyable<Type>;

template <class Type> inline constexpr bool HasVirtualDestructor = __has_virtual_destructor(Type);

template <class Base, class Derived> inline constexpr bool IsBaseOf = __is_base_of(Base, Derived);

template <class Derived, class Base>
inline constexpr bool InheritsFrom = __is_base_of(Base, Derived) && __is_convertible_to(const volatile Derived*, const volatile Base*);
template <class Derived, class Base> concept DerivedFrom = InheritsFrom<Derived, Base>;

template <class From, class To> inline constexpr bool IsConvertibleTo = __is_convertible_to(From, To);
template <class From, class To> inline constexpr bool ConvertibleTo = IsConvertibleTo<From, To>;
template <class From, class To> concept Convertible = IsConvertibleTo<From, To>;

#if defined(_MSC_VER) && _MSC_VER >= 1930
template <class T, class U> inline constexpr bool IsLayoutCompatible = __is_layout_compatible(T, U);
template <class Base, class Derived> inline constexpr bool IsPointerInterconvertibleBaseOf = __is_pointer_interconvertible_base_of(Base, Derived);
#endif

template <class Type, template <class...> class Template> inline constexpr bool IsSpecializationOf = false;
template <template <class...> class Template, class... Args> inline constexpr bool IsSpecializationOf<Template<Args...>, Template> = true;

template <class Type, class... Args> inline constexpr bool IsConstructible = __is_constructible(Type, Args...);
template <class Type, class... Args> concept Constructible = IsConstructible<Type, Args...>;

template <class Type> inline constexpr bool IsDefaultConstructible = __is_constructible(Type);
template <class Type> concept DefaultConstructible = IsDefaultConstructible<Type>;

template <class Type> inline constexpr bool IsCopyConstructible = __is_constructible(Type, AddLvalReference<const Type>);
template <class Type> concept CopyConstructible = IsCopyConstructible<Type>;

template <class Type> inline constexpr bool IsMoveConstructible = __is_constructible(Type, AddRvalReference<Type>);
template <class Type> concept MoveConstructible = IsMoveConstructible<Type>;

template <class To, class From> inline constexpr bool IsAssignable = __is_assignable(To, From);
template <class To, class From> concept AssignableFrom = IsAssignable<To, From>;

template <class Type> inline constexpr bool IsCopyAssignable = __is_assignable(AddLvalReference<Type>, AddLvalReference<const Type>);
template <class Type> concept CopyAssignable = IsCopyAssignable<Type>;

template <class Type> inline constexpr bool IsMoveAssignable = __is_assignable(AddLvalReference<Type>, AddRvalReference<Type>);
template <class Type> concept MoveAssignable = IsMoveAssignable<Type>;

template <class Type> inline constexpr bool IsDestructible = __is_destructible(Type);
template <class Type> concept Destructible = IsDestructible<Type>;

template <class Type, class... Args> inline constexpr bool IsTriviallyConstructible = __is_trivially_constructible(Type, Args...);
template <class Type> inline constexpr bool IsTriviallyDefaultConstructible = __is_trivially_constructible(Type);
template <class Type> concept TriviallyDefaultConstructible = IsTriviallyDefaultConstructible<Type>;

template <class Type> inline constexpr bool IsTriviallyCopyConstructible = __is_trivially_constructible(Type, AddLvalReference<const Type>);
template <class Type> inline constexpr bool IsTriviallyMoveConstructible = __is_trivially_constructible(Type, AddRvalReference<Type>);

template <class To, class From> inline constexpr bool IsTriviallyAssignable = __is_trivially_assignable(To, From);
template <class Type> inline constexpr bool IsTriviallyCopyAssignable = __is_trivially_assignable(AddLvalReference<Type>, AddLvalReference<const Type>);
template <class Type> inline constexpr bool IsTriviallyMoveAssignable = __is_trivially_assignable(AddLvalReference<Type>, AddRvalReference<Type>);

template <class Type> inline constexpr bool IsTriviallyDestructible = __is_trivially_destructible(Type);
template <class Type> concept TriviallyDestructible = IsTriviallyDestructible<Type>;

template <class Type, class... Args> inline constexpr bool IsNothrowConstructible = __is_nothrow_constructible(Type, Args...);
template <class Type> inline constexpr bool IsNothrowDefaultConstructible = __is_nothrow_constructible(Type);
template <class Type> inline constexpr bool IsNothrowCopyConstructible = __is_nothrow_constructible(Type, AddLvalReference<const Type>);
template <class Type> inline constexpr bool IsNothrowMoveConstructible = __is_nothrow_constructible(Type, AddRvalReference<Type>);
template <class Type> concept NothrowMoveConstructible = IsNothrowMoveConstructible<Type>;

template <class To, class From> inline constexpr bool IsNothrowAssignable = __is_nothrow_assignable(To, From);
template <class Type> inline constexpr bool IsNothrowCopyAssignable = __is_nothrow_assignable(AddLvalReference<Type>, AddLvalReference<const Type>);
template <class Type> inline constexpr bool IsNothrowMoveAssignable = __is_nothrow_assignable(AddLvalReference<Type>, AddRvalReference<Type>);

template <class Type> inline constexpr bool IsNothrowDestructible = __is_nothrow_destructible(Type);

template <class Type> inline constexpr bool IsCopyable = IsCopyConstructible<Type> || IsCopyAssignable<Type>;
template <class Type> concept Copyable = IsCopyable<Type>;

template <class Type> inline constexpr bool IsMoveable = IsMoveConstructible<Type> || IsMoveAssignable<Type>;
template <class Type> concept Moveable = IsMoveable<Type>;

template <class Type> inline constexpr bool IsCopyOrMoveable = IsCopyable<Type> || IsMoveable<Type>;
template <class Type> concept CopyOrMoveable = IsCopyOrMoveable<Type>;

/// <summary>
/// Forwards arg as movable
/// </summary>
template <class Type>
NH_NODISCARD constexpr RemoveReference<Type>&& Move(Type&& arg) noexcept
{
	return static_cast<RemoveReference<Type>&&>(arg);
}

/// <summary>
/// Forwards an lValue with preserved value category
/// </summary>
template <class Type>
NH_NODISCARD constexpr Type&& Forward(RemoveReference<Type>& arg) noexcept
{
	return static_cast<Type&&>(arg);
}

/// <summary>
/// Forwards an rValue with preserved value category
/// </summary>
template <class Type>
NH_NODISCARD constexpr Type&& Forward(RemoveReference<Type>&& arg) noexcept
{
	static_assert(!IsLReference<Type>, "Bad Forward Call");
	return static_cast<Type&&>(arg);
}

/// <summary>
/// C++23 forward_like: forwards value with the cv-qualifiers and value category of Owner
/// </summary>
template <class Owner, class Type>
NH_NODISCARD constexpr auto&& ForwardLike(Type&& value) noexcept
{
	constexpr bool isConstOwner = IsConst<RemoveReference<Owner>>;
	if constexpr (IsLReference<Owner&&>)
	{
		if constexpr (isConstOwner) { return static_cast<const RemoveReference<Type>&>(value); }
		else { return static_cast<RemoveReference<Type>&>(value); }
	}
	else
	{
		if constexpr (isConstOwner) { return static_cast<const RemoveReference<Type>&&>(value); }
		else { return static_cast<RemoveReference<Type>&&>(value); }
	}
}

template <class Type>
AddRvalReference<Type> DeclValue() noexcept
{
	static_assert(False<Type>, "DeclValue not allowed in an evaluated context");
}

/// <summary>
/// Bit casts from one type to another; From and To must have the same size
/// </summary>
template <class To, class From>
	requires (sizeof(From) == sizeof(To) && IsTriviallyCopyable<To> && IsTriviallyCopyable<From>)
NH_NODISCARD NH_INLINE constexpr To TypePun(const From& value) noexcept
{
	return __builtin_bit_cast(To, value);
}

template <class Type>
constexpr void Swap(Type& a, Type& b) noexcept(IsNothrowMoveConstructible<Type> && IsNothrowMoveAssignable<Type>)
{
	Type tmp = Move(a);
	a = Move(b);
	b = Move(tmp);
}

template <class Type, class NewValue = Type>
constexpr Type Exchange(Type& target, NewValue&& newValue) noexcept(IsNothrowMoveConstructible<Type> && IsNothrowAssignable<Type&, NewValue>)
{
	Type oldValue = Move(target);
	target = Forward<NewValue>(newValue);
	return oldValue;
}

namespace TypeTraits
{
	template <class... Types>
	struct CommonTypeImpl {};

	template <class Type>
	struct CommonTypeImpl<Type> : CommonTypeImpl<Type, Type> {};

	template <class T1, class T2>
	struct CommonTypeTwoImpl {};

	template <class T1, class T2>
		requires requires { false ? DeclValue<T1>() : DeclValue<T2>(); }
	struct CommonTypeTwoImpl<T1, T2>
	{
		using TypeResult = Decayed<decltype(false ? DeclValue<T1>() : DeclValue<T2>())>;
	};

	template <class T1, class T2>
		requires (!requires { false ? DeclValue<T1>() : DeclValue<T2>(); }) &&
		requires { false ? DeclValue<const RemoveReference<T1>&>() : DeclValue<const RemoveReference<T2>&>(); }
	struct CommonTypeTwoImpl<T1, T2>
	{
		using TypeResult = Decayed<decltype(false ? DeclValue<const RemoveReference<T1>&>() : DeclValue<const RemoveReference<T2>&>())>;
	};

	template <class T1, class T2>
	struct CommonTypeImpl<T1, T2>
		: Conditional<
			IsSame<T1, Decayed<T1>> && IsSame<T2, Decayed<T2>>,
			CommonTypeTwoImpl<T1, T2>,
			CommonTypeImpl<Decayed<T1>, Decayed<T2>>
		>
	{};

	template <class T1, class T2, class... Rest>
		requires requires { typename CommonTypeImpl<T1, T2>::TypeResult; }
	struct CommonTypeImpl<T1, T2, Rest...>
		: CommonTypeImpl<typename CommonTypeImpl<T1, T2>::TypeResult, Rest...>
	{};
}

template <class... Types>
using CommonType = typename TypeTraits::CommonTypeImpl<Types...>::TypeResult;

namespace TypeTraits
{
	template <class Member, class Owner, class First, class... Rest>
		requires (IsSame<Owner, Decayed<First>> || InheritsFrom<Decayed<First>, Owner>) &&
		requires { (DeclValue<First>().*DeclValue<Member Owner::*>())(DeclValue<Rest>()...); }
	constexpr decltype(auto) InvokeMemberFunc(Member Owner::* fn, First&& first, Rest&&... rest)
		noexcept(noexcept((Forward<First>(first).*fn)(Forward<Rest>(rest)...)))
	{
		return (Forward<First>(first).*fn)(Forward<Rest>(rest)...);
	}

	template <class Member, class Owner, class First, class... Rest>
		requires (!(IsSame<Owner, Decayed<First>> || InheritsFrom<Decayed<First>, Owner>)) &&
		requires { ((*DeclValue<First>()).*DeclValue<Member Owner::*>())(DeclValue<Rest>()...); }
	constexpr decltype(auto) InvokeMemberFunc(Member Owner::* fn, First&& first, Rest&&... rest)
		noexcept(noexcept(((*Forward<First>(first)).*fn)(Forward<Rest>(rest)...)))
	{
		return ((*Forward<First>(first)).*fn)(Forward<Rest>(rest)...);
	}

	template <class Member, class Owner, class First>
		requires (IsSame<Owner, Decayed<First>> || InheritsFrom<Decayed<First>, Owner>) &&
		requires { DeclValue<First>().*DeclValue<Member Owner::*>(); }
	constexpr decltype(auto) InvokeMemberObj(Member Owner::* ptr, First&& first) noexcept
	{
		return Forward<First>(first).*ptr;
	}

	template <class Member, class Owner, class First>
		requires (!(IsSame<Owner, Decayed<First>> || InheritsFrom<Decayed<First>, Owner>)) &&
		requires { (*DeclValue<First>()).*DeclValue<Member Owner::*>(); }
	constexpr decltype(auto) InvokeMemberObj(Member Owner::* ptr, First&& first)
		noexcept(noexcept((*Forward<First>(first)).*ptr))
	{
		return (*Forward<First>(first)).*ptr;
	}

	template <class Member, class Owner, class First, class... Rest>
		requires IsFunction<Member> &&
		requires { InvokeMemberFunc(DeclValue<Member Owner::*>(), DeclValue<First>(), DeclValue<Rest>()...); }
	constexpr decltype(auto) InvokeDispatch(Member Owner::* fn, First&& first, Rest&&... rest)
		noexcept(noexcept(InvokeMemberFunc(fn, Forward<First>(first), Forward<Rest>(rest)...)))
	{
		return InvokeMemberFunc(fn, Forward<First>(first), Forward<Rest>(rest)...);
	}

	template <class Member, class Owner, class First>
		requires (!IsFunction<Member>) &&
		requires { InvokeMemberObj(DeclValue<Member Owner::*>(), DeclValue<First>()); }
	constexpr decltype(auto) InvokeDispatch(Member Owner::* ptr, First&& first)
		noexcept(noexcept(InvokeMemberObj(ptr, Forward<First>(first))))
	{
		return InvokeMemberObj(ptr, Forward<First>(first));
	}

	template <class Fn, class... Args>
		requires (!IsMemberPointer<Decayed<Fn>>) && requires { DeclValue<Fn>()(DeclValue<Args>()...); }
	constexpr decltype(auto) InvokeDispatch(Fn&& fn, Args&&... args)
		noexcept(noexcept(Forward<Fn>(fn)(Forward<Args>(args)...)))
	{
		return Forward<Fn>(fn)(Forward<Args>(args)...);
	}

	template <class Fn, class... Args>
	struct InvokeResultImpl {};

	template <class Fn, class... Args>
		requires requires { InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...); }
	struct InvokeResultImpl<Fn, Args...>
	{
		using TypeResult = decltype(InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...));
	};

	template <class Ret, class Fn, class... Args>
	inline constexpr bool IsInvocableRImpl = false;

	template <class Ret, class Fn, class... Args>
		requires requires { typename InvokeResultImpl<Fn, Args...>::TypeResult; }
	inline constexpr bool IsInvocableRImpl<Ret, Fn, Args...> =
		IsVoid<Ret> || IsConvertibleTo<typename InvokeResultImpl<Fn, Args...>::TypeResult, Ret>;

	template <class Fn, class... Args>
	inline constexpr bool IsNothrowInvocableImpl = false;

	template <class Fn, class... Args>
		requires requires { InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...); }
	inline constexpr bool IsNothrowInvocableImpl<Fn, Args...> =
		noexcept(InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...));

	template <class Ret, class Fn, class... Args>
	inline constexpr bool IsNothrowInvocableRImpl = false;

	template <class Ret, class Fn, class... Args>
		requires IsNothrowInvocableImpl<Fn, Args...> && IsInvocableRImpl<Ret, Fn, Args...>
	inline constexpr bool IsNothrowInvocableRImpl<Ret, Fn, Args...> =
		IsVoid<Ret> || IsNothrowConstructible<Ret, typename InvokeResultImpl<Fn, Args...>::TypeResult>;
}

template <class Fn, class... Args>
	requires requires { TypeTraits::InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...); }
constexpr decltype(auto) Invoke(Fn&& fn, Args&&... args)
	noexcept(noexcept(TypeTraits::InvokeDispatch(Forward<Fn>(fn), Forward<Args>(args)...)))
{
	return TypeTraits::InvokeDispatch(Forward<Fn>(fn), Forward<Args>(args)...);
}

template <class Fn, class... Args>
using InvokeResult = typename TypeTraits::InvokeResultImpl<Fn, Args...>::TypeResult;

template <class Fn, class... Args>
inline constexpr bool IsInvocable = requires { TypeTraits::InvokeDispatch(DeclValue<Fn>(), DeclValue<Args>()...); };
template <class Fn, class... Args>
concept Invocable = IsInvocable<Fn, Args...>;

template <class Ret, class Fn, class... Args>
inline constexpr bool IsInvocableR = TypeTraits::IsInvocableRImpl<Ret, Fn, Args...>;
template <class Ret, class Fn, class... Args>
concept InvocableR = IsInvocableR<Ret, Fn, Args...>;

template <class Fn, class... Args>
inline constexpr bool IsNothrowInvocable = TypeTraits::IsNothrowInvocableImpl<Fn, Args...>;

template <class Ret, class Fn, class... Args>
inline constexpr bool IsNothrowInvocableR = TypeTraits::IsNothrowInvocableRImpl<Ret, Fn, Args...>;
