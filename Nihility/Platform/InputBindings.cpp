#include "Input.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"

#include <cmath>

struct ButtonNameEntry
{
	ButtonCode code;
	StringView name;
};

static constexpr ButtonNameEntry kButtonNameTable[] = {
	{ ButtonCode::LeftMouse,                   "LeftMouse" },
	{ ButtonCode::RightMouse,                  "RightMouse" },
	{ ButtonCode::MiddleMouse,                 "MiddleMouse" },
	{ ButtonCode::XMouseOne,                   "XMouseOne" },
	{ ButtonCode::XMouseTwo,                   "XMouseTwo" },
	{ ButtonCode::Back,                        "Back" },
	{ ButtonCode::Tab,                         "Tab" },
	{ ButtonCode::Return,                      "Return" },
	{ ButtonCode::Shift,                       "Shift" },
	{ ButtonCode::Ctrl,                        "Ctrl" },
	{ ButtonCode::Alt,                         "Alt" },
	{ ButtonCode::Pause,                       "Pause" },
	{ ButtonCode::Capital,                     "CapsLock" },
	{ ButtonCode::Escape,                      "Escape" },
	{ ButtonCode::Space,                       "Space" },
	{ ButtonCode::Prior,                       "PageUp" },
	{ ButtonCode::Next,                        "PageDown" },
	{ ButtonCode::End,                         "End" },
	{ ButtonCode::Home,                        "Home" },
	{ ButtonCode::Left,                        "Left" },
	{ ButtonCode::Up,                          "Up" },
	{ ButtonCode::Right,                       "Right" },
	{ ButtonCode::Down,                        "Down" },
	{ ButtonCode::Insert,                      "Insert" },
	{ ButtonCode::Delete,                      "Delete" },
	{ ButtonCode::Zero,                        "0" },
	{ ButtonCode::One,                         "1" },
	{ ButtonCode::Two,                         "2" },
	{ ButtonCode::Three,                       "3" },
	{ ButtonCode::Four,                        "4" },
	{ ButtonCode::Five,                        "5" },
	{ ButtonCode::Six,                         "6" },
	{ ButtonCode::Seven,                       "7" },
	{ ButtonCode::Eight,                       "8" },
	{ ButtonCode::Nine,                        "9" },
	{ ButtonCode::A,                           "A" },
	{ ButtonCode::B,                           "B" },
	{ ButtonCode::C,                           "C" },
	{ ButtonCode::D,                           "D" },
	{ ButtonCode::E,                           "E" },
	{ ButtonCode::F,                           "F" },
	{ ButtonCode::G,                           "G" },
	{ ButtonCode::H,                           "H" },
	{ ButtonCode::I,                           "I" },
	{ ButtonCode::J,                           "J" },
	{ ButtonCode::K,                           "K" },
	{ ButtonCode::L,                           "L" },
	{ ButtonCode::M,                           "M" },
	{ ButtonCode::N,                           "N" },
	{ ButtonCode::O,                           "O" },
	{ ButtonCode::P,                           "P" },
	{ ButtonCode::Q,                           "Q" },
	{ ButtonCode::R,                           "R" },
	{ ButtonCode::S,                           "S" },
	{ ButtonCode::T,                           "T" },
	{ ButtonCode::U,                           "U" },
	{ ButtonCode::V,                           "V" },
	{ ButtonCode::W,                           "W" },
	{ ButtonCode::X,                           "X" },
	{ ButtonCode::Y,                           "Y" },
	{ ButtonCode::Z,                           "Z" },
	{ ButtonCode::Numpad0,                     "Numpad0" },
	{ ButtonCode::Numpad1,                     "Numpad1" },
	{ ButtonCode::Numpad2,                     "Numpad2" },
	{ ButtonCode::Numpad3,                     "Numpad3" },
	{ ButtonCode::Numpad4,                     "Numpad4" },
	{ ButtonCode::Numpad5,                     "Numpad5" },
	{ ButtonCode::Numpad6,                     "Numpad6" },
	{ ButtonCode::Numpad7,                     "Numpad7" },
	{ ButtonCode::Numpad8,                     "Numpad8" },
	{ ButtonCode::Numpad9,                     "Numpad9" },
	{ ButtonCode::NumpadMultiply,              "NumpadMultiply" },
	{ ButtonCode::NumpadAdd,                   "NumpadAdd" },
	{ ButtonCode::NumpadSubtract,              "NumpadSubtract" },
	{ ButtonCode::NumpadDecimal,               "NumpadDecimal" },
	{ ButtonCode::NumpadDivide,                "NumpadDivide" },
	{ ButtonCode::F1,                          "F1" },
	{ ButtonCode::F2,                          "F2" },
	{ ButtonCode::F3,                          "F3" },
	{ ButtonCode::F4,                          "F4" },
	{ ButtonCode::F5,                          "F5" },
	{ ButtonCode::F6,                          "F6" },
	{ ButtonCode::F7,                          "F7" },
	{ ButtonCode::F8,                          "F8" },
	{ ButtonCode::F9,                          "F9" },
	{ ButtonCode::F10,                         "F10" },
	{ ButtonCode::F11,                         "F11" },
	{ ButtonCode::F12,                         "F12" },
	{ ButtonCode::LShift,                      "LShift" },
	{ ButtonCode::RShift,                      "RShift" },
	{ ButtonCode::LCtrl,                       "LCtrl" },
	{ ButtonCode::RCtrl,                       "RCtrl" },
	{ ButtonCode::LAlt,                        "LAlt" },
	{ ButtonCode::RAlt,                        "RAlt" },
	{ ButtonCode::OemSemicolon,                "Semicolon" },
	{ ButtonCode::OemPlus,                     "Plus" },
	{ ButtonCode::OemComma,                    "Comma" },
	{ ButtonCode::OemMinus,                    "Minus" },
	{ ButtonCode::OemPeriod,                   "Period" },
	{ ButtonCode::OemForwardSlash,             "Slash" },
	{ ButtonCode::OemTilde,                    "Tilde" },
	{ ButtonCode::OemOBracket,                 "LeftBracket" },
	{ ButtonCode::OemBackSlash,                "Backslash" },
	{ ButtonCode::OemCBracket,                 "RightBracket" },
	{ ButtonCode::OemQuotes,                   "Quote" },
	{ ButtonCode::GamepadA,                    "GamepadA" },
	{ ButtonCode::GamepadB,                    "GamepadB" },
	{ ButtonCode::GamepadX,                    "GamepadX" },
	{ ButtonCode::GamepadY,                    "GamepadY" },
	{ ButtonCode::GamepadLeftShoulder,         "GamepadLB" },
	{ ButtonCode::GamepadRightShoulder,        "GamepadRB" },
	{ ButtonCode::GamepadLeftTrigger,          "GamepadLT" },
	{ ButtonCode::GamepadRightTrigger,         "GamepadRT" },
	{ ButtonCode::GamepadDPadUp,               "GamepadDPadUp" },
	{ ButtonCode::GamepadDPadDown,             "GamepadDPadDown" },
	{ ButtonCode::GamepadDPadLeft,             "GamepadDPadLeft" },
	{ ButtonCode::GamepadDPadRight,            "GamepadDPadRight" },
	{ ButtonCode::GamepadMenu,                 "GamepadMenu" },
	{ ButtonCode::GamepadView,                 "GamepadView" },
	{ ButtonCode::GamepadLeftThumbstickButton, "GamepadL3" },
	{ ButtonCode::GamepadRightThumbstickButton,"GamepadR3" },
	{ ButtonCode::GamepadGuide,                "GamepadGuide" },
	{ ButtonCode::GamepadTouchpad,             "GamepadTouchpad" },
	{ ButtonCode::GamepadLeftTouchpadClick,    "GamepadLeftPadClick" },
	{ ButtonCode::GamepadRightTouchpadClick,   "GamepadRightPadClick" },
	{ ButtonCode::GamepadPaddle1,              "GamepadPaddle1" },
	{ ButtonCode::GamepadPaddle2,              "GamepadPaddle2" },
	{ ButtonCode::GamepadPaddle3,              "GamepadPaddle3" },
	{ ButtonCode::GamepadPaddle4,              "GamepadPaddle4" },
};

struct AxisNameEntry
{
	AxisCode code;
	StringView name;
};

static constexpr AxisNameEntry kAxisNameTable[] = {
	{ AxisCode::LeftJoystickX,  "LeftJoystickX" },
	{ AxisCode::LeftJoystickY,  "LeftJoystickY" },
	{ AxisCode::RightJoystickX, "RightJoystickX" },
	{ AxisCode::RightJoystickY, "RightJoystickY" },
	{ AxisCode::LeftTrigger,    "LeftTrigger" },
	{ AxisCode::RightTrigger,   "RightTrigger" },
	{ AxisCode::LeftTrackpadX,  "LeftTrackpadX" },
	{ AxisCode::LeftTrackpadY,  "LeftTrackpadY" },
	{ AxisCode::RightTrackpadX, "RightTrackpadX" },
	{ AxisCode::RightTrackpadY, "RightTrackpadY" },
};

static bool IsMouseButtonCode(ButtonCode c)
{
	return c == ButtonCode::LeftMouse || c == ButtonCode::RightMouse ||
		c == ButtonCode::MiddleMouse || c == ButtonCode::XMouseOne || c == ButtonCode::XMouseTwo;
}

static bool IsGamepadButtonCode(ButtonCode c)
{
	const U32 v = static_cast<U32>(c);
	return (v >= static_cast<U32>(ButtonCode::GamepadGuide) && v <= static_cast<U32>(ButtonCode::GamepadPaddle4)) ||
		(v >= static_cast<U32>(ButtonCode::GamepadA) && v <= static_cast<U32>(ButtonCode::GamepadRightThumbstickLeft));
}

static StringView TrimInputLine(StringView sv)
{
	U64 s = 0;
	while (s < sv.Size() && (sv[s] == ' ' || sv[s] == '\t' || sv[s] == '\r' || sv[s] == '\n')) { ++s; }
	U64 e = sv.Size();
	while (e > s && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) { --e; }
	return sv.SubString(s, e - s);
}

void Input::RebuildFastLookupMaps()
{
	actionBindings.Clear();
	buttonAxisBindings.Clear();
	joystickAxisBindings.Clear();

	for (const InputActionMap& am : actionMaps)
	{
		if (am.name.Empty()) { continue; }
		actionBindings[Hash(am.name.View())] = am.bindings;
	}

	for (const InputAxisMap& ax : axisMaps)
	{
		if (ax.name.Empty()) { continue; }
		const U64 h = Hash(ax.name.View());
		Vector<ButtonAxisBinding>& btns = buttonAxisBindings[h];
		btns.Reserve(ax.buttonBindings.Size());
		for (const InputAxisButtonBinding& b : ax.buttonBindings)
		{
			btns.Push({ b.code, b.scale });
		}
		Vector<JoystickAxisBinding>& sticks = joystickAxisBindings[h];
		sticks.Reserve(ax.axisBindings.Size());
		for (const InputAxisStickBinding& s : ax.axisBindings)
		{
			sticks.Push({ s.code, s.scale });
		}
	}
}

void Input::BindAction(const StringView& actionName, ButtonCode code)
{
	if (actionName.Empty() || code == ButtonCode::COUNT) { return; }

	InputActionMap* target = nullptr;
	for (InputActionMap& am : actionMaps)
	{
		if (am.name == actionName) { target = &am; break; }
	}
	if (!target)
	{
		actionMaps.Push({ String(actionName), {} });
		target = &actionMaps.Back();
	}

	for (ButtonCode existing : target->bindings)
	{
		if (existing == code) { return; }
	}
	target->bindings.Push(code);
	RebuildFastLookupMaps();
	Events::Emit(InputBindingsChangedEvent{ String(actionName) });
}

void Input::UnbindAction(const StringView& actionName, ButtonCode code)
{
	for (InputActionMap& am : actionMaps)
	{
		if (am.name == actionName)
		{
			am.bindings.RemoveAll([code](ButtonCode c) { return c == code; });
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(actionName) });
			return;
		}
	}
}

void Input::ReplaceActionBinding(const StringView& actionName, U32 bindingIndex, ButtonCode newCode)
{
	if (newCode == ButtonCode::COUNT) { return; }
	for (InputActionMap& am : actionMaps)
	{
		if (am.name == actionName)
		{
			if (bindingIndex < am.bindings.Size())
			{
				am.bindings[bindingIndex] = newCode;
			}
			else
			{
				am.bindings.Push(newCode);
			}
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(actionName) });
			return;
		}
	}
	BindAction(actionName, newCode);
}

void Input::ClearActionBindings(const StringView& actionName)
{
	for (InputActionMap& am : actionMaps)
	{
		if (am.name == actionName)
		{
			am.bindings.Clear();
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(actionName) });
			return;
		}
	}
}

void Input::RemoveAction(const StringView& actionName)
{
	for (U64 i = 0; i < actionMaps.Size(); ++i)
	{
		if (actionMaps[i].name == actionName)
		{
			actionMaps.Remove(i);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(actionName) });
			return;
		}
	}
}

bool Input::RenameAction(const StringView& oldName, const StringView& newName)
{
	if (oldName.Empty() || newName.Empty() || oldName == newName) { return false; }
	for (const InputActionMap& am : actionMaps)
	{
		if (am.name == newName) { return false; }
	}
	for (InputActionMap& am : actionMaps)
	{
		if (am.name == oldName)
		{
			am.name = String(newName);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(newName) });
			return true;
		}
	}
	return false;
}

void Input::BindAxis(const StringView& axisName, ButtonCode code, F32 scale)
{
	if (axisName.Empty() || code == ButtonCode::COUNT) { return; }

	InputAxisMap* target = nullptr;
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName) { target = &ax; break; }
	}
	if (!target)
	{
		axisMaps.Push({ String(axisName), {}, {} });
		target = &axisMaps.Back();
	}

	for (InputAxisButtonBinding& b : target->buttonBindings)
	{
		if (b.code == code)
		{
			b.scale = scale;
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
	target->buttonBindings.Push({ code, scale });
	RebuildFastLookupMaps();
	Events::Emit(InputBindingsChangedEvent{ String(axisName) });
}

void Input::BindAxis(const StringView& axisName, AxisCode code, F32 scale)
{
	if (axisName.Empty() || code == AxisCode::COUNT) { return; }

	InputAxisMap* target = nullptr;
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName) { target = &ax; break; }
	}
	if (!target)
	{
		axisMaps.Push({ String(axisName), {}, {} });
		target = &axisMaps.Back();
	}

	for (InputAxisStickBinding& s : target->axisBindings)
	{
		if (s.code == code)
		{
			s.scale = scale;
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
	target->axisBindings.Push({ code, scale });
	RebuildFastLookupMaps();
	Events::Emit(InputBindingsChangedEvent{ String(axisName) });
}

void Input::UnbindAxisButton(const StringView& axisName, ButtonCode code)
{
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName)
		{
			ax.buttonBindings.RemoveAll([code](const InputAxisButtonBinding& b) { return b.code == code; });
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
}

void Input::UnbindAxisStick(const StringView& axisName, AxisCode code)
{
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName)
		{
			ax.axisBindings.RemoveAll([code](const InputAxisStickBinding& s) { return s.code == code; });
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
}

void Input::ReplaceAxisButtonBinding(const StringView& axisName, U32 bindingIndex, ButtonCode newCode, F32 newScale)
{
	if (newCode == ButtonCode::COUNT) { return; }
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName)
		{
			if (bindingIndex < ax.buttonBindings.Size())
			{
				ax.buttonBindings[bindingIndex] = { newCode, newScale };
			}
			else
			{
				ax.buttonBindings.Push({ newCode, newScale });
			}
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
	BindAxis(axisName, newCode, newScale);
}

void Input::ReplaceAxisStickBinding(const StringView& axisName, U32 bindingIndex, AxisCode newCode, F32 newScale)
{
	if (newCode == AxisCode::COUNT) { return; }
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName)
		{
			if (bindingIndex < ax.axisBindings.Size())
			{
				ax.axisBindings[bindingIndex] = { newCode, newScale };
			}
			else
			{
				ax.axisBindings.Push({ newCode, newScale });
			}
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
	BindAxis(axisName, newCode, newScale);
}

void Input::ClearAxisBindings(const StringView& axisName)
{
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName)
		{
			ax.buttonBindings.Clear();
			ax.axisBindings.Clear();
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
}

void Input::RemoveAxis(const StringView& axisName)
{
	for (U64 i = 0; i < axisMaps.Size(); ++i)
	{
		if (axisMaps[i].name == axisName)
		{
			axisMaps.Remove(i);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
}

bool Input::RenameAxis(const StringView& oldName, const StringView& newName)
{
	if (oldName.Empty() || newName.Empty() || oldName == newName) { return false; }
	for (const InputAxisMap& ax : axisMaps)
	{
		if (ax.name == newName) { return false; }
	}
	for (InputAxisMap& ax : axisMaps)
	{
		if (ax.name == oldName)
		{
			ax.name = String(newName);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(newName) });
			return true;
		}
	}
	return false;
}

void Input::ClearAllBindings()
{
	actionMaps.Clear();
	axisMaps.Clear();
	actionBindings.Clear();
	buttonAxisBindings.Clear();
	joystickAxisBindings.Clear();
	Events::Emit(InputBindingsChangedEvent{});
}

const Vector<InputActionMap>& Input::GetActionMaps() { return actionMaps; }
const Vector<InputAxisMap>& Input::GetAxisMaps() { return axisMaps; }

const InputActionMap* Input::FindActionMap(StringView actionName)
{
	for (const InputActionMap& am : actionMaps)
	{
		if (am.name == actionName) { return &am; }
	}
	return nullptr;
}

const InputAxisMap* Input::FindAxisMap(StringView axisName)
{
	for (const InputAxisMap& ax : axisMaps)
	{
		if (ax.name == axisName) { return &ax; }
	}
	return nullptr;
}

StringView Input::GetActionBindingDisplayName(StringView actionName, U32 bindingIndex)
{
	const InputActionMap* am = FindActionMap(actionName);
	if (!am || bindingIndex >= am->bindings.Size()) { return "Unbound"; }
	return ButtonCodeToName(am->bindings[bindingIndex]);
}

StringView Input::ButtonCodeToName(ButtonCode code)
{
	for (const ButtonNameEntry& entry : kButtonNameTable)
	{
		if (entry.code == code) { return entry.name; }
	}
	return "Unknown";
}

bool Input::NameToButtonCode(StringView name, ButtonCode& outCode)
{
	const U64 h = HashCI(name);
	for (const ButtonNameEntry& entry : kButtonNameTable)
	{
		if (HashCI(entry.name) == h)
		{
			outCode = entry.code;
			return true;
		}
	}
	return false;
}

StringView Input::AxisCodeToName(AxisCode code)
{
	for (const AxisNameEntry& entry : kAxisNameTable)
	{
		if (entry.code == code) { return entry.name; }
	}
	return "Unknown";
}

bool Input::NameToAxisCode(StringView name, AxisCode& outCode)
{
	const U64 h = HashCI(name);
	for (const AxisNameEntry& entry : kAxisNameTable)
	{
		if (HashCI(entry.name) == h)
		{
			outCode = entry.code;
			return true;
		}
	}
	return false;
}

void Input::BeginRebindCapture(bool allowButtons, bool allowAxes, bool allowMouse, bool allowGamepad, ButtonCode cancelKey)
{
	rebindActive = true;
	rebindAllowButtons = allowButtons;
	rebindAllowAxes = allowAxes;
	rebindAllowMouse = allowMouse;
	rebindAllowGamepad = allowGamepad;
	rebindCancelKey = cancelKey;
	rebindSkipFirstFrame = true;
	hasRebindResult = false;
	rebindResult = {};
}

bool Input::IsRebindCaptureActive()
{
	return rebindActive;
}

void Input::CancelRebindCapture()
{
	rebindActive = false;
	rebindSkipFirstFrame = false;
	hasRebindResult = true;
	rebindResult = {};
	rebindResult.cancelled = true;
}

bool Input::PollRebindCapture(InputCaptureResult& outResult)
{
	if (!hasRebindResult) { return false; }
	outResult = rebindResult;
	hasRebindResult = false;
	rebindResult = {};
	return true;
}

void Input::ProcessRebindCapture()
{
	if (!rebindActive) { return; }

	// Consume input while listening so captured presses don't fire gameplay/editor shortcuts
	inputConsumed = true;

	if (rebindSkipFirstFrame)
	{
		rebindSkipFirstFrame = false;
		return;
	}

	// Cancel key check
	if (rebindCancelKey != ButtonCode::COUNT &&
		currentStates.buttonStates[*rebindCancelKey].pressed &&
		!previousStates.buttonStates[*rebindCancelKey].pressed)
	{
		CancelRebindCapture();
		return;
	}

	if (rebindAllowButtons)
	{
		for (const ButtonNameEntry& entry : kButtonNameTable)
		{
			const ButtonCode code = entry.code;
			if (code == rebindCancelKey) { continue; }
			if (!rebindAllowMouse && IsMouseButtonCode(code)) { continue; }
			if (!rebindAllowGamepad && IsGamepadButtonCode(code)) { continue; }
			// Prefer LShift/RShift/LCtrl/RCtrl over generic Shift/Ctrl when capturing keyboard
			if (code == ButtonCode::Shift || code == ButtonCode::Ctrl || code == ButtonCode::Alt) { continue; }

			if (currentStates.buttonStates[*code].pressed && !previousStates.buttonStates[*code].pressed)
			{
				rebindActive = false;
				hasRebindResult = true;
				rebindResult = {};
				rebindResult.captured = true;
				rebindResult.isAxis = false;
				rebindResult.button = code;
				return;
			}
		}
	}

	if (rebindAllowAxes)
	{
		for (const AxisNameEntry& entry : kAxisNameTable)
		{
			const AxisCode code = entry.code;
			const F32 cur = currentStates.axisStates[*code];
			const F32 prev = previousStates.axisStates[*code];
			if (Math::Abs(cur) >= 0.6f && Math::Abs(prev) < 0.6f)
			{
				rebindActive = false;
				hasRebindResult = true;
				rebindResult = {};
				rebindResult.captured = true;
				rebindResult.isAxis = true;
				rebindResult.axis = code;
				rebindResult.axisDirection = (cur >= 0.0f) ? 1.0f : -1.0f;
				return;
			}
		}
	}
}

void Input::SeedBuiltInDefaults()
{
	actionMaps.Clear();
	axisMaps.Clear();

	axisMaps.Push({ "Horizontal", {
		{ ButtonCode::A, -1.0f },
		{ ButtonCode::D, 1.0f },
		{ ButtonCode::Left, -1.0f },
		{ ButtonCode::Right, 1.0f },
		{ ButtonCode::GamepadDPadLeft, -1.0f },
		{ ButtonCode::GamepadDPadRight, 1.0f }
	}, {
		{ AxisCode::LeftJoystickX, 1.0f }
	} });

	axisMaps.Push({ "Vertical", {
		{ ButtonCode::W, -1.0f },
		{ ButtonCode::S, 1.0f },
		{ ButtonCode::Up, -1.0f },
		{ ButtonCode::Down, 1.0f },
		{ ButtonCode::GamepadDPadUp, -1.0f },
		{ ButtonCode::GamepadDPadDown, 1.0f }
	}, {
		{ AxisCode::LeftJoystickY, 1.0f }
	} });

	actionMaps.Push({ "Jump", { ButtonCode::Space, ButtonCode::GamepadA } });
	actionMaps.Push({ "Dash", { ButtonCode::LShift, ButtonCode::RShift, ButtonCode::GamepadB, ButtonCode::GamepadRightTrigger } });
	actionMaps.Push({ "Crouch", { ButtonCode::LCtrl, ButtonCode::GamepadLeftTrigger } });

	RebuildFastLookupMaps();
	Events::Emit(InputBindingsChangedEvent{});
}

String Input::SerializeBindingsToText()
{
	String out;
	out.Append("# Nihility Input Bindings\n\n");

	for (const InputActionMap& am : actionMaps)
	{
		out.Append("[Action] ", am.name, "\n");
		for (ButtonCode code : am.bindings)
		{
			out.Append("button = ", ButtonCodeToName(code), "\n");
		}
		out.Append("\n");
	}

	for (const InputAxisMap& ax : axisMaps)
	{
		out.Append("[Axis] ", ax.name, "\n");
		for (const InputAxisButtonBinding& b : ax.buttonBindings)
		{
			C buf[32]{};
			std::snprintf(buf, sizeof(buf), "%.2f", b.scale);
			out.Append("button = ", ButtonCodeToName(b.code), ", ", buf, "\n");
		}
		for (const InputAxisStickBinding& s : ax.axisBindings)
		{
			C buf[32]{};
			std::snprintf(buf, sizeof(buf), "%.2f", s.scale);
			out.Append("axis = ", AxisCodeToName(s.code), ", ", buf, "\n");
		}
		out.Append("\n");
	}

	return out;
}

bool Input::DeserializeBindingsFromText(StringView text, bool clearExisting)
{
	if (clearExisting)
	{
		actionMaps.Clear();
		axisMaps.Clear();
	}

	enum class SectionKind : U8 { None, Action, Axis };
	SectionKind currentKind = SectionKind::None;
	InputActionMap* curAction = nullptr;
	InputAxisMap* curAxis = nullptr;

	U64 pos = 0;
	while (pos < text.Size())
	{
		U64 end = text.Find('\n', pos);
		if (end == U64_MAX) { end = text.Size(); }

		StringView line = TrimInputLine(text.SubString(pos, end - pos));
		pos = (end < text.Size()) ? (end + 1) : text.Size();

		if (line.Empty() || line[0] == '#' || line[0] == ';') { continue; }

		if (line.StartsWith("[Action]"))
		{
			StringView name = TrimInputLine(line.SubString(8));
			if (name.Empty()) { currentKind = SectionKind::None; curAction = nullptr; continue; }
			currentKind = SectionKind::Action;
			curAxis = nullptr;
			curAction = nullptr;
			for (InputActionMap& am : actionMaps)
			{
				if (am.name == name) { curAction = &am; am.bindings.Clear(); break; }
			}
			if (!curAction)
			{
				actionMaps.Push({ String(name), {} });
				curAction = &actionMaps.Back();
			}
			continue;
		}

		if (line.StartsWith("[Axis]"))
		{
			StringView name = TrimInputLine(line.SubString(6));
			if (name.Empty()) { currentKind = SectionKind::None; curAxis = nullptr; continue; }
			currentKind = SectionKind::Axis;
			curAction = nullptr;
			curAxis = nullptr;
			for (InputAxisMap& ax : axisMaps)
			{
				if (ax.name == name)
				{
					curAxis = &ax;
					ax.buttonBindings.Clear();
					ax.axisBindings.Clear();
					break;
				}
			}
			if (!curAxis)
			{
				axisMaps.Push({ String(name), {}, {} });
				curAxis = &axisMaps.Back();
			}
			continue;
		}

		const U64 eq = line.Find('=');
		if (eq == U64_MAX) { continue; }
		StringView key = TrimInputLine(line.SubString(0, eq));
		StringView val = TrimInputLine(line.SubString(eq + 1));

		if (currentKind == SectionKind::Action && curAction && HashCI(key) == "button"_HashCI)
		{
			ButtonCode code = ButtonCode::COUNT;
			if (NameToButtonCode(val, code))
			{
				bool dup = false;
				for (ButtonCode c : curAction->bindings) { if (c == code) { dup = true; break; } }
				if (!dup) { curAction->bindings.Push(code); }
			}
		}
		else if (currentKind == SectionKind::Axis && curAxis)
		{
			const U64 comma = val.Find(',');
			StringView codeStr = (comma != U64_MAX) ? TrimInputLine(val.SubString(0, comma)) : val;
			F32 scale = 1.0f;
			if (comma != U64_MAX)
			{
				String scaleStr(TrimInputLine(val.SubString(comma + 1)));
				scale = std::strtof(scaleStr.CStr(), nullptr);
				if (scale == 0.0f) { scale = 1.0f; }
			}

			if (HashCI(key) == "button"_HashCI)
			{
				ButtonCode code = ButtonCode::COUNT;
				if (NameToButtonCode(codeStr, code))
				{
					curAxis->buttonBindings.Push({ code, scale });
				}
			}
			else if (HashCI(key) == "axis"_HashCI)
			{
				AxisCode code = AxisCode::COUNT;
				if (NameToAxisCode(codeStr, code))
				{
					curAxis->axisBindings.Push({ code, scale });
				}
			}
		}
	}

	RebuildFastLookupMaps();
	Events::Emit(InputBindingsChangedEvent{});
	return true;
}

bool Input::SaveProjectDefaults(StringView virtualPath)
{
	defaultActionMaps = actionMaps;
	defaultAxisMaps = axisMaps;
	const String text = SerializeBindingsToText();
	return FileIO::WriteFileSync(virtualPath, text.Data(), text.Size());
}

bool Input::LoadProjectDefaults(StringView virtualPath, bool seedIfMissing)
{
	Path resolved = FileIO::ResolvePath(virtualPath);
	if (!resolved.Empty() && FileSystem::IsFile(resolved))
	{
		FileData data = FileIO::ReadFileSync(virtualPath);
		if (data.buffer && data.dataSize > 0)
		{
			DeserializeBindingsFromText(StringView(data.buffer, data.dataSize), true);
			FileIO::FreeData(data);
			defaultActionMaps = actionMaps;
			defaultAxisMaps = axisMaps;
			Logger::Trace("Input: loaded project defaults from '", virtualPath, "' (", actionMaps.Size(), " actions, ", axisMaps.Size(), " axes).");
			return true;
		}
		FileIO::FreeData(data);
	}

	if (seedIfMissing)
	{
		SeedBuiltInDefaults();
		defaultActionMaps = actionMaps;
		defaultAxisMaps = axisMaps;
	}
	return false;
}

bool Input::SaveUserBindings(StringView virtualPath)
{
	const String text = SerializeBindingsToText();
	return FileIO::WriteFileSync(virtualPath, text.Data(), text.Size());
}

bool Input::LoadUserBindings(StringView virtualPath)
{
	Path resolved = FileIO::ResolvePath(virtualPath);
	if (resolved.Empty() || !FileSystem::IsFile(resolved)) { return false; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return false;
	}

	DeserializeBindingsFromText(StringView(data.buffer, data.dataSize), false);
	FileIO::FreeData(data);
	Logger::Trace("Input: applied user input overrides from '", virtualPath, "'.");
	return true;
}

void Input::ResetActionToDefault(StringView actionName)
{
	for (const InputActionMap& def : defaultActionMaps)
	{
		if (def.name == actionName)
		{
			for (InputActionMap& am : actionMaps)
			{
				if (am.name == actionName)
				{
					am.bindings = def.bindings;
					RebuildFastLookupMaps();
					Events::Emit(InputBindingsChangedEvent{ String(actionName) });
					return;
				}
			}
			actionMaps.Push(def);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(actionName) });
			return;
		}
	}
}

void Input::ResetAxisToDefault(StringView axisName)
{
	for (const InputAxisMap& def : defaultAxisMaps)
	{
		if (def.name == axisName)
		{
			for (InputAxisMap& ax : axisMaps)
			{
				if (ax.name == axisName)
				{
					ax.buttonBindings = def.buttonBindings;
					ax.axisBindings = def.axisBindings;
					RebuildFastLookupMaps();
					Events::Emit(InputBindingsChangedEvent{ String(axisName) });
					return;
				}
			}
			axisMaps.Push(def);
			RebuildFastLookupMaps();
			Events::Emit(InputBindingsChangedEvent{ String(axisName) });
			return;
		}
	}
}

void Input::ResetAllToDefaults()
{
	if (!defaultActionMaps.Empty() || !defaultAxisMaps.Empty())
	{
		actionMaps = defaultActionMaps;
		axisMaps = defaultAxisMaps;
		RebuildFastLookupMaps();
		Events::Emit(InputBindingsChangedEvent{});
	}
	else
	{
		SeedBuiltInDefaults();
	}
}

bool Input::GetAction(const StringView& actionName, InputType type)
{
	if (IsKeyboardCaptured()) { return false; }
	U64 hash = Hash(actionName);
	if (Vector<ButtonCode>* codes = actionBindings.Get(hash))
	{
		for (ButtonCode code : *codes)
		{
			bool matched = false;
			switch (type)
			{
			case InputType::Press:       matched = OnButtonDown(code); break;
			case InputType::Unpress:     matched = OnButtonUp(code); break;
			case InputType::DoublePress: matched = OnButtonDoubleClick(code); break;
			case InputType::Hold:        matched = ButtonHeld(code); break;
			case InputType::Release:     matched = OnButtonRelease(code); break;
			case InputType::Down:        matched = ButtonDown(code); break;
			}
			if (matched) { return true; }
		}
	}

	return false;
}

F32 Input::GetAxis(const StringView& axisName)
{
	if (IsKeyboardCaptured()) { return 0.0f; }
	U64 hash = Hash(axisName);
	F32 value = 0.0f;

	if (Vector<ButtonAxisBinding>* bindings = buttonAxisBindings.Get(hash))
	{
		for (const Input::ButtonAxisBinding& binding : *bindings)
		{
			if (ButtonDown(binding.code))
			{
				value += binding.scale;
			}
		}
	}

	if (Vector<JoystickAxisBinding>* bindings = joystickAxisBindings.Get(hash))
	{
		for (const Input::JoystickAxisBinding& binding : *bindings)
		{
			F32 axisValue = GetAxis(binding.code);
			if (Math::Abs(axisValue) > 0.001f)
			{
				value += axisValue * binding.scale;
			}
		}
	}

	return Math::Clamp(value, -1.0f, 1.0f);
}

