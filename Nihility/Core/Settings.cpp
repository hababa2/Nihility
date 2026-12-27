#include "Settings.hpp"

#include "Core/Logger.hpp"
#include "Core/Containers.hpp"
#include "Core/DataReader.hpp"
#include "Core/DataWriter.hpp"
#include "Core/File.hpp"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr U32 CustomSettingsMagic = 0x5343484Eu; // "NHCS"
	constexpr U32 CustomSettingsVersion = 1u;
}

SettingsData Settings::data = {};
Hashmap<String, CustomSettingValue> Settings::customSettings{};

bool Settings::Initialize()
{
	Logger::Trace("Initializing Settings...");

	customSettings.Clear();
	FileData fileData = FileIO::ReadFileSync("user://settings.cfg");

	if (fileData.buffer && fileData.dataSize >= sizeof(SettingsData))
	{
		memcpy(&data, fileData.buffer, sizeof(SettingsData));

		if (fileData.dataSize > sizeof(SettingsData) + sizeof(U32) * 3)
		{
			DataReader reader(fileData);
			reader.SeekFromStart(sizeof(SettingsData));

			U32 magic = 0;
			U32 version = 0;
			U32 count = 0;
			reader.Read(magic);
			reader.Read(version);
			reader.Read(count);

			if (magic == CustomSettingsMagic && version == CustomSettingsVersion)
			{
				for (U32 i = 0; i < count && reader.Position() < (U64)reader.Size(); ++i)
				{
					String key;
					U8 rawType = 0;
					reader.Read(key);
					reader.Read(rawType);

					CustomSettingValue val{};
					val.type = static_cast<SettingValueType>(rawType);
					switch (val.type)
					{
					case SettingValueType::Bool:   reader.Read(val.boolVal); break;
					case SettingValueType::Int:    reader.Read(val.intVal); break;
					case SettingValueType::Float:  reader.Read(val.floatVal); break;
					case SettingValueType::String: reader.Read(val.stringVal); break;
					default: break;
					}

					if (!key.Empty())
					{
						customSettings[Move(key)] = Move(val);
					}
				}
			}
		}
	}

	FileIO::FreeData(fileData);

	if (data.targetFrametime <= 0.0)
	{
		data.targetFrametime = 1.0 / static_cast<F64>(DefaultFramerateCap);
	}
	else
	{
		const U32 loadedFps = static_cast<U32>(std::llround(1.0 / data.targetFrametime));
		SetTargetFramerate(loadedFps);
	}

	if (data.targetSuspendedFrametime <= 0.0)
	{
		data.targetSuspendedFrametime = 1.0 / 30.0;
	}

	return true;
}

void Settings::Save()
{
	DataWriter writer;
	writer.Write(&data, sizeof(SettingsData));

	if (!customSettings.Empty())
	{
		writer.Write(CustomSettingsMagic);
		writer.Write(CustomSettingsVersion);
		U32 count = static_cast<U32>(customSettings.Size());
		writer.Write(count);

		for (const auto& [key, val] : customSettings)
		{
			writer.Write(key);
			U8 rawType = static_cast<U8>(val.type);
			writer.Write(rawType);

			switch (val.type)
			{
			case SettingValueType::Bool:   writer.Write(val.boolVal); break;
			case SettingValueType::Int:    writer.Write(val.intVal); break;
			case SettingValueType::Float:  writer.Write(val.floatVal); break;
			case SettingValueType::String: writer.Write(val.stringVal); break;
			}
		}
	}

	FileIO::WriteFileSync("user://settings.cfg", writer.Data(), writer.Size());
}

void Settings::Shutdown()
{
	Logger::Trace("Shutting Down Settings...");
	Save();
}

void Settings::SetBool(StringView key, bool value)
{
	if (key.Empty()) { return; }
	CustomSettingValue entry{};
	entry.type = SettingValueType::Bool;
	entry.boolVal = value;
	customSettings[String(key)] = Move(entry);
}

void Settings::SetInt(StringView key, I64 value)
{
	if (key.Empty()) { return; }
	CustomSettingValue entry{};
	entry.type = SettingValueType::Int;
	entry.intVal = value;
	customSettings[String(key)] = Move(entry);
}

void Settings::SetFloat(StringView key, F64 value)
{
	if (key.Empty()) { return; }
	CustomSettingValue entry{};
	entry.type = SettingValueType::Float;
	entry.floatVal = value;
	customSettings[String(key)] = Move(entry);
}

void Settings::SetString(StringView key, StringView value)
{
	if (key.Empty()) { return; }
	CustomSettingValue entry{};
	entry.type = SettingValueType::String;
	entry.stringVal = String(value);
	customSettings[String(key)] = Move(entry);
}

bool Settings::GetBool(StringView key, bool defaultValue)
{
	const CustomSettingValue* found = customSettings.Get(String(key));
	if (!found || found->type != SettingValueType::Bool) { return defaultValue; }
	return found->boolVal;
}

I64 Settings::GetInt(StringView key, I64 defaultValue)
{
	const CustomSettingValue* found = customSettings.Get(String(key));
	if (!found || found->type != SettingValueType::Int) { return defaultValue; }
	return found->intVal;
}

F64 Settings::GetFloat(StringView key, F64 defaultValue)
{
	const CustomSettingValue* found = customSettings.Get(String(key));
	if (!found || found->type != SettingValueType::Float) { return defaultValue; }
	return found->floatVal;
}

String Settings::GetString(StringView key, StringView defaultValue)
{
	const CustomSettingValue* found = customSettings.Get(String(key));
	if (!found || found->type != SettingValueType::String) { return String(defaultValue); }
	return found->stringVal;
}

bool Settings::HasCustom(StringView key)
{
	return customSettings.Contains(String(key));
}

bool Settings::RemoveCustom(StringView key)
{
	return customSettings.Remove(String(key));
}

void Settings::ClearCustom()
{
	customSettings.Clear();
}

F64 Settings::TargetFrametime()
{
	return data.targetFrametime;
}

U32 Settings::TargetFramerate()
{
	if (data.targetFrametime <= 0.0) { return DefaultFramerateCap; }
	const U32 fps = static_cast<U32>(std::llround(1.0 / data.targetFrametime));
	return std::clamp(fps, MinFramerateCap, MaxFramerateCap);
}

void Settings::SetTargetFramerate(U32 fps)
{
	const U32 clamped = std::clamp(fps, MinFramerateCap, MaxFramerateCap);
	data.targetFrametime = 1.0 / static_cast<F64>(clamped);
}

F64 Settings::TargetSuspendedFrametime()
{
	return data.targetSuspendedFrametime;
}

U32 Settings::WindowWidth()
{
	return data.windowWidth;
}

U32 Settings::WindowHeight()
{
	return data.windowHeight;
}

U32 Settings::WindowWidthSmall()
{
	return data.windowWidthSmall;
}

U32 Settings::WindowHeightSmall()
{
	return data.windowHeightSmall;
}

U32 Settings::WindowPositionX()
{
	return data.windowPositionX;
}

U32 Settings::WindowPositionY()
{
	return data.windowPositionY;
}

U32 Settings::WindowPositionXSmall()
{
	return data.windowPositionXSmall;
}

U32 Settings::WindowPositionYSmall()
{
	return data.windowPositionYSmall;
}

bool Settings::Fullscreen()
{
	return data.fullscreen;
}

bool Settings::CursorConstrained()
{
	return data.cursorConstrained;
}

bool Settings::CursorLocked()
{
	return data.cursorLocked;
}

bool Settings::CursorShowing()
{
	return data.cursorShowing;
}

U32 Settings::Dpi()
{
	return data.dpi;
}

bool Settings::VSync()
{
	return data.vSync;
}

U16 Settings::ChannelCount()
{
	return data.channelCount;
}

F32 Settings::MasterVolume()
{
	return data.masterVolume;
}

bool Settings::UnfocusedAudio()
{
	return data.unfocusedAudio;
}

bool Settings::Doppler()
{
	return data.doppler;
}