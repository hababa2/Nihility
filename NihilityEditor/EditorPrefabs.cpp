#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Prefab.hpp"
#include "Physics/Physics.hpp"
#include "Rendering/Renderer.hpp"
#include "Platform/Input.hpp"
#include "Core/Logger.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"


#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>

namespace
{
	using EditorTheme::Surface;
	using EditorTheme::SurfaceAlt;
	using EditorTheme::BorderSubtle;
	using EditorTheme::ButtonIdle;
	using EditorTheme::ButtonActive;
	using EditorTheme::PlayActive;
	using EditorTheme::StopActive;
	using EditorTheme::TextPrimary;
	using EditorTheme::TextMuted;
	using EditorTheme::SelectionGold;

	const Color& ColSurface        = Surface;
	const Color& ColSurfaceAlt     = SurfaceAlt;
	const Color  ColSurfaceCard    = { 0.145f, 0.148f, 0.175f, 1.0f };
	const Color& ColBorderSubtle   = BorderSubtle;
	const Color& ColButtonIdle     = ButtonIdle;
	const Color& ColButtonActive   = ButtonActive;
	const Color& ColPlayActive     = PlayActive;
	const Color& ColStopActive     = StopActive;
	const Color& ColTextPrimary    = TextPrimary;
	const Color& ColTextMuted      = TextMuted;
	const Color& ColSelectionGold  = SelectionGold;
	const Color  ColPrefabBlue     = { 0.26f, 0.56f, 0.92f, 1.0f };
	const Color  ColPrefabBannerBg = { 0.14f, 0.23f, 0.34f, 1.0f };
	const Color& ColOverrideAccent = EditorTheme::AccentBlue;

	inline bool IsValidPrefabFileName(StringView name) { return EditorUI::IsValidFileName(name); }
	inline void SetHidden(Entity entity, bool hidden) { EditorUI::SetHidden(entity, hidden); }
	inline void MarkNoSerSubtree(Entity root) { EditorUI::MarkNoSerialization(root); }

	Color CategoryAccentColor(StringView category, bool isAddedOverride = false)
	{
		if (isAddedOverride) { return ColOverrideAccent; }
		switch (Hash(category))
		{
		case "Rendering"_Hash: return { 0.30f, 0.58f, 0.90f, 1.0f };
		case "Physics"_Hash:   return { 0.28f, 0.72f, 0.44f, 1.0f };
		case "Audio"_Hash:     return { 0.66f, 0.42f, 0.88f, 1.0f };
		case "Effects"_Hash:   return { 0.92f, 0.48f, 0.24f, 1.0f };
		default:               return { 0.86f, 0.64f, 0.26f, 1.0f };
		}
	}
	inline void SetBorder(Entity entity, F32 thickness, const Color& color, F32 radius = -1.0f) { EditorUI::SetBorder(entity, thickness, color, radius); }
	inline void SetInputVal(Entity inputEntity, const String& value, const String& hint = "") { EditorUI::SetInputValue(inputEntity, value, hint); }
	inline String FmtFloat(F32 value, I32 decimals = 1) { return EditorUI::FormatFloat(value, decimals); }
	inline bool TryParseFloat(const String& s, F32& outVal) { return EditorUI::TryParseFloat(s, outVal); }

	bool IsShiftHeld()
	{
		return Input::ButtonDown(ButtonCode::Shift) ||
			Input::ButtonDown(ButtonCode::LShift) ||
			Input::ButtonDown(ButtonCode::RShift);
	}

	void AppendEntitySubtree(U32 entityId, U32 depth, Vector<std::pair<U32, U32>>& outOrdered, Hashset<U32>& visited)
	{
		if (!Registry::IsAlive(entityId) || visited.Contains(entityId) || depth > 16u) { return; }
		visited.Insert(entityId);
		outOrdered.Push({ entityId, depth });
		const Vector<U32>& children = Registry::GetChildren(entityId);
		for (U32 childId : children)
		{
			AppendEntitySubtree(childId, depth + 1u, outOrdered, visited);
		}
	}

	Vector<std::pair<U32, U32>> BuildHierarchicalEntityList(const Vector<U32>& sceneEnts)
	{
		Vector<std::pair<U32, U32>> ordered;
		ordered.Reserve(sceneEnts.Size());
		Hashset<U32> visited;

		SparseSet<EntityHierarchy>& hierSet = Registry::GetSet<EntityHierarchy>();
		Vector<U32> roots;
		roots.Reserve(sceneEnts.Size());
		for (U32 id : sceneEnts)
		{
			if (Registry::GetParent(id) == U32_MAX)
			{
				roots.Push(id);
			}
		}

		std::sort(roots.begin(), roots.end(), [&hierSet](U32 a, U32 b) {
			const I32 oa = hierSet.Has(a) ? hierSet.Get(a).sortOrder : I32_MAX;
			const I32 ob = hierSet.Has(b) ? hierSet.Get(b).sortOrder : I32_MAX;
			if (oa != ob) { return oa < ob; }
			return a < b;
		});

		for (U32 id : roots)
		{
			AppendEntitySubtree(id, 0u, ordered, visited);
		}
		for (U32 id : sceneEnts)
		{
			if (!visited.Contains(id))
			{
				AppendEntitySubtree(id, 0u, ordered, visited);
			}
		}
		return ordered;
	}

	String GetEntityDisplayName(U32 entityId)
	{
		if (!Registry::IsAlive(entityId)) { return "Invalid"; }
		if (Registry::HasComponent<EntityName>(entityId))
		{
			const String& n = Registry::GetComponent<EntityName>(entityId).name;
			if (!n.Empty()) { return n; }
		}
		if (Registry::HasComponent<PlayerController>(entityId)) { return "Player"; }
		if (Registry::HasComponent<PointLight>(entityId) && !Registry::HasComponent<SpriteComponent>(entityId))
		{
			return String(FORMAT, "Point Light #", entityId);
		}
		if (Registry::HasComponent<SpriteComponent>(entityId))
		{
			return String(FORMAT, "Sprite #", entityId);
		}
		return String(FORMAT, "Entity #", entityId);
	}

	Vector2 GetEntityVisualHalfExtents(U32 entityId)
	{
		const F32 unitPx = Tilemap::UnitSize();
		if (!Registry::IsAlive(entityId)) { return { unitPx * 0.5f, unitPx * 0.5f }; }
		if (Registry::HasComponent<SpriteComponent>(entityId))
		{
			const Vector2 sc = Math::Abs(Registry::GetTransform(entityId).scale) * unitPx;
			return { Math::Max(6.0f, sc.x * 0.5f), Math::Max(6.0f, sc.y * 0.5f) };
		}
		if (Registry::HasComponent<ColliderAABB>(entityId))
		{
			const Vector2 he = Math::Abs(Registry::GetComponent<ColliderAABB>(entityId).halfExtents) * unitPx;
			return { Math::Max(6.0f, he.x), Math::Max(6.0f, he.y) };
		}
		return { unitPx * 0.5f, unitPx * 0.5f };
	}

	void BuildReflectedComponentFields(
		Entity parentContent,
		const ComponentMeta& meta,
		U32 targetEntityId,
		PrefabComponentData* prefabComp,
		F32 x,
		F32& y,
		F32 width,
		const String& actionPrefix,
		Function<void(StringView fieldName, const String& newTextValue)> onFieldChangedIn,
		Function<void(StringView fieldName)> onRevertFieldIn,
		const PrefabInstance* prefabInst)
	{
		auto onFieldChanged = std::make_shared<Function<void(StringView, const String&)>>(Move(onFieldChangedIn));
		auto onRevertField = std::make_shared<Function<void(StringView)>>(Move(onRevertFieldIn));
		void* livePtr = (targetEntityId != U32_MAX && meta.getRaw) ? meta.getRaw(targetEntityId) : nullptr;
		void* tempPtr = nullptr;

		if (!livePtr && prefabComp && meta.createDefault && meta.destroyInstance)
		{
			tempPtr = meta.createDefault();
			for (const FieldDesc& field : meta.fields)
			{
				if (const String* val = prefabComp->fields.Get(field.name))
				{
					ComponentReflection::TextToField(tempPtr, field, *val);
				}
			}
			livePtr = tempPtr;
		}

		if (!livePtr)
		{
			if (meta.fields.Empty())
			{
				Entity markerTxt = UI::CreateText({ { x, y }, { width, 16_px } }, "(No editable properties)", 11_px, false, false, ColTextMuted, parentContent);
				markerTxt.AddComponent<UIIgnoreHitTest>();
				y += 18.0f;
			}
			return;
		}

		if (meta.fields.Empty())
		{
			Entity markerTxt = UI::CreateText({ { x, y }, { width, 16_px } }, "(Tag / Physics component)", 11_px, false, false, ColTextMuted, parentContent);
			markerTxt.AddComponent<UIIgnoreHitTest>();
			y += 18.0f;
		}

		String activeGroup;
		for (U32 fi = 0; fi < static_cast<U32>(meta.fields.Size()); ++fi)
		{
			const FieldDesc& field = meta.fields[fi];
			if (!field.group.Empty() && field.group != activeGroup)
			{
				if (fi > 0) { y += 4.0f; }
				activeGroup = field.group;
				Entity div = UI::CreatePanel({ { x, y }, { width, 1_px } }, { 0.24f, 0.28f, 0.36f, 0.9f }, parentContent);
				div.AddComponent<UIIgnoreHitTest>();
				y += 4.0f;
				Entity grpLbl = UI::CreateText({ { x, y }, { width, 15_px } }, field.group, 10_px, false, false, { 0.62f, 0.76f, 0.94f, 1.0f }, parentContent);
				grpLbl.AddComponent<UIIgnoreHitTest>();
				y += 17.0f;
			}
			const U8* fieldPtr = static_cast<const U8*>(livePtr) + field.offset;
			const bool isOverridden = prefabInst && prefabInst->IsFieldOverridden(meta.name, field.name);
			const Color labelColor = isOverridden ? ColOverrideAccent : ColTextMuted;
			const String fKey(FORMAT, actionPrefix, "_", fi);
			const String fieldNameStr = field.name;

			auto AddRevertMiniBtn = [&](F32 rowY) -> F32
			{
				if (!isOverridden || !(*onRevertField)) { return 0.0f; }
				Button rb = UI::CreateButton({ { x + width - 20.0f, rowY }, { 20_px, 18_px } }, "R", { 0.18f, 0.32f, 0.48f, 1.0f }, parentContent, true, true);
				rb.interactable.onClickName = fKey + "_Rev";
				UI::RegisterAction(rb.interactable.onClickName, [onRevertField, fieldNameStr]() {
					(*onRevertField)(fieldNameStr);
				});
				return 24.0f;
			};

			switch (field.type)
			{
			case FieldType::Bool:
			{
				bool curVal = *reinterpret_cast<const bool*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				Entity cb = UI::CreateCheckbox({ { x, y }, { 18_px, 18_px } }, field.displayName, curVal, parentContent, true);
				if (isOverridden && Registry::HasComponent<UIPanel>(cb.Id()))
				{
					SetBorder(cb, 1.5f, ColOverrideAccent, 3.0f);
				}
				Registry::GetComponent<UICheckbox>(cb.Id()).onToggleName = fKey + "_Bool";
				UI::RegisterAction(fKey + "_Bool", [cb, onFieldChanged, fieldNameStr]() {
					if (!Registry::IsAlive(cb.Id())) { return; }
					bool checked = Registry::GetComponent<UICheckbox>(cb.Id()).checked;
					(*onFieldChanged)(fieldNameStr, checked ? "true" : "false");
				});
				(void)revW;
				y += 24.0f;
			} break;

			case FieldType::I32:
			case FieldType::U32:
			{
				I64 curVal = (field.type == FieldType::I32)
					? static_cast<I64>(*reinterpret_cast<const I32*>(fieldPtr))
					: static_cast<I64>(*reinterpret_cast<const U32*>(fieldPtr));

				F32 revW = AddRevertMiniBtn(y + 2.0f);
				F32 usableW = width - revW;
				F32 lblW = Math::Min(90.0f, usableW * 0.45f);
				F32 inW = Math::Max(44.0f, usableW - lblW - 4.0f);

				Entity lbl = UI::CreateText({ { x, y }, { lblW, 24_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.GetComponent<UIText>().verticalCenter = true;
				lbl.AddComponent<UIIgnoreHitTest>();

				Entity inp = UI::CreateTextInput({ { x + lblW + 4.0f, y }, { inW, 24_px } }, parentContent, true);
				Registry::GetComponent<UITextInput>(inp.Id()).type = UITextInput::InputType::Integer;
				SetInputVal(inp, String(FORMAT, curVal));
				Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = fKey + "_Int";
				UI::RegisterAction(fKey + "_Int", [inp, onFieldChanged, fieldNameStr]() {
					if (!Registry::IsAlive(inp.Id())) { return; }
					const String& txt = Registry::GetComponent<UITextInput>(inp.Id()).text;
					if (!txt.Empty() && txt != "-")
					{
						(*onFieldChanged)(fieldNameStr, txt);
					}
				});
				y += 28.0f;
			} break;

			case FieldType::F32:
			{
				F32 curVal = *reinterpret_cast<const F32*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				F32 usableW = width - revW;

				if (field.HasRange())
				{
					Entity lbl = UI::CreateText({ { x, y }, { usableW * 0.58f, 16_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
					lbl.AddComponent<UIIgnoreHitTest>();

					Entity valTxt = UI::CreateText({ { x + usableW * 0.58f, y }, { usableW * 0.42f, 16_px } }, FmtFloat(curVal, 2), 11_px, false, true, ColTextPrimary, parentContent);
					valTxt.GetComponent<UIText>().alignment = TextAlignment::Right;
					valTxt.AddComponent<UIIgnoreHitTest>();
					y += 17.0f;

					Entity sl = UI::CreateSlider({ { x, y }, { width, 12_px } }, field.minVal, field.maxVal, Math::Clamp(curVal, field.minVal, field.maxVal), parentContent, true);
					Registry::GetComponent<UISlider>(sl.Id()).onValueChangedName = fKey + "_Sl";
					UI::RegisterAction(fKey + "_Sl", [sl, valTxt, onFieldChanged, fieldNameStr]() {
						if (!Registry::IsAlive(sl.Id())) { return; }
						F32 v = Registry::GetComponent<UISlider>(sl.Id()).value;
						if (Registry::IsAlive(valTxt.Id()))
						{
							Registry::GetComponent<UIText>(valTxt.Id()).text = FmtFloat(v, 2);
						}
						(*onFieldChanged)(fieldNameStr, FmtFloat(v, 2));
					});
					y += 18.0f;
				}
				else
				{
					F32 lblW = Math::Min(90.0f, usableW * 0.45f);
					F32 inW = Math::Max(44.0f, usableW - lblW - 4.0f);
					Entity lbl = UI::CreateText({ { x, y }, { lblW, 24_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
					lbl.GetComponent<UIText>().verticalCenter = true;
					lbl.AddComponent<UIIgnoreHitTest>();

					Entity inp = UI::CreateTextInput({ { x + lblW + 4.0f, y }, { inW, 24_px } }, parentContent, true);
					Registry::GetComponent<UITextInput>(inp.Id()).type = UITextInput::InputType::Float;
					SetInputVal(inp, FmtFloat(curVal, 2));
					Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = fKey + "_F32";
					UI::RegisterAction(fKey + "_F32", [inp, onFieldChanged, fieldNameStr]() {
						if (!Registry::IsAlive(inp.Id())) { return; }
						F32 parsed = 0.0f;
						if (TryParseFloat(Registry::GetComponent<UITextInput>(inp.Id()).text, parsed))
						{
							(*onFieldChanged)(fieldNameStr, FmtFloat(parsed, 2));
						}
					});
					y += 28.0f;
				}
			} break;

			case FieldType::Vec2:
			{
				const Vector2 curVal = *reinterpret_cast<const Vector2*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				Entity lbl = UI::CreateText({ { x, y }, { width - revW, 15_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();
				y += 16.0f;

				F32 halfW = (width - 6.0f) * 0.5f;
				Entity inX = UI::CreateTextInput({ { x, y }, { halfW, 24_px } }, parentContent, true);
				Registry::GetComponent<UITextInput>(inX.Id()).type = UITextInput::InputType::Float;
				SetInputVal(inX, FmtFloat(curVal.x, 1), "X");

				Entity inY = UI::CreateTextInput({ { x + halfW + 6.0f, y }, { halfW, 24_px } }, parentContent, true);
				Registry::GetComponent<UITextInput>(inY.Id()).type = UITextInput::InputType::Float;
				SetInputVal(inY, FmtFloat(curVal.y, 1), "Y");

				auto HandleVec2 = [inX, inY, onFieldChanged, fieldNameStr]() {
					if (!Registry::IsAlive(inX.Id()) || !Registry::IsAlive(inY.Id())) { return; }
					F32 vx = 0.0f, vy = 0.0f;
					if (TryParseFloat(Registry::GetComponent<UITextInput>(inX.Id()).text, vx) &&
						TryParseFloat(Registry::GetComponent<UITextInput>(inY.Id()).text, vy))
					{
						(*onFieldChanged)(fieldNameStr, String(FORMAT, FmtFloat(vx, 2), ", ", FmtFloat(vy, 2)));
					}
				};
				Registry::GetComponent<UITextInput>(inX.Id()).onChangeName = fKey + "_V2X";
				Registry::GetComponent<UITextInput>(inY.Id()).onChangeName = fKey + "_V2Y";
				UI::RegisterAction(fKey + "_V2X", HandleVec2);
				UI::RegisterAction(fKey + "_V2Y", HandleVec2);
				y += 28.0f;
			} break;

			case FieldType::Vec3:
			case FieldType::Color3:
			{
				const Vector3 curVal = *reinterpret_cast<const Vector3*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				F32 usableW = width - revW;

				Entity lbl = UI::CreateText({ { x, y }, { usableW * 0.5f, 16_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();

				Entity swatch{};
				if (field.type == FieldType::Color3)
				{
					swatch = UI::CreatePanel({ { x + usableW * 0.5f, y }, { usableW * 0.5f, 16_px } }, { curVal.x, curVal.y, curVal.z, 1.0f }, parentContent);
					SetBorder(swatch, 1.0f, ColBorderSubtle, 3.0f);
					swatch.AddComponent<UIIgnoreHitTest>();
				}
				y += 18.0f;

				std::shared_ptr<Vector3> statePtr = std::make_shared<Vector3>(curVal);
				const char* chNames[3] = { field.type == FieldType::Color3 ? "R" : "X", field.type == FieldType::Color3 ? "G" : "Y", field.type == FieldType::Color3 ? "B" : "Z" };
				const Color chCols[3] = { { 0.88f, 0.28f, 0.28f, 1.0f }, { 0.28f, 0.82f, 0.36f, 1.0f }, { 0.30f, 0.58f, 0.96f, 1.0f } };

				for (U32 c = 0; c < 3; ++c)
				{
					Entity chLbl = UI::CreateText({ { x, y }, { 14_px, 14_px } }, chNames[c], 10_px, false, false, ColTextMuted, parentContent);
					chLbl.AddComponent<UIIgnoreHitTest>();

					F32 slW = Math::Max(40.0f, width - 50.0f);
					Entity sl = UI::CreateSlider({ { x + 16.0f, y + 1.0f }, { slW, 12_px } }, 0.0f, 1.0f, Math::Clamp(curVal[c], 0.0f, 1.0f), parentContent, true);
					UISlider& sc = Registry::GetComponent<UISlider>(sl.Id());
					if (sc.fillEntity != U32_MAX && Registry::IsAlive(sc.fillEntity))
					{
						Registry::GetComponent<UIPanel>(sc.fillEntity).color = chCols[c];
					}

					Entity vTxt = UI::CreateText({ { x + width - 32.0f, y }, { 32_px, 14_px } }, FmtFloat(curVal[c], 2), 10_px, false, true, ColTextPrimary, parentContent);
					vTxt.GetComponent<UIText>().alignment = TextAlignment::Right;
					vTxt.AddComponent<UIIgnoreHitTest>();

					String chAct(FORMAT, fKey, "_C3_", c);
					sc.onValueChangedName = chAct;
					UI::RegisterAction(chAct, [sl, vTxt, swatch, statePtr, c, onFieldChanged, fieldNameStr]() {
						if (!Registry::IsAlive(sl.Id())) { return; }
						F32 v = Registry::GetComponent<UISlider>(sl.Id()).value;
						(*statePtr)[c] = v;
						if (Registry::IsAlive(vTxt.Id())) { Registry::GetComponent<UIText>(vTxt.Id()).text = FmtFloat(v, 2); }
						if (swatch.Valid() && Registry::IsAlive(swatch.Id()))
						{
							Registry::GetComponent<UIPanel>(swatch.Id()).color = { statePtr->x, statePtr->y, statePtr->z, 1.0f };
						}
						(*onFieldChanged)(fieldNameStr, String(FORMAT, FmtFloat(statePtr->x, 2), ", ", FmtFloat(statePtr->y, 2), ", ", FmtFloat(statePtr->z, 2)));
					});
					y += 17.0f;
				}
				y += 3.0f;
			} break;

			case FieldType::Vec4:
			case FieldType::Color4:
			{
				const Vector4 curVal = *reinterpret_cast<const Vector4*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				F32 usableW = width - revW;

				Entity lbl = UI::CreateText({ { x, y }, { usableW * 0.5f, 16_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();

				Entity swatch{};
				if (field.type == FieldType::Color4)
				{
					swatch = UI::CreatePanel({ { x + usableW * 0.5f, y }, { usableW * 0.5f, 16_px } }, { curVal.x, curVal.y, curVal.z, curVal.w }, parentContent);
					SetBorder(swatch, 1.0f, ColBorderSubtle, 3.0f);
					swatch.AddComponent<UIIgnoreHitTest>();
				}
				y += 18.0f;

				std::shared_ptr<Vector4> statePtr = std::make_shared<Vector4>(curVal);
				const char* chNames[4] = { "R", "G", "B", "A" };
				const Color chCols[4] = { { 0.88f, 0.28f, 0.28f, 1.0f }, { 0.28f, 0.82f, 0.36f, 1.0f }, { 0.30f, 0.58f, 0.96f, 1.0f }, { 0.78f, 0.78f, 0.82f, 1.0f } };

				for (U32 c = 0; c < 4; ++c)
				{
					Entity chLbl = UI::CreateText({ { x, y }, { 14_px, 14_px } }, chNames[c], 10_px, false, false, ColTextMuted, parentContent);
					chLbl.AddComponent<UIIgnoreHitTest>();

					F32 slW = Math::Max(40.0f, width - 50.0f);
					Entity sl = UI::CreateSlider({ { x + 16.0f, y + 1.0f }, { slW, 12_px } }, 0.0f, 1.0f, Math::Clamp(curVal[c], 0.0f, 1.0f), parentContent, true);
					UISlider& sc = Registry::GetComponent<UISlider>(sl.Id());
					if (sc.fillEntity != U32_MAX && Registry::IsAlive(sc.fillEntity))
					{
						Registry::GetComponent<UIPanel>(sc.fillEntity).color = chCols[c];
					}

					Entity vTxt = UI::CreateText({ { x + width - 32.0f, y }, { 32_px, 14_px } }, FmtFloat(curVal[c], 2), 10_px, false, true, ColTextPrimary, parentContent);
					vTxt.GetComponent<UIText>().alignment = TextAlignment::Right;
					vTxt.AddComponent<UIIgnoreHitTest>();

					String chAct(FORMAT, fKey, "_C4_", c);
					sc.onValueChangedName = chAct;
					UI::RegisterAction(chAct, [sl, vTxt, swatch, statePtr, c, onFieldChanged, fieldNameStr]() {
						if (!Registry::IsAlive(sl.Id())) { return; }
						F32 v = Registry::GetComponent<UISlider>(sl.Id()).value;
						(*statePtr)[c] = v;
						if (Registry::IsAlive(vTxt.Id())) { Registry::GetComponent<UIText>(vTxt.Id()).text = FmtFloat(v, 2); }
						if (swatch.Valid() && Registry::IsAlive(swatch.Id()))
						{
							Registry::GetComponent<UIPanel>(swatch.Id()).color = { statePtr->x, statePtr->y, statePtr->z, statePtr->w };
						}
						(*onFieldChanged)(fieldNameStr, String(FORMAT, FmtFloat(statePtr->x, 2), ", ", FmtFloat(statePtr->y, 2), ", ", FmtFloat(statePtr->z, 2), ", ", FmtFloat(statePtr->w, 2)));
					});
					y += 17.0f;
				}
				y += 3.0f;
			} break;

			case FieldType::String:
			{
				const String& curVal = *reinterpret_cast<const String*>(fieldPtr);
				F32 revW = AddRevertMiniBtn(y);
				Entity lbl = UI::CreateText({ { x, y }, { width - revW, 15_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();
				y += 16.0f;

				Entity inp = UI::CreateTextInput({ { x, y }, { width, 24_px } }, parentContent, true);
				SetInputVal(inp, curVal);
				Registry::GetComponent<UITextInput>(inp.Id()).onChangeName = fKey + "_Str";
				UI::RegisterAction(fKey + "_Str", [inp, onFieldChanged, fieldNameStr]() {
					if (!Registry::IsAlive(inp.Id())) { return; }
					(*onFieldChanged)(fieldNameStr, Registry::GetComponent<UITextInput>(inp.Id()).text);
				});
				y += 28.0f;
			} break;

			case FieldType::AssetTexture:
			case FieldType::AssetAudio:
			case FieldType::AssetPrefab:
			case FieldType::AssetAnimation:
			{
				const AssetId curId = *reinterpret_cast<const AssetId*>(fieldPtr);
				const AssetType targetType = (field.type == FieldType::AssetTexture)
					? AssetType::Texture
					: ((field.type == FieldType::AssetAudio)
						? AssetType::Audio
						: ((field.type == FieldType::AssetPrefab) ? AssetType::Prefab : AssetType::Animation));

				F32 revW = AddRevertMiniBtn(y);
				Entity lbl = UI::CreateText({ { x, y }, { width - revW, 15_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();
				y += 16.0f;

				String curName = "(None)";
				if (curId != InvalidAssetId)
				{
					String key = AssetRegistry::GetAssetKey(curId);
					if (!key.Empty())
					{
						curName = String(Path(key.View()).StemView());
					}
					else
					{
						curName = String(FORMAT, "0x{:08X}", curId);
					}
				}

				Entity dropSlot = UI::CreatePanel({ { x, y - 1.0f }, { width, 26_px } }, { 0.13f, 0.14f, 0.17f, 0.90f }, parentContent);
				SetBorder(dropSlot, 1.0f, ColBorderSubtle, 4.0f);
				dropSlot.AddComponent<UIIgnoreHitTest>();
				Editor::RegisterAssetDropTarget(dropSlot, targetType, [onFieldChanged, fieldNameStr](const AssetEntry& dropped) {
					(*onFieldChanged)(fieldNameStr, dropped.assetKey);
				});

				F32 thumbOff = 0.0f;
				if (field.type == FieldType::AssetTexture)
				{
					Entity thumb = UI::CreatePanel({ { x, y }, { 24_px, 24_px } }, { 1.0f, 1.0f, 1.0f, 1.0f }, parentContent);
					SetBorder(thumb, 1.0f, ColBorderSubtle, 3.0f);
					if (curId != InvalidAssetId)
					{
						Resources::Load<Texture>(curId);
						Registry::GetComponent<UIPanel>(thumb.Id()).SetTexture(curId);
					}
					else
					{
						Registry::GetComponent<UIPanel>(thumb.Id()).color = { 0.25f, 0.25f, 0.28f, 1.0f };
					}
					thumb.AddComponent<UIIgnoreHitTest>();
					thumbOff = 28.0f;
				}

				const F32 btnW = 22.0f;
				const F32 clrW = 26.0f;
				const F32 nameW = Math::Max(40.0f, width - thumbOff - btnW * 2.0f - clrW - 10.0f);

				auto CycleAsset = [targetType, curId, onFieldChanged, fieldNameStr](I32 dir) {
					Vector<AssetEntry> assets = AssetRegistry::GetAssetsByType(targetType);
					if (assets.Empty()) { return; }
					std::sort(assets.begin(), assets.end(), [](const AssetEntry& a, const AssetEntry& b) {
						return a.assetKey < b.assetKey;
					});
					I32 idx = -1;
					for (I32 i = 0; i < (I32)assets.Size(); ++i)
					{
						if (assets[i].id == curId) { idx = i; break; }
					}
					I32 nextIdx = (idx < 0)
						? ((dir > 0) ? 0 : (I32)assets.Size() - 1)
						: (idx + dir + (I32)assets.Size()) % (I32)assets.Size();
					(*onFieldChanged)(fieldNameStr, assets[nextIdx].assetKey);
				};

				Button prevBtn = UI::CreateButton({ { x + thumbOff, y }, { btnW, 24_px } }, "<", ColButtonIdle, parentContent, true, true);
				prevBtn.interactable.onClickName = fKey + "_APrev";
				UI::RegisterAction(prevBtn.interactable.onClickName, [CycleAsset]() { CycleAsset(-1); });

				Entity nameTxt = UI::CreateText({ { x + thumbOff + btnW + 3.0f, y }, { nameW, 24_px } }, curName, 11_px, false, true, ColTextPrimary, parentContent);
				nameTxt.GetComponent<UIText>().verticalCenter = true;
				nameTxt.GetComponent<UIText>().alignment = TextAlignment::Center;
				nameTxt.AddComponent<UIIgnoreHitTest>();

				Button nextBtn = UI::CreateButton({ { x + thumbOff + btnW + nameW + 6.0f, y }, { btnW, 24_px } }, ">", ColButtonIdle, parentContent, true, true);
				nextBtn.interactable.onClickName = fKey + "_ANext";
				UI::RegisterAction(nextBtn.interactable.onClickName, [CycleAsset]() { CycleAsset(1); });

				Button clrBtn = UI::CreateButton({ { x + width - clrW, y }, { clrW, 24_px } }, "x", { 0.34f, 0.20f, 0.22f, 1.0f }, parentContent, true, true);
				clrBtn.interactable.onClickName = fKey + "_AClr";
				UI::RegisterAction(clrBtn.interactable.onClickName, [onFieldChanged, fieldNameStr]() {
					(*onFieldChanged)(fieldNameStr, "");
				});

				y += 28.0f;

				if (field.type == FieldType::AssetAnimation)
				{
					Button openAnimBtn = UI::CreateButton(
						{ { x, y }, { width, 24_px } },
						(curId != InvalidAssetId) ? "Edit Animator..." : "+ Create Animator...",
						ColButtonActive, parentContent, true, true
					);
					openAnimBtn.interactable.onClickName = fKey + "_OpenAnim";
					UI::RegisterAction(openAnimBtn.interactable.onClickName, [curId]() {
						Editor::OpenAnimatorEditor(curId == InvalidAssetId, curId);
					});
					y += 28.0f;
				}
			} break;

			case FieldType::Enum:
			{
				const U32 count = static_cast<U32>(field.enumNames.Size());
				U32 curVal = 0;
				if (field.byteSize == 1) { curVal = *reinterpret_cast<const U8*>(fieldPtr); }
				else if (field.byteSize == 2) { curVal = *reinterpret_cast<const U16*>(fieldPtr); }
				else { curVal = *reinterpret_cast<const U32*>(fieldPtr); }

				F32 revW = AddRevertMiniBtn(y);
				Entity lbl = UI::CreateText({ { x, y }, { width - revW, 15_px } }, field.displayName, 11_px, false, false, labelColor, parentContent);
				lbl.AddComponent<UIIgnoreHitTest>();
				y += 16.0f;

				String curLabel = (curVal < count && !field.enumNames[curVal].Empty())
					? field.enumNames[curVal]
					: String(FORMAT, curVal);

				const F32 btnW = 24.0f;
				const F32 midW = Math::Max(50.0f, width - btnW * 2.0f - 6.0f);

				auto CycleEnum = [curVal, count, enumNames = field.enumNames, onFieldChanged, fieldNameStr](I32 dir) {
					if (count == 0) { return; }
					const U32 nextVal = static_cast<U32>((static_cast<I32>(curVal) + dir + static_cast<I32>(count)) % static_cast<I32>(count));
					String textVal = (nextVal < enumNames.Size() && !enumNames[nextVal].Empty())
						? enumNames[nextVal]
						: String(FORMAT, nextVal);
					(*onFieldChanged)(fieldNameStr, textVal);
				};

				Button prevBtn = UI::CreateButton({ { x, y }, { btnW, 24_px } }, "<", ColButtonIdle, parentContent, true, true);
				prevBtn.interactable.onClickName = fKey + "_EPrev";
				UI::RegisterAction(prevBtn.interactable.onClickName, [CycleEnum]() { CycleEnum(-1); });

				Button midBtn = UI::CreateButton({ { x + btnW + 3.0f, y }, { midW, 24_px } }, curLabel, { 0.16f, 0.18f, 0.23f, 1.0f }, parentContent, true, true);
				midBtn.interactable.onClickName = fKey + "_ECyc";
				UI::RegisterAction(midBtn.interactable.onClickName, [CycleEnum]() { CycleEnum(1); });

				Button nextBtn = UI::CreateButton({ { x + width - btnW, y }, { btnW, 24_px } }, ">", ColButtonIdle, parentContent, true, true);
				nextBtn.interactable.onClickName = fKey + "_ENext";
				UI::RegisterAction(nextBtn.interactable.onClickName, [CycleEnum]() { CycleEnum(1); });

				y += 28.0f;
			} break;
			}
		}

		if (tempPtr && meta.destroyInstance)
		{
			meta.destroyInstance(tempPtr);
		}
	}
}

Vector<U32> Editor::GetWorldSceneEntities()
{
	Vector<U32> all = Registry::GetGameEntities();
	Vector<U32> world;
	world.Reserve(all.Size());

	SparseSet<UIRect>& uiRectSet = Registry::GetSet<UIRect>();
	SparseSet<UIHierarchy>& uiHierSet = Registry::GetSet<UIHierarchy>();

	for (U32 id : all)
	{
		if (!uiRectSet.Has(id) && !uiHierSet.Has(id))
		{
			world.Push(id);
		}
	}
	return world;
}

void Editor::ClearEntitySelection()
{
	selectedEntityId = U32_MAX;
	selectedEntityIds.Clear();
	draggingEntity = false;
	activeGizmoAxis = GizmoAxis::None;
	hoveredGizmoAxis = GizmoAxis::None;
	gizmoInitialTransforms.Clear();
	marqueeSelecting = false;
}

void Editor::SelectSingleEntity(U32 id)
{
	selectedEntityIds.Clear();
	if (id != U32_MAX && Registry::IsAlive(id))
	{
		selectedEntityId = id;
		selectedEntityIds.Push(id);
	}
	else
	{
		selectedEntityId = U32_MAX;
	}
}

void Editor::ToggleEntitySelection(U32 id)
{
	if (id == U32_MAX || !Registry::IsAlive(id)) { return; }
	const U64 idx = selectedEntityIds.Find(id);
	if (idx != U64_MAX)
	{
		selectedEntityIds.Remove(idx);
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds.Back();
	}
	else
	{
		selectedEntityIds.Push(id);
		selectedEntityId = id;
	}
}

void Editor::AddEntityToSelection(U32 id)
{
	if (id == U32_MAX || !Registry::IsAlive(id)) { return; }
	if (selectedEntityIds.Find(id) == U64_MAX)
	{
		selectedEntityIds.Push(id);
	}
	selectedEntityId = id;
}

bool Editor::IsEntitySelected(U32 id)
{
	if (id == U32_MAX) { return false; }
	return (selectedEntityIds.Find(id) != U64_MAX) || (selectedEntityId == id);
}

void Editor::PruneDeadSelection()
{
	if (selectedEntityIds.Empty() && selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		selectedEntityIds.Push(selectedEntityId);
	}
	selectedEntityIds.RemoveAll([](U32 id) { return !Registry::IsAlive(id); });
	if (selectedEntityId != U32_MAX && (!Registry::IsAlive(selectedEntityId) || selectedEntityIds.Find(selectedEntityId) == U64_MAX))
	{
		selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds.Back();
	}
}

Vector2 Editor::GetSelectionPivot()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return { 0.0f, 0.0f }; }
	Vector2 sum{ 0.0f, 0.0f };
	for (U32 id : selectedEntityIds)
	{
		sum += Registry::GetWorldTransform(id).position;
	}
	return sum / static_cast<F32>(selectedEntityIds.Size());
}

void Editor::FinalizeMarqueeSelection()
{
	marqueeSelecting = false;
	const Vector2 minPt{ Math::Min(marqueeStartWorld.x, marqueeEndWorld.x), Math::Min(marqueeStartWorld.y, marqueeEndWorld.y) };
	const Vector2 maxPt{ Math::Max(marqueeStartWorld.x, marqueeEndWorld.x), Math::Max(marqueeStartWorld.y, marqueeEndWorld.y) };
	if ((maxPt.x - minPt.x) < 2.0f && (maxPt.y - minPt.y) < 2.0f)
	{
		return;
	}

	if (!marqueeAdditive)
	{
		selectedEntityIds.Clear();
		selectedEntityId = U32_MAX;
	}

	Vector<U32> entities = GetWorldSceneEntities();
	for (U32 id : entities)
	{
		const Transform2D t = Registry::GetWorldTransform(id);
		const Vector2 half = GetEntityVisualHalfExtents(id);
		if ((t.position.x + half.x) >= minPt.x && (t.position.x - half.x) <= maxPt.x &&
			(t.position.y + half.y) >= minPt.y && (t.position.y - half.y) <= maxPt.y)
		{
			AddEntityToSelection(id);
		}
	}

	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
}

void Editor::DeleteSelectedEntity()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return; }

	const bool multi = selectedEntityIds.Size() > 1;
	BeginEntityTransaction(multi ? "Delete Entities" : "Delete Entity");
	Vector<U32> toDelete = selectedEntityIds;
	for (U32 idToDelete : toDelete)
	{
		if (!Registry::IsAlive(idToDelete)) { continue; }
		Entity e = Registry::GetEntity(idToDelete);
		if (e.Valid())
		{
			Registry::DestroyEntity(e);
		}

		if (selectedLightEntity == idToDelete)
		{
			selectedLightEntity = U32_MAX;
			draggingLight = false;
			lightPaletteDirty = true;
		}
	}

	ClearEntitySelection();
	showAddComponentMenu = false;
	entityPaletteDirty = true;
	hierarchyWindowDirty = true;
	EndEntityTransaction();
}

void Editor::DuplicateSelectedEntity()
{
	PruneDeadSelection();
	if (selectedEntityIds.Empty()) { return; }

	const bool multi = selectedEntityIds.Size() > 1;
	BeginEntityTransaction(multi ? "Duplicate Entities" : "Duplicate Entity");
	Vector<U32> origIds = selectedEntityIds;
	Vector<U32> newIds;
	newIds.Reserve(origIds.Size());

	for (U32 id : origIds)
	{
		if (!Registry::IsAlive(id)) { continue; }
		Entity dup = PrefabManager::DuplicateEntity(id, { Tilemap::UnitSize(), 0.0f });
		if (dup.Valid())
		{
			newIds.Push(dup.Id());
		}
	}

	if (!newIds.Empty())
	{
		selectedEntityIds = Move(newIds);
		selectedEntityId = selectedEntityIds.Back();
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
		lightPaletteDirty = true;
		if (selectedEntityIds.Size() > 1)
		{
			SetStatusToast(String(FORMAT, "Duplicated ", selectedEntityIds.Size(), " entities."), false, 3.0);
		}
		else
		{
			SetStatusToast("Duplicated '" + GetEntityDisplayName(selectedEntityId) + "'.", false, 3.0);
		}
	}
	EndEntityTransaction();
}

void Editor::HandleEntityViewportInput(const Vector2& worldMouse, F32 camZoom)
{
	PruneDeadSelection();

	auto IsCtrlHeld = []() -> bool {
		return Input::ButtonDown(ButtonCode::Ctrl) || Input::ButtonDown(ButtonCode::LCtrl) || Input::ButtonDown(ButtonCode::RCtrl);
	};

	auto SnapshotSelectionTransforms = [&]()
	{
		gizmoInitialTransforms.Clear();
		gizmoInitialTransforms.Reserve(selectedEntityIds.Size());
		for (U32 id : selectedEntityIds)
		{
			if (Registry::IsAlive(id))
			{
				Transform2D w = Registry::GetWorldTransform(id);
				w.scale = Registry::GetTransform(id).scale;
				gizmoInitialTransforms.Push({ id, w });
			}
		}
	};

	auto HitTestGizmo = [&](const Vector2& pt, const Vector2& pivot) -> GizmoAxis
	{
		const F32 armLen = 46.0f / Math::Max(0.15f, camZoom);
		const F32 tol = 9.0f / Math::Max(0.15f, camZoom);
		const F32 centerHalf = 8.0f / Math::Max(0.15f, camZoom);
		const F32 ringR = 42.0f / Math::Max(0.15f, camZoom);
		const Vector2 d = pt - pivot;

		if (gizmoMode == GizmoMode::Move || gizmoMode == GizmoMode::Scale)
		{
			if (std::abs(d.x) <= centerHalf && std::abs(d.y) <= centerHalf) { return GizmoAxis::XY; }
			if (d.x >= 0.0f && d.x <= (armLen + tol) && std::abs(d.y) <= tol) { return GizmoAxis::X; }
			if (d.y >= 0.0f && d.y <= (armLen + tol) && std::abs(d.x) <= tol) { return GizmoAxis::Y; }
		}
		else if (gizmoMode == GizmoMode::Rotate)
		{
			const F32 dist = Math::Length(d);
			if (std::abs(dist - ringR) <= tol) { return GizmoAxis::RotateRing; }
		}
		return GizmoAxis::None;
	};

	auto PickEntityAt = [&](const Vector2& pt) -> U32
	{
		Vector<U32> entities = GetWorldSceneEntities();
		U32 bestId = U32_MAX;
		I64 bestZ = -1000000;
		F32 bestDistSq = 1e18f;
		const F32 minPickPad = 12.0f / Math::Max(0.25f, camZoom);

		for (U32 id : entities)
		{
			const Transform2D t = Registry::GetWorldTransform(id);
			Vector2 half = GetEntityVisualHalfExtents(id);
			half.x = Math::Max(half.x, minPickPad);
			half.y = Math::Max(half.y, minPickPad);

			Vector2 delta = pt - t.position;
			if (std::abs(delta.x) <= half.x && std::abs(delta.y) <= half.y)
			{
				I64 z = Registry::HasComponent<SpriteComponent>(id)
					? static_cast<I64>(Registry::GetComponent<SpriteComponent>(id).zIndex)
					: (Registry::HasComponent<PointLight>(id) ? 5000ll : 0ll);
				F32 dSq = Math::Dot(delta, delta);

				if (bestId == U32_MAX || z > bestZ || (z == bestZ && dSq < bestDistSq))
				{
					bestId = id;
					bestZ = z;
					bestDistSq = dSq;
				}
			}
		}
		return bestId;
	};

	const bool hasSelection = !selectedEntityIds.Empty();
	const Vector2 pivot = hasSelection ? GetSelectionPivot() : Vector2{ 0.0f, 0.0f };
	hoveredGizmoAxis = (hasSelection && !draggingEntity && !marqueeSelecting) ? HitTestGizmo(worldMouse, pivot) : GizmoAxis::None;

	if (Input::OnButtonDown(ButtonCode::RightMouse))
	{
		UI::ClearFocus();
		const Vector2 screenMouse = Input::MousePosition();
		U32 hitId = PickEntityAt(worldMouse);

		auto SpawnPresetAt = [](const Vector2& pos, const char* name, U32 presetKind)
		{
			BeginEntityTransaction(String(FORMAT, "Create ", name));
			Entity created = Registry::CreateEntity(pos, { 1.0f, 1.0f }, 0.0f);
			created.AddComponent<EntityName>().name = name;
			if (presetKind == 1)
			{
				PointLight& pl = created.AddComponent<PointLight>();
				pl.color = defaultLightColor;
				pl.radius = defaultLightRadius;
				pl.intensity = defaultLightIntensity;
			}
			else if (presetKind == 2)
			{
				created.AddComponent<Camera>();
			}
			SelectSingleEntity(created.Id());
			EndEntityTransaction();
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
			lightPaletteDirty = true;
		};

		Vector<ContextMenuItem> items;
		if (hitId != U32_MAX)
		{
			if (!IsEntitySelected(hitId))
			{
				SelectSingleEntity(hitId);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
			else
			{
				selectedEntityId = hitId;
			}

			const U64 selCount = selectedEntityIds.Size();
			items.Push({ "Move Gizmo",   "W", []() { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; } });
			items.Push({ "Rotate Gizmo", "E", []() { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; } });
			items.Push({ "Scale Gizmo",  "R", []() { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; } });
			items.Push(ContextMenuItem::Separator());

			items.Push({ "Focus in Viewport", "", [hitId]() {
				if (!Registry::IsAlive(hitId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
				Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
				F32 zoom = Math::Max(0.1f, camT.scale.x);
				camT.position = Registry::GetWorldTransform(hitId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
			} });

			items.Push({ selCount > 1 ? String(FORMAT, "Duplicate (", selCount, ")") : String("Duplicate"), "Ctrl+D", DuplicateSelectedEntity });

			if (selCount == 1)
			{
				items.Push({ "Add Child Entity", "", [hitId]() {
					if (!Registry::IsAlive(hitId)) { return; }
					BeginEntityTransaction("Add Child Entity");
					Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
					child.AddComponent<EntityName>().name = "Child";
					Registry::SetParent(child.Id(), hitId, false);
					SelectSingleEntity(child.Id());
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				} });

				if (Registry::GetParent(hitId) != U32_MAX)
				{
					items.Push({ "Unparent to Root", "", [hitId]() {
						if (!Registry::IsAlive(hitId)) { return; }
						BeginEntityTransaction("Unparent Entity");
						Registry::RemoveParent(hitId, true);
						EndEntityTransaction();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
					} });
				}

				if (Registry::HasComponent<PrefabInstance>(hitId))
				{
					const AssetId pfId = Registry::GetComponent<PrefabInstance>(hitId).prefabId;
					items.Push({ "Edit Linked Prefab...", "", [pfId]() {
						if (pfId != InvalidAssetId) { OpenPrefabEditor(false, pfId); }
					} });
				}
			}

			items.Push(ContextMenuItem::Separator());
			items.Push({
				selCount > 1 ? String(FORMAT, "Delete (", selCount, ")") : String("Delete"),
				"Del",
				DeleteSelectedEntity,
				false, true, false
			});
		}
		else
		{
			const Vector2 spawnPos = worldMouse;
			if (activePrefabId != InvalidAssetId)
			{
				items.Push({ "Place Armed Prefab Here", "", [spawnPos]() {
					BeginEntityTransaction("Place Prefab");
					Entity placed = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
					if (placed.Valid())
					{
						SelectSingleEntity(placed.Id());
						EndEntityTransaction();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						lightPaletteDirty = true;
					}
					else { CancelEntityTransaction(); }
				} });
				items.Push({ "Clear Armed Prefab", "", []() {
					activePrefabId = InvalidAssetId;
					entityPaletteDirty = true;
				} });
				items.Push(ContextMenuItem::Separator());
			}

			items.Push({ "+ Empty Entity Here",    "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "NewEntity", 0); } });
			items.Push({ "+ Point Light Here",     "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "PointLight", 1); } });
			items.Push({ "+ Camera Here",          "", [SpawnPresetAt, spawnPos]() { SpawnPresetAt(spawnPos, "Camera", 2); } });
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Select All Entities", "Ctrl+A", []() {
				Vector<U32> allEnts = GetWorldSceneEntities();
				selectedEntityIds.Clear();
				for (U32 id : allEnts) { selectedEntityIds.Push(id); }
				selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			} });
		}

		OpenContextMenu(screenMouse, Move(items));
		return;
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		UI::ClearFocus();
		const bool ctrl = IsCtrlHeld();
		const bool shift = IsShiftHeld();

		if (hasSelection && hoveredGizmoAxis != GizmoAxis::None && !ctrl)
		{
			activeGizmoAxis = hoveredGizmoAxis;
			gizmoDragStartMouse = worldMouse;
			gizmoDragStartPivot = pivot;
			gizmoDragStartAngle = std::atan2(worldMouse.y - pivot.y, worldMouse.x - pivot.x);
			SnapshotSelectionTransforms();
			const char* txName = (gizmoMode == GizmoMode::Rotate) ? "Rotate Selection" : ((gizmoMode == GizmoMode::Scale) ? "Scale Selection" : "Move Selection");
			BeginEntityTransaction(txName);
			draggingEntity = true;
			showAddComponentMenu = false;
			return;
		}

		U32 hitId = PickEntityAt(worldMouse);
		if (hitId != U32_MAX)
		{
			if (ctrl)
			{
				ToggleEntitySelection(hitId);
				showAddComponentMenu = false;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				return;
			}
			if (shift)
			{
				AddEntityToSelection(hitId);
				showAddComponentMenu = false;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				return;
			}

			if (!IsEntitySelected(hitId))
			{
				SelectSingleEntity(hitId);
			}
			else
			{
				selectedEntityId = hitId;
			}

			activeGizmoAxis = GizmoAxis::XY;
			gizmoDragStartMouse = worldMouse;
			gizmoDragStartPivot = GetSelectionPivot();
			entityDragOffset = Registry::GetWorldTransform(hitId).position - worldMouse;
			SnapshotSelectionTransforms();
			BeginEntityTransaction(selectedEntityIds.Size() > 1 ? "Move Entities" : "Move Entity");
			draggingEntity = true;
			showAddComponentMenu = false;
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;
		}
		else if (activePrefabId != InvalidAssetId)
		{
			Vector2 spawnPos = worldMouse;
			if (shift)
			{
				const F32 u = Tilemap::UnitSize();
				spawnPos = (Math::FloorF(spawnPos / u) + Vector2(0.5f)) * u;
			}
			BeginEntityTransaction("Place Prefab");
			Entity placed = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
			if (placed.Valid())
			{
				SelectSingleEntity(placed.Id());
				activeGizmoAxis = GizmoAxis::XY;
				gizmoDragStartMouse = spawnPos;
				gizmoDragStartPivot = spawnPos;
				entityDragOffset = { 0.0f, 0.0f };
				SnapshotSelectionTransforms();
				draggingEntity = true;
				showAddComponentMenu = false;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				lightPaletteDirty = true;
			}
			else
			{
				CancelEntityTransaction();
			}
		}
		else
		{
			marqueeSelecting = true;
			marqueeStartWorld = worldMouse;
			marqueeEndWorld = worldMouse;
			marqueeAdditive = (ctrl || shift);
			if (!marqueeAdditive && !selectedEntityIds.Empty())
			{
				selectedEntityIds.Clear();
				selectedEntityId = U32_MAX;
				showAddComponentMenu = false;
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
		}
	}

	if (marqueeSelecting && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		marqueeEndWorld = worldMouse;
		return;
	}

	if (draggingEntity && Input::ButtonDown(ButtonCode::LeftMouse) && !gizmoInitialTransforms.Empty())
	{
		const F32 unitPx = Tilemap::UnitSize();
		const bool snap = IsShiftHeld();

		if (gizmoMode == GizmoMode::Rotate && activeGizmoAxis == GizmoAxis::RotateRing)
		{
			const F32 curAngle = std::atan2(worldMouse.y - gizmoDragStartPivot.y, worldMouse.x - gizmoDragStartPivot.x);
			F32 deltaAngle = curAngle - gizmoDragStartAngle;
			if (snap)
			{
				constexpr F32 SnapStep = 15.0f * (3.14159265f / 180.0f);
				deltaAngle = std::round(deltaAngle / SnapStep) * SnapStep;
			}
			const F32 cs = std::cos(deltaAngle);
			const F32 sn = std::sin(deltaAngle);

			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				const Transform2D& initT = pair.second;
				const Vector2 rel = initT.position - gizmoDragStartPivot;
				const Vector2 rotRel{ rel.x * cs - rel.y * sn, rel.x * sn + rel.y * cs };
				Registry::SetWorldPosition(id, gizmoDragStartPivot + rotRel);
				Registry::SetWorldRotation(id, initT.rotation + deltaAngle);
			}
		}
		else if (gizmoMode == GizmoMode::Scale && activeGizmoAxis != GizmoAxis::None)
		{
			const F32 armLen = Math::Max(1.0f, 46.0f / Math::Max(0.15f, camZoom));
			const Vector2 d = worldMouse - gizmoDragStartMouse;
			F32 sx = 1.0f;
			F32 sy = 1.0f;
			if (activeGizmoAxis == GizmoAxis::X)
			{
				sx = Math::Max(0.05f, 1.0f + d.x / armLen);
			}
			else if (activeGizmoAxis == GizmoAxis::Y)
			{
				sy = Math::Max(0.05f, 1.0f + d.y / armLen);
			}
			else
			{
				const F32 u = Math::Max(0.05f, 1.0f + (d.x - d.y) * 0.5f / armLen);
				sx = u;
				sy = u;
			}
			if (snap)
			{
				sx = Math::Max(0.25f, std::round(sx * 4.0f) * 0.25f);
				sy = Math::Max(0.25f, std::round(sy * 4.0f) * 0.25f);
			}
			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				Registry::GetTransform(id).scale = { pair.second.scale.x * sx, pair.second.scale.y * sy };
			}
		}
		else
		{
			Vector2 delta = worldMouse - gizmoDragStartMouse;
			if (activeGizmoAxis == GizmoAxis::X) { delta.y = 0.0f; }
			else if (activeGizmoAxis == GizmoAxis::Y) { delta.x = 0.0f; }

			if (snap)
			{
				if (gizmoInitialTransforms.Size() == 1 && activeGizmoAxis == GizmoAxis::XY)
				{
					const Vector2 snapped = (Math::FloorF((gizmoInitialTransforms[0].second.position + delta) / unitPx) + Vector2(0.5f)) * unitPx;
					delta = snapped - gizmoInitialTransforms[0].second.position;
				}
				else
				{
					delta.x = std::round(delta.x / unitPx) * unitPx;
					delta.y = std::round(delta.y / unitPx) * unitPx;
				}
			}

			for (const auto& pair : gizmoInitialTransforms)
			{
				const U32 id = pair.first;
				if (!Registry::IsAlive(id)) { continue; }
				const Vector2 newPos = pair.second.position + delta;
				Registry::SetWorldPosition(id, newPos);

				if (Registry::HasComponent<PlayerController>(id))
				{
					bool spawnOverridden = Registry::HasComponent<PrefabInstance>(id) &&
						Registry::GetComponent<PrefabInstance>(id).IsFieldOverridden("PlayerController", "spawnPosition");
					if (!spawnOverridden)
					{
						Registry::GetComponent<PlayerController>(id).spawnPosition = newPos;
					}
				}
			}

			if (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId) && !UI::HasTextFocus())
			{
				const Vector2 localPos = Registry::GetTransform(selectedEntityId).position;
				if (entityPosXInput.Valid() && Registry::IsAlive(entityPosXInput.Id()))
				{
					UI::SetTextInputText(entityPosXInput, FmtFloat(localPos.x, 1));
				}
				if (entityPosYInput.Valid() && Registry::IsAlive(entityPosYInput.Id()))
				{
					UI::SetTextInputText(entityPosYInput, FmtFloat(localPos.y, 1));
				}
			}
		}
	}
}

void Editor::UpdateHierarchyDragDrop()
{
	enum : U8
	{
		DropNone    = 0,
		DropBefore  = 1,
		DropInto    = 2,
		DropAfter   = 3,
		DropRootEnd = 4
	};

	const Vector2 mousePos = Input::MousePosition();

	auto PointInUIEntity = [&](Entity uiEnt) -> bool
	{
		if (!uiEnt.Valid() || !Registry::IsAlive(uiEnt.Id()) || !Registry::HasComponent<UIRect>(uiEnt.Id())) { return false; }
		const UIRect& r = Registry::GetComponent<UIRect>(uiEnt.Id());
		if (r.cascadedHidden) { return false; }
		const Vector2 p = UI::GetAbsoluteUIPosition(uiEnt.Id());
		const Scissor sc = UI::GetAbsoluteScissor(uiEnt.Id());
		if (mousePos.x < sc.offset.x || mousePos.x > sc.offset.x + sc.extent.x ||
			mousePos.y < sc.offset.y || mousePos.y > sc.offset.y + sc.extent.y)
		{
			return false;
		}
		return mousePos.x >= p.x && mousePos.x <= (p.x + r.resolvedSize.x) &&
			mousePos.y >= p.y && mousePos.y <= (p.y + r.resolvedSize.y);
	};

	auto HideIndicator = []()
	{
		if (hierarchyDropIndicator.Valid() && Registry::IsAlive(hierarchyDropIndicator.Id()))
		{
			SetHidden(hierarchyDropIndicator, true);
		}
	};

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		hierarchyDragEntity = U32_MAX;
		hierarchyDropTarget = U32_MAX;
		hierarchyDropMode = DropNone;
		hierarchyDraggingActive = false;
		HideIndicator();

		for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
		{
			if (PointInUIEntity(hierarchyRowEntities[i].second))
			{
				hierarchyDragEntity = hierarchyRowEntities[i].first;
				hierarchyDragStartPos = mousePos;
				break;
			}
		}
	}

	if (hierarchyDragEntity != U32_MAX && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		if (!hierarchyDraggingActive && mousePos.Distance(hierarchyDragStartPos) > 5.0f)
		{
			hierarchyDraggingActive = true;
		}

		if (hierarchyDraggingActive)
		{
			hierarchyDropTarget = U32_MAX;
			hierarchyDropMode = DropNone;
			Entity hitRowEntity{};

			const bool inViewport = PointInUIEntity(hierarchyWindowScroll.viewport);
			if (inViewport)
			{
				constexpr F32 HalfRowGap = 2.5f;
				F32 lastRowBottom = -1e9f;

				for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
				{
					const Entity rowEnt = hierarchyRowEntities[i].second;
					if (!rowEnt.Valid() || !Registry::IsAlive(rowEnt.Id()) || !Registry::HasComponent<UIRect>(rowEnt.Id())) { continue; }

					const Vector2 rowPos = UI::GetAbsoluteUIPosition(rowEnt.Id());
					const F32 rowH = Math::Max(1.0f, Registry::GetComponent<UIRect>(rowEnt.Id()).resolvedSize.y);
					lastRowBottom = Math::Max(lastRowBottom, rowPos.y + rowH);

					if (mousePos.y >= (rowPos.y - HalfRowGap) && mousePos.y <= (rowPos.y + rowH + HalfRowGap))
					{
						const U32 candId = hierarchyRowEntities[i].first;
						if (candId == hierarchyDragEntity || Registry::IsDescendantOf(candId, hierarchyDragEntity)) { continue; }

						const F32 relY = (mousePos.y - rowPos.y) / rowH;
						hierarchyDropTarget = candId;
						hitRowEntity = rowEnt;
						if (relY < 0.25f)      { hierarchyDropMode = DropBefore; }
						else if (relY > 0.75f) { hierarchyDropMode = DropAfter; }
						else                   { hierarchyDropMode = DropInto; }
						break;
					}
				}

				// Only unparent to RootEnd when mouse is actually below all rows
				if (hierarchyDropMode == DropNone && (hierarchyRowEntities.Empty() || mousePos.y > (lastRowBottom + HalfRowGap)))
				{
					hierarchyDropMode = DropRootEnd;
				}
			}

			// Update insertion line indicator
			if (hierarchyDropIndicator.Valid() && Registry::IsAlive(hierarchyDropIndicator.Id()))
			{
				if ((hierarchyDropMode == DropBefore || hierarchyDropMode == DropAfter) &&
					hitRowEntity.Valid() && Registry::IsAlive(hitRowEntity.Id()))
				{
					const UIRect& targetRect = Registry::GetComponent<UIRect>(hitRowEntity.Id());
					UIRect& indRect = Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id());
					const F32 lineY = (hierarchyDropMode == DropBefore)
						? (targetRect.resolvedPos.y - 2.0f)
						: (targetRect.resolvedPos.y + targetRect.resolvedSize.y + 1.0f);
					indRect.pos.x = UIValue(targetRect.resolvedPos.x);
					indRect.pos.y = UIValue(lineY);
					indRect.size.x = UIValue(targetRect.resolvedSize.x);
					SetHidden(hierarchyDropIndicator, false);
				}
				else if (hierarchyDropMode == DropRootEnd)
				{
					F32 endY = 32.0f;
					F32 endW = 160.0f;
					if (!hierarchyRowEntities.Empty())
					{
						const Entity lastRow = hierarchyRowEntities.Back().second;
						if (lastRow.Valid() && Registry::IsAlive(lastRow.Id()))
						{
							const UIRect& lr = Registry::GetComponent<UIRect>(lastRow.Id());
							endY = lr.resolvedPos.y + lr.resolvedSize.y + 3.0f;
							endW = Math::Max(80.0f, lr.resolvedPos.x + lr.resolvedSize.x - 8.0f);
						}
					}
					UIRect& indRect = Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id());
					indRect.pos.x = 8_px;
					indRect.pos.y = UIValue(endY);
					indRect.size.x = UIValue(endW);
					SetHidden(hierarchyDropIndicator, false);
				}
				else
				{
					SetHidden(hierarchyDropIndicator, true);
				}
			}

			for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
			{
				const U32 entId = hierarchyRowEntities[i].first;
				const Entity rowEnt = hierarchyRowEntities[i].second;
				const bool isDropInto = (hierarchyDropMode == DropInto && entId == hierarchyDropTarget);
				const bool isDragged = (entId == hierarchyDragEntity);
				const bool isSel = IsEntitySelected(entId);

				if (isDropInto)
				{
					SetBorder(rowEnt, 2.0f, EditorTheme::AccentBlue, 3.0f);
				}
				else if (isDragged)
				{
					SetBorder(rowEnt, 1.5f, ColSelectionGold, 3.0f);
				}
				else
				{
					SetBorder(rowEnt, isSel ? 1.5f : 1.0f, isSel ? ColSelectionGold : ColBorderSubtle, 3.0f);
				}
			}
		}
	}

	if (Input::OnButtonUp(ButtonCode::LeftMouse) && hierarchyDragEntity != U32_MAX)
	{
		HideIndicator();

		if (hierarchyDraggingActive && Registry::IsAlive(hierarchyDragEntity) && hierarchyDropMode != DropNone)
		{
			U32 newParentId = U32_MAX;
			I32 insertIndex = -1;
			String txLabel = "Reorder Entity";

			if (hierarchyDropMode == DropInto && hierarchyDropTarget != U32_MAX && Registry::IsAlive(hierarchyDropTarget))
			{
				newParentId = hierarchyDropTarget;
				insertIndex = -1;
				txLabel = "Reparent Entity";
			}
			else if (hierarchyDropMode == DropRootEnd)
			{
				newParentId = U32_MAX;
				insertIndex = -1;
				txLabel = (Registry::GetParent(hierarchyDragEntity) != U32_MAX) ? "Unparent Entity" : "Reorder Entity";
			}
			else if ((hierarchyDropMode == DropBefore || hierarchyDropMode == DropAfter) &&
				hierarchyDropTarget != U32_MAX && Registry::IsAlive(hierarchyDropTarget))
			{
				newParentId = Registry::GetParent(hierarchyDropTarget);
				Vector<U32> siblings;
				if (newParentId != U32_MAX)
				{
					const Vector<U32>& kids = Registry::GetChildren(newParentId);
					siblings.Reserve(kids.Size());
					for (U32 cid : kids)
					{
						if (cid != hierarchyDragEntity) { siblings.Push(cid); }
					}
				}
				else
				{
					Vector<U32> worldEnts = GetWorldSceneEntities();
					SparseSet<EntityHierarchy>& hierSet = Registry::GetSet<EntityHierarchy>();
					for (U32 wid : worldEnts)
					{
						if (wid != hierarchyDragEntity && Registry::GetParent(wid) == U32_MAX)
						{
							siblings.Push(wid);
						}
					}
					std::sort(siblings.begin(), siblings.end(), [&hierSet](U32 a, U32 b) {
						const I32 oa = hierSet.Has(a) ? hierSet.Get(a).sortOrder : I32_MAX;
						const I32 ob = hierSet.Has(b) ? hierSet.Get(b).sortOrder : I32_MAX;
						if (oa != ob) { return oa < ob; }
						return a < b;
					});
				}

				const U64 pos = siblings.Find(hierarchyDropTarget);
				if (pos != U64_MAX)
				{
					insertIndex = static_cast<I32>(pos) + ((hierarchyDropMode == DropAfter) ? 1 : 0);
				}

				if (Registry::GetParent(hierarchyDragEntity) != newParentId)
				{
					txLabel = (newParentId == U32_MAX) ? "Unparent Entity" : "Reparent Entity";
				}
			}

			BeginEntityTransaction(txLabel);
			if (Registry::ReorderEntity(hierarchyDragEntity, newParentId, insertIndex, true))
			{
				EndEntityTransaction();
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}
			else
			{
				CancelEntityTransaction();
			}
		}

		hierarchyDragEntity = U32_MAX;
		hierarchyDropTarget = U32_MAX;
		hierarchyDropMode = DropNone;
		hierarchyDraggingActive = false;
	}
}

void Editor::HandlePanelContextMenus()
{
	if (!Input::OnButtonDown(ButtonCode::RightMouse)) { return; }

	const Vector2 mousePos = Input::MousePosition();

	auto PointInUI = [&](Entity uiEnt) -> bool
	{
		if (!uiEnt.Valid() || !Registry::IsAlive(uiEnt.Id()) || !Registry::HasComponent<UIRect>(uiEnt.Id())) { return false; }
		const UIRect& r = Registry::GetComponent<UIRect>(uiEnt.Id());
		if (r.cascadedHidden) { return false; }
		const Vector2 p = UI::GetAbsoluteUIPosition(uiEnt.Id());
		const Scissor sc = UI::GetAbsoluteScissor(uiEnt.Id());
		if (mousePos.x < sc.offset.x || mousePos.x > sc.offset.x + sc.extent.x ||
			mousePos.y < sc.offset.y || mousePos.y > sc.offset.y + sc.extent.y)
		{
			return false;
		}
		return mousePos.x >= p.x && mousePos.x <= (p.x + r.resolvedSize.x) &&
			mousePos.y >= p.y && mousePos.y <= (p.y + r.resolvedSize.y);
	};

	auto ViewportCenterPos = []() -> Vector2
	{
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			return camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		}
		return { 128.0f, 128.0f };
	};

	// 1. Entity Hierarchy rows & empty space
	if (PointInUI(hierarchyWindowScroll.viewport))
	{
		U32 hitEntId = U32_MAX;
		for (U32 i = 0; i < static_cast<U32>(hierarchyRowEntities.Size()); ++i)
		{
			if (PointInUI(hierarchyRowEntities[i].second))
			{
				hitEntId = hierarchyRowEntities[i].first;
				break;
			}
		}

		Vector<ContextMenuItem> items;
		if (hitEntId != U32_MAX && Registry::IsAlive(hitEntId))
		{
			if (!IsEntitySelected(hitEntId))
			{
				SelectSingleEntity(hitEntId);
			}
			else
			{
				selectedEntityId = hitEntId;
			}
			if (activeTool != EditorTool::Entity)
			{
				activeTool = EditorTool::Entity;
				SyncRightPaletteMode();
				RefreshButtonHighlights();
			}
			UI::SetActiveTab(entityTabBar.root, 0, false);
			entityPaletteDirty = true;
			hierarchyWindowDirty = true;

			const U64 selCount = selectedEntityIds.Size();
			items.Push({ "Focus in Viewport", "", [hitEntId]() {
				if (!Registry::IsAlive(hitEntId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
				Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
				F32 zoom = Math::Max(0.1f, camT.scale.x);
				camT.position = Registry::GetWorldTransform(hitEntId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
			} });
			items.Push({ selCount > 1 ? String(FORMAT, "Duplicate (", selCount, ")") : String("Duplicate"), "Ctrl+D", DuplicateSelectedEntity });
			if (selCount == 1)
			{
				items.Push({ "Add Child Entity", "", [hitEntId]() {
					if (!Registry::IsAlive(hitEntId)) { return; }
					BeginEntityTransaction("Add Child Entity");
					Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
					child.AddComponent<EntityName>().name = "Child";
					Registry::SetParent(child.Id(), hitEntId, false);
					SelectSingleEntity(child.Id());
					EndEntityTransaction();
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				} });
				if (Registry::GetParent(hitEntId) != U32_MAX)
				{
					items.Push({ "Unparent to Root", "", [hitEntId]() {
						if (!Registry::IsAlive(hitEntId)) { return; }
						BeginEntityTransaction("Unparent Entity");
						Registry::RemoveParent(hitEntId, true);
						EndEntityTransaction();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
					} });
				}
				if (Registry::HasComponent<PrefabInstance>(hitEntId))
				{
					const AssetId pfId = Registry::GetComponent<PrefabInstance>(hitEntId).prefabId;
					items.Push({ "Edit Linked Prefab...", "", [pfId]() {
						if (pfId != InvalidAssetId) { OpenPrefabEditor(false, pfId); }
					} });
				}
			}
			items.Push(ContextMenuItem::Separator());
			items.Push({
				selCount > 1 ? String(FORMAT, "Delete (", selCount, ")") : String("Delete"),
				"Del",
				DeleteSelectedEntity,
				false, true, false
			});
		}
		else
		{
			auto SpawnCenter = [ViewportCenterPos](const char* name, U32 presetKind)
			{
				BeginEntityTransaction(String(FORMAT, "Create ", name));
				Entity created = Registry::CreateEntity(ViewportCenterPos(), { 1.0f, 1.0f }, 0.0f);
				created.AddComponent<EntityName>().name = name;
				if (presetKind == 1)
				{
					PointLight& pl = created.AddComponent<PointLight>();
					pl.color = defaultLightColor;
					pl.radius = defaultLightRadius;
					pl.intensity = defaultLightIntensity;
				}
				else if (presetKind == 2)
				{
					created.AddComponent<Camera>();
				}
				SelectSingleEntity(created.Id());
				EndEntityTransaction();
				if (activeTool != EditorTool::Entity)
				{
					activeTool = EditorTool::Entity;
					SyncRightPaletteMode();
					RefreshButtonHighlights();
				}
				UI::SetActiveTab(entityTabBar.root, 0, false);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				lightPaletteDirty = true;
			};

			items.Push({ "+ Empty Entity",    "", [SpawnCenter]() { SpawnCenter("NewEntity", 0); } });
			items.Push({ "+ Point Light",     "", [SpawnCenter]() { SpawnCenter("PointLight", 1); } });
			items.Push({ "+ Camera",          "", [SpawnCenter]() { SpawnCenter("Camera", 2); } });
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Select All", "Ctrl+A", []() {
				Vector<U32> allEnts = GetWorldSceneEntities();
				selectedEntityIds.Clear();
				for (U32 id : allEnts) { selectedEntityIds.Push(id); }
				selectedEntityId = selectedEntityIds.Empty() ? U32_MAX : selectedEntityIds[0];
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			} });
		}

		OpenContextMenu(mousePos, Move(items));
		return;
	}

	// 2. Prefab List rows
	if (PointInUI(prefabListScroll.viewport))
	{
		AssetId hitPfId = InvalidAssetId;
		for (U32 i = 0; i < static_cast<U32>(prefabRowEntities.Size()); ++i)
		{
			if (PointInUI(prefabRowEntities[i].second))
			{
				hitPfId = prefabRowEntities[i].first;
				break;
			}
		}

		if (hitPfId != InvalidAssetId)
		{
			const bool isArmed = (activePrefabId == hitPfId);
			Vector<ContextMenuItem> items;
			items.Push({ isArmed ? "Disarm Brush" : "Arm Brush for Placement", "", [hitPfId, isArmed]() {
				activePrefabId = isArmed ? InvalidAssetId : hitPfId;
				entityPaletteDirty = true;
			} });
			items.Push({ "Place at Viewport Center", "", [hitPfId, ViewportCenterPos]() {
				BeginEntityTransaction("Place Prefab");
				Entity created = PrefabManager::Instantiate(hitPfId, ViewportCenterPos(), 0.0f, true);
				if (created.Valid())
				{
					SelectSingleEntity(created.Id());
					EndEntityTransaction();
					UI::SetActiveTab(entityTabBar.root, 0, false);
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
					lightPaletteDirty = true;
				}
				else { CancelEntityTransaction(); }
			} });
			items.Push({ "Edit Prefab...", "", [hitPfId]() {
				OpenPrefabEditor(false, hitPfId);
			} });
			items.Push(ContextMenuItem::Separator());
			items.Push({ "Delete Prefab", "", [hitPfId]() {
				PrefabManager::DeletePrefab(hitPfId);
				if (activePrefabId == hitPfId) { activePrefabId = InvalidAssetId; }
				SetStatusToast("Deleted prefab and unpacked live instances.");
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			}, false, true, false });

			OpenContextMenu(mousePos, Move(items));
		}
	}
}

void Editor::SubmitEditorEntityGizmos()
{
	if (SceneManager::CurrentState() != EngineState::Editor) { return; }

	F32 camZoom = 1.0f;
	if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
	{
		camZoom = Math::Max(0.1f, Registry::GetTransform(cameraEntity.Id()).scale.x);
	}

	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();
	const bool entityToolActive = (activeTool == EditorTool::Entity);

	auto SubmitQuad = [&](const Vector2& pos, const Vector2& size, F32 rotation, const Vector4& color, U32 zIndex)
	{
		Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(pos, 0.0f));
		if (rotation != 0.0f)
		{
			model = Matrix4::RotateRadians(model, rotation, Vector3(0.0f, 0.0f, 1.0f));
		}
		model = Matrix4::Scale(model, Vector3(size, 1.0f));

		SpriteData data{};
		data.model = model;
		data.color = color;
		data.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		data.textureIndex = whiteSlot;
		data.normalTextureIndex = Renderer::InvalidBindlessIndex;
		data.zIndex = zIndex;
		data.castShadow = 0;
		Renderer::SubmitSprite(data);
	};

	auto SubmitWireBox = [&](const Vector2& center, const Vector2& halfExtents, F32 thick, const Vector4& color, U32 zIndex)
	{
		const F32 w = halfExtents.x * 2.0f + thick;
		const F32 h = halfExtents.y * 2.0f + thick;
		SubmitQuad({ center.x, center.y - halfExtents.y }, { w, thick }, 0.0f, color, zIndex);
		SubmitQuad({ center.x, center.y + halfExtents.y }, { w, thick }, 0.0f, color, zIndex);
		SubmitQuad({ center.x - halfExtents.x, center.y }, { thick, h }, 0.0f, color, zIndex);
		SubmitQuad({ center.x + halfExtents.x, center.y }, { thick, h }, 0.0f, color, zIndex);
	};

	auto SubmitLine = [&](const Vector2& a, const Vector2& b, F32 thick, const Vector4& color, U32 zIndex)
	{
		const Vector2 d = b - a;
		const F32 len = Math::Length(d);
		if (len <= 0.001f) { return; }
		const F32 angle = std::atan2(d.y, d.x);
		SubmitQuad((a + b) * 0.5f, { len + thick * 0.5f, thick }, angle, color, zIndex);
	};

	auto SubmitWireCircle = [&](const Vector2& center, F32 radius, U32 segs, F32 thick, const Vector4& color, U32 zIndex)
	{
		if (radius <= 0.25f) { return; }
		constexpr F32 TwoPi = 6.28318530718f;
		const F32 step = TwoPi / static_cast<F32>(segs);
		Vector2 prev{ center.x + radius, center.y };
		for (U32 s = 1; s <= segs; ++s)
		{
			const F32 a = step * static_cast<F32>(s);
			const Vector2 next{ center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
			SubmitLine(prev, next, thick, color, zIndex);
			prev = next;
		}
	};

	auto SubmitWireCapsule = [&](const Vector2& c, F32 r, F32 halfTotal, bool horizontal, F32 thick, const Vector4& color, U32 zIndex)
	{
		const F32 segHalf = Math::Max(0.0f, halfTotal - r);
		if (segHalf <= 0.01f)
		{
			SubmitWireCircle(c, r, 24, thick, color, zIndex);
			return;
		}
		constexpr U32 ArcSegs = 12;
		constexpr F32 Pi = 3.14159265f;
		if (horizontal)
		{
			const Vector2 pL{ c.x - segHalf, c.y };
			const Vector2 pR{ c.x + segHalf, c.y };
			SubmitLine({ pL.x, c.y - r }, { pR.x, c.y - r }, thick, color, zIndex);
			SubmitLine({ pL.x, c.y + r }, { pR.x, c.y + r }, thick, color, zIndex);
			for (U32 s = 0; s < ArcSegs; ++s)
			{
				const F32 a0 = (Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 a1 = (Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pL.x + std::cos(a0) * r, pL.y + std::sin(a0) * r }, { pL.x + std::cos(a1) * r, pL.y + std::sin(a1) * r }, thick, color, zIndex);
				const F32 b0 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 b1 = (-Pi * 0.5f) + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pR.x + std::cos(b0) * r, pR.y + std::sin(b0) * r }, { pR.x + std::cos(b1) * r, pR.y + std::sin(b1) * r }, thick, color, zIndex);
			}
		}
		else
		{
			const Vector2 pT{ c.x, c.y - segHalf };
			const Vector2 pB{ c.x, c.y + segHalf };
			SubmitLine({ c.x - r, pT.y }, { c.x - r, pB.y }, thick, color, zIndex);
			SubmitLine({ c.x + r, pT.y }, { c.x + r, pB.y }, thick, color, zIndex);
			for (U32 s = 0; s < ArcSegs; ++s)
			{
				const F32 a0 = Pi + (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 a1 = Pi + (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pT.x + std::cos(a0) * r, pT.y + std::sin(a0) * r }, { pT.x + std::cos(a1) * r, pT.y + std::sin(a1) * r }, thick, color, zIndex);
				const F32 b0 = (Pi * static_cast<F32>(s) / static_cast<F32>(ArcSegs));
				const F32 b1 = (Pi * static_cast<F32>(s + 1) / static_cast<F32>(ArcSegs));
				SubmitLine({ pB.x + std::cos(b0) * r, pB.y + std::sin(b0) * r }, { pB.x + std::cos(b1) * r, pB.y + std::sin(b1) * r }, thick, color, zIndex);
			}
		}
	};

	PruneDeadSelection();
	Vector<U32> gameEntities = GetWorldSceneEntities();
	const F32 lineThick = 2.0f / camZoom;
	const F32 unitPx = Tilemap::UnitSize();

	for (U32 id : gameEntities)
	{
		const Transform2D t = Registry::GetWorldTransform(id);
		const bool hasSprite = Registry::HasComponent<SpriteComponent>(id);
		const bool hasLight = Registry::HasComponent<PointLight>(id);
		const bool isPrefab = Registry::HasComponent<PrefabInstance>(id);
		const bool isSelected = entityToolActive && IsEntitySelected(id);

		if (!hasSprite && !hasLight)
		{
			const F32 sz = (isSelected ? 16.0f : 12.0f) / camZoom;
			const Vector4 fill = isPrefab
				? Vector4(0.28f, 0.62f, 0.96f, entityToolActive ? 0.92f : 0.60f)
				: Vector4(0.76f, 0.78f, 0.84f, entityToolActive ? 0.88f : 0.55f);
			SubmitQuad(t.position, { sz + 3.0f / camZoom, sz + 3.0f / camZoom }, 0.785398f, { 0.06f, 0.06f, 0.08f, 0.85f }, 8900);
			SubmitQuad(t.position, { sz, sz }, 0.785398f, fill, 8901);
		}

		// Always-visible subtle gizmos for ScenePortal, MovingPlatform, and SpotLight
		if (Registry::HasComponent<ScenePortal>(id))
		{
			const ScenePortal& portal = Registry::GetComponent<ScenePortal>(id);
			const Vector2 absScale = Math::Abs(t.scale);
			const Vector2 pCenter = t.position + portal.offset * t.scale * unitPx;
			const Vector2 pHalf = portal.halfExtents * absScale * unitPx;
			const F32 fillAlpha = isSelected ? 0.24f : (entityToolActive ? 0.14f : 0.08f);
			const F32 lineAlpha = isSelected ? 0.95f : (entityToolActive ? 0.72f : 0.42f);
			const Vector4 portalFill = portal.enabled
				? Vector4(0.18f, 0.86f, 0.92f, fillAlpha)
				: Vector4(0.55f, 0.55f, 0.60f, fillAlpha);
			const Vector4 portalLine = portal.enabled
				? Vector4(0.22f, 0.92f, 0.98f, lineAlpha)
				: Vector4(0.60f, 0.60f, 0.65f, lineAlpha);
			SubmitQuad(pCenter, pHalf * 2.0f, 0.0f, portalFill, 8890);
			SubmitWireBox(pCenter, pHalf, (isSelected ? 2.0f : 1.5f) / camZoom, portalLine, 9048);
		}

		if (Registry::HasComponent<MovingPlatform>(id))
		{
			const MovingPlatform& plat = Registry::GetComponent<MovingPlatform>(id);
			const Vector2 startPos = plat.initialized ? plat.originPosition : t.position;
			const Vector2 endPos = startPos + plat.moveOffset * unitPx;
			const F32 alpha = isSelected ? 0.95f : (entityToolActive ? 0.58f : 0.30f);
			const Vector4 pathCol = plat.oneWay
				? Vector4(0.98f, 0.78f, 0.24f, alpha)
				: Vector4(0.25f, 0.92f, 0.92f, alpha);
			SubmitLine(startPos, endPos, (isSelected ? 2.0f : 1.4f) / camZoom, pathCol, 9046);
			SubmitWireCircle(startPos, 4.0f / camZoom, 12, 1.5f / camZoom, pathCol, 9047);
			SubmitWireCircle(endPos, 4.5f / camZoom, 12, 1.5f / camZoom, pathCol, 9047);
			// Arrowhead at endPos
			const Vector2 dir = endPos - startPos;
			const F32 len = Math::Length(dir);
			if (len > 4.0f)
			{
				const Vector2 n = dir / len;
				const Vector2 perp{ -n.y, n.x };
				const F32 hs = 8.0f / camZoom;
				SubmitLine(endPos, endPos - n * hs + perp * (hs * 0.55f), 1.6f / camZoom, pathCol, 9047);
				SubmitLine(endPos, endPos - n * hs - perp * (hs * 0.55f), 1.6f / camZoom, pathCol, 9047);
			}
		}

		if (Registry::HasComponent<SpotLight>(id))
		{
			const SpotLight& sl = Registry::GetComponent<SpotLight>(id);
			const F32 alpha = isSelected ? 0.90f : (entityToolActive ? 0.40f : 0.20f);
			const Vector4 coneCol{ sl.color.x, sl.color.y, sl.color.z, alpha };
			constexpr F32 Deg2Rad = 3.14159265f / 180.0f;
			const F32 baseRad = t.rotation + sl.directionAngle * Deg2Rad;
			const F32 outerRad = Math::Clamp(sl.outerAngle, 2.0f, 90.0f) * Deg2Rad;
			const F32 r = Math::Max(8.0f, sl.radius);
			const Vector2 pL{ t.position.x + std::cos(baseRad - outerRad) * r, t.position.y + std::sin(baseRad - outerRad) * r };
			const Vector2 pR{ t.position.x + std::cos(baseRad + outerRad) * r, t.position.y + std::sin(baseRad + outerRad) * r };
			SubmitLine(t.position, pL, 1.5f / camZoom, coneCol, 9045);
			SubmitLine(t.position, pR, 1.5f / camZoom, coneCol, 9045);
			constexpr U32 ConeSegs = 12;
			Vector2 prev = pL;
			for (U32 s = 1; s <= ConeSegs; ++s)
			{
				const F32 a = (baseRad - outerRad) + (2.0f * outerRad) * (static_cast<F32>(s) / static_cast<F32>(ConeSegs));
				const Vector2 next{ t.position.x + std::cos(a) * r, t.position.y + std::sin(a) * r };
				SubmitLine(prev, next, 1.5f / camZoom, coneCol, 9045);
				prev = next;
			}
		}

		if (isSelected)
		{
			const Vector2 half = GetEntityVisualHalfExtents(id);
			const bool isPrimary = (id == selectedEntityId);
			const Vector4 boxCol = isPrefab
				? Vector4(0.35f, 0.72f, 1.0f, isPrimary ? 0.98f : 0.75f)
				: Vector4(ColSelectionGold.r, ColSelectionGold.g, ColSelectionGold.b, isPrimary ? 0.98f : 0.75f);
			SubmitWireBox(t.position, half + Vector2(2.0f / camZoom), lineThick, boxCol, 9050);

			const Vector2 absScale = Math::Abs(t.scale);
			if (Registry::HasComponent<ColliderAABB>(id))
			{
				const ColliderAABB& col = Registry::GetComponent<ColliderAABB>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				SubmitWireBox(t.position + col.offset * t.scale * unitPx, col.halfExtents * absScale * unitPx, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<ColliderCircle>(id))
			{
				const ColliderCircle& col = Registry::GetComponent<ColliderCircle>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				const F32 r = Math::Max(1.0f, col.radius * Math::Max(absScale.x, absScale.y) * unitPx);
				SubmitWireCircle(t.position + col.offset * t.scale * unitPx, r, 24, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<ColliderCapsule>(id))
			{
				const ColliderCapsule& col = Registry::GetComponent<ColliderCapsule>(id);
				const Vector4 colColor = col.isTrigger
					? Vector4(0.98f, 0.72f, 0.20f, 0.90f)
					: Vector4(0.25f, 0.92f, 0.42f, 0.85f);
				const bool horiz = (col.direction == CapsuleDirection::Horizontal);
				const F32 r = Math::Max(1.0f, col.radius * (horiz ? absScale.y : absScale.x) * unitPx);
				const F32 halfTot = Math::Max(r, (col.height * 0.5f) * (horiz ? absScale.x : absScale.y) * unitPx);
				SubmitWireCapsule(t.position + col.offset * t.scale * unitPx, r, halfTot, horiz, 1.5f / camZoom, colColor, 9051);
			}
			if (Registry::HasComponent<Hurtbox>(id))
			{
				const Hurtbox& hb = Registry::GetComponent<Hurtbox>(id);
				SubmitWireBox(t.position + hb.offset * t.scale * unitPx, hb.halfExtents * absScale * unitPx, 1.5f / camZoom, { 0.25f, 0.82f, 0.96f, 0.80f }, 9052);
			}
			if (Registry::HasComponent<Hitbox>(id))
			{
				const Hitbox& hit = Registry::GetComponent<Hitbox>(id);
				SubmitWireBox(t.position + hit.offset * t.scale * unitPx, hit.halfExtents * absScale * unitPx, 1.5f / camZoom, { 0.96f, 0.30f, 0.30f, 0.80f }, 9053);
			}
			if (Registry::HasComponent<LightOccluder>(id))
			{
				const LightOccluder& occ = Registry::GetComponent<LightOccluder>(id);
				const Vector2 occC = t.position + occ.offset * t.scale * unitPx;
				const Vector2 occH = occ.halfExtents * absScale * unitPx;
				const Vector4 occCol = (occ.opacity < 0.99f)
					? Vector4(0.45f, 0.85f, 1.0f, 0.85f)
					: Vector4(0.95f, 0.42f, 0.85f, 0.90f);
				if (occ.shape == LightOccluderShape::Circle) { SubmitWireCircle(occC, Math::Max(occH.x, occH.y), 20, 1.5f / camZoom, occCol, 9054); }
				else { SubmitWireBox(occC, occH, 1.5f / camZoom, occCol, 9054); }
			}
			if (Registry::HasComponent<Camera>(id))
			{
				const Camera& cam = Registry::GetComponent<Camera>(id);
				const F32 z = Math::Max(0.05f, cam.zoom);
				const Vector2 viewHalf = Vector2(static_cast<F32>(Renderer::TargetRenderWidth), static_cast<F32>(Renderer::TargetRenderHeight)) * (0.5f / z);
				SubmitWireBox(t.position, viewHalf, 1.8f / camZoom, { 0.95f, 0.95f, 0.98f, 0.85f }, 9055);
				if (cam.clampToBounds)
				{
					const Vector2 bCenter = (cam.boundsMin + cam.boundsMax) * 0.5f;
					const Vector2 bHalf = Math::Abs(cam.boundsMax - cam.boundsMin) * 0.5f;
					SubmitWireBox(bCenter, bHalf, 1.5f / camZoom, { 0.95f, 0.62f, 0.22f, 0.65f }, 9054);
				}
			}
			if (Registry::HasComponent<DirectionalLight>(id))
			{
				const DirectionalLight& dl = Registry::GetComponent<DirectionalLight>(id);
				constexpr F32 Deg2Rad = 3.14159265f / 180.0f;
				const F32 rad = dl.directionAngle * Deg2Rad;
				const Vector2 dir{ std::cos(rad), std::sin(rad) };
				const Vector2 perp{ -dir.y, dir.x };
				const Vector4 col{ dl.color.x, dl.color.y, dl.color.z, 0.92f };
				const F32 len = 36.0f / camZoom;
				const F32 sp = 10.0f / camZoom;
				for (I32 k = -1; k <= 1; ++k)
				{
					const Vector2 a = t.position + perp * (sp * static_cast<F32>(k)) - dir * (len * 0.35f);
					const Vector2 b = a + dir * len;
					SubmitLine(a, b, 1.6f / camZoom, col, 9055);
					SubmitLine(b, b - dir * (6.0f / camZoom) + perp * (3.5f / camZoom), 1.6f / camZoom, col, 9055);
					SubmitLine(b, b - dir * (6.0f / camZoom) - perp * (3.5f / camZoom), 1.6f / camZoom, col, 9055);
				}
			}
			if (Registry::HasComponent<AudioEmitter>(id))
			{
				const AudioEmitter& ae = Registry::GetComponent<AudioEmitter>(id);
				if (ae.spatial)
				{
					SubmitWireCircle(t.position, ae.minDistance, 24, 1.4f / camZoom, { 0.35f, 0.88f, 0.96f, 0.85f }, 9054);
					SubmitWireCircle(t.position, ae.maxDistance, 32, 1.2f / camZoom, { 0.35f, 0.88f, 0.96f, 0.42f }, 9054);
				}
			}
		}
	}

	// Interactive Move / Rotate / Scale Gizmo at selection centroid
	if (entityToolActive && !selectedEntityIds.Empty())
	{
		const Vector2 pivot = GetSelectionPivot();
		const F32 armLen = 46.0f / camZoom;
		const F32 thick = 2.6f / camZoom;
		const GizmoAxis hi = (activeGizmoAxis != GizmoAxis::None) ? activeGizmoAxis : hoveredGizmoAxis;

		const Vector4 colX = (hi == GizmoAxis::X) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.95f, 0.28f, 0.28f, 0.96f);
		const Vector4 colY = (hi == GizmoAxis::Y) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.28f, 0.92f, 0.42f, 0.96f);
		const Vector4 colC = (hi == GizmoAxis::XY) ? Vector4(1.0f, 0.98f, 0.72f, 1.0f) : Vector4(0.98f, 0.82f, 0.26f, 0.95f);

		if (gizmoMode == GizmoMode::Move)
		{
			const Vector2 tipX{ pivot.x + armLen, pivot.y };
			const Vector2 tipY{ pivot.x, pivot.y + armLen };
			const F32 hs = 8.0f / camZoom;
			SubmitLine(pivot, tipX, thick, colX, 9100);
			SubmitLine(tipX, { tipX.x - hs, tipX.y - hs * 0.55f }, thick, colX, 9100);
			SubmitLine(tipX, { tipX.x - hs, tipX.y + hs * 0.55f }, thick, colX, 9100);

			SubmitLine(pivot, tipY, thick, colY, 9100);
			SubmitLine(tipY, { tipY.x - hs * 0.55f, tipY.y - hs }, thick, colY, 9100);
			SubmitLine(tipY, { tipY.x + hs * 0.55f, tipY.y - hs }, thick, colY, 9100);

			SubmitQuad(pivot, { 11.0f / camZoom, 11.0f / camZoom }, 0.0f, colC, 9102);
		}
		else if (gizmoMode == GizmoMode::Rotate)
		{
			const F32 ringR = 42.0f / camZoom;
			const Vector4 ringCol = (hi == GizmoAxis::RotateRing) ? Vector4(1.0f, 0.95f, 0.55f, 1.0f) : Vector4(0.28f, 0.86f, 0.98f, 0.95f);
			SubmitWireCircle(pivot, ringR, 36, thick, ringCol, 9100);
			const F32 angle = (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
				? Registry::GetWorldTransform(selectedEntityId).rotation
				: 0.0f;
			const Vector2 handlePt{ pivot.x + std::cos(angle) * ringR, pivot.y + std::sin(angle) * ringR };
			SubmitLine(pivot, handlePt, 1.8f / camZoom, ringCol, 9101);
			SubmitQuad(handlePt, { 9.0f / camZoom, 9.0f / camZoom }, 0.785398f, ringCol, 9102);
			SubmitQuad(pivot, { 6.0f / camZoom, 6.0f / camZoom }, 0.0f, colC, 9102);
		}
		else if (gizmoMode == GizmoMode::Scale)
		{
			const Vector2 tipX{ pivot.x + armLen, pivot.y };
			const Vector2 tipY{ pivot.x, pivot.y + armLen };
			const F32 tipSz = 9.0f / camZoom;
			SubmitLine(pivot, tipX, thick, colX, 9100);
			SubmitQuad(tipX, { tipSz, tipSz }, 0.0f, colX, 9101);

			SubmitLine(pivot, tipY, thick, colY, 9100);
			SubmitQuad(tipY, { tipSz, tipSz }, 0.0f, colY, 9101);

			SubmitQuad(pivot, { 11.0f / camZoom, 11.0f / camZoom }, 0.0f, colC, 9102);
		}
	}

	// Marquee selection box overlay
	if (marqueeSelecting)
	{
		const Vector2 mCenter = (marqueeStartWorld + marqueeEndWorld) * 0.5f;
		const Vector2 mHalf = Math::Abs(marqueeEndWorld - marqueeStartWorld) * 0.5f;
		if (mHalf.x > 1.0f || mHalf.y > 1.0f)
		{
			SubmitQuad(mCenter, mHalf * 2.0f, 0.0f, { 0.24f, 0.56f, 0.96f, 0.18f }, 9120);
			SubmitWireBox(mCenter, mHalf, 1.6f / camZoom, { 0.36f, 0.74f, 1.0f, 0.95f }, 9121);
		}
	}
}

void Editor::RebuildEntityPalette()
{
	entityPaletteDirty = false;
	hierarchyWindowDirty = true;
	entityPosXInput = {};
	entityPosYInput = {};
	ClearAssetDropTargets();

	if (!entityPaletteScroll.content.Valid() || !prefabListScroll.content.Valid()) { return; }

	if (entityPaletteScroll.viewport.Valid() && Registry::IsAlive(entityPaletteScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(entityPaletteScroll.viewport.Id()))
	{
		savedEntityPaletteScrollY = Registry::GetComponent<UIScrollArea>(entityPaletteScroll.viewport.Id()).scrollOffset.y;
	}
	if (prefabListScroll.viewport.Valid() && Registry::IsAlive(prefabListScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(prefabListScroll.viewport.Id()))
	{
		savedPrefabTabScrollY = Registry::GetComponent<UIScrollArea>(prefabListScroll.viewport.Id()).scrollOffset.y;
	}

	UI::DestroyChildren(entityPaletteScroll.content);
	UI::DestroyChildren(prefabListScroll.content);

	if (selectedEntityId != U32_MAX &&
		(!Registry::IsAlive(selectedEntityId) ||
			Registry::HasComponent<UIRect>(selectedEntityId) ||
			Registry::HasComponent<NoSerialization>(selectedEntityId)))
	{
		selectedEntityId = U32_MAX;
		draggingEntity = false;
		showAddComponentMenu = false;
	}
	if (activePrefabId != InvalidAssetId && !PrefabManager::Get(activePrefabId))
	{
		activePrefabId = InvalidAssetId;
	}

	constexpr F32 SidePad = 10.0f;
	const F32 panelW = (lastPaletteWidth > 40.0f) ? lastPaletteWidth : 240.0f;
	const F32 usableW = Math::Max(130.0f, panelW - SidePad * 2.0f - 10.0f);
	const F32 halfW = (usableW - 6.0f) * 0.5f;

	// ---- PREFABS TAB ----
	{
		F32 py = 6.0f;
		Vector<std::shared_ptr<Prefab>> prefabs = PrefabManager::GetAllLoaded();
		std::sort(prefabs.begin(), prefabs.end(), [](const std::shared_ptr<Prefab>& a, const std::shared_ptr<Prefab>& b) {
			return a->name < b->name;
		});

		String pfHdr(FORMAT, "PREFABS (", prefabs.Size(), ")");
		UI::CreateText({ { SidePad, py }, { usableW, 18_px } }, pfHdr, 12_px, false, false, ColTextMuted, prefabListScroll.content).AddComponent<UIIgnoreHitTest>();
		py += 20.0f;

		prefabRowEntities.Clear();
		if (prefabs.Empty())
		{
			Entity emptyPf = UI::CreateText(
				{ { SidePad, py }, { usableW, 40_px } },
				"No prefabs yet. Click '+ New' above to create a reusable prefab.",
				11_px, true, false, ColTextMuted, prefabListScroll.content
			);
			emptyPf.AddComponent<UIIgnoreHitTest>();
			py += 44.0f;
		}
		else
		{
			for (U32 i = 0; i < static_cast<U32>(prefabs.Size()); ++i)
			{
				const std::shared_ptr<Prefab>& pf = prefabs[i];
				const bool isBrush = (pf->id == activePrefabId);

				Button row = UI::CreateButton(
					{ { SidePad, py }, { usableW, 30_px } },
					"", isBrush ? ColButtonActive : ColSurfaceAlt, prefabListScroll.content, true, true
				);
				SetBorder(row.entity, isBrush ? 1.5f : 1.0f, isBrush ? ColSelectionGold : ColBorderSubtle, 4.0f);
				prefabRowEntities.Push({ pf->id, row.entity });

				Entity icon = UI::CreatePanel({ { 5_px, 5_px }, { 20_px, 20_px } }, ColPrefabBlue, row.entity);
				SetBorder(icon, 1.0f, ColBorderSubtle, 3.0f);
				if (const PrefabComponentData* sp = pf->FindComponent("SpriteComponent"))
				{
					Color tint{ 1.0f, 1.0f, 1.0f, 1.0f };
					if (const String* cStr = sp->fields.Get("color"))
					{
						SpriteComponent tmp{};
						if (const ComponentMeta* sm = ComponentReflection::FindByName("SpriteComponent"))
						{
							if (const FieldDesc* cf = sm->FindField("color"))
							{
								ComponentReflection::TextToField(&tmp, *cf, *cStr);
								tint = { tmp.color.x, tmp.color.y, tmp.color.z, tmp.color.w };
							}
						}
					}
					Registry::GetComponent<UIPanel>(icon.Id()).color = tint;
					if (const String* tStr = sp->fields.Get("textureId"); tStr && !tStr->Empty())
					{
						AssetId texId = HashAssetKey(tStr->View());
						if (AssetRegistry::Exists(texId))
						{
							Resources::Load<Texture>(texId);
							Registry::GetComponent<UIPanel>(icon.Id()).SetTexture(texId);
						}
					}
				}
				else if (pf->FindComponent("PointLight"))
				{
					Registry::GetComponent<UIPanel>(icon.Id()).color = { 1.0f, 0.85f, 0.45f, 1.0f };
				}
				icon.AddComponent<UIIgnoreHitTest>();

				Entity lbl = UI::CreateText({ { 30_px, 0_px }, { Math::Max(40.0f, usableW - 38.0f), 30_px } }, pf->name, 12_px, false, true, ColTextPrimary, row.entity);
				lbl.GetComponent<UIText>().verticalCenter = true;
				lbl.AddComponent<UIIgnoreHitTest>();

				AssetId pfId = pf->id;
				row.interactable.onClickName = String(FORMAT, "EntEd_PickPf_", i);
				UI::RegisterAction(row.interactable.onClickName, [pfId]() {
					activePrefabId = (activePrefabId == pfId) ? InvalidAssetId : pfId;
					entityPaletteDirty = true;
				});

				py += 34.0f;
			}
		}

		Button spawnBtn = UI::CreateButton(
			{ { SidePad, py }, { halfW, 26_px } },
			activePrefabId != InvalidAssetId ? "Place Center" : "+ Empty Entity",
			ColPlayActive, prefabListScroll.content, true, true
		);
		spawnBtn.interactable.onClickName = "EntEd_SpawnCenter";
		UI::RegisterAction("EntEd_SpawnCenter", []() {
			Vector2 spawnPos{ 128.0f, 128.0f };
			if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
			{
				const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
				F32 zoom = Math::Max(0.1f, camT.scale.x);
				spawnPos = camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
			}
			Entity created{};
			if (activePrefabId != InvalidAssetId)
			{
				created = PrefabManager::Instantiate(activePrefabId, spawnPos, 0.0f, true);
			}
			else
			{
				created = Registry::CreateEntity(spawnPos, { 1.0f, 1.0f }, 0.0f);
				created.AddComponent<EntityName>().name = "NewEntity";
			}
			if (created.Valid())
			{
				SelectSingleEntity(created.Id());
				UI::SetActiveTab(entityTabBar.root, 0, false);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
				lightPaletteDirty = true;
			}
		});

		Button modeBtn = UI::CreateButton(
			{ { SidePad + halfW + 6.0f, py }, { halfW, 26_px } },
			activePrefabId != InvalidAssetId ? "Clear Brush" : "+ New Prefab",
			ColButtonIdle, prefabListScroll.content, true, true
		);
		modeBtn.interactable.onClickName = "EntEd_ModeBtn";
		UI::RegisterAction("EntEd_ModeBtn", []() {
			if (activePrefabId != InvalidAssetId)
			{
				activePrefabId = InvalidAssetId;
				entityPaletteDirty = true;
			}
			else
			{
				OpenPrefabEditor(true);
			}
		});
		py += 32.0f;

		Entity hintTxt = UI::CreateText(
			{ { SidePad, py }, { usableW, 30_px } },
			"LMB: Select / Drag / Place  |  Shift: Snap\nCtrl+D: Duplicate  |  RMB / Del: Delete",
			10_px, true, false, ColTextMuted, prefabListScroll.content
		);
		hintTxt.AddComponent<UIIgnoreHitTest>();
		py += 34.0f;

		UI::CreateContainer({ { SidePad, py }, { usableW, 10_px } }, prefabListScroll.content).AddComponent<UIIgnoreHitTest>();
		MarkNoSerSubtree(prefabListScroll.content);

		if (savedPrefabTabScrollY != 0.0f && prefabListScroll.viewport.Valid() && Registry::IsAlive(prefabListScroll.viewport.Id()) &&
			Registry::HasComponent<UIScrollArea>(prefabListScroll.viewport.Id()))
		{
			Registry::GetComponent<UIScrollArea>(prefabListScroll.viewport.Id()).scrollOffset.y = savedPrefabTabScrollY;
		}
	}

	// ---- INSPECTOR TAB ----
	PruneDeadSelection();
	F32 y = 6.0f;

	// Gizmo Mode Bar (Move / Rotate / Scale)
	{
		const F32 gGap = 4.0f;
		const F32 gW = (usableW - gGap * 2.0f) / 3.0f;
		Button bMove = UI::CreateButton({ { SidePad, y }, { gW, 22_px } }, "Move (W)", gizmoMode == GizmoMode::Move ? ColButtonActive : ColButtonIdle, entityPaletteScroll.content, true, true);
		bMove.interactable.onClickName = "EntEd_GizMove";
		UI::RegisterAction("EntEd_GizMove", []() { gizmoMode = GizmoMode::Move; entityPaletteDirty = true; });

		Button bRot = UI::CreateButton({ { SidePad + (gW + gGap), y }, { gW, 22_px } }, "Rot (E)", gizmoMode == GizmoMode::Rotate ? ColButtonActive : ColButtonIdle, entityPaletteScroll.content, true, true);
		bRot.interactable.onClickName = "EntEd_GizRot";
		UI::RegisterAction("EntEd_GizRot", []() { gizmoMode = GizmoMode::Rotate; entityPaletteDirty = true; });

		Button bScl = UI::CreateButton({ { SidePad + (gW + gGap) * 2.0f, y }, { gW, 22_px } }, "Scale (R)", gizmoMode == GizmoMode::Scale ? ColButtonActive : ColButtonIdle, entityPaletteScroll.content, true, true);
		bScl.interactable.onClickName = "EntEd_GizScl";
		UI::RegisterAction("EntEd_GizScl", []() { gizmoMode = GizmoMode::Scale; entityPaletteDirty = true; });
		y += 28.0f;
	}

	if (selectedEntityIds.Size() > 1)
	{
		Entity multiBanner = UI::CreatePanel({ { SidePad, y }, { usableW, 56_px } }, ColSurfaceAlt, entityPaletteScroll.content);
		SetBorder(multiBanner, 1.0f, ColSelectionGold, 4.0f);

		Entity multiLbl = UI::CreateText(
			{ { 8_px, 4_px }, { usableW - 16.0f, 18_px } },
			String(FORMAT, selectedEntityIds.Size(), " Entities Selected (Right-Click for actions)"),
			11_px, false, true, ColSelectionGold, multiBanner
		);
		multiLbl.AddComponent<UIIgnoreHitTest>();

		const F32 aGap = 4.0f;
		const F32 aW = (usableW - 16.0f - aGap * 5.0f) / 6.0f;
		const char* alignLabels[6] = { "L", "CX", "R", "T", "CY", "B" };
		for (U32 ai = 0; ai < 6; ++ai)
		{
			Button ab = UI::CreateButton({ { 8.0f + (aW + aGap) * (F32)ai, 26_px }, { aW, 22_px } }, alignLabels[ai], ColButtonIdle, multiBanner, true, true);
			ab.interactable.onClickName = String(FORMAT, "EntEd_Align_", ai);
			UI::RegisterAction(ab.interactable.onClickName, [ai]() {
				PruneDeadSelection();
				if (selectedEntityIds.Size() < 2) { return; }
				F32 minX = 1e18f, maxX = -1e18f, minY = 1e18f, maxY = -1e18f;
				for (U32 id : selectedEntityIds)
				{
					const Vector2 p = Registry::GetWorldTransform(id).position;
					minX = Math::Min(minX, p.x); maxX = Math::Max(maxX, p.x);
					minY = Math::Min(minY, p.y); maxY = Math::Max(maxY, p.y);
				}
				BeginEntityTransaction("Align Entities");
				for (U32 id : selectedEntityIds)
				{
					Vector2 p = Registry::GetWorldTransform(id).position;
					if (ai == 0)      { p.x = minX; }
					else if (ai == 1) { p.x = (minX + maxX) * 0.5f; }
					else if (ai == 2) { p.x = maxX; }
					else if (ai == 3) { p.y = minY; }
					else if (ai == 4) { p.y = (minY + maxY) * 0.5f; }
					else if (ai == 5) { p.y = maxY; }
					Registry::SetWorldPosition(id, p);
				}
				EndEntityTransaction();
				entityPaletteDirty = true;
			});
		}

		y += 62.0f;
	}

	if (selectedEntityId == U32_MAX || !Registry::IsAlive(selectedEntityId))
	{
		Entity emptyTxt = UI::CreateText(
			{ { SidePad, y + 6.0f }, { usableW, 48_px } },
			"No entity selected.\nSelect in Hierarchy, click, or drag a box in the viewport.",
			11_px, true, false, ColTextMuted, entityPaletteScroll.content
		);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		MarkNoSerSubtree(entityPaletteScroll.content);
		return;
	}

	if (selectedEntityId != U32_MAX && Registry::IsAlive(selectedEntityId))
	{
		const U32 selId = selectedEntityId;

		Entity secHdr = UI::CreateText({ { SidePad, y }, { usableW - 56.0f, 22_px } }, "INSPECTOR", 12_px, false, false, ColTextMuted, entityPaletteScroll.content);
		secHdr.GetComponent<UIText>().verticalCenter = true;
		secHdr.AddComponent<UIIgnoreHitTest>();

		Button focusBtn = UI::CreateButton({ { SidePad + usableW - 52.0f, y }, { 52_px, 22_px } }, "Focus", ColButtonIdle, entityPaletteScroll.content, true, true);
		focusBtn.interactable.onClickName = "EntEd_Focus";
		UI::RegisterAction("EntEd_Focus", [selId]() {
			if (!Registry::IsAlive(selId) || !cameraEntity.Valid() || !Registry::IsAlive(cameraEntity.Id())) { return; }
			Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			camT.position = Registry::GetWorldTransform(selId).position - Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		});
		y += 26.0f;

		Entity nameIn = UI::CreateTextInput({ { SidePad, y }, { usableW, 28_px } }, entityPaletteScroll.content, true);
		SetInputVal(nameIn, GetEntityDisplayName(selId), "Entity name...");
		Registry::GetComponent<UITextInput>(nameIn.Id()).onChangeName = "EntEd_NameChanged";
		UI::RegisterAction("EntEd_NameChanged", [selId, nameIn]() {
			if (!Registry::IsAlive(selId) || !Registry::IsAlive(nameIn.Id())) { return; }
			Registry::AddComponent<EntityName>(selId).name = Registry::GetComponent<UITextInput>(nameIn.Id()).text;
			hierarchyWindowDirty = true;
		});
		y += 32.0f;

		// Hierarchy Parent / Child controls
		{
			const U32 curParent = Registry::GetParent(selId);
			String parentLbl = (curParent != U32_MAX) ? ("Parent: " + GetEntityDisplayName(curParent)) : String("Parent: (Root)");

			EditorUI::CreateCyclePicker(
				entityPaletteScroll.content, SidePad, y, usableW - 58.0f, 24.0f,
				parentLbl, "EntEd_ParPrev", "EntEd_ParNext",
				[selId]() {
					Vector<U32> candidates;
					candidates.Push(U32_MAX);
					for (U32 cid : GetWorldSceneEntities())
					{
						if (cid != selId && !Registry::IsDescendantOf(cid, selId)) { candidates.Push(cid); }
					}
					U32 cur = Registry::GetParent(selId);
					I32 idx = 0;
					for (I32 i = 0; i < static_cast<I32>(candidates.Size()); ++i) { if (candidates[i] == cur) { idx = i; break; } }
					I32 prev = (idx - 1 + static_cast<I32>(candidates.Size())) % static_cast<I32>(candidates.Size());
					Registry::SetParent(selId, candidates[prev], true);
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				},
				[selId]() {
					Vector<U32> candidates;
					candidates.Push(U32_MAX);
					for (U32 cid : GetWorldSceneEntities())
					{
						if (cid != selId && !Registry::IsDescendantOf(cid, selId)) { candidates.Push(cid); }
					}
					U32 cur = Registry::GetParent(selId);
					I32 idx = 0;
					for (I32 i = 0; i < static_cast<I32>(candidates.Size()); ++i) { if (candidates[i] == cur) { idx = i; break; } }
					I32 next = (idx + 1) % static_cast<I32>(candidates.Size());
					Registry::SetParent(selId, candidates[next], true);
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				}
			);

			Button addChildBtn = UI::CreateButton({ { SidePad + usableW - 54.0f, y }, { 54_px, 24_px } }, "+Child", ColPlayActive, entityPaletteScroll.content, true, true);
			addChildBtn.interactable.onClickName = "EntEd_AddChild";
			UI::RegisterAction("EntEd_AddChild", [selId]() {
				if (!Registry::IsAlive(selId)) { return; }
				Entity child = Registry::CreateEntity({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 0.0f);
				child.AddComponent<EntityName>().name = "Child";
				Registry::SetParent(child.Id(), selId, false);
				SelectSingleEntity(child.Id());
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			});
			y += 28.0f;
		}

		const bool isLinkedPrefab = Registry::HasComponent<PrefabInstance>(selId);
		const PrefabInstance* prefabInstPtr = isLinkedPrefab ? &Registry::GetComponent<PrefabInstance>(selId) : nullptr;

		if (isLinkedPrefab)
		{
			const AssetId linkedId = prefabInstPtr->prefabId;
			std::shared_ptr<Prefab> linkedPf = PrefabManager::Get(linkedId);
			String pfLabel = linkedPf ? ("Prefab: " + linkedPf->name) : String("Prefab: (Missing)");
			if (prefabInstPtr->HasAnyOverrides())
			{
				pfLabel += " *";
			}

			Entity banner = UI::CreatePanel({ { SidePad, y }, { usableW, 56_px } }, ColPrefabBannerBg, entityPaletteScroll.content);
			SetBorder(banner, 1.0f, ColPrefabBlue, 4.0f);

			Entity pfLbl = UI::CreateText({ { 8_px, 4_px }, { usableW - 16.0f, 18_px } }, pfLabel, 11_px, false, true, ColOverrideAccent, banner);
			pfLbl.AddComponent<UIIgnoreHitTest>();

			const F32 bGap = 4.0f;
			const F32 bW = (usableW - 16.0f - bGap * 3.0f) * 0.25f;

			Button bEdit = UI::CreateButton({ { 8_px, 26_px }, { bW, 24_px } }, "Edit", ColButtonActive, banner, true, true);
			bEdit.interactable.onClickName = "EntEd_PfEdit";
			UI::RegisterAction("EntEd_PfEdit", [linkedId]() {
				if (linkedId != InvalidAssetId) { OpenPrefabEditor(false, linkedId); }
			});

			Button bApply = UI::CreateButton({ { 8.0f + (bW + bGap), 26_px }, { bW, 24_px } }, "Apply", ColPlayActive, banner, true, true);
			bApply.interactable.onClickName = "EntEd_PfApply";
			UI::RegisterAction("EntEd_PfApply", [selId]() {
				if (PrefabManager::ApplyInstanceToPrefab(selId))
				{
					SetStatusToast("Applied overrides to prefab and synced instances.");
					entityPaletteDirty = true;
				}
			});

			Button bRevert = UI::CreateButton({ { 8.0f + (bW + bGap) * 2.0f, 26_px }, { bW, 24_px } }, "Revert", ColButtonIdle, banner, true, true);
			bRevert.interactable.onClickName = "EntEd_PfRevert";
			UI::RegisterAction("EntEd_PfRevert", [selId]() {
				if (PrefabManager::RevertInstanceToPrefab(selId))
				{
					SetStatusToast("Reverted instance to prefab defaults.");
					entityPaletteDirty = true;
				}
			});

			Button bUnpack = UI::CreateButton({ { 8.0f + (bW + bGap) * 3.0f, 26_px }, { bW, 24_px } }, "Unpack", { 0.36f, 0.22f, 0.24f, 1.0f }, banner, true, true);
			bUnpack.interactable.onClickName = "EntEd_PfUnpack";
			UI::RegisterAction("EntEd_PfUnpack", [selId]() {
				PrefabManager::UnpackInstance(selId);
				SetStatusToast("Unpacked prefab instance.");
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			});

			y += 62.0f;
		}
		else
		{
			Button saveAsPfBtn = UI::CreateButton({ { SidePad, y }, { usableW, 26_px } }, "Save Entity as Prefab", ColButtonActive, entityPaletteScroll.content, true, true);
			saveAsPfBtn.interactable.onClickName = "EntEd_SaveAsPrefab";
			UI::RegisterAction("EntEd_SaveAsPrefab", [selId]() {
				if (!Registry::IsAlive(selId)) { return; }
				String pfName = GetEntityDisplayName(selId);
				if (!IsValidPrefabFileName(pfName)) { pfName = "NewPrefab"; }
				String path = "assets://prefabs/" + pfName + ".nhprefab";
				if (PrefabManager::CreatePrefabFromEntity(selId, pfName, path, true))
				{
					activePrefabId = AssetRegistry::GetIdFromPath(path);
					SetStatusToast("Saved prefab '" + pfName + "'.");
					entityPaletteDirty = true;
					hierarchyWindowDirty = true;
				}
				else
				{
					SetStatusToast("Failed to save prefab.", true);
				}
			});
			y += 32.0f;
		}

		// ---- TRANSFORM (Collapsible Card) ----
		{
			const String transKey = "__Transform";
			const bool isCollapsed = collapsedInspectorSections.Contains(transKey);
			CollapsibleSectionEntities transSec = UI::CreateCollapsibleSection(
				{ { SidePad, y }, { usableW, 26_px } },
				"Transform",
				entityPaletteScroll.content,
				isCollapsed,
				false,
				{ 0.30f, 0.58f, 0.90f, 1.0f },
				true
			);
			UICollapsibleSection& secComp = Registry::GetComponent<UICollapsibleSection>(transSec.root.Id());
			secComp.onToggleName = "EntEd_Toggle_Transform";
			UI::RegisterAction(secComp.onToggleName, [transKey]() {
				if (collapsedInspectorSections.Contains(transKey)) { collapsedInspectorSections.Remove(transKey); }
				else { collapsedInspectorSections.Insert(transKey); }
				entityPaletteDirty = true;
			});

			if (!isCollapsed)
			{
				Transform2D& selTrans = Registry::GetTransform(selId);
				const bool scaleOverridden = prefabInstPtr && prefabInstPtr->IsFieldOverridden("Transform2D", "scale");
				constexpr F32 InnerPad = 8.0f;
				const F32 innerW = Math::Max(80.0f, usableW - InnerPad * 2.0f);
				const F32 innerHalfW = (innerW - 6.0f) * 0.5f;
				F32 by = 6.0f;

				UI::CreateText({ { InnerPad, by }, { innerHalfW, 14_px } }, "Pos X", 10_px, false, false, ColTextMuted, transSec.body).AddComponent<UIIgnoreHitTest>();
				UI::CreateText({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 14_px } }, "Pos Y", 10_px, false, false, ColTextMuted, transSec.body).AddComponent<UIIgnoreHitTest>();
				by += 15.0f;

				entityPosXInput = UI::CreateTextInput({ { InnerPad, by }, { innerHalfW, 24_px } }, transSec.body, true);
				Registry::GetComponent<UITextInput>(entityPosXInput.Id()).type = UITextInput::InputType::Float;
				SetInputVal(entityPosXInput, FmtFloat(selTrans.position.x, 1), "X");
				Registry::GetComponent<UITextInput>(entityPosXInput.Id()).onChangeName = "EntEd_PosX";
				UI::RegisterAction("EntEd_PosX", [selId]() {
					F32 v = 0.0f;
					if (Registry::IsAlive(selId) && entityPosXInput.Valid() && Registry::IsAlive(entityPosXInput.Id()) &&
						TryParseFloat(Registry::GetComponent<UITextInput>(entityPosXInput.Id()).text, v))
					{
						BeginEntityTransaction("Edit Position X", String(FORMAT, "PosX_", selId));
						Registry::GetTransform(selId).position.x = v;
						EndEntityTransaction();
					}
				});

				entityPosYInput = UI::CreateTextInput({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 24_px } }, transSec.body, true);
				Registry::GetComponent<UITextInput>(entityPosYInput.Id()).type = UITextInput::InputType::Float;
				SetInputVal(entityPosYInput, FmtFloat(selTrans.position.y, 1), "Y");
				Registry::GetComponent<UITextInput>(entityPosYInput.Id()).onChangeName = "EntEd_PosY";
				UI::RegisterAction("EntEd_PosY", [selId]() {
					F32 v = 0.0f;
					if (Registry::IsAlive(selId) && entityPosYInput.Valid() && Registry::IsAlive(entityPosYInput.Id()) &&
						TryParseFloat(Registry::GetComponent<UITextInput>(entityPosYInput.Id()).text, v))
					{
						BeginEntityTransaction("Edit Position Y", String(FORMAT, "PosY_", selId));
						Registry::GetTransform(selId).position.y = v;
						EndEntityTransaction();
					}
				});
				by += 28.0f;

				const Color scaleLblCol = scaleOverridden ? ColOverrideAccent : ColTextMuted;
				UI::CreateText({ { InnerPad, by }, { innerHalfW, 14_px } }, "Scale X", 10_px, false, false, scaleLblCol, transSec.body).AddComponent<UIIgnoreHitTest>();
				UI::CreateText({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW - (scaleOverridden ? 22.0f : 0.0f), 14_px } }, "Scale Y", 10_px, false, false, scaleLblCol, transSec.body).AddComponent<UIIgnoreHitTest>();
				if (scaleOverridden)
				{
					Button revScale = UI::CreateButton({ { InnerPad + innerW - 20.0f, by - 2.0f }, { 20_px, 16_px } }, "R", { 0.18f, 0.32f, 0.48f, 1.0f }, transSec.body, true, true);
					revScale.interactable.onClickName = "EntEd_RevScale";
					UI::RegisterAction("EntEd_RevScale", [selId]() {
						PrefabManager::RevertFieldToPrefab(selId, "Transform2D", "scale");
						entityPaletteDirty = true;
					});
				}
				by += 15.0f;

				Entity scXIn = UI::CreateTextInput({ { InnerPad, by }, { innerHalfW, 24_px } }, transSec.body, true);
				Registry::GetComponent<UITextInput>(scXIn.Id()).type = UITextInput::InputType::Float;
				SetInputVal(scXIn, FmtFloat(selTrans.scale.x, 1), "W");
				Registry::GetComponent<UITextInput>(scXIn.Id()).onChangeName = "EntEd_ScaleX";
				UI::RegisterAction("EntEd_ScaleX", [selId, scXIn]() {
					F32 v = 0.0f;
					if (Registry::IsAlive(selId) && Registry::IsAlive(scXIn.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(scXIn.Id()).text, v))
					{
						BeginEntityTransaction("Edit Scale X", String(FORMAT, "ScaleX_", selId));
						Registry::GetTransform(selId).scale.x = v;
						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden("Transform2D", "scale");
						}
						EndEntityTransaction();
					}
				});

				Entity scYIn = UI::CreateTextInput({ { InnerPad + innerHalfW + 6.0f, by }, { innerHalfW, 24_px } }, transSec.body, true);
				Registry::GetComponent<UITextInput>(scYIn.Id()).type = UITextInput::InputType::Float;
				SetInputVal(scYIn, FmtFloat(selTrans.scale.y, 1), "H");
				Registry::GetComponent<UITextInput>(scYIn.Id()).onChangeName = "EntEd_ScaleY";
				UI::RegisterAction("EntEd_ScaleY", [selId, scYIn]() {
					F32 v = 0.0f;
					if (Registry::IsAlive(selId) && Registry::IsAlive(scYIn.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(scYIn.Id()).text, v))
					{
						BeginEntityTransaction("Edit Scale Y", String(FORMAT, "ScaleY_", selId));
						Registry::GetTransform(selId).scale.y = v;
						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden("Transform2D", "scale");
						}
						EndEntityTransaction();
					}
				});
				by += 28.0f;

				Entity rotLbl = UI::CreateText({ { InnerPad, by }, { 84_px, 24_px } }, "Rotation (deg)", 11_px, false, false, ColTextMuted, transSec.body);
				rotLbl.GetComponent<UIText>().verticalCenter = true;
				rotLbl.AddComponent<UIIgnoreHitTest>();

				Entity rotIn = UI::CreateTextInput({ { InnerPad + 88.0f, by }, { Math::Max(40.0f, innerW - 88.0f), 24_px } }, transSec.body, true);
				Registry::GetComponent<UITextInput>(rotIn.Id()).type = UITextInput::InputType::Float;
				SetInputVal(rotIn, FmtFloat((F32)(selTrans.rotation * RadToDeg), 1));
				Registry::GetComponent<UITextInput>(rotIn.Id()).onChangeName = "EntEd_Rot";
				UI::RegisterAction("EntEd_Rot", [selId, rotIn]() {
					F32 deg = 0.0f;
					if (Registry::IsAlive(selId) && Registry::IsAlive(rotIn.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(rotIn.Id()).text, deg))
					{
						Registry::GetTransform(selId).rotation = (F32)(deg * DegToRad);
					}
				});
				by += 30.0f;

				Registry::GetComponent<UIRect>(transSec.body.Id()).size.y = UIValue(by);
				y += 26.0f + by + 8.0f;
			}
			else
			{
				y += 26.0f + 8.0f;
			}
		}

		// ---- COMPONENTS (Collapsible Cards with Category Accent Headers) ----
		const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
		for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
		{
			const ComponentMeta& meta = allMetas[mi];
			if (!meta.editableInInspector || !meta.has || !meta.has(selId)) { continue; }

			const bool isAddedOverride = prefabInstPtr && prefabInstPtr->IsComponentAdded(meta.name);
			const bool isCollapsed = collapsedInspectorSections.Contains(meta.name);
			const Color accent = CategoryAccentColor(meta.category, isAddedOverride);
			String compTitle = isAddedOverride ? (meta.displayName + " (+)") : meta.displayName;
			String compNameCopy = meta.name;

			CollapsibleSectionEntities compSec = UI::CreateCollapsibleSection(
				{ { SidePad, y }, { usableW, 26_px } },
				compTitle,
				entityPaletteScroll.content,
				isCollapsed,
				false,
				accent,
				true
			);
			UICollapsibleSection& secComp = Registry::GetComponent<UICollapsibleSection>(compSec.root.Id());
			secComp.onToggleName = String(FORMAT, "EntEd_ToggleC_", mi);
			UI::RegisterAction(secComp.onToggleName, [compNameCopy]() {
				if (collapsedInspectorSections.Contains(compNameCopy)) { collapsedInspectorSections.Remove(compNameCopy); }
				else { collapsedInspectorSections.Insert(compNameCopy); }
				entityPaletteDirty = true;
			});

			String reqBlocker;
			const bool canRemove = ComponentReflection::CanRemove(selId, meta.typeHash, &reqBlocker);
			if (canRemove)
			{
				Button remCompBtn = UI::CreateButton({ { usableW - 24.0f, 3_px }, { 20_px, 20_px } }, "x", { 0.36f, 0.20f, 0.22f, 1.0f }, compSec.header, true, true);
				remCompBtn.interactable.onClickName = String(FORMAT, "EntEd_RemC_", mi);
				UI::RegisterAction(remCompBtn.interactable.onClickName, [selId, compNameCopy]() {
					if (!Registry::IsAlive(selId)) { return; }
					const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
					if (!m || !m->remove) { return; }
					String blocker;
					if (!ComponentReflection::CanRemove(selId, m->typeHash, &blocker))
					{
						SetStatusToast(String(FORMAT, "Cannot remove ", m->displayName, " (required by ", blocker, ")"), true);
						return;
					}
					BeginEntityTransaction(String(FORMAT, "Remove ", compNameCopy));
					m->remove(selId);
					if (Registry::HasComponent<PrefabInstance>(selId))
					{
						PrefabInstance& pi = Registry::GetComponent<PrefabInstance>(selId);
						if (pi.IsComponentAdded(compNameCopy)) { pi.ClearComponentAdded(compNameCopy); }
						else { pi.MarkComponentRemoved(compNameCopy); }
					}
					EndEntityTransaction();
					entityPaletteDirty = true;
					lightPaletteDirty = true;
				});
			}
			else
			{
				Button reqBtn = UI::CreateButton({ { usableW - 36.0f, 3_px }, { 32_px, 20_px } }, "Req", { 0.24f, 0.26f, 0.32f, 1.0f }, compSec.header, true, true);
				reqBtn.interactable.onClickName = String(FORMAT, "EntEd_ReqC_", mi);
				String dispNameCopy = meta.displayName;
				UI::RegisterAction(reqBtn.interactable.onClickName, [dispNameCopy, reqBlocker]() {
					SetStatusToast(String(FORMAT, "Cannot remove ", dispNameCopy, " (required by ", reqBlocker, ")"), true);
				});
			}

			if (!isCollapsed)
			{
				constexpr F32 InnerPad = 8.0f;
				F32 by = 6.0f;
				BuildReflectedComponentFields(
					compSec.body,
					meta,
					selId,
					nullptr,
					InnerPad,
					by,
					Math::Max(80.0f, usableW - InnerPad * 2.0f),
					String(FORMAT, "EntEd_F_", mi),
					[selId, compNameCopy](StringView fieldName, const String& newVal) {
						if (!Registry::IsAlive(selId)) { return; }
						const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
						if (!m || !m->getRaw) { return; }
						const FieldDesc* f = m->FindField(fieldName);
						void* ptr = m->getRaw(selId);
						if (!f || !ptr) { return; }
						BeginEntityTransaction(
							String(FORMAT, "Edit ", compNameCopy, ".", fieldName),
							String(FORMAT, "F_", selId, "_", compNameCopy, "_", fieldName)
						);
						ComponentReflection::TextToField(ptr, *f, newVal);

						if (f->type == FieldType::AssetTexture)
						{
							AssetId texId = *reinterpret_cast<const AssetId*>(static_cast<const U8*>(ptr) + f->offset);
							if (texId != InvalidAssetId) { Resources::Load<Texture>(texId); }
							entityPaletteDirty = true;
						}
						else if (f->type == FieldType::AssetAudio)
						{
							AssetId audId = *reinterpret_cast<const AssetId*>(static_cast<const U8*>(ptr) + f->offset);
							if (audId != InvalidAssetId) { Resources::Load<AudioClip>(audId); }
							entityPaletteDirty = true;
						}
						else if (f->type == FieldType::AssetPrefab || f->type == FieldType::AssetAnimation || f->type == FieldType::Enum)
						{
							if (f->type == FieldType::AssetAnimation)
							{
								AssetId animId = *reinterpret_cast<const AssetId*>(static_cast<const U8*>(ptr) + f->offset);
								if (animId != InvalidAssetId) { AnimationManager::Load(animId); }
								if (Registry::HasComponent<SpriteAnimator>(selId))
								{
									Registry::GetComponent<SpriteAnimator>(selId).ResetRuntime();
								}
							}
							entityPaletteDirty = true;
						}

						if (Registry::HasComponent<PrefabInstance>(selId))
						{
							Registry::GetComponent<PrefabInstance>(selId).MarkFieldOverridden(compNameCopy, fieldName);
						}
						EndEntityTransaction();
					},
					[selId, compNameCopy](StringView fieldName) {
						BeginEntityTransaction(String(FORMAT, "Revert ", compNameCopy, ".", fieldName));
						PrefabManager::RevertFieldToPrefab(selId, compNameCopy, fieldName);
						EndEntityTransaction();
						entityPaletteDirty = true;
					},
					prefabInstPtr
				);
				by += 4.0f;
				Registry::GetComponent<UIRect>(compSec.body.Id()).size.y = UIValue(by);
				y += 26.0f + by + 8.0f;
			}
			else
			{
				y += 26.0f + 8.0f;
			}
		}

		Button addCompBtn = UI::CreateButton(
			{ { SidePad, y }, { usableW, 26_px } },
			showAddComponentMenu ? "Hide Component List" : "+ Add Component",
			showAddComponentMenu ? ColButtonActive : ColButtonIdle,
			entityPaletteScroll.content, true, true
		);
		addCompBtn.interactable.onClickName = "EntEd_ToggleAddComp";
		UI::RegisterAction("EntEd_ToggleAddComp", []() {
			showAddComponentMenu = !showAddComponentMenu;
			entityPaletteDirty = true;
		});
		y += 30.0f;

		if (showAddComponentMenu)
		{
			for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
			{
				const ComponentMeta& meta = allMetas[mi];
				if (!meta.editableInInspector || !meta.has || meta.has(selId)) { continue; }

				String btnLbl(FORMAT, "+ ", meta.displayName, "  [", meta.category, "]");
				Button cb = UI::CreateButton({ { SidePad + 6.0f, y }, { usableW - 12.0f, 24_px } }, btnLbl, ColSurfaceAlt, entityPaletteScroll.content, true, true);
				SetBorder(cb.entity, 1.0f, ColBorderSubtle, 3.0f);
				cb.interactable.onClickName = String(FORMAT, "EntEd_AddC_", mi);
				String compNameCopy = meta.name;
				UI::RegisterAction(cb.interactable.onClickName, [selId, compNameCopy]() {
					if (!Registry::IsAlive(selId)) { return; }
					BeginEntityTransaction(String(FORMAT, "Add ", compNameCopy));
					const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
					Vector<String> autoAddedNames;
					if (m)
					{
						Vector<String> presentNames;
						const Vector<ComponentMeta>& metasRef = ComponentReflection::All();
						for (U32 k = 0; k < static_cast<U32>(metasRef.Size()); ++k)
						{
							if (metasRef[k].has && metasRef[k].has(selId)) { presentNames.Push(metasRef[k].name); }
						}
						Vector<const ComponentMeta*> missingReqs = ComponentReflection::GetMissingRequirements(presentNames, m->typeHash);
						for (U32 k = 0; k < static_cast<U32>(missingReqs.Size()); ++k)
						{
							autoAddedNames.Push(missingReqs[k]->name);
						}
						if (m->addDefault) { m->addDefault(selId); }
					}
					if (Registry::HasComponent<PrefabInstance>(selId))
					{
						PrefabInstance& pi = Registry::GetComponent<PrefabInstance>(selId);
						auto markAdded = [&pi, selId](const String& cName) {
							if (pi.IsComponentRemoved(cName))
							{
								pi.ClearComponentRemoved(cName);
								PrefabManager::SyncInstance(selId);
							}
							else
							{
								pi.MarkComponentAdded(cName);
							}
						};
						for (U32 k = 0; k < static_cast<U32>(autoAddedNames.Size()); ++k)
						{
							markAdded(autoAddedNames[k]);
						}
						markAdded(compNameCopy);
					}
					EndEntityTransaction();
					showAddComponentMenu = false;
					entityPaletteDirty = true;
					lightPaletteDirty = true;
				});
				y += 27.0f;
			}
			y += 4.0f;
		}

		y += 6.0f;
	}

	UI::CreateContainer({ { SidePad, y }, { usableW, 12_px } }, entityPaletteScroll.content).AddComponent<UIIgnoreHitTest>();
	MarkNoSerSubtree(entityPaletteScroll.content);

	if (savedEntityPaletteScrollY != 0.0f && entityPaletteScroll.viewport.Valid() && Registry::IsAlive(entityPaletteScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(entityPaletteScroll.viewport.Id()))
	{
		Registry::GetComponent<UIScrollArea>(entityPaletteScroll.viewport.Id()).scrollOffset.y = savedEntityPaletteScrollY;
	}
}

void Editor::RebuildHierarchyWindow()
{
	hierarchyWindowDirty = false;
	hierarchyRowEntities.Clear();
	hierarchyDropIndicator = {};

	if (!hierarchyWindowScroll.content.Valid() || !Registry::IsAlive(hierarchyWindowScroll.content.Id())) { return; }

	if (hierarchyWindowScroll.viewport.Valid() && Registry::IsAlive(hierarchyWindowScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(hierarchyWindowScroll.viewport.Id()))
	{
		savedHierarchyScrollY = Registry::GetComponent<UIScrollArea>(hierarchyWindowScroll.viewport.Id()).scrollOffset.y;
	}

	UI::DestroyChildren(hierarchyWindowScroll.content);

	const Vector<U32> sceneEnts = GetWorldSceneEntities();
	constexpr F32 SidePad = 8.0f;
	const F32 winW = (lastLeftSidebarWidth > 60.0f) ? lastLeftSidebarWidth : 224.0f;
	const F32 usableW = Math::Max(110.0f, winW - SidePad * 2.0f - 14.0f);
	F32 y = 4.0f;

	String listHdr(FORMAT, "ENTITIES (", sceneEnts.Size(), ")");
	Entity listHdrTxt = UI::CreateText({ { SidePad, y }, { Math::Max(60.0f, usableW - 28.0f), 24_px } }, listHdr, 11_px, false, true, ColTextMuted, hierarchyWindowScroll.content);
	listHdrTxt.GetComponent<UIText>().verticalCenter = true;
	listHdrTxt.AddComponent<UIIgnoreHitTest>();

	Button addEmptyBtn = UI::CreateButton({ { SidePad + usableW - 24.0f, y }, { 24_px, 24_px } }, "+", ColPlayActive, hierarchyWindowScroll.content, true, true);
	addEmptyBtn.interactable.onClickName = "Hier_AddEmpty";
	UI::RegisterAction("Hier_AddEmpty", []() {
		Vector2 spawnPos{ 128.0f, 128.0f };
		if (cameraEntity.Valid() && Registry::IsAlive(cameraEntity.Id()))
		{
			const Transform2D& camT = Registry::GetTransform(cameraEntity.Id());
			F32 zoom = Math::Max(0.1f, camT.scale.x);
			spawnPos = camT.position + Vector2((F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight) * (0.5f / zoom);
		}
		BeginEntityTransaction("Create Entity");
		Entity created = Registry::CreateEntity(spawnPos, { 1.0f, 1.0f }, 0.0f);
		created.AddComponent<EntityName>().name = "NewEntity";
		Registry::ReorderEntity(created.Id(), U32_MAX, -1, false);
		selectedEntityId = created.Id();
		EndEntityTransaction();
		activeTool = EditorTool::Entity;
		SyncRightPaletteMode();
		RefreshButtonHighlights();
		UI::SetActiveTab(entityTabBar.root, 0, false);
		entityPaletteDirty = true;
		hierarchyWindowDirty = true;
	});
	y += 28.0f;

	if (sceneEnts.Empty())
	{
		Entity emptyTxt = UI::CreateText({ { SidePad, y }, { usableW, 34_px } }, "No entities in this level yet.", 11_px, true, false, ColTextMuted, hierarchyWindowScroll.content);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		y += 38.0f;
	}
	else
	{
		Vector<std::pair<U32, U32>> orderedEnts = BuildHierarchicalEntityList(sceneEnts);
		Vector<U32> orderedIds;
		orderedIds.Reserve(orderedEnts.Size());
		for (U32 i = 0; i < static_cast<U32>(orderedEnts.Size()); ++i)
		{
			orderedIds.Push(orderedEnts[i].first);
		}
		for (U32 i = 0; i < static_cast<U32>(orderedEnts.Size()); ++i)
		{
			const U32 id = orderedEnts[i].first;
			const U32 depth = orderedEnts[i].second;
			const F32 indent = Math::Min(static_cast<F32>(depth) * 12.0f, 60.0f);
			const bool isSel = IsEntitySelected(id);
			const bool isPf = Registry::HasComponent<PrefabInstance>(id);

			Button row = UI::CreateButton(
				{ { SidePad + indent, y }, { Math::Max(60.0f, usableW - indent), 26_px } },
				"", isSel ? ColButtonActive : ColSurfaceAlt, hierarchyWindowScroll.content, true, true
			);
			SetBorder(row.entity, isSel ? 1.5f : 1.0f, isSel ? ColSelectionGold : ColBorderSubtle, 3.0f);
			hierarchyRowEntities.Push({ id, row.entity });

			String prefix = (depth > 0u) ? String("|- ") : String();
			String rowName = prefix + (isPf ? "[P] " : "") + GetEntityDisplayName(id);
			Entity txt = UI::CreateText({ { 6_px, 0_px }, { Math::Max(40.0f, usableW - 12.0f - indent), 26_px } }, rowName, 11_px, false, true, isPf && !isSel ? ColOverrideAccent : ColTextPrimary, row.entity);
			txt.GetComponent<UIText>().verticalCenter = true;
			txt.AddComponent<UIIgnoreHitTest>();

			row.interactable.onClickName = String(FORMAT, "EntEd_SelE_", i);
			UI::RegisterAction(row.interactable.onClickName, [id, orderedIds]() {
				const bool ctrl = Input::ButtonDown(ButtonCode::Ctrl) || Input::ButtonDown(ButtonCode::LCtrl) || Input::ButtonDown(ButtonCode::RCtrl);
				const bool shift = IsShiftHeld();
				if (ctrl)
				{
					ToggleEntitySelection(id);
				}
				else if (shift && selectedEntityId != U32_MAX)
				{
					const U64 a = orderedIds.Find(selectedEntityId);
					const U64 b = orderedIds.Find(id);
					if (a != U64_MAX && b != U64_MAX)
					{
						const U64 lo = Math::Min(a, b);
						const U64 hi = Math::Max(a, b);
						for (U64 k = lo; k <= hi; ++k)
						{
							AddEntityToSelection(orderedIds[k]);
						}
					}
					else
					{
						AddEntityToSelection(id);
					}
				}
				else
				{
					SelectSingleEntity(id);
				}
				showAddComponentMenu = false;
				if (activeTool != EditorTool::Entity)
				{
					activeTool = EditorTool::Entity;
					SyncRightPaletteMode();
					RefreshButtonHighlights();
				}
				UI::SetActiveTab(entityTabBar.root, 0, false);
				entityPaletteDirty = true;
				hierarchyWindowDirty = true;
			});

			y += 30.0f;
		}
	}

	hierarchyDropIndicator = UI::CreatePanel({ { SidePad, 0_px }, { usableW, 2_px } }, { 0.32f, 0.72f, 1.0f, 1.0f }, hierarchyWindowScroll.content);
	hierarchyDropIndicator.AddComponent<UIIgnoreHitTest>();
	hierarchyDropIndicator.AddComponent<UIHidden>();
	Registry::GetComponent<UIRect>(hierarchyDropIndicator.Id()).zIndex = 500;

	UI::CreateContainer({ { SidePad, y }, { usableW, 12_px } }, hierarchyWindowScroll.content).AddComponent<UIIgnoreHitTest>();
	MarkNoSerSubtree(hierarchyWindowScroll.content);

	if (savedHierarchyScrollY != 0.0f && hierarchyWindowScroll.viewport.Valid() && Registry::IsAlive(hierarchyWindowScroll.viewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(hierarchyWindowScroll.viewport.Id()))
	{
		Registry::GetComponent<UIScrollArea>(hierarchyWindowScroll.viewport.Id()).scrollOffset.y = savedHierarchyScrollY;
	}
}

void Editor::OpenPrefabEditor(bool createNew, AssetId prefabId)
{
	if (!ProjectManager::HasActiveProject()) { return; }

	SetHidden(saveMenuBackdrop, true);
	SetHidden(loadMenuBackdrop, true);
	SetHidden(projectSettingsBackdrop, true);
	SetHidden(exportMenuBackdrop, true);
	SetHidden(tilesetEditorBackdrop, true);
	SetHidden(importMenuBackdrop, true);
	SetHidden(animatorEditorBackdrop, true);

	AssetId targetId = (prefabId != InvalidAssetId) ? prefabId : activePrefabId;

	if (!createNew && targetId != InvalidAssetId)
	{
		if (std::shared_ptr<Prefab> existing = PrefabManager::Load(targetId))
		{
			editingPrefab = *existing;
			editingPrefabOriginalId = existing->id;
		}
		else
		{
			createNew = true;
		}
	}

	if (createNew)
	{
		editingPrefab = Prefab{};
		editingPrefab.name = "NewPrefab";
		editingPrefab.defaultScale = { 1.0f, 1.0f };
		editingPrefab.defaultRotation = 0.0f;
		editingPrefabOriginalId = InvalidAssetId;

		if (const ComponentMeta* spriteMeta = ComponentReflection::FindByName("SpriteComponent"))
		{
			editingPrefab.AddOrGetComponent(*spriteMeta);
		}
	}

	savedPrefabListScrollY = 0.0f;
	savedPrefabPropScrollY = 0.0f;
	prefabListScrollViewport = {};
	prefabPropScrollViewport = {};

	SetHidden(prefabEditorBackdrop, false);
	prefabEditorDirty = true;
}

void Editor::BuildPrefabEditorModal()
{
	prefabEditorDirty = false;

	if (prefabListScrollViewport.Valid() && Registry::IsAlive(prefabListScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(prefabListScrollViewport.Id()))
	{
		savedPrefabListScrollY = Registry::GetComponent<UIScrollArea>(prefabListScrollViewport.Id()).scrollOffset.y;
	}
	if (prefabPropScrollViewport.Valid() && Registry::IsAlive(prefabPropScrollViewport.Id()) &&
		Registry::HasComponent<UIScrollArea>(prefabPropScrollViewport.Id()))
	{
		savedPrefabPropScrollY = Registry::GetComponent<UIScrollArea>(prefabPropScrollViewport.Id()).scrollOffset.y;
	}
	prefabListScrollViewport = {};
	prefabPropScrollViewport = {};

	UI::DestroyChildren(prefabEditorBackdrop);
	if (!ProjectManager::HasActiveProject()) { return; }

	Vector2 vp = UI::WindowSize();
	F32 cardW = Math::Clamp(vp.x - 32.0f, 640.0f, 880.0f);
	F32 cardH = Math::Clamp(vp.y - 36.0f, 460.0f, 640.0f);
	F32 pad = 16.0f;

	prefabEditorCard = UI::CreatePanel(
		{ { (vp.x - cardW) * 0.5f, (vp.y - cardH) * 0.5f }, { cardW, cardH } },
		ColSurfaceAlt, prefabEditorBackdrop
	);
	SetBorder(prefabEditorCard, 1.0f, ColBorderSubtle, 8.0f);

	String modalTitle = (editingPrefabOriginalId != InvalidAssetId)
		? ("Prefab Editor  -  " + editingPrefab.name)
		: String("Prefab Editor  -  New Prefab");
	Entity title = UI::CreateText({ { pad, 12_px }, { cardW - pad * 2.0f, 26_px } }, modalTitle, 20_px, false, true, ColTextPrimary, prefabEditorCard);
	title.AddComponent<UIIgnoreHitTest>();

	const F32 bodyTop = 46.0f;
	const F32 footerH = 48.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.42f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity leftBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, ColSurface, prefabEditorCard);
	SetBorder(leftBox, 1.0f, ColBorderSubtle, 5.0f);

	ScrollAreaEntities leftScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, leftBox, true);
	prefabListScrollViewport = leftScroll.viewport;
	if (savedPrefabListScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(leftScroll.viewport.Id()).scrollOffset.y = savedPrefabListScrollY;
	}

	const F32 lPad = 10.0f;
	const F32 lW = Math::Max(140.0f, leftW - lPad * 2.0f - 10.0f);
	F32 ly = 8.0f;

	UI::CreateText({ { lPad, ly }, { lW, 15_px } }, "Prefab Name", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 17.0f;

	Entity nameIn = UI::CreateTextInput({ { lPad, ly }, { lW, 30_px } }, leftScroll.content, true);
	SetInputVal(nameIn, editingPrefab.name, "Prefab name...");
	Registry::GetComponent<UITextInput>(nameIn.Id()).onChangeName = "PfEd_Name";
	UI::RegisterAction("PfEd_Name", [nameIn]() {
		if (Registry::IsAlive(nameIn.Id()))
		{
			editingPrefab.name = Registry::GetComponent<UITextInput>(nameIn.Id()).text;
		}
	});
	ly += 38.0f;

	const F32 previewBoxH = 92.0f;
	Entity previewBox = UI::CreatePanel({ { lPad, ly }, { lW, previewBoxH } }, { 0.08f, 0.08f, 0.10f, 1.0f }, leftScroll.content);
	SetBorder(previewBox, 1.0f, ColBorderSubtle, 5.0f);

	F32 aspect = (editingPrefab.defaultScale.y > 0.01f) ? (editingPrefab.defaultScale.x / editingPrefab.defaultScale.y) : 1.0f;
	aspect = Math::Clamp(aspect, 0.25f, 4.0f);
	F32 drawH = 64.0f;
	F32 drawW = drawH * aspect;
	if (drawW > lW - 24.0f) { drawW = lW - 24.0f; drawH = drawW / aspect; }

	Entity previewQuad = UI::CreatePanel(
		{ { (lW - drawW) * 0.5f, (previewBoxH - drawH) * 0.5f }, { drawW, drawH } },
		{ 0.30f, 0.32f, 0.38f, 1.0f },
		previewBox
	);
	SetBorder(previewQuad, 1.0f, ColPrefabBlue, 2.0f);
	if (const PrefabComponentData* sp = editingPrefab.FindComponent("SpriteComponent"))
	{
		Color tint{ 1.0f, 1.0f, 1.0f, 1.0f };
		if (const String* cStr = sp->fields.Get("color"))
		{
			SpriteComponent tmp{};
			if (const ComponentMeta* sm = ComponentReflection::FindByName("SpriteComponent"))
			{
				if (const FieldDesc* cf = sm->FindField("color"))
				{
					ComponentReflection::TextToField(&tmp, *cf, *cStr);
					tint = { tmp.color.x, tmp.color.y, tmp.color.z, tmp.color.w };
				}
			}
		}
		Registry::GetComponent<UIPanel>(previewQuad.Id()).color = tint;
		if (const String* tStr = sp->fields.Get("textureId"); tStr && !tStr->Empty())
		{
			AssetId texId = HashAssetKey(tStr->View());
			if (AssetRegistry::Exists(texId))
			{
				Resources::Load<Texture>(texId);
				Registry::GetComponent<UIPanel>(previewQuad.Id()).SetTexture(texId);
			}
		}
	}
	previewQuad.AddComponent<UIIgnoreHitTest>();
	ly += previewBoxH + 10.0f;

	UI::CreateText({ { lPad, ly }, { lW, 15_px } }, "DEFAULT TRANSFORM", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 18.0f;

	F32 lHalf = (lW - 6.0f) * 0.5f;
	UI::CreateText({ { lPad, ly }, { lHalf, 14_px } }, "Scale X", 10_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	UI::CreateText({ { lPad + lHalf + 6.0f, ly }, { lHalf, 14_px } }, "Scale Y", 10_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 15.0f;

	Entity pfScX = UI::CreateTextInput({ { lPad, ly }, { lHalf, 26_px } }, leftScroll.content, true);
	Registry::GetComponent<UITextInput>(pfScX.Id()).type = UITextInput::InputType::Float;
	SetInputVal(pfScX, FmtFloat(editingPrefab.defaultScale.x, 1));
	Registry::GetComponent<UITextInput>(pfScX.Id()).onChangeName = "PfEd_ScaleX";
	UI::RegisterAction("PfEd_ScaleX", [pfScX]() {
		F32 v = 0.0f;
		if (Registry::IsAlive(pfScX.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(pfScX.Id()).text, v))
		{
			editingPrefab.defaultScale.x = v;
		}
	});

	Entity pfScY = UI::CreateTextInput({ { lPad + lHalf + 6.0f, ly }, { lHalf, 26_px } }, leftScroll.content, true);
	Registry::GetComponent<UITextInput>(pfScY.Id()).type = UITextInput::InputType::Float;
	SetInputVal(pfScY, FmtFloat(editingPrefab.defaultScale.y, 1));
	Registry::GetComponent<UITextInput>(pfScY.Id()).onChangeName = "PfEd_ScaleY";
	UI::RegisterAction("PfEd_ScaleY", [pfScY]() {
		F32 v = 0.0f;
		if (Registry::IsAlive(pfScY.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(pfScY.Id()).text, v))
		{
			editingPrefab.defaultScale.y = v;
		}
	});
	ly += 32.0f;

	Entity rotLbl = UI::CreateText({ { lPad, ly }, { 88_px, 24_px } }, "Rotation (deg)", 11_px, false, false, ColTextMuted, leftScroll.content);
	rotLbl.GetComponent<UIText>().verticalCenter = true;
	rotLbl.AddComponent<UIIgnoreHitTest>();

	Entity pfRot = UI::CreateTextInput({ { lPad + 92.0f, ly }, { Math::Max(40.0f, lW - 92.0f), 24_px } }, leftScroll.content, true);
	Registry::GetComponent<UITextInput>(pfRot.Id()).type = UITextInput::InputType::Float;
	SetInputVal(pfRot, FmtFloat((F32)(editingPrefab.defaultRotation * RadToDeg), 1));
	Registry::GetComponent<UITextInput>(pfRot.Id()).onChangeName = "PfEd_Rot";
	UI::RegisterAction("PfEd_Rot", [pfRot]() {
		F32 deg = 0.0f;
		if (Registry::IsAlive(pfRot.Id()) && TryParseFloat(Registry::GetComponent<UITextInput>(pfRot.Id()).text, deg))
		{
			editingPrefab.defaultRotation = (F32)(deg * DegToRad);
		}
	});
	ly += 32.0f;

	UI::CreatePanel({ { lPad, ly }, { lW, 1_px } }, ColBorderSubtle, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 8.0f;
	UI::CreateText({ { lPad, ly }, { lW, 15_px } }, "ADD COMPONENT", 11_px, false, false, ColTextMuted, leftScroll.content).AddComponent<UIIgnoreHitTest>();
	ly += 18.0f;

	const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
	for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
	{
		const ComponentMeta& meta = allMetas[mi];
		if (!meta.editableInInspector) { continue; }
		const bool alreadyAdded = editingPrefab.HasComponent(meta.name);
		if (alreadyAdded) { continue; }

		String btnLbl(FORMAT, "+ ", meta.displayName, "  [", meta.category, "]");
		Button addBtn = UI::CreateButton({ { lPad, ly }, { lW, 24_px } }, btnLbl, ColSurfaceAlt, leftScroll.content, true, true);
		SetBorder(addBtn.entity, 1.0f, ColBorderSubtle, 3.0f);
		addBtn.interactable.onClickName = String(FORMAT, "PfEd_AddC_", mi);
		String compNameCopy = meta.name;
		UI::RegisterAction(addBtn.interactable.onClickName, [compNameCopy]() {
			if (const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy))
			{
				Vector<String> presentNames;
				for (U32 k = 0; k < static_cast<U32>(editingPrefab.components.Size()); ++k)
				{
					presentNames.Push(editingPrefab.components[k].componentName);
				}
				Vector<const ComponentMeta*> missingReqs = ComponentReflection::GetMissingRequirements(presentNames, m->typeHash);
				for (U32 k = 0; k < static_cast<U32>(missingReqs.Size()); ++k)
				{
					editingPrefab.AddOrGetComponent(*missingReqs[k]);
				}
				editingPrefab.AddOrGetComponent(*m);
				prefabEditorDirty = true;
			}
		});
		ly += 28.0f;
	}
	UI::CreateContainer({ { lPad, ly }, { lW, 8_px } }, leftScroll.content).AddComponent<UIIgnoreHitTest>();

	Entity rightBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, ColSurface, prefabEditorCard);
	SetBorder(rightBox, 1.0f, ColBorderSubtle, 5.0f);

	ScrollAreaEntities rightScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightBox, true);
	prefabPropScrollViewport = rightScroll.viewport;
	if (savedPrefabPropScrollY != 0.0f)
	{
		Registry::GetComponent<UIScrollArea>(rightScroll.viewport.Id()).scrollOffset.y = savedPrefabPropScrollY;
	}

	const F32 rPad = 12.0f;
	const F32 rW = Math::Max(160.0f, rightW - rPad * 2.0f - 10.0f);
	F32 ry = 8.0f;

	String compCountHdr(FORMAT, "COMPONENTS (", editingPrefab.components.Size(), ")");
	UI::CreateText({ { rPad, ry }, { rW, 18_px } }, compCountHdr, 12_px, false, false, ColTextMuted, rightScroll.content).AddComponent<UIIgnoreHitTest>();
	ry += 22.0f;

	if (editingPrefab.components.Empty())
	{
		Entity emptyTxt = UI::CreateText(
			{ { rPad, ry }, { rW, 40_px } },
			"No components yet. Add components from the left panel.",
			12_px, true, false, ColTextMuted, rightScroll.content
		);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		ry += 44.0f;
	}
	else
	{
		Vector<String> presentPrefabComps;
		presentPrefabComps.Reserve(editingPrefab.components.Size());
		for (U32 ci = 0; ci < static_cast<U32>(editingPrefab.components.Size()); ++ci)
		{
			presentPrefabComps.Push(editingPrefab.components[ci].componentName);
		}

		for (U32 ci = 0; ci < static_cast<U32>(editingPrefab.components.Size()); ++ci)
		{
			PrefabComponentData& compData = editingPrefab.components[ci];
			const ComponentMeta* meta = ComponentReflection::FindByName(compData.componentName);
			String compNameCopy = compData.componentName;
			const bool isCollapsed = collapsedPrefabSections.Contains(compNameCopy);
			String dispName = meta ? meta->displayName : compData.componentName;
			Color accent = CategoryAccentColor(meta ? meta->category.View() : StringView("Other"));

			CollapsibleSectionEntities compSec = UI::CreateCollapsibleSection(
				{ { rPad, ry }, { rW, 26_px } },
				dispName,
				rightScroll.content,
				isCollapsed,
				false,
				accent,
				true
			);
			UICollapsibleSection& secComp = Registry::GetComponent<UICollapsibleSection>(compSec.root.Id());
			secComp.onToggleName = String(FORMAT, "PfEd_ToggleC_", ci);
			UI::RegisterAction(secComp.onToggleName, [compNameCopy]() {
				if (collapsedPrefabSections.Contains(compNameCopy)) { collapsedPrefabSections.Remove(compNameCopy); }
				else { collapsedPrefabSections.Insert(compNameCopy); }
				prefabEditorDirty = true;
			});

			String reqBlocker;
			const bool canRemove = ComponentReflection::CanRemoveFromList(presentPrefabComps, compNameCopy, &reqBlocker);
			if (canRemove)
			{
				Button remBtn = UI::CreateButton({ { rW - 58.0f, 3_px }, { 54_px, 20_px } }, "Remove", { 0.36f, 0.20f, 0.22f, 1.0f }, compSec.header, true, true);
				remBtn.interactable.onClickName = String(FORMAT, "PfEd_RemC_", ci);
				UI::RegisterAction(remBtn.interactable.onClickName, [compNameCopy, dispName]() {
					Vector<String> curNames;
					for (U32 k = 0; k < static_cast<U32>(editingPrefab.components.Size()); ++k)
					{
						curNames.Push(editingPrefab.components[k].componentName);
					}
					String blocker;
					if (!ComponentReflection::CanRemoveFromList(curNames, compNameCopy, &blocker))
					{
						SetStatusToast(String(FORMAT, "Cannot remove ", dispName, " (required by ", blocker, ")"), true);
						return;
					}
					editingPrefab.RemoveComponent(compNameCopy);
					prefabEditorDirty = true;
				});
			}
			else
			{
				Button reqBtn = UI::CreateButton({ { rW - 58.0f, 3_px }, { 54_px, 20_px } }, "Req", { 0.24f, 0.26f, 0.32f, 1.0f }, compSec.header, true, true);
				reqBtn.interactable.onClickName = String(FORMAT, "PfEd_ReqC_", ci);
				UI::RegisterAction(reqBtn.interactable.onClickName, [dispName, reqBlocker]() {
					SetStatusToast(String(FORMAT, "Cannot remove ", dispName, " (required by ", reqBlocker, ")"), true);
				});
			}

			if (!isCollapsed)
			{
				constexpr F32 InnerPad = 8.0f;
				F32 by = 6.0f;
				if (meta)
				{
					BuildReflectedComponentFields(
						compSec.body,
						*meta,
						U32_MAX,
						&compData,
						InnerPad,
						by,
						Math::Max(80.0f, rW - InnerPad * 2.0f),
						String(FORMAT, "PfEd_F_", ci),
						[compNameCopy](StringView fieldName, const String& newVal) {
							if (PrefabComponentData* c = editingPrefab.FindComponent(compNameCopy))
							{
								c->fields[String(fieldName)] = newVal;
								const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
								const FieldDesc* f = m ? m->FindField(fieldName) : nullptr;
								if (f && (f->type == FieldType::AssetTexture || f->type == FieldType::AssetAudio || f->type == FieldType::AssetPrefab || f->type == FieldType::AssetAnimation || f->type == FieldType::Enum))
								{
									prefabEditorDirty = true;
								}
							}
						},
						{},
						nullptr
					);
				}
				else
				{
					Entity unrefTxt = UI::CreateText({ { InnerPad, by }, { Math::Max(80.0f, rW - InnerPad * 2.0f), 18_px } }, "(Unregistered component - preserved on save)", 11_px, false, false, ColTextMuted, compSec.body);
					unrefTxt.AddComponent<UIIgnoreHitTest>();
					by += 22.0f;
				}
				by += 4.0f;
				Registry::GetComponent<UIRect>(compSec.body.Id()).size.y = UIValue(by);
				ry += 26.0f + by + 8.0f;
			}
			else
			{
				ry += 26.0f + 8.0f;
			}
		}
	}

	UI::CreateContainer({ { rPad, ry }, { rW, 12_px } }, rightScroll.content).AddComponent<UIIgnoreHitTest>();

	F32 footY = cardH - footerH + 6.0f;
	F32 footBtnW = 134.0f;

	if (editingPrefabOriginalId != InvalidAssetId)
	{
		Button delPfBtn = UI::CreateButton({ { pad, footY }, { 120_px, 34_px } }, "Delete Prefab", ColStopActive, prefabEditorCard, true, true);
		delPfBtn.interactable.onClickName = "PfEd_Delete";
		UI::RegisterAction("PfEd_Delete", []() {
			AssetId oldId = editingPrefabOriginalId;
			if (oldId != InvalidAssetId)
			{
				PrefabManager::DeletePrefab(oldId);
				if (activePrefabId == oldId) { activePrefabId = InvalidAssetId; }
				SetStatusToast("Deleted prefab and unpacked live instances.");
			}
			UI::ClearFocus();
			SetHidden(prefabEditorBackdrop, true);
			entityPaletteDirty = true;
		});
	}

	Button savePfBtn = UI::CreateButton({ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 34_px } }, "Save Prefab", ColPlayActive, prefabEditorCard, true, true);
	savePfBtn.interactable.onClickName = "PfEd_Save";
	UI::RegisterAction("PfEd_Save", []() {
		if (!IsValidPrefabFileName(editingPrefab.name))
		{
			SetStatusToast("Enter a valid prefab name.", true);
			return;
		}

		String virtualPath = "assets://prefabs/" + editingPrefab.name + ".nhprefab";
		if (PrefabManager::Save(editingPrefab, virtualPath))
		{
			AssetId savedId = AssetRegistry::GetIdFromPath(virtualPath);
			if (editingPrefabOriginalId != InvalidAssetId && editingPrefabOriginalId != savedId)
			{
				ComponentView<PrefabInstance> instView = Registry::View<PrefabInstance>();
				for (U32 i = 0; i < instView.Size(); ++i)
				{
					U32 id = instView.GetEntity(i);
					auto [pi] = instView.Get(id);
					if (pi.prefabId == editingPrefabOriginalId)
					{
						pi.prefabId = savedId;
					}
				}
				PrefabManager::DeletePrefab(editingPrefabOriginalId);
				PrefabManager::SyncAllInstances(savedId);
			}

			activePrefabId = savedId;
			SetStatusToast("Saved prefab '" + editingPrefab.name + "' and synced instances.");
			UI::ClearFocus();
			SetHidden(prefabEditorBackdrop, true);
			entityPaletteDirty = true;
			lightPaletteDirty = true;
		}
		else
		{
			SetStatusToast("Failed to save prefab file.", true);
		}
	});

	Button closePfBtn = UI::CreateButton({ { cardW - pad - footBtnW, footY }, { footBtnW, 34_px } }, "Close", ColButtonIdle, prefabEditorCard, true, true);
	closePfBtn.interactable.onClickName = "PfEd_Close";
	UI::RegisterAction("PfEd_Close", []() {
		UI::ClearFocus();
		SetHidden(prefabEditorBackdrop, true);
	});

	MarkNoSerSubtree(prefabEditorBackdrop);
	if (!Registry::HasComponent<UIHidden>(prefabEditorBackdrop.Id()))
	{
		UI::BringWindowToFront(prefabEditorBackdrop.Id());
	}
}

