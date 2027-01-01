#include "UI.hpp"

#include "Nihility.hpp"
#include "Platform/Platform.hpp"
#include "Platform/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Font.hpp"
#include "Rendering/VulkanInclude.hpp"
#include "vma/vk_mem_alloc.h"
#include "enkiTS/TaskScheduler.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>


static bool IsWordChar(C c)
{
	U8 uc = static_cast<U8>(c);
	return std::isalnum(uc) != 0 || c == '_';
}


static U32 FindPrevWordBoundary(const String& s, U32 pos)
{
	if (pos == 0) { return 0; }
	U32 i = Math::Min(pos, (U32)s.Length());
	while (i > 0 && s[i - 1] == ' ') { --i; }
	if (i == 0) { return 0; }
	bool word = IsWordChar(s[i - 1]);
	while (i > 0 && s[i - 1] != ' ' && IsWordChar(s[i - 1]) == word) { --i; }
	return i;
}

static U32 FindNextWordBoundary(const String& s, U32 pos)
{
	U32 len = (U32)s.Length();
	U32 i = Math::Min(pos, len);
	if (i >= len) { return len; }
	if (s[i] == ' ')
	{
		while (i < len && s[i] == ' ') { ++i; }
	}
	else
	{
		bool word = IsWordChar(s[i]);
		while (i < len && s[i] != ' ' && IsWordChar(s[i]) == word) { ++i; }
		while (i < len && s[i] == ' ') { ++i; }
	}
	return i;
}


static bool AcceptsCharacter(const UITextInput& input, C c)
{
	if (!UI::IsPrintableAscii(c)) { return false; }

	switch (input.type)
	{
	case UITextInput::InputType::Text:
		return true;

	case UITextInput::InputType::Integer:
	{
		if (c >= '0' && c <= '9') { return true; }
		if (c != '-') { return false; }
		U32 insertPos = input.HasSelection() ? input.SelectionStart() : input.caretIndex;
		if (insertPos != 0) { return false; }
		U32 selStart = input.SelectionStart();
		U32 selEnd = input.SelectionEnd();
		for (U32 i = 0; i < (U32)input.text.Length(); ++i)
		{
			if (input.HasSelection() && i >= selStart && i < selEnd) { continue; }
			if (input.text[i] == '-') { return false; }
		}
		return true;
	}

	case UITextInput::InputType::Float:
	{
		if (c >= '0' && c <= '9') { return true; }
		U32 selStart = input.SelectionStart();
		U32 selEnd = input.SelectionEnd();
		U32 insertPos = input.HasSelection() ? selStart : input.caretIndex;
		if (c == '-')
		{
			if (insertPos != 0) { return false; }
			for (U32 i = 0; i < (U32)input.text.Length(); ++i)
			{
				if (input.HasSelection() && i >= selStart && i < selEnd) { continue; }
				if (input.text[i] == '-') { return false; }
			}
			return true;
		}
		if (c == '.')
		{
			for (U32 i = 0; i < (U32)input.text.Length(); ++i)
			{
				if (input.HasSelection() && i >= selStart && i < selEnd) { continue; }
				if (input.text[i] == '.') { return false; }
			}
			return true;
		}
		return false;
	}
	}

	return false;
}

static bool DeleteSelectedText(UITextInput& input)
{
	if (!input.HasSelection()) { return false; }
	U32 start = Math::Min(input.SelectionStart(), (U32)input.text.Length());
	U32 end = Math::Min(input.SelectionEnd(), (U32)input.text.Length());
	if (end > start)
	{
		input.text.Erase(start, end - start);
	}
	input.caretIndex = start;
	input.selectionAnchor = start;
	return true;
}

void UI::ProcessTextInput(U32 id)
{
	UITextInput& input = Registry::GetComponent<UITextInput>(id);
	if (input.textEntity == U32_MAX || !Registry::IsAlive(input.textEntity) || !Registry::HasComponent<UIText>(input.textEntity))
	{
		return;
	}

	UIText& text = Registry::GetComponent<UIText>(input.textEntity);

	const bool isNumeric = (input.type == UITextInput::InputType::Float || input.type == UITextInput::InputType::Integer);
	const bool wasFocused = input.isFocused;
	input.isFocused = (id == focusedEntity);

	if (input.isDraggingValue)
	{
		cursorChanged = true;
		Platform::SetCursorType(CursorType::ResizeEW);
	}
	else if (id == hoveredEntity)
	{
		cursorChanged = true;
		Platform::SetCursorType((isNumeric && !wasFocused) ? CursorType::ResizeEW : CursorType::IBeam);
	}

	auto ResetBlink = [&]()
	{
		input.caretBlinkResetTime = Time::AbsoluteTime();
	};

	auto ComputeLocalMouseX = [&](const Vector2& mousePos) -> F32
	{
		Vector2 rootAbsPos = GetAbsoluteUIPosition(id);
		return Math::Max(0.0f, (mousePos.x - (rootAbsPos.x + UITextInput::LeftPadding)) + input.scrollOffset);
	};

	if (input.isFocused && !wasFocused)
	{
		Input::GetAndClearTextInputQueue();
		ResetBlink();
	}

	if (!input.isFocused)
	{
		input.isSelecting = false;
		if (wasFocused) { input.ClearSelection(); }
	}

	bool textChanged = false;
	bool dragSubmitted = false;

	if (input.isFocused && Input::OnButtonDown(ButtonCode::LeftMouse))
	{
		Vector2 mousePos = Input::MousePosition();
		F32 localMouseX = ComputeLocalMouseX(mousePos);

		text.text = input.text;
		text.wrappedText = input.text;
		U32 clickedIndex = CalculateCursorIndexFromMouse(text, localMouseX);

		if (isNumeric && !wasFocused)
		{
			input.isPendingDrag = true;
			input.isDraggingValue = false;
			input.dragStartMouseX = mousePos.x;
			char* endPtr = nullptr;
			F64 parsed = std::strtod(input.text.CStr(), &endPtr);
			input.dragStartValue = (endPtr && endPtr != input.text.CStr()) ? parsed : 0.0;
			input.caretIndex = clickedIndex;
			input.selectionAnchor = clickedIndex;
			input.isSelecting = false;
		}
		else if (Input::OnButtonDoubleClick(ButtonCode::LeftMouse) && !input.text.Empty())
		{
			U32 len = (U32)input.text.Length();
			U32 probe = Math::Min(clickedIndex, len - 1);
			if (input.text[probe] == ' ')
			{
				U32 s = probe;
				while (s > 0 && input.text[s - 1] == ' ') { --s; }
				U32 e = probe + 1;
				while (e < len && input.text[e] == ' ') { ++e; }
				input.selectionAnchor = s;
				input.caretIndex = e;
			}
			else
			{
				bool word = IsWordChar(input.text[probe]);
				U32 s = probe;
				while (s > 0 && input.text[s - 1] != ' ' && IsWordChar(input.text[s - 1]) == word) { --s; }
				U32 e = probe + 1;
				while (e < len && input.text[e] != ' ' && IsWordChar(input.text[e]) == word) { ++e; }
				input.selectionAnchor = s;
				input.caretIndex = e;
			}
			input.isSelecting = false;
		}
		else
		{
			input.caretIndex = clickedIndex;
			if (!Input::ShiftDown() || !wasFocused)
			{
				input.selectionAnchor = clickedIndex;
			}
			input.isSelecting = true;
		}

		ResetBlink();
	}
	else if (input.isPendingDrag && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		const F32 mouseX = Input::MousePosition().x;
		const F32 dx = mouseX - input.dragStartMouseX;
		if (std::abs(dx) >= 4.0f)
		{
			input.isPendingDrag = false;
			input.isDraggingValue = true;
			input.isSelecting = false;
			input.ClearSelection();
			if (focusedEntity == id) { focusedEntity = U32_MAX; }
			input.isFocused = false;
			cursorChanged = true;
			Platform::SetCursorType(CursorType::ResizeEW);
		}
	}

	if (input.isDraggingValue && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		const F32 mouseX = Input::MousePosition().x;
		const F32 frameDx = mouseX - input.dragStartMouseX;
		input.dragStartMouseX = mouseX;

		if (frameDx != 0.0f)
		{
			F32 speed = (input.dragSpeed > 0.0f)
				? input.dragSpeed
				: ((input.type == UITextInput::InputType::Integer) ? 0.25f : 0.1f);
			if (Input::ShiftDown()) { speed *= 10.0f; }
			else if (Input::CtrlDown()) { speed *= 0.1f; }

			input.dragStartValue += static_cast<F64>(frameDx) * static_cast<F64>(speed);
			const F64 newVal = input.dragStartValue;
			String formatted;
			if (input.type == UITextInput::InputType::Integer)
			{
				const I64 rounded = static_cast<I64>(std::llround(newVal));
				formatted = String(FORMAT, rounded);
			}
			else
			{
				F64 cleanVal = (std::abs(newVal) < 0.005) ? 0.0 : newVal;
				char buf[64]{};
				std::snprintf(buf, sizeof(buf), "%.2f", cleanVal);
				formatted = buf;
			}

			if (formatted != input.text)
			{
				input.text = Move(formatted);
				input.caretIndex = (U32)input.text.Length();
				input.selectionAnchor = input.caretIndex;
				input.scrollOffset = 0.0f;
				textChanged = true;
			}
		}
	}
	else if (input.isFocused && input.isSelecting && Input::ButtonDown(ButtonCode::LeftMouse))
	{
		Vector2 mousePos = Input::MousePosition();
		Vector2 rootAbsPos = GetAbsoluteUIPosition(id);
		const UIRect& rootRect = Registry::GetComponent<UIRect>(id);

		F32 leftEdge = rootAbsPos.x + UITextInput::LeftPadding;
		F32 rightEdge = rootAbsPos.x + rootRect.resolvedSize.x - UITextInput::RightPadding;
		constexpr F32 AutoScrollSpeed = 300.0f;
		F32 dt = (F32)Time::UnscaledDeltaTime();

		if (mousePos.x < leftEdge)
		{
			input.scrollOffset = Math::Max(0.0f, input.scrollOffset - AutoScrollSpeed * dt);
		}
		else if (mousePos.x > rightEdge)
		{
			input.scrollOffset += AutoScrollSpeed * dt;
		}

		text.text = input.text;
		text.wrappedText = input.text;
		U32 dragIndex = CalculateCursorIndexFromMouse(text, ComputeLocalMouseX(mousePos));
		if (dragIndex != input.caretIndex)
		{
			input.caretIndex = dragIndex;
			ResetBlink();
		}
	}

	if (Input::OnButtonUp(ButtonCode::LeftMouse) || !Input::ButtonDown(ButtonCode::LeftMouse))
	{
		if (input.isDraggingValue)
		{
			dragSubmitted = true;
		}
		input.isSelecting = false;
		input.isPendingDrag = false;
		input.isDraggingValue = false;
	}

	if (input.isFocused)
	{
		const bool shift = Input::ShiftDown();
		const bool ctrl = Input::CtrlDown();
		bool unfocusedThisFrame = false;

		if (Input::OnButtonDown(ButtonCode::Escape))
		{
			focusedEntity = U32_MAX;
			input.isFocused = false;
			input.isSelecting = false;
			input.ClearSelection();
			unfocusedThisFrame = true;
		}
		else if (Input::OnButtonDown(ButtonCode::Return))
		{
			String submitAction = input.onSubmitName;
			focusedEntity = U32_MAX;
			input.isFocused = false;
			input.isSelecting = false;
			input.ClearSelection();
			unfocusedThisFrame = true;
			if (!submitAction.Empty()) { UI::TriggerAction(submitAction); }
		}
		else if (Input::OnButtonDown(ButtonCode::Tab))
		{
			ComponentView<UITextInput, UIRect> allInputs = Registry::View<UITextInput, UIRect>();
			Vector<U32> visibleInputs;
			for (U32 i = 0; i < allInputs.Size(); ++i)
			{
				U32 candidate = allInputs.GetEntity(i);
				if (!allInputs.Matches(candidate) || !Registry::IsAlive(candidate)) { continue; }
				const UIRect& cRect = Registry::GetComponent<UIRect>(candidate);
				if (!cRect.cascadedHidden) { visibleInputs.Push(candidate); }
			}

			if (visibleInputs.Size() > 1)
			{
				U64 idx = visibleInputs.Find(id);
				if (idx != U64_MAX)
				{
					U64 nextIdx = shift
						? (idx + visibleInputs.Size() - 1) % visibleInputs.Size()
						: (idx + 1) % visibleInputs.Size();
					U32 nextId = visibleInputs[nextIdx];
					focusedEntity = nextId;
					input.isFocused = false;
					input.isSelecting = false;
					input.ClearSelection();
					UITextInput& nextInput = Registry::GetComponent<UITextInput>(nextId);
					nextInput.selectionAnchor = 0;
					nextInput.caretIndex = (U32)nextInput.text.Length();
					nextInput.caretBlinkResetTime = Time::AbsoluteTime();
					unfocusedThisFrame = true;
				}
			}
		}

		if (!unfocusedThisFrame)
		{
			if (ctrl && Input::OnButtonDown(ButtonCode::A))
			{
				input.selectionAnchor = 0;
				input.caretIndex = (U32)input.text.Length();
				ResetBlink();
			}
			else if (ctrl && Input::OnButtonDown(ButtonCode::C))
			{
				if (input.HasSelection())
				{
					U32 start = input.SelectionStart();
					U32 len = input.SelectionEnd() - start;
					Platform::SetClipboardText(StringView(input.text.Data() + start, len));
				}
			}
			else if (ctrl && Input::OnButtonDown(ButtonCode::X))
			{
				if (input.HasSelection())
				{
					U32 start = input.SelectionStart();
					U32 len = input.SelectionEnd() - start;
					Platform::SetClipboardText(StringView(input.text.Data() + start, len));
					DeleteSelectedText(input);
					textChanged = true;
					ResetBlink();
				}
			}
			else if (ctrl && Input::OnButtonDown(ButtonCode::V))
			{
				String pasted = Platform::GetClipboardText();
				if (!pasted.Empty())
				{
					if (input.HasSelection())
					{
						DeleteSelectedText(input);
						textChanged = true;
					}
					for (C c : pasted)
					{
						if (c == '\r' || c == '\n') { break; }
						if (input.text.Length() < UITextInput::MaxLength && AcceptsCharacter(input, c))
						{
							input.text.Insert(input.caretIndex, c);
							++input.caretIndex;
							input.selectionAnchor = input.caretIndex;
							textChanged = true;
						}
					}
					ResetBlink();
				}
			}

			Vector<C> charQueue = Input::GetAndClearTextInputQueue();
			if (!ctrl)
			{
				for (C c : charQueue)
				{
					if (AcceptsCharacter(input, c))
					{
						if (input.HasSelection()) { DeleteSelectedText(input); }
						if (input.text.Length() < UITextInput::MaxLength)
						{
							input.text.Insert(input.caretIndex, c);
							++input.caretIndex;
							input.selectionAnchor = input.caretIndex;
							textChanged = true;
							ResetBlink();
						}
					}
				}
			}

			if (Input::OnButtonDown(ButtonCode::Back) || Input::OnButtonRepeat(ButtonCode::Back))
			{
				if (input.HasSelection())
				{
					DeleteSelectedText(input);
					textChanged = true;
				}
				else if (input.caretIndex > 0)
				{
					U32 target = ctrl ? FindPrevWordBoundary(input.text, input.caretIndex) : (input.caretIndex - 1);
					input.text.Erase(target, input.caretIndex - target);
					input.caretIndex = target;
					input.selectionAnchor = target;
					textChanged = true;
				}
				ResetBlink();
			}

			if (Input::OnButtonDown(ButtonCode::Delete) || Input::OnButtonRepeat(ButtonCode::Delete))
			{
				if (input.HasSelection())
				{
					DeleteSelectedText(input);
					textChanged = true;
				}
				else if (input.caretIndex < input.text.Length())
				{
					U32 target = ctrl ? FindNextWordBoundary(input.text, input.caretIndex) : (input.caretIndex + 1);
					input.text.Erase(input.caretIndex, target - input.caretIndex);
					input.selectionAnchor = input.caretIndex;
					textChanged = true;
				}
				ResetBlink();
			}

			if (Input::OnButtonDown(ButtonCode::Left) || Input::OnButtonRepeat(ButtonCode::Left))
			{
				if (!shift && input.HasSelection())
				{
					input.caretIndex = input.SelectionStart();
					input.ClearSelection();
				}
				else if (input.caretIndex > 0)
				{
					input.caretIndex = ctrl ? FindPrevWordBoundary(input.text, input.caretIndex) : (input.caretIndex - 1);
					if (!shift) { input.ClearSelection(); }
				}
				ResetBlink();
			}

			if (Input::OnButtonDown(ButtonCode::Right) || Input::OnButtonRepeat(ButtonCode::Right))
			{
				if (!shift && input.HasSelection())
				{
					input.caretIndex = input.SelectionEnd();
					input.ClearSelection();
				}
				else if (input.caretIndex < input.text.Length())
				{
					input.caretIndex = ctrl ? FindNextWordBoundary(input.text, input.caretIndex) : (input.caretIndex + 1);
					if (!shift) { input.ClearSelection(); }
				}
				ResetBlink();
			}

			if (Input::OnButtonDown(ButtonCode::Home))
			{
				input.caretIndex = 0;
				if (!shift) { input.ClearSelection(); }
				ResetBlink();
			}

			if (Input::OnButtonDown(ButtonCode::End))
			{
				input.caretIndex = (U32)input.text.Length();
				if (!shift) { input.ClearSelection(); }
				ResetBlink();
			}
		}

		Input::ConsumeInput();
	}

	if (input.text.Empty())
	{
		text.text = input.hintText;
		text.wrappedText = input.hintText;
		text.color = { 0.35f, 0.35f, 0.35f, 1.0f };
	}
	else
	{
		text.text = input.text;
		text.wrappedText = input.text;
		text.color = { 1.0f, 1.0f, 1.0f, 1.0f };
	}

	String changeAction = textChanged ? input.onChangeName : String{};
	String submitAction = dragSubmitted ? input.onSubmitName : String{};

	if (!changeAction.Empty())
	{
		UI::TriggerAction(changeAction);
	}
	if (!submitAction.Empty())
	{
		UI::TriggerAction(submitAction);
	}
}

void UI::ProcessCheckbox(U32 id)
{
	UICheckbox& checkbox = Registry::GetComponent<UICheckbox>(id);

	if (id == hoveredEntity)
	{
		cursorChanged = true;
		Platform::SetCursorType(CursorType::Hand);
	}

	if (id == activeEntity && Input::OnButtonUp(ButtonCode::LeftMouse) && id == hoveredEntity)
	{
		checkbox.checked = !checkbox.checked;

		if (Registry::HasComponent<UIPanel>(id))
		{
			Registry::GetComponent<UIPanel>(id).color = checkbox.checked ? checkbox.checkedColor : checkbox.uncheckedColor;
		}
		if (checkbox.checkMarkEntity != U32_MAX && Registry::IsAlive(checkbox.checkMarkEntity) &&
			Registry::HasComponent<UIPanel>(checkbox.checkMarkEntity))
		{
			Registry::GetComponent<UIPanel>(checkbox.checkMarkEntity).color.a = checkbox.checked ? 1.0f : 0.0f;
		}

		if (!checkbox.onToggleName.Empty())
		{
			UI::TriggerAction(checkbox.onToggleName);
		}
	}
}

void UI::ProcessSlider(U32 id)
{
	UISlider& slider = Registry::GetComponent<UISlider>(id);
	const UIRect& rect = Registry::GetComponent<UIRect>(id);

	if (id == hoveredEntity || slider.isDragging)
	{
		cursorChanged = true;
		Platform::SetCursorType(CursorType::Hand);
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse) && id == hoveredEntity)
	{
		slider.isDragging = true;
	}

	if (slider.isDragging)
	{
		if (Input::ButtonDown(ButtonCode::LeftMouse))
		{
			Vector2 pos = GetAbsoluteUIPosition(id);
			F32 width = Math::Max(1.0f, rect.resolvedSize.x);
			F32 t = Math::Clamp((Input::MousePosition().x - pos.x) / width, 0.0f, 1.0f);
			F32 newValue = slider.minValue + t * (slider.maxValue - slider.minValue);

			if (newValue != slider.value)
			{
				slider.value = newValue;
				if (!slider.onValueChangedName.Empty())
				{
					UI::TriggerAction(slider.onValueChangedName);
				}
			}
		}
		else
		{
			slider.isDragging = false;
		}
	}
}


F32 UI::GetTextWidth(const UIText& textComp)
{
	const String& displayText = textComp.DisplayText();
	if (displayText.Empty() || !textComp.font) { return 0.0f; }

	F32 currentLineWidth = 0.0f;
	F32 maxLineWidth = 0.0f;
	F32 scale = textComp.resolvedFontSize / (F32)textComp.font->GlyphSize();
	U8 prev = 255;

	for (C c : displayText)
	{
		if (c == '\n')
		{
			maxLineWidth = Math::Max(maxLineWidth, currentLineWidth);
			currentLineWidth = 0.0f;
			prev = 255;
			continue;
		}

		if (!UI::IsPrintableAscii(c)) { continue; }

		U8 index = static_cast<U8>(c - 32);
		F32 kern = (prev != 255) ? textComp.font->glyphs[prev - 32].kerning[index] : 0.0f;

		currentLineWidth += (textComp.font->GetGlyph(index).advance + kern) * scale;
		prev = static_cast<U8>(c);
	}

	return Math::Max(maxLineWidth, currentLineWidth);
}

F32 UI::GetTextWidthUpToIndex(const UIText& textComp, U32 stopIndex)
{
	if (textComp.text.Empty() || !textComp.font || stopIndex == 0) { return 0.0f; }

	F32 scale = textComp.resolvedFontSize / (F32)textComp.font->GlyphSize();
	F32 width = 0.0f;
	U8 prev = 255;

	U32 limit = Math::Min(stopIndex, (U32)textComp.text.Length());

	for (U32 i = 0; i < limit; ++i)
	{
		C c = textComp.text[i];
		if (!UI::IsPrintableAscii(c)) { continue; }

		U8 index = static_cast<U8>(c - 32);
		F32 kern = (prev != 255) ? textComp.font->glyphs[prev - 32].kerning[index] : 0.0f;

		width += (textComp.font->GetGlyph(index).advance + kern) * scale;
		prev = static_cast<U8>(c);
	}

	return width;
}

U32 UI::CalculateCursorIndexFromMouse(const UIText& textComp, F32 localMouseX)
{
	if (textComp.text.Empty() || !textComp.font) { return 0; }

	F32 scale = textComp.resolvedFontSize / (F32)textComp.font->GlyphSize();
	F32 currentX = 0.0f;
	U8 prev = 255;

	for (U32 i = 0; i < (U32)textComp.text.Length(); ++i)
	{
		C c = textComp.text[i];
		if (!UI::IsPrintableAscii(c)) { continue; }

		U8 index = static_cast<U8>(c - 32);
		F32 kern = (prev != 255) ? textComp.font->glyphs[prev - 32].kerning[index] : 0.0f;
		F32 glyphWidth = textComp.font->GetGlyph(index).advance * scale;

		currentX += kern * scale;
		if (localMouseX <= currentX + (glyphWidth * 0.5f)) { return i; }

		currentX += glyphWidth;
		prev = static_cast<U8>(c);
	}

	return (U32)textComp.text.Length();
}

F32 UI::MeasureTextWidth(std::shared_ptr<Font> font, const String& text, F32 fontSize)
{
	if (text.Empty() || !font) { return 0.0f; }

	F32 currentLineWidth = 0.0f;
	F32 maxLineWidth = 0.0f;
	F32 scale = fontSize / (F32)font->GlyphSize();
	U8 prev = 255;

	for (C c : text)
	{
		if (c == '\n')
		{
			maxLineWidth = Math::Max(maxLineWidth, currentLineWidth);
			currentLineWidth = 0.0f;
			prev = 255;
			continue;
		}

		if (!UI::IsPrintableAscii(c)) { continue; }

		U8 index = static_cast<U8>(c - 32);
		F32 kern = (prev != 255) ? font->glyphs[prev - 32].kerning[index] : 0.0f;

		currentLineWidth += (font->GetGlyph(index).advance + kern) * scale;
		prev = static_cast<U8>(c);
	}

	return Math::Max(maxLineWidth, currentLineWidth);
}

String UI::CalculateWrappedText(std::shared_ptr<Font> font, const String& text, F32 fontSize, F32 maxWidth)
{
	String currentLine;
	String finalResult;
	finalResult.Reserve(text.Size());

	const U64 len = text.Size();
	U64 pos = 0;
	while (pos < len)
	{
		while (pos < len && WhiteSpace(text[pos])) { ++pos; }
		if (pos >= len) { break; }

		const U64 wordStart = pos;
		while (pos < len && !WhiteSpace(text[pos])) { ++pos; }

		StringView wordView(text.Data() + wordStart, pos - wordStart);
		String testLine = currentLine.Empty() ? String(wordView) : (currentLine + " " + wordView);
		F32 testWidth = MeasureTextWidth(font, testLine, fontSize);

		if (testWidth > maxWidth && !currentLine.Empty())
		{
			finalResult.Append(currentLine, '\n');
			currentLine = wordView;
		}
		else
		{
			currentLine = Move(testLine);
		}
	}

	finalResult += currentLine;
	return finalResult;
}


Entity UI::CreateContainer(const UIRectDef& def, Entity parent)
{
	Entity entity = Registry::CreateEntity();

	UIRect& rect = entity.AddComponent<UIRect>();
	rect.pos = def.pos;
	rect.size = def.size;
	rect.marginTop = def.marginTop;
	rect.marginBottom = def.marginBottom;
	rect.marginLeft = def.marginLeft;
	rect.marginRight = def.marginRight;
	rect.anchor = def.anchor;

	AttachToParent(entity, parent);
	return entity;
}

Entity UI::CreatePanel(const UIRectDef& def, const Color& color, Entity parent)
{
	Entity entity = CreateContainer(def, parent);

	UIPanel& panel = entity.AddComponent<UIPanel>();
	panel.color = color;

	return entity;
}

Entity UI::CreateText(const UIRectDef& def, const String& text, UIValue fontSize, bool wrapText, bool autoFit, const Color& color, Entity parent)
{
	Entity entity = CreateContainer(def, parent);

	UIText& textComp = entity.AddComponent<UIText>();
	textComp.text = text;
	textComp.font = font;
	textComp.fontSize = fontSize;
	textComp.wrapText = wrapText;
	textComp.autoFit = autoFit;
	textComp.color = color;
	textComp.boldness = 0.5f;

	if (def.anchor.x < 0.01f) { textComp.alignment = TextAlignment::Left; }
	else if (def.anchor.x > 0.99f) { textComp.alignment = TextAlignment::Right; }
	else { textComp.alignment = TextAlignment::Center; }

	return entity;
}

Entity UI::CreateTextInput(const UIRectDef& def, Entity parent, bool noSerialization)
{
	Entity root = CreatePanel(def, { 0.1f, 0.1f, 0.12f, 1.0f }, parent);
	UIPanel& rootPanel = root.GetComponent<UIPanel>();
	rootPanel.cornerRadius = 3.0f;
	rootPanel.borderThickness = 1.0f;
	rootPanel.borderColor = { 0.25f, 0.25f, 0.29f, 1.0f };

	root.AddComponent<UIClipMask>();
	UITextInput& inputComp = root.AddComponent<UITextInput>();
	inputComp.font = font;

	Entity selection = CreatePanel({ { 6_px, 4_px }, { 0_px, 80_ph }, { 0.0f, 0.0f } }, { 0.25f, 0.48f, 0.85f, 0.0f }, root);
	selection.AddComponent<UIIgnoreHitTest>();
	inputComp.selectionEntity = selection.Id();

	Entity textEntity = CreateText({ { 6_px, 0_px }, { 100_pw, 100_ph } }, inputComp.hintText, 18_px, false, false, { 0.42f, 0.42f, 0.46f, 1.0f }, root);
	textEntity.GetComponent<UIText>().verticalCenter = true;
	textEntity.AddComponent<UIIgnoreHitTest>();
	inputComp.textEntity = textEntity.Id();

	Entity caret = CreatePanel({ { 6_px, 4_px }, { 2_px, 80_ph }, { 0.0f, 0.0f } }, { 1.0f, 1.0f, 1.0f, 0.0f }, root);
	caret.AddComponent<UIIgnoreHitTest>();
	inputComp.caretEntity = caret.Id();

	if (noSerialization)
	{
		root.AddComponent<NoSerialization>();
		selection.AddComponent<NoSerialization>();
		textEntity.AddComponent<NoSerialization>();
		caret.AddComponent<NoSerialization>();
	}

	return root;
}

Button UI::CreateButton(const UIRectDef& def, const String& text, const Color& color, Entity parent, bool defaultHoverEffect, bool noSerialization)
{
	Entity buttonEntity = CreatePanel(def, color, parent);
	buttonEntity.GetComponent<UIPanel>().cornerRadius = 4.0f;
	UIInteractable& interactable = buttonEntity.AddComponent<UIInteractable>();
	interactable.hoverHighlight = defaultHoverEffect;

	Entity textEntity = CreateText({ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 0_px, 2_px, 0_px, 2_px }, text, 16_px, false, true, color.GetContrastTextColor(), buttonEntity);
	textEntity.GetComponent<UIText>().alignment = TextAlignment::Center;
	textEntity.GetComponent<UIText>().verticalCenter = true;
	textEntity.AddComponent<UIIgnoreHitTest>();

	if (noSerialization)
	{
		buttonEntity.AddComponent<NoSerialization>();
		textEntity.AddComponent<NoSerialization>();
	}

	return { buttonEntity, interactable };
}

Entity UI::CreateWindow(const UIRectDef& def, const String& title, bool resizable, bool noSerialization)
{
	Entity windowRoot = CreatePanel(def, { 0.1f, 0.1f, 0.1f, 1.0f });
	UIWindow& winComp = windowRoot.AddComponent<UIWindow>();
	windowRoot.AddComponent<UIClipMask>();
	if (resizable) { windowRoot.AddComponent<UIResizable>(); }
	winComp.titleBarHeight = 24.0f;

	Entity textEntity = CreateText({ { WindowBorderWidth, 0_px }, { 100_pw, winComp.titleBarHeight } }, title, 16_px, false, false, { 0.8f, 0.8f, 0.8f, 1.0f }, windowRoot);
	textEntity.AddComponent<UIIgnoreHitTest>();

	Entity body = CreatePanel({ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, winComp.titleBarHeight, WindowBorderWidth, WindowBorderWidth, WindowBorderWidth }, { 0.2f, 0.2f, 0.2f, 1.0f }, windowRoot);
	body.AddComponent<UIClipMask>();

	winComp.bodyEntity = body.Id();
	BringWindowToFront(windowRoot.Id());

	if (noSerialization)
	{
		windowRoot.AddComponent<NoSerialization>();
		textEntity.AddComponent<NoSerialization>();
		body.AddComponent<NoSerialization>();
	}

	return body;
}

WindowEntities UI::CreateFloatingWindow(const UIRectDef& def, const String& title, bool resizable, bool noSerialization)
{
	Entity windowRoot = CreatePanel(def, { 0.13f, 0.13f, 0.16f, 1.0f });
	UIPanel& rootPanel = windowRoot.GetComponent<UIPanel>();
	rootPanel.cornerRadius = 5.0f;
	rootPanel.borderThickness = 1.0f;
	rootPanel.borderColor = { 0.28f, 0.30f, 0.36f, 1.0f };

	UIWindow& winComp = windowRoot.AddComponent<UIWindow>();
	windowRoot.AddComponent<UIClipMask>();
	if (resizable) { windowRoot.AddComponent<UIResizable>(); }
	winComp.titleBarHeight = 28.0f;

	Entity titleAccent = CreatePanel({ { 0_px, 0_px }, { 100_pw, 2_px } }, { 0.30f, 0.58f, 0.90f, 1.0f }, windowRoot);
	titleAccent.AddComponent<UIIgnoreHitTest>();

	Entity textEntity = CreateText(
		{ { 10_px, 0_px }, { 100_pw, winComp.titleBarHeight }, { 0.0f, 0.0f }, 0_px, 20_px, 0_px, 0_px },
		title, 13_px, false, true, { 0.92f, 0.93f, 0.96f, 1.0f }, windowRoot
	);
	textEntity.GetComponent<UIText>().verticalCenter = true;
	textEntity.AddComponent<UIIgnoreHitTest>();

	Entity body = CreatePanel(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, winComp.titleBarHeight, 1_px, 1_px, 1_px },
		{ 0.11f, 0.11f, 0.13f, 1.0f }, windowRoot
	);
	body.AddComponent<UIClipMask>();

	winComp.bodyEntity = body.Id();
	BringWindowToFront(windowRoot.Id());

	if (noSerialization)
	{
		windowRoot.AddComponent<NoSerialization>();
		titleAccent.AddComponent<NoSerialization>();
		textEntity.AddComponent<NoSerialization>();
		body.AddComponent<NoSerialization>();
	}

	return { windowRoot, body, textEntity };
}

ScrollAreaEntities UI::CreateScrollArea(const UIRectDef& def, Entity parent, bool noSerialization)
{
	Entity viewport = CreateContainer(def, parent);
	viewport.AddComponent<UIClipMask>();
	UIScrollArea& scroll = viewport.AddComponent<UIScrollArea>();
	scroll.scrollOffset.y = scroll.padding;

	Entity content = CreateContainer({ {}, { 100_pw, 0_px } }, viewport);
	scroll.contentEntity = content.Id();

	if (noSerialization)
	{
		viewport.AddComponent<NoSerialization>();
		content.AddComponent<NoSerialization>();
	}

	return { viewport, content };
}

Entity UI::CreateCheckbox(const UIRectDef& def, const String& label, bool initialChecked, Entity parent, bool noSerialization)
{
	Entity box = CreatePanel(def, initialChecked ? Color{ 0.28f, 0.56f, 0.85f, 1.0f } : Color{ 0.16f, 0.16f, 0.19f, 1.0f }, parent);
	UIPanel& boxPanel = box.GetComponent<UIPanel>();
	boxPanel.cornerRadius = 3.0f;
	boxPanel.borderThickness = 1.0f;
	boxPanel.borderColor = { 0.38f, 0.38f, 0.44f, 1.0f };

	UICheckbox& checkbox = box.AddComponent<UICheckbox>();
	checkbox.checked = initialChecked;

	Entity checkMark = CreatePanel({ { 25_pw, 25_ph }, { 50_pw, 50_ph } }, { 0.96f, 0.96f, 0.98f, initialChecked ? 1.0f : 0.0f }, box);
	checkMark.GetComponent<UIPanel>().cornerRadius = 2.0f;
	checkMark.AddComponent<UIIgnoreHitTest>();
	checkbox.checkMarkEntity = checkMark.Id();

	Entity labelEntity{};
	if (!label.Empty())
	{
		labelEntity = CreateText({ { 100_pw, 0_px }, { 200_px, 100_ph }, { 0.0f, 0.0f }, 0_px, 0_px, 0_px, 8_px }, label, 15_px, false, false, { 0.88f, 0.88f, 0.92f, 1.0f }, box);
		labelEntity.GetComponent<UIText>().verticalCenter = true;
		labelEntity.AddComponent<UIIgnoreHitTest>();
	}

	if (noSerialization)
	{
		box.AddComponent<NoSerialization>();
		checkMark.AddComponent<NoSerialization>();
		if (labelEntity.Valid()) { labelEntity.AddComponent<NoSerialization>(); }
	}

	return box;
}

Entity UI::CreateSlider(const UIRectDef& def, F32 minVal, F32 maxVal, F32 initialVal, Entity parent, bool noSerialization)
{
	Entity track = CreatePanel(def, { 0.14f, 0.14f, 0.17f, 1.0f }, parent);
	UIPanel& trackPanel = track.GetComponent<UIPanel>();
	trackPanel.cornerRadius = 4.0f;
	trackPanel.borderThickness = 1.0f;
	trackPanel.borderColor = { 0.28f, 0.28f, 0.33f, 1.0f };

	UISlider& slider = track.AddComponent<UISlider>();
	slider.minValue = minVal;
	slider.maxValue = maxVal;
	slider.value = Math::Clamp(initialVal, minVal, maxVal);

	Entity fill = CreatePanel({ { 0_px, 0_px }, { 0_px, 100_ph } }, { 0.28f, 0.56f, 0.85f, 1.0f }, track);
	fill.GetComponent<UIPanel>().cornerRadius = 4.0f;
	fill.AddComponent<UIIgnoreHitTest>();
	slider.fillEntity = fill.Id();

	Entity knob = CreatePanel({ { 0_px, 0_px }, { 14_px, 14_px } }, { 0.94f, 0.95f, 0.98f, 1.0f }, track);
	UIPanel& knobPanel = knob.GetComponent<UIPanel>();
	knobPanel.cornerRadius = 7.0f;
	knobPanel.borderThickness = 1.0f;
	knobPanel.borderColor = { 0.20f, 0.22f, 0.26f, 1.0f };
	knob.AddComponent<UIIgnoreHitTest>();
	slider.knobEntity = knob.Id();

	if (noSerialization)
	{
		track.AddComponent<NoSerialization>();
		fill.AddComponent<NoSerialization>();
		knob.AddComponent<NoSerialization>();
	}

	return track;
}

Entity UI::CreateLayoutGroup(const UIRectDef& def, UILayoutGroup::Direction direction, F32 spacing, Entity parent, bool noSerialization)
{
	Entity groupEntity = CreateContainer(def, parent);
	UILayoutGroup& group = groupEntity.AddComponent<UILayoutGroup>();
	group.direction = direction;
	group.spacing = spacing;

	if (noSerialization)
	{
		groupEntity.AddComponent<NoSerialization>();
	}

	return groupEntity;
}

CollapsibleSectionEntities UI::CreateCollapsibleSection(
	const UIRectDef& def,
	const String& title,
	Entity parent,
	bool initiallyCollapsed,
	bool autoLayoutBody,
	const Color& accentColor,
	bool noSerialization)
{
	static U32 nextSectionId = 0;
	const U32 secUid = nextSectionId++;

	Entity root = CreatePanel(def, { 0.10f, 0.10f, 0.13f, 1.0f }, parent);
	UIPanel& rootPanel = root.GetComponent<UIPanel>();
	rootPanel.cornerRadius = 4.0f;
	rootPanel.borderThickness = 1.0f;
	rootPanel.borderColor = { 0.22f, 0.23f, 0.28f, 1.0f };

	UILayoutGroup& rootLayout = root.AddComponent<UILayoutGroup>();
	rootLayout.direction = UILayoutGroup::Direction::Vertical;
	rootLayout.spacing = 0.0f;
	rootLayout.stretchCrossAxis = true;
	rootLayout.resizeToFit = true;

	constexpr F32 HeaderH = 26.0f;
	const Color headerIdle{ 0.17f, 0.18f, 0.23f, 1.0f };

	Entity header = CreatePanel({ { 0_px, 0_px }, { 100_pw, UIValue(HeaderH) } }, headerIdle, root);
	UIPanel& headerPanel = header.GetComponent<UIPanel>();
	headerPanel.cornerRadius = 3.0f;
	headerPanel.borderThickness = 1.0f;
	headerPanel.borderColor = { 0.25f, 0.27f, 0.33f, 1.0f };

	UIInteractable& headerInteract = header.AddComponent<UIInteractable>();
	headerInteract.hoverHighlight = true;
	headerInteract.onClickName = String(FORMAT, "ui_collapse_click_", secUid);

	Entity accent = CreatePanel({ { 0_px, 0_px }, { 3_px, 100_ph } }, accentColor, header);
	accent.AddComponent<UIIgnoreHitTest>();

	Entity chevron = CreateText(
		{ { 8_px, 0_px }, { 14_px, 100_ph } },
		initiallyCollapsed ? ">" : "v",
		11_px, false, false, { 0.72f, 0.76f, 0.84f, 1.0f }, header
	);
	chevron.GetComponent<UIText>().verticalCenter = true;
	chevron.AddComponent<UIIgnoreHitTest>();

	Entity titleEnt = CreateText(
		{ { 22_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, 0_px, 28_px, 0_px, 0_px },
		title, 12_px, false, true, { 0.94f, 0.95f, 0.98f, 1.0f }, header
	);
	titleEnt.GetComponent<UIText>().verticalCenter = true;
	titleEnt.AddComponent<UIIgnoreHitTest>();

	Entity body = CreateContainer({ { 0_px, 0_px }, { 100_pw, 0_px } }, root);
	if (autoLayoutBody)
	{
		UILayoutGroup& bodyLayout = body.AddComponent<UILayoutGroup>();
		bodyLayout.direction = UILayoutGroup::Direction::Vertical;
		bodyLayout.spacing = 4.0f;
		bodyLayout.paddingTop = 6.0f;
		bodyLayout.paddingBottom = 6.0f;
		bodyLayout.paddingLeft = 6.0f;
		bodyLayout.paddingRight = 6.0f;
		bodyLayout.stretchCrossAxis = true;
		bodyLayout.resizeToFit = true;
	}
	if (initiallyCollapsed)
	{
		body.AddComponent<UIHidden>();
	}

	UICollapsibleSection& sec = root.AddComponent<UICollapsibleSection>();
	sec.headerEntity = header.Id();
	sec.chevronEntity = chevron.Id();
	sec.titleEntity = titleEnt.Id();
	sec.accentEntity = accent.Id();
	sec.bodyEntity = body.Id();
	sec.collapsed = initiallyCollapsed;
	sec.headerHeight = HeaderH;

	UI::RegisterAction(headerInteract.onClickName, [root]() {
		if (Registry::IsAlive(root.Id()) && Registry::HasComponent<UICollapsibleSection>(root.Id()))
		{
			bool nextState = !Registry::GetComponent<UICollapsibleSection>(root.Id()).collapsed;
			UI::SetCollapsibleSectionCollapsed(root, nextState, true);
		}
	});

	if (noSerialization)
	{
		root.AddComponent<NoSerialization>();
		header.AddComponent<NoSerialization>();
		accent.AddComponent<NoSerialization>();
		chevron.AddComponent<NoSerialization>();
		titleEnt.AddComponent<NoSerialization>();
		body.AddComponent<NoSerialization>();
	}

	return { root, header, body };
}

void UI::SetCollapsibleSectionCollapsed(Entity sectionRoot, bool collapsed, bool triggerCallback)
{
	if (!sectionRoot.Valid() || !Registry::IsAlive(sectionRoot.Id()) ||
		!Registry::HasComponent<UICollapsibleSection>(sectionRoot.Id()))
	{
		return;
	}

	UICollapsibleSection& sec = Registry::GetComponent<UICollapsibleSection>(sectionRoot.Id());
	sec.collapsed = collapsed;

	if (sec.chevronEntity != U32_MAX && Registry::IsAlive(sec.chevronEntity) && Registry::HasComponent<UIText>(sec.chevronEntity))
	{
		Registry::GetComponent<UIText>(sec.chevronEntity).text = collapsed ? ">" : "v";
	}

	if (sec.bodyEntity != U32_MAX && Registry::IsAlive(sec.bodyEntity))
	{
		const bool hasHidden = Registry::HasComponent<UIHidden>(sec.bodyEntity);
		if (collapsed && !hasHidden) { Registry::AddComponent<UIHidden>(sec.bodyEntity); }
		if (!collapsed && hasHidden) { Registry::RemoveComponent<UIHidden>(sec.bodyEntity); }
	}

	if (triggerCallback && !sec.onToggleName.Empty())
	{
		String actionCopy = sec.onToggleName;
		UI::TriggerAction(actionCopy);
	}
}

TabBarEntities UI::CreateTabBar(const UIRectDef& def, Entity parent, F32 tabBarHeight, bool noSerialization)
{
	Entity root = CreateContainer(def, parent);

	Entity tabStrip = CreatePanel({ { 0_px, 0_px }, { 100_pw, UIValue(tabBarHeight) } }, { 0.10f, 0.10f, 0.13f, 1.0f }, root);
	UIPanel& stripPanel = tabStrip.GetComponent<UIPanel>();
	stripPanel.borderThickness = 1.0f;
	stripPanel.borderColor = { 0.22f, 0.23f, 0.28f, 1.0f };

	Entity contentArea = CreateContainer(
		{ { 0_px, 0_px }, { 100_pw, 100_ph }, { 0.0f, 0.0f }, UIValue(tabBarHeight), 0_px, 0_px, 0_px },
		root
	);

	UITabBar& tabBar = root.AddComponent<UITabBar>();
	tabBar.tabStripEntity = tabStrip.Id();
	tabBar.contentAreaEntity = contentArea.Id();
	tabBar.tabBarHeight = tabBarHeight;
	tabBar.activeTab = 0;

	if (noSerialization)
	{
		root.AddComponent<NoSerialization>();
		tabStrip.AddComponent<NoSerialization>();
		contentArea.AddComponent<NoSerialization>();
	}

	return { root, tabStrip, contentArea };
}

static void ReflowTabStrip(UITabBar& tabBar)
{
	U32 visibleCount = 0;
	for (U32 i = 0; i < static_cast<U32>(tabBar.tabs.Size()); ++i)
	{
		if (!tabBar.tabs[i].hidden) { ++visibleCount; }
	}
	if (visibleCount == 0) { return; }

	const bool useFixed = (tabBar.fixedTabWidth > 0.0f);
	const F32 widthPct = 100.0f / static_cast<F32>(visibleCount);
	U32 visIdx = 0;

	for (U32 i = 0; i < static_cast<U32>(tabBar.tabs.Size()); ++i)
	{
		const UITabEntry& entry = tabBar.tabs[i];
		const U32 btnId = entry.buttonEntity;
		if (!Registry::IsAlive(btnId) || !Registry::HasComponent<UIRect>(btnId)) { continue; }

		UI::SetHidden(Registry::GetEntity(btnId), entry.hidden);
		if (entry.hidden) { continue; }

		UIRect& r = Registry::GetComponent<UIRect>(btnId);
		if (useFixed)
		{
			r.pos.x = UIValue(tabBar.fixedTabWidth * static_cast<F32>(visIdx));
			r.size.x = UIValue(tabBar.fixedTabWidth);
		}
		else
		{
			r.pos.x = UIValue(widthPct * static_cast<F32>(visIdx), UIUnit::ParentWidth);
			r.size.x = UIValue(widthPct, UIUnit::ParentWidth);
		}
		++visIdx;
	}
}

Entity UI::AddTab(Entity tabBarRoot, const String& label, bool noSerialization, bool closeable, Function<void()> onClose)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return {};
	}

	static U32 nextTabUid = 0;
	const U32 tabUid = nextTabUid++;

	UITabBar& tabBar = Registry::GetComponent<UITabBar>(tabBarRoot.Id());
	const I32 tabIndex = static_cast<I32>(tabBar.tabs.Size());

	Entity tabStrip = Registry::GetEntity(tabBar.tabStripEntity);
	Entity contentArea = Registry::GetEntity(tabBar.contentAreaEntity);

	Button tabBtn = CreateButton(
		{ { 0_px, 0_px }, { 100_pw, UIValue(tabBar.tabBarHeight) } },
		label, tabBar.inactiveTabColor, tabStrip, true, noSerialization
	);
	UIPanel& btnPanel = tabBtn.entity.GetComponent<UIPanel>();
	btnPanel.cornerRadius = 0.0f;
	btnPanel.borderThickness = 1.0f;
	btnPanel.borderColor = { 0.18f, 0.19f, 0.24f, 1.0f };
	if (Registry::GetSet<UIHierarchy>().Has(tabBtn.entity.Id()))
	{
		for (Entity child : Registry::GetComponent<UIHierarchy>(tabBtn.entity.Id()).children)
		{
			if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
			{
				Registry::GetComponent<UIText>(child.Id()).fontSize = 12_px;
				if (closeable && Registry::HasComponent<UIRect>(child.Id()))
				{
					Registry::GetComponent<UIRect>(child.Id()).marginRight = 20_px;
				}
			}
		}
	}

	tabBtn.interactable.onClickName = String(FORMAT, "ui_tab_click_", tabUid);
	UI::RegisterAction(tabBtn.interactable.onClickName, [tabBarRoot, tabIndex]() {
		UI::SetActiveTab(tabBarRoot, tabIndex, true);
	});

	Entity closeBtnEntity{};
	if (closeable)
	{
		const F32 closeSize = 16.0f;
		const F32 closeY = Math::Max(2.0f, (tabBar.tabBarHeight - closeSize) * 0.5f);
		Button closeBtn = CreateButton(
			{ { UIValue(-(closeSize + 5.0f)), UIValue(closeY) }, { UIValue(closeSize), UIValue(closeSize) }, { 1.0f, 0.0f } },
			"x", { 0.24f, 0.25f, 0.30f, 0.55f }, tabBtn.entity, true, noSerialization
		);
		closeBtn.entity.GetComponent<UIPanel>().cornerRadius = 3.0f;
		if (Registry::GetSet<UIHierarchy>().Has(closeBtn.entity.Id()))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(closeBtn.entity.Id()).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
				{
					Registry::GetComponent<UIText>(child.Id()).fontSize = 10_px;
					Registry::GetComponent<UIText>(child.Id()).color = { 0.72f, 0.74f, 0.80f, 1.0f };
				}
			}
		}
		closeBtn.interactable.onClickName = String(FORMAT, "ui_tab_close_", tabUid);
		UI::RegisterAction(closeBtn.interactable.onClickName, [tabBarRoot, tabIndex, onClose = Move(onClose)]() {
			UI::SetTabHidden(tabBarRoot, tabIndex, true);
			if (onClose) { onClose(); }
		});
		closeBtnEntity = closeBtn.entity;
	}

	Entity indicator = CreatePanel(
		{ { 0_px, -2_px }, { 100_pw, 2_px }, { 0.0f, 1.0f } },
		tabBar.indicatorColor, tabBtn.entity
	);
	indicator.AddComponent<UIIgnoreHitTest>();

	Entity content = CreateContainer({ { 0_px, 0_px }, { 100_pw, 100_ph } }, contentArea);

	if (noSerialization)
	{
		indicator.AddComponent<NoSerialization>();
		content.AddComponent<NoSerialization>();
	}

	UITabEntry entry{};
	entry.label = label;
	entry.buttonEntity = tabBtn.entity.Id();
	entry.indicatorEntity = indicator.Id();
	entry.contentEntity = content.Id();
	entry.closeButtonEntity = closeBtnEntity.Valid() ? closeBtnEntity.Id() : U32_MAX;
	entry.closeable = closeable;
	entry.hidden = false;
	tabBar.tabs.Push(Move(entry));

	ReflowTabStrip(tabBar);
	SetActiveTab(tabBarRoot, tabBar.activeTab, false);
	return content;
}

void UI::SetActiveTab(Entity tabBarRoot, I32 tabIndex, bool triggerCallback)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return;
	}

	UITabBar& tabBar = Registry::GetComponent<UITabBar>(tabBarRoot.Id());
	if (tabBar.tabs.Empty()) { return; }

	const I32 clamped = Math::Clamp(tabIndex, 0, static_cast<I32>(tabBar.tabs.Size()) - 1);
	const bool changed = (tabBar.activeTab != clamped);
	tabBar.activeTab = clamped;

	for (I32 i = 0; i < static_cast<I32>(tabBar.tabs.Size()); ++i)
	{
		const bool isActive = (i == clamped) && !tabBar.tabs[i].hidden;
		const UITabEntry& entry = tabBar.tabs[i];

		if (Registry::IsAlive(entry.buttonEntity) && Registry::HasComponent<UIPanel>(entry.buttonEntity))
		{
			Registry::GetComponent<UIPanel>(entry.buttonEntity).color = isActive ? tabBar.activeTabColor : tabBar.inactiveTabColor;
		}
		if (Registry::IsAlive(entry.buttonEntity) && Registry::GetSet<UIHierarchy>().Has(entry.buttonEntity))
		{
			for (Entity child : Registry::GetComponent<UIHierarchy>(entry.buttonEntity).children)
			{
				if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
				{
					Registry::GetComponent<UIText>(child.Id()).color = isActive
						? Color{ 0.95f, 0.96f, 0.99f, 1.0f }
						: Color{ 0.58f, 0.60f, 0.66f, 1.0f };
				}
			}
		}
		if (Registry::IsAlive(entry.indicatorEntity) && Registry::HasComponent<UIPanel>(entry.indicatorEntity))
		{
			Color indCol = tabBar.indicatorColor;
			indCol.a = isActive ? 1.0f : 0.0f;
			Registry::GetComponent<UIPanel>(entry.indicatorEntity).color = indCol;
		}
		if (Registry::IsAlive(entry.contentEntity))
		{
			const bool hasHidden = Registry::HasComponent<UIHidden>(entry.contentEntity);
			if (!isActive && !hasHidden) { Registry::AddComponent<UIHidden>(entry.contentEntity); }
			if (isActive && hasHidden) { Registry::RemoveComponent<UIHidden>(entry.contentEntity); }
		}
	}

	if (triggerCallback && changed && !tabBar.onTabChangedName.Empty())
	{
		String actionCopy = tabBar.onTabChangedName;
		UI::TriggerAction(actionCopy);
	}
}

I32 UI::GetActiveTab(Entity tabBarRoot)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return -1;
	}
	return Registry::GetComponent<UITabBar>(tabBarRoot.Id()).activeTab;
}

void UI::SetTabHidden(Entity tabBarRoot, I32 tabIndex, bool hidden)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return;
	}
	UITabBar& tabBar = Registry::GetComponent<UITabBar>(tabBarRoot.Id());
	if (tabIndex < 0 || tabIndex >= static_cast<I32>(tabBar.tabs.Size())) { return; }

	tabBar.tabs[tabIndex].hidden = hidden;
	ReflowTabStrip(tabBar);

	if (hidden && tabBar.activeTab == tabIndex)
	{
		I32 fallback = 0;
		for (I32 i = 0; i < static_cast<I32>(tabBar.tabs.Size()); ++i)
		{
			if (!tabBar.tabs[i].hidden) { fallback = i; break; }
		}
		SetActiveTab(tabBarRoot, fallback, true);
	}
	else if (hidden && Registry::IsAlive(tabBar.tabs[tabIndex].contentEntity))
	{
		SetHidden(Registry::GetEntity(tabBar.tabs[tabIndex].contentEntity), true);
	}
}

bool UI::IsTabHidden(Entity tabBarRoot, I32 tabIndex)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return true;
	}
	const UITabBar& tabBar = Registry::GetComponent<UITabBar>(tabBarRoot.Id());
	if (tabIndex < 0 || tabIndex >= static_cast<I32>(tabBar.tabs.Size())) { return true; }
	return tabBar.tabs[tabIndex].hidden;
}

void UI::SetTabLabel(Entity tabBarRoot, I32 tabIndex, const String& label)
{
	if (!tabBarRoot.Valid() || !Registry::IsAlive(tabBarRoot.Id()) || !Registry::HasComponent<UITabBar>(tabBarRoot.Id()))
	{
		return;
	}
	UITabBar& tabBar = Registry::GetComponent<UITabBar>(tabBarRoot.Id());
	if (tabIndex < 0 || tabIndex >= static_cast<I32>(tabBar.tabs.Size())) { return; }
	tabBar.tabs[tabIndex].label = label;

	const U32 btnId = tabBar.tabs[tabIndex].buttonEntity;
	if (Registry::IsAlive(btnId) && Registry::GetSet<UIHierarchy>().Has(btnId))
	{
		for (Entity child : Registry::GetComponent<UIHierarchy>(btnId).children)
		{
			if (child.Valid() && Registry::IsAlive(child.Id()) && Registry::HasComponent<UIText>(child.Id()))
			{
				Registry::GetComponent<UIText>(child.Id()).text = label;
				break;
			}
		}
	}
}

void UI::SetTextInputText(Entity inputEntity, const String& text, const String& hint)
{
	if (!inputEntity.Valid() || !Registry::IsAlive(inputEntity.Id()) || !Registry::HasComponent<UITextInput>(inputEntity.Id()))
	{
		return;
	}

	UITextInput& input = Registry::GetComponent<UITextInput>(inputEntity.Id());
	if (!hint.Empty()) { input.hintText = hint; }
	input.text = text;
	input.caretIndex = (U32)text.Length();
	input.selectionAnchor = input.caretIndex;
	input.scrollOffset = 0.0f;
	input.isSelecting = false;
	input.caretBlinkResetTime = Time::AbsoluteTime();

	if (input.textEntity != U32_MAX && Registry::IsAlive(input.textEntity) && Registry::HasComponent<UIText>(input.textEntity))
	{
		UIText& textComp = Registry::GetComponent<UIText>(input.textEntity);
		if (text.Empty())
		{
			textComp.text = input.hintText;
			textComp.wrappedText = input.hintText;
			textComp.color = { 0.35f, 0.35f, 0.35f, 1.0f };
		}
		else
		{
			textComp.text = text;
			textComp.wrappedText = text;
			textComp.color = { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}
}

