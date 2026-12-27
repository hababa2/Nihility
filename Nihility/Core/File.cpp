#include "File.hpp"

#include "Nihility.hpp"
#include "Projects/Project.hpp"

#include "Containers/Pool.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Core/Logger.hpp"

#include "enkiTS/TaskScheduler.h"

#include <cstdlib>
#include <cstring>

HANDLE FileIO::hCompletionPort = nullptr;
std::thread FileIO::workerThread;
std::atomic<bool> FileIO::running{ true };
std::atomic<U32> FileIO::inFlightCount{ 0 };

Array<Path, (size_t)MountPoint::Count> FileIO::mounts{};
std::shared_mutex FileIO::mountMutex;

enum class IOOperation { READ, WRITE };

struct IORequest : public OVERLAPPED, public enki::ITaskSet
{
	IOOperation opType{ IOOperation::READ };
	C* buffer{ nullptr };
	U64 dataOffset{ 0 };
	U64 dataSize{ 0 };
	U64 bytesToTransfer{ 0 };
	U64 bytesTransferred{ 0 };
	void* userData{ nullptr };
	HANDLE fileHandle{ INVALID_HANDLE_VALUE };

	FileIOCallback onComplete{ nullptr };

	void Reset()
	{
		Internal = 0;
		InternalHigh = 0;
		Offset = 0;
		OffsetHigh = 0;
		hEvent = nullptr;

		m_SetSize = 1;

		opType = IOOperation::READ;
		buffer = nullptr;
		dataOffset = 0;
		dataSize = 0;
		bytesToTransfer = 0;
		bytesTransferred = 0;
		userData = nullptr;
		fileHandle = INVALID_HANDLE_VALUE;
		onComplete = nullptr;
	}

	void ExecuteRange(enki::TaskSetPartition range, U32 threadnum) override;
};

static LockFreePool<IORequest, 256> requestPool;

void IORequest::ExecuteRange(enki::TaskSetPartition range, U32 threadnum)
{
	if (opType == IOOperation::READ && buffer != nullptr)
	{
		if (dataOffset > 0 && dataSize > 0)
		{
			std::memmove(buffer, buffer + dataOffset, dataSize);
		}

		if (bytesToTransfer > dataSize)
		{
			std::memset(buffer + dataSize, 0, bytesToTransfer - dataSize);
		}
	}

	if (fileHandle != INVALID_HANDLE_VALUE && fileHandle != nullptr)
	{
		CloseHandle(fileHandle);
		fileHandle = INVALID_HANDLE_VALUE;
	}

	if (onComplete)
	{
		FileData data;
		data.buffer = buffer;
		data.dataSize = dataSize;
		data.bufferSize = bytesToTransfer;
		data.threadId = threadnum;

		onComplete(data, userData);
	}
	else if (buffer != nullptr)
	{
		Memory::FreeAligned(buffer);
	}

	onComplete = nullptr;

	PostQueuedCompletionStatus(FileIO::hCompletionPort, 0, (ULONG_PTR)this, (LPOVERLAPPED)1);
}

bool FileIO::Initialize(StringView appName, const Path& engineRootOverride)
{
	Logger::Trace("Initializing File System...");

	{
		std::unique_lock lock(mountMutex);

		Path resolvedEngineRoot = engineRootOverride.Empty() ? DetectEngineRoot() : engineRootOverride;
		Path canonicalEngine = FileSystem::WeaklyCanonical(resolvedEngineRoot);
		mounts[(U64)MountPoint::Engine] = StripTrailingSeparators(canonicalEngine.Empty() ? resolvedEngineRoot : canonicalEngine);

		String safeAppName = appName.Empty() ? String("Nihility") : String(appName);
		Path userRoot = StripTrailingSeparators(GetUserConfigRoot(safeAppName));
		FileSystem::CreateDirectories(userRoot);
		mounts[(U64)MountPoint::User] = userRoot;

		Logger::Trace("FileIO engine:// -> ", mounts[(U64)MountPoint::Engine]);
		Logger::Trace("FileIO user://   -> ", mounts[(U64)MountPoint::User]);
	}

	hCompletionPort = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
	if (!hCompletionPort)
	{
		Logger::Error("FileIO: failed to create IO completion port (Win32 error ", GetLastError(), ")");
		return false;
	}

	inFlightCount.store(0, std::memory_order_relaxed);
	running.store(true, std::memory_order_release);
	workerThread = std::thread(WorkerLoop);

	return true;
}

void FileIO::WaitForAllIO()
{
	while (inFlightCount.load(std::memory_order_acquire) > 0)
	{
		std::this_thread::yield();
	}
}

void FileIO::Shutdown()
{
	Logger::Trace("Shutting Down File System...");

	WaitForAllIO();

	running.store(false, std::memory_order_release);
	if (hCompletionPort)
	{
		PostQueuedCompletionStatus(hCompletionPort, 0, 0, nullptr);
	}
	if (workerThread.joinable()) { workerThread.join(); }
	if (hCompletionPort)
	{
		CloseHandle(hCompletionPort);
		hCompletionPort = nullptr;
	}
}

void FileIO::MountProject(const Project& project)
{
	std::unique_lock lock(mountMutex);

	mounts[(U64)MountPoint::ProjectRoot] = StripTrailingSeparators(project.rootDirectory);
	mounts[(U64)MountPoint::Assets] = StripTrailingSeparators(project.assetDirectory);
	mounts[(U64)MountPoint::Config] = StripTrailingSeparators(project.configDirectory);
	mounts[(U64)MountPoint::Cache] = StripTrailingSeparators(project.cacheDirectory);
}

void FileIO::UnmountProject()
{
	WaitForAllIO();

	std::unique_lock lock(mountMutex);

	mounts[(U64)MountPoint::ProjectRoot].Clear();
	mounts[(U64)MountPoint::Assets].Clear();
	mounts[(U64)MountPoint::Config].Clear();
	mounts[(U64)MountPoint::Cache].Clear();
}

Path FileIO::StripTrailingSeparators(Path p)
{
	return p.StripTrailingSeparators();
}

bool FileIO::IsSubpathSafe(const Path& root, const Path& resolved)
{
	return resolved.StartsWith(root);
}

Path FileIO::GetUserConfigRoot(const String& appName)
{
#ifdef NH_PLATFORM_WINDOWS
	char* appData;
	size_t len;

	if (_dupenv_s(&appData, &len, "APPDATA") == 0 && appData != nullptr)
	{
		Path result = Path(appData) / appName;
		std::free(appData);
		return result;
	}
#else
	if (const char* xdg = std::getenv("XDG_CONFIG_HOME"))
	{
		return Path(xdg) / appName;
	}
	if (const char* home = std::getenv("HOME"))
	{
		return Path(home) / ".config" / appName;
	}
#endif
	return FileSystem::CurrentPath() / appName;
}

Path FileIO::GetExecutableDirectory()
{
#ifdef NH_PLATFORM_WINDOWS
	Vector<CW> buf;
	buf.Resize(MAX_PATH);
	while (true)
	{
		UL32 len = GetModuleFileNameW(nullptr, buf.Data(), (UL32)buf.Size());
		if (len == 0) { return FileSystem::CurrentPath(); }
		if (len < buf.Size() - 1)
		{
			return Path(WStringView(buf.Data(), len)).ParentPath();
		}
		buf.Resize(buf.Size() * 2);
	}
#else
	return FileSystem::CurrentPath();
#endif
}

Path FileIO::DetectEngineRoot()
{
	Path exeDir = GetExecutableDirectory();

	if (FileSystem::IsDirectory(exeDir / "engine" / "shaders"))
	{
		return exeDir / "engine";
	}

	if (FileSystem::IsDirectory(exeDir / "Assets" / "shaders"))
	{
		return exeDir / "Assets";
	}

	if (FileSystem::IsDirectory(exeDir / "shaders"))
	{
		return exeDir;
	}

	Path probe = exeDir;
	for (U32 depth = 0; depth < 5; ++depth)
	{
		Path candidate = probe / "Assets";
		if (FileSystem::IsDirectory(candidate / "shaders"))
		{
			return candidate;
		}
		if (!probe.HasParentPath() || probe == probe.ParentPath()) { break; }
		probe = probe.ParentPath();
	}

	return exeDir;
}

bool FileIO::ReadFileAsync(StringView virtualPath, FileIOCallback callback, void* userData)
{
	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty())
	{
		Logger::Error("FileIO::ReadFileAsync failed to resolve '", virtualPath, "'");
		return false;
	}

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return false; }

	LARGE_INTEGER size;
	if (!GetFileSizeEx(hFile, &size))
	{
		CloseHandle(hFile);
		return false;
	}

	IORequest* req = requestPool.Allocate();
	if (!req)
	{
		Logger::Error("FileIO: requestPool exhausted!");
		CloseHandle(hFile);
		return false;
	}
	req->Reset();

	U64 fileSize = (U64)size.QuadPart;

	if (fileSize == 0)
	{
		CloseHandle(hFile);
		req->opType = IOOperation::READ;
		req->userData = userData;
		req->onComplete = Move(callback);

		inFlightCount.fetch_add(1, std::memory_order_acq_rel);
		Nihility::scheduler.AddTaskSetToPipe(req);
		return true;
	}

	U64 alignedSize = (fileSize + (SectorSize - 1)) & ~(SectorSize - 1);
	C* buffer = (C*)Memory::AllocateAligned(alignedSize, SectorSize);
	if (!buffer)
	{
		CloseHandle(hFile);
		requestPool.Free(req);
		return false;
	}

	if (!CreateIoCompletionPort(hFile, hCompletionPort, (ULONG_PTR)hFile, 0))
	{
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		requestPool.Free(req);
		return false;
	}

	req->opType = IOOperation::READ;
	req->buffer = buffer;
	req->dataOffset = 0;
	req->dataSize = fileSize;
	req->bytesToTransfer = alignedSize;
	req->userData = userData;
	req->fileHandle = hFile;
	req->onComplete = Move(callback);

	inFlightCount.fetch_add(1, std::memory_order_acq_rel);
	I32 result = ReadFile(hFile, buffer, (UL32)alignedSize, nullptr, req);

	UL32 err = GetLastError();
	if (!result && err != ERROR_IO_PENDING)
	{
		inFlightCount.fetch_sub(1, std::memory_order_release);
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		req->onComplete = nullptr;
		requestPool.Free(req);
		return false;
	}

	return true;
}

bool FileIO::ReadPartialFileAsync(StringView virtualPath, U64 offset, U64 readSize, FileIOCallback callback, void* userData)
{
	if (readSize == 0) { return false; }

	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty())
	{
		Logger::Error("FileIO::ReadPartialFileAsync failed to resolve '", virtualPath, "'");
		return false;
	}

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return false; }

	LARGE_INTEGER sizeLi;
	if (!GetFileSizeEx(hFile, &sizeLi))
	{
		CloseHandle(hFile);
		return false;
	}

	U64 fileSize = (U64)sizeLi.QuadPart;
	if (offset >= fileSize)
	{
		CloseHandle(hFile);
		return false;
	}

	U64 clampedReadSize = (offset + readSize > fileSize) ? (fileSize - offset) : readSize;
	U64 alignedOffset = offset & ~(SectorSize - 1);
	U64 offsetDiff = offset - alignedOffset;
	U64 alignedSize = (clampedReadSize + offsetDiff + (SectorSize - 1)) & ~(SectorSize - 1);

	IORequest* req = requestPool.Allocate();
	if (!req)
	{
		Logger::Error("FileIO: requestPool exhausted!");
		CloseHandle(hFile);
		return false;
	}
	req->Reset();

	C* buffer = (C*)Memory::AllocateAligned(alignedSize, SectorSize);
	if (!buffer)
	{
		CloseHandle(hFile);
		requestPool.Free(req);
		return false;
	}

	if (!CreateIoCompletionPort(hFile, hCompletionPort, (ULONG_PTR)hFile, 0))
	{
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		requestPool.Free(req);
		return false;
	}

	req->opType = IOOperation::READ;
	req->buffer = buffer;
	req->dataOffset = offsetDiff;
	req->dataSize = clampedReadSize;
	req->bytesToTransfer = alignedSize;
	req->userData = userData;
	req->onComplete = Move(callback);
	req->fileHandle = hFile;
	req->Offset = (UL32)alignedOffset;
	req->OffsetHigh = (UL32)(alignedOffset >> 32);

	inFlightCount.fetch_add(1, std::memory_order_acq_rel);
	I32 result = ReadFile(hFile, buffer, (UL32)alignedSize, nullptr, req);

	UL32 err = GetLastError();
	if (!result && err != ERROR_IO_PENDING)
	{
		inFlightCount.fetch_sub(1, std::memory_order_release);
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		req->onComplete = nullptr;
		requestPool.Free(req);
		return false;
	}

	return true;
}

bool FileIO::WriteFileAsync(StringView virtualPath, const void* data, U64 size, U64 offset, FileIOCallback callback, void* userData)
{
	if (!data || size == 0) { return false; }

	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty())
	{
		Logger::Error("FileIO::WriteFileAsync failed to resolve '", virtualPath, "'");
		return false;
	}

	if (resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	UL32 creationDisposition = (offset == 0) ? CREATE_ALWAYS : OPEN_ALWAYS;

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_WRITE, 0, nullptr, creationDisposition,
		FILE_FLAG_OVERLAPPED, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return false; }

	IORequest* req = requestPool.Allocate();
	if (!req)
	{
		Logger::Error("FileIO: requestPool exhausted!");
		CloseHandle(hFile);
		return false;
	}
	req->Reset();

	C* buffer = (C*)Memory::AllocateAligned(size, SectorSize);
	if (!buffer)
	{
		CloseHandle(hFile);
		requestPool.Free(req);
		return false;
	}
	std::memcpy(buffer, data, size);

	if (!CreateIoCompletionPort(hFile, hCompletionPort, (ULONG_PTR)hFile, 0))
	{
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		requestPool.Free(req);
		return false;
	}

	req->opType = IOOperation::WRITE;
	req->buffer = buffer;
	req->dataOffset = 0;
	req->dataSize = size;
	req->bytesToTransfer = size;
	req->userData = userData;
	req->onComplete = Move(callback);
	req->fileHandle = hFile;
	req->Offset = (UL32)offset;
	req->OffsetHigh = (UL32)(offset >> 32);

	inFlightCount.fetch_add(1, std::memory_order_acq_rel);
	I32 result = WriteFile(hFile, buffer, (UL32)size, nullptr, req);

	UL32 err = GetLastError();
	if (!result && err != ERROR_IO_PENDING)
	{
		inFlightCount.fetch_sub(1, std::memory_order_release);
		CloseHandle(hFile);
		Memory::FreeAligned(buffer);
		req->onComplete = nullptr;
		requestPool.Free(req);
		return false;
	}

	return true;
}

FileData FileIO::ReadFileSync(StringView virtualPath)
{
	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty()) { return {}; }

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return {}; }

	LARGE_INTEGER sizeLi;
	if (!GetFileSizeEx(hFile, &sizeLi))
	{
		CloseHandle(hFile);
		return {};
	}

	U64 fileSize = (U64)sizeLi.QuadPart;
	if (fileSize == 0)
	{
		CloseHandle(hFile);
		return { nullptr, 0, 0, MainThread };
	}

	U64 alignedSize = (fileSize + (SectorSize - 1)) & ~(SectorSize - 1);
	C* buffer = (C*)Memory::AllocateAligned(alignedSize, SectorSize);

	if (!buffer)
	{
		CloseHandle(hFile);
		return {};
	}

	UL32 bytesRead = 0;
	I32 success = ReadFile(hFile, buffer, (UL32)alignedSize, &bytesRead, nullptr);
	CloseHandle(hFile);

	if (!success)
	{
		Memory::FreeAligned(buffer);
		return {};
	}

	if (alignedSize > fileSize)
	{
		std::memset(buffer + fileSize, 0, alignedSize - fileSize);
	}

	return { buffer, fileSize, alignedSize, MainThread };
}

FileData FileIO::ReadPartialFileSync(StringView virtualPath, U64 offset, U64 readSize)
{
	if (readSize == 0) { return {}; }

	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty()) { return {}; }

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return {}; }

	LARGE_INTEGER sizeLi;
	if (!GetFileSizeEx(hFile, &sizeLi))
	{
		CloseHandle(hFile);
		return {};
	}

	U64 fileSize = (U64)sizeLi.QuadPart;
	if (offset >= fileSize)
	{
		CloseHandle(hFile);
		return {};
	}

	U64 clampedReadSize = (offset + readSize > fileSize) ? (fileSize - offset) : readSize;
	U64 alignedOffset = offset & ~(SectorSize - 1);
	U64 offsetDiff = offset - alignedOffset;
	U64 alignedSize = (clampedReadSize + offsetDiff + (SectorSize - 1)) & ~(SectorSize - 1);

	LARGE_INTEGER liOffset;
	liOffset.QuadPart = (LONGLONG)alignedOffset;
	if (!SetFilePointerEx(hFile, liOffset, nullptr, FILE_BEGIN))
	{
		CloseHandle(hFile);
		return {};
	}

	C* buffer = (C*)Memory::AllocateAligned(alignedSize, SectorSize);
	if (!buffer)
	{
		CloseHandle(hFile);
		return {};
	}

	UL32 bytesRead = 0;
	I32 success = ReadFile(hFile, buffer, (UL32)alignedSize, &bytesRead, nullptr);
	CloseHandle(hFile);

	if (!success)
	{
		Memory::FreeAligned(buffer);
		return {};
	}

	if (offsetDiff > 0)
	{
		std::memmove(buffer, buffer + offsetDiff, clampedReadSize);
	}

	if (alignedSize > clampedReadSize)
	{
		std::memset(buffer + clampedReadSize, 0, alignedSize - clampedReadSize);
	}

	return { buffer, clampedReadSize, alignedSize, MainThread };
}

bool FileIO::WriteFileSync(StringView virtualPath, const void* data, U64 size, U64 offset)
{
	if (!data || size == 0) { return false; }

	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty()) { return false; }

	if (resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	UL32 creationDisposition = (offset == 0) ? CREATE_ALWAYS : OPEN_ALWAYS;

	WString resolvedWide = resolved.ToWide();
	HANDLE hFile = CreateFileW(resolvedWide.CStr(), GENERIC_WRITE, 0, nullptr, creationDisposition,
		FILE_ATTRIBUTE_NORMAL, nullptr);

	if (hFile == INVALID_HANDLE_VALUE) { return false; }

	if (offset > 0)
	{
		LARGE_INTEGER liOffset;
		liOffset.QuadPart = (LONGLONG)offset;
		if (!SetFilePointerEx(hFile, liOffset, nullptr, FILE_BEGIN))
		{
			CloseHandle(hFile);
			return false;
		}
	}

	UL32 bytesWritten = 0;
	I32 result = WriteFile(hFile, data, (UL32)size, &bytesWritten, nullptr);

	if (!result)
	{
		Logger::Error("FileIO::WriteFileSync failed (Win32 error ", GetLastError(), ")");
		BreakPoint;
	}

	CloseHandle(hFile);
	return result && bytesWritten == (UL32)size;
}

bool FileIO::DeleteFile(StringView virtualPath)
{
	Path resolved = ResolvePath(virtualPath);
	if (resolved.Empty()) { return false; }

	return FileSystem::Remove(resolved);
}

void FileIO::FreeData(const FileData& data)
{
	if (data.buffer)
	{
		Memory::FreeAligned(data.buffer);
	}
}

Vector<String> FileIO::GetSavedLevels()
{
	Vector<String> levels;

	Path dir = ResolvePath("assets://tilemaps");
	if (dir.Empty()) { return levels; }

	if (!FileSystem::Exists(dir))
	{
		FileSystem::CreateDirectories(dir);
		return levels;
	}

	for (const DirectoryEntry& entry : FileSystem::ListDirectory(dir))
	{
		if (entry.path.Extension() == ".tilemap")
		{
			levels.Push(entry.path.Stem().Str());
		}
	}

	return levels;
}

Path FileIO::ResolvePath(const StringView& virtualPath)
{
	if (virtualPath.Empty()) { return {}; }

	std::shared_lock lock(mountMutex);

	for (const FileIO::PrefixEntry& entry : kPrefixes)
	{
		if (virtualPath.StartsWith(entry.prefix))
		{
			const Path& root = mounts[(size_t)entry.mount];
			if (root.Empty())
			{
				Logger::Error("FileIO: mount '", entry.prefix, "' is not currently mounted.");
				return {};
			}

			StringView rel = virtualPath.SubString(entry.prefix.Size());
			while (!rel.Empty() && (rel.Front() == '/' || rel.Front() == '\\'))
			{
				rel.RemovePrefix(1);
			}

			Path resolved = (root / rel).Normalize();
			if (!IsSubpathSafe(root, resolved))
			{
				Logger::Error("FileIO: path '", virtualPath, "' escapes mount root.");
				return {};
			}

			return resolved;
		}
	}

	Path raw(virtualPath);
	if (raw.IsAbsolute())
	{
		return raw.Normalize();
	}

#ifdef NH_DEBUG
	Logger::Warn("FileIO: unprefixed path '", virtualPath, "' - prefer engine:// or assets://");
#endif

	const Path& assetsRoot = mounts[(size_t)MountPoint::Assets];
	if (!assetsRoot.Empty())
	{
		Path candidate = (assetsRoot / raw).Normalize();
		if (FileSystem::Exists(candidate)) { return candidate; }
	}

	return (mounts[(size_t)MountPoint::Engine] / raw).Normalize();
}

String FileIO::ToAssetKey(StringView path)
{
	constexpr StringView kAssetsPrefix = "assets://";
	if (path.StartsWith(kAssetsPrefix))
	{
		path.RemovePrefix(kAssetsPrefix.Size());
		while (!path.Empty() && (path.Front() == '/' || path.Front() == '\\'))
		{
			path.RemovePrefix(1);
		}
		return Path(path).Normalize().GenericString();
	}

	std::shared_lock lock(mountMutex);
	const Path& assetsRoot = mounts[(size_t)MountPoint::Assets];
	if (assetsRoot.Empty()) { return {}; }

	Path rel = FileSystem::Relative(Path(path), assetsRoot);
	if (rel.Empty()) { return {}; }

	return rel.Normalize().GenericString();
}

void FileIO::WorkerLoop()
{
	UL32 bytesTransferred = 0;
	ULONG_PTR completionKey = 0;
	LPOVERLAPPED pOverlapped = nullptr;

	Vector<IORequest*> retiring;

	auto SweepRetiring = [&]()
	{
		for (U64 i = 0; i < retiring.Size(); )
		{
			if (retiring[i]->GetIsComplete())
			{
				requestPool.Free(retiring[i]);
				inFlightCount.fetch_sub(1, std::memory_order_release);
				retiring.RemoveSwap(i);
			}
			else
			{
				++i;
			}
		}
	};

	while (running.load(std::memory_order_acquire) ||
		inFlightCount.load(std::memory_order_acquire) > 0 ||
		!retiring.Empty())
	{
		UL32 timeout = retiring.Empty() ? INFINITE : 1;

		I32 result = GetQueuedCompletionStatus(
			hCompletionPort,
			&bytesTransferred,
			&completionKey,
			&pOverlapped,
			timeout
		);

		SweepRetiring();

		if (pOverlapped == (LPOVERLAPPED)1)
		{
			IORequest* reqToFree = (IORequest*)completionKey;
			if (reqToFree->GetIsComplete())
			{
				requestPool.Free(reqToFree);
				inFlightCount.fetch_sub(1, std::memory_order_release);
			}
			else
			{
				retiring.Push(reqToFree);
			}
			continue;
		}

		if (!pOverlapped) { continue; }

		IORequest* req = static_cast<IORequest*>(pOverlapped);
		req->bytesTransferred = bytesTransferred;

		if (result)
		{
			Nihility::scheduler.AddTaskSetToPipe(req);
		}
		else
		{
			Logger::Error("FileIO: async I/O failed (Win32 error ", GetLastError(), ")");
			if (req->fileHandle != INVALID_HANDLE_VALUE && req->fileHandle != nullptr)
			{
				CloseHandle(req->fileHandle);
			}
			if (req->buffer) { Memory::FreeAligned(req->buffer); }
			req->onComplete = nullptr;
			requestPool.Free(req);
			inFlightCount.fetch_sub(1, std::memory_order_release);
		}
	}
}