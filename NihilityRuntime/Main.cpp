#include "Nihility.hpp"
#include "Core/File.hpp"
#include "Core/CrashHandler.hpp"

#include <fstream>
#include <string>

namespace
{
	Path FindStartupProjectForTitle(const Path& explicitProject)
	{
		if (!explicitProject.Empty() && FileSystem::IsFile(explicitProject))
		{
			return explicitProject;
		}

		Path exeDir = FileIO::GetExecutableDirectory();
		if (!exeDir.Empty() && FileSystem::IsDirectory(exeDir))
		{
			for (const DirectoryEntry& entry : FileSystem::ListDirectory(exeDir))
			{
				if (entry.isRegularFile && entry.path.ExtensionView() == ".proj")
				{
					return entry.path;
				}
			}
		}

		return {};
	}

	WString PeekProjectAppName(const Path& projPath)
	{
		if (projPath.Empty()) { return {}; }

		WString widePath = projPath.ToWide();
		std::ifstream in(widePath.CStr(), std::ios::in);
		if (!in.is_open()) { return {}; }

		std::string line;
		bool inProjectSection = false;
		while (std::getline(in, line))
		{
			StringView trimmed = StringView(line).Trim();
			if (trimmed.Empty() || trimmed[0] == '#' || trimmed[0] == ';') { continue; }
			if (trimmed.Front() == '[' && trimmed.Back() == ']')
			{
				inProjectSection = (trimmed.SubString(1, trimmed.Size() - 2).Trim() == "Project");
				continue;
			}
			if (!inProjectSection) { continue; }

			const U64 eq = trimmed.Find('=');
			if (eq == StringView::Npos) { continue; }
			if (trimmed.SubString(0, eq).Trim() == "name")
			{
				StringView val = trimmed.SubString(eq + 1).Trim();
				if (!val.Empty())
				{
					return ConvertString<CW>(val);
				}
			}
		}

		return {};
	}
}

int main(int argc, char** argv)
{
	CrashHandler::Install("Nihility Runtime", true);

	EngineLaunchConfig config{};
	config.applicationName = L"Nihility Runtime";
	config.editorMode = false;

	for (int i = 1; i + 1 < argc; ++i)
	{
		switch (Hash(StringView(argv[i])))
		{
		case "--project"_Hash:     config.startupProjectPath = argv[++i]; break;
		case "--engine-root"_Hash: config.engineRootOverride = argv[++i]; break;
		default: break;
		}
	}

	Path projForTitle = FindStartupProjectForTitle(config.startupProjectPath);
	WString detectedName = PeekProjectAppName(projForTitle);
	if (!detectedName.Empty())
	{
		config.applicationName = Move(detectedName);
	}

	return Nihility::Run(config);
}