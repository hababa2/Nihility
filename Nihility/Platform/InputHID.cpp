#include "Input.hpp"

#include "Core/Time.hpp"
#include "Core/Logger.hpp"

static const char* ControllerTypeLabel(ControllerType type)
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

#ifdef NH_PLATFORM_WINDOWS

#include "WindowsInclude.hpp"

#include <Xinput.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cmath>
#include <cstring>
#include <cwchar>
#pragma comment(lib, "xinput.lib")
#pragma comment(lib, "hid.lib")

static constexpr U32 VID_SONY     = 0x054Cu;
static constexpr U32 VID_NINTENDO = 0x057Eu;
static constexpr U32 VID_VALVE    = 0x28DEu;

static constexpr U32 PID_DS4_GEN1           = 0x05C4u;
static constexpr U32 PID_DS4_GEN2           = 0x09CCu;
static constexpr U32 PID_DS4_DONGLE         = 0x0BA0u;
static constexpr U32 PID_DUALSENSE          = 0x0CE6u;
static constexpr U32 PID_DUALSENSE_EDGE     = 0x0DF2u;
static constexpr U32 PID_SWITCH_PRO         = 0x2009u;

static constexpr U32 PID_STEAM_TRITON_USB      = 0x1302u;
static constexpr U32 PID_STEAM_TRITON_BLE      = 0x1303u;
static constexpr U32 PID_STEAM_TRITON_PROTEUS  = 0x1304u;
static constexpr U32 PID_STEAM_TRITON_NEREID   = 0x1305u;

static constexpr U32 PID_STEAM_V1_USB       = 0x1102u;
static constexpr U32 PID_STEAM_V1_BLE       = 0x1106u;
static constexpr U32 PID_STEAM_V1_DONGLE    = 0x1142u;
static constexpr U32 PID_STEAM_DECK         = 0x1205u;

static constexpr U8 ID_TRITON_CONTROLLER_STATE           = 0x42;
static constexpr U8 ID_TRITON_CONTROLLER_STATE_BLE       = 0x45;
static constexpr U8 ID_TRITON_CONTROLLER_STATE_TIMESTAMP = 0x47;
static constexpr U8 ID_TRITON_OUT_HAPTIC_RUMBLE          = 0x80;
static constexpr U8 ID_TRITON_CLEAR_DIGITAL_MAPPINGS     = 0x81;
static constexpr U8 ID_TRITON_SET_DEFAULT_MAPPINGS       = 0x85;

static constexpr U32 TRITON_LBUTTON_A             = 0x00000001u;
static constexpr U32 TRITON_LBUTTON_B             = 0x00000002u;
static constexpr U32 TRITON_LBUTTON_X             = 0x00000004u;
static constexpr U32 TRITON_LBUTTON_Y             = 0x00000008u;
static constexpr U32 TRITON_HBUTTON_QAM           = 0x00000010u;
static constexpr U32 TRITON_LBUTTON_R3            = 0x00000020u;
static constexpr U32 TRITON_LBUTTON_VIEW          = 0x00000040u;
static constexpr U32 TRITON_HBUTTON_R4            = 0x00000080u;
static constexpr U32 TRITON_LBUTTON_R5            = 0x00000100u;
static constexpr U32 TRITON_LBUTTON_R             = 0x00000200u;
static constexpr U32 TRITON_LBUTTON_DPAD_DOWN     = 0x00000400u;
static constexpr U32 TRITON_LBUTTON_DPAD_RIGHT    = 0x00000800u;
static constexpr U32 TRITON_LBUTTON_DPAD_LEFT     = 0x00001000u;
static constexpr U32 TRITON_LBUTTON_DPAD_UP       = 0x00002000u;
static constexpr U32 TRITON_LBUTTON_MENU          = 0x00004000u;
static constexpr U32 TRITON_LBUTTON_L3            = 0x00008000u;
static constexpr U32 TRITON_LBUTTON_STEAM         = 0x00010000u;
static constexpr U32 TRITON_HBUTTON_L4            = 0x00020000u;
static constexpr U32 TRITON_LBUTTON_L5            = 0x00040000u;
static constexpr U32 TRITON_LBUTTON_L             = 0x00080000u;
static constexpr U32 TRITON_RIGHT_TOUCHPAD_TOUCH  = 0x00200000u;
static constexpr U32 TRITON_RIGHT_TOUCHPAD_CLICK  = 0x00400000u;
static constexpr U32 TRITON_RIGHT_TRIGGER_CLICK   = 0x00800000u;
static constexpr U32 TRITON_LEFT_TOUCHPAD_TOUCH   = 0x02000000u;
static constexpr U32 TRITON_LEFT_TOUCHPAD_CLICK   = 0x04000000u;
static constexpr U32 TRITON_LEFT_TRIGGER_CLICK    = 0x08000000u;

static constexpr F64 TRITON_MAINTENANCE_INTERVAL_SEC = 3.0;
static constexpr F64 TRITON_RUMBLE_RESEND_INTERVAL_SEC = 0.04;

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

static void ApplyRadialDeadzone(F32& x, F32& y, F32 deadzone)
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

static F32 NormalizeHIDAxis(const GenericHIDAxis& axis, PHIDP_PREPARSED_DATA preparsedData, U8* rawData, UL32 dataSize, bool& outValid)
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

bool Input::useController = false;
U32 Input::activeController = 0;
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
