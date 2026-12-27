#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Resources/AssetHash.hpp"

#include <memory>

enum class AnimationEventType : U8
{
	PlaySound = 0,
	SpawnParticles,
	SpawnPrefab,
	Custom
};

struct NH_API ParticleBurstDesc
{
	U32 count = 8;
	F32 lifetime = 0.45f;
	F32 speed = 70.0f;
	F32 spreadDeg = 140.0f;
	F32 directionDeg = -90.0f;
	F32 size = 4.0f;
	F32 endSize = 1.0f;
	F32 gravity = 180.0f;
	Vector2 offset{ 0.0f, 0.0f };
	Vector4 startColor{ 0.96f, 0.90f, 0.78f, 1.0f };
	Vector4 endColor{ 0.96f, 0.90f, 0.78f, 0.0f };
	U32 zIndex = 20;
};

struct NH_API AnimationEventDef
{
	U32 frameIndex = 0;
	AnimationEventType type = AnimationEventType::PlaySound;
	String name;
	String assetKey;
	AssetId assetId = InvalidAssetId;
	F32 volume = 1.0f;
	F32 pitch = 1.0f;
	bool spatial = false;
	Vector2 offset{ 0.0f, 0.0f };
	String stringParam;
	F32 floatParam = 0.0f;
	ParticleBurstDesc particles{};
};

struct NH_API AnimationEventInvocation
{
	U32 entityId = U32_MAX;
	String stateName;
	String clipName;
	U32 frameIndex = 0;
	AnimationEventType type = AnimationEventType::Custom;
	String eventName;
	String stringParam;
	F32 floatParam = 0.0f;
	Vector2 worldPosition{ 0.0f, 0.0f };
};

struct NH_API AnimationFrame
{
	U16 tileIndex = 0;
	F32 durationScale = 1.0f;
};

enum class AnimCurveMode : U8
{
	Step = 0,
	Linear,
	Smooth
};

struct NH_API AnimationPropertyKeyframe
{
	F32 time = 0.0f;
	Vector4 value{ 0.0f, 0.0f, 0.0f, 0.0f };
	String stringValue;
};

struct NH_API AnimationPropertyTrack
{
	String componentName;
	String fieldName;
	AnimCurveMode curveMode = AnimCurveMode::Linear;
	bool relative = false;
	F32 noiseAmplitude = 0.0f;
	F32 noiseFrequency = 4.0f;
	Vector<AnimationPropertyKeyframe> keyframes;

	void SortKeyframes();
	Vector4 Evaluate(F32 normalizedTime, bool loop, String* outString = nullptr) const;
	static F32 SampleNoise1D(F32 x);
};

struct NH_API AnimationClip
{
	String name = "Idle";
	String textureKey;
	AssetId textureId = InvalidAssetId;
	String normalTextureKey;
	AssetId normalTextureId = InvalidAssetId;

	U32 frameWidth = 32;
	U32 frameHeight = 32;
	U32 columns = 1;
	U32 rows = 1;
	U32 margin = 0;
	U32 spacing = 0;

	F32 fps = 10.0f;
	bool loop = true;
	bool facingRight = true;

	Vector<AnimationFrame> frames;
	Vector<AnimationEventDef> events;
	Vector<AnimationPropertyTrack> propertyTracks;

	U32 SheetCellCount() const { return columns * rows; }
	void RecomputeGridFromTexture();
	void GetCellUV(U16 tileIndex, Vector2& outUvMin, Vector2& outUvMax) const;
	F32 FrameDuration(U32 frameIdx) const;
	F32 FrameStartNormalized(U32 frameIdx) const;
	F32 TotalDuration() const;
};

enum class AnimParamType : U8
{
	Bool = 0,
	Float,
	Int,
	Trigger
};

struct NH_API AnimParamValue
{
	AnimParamType type = AnimParamType::Bool;
	bool boolVal = false;
	F32 floatVal = 0.0f;
	I32 intVal = 0;
};

struct NH_API AnimParameterDef
{
	String name = "Param";
	AnimParamType type = AnimParamType::Bool;
	bool defaultBool = false;
	F32 defaultFloat = 0.0f;
	I32 defaultInt = 0;
};

enum class AnimCompareOp : U8
{
	Equals = 0,
	NotEquals,
	Greater,
	Less,
	GreaterOrEqual,
	LessOrEqual,
	TriggerSet
};

struct NH_API AnimCondition
{
	String paramName;
	AnimCompareOp op = AnimCompareOp::Equals;
	bool boolValue = true;
	F32 floatValue = 0.0f;
	I32 intValue = 0;
};

struct NH_API AnimState
{
	String name = "Idle";
	String clipName = "Idle";
	F32 speed = 1.0f;
};

struct NH_API AnimTransition
{
	String fromState = "Idle";
	String toState = "Idle";
	bool hasExitTime = false;
	F32 exitTime = 1.0f;
	I32 priority = 0;
	Vector<AnimCondition> conditions;
};

struct NH_API AnimationController
{
	U32 formatVersion = 1;
	AssetId id = InvalidAssetId;
	String name = "NewAnimator";
	String assetKey;
	String entryState = "Idle";

	Vector<AnimParameterDef> parameters;
	Vector<AnimationClip> clips;
	Vector<AnimState> states;
	Vector<AnimTransition> transitions;

	AnimationClip* FindClip(StringView clipName);
	const AnimationClip* FindClip(StringView clipName) const;
	AnimState* FindState(StringView stateName);
	const AnimState* FindState(StringView stateName) const;
	AnimParameterDef* FindParameter(StringView paramName);
	const AnimParameterDef* FindParameter(StringView paramName) const;

	void ResolveAssetIds();
};

struct NH_API SpriteAnimator
{
	AssetId controllerId = InvalidAssetId;
	String initialState;
	F32 playbackSpeed = 1.0f;
	bool playing = true;
	bool autoDriveFromPhysics = true;
	bool defaultFacingRight = true;
	bool randomizeStartTime = false;

	String currentState;
	U32 currentFrameCursor = 0;
	F32 frameTimer = 0.0f;
	F32 elapsedStateTime = 0.0f;
	F32 noiseSeed = 0.0f;
	bool clipFinished = false;
	bool initialized = false;
	bool facingRight = true;
	AssetId boundControllerId = InvalidAssetId;
	Hashmap<String, AnimParamValue> params;
	Hashmap<String, Vector4> propertyBaseValues;

	void SetFacingRight(bool right) { facingRight = right; }

	void SetBool(StringView name, bool value);
	void SetFloat(StringView name, F32 value);
	void SetInt(StringView name, I32 value);
	void SetTrigger(StringView name);
	void ResetTrigger(StringView name);

	bool GetBool(StringView name, bool fallback = false) const;
	F32 GetFloat(StringView name, F32 fallback = 0.0f) const;
	I32 GetInt(StringView name, I32 fallback = 0) const;

	void PlayState(StringView stateName, bool forceRestart = true);
	void ResetRuntime();

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
};

class NH_API AnimationManager
{
public:
	static std::shared_ptr<AnimationController> Load(AssetId controllerId);
	static std::shared_ptr<AnimationController> Load(StringView virtualPath);
	static std::shared_ptr<AnimationController> Get(AssetId controllerId);

	static bool Save(const AnimationController& controller, StringView virtualPath);
	static bool DeleteController(AssetId controllerId);
	static void RegisterInMemory(std::shared_ptr<AnimationController> controller);

	static Vector<std::shared_ptr<AnimationController>> GetAllLoaded();
	static void LoadAllProjectControllers();
	static void Clear();

	static String SerializeToText(const AnimationController& controller);
	static bool DeserializeFromText(StringView text, AnimationController& outController);
	static bool SerializeToBinary(const AnimationController& controller, DataWriter& outWriter);
	static bool DeserializeFromBinary(const void* data, U64 size, AnimationController& outController);
	static bool IsBinaryFormat(const void* data, U64 size);
	static bool CookFileToBinary(const Path& srcTextPath, const Path& dstBinaryPath);

private:
	static Hashmap<AssetId, std::shared_ptr<AnimationController>> controllers;

	STATIC_CLASS(AnimationManager);
};

class NH_API AnimationSystem
{
public:
	using EventCallback = Function<void(const AnimationEventInvocation&)>;

	static bool Initialize();
	static void Shutdown();
	static void Update();

	static void SetEventCallback(EventCallback callback);
	static void ClearEventCallback();

	static void SpawnParticleBurst(const ParticleBurstDesc& desc, Vector2 worldPos, bool flipX = false);
	static void ClearParticles();

	static void ExecuteEvent(
		U32 entityId,
		const AnimationEventDef& ev,
		StringView stateName,
		StringView clipName,
		Vector2 worldPos,
		bool flipX = false);

	static bool EvaluateCondition(const AnimCondition& cond, const Hashmap<String, AnimParamValue>& params);

private:
	struct ActiveParticle
	{
		Vector2 position{ 0.0f, 0.0f };
		Vector2 velocity{ 0.0f, 0.0f };
		F32 age = 0.0f;
		F32 lifetime = 0.5f;
		F32 startSize = 4.0f;
		F32 endSize = 1.0f;
		F32 gravity = 180.0f;
		Vector4 startColor{ 1.0f };
		Vector4 endColor{ 1.0f, 1.0f, 1.0f, 0.0f };
		U32 zIndex = 20;
	};

	static void UpdateParticles(F32 dt);
	static void EnterState(U32 entityId, SpriteAnimator& anim, const AnimationController& ctrl, const AnimState& state, bool triggerEvents);
	static void ApplyFrameToSprite(U32 entityId, const AnimationClip& clip, U32 frameCursor, bool logicalFacingRight);
	static void ApplyPropertyTracks(U32 entityId, SpriteAnimator& anim, const AnimationClip& clip, F32 normalizedTime);
	static void FireFrameEvents(U32 entityId, const AnimationClip& clip, StringView stateName, U32 frameCursor, bool logicalFacingRight);

	static EventCallback eventCallback;
	static Vector<ActiveParticle> activeParticles;

	friend class Nihility;

	STATIC_CLASS(AnimationSystem);
};

