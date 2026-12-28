#include "Animation.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Components/Registry.hpp"
#include "Physics/Physics.hpp"
#include "Platform/Audio.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/Particles.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Scene.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"


#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>

Hashmap<AssetId, std::shared_ptr<AnimationController>> AnimationManager::controllers{};

AnimationSystem::EventCallback AnimationSystem::eventCallback{};
Vector<AnimationSystem::ActiveParticle> AnimationSystem::activeParticles{};

namespace
{
	constexpr U32 AnimBinaryMagic = 0x4E41484Eu; // 'N','H','A','N'
	constexpr U32 AnimBinaryVersion = 4;
	constexpr F32 DegToRad = 0.0174532925f;

	String CleanAssetKey(StringView virtualPath)
	{
		StringView key = virtualPath;
		if (key.StartsWith("assets://")) { key = key.SubString(9); }
		while (!key.Empty() && (key.Front() == '/' || key.Front() == '\\'))
		{
			key = key.SubString(1);
		}
		return Path(key).Normalize().GenericString();
	}

	String FmtF(F32 v)
	{
		if (std::abs(v) < 1e-6f) { v = 0.0f; }
		char buf[64]{};
		std::snprintf(buf, sizeof(buf), "%.4g", (double)v);
		return String(buf);
	}

	bool ParseF32(StringView sv, F32& outVal)
	{
		StringView t = sv.Trim();
		if (t.Empty()) { return false; }
		String tmp(t);
		char* end = nullptr;
		F32 v = std::strtof(tmp.CStr(), &end);
		if (end == tmp.CStr()) { return false; }
		outVal = v;
		return true;
	}

	bool ParseU32(StringView sv, U32& outVal)
	{
		StringView t = sv.Trim();
		if (t.Empty()) { return false; }
		String tmp(t);
		char* end = nullptr;
		U32 v = static_cast<U32>(std::strtoul(tmp.CStr(), &end, 10));
		if (end == tmp.CStr()) { return false; }
		outVal = v;
		return true;
	}

	bool ParseI32(StringView sv, I32& outVal)
	{
		StringView t = sv.Trim();
		if (t.Empty()) { return false; }
		String tmp(t);
		char* end = nullptr;
		I32 v = static_cast<I32>(std::strtol(tmp.CStr(), &end, 10));
		if (end == tmp.CStr()) { return false; }
		outVal = v;
		return true;
	}

	bool ParseBool(StringView sv)
	{
		StringView t = sv.Trim();
		return t == "true" || t == "1" || t == "yes" || t == "True";
	}

	bool ParseFloatList(StringView sv, F32* outVals, U32 count)
	{
		U64 cursor = 0;
		for (U32 i = 0; i < count; ++i)
		{
			if (cursor > sv.Size()) { return false; }
			U64 comma = sv.Find(',', cursor);
			StringView tok = (comma == StringView::Npos) ? sv.SubString(cursor) : sv.SubString(cursor, comma - cursor);
			if (!ParseF32(tok, outVals[i])) { return false; }
			cursor = (comma == StringView::Npos) ? sv.Size() + 1 : comma + 1;
		}
		return true;
	}

	const char* ParamTypeToStr(AnimParamType t)
	{
		switch (t)
		{
		case AnimParamType::Bool:    return "bool";
		case AnimParamType::Float:   return "float";
		case AnimParamType::Int:     return "int";
		case AnimParamType::Trigger: return "trigger";
		default:                     return "bool";
		}
	}

	AnimParamType StrToParamType(StringView sv)
	{
		switch (Hash(sv.Trim()))
		{
		case "float"_Hash:   return AnimParamType::Float;
		case "int"_Hash:     return AnimParamType::Int;
		case "trigger"_Hash: return AnimParamType::Trigger;
		default:             return AnimParamType::Bool;
		}
	}

	const char* CompareOpToStr(AnimCompareOp op)
	{
		switch (op)
		{
		case AnimCompareOp::Equals:         return "==";
		case AnimCompareOp::NotEquals:      return "!=";
		case AnimCompareOp::Greater:        return ">";
		case AnimCompareOp::Less:           return "<";
		case AnimCompareOp::GreaterOrEqual: return ">=";
		case AnimCompareOp::LessOrEqual:    return "<=";
		case AnimCompareOp::TriggerSet:     return "trigger";
		default:                            return "==";
		}
	}

	AnimCompareOp StrToCompareOp(StringView sv)
	{
		switch (Hash(sv.Trim()))
		{
		case "!="_Hash:      return AnimCompareOp::NotEquals;
		case ">"_Hash:       return AnimCompareOp::Greater;
		case "<"_Hash:       return AnimCompareOp::Less;
		case ">="_Hash:      return AnimCompareOp::GreaterOrEqual;
		case "<="_Hash:      return AnimCompareOp::LessOrEqual;
		case "trigger"_Hash: return AnimCompareOp::TriggerSet;
		default:             return AnimCompareOp::Equals;
		}
	}

	const char* EventTypeToStr(AnimationEventType t)
	{
		switch (t)
		{
		case AnimationEventType::PlaySound:      return "sound";
		case AnimationEventType::SpawnParticles: return "particles";
		case AnimationEventType::SpawnPrefab:    return "prefab";
		case AnimationEventType::Custom:         return "custom";
		default:                                 return "custom";
		}
	}

	AnimationEventType StrToEventType(StringView sv)
	{
		switch (Hash(sv.Trim()))
		{
		case "sound"_Hash:     return AnimationEventType::PlaySound;
		case "particles"_Hash: return AnimationEventType::SpawnParticles;
		case "prefab"_Hash:    return AnimationEventType::SpawnPrefab;
		default:               return AnimationEventType::Custom;
		}
	}

	const char* CurveModeToStr(AnimCurveMode m)
	{
		switch (m)
		{
		case AnimCurveMode::Step:   return "step";
		case AnimCurveMode::Smooth: return "smooth";
		case AnimCurveMode::Linear:
		default:                    return "linear";
		}
	}

	AnimCurveMode StrToCurveMode(StringView sv)
	{
		switch (Hash(sv.Trim()))
		{
		case "step"_Hash:   return AnimCurveMode::Step;
		case "smooth"_Hash: return AnimCurveMode::Smooth;
		default:            return AnimCurveMode::Linear;
		}
	}

	Vector4 ReadFieldAsVec4(const void* compPtr, const FieldDesc& field)
	{
		const U8* ptr = static_cast<const U8*>(compPtr) + field.offset;
		switch (field.type)
		{
		case FieldType::Bool:   return { (*reinterpret_cast<const bool*>(ptr)) ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
		case FieldType::I32:    return { static_cast<F32>(*reinterpret_cast<const I32*>(ptr)), 0.0f, 0.0f, 0.0f };
		case FieldType::U32:    return { static_cast<F32>(*reinterpret_cast<const U32*>(ptr)), 0.0f, 0.0f, 0.0f };
		case FieldType::F32:    return { *reinterpret_cast<const F32*>(ptr), 0.0f, 0.0f, 0.0f };
		case FieldType::Vec2:
		{
			const Vector2& v = *reinterpret_cast<const Vector2*>(ptr);
			return { v.x, v.y, 0.0f, 0.0f };
		}
		case FieldType::Vec3:
		case FieldType::Color3:
		{
			const Vector3& v = *reinterpret_cast<const Vector3*>(ptr);
			return { v.x, v.y, v.z, 0.0f };
		}
		case FieldType::Vec4:
		case FieldType::Color4:
			return *reinterpret_cast<const Vector4*>(ptr);
		default:
			return Vector4(0.0f);
		}
	}

	void WriteVec4ToField(void* compPtr, const FieldDesc& field, const Vector4& v, const String& strVal)
	{
		U8* ptr = static_cast<U8*>(compPtr) + field.offset;
		switch (field.type)
		{
		case FieldType::Bool:
			*reinterpret_cast<bool*>(ptr) = (v.x >= 0.5f);
			break;
		case FieldType::I32:
			*reinterpret_cast<I32*>(ptr) = static_cast<I32>(std::round(v.x));
			break;
		case FieldType::U32:
			*reinterpret_cast<U32*>(ptr) = static_cast<U32>(Math::Max(0.0f, std::round(v.x)));
			break;
		case FieldType::F32:
			*reinterpret_cast<F32*>(ptr) = v.x;
			break;
		case FieldType::Vec2:
			*reinterpret_cast<Vector2*>(ptr) = { v.x, v.y };
			break;
		case FieldType::Vec3:
		case FieldType::Color3:
			*reinterpret_cast<Vector3*>(ptr) = { v.x, v.y, v.z };
			break;
		case FieldType::Vec4:
		case FieldType::Color4:
			*reinterpret_cast<Vector4*>(ptr) = v;
			break;
		case FieldType::String:
			if (!strVal.Empty()) { *reinterpret_cast<String*>(ptr) = strVal; }
			break;
		case FieldType::AssetTexture:
		case FieldType::AssetAudio:
		case FieldType::AssetPrefab:
		case FieldType::AssetAnimation:
			if (!strVal.Empty()) { *reinterpret_cast<AssetId*>(ptr) = HashAssetKey(strVal.View()); }
			break;
		default:
			break;
		}
	}

	F32 ComputeEntityNoiseSeed(U32 entityId, Vector2 pos)
	{
		const I32 qx = static_cast<I32>(Math::Round(pos.x * 13.0f));
		const I32 qy = static_cast<I32>(Math::Round(pos.y * 17.0f));
		const U64 h = Hashing::Spatial3D(static_cast<I32>(entityId), qx, qy);
		return static_cast<F32>(h & 0x000FFFFFULL) * 0.0137f;
	}

	Vector4 EvaluateTrackNoise(const AnimationPropertyTrack& track, FieldType fieldType, F32 elapsedTime, F32 entitySeed, U32 trackIndex)
	{
		if (track.noiseAmplitude <= 1e-6f) { return Vector4(0.0f); }
		const F32 t = elapsedTime * Math::Max(0.01f, track.noiseFrequency) + entitySeed + static_cast<F32>(trackIndex) * 37.13f;
		const F32 amp = track.noiseAmplitude;

		switch (fieldType)
		{
		case FieldType::Vec2:
			return {
				AnimationPropertyTrack::SampleNoise1D(t) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
				0.0f, 0.0f
			};
		case FieldType::Vec3:
			return {
				AnimationPropertyTrack::SampleNoise1D(t) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 53.41f) * amp,
				0.0f
			};
		case FieldType::Vec4:
			return {
				AnimationPropertyTrack::SampleNoise1D(t) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 53.41f) * amp,
				AnimationPropertyTrack::SampleNoise1D(t + 91.17f) * amp
			};
		case FieldType::Color3:
		case FieldType::Color4:
		{
			const F32 n = AnimationPropertyTrack::SampleNoise1D(t) * amp;
			return { n, n, n, 0.0f };
		}
		default:
			return { AnimationPropertyTrack::SampleNoise1D(t) * amp, 0.0f, 0.0f, 0.0f };
		}
	}
}

F32 AnimationPropertyTrack::SampleNoise1D(F32 x)
{
	return Math::Clamp(Noise::FBM(x, 2u, 2.13f, 0.40f), -1.0f, 1.0f);
}

void AnimationPropertyTrack::SortKeyframes()
{
	if (keyframes.Size() <= 1) { return; }
	std::sort(keyframes.begin(), keyframes.end(), [](const AnimationPropertyKeyframe& a, const AnimationPropertyKeyframe& b) {
		return a.time < b.time;
	});
}

Vector4 AnimationPropertyTrack::Evaluate(F32 normalizedTime, bool loop, String* outString) const
{
	if (keyframes.Empty())
	{
		if (outString) { outString->Clear(); }
		return Vector4(0.0f);
	}
	if (keyframes.Size() == 1)
	{
		if (outString) { *outString = keyframes[0].stringValue; }
		return keyframes[0].value;
	}

	const F32 t = Math::Clamp(normalizedTime, 0.0f, 1.0f);

	auto Interp = [&](const AnimationPropertyKeyframe& a, const AnimationPropertyKeyframe& b, F32 alpha) -> Vector4
	{
		if (outString) { *outString = a.stringValue; }
		if (curveMode == AnimCurveMode::Step) { return a.value; }
		F32 u = Math::Clamp(alpha, 0.0f, 1.0f);
		if (curveMode == AnimCurveMode::Smooth) { u = u * u * (3.0f - 2.0f * u); }
		return Math::Mix(a.value, b.value, u);
	};

	const AnimationPropertyKeyframe& first = keyframes.Front();
	const AnimationPropertyKeyframe& last = keyframes.Back();

	if (t < first.time)
	{
		if (loop && last.time < 0.9999f)
		{
			const F32 span = (1.0f - last.time) + first.time;
			const F32 alpha = (span > 1e-5f) ? ((1.0f - last.time + t) / span) : 0.0f;
			return Interp(last, first, alpha);
		}
		if (outString) { *outString = first.stringValue; }
		return first.value;
	}

	if (t >= last.time)
	{
		if (loop && last.time < 0.9999f)
		{
			const F32 span = (1.0f - last.time) + first.time;
			const F32 alpha = (span > 1e-5f) ? ((t - last.time) / span) : 0.0f;
			return Interp(last, first, alpha);
		}
		if (outString) { *outString = last.stringValue; }
		return last.value;
	}

	for (U64 i = 0; i + 1 < keyframes.Size(); ++i)
	{
		const AnimationPropertyKeyframe& k0 = keyframes[i];
		const AnimationPropertyKeyframe& k1 = keyframes[i + 1];
		if (t >= k0.time && t <= k1.time)
		{
			const F32 span = k1.time - k0.time;
			const F32 alpha = (span > 1e-5f) ? ((t - k0.time) / span) : 0.0f;
			return Interp(k0, k1, alpha);
		}
	}

	if (outString) { *outString = last.stringValue; }
	return last.value;
}

void AnimationClip::RecomputeGridFromTexture()
{
	if (textureId == InvalidAssetId && !textureKey.Empty())
	{
		textureId = HashAssetKey(textureKey.View());
	}
	if (textureId == InvalidAssetId)
	{
		columns = Math::Max(1u, columns);
		rows = Math::Max(1u, rows);
		return;
	}

	std::shared_ptr<Texture> tex = Resources::Load<Texture>(textureId);
	if (!tex || tex->Width() == 0 || tex->Height() == 0) { return; }

	const U32 fw = Math::Max(1u, frameWidth);
	const U32 fh = Math::Max(1u, frameHeight);
	const U32 availW = (tex->Width() > margin * 2u) ? (tex->Width() - margin * 2u) : tex->Width();
	const U32 availH = (tex->Height() > margin * 2u) ? (tex->Height() - margin * 2u) : tex->Height();

	columns = Math::Max(1u, (availW + spacing) / (fw + spacing));
	rows = Math::Max(1u, (availH + spacing) / (fh + spacing));
}

void AnimationClip::GetCellUV(U16 tileIndex, Vector2& outUvMin, Vector2& outUvMax) const
{
	const U32 cols = Math::Max(1u, columns);
	const U32 rws = Math::Max(1u, rows);
	const U32 col = tileIndex % cols;
	const U32 row = Math::Min(tileIndex / cols, rws - 1u);

	std::shared_ptr<Texture> tex = (textureId != InvalidAssetId) ? Resources::Get<Texture>(textureId) : nullptr;
	if (tex && tex->Width() > 0 && tex->Height() > 0)
	{
		const F32 tw = static_cast<F32>(tex->Width());
		const F32 th = static_cast<F32>(tex->Height());
		const F32 px0 = static_cast<F32>(margin + col * (frameWidth + spacing));
		const F32 py0 = static_cast<F32>(margin + row * (frameHeight + spacing));
		const F32 px1 = px0 + static_cast<F32>(frameWidth);
		const F32 py1 = py0 + static_cast<F32>(frameHeight);
		const F32 epsX = 0.05f / tw;
		const F32 epsY = 0.05f / th;
		outUvMin = { Math::Clamp(px0 / tw + epsX, 0.0f, 1.0f), Math::Clamp(py0 / th + epsY, 0.0f, 1.0f) };
		outUvMax = { Math::Clamp(px1 / tw - epsX, 0.0f, 1.0f), Math::Clamp(py1 / th - epsY, 0.0f, 1.0f) };
	}
	else
	{
		outUvMin = { static_cast<F32>(col) / static_cast<F32>(cols), static_cast<F32>(row) / static_cast<F32>(rws) };
		outUvMax = { static_cast<F32>(col + 1u) / static_cast<F32>(cols), static_cast<F32>(row + 1u) / static_cast<F32>(rws) };
	}
}

F32 AnimationClip::FrameDuration(U32 frameIdx) const
{
	const F32 base = 1.0f / Math::Max(0.1f, fps);
	if (frameIdx < frames.Size())
	{
		return base * Math::Max(0.05f, frames[frameIdx].durationScale);
	}
	return base;
}

F32 AnimationClip::FrameStartNormalized(U32 frameIdx) const
{
	if (frames.Empty() || frameIdx == 0) { return 0.0f; }
	const F32 total = TotalDuration();
	F32 acc = 0.0f;
	const U32 limit = Math::Min(frameIdx, static_cast<U32>(frames.Size()));
	for (U32 i = 0; i < limit; ++i)
	{
		acc += FrameDuration(i);
	}
	return Math::Clamp(acc / total, 0.0f, 1.0f);
}

F32 AnimationClip::TotalDuration() const
{
	if (frames.Empty()) { return 1.0f / Math::Max(0.1f, fps); }
	F32 total = 0.0f;
	for (U32 i = 0; i < static_cast<U32>(frames.Size()); ++i)
	{
		total += FrameDuration(i);
	}
	return Math::Max(0.001f, total);
}

AnimationClip* AnimationController::FindClip(StringView clipName)
{
	for (AnimationClip& c : clips) { if (c.name == clipName) { return &c; } }
	return nullptr;
}

const AnimationClip* AnimationController::FindClip(StringView clipName) const
{
	for (const AnimationClip& c : clips) { if (c.name == clipName) { return &c; } }
	return nullptr;
}

AnimState* AnimationController::FindState(StringView stateName)
{
	for (AnimState& s : states) { if (s.name == stateName) { return &s; } }
	return nullptr;
}

const AnimState* AnimationController::FindState(StringView stateName) const
{
	for (const AnimState& s : states) { if (s.name == stateName) { return &s; } }
	return nullptr;
}

AnimParameterDef* AnimationController::FindParameter(StringView paramName)
{
	for (AnimParameterDef& p : parameters) { if (p.name == paramName) { return &p; } }
	return nullptr;
}

const AnimParameterDef* AnimationController::FindParameter(StringView paramName) const
{
	for (const AnimParameterDef& p : parameters) { if (p.name == paramName) { return &p; } }
	return nullptr;
}

void AnimationController::ResolveAssetIds()
{
	for (AnimationClip& clip : clips)
	{
		if (!clip.textureKey.Empty())
		{
			clip.textureId = HashAssetKey(clip.textureKey.View());
			if (AssetRegistry::Exists(clip.textureId))
			{
				Resources::Load<Texture>(clip.textureId);
			}
		}
		if (!clip.normalTextureKey.Empty())
		{
			clip.normalTextureId = HashAssetKey(clip.normalTextureKey.View());
			if (AssetRegistry::Exists(clip.normalTextureId))
			{
				Resources::Load<Texture>(clip.normalTextureId);
			}
		}
		for (AnimationEventDef& ev : clip.events)
		{
			if (!ev.assetKey.Empty())
			{
				ev.assetId = HashAssetKey(ev.assetKey.View());
				if (ev.type == AnimationEventType::PlaySound && AssetRegistry::Exists(ev.assetId))
				{
					Resources::Load<AudioClip>(ev.assetId);
				}
			}
		}
	}
}

void SpriteAnimator::SetBool(StringView name, bool value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Bool;
	p.boolVal = value;
}

void SpriteAnimator::SetFloat(StringView name, F32 value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Float;
	p.floatVal = value;
}

void SpriteAnimator::SetInt(StringView name, I32 value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Int;
	p.intVal = value;
}

void SpriteAnimator::SetTrigger(StringView name)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Trigger;
	p.boolVal = true;
}

void SpriteAnimator::ResetTrigger(StringView name)
{
	if (AnimParamValue* p = params.Get(String(name)))
	{
		p->boolVal = false;
	}
}

bool SpriteAnimator::GetBool(StringView name, bool fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->boolVal; }
	return fallback;
}

F32 SpriteAnimator::GetFloat(StringView name, F32 fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->floatVal; }
	return fallback;
}

I32 SpriteAnimator::GetInt(StringView name, I32 fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->intVal; }
	return fallback;
}

void SpriteAnimator::PlayState(StringView stateName, bool forceRestart)
{
	if (!forceRestart && currentState == stateName) { return; }
	currentState = String(stateName);
	currentFrameCursor = 0;
	frameTimer = 0.0f;
	elapsedStateTime = 0.0f;
	clipFinished = false;
	initialized = true;
}

void SpriteAnimator::ResetRuntime()
{
	currentState.Clear();
	currentFrameCursor = 0;
	frameTimer = 0.0f;
	elapsedStateTime = 0.0f;
	noiseSeed = 0.0f;
	clipFinished = false;
	initialized = false;
	facingRight = defaultFacingRight;
	boundControllerId = InvalidAssetId;
	params.Clear();
	propertyBaseValues.Clear();
}

void SpriteAnimator::Serialize(DataWriter& writer) const
{
	writer.Write(controllerId);
	writer.Write(initialState);
	writer.Write(playbackSpeed);
	writer.Write(playing);
	writer.Write(autoDriveFromPhysics);
	writer.Write(defaultFacingRight);
	writer.Write(randomizeStartTime);
}

void SpriteAnimator::Deserialize(DataReader& reader)
{
	reader.Read(controllerId);
	reader.Read(initialState);
	reader.Read(playbackSpeed);
	reader.Read(playing);
	reader.Read(autoDriveFromPhysics);
	defaultFacingRight = true;
	randomizeStartTime = false;
	if (reader.Position() + sizeof(bool) <= static_cast<U64>(reader.Size()))
	{
		reader.Read(defaultFacingRight);
	}
	if (reader.Position() + sizeof(bool) <= static_cast<U64>(reader.Size()))
	{
		reader.Read(randomizeStartTime);
	}
	ResetRuntime();
}

bool AnimationManager::IsBinaryFormat(const void* data, U64 size)
{
	if (!data || size < sizeof(U32)) { return false; }
	U32 magic = 0;
	std::memcpy(&magic, data, sizeof(U32));
	return magic == AnimBinaryMagic;
}

String AnimationManager::SerializeToText(const AnimationController& ctrl)
{
	String out;
	out.Reserve(2048);

	out.Append(
		"[Animator]\n"
		"version = ", ctrl.formatVersion, "\n"
		"name = ", ctrl.name, "\n"
		"entry_state = ", ctrl.entryState, "\n"
	);

	for (const AnimParameterDef& p : ctrl.parameters)
	{
		out.Append("\n[Param:", p.name, "]\n");
		out.Append("type = ", ParamTypeToStr(p.type), "\n");
		if (p.type == AnimParamType::Float) { out.Append("default = ", FmtF(p.defaultFloat), "\n"); }
		else if (p.type == AnimParamType::Int) { out.Append("default = ", p.defaultInt, "\n"); }
		else { out.Append("default = ", p.defaultBool ? "true" : "false", "\n"); }
	}

	for (const AnimationClip& clip : ctrl.clips)
	{
		out.Append("\n[Clip:", clip.name, "]\n");
		out.Append("texture = ", clip.textureKey, "\n");
		if (!clip.normalTextureKey.Empty())
		{
			out.Append("normal_texture = ", clip.normalTextureKey, "\n");
		}
		out.Append("frame_width = ", clip.frameWidth, "\n");
		out.Append("frame_height = ", clip.frameHeight, "\n");
		out.Append("columns = ", clip.columns, "\n");
		out.Append("rows = ", clip.rows, "\n");
		out.Append("margin = ", clip.margin, "\n");
		out.Append("spacing = ", clip.spacing, "\n");
		out.Append("fps = ", FmtF(clip.fps), "\n");
		out.Append("loop = ", clip.loop ? "true" : "false", "\n");
		out.Append("facing_right = ", clip.facingRight ? "true" : "false", "\n");

		String framesStr;
		for (U32 i = 0; i < static_cast<U32>(clip.frames.Size()); ++i)
		{
			if (i > 0) { framesStr.Append(", "); }
			framesStr.Append(clip.frames[i].tileIndex);
			if (std::abs(clip.frames[i].durationScale - 1.0f) > 1e-3f)
			{
				framesStr.Append(":", FmtF(clip.frames[i].durationScale));
			}
		}
		out.Append("frames = ", framesStr, "\n");

		for (const AnimationEventDef& ev : clip.events)
		{
			out.Append("\n[Event:", clip.name, "]\n");
			out.Append("frame = ", ev.frameIndex, "\n");
			out.Append("type = ", EventTypeToStr(ev.type), "\n");
			if (!ev.name.Empty()) { out.Append("name = ", ev.name, "\n"); }
			if (!ev.assetKey.Empty()) { out.Append("asset = ", ev.assetKey, "\n"); }
			if (ev.type == AnimationEventType::PlaySound)
			{
				out.Append("volume = ", FmtF(ev.volume), "\n");
				out.Append("pitch = ", FmtF(ev.pitch), "\n");
				out.Append("spatial = ", ev.spatial ? "true" : "false", "\n");
			}
			else if (ev.type == AnimationEventType::SpawnPrefab)
			{
				out.Append("offset = ", FmtF(ev.offset.x), ", ", FmtF(ev.offset.y), "\n");
			}
			else if (ev.type == AnimationEventType::SpawnParticles)
			{
				const ParticleBurstDesc& pb = ev.particles;
				out.Append("p_count = ", pb.count, "\n");
				out.Append("p_lifetime = ", FmtF(pb.lifetime), "\n");
				out.Append("p_speed = ", FmtF(pb.speed), "\n");
				out.Append("p_spread = ", FmtF(pb.spreadDeg), "\n");
				out.Append("p_dir = ", FmtF(pb.directionDeg), "\n");
				out.Append("p_size = ", FmtF(pb.size), ", ", FmtF(pb.endSize), "\n");
				out.Append("p_gravity = ", FmtF(pb.gravity), "\n");
				out.Append("p_offset = ", FmtF(pb.offset.x), ", ", FmtF(pb.offset.y), "\n");
				out.Append("p_color_start = ", FmtF(pb.startColor.x), ", ", FmtF(pb.startColor.y), ", ", FmtF(pb.startColor.z), ", ", FmtF(pb.startColor.w), "\n");
				out.Append("p_color_end = ", FmtF(pb.endColor.x), ", ", FmtF(pb.endColor.y), ", ", FmtF(pb.endColor.z), ", ", FmtF(pb.endColor.w), "\n");
				out.Append("p_zindex = ", pb.zIndex, "\n");
			}
			else if (ev.type == AnimationEventType::Custom)
			{
				if (!ev.stringParam.Empty()) { out.Append("string_param = ", ev.stringParam, "\n"); }
				out.Append("float_param = ", FmtF(ev.floatParam), "\n");
			}
		}

		for (const AnimationPropertyTrack& tr : clip.propertyTracks)
		{
			out.Append("\n[Track:", clip.name, "]\n");
			out.Append("component = ", tr.componentName, "\n");
			out.Append("field = ", tr.fieldName, "\n");
			out.Append("curve = ", CurveModeToStr(tr.curveMode), "\n");
			out.Append("relative = ", tr.relative ? "true" : "false", "\n");
			if (tr.noiseAmplitude > 1e-6f)
			{
				out.Append("noise_amp = ", FmtF(tr.noiseAmplitude), "\n");
				out.Append("noise_freq = ", FmtF(tr.noiseFrequency), "\n");
			}
			for (const AnimationPropertyKeyframe& kf : tr.keyframes)
			{
				out.Append("key = ", FmtF(kf.time), " | ",
					FmtF(kf.value.x), ", ", FmtF(kf.value.y), ", ", FmtF(kf.value.z), ", ", FmtF(kf.value.w));
				if (!kf.stringValue.Empty())
				{
					out.Append(" | ", kf.stringValue);
				}
				out.Append("\n");
			}
		}
	}

	for (const AnimState& st : ctrl.states)
	{
		out.Append("\n[State:", st.name, "]\n");
		out.Append("clip = ", st.clipName, "\n");
		out.Append("speed = ", FmtF(st.speed), "\n");
	}

	for (U32 ti = 0; ti < static_cast<U32>(ctrl.transitions.Size()); ++ti)
	{
		const AnimTransition& tr = ctrl.transitions[ti];
		out.Append("\n[Transition:", ti, "]\n");
		out.Append("from = ", tr.fromState, "\n");
		out.Append("to = ", tr.toState, "\n");
		out.Append("has_exit_time = ", tr.hasExitTime ? "true" : "false", "\n");
		out.Append("exit_time = ", FmtF(tr.exitTime), "\n");
		out.Append("priority = ", tr.priority, "\n");

		for (const AnimCondition& cond : tr.conditions)
		{
			const AnimParameterDef* pDef = ctrl.FindParameter(cond.paramName);
			String valStr;
			if (pDef && pDef->type == AnimParamType::Float) { valStr = FmtF(cond.floatValue); }
			else if (pDef && pDef->type == AnimParamType::Int) { valStr = String(FORMAT, cond.intValue); }
			else { valStr = cond.boolValue ? "true" : "false"; }

			out.Append("cond = ", cond.paramName, " | ", CompareOpToStr(cond.op), " | ", valStr, "\n");
		}
	}

	return out;
}

bool AnimationManager::DeserializeFromText(StringView text, AnimationController& outController)
{
	AnimationController ctrl{};

	enum class SectionKind : U8 { None, Animator, Param, Clip, Event, Track, State, Transition };
	SectionKind kind = SectionKind::None;
	AnimParameterDef* curParam = nullptr;
	AnimationClip* curClip = nullptr;
	AnimationEventDef* curEvent = nullptr;
	AnimationPropertyTrack* curTrack = nullptr;
	AnimState* curState = nullptr;
	AnimTransition* curTrans = nullptr;

	U64 cursor = 0;
	while (cursor <= text.Size())
	{
		const U64 nl = text.Find('\n', cursor);
		const StringView raw = (nl == StringView::Npos) ? text.SubString(cursor) : text.SubString(cursor, nl - cursor);
		cursor = (nl == StringView::Npos) ? text.Size() + 1 : nl + 1;

		const StringView line = raw.Trim();
		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.Front() == '[' && line.Back() == ']')
		{
			StringView hdr = line.SubString(1, line.Size() - 2).Trim();
			kind = SectionKind::None;
			curParam = nullptr;
			curClip = nullptr;
			curEvent = nullptr;
			curTrack = nullptr;
			curState = nullptr;
			curTrans = nullptr;

			const U64 colon = hdr.Find(':');
			const StringView prefix = (colon == StringView::Npos) ? hdr : hdr.SubString(0, colon);
			const StringView arg = (colon == StringView::Npos) ? StringView{} : hdr.SubString(colon + 1).Trim();

			switch (Hash(prefix))
			{
			case "Animator"_Hash:
				if (colon == StringView::Npos) { kind = SectionKind::Animator; }
				break;
			case "Param"_Hash:
				if (colon != StringView::Npos)
				{
					AnimParameterDef p{};
					p.name = String(arg);
					ctrl.parameters.Push(Move(p));
					curParam = &ctrl.parameters.Back();
					kind = SectionKind::Param;
				}
				break;
			case "Clip"_Hash:
				if (colon != StringView::Npos)
				{
					AnimationClip c{};
					c.name = String(arg);
					ctrl.clips.Push(Move(c));
					curClip = &ctrl.clips.Back();
					kind = SectionKind::Clip;
				}
				break;
			case "Event"_Hash:
				if (colon != StringView::Npos)
				{
					AnimationClip* targetClip = ctrl.FindClip(arg);
					if (targetClip)
					{
						targetClip->events.Push(AnimationEventDef{});
						curEvent = &targetClip->events.Back();
						kind = SectionKind::Event;
					}
				}
				break;
			case "Track"_Hash:
				if (colon != StringView::Npos)
				{
					AnimationClip* targetClip = ctrl.FindClip(arg);
					if (targetClip)
					{
						targetClip->propertyTracks.Push(AnimationPropertyTrack{});
						curTrack = &targetClip->propertyTracks.Back();
						kind = SectionKind::Track;
					}
				}
				break;
			case "State"_Hash:
				if (colon != StringView::Npos)
				{
					AnimState s{};
					s.name = String(arg);
					s.clipName = s.name;
					ctrl.states.Push(Move(s));
					curState = &ctrl.states.Back();
					kind = SectionKind::State;
				}
				break;
			case "Transition"_Hash:
				if (colon != StringView::Npos)
				{
					ctrl.transitions.Push(AnimTransition{});
					curTrans = &ctrl.transitions.Back();
					kind = SectionKind::Transition;
				}
				break;
			default:
				break;
			}
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == StringView::Npos) { continue; }
		const StringView key = line.SubString(0, eq).Trim();
		const StringView val = line.SubString(eq + 1).Trim();

		switch (kind)
		{
		case SectionKind::Animator:
			switch (Hash(key))
			{
			case "version"_Hash:     { ParseU32(val, ctrl.formatVersion); } break;
			case "name"_Hash:        { ctrl.name = String(val); } break;
			case "entry_state"_Hash: { ctrl.entryState = String(val); } break;
			default: break;
			}
			break;

		case SectionKind::Param:
			if (!curParam) { break; }
			switch (Hash(key))
			{
			case "type"_Hash: { curParam->type = StrToParamType(val); } break;
			case "default"_Hash:
			{
				curParam->defaultBool = ParseBool(val);
				ParseF32(val, curParam->defaultFloat);
				ParseI32(val, curParam->defaultInt);
			} break;
			default: break;
			}
			break;

		case SectionKind::Clip:
			if (!curClip) { break; }
			switch (Hash(key))
			{
			case "texture"_Hash:        { curClip->textureKey = String(val); } break;
			case "normal_texture"_Hash: { curClip->normalTextureKey = String(val); } break;
			case "frame_width"_Hash:    { ParseU32(val, curClip->frameWidth); } break;
			case "frame_height"_Hash:   { ParseU32(val, curClip->frameHeight); } break;
			case "columns"_Hash:        { ParseU32(val, curClip->columns); } break;
			case "rows"_Hash:           { ParseU32(val, curClip->rows); } break;
			case "margin"_Hash:         { ParseU32(val, curClip->margin); } break;
			case "spacing"_Hash:        { ParseU32(val, curClip->spacing); } break;
			case "fps"_Hash:            { ParseF32(val, curClip->fps); } break;
			case "loop"_Hash:           { curClip->loop = ParseBool(val); } break;
			case "facing_right"_Hash:   { curClip->facingRight = ParseBool(val); } break;
			case "frames"_Hash:
			{
				curClip->frames.Clear();
				U64 fc = 0;
				while (fc < val.Size())
				{
					U64 comma = val.Find(',', fc);
					StringView tok = (comma == StringView::Npos) ? val.SubString(fc) : val.SubString(fc, comma - fc);
					fc = (comma == StringView::Npos) ? val.Size() : comma + 1;
					tok = tok.Trim();
					if (tok.Empty()) { continue; }

					AnimationFrame af{};
					U64 colon = tok.Find(':');
					U32 idx = 0;
					if (colon == StringView::Npos)
					{
						if (ParseU32(tok, idx))
						{
							af.tileIndex = static_cast<U16>(idx);
							curClip->frames.Push(af);
						}
					}
					else
					{
						if (ParseU32(tok.SubString(0, colon), idx))
						{
							af.tileIndex = static_cast<U16>(idx);
							ParseF32(tok.SubString(colon + 1), af.durationScale);
							curClip->frames.Push(af);
						}
					}
				}
			} break;
			default: break;
			}
			break;

		case SectionKind::Event:
			if (!curEvent) { break; }
			switch (Hash(key))
			{
			case "frame"_Hash:        { ParseU32(val, curEvent->frameIndex); } break;
			case "type"_Hash:         { curEvent->type = StrToEventType(val); } break;
			case "name"_Hash:         { curEvent->name = String(val); } break;
			case "asset"_Hash:        { curEvent->assetKey = String(val); } break;
			case "volume"_Hash:       { ParseF32(val, curEvent->volume); } break;
			case "pitch"_Hash:        { ParseF32(val, curEvent->pitch); } break;
			case "spatial"_Hash:      { curEvent->spatial = ParseBool(val); } break;
			case "offset"_Hash:
			{
				F32 v[2]{};
				if (ParseFloatList(val, v, 2)) { curEvent->offset = { v[0], v[1] }; }
			} break;
			case "string_param"_Hash: { curEvent->stringParam = String(val); } break;
			case "float_param"_Hash:  { ParseF32(val, curEvent->floatParam); } break;
			case "p_count"_Hash:      { ParseU32(val, curEvent->particles.count); } break;
			case "p_lifetime"_Hash:   { ParseF32(val, curEvent->particles.lifetime); } break;
			case "p_speed"_Hash:      { ParseF32(val, curEvent->particles.speed); } break;
			case "p_spread"_Hash:     { ParseF32(val, curEvent->particles.spreadDeg); } break;
			case "p_dir"_Hash:        { ParseF32(val, curEvent->particles.directionDeg); } break;
			case "p_size"_Hash:
			{
				F32 v[2]{};
				if (ParseFloatList(val, v, 2)) { curEvent->particles.size = v[0]; curEvent->particles.endSize = v[1]; }
			} break;
			case "p_gravity"_Hash:    { ParseF32(val, curEvent->particles.gravity); } break;
			case "p_offset"_Hash:
			{
				F32 v[2]{};
				if (ParseFloatList(val, v, 2)) { curEvent->particles.offset = { v[0], v[1] }; }
			} break;
			case "p_color_start"_Hash:
			{
				F32 v[4]{};
				if (ParseFloatList(val, v, 4)) { curEvent->particles.startColor = { v[0], v[1], v[2], v[3] }; }
			} break;
			case "p_color_end"_Hash:
			{
				F32 v[4]{};
				if (ParseFloatList(val, v, 4)) { curEvent->particles.endColor = { v[0], v[1], v[2], v[3] }; }
			} break;
			case "p_zindex"_Hash:     { ParseU32(val, curEvent->particles.zIndex); } break;
			default: break;
			}
			break;

		case SectionKind::Track:
			if (!curTrack) { break; }
			switch (Hash(key))
			{
			case "component"_Hash:  { curTrack->componentName = String(val); } break;
			case "field"_Hash:      { curTrack->fieldName = String(val); } break;
			case "curve"_Hash:      { curTrack->curveMode = StrToCurveMode(val); } break;
			case "relative"_Hash:   { curTrack->relative = ParseBool(val); } break;
			case "noise_amp"_Hash:  { ParseF32(val, curTrack->noiseAmplitude); } break;
			case "noise_freq"_Hash: { ParseF32(val, curTrack->noiseFrequency); } break;
			case "key"_Hash:
			{
				U64 p1 = val.Find('|');
				if (p1 != StringView::Npos)
				{
					AnimationPropertyKeyframe kf{};
					if (ParseF32(val.SubString(0, p1), kf.time))
					{
						kf.time = Math::Clamp(kf.time, 0.0f, 1.0f);
						StringView rest = val.SubString(p1 + 1);
						U64 p2 = rest.Find('|');
						StringView numPart = (p2 == StringView::Npos) ? rest.Trim() : rest.SubString(0, p2).Trim();
						if (p2 != StringView::Npos)
						{
							kf.stringValue = String(rest.SubString(p2 + 1).Trim());
						}

						F32 vals[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
						U64 cPos = 0;
						for (U32 ci = 0; ci < 4 && cPos <= numPart.Size(); ++ci)
						{
							U64 comma = numPart.Find(',', cPos);
							StringView tok = (comma == StringView::Npos)
								? numPart.SubString(cPos)
								: numPart.SubString(cPos, comma - cPos);
							ParseF32(tok, vals[ci]);
							cPos = (comma == StringView::Npos) ? numPart.Size() + 1 : comma + 1;
						}
						kf.value = { vals[0], vals[1], vals[2], vals[3] };
						curTrack->keyframes.Push(Move(kf));
					}
				}
			} break;
			default: break;
			}
			break;

		case SectionKind::State:
			if (!curState) { break; }
			switch (Hash(key))
			{
			case "clip"_Hash:  { curState->clipName = String(val); } break;
			case "speed"_Hash: { ParseF32(val, curState->speed); } break;
			default: break;
			}
			break;

		case SectionKind::Transition:
			if (!curTrans) { break; }
			switch (Hash(key))
			{
			case "from"_Hash:          { curTrans->fromState = String(val); } break;
			case "to"_Hash:            { curTrans->toState = String(val); } break;
			case "has_exit_time"_Hash: { curTrans->hasExitTime = ParseBool(val); } break;
			case "exit_time"_Hash:     { ParseF32(val, curTrans->exitTime); } break;
			case "priority"_Hash:      { ParseI32(val, curTrans->priority); } break;
			case "cond"_Hash:
			{
				U64 p1 = val.Find('|');
				if (p1 != StringView::Npos)
				{
					U64 p2 = val.Find('|', p1 + 1);
					if (p2 != StringView::Npos)
					{
						AnimCondition c{};
						c.paramName = String(val.SubString(0, p1).Trim());
						c.op = StrToCompareOp(val.SubString(p1 + 1, p2 - p1 - 1));
						StringView vStr = val.SubString(p2 + 1).Trim();
						c.boolValue = ParseBool(vStr);
						ParseF32(vStr, c.floatValue);
						ParseI32(vStr, c.intValue);
						curTrans->conditions.Push(Move(c));
					}
				}
			} break;
			default: break;
			}
			break;

		default:
			break;
		}
	}

	for (AnimationClip& clip : ctrl.clips)
	{
		for (AnimationPropertyTrack& tr : clip.propertyTracks)
		{
			tr.SortKeyframes();
		}
	}

	ctrl.ResolveAssetIds();
	outController = Move(ctrl);
	return true;
}

bool AnimationManager::SerializeToBinary(const AnimationController& ctrl, DataWriter& w)
{
	w.Write(AnimBinaryMagic);
	w.Write(AnimBinaryVersion);
	w.Write(ctrl.name);
	w.Write(ctrl.entryState);

	w.Write(static_cast<U32>(ctrl.parameters.Size()));
	for (const AnimParameterDef& p : ctrl.parameters)
	{
		w.Write(p.name);
		w.Write(static_cast<U8>(p.type));
		w.Write(p.defaultBool);
		w.Write(p.defaultFloat);
		w.Write(p.defaultInt);
	}

	w.Write(static_cast<U32>(ctrl.clips.Size()));
	for (const AnimationClip& c : ctrl.clips)
	{
		w.Write(c.name);
		w.Write(c.textureKey);
		w.Write(c.textureId != InvalidAssetId ? c.textureId : (c.textureKey.Empty() ? InvalidAssetId : HashAssetKey(c.textureKey.View())));
		w.Write(c.normalTextureKey);
		w.Write(c.normalTextureId != InvalidAssetId ? c.normalTextureId : (c.normalTextureKey.Empty() ? InvalidAssetId : HashAssetKey(c.normalTextureKey.View())));
		w.Write(c.frameWidth);
		w.Write(c.frameHeight);
		w.Write(c.columns);
		w.Write(c.rows);
		w.Write(c.margin);
		w.Write(c.spacing);
		w.Write(c.fps);
		w.Write(c.loop);
		w.Write(c.facingRight);

		w.Write(static_cast<U32>(c.frames.Size()));
		for (const AnimationFrame& f : c.frames)
		{
			w.Write(f.tileIndex);
			w.Write(f.durationScale);
		}

		w.Write(static_cast<U32>(c.events.Size()));
		for (const AnimationEventDef& ev : c.events)
		{
			w.Write(ev.frameIndex);
			w.Write(static_cast<U8>(ev.type));
			w.Write(ev.name);
			w.Write(ev.assetKey);
			w.Write(ev.assetId != InvalidAssetId ? ev.assetId : (ev.assetKey.Empty() ? InvalidAssetId : HashAssetKey(ev.assetKey.View())));
			w.Write(ev.volume);
			w.Write(ev.pitch);
			w.Write(ev.spatial);
			w.Write(ev.offset);
			w.Write(ev.stringParam);
			w.Write(ev.floatParam);
			w.Write(ev.particles);
		}

		w.Write(static_cast<U32>(c.propertyTracks.Size()));
		for (const AnimationPropertyTrack& tr : c.propertyTracks)
		{
			w.Write(tr.componentName);
			w.Write(tr.fieldName);
			w.Write(static_cast<U8>(tr.curveMode));
			w.Write(tr.relative);
			w.Write(tr.noiseAmplitude);
			w.Write(tr.noiseFrequency);
			w.Write(static_cast<U32>(tr.keyframes.Size()));
			for (const AnimationPropertyKeyframe& kf : tr.keyframes)
			{
				w.Write(kf.time);
				w.Write(kf.value);
				w.Write(kf.stringValue);
			}
		}
	}

	w.Write(static_cast<U32>(ctrl.states.Size()));
	for (const AnimState& s : ctrl.states)
	{
		w.Write(s.name);
		w.Write(s.clipName);
		w.Write(s.speed);
	}

	w.Write(static_cast<U32>(ctrl.transitions.Size()));
	for (const AnimTransition& tr : ctrl.transitions)
	{
		w.Write(tr.fromState);
		w.Write(tr.toState);
		w.Write(tr.hasExitTime);
		w.Write(tr.exitTime);
		w.Write(tr.priority);
		w.Write(static_cast<U32>(tr.conditions.Size()));
		for (const AnimCondition& cond : tr.conditions)
		{
			w.Write(cond.paramName);
			w.Write(static_cast<U8>(cond.op));
			w.Write(cond.boolValue);
			w.Write(cond.floatValue);
			w.Write(cond.intValue);
		}
	}

	return true;
}

bool AnimationManager::DeserializeFromBinary(const void* data, U64 size, AnimationController& outController)
{
	if (!IsBinaryFormat(data, size)) { return false; }

	DataReader r(const_cast<void*>(data), size);
	U32 magic = 0;
	U32 version = 0;
	r.Read(magic);
	r.Read(version);
	if (magic != AnimBinaryMagic || version < 1 || version > AnimBinaryVersion)
	{
		Logger::Error("AnimationManager::DeserializeFromBinary: unsupported version ", version);
		return false;
	}

	AnimationController ctrl{};
	ctrl.formatVersion = version;
	r.Read(ctrl.name);
	r.Read(ctrl.entryState);

	U32 paramCount = 0;
	r.Read(paramCount);
	ctrl.parameters.Reserve(paramCount);
	for (U32 i = 0; i < paramCount; ++i)
	{
		AnimParameterDef p{};
		r.Read(p.name);
		U8 t = 0;
		r.Read(t);
		p.type = static_cast<AnimParamType>(t);
		r.Read(p.defaultBool);
		r.Read(p.defaultFloat);
		r.Read(p.defaultInt);
		ctrl.parameters.Push(Move(p));
	}

	U32 clipCount = 0;
	r.Read(clipCount);
	ctrl.clips.Reserve(clipCount);
	for (U32 i = 0; i < clipCount; ++i)
	{
		AnimationClip c{};
		r.Read(c.name);
		r.Read(c.textureKey);
		r.Read(c.textureId);
		r.Read(c.normalTextureKey);
		r.Read(c.normalTextureId);
		r.Read(c.frameWidth);
		r.Read(c.frameHeight);
		r.Read(c.columns);
		r.Read(c.rows);
		r.Read(c.margin);
		r.Read(c.spacing);
		r.Read(c.fps);
		r.Read(c.loop);
		c.facingRight = true;
		if (version >= 2)
		{
			r.Read(c.facingRight);
		}

		U32 frameCount = 0;
		r.Read(frameCount);
		c.frames.Reserve(frameCount);
		for (U32 f = 0; f < frameCount; ++f)
		{
			AnimationFrame af{};
			r.Read(af.tileIndex);
			r.Read(af.durationScale);
			c.frames.Push(af);
		}

		U32 eventCount = 0;
		r.Read(eventCount);
		c.events.Reserve(eventCount);
		for (U32 e = 0; e < eventCount; ++e)
		{
			AnimationEventDef ev{};
			r.Read(ev.frameIndex);
			U8 et = 0;
			r.Read(et);
			ev.type = static_cast<AnimationEventType>(et);
			r.Read(ev.name);
			r.Read(ev.assetKey);
			r.Read(ev.assetId);
			r.Read(ev.volume);
			r.Read(ev.pitch);
			r.Read(ev.spatial);
			r.Read(ev.offset);
			r.Read(ev.stringParam);
			r.Read(ev.floatParam);
			r.Read(ev.particles);
			c.events.Push(Move(ev));
		}

		if (version >= 3)
		{
			U32 trackCount = 0;
			r.Read(trackCount);
			c.propertyTracks.Reserve(trackCount);
			for (U32 ti = 0; ti < trackCount; ++ti)
			{
				AnimationPropertyTrack tr{};
				r.Read(tr.componentName);
				r.Read(tr.fieldName);
				U8 cm = 0;
				r.Read(cm);
				tr.curveMode = static_cast<AnimCurveMode>(cm);
				r.Read(tr.relative);
				if (version >= 4)
				{
					r.Read(tr.noiseAmplitude);
					r.Read(tr.noiseFrequency);
				}
				U32 keyCount = 0;
				r.Read(keyCount);
				tr.keyframes.Reserve(keyCount);
				for (U32 ki = 0; ki < keyCount; ++ki)
				{
					AnimationPropertyKeyframe kf{};
					r.Read(kf.time);
					r.Read(kf.value);
					r.Read(kf.stringValue);
					tr.keyframes.Push(Move(kf));
				}
				tr.SortKeyframes();
				c.propertyTracks.Push(Move(tr));
			}
		}

		ctrl.clips.Push(Move(c));
	}

	U32 stateCount = 0;
	r.Read(stateCount);
	ctrl.states.Reserve(stateCount);
	for (U32 i = 0; i < stateCount; ++i)
	{
		AnimState s{};
		r.Read(s.name);
		r.Read(s.clipName);
		r.Read(s.speed);
		ctrl.states.Push(Move(s));
	}

	U32 transCount = 0;
	r.Read(transCount);
	ctrl.transitions.Reserve(transCount);
	for (U32 i = 0; i < transCount; ++i)
	{
		AnimTransition tr{};
		r.Read(tr.fromState);
		r.Read(tr.toState);
		r.Read(tr.hasExitTime);
		r.Read(tr.exitTime);
		r.Read(tr.priority);
		U32 condCount = 0;
		r.Read(condCount);
		tr.conditions.Reserve(condCount);
		for (U32 c = 0; c < condCount; ++c)
		{
			AnimCondition cond{};
			r.Read(cond.paramName);
			U8 op = 0;
			r.Read(op);
			cond.op = static_cast<AnimCompareOp>(op);
			r.Read(cond.boolValue);
			r.Read(cond.floatValue);
			r.Read(cond.intValue);
			tr.conditions.Push(Move(cond));
		}
		ctrl.transitions.Push(Move(tr));
	}

	for (AnimationClip& clip : ctrl.clips)
	{
		for (AnimationPropertyTrack& tr : clip.propertyTracks)
		{
			tr.SortKeyframes();
		}
	}

	ctrl.ResolveAssetIds();
	outController = Move(ctrl);
	return true;
}

bool AnimationManager::CookFileToBinary(const Path& srcTextPath, const Path& dstBinaryPath)
{
	FileData src = FileIO::ReadFileSync(srcTextPath.View());
	if (!src.buffer || src.dataSize == 0)
	{
		Logger::Error("AnimationManager::CookFileToBinary: failed to read '{}'", srcTextPath);
		FileIO::FreeData(src);
		return false;
	}

	if (IsBinaryFormat(src.buffer, src.dataSize))
	{
		if (dstBinaryPath.HasParentPath()) { FileSystem::CreateDirectories(dstBinaryPath.ParentPath()); }
		bool ok = FileIO::WriteFileSync(dstBinaryPath.View(), src.buffer, src.dataSize);
		FileIO::FreeData(src);
		return ok;
	}

	AnimationController parsed{};
	bool ok = DeserializeFromText(StringView(src.buffer, src.dataSize), parsed);
	FileIO::FreeData(src);
	if (!ok)
	{
		Logger::Error("AnimationManager::CookFileToBinary: failed to parse '{}'", srcTextPath);
		return false;
	}

	DataWriter writer;
	if (!SerializeToBinary(parsed, writer)) { return false; }

	if (dstBinaryPath.HasParentPath()) { FileSystem::CreateDirectories(dstBinaryPath.ParentPath()); }
	return FileIO::WriteFileSync(dstBinaryPath.View(), writer.Data(), writer.Size());
}

std::shared_ptr<AnimationController> AnimationManager::Get(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<AnimationController>* found = controllers.Get(controllerId)) { return *found; }
	return nullptr;
}

std::shared_ptr<AnimationController> AnimationManager::Load(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<AnimationController> cached = Get(controllerId)) { return cached; }

	String virtualPath = AssetRegistry::GetVirtualPath(controllerId);
	if (virtualPath.Empty())
	{
		Logger::Error("AnimationManager::Load: AssetId 0x{:08X} not found in AssetRegistry.", controllerId);
		return nullptr;
	}
	return Load(virtualPath);
}

std::shared_ptr<AnimationController> AnimationManager::Load(StringView virtualPath)
{
	if (virtualPath.Empty()) { return nullptr; }

	String key = CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);
	if (std::shared_ptr<AnimationController> cached = Get(id)) { return cached; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		Logger::Error("AnimationManager::Load: failed to read '{}'", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	std::shared_ptr<AnimationController> ctrl = std::make_shared<AnimationController>();
	bool ok = IsBinaryFormat(data.buffer, data.dataSize)
		? DeserializeFromBinary(data.buffer, data.dataSize, *ctrl)
		: DeserializeFromText(StringView(data.buffer, data.dataSize), *ctrl);
	FileIO::FreeData(data);

	if (!ok)
	{
		Logger::Error("AnimationManager::Load: failed to parse '{}'", virtualPath);
		return nullptr;
	}

	ctrl->id = id;
	ctrl->assetKey = key;
	if (ctrl->name.Empty()) { ctrl->name = String(Path(key).StemView()); }

	controllers[id] = ctrl;
	return ctrl;
}

bool AnimationManager::Save(const AnimationController& controller, StringView virtualPath)
{
	if (virtualPath.Empty()) { return false; }

	Path resolved = FileIO::ResolvePath(virtualPath);
	if (!resolved.Empty() && resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	String text = SerializeToText(controller);
	if (!FileIO::WriteFileSync(virtualPath, text.Data(), text.Size()))
	{
		Logger::Error("AnimationManager::Save: failed to write '{}'", virtualPath);
		return false;
	}

	AssetRegistry::RegisterFile(virtualPath);

	String key = CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);
	std::shared_ptr<AnimationController> stored = std::make_shared<AnimationController>(controller);
	stored->id = id;
	stored->assetKey = Move(key);
	stored->ResolveAssetIds();
	controllers[id] = stored;

	ComponentView<SpriteAnimator> view = Registry::View<SpriteAnimator>();
	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 entId = view.GetEntity(i);
		auto [anim] = view.Get(entId);
		if (anim.controllerId == id)
		{
			anim.ResetRuntime();
		}
	}

	return true;
}

bool AnimationManager::DeleteController(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return false; }
	String virtualPath = AssetRegistry::GetVirtualPath(controllerId);
	if (!virtualPath.Empty())
	{
		Path resolved = FileIO::ResolvePath(virtualPath);
		if (!resolved.Empty() && FileSystem::Exists(resolved))
		{
			FileSystem::Remove(resolved);
		}
	}
	controllers.Remove(controllerId);
	AssetRegistry::UnregisterFile(controllerId);
	return true;
}

void AnimationManager::RegisterInMemory(std::shared_ptr<AnimationController> controller)
{
	if (!controller || controller->id == InvalidAssetId) { return; }
	controllers[controller->id] = Move(controller);
}

Vector<std::shared_ptr<AnimationController>> AnimationManager::GetAllLoaded()
{
	Vector<std::shared_ptr<AnimationController>> list;
	list.Reserve(controllers.Size());
	for (const auto& [id, ctrl] : controllers)
	{
		if (ctrl) { list.Push(ctrl); }
	}
	return list;
}

void AnimationManager::LoadAllProjectControllers()
{
	Vector<AssetEntry> entries = AssetRegistry::GetAssetsByType(AssetType::Animation);
	for (const AssetEntry& entry : entries)
	{
		Load(entry.virtualPath);
	}
}

void AnimationManager::Clear()
{
	controllers.Clear();
}

bool AnimationSystem::Initialize()
{
	Registry::ReflectComponent<SpriteAnimator>("SpriteAnimator", "Sprite Animator", "Animation")
		.Require<SpriteComponent>()
		.Field("controllerId", "Animator", &SpriteAnimator::controllerId, FieldType::AssetAnimation)
		.Field("initialState", "Initial State", &SpriteAnimator::initialState)
		.Field("playbackSpeed", "Speed", &SpriteAnimator::playbackSpeed, 0.0f, 5.0f, 0.1f)
		.Field("playing", "Playing", &SpriteAnimator::playing)
		.Field("autoDriveFromPhysics", "Auto Physics Params", &SpriteAnimator::autoDriveFromPhysics)
		.Field("defaultFacingRight", "Starts Facing Right", &SpriteAnimator::defaultFacingRight)
		.Field("randomizeStartTime", "Random Start Phase", &SpriteAnimator::randomizeStartTime);

	Registry::RegisterComponentUpdate("Animation", Update);
	return true;
}

void AnimationSystem::Shutdown()
{
	ClearEventCallback();
	ClearParticles();
}

void AnimationSystem::SetEventCallback(EventCallback callback)
{
	eventCallback = Move(callback);
}

void AnimationSystem::ClearEventCallback()
{
	eventCallback = {};
}

void AnimationSystem::ClearParticles()
{
	activeParticles.Clear();
	ParticleSystem::Clear();
}

void AnimationSystem::SpawnParticleBurst(const ParticleBurstDesc& desc, Vector2 worldPos, bool flipX)
{
	ParticleSystem::SpawnBurst(desc, worldPos, flipX);
}

void AnimationSystem::UpdateParticles(F32 dt)
{
	if (activeParticles.Empty()) { return; }

	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();
	for (U64 i = 0; i < activeParticles.Size(); )
	{
		ActiveParticle& p = activeParticles[i];
		p.age += dt;
		if (p.age >= p.lifetime)
		{
			activeParticles.RemoveSwap(i);
			continue;
		}

		p.velocity.y += p.gravity * dt;
		p.position += p.velocity * dt;

		const F32 t = Math::Clamp(p.age / p.lifetime, 0.0f, 1.0f);
		const F32 sz = Math::Mix(p.startSize, p.endSize, t);
		const Vector4 col = Math::Mix(p.startColor, p.endColor, t);

		if (sz > 0.05f && col.w > 0.01f)
		{
			Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(p.position, 0.0f));
			model = Matrix4::Scale(model, Vector3(sz, sz, 1.0f));

			SpriteData sd{};
			sd.model = model;
			sd.color = col;
			sd.shadowMaterial = { 0.0f, 0.0f, 0.0f, 0.0f };
			sd.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
			sd.textureIndex = whiteSlot;
			sd.normalTextureIndex = Renderer::InvalidBindlessIndex;
			sd.zIndex = p.zIndex;
			sd.castShadow = 0;
			Renderer::SubmitSprite(sd);
		}
		++i;
	}
}

void AnimationSystem::ExecuteEvent(
	U32 entityId,
	const AnimationEventDef& ev,
	StringView stateName,
	StringView clipName,
	Vector2 worldPos,
	bool flipX)
{
	switch (ev.type)
	{
	case AnimationEventType::PlaySound:
	{
		AssetId clipId = ev.assetId;
		if (clipId == InvalidAssetId && !ev.assetKey.Empty())
		{
			clipId = HashAssetKey(ev.assetKey.View());
		}
		if (clipId != InvalidAssetId)
		{
			if (std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(clipId))
			{
				AudioClipConfig cfg{};
				cfg.channel = Audio::SFXChannel();
				cfg.volume = ev.volume;
				cfg.pitch = Math::Max(0.1f, ev.pitch);
				cfg.loop = false;
				cfg.is3D = ev.spatial;
				PlaybackHandle handle = Audio::Play(clip, cfg);
				if (ev.spatial && handle != U32_MAX)
				{
					Audio::SetClipPosition(handle, { worldPos.x, worldPos.y, 0.0f });
				}
			}
		}
	} break;

	case AnimationEventType::SpawnParticles:
	{
		SpawnParticleBurst(ev.particles, worldPos, flipX);
	} break;

	case AnimationEventType::SpawnPrefab:
	{
		AssetId pfId = ev.assetId;
		if (pfId == InvalidAssetId && !ev.assetKey.Empty())
		{
			pfId = HashAssetKey(ev.assetKey.View());
		}
		if (pfId != InvalidAssetId)
		{
			Vector2 off = ev.offset;
			if (flipX) { off.x = -off.x; }
			PrefabManager::Instantiate(pfId, worldPos + off, 0.0f, false);
		}
	} break;

	case AnimationEventType::Custom:
	default:
		break;
	}

	const bool hasAnimBusSubs = Events::HasSubscribers<AnimationEventInvocation>();
	if (eventCallback || hasAnimBusSubs)
	{
		AnimationEventInvocation inv{};
		inv.entityId = entityId;
		inv.stateName = String(stateName);
		inv.clipName = String(clipName);
		inv.frameIndex = ev.frameIndex;
		inv.type = ev.type;
		inv.eventName = ev.name;
		inv.stringParam = ev.stringParam;
		inv.floatParam = ev.floatParam;
		inv.worldPosition = worldPos;
		if (eventCallback) { eventCallback(inv); }
		if (hasAnimBusSubs) { Events::Emit(inv); }
	}
}

bool AnimationSystem::EvaluateCondition(const AnimCondition& cond, const Hashmap<String, AnimParamValue>& params)
{
	const AnimParamValue* val = params.Get(cond.paramName);
	if (!val) { return false; }

	switch (val->type)
	{
	case AnimParamType::Trigger:
		return val->boolVal;

	case AnimParamType::Bool:
		return (cond.op == AnimCompareOp::NotEquals) ? (val->boolVal != cond.boolValue) : (val->boolVal == cond.boolValue);

	case AnimParamType::Int:
		switch (cond.op)
		{
		case AnimCompareOp::Equals:         return val->intVal == cond.intValue;
		case AnimCompareOp::NotEquals:      return val->intVal != cond.intValue;
		case AnimCompareOp::Greater:        return val->intVal > cond.intValue;
		case AnimCompareOp::Less:           return val->intVal < cond.intValue;
		case AnimCompareOp::GreaterOrEqual: return val->intVal >= cond.intValue;
		case AnimCompareOp::LessOrEqual:    return val->intVal <= cond.intValue;
		default:                            return val->intVal == cond.intValue;
		}

	case AnimParamType::Float:
		switch (cond.op)
		{
		case AnimCompareOp::Equals:         return std::abs(val->floatVal - cond.floatValue) <= 1e-4f;
		case AnimCompareOp::NotEquals:      return std::abs(val->floatVal - cond.floatValue) > 1e-4f;
		case AnimCompareOp::Greater:        return val->floatVal > cond.floatValue;
		case AnimCompareOp::Less:           return val->floatVal < cond.floatValue;
		case AnimCompareOp::GreaterOrEqual: return val->floatVal >= cond.floatValue;
		case AnimCompareOp::LessOrEqual:    return val->floatVal <= cond.floatValue;
		default:                            return false;
		}
	}
	return false;
}

void AnimationSystem::ApplyFrameToSprite(U32 entityId, const AnimationClip& clip, U32 frameCursor, bool logicalFacingRight)
{
	if (!Registry::HasComponent<SpriteComponent>(entityId)) { return; }

	SpriteComponent& sprite = Registry::GetComponent<SpriteComponent>(entityId);
	if (clip.textureId != InvalidAssetId)
	{
		sprite.textureId = clip.textureId;
	}
	if (clip.normalTextureId != InvalidAssetId)
	{
		sprite.normalTextureId = clip.normalTextureId;
	}

	U16 tileIdx = 0;
	if (!clip.frames.Empty())
	{
		const U32 clamped = Math::Min(frameCursor, static_cast<U32>(clip.frames.Size() - 1));
		tileIdx = clip.frames[clamped].tileIndex;
	}

	Vector2 uvMin{ 0.0f, 0.0f }, uvMax{ 1.0f, 1.0f };
	clip.GetCellUV(tileIdx, uvMin, uvMax);
	sprite.uvRect = { uvMin.x, uvMin.y, uvMax.x, uvMax.y };
	sprite.flipX = (logicalFacingRight != clip.facingRight);
}

void AnimationSystem::ApplyPropertyTracks(U32 entityId, SpriteAnimator& anim, const AnimationClip& clip, F32 normalizedTime)
{
	if (clip.propertyTracks.Empty()) { return; }

	for (U32 ti = 0; ti < static_cast<U32>(clip.propertyTracks.Size()); ++ti)
	{
		const AnimationPropertyTrack& track = clip.propertyTracks[ti];
		if ((track.keyframes.Empty() && track.noiseAmplitude <= 1e-6f) || track.componentName.Empty() || track.fieldName.Empty()) { continue; }

		String sampledStr;
		Vector4 sampled = track.keyframes.Empty()
			? Vector4(0.0f)
			: track.Evaluate(normalizedTime, clip.loop, &sampledStr);

		if (track.componentName == "Transform2D")
		{
			FieldType trType = (track.fieldName == "rotation") ? FieldType::F32 : FieldType::Vec2;
			sampled += EvaluateTrackNoise(track, trType, anim.elapsedStateTime, anim.noiseSeed, ti);

			Transform2D& tr = Registry::GetTransform(entityId);
			String baseKey;
			const U64 fieldHash = Hash(track.fieldName);
			if (track.relative)
			{
				baseKey = String(FORMAT, "Transform2D.", track.fieldName);
				if (!anim.propertyBaseValues.Contains(baseKey))
				{
					Vector4 baseVal(0.0f);
					switch (fieldHash)
					{
					case "position"_Hash: { baseVal = { tr.position.x, tr.position.y, 0.0f, 0.0f }; } break;
					case "scale"_Hash:    { baseVal = { tr.scale.x, tr.scale.y, 0.0f, 0.0f }; } break;
					case "rotation"_Hash: { baseVal = { tr.rotation, 0.0f, 0.0f, 0.0f }; } break;
					default: break;
					}
					anim.propertyBaseValues[baseKey] = baseVal;
				}
				sampled += anim.propertyBaseValues[baseKey];
			}

			switch (fieldHash)
			{
			case "position"_Hash: { tr.position = { sampled.x, sampled.y }; } break;
			case "scale"_Hash:    { tr.scale = { sampled.x, sampled.y }; } break;
			case "rotation"_Hash: { tr.rotation = sampled.x; } break;
			default: break;
			}
			continue;
		}

		const ComponentMeta* meta = ComponentReflection::FindByName(track.componentName);
		if (!meta || !meta->has || !meta->getRaw || !meta->has(entityId)) { continue; }

		const FieldDesc* field = meta->FindField(track.fieldName);
		if (!field) { continue; }

		void* compPtr = meta->getRaw(entityId);
		if (!compPtr) { continue; }

		sampled += EvaluateTrackNoise(track, field->type, anim.elapsedStateTime, anim.noiseSeed, ti);

		if (track.relative)
		{
			String baseKey(FORMAT, track.componentName, ".", track.fieldName);
			if (!anim.propertyBaseValues.Contains(baseKey))
			{
				anim.propertyBaseValues[baseKey] = ReadFieldAsVec4(compPtr, *field);
			}
			sampled += anim.propertyBaseValues[baseKey];
		}

		WriteVec4ToField(compPtr, *field, sampled, sampledStr);
	}
}

void AnimationSystem::FireFrameEvents(U32 entityId, const AnimationClip& clip, StringView stateName, U32 frameCursor, bool logicalFacingRight)
{
	const Vector2 worldPos = Registry::GetWorldTransform(entityId).position;
	const bool flipForwardOffset = !logicalFacingRight;

	for (const AnimationEventDef& ev : clip.events)
	{
		if (ev.frameIndex == frameCursor)
		{
			ExecuteEvent(entityId, ev, stateName, clip.name, worldPos, flipForwardOffset);
		}
	}
}

void AnimationSystem::EnterState(U32 entityId, SpriteAnimator& anim, const AnimationController& ctrl, const AnimState& state, bool triggerEvents)
{
	anim.currentState = state.name;
	anim.currentFrameCursor = 0;
	anim.frameTimer = 0.0f;
	anim.elapsedStateTime = 0.0f;
	anim.clipFinished = false;
	anim.initialized = true;

	if (const AnimationClip* clip = ctrl.FindClip(state.clipName))
	{
		ApplyFrameToSprite(entityId, *clip, 0, anim.facingRight);
		ApplyPropertyTracks(entityId, anim, *clip, 0.0f);
		if (triggerEvents && !clip->frames.Empty())
		{
			FireFrameEvents(entityId, *clip, state.name, 0, anim.facingRight);
		}
	}
}

void AnimationSystem::Update()
{
	const EngineState engState = SceneManager::CurrentState();
	if (engState == EngineState::ProjectHub) { return; }

	const F32 dt = Math::Min((F32)Time::DeltaTime(), 0.1f);
	ComponentView<SpriteAnimator> view = Registry::View<SpriteAnimator>();

	if (engState == EngineState::Editor)
	{
		for (U32 i = 0; i < view.Size(); ++i)
		{
			U32 id = view.GetEntity(i);
			auto [anim] = view.Get(id);
			if (anim.controllerId == InvalidAssetId) { continue; }
			std::shared_ptr<AnimationController> ctrl = AnimationManager::Load(anim.controllerId);
			if (!ctrl) { continue; }

			const String& targetState = !anim.initialState.Empty() ? anim.initialState : ctrl->entryState;
			const AnimState* st = ctrl->FindState(targetState);
			if (!st && !ctrl->states.Empty()) { st = &ctrl->states[0]; }
			const AnimationClip* clip = st ? ctrl->FindClip(st->clipName) : (!ctrl->clips.Empty() ? &ctrl->clips[0] : nullptr);
			if (clip)
			{
				ApplyFrameToSprite(id, *clip, 0, anim.defaultFacingRight);
			}
		}
		activeParticles.Clear();
		return;
	}

	if (engState != EngineState::Playing)
	{
		UpdateParticles(0.0f);
		return;
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [anim] = view.Get(id);
		if (anim.controllerId == InvalidAssetId) { continue; }

		std::shared_ptr<AnimationController> ctrl = AnimationManager::Load(anim.controllerId);
		if (!ctrl) { continue; }

		if (!anim.initialized || anim.boundControllerId != ctrl->id)
		{
			anim.boundControllerId = ctrl->id;
			anim.facingRight = anim.defaultFacingRight;
			anim.noiseSeed = ComputeEntityNoiseSeed(id, Registry::GetWorldTransform(id).position);
			for (const AnimParameterDef& pd : ctrl->parameters)
			{
				if (!anim.params.Contains(pd.name))
				{
					AnimParamValue pv{};
					pv.type = pd.type;
					pv.boolVal = pd.defaultBool;
					pv.floatVal = pd.defaultFloat;
					pv.intVal = pd.defaultInt;
					anim.params[pd.name] = pv;
				}
			}

			const String& startName = !anim.initialState.Empty() ? anim.initialState : ctrl->entryState;
			const AnimState* startState = ctrl->FindState(startName);
			if (!startState && !ctrl->states.Empty()) { startState = &ctrl->states[0]; }

			if (startState)
			{
				EnterState(id, anim, *ctrl, *startState, !anim.randomizeStartTime);
				if (anim.randomizeStartTime)
				{
					if (const AnimationClip* startClip = ctrl->FindClip(startState->clipName))
					{
						const F32 totalDur = startClip->TotalDuration();
						const F32 startOffset = Random::Float01() * totalDur;
						anim.elapsedStateTime = startOffset;
						if (!startClip->frames.Empty())
						{
							F32 rem = startOffset;
							U32 fIdx = 0;
							const U32 fCount = static_cast<U32>(startClip->frames.Size());
							while (fIdx + 1u < fCount)
							{
								const F32 fd = startClip->FrameDuration(fIdx);
								if (rem < fd) { break; }
								rem -= fd;
								++fIdx;
							}
							anim.currentFrameCursor = fIdx;
							anim.frameTimer = rem;
							ApplyFrameToSprite(id, *startClip, fIdx, anim.facingRight);
						}
						const F32 normT = Math::Clamp(startOffset / Math::Max(0.001f, totalDur), 0.0f, 1.0f);
						ApplyPropertyTracks(id, anim, *startClip, normT);
					}
				}
			}
			else if (!ctrl->clips.Empty())
			{
				anim.initialized = true;
				ApplyFrameToSprite(id, ctrl->clips[0], 0, anim.facingRight);
			}
			continue;
		}

		if (anim.autoDriveFromPhysics && Registry::HasComponent<Rigidbody2D>(id))
		{
			const Rigidbody2D& body = Registry::GetComponent<Rigidbody2D>(id);
			const F32 absVx = std::abs(body.velocity.x);

			if (ctrl->FindParameter("Speed"))      { anim.SetFloat("Speed", absVx); }
			if (ctrl->FindParameter("VelocityX"))  { anim.SetFloat("VelocityX", body.velocity.x); }
			if (ctrl->FindParameter("VelocityY"))  { anim.SetFloat("VelocityY", body.velocity.y); }
			if (ctrl->FindParameter("IsGrounded")) { anim.SetBool("IsGrounded", body.isGrounded); }
			if (ctrl->FindParameter("IsMoving"))   { anim.SetBool("IsMoving", absVx > 5.0f); }
			if (ctrl->FindParameter("IsClimbing")) { anim.SetBool("IsClimbing", body.isClimbing); }

			if (Registry::HasComponent<PlayerController>(id))
			{
				const PlayerController& pc = Registry::GetComponent<PlayerController>(id);
				if (ctrl->FindParameter("IsCrouching"))   { anim.SetBool("IsCrouching", pc.isCrouching); }
				if (ctrl->FindParameter("IsDashing"))     { anim.SetBool("IsDashing", pc.isDashing); }
				if (ctrl->FindParameter("IsWallSliding")) { anim.SetBool("IsWallSliding", pc.isWallSliding); }
				if (ctrl->FindParameter("FacingRight"))   { anim.SetBool("FacingRight", pc.facingRight); }
				anim.facingRight = pc.facingRight;
			}
			else
			{
				if (body.velocity.x < -5.0f)      { anim.facingRight = false; }
				else if (body.velocity.x > 5.0f)  { anim.facingRight = true; }
			}
		}

		const AnimState* curState = ctrl->FindState(anim.currentState);
		if (!curState && !ctrl->states.Empty())
		{
			curState = &ctrl->states[0];
			EnterState(id, anim, *ctrl, *curState, true);
			continue;
		}
		if (!curState) { continue; }

		const AnimationClip* curClip = ctrl->FindClip(curState->clipName);
		const F32 stateTotalDur = curClip ? curClip->TotalDuration() : 1.0f;

		if (anim.playing && curClip)
		{
			const F32 effectiveDt = dt * Math::Max(0.0f, anim.playbackSpeed * curState->speed);
			anim.elapsedStateTime += effectiveDt;

			if (!curClip->frames.Empty())
			{
				anim.frameTimer += effectiveDt;

				const U32 frameCount = static_cast<U32>(curClip->frames.Size());
				U32 safety = 0;
				while (safety < 8)
				{
					const F32 curDur = curClip->FrameDuration(anim.currentFrameCursor);
					if (anim.frameTimer < curDur) { break; }
					anim.frameTimer -= curDur;

					if (anim.currentFrameCursor + 1u < frameCount)
					{
						++anim.currentFrameCursor;
						ApplyFrameToSprite(id, *curClip, anim.currentFrameCursor, anim.facingRight);
						FireFrameEvents(id, *curClip, curState->name, anim.currentFrameCursor, anim.facingRight);
					}
					else if (curClip->loop)
					{
						anim.currentFrameCursor = 0;
						anim.clipFinished = true;
						ApplyFrameToSprite(id, *curClip, 0, anim.facingRight);
						FireFrameEvents(id, *curClip, curState->name, 0, anim.facingRight);
					}
					else
					{
						anim.clipFinished = true;
						anim.frameTimer = curDur;
						break;
					}
					++safety;
				}

				ApplyFrameToSprite(id, *curClip, anim.currentFrameCursor, anim.facingRight);
			}
			else if (anim.elapsedStateTime >= stateTotalDur)
			{
				anim.clipFinished = true;
			}

			F32 clipNormTime = 0.0f;
			if (!curClip->frames.Empty())
			{
				const F32 frameStart = curClip->FrameStartNormalized(anim.currentFrameCursor);
				clipNormTime = Math::Clamp(frameStart + (anim.frameTimer / stateTotalDur), 0.0f, 1.0f);
			}
			else if (curClip->loop)
			{
				clipNormTime = std::fmod(anim.elapsedStateTime, stateTotalDur) / stateTotalDur;
			}
			else
			{
				clipNormTime = Math::Clamp(anim.elapsedStateTime / stateTotalDur, 0.0f, 1.0f);
			}

			ApplyPropertyTracks(id, anim, *curClip, clipNormTime);
		}

		const F32 normalizedTime = anim.clipFinished ? 1.0f : Math::Clamp(anim.elapsedStateTime / stateTotalDur, 0.0f, 1.0f);
		const AnimTransition* bestTrans = nullptr;

		for (const AnimTransition& tr : ctrl->transitions)
		{
			const bool matchesFrom = (tr.fromState == curState->name) || (tr.fromState == "*" && tr.toState != curState->name);
			if (!matchesFrom) { continue; }
			if (tr.hasExitTime && normalizedTime < tr.exitTime) { continue; }

			bool allCondsPass = true;
			for (const AnimCondition& cond : tr.conditions)
			{
				if (!EvaluateCondition(cond, anim.params))
				{
					allCondsPass = false;
					break;
				}
			}

			if (tr.conditions.Empty() && !tr.hasExitTime) { continue; }

			if (allCondsPass && (!bestTrans || tr.priority > bestTrans->priority))
			{
				bestTrans = &tr;
			}
		}

		if (bestTrans)
		{
			if (const AnimState* nextState = ctrl->FindState(bestTrans->toState))
			{
				for (const AnimCondition& cond : bestTrans->conditions)
				{
					if (AnimParamValue* pv = anim.params.Get(cond.paramName))
					{
						if (pv->type == AnimParamType::Trigger)
						{
							pv->boolVal = false;
						}
					}
				}
				EnterState(id, anim, *ctrl, *nextState, true);
			}
		}
	}

	UpdateParticles(dt);
}

