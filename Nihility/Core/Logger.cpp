#include "Logger.hpp"

#include "File.hpp"
#include "DevConsole.hpp"

#include "Platform/WindowsInclude.hpp"
#include "Platform/Memory.hpp"

void* Logger::hConsole{ nullptr };
C* Logger::buffer{ nullptr };
U64 Logger::bufferOffset{ 0 };
U64 Logger::fileOffset{ 0 };

SpinLock Logger::lock;

bool Logger::Initialize()
{
	buffer = (C*)Memory::AllocateAligned(SectorSize, SectorSize);
	hConsole = GetStdHandle(STD_OUTPUT_HANDLE);

	return true;
}

void Logger::Shutdown()
{
	Flush();
}

void Logger::Flush()
{
	if (bufferOffset == 0) { return; }

	memset(buffer + bufferOffset, 0, SectorSize - bufferOffset);

	FileIO::WriteFileAsync("Log.txt", buffer, bufferOffset, fileOffset, nullptr,
		[](const FileData& data, void*) {
		Memory::FreeAligned(data.buffer);
	});

	fileOffset += bufferOffset;

	buffer = (C*)Memory::AllocateAligned(SectorSize, SectorSize);
	bufferOffset = 0;
}

void Logger::Log(const String& msg)
{
	{
		std::lock_guard<SpinLock> guard(lock);
		UL32 written;
		WriteConsoleA(hConsole, msg.CStr(), (UL32)msg.Size(), &written, NULL);
	}

	// Strip ANSI escape sequences and forward to DevConsole
	String clean;
	clean.Reserve(msg.Size());
	const C* p = msg.CStr();
	const U64 len = msg.Size();
	for (U64 i = 0; i < len; ++i)
	{
		if (p[i] == '\033' && i + 1 < len && p[i + 1] == '[')
		{
			i += 2;
			while (i < len && p[i] != 'm') { ++i; }
			continue;
		}
		clean.Push(p[i]);
	}

	ConsoleLogLevel level = ConsoleLogLevel::Info;
	StringView sv = clean.View();
	if (sv.StartsWith("[TRACE]:"))      { level = ConsoleLogLevel::Trace; }
	else if (sv.StartsWith("[DEBUG]:")) { level = ConsoleLogLevel::Debug; }
	else if (sv.StartsWith("[WARN]:"))  { level = ConsoleLogLevel::Warn; }
	else if (sv.StartsWith("[ERROR]:")) { level = ConsoleLogLevel::Error; }
	else if (sv.StartsWith("[FATAL]:")) { level = ConsoleLogLevel::Fatal; }

	DevConsole::PushLog(level, sv);
}