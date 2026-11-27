#pragma once

#include <string>
#include <vector>

#include "LocomotionEngine.hpp"
#include "TrackerManager.hpp"
#include "hiploco/Config.hpp"

namespace hiploco::app {

struct UIActions {
    bool requestStartRecalibrate = false;
    bool requestCancelRecalibrate = false;
    bool requestSaveConfig = false;
    bool requestTrackerChanged = false;
    bool requestRefreshDevices = false;
};

class DashboardUI {
public:
    DashboardUI();

    void ApplyTheme();

    // Renders the complete SteamVR Dashboard / Desktop UI inside the current ImGui frame.
    UIActions Render(
        float canvasWidth,
        float canvasHeight,
        bool isVrOverlayMode,
        const TrackerManager& trackerManager,
        const LocomotionEngine& engine,
        AppConfig& config
    );

    // Renders the compact floating VR HMD countdown toast shown if the user closes the dashboard during the 3s timer.
    void RenderCalibrationHudToast(
        float canvasWidth,
        float canvasHeight,
        const TelemetrySnapshot& telemetry
    );

    // Configures deterministic sample state for headless README screenshot generation (zero PII).
    void ConfigureScreenshotMode(int tabIndex, bool showRecalibratingBanner);

private:
    enum class ActiveTab {
        Trackers = 0,
        Settings = 1,
        Diagnostics = 2
    };

    void RefreshSystemDiagnostics();
    void BuildDemoTrackers();

    void RenderHeaderBar(
        const TelemetrySnapshot& telemetry,
        AppConfig& config,
        UIActions& actions
    );

    void RenderTrackersTab(
        const std::vector<TrackedDeviceInfo>& devices,
        const TrackedDeviceInfo* resolvedActive,
        const TelemetrySnapshot& telemetry,
        AppConfig& config,
        UIActions& actions
    );

    void RenderBodyRolePreview(
        const std::vector<TrackedDeviceInfo>& devices,
        const TrackedDeviceInfo* resolvedActive,
        const TrackedDeviceInfo* previewedDevice,
        AppConfig& config,
        UIActions& actions
    );

    void RenderCompassAndStickPreview(
        const TelemetrySnapshot& telemetry,
        const AppConfig& config
    );

    void RenderSettingsTab(AppConfig& config, UIActions& actions);
    void RenderDiagnosticsTab(const TelemetrySnapshot& telemetry, const AppConfig& config);

    ActiveTab activeTab_ = ActiveTab::Trackers;
    std::string hoveredTrackerSerial_;
    bool showDemoPreview_ = false;
    bool screenshotMode_ = false;
    bool screenshotRecalBanner_ = false;
    std::vector<TrackedDeviceInfo> demoTrackers_;

    // Cached Windows registry / setup diagnostic checks
    uint64_t lastDiagCheckMs_ = 0;
    bool openxrLayerRegisteredHklm_ = false;
    bool openxrLayerRegisteredHkcu_ = false;
    std::string openxrManifestPathFound_;
    bool openvrDriverRegistered_ = false;
    std::string openvrDriverPathFound_;
};

} // namespace hiploco::app
