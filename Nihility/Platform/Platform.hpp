#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"

#include <thread>
#include <mutex>
#include <condition_variable>

enum class NH_API CursorType
{
	Arrow,
	Hand,
	IBeam,
	Crosshair,
	ResizeEW,
	ResizeNS,
	ResizeNESW,
	ResizeNWSE,
};

#ifdef NH_PLATFORM_WINDOWS
struct HINSTANCE__;
struct HWND__;
struct HICON__;

struct Rect
{
	L32 left;
	L32 top;
	L32 right;
	L32 bottom;
};
#endif

struct FileDropEvent
{
	Vector<Path> paths;
	Vector2 clientPosition{ 0.0f, 0.0f };
};

struct FileDragState
{
	bool isDragging = false;
	Vector2 clientPosition{ 0.0f, 0.0f };
	U32 fileCount = 0;
	bool containsProjectFile = false;
};

class NH_API Platform
{
public:
	static void SetFullscreen(bool fullscreen);
	static void SetWindowSize(U32 width, U32 height);
	static void SetWindowPosition(I32 x, I32 y);
	static void SetWindowTitle(const WStringView& title);
	static bool SetWindowIcon(const Path& icoPath);
	static void SetConsoleWindowTitle(const WStringView& name);
	static bool OpenPathInExplorer(const Path& path);
	static U32 ScreenWidth();
	static U32 ScreenHeight();
	static U32 VirtualScreenWidth();
	static U32 VirtualScreenHeight();
	static bool Focused();
	static bool Minimised();
	static bool Resized();
	static bool Resizing();
	static bool MouseConstrained();
	static void ConstrainMouse(bool b);
	static void SetCursorType(CursorType type);

	static void Close();

	static Path OpenProjectFileDialog();
	static Path PickFolderDialog();
	static Vector<Path> OpenAssetFilesDialog();

	static String GetClipboardText();
	static void SetClipboardText(StringView text);

	static FileDragState GetFileDragState();
	static Vector<FileDropEvent> ConsumeFileDrops();
	static void SetAcceptFileDrops(bool enabled);

private:
	static bool Initialize(const WStringView& applicationName);
	static void WindowThreadLoop(const WStringView& applicationName);
	static void Shutdown();

	static bool Update();

	static std::mutex dropMutex;
	static FileDragState dragState;
	static Vector<FileDropEvent> pendingDrops;
	static std::atomic<bool> acceptFileDrops;

	static std::thread windowThread;
	static std::mutex initMutex;
	static std::condition_variable initCondition;
	static bool windowInitialized;
	static bool windowCreationSuccess;

	static U32 screenWidth;
	static U32 screenHeight;
	static U32 virtualScreenWidth;
	static U32 virtualScreenHeight;
	static U32 refreshRate;
	static UL32 style;
	static UL32 styleEx;
	static std::atomic<bool> resized;
	static std::atomic<bool> running;
	static std::atomic<bool> resizing;
	static std::atomic<bool> focused;
	static std::atomic<bool> minimised;

#ifdef NH_PLATFORM_WINDOWS
	static I64 __stdcall WindowsMessageProc(HWND__* hWnd, U32 msg, U64 wParam, I64 lParam);

	static Rect border;
	static HINSTANCE__* instance;
	static HWND__* hWnd;

	static HICON__* currentCursor;
	static HICON__* arrow;
	static HICON__* hand;
	static HICON__* IBeam;
	static HICON__* crosshair;
	static HICON__* sizeNS;
	static HICON__* sizeWE;
	static HICON__* sizeNESW;
	static HICON__* sizeNWSE;

	static constexpr inline WStringView MenuName = L"Nihility Menu";
	static constexpr inline WStringView ClassName = L"Nihility Class";
#endif

	friend class Nihility;
	friend class Renderer;
	friend class Input;
	friend struct Device;

	STATIC_CLASS(Platform);
};