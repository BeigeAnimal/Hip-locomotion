#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dwmapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <windows.h>

#include <imgui.h>
#include <imgui_impl_win32.h>
#include <openvr.h>

#include "DashboardOverlay.hpp"
#include "LocomotionEngine.hpp"
#include "TrackerManager.hpp"
#include "hiploco/Config.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

constexpr UINT kTrayIconMsg = WM_APP + 101;
constexpr UINT kTrayCmdShow = 1001;
constexpr UINT kTrayCmdCalibrate = 1002;
constexpr UINT kTrayCmdExit = 1003;

UINT g_showExistingWindowMsg = 0;
hiploco::app::DashboardOverlay* g_overlayPtr = nullptr;
bool g_windowVisible = true;
bool g_quitRequested = false;
bool g_trayRecalibrateRequested = false;
int g_clientWidth = hiploco::app::DashboardOverlay::kOverlayWidth;
int g_clientHeight = hiploco::app::DashboardOverlay::kOverlayHeight;

bool IsSteamVrServerRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, L"vrserver.exe") == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return found;
}

std::filesystem::path GetExecutableDir() {
    wchar_t pathBuf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, pathBuf, MAX_PATH);
    return std::filesystem::path(pathBuf).parent_path();
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_showExistingWindowMsg != 0 && msg == g_showExistingWindowMsg) {
        g_windowVisible = true;
        ShowWindow(hWnd, SW_RESTORE);
        ShowWindow(hWnd, SW_SHOW);
        SetForegroundWindow(hWnd);
        return 0;
    }

    if (g_windowVisible && ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
        return TRUE;
    }

    switch (msg) {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                g_clientWidth = LOWORD(lParam);
                g_clientHeight = HIWORD(lParam);
                if (g_overlayPtr) {
                    g_overlayPtr->ResizeDesktopSwapChain(g_clientWidth, g_clientHeight);
                }
            }
            return 0;

        case WM_CLOSE:
            g_windowVisible = false;
            ShowWindow(hWnd, SW_HIDE);
            return 0;

        case kTrayIconMsg:
            if (lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
                g_windowVisible = true;
                ShowWindow(hWnd, SW_RESTORE);
                ShowWindow(hWnd, SW_SHOW);
                SetForegroundWindow(hWnd);
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, kTrayCmdShow, L"Open Hip Locomotion VR");
                AppendMenuW(menu, MF_STRING, kTrayCmdCalibrate, L"Recalibrate Hip Forward (3s)");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, kTrayCmdExit, L"Exit");
                SetForegroundWindow(hWnd);
                const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hWnd, nullptr);
                DestroyMenu(menu);
                if (cmd == kTrayCmdShow) {
                    g_windowVisible = true;
                    ShowWindow(hWnd, SW_RESTORE);
                    ShowWindow(hWnd, SW_SHOW);
                    SetForegroundWindow(hWnd);
                } else if (cmd == kTrayCmdCalibrate) {
                    g_trayRecalibrateRequested = true;
                } else if (cmd == kTrayCmdExit) {
                    g_quitRequested = true;
                    PostQuitMessage(0);
                }
            }
            return 0;

        case WM_DESTROY:
            g_quitRequested = true;
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void RegisterTrayIcon(HWND hwnd, HICON icon, NOTIFYICONDATAW& nid) {
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kTrayIconMsg;
    nid.hIcon = icon;
    wcscpy_s(nid.szTip, L"Hip Locomotion VR (OpenVR + OpenXR)");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const std::wstring cmdLine = lpCmdLine ? lpCmdLine : L"";
    const bool startInBackground =
        (cmdLine.find(L"--steamvr") != std::wstring::npos) ||
        (cmdLine.find(L"--background") != std::wstring::npos);

    // Optional headless documentation screenshot capture: --capture-screenshots <output_dir>
    std::filesystem::path screenshotOutDir;
    const size_t capPos = cmdLine.find(L"--capture-screenshots");
    if (capPos != std::wstring::npos) {
        std::wstring rest = cmdLine.substr(capPos + wcslen(L"--capture-screenshots"));
        while (!rest.empty() && (rest.front() == L' ' || rest.front() == L'\t')) rest.erase(rest.begin());
        if (!rest.empty() && rest.front() == L'"') {
            rest.erase(rest.begin());
            const size_t q = rest.find(L'"');
            if (q != std::wstring::npos) rest = rest.substr(0, q);
        } else {
            const size_t sp = rest.find(L' ');
            if (sp != std::wstring::npos) rest = rest.substr(0, sp);
        }
        if (!rest.empty()) {
            screenshotOutDir = std::filesystem::path(rest);
        }
    }
    const bool captureMode = !screenshotOutDir.empty();

    g_showExistingWindowMsg = RegisterWindowMessageW(L"HipLocomotionVR_ShowDesktopWindow");

    HANDLE singleInstanceMutex = captureMode ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\HipLocomotionVR_AppSingleton_v1");
    if (singleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!startInBackground) {
            PostMessageW(HWND_BROADCAST, g_showExistingWindowMsg, 0, 0);
        }
        CloseHandle(singleInstanceMutex);
        return 0;
    }

    HICON appIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    if (!appIcon) {
        appIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = appIcon;
    wc.hIconSm = appIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"HipLocomotionVRWindowClass";
    RegisterClassExW(&wc);

    RECT wr = {0, 0, hiploco::app::DashboardOverlay::kOverlayWidth, hiploco::app::DashboardOverlay::kOverlayHeight};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Hip Locomotion VR - OpenVR & OpenXR",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left,
        wr.bottom - wr.top,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );

    BOOL useDarkMode = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &useDarkMode, sizeof(useDarkMode));

    NOTIFYICONDATAW trayNid{};
    RegisterTrayIcon(hwnd, appIcon, trayNid);

    g_windowVisible = !startInBackground && !captureMode;
    if (g_windowVisible) {
        ShowWindow(hwnd, nCmdShow);
        UpdateWindow(hwnd);
    } else {
        ShowWindow(hwnd, SW_HIDE);
    }

    hiploco::AppConfig config{};
    if (!captureMode) {
        hiploco::LoadConfig(config);
    }

    const std::filesystem::path exeDir = GetExecutableDir();
    const std::filesystem::path iconPath = exeDir / "resources" / "icons" / "dashboard_icon.png";

    hiploco::app::DashboardOverlay overlay;
    if (!overlay.InitializeD3D(hwnd)) {
        Shell_NotifyIconW(NIM_DELETE, &trayNid);
        DestroyWindow(hwnd);
        if (singleInstanceMutex) CloseHandle(singleInstanceMutex);
        return 1;
    }
    g_overlayPtr = &overlay;

    hiploco::app::TrackerManager trackerManager;
    hiploco::app::LocomotionEngine engine;

    if (captureMode) {
        config.enabled = true;
        config.selectedTrackerSerial = "LHR-DEMO-WAIST";
        overlay.CaptureScreenshotBmp(screenshotOutDir / "dashboard-trackers.bmp", 0, false, trackerManager, engine, config);
        overlay.CaptureScreenshotBmp(screenshotOutDir / "dashboard-recalibrate.bmp", 0, true, trackerManager, engine, config);
        overlay.CaptureScreenshotBmp(screenshotOutDir / "dashboard-settings.bmp", 1, false, trackerManager, engine, config);
        overlay.CaptureScreenshotBmp(screenshotOutDir / "dashboard-setup.bmp", 2, false, trackerManager, engine, config);
        g_overlayPtr = nullptr;
        overlay.ShutdownD3D();
        Shell_NotifyIconW(NIM_DELETE, &trayNid);
        DestroyWindow(hwnd);
        UnregisterClassW(wc.lpszClassName, hInstance);
        return 0;
    }

    engine.InitializeIPC();

    bool vrConnected = false;
    uint64_t lastVrConnectAttemptMs = 0;

    auto tryConnectSteamVR = [&]() {
        const uint64_t now = GetTickCount64();
        if (lastVrConnectAttemptMs != 0 && (now - lastVrConnectAttemptMs) < 2500) {
            return;
        }
        lastVrConnectAttemptMs = now;

        if (!startInBackground && !IsSteamVrServerRunning()) {
            return;
        }

        vr::EVRInitError initErr = vr::VRInitError_None;
        vr::VR_Init(&initErr, vr::VRApplication_Overlay);
        if (initErr == vr::VRInitError_None && vr::VRSystem() && vr::VROverlay()) {
            vrConnected = true;
            overlay.InitializeVrOverlay(iconPath);
            trackerManager.ForceRefreshMetadata();
        }
    };

    tryConnectSteamVR();

    // Main 90Hz locomotion + UI loop
    while (!g_quitRequested) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) {
                g_quitRequested = true;
            }
        }
        if (g_quitRequested) {
            break;
        }

        if (!vrConnected) {
            tryConnectSteamVR();
        }

        bool dashboardOpen = false;
        bool devicesChanged = false;
        if (vrConnected) {
            if (!overlay.PollVrEvents(dashboardOpen, devicesChanged)) {
                overlay.ShutdownVrOverlay();
                vr::VR_Shutdown();
                vrConnected = false;
                if (startInBackground) {
                    break;
                }
            }
        }

        trackerManager.Update(vrConnected, devicesChanged);

        if (g_trayRecalibrateRequested) {
            g_trayRecalibrateRequested = false;
            engine.StartRecalibrateCountdown(config.recalibrateTimerSec);
        }

        engine.Update(vrConnected, dashboardOpen, trackerManager, config);

        const auto actions = overlay.RenderFrame(
            g_windowVisible,
            g_clientWidth,
            g_clientHeight,
            trackerManager,
            engine,
            config
        );

        if (actions.requestRefreshDevices) {
            trackerManager.ForceRefreshMetadata();
        }
        if (actions.requestTrackerChanged) {
            engine.OnTrackerSelectionChanged(config);
        }
        if (actions.requestStartRecalibrate) {
            engine.StartRecalibrateCountdown(config.recalibrateTimerSec);
        }
        if (actions.requestCancelRecalibrate) {
            engine.CancelRecalibrateCountdown();
        }
        if (actions.requestSaveConfig) {
            hiploco::SaveConfig(config);
        }

        if (!g_windowVisible) {
            std::this_thread::sleep_for(std::chrono::milliseconds(11));
        }
    }

    g_overlayPtr = nullptr;
    if (vrConnected) {
        overlay.ShutdownVrOverlay();
        vr::VR_Shutdown();
    }
    overlay.ShutdownD3D();

    Shell_NotifyIconW(NIM_DELETE, &trayNid);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, hInstance);
    if (singleInstanceMutex) {
        CloseHandle(singleInstanceMutex);
    }
    return 0;
}
