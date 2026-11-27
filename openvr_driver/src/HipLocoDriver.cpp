#include "HipLocoDriver.hpp"

#include "InputHookManager.hpp"

namespace hiploco::driver {

vr::EVRInitError HipLocoDriver::Init(vr::IVRDriverContext* pDriverContext) {
    const vr::EVRInitError err = vr::InitServerDriverContext(pDriverContext);
    if (err != vr::VRInitError_None) {
        return err;
    }

    if (auto* log = vr::VRDriverLog()) {
        log->Log("[HipLocomotion] Initializing Hip Locomotion OpenVR driver v2.1 (zero-unbinding direct input redirection)...\n");
    }

    if (!sharedState_.OpenOrCreate()) {
        if (auto* log = vr::VRDriverLog()) {
            log->Log("[HipLocomotion] Warning: Failed to open shared memory channel during Init; will retry in RunFrame.\n");
        }
    }

    InputHookManager::Instance().InstallHooks(pDriverContext);
    return vr::VRInitError_None;
}

void HipLocoDriver::Cleanup() {
    InputHookManager::Instance().RemoveHooks();

    if (sharedState_.IsOpen()) {
        OpenVrDriverStatus status{};
        status.heartbeatMs = 0;
        status.hooksInstalled = 0;
        sharedState_.WriteOpenVrDriverStatus(status);
        sharedState_.Close();
    }

    VR_CLEANUP_SERVER_DRIVER_CONTEXT();
}

void HipLocoDriver::RunFrame() {
    ++frameCount_;

    if (auto* host = vr::VRServerDriverHost()) {
        vr::VREvent_t ev{};
        while (host->PollNextEvent(&ev, sizeof(ev))) {
        }
    }

    if (!sharedState_.IsOpen()) {
        sharedState_.OpenOrCreate();
    }

    AppStateSnapshot app{};
    const bool appFresh = sharedState_.ReadAppState(app) && SharedStateChannel::IsFresh(app.heartbeatMs, 2500);

    OpenXrLayerStatus xrStatus{};
    const bool openxrActive = sharedState_.ReadOpenXrLayerStatus(xrStatus) &&
                              xrStatus.active != 0 &&
                              SharedStateChannel::IsFresh(xrStatus.heartbeatMs, 2500);

    RedirectRuntimeState nextState{};
    if (appFresh) {
        nextState.mutedByOpenXr = openxrActive && (app.autoMuteOpenvrOnOpenxr != 0);
        nextState.pausedForDashboard = (app.dashboardOpen != 0);
        nextState.targetHand = static_cast<TargetHand>(app.targetHand);
        nextState.deltaYawRad = app.deltaYawRad;
        nextState.deadzone = app.deadzone;
        nextState.leftControllerSerial = app.leftControllerSerial;
        nextState.rightControllerSerial = app.rightControllerSerial;
        nextState.active =
            (app.enabled != 0) &&
            (app.openvrDriverEnabled != 0) &&
            (app.trackerValid != 0) &&
            !nextState.mutedByOpenXr &&
            !nextState.pausedForDashboard;
    }

    HookTelemetry hookTel{};
    InputHookManager::Instance().UpdateRuntimeStateAndRefreshSticks(nextState, hookTel);

    OpenVrDriverStatus status{};
    status.heartbeatMs = GetTickCount64();
    status.frameCount = frameCount_;
    status.redirectCount = hookTel.redirectCount;
    status.hooksInstalled = InputHookManager::Instance().AreHooksInstalled() ? 1u : 0u;
    status.trackedStickCount = hookTel.trackedStickCount;
    status.outputMutedByOpenXr = nextState.mutedByOpenXr ? 1u : 0u;
    status.pausedForDashboard = nextState.pausedForDashboard ? 1u : 0u;
    status.lastRawX = hookTel.lastRawX;
    status.lastRawY = hookTel.lastRawY;
    status.lastAppliedX = hookTel.lastAppliedX;
    status.lastAppliedY = hookTel.lastAppliedY;
    sharedState_.WriteOpenVrDriverStatus(status);
}

} // namespace hiploco::driver
