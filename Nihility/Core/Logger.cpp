#include "Logger.hpp"

#include "File.hpp"

#include "Platform/WindowsInclude.hpp"
#include "Platform/Memory.hpp"

void* Logger::hConsole{ nullptr };
C* Logger::buffer{ nullptr };
U64 Logger::bufferOffset{ 0 };
U64 Logger::fileOffset{ 0 };

SpinLock Logger::lock;
Logger::LogSink Logger::logSink{ nullptr };

void Logger::SetLogSink(LogSink sink)
{
	logSink = sink;
}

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

	if (!logSink) { return; }

	// Strip ANSI escape sequences and forward to registered log sink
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

	U8 level = 2; // Info
	StringView sv = clean.View();
	if (sv.StartsWith("[TRACE]:"))      { level = 0; }
	else if (sv.StartsWith("[DEBUG]:")) { level = 1; }
	else if (sv.StartsWith("[WARN]:"))  { level = 3; }
	else if (sv.StartsWith("[ERROR]:")) { level = 4; }
	else if (sv.StartsWith("[FATAL]:")) { level = 5; }

	logSink(level, sv);
}