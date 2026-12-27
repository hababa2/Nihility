#include "GameModule.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Platform/WindowsInclude.hpp"

bool LoadGameModule(const Path& sourceDllPath, LoadedGameModule& outModule, bool shadowCopy)
{
	if (outModule.IsLoaded())
	{
		UnloadGameModule(outModule);
	}

	if (sourceDllPath.Empty() || !FileSystem::IsFile(sourceDllPath))
	{
		Logger::Warn("GameModule: DLL not found at '", sourceDllPath, "'");
		return false;
	}

	Path loadPath = sourceDllPath;
	Path shadowPath;

	if (shadowCopy)
	{
		Path cacheDir = FileIO::ResolvePath("cache://modules");
		FileSystem::CreateDirectories(cacheDir);

		++outModule.generation;
		shadowPath = cacheDir / String(FORMAT, sourceDllPath.StemView(), "_", outModule.generation, ".dll");
		shadowPath.MakePreferred();

		if (!FileSystem::Copy(sourceDllPath, shadowPath, true))
		{
			Logger::Error("GameModule: failed to shadow-copy DLL '", sourceDllPath, "' -> '", shadowPath, "'");
			return false;
		}
		loadPath = shadowPath;
	}

	WString loadWide = loadPath.ToWide();
	HMODULE handle = LoadLibraryW(loadWide.CStr());
	if (!handle)
	{
		Logger::Error("GameModule: LoadLibraryW failed for '", loadPath, "' (Win32 error ", GetLastError(), ")");
		return false;
	}

	QueryGameModuleFn queryFn = reinterpret_cast<QueryGameModuleFn>(GetProcAddress(handle, QueryGameModuleSymbol));
	if (!queryFn)
	{
		Logger::Error("GameModule: '", sourceDllPath, "' does not export ", QueryGameModuleSymbol);
		FreeLibrary(handle);
		return false;
	}

	GameModuleAPI api{};
	if (!queryFn(&api))
	{
		Logger::Error("GameModule: ABI version mismatch for '", sourceDllPath, "'");
		FreeLibrary(handle);
		return false;
	}

	outModule.nativeHandle = handle;
	outModule.shadowCopyPath = Move(shadowPath);
	outModule.api = api;

	if (outModule.api.OnModuleLoad) { outModule.api.OnModuleLoad(); }
	return true;
}

void UnloadGameModule(LoadedGameModule& module)
{
	if (!module.IsLoaded()) { return; }

	if (module.api.OnModuleUnload)
	{
		module.api.OnModuleUnload();
	}

	FreeLibrary(static_cast<HMODULE>(module.nativeHandle));

	if (!module.shadowCopyPath.Empty())
	{
		FileSystem::Remove(module.shadowCopyPath);
	}

	module.nativeHandle = nullptr;
	module.shadowCopyPath.Clear();
	module.api = {};
}