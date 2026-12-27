#include "Prefab.hpp"
#include "Animation.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Scene.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

Hashmap<AssetId, std::shared_ptr<Prefab>> PrefabManager::prefabs{};

namespace
{
	constexpr U32 PrefabBinaryMagic = 0x4650484Eu; // 'N','H','P','F' little-endian
	constexpr U32 PrefabBinaryVersion = 1;

	String CleanAssetKey(StringView virtualPath)
	{
		StringView key = virtualPath;
		if (key.StartsWith("assets://")) { key = key.SubString(9); }
		while (!key.Empty() && (key.Front() == '/' || key.Front() == '\\'))
		{
			key = key.SubString(1);
		}
		return Path(key).Normalize().GenericString();
	}

	String FormatFloat(F32 v)
	{
		if (std::abs(v) < 1e-6f) { v = 0.0f; }
		char buf[64]{};
		std::snprintf(buf, sizeof(buf), "%.4g", (double)v);
		return String(buf);
	}

	bool ParseVec2(StringView text, Vector2& outVec)
	{
		U64 comma = text.Find(',');
		if (comma == StringView::Npos) { return false; }
		String a(text.SubString(0, comma).Trim());
		String b(text.SubString(comma + 1).Trim());
		if (a.Empty() || b.Empty()) { return false; }
		outVec.x = std::strtof(a.CStr(), nullptr);
		outVec.y = std::strtof(b.CStr(), nullptr);
		return true;
	}

	String BytesToHex(const U8* data, U64 size)
	{
		static constexpr char Hex[] = "0123456789ABCDEF";
		String out;
		out.Reserve(size * 2);
		for (U64 i = 0; i < size; ++i)
		{
			out.Push(Hex[(data[i] >> 4) & 0xF]);
			out.Push(Hex[data[i] & 0xF]);
		}
		return out;
	}

	bool HexToBytes(StringView hex, Vector<U8>& outBytes)
	{
		outBytes.Clear();
		if (hex.Size() % 2 != 0) { return false; }
		outBytes.Reserve(hex.Size() / 2);

		auto Nibble = [](char c) -> I32 {
			if (c >= '0' && c <= '9') { return c - '0'; }
			if (c >= 'a' && c <= 'f') { return 10 + (c - 'a'); }
			if (c >= 'A' && c <= 'F') { return 10 + (c - 'A'); }
			return -1;
		};

		for (U64 i = 0; i < hex.Size(); i += 2)
		{
			I32 hi = Nibble(hex[i]);
			I32 lo = Nibble(hex[i + 1]);
			if (hi < 0 || lo < 0) { return false; }
			outBytes.Push(static_cast<U8>((hi << 4) | lo));
		}
		return true;
	}
}

PrefabComponentData* Prefab::FindComponent(StringView componentName)
{
	for (PrefabComponentData& comp : components)
	{
		if (comp.componentName == componentName) { return &comp; }
	}
	return nullptr;
}

const PrefabComponentData* Prefab::FindComponent(StringView componentName) const
{
	for (const PrefabComponentData& comp : components)
	{
		if (comp.componentName == componentName) { return &comp; }
	}
	return nullptr;
}

bool Prefab::HasComponent(StringView componentName) const
{
	return FindComponent(componentName) != nullptr;
}

PrefabComponentData& Prefab::AddOrGetComponent(const ComponentMeta& meta)
{
	if (PrefabComponentData* existing = FindComponent(meta.name))
	{
		return *existing;
	}

	PrefabComponentData data{};
	data.componentName = meta.name;
	data.typeHash = meta.typeHash;

	if (meta.createDefault && meta.destroyInstance)
	{
		void* defPtr = meta.createDefault();
		for (const FieldDesc& field : meta.fields)
		{
			data.fields[field.name] = ComponentReflection::FieldToText(defPtr, field);
		}
		meta.destroyInstance(defPtr);
	}

	components.Push(Move(data));
	return components.Back();
}

void Prefab::RemoveComponent(StringView componentName)
{
	components.RemoveAll([componentName](const PrefabComponentData& comp) {
		return comp.componentName == componentName;
	});
}

bool PrefabManager::IsBinaryFormat(const void* data, U64 size)
{
	if (!data || size < sizeof(U32)) { return false; }
	U32 magic = 0;
	std::memcpy(&magic, data, sizeof(U32));
	return magic == PrefabBinaryMagic;
}

String PrefabManager::SerializeToText(const Prefab& prefab)
{
	String out;
	out.Reserve(1024);

	out.Append(
		"[Prefab]\n"
		"version = ", prefab.formatVersion, "\n"
		"name = ", prefab.name, "\n"
		"scale = ", FormatFloat(prefab.defaultScale.x), ", ", FormatFloat(prefab.defaultScale.y), "\n"
		"rotation = ", FormatFloat(prefab.defaultRotation), "\n"
	);

	for (const PrefabComponentData& comp : prefab.components)
	{
		out.Append("\n[Component:", comp.componentName, "]\n");

		if (const ComponentMeta* meta = ComponentReflection::FindByName(comp.componentName))
		{
			for (const FieldDesc& field : meta->fields)
			{
				if (const String* val = comp.fields.Get(field.name))
				{
					out.Append(field.name, " = ", *val, "\n");
				}
			}

			for (const auto& [k, v] : comp.fields)
			{
				if (!meta->FindField(k))
				{
					out.Append(k, " = ", v, "\n");
				}
			}
		}
		else
		{
			for (const auto& [k, v] : comp.fields)
			{
				out.Append(k, " = ", v, "\n");
			}
			if (comp.hasBinaryPayload && !comp.binaryPayload.Empty())
			{
				out.Append("__binary_hash = ", comp.typeHash, "\n");
				out.Append("__binary_hex = ", BytesToHex(comp.binaryPayload.Data(), comp.binaryPayload.Size()), "\n");
			}
		}
	}

	return out;
}

bool PrefabManager::DeserializeFromText(StringView text, Prefab& outPrefab)
{
	Prefab result{};
	PrefabComponentData* currentComp = nullptr;
	bool inPrefabHeader = false;

	U64 cursor = 0;
	while (cursor <= text.Size())
	{
		const U64 nl = text.Find('\n', cursor);
		const StringView raw = (nl == StringView::Npos)
			? text.SubString(cursor)
			: text.SubString(cursor, nl - cursor);
		cursor = (nl == StringView::Npos) ? text.Size() + 1 : nl + 1;

		const StringView line = raw.Trim();
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			StringView header = line.SubString(1, line.Size() - 2).Trim();
			currentComp = nullptr;
			inPrefabHeader = false;

			if (header == "Prefab")
			{
				inPrefabHeader = true;
			}
			else if (header.StartsWith("Component:"))
			{
				StringView compName = header.SubString(10).Trim();
				if (!compName.Empty())
				{
					PrefabComponentData comp{};
					comp.componentName = String(compName);
					if (const ComponentMeta* meta = ComponentReflection::FindByName(compName))
					{
						comp.typeHash = meta->typeHash;
					}
					result.components.Push(Move(comp));
					currentComp = &result.components.Back();
				}
			}
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos) { continue; }

		const StringView key = line.SubString(0, eq).Trim();
		const StringView val = line.SubString(eq + 1).Trim();

		if (inPrefabHeader)
		{
			switch (Hash(key))
			{
			case "version"_Hash:  { result.formatVersion = static_cast<U32>(std::strtoul(String(val).CStr(), nullptr, 10)); } break;
			case "name"_Hash:     { result.name = String(val); } break;
			case "scale"_Hash:    { ParseVec2(val, result.defaultScale); } break;
			case "rotation"_Hash: { result.defaultRotation = std::strtof(String(val).CStr(), nullptr); } break;
			default: break;
			}
		}
		else if (currentComp)
		{
			switch (Hash(key))
			{
			case "__binary_hash"_Hash:
			{
				currentComp->typeHash = std::strtoull(String(val).CStr(), nullptr, 10);
			} break;
			case "__binary_hex"_Hash:
			{
				if (HexToBytes(val, currentComp->binaryPayload))
				{
					currentComp->hasBinaryPayload = true;
				}
			} break;
			default:
			{
				currentComp->fields[String(key)] = String(val);
			} break;
			}
		}
	}

	outPrefab = Move(result);
	return true;
}

bool PrefabManager::BuildComponentTempInstance(const ComponentMeta& meta, const PrefabComponentData& compData, void*& outPtr)
{
	outPtr = nullptr;
	if (!meta.createDefault || !meta.destroyInstance) { return false; }

	void* inst = meta.createDefault();
	if (compData.hasBinaryPayload && meta.deserializeInstance)
	{
		if (!compData.binaryPayload.Empty())
		{
			DataReader reader(const_cast<U8*>(compData.binaryPayload.Data()), compData.binaryPayload.Size());
			meta.deserializeInstance(inst, reader);
		}
	}
	else
	{
		for (const FieldDesc& field : meta.fields)
		{
			if (const String* textVal = compData.fields.Get(field.name))
			{
				ComponentReflection::TextToField(inst, field, *textVal);
			}
		}
	}

	outPtr = inst;
	return true;
}

bool PrefabManager::SerializeToBinary(const Prefab& prefab, DataWriter& outWriter)
{
	outWriter.Write(PrefabBinaryMagic);
	outWriter.Write(PrefabBinaryVersion);
	outWriter.Write(prefab.name);
	outWriter.Write(prefab.defaultScale);
	outWriter.Write(prefab.defaultRotation);

	struct SerializedComp
	{
		U64 typeHash;
		String name;
		DataWriter payload;
	};
	Vector<SerializedComp> serialized;
	serialized.Reserve(prefab.components.Size());

	for (const PrefabComponentData& comp : prefab.components)
	{
		if (const ComponentMeta* meta = ComponentReflection::FindByName(comp.componentName))
		{
			void* tempInst = nullptr;
			if (BuildComponentTempInstance(*meta, comp, tempInst))
			{
				SerializedComp sc{};
				sc.typeHash = meta->typeHash;
				sc.name = meta->name;
				if (meta->serializeInstance)
				{
					meta->serializeInstance(tempInst, sc.payload);
				}
				meta->destroyInstance(tempInst);
				serialized.Push(Move(sc));
			}
		}
		else if (comp.hasBinaryPayload && comp.typeHash != 0)
		{
			SerializedComp sc{};
			sc.typeHash = comp.typeHash;
			sc.name = comp.componentName;
			if (!comp.binaryPayload.Empty())
			{
				sc.payload.Write(comp.binaryPayload.Data(), comp.binaryPayload.Size());
			}
			serialized.Push(Move(sc));
		}
	}

	outWriter.Write(static_cast<U32>(serialized.Size()));
	for (const SerializedComp& sc : serialized)
	{
		outWriter.Write(sc.typeHash);
		outWriter.Write(sc.name);
		outWriter.Write(static_cast<U64>(sc.payload.Size()));
		outWriter.Append(sc.payload);
	}

	return true;
}

bool PrefabManager::DeserializeFromBinary(const void* data, U64 size, Prefab& outPrefab)
{
	if (!IsBinaryFormat(data, size)) { return false; }

	DataReader reader(const_cast<void*>(data), size);
	U32 magic = 0;
	U32 version = 0;
	reader.Read(magic);
	reader.Read(version);

	if (magic != PrefabBinaryMagic || version != PrefabBinaryVersion)
	{
		Logger::Error("PrefabManager::DeserializeFromBinary: unsupported binary prefab version ", version);
		return false;
	}

	Prefab result{};
	result.formatVersion = version;
	reader.Read(result.name);
	reader.Read(result.defaultScale);
	reader.Read(result.defaultRotation);

	U32 compCount = 0;
	reader.Read(compCount);
	result.components.Reserve(compCount);

	for (U32 i = 0; i < compCount; ++i)
	{
		PrefabComponentData comp{};
		reader.Read(comp.typeHash);
		reader.Read(comp.componentName);

		U64 payloadSize = 0;
		reader.Read(payloadSize);

		comp.hasBinaryPayload = true;
		if (payloadSize > 0)
		{
			comp.binaryPayload.Resize(payloadSize);
			reader.Read(comp.binaryPayload.Data(), payloadSize);
		}

		const ComponentMeta* meta = ComponentReflection::FindByHash(comp.typeHash);
		if (!meta && !comp.componentName.Empty())
		{
			meta = ComponentReflection::FindByName(comp.componentName);
		}
		if (meta)
		{
			comp.componentName = meta->name;
			comp.typeHash = meta->typeHash;
		}

		result.components.Push(Move(comp));
	}

	outPrefab = Move(result);
	return true;
}

bool PrefabManager::CookFileToBinary(const Path& srcTextPath, const Path& dstBinaryPath)
{
	FileData src = FileIO::ReadFileSync(srcTextPath.View());
	if (!src.buffer || src.dataSize == 0)
	{
		Logger::Error("PrefabManager::CookFileToBinary: failed to read '{}'", srcTextPath);
		FileIO::FreeData(src);
		return false;
	}

	if (IsBinaryFormat(src.buffer, src.dataSize))
	{
		if (dstBinaryPath.HasParentPath()) { FileSystem::CreateDirectories(dstBinaryPath.ParentPath()); }
		bool ok = FileIO::WriteFileSync(dstBinaryPath.View(), src.buffer, src.dataSize);
		FileIO::FreeData(src);
		return ok;
	}

	Prefab parsed{};
	bool parsedOk = DeserializeFromText(StringView(src.buffer, src.dataSize), parsed);
	FileIO::FreeData(src);

	if (!parsedOk)
	{
		Logger::Error("PrefabManager::CookFileToBinary: failed to parse text prefab '{}'", srcTextPath);
		return false;
	}

	DataWriter writer;
	if (!SerializeToBinary(parsed, writer)) { return false; }

	if (dstBinaryPath.HasParentPath()) { FileSystem::CreateDirectories(dstBinaryPath.ParentPath()); }
	return FileIO::WriteFileSync(dstBinaryPath.View(), writer.Data(), writer.Size());
}

std::shared_ptr<Prefab> PrefabManager::Get(AssetId prefabId)
{
	if (prefabId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<Prefab>* found = prefabs.Get(prefabId))
	{
		return *found;
	}
	return nullptr;
}

std::shared_ptr<Prefab> PrefabManager::Load(AssetId prefabId)
{
	if (prefabId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<Prefab> cached = Get(prefabId)) { return cached; }

	String virtualPath = AssetRegistry::GetVirtualPath(prefabId);
	if (virtualPath.Empty())
	{
		Logger::Error("PrefabManager::Load: AssetId 0x{:08X} not found in AssetRegistry.", prefabId);
		return nullptr;
	}

	return Load(virtualPath);
}

std::shared_ptr<Prefab> PrefabManager::Load(StringView virtualPath)
{
	if (virtualPath.Empty()) { return nullptr; }

	String key = CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);

	if (std::shared_ptr<Prefab> cached = Get(id)) { return cached; }

	FileData file = FileIO::ReadFileSync(virtualPath);
	if (!file.buffer || file.dataSize == 0)
	{
		Logger::Error("PrefabManager::Load: failed to read '{}'", virtualPath);
		FileIO::FreeData(file);
		return nullptr;
	}

	std::shared_ptr<Prefab> prefab = std::make_shared<Prefab>();
	bool ok = false;
	if (IsBinaryFormat(file.buffer, file.dataSize))
	{
		ok = DeserializeFromBinary(file.buffer, file.dataSize, *prefab);
	}
	else
	{
		ok = DeserializeFromText(StringView(file.buffer, file.dataSize), *prefab);
	}
	FileIO::FreeData(file);

	if (!ok)
	{
		Logger::Error("PrefabManager::Load: failed to parse '{}'", virtualPath);
		return nullptr;
	}

	prefab->id = id;
	prefab->assetKey = key;
	if (prefab->name.Empty())
	{
		prefab->name = String(Path(key).StemView());
	}

	for (const PrefabComponentData& comp : prefab->components)
	{
		const ComponentMeta* meta = ComponentReflection::FindByName(comp.componentName);
		if (!meta) { continue; }
		for (const FieldDesc& field : meta->fields)
		{
			if (field.type == FieldType::AssetTexture)
			{
				if (const String* val = comp.fields.Get(field.name))
				{
					if (!val->Empty())
					{
						AssetId texId = HashAssetKey(val->View());
						if (AssetRegistry::Exists(texId))
						{
							Resources::Load<Texture>(texId);
						}
					}
				}
			}
		}
	}

	prefabs[id] = prefab;
	return prefab;
}

bool PrefabManager::Save(const Prefab& prefab, StringView virtualPath)
{
	if (virtualPath.Empty()) { return false; }

	Path resolved = FileIO::ResolvePath(virtualPath);
	if (!resolved.Empty() && resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	String text = SerializeToText(prefab);
	if (!FileIO::WriteFileSync(virtualPath, text.Data(), text.Size()))
	{
		Logger::Error("PrefabManager::Save: failed to write '{}'", virtualPath);
		return false;
	}

	AssetRegistry::RegisterFile(virtualPath);

	String key = CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);

	std::shared_ptr<Prefab> stored = std::make_shared<Prefab>(prefab);
	stored->id = id;
	stored->assetKey = Move(key);

	for (PrefabComponentData& comp : stored->components)
	{
		comp.hasBinaryPayload = false;
		comp.binaryPayload.Clear();
	}

	prefabs[id] = stored;

	SyncAllInstances(id);
	return true;
}

bool PrefabManager::DeletePrefab(AssetId prefabId)
{
	if (prefabId == InvalidAssetId) { return false; }

	ComponentView<PrefabInstance> instView = Registry::View<PrefabInstance>();
	Vector<U32> toUnpack;
	for (U32 i = 0; i < instView.Size(); ++i)
	{
		U32 id = instView.GetEntity(i);
		auto [inst] = instView.Get(id);
		if (inst.prefabId == prefabId)
		{
			toUnpack.Push(id);
		}
	}
	for (U32 id : toUnpack)
	{
		UnpackInstance(id);
	}

	String virtualPath = AssetRegistry::GetVirtualPath(prefabId);
	if (!virtualPath.Empty())
	{
		Path resolved = FileIO::ResolvePath(virtualPath);
		if (!resolved.Empty() && FileSystem::Exists(resolved))
		{
			FileSystem::Remove(resolved);
		}
	}

	prefabs.Remove(prefabId);
	AssetRegistry::UnregisterFile(prefabId);
	return true;
}

void PrefabManager::RegisterInMemory(std::shared_ptr<Prefab> prefab)
{
	if (!prefab || prefab->id == InvalidAssetId) { return; }
	prefabs[prefab->id] = Move(prefab);
}

Vector<std::shared_ptr<Prefab>> PrefabManager::GetAllLoaded()
{
	Vector<std::shared_ptr<Prefab>> list;
	list.Reserve(prefabs.Size());
	for (const auto& [id, pf] : prefabs)
	{
		if (pf) { list.Push(pf); }
	}
	return list;
}

void PrefabManager::LoadAllProjectPrefabs()
{
	Vector<AssetEntry> entries = AssetRegistry::GetAssetsByType(AssetType::Prefab);
	for (const AssetEntry& entry : entries)
	{
		Load(entry.virtualPath);
	}
}

void PrefabManager::Clear()
{
	prefabs.Clear();
}

void PrefabManager::PreloadEntityAssets(U32 entityId)
{
	if (!Registry::IsAlive(entityId)) { return; }

	if (Registry::HasComponent<SpriteComponent>(entityId))
	{
		const SpriteComponent& sprite = Registry::GetComponent<SpriteComponent>(entityId);
		if (sprite.textureId != InvalidAssetId)
		{
			Resources::Load<Texture>(sprite.textureId);
		}
		if (sprite.normalTextureId != InvalidAssetId)
		{
			Resources::Load<Texture>(sprite.normalTextureId);
		}
	}
	if (Registry::HasComponent<SpriteAnimator>(entityId))
	{
		const SpriteAnimator& anim = Registry::GetComponent<SpriteAnimator>(entityId);
		if (anim.controllerId != InvalidAssetId)
		{
			AnimationManager::Load(anim.controllerId);
		}
	}
	if (Registry::HasComponent<AudioEmitter>(entityId))
	{
		const AudioEmitter& emitter = Registry::GetComponent<AudioEmitter>(entityId);
		if (emitter.clipId != InvalidAssetId)
		{
			Resources::Load<AudioClip>(emitter.clipId);
		}
	}
}

void PrefabManager::PopulateComponentDataFromMeta(const ComponentMeta& meta, const void* componentPtr, PrefabComponentData& outData)
{
	outData.componentName = meta.name;
	outData.typeHash = meta.typeHash;
	outData.fields.Clear();
	outData.binaryPayload.Clear();
	outData.hasBinaryPayload = false;

	if (!componentPtr) { return; }
	for (const FieldDesc& field : meta.fields)
	{
		outData.fields[field.name] = ComponentReflection::FieldToText(componentPtr, field);
	}
}

Entity PrefabManager::Instantiate(AssetId prefabId, Vector2 position, F32 rotation, bool linkInstance)
{
	std::shared_ptr<Prefab> prefab = Load(prefabId);
	if (!prefab) { return {}; }

	Transform2D t{};
	t.position = position;
	t.scale = prefab->defaultScale;
	t.rotation = (rotation != 0.0f) ? rotation : prefab->defaultRotation;

	Entity entity = Registry::CreateEntity(t);
	U32 id = entity.Id();

	entity.AddComponent<EntityName>().name = prefab->name;

	for (const PrefabComponentData& compData : prefab->components)
	{
		const ComponentMeta* meta = ComponentReflection::FindByName(compData.componentName);
		if (!meta && compData.typeHash != 0)
		{
			meta = ComponentReflection::FindByHash(compData.typeHash);
		}

		if (meta)
		{
			if (compData.hasBinaryPayload && meta->deserializeEntity)
			{
				if (compData.binaryPayload.Empty())
				{
					meta->addDefault(id);
				}
				else
				{
					DataReader reader(const_cast<U8*>(compData.binaryPayload.Data()), compData.binaryPayload.Size());
					meta->deserializeEntity(id, reader);
				}
			}
			else
			{
				meta->addDefault(id);
				void* raw = meta->getRaw(id);
				for (const FieldDesc& field : meta->fields)
				{
					if (const String* textVal = compData.fields.Get(field.name))
					{
						ComponentReflection::TextToField(raw, field, *textVal);
					}
				}
			}
		}
	}

	if (Registry::HasComponent<PlayerController>(id))
	{
		Registry::GetComponent<PlayerController>(id).spawnPosition = position;
	}

	if (linkInstance)
	{
		PrefabInstance& inst = entity.AddComponent<PrefabInstance>();
		inst.prefabId = prefab->id;
	}

	PreloadEntityAssets(id);

	if (std::shared_ptr<Scene> activeScene = SceneManager::GetActiveScene())
	{
		if (SceneManager::CurrentState() == EngineState::Playing)
		{
			activeScene->AddToScene(entity);
		}
	}

	return entity;
}

Entity PrefabManager::Instantiate(StringView virtualPath, Vector2 position, F32 rotation, bool linkInstance)
{
	std::shared_ptr<Prefab> prefab = Load(virtualPath);
	if (!prefab) { return {}; }
	return Instantiate(prefab->id, position, rotation, linkInstance);
}

Entity PrefabManager::DuplicateEntity(U32 sourceEntityId, Vector2 positionOffset)
{
	if (!Registry::IsAlive(sourceEntityId)) { return {}; }

	Transform2D t = Registry::GetTransform(sourceEntityId);
	t.position += positionOffset;

	Entity copy = Registry::CreateEntity(t);
	U32 dstId = copy.Id();

	if (Registry::HasComponent<EntityName>(sourceEntityId))
	{
		copy.AddComponent<EntityName>().name = Registry::GetComponent<EntityName>(sourceEntityId).name;
	}

	if (Registry::HasComponent<PrefabInstance>(sourceEntityId))
	{
		copy.AddComponent<PrefabInstance>() = Registry::GetComponent<PrefabInstance>(sourceEntityId);
	}

	for (const ComponentMeta& meta : ComponentReflection::All())
	{
		if (meta.has && meta.has(sourceEntityId) && meta.serializeEntity && meta.deserializeEntity)
		{
			DataWriter w;
			meta.serializeEntity(sourceEntityId, w);
			if (w.Size() > 0)
			{
				DataReader r(const_cast<U8*>(w.Data()), w.Size());
				meta.deserializeEntity(dstId, r);
			}
			else if (meta.addDefault)
			{
				meta.addDefault(dstId);
			}
		}
	}

	if (Registry::HasComponent<PlayerController>(dstId))
	{
		Registry::GetComponent<PlayerController>(dstId).spawnPosition = t.position;
	}

	PreloadEntityAssets(dstId);
	return copy;
}

void PrefabManager::SyncInstance(U32 entityId)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<PrefabInstance>(entityId)) { return; }

	PrefabInstance& inst = Registry::GetComponent<PrefabInstance>(entityId);
	std::shared_ptr<Prefab> prefab = Load(inst.prefabId);
	if (!prefab) { return; }

	if (!inst.IsFieldOverridden("Transform2D", "scale"))
	{
		Registry::GetTransform(entityId).scale = prefab->defaultScale;
	}

	for (const ComponentMeta& meta : ComponentReflection::All())
	{
		if (!meta.editableInInspector || !meta.has || !meta.remove) { continue; }
		if (meta.has(entityId) && !prefab->HasComponent(meta.name) && !inst.IsComponentAdded(meta.name))
		{
			meta.remove(entityId);
		}
	}

	for (const PrefabComponentData& compData : prefab->components)
	{
		if (inst.IsComponentRemoved(compData.componentName)) { continue; }

		const ComponentMeta* meta = ComponentReflection::FindByName(compData.componentName);
		if (!meta && compData.typeHash != 0)
		{
			meta = ComponentReflection::FindByHash(compData.typeHash);
		}
		if (!meta || !meta->has || !meta->addDefault || !meta->getRaw) { continue; }

		bool hadComponent = meta->has(entityId);
		if (!hadComponent)
		{
			meta->addDefault(entityId);
		}

		void* livePtr = meta->getRaw(entityId);
		void* prefabTemp = nullptr;
		if (BuildComponentTempInstance(*meta, compData, prefabTemp))
		{
			for (const FieldDesc& field : meta->fields)
			{
				if (meta->name == "PlayerController" && field.name == "spawnPosition")
				{
					if (!inst.IsFieldOverridden(meta->name, field.name))
					{
						Registry::GetComponent<PlayerController>(entityId).spawnPosition = Registry::GetTransform(entityId).position;
					}
					continue;
				}

				if (!hadComponent || !inst.IsFieldOverridden(meta->name, field.name))
				{
					ComponentReflection::CopyField(livePtr, prefabTemp, field);
				}
			}
			meta->destroyInstance(prefabTemp);
		}
	}

	PreloadEntityAssets(entityId);
}

void PrefabManager::SyncAllInstances(AssetId prefabId)
{
	ComponentView<PrefabInstance> view = Registry::View<PrefabInstance>();
	Vector<U32> ids;
	ids.Reserve(view.Size());
	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [inst] = view.Get(id);
		if (prefabId == InvalidAssetId || inst.prefabId == prefabId)
		{
			ids.Push(id);
		}
	}

	for (U32 id : ids)
	{
		SyncInstance(id);
	}
}

void PrefabManager::CaptureEntityToPrefab(U32 entityId, Prefab& outPrefab)
{
	if (!Registry::IsAlive(entityId)) { return; }

	const Transform2D& trans = Registry::GetTransform(entityId);
	outPrefab.defaultScale = trans.scale;
	outPrefab.defaultRotation = trans.rotation;
	outPrefab.components.Clear();

	for (const ComponentMeta& meta : ComponentReflection::All())
	{
		if (!meta.editableInInspector || !meta.has || !meta.getRaw) { continue; }
		if (!meta.has(entityId)) { continue; }

		PrefabComponentData compData{};
		PopulateComponentDataFromMeta(meta, meta.getRaw(entityId), compData);
		outPrefab.components.Push(Move(compData));
	}
}

bool PrefabManager::ApplyInstanceToPrefab(U32 entityId)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<PrefabInstance>(entityId)) { return false; }

	PrefabInstance& inst = Registry::GetComponent<PrefabInstance>(entityId);
	std::shared_ptr<Prefab> existing = Load(inst.prefabId);
	if (!existing) { return false; }

	String virtualPath = AssetRegistry::GetVirtualPath(existing->id);
	if (virtualPath.Empty() && !existing->assetKey.Empty())
	{
		virtualPath = "assets://" + existing->assetKey;
	}
	if (virtualPath.Empty()) { return false; }

	Prefab updated = *existing;
	CaptureEntityToPrefab(entityId, updated);

	updated.defaultRotation = existing->defaultRotation;

	inst.ClearAllOverrides();
	return Save(updated, virtualPath);
}

bool PrefabManager::RevertInstanceToPrefab(U32 entityId)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<PrefabInstance>(entityId)) { return false; }

	PrefabInstance& inst = Registry::GetComponent<PrefabInstance>(entityId);
	std::shared_ptr<Prefab> prefab = Load(inst.prefabId);
	if (!prefab) { return false; }

	for (const String& addedName : inst.addedComponents)
	{
		if (const ComponentMeta* meta = ComponentReflection::FindByName(addedName))
		{
			if (meta->has && meta->has(entityId) && meta->remove)
			{
				meta->remove(entityId);
			}
		}
	}

	inst.ClearAllOverrides();
	SyncInstance(entityId);
	return true;
}

bool PrefabManager::RevertFieldToPrefab(U32 entityId, StringView componentName, StringView fieldName)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<PrefabInstance>(entityId)) { return false; }

	PrefabInstance& inst = Registry::GetComponent<PrefabInstance>(entityId);
	inst.ClearFieldOverride(componentName, fieldName);
	SyncInstance(entityId);
	return true;
}

void PrefabManager::UnpackInstance(U32 entityId)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<PrefabInstance>(entityId)) { return; }
	Registry::RemoveComponent<PrefabInstance>(entityId);
}

bool PrefabManager::CreatePrefabFromEntity(U32 entityId, const String& prefabName, StringView virtualPath, bool linkSourceEntity)
{
	if (!Registry::IsAlive(entityId) || virtualPath.Empty()) { return false; }

	Prefab prefab{};
	prefab.name = prefabName.Empty() ? String("NewPrefab") : prefabName;
	CaptureEntityToPrefab(entityId, prefab);

	if (!Save(prefab, virtualPath)) { return false; }

	String key = CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);

	if (linkSourceEntity)
	{
		PrefabInstance& inst = Registry::AddComponent<PrefabInstance>(entityId);
		inst.prefabId = id;
		inst.ClearAllOverrides();
		Registry::AddComponent<EntityName>(entityId).name = prefab.name;
	}

	return true;
}

