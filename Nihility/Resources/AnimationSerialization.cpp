#include "Animation.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Resources/AssetRegistry.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

static constexpr U32 AnimBinaryMagic = 0x4E41484Eu; // 'N','H','A','N'
static constexpr U32 AnimBinaryVersion = 4;


static String FmtF(F32 v)
{
	if (std::abs(v) < 1e-6f) { v = 0.0f; }
	char buf[64]{};
	std::snprintf(buf, sizeof(buf), "%.4g", (double)v);
	return String(buf);
}

static bool ParseF32(StringView sv, F32& outVal)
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

static bool ParseU32(StringView sv, U32& outVal)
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

static bool ParseI32(StringView sv, I32& outVal)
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

static bool ParseBool(StringView sv)
{
	StringView t = sv.Trim();
	return t == "true" || t == "1" || t == "yes" || t == "True";
}

static bool ParseFloatList(StringView sv, F32* outVals, U32 count)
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

static const char* ParamTypeToStr(AnimParamType t)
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

static AnimParamType StrToParamType(StringView sv)
{
	switch (Hash(sv.Trim()))
	{
	case "float"_Hash:   return AnimParamType::Float;
	case "int"_Hash:     return AnimParamType::Int;
	case "trigger"_Hash: return AnimParamType::Trigger;
	default:             return AnimParamType::Bool;
	}
}

static const char* CompareOpToStr(AnimCompareOp op)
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

static AnimCompareOp StrToCompareOp(StringView sv)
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

static const char* EventTypeToStr(AnimationEventType t)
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

static AnimationEventType StrToEventType(StringView sv)
{
	switch (Hash(sv.Trim()))
	{
	case "sound"_Hash:     return AnimationEventType::PlaySound;
	case "particles"_Hash: return AnimationEventType::SpawnParticles;
	case "prefab"_Hash:    return AnimationEventType::SpawnPrefab;
	default:               return AnimationEventType::Custom;
	}
}

static const char* CurveModeToStr(AnimCurveMode m)
{
	switch (m)
	{
	case AnimCurveMode::Step:   return "step";
	case AnimCurveMode::Smooth: return "smooth";
	case AnimCurveMode::Linear:
	default:                    return "linear";
	}
}

static AnimCurveMode StrToCurveMode(StringView sv)
{
	switch (Hash(sv.Trim()))
	{
	case "step"_Hash:   return AnimCurveMode::Step;
	case "smooth"_Hash: return AnimCurveMode::Smooth;
	default:            return AnimCurveMode::Linear;
	}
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

