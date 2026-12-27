#include "SaveSystem.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Events.hpp"
#include "Core/Time.hpp"
#include "Components/Registry.hpp"
#include "Projects/ProjectManager.hpp"
#include "Rendering/UI.hpp"

#include <algorithm>
#include <cstring>

namespace
{
	constexpr U32 SaveFileMagic = 0x5641534Eu; // "NSAV"
	constexpr U32 SaveFormatVersion = 1u;

	enum SaveFlags : U32
	{
		SaveFlag_None             = 0,
		SaveFlag_HasWorldSnapshot = 1u << 0,
		SaveFlag_HasCustomData    = 1u << 1,
		SaveFlag_HasSections      = 1u << 2
	};

	bool IsValidSlotName(StringView name)
	{
		if (name.Empty() || name.Size() > 64) { return false; }
		for (U64 i = 0; i < name.Size(); ++i)
		{
			const C c = name[i];
			const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ';
			if (!ok) { return false; }
		}
		return true;
	}

	template<typename T>
	void WritePodToEntry(Vector<U8>& raw, const T& val)
	{
		raw.Resize(sizeof(T));
		std::memcpy(raw.Data(), &val, sizeof(T));
	}

	template<typename T>
	bool ReadPodFromEntry(const Vector<U8>& raw, T& outVal)
	{
		if (raw.Size() != sizeof(T)) { return false; }
		std::memcpy(&outVal, raw.Data(), sizeof(T));
		return true;
	}

	bool SafeReadBytes(DataReader& reader, void* dst, U64 count)
	{
		if (reader.Position() + count > static_cast<U64>(reader.Size())) { return false; }
		return reader.Read(dst, count) == count;
	}

	bool SafeReadString(DataReader& reader, String& outStr)
	{
		U32 len = 0;
		if (!SafeReadBytes(reader, &len, sizeof(len))) { return false; }
		if (len > 16u * 1024u * 1024u) { return false; }
		if (reader.Position() + len > static_cast<U64>(reader.Size())) { return false; }
		outStr.Resize(len);
		if (len > 0)
		{
			reader.Read(outStr.Data(), len);
		}
		return true;
	}

	void WriteLenString(DataWriter& writer, StringView sv)
	{
		const U32 len = static_cast<U32>(sv.Size());
		writer.Write(len);
		if (len > 0)
		{
			writer.Write(sv.Data(), len);
		}
	}
}

// -----------------------------------------------------------------------------
// SaveData
// -----------------------------------------------------------------------------

void SaveData::SetBool(StringView key, bool value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Bool;
	U8 b = value ? 1u : 0u;
	WritePodToEntry(e.raw, b);
}

void SaveData::SetInt(StringView key, I64 value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Int;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetUInt(StringView key, U64 value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::UInt;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetFloat(StringView key, F32 value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Float;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetDouble(StringView key, F64 value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Double;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetString(StringView key, StringView value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::String;
	e.raw.Resize(value.Size());
	if (!value.Empty())
	{
		std::memcpy(e.raw.Data(), value.Data(), value.Size());
	}
}

void SaveData::SetVec2(StringView key, const Vector2& value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Vec2;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetVec3(StringView key, const Vector3& value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Vec3;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetVec4(StringView key, const Vector4& value)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Vec4;
	WritePodToEntry(e.raw, value);
}

void SaveData::SetBytes(StringView key, const void* data, U64 size)
{
	Entry& e = entries[String(key)];
	e.type = SaveValueType::Bytes;
	e.raw.Resize(size);
	if (size > 0 && data)
	{
		std::memcpy(e.raw.Data(), data, size);
	}
}

void SaveData::SetBytes(StringView key, const Vector<U8>& bytes)
{
	SetBytes(key, bytes.Data(), bytes.Size());
}

bool SaveData::GetBool(StringView key, bool fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Bool) { return fallback; }
	U8 b = 0;
	return ReadPodFromEntry(e->raw, b) ? (b != 0) : fallback;
}

I64 SaveData::GetInt(StringView key, I64 fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Int) { return fallback; }
	I64 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

U64 SaveData::GetUInt(StringView key, U64 fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::UInt) { return fallback; }
	U64 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

F32 SaveData::GetFloat(StringView key, F32 fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Float) { return fallback; }
	F32 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

F64 SaveData::GetDouble(StringView key, F64 fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Double) { return fallback; }
	F64 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

String SaveData::GetString(StringView key, StringView fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::String) { return String(fallback); }
	return String(reinterpret_cast<const C*>(e->raw.Data()), e->raw.Size());
}

Vector2 SaveData::GetVec2(StringView key, const Vector2& fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Vec2) { return fallback; }
	Vector2 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

Vector3 SaveData::GetVec3(StringView key, const Vector3& fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Vec3) { return fallback; }
	Vector3 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

Vector4 SaveData::GetVec4(StringView key, const Vector4& fallback) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Vec4) { return fallback; }
	Vector4 v = fallback;
	return ReadPodFromEntry(e->raw, v) ? v : fallback;
}

bool SaveData::GetBytes(StringView key, Vector<U8>& outBytes) const
{
	const Entry* e = entries.Get(String(key));
	if (!e || e->type != SaveValueType::Bytes) { return false; }
	outBytes = e->raw;
	return true;
}

bool SaveData::Has(StringView key) const { return entries.Contains(String(key)); }

SaveValueType SaveData::GetType(StringView key) const
{
	const Entry* e = entries.Get(String(key));
	return e ? e->type : SaveValueType::None;
}

bool SaveData::Remove(StringView key) { return entries.Remove(String(key)); }
void SaveData::Clear() { entries.Clear(); }
U64 SaveData::Count() const { return entries.Size(); }

Vector<String> SaveData::Keys() const
{
	Vector<String> out;
	out.Reserve(entries.Size());
	for (auto it = entries.begin(); it != entries.end(); ++it)
	{
		out.Push(it.GetKey());
	}
	std::sort(out.begin(), out.end());
	return out;
}

void SaveData::Serialize(DataWriter& writer) const
{
	const U32 count = static_cast<U32>(entries.Size());
	writer.Write(count);

	for (auto it = entries.begin(); it != entries.end(); ++it)
	{
		WriteLenString(writer, it.GetKey().View());
		const Entry& e = it.GetValue();
		writer.Write(static_cast<U8>(e.type));
		const U32 byteCount = static_cast<U32>(e.raw.Size());
		writer.Write(byteCount);
		if (byteCount > 0)
		{
			writer.Write(e.raw.Data(), byteCount);
		}
	}
}

bool SaveData::Deserialize(DataReader& reader)
{
	Clear();

	U32 count = 0;
	if (!SafeReadBytes(reader, &count, sizeof(count))) { return false; }
	if (count > 100000u) { return false; }

	for (U32 i = 0; i < count; ++i)
	{
		String key;
		if (!SafeReadString(reader, key)) { return false; }

		U8 rawType = 0;
		U32 byteCount = 0;
		if (!SafeReadBytes(reader, &rawType, sizeof(rawType))) { return false; }
		if (!SafeReadBytes(reader, &byteCount, sizeof(byteCount))) { return false; }
		if (byteCount > 32u * 1024u * 1024u) { return false; }

		Entry e{};
		e.type = static_cast<SaveValueType>(rawType);
		e.raw.Resize(byteCount);
		if (byteCount > 0 && !SafeReadBytes(reader, e.raw.Data(), byteCount))
		{
			return false;
		}
		entries[Move(key)] = Move(e);
	}
	return true;
}

// -----------------------------------------------------------------------------
// SaveSystem
// -----------------------------------------------------------------------------

SaveData SaveSystem::globalData{};
Vector<SaveSystem::CustomSection> SaveSystem::sections{};
U32 SaveSystem::gameVersion = 1;
F64 SaveSystem::playTimeSeconds = 0.0;

SaveData& SaveSystem::Data() { return globalData; }
void SaveSystem::ClearData() { globalData.Clear(); }

void SaveSystem::SetGameVersion(U32 version) { gameVersion = version; }
U32 SaveSystem::GameVersion() { return gameVersion; }

F64 SaveSystem::PlayTimeSeconds() { return playTimeSeconds; }
void SaveSystem::SetPlayTimeSeconds(F64 seconds) { playTimeSeconds = Math::Max(0.0, seconds); }
void SaveSystem::AccumulatePlayTime(F64 deltaSeconds)
{
	if (deltaSeconds > 0.0) { playTimeSeconds += deltaSeconds; }
}

void SaveSystem::RegisterSection(
	StringView sectionName,
	U32 sectionVersion,
	SaveSectionWriter onSave,
	SaveSectionReader onLoad,
	bool isProjectScoped)
{
	if (sectionName.Empty()) { return; }

	for (CustomSection& sec : sections)
	{
		if (sec.name == sectionName)
		{
			sec.version = sectionVersion;
			sec.writer = Move(onSave);
			sec.reader = Move(onLoad);
			sec.isProjectScoped = isProjectScoped;
			return;
		}
	}

	CustomSection sec{};
	sec.name = String(sectionName);
	sec.version = sectionVersion;
	sec.writer = Move(onSave);
	sec.reader = Move(onLoad);
	sec.isProjectScoped = isProjectScoped;
	sections.Push(Move(sec));
}

bool SaveSystem::UnregisterSection(StringView sectionName)
{
	for (U64 i = 0; i < sections.Size(); ++i)
	{
		if (sections[i].name == sectionName)
		{
			sections.Remove(i);
			return true;
		}
	}
	return false;
}

void SaveSystem::UnloadProjectSections()
{
	sections.RemoveAll([](const CustomSection& s) { return s.isProjectScoped; });
}

String SaveSystem::GetSlotVirtualPath(StringView slotName)
{
	return String(FORMAT, "user://saves/", slotName, ".nhsave");
}

bool SaveSystem::CaptureWorldSnapshot(Vector<U8>& outBytes)
{
	outBytes.Clear();
	Registry::SaveStateToMemory(outBytes);
	return !outBytes.Empty();
}

bool SaveSystem::RestoreWorldSnapshot(const Vector<U8>& bytes)
{
	if (bytes.Empty()) { return false; }
	Registry::ClearGameEntities();
	Registry::LoadStateFromMemory(bytes.Data(), bytes.Size());
	UI::RebuildZOrder();
	Registry::SnapshotPreviousTransforms();
	return true;
}

bool SaveSystem::Save(StringView slotName, const SaveOptions& options)
{
	if (!IsValidSlotName(slotName))
	{
		Logger::Error("SaveSystem::Save: invalid slot name '", slotName, "'");
		return false;
	}

	// Let the active scene write any scene-local state into SaveSystem::Data() before serialization
	std::shared_ptr<Scene> activeScene = SceneManager::GetActiveScene();
	if (activeScene)
	{
		activeScene->OnSave(globalData);
	}

	// Build payload first so we can compute an integrity checksum over it
	DataWriter payload;

	// 1. Metadata block
	const String sceneName = activeScene ? activeScene->Config().name : String("Untitled");
	const String scenePath = activeScene ? activeScene->FilePath() : String{};
	const String tilemapPath = activeScene ? activeScene->Config().tilemapPath : String{};
	const String displayName = options.displayName.Empty() ? String(slotName) : options.displayName;
	const U64 nowUnix = Time::SecondsSinceEpoch();

	U32 flags = SaveFlag_None;
	Vector<U8> worldBytes;
	if (options.captureWorldSnapshot)
	{
		CaptureWorldSnapshot(worldBytes);
		if (!worldBytes.Empty()) { flags |= SaveFlag_HasWorldSnapshot; }
	}
	if (globalData.Count() > 0 || (options.extraData && options.extraData->Count() > 0))
	{
		flags |= SaveFlag_HasCustomData;
	}
	if (!sections.Empty())
	{
		flags |= SaveFlag_HasSections;
	}

	WriteLenString(payload, slotName);
	WriteLenString(payload, displayName);
	WriteLenString(payload, sceneName);
	WriteLenString(payload, scenePath);
	WriteLenString(payload, tilemapPath);
	payload.Write(nowUnix);
	payload.Write(playTimeSeconds);
	payload.Write(gameVersion);
	payload.Write(flags);

	// 2. Global + optional extra key-value custom data
	if (options.extraData && options.extraData->Count() > 0)
	{
		SaveData merged = globalData;
		for (const String& k : options.extraData->Keys())
		{
			switch (options.extraData->GetType(k))
			{
			case SaveValueType::Bool:   merged.SetBool(k, options.extraData->GetBool(k)); break;
			case SaveValueType::Int:    merged.SetInt(k, options.extraData->GetInt(k)); break;
			case SaveValueType::UInt:   merged.SetUInt(k, options.extraData->GetUInt(k)); break;
			case SaveValueType::Float:  merged.SetFloat(k, options.extraData->GetFloat(k)); break;
			case SaveValueType::Double: merged.SetDouble(k, options.extraData->GetDouble(k)); break;
			case SaveValueType::String: merged.SetString(k, options.extraData->GetString(k)); break;
			case SaveValueType::Vec2:   merged.SetVec2(k, options.extraData->GetVec2(k)); break;
			case SaveValueType::Vec3:   merged.SetVec3(k, options.extraData->GetVec3(k)); break;
			case SaveValueType::Vec4:   merged.SetVec4(k, options.extraData->GetVec4(k)); break;
			case SaveValueType::Bytes:
			{
				Vector<U8> b;
				if (options.extraData->GetBytes(k, b)) { merged.SetBytes(k, b); }
				break;
			}
			default: break;
			}
		}
		merged.Serialize(payload);
	}
	else
	{
		globalData.Serialize(payload);
	}

	// 3. World entity snapshot
	const U32 worldSize = static_cast<U32>(worldBytes.Size());
	payload.Write(worldSize);
	if (worldSize > 0)
	{
		payload.Write(worldBytes.Data(), worldSize);
	}

	// 4. Custom binary sections
	const U32 sectionCount = static_cast<U32>(sections.Size());
	payload.Write(sectionCount);
	for (const CustomSection& sec : sections)
	{
		DataWriter secWriter;
		if (sec.writer)
		{
			sec.writer(secWriter);
		}
		WriteLenString(payload, sec.name.View());
		payload.Write(sec.version);
		const U32 secSize = static_cast<U32>(secWriter.Size());
		payload.Write(secSize);
		if (secSize > 0)
		{
			payload.Write(secWriter.Data(), secSize);
		}
	}

	// Assemble final file: [Magic][FormatVersion][Checksum][Payload]
	const U64 checksum = Hashing::FNV1a64(payload.Data(), payload.Size());
	DataWriter finalFile;
	finalFile.Write(SaveFileMagic);
	finalFile.Write(SaveFormatVersion);
	finalFile.Write(checksum);
	finalFile.Append(payload);

	const String targetVirtual = GetSlotVirtualPath(slotName);
	const String tempVirtual = targetVirtual + ".tmp";
	const Path targetPhys = FileIO::ResolvePath(targetVirtual);
	if (targetPhys.Empty())
	{
		Logger::Error("SaveSystem::Save: failed to resolve save path '", targetVirtual, "'");
		return false;
	}
	if (targetPhys.HasParentPath())
	{
		FileSystem::CreateDirectories(targetPhys.ParentPath());
	}

	// Write to temp file first for crash safety
	if (!FileIO::WriteFileSync(tempVirtual, finalFile.Data(), finalFile.Size()))
	{
		Logger::Error("SaveSystem::Save: failed writing temporary save '", tempVirtual, "'");
		return false;
	}

	const Path tempPhys = FileIO::ResolvePath(tempVirtual);
	if (options.createBackup && FileSystem::IsFile(targetPhys))
	{
		const Path bakPhys = FileIO::ResolvePath(targetVirtual + ".bak");
		FileSystem::Copy(targetPhys, bakPhys, true);
	}

	if (!FileSystem::Copy(tempPhys, targetPhys, true))
	{
		Logger::Error("SaveSystem::Save: failed committing save file '", targetVirtual, "'");
		FileIO::DeleteFile(tempVirtual);
		return false;
	}
	FileIO::DeleteFile(tempVirtual);

	Logger::Trace("SaveSystem: saved slot '", slotName, "' (", finalFile.Size(), " bytes, scene '", sceneName, "')");
	Events::EmplaceEmit<GameSavedEvent>(String(slotName), sceneName);
	return true;
}

bool SaveSystem::ReadFullSaveFile(StringView slotName, LoadedSavePayload& outPayload)
{
	if (!IsValidSlotName(slotName)) { return false; }

	const String virtualPath = GetSlotVirtualPath(slotName);
	FileData fileData = FileIO::ReadFileSync(virtualPath);
	if (!fileData.buffer || fileData.dataSize < sizeof(U32) * 2 + sizeof(U64))
	{
		FileIO::FreeData(fileData);
		return false;
	}

	DataReader reader(fileData);
	U32 magic = 0;
	U32 formatVer = 0;
	U64 storedChecksum = 0;

	if (!SafeReadBytes(reader, &magic, sizeof(magic)) ||
		!SafeReadBytes(reader, &formatVer, sizeof(formatVer)) ||
		!SafeReadBytes(reader, &storedChecksum, sizeof(storedChecksum)))
	{
		FileIO::FreeData(fileData);
		return false;
	}

	if (magic != SaveFileMagic || formatVer == 0 || formatVer > SaveFormatVersion)
	{
		Logger::Error("SaveSystem: invalid or unsupported save header in '", slotName, "'");
		FileIO::FreeData(fileData);
		return false;
	}

	const U64 payloadOffset = reader.Position();
	const U64 payloadSize = static_cast<U64>(reader.Size()) - payloadOffset;
	const U64 actualChecksum = Hashing::FNV1a64(reader.Data() + payloadOffset, payloadSize);
	if (actualChecksum != storedChecksum)
	{
		Logger::Error("SaveSystem: checksum mismatch in save slot '", slotName, "' (corrupted file)");
		FileIO::FreeData(fileData);
		return false;
	}

	LoadedSavePayload payload{};
	payload.info.formatVersion = formatVer;

	U32 flags = 0;
	if (!SafeReadString(reader, payload.info.slotName) ||
		!SafeReadString(reader, payload.info.displayName) ||
		!SafeReadString(reader, payload.info.sceneName) ||
		!SafeReadString(reader, payload.info.scenePath) ||
		!SafeReadString(reader, payload.tilemapPath) ||
		!SafeReadBytes(reader, &payload.info.timestampUnix, sizeof(payload.info.timestampUnix)) ||
		!SafeReadBytes(reader, &payload.info.playTimeSeconds, sizeof(payload.info.playTimeSeconds)) ||
		!SafeReadBytes(reader, &payload.info.gameVersion, sizeof(payload.info.gameVersion)) ||
		!SafeReadBytes(reader, &flags, sizeof(flags)))
	{
		FileIO::FreeData(fileData);
		return false;
	}

	payload.info.hasWorldSnapshot = (flags & SaveFlag_HasWorldSnapshot) != 0;

	// Custom key-value data
	if (!payload.customData.Deserialize(reader))
	{
		FileIO::FreeData(fileData);
		return false;
	}

	// World snapshot
	U32 worldSize = 0;
	if (!SafeReadBytes(reader, &worldSize, sizeof(worldSize)))
	{
		FileIO::FreeData(fileData);
		return false;
	}
	if (worldSize > 0)
	{
		payload.worldSnapshot.Resize(worldSize);
		if (!SafeReadBytes(reader, payload.worldSnapshot.Data(), worldSize))
		{
			FileIO::FreeData(fileData);
			return false;
		}
	}

	// Custom sections
	U32 sectionCount = 0;
	if (!SafeReadBytes(reader, &sectionCount, sizeof(sectionCount)))
	{
		FileIO::FreeData(fileData);
		return false;
	}
	if (sectionCount > 1024u)
	{
		FileIO::FreeData(fileData);
		return false;
	}

	for (U32 i = 0; i < sectionCount; ++i)
	{
		String secName;
		U32 secVer = 0;
		U32 secSize = 0;
		if (!SafeReadString(reader, secName) ||
			!SafeReadBytes(reader, &secVer, sizeof(secVer)) ||
			!SafeReadBytes(reader, &secSize, sizeof(secSize)))
		{
			FileIO::FreeData(fileData);
			return false;
		}
		Vector<U8> secBytes(secSize, 0);
		if (secSize > 0 && !SafeReadBytes(reader, secBytes.Data(), secSize))
		{
			FileIO::FreeData(fileData);
			return false;
		}
		payload.customSections.Push({ Move(secName), { secVer, Move(secBytes) } });
	}

	FileIO::FreeData(fileData);
	payload.info.valid = true;
	outPayload = Move(payload);
	return true;
}

bool SaveSystem::ApplyLoadedPayload(LoadedSavePayload&& payload, bool restoreWorldSnapshot, bool restoreCustomData)
{
	if (restoreCustomData)
	{
		globalData = Move(payload.customData);
	}
	playTimeSeconds = payload.info.playTimeSeconds;

	// Resolve scene path
	String scenePath = payload.info.scenePath;
	if (scenePath.Empty() && !payload.info.sceneName.Empty())
	{
		scenePath = SceneManager::ResolveScenePath(payload.info.sceneName);
	}

	const bool applySnapshot = restoreWorldSnapshot && !payload.worldSnapshot.Empty();
	if (!scenePath.Empty())
	{
		if (applySnapshot)
		{
			SceneManager::LoadSceneWithSnapshot(scenePath, payload.worldSnapshot);
		}
		else
		{
			SceneManager::LoadScene(scenePath);
		}
	}
	else if (applySnapshot)
	{
		RestoreWorldSnapshot(payload.worldSnapshot);
	}

	// Invoke registered custom section loaders
	for (auto& secEntry : payload.customSections)
	{
		const String& secName = secEntry.first;
		const U32 secVer = secEntry.second.first;
		Vector<U8>& secBytes = secEntry.second.second;

		for (const CustomSection& registered : sections)
		{
			if (registered.name == secName && registered.reader)
			{
				DataReader secReader(secBytes.Data(), secBytes.Size());
				registered.reader(secReader, secVer);
				break;
			}
		}
	}

	if (std::shared_ptr<Scene> active = SceneManager::GetActiveScene())
	{
		active->OnLoad(globalData);
	}

	Logger::Trace("SaveSystem: loaded slot '", payload.info.slotName, "' (scene '", payload.info.sceneName, "')");
	Events::EmplaceEmit<GameLoadedEvent>(payload.info.slotName, payload.info.sceneName);
	return true;
}

bool SaveSystem::Load(StringView slotName, const LoadOptions& options)
{
	LoadedSavePayload payload{};
	if (!ReadFullSaveFile(slotName, payload))
	{
		Logger::Warn("SaveSystem::Load: failed to read save slot '", slotName, "'");
		return false;
	}

	if (options.useTransition && SceneManager::CurrentState() == EngineState::Playing)
	{
		SceneTransitionConfig trCfg = options.useCustomTransition
			? options.transition
			: SceneManager::GetDefaultTransition();

		if (trCfg.type != TransitionType::None)
		{
			auto sharedPayload = std::make_shared<LoadedSavePayload>(Move(payload));
			const bool restoreWorld = options.restoreWorldSnapshot;
			const bool restoreCustom = options.restoreCustomData;

			SceneManager::PlayOverlayTransition(trCfg, [sharedPayload, restoreWorld, restoreCustom]() {
				ApplyLoadedPayload(Move(*sharedPayload), restoreWorld, restoreCustom);
			});
			return true;
		}
	}

	return ApplyLoadedPayload(Move(payload), options.restoreWorldSnapshot, options.restoreCustomData);
}

bool SaveSystem::QuickSave(StringView displayName)
{
	SaveOptions opts{};
	opts.displayName = String(displayName);
	return Save("quicksave", opts);
}

bool SaveSystem::QuickLoad(bool useTransition)
{
	LoadOptions opts{};
	opts.useTransition = useTransition;
	return Load("quicksave", opts);
}

bool SaveSystem::AutoSave(StringView displayName)
{
	SaveOptions opts{};
	opts.displayName = String(displayName);
	return Save("autosave", opts);
}

bool SaveSystem::SlotExists(StringView slotName)
{
	if (!IsValidSlotName(slotName)) { return false; }
	Path phys = FileIO::ResolvePath(GetSlotVirtualPath(slotName));
	return !phys.Empty() && FileSystem::IsFile(phys);
}

bool SaveSystem::ReadSlotInfo(StringView slotName, SaveSlotInfo& outInfo)
{
	outInfo = {};
	if (!IsValidSlotName(slotName)) { return false; }

	const String virtualPath = GetSlotVirtualPath(slotName);
	FileData fileData = FileIO::ReadFileSync(virtualPath);
	if (!fileData.buffer || fileData.dataSize < sizeof(U32) * 2 + sizeof(U64))
	{
		FileIO::FreeData(fileData);
		return false;
	}

	DataReader reader(fileData);
	U32 magic = 0;
	U32 formatVer = 0;
	U64 storedChecksum = 0;
	if (!SafeReadBytes(reader, &magic, sizeof(magic)) ||
		!SafeReadBytes(reader, &formatVer, sizeof(formatVer)) ||
		!SafeReadBytes(reader, &storedChecksum, sizeof(storedChecksum)) ||
		magic != SaveFileMagic || formatVer == 0 || formatVer > SaveFormatVersion)
	{
		FileIO::FreeData(fileData);
		return false;
	}

	String tilemapPath;
	U32 flags = 0;
	SaveSlotInfo info{};
	info.formatVersion = formatVer;

	const bool ok =
		SafeReadString(reader, info.slotName) &&
		SafeReadString(reader, info.displayName) &&
		SafeReadString(reader, info.sceneName) &&
		SafeReadString(reader, info.scenePath) &&
		SafeReadString(reader, tilemapPath) &&
		SafeReadBytes(reader, &info.timestampUnix, sizeof(info.timestampUnix)) &&
		SafeReadBytes(reader, &info.playTimeSeconds, sizeof(info.playTimeSeconds)) &&
		SafeReadBytes(reader, &info.gameVersion, sizeof(info.gameVersion)) &&
		SafeReadBytes(reader, &flags, sizeof(flags));

	FileIO::FreeData(fileData);
	if (!ok) { return false; }

	info.hasWorldSnapshot = (flags & SaveFlag_HasWorldSnapshot) != 0;
	info.valid = true;
	outInfo = Move(info);
	return true;
}

Vector<SaveSlotInfo> SaveSystem::ListSlots()
{
	Vector<SaveSlotInfo> slots;
	Path savesDir = FileIO::ResolvePath("user://saves");
	if (savesDir.Empty() || !FileSystem::IsDirectory(savesDir)) { return slots; }

	for (const DirectoryEntry& entry : FileSystem::ListDirectory(savesDir))
	{
		if (!entry.isRegularFile || entry.path.ExtensionView() != ".nhsave") { continue; }
		String stem(entry.path.StemView());
		SaveSlotInfo info{};
		if (ReadSlotInfo(stem, info))
		{
			slots.Push(Move(info));
		}
	}

	// Most recently saved first
	std::sort(slots.begin(), slots.end(), [](const SaveSlotInfo& a, const SaveSlotInfo& b) {
		if (a.timestampUnix != b.timestampUnix) { return a.timestampUnix > b.timestampUnix; }
		return a.slotName < b.slotName;
	});

	return slots;
}

bool SaveSystem::DeleteSlot(StringView slotName)
{
	if (!IsValidSlotName(slotName)) { return false; }
	const String vpath = GetSlotVirtualPath(slotName);
	FileIO::DeleteFile(vpath + ".bak");
	return FileIO::DeleteFile(vpath);
}
