#include "UI.hpp"

#include "Nihility.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Systems/DevConsole.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Font.hpp"
#include "Resources/Scene.hpp"
#include "Rendering/VulkanInclude.hpp"
#include "vma/vk_mem_alloc.h"
#include "enkiTS/TaskScheduler.h"

#include <cctype>

void UI::ResolveUnits()
{
	Vector2 windowViewport = WindowSize();
	F32 dpi = (F32)Settings::Dpi();

	SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
	SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
	SparseSet<UIText>& textSet = Registry::GetSet<UIText>();
	SparseSet<UIHidden>& hiddenSet = Registry::GetSet<UIHidden>();
	SparseSet<UIIgnoreHitTest>& ignoreHitSet = Registry::GetSet<UIIgnoreHitTest>();
	SparseSet<UILayoutGroup>& layoutGroupSet = Registry::GetSet<UILayoutGroup>();
	SparseSet<UICheckbox>& checkboxSet = Registry::GetSet<UICheckbox>();
	SparseSet<UIEditorElement>& editorElemSet = Registry::GetSet<UIEditorElement>();

	const std::shared_ptr<Font>& defaultFont = UI::font;
	const Font* defaultFontPtr = defaultFont.get();

	auto ResolveEntityLayout = [&](auto& self, U32 id, Vector2 parentSize, Vector2 viewport, F32 parentFontSize, bool parentHidden, bool parentHitTestInvisible, Vector2 parentScale) -> void {
		F32 currentFontSize = parentFontSize;

		bool isHidden = parentHidden || hiddenSet.Has(id);
		bool isHitTestInvisible = parentHitTestInvisible || ignoreHitSet.Has(id);

		const bool hasRect = rectSet.Has(id);
		const Vector2 effScale = hasRect ? (parentScale * rectSet.Get(id).layoutScale) : parentScale;
		const F32 fontScale = (Math::Abs(effScale.x) + Math::Abs(effScale.y)) * 0.5f;

		const bool hasText = textSet.Has(id);
		if (hasText)
		{
			UIText& text = textSet.Get(id);
			text.resolvedFontSize = UI::ResolveUIValue(text.fontSize, parentSize.y, parentSize, viewport, dpi, parentFontSize);
			if (Math::Abs(fontScale - 1.0f) > 1e-4f)
			{
				text.resolvedFontSize = Math::Max(1.0f, text.resolvedFontSize * fontScale);
			}
			currentFontSize = text.resolvedFontSize;
		}

		Vector2 containerSize = { 0.0f, 0.0f };
		if (hasRect)
		{
			UIRect& rect = rectSet.Get(id);

			rect.cascadedHidden = isHidden;
			rect.cascadedHitTestInvisible = isHitTestInvisible;
			rect.cascadedScale = effScale;

			auto ScaleForUnit = [](UIUnit u, F32 s) -> F32 {
				return (u == UIUnit::ParentWidth || u == UIUnit::ParentHeight) ? 1.0f : s;
			};

			const F32 sxPos = ScaleForUnit(rect.pos.x.unit, parentScale.x);
			const F32 syPos = ScaleForUnit(rect.pos.y.unit, parentScale.y);
			const F32 sxSize = (rect.size.x.unit == UIUnit::ParentWidth || rect.size.x.unit == UIUnit::ParentHeight)
				? rect.layoutScale.x
				: effScale.x;
			const F32 sySize = (rect.size.y.unit == UIUnit::ParentWidth || rect.size.y.unit == UIUnit::ParentHeight)
				? rect.layoutScale.y
				: effScale.y;

			F32 marginTop = ResolveUIValue(rect.marginTop, parentSize.y, parentSize, viewport, dpi, currentFontSize) * ScaleForUnit(rect.marginTop.unit, parentScale.y);
			F32 marginRight = ResolveUIValue(rect.marginRight, parentSize.x, parentSize, viewport, dpi, currentFontSize) * ScaleForUnit(rect.marginRight.unit, parentScale.x);
			F32 marginBottom = ResolveUIValue(rect.marginBottom, parentSize.y, parentSize, viewport, dpi, currentFontSize) * ScaleForUnit(rect.marginBottom.unit, parentScale.y);
			F32 marginLeft = ResolveUIValue(rect.marginLeft, parentSize.x, parentSize, viewport, dpi, currentFontSize) * ScaleForUnit(rect.marginLeft.unit, parentScale.x);

			Vector2 effectiveParentSize = {
				Math::Max(0.0f, parentSize.x - (marginLeft + marginRight)),
				Math::Max(0.0f, parentSize.y - (marginTop + marginBottom))
			};

			rect.resolvedSize.x = Math::Max(0.0f, ResolveUIValue(rect.size.x, effectiveParentSize.x, parentSize, viewport, dpi, currentFontSize) * Math::Abs(sxSize) - marginLeft - marginRight);
			rect.resolvedSize.y = Math::Max(0.0f, ResolveUIValue(rect.size.y, effectiveParentSize.y, parentSize, viewport, dpi, currentFontSize) * Math::Abs(sySize) - marginTop - marginBottom);

			rect.resolvedPos.x = ResolveUIValue(rect.pos.x, effectiveParentSize.x, parentSize, viewport, dpi, currentFontSize) * sxPos + marginLeft;
			rect.resolvedPos.y = ResolveUIValue(rect.pos.y, effectiveParentSize.y, parentSize, viewport, dpi, currentFontSize) * syPos + marginTop;

			containerSize = rect.resolvedSize;
			parentSize = rect.resolvedSize;
		}

		if (hasText)
		{
			UIText& text = textSet.Get(id);
			if (!isHidden && (text.autoFit || text.wrapText))
			{
				const Font* activeFontPtr = text.font ? text.font.get() : defaultFontPtr;
				const F32 baseFontSize = text.resolvedFontSize;
				const U64 textHash = text.text.Empty() ? 0ull : Hashing::WyHash64(text.text.Data(), text.text.Size());
				const bool cacheValid =
					text.cachedLayoutHash == textHash &&
					text.cachedLayoutWidth == containerSize.x &&
					text.cachedBaseFontSize == baseFontSize &&
					text.cachedMinAutoFitSize == text.minAutoFitSize &&
					text.cachedFontPtr == activeFontPtr &&
					text.cachedWrapFlag == text.wrapText &&
					text.cachedAutoFitFlag == text.autoFit;

				if (cacheValid)
				{
					text.resolvedFontSize = text.cachedFittedFontSize;
					currentFontSize = text.resolvedFontSize;
				}
				else
				{
					std::shared_ptr<Font> activeFont = text.font ? text.font : defaultFont;
					if (text.autoFit && containerSize.x > 0.0f && activeFont)
					{
						while (text.resolvedFontSize > text.minAutoFitSize)
						{
							F32 currentWidth = MeasureTextWidth(activeFont, text.text, text.resolvedFontSize);
							if (currentWidth <= containerSize.x) { break; }
							text.resolvedFontSize -= 1.0f;
						}
						currentFontSize = text.resolvedFontSize;
					}

					if (text.wrapText && containerSize.x > 0.0f && activeFont)
					{
						text.wrappedText = CalculateWrappedText(activeFont, text.text, text.resolvedFontSize, containerSize.x);
					}
					else if (!text.wrappedText.Empty())
					{
						text.wrappedText.Clear();
					}

					text.cachedLayoutHash = textHash;
					text.cachedLayoutWidth = containerSize.x;
					text.cachedBaseFontSize = baseFontSize;
					text.cachedFittedFontSize = text.resolvedFontSize;
					text.cachedMinAutoFitSize = text.minAutoFitSize;
					text.cachedFontPtr = activeFontPtr;
					text.cachedWrapFlag = text.wrapText;
					text.cachedAutoFitFlag = text.autoFit;
				}
			}
			else if (!text.wrapText && !text.wrappedText.Empty())
			{
				text.wrappedText.Clear();
			}
		}

		if (hierSet.Has(id))
		{
			Vector2 childParentSize = parentSize;
			const bool hasGroup = hasRect && layoutGroupSet.Has(id);
			if (hasGroup)
			{
				const UILayoutGroup& group = layoutGroupSet.Get(id);
				const UIRect& groupRect = rectSet.Get(id);
				if (group.stretchCrossAxis)
				{
					if (group.direction == UILayoutGroup::Direction::Vertical)
					{
						childParentSize.x = Math::Max(0.0f, groupRect.resolvedSize.x - group.paddingLeft - group.paddingRight);
					}
					else
					{
						childParentSize.y = Math::Max(0.0f, groupRect.resolvedSize.y - group.paddingTop - group.paddingBottom);
					}
				}
			}

			const Vector<Entity>& children = hierSet.Get(id).children;
			for (Entity child : children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()))
				{
					self(self, child.Id(), childParentSize, viewport, currentFontSize, isHidden, isHitTestInvisible, effScale);
				}
			}

			if (hasGroup)
			{
				const UILayoutGroup& group = layoutGroupSet.Get(id);
				UIRect& groupRect = rectSet.Get(id);

				F32 cursor = (group.direction == UILayoutGroup::Direction::Vertical) ? group.paddingTop : group.paddingLeft;
				F32 innerWidth = Math::Max(0.0f, groupRect.resolvedSize.x - group.paddingLeft - group.paddingRight);
				F32 innerHeight = Math::Max(0.0f, groupRect.resolvedSize.y - group.paddingTop - group.paddingBottom);
				bool placedAny = false;

				for (Entity child : children)
				{
					if (!child.Valid() || !Registry::IsAlive(child.Id()) || !rectSet.Has(child.Id())) { continue; }
					UIRect& childRect = rectSet.Get(child.Id());
					if (childRect.cascadedHidden) { continue; }

					if (placedAny) { cursor += group.spacing; }
					placedAny = true;

					if (group.direction == UILayoutGroup::Direction::Vertical)
					{
						childRect.resolvedPos.x = group.paddingLeft;
						childRect.resolvedPos.y = cursor;
						if (group.stretchCrossAxis && !checkboxSet.Has(child.Id())) { childRect.resolvedSize.x = innerWidth; }
						cursor += childRect.resolvedSize.y;
					}
					else
					{
						childRect.resolvedPos.x = cursor;
						childRect.resolvedPos.y = group.paddingTop;
						if (group.stretchCrossAxis && !checkboxSet.Has(child.Id())) { childRect.resolvedSize.y = innerHeight; }
						cursor += childRect.resolvedSize.x;
					}
				}

				if (group.resizeToFit)
				{
					if (group.direction == UILayoutGroup::Direction::Vertical)
					{
						groupRect.resolvedSize.y = cursor + group.paddingBottom;
					}
					else
					{
						groupRect.resolvedSize.x = cursor + group.paddingRight;
					}
				}
			}
		}
	};

	std::span<const U32> rectEntities = rectSet.GetDenseEntities();
	const bool inEditor = Nihility::IsEditorMode();
	static Vector<U32> gameRoots;
	gameRoots.Clear();

	for (U64 i = 0; i < rectEntities.size(); ++i)
	{
		U32 id = rectEntities[i];

		bool isRoot = true;
		if (hierSet.Has(id))
		{
			Entity parent = hierSet.Get(id).parent;
			if (parent.Id() != U32_MAX && Registry::IsAlive(parent.Id()) && rectSet.Has(parent.Id()))
			{
				isRoot = false;
			}
		}

		if (!isRoot) { continue; }

		if (inEditor && !editorElemSet.Has(id))
		{
			gameRoots.Push(id);
		}
		else
		{
			ResolveEntityLayout(ResolveEntityLayout, id, windowViewport, windowViewport, RootFontSize, false, false, { 1.0f, 1.0f });
		}
	}

	if (!gameRoots.Empty())
	{
		Vector2 gameVpOrigin{ 0.0f, 0.0f };
		Vector2 gameVpSize = windowViewport;
		bool hasViewport = true;
		if (Nihility::EditorHooks().getViewportRect)
		{
			hasViewport = Nihility::EditorHooks().getViewportRect(gameVpOrigin, gameVpSize);
		}
		if (!hasViewport) { gameVpSize = { 0.0f, 0.0f }; }

		for (U32 id : gameRoots)
		{
			ResolveEntityLayout(ResolveEntityLayout, id, gameVpSize, gameVpSize, RootFontSize, !hasViewport, !hasViewport, { 1.0f, 1.0f });
		}
	}

	UpdateCachedTransforms();
}

void UI::UpdateCachedTransforms()
{
	Vector2 winSize = WindowSize();
	const bool inEditor = Nihility::IsEditorMode();

	SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
	SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
	SparseSet<UIClipMask>& clipSet = Registry::GetSet<UIClipMask>();
	SparseSet<UIEditorElement>& editorElemSet = Registry::GetSet<UIEditorElement>();

	Vector2 gameVpOrigin{ 0.0f, 0.0f };
	Vector2 gameVpSize = winSize;
	bool hasGameViewport = true;
	if (inEditor && Nihility::EditorHooks().getViewportRect)
	{
		hasGameViewport = Nihility::EditorHooks().getViewportRect(gameVpOrigin, gameVpSize);
	}

	auto Propagate = [&](auto& self, U32 id, const Vector2& parentAbsPos, const Vector2& parentSize, F32 minX, F32 minY, F32 maxX, F32 maxY, F32 parentRot, const Vector2& parentPivot) -> void {
		UIRect& rect = rectSet.Get(id);
		if (rect.cascadedHidden)
		{
			rect.cachedScissor = Scissor{ { 0, 0 }, { 0, 0 } };
			return;
		}

		const Vector2 absPos = parentAbsPos + parentSize * rect.anchor + rect.resolvedPos;
		rect.cachedAbsPos = absPos;

		const F32 effRot = parentRot + rect.layoutRotation;
		const Vector2 effPivot = (Math::Abs(rect.layoutRotation) > 1e-4f) ? (absPos + rect.resolvedSize * 0.5f) : parentPivot;
		rect.cascadedRotation = effRot;
		rect.cascadedPivot = effPivot;

		if (clipSet.Has(id))
		{
			minX = Math::Max(minX, absPos.x);
			minY = Math::Max(minY, absPos.y);
			maxX = Math::Min(maxX, absPos.x + rect.resolvedSize.x);
			maxY = Math::Min(maxY, absPos.y + rect.resolvedSize.y);
		}

		if (minX >= maxX || minY >= maxY)
		{
			rect.cachedScissor = Scissor{ { 0, 0 }, { 0, 0 } };
		}
		else
		{
			rect.cachedScissor = Scissor{
				{ (U32)(maxX - minX), (U32)(maxY - minY) },
				{ (I32)minX, (I32)minY }
			};
		}

		if (hierSet.Has(id))
		{
			const Vector<Entity>& children = hierSet.Get(id).children;
			for (Entity child : children)
			{
				const U32 childId = child.Id();
				if (child.Valid() && rectSet.Has(childId) && Registry::IsAlive(childId))
				{
					self(self, childId, absPos, rect.resolvedSize, minX, minY, maxX, maxY, effRot, effPivot);
				}
			}
		}
	};

	std::span<const U32> rectEntities = rectSet.GetDenseEntities();
	for (U64 i = 0; i < rectEntities.size(); ++i)
	{
		const U32 id = rectEntities[i];

		bool isRoot = true;
		if (hierSet.Has(id))
		{
			const Entity parent = hierSet.Get(id).parent;
			if (parent.Id() != U32_MAX && parent.Id() != id && rectSet.Has(parent.Id()) && Registry::IsAlive(parent.Id()))
			{
				isRoot = false;
			}
		}
		if (!isRoot) { continue; }

		if (inEditor && !editorElemSet.Has(id))
		{
			if (!hasGameViewport)
			{
				rectSet.Get(id).cachedScissor = Scissor{ { 0, 0 }, { 0, 0 } };
				continue;
			}
			const F32 minX = Math::Max(0.0f, gameVpOrigin.x);
			const F32 minY = Math::Max(0.0f, gameVpOrigin.y);
			const F32 maxX = Math::Min(winSize.x, gameVpOrigin.x + gameVpSize.x);
			const F32 maxY = Math::Min(winSize.y, gameVpOrigin.y + gameVpSize.y);
			Propagate(Propagate, id, gameVpOrigin, gameVpSize, minX, minY, maxX, maxY, 0.0f, { 0.0f, 0.0f });
		}
		else
		{
			Propagate(Propagate, id, { 0.0f, 0.0f }, winSize, 0.0f, 0.0f, winSize.x, winSize.y, 0.0f, { 0.0f, 0.0f });
		}
	}
}

void UI::UpdateInput()
{
	if (Profiler::WantsMouseInput() || DevConsole::WantsMouseInput() || DevConsole::WantsKeyboardInput())
	{
		cursorChanged = false;
		hoveredEntity = U32_MAX;
		return;
	}

	Vector2 mousePos = Input::MousePosition();

	cursorChanged = false;
	hoveredEntity = U32_MAX;

	SparseSet<UIRect>& rectSet = Registry::GetSet<UIRect>();
	SparseSet<UIEditorElement>& editorElemSet = Registry::GetSet<UIEditorElement>();
	const bool inEditor = Nihility::IsEditorMode();
	const bool ignoreGameUIInput = inEditor && SceneManager::CurrentState() == EngineState::Editor;
	static constexpr U32 GameUIBaseZ = 20;

	struct HitCandidate
	{
		U32 z;
		U32 id;
	};
	static Vector<HitCandidate> hits;
	hits.Clear();

	std::span<const U32> rectEntities = rectSet.GetDenseEntities();
	std::span<UIRect> rectData = rectSet.GetDenseData();
	for (U64 i = 0; i < rectEntities.size(); ++i)
	{
		const UIRect& rect = rectData[i];
		if (rect.cascadedHidden || rect.cascadedHitTestInvisible) { continue; }
		const Scissor& scissor = rect.cachedScissor;
		if (scissor.extent.x == 0 || scissor.extent.y == 0) { continue; }

		const U32 id = rectEntities[i];
		if (ignoreGameUIInput && !editorElemSet.Has(id)) { continue; }

		const Vector2& pos = rect.cachedAbsPos;
		if (mousePos.x < pos.x || mousePos.x > pos.x + rect.resolvedSize.x ||
			mousePos.y < pos.y || mousePos.y > pos.y + rect.resolvedSize.y)
		{
			continue;
		}
		if (mousePos.x < scissor.offset.x || mousePos.x > scissor.offset.x + scissor.extent.x ||
			mousePos.y < scissor.offset.y || mousePos.y > scissor.offset.y + scissor.extent.y)
		{
			continue;
		}

		const U32 z = rect.zIndex + ((inEditor && !editorElemSet.Has(id)) ? GameUIBaseZ : 0u);
		hits.Push({ z, id });
	}

	if (!hits.Empty())
	{
		U32 bestZ = hits[0].z;
		U32 bestId = hits[0].id;
		for (U64 i = 1; i < hits.Size(); ++i)
		{
			if (hits[i].z >= bestZ)
			{
				bestZ = hits[i].z;
				bestId = hits[i].id;
			}
		}
		hoveredEntity = bestId;
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		activeEntity = hoveredEntity;
		focusedEntity = hoveredEntity;
		navigationActive = false;

		U32 searchId = activeEntity;
		while (searchId != U32_MAX)
		{
			if (Registry::HasComponent<UIWindow>(searchId))
			{
				BringWindowToFront(searchId);
				break;
			}

			if (Registry::GetSet<UIHierarchy>().Has(searchId))
			{
				searchId = Registry::GetComponent<UIHierarchy>(searchId).parent.Id();
			}
			else { break; }
		}
	}

	// Process scroll areas before child widgets so grabbing a scrollbar thumb consumes the click
	ComponentView<UIScrollArea> scrollView = Registry::View<UIScrollArea>();
	for (U32 i = 0; i < scrollView.Size(); ++i) { ProcessScrollArea(scrollView.GetEntity(i)); }

	ComponentView<UIInteractable> interactView = Registry::View<UIInteractable>();
	for (U32 i = 0; i < interactView.Size(); ++i) { ProcessInteractable(interactView.GetEntity(i)); }

	ComponentView<UIWindow> windowView = Registry::View<UIWindow>();
	for (U32 i = 0; i < windowView.Size(); ++i) { ProcessWindow(windowView.GetEntity(i)); }

	ComponentView<UIResizable> resizeView = Registry::View<UIResizable>();
	for (U32 i = 0; i < resizeView.Size(); ++i) { ProcessResizable(resizeView.GetEntity(i)); }

	ComponentView<UITextInput> textInputView = Registry::View<UITextInput>();
	for (U32 i = 0; i < textInputView.Size(); ++i) { ProcessTextInput(textInputView.GetEntity(i)); }

	ComponentView<UICheckbox> checkboxView = Registry::View<UICheckbox>();
	for (U32 i = 0; i < checkboxView.Size(); ++i) { ProcessCheckbox(checkboxView.GetEntity(i)); }

	ComponentView<UISlider> sliderView = Registry::View<UISlider>();
	for (U32 i = 0; i < sliderView.Size(); ++i) { ProcessSlider(sliderView.GetEntity(i)); }

	ComponentView<UIColorPicker> colorPickerView = Registry::View<UIColorPicker>();
	for (U32 i = 0; i < colorPickerView.Size(); ++i) { ProcessColorPicker(colorPickerView.GetEntity(i)); }
	UpdateColorPickerPopup();

	UpdateNavigation();

	if (Input::OnButtonUp(ButtonCode::LeftMouse))
	{
		activeEntity = U32_MAX;
	}

	if (!cursorChanged) { Platform::SetCursorType(CursorType::Arrow); }
}

static bool IsNavigableWidget(U32 id)
{
	if (!Registry::IsAlive(id) || !Registry::HasComponent<UIRect>(id)) { return false; }
	const UIRect& rect = Registry::GetComponent<UIRect>(id);
	if (rect.cascadedHidden || rect.cascadedHitTestInvisible) { return false; }
	if (rect.resolvedSize.x <= 1.0f || rect.resolvedSize.y <= 1.0f) { return false; }

	return Registry::HasComponent<UIInteractable>(id) ||
		Registry::HasComponent<UICheckbox>(id) ||
		Registry::HasComponent<UISlider>(id) ||
		Registry::HasComponent<UITextInput>(id);
}

static bool IsAncestorOf(U32 potentialAncestor, U32 nodeId)
{
	U32 cur = nodeId;
	SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
	U32 guard = 0;
	while (cur != U32_MAX && guard < 64u)
	{
		if (cur == potentialAncestor) { return true; }
		if (!hierSet.Has(cur)) { break; }
		cur = hierSet.Get(cur).parent.Id();
		++guard;
	}
	return false;
}

static bool IsPointOccludedForNav(U32 targetId, const Vector2& pt, U32 targetZ)
{
	ComponentView<UIPanel> panelView = Registry::View<UIPanel>();
	for (U32 i = 0; i < panelView.Size(); ++i)
	{
		const U32 pid = panelView.GetEntity(i);
		if (pid == targetId || !Registry::HasComponent<UIRect>(pid)) { continue; }
		const UIRect& pr = Registry::GetComponent<UIRect>(pid);
		if (pr.cascadedHidden || pr.cascadedHitTestInvisible || pr.zIndex <= targetZ) { continue; }
		if (IsAncestorOf(pid, targetId)) { continue; }

		const Vector2 pPos = UI::GetAbsoluteUIPosition(pid);
		if (pt.x >= pPos.x && pt.x <= pPos.x + pr.resolvedSize.x &&
			pt.y >= pPos.y && pt.y <= pPos.y + pr.resolvedSize.y)
		{
			return true;
		}
	}
	return false;
}


void UI::ScrollEntityIntoView(U32 entityId)
{
	if (entityId == U32_MAX || !Registry::IsAlive(entityId) || !Registry::HasComponent<UIRect>(entityId)) { return; }

	SparseSet<UIHierarchy>& hierSet = Registry::GetSet<UIHierarchy>();
	U32 cur = entityId;
	U32 guard = 0;
	while (cur != U32_MAX && guard < 64u)
	{
		if (Registry::HasComponent<UIScrollArea>(cur) && Registry::HasComponent<UIRect>(cur))
		{
			UIScrollArea& scroll = Registry::GetComponent<UIScrollArea>(cur);
			const UIRect& vpRect = Registry::GetComponent<UIRect>(cur);
			const Vector2 vpPos = GetAbsoluteUIPosition(cur);

			const UIRect& itemRect = Registry::GetComponent<UIRect>(entityId);
			const Vector2 itemPos = GetAbsoluteUIPosition(entityId);

			const F32 vpTop = vpPos.y + scroll.padding;
			const F32 vpBottom = vpPos.y + vpRect.resolvedSize.y - scroll.padding;
			const F32 itemTop = itemPos.y;
			const F32 itemBottom = itemPos.y + itemRect.resolvedSize.y;

			if (itemTop < vpTop)
			{
				scroll.scrollOffset.y += (vpTop - itemTop);
			}
			else if (itemBottom > vpBottom)
			{
				scroll.scrollOffset.y -= (itemBottom - vpBottom);
			}
			break;
		}
		if (!hierSet.Has(cur)) { break; }
		cur = hierSet.Get(cur).parent.Id();
		++guard;
	}
}

void UI::UpdateNavigation()
{
	const F32 dt = static_cast<F32>(Time::UnscaledDeltaTime());
	if (navRepeatTimer > 0.0f) { navRepeatTimer = Math::Max(0.0f, navRepeatTimer - dt); }

	if (focusedEntity != U32_MAX && !IsNavigableWidget(focusedEntity))
	{
		focusedEntity = U32_MAX;
		navigationActive = false;
	}

	const bool inTextInput = (focusedEntity != U32_MAX && Registry::HasComponent<UITextInput>(focusedEntity));

	const bool tabPressed = Input::OnButtonDown(ButtonCode::Tab);
	const bool backTab = tabPressed && Input::ShiftDown();
	const bool forwardTab = tabPressed && !backTab;

	if (inTextInput && !tabPressed)
	{
		if (Input::OnButtonDown(ButtonCode::Escape))
		{
			ClearFocus();
		}
		return;
	}

	// Directional inputs (keyboard arrows, gamepad D-Pad, left stick)
	Vector2 navDir{ 0.0f, 0.0f };
	if (!inTextInput)
	{
		if (Input::OnButtonDown(ButtonCode::Up) || Input::OnButtonDown(ButtonCode::GamepadDPadUp)) { navDir.y = -1.0f; }
		else if (Input::OnButtonDown(ButtonCode::Down) || Input::OnButtonDown(ButtonCode::GamepadDPadDown)) { navDir.y = 1.0f; }
		else if (Input::OnButtonDown(ButtonCode::Left) || Input::OnButtonDown(ButtonCode::GamepadDPadLeft)) { navDir.x = -1.0f; }
		else if (Input::OnButtonDown(ButtonCode::Right) || Input::OnButtonDown(ButtonCode::GamepadDPadRight)) { navDir.x = 1.0f; }
		else if (navRepeatTimer <= 0.0f)
		{
			if (Input::ButtonDown(ButtonCode::GamepadLeftThumbstickUp)) { navDir.y = -1.0f; navRepeatTimer = 0.22f; }
			else if (Input::ButtonDown(ButtonCode::GamepadLeftThumbstickDown)) { navDir.y = 1.0f; navRepeatTimer = 0.22f; }
			else if (Input::ButtonDown(ButtonCode::GamepadLeftThumbstickLeft)) { navDir.x = -1.0f; navRepeatTimer = 0.22f; }
			else if (Input::ButtonDown(ButtonCode::GamepadLeftThumbstickRight)) { navDir.x = 1.0f; navRepeatTimer = 0.22f; }
		}
	}

	if (Input::OnButtonDown(ButtonCode::GamepadB))
	{
		ClearFocus();
		return;
	}

	// Slider adjustment via Left/Right when focused
	if (navigationActive && focusedEntity != U32_MAX && Registry::HasComponent<UISlider>(focusedEntity) && navDir.x != 0.0f)
	{
		UISlider& slider = Registry::GetComponent<UISlider>(focusedEntity);
		const F32 step = (slider.maxValue - slider.minValue) * 0.05f;
		slider.value = Math::Clamp(slider.value + navDir.x * step, slider.minValue, slider.maxValue);
		if (!slider.onValueChangedName.Empty()) { TriggerAction(slider.onValueChangedName); }
		return;
	}

	// Activate focused widget via Return / Space / GamepadA
	const bool activatePressed = !inTextInput && navigationActive && focusedEntity != U32_MAX &&
		(Input::OnButtonDown(ButtonCode::Return) || Input::OnButtonDown(ButtonCode::Space) || Input::OnButtonDown(ButtonCode::GamepadA));
	if (activatePressed)
	{
		if (Registry::HasComponent<UICheckbox>(focusedEntity))
		{
			UICheckbox& cb = Registry::GetComponent<UICheckbox>(focusedEntity);
			cb.checked = !cb.checked;
			if (Registry::HasComponent<UIPanel>(focusedEntity))
			{
				Registry::GetComponent<UIPanel>(focusedEntity).color = cb.checked ? cb.checkedColor : cb.uncheckedColor;
			}
			if (cb.checkMarkEntity != U32_MAX && Registry::IsAlive(cb.checkMarkEntity) && Registry::HasComponent<UIPanel>(cb.checkMarkEntity))
			{
				Registry::GetComponent<UIPanel>(cb.checkMarkEntity).color.a = cb.checked ? 1.0f : 0.0f;
			}
			if (!cb.onToggleName.Empty()) { TriggerAction(cb.onToggleName); }
		}
		else if (Registry::HasComponent<UIInteractable>(focusedEntity))
		{
			const UIInteractable& inter = Registry::GetComponent<UIInteractable>(focusedEntity);
			if (!inter.onClickName.Empty()) { TriggerAction(inter.onClickName); }
		}
		return;
	}

	if (!forwardTab && !backTab && navDir.x == 0.0f && navDir.y == 0.0f)
	{
		return;
	}

	// Collect all visible, non-occluded navigable widgets
	struct NavCandidate
	{
		U32 id = U32_MAX;
		Vector2 center{ 0.0f, 0.0f };
		F32 top = 0.0f;
		F32 left = 0.0f;
	};

	Vector<NavCandidate> candidates;
	ComponentView<UIRect> rectView = Registry::View<UIRect>();
	candidates.Reserve(rectView.Size());
	for (U32 i = 0; i < rectView.Size(); ++i)
	{
		const U32 id = rectView.GetEntity(i);
		if (!IsNavigableWidget(id)) { continue; }
		const UIRect& r = Registry::GetComponent<UIRect>(id);
		const Vector2 pos = GetAbsoluteUIPosition(id);
		const Vector2 center = pos + r.resolvedSize * 0.5f;
		if (IsPointOccludedForNav(id, center, r.zIndex)) { continue; }
		candidates.Push({ id, center, pos.y, pos.x });
	}

	if (candidates.Empty()) { return; }

	// Sort top-to-bottom, left-to-right for deterministic Tab order
	std::sort(candidates.begin(), candidates.end(), [](const NavCandidate& a, const NavCandidate& b) {
		if (std::abs(a.top - b.top) > 6.0f) { return a.top < b.top; }
		return a.left < b.left;
	});

	if (focusedEntity == U32_MAX || !navigationActive)
	{
		SetFocusedEntity(candidates[0].id, true);
		return;
	}

	if (forwardTab || backTab)
	{
		I32 curIdx = -1;
		for (I32 i = 0; i < static_cast<I32>(candidates.Size()); ++i)
		{
			if (candidates[i].id == focusedEntity) { curIdx = i; break; }
		}
		const I32 count = static_cast<I32>(candidates.Size());
		const I32 nextIdx = (curIdx < 0)
			? 0
			: (forwardTab ? (curIdx + 1) % count : (curIdx - 1 + count) % count);
		SetFocusedEntity(candidates[nextIdx].id, true);
		return;
	}

	// Spatial 2D directional navigation
	const UIRect& curRect = Registry::GetComponent<UIRect>(focusedEntity);
	const Vector2 curCenter = GetAbsoluteUIPosition(focusedEntity) + curRect.resolvedSize * 0.5f;

	U32 bestId = U32_MAX;
	F32 bestScore = F32_MAX;

	for (const NavCandidate& cand : candidates)
	{
		if (cand.id == focusedEntity) { continue; }
		const Vector2 delta = cand.center - curCenter;
		const F32 primary = Math::Dot(delta, navDir);
		if (primary <= 2.0f) { continue; }

		const Vector2 perpVec = delta - navDir * primary;
		const F32 secondary = Math::Length(perpVec);
		const F32 score = primary + secondary * 2.5f;
		if (score < bestScore)
		{
			bestScore = score;
			bestId = cand.id;
		}
	}

	if (bestId != U32_MAX)
	{
		SetFocusedEntity(bestId, true);
	}
}

void UI::UpdateLayouts()
{
	ComponentView<UIWindow, UIRect> winView = Registry::View<UIWindow, UIRect>();
	for (U32 i = 0; i < winView.Size(); ++i)
	{
		U32 id = winView.GetEntity(i);
		if (!winView.Matches(id)) { continue; }

		UIWindow& window = Registry::GetComponent<UIWindow>(id);
		UIRect& rect = Registry::GetComponent<UIRect>(id);

		if (window.bodyEntity != U32_MAX && Registry::HasComponent<UIRect>(window.bodyEntity))
		{
			UIRect& bodyRect = Registry::GetComponent<UIRect>(window.bodyEntity);

			bodyRect.resolvedSize.x = rect.resolvedSize.x - WindowBorderWidth * 2.0f;
			bodyRect.resolvedSize.y = rect.resolvedSize.y - window.titleBarHeight - WindowBorderWidth;
		}
	}

	ComponentView<UIScrollArea, UIRect> scrollView = Registry::View<UIScrollArea, UIRect>();
	for (U32 i = 0; i < scrollView.Size(); ++i)
	{
		U32 id = scrollView.GetEntity(i);
		if (!scrollView.Matches(id)) { continue; }

		UIScrollArea& scroll = Registry::GetComponent<UIScrollArea>(id);
		UIRect& maskRect = Registry::GetComponent<UIRect>(id);
		if (maskRect.cascadedHidden) { continue; }

		if (scroll.contentEntity != U32_MAX && Registry::HasComponent<UIRect>(scroll.contentEntity))
		{
			UIRect& contentRect = Registry::GetComponent<UIRect>(scroll.contentEntity);

			F32 maxChildY = 0.0f;
			if (Registry::GetSet<UIHierarchy>().Has(scroll.contentEntity))
			{
				for (Entity child : Registry::GetComponent<UIHierarchy>(scroll.contentEntity).children)
				{
					if (Registry::HasComponent<UIRect>(child.Id()))
					{
						UIRect& childRect = Registry::GetComponent<UIRect>(child.Id());
						maxChildY = Math::Max(maxChildY, childRect.resolvedPos.y + childRect.resolvedSize.y);
					}
				}
			}

			maxChildY += scroll.padding;
			scroll.contentHeight = maxChildY + scroll.padding;

			const Scissor& scissor = maskRect.cachedScissor;
			F32 trueVisibleHeight = (F32)scissor.extent.y;

			if (scroll.contentHeight <= trueVisibleHeight)
			{
				scroll.scrollOffset.y = scroll.padding;
			}
			else
			{
				F32 minOffset = trueVisibleHeight - maxChildY;
				scroll.scrollOffset.y = Math::Clamp(scroll.scrollOffset.y, minOffset, scroll.padding);
			}
			contentRect.resolvedPos.y = scroll.scrollOffset.y;

			Vector2 pSize = GetParentSize(id);
			Vector2 vpOrigin{}, vp{};
			GetViewportBoundsForEntity(id, vpOrigin, vp);
			F32 dpi = (F32)Settings::Dpi();

			SetUIValueFromPixels(contentRect.pos.y, contentRect.resolvedPos.y, pSize.y, pSize, vp, dpi, RootFontSize);
		}
	}

	ComponentView<UITextInput, UIRect> inputView = Registry::View<UITextInput, UIRect>();
	for (U32 i = 0; i < inputView.Size(); ++i)
	{
		U32 id = inputView.GetEntity(i);
		if (!inputView.Matches(id) || !Registry::IsAlive(id)) { continue; }

		UITextInput& input = Registry::GetComponent<UITextInput>(id);
		UIRect& rootRect = Registry::GetComponent<UIRect>(id);
		if (rootRect.cascadedHidden) { continue; }

		if (input.textEntity != U32_MAX && input.caretEntity != U32_MAX &&
			Registry::IsAlive(input.textEntity) && Registry::IsAlive(input.caretEntity))
		{
			UIText& textComp = Registry::GetComponent<UIText>(input.textEntity);
			UIRect& textRect = Registry::GetComponent<UIRect>(input.textEntity);
			UIRect& caretRect = Registry::GetComponent<UIRect>(input.caretEntity);
			UIPanel& caretPanel = Registry::GetComponent<UIPanel>(input.caretEntity);

			U32 textLen = (U32)input.text.Length();
			input.caretIndex = Math::Clamp(input.caretIndex, 0u, textLen);
			input.selectionAnchor = Math::Clamp(input.selectionAnchor, 0u, textLen);

			F32 leftPadding = UITextInput::LeftPadding;
			F32 rightPadding = UITextInput::RightPadding;
			F32 visibleWidth = Math::Max(1.0f, rootRect.resolvedSize.x - leftPadding - rightPadding);
			F32 cursorPixelOffset = input.text.Empty() ? 0.0f : GetTextWidthUpToIndex(textComp, input.caretIndex);

			if (input.text.Empty())
			{
				input.scrollOffset = 0.0f;
			}
			else
			{
				F32 visualCursorX = cursorPixelOffset - input.scrollOffset;

				if (visualCursorX > visibleWidth)
				{
					input.scrollOffset = cursorPixelOffset - visibleWidth;
				}
				else if (visualCursorX < 0.0f)
				{
					input.scrollOffset = cursorPixelOffset;
				}

				F32 totalTextWidth = GetTextWidthUpToIndex(textComp, textLen);
				F32 maxScroll = std::max(0.0f, totalTextWidth - visibleWidth);
				input.scrollOffset = std::clamp(input.scrollOffset, 0.0f, maxScroll);
			}

			textRect.resolvedPos.x = leftPadding - input.scrollOffset;
			caretRect.resolvedPos.x = textRect.resolvedPos.x + cursorPixelOffset;

			if (Registry::HasComponent<UIPanel>(id))
			{
				UIPanel& rootPanel = Registry::GetComponent<UIPanel>(id);
				if (focusedEntity == id)
				{
					rootPanel.borderThickness = 1.5f;
					rootPanel.borderColor = { 0.35f, 0.58f, 0.92f, 1.0f };
				}
				else
				{
					rootPanel.borderThickness = 1.0f;
					rootPanel.borderColor = { 0.25f, 0.25f, 0.29f, 1.0f };
				}
			}

			if (input.selectionEntity != U32_MAX && Registry::IsAlive(input.selectionEntity) &&
				Registry::HasComponent<UIRect>(input.selectionEntity) && Registry::HasComponent<UIPanel>(input.selectionEntity))
			{
				UIRect& selRect = Registry::GetComponent<UIRect>(input.selectionEntity);
				UIPanel& selPanel = Registry::GetComponent<UIPanel>(input.selectionEntity);

				if (focusedEntity == id && input.HasSelection() && !input.text.Empty())
				{
					F32 selStartX = GetTextWidthUpToIndex(textComp, input.SelectionStart());
					F32 selEndX = GetTextWidthUpToIndex(textComp, input.SelectionEnd());
					selRect.resolvedPos.x = textRect.resolvedPos.x + selStartX;
					selRect.resolvedSize.x = Math::Max(0.0f, selEndX - selStartX);
					selPanel.color = { 0.25f, 0.48f, 0.85f, 0.45f };
				}
				else
				{
					selRect.resolvedSize.x = 0.0f;
					selPanel.color.a = 0.0f;
				}
			}

			if (focusedEntity == id)
			{
				constexpr F64 blinkRate = 0.53;
				F64 elapsed = Math::Max(0.0, Time::AbsoluteTime() - input.caretBlinkResetTime);
				bool showCaret = fmod(elapsed, blinkRate * 2.0) < blinkRate;
				caretPanel.color.a = showCaret ? 1.0f : 0.0f;
			}
			else
			{
				caretPanel.color.a = 0.0f;
			}
		}
	}

	ComponentView<UISlider, UIRect> sliderView = Registry::View<UISlider, UIRect>();
	for (U32 i = 0; i < sliderView.Size(); ++i)
	{
		U32 id = sliderView.GetEntity(i);
		if (!sliderView.Matches(id) || !Registry::IsAlive(id)) { continue; }

		UISlider& slider = Registry::GetComponent<UISlider>(id);
		UIRect& trackRect = Registry::GetComponent<UIRect>(id);
		if (trackRect.cascadedHidden) { continue; }
		F32 t = slider.Normalized();

		if (slider.fillEntity != U32_MAX && Registry::IsAlive(slider.fillEntity) && Registry::HasComponent<UIRect>(slider.fillEntity))
		{
			UIRect& fillRect = Registry::GetComponent<UIRect>(slider.fillEntity);
			fillRect.resolvedPos = { 0.0f, 0.0f };
			fillRect.resolvedSize = { trackRect.resolvedSize.x * t, trackRect.resolvedSize.y };
		}

		if (slider.knobEntity != U32_MAX && Registry::IsAlive(slider.knobEntity) && Registry::HasComponent<UIRect>(slider.knobEntity))
		{
			UIRect& knobRect = Registry::GetComponent<UIRect>(slider.knobEntity);
			F32 knobW = knobRect.resolvedSize.x;
			F32 knobH = knobRect.resolvedSize.y;
			knobRect.resolvedPos.x = (trackRect.resolvedSize.x * t) - (knobW * 0.5f);
			knobRect.resolvedPos.y = (trackRect.resolvedSize.y - knobH) * 0.5f;
		}
	}

	UpdateCachedTransforms();
}

void UI::ProcessInteractable(U32 id)
{
	UIInteractable& interactable = Registry::GetComponent<UIInteractable>(id);

	bool isCurrentlyHovered = (id == hoveredEntity);
	if (isCurrentlyHovered && !interactable.isHovered)
	{
		interactable.isHovered = true;
		if (interactable.onHoverEnterName.Size()) { UI::TriggerAction(interactable.onHoverEnterName); }
	}
	else if (!isCurrentlyHovered && interactable.isHovered)
	{
		interactable.isHovered = false;
		if (interactable.onHoverExitName.Size()) { UI::TriggerAction(interactable.onHoverExitName); }
	}

	if (id == activeEntity)
	{
		interactable.isPressed = true;

		if (Input::OnButtonUp(ButtonCode::LeftMouse))
		{
			interactable.isPressed = false;

			if (isCurrentlyHovered && interactable.onClickName.Size()) { UI::TriggerAction(interactable.onClickName); }
		}
	}
	else
	{
		interactable.isPressed = false;
	}
}

void UI::ProcessScrollArea(U32 id)
{
	UIScrollArea& scroll = Registry::GetComponent<UIScrollArea>(id);
	const UIRect& rect = Registry::GetComponent<UIRect>(id);

	if (rect.cascadedHidden)
	{
		scroll.isDraggingScrollbar = false;
		scroll.isHoveringScrollbar = false;
		return;
	}

	bool isHovered = false;
	U32 searchId = hoveredEntity;
	while (searchId != U32_MAX)
	{
		if (searchId == id) { isHovered = true; break; }
		if (Registry::GetSet<UIHierarchy>().Has(searchId))
		{
			searchId = Registry::GetComponent<UIHierarchy>(searchId).parent.Id();
		}
		else { break; }
	}

	const F32 visibleH = rect.resolvedSize.y;
	const F32 scrollSpan = scroll.contentHeight - visibleH;
	const bool hasScrollbar = scroll.showScrollbar && (scrollSpan > 1.0f);

	const Vector2 mousePos = Input::MousePosition();
	const Vector2& absPos = rect.cachedAbsPos;
	const F32 barW = UIScrollArea::ScrollbarWidth;
	const F32 barMargin = UIScrollArea::ScrollbarMargin;
	const F32 trackX = absPos.x + rect.resolvedSize.x - barW - barMargin;
	const F32 trackY = absPos.y + barMargin;
	const F32 trackH = Math::Max(1.0f, rect.resolvedSize.y - barMargin * 2.0f);
	const F32 thumbH = hasScrollbar ? Math::Clamp(trackH * (visibleH / scroll.contentHeight), 24.0f, trackH) : trackH;
	const F32 trackTravel = Math::Max(1.0f, trackH - thumbH);

	const F32 frac = hasScrollbar ? Math::Clamp((scroll.padding - scroll.scrollOffset.y) / scrollSpan, 0.0f, 1.0f) : 0.0f;
	const F32 thumbY = trackY + frac * trackTravel;

	const bool overTrack = hasScrollbar && isHovered &&
		mousePos.x >= (trackX - 3.0f) && mousePos.x <= (trackX + barW + 3.0f) &&
		mousePos.y >= trackY && mousePos.y <= (trackY + trackH);
	scroll.isHoveringScrollbar = overTrack;

	if (overTrack && Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		scroll.isDraggingScrollbar = true;
		// Consume click so underlying widgets don't also activate
		activeEntity = U32_MAX;

		if (mousePos.y >= thumbY && mousePos.y <= (thumbY + thumbH))
		{
			scroll.dragStartMouseY = mousePos.y;
			scroll.dragStartScrollY = scroll.scrollOffset.y;
		}
		else
		{
			// Clicked on track: jump thumb center to cursor and start dragging
			const F32 newFrac = Math::Clamp((mousePos.y - trackY - thumbH * 0.5f) / trackTravel, 0.0f, 1.0f);
			scroll.scrollOffset.y = scroll.padding - newFrac * scrollSpan;
			scroll.dragStartMouseY = mousePos.y;
			scroll.dragStartScrollY = scroll.scrollOffset.y;
		}
	}

	if (scroll.isDraggingScrollbar)
	{
		if (Input::ButtonDown(ButtonCode::LeftMouse) && hasScrollbar)
		{
			const F32 deltaY = mousePos.y - scroll.dragStartMouseY;
			const F32 minScrollY = visibleH - scroll.contentHeight - scroll.padding;
			scroll.scrollOffset.y = Math::Clamp(scroll.dragStartScrollY - (deltaY / trackTravel) * scrollSpan, minScrollY, scroll.padding);
		}
		else
		{
			scroll.isDraggingScrollbar = false;
		}
	}

	if (isHovered && !scroll.isDraggingScrollbar)
	{
		F32 wheelDelta = (F32)Input::MouseWheelDelta();
		if (wheelDelta != 0.0f)
		{
			scroll.scrollOffset.y += wheelDelta * scroll.scrollSpeed;
		}
	}
}


void UI::ProcessResizable(U32 id)
{
	UIResizable& resizable = Registry::GetComponent<UIResizable>(id);
	UIRect& rect = Registry::GetComponent<UIRect>(id);
	if (rect.cascadedHidden) { return; }
	Vector2 pos = rect.cachedAbsPos;
	Vector2 mousePos = Input::MousePosition();

	bool isInside = (id == hoveredEntity || id == activeEntity);
	if (!isInside) { return; }

	bool onRightEdge = (mousePos.x > (pos.x + rect.resolvedSize.x - resizable.edgeThickness)) && isInside;
	bool onLeftEdge = (mousePos.x < (pos.x + resizable.edgeThickness)) && isInside;
	bool onBottomEdge = (mousePos.y > (pos.y + rect.resolvedSize.y - resizable.edgeThickness)) && isInside;
	bool onTopEdge = (mousePos.y < (pos.y + resizable.edgeThickness)) && isInside;

	if (Input::OnButtonDown(ButtonCode::LeftMouse) && (onRightEdge || onLeftEdge || onBottomEdge || onTopEdge))
	{
		resizable.isDragging = true;
		resizable.draggingRight = onRightEdge;
		resizable.draggingLeft = onLeftEdge;
		resizable.draggingBottom = onBottomEdge;
		resizable.draggingTop = onTopEdge;
	}

	HandleCursor(resizable, onRightEdge, onLeftEdge, onBottomEdge, onTopEdge);

	if (resizable.isDragging)
	{
		Vector2 delta = Input::MouseDelta();

		if (resizable.draggingRight)
		{
			rect.resolvedSize.x += delta.x;
		}

		if (resizable.draggingLeft)
		{
			F32 limitDelta = Math::Min(delta.x, rect.resolvedSize.x - resizable.minSize.x);
			rect.resolvedPos.x += limitDelta;
			rect.resolvedSize.x -= limitDelta;
		}

		if (resizable.draggingBottom)
		{
			rect.resolvedSize.y += delta.y;
		}

		if (resizable.draggingTop)
		{
			F32 limitDelta = Math::Min(delta.y, rect.resolvedSize.y - resizable.minSize.y);
			rect.resolvedPos.y += limitDelta;
			rect.resolvedSize.y -= limitDelta;
		}

		rect.resolvedSize = Math::Clamp(rect.resolvedSize, resizable.minSize, resizable.maxSize);

		Vector2 pSize = GetParentSize(id);
		Vector2 vpOrigin{}, vp{};
		GetViewportBoundsForEntity(id, vpOrigin, vp);
		F32 dpi = (F32)Settings::Dpi();

		F32 mT = UI::ResolveUIValue(rect.marginTop, pSize.y, pSize, vp, dpi, RootFontSize);
		F32 mR = UI::ResolveUIValue(rect.marginRight, pSize.x, pSize, vp, dpi, RootFontSize);
		F32 mB = UI::ResolveUIValue(rect.marginBottom, pSize.y, pSize, vp, dpi, RootFontSize);
		F32 mL = UI::ResolveUIValue(rect.marginLeft, pSize.x, pSize, vp, dpi, RootFontSize);

		Vector2 effectivePSize = {
			std::max(0.0f, pSize.x - (mL + UI::ResolveUIValue(rect.marginRight, pSize.x, pSize, vp, dpi, RootFontSize))),
			std::max(0.0f, pSize.y - (mT + UI::ResolveUIValue(rect.marginBottom, pSize.y, pSize, vp, dpi, RootFontSize)))
		};

		SetUIValueFromPixels(rect.size.x, rect.resolvedSize.x + mR + mL, pSize.x, pSize, vp, dpi, RootFontSize);
		SetUIValueFromPixels(rect.size.y, rect.resolvedSize.y + mT + mB, pSize.y, pSize, vp, dpi, RootFontSize);
		SetUIValueFromPixels(rect.pos.x, rect.resolvedPos.x - mL, pSize.x, pSize, vp, dpi, RootFontSize);
		SetUIValueFromPixels(rect.pos.y, rect.resolvedPos.y - mT, pSize.y, pSize, vp, dpi, RootFontSize);

		if (Input::OnButtonUp(ButtonCode::LeftMouse))
		{
			resizable.isDragging = false;
		}
	}
}

void UI::ProcessWindow(U32 id)
{
	UIWindow& window = Registry::GetComponent<UIWindow>(id);
	UIRect& rect = Registry::GetComponent<UIRect>(id);
	if (rect.cascadedHidden) { return; }
	Vector2 pos = rect.cachedAbsPos;
	Vector2 mousePos = Input::MousePosition();

	F32 resizeOffset = 0.0f;
	if (Registry::HasComponent<UIResizable>(id))
	{
		resizeOffset = Registry::GetComponent<UIResizable>(id).edgeThickness;
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse) && activeEntity == id)
	{
		if (mousePos.y >= pos.y + resizeOffset && mousePos.y <= pos.y + window.titleBarHeight &&
			mousePos.x >= pos.x + resizeOffset && mousePos.x <= pos.x + rect.resolvedSize.x - resizeOffset)
		{
			window.isDragging = true;
			window.dragOffset = mousePos - rect.resolvedPos;
		}
	}

	if (window.isDragging)
	{
		Vector2 newPixelPos = mousePos - window.dragOffset;

		Vector2 pSize = GetParentSize(id);
		Vector2 vpOrigin{}, vp{};
		GetViewportBoundsForEntity(id, vpOrigin, vp);
		F32 dpi = (F32)Settings::Dpi();

		F32 mL = UI::ResolveUIValue(rect.marginLeft, pSize.x, pSize, vp, dpi, RootFontSize);
		F32 mT = UI::ResolveUIValue(rect.marginTop, pSize.y, pSize, vp, dpi, RootFontSize);

		Vector2 effectivePSize = {
			std::max(0.0f, pSize.x - (mL + UI::ResolveUIValue(rect.marginRight, pSize.x, pSize, vp, dpi, RootFontSize))),
			std::max(0.0f, pSize.y - (mT + UI::ResolveUIValue(rect.marginBottom, pSize.y, pSize, vp, dpi, RootFontSize)))
		};

		SetUIValueFromPixels(rect.pos.x, newPixelPos.x - mL, pSize.x, pSize, vp, dpi, RootFontSize);
		SetUIValueFromPixels(rect.pos.y, newPixelPos.y - mT, pSize.y, pSize, vp, dpi, RootFontSize);

		rect.resolvedPos = newPixelPos;

		if (Input::OnButtonUp(ButtonCode::LeftMouse))
		{
			window.isDragging = false;
		}
	}
}

void UI::HandleCursor(const UIResizable& resizable, bool onRightEdge, bool onLeftEdge, bool onBottomEdge, bool onTopEdge)
{
	cursorChanged |= resizable.isDragging || onRightEdge || onLeftEdge || onBottomEdge || onTopEdge;

	if (resizable.isDragging)
	{
		if (resizable.draggingRight)
		{
			if (resizable.draggingTop)
			{
				Platform::SetCursorType(CursorType::ResizeNESW);
			}
			else if (resizable.draggingBottom)
			{
				Platform::SetCursorType(CursorType::ResizeNWSE);
			}
			else
			{
				Platform::SetCursorType(CursorType::ResizeEW);
			}
		}
		else if (resizable.draggingLeft)
		{
			if (resizable.draggingTop)
			{
				Platform::SetCursorType(CursorType::ResizeNWSE);
			}
			else if (resizable.draggingBottom)
			{
				Platform::SetCursorType(CursorType::ResizeNESW);
			}
			else
			{
				Platform::SetCursorType(CursorType::ResizeEW);
			}
		}
		else if (resizable.draggingBottom)
		{
			Platform::SetCursorType(CursorType::ResizeNS);
		}
		else if (resizable.draggingTop)
		{
			Platform::SetCursorType(CursorType::ResizeNS);
		}
	}
	else
	{
		if (onRightEdge)
		{
			if (onTopEdge)
			{
				Platform::SetCursorType(CursorType::ResizeNESW);
			}
			else if (onBottomEdge)
			{
				Platform::SetCursorType(CursorType::ResizeNWSE);
			}
			else
			{
				Platform::SetCursorType(CursorType::ResizeEW);
			}
		}
		else if (onLeftEdge)
		{
			if (onTopEdge)
			{
				Platform::SetCursorType(CursorType::ResizeNWSE);
			}
			else if (onBottomEdge)
			{
				Platform::SetCursorType(CursorType::ResizeNESW);
			}
			else
			{
				Platform::SetCursorType(CursorType::ResizeEW);
			}
		}
		else if (onBottomEdge)
		{
			Platform::SetCursorType(CursorType::ResizeNS);
		}
		else if (onTopEdge)
		{
			Platform::SetCursorType(CursorType::ResizeNS);
		}
	}
}


Vector2 UI::GetAbsoluteUIPosition(U32 entityId)
{
	if (entityId == U32_MAX || !Registry::IsAlive(entityId) || !Registry::HasComponent<UIRect>(entityId))
	{
		return { 0.0f, 0.0f };
	}

	UIRect& currentRect = Registry::GetComponent<UIRect>(entityId);

	bool isRoot = true;
	Entity parent = {};

	if (Registry::GetSet<UIHierarchy>().Has(entityId))
	{
		parent = Registry::GetComponent<UIHierarchy>(entityId).parent;
		if (parent.Id() != U32_MAX && parent.Id() != entityId &&
			Registry::IsAlive(parent.Id()) && Registry::HasComponent<UIRect>(parent.Id()))
		{
			isRoot = false;
		}
	}

	if (isRoot)
	{
		Vector2 vpOrigin{}, vpSize{};
		GetViewportBoundsForEntity(entityId, vpOrigin, vpSize);
		Vector2 anchorPixelOffset = vpSize * currentRect.anchor;

		return vpOrigin + anchorPixelOffset + currentRect.resolvedPos;
	}

	Vector2 parentAbsPos = GetAbsoluteUIPosition(parent.Id());
	UIRect& parentRect = Registry::GetComponent<UIRect>(parent.Id());

	Vector2 anchorPixelOffset = parentRect.resolvedSize * currentRect.anchor;

	return parentAbsPos + anchorPixelOffset + currentRect.resolvedPos;
}

Scissor UI::GetAbsoluteScissor(U32 entityId)
{
	Vector2 winSize = WindowSize();
	Vector2 vpOrigin{ 0.0f, 0.0f };
	Vector2 vpSize = winSize;
	if (!GetViewportBoundsForEntity(entityId, vpOrigin, vpSize))
	{
		return Scissor{ { 0, 0 }, { 0, 0 } };
	}

	F32 minX = Math::Max(0.0f, vpOrigin.x);
	F32 minY = Math::Max(0.0f, vpOrigin.y);
	F32 maxX = Math::Min(winSize.x, vpOrigin.x + vpSize.x);
	F32 maxY = Math::Min(winSize.y, vpOrigin.y + vpSize.y);

	U32 currentId = entityId;
	U32 depthGuard = 0;
	while (currentId != U32_MAX && Registry::IsAlive(currentId) && depthGuard < 64u)
	{
		++depthGuard;
		if (Registry::HasComponent<UIClipMask>(currentId) && Registry::HasComponent<UIRect>(currentId))
		{
			UIRect& rect = Registry::GetComponent<UIRect>(currentId);
			Vector2 pos = UI::GetAbsoluteUIPosition(currentId);
			Vector2 size = rect.resolvedSize;

			minX = Math::Max(minX, pos.x);
			minY = Math::Max(minY, pos.y);
			maxX = Math::Min(maxX, pos.x + size.x);
			maxY = Math::Min(maxY, pos.y + size.y);
		}

		if (Registry::GetSet<UIHierarchy>().Has(currentId))
		{
			currentId = Registry::GetComponent<UIHierarchy>(currentId).parent.Id();
		}
		else { break; }
	}

	if (minX >= maxX || minY >= maxY)
	{
		return Scissor{ { 0, 0 }, { 0, 0 } };
	}

	return Scissor{
		{ (U32)(maxX - minX), (U32)(maxY - minY) },
		{ (I32)minX, (I32)minY }
	};
}


Vector2 UI::GetParentSize(U32 id)
{
	if (Registry::GetSet<UIHierarchy>().Has(id))
	{
		Entity parent = Registry::GetComponent<UIHierarchy>(id).parent;
		if (parent.Id() != U32_MAX && Registry::IsAlive(parent.Id()) && Registry::HasComponent<UIRect>(parent.Id()))
		{
			return Registry::GetComponent<UIRect>(parent.Id()).resolvedSize;
		}
	}

	Vector2 vpOrigin{}, vpSize{};
	GetViewportBoundsForEntity(id, vpOrigin, vpSize);
	return vpSize;
};

F32 UI::ResolveUIValue(const UIValue& val, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize)
{
	static constexpr F32 InchToCm = 0.3937007874f;
	static constexpr F32 InchToMm = 0.03937007874f;

	switch (val.unit)
	{
	case UIUnit::Pixel: { return val.value; }
	case UIUnit::Percent: { return val.value * 0.01f * parentAxis; }
	case UIUnit::ParentWidth: { return val.value * 0.01f * parentSize.x; }
	case UIUnit::ParentHeight: { return val.value * 0.01f * parentSize.y; }
	case UIUnit::ParentMin: { return val.value * 0.01f * (parentSize.x < parentSize.y ? parentSize.x : parentSize.y); }
	case UIUnit::ParentMax: { return val.value * 0.01f * (parentSize.x > parentSize.y ? parentSize.x : parentSize.y); }
	case UIUnit::ViewportWidth: { return val.value * 0.01f * viewportSize.x; }
	case UIUnit::ViewportHeight: { return val.value * 0.01f * viewportSize.y; }
	case UIUnit::ViewportMin: { return val.value * 0.01f * (viewportSize.x < viewportSize.y ? viewportSize.x : viewportSize.y); }
	case UIUnit::ViewportMax: { return val.value * 0.01f * (viewportSize.x > viewportSize.y ? viewportSize.x : viewportSize.y); }
	case UIUnit::Inch: { return val.value * dpi; }
	case UIUnit::Centimeters: { return val.value * dpi * InchToCm; }
	case UIUnit::Millimeters: { return val.value * dpi * InchToMm; }
	case UIUnit::Em: { return val.value * parentFontSize; }
	case UIUnit::Rem: { return val.value * RootFontSize; }
	}

	return val.value;
}

void UI::SetUIValueFromPixels(UIValue& val, F32 targetPixels, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize)
{
	static constexpr F32 CmToInch = 2.54f;
	static constexpr F32 MmToInch = 25.4f;

	switch (val.unit)
	{
	case UIUnit::Pixel: { val.value = targetPixels; } break;
	case UIUnit::Percent: { val.value = parentAxis > 0.0f ? targetPixels / parentAxis * 100.0f : 0.0f; } break;
	case UIUnit::ParentWidth: { val.value = parentSize.x > 0.0f ? targetPixels / parentSize.x * 100.0f : 0.0f; } break;
	case UIUnit::ParentHeight: { val.value = parentSize.y > 0.0f ? targetPixels / parentSize.y * 100.0f : 0.0f; } break;
	case UIUnit::ParentMin: {
		F32 axis = (parentSize.x < parentSize.y ? parentSize.x : parentSize.y);
		val.value = axis > 0.0f ? targetPixels / axis * 100.0f : 0.0f;
	} break;
	case UIUnit::ParentMax: {
		F32 axis = (parentSize.x > parentSize.y ? parentSize.x : parentSize.y);
		val.value = axis > 0.0f ? targetPixels / axis * 100.0f : 0.0f;
	} break;
	case UIUnit::ViewportWidth: { val.value = viewportSize.x > 0.0f ? targetPixels / viewportSize.x * 100.0f : 0.0f; } break;
	case UIUnit::ViewportHeight: { val.value = viewportSize.y > 0.0f ? targetPixels / viewportSize.y * 100.0f : 0.0f; } break;
	case UIUnit::ViewportMin: {
		F32 axis = (viewportSize.x < viewportSize.y ? viewportSize.x : viewportSize.y);
		val.value = axis > 0.0f ? targetPixels / axis * 100.0f : 0.0f;
	} break;
	case UIUnit::ViewportMax: {
		F32 axis = (viewportSize.x > viewportSize.y ? viewportSize.x : viewportSize.y);
		val.value = axis > 0.0f ? targetPixels / axis * 100.0f : 0.0f;
	} break;
	case UIUnit::Inch: { val.value = dpi > 0.0f ? targetPixels / dpi : 0.0f; } break;
	case UIUnit::Centimeters: { val.value = dpi > 0.0f ? targetPixels / dpi * CmToInch : 0.0f; } break;
	case UIUnit::Millimeters: { val.value = dpi > 0.0f ? targetPixels / dpi * MmToInch : 0.0f; } break;
	case UIUnit::Em: { val.value = parentFontSize > 0.0f ? targetPixels / parentFontSize : 0.0f; } break;
	case UIUnit::Rem: { val.value = RootFontSize > 0.0f ? targetPixels / RootFontSize : 0.0f; } break;
	}
}

