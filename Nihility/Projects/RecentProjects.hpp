#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"

struct Project;

struct RecentProjectEntry
{
	String name;
	Path projFilePath;
	U64 lastOpenedUnix = 0;
	bool existsOnDisk = true;
};

class NH_API RecentProjects
{
public:
	static constexpr U32 MaxEntries = 12;

	static void Load();
	static bool Save();

	static void Record(const Project& project);
	static void Remove(const Path& projFilePath);
	static void PruneMissing();
	static void RefreshExistence();

	static const Vector<RecentProjectEntry>& Entries() { return entries; }

private:
	static String CanonicalCompareKey(const Path& p);

	static Vector<RecentProjectEntry> entries;
};