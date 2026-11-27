#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <openvr.h>

#include "hiploco/Math.hpp"
#include "hiploco/TrackerRoles.hpp"

namespace hiploco::app {

struct TrackedDeviceInfo {
    vr::TrackedDeviceIndex_t index = vr::k_unTrackedDeviceIndexInvalid;
    vr::ETrackedDeviceClass deviceClass = vr::TrackedDeviceClass_Invalid;
    std::string serial;
    std::string model;
    std::string manufacturer;
    std::string registeredDeviceType;
    std::string controllerType;
    std::string rawRoleString;      // Exact SteamVR role string (from steamvr.vrsettings or Prop_ControllerType_String)
    TrackerRole role = TrackerRole::None;
    bool hasAssignedRole = false;

    bool isConnected = false;
    bool poseValid = false;
    vr::ETrackingResult trackingResult = vr::TrackingResult_Uninitialized;

    bool hasBattery = false;
    float batteryPercent = -1.0f;   // 0.0 .. 1.0
    bool isCharging = false;

    Mat3 worldRot{};
    Vec3 worldPos{};
    float rawYawRad = 0.0f;

    bool IsController() const noexcept {
        return deviceClass == vr::TrackedDeviceClass_Controller;
    }
    bool IsTracker() const noexcept {
        return deviceClass == vr::TrackedDeviceClass_GenericTracker;
    }
};

class TrackerManager {
public:
    TrackerManager() = default;

    // Refreshes device metadata/roles periodically and live poses every frame from OpenVR.
    void Update(bool vrConnected, bool forceMetadataRefresh = false);

    const std::vector<TrackedDeviceInfo>& GetDevices() const noexcept { return devices_; }

    // Resolves the currently active locomotion tracker according to selectedSerial.
    // Empty selectedSerial => Auto-select (Waist role -> Chest role -> first tracked GenericTracker).
    const TrackedDeviceInfo* ResolveSelectedTracker(const std::string& selectedSerial, bool allowControllers) const;

    // Reference device (HMD / Left Controller / Right Controller) poses & active hand controller metadata.
    bool HasValidHmdPose() const noexcept { return hmdPoseValid_; }
    const Mat3& GetHmdRotation() const noexcept { return hmdRot_; }

    bool HasValidLeftControllerPose() const noexcept { return leftCtrlPoseValid_; }
    const Mat3& GetLeftControllerRotation() const noexcept { return leftCtrlRot_; }
    const std::string& GetLeftControllerSerial() const noexcept { return leftCtrlSerial_; }
    vr::TrackedDeviceIndex_t GetLeftControllerIndex() const noexcept { return leftCtrlIndex_; }

    bool HasValidRightControllerPose() const noexcept { return rightCtrlPoseValid_; }
    const Mat3& GetRightControllerRotation() const noexcept { return rightCtrlRot_; }
    const std::string& GetRightControllerSerial() const noexcept { return rightCtrlSerial_; }
    vr::TrackedDeviceIndex_t GetRightControllerIndex() const noexcept { return rightCtrlIndex_; }

    void ForceRefreshMetadata() { lastMetadataRefreshMs_ = 0; }

private:
    static std::string GetStringProp(vr::TrackedDeviceIndex_t idx, vr::ETrackedDeviceProperty prop);
    static void ResolveDeviceRole(TrackedDeviceInfo& info);
    void RefreshMetadata();

    std::vector<TrackedDeviceInfo> devices_;
    vr::TrackedDevicePose_t rawPoses_[vr::k_unMaxTrackedDeviceCount]{};
    uint64_t lastMetadataRefreshMs_ = 0;

    bool hmdPoseValid_ = false;
    Mat3 hmdRot_{};

    vr::TrackedDeviceIndex_t leftCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
    std::string leftCtrlSerial_;
    bool leftCtrlPoseValid_ = false;
    Mat3 leftCtrlRot_{};

    vr::TrackedDeviceIndex_t rightCtrlIndex_ = vr::k_unTrackedDeviceIndexInvalid;
    std::string rightCtrlSerial_;
    bool rightCtrlPoseValid_ = false;
    Mat3 rightCtrlRot_{};
};

} // namespace hiploco::app
