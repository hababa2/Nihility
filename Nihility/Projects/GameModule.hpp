#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"

#ifdef NH_GAME_EXPORTS
#define NH_GAME_API extern "C" __declspec(dllexport)
#else
#define NH_GAME_API extern "C"
#endif

#ifdef NH_DEBUG
inline constexpr U32 GameModuleAbiVersion = 0x80000002u;
#else
inline constexpr U32 GameModuleAbiVersion = 0x00000002u;
#endif

struct GameModuleAPI
{
	U32 abiVersion = GameModuleAbiVersion;
	const C* moduleName = nullptr;

	void (*OnModuleLoad)() = nullptr;
	void (*OnModuleUnload)() = nullptr;

	void (*OnGameStart)() = nullptr;
	void (*OnGameUpdate)() = nullptr;
	void (*OnGameStop)() = nullptr;
};

using QueryGameModuleFn = bool (*)(GameModuleAPI* outApi);
inline constexpr const C* QueryGameModuleSymbol = "NihilityQueryGameModule";

struct LoadedGameModule
{
	void* nativeHandle = nullptr;
	Path shadowCopyPath;
	GameModuleAPI api{};
	U64 generation = 0;

	bool IsLoaded() const { return nativeHandle != nullptr; }
};

bool LoadGameModule(const Path& sourceDllPath, LoadedGameModule& outModule, bool shadowCopy = true);
void UnloadGameModule(LoadedGameModule& module);