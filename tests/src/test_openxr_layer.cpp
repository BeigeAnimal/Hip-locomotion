#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#define REQUIRE(cond) do { if (!(cond)) { std::cerr << "FAILED at " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; std::exit(1); } } while (0)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include "hiploco/Math.hpp"
#include "hiploco/SharedState.hpp"

namespace {

bool Approx(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

struct MockRuntime {
    uint64_t nextHandle = 100;
    std::unordered_map<std::string, XrPath> pathToId;
    std::unordered_map<XrPath, std::string> idToPath;

    XrAction leftStickVec = XR_NULL_HANDLE;
    XrAction rightStickVec = XR_NULL_HANDLE;
    XrAction leftStickX = XR_NULL_HANDLE;
    XrAction leftStickY = XR_NULL_HANDLE;

    XrVector2f rawLeftVec{0.0f, 1.0f};
    XrVector2f rawRightVec{0.5f, -0.5f};

    // Track spaces for standalone Vive Tracker fallback verification
    XrSpace stageSpace = XR_NULL_HANDLE;
    XrSpace viewSpace = XR_NULL_HANDLE;
    XrSpace trackerSpace = XR_NULL_HANDLE;
    XrPosef viewPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.7f, 0.0f}};
    XrPosef trackerPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}};

    bool viveTrackerExtRequested = false;
    uint32_t attachedActionSetCount = 0;
    uint32_t syncedActionSetCount = 0;
};

MockRuntime g_rt;

XrPath InternPath(const char* s) {
    auto it = g_rt.pathToId.find(s);
    if (it != g_rt.pathToId.end()) return it->second;
    XrPath p = static_cast<XrPath>(++g_rt.nextHandle);
    g_rt.pathToId[s] = p;
    g_rt.idToPath[p] = s;
    return p;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrEnumerateInstanceExtensionProperties(
    const char*, uint32_t cap, uint32_t* outCount, XrExtensionProperties* props
) {
    *outCount = 1;
    if (cap >= 1 && props) {
        props[0].type = XR_TYPE_EXTENSION_PROPERTIES;
        std::strcpy(props[0].extensionName, XR_HTCX_VIVE_TRACKER_INTERACTION_EXTENSION_NAME);
        props[0].extensionVersion = 3;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateInstance(
    const XrInstanceCreateInfo* info, const XrApiLayerCreateInfo*, XrInstance* instance
) {
    g_rt.viveTrackerExtRequested = false;
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
        if (std::strcmp(info->enabledExtensionNames[i], XR_HTCX_VIVE_TRACKER_INTERACTION_EXTENSION_NAME) == 0) {
            g_rt.viveTrackerExtRequested = true;
        }
    }
    *instance = reinterpret_cast<XrInstance>(++g_rt.nextHandle);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrDestroyInstance(XrInstance) { return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateSession(XrInstance, const XrSessionCreateInfo*, XrSession* session) {
    *session = reinterpret_cast<XrSession>(++g_rt.nextHandle);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrDestroySession(XrSession) { return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrStringToPath(XrInstance, const char* pathString, XrPath* path) {
    *path = InternPath(pathString);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrPathToString(XrInstance, XrPath path, uint32_t cap, uint32_t* outCount, char* buf) {
    auto it = g_rt.idToPath.find(path);
    if (it == g_rt.idToPath.end()) return XR_ERROR_PATH_INVALID;
    const uint32_t needed = static_cast<uint32_t>(it->second.size() + 1);
    *outCount = needed;
    if (cap > 0 && buf) {
        std::memcpy(buf, it->second.c_str(), std::min(cap, needed));
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateActionSet(XrInstance, const XrActionSetCreateInfo*, XrActionSet* set) {
    *set = reinterpret_cast<XrActionSet>(++g_rt.nextHandle);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrDestroyActionSet(XrActionSet) { return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateAction(XrActionSet, const XrActionCreateInfo*, XrAction* action) {
    *action = reinterpret_cast<XrAction>(++g_rt.nextHandle);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrDestroyAction(XrAction) { return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrSuggestInteractionProfileBindings(XrInstance, const XrInteractionProfileSuggestedBinding*) {
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrAttachSessionActionSets(XrSession, const XrSessionActionSetsAttachInfo* info) {
    g_rt.attachedActionSetCount = info->countActionSets;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo* info, XrSpace* space) {
    *space = reinterpret_cast<XrSpace>(++g_rt.nextHandle);
    if (info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_STAGE || info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL) {
        g_rt.stageSpace = *space;
    } else if (info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_VIEW) {
        g_rt.viewSpace = *space;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrCreateActionSpace(XrSession, const XrActionSpaceCreateInfo*, XrSpace* space) {
    *space = reinterpret_cast<XrSpace>(++g_rt.nextHandle);
    g_rt.trackerSpace = *space;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrDestroySpace(XrSpace) { return XR_SUCCESS; }

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrLocateSpace(XrSpace space, XrSpace, XrTime, XrSpaceLocation* loc) {
    loc->locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if (space == g_rt.viewSpace) loc->pose = g_rt.viewPose;
    else if (space == g_rt.trackerSpace) loc->pose = g_rt.trackerPose;
    else loc->pose = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrWaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* fs) {
    fs->predictedDisplayTime = 123456789;
    fs->predictedDisplayPeriod = 11111111;
    fs->shouldRender = XR_TRUE;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrSyncActions(XrSession, const XrActionsSyncInfo* info) {
    g_rt.syncedActionSetCount = info->countActiveActionSets;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrGetActionStateVector2f(XrSession, const XrActionStateGetInfo* info, XrActionStateVector2f* st) {
    st->isActive = XR_TRUE;
    if (info->action == g_rt.leftStickVec) st->currentState = g_rt.rawLeftVec;
    else if (info->action == g_rt.rightStickVec) st->currentState = g_rt.rawRightVec;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrGetActionStateFloat(XrSession, const XrActionStateGetInfo* info, XrActionStateFloat* st) {
    st->isActive = XR_TRUE;
    if (info->action == g_rt.leftStickX) st->currentState = g_rt.rawLeftVec.x;
    else if (info->action == g_rt.leftStickY) st->currentState = g_rt.rawLeftVec.y;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL Mock_xrGetInstanceProcAddr(XrInstance, const char* name, PFN_xrVoidFunction* fn) {
    *fn = nullptr;
    if (std::strcmp(name, "xrEnumerateInstanceExtensionProperties") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrEnumerateInstanceExtensionProperties);
    else if (std::strcmp(name, "xrDestroyInstance") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrDestroyInstance);
    else if (std::strcmp(name, "xrCreateSession") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrCreateSession);
    else if (std::strcmp(name, "xrDestroySession") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrDestroySession);
    else if (std::strcmp(name, "xrStringToPath") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrStringToPath);
    else if (std::strcmp(name, "xrPathToString") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrPathToString);
    else if (std::strcmp(name, "xrCreateActionSet") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrCreateActionSet);
    else if (std::strcmp(name, "xrDestroyActionSet") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrDestroyActionSet);
    else if (std::strcmp(name, "xrCreateAction") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrCreateAction);
    else if (std::strcmp(name, "xrDestroyAction") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrDestroyAction);
    else if (std::strcmp(name, "xrSuggestInteractionProfileBindings") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrSuggestInteractionProfileBindings);
    else if (std::strcmp(name, "xrAttachSessionActionSets") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrAttachSessionActionSets);
    else if (std::strcmp(name, "xrCreateReferenceSpace") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrCreateReferenceSpace);
    else if (std::strcmp(name, "xrCreateActionSpace") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrCreateActionSpace);
    else if (std::strcmp(name, "xrDestroySpace") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrDestroySpace);
    else if (std::strcmp(name, "xrLocateSpace") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrLocateSpace);
    else if (std::strcmp(name, "xrWaitFrame") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrWaitFrame);
    else if (std::strcmp(name, "xrSyncActions") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrSyncActions);
    else if (std::strcmp(name, "xrGetActionStateVector2f") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrGetActionStateVector2f);
    else if (std::strcmp(name, "xrGetActionStateFloat") == 0) *fn = reinterpret_cast<PFN_xrVoidFunction>(Mock_xrGetActionStateFloat);
    return *fn ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}

template <typename Fn>
Fn GetLayerProc(PFN_xrGetInstanceProcAddr gipa, XrInstance inst, const char* name) {
    PFN_xrVoidFunction fn = nullptr;
    REQUIRE(gipa(inst, name, &fn) == XR_SUCCESS && fn != nullptr);
    return reinterpret_cast<Fn>(fn);
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: test_openxr_layer <path-to-layer-dll>\n";
        return 1;
    }

    HMODULE dll = LoadLibraryA(argv[1]);
    REQUIRE(dll != nullptr);

    auto negotiate = reinterpret_cast<PFN_xrNegotiateLoaderApiLayerInterface>(
        GetProcAddress(dll, "xrNegotiateLoaderApiLayerInterface")
    );
    REQUIRE(negotiate != nullptr);

    // Test OpenXR 1.0 and 1.1 loader negotiation
    XrNegotiateLoaderInfo loaderInfo{};
    loaderInfo.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
    loaderInfo.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
    loaderInfo.structSize = sizeof(loaderInfo);
    loaderInfo.minInterfaceVersion = 1;
    loaderInfo.maxInterfaceVersion = 1;
    loaderInfo.minApiVersion = XR_API_VERSION_1_0;
    loaderInfo.maxApiVersion = XR_API_VERSION_1_1;

    XrNegotiateApiLayerRequest layerReq{};
    layerReq.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST;
    layerReq.structVersion = XR_API_LAYER_INFO_STRUCT_VERSION;
    layerReq.structSize = sizeof(layerReq);

    REQUIRE(negotiate(&loaderInfo, "XR_APILAYER_HIPLOCOMOTION_redirect", &layerReq) == XR_SUCCESS);
    REQUIRE(layerReq.createApiLayerInstance != nullptr);
    REQUIRE(layerReq.getInstanceProcAddr != nullptr);

    // Create OpenXR Instance chained to our mock runtime
    XrApiLayerNextInfo nextInfo{};
    nextInfo.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_NEXT_INFO;
    nextInfo.structVersion = XR_API_LAYER_NEXT_INFO_STRUCT_VERSION;
    nextInfo.structSize = sizeof(nextInfo);
    std::strcpy(nextInfo.layerName, "XR_APILAYER_HIPLOCOMOTION_redirect");
    nextInfo.nextGetInstanceProcAddr = Mock_xrGetInstanceProcAddr;
    nextInfo.nextCreateApiLayerInstance = Mock_xrCreateInstance;
    nextInfo.next = nullptr;

    XrApiLayerCreateInfo apiLayerCreateInfo{};
    apiLayerCreateInfo.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_CREATE_INFO;
    apiLayerCreateInfo.structVersion = XR_API_LAYER_CREATE_INFO_STRUCT_VERSION;
    apiLayerCreateInfo.structSize = sizeof(apiLayerCreateInfo);
    apiLayerCreateInfo.nextInfo = &nextInfo;

    XrInstanceCreateInfo instInfo{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strcpy(instInfo.applicationInfo.applicationName, "MockOpenXRGame");
    instInfo.applicationInfo.apiVersion = XR_API_VERSION_1_0;

    XrInstance instance = XR_NULL_HANDLE;
    REQUIRE(layerReq.createApiLayerInstance(&instInfo, &apiLayerCreateInfo, &instance) == XR_SUCCESS);
    REQUIRE(instance != XR_NULL_HANDLE);
    REQUIRE(g_rt.viveTrackerExtRequested); // Standalone Vive Tracker extension auto-injected!

    auto gipa = layerReq.getInstanceProcAddr;
    auto pCreateSession = GetLayerProc<PFN_xrCreateSession>(gipa, instance, "xrCreateSession");
    auto pDestroySession = GetLayerProc<PFN_xrDestroySession>(gipa, instance, "xrDestroySession");
    auto pDestroyInstance = GetLayerProc<PFN_xrDestroyInstance>(gipa, instance, "xrDestroyInstance");
    auto pStringToPath = GetLayerProc<PFN_xrStringToPath>(gipa, instance, "xrStringToPath");
    auto pCreateActionSet = GetLayerProc<PFN_xrCreateActionSet>(gipa, instance, "xrCreateActionSet");
    auto pCreateAction = GetLayerProc<PFN_xrCreateAction>(gipa, instance, "xrCreateAction");
    auto pSuggest = GetLayerProc<PFN_xrSuggestInteractionProfileBindings>(gipa, instance, "xrSuggestInteractionProfileBindings");
    auto pAttach = GetLayerProc<PFN_xrAttachSessionActionSets>(gipa, instance, "xrAttachSessionActionSets");
    auto pWaitFrame = GetLayerProc<PFN_xrWaitFrame>(gipa, instance, "xrWaitFrame");
    auto pSync = GetLayerProc<PFN_xrSyncActions>(gipa, instance, "xrSyncActions");
    auto pGetVec2 = GetLayerProc<PFN_xrGetActionStateVector2f>(gipa, instance, "xrGetActionStateVector2f");
    auto pGetFloat = GetLayerProc<PFN_xrGetActionStateFloat>(gipa, instance, "xrGetActionStateFloat");

    XrSessionCreateInfo sessInfo{XR_TYPE_SESSION_CREATE_INFO};
    XrSession session = XR_NULL_HANDLE;
    REQUIRE(pCreateSession(instance, &sessInfo, &session) == XR_SUCCESS);

    XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(setInfo.actionSetName, "gameplay");
    XrActionSet appSet = XR_NULL_HANDLE;
    REQUIRE(pCreateActionSet(instance, &setInfo, &appSet) == XR_SUCCESS);

    auto makeAct = [&](const char* name, XrActionType type) {
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        std::strcpy(ci.actionName, name);
        ci.actionType = type;
        XrAction act = XR_NULL_HANDLE;
        REQUIRE(pCreateAction(appSet, &ci, &act) == XR_SUCCESS);
        return act;
    };

    g_rt.leftStickVec = makeAct("move_left", XR_ACTION_TYPE_VECTOR2F_INPUT);
    g_rt.rightStickVec = makeAct("turn_right", XR_ACTION_TYPE_VECTOR2F_INPUT);
    g_rt.leftStickX = makeAct("move_left_x", XR_ACTION_TYPE_FLOAT_INPUT);
    g_rt.leftStickY = makeAct("move_left_y", XR_ACTION_TYPE_FLOAT_INPUT);

    XrPath touchProfile = XR_NULL_PATH;
    XrPath leftThumb = XR_NULL_PATH, rightThumb = XR_NULL_PATH, leftX = XR_NULL_PATH, leftY = XR_NULL_PATH;
    pStringToPath(instance, "/interaction_profiles/oculus/touch_controller", &touchProfile);
    pStringToPath(instance, "/user/hand/left/input/thumbstick", &leftThumb);
    pStringToPath(instance, "/user/hand/right/input/thumbstick", &rightThumb);
    pStringToPath(instance, "/user/hand/left/input/thumbstick/x", &leftX);
    pStringToPath(instance, "/user/hand/left/input/thumbstick/y", &leftY);

    XrActionSuggestedBinding bindings[4] = {
        {g_rt.leftStickVec, leftThumb},
        {g_rt.rightStickVec, rightThumb},
        {g_rt.leftStickX, leftX},
        {g_rt.leftStickY, leftY}
    };
    XrInteractionProfileSuggestedBinding suggestInfo{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    suggestInfo.interactionProfile = touchProfile;
    suggestInfo.countSuggestedBindings = 4;
    suggestInfo.suggestedBindings = bindings;
    REQUIRE(pSuggest(instance, &suggestInfo) == XR_SUCCESS);

    XrSessionActionSetsAttachInfo attachInfo{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attachInfo.countActionSets = 1;
    attachInfo.actionSets = &appSet;
    REQUIRE(pAttach(session, &attachInfo) == XR_SUCCESS);
    REQUIRE(g_rt.attachedActionSetCount == 2); // App action set + layer fallback tracker action set

    // 1. Test Shared-Memory driven redirection (Hip North, Head East => deltaYaw = -90 deg)
    hiploco::SharedStateChannel shm;
    REQUIRE(shm.OpenOrCreate());
    hiploco::AppStateSnapshot app{};
    app.enabled = 1;
    app.openxrLayerEnabled = 1;
    app.trackerValid = 1;
    app.targetHand = static_cast<uint32_t>(hiploco::TargetHand::Left);
    app.deltaYawRad = -hiploco::kPi * 0.5f;
    app.deadzone = 0.05f;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);

    // Left Vector2f stick (0, +1) rotated by -90 deg => (-1, 0)
    XrActionStateGetInfo getLeft{XR_TYPE_ACTION_STATE_GET_INFO};
    getLeft.action = g_rt.leftStickVec;
    XrActionStateVector2f vecState{XR_TYPE_ACTION_STATE_VECTOR2F};
    REQUIRE(pGetVec2(session, &getLeft, &vecState) == XR_SUCCESS);
    REQUIRE(Approx(vecState.currentState.x, -1.0f) && Approx(vecState.currentState.y, 0.0f));

    // Right Vector2f stick must remain UNTOUCHED when TargetHand::Left
    XrActionStateGetInfo getRight{XR_TYPE_ACTION_STATE_GET_INFO};
    getRight.action = g_rt.rightStickVec;
    REQUIRE(pGetVec2(session, &getRight, &vecState) == XR_SUCCESS);
    REQUIRE(Approx(vecState.currentState.x, 0.5f) && Approx(vecState.currentState.y, -0.5f));

    // Split Float X/Y stick (0, +1) rotated by -90 deg => X = -1.0, Y = 0.0
    XrActionStateGetInfo getX{XR_TYPE_ACTION_STATE_GET_INFO};
    getX.action = g_rt.leftStickX;
    XrActionStateFloat floatX{XR_TYPE_ACTION_STATE_FLOAT};
    REQUIRE(pGetFloat(session, &getX, &floatX) == XR_SUCCESS);

    XrActionStateGetInfo getY{XR_TYPE_ACTION_STATE_GET_INFO};
    getY.action = g_rt.leftStickY;
    XrActionStateFloat floatY{XR_TYPE_ACTION_STATE_FLOAT};
    REQUIRE(pGetFloat(session, &getY, &floatY) == XR_SUCCESS);
    REQUIRE(Approx(floatX.currentState, -1.0f) && Approx(floatY.currentState, 0.0f));

    // Pause when SteamVR Dashboard is open => raw pass-through (0, +1)
    app.dashboardOpen = 1;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    REQUIRE(pGetVec2(session, &getLeft, &vecState) == XR_SUCCESS);
    REQUIRE(Approx(vecState.currentState.x, 0.0f) && Approx(vecState.currentState.y, 1.0f));
    app.dashboardOpen = 0;

    // Disable hip locomotion => raw pass-through (0, +1)
    app.enabled = 0;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    REQUIRE(pGetVec2(session, &getLeft, &vecState) == XR_SUCCESS);
    REQUIRE(Approx(vecState.currentState.x, 0.0f) && Approx(vecState.currentState.y, 1.0f));

    // Verify OpenXR Layer status published back to Shared Memory
    hiploco::OpenXrLayerStatus xrStatus{};
    REQUIRE(shm.ReadOpenXrLayerStatus(xrStatus));
    REQUIRE(xrStatus.active == 1);
    REQUIRE(xrStatus.redirectCount >= 1);
    REQUIRE(std::string(xrStatus.activeAppName) == "MockOpenXRGame");

    // 2. Test Standalone XR_HTCX_vive_tracker_interaction fallback when Dashboard App heartbeat is absent!
    app.heartbeatMs = 0;
    shm.WriteAppState(app);

    XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState frameState{XR_TYPE_FRAME_STATE};
    REQUIRE(pWaitFrame(session, &waitInfo, &frameState) == XR_SUCCESS);

    // Frame 1: both View and Tracker facing North -> auto-calibrates aligned
    g_rt.viewPose.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    g_rt.trackerPose.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    XrActiveActionSet activeSet{appSet, XR_NULL_PATH};
    XrActionsSyncInfo syncInfo{XR_TYPE_ACTIONS_SYNC_INFO};
    syncInfo.countActiveActionSets = 1;
    syncInfo.activeActionSets = &activeSet;
    REQUIRE(pSync(session, &syncInfo) == XR_SUCCESS);
    REQUIRE(g_rt.syncedActionSetCount == 2);

    // Frame 2..20: Head turns 90 deg clockwise toward East (q = rotY(-90 deg) => y = -sin(45), w = cos(45)), Hip stays North
    g_rt.viewPose.orientation = {0.0f, -std::sin(hiploco::kPi * 0.25f), 0.0f, std::cos(hiploco::kPi * 0.25f)};
    for (int i = 0; i < 30; ++i) {
        REQUIRE(pSync(session, &syncInfo) == XR_SUCCESS);
    }
    REQUIRE(pGetVec2(session, &getLeft, &vecState) == XR_SUCCESS);
    REQUIRE(Approx(vecState.currentState.x, -1.0f, 0.05f) && Approx(vecState.currentState.y, 0.0f, 0.05f));

    // Teardown cleanly
    REQUIRE(pDestroySession(session) == XR_SUCCESS);
    REQUIRE(pDestroyInstance(instance) == XR_SUCCESS);
    FreeLibrary(dll);

    std::cout << "[PASS] OpenXR API Layer integration test passed (Vector2f, split Float, hand filtering, live IPC, and standalone Vive Tracker fallback)!\n";
    return 0;
}
