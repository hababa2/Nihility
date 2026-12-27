#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"

struct NH_API DiscordActivity
{
	String details;
	String state;
	String largeImageKey;
	String largeImageText;
	String smallImageKey;
	String smallImageText;
	U64 startTimestamp = 0; // Unix epoch seconds (0 = omitted)
	U64 endTimestamp = 0;   // Unix epoch seconds (0 = omitted)
	U32 partySize = 0;
	U32 partyMax = 0;

	bool operator==(const DiscordActivity& other) const = default;
};

class NH_API DiscordRPC
{
public:
	static constexpr StringView EngineAppId = "1200965397206274118";
	static constexpr StringView EnginePublicKey = "d9297a3898dba839b708c9ce37b1583c69f80375b90abd0c3a163db92d2f958c";
	static constexpr StringView EngineLargeImageKey = "nihility_logo_large";
	static constexpr StringView EngineSmallImageKey = "nihility_logo_medium";

	static bool Initialize(StringView applicationId, StringView publicKey = {});
	static void Shutdown();
	static void Update();

	static bool IsInitialized();
	static bool IsConnected();
	static const String& ApplicationId();
	static const String& PublicKey();

	static void SetActivity(const DiscordActivity& activity);
	static void UpdatePresence(StringView details, StringView state = {});
	static void ClearActivity();

private:
	static bool TryConnectPipe();
	static void DisconnectPipe(bool sendCloseFrame);
	static bool WriteFrame(U32 opcode, StringView jsonPayload);
	static void PumpIncomingFrames();
	static bool SendCurrentActivity();
	static String BuildActivityJson(const DiscordActivity& activity, U64 nonceValue);

	static void* pipeHandle;
	static String appId;
	static String pubKey;
	static DiscordActivity currentActivity;
	static bool initialized;
	static bool connected;
	static bool ready;
	static bool hasActivity;
	static bool activityDirty;
	static F64 lastConnectAttempt;
	static F64 lastActivitySend;
	static U64 nonceCounter;

	STATIC_CLASS(DiscordRPC);
};

