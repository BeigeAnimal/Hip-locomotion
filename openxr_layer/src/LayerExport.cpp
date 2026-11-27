#include "LayerInstance.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace hiploco::openxr {

namespace {

bool ShouldRedirectHand(
    const ActionBindingFlags& flags,
    XrPath subactionPath,
    XrPath leftHandPath,
    XrPath rightHandPath,
    TargetHand targetHand,
    bool& outIsLeftHand
) {
    const bool wantLeft = (targetHand == TargetHand::Left);

    if (subactionPath != XR_NULL_PATH) {
        if (subactionPath == leftHandPath) {
            outIsLeftHand = true;
            return wantLeft && flags.boundLeft;
        }
        if (subactionPath == rightHandPath) {
            outIsLeftHand = false;
            return !wantLeft && flags.boundRight;
        }
        return false;
    }

    if (wantLeft && flags.boundLeft) {
        outIsLeftHand = true;
        return true;
    }
    if (!wantLeft && flags.boundRight) {
        outIsLeftHand = false;
        return true;
    }
    return false;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrDestroyInstance(XrInstance instance) {
    auto state = LayerRegistry::Get().RemoveInstance(instance);
    if (!state) {
        return XR_ERROR_HANDLE_INVALID;
    }
    auto nextDestroy = state->next.xrDestroyInstance;
    state->Shutdown();
    return nextDestroy ? nextDestroy(instance) : XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrCreateSession(
    XrInstance instance,
    const XrSessionCreateInfo* createInfo,
    XrSession* session
) {
    auto state = LayerRegistry::Get().FindInstance(instance);
    if (!state || !state->next.xrCreateSession) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const XrResult res = state->next.xrCreateSession(instance, createInfo, session);
    if (XR_SUCCEEDED(res) && session && *session != XR_NULL_HANDLE) {
        auto sess = std::make_shared<SessionState>();
        sess->session = *session;
        sess->instance = instance;

        if (state->viveTrackerExtEnabled && state->next.xrCreateReferenceSpace) {
            XrReferenceSpaceCreateInfo stageInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
            stageInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
            stageInfo.poseInReferenceSpace.orientation.w = 1.0f;
            if (state->next.xrCreateReferenceSpace(*session, &stageInfo, &sess->stageSpace) != XR_SUCCESS) {
                // Fall back to LOCAL space if runtime doesn't support STAGE
                stageInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
                state->next.xrCreateReferenceSpace(*session, &stageInfo, &sess->stageSpace);
            }

            XrReferenceSpaceCreateInfo viewInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
            viewInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
            viewInfo.poseInReferenceSpace.orientation.w = 1.0f;
            state->next.xrCreateReferenceSpace(*session, &viewInfo, &sess->viewSpace);
        }

        if (state->viveTrackerExtEnabled && state->fallbackPoseAction != XR_NULL_HANDLE && state->next.xrCreateActionSpace) {
            XrActionSpaceCreateInfo actSpaceInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
            actSpaceInfo.action = state->fallbackPoseAction;
            actSpaceInfo.subactionPath = XR_NULL_PATH;
            actSpaceInfo.poseInActionSpace.orientation.w = 1.0f;
            state->next.xrCreateActionSpace(*session, &actSpaceInfo, &sess->trackerSpace);
        }

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->sessions[*session] = sess;
        }
        LayerRegistry::Get().BindSession(*session, instance);
    }
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrDestroySession(XrSession session) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrDestroySession) {
        return XR_ERROR_HANDLE_INVALID;
    }

    std::shared_ptr<SessionState> sess;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->sessions.find(session);
        if (it != state->sessions.end()) {
            sess = it->second;
            state->sessions.erase(it);
        }
    }
    if (sess && state->next.xrDestroySpace) {
        if (sess->trackerSpace != XR_NULL_HANDLE) state->next.xrDestroySpace(sess->trackerSpace);
        if (sess->viewSpace != XR_NULL_HANDLE) state->next.xrDestroySpace(sess->viewSpace);
        if (sess->stageSpace != XR_NULL_HANDLE) state->next.xrDestroySpace(sess->stageSpace);
    }
    LayerRegistry::Get().UnbindSession(session);
    return state->next.xrDestroySession(session);
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrCreateActionSet(
    XrInstance instance,
    const XrActionSetCreateInfo* createInfo,
    XrActionSet* actionSet
) {
    auto state = LayerRegistry::Get().FindInstance(instance);
    if (!state || !state->next.xrCreateActionSet) {
        return XR_ERROR_HANDLE_INVALID;
    }
    const XrResult res = state->next.xrCreateActionSet(instance, createInfo, actionSet);
    if (XR_SUCCEEDED(res) && actionSet && *actionSet != XR_NULL_HANDLE) {
        LayerRegistry::Get().BindActionSet(*actionSet, instance);
    }
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrDestroyActionSet(XrActionSet actionSet) {
    auto state = LayerRegistry::Get().FindByActionSet(actionSet);
    if (!state || !state->next.xrDestroyActionSet) {
        return XR_ERROR_HANDLE_INVALID;
    }
    LayerRegistry::Get().UnbindActionSet(actionSet);
    return state->next.xrDestroyActionSet(actionSet);
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrCreateAction(
    XrActionSet actionSet,
    const XrActionCreateInfo* createInfo,
    XrAction* action
) {
    auto state = LayerRegistry::Get().FindByActionSet(actionSet);
    if (!state || !state->next.xrCreateAction) {
        return XR_ERROR_HANDLE_INVALID;
    }
    const XrResult res = state->next.xrCreateAction(actionSet, createInfo, action);
    if (XR_SUCCEEDED(res) && action && *action != XR_NULL_HANDLE && createInfo) {
        state->RegisterAction(*action, createInfo->actionType);
        LayerRegistry::Get().BindAction(*action, state->instance);
    }
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrDestroyAction(XrAction action) {
    auto state = LayerRegistry::Get().FindByAction(action);
    if (!state || !state->next.xrDestroyAction) {
        return XR_ERROR_HANDLE_INVALID;
    }
    state->UnregisterAction(action);
    LayerRegistry::Get().UnbindAction(action);
    return state->next.xrDestroyAction(action);
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrSuggestInteractionProfileBindings(
    XrInstance instance,
    const XrInteractionProfileSuggestedBinding* suggestedBindings
) {
    auto state = LayerRegistry::Get().FindInstance(instance);
    if (!state || !state->next.xrSuggestInteractionProfileBindings) {
        return XR_ERROR_HANDLE_INVALID;
    }

    state->AnalyzeSuggestedBindings(suggestedBindings);

    // If the app itself suggests bindings for Vive Tracker, merge our fallback tracker pose action
    // so we never clobber the app's own Vive Tracker bindings!
    if (suggestedBindings &&
        state->viveTrackerExtEnabled &&
        state->fallbackPoseAction != XR_NULL_HANDLE &&
        state->fallbackRolePosePath != XR_NULL_PATH &&
        suggestedBindings->interactionProfile == state->viveTrackerProfilePath) {
        state->appSuggestedViveTrackerProfile = true;

        std::vector<XrActionSuggestedBinding> merged;
        merged.reserve(suggestedBindings->countSuggestedBindings + 1);
        for (uint32_t i = 0; i < suggestedBindings->countSuggestedBindings; ++i) {
            merged.push_back(suggestedBindings->suggestedBindings[i]);
        }
        merged.push_back({state->fallbackPoseAction, state->fallbackRolePosePath});

        XrInteractionProfileSuggestedBinding mod = *suggestedBindings;
        mod.countSuggestedBindings = static_cast<uint32_t>(merged.size());
        mod.suggestedBindings = merged.data();
        return state->next.xrSuggestInteractionProfileBindings(instance, &mod);
    }

    return state->next.xrSuggestInteractionProfileBindings(instance, suggestedBindings);
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrAttachSessionActionSets(
    XrSession session,
    const XrSessionActionSetsAttachInfo* attachInfo
) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrAttachSessionActionSets) {
        return XR_ERROR_HANDLE_INVALID;
    }

    if (attachInfo && state->viveTrackerExtEnabled &&
        state->fallbackActionSet != XR_NULL_HANDLE &&
        state->fallbackPoseAction != XR_NULL_HANDLE &&
        state->fallbackRolePosePath != XR_NULL_PATH) {

        if (!state->appSuggestedViveTrackerProfile && state->next.xrSuggestInteractionProfileBindings) {
            XrActionSuggestedBinding binding{state->fallbackPoseAction, state->fallbackRolePosePath};
            XrInteractionProfileSuggestedBinding suggest{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            suggest.interactionProfile = state->viveTrackerProfilePath;
            suggest.countSuggestedBindings = 1;
            suggest.suggestedBindings = &binding;
            state->next.xrSuggestInteractionProfileBindings(state->instance, &suggest);
        }

        std::vector<XrActionSet> sets;
        sets.reserve(attachInfo->countActionSets + 1);
        for (uint32_t i = 0; i < attachInfo->countActionSets; ++i) {
            sets.push_back(attachInfo->actionSets[i]);
        }
        sets.push_back(state->fallbackActionSet);

        XrSessionActionSetsAttachInfo mod = *attachInfo;
        mod.countActionSets = static_cast<uint32_t>(sets.size());
        mod.actionSets = sets.data();

        const XrResult res = state->next.xrAttachSessionActionSets(session, &mod);
        if (XR_SUCCEEDED(res)) {
            std::lock_guard<std::mutex> lock(state->mutex);
            auto it = state->sessions.find(session);
            if (it != state->sessions.end()) {
                it->second->fallbackActionSetAttached = true;
            }
            return res;
        }
        // If attaching with our fallback set failed for any runtime reason, retry cleanly with original app sets
    }

    return state->next.xrAttachSessionActionSets(session, attachInfo);
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrWaitFrame(
    XrSession session,
    const XrFrameWaitInfo* frameWaitInfo,
    XrFrameState* frameState
) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrWaitFrame) {
        return XR_ERROR_HANDLE_INVALID;
    }
    const XrResult res = state->next.xrWaitFrame(session, frameWaitInfo, frameState);
    if (XR_SUCCEEDED(res) && frameState && frameState->predictedDisplayTime != 0) {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->sessions.find(session);
        if (it != state->sessions.end()) {
            it->second->lastDisplayTime = frameState->predictedDisplayTime;
        }
    }
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrSyncActions(
    XrSession session,
    const XrActionsSyncInfo* syncInfo
) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrSyncActions) {
        return XR_ERROR_HANDLE_INVALID;
    }

    std::shared_ptr<SessionState> sess;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->sessions.find(session);
        if (it != state->sessions.end()) {
            sess = it->second;
        }
    }

    XrResult res = XR_SUCCESS;
    if (syncInfo && sess && sess->fallbackActionSetAttached && state->fallbackActionSet != XR_NULL_HANDLE) {
        std::vector<XrActiveActionSet> activeSets;
        activeSets.reserve(syncInfo->countActiveActionSets + 1);
        for (uint32_t i = 0; i < syncInfo->countActiveActionSets; ++i) {
            activeSets.push_back(syncInfo->activeActionSets[i]);
        }
        activeSets.push_back({state->fallbackActionSet, XR_NULL_PATH});

        XrActionsSyncInfo mod = *syncInfo;
        mod.countActiveActionSets = static_cast<uint32_t>(activeSets.size());
        mod.activeActionSets = activeSets.data();
        res = state->next.xrSyncActions(session, &mod);
    } else {
        res = state->next.xrSyncActions(session, syncInfo);
    }

    if (XR_SUCCEEDED(res) && sess) {
        state->UpdateStandaloneTracker(sess.get());
        // Heartbeat so Dashboard knows an OpenXR app is running even when thumbstick is idle
        state->PublishStatus(0.0f, 0.0f, 0.0f, 0.0f, state->standaloneDeltaYawRad, state->standaloneHasValidDelta, false);
    }
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrGetActionStateVector2f(
    XrSession session,
    const XrActionStateGetInfo* getInfo,
    XrActionStateVector2f* stateOut
) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrGetActionStateVector2f) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const XrResult res = state->next.xrGetActionStateVector2f(session, getInfo, stateOut);
    if (!XR_SUCCEEDED(res) || !getInfo || !stateOut || !stateOut->isActive) {
        return res;
    }

    ActionBindingFlags flags{};
    std::shared_ptr<SessionState> sess;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->actions.find(getInfo->action);
        if (it == state->actions.end() || it->second.axisRole != AxisRole::Vector2D) {
            return res;
        }
        flags = it->second;
        auto sit = state->sessions.find(session);
        if (sit != state->sessions.end()) {
            sess = sit->second;
        }
    }

    float deltaYaw = 0.0f;
    TargetHand targetHand = TargetHand::Left;
    float deadzone = 0.05f;
    bool usingStandalone = false;
    if (!state->TryComputeEffectiveRedirect(sess.get(), deltaYaw, targetHand, deadzone, usingStandalone)) {
        return res;
    }

    bool isLeft = true;
    if (!ShouldRedirectHand(flags, getInfo->subactionPath, state->leftHandPath, state->rightHandPath, targetHand, isLeft)) {
        return res;
    }

    const float rawX = stateOut->currentState.x;
    const float rawY = stateOut->currentState.y;
    const Vec2 dz = ApplyRadialDeadzone(rawX, rawY, deadzone);
    const Vec2 rotated = RotateStickVector(dz.x, dz.y, deltaYaw);

    stateOut->currentState.x = rotated.x;
    stateOut->currentState.y = rotated.y;

    state->redirectCount.fetch_add(1, std::memory_order_relaxed);
    state->PublishStatus(rawX, rawY, rotated.x, rotated.y, deltaYaw, usingStandalone, false);
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrGetActionStateFloat(
    XrSession session,
    const XrActionStateGetInfo* getInfo,
    XrActionStateFloat* stateOut
) {
    auto state = LayerRegistry::Get().FindBySession(session);
    if (!state || !state->next.xrGetActionStateFloat) {
        return XR_ERROR_HANDLE_INVALID;
    }

    const XrResult res = state->next.xrGetActionStateFloat(session, getInfo, stateOut);
    if (!XR_SUCCEEDED(res) || !getInfo || !stateOut || !stateOut->isActive) {
        return res;
    }

    ActionBindingFlags flags{};
    std::shared_ptr<SessionState> sess;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->actions.find(getInfo->action);
        if (it == state->actions.end() ||
            (it->second.axisRole != AxisRole::FloatX && it->second.axisRole != AxisRole::FloatY)) {
            return res;
        }
        flags = it->second;
        auto sit = state->sessions.find(session);
        if (sit != state->sessions.end()) {
            sess = sit->second;
        }
    }

    float deltaYaw = 0.0f;
    TargetHand targetHand = TargetHand::Left;
    float deadzone = 0.05f;
    bool usingStandalone = false;
    if (!state->TryComputeEffectiveRedirect(sess.get(), deltaYaw, targetHand, deadzone, usingStandalone)) {
        return res;
    }

    bool isLeft = true;
    if (!ShouldRedirectHand(flags, getInfo->subactionPath, state->leftHandPath, state->rightHandPath, targetHand, isLeft)) {
        return res;
    }

    const XrAction sibling = isLeft ? flags.siblingLeft : flags.siblingRight;
    float siblingValue = 0.0f;
    if (sibling != XR_NULL_HANDLE) {
        XrActionStateGetInfo sibInfo = *getInfo;
        sibInfo.action = sibling;
        XrActionStateFloat sibState{XR_TYPE_ACTION_STATE_FLOAT};
        if (state->next.xrGetActionStateFloat(session, &sibInfo, &sibState) == XR_SUCCESS && sibState.isActive) {
            siblingValue = sibState.currentState;
        }
    }

    const float rawX = (flags.axisRole == AxisRole::FloatX) ? stateOut->currentState : siblingValue;
    const float rawY = (flags.axisRole == AxisRole::FloatY) ? stateOut->currentState : siblingValue;

    const Vec2 dz = ApplyRadialDeadzone(rawX, rawY, deadzone);
    const Vec2 rotated = RotateStickVector(dz.x, dz.y, deltaYaw);

    stateOut->currentState = (flags.axisRole == AxisRole::FloatX) ? rotated.x : rotated.y;

    state->redirectCount.fetch_add(1, std::memory_order_relaxed);
    state->PublishStatus(rawX, rawY, rotated.x, rotated.y, deltaYaw, usingStandalone, false);
    return res;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrGetInstanceProcAddr(
    XrInstance instance,
    const char* name,
    PFN_xrVoidFunction* function
) {
    if (!name || !function) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    *function = nullptr;

    if (std::strcmp(name, "xrGetInstanceProcAddr") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrGetInstanceProcAddr);
        return XR_SUCCESS;
    }

    auto state = LayerRegistry::Get().FindInstance(instance);
    if (!state || !state->next.xrGetInstanceProcAddr) {
        return XR_ERROR_HANDLE_INVALID;
    }

    if (std::strcmp(name, "xrDestroyInstance") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrDestroyInstance);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrCreateSession") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrCreateSession);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrDestroySession") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrDestroySession);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrCreateActionSet") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrCreateActionSet);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrDestroyActionSet") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrDestroyActionSet);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrCreateAction") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrCreateAction);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrDestroyAction") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrDestroyAction);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrSuggestInteractionProfileBindings") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrSuggestInteractionProfileBindings);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrAttachSessionActionSets") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrAttachSessionActionSets);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrWaitFrame") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrWaitFrame);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrSyncActions") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrSyncActions);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrGetActionStateVector2f") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrGetActionStateVector2f);
        return XR_SUCCESS;
    }
    if (std::strcmp(name, "xrGetActionStateFloat") == 0) {
        *function = reinterpret_cast<PFN_xrVoidFunction>(Layer_xrGetActionStateFloat);
        return XR_SUCCESS;
    }

    return state->next.xrGetInstanceProcAddr(instance, name, function);
}

bool RuntimeSupportsExtension(PFN_xrGetInstanceProcAddr nextGipa, const char* extName) {
    PFN_xrEnumerateInstanceExtensionProperties enumExts = nullptr;
    PFN_xrVoidFunction raw = nullptr;
    if (!nextGipa || nextGipa(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", &raw) != XR_SUCCESS || !raw) {
        return false;
    }
    enumExts = reinterpret_cast<PFN_xrEnumerateInstanceExtensionProperties>(raw);

    uint32_t count = 0;
    if (enumExts(nullptr, 0, &count, nullptr) != XR_SUCCESS || count == 0) {
        return false;
    }
    std::vector<XrExtensionProperties> props(count, {XR_TYPE_EXTENSION_PROPERTIES});
    if (enumExts(nullptr, count, &count, props.data()) != XR_SUCCESS) {
        return false;
    }
    for (const auto& p : props) {
        if (std::strcmp(p.extensionName, extName) == 0) {
            return true;
        }
    }
    return false;
}

XRAPI_ATTR XrResult XRAPI_CALL Layer_xrCreateApiLayerInstance(
    const XrInstanceCreateInfo* info,
    const XrApiLayerCreateInfo* layerInfo,
    XrInstance* instance
) {
    if (!info || !layerInfo || !instance ||
        layerInfo->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_CREATE_INFO ||
        layerInfo->structVersion != XR_API_LAYER_CREATE_INFO_STRUCT_VERSION ||
        layerInfo->structSize != sizeof(XrApiLayerCreateInfo) ||
        !layerInfo->nextInfo ||
        layerInfo->nextInfo->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_NEXT_INFO ||
        layerInfo->nextInfo->structVersion != XR_API_LAYER_NEXT_INFO_STRUCT_VERSION ||
        layerInfo->nextInfo->structSize != sizeof(XrApiLayerNextInfo) ||
        !layerInfo->nextInfo->nextGetInstanceProcAddr ||
        !layerInfo->nextInfo->nextCreateApiLayerInstance) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    PFN_xrGetInstanceProcAddr nextGipa = layerInfo->nextInfo->nextGetInstanceProcAddr;
    PFN_xrCreateApiLayerInstance nextCreate = layerInfo->nextInfo->nextCreateApiLayerInstance;

    XrApiLayerCreateInfo nextLayerInfo = *layerInfo;
    nextLayerInfo.nextInfo = layerInfo->nextInfo->next;

    // Check if XR_HTCX_vive_tracker_interaction is already enabled or can be enabled for standalone fallback
    bool appEnabledViveTracker = false;
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
        if (info->enabledExtensionNames && info->enabledExtensionNames[i] &&
            std::strcmp(info->enabledExtensionNames[i], XR_HTCX_VIVE_TRACKER_INTERACTION_EXTENSION_NAME) == 0) {
            appEnabledViveTracker = true;
            break;
        }
    }

    bool viveTrackerEnabled = appEnabledViveTracker;
    XrResult res = XR_ERROR_INITIALIZATION_FAILED;

    AppConfig cfg{};
    LoadConfig(cfg);

    if (!appEnabledViveTracker && cfg.openxrStandaloneFallback &&
        RuntimeSupportsExtension(nextGipa, XR_HTCX_VIVE_TRACKER_INTERACTION_EXTENSION_NAME)) {
        std::vector<const char*> exts;
        exts.reserve(info->enabledExtensionCount + 1);
        for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
            exts.push_back(info->enabledExtensionNames[i]);
        }
        exts.push_back(XR_HTCX_VIVE_TRACKER_INTERACTION_EXTENSION_NAME);

        XrInstanceCreateInfo modInfo = *info;
        modInfo.enabledExtensionCount = static_cast<uint32_t>(exts.size());
        modInfo.enabledExtensionNames = exts.data();

        res = nextCreate(&modInfo, &nextLayerInfo, instance);
        if (XR_SUCCEEDED(res)) {
            viveTrackerEnabled = true;
        } else {
            // Fall back cleanly without the optional extension
            res = nextCreate(info, &nextLayerInfo, instance);
        }
    } else {
        res = nextCreate(info, &nextLayerInfo, instance);
    }

    if (XR_SUCCEEDED(res) && *instance != XR_NULL_HANDLE) {
        auto state = std::make_shared<LayerInstanceState>();
        state->Initialize(*instance, nextGipa, info->applicationInfo.applicationName, viveTrackerEnabled);
        LayerRegistry::Get().AddInstance(state);
    }

    return res;
}

} // namespace

} // namespace hiploco::openxr

extern "C" {

XRAPI_ATTR XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(
    const XrNegotiateLoaderInfo* loaderInfo,
    const char* layerName,
    XrNegotiateApiLayerRequest* apiLayerRequest
) {
    if (!loaderInfo || !apiLayerRequest) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (loaderInfo->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        loaderInfo->structVersion != XR_LOADER_INFO_STRUCT_VERSION ||
        loaderInfo->structSize != sizeof(XrNegotiateLoaderInfo)) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (apiLayerRequest->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST ||
        apiLayerRequest->structVersion != XR_API_LAYER_INFO_STRUCT_VERSION ||
        apiLayerRequest->structSize != sizeof(XrNegotiateApiLayerRequest)) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (layerName && std::strcmp(layerName, hiploco::openxr::kLayerName) != 0) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }
    if (loaderInfo->minInterfaceVersion > XR_CURRENT_LOADER_API_LAYER_VERSION ||
        loaderInfo->maxInterfaceVersion < XR_CURRENT_LOADER_API_LAYER_VERSION) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    // Negotiate OpenXR 1.0/1.1 API version compatible with the host loader
    XrVersion negotiatedApi = XR_API_VERSION_1_0;
    if (negotiatedApi < loaderInfo->minApiVersion) {
        negotiatedApi = loaderInfo->minApiVersion;
    }
    if (negotiatedApi > loaderInfo->maxApiVersion) {
        negotiatedApi = loaderInfo->maxApiVersion;
    }
    if (negotiatedApi > XR_CURRENT_API_VERSION) {
        negotiatedApi = XR_CURRENT_API_VERSION;
    }
    if (negotiatedApi < loaderInfo->minApiVersion || negotiatedApi > loaderInfo->maxApiVersion) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    apiLayerRequest->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    apiLayerRequest->layerApiVersion = negotiatedApi;
    apiLayerRequest->getInstanceProcAddr = hiploco::openxr::Layer_xrGetInstanceProcAddr;
    apiLayerRequest->createApiLayerInstance = hiploco::openxr::Layer_xrCreateApiLayerInstance;
    return XR_SUCCESS;
}

} // extern "C"
