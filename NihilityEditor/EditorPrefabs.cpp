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

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>

static Hashset<String> collapsedPrefabSections{};
static Prefab editingPrefab{};
static AssetId editingPrefabOriginalId = InvalidAssetId;
static Entity prefabListScrollViewport{};
static Entity prefabPropScrollViewport{};
static F32 savedPrefabListScrollY = 0.0f;
static F32 savedPrefabPropScrollY = 0.0f;



Color Editor::CategoryAccentColor(StringView category, bool isAddedOverride)
{
	if (isAddedOverride) { return EditorTheme::AccentBlue; }
	switch (Hash(category))
	{
	case "Rendering"_Hash: return { 0.30f, 0.58f, 0.90f, 1.0f };
	case "Physics"_Hash:   return { 0.28f, 0.72f, 0.44f, 1.0f };
	case "Audio"_Hash:     return { 0.66f, 0.42f, 0.88f, 1.0f };
	case "Effects"_Hash:   return { 0.92f, 0.48f, 0.24f, 1.0f };
	case "UI"_Hash:        return { 0.24f, 0.78f, 0.86f, 1.0f };
	default:               return { 0.86f, 0.64f, 0.26f, 1.0f };
	}
}

String Editor::GetEntityDisplayName(U32 entityId)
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
	if (Registry::HasComponent<UILayoutComponent>(entityId))
	{
		return String(FORMAT, "UI Layout #", entityId);
	}
	return String(FORMAT, "Entity #", entityId);
}

Vector2 Editor::GetEntityVisualHalfExtents(U32 entityId)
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

void Editor::BuildReflectedComponentFields(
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
			UI::CreateLabel({ { x, y }, { width, 16_px } }, "(No editable properties)", 11.0f, EditorTheme::TextMuted, parentContent, false, false, true);
			y += 18.0f;
		}
		return;
	}

	if (meta.fields.Empty())
	{
		UI::CreateLabel({ { x, y }, { width, 16_px } }, "(Tag / Physics component)", 11.0f, EditorTheme::TextMuted, parentContent, false, false, true);
		y += 18.0f;
	}

	UIPropertyLayout pl{};
	pl.parent = parentContent;
	pl.x = x;
	pl.y = y;
	pl.width = width;
	pl.stacked = true;
	pl.noSerialization = true;

	String activeGroup;
	for (U32 fi = 0; fi < static_cast<U32>(meta.fields.Size()); ++fi)
	{
		const FieldDesc& field = meta.fields[fi];
		if (!field.group.Empty() && field.group != activeGroup)
		{
			if (fi > 0) { pl.Space(4.0f); }
			activeGroup = field.group;
			UI::CreateDivider({ { x, pl.y }, { width, 1_px } }, { 0.24f, 0.28f, 0.36f, 0.9f }, parentContent, true);
			pl.Space(5.0f);
			UI::CreateLabel({ { x, pl.y }, { width, 15_px } }, field.group, 10.0f, { 0.62f, 0.76f, 0.94f, 1.0f }, parentContent, false, false, true);
			pl.Space(17.0f);
		}
		const U8* fieldPtr = static_cast<const U8*>(livePtr) + field.offset;
		const bool isOverridden = prefabInst && prefabInst->IsFieldOverridden(meta.name, field.name);
		const String fKey(FORMAT, actionPrefix, "_", fi);
		const String fieldNameStr = field.name;

		auto AddRevertMiniBtn = [&](F32 rowY) -> F32
		{
			if (!isOverridden || !(*onRevertField)) { return 0.0f; }
			UI::CreateButton({ { x + width - 20.0f, rowY }, { 20_px, 18_px } }, "R", [onRevertField, fieldNameStr]() {
				(*onRevertField)(fieldNameStr);
			}, { 0.18f, 0.32f, 0.48f, 1.0f }, parentContent, true, true);
			return 24.0f;
		};

		UIFieldOpts opts{};
		opts.labelColor = isOverridden ? EditorTheme::AccentBlue : EditorTheme::TextMuted;
		opts.highlightBorder = isOverridden;
		opts.highlightColor = EditorTheme::AccentBlue;

		switch (field.type)
		{
		case FieldType::Bool:
		{
			const bool curVal = *reinterpret_cast<const bool*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			UI::BoolField(pl, field.displayName, curVal, fKey + "_Bool",
				[onFieldChanged, fieldNameStr](bool checked) {
					(*onFieldChanged)(fieldNameStr, checked ? "true" : "false");
				}, opts);
		} break;

		case FieldType::I32:
		case FieldType::U32:
		{
			const I32 curVal = (field.type == FieldType::I32)
				? *reinterpret_cast<const I32*>(fieldPtr)
				: static_cast<I32>(*reinterpret_cast<const U32*>(fieldPtr));
			opts.rightReserve = AddRevertMiniBtn(pl.y + 2.0f);
			UI::IntField(pl, field.displayName, curVal, fKey + "_Int",
				[onFieldChanged, fieldNameStr](I32 v) {
					(*onFieldChanged)(fieldNameStr, String(FORMAT, v));
				}, opts);
		} break;

		case FieldType::F32:
		{
			const F32 curVal = *reinterpret_cast<const F32*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			opts.hasRange = field.HasRange();
			opts.minVal = field.minVal;
			opts.maxVal = field.maxVal;
			opts.useSlider = field.HasRange();
			opts.decimals = 2;
			UI::FloatField(pl, field.displayName, curVal, fKey + "_F32",
				[onFieldChanged, fieldNameStr](F32 v) {
					(*onFieldChanged)(fieldNameStr, UI::FormatFloat(v, 2));
				}, opts);
		} break;

		case FieldType::Vec2:
		{
			const Vector2 curVal = *reinterpret_cast<const Vector2*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			opts.decimals = 1;
			UI::Vec2Field(pl, field.displayName, curVal, fKey,
				[onFieldChanged, fieldNameStr](const Vector2& v) {
					(*onFieldChanged)(fieldNameStr, String(FORMAT, UI::FormatFloat(v.x, 2), ", ", UI::FormatFloat(v.y, 2)));
				}, opts);
		} break;

		case FieldType::Vec3:
		{
			const Vector3 curVal = *reinterpret_cast<const Vector3*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			opts.decimals = 2;
			UI::Vec3Field(pl, field.displayName, curVal, fKey,
				[onFieldChanged, fieldNameStr](const Vector3& v) {
					(*onFieldChanged)(fieldNameStr, String(FORMAT, UI::FormatFloat(v.x, 2), ", ", UI::FormatFloat(v.y, 2), ", ", UI::FormatFloat(v.z, 2)));
				}, opts);
		} break;

		case FieldType::Vec4:
		{
			const Vector4 curVal = *reinterpret_cast<const Vector4*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			opts.decimals = 2;
			UI::Vec4Field(pl, field.displayName, curVal, fKey,
				[onFieldChanged, fieldNameStr](const Vector4& v) {
				(*onFieldChanged)(fieldNameStr, String(FORMAT, UI::FormatFloat(v.x, 2), ", ", UI::FormatFloat(v.y, 2), ", ", UI::FormatFloat(v.z, 2), ", ", UI::FormatFloat(v.w, 2)));
			}, opts);
		} break;

		case FieldType::Color3:
		{
			const Vector3 curVal = *reinterpret_cast<const Vector3*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			UI::ColorField(pl, field.displayName, { curVal.x, curVal.y, curVal.z, 1.0f }, false, fKey,
				[onFieldChanged, fieldNameStr](const Color& c) {
					(*onFieldChanged)(fieldNameStr, String(FORMAT, UI::FormatFloat(c.r, 2), ", ", UI::FormatFloat(c.g, 2), ", ", UI::FormatFloat(c.b, 2)));
				}, opts);
		} break;

		case FieldType::Color4:
		{
			const Vector4 curVal = *reinterpret_cast<const Vector4*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			UI::ColorField(pl, field.displayName, { curVal.x, curVal.y, curVal.z, curVal.w }, true, fKey,
				[onFieldChanged, fieldNameStr](const Color& c) {
					(*onFieldChanged)(fieldNameStr, String(FORMAT, UI::FormatFloat(c.r, 2), ", ", UI::FormatFloat(c.g, 2), ", ", UI::FormatFloat(c.b, 2), ", ", UI::FormatFloat(c.a, 2)));
				}, opts);
		} break;

		case FieldType::String:
		{
			const String& curVal = *reinterpret_cast<const String*>(fieldPtr);
			opts.rightReserve = AddRevertMiniBtn(pl.y);
			UI::TextField(pl, field.displayName, curVal, fKey + "_Str",
				[onFieldChanged, fieldNameStr](const String& txt) {
					(*onFieldChanged)(fieldNameStr, txt);
				}, {}, opts);
		} break;

		case FieldType::AssetTexture:
		case FieldType::AssetAudio:
		case FieldType::AssetPrefab:
		case FieldType::AssetAnimation:
		case FieldType::AssetUILayout:
		{
			const AssetId curId = *reinterpret_cast<const AssetId*>(fieldPtr);
			const AssetType targetType = GetFieldTypeTraits(field.type).assetType;

			opts.rightReserve = AddRevertMiniBtn(pl.y);
			EditorUI::AssetField(pl, field.displayName, targetType, curId, fKey,
				[onFieldChanged, fieldNameStr](const String& assetKey) {
					(*onFieldChanged)(fieldNameStr, assetKey);
				}, opts);

			if (field.type == FieldType::AssetAnimation)
			{
				UI::CreateButton(
					{ { x, pl.y }, { width, 24_px } },
					(curId != InvalidAssetId) ? "Edit Animator..." : "+ Create Animator...",
					[curId]() { Editor::OpenAnimatorEditor(curId == InvalidAssetId, curId); },
					EditorTheme::ButtonActive, parentContent, true, true
				);
				pl.Advance();
			}
			else if (field.type == FieldType::AssetUILayout)
			{
				String vPath = (curId != InvalidAssetId) ? AssetRegistry::GetVirtualPath(curId) : String();
				UI::CreateButton(
					{ { x, pl.y }, { width, 24_px } },
					!vPath.Empty() ? "Edit UI Layout..." : "+ Create UI Layout...",
					[vPath]() { Editor::OpenUIEditor(vPath.Empty(), vPath.View()); },
					EditorTheme::ButtonActive, parentContent, true, true
				);
				pl.Advance();
			}
		} break;

		case FieldType::Enum:
		{
			U32 curVal = 0;
			if (field.byteSize == 1) { curVal = *reinterpret_cast<const U8*>(fieldPtr); }
			else if (field.byteSize == 2) { curVal = *reinterpret_cast<const U16*>(fieldPtr); }
			else { curVal = *reinterpret_cast<const U32*>(fieldPtr); }

			opts.rightReserve = AddRevertMiniBtn(pl.y);
			UI::EnumField(pl, field.displayName, curVal, field.enumNames, fKey,
				[enumNames = field.enumNames, onFieldChanged, fieldNameStr](U32 nextVal) {
					const String textVal = (nextVal < enumNames.Size() && !enumNames[nextVal].Empty())
						? enumNames[nextVal]
						: String(FORMAT, nextVal);
					(*onFieldChanged)(fieldNameStr, textVal);
				}, opts);
		} break;
		}
	}

	y = pl.y;

	if (tempPtr && meta.destroyInstance)
	{
		meta.destroyInstance(tempPtr);
	}
}

void Editor::OpenPrefabEditor(bool createNew, AssetId prefabId)
{
	if (!ProjectManager::HasActiveProject()) { return; }


	AssetId targetId = (prefabId != InvalidAssetId) ? prefabId : activePrefabId;

	if (!createNew && targetId != InvalidAssetId)
	{
		if (std::shared_ptr<Prefab> existing = PrefabManager::Load(targetId))
		{
			editingPrefab = *existing;
			editingPrefabOriginalId = existing->id;
		}
		else { createNew = true; }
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

	EditorModalManager::Open(EditorModalId::PrefabEditor);
}

void Editor::BuildPrefabEditorModal()
{
	EditorUI::SaveScrollOffset(prefabListScrollViewport, savedPrefabListScrollY);
	EditorUI::SaveScrollOffset(prefabPropScrollViewport, savedPrefabPropScrollY);
	prefabListScrollViewport = {};
	prefabPropScrollViewport = {};

	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	const String modalTitle = (editingPrefabOriginalId != InvalidAssetId)
		? ("Prefab Editor  -  " + editingPrefab.name)
		: String("Prefab Editor  -  New Prefab");

	EditorUI::ModalFrame mf = EditorUI::BeginModal(
		EditorModalManager::Backdrop(), modalTitle, 640.0f, 880.0f, 460.0f, 640.0f, 16.0f, 20.0f, 36.0f
	);
	Entity prefabEditorCard = mf.card;
	const F32 cardW = mf.cardW;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;

	const F32 bodyTop = 46.0f;
	const F32 footerH = 48.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyTop - footerH - 8.0f);
	const F32 leftW = (cardW - pad * 3.0f) * 0.42f;
	const F32 rightW = (cardW - pad * 3.0f) - leftW;
	const F32 rightX = pad * 2.0f + leftW;

	Entity leftBox = UI::CreatePanel({ { pad, bodyTop }, { leftW, bodyH } }, EditorTheme::Surface, prefabEditorCard);
	UI::SetBorder(leftBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	ScrollAreaEntities leftScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, leftBox, true);
	prefabListScrollViewport = leftScroll.viewport;
	EditorUI::RestoreScrollOffset(leftScroll.viewport, savedPrefabListScrollY);

	const F32 lPad = 10.0f;
	const F32 lW = Math::Max(140.0f, leftW - lPad * 2.0f - 10.0f);

	UIPropertyLayout lpl{};
	lpl.parent = leftScroll.content;
	lpl.x = lPad;
	lpl.y = 8.0f;
	lpl.width = lW;
	lpl.stacked = true;
	lpl.noSerialization = true;

	UI::TextField(lpl, "Prefab Name", editingPrefab.name, "PfEd_Name",
		[](const String& txt) { editingPrefab.name = txt; }, {}, { .hint = "Prefab name..." });
	lpl.Space(4.0f);

	const F32 previewBoxH = 92.0f;
	Entity previewBox = UI::CreatePanel({ { lPad, lpl.y }, { lW, previewBoxH } }, { 0.08f, 0.08f, 0.10f, 1.0f }, leftScroll.content);
	UI::SetBorder(previewBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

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
	UI::SetBorder(previewQuad, 1.0f, EditorTheme::PrefabBlue, 2.0f);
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
	lpl.Space(previewBoxH + 10.0f);

	lpl.SectionHeader("DEFAULT TRANSFORM", EditorTheme::TextMuted);
	UI::Vec2Field(lpl, "Scale X / Y", editingPrefab.defaultScale, "PfEd_Scale",
		[](const Vector2& sc) { editingPrefab.defaultScale = sc; }, { .decimals = 1 });
	UI::FloatField(lpl, "Rotation (deg)", (F32)(editingPrefab.defaultRotation * RadToDeg), "PfEd_Rot",
		[](F32 deg) { editingPrefab.defaultRotation = (F32)(deg * DegToRad); }, { .decimals = 1 });

	lpl.Divider(4.0f, 6.0f);
	lpl.SectionHeader("ADD COMPONENT", EditorTheme::TextMuted);

	const Vector<ComponentMeta>& allMetas = ComponentReflection::All();
	for (U32 mi = 0; mi < static_cast<U32>(allMetas.Size()); ++mi)
	{
		const ComponentMeta& meta = allMetas[mi];
		if (!meta.editableInInspector || editingPrefab.HasComponent(meta.name)) { continue; }

		String compNameCopy = meta.name;
		Button addBtn = UI::CreateButton(
			{ { lPad, lpl.y }, { lW, 24_px } },
			String(FORMAT, "+ ", meta.displayName, "  [", meta.category, "]"),
			[compNameCopy]() {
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
					EditorModalManager::MarkDirty(EditorModalId::PrefabEditor);
				}
			},
			EditorTheme::SurfaceAlt, leftScroll.content, true, true
		);
		UI::SetBorder(addBtn.entity, 1.0f, EditorTheme::BorderSubtle, 3.0f);
		lpl.Advance();
	}
	UI::CreateContainer({ { lPad, lpl.y }, { lW, 8_px } }, leftScroll.content).AddComponent<UIIgnoreHitTest>();

	Entity rightBox = UI::CreatePanel({ { rightX, bodyTop }, { rightW, bodyH } }, EditorTheme::Surface, prefabEditorCard);
	UI::SetBorder(rightBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	ScrollAreaEntities rightScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightBox, true);
	prefabPropScrollViewport = rightScroll.viewport;
	EditorUI::RestoreScrollOffset(rightScroll.viewport, savedPrefabPropScrollY);

	const F32 rPad = 12.0f;
	const F32 rW = Math::Max(160.0f, rightW - rPad * 2.0f - 10.0f);
	F32 ry = 8.0f;

	UI::CreateLabel({ { rPad, ry }, { rW, 18_px } }, String(FORMAT, "COMPONENTS (", editingPrefab.components.Size(), ")"), 12.0f, EditorTheme::TextMuted, rightScroll.content, false, false, true);
	ry += 22.0f;

	if (editingPrefab.components.Empty())
	{
		Entity emptyTxt = UI::CreateText(
			{ { rPad, ry }, { rW, 40_px } },
			"No components yet. Add components from the left panel.",
			12_px, true, false, EditorTheme::TextMuted, rightScroll.content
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
				[compNameCopy](bool collapsed) {
					if (collapsed) { collapsedPrefabSections.Insert(compNameCopy); }
					else { collapsedPrefabSections.Remove(compNameCopy); }
					EditorModalManager::MarkDirty(EditorModalId::PrefabEditor);
				},
				rightScroll.content, isCollapsed, false, accent, true
			);

			String reqBlocker;
			const bool canRemove = ComponentReflection::CanRemoveFromList(presentPrefabComps, compNameCopy, &reqBlocker);
			if (canRemove)
			{
				UI::CreateButton({ { rW - 58.0f, 3_px }, { 54_px, 20_px } }, "Remove", [compNameCopy, dispName]() {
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
					EditorModalManager::MarkDirty(EditorModalId::PrefabEditor);
				}, EditorTheme::DangerBg, compSec.header, true, true);
			}
			else
			{
				UI::CreateButton({ { rW - 58.0f, 3_px }, { 54_px, 20_px } }, "Req", [dispName, reqBlocker]() {
					SetStatusToast(String(FORMAT, "Cannot remove ", dispName, " (required by ", reqBlocker, ")"), true);
				}, { 0.24f, 0.26f, 0.32f, 1.0f }, compSec.header, true, true);
			}

			if (!isCollapsed)
			{
				constexpr F32 InnerPad = 8.0f;
				F32 by = 6.0f;
				if (meta)
				{
					BuildReflectedComponentFields(
						compSec.body, *meta, U32_MAX, &compData, InnerPad, by,
						Math::Max(80.0f, rW - InnerPad * 2.0f), String(FORMAT, "PfEd_F_", ci),
						[compNameCopy](StringView fieldName, const String& newVal) {
							if (PrefabComponentData* c = editingPrefab.FindComponent(compNameCopy))
							{
								c->fields[String(fieldName)] = newVal;
								const ComponentMeta* m = ComponentReflection::FindByName(compNameCopy);
								const FieldDesc* f = m ? m->FindField(fieldName) : nullptr;
								if (f && GetFieldTypeTraits(f->type).triggersInspectorRebuild)
								{
									EditorModalManager::MarkDirty(EditorModalId::PrefabEditor);
								}
							}
						},
						{}, nullptr
					);
				}
				else
				{
					UI::CreateLabel({ { InnerPad, by }, { Math::Max(80.0f, rW - InnerPad * 2.0f), 18_px } }, "(Unregistered component - preserved on save)", 11.0f, EditorTheme::TextMuted, compSec.body, false, false, true);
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

	const F32 footY = cardH - footerH + 6.0f;
	const F32 footBtnW = 134.0f;

	if (editingPrefabOriginalId != InvalidAssetId)
	{
		UI::CreateButton({ { pad, footY }, { 120_px, 34_px } }, "Delete Prefab", []() {
			AssetId oldId = editingPrefabOriginalId;
			if (oldId != InvalidAssetId)
			{
				PrefabManager::DeletePrefab(oldId);
				if (activePrefabId == oldId) { activePrefabId = InvalidAssetId; }
				SetStatusToast("Deleted prefab and unpacked live instances.");
			}
			UI::ClearFocus();
			EditorModalManager::Close();
			entityPaletteDirty = true;
		}, EditorTheme::StopActive, prefabEditorCard, true, true);
	}

	UI::CreateButton({ { cardW - pad - footBtnW * 2.0f - 10.0f, footY }, { footBtnW, 34_px } }, "Save Prefab", []() {
		if (!EditorUI::IsValidFileName(editingPrefab.name))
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
					if (pi.prefabId == editingPrefabOriginalId) { pi.prefabId = savedId; }
				}
				PrefabManager::DeletePrefab(editingPrefabOriginalId);
				PrefabManager::SyncAllInstances(savedId);
			}

			activePrefabId = savedId;
			SetStatusToast("Saved prefab '" + editingPrefab.name + "' and synced instances.");
			UI::ClearFocus();
			EditorModalManager::Close();
			entityPaletteDirty = true;
			lightPaletteDirty = true;
		}
		else
		{
			SetStatusToast("Failed to save prefab file.", true);
		}
	}, EditorTheme::PlayActive, prefabEditorCard, true, true);

	UI::CreateButton({ { cardW - pad - footBtnW, footY }, { footBtnW, 34_px } }, "Close", []() {
		UI::ClearFocus();
		EditorModalManager::Close();
	}, EditorTheme::ButtonIdle, prefabEditorCard, true, true);

}
