#pragma once

#include <filesystem>
#include <string>

#include "Math.hpp"
#include "SharedState.hpp"

namespace hiploco {

struct AppConfig {
    bool enabled = true;
    bool openvrDriverEnabled = true;
    bool openxrLayerEnabled = true;
    bool autoMuteOpenvrOnOpenxr = true;
    bool openxrStandaloneFallback = true;

    // Empty string = Auto-select Waist tracker (falls back to Chest, then first tracked GenericTracker)
    std::string selectedTrackerSerial;
    // Preferred OpenXR role path for standalone fallback (default waist)
    std::string openxrFallbackRolePath = "/user/vive_tracker_htcx/role/waist";

    bool showControllersInList = false;
    bool invertYaw = false;
    float recalibrateTimerSec = 3.0f;

    TargetHand targetHand = TargetHand::Left;
    ReferenceMode referenceMode = ReferenceMode::HMD;

    float manualYawOffsetDeg = 0.0f;
    float yawSmoothing = 0.15f;     // [0.0, 0.95]
    float stickDeadzone = 0.05f;    // [0.0, 0.40]

    // Persisted tracker calibration vectors so calibration survives restarts when tracker stays mounted
    bool hasSavedCalibration = false;
    std::string calibratedTrackerSerial;
    Vec3 calibratedLocalForward = {0.0f, 0.0f, -1.0f};
    Vec3 calibratedLocalRight = {1.0f, 0.0f, 0.0f};
};

std::filesystem::path GetDefaultConfigPath();
bool LoadConfig(AppConfig& config, const std::filesystem::path& path = GetDefaultConfigPath());
bool SaveConfig(const AppConfig& config, const std::filesystem::path& path = GetDefaultConfigPath());

} // namespace hiploco
