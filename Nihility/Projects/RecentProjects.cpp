#include "RecentProjects.hpp"

#include "Project.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>

Vector<RecentProjectEntry> RecentProjects::entries{};

namespace
{
	constexpr StringView kRecentFile = "user://recent_projects.ini";

	bool ParseU64(StringView sv, U64& outValue)
	{
		U64 parsed = 0;
		const auto [ptr, ec] = std::from_chars(sv.Data(), sv.Data() + sv.Size(), parsed);
		if (ec != std::errc{} || ptr != sv.Data() + sv.Size()) { return false; }
		outValue = parsed;
		return true;
	}

	U64 CurrentUnixSeconds()
	{
		using namespace std::chrono;
		return static_cast<U64>(duration_cast<seconds>(system_clock::now().time_since_epoch()).count());
	}
}

String RecentProjects::CanonicalCompareKey(const Path& p)
{
	String s = p.Normalize().GenericString();
#ifdef _WIN32
	s.ToLower();
#endif
	return s;
}

void RecentProjects::Load()
{
	entries.Clear();

	FileData data = FileIO::ReadFileSync(kRecentFile);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return;
	}

	StringView text(data.buffer, data.dataSize);
	RecentProjectEntry current{};
	bool inEntry = false;

	auto FlushCurrent = [&]()
	{
		if (!inEntry || current.projFilePath.Empty()) { return; }

		current.existsOnDisk = FileSystem::IsFile(current.projFilePath);
		if (current.name.Empty())
		{
			current.name = current.projFilePath.Stem().Str();
		}

		entries.Push(Move(current));
		current = {};
		inEntry = false;
	};

	U64 cursor = 0;
	while (cursor <= text.Size())
	{
		const U64 nl = text.Find('\n', cursor);
		const StringView raw = (nl == StringView::Npos) ? text.SubString(cursor) : text.SubString(cursor, nl - cursor);
		cursor = (nl == StringView::Npos) ? text.Size() + 1 : nl + 1;

		const StringView line = raw.Trim();
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			FlushCurrent();
			StringView section = line.SubString(1, line.Size() - 2).Trim();
			inEntry = section.StartsWith("Project_");
			continue;
		}

		if (!inEntry) { continue; }

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos) { continue; }

		const StringView key = line.SubString(0, eq).Trim();
		const StringView val = line.SubString(eq + 1).Trim();

		switch (Hash(key))
		{
		case "name"_Hash:        { current.name = String(val); } break;
		case "path"_Hash:        { current.projFilePath = Path(val).Normalize(); } break;
		case "last_opened"_Hash: { ParseU64(val, current.lastOpenedUnix); } break;
		default: break;
		}
	}

	FlushCurrent();
	FileIO::FreeData(data);

	std::sort(entries.begin(), entries.end(), [](const RecentProjectEntry& a, const RecentProjectEntry& b) {
		return a.lastOpenedUnix > b.lastOpenedUnix;
	});

	if (entries.Size() > MaxEntries)
	{
		entries.Resize(MaxEntries);
	}
}

bool RecentProjects::Save()
{
	String serialized;
	serialized.Reserve(256 + entries.Size() * 128);
	serialized.Append("# Nihility Recent Projects\n");

	for (U32 i = 0; i < (U32)entries.Size(); ++i)
	{
		const RecentProjectEntry& e = entries[i];
		serialized.Append(
			"[Project_", i, "]\n"
			"name = ", e.name, "\n"
			"path = ", e.projFilePath.Normalize().GenericString(), "\n"
			"last_opened = ", e.lastOpenedUnix, "\n\n");
	}

	return FileIO::WriteFileSync(kRecentFile, serialized.Data(), serialized.Size());
}

void RecentProjects::Record(const Project& project)
{
	if (!project.isLoaded || project.projectFilePath.Empty()) { return; }

	const String newKey = CanonicalCompareKey(project.projectFilePath);

	entries.RemoveAll([&](const RecentProjectEntry& e) {
		return CanonicalCompareKey(e.projFilePath) == newKey;
	});

	RecentProjectEntry entry{};
	entry.name = project.config.name;
	entry.projFilePath = project.projectFilePath;
	entry.lastOpenedUnix = CurrentUnixSeconds();
	entry.existsOnDisk = true;

	entries.Insert(0u, Move(entry));

	if (entries.Size() > MaxEntries)
	{
		entries.Resize(MaxEntries);
	}

	Save();
}

void RecentProjects::Remove(const Path& projFilePath)
{
	const String key = CanonicalCompareKey(projFilePath);
	entries.RemoveAll([&](const RecentProjectEntry& e) {
		return CanonicalCompareKey(e.projFilePath) == key;
	});
	Save();
}

void RecentProjects::PruneMissing()
{
	RefreshExistence();
	entries.RemoveAll([](const RecentProjectEntry& e) {
		return !e.existsOnDisk;
	});
	Save();
}

void RecentProjects::RefreshExistence()
{
	for (RecentProjectEntry& e : entries)
	{
		e.existsOnDisk = FileSystem::IsFile(e.projFilePath);
	}
}