#include "Input.hpp"

#include "Platform.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/File.hpp"
#include "Core/Events.hpp"

#ifdef NH_PLATFORM_WINDOWS

#include "WindowsInclude.hpp"
#include "Core/Logger.hpp"

#include <Xinput.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cmath>
#include <cstring>
#include <cwchar>
#pragma comment(lib, "xinput.lib")
#pragma comment(lib, "hid.lib")

F32 Input::stickDeadzone = 0.12f;
F32 Input::mouseOffsetX = 0.0f;
F32 Input::mouseOffsetY = 0.0f;
Input::KeyboardCaptureQuery Input::keyboardCaptureQuery = nullptr;

void Input::SetMouseOffset(F32 x, F32 y)
{
	mouseOffsetX = x;
	mouseOffsetY = y;
}

void Input::SetKeyboardCaptureQuery(KeyboardCaptureQuery query)
{
	keyboardCaptureQuery = query;
}

bool Input::IsKeyboardCaptured()
{
	return keyboardCaptureQuery && keyboardCaptureQuery();
}

Input::InputState Input::osStates;
Input::InputState Input::currentStates;
Input::InputState Input::previousStates;
bool Input::fixedPressed[*ButtonCode::COUNT]{};
bool Input::fixedReleased[*ButtonCode::COUNT]{};
bool Input::inFixedStep = false;
CircularQueue<ButtonEvent> Input::eventQueue;
Vector<Controller> Input::controllers(4, {});
F64 Input::currentTimestamp;
F64 Input::holdThreshold;
F64 Input::doublePressThreshold;

Hashmap<U64, Vector<ButtonCode>> Input::actionBindings;
Hashmap<U64, Vector<Input::ButtonAxisBinding>> Input::buttonAxisBindings;
Hashmap<U64, Vector<Input::JoystickAxisBinding>> Input::joystickAxisBindings;
Vector<InputActionMap> Input::actionMaps;
Vector<InputAxisMap> Input::axisMaps;
Vector<InputActionMap> Input::defaultActionMaps;
Vector<InputAxisMap> Input::defaultAxisMaps;

bool Input::rebindActive = false;
bool Input::rebindAllowButtons = true;
bool Input::rebindAllowAxes = false;
bool Input::rebindAllowMouse = true;
bool Input::rebindAllowGamepad = true;
bool Input::rebindSkipFirstFrame = false;
ButtonCode Input::rebindCancelKey = ButtonCode::Escape;
bool Input::hasRebindResult = false;
InputCaptureResult Input::rebindResult{};

F32 Input::mouseSensitivity;
I16 Input::mouseWheelDelta;
I16 Input::mouseHWheelDelta;
static I32 pendingMouseWheelRaw = 0;
static I32 pendingMouseHWheelRaw = 0;
F32 Input::mousePosX;
F32 Input::mousePosY;
F32 Input::deltaMousePosX;
F32 Input::deltaMousePosY;
F32 Input::deltaRawMousePosX;
F32 Input::deltaRawMousePosY;
bool Input::hasLastRawAbsoluteMouse = false;
I32 Input::lastRawAbsoluteX = 0;
I32 Input::lastRawAbsoluteY = 0;

bool Input::inputConsumed;
std::mutex Input::textInputMutex;
Vector<C> Input::textInputQueue;

HWND Input::hwnd;

bool Input::Initialize()
{
	Logger::Trace("Initializing Input System...");

	eventQueue.Create(256);
	holdThreshold = 0.4;
	doublePressThreshold = 0.35;
	stickDeadzone = 0.12f;

	for (U32 i = 0; i < 4 && i < controllers.Size(); ++i)
	{
		controllers[i].type = ControllerType::Xbox;
		controllers[i].outputFile = INVALID_HANDLE_VALUE;
	}

	POINT p;
	GetCursorPos(&p);

	mousePosX = (F32)(p.x - Settings::WindowPositionX());
	mousePosY = (F32)(p.y - Settings::WindowPositionY());

	I32 sensitivity = 10;
	SystemParametersInfoA(SPI_GETMOUSESPEED, 0, &sensitivity, 0);

	mouseSensitivity = (F32)sensitivity;

	return true;
}

void Input::RegisterDevices()
{
	RAWINPUTDEVICE deviceList[7]{};
	deviceList[0].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[0].usUsage = HID_USAGE_GENERIC_POINTER;
	deviceList[0].dwFlags = RIDEV_DEVNOTIFY;
	deviceList[0].hwndTarget = Platform::hWnd;

	deviceList[1].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[1].usUsage = HID_USAGE_GENERIC_MOUSE;
	deviceList[1].dwFlags = RIDEV_DEVNOTIFY | RIDEV_INPUTSINK;
	deviceList[1].hwndTarget = Platform::hWnd;

	deviceList[2].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[2].usUsage = HID_USAGE_GENERIC_KEYPAD;
	deviceList[2].dwFlags = RIDEV_DEVNOTIFY;
	deviceList[2].hwndTarget = Platform::hWnd;

	deviceList[3].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[3].usUsage = HID_USAGE_GENERIC_KEYBOARD;
	deviceList[3].dwFlags = RIDEV_DEVNOTIFY;
	deviceList[3].hwndTarget = Platform::hWnd;

	deviceList[4].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[4].usUsage = HID_USAGE_GENERIC_JOYSTICK;
	deviceList[4].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	deviceList[4].hwndTarget = Platform::hWnd;

	deviceList[5].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[5].usUsage = HID_USAGE_GENERIC_GAMEPAD;
	deviceList[5].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	deviceList[5].hwndTarget = Platform::hWnd;

	deviceList[6].usUsagePage = HID_USAGE_PAGE_GENERIC;
	deviceList[6].usUsage = HID_USAGE_GENERIC_MULTI_AXIS_CONTROLLER;
	deviceList[6].dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	deviceList[6].hwndTarget = Platform::hWnd;

	if (!RegisterRawInputDevices(deviceList, CountOf32(deviceList), sizeof(RAWINPUTDEVICE)))
	{
		Logger::Warn("Input::RegisterDevices: standard Raw Input registration failed (", GetLastError(), ")");
	}

	RAWINPUTDEVICE valveVendorDevice{};
	valveVendorDevice.usUsagePage = 0xFF00;
	valveVendorDevice.usUsage = 0x0001;
	valveVendorDevice.dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
	valveVendorDevice.hwndTarget = Platform::hWnd;
	RegisterRawInputDevices(&valveVendorDevice, 1, sizeof(RAWINPUTDEVICE));

	EnumerateConnectedControllers();
}

void Input::EnumerateConnectedControllers()
{
	for (U32 playerIndex = 0; playerIndex < 4 && playerIndex < controllers.Size(); ++playerIndex)
	{
		XINPUT_STATE state{};
		controllers[playerIndex].type = ControllerType::Xbox;
		controllers[playerIndex].connected = (XInputGetState(playerIndex, &state) == ERROR_SUCCESS);
		if (controllers[playerIndex].connected)
		{
			Logger::Info("Input: detected XInput controller on slot ", playerIndex);
		}
	}

	UINT numDevices = 0;
	if (GetRawInputDeviceList(nullptr, &numDevices, sizeof(RAWINPUTDEVICELIST)) != 0 || numDevices == 0)
	{
		return;
	}

	Vector<RAWINPUTDEVICELIST> rawList(numDevices, {});
	if (GetRawInputDeviceList(rawList.Data(), &numDevices, sizeof(RAWINPUTDEVICELIST)) == (UINT)-1)
	{
		return;
	}

	for (UINT i = 0; i < numDevices; ++i)
	{
		if (rawList[i].dwType == RIM_TYPEHID)
		{
			ConnectHIDJoystick(rawList[i].hDevice);
		}
	}
}

void Input::Shutdown()
{
	Logger::Trace("Shutting Down Input System...");

	SetControllerRumbleStrength(0.0f, 0.0f);
	SetControllerLedColor(0.0f, 0.0f, 0.0f);
	SetControllerTriggerEffect(TriggerEffectType::None, Trigger::Both);
	FlushControllerEffects();

	for (U32 i = 4; i < controllers.Size(); ++i)
	{
		Controller& controller = controllers[i];
		if (controller.connected && controller.type == ControllerType::SteamTriton && controller.lizardModeDisabled)
		{
			constexpr U8 kTritonSetDefaultMappings = 0x85;
			SendSteamTritonFeature(controller, kTritonSetDefaultMappings);
			controller.lizardModeDisabled = false;
		}
		if (controller.outputFile && controller.outputFile != INVALID_HANDLE_VALUE)
		{
			CancelIoEx(controller.outputFile, nullptr);
			CloseHandle(controller.outputFile);
			controller.outputFile = INVALID_HANDLE_VALUE;
		}
		if (controller.overlapped.hEvent)
		{
			CloseHandle(controller.overlapped.hEvent);
			controller.overlapped.hEvent = nullptr;
		}
		if (controller.readOverlapped.hEvent)
		{
			CloseHandle(controller.readOverlapped.hEvent);
			controller.readOverlapped.hEvent = nullptr;
		}
	}

	eventQueue.Destroy();
}

void Input::Update()
{
	currentTimestamp = Time::AbsoluteTime();

	memcpy(&previousStates, &currentStates, sizeof(InputState));
	memcpy(&currentStates, &osStates, sizeof(InputState));

	for (U32 i = 0; i < (U32)ButtonCode::COUNT; ++i)
	{
		osStates.buttonStates[i].repeated = false;
		if (currentStates.buttonStates[i].pressed && !previousStates.buttonStates[i].pressed)
		{
			fixedPressed[i] = true;
		}
		if (!currentStates.buttonStates[i].pressed && previousStates.buttonStates[i].pressed)
		{
			fixedReleased[i] = true;
		}
	}

	POINT p;
	GetCursorPos(&p);

	F32 newX = (F32)(p.x - (I32)Settings::WindowPositionX()) - mouseOffsetX;
	F32 newY = (F32)(p.y - (I32)Settings::WindowPositionY()) - mouseOffsetY;

	deltaMousePosX = newX - mousePosX;
	deltaMousePosY = newY - mousePosY;

	mousePosX = newX;
	mousePosY = newY;

	deltaRawMousePosX = 0.0f;
	deltaRawMousePosY = 0.0f;

	mouseWheelDelta = (I16)(pendingMouseWheelRaw / WHEEL_DELTA);
	pendingMouseWheelRaw %= WHEEL_DELTA;

	mouseHWheelDelta = (I16)(pendingMouseHWheelRaw / WHEEL_DELTA);
	pendingMouseHWheelRaw %= WHEEL_DELTA;
	inputConsumed = false;

	UpdateXboxControllers();
	PollHIDControllers();
	ProcessRebindCapture();
}

void Input::UpdateRawInput(I64 lParam)
{
	currentTimestamp = Time::AbsoluteTime();
	U32 size = 0;
	GetRawInputData((HRAWINPUT)lParam, RID_INPUT, NULL, &size, sizeof(RAWINPUTHEADER));
	if (size == 0) { return; }

	static Vector<U8> rawBuffer;
	if (rawBuffer.Size() < size) { rawBuffer.Resize(size); }

	RawInput* input = (RawInput*)rawBuffer.Data();

	if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, input, &size, sizeof(RAWINPUTHEADER)) > 0)
	{
		switch (input->header.dwType)
		{
		case RIM_TYPEMOUSE: {
			RawMouse& mouse = input->data.mouse;

			if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
			{
				RECT rect;
				if (mouse.usFlags & MOUSE_VIRTUAL_DESKTOP)
				{
					rect.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
					rect.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
					rect.right = GetSystemMetrics(SM_CXVIRTUALSCREEN);
					rect.bottom = GetSystemMetrics(SM_CYVIRTUALSCREEN);
				}
				else
				{
					rect.left = 0;
					rect.top = 0;
					rect.right = Platform::screenWidth;
					rect.bottom = Platform::screenHeight;
				}

				I32 absoluteX = MulDiv(mouse.lLastX, rect.right, U16_MAX) + rect.left;
				I32 absoluteY = MulDiv(mouse.lLastY, rect.bottom, U16_MAX) + rect.top;

				if (hasLastRawAbsoluteMouse)
				{
					deltaRawMousePosX = (absoluteX - lastRawAbsoluteX) * mouseSensitivity;
					deltaRawMousePosY = (absoluteY - lastRawAbsoluteY) * mouseSensitivity;
				}
				lastRawAbsoluteX = absoluteX;
				lastRawAbsoluteY = absoluteY;
				hasLastRawAbsoluteMouse = true;
			}
			else if (mouse.lLastX != 0 || mouse.lLastY != 0)
			{
				deltaRawMousePosX = mouse.lLastX * mouseSensitivity;
				deltaRawMousePosY = mouse.lLastY * mouseSensitivity;
			}

			POINT p;
			GetCursorPos(&p);

			HWND handle = WindowFromPoint(p);

			if (handle == Platform::hWnd)
			{
				if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) { UpdateButtonState(ButtonCode::LeftMouse, true); }
				if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) { UpdateButtonState(ButtonCode::RightMouse, true); }
				if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) { UpdateButtonState(ButtonCode::MiddleMouse, true); }
				if (mouse.usButtonFlags & RI_MOUSE_BUTTON_4_DOWN) { UpdateButtonState(ButtonCode::XMouseOne, true); }
				if (mouse.usButtonFlags & RI_MOUSE_BUTTON_5_DOWN) { UpdateButtonState(ButtonCode::XMouseTwo, true); }

				if (mouse.usButtonFlags & RI_MOUSE_WHEEL) { pendingMouseWheelRaw += (I16)mouse.usButtonData; }
				if (mouse.usButtonFlags & RI_MOUSE_HWHEEL) { pendingMouseHWheelRaw += (I16)mouse.usButtonData; }
			}

			if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP) { UpdateButtonState(ButtonCode::LeftMouse, false); }
			if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP) { UpdateButtonState(ButtonCode::RightMouse, false); }
			if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_UP) { UpdateButtonState(ButtonCode::MiddleMouse, false); }
			if (mouse.usButtonFlags & RI_MOUSE_BUTTON_4_UP) { UpdateButtonState(ButtonCode::XMouseOne, false); }
			if (mouse.usButtonFlags & RI_MOUSE_BUTTON_5_UP) { UpdateButtonState(ButtonCode::XMouseTwo, false); }
		} break;
		case RIM_TYPEKEYBOARD: {
			RawKeyboard& keyboard = input->data.keyboard;
			UpdateButtonState((ButtonCode)keyboard.VKey, keyboard.Message == WM_KEYDOWN || keyboard.Message == WM_SYSKEYDOWN);
		} break;
		case RIM_TYPEHID: {
			U32 matchedIdx = U32_MAX;
			for (U32 i = 4; i < controllers.Size(); ++i)
			{
				if (controllers[i].connected && input->header.hDevice == controllers[i].deviceHandle)
				{
					matchedIdx = i;
					break;
				}
			}

			if (matchedIdx == U32_MAX) { break; }

			Controller& controller = controllers[matchedIdx];
			controller.receivedRawInput = true;

			const U32 reportCount = Math::Max(1u, (U32)input->data.hid.dwCount);
			const UL32 reportSize = input->data.hid.dwSizeHid;

			if (controller.type == ControllerType::GenericHID)
			{
				UINT preparsedSize = 0;
				GetRawInputDeviceInfo(input->header.hDevice, RIDI_PREPARSEDDATA, nullptr, &preparsedSize);
				if (preparsedSize == 0) { break; }

				static Vector<U8> preparsedBuffer;
				if (preparsedBuffer.Size() < preparsedSize) { preparsedBuffer.Resize(preparsedSize); }
				PHIDP_PREPARSED_DATA preparsedData = (PHIDP_PREPARSED_DATA)preparsedBuffer.Data();

				if (GetRawInputDeviceInfo(input->header.hDevice, RIDI_PREPARSEDDATA, preparsedData, &preparsedSize) > 0)
				{
					for (U32 r = 0; r < reportCount; ++r)
					{
						U8* reportPtr = input->data.hid.bRawData + (r * reportSize);
						ParseGenericController(matchedIdx, reportPtr, reportSize, preparsedData);
					}
				}
			}
			else
			{
				for (U32 r = 0; r < reportCount; ++r)
				{
					U8* reportPtr = input->data.hid.bRawData + (r * reportSize);
					switch (controller.type)
					{
					case ControllerType::DualShock4:  UpdateDualshock4(matchedIdx, reportPtr, reportSize); break;
					case ControllerType::DualSense:   UpdateDualsense(matchedIdx, reportPtr, reportSize); break;
					case ControllerType::SwitchPro:   UpdateSwitchPro(matchedIdx, reportPtr, reportSize); break;
					case ControllerType::SteamTriton: UpdateSteamTriton(matchedIdx, reportPtr, reportSize); break;
					case ControllerType::SteamLegacy: UpdateSteamLegacy(matchedIdx, reportPtr, reportSize); break;
					default: break;
					}
				}
			}
		} break;
		}
	}
}

void Input::UpdateButtonState(ButtonCode code, bool value)
{
	ButtonState& state = osStates.buttonStates[*code];
	if (state.pressed != value)
	{
		state.pressed = value;
		state.repeated = false;
		if (value)
		{
			if (currentTimestamp - state.lastPressed <= doublePressThreshold)
			{
				state.doubleClicked = true;
			}
			state.lastPressed = currentTimestamp;
			eventQueue.Push({ code, InputType::Press, currentTimestamp });
		}
		else
		{
			state.doubleClicked = false;
			if (state.held)
			{
				state.held = false;
				eventQueue.Push({ code, InputType::Release, currentTimestamp });
			}
			else
			{
				eventQueue.Push({ code, InputType::Unpress, currentTimestamp });
			}
		}
	}
	else if (value)
	{
		state.repeated = true;
		if (!state.held && (currentTimestamp - state.lastPressed >= holdThreshold))
		{
			state.held = true;
			eventQueue.Push({ code, InputType::Hold, currentTimestamp });
		}
	}
}

void Input::UpdateAxisState(AxisCode code, F32 value)
{
	osStates.axisStates[*code] = value;
}

#endif

bool Input::ButtonUp(ButtonCode code) { return !inputConsumed && !currentStates.buttonStates[*code].pressed; }

bool Input::ButtonDown(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].pressed; }

bool Input::ShiftDown() { return ButtonDown(ButtonCode::Shift) || ButtonDown(ButtonCode::LShift) || ButtonDown(ButtonCode::RShift); }
bool Input::CtrlDown()  { return ButtonDown(ButtonCode::Ctrl)  || ButtonDown(ButtonCode::LCtrl)  || ButtonDown(ButtonCode::RCtrl); }
bool Input::AltDown()   { return ButtonDown(ButtonCode::Alt)   || ButtonDown(ButtonCode::LAlt)   || ButtonDown(ButtonCode::RAlt); }

bool Input::ButtonHeld(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].held; }

bool Input::ButtonDragging(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].pressed && (deltaMousePosX || deltaMousePosY); }

void Input::BeginFixedStep()
{
	inFixedStep = true;
}

void Input::EndFixedStep()
{
	inFixedStep = false;
	std::memset(fixedPressed, 0, sizeof(fixedPressed));
	std::memset(fixedReleased, 0, sizeof(fixedReleased));
}

void Input::ClearFixedLatches()
{
	inFixedStep = false;
	std::memset(fixedPressed, 0, sizeof(fixedPressed));
	std::memset(fixedReleased, 0, sizeof(fixedReleased));
}

bool Input::OnButtonUp(ButtonCode code)
{
	if (inputConsumed) { return false; }
	if (inFixedStep) { return fixedReleased[*code]; }
	return !currentStates.buttonStates[*code].pressed && previousStates.buttonStates[*code].pressed;
}

bool Input::OnButtonDown(ButtonCode code)
{
	if (inputConsumed) { return false; }
	if (inFixedStep) { return fixedPressed[*code]; }
	return currentStates.buttonStates[*code].pressed && !previousStates.buttonStates[*code].pressed;
}

bool Input::OnButtonChange(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].pressed != previousStates.buttonStates[*code].pressed; }

bool Input::OnButtonDoubleClick(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].doubleClicked; }

bool Input::OnButtonHold(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].held && !previousStates.buttonStates[*code].held; }

bool Input::OnButtonRepeat(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].repeated; }

bool Input::OnButtonRelease(ButtonCode code) { return !inputConsumed && !currentStates.buttonStates[*code].held && previousStates.buttonStates[*code].held; }

Vector2 Input::MousePosition() { return { mousePosX, mousePosY }; }

Vector2 Input::PreviousMousePos() { return { mousePosX - deltaMousePosX, mousePosY - deltaMousePosY }; }

Vector2 Input::MouseDelta() { return { deltaMousePosX, deltaMousePosY }; }

void Input::ConsumeInput() { inputConsumed = true; }

I16 Input::MouseWheelDelta() { return mouseWheelDelta; }

I16 Input::MouseHWheelDelta() { return mouseHWheelDelta; }

F32 Input::GetAxis(AxisCode code)
{
	return currentStates.axisStates[*code];
}

const CircularQueue<ButtonEvent>& Input::GetInputEvents()
{
	return eventQueue;
}

void Input::QueueChar(C c)
{
	std::lock_guard<std::mutex> lock(textInputMutex);
	textInputQueue.Push(c);
}

Vector<C> Input::GetAndClearTextInputQueue()
{
	std::lock_guard<std::mutex> lock(textInputMutex);
	Vector<C> copy = Move(textInputQueue);
	textInputQueue.Clear();
	return copy;
}

