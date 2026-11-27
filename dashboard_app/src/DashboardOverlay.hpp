#pragma once

#include <d3d11.h>
#include <filesystem>
#include <wrl/client.h>

#include <openvr.h>

#include "DashboardUI.hpp"

namespace hiploco::app {

class DashboardOverlay {
public:
    static constexpr int kOverlayWidth = 1280;
    static constexpr int kOverlayHeight = 800;
    static constexpr int kHudWidth = 460;
    static constexpr int kHudHeight = 128;

    DashboardOverlay() = default;
    ~DashboardOverlay();

    bool InitializeD3D(HWND hwnd);
    void ShutdownD3D();
    void ResizeDesktopSwapChain(int width, int height);

    bool InitializeVrOverlay(const std::filesystem::path& iconPath);
    void ShutdownVrOverlay();

    // Polls SteamVR global events (quit, device changes) and overlay laser-mouse events.
    // Returns false when SteamVR requests application shutdown (VREvent_Quit).
    bool PollVrEvents(
        bool& outDashboardOpen,
        bool& outDeviceListChanged
    );

    bool IsVrOverlayVisible() const;
    bool IsDashboardVisible() const;

    // Renders UI to VR dashboard overlay texture (when visible), floating HMD calibration HUD toast (when active),
    // and/or Desktop window (when visible).
    UIActions RenderFrame(
        bool renderDesktopWindow,
        int desktopWidth,
        int desktopHeight,
        const TrackerManager& trackerManager,
        const LocomotionEngine& engine,
        AppConfig& config
    );

    // Renders a clean 1280x800 offscreen UI frame and writes an uncompressed 32-bit BGRA BMP for documentation screenshots.
    bool CaptureScreenshotBmp(
        const std::filesystem::path& outBmpPath,
        int tabIndex,
        bool showRecalibratingBanner,
        const TrackerManager& trackerManager,
        const LocomotionEngine& engine,
        AppConfig& config
    );

private:
    bool CreateOffscreenTargets();
    void CreateDesktopBackBufferRtv();

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> desktopRtv_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> vrOverlayTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> vrOverlayRtv_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> vrHudTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> vrHudRtv_;

    vr::VROverlayHandle_t mainHandle_ = vr::k_ulOverlayHandleInvalid;
    vr::VROverlayHandle_t thumbHandle_ = vr::k_ulOverlayHandleInvalid;
    vr::VROverlayHandle_t calHudHandle_ = vr::k_ulOverlayHandleInvalid;
    bool calHudShown_ = false;
    bool imguiInitialized_ = false;

    DashboardUI ui_;
};

} // namespace hiploco::app
