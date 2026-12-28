#include "DevConsole.hpp"

#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/Profiler.hpp"
#include "Core/SaveSystem.hpp"
#include "Core/CrashHandler.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"
#include "Platform/Audio.hpp"
#include "Platform/Multithreading.hpp"
#include "Platform/WindowsInclude.hpp"
#include "Rendering/UI.hpp"
#include "Rendering/PauseMenu.hpp"
#include "Rendering/DebugDraw.hpp"
#include "Rendering/Shader.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Prefab.hpp"
#include "Components/Registry.hpp"
#include "Components/Components.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cctype>

namespace
{
	struct ConsoleLogEntry
	{
		ConsoleLogLevel level = ConsoleLogLevel::Info;
		String text;
	};

	struct ConsoleCommandEntry
	{
		String name;
		String lowerName;
		String description;
		String usage;
		ConsoleCommandCallback callback;
		bool isCVar = false;
		bool isProjectScoped = false;
		// Optional secondary pointers for DLL-ownership detection on CVars
		const void* extraCodeAddrA = nullptr;
		const void* extraCodeAddrB = nullptr;
	};

	enum class ConsoleFilterMode : U8
	{
		All = 0,
		Info,
		Warn,
		Error,
		Debug
	};

	constexpr U64 MaxLogEntries = 2000;
	constexpr U64 MaxHistoryEntries = 128;
	constexpr F32 DefaultHeightFraction = 0.45f;
	constexpr F32 MinHeightPixels = 160.0f;
	constexpr F32 HeaderHeight = 28.0f;
	constexpr F32 InputBarHeight = 28.0f;
	constexpr F32 ResizeHandleHeight = 5.0f;
	constexpr F32 LogLineHeight = 16.0f;
	constexpr F32 LogFontSize = 13.0f;

	SpinLock gLogLock;
	Vector<ConsoleLogEntry> gLogEntries;
	U64 gLogHead = 0;   // Ring start index when full
	U64 gLogCount = 0;

	Vector<ConsoleCommandEntry> gCommands;
	Vector<String> gHistory;
	I32 gHistoryIndex = -1;
	String gHistoryDraft;

	bool gInitialized = false;
	bool gOpen = false;
	F32 gOpenAnim = 0.0f;           // 0 = closed, 1 = open
	F32 gHeightFraction = DefaultHeightFraction;
	bool gResizing = false;
	bool gHoveringResize = false;
	bool gAppliedCursor = false;
	Vector2 gLastWindowSize{ 1280.0f, 720.0f };

	String gInputText;
	U64 gCursorPos = 0;
	F32 gCaretTimer = 0.0f;
	I32 gScrollFromBottom = 0;      // 0 = pinned to bottom (auto-scroll)
	ConsoleFilterMode gFilterMode = ConsoleFilterMode::All;

	Vector<U32> gSuggestions;
	I32 gSuggestionCursor = -1;

	String ToLowerAscii(StringView sv)
	{
		String out;
		out.Reserve(sv.Size());
		for (U64 i = 0; i < sv.Size(); ++i)
		{
			out.Push(static_cast<C>(std::tolower(static_cast<unsigned char>(sv[i]))));
		}
		return out;
	}

	bool StartsWithCaseInsensitive(StringView text, StringView prefix)
	{
		if (prefix.Size() > text.Size()) { return false; }
		for (U64 i = 0; i < prefix.Size(); ++i)
		{
			if (std::tolower(static_cast<unsigned char>(text[i])) !=
				std::tolower(static_cast<unsigned char>(prefix[i])))
			{
				return false;
			}
		}
		return true;
	}

	bool EqualsCaseInsensitive(StringView a, StringView b)
	{
		if (a.Size() != b.Size()) { return false; }
		return StartsWithCaseInsensitive(a, b);
	}

	bool ParseBoolArg(StringView s, bool& outVal)
	{
		if (EqualsCaseInsensitive(s, "1") || EqualsCaseInsensitive(s, "true") ||
			EqualsCaseInsensitive(s, "on") || EqualsCaseInsensitive(s, "yes"))
		{
			outVal = true;
			return true;
		}
		if (EqualsCaseInsensitive(s, "0") || EqualsCaseInsensitive(s, "false") ||
			EqualsCaseInsensitive(s, "off") || EqualsCaseInsensitive(s, "no"))
		{
			outVal = false;
			return true;
		}
		return false;
	}

	bool ParseIntArg(StringView s, I32& outVal)
	{
		if (s.Empty()) { return false; }
		String tmp(s);
		C* end = nullptr;
		long v = std::strtol(tmp.CStr(), &end, 10);
		if (end == tmp.CStr() || *end != '\0') { return false; }
		outVal = static_cast<I32>(v);
		return true;
	}

	bool ParseFloatArg(StringView s, F32& outVal)
	{
		if (s.Empty()) { return false; }
		String tmp(s);
		C* end = nullptr;
		F32 v = std::strtof(tmp.CStr(), &end);
		if (end == tmp.CStr() || *end != '\0') { return false; }
		outVal = v;
		return true;
	}

	String ReadClipboardText()
	{
		String result;
		if (!OpenClipboard(nullptr)) { return result; }
		HANDLE hData = GetClipboardData(CF_TEXT);
		if (hData)
		{
			const C* pszText = static_cast<const C*>(GlobalLock(hData));
			if (pszText)
			{
				for (const C* p = pszText; *p != '\0'; ++p)
				{
					const U8 uc = static_cast<U8>(*p);
					if (uc >= 32 && uc <= 126) { result.Push(*p); }
					else if (*p == '\n' || *p == '\r') { break; }
				}
				GlobalUnlock(hData);
			}
		}
		CloseClipboard();
		return result;
	}

	void WriteClipboardText(StringView text)
	{
		if (text.Empty() || !OpenClipboard(nullptr)) { return; }
		EmptyClipboard();
		HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, text.Size() + 1);
		if (hMem)
		{
			void* dst = GlobalLock(hMem);
			if (dst)
			{
				memcpy(dst, text.Data(), text.Size());
				static_cast<C*>(dst)[text.Size()] = '\0';
				GlobalUnlock(hMem);
				SetClipboardData(CF_TEXT, hMem);
			}
			else
			{
				GlobalFree(hMem);
			}
		}
		CloseClipboard();
	}

	// Splits a single command (no ';') into tokens, supporting "..." quotes
	Vector<String> TokenizeSingleCommand(StringView cmd)
	{
		Vector<String> tokens;
		U64 i = 0;
		const U64 n = cmd.Size();
		while (i < n)
		{
			while (i < n && std::isspace(static_cast<unsigned char>(cmd[i]))) { ++i; }
			if (i >= n) { break; }

			String tok;
			if (cmd[i] == '"')
			{
				++i;
				while (i < n && cmd[i] != '"')
				{
					if (cmd[i] == '\\' && i + 1 < n && (cmd[i + 1] == '"' || cmd[i + 1] == '\\'))
					{
						++i;
					}
					tok.Push(cmd[i++]);
				}
				if (i < n && cmd[i] == '"') { ++i; }
			}
			else
			{
				while (i < n && !std::isspace(static_cast<unsigned char>(cmd[i])))
				{
					tok.Push(cmd[i++]);
				}
			}
			tokens.Push(Move(tok));
		}
		return tokens;
	}

	// Splits a command line by ';' outside of quotes
	Vector<String> SplitCommandChain(StringView line)
	{
		Vector<String> parts;
		bool inQuotes = false;
		U64 start = 0;
		for (U64 i = 0; i < line.Size(); ++i)
		{
			const C ch = line[i];
			if (ch == '"' && (i == 0 || line[i - 1] != '\\'))
			{
				inQuotes = !inQuotes;
			}
			else if (ch == ';' && !inQuotes)
			{
				if (i > start)
				{
					parts.Push(String(line.Data() + start, i - start));
				}
				start = i + 1;
			}
		}
		if (start < line.Size())
		{
			parts.Push(String(line.Data() + start, line.Size() - start));
		}
		return parts;
	}

	void RebuildSuggestions()
	{
		gSuggestions.Clear();
		gSuggestionCursor = -1;

		// Extract first token before space
		U64 start = 0;
		while (start < gInputText.Size() && std::isspace(static_cast<unsigned char>(gInputText[start]))) { ++start; }
		if (start >= gInputText.Size()) { return; }

		// Only autocomplete when typing the first token (no spaces after it yet)
		for (U64 i = start; i < gInputText.Size(); ++i)
		{
			if (std::isspace(static_cast<unsigned char>(gInputText[i]))) { return; }
		}

		StringView prefix(gInputText.CStr() + start, gInputText.Size() - start);
		for (U32 i = 0; i < static_cast<U32>(gCommands.Size()); ++i)
		{
			if (StartsWithCaseInsensitive(gCommands[i].name.View(), prefix))
			{
				gSuggestions.Push(i);
			}
		}

		std::sort(gSuggestions.begin(), gSuggestions.end(), [](U32 a, U32 b) {
			return gCommands[a].lowerName < gCommands[b].lowerName;
		});
	}

	void InsertIntoInput(StringView str)
	{
		if (str.Empty()) { return; }
		String next;
		next.Reserve(gInputText.Size() + str.Size());
		if (gCursorPos > 0) { next.AppendRaw(gInputText.CStr(), gCursorPos); }
		next.AppendRaw(str.Data(), str.Size());
		if (gCursorPos < gInputText.Size())
		{
			next.AppendRaw(gInputText.CStr() + gCursorPos, gInputText.Size() - gCursorPos);
		}
		gInputText = Move(next);
		gCursorPos += str.Size();
		gCaretTimer = 0.0f;
		gHistoryIndex = -1;
		RebuildSuggestions();
	}

	void EraseRangeFromInput(U64 pos, U64 count)
	{
		if (count == 0 || pos >= gInputText.Size()) { return; }
		const U64 end = Math::Min(gInputText.Size(), pos + count);
		String next;
		next.Reserve(gInputText.Size() - (end - pos));
		if (pos > 0) { next.AppendRaw(gInputText.CStr(), pos); }
		if (end < gInputText.Size())
		{
			next.AppendRaw(gInputText.CStr() + end, gInputText.Size() - end);
		}
		gInputText = Move(next);
		gCursorPos = pos;
		gCaretTimer = 0.0f;
		gHistoryIndex = -1;
		RebuildSuggestions();
	}

	bool PassesFilter(ConsoleLogLevel level)
	{
		switch (gFilterMode)
		{
		case ConsoleFilterMode::All:   return true;
		case ConsoleFilterMode::Info:  return level == ConsoleLogLevel::Info || level == ConsoleLogLevel::Command || level == ConsoleLogLevel::Output;
		case ConsoleFilterMode::Warn:  return level == ConsoleLogLevel::Warn || level == ConsoleLogLevel::Error || level == ConsoleLogLevel::Fatal;
		case ConsoleFilterMode::Error: return level == ConsoleLogLevel::Error || level == ConsoleLogLevel::Fatal;
		case ConsoleFilterMode::Debug: return level == ConsoleLogLevel::Debug || level == ConsoleLogLevel::Trace;
		}
		return true;
	}

	Color LevelColor(ConsoleLogLevel level)
	{
		switch (level)
		{
		case ConsoleLogLevel::Trace:   return { 0.54f, 0.58f, 0.65f, 1.0f };
		case ConsoleLogLevel::Debug:   return { 0.35f, 0.82f, 0.92f, 1.0f };
		case ConsoleLogLevel::Info:    return { 0.86f, 0.90f, 0.94f, 1.0f };
		case ConsoleLogLevel::Warn:    return { 0.96f, 0.76f, 0.24f, 1.0f };
		case ConsoleLogLevel::Error:   return { 0.95f, 0.36f, 0.34f, 1.0f };
		case ConsoleLogLevel::Fatal:   return { 1.00f, 0.22f, 0.22f, 1.0f };
		case ConsoleLogLevel::Command: return { 0.48f, 0.74f, 1.00f, 1.0f };
		case ConsoleLogLevel::Output:  return { 0.76f, 0.92f, 0.74f, 1.0f };
		}
		return { 0.88f, 0.90f, 0.94f, 1.0f };
	}

	F32 CurrentConsoleHeight(F32 windowH)
	{
		const F32 target = Math::Clamp(windowH * gHeightFraction, MinHeightPixels, Math::Max(MinHeightPixels, windowH * 0.85f));
		return target * gOpenAnim;
	}

	bool PointInRect(Vector2 p, Vector2 pos, Vector2 size)
	{
		return p.x >= pos.x && p.x <= pos.x + size.x && p.y >= pos.y && p.y <= pos.y + size.y;
	}

	void RegisterBuiltInCommands()
	{
		DevConsole::RegisterCommand("help", "List all commands or show help for one command", "help [command]", [](const Vector<String>& args) {
			if (args.Size() >= 2)
			{
				const String target = ToLowerAscii(args[1].View());
				for (const ConsoleCommandEntry& cmd : gCommands)
				{
					if (cmd.lowerName == target)
					{
						String line;
						line.Append(cmd.name, " - ", cmd.description);
						DevConsole::Print(line.View());
						if (!cmd.usage.Empty())
						{
							String u("  Usage: ");
							u.Append(cmd.usage);
							DevConsole::Print(u.View());
						}
						return;
					}
				}
				String err("Unknown command: ");
				err.Append(args[1]);
				DevConsole::PrintError(err.View());
				return;
			}

			Vector<U32> sorted;
			sorted.Reserve(gCommands.Size());
			for (U32 i = 0; i < static_cast<U32>(gCommands.Size()); ++i) { sorted.Push(i); }
			std::sort(sorted.begin(), sorted.end(), [](U32 a, U32 b) {
				return gCommands[a].lowerName < gCommands[b].lowerName;
			});

			DevConsole::Print("--- Registered Commands & CVars ---");
			for (U32 idx : sorted)
			{
				const ConsoleCommandEntry& cmd = gCommands[idx];
				String line("  ");
				line.Append(cmd.name);
				if (cmd.isCVar) { line.Append(" [cvar]"); }
				if (!cmd.description.Empty())
				{
					line.Append(" - ", cmd.description);
				}
				DevConsole::Print(line.View());
			}
		});

		DevConsole::RegisterCommand("clear", "Clear the console log output", "clear", [](const Vector<String>&) {
			DevConsole::ClearLog();
		});

		DevConsole::RegisterCommand("echo", "Print text to the console", "echo <text...>", [](const Vector<String>& args) {
			String out;
			for (U64 i = 1; i < args.Size(); ++i)
			{
				if (i > 1) { out.Push(' '); }
				out.Append(args[i]);
			}
			DevConsole::Print(out.View());
		});

		DevConsole::RegisterCommand("quit", "Exit the application", "quit", [](const Vector<String>&) {
			Platform::Close();
		});

		DevConsole::RegisterCommand("exit", "Exit the application", "exit", [](const Vector<String>&) {
			Platform::Close();
		});

		DevConsole::RegisterCommand("stats", "Show FPS, frame timings, entity count, and scene info", "stats", [](const Vector<String>&) {
			const C* stateStr = "Editor";
			switch (SceneManager::CurrentState())
			{
			case EngineState::Editor:  stateStr = "Editor";  break;
			case EngineState::Playing: stateStr = "Playing"; break;
			case EngineState::Paused:  stateStr = "Paused";  break;
			}

			C buf[256]{};
			std::snprintf(buf, sizeof(buf),
				"FPS: %u | dt: %.2f ms | CPU: %.2f ms | GPU: %.2f ms | TimeScale: %.2fx | State: %s",
				Time::FrameRate(),
				Time::UnscaledDeltaTime() * 1000.0,
				Profiler::LastCPUFrameMs(),
				Profiler::LastGPUFrameMs(),
				Time::TimeScale(),
				stateStr);
			DevConsole::Print(buf);

			std::shared_ptr<Scene> active = SceneManager::GetActiveScene();
			String sceneLine("Scene: ");
			sceneLine.Append(active ? active->Config().name.View() : StringView("(None)"));
			sceneLine.Append(" | Entities: ", Registry::GetSet<Transform2D>().GetDenseEntities().size());
			DevConsole::Print(sceneLine.View());
		});

		DevConsole::RegisterCommand("fps", "Show current FPS and frame time", "fps", [](const Vector<String>&) {
			C buf[128]{};
			std::snprintf(buf, sizeof(buf), "FPS: %u (%.2f ms)", Time::FrameRate(), Time::UnscaledDeltaTime() * 1000.0);
			DevConsole::Print(buf);
		});

		DevConsole::RegisterFloatCVar(
			"timescale",
			"Simulation time scale multiplier (0.0 to 4.0)",
			[]() -> F32 { return static_cast<F32>(Time::TimeScale()); },
			[](F32 v) { Time::SetTimeScale(Math::Clamp(static_cast<F64>(v), 0.0, 4.0)); }
		);

		DevConsole::RegisterCommand("pause", "Pause simulation (when Playing)", "pause", [](const Vector<String>&) {
			if (SceneManager::CurrentState() == EngineState::Playing)
			{
				SceneManager::SetState(EngineState::Paused);
				DevConsole::Print("Simulation paused.");
			}
			else
			{
				DevConsole::Print("Not currently in Playing state.");
			}
		});

		DevConsole::RegisterCommand("resume", "Resume simulation (when Paused)", "resume", [](const Vector<String>&) {
			if (PauseMenu::IsOpen())
			{
				PauseMenu::Close();
				DevConsole::Print("Pause menu closed and simulation resumed.");
			}
			else if (SceneManager::CurrentState() == EngineState::Paused)
			{
				SceneManager::SetState(EngineState::Playing);
				DevConsole::Print("Simulation resumed.");
			}
			else
			{
				DevConsole::Print("Not currently in Paused state.");
			}
		});

		DevConsole::RegisterBoolCVar(
			"pausemenu",
			"Open or close the in-game pause menu",
			[]() { return PauseMenu::IsOpen(); },
			[](bool v) { if (v) { PauseMenu::Open(); } else { PauseMenu::Close(); } }
		);

		DevConsole::RegisterCommand("step", "Advance paused simulation by N frames", "step [count]", [](const Vector<String>& args) {
			I32 count = 1;
			if (args.Size() >= 2 && (!ParseIntArg(args[1].View(), count) || count < 1))
			{
				DevConsole::PrintError("Usage: step [count >= 1]");
				return;
			}
			if (SceneManager::CurrentState() == EngineState::Playing)
			{
				SceneManager::SetState(EngineState::Paused);
			}
			if (SceneManager::CurrentState() == EngineState::Paused)
			{
				SceneManager::RequestStepFrame(static_cast<U32>(count));
				C buf[64]{};
				std::snprintf(buf, sizeof(buf), "Stepping %d frame(s).", count);
				DevConsole::Print(buf);
			}
			else
			{
				DevConsole::Print("Step is only available while Playing or Paused.");
			}
		});

		// DebugDraw CVars (automatically sync Editor UI checkboxes via reactive UI bindings!)
		DevConsole::RegisterBoolCVar(
			"debug.draw",
			"Enable or disable debug drawing overlay",
			[]() { return DebugDraw::IsEnabled(); },
			[](bool v) { DebugDraw::SetEnabled(v); }
		);
		DevConsole::RegisterBoolCVar(
			"debug.colliders",
			"Draw physics colliders, triggers, and hitboxes",
			[]() { return DebugDraw::ShowColliders(); },
			[](bool v) { DebugDraw::SetShowColliders(v); }
		);
		DevConsole::RegisterBoolCVar(
			"debug.velocities",
			"Draw rigidbody velocity vectors",
			[]() { return DebugDraw::ShowVelocities(); },
			[](bool v) { DebugDraw::SetShowVelocities(v); }
		);
		DevConsole::RegisterBoolCVar(
			"debug.camera",
			"Draw active camera bounds",
			[]() { return DebugDraw::ShowCameraBounds(); },
			[](bool v) { DebugDraw::SetShowCameraBounds(v); }
		);

#if NH_PROFILER_ENABLED
		DevConsole::RegisterBoolCVar(
			"profiler",
			"Show or hide the CPU/GPU profiler overlay",
			[]() { return Profiler::IsVisible(); },
			[](bool v) { Profiler::SetVisible(v); }
		);
#endif

		DevConsole::RegisterBoolCVar(
			"fullscreen",
			"Toggle fullscreen window mode",
			[]() { return Settings::Fullscreen(); },
			[](bool v) { Platform::SetFullscreen(v); }
		);

		DevConsole::RegisterIntCVar(
			"fps_cap",
			"Target framerate cap (60 to 240)",
			[]() { return static_cast<I32>(Settings::TargetFramerate()); },
			[](I32 v) { Settings::SetTargetFramerate(static_cast<U32>(Math::Clamp(v, static_cast<I32>(Settings::MinFramerateCap), static_cast<I32>(Settings::MaxFramerateCap)))); }
		);

		DevConsole::RegisterFloatCVar(
			"volume",
			"Master audio volume (0.0 to 1.0)",
			[]() { return Audio::GetMasterVolume(); },
			[](F32 v) { Audio::SetMasterVolume(Math::Clamp(v, 0.0f, 1.0f)); }
		);

		DevConsole::RegisterCommand("scene.list", "List all scenes in the active project", "scene.list", [](const Vector<String>&) {
			Vector<SceneAssetInfo> scenes = SceneManager::ListProjectScenes();
			if (scenes.Empty())
			{
				DevConsole::Print("No scenes found in project.");
				return;
			}
			for (const SceneAssetInfo& s : scenes)
			{
				String line("  ");
				line.Append(s.name, " (", s.virtualPath, ")");
				if (s.isStartScene) { line.Append(" [START]"); }
				DevConsole::Print(line.View());
			}
		});

		DevConsole::RegisterCommand("scene.load", "Load a scene by name or virtual path", "scene.load <name|path>", [](const Vector<String>& args) {
			if (args.Size() < 2)
			{
				DevConsole::PrintError("Usage: scene.load <name|path>");
				return;
			}
			SceneManager::RequestLoadSceneByName(args[1].View());
			String msg("Requested scene load: ");
			msg.Append(args[1]);
			DevConsole::Print(msg.View());
		});

		DevConsole::RegisterCommand("save", "Save current progress to a slot", "save [slot]", [](const Vector<String>& args) {
			StringView slot = (args.Size() >= 2) ? args[1].View() : StringView("quicksave");
			if (SaveSystem::Save(slot))
			{
				String msg("Saved slot: ");
				msg.Append(slot);
				DevConsole::Print(msg.View());
			}
			else
			{
				DevConsole::PrintError("Failed to save slot.");
			}
		});

		DevConsole::RegisterCommand("load", "Load saved progress from a slot", "load [slot]", [](const Vector<String>& args) {
			StringView slot = (args.Size() >= 2) ? args[1].View() : StringView("quicksave");
			if (SaveSystem::Load(slot))
			{
				String msg("Loaded slot: ");
				msg.Append(slot);
				DevConsole::Print(msg.View());
			}
			else
			{
				DevConsole::PrintError("Failed to load slot.");
			}
		});

		DevConsole::RegisterCommand("entities", "List alive world entities with Transform", "entities [limit]", [](const Vector<String>& args) {
			I32 limit = 40;
			if (args.Size() >= 2) { ParseIntArg(args[1].View(), limit); }
			limit = Math::Clamp(limit, 1, 500);

			SparseSet<Transform2D>& tfSet = Registry::GetSet<Transform2D>();
			std::span<const U32> ids = tfSet.GetDenseEntities();
			C hdr[96]{};
			std::snprintf(hdr, sizeof(hdr), "World entities (%zu total, showing up to %d):", ids.size(), limit);
			DevConsole::Print(hdr);

			const U64 showCount = Math::Min(static_cast<U64>(limit), static_cast<U64>(ids.size()));
			for (U64 i = 0; i < showCount; ++i)
			{
				const U32 id = ids[i];
				const Transform2D& tf = tfSet.Get(id);
				String name = Registry::HasComponent<EntityName>(id)
					? Registry::GetComponent<EntityName>(id).name
					: String("(unnamed)");
				C line[192]{};
				std::snprintf(line, sizeof(line), "  #%u  %s  pos=(%.2f, %.2f)", id, name.CStr(), tf.position.x, tf.position.y);
				DevConsole::Print(line);
			}
		});

		DevConsole::RegisterCommand("spawn", "Spawn a prefab at (x, y) or origin", "spawn <prefabKey> [x] [y]", [](const Vector<String>& args) {
			if (args.Size() < 2)
			{
				DevConsole::PrintError("Usage: spawn <prefabKey> [x] [y]");
				return;
			}
			Vector2 pos{ 0.0f, 0.0f };
			if (args.Size() >= 4)
			{
				ParseFloatArg(args[2].View(), pos.x);
				ParseFloatArg(args[3].View(), pos.y);
			}
			Entity e = PrefabManager::Instantiate(args[1].View(), pos);
			if (e.Valid())
			{
				C buf[128]{};
				std::snprintf(buf, sizeof(buf), "Spawned prefab '%s' as entity #%u at (%.2f, %.2f).", args[1].CStr(), e.Id(), pos.x, pos.y);
				DevConsole::Print(buf);
			}
			else
			{
				String err("Failed to instantiate prefab: ");
				err.Append(args[1]);
				DevConsole::PrintError(err.View());
			}
		});

		DevConsole::RegisterCommand("reload.shaders", "Force shader hot-reload check", "reload.shaders", [](const Vector<String>&) {
			Shader::PollHotReload(0.0);
			DevConsole::Print("Triggered shader hot-reload check.");
		});

		DevConsole::RegisterCommand("ui.clear_scene", "Destroy all serialized (non-editor) UI entities in the active scene", "ui.clear_scene", [](const Vector<String>&) {
			SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
			Vector<U32> toDestroy;
			for (U32 id : rectSet.GetDenseEntities())
			{
				if (!Registry::IsAlive(id)) { continue; }
				if (UI::IsEditorEntity(id)) { continue; }
				if (Registry::HasComponent<NoSerialization>(id)) { continue; }
				toDestroy.Push(id);
			}
			for (U32 id : toDestroy)
			{
				if (Registry::IsAlive(id))
				{
					Entity e = Registry::GetEntity(id);
					Registry::DestroyEntity(e);
				}
			}
			C buf[96]{};
			std::snprintf(buf, sizeof(buf), "Removed %zu serialized UI entity(s). Save the scene to persist.", toDestroy.Size());
			DevConsole::Print(buf);
		});

		DevConsole::RegisterCommand("ui.dump", "Dump all non-editor UI entities (id, parent, z, absPos, size, scissor, text)", "ui.dump", [](const Vector<String>&) {
			SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
			SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
			SparseSet<UIPanel>& panelSet = Registry::GetSet<UIPanel>();
			SparseSet<UIText>& textSet = Registry::GetSet<UIText>();

			U32 shown = 0;
			for (U32 id : rectSet.GetDenseEntities())
			{
				if (!Registry::IsAlive(id) || UI::IsEditorEntity(id)) { continue; }
				const UIRect& r = rectSet.Get(id);
				const U32 parentId = hierSet.Has(id) ? hierSet.Get(id).parent.Id() : U32_MAX;
				const bool hasP = panelSet.Has(id);
				const bool hasT = textSet.Has(id);
				const bool noSer = Registry::HasComponent<NoSerialization>(id);
				const bool clip = Registry::HasComponent<UIClipMask>(id);
				const C* txt = hasT ? textSet.Get(id).text.CStr() : "";
				const F32 alpha = hasP ? panelSet.Get(id).color.a : -1.0f;

				C buf[256]{};
				std::snprintf(buf, sizeof(buf),
					"#%u p=%d z=%u hid=%d ns=%d clp=%d abs=(%.0f,%.0f) sz=(%.0f,%.0f) sc=(%d,%d,%u,%u) a=%.2f '%s'",
					id, parentId == U32_MAX ? -1 : static_cast<I32>(parentId), r.zIndex,
					r.cascadedHidden ? 1 : 0, noSer ? 1 : 0, clip ? 1 : 0,
					r.cachedAbsPos.x, r.cachedAbsPos.y, r.resolvedSize.x, r.resolvedSize.y,
					r.cachedScissor.offset.x, r.cachedScissor.offset.y,
					r.cachedScissor.extent.x, r.cachedScissor.extent.y,
					alpha, txt);
				DevConsole::Print(buf);
				++shown;
			}
			C hdr[64]{};
			std::snprintf(hdr, sizeof(hdr), "Total non-editor UI entities: %u", shown);
			DevConsole::Print(hdr);
		});

		DevConsole::RegisterCommand("crash.dump", "Write a live minidump and stack trace report without crashing", "crash.dump [reason]", [](const Vector<String>& args) {
			String reason = "Manual diagnostic dump via DevConsole";
			if (args.Size() >= 2)
			{
				reason.Clear();
				for (U64 i = 1; i < args.Size(); ++i)
				{
					if (i > 1) { reason.Push(' '); }
					reason.Append(args[i]);
				}
			}
			String reportPath = CrashHandler::WriteDiagnosticDump(reason.View());
			if (!reportPath.Empty())
			{
				String msg("Diagnostic dump written: ");
				msg.Append(reportPath);
				DevConsole::Print(msg.View());
			}
			else
			{
				DevConsole::PrintError("Failed to write diagnostic dump.");
			}
		});

		DevConsole::RegisterCommand("crash.test", "Intentionally crash to test crash dumping (requires 'confirm')", "crash.test confirm", [](const Vector<String>& args) {
			if (args.Size() < 2 || !EqualsCaseInsensitive(args[1].View(), "confirm"))
			{
				DevConsole::Print("Pass 'confirm' to trigger a test crash: crash.test confirm");
				return;
			}
			CrashHandler::TriggerTestCrash();
		});
	}
}

void DevConsole::Initialize()
{
	if (gInitialized) { return; }
	gInitialized = true;
	gOpen = false;
	gOpenAnim = 0.0f;
	gHeightFraction = DefaultHeightFraction;
	gResizing = false;
	gInputText.Clear();
	gCursorPos = 0;
	gScrollFromBottom = 0;
	gFilterMode = ConsoleFilterMode::All;
	gHistory.Clear();
	gHistoryIndex = -1;
	gSuggestions.Clear();
	gSuggestionCursor = -1;

	gCommands.Clear();
	RegisterBuiltInCommands();

	PushLog(ConsoleLogLevel::Output, "Nihility Dev Console ready. Type 'help' for commands, Tab to autocomplete, ` or Esc to close.");
}

void DevConsole::Shutdown()
{
	if (!gInitialized) { return; }
	gInitialized = false;
	gOpen = false;
	gOpenAnim = 0.0f;
	gCommands.Clear();
	gHistory.Clear();
	gSuggestions.Clear();
	gInputText.Clear();

	std::lock_guard<SpinLock> guard(gLogLock);
	gLogEntries.Clear();
	gLogHead = 0;
	gLogCount = 0;
}

void DevConsole::SetOpen(bool open)
{
	if (gOpen == open) { return; }
	gOpen = open;
	gResizing = false;
	gHoveringResize = false;
	if (!gOpen && gAppliedCursor)
	{
		Platform::SetCursorType(CursorType::Arrow);
		gAppliedCursor = false;
	}
	gCaretTimer = 0.0f;
	if (gOpen)
	{
		// Flush any stray toggle character ('`' / '~') from the text input queue
		Input::GetAndClearTextInputQueue();
		RebuildSuggestions();
	}
}

bool DevConsole::IsOpen()
{
	return gOpen;
}

void DevConsole::Toggle()
{
	SetOpen(!gOpen);
}

bool DevConsole::WantsMouseInput()
{
	if (!gOpen && gOpenAnim <= 0.01f) { return false; }
	if (gResizing) { return true; }
	const F32 h = CurrentConsoleHeight(gLastWindowSize.y);
	const Vector2 mp = Input::MousePosition();
	return mp.y <= h + ResizeHandleHeight;
}

bool DevConsole::WantsKeyboardInput()
{
	return gOpen;
}

void DevConsole::PushLog(ConsoleLogLevel level, StringView text)
{
	// Split multi-line strings into individual entries for crisp scrolling
	U64 start = 0;
	while (start <= text.Size())
	{
		U64 nl = start;
		while (nl < text.Size() && text[nl] != '\n') { ++nl; }

		U64 end = nl;
		if (end > start && text[end - 1] == '\r') { --end; }

		if (end > start || (start == 0 && nl == text.Size() && !text.Empty()))
		{
			String line(text.Data() + start, end - start);
			std::lock_guard<SpinLock> guard(gLogLock);
			if (gLogEntries.Size() < MaxLogEntries)
			{
				gLogEntries.Push({ level, Move(line) });
				gLogCount = gLogEntries.Size();
			}
			else
			{
				gLogEntries[gLogHead] = { level, Move(line) };
				gLogHead = (gLogHead + 1) % MaxLogEntries;
				gLogCount = MaxLogEntries;
			}
			if (gScrollFromBottom > 0)
			{
				++gScrollFromBottom;
			}
		}

		if (nl >= text.Size()) { break; }
		start = nl + 1;
	}
}

void DevConsole::Print(StringView text)
{
	PushLog(ConsoleLogLevel::Output, text);
}

void DevConsole::PrintError(StringView text)
{
	PushLog(ConsoleLogLevel::Error, text);
}

void DevConsole::ClearLog()
{
	std::lock_guard<SpinLock> guard(gLogLock);
	gLogEntries.Clear();
	gLogHead = 0;
	gLogCount = 0;
	gScrollFromBottom = 0;
}

void DevConsole::CopyRecentLogs(Vector<String>& outLines, U64 maxLines)
{
	outLines.Clear();
	if (maxLines == 0) { return; }
	std::lock_guard<SpinLock> guard(gLogLock);
	if (gLogCount == 0) { return; }
	const U64 count = Math::Min(maxLines, gLogCount);
	const U64 startOffset = gLogCount - count;
	outLines.Reserve(count);
	for (U64 i = 0; i < count; ++i)
	{
		const U64 logicalIdx = startOffset + i;
		const U64 idx = (gLogEntries.Size() < MaxLogEntries) ? logicalIdx : ((gLogHead + logicalIdx) % MaxLogEntries);
		outLines.Push(gLogEntries[idx].text);
	}
}

bool DevConsole::Execute(StringView commandLine)
{
	// Trim leading/trailing whitespace
	U64 a = 0;
	U64 b = commandLine.Size();
	while (a < b && std::isspace(static_cast<unsigned char>(commandLine[a]))) { ++a; }
	while (b > a && std::isspace(static_cast<unsigned char>(commandLine[b - 1]))) { --b; }
	if (a >= b) { return false; }

	StringView trimmed(commandLine.Data() + a, b - a);

	String echoed("> ");
	echoed.Append(trimmed);
	PushLog(ConsoleLogLevel::Command, echoed.View());

	Vector<String> chain = SplitCommandChain(trimmed);
	bool allSucceeded = true;

	for (const String& part : chain)
	{
		Vector<String> tokens = TokenizeSingleCommand(part.View());
		if (tokens.Empty()) { continue; }

		const String cmdLower = ToLowerAscii(tokens[0].View());
		bool found = false;
		for (const ConsoleCommandEntry& entry : gCommands)
		{
			if (entry.lowerName == cmdLower)
			{
				found = true;
				if (entry.callback)
				{
					entry.callback(tokens);
				}
				break;
			}
		}

		if (!found)
		{
			String err("Unknown command '");
			err.Append(tokens[0], "'. Type 'help' for a list of commands.");
			PrintError(err.View());
			allSucceeded = false;
		}
	}

	return allSucceeded;
}

void DevConsole::RegisterCommand(
	StringView name,
	StringView description,
	StringView usage,
	ConsoleCommandCallback callback,
	bool isProjectScoped)
{
	if (name.Empty() || !callback) { return; }
	const String lower = ToLowerAscii(name);
	for (ConsoleCommandEntry& entry : gCommands)
	{
		if (entry.lowerName == lower)
		{
			entry.name = String(name);
			entry.description = String(description);
			entry.usage = String(usage);
			entry.callback = Move(callback);
			entry.isCVar = false;
			entry.isProjectScoped = isProjectScoped;
			entry.extraCodeAddrA = nullptr;
			entry.extraCodeAddrB = nullptr;
			return;
		}
	}

	ConsoleCommandEntry entry{};
	entry.name = String(name);
	entry.lowerName = lower;
	entry.description = String(description);
	entry.usage = String(usage);
	entry.callback = Move(callback);
	entry.isCVar = false;
	entry.isProjectScoped = isProjectScoped;
	gCommands.Push(Move(entry));
}

bool DevConsole::UnregisterCommand(StringView name)
{
	const String lower = ToLowerAscii(name);
	for (U64 i = 0; i < gCommands.Size(); ++i)
	{
		if (gCommands[i].lowerName == lower)
		{
			gCommands.RemoveSwap(i);
			return true;
		}
	}
	return false;
}

void DevConsole::RegisterBoolCVar(
	StringView name,
	StringView description,
	Function<bool()> getter,
	Function<void(bool)> setter,
	bool isProjectScoped)
{
	const void* addrA = getter.CodeAddress();
	const void* addrB = setter.CodeAddress();
	String nameStr(name);
	String usageStr(name);
	usageStr.Append(" [0|1|true|false]");

	auto cb = [nameStr, g = Move(getter), s = Move(setter)](const Vector<String>& args) {
		if (args.Size() < 2)
		{
			String msg(nameStr);
			msg.Append(" = ", (g && g()) ? "true" : "false");
			DevConsole::Print(msg.View());
			return;
		}
		bool val = false;
		if (!ParseBoolArg(args[1].View(), val))
		{
			String err("Invalid bool value '");
			err.Append(args[1], "'. Expected 0/1/true/false.");
			DevConsole::PrintError(err.View());
			return;
		}
		if (s) { s(val); }
		String msg(nameStr);
		msg.Append(" = ", (g ? g() : val) ? "true" : "false");
		DevConsole::Print(msg.View());
	};

	RegisterCommand(name, description, usageStr.View(), Move(cb), isProjectScoped);
	const String lower = ToLowerAscii(name);
	for (ConsoleCommandEntry& entry : gCommands)
	{
		if (entry.lowerName == lower)
		{
			entry.isCVar = true;
			entry.extraCodeAddrA = addrA;
			entry.extraCodeAddrB = addrB;
			break;
		}
	}
}

void DevConsole::RegisterIntCVar(
	StringView name,
	StringView description,
	Function<I32()> getter,
	Function<void(I32)> setter,
	bool isProjectScoped)
{
	const void* addrA = getter.CodeAddress();
	const void* addrB = setter.CodeAddress();
	String nameStr(name);
	String usageStr(name);
	usageStr.Append(" [int]");

	auto cb = [nameStr, g = Move(getter), s = Move(setter)](const Vector<String>& args) {
		if (args.Size() < 2)
		{
			C buf[128]{};
			std::snprintf(buf, sizeof(buf), "%s = %d", nameStr.CStr(), g ? g() : 0);
			DevConsole::Print(buf);
			return;
		}
		I32 val = 0;
		if (!ParseIntArg(args[1].View(), val))
		{
			String err("Invalid integer value: ");
			err.Append(args[1]);
			DevConsole::PrintError(err.View());
			return;
		}
		if (s) { s(val); }
		C buf[128]{};
		std::snprintf(buf, sizeof(buf), "%s = %d", nameStr.CStr(), g ? g() : val);
		DevConsole::Print(buf);
	};

	RegisterCommand(name, description, usageStr.View(), Move(cb), isProjectScoped);
	const String lower = ToLowerAscii(name);
	for (ConsoleCommandEntry& entry : gCommands)
	{
		if (entry.lowerName == lower)
		{
			entry.isCVar = true;
			entry.extraCodeAddrA = addrA;
			entry.extraCodeAddrB = addrB;
			break;
		}
	}
}

void DevConsole::RegisterFloatCVar(
	StringView name,
	StringView description,
	Function<F32()> getter,
	Function<void(F32)> setter,
	bool isProjectScoped)
{
	const void* addrA = getter.CodeAddress();
	const void* addrB = setter.CodeAddress();
	String nameStr(name);
	String usageStr(name);
	usageStr.Append(" [float]");

	auto cb = [nameStr, g = Move(getter), s = Move(setter)](const Vector<String>& args) {
		if (args.Size() < 2)
		{
			C buf[128]{};
			std::snprintf(buf, sizeof(buf), "%s = %.3f", nameStr.CStr(), g ? g() : 0.0f);
			DevConsole::Print(buf);
			return;
		}
		F32 val = 0.0f;
		if (!ParseFloatArg(args[1].View(), val))
		{
			String err("Invalid float value: ");
			err.Append(args[1]);
			DevConsole::PrintError(err.View());
			return;
		}
		if (s) { s(val); }
		C buf[128]{};
		std::snprintf(buf, sizeof(buf), "%s = %.3f", nameStr.CStr(), g ? g() : val);
		DevConsole::Print(buf);
	};

	RegisterCommand(name, description, usageStr.View(), Move(cb), isProjectScoped);
	const String lower = ToLowerAscii(name);
	for (ConsoleCommandEntry& entry : gCommands)
	{
		if (entry.lowerName == lower)
		{
			entry.isCVar = true;
			entry.extraCodeAddrA = addrA;
			entry.extraCodeAddrB = addrB;
			break;
		}
	}
}

void DevConsole::RegisterStringCVar(
	StringView name,
	StringView description,
	Function<String()> getter,
	Function<void(StringView)> setter,
	bool isProjectScoped)
{
	const void* addrA = getter.CodeAddress();
	const void* addrB = setter.CodeAddress();
	String nameStr(name);
	String usageStr(name);
	usageStr.Append(" [value]");

	auto cb = [nameStr, g = Move(getter), s = Move(setter)](const Vector<String>& args) {
		if (args.Size() < 2)
		{
			String msg(nameStr);
			msg.Append(" = \"", g ? g() : String(), "\"");
			DevConsole::Print(msg.View());
			return;
		}
		if (s) { s(args[1].View()); }
		String msg(nameStr);
		msg.Append(" = \"", g ? g() : args[1], "\"");
		DevConsole::Print(msg.View());
	};

	RegisterCommand(name, description, usageStr.View(), Move(cb), isProjectScoped);
	const String lower = ToLowerAscii(name);
	for (ConsoleCommandEntry& entry : gCommands)
	{
		if (entry.lowerName == lower)
		{
			entry.isCVar = true;
			entry.extraCodeAddrA = addrA;
			entry.extraCodeAddrB = addrB;
			break;
		}
	}
}

void DevConsole::UnloadModuleCommands(void* nativeModuleHandle)
{
	const HMODULE targetModule = static_cast<HMODULE>(nativeModuleHandle);
	gCommands.RemoveAll([targetModule](const ConsoleCommandEntry& entry) {
		if (entry.isProjectScoped) { return true; }
		if (!targetModule) { return false; }

		const void* addrs[3] = {
			entry.callback.CodeAddress(),
			entry.extraCodeAddrA,
			entry.extraCodeAddrB
		};
		for (const void* addr : addrs)
		{
			if (!addr) { continue; }
			HMODULE ownerModule = nullptr;
			if (GetModuleHandleExW(
				GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCWSTR>(addr),
				&ownerModule) && ownerModule == targetModule)
			{
				return true;
			}
		}
		return false;
	});
	RebuildSuggestions();
}

void DevConsole::UpdateInput()
{
	const F32 dt = static_cast<F32>(Time::UnscaledDeltaTime());
	const F32 targetAnim = gOpen ? 1.0f : 0.0f;
	const F32 animSpeed = 14.0f;
	if (gOpenAnim < targetAnim)
	{
		gOpenAnim = Math::Min(targetAnim, gOpenAnim + dt * animSpeed);
	}
	else if (gOpenAnim > targetAnim)
	{
		gOpenAnim = Math::Max(targetAnim, gOpenAnim - dt * animSpeed);
	}

	// Toggle with ` / ~ (when no other UI text field is focused, or when console itself is open)
	if (Input::OnButtonDown(ButtonCode::OemTilde))
	{
		if (gOpen || !UI::HasTextFocus())
		{
			Toggle();
			return;
		}
	}

	if (!gOpen) { return; }

	gCaretTimer += dt;

	if (Input::OnButtonDown(ButtonCode::Escape))
	{
		SetOpen(false);
		return;
	}

	const Vector2 mp = Input::MousePosition();
	const F32 consoleH = CurrentConsoleHeight(gLastWindowSize.y);
	gHoveringResize = (mp.y >= consoleH - ResizeHandleHeight && mp.y <= consoleH + ResizeHandleHeight);

	if (gResizing || gHoveringResize)
	{
		Platform::SetCursorType(CursorType::ResizeNS);
		gAppliedCursor = true;
	}
	else if (mp.y >= consoleH - InputBarHeight && mp.y < consoleH - ResizeHandleHeight)
	{
		Platform::SetCursorType(CursorType::IBeam);
		gAppliedCursor = true;
	}
	else if (gAppliedCursor)
	{
		Platform::SetCursorType(CursorType::Arrow);
		gAppliedCursor = false;
	}

	// Bottom resize handle drag
	if (gResizing)
	{
		if (Input::ButtonDown(ButtonCode::LeftMouse))
		{
			if (gLastWindowSize.y > 0.0f)
			{
				const F32 newH = Math::Clamp(mp.y, MinHeightPixels, gLastWindowSize.y * 0.85f);
				gHeightFraction = newH / gLastWindowSize.y;
			}
		}
		else
		{
			gResizing = false;
		}
	}
	else if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		if (gHoveringResize)
		{
			gResizing = true;
		}
		else if (mp.y <= HeaderHeight)
		{
			// Check header filter buttons & Clear/Close buttons (right-aligned)
			const F32 btnH = 20.0f;
			const F32 btnY = 4.0f;
			F32 rx = gLastWindowSize.x - 10.0f;

			auto CheckRightBtn = [&](F32 w) -> bool {
				rx -= w;
				const bool hit = PointInRect(mp, { rx, btnY }, { w, btnH });
				rx -= 6.0f;
				return hit;
			};

			if (CheckRightBtn(24.0f)) { SetOpen(false); return; }
			if (CheckRightBtn(48.0f)) { ClearLog(); }
			if (CheckRightBtn(48.0f)) { gFilterMode = ConsoleFilterMode::Debug; gScrollFromBottom = 0; }
			if (CheckRightBtn(46.0f)) { gFilterMode = ConsoleFilterMode::Error; gScrollFromBottom = 0; }
			if (CheckRightBtn(44.0f)) { gFilterMode = ConsoleFilterMode::Warn;  gScrollFromBottom = 0; }
			if (CheckRightBtn(40.0f)) { gFilterMode = ConsoleFilterMode::Info;  gScrollFromBottom = 0; }
			if (CheckRightBtn(34.0f)) { gFilterMode = ConsoleFilterMode::All;   gScrollFromBottom = 0; }
		}
	}

	// Mouse wheel scrolling inside log area
	const I16 wheel = Input::MouseWheelDelta();
	if (wheel != 0 && mp.y <= consoleH)
	{
		const I32 deltaLines = (wheel > 0) ? 3 : -3;
		gScrollFromBottom = Math::Max(0, gScrollFromBottom + deltaLines);
	}

	if (Input::OnButtonDown(ButtonCode::Prior) || Input::OnButtonRepeat(ButtonCode::Prior))
	{
		gScrollFromBottom += 10;
	}
	if (Input::OnButtonDown(ButtonCode::Next) || Input::OnButtonRepeat(ButtonCode::Next))
	{
		gScrollFromBottom = Math::Max(0, gScrollFromBottom - 10);
	}

	// Keyboard shortcuts
	const bool ctrl = Input::ButtonDown(ButtonCode::Ctrl) || Input::ButtonDown(ButtonCode::LCtrl) || Input::ButtonDown(ButtonCode::RCtrl);
	if (ctrl)
	{
		if (Input::OnButtonDown(ButtonCode::L))
		{
			ClearLog();
			Input::GetAndClearTextInputQueue();
			return;
		}
		if (Input::OnButtonDown(ButtonCode::V))
		{
			InsertIntoInput(ReadClipboardText().View());
			Input::GetAndClearTextInputQueue();
			return;
		}
		if (Input::OnButtonDown(ButtonCode::C))
		{
			WriteClipboardText(gInputText.View());
			Input::GetAndClearTextInputQueue();
			return;
		}
	}

	// Printable character input
	Vector<C> chars = Input::GetAndClearTextInputQueue();
	if (!ctrl)
	{
		for (C c : chars)
		{
			if (c == '`' || c == '~') { continue; }
			const U8 uc = static_cast<U8>(c);
			if (uc >= 32 && uc <= 126)
			{
				StringView sv(&c, 1);
				InsertIntoInput(sv);
			}
		}
	}

	// Backspace / Delete
	if (Input::OnButtonDown(ButtonCode::Back) || Input::OnButtonRepeat(ButtonCode::Back))
	{
		if (gCursorPos > 0)
		{
			EraseRangeFromInput(gCursorPos - 1, 1);
		}
	}
	if (Input::OnButtonDown(ButtonCode::Delete) || Input::OnButtonRepeat(ButtonCode::Delete))
	{
		if (gCursorPos < gInputText.Size())
		{
			EraseRangeFromInput(gCursorPos, 1);
		}
	}

	// Cursor navigation
	if (Input::OnButtonDown(ButtonCode::Left) || Input::OnButtonRepeat(ButtonCode::Left))
	{
		if (gCursorPos > 0) { --gCursorPos; gCaretTimer = 0.0f; }
	}
	if (Input::OnButtonDown(ButtonCode::Right) || Input::OnButtonRepeat(ButtonCode::Right))
	{
		if (gCursorPos < gInputText.Size()) { ++gCursorPos; gCaretTimer = 0.0f; }
	}
	if (Input::OnButtonDown(ButtonCode::Home)) { gCursorPos = 0; gCaretTimer = 0.0f; }
	if (Input::OnButtonDown(ButtonCode::End))  { gCursorPos = gInputText.Size(); gCaretTimer = 0.0f; }

	// Tab autocomplete
	if (Input::OnButtonDown(ButtonCode::Tab) && !gSuggestions.Empty())
	{
		if (gSuggestions.Size() == 1)
		{
			gInputText = gCommands[gSuggestions[0]].name;
			gInputText.Push(' ');
			gCursorPos = gInputText.Size();
			gCaretTimer = 0.0f;
			RebuildSuggestions();
		}
		else
		{
			// Cycle through suggestions
			gSuggestionCursor = (gSuggestionCursor + 1) % static_cast<I32>(gSuggestions.Size());
			gInputText = gCommands[gSuggestions[static_cast<U64>(gSuggestionCursor)]].name;
			gCursorPos = gInputText.Size();
			gCaretTimer = 0.0f;
		}
	}

	// Command history (Up / Down)
	if (Input::OnButtonDown(ButtonCode::Up) || Input::OnButtonRepeat(ButtonCode::Up))
	{
		if (!gHistory.Empty())
		{
			if (gHistoryIndex < 0)
			{
				gHistoryDraft = gInputText;
				gHistoryIndex = static_cast<I32>(gHistory.Size()) - 1;
			}
			else if (gHistoryIndex > 0)
			{
				--gHistoryIndex;
			}
			gInputText = gHistory[static_cast<U64>(gHistoryIndex)];
			gCursorPos = gInputText.Size();
			gCaretTimer = 0.0f;
			RebuildSuggestions();
		}
	}
	if (Input::OnButtonDown(ButtonCode::Down) || Input::OnButtonRepeat(ButtonCode::Down))
	{
		if (gHistoryIndex >= 0)
		{
			if (gHistoryIndex + 1 < static_cast<I32>(gHistory.Size()))
			{
				++gHistoryIndex;
				gInputText = gHistory[static_cast<U64>(gHistoryIndex)];
			}
			else
			{
				gHistoryIndex = -1;
				gInputText = gHistoryDraft;
			}
			gCursorPos = gInputText.Size();
			gCaretTimer = 0.0f;
			RebuildSuggestions();
		}
	}

	// Submit command (Return / Enter)
	if (Input::OnButtonDown(ButtonCode::Return))
	{
		String submitted = gInputText;
		gInputText.Clear();
		gCursorPos = 0;
		gHistoryIndex = -1;
		gHistoryDraft.Clear();
		gSuggestions.Clear();
		gSuggestionCursor = -1;
		gScrollFromBottom = 0;
		gCaretTimer = 0.0f;

		if (!submitted.Empty())
		{
			if (gHistory.Empty() || gHistory.Back() != submitted)
			{
				if (gHistory.Size() >= MaxHistoryEntries)
				{
					gHistory.Remove(0);
				}
				gHistory.Push(submitted);
			}
			Execute(submitted.View());
		}
	}
}

void DevConsole::RenderOverlay(const DevConsoleOverlayDrawer& d)
{
	if (!d.drawRect || !d.drawText || d.windowSize.x <= 0.0f || d.windowSize.y <= 0.0f) { return; }
	gLastWindowSize = d.windowSize;

	if (gOpenAnim <= 0.005f) { return; }

	const F32 W = d.windowSize.x;
	const F32 H = CurrentConsoleHeight(d.windowSize.y);
	const Color bgCol       = { 0.06f, 0.07f, 0.09f, 0.94f };
	const Color headerCol   = { 0.09f, 0.11f, 0.15f, 0.98f };
	const Color inputBgCol  = { 0.04f, 0.05f, 0.07f, 0.98f };
	const Color borderCol   = { 0.24f, 0.30f, 0.40f, 0.95f };
	const Color accentCol   = { 0.26f, 0.56f, 0.92f, 1.0f };
	const Color btnIdleCol  = { 0.14f, 0.17f, 0.22f, 0.95f };
	const Color textMuted   = { 0.62f, 0.68f, 0.76f, 1.0f };
	const Color textBright  = { 0.92f, 0.95f, 0.98f, 1.0f };

	// Main console background
	d.drawRect(d.ctx, { 0.0f, 0.0f }, { W, H }, bgCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
	// Bottom border / resize handle
	d.drawRect(d.ctx, { 0.0f, H - 2.0f }, { W, 2.0f }, (gResizing || gHoveringResize) ? accentCol : borderCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });

	// Header bar
	d.drawRect(d.ctx, { 0.0f, 0.0f }, { W, HeaderHeight }, headerCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
	d.drawRect(d.ctx, { 0.0f, HeaderHeight - 1.0f }, { W, 1.0f }, borderCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
	d.drawText(d.ctx, { 10.0f, 0.0f }, { 240.0f, HeaderHeight }, "DEV CONSOLE", 13.0f, accentCol, 0, true);

	if (gScrollFromBottom > 0)
	{
		d.drawText(d.ctx, { 130.0f, 0.0f }, { 180.0f, HeaderHeight }, "(Scrolled - wheel down)", 11.5f, textMuted, 0, true);
	}

	// Header right-aligned filter pills & Clear/Close buttons
	const F32 btnH = 20.0f;
	const F32 btnY = 4.0f;
	F32 rx = W - 10.0f;
	auto DrawRightBtn = [&](F32 w, StringView label, bool active) {
		rx -= w;
		d.drawRect(d.ctx, { rx, btnY }, { w, btnH }, active ? accentCol : btnIdleCol, 3.0f, 1.0f, borderCol);
		d.drawText(d.ctx, { rx, btnY }, { w, btnH }, label, 11.5f, active ? textBright : textMuted, 1, true);
		rx -= 6.0f;
	};

	DrawRightBtn(24.0f, "X", false);
	DrawRightBtn(48.0f, "Clear", false);
	DrawRightBtn(48.0f, "Debug", gFilterMode == ConsoleFilterMode::Debug);
	DrawRightBtn(46.0f, "Error", gFilterMode == ConsoleFilterMode::Error);
	DrawRightBtn(44.0f, "Warn",  gFilterMode == ConsoleFilterMode::Warn);
	DrawRightBtn(40.0f, "Info",  gFilterMode == ConsoleFilterMode::Info);
	DrawRightBtn(34.0f, "All",   gFilterMode == ConsoleFilterMode::All);

	// Log viewport
	const F32 logTop = HeaderHeight + 4.0f;
	const F32 logBottom = H - InputBarHeight - 4.0f;
	const F32 logHeight = Math::Max(0.0f, logBottom - logTop);

	if (logHeight > LogLineHeight)
	{
		// Collect filtered indices under lock
		static Vector<ConsoleLogEntry> snapshot;
		snapshot.Clear();
		{
			std::lock_guard<SpinLock> guard(gLogLock);
			snapshot.Reserve(gLogCount);
			for (U64 i = 0; i < gLogCount; ++i)
			{
				const U64 idx = (gLogEntries.Size() < MaxLogEntries) ? i : ((gLogHead + i) % MaxLogEntries);
				if (PassesFilter(gLogEntries[idx].level))
				{
					snapshot.Push(gLogEntries[idx]);
				}
			}
		}

		const I32 visibleLines = Math::Max(1, static_cast<I32>(logHeight / LogLineHeight));
		const I32 totalLines = static_cast<I32>(snapshot.Size());
		const I32 maxScroll = Math::Max(0, totalLines - visibleLines);
		if (gScrollFromBottom > maxScroll) { gScrollFromBottom = maxScroll; }

		const I32 endLine = totalLines - gScrollFromBottom;
		const I32 startLine = Math::Max(0, endLine - visibleLines);

		if (d.setClip) { d.setClip(d.ctx, { 0.0f, logTop }, { W, logHeight }); }

		F32 y = logBottom - static_cast<F32>(endLine - startLine) * LogLineHeight;
		for (I32 i = startLine; i < endLine; ++i)
		{
			const ConsoleLogEntry& entry = snapshot[static_cast<U64>(i)];
			d.drawText(
				d.ctx,
				{ 10.0f, y },
				{ W - 26.0f, LogLineHeight },
				entry.text.View(),
				LogFontSize,
				LevelColor(entry.level),
				0,
				true
			);
			y += LogLineHeight;
		}

		// Thin scrollbar indicator if scrollable
		if (totalLines > visibleLines)
		{
			const F32 trackH = logHeight;
			const F32 thumbH = Math::Clamp(trackH * (static_cast<F32>(visibleLines) / static_cast<F32>(totalLines)), 20.0f, trackH);
			const F32 scrollFrac = (maxScroll > 0) ? (1.0f - static_cast<F32>(gScrollFromBottom) / static_cast<F32>(maxScroll)) : 1.0f;
			const F32 thumbY = logTop + scrollFrac * (trackH - thumbH);
			d.drawRect(d.ctx, { W - 9.0f, logTop }, { 5.0f, trackH }, { 0.10f, 0.12f, 0.16f, 0.6f }, 2.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
			d.drawRect(d.ctx, { W - 9.0f, thumbY }, { 5.0f, thumbH }, { 0.45f, 0.52f, 0.64f, 0.85f }, 2.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
		}

		if (d.resetClip) { d.resetClip(d.ctx); }
	}

	// Input bar at bottom of console
	const F32 inputY = H - InputBarHeight;
	d.drawRect(d.ctx, { 0.0f, inputY }, { W, InputBarHeight }, inputBgCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
	d.drawRect(d.ctx, { 0.0f, inputY }, { W, 1.0f }, borderCol, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });

	d.drawText(d.ctx, { 10.0f, inputY }, { 16.0f, InputBarHeight }, ">", 14.0f, accentCol, 0, true);

	const F32 textStartX = 26.0f;
	const F32 inputFontSize = 13.5f;
	if (!gInputText.Empty())
	{
		d.drawText(d.ctx, { textStartX, inputY }, { W - textStartX - 10.0f, InputBarHeight }, gInputText.View(), inputFontSize, textBright, 0, true);
	}
	else
	{
		d.drawText(d.ctx, { textStartX, inputY }, { W - textStartX - 10.0f, InputBarHeight }, "Type a command (Tab to autocomplete, 'help' for list)...", inputFontSize, { 0.40f, 0.45f, 0.54f, 0.85f }, 0, true);
	}

	// Blinking caret
	if (gOpen && (static_cast<I32>(gCaretTimer * 2.0f) % 2 == 0))
	{
		F32 caretOffset = 0.0f;
		if (gCursorPos > 0)
		{
			StringView prefix(gInputText.CStr(), Math::Min(gCursorPos, gInputText.Size()));
			caretOffset = d.measureText ? d.measureText(d.ctx, prefix, inputFontSize) : (static_cast<F32>(prefix.Size()) * inputFontSize * 0.52f);
		}
		d.drawRect(d.ctx, { textStartX + caretOffset, inputY + 5.0f }, { 1.5f, InputBarHeight - 10.0f }, textBright, 0.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
	}

	// Autocomplete suggestions popup (below console input bar)
	if (gOpen && !gSuggestions.Empty())
	{
		const U64 maxShown = Math::Min(static_cast<U64>(8), gSuggestions.Size());
		const F32 rowH = 20.0f;
		const F32 popW = Math::Min(540.0f, W - 20.0f);
		const F32 popH = static_cast<F32>(maxShown) * rowH + 6.0f;
		const F32 popX = textStartX;
		const F32 popY = H + 2.0f;

		d.drawRect(d.ctx, { popX, popY }, { popW, popH }, { 0.08f, 0.10f, 0.14f, 0.97f }, 4.0f, 1.0f, borderCol);
		for (U64 i = 0; i < maxShown; ++i)
		{
			const ConsoleCommandEntry& cmd = gCommands[gSuggestions[i]];
			const F32 ry = popY + 3.0f + static_cast<F32>(i) * rowH;
			const bool selected = (static_cast<I32>(i) == gSuggestionCursor);
			if (selected)
			{
				d.drawRect(d.ctx, { popX + 3.0f, ry }, { popW - 6.0f, rowH }, { 0.18f, 0.34f, 0.58f, 0.85f }, 2.0f, 0.0f, { 0.0f, 0.0f, 0.0f, 0.0f });
			}
			d.drawText(d.ctx, { popX + 8.0f, ry }, { 170.0f, rowH }, cmd.name.View(), 12.5f, selected ? textBright : accentCol, 0, true);
			if (!cmd.description.Empty())
			{
				d.drawText(d.ctx, { popX + 182.0f, ry }, { popW - 190.0f, rowH }, cmd.description.View(), 11.5f, textMuted, 0, true);
			}
		}
	}
}
