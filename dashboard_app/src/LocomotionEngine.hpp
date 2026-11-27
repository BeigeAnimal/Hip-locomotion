#pragma once

#include <cstdint>
#include <string>

#include <openvr.h>

#include "TrackerManager.hpp"
#include "hiploco/Config.hpp"
#include "hiploco/Math.hpp"
#include "hiploco/SharedState.hpp"

namespace hiploco::app {

struct TelemetrySnapshot {
    bool vrConnected = false;
    bool trackerFound = false;
    bool trackerPoseValid = false;
    bool calibrated = false;

    // 3-second recalibrate timer & completion banner state
    bool recalibrating = false;
    float recalibrateRemainingSec = 0.0f;
    float recalibrateTotalSec = 3.0f;
    bool calibrationFlashActive = false;
    bool calibrationFailedFlash = false;

    std::string activeTrackerSerial;
    std::string activeTrackerModel;
    TrackerRole activeTrackerRole = TrackerRole::None;
    std::string activeTrackerRawRole;

    float refYawRad = 0.0f;
    float hipYawRad = 0.0f;
    float deltaYawRad = 0.0f;

    float rawStickX = 0.0f;
    float rawStickY = 0.0f;
    float outStickX = 0.0f;
    float outStickY = 0.0f;

    bool openvrDriverAlive = false;
    OpenVrDriverStatus openvrStatus{};

    bool openxrLayerAlive = false;
    OpenXrLayerStatus openxrStatus{};
};

class LocomotionEngine {
public:
    LocomotionEngine();
    ~LocomotionEngine();

    bool InitializeIPC();

    void Update(bool vrConnected, bool dashboardOpen, TrackerManager& trackerManager, AppConfig& config);

    // Starts the timed recalibration countdown (default 3 seconds) so user can stand straight and look forward.
    void StartRecalibrateCountdown(float durationSec);
    void CancelRecalibrateCountdown();
    bool IsRecalibrating() const noexcept { return recalibrating_; }

    // Immediately captures current HMD/Reference heading into selected tracker's local space.
    bool CalibrateNow(const TrackerManager& trackerManager, AppConfig& config);

    // Called when user switches tracker selection so saved calibration can be checked or reset.
    void OnTrackerSelectionChanged(const AppConfig& config);

    const TelemetrySnapshot& GetTelemetry() const noexcept { return telemetry_; }

private:
    bool ResolveReferenceRotation(const TrackerManager& trackerManager, ReferenceMode mode, Mat3& outRot) const;
    static void PulseControllers(const TrackerManager& trackerManager, uint16_t durationMicros);

    SharedStateChannel sharedState_;
    HipCalibration calibration_;
    std::string calibratedForSerial_;

    bool hasSmoothedYaw_ = false;
    float smoothedDeltaYaw_ = 0.0f;

    // Timed recalibration state
    bool recalibrating_ = false;
    uint64_t recalStartMs_ = 0;
    uint64_t recalDurationMs_ = 3000;
    int lastCountdownTickSec_ = -1;
    uint64_t lastCalibrateMs_ = 0;
    bool lastCalibrateSucceeded_ = true;

    TelemetrySnapshot telemetry_{};
};

} // namespace hiploco::app
