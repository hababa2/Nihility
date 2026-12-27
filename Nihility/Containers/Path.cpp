#include "Path.hpp"

#include "Containers/Queue.hpp"

#ifdef NH_PLATFORM_WINDOWS
#include "Platform/WindowsInclude.hpp"
#else
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <cstdio>
#include <limits.h>
#endif

namespace
{
#ifdef NH_PLATFORM_WINDOWS
	inline U64 FileTimeToU64(const FILETIME& ft) noexcept
	{
		return (static_cast<U64>(ft.dwHighDateTime) << 32) | static_cast<U64>(ft.dwLowDateTime);
	}

	inline U64 FileSizeToU64(DWORD high, DWORD low) noexcept
	{
		return (static_cast<U64>(high) << 32) | static_cast<U64>(low);
	}
#endif
}

bool FileSystem::Exists(const Path& path)
{
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	const DWORD attrs = GetFileAttributesW(wide.CStr());
	return attrs != INVALID_FILE_ATTRIBUTES;
#else
	struct stat st{};
	return ::stat(path.CStr(), &st) == 0;
#endif
}

bool FileSystem::IsFile(const Path& path)
{
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	const DWORD attrs = GetFileAttributesW(wide.CStr());
	if (attrs == INVALID_FILE_ATTRIBUTES) { return false; }
	return (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0;
#else
	struct stat st{};
	return ::stat(path.CStr(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

bool FileSystem::IsDirectory(const Path& path)
{
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	const DWORD attrs = GetFileAttributesW(wide.CStr());
	if (attrs == INVALID_FILE_ATTRIBUTES) { return false; }
	return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
	struct stat st{};
	return ::stat(path.CStr(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

U64 FileSystem::FileSize(const Path& path)
{
	if (path.Empty()) { return 0; }

#ifdef NH_PLATFORM_WINDOWS
	WIN32_FILE_ATTRIBUTE_DATA data{};
	const WString wide = path.ToWide();
	if (!GetFileAttributesExW(wide.CStr(), GetFileExInfoStandard, &data))
	{
		return 0;
	}
	if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) { return 0; }
	return FileSizeToU64(data.nFileSizeHigh, data.nFileSizeLow);
#else
	struct stat st{};
	if (::stat(path.CStr(), &st) != 0 || S_ISDIR(st.st_mode)) { return 0; }
	return static_cast<U64>(st.st_size);
#endif
}

U64 FileSystem::LastWriteTime(const Path& path)
{
	if (path.Empty()) { return 0; }

#ifdef NH_PLATFORM_WINDOWS
	WIN32_FILE_ATTRIBUTE_DATA data{};
	const WString wide = path.ToWide();
	if (!GetFileAttributesExW(wide.CStr(), GetFileExInfoStandard, &data))
	{
		return 0;
	}
	return FileTimeToU64(data.ftLastWriteTime);
#else
	struct stat st{};
	if (::stat(path.CStr(), &st) != 0) { return 0; }
	return static_cast<U64>(st.st_mtime);
#endif
}

bool FileSystem::TryGetEntry(const Path& path, DirectoryEntry& outEntry)
{
	outEntry = {};
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	WIN32_FILE_ATTRIBUTE_DATA data{};
	const WString wide = path.ToWide();
	if (!GetFileAttributesExW(wide.CStr(), GetFileExInfoStandard, &data))
	{
		return false;
	}

	outEntry.path = path;
	outEntry.isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	outEntry.isRegularFile = !outEntry.isDirectory && (data.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) == 0;
	outEntry.fileSize = outEntry.isDirectory ? 0 : FileSizeToU64(data.nFileSizeHigh, data.nFileSizeLow);
	outEntry.lastWriteTime = FileTimeToU64(data.ftLastWriteTime);
	return true;
#else
	struct stat st{};
	if (::stat(path.CStr(), &st) != 0) { return false; }
	outEntry.path = path;
	outEntry.isDirectory = S_ISDIR(st.st_mode);
	outEntry.isRegularFile = S_ISREG(st.st_mode);
	outEntry.fileSize = outEntry.isDirectory ? 0 : static_cast<U64>(st.st_size);
	outEntry.lastWriteTime = static_cast<U64>(st.st_mtime);
	return true;
#endif
}

Path FileSystem::CurrentPath()
{
#ifdef NH_PLATFORM_WINDOWS
	const DWORD needed = GetCurrentDirectoryW(0, nullptr);
	if (needed == 0) { return {}; }

	WString buf;
	buf.Resize(needed);
	const DWORD written = GetCurrentDirectoryW(needed, buf.Data());
	if (written == 0) { return {}; }
	buf.Resize(written);
	return Path(buf).Normalize();
#else
	C buf[PATH_MAX]{};
	if (!::getcwd(buf, sizeof(buf))) { return {}; }
	return Path(buf).Normalize();
#endif
}

Path FileSystem::Absolute(const Path& path)
{
	if (path.Empty()) { return {}; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	const DWORD needed = GetFullPathNameW(wide.CStr(), 0, nullptr, nullptr);
	if (needed == 0) { return path.Normalize(); }

	WString buf;
	buf.Resize(needed);
	const DWORD written = GetFullPathNameW(wide.CStr(), needed, buf.Data(), nullptr);
	if (written == 0) { return path.Normalize(); }
	buf.Resize(written);
	return Path(buf).Normalize();
#else
	if (path.IsAbsolute()) { return path.Normalize(); }
	return (CurrentPath() / path).Normalize();
#endif
}

Path FileSystem::WeaklyCanonical(const Path& path)
{
	if (path.Empty()) { return {}; }
	return Absolute(path).StripTrailingSeparators();
}

Path FileSystem::Relative(const Path& path, const Path& base)
{
	if (path.Empty() || base.Empty()) { return {}; }
	const Path absPath = WeaklyCanonical(path);
	const Path absBase = WeaklyCanonical(base);
	return absPath.LexicallyRelative(absBase);
}

bool FileSystem::Equivalent(const Path& a, const Path& b)
{
	if (a.Empty() || b.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wa = a.ToWide();
	const WString wb = b.ToWide();

	HANDLE ha = CreateFileW(wa.CStr(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (ha == INVALID_HANDLE_VALUE) { return false; }

	HANDLE hb = CreateFileW(wb.CStr(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (hb == INVALID_HANDLE_VALUE)
	{
		CloseHandle(ha);
		return false;
	}

	BY_HANDLE_FILE_INFORMATION infoA{};
	BY_HANDLE_FILE_INFORMATION infoB{};
	const BOOL okA = GetFileInformationByHandle(ha, &infoA);
	const BOOL okB = GetFileInformationByHandle(hb, &infoB);

	CloseHandle(ha);
	CloseHandle(hb);

	if (!okA || !okB) { return false; }
	return infoA.dwVolumeSerialNumber == infoB.dwVolumeSerialNumber &&
		infoA.nFileIndexHigh == infoB.nFileIndexHigh &&
		infoA.nFileIndexLow == infoB.nFileIndexLow;
#else
	struct stat sa{}, sb{};
	if (::stat(a.CStr(), &sa) != 0 || ::stat(b.CStr(), &sb) != 0) { return false; }
	return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

bool FileSystem::CreateDir(const Path& path)
{
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	if (CreateDirectoryW(wide.CStr(), nullptr)) { return true; }
	const DWORD err = GetLastError();
	return err == ERROR_ALREADY_EXISTS && IsDirectory(path);
#else
	if (::mkdir(path.CStr(), 0755) == 0) { return true; }
	return IsDirectory(path);
#endif
}

bool FileSystem::CreateDirectories(const Path& path)
{
	if (path.Empty()) { return false; }

	const Path norm = path.StripTrailingSeparators();
	if (norm.Empty()) { return false; }
	if (IsDirectory(norm)) { return true; }
	if (IsFile(norm)) { return false; }

	const Path parent = norm.ParentPath();
	if (!parent.Empty() && parent != norm && !IsDirectory(parent))
	{
		if (!CreateDirectories(parent)) { return false; }
	}

	return CreateDir(norm);
}

bool FileSystem::Remove(const Path& path)
{
	if (path.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wide = path.ToWide();
	const DWORD attrs = GetFileAttributesW(wide.CStr());
	if (attrs == INVALID_FILE_ATTRIBUTES) { return false; }

	if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
	{
		return RemoveDirectoryW(wide.CStr()) != 0;
	}
	return DeleteFileW(wide.CStr()) != 0;
#else
	return ::remove(path.CStr()) == 0;
#endif
}

bool FileSystem::RemoveAll(const Path& path)
{
	if (path.Empty() || !Exists(path)) { return false; }

	if (!IsDirectory(path))
	{
		return Remove(path);
	}

	bool ok = true;
	for (const DirectoryEntry& entry : ListDirectory(path))
	{
		if (entry.isDirectory)
		{
			if (!RemoveAll(entry.path)) { ok = false; }
		}
		else
		{
			if (!Remove(entry.path)) { ok = false; }
		}
	}

	return Remove(path) && ok;
}

bool FileSystem::Rename(const Path& from, const Path& to)
{
	if (from.Empty() || to.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wFrom = from.ToWide();
	const WString wTo = to.ToWide();
	return MoveFileExW(wFrom.CStr(), wTo.CStr(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
	return ::rename(from.CStr(), to.CStr()) == 0;
#endif
}

bool FileSystem::Copy(const Path& from, const Path& to, bool overwrite)
{
	if (from.Empty() || to.Empty()) { return false; }

#ifdef NH_PLATFORM_WINDOWS
	const WString wFrom = from.ToWide();
	const WString wTo = to.ToWide();
	return CopyFileW(wFrom.CStr(), wTo.CStr(), overwrite ? FALSE : TRUE) != 0;
#else
	if (!overwrite && Exists(to)) { return false; }
	FILE* in = std::fopen(from.CStr(), "rb");
	if (!in) { return false; }
	FILE* out = std::fopen(to.CStr(), "wb");
	if (!out) { std::fclose(in); return false; }
	U8 buf[16384];
	U64 n = 0;
	bool ok = true;
	while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0)
	{
		if (std::fwrite(buf, 1, n, out) != n) { ok = false; break; }
	}
	std::fclose(in);
	std::fclose(out);
	return ok;
#endif
}

Vector<DirectoryEntry> FileSystem::ListDirectory(const Path& dir)
{
	Vector<DirectoryEntry> results;
	if (dir.Empty()) { return results; }

#ifdef NH_PLATFORM_WINDOWS
	const Path cleanDir = dir.StripTrailingSeparators();
	WString pattern = cleanDir.ToWide();
	if (!pattern.Empty() && pattern.Back() != L'\\' && pattern.Back() != L'/')
	{
		pattern.Push(L'\\');
	}
	pattern.Push(L'*');

	WIN32_FIND_DATAW fd{};
	HANDLE hFind = FindFirstFileExW(
		pattern.CStr(),
		FindExInfoBasic,
		&fd,
		FindExSearchNameMatch,
		nullptr,
		FIND_FIRST_EX_LARGE_FETCH
	);

	if (hFind == INVALID_HANDLE_VALUE) { return results; }

	do
	{
		const WStringView name(fd.cFileName);
		if (name == L"." || name == L"..") { continue; }

		DirectoryEntry entry{};
		entry.path = cleanDir / name;
		entry.isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		entry.isRegularFile = !entry.isDirectory && (fd.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) == 0;
		entry.fileSize = entry.isDirectory ? 0 : FileSizeToU64(fd.nFileSizeHigh, fd.nFileSizeLow);
		entry.lastWriteTime = FileTimeToU64(fd.ftLastWriteTime);
		results.Push(Move(entry));
	} while (FindNextFileW(hFind, &fd) != 0);

	FindClose(hFind);
#else
	DIR* d = ::opendir(dir.CStr());
	if (!d) { return results; }
	while (struct dirent* ent = ::readdir(d))
	{
		const StringView name(ent->d_name);
		if (name == "." || name == "..") { continue; }
		DirectoryEntry entry{};
		if (TryGetEntry(dir / name, entry))
		{
			results.Push(Move(entry));
		}
	}
	::closedir(d);
#endif

	return results;
}

Vector<DirectoryEntry> FileSystem::WalkDirectory(const Path& dir, bool skipDotDirectories)
{
	Vector<DirectoryEntry> results;
	if (dir.Empty() || !IsDirectory(dir)) { return results; }

	Queue<Path> pending;
	pending.Push(dir.StripTrailingSeparators());

	while (!pending.Empty())
	{
		Path current = Move(pending.Front());
		pending.Pop();

#ifdef NH_PLATFORM_WINDOWS
		WString pattern = current.ToWide();
		if (!pattern.Empty() && pattern.Back() != L'\\' && pattern.Back() != L'/')
		{
			pattern.Push(L'\\');
		}
		pattern.Push(L'*');

		WIN32_FIND_DATAW fd{};
		HANDLE hFind = FindFirstFileExW(
			pattern.CStr(),
			FindExInfoBasic,
			&fd,
			FindExSearchNameMatch,
			nullptr,
			FIND_FIRST_EX_LARGE_FETCH
		);

		if (hFind == INVALID_HANDLE_VALUE) { continue; }

		do
		{
			const WStringView name(fd.cFileName);
			if (name == L"." || name == L"..") { continue; }

			const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
			const bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

			if (isDir && skipDotDirectories && !name.Empty() && name[0] == L'.')
			{
				continue;
			}

			DirectoryEntry entry{};
			entry.path = current / name;
			entry.isDirectory = isDir;
			entry.isRegularFile = !isDir && (fd.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) == 0;
			entry.fileSize = isDir ? 0 : FileSizeToU64(fd.nFileSizeHigh, fd.nFileSizeLow);
			entry.lastWriteTime = FileTimeToU64(fd.ftLastWriteTime);

			if (isDir && !isReparse)
			{
				pending.Push(entry.path);
			}
			results.Push(Move(entry));
		} while (FindNextFileW(hFind, &fd) != 0);

		FindClose(hFind);
#else
		Vector<DirectoryEntry> children = ListDirectory(current);
		for (DirectoryEntry& entry : children)
		{
			if (entry.isDirectory)
			{
				const StringView fn = entry.path.FilenameView();
				if (skipDotDirectories && !fn.Empty() && fn[0] == '.') { continue; }
				pending.Push(entry.path);
			}
			results.Push(Move(entry));
		}
#endif
	}

	return results;
}
