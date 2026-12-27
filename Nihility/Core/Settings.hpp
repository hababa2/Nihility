#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

enum class SettingValueType : U8
{
	Bool = 0,
	Int = 1,
	Float = 2,
	String = 3
};

struct CustomSettingValue
{
	SettingValueType type = SettingValueType::Int;
	union
	{
		bool boolVal;
		I64 intVal;
		F64 floatVal;
	};
	String stringVal;

	CustomSettingValue() noexcept : type(SettingValueType::Int), intVal(0) {}
};

struct SettingsData
{
	//Engine

	F64 targetFrametime = 1.0 / 120.0;
	F64 targetSuspendedFrametime = 1.0 / 30.0;

	//Window

	U32 windowWidth = 0;
	U32 windowHeight = 0;
	U32 windowWidthSmall = 800;
	U32 windowHeightSmall = 600;
	U32 windowPositionX = 0;
	U32 windowPositionY = 0;
	U32 windowPositionXSmall = 320;
	U32 windowPositionYSmall = 180;
	bool fullscreen = false;
	bool cursorConstrained = false;
	bool cursorLocked = false;
	bool cursorShowing = true;
	U32 dpi = 0;

	//Graphics

	bool vSync = false;

	//Audio

	U16 channelCount = 2;
	F32 masterVolume = 1.0f;
	bool unfocusedAudio = false;
	bool doppler = false;
};

class NH_API Settings
{
public:
	static constexpr U32 MinFramerateCap = 60;
	static constexpr U32 MaxFramerateCap = 240;
	static constexpr U32 DefaultFramerateCap = 120;

	static F64 TargetFrametime();
	static U32 TargetFramerate();
	static void SetTargetFramerate(U32 fps);
	static F64 TargetSuspendedFrametime();
	static U32 WindowWidth();
	static U32 WindowHeight();
	static U32 WindowWidthSmall();
	static U32 WindowHeightSmall();
	static U32 WindowPositionX();
	static U32 WindowPositionY();
	static U32 WindowPositionXSmall();
	static U32 WindowPositionYSmall();
	static bool Fullscreen();
	static bool CursorConstrained();
	static bool CursorLocked();
	static bool CursorShowing();
	static U32 Dpi();
	static bool VSync();
	static U16 ChannelCount();
	static F32 MasterVolume();
	static bool UnfocusedAudio();
	static bool Doppler();

	static void SetBool(StringView key, bool value);
	static void SetInt(StringView key, I64 value);
	static void SetFloat(StringView key, F64 value);
	static void SetString(StringView key, StringView value);

	static bool GetBool(StringView key, bool defaultValue = false);
	static I64 GetInt(StringView key, I64 defaultValue = 0);
	static F64 GetFloat(StringView key, F64 defaultValue = 0.0);
	static String GetString(StringView key, StringView defaultValue = {});

	static bool HasCustom(StringView key);
	static bool RemoveCustom(StringView key);
	static void ClearCustom();
	static void Save();

private:
	static bool Initialize();
	static void Shutdown();

	static SettingsData data;
	static Hashmap<String, CustomSettingValue> customSettings;

	friend class Nihility;
	friend class Platform;
	friend class Input;

	STATIC_CLASS(Settings);
};