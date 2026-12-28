#include "CrashHandler.hpp"

#include "Core/DevConsole.hpp"
#include "Core/Logger.hpp"
#include "Platform/WindowsInclude.hpp"

#include <DbgHelp.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <atomic>

#pragma comment(lib, "dbghelp.lib")

namespace
{
	std::atomic<bool> gInstalled{ false };
	std::atomic<bool> gHandlingCrash{ false };

	bool gShowDialog = true;
	wchar_t gAppName[128] = L"Nihility";
	wchar_t gDumpDir[MAX_PATH] = L"";
	wchar_t gExePath[MAX_PATH] = L"";
	wchar_t gExeDir[MAX_PATH] = L"";

	LPTOP_LEVEL_EXCEPTION_FILTER gPrevSehFilter = nullptr;
	std::terminate_handler gPrevTerminate = nullptr;
	_invalid_parameter_handler gPrevInvalidParam = nullptr;
	_purecall_handler gPrevPurecall = nullptr;

	void CopyUtf8ToWide(StringView src, wchar_t* dst, U64 dstCap)
	{
		if (dstCap == 0) { return; }
		dst[0] = L'\0';
		if (src.Empty()) { return; }
		int written = MultiByteToWideChar(CP_UTF8, 0, src.Data(), static_cast<int>(src.Size()), dst, static_cast<int>(dstCap - 1));
		if (written > 0) { dst[written] = L'\0'; }
	}

	String WideToUtf8(const wchar_t* src)
	{
		if (!src || !src[0]) { return {}; }
		int needed = WideCharToMultiByte(CP_UTF8, 0, src, -1, nullptr, 0, nullptr, nullptr);
		if (needed <= 1) { return {}; }
		String out;
		out.Resize(static_cast<U64>(needed - 1));
		WideCharToMultiByte(CP_UTF8, 0, src, -1, out.Data(), needed, nullptr, nullptr);
		return out;
	}

	void EnsureDirectoryRecursiveW(const wchar_t* dirPath)
	{
		if (!dirPath || !dirPath[0]) { return; }
		wchar_t tmp[MAX_PATH]{};
		wcsncpy_s(tmp, MAX_PATH, dirPath, _TRUNCATE);
		const U64 len = wcslen(tmp);
		for (U64 i = 0; i < len; ++i)
		{
			if (tmp[i] == L'/' || tmp[i] == L'\\')
			{
				if (i == 0 || (i == 2 && tmp[1] == L':')) { continue; }
				wchar_t saved = tmp[i];
				tmp[i] = L'\0';
				CreateDirectoryW(tmp, nullptr);
				tmp[i] = saved;
			}
		}
		CreateDirectoryW(tmp, nullptr);
	}

	void ResolveDefaultPaths()
	{
		DWORD len = GetModuleFileNameW(nullptr, gExePath, MAX_PATH);
		if (len > 0 && len < MAX_PATH)
		{
			wcsncpy_s(gExeDir, MAX_PATH, gExePath, _TRUNCATE);
			wchar_t* lastSlash = wcsrchr(gExeDir, L'\\');
			if (!lastSlash) { lastSlash = wcsrchr(gExeDir, L'/'); }
			if (lastSlash) { *lastSlash = L'\0'; }
		}

		if (gDumpDir[0] == L'\0')
		{
			if (gExeDir[0] != L'\0')
			{
				_snwprintf_s(gDumpDir, MAX_PATH, _TRUNCATE, L"%s\\crashes", gExeDir);
			}
			else
			{
				wchar_t tempDir[MAX_PATH]{};
				if (GetTempPathW(MAX_PATH, tempDir) > 0)
				{
					_snwprintf_s(gDumpDir, MAX_PATH, _TRUNCATE, L"%sNihility_crashes", tempDir);
				}
			}
		}
	}

	const C* ExceptionCodeToName(DWORD code)
	{
		switch (code)
		{
		case EXCEPTION_ACCESS_VIOLATION:         return "EXCEPTION_ACCESS_VIOLATION";
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
		case EXCEPTION_BREAKPOINT:               return "EXCEPTION_BREAKPOINT";
		case EXCEPTION_DATATYPE_MISALIGNMENT:    return "EXCEPTION_DATATYPE_MISALIGNMENT";
		case EXCEPTION_FLT_DENORMAL_OPERAND:     return "EXCEPTION_FLT_DENORMAL_OPERAND";
		case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
		case EXCEPTION_FLT_INEXACT_RESULT:       return "EXCEPTION_FLT_INEXACT_RESULT";
		case EXCEPTION_FLT_INVALID_OPERATION:    return "EXCEPTION_FLT_INVALID_OPERATION";
		case EXCEPTION_FLT_OVERFLOW:             return "EXCEPTION_FLT_OVERFLOW";
		case EXCEPTION_FLT_STACK_CHECK:          return "EXCEPTION_FLT_STACK_CHECK";
		case EXCEPTION_FLT_UNDERFLOW:            return "EXCEPTION_FLT_UNDERFLOW";
		case EXCEPTION_ILLEGAL_INSTRUCTION:      return "EXCEPTION_ILLEGAL_INSTRUCTION";
		case EXCEPTION_IN_PAGE_ERROR:            return "EXCEPTION_IN_PAGE_ERROR";
		case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "EXCEPTION_INT_DIVIDE_BY_ZERO";
		case EXCEPTION_INT_OVERFLOW:             return "EXCEPTION_INT_OVERFLOW";
		case EXCEPTION_INVALID_DISPOSITION:      return "EXCEPTION_INVALID_DISPOSITION";
		case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
		case EXCEPTION_PRIV_INSTRUCTION:         return "EXCEPTION_PRIV_INSTRUCTION";
		case EXCEPTION_SINGLE_STEP:              return "EXCEPTION_SINGLE_STEP";
		case EXCEPTION_STACK_OVERFLOW:           return "EXCEPTION_STACK_OVERFLOW";
		case 0xE06D7363:                         return "MSVC_CPP_EXCEPTION";
		default:                                 return "UNKNOWN_EXCEPTION";
		}
	}

	void WriteTextToHandle(HANDLE hFile, const C* text)
	{
		if (hFile == INVALID_HANDLE_VALUE || !text) { return; }
		DWORD len = static_cast<DWORD>(std::strlen(text));
		if (len == 0) { return; }
		DWORD written = 0;
		WriteFile(hFile, text, len, &written, nullptr);
	}

	void WriteFormatted(HANDLE hFile, const C* fmt, ...)
	{
		C buf[2048]{};
		va_list args;
		va_start(args, fmt);
		std::vsnprintf(buf, sizeof(buf), fmt, args);
		va_end(args);
		WriteTextToHandle(hFile, buf);
	}

	bool WriteMinidumpFile(const wchar_t* dmpPath, EXCEPTION_POINTERS* ep)
	{
		HANDLE hFile = CreateFileW(dmpPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (hFile == INVALID_HANDLE_VALUE) { return false; }

		MINIDUMP_EXCEPTION_INFORMATION mei{};
		mei.ThreadId = GetCurrentThreadId();
		mei.ExceptionPointers = ep;
		mei.ClientPointers = FALSE;

		const MINIDUMP_TYPE dumpType = static_cast<MINIDUMP_TYPE>(
			MiniDumpWithIndirectlyReferencedMemory |
			MiniDumpScanMemory |
			MiniDumpWithThreadInfo |
			MiniDumpWithUnloadedModules
		);

		BOOL ok = MiniDumpWriteDump(
			GetCurrentProcess(),
			GetCurrentProcessId(),
			hFile,
			dumpType,
			ep ? &mei : nullptr,
			nullptr,
			nullptr
		);

		CloseHandle(hFile);
		return ok == TRUE;
	}

	void CaptureAndWriteStackTrace(HANDLE hFile, const CONTEXT* srcContext, C* outTopFrame, U64 outTopFrameCap)
	{
		if (outTopFrame && outTopFrameCap > 0) { outTopFrame[0] = '\0'; }
		if (!srcContext) { return; }

		HANDLE process = GetCurrentProcess();
		HANDLE thread = GetCurrentThread();

		wchar_t symSearchPath[MAX_PATH * 3]{};
		if (gExeDir[0] != L'\0')
		{
			_snwprintf_s(symSearchPath, MAX_PATH * 3, _TRUNCATE, L"%s;%s\\bin;.", gExeDir, gExeDir);
		}
		else
		{
			wcscpy_s(symSearchPath, MAX_PATH * 3, L".");
		}

		SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
		const BOOL symOk = SymInitializeW(process, symSearchPath, TRUE);

		CONTEXT ctx = *srcContext;
		STACKFRAME64 frame{};
#if defined(_M_X64) || defined(__x86_64__)
		const DWORD machineType = IMAGE_FILE_MACHINE_AMD64;
		frame.AddrPC.Offset    = ctx.Rip;
		frame.AddrPC.Mode      = AddrModeFlat;
		frame.AddrFrame.Offset = ctx.Rbp;
		frame.AddrFrame.Mode   = AddrModeFlat;
		frame.AddrStack.Offset = ctx.Rsp;
		frame.AddrStack.Mode   = AddrModeFlat;
#else
		const DWORD machineType = IMAGE_FILE_MACHINE_I386;
		frame.AddrPC.Offset    = ctx.Eip;
		frame.AddrPC.Mode      = AddrModeFlat;
		frame.AddrFrame.Offset = ctx.Ebp;
		frame.AddrFrame.Mode   = AddrModeFlat;
		frame.AddrStack.Offset = ctx.Esp;
		frame.AddrStack.Mode   = AddrModeFlat;
#endif

		alignas(SYMBOL_INFO) U8 symStorage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
		SYMBOL_INFO* sym = reinterpret_cast<SYMBOL_INFO*>(symStorage);
		sym->SizeOfStruct = sizeof(SYMBOL_INFO);
		sym->MaxNameLen = MAX_SYM_NAME;

		WriteTextToHandle(hFile, "\r\n=== Stack Trace ===\r\n");

		constexpr U32 MaxFrames = 64;
		for (U32 i = 0; i < MaxFrames; ++i)
		{
			if (!StackWalk64(
				machineType,
				process,
				thread,
				&frame,
				&ctx,
				nullptr,
				SymFunctionTableAccess64,
				SymGetModuleBase64,
				nullptr))
			{
				break;
			}

			if (frame.AddrPC.Offset == 0) { break; }

			const DWORD64 addr = frame.AddrPC.Offset;

			C moduleName[128] = "<unknown>";
			DWORD64 moduleBase = 0;
			IMAGEHLP_MODULE64 modInfo{};
			modInfo.SizeOfStruct = sizeof(IMAGEHLP_MODULE64);
			if (symOk && SymGetModuleInfo64(process, addr, &modInfo))
			{
				strncpy_s(moduleName, sizeof(moduleName), modInfo.ModuleName, _TRUNCATE);
				moduleBase = modInfo.BaseOfImage;
			}

			C frameLine[512]{};
			DWORD64 displacement = 0;
			if (symOk && SymFromAddr(process, addr, &displacement, sym))
			{
				IMAGEHLP_LINE64 lineInfo{};
				lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
				DWORD lineDisp = 0;
				if (SymGetLineFromAddr64(process, addr, &lineDisp, &lineInfo))
				{
					std::snprintf(frameLine, sizeof(frameLine),
						"  [%02u] %s!%s + 0x%llX (%s:%lu) [0x%016llX]\r\n",
						i, moduleName, sym->Name,
						static_cast<unsigned long long>(displacement),
						lineInfo.FileName,
						static_cast<unsigned long>(lineInfo.LineNumber),
						static_cast<unsigned long long>(addr));
				}
				else
				{
					std::snprintf(frameLine, sizeof(frameLine),
						"  [%02u] %s!%s + 0x%llX [0x%016llX]\r\n",
						i, moduleName, sym->Name,
						static_cast<unsigned long long>(displacement),
						static_cast<unsigned long long>(addr));
				}
			}
			else
			{
				const DWORD64 relOffset = (moduleBase > 0 && addr >= moduleBase) ? (addr - moduleBase) : addr;
				std::snprintf(frameLine, sizeof(frameLine),
					"  [%02u] %s + 0x%llX [0x%016llX]\r\n",
					i, moduleName,
					static_cast<unsigned long long>(relOffset),
					static_cast<unsigned long long>(addr));
			}

			WriteTextToHandle(hFile, frameLine);
			if (i == 0 && outTopFrame && outTopFrameCap > 0)
			{
				strncpy_s(outTopFrame, outTopFrameCap, frameLine, _TRUNCATE);
			}
		}

		if (symOk)
		{
			SymCleanup(process);
		}
	}

	bool GenerateCrashArtifacts(
		EXCEPTION_POINTERS* ep,
		const C* reasonLabel,
		wchar_t* outTxtPath,
		U64 outTxtCap,
		wchar_t* outDmpPath,
		U64 outDmpCap,
		C* outTopFrame,
		U64 outTopFrameCap)
	{
		ResolveDefaultPaths();
		EnsureDirectoryRecursiveW(gDumpDir);

		SYSTEMTIME st{};
		GetLocalTime(&st);

		wchar_t baseName[128]{};
		_snwprintf_s(baseName, 128, _TRUNCATE,
			L"crash_%04u%02u%02u_%02u%02u%02u_%lu",
			st.wYear, st.wMonth, st.wDay,
			st.wHour, st.wMinute, st.wSecond,
			GetCurrentProcessId());

		_snwprintf_s(outDmpPath, outDmpCap, _TRUNCATE, L"%s\\%s.dmp", gDumpDir, baseName);
		_snwprintf_s(outTxtPath, outTxtCap, _TRUNCATE, L"%s\\%s.txt", gDumpDir, baseName);

		const bool dmpOk = WriteMinidumpFile(outDmpPath, ep);

		HANDLE hTxt = CreateFileW(outTxtPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (hTxt == INVALID_HANDLE_VALUE)
		{
			// Fallback to system temp directory if exe folder is read-only
			wchar_t tempDir[MAX_PATH]{};
			if (GetTempPathW(MAX_PATH, tempDir) > 0)
			{
				wchar_t fallbackDir[MAX_PATH]{};
				_snwprintf_s(fallbackDir, MAX_PATH, _TRUNCATE, L"%sNihility_crashes", tempDir);
				EnsureDirectoryRecursiveW(fallbackDir);
				_snwprintf_s(outDmpPath, outDmpCap, _TRUNCATE, L"%s\\%s.dmp", fallbackDir, baseName);
				_snwprintf_s(outTxtPath, outTxtCap, _TRUNCATE, L"%s\\%s.txt", fallbackDir, baseName);
				WriteMinidumpFile(outDmpPath, ep);
				hTxt = CreateFileW(outTxtPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			}
		}

		if (hTxt == INVALID_HANDLE_VALUE) { return false; }

		const String appUtf8 = WideToUtf8(gAppName);
		const String exeUtf8 = WideToUtf8(gExePath);
		const String dmpUtf8 = WideToUtf8(outDmpPath);

		WriteTextToHandle(hTxt, "========================================\r\n");
		WriteTextToHandle(hTxt, "  NIHILITY CRASH REPORT\r\n");
		WriteTextToHandle(hTxt, "========================================\r\n");
		WriteFormatted(hTxt, "Application : %s\r\n", appUtf8.CStr());
		WriteFormatted(hTxt, "Executable  : %s\r\n", exeUtf8.CStr());
#ifdef NH_DEBUG
		WriteTextToHandle(hTxt, "Build Config: Debug x64\r\n");
#else
		WriteTextToHandle(hTxt, "Build Config: Release x64\r\n");
#endif
		WriteFormatted(hTxt, "Timestamp   : %04u-%02u-%02u %02u:%02u:%02u\r\n",
			st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
		WriteFormatted(hTxt, "Process/Thd : PID %lu / TID %lu\r\n",
			GetCurrentProcessId(), GetCurrentThreadId());
		WriteFormatted(hTxt, "Minidump    : %s (%s)\r\n", dmpUtf8.CStr(), dmpOk ? "written" : "failed");

		if (reasonLabel && reasonLabel[0])
		{
			WriteFormatted(hTxt, "Reason      : %s\r\n", reasonLabel);
		}

		if (ep && ep->ExceptionRecord)
		{
			const EXCEPTION_RECORD* rec = ep->ExceptionRecord;
			WriteTextToHandle(hTxt, "\r\n=== Exception ===\r\n");
			WriteFormatted(hTxt, "Code        : 0x%08lX (%s)\r\n",
				static_cast<unsigned long>(rec->ExceptionCode),
				ExceptionCodeToName(rec->ExceptionCode));
			WriteFormatted(hTxt, "Address     : 0x%016llX\r\n",
				static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(rec->ExceptionAddress)));

			if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2)
			{
				const C* op = "accessing";
				if (rec->ExceptionInformation[0] == 0)      { op = "reading"; }
				else if (rec->ExceptionInformation[0] == 1) { op = "writing"; }
				else if (rec->ExceptionInformation[0] == 8) { op = "executing (DEP)"; }
				WriteFormatted(hTxt, "Detail      : Access violation %s address 0x%016llX\r\n",
					op, static_cast<unsigned long long>(rec->ExceptionInformation[1]));
			}
		}

		if (ep && ep->ContextRecord)
		{
#if defined(_M_X64) || defined(__x86_64__)
			const CONTEXT* c = ep->ContextRecord;
			WriteTextToHandle(hTxt, "\r\n=== Registers (x64) ===\r\n");
			WriteFormatted(hTxt, "RIP=0x%016llX  RSP=0x%016llX  RBP=0x%016llX\r\n", c->Rip, c->Rsp, c->Rbp);
			WriteFormatted(hTxt, "RAX=0x%016llX  RBX=0x%016llX  RCX=0x%016llX  RDX=0x%016llX\r\n", c->Rax, c->Rbx, c->Rcx, c->Rdx);
			WriteFormatted(hTxt, "RSI=0x%016llX  RDI=0x%016llX  R8 =0x%016llX  R9 =0x%016llX\r\n", c->Rsi, c->Rdi, c->R8, c->R9);
			WriteFormatted(hTxt, "R10=0x%016llX  R11=0x%016llX  R12=0x%016llX  R13=0x%016llX\r\n", c->R10, c->R11, c->R12, c->R13);
			WriteFormatted(hTxt, "R14=0x%016llX  R15=0x%016llX  EFLAGS=0x%08lX\r\n", c->R14, c->R15, static_cast<unsigned long>(c->EFlags));
#endif
			CaptureAndWriteStackTrace(hTxt, ep->ContextRecord, outTopFrame, outTopFrameCap);
		}

		// Append recent engine/game log tail from DevConsole
		Vector<String> recentLogs;
		DevConsole::CopyRecentLogs(recentLogs, 80);
		if (!recentLogs.Empty())
		{
			WriteTextToHandle(hTxt, "\r\n=== Recent Log Output ===\r\n");
			for (const String& line : recentLogs)
			{
				WriteTextToHandle(hTxt, line.CStr());
				WriteTextToHandle(hTxt, "\r\n");
			}
		}

		CloseHandle(hTxt);
		return true;
	}

	void ShowCrashMessageBox(const C* summaryTitle, const C* topFrame, const wchar_t* txtPath, const wchar_t* dmpPath)
	{
		if (!gShowDialog || IsDebuggerPresent()) { return; }

		wchar_t titleBuf[256]{};
		_snwprintf_s(titleBuf, 256, _TRUNCATE, L"%s - Fatal Crash", gAppName);

		wchar_t topFrameW[256]{};
		if (topFrame && topFrame[0])
		{
			MultiByteToWideChar(CP_UTF8, 0, topFrame, -1, topFrameW, 255);
		}

		wchar_t summaryW[256]{};
		if (summaryTitle && summaryTitle[0])
		{
			MultiByteToWideChar(CP_UTF8, 0, summaryTitle, -1, summaryW, 255);
		}

		wchar_t msg[2048]{};
		_snwprintf_s(msg, 2048, _TRUNCATE,
			L"%s has encountered a fatal error and had to close.\n\n"
			L"Reason: %s\n"
			L"%s\n"
			L"Crash Report:\n%s\n\n"
			L"Minidump:\n%s",
			gAppName,
			summaryW[0] ? summaryW : L"Unhandled Exception",
			topFrameW[0] ? topFrameW : L"",
			txtPath,
			dmpPath);

		MessageBoxW(nullptr, msg, titleBuf, MB_OK | MB_ICONERROR | MB_TOPMOST);
	}

	void HandleFatalWithContext(EXCEPTION_POINTERS* ep, const C* reason)
	{
		bool expected = false;
		if (!gHandlingCrash.compare_exchange_strong(expected, true))
		{
			return;
		}

		wchar_t txtPath[MAX_PATH]{};
		wchar_t dmpPath[MAX_PATH]{};
		C topFrame[512]{};

		GenerateCrashArtifacts(ep, reason, txtPath, MAX_PATH, dmpPath, MAX_PATH, topFrame, sizeof(topFrame));
		ShowCrashMessageBox(reason, topFrame, txtPath, dmpPath);
	}

	LONG WINAPI UnhandledSehFilter(EXCEPTION_POINTERS* ep)
	{
		const C* reason = (ep && ep->ExceptionRecord)
			? ExceptionCodeToName(ep->ExceptionRecord->ExceptionCode)
			: "Unhandled SEH Exception";

		HandleFatalWithContext(ep, reason);

		if (IsDebuggerPresent())
		{
			return EXCEPTION_CONTINUE_SEARCH;
		}
		return EXCEPTION_EXECUTE_HANDLER;
	}

	void HandleFatalWithoutExceptionRecord(const C* reason)
	{
		CONTEXT ctx{};
		RtlCaptureContext(&ctx);
		EXCEPTION_RECORD rec{};
		rec.ExceptionCode = EXCEPTION_NONCONTINUABLE_EXCEPTION;
		rec.ExceptionAddress = reinterpret_cast<PVOID>(ctx.Rip);
		EXCEPTION_POINTERS ep{};
		ep.ExceptionRecord = &rec;
		ep.ContextRecord = &ctx;

		HandleFatalWithContext(&ep, reason);
	}

	void OnTerminate()
	{
		C reason[512] = "std::terminate() called (uncaught C++ exception)";
		if (std::exception_ptr eptr = std::current_exception())
		{
			try { std::rethrow_exception(eptr); }
			catch (const std::exception& ex)
			{
				std::snprintf(reason, sizeof(reason), "Uncaught std::exception: %s", ex.what());
			}
			catch (...)
			{
				std::snprintf(reason, sizeof(reason), "Uncaught unknown C++ exception");
			}
		}

		HandleFatalWithoutExceptionRecord(reason);
		std::_Exit(EXIT_FAILURE);
	}

	void OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
	{
		HandleFatalWithoutExceptionRecord("CRT Invalid Parameter");
		std::_Exit(EXIT_FAILURE);
	}

	void OnPurecall()
	{
		HandleFatalWithoutExceptionRecord("Pure Virtual Function Call");
		std::_Exit(EXIT_FAILURE);
	}

	void OnSignal(int sig)
	{
		const C* name = "Signal";
		switch (sig)
		{
		case SIGABRT: name = "SIGABRT (abort / assertion failed)"; break;
		case SIGFPE:  name = "SIGFPE (floating-point exception)"; break;
		case SIGILL:  name = "SIGILL (illegal instruction)"; break;
		case SIGSEGV: name = "SIGSEGV (segmentation fault)"; break;
		default: break;
		}
		HandleFatalWithoutExceptionRecord(name);
		std::_Exit(EXIT_FAILURE);
	}
}

void CrashHandler::Install(StringView appName, bool showDialogOnCrash)
{
	if (!appName.Empty())
	{
		CopyUtf8ToWide(appName, gAppName, CountOf(gAppName));
	}
	gShowDialog = showDialogOnCrash;
	ResolveDefaultPaths();

	bool expected = false;
	if (!gInstalled.compare_exchange_strong(expected, true))
	{
		return;
	}

	// Suppress Windows default silent error dialogs so our handler runs cleanly
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

	gPrevSehFilter = SetUnhandledExceptionFilter(&UnhandledSehFilter);
	gPrevTerminate = std::set_terminate(&OnTerminate);
	gPrevInvalidParam = _set_invalid_parameter_handler(&OnInvalidParameter);
	gPrevPurecall = _set_purecall_handler(&OnPurecall);

	std::signal(SIGABRT, &OnSignal);
	std::signal(SIGFPE, &OnSignal);
	std::signal(SIGILL, &OnSignal);
	std::signal(SIGSEGV, &OnSignal);
}

void CrashHandler::Uninstall()
{
	bool expected = true;
	if (!gInstalled.compare_exchange_strong(expected, false))
	{
		return;
	}

	SetUnhandledExceptionFilter(gPrevSehFilter);
	std::set_terminate(gPrevTerminate);
	_set_invalid_parameter_handler(gPrevInvalidParam);
	_set_purecall_handler(gPrevPurecall);

	std::signal(SIGABRT, SIG_DFL);
	std::signal(SIGFPE, SIG_DFL);
	std::signal(SIGILL, SIG_DFL);
	std::signal(SIGSEGV, SIG_DFL);
}

void CrashHandler::SetDumpDirectory(StringView directoryPath)
{
	CopyUtf8ToWide(directoryPath, gDumpDir, MAX_PATH);
}

String CrashHandler::GetDumpDirectory()
{
	ResolveDefaultPaths();
	return WideToUtf8(gDumpDir);
}

String CrashHandler::WriteDiagnosticDump(StringView reason)
{
	CONTEXT ctx{};
	RtlCaptureContext(&ctx);
	EXCEPTION_RECORD rec{};
	rec.ExceptionCode = 0;
	rec.ExceptionAddress = reinterpret_cast<PVOID>(ctx.Rip);
	EXCEPTION_POINTERS ep{};
	ep.ExceptionRecord = &rec;
	ep.ContextRecord = &ctx;

	String reasonStr(reason);
	wchar_t txtPath[MAX_PATH]{};
	wchar_t dmpPath[MAX_PATH]{};
	C topFrame[512]{};

	if (!GenerateCrashArtifacts(&ep, reasonStr.CStr(), txtPath, MAX_PATH, dmpPath, MAX_PATH, topFrame, sizeof(topFrame)))
	{
		return {};
	}

	return WideToUtf8(txtPath);
}

void CrashHandler::TriggerTestCrash()
{
	volatile int* nullPtr = nullptr;
	*nullPtr = 0xDEADBEEF;
}

