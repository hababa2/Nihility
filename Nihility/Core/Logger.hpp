#pragma once

#include "Defines.hpp"

#include "Platform/Multithreading.hpp"
#include "Core/Containers.hpp"

#ifdef NH_DEBUG
#	define LOG_DEBUG_ENABLED 1
#else
#	define LOG_DEBUG_ENABLED 0
#endif

#ifdef NH_DEBUG
#	define LOG_TRACE_ENABLED 1
#else
#	define LOG_TRACE_ENABLED 0
#endif

#define LOG_INFO_ENABLED 1

#define LOG_WARN_ENABLED 1

#define LOG_ERROR_ENABLED 1

#define LOG_FATAL_ENABLED 1

class NH_API Logger
{
public:
	template<typename... Args> static void Debug(Args&&... args)
	{
#if LOG_DEBUG_ENABLED == 1
		Log(BuildMessage("\033[0;36m[DEBUG]:\033[0m ", Forward<Args>(args)...));
#endif
	}
	template<typename... Args> static void Trace(Args&&... args)
	{
#if LOG_TRACE_ENABLED == 1
		Log(BuildMessage("\033[1;30m[TRACE]:\033[0m ", Forward<Args>(args)...));
#endif
	}
	template<typename... Args> static void Info(Args&&... args)
	{
#if LOG_INFO_ENABLED == 1
		Log(BuildMessage("\033[1;32m[INFO]:\033[0m  ", Forward<Args>(args)...));
#endif
	}
	template<typename... Args> static void Warn(Args&&... args)
	{
#if LOG_WARN_ENABLED == 1
		Log(BuildMessage("\033[1;33m[WARN]:\033[0m  ", Forward<Args>(args)...));
#endif
	}
	template<typename... Args> static void Error(Args&&... args)
	{
#if LOG_ERROR_ENABLED == 1
		Log(BuildMessage("\033[0;31m[ERROR]:\033[0m ", Forward<Args>(args)...));
#endif
	}
	template<typename... Args> static void Fatal(Args&&... args)
	{
#if LOG_FATAL_ENABLED == 1
		Log(BuildMessage("\033[0;41m[FATAL]:\033[0m ", Forward<Args>(args)...));
#endif
	}

	using LogSink = void(*)(U8 level, StringView message);
	static void SetLogSink(LogSink sink);

private:
	static constexpr bool HasFormatPlaceholder(StringView sv) noexcept
	{
		const C* ptr = sv.Data();
		const U64 len = sv.Size();
		for (U64 i = 0; i < len; ++i)
		{
			if (ptr[i] == '{')
			{
				if (i + 1 < len && ptr[i + 1] == '{') { ++i; continue; }
				if (i + 1 < len && (ptr[i + 1] == '}' || ptr[i + 1] == ':' || Numerical(ptr[i + 1])))
				{
					for (U64 j = i + 1; j < len; ++j)
					{
						if (ptr[j] == '}') { return true; }
					}
				}
			}
		}
		return false;
	}

	static String BuildMessage(const C* prefix)
	{
		String msg;
		msg.AppendRaw(prefix, ::Length(prefix));
		msg.Push('\n');
		return msg;
	}

	template<typename First, typename... Rest>
	static String BuildMessage(const C* prefix, First&& first, Rest&&... rest)
	{
		String msg;
		msg.AppendRaw(prefix, ::Length(prefix));

		if constexpr (sizeof...(Rest) > 0 &&
			(IsSame<Decayed<First>, const C*> || IsSame<Decayed<First>, C*> ||
				IsSame<Decayed<First>, String> || IsSame<Decayed<First>, StringView>))
		{
			StringView firstView(first);
			if (HasFormatPlaceholder(firstView))
			{
				msg.FormatAppend(firstView, rest...);
				msg.Push('\n');
				return msg;
			}
		}

		msg.Append(Forward<First>(first), Forward<Rest>(rest)..., '\n');
		return msg;
	}

	static bool Initialize();
	static void Shutdown();

	static void Log(const String& format);
	static void Flush();

	static void* hConsole;
	static C* buffer;
	static U64 bufferOffset;
	static U64 fileOffset;

	static SpinLock lock;
	static LogSink logSink;

	friend class Nihility;

	STATIC_CLASS(Logger);
};