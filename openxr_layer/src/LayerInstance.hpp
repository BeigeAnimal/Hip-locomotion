#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include "hiploco/Config.hpp"
#include "hiploco/Math.hpp"
#include "hiploco/SharedState.hpp"

namespace hiploco::openxr {

constexpr const char* kLayerName = "XR_APILAYER_HIPLOCOMOTION_redirect";

enum class AxisRole : uint8_t {
    None = 0,
    Vector2D,
    FloatX,
    FloatY
};

enum class StickSource : uint8_t {
    None = 0,
    Thumbstick,
    Trackpad
};

struct ActionBindingFlags {
    XrActionType actionType = XR_ACTION_TYPE_MAX_ENUM;
    AxisRole axisRole = AxisRole::None;
    StickSource source = StickSource::None;
    bool boundLeft = false;
    bool boundRight = false;
    // For split Float X/Y actions, links to the paired sibling action on the same hand/source
    XrAction siblingLeft = XR_NULL_HANDLE;
    XrAction siblingRight = XR_NULL_HANDLE;
};

struct SessionState {
    XrSession session = XR_NULL_HANDLE;
    XrInstance instance = XR_NULL_HANDLE;
    XrSpace stageSpace = XR_NULL_HANDLE;
    XrSpace viewSpace = XR_NULL_HANDLE;
    XrSpace trackerSpace = XR_NULL_HANDLE;
    XrTime lastDisplayTime = 0;
    bool fallbackActionSetAttached = false;
};

struct NextDispatch {
    PFN_xrGetInstanceProcAddr xrGetInstanceProcAddr = nullptr;
    PFN_xrDestroyInstance xrDestroyInstance = nullptr;
    PFN_xrCreateSession xrCreateSession = nullptr;
    PFN_xrDestroySession xrDestroySession = nullptr;
    PFN_xrCreateReferenceSpace xrCreateReferenceSpace = nullptr;
    PFN_xrCreateActionSpace xrCreateActionSpace = nullptr;
    PFN_xrDestroySpace xrDestroySpace = nullptr;
    PFN_xrLocateSpace xrLocateSpace = nullptr;
    PFN_xrStringToPath xrStringToPath = nullptr;
    PFN_xrPathToString xrPathToString = nullptr;
    PFN_xrCreateActionSet xrCreateActionSet = nullptr;
    PFN_xrDestroyActionSet xrDestroyActionSet = nullptr;
    PFN_xrCreateAction xrCreateAction = nullptr;
    PFN_xrDestroyAction xrDestroyAction = nullptr;
    PFN_xrSuggestInteractionProfileBindings xrSuggestInteractionProfileBindings = nullptr;
    PFN_xrAttachSessionActionSets xrAttachSessionActionSets = nullptr;
    PFN_xrSyncActions xrSyncActions = nullptr;
    PFN_xrGetActionStateVector2f xrGetActionStateVector2f = nullptr;
    PFN_xrGetActionStateFloat xrGetActionStateFloat = nullptr;
    PFN_xrWaitFrame xrWaitFrame = nullptr;
};

struct LayerInstanceState {
    XrInstance instance = XR_NULL_HANDLE;
    NextDispatch next{};
    std::string appName;

    XrPath leftHandPath = XR_NULL_PATH;
    XrPath rightHandPath = XR_NULL_PATH;
    XrPath viveTrackerProfilePath = XR_NULL_PATH;

    // Optional standalone OpenXR vive tracker fallback (used only when Dashboard App is not running)
    bool viveTrackerExtEnabled = false;
    bool appSuggestedViveTrackerProfile = false;
    XrActionSet fallbackActionSet = XR_NULL_HANDLE;
    XrAction fallbackPoseAction = XR_NULL_HANDLE;
    XrPath fallbackRolePosePath = XR_NULL_PATH;

    std::mutex mutex;
    std::unordered_map<XrAction, ActionBindingFlags> actions;
    std::unordered_map<XrSession, std::shared_ptr<SessionState>> sessions;

    // Live state
    SharedStateChannel sharedState;
    AppConfig config;
    uint64_t lastConfigCheckMs = 0;

    HipCalibration standaloneCalibration;
    float standaloneSmoothedDeltaYaw = 0.0f;
    bool standaloneHasSmoothedYaw = false;
    bool standaloneHasValidDelta = false;
    float standaloneDeltaYawRad = 0.0f;

    std::atomic<uint64_t> redirectCount{0};
    uint64_t lastStatusPublishMs = 0;

    void Initialize(XrInstance inst, PFN_xrGetInstanceProcAddr nextGipa, const char* applicationName, bool viveTrackerEnabled);
    void Shutdown();

    std::string PathToString(XrPath path) const;
    XrPath StringToPath(const char* pathStr) const;

    void RegisterAction(XrAction action, XrActionType type);
    void UnregisterAction(XrAction action);
    void AnalyzeSuggestedBindings(const XrInteractionProfileSuggestedBinding* suggestedBindings);

    bool TryComputeEffectiveRedirect(
        SessionState* sessionState,
        float& outDeltaYawRad,
        TargetHand& outTargetHand,
        float& outDeadzone,
        bool& outUsingStandalone
    );

    void UpdateStandaloneTracker(SessionState* sessionState);
    void PublishStatus(float rawX, float rawY, float outX, float outY, float deltaYaw, bool usingStandalone, bool force = false);
};

// Global instance/object registry used by exported OpenXR C hooks
class LayerRegistry {
public:
    static LayerRegistry& Get();

    void AddInstance(const std::shared_ptr<LayerInstanceState>& state);
    std::shared_ptr<LayerInstanceState> FindInstance(XrInstance instance);
    std::shared_ptr<LayerInstanceState> RemoveInstance(XrInstance instance);

    void BindActionSet(XrActionSet actionSet, XrInstance instance);
    void UnbindActionSet(XrActionSet actionSet);
    std::shared_ptr<LayerInstanceState> FindByActionSet(XrActionSet actionSet);

    void BindAction(XrAction action, XrInstance instance);
    void UnbindAction(XrAction action);
    std::shared_ptr<LayerInstanceState> FindByAction(XrAction action);

    void BindSession(XrSession session, XrInstance instance);
    void UnbindSession(XrSession session);
    std::shared_ptr<LayerInstanceState> FindBySession(XrSession session);

private:
    std::mutex mutex_;
    std::unordered_map<XrInstance, std::shared_ptr<LayerInstanceState>> instances_;
    std::unordered_map<XrActionSet, XrInstance> actionSetToInstance_;
    std::unordered_map<XrAction, XrInstance> actionToInstance_;
    std::unordered_map<XrSession, XrInstance> sessionToInstance_;
};

} // namespace hiploco::openxr
