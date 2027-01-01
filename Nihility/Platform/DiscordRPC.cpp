#include "DiscordRPC.hpp"

#include "Core/Logger.hpp"
#include "Core/Time.hpp"

#ifdef NH_PLATFORM_WINDOWS
#include "Platform/WindowsInclude.hpp"
#endif

#include <cstring>

void* DiscordRPC::pipeHandle = nullptr;
String DiscordRPC::appId{};
String DiscordRPC::pubKey{};
DiscordActivity DiscordRPC::currentActivity{};
bool DiscordRPC::initialized = false;
bool DiscordRPC::connected = false;
bool DiscordRPC::ready = false;
bool DiscordRPC::hasActivity = false;
bool DiscordRPC::activityDirty = false;
F64 DiscordRPC::lastConnectAttempt = -100.0;
F64 DiscordRPC::lastActivitySend = -100.0;
U64 DiscordRPC::nonceCounter = 1;

static constexpr U32 OpcodeHandshake = 0;
static constexpr U32 OpcodeFrame     = 1;
static constexpr U32 OpcodeClose     = 2;
static constexpr U32 OpcodePing      = 3;
static constexpr U32 OpcodePong      = 4;

static constexpr F64 ReconnectIntervalSec = 5.0;
static constexpr F64 ActivityRateLimitSec = 1.0;

static void AppendJsonEscaped(String& out, StringView sv)
{
	out.Push('"');
	for (U64 i = 0; i < sv.Size(); ++i)
	{
		const C c = sv[i];
		switch (c)
		{
		case '"':  out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (static_cast<unsigned char>(c) >= 0x20)
			{
				out.Push(c);
			}
			break;
		}
	}
	out.Push('"');
}

bool DiscordRPC::Initialize(StringView applicationId, StringView publicKey)
{
	if (applicationId.Empty())
	{
		Shutdown();
		return false;
	}

	if (initialized && appId == applicationId)
	{
		pubKey = String(publicKey);
		return true;
	}

	Shutdown();

	appId = String(applicationId);
	pubKey = String(publicKey);
	initialized = true;
	connected = false;
	ready = false;
	hasActivity = false;
	activityDirty = false;
	lastConnectAttempt = -100.0;
	lastActivitySend = -100.0;

	if (TryConnectPipe())
	{
		Logger::Trace("DiscordRPC: handshake sent with app ID ", appId);
	}
	return true;
}

void DiscordRPC::Shutdown()
{
	if (connected && ready && hasActivity)
	{
		String clearJson;
		clearJson.Append("{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":",
#ifdef NH_PLATFORM_WINDOWS
			static_cast<U32>(GetCurrentProcessId()),
#else
			0u,
#endif
			"},\"nonce\":\"", nonceCounter++, "\"}");
		WriteFrame(OpcodeFrame, clearJson.View());
	}

	DisconnectPipe(true);
	initialized = false;
	connected = false;
	ready = false;
	hasActivity = false;
	activityDirty = false;
	appId.Clear();
	pubKey.Clear();
	currentActivity = {};
}

void DiscordRPC::Update()
{
	if (!initialized || appId.Empty()) { return; }

	const F64 now = Time::AbsoluteTime();

	if (!connected)
	{
		if (now - lastConnectAttempt >= ReconnectIntervalSec)
		{
			lastConnectAttempt = now;
			if (TryConnectPipe())
			{
				Logger::Trace("DiscordRPC: connected to Discord IPC, awaiting READY...");
			}
		}
		return;
	}

	PumpIncomingFrames();

	if (connected && ready && activityDirty && (now - lastActivitySend >= ActivityRateLimitSec))
	{
		if (SendCurrentActivity())
		{
			activityDirty = false;
			lastActivitySend = now;
		}
	}
}

bool DiscordRPC::IsInitialized() { return initialized; }
bool DiscordRPC::IsConnected() { return connected; }
const String& DiscordRPC::ApplicationId() { return appId; }
const String& DiscordRPC::PublicKey() { return pubKey; }

void DiscordRPC::SetActivity(const DiscordActivity& activity)
{
	if (hasActivity && currentActivity == activity) { return; }
	currentActivity = activity;
	hasActivity = true;
	activityDirty = true;
}

void DiscordRPC::UpdatePresence(StringView details, StringView state)
{
	DiscordActivity next = currentActivity;
	next.details = String(details);
	next.state = String(state);
	if (next.startTimestamp == 0)
	{
		next.startTimestamp = Time::SecondsSinceEpoch();
	}
	SetActivity(next);
}

void DiscordRPC::ClearActivity()
{
	currentActivity = {};
	hasActivity = false;
	activityDirty = true;
}

bool DiscordRPC::TryConnectPipe()
{
#ifdef NH_PLATFORM_WINDOWS
	DisconnectPipe(false);

	for (U32 i = 0; i < 10; ++i)
	{
		wchar_t pipeName[64]{};
		swprintf_s(pipeName, L"\\\\.\\pipe\\discord-ipc-%u", i);

		HANDLE h = CreateFileW(
			pipeName,
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr
		);

		if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY)
		{
			if (WaitNamedPipeW(pipeName, 50))
			{
				h = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
			}
		}

		if (h != INVALID_HANDLE_VALUE)
		{
			pipeHandle = h;
			String handshake("{\"v\":1,\"client_id\":");
			AppendJsonEscaped(handshake, appId.View());
			handshake.Push('}');

			if (WriteFrame(OpcodeHandshake, handshake.View()))
			{
				connected = true;
				ready = false;
				lastConnectAttempt = Time::AbsoluteTime();
				return true;
			}
			DisconnectPipe(false);
		}
	}
#endif
	return false;
}

void DiscordRPC::DisconnectPipe(bool sendCloseFrame)
{
#ifdef NH_PLATFORM_WINDOWS
	if (pipeHandle)
	{
		if (sendCloseFrame && connected)
		{
			WriteFrame(OpcodeClose, "{}");
		}
		CloseHandle(static_cast<HANDLE>(pipeHandle));
		pipeHandle = nullptr;
	}
#endif
	connected = false;
	ready = false;
}

bool DiscordRPC::WriteFrame(U32 opcode, StringView jsonPayload)
{
#ifdef NH_PLATFORM_WINDOWS
	if (!pipeHandle) { return false; }

	const U32 len = static_cast<U32>(jsonPayload.Size());
	Vector<U8> packet(8u + len, 0);
	std::memcpy(packet.Data(), &opcode, sizeof(U32));
	std::memcpy(packet.Data() + 4, &len, sizeof(U32));
	if (len > 0)
	{
		std::memcpy(packet.Data() + 8, jsonPayload.Data(), len);
	}

	DWORD written = 0;
	BOOL ok = WriteFile(static_cast<HANDLE>(pipeHandle), packet.Data(), static_cast<DWORD>(packet.Size()), &written, nullptr);
	if (!ok || written != static_cast<DWORD>(packet.Size()))
	{
		DisconnectPipe(false);
		return false;
	}
	return true;
#else
	(void)opcode;
	(void)jsonPayload;
	return false;
#endif
}

void DiscordRPC::PumpIncomingFrames()
{
#ifdef NH_PLATFORM_WINDOWS
	if (!pipeHandle || !connected) { return; }

	for (U32 guard = 0; guard < 16; ++guard)
	{
		DWORD avail = 0;
		if (!PeekNamedPipe(static_cast<HANDLE>(pipeHandle), nullptr, 0, nullptr, &avail, nullptr))
		{
			DisconnectPipe(false);
			return;
		}
		if (avail < 8) { return; }

		U32 header[2]{};
		DWORD readBytes = 0;
		if (!ReadFile(static_cast<HANDLE>(pipeHandle), header, 8, &readBytes, nullptr) || readBytes != 8)
		{
			DisconnectPipe(false);
			return;
		}

		const U32 opcode = header[0];
		const U32 payloadLen = header[1];
		if (payloadLen > 256u * 1024u)
		{
			DisconnectPipe(false);
			return;
		}

		String payload;
		if (payloadLen > 0)
		{
			payload.Resize(payloadLen);
			DWORD bodyRead = 0;
			if (!ReadFile(static_cast<HANDLE>(pipeHandle), payload.Data(), payloadLen, &bodyRead, nullptr) || bodyRead != payloadLen)
			{
				DisconnectPipe(false);
				return;
			}
		}

		if (opcode == OpcodePing)
		{
			WriteFrame(OpcodePong, payload.View());
		}
		else if (opcode == OpcodeClose)
		{
			Logger::Warn("DiscordRPC: pipe closed by Discord: ", payload);
			DisconnectPipe(false);
			return;
		}
		else if (opcode == OpcodeFrame)
		{
			if (!ready && payload.Contains("\"READY\""))
			{
				ready = true;
				Logger::Trace("DiscordRPC: READY received from Discord.");
				if (hasActivity)
				{
					activityDirty = true;
					lastActivitySend = -100.0; // Send immediately now that Discord is ready
				}
			}
			else if (payload.Contains("\"ERROR\""))
			{
				Logger::Warn("DiscordRPC: Discord returned error: ", payload);
			}
		}
	}
#endif
}

String DiscordRPC::BuildActivityJson(const DiscordActivity& activity, U64 nonceValue)
{
	String out;
	out.Reserve(512);

#ifdef NH_PLATFORM_WINDOWS
	const U32 pid = static_cast<U32>(GetCurrentProcessId());
#else
	const U32 pid = 0u;
#endif

	out.Append("{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":", pid);

	if (hasActivity)
	{
		out += ",\"activity\":{";
		bool needComma = false;

		auto Comma = [&]() {
			if (needComma) { out.Push(','); }
			needComma = true;
		};

		if (!activity.details.Empty())
		{
			Comma();
			out += "\"details\":";
			AppendJsonEscaped(out, activity.details.View());
		}
		if (!activity.state.Empty())
		{
			Comma();
			out += "\"state\":";
			AppendJsonEscaped(out, activity.state.View());
		}

		if (activity.startTimestamp > 0 || activity.endTimestamp > 0)
		{
			Comma();
			out += "\"timestamps\":{";
			bool tComma = false;
			if (activity.startTimestamp > 0)
			{
				out.Append("\"start\":", activity.startTimestamp);
				tComma = true;
			}
			if (activity.endTimestamp > 0)
			{
				if (tComma) { out.Push(','); }
				out.Append("\"end\":", activity.endTimestamp);
			}
			out.Push('}');
		}

		const bool hasAssets = !activity.largeImageKey.Empty() || !activity.largeImageText.Empty() ||
			!activity.smallImageKey.Empty() || !activity.smallImageText.Empty();
		if (hasAssets)
		{
			Comma();
			out += "\"assets\":{";
			bool aComma = false;
			auto AddAsset = [&](StringView key, StringView val)
			{
				if (val.Empty()) { return; }
				if (aComma) { out.Push(','); }
				aComma = true;
				out.Append("\"", key, "\":");
				AppendJsonEscaped(out, val);
			};
			AddAsset("large_image", activity.largeImageKey.View());
			AddAsset("large_text", activity.largeImageText.View());
			AddAsset("small_image", activity.smallImageKey.View());
			AddAsset("small_text", activity.smallImageText.View());
			out.Push('}');
		}

		if (activity.partySize > 0 && activity.partyMax >= activity.partySize)
		{
			Comma();
			out.Append("\"party\":{\"size\":[", activity.partySize, ",", activity.partyMax, "]}");
		}

		out.Push('}');
	}

	out.Append("},\"nonce\":\"", nonceValue, "\"}");
	return out;
}

bool DiscordRPC::SendCurrentActivity()
{
	String json = BuildActivityJson(currentActivity, nonceCounter++);
	return WriteFrame(OpcodeFrame, json.View());
}

