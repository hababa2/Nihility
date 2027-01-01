#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

class NH_API CrashHandler
{
public:
	// Install SEH, terminate, CRT invalid-parameter, purecall, and signal handlers.
	// Safe to call multiple times (idempotent).
	static void Install(StringView appName = "Nihility", bool showDialogOnCrash = true);
	static void Uninstall();

	// Optionally override where crash dumps & reports are saved (default: <exeDir>/crashes/)
	static void SetDumpDirectory(StringView directoryPath);
	static String GetDumpDirectory();

	// Optionally register a log history provider (e.g. DevConsole) for crash reports.
	using LogHistoryProvider = void(*)(Vector<String>& outLogs, U64 maxCount);
	static void SetLogHistoryProvider(LogHistoryProvider provider);

	// Write a live minidump (.dmp) + human-readable report (.txt) without terminating.
	// Returns the path to the written .txt report (empty on failure).
	static String WriteDiagnosticDump(StringView reason = "Manual diagnostic dump");

	// Intentionally triggers an access violation (for testing crash handling).
	static void TriggerTestCrash();

	STATIC_CLASS(CrashHandler);
};

