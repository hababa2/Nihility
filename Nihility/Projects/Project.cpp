#include "Project.hpp"

#include "ProjectBuild.hpp"

#include "Core/Logger.hpp"
#include "Core/File.hpp"

#include <charconv>

Path Project::ResolveAssetPath(const Path& relativePath) const
{
	return (assetDirectory / relativePath).Normalize();
}

String Project::MakeCanonicalAssetKey(const Path& absolutePath) const
{
	Path rel = FileSystem::Relative(absolutePath, assetDirectory);
	if (rel.Empty()) { return {}; }
	return rel.Normalize().GenericString();
}

String ProjectSerializer::SerializeToString(const ProjectConfig& config)
{
	String binaryPath = config.moduleBinary.Empty()
		? ("bin/" + config.name + ".dll")
		: NormalizeRelativePath(config.moduleBinary);

	String out;
	out.Reserve(512);
	out.Append(
		"# Engine Project Manifest\n"
		"[Project]\n"
		"format_version = ", config.formatVersion, "\n"
		"name = ", config.name, "\n"
		"engine_version = ", config.engineVersion, "\n\n"
		"[Paths]\n"
		"assets = ", NormalizeRelativePath(config.assetDirectory), "\n"
		"config = ", NormalizeRelativePath(config.configDirectory), "\n"
		"cache = ", NormalizeRelativePath(config.cacheDirectory), "\n"
		"start_scene = ", NormalizeRelativePath(config.startScene), "\n"
		"icon = ", NormalizeRelativePath(config.iconPath), "\n\n"
		"[Render]\n"
		"target_width = ", config.targetWidth, "\n"
		"target_height = ", config.targetHeight, "\n"
		"gi_overscan = ", config.giOverscan, "\n"
		"unit_size = ", config.unitSize, "\n\n"
		"[Module]\n"
		"binary = ", binaryPath, "\n\n"
		"[Discord]\n"
		"enabled = ", config.discordEnabled ? 1 : 0, "\n"
		"app_id = ", config.discordAppId, "\n"
		"public_key = ", config.discordPublicKey, "\n"
		"details = ", config.discordDetails, "\n"
		"state = ", config.discordState, "\n"
		"large_image_key = ", config.discordLargeImageKey, "\n"
		"large_image_text = ", config.discordLargeImageText, "\n"
		"small_image_key = ", config.discordSmallImageKey, "\n"
		"small_image_text = ", config.discordSmallImageText, "\n");

	return out;
}

bool ProjectSerializer::DeserializeFromString(StringView text, ProjectConfig& outConfig)
{
	ProjectConfig cfg{};

	if (text.Size() >= 3 &&
		static_cast<unsigned char>(text[0]) == 0xEF &&
		static_cast<unsigned char>(text[1]) == 0xBB &&
		static_cast<unsigned char>(text[2]) == 0xBF)
	{
		text.RemovePrefix(3);
	}

	StringView currentSection;
	U32 lineNumber = 0;
	bool sawProjectSection = false;

	U64 cursor = 0;
	while (cursor <= text.Size())
	{
		const U64 newline = text.Find('\n', cursor);
		const StringView rawLine = (newline == StringView::Npos)
			? text.SubString(cursor)
			: text.SubString(cursor, newline - cursor);

		cursor = (newline == StringView::Npos) ? text.Size() + 1 : newline + 1;
		++lineNumber;

		const StringView line = Trim(rawLine);
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			currentSection = Trim(line.SubString(1, line.Size() - 2));
			if (currentSection == "Project") { sawProjectSection = true; }
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos)
		{
			Logger::Warn("ProjectSerializer: malformed line ", lineNumber);
			continue;
		}

		const StringView key = Trim(line.SubString(0, eq));
		const StringView val = Trim(line.SubString(eq + 1));

		switch (Hash(currentSection))
		{
		case "Project"_Hash:
		{
			switch (Hash(key))
			{
			case "format_version"_Hash: { ParseU32(val, cfg.formatVersion); } break;
			case "name"_Hash:           { cfg.name = String(val); } break;
			case "engine_version"_Hash: { cfg.engineVersion = String(val); } break;
			default: break;
			}
		} break;
		case "Paths"_Hash:
		{
			switch (Hash(key))
			{
			case "assets"_Hash:      { cfg.assetDirectory = NormalizeRelativePath(val); } break;
			case "config"_Hash:      { cfg.configDirectory = NormalizeRelativePath(val); } break;
			case "cache"_Hash:       { cfg.cacheDirectory = NormalizeRelativePath(val); } break;
			case "start_scene"_Hash: { cfg.startScene = NormalizeRelativePath(val); } break;
			case "icon"_Hash:        { cfg.iconPath = NormalizeRelativePath(val); } break;
			default: break;
			}
		} break;
		case "Render"_Hash:
		{
			switch (Hash(key))
			{
			case "target_width"_Hash:  { ParseU32(val, cfg.targetWidth); } break;
			case "target_height"_Hash: { ParseU32(val, cfg.targetHeight); } break;
			case "gi_overscan"_Hash:   { ParseU32(val, cfg.giOverscan); } break;
			case "unit_size"_Hash:
			{
				U32 us = 16;
				if (ParseU32(val, us)) { cfg.unitSize = Math::Clamp(us, 4u, 256u); }
			} break;
			default: break;
			}
		} break;
		case "Module"_Hash:
		{
			if (key == "binary") { cfg.moduleBinary = NormalizeRelativePath(val); }
		} break;
		case "Discord"_Hash:
		{
			switch (Hash(key))
			{
			case "enabled"_Hash:          { cfg.discordEnabled = (val == "1" || val == "true" || val == "True"); } break;
			case "app_id"_Hash:           { cfg.discordAppId = String(val); } break;
			case "public_key"_Hash:       { cfg.discordPublicKey = String(val); } break;
			case "details"_Hash:          { cfg.discordDetails = String(val); } break;
			case "state"_Hash:            { cfg.discordState = String(val); } break;
			case "large_image_key"_Hash:  { cfg.discordLargeImageKey = String(val); } break;
			case "large_image_text"_Hash: { cfg.discordLargeImageText = String(val); } break;
			case "small_image_key"_Hash:  { cfg.discordSmallImageKey = String(val); } break;
			case "small_image_text"_Hash: { cfg.discordSmallImageText = String(val); } break;
			default: break;
			}
		} break;
		default: break;
		}
	}

	if (!sawProjectSection || cfg.name.Empty())
	{
		Logger::Error("ProjectSerializer: missing [Project] section or project name.");
		return false;
	}

	outConfig = Move(cfg);
	return true;
}

void ProjectSerializer::PopulateRuntimePaths(Project& project, const Path& projFilePath)
{
	Path canonicalProj = FileSystem::WeaklyCanonical(projFilePath);
	project.projectFilePath = canonicalProj.Empty() ? projFilePath : canonicalProj;
	project.rootDirectory = project.projectFilePath.ParentPath();

	project.assetDirectory = (project.rootDirectory / project.config.assetDirectory).Normalize();
	project.configDirectory = (project.rootDirectory / project.config.configDirectory).Normalize();
	project.cacheDirectory = (project.rootDirectory / project.config.cacheDirectory).Normalize();
	project.isLoaded = true;
}

bool ProjectSerializer::Save(const Project& project)
{
	if (project.projectFilePath.Empty()) { return false; }

	const String content = SerializeToString(project.config);
	Path tempPath = project.projectFilePath;
	tempPath += ".tmp";

	if (!FileIO::WriteFileSync(tempPath.View(), content.Data(), content.Size())) { return false; }

	if (!FileSystem::Rename(tempPath, project.projectFilePath))
	{
		FileSystem::Remove(project.projectFilePath);
		if (!FileSystem::Rename(tempPath, project.projectFilePath))
		{
			Logger::Error("ProjectSerializer: failed to finalize project file rename.");
			return false;
		}
	}

	return true;
}

bool ProjectSerializer::Load(const Path& projFilePath, Project& outProject)
{
	FileData data = FileIO::ReadFileSync(projFilePath.View());
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return false;
	}

	Project loaded{};
	bool ok = DeserializeFromString(StringView(data.buffer, data.dataSize), loaded.config);
	FileIO::FreeData(data);

	if (!ok) { return false; }

	if (loaded.config.moduleBinary.Empty())
	{
		loaded.config.moduleBinary = "bin/" + loaded.config.name + ".dll";
	}

	PopulateRuntimePaths(loaded, projFilePath);
	outProject = Move(loaded);
	return true;
}

bool ProjectSerializer::Create(const Path& parentDir, const String& projectName, Project& outProject)
{
	if (projectName.Empty()) { return false; }

	const Path projectRoot = parentDir / projectName;
	const Path projFile = projectRoot / (projectName + ".proj");

	if (FileSystem::Exists(projFile))
	{
		Logger::Error("ProjectSerializer: project already exists at destination.");
		return false;
	}

	Project project{};
	project.config.name = projectName;
	project.config.moduleBinary = "bin/" + projectName + ".dll";
	PopulateRuntimePaths(project, projFile);

	const Path folders[] = {
		project.rootDirectory / "bin",
		project.assetDirectory / "scenes",
		project.assetDirectory / "tilemaps",
		project.assetDirectory / "tilesets",
		project.assetDirectory / "prefabs",
		project.assetDirectory / "animations",
		project.assetDirectory / "textures",
		project.assetDirectory / "shaders",
		project.assetDirectory / "audio",
		project.assetDirectory / "fonts",
		project.configDirectory,
		project.cacheDirectory
	};

	for (const Path& dir : folders)
	{
		if (!FileSystem::CreateDirectories(dir))
		{
			Logger::Error("ProjectSerializer: failed to create project directories.");
			return false;
		}
	}

	if (!ProjectBuilder::GenerateProjectFiles(project)) { return false; }

	const Path defaultScenePath = project.assetDirectory / "scenes" / "main.scene";
	if (!FileSystem::Exists(defaultScenePath))
	{
		constexpr StringView defaultScene =
			"[Scene]\n"
			"name = Main\n"
			"type = DefaultScene\n"
			"tilemap =\n"
			"entities =\n";
		FileIO::WriteFileSync(defaultScenePath.View(), defaultScene.Data(), defaultScene.Size());
	}

	constexpr StringView gitignore = "cache/\nbin/\n.vs/\n*.tmp\n";

	FileIO::WriteFileSync((project.rootDirectory / ".gitignore").View(), gitignore.Data(), gitignore.Size());

	if (!Save(project)) { return false; }

	outProject = Move(project);
	return true;
}

StringView ProjectSerializer::Trim(StringView sv)
{
	return sv.Trim();
}

bool ProjectSerializer::ParseU32(StringView sv, U32& outValue)
{
	U32 parsed = 0;
	const auto [ptr, ec] = std::from_chars(sv.Data(), sv.Data() + sv.Size(), parsed);
	if (ec != std::errc{} || ptr != sv.Data() + sv.Size()) { return false; }
	outValue = parsed;
	return true;
}

String ProjectSerializer::NormalizeRelativePath(StringView raw)
{
	return Path(raw).Normalize().GenericString();
}