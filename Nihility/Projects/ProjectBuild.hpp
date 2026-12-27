#pragma once

#include "Project.hpp"

enum class BuildConfiguration : U8
{
	Current = 0,
	Debug,
	Release
};

class NH_API ProjectBuilder
{
public:
	static bool GenerateProjectFiles(const Project& project);
	static bool NeedsRebuild(const Project& project);
	static bool BuildGameModule(
		const Project& project,
		U64 pdbGeneration = 0,
		bool forceRebuild = false,
		BuildConfiguration config = BuildConfiguration::Current,
		const Path& outDirOverride = {},
		String* outBuildLog = nullptr
	);

	static bool LaunchRuntime(const Project& project, String& outError);
	static bool PackageGame(const Project& project, const Path& outputParentDir, Path& outPackageDir, String& outLog);

	static Path ResolveNihilityRoot();

private:
	static Path FindMSBuild();
	static String GenerateGuidString();
};