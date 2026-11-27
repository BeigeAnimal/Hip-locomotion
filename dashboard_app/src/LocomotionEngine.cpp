#include "LocomotionEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace hiploco::app {

LocomotionEngine::LocomotionEngine() = default;

LocomotionEngine::~LocomotionEngine() {
    if (sharedState_.IsOpen()) {
        AppStateSnapshot off{};
        off.enabled = 0;
        off.heartbeatMs = 0;
        sharedState_.WriteAppState(off);
        sharedState_.Close();
    }
}

bool LocomotionEngine::InitializeIPC() {
    return sharedState_.OpenOrCreate();
}

void LocomotionEngine::PulseControllers(const TrackerManager& trackerManager, uint16_t durationMicros) {
    auto* sys = vr::VRSystem();
    if (!sys) {
        return;
    }
    const auto leftIdx = trackerManager.GetLeftControllerIndex();
    const auto rightIdx = trackerManager.GetRightControllerIndex();
    if (leftIdx < vr::k_unMaxTrackedDeviceCount) {
        sys->TriggerHapticPulse(leftIdx, 0, durationMicros);
    }
    if (rightIdx < vr::k_unMaxTrackedDeviceCount) {
        sys->TriggerHapticPulse(rightIdx, 0, durationMicros);
    }
}

void LocomotionEngine::StartRecalibrateCountdown(float durationSec) {
    const float clamped = std::clamp(durationSec, 1.0f, 10.0f);
    recalibrating_ = true;
    recalStartMs_ = GetTickCount64();
    recalDurationMs_ = static_cast<uint64_t>(std::round(clamped * 1000.0f));
    lastCountdownTickSec_ = static_cast<int>(std::ceil(clamped)) + 1;
}

void LocomotionEngine::CancelRecalibrateCountdown() {
    recalibrating_ = false;
    lastCountdownTickSec_ = -1;
}

bool LocomotionEngine::ResolveReferenceRotation(
    const TrackerManager& trackerManager,
    ReferenceMode mode,
    Mat3& outRot
) const {
    if (mode == ReferenceMode::LeftController && trackerManager.HasValidLeftControllerPose()) {
        outRot = trackerManager.GetLeftControllerRotation();
        return true;
    }
    if (mode == ReferenceMode::RightController && trackerManager.HasValidRightControllerPose()) {
        outRot = trackerManager.GetRightControllerRotation();
        return true;
    }
    if (trackerManager.HasValidHmdPose()) {
        outRot = trackerManager.GetHmdRotation();
        return true;
    }
    return false;
}

void LocomotionEngine::OnTrackerSelectionChanged(const AppConfig& config) {
    hasSmoothedYaw_ = false;
    if (config.hasSavedCalibration && !config.selectedTrackerSerial.empty() &&
        config.calibratedTrackerSerial == config.selectedTrackerSerial) {
        calibration_.localForward = config.calibratedLocalForward;
        calibration_.localRight = config.calibratedLocalRight;
        calibration_.valid = true;
        calibratedForSerial_ = config.calibratedTrackerSerial;
    } else {
        calibration_.valid = false;
        calibratedForSerial_.clear();
    }
}

bool LocomotionEngine::CalibrateNow(const TrackerManager& trackerManager, AppConfig& config) {
    const TrackedDeviceInfo* tracker = trackerManager.ResolveSelectedTracker(
        config.selectedTrackerSerial,
        config.showControllersInList
    );
    if (!tracker || !tracker->poseValid) {
        lastCalibrateMs_ = GetTickCount64();
        lastCalibrateSucceeded_ = false;
        return false;
    }

    // Calibration aligns tracker forward with the user's HMD forward (standing & looking straight ahead)
    Mat3 refRot{};
    if (trackerManager.HasValidHmdPose()) {
        refRot = trackerManager.GetHmdRotation();
    } else if (!ResolveReferenceRotation(trackerManager, config.referenceMode, refRot)) {
        lastCalibrateMs_ = GetTickCount64();
        lastCalibrateSucceeded_ = false;
        return false;
    }

    calibration_.Calibrate(refRot, tracker->worldRot);
    calibratedForSerial_ = tracker->serial;
    hasSmoothedYaw_ = false;
    lastCalibrateMs_ = GetTickCount64();
    lastCalibrateSucceeded_ = true;

    config.hasSavedCalibration = true;
    config.calibratedTrackerSerial = tracker->serial;
    config.calibratedLocalForward = calibration_.localForward;
    config.calibratedLocalRight = calibration_.localRight;
    SaveConfig(config);
    return true;
}

void LocomotionEngine::Update(
    bool vrConnected,
    bool dashboardOpen,
    TrackerManager& trackerManager,
    AppConfig& config
) {
    const uint64_t now = GetTickCount64();

    // Advance 3-second recalibrate timer if active
    if (recalibrating_) {
        const uint64_t elapsed = (now >= recalStartMs_) ? (now - recalStartMs_) : 0;
        if (elapsed >= recalDurationMs_) {
            recalibrating_ = false;
            lastCountdownTickSec_ = -1;
            const bool ok = CalibrateNow(trackerManager, config);
            if (vrConnected && ok) {
                PulseControllers(trackerManager, 3500);
            }
        } else {
            const float remaining = static_cast<float>(recalDurationMs_ - elapsed) / 1000.0f;
            const int ceilSec = static_cast<int>(std::ceil(remaining));
            if (ceilSec != lastCountdownTickSec_) {
                lastCountdownTickSec_ = ceilSec;
                if (vrConnected) {
                    PulseControllers(trackerManager, 1000);
                }
            }
            telemetry_.recalibrating = true;
            telemetry_.recalibrateRemainingSec = remaining;
            telemetry_.recalibrateTotalSec = static_cast<float>(recalDurationMs_) / 1000.0f;
        }
    }

    if (!recalibrating_) {
        telemetry_.recalibrating = false;
        telemetry_.recalibrateRemainingSec = 0.0f;
        telemetry_.recalibrateTotalSec = config.recalibrateTimerSec;
    }

    telemetry_.vrConnected = vrConnected;
    const bool flashWindow = (lastCalibrateMs_ != 0 && (now - lastCalibrateMs_) < 2200);
    telemetry_.calibrationFlashActive = flashWindow && lastCalibrateSucceeded_;
    telemetry_.calibrationFailedFlash = flashWindow && !lastCalibrateSucceeded_;

    // Read live status from OpenVR driver & OpenXR API layer
    if (sharedState_.IsOpen()) {
        OpenVrDriverStatus drv{};
        if (sharedState_.ReadOpenVrDriverStatus(drv) && SharedStateChannel::IsFresh(drv.heartbeatMs, 2500)) {
            telemetry_.openvrDriverAlive = true;
            telemetry_.openvrStatus = drv;
        } else {
            telemetry_.openvrDriverAlive = false;
            telemetry_.openvrStatus = {};
        }

        OpenXrLayerStatus xr{};
        if (sharedState_.ReadOpenXrLayerStatus(xr) && xr.active != 0 && SharedStateChannel::IsFresh(xr.heartbeatMs, 2500)) {
            telemetry_.openxrLayerAlive = true;
            telemetry_.openxrStatus = xr;
        } else {
            telemetry_.openxrLayerAlive = false;
            telemetry_.openxrStatus = {};
        }
    }

    const TrackedDeviceInfo* tracker = vrConnected
        ? trackerManager.ResolveSelectedTracker(config.selectedTrackerSerial, config.showControllersInList)
        : nullptr;

    AppStateSnapshot snapshot{};
    snapshot.enabled = config.enabled ? 1u : 0u;
    snapshot.openvrDriverEnabled = config.openvrDriverEnabled ? 1u : 0u;
    snapshot.openxrLayerEnabled = config.openxrLayerEnabled ? 1u : 0u;
    snapshot.autoMuteOpenvrOnOpenxr = config.autoMuteOpenvrOnOpenxr ? 1u : 0u;
    snapshot.targetHand = static_cast<uint32_t>(config.targetHand);
    snapshot.referenceMode = static_cast<uint32_t>(config.referenceMode);
    snapshot.dashboardOpen = dashboardOpen ? 1u : 0u;
    snapshot.deadzone = config.stickDeadzone;
    snapshot.heartbeatMs = now;

    std::strncpy(snapshot.leftControllerSerial, trackerManager.GetLeftControllerSerial().c_str(), sizeof(snapshot.leftControllerSerial) - 1);
    std::strncpy(snapshot.rightControllerSerial, trackerManager.GetRightControllerSerial().c_str(), sizeof(snapshot.rightControllerSerial) - 1);

    if (tracker) {
        telemetry_.trackerFound = true;
        telemetry_.trackerPoseValid = tracker->poseValid;
        telemetry_.activeTrackerSerial = tracker->serial;
        telemetry_.activeTrackerModel = tracker->model;
        telemetry_.activeTrackerRole = tracker->role;
        telemetry_.activeTrackerRawRole = tracker->rawRoleString;

        std::strncpy(snapshot.selectedTrackerSerial, tracker->serial.c_str(), sizeof(snapshot.selectedTrackerSerial) - 1);
        const auto vis = GetTrackerRoleVisual(tracker->role);
        std::strncpy(snapshot.selectedTrackerRole, vis.displayName, sizeof(snapshot.selectedTrackerRole) - 1);

        // Restore saved calibration automatically if it matches this tracker
        if ((!calibration_.valid || calibratedForSerial_ != tracker->serial) &&
            config.hasSavedCalibration && config.calibratedTrackerSerial == tracker->serial) {
            calibration_.localForward = config.calibratedLocalForward;
            calibration_.localRight = config.calibratedLocalRight;
            calibration_.valid = true;
            calibratedForSerial_ = tracker->serial;
            hasSmoothedYaw_ = false;
        }

        Mat3 refRot{};
        const bool hasRef = ResolveReferenceRotation(trackerManager, config.referenceMode, refRot);

        if (tracker->poseValid && hasRef) {
            // Initial fallback alignment if tracker has never been calibrated yet
            if (!calibration_.valid || calibratedForSerial_ != tracker->serial) {
                calibration_.Calibrate(trackerManager.HasValidHmdPose() ? trackerManager.GetHmdRotation() : refRot, tracker->worldRot);
                calibratedForSerial_ = tracker->serial;
                hasSmoothedYaw_ = false;
            }

            const float refYaw = ExtractDeviceYaw(refRot);
            const float hipYaw = WrapAngle(calibration_.ComputeHipYaw(tracker->worldRot) + config.manualYawOffsetDeg * kDegToRad);
            float rawDelta = AngleDelta(hipYaw, refYaw);
            if (config.invertYaw) {
                rawDelta = -rawDelta;
            }

            if (!hasSmoothedYaw_) {
                smoothedDeltaYaw_ = rawDelta;
                hasSmoothedYaw_ = true;
            } else {
                smoothedDeltaYaw_ = SmoothAngle(smoothedDeltaYaw_, rawDelta, config.yawSmoothing);
            }

            telemetry_.calibrated = calibration_.valid;
            telemetry_.refYawRad = refYaw;
            telemetry_.hipYawRad = hipYaw;
            telemetry_.deltaYawRad = smoothedDeltaYaw_;

            snapshot.trackerValid = 1;
            snapshot.calibrated = calibration_.valid ? 1u : 0u;
            snapshot.refYawRad = refYaw;
            snapshot.hipYawRad = hipYaw;
            snapshot.deltaYawRad = smoothedDeltaYaw_;
        } else {
            telemetry_.calibrated = calibration_.valid;
            snapshot.trackerValid = 0;
        }
    } else {
        telemetry_.trackerFound = false;
        telemetry_.trackerPoseValid = false;
        telemetry_.activeTrackerSerial.clear();
        telemetry_.activeTrackerModel.clear();
        telemetry_.activeTrackerRole = TrackerRole::None;
        telemetry_.activeTrackerRawRole.clear();
        snapshot.trackerValid = 0;
    }

    // Mirror true unrotated vs redirected stick telemetry from whichever backend is active
    if (telemetry_.openxrLayerAlive) {
        telemetry_.rawStickX = telemetry_.openxrStatus.lastRawX;
        telemetry_.rawStickY = telemetry_.openxrStatus.lastRawY;
        telemetry_.outStickX = telemetry_.openxrStatus.lastOutX;
        telemetry_.outStickY = telemetry_.openxrStatus.lastOutY;
    } else if (telemetry_.openvrDriverAlive) {
        telemetry_.rawStickX = telemetry_.openvrStatus.lastRawX;
        telemetry_.rawStickY = telemetry_.openvrStatus.lastRawY;
        telemetry_.outStickX = telemetry_.openvrStatus.lastAppliedX;
        telemetry_.outStickY = telemetry_.openvrStatus.lastAppliedY;
    } else {
        telemetry_.rawStickX = telemetry_.rawStickY = 0.0f;
        telemetry_.outStickX = telemetry_.outStickY = 0.0f;
    }

    if (sharedState_.IsOpen()) {
        sharedState_.WriteAppState(snapshot);
    }
}

} // namespace hiploco::app
