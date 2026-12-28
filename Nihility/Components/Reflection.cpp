#include "Reflection.hpp"

#include "Core/Logger.hpp"
#include "Resources/AssetRegistry.hpp"

#include <cstdio>
#include <cstdlib>
#include <cmath>

Vector<ComponentMeta> ComponentReflection::metas;
Hashmap<U64, U32> ComponentReflection::hashToIndex;
Hashmap<String, U32> ComponentReflection::nameToIndex;

namespace
{
	String FormatCleanFloat(F32 v)
	{
		if (std::abs(v) < 1e-6f) { v = 0.0f; }
		char buf[64]{};
		std::snprintf(buf, sizeof(buf), "%.4g", (double)v);
		return String(buf);
	}

	bool ParseFloatToken(StringView tok, F32& outVal)
	{
		StringView trimmed = tok.Trim();
		if (trimmed.Empty()) { return false; }
		String tmp(trimmed);
		char* endPtr = nullptr;
		F32 val = std::strtof(tmp.CStr(), &endPtr);
		if (endPtr == tmp.CStr()) { return false; }
		outVal = val;
		return true;
	}

	bool ParseFloatTuple(StringView text, F32* outVals, U32 expectedCount)
	{
		U64 cursor = 0;
		for (U32 i = 0; i < expectedCount; ++i)
		{
			if (cursor > text.Size()) { return false; }
			U64 comma = text.Find(',', cursor);
			StringView tok = (comma == StringView::Npos)
				? text.SubString(cursor)
				: text.SubString(cursor, comma - cursor);
			if (!ParseFloatToken(tok, outVals[i])) { return false; }
			cursor = (comma == StringView::Npos) ? text.Size() + 1 : comma + 1;
		}
		return true;
	}

	String FormatAssetId(AssetId id)
	{
		if (id == InvalidAssetId) { return String(); }
		String key = AssetRegistry::GetAssetKey(id);
		if (!key.Empty()) { return key; }
		char buf[32]{};
		std::snprintf(buf, sizeof(buf), "0x%08X", id);
		return String(buf);
	}

	AssetId ParseAssetId(StringView text)
	{
		StringView t = text.Trim();
		if (t.Empty() || t == "none" || t == "None" || t == "0") { return InvalidAssetId; }
		if (t.StartsWith("0x") || t.StartsWith("0X"))
		{
			String tmp(t.SubString(2));
			return static_cast<AssetId>(std::strtoul(tmp.CStr(), nullptr, 16));
		}
		if (t.StartsWith("assets://"))
		{
			t = t.SubString(9);
		}
		return HashAssetKey(t);
	}

	String EscapeString(StringView s)
	{
		String out;
		out.Reserve(s.Size());
		for (U64 i = 0; i < s.Size(); ++i)
		{
			char c = s[i];
			if (c == '\\') { out.Append("\\\\"); }
			else if (c == '\n') { out.Append("\\n"); }
			else if (c == '\r') { out.Append("\\r"); }
			else { out.Push(c); }
		}
		return out;
	}

	String UnescapeString(StringView s)
	{
		String out;
		out.Reserve(s.Size());
		for (U64 i = 0; i < s.Size(); ++i)
		{
			if (s[i] == '\\' && i + 1 < s.Size())
			{
				char next = s[i + 1];
				if (next == 'n') { out.Push('\n'); ++i; continue; }
				if (next == 'r') { out.Push('\r'); ++i; continue; }
				if (next == '\\') { out.Push('\\'); ++i; continue; }
			}
			out.Push(s[i]);
		}
		return out;
	}
	U32 ReadEnumValue(const U8* ptr, U8 byteSize)
	{
		if (byteSize == 1) { return *ptr; }
		if (byteSize == 2) { return *reinterpret_cast<const U16*>(ptr); }
		return *reinterpret_cast<const U32*>(ptr);
	}

	void WriteEnumValue(U8* ptr, U8 byteSize, U32 value)
	{
		if (byteSize == 1) { *ptr = static_cast<U8>(value); }
		else if (byteSize == 2) { *reinterpret_cast<U16*>(ptr) = static_cast<U16>(value); }
		else { *reinterpret_cast<U32*>(ptr) = value; }
	}
}

ComponentMeta* ComponentReflection::RegisterMeta(ComponentMeta&& meta)
{
	if (U32* existingIdx = hashToIndex.Get(meta.typeHash))
	{
		String oldName = metas[*existingIdx].name;
		if (oldName != meta.name)
		{
			nameToIndex.Remove(oldName);
			nameToIndex[meta.name] = *existingIdx;
		}
		metas[*existingIdx] = Move(meta);
		return &metas[*existingIdx];
	}

	U32 idx = static_cast<U32>(metas.Size());
	hashToIndex[meta.typeHash] = idx;
	nameToIndex[meta.name] = idx;
	metas.Push(Move(meta));
	return &metas[idx];
}

const ComponentMeta* ComponentReflection::FindByHash(U64 typeHash)
{
	if (const U32* idx = hashToIndex.Get(typeHash))
	{
		return &metas[*idx];
	}
	return nullptr;
}

const ComponentMeta* ComponentReflection::FindByName(StringView name)
{
	String key(name);
	if (const U32* idx = nameToIndex.Get(key))
	{
		return &metas[*idx];
	}
	return nullptr;
}

const Vector<ComponentMeta>& ComponentReflection::All()
{
	return metas;
}

void ComponentReflection::UnloadProjectComponents()
{
	Vector<ComponentMeta> kept;
	kept.Reserve(metas.Size());
	for (ComponentMeta& m : metas)
	{
		if (!m.isProjectScoped)
		{
			kept.Push(Move(m));
		}
	}

	metas = Move(kept);
	hashToIndex.Clear();
	nameToIndex.Clear();
	for (U32 i = 0; i < static_cast<U32>(metas.Size()); ++i)
	{
		hashToIndex[metas[i].typeHash] = i;
		nameToIndex[metas[i].name] = i;
	}
}

void ComponentReflection::Clear()
{
	metas.Clear();
	hashToIndex.Clear();
	nameToIndex.Clear();
}

void ComponentReflection::EnsureRequirements(U32 entityId, U64 typeHash)
{
	const ComponentMeta* meta = FindByHash(typeHash);
	if (!meta || meta->requiredTypeHashes.Empty()) { return; }

	// Iterative queue with visited set to handle transitive chains safely without cycles
	Vector<U64> queue;
	Vector<U64> visited;
	visited.Push(typeHash);
	for (U64 reqHash : meta->requiredTypeHashes)
	{
		queue.Push(reqHash);
	}

	U64 cursor = 0;
	while (cursor < queue.Size())
	{
		const U64 reqHash = queue[cursor++];
		if (visited.Find(reqHash) != U64_MAX) { continue; }
		visited.Push(reqHash);

		const ComponentMeta* reqMeta = FindByHash(reqHash);
		if (!reqMeta) { continue; }

		if (reqMeta->has && !reqMeta->has(entityId) && reqMeta->addDefault)
		{
			reqMeta->addDefault(entityId);
		}
		for (U64 nestedReq : reqMeta->requiredTypeHashes)
		{
			if (visited.Find(nestedReq) == U64_MAX)
			{
				queue.Push(nestedReq);
			}
		}
	}
}

bool ComponentReflection::CanRemove(U32 entityId, U64 typeHash, String* outBlockingComponent)
{
	for (const ComponentMeta& other : metas)
	{
		if (other.typeHash == typeHash || other.requiredTypeHashes.Empty()) { continue; }
		if (other.requiredTypeHashes.Find(typeHash) == U64_MAX) { continue; }
		if (other.has && other.has(entityId))
		{
			if (outBlockingComponent)
			{
				*outBlockingComponent = other.displayName.Empty() ? other.name : other.displayName;
			}
			return false;
		}
	}
	return true;
}

bool ComponentReflection::CanRemoveFromList(const Vector<String>& presentComponentNames, StringView targetName, String* outBlockingComponent)
{
	const ComponentMeta* targetMeta = FindByName(targetName);
	if (!targetMeta) { return true; }

	for (const String& presentName : presentComponentNames)
	{
		if (presentName == targetName) { continue; }
		const ComponentMeta* other = FindByName(presentName.View());
		if (!other || other->requiredTypeHashes.Empty()) { continue; }
		if (other->requiredTypeHashes.Find(targetMeta->typeHash) != U64_MAX)
		{
			if (outBlockingComponent)
			{
				*outBlockingComponent = other->displayName.Empty() ? other->name : other->displayName;
			}
			return false;
		}
	}
	return true;
}

Vector<const ComponentMeta*> ComponentReflection::GetMissingRequirements(const Vector<String>& presentComponentNames, U64 typeHash)
{
	Vector<const ComponentMeta*> missing;
	const ComponentMeta* meta = FindByHash(typeHash);
	if (!meta || meta->requiredTypeHashes.Empty()) { return missing; }

	Vector<U64> queue;
	Vector<U64> visited;
	visited.Push(typeHash);
	for (U64 reqHash : meta->requiredTypeHashes) { queue.Push(reqHash); }

	U64 cursor = 0;
	while (cursor < queue.Size())
	{
		const U64 reqHash = queue[cursor++];
		if (visited.Find(reqHash) != U64_MAX) { continue; }
		visited.Push(reqHash);

		const ComponentMeta* reqMeta = FindByHash(reqHash);
		if (!reqMeta) { continue; }

		bool alreadyPresent = false;
		for (const String& name : presentComponentNames)
		{
			if (name == reqMeta->name) { alreadyPresent = true; break; }
		}
		if (!alreadyPresent)
		{
			missing.Push(reqMeta);
		}
		for (U64 nestedReq : reqMeta->requiredTypeHashes)
		{
			if (visited.Find(nestedReq) == U64_MAX) { queue.Push(nestedReq); }
		}
	}
	return missing;
}

String ComponentReflection::FieldToText(const void* componentPtr, const FieldDesc& field)
{
	if (!componentPtr) { return {}; }
	const U8* ptr = static_cast<const U8*>(componentPtr) + field.offset;

	switch (field.type)
	{
	case FieldType::Bool:
		return (*reinterpret_cast<const bool*>(ptr)) ? "true" : "false";
	case FieldType::I32:
		return String(FORMAT, *reinterpret_cast<const I32*>(ptr));
	case FieldType::U32:
		return String(FORMAT, *reinterpret_cast<const U32*>(ptr));
	case FieldType::F32:
		return FormatCleanFloat(*reinterpret_cast<const F32*>(ptr));
	case FieldType::Vec2:
	{
		const Vector2& v = *reinterpret_cast<const Vector2*>(ptr);
		return String(FORMAT, FormatCleanFloat(v.x), ", ", FormatCleanFloat(v.y));
	}
	case FieldType::Vec3:
	case FieldType::Color3:
	{
		const Vector3& v = *reinterpret_cast<const Vector3*>(ptr);
		return String(FORMAT, FormatCleanFloat(v.x), ", ", FormatCleanFloat(v.y), ", ", FormatCleanFloat(v.z));
	}
	case FieldType::Vec4:
	case FieldType::Color4:
	{
		const Vector4& v = *reinterpret_cast<const Vector4*>(ptr);
		return String(FORMAT, FormatCleanFloat(v.x), ", ", FormatCleanFloat(v.y), ", ", FormatCleanFloat(v.z), ", ", FormatCleanFloat(v.w));
	}
	case FieldType::String:
		return EscapeString(*reinterpret_cast<const String*>(ptr));
	case FieldType::AssetTexture:
	case FieldType::AssetAudio:
	case FieldType::AssetPrefab:
	case FieldType::AssetAnimation:
		return FormatAssetId(*reinterpret_cast<const AssetId*>(ptr));
	case FieldType::Enum:
	{
		const U32 v = ReadEnumValue(ptr, field.byteSize);
		if (v < field.enumNames.Size() && !field.enumNames[v].Empty())
		{
			return field.enumNames[v];
		}
		return String(FORMAT, v);
	}
	default:
		return {};
	}
}

bool ComponentReflection::TextToField(void* componentPtr, const FieldDesc& field, StringView text)
{
	if (!componentPtr) { return false; }
	U8* ptr = static_cast<U8*>(componentPtr) + field.offset;
	StringView t = text.Trim();

	switch (field.type)
	{
	case FieldType::Bool:
		*reinterpret_cast<bool*>(ptr) = (t == "true" || t == "1" || t == "yes" || t == "True");
		return true;
	case FieldType::I32:
	{
		String tmp(t);
		*reinterpret_cast<I32*>(ptr) = static_cast<I32>(std::strtol(tmp.CStr(), nullptr, 10));
		return true;
	}
	case FieldType::U32:
	{
		String tmp(t);
		*reinterpret_cast<U32*>(ptr) = static_cast<U32>(std::strtoul(tmp.CStr(), nullptr, 10));
		return true;
	}
	case FieldType::F32:
	{
		F32 v = 0.0f;
		if (!ParseFloatToken(t, v)) { return false; }
		*reinterpret_cast<F32*>(ptr) = v;
		return true;
	}
	case FieldType::Vec2:
	{
		F32 vals[2]{};
		if (!ParseFloatTuple(t, vals, 2)) { return false; }
		*reinterpret_cast<Vector2*>(ptr) = { vals[0], vals[1] };
		return true;
	}
	case FieldType::Vec3:
	case FieldType::Color3:
	{
		F32 vals[3]{};
		if (!ParseFloatTuple(t, vals, 3)) { return false; }
		*reinterpret_cast<Vector3*>(ptr) = { vals[0], vals[1], vals[2] };
		return true;
	}
	case FieldType::Vec4:
	case FieldType::Color4:
	{
		F32 vals[4]{};
		if (!ParseFloatTuple(t, vals, 4)) { return false; }
		*reinterpret_cast<Vector4*>(ptr) = { vals[0], vals[1], vals[2], vals[3] };
		return true;
	}
	case FieldType::String:
		*reinterpret_cast<String*>(ptr) = UnescapeString(text);
		return true;
	case FieldType::AssetTexture:
	case FieldType::AssetAudio:
	case FieldType::AssetPrefab:
	case FieldType::AssetAnimation:
		*reinterpret_cast<AssetId*>(ptr) = ParseAssetId(t);
		return true;
	case FieldType::Enum:
	{
		for (U32 i = 0; i < static_cast<U32>(field.enumNames.Size()); ++i)
		{
			if (field.enumNames[i] == t)
			{
				WriteEnumValue(ptr, field.byteSize, i);
				return true;
			}
		}
		String tmp(t);
		char* endPtr = nullptr;
		unsigned long parsed = std::strtoul(tmp.CStr(), &endPtr, 10);
		if (endPtr != tmp.CStr())
		{
			WriteEnumValue(ptr, field.byteSize, static_cast<U32>(parsed));
			return true;
		}
		return false;
	}
	default:
		return false;
	}
}

bool ComponentReflection::FieldsEqual(const void* compA, const void* compB, const FieldDesc& field)
{
	if (!compA || !compB) { return false; }
	const U8* a = static_cast<const U8*>(compA) + field.offset;
	const U8* b = static_cast<const U8*>(compB) + field.offset;

	constexpr F32 Eps = 1e-4f;
	switch (field.type)
	{
	case FieldType::Bool: return *reinterpret_cast<const bool*>(a) == *reinterpret_cast<const bool*>(b);
	case FieldType::I32:  return *reinterpret_cast<const I32*>(a) == *reinterpret_cast<const I32*>(b);
	case FieldType::U32:
	case FieldType::AssetTexture:
	case FieldType::AssetAudio:
	case FieldType::AssetPrefab:
	case FieldType::AssetAnimation:
		return *reinterpret_cast<const U32*>(a) == *reinterpret_cast<const U32*>(b);
	case FieldType::F32:
		return std::abs(*reinterpret_cast<const F32*>(a) - *reinterpret_cast<const F32*>(b)) <= Eps;
	case FieldType::Vec2:
	{
		const Vector2& va = *reinterpret_cast<const Vector2*>(a);
		const Vector2& vb = *reinterpret_cast<const Vector2*>(b);
		return std::abs(va.x - vb.x) <= Eps && std::abs(va.y - vb.y) <= Eps;
	}
	case FieldType::Vec3:
	case FieldType::Color3:
	{
		const Vector3& va = *reinterpret_cast<const Vector3*>(a);
		const Vector3& vb = *reinterpret_cast<const Vector3*>(b);
		return std::abs(va.x - vb.x) <= Eps && std::abs(va.y - vb.y) <= Eps && std::abs(va.z - vb.z) <= Eps;
	}
	case FieldType::Vec4:
	case FieldType::Color4:
	{
		const Vector4& va = *reinterpret_cast<const Vector4*>(a);
		const Vector4& vb = *reinterpret_cast<const Vector4*>(b);
		return std::abs(va.x - vb.x) <= Eps && std::abs(va.y - vb.y) <= Eps &&
			std::abs(va.z - vb.z) <= Eps && std::abs(va.w - vb.w) <= Eps;
	}
	case FieldType::String:
		return *reinterpret_cast<const String*>(a) == *reinterpret_cast<const String*>(b);
	case FieldType::Enum:
		return ReadEnumValue(a, field.byteSize) == ReadEnumValue(b, field.byteSize);
	default:
		return false;
	}
}

void ComponentReflection::CopyField(void* dstComp, const void* srcComp, const FieldDesc& field)
{
	if (!dstComp || !srcComp) { return; }
	U8* dst = static_cast<U8*>(dstComp) + field.offset;
	const U8* src = static_cast<const U8*>(srcComp) + field.offset;

	switch (field.type)
	{
	case FieldType::Bool: *reinterpret_cast<bool*>(dst) = *reinterpret_cast<const bool*>(src); break;
	case FieldType::I32:  *reinterpret_cast<I32*>(dst) = *reinterpret_cast<const I32*>(src); break;
	case FieldType::U32:
	case FieldType::AssetTexture:
	case FieldType::AssetAudio:
	case FieldType::AssetPrefab:
	case FieldType::AssetAnimation:
		*reinterpret_cast<U32*>(dst) = *reinterpret_cast<const U32*>(src);
		break;
	case FieldType::F32:  *reinterpret_cast<F32*>(dst) = *reinterpret_cast<const F32*>(src); break;
	case FieldType::Vec2: *reinterpret_cast<Vector2*>(dst) = *reinterpret_cast<const Vector2*>(src); break;
	case FieldType::Vec3:
	case FieldType::Color3:
		*reinterpret_cast<Vector3*>(dst) = *reinterpret_cast<const Vector3*>(src);
		break;
	case FieldType::Vec4:
	case FieldType::Color4:
		*reinterpret_cast<Vector4*>(dst) = *reinterpret_cast<const Vector4*>(src);
		break;
	case FieldType::String:
		*reinterpret_cast<String*>(dst) = *reinterpret_cast<const String*>(src);
		break;
	case FieldType::Enum:
		WriteEnumValue(dst, field.byteSize, ReadEnumValue(src, field.byteSize));
		break;
	default:
		break;
	}
}

