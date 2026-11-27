#include "hiploco/Config.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>

namespace hiploco {

std::filesystem::path GetDefaultConfigPath() {
    PWSTR appDataPath = nullptr;
    std::filesystem::path baseDir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) && appDataPath) {
        baseDir = std::filesystem::path(appDataPath);
        CoTaskMemFree(appDataPath);
    } else {
        baseDir = std::filesystem::current_path();
    }
    return baseDir / "HipLocomotionVR" / "config.json";
}

bool LoadConfig(AppConfig& config, const std::filesystem::path& path) {
    try {
        if (!std::filesystem::exists(path)) {
            return false;
        }
        std::ifstream file(path);
        if (!file.is_open()) {
            return false;
        }
        nlohmann::json j;
        file >> j;

        config.enabled = j.value("enabled", config.enabled);
        config.openvrDriverEnabled = j.value("openvrDriverEnabled", config.openvrDriverEnabled);
        config.openxrLayerEnabled = j.value("openxrLayerEnabled", config.openxrLayerEnabled);
        config.autoMuteOpenvrOnOpenxr = j.value("autoMuteOpenvrOnOpenxr", config.autoMuteOpenvrOnOpenxr);
        config.openxrStandaloneFallback = j.value("openxrStandaloneFallback", config.openxrStandaloneFallback);

        config.selectedTrackerSerial = j.value("selectedTrackerSerial", config.selectedTrackerSerial);
        config.openxrFallbackRolePath = j.value("openxrFallbackRolePath", config.openxrFallbackRolePath);

        config.showControllersInList = j.value("showControllersInList", config.showControllersInList);
        config.invertYaw = j.value("invertYaw", config.invertYaw);
        config.recalibrateTimerSec = std::clamp(j.value("recalibrateTimerSec", config.recalibrateTimerSec), 1.0f, 10.0f);

        config.targetHand = static_cast<TargetHand>(j.value("targetHand", static_cast<uint32_t>(config.targetHand)));
        config.referenceMode = static_cast<ReferenceMode>(j.value("referenceMode", static_cast<uint32_t>(config.referenceMode)));

        config.manualYawOffsetDeg = std::clamp(j.value("manualYawOffsetDeg", config.manualYawOffsetDeg), -180.0f, 180.0f);
        config.yawSmoothing = std::clamp(j.value("yawSmoothing", config.yawSmoothing), 0.0f, 0.95f);
        config.stickDeadzone = std::clamp(j.value("stickDeadzone", config.stickDeadzone), 0.0f, 0.40f);

        config.hasSavedCalibration = j.value("hasSavedCalibration", config.hasSavedCalibration);
        config.calibratedTrackerSerial = j.value("calibratedTrackerSerial", config.calibratedTrackerSerial);
        if (j.contains("calibratedLocalForward") && j["calibratedLocalForward"].is_array() && j["calibratedLocalForward"].size() == 3) {
            config.calibratedLocalForward = {
                j["calibratedLocalForward"][0].get<float>(),
                j["calibratedLocalForward"][1].get<float>(),
                j["calibratedLocalForward"][2].get<float>()
            };
        }
        if (j.contains("calibratedLocalRight") && j["calibratedLocalRight"].is_array() && j["calibratedLocalRight"].size() == 3) {
            config.calibratedLocalRight = {
                j["calibratedLocalRight"][0].get<float>(),
                j["calibratedLocalRight"][1].get<float>(),
                j["calibratedLocalRight"][2].get<float>()
            };
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool SaveConfig(const AppConfig& config, const std::filesystem::path& path) {
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        nlohmann::json j = {
            {"enabled", config.enabled},
            {"openvrDriverEnabled", config.openvrDriverEnabled},
            {"openxrLayerEnabled", config.openxrLayerEnabled},
            {"autoMuteOpenvrOnOpenxr", config.autoMuteOpenvrOnOpenxr},
            {"openxrStandaloneFallback", config.openxrStandaloneFallback},
            {"selectedTrackerSerial", config.selectedTrackerSerial},
            {"openxrFallbackRolePath", config.openxrFallbackRolePath},
            {"showControllersInList", config.showControllersInList},
            {"invertYaw", config.invertYaw},
            {"recalibrateTimerSec", config.recalibrateTimerSec},
            {"targetHand", static_cast<uint32_t>(config.targetHand)},
            {"referenceMode", static_cast<uint32_t>(config.referenceMode)},
            {"manualYawOffsetDeg", config.manualYawOffsetDeg},
            {"yawSmoothing", config.yawSmoothing},
            {"stickDeadzone", config.stickDeadzone},
            {"hasSavedCalibration", config.hasSavedCalibration},
            {"calibratedTrackerSerial", config.calibratedTrackerSerial},
            {"calibratedLocalForward", {config.calibratedLocalForward.x, config.calibratedLocalForward.y, config.calibratedLocalForward.z}},
            {"calibratedLocalRight", {config.calibratedLocalRight.x, config.calibratedLocalRight.y, config.calibratedLocalRight.z}}
        };

        const auto tmpPath = path.wstring() + L".tmp";
        {
            std::ofstream file(tmpPath, std::ios::trunc);
            if (!file.is_open()) {
                return false;
            }
            file << j.dump(2) << "\n";
        }
        std::error_code ec;
        std::filesystem::rename(tmpPath, path, ec);
        if (ec) {
            std::filesystem::copy_file(tmpPath, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpPath, ec);
        }
        return !ec;
    } catch (...) {
        return false;
    }
}

} // namespace hiploco
