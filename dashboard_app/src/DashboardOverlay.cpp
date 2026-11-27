#include "DashboardOverlay.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

namespace hiploco::app {

DashboardOverlay::~DashboardOverlay() {
    ShutdownVrOverlay();
    ShutdownD3D();
}

bool DashboardOverlay::InitializeD3D(HWND hwnd) {
    hwnd_ = hwnd;

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = kOverlayWidth;
    sd.BufferDesc.Height = kOverlayHeight;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL featureLevels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL createdLevel = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        featureLevels,
        2,
        D3D11_SDK_VERSION,
        &sd,
        &swapChain_,
        &device_,
        &createdLevel,
        &context_
    );
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            featureLevels,
            2,
            D3D11_SDK_VERSION,
            &sd,
            &swapChain_,
            &device_,
            &createdLevel,
            &context_
        );
        if (FAILED(hr)) {
            return false;
        }
    }

    CreateDesktopBackBufferRtv();
    if (!CreateOffscreenTargets()) {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    const char* segoePath = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (std::filesystem::exists(segoePath)) {
        io.Fonts->AddFontFromFileTTF(segoePath, 20.0f);
    } else {
        io.Fonts->AddFontDefault();
    }

    ui_.ApplyTheme();

    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(device_.Get(), context_.Get());
    imguiInitialized_ = true;
    return true;
}

void DashboardOverlay::CreateDesktopBackBufferRtv() {
    desktopRtv_.Reset();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (SUCCEEDED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
        device_->CreateRenderTargetView(backBuffer.Get(), nullptr, &desktopRtv_);
    }
}

bool DashboardOverlay::CreateOffscreenTargets() {
    vrOverlayRtv_.Reset();
    vrOverlayTex_.Reset();
    vrHudRtv_.Reset();
    vrHudTex_.Reset();

    auto makeTarget = [&](int w, int h, Microsoft::WRL::ComPtr<ID3D11Texture2D>& tex, Microsoft::WRL::ComPtr<ID3D11RenderTargetView>& rtv) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device_->CreateTexture2D(&desc, nullptr, &tex))) return false;
        if (FAILED(device_->CreateRenderTargetView(tex.Get(), nullptr, &rtv))) return false;
        return true;
    };

    return makeTarget(kOverlayWidth, kOverlayHeight, vrOverlayTex_, vrOverlayRtv_) &&
           makeTarget(kHudWidth, kHudHeight, vrHudTex_, vrHudRtv_);
}

void DashboardOverlay::ResizeDesktopSwapChain(int width, int height) {
    if (!swapChain_ || width <= 0 || height <= 0) {
        return;
    }
    desktopRtv_.Reset();
    swapChain_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0);
    CreateDesktopBackBufferRtv();
}

void DashboardOverlay::ShutdownD3D() {
    if (imguiInitialized_) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        imguiInitialized_ = false;
    }
    vrHudRtv_.Reset();
    vrHudTex_.Reset();
    vrOverlayRtv_.Reset();
    vrOverlayTex_.Reset();
    desktopRtv_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
}

bool DashboardOverlay::InitializeVrOverlay(const std::filesystem::path& iconPath) {
    auto* overlay = vr::VROverlay();
    if (!overlay) {
        return false;
    }

    const vr::EVROverlayError err = overlay->CreateDashboardOverlay(
        "hiplocomotion.vr.dashboard",
        "Hip Locomotion",
        &mainHandle_,
        &thumbHandle_
    );
    if (err != vr::VROverlayError_None) {
        mainHandle_ = vr::k_ulOverlayHandleInvalid;
        thumbHandle_ = vr::k_ulOverlayHandleInvalid;
        return false;
    }

    overlay->SetOverlayWidthInMeters(mainHandle_, 2.5f);
    overlay->SetOverlayInputMethod(mainHandle_, vr::VROverlayInputMethod_Mouse);

    const vr::HmdVector2_t mouseScale{
        static_cast<float>(kOverlayWidth),
        static_cast<float>(kOverlayHeight)
    };
    overlay->SetOverlayMouseScale(mainHandle_, &mouseScale);
    overlay->SetOverlayFlag(mainHandle_, vr::VROverlayFlags_SendVRSmoothScrollEvents, true);
    overlay->SetOverlayFlag(mainHandle_, vr::VROverlayFlags_SendVRDiscreteScrollEvents, true);

    if (std::filesystem::exists(iconPath)) {
        const std::string utf8Icon = iconPath.string();
        overlay->SetOverlayFromFile(thumbHandle_, utf8Icon.c_str());
    }

    // Create optional floating HMD countdown HUD overlay (only shown if dashboard closes during 3s recalibrate)
    if (overlay->CreateOverlay("hiplocomotion.vr.calhud", "Hip Locomotion Calibration HUD", &calHudHandle_) == vr::VROverlayError_None) {
        overlay->SetOverlayWidthInMeters(calHudHandle_, 0.44f);
        overlay->SetOverlayInputMethod(calHudHandle_, vr::VROverlayInputMethod_None);
        vr::HmdMatrix34_t relTransform = {{
            {1.0f, 0.0f, 0.0f,  0.00f},
            {0.0f, 1.0f, 0.0f, -0.14f},
            {0.0f, 0.0f, 1.0f, -1.25f}
        }};
        overlay->SetOverlayTransformTrackedDeviceRelative(calHudHandle_, vr::k_unTrackedDeviceIndex_Hmd, &relTransform);
        overlay->HideOverlay(calHudHandle_);
        calHudShown_ = false;
    }

    return true;
}

void DashboardOverlay::ShutdownVrOverlay() {
    if (auto* overlay = vr::VROverlay()) {
        if (calHudHandle_ != vr::k_ulOverlayHandleInvalid) {
            overlay->DestroyOverlay(calHudHandle_);
        }
        if (mainHandle_ != vr::k_ulOverlayHandleInvalid) {
            overlay->DestroyOverlay(mainHandle_);
        }
        if (thumbHandle_ != vr::k_ulOverlayHandleInvalid) {
            overlay->DestroyOverlay(thumbHandle_);
        }
    }
    calHudHandle_ = vr::k_ulOverlayHandleInvalid;
    mainHandle_ = vr::k_ulOverlayHandleInvalid;
    thumbHandle_ = vr::k_ulOverlayHandleInvalid;
    calHudShown_ = false;
}

bool DashboardOverlay::IsVrOverlayVisible() const {
    auto* overlay = vr::VROverlay();
    if (!overlay || mainHandle_ == vr::k_ulOverlayHandleInvalid) {
        return false;
    }
    return overlay->IsOverlayVisible(mainHandle_);
}

bool DashboardOverlay::IsDashboardVisible() const {
    auto* overlay = vr::VROverlay();
    return overlay ? overlay->IsDashboardVisible() : false;
}

bool DashboardOverlay::PollVrEvents(bool& outDashboardOpen, bool& outDeviceListChanged) {
    outDashboardOpen = false;
    outDeviceListChanged = false;

    auto* sys = vr::VRSystem();
    auto* overlay = vr::VROverlay();
    if (!sys || !overlay) {
        return true;
    }

    outDashboardOpen = overlay->IsDashboardVisible();

    vr::VREvent_t ev{};
    while (sys->PollNextEvent(&ev, sizeof(ev))) {
        switch (ev.eventType) {
            case vr::VREvent_Quit:
                sys->AcknowledgeQuit_Exiting();
                return false;
            case vr::VREvent_TrackedDeviceActivated:
            case vr::VREvent_TrackedDeviceDeactivated:
            case vr::VREvent_TrackedDeviceUpdated:
            case vr::VREvent_TrackedDeviceRoleChanged:
            case vr::VREvent_PropertyChanged:
                outDeviceListChanged = true;
                break;
            default:
                break;
        }
    }

    // Translate OpenVR overlay laser-pointer events into Dear ImGui IO when our dashboard tab is active
    if (mainHandle_ != vr::k_ulOverlayHandleInvalid && overlay->IsOverlayVisible(mainHandle_)) {
        ImGuiIO& io = ImGui::GetIO();
        while (overlay->PollNextOverlayEvent(mainHandle_, &ev, sizeof(ev))) {
            switch (ev.eventType) {
                case vr::VREvent_MouseMove: {
                    const float mx = ev.data.mouse.x;
                    const float my = static_cast<float>(kOverlayHeight) - ev.data.mouse.y;
                    io.AddMousePosEvent(mx, my);
                    break;
                }
                case vr::VREvent_MouseButtonDown:
                    if (ev.data.mouse.button == vr::VRMouseButton_Left) io.AddMouseButtonEvent(0, true);
                    else if (ev.data.mouse.button == vr::VRMouseButton_Right) io.AddMouseButtonEvent(1, true);
                    break;
                case vr::VREvent_MouseButtonUp:
                    if (ev.data.mouse.button == vr::VRMouseButton_Left) io.AddMouseButtonEvent(0, false);
                    else if (ev.data.mouse.button == vr::VRMouseButton_Right) io.AddMouseButtonEvent(1, false);
                    break;
                case vr::VREvent_ScrollSmooth:
                    io.AddMouseWheelEvent(ev.data.scroll.xdelta * 4.0f, ev.data.scroll.ydelta * 4.0f);
                    break;
                case vr::VREvent_ScrollDiscrete:
                    io.AddMouseWheelEvent(ev.data.scroll.xdelta, ev.data.scroll.ydelta);
                    break;
                default:
                    break;
            }
        }
    }

    return true;
}

UIActions DashboardOverlay::RenderFrame(
    bool renderDesktopWindow,
    int desktopWidth,
    int desktopHeight,
    const TrackerManager& trackerManager,
    const LocomotionEngine& engine,
    AppConfig& config
) {
    UIActions actions{};
    const TelemetrySnapshot& telemetry = engine.GetTelemetry();
    const bool vrVisible = IsVrOverlayVisible();
    const bool dashOpen = IsDashboardVisible();

    const bool wantCalHud =
        (calHudHandle_ != vr::k_ulOverlayHandleInvalid) &&
        !dashOpen &&
        (telemetry.recalibrating || telemetry.calibrationFlashActive || telemetry.calibrationFailedFlash);

    if (auto* overlay = vr::VROverlay(); overlay && calHudHandle_ != vr::k_ulOverlayHandleInvalid) {
        if (wantCalHud && !calHudShown_) {
            overlay->ShowOverlay(calHudHandle_);
            calHudShown_ = true;
        } else if (!wantCalHud && calHudShown_) {
            overlay->HideOverlay(calHudHandle_);
            calHudShown_ = false;
        }
    }

    if (!vrVisible && !wantCalHud && !renderDesktopWindow) {
        return actions;
    }

    ImGuiIO& io = ImGui::GetIO();
    const float clearColor[4] = {0.06f, 0.09f, 0.14f, 1.0f};

    // Pass 1: Render SteamVR Dashboard Overlay texture when open in VR
    if (vrVisible && vrOverlayRtv_ && vrOverlayTex_) {
        ImGui_ImplDX11_NewFrame();
        io.DisplaySize = ImVec2(static_cast<float>(kOverlayWidth), static_cast<float>(kOverlayHeight));
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();

        actions = ui_.Render(
            static_cast<float>(kOverlayWidth),
            static_cast<float>(kOverlayHeight),
            true,
            trackerManager,
            engine,
            config
        );

        ImGui::Render();

        ID3D11RenderTargetView* rtv = vrOverlayRtv_.Get();
        context_->OMSetRenderTargets(1, &rtv, nullptr);
        context_->ClearRenderTargetView(rtv, clearColor);

        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(kOverlayWidth);
        vp.Height = static_cast<float>(kOverlayHeight);
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        vr::Texture_t tex{};
        tex.handle = vrOverlayTex_.Get();
        tex.eType = vr::TextureType_DirectX;
        tex.eColorSpace = vr::ColorSpace_Auto;
        vr::VROverlay()->SetOverlayTexture(mainHandle_, &tex);
    }

    // Pass 2: Render compact floating HMD calibration countdown toast if dashboard closed during 3s timer
    if (wantCalHud && vrHudRtv_ && vrHudTex_) {
        ImGui_ImplDX11_NewFrame();
        io.DisplaySize = ImVec2(static_cast<float>(kHudWidth), static_cast<float>(kHudHeight));
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();

        ui_.RenderCalibrationHudToast(
            static_cast<float>(kHudWidth),
            static_cast<float>(kHudHeight),
            telemetry
        );

        ImGui::Render();

        ID3D11RenderTargetView* rtv = vrHudRtv_.Get();
        context_->OMSetRenderTargets(1, &rtv, nullptr);
        const float transparentClear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        context_->ClearRenderTargetView(rtv, transparentClear);

        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(kHudWidth);
        vp.Height = static_cast<float>(kHudHeight);
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        vr::Texture_t tex{};
        tex.handle = vrHudTex_.Get();
        tex.eType = vr::TextureType_DirectX;
        tex.eColorSpace = vr::ColorSpace_Auto;
        vr::VROverlay()->SetOverlayTexture(calHudHandle_, &tex);
    }

    // Pass 3: Render Desktop Companion Window when visible
    if (renderDesktopWindow && desktopRtv_ && swapChain_ && desktopWidth > 0 && desktopHeight > 0) {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        UIActions desktopActions = ui_.Render(
            static_cast<float>(desktopWidth),
            static_cast<float>(desktopHeight),
            false,
            trackerManager,
            engine,
            config
        );
        if (!vrVisible) {
            actions = desktopActions;
        } else {
            actions.requestStartRecalibrate |= desktopActions.requestStartRecalibrate;
            actions.requestCancelRecalibrate |= desktopActions.requestCancelRecalibrate;
            actions.requestSaveConfig |= desktopActions.requestSaveConfig;
            actions.requestTrackerChanged |= desktopActions.requestTrackerChanged;
            actions.requestRefreshDevices |= desktopActions.requestRefreshDevices;
        }

        ImGui::Render();

        ID3D11RenderTargetView* rtv = desktopRtv_.Get();
        context_->OMSetRenderTargets(1, &rtv, nullptr);
        context_->ClearRenderTargetView(rtv, clearColor);

        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(desktopWidth);
        vp.Height = static_cast<float>(desktopHeight);
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        swapChain_->Present(1, 0);
    }

    return actions;
}

bool DashboardOverlay::CaptureScreenshotBmp(
    const std::filesystem::path& outBmpPath,
    int tabIndex,
    bool showRecalibratingBanner,
    const TrackerManager& trackerManager,
    const LocomotionEngine& engine,
    AppConfig& config
) {
    if (!device_ || !context_ || !vrOverlayTex_ || !vrOverlayRtv_) {
        return false;
    }

    ui_.ConfigureScreenshotMode(tabIndex, showRecalibratingBanner);
    ImGuiIO& io = ImGui::GetIO();
    const float clearColor[4] = {0.06f, 0.09f, 0.14f, 1.0f};

    // Render two frames so ImGui layout, scroll regions, and progress bars settle cleanly
    for (int pass = 0; pass < 2; ++pass) {
        ImGui_ImplDX11_NewFrame();
        io.DisplaySize = ImVec2(static_cast<float>(kOverlayWidth), static_cast<float>(kOverlayHeight));
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame();

        ui_.Render(
            static_cast<float>(kOverlayWidth),
            static_cast<float>(kOverlayHeight),
            true,
            trackerManager,
            engine,
            config
        );

        ImGui::Render();

        ID3D11RenderTargetView* rtv = vrOverlayRtv_.Get();
        context_->OMSetRenderTargets(1, &rtv, nullptr);
        context_->ClearRenderTargetView(rtv, clearColor);

        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(kOverlayWidth);
        vp.Height = static_cast<float>(kOverlayHeight);
        vp.MaxDepth = 1.0f;
        context_->RSSetViewports(1, &vp);

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    D3D11_TEXTURE2D_DESC desc{};
    vrOverlayTex_->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device_->CreateTexture2D(&desc, nullptr, &staging))) {
        return false;
    }

    context_->CopyResource(staging.Get(), vrOverlayTex_.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }

    if (outBmpPath.has_parent_path()) {
        std::filesystem::create_directories(outBmpPath.parent_path());
    }

    const uint32_t w = kOverlayWidth;
    const uint32_t h = kOverlayHeight;
    const uint32_t pixelBytes = w * h * 4;

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42; // "BM"
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + pixelBytes;

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = static_cast<LONG>(w);
    bih.biHeight = -static_cast<LONG>(h); // Top-down DIB
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = pixelBytes;

    std::vector<uint8_t> bgra(pixelBytes);
    const auto* src = static_cast<const uint8_t*>(mapped.pData);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = src + y * mapped.RowPitch;
        uint8_t* dstRow = bgra.data() + y * w * 4;
        for (uint32_t x = 0; x < w; ++x) {
            // Convert RGBA -> BGRA for Windows BMP
            dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
            dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
            dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
            dstRow[x * 4 + 3] = 255;
        }
    }
    context_->Unmap(staging.Get(), 0);

    std::ofstream out(outBmpPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    out.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
    out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
    return out.good();
}

} // namespace hiploco::app
