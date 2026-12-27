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

namespace
{
	const Color& ColSurface       = EditorTheme::Surface;
	const Color& ColSurfaceAlt    = EditorTheme::SurfaceAlt;
	const Color& ColBorderSubtle  = EditorTheme::BorderSubtle;
	const Color& ColButtonIdle    = EditorTheme::ButtonIdle;
	const Color& ColButtonActive  = EditorTheme::ButtonActive;
	const Color& ColPlayActive    = EditorTheme::PlayActive;
	const Color& ColStopActive    = EditorTheme::StopActive;
	const Color& ColTextPrimary   = EditorTheme::TextPrimary;
	const Color& ColTextMuted     = EditorTheme::TextMuted;
	const Color& ColSelectionGold = EditorTheme::SelectionGold;
	const Color& ColAccentGreen   = EditorTheme::AccentGreen;
	const Color& ColAccentBlue    = EditorTheme::AccentBlue;
	const Color& ColEventBadge    = EditorTheme::EventBadge;

	inline bool IsValidAnimFileName(StringView name) { return EditorUI::IsValidFileName(name); }
	inline void SetHiddenAnim(Entity entity, bool hidden) { EditorUI::SetHidden(entity, hidden); }
	inline void MarkNoSerAnim(Entity root) { EditorUI::MarkNoSerialization(root); }
	inline void SetBorderAnim(Entity entity, F32 thickness, const Color& color, F32 radius = -1.0f) { EditorUI::SetBorder(entity, thickness, color, radius); }
	inline void SetInputAnim(Entity inputEntity, const String& value, const String& hint = "") { EditorUI::SetInputValue(inputEntity, value, hint); }
	inline String FmtAnimFloat(F32 value, I32 decimals = 1) { return EditorUI::FormatFloat(value, decimals); }
	inline bool TryFloatAnim(const String& s, F32& outVal) { return EditorUI::TryParseFloat(s, outVal); }
	inline String ShortAssetLabel(const String& key) { return EditorUI::ShortAssetLabel(key); }
	inline String CycleAssetKey(AssetType type, const String& currentKey, I32 dir) { return EditorUI::CycleAssetKey(type, currentKey, dir); }

	const char* ParamTypeLabel(AnimParamType t)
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

	const char* CompareOpLabel(AnimCompareOp op)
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

	AnimCompareOp CycleCompareOp(AnimCompareOp cur, AnimParamType pType, I32 dir)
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

	const char* EventTypeLabel(AnimationEventType t)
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

	const char* CurveModeLabel(AnimCurveMode m)
	{
		switch (m)
		{
		case AnimCurveMode::Step:   return "Step";
		case AnimCurveMode::Smooth: return "Smooth";
		case AnimCurveMode::Linear:
		default:                    return "Linear";
		}
	}

	Vector<String> GetAnimatableComponentNames()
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

	Vector<FieldDesc> GetAnimatableFields(StringView compName)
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

	bool FindAnimFieldDesc(StringView compName, StringView fieldName, FieldDesc& outDesc)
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

	Vector4 GetDefaultFieldVec4(StringView compName, StringView fieldName)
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

	void ResetSimFromController(const AnimationController& ctrl, String& simState, Hashmap<String, AnimParamValue>& simParams, U32& frameCursor, F32& frameTimer, F32& elapsed, bool& finished)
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

	void ApplyPreviewQuad(Entity quadEntity, const AnimationClip* clip, U32 frameCursor)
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
}

void Editor::OpenAnimatorEditor(bool createNew, AssetId controllerId)
{
	if (!ProjectManager::HasActiveProject()) { return; }

	SetHiddenAnim(saveMenuBackdrop, true);
	SetHiddenAnim(loadMenuBackdrop, true);
	SetHiddenAnim(projectSettingsBackdrop, true);
	SetHiddenAnim(exportMenuBackdrop, true);
	SetHiddenAnim(tilesetEditorBackdrop, true);
	SetHiddenAnim(importMenuBackdrop, true);
	SetHiddenAnim(prefabEditorBackdrop, true);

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

	SetHiddenAnim(animatorEditorBackdrop, false);
	animatorEditorDirty = true;
}

void Editor::UpdateAnimatorPreview()
{
	if (!animatorEditorBackdrop.Valid() || !Registry::IsAlive(animatorEditorBackdrop.Id()) ||
		Registry::HasComponent<UIHidden>(animatorEditorBackdrop.Id()))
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

	if (animLeftScrollViewport.Valid() && Registry::IsAlive(animLeftScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(animLeftScrollViewport.Id()))
	{
		savedAnimLeftScrollY = Registry::GetComponent<UIScrollArea>(animLeftScrollViewport.Id()).scrollOffset.y;
	}
	if (animRightScrollViewport.Valid() && Registry::IsAlive(animRightScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(animRightScrollViewport.Id()))
	{
		savedAnimRightScrollY = Registry::GetComponent<UIScrollArea>(animRightScrollViewport.Id()).scrollOffset.y;
	}
	animLeftScrollViewport = {};
	animRightScrollViewport = {};
	animPreviewQuad = {};
	animPreviewInfoText = {};

	UI::DestroyChildren(animatorEditorBackdrop);
	if (!ProjectManager::HasActiveProject()) { return; }

	editingAnimator.ResolveAssetIds();

	Vector2 vp = UI::WindowSize();
	const F32 cardW = Math::Clamp(vp.x - 28.0f, 680.0f, 980.0f);
	const F32 cardH = Math::Clamp(vp.y - 32.0f, 480.0f, 680.0f);
	const F32 pad = 14.0f;

	animatorEditorCard = UI::CreatePanel(
		{ { (vp.x - cardW) * 0.5f, (vp.y - cardH) * 0.5f }, { cardW, cardH } },
		ColSurfaceAlt, animatorEditorBackdrop
	);
	SetBorderAnim(animatorEditorCard, 1.0f, ColBorderSubtle, 8.0f);

	Entity title = UI::CreateText({ { pad, 10_px }, { 260_px, 26_px } }, "Animator & State Machine", 18_px, false, true, ColTextPrimary, animatorEditorCard);
	title.GetComponent<UIText>().verticalCenter = true;
	title.AddComponent<UIIgnoreHitTest>();

	const F32 swX = 280.0f;
	Button prevCtrlBtn = UI::CreateButton({ { swX, 10_px }, { 24_px, 26_px } }, "<", ColButtonIdle, animatorEditorCard, true, true);
	prevCtrlBtn.interactable.onClickName = "AnimEd_PrevCtrl";
	UI::RegisterAction("AnimEd_PrevCtrl", []() {
		Vector<std::shared_ptr<AnimationController>> all = AnimationManager::GetAllLoaded();
		if (all.Empty()) { return; }
		I32 idx = 0;
		for (I32 i = 0; i < (I32)all.Size(); ++i) { if (all[i]->id == editingAnimatorOriginalId) { idx = i; break; } }
		idx = (idx - 1 + (I32)all.Size()) % (I32)all.Size();
		OpenAnimatorEditor(false, all[idx]->id);
	});

	Entity ctrlNameBadge = UI::CreateText({ { swX + 28.0f, 10_px }, { 130_px, 26_px } }, editingAnimator.name, 12_px, false, true, ColAccentBlue, animatorEditorCard);
	ctrlNameBadge.GetComponent<UIText>().verticalCenter = true;
	ctrlNameBadge.GetComponent<UIText>().alignment = TextAlignment::Center;
	ctrlNameBadge.AddComponent<UIIgnoreHitTest>();

	Button nextCtrlBtn = UI::CreateButton({ { swX + 162.0f, 10_px }, { 24_px, 26_px } }, ">", ColButtonIdle, animatorEditorCard, true, true);
	nextCtrlBtn.interactable.onClickName = "AnimEd_NextCtrl";
	UI::RegisterAction("AnimEd_NextCtrl", []() {
		Vector<std::shared_ptr<AnimationController>> all = AnimationManager::GetAllLoaded();
		if (all.Empty()) { return; }
		I32 idx = -1;
		for (I32 i = 0; i < (I32)all.Size(); ++i) { if (all[i]->id == editingAnimatorOriginalId) { idx = i; break; } }
		idx = (idx + 1) % (I32)all.Size();
		OpenAnimatorEditor(false, all[idx]->id);
	});

	Button newCtrlBtn = UI::CreateButton({ { swX + 190.0f, 10_px }, { 52_px, 26_px } }, "+ New", ColPlayActive, animatorEditorCard, true, true);
	newCtrlBtn.interactable.onClickName = "AnimEd_NewCtrl";
	UI::RegisterAction("AnimEd_NewCtrl", []() {
		OpenAnimatorEditor(true);
	});

	const F32 tabW = 122.0f;
	Button tabClips = UI::CreateButton(
		{ { cardW - pad - tabW * 2.0f - 6.0f, 10_px }, { tabW, 26_px } },
		"Clips & Events", (animatorEditorTab == 0) ? ColButtonActive : ColButtonIdle, animatorEditorCard, true, true
	);
	tabClips.interactable.onClickName = "AnimEd_Tab0";
	UI::RegisterAction("AnimEd_Tab0", []() {
		animatorEditorTab = 0;
		savedAnimLeftScrollY = 0.0f;
		savedAnimRightScrollY = 0.0f;
		animatorEditorDirty = true;
	});

	Button tabSm = UI::CreateButton(
		{ { cardW - pad - tabW, 10_px }, { tabW, 26_px } },
		"State Machine", (animatorEditorTab == 1) ? ColButtonActive : ColButtonIdle, animatorEditorCard, true, true
	);
	tabSm.interactable.onClickName = "AnimEd_Tab1";
	UI::RegisterAction("AnimEd_Tab1", []() {
		animatorEditorTab = 1;
		savedAnimLeftScrollY = 0.0f;
		savedAnimRightScrollY = 0.0f;
		ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
		animatorEditorDirty = true;
	});

	const F32 bodyTop = 44.0f;
	const F32 footerH = 46.0f;
	const F32 bodyH = Math::Max(220.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.43f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity leftBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, ColSurface, animatorEditorCard);
	SetBorderAnim(leftBox, 1.0f, ColBorderSubtle, 5.0f);
	ScrollAreaEntities leftScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, leftBox, true);
	animLeftScrollViewport = leftScroll.viewport;
	if (savedAnimLeftScrollY != 0.0f) { Registry::GetComponent<UIScrollArea>(leftScroll.viewport.Id()).scrollOffset.y = savedAnimLeftScrollY; }

	Entity rightBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, ColSurface, animatorEditorCard);
	SetBorderAnim(rightBox, 1.0f, ColBorderSubtle, 5.0f);
	ScrollAreaEntities rightScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightBox, true);
	animRightScrollViewport = rightScroll.viewport;
	if (savedAnimRightScrollY != 0.0f) { Registry::GetComponent<UIScrollArea>(rightScroll.viewport.Id()).scrollOffset.y = savedAnimRightScrollY; }

	const F32 lPad = 10.0f;
	const F32 lW = Math::Max(140.0f, leftW - lPad * 2.0f - 10.0f);
	const F32 rPad = 10.0f;
	const F32 rW = Math::Max(180.0f, rightW - rPad * 2.0f - 10.0f);
	F32 ly = 8.0f;
	F32 ry = 8.0f;

	UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Controller Name", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 16.0f;

	Entity ctrlNameIn = UI::CreateTextInput({ { lPad, ly }, { lW, 28_px } }, leftScroll.content, true);
	SetInputAnim(ctrlNameIn, editingAnimator.name, "Animator name...");
	Registry::GetComponent<UITextInput>(ctrlNameIn.Id()).onChangeName = "AnimEd_CtrlName";
	UI::RegisterAction("AnimEd_CtrlName", [ctrlNameIn]() {
		if (Registry::IsAlive(ctrlNameIn.Id()))
		{
			editingAnimator.name = Registry::GetComponent<UITextInput>(ctrlNameIn.Id()).text;
		}
	});
	ly += 34.0f;

	const F32 prevH = 98.0f;
	Entity prevBox = UI::CreatePanel({ { lPad, ly }, { lW, prevH } }, { 0.08f, 0.08f, 0.10f, 1.0f }, leftScroll.content);
	SetBorderAnim(prevBox, 1.0f, ColBorderSubtle, 5.0f);

	animPreviewQuad = UI::CreatePanel({ { (lW - 64.0f) * 0.5f, 8_px }, { 64_px, 64_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, prevBox);
	SetBorderAnim(animPreviewQuad, 1.0f, ColBorderSubtle, 2.0f);
	animPreviewQuad.AddComponent<UIIgnoreHitTest>();

	animPreviewInfoText = UI::CreateText({ { 6_px, 75_px }, { lW - 12.0f, 18_px } }, "Preview", 11_px, false, true, ColTextMuted, prevBox);
	animPreviewInfoText.GetComponent<UIText>().alignment = TextAlignment::Center;
	animPreviewInfoText.AddComponent<UIIgnoreHitTest>();
	ly += prevH + 6.0f;

	const F32 pbW = (lW - 8.0f) / 3.0f;
	Button playToggleBtn = UI::CreateButton({ { lPad, ly }, { pbW, 24_px } }, animPreviewPlaying ? "Pause" : "Play", animPreviewPlaying ? ColPlayActive : ColButtonIdle, leftScroll.content, true, true);
	playToggleBtn.interactable.onClickName = "AnimEd_PrevPlay";
	UI::RegisterAction("AnimEd_PrevPlay", []() {
		animPreviewPlaying = !animPreviewPlaying;
		animatorEditorDirty = true;
	});

	if (animatorEditorTab == 0)
	{
		Button stepPrevBtn = UI::CreateButton({ { lPad + pbW + 4.0f, ly }, { pbW, 24_px } }, "< Frame", ColButtonIdle, leftScroll.content, true, true);
		stepPrevBtn.interactable.onClickName = "AnimEd_StepPrev";
		UI::RegisterAction("AnimEd_StepPrev", []() {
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
		});

		Button stepNextBtn = UI::CreateButton({ { lPad + (pbW + 4.0f) * 2.0f, ly }, { pbW, 24_px } }, "Frame >", ColButtonIdle, leftScroll.content, true, true);
		stepNextBtn.interactable.onClickName = "AnimEd_StepNext";
		UI::RegisterAction("AnimEd_StepNext", []() {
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
		});
	}
	else
	{
		Button resetSimBtn = UI::CreateButton({ { lPad + pbW + 4.0f, ly }, { lW - pbW - 4.0f, 24_px } }, "Reset Simulator", ColButtonIdle, leftScroll.content, true, true);
		resetSimBtn.interactable.onClickName = "AnimEd_ResetSim";
		UI::RegisterAction("AnimEd_ResetSim", []() {
			ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
			animatorEditorDirty = true;
		});
	}
	ly += 30.0f;

	UI::CreatePanel({ { lPad, ly }, { lW, 1_px } }, ColBorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 8.0f;

	if (animatorEditorTab == 0)
	{
		if (editingAnimator.clips.Empty()) { editingAnimClipIndex = -1; }
		else { editingAnimClipIndex = Math::Clamp(editingAnimClipIndex, 0, (I32)editingAnimator.clips.Size() - 1); }

		UI::CreateText({ { lPad, ly }, { lW - 72.0f, 22_px } }, String(FORMAT, "CLIPS (", editingAnimator.clips.Size(), ")"), 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		Button addClipBtn = UI::CreateButton({ { lPad + lW - 68.0f, ly }, { 68_px, 22_px } }, "+ Clip", ColPlayActive, leftScroll.content, true, true);
		addClipBtn.interactable.onClickName = "AnimEd_AddClip";
		UI::RegisterAction("AnimEd_AddClip", []() {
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
		});
		ly += 26.0f;

		for (U32 ci = 0; ci < static_cast<U32>(editingAnimator.clips.Size()); ++ci)
		{
			const AnimationClip& c = editingAnimator.clips[ci];
			const bool isSel = ((I32)ci == editingAnimClipIndex);

			Button cBtn = UI::CreateButton({ { lPad, ly }, { lW - 26.0f, 26_px } }, "", isSel ? ColButtonActive : ColSurfaceAlt, leftScroll.content, true, true);
			SetBorderAnim(cBtn.entity, isSel ? 1.5f : 1.0f, isSel ? ColSelectionGold : ColBorderSubtle, 3.0f);

			String cInfo;
			if (c.propertyTracks.Empty())
			{
				cInfo = String(FORMAT, c.name, "  (", c.frames.Size(), "f, ", c.events.Size(), "ev)");
			}
			else
			{
				cInfo = String(FORMAT, c.name, "  (", c.frames.Size(), "f, ", c.events.Size(), "ev, ", c.propertyTracks.Size(), "tr)");
			}
			Entity cTxt = UI::CreateText({ { 6_px, 0_px }, { lW - 38.0f, 26_px } }, cInfo, 11_px, false, true, ColTextPrimary, cBtn.entity);
			cTxt.GetComponent<UIText>().verticalCenter = true;
			cTxt.AddComponent<UIIgnoreHitTest>();

			cBtn.interactable.onClickName = String(FORMAT, "AnimEd_SelClip_", ci);
			UI::RegisterAction(cBtn.interactable.onClickName, [ci]() {
				editingAnimClipIndex = (I32)ci;
				editingAnimFrameIndex = 0;
				animPreviewFrameCursor = 0;
				animPreviewTimer = 0.0f;
				editingAnimSheetPage = 0;
				animatorEditorDirty = true;
			});

			Button delCBtn = UI::CreateButton({ { lPad + lW - 22.0f, ly + 1.0f }, { 22_px, 24_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, leftScroll.content, true, true);
			delCBtn.interactable.onClickName = String(FORMAT, "AnimEd_DelClip_", ci);
			UI::RegisterAction(delCBtn.interactable.onClickName, [ci]() {
				if (ci < editingAnimator.clips.Size() && editingAnimator.clips.Size() > 1)
				{
					editingAnimator.clips.Remove(ci);
					editingAnimClipIndex = Math::Clamp(editingAnimClipIndex, 0, (I32)editingAnimator.clips.Size() - 1);
					editingAnimFrameIndex = 0;
					animatorEditorDirty = true;
				}
			});
			ly += 30.0f;
		}

		if (editingAnimClipIndex >= 0 && editingAnimClipIndex < (I32)editingAnimator.clips.Size())
		{
			AnimationClip& clip = editingAnimator.clips[editingAnimClipIndex];
			const I32 clipIdx = editingAnimClipIndex;

			UI::CreatePanel({ { lPad, ly }, { lW, 1_px } }, ColBorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 8.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Clip Name", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			Entity clipNameIn = UI::CreateTextInput({ { lPad, ly }, { lW, 26_px } }, leftScroll.content, true);
			SetInputAnim(clipNameIn, clip.name);
			Registry::GetComponent<UITextInput>(clipNameIn.Id()).onChangeName = "AnimEd_ClipName";
			UI::RegisterAction("AnimEd_ClipName", [clipIdx, clipNameIn]() {
				if (clipIdx < (I32)editingAnimator.clips.Size() && Registry::IsAlive(clipNameIn.Id()))
				{
					String oldName = editingAnimator.clips[clipIdx].name;
					String newName = Registry::GetComponent<UITextInput>(clipNameIn.Id()).text;
					editingAnimator.clips[clipIdx].name = newName;
					for (AnimState& s : editingAnimator.states)
					{
						if (s.clipName == oldName) { s.clipName = newName; }
					}
				}
			});
			ly += 32.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Spritesheet Texture", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			Button tPrev = UI::CreateButton({ { lPad, ly }, { 24_px, 24_px } }, "<", ColButtonIdle, leftScroll.content, true, true);
			tPrev.interactable.onClickName = "AnimEd_TexPrev";
			UI::RegisterAction("AnimEd_TexPrev", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.textureKey = CycleAssetKey(AssetType::Texture, c.textureKey, -1);
				c.textureId = c.textureKey.Empty() ? InvalidAssetId : HashAssetKey(c.textureKey.View());
				c.RecomputeGridFromTexture();
				animatorEditorDirty = true;
			});

			Entity tLbl = UI::CreateText({ { lPad + 28.0f, ly }, { Math::Max(40.0f, lW - 56.0f), 24_px } }, ShortAssetLabel(clip.textureKey), 11_px, false, true, ColTextPrimary, leftScroll.content);
			tLbl.GetComponent<UIText>().verticalCenter = true;
			tLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			tLbl.AddComponent<UIIgnoreHitTest>();

			Button tNext = UI::CreateButton({ { lPad + lW - 24.0f, ly }, { 24_px, 24_px } }, ">", ColButtonIdle, leftScroll.content, true, true);
			tNext.interactable.onClickName = "AnimEd_TexNext";
			UI::RegisterAction("AnimEd_TexNext", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.textureKey = CycleAssetKey(AssetType::Texture, c.textureKey, 1);
				c.textureId = c.textureKey.Empty() ? InvalidAssetId : HashAssetKey(c.textureKey.View());
				c.RecomputeGridFromTexture();
				animatorEditorDirty = true;
			});
			ly += 28.0f;

			UI::CreateText({ { lPad, ly }, { lW, 14_px } }, "Normal Map Sheet (optional)", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 16.0f;

			Button nPrev = UI::CreateButton({ { lPad, ly }, { 24_px, 24_px } }, "<", ColButtonIdle, leftScroll.content, true, true);
			nPrev.interactable.onClickName = "AnimEd_NormPrev";
			UI::RegisterAction("AnimEd_NormPrev", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey = CycleAssetKey(AssetType::Texture, c.normalTextureKey, -1);
				c.normalTextureId = c.normalTextureKey.Empty() ? InvalidAssetId : HashAssetKey(c.normalTextureKey.View());
				animatorEditorDirty = true;
			});

			Entity nLbl = UI::CreateText({ { lPad + 28.0f, ly }, { Math::Max(40.0f, lW - 82.0f), 24_px } }, ShortAssetLabel(clip.normalTextureKey), 11_px, false, true, ColTextPrimary, leftScroll.content);
			nLbl.GetComponent<UIText>().verticalCenter = true;
			nLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			nLbl.AddComponent<UIIgnoreHitTest>();

			Button nNext = UI::CreateButton({ { lPad + lW - 50.0f, ly }, { 24_px, 24_px } }, ">", ColButtonIdle, leftScroll.content, true, true);
			nNext.interactable.onClickName = "AnimEd_NormNext";
			UI::RegisterAction("AnimEd_NormNext", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey = CycleAssetKey(AssetType::Texture, c.normalTextureKey, 1);
				c.normalTextureId = c.normalTextureKey.Empty() ? InvalidAssetId : HashAssetKey(c.normalTextureKey.View());
				animatorEditorDirty = true;
			});

			Button nClr = UI::CreateButton({ { lPad + lW - 22.0f, ly }, { 22_px, 24_px } }, "x", { 0.34f, 0.20f, 0.22f, 1.0f }, leftScroll.content, true, true);
			nClr.interactable.onClickName = "AnimEd_NormClr";
			UI::RegisterAction("AnimEd_NormClr", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.normalTextureKey.Clear();
				c.normalTextureId = InvalidAssetId;
				animatorEditorDirty = true;
			});
			ly += 30.0f;

			const F32 thirdW = (lW - 8.0f) / 3.0f;
			UI::CreateText({ { lPad, ly }, { thirdW, 14_px } }, "Frame W", 10_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { lPad + thirdW + 4.0f, ly }, { thirdW, 14_px } }, "Frame H", 10_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { lPad + (thirdW + 4.0f) * 2.0f, ly }, { thirdW, 14_px } }, "FPS", 10_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
			ly += 15.0f;

			Entity fwIn = UI::CreateTextInput({ { lPad, ly }, { thirdW, 24_px } }, leftScroll.content, true);
			Registry::GetComponent<UITextInput>(fwIn.Id()).type = UITextInput::InputType::Integer;
			SetInputAnim(fwIn, String(FORMAT, clip.frameWidth));
			Registry::GetComponent<UITextInput>(fwIn.Id()).onSubmitName = "AnimEd_SliceSubmit";

			Entity fhIn = UI::CreateTextInput({ { lPad + thirdW + 4.0f, ly }, { thirdW, 24_px } }, leftScroll.content, true);
			Registry::GetComponent<UITextInput>(fhIn.Id()).type = UITextInput::InputType::Integer;
			SetInputAnim(fhIn, String(FORMAT, clip.frameHeight));
			Registry::GetComponent<UITextInput>(fhIn.Id()).onSubmitName = "AnimEd_SliceSubmit";

			Entity fpsIn = UI::CreateTextInput({ { lPad + (thirdW + 4.0f) * 2.0f, ly }, { thirdW, 24_px } }, leftScroll.content, true);
			Registry::GetComponent<UITextInput>(fpsIn.Id()).type = UITextInput::InputType::Float;
			SetInputAnim(fpsIn, FmtAnimFloat(clip.fps, 1));
			Registry::GetComponent<UITextInput>(fpsIn.Id()).onChangeName = "AnimEd_Fps";
			UI::RegisterAction("AnimEd_Fps", [clipIdx, fpsIn]() {
				F32 v = 10.0f;
				if (clipIdx < (I32)editingAnimator.clips.Size() && Registry::IsAlive(fpsIn.Id()) &&
					TryFloatAnim(Registry::GetComponent<UITextInput>(fpsIn.Id()).text, v))
				{
					editingAnimator.clips[clipIdx].fps = Math::Clamp(v, 0.5f, 120.0f);
				}
			});

			UI::RegisterAction("AnimEd_SliceSubmit", [clipIdx, fwIn, fhIn]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size() || !Registry::IsAlive(fwIn.Id()) || !Registry::IsAlive(fhIn.Id())) { return; }
				U32 w = static_cast<U32>(std::strtoul(Registry::GetComponent<UITextInput>(fwIn.Id()).text.CStr(), nullptr, 10));
				U32 h = static_cast<U32>(std::strtoul(Registry::GetComponent<UITextInput>(fhIn.Id()).text.CStr(), nullptr, 10));
				if (w >= 4 && h >= 4)
				{
					editingAnimator.clips[clipIdx].frameWidth = w;
					editingAnimator.clips[clipIdx].frameHeight = h;
					editingAnimator.clips[clipIdx].RecomputeGridFromTexture();
					animatorEditorDirty = true;
				}
			});
			ly += 28.0f;

			Button applySliceBtn = UI::CreateButton({ { lPad, ly }, { lW * 0.52f, 24_px } }, "Apply Frame Size", ColButtonIdle, leftScroll.content, true, true);
			applySliceBtn.interactable.onClickName = "AnimEd_SliceSubmit";

			Entity loopCb = UI::CreateCheckbox({ { lPad + lW * 0.56f, ly + 3.0f }, { 18_px, 18_px } }, "Loop", clip.loop, leftScroll.content, true);
			Registry::GetComponent<UICheckbox>(loopCb.Id()).onToggleName = "AnimEd_Loop";
			UI::RegisterAction("AnimEd_Loop", [clipIdx, loopCb]() {
				if (clipIdx < (I32)editingAnimator.clips.Size() && Registry::IsAlive(loopCb.Id()))
				{
					editingAnimator.clips[clipIdx].loop = Registry::GetComponent<UICheckbox>(loopCb.Id()).checked;
				}
			});
			ly += 28.0f;

			Entity facingCb = UI::CreateCheckbox({ { lPad, ly + 2.0f }, { 18_px, 18_px } }, "Spritesheet Faces Right", clip.facingRight, leftScroll.content, true);
			Registry::GetComponent<UICheckbox>(facingCb.Id()).onToggleName = "AnimEd_FacingRight";
			UI::RegisterAction("AnimEd_FacingRight", [clipIdx, facingCb]() {
				if (clipIdx < (I32)editingAnimator.clips.Size() && Registry::IsAlive(facingCb.Id()))
				{
					editingAnimator.clips[clipIdx].facingRight = Registry::GetComponent<UICheckbox>(facingCb.Id()).checked;
				}
			});
			ly += 28.0f;

			const U32 totalCells = clip.SheetCellCount();
			constexpr U32 SheetPageSize = 48;
			const U32 sheetPages = (totalCells == 0) ? 1u : ((totalCells + SheetPageSize - 1u) / SheetPageSize);
			editingAnimSheetPage = Math::Min(editingAnimSheetPage, sheetPages - 1u);
			const U32 pageStart = editingAnimSheetPage * SheetPageSize;
			const U32 pageEnd = Math::Min(totalCells, pageStart + SheetPageSize);

			UI::CreateText({ { rPad, ry }, { rW - 150.0f, 22_px } },
				String(FORMAT, "SPRITESHEET (", clip.columns, "x", clip.rows, ") - Click cell to add frame"),
				11_px, false, true, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();

			Button addAllBtn = UI::CreateButton({ { rPad + rW - 144.0f, ry }, { 70_px, 22_px } }, "+ All", ColPlayActive, rightScroll.content, true, true);
			addAllBtn.interactable.onClickName = "AnimEd_AddAllFrames";
			UI::RegisterAction("AnimEd_AddAllFrames", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				AnimationClip& c = editingAnimator.clips[clipIdx];
				c.frames.Clear();
				U32 n = Math::Min(c.SheetCellCount(), 64u);
				for (U32 k = 0; k < n; ++k) { c.frames.Push({ static_cast<U16>(k), 1.0f }); }
				editingAnimFrameIndex = 0;
				animatorEditorDirty = true;
			});

			Button clrFramesBtn = UI::CreateButton({ { rPad + rW - 70.0f, ry }, { 70_px, 22_px } }, "Clear", { 0.36f, 0.20f, 0.22f, 1.0f }, rightScroll.content, true, true);
			clrFramesBtn.interactable.onClickName = "AnimEd_ClrFrames";
			UI::RegisterAction("AnimEd_ClrFrames", [clipIdx]() {
				if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
				editingAnimator.clips[clipIdx].frames.Clear();
				editingAnimFrameIndex = 0;
				animatorEditorDirty = true;
			});
			ry += 26.0f;

			if (sheetPages > 1)
			{
				Button pgPrev = UI::CreateButton({ { rPad, ry }, { 26_px, 22_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
				pgPrev.interactable.onClickName = "AnimEd_ShPrev";
				UI::RegisterAction("AnimEd_ShPrev", []() { if (editingAnimSheetPage > 0) { --editingAnimSheetPage; animatorEditorDirty = true; } });

				Entity pgTxt = UI::CreateText({ { rPad + 30.0f, ry }, { rW - 60.0f, 22_px } },
					String(FORMAT, "Page ", editingAnimSheetPage + 1, "/", sheetPages), 11_px, false, true, ColTextMuted, rightScroll.content);
				pgTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
				pgTxt.GetComponent<UIText>().verticalCenter = true;
				pgTxt.AddComponent<UIIgnoreHitTest>();

				Button pgNext = UI::CreateButton({ { rPad + rW - 26.0f, ry }, { 26_px, 22_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
				pgNext.interactable.onClickName = "AnimEd_ShNext";
				UI::RegisterAction("AnimEd_ShNext", [sheetPages]() { if (editingAnimSheetPage + 1 < sheetPages) { ++editingAnimSheetPage; animatorEditorDirty = true; } });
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

				Button cell = UI::CreateButton({ { rPad + c * (CellSz + CellGap), ry + r * (CellSz + CellGap) }, { CellSz, CellSz } }, "", { 1.0f, 1.0f, 1.0f, 1.0f }, rightScroll.content, true, true);
				UIPanel& p = Registry::GetComponent<UIPanel>(cell.entity.Id());
				p.cornerRadius = 2.0f;
				p.borderThickness = 1.0f;
				p.borderColor = ColBorderSubtle;
				if (clip.textureId != InvalidAssetId)
				{
					Vector2 uvMin, uvMax;
					clip.GetCellUV(static_cast<U16>(idx), uvMin, uvMax);
					p.SetTextureRegion(clip.textureId, uvMin, uvMax);
				}
				else
				{
					p.color = ColSurfaceAlt;
				}

				cell.interactable.onClickName = String(FORMAT, "AnimEd_PickCell_", idx);
				UI::RegisterAction(cell.interactable.onClickName, [clipIdx, idx]() {
					if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
					editingAnimator.clips[clipIdx].frames.Push({ static_cast<U16>(idx), 1.0f });
					editingAnimFrameIndex = static_cast<I32>(editingAnimator.clips[clipIdx].frames.Size() - 1);
					animatorEditorDirty = true;
				});
			}
			ry += static_cast<F32>(gridRowsUsed) * (CellSz + CellGap) + 8.0f;

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, ColBorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "TIMELINE FRAMES (", clip.frames.Size(), ") - Select a frame to edit events"), 11_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 20.0f;

			if (clip.frames.Empty())
			{
				UI::CreateText({ { rPad, ry }, { rW, 24_px } }, "No frames in this clip. Click cells above to add frames.", 11_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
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

					Button fCard = UI::CreateButton({ { fx, fy }, { FrameW, FrameH } }, "", isSelF ? ColButtonActive : ColSurfaceAlt, rightScroll.content, true, true);
					SetBorderAnim(fCard.entity, isSelF ? 2.0f : 1.0f, isSelF ? ColSelectionGold : (hasEvents ? ColEventBadge : ColBorderSubtle), 4.0f);

					Entity fThumb = UI::CreatePanel({ { 5_px, 4_px }, { FrameW - 10.0f, 32_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, fCard.entity);
					if (clip.textureId != InvalidAssetId)
					{
						Vector2 uvMin, uvMax;
						clip.GetCellUV(clip.frames[fi].tileIndex, uvMin, uvMax);
						Registry::GetComponent<UIPanel>(fThumb.Id()).SetTextureRegion(clip.textureId, uvMin, uvMax);
					}
					else
					{
						Registry::GetComponent<UIPanel>(fThumb.Id()).color = ColSurface;
					}
					fThumb.AddComponent<UIIgnoreHitTest>();

					String fTag(FORMAT, "#", fi, hasEvents ? "*" : "");
					Entity fLbl = UI::CreateText({ { 2_px, 38_px }, { FrameW - 4.0f, 14_px } }, fTag, 10_px, false, true, hasEvents ? ColEventBadge : ColTextPrimary, fCard.entity);
					fLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
					fLbl.AddComponent<UIIgnoreHitTest>();

					fCard.interactable.onClickName = String(FORMAT, "AnimEd_SelFrame_", fi);
					UI::RegisterAction(fCard.interactable.onClickName, [fi]() {
						editingAnimFrameIndex = (I32)fi;
						animPreviewFrameCursor = fi;
						animPreviewPlaying = false;
						animatorEditorDirty = true;
					});
				}
				ry += static_cast<F32>(fRowsUsed) * (FrameH + FrameGap) + 6.0f;

				const I32 fIdx = editingAnimFrameIndex;
				const F32 durVal = clip.frames[fIdx].durationScale;

				Entity durLbl = UI::CreateText({ { rPad, ry }, { 92_px, 24_px } }, String(FORMAT, "Frame #", fIdx, " Dur:"), 11_px, false, false, ColTextMuted, rightScroll.content);
				durLbl.GetComponent<UIText>().verticalCenter = true;
				durLbl.AddComponent<UIIgnoreHitTest>();

				Entity durIn = UI::CreateTextInput({ { rPad + 94.0f, ry }, { 64_px, 24_px } }, rightScroll.content, true);
				Registry::GetComponent<UITextInput>(durIn.Id()).type = UITextInput::InputType::Float;
				SetInputAnim(durIn, FmtAnimFloat(durVal, 2));
				Registry::GetComponent<UITextInput>(durIn.Id()).onChangeName = "AnimEd_FrameDur";
				UI::RegisterAction("AnimEd_FrameDur", [clipIdx, fIdx, durIn]() {
					F32 v = 1.0f;
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size() &&
						Registry::IsAlive(durIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(durIn.Id()).text, v))
					{
						editingAnimator.clips[clipIdx].frames[fIdx].durationScale = Math::Clamp(v, 0.1f, 20.0f);
					}
				});

				Button mvL = UI::CreateButton({ { rPad + 166.0f, ry }, { 28_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
				mvL.interactable.onClickName = "AnimEd_FrameMvL";
				UI::RegisterAction("AnimEd_FrameMvL", [clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx > 0 && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						AnimationFrame tmp = editingAnimator.clips[clipIdx].frames[fIdx];
						editingAnimator.clips[clipIdx].frames[fIdx] = editingAnimator.clips[clipIdx].frames[fIdx - 1];
						editingAnimator.clips[clipIdx].frames[fIdx - 1] = tmp;
						editingAnimFrameIndex = fIdx - 1;
						animatorEditorDirty = true;
					}
				});

				Button mvR = UI::CreateButton({ { rPad + 198.0f, ry }, { 28_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
				mvR.interactable.onClickName = "AnimEd_FrameMvR";
				UI::RegisterAction("AnimEd_FrameMvR", [clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx + 1 < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						AnimationFrame tmp = editingAnimator.clips[clipIdx].frames[fIdx];
						editingAnimator.clips[clipIdx].frames[fIdx] = editingAnimator.clips[clipIdx].frames[fIdx + 1];
						editingAnimator.clips[clipIdx].frames[fIdx + 1] = tmp;
						editingAnimFrameIndex = fIdx + 1;
						animatorEditorDirty = true;
					}
				});

				Button rmF = UI::CreateButton({ { rPad + rW - 68.0f, ry }, { 68_px, 24_px } }, "Del Frame", ColStopActive, rightScroll.content, true, true);
				rmF.interactable.onClickName = "AnimEd_FrameDel";
				UI::RegisterAction("AnimEd_FrameDel", [clipIdx, fIdx]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && fIdx < (I32)editingAnimator.clips[clipIdx].frames.Size())
					{
						editingAnimator.clips[clipIdx].frames.Remove(static_cast<U64>(fIdx));
						editingAnimFrameIndex = Math::Max(0, Math::Min(fIdx, (I32)editingAnimator.clips[clipIdx].frames.Size() - 1));
						animatorEditorDirty = true;
					}
				});
				ry += 32.0f;

				UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, ColBorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 8.0f;

				UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "EVENTS ON FRAME #", fIdx), 11_px, false, false, ColEventBadge, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 20.0f;

				const F32 evBtnW = (rW - 12.0f) * 0.25f;
				auto MakeAddEvBtn = [&](U32 idx, const char* lbl, AnimationEventType t) {
					Button b = UI::CreateButton({ { rPad + (evBtnW + 4.0f) * (F32)idx, ry }, { evBtnW, 24_px } }, lbl, ColButtonIdle, rightScroll.content, true, true);
					b.interactable.onClickName = String(FORMAT, "AnimEd_AddEv_", idx);
					UI::RegisterAction(b.interactable.onClickName, [clipIdx, fIdx, t]() {
						if (clipIdx >= (I32)editingAnimator.clips.Size()) { return; }
						AnimationEventDef ev{};
						ev.frameIndex = static_cast<U32>(fIdx);
						ev.type = t;
						ev.name = EventTypeLabel(t);
						if (t == AnimationEventType::PlaySound)
						{
							ev.assetKey = CycleAssetKey(AssetType::Audio, {}, 1);
							ev.assetId = ev.assetKey.Empty() ? InvalidAssetId : HashAssetKey(ev.assetKey.View());
						}
						else if (t == AnimationEventType::SpawnPrefab)
						{
							ev.assetKey = CycleAssetKey(AssetType::Prefab, {}, 1);
							ev.assetId = ev.assetKey.Empty() ? InvalidAssetId : HashAssetKey(ev.assetKey.View());
						}
						editingAnimator.clips[clipIdx].events.Push(Move(ev));
						animatorEditorDirty = true;
					});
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

					Entity evHdr = UI::CreatePanel({ { rPad, ry }, { rW, 24_px } }, ColSurfaceAlt, rightScroll.content);
					SetBorderAnim(evHdr, 1.0f, ColEventBadge, 3.0f);

					Entity evT = UI::CreateText({ { 8_px, 0_px }, { rW - 86.0f, 24_px } },
						String(FORMAT, "[", EventTypeLabel(ev.type), "] ", ev.name), 11_px, false, true, ColTextPrimary, evHdr);
					evT.GetComponent<UIText>().verticalCenter = true;
					evT.AddComponent<UIIgnoreHitTest>();

					if (ev.type == AnimationEventType::PlaySound)
					{
						Button testSnd = UI::CreateButton({ { rW - 76.0f, 2_px }, { 48_px, 20_px } }, "Test", ColPlayActive, evHdr, true, true);
						testSnd.interactable.onClickName = String(FORMAT, "AnimEd_EvTest_", ei);
						UI::RegisterAction(testSnd.interactable.onClickName, [clipIdx, ei]() {
							if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
							{
								const AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
								AnimationSystem::ExecuteEvent(U32_MAX, e, "Preview", editingAnimator.clips[clipIdx].name, { 0.0f, 0.0f }, false);
							}
						});
					}

					Button remEv = UI::CreateButton({ { rW - 24.0f, 2_px }, { 22_px, 20_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, evHdr, true, true);
					remEv.interactable.onClickName = String(FORMAT, "AnimEd_EvRem_", ei);
					UI::RegisterAction(remEv.interactable.onClickName, [clipIdx, ei]() {
						if (clipIdx < (I32)editingAnimator.clips.Size() && ei < editingAnimator.clips[clipIdx].events.Size())
						{
							editingAnimator.clips[clipIdx].events.Remove(ei);
							animatorEditorDirty = true;
						}
					});
					ry += 28.0f;

					const F32 ex = rPad + 6.0f;
					const F32 ew = rW - 12.0f;

					if (ev.type == AnimationEventType::PlaySound)
					{
						Button aPrev = UI::CreateButton({ { ex, ry }, { 24_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
						aPrev.interactable.onClickName = String(FORMAT, "AnimEd_EvAPrev_", ei);
						UI::RegisterAction(aPrev.interactable.onClickName, [clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = CycleAssetKey(AssetType::Audio, e.assetKey, -1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						});

						Entity aLbl = UI::CreateText({ { ex + 28.0f, ry }, { ew - 56.0f, 24_px } }, ShortAssetLabel(ev.assetKey), 11_px, false, true, ColTextPrimary, rightScroll.content);
						aLbl.GetComponent<UIText>().verticalCenter = true;
						aLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
						aLbl.AddComponent<UIIgnoreHitTest>();

						Button aNext = UI::CreateButton({ { ex + ew - 24.0f, ry }, { 24_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
						aNext.interactable.onClickName = String(FORMAT, "AnimEd_EvANext_", ei);
						UI::RegisterAction(aNext.interactable.onClickName, [clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = CycleAssetKey(AssetType::Audio, e.assetKey, 1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						});
						ry += 28.0f;

						F32 hW = (ew - 8.0f) * 0.5f;
						Entity volLbl = UI::CreateText({ { ex, ry }, { 42_px, 22_px } }, "Vol:", 10_px, false, false, ColTextMuted, rightScroll.content);
						volLbl.GetComponent<UIText>().verticalCenter = true;
						volLbl.AddComponent<UIIgnoreHitTest>();
						Entity volIn = UI::CreateTextInput({ { ex + 44.0f, ry }, { hW - 44.0f, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(volIn.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(volIn, FmtAnimFloat(ev.volume, 2));
						Registry::GetComponent<UITextInput>(volIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvVol_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvVol_", ei), [clipIdx, ei, volIn]() {
							F32 v = 1.0f;
							if (Registry::IsAlive(volIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(volIn.Id()).text, v))
							{
								editingAnimator.clips[clipIdx].events[ei].volume = Math::Clamp(v, 0.0f, 4.0f);
							}
						});

						Entity pitLbl = UI::CreateText({ { ex + hW + 8.0f, ry }, { 42_px, 22_px } }, "Pitch:", 10_px, false, false, ColTextMuted, rightScroll.content);
						pitLbl.GetComponent<UIText>().verticalCenter = true;
						pitLbl.AddComponent<UIIgnoreHitTest>();
						Entity pitIn = UI::CreateTextInput({ { ex + hW + 52.0f, ry }, { hW - 44.0f, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(pitIn.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(pitIn, FmtAnimFloat(ev.pitch, 2));
						Registry::GetComponent<UITextInput>(pitIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvPit_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvPit_", ei), [clipIdx, ei, pitIn]() {
							F32 v = 1.0f;
							if (Registry::IsAlive(pitIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(pitIn.Id()).text, v))
							{
								editingAnimator.clips[clipIdx].events[ei].pitch = Math::Clamp(v, 0.1f, 4.0f);
							}
						});
						ry += 28.0f;
					}
					else if (ev.type == AnimationEventType::SpawnParticles)
					{
						const F32 qW = (ew - 12.0f) * 0.25f;
						auto AddNumField = [&](F32 fx, const char* lbl, const String& val, const String& act, Function<void(const String&)> onChg, bool isInt = false) {
							UI::CreateText({ { fx, ry }, { qW, 13_px } }, lbl, 10_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
							Entity inp = UI::CreateTextInput({ { fx, ry + 14.0f }, { qW, 22_px } }, rightScroll.content, true);
							Registry::GetComponent<UITextInput>(inp.Id()).type = isInt ? UITextInput::InputType::Integer : UITextInput::InputType::Float;
							SetInputAnim(inp, val);
							Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = act;
							auto fnPtr = std::make_shared<Function<void(const String&)>>(Move(onChg));
							UI::RegisterAction(act, [inp, fnPtr]() {
								if (Registry::IsAlive(inp.Id())) { (*fnPtr)(Registry::GetComponent<UITextInput>(inp.Id()).text); }
							});
						};

						AddNumField(ex, "Count", String(FORMAT, ev.particles.count), String(FORMAT, "AnimEd_PCnt_", ei), [clipIdx, ei](const String& s) {
							U32 n = static_cast<U32>(std::strtoul(s.CStr(), nullptr, 10));
							if (n > 0) { editingAnimator.clips[clipIdx].events[ei].particles.count = Math::Min(n, 128u); }
						}, true);
						AddNumField(ex + (qW + 4.0f), "Life", FmtAnimFloat(ev.particles.lifetime, 2), String(FORMAT, "AnimEd_PLife_", ei), [clipIdx, ei](const String& s) {
							F32 v = 0.45f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.lifetime = Math::Clamp(v, 0.05f, 10.0f); }
						});
						AddNumField(ex + (qW + 4.0f) * 2.0f, "Speed", FmtAnimFloat(ev.particles.speed, 0), String(FORMAT, "AnimEd_PSpd_", ei), [clipIdx, ei](const String& s) {
							F32 v = 70.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.speed = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 3.0f, "Size", FmtAnimFloat(ev.particles.size, 1), String(FORMAT, "AnimEd_PSz_", ei), [clipIdx, ei](const String& s) {
							F32 v = 4.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.size = Math::Clamp(v, 1.0f, 64.0f); }
						});
						ry += 40.0f;

						AddNumField(ex, "Dir deg", FmtAnimFloat(ev.particles.directionDeg, 0), String(FORMAT, "AnimEd_PDir_", ei), [clipIdx, ei](const String& s) {
							F32 v = -90.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.directionDeg = v; }
						});
						AddNumField(ex + (qW + 4.0f), "Spread", FmtAnimFloat(ev.particles.spreadDeg, 0), String(FORMAT, "AnimEd_PSpr_", ei), [clipIdx, ei](const String& s) {
							F32 v = 140.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.spreadDeg = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 2.0f, "Gravity", FmtAnimFloat(ev.particles.gravity, 0), String(FORMAT, "AnimEd_PGrv_", ei), [clipIdx, ei](const String& s) {
							F32 v = 180.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.gravity = v; }
						});
						AddNumField(ex + (qW + 4.0f) * 3.0f, "Off Y", FmtAnimFloat(ev.particles.offset.y, 0), String(FORMAT, "AnimEd_POffY_", ei), [clipIdx, ei](const String& s) {
							F32 v = 0.0f; if (TryFloatAnim(s, v)) { editingAnimator.clips[clipIdx].events[ei].particles.offset.y = v; }
						});
						ry += 42.0f;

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
							Button cb = UI::CreateButton({ { ex + (qW + 4.0f) * (F32)pc, ry }, { qW, 20_px } }, pCols[pc].lbl, { sc.x, sc.y, sc.z, 1.0f }, rightScroll.content, true, true);
							cb.interactable.onClickName = String(FORMAT, "AnimEd_PCol_", ei, "_", pc);
							UI::RegisterAction(cb.interactable.onClickName, [clipIdx, ei, sc, ec]() {
								editingAnimator.clips[clipIdx].events[ei].particles.startColor = sc;
								editingAnimator.clips[clipIdx].events[ei].particles.endColor = ec;
								SetStatusToast("Updated particle burst color.", false, 2.0);
							});
						}
						ry += 26.0f;
					}
					else if (ev.type == AnimationEventType::SpawnPrefab)
					{
						Button pPrev = UI::CreateButton({ { ex, ry }, { 24_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
						pPrev.interactable.onClickName = String(FORMAT, "AnimEd_EvPPrev_", ei);
						UI::RegisterAction(pPrev.interactable.onClickName, [clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = CycleAssetKey(AssetType::Prefab, e.assetKey, -1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						});

						Entity pLbl = UI::CreateText({ { ex + 28.0f, ry }, { ew - 56.0f, 24_px } }, ShortAssetLabel(ev.assetKey), 11_px, false, true, ColTextPrimary, rightScroll.content);
						pLbl.GetComponent<UIText>().verticalCenter = true;
						pLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
						pLbl.AddComponent<UIIgnoreHitTest>();

						Button pNext = UI::CreateButton({ { ex + ew - 24.0f, ry }, { 24_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
						pNext.interactable.onClickName = String(FORMAT, "AnimEd_EvPNext_", ei);
						UI::RegisterAction(pNext.interactable.onClickName, [clipIdx, ei]() {
							AnimationEventDef& e = editingAnimator.clips[clipIdx].events[ei];
							e.assetKey = CycleAssetKey(AssetType::Prefab, e.assetKey, 1);
							e.assetId = e.assetKey.Empty() ? InvalidAssetId : HashAssetKey(e.assetKey.View());
							animatorEditorDirty = true;
						});
						ry += 28.0f;

						F32 hW = (ew - 8.0f) * 0.5f;
						Entity oxIn = UI::CreateTextInput({ { ex, ry }, { hW, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(oxIn.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(oxIn, FmtAnimFloat(ev.offset.x, 1), "Offset X");
						Registry::GetComponent<UITextInput>(oxIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvOX_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvOX_", ei), [clipIdx, ei, oxIn]() {
							F32 v = 0.0f; if (Registry::IsAlive(oxIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(oxIn.Id()).text, v))
							{ editingAnimator.clips[clipIdx].events[ei].offset.x = v; }
						});

						Entity oyIn = UI::CreateTextInput({ { ex + hW + 8.0f, ry }, { hW, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(oyIn.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(oyIn, FmtAnimFloat(ev.offset.y, 1), "Offset Y");
						Registry::GetComponent<UITextInput>(oyIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvOY_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvOY_", ei), [clipIdx, ei, oyIn]() {
							F32 v = 0.0f; if (Registry::IsAlive(oyIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(oyIn.Id()).text, v))
							{ editingAnimator.clips[clipIdx].events[ei].offset.y = v; }
						});
						ry += 28.0f;
					}
					else
					{
						F32 cW = (ew - 8.0f) / 3.0f;
						Entity evNameIn = UI::CreateTextInput({ { ex, ry }, { cW, 22_px } }, rightScroll.content, true);
						SetInputAnim(evNameIn, ev.name, "Event Name");
						Registry::GetComponent<UITextInput>(evNameIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvCN_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvCN_", ei), [clipIdx, ei, evNameIn]() {
							if (Registry::IsAlive(evNameIn.Id())) { editingAnimator.clips[clipIdx].events[ei].name = Registry::GetComponent<UITextInput>(evNameIn.Id()).text; }
						});

						Entity evStrIn = UI::CreateTextInput({ { ex + cW + 4.0f, ry }, { cW, 22_px } }, rightScroll.content, true);
						SetInputAnim(evStrIn, ev.stringParam, "String Arg");
						Registry::GetComponent<UITextInput>(evStrIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvCS_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvCS_", ei), [clipIdx, ei, evStrIn]() {
							if (Registry::IsAlive(evStrIn.Id())) { editingAnimator.clips[clipIdx].events[ei].stringParam = Registry::GetComponent<UITextInput>(evStrIn.Id()).text; }
						});

						Entity evFltIn = UI::CreateTextInput({ { ex + (cW + 4.0f) * 2.0f, ry }, { cW, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(evFltIn.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(evFltIn, FmtAnimFloat(ev.floatParam, 2), "Float Arg");
						Registry::GetComponent<UITextInput>(evFltIn.Id()).onChangeName = String(FORMAT, "AnimEd_EvCF_", ei);
						UI::RegisterAction(String(FORMAT, "AnimEd_EvCF_", ei), [clipIdx, ei, evFltIn]() {
							F32 v = 0.0f; if (Registry::IsAlive(evFltIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(evFltIn.Id()).text, v))
							{ editingAnimator.clips[clipIdx].events[ei].floatParam = v; }
						});
						ry += 28.0f;
					}
					ry += 4.0f;
				}

				if (shownEvs == 0)
				{
					UI::CreateText({ { rPad, ry }, { rW, 20_px } }, "No events on this frame yet.", 11_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
					ry += 24.0f;
				}
			}

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, ColBorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } },
				String(FORMAT, "PROPERTY TRACKS (", clip.propertyTracks.Size(), ") - Animate any component parameter"),
				11_px, false, false, ColAccentBlue, rightScroll.content).AddComponent<UIIgnoreHitTest>();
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
			Button cPrev = UI::CreateButton({ { rPad, ry }, { 22_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
			cPrev.interactable.onClickName = "AnimEd_TrCompPrev";
			UI::RegisterAction("AnimEd_TrCompPrev", []() {
				Vector<String> cns = GetAnimatableComponentNames();
				if (cns.Empty()) { return; }
				I32 idx = 0;
				for (I32 i = 0; i < (I32)cns.Size(); ++i) { if (cns[i] == animNewTrackComp) { idx = i; break; } }
				animNewTrackComp = cns[(idx - 1 + (I32)cns.Size()) % (I32)cns.Size()];
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				animNewTrackField = fds.Empty() ? String() : fds[0].name;
				animatorEditorDirty = true;
			});

			Entity cLbl = UI::CreateText({ { rPad + 24.0f, ry }, { halfW - 48.0f, 24_px } }, animNewTrackComp, 11_px, false, true, ColTextPrimary, rightScroll.content);
			cLbl.GetComponent<UIText>().verticalCenter = true;
			cLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			cLbl.AddComponent<UIIgnoreHitTest>();

			Button cNext = UI::CreateButton({ { rPad + halfW - 22.0f, ry }, { 22_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
			cNext.interactable.onClickName = "AnimEd_TrCompNext";
			UI::RegisterAction("AnimEd_TrCompNext", []() {
				Vector<String> cns = GetAnimatableComponentNames();
				if (cns.Empty()) { return; }
				I32 idx = -1;
				for (I32 i = 0; i < (I32)cns.Size(); ++i) { if (cns[i] == animNewTrackComp) { idx = i; break; } }
				animNewTrackComp = cns[(idx + 1) % (I32)cns.Size()];
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				animNewTrackField = fds.Empty() ? String() : fds[0].name;
				animatorEditorDirty = true;
			});

			const F32 fStartX = rPad + halfW + 8.0f;
			Button fPrev = UI::CreateButton({ { fStartX, ry }, { 22_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
			fPrev.interactable.onClickName = "AnimEd_TrFieldPrev";
			UI::RegisterAction("AnimEd_TrFieldPrev", []() {
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				if (fds.Empty()) { return; }
				I32 idx = 0;
				for (I32 i = 0; i < (I32)fds.Size(); ++i) { if (fds[i].name == animNewTrackField) { idx = i; break; } }
				animNewTrackField = fds[(idx - 1 + (I32)fds.Size()) % (I32)fds.Size()].name;
				animatorEditorDirty = true;
			});

			String fieldDisplay = animNewTrackField;
			for (const FieldDesc& fd : compFields) { if (fd.name == animNewTrackField) { fieldDisplay = fd.displayName; break; } }
			Entity fLbl = UI::CreateText({ { fStartX + 24.0f, ry }, { halfW - 48.0f, 24_px } }, fieldDisplay, 11_px, false, true, ColTextPrimary, rightScroll.content);
			fLbl.GetComponent<UIText>().verticalCenter = true;
			fLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			fLbl.AddComponent<UIIgnoreHitTest>();

			Button fNext = UI::CreateButton({ { fStartX + halfW - 22.0f, ry }, { 22_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
			fNext.interactable.onClickName = "AnimEd_TrFieldNext";
			UI::RegisterAction("AnimEd_TrFieldNext", []() {
				Vector<FieldDesc> fds = GetAnimatableFields(animNewTrackComp);
				if (fds.Empty()) { return; }
				I32 idx = -1;
				for (I32 i = 0; i < (I32)fds.Size(); ++i) { if (fds[i].name == animNewTrackField) { idx = i; break; } }
				animNewTrackField = fds[(idx + 1) % (I32)fds.Size()].name;
				animatorEditorDirty = true;
			});
			ry += 28.0f;

			Button addTrBtn = UI::CreateButton({ { rPad, ry }, { rW, 24_px } }, "+ Add Property Track", ColPlayActive, rightScroll.content, true, true);
			addTrBtn.interactable.onClickName = "AnimEd_AddTrack";
			UI::RegisterAction("AnimEd_AddTrack", [clipIdx]() {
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
			});
			ry += 30.0f;

			for (U32 ti = 0; ti < static_cast<U32>(clip.propertyTracks.Size()); ++ti)
			{
				AnimationPropertyTrack& tr = clip.propertyTracks[ti];
				FieldDesc fDesc{};
				const bool hasMeta = FindAnimFieldDesc(tr.componentName, tr.fieldName, fDesc);
				const FieldType fType = hasMeta ? fDesc.type : FieldType::F32;

				Entity trHdr = UI::CreatePanel({ { rPad, ry }, { rW, 24_px } }, ColSurfaceAlt, rightScroll.content);
				SetBorderAnim(trHdr, 1.0f, ColAccentBlue, 3.0f);

				Entity trTitle = UI::CreateText({ { 6_px, 0_px }, { Math::Max(60.0f, rW - 196.0f), 24_px } },
					String(FORMAT, tr.componentName, ".", tr.fieldName), 11_px, false, true, ColTextPrimary, trHdr);
				trTitle.GetComponent<UIText>().verticalCenter = true;
				trTitle.AddComponent<UIIgnoreHitTest>();

				Button curveBtn = UI::CreateButton({ { rW - 186.0f, 2_px }, { 52_px, 20_px } }, CurveModeLabel(tr.curveMode), ColButtonIdle, trHdr, true, true);
				curveBtn.interactable.onClickName = String(FORMAT, "AnimEd_TrCurve_", ti);
				UI::RegisterAction(curveBtn.interactable.onClickName, [clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						AnimationPropertyTrack& t = editingAnimator.clips[clipIdx].propertyTracks[ti];
						t.curveMode = static_cast<AnimCurveMode>((static_cast<U8>(t.curveMode) + 1) % 3);
						animatorEditorDirty = true;
					}
				});

				Button relBtn = UI::CreateButton({ { rW - 130.0f, 2_px }, { 36_px, 20_px } }, tr.relative ? "Rel" : "Abs", tr.relative ? ColButtonActive : ColButtonIdle, trHdr, true, true);
				relBtn.interactable.onClickName = String(FORMAT, "AnimEd_TrRel_", ti);
				UI::RegisterAction(relBtn.interactable.onClickName, [clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						AnimationPropertyTrack& t = editingAnimator.clips[clipIdx].propertyTracks[ti];
						t.relative = !t.relative;
						animatorEditorDirty = true;
					}
				});

				Button addKfBtn = UI::CreateButton({ { rW - 90.0f, 2_px }, { 62_px, 20_px } }, "+ Key", ColPlayActive, trHdr, true, true);
				addKfBtn.interactable.onClickName = String(FORMAT, "AnimEd_TrAddKf_", ti);
				UI::RegisterAction(addKfBtn.interactable.onClickName, [clipIdx, ti]() {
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
				});

				Button delTrBtn = UI::CreateButton({ { rW - 24.0f, 2_px }, { 22_px, 20_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, trHdr, true, true);
				delTrBtn.interactable.onClickName = String(FORMAT, "AnimEd_TrDel_", ti);
				UI::RegisterAction(delTrBtn.interactable.onClickName, [clipIdx, ti]() {
					if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
					{
						editingAnimator.clips[clipIdx].propertyTracks.Remove(ti);
						animatorEditorDirty = true;
					}
				});
				ry += 28.0f;

				const F32 kx = rPad + 6.0f;
				const F32 kw = rW - 12.0f;

				{
					const F32 nhW = (kw - 8.0f) * 0.5f;
					Entity nAmpLbl = UI::CreateText({ { kx, ry }, { 64_px, 22_px } }, "Noise Amp:", 10_px, false, false, ColTextMuted, rightScroll.content);
					nAmpLbl.GetComponent<UIText>().verticalCenter = true;
					nAmpLbl.AddComponent<UIIgnoreHitTest>();

					Entity nAmpIn = UI::CreateTextInput({ { kx + 66.0f, ry }, { Math::Max(40.0f, nhW - 66.0f), 22_px } }, rightScroll.content, true);
					Registry::GetComponent<UITextInput>(nAmpIn.Id()).type = UITextInput::InputType::Float;
					SetInputAnim(nAmpIn, FmtAnimFloat(tr.noiseAmplitude, 2));
					String ampAct(FORMAT, "AnimEd_TrNAmp_", ti);
					Registry::GetComponent<UITextInput>(nAmpIn.Id()).onChangeName = ampAct;
					UI::RegisterAction(ampAct, [clipIdx, ti, nAmpIn]() {
						F32 v = 0.0f;
						if (clipIdx < (I32)editingAnimator.clips.Size() &&
							ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
							Registry::IsAlive(nAmpIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(nAmpIn.Id()).text, v))
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].noiseAmplitude = Math::Max(0.0f, v);
						}
					});

					Entity nFreqLbl = UI::CreateText({ { kx + nhW + 8.0f, ry }, { 60_px, 22_px } }, "Noise Hz:", 10_px, false, false, ColTextMuted, rightScroll.content);
					nFreqLbl.GetComponent<UIText>().verticalCenter = true;
					nFreqLbl.AddComponent<UIIgnoreHitTest>();

					Entity nFreqIn = UI::CreateTextInput({ { kx + nhW + 70.0f, ry }, { Math::Max(40.0f, nhW - 62.0f), 22_px } }, rightScroll.content, true);
					Registry::GetComponent<UITextInput>(nFreqIn.Id()).type = UITextInput::InputType::Float;
					SetInputAnim(nFreqIn, FmtAnimFloat(tr.noiseFrequency, 1));
					String freqAct(FORMAT, "AnimEd_TrNFrq_", ti);
					Registry::GetComponent<UITextInput>(nFreqIn.Id()).onChangeName = freqAct;
					UI::RegisterAction(freqAct, [clipIdx, ti, nFreqIn]() {
						F32 v = 4.0f;
						if (clipIdx < (I32)editingAnimator.clips.Size() &&
							ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
							Registry::IsAlive(nFreqIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(nFreqIn.Id()).text, v))
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].noiseFrequency = Math::Clamp(v, 0.05f, 60.0f);
						}
					});
					ry += 26.0f;
				}

				for (U32 ki = 0; ki < static_cast<U32>(tr.keyframes.Size()); ++ki)
				{
					AnimationPropertyKeyframe& kf = tr.keyframes[ki];

					Entity tLbl = UI::CreateText({ { kx, ry }, { 16_px, 22_px } }, "t:", 10_px, false, false, ColTextMuted, rightScroll.content);
					tLbl.GetComponent<UIText>().verticalCenter = true;
					tLbl.AddComponent<UIIgnoreHitTest>();

					Entity tIn = UI::CreateTextInput({ { kx + 18.0f, ry }, { 46_px, 22_px } }, rightScroll.content, true);
					Registry::GetComponent<UITextInput>(tIn.Id()).type = UITextInput::InputType::Float;
					SetInputAnim(tIn, FmtAnimFloat(kf.time, 2));
					Registry::GetComponent<UITextInput>(tIn.Id()).onChangeName = String(FORMAT, "AnimEd_KfT_", ti, "_", ki);
					Registry::GetComponent<UITextInput>(tIn.Id()).onSubmitName = String(FORMAT, "AnimEd_KfTSort_", ti);
					UI::RegisterAction(String(FORMAT, "AnimEd_KfT_", ti, "_", ki), [clipIdx, ti, ki, tIn]() {
						F32 v = 0.0f;
						if (clipIdx < (I32)editingAnimator.clips.Size() &&
							ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
							ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size() &&
							Registry::IsAlive(tIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(tIn.Id()).text, v))
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].time = Math::Clamp(v, 0.0f, 1.0f);
						}
					});
					UI::RegisterAction(String(FORMAT, "AnimEd_KfTSort_", ti), [clipIdx, ti]() {
						if (clipIdx < (I32)editingAnimator.clips.Size() && ti < editingAnimator.clips[clipIdx].propertyTracks.Size())
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].SortKeyframes();
							animatorEditorDirty = true;
						}
					});

					const F32 valX = kx + 70.0f;
					const F32 valW = Math::Max(60.0f, kw - 96.0f);

					if (fType == FieldType::Bool)
					{
						bool curB = (kf.value.x >= 0.5f);
						Button bTog = UI::CreateButton({ { valX, ry }, { 70_px, 22_px } }, curB ? "TRUE" : "FALSE", curB ? ColPlayActive : ColButtonIdle, rightScroll.content, true, true);
						bTog.interactable.onClickName = String(FORMAT, "AnimEd_KfB_", ti, "_", ki);
						UI::RegisterAction(bTog.interactable.onClickName, [clipIdx, ti, ki]() {
							AnimationPropertyKeyframe& k = editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki];
							k.value.x = (k.value.x >= 0.5f) ? 0.0f : 1.0f;
							animatorEditorDirty = true;
						});
					}
					else if (fType == FieldType::String || fType == FieldType::AssetTexture || fType == FieldType::AssetAudio || fType == FieldType::AssetPrefab || fType == FieldType::AssetAnimation)
					{
						Entity sIn = UI::CreateTextInput({ { valX, ry }, { valW, 22_px } }, rightScroll.content, true);
						SetInputAnim(sIn, kf.stringValue, "Value / Asset Key");
						Registry::GetComponent<UITextInput>(sIn.Id()).onChangeName = String(FORMAT, "AnimEd_KfS_", ti, "_", ki);
						UI::RegisterAction(String(FORMAT, "AnimEd_KfS_", ti, "_", ki), [clipIdx, ti, ki, sIn]() {
							if (Registry::IsAlive(sIn.Id()))
							{
								editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].stringValue = Registry::GetComponent<UITextInput>(sIn.Id()).text;
							}
						});
					}
					else
					{
						U32 comps = 1;
						if (fType == FieldType::Vec2) { comps = 2; }
						else if (fType == FieldType::Vec3 || fType == FieldType::Color3) { comps = 3; }
						else if (fType == FieldType::Vec4 || fType == FieldType::Color4) { comps = 4; }

						const bool isColor = (fType == FieldType::Color3 || fType == FieldType::Color4);
						F32 swatchW = isColor ? 22.0f : 0.0f;
						if (isColor)
						{
							Color swCol = {
								Math::Clamp(kf.value.x, 0.0f, 1.0f),
								Math::Clamp(kf.value.y, 0.0f, 1.0f),
								Math::Clamp(kf.value.z, 0.0f, 1.0f),
								(fType == FieldType::Color4) ? Math::Clamp(kf.value.w, 0.0f, 1.0f) : 1.0f
							};
							Entity sw = UI::CreatePanel({ { valX, ry + 1.0f }, { 18_px, 20_px } }, swCol, rightScroll.content);
							SetBorderAnim(sw, 1.0f, ColBorderSubtle, 2.0f);
							sw.AddComponent<UIIgnoreHitTest>();
						}

						const F32 numAreaW = valW - swatchW;
						const F32 elemW = (numAreaW - 4.0f * (F32)(comps - 1)) / (F32)comps;
						for (U32 ci = 0; ci < comps; ++ci)
						{
							Entity nIn = UI::CreateTextInput({ { valX + swatchW + ci * (elemW + 4.0f), ry }, { elemW, 22_px } }, rightScroll.content, true);
							Registry::GetComponent<UITextInput>(nIn.Id()).type = (fType == FieldType::I32 || fType == FieldType::U32)
								? UITextInput::InputType::Integer
								: UITextInput::InputType::Float;
							SetInputAnim(nIn, FmtAnimFloat(kf.value[ci], (fType == FieldType::I32 || fType == FieldType::U32) ? 0 : 2));
							String actName(FORMAT, "AnimEd_KfV_", ti, "_", ki, "_", ci);
							Registry::GetComponent<UITextInput>(nIn.Id()).onChangeName = actName;
							UI::RegisterAction(actName, [clipIdx, ti, ki, ci, nIn]() {
								F32 v = 0.0f;
								if (clipIdx < (I32)editingAnimator.clips.Size() &&
									ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
									ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size() &&
									Registry::IsAlive(nIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(nIn.Id()).text, v))
								{
									editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes[ki].value[ci] = v;
								}
							});
						}
					}

					Button delKf = UI::CreateButton({ { kx + kw - 22.0f, ry }, { 22_px, 22_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, rightScroll.content, true, true);
					delKf.interactable.onClickName = String(FORMAT, "AnimEd_KfDel_", ti, "_", ki);
					UI::RegisterAction(delKf.interactable.onClickName, [clipIdx, ti, ki]() {
						if (clipIdx < (I32)editingAnimator.clips.Size() &&
							ti < editingAnimator.clips[clipIdx].propertyTracks.Size() &&
							ki < editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Size())
						{
							editingAnimator.clips[clipIdx].propertyTracks[ti].keyframes.Remove(ki);
							animatorEditorDirty = true;
						}
					});
					ry += 26.0f;
				}
				ry += 6.0f;
			}

			if (clip.propertyTracks.Empty())
			{
				UI::CreateText({ { rPad, ry }, { rW, 20_px } }, "No property tracks yet. Add one above to animate lights, color, transform, etc.", 11_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
				ry += 24.0f;
			}
		}
	}
	else
	{
		if (editingAnimator.states.Empty()) { editingAnimStateIndex = -1; }
		else { editingAnimStateIndex = Math::Clamp(editingAnimStateIndex, 0, (I32)editingAnimator.states.Size() - 1); }

		UI::CreateText({ { lPad, ly }, { lW, 16_px } }, String(FORMAT, "PARAMETERS (", editingAnimator.parameters.Size(), ") - Test live below"), 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		ly += 19.0f;

		const F32 pBtnW = (lW - 12.0f) * 0.25f;
		auto MakeAddParamBtn = [&](U32 idx, const char* lbl, AnimParamType pt) {
			Button b = UI::CreateButton({ { lPad + (pBtnW + 4.0f) * (F32)idx, ly }, { pBtnW, 22_px } }, lbl, ColButtonIdle, leftScroll.content, true, true);
			b.interactable.onClickName = String(FORMAT, "AnimEd_AddP_", idx);
			UI::RegisterAction(b.interactable.onClickName, [pt]() {
				AnimParameterDef pd{};
				pd.name = String(FORMAT, "Param", editingAnimator.parameters.Size() + 1);
				pd.type = pt;
				editingAnimator.parameters.Push(Move(pd));
				ResetSimFromController(editingAnimator, animSimState, animSimParams, animPreviewFrameCursor, animPreviewTimer, animSimElapsed, animSimFinished);
				animatorEditorDirty = true;
			});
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

			Entity typeTag = UI::CreateText({ { lPad, ly }, { 34_px, 24_px } }, ParamTypeLabel(pd.type), 10_px, false, true, ColAccentBlue, leftScroll.content);
			typeTag.GetComponent<UIText>().verticalCenter = true;
			typeTag.AddComponent<UIIgnoreHitTest>();

			F32 nameW = Math::Max(60.0f, lW - 134.0f);
			Entity pNameIn = UI::CreateTextInput({ { lPad + 36.0f, ly }, { nameW, 24_px } }, leftScroll.content, true);
			SetInputAnim(pNameIn, pd.name);
			Registry::GetComponent<UITextInput>(pNameIn.Id()).onChangeName = String(FORMAT, "AnimEd_PName_", pi);
			UI::RegisterAction(String(FORMAT, "AnimEd_PName_", pi), [pi, pNameIn]() {
				if (pi < editingAnimator.parameters.Size() && Registry::IsAlive(pNameIn.Id()))
				{
					String oldN = editingAnimator.parameters[pi].name;
					String newN = Registry::GetComponent<UITextInput>(pNameIn.Id()).text;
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
			});

			F32 ctrlX = lPad + 40.0f + nameW;
			if (pd.type == AnimParamType::Bool)
			{
				bool curB = animSimParams.Contains(pd.name) ? animSimParams[pd.name].boolVal : pd.defaultBool;
				Button tog = UI::CreateButton({ { ctrlX, ly }, { 64_px, 24_px } }, curB ? "TRUE" : "FALSE", curB ? ColPlayActive : ColButtonIdle, leftScroll.content, true, true);
				tog.interactable.onClickName = String(FORMAT, "AnimEd_SimB_", pi);
				UI::RegisterAction(tog.interactable.onClickName, [pNameCopy]() {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Bool;
					pv.boolVal = !pv.boolVal;
					animatorEditorDirty = true;
				});
			}
			else if (pd.type == AnimParamType::Trigger)
			{
				Button fire = UI::CreateButton({ { ctrlX, ly }, { 64_px, 24_px } }, "Fire", ColEventBadge, leftScroll.content, true, true);
				fire.interactable.onClickName = String(FORMAT, "AnimEd_SimT_", pi);
				UI::RegisterAction(fire.interactable.onClickName, [pNameCopy]() {
					AnimParamValue& pv = animSimParams[pNameCopy];
					pv.type = AnimParamType::Trigger;
					pv.boolVal = true;
				});
			}
			else if (pd.type == AnimParamType::Float)
			{
				F32 curF = animSimParams.Contains(pd.name) ? animSimParams[pd.name].floatVal : pd.defaultFloat;
				Entity fIn = UI::CreateTextInput({ { ctrlX, ly }, { 64_px, 24_px } }, leftScroll.content, true);
				Registry::GetComponent<UITextInput>(fIn.Id()).type = UITextInput::InputType::Float;
				SetInputAnim(fIn, FmtAnimFloat(curF, 1));
				Registry::GetComponent<UITextInput>(fIn.Id()).onChangeName = String(FORMAT, "AnimEd_SimF_", pi);
				UI::RegisterAction(String(FORMAT, "AnimEd_SimF_", pi), [pNameCopy, fIn]() {
					F32 v = 0.0f;
					if (Registry::IsAlive(fIn.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(fIn.Id()).text, v))
					{
						AnimParamValue& pv = animSimParams[pNameCopy];
						pv.type = AnimParamType::Float;
						pv.floatVal = v;
					}
				});
			}
			else
			{
				I32 curI = animSimParams.Contains(pd.name) ? animSimParams[pd.name].intVal : pd.defaultInt;
				Entity iIn = UI::CreateTextInput({ { ctrlX, ly }, { 64_px, 24_px } }, leftScroll.content, true);
				Registry::GetComponent<UITextInput>(iIn.Id()).type = UITextInput::InputType::Integer;
				SetInputAnim(iIn, String(FORMAT, curI));
				Registry::GetComponent<UITextInput>(iIn.Id()).onChangeName = String(FORMAT, "AnimEd_SimI_", pi);
				UI::RegisterAction(String(FORMAT, "AnimEd_SimI_", pi), [pNameCopy, iIn]() {
					if (Registry::IsAlive(iIn.Id()))
					{
						AnimParamValue& pv = animSimParams[pNameCopy];
						pv.type = AnimParamType::Int;
						pv.intVal = static_cast<I32>(std::strtol(Registry::GetComponent<UITextInput>(iIn.Id()).text.CStr(), nullptr, 10));
					}
				});
			}

			Button delP = UI::CreateButton({ { lPad + lW - 22.0f, ly }, { 22_px, 24_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, leftScroll.content, true, true);
			delP.interactable.onClickName = String(FORMAT, "AnimEd_DelP_", pi);
			UI::RegisterAction(delP.interactable.onClickName, [pi]() {
				if (pi < editingAnimator.parameters.Size())
				{
					editingAnimator.parameters.Remove(pi);
					animatorEditorDirty = true;
				}
			});
			ly += 28.0f;
		}

		UI::CreatePanel({ { lPad, ly + 2.0f }, { lW, 1_px } }, ColBorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		ly += 10.0f;

		UI::CreateText({ { lPad, ly }, { lW - 72.0f, 22_px } }, String(FORMAT, "STATES (", editingAnimator.states.Size(), ")"), 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
		Button addStBtn = UI::CreateButton({ { lPad + lW - 68.0f, ly }, { 68_px, 22_px } }, "+ State", ColPlayActive, leftScroll.content, true, true);
		addStBtn.interactable.onClickName = "AnimEd_AddState";
		UI::RegisterAction("AnimEd_AddState", []() {
			AnimState st{};
			st.name = String(FORMAT, "State", editingAnimator.states.Size() + 1);
			st.clipName = editingAnimator.clips.Empty() ? String() : editingAnimator.clips[0].name;
			editingAnimator.states.Push(Move(st));
			editingAnimStateIndex = static_cast<I32>(editingAnimator.states.Size() - 1);
			if (editingAnimator.entryState.Empty()) { editingAnimator.entryState = editingAnimator.states.Back().name; }
			animatorEditorDirty = true;
		});
		ly += 26.0f;

		for (U32 si = 0; si < static_cast<U32>(editingAnimator.states.Size()); ++si)
		{
			const AnimState& st = editingAnimator.states[si];
			const bool isSel = ((I32)si == editingAnimStateIndex);
			const bool isEntry = (st.name == editingAnimator.entryState);

			Button sBtn = UI::CreateButton({ { lPad, ly }, { lW - 26.0f, 26_px } }, "", isSel ? ColButtonActive : ColSurfaceAlt, leftScroll.content, true, true);
			SetBorderAnim(sBtn.entity, isSel ? 1.5f : 1.0f, isSel ? ColSelectionGold : (isEntry ? ColAccentGreen : ColBorderSubtle), 3.0f);

			String sLbl = (isEntry ? "[ENTRY] " : "") + st.name + "  ->  " + st.clipName;
			Entity sTxt = UI::CreateText({ { 6_px, 0_px }, { lW - 38.0f, 26_px } }, sLbl, 11_px, false, true, ColTextPrimary, sBtn.entity);
			sTxt.GetComponent<UIText>().verticalCenter = true;
			sTxt.AddComponent<UIIgnoreHitTest>();

			sBtn.interactable.onClickName = String(FORMAT, "AnimEd_SelSt_", si);
			UI::RegisterAction(sBtn.interactable.onClickName, [si]() {
				editingAnimStateIndex = (I32)si;
				animatorEditorDirty = true;
			});

			Button delSt = UI::CreateButton({ { lPad + lW - 22.0f, ly + 1.0f }, { 22_px, 24_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, leftScroll.content, true, true);
			delSt.interactable.onClickName = String(FORMAT, "AnimEd_DelSt_", si);
			UI::RegisterAction(delSt.interactable.onClickName, [si]() {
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
			});
			ly += 30.0f;
		}

		if (editingAnimStateIndex >= 0 && editingAnimStateIndex < (I32)editingAnimator.states.Size())
		{
			AnimState& st = editingAnimator.states[editingAnimStateIndex];
			const I32 stIdx = editingAnimStateIndex;
			const String curStName = st.name;

			UI::CreateText({ { rPad, ry }, { rW - 104.0f, 22_px } }, String("SELECTED STATE: ") + st.name, 12_px, false, true, ColTextPrimary, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			Button setEntryBtn = UI::CreateButton(
				{ { rPad + rW - 100.0f, ry }, { 100_px, 22_px } },
				(editingAnimator.entryState == st.name) ? "Entry State" : "Set as Entry",
				(editingAnimator.entryState == st.name) ? ColPlayActive : ColButtonIdle,
				rightScroll.content, true, true
			);
			setEntryBtn.interactable.onClickName = "AnimEd_SetEntry";
			UI::RegisterAction("AnimEd_SetEntry", [stIdx]() {
				if (stIdx < (I32)editingAnimator.states.Size())
				{
					editingAnimator.entryState = editingAnimator.states[stIdx].name;
					animatorEditorDirty = true;
				}
			});
			ry += 28.0f;

			const F32 halfR = (rW - 8.0f) * 0.5f;
			UI::CreateText({ { rPad, ry }, { halfR, 14_px } }, "State Name", 10_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			UI::CreateText({ { rPad + halfR + 8.0f, ry }, { halfR, 14_px } }, "Speed Multiplier", 10_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 15.0f;

			Entity stNameIn = UI::CreateTextInput({ { rPad, ry }, { halfR, 24_px } }, rightScroll.content, true);
			SetInputAnim(stNameIn, st.name);
			Registry::GetComponent<UITextInput>(stNameIn.Id()).onChangeName = "AnimEd_StName";
			UI::RegisterAction("AnimEd_StName", [stIdx, stNameIn]() {
				if (stIdx < (I32)editingAnimator.states.Size() && Registry::IsAlive(stNameIn.Id()))
				{
					String oldN = editingAnimator.states[stIdx].name;
					String newN = Registry::GetComponent<UITextInput>(stNameIn.Id()).text;
					editingAnimator.states[stIdx].name = newN;
					if (editingAnimator.entryState == oldN) { editingAnimator.entryState = newN; }
					for (AnimTransition& tr : editingAnimator.transitions)
					{
						if (tr.fromState == oldN) { tr.fromState = newN; }
						if (tr.toState == oldN) { tr.toState = newN; }
					}
					if (animSimState == oldN) { animSimState = newN; }
				}
			});

			Entity stSpdIn = UI::CreateTextInput({ { rPad + halfR + 8.0f, ry }, { halfR, 24_px } }, rightScroll.content, true);
			Registry::GetComponent<UITextInput>(stSpdIn.Id()).type = UITextInput::InputType::Float;
			SetInputAnim(stSpdIn, FmtAnimFloat(st.speed, 2));
			Registry::GetComponent<UITextInput>(stSpdIn.Id()).onChangeName = "AnimEd_StSpd";
			UI::RegisterAction("AnimEd_StSpd", [stIdx, stSpdIn]() {
				F32 v = 1.0f;
				if (stIdx < (I32)editingAnimator.states.Size() && Registry::IsAlive(stSpdIn.Id()) &&
					TryFloatAnim(Registry::GetComponent<UITextInput>(stSpdIn.Id()).text, v))
				{
					editingAnimator.states[stIdx].speed = Math::Clamp(v, 0.0f, 10.0f);
				}
			});
			ry += 30.0f;

			UI::CreateText({ { rPad, ry }, { rW, 14_px } }, "Assigned Clip", 10_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 15.0f;

			Button cPrev = UI::CreateButton({ { rPad, ry }, { 24_px, 24_px } }, "<", ColButtonIdle, rightScroll.content, true, true);
			cPrev.interactable.onClickName = "AnimEd_StClipPrev";
			UI::RegisterAction("AnimEd_StClipPrev", [stIdx]() {
				if (stIdx >= (I32)editingAnimator.states.Size() || editingAnimator.clips.Empty()) { return; }
				AnimState& s = editingAnimator.states[stIdx];
				I32 idx = 0;
				for (I32 i = 0; i < (I32)editingAnimator.clips.Size(); ++i) { if (editingAnimator.clips[i].name == s.clipName) { idx = i; break; } }
				idx = (idx - 1 + (I32)editingAnimator.clips.Size()) % (I32)editingAnimator.clips.Size();
				s.clipName = editingAnimator.clips[idx].name;
				animatorEditorDirty = true;
			});

			Entity cLbl = UI::CreateText({ { rPad + 28.0f, ry }, { rW - 56.0f, 24_px } }, st.clipName.Empty() ? "(None)" : st.clipName, 11_px, false, true, ColTextPrimary, rightScroll.content);
			cLbl.GetComponent<UIText>().verticalCenter = true;
			cLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
			cLbl.AddComponent<UIIgnoreHitTest>();

			Button cNext = UI::CreateButton({ { rPad + rW - 24.0f, ry }, { 24_px, 24_px } }, ">", ColButtonIdle, rightScroll.content, true, true);
			cNext.interactable.onClickName = "AnimEd_StClipNext";
			UI::RegisterAction("AnimEd_StClipNext", [stIdx]() {
				if (stIdx >= (I32)editingAnimator.states.Size() || editingAnimator.clips.Empty()) { return; }
				AnimState& s = editingAnimator.states[stIdx];
				I32 idx = -1;
				for (I32 i = 0; i < (I32)editingAnimator.clips.Size(); ++i) { if (editingAnimator.clips[i].name == s.clipName) { idx = i; break; } }
				idx = (idx + 1) % (I32)editingAnimator.clips.Size();
				s.clipName = editingAnimator.clips[idx].name;
				animatorEditorDirty = true;
			});
			ry += 32.0f;

			UI::CreatePanel({ { rPad, ry }, { rW, 1_px } }, ColBorderSubtle, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 8.0f;

			UI::CreateText({ { rPad, ry }, { rW, 16_px } }, String(FORMAT, "TRANSITIONS FROM '", curStName, "' & ANY STATE (*)"), 11_px, false, true, ColAccentBlue, rightScroll.content).AddComponent<UIIgnoreHitTest>();
			ry += 20.0f;

			Button addTrBtn = UI::CreateButton({ { rPad, ry }, { halfR, 24_px } }, "+ Transition from State", ColPlayActive, rightScroll.content, true, true);
			addTrBtn.interactable.onClickName = "AnimEd_AddTr";
			UI::RegisterAction("AnimEd_AddTr", [curStName]() {
				if (editingAnimator.states.Empty()) { return; }
				AnimTransition tr{};
				tr.fromState = curStName;
				tr.toState = editingAnimator.states[0].name;
				for (const AnimState& s : editingAnimator.states) { if (s.name != curStName) { tr.toState = s.name; break; } }
				editingAnimator.transitions.Push(Move(tr));
				animatorEditorDirty = true;
			});

			Button addAnyBtn = UI::CreateButton({ { rPad + halfR + 8.0f, ry }, { halfR, 24_px } }, "+ From Any State (*)", ColButtonActive, rightScroll.content, true, true);
			addAnyBtn.interactable.onClickName = "AnimEd_AddTrAny";
			UI::RegisterAction("AnimEd_AddTrAny", [curStName]() {
				if (editingAnimator.states.Empty()) { return; }
				AnimTransition tr{};
				tr.fromState = "*";
				tr.toState = curStName;
				editingAnimator.transitions.Push(Move(tr));
				animatorEditorDirty = true;
			});
			ry += 30.0f;

			U32 shownTr = 0;
			for (U32 ti = 0; ti < static_cast<U32>(editingAnimator.transitions.Size()); ++ti)
			{
				AnimTransition& tr = editingAnimator.transitions[ti];
				if (tr.fromState != curStName && tr.fromState != "*") { continue; }
				++shownTr;

				const bool isAny = (tr.fromState == "*");
				Entity trHdr = UI::CreatePanel({ { rPad, ry }, { rW, 26_px } }, ColSurfaceAlt, rightScroll.content);
				SetBorderAnim(trHdr, 1.0f, isAny ? ColEventBadge : ColAccentBlue, 3.0f);

				Entity fromLbl = UI::CreateText({ { 6_px, 0_px }, { 100_px, 26_px } }, isAny ? "Any (*) ->" : (tr.fromState + " ->"), 11_px, false, true, isAny ? ColEventBadge : ColTextMuted, trHdr);
				fromLbl.GetComponent<UIText>().verticalCenter = true;
				fromLbl.AddComponent<UIIgnoreHitTest>();

				Button toPrev = UI::CreateButton({ { 108_px, 2_px }, { 22_px, 22_px } }, "<", ColButtonIdle, trHdr, true, true);
				toPrev.interactable.onClickName = String(FORMAT, "AnimEd_TrToP_", ti);
				UI::RegisterAction(toPrev.interactable.onClickName, [ti]() {
					if (editingAnimator.states.Empty()) { return; }
					AnimTransition& t = editingAnimator.transitions[ti];
					I32 idx = 0;
					for (I32 i = 0; i < (I32)editingAnimator.states.Size(); ++i) { if (editingAnimator.states[i].name == t.toState) { idx = i; break; } }
					idx = (idx - 1 + (I32)editingAnimator.states.Size()) % (I32)editingAnimator.states.Size();
					t.toState = editingAnimator.states[idx].name;
					animatorEditorDirty = true;
				});

				Entity toLbl = UI::CreateText({ { 132_px, 0_px }, { Math::Max(40.0f, rW - 186.0f), 26_px } }, tr.toState, 11_px, false, true, ColTextPrimary, trHdr);
				toLbl.GetComponent<UIText>().verticalCenter = true;
				toLbl.GetComponent<UIText>().alignment = TextAlignment::Center;
				toLbl.AddComponent<UIIgnoreHitTest>();

				Button toNext = UI::CreateButton({ { rW - 50.0f, 2_px }, { 22_px, 22_px } }, ">", ColButtonIdle, trHdr, true, true);
				toNext.interactable.onClickName = String(FORMAT, "AnimEd_TrToN_", ti);
				UI::RegisterAction(toNext.interactable.onClickName, [ti]() {
					if (editingAnimator.states.Empty()) { return; }
					AnimTransition& t = editingAnimator.transitions[ti];
					I32 idx = -1;
					for (I32 i = 0; i < (I32)editingAnimator.states.Size(); ++i) { if (editingAnimator.states[i].name == t.toState) { idx = i; break; } }
					idx = (idx + 1) % (I32)editingAnimator.states.Size();
					t.toState = editingAnimator.states[idx].name;
					animatorEditorDirty = true;
				});

				Button delTr = UI::CreateButton({ { rW - 24.0f, 2_px }, { 22_px, 22_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, trHdr, true, true);
				delTr.interactable.onClickName = String(FORMAT, "AnimEd_TrDel_", ti);
				UI::RegisterAction(delTr.interactable.onClickName, [ti]() {
					if (ti < editingAnimator.transitions.Size())
					{
						editingAnimator.transitions.Remove(ti);
						animatorEditorDirty = true;
					}
				});
				ry += 30.0f;

				const F32 tx = rPad + 6.0f;
				const F32 tw = rW - 12.0f;
				Entity exitCb = UI::CreateCheckbox({ { tx, ry + 2.0f }, { 16_px, 16_px } }, "Has Exit Time", tr.hasExitTime, rightScroll.content, true);
				Registry::GetComponent<UICheckbox>(exitCb.Id()).onToggleName = String(FORMAT, "AnimEd_TrEx_", ti);
				UI::RegisterAction(String(FORMAT, "AnimEd_TrEx_", ti), [ti, exitCb]() {
					if (ti < editingAnimator.transitions.Size() && Registry::IsAlive(exitCb.Id()))
					{
						editingAnimator.transitions[ti].hasExitTime = Registry::GetComponent<UICheckbox>(exitCb.Id()).checked;
						animatorEditorDirty = true;
					}
				});

				if (tr.hasExitTime)
				{
					Entity exIn = UI::CreateTextInput({ { tx + 118.0f, ry }, { 56_px, 22_px } }, rightScroll.content, true);
					Registry::GetComponent<UITextInput>(exIn.Id()).type = UITextInput::InputType::Float;
					SetInputAnim(exIn, FmtAnimFloat(tr.exitTime, 2));
					Registry::GetComponent<UITextInput>(exIn.Id()).onChangeName = String(FORMAT, "AnimEd_TrExT_", ti);
					UI::RegisterAction(String(FORMAT, "AnimEd_TrExT_", ti), [ti, exIn]() {
						F32 v = 1.0f;
						if (ti < editingAnimator.transitions.Size() && Registry::IsAlive(exIn.Id()) &&
							TryFloatAnim(Registry::GetComponent<UITextInput>(exIn.Id()).text, v))
						{
							editingAnimator.transitions[ti].exitTime = Math::Clamp(v, 0.0f, 1.0f);
						}
					});
				}

				Button addCondBtn = UI::CreateButton({ { tx + tw - 96.0f, ry }, { 96_px, 22_px } }, "+ Condition", ColButtonIdle, rightScroll.content, true, true);
				addCondBtn.interactable.onClickName = String(FORMAT, "AnimEd_AddCond_", ti);
				UI::RegisterAction(addCondBtn.interactable.onClickName, [ti]() {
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
				});
				ry += 26.0f;

				for (U32 ci = 0; ci < static_cast<U32>(tr.conditions.Size()); ++ci)
				{
					AnimCondition& cond = tr.conditions[ci];
					const AnimParameterDef* pDef = editingAnimator.FindParameter(cond.paramName);
					const AnimParamType pType = pDef ? pDef->type : AnimParamType::Bool;

					const F32 pColW = Math::Max(80.0f, tw - 178.0f);
					Button pPick = UI::CreateButton({ { tx, ry }, { pColW, 22_px } }, cond.paramName.Empty() ? "(Param)" : cond.paramName, ColSurfaceAlt, rightScroll.content, true, true);
					SetBorderAnim(pPick.entity, 1.0f, ColBorderSubtle, 3.0f);
					pPick.interactable.onClickName = String(FORMAT, "AnimEd_CP_", ti, "_", ci);
					UI::RegisterAction(pPick.interactable.onClickName, [ti, ci]() {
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
					});

					Button opBtn = UI::CreateButton({ { tx + pColW + 4.0f, ry }, { 54_px, 22_px } }, CompareOpLabel(cond.op), ColButtonIdle, rightScroll.content, true, true);
					opBtn.interactable.onClickName = String(FORMAT, "AnimEd_COp_", ti, "_", ci);
					UI::RegisterAction(opBtn.interactable.onClickName, [ti, ci, pType]() {
						AnimCondition& c = editingAnimator.transitions[ti].conditions[ci];
						c.op = CycleCompareOp(c.op, pType, 1);
						animatorEditorDirty = true;
					});

					const F32 valX = tx + pColW + 62.0f;
					if (pType == AnimParamType::Trigger)
					{
						Entity tLbl = UI::CreateText({ { valX, ry }, { 88_px, 22_px } }, "(Auto-resets)", 10_px, false, true, ColTextMuted, rightScroll.content);
						tLbl.GetComponent<UIText>().verticalCenter = true;
						tLbl.AddComponent<UIIgnoreHitTest>();
					}
					else if (pType == AnimParamType::Bool)
					{
						Button bVal = UI::CreateButton({ { valX, ry }, { 88_px, 22_px } }, cond.boolValue ? "true" : "false", cond.boolValue ? ColPlayActive : ColButtonIdle, rightScroll.content, true, true);
						bVal.interactable.onClickName = String(FORMAT, "AnimEd_CB_", ti, "_", ci);
						UI::RegisterAction(bVal.interactable.onClickName, [ti, ci]() {
							editingAnimator.transitions[ti].conditions[ci].boolValue = !editingAnimator.transitions[ti].conditions[ci].boolValue;
							animatorEditorDirty = true;
						});
					}
					else if (pType == AnimParamType::Float)
					{
						Entity fVal = UI::CreateTextInput({ { valX, ry }, { 88_px, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(fVal.Id()).type = UITextInput::InputType::Float;
						SetInputAnim(fVal, FmtAnimFloat(cond.floatValue, 2));
						Registry::GetComponent<UITextInput>(fVal.Id()).onChangeName = String(FORMAT, "AnimEd_CF_", ti, "_", ci);
						UI::RegisterAction(String(FORMAT, "AnimEd_CF_", ti, "_", ci), [ti, ci, fVal]() {
							F32 v = 0.0f;
							if (Registry::IsAlive(fVal.Id()) && TryFloatAnim(Registry::GetComponent<UITextInput>(fVal.Id()).text, v))
							{
								editingAnimator.transitions[ti].conditions[ci].floatValue = v;
							}
						});
					}
					else
					{
						Entity iVal = UI::CreateTextInput({ { valX, ry }, { 88_px, 22_px } }, rightScroll.content, true);
						Registry::GetComponent<UITextInput>(iVal.Id()).type = UITextInput::InputType::Integer;
						SetInputAnim(iVal, String(FORMAT, cond.intValue));
						Registry::GetComponent<UITextInput>(iVal.Id()).onChangeName = String(FORMAT, "AnimEd_CI_", ti, "_", ci);
						UI::RegisterAction(String(FORMAT, "AnimEd_CI_", ti, "_", ci), [ti, ci, iVal]() {
							if (Registry::IsAlive(iVal.Id()))
							{
								editingAnimator.transitions[ti].conditions[ci].intValue = static_cast<I32>(std::strtol(Registry::GetComponent<UITextInput>(iVal.Id()).text.CStr(), nullptr, 10));
							}
						});
					}

					Button delC = UI::CreateButton({ { tx + tw - 22.0f, ry }, { 22_px, 22_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, rightScroll.content, true, true);
					delC.interactable.onClickName = String(FORMAT, "AnimEd_CDel_", ti, "_", ci);
					UI::RegisterAction(delC.interactable.onClickName, [ti, ci]() {
						if (ti < editingAnimator.transitions.Size() && ci < editingAnimator.transitions[ti].conditions.Size())
						{
							editingAnimator.transitions[ti].conditions.Remove(ci);
							animatorEditorDirty = true;
						}
					});

					ry += 26.0f;
				}
				ry += 6.0f;
			}

			if (shownTr == 0)
			{
				UI::CreateText({ { rPad, ry }, { rW, 24_px } }, "No transitions from this state yet.", 11_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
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
		Button delAnimBtn = UI::CreateButton({ { pad, footY }, { 130_px, 32_px } }, "Delete Animator", ColStopActive, animatorEditorCard, true, true);
		delAnimBtn.interactable.onClickName = "AnimEd_Delete";
		UI::RegisterAction("AnimEd_Delete", []() {
			if (editingAnimatorOriginalId != InvalidAssetId)
			{
				AnimationManager::DeleteController(editingAnimatorOriginalId);
				SetStatusToast("Deleted animation controller.");
			}
			UI::ClearFocus();
			SetHiddenAnim(animatorEditorBackdrop, true);
			entityPaletteDirty = true;
		});
	}

	Button saveAnimBtn = UI::CreateButton({ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 32_px } }, "Save Animator", ColPlayActive, animatorEditorCard, true, true);
	saveAnimBtn.interactable.onClickName = "AnimEd_Save";
	UI::RegisterAction("AnimEd_Save", []() {
		if (!IsValidAnimFileName(editingAnimator.name))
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
			prefabEditorDirty = !Registry::HasComponent<UIHidden>(prefabEditorBackdrop.Id());
			animatorEditorDirty = true;
		}
		else
		{
			SetStatusToast("Failed to save animator file.", true);
		}
	});

	Button closeAnimBtn = UI::CreateButton({ { cardW - pad - footBtnW, footY }, { footBtnW, 32_px } }, "Close", ColButtonIdle, animatorEditorCard, true, true);
	closeAnimBtn.interactable.onClickName = "AnimEd_Close";
	UI::RegisterAction("AnimEd_Close", []() {
		UI::ClearFocus();
		SetHiddenAnim(animatorEditorBackdrop, true);
	});

	MarkNoSerAnim(animatorEditorBackdrop);
	if (!Registry::HasComponent<UIHidden>(animatorEditorBackdrop.Id()))
	{
		UI::BringWindowToFront(animatorEditorBackdrop.Id());
	}

	UpdateAnimatorPreview();
}

