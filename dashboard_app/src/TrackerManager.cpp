#include "TrackerManager.hpp"

#include <algorithm>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace hiploco::app {

std::string TrackerManager::GetStringProp(vr::TrackedDeviceIndex_t idx, vr::ETrackedDeviceProperty prop) {
    auto* sys = vr::VRSystem();
    if (!sys) {
        return {};
    }
    char buffer[256] = {};
    vr::ETrackedPropertyError err = vr::TrackedProp_Success;
    const uint32_t len = sys->GetStringTrackedDeviceProperty(idx, prop, buffer, sizeof(buffer), &err);
    if (err != vr::TrackedProp_Success || len == 0) {
        return {};
    }
    buffer[sizeof(buffer) - 1] = '\0';
    return std::string(buffer);
}

void TrackerManager::ResolveDeviceRole(TrackedDeviceInfo& info) {
    info.rawRoleString.clear();
    info.role = TrackerRole::None;
    info.hasAssignedRole = false;

    // 1. Query SteamVR's [trackers] settings section using "/devices/<Prop_RegisteredDeviceType_String>"
    if (auto* settings = vr::VRSettings(); settings && !info.registeredDeviceType.empty()) {
        std::string key = info.registeredDeviceType;
        if (key.rfind("/devices/", 0) != 0) {
            key = "/devices/" + key;
        }
        char roleBuf[128] = {};
        vr::EVRSettingsError err = vr::VRSettingsError_None;
        settings->GetString("trackers", key.c_str(), roleBuf, sizeof(roleBuf), &err);
        if (err == vr::VRSettingsError_None && roleBuf[0] != '\0') {
            info.rawRoleString = roleBuf;
            info.role = ParseTrackerRole(roleBuf);
            info.hasAssignedRole = (info.role != TrackerRole::None);
            if (info.hasAssignedRole) {
                return;
            }
        }
    }

    // 2. Fallback: inspect Prop_ControllerType_String (e.g. "vive_tracker_waist", "vive_tracker_chest")
    if (!info.controllerType.empty()) {
        const TrackerRole parsed = ParseTrackerRole(info.controllerType);
        if (parsed != TrackerRole::None) {
            info.rawRoleString = info.controllerType;
            info.role = parsed;
            info.hasAssignedRole = true;
            return;
        }
    }

    // 3. Fallback: inspect model / serial naming hints (e.g., SlimeVR / Standable / owoTrack descriptive models)
    if (info.IsTracker()) {
        const TrackerRole fromModel = ParseTrackerRole(info.model);
        if (fromModel != TrackerRole::None) {
            info.rawRoleString = info.model;
            info.role = fromModel;
            info.hasAssignedRole = true;
            return;
        }
        const TrackerRole fromSerial = ParseTrackerRole(info.serial);
        if (fromSerial != TrackerRole::None) {
            info.rawRoleString = info.serial;
            info.role = fromSerial;
            info.hasAssignedRole = true;
            return;
        }
    }

    // 4. For controllers used as trackers, note hand hint
    if (info.IsController()) {
        auto* sys = vr::VRSystem();
        if (sys) {
            vr::ETrackedPropertyError err = vr::TrackedProp_Success;
            const int32_t hint = sys->GetInt32TrackedDeviceProperty(info.index, vr::Prop_ControllerRoleHint_Int32, &err);
            if (err == vr::TrackedProp_Success) {
                if (hint == vr::TrackedControllerRole_LeftHand) {
                    info.rawRoleString = "Controller_LeftHand";
                    info.role = TrackerRole::Handheld;
                    info.hasAssignedRole = true;
                } else if (hint == vr::TrackedControllerRole_RightHand) {
                    info.rawRoleString = "Controller_RightHand";
                    info.role = TrackerRole::Handheld;
                    info.hasAssignedRole = true;
                }
            }
        }
    }
}

void TrackerManager::RefreshMetadata() {
    auto* sys = vr::VRSystem();
    if (!sys) {
        devices_.clear();
        leftCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
        rightCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
        leftCtrlSerial_.clear();
        rightCtrlSerial_.clear();
        return;
    }

    // Track current SteamVR Left/Right controller serials for zero-unbinding driver hand resolution
    leftCtrlIndex_ = sys->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_LeftHand);
    leftCtrlSerial_ = (leftCtrlIndex_ < vr::k_unMaxTrackedDeviceCount)
        ? GetStringProp(leftCtrlIndex_, vr::Prop_SerialNumber_String)
        : std::string{};

    rightCtrlIndex_ = sys->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
    rightCtrlSerial_ = (rightCtrlIndex_ < vr::k_unMaxTrackedDeviceCount)
        ? GetStringProp(rightCtrlIndex_, vr::Prop_SerialNumber_String)
        : std::string{};

    std::vector<TrackedDeviceInfo> nextDevices;
    for (vr::TrackedDeviceIndex_t i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i) {
        if (!sys->IsTrackedDeviceConnected(i)) {
            continue;
        }
        const vr::ETrackedDeviceClass cls = sys->GetTrackedDeviceClass(i);
        if (cls != vr::TrackedDeviceClass_GenericTracker && cls != vr::TrackedDeviceClass_Controller) {
            continue;
        }

        TrackedDeviceInfo info{};
        info.index = i;
        info.deviceClass = cls;
        info.isConnected = true;
        info.serial = GetStringProp(i, vr::Prop_SerialNumber_String);
        info.model = GetStringProp(i, vr::Prop_ModelNumber_String);
        info.manufacturer = GetStringProp(i, vr::Prop_ManufacturerName_String);
        info.registeredDeviceType = GetStringProp(i, vr::Prop_RegisteredDeviceType_String);
        info.controllerType = GetStringProp(i, vr::Prop_ControllerType_String);

        if (info.serial.empty()) {
            info.serial = "Device_" + std::to_string(i);
        }
        if (info.model.empty()) {
            info.model = (cls == vr::TrackedDeviceClass_GenericTracker) ? "Generic VR Tracker" : "VR Controller";
        }

        vr::ETrackedPropertyError err = vr::TrackedProp_Success;
        const bool providesBattery = sys->GetBoolTrackedDeviceProperty(i, vr::Prop_DeviceProvidesBatteryStatus_Bool, &err);
        if (err == vr::TrackedProp_Success && providesBattery) {
            const float pct = sys->GetFloatTrackedDeviceProperty(i, vr::Prop_DeviceBatteryPercentage_Float, &err);
            if (err == vr::TrackedProp_Success && pct >= 0.0f && pct <= 1.0f) {
                info.hasBattery = true;
                info.batteryPercent = pct;
            }
            const bool charging = sys->GetBoolTrackedDeviceProperty(i, vr::Prop_DeviceIsCharging_Bool, &err);
            if (err == vr::TrackedProp_Success) {
                info.isCharging = charging;
            }
        }

        ResolveDeviceRole(info);
        nextDevices.push_back(std::move(info));
    }

    auto priorityOf = [](const TrackedDeviceInfo& d) -> int {
        if (d.IsTracker()) {
            if (d.role == TrackerRole::Waist) return 0;
            if (d.role == TrackerRole::Chest) return 1;
            if (d.hasAssignedRole) return 2;
            return 3;
        }
        return 10;
    };

    std::stable_sort(nextDevices.begin(), nextDevices.end(), [&](const TrackedDeviceInfo& a, const TrackedDeviceInfo& b) {
        const int pa = priorityOf(a);
        const int pb = priorityOf(b);
        if (pa != pb) return pa < pb;
        return a.serial < b.serial;
    });

    devices_ = std::move(nextDevices);
}

void TrackerManager::Update(bool vrConnected, bool forceMetadataRefresh) {
    if (!vrConnected || !vr::VRSystem()) {
        devices_.clear();
        hmdPoseValid_ = false;
        leftCtrlPoseValid_ = false;
        rightCtrlPoseValid_ = false;
        leftCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
        rightCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
        leftCtrlSerial_.clear();
        rightCtrlSerial_.clear();
        return;
    }

    const uint64_t now = GetTickCount64();
    if (forceMetadataRefresh || lastMetadataRefreshMs_ == 0 || (now - lastMetadataRefreshMs_) >= 350) {
        RefreshMetadata();
        lastMetadataRefreshMs_ = now;
    }

    auto* sys = vr::VRSystem();
    sys->GetDeviceToAbsoluteTrackingPose(
        vr::TrackingUniverseStanding,
        0.0f,
        rawPoses_,
        vr::k_unMaxTrackedDeviceCount
    );

    const auto& hmdPose = rawPoses_[vr::k_unTrackedDeviceIndex_Hmd];
    hmdPoseValid_ = hmdPose.bDeviceIsConnected && hmdPose.bPoseIsValid;
    if (hmdPoseValid_) {
        hmdRot_ = FromRowMajor34(hmdPose.mDeviceToAbsoluteTracking.m);
    }

    if (leftCtrlIndex_ < vr::k_unMaxTrackedDeviceCount) {
        const auto& p = rawPoses_[leftCtrlIndex_];
        leftCtrlPoseValid_ = p.bDeviceIsConnected && p.bPoseIsValid;
        if (leftCtrlPoseValid_) {
            leftCtrlRot_ = FromRowMajor34(p.mDeviceToAbsoluteTracking.m);
        }
    } else {
        leftCtrlPoseValid_ = false;
    }

    if (rightCtrlIndex_ < vr::k_unMaxTrackedDeviceCount) {
        const auto& p = rawPoses_[rightCtrlIndex_];
        rightCtrlPoseValid_ = p.bDeviceIsConnected && p.bPoseIsValid;
        if (rightCtrlPoseValid_) {
            rightCtrlRot_ = FromRowMajor34(p.mDeviceToAbsoluteTracking.m);
        }
    } else {
        rightCtrlPoseValid_ = false;
    }

    for (auto& dev : devices_) {
        if (dev.index >= vr::k_unMaxTrackedDeviceCount) {
            dev.poseValid = false;
            continue;
        }
        const auto& p = rawPoses_[dev.index];
        dev.isConnected = p.bDeviceIsConnected;
        dev.poseValid = p.bDeviceIsConnected && p.bPoseIsValid;
        dev.trackingResult = p.eTrackingResult;
        if (dev.poseValid) {
            dev.worldRot = FromRowMajor34(p.mDeviceToAbsoluteTracking.m);
            dev.worldPos = {
                p.mDeviceToAbsoluteTracking.m[0][3],
                p.mDeviceToAbsoluteTracking.m[1][3],
                p.mDeviceToAbsoluteTracking.m[2][3]
            };
            dev.rawYawRad = ExtractDeviceYaw(dev.worldRot);
        }
    }
}

const TrackedDeviceInfo* TrackerManager::ResolveSelectedTracker(
    const std::string& selectedSerial,
    bool allowControllers
) const {
    if (!selectedSerial.empty()) {
        for (const auto& dev : devices_) {
            if (dev.serial == selectedSerial) {
                return &dev;
            }
        }
    }

    const TrackedDeviceInfo* chestCandidate = nullptr;
    const TrackedDeviceInfo* firstValidTracker = nullptr;
    const TrackedDeviceInfo* firstAnyTracker = nullptr;

    for (const auto& dev : devices_) {
        if (!dev.IsTracker() && !allowControllers) {
            continue;
        }
        if (dev.IsTracker()) {
            if (dev.role == TrackerRole::Waist) {
                return &dev;
            }
            if (dev.role == TrackerRole::Chest && !chestCandidate) {
                chestCandidate = &dev;
            }
            if (dev.poseValid && !firstValidTracker) {
                firstValidTracker = &dev;
            }
            if (!firstAnyTracker) {
                firstAnyTracker = &dev;
            }
        }
    }

    if (chestCandidate) return chestCandidate;
    if (firstValidTracker) return firstValidTracker;
    return firstAnyTracker;
}

} // namespace hiploco::app
