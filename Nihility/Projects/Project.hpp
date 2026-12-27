#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

struct ProjectConfig
{
	U32 formatVersion = 1;
	String name = "Untitled";
	String engineVersion = "0.1.0";
	String moduleBinary;

	String assetDirectory = "assets";
	String configDirectory = "config";
	String cacheDirectory = "cache";
	String startScene = "scenes/main.scene";
	String iconPath;

	U32 targetWidth = 1920;
	U32 targetHeight = 1080;
	U32 giOverscan = 512;
	U32 unitSize = 16; // Pixels per 1 world unit (tiles, sprites, colliders)

	// Discord Rich Presence settings for Standalone / Exported Game builds
	bool discordEnabled = false;
	String discordAppId;
	String discordPublicKey;
	String discordDetails;
	String discordState;
	String discordLargeImageKey;
	String discordLargeImageText;
	String discordSmallImageKey;
	String discordSmallImageText;
};

struct Project
{
	ProjectConfig config;

	Path projectFilePath;
	Path rootDirectory;
	Path assetDirectory;
	Path configDirectory;
	Path cacheDirectory;

	bool isLoaded = false;

	Path ResolveAssetPath(const Path& relativePath) const;
	String MakeCanonicalAssetKey(const Path& absolutePath) const;
};

class ProjectSerializer
{
public:
	static String SerializeToString(const ProjectConfig& config);
	static bool DeserializeFromString(StringView text, ProjectConfig& outConfig);

	static bool Save(const Project& project);
	static bool Load(const Path& projFilePath, Project& outProject);
	static bool Create(const Path& parentDir, const String& projectName, Project& outProject);

private:
	static void PopulateRuntimePaths(Project& project, const Path& projFilePath);

	static StringView Trim(StringView sv);
	static bool ParseU32(StringView sv, U32& outValue);
	static String NormalizeRelativePath(StringView raw);

	STATIC_CLASS(ProjectSerializer);
};