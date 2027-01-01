#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Animation.hpp"
#include "Components/Reflection.hpp"
#include "Core/Time.hpp"
#include "Core/Logger.hpp"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>

static Entity animatorEditorCard;
static AnimationController editingAnimator{};
static AssetId editingAnimatorOriginalId = InvalidAssetId;
static I32 animatorEditorTab = 0;
static I32 editingAnimClipIndex = 0;
static I32 editingAnimFrameIndex = 0;
static I32 editingAnimStateIndex = 0;
static U32 editingAnimSheetPage = 0;
static Entity animLeftScrollViewport{};
static Entity animRightScrollViewport{};
static F32 savedAnimLeftScrollY = 0.0f;
static F32 savedAnimRightScrollY = 0.0f;
static Entity animPreviewQuad{};
static Entity animPreviewInfoText{};
static bool animPreviewPlaying = true;
static U32 animPreviewFrameCursor = 0;
static F32 animPreviewTimer = 0.0f;
static F32 animSimElapsed = 0.0f;
static bool animSimFinished = false;
static String animSimState{};
static Hashmap<String, AnimParamValue> animSimParams{};
static String animNewTrackComp = "PointLight";
static String animNewTrackField = "intensity";



static const char* ParamTypeLabel(AnimParamType t)
{
	switch (t)
	{
	case AnimParamType::Bool:    return "Bool";
	case AnimParamType::Float:   return "Float";
	case AnimParamType::Int:     return "Int";
	case AnimParamType::Trigger: return "Trig";
	default:                     return "Bool";
	}
}

static const char* CompareOpLabel(AnimCompareOp op)
{
	switch (op)
	{
	case AnimCompareOp::Equals:         return "==";
	case AnimCompareOp::NotEquals:      return "!=";
	case AnimCompareOp::Greater:        return ">";
	case AnimCompareOp::Less:           return "<";
	case AnimCompareOp::GreaterOrEqual: return ">=";
	case AnimCompareOp::LessOrEqual:    return "<=";
	case AnimCompareOp::TriggerSet:     return "Fired";
	default:                            return "==";
	}
}

static AnimCompareOp CycleCompareOp(AnimCompareOp cur, AnimParamType pType, I32 dir)
{
	if (pType == AnimParamType::Trigger) { return AnimCompareOp::TriggerSet; }
	if (pType == AnimParamType::Bool)
	{
		return (cur == AnimCompareOp::Equals) ? AnimCompareOp::NotEquals : AnimCompareOp::Equals;
	}
	constexpr AnimCompareOp ops[] = {
		AnimCompareOp::Equals,
		AnimCompareOp::NotEquals,
		AnimCompareOp::Greater,
		AnimCompareOp::Less,
		AnimCompareOp::GreaterOrEqual,
		AnimCompareOp::LessOrEqual
	};
	constexpr I32 count = (I32)CountOf32(ops);
	I32 idx = 0;
	for (I32 i = 0; i < count; ++i) { if (ops[i] == cur) { idx = i; break; } }
	return ops[(idx + dir + count) % count];
}

static const char* EventTypeLabel(AnimationEventType t)
{
	switch (t)
	{
	case AnimationEventType::PlaySound:      return "Sound";
	case AnimationEventType::SpawnParticles: return "Particles";
	case AnimationEventType::SpawnPrefab:    return "Prefab";
	case AnimationEventType::Custom:         return "Custom";
	default:                                 return "Event";
	}
}

static const char* CurveModeLabel(AnimCurveMode m)
{
	switch (m)
	{
	case AnimCurveMode::Step:   return "Step";
	case AnimCurveMode::Smooth: return "Smooth";
	case AnimCurveMode::Linear:
	default:                    return "Linear";
	}
}

static Vector<String> GetAnimatableComponentNames()
{
	Vector<String> names;
	names.Push("Transform2D");
	for (const ComponentMeta& m : ComponentReflection::All())
	{
		if (!m.editableInInspector || m.fields.Empty()) { continue; }
		names.Push(m.name);
	}
	std::sort(names.begin(), names.end(), [](const String& a, const String& b) { return a < b; });
	return names;
}

static Vector<FieldDesc> GetAnimatableFields(StringView compName)
{
	Vector<FieldDesc> fields;
	if (compName == "Transform2D")
	{
		FieldDesc pos{}; pos.name = "position"; pos.displayName = "Position"; pos.type = FieldType::Vec2;
		FieldDesc scl{}; scl.name = "scale"; scl.displayName = "Scale"; scl.type = FieldType::Vec2;
		FieldDesc rot{}; rot.name = "rotation"; rot.displayName = "Rotation"; rot.type = FieldType::F32;
		fields.Push(Move(pos));
		fields.Push(Move(scl));
		fields.Push(Move(rot));
		return fields;
	}
	if (const ComponentMeta* meta = ComponentReflection::FindByName(compName))
	{
		fields = meta->fields;
	}
	return fields;
}

static bool FindAnimFieldDesc(StringView compName, StringView fieldName, FieldDesc& outDesc)
{
	Vector<FieldDesc> fields = GetAnimatableFields(compName);
	for (const FieldDesc& f : fields)
	{
		if (f.name == fieldName)
		{
			outDesc = f;
			return true;
		}
	}
	return false;
}

static Vector4 GetDefaultFieldVec4(StringView compName, StringView fieldName)
{
	if (compName == "Transform2D")
	{
		if (fieldName == "scale") { return { 1.0f, 1.0f, 0.0f, 0.0f }; }
		return { 0.0f, 0.0f, 0.0f, 0.0f };
	}
	const ComponentMeta* meta = ComponentReflection::FindByName(compName);
	if (!meta || !meta->createDefault || !meta->destroyInstance) { return Vector4(0.0f); }
	const FieldDesc* field = meta->FindField(fieldName);
	if (!field) { return Vector4(0.0f); }

	void* inst = meta->createDefault();
	if (!inst) { return Vector4(0.0f); }

	Vector4 out(0.0f);
	const U8* ptr = static_cast<const U8*>(inst) + field->offset;
	switch (field->type)
	{
	case FieldType::Bool:   out.x = (*reinterpret_cast<const bool*>(ptr)) ? 1.0f : 0.0f; break;
	case FieldType::I32:    out.x = static_cast<F32>(*reinterpret_cast<const I32*>(ptr)); break;
	case FieldType::U32:    out.x = static_cast<F32>(*reinterpret_cast<const U32*>(ptr)); break;
	case FieldType::F32:    out.x = *reinterpret_cast<const F32*>(ptr); break;
	case FieldType::Vec2:
	{
		const Vector2& v = *reinterpret_cast<const Vector2*>(ptr);
		out = { v.x, v.y, 0.0f, 0.0f };
	} break;
	case FieldType::Vec3:
	case FieldType::Color3:
	{
		const Vector3& v = *reinterpret_cast<const Vector3*>(ptr);
		out = { v.x, v.y, v.z, 0.0f };
	} break;
	case FieldType::Vec4:
	case FieldType::Color4:
		out = *reinterpret_cast<const Vector4*>(ptr);
		break;
	default:
		break;
	}

	meta->destroyInstance(inst);
	return out;
}

static void ResetSimFromController(const AnimationController& ctrl, String& simState, Hashmap<String, AnimParamValue>& simParams, U32& frameCursor, F32& frameTimer, F32& elapsed, bool& finished)
{
	simParams.Clear();
	for (const AnimParameterDef& pd : ctrl.parameters)
	{
		AnimParamValue pv{};
		pv.type = pd.type;
		pv.boolVal = pd.defaultBool;
		pv.floatVal = pd.defaultFloat;
		pv.intVal = pd.defaultInt;
		simParams[pd.name] = pv;
	}
	simState = ctrl.entryState;
	if (!ctrl.FindState(simState) && !ctrl.states.Empty())
	{
		simState = ctrl.states[0].name;
	}
	frameCursor = 0;
	frameTimer = 0.0f;
	elapsed = 0.0f;
	finished = false;
}

static void ApplyPreviewQuad(Entity quadEntity, const AnimationClip* clip, U32 frameCursor)
{
	if (!quadEntity.Valid() || !Registry::IsAlive(quadEntity.Id()) || !Registry::HasComponent<UIPanel>(quadEntity.Id())) { return; }
	UIPanel& panel = Registry::GetComponent<UIPanel>(quadEntity.Id());
	if (!clip || clip->textureId == InvalidAssetId)
	{
		panel.ClearTexture();
		panel.color = { 0.24f, 0.25f, 0.30f, 1.0f };
		return;
	}

	Resources::Load<Texture>(clip->textureId);
	U16 tileIdx = 0;
	if (!clip->frames.Empty())
	{
		tileIdx = clip->frames[Math::Min(frameCursor, static_cast<U32>(clip->frames.Size() - 1))].tileIndex;
	}
	Vector2 uvMin{ 0.0f, 0.0f }, uvMax{ 1.0f, 1.0f };
	clip->GetCellUV(tileIdx, uvMin, uvMax);
	panel.color = { 1.0f, 1.0f, 1.0f, 1.0f };
	panel.SetTextureRegion(clip->textureId, uvMin, uvMax);
}

void Editor::OpenAnimatorEditor(bool createNew, AssetId controllerId)
{
	if (!ProjectManager::HasActiveProject()) { return; }

	EditorModalManager::Close();

	if (!createNew && controllerId == InvalidAssetId)
	{
		Vector<std::shared_ptr<AnimationController>> all = AnimationManager::GetAllLoaded();
		if (!all.Empty())
		{
			controllerId = all[0]->id;
		}
		else
		{
			createNew = true;
		}
	}

	if (!createNew && controllerId != InvalidAssetId)
	{
		if (std::shared_ptr<AnimationController> existing = AnimationManager::Load(controllerId))
		{
			editingAnimator = *existing;
			editingAnimator.ResolveAssetIds();
			editingAnimatorOriginalId = existing->id;
		}
		else
		{
			createNew = true;
		}
	}

	if (createNew)
	{
		editingAnimator = AnimationController{};
		editingAnimator.name = "NewAnimator";
		editingAnimator.entryState = "Idle";
		editingAnimatorOriginalId = InvalidAssetId;

		AnimationClip idleClip{};
		idleClip.name = "Idle";
		idleClip.frameWidth = 32;
		idleClip.frameHeight = 32;
		idleClip.fps = 8.0f;
		idleClip.loop = true;

		Vector<AssetEntry> textures = AssetRegistry::GetAssetsByType(AssetType::Texture);
		if (!textures.Empty())
		{
			idleClip.textureKey = textures[0].assetKey;
			idleClip.textureId = textures[0].id;
			idleClip.RecomputeGridFromTexture();
		}
		idleClip.frames.Push({ 0, 1.0f });
		editingAnimator.clips.Push(Move(idleClip));

		AnimState idleState{};
		idleState.name = "Idle";
		idleState.clipName = "Idle";
		idleState.speed = 1.0f;
		editingAnimator.states.Push(Move(idleState));
	}

	editingAnimClipIndex = editingAnimator.clips.Empty() ? -1 : 0;
	editingAnimFrameIndex = 0;
	editingAnimStateIndex = editingAnimator.states.Empty() ? -1 : 0;
	editingAnimSheetPage = 0;
	animPreviewPlaying = true;
	animPreviewFrameCursor = 0;
	animPreviewTimer = 0.0f;
	savedAnimLeftScrollY = 0.0f;
	savedAnimRightScrollY = 0.0f;
	animLeftScrollViewport = {};
	animRightScrollViewport = {};
	animPreviewQuad = {};
	animPreviewInfoText = {};

	ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);

	OpenViewportTab(kTabAnimator);
	animatorEditorDirty = true;
}

void Editor::UpdateAnimatorPreview()
{
	if (UI::GetActiveTab(viewportTabBar.root) != kTabAnimator)
	{
		return;
	}

	const F32 dt = Math::Min((F32)Time::UnscaledDeltaTime(), 0.1f);

	if (animatorEditorTab == 0)
	{
		if (editingAnimClipIndex < 0 || editingAnimClipIndex >= (I32)editingAnimator.clips.Size()) { return; }
		const AnimationClip& clip = editingAnimator.clips[editingAnimClipIndex];
		const U32 fCount = static_cast<U32>(clip.frames.Size());
		if (fCount == 0)
		{
			ApplyPreviewQuad(animPreviewQuad, &clip, 0);
			return;
		}

		if (animPreviewFrameCursor >= fCount) { animPreviewFrameCursor = 0; }

		if (animPreviewPlaying)
		{
			animPreviewTimer += dt;
			const F32 dur = clip.FrameDuration(animPreviewFrameCursor);
			if (animPreviewTimer >= dur)
			{
				animPreviewTimer -= dur;
				if (animPreviewFrameCursor + 1u < fCount)
				{
					++animPreviewFrameCursor;
				}
				else if (clip.loop)
				{
					animPreviewFrameCursor = 0;
				}
				else
				{
					animPreviewPlaying = false;
				}
			}
		}
		else
		{
			animPreviewFrameCursor = static_cast<U32>(Math::Clamp(editingAnimFrameIndex, 0, (I32)fCount - 1));
		}

		ApplyPreviewQuad(animPreviewQuad, &clip, animPreviewFrameCursor);

		if (!clip.propertyTracks.Empty() && animPreviewQuad.Valid() && Registry::IsAlive(animPreviewQuad.Id()))
		{
			const F32 totalDur = clip.TotalDuration();
			const F32 normT = Math::Clamp(clip.FrameStartNormalized(animPreviewFrameCursor) + (animPreviewTimer / totalDur), 0.0f, 1.0f);
			const F32 previewTime = static_cast<F32>(Time::UpTime());
			UIPanel& qp = Registry::GetComponent<UIPanel>(animPreviewQuad.Id());
			for (U32 ti = 0; ti < static_cast<U32>(clip.propertyTracks.Size()); ++ti)
			{
				const AnimationPropertyTrack& tr = clip.propertyTracks[ti];
				if (tr.keyframes.Empty() && tr.noiseAmplitude <= 1e-6f) { continue; }
				const F32 nVal = (tr.noiseAmplitude > 1e-6f)
					? AnimationPropertyTrack::SampleNoise1D(previewTime * Math::Max(0.01f, tr.noiseFrequency) + static_cast<F32>(ti) * 37.13f) * tr.noiseAmplitude
					: 0.0f;
				if (!tr.relative && tr.fieldName == "color")
				{
					switch (Hash(tr.componentName))
					{
					case "SpriteComponent"_Hash:
					{
						Vector4 c = (tr.keyframes.Empty() ? Vector4(1.0f) : tr.Evaluate(normT, clip.loop)) + Vector4(nVal, nVal, nVal, 0.0f);
						qp.color = { Math::Clamp(c.x, 0.0f, 1.0f), Math::Clamp(c.y, 0.0f, 1.0f), Math::Clamp(c.z, 0.0f, 1.0f), Math::Clamp(c.w, 0.0f, 1.0f) };
					} break;
					case "PointLight"_Hash:
					{
						Vector4 c = (tr.keyframes.Empty() ? Vector4(1.0f) : tr.Evaluate(normT, clip.loop)) + Vector4(nVal, nVal, nVal, 0.0f);
						qp.borderThickness = 2.0f;
						qp.borderColor = { Math::Clamp(c.x, 0.0f, 1.0f), Math::Clamp(c.y, 0.0f, 1.0f), Math::Clamp(c.z, 0.0f, 1.0f), 1.0f };
					} break;
					default: break;
					}
				}
			}
		}

		if (animPreviewInfoText.Valid() && Registry::IsAlive(animPreviewInfoText.Id()))
		{
			Registry::GetComponent<UIText>(animPreviewInfoText.Id()).text.FormatAssign(
				"{}  |  Frame {}/{}", clip.name, animPreviewFrameCursor + 1, fCount);
		}
	}
	else
	{
		const AnimState* curState = editingAnimator.FindState(animSimState);
		if (!curState && !editingAnimator.states.Empty())
		{
			curState = &editingAnimator.states[0];
			animSimState = curState->name;
		}
		if (!curState) { return; }

		const AnimationClip* curClip = editingAnimator.FindClip(curState->clipName);
		const F32 totalDur = curClip ? curClip->TotalDuration() : 1.0f;

		if (animPreviewPlaying && curClip && !curClip->frames.Empty())
		{
			const F32 effDt = dt * Math::Max(0.0f, curState->speed);
			animPreviewTimer += effDt;
			animSimElapsed += effDt;

			const U32 fCount = static_cast<U32>(curClip->frames.Size());
			const F32 dur = curClip->FrameDuration(animPreviewFrameCursor);
			if (animPreviewTimer >= dur)
			{
				animPreviewTimer -= dur;
				if (animPreviewFrameCursor + 1u < fCount)
				{
					++animPreviewFrameCursor;
					for (const AnimationEventDef& ev : curClip->events)
					{
						if (ev.frameIndex == animPreviewFrameCursor && ev.type == AnimationEventType::PlaySound)
						{
							AnimationSystem::ExecuteEvent(U32_MAX, ev, curState->name, curClip->name, { 0.0f, 0.0f }, false);
						}
					}
				}
				else if (curClip->loop)
				{
					animPreviewFrameCursor = 0;
					animSimFinished = true;
				}
				else
				{
					animSimFinished = true;
				}
			}
		}

		const F32 normTime = animSimFinished ? 1.0f : Math::Clamp(animSimElapsed / totalDur, 0.0f, 1.0f);
		const AnimTransition* best = nullptr;
		for (const AnimTransition& tr : editingAnimator.transitions)
		{
			const bool fromMatch = (tr.fromState == curState->name) || (tr.fromState == "*" && tr.toState != curState->name);
			if (!fromMatch) { continue; }
			if (tr.hasExitTime && normTime < tr.exitTime) { continue; }
			if (tr.conditions.Empty() && !tr.hasExitTime) { continue; }

			bool pass = true;
			for (const AnimCondition& cond : tr.conditions)
			{
				if (!AnimationSystem::EvaluateCondition(cond, animSimParams))
				{
					pass = false;
					break;
				}
			}
			if (pass && (!best || tr.priority > best->priority))
			{
				best = &tr;
			}
		}

		if (best)
		{
			if (const AnimState* nextSt = editingAnimator.FindState(best->toState))
			{
				for (const AnimCondition& cond : best->conditions)
				{
					if (AnimParamValue* pv = animSimParams.Get(cond.paramName))
					{
						if (pv->type == AnimParamType::Trigger) { pv->boolVal = false; }
					}
				}
				animSimState = nextSt->name;
				animPreviewFrameCursor = 0;
				animPreviewTimer = 0.0f;
				animSimElapsed = 0.0f;
				animSimFinished = false;
				curState = nextSt;
				curClip = editingAnimator.FindClip(nextSt->clipName);
			}
		}

		ApplyPreviewQuad(animPreviewQuad, curClip, animPreviewFrameCursor);
		if (animPreviewInfoText.Valid() && Registry::IsAlive(animPreviewInfoText.Id()))
		{
			U32 fCount = curClip ? static_cast<U32>(curClip->frames.Size()) : 0;
			Registry::GetComponent<UIText>(animPreviewInfoText.Id()).text.FormatAssign(
				"State: {}  ({}/{})", curState->name, (fCount > 0 ? animPreviewFrameCursor + 1 : 0), fCount);
		}
	}
}

void Editor::BuildAnimatorEditorModal()
{
	animatorEditorDirty = false;
	EditorUI::SaveScrollOffset(animLeftScrollViewport, savedAnimLeftScrollY);
	EditorUI::SaveScrollOffset(animRightScrollViewport, savedAnimRightScrollY);
	animLeftScrollViewport = {};
	animRightScrollViewport = {};
	animPreviewQuad = {};
	animPreviewInfoText = {};

	if (!ProjectManager::HasActiveProject() || !animatorTabContent.Valid() || !Registry::IsAlive(animatorTabContent.Id()))
	{
		if (animatorTabContent.Valid() && Registry::IsAlive(animatorTabContent.Id())) { UI::DestroyChildren(animatorTabContent); }
		return;
	}

	if (editingAnimator.clips.Empty() && editingAnimator.states.Empty())
	{
		Vector<std::shared_ptr<AnimationController>> loaded = AnimationManager::GetAllLoaded();
		if (!loaded.Empty())
		{
			editingAnimator = *loaded[0];
			editingAnimatorOriginalId = loaded[0]->id;
		}
		else
		{
			editingAnimator = AnimationController{};
			editingAnimator.name = "new_animator";
			editingAnimatorOriginalId = InvalidAssetId;
			AnimationClip idle{};
			idle.name = "Idle";
			idle.fps = 8.0f;
			idle.loop = true;
			editingAnimator.clips.Push(Move(idle));
			AnimState idleState{};
			idleState.name = "Idle";
			idleState.clipName = "Idle";
			idleState.speed = 1.0f;
			editingAnimator.states.Push(Move(idleState));
		}
		editingAnimClipIndex = editingAnimator.clips.Empty() ? -1 : 0;
		editingAnimFrameIndex = 0;
		editingAnimStateIndex = editingAnimator.states.Empty() ? -1 : 0;
		ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
	}

	editingAnimator.ResolveAssetIds();

	UI::DestroyChildren(animatorTabContent);
	F32 cardW = 860.0f;
	F32 cardH = 560.0f;
	if (viewportContainer.Valid() && Registry::IsAlive(viewportContainer.Id()) && Registry::HasComponent<UIRect>(viewportContainer.Id()))
	{
		const UIRect& vr = Registry::GetComponent<UIRect>(viewportContainer.Id());
		const F32 vw = (vr.size.x.value > 100.0f) ? vr.size.x.value : vr.resolvedSize.x;
		const F32 vh = (vr.size.y.value > 100.0f) ? vr.size.y.value : vr.resolvedSize.y;
		if (vw > 100.0f) { cardW = vw; }
		if (vh > 100.0f) { cardH = Math::Max(320.0f, vh - 28.0f); }
	}
	const F32 pad = 12.0f;
	animatorEditorCard = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, 100_ph } }, EditorTheme::Surface, animatorTabContent);

	UI::CreateLabel({ { pad, 10.0f }, { 260_px, 26_px } }, "Animator & State Machine", 18.0f, EditorTheme::TextPrimary, animatorEditorCard, false, true, true);

	const F32 swX = 280.0f;
	UI::CreateButton(
		{ { swX, 10_px }, { 24_px, 26_px } },
		"<",
		[]() {
		Vector<std::shared_ptr<AnimationController>> all = AnimationManager::GetAllLoaded();
		if (all.Empty()) { return; }
		I32 idx = 0;
		for (I32 i = 0; i < (I32)all.Size(); ++i) { if (all[i]->id == editingAnimatorOriginalId) { idx = i; break; } }
		idx = (idx - 1 + (I32)all.Size()) % (I32)all.Size();
		OpenAnimatorEditor(false, all[idx]->id);
	},
		EditorTheme::ButtonIdle,
		animatorEditorCard,
		true,
		true
	);

	Entity ctrlNameBadge = UI::CreateText({ { swX + 28.0f, 10_px }, { 130_px, 26_px } }, editingAnimator.name, 12_px, false, true, EditorTheme::AccentBlue, animatorEditorCard);
	ctrlNameBadge.GetComponent<UIText>().verticalCenter = true;
	ctrlNameBadge.GetComponent<UIText>().alignment = TextAlignment::Center;
	ctrlNameBadge.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { swX + 162.0f, 10_px }, { 24_px, 26_px } },
		">",
		[]() {
		Vector<std::shared_ptr<AnimationController>> all = AnimationManager::GetAllLoaded();
		if (all.Empty()) { return; }
		I32 idx = -1;
		for (I32 i = 0; i < (I32)all.Size(); ++i) { if (all[i]->id == editingAnimatorOriginalId) { idx = i; break; } }
		idx = (idx + 1) % (I32)all.Size();
		OpenAnimatorEditor(false, all[idx]->id);
	},
		EditorTheme::ButtonIdle,
		animatorEditorCard,
		true,
		true
	);

	UI::CreateButton(
		{ { swX + 190.0f, 10_px }, { 52_px, 26_px } },
		"+ New",
		[]() {
		OpenAnimatorEditor(true);
	},
		EditorTheme::PlayActive,
		animatorEditorCard,
		true,
		true
	);

	const F32 tabW = 122.0f;
	UI::CreateButton(
		{ { cardW - pad - tabW * 2.0f - 6.0f, 10_px }, { tabW, 26_px } },
		"Clips & Events",
		[]() {
		animatorEditorTab = 0;
		savedAnimLeftScrollY = 0.0f;
		savedAnimRightScrollY = 0.0f;
		animatorEditorDirty = true;
	},
		(animatorEditorTab == 0) ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
		animatorEditorCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - tabW, 10_px }, { tabW, 26_px } },
		"State Machine",
		[]() {
		animatorEditorTab = 1;
		savedAnimLeftScrollY = 0.0f;
		savedAnimRightScrollY = 0.0f;
		ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
		animatorEditorDirty = true;
	},
		(animatorEditorTab == 1) ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
		animatorEditorCard,
		true,
		true
	);

	const F32 bodyTop = 44.0f;
	const F32 footerH = 46.0f;
	const F32 bodyH = Math::Max(220.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.43f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity leftBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, EditorTheme::Surface, animatorEditorCard);
	UI::SetBorder(leftBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);
	ScrollAreaEntities leftScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, leftBox, true);
	animLeftScrollViewport = leftScroll.viewport;
	EditorUI::RestoreScrollOffset(leftScroll.viewport, savedAnimLeftScrollY);

	Entity rightBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, EditorTheme::Surface, animatorEditorCard);
	UI::SetBorder(rightBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);
	ScrollAreaEntities rightScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightBox, true);
	animRightScrollViewport = rightScroll.viewport;
	EditorUI::RestoreScrollOffset(rightScroll.viewport, savedAnimRightScrollY);

	const F32 lPad = 10.0f;
	const F32 lW = Math::Max(140.0f, leftW - lPad * 2.0f - 10.0f);
	const F32 rPad = 10.0f;
	const F32 rW = Math::Max(180.0f, rightW - rPad * 2.0f - 10.0f);
	F32 ly = 8.0f;
	F32 ry = 8.0f;

	UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Controller Name", 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 16.0f;

	Entity ctrlNameIn = UI::CreateTextInput({ { lPad, ly }, { lW, 28_px } }, [](const String& txt) {
		editingAnimator.name = txt;
	}, {}, leftScroll.content, true);
	UI::SetTextInputText(ctrlNameIn, editingAnimator.name, "Animator name...");
	ly += 34.0f;

	const F32 prevH = 98.0f;
	Entity prevBox = UI::CreatePanel({ { lPad, ly }, { lW, prevH } }, { 0.08f, 0.08f, 0.10f, 1.0f }, leftScroll.content);
	UI::SetBorder(prevBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	animPreviewQuad = UI::CreatePanel({ { (lW - 64.0f) * 0.5f, 8_px }, { 64_px, 64_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, prevBox);
	UI::SetBorder(animPreviewQuad, 1.0f, EditorTheme::BorderSubtle, 2.0f);
	animPreviewQuad.AddComponent<UIIgnoreHitTest>();

	animPreviewInfoText = UI::CreateText({ { 6_px, 75_px }, { lW - 12.0f, 18_px } }, "Preview", 11_px, false, true, EditorTheme::TextMuted, prevBox);
	animPreviewInfoText.GetComponent<UIText>().alignment = TextAlignment::Center;
	animPreviewInfoText.AddComponent<UIIgnoreHitTest>();
	ly += prevH + 6.0f;

	const F32 pbW = (lW - 8.0f) / 3.0f;
	UI::CreateButton(
		{ { lPad, ly }, { pbW, 24_px } },
		animPreviewPlaying ? "Pause" : "Play",
		[]() {
		animPreviewPlaying = !animPreviewPlaying;
		animatorEditorDirty = true;
	},
		animPreviewPlaying ? EditorTheme::PlayActive : EditorTheme::ButtonIdle,
		leftScroll.content,
		true,
		true
	);

	if (animatorEditorTab == 0)
	{
		UI::CreateButton(
			{ { lPad + pbW + 4.0f, ly }, { pbW, 24_px } },
			"< Frame",
			[]() {
			animPreviewPlaying = false;
			if (editingAnimClipIndex >= 0 && editingAnimClipIndex < (I32)editingAnimator.clips.Size())
			{
				const I32 n = (I32)editingAnimator.clips[editingAnimClipIndex].frames.Size();
				if (n > 0)
				{
					editingAnimFrameIndex = (editingAnimFrameIndex - 1 + n) % n;
					animPreviewFrameCursor = static_cast<U32>(editingAnimFrameIndex);
					animatorEditorDirty = true;
				}
			}
		},
			EditorTheme::ButtonIdle,
			leftScroll.content,
			true,
			true
		);

		UI::CreateButton(
			{ { lPad + (pbW + 4.0f) * 2.0f, ly }, { pbW, 24_px } },
			"Frame >",
			[]() {
			animPreviewPlaying = false;
			if (editingAnimClipIndex >= 0 && editingAnimClipIndex < (I32)editingAnimator.clips.Size())
			{
				const I32 n = (I32)editingAnimator.clips[editingAnimClipIndex].frames.Size();
				if (n > 0)
				{
					editingAnimFrameIndex = (editingAnimFrameIndex + 1) % n;
					animPreviewFrameCursor = static_cast<U32>(editingAnimFrameIndex);
					animatorEditorDirty = true;
				}
			}
		},
			EditorTheme::ButtonIdle,
			leftScroll.content,
			true,
			true
		);
	}
	else
	{
		UI::CreateButton(
			{ { lPad + pbW + 4.0f, ly }, { lW - pbW - 4.0f, 24_px } },
			"Reset Simulator",
			[]() {
			ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
			animatorEditorDirty = true;
		},
			EditorTheme::ButtonIdle,
			leftScroll.content,
			true,
			true
		);
	}
	ly += 30.0f;

	UI::CreatePanel({ { lPad, ly }, { lW, 1_px } }, EditorTheme::BorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 8.0f;

	if (animatorEditorTab == 0)
	{
		if (editingAnimator.clips.Empty()) { editingAnimClipIndex = -1; }
		else { editingAnimClipIndex = Math::Clamp(editingAnimClipIndex, 0, (I32)editingAnimator.clips.Size() - 1); }

		UI::CreateText({ { lPad, ly }, { lW - 72.0f, 22_px } }, String(FORMAT, "CLIPS (", editingAnimator.clips.Size(), ")"), 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		UI::CreateButton(
			{ { lPad + lW - 68.0f, ly }, { 68_px, 22_px } },
			"+ Clip",
			[]() {
			AnimationClip c{};
			c.name = String(FORMAT, "Clip", editingAnimator.clips.Size() + 1);
			if (!editingAnimator.clips.Empty())
			{
				const AnimationClip& prev = editingAnimator.clips.Back();
				c.textureKey = prev.textureKey;
				c.textureId = prev.textureId;
				c.normalTextureKey = prev.normalTextureKey;
				c.normalTextureId = prev.normalTextureId;
				c.frameWidth = prev.frameWidth;
				c.frameHeight = prev.frameHeight;
				c.columns = prev.columns;
				c.rows = prev.rows;
				c.margin = prev.margin;
				c.spacing = prev.spacing;
				c.fps = prev.fps;
				c.facingRight = prev.facingRight;
			}
			c.frames.Push({ 0, 1.0f });
			String newClipName = c.name;
			editingAnimator.clips.Push(Move(c));
			editingAnimClipIndex = static_cast<I32>(editingAnimator.clips.Size() - 1);
			editingAnimFrameIndex = 0;

			if (!editingAnimator.FindState(newClipName))
			{
				AnimState st{};
				st.name = newClipName;
				st.clipName = newClipName;
				editingAnimator.states.Push(Move(st));
			}
			animatorEditorDirty = true;
		},
			EditorTheme::PlayActive,
			leftScroll.content,
			true,
			true
		);
		ly += 26.0f;

		for (U32 ci = 0; ci < static_cast<U32>(editingAnimator.clips.Size()); ++ci)
		{
			const AnimationClip& c = editingAnimator.clips[ci];
			const bool isSel = ((I32)ci == editingAnimClipIndex);

			Button cBtn = UI::CreateButton(
				{ { lPad, ly }, { lW - 26.0f, 26_px } },
				"",
				[ci]() {
				editingAnimClipIndex = (I32)ci;
				editingAnimFrameIndex = 0;
				animPreviewFrameCursor = 0;
				animPreviewTimer = 0.0f;
				editingAnimSheetPage = 0;
				animatorEditorDirty = true;
			},
				isSel ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt,
				leftScroll.content,
				true,
				true
			);
			UI::SetBorder(cBtn.entity, isSel ? 1.5f : 1.0f, isSel ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle, 3.0f);

			String cInfo;
			if (c.propertyTracks.Empty())
			{
				cInfo = String(FORMAT, c.name, "  (", c.frames.Size(), "f, ", c.events.Size(), "ev)");
			}
			else
			{
				cInfo = String(FORMAT, c.name, "  (", c.frames.Size(), "f, ", c.events.Size(), "ev, ", c.propertyTracks.Size(), "tr)");
			}
			Entity cTxt = UI::CreateText({ { 6_px, 0_px }, { lW - 38.0f, 26_px } }, cInfo, 11_px, false, true, EditorTheme::TextPrimary, cBtn.entity);
			cTxt.GetComponent<UIText>().verticalCenter = true;
			cTxt.AddComponent<UIIgnoreHitTest>();


			UI::CreateButton(
				{ { lPad + lW - 22.0f, ly + 1.0f }, { 22_px, 24_px } },
				"x",
				[ci]() {
				if (ci < editingAnimator.clips.Size() && editingAnimator.clips.Size() > 1)
				{
					editingAnimator.clips.Remove(ci);
					editingAnimClipIndex = Math::Clamp(editingAnimClipIndex, 0, (I32)editingAnimator.clips.Size() - 1);
					editingAnimFrameIndex = 0;
					animatorEditorDirty = true;
				}
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				leftScroll.content,
				true,
				true
			);
			ly += 30.0f;
		}

		if (editingAnimClipIndex >= 0 && editingAnimClipIndex < (I32)editingAnimator.clips.Size())
		{
			AnimationClip& clip = editingAnimator.clips[editingAnimClipIndex];
			const I32 clipIdx = editingAnimClipIndex;

			UI::CreatePanel({ { lPad, ly }, { lW, 1_px } }, EditorTheme::BorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 8.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Clip Name", 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			Entity clipNameIn = UI::CreateTextInput({ { lPad, ly }, { lW, 26_px } }, [clipIdx](const String& newName) {
				if (clipIdx < (I32)editingAnimator.clips.Size())
				{
					String oldName = editingAnimator.clips[clipIdx].name;
					editingAnimator.clips[clipIdx].name = newName;
					for (AnimState& s : editingAnimator.states)
					{
						if (s.clipName == oldName) { s.clipName = newName; }
					}
				}
			}, {}, leftScroll.content, true);
			UI::SetTextInputText(clipNameIn, clip.name);
			ly += 32.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Spritesheet Texture", 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			UI::CreateButton(
				{ { lPad, ly }, { 24_px, 24_px } },
				"<",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.textureKey = EditorUI::CycleAssetKey(AssetType::Texture, c.textureKey, -1);
				c.textureId = c.textureKey.Empty() ? InvalidAssetId : HashAssetKey(c.textureKey.View());
				c.RecomputeGridFromTexture();
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				leftScroll.content,
				true,
				true
			);

			Entity tLbl = UI::CreateText({ { lPad + 28.0f, ly }, { Math::Max(40.0f, lW - 56.0f), 24_px } }, EditorUI::ShortAssetLabel(clip.textureKey), 11_px, false, true, EditorTheme::TextPrimary, leftScroll.content);
			tLbl.GetComponent<UIText>().verticalCenter = true;
			tLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			tLbl.AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { lPad + lW - 24.0f, ly }, { 24_px, 24_px } },
				">",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.textureKey = EditorUI::CycleAssetKey(AssetType::Texture, c.textureKey, 1);
				c.textureId = c.textureKey.Empty() ? InvalidAssetId : HashAssetKey(c.textureKey.View());
				c.RecomputeGridFromTexture();
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				leftScroll.content,
				true,
				true
			);
			ly += 28.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Normal Map Sheet (optional)", 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			UI::CreateButton(
				{ { lPad, ly }, { 24_px, 24_px } },
				"<",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey = EditorUI::CycleAssetKey(AssetType::Texture, c.normalTextureKey, -1);
				c.normalTextureId = c.normalTextureKey.Empty() ? InvalidAssetId : HashAssetKey(c.normalTextureKey.View());
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				leftScroll.content,
				true,
				true
			);

			Entity nLbl = UI::CreateText({ { lPad + 28.0f, ly }, { Math::Max(40.0f, lW - 82.0f), 24_px } }, EditorUI::ShortAssetLabel(clip.normalTextureKey), 11_px, false, true, EditorTheme::TextPrimary, leftScroll.content);
			nLbl.GetComponent<UIText>().verticalCenter = true;
			nLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			nLbl.AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { lPad + lW - 50.0f, ly }, { 24_px, 24_px } },
				">",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey = EditorUI::CycleAssetKey(AssetType::Texture, c.normalTextureKey, 1);
				c.normalTextureId = c.normalTextureKey.Empty() ? InvalidAssetId : HashAssetKey(c.normalTextureKey.View());
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				leftScroll.content,
				true,
				true
			);

			UI::CreateButton(
				{ { lPad + lW - 22.0f, ly }, { 22_px, 24_px } },
				"x",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey.Clear();
				c.normalTextureId = InvalidAssetId;
				animatorEditorDirty = true;
			},
				{ 0.34f, 0.20f, 0.22f, 1.0f },
				leftScroll.content,
				true,
				true
			);
			ly += 30.0f;

			const F32 thirdW = (lW - 8.0f) / 3.0f;
			UI::CreateText({ { lPad, ly }, { thirdW, 14_px } }, "Frame W", 10_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { lPad + thirdW + 4.0f, ly }, { thirdW, 14_px } }, "Frame H", 10_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { lPad + (thirdW + 4.0f) * 2.0f, ly }, { thirdW, 14_px } }, "FPS", 10_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 15.0f;

			auto sliceInputs = std::make_shared<std::pair<Entity, Entity>>();
			auto ApplySliceSize = [clipIdx, sliceInputs]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size() ||
					!Registry::IsAlive(sliceInputs->first.Id()) ||
					!Registry::IsAlive(sliceInputs->second.Id()))
				{
					return;
				}
				U32 w = static_cast<U32>(std::strtoul(Registry::GetComponent<UITextInput>(sliceInputs->first.Id()).text.CStr(), nullptr, 10));
				U32 h = static_cast<U32>(std::strtoul(Registry::GetComponent<UITextInput>(sliceInputs->second.Id()).text.CStr(), nullptr, 10));
				if (w >= 4 && h >= 4)
				{
					editingAnimator.clips[clipIdx].frameWidth = w;
					editingAnimator.clips[clipIdx].frameHeight = h;
					editingAnimator.clips[clipIdx].RecomputeGridFromTexture();
					animatorEditorDirty = true;
				}
			};

			Entity fwIn = UI::CreateTextInput({ { lPad, ly }, { thirdW, 24_px } }, {}, [ApplySliceSize](const String&) { ApplySliceSize(); }, leftScroll.content, true);
			Registry::GetComponent<UITextInput>(fwIn.Id()).type = UITextInput::InputType::Integer;
			UI::SetTextInputText(fwIn, String(FORMAT, clip.frameWidth));

			Entity fhIn = UI::CreateTextInput({ { lPad + thirdW + 4.0f, ly }, { thirdW, 24_px } }, {}, [ApplySliceSize](const String&) { ApplySliceSize(); }, leftScroll.content, true);
			Registry::GetComponent<UITextInput>(fhIn.Id()).type = UITextInput::InputType::Integer;
			UI::SetTextInputText(fhIn, String(FORMAT, clip.frameHeight));
			*sliceInputs = { fwIn, fhIn };

			UI::CreateFloatInput({ { lPad + (thirdW + 4.0f) * 2.0f, ly }, { thirdW, 24_px } }, clip.fps, 1, "", [clipIdx](F32 v) {
				if (clipIdx < (I32)editingAnimator.clips.Size())
				{
					editingAnimator.clips[clipIdx].fps = Math::Clamp(v, 0.5f, 120.0f);
				}
			}, leftScroll.content, "", 0.1f, true);
			ly += 28.0f;

			UI::CreateButton({ { lPad, ly }, { lW * 0.52f, 24_px } }, "Apply Frame Size", ApplySliceSize, EditorTheme::ButtonIdle, leftScroll.content, true, true);

			UI::CreateCheckbox({ { lPad + lW * 0.56f, ly + 3.0f }, { 18_px, 18_px } }, "Loop", clip.loop, [clipIdx](bool checked) {
				if (clipIdx < (I32)editingAnimator.clips.Size())
				{
					editingAnimator.clips[clipIdx].loop = checked;
				}
			}, leftScroll.content, true);
			ly += 28.0f;

			UI::CreateCheckbox({ { lPad, ly + 2.0f }, { 18_px, 18_px } }, "Spritesheet Faces Right", clip.facingRight, [clipIdx](bool checked) {
				if (clipIdx < (I32)editingAnimator.clips.Size())
				{
					editingAnimator.clips[clipIdx].facingRight = checked;
				}
			}, leftScroll.content, true);
			ly += 28.0f;

			const U32 totalCells = clip.SheetCellCount();
			constexpr U32 SheetPageSize = 48;
			const U32 sheetPages = (totalCells == 0) ? 1u : ((totalCells + SheetPageSize - 1u) / SheetPageSize);
			editingAnimSheetPage = Math::Min(editingAnimSheetPage, sheetPages - 1u);
			const U32 pageStart = editingAnimSheetPage * SheetPageSize;
			const U32 pageEnd = Math::Min(totalCells, pageStart + SheetPageSize);

			UI::CreateText({ { rPad, ry }, { rW - 150.0f, 22_px } },
				String(FORMAT, "SPRITESHEET (", clip.columns, "x", clip.rows, ") - Click cell to add frame"),
				11_px, false, true, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { rPad + rW - 144.0f, ry }, { 70_px, 22_px } },
				"+ All",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.frames.Clear();
				U32 n = Math::Min(c.SheetCellCount(), 64u);
				for (U32 k = 0; k < n; ++k) { c.frames.Push({ static_cast<U16>(k), 1.0f }); }
				editingAnimFrameIndex = 0;
				animatorEditorDirty = true;
			},
				EditorTheme::PlayActive,
				rightScroll.content,
				true,
				true
			);

			UI::CreateButton(
				{ { rPad + rW - 70.0f, ry }, { 70_px, 22_px } },
				"Clear",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				editingAnimator.clips[clipIdx].frames.Clear();
				editingAnimFrameIndex = 0;
				animatorEditorDirty = true;
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				rightScroll.content,
				true,
				true
			);
			ry += 26.0f;

			if (sheetPages > 1)
			{
				UI::CreateButton({ { rPad, ry }, { 26_px, 22_px } }, "<", []() { if (editingAnimSheetPage > 0) { --editingAnimSheetPage; animatorEditorDirty = true; } }, EditorTheme::ButtonIdle, rightScroll.content, true, true);

				Entity pgTxt = UI::CreateText({ { rPad + 30.0f, ry }, { rW - 60.0f, 22_px } },
					String(FORMAT, "Page ", editingAnimSheetPage + 1, "/", sheetPages), 11_px, false, true, EditorTheme::TextMuted, rightScroll.content);
				pgTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
				pgTxt.GetComponent<UIText>().verticalCenter = true;
				pgTxt.AddComponent<UIIgnoreHitTest>();

				UI::CreateButton({ { rPad + rW - 26.0f, ry }, { 26_px, 22_px } }, ">", [sheetPages]() { if (editingAnimSheetPage + 1 < sheetPages) { ++editingAnimSheetPage; animatorEditorDirty = true; } }, EditorTheme::ButtonIdle, rightScroll.content, true, true);
				ry += 26.0f;
			}

			constexpr F32 CellSz = 38.0f;
			constexpr F32 CellGap = 4.0f;
			const U32 gridCols = Math::Max(1u, static_cast<U32>(Math::FloorF((rW + CellGap) / (CellSz + CellGap))));
			U32 gridRowsUsed = 0;
			for (U32 idx = pageStart; idx < pageEnd; ++idx)
			{
				U32 local = idx - pageStart;
				U32 c = local % gridCols;
				U32 r = local / gridCols;
				gridRowsUsed = Math::Max(gridRowsUsed, r + 1u);

				Button cell = UI::CreateButton(
					{ { rPad + c * (CellSz + CellGap), ry + r * (CellSz + CellGap) }, { CellSz, CellSz } },
					"",
					[clipIdx, idx]() {
					if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
					editingAnimator.clips[clipIdx].frames.Push({ static_cast<U16>(idx), 1.0f });
					editingAnimFrameIndex = static_cast<I32>(editingAnimator.clips[clipIdx].frames.Size() - 1);
					animatorEditorDirty = true;
				},
					{ 1.0f, 1.0f, 1.0f, 1.0f },
					rightScroll.content,
					true,
					true
				);
				UIPanel& p = Registry::GetComponent<UIPanel>(cell.entity.Id());
				p.cornerRadius = 2.0f;
				p.borderThickness = 1.0f;
				p.borderColor = EditorTheme::BorderSubtle;
				if (clip.textureId != InvalidAssetId)
				{
					Vector2 uvMin, uvMax;
					clip.GetCellUV(static_cast<U16>(idx), uvMin, uvMax);
					p.SetTextureRegion(clip.textureId, uvMin, uvMax);
				}
				else
				{
					p.color = EditorTheme::SurfaceAlt;
				}

			}
			ry += static_cast<F32>(gridRowsUsed) * (CellSz + CellGap) + 8.0f;

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, EditorTheme::BorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "TIMELINE FRAMES (", clip.frames.Size(), ") - Select a frame to edit events"), 11_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 20.0f;

			if (clip.frames.Empty())
			{
				UI::CreateText({ { rPad, ry }, { rW, 24_px } }, "No frames in this clip. Click cells above to add frames.", 11_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 28.0f;
			}
			else
			{
				editingAnimFrameIndex = Math::Clamp(editingAnimFrameIndex, 0, (I32)clip.frames.Size() - 1);

				constexpr F32 FrameW = 46.0f;
				constexpr F32 FrameH = 54.0f;
				constexpr F32 FrameGap = 5.0f;
				const U32 fCols = Math::Max(1u, static_cast<U32>(Math::FloorF((rW + FrameGap) / (FrameW + FrameGap))));
				U32 fRowsUsed = 0;

				for (U32 fi = 0; fi < static_cast<U32>(clip.frames.Size()); ++fi)
				{
					U32 fc = fi % fCols;
					U32 fr = fi / fCols;
					fRowsUsed = Math::Max(fRowsUsed, fr + 1u);

					const bool isSelF = ((I32)fi == editingAnimFrameIndex);
					bool hasEvents = false;
					for (const AnimationEventDef& ev : clip.events)
					{
						if (ev.frameIndex == fi) { hasEvents = true; break; }
					}

					F32 fx = rPad + fc * (FrameW + FrameGap);
					F32 fy = ry + fr * (FrameH + FrameGap);

					Button fCard = UI::CreateButton(
						{ { fx, fy }, { FrameW, FrameH } },
						"",
						[fi]() {
						editingAnimFrameIndex = (I32)fi;
						animPreviewFrameCursor = fi;
						animPreviewPlaying = false;
						animatorEditorDirty = true;
					},
						isSelF ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt,
						rightScroll.content,
						true,
						true
					);
					UI::SetBorder(fCard.entity, isSelF ? 2.0f : 1.0f, isSelF ? EditorTheme::SelectionGold : (hasEvents ? EditorTheme::EventBadge : EditorTheme::BorderSubtle), 4.0f);

					Entity fThumb = UI::CreatePanel({ { 5_px, 4_px }, { FrameW - 10.0f, 32_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, fCard.entity);
					if (clip.textureId != InvalidAssetId)
					{
						Vector2 uvMin, uvMax;
						clip.GetCellUV(clip.frames[fi].tileIndex, uvMin, uvMax);
						Registry::GetComponent<UIPanel>(fThumb.Id()).SetTextureRegion(clip.textureId, uvMin, uvMax);
					}
					else
					{
						Registry::GetComponent<UIPanel>(fThumb.Id()).color = EditorTheme::Surface;
					}
					fThumb.AddComponent<UIIgnoreHitTest>();

					String fTag(FORMAT, "#", fi, hasEvents ? "*" : "");
					Entity fLbl = UI::CreateText({ { 2_px, 38_px }, { FrameW - 4.0f, 14_px } }, fTag, 10_px, false, true, hasEvents ? EditorTheme::EventBadge : EditorTheme::TextPrimary, fCard.entity);
					fLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
					fLbl.AddComponent<UIIgnoreHitTest>();

				}
				ry += static_cast<F32>(fRowsUsed) * (FrameH + FrameGap) + 6.0f;

				const I32 fIdx = editingAnimFrameIndex;
				const F32 durVal = clip.frames[fIdx].durationScale;

				Entity durLbl = UI::CreateText({ { rPad, ry }, { 92_px, 24_px } }, String(FORMAT, "Frame #", fIdx, " Dur:"), 11_px, false, false, EditorTheme::TextMuted, rightScroll.content);
				durLbl.GetComponent<UIText>().verticalCenter = true;
				durLbl.AddComponent<UIIgnoreHitTest>();

				UI::CreateFloatInput({ { rPad + 94.0f, ry }, { 64_px, 24_px } }, durVal, 2, "", [clipIdx, fIdx](F32 v) {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						editingAnimator.clips[clipIdx].frames[fIdx].durationScale = Math::Clamp(v, 0.1f, 20.0f);
					}
				}, rightScroll.content, "", 0.05f, true);

				UI::CreateButton(
					{ { rPad + 166.0f, ry }, { 28_px, 24_px } },
					"<",
					[clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx > 0 && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						AnimationFrame tmp = editingAnimator.clips[clipIdx].frames[fIdx];
						editingAnimator.clips[clipIdx].frames[fIdx] = editingAnimator.clips[clipIdx].frames[fIdx - 1];
						editingAnimator.clips[clipIdx].frames[fIdx - 1] = tmp;
						editingAnimFrameIndex = fIdx - 1;
						animatorEditorDirty = true;
					}
				},
					EditorTheme::ButtonIdle,
					rightScroll.content,
					true,
					true
				);

				UI::CreateButton(
					{ { rPad + 198.0f, ry }, { 28_px, 24_px } },
					">",
					[clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx + 1 < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						AnimationFrame tmp = editingAnimator.clips[clipIdx].frames[fIdx];
						editingAnimator.clips[clipIdx].frames[fIdx] = editingAnimator.clips[clipIdx].frames[fIdx + 1];
						editingAnimator.clips[clipIdx].frames[fIdx + 1] = tmp;
						editingAnimFrameIndex = fIdx + 1;
						animatorEditorDirty = true;
					}
				},
					EditorTheme::ButtonIdle,
					rightScroll.content,
					true,
					true
				);

				UI::CreateButton(
					{ { rPad + rW - 68.0f, ry }, { 68_px, 24_px } },
					"Del Frame",
					[clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						editingAnimator.clips[clipIdx].frames.Remove(static_cast<U64>(fIdx));
						editingAnimFrameIndex = Math::Max(0, Math::Min(fIdx, (I32)editingAnimator.clips[clipIdx].frames.Size() - 1));
						animatorEditorDirty = true;
					}
				},
					EditorTheme::StopActive,
					rightScroll.content,
					true,
					true
				);
				ry += 32.0f;

				UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, EditorTheme::BorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 8.0f;

				UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "EVENTS ON FRAME #", fIdx), 11_px, false, false, EditorTheme::EventBadge, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 20.0f;

				const F32 evBtnW = (rW - 12.0f) * 0.25f;
				auto MakeAddEvBtn = [&](U32 idx, const char* lbl, AnimationEventType t) {
					UI::CreateButton(
						{ { rPad + (evBtnW + 4.0f) * (F32)idx, ry }, { evBtnW, 24_px } },
						lbl,
						[clipIdx, fIdx, t]() {
						if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
						AnimationEventDef ev{};
						ev.frameIndex = static_cast<U32>(fIdx);
						ev.type = t;
						ev.name = EventTypeLabel(t);
						if (t == AnimationEventType::PlaySound)
						{
							ev.assetKey = EditorUI::CycleAssetKey(AssetType::Audio, {}, 1);
							ev.assetId = ev.assetKey.Empty() ? InvalidAssetId : HashAssetKey(ev.assetKey.View());
						}
						else if (t == AnimationEventType::SpawnPrefab)
						{
							ev.assetKey = EditorUI::CycleAssetKey(AssetType::Prefab, {}, 1);
							ev.assetId = ev.assetKey.Empty() ? InvalidAssetId : HashAssetKey(ev.assetKey.View());
						}
						editingAnimator.clips[clipIdx].events.Push(Move(ev));
						animatorEditorDirty = true;
					},
						EditorTheme::ButtonIdle,
						rightScroll.content,
						true,
						true
					);
				};
				MakeAddEvBtn(0, "+ Sound", AnimationEventType::PlaySound);
				MakeAddEvBtn(1, "+ Particles", AnimationEventType::SpawnParticles);
				MakeAddEvBtn(2, "+ Prefab", AnimationEventType::SpawnPrefab);
				MakeAddEvBtn(3, "+ Custom", AnimationEventType::Custom);
				ry += 30.0f;

				U32 shownEvs = 0;
				for (U32 ei = 0; ei < static_cast<U32>(clip.events.Size()); ++ei)
				{
					AnimationEventDef& ev = clip.events[ei];
					if (ev.frameIndex != static_cast<U32>(fIdx)) { continue; }
					++shownEvs;

					Entity evHdr = UI::CreatePanel({ { rPad, ry }, { rW, 24_px } }, EditorTheme::SurfaceAlt, rightScroll.content);
					UI::SetBorder(evHdr, 1.0f, EditorTheme::EventBadge, 3.0f);

					Entity evT = UI::CreateText({ { 8_px, 0_px }, { rW - 86.0f, 24_px } },
						String(FORMAT, "[", EventTypeLabel(ev.type), "] ", ev.name), 11_px, false, true, EditorTheme::TextPrimary, evHdr);
					evT.GetComponent<UIText>().verticalCenter = true;
					evT.AddComponent<UIIgnoreHitTest>();

					if (ev.type == AnimationEventType::PlaySound)
					{
						UI::CreateButton(
							{ { rW - 76.0f, 2_px }, { 48_px, 20_px } },
							"Test",
							[clipIdx, ei]() {
							if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
							{
								const AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
								AnimationSystem::ExecuteEvent(U32_MAX, e, "Preview", editingAnimator.clips[clipIdx].name, { 0.0f, 0.0f }, false);
							}
						},
							EditorTheme::PlayActive,
							evHdr,
							true,
							true
						);
					}

					UI::CreateButton(
						{ { rW - 24.0f, 2_px }, { 22_px, 20_px } },
						"x",
						[clipIdx, ei]() {
						if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
						{
							editingAnimator.clips[clipIdx].events.Remove(ei);
							animatorEditorDirty = true;
						}
					},
						{ 0.36f, 0.20f, 0.22f, 1.0f },
						evHdr,
						true,
						true
					);
					ry += 28.0f;

					const F32 ex = rPad + 6.0f;
					const F32 ew = rW - 12.0f;

					if (ev.type == AnimationEventType::PlaySound)
					{
						UI::CreateButton(
							{ { ex, ry }, { 24_px, 24_px } },
							"<",
							[clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = EditorUI::CycleAssetKey(AssetType::Audio, e.assetKey, -1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						},
							EditorTheme::ButtonIdle,
							rightScroll.content,
							true,
							true
						);

						Entity aLbl = UI::CreateText({ { ex + 28.0f, ry }, { ew - 56.0f, 24_px } }, EditorUI::ShortAssetLabel(ev.assetKey), 11_px, false, true, EditorTheme::TextPrimary, rightScroll.content);
						aLbl.GetComponent<UIText>().verticalCenter = true;
						aLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
						aLbl.AddComponent<UIIgnoreHitTest>();

						UI::CreateButton(
							{ { ex + ew - 24.0f, ry }, { 24_px, 24_px } },
							">",
							[clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = EditorUI::CycleAssetKey(AssetType::Audio, e.assetKey, 1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						},
							EditorTheme::ButtonIdle,
							rightScroll.content,
							true,
							true
						);
						ry += 28.0f;

						F32 hW = (ew - 8.0f) * 0.5f;
						Entity volLbl = UI::CreateText({ { ex, ry }, { 42_px, 22_px } }, "Vol:", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content);
						volLbl.GetComponent<UIText>().verticalCenter = true;
						volLbl.AddComponent<UIIgnoreHitTest>();
						UI::CreateFloatInput({ { ex + 44.0f, ry }, { hW - 44.0f, 22_px } }, ev.volume, 2, "", [clipIdx, ei](F32 v) {
							editingAnimator.clips[clipIdx].events[ei].volume = Math::Clamp(v, 0.0f, 4.0f);
						}, rightScroll.content, "", 0.05f, true);

						Entity pitLbl = UI::CreateText({ { ex + hW + 8.0f, ry }, { 42_px, 22_px } }, "Pitch:", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content);
						pitLbl.GetComponent<UIText>().verticalCenter = true;
						pitLbl.AddComponent<UIIgnoreHitTest>();
						UI::CreateFloatInput({ { ex + hW + 52.0f, ry }, { hW - 44.0f, 22_px } }, ev.pitch, 2, "", [clipIdx, ei](F32 v) {
							editingAnimator.clips[clipIdx].events[ei].pitch = Math::Clamp(v, 0.1f, 4.0f);
						}, rightScroll.content, "", 0.05f, true);
						ry += 28.0f;
					}
					else if (ev.type == AnimationEventType::SpawnParticles)
					{
						const F32 qW = (ew - 12.0f) * 0.25f;
						auto AddNumField = [&](F32 fx, const char* lbl, const String& val, Function<void(const String&)> onChg, bool isInt = false) {
							UI::CreateText({ { fx, ry }, { qW, 13_px } }, lbl, 10_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
							Entity inp = UI::CreateTextInput({ { fx, ry + 14.0f }, { qW, 22_px } }, Move(onChg), {}, rightScroll.content, true);
							Registry::GetComponent<UITextInput>(inp.Id()).type = isInt ? UITextInput::InputType::Integer : UITextInput::InputType::Float;
							UI::SetTextInputText(inp, val);
						};

						AddNumField(ex, "Count", String(FORMAT, ev.particles.count), [clipIdx, ei](const String& s) {
							U32 n = static_cast<U32>(std::strtoul(s.CStr(), nullptr, 10));
							if (n > 0) { editingAnimator.clips[clipIdx].events[ei].particles.count = Math::Min(n, 128u); }
						}, true);
						AddNumField(ex + (qW + 4.0f), "Life", UI::FormatFloat(ev.particles.lifetime, 2), [clipIdx, ei](const String& s) {
							F32 v = 0.45f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.lifetime = Math::Clamp(v, 0.05f, 10.0f); }
						});
						AddNumField(ex + (qW + 4.0f) * 2.0f, "Speed", UI::FormatFloat(ev.particles.speed, 0), [clipIdx, ei](const String& s) {
							F32 v = 70.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.speed = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 3.0f, "Size", UI::FormatFloat(ev.particles.size, 1), [clipIdx, ei](const String& s) {
							F32 v = 4.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.size = Math::Clamp(v, 1.0f, 64.0f); }
						});
						ry += 40.0f;

						AddNumField(ex, "Dir deg", UI::FormatFloat(ev.particles.directionDeg, 0), [clipIdx, ei](const String& s) {
							F32 v = -90.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.directionDeg = v; }
						});
						AddNumField(ex + (qW + 4.0f), "Spread", UI::FormatFloat(ev.particles.spreadDeg, 0), [clipIdx, ei](const String& s) {
							F32 v = 140.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.spreadDeg = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 2.0f, "Gravity", UI::FormatFloat(ev.particles.gravity, 0), [clipIdx, ei](const String& s) {
							F32 v = 180.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.gravity = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 3.0f, "Off Y", UI::FormatFloat(ev.particles.offset.y, 0), [clipIdx, ei](const String& s) {
							F32 v = 0.0f; if (UI::TryParseFloat(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.offset.y = v; }
						});
						ry += 42.0f;

						const F32 halfEvW = (ew - 6.0f) * 0.5f;
						const Color initStartCol{ ev.particles.startColor.x, ev.particles.startColor.y, ev.particles.startColor.z, ev.particles.startColor.w };
						const Color initEndCol{ ev.particles.endColor.x, ev.particles.endColor.y, ev.particles.endColor.z, ev.particles.endColor.w };

						Entity sPicker = UI::CreateColorPicker({ { ex, ry }, { halfEvW, 22_px } }, initStartCol, true, [clipIdx, ei](const Color& c) {
							if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
							{
								editingAnimator.clips[clipIdx].events[ei].particles.startColor = { c.r, c.g, c.b, c.a };
							}
						}, rightScroll.content, true, true);

						Entity ePicker = UI::CreateColorPicker({ { ex + halfEvW + 6.0f, ry }, { halfEvW, 22_px } }, initEndCol, true, [clipIdx, ei](const Color& c) {
							if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
							{
								editingAnimator.clips[clipIdx].events[ei].particles.endColor = { c.r, c.g, c.b, c.a };
							}
						}, rightScroll.content, true, true);
						ry += 26.0f;

						struct PColorPreset { const char* lbl; Vector4 s; Vector4 e; };
						const PColorPreset pCols[] = {
							{ "Dust",  { 0.90f, 0.85f, 0.75f, 0.95f }, { 0.80f, 0.76f, 0.70f, 0.0f } },
							{ "Spark", { 1.00f, 0.82f, 0.30f, 1.00f }, { 1.00f, 0.30f, 0.10f, 0.0f } },
							{ "Hit",   { 1.00f, 0.28f, 0.28f, 1.00f }, { 0.65f, 0.10f, 0.10f, 0.0f } },
							{ "Magic", { 0.35f, 0.80f, 1.00f, 1.00f }, { 0.65f, 0.35f, 1.00f, 0.0f } }
						};
						for (U32 pc = 0; pc < CountOf32(pCols); ++pc)
						{
							Vector4 sc = pCols[pc].s;
							Vector4 ec = pCols[pc].e;
							UI::CreateButton(
								{ { ex + (qW + 4.0f) * (F32)pc, ry }, { qW, 20_px } },
								pCols[pc].lbl,
								[clipIdx, ei, sc, ec, sPicker, ePicker]() {
								editingAnimator.clips[clipIdx].events[ei].particles.startColor = sc;
								editingAnimator.clips[clipIdx].events[ei].particles.endColor = ec;
								UI::SetColorPickerColor(sPicker, { sc.x, sc.y, sc.z, sc.w }, false);
								UI::SetColorPickerColor(ePicker, { ec.x, ec.y, ec.z, ec.w }, false);
								SetStatusToast("Updated particle burst color.", false, 2.0);
							},
								{ sc.x, sc.y, sc.z, 1.0f },
								rightScroll.content,
								true,
								true
							);
						}
						ry += 26.0f;
					}
					else if (ev.type == AnimationEventType::SpawnPrefab)
					{
						UI::CreateButton(
							{ { ex, ry }, { 24_px, 24_px } },
							"<",
							[clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = EditorUI::CycleAssetKey(AssetType::Prefab, e.assetKey, -1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						},
							EditorTheme::ButtonIdle,
							rightScroll.content,
							true,
							true
						);

						Entity pLbl = UI::CreateText({ { ex + 28.0f, ry }, { ew - 56.0f, 24_px } }, EditorUI::ShortAssetLabel(ev.assetKey), 11_px, false, true, EditorTheme::TextPrimary, rightScroll.content);
						pLbl.GetComponent<UIText>().verticalCenter = true;
						pLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
						pLbl.AddComponent<UIIgnoreHitTest>();

						UI::CreateButton(
							{ { ex + ew - 24.0f, ry }, { 24_px, 24_px } },
							">",
							[clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = EditorUI::CycleAssetKey(AssetType::Prefab, e.assetKey, 1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						},
							EditorTheme::ButtonIdle,
							rightScroll.content,
							true,
							true
						);
						ry += 28.0f;

						F32 hW = (ew - 8.0f) * 0.5f;
						UI::CreateFloatInput({ { ex, ry }, { hW, 22_px } }, ev.offset.x, 1, "", [clipIdx, ei](F32 v) {
							editingAnimator.clips[clipIdx].events[ei].offset.x = v;
						}, rightScroll.content, "Offset X", 0.5f, true);

						UI::CreateFloatInput({ { ex + hW + 8.0f, ry }, { hW, 22_px } }, ev.offset.y, 1, "", [clipIdx, ei](F32 v) {
							editingAnimator.clips[clipIdx].events[ei].offset.y = v;
						}, rightScroll.content, "Offset Y", 0.5f, true);
						ry += 28.0f;
					}
					else
					{
						F32 cW = (ew - 8.0f) / 3.0f;
						Entity evNameIn = UI::CreateTextInput({ { ex, ry }, { cW, 22_px } }, [clipIdx, ei](const String& txt) {
							editingAnimator.clips[clipIdx].events[ei].name = txt;
						}, {}, rightScroll.content, true);
						UI::SetTextInputText(evNameIn, ev.name, "Event Name");

						Entity evStrIn = UI::CreateTextInput({ { ex + cW + 4.0f, ry }, { cW, 22_px } }, [clipIdx, ei](const String& txt) {
							editingAnimator.clips[clipIdx].events[ei].stringParam = txt;
						}, {}, rightScroll.content, true);
						UI::SetTextInputText(evStrIn, ev.stringParam, "String Arg");

						UI::CreateFloatInput({ { ex + (cW + 4.0f) * 2.0f, ry }, { cW, 22_px } }, ev.floatParam, 2, "", [clipIdx, ei](F32 v) {
							editingAnimator.clips[clipIdx].events[ei].floatParam = v;
						}, rightScroll.content, "Float Arg", 0.1f, true);
						ry += 28.0f;
					}
					ry += 4.0f;
				}

				if (shownEvs == 0)
				{
					UI::CreateText({ { rPad, ry }, { rW, 20_px } }, "No events on this frame yet.", 11_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
					ry += 24.0f;
				}
			}

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, EditorTheme::BorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } },
				String(FORMAT, "PROPERTY TRACKS (", clip.propertyTracks.Size(), ") - Animate any component parameter"),
				11_px, false, false, EditorTheme::AccentBlue, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 20.0f;

			Vector<String> compNames = GetAnimatableComponentNames();
			if (!compNames.Empty())
			{
				bool compValid = false;
				for (const String& cn : compNames) { if (cn == animNewTrackComp) { compValid = true; break; } }
				if (!compValid) { animNewTrackComp = compNames[0]; }
			}
			Vector<FieldDesc> compFields = GetAnimatableFields(animNewTrackComp);
			if (!compFields.Empty())
			{
				bool fieldValid = false;
				for (const FieldDesc& fd : compFields) { if (fd.name == animNewTrackField) { fieldValid = true; break; } }
				if (!fieldValid) { animNewTrackField = compFields[0].name; }
			}

			const F32 halfW = (rW - 8.0f) * 0.5f;
			UI::CreateButton(
				{ { rPad, ry }, { 22_px, 24_px } },
				"<",
				[]() {
				Vector<String> cns = GetAnimatableComponentNames();
				if (cns.Empty()) { return; }
				I32 idx = 0;
				for (I32 i = 0; i < (I32)cns.Size(); ++i) { if (cns[i] == animNewTrackComp) { idx = i; break; } }
				animNewTrackComp = cns[(idx - 1 + (I32)cns.Size()) % (I32)cns.Size()];
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				animNewTrackField = fds.Empty() ? String() : fds[0].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);

			Entity cLbl = UI::CreateText({ { rPad + 24.0f, ry }, { halfW - 48.0f, 24_px } }, animNewTrackComp, 11_px, false, true, EditorTheme::TextPrimary, rightScroll.content);
			cLbl.GetComponent<UIText>().verticalCenter = true;
			cLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			cLbl.AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { rPad + halfW - 22.0f, ry }, { 22_px, 24_px } },
				">",
				[]() {
				Vector<String> cns = GetAnimatableComponentNames();
				if (cns.Empty()) { return; }
				I32 idx = -1;
				for (I32 i = 0; i < (I32)cns.Size(); ++i) { if (cns[i] == animNewTrackComp) { idx = i; break; } }
				animNewTrackComp = cns[(idx + 1) % (I32)cns.Size()];
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				animNewTrackField = fds.Empty() ? String() : fds[0].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);

			const F32 fStartX = rPad + halfW + 8.0f;
			UI::CreateButton(
				{ { fStartX, ry }, { 22_px, 24_px } },
				"<",
				[]() {
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				if (fds.Empty()) { return; }
				I32 idx = 0;
				for (I32 i = 0; i < (I32)fds.Size(); ++i) { if (fds[i].name == animNewTrackField) { idx = i; break; } }
				animNewTrackField = fds[(idx - 1 + (I32)fds.Size()) % (I32)fds.Size()].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);

			String fieldDisplay = animNewTrackField;
			for (const FieldDesc& fd : compFields) { if (fd.name == animNewTrackField) { fieldDisplay = fd.displayName; break; } }
			Entity fLbl = UI::CreateText({ { fStartX + 24.0f, ry }, { halfW - 48.0f, 24_px } }, fieldDisplay, 11_px, false, true, EditorTheme::TextPrimary, rightScroll.content);
			fLbl.GetComponent<UIText>().verticalCenter = true;
			fLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			fLbl.AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { fStartX + halfW - 22.0f, ry }, { 22_px, 24_px } },
				">",
				[]() {
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				if (fds.Empty()) { return; }
				I32 idx = -1;
				for (I32 i = 0; i < (I32)fds.Size(); ++i) { if (fds[i].name == animNewTrackField) { idx = i; break; } }
				animNewTrackField = fds[(idx + 1) % (I32)fds.Size()].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);
			ry += 28.0f;

			UI::CreateButton(
				{ { rPad, ry }, { rW, 24_px } },
				"+ Add Property Track",
				[clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size() || animNewTrackComp.Empty() || animNewTrackField.Empty()) { return; }
				AnimationPropertyTrack tr{};
				tr.componentName = animNewTrackComp;
				tr.fieldName = animNewTrackField;
				tr.curveMode = AnimCurveMode::Smooth;
				tr.relative = false;
				Vector4 defV = GetDefaultFieldVec4(tr.componentName, tr.fieldName);
				tr.keyframes.Push({ 0.0f, defV, {} });
				tr.keyframes.Push({ 0.5f, defV, {} });
				editingAnimator.clips[clipIdx].propertyTracks.Push(Move(tr));
				animatorEditorDirty = true;
			},
				EditorTheme::PlayActive,
				rightScroll.content,
				true,
				true
			);
			ry += 30.0f;

			for (U32 ti = 0; ti < static_cast<U32>(clip.propertyTracks.Size()); ++ti)
			{
				AnimationPropertyTrack& tr = clip.propertyTracks[ti];
				FieldDesc fDesc{};
				const bool hasMeta = FindAnimFieldDesc(tr.componentName, tr.fieldName, fDesc);
				const FieldType fType = hasMeta ? fDesc.type : FieldType::F32;

				Entity trHdr = UI::CreatePanel({ { rPad, ry }, { rW, 24_px } }, EditorTheme::SurfaceAlt, rightScroll.content);
				UI::SetBorder(trHdr, 1.0f, EditorTheme::AccentBlue, 3.0f);

				Entity trTitle = UI::CreateText({ { 6_px, 0_px }, { Math::Max(60.0f, rW - 196.0f), 24_px } },
					String(FORMAT, tr.componentName, ".", tr.fieldName), 11_px, false, true, EditorTheme::TextPrimary, trHdr);
				trTitle.GetComponent<UIText>().verticalCenter = true;
				trTitle.AddComponent<UIIgnoreHitTest>();

				UI::CreateButton(
					{ { rW - 186.0f, 2_px }, { 52_px, 20_px } },
					CurveModeLabel(tr.curveMode),
					[clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						AnimationPropertyTrack& t = editingAnimator.clips[clipIdx].propertyTracks[ti];
						t.curveMode = static_cast<AnimCurveMode>((static_cast<U8>(t.curveMode) + 1) % 3);
						animatorEditorDirty = true;
					}
				},
					EditorTheme::ButtonIdle,
					trHdr,
					true,
					true
				);

				UI::CreateButton(
					{ { rW - 130.0f, 2_px }, { 36_px, 20_px } },
					tr.relative ? "Rel" : "Abs",
					[clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						AnimationPropertyTrack& t = editingAnimator.clips[clipIdx].propertyTracks[ti];
						t.relative = !t.relative;
						animatorEditorDirty = true;
					}
				},
					tr.relative ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
					trHdr,
					true,
					true
				);

				UI::CreateButton(
					{ { rW - 90.0f, 2_px }, { 62_px, 20_px } },
					"+ Key",
					[clipIdx, ti]() {
					if (clipIdx >= (I32)editingAnimator.clips.Size() || ti >= editingAnimator.clips[clipIdx].propertyTracks.Size()) { return; }
					AnimationClip& c = editingAnimator.clips[clipIdx];
					AnimationPropertyTrack& t = c.propertyTracks[ti];
					F32 newTime = 0.0f;
					if (!c.frames.Empty())
					{
						newTime = c.FrameStartNormalized(static_cast<U32>(Math::Clamp(editingAnimFrameIndex, 0, (I32)c.frames.Size() - 1)));
					}
					else if (!t.keyframes.Empty())
					{
						newTime = Math::Clamp(t.keyframes.Back().time + 0.25f, 0.0f, 1.0f);
					}
					AnimationPropertyKeyframe kf{};
					kf.time = newTime;
					kf.value = t.keyframes.Empty()
						? (t.relative ? Vector4(0.0f) : GetDefaultFieldVec4(t.componentName, t.fieldName))
						: t.Evaluate(newTime, c.loop, &kf.stringValue);
					t.keyframes.Push(Move(kf));
					t.SortKeyframes();
					animatorEditorDirty = true;
				},
					EditorTheme::PlayActive,
					trHdr,
					true,
					true
				);

				UI::CreateButton(
					{ { rW - 24.0f, 2_px }, { 22_px, 20_px } },
					"x",
					[clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						editingAnimator.clips[clipIdx].propertyTracks.Remove(ti);
						animatorEditorDirty = true;
					}
				},
					{ 0.36f, 0.20f, 0.22f, 1.0f },
					trHdr,
					true,
					true
				);
				ry += 28.0f;

				const F32 kx = rPad + 6.0f;
				const F32 kw = rW - 12.0f;

				{
					const F32 nhW = (kw - 8.0f) * 0.5f;
					Entity nAmpLbl = UI::CreateText({ { kx, ry }, { 64_px, 22_px } }, "Noise Amp:", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content);
					nAmpLbl.GetComponent<UIText>().verticalCenter = true;
					nAmpLbl.AddComponent<UIIgnoreHitTest>();

					UI::CreateFloatInput({ { kx + 66.0f, ry }, { Math::Max(40.0f, nhW - 66.0f), 22_px } }, tr.noiseAmplitude, 2, "", [clipIdx, ti](F32 v) {
						if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].noiseAmplitude = Math::Max(0.0f, v);
						}
					}, rightScroll.content, "", 0.05f, true);

					Entity nFreqLbl = UI::CreateText({ { kx + nhW + 8.0f, ry }, { 60_px, 22_px } }, "Noise Hz:", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content);
					nFreqLbl.GetComponent<UIText>().verticalCenter = true;
					nFreqLbl.AddComponent<UIIgnoreHitTest>();

					UI::CreateFloatInput({ { kx + nhW + 70.0f, ry }, { Math::Max(40.0f, nhW - 62.0f), 22_px } }, tr.noiseFrequency, 1, "", [clipIdx, ti](F32 v) {
						if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].noiseFrequency = Math::Clamp(v, 0.05f, 60.0f);
						}
					}, rightScroll.content, "", 0.1f, true);
					ry += 26.0f;
				}

				for (U32 ki = 0; ki < static_cast<U32>(tr.keyframes.Size()); ++ki)
				{
					AnimationPropertyKeyframe& kf = tr.keyframes[ki];

					Entity tLbl = UI::CreateText({ { kx, ry }, { 16_px, 22_px } }, "t:", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content);
					tLbl.GetComponent<UIText>().verticalCenter = true;
					tLbl.AddComponent<UIIgnoreHitTest>();

					Entity tIn = UI::CreateTextInput({ { kx + 18.0f, ry }, { 46_px, 22_px } },
						[clipIdx, ti, ki](const String& txt) {
							F32 v = 0.0f;
							if (clipIdx < (I32)editingAnimator.clips.Size() &&
								ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
								ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size() &&
								UI::TryParseFloat(txt, v))
							{
								editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].time = Math::Clamp(v, 0.0f, 1.0f);
							}
						},
						[clipIdx, ti](const String&) {
							if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
							{
								editingAnimator.clips[clipIdx].propertyTracks[ti].SortKeyframes();
								animatorEditorDirty = true;
							}
						},
						rightScroll.content, true
					);
					Registry::GetComponent<UITextInput>(tIn.Id()).type = UITextInput::InputType::Float;
					UI::SetTextInputText(tIn, UI::FormatFloat(kf.time, 2));

					const F32 valX = kx + 70.0f;
					const F32 valW = Math::Max(60.0f, kw - 96.0f);

					const FieldTypeTraits fTraits = GetFieldTypeTraits(fType);
					if (fType == FieldType::Bool)
					{
						bool curB = (kf.value.x >= 0.5f);
						UI::CreateButton({ { valX, ry }, { 70_px, 22_px } }, curB ? "TRUE" : "FALSE", [clipIdx, ti, ki]() {
							AnimationPropertyKeyframe& k = editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki];
							k.value.x = (k.value.x >= 0.5f) ? 0.0f : 1.0f;
							animatorEditorDirty = true;
						}, curB ? EditorTheme::PlayActive : EditorTheme::ButtonIdle, rightScroll.content, true, true);
					}
					else if (fType == FieldType::String || fTraits.isAsset)
					{
						Entity sIn = UI::CreateTextInput({ { valX, ry }, { valW, 22_px } }, [clipIdx, ti, ki](const String& txt) {
							if (clipIdx < (I32)editingAnimator.clips.Size() &&
								ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
								ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size())
							{
								editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].stringValue = txt;
							}
						}, {}, rightScroll.content, true);
						UI::SetTextInputText(sIn, kf.stringValue, "Value / Asset Key");
					}
					else if (fTraits.isColor)
					{
						const bool hasAlpha = (fType == FieldType::Color4);
						const Color initCol{
							Math::Clamp(kf.value.x, 0.0f, 1.0f),
							Math::Clamp(kf.value.y, 0.0f, 1.0f),
							Math::Clamp(kf.value.z, 0.0f, 1.0f),
							hasAlpha ? Math::Clamp(kf.value.w, 0.0f, 1.0f) : 1.0f
						};
						UI::CreateColorPicker({ { valX, ry }, { valW, 22_px } }, initCol, hasAlpha, [clipIdx, ti, ki, hasAlpha](const Color& c) {
							if (clipIdx < (I32)editingAnimator.clips.Size() &&
								ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
								ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size())
							{
								editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].value = { c.r, c.g, c.b, hasAlpha ? c.a : 1.0f };
							}
						}, rightScroll.content, true, true);
					}
					else
					{
						const U32 comps = fTraits.componentCount;
						const bool isInt = fTraits.isInteger;
						const F32 elemW = (valW - 4.0f * (F32)(comps - 1)) / (F32)comps;
						for (U32 ci = 0; ci < comps; ++ci)
						{
							Entity nIn = UI::CreateTextInput({ { valX + ci * (elemW + 4.0f), ry }, { elemW, 22_px } }, [clipIdx, ti, ki, ci](const String& txt) {
								F32 v = 0.0f;
								if (clipIdx < (I32)editingAnimator.clips.Size() &&
									ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
									ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size() &&
									UI::TryParseFloat(txt, v))
								{
									editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].value[ci] = v;
								}
							}, {}, rightScroll.content, true);
							Registry::GetComponent<UITextInput>(nIn.Id()).type = isInt
								? UITextInput::InputType::Integer
								: UITextInput::InputType::Float;
							UI::SetTextInputText(nIn, UI::FormatFloat(kf.value[ci], isInt ? 0 : 2));
						}
					}

					UI::CreateButton(
						{ { kx + kw - 22.0f, ry }, { 22_px, 22_px } },
						"x",
						[clipIdx, ti, ki]() {
						if (clipIdx < (I32)editingAnimator.clips.Size() &&
							ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
							ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size())
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Remove(ki);
							animatorEditorDirty = true;
						}
					},
						{ 0.36f, 0.20f, 0.22f, 1.0f },
						rightScroll.content,
						true,
						true
					);
					ry += 26.0f;
				}
				ry += 6.0f;
			}

			if (clip.propertyTracks.Empty())
			{
				UI::CreateText({ { rPad, ry }, { rW, 20_px } }, "No property tracks yet. Add one above to animate lights, color, transform, etc.", 11_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 24.0f;
			}
		}
	}
	else
	{
		if (editingAnimator.states.Empty()) { editingAnimStateIndex = -1; }
		else { editingAnimStateIndex = Math::Clamp(editingAnimStateIndex, 0, (I32)editingAnimator.states.Size() - 1); }

		UI::CreateText({ { lPad, ly }, { lW, 16_px } }, String(FORMAT, "PARAMETERS (", editingAnimator.parameters.Size(), ") - Test live below"), 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		ly += 19.0f;

		const F32 pBtnW = (lW - 12.0f) * 0.25f;
		auto MakeAddParamBtn = [&](U32 idx, const char* lbl, AnimParamType pt) {
			UI::CreateButton(
				{ { lPad + (pBtnW + 4.0f) * (F32)idx, ly }, { pBtnW, 22_px } },
				lbl,
				[pt]() {
				AnimParameterDef pd{};
				pd.name = String(FORMAT, "Param", editingAnimator.parameters.Size() + 1);
				pd.type = pt;
				editingAnimator.parameters.Push(Move(pd));
				ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				leftScroll.content,
				true,
				true
			);
		};
		MakeAddParamBtn(0, "+ Bool", AnimParamType::Bool);
		MakeAddParamBtn(1, "+ Float", AnimParamType::Float);
		MakeAddParamBtn(2, "+ Int", AnimParamType::Int);
		MakeAddParamBtn(3, "+ Trig", AnimParamType::Trigger);
		ly += 28.0f;

		for (U32 pi = 0; pi < static_cast<U32>(editingAnimator.parameters.Size()); ++pi)
		{
			AnimParameterDef& pd = editingAnimator.parameters[pi];
			String pNameCopy = pd.name;

			Entity typeTag = UI::CreateText({ { lPad, ly }, { 34_px, 24_px } }, ParamTypeLabel(pd.type), 10_px, false, true, EditorTheme::AccentBlue, leftScroll.content);
			typeTag.GetComponent<UIText>().verticalCenter = true;
			typeTag.AddComponent<UIIgnoreHitTest>();

			F32 nameW = Math::Max(60.0f, lW - 134.0f);
			Entity pNameIn = UI::CreateTextInput({ { lPad + 36.0f, ly }, { nameW, 24_px } }, [pi](const String& newN) {
				if (pi < editingAnimator.parameters.Size())
				{
					String oldN = editingAnimator.parameters[pi].name;
					editingAnimator.parameters[pi].name = newN;
					for (AnimTransition& tr : editingAnimator.transitions)
					{
						for (AnimCondition& c : tr.conditions)
						{
							if (c.paramName == oldN) { c.paramName = newN; }
						}
					}
					if (AnimParamValue* existing = animSimParams.Get(oldN))
					{
						AnimParamValue copy = *existing;
						animSimParams.Remove(oldN);
						animSimParams[newN] = copy;
					}
				}
			}, {}, leftScroll.content, true);
			UI::SetTextInputText(pNameIn, pd.name);

			F32 ctrlX = lPad + 40.0f + nameW;
			if (pd.type == AnimParamType::Bool)
			{
				bool curB = animSimParams.Contains(pd.name) ? animSimParams[pd.name].boolVal : pd.defaultBool;
				UI::CreateButton(
					{ { ctrlX, ly }, { 64_px, 24_px } },
					curB ? "TRUE" : "FALSE",
					[pNameCopy]() {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Bool;
					pv.boolVal = !pv.boolVal;
					animatorEditorDirty = true;
				},
					curB ? EditorTheme::PlayActive : EditorTheme::ButtonIdle,
					leftScroll.content,
					true,
					true
				);
			}
			else if (pd.type == AnimParamType::Trigger)
			{
				UI::CreateButton(
					{ { ctrlX, ly }, { 64_px, 24_px } },
					"Fire",
					[pNameCopy]() {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Trigger;
					pv.boolVal = true;
				},
					EditorTheme::EventBadge,
					leftScroll.content,
					true,
					true
				);
			}
			else if (pd.type == AnimParamType::Float)
			{
				F32 curF = animSimParams.Contains(pd.name) ? animSimParams[pd.name].floatVal : pd.defaultFloat;
				UI::CreateFloatInput({ { ctrlX, ly }, { 64_px, 24_px } }, curF, 1, "", [pNameCopy](F32 v) {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Float;
					pv.floatVal = v;
				}, leftScroll.content, "", 0.1f, true);
			}
			else
			{
				I32 curI = animSimParams.Contains(pd.name) ? animSimParams[pd.name].intVal : pd.defaultInt;
				UI::CreateIntInput({ { ctrlX, ly }, { 64_px, 24_px } }, curI, "", [pNameCopy](I32 v) {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Int;
					pv.intVal = v;
				}, leftScroll.content, "", true);
			}

			UI::CreateButton(
				{ { lPad + lW - 22.0f, ly }, { 22_px, 24_px } },
				"x",
				[pi]() {
				if (pi < editingAnimator.parameters.Size())
				{
					editingAnimator.parameters.Remove(pi);
					animatorEditorDirty = true;
				}
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				leftScroll.content,
				true,
				true
			);
			ly += 28.0f;
		}

		UI::CreatePanel({ { lPad, ly + 2.0f }, { lW, 1_px } }, EditorTheme::BorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		ly += 10.0f;

		UI::CreateText({ { lPad, ly }, { lW - 72.0f, 22_px } }, String(FORMAT, "STATES (", editingAnimator.states.Size(), ")"), 11_px, false, false, EditorTheme::TextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		UI::CreateButton(
			{ { lPad + lW - 68.0f, ly }, { 68_px, 22_px } },
			"+ State",
			[]() {
			AnimState st{};
			st.name = String(FORMAT, "State", editingAnimator.states.Size() + 1);
			st.clipName = editingAnimator.clips.Empty() ? String() : editingAnimator.clips[0].name;
			editingAnimator.states.Push(Move(st));
			editingAnimStateIndex = static_cast<I32>(editingAnimator.states.Size() - 1);
			if (editingAnimator.entryState.Empty()) { editingAnimator.entryState = editingAnimator.states.Back().name; }
			animatorEditorDirty = true;
		},
			EditorTheme::PlayActive,
			leftScroll.content,
			true,
			true
		);
		ly += 26.0f;

		for (U32 si = 0; si < static_cast<U32>(editingAnimator.states.Size()); ++si)
		{
			const AnimState& st = editingAnimator.states[si];
			const bool isSel = ((I32)si == editingAnimStateIndex);
			const bool isEntry = (st.name == editingAnimator.entryState);

			Button sBtn = UI::CreateButton(
				{ { lPad, ly }, { lW - 26.0f, 26_px } },
				"",
				[si]() {
				editingAnimStateIndex = (I32)si;
				animatorEditorDirty = true;
			},
				isSel ? EditorTheme::ButtonActive : EditorTheme::SurfaceAlt,
				leftScroll.content,
				true,
				true
			);
			UI::SetBorder(sBtn.entity, isSel ? 1.5f : 1.0f, isSel ? EditorTheme::SelectionGold : (isEntry ? EditorTheme::AccentGreen : EditorTheme::BorderSubtle), 3.0f);

			String sLbl = (isEntry ? "[ENTRY] " : "") + st.name + "  ->  " + st.clipName;
			Entity sTxt = UI::CreateText({ { 6_px, 0_px }, { lW - 38.0f, 26_px } }, sLbl, 11_px, false, true, EditorTheme::TextPrimary, sBtn.entity);
			sTxt.GetComponent<UIText>().verticalCenter = true;
			sTxt.AddComponent<UIIgnoreHitTest>();


			UI::CreateButton(
				{ { lPad + lW - 22.0f, ly + 1.0f }, { 22_px, 24_px } },
				"x",
				[si]() {
				if (si < editingAnimator.states.Size() && editingAnimator.states.Size() > 1)
				{
					String removedName = editingAnimator.states[si].name;
					editingAnimator.states.Remove(si);
					editingAnimator.transitions.RemoveAll([&removedName](const AnimTransition& t) {
						return t.fromState == removedName || t.toState == removedName;
					});
					if (editingAnimator.entryState == removedName)
					{
						editingAnimator.entryState = editingAnimator.states[0].name;
					}
					editingAnimStateIndex = Math::Clamp(editingAnimStateIndex, 0, (I32)editingAnimator.states.Size() - 1);
					animatorEditorDirty = true;
				}
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				leftScroll.content,
				true,
				true
			);
			ly += 30.0f;
		}

		if (editingAnimStateIndex >= 0 && editingAnimStateIndex < (I32)editingAnimator.states.Size())
		{
			AnimState& st = editingAnimator.states[editingAnimStateIndex];
			const I32 stIdx = editingAnimStateIndex;
			const String curStName = st.name;

			UI::CreateText({ { rPad, ry }, { rW - 104.0f, 22_px } }, String("SELECTED STATE: ") + st.name, 12_px, false, true, EditorTheme::TextPrimary, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateButton(
				{ { rPad + rW - 100.0f, ry }, { 100_px, 22_px } },
				(editingAnimator.entryState == st.name) ? "Entry State" : "Set as Entry",
				[stIdx]() {
				if (stIdx < (I32)editingAnimator.states.Size())
				{
					editingAnimator.entryState = editingAnimator.states[stIdx].name;
					animatorEditorDirty = true;
				}
			},
				(editingAnimator.entryState == st.name) ? EditorTheme::PlayActive : EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);
			ry += 28.0f;

			const F32 halfR = (rW - 8.0f) * 0.5f;
			UI::CreateText({ { rPad, ry }, { halfR, 14_px } }, "State Name", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { rPad + halfR + 8.0f, ry }, { halfR, 14_px } }, "Speed Multiplier", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 15.0f;

			Entity stNameIn = UI::CreateTextInput({ { rPad, ry }, { halfR, 24_px } }, [stIdx](const String& newN) {
				if (stIdx < (I32)editingAnimator.states.Size())
				{
					String oldN = editingAnimator.states[stIdx].name;
					editingAnimator.states[stIdx].name = newN;
					if (editingAnimator.entryState == oldN) { editingAnimator.entryState = newN; }
					for (AnimTransition& tr : editingAnimator.transitions)
					{
						if (tr.fromState == oldN) { tr.fromState = newN; }
						if (tr.toState == oldN) { tr.toState = newN; }
					}
					if (animSimState == oldN) { animSimState = newN; }
				}
			}, {}, rightScroll.content, true);
			UI::SetTextInputText(stNameIn, st.name);

			UI::CreateFloatInput({ { rPad + halfR + 8.0f, ry }, { halfR, 24_px } }, st.speed, 2, "", [stIdx](F32 v) {
				if (stIdx < (I32)editingAnimator.states.Size())
				{
					editingAnimator.states[stIdx].speed = Math::Clamp(v, 0.0f, 10.0f);
				}
			}, rightScroll.content, "", 0.05f, true);
			ry += 30.0f;

			UI::CreateText({ { rPad, ry }, { rW, 14_px } }, "Assigned Clip", 10_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 15.0f;

			UI::CreateButton(
				{ { rPad, ry }, { 24_px, 24_px } },
				"<",
				[stIdx]() {
				if (stIdx >= (I32)editingAnimator.states.Size() || editingAnimator.clips.Empty()) { return; }
				AnimState& s = editingAnimator.states[stIdx];
				I32 idx = 0;
				for (I32 i = 0; i < (I32)editingAnimator.clips.Size(); ++i) { if (editingAnimator.clips[i].name == s.clipName) { idx = i; break; } }
				idx = (idx - 1 + (I32)editingAnimator.clips.Size()) % (I32)editingAnimator.clips.Size();
				s.clipName = editingAnimator.clips[idx].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);

			Entity cLbl = UI::CreateText({ { rPad + 28.0f, ry }, { rW - 56.0f, 24_px } }, st.clipName.Empty() ? "(None)" : st.clipName, 11_px, false, true, EditorTheme::TextPrimary, rightScroll.content);
			cLbl.GetComponent<UIText>().verticalCenter = true;
			cLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			cLbl.AddComponent<UIIgnoreHitTest>();

			UI::CreateButton(
				{ { rPad + rW - 24.0f, ry }, { 24_px, 24_px } },
				">",
				[stIdx]() {
				if (stIdx >= (I32)editingAnimator.states.Size() || editingAnimator.clips.Empty()) { return; }
				AnimState& s = editingAnimator.states[stIdx];
				I32 idx = -1;
				for (I32 i = 0; i < (I32)editingAnimator.clips.Size(); ++i) { if (editingAnimator.clips[i].name == s.clipName) { idx = i; break; } }
				idx = (idx + 1) % (I32)editingAnimator.clips.Size();
				s.clipName = editingAnimator.clips[idx].name;
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonIdle,
				rightScroll.content,
				true,
				true
			);
			ry += 32.0f;

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, EditorTheme::BorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "TRANSITIONS FROM '", curStName, "' & ANY STATE (*)"), 11_px, false, true, EditorTheme::AccentBlue, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 20.0f;

			UI::CreateButton(
				{ { rPad, ry }, { halfR, 24_px } },
				"+ Transition from State",
				[curStName]() {
				if (editingAnimator.states.Empty()) { return; }
				AnimTransition tr{};
				tr.fromState = curStName;
				tr.toState = editingAnimator.states[0].name;
				for (const AnimState& s : editingAnimator.states) { if (s.name != curStName) { tr.toState = s.name; break; } }
				editingAnimator.transitions.Push(Move(tr));
				animatorEditorDirty = true;
			},
				EditorTheme::PlayActive,
				rightScroll.content,
				true,
				true
			);

			UI::CreateButton(
				{ { rPad + halfR + 8.0f, ry }, { halfR, 24_px } },
				"+ From Any State (*)",
				[curStName]() {
				if (editingAnimator.states.Empty()) { return; }
				AnimTransition tr{};
				tr.fromState = "*";
				tr.toState = curStName;
				editingAnimator.transitions.Push(Move(tr));
				animatorEditorDirty = true;
			},
				EditorTheme::ButtonActive,
				rightScroll.content,
				true,
				true
			);
			ry += 30.0f;

			U32 shownTr = 0;
			for (U32 ti = 0; ti < static_cast<U32>(editingAnimator.transitions.Size()); ++ti)
			{
				AnimTransition& tr = editingAnimator.transitions[ti];
				if (tr.fromState != curStName && tr.fromState != "*") { continue; }
				++shownTr;

				const bool isAny = (tr.fromState == "*");
				Entity trHdr = UI::CreatePanel({ { rPad, ry }, { rW, 26_px } }, EditorTheme::SurfaceAlt, rightScroll.content);
				UI::SetBorder(trHdr, 1.0f, isAny ? EditorTheme::EventBadge : EditorTheme::AccentBlue, 3.0f);

				Entity fromLbl = UI::CreateText({ { 6_px, 0_px }, { 100_px, 26_px } }, isAny ? "Any (*) ->" : (tr.fromState + " ->"), 11_px, false, true, isAny ? EditorTheme::EventBadge : EditorTheme::TextMuted, trHdr);
				fromLbl.GetComponent<UIText>().verticalCenter = true;
				fromLbl.AddComponent<UIIgnoreHitTest>();

				UI::CreateButton(
					{ { 108_px, 2_px }, { 22_px, 22_px } },
					"<",
					[ti]() {
					if (editingAnimator.states.Empty()) { return; }
					AnimTransition& t = editingAnimator.transitions[ti];
					I32 idx = 0;
					for (I32 i = 0; i < (I32)editingAnimator.states.Size(); ++i) { if (editingAnimator.states[i].name == t.toState) { idx = i; break; } }
					idx = (idx - 1 + (I32)editingAnimator.states.Size()) % (I32)editingAnimator.states.Size();
					t.toState = editingAnimator.states[idx].name;
					animatorEditorDirty = true;
				},
					EditorTheme::ButtonIdle,
					trHdr,
					true,
					true
				);

				Entity toLbl = UI::CreateText({ { 132_px, 0_px }, { Math::Max(40.0f, rW - 186.0f), 26_px } }, tr.toState, 11_px, false, true, EditorTheme::TextPrimary, trHdr);
				toLbl.GetComponent<UIText>().verticalCenter = true;
				toLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
				toLbl.AddComponent<UIIgnoreHitTest>();

				UI::CreateButton(
					{ { rW - 50.0f, 2_px }, { 22_px, 22_px } },
					">",
					[ti]() {
					if (editingAnimator.states.Empty()) { return; }
					AnimTransition& t = editingAnimator.transitions[ti];
					I32 idx = -1;
					for (I32 i = 0; i < (I32)editingAnimator.states.Size(); ++i) { if (editingAnimator.states[i].name == t.toState) { idx = i; break; } }
					idx = (idx + 1) % (I32)editingAnimator.states.Size();
					t.toState = editingAnimator.states[idx].name;
					animatorEditorDirty = true;
				},
					EditorTheme::ButtonIdle,
					trHdr,
					true,
					true
				);

				UI::CreateButton(
					{ { rW - 24.0f, 2_px }, { 22_px, 22_px } },
					"x",
					[ti]() {
					if (ti < editingAnimator.transitions.Size())
					{
						editingAnimator.transitions.Remove(ti);
						animatorEditorDirty = true;
					}
				},
					{ 0.36f, 0.20f, 0.22f, 1.0f },
					trHdr,
					true,
					true
				);
				ry += 30.0f;

				const F32 tx = rPad + 6.0f;
				const F32 tw = rW - 12.0f;
				UI::CreateCheckbox({ { tx, ry + 2.0f }, { 16_px, 16_px } }, "Has Exit Time", tr.hasExitTime, [ti](bool checked) {
					if (ti < editingAnimator.transitions.Size())
					{
						editingAnimator.transitions[ti].hasExitTime = checked;
						animatorEditorDirty = true;
					}
				}, rightScroll.content, true);

				if (tr.hasExitTime)
				{
					UI::CreateFloatInput({ { tx + 118.0f, ry }, { 56_px, 22_px } }, tr.exitTime, 2, "", [ti](F32 v) {
						if (ti < editingAnimator.transitions.Size())
						{
							editingAnimator.transitions[ti].exitTime = Math::Clamp(v, 0.0f, 1.0f);
						}
					}, rightScroll.content, "", 0.05f, true);
				}

				UI::CreateButton(
					{ { tx + tw - 96.0f, ry }, { 96_px, 22_px } },
					"+ Condition",
					[ti]() {
					if (editingAnimator.parameters.Empty())
					{
						SetStatusToast("Add a Parameter on the left first before adding conditions.", true);
						return;
					}
					AnimCondition c{};
					const AnimParameterDef& p0 = editingAnimator.parameters[0];
					c.paramName = p0.name;
					c.op = (p0.type == AnimParamType::Trigger) ? AnimCompareOp::TriggerSet : AnimCompareOp::Equals;
					c.boolValue = true;
					editingAnimator.transitions[ti].conditions.Push(Move(c));
					animatorEditorDirty = true;
				},
					EditorTheme::ButtonIdle,
					rightScroll.content,
					true,
					true
				);
				ry += 26.0f;

				for (U32 ci = 0; ci < static_cast<U32>(tr.conditions.Size()); ++ci)
				{
					AnimCondition& cond = tr.conditions[ci];
					const AnimParameterDef* pDef = editingAnimator.FindParameter(cond.paramName);
					const AnimParamType pType = pDef ? pDef->type : AnimParamType::Bool;

					const F32 pColW = Math::Max(80.0f, tw - 178.0f);
					Button pPick = UI::CreateButton(
						{ { tx, ry }, { pColW, 22_px } },
						cond.paramName.Empty() ? "(Param)" : cond.paramName,
						[ti, ci]() {
						if (editingAnimator.parameters.Empty()) { return; }
						AnimCondition& c = editingAnimator.transitions[ti].conditions[ci];
						I32 idx = -1;
						for (I32 i = 0; i < (I32)editingAnimator.parameters.Size(); ++i)
						{
							if (editingAnimator.parameters[i].name == c.paramName) { idx = i; break; }
						}
						idx = (idx + 1) % (I32)editingAnimator.parameters.Size();
						c.paramName = editingAnimator.parameters[idx].name;
						AnimParamType nt = editingAnimator.parameters[idx].type;
						c.op = (nt == AnimParamType::Trigger) ? AnimCompareOp::TriggerSet : ((nt == AnimParamType::Float) ? AnimCompareOp::Greater : AnimCompareOp::Equals);
						animatorEditorDirty = true;
					},
						EditorTheme::SurfaceAlt,
						rightScroll.content,
						true,
						true
					);
					UI::SetBorder(pPick.entity, 1.0f, EditorTheme::BorderSubtle, 3.0f);

					UI::CreateButton(
						{ { tx + pColW + 4.0f, ry }, { 54_px, 22_px } },
						CompareOpLabel(cond.op),
						[ti, ci, pType]() {
						AnimCondition& c = editingAnimator.transitions[ti].conditions[ci];
						c.op = CycleCompareOp(c.op, pType, 1);
						animatorEditorDirty = true;
					},
						EditorTheme::ButtonIdle,
						rightScroll.content,
						true,
						true
					);

					const F32 valX = tx + pColW + 62.0f;
					if (pType == AnimParamType::Trigger)
					{
						Entity tLbl = UI::CreateText({ { valX, ry }, { 88_px, 22_px } }, "(Auto-resets)", 10_px, false, true, EditorTheme::TextMuted, rightScroll.content);
						tLbl.GetComponent<UIText>().verticalCenter = true;
						tLbl.AddComponent<UIIgnoreHitTest>();
					}
					else if (pType == AnimParamType::Bool)
					{
						UI::CreateButton(
							{ { valX, ry }, { 88_px, 22_px } },
							cond.boolValue ? "true" : "false",
							[ti, ci]() {
							editingAnimator.transitions[ti].conditions[ci].boolValue = !editingAnimator.transitions[ti].conditions[ci].boolValue;
							animatorEditorDirty = true;
						},
							cond.boolValue ? EditorTheme::PlayActive : EditorTheme::ButtonIdle,
							rightScroll.content,
							true,
							true
						);
					}
					else if (pType == AnimParamType::Float)
					{
						UI::CreateFloatInput({ { valX, ry }, { 88_px, 22_px } }, cond.floatValue, 2, "", [ti, ci](F32 v) {
							editingAnimator.transitions[ti].conditions[ci].floatValue = v;
						}, rightScroll.content, "", 0.1f, true);
					}
					else
					{
						UI::CreateIntInput({ { valX, ry }, { 88_px, 22_px } }, cond.intValue, "", [ti, ci](I32 v) {
							editingAnimator.transitions[ti].conditions[ci].intValue = v;
						}, rightScroll.content, "", true);
					}

					UI::CreateButton(
						{ { tx + tw - 22.0f, ry }, { 22_px, 22_px } },
						"x",
						[ti, ci]() {
						if (ti < editingAnimator.transitions.Size() && ci < editingAnimator.transitions[ti].conditions.Size())
						{
							editingAnimator.transitions[ti].conditions.Remove(ci);
							animatorEditorDirty = true;
						}
					},
						{ 0.36f, 0.20f, 0.22f, 1.0f },
						rightScroll.content,
						true,
						true
					);

					ry += 26.0f;
				}
				ry += 6.0f;
			}

			if (shownTr == 0)
			{
				UI::CreateText({ { rPad, ry }, { rW, 24_px } }, "No transitions from this state yet.", 11_px, false, false, EditorTheme::TextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 28.0f;
			}
		}
	}

	UI::CreateContainer({ { lPad, ly }, { lW, 12_px } }, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	UI::CreateContainer({ { rPad, ry }, { rW, 12_px } }, rightScroll.content).AddComponent<UIIgnoreHitTest>();

	const F32 footY = cardH - footerH + 6.0f;
	const F32 footBtnW = 136.0f;

	if (editingAnimatorOriginalId != InvalidAssetId)
	{
		UI::CreateButton(
			{ { pad, footY }, { 130_px, 32_px } },
			"Delete Animator",
			[]() {
			if (editingAnimatorOriginalId != InvalidAssetId)
			{
				AnimationManager::DeleteController(editingAnimatorOriginalId);
				SetStatusToast("Deleted animation controller.");
			}
			UI::ClearFocus();
			UI::SetTabHidden(viewportTabBar.root, kTabAnimator, true);
			entityPaletteDirty = true;
		},
			EditorTheme::StopActive,
			animatorEditorCard,
			true,
			true
		);
	}

	UI::CreateButton(
		{ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 32_px } },
		"Save Animator",
		[]() {
		if (!EditorUI::IsValidFileName(editingAnimator.name))
		{
			SetStatusToast("Enter a valid animator name.", true);
			return;
		}
		String virtualPath = "assets://animations/" + editingAnimator.name + ".nhanim";
		if (AnimationManager::Save(editingAnimator, virtualPath))
		{
			AssetId savedId = AssetRegistry::GetIdFromPath(virtualPath);
			if (editingAnimatorOriginalId != InvalidAssetId && editingAnimatorOriginalId != savedId)
			{
				ComponentView<SpriteAnimator> view = Registry::View<SpriteAnimator>();
				for (U32 i = 0; i < view.Size(); ++i)
				{
					U32 id = view.GetEntity(i);
					auto [a] = view.Get(id);
					if (a.controllerId == editingAnimatorOriginalId)
					{
						a.controllerId = savedId;
						a.ResetRuntime();
					}
				}
				AnimationManager::DeleteController(editingAnimatorOriginalId);
			}
			editingAnimatorOriginalId = savedId;
			SetStatusToast("Saved animator '" + editingAnimator.name + "'.");
			entityPaletteDirty = true;
			EditorModalManager::MarkDirty(EditorModalId::PrefabEditor);
			animatorEditorDirty = true;
		}
		else
		{
			SetStatusToast("Failed to save animator file.", true);
		}
	},
		EditorTheme::PlayActive,
		animatorEditorCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - footBtnW, footY }, { footBtnW, 32_px } },
		"Close Tab",
		[]() {
		UI::ClearFocus();
		UI::SetTabHidden(viewportTabBar.root, kTabAnimator, true);
	},
		EditorTheme::ButtonIdle,
		animatorEditorCard,
		true,
		true
	);

	UI::MarkNoSerialization(animatorTabContent, true);
	UpdateAnimatorPreview();
}

