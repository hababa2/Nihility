#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"

#include <thread>
#include <atomic>
#include <shared_mutex>

#undef DeleteFile

enum class MountPoint : U32
{
	Engine = 0,
	ProjectRoot,
	Assets,
	Config,
	Cache,
	User,
	Count
};

struct FileData
{
	C* buffer;
	U64 dataSize;
	U64 bufferSize;
	U32 threadId;
};

using FileIOCallback = Function<void(FileData&, void*)>;

constexpr U64 SectorSize = 4096;
constexpr U32 MainThread = U32_MAX;

class NH_API FileIO
{
	struct PrefixEntry
	{
		StringView prefix;
		MountPoint mount;
	};

public:
	static bool ReadFileAsync(StringView virtualPath, FileIOCallback callback, void* userData = nullptr);
	static bool ReadPartialFileAsync(StringView virtualPath, U64 offset, U64 readSize, FileIOCallback callback, void* userData);
	static bool WriteFileAsync(StringView virtualPath, const void* buffer, U64 size, U64 offset = 0, FileIOCallback callback = nullptr, void* userData = nullptr);
	static FileData ReadFileSync(StringView virtualPath);
	static FileData ReadPartialFileSync(StringView virtualPath, U64 offset, U64 readSize);
	static bool WriteFileSync(StringView virtualPath, const void* buffer, U64 size, U64 offset = 0);

	static Vector<String> GetSavedLevels();

	static Path ResolvePath(const StringView& virtualPath);
	static String ToAssetKey(StringView path);
	static Path GetExecutableDirectory();

	static bool DeleteFile(StringView virtualPath);
	static void FreeData(const FileData& data);
	static void WaitForAllIO();

private:
	static bool Initialize(StringView appName, const Path& engineRootOverride = {});
	static void Shutdown();

	static void MountProject(const Path& rootDir, const Path& assetDir, const Path& configDir, const Path& cacheDir);
	static void UnmountProject();

	static Path StripTrailingSeparators(Path p);
	static bool IsSubpathSafe(const Path& root, const Path& resolved);
	static Path GetUserConfigRoot(const String& appName);
	static Path DetectEngineRoot();

	static void WorkerLoop();

	static constexpr inline const PrefixEntry kPrefixes[] = {
		{ "engine://",  MountPoint::Engine },
		{ "project://", MountPoint::ProjectRoot },
		{ "assets://",  MountPoint::Assets },
		{ "config://",  MountPoint::Config },
		{ "cache://",   MountPoint::Cache },
		{ "user://",    MountPoint::User },
	};

	static void* hCompletionPort;
	static std::thread workerThread;
	static std::atomic<bool> running;
	static std::atomic<U32> inFlightCount;

	static Array<Path, (size_t)MountPoint::Count> mounts;
	static std::shared_mutex mountMutex;

	friend class Nihility;
	friend class ProjectManager;
	friend struct IORequest;

	STATIC_CLASS(FileIO);
};