#include "Nihility.hpp"
#include "Core/CrashHandler.hpp"
#include "Editor.hpp"

int main(int argc, char** argv)
{
	CrashHandler::Install("Nihility Editor", true);

	EngineLaunchConfig config{};
	config.applicationName = L"Nihility Editor";
	config.editorMode = true;
	config.editorHooks = Editor::GetHooks();

	for (int i = 1; i + 1 < argc; ++i)
	{
		switch (Hash(StringView(argv[i])))
		{
		case "--project"_Hash:     config.startupProjectPath = argv[++i]; break;
		case "--engine-root"_Hash: config.engineRootOverride = argv[++i]; break;
		default: break;
		}
	}

	return Nihility::Run(config);
}
