#include "Input.hpp"

#include "Nihility.hpp"
#include "Platform.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/File.hpp"
#include "Core/Events.hpp"
#include "Core/DevConsole.hpp"
#include "Rendering/Renderer.hpp"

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

namespace
{
	constexpr U32 VID_SONY     = 0x054Cu;
	constexpr U32 VID_NINTENDO = 0x057Eu;
	constexpr U32 VID_VALVE    = 0x28DEu;

	constexpr U32 PID_DS4_GEN1           = 0x05C4u;
	constexpr U32 PID_DS4_GEN2           = 0x09CCu;
	constexpr U32 PID_DS4_DONGLE         = 0x0BA0u;
	constexpr U32 PID_DUALSENSE          = 0x0CE6u;
	constexpr U32 PID_DUALSENSE_EDGE     = 0x0DF2u;
	constexpr U32 PID_SWITCH_PRO         = 0x2009u;

	constexpr U32 PID_STEAM_TRITON_USB      = 0x1302u;
	constexpr U32 PID_STEAM_TRITON_BLE      = 0x1303u;
	constexpr U32 PID_STEAM_TRITON_PROTEUS  = 0x1304u;
	constexpr U32 PID_STEAM_TRITON_NEREID   = 0x1305u;

	constexpr U32 PID_STEAM_V1_USB       = 0x1102u;
	constexpr U32 PID_STEAM_V1_BLE       = 0x1106u;
	constexpr U32 PID_STEAM_V1_DONGLE    = 0x1142u;
	constexpr U32 PID_STEAM_DECK         = 0x1205u;

	constexpr U8 ID_TRITON_CONTROLLER_STATE           = 0x42;
	constexpr U8 ID_TRITON_CONTROLLER_STATE_BLE       = 0x45;
	constexpr U8 ID_TRITON_CONTROLLER_STATE_TIMESTAMP = 0x47;
	constexpr U8 ID_TRITON_OUT_HAPTIC_RUMBLE          = 0x80;
	constexpr U8 ID_TRITON_CLEAR_DIGITAL_MAPPINGS     = 0x81;
	constexpr U8 ID_TRITON_SET_DEFAULT_MAPPINGS       = 0x85;

	constexpr U32 TRITON_LBUTTON_A             = 0x00000001u;
	constexpr U32 TRITON_LBUTTON_B             = 0x00000002u;
	constexpr U32 TRITON_LBUTTON_X             = 0x00000004u;
	constexpr U32 TRITON_LBUTTON_Y             = 0x00000008u;
	constexpr U32 TRITON_HBUTTON_QAM           = 0x00000010u;
	constexpr U32 TRITON_LBUTTON_R3            = 0x00000020u;
	constexpr U32 TRITON_LBUTTON_VIEW          = 0x00000040u;
	constexpr U32 TRITON_HBUTTON_R4            = 0x00000080u;
	constexpr U32 TRITON_LBUTTON_R5            = 0x00000100u;
	constexpr U32 TRITON_LBUTTON_R             = 0x00000200u;
	constexpr U32 TRITON_LBUTTON_DPAD_DOWN     = 0x00000400u;
	constexpr U32 TRITON_LBUTTON_DPAD_RIGHT    = 0x00000800u;
	constexpr U32 TRITON_LBUTTON_DPAD_LEFT     = 0x00001000u;
	constexpr U32 TRITON_LBUTTON_DPAD_UP       = 0x00002000u;
	constexpr U32 TRITON_LBUTTON_MENU          = 0x00004000u;
	constexpr U32 TRITON_LBUTTON_L3            = 0x00008000u;
	constexpr U32 TRITON_LBUTTON_STEAM         = 0x00010000u;
	constexpr U32 TRITON_HBUTTON_L4            = 0x00020000u;
	constexpr U32 TRITON_LBUTTON_L5            = 0x00040000u;
	constexpr U32 TRITON_LBUTTON_L             = 0x00080000u;
	constexpr U32 TRITON_RIGHT_TOUCHPAD_TOUCH  = 0x00200000u;
	constexpr U32 TRITON_RIGHT_TOUCHPAD_CLICK  = 0x00400000u;
	constexpr U32 TRITON_RIGHT_TRIGGER_CLICK   = 0x00800000u;
	constexpr U32 TRITON_LEFT_TOUCHPAD_TOUCH   = 0x02000000u;
	constexpr U32 TRITON_LEFT_TOUCHPAD_CLICK   = 0x04000000u;
	constexpr U32 TRITON_LEFT_TRIGGER_CLICK    = 0x08000000u;

	constexpr F64 TRITON_MAINTENANCE_INTERVAL_SEC = 3.0;
	constexpr F64 TRITON_RUMBLE_RESEND_INTERVAL_SEC = 0.04;

#pragma pack(push, 1)
	struct TritonStatePacket
	{
		U8  seqNum;
		U32 buttons;
		I16 triggerLeft;
		I16 triggerRight;
		I16 leftStickX;
		I16 leftStickY;
		I16 rightStickX;
		I16 rightStickY;
		I16 leftPadX;
		I16 leftPadY;
		U16 pressureLeft;
		I16 rightPadX;
		I16 rightPadY;
		U16 pressureRight;
	};

	struct TritonStatePacketTimestamp
	{
		U8  seqNum;
		U32 buttons;
		I16 triggerLeft;
		I16 triggerRight;
		I16 leftStickX;
		I16 leftStickY;
		I16 rightStickX;
		I16 rightStickY;
		U16 padTimestamp;
		I16 leftPadX;
		I16 leftPadY;
		U16 pressureLeft;
		I16 rightPadX;
		I16 rightPadY;
		U16 pressureRight;
	};

	struct TritonHapticRumblePacket
	{
		U8  reportId;
		U8  type;
		U16 intensity;
		U16 leftSpeed;
		I8  leftGain;
		U16 rightSpeed;
		I8  rightGain;
	};
#pragma pack(pop)

	struct GamepadSnapshot
	{
		F32 leftStickX = 0.0f;
		F32 leftStickY = 0.0f;
		F32 rightStickX = 0.0f;
		F32 rightStickY = 0.0f;
		F32 leftTrigger = 0.0f;
		F32 rightTrigger = 0.0f;
		F32 leftTrackpadX = 0.0f;
		F32 leftTrackpadY = 0.0f;
		F32 rightTrackpadX = 0.0f;
		F32 rightTrackpadY = 0.0f;

		bool a = false;
		bool b = false;
		bool x = false;
		bool y = false;
		bool leftShoulder = false;
		bool rightShoulder = false;
		bool leftTriggerBtn = false;
		bool rightTriggerBtn = false;
		bool view = false;
		bool menu = false;
		bool guide = false;
		bool misc = false;
		bool touchpad = false;
		bool leftTouchpadClick = false;
		bool rightTouchpadClick = false;
		bool l3 = false;
		bool r3 = false;
		bool dpadUp = false;
		bool dpadDown = false;
		bool dpadLeft = false;
		bool dpadRight = false;
		bool paddle1 = false;
		bool paddle2 = false;
		bool paddle3 = false;
		bool paddle4 = false;

		bool HasAnyActivity(F32 deadzone) const
		{
			return a || b || x || y || leftShoulder || rightShoulder ||
				leftTriggerBtn || rightTriggerBtn || view || menu || guide || misc ||
				touchpad || leftTouchpadClick || rightTouchpadClick || l3 || r3 ||
				dpadUp || dpadDown || dpadLeft || dpadRight ||
				paddle1 || paddle2 || paddle3 || paddle4 ||
				Math::Abs(leftStickX) > deadzone || Math::Abs(leftStickY) > deadzone ||
				Math::Abs(rightStickX) > deadzone || Math::Abs(rightStickY) > deadzone ||
				leftTrigger > 0.05f || rightTrigger > 0.05f ||
				Math::Abs(leftTrackpadX) > deadzone || Math::Abs(leftTrackpadY) > deadzone ||
				Math::Abs(rightTrackpadX) > deadzone || Math::Abs(rightTrackpadY) > deadzone;
		}
	};

	void ApplyRadialDeadzone(F32& x, F32& y, F32 deadzone)
	{
		const F32 mag = std::sqrt(x * x + y * y);
		if (mag <= deadzone)
		{
			x = 0.0f;
			y = 0.0f;
			return;
		}
		const F32 rescaled = Math::Clamp((mag - deadzone) / Math::Max(1.0f - deadzone, 0.001f), 0.0f, 1.0f);
		const F32 scale = rescaled / mag;
		x = Math::Clamp(x * scale, -1.0f, 1.0f);
		y = Math::Clamp(y * scale, -1.0f, 1.0f);
	}

	const char* ControllerTypeLabel(ControllerType type)
	{
		switch (type)
		{
		case ControllerType::Xbox:        return "Xbox (XInput)";
		case ControllerType::DualShock4:  return "DualShock 4";
		case ControllerType::DualSense:   return "DualSense";
		case ControllerType::SwitchPro:   return "Switch Pro";
		case ControllerType::SteamTriton: return "Steam Controller (Triton)";
		case ControllerType::SteamLegacy: return "Steam Controller (Legacy/Deck)";
		case ControllerType::GenericHID:  return "Generic HID";
		default:                          return "Unknown";
		}
	}

	F32 NormalizeHIDAxis(const GenericHIDAxis& axis, PHIDP_PREPARSED_DATA preparsedData, U8* rawData, UL32 dataSize, bool& outValid)
	{
		outValid = false;
		if (axis.isSigned)
		{
			LONG scaledVal = 0;
			if (HidP_GetScaledUsageValue(HidP_Input, axis.usagePage, 0, axis.usage, &scaledVal, preparsedData, (PCHAR)rawData, dataSize) == HIDP_STATUS_SUCCESS)
			{
				outValid = true;
				const F32 lo = (F32)axis.logicalMin;
				const F32 hi = (F32)axis.logicalMax;
				if (hi > lo)
				{
					const F32 mid = (hi + lo) * 0.5f;
					const F32 half = (hi - lo) * 0.5f;
					return Math::Clamp(((F32)scaledVal - mid) / half, -1.0f, 1.0f);
				}
			}
		}

		ULONG rawVal = 0;
		if (HidP_GetUsageValue(HidP_Input, axis.usagePage, 0, axis.usage, &rawVal, preparsedData, (PCHAR)rawData, dataSize) != HIDP_STATUS_SUCCESS)
		{
			return 0.0f;
		}
		outValid = true;

		if (axis.logicalMax > axis.logicalMin)
		{
			F64 lo = (F64)axis.logicalMin;
			F64 hi = (F64)axis.logicalMax;
			F64 v = (F64)rawVal;

			if (axis.logicalMin < 0 && axis.bitSize > 0 && axis.bitSize < 32)
			{
				const U32 signBit = 1u << (axis.bitSize - 1);
				if (rawVal & signBit)
				{
					const I32 signedV = (I32)(rawVal | (~0u << axis.bitSize));
					v = (F64)signedV;
				}
			}
			const F64 t = (v - lo) / (hi - lo);
			return Math::Clamp((F32)(t * 2.0 - 1.0), -1.0f, 1.0f);
		}

		const F64 maxVal = (axis.bitSize > 0 && axis.bitSize <= 31) ? (F64)((1u << axis.bitSize) - 1u) : 65535.0;
		return Math::Clamp((F32)(((F64)rawVal / maxVal) * 2.0 - 1.0), -1.0f, 1.0f);
	}
}

bool Input::useController = false;
U32 Input::activeController = 0;
F32 Input::stickDeadzone = 0.12f;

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
			SendSteamTritonFeature(controller, ID_TRITON_SET_DEFAULT_MAPPINGS);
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

	F32 newX = (F32)(p.x - (I32)Settings::WindowPositionX());
	F32 newY = (F32)(p.y - (I32)Settings::WindowPositionY());

	if (!Nihility::IsEditorMode())
	{
		Vector4 area = Renderer::RenderArea();
		newX -= area.x;
		newY -= area.y;
	}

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

void Input::UpdateConnectionStatus(void* deviceHandle, U64 status)
{
	for (U32 playerIndex = 0; playerIndex < 4 && playerIndex < controllers.Size(); ++playerIndex)
	{
		XINPUT_STATE state{};
		controllers[playerIndex].type = ControllerType::Xbox;
		controllers[playerIndex].connected = (XInputGetState(playerIndex, &state) == ERROR_SUCCESS);
	}

	if (status == GIDC_ARRIVAL) { ConnectHIDJoystick(deviceHandle); }
	else if (status == GIDC_REMOVAL) { DisconnectHIDJoystick(deviceHandle); }
}

void Input::ConnectHIDJoystick(void* deviceHandle)
{
	if (!deviceHandle) { return; }

	RID_DEVICE_INFO deviceInfo{};
	deviceInfo.cbSize = sizeof(deviceInfo);
	UINT deviceInfoSize = sizeof(deviceInfo);
	if (GetRawInputDeviceInfoW(deviceHandle, RIDI_DEVICEINFO, &deviceInfo, &deviceInfoSize) == (UINT)-1)
	{
		return;
	}
	if (deviceInfo.dwType != RIM_TYPEHID) { return; }

	WCHAR deviceName[512] = {};
	UINT deviceNameLength = CountOf32(deviceName);
	if (GetRawInputDeviceInfoW(deviceHandle, RIDI_DEVICENAME, deviceName, &deviceNameLength) == (UINT)-1)
	{
		return;
	}

	if (IsXboxController(deviceName)) { return; }

	const U32 vid = deviceInfo.hid.dwVendorId;
	const U32 pid = deviceInfo.hid.dwProductId;
	const U16 usagePage = deviceInfo.hid.usUsagePage;
	const U16 usage = deviceInfo.hid.usUsage;

	ControllerType type = ClassifyHIDController(vid, pid, usagePage, usage);
	if (type == ControllerType::Unknown) { return; }

	U32 joystickIndex = 4;
	while (joystickIndex < controllers.Size() && wcscmp(deviceName, controllers[joystickIndex].deviceName) != 0)
	{
		++joystickIndex;
	}

	if (joystickIndex == controllers.Size()) { controllers.Emplace(); }

	Controller& controller = controllers[joystickIndex];
	if (controller.connected && controller.deviceHandle == deviceHandle) { return; }

	controller.type = type;
	controller.vendorId = vid;
	controller.productId = pid;
	controller.usagePage = usagePage;
	controller.usage = usage;
	controller.deviceHandle = deviceHandle;
	controller.receivedRawInput = false;
	controller.readPending = false;
	controller.lizardModeDisabled = false;
	controller.lastMaintenanceTime = 0.0;
	controller.lastRumbleTime = 0.0;
	controller.genericLayout = GenericHIDLayout{};
	wcsncpy_s(controller.deviceName, Controller::maxNameLength, deviceName, _TRUNCATE);

	if (controller.outputFile && controller.outputFile != INVALID_HANDLE_VALUE)
	{
		CancelIoEx(controller.outputFile, nullptr);
		CloseHandle(controller.outputFile);
	}

	controller.outputFile = CreateFileW(deviceName, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
	if (controller.outputFile == INVALID_HANDLE_VALUE)
	{
		controller.outputFile = CreateFileW(deviceName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
	}
	if (controller.outputFile == INVALID_HANDLE_VALUE)
	{
		controller.outputFile = CreateFileW(deviceName, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	}

	if (!controller.overlapped.hEvent)
	{
		controller.overlapped.hEvent = CreateEventW(nullptr, TRUE, TRUE, nullptr);
	}
	if (!controller.readOverlapped.hEvent)
	{
		controller.readOverlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	}

	controller.productName[0] = L'\0';
	controller.manufacturerName[0] = L'\0';
	if (controller.outputFile != INVALID_HANDLE_VALUE)
	{
		HidD_GetProductString(controller.outputFile, controller.productName, Controller::maxNameLength * sizeof(CW));
		HidD_GetManufacturerString(controller.outputFile, controller.manufacturerName, Controller::maxNameLength * sizeof(CW));
	}

	if (type == ControllerType::GenericHID)
	{
		UINT preparsedSize = 0;
		GetRawInputDeviceInfo(deviceHandle, RIDI_PREPARSEDDATA, nullptr, &preparsedSize);
		if (preparsedSize > 0)
		{
			Vector<U8> preparsedBuf(preparsedSize, 0);
			if (GetRawInputDeviceInfo(deviceHandle, RIDI_PREPARSEDDATA, preparsedBuf.Data(), &preparsedSize) > 0)
			{
				InitGenericHIDLayout(controller, (PHIDP_PREPARSED_DATA)preparsedBuf.Data());
			}
		}
	}
	else if (type == ControllerType::SwitchPro)
	{
		InitSwitchPro(controller);
	}
	else if (type == ControllerType::SteamTriton)
	{
		controller.isBluetooth = (pid == PID_STEAM_TRITON_BLE);
		MaintainSteamTriton(controller);
	}

	controller.connected = true;

	String prodStr = controller.productName[0] ? ConvertString<C>(WStringView(controller.productName)) : String(ControllerTypeLabel(type));
	Logger::Info("Input: connected ", ControllerTypeLabel(type), " '", prodStr, "' (VID=0x", String::Format("{:04X}", vid), " PID=0x", String::Format("{:04X}", pid), " UP=0x", String::Format("{:04X}", usagePage), " U=0x", String::Format("{:02X}", usage), ")");
}

void Input::DisconnectHIDJoystick(void* deviceHandle)
{
	for (U32 i = 4; i < controllers.Size(); ++i)
	{
		if (deviceHandle == controllers[i].deviceHandle)
		{
			Controller& controller = controllers[i];
			if (controller.connected)
			{
				Logger::Info("Input: disconnected ", ControllerTypeLabel(controller.type));
			}
			controller.connected = false;
			controller.readPending = false;
			controller.receivedRawInput = false;
			if (controller.outputFile && controller.outputFile != INVALID_HANDLE_VALUE)
			{
				CancelIoEx(controller.outputFile, nullptr);
				CloseHandle(controller.outputFile);
				controller.outputFile = INVALID_HANDLE_VALUE;
			}
		}
	}
}

static void ApplyGamepadSnapshot(U32 controllerIndex, const GamepadSnapshot& rawSnap, F32 deadzone, U32& activeController, bool& useController,
	void (*updateBtn)(ButtonCode, bool), void (*updateAxis)(AxisCode, F32))
{
	GamepadSnapshot snap = rawSnap;
	ApplyRadialDeadzone(snap.leftStickX, snap.leftStickY, deadzone);
	ApplyRadialDeadzone(snap.rightStickX, snap.rightStickY, deadzone);
	ApplyRadialDeadzone(snap.leftTrackpadX, snap.leftTrackpadY, 0.02f);
	ApplyRadialDeadzone(snap.rightTrackpadX, snap.rightTrackpadY, 0.02f);

	const bool hasActivity = snap.HasAnyActivity(0.01f);
	if (hasActivity)
	{
		activeController = controllerIndex;
		useController = true;
	}
	else if (activeController != controllerIndex) { return; }

	updateBtn(ButtonCode::GamepadA, snap.a);
	updateBtn(ButtonCode::GamepadB, snap.b);
	updateBtn(ButtonCode::GamepadX, snap.x);
	updateBtn(ButtonCode::GamepadY, snap.y);
	updateBtn(ButtonCode::GamepadLeftShoulder, snap.leftShoulder);
	updateBtn(ButtonCode::GamepadRightShoulder, snap.rightShoulder);
	updateBtn(ButtonCode::GamepadLeftTrigger, snap.leftTriggerBtn || snap.leftTrigger > 0.75f);
	updateBtn(ButtonCode::GamepadRightTrigger, snap.rightTriggerBtn || snap.rightTrigger > 0.75f);
	updateBtn(ButtonCode::GamepadView, snap.view);
	updateBtn(ButtonCode::GamepadMenu, snap.menu);
	updateBtn(ButtonCode::GamepadGuide, snap.guide);
	updateBtn(ButtonCode::GamepadMisc, snap.misc);
	updateBtn(ButtonCode::GamepadTouchpad, snap.touchpad || snap.leftTouchpadClick || snap.rightTouchpadClick);
	updateBtn(ButtonCode::GamepadLeftTouchpadClick, snap.leftTouchpadClick);
	updateBtn(ButtonCode::GamepadRightTouchpadClick, snap.rightTouchpadClick);
	updateBtn(ButtonCode::GamepadLeftThumbstickButton, snap.l3);
	updateBtn(ButtonCode::GamepadRightThumbstickButton, snap.r3);

	updateBtn(ButtonCode::GamepadDPadUp, snap.dpadUp);
	updateBtn(ButtonCode::GamepadDPadDown, snap.dpadDown);
	updateBtn(ButtonCode::GamepadDPadLeft, snap.dpadLeft);
	updateBtn(ButtonCode::GamepadDPadRight, snap.dpadRight);

	updateBtn(ButtonCode::GamepadPaddle1, snap.paddle1);
	updateBtn(ButtonCode::GamepadPaddle2, snap.paddle2);
	updateBtn(ButtonCode::GamepadPaddle3, snap.paddle3);
	updateBtn(ButtonCode::GamepadPaddle4, snap.paddle4);

	updateBtn(ButtonCode::GamepadLeftThumbstickUp, snap.leftStickY > 0.75f);
	updateBtn(ButtonCode::GamepadLeftThumbstickDown, -snap.leftStickY > 0.75f);
	updateBtn(ButtonCode::GamepadLeftThumbstickLeft, -snap.leftStickX > 0.75f);
	updateBtn(ButtonCode::GamepadLeftThumbstickRight, snap.leftStickX > 0.75f);

	updateBtn(ButtonCode::GamepadRightThumbstickUp, snap.rightStickY > 0.75f);
	updateBtn(ButtonCode::GamepadRightThumbstickDown, -snap.rightStickY > 0.75f);
	updateBtn(ButtonCode::GamepadRightThumbstickLeft, -snap.rightStickX > 0.75f);
	updateBtn(ButtonCode::GamepadRightThumbstickRight, snap.rightStickX > 0.75f);

	updateAxis(AxisCode::LeftJoystickX, snap.leftStickX);
	updateAxis(AxisCode::LeftJoystickY, snap.leftStickY);
	updateAxis(AxisCode::RightJoystickX, snap.rightStickX);
	updateAxis(AxisCode::RightJoystickY, snap.rightStickY);
	updateAxis(AxisCode::LeftTrigger, snap.leftTrigger);
	updateAxis(AxisCode::RightTrigger, snap.rightTrigger);
	updateAxis(AxisCode::LeftTrackpadX, snap.leftTrackpadX);
	updateAxis(AxisCode::LeftTrackpadY, snap.leftTrackpadY);
	updateAxis(AxisCode::RightTrackpadX, snap.rightTrackpadX);
	updateAxis(AxisCode::RightTrackpadY, snap.rightTrackpadY);
}

void Input::UpdateDualshock4(U32 index, U8 rawData[], UL32 byteCount)
{
	U32 offset = 0;
	bool bluetooth = false;
	if (byteCount >= 78 && rawData[0] == 0x11)
	{
		offset = 2;
		bluetooth = true;
	}
	else if (byteCount >= 10 && rawData[0] == 0x01)
	{
		offset = 0;
		bluetooth = false;
	}
	else
	{
		return;
	}

	GamepadSnapshot snap{};
	snap.leftStickX   = rawData[offset + 1] / 255.0f * 2.0f - 1.0f;
	snap.leftStickY   = -(rawData[offset + 2] / 255.0f * 2.0f - 1.0f);
	snap.rightStickX  = rawData[offset + 3] / 255.0f * 2.0f - 1.0f;
	snap.rightStickY  = -(rawData[offset + 4] / 255.0f * 2.0f - 1.0f);
	snap.leftTrigger  = rawData[offset + 8] / 255.0f;
	snap.rightTrigger = rawData[offset + 9] / 255.0f;

	const U8 dpad = rawData[offset + 5] & 0x0F;
	snap.dpadUp    = (dpad == 0 || dpad == 1 || dpad == 7);
	snap.dpadRight = (dpad == 1 || dpad == 2 || dpad == 3);
	snap.dpadDown  = (dpad == 3 || dpad == 4 || dpad == 5);
	snap.dpadLeft  = (dpad == 5 || dpad == 6 || dpad == 7);

	snap.x = (rawData[offset + 5] & 0x10) != 0; // Square
	snap.a = (rawData[offset + 5] & 0x20) != 0; // Cross
	snap.b = (rawData[offset + 5] & 0x40) != 0; // Circle
	snap.y = (rawData[offset + 5] & 0x80) != 0; // Triangle

	snap.leftShoulder  = (rawData[offset + 6] & 0x01) != 0; // L1
	snap.rightShoulder = (rawData[offset + 6] & 0x02) != 0; // R1
	snap.view          = (rawData[offset + 6] & 0x10) != 0; // Share
	snap.menu          = (rawData[offset + 6] & 0x20) != 0; // Options
	snap.l3            = (rawData[offset + 6] & 0x40) != 0; // L3
	snap.r3            = (rawData[offset + 6] & 0x80) != 0; // R3

	snap.guide    = (rawData[offset + 7] & 0x01) != 0; // PS
	snap.touchpad = (rawData[offset + 7] & 0x02) != 0; // Touchpad click

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);

	Controller& controller = controllers[index];
	controller.isBluetooth = bluetooth;

	if (!controller.outputFile || controller.outputFile == INVALID_HANDLE_VALUE) { return; }

	memset(controller.outputBuffer, 0, sizeof(controller.outputBuffer));

	I32 headerSize = 0;
	I32 outputByteCount = 0;
	if (!bluetooth)
	{
		outputByteCount = 32;
		controller.outputBuffer[0] = 0x05;
		controller.outputBuffer[1] = 0xFF;
	}
	else
	{
		outputByteCount = 78;
		controller.outputBuffer[0] = 0xA2;
		controller.outputBuffer[1] = 0x11;
		controller.outputBuffer[2] = 0xC0;
		controller.outputBuffer[4] = 0x07;
		headerSize = 1;
	}

	controller.outputBuffer[4 + offset + headerSize] = (U8)(controller.rightRumble * 0xFF);
	controller.outputBuffer[5 + offset + headerSize] = (U8)(controller.leftRumble * 0xFF);
	controller.outputBuffer[6 + offset + headerSize] = (U8)(controller.ledRed * 0xFF);
	controller.outputBuffer[7 + offset + headerSize] = (U8)(controller.ledGreen * 0xFF);
	controller.outputBuffer[8 + offset + headerSize] = (U8)(controller.ledBlue * 0xFF);

	if (bluetooth)
	{
		U32 crc = Hashing::CRC32(controller.outputBuffer, 75);
		memcpy(controller.outputBuffer + 75, &crc, sizeof(crc));
	}

	UL32 bytesTransferred = 0;
	if (GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &bytesTransferred, false))
	{
		WriteFile(controller.outputFile, (void*)(controller.outputBuffer + headerSize), outputByteCount, 0, (LPOVERLAPPED)&controller.overlapped);
	}
}

void Input::UpdateDualsense(U32 index, U8 rawData[], UL32 byteCount)
{
	if (byteCount < 11) { return; }
	const bool bluetooth = (rawData[0] == 0x31);
	if (rawData[0] != 0x01 && !bluetooth) { return; }

	const U32 offset = bluetooth ? 2u : 0u;
	if (byteCount <= offset + 10) { return; }

	GamepadSnapshot snap{};
	snap.leftStickX   = rawData[1 + offset] / 255.0f * 2.0f - 1.0f;
	snap.leftStickY   = -(rawData[2 + offset] / 255.0f * 2.0f - 1.0f);
	snap.rightStickX  = rawData[3 + offset] / 255.0f * 2.0f - 1.0f;
	snap.rightStickY  = -(rawData[4 + offset] / 255.0f * 2.0f - 1.0f);
	snap.leftTrigger  = rawData[5 + offset] / 255.0f;
	snap.rightTrigger = rawData[6 + offset] / 255.0f;

	const U8 dpad = rawData[8 + offset] & 0x0F;
	snap.dpadUp    = (dpad == 0 || dpad == 1 || dpad == 7);
	snap.dpadRight = (dpad == 1 || dpad == 2 || dpad == 3);
	snap.dpadDown  = (dpad == 3 || dpad == 4 || dpad == 5);
	snap.dpadLeft  = (dpad == 5 || dpad == 6 || dpad == 7);

	snap.x = (rawData[8 + offset] & 0x10) != 0; // Square
	snap.a = (rawData[8 + offset] & 0x20) != 0; // Cross
	snap.b = (rawData[8 + offset] & 0x40) != 0; // Circle
	snap.y = (rawData[8 + offset] & 0x80) != 0; // Triangle

	snap.leftShoulder  = (rawData[9 + offset] & 0x01) != 0; // L1
	snap.rightShoulder = (rawData[9 + offset] & 0x02) != 0; // R1
	snap.view          = (rawData[9 + offset] & 0x10) != 0; // Create
	snap.menu          = (rawData[9 + offset] & 0x20) != 0; // Options
	snap.l3            = (rawData[9 + offset] & 0x40) != 0; // L3
	snap.r3            = (rawData[9 + offset] & 0x80) != 0; // R3

	snap.guide    = (rawData[10 + offset] & 0x01) != 0; // PS
	snap.touchpad = (rawData[10 + offset] & 0x02) != 0; // Touchpad click
	snap.misc     = (rawData[10 + offset] & 0x04) != 0; // Mute

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);

	Controller& controller = controllers[index];
	controller.isBluetooth = bluetooth;
	SendDualsenseOutput(controller, false);
}

void Input::InitSwitchPro(Controller& controller)
{
	if (!controller.outputFile || controller.outputFile == INVALID_HANDLE_VALUE) { return; }

	U8 handshake[2] = { 0x80, 0x02 };
	DWORD written = 0;
	WriteFile(controller.outputFile, handshake, sizeof(handshake), &written, (LPOVERLAPPED)&controller.overlapped);
	GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &written, true);

	U8 startHid[2] = { 0x80, 0x04 };
	WriteFile(controller.outputFile, startHid, sizeof(startHid), &written, (LPOVERLAPPED)&controller.overlapped);
	GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &written, true);

	U8 subcmd[49]{};
	subcmd[0] = 0x01;
	subcmd[1] = controller.switchPacketCounter++ & 0x0F;
	subcmd[10] = 0x03;
	subcmd[11] = 0x30;
	WriteFile(controller.outputFile, subcmd, sizeof(subcmd), &written, (LPOVERLAPPED)&controller.overlapped);
	GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &written, true);
}

void Input::UpdateSwitchPro(U32 index, U8 rawData[], UL32 byteCount)
{
	if (byteCount < 12) { return; }

	GamepadSnapshot snap{};

	if (rawData[0] == 0x30 && byteCount >= 12)
	{
		const U8 bRight  = rawData[3];
		const U8 bShared = rawData[4];
		const U8 bLeft   = rawData[5];

		snap.x             = (bRight & 0x01) != 0; // Switch Y (West)
		snap.y             = (bRight & 0x02) != 0; // Switch X (North)
		snap.a             = (bRight & 0x04) != 0; // Switch B (South)
		snap.b             = (bRight & 0x08) != 0; // Switch A (East)
		snap.rightShoulder = (bRight & 0x40) != 0; // R
		snap.rightTriggerBtn = (bRight & 0x80) != 0; // ZR
		snap.rightTrigger  = snap.rightTriggerBtn ? 1.0f : 0.0f;

		snap.view  = (bShared & 0x01) != 0; // Minus
		snap.menu  = (bShared & 0x02) != 0; // Plus
		snap.r3    = (bShared & 0x04) != 0;
		snap.l3    = (bShared & 0x08) != 0;
		snap.guide = (bShared & 0x10) != 0; // Home
		snap.misc  = (bShared & 0x20) != 0; // Capture

		snap.dpadDown     = (bLeft & 0x01) != 0;
		snap.dpadUp       = (bLeft & 0x02) != 0;
		snap.dpadRight    = (bLeft & 0x04) != 0;
		snap.dpadLeft     = (bLeft & 0x08) != 0;
		snap.leftShoulder = (bLeft & 0x40) != 0; // L
		snap.leftTriggerBtn = (bLeft & 0x80) != 0; // ZL
		snap.leftTrigger  = snap.leftTriggerBtn ? 1.0f : 0.0f;

		const U16 lx = (U16)(rawData[6] | ((rawData[7] & 0x0F) << 8));
		const U16 ly = (U16)((rawData[7] >> 4) | (rawData[8] << 4));
		const U16 rx = (U16)(rawData[9] | ((rawData[10] & 0x0F) << 8));
		const U16 ry = (U16)((rawData[10] >> 4) | (rawData[11] << 4));

		snap.leftStickX  = Math::Clamp(((F32)lx - 2048.0f) / 1500.0f, -1.0f, 1.0f);
		snap.leftStickY  = Math::Clamp(((F32)ly - 2048.0f) / 1500.0f, -1.0f, 1.0f);
		snap.rightStickX = Math::Clamp(((F32)rx - 2048.0f) / 1500.0f, -1.0f, 1.0f);
		snap.rightStickY = Math::Clamp(((F32)ry - 2048.0f) / 1500.0f, -1.0f, 1.0f);
	}
	else if (rawData[0] == 0x3F && byteCount >= 12)
	{
		const U8 b1 = rawData[1];
		const U8 b2 = rawData[2];
		const U8 hat = rawData[3] & 0x0F;

		snap.a             = (b1 & 0x01) != 0; // B (South)
		snap.b             = (b1 & 0x02) != 0; // A (East)
		snap.x             = (b1 & 0x04) != 0; // Y (West)
		snap.y             = (b1 & 0x08) != 0; // X (North)
		snap.leftShoulder  = (b1 & 0x10) != 0;
		snap.rightShoulder = (b1 & 0x20) != 0;
		snap.leftTriggerBtn  = (b1 & 0x40) != 0;
		snap.rightTriggerBtn = (b1 & 0x80) != 0;
		snap.leftTrigger   = snap.leftTriggerBtn ? 1.0f : 0.0f;
		snap.rightTrigger  = snap.rightTriggerBtn ? 1.0f : 0.0f;

		snap.view  = (b2 & 0x01) != 0;
		snap.menu  = (b2 & 0x02) != 0;
		snap.l3    = (b2 & 0x04) != 0;
		snap.r3    = (b2 & 0x08) != 0;
		snap.guide = (b2 & 0x10) != 0;
		snap.misc  = (b2 & 0x20) != 0;

		snap.dpadUp    = (hat == 0 || hat == 1 || hat == 7);
		snap.dpadRight = (hat == 1 || hat == 2 || hat == 3);
		snap.dpadDown  = (hat == 3 || hat == 4 || hat == 5);
		snap.dpadLeft  = (hat == 5 || hat == 6 || hat == 7);

		const U16 lx = (U16)(rawData[4] | (rawData[5] << 8));
		const U16 ly = (U16)(rawData[6] | (rawData[7] << 8));
		const U16 rx = (U16)(rawData[8] | (rawData[9] << 8));
		const U16 ry = (U16)(rawData[10] | (rawData[11] << 8));

		snap.leftStickX  = (lx / 65535.0f) * 2.0f - 1.0f;
		snap.leftStickY  = -((ly / 65535.0f) * 2.0f - 1.0f);
		snap.rightStickX = (rx / 65535.0f) * 2.0f - 1.0f;
		snap.rightStickY = -((ry / 65535.0f) * 2.0f - 1.0f);
	}
	else
	{
		return;
	}

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);
}

void Input::SendSteamTritonFeature(Controller& controller, U8 cmdId, const U8* payload, U8 payloadLen)
{
	if (!controller.outputFile || controller.outputFile == INVALID_HANDLE_VALUE) { return; }

	U8 buf[65]{};
	buf[0] = 0x00;
	buf[1] = cmdId;
	buf[2] = payloadLen;
	if (payload && payloadLen > 0 && payloadLen <= 62)
	{
		memcpy(&buf[3], payload, payloadLen);
	}
	HidD_SetFeature(controller.outputFile, buf, sizeof(buf));
}

void Input::MaintainSteamTriton(Controller& controller)
{
	SendSteamTritonFeature(controller, ID_TRITON_CLEAR_DIGITAL_MAPPINGS);
	controller.lizardModeDisabled = true;
	controller.lastMaintenanceTime = Time::AbsoluteTime();
}

void Input::SendSteamTritonRumble(Controller& controller)
{
	if (!controller.outputFile || controller.outputFile == INVALID_HANDLE_VALUE) { return; }

	TritonHapticRumblePacket pkt{};
	pkt.reportId = ID_TRITON_OUT_HAPTIC_RUMBLE;
	pkt.type = 0;
	const F32 maxStrength = Math::Max(controller.leftRumble, controller.rightRumble);
	pkt.intensity = (U16)Math::Clamp(maxStrength * 32767.0f, 0.0f, 32767.0f);
	pkt.leftSpeed = (U16)Math::Clamp(controller.leftRumble * 65535.0f, 0.0f, 65535.0f);
	pkt.leftGain = 0;
	pkt.rightSpeed = (U16)Math::Clamp(controller.rightRumble * 65535.0f, 0.0f, 65535.0f);
	pkt.rightGain = 0;

	UL32 bytesTransferred = 0;
	if (GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &bytesTransferred, false))
	{
		WriteFile(controller.outputFile, &pkt, sizeof(pkt), nullptr, (LPOVERLAPPED)&controller.overlapped);
	}
	controller.lastRumbleTime = Time::AbsoluteTime();
}

void Input::UpdateSteamTriton(U32 index, U8 rawData[], UL32 byteCount)
{
	if (byteCount < 1 + sizeof(TritonStatePacket)) { return; }

	const U8 reportId = rawData[0];
	U32 buttons = 0;
	I16 trigL = 0, trigR = 0;
	I16 lsX = 0, lsY = 0, rsX = 0, rsY = 0;
	I16 lpX = 0, lpY = 0, rpX = 0, rpY = 0;

	if (reportId == ID_TRITON_CONTROLLER_STATE || reportId == ID_TRITON_CONTROLLER_STATE_BLE)
	{
		const TritonStatePacket* pkt = reinterpret_cast<const TritonStatePacket*>(rawData + 1);
		buttons = pkt->buttons;
		trigL = pkt->triggerLeft;
		trigR = pkt->triggerRight;
		lsX = pkt->leftStickX;
		lsY = pkt->leftStickY;
		rsX = pkt->rightStickX;
		rsY = pkt->rightStickY;
		lpX = pkt->leftPadX;
		lpY = pkt->leftPadY;
		rpX = pkt->rightPadX;
		rpY = pkt->rightPadY;
	}
	else if (reportId == ID_TRITON_CONTROLLER_STATE_TIMESTAMP && byteCount >= 1 + sizeof(TritonStatePacketTimestamp))
	{
		const TritonStatePacketTimestamp* pkt = reinterpret_cast<const TritonStatePacketTimestamp*>(rawData + 1);
		buttons = pkt->buttons;
		trigL = pkt->triggerLeft;
		trigR = pkt->triggerRight;
		lsX = pkt->leftStickX;
		lsY = pkt->leftStickY;
		rsX = pkt->rightStickX;
		rsY = pkt->rightStickY;
		lpX = pkt->leftPadX;
		lpY = pkt->leftPadY;
		rpX = pkt->rightPadX;
		rpY = pkt->rightPadY;
	}
	else
	{
		return;
	}

	GamepadSnapshot snap{};
	snap.a = (buttons & TRITON_LBUTTON_A) != 0;
	snap.b = (buttons & TRITON_LBUTTON_B) != 0;
	snap.x = (buttons & TRITON_LBUTTON_X) != 0;
	snap.y = (buttons & TRITON_LBUTTON_Y) != 0;

	snap.leftShoulder  = (buttons & TRITON_LBUTTON_L) != 0;
	snap.rightShoulder = (buttons & TRITON_LBUTTON_R) != 0;
	snap.leftTriggerBtn  = (buttons & TRITON_LEFT_TRIGGER_CLICK) != 0;
	snap.rightTriggerBtn = (buttons & TRITON_RIGHT_TRIGGER_CLICK) != 0;

	snap.dpadUp    = (buttons & TRITON_LBUTTON_DPAD_UP) != 0;
	snap.dpadDown  = (buttons & TRITON_LBUTTON_DPAD_DOWN) != 0;
	snap.dpadLeft  = (buttons & TRITON_LBUTTON_DPAD_LEFT) != 0;
	snap.dpadRight = (buttons & TRITON_LBUTTON_DPAD_RIGHT) != 0;

	snap.view  = (buttons & TRITON_LBUTTON_VIEW) != 0;
	snap.menu  = (buttons & TRITON_LBUTTON_MENU) != 0;
	snap.guide = (buttons & TRITON_LBUTTON_STEAM) != 0;
	snap.misc  = (buttons & TRITON_HBUTTON_QAM) != 0;

	snap.l3 = (buttons & TRITON_LBUTTON_L3) != 0;
	snap.r3 = (buttons & TRITON_LBUTTON_R3) != 0;

	snap.paddle1 = (buttons & TRITON_HBUTTON_L4) != 0;
	snap.paddle2 = (buttons & TRITON_HBUTTON_R4) != 0;
	snap.paddle3 = (buttons & TRITON_LBUTTON_L5) != 0;
	snap.paddle4 = (buttons & TRITON_LBUTTON_R5) != 0;

	snap.leftTouchpadClick  = (buttons & TRITON_LEFT_TOUCHPAD_CLICK) != 0;
	snap.rightTouchpadClick = (buttons & TRITON_RIGHT_TOUCHPAD_CLICK) != 0;
	snap.touchpad           = snap.leftTouchpadClick || snap.rightTouchpadClick;

	snap.leftTrigger  = Math::Clamp((F32)trigL / 32767.0f, 0.0f, 1.0f);
	snap.rightTrigger = Math::Clamp((F32)trigR / 32767.0f, 0.0f, 1.0f);

	snap.leftStickX  = Math::Clamp((F32)lsX / 32767.0f, -1.0f, 1.0f);
	snap.leftStickY  = Math::Clamp((F32)lsY / 32767.0f, -1.0f, 1.0f);
	snap.rightStickX = Math::Clamp((F32)rsX / 32767.0f, -1.0f, 1.0f);
	snap.rightStickY = Math::Clamp((F32)rsY / 32767.0f, -1.0f, 1.0f);

	if (buttons & TRITON_LEFT_TOUCHPAD_TOUCH)
	{
		snap.leftTrackpadX = Math::Clamp((F32)lpX / 32767.0f, -1.0f, 1.0f);
		snap.leftTrackpadY = Math::Clamp((F32)lpY / 32767.0f, -1.0f, 1.0f);
	}
	if (buttons & TRITON_RIGHT_TOUCHPAD_TOUCH)
	{
		snap.rightTrackpadX = Math::Clamp((F32)rpX / 32767.0f, -1.0f, 1.0f);
		snap.rightTrackpadY = Math::Clamp((F32)rpY / 32767.0f, -1.0f, 1.0f);
	}

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);
}

void Input::UpdateSteamLegacy(U32 index, U8 rawData[], UL32 byteCount)
{
	const U32 base = (rawData[0] == 0x00 && byteCount >= 65) ? 1u : 0u;
	if (byteCount < base + 24) { return; }

	const U8 packetType = rawData[base + 2];
	if (packetType != 0x01 && packetType != 0x09) { return; }

	const U8 b0 = rawData[base + 8];
	const U8 b1 = rawData[base + 9];
	const U8 b2 = rawData[base + 10];

	GamepadSnapshot snap{};
	snap.rightTriggerBtn = (b0 & 0x01) != 0;
	snap.leftTriggerBtn  = (b0 & 0x02) != 0;
	snap.rightShoulder   = (b0 & 0x04) != 0;
	snap.leftShoulder    = (b0 & 0x08) != 0;
	snap.y               = (b0 & 0x10) != 0;
	snap.b               = (b0 & 0x20) != 0;
	snap.x               = (b0 & 0x40) != 0;
	snap.a               = (b0 & 0x80) != 0;

	snap.dpadUp    = (b1 & 0x01) != 0;
	snap.dpadRight = (b1 & 0x02) != 0;
	snap.dpadLeft  = (b1 & 0x04) != 0;
	snap.dpadDown  = (b1 & 0x08) != 0;
	snap.view      = (b1 & 0x10) != 0;
	snap.guide     = (b1 & 0x20) != 0;
	snap.menu      = (b1 & 0x40) != 0;
	snap.paddle1   = (b1 & 0x80) != 0;

	snap.paddle2 = (b2 & 0x01) != 0;
	snap.l3      = (b2 & 0x40) != 0;

	if (packetType == 0x01)
	{
		snap.leftTrigger  = rawData[base + 11] / 255.0f;
		snap.rightTrigger = rawData[base + 12] / 255.0f;

		I16 lx = 0, ly = 0, rx = 0, ry = 0;
		memcpy(&lx, &rawData[base + 16], sizeof(I16));
		memcpy(&ly, &rawData[base + 18], sizeof(I16));
		memcpy(&rx, &rawData[base + 20], sizeof(I16));
		memcpy(&ry, &rawData[base + 22], sizeof(I16));

		snap.leftStickX  = Math::Clamp(lx / 32767.0f, -1.0f, 1.0f);
		snap.leftStickY  = Math::Clamp(ly / 32767.0f, -1.0f, 1.0f);
		snap.rightStickX = Math::Clamp(rx / 32767.0f, -1.0f, 1.0f);
		snap.rightStickY = Math::Clamp(ry / 32767.0f, -1.0f, 1.0f);
	}
	else if (packetType == 0x09 && byteCount >= base + 56)
	{
		U16 trigL = 0, trigR = 0;
		I16 lx = 0, ly = 0, rx = 0, ry = 0;
		memcpy(&trigL, &rawData[base + 44], sizeof(U16));
		memcpy(&trigR, &rawData[base + 46], sizeof(U16));
		memcpy(&lx, &rawData[base + 48], sizeof(I16));
		memcpy(&ly, &rawData[base + 50], sizeof(I16));
		memcpy(&rx, &rawData[base + 52], sizeof(I16));
		memcpy(&ry, &rawData[base + 54], sizeof(I16));

		snap.leftTrigger  = Math::Clamp(trigL / 32767.0f, 0.0f, 1.0f);
		snap.rightTrigger = Math::Clamp(trigR / 32767.0f, 0.0f, 1.0f);
		snap.leftStickX   = Math::Clamp(lx / 32767.0f, -1.0f, 1.0f);
		snap.leftStickY   = Math::Clamp(ly / 32767.0f, -1.0f, 1.0f);
		snap.rightStickX  = Math::Clamp(rx / 32767.0f, -1.0f, 1.0f);
		snap.rightStickY  = Math::Clamp(ry / 32767.0f, -1.0f, 1.0f);
	}

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);
}

void Input::PollHIDControllers()
{
	const F64 now = Time::AbsoluteTime();

	for (U32 i = 4; i < controllers.Size(); ++i)
	{
		Controller& controller = controllers[i];
		if (!controller.connected) { continue; }

		if (controller.type == ControllerType::SteamTriton)
		{
			if (now - controller.lastMaintenanceTime >= TRITON_MAINTENANCE_INTERVAL_SEC)
			{
				MaintainSteamTriton(controller);
			}

			if ((controller.leftRumble > 0.001f || controller.rightRumble > 0.001f) &&
				(now - controller.lastRumbleTime >= TRITON_RUMBLE_RESEND_INTERVAL_SEC))
			{
				SendSteamTritonRumble(controller);
			}

			if (!controller.receivedRawInput && controller.outputFile && controller.outputFile != INVALID_HANDLE_VALUE)
			{
				for (U32 guard = 0; guard < 8; ++guard)
				{
					DWORD bytesRead = 0;
					if (controller.readPending)
					{
						if (!GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.readOverlapped, &bytesRead, FALSE))
						{
							break;
						}
						controller.readPending = false;
						if (bytesRead > 0)
						{
							UpdateSteamTriton(i, controller.inputBuffer, bytesRead);
						}
					}

					ResetEvent(controller.readOverlapped.hEvent);
					if (ReadFile(controller.outputFile, controller.inputBuffer, sizeof(controller.inputBuffer), &bytesRead, (LPOVERLAPPED)&controller.readOverlapped))
					{
						if (bytesRead > 0)
						{
							UpdateSteamTriton(i, controller.inputBuffer, bytesRead);
						}
					}
					else if (GetLastError() == ERROR_IO_PENDING)
					{
						controller.readPending = true;
						break;
					}
					else
					{
						break;
					}
				}
			}
		}
	}
}

void Input::SendDualsenseOutput(Controller& controller, bool waitForCompletion)
{
	if (!controller.outputFile || controller.outputFile == INVALID_HANDLE_VALUE) { return; }

	memset(controller.outputBuffer, 0, sizeof(controller.outputBuffer));

	const bool bluetooth = controller.isBluetooth;
	U32 offset = 0;
	I32 headerSize = 0;
	I32 outputByteCount = 0;
	if (bluetooth)
	{
		offset = 2;
		headerSize = 1;
		outputByteCount = 78;
		controller.outputBuffer[0] = 0xA2;
		controller.outputBuffer[1] = 0x31;
		controller.outputBuffer[2] = 0x02;
	}
	else
	{
		offset = 1;
		headerSize = 0;
		outputByteCount = 48;
		controller.outputBuffer[0] = 0x02;
	}

	controller.outputBuffer[0 + offset + headerSize] |= 0x0F;
	controller.outputBuffer[1 + offset + headerSize] |= 0x04;
	controller.outputBuffer[38 + offset + headerSize] |= 0x04;

	controller.outputBuffer[3 + offset + headerSize] = (BYTE)(controller.leftRumble * 0xFF);
	controller.outputBuffer[2 + offset + headerSize] = (BYTE)(controller.rightRumble * 0xFF);

	SetDualsenseTriggerEffect(controller.outputBuffer + 10 + offset + headerSize, controller.rightTriggerEffect);
	SetDualsenseTriggerEffect(controller.outputBuffer + 21 + offset + headerSize, controller.leftTriggerEffect);

	controller.outputBuffer[44 + offset + headerSize] = (BYTE)(controller.ledRed * 0xFF);
	controller.outputBuffer[45 + offset + headerSize] = (BYTE)(controller.ledGreen * 0xFF);
	controller.outputBuffer[46 + offset + headerSize] = (BYTE)(controller.ledBlue * 0xFF);

	if (bluetooth)
	{
		U32 crc = Hashing::CRC32(controller.outputBuffer, 74);
		memcpy(controller.outputBuffer + 74, &crc, sizeof(crc));
	}

	UL32 bytesTransferred = 0;
	if (waitForCompletion || GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &bytesTransferred, false))
	{
		WriteFile(controller.outputFile, (void*)(controller.outputBuffer + headerSize), outputByteCount, 0, (LPOVERLAPPED)&controller.overlapped);
		if (waitForCompletion)
		{
			GetOverlappedResult(controller.outputFile, (LPOVERLAPPED)&controller.overlapped, &bytesTransferred, true);
		}
	}
}

void Input::FlushControllerEffects()
{
	for (U32 playerIndex = 0; playerIndex < 4 && playerIndex < controllers.Size(); ++playerIndex)
	{
		Controller& controller = controllers[playerIndex];
		if (!controller.connected) { continue; }

		XINPUT_VIBRATION vibration{};
		vibration.wLeftMotorSpeed = (WORD)(controller.leftRumble * 0xFFFF);
		vibration.wRightMotorSpeed = (WORD)(controller.rightRumble * 0xFFFF);
		XInputSetState(playerIndex, &vibration);
	}

	for (U32 i = 4; i < controllers.Size(); ++i)
	{
		Controller& controller = controllers[i];
		if (!controller.connected) { continue; }

		if (controller.type == ControllerType::DualSense)
		{
			SendDualsenseOutput(controller, true);
		}
		else if (controller.type == ControllerType::SteamTriton)
		{
			SendSteamTritonRumble(controller);
		}
	}
}

void Input::UpdateXboxControllers()
{
	for (U32 playerIndex = 0; playerIndex < 4 && playerIndex < controllers.Size(); ++playerIndex)
	{
		Controller& controller = controllers[playerIndex];
		XINPUT_STATE xinput{};
		if (controller.connected && XInputGetState(playerIndex, &xinput) == ERROR_SUCCESS)
		{
			GamepadSnapshot snap{};
			snap.leftStickX   = Math::Clamp(xinput.Gamepad.sThumbLX / 32767.0f, -1.0f, 1.0f);
			snap.leftStickY   = Math::Clamp(xinput.Gamepad.sThumbLY / 32767.0f, -1.0f, 1.0f);
			snap.rightStickX  = Math::Clamp(xinput.Gamepad.sThumbRX / 32767.0f, -1.0f, 1.0f);
			snap.rightStickY  = Math::Clamp(xinput.Gamepad.sThumbRY / 32767.0f, -1.0f, 1.0f);
			snap.leftTrigger  = xinput.Gamepad.bLeftTrigger / 255.0f;
			snap.rightTrigger = xinput.Gamepad.bRightTrigger / 255.0f;

			snap.a             = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_A) != 0;
			snap.b             = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_B) != 0;
			snap.x             = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_X) != 0;
			snap.y             = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_Y) != 0;
			snap.leftShoulder  = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
			snap.rightShoulder = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
			snap.view          = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_BACK) != 0;
			snap.menu          = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_START) != 0;
			snap.l3            = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
			snap.r3            = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;

			snap.dpadUp    = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_UP) != 0;
			snap.dpadDown  = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
			snap.dpadLeft  = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
			snap.dpadRight = (xinput.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;

			ApplyGamepadSnapshot(playerIndex, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);

			XINPUT_VIBRATION vibration{};
			vibration.wLeftMotorSpeed = (WORD)(controller.leftRumble * 0xFFFF);
			vibration.wRightMotorSpeed = (WORD)(controller.rightRumble * 0xFFFF);
			XInputSetState(playerIndex, &vibration);
		}
		else
		{
			controller.connected = false;
		}
	}
}

void Input::InitGenericHIDLayout(Controller& controller, PHIDP_PREPARSED_DATA preparsedData)
{
	GenericHIDLayout& layout = controller.genericLayout;
	layout.axes.Clear();
	layout.buttonRanges.Clear();
	layout.hasHat = false;
	layout.axesCalibrated = false;
	layout.swapZRxTriggerLayout = false;

	HIDP_CAPS caps{};
	if (HidP_GetCaps(preparsedData, &caps) != HIDP_STATUS_SUCCESS) { return; }

	if (caps.NumberInputValueCaps > 0)
	{
		USHORT numValues = caps.NumberInputValueCaps;
		Vector<HIDP_VALUE_CAPS> valueCaps(numValues, {});
		if (HidP_GetValueCaps(HidP_Input, valueCaps.Data(), &numValues, preparsedData) == HIDP_STATUS_SUCCESS)
		{
			for (USHORT i = 0; i < numValues; ++i)
			{
				const HIDP_VALUE_CAPS& vc = valueCaps[i];
				const U16 uMin = vc.IsRange ? vc.Range.UsageMin : vc.NotRange.Usage;
				const U16 uMax = vc.IsRange ? vc.Range.UsageMax : vc.NotRange.Usage;

				for (U16 usage = uMin; usage <= uMax; ++usage)
				{
					GenericHIDAxis axis{};
					axis.usagePage = vc.UsagePage;
					axis.usage = usage;
					axis.bitSize = vc.BitSize;
					axis.logicalMin = (I32)vc.LogicalMin;
					axis.logicalMax = (I32)vc.LogicalMax;
					axis.isSigned = (vc.LogicalMin < 0);
					axis.hasNull = (vc.HasNull != 0);

					if (vc.UsagePage == HID_USAGE_PAGE_GENERIC && usage == HID_USAGE_GENERIC_HATSWITCH)
					{
						layout.hasHat = true;
						layout.hatAxis = axis;
					}
					else if ((vc.UsagePage == HID_USAGE_PAGE_GENERIC && usage >= 0x30 && usage <= 0x37) ||
						(vc.UsagePage == HID_USAGE_PAGE_SIMULATION && (usage == 0xC4 || usage == 0xC5)))
					{
						layout.axes.Push(axis);
					}
				}
			}
		}
	}

	if (caps.NumberInputButtonCaps > 0)
	{
		USHORT numBtns = caps.NumberInputButtonCaps;
		Vector<HIDP_BUTTON_CAPS> buttonCaps(numBtns, {});
		if (HidP_GetButtonCaps(HidP_Input, buttonCaps.Data(), &numBtns, preparsedData) == HIDP_STATUS_SUCCESS)
		{
			for (USHORT i = 0; i < numBtns; ++i)
			{
				const HIDP_BUTTON_CAPS& bc = buttonCaps[i];
				if (bc.UsagePage != HID_USAGE_PAGE_BUTTON && bc.UsagePage != HID_USAGE_PAGE_CONSUMER) { continue; }

				GenericHIDButtonRange range{};
				range.usagePage = bc.UsagePage;
				range.usageMin = bc.IsRange ? bc.Range.UsageMin : bc.NotRange.Usage;
				range.usageMax = bc.IsRange ? bc.Range.UsageMax : bc.NotRange.Usage;
				layout.buttonRanges.Push(range);
			}
		}
	}

	layout.initialized = true;
}

void Input::ParseGenericController(U32 index, U8 rawData[], UL32 dataSize, PHIDP_PREPARSED_DATA preparsedData)
{
	Controller& controller = controllers[index];
	GenericHIDLayout& layout = controller.genericLayout;
	if (!layout.initialized)
	{
		InitGenericHIDLayout(controller, preparsedData);
		if (!layout.initialized) { return; }
	}

	GamepadSnapshot snap{};

	F32 axisX = 0.0f, axisY = 0.0f, axisZ = 0.0f, axisRx = 0.0f, axisRy = 0.0f, axisRz = 0.0f;
	bool hasZ = false, hasRx = false, hasRy = false, hasRz = false;
	bool hasSimBrake = false, hasSimAccel = false;
	F32 simBrake = 0.0f, simAccel = 0.0f;

	for (GenericHIDAxis& axis : layout.axes)
	{
		bool valid = false;
		const F32 norm = NormalizeHIDAxis(axis, preparsedData, rawData, dataSize, valid);
		if (!valid) { continue; }

		if (!axis.hasInitialSample)
		{
			axis.initialNorm = norm;
			axis.hasInitialSample = true;
		}

		if (axis.usagePage == HID_USAGE_PAGE_GENERIC)
		{
			switch (axis.usage)
			{
			case 0x30: axisX = norm; break;
			case 0x31: axisY = norm; break;
			case 0x32: axisZ = norm; hasZ = true; break;
			case 0x33: axisRx = norm; hasRx = true; break;
			case 0x34: axisRy = norm; hasRy = true; break;
			case 0x35: axisRz = norm; hasRz = true; break;
			default: break;
			}
		}
		else if (axis.usagePage == HID_USAGE_PAGE_SIMULATION)
		{
			if (axis.usage == 0xC5) { simBrake = Math::Clamp((norm + 1.0f) * 0.5f, 0.0f, 1.0f); hasSimBrake = true; }
			else if (axis.usage == 0xC4) { simAccel = Math::Clamp((norm + 1.0f) * 0.5f, 0.0f, 1.0f); hasSimAccel = true; }
		}
	}

	if (!layout.axesCalibrated && hasZ && hasRz && hasRx && hasRy && !hasSimBrake && !hasSimAccel)
	{
		F32 zInit = 0.0f, rzInit = 0.0f, rxInit = 0.0f, ryInit = 0.0f;
		for (const GenericHIDAxis& axis : layout.axes)
		{
			if (axis.usagePage != HID_USAGE_PAGE_GENERIC) { continue; }
			if (axis.usage == 0x32) { zInit = axis.initialNorm; }
			else if (axis.usage == 0x35) { rzInit = axis.initialNorm; }
			else if (axis.usage == 0x33) { rxInit = axis.initialNorm; }
			else if (axis.usage == 0x34) { ryInit = axis.initialNorm; }
		}
		const F32 zRestFromCenter = Math::Abs(zInit) + Math::Abs(rzInit);
		const F32 rRestFromCenter = Math::Abs(rxInit) + Math::Abs(ryInit);
		layout.swapZRxTriggerLayout = (zRestFromCenter > 0.8f && rRestFromCenter < 0.5f);
		layout.axesCalibrated = true;
	}

	snap.leftStickX = axisX;
	snap.leftStickY = -axisY;

	if (hasSimBrake || hasSimAccel)
	{
		snap.leftTrigger = hasSimBrake ? simBrake : 0.0f;
		snap.rightTrigger = hasSimAccel ? simAccel : 0.0f;
		if (hasZ && hasRz)
		{
			snap.rightStickX = axisZ;
			snap.rightStickY = -axisRz;
		}
		else if (hasRx && hasRy)
		{
			snap.rightStickX = axisRx;
			snap.rightStickY = -axisRy;
		}
	}
	else if (hasZ && hasRz && hasRx && hasRy)
	{
		if (layout.swapZRxTriggerLayout)
		{
			snap.rightStickX = axisRx;
			snap.rightStickY = -axisRy;
			snap.leftTrigger = Math::Clamp((axisZ + 1.0f) * 0.5f, 0.0f, 1.0f);
			snap.rightTrigger = Math::Clamp((axisRz + 1.0f) * 0.5f, 0.0f, 1.0f);
		}
		else
		{
			snap.rightStickX = axisZ;
			snap.rightStickY = -axisRz;
			snap.leftTrigger = Math::Clamp((axisRx + 1.0f) * 0.5f, 0.0f, 1.0f);
			snap.rightTrigger = Math::Clamp((axisRy + 1.0f) * 0.5f, 0.0f, 1.0f);
		}
	}
	else if (hasZ && hasRz)
	{
		snap.rightStickX = axisZ;
		snap.rightStickY = -axisRz;
	}
	else if (hasRx && hasRy)
	{
		snap.rightStickX = axisRx;
		snap.rightStickY = -axisRy;
	}
	else if (hasZ)
	{
		snap.leftTrigger = Math::Clamp(axisZ, 0.0f, 1.0f);
		snap.rightTrigger = Math::Clamp(-axisZ, 0.0f, 1.0f);
	}

	if (layout.hasHat)
	{
		ULONG rawHat = 0;
		if (HidP_GetUsageValue(HidP_Input, layout.hatAxis.usagePage, 0, layout.hatAxis.usage, &rawHat, preparsedData, (PCHAR)rawData, dataSize) == HIDP_STATUS_SUCCESS)
		{
			const I32 hatVal = (I32)rawHat - layout.hatAxis.logicalMin;
			const I32 hatRange = layout.hatAxis.logicalMax - layout.hatAxis.logicalMin + 1;
			if (hatRange == 8 && hatVal >= 0 && hatVal < 8)
			{
				snap.dpadUp    = (hatVal == 0 || hatVal == 1 || hatVal == 7);
				snap.dpadRight = (hatVal == 1 || hatVal == 2 || hatVal == 3);
				snap.dpadDown  = (hatVal == 3 || hatVal == 4 || hatVal == 5);
				snap.dpadLeft  = (hatVal == 5 || hatVal == 6 || hatVal == 7);
			}
			else if (hatRange == 4 && hatVal >= 0 && hatVal < 4)
			{
				snap.dpadUp    = (hatVal == 0);
				snap.dpadRight = (hatVal == 1);
				snap.dpadDown  = (hatVal == 2);
				snap.dpadLeft  = (hatVal == 3);
			}
		}
	}

	bool btnPressed[32]{};
	USAGE usagesBuf[64]{};

	for (const GenericHIDButtonRange& range : layout.buttonRanges)
	{
		ULONG usageCount = CountOf32(usagesBuf);
		if (HidP_GetUsages(HidP_Input, range.usagePage, 0, usagesBuf, &usageCount, preparsedData, (PCHAR)rawData, dataSize) != HIDP_STATUS_SUCCESS)
		{
			continue;
		}

		for (ULONG u = 0; u < usageCount; ++u)
		{
			if (range.usagePage == HID_USAGE_PAGE_BUTTON)
			{
				const U32 btnIdx = (U32)(usagesBuf[u] - 1);
				if (btnIdx < 32) { btnPressed[btnIdx] = true; }
			}
			else if (range.usagePage == HID_USAGE_PAGE_CONSUMER)
			{
				if (usagesBuf[u] == 0x0224) { snap.view = true; }
				else if (usagesBuf[u] == 0x0223) { snap.guide = true; }
			}
		}
	}

	snap.a             = btnPressed[0];
	snap.b             = btnPressed[1];
	snap.x             = btnPressed[2];
	snap.y             = btnPressed[3];
	snap.leftShoulder  = btnPressed[4];
	snap.rightShoulder = btnPressed[5];
	snap.leftTriggerBtn  = btnPressed[6];
	snap.rightTriggerBtn = btnPressed[7];
	if (snap.leftTriggerBtn && snap.leftTrigger < 0.01f) { snap.leftTrigger = 1.0f; }
	if (snap.rightTriggerBtn && snap.rightTrigger < 0.01f) { snap.rightTrigger = 1.0f; }

	snap.view    = snap.view || btnPressed[8];
	snap.menu    = btnPressed[9];
	snap.l3      = btnPressed[10];
	snap.r3      = btnPressed[11];
	snap.guide   = snap.guide || btnPressed[12];
	snap.misc    = btnPressed[13];
	snap.paddle1 = btnPressed[14];
	snap.paddle2 = btnPressed[15];
	snap.paddle3 = btnPressed[16];
	snap.paddle4 = btnPressed[17];

	ApplyGamepadSnapshot(index, snap, stickDeadzone, activeController, useController, UpdateButtonState, UpdateAxisState);
}

void Input::SetDualsenseTriggerEffect(U8* dst, TriggerEffect effect)
{
	if (effect.type == TriggerEffectType::Weapon)
	{
		U16 startAndEndZones = (1 << (U8)Math::Round(effect.weapon.startPosition * 8)) | (1 << (U8)Math::Round(effect.weapon.endPosition * 8));
		dst[0] = 0x25;
		*((U16*)(&dst[1])) = startAndEndZones;
		dst[3] = (U8)Math::Round(effect.weapon.strength * 7);
	}
	if (effect.type == TriggerEffectType::Resistance)
	{
		U32 forceZones = 0;
		U16 activeZones = 0;
		for (U32 i = 0; i < 10; ++i)
		{
			if (effect.vibration.zoneStrengths[i] > 0)
			{
				activeZones |= 1 << i;
				forceZones |= ((U8)Math::Round(effect.vibration.zoneStrengths[i] * 7)) << (3 * i);
			}
		}
		dst[0] = 0x21;
		*((U16*)(&dst[1])) = activeZones;
		*((U32*)(&dst[3])) = forceZones;
	}
	if (effect.type == TriggerEffectType::Vibration)
	{
		U32 forceZones = 0;
		U16 activeZones = 0;
		for (U32 i = 0; i < 10; ++i)
		{
			if (effect.vibration.zoneStrengths[i] > 0)
			{
				activeZones |= 1 << i;
				forceZones |= ((U8)Math::Round(effect.vibration.zoneStrengths[i] * 7)) << (3 * i);
			}
		}
		dst[0] = 0x26;
		*((U16*)(&dst[1])) = activeZones;
		*((U32*)(&dst[3])) = forceZones;
		dst[8] = (U8)Math::Round(effect.vibration.frequency * 255);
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

void Input::SetControllerRumbleStrength(F32 left, F32 right)
{
	left = Math::Clamp(left, 0.0f, 1.0f);
	right = Math::Clamp(right, 0.0f, 1.0f);

	for (Controller& controller : controllers)
	{
		controller.leftRumble = left;
		controller.rightRumble = right;
	}
}

void Input::SetControllerLedColor(F32 red, F32 green, F32 blue)
{
	red = Math::Clamp(red, 0.0f, 1.0f);
	green = Math::Clamp(green, 0.0f, 1.0f);
	blue = Math::Clamp(blue, 0.0f, 1.0f);

	for (Controller& controller : controllers)
	{
		controller.ledRed = red;
		controller.ledGreen = green;
		controller.ledBlue = blue;
	}
}

void Input::SetControllerLedColor(LedColor color, F32 strength)
{
	strength = Math::Clamp(strength, 0.0f, 1.0f);

	F32 red   = (color == LedColor::Red   || color == LedColor::Magenta || color == LedColor::Yellow || color == LedColor::White) ? strength : 0.0f;
	F32 green = (color == LedColor::Green || color == LedColor::Yellow  || color == LedColor::Cyan   || color == LedColor::White) ? strength : 0.0f;
	F32 blue  = (color == LedColor::Blue  || color == LedColor::Magenta || color == LedColor::Cyan   || color == LedColor::White) ? strength : 0.0f;

	for (Controller& controller : controllers)
	{
		controller.ledRed = red;
		controller.ledGreen = green;
		controller.ledBlue = blue;
	}
}

void Input::SetControllerTriggerEffect(TriggerEffectType type, Trigger trigger)
{
	for (Controller& controller : controllers)
	{
		switch (type)
		{
		case TriggerEffectType::None: {
			if (trigger == Trigger::Left || trigger == Trigger::Both) { controller.leftTriggerEffect.type = TriggerEffectType::None; }
			if (trigger == Trigger::Right || trigger == Trigger::Both) { controller.rightTriggerEffect.type = TriggerEffectType::None; }
		} break;
		case TriggerEffectType::Resistance: {
			if (trigger == Trigger::Left || trigger == Trigger::Both)
			{
				controller.leftTriggerEffect = {
					.type = TriggerEffectType::Resistance,
					.resistance = {
						.zoneStrengths = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f}
					}
				};
			}

			if (trigger == Trigger::Right || trigger == Trigger::Both)
			{
				controller.rightTriggerEffect = {
					.type = TriggerEffectType::Resistance,
					.resistance = {
						.zoneStrengths = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f}
					}
				};
			}
		} break;
		case TriggerEffectType::Vibration: {
			if (trigger == Trigger::Left || trigger == Trigger::Both)
			{
				controller.leftTriggerEffect = {
					.type = TriggerEffectType::Vibration,
					.vibration = {
						.zoneStrengths = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f},
						.frequency = 0.3f
					}
				};
			}

			if (trigger == Trigger::Right || trigger == Trigger::Both)
			{
				controller.rightTriggerEffect = {
					.type = TriggerEffectType::Vibration,
					.vibration = {
						.zoneStrengths = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f},
						.frequency = 0.3f
					}
				};
			}
		} break;
		case TriggerEffectType::Weapon: {
			if (trigger == Trigger::Left || trigger == Trigger::Both)
			{
				controller.leftTriggerEffect.type = TriggerEffectType::Weapon;
				controller.leftTriggerEffect.weapon.startPosition = 0.2f;
				controller.leftTriggerEffect.weapon.endPosition = 0.4f;
				controller.leftTriggerEffect.weapon.strength = 0.8f;
			}

			if (trigger == Trigger::Right || trigger == Trigger::Both)
			{
				controller.rightTriggerEffect.type = TriggerEffectType::Weapon;
				controller.rightTriggerEffect.weapon.startPosition = 0.2f;
				controller.rightTriggerEffect.weapon.endPosition = 0.4f;
				controller.rightTriggerEffect.weapon.strength = 0.8f;
			}
		} break;
		}
	}
}

bool Input::IsXboxController(CW* deviceName)
{
	return wcsstr(deviceName, L"IG_") != nullptr;
}

bool Input::IsDualshock4(U32 vendorId, U32 productId)
{
	return vendorId == VID_SONY && (productId == PID_DS4_GEN1 || productId == PID_DS4_GEN2 || productId == PID_DS4_DONGLE);
}

bool Input::IsDualsense(U32 vendorId, U32 productId)
{
	return vendorId == VID_SONY && (productId == PID_DUALSENSE || productId == PID_DUALSENSE_EDGE);
}

bool Input::IsSwitchPro(U32 vendorId, U32 productId)
{
	return vendorId == VID_NINTENDO && productId == PID_SWITCH_PRO;
}

bool Input::IsSteamTriton(U32 vendorId, U32 productId)
{
	return vendorId == VID_VALVE && (
		productId == PID_STEAM_TRITON_USB ||
		productId == PID_STEAM_TRITON_BLE ||
		productId == PID_STEAM_TRITON_PROTEUS ||
		productId == PID_STEAM_TRITON_NEREID
	);
}

bool Input::IsSteamLegacy(U32 vendorId, U32 productId)
{
	return vendorId == VID_VALVE && (
		productId == PID_STEAM_V1_USB ||
		productId == PID_STEAM_V1_BLE ||
		productId == PID_STEAM_V1_DONGLE ||
		productId == PID_STEAM_DECK
	);
}

ControllerType Input::ClassifyHIDController(U32 vendorId, U32 productId, U16 usagePage, U16 usage)
{
	const bool isStandardGamepadUsage = (usagePage == HID_USAGE_PAGE_GENERIC &&
		(usage == HID_USAGE_GENERIC_JOYSTICK ||
		 usage == HID_USAGE_GENERIC_GAMEPAD ||
		 usage == HID_USAGE_GENERIC_MULTI_AXIS_CONTROLLER));

	const bool isVendorPage = (usagePage >= 0xFF00);

	if (IsSteamTriton(vendorId, productId))
	{
		return (isVendorPage || isStandardGamepadUsage) ? ControllerType::SteamTriton : ControllerType::Unknown;
	}
	if (IsSteamLegacy(vendorId, productId))
	{
		return (isVendorPage || isStandardGamepadUsage) ? ControllerType::SteamLegacy : ControllerType::Unknown;
	}

	if (!isStandardGamepadUsage) { return ControllerType::Unknown; }

	if (IsDualshock4(vendorId, productId)) { return ControllerType::DualShock4; }
	if (IsDualsense(vendorId, productId))  { return ControllerType::DualSense; }
	if (IsSwitchPro(vendorId, productId))  { return ControllerType::SwitchPro; }

	return ControllerType::GenericHID;
}

#endif

namespace
{
	struct ButtonNameEntry
	{
		ButtonCode code;
		StringView name;
	};

	constexpr ButtonNameEntry kButtonNameTable[] = {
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

	constexpr AxisNameEntry kAxisNameTable[] = {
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

	bool IsMouseButtonCode(ButtonCode c)
	{
		return c == ButtonCode::LeftMouse || c == ButtonCode::RightMouse ||
			c == ButtonCode::MiddleMouse || c == ButtonCode::XMouseOne || c == ButtonCode::XMouseTwo;
	}

	bool IsGamepadButtonCode(ButtonCode c)
	{
		const U32 v = static_cast<U32>(c);
		return (v >= static_cast<U32>(ButtonCode::GamepadGuide) && v <= static_cast<U32>(ButtonCode::GamepadPaddle4)) ||
			(v >= static_cast<U32>(ButtonCode::GamepadA) && v <= static_cast<U32>(ButtonCode::GamepadRightThumbstickLeft));
	}

	StringView TrimInputLine(StringView sv)
	{
		U64 s = 0;
		while (s < sv.Size() && (sv[s] == ' ' || sv[s] == '\t' || sv[s] == '\r' || sv[s] == '\n')) { ++s; }
		U64 e = sv.Size();
		while (e > s && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) { --e; }
		return sv.SubString(s, e - s);
	}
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
	if (DevConsole::WantsKeyboardInput()) { return false; }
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
	if (DevConsole::WantsKeyboardInput()) { return 0.0f; }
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

bool Input::ButtonUp(ButtonCode code) { return !inputConsumed && !currentStates.buttonStates[*code].pressed; }

bool Input::ButtonDown(ButtonCode code) { return !inputConsumed && currentStates.buttonStates[*code].pressed; }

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

U32 Input::GetConnectedControllerCount()
{
	U32 count = 0;
	for (const Controller& controller : controllers)
	{
		if (controller.connected) { ++count; }
	}
	return count;
}

ControllerType Input::GetActiveControllerType()
{
	if (activeController < controllers.Size() && controllers[activeController].connected)
	{
		return controllers[activeController].type;
	}
	for (const Controller& controller : controllers)
	{
		if (controller.connected) { return controller.type; }
	}
	return ControllerType::Unknown;
}

String Input::GetActiveControllerName()
{
	auto NameFor = [](const Controller& c) -> String
	{
		if (c.productName[0] != L'\0')
		{
			return ConvertString<C>(WStringView(c.productName));
		}
		return String(ControllerTypeLabel(c.type));
	};

	if (activeController < controllers.Size() && controllers[activeController].connected)
	{
		return NameFor(controllers[activeController]);
	}
	for (const Controller& controller : controllers)
	{
		if (controller.connected) { return NameFor(controller); }
	}
	return {};
}

void Input::SetStickDeadzone(F32 deadzone)
{
	stickDeadzone = Math::Clamp(deadzone, 0.0f, 0.8f);
}

F32 Input::StickDeadzone()
{
	return stickDeadzone;
}
