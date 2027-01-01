#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Containers/SparseSet.hpp"
#include "Resources/AssetRegistry.hpp"


enum class FieldType : U8
{
	Bool = 0,
	I32,
	U32,
	F32,
	Vec2,
	Vec3,
	Vec4,
	Color3,
	Color4,
	String,
	AssetTexture,
	AssetAudio,
	AssetPrefab,
	AssetAnimation,
	AssetUILayout,
	Enum
};

struct FieldTypeTraits
{
	const char* name = "Unknown";
	AssetType assetType = AssetType::Unknown;
	U8 componentCount = 1;
	bool isAsset = false;
	bool isInteger = false;
	bool isColor = false;
	bool triggersInspectorRebuild = false;
};

constexpr FieldTypeTraits GetFieldTypeTraits(FieldType type) noexcept
{
	switch (type)
	{
	case FieldType::Bool:           return { "Bool",           AssetType::Unknown,   1, false, false, false, false };
	case FieldType::I32:            return { "I32",            AssetType::Unknown,   1, false, true,  false, false };
	case FieldType::U32:            return { "U32",            AssetType::Unknown,   1, false, true,  false, false };
	case FieldType::F32:            return { "F32",            AssetType::Unknown,   1, false, false, false, false };
	case FieldType::Vec2:           return { "Vec2",           AssetType::Unknown,   2, false, false, false, false };
	case FieldType::Vec3:           return { "Vec3",           AssetType::Unknown,   3, false, false, false, false };
	case FieldType::Vec4:           return { "Vec4",           AssetType::Unknown,   4, false, false, false, false };
	case FieldType::Color3:         return { "Color3",         AssetType::Unknown,   3, false, false, true,  false };
	case FieldType::Color4:         return { "Color4",         AssetType::Unknown,   4, false, false, true,  false };
	case FieldType::String:         return { "String",         AssetType::Unknown,   1, false, false, false, false };
	case FieldType::AssetTexture:   return { "AssetTexture",   AssetType::Texture,   1, true,  false, false, true  };
	case FieldType::AssetAudio:     return { "AssetAudio",     AssetType::Audio,     1, true,  false, false, true  };
	case FieldType::AssetPrefab:    return { "AssetPrefab",    AssetType::Prefab,    1, true,  false, false, true  };
	case FieldType::AssetAnimation: return { "AssetAnimation", AssetType::Animation, 1, true,  false, false, true  };
	case FieldType::AssetUILayout:  return { "AssetUILayout",  AssetType::UILayout,  1, true,  false, false, true  };
	case FieldType::Enum:           return { "Enum",           AssetType::Unknown,   1, false, false, false, true  };
	default:                        return {};
	}
}

struct NH_API FieldDesc
{
	String name;
	String displayName;
	String group;
	FieldType type = FieldType::F32;
	U64 offset = 0;
	U8 byteSize = 4;
	F32 minVal = 0.0f;
	F32 maxVal = 0.0f;
	F32 step = 0.1f;
	Vector<String> enumNames;

	bool HasRange() const { return maxVal > minVal; }
};

struct NH_API ComponentMeta
{
	U64 typeHash = 0;
	String name;
	String displayName;
	String category = "General";
	bool editableInInspector = true;
	bool isProjectScoped = false;

	Vector<FieldDesc> fields;
	Vector<U64> requiredTypeHashes;

	Function<bool(U32)> has;
	Function<void(U32)> addDefault;
	Function<void(U32)> remove;
	Function<void*(U32)> getRaw;
	Function<void(U32, DataWriter&)> serializeEntity;
	Function<void(U32, DataReader&)> deserializeEntity;

	Function<void*()> createDefault;
	Function<void(void*)> destroyInstance;
	Function<void(const void*, DataWriter&)> serializeInstance;
	Function<void(void*, DataReader&)> deserializeInstance;

	const FieldDesc* FindField(StringView fieldName) const
	{
		for (const FieldDesc& f : fields)
		{
			if (f.name == fieldName) { return &f; }
		}
		return nullptr;
	}
};

class NH_API ComponentReflection
{
public:
	static ComponentMeta* RegisterMeta(ComponentMeta&& meta);

	static const ComponentMeta* FindByHash(U64 typeHash);
	static const ComponentMeta* FindByName(StringView name);
	static const Vector<ComponentMeta>& All();

	// Required component dependency enforcement
	static void EnsureRequirements(U32 entityId, U64 typeHash);
	static bool CanRemove(U32 entityId, U64 typeHash, String* outBlockingComponent = nullptr);
	static bool CanRemoveFromList(const Vector<String>& presentComponentNames, StringView targetName, String* outBlockingComponent = nullptr);
	static Vector<const ComponentMeta*> GetMissingRequirements(const Vector<String>& presentComponentNames, U64 typeHash);

	static void UnloadProjectComponents();
	static void Clear();

	static String FieldToText(const void* componentPtr, const FieldDesc& field);
	static bool TextToField(void* componentPtr, const FieldDesc& field, StringView text);
	static bool FieldsEqual(const void* compA, const void* compB, const FieldDesc& field);
	static void CopyField(void* dstComp, const void* srcComp, const FieldDesc& field);

private:
	static Vector<ComponentMeta> metas;
	static Hashmap<U64, U32> hashToIndex;
	static Hashmap<String, U32> nameToIndex;

	STATIC_CLASS(ComponentReflection);
};

namespace ReflectionDetail
{
	template<typename M>
	constexpr FieldType DeduceFieldType()
	{
		if constexpr (IsSame<M, bool>)           { return FieldType::Bool; }
		else if constexpr (IsSame<M, I32>)       { return FieldType::I32; }
		else if constexpr (IsSame<M, U32>)       { return FieldType::U32; }
		else if constexpr (IsSame<M, F32>)       { return FieldType::F32; }
		else if constexpr (IsSame<M, Vector2>) { return FieldType::Vec2; }
		else if constexpr (IsSame<M, Vector3>) { return FieldType::Vec3; }
		else if constexpr (IsSame<M, Vector4>) { return FieldType::Vec4; }
		else if constexpr (IsSame<M, String>)    { return FieldType::String; }
		else                                     { return FieldType::U32; }
	}

	template<typename T, typename M>
	inline U64 MemberByteOffset(M T::* memberPtr)
	{
		alignas(T) U8 dummy[sizeof(T)]{};
		const T* base = reinterpret_cast<const T*>(dummy);
		const M* member = &(base->*memberPtr);
		return static_cast<U64>(reinterpret_cast<const U8*>(member) - reinterpret_cast<const U8*>(base));
	}
}

template<typename T>
class ComponentReflector
{
public:
	explicit ComponentReflector(ComponentMeta* meta) : meta(meta) {}

	template<typename M>
	ComponentReflector& Field(StringView name, StringView displayName, M T::* memberPtr, F32 minVal = 0.0f, F32 maxVal = 0.0f, F32 step = 0.1f)
	{
		return Field(name, displayName, memberPtr, ReflectionDetail::DeduceFieldType<M>(), minVal, maxVal, step);
	}

	ComponentReflector& Group(StringView groupName)
	{
		currentGroup = String(groupName);
		return *this;
	}

	template<typename M>
	ComponentReflector& Field(StringView name, StringView displayName, M T::* memberPtr, FieldType explicitType, F32 minVal = 0.0f, F32 maxVal = 0.0f, F32 step = 0.1f)
	{
		if (meta)
		{
			FieldDesc desc{};
			desc.name = String(name);
			desc.displayName = String(displayName);
			desc.group = currentGroup;
			desc.type = explicitType;
			desc.offset = ReflectionDetail::MemberByteOffset(memberPtr);
			desc.byteSize = static_cast<U8>(sizeof(M));
			desc.minVal = minVal;
			desc.maxVal = maxVal;
			desc.step = step;
			meta->fields.Push(Move(desc));
		}
		return *this;
	}

	template<typename M>
	ComponentReflector& EnumField(StringView name, StringView displayName, M T::* memberPtr, std::initializer_list<const char*> labels)
	{
		if (meta)
		{
			FieldDesc desc{};
			desc.name = String(name);
			desc.displayName = String(displayName);
			desc.group = currentGroup;
			desc.type = FieldType::Enum;
			desc.offset = ReflectionDetail::MemberByteOffset(memberPtr);
			desc.byteSize = static_cast<U8>(sizeof(M));
			for (const char* lbl : labels)
			{
				desc.enumNames.Push(String(lbl ? lbl : ""));
			}
			meta->fields.Push(Move(desc));
		}
		return *this;
	}

	template<typename Req>
	ComponentReflector& Require()
	{
		if (meta)
		{
			const U64 reqHash = GetComponentHash<Req>();
			if (reqHash != meta->typeHash && meta->requiredTypeHashes.Find(reqHash) == U64_MAX)
			{
				meta->requiredTypeHashes.Push(reqHash);
			}
		}
		return *this;
	}

	ComponentReflector& Editable(bool editable)
	{
		if (meta) { meta->editableInInspector = editable; }
		return *this;
	}

private:
	ComponentMeta* meta = nullptr;
	String currentGroup;
};

