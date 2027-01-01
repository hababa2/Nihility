#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Resources/Scene.hpp"

enum class SaveValueType : U8
{
	None = 0,
	Bool,
	Int,
	UInt,
	Float,
	Double,
	String,
	Vec2,
	Vec3,
	Vec4,
	Bytes
};

struct NH_API SaveData
{
public:
	void SetBool(StringView key, bool value);
	void SetInt(StringView key, I64 value);
	void SetUInt(StringView key, U64 value);
	void SetFloat(StringView key, F32 value);
	void SetDouble(StringView key, F64 value);
	void SetString(StringView key, StringView value);
	void SetVec2(StringView key, const Vector2& value);
	void SetVec3(StringView key, const Vector3& value);
	void SetVec4(StringView key, const Vector4& value);
	void SetBytes(StringView key, const void* data, U64 size);
	void SetBytes(StringView key, const Vector<U8>& bytes);

	bool GetBool(StringView key, bool fallback = false) const;
	I64 GetInt(StringView key, I64 fallback = 0) const;
	U64 GetUInt(StringView key, U64 fallback = 0) const;
	F32 GetFloat(StringView key, F32 fallback = 0.0f) const;
	F64 GetDouble(StringView key, F64 fallback = 0.0) const;
	String GetString(StringView key, StringView fallback = {}) const;
	Vector2 GetVec2(StringView key, const Vector2& fallback = { 0.0f, 0.0f }) const;
	Vector3 GetVec3(StringView key, const Vector3& fallback = { 0.0f, 0.0f, 0.0f }) const;
	Vector4 GetVec4(StringView key, const Vector4& fallback = { 0.0f, 0.0f, 0.0f, 0.0f }) const;
	bool GetBytes(StringView key, Vector<U8>& outBytes) const;

	bool Has(StringView key) const;
	SaveValueType GetType(StringView key) const;
	bool Remove(StringView key);
	void Clear();
	U64 Count() const;
	Vector<String> Keys() const;

	void Serialize(DataWriter& writer) const;
	bool Deserialize(DataReader& reader);

private:
	struct Entry
	{
		SaveValueType type = SaveValueType::None;
		Vector<U8> raw;
	};

	Hashmap<String, Entry> entries;
};

struct NH_API SaveSlotInfo
{
	String slotName;
	String displayName;
	String sceneName;
	String scenePath;
	U64 timestampUnix = 0;
	F64 playTimeSeconds = 0.0;
	U32 formatVersion = 0;
	U32 gameVersion = 0;
	bool hasWorldSnapshot = false;
	bool valid = false;
};

struct NH_API SaveOptions
{
	String displayName;
	bool captureWorldSnapshot = true;
	bool createBackup = true;
	const SaveData* extraData = nullptr; // Optional per-save snapshot data merged on top of SaveSystem::Data()
};

struct NH_API LoadOptions
{
	bool restoreWorldSnapshot = true;
	bool restoreCustomData = true;
	bool useTransition = true;
	bool useCustomTransition = false;
	SceneTransitionConfig transition{};
};

using SaveSectionWriter = Function<void(DataWriter& writer)>;
using SaveSectionReader = Function<void(DataReader& reader, U32 sectionVersion)>;

class NH_API SaveSystem
{
public:
	// Global persistent key-value store (persists across scene transitions, saved/loaded with slots)
	static SaveData& Data();
	static void ClearData();

	static void SetGameVersion(U32 version);
	static U32 GameVersion();

	static F64 PlayTimeSeconds();
	static void SetPlayTimeSeconds(F64 seconds);
	static void AccumulatePlayTime(F64 deltaSeconds);

	// Register custom binary serialization sections (e.g. Inventory, Quests, WorldFlags)
	static void RegisterSection(
		StringView sectionName,
		U32 sectionVersion,
		SaveSectionWriter onSave,
		SaveSectionReader onLoad,
		bool isProjectScoped = true
	);
	static bool UnregisterSection(StringView sectionName);
	static void UnloadProjectSections();

	// Save & Load operations
	static bool Save(StringView slotName, const SaveOptions& options = {});
	static bool Load(StringView slotName, const LoadOptions& options = {});

	static bool QuickSave(StringView displayName = "Quick Save");
	static bool QuickLoad(bool useTransition = true);
	static bool AutoSave(StringView displayName = "Auto Save");

	// Slot inspection & management (stored in user://saves/<slot>.nhsave)
	static bool SlotExists(StringView slotName);
	static bool ReadSlotInfo(StringView slotName, SaveSlotInfo& outInfo);
	static Vector<SaveSlotInfo> ListSlots();
	static bool DeleteSlot(StringView slotName);
	static String GetSlotVirtualPath(StringView slotName);

	// Low-level snapshot helpers
	static bool CaptureWorldSnapshot(Vector<U8>& outBytes);
	static bool RestoreWorldSnapshot(const Vector<U8>& bytes);

private:
	struct CustomSection
	{
		String name;
		U32 version = 1;
		SaveSectionWriter writer;
		SaveSectionReader reader;
		bool isProjectScoped = true;
	};

	struct LoadedSavePayload
	{
		SaveSlotInfo info;
		String tilemapPath;
		SaveData customData;
		Vector<U8> worldSnapshot;
		Vector<std::pair<String, std::pair<U32, Vector<U8>>>> customSections;
	};

	static bool ReadFullSaveFile(StringView slotName, LoadedSavePayload& outPayload);
	static bool ApplyLoadedPayload(LoadedSavePayload&& payload, bool restoreWorldSnapshot, bool restoreCustomData);

	static SaveData globalData;
	static Vector<CustomSection> sections;
	static U32 gameVersion;
	static F64 playTimeSeconds;

	STATIC_CLASS(SaveSystem);
};

