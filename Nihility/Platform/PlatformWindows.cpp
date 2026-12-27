#include "Platform.hpp"

#include "Nihility.hpp"
#include "Input.hpp"
#include "Core/Logger.hpp"
#include "Core/File.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"

#ifdef NH_PLATFORM_WINDOWS

#include "WindowsInclude.hpp"
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <shobjidl.h>

#pragma comment(lib, "dwmapi.lib")

namespace
{
	constexpr UINT kMsgSetFullscreen = WM_APP + 1;
	constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
	constexpr DWORD kDwmwaBorderColor = 34;
	constexpr COLORREF kDwmwaColorNone = 0xFFFFFFFE;

	UL32 ComputeWindowStyle(bool editorMode, bool fullscreen)
	{
		if (fullscreen)
		{
			return WS_POPUP | WS_VISIBLE;
		}
		if (editorMode)
		{
			return WS_OVERLAPPEDWINDOW | WS_VISIBLE;
		}
		return WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_VISIBLE;
	}

	Rect ComputeWindowBorder(bool editorMode, bool fullscreen, UL32 windowStyle, UL32 windowStyleEx, U32 dpi)
	{
		Rect result{ 0, 0, 0, 0 };
		if (editorMode && !fullscreen)
		{
			AdjustWindowRectExForDpi(reinterpret_cast<RECT*>(&result), windowStyle, 0, windowStyleEx, dpi);
		}
		return result;
	}

	void ApplyWindowFrameAttributes(HWND targetHwnd)
	{
		if (!targetHwnd) { return; }

		COLORREF noBorder = kDwmwaColorNone;
		DwmSetWindowAttribute(targetHwnd, kDwmwaBorderColor, &noBorder, sizeof(noBorder));

		if (Nihility::IsEditorMode())
		{
			BOOL darkMode = TRUE;
			DwmSetWindowAttribute(targetHwnd, kDwmwaUseImmersiveDarkMode, &darkMode, sizeof(darkMode));
		}
	}

	FORMATETC MakeHDropFormat()
	{
		return FORMATETC{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
	}

	bool ExtractPathsFromDataObject(IDataObject* dataObj, Vector<Path>& outPaths)
	{
		if (!dataObj) { return false; }

		FORMATETC fmt = MakeHDropFormat();
		STGMEDIUM stg{};
		if (FAILED(dataObj->GetData(&fmt, &stg))) { return false; }

		if ((stg.tymed & TYMED_HGLOBAL) && stg.hGlobal != nullptr)
		{
			HDROP dropInfo = reinterpret_cast<HDROP>(stg.hGlobal);
			U32 count = DragQueryFileW(dropInfo, 0xFFFFFFFF, nullptr, 0);
			outPaths.Reserve(count);

			for (U32 i = 0; i < count; ++i)
			{
				U32 len = DragQueryFileW(dropInfo, i, nullptr, 0);
				if (len == 0) { continue; }

				WString pathBuf(len, L'\0');
				DragQueryFileW(dropInfo, i, pathBuf.Data(), len + 1);
				outPaths.Push(Path(pathBuf.View()).Normalize());
			}
		}

		ReleaseStgMedium(&stg);
		return !outPaths.Empty();
	}

	class Win32DropTarget final : public IDropTarget
	{
	public:
		Win32DropTarget(
			HWND hwnd,
			std::mutex& mutex,
			FileDragState& dragStateRef,
			Vector<FileDropEvent>& dropsRef,
			std::atomic<bool>& acceptFlag
		)
			: targetHwnd(hwnd)
			, dropMutex(mutex)
			, dragState(dragStateRef)
			, pendingDrops(dropsRef)
			, acceptDrops(acceptFlag)
		{}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override
		{
			if (!ppvObject) { return E_POINTER; }
			if (riid == IID_IUnknown || riid == IID_IDropTarget)
			{
				*ppvObject = static_cast<IDropTarget*>(this);
				AddRef();
				return S_OK;
			}
			*ppvObject = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override
		{
			return refCount.fetch_add(1, std::memory_order_relaxed) + 1;
		}

		ULONG STDMETHODCALLTYPE Release() override
		{
			ULONG remaining = refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
			if (remaining == 0) { delete this; }
			return remaining;
		}

		HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* pDataObj, DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override
		{
			hasValidFiles = false;
			if (!pdwEffect) { return E_INVALIDARG; }

			if (!acceptDrops.load(std::memory_order_acquire) || !pDataObj)
			{
				*pdwEffect = DROPEFFECT_NONE;
				return S_OK;
			}

			FORMATETC fmt = MakeHDropFormat();
			if (pDataObj->QueryGetData(&fmt) != S_OK)
			{
				*pdwEffect = DROPEFFECT_NONE;
				return S_OK;
			}

			Vector<Path> previewPaths;
			hasValidFiles = ExtractPathsFromDataObject(pDataObj, previewPaths);
			if (!hasValidFiles)
			{
				*pdwEffect = DROPEFFECT_NONE;
				return S_OK;
			}

			bool hasProj = false;
			for (const Path& p : previewPaths)
			{
				if (p.Extension() == ".proj") { hasProj = true; break; }
			}

			Vector2 clientPos = ScreenToClientPos(pt);
			{
				std::lock_guard<std::mutex> lock(dropMutex);
				dragState.isDragging = true;
				dragState.clientPosition = clientPos;
				dragState.fileCount = static_cast<U32>(previewPaths.Size());
				dragState.containsProjectFile = hasProj;
			}

			*pdwEffect = (*pdwEffect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE DragOver(DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override
		{
			if (!pdwEffect) { return E_INVALIDARG; }

			if (!hasValidFiles || !acceptDrops.load(std::memory_order_acquire))
			{
				*pdwEffect = DROPEFFECT_NONE;
				return S_OK;
			}

			Vector2 clientPos = ScreenToClientPos(pt);
			{
				std::lock_guard<std::mutex> lock(dropMutex);
				dragState.clientPosition = clientPos;
			}

			*pdwEffect = (*pdwEffect & DROPEFFECT_COPY) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE DragLeave() override
		{
			ClearHoverState();
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE Drop(IDataObject* pDataObj, DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override
		{
			if (!pdwEffect) { return E_INVALIDARG; }

			bool accepted = false;
			if (hasValidFiles && acceptDrops.load(std::memory_order_acquire))
			{
				FileDropEvent event{};
				event.clientPosition = ScreenToClientPos(pt);

				if (ExtractPathsFromDataObject(pDataObj, event.paths))
				{
					std::lock_guard<std::mutex> lock(dropMutex);
					pendingDrops.Push(Move(event));
					accepted = true;
				}
			}

			ClearHoverState();
			*pdwEffect = (accepted && (*pdwEffect & DROPEFFECT_COPY)) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
			return S_OK;
		}

	private:
		Vector2 ScreenToClientPos(POINTL pt) const
		{
			POINT clientPt{ pt.x, pt.y };
			ScreenToClient(targetHwnd, &clientPt);
			return { static_cast<F32>(clientPt.x), static_cast<F32>(clientPt.y) };
		}

		void ClearHoverState()
		{
			hasValidFiles = false;
			std::lock_guard<std::mutex> lock(dropMutex);
			dragState = {};
		}

		std::atomic<ULONG> refCount{ 1 };
		HWND targetHwnd = nullptr;
		std::mutex& dropMutex;
		FileDragState& dragState;
		Vector<FileDropEvent>& pendingDrops;
		std::atomic<bool>& acceptDrops;
		bool hasValidFiles = false;
	};
}

std::mutex Platform::dropMutex;
FileDragState Platform::dragState{};
Vector<FileDropEvent> Platform::pendingDrops;
std::atomic<bool> Platform::acceptFileDrops{ true };

std::thread Platform::windowThread;
std::mutex Platform::initMutex;
std::condition_variable Platform::initCondition;
bool Platform::windowInitialized = false;
bool Platform::windowCreationSuccess = false;

U32 Platform::screenWidth;
U32 Platform::screenHeight;
U32 Platform::virtualScreenWidth;
U32 Platform::virtualScreenHeight;
U32 Platform::refreshRate;
UL32 Platform::style;
UL32 Platform::styleEx;
std::atomic<bool> Platform::resized = false;
std::atomic<bool> Platform::running = false;
std::atomic<bool> Platform::resizing = false;
std::atomic<bool> Platform::focused = false;
std::atomic<bool> Platform::minimised = false;

Rect Platform::border;
HINSTANCE Platform::instance;
HWND Platform::hWnd;

HICON Platform::currentCursor;
HICON Platform::arrow;
HICON Platform::hand;
HICON Platform::IBeam;
HICON Platform::crosshair;
HICON Platform::sizeNS;
HICON Platform::sizeWE;
HICON Platform::sizeNESW;
HICON Platform::sizeNWSE;

bool Platform::Initialize(const WStringView& applicationName)
{
	Logger::Trace("Initializing Platform Layer...");

	SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	instance = GetModuleHandleW(nullptr);

	arrow = LoadCursorW(nullptr, IDC_ARROW);
	hand = LoadCursorW(nullptr, IDC_HAND);
	IBeam = LoadCursorW(nullptr, IDC_IBEAM);
	crosshair = LoadCursorW(nullptr, IDC_CROSS);
	sizeNS = LoadCursorW(nullptr, IDC_SIZENS);
	sizeWE = LoadCursorW(nullptr, IDC_SIZEWE);
	sizeNESW = LoadCursorW(nullptr, IDC_SIZENESW);
	sizeNWSE = LoadCursorW(nullptr, IDC_SIZENWSE);
	currentCursor = arrow;

	style = ComputeWindowStyle(Nihility::IsEditorMode(), Settings::Fullscreen());
	styleEx = 0;
	U32 dpi = GetDpiForSystem();
	U32 lastDpi = Settings::Dpi();
	Settings::data.dpi = dpi;

	screenWidth = GetSystemMetricsForDpi(SM_CXSCREEN, dpi);
	screenHeight = GetSystemMetricsForDpi(SM_CYSCREEN, dpi);
	virtualScreenWidth = GetSystemMetricsForDpi(SM_CXVIRTUALSCREEN, dpi);
	virtualScreenHeight = GetSystemMetricsForDpi(SM_CYVIRTUALSCREEN, dpi);

	if (lastDpi)
	{
		Settings::data.windowPositionXSmall = MulDiv(Settings::WindowPositionXSmall(), dpi, lastDpi);
		Settings::data.windowPositionYSmall = MulDiv(Settings::WindowPositionYSmall(), dpi, lastDpi);
		Settings::data.windowWidthSmall = MulDiv(Settings::WindowWidthSmall(), dpi, lastDpi);
		Settings::data.windowHeightSmall = MulDiv(Settings::WindowHeightSmall(), dpi, lastDpi);
	}

	if (Settings::WindowWidthSmall() < 480 || Settings::WindowHeightSmall() < 320)
	{
		Settings::data.windowWidthSmall = 1280;
		Settings::data.windowHeightSmall = 720;
	}

	if (Settings::Fullscreen())
	{
		Settings::data.windowPositionX = 0;
		Settings::data.windowPositionY = 0;
		Settings::data.windowWidth = screenWidth;
		Settings::data.windowHeight = screenHeight;
	}
	else
	{
		Settings::data.windowPositionX = Settings::WindowPositionXSmall();
		Settings::data.windowPositionY = Settings::WindowPositionYSmall();
		Settings::data.windowWidth = Settings::WindowWidthSmall();
		Settings::data.windowHeight = Settings::WindowHeightSmall();
	}

	border = ComputeWindowBorder(Nihility::IsEditorMode(), Settings::Fullscreen(), style, styleEx, dpi);

	if (Nihility::IsEditorMode() && !Settings::Fullscreen() && (I32)Settings::WindowPositionY() + border.top < 0)
	{
		Settings::data.windowPositionY = (U32)(-border.top);
		Settings::data.windowPositionYSmall = Settings::data.windowPositionY;
	}

	DEVMODE monitorInfo{};
	EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &monitorInfo);
	F64 framerate = Settings::TargetFrametime();

	if (framerate == 0.0) { Settings::data.targetFrametime = 1.0 / monitorInfo.dmDisplayFrequency; }
	refreshRate = monitorInfo.dmDisplayFrequency;

	running = true;

	windowThread = std::thread(WindowThreadLoop, applicationName);
	std::unique_lock<std::mutex> lock(initMutex);
	initCondition.wait(lock, [] { return windowInitialized; });

	if (!windowCreationSuccess)
	{
		running = false;
		if (windowThread.joinable()) windowThread.join();
		return false;
	}

	RegisterClipboardFormatW(L"NihilityClipboard");

	return true;
}

void Platform::WindowThreadLoop(const WStringView& applicationName)
{
	HRESULT oleHr = OleInitialize(nullptr);

	HICON appIconLarge = static_cast<HICON>(LoadImageW(
		instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
		GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
	HICON appIconSmall = static_cast<HICON>(LoadImageW(
		instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
		GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

	if (!appIconLarge || !appIconSmall)
	{
		Path fallbackIco = FileIO::ResolvePath("engine://icons/nihility.ico");
		if (!fallbackIco.Empty() && FileSystem::IsFile(fallbackIco))
		{
			WString wico = ConvertString<CW>(fallbackIco.Str());
			if (!appIconLarge)
			{
				appIconLarge = static_cast<HICON>(LoadImageW(nullptr, wico.CStr(), IMAGE_ICON,
					GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE));
			}
			if (!appIconSmall)
			{
				appIconSmall = static_cast<HICON>(LoadImageW(nullptr, wico.CStr(), IMAGE_ICON,
					GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE));
			}
		}
	}

	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(WNDCLASSEXW);
	wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = WindowsMessageProc;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = 0;
	wc.hInstance = instance;
	wc.hIcon = appIconLarge ? appIconLarge : LoadIconW(nullptr, IDI_APPLICATION);
	wc.hCursor = nullptr;
	wc.hbrBackground = nullptr;
	wc.lpszMenuName = MenuName.Data();
	wc.lpszClassName = ClassName.Data();
	wc.hIconSm = appIconSmall ? appIconSmall : wc.hIcon;

	RegisterClassExW(&wc);

	hWnd = CreateWindowExW(styleEx, ClassName.Data(), applicationName.Data(), style,
		(I32)Settings::WindowPositionX() + border.left, (I32)Settings::WindowPositionY() + border.top,
		(I32)Settings::WindowWidth() + border.right - border.left, (I32)Settings::WindowHeight() + border.bottom - border.top,
		nullptr, nullptr, instance, nullptr);

	if (hWnd)
	{
		ApplyWindowFrameAttributes(hWnd);
		SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}

	{
		std::lock_guard<std::mutex> lock(initMutex);
		windowCreationSuccess = (hWnd != nullptr);
		windowInitialized = true;
	}

	Win32DropTarget* dropTarget = nullptr;
	if (hWnd)
	{
		if (SUCCEEDED(oleHr))
		{
			dropTarget = new Win32DropTarget(hWnd, dropMutex, dragState, pendingDrops, acceptFileDrops);
			HRESULT regHr = RegisterDragDrop(hWnd, dropTarget);
			if (FAILED(regHr))
			{
				Logger::Warn("Platform: RegisterDragDrop failed (HRESULT ", regHr, ")");
				dropTarget->Release();
				dropTarget = nullptr;
			}
		}

		ShowWindow(hWnd, SW_SHOW);
		UpdateWindow(hWnd);
	}

	initCondition.notify_one();

	if (!windowCreationSuccess) { return; }

	Input::RegisterDevices();

	MSG msg;
	int result;

	while (running && (result = GetMessageW(&msg, nullptr, 0, 0)) != 0)
	{
		if (result == -1) { break; }

		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	running = false;

	if (dropTarget)
	{
		RevokeDragDrop(hWnd);
		dropTarget->Release();
		dropTarget = nullptr;
	}

	if (hWnd && IsWindow(hWnd))
	{
		DestroyWindow(hWnd);
	}

	if (SUCCEEDED(oleHr))
	{
		OleUninitialize();
	}
}

void Platform::Shutdown()
{
	Logger::Trace("Shutting Down Platform Layer...");

	if (hWnd && running)
	{
		PostMessageW(hWnd, WM_CLOSE, 0, 0);
	}

	if (windowThread.joinable())
	{
		windowThread.join();
	}

	UnregisterClassW(ClassName.Data(), instance);
	hWnd = nullptr;
}

bool Platform::Update()
{
	return running;
}

void Platform::Close()
{
	if (hWnd && running)
	{
		PostMessageW(hWnd, WM_CLOSE, 0, 0);
	}
}

void Platform::SetFullscreen(bool fullscreen)
{
	Settings::data.fullscreen = fullscreen;

	if (hWnd && running)
	{
		PostMessageW(hWnd, kMsgSetFullscreen, fullscreen ? 1 : 0, 0);
	}
}

void Platform::SetWindowSize(U32 width, U32 height)
{
	if (!Settings::Fullscreen())
	{
		SetWindowPos(hWnd, nullptr, (I32)Settings::WindowPositionX() + border.left, (I32)Settings::WindowPositionY() + border.top,
			(I32)width + border.right - border.left, (I32)height + border.bottom - border.top, SWP_SHOWWINDOW);
	}
}

void Platform::SetWindowPosition(I32 x, I32 y)
{
	if (!Settings::Fullscreen())
	{
		SetWindowPos(hWnd, nullptr, x + border.left, y + border.top,
			(I32)Settings::WindowWidth() + border.right - border.left, (I32)Settings::WindowHeight() + border.bottom - border.top, SWP_SHOWWINDOW);
	}
}

void Platform::SetWindowTitle(const WStringView& title)
{
	if (hWnd && IsWindow(hWnd))
	{
		WString copy(title);
		SetWindowTextW(hWnd, copy.CStr());
	}
}

bool Platform::SetWindowIcon(const Path& icoPath)
{
	if (!hWnd || !IsWindow(hWnd) || icoPath.Empty() || !FileSystem::IsFile(icoPath)) { return false; }
	WString wico = ConvertString<CW>(icoPath.Str());
	HICON largeIcon = static_cast<HICON>(LoadImageW(nullptr, wico.CStr(), IMAGE_ICON,
		GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE));
	HICON smallIcon = static_cast<HICON>(LoadImageW(nullptr, wico.CStr(), IMAGE_ICON,
		GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE));
	if (!largeIcon && !smallIcon) { return false; }
	if (largeIcon) { SendMessageW(hWnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(largeIcon)); }
	if (smallIcon) { SendMessageW(hWnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon)); }
	return true;
}

void Platform::SetConsoleWindowTitle(const WStringView& name)
{
	WString copy(name);
	SetConsoleTitleW(copy.CStr());
}

bool Platform::OpenPathInExplorer(const Path& path)
{
	if (path.Empty()) { return false; }
	WString widePath = path.ToWide();
	HINSTANCE res = ShellExecuteW(nullptr, L"open", widePath.CStr(), nullptr, nullptr, SW_SHOWNORMAL);
	return reinterpret_cast<INT_PTR>(res) > 32;
}

U32 Platform::ScreenWidth()
{
	return screenWidth;
}

U32 Platform::ScreenHeight()
{
	return screenHeight;
}

U32 Platform::VirtualScreenWidth()
{
	return virtualScreenWidth;
}

U32 Platform::VirtualScreenHeight()
{
	return virtualScreenHeight;
}

bool Platform::Focused()
{
	return focused;
}

bool Platform::Minimised()
{
	return minimised;
}

bool Platform::Resized()
{
	return resized.load(std::memory_order_acquire);
}

bool Platform::Resizing()
{
	return resizing.load(std::memory_order_acquire);
}

bool Platform::MouseConstrained()
{
	return Settings::CursorConstrained();
}

void Platform::ConstrainMouse(bool b)
{
	Settings::data.cursorConstrained = b;
}

void Platform::SetCursorType(CursorType type)
{
	HICON nextCursor = arrow;
	switch (type)
	{
	case CursorType::Arrow: { nextCursor = arrow; } break;
	case CursorType::Hand: { nextCursor = hand; } break;
	case CursorType::IBeam: { nextCursor = IBeam; } break;
	case CursorType::Crosshair: { nextCursor = crosshair; } break;
	case CursorType::ResizeNS: { nextCursor = sizeNS; } break;
	case CursorType::ResizeEW: { nextCursor = sizeWE; } break;
	case CursorType::ResizeNESW: { nextCursor = sizeNESW; } break;
	case CursorType::ResizeNWSE: { nextCursor = sizeNWSE; } break;
	}

	if (nextCursor == currentCursor) { return; }
	currentCursor = nextCursor;

	if (hWnd)
	{
		POINT pt{};
		RECT rc{};
		if (GetCursorPos(&pt) && ScreenToClient(hWnd, &pt) && GetClientRect(hWnd, &rc) && PtInRect(&rc, pt))
		{
			PostMessageW(hWnd, WM_SETCURSOR, (U64)hWnd, MAKELPARAM(HTCLIENT, 0));
		}
	}
}

struct ScopedComInit
{
	bool shouldUninit = false;
	ScopedComInit()
	{
		HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		shouldUninit = SUCCEEDED(hr);
	}
	~ScopedComInit()
	{
		if (shouldUninit) { CoUninitialize(); }
	}
};

Path RunOpenDialog(bool foldersOnly)
{
	ScopedComInit com;

	IFileOpenDialog* dialog = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog));
	if (FAILED(hr) || !dialog) { return {}; }

	DWORD options = 0;
	dialog->GetOptions(&options);
	options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
	if (foldersOnly) { options |= FOS_PICKFOLDERS; }
	else { options |= FOS_FILEMUSTEXIST; }
	dialog->SetOptions(options);

	if (foldersOnly)
	{
		dialog->SetTitle(L"Select Project Parent Folder");
	}
	else
	{
		dialog->SetTitle(L"Open Nihility Project");
		COMDLG_FILTERSPEC filters[] = {
			{ L"Nihility Project (*.proj)", L"*.proj" }
		};
		dialog->SetFileTypes(1, filters);
		dialog->SetDefaultExtension(L"proj");
	}

	Path result;
	if (SUCCEEDED(dialog->Show(nullptr)))
	{
		IShellItem* item = nullptr;
		if (SUCCEEDED(dialog->GetResult(&item)) && item)
		{
			PWSTR filePath = nullptr;
			if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) && filePath)
			{
				result = Path(filePath).Normalize();
				CoTaskMemFree(filePath);
			}
			item->Release();
		}
	}

	dialog->Release();
	return result;
}

Path Platform::OpenProjectFileDialog() { return RunOpenDialog(false); }
Path Platform::PickFolderDialog() { return RunOpenDialog(true); }

Vector<Path> Platform::OpenAssetFilesDialog()
{
	ScopedComInit com;
	Vector<Path> results;

	IFileOpenDialog* dialog = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog));
	if (FAILED(hr) || !dialog) { return results; }

	DWORD options = 0;
	dialog->GetOptions(&options);
	options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT;
	dialog->SetOptions(options);
	dialog->SetTitle(L"Import Assets");

	COMDLG_FILTERSPEC filters[] = {
		{ L"All Supported Assets", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.tiff;*.wav;*.ogg;*.opus;*.flac;*.mp3;*.ttf;*.otf;*.nhtex;*.nhaud;*.nhfont;*.tilemap;*.nhtileset;*.scene" },
		{ L"Textures (*.png;*.jpg;*.bmp;*.tga;*.nhtex)", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.jfif;*.tiff;*.pnm;*.ppm;*.pgm;*.nhtex" },
		{ L"Audio (*.wav;*.ogg;*.opus;*.flac;*.mp3;*.nhaud)", L"*.wav;*.ogg;*.opus;*.flac;*.mp3;*.nhaud" },
		{ L"Fonts (*.ttf;*.otf;*.nhfont)", L"*.ttf;*.otf;*.nhfont" },
		{ L"All Files (*.*)", L"*.*" }
	};
	dialog->SetFileTypes(CountOf32(filters), filters);

	if (SUCCEEDED(dialog->Show(nullptr)))
	{
		IShellItemArray* items = nullptr;
		if (SUCCEEDED(dialog->GetResults(&items)) && items)
		{
			DWORD count = 0;
			items->GetCount(&count);
			results.Reserve(count);

			for (DWORD i = 0; i < count; ++i)
			{
				IShellItem* item = nullptr;
				if (SUCCEEDED(items->GetItemAt(i, &item)) && item)
				{
					PWSTR filePath = nullptr;
					if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) && filePath)
					{
						results.Push(Path(filePath).Normalize());
						CoTaskMemFree(filePath);
					}
					item->Release();
				}
			}
			items->Release();
		}
	}

	dialog->Release();
	return results;
}

String Platform::GetClipboardText()
{
	if (!OpenClipboard(hWnd)) { return {}; }

	String result;
	HANDLE hData = GetClipboardData(CF_UNICODETEXT);
	if (hData)
	{
		const wchar_t* wideText = static_cast<const wchar_t*>(GlobalLock(hData));
		if (wideText)
		{
			int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wideText, -1, nullptr, 0, nullptr, nullptr);
			if (utf8Len > 1)
			{
				result.Resize(static_cast<U64>(utf8Len - 1));
				WideCharToMultiByte(CP_UTF8, 0, wideText, -1, result.Data(), utf8Len, nullptr, nullptr);
			}
			GlobalUnlock(hData);
		}
	}

	CloseClipboard();
	return result;
}

void Platform::SetClipboardText(StringView text)
{
	if (!OpenClipboard(hWnd)) { return; }

	EmptyClipboard();

	int wideLen = MultiByteToWideChar(CP_UTF8, 0, text.Data(), static_cast<int>(text.Size()), nullptr, 0);
	HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(wideLen + 1) * sizeof(wchar_t));
	if (hMem)
	{
		wchar_t* dst = static_cast<wchar_t*>(GlobalLock(hMem));
		if (dst)
		{
			if (wideLen > 0)
			{
				MultiByteToWideChar(CP_UTF8, 0, text.Data(), static_cast<int>(text.Size()), dst, wideLen);
			}
			dst[wideLen] = L'\0';
			GlobalUnlock(hMem);
			if (!SetClipboardData(CF_UNICODETEXT, hMem))
			{
				GlobalFree(hMem);
			}
		}
		else
		{
			GlobalFree(hMem);
		}
	}

	CloseClipboard();
}

FileDragState Platform::GetFileDragState()
{
	std::lock_guard<std::mutex> lock(dropMutex);
	return dragState;
}

Vector<FileDropEvent> Platform::ConsumeFileDrops()
{
	std::lock_guard<std::mutex> lock(dropMutex);
	Vector<FileDropEvent> out = Move(pendingDrops);
	return out;
}

void Platform::SetAcceptFileDrops(bool enabled)
{
	acceptFileDrops.store(enabled, std::memory_order_release);
}

I64 __stdcall Platform::WindowsMessageProc(HWND__* hWnd, U32 msg, U64 wParam, I64 lParam)
{
	switch (msg)
	{
	case WM_CREATE: {} return 0;
	case WM_SETFOCUS: {
		focused = true;
	} return 0;
	case WM_KILLFOCUS: {
		focused = false;
	} return 0;
	case WM_QUIT: {
		focused = false;
		running = false;
	} return 0;
	case WM_CLOSE: {
		focused = false;
		running = false;
	} return 0;
	case WM_DESTROY: {
		focused = false;
		running = false;
		PostQuitMessage(0);
	} return 0;
	case WM_ERASEBKGND: {} return 1;
	case kMsgSetFullscreen: {
		bool fs = (wParam != 0);
		Settings::data.fullscreen = fs;
		style = ComputeWindowStyle(Nihility::IsEditorMode(), fs);
		border = ComputeWindowBorder(Nihility::IsEditorMode(), fs, style, styleEx, Settings::Dpi() ? Settings::Dpi() : 96);

		SetWindowLongPtrW(hWnd, GWL_STYLE, style);
		ApplyWindowFrameAttributes(hWnd);

		if (fs)
		{
			HMONITOR mon = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
			MONITORINFO mi{ sizeof(MONITORINFO) };
			if (GetMonitorInfoW(mon, &mi))
			{
				SetWindowPos(hWnd, HWND_TOP,
					mi.rcMonitor.left, mi.rcMonitor.top,
					mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
					SWP_FRAMECHANGED | SWP_SHOWWINDOW);
			}
			else
			{
				SetWindowPos(hWnd, HWND_TOP, 0, 0, (I32)screenWidth, (I32)screenHeight,
					SWP_FRAMECHANGED | SWP_SHOWWINDOW);
			}
		}
		else
		{
			SetWindowPos(hWnd, HWND_NOTOPMOST,
				(I32)Settings::WindowPositionXSmall() + border.left,
				(I32)Settings::WindowPositionYSmall() + border.top,
				(I32)Settings::WindowWidthSmall() + border.right - border.left,
				(I32)Settings::WindowHeightSmall() + border.bottom - border.top,
				SWP_FRAMECHANGED | SWP_SHOWWINDOW);
		}

		resized = true;
		Events::EmplaceEnqueue<WindowResizeEvent>(Settings::WindowWidth(), Settings::WindowHeight());
	} return 0;
	case WM_NCCALCSIZE: {
		if (!Nihility::IsEditorMode() && !Settings::Fullscreen() && wParam == TRUE)
		{
			NCCALCSIZE_PARAMS* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
			if (IsZoomed(hWnd))
			{
				HMONITOR mon = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
				MONITORINFO mi{ sizeof(MONITORINFO) };
				if (GetMonitorInfoW(mon, &mi))
				{
					params->rgrc[0] = mi.rcWork;
				}
			}
			return 0;
		}
	} break;
	case WM_NCHITTEST: {
		if (!Nihility::IsEditorMode() && !Settings::Fullscreen() && !IsZoomed(hWnd))
		{
			POINT pt{ (I32)(short)LOWORD(lParam), (I32)(short)HIWORD(lParam) };
			RECT rc{};
			GetWindowRect(hWnd, &rc);

			const I32 grip = MulDiv(6, Settings::Dpi() ? Settings::Dpi() : 96, 96);
			const bool left = pt.x >= rc.left && pt.x < rc.left + grip;
			const bool right = pt.x <= rc.right && pt.x > rc.right - grip;
			const bool top = pt.y >= rc.top && pt.y < rc.top + grip;
			const bool bottom = pt.y <= rc.bottom && pt.y > rc.bottom - grip;

			if (top && left) { return HTTOPLEFT; }
			if (top && right) { return HTTOPRIGHT; }
			if (bottom && left) { return HTBOTTOMLEFT; }
			if (bottom && right) { return HTBOTTOMRIGHT; }
			if (left) { return HTLEFT; }
			if (right) { return HTRIGHT; }
			if (top) { return HTTOP; }
			if (bottom) { return HTBOTTOM; }
		}
	} break;
	case WM_GETMINMAXINFO: {
		MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
		if (mmi)
		{
			mmi->ptMinTrackSize.x = 480;
			mmi->ptMinTrackSize.y = 320;
		}
	} return 0;
	case WM_DPICHANGED: {
		Settings::data.dpi = HIWORD(wParam);
		border = ComputeWindowBorder(Nihility::IsEditorMode(), Settings::Fullscreen(), style, styleEx, Settings::Dpi());
		RECT* rect = (RECT*)lParam;

		screenWidth = GetSystemMetricsForDpi(SM_CXSCREEN, Settings::Dpi());
		screenHeight = GetSystemMetricsForDpi(SM_CYSCREEN, Settings::Dpi());
		virtualScreenWidth = GetSystemMetricsForDpi(SM_CXVIRTUALSCREEN, Settings::Dpi());
		virtualScreenHeight = GetSystemMetricsForDpi(SM_CYVIRTUALSCREEN, Settings::Dpi());

		Settings::data.windowPositionXSmall = (U32)(rect->left - border.left);
		Settings::data.windowPositionYSmall = (U32)(rect->top - border.top);
		Settings::data.windowWidthSmall = (U32)(rect->right - rect->left - border.right + border.left);
		Settings::data.windowHeightSmall = (U32)(rect->bottom - rect->top - border.bottom + border.top);

		if (!Settings::Fullscreen())
		{
			Settings::data.windowPositionX = Settings::WindowPositionXSmall();
			Settings::data.windowPositionY = Settings::WindowPositionYSmall();
			Settings::data.windowWidth = Settings::WindowWidthSmall();
			Settings::data.windowHeight = Settings::WindowHeightSmall();

			SetWindowPos(hWnd, nullptr, (I32)Settings::WindowPositionX() + border.left, (I32)Settings::WindowPositionY() + border.top,
				(I32)Settings::WindowWidth() + border.right - border.left, (I32)Settings::WindowHeight() + border.bottom - border.top, SWP_NOZORDER | SWP_NOACTIVATE);
		}

		resized = true;
		Events::EmplaceEnqueue<WindowResizeEvent>(Settings::WindowWidth(), Settings::WindowHeight());
	} return 0;
	case WM_SIZE: {
		if (wParam == SIZE_MINIMIZED)
		{
			focused = false;
			minimised = true;
			return 0;
		}

		if (wParam == SIZE_RESTORED || wParam == SIZE_MAXIMIZED)
		{
			focused = true;
			minimised = false;
		}

		RECT clientRect{};
		GetClientRect(hWnd, &clientRect);
		U32 clientW = (U32)(clientRect.right - clientRect.left);
		U32 clientH = (U32)(clientRect.bottom - clientRect.top);

		if (clientW > 0 && clientH > 0)
		{
			POINT origin{ 0, 0 };
			ClientToScreen(hWnd, &origin);

			Settings::data.windowPositionX = (U32)origin.x;
			Settings::data.windowPositionY = (U32)origin.y;
			Settings::data.windowWidth = clientW;
			Settings::data.windowHeight = clientH;

			if (!Settings::Fullscreen() && wParam != SIZE_MAXIMIZED)
			{
				Settings::data.windowPositionXSmall = Settings::WindowPositionX();
				Settings::data.windowPositionYSmall = Settings::WindowPositionY();
				Settings::data.windowWidthSmall = Settings::WindowWidth();
				Settings::data.windowHeightSmall = Settings::WindowHeight();
			}
		}

		screenWidth = GetSystemMetricsForDpi(SM_CXSCREEN, Settings::Dpi());
		screenHeight = GetSystemMetricsForDpi(SM_CYSCREEN, Settings::Dpi());
		virtualScreenWidth = GetSystemMetricsForDpi(SM_CXVIRTUALSCREEN, Settings::Dpi());
		virtualScreenHeight = GetSystemMetricsForDpi(SM_CYVIRTUALSCREEN, Settings::Dpi());

		resized = true;
		if (clientW > 0 && clientH > 0)
		{
			Events::EnqueueThreadSafe<WindowResizeEvent>(clientW, clientH);
		}
	} return 0;
	case WM_ENTERSIZEMOVE: {
		resizing.store(true, std::memory_order_release);
	} return 0;
	case WM_EXITSIZEMOVE: {
		resizing.store(false, std::memory_order_release);
		resized.store(true, std::memory_order_release);
	} return 0;
	case WM_SIZING: {
	} return 1;
	case WM_MOVE: {
		if (!IsIconic(hWnd))
		{
			Settings::data.windowPositionX = (U32)(I32)(short)LOWORD(lParam);
			Settings::data.windowPositionY = (U32)(I32)(short)HIWORD(lParam);

			if (!Settings::Fullscreen() && !IsZoomed(hWnd))
			{
				Settings::data.windowPositionXSmall = Settings::WindowPositionX();
				Settings::data.windowPositionYSmall = Settings::WindowPositionY();
			}
		}

		screenWidth = GetSystemMetricsForDpi(SM_CXSCREEN, Settings::Dpi());
		screenHeight = GetSystemMetricsForDpi(SM_CYSCREEN, Settings::Dpi());
		virtualScreenWidth = GetSystemMetricsForDpi(SM_CXVIRTUALSCREEN, Settings::Dpi());
		virtualScreenHeight = GetSystemMetricsForDpi(SM_CYVIRTUALSCREEN, Settings::Dpi());
	} return 0;
	case WM_SETCURSOR: {
		switch (LOWORD(lParam))
		{
		case HTCLIENT: { SetCursor(currentCursor); } return 1; //Client Area
			//case HTCAPTION: { SetCursor(arrow); } return 1; //Title Bar
			//case HTSYSMENU: { SetCursor(hand); } return 1; //Window Menu
			//case HTGROWBOX: { SetCursor(arrow); } return 1; //Size Box?
			//case HTMENU: { SetCursor(hand); } return 1; //Menu
			//case HTHSCROLL: { SetCursor(hand); } return 1; //Horizontal Scroll Bar
			//case HTVSCROLL: { SetCursor(hand); } return 1; //Vertical Scroll Bar
			//case HTMINBUTTON: { SetCursor(hand); } return 1; //Minimize Button
			//case HTMAXBUTTON: { SetCursor(hand); } return 1; //Maximize Button
			//case HTLEFT: { SetCursor(sizeWE); } return 1; //Border Left
			//case HTRIGHT: { SetCursor(sizeWE); } return 1; //Border Right
			//case HTTOP: { SetCursor(sizeNS); } return 1; //Border Top
			//case HTTOPLEFT: { SetCursor(sizeNWSE); } return 1; //Border Top Left
			//case HTTOPRIGHT: { SetCursor(sizeNESW); } return 1; //Border Top Right
			//case HTBOTTOM: { SetCursor(sizeNS); } return 1; //Border Bottom
			//case HTBOTTOMLEFT: { SetCursor(sizeNESW); } return 1; //Border Bottom Left
			//case HTBOTTOMRIGHT: { SetCursor(sizeNWSE); } return 1; //Border Bottom Right
			//case HTBORDER: { SetCursor(arrow); } return 1; //Any Border (Not Resizable)
			//case HTOBJECT: { SetCursor(); } return 1;
			//case HTCLOSE: { SetCursor(); } return 1;
			//case HTHELP: { SetCursor(); } return 1;
		default: break;
		}
	} break;
	case WM_CHAR:
	{
		if (wParam >= 32 && wParam <= 126)
		{
			Input::QueueChar(static_cast<C>(wParam));
		}
		return 0;
	}
	case WM_INPUT: {
		Input::UpdateRawInput(lParam);
	} return 0;
	case WM_INPUT_DEVICE_CHANGE: {
		Input::UpdateConnectionStatus((HANDLE)lParam, wParam);
	} return 0;
	}

	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

#endif