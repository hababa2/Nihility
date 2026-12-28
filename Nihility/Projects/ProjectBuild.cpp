#include "ProjectBuild.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Containers.hpp"
#include "Rendering/Shader.hpp"
#include "Rendering/UILanguage.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Animation.hpp"
#include "Platform/WindowsInclude.hpp"

#include <objbase.h>
#include <cstdio>
#include <cstring>

namespace
{
	bool EmbedCustomIconInExecutable(const Path& exePath, const Path& icoPath)
	{
		if (exePath.Empty() || icoPath.Empty() || !FileSystem::IsFile(exePath) || !FileSystem::IsFile(icoPath))
		{
			return false;
		}

		HANDLE hFile = CreateFileW(icoPath.ToWide().CStr(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (hFile == INVALID_HANDLE_VALUE) { return false; }

		LARGE_INTEGER fileSize{};
		if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart < 22 || fileSize.QuadPart > 16 * 1024 * 1024)
		{
			CloseHandle(hFile);
			return false;
		}

		Vector<U8> icoBytes(static_cast<U64>(fileSize.QuadPart), 0);
		DWORD bytesRead = 0;
		const BOOL readOk = ReadFile(hFile, icoBytes.Data(), static_cast<DWORD>(icoBytes.Size()), &bytesRead, nullptr);
		CloseHandle(hFile);
		if (!readOk || bytesRead != static_cast<DWORD>(icoBytes.Size())) { return false; }

#pragma pack(push, 1)
		struct IcoHeader { U16 reserved; U16 type; U16 count; };
		struct IcoDirEntry { U8 width; U8 height; U8 colorCount; U8 reserved; U16 planes; U16 bitCount; U32 bytesInRes; U32 imageOffset; };
		struct GrpIconDirEntry { U8 width; U8 height; U8 colorCount; U8 reserved; U16 planes; U16 bitCount; U32 bytesInRes; U16 id; };
#pragma pack(pop)

		IcoHeader hdr{};
		std::memcpy(&hdr, icoBytes.Data(), sizeof(IcoHeader));
		if (hdr.reserved != 0 || hdr.type != 1 || hdr.count == 0 || hdr.count > 64) { return false; }
		if (sizeof(IcoHeader) + static_cast<U64>(hdr.count) * sizeof(IcoDirEntry) > icoBytes.Size()) { return false; }

		HANDLE hUpdate = BeginUpdateResourceW(exePath.ToWide().CStr(), FALSE);
		if (!hUpdate) { return false; }

		const U64 grpSize = sizeof(IcoHeader) + static_cast<U64>(hdr.count) * sizeof(GrpIconDirEntry);
		Vector<U8> grpBytes(grpSize, 0);
		std::memcpy(grpBytes.Data(), &hdr, sizeof(IcoHeader));

		bool ok = true;
		for (U16 i = 0; i < hdr.count; ++i)
		{
			IcoDirEntry dir{};
			std::memcpy(&dir, icoBytes.Data() + sizeof(IcoHeader) + static_cast<U64>(i) * sizeof(IcoDirEntry), sizeof(IcoDirEntry));
			if (static_cast<U64>(dir.imageOffset) + dir.bytesInRes > icoBytes.Size())
			{
				ok = false;
				break;
			}

			const U16 iconId = static_cast<U16>(1u + i);
			if (!UpdateResourceW(
				hUpdate,
				RT_ICON,
				MAKEINTRESOURCEW(iconId),
				MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
				icoBytes.Data() + dir.imageOffset,
				dir.bytesInRes))
			{
				ok = false;
				break;
			}

			GrpIconDirEntry grp{};
			grp.width = dir.width;
			grp.height = dir.height;
			grp.colorCount = dir.colorCount;
			grp.reserved = dir.reserved;
			grp.planes = dir.planes;
			grp.bitCount = dir.bitCount;
			grp.bytesInRes = dir.bytesInRes;
			grp.id = iconId;
			std::memcpy(grpBytes.Data() + sizeof(IcoHeader) + static_cast<U64>(i) * sizeof(GrpIconDirEntry), &grp, sizeof(GrpIconDirEntry));
		}

		if (ok)
		{
			// Resource ID 101 matches NihilityRuntime.rc
			ok = UpdateResourceW(
				hUpdate,
				RT_GROUP_ICON,
				MAKEINTRESOURCEW(101),
				MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
				grpBytes.Data(),
				static_cast<DWORD>(grpBytes.Size())
			) != FALSE;
		}

		return EndUpdateResourceW(hUpdate, ok ? FALSE : TRUE) != FALSE && ok;
	}

	bool IsSourceExtension(const Path& p)
	{
		StringView ext = p.ExtensionView();
		return ext == ".cpp" || ext == ".c" || ext == ".cc" ||
			ext == ".hpp" || ext == ".h" || ext == ".inl";
	}

	bool IsHeaderExtension(const Path& p)
	{
		StringView ext = p.ExtensionView();
		return ext == ".hpp" || ext == ".h" || ext == ".inl";
	}

	bool RunProcessCapture(const WString& commandLine, const Path& workingDir, String& outLog, DWORD& outExitCode)
	{
		SECURITY_ATTRIBUTES sa{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
		HANDLE readPipe = nullptr;
		HANDLE writePipe = nullptr;
		if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) { return false; }
		SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

		STARTUPINFOW si{};
		si.cb = sizeof(STARTUPINFOW);
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = writePipe;
		si.hStdError = writePipe;
		si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

		PROCESS_INFORMATION pi{};
		WString mutableCmd = commandLine;
		WString wideDir = workingDir.Empty() ? WString{} : workingDir.ToWide();

		BOOL started = CreateProcessW(
			nullptr,
			mutableCmd.Data(),
			nullptr,
			nullptr,
			TRUE,
			CREATE_NO_WINDOW,
			nullptr,
			wideDir.Empty() ? nullptr : wideDir.CStr(),
			&si,
			&pi
		);

		CloseHandle(writePipe);

		if (!started)
		{
			CloseHandle(readPipe);
			return false;
		}

		C buffer[2048];
		DWORD bytesRead = 0;
		while (ReadFile(readPipe, buffer, sizeof(buffer) - 1, &bytesRead, nullptr) && bytesRead > 0)
		{
			buffer[bytesRead] = '\0';
			outLog.AppendRaw(buffer, bytesRead);
		}

		WaitForSingleObject(pi.hProcess, INFINITE);
		GetExitCodeProcess(pi.hProcess, &outExitCode);

		CloseHandle(readPipe);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		return true;
	}
}

Path ProjectBuilder::ResolveNihilityRoot()
{
	Path root = FileIO::ResolvePath("engine://").StripTrailingSeparators();

	if (root.HasFilename() && root.HasParentPath())
	{
		StringView leaf = root.FilenameView();
		if (HashCI(leaf) == "assets"_HashCI)
		{
			root = root.ParentPath();
		}
	}

	return root.Normalize();
}

String ProjectBuilder::GenerateGuidString()
{
	GUID guid{};
	CoCreateGuid(&guid);

	C buf[64]{};
	std::snprintf(buf, sizeof(buf),
		"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
		guid.Data1, guid.Data2, guid.Data3,
		guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
		guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
	return String(buf);
}

bool ProjectBuilder::GenerateProjectFiles(const Project& project)
{
	const String& name = project.config.name;
	const Path srcDir = project.rootDirectory / "src";
	const Path binDir = project.rootDirectory / "bin";

	FileSystem::CreateDirectories(srcDir);
	FileSystem::CreateDirectories(binDir);

	const Path cppPath = srcDir / (name + ".cpp");
	if (!FileSystem::Exists(cppPath))
	{
		String cppText;
		cppText.Reserve(2048);
		cppText.Append(
			"#include \"Projects/GameModule.hpp\"\n"
			"#include \"Projects/ProjectManager.hpp\"\n\n"
			"#include \"Nihility.hpp\"\n"
			"#include \"Resources/Scene.hpp\"\n"
			"#include \"Rendering/Renderer.hpp\"\n"
			"#include \"Platform/Input.hpp\"\n\n"
			"class DefaultScene : public Scene\n"
			"{\n"
			"public:\n"
			"\tvoid OnStart() override\n"
			"\t{\n"
			"\t\tEntity player{};\n"
			"\t\tComponentView<PlayerController> existingPlayers = Registry::View<PlayerController>();\n"
			"\t\tif (existingPlayers.Size() > 0)\n"
			"\t\t{\n"
			"\t\t\tplayer = Registry::GetEntity(existingPlayers.GetEntity(0));\n"
			"\t\t}\n"
			"\t\telse\n"
			"\t\t{\n"
			"\t\t\tplayer = SpawnPlayer({ 128.0f, 128.0f });\n"
			"\t\t}\n"
			"\t\tRenderer::SetActiveCamera(SetupCamera(player));\n"
			"\t}\n\n"
			"\tvoid OnUpdate() override {}\n"
			"};\n\n"
			"namespace\n"
			"{\n"
			"\tvoid OnModuleLoad()\n"
			"\t{\n"
			"\t\tSceneManager::RegisterSceneType<DefaultScene>(\"DefaultScene\");\n"
			"\t}\n\n"
			"\tvoid OnModuleUnload() {}\n\n"
			"\tvoid OnGameStart()\n"
			"\t{\n"
			"\t\tInput::BindAxis(\"Horizontal\", ButtonCode::A, -1.0f);\n"
			"\t\tInput::BindAxis(\"Horizontal\", ButtonCode::D, 1.0f);\n"
			"\t\tInput::BindAxis(\"Horizontal\", AxisCode::LeftJoystickX, 1.0f);\n"
			"\t\tInput::BindAxis(\"Horizontal\", ButtonCode::GamepadDPadLeft, -1.0f);\n"
			"\t\tInput::BindAxis(\"Horizontal\", ButtonCode::GamepadDPadRight, 1.0f);\n"
			"\t\tInput::BindAxis(\"Vertical\", ButtonCode::W, -1.0f);\n"
			"\t\tInput::BindAxis(\"Vertical\", ButtonCode::S, 1.0f);\n"
			"\t\tInput::BindAxis(\"Vertical\", AxisCode::LeftJoystickY, 1.0f);\n"
			"\t\tInput::BindAxis(\"Vertical\", ButtonCode::GamepadDPadUp, -1.0f);\n"
			"\t\tInput::BindAxis(\"Vertical\", ButtonCode::GamepadDPadDown, 1.0f);\n"
			"\t\tInput::BindAction(\"Jump\", ButtonCode::Space);\n"
			"\t\tInput::BindAction(\"Jump\", ButtonCode::GamepadA);\n\n"
			"\t\tconst String& startScene = ProjectManager::Active().config.startScene;\n"
			"\t\tif (!startScene.Empty() && SceneManager::LoadScene(\"assets://\" + startScene))\n"
			"\t\t{\n"
			"\t\t\treturn;\n"
			"\t\t}\n"
			"\t\tSceneManager::ChangeScene(std::make_shared<DefaultScene>());\n"
			"\t}\n\n"
			"\tvoid OnGameUpdate() {}\n"
			"\tvoid OnGameStop() {}\n"
			"}\n\n"
			"NH_GAME_API bool NihilityQueryGameModule(GameModuleAPI* outApi)\n"
			"{\n"
			"\tif (!outApi || outApi->abiVersion != GameModuleAbiVersion)\n"
			"\t{\n"
			"\t\treturn false;\n"
			"\t}\n\n"
			"\toutApi->moduleName     = \"", name, "\";\n"
			"\toutApi->OnModuleLoad   = &OnModuleLoad;\n"
			"\toutApi->OnModuleUnload = &OnModuleUnload;\n"
			"\toutApi->OnGameStart    = &OnGameStart;\n"
			"\toutApi->OnGameUpdate   = &OnGameUpdate;\n"
			"\toutApi->OnGameStop     = &OnGameStop;\n"
			"\treturn true;\n"
			"}\n");

		if (!FileIO::WriteFileSync(cppPath.View(), cppText.Data(), cppText.Size()))
		{
			Logger::Error("ProjectBuilder: failed to write ", cppPath);
			return false;
		}
	}

	const Path vcxprojPath = project.rootDirectory / (name + ".vcxproj");
	if (!FileSystem::Exists(vcxprojPath))
	{
		Path engineRoot = ResolveNihilityRoot();
		engineRoot.MakePreferred();
		String rootStr = engineRoot.Str();
		if (!rootStr.Empty() && rootStr.Back() != '\\') { rootStr.Push('\\'); }

		const String guid = GenerateGuidString();

		String xmlText;
		xmlText.Reserve(4096);
		xmlText.Append(
			"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
			"<Project DefaultTargets=\"Build\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n"
			"  <ItemGroup Label=\"ProjectConfigurations\">\n"
			"    <ProjectConfiguration Include=\"Debug|x64\">\n"
			"      <Configuration>Debug</Configuration>\n"
			"      <Platform>x64</Platform>\n"
			"    </ProjectConfiguration>\n"
			"    <ProjectConfiguration Include=\"Release|x64\">\n"
			"      <Configuration>Release</Configuration>\n"
			"      <Platform>x64</Platform>\n"
			"    </ProjectConfiguration>\n"
			"  </ItemGroup>\n"
			"  <PropertyGroup Label=\"Globals\">\n"
			"    <ProjectGuid>", guid, "</ProjectGuid>\n"
			"    <RootNamespace>", name, "</RootNamespace>\n"
			"    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>\n"
			"    <NihilityRoot>", rootStr, "</NihilityRoot>\n"
			"  </PropertyGroup>\n"
			"  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n"
			"  <PropertyGroup Condition=\"'$(Configuration)|$(Platform)'=='Debug|x64'\" Label=\"Configuration\">\n"
			"    <ConfigurationType>DynamicLibrary</ConfigurationType>\n"
			"    <UseDebugLibraries>true</UseDebugLibraries>\n"
			"    <PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset>\n"
			"    <CharacterSet>Unicode</CharacterSet>\n"
			"  </PropertyGroup>\n"
			"  <PropertyGroup Condition=\"'$(Configuration)|$(Platform)'=='Release|x64'\" Label=\"Configuration\">\n"
			"    <ConfigurationType>DynamicLibrary</ConfigurationType>\n"
			"    <UseDebugLibraries>false</UseDebugLibraries>\n"
			"    <PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset>\n"
			"    <WholeProgramOptimization>true</WholeProgramOptimization>\n"
			"    <CharacterSet>Unicode</CharacterSet>\n"
			"  </PropertyGroup>\n"
			"  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n"
			"  <PropertyGroup>\n"
			"    <OutDir>$(ProjectDir)bin\\</OutDir>\n"
			"    <IntDir>$(ProjectDir)cache\\obj\\$(Configuration)\\</IntDir>\n"
			"    <TargetName>", name, "</TargetName>\n"
			"  </PropertyGroup>\n"
			"  <ItemDefinitionGroup Condition=\"'$(Configuration)|$(Platform)'=='Debug|x64'\">\n"
			"    <ClCompile>\n"
			"      <LanguageStandard>stdcpp23</LanguageStandard>\n"
			"      <RuntimeLibrary>MultiThreadedDebugDLL</RuntimeLibrary>\n"
			"      <WarningLevel>Level3</WarningLevel>\n"
			"      <Optimization>Disabled</Optimization>\n"
			"      <PreprocessorDefinitions>NH_GAME_EXPORTS;_WINDOWS;_USRDLL;%(PreprocessorDefinitions)</PreprocessorDefinitions>\n"
			"      <AdditionalIncludeDirectories>$(NihilityRoot)Nihility;$(NihilityRoot)Lib;$(NihilityRoot)Assets;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>\n"
			"      <DisableSpecificWarnings>4251</DisableSpecificWarnings>\n"
			"    </ClCompile>\n"
			"    <Link>\n"
			"      <SubSystem>Windows</SubSystem>\n"
			"      <GenerateDebugInformation>true</GenerateDebugInformation>\n"
			"      <ProgramDatabaseFile>$(OutDir)$(TargetName)$(PdbSuffix).pdb</ProgramDatabaseFile>\n"
			"      <AdditionalLibraryDirectories>$(NihilityRoot)Bin\\Debug;%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>\n"
			"      <AdditionalDependencies>Nihility.lib;%(AdditionalDependencies)</AdditionalDependencies>\n"
			"    </Link>\n"
			"  </ItemDefinitionGroup>\n"
			"  <ItemDefinitionGroup Condition=\"'$(Configuration)|$(Platform)'=='Release|x64'\">\n"
			"    <ClCompile>\n"
			"      <LanguageStandard>stdcpp23</LanguageStandard>\n"
			"      <RuntimeLibrary>MultiThreadedDLL</RuntimeLibrary>\n"
			"      <WarningLevel>Level3</WarningLevel>\n"
			"      <Optimization>MaxSpeed</Optimization>\n"
			"      <PreprocessorDefinitions>NDEBUG;NH_GAME_EXPORTS;_WINDOWS;_USRDLL;%(PreprocessorDefinitions)</PreprocessorDefinitions>\n"
			"      <AdditionalIncludeDirectories>$(NihilityRoot)Nihility;$(NihilityRoot)Lib;$(NihilityRoot)Assets;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>\n"
			"      <DisableSpecificWarnings>4251</DisableSpecificWarnings>\n"
			"    </ClCompile>\n"
			"    <Link>\n"
			"      <SubSystem>Windows</SubSystem>\n"
			"      <GenerateDebugInformation>true</GenerateDebugInformation>\n"
			"      <ProgramDatabaseFile>$(OutDir)$(TargetName)$(PdbSuffix).pdb</ProgramDatabaseFile>\n"
			"      <AdditionalLibraryDirectories>$(NihilityRoot)Bin\\Release;%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>\n"
			"      <AdditionalDependencies>Nihility.lib;%(AdditionalDependencies)</AdditionalDependencies>\n"
			"    </Link>\n"
			"  </ItemDefinitionGroup>\n"
			"  <ItemGroup>\n"
			"    <ClCompile Include=\"src\\*.cpp\" />\n"
			"    <ClInclude Include=\"src\\*.hpp\" />\n"
			"    <ClInclude Include=\"src\\*.h\" />\n"
			"  </ItemGroup>\n"
			"  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n"
			"</Project>\n");

		if (!FileIO::WriteFileSync(vcxprojPath.View(), xmlText.Data(), xmlText.Size()))
		{
			Logger::Error("ProjectBuilder: failed to write ", vcxprojPath);
			return false;
		}
	}

	return true;
}

Path ProjectBuilder::FindMSBuild()
{
	static Path cachedPath;
	if (!cachedPath.Empty()) { return cachedPath; }

	CW vswherePath[MAX_PATH]{};
	ExpandEnvironmentStringsW(L"%ProgramFiles(x86)%\\Microsoft Visual Studio\\Installer\\vswhere.exe", vswherePath, MAX_PATH);

	Path vswhere(vswherePath);
	if (!FileSystem::IsFile(vswhere))
	{
		Logger::Error("ProjectBuilder: vswhere.exe not found at ", vswhere);
		return {};
	}

	auto QueryVsWhere = [&](const wchar_t* findPattern) -> Path
	{
		WString cmd = L"\"";
		cmd += vswherePath;
		cmd += L"\" -latest -prerelease -requires Microsoft.Component.MSBuild -find ";
		cmd += findPattern;

		String output;
		DWORD exitCode = 1;
		if (!RunProcessCapture(cmd, {}, output, exitCode) || exitCode != 0)
		{
			return {};
		}

		U64 eol = output.FindFirstOf("\r\n");
		String firstLine = (eol == String::Npos) ? output : output.SubString(0, eol);
		Path candidate(firstLine);
		if (!candidate.Empty() && FileSystem::IsFile(candidate))
		{
			return candidate;
		}
		return {};
	};

	cachedPath = QueryVsWhere(L"MSBuild\\**\\Bin\\amd64\\MSBuild.exe");
	if (cachedPath.Empty())
	{
		cachedPath = QueryVsWhere(L"MSBuild\\**\\Bin\\MSBuild.exe");
	}
	if (cachedPath.Empty())
	{
		Logger::Error("ProjectBuilder: vswhere failed to locate MSBuild.exe");
	}
	return cachedPath;
}

bool ProjectBuilder::NeedsRebuild(const Project& project)
{
	if (!project.isLoaded || project.config.moduleBinary.Empty()) { return false; }

	Path vcxproj = project.rootDirectory / (project.config.name + ".vcxproj");
	if (!FileSystem::IsFile(vcxproj)) { return false; }

	Path dllPath = FileIO::ResolvePath("project://" + project.config.moduleBinary);
	if (dllPath.Empty() || !FileSystem::IsFile(dllPath))
	{
		return true;
	}

	const U64 dllTime = FileSystem::LastWriteTime(dllPath);
	if (dllTime == 0) { return true; }

	if (FileSystem::LastWriteTime(vcxproj) > dllTime)
	{
		return true;
	}

#ifdef NH_DEBUG
	constexpr const char* cfgDir = "Debug";
#else
	constexpr const char* cfgDir = "Release";
#endif

	Path engineRoot = ResolveNihilityRoot();
	Path engineLib = engineRoot / "bin" / cfgDir / "Nihility.lib";
	Path engineDll = engineRoot / "bin" / cfgDir / "Nihility.dll";
	if (FileSystem::IsFile(engineLib) && FileSystem::LastWriteTime(engineLib) > dllTime)
	{
		return true;
	}
	if (FileSystem::IsFile(engineDll) && FileSystem::LastWriteTime(engineDll) > dllTime)
	{
		return true;
	}

	Path engineHeadersDir = engineRoot / "Nihility";
	if (FileSystem::IsDirectory(engineHeadersDir))
	{
		for (const DirectoryEntry& entry : FileSystem::WalkDirectory(engineHeadersDir))
		{
			if (!entry.isRegularFile || !IsHeaderExtension(entry.path)) { continue; }
			if (entry.lastWriteTime > dllTime)
			{
				return true;
			}
		}
	}

	Path srcDir = project.rootDirectory / "src";
	if (!FileSystem::IsDirectory(srcDir)) { return false; }

	for (const DirectoryEntry& entry : FileSystem::WalkDirectory(srcDir))
	{
		if (!entry.isRegularFile || !IsSourceExtension(entry.path)) { continue; }
		if (entry.lastWriteTime > dllTime)
		{
			return true;
		}
	}

	return false;
}

bool ProjectBuilder::BuildGameModule(
	const Project& project,
	U64 pdbGeneration,
	bool forceRebuild,
	BuildConfiguration config,
	const Path& outDirOverride,
	String* outBuildLog)
{
	Path msbuild = FindMSBuild();
	if (msbuild.Empty())
	{
		if (outBuildLog) { *outBuildLog = "Could not locate MSBuild.exe via vswhere."; }
		return false;
	}

	Path vcxproj = project.rootDirectory / (project.config.name + ".vcxproj");
	if (!FileSystem::IsFile(vcxproj))
	{
		Logger::Warn("ProjectBuilder: no .vcxproj found at ", vcxproj);
		if (outBuildLog) { *outBuildLog = "Project .vcxproj file not found."; }
		return false;
	}

	const wchar_t* cfg = L"Release";
	if (config == BuildConfiguration::Debug)
	{
		cfg = L"Debug";
	}
	else if (config == BuildConfiguration::Current)
	{
#ifdef NH_DEBUG
		cfg = L"Debug";
#else
		cfg = L"Release";
#endif
	}

	WString pdbSuffix(FORMAT, L"_", pdbGeneration);

	WString cmd(FORMAT, L"\"", msbuild.ToWide(), L"\" \"", vcxproj.ToWide(), L"\"");
	if (forceRebuild)
	{
		cmd += L" /t:Rebuild";
	}
	cmd.Append(L" /p:Configuration=", cfg, L" /p:Platform=x64 /p:BuildProjectReferences=false /p:PdbSuffix=", pdbSuffix);

	Path engineRoot = ResolveNihilityRoot().Preferred();
	if (!engineRoot.Empty())
	{
		WString solDir = engineRoot.ToWide();
		while (!solDir.Empty() && (solDir.Back() == L'\\' || solDir.Back() == L'/')) { solDir.Pop(); }
		// Double trailing backslash inside quotes so Windows CommandLineToArgvW passes a single trailing '\'
		cmd.Append(L" \"/p:SolutionDir=", solDir, L"\\\\\"");
	}

	if (!outDirOverride.Empty())
	{
		Path normalizedOut = outDirOverride.Preferred();
		WString outStr = normalizedOut.ToWide();
		while (!outStr.Empty() && (outStr.Back() == L'\\' || outStr.Back() == L'/')) { outStr.Pop(); }
		cmd.Append(L" \"/p:OutDir=", outStr, L"\\\\\"");
	}

	cmd += L" /m /nologo /v:minimal";

	Logger::Trace("Building game module '", project.config.name, "'...");

	String buildLog;
	DWORD exitCode = 1;
	if (!RunProcessCapture(cmd, project.rootDirectory, buildLog, exitCode))
	{
		Logger::Error("ProjectBuilder: failed to spawn MSBuild.exe");
		if (outBuildLog) { *outBuildLog = "Failed to spawn MSBuild.exe."; }
		return false;
	}

	if (outBuildLog) { *outBuildLog = buildLog; }

	if (exitCode != 0)
	{
		Logger::Error("ProjectBuilder: build failed for '", project.config.name, "':\n", buildLog);
		return false;
	}

	Logger::Trace("ProjectBuilder: built '", project.config.name, "' successfully.");
	return true;
}

bool ProjectBuilder::LaunchRuntime(const Project& project, String& outError)
{
	outError.Clear();
	if (!project.isLoaded || project.projectFilePath.Empty())
	{
		outError = "No active project loaded.";
		return false;
	}

	if (NeedsRebuild(project))
	{
		String buildLog;
		if (!BuildGameModule(project, 0, false, BuildConfiguration::Current, {}, &buildLog))
		{
			outError = "Game module build failed. See console log for details.";
			return false;
		}
	}

	Path runtimeExe = FileIO::GetExecutableDirectory() / "NihilityRuntime.exe";
	if (!FileSystem::IsFile(runtimeExe))
	{
#ifdef NH_DEBUG
		constexpr const char* cfgDir = "Debug";
#else
		constexpr const char* cfgDir = "Release";
#endif
		runtimeExe = ResolveNihilityRoot() / "bin" / cfgDir / "NihilityRuntime.exe";
	}

	if (!FileSystem::IsFile(runtimeExe))
	{
		outError = "NihilityRuntime.exe not found. Build the NihilityRuntime project first.";
		Logger::Error("ProjectBuilder::LaunchRuntime: ", outError);
		return false;
	}

	WString runtimeWide = runtimeExe.ToWide();
	WString rootWide = project.rootDirectory.ToWide();
	WString cmd(FORMAT, L"\"", runtimeWide, L"\" --project \"", project.projectFilePath.ToWide(), L"\"");

	STARTUPINFOW si{};
	si.cb = sizeof(STARTUPINFOW);
	PROCESS_INFORMATION pi{};

	BOOL started = CreateProcessW(
		runtimeWide.CStr(),
		cmd.Data(),
		nullptr,
		nullptr,
		FALSE,
		CREATE_NEW_CONSOLE,
		nullptr,
		rootWide.CStr(),
		&si,
		&pi
	);

	if (!started)
	{
		outError.FormatAssign("Failed to launch NihilityRuntime.exe (Win32 error {}).", GetLastError());
		Logger::Error("ProjectBuilder::LaunchRuntime: ", outError);
		return false;
	}

	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	Logger::Trace("Launched standalone Runtime for '", project.config.name, "'.");
	return true;
}

bool ProjectBuilder::PackageGame(const Project& project, const Path& outputParentDir, Path& outPackageDir, String& outLog)
{
	outLog.Clear();
	outPackageDir.Clear();

	if (!project.isLoaded)
	{
		outLog = "No active project loaded.";
		return false;
	}

	if (outputParentDir.Empty())
	{
		outLog = "Select an output folder first.";
		return false;
	}

	if (!Shader::IsCompilerAvailable())
	{
		outLog = "Slang shader compiler is unavailable; cannot precompile shaders for export.";
		return false;
	}

	const Path engineRoot = ResolveNihilityRoot();
	const Path releaseBinDir = engineRoot / "bin" / "Release";
	const Path runtimeExeSrc = releaseBinDir / "NihilityRuntime.exe";
	const Path engineDllSrc = releaseBinDir / "Nihility.dll";
	const Path sndfileDllSrc = releaseBinDir / "sndfile.dll";

	if (!FileSystem::IsFile(runtimeExeSrc) ||
		!FileSystem::IsFile(engineDllSrc) ||
		!FileSystem::IsFile(sndfileDllSrc))
	{
		outLog = "Release engine binaries missing in bin/Release (need NihilityRuntime.exe, Nihility.dll, sndfile.dll). Build Release|x64 first.";
		Logger::Error("ProjectBuilder::PackageGame: ", outLog);
		return false;
	}

	const Path packageDir = (outputParentDir / project.config.name).Normalize();
	const Path pkgBinDir = packageDir / "bin";
	const Path pkgEngineDir = packageDir / "engine";
	const Path pkgEngineShadersDir = pkgEngineDir / "shaders";
	const Path pkgAssetsDir = packageDir / "assets";
	const Path pkgConfigDir = packageDir / "config";

	if (!FileSystem::CreateDirectories(pkgBinDir) ||
		!FileSystem::CreateDirectories(pkgEngineShadersDir) ||
		!FileSystem::CreateDirectories(pkgAssetsDir) ||
		!FileSystem::CreateDirectories(pkgConfigDir))
	{
		outLog = "Failed to create export output directories.";
		return false;
	}

	auto CopyOverwrite = [&](const Path& src, const Path& dst) -> bool
	{
		if (dst.HasParentPath()) { FileSystem::CreateDirectories(dst.ParentPath()); }
		if (!FileSystem::Copy(src, dst, true))
		{
			outLog.FormatAssign("Failed to copy '{}' to '{}'.", src.Filename(), dst);
			Logger::Error("ProjectBuilder::PackageGame: ", outLog);
			return false;
		}
		return true;
	};

	const Path exportedExePath = packageDir / (project.config.name + ".exe");
	if (!CopyOverwrite(runtimeExeSrc, exportedExePath)) { return false; }
	if (!CopyOverwrite(engineDllSrc, packageDir / "Nihility.dll")) { return false; }
	if (!CopyOverwrite(sndfileDllSrc, packageDir / "sndfile.dll")) { return false; }

	if (!project.config.iconPath.Empty())
	{
		Path customIcon = project.ResolveAssetPath(project.config.iconPath);
		if (FileSystem::IsFile(customIcon))
		{
			if (EmbedCustomIconInExecutable(exportedExePath, customIcon))
			{
				Logger::Trace("ProjectBuilder::PackageGame: embedded custom icon '", project.config.iconPath, "' into ", exportedExePath.Filename());
			}
			else
			{
				Logger::Warn("ProjectBuilder::PackageGame: failed to embed custom icon '", customIcon, "'; keeping default Nihility icon.");
			}
		}
	}

	const Path vcxproj = project.rootDirectory / (project.config.name + ".vcxproj");
	if (FileSystem::IsFile(vcxproj))
	{
		// Build into the project's own bin/ (avoiding /p:OutDir override, which breaks ProjectReference Nihility.lib lookup).
		// Preserve any existing DLL (e.g. Debug build used by the Editor) and restore it afterward.
		const Path projectDllPath = project.rootDirectory / "bin" / (project.config.name + ".dll");
		const Path backupDllPath = project.rootDirectory / "cache" / (project.config.name + "_export_backup.dll");
		bool hadBackup = false;
		if (FileSystem::IsFile(projectDllPath))
		{
			FileSystem::CreateDirectories(project.rootDirectory / "cache");
			hadBackup = FileSystem::Copy(projectDllPath, backupDllPath, true);
		}

		String buildLog;
		const bool built = BuildGameModule(project, 0, true, BuildConfiguration::Release, {}, &buildLog);
		if (!built)
		{
			if (hadBackup)
			{
				FileSystem::Copy(backupDllPath, projectDllPath, true);
				FileSystem::Remove(backupDllPath);
			}
			outLog = "Release game module build failed:\n" + buildLog;
			return false;
		}

		const bool copied = CopyOverwrite(projectDllPath, pkgBinDir / (project.config.name + ".dll"));
		if (hadBackup)
		{
			FileSystem::Copy(backupDllPath, projectDllPath, true);
			FileSystem::Remove(backupDllPath);
		}
		if (!copied) { return false; }
	}
	else if (!project.config.moduleBinary.Empty())
	{
		Path existingDll = FileIO::ResolvePath("project://" + project.config.moduleBinary);
		if (FileSystem::IsFile(existingDll))
		{
			if (!CopyOverwrite(existingDll, pkgBinDir / (project.config.name + ".dll"))) { return false; }
		}
	}

	Shader::RefreshSession(true);
	U32 precompiledShaders = 0;

	const Path engineShadersSrc = FileIO::ResolvePath("engine://shaders");
	if (!engineShadersSrc.Empty() && FileSystem::IsDirectory(engineShadersSrc))
	{
		for (const DirectoryEntry& entry : FileSystem::WalkDirectory(engineShadersSrc))
		{
			if (!entry.isRegularFile || entry.path.ExtensionView() != ".slang") { continue; }

			StringView stem = entry.path.StemView();
			if (stem == "grid" || stem == "tilemap_debug") { continue; }

			Path rel = FileSystem::Relative(entry.path, engineShadersSrc);
			if (rel.Empty()) { continue; }

			Path outShader = (pkgEngineShadersDir / rel).ReplaceExtension(".nhshader");
			if (outShader.HasParentPath()) { FileSystem::CreateDirectories(outShader.ParentPath()); }

			if (!Shader::PrecompileFileToFile(entry.path, outShader))
			{
				outLog.FormatAssign("Failed to precompile engine shader '{}'.", rel.GenericString());
				return false;
			}
			++precompiledShaders;
		}
	}

	auto CopyDirContents = [&](const Path& srcDir, const Path& dstDir) -> bool
	{
		if (!FileSystem::IsDirectory(srcDir)) { return true; }
		for (const DirectoryEntry& entry : FileSystem::WalkDirectory(srcDir))
		{
			if (!entry.isRegularFile) { continue; }
			Path rel = FileSystem::Relative(entry.path, srcDir);
			if (rel.Empty()) { continue; }
			if (!CopyOverwrite(entry.path, dstDir / rel)) { return false; }
		}
		return true;
	};

	const Path engineAssetsRoot = FileIO::ResolvePath("engine://");
	if (!CopyDirContents(engineAssetsRoot / "fonts", pkgEngineDir / "fonts")) { return false; }
	if (!CopyDirContents(engineAssetsRoot / "textures", pkgEngineDir / "textures")) { return false; }
	if (!CopyDirContents(engineAssetsRoot / "icons", pkgEngineDir / "icons")) { return false; }
	const Path engineUiSrc = engineAssetsRoot / "ui";
	if (FileSystem::IsDirectory(engineUiSrc))
	{
		for (const DirectoryEntry& entry : FileSystem::WalkDirectory(engineUiSrc))
		{
			if (!entry.isRegularFile) { continue; }
			Path rel = FileSystem::Relative(entry.path, engineUiSrc);
			if (rel.Empty()) { continue; }
			if (HashCI(entry.path.ExtensionView()) == ".nhui"_HashCI)
			{
				Path outUI = (pkgEngineDir / "ui" / rel).ReplaceExtension(".nhuib");
				if (outUI.HasParentPath()) { FileSystem::CreateDirectories(outUI.ParentPath()); }
				String uiErr;
				if (!UILayout::CompileFileToBinary(entry.path, outUI, &uiErr))
				{
					Logger::Warn("ProjectBuilder::PackageGame: failed to compile engine UI '", rel.GenericString(), "': ", uiErr);
					if (!CopyOverwrite(entry.path, pkgEngineDir / "ui" / rel)) { return false; }
				}
			}
			else
			{
				if (!CopyOverwrite(entry.path, pkgEngineDir / "ui" / rel)) { return false; }
			}
		}
	}
	if (FileSystem::IsFile(engineAssetsRoot / "Settings.cfg"))
	{
		if (!CopyOverwrite(engineAssetsRoot / "Settings.cfg", pkgEngineDir / "Settings.cfg")) { return false; }
	}

	U32 cookedPrefabs = 0;
	U32 cookedAnims = 0;
	U32 cookedUIs = 0;
	if (FileSystem::IsDirectory(project.assetDirectory))
	{
		for (const DirectoryEntry& entry : FileSystem::WalkDirectory(project.assetDirectory))
		{
			if (!entry.isRegularFile) { continue; }
			Path rel = FileSystem::Relative(entry.path, project.assetDirectory);
			if (rel.Empty()) { continue; }

			StringView filename = entry.path.FilenameView();
			if (filename.StartsWith("temp_editor.")) { continue; }

			StringView ext = entry.path.ExtensionView();
			switch (HashCI(ext))
			{
			case ".slang"_HashCI:
			{
				Path outShader = (pkgAssetsDir / rel).ReplaceExtension(".nhshader");
				if (!Shader::PrecompileFileToFile(entry.path, outShader))
				{
					outLog.FormatAssign("Failed to precompile project shader '{}'.", rel.GenericString());
					return false;
				}
				++precompiledShaders;
			} break;
			case ".nhprefab"_HashCI:
			case ".prefab"_HashCI:
			{
				Path outPrefab = pkgAssetsDir / rel;
				if (!PrefabManager::CookFileToBinary(entry.path, outPrefab))
				{
					outLog.FormatAssign("Failed to cook binary prefab '{}'.", rel.GenericString());
					return false;
				}
				++cookedPrefabs;
			} break;
			case ".nhanim"_HashCI:
			case ".anim"_HashCI:
			{
				Path outAnim = pkgAssetsDir / rel;
				if (!AnimationManager::CookFileToBinary(entry.path, outAnim))
				{
					outLog.FormatAssign("Failed to cook binary animation '{}'.", rel.GenericString());
					return false;
				}
				++cookedAnims;
			} break;
			case ".nhui"_HashCI:
			{
				Path outUI = (pkgAssetsDir / rel).ReplaceExtension(".nhuib");
				String uiErr;
				if (!UILayout::CompileFileToBinary(entry.path, outUI, &uiErr))
				{
					outLog.FormatAssign("Failed to compile UI layout '{}': {}", rel.GenericString(), uiErr);
					return false;
				}
				++cookedUIs;
			} break;
			case ".h"_HashCI:
			case ".hpp"_HashCI:
				break;
			default:
			{
				if (!CopyOverwrite(entry.path, pkgAssetsDir / rel)) { return false; }
			} break;
			}
		}
	}

	if (!CopyDirContents(project.configDirectory, pkgConfigDir)) { return false; }

	ProjectConfig packagedCfg = project.config;
	packagedCfg.moduleBinary = "bin/" + project.config.name + ".dll";
	const String manifestText = ProjectSerializer::SerializeToString(packagedCfg);
	const Path packagedProjPath = packageDir / (project.config.name + ".proj");
	if (!FileIO::WriteFileSync(packagedProjPath.View(), manifestText.Data(), manifestText.Size()))
	{
		outLog = "Failed to write packaged .proj manifest.";
		return false;
	}

	outPackageDir = packageDir;
	outLog.FormatAssign("Exported '{}' ({} shaders, {} prefabs, {} animators, {} UI layouts) to {}", project.config.name, precompiledShaders, cookedPrefabs, cookedAnims, cookedUIs, packageDir);
	Logger::Trace("ProjectBuilder::PackageGame: ", outLog);
	return true;
}