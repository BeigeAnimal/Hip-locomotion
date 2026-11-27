#include "LayerInstance.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hiploco::openxr {

namespace {

template <typename Fn>
void LoadProc(PFN_xrGetInstanceProcAddr gipa, XrInstance instance, const char* name, Fn& outFn) {
    PFN_xrVoidFunction raw = nullptr;
    if (gipa && gipa(instance, name, &raw) == XR_SUCCESS && raw) {
        outFn = reinterpret_cast<Fn>(raw);
    } else {
        outFn = nullptr;
    }
}

bool EndsWith(const std::string& str, const char* suffix) {
    const size_t suffixLen = std::strlen(suffix);
    if (str.size() < suffixLen) {
        return false;
    }
    return str.compare(str.size() - suffixLen, suffixLen, suffix) == 0;
}

bool StartsWith(const std::string& str, const char* prefix) {
    const size_t prefixLen = std::strlen(prefix);
    if (str.size() < prefixLen) {
        return false;
    }
    return str.compare(0, prefixLen, prefix) == 0;
}

} // namespace

LayerRegistry& LayerRegistry::Get() {
    static LayerRegistry registry;
    return registry;
}

void LayerRegistry::AddInstance(const std::shared_ptr<LayerInstanceState>& state) {
    std::lock_guard<std::mutex> lock(mutex_);
    instances_[state->instance] = state;
}

std::shared_ptr<LayerInstanceState> LayerRegistry::FindInstance(XrInstance instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(instance);
    return it != instances_.end() ? it->second : nullptr;
}

std::shared_ptr<LayerInstanceState> LayerRegistry::RemoveInstance(XrInstance instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(instance);
    if (it == instances_.end()) {
        return nullptr;
    }
    auto state = it->second;
    instances_.erase(it);

    for (auto sit = sessionToInstance_.begin(); sit != sessionToInstance_.end();) {
        if (sit->second == instance) sit = sessionToInstance_.erase(sit);
        else ++sit;
    }
    for (auto ait = actionSetToInstance_.begin(); ait != actionSetToInstance_.end();) {
        if (ait->second == instance) ait = actionSetToInstance_.erase(ait);
        else ++ait;
    }
    for (auto acit = actionToInstance_.begin(); acit != actionToInstance_.end();) {
        if (acit->second == instance) acit = actionToInstance_.erase(acit);
        else ++acit;
    }
    return state;
}

void LayerRegistry::BindActionSet(XrActionSet actionSet, XrInstance instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    actionSetToInstance_[actionSet] = instance;
}

void LayerRegistry::UnbindActionSet(XrActionSet actionSet) {
    std::lock_guard<std::mutex> lock(mutex_);
    actionSetToInstance_.erase(actionSet);
}

std::shared_ptr<LayerInstanceState> LayerRegistry::FindByActionSet(XrActionSet actionSet) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = actionSetToInstance_.find(actionSet);
    if (it == actionSetToInstance_.end()) return nullptr;
    auto iit = instances_.find(it->second);
    return iit != instances_.end() ? iit->second : nullptr;
}

void LayerRegistry::BindAction(XrAction action, XrInstance instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    actionToInstance_[action] = instance;
}

void LayerRegistry::UnbindAction(XrAction action) {
    std::lock_guard<std::mutex> lock(mutex_);
    actionToInstance_.erase(action);
}

std::shared_ptr<LayerInstanceState> LayerRegistry::FindByAction(XrAction action) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = actionToInstance_.find(action);
    if (it == actionToInstance_.end()) return nullptr;
    auto iit = instances_.find(it->second);
    return iit != instances_.end() ? iit->second : nullptr;
}

void LayerRegistry::BindSession(XrSession session, XrInstance instance) {
    std::lock_guard<std::mutex> lock(mutex_);
    sessionToInstance_[session] = instance;
}

void LayerRegistry::UnbindSession(XrSession session) {
    std::lock_guard<std::mutex> lock(mutex_);
    sessionToInstance_.erase(session);
}

std::shared_ptr<LayerInstanceState> LayerRegistry::FindBySession(XrSession session) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = sessionToInstance_.find(session);
    if (it == sessionToInstance_.end()) return nullptr;
    auto iit = instances_.find(it->second);
    return iit != instances_.end() ? iit->second : nullptr;
}

void LayerInstanceState::Initialize(
    XrInstance inst,
    PFN_xrGetInstanceProcAddr nextGipa,
    const char* applicationName,
    bool viveTrackerEnabled
) {
    instance = inst;
    next.xrGetInstanceProcAddr = nextGipa;
    appName = (applicationName && applicationName[0] != '\0') ? applicationName : "OpenXR Application";
    viveTrackerExtEnabled = viveTrackerEnabled;

    LoadProc(nextGipa, inst, "xrDestroyInstance", next.xrDestroyInstance);
    LoadProc(nextGipa, inst, "xrCreateSession", next.xrCreateSession);
    LoadProc(nextGipa, inst, "xrDestroySession", next.xrDestroySession);
    LoadProc(nextGipa, inst, "xrCreateReferenceSpace", next.xrCreateReferenceSpace);
    LoadProc(nextGipa, inst, "xrCreateActionSpace", next.xrCreateActionSpace);
    LoadProc(nextGipa, inst, "xrDestroySpace", next.xrDestroySpace);
    LoadProc(nextGipa, inst, "xrLocateSpace", next.xrLocateSpace);
    LoadProc(nextGipa, inst, "xrStringToPath", next.xrStringToPath);
    LoadProc(nextGipa, inst, "xrPathToString", next.xrPathToString);
    LoadProc(nextGipa, inst, "xrCreateActionSet", next.xrCreateActionSet);
    LoadProc(nextGipa, inst, "xrDestroyActionSet", next.xrDestroyActionSet);
    LoadProc(nextGipa, inst, "xrCreateAction", next.xrCreateAction);
    LoadProc(nextGipa, inst, "xrDestroyAction", next.xrDestroyAction);
    LoadProc(nextGipa, inst, "xrSuggestInteractionProfileBindings", next.xrSuggestInteractionProfileBindings);
    LoadProc(nextGipa, inst, "xrAttachSessionActionSets", next.xrAttachSessionActionSets);
    LoadProc(nextGipa, inst, "xrSyncActions", next.xrSyncActions);
    LoadProc(nextGipa, inst, "xrGetActionStateVector2f", next.xrGetActionStateVector2f);
    LoadProc(nextGipa, inst, "xrGetActionStateFloat", next.xrGetActionStateFloat);
    LoadProc(nextGipa, inst, "xrWaitFrame", next.xrWaitFrame);

    leftHandPath = StringToPath("/user/hand/left");
    rightHandPath = StringToPath("/user/hand/right");
    viveTrackerProfilePath = StringToPath("/interaction_profiles/htc/vive_tracker_htcx");

    sharedState.OpenOrCreate();
    LoadConfig(config);
    lastConfigCheckMs = GetTickCount64();

    if (config.hasSavedCalibration) {
        standaloneCalibration.localForward = config.calibratedLocalForward;
        standaloneCalibration.localRight = config.calibratedLocalRight;
        standaloneCalibration.valid = true;
    }

    // Prepare internal fallback action set for standalone XR_HTCX_vive_tracker_interaction mode
    if (viveTrackerExtEnabled && config.openxrStandaloneFallback &&
        next.xrCreateActionSet && next.xrCreateAction) {
        XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::strncpy(setInfo.actionSetName, "hiplocomotion_tracker_set", XR_MAX_ACTION_SET_NAME_SIZE - 1);
        std::strncpy(setInfo.localizedActionSetName, "Hip Locomotion Tracker", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
        setInfo.priority = 0;

        if (next.xrCreateActionSet(instance, &setInfo, &fallbackActionSet) == XR_SUCCESS) {
            XrActionCreateInfo actInfo{XR_TYPE_ACTION_CREATE_INFO};
            std::strncpy(actInfo.actionName, "hip_tracker_pose", XR_MAX_ACTION_NAME_SIZE - 1);
            std::strncpy(actInfo.localizedActionName, "Hip Tracker Pose", XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
            actInfo.actionType = XR_ACTION_TYPE_POSE_INPUT;
            actInfo.countSubactionPaths = 0;
            actInfo.subactionPaths = nullptr;

            if (next.xrCreateAction(fallbackActionSet, &actInfo, &fallbackPoseAction) == XR_SUCCESS) {
                const std::string roleBase = config.openxrFallbackRolePath.empty()
                    ? "/user/vive_tracker_htcx/role/waist"
                    : config.openxrFallbackRolePath;
                fallbackRolePosePath = StringToPath((roleBase + "/input/grip/pose").c_str());
            } else {
                if (next.xrDestroyActionSet) {
                    next.xrDestroyActionSet(fallbackActionSet);
                }
                fallbackActionSet = XR_NULL_HANDLE;
            }
        }
    }

    PublishStatus(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, true);
}

void LayerInstanceState::Shutdown() {
    if (sharedState.IsOpen()) {
        OpenXrLayerStatus status{};
        status.active = 0;
        status.heartbeatMs = 0;
        sharedState.WriteOpenXrLayerStatus(status);
        sharedState.Close();
    }

    if (fallbackPoseAction != XR_NULL_HANDLE && next.xrDestroyAction) {
        next.xrDestroyAction(fallbackPoseAction);
        fallbackPoseAction = XR_NULL_HANDLE;
    }
    if (fallbackActionSet != XR_NULL_HANDLE && next.xrDestroyActionSet) {
        next.xrDestroyActionSet(fallbackActionSet);
        fallbackActionSet = XR_NULL_HANDLE;
    }
}

std::string LayerInstanceState::PathToString(XrPath path) const {
    if (path == XR_NULL_PATH || !next.xrPathToString) {
        return {};
    }
    uint32_t count = 0;
    if (next.xrPathToString(instance, path, 0, &count, nullptr) != XR_SUCCESS || count == 0) {
        return {};
    }
    std::string out(count, '\0');
    if (next.xrPathToString(instance, path, count, &count, out.data()) != XR_SUCCESS) {
        return {};
    }
    if (!out.empty() && out.back() == '\0') {
        out.pop_back();
    }
    return out;
}

XrPath LayerInstanceState::StringToPath(const char* pathStr) const {
    if (!pathStr || !next.xrStringToPath) {
        return XR_NULL_PATH;
    }
    XrPath out = XR_NULL_PATH;
    if (next.xrStringToPath(instance, pathStr, &out) != XR_SUCCESS) {
        return XR_NULL_PATH;
    }
    return out;
}

void LayerInstanceState::RegisterAction(XrAction action, XrActionType type) {
    std::lock_guard<std::mutex> lock(mutex);
    auto& entry = actions[action];
    entry.actionType = type;
}

void LayerInstanceState::UnregisterAction(XrAction action) {
    std::lock_guard<std::mutex> lock(mutex);
    actions.erase(action);
}

void LayerInstanceState::AnalyzeSuggestedBindings(const XrInteractionProfileSuggestedBinding* suggestedBindings) {
    if (!suggestedBindings || !suggestedBindings->suggestedBindings) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex);

    // Track split Float X/Y actions within this interaction profile call so they pair cleanly
    struct PairSlot {
        XrAction xAction = XR_NULL_HANDLE;
        XrAction yAction = XR_NULL_HANDLE;
    };
    PairSlot leftThumb{}, rightThumb{}, leftPad{}, rightPad{};

    for (uint32_t i = 0; i < suggestedBindings->countSuggestedBindings; ++i) {
        const auto& b = suggestedBindings->suggestedBindings[i];
        const std::string pathStr = PathToString(b.binding);
        if (pathStr.empty()) {
            continue;
        }

        const bool isLeft = StartsWith(pathStr, "/user/hand/left/");
        const bool isRight = StartsWith(pathStr, "/user/hand/right/");
        if (!isLeft && !isRight) {
            continue;
        }

        auto& info = actions[b.action];

        // Full 2D stick or trackpad binding
        if (EndsWith(pathStr, "/input/thumbstick") || EndsWith(pathStr, "/input/trackpad")) {
            const bool isTrackpad = EndsWith(pathStr, "/input/trackpad");
            if (info.actionType == XR_ACTION_TYPE_VECTOR2F_INPUT || info.actionType == XR_ACTION_TYPE_MAX_ENUM) {
                info.axisRole = AxisRole::Vector2D;
                info.source = isTrackpad ? StickSource::Trackpad : StickSource::Thumbstick;
                if (isLeft) info.boundLeft = true;
                if (isRight) info.boundRight = true;
            }
            continue;
        }

        // Split Float X/Y stick or trackpad binding
        const bool isThumbX = EndsWith(pathStr, "/input/thumbstick/x");
        const bool isThumbY = EndsWith(pathStr, "/input/thumbstick/y");
        const bool isPadX = EndsWith(pathStr, "/input/trackpad/x");
        const bool isPadY = EndsWith(pathStr, "/input/trackpad/y");

        if (isThumbX || isThumbY || isPadX || isPadY) {
            const bool isX = isThumbX || isPadX;
            const bool isPad = isPadX || isPadY;
            info.axisRole = isX ? AxisRole::FloatX : AxisRole::FloatY;
            info.source = isPad ? StickSource::Trackpad : StickSource::Thumbstick;
            if (isLeft) info.boundLeft = true;
            if (isRight) info.boundRight = true;

            PairSlot& slot = isPad
                ? (isLeft ? leftPad : rightPad)
                : (isLeft ? leftThumb : rightThumb);
            if (isX) slot.xAction = b.action;
            else slot.yAction = b.action;
        }
    }

    auto linkPair = [&](const PairSlot& slot, bool isLeft) {
        if (slot.xAction != XR_NULL_HANDLE && slot.yAction != XR_NULL_HANDLE && slot.xAction != slot.yAction) {
            if (isLeft) {
                actions[slot.xAction].siblingLeft = slot.yAction;
                actions[slot.yAction].siblingLeft = slot.xAction;
            } else {
                actions[slot.xAction].siblingRight = slot.yAction;
                actions[slot.yAction].siblingRight = slot.xAction;
            }
        }
    };
    linkPair(leftThumb, true);
    linkPair(rightThumb, false);
    linkPair(leftPad, true);
    linkPair(rightPad, false);
}

void LayerInstanceState::UpdateStandaloneTracker(SessionState* sessionState) {
    if (!sessionState || !viveTrackerExtEnabled || !sessionState->fallbackActionSetAttached) {
        standaloneHasValidDelta = false;
        return;
    }
    if (!next.xrLocateSpace || sessionState->lastDisplayTime == 0 ||
        sessionState->stageSpace == XR_NULL_HANDLE ||
        sessionState->viewSpace == XR_NULL_HANDLE ||
        sessionState->trackerSpace == XR_NULL_HANDLE) {
        standaloneHasValidDelta = false;
        return;
    }

    XrSpaceLocation viewLoc{XR_TYPE_SPACE_LOCATION};
    XrSpaceLocation trackerLoc{XR_TYPE_SPACE_LOCATION};
    const XrResult rView = next.xrLocateSpace(sessionState->viewSpace, sessionState->stageSpace, sessionState->lastDisplayTime, &viewLoc);
    const XrResult rTrack = next.xrLocateSpace(sessionState->trackerSpace, sessionState->stageSpace, sessionState->lastDisplayTime, &trackerLoc);

    const bool viewValid = (rView == XR_SUCCESS) && ((viewLoc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) != 0);
    const bool trackerValid = (rTrack == XR_SUCCESS) && ((trackerLoc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) != 0);
    if (!viewValid || !trackerValid) {
        standaloneHasValidDelta = false;
        return;
    }

    const Mat3 viewMat = QuatToMat3({
        viewLoc.pose.orientation.w,
        viewLoc.pose.orientation.x,
        viewLoc.pose.orientation.y,
        viewLoc.pose.orientation.z
    });
    const Mat3 trackerMat = QuatToMat3({
        trackerLoc.pose.orientation.w,
        trackerLoc.pose.orientation.x,
        trackerLoc.pose.orientation.y,
        trackerLoc.pose.orientation.z
    });

    if (!standaloneCalibration.valid) {
        standaloneCalibration.Calibrate(viewMat, trackerMat);
    }

    const float refYaw = ExtractDeviceYaw(viewMat);
    const float hipYaw = WrapAngle(standaloneCalibration.ComputeHipYaw(trackerMat) + config.manualYawOffsetDeg * kDegToRad);
    float rawDelta = AngleDelta(hipYaw, refYaw);
    if (config.invertYaw) {
        rawDelta = -rawDelta;
    }

    if (!standaloneHasSmoothedYaw) {
        standaloneSmoothedDeltaYaw = rawDelta;
        standaloneHasSmoothedYaw = true;
    } else {
        standaloneSmoothedDeltaYaw = SmoothAngle(standaloneSmoothedDeltaYaw, rawDelta, config.yawSmoothing);
    }

    standaloneDeltaYawRad = standaloneSmoothedDeltaYaw;
    standaloneHasValidDelta = true;
}

bool LayerInstanceState::TryComputeEffectiveRedirect(
    SessionState* sessionState,
    float& outDeltaYawRad,
    TargetHand& outTargetHand,
    float& outDeadzone,
    bool& outUsingStandalone
) {
    // Prefer live state published by HipLocomotionApp (Dashboard Overlay)
    if (!sharedState.IsOpen()) {
        sharedState.OpenOrCreate();
    }

    AppStateSnapshot app{};
    if (sharedState.ReadAppState(app) && SharedStateChannel::IsFresh(app.heartbeatMs, 2500)) {
        if (app.enabled == 0 || app.openxrLayerEnabled == 0 || app.trackerValid == 0 || app.dashboardOpen != 0) {
            return false;
        }
        outDeltaYawRad = app.deltaYawRad;
        outTargetHand = static_cast<TargetHand>(app.targetHand);
        outDeadzone = app.deadzone;
        outUsingStandalone = false;
        return true;
    }

    // Periodically reload config in standalone fallback mode so edits take effect without restarting game
    const uint64_t now = GetTickCount64();
    if (now - lastConfigCheckMs > 3000) {
        lastConfigCheckMs = now;
        LoadConfig(config);
    }

    if (!config.enabled || !config.openxrLayerEnabled || !config.openxrStandaloneFallback) {
        return false;
    }

    if (standaloneHasValidDelta) {
        outDeltaYawRad = standaloneDeltaYawRad;
        outTargetHand = config.targetHand;
        outDeadzone = config.stickDeadzone;
        outUsingStandalone = true;
        return true;
    }

    (void)sessionState;
    return false;
}

void LayerInstanceState::PublishStatus(
    float rawX,
    float rawY,
    float outX,
    float outY,
    float deltaYaw,
    bool usingStandalone,
    bool force
) {
    if (!sharedState.IsOpen()) {
        return;
    }
    const uint64_t now = GetTickCount64();
    const uint64_t count = redirectCount.load(std::memory_order_relaxed);
    if (!force && count != 1 && (now - lastStatusPublishMs) < 33) {
        return;
    }
    lastStatusPublishMs = now;

    OpenXrLayerStatus status{};
    status.heartbeatMs = now;
    status.redirectCount = count;
    status.active = 1;
    status.usingStandaloneFallback = usingStandalone ? 1u : 0u;
    status.lastRawX = rawX;
    status.lastRawY = rawY;
    status.lastOutX = outX;
    status.lastOutY = outY;
    status.activeDeltaYawRad = deltaYaw;
    std::strncpy(status.activeAppName, appName.c_str(), sizeof(status.activeAppName) - 1);
    sharedState.WriteOpenXrLayerStatus(status);
}

} // namespace hiploco::openxr
