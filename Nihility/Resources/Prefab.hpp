#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Components/Registry.hpp"
#include "Resources/AssetHash.hpp"

#include <memory>

struct NH_API PrefabComponentData
{
	String componentName;
	U64 typeHash = 0;

	Hashmap<String, String> fields;

	Vector<U8> binaryPayload;
	bool hasBinaryPayload = false;
};

struct NH_API Prefab
{
	U32 formatVersion = 1;
	AssetId id = InvalidAssetId;
	String name = "NewPrefab";
	String assetKey;

	Vector2 defaultScale{ 1.0f, 1.0f };
	F32 defaultRotation = 0.0f;

	Vector<PrefabComponentData> components;

	PrefabComponentData* FindComponent(StringView componentName);
	const PrefabComponentData* FindComponent(StringView componentName) const;
	bool HasComponent(StringView componentName) const;

	PrefabComponentData& AddOrGetComponent(const ComponentMeta& meta);
	void RemoveComponent(StringView componentName);
};

class NH_API PrefabManager
{
public:
	static std::shared_ptr<Prefab> Load(AssetId prefabId);
	static std::shared_ptr<Prefab> Load(StringView virtualPath);
	static std::shared_ptr<Prefab> Get(AssetId prefabId);

	static bool Save(const Prefab& prefab, StringView virtualPath);
	static bool DeletePrefab(AssetId prefabId);
	static void RegisterInMemory(std::shared_ptr<Prefab> prefab);

	static Vector<std::shared_ptr<Prefab>> GetAllLoaded();
	static void LoadAllProjectPrefabs();
	static void Clear();

	static String SerializeToText(const Prefab& prefab);
	static bool DeserializeFromText(StringView text, Prefab& outPrefab);
	static bool SerializeToBinary(const Prefab& prefab, DataWriter& outWriter);
	static bool DeserializeFromBinary(const void* data, U64 size, Prefab& outPrefab);
	static bool IsBinaryFormat(const void* data, U64 size);
	static bool CookFileToBinary(const Path& srcTextPath, const Path& dstBinaryPath);

	static Entity Instantiate(AssetId prefabId, Vector2 position, F32 rotation = 0.0f, bool linkInstance = true);
	static Entity Instantiate(StringView virtualPath, Vector2 position, F32 rotation = 0.0f, bool linkInstance = true);
	static Entity DuplicateEntity(U32 sourceEntityId, Vector2 positionOffset = { 16.0f, 16.0f });

	static void SyncInstance(U32 entityId);
	static void SyncAllInstances(AssetId prefabId = InvalidAssetId);

	static bool ApplyInstanceToPrefab(U32 entityId);
	static bool RevertInstanceToPrefab(U32 entityId);
	static bool RevertFieldToPrefab(U32 entityId, StringView componentName, StringView fieldName);
	static void UnpackInstance(U32 entityId);

	static void CaptureEntityToPrefab(U32 entityId, Prefab& outPrefab);
	static bool CreatePrefabFromEntity(U32 entityId, const String& prefabName, StringView virtualPath, bool linkSourceEntity = true);

private:
	static void PreloadEntityAssets(U32 entityId);
	static void PopulateComponentDataFromMeta(const ComponentMeta& meta, const void* componentPtr, PrefabComponentData& outData);
	static bool BuildComponentTempInstance(const ComponentMeta& meta, const PrefabComponentData& compData, void*& outPtr);

	static Hashmap<AssetId, std::shared_ptr<Prefab>> prefabs;

	STATIC_CLASS(PrefabManager);
};

