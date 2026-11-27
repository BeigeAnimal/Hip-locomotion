#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#include <openvr_driver.h>

#include "hiploco/SharedState.hpp"

namespace hiploco::driver {

enum class StickKind : uint8_t {
    Thumbstick = 0,
    Trackpad = 1
};

enum class ControllerHand : uint8_t {
    Unknown = 0,
    Left = 1,
    Right = 2,
    NonController = 3
};

struct StickPairKey {
    vr::PropertyContainerHandle_t container = vr::k_ulInvalidPropertyContainer;
    StickKind kind = StickKind::Thumbstick;

    bool operator==(const StickPairKey& other) const noexcept {
        return container == other.container && kind == other.kind;
    }
};

struct StickPairKeyHash {
    size_t operator()(const StickPairKey& k) const noexcept {
        return std::hash<uint64_t>{}(k.container) ^ (static_cast<size_t>(k.kind) << 1);
    }
};

struct StickPairState {
    vr::PropertyContainerHandle_t container = vr::k_ulInvalidPropertyContainer;
    StickKind kind = StickKind::Thumbstick;
    void* driverInputInstance = nullptr;
    int updateHookSlot = -1;

    vr::VRInputComponentHandle_t xHandle = vr::k_ulInvalidInputComponentHandle;
    vr::VRInputComponentHandle_t yHandle = vr::k_ulInvalidInputComponentHandle;

    float rawX = 0.0f;
    float rawY = 0.0f;
    float lastSentX = 0.0f;
    float lastSentY = 0.0f;
    bool wasRedirected = false;

    std::string cachedSerial;
    ControllerHand cachedHand = ControllerHand::Unknown;
    uint64_t lastHandCheckMs = 0;
};

struct ComponentLookup {
    StickPairKey key{};
    bool isX = true;
};

struct RedirectRuntimeState {
    bool active = false;
    bool mutedByOpenXr = false;
    bool pausedForDashboard = false;
    TargetHand targetHand = TargetHand::Left;
    float deltaYawRad = 0.0f;
    float deadzone = 0.05f;
    std::string leftControllerSerial;
    std::string rightControllerSerial;
};

struct HookTelemetry {
    uint64_t redirectCount = 0;
    uint32_t trackedStickCount = 0;
    float lastRawX = 0.0f;
    float lastRawY = 0.0f;
    float lastAppliedX = 0.0f;
    float lastAppliedY = 0.0f;
};

class InputHookManager {
public:
    static InputHookManager& Instance();

    bool InstallHooks(vr::IVRDriverContext* pDriverContext);
    void RemoveHooks();

    bool AreHooksInstalled() const noexcept { return hooksInstalled_.load(std::memory_order_acquire); }

    // Called every SteamVR frame from HipLocoDriver::RunFrame() to update redirect parameters,
    // rotate held sticks when head/hips turn, and cleanly restore raw values when toggled OFF.
    void UpdateRuntimeStateAndRefreshSticks(const RedirectRuntimeState& nextState, HookTelemetry& outTelemetry);

private:
    InputHookManager() = default;
    ~InputHookManager() = default;

    using CreateScalarFn = vr::EVRInputError (*)(
        void* self,
        vr::PropertyContainerHandle_t ulContainer,
        const char* pchName,
        vr::VRInputComponentHandle_t* pHandle,
        vr::EVRScalarType eType,
        vr::EVRScalarUnits eUnits
    );

    using UpdateScalarFn = vr::EVRInputError (*)(
        void* self,
        vr::VRInputComponentHandle_t ulComponent,
        float fNewValue,
        double fTimeOffset
    );

    static constexpr int kMaxHookSlots = 8;

    template <int Slot>
    static vr::EVRInputError DetourCreateScalar(
        void* self,
        vr::PropertyContainerHandle_t ulContainer,
        const char* pchName,
        vr::VRInputComponentHandle_t* pHandle,
        vr::EVRScalarType eType,
        vr::EVRScalarUnits eUnits
    );

    template <int Slot>
    static vr::EVRInputError DetourUpdateScalar(
        void* self,
        vr::VRInputComponentHandle_t ulComponent,
        float fNewValue,
        double fTimeOffset
    );

    vr::EVRInputError HandleCreateScalar(
        int slot,
        void* self,
        vr::PropertyContainerHandle_t ulContainer,
        const char* pchName,
        vr::VRInputComponentHandle_t* pHandle,
        vr::EVRScalarType eType,
        vr::EVRScalarUnits eUnits
    );

    vr::EVRInputError HandleUpdateScalar(
        int slot,
        void* self,
        vr::VRInputComponentHandle_t ulComponent,
        float fNewValue,
        double fTimeOffset
    );

    ControllerHand ResolveControllerHandLocked(StickPairState& pair, const RedirectRuntimeState& st);

    std::atomic<bool> hooksInstalled_{false};
    bool minhookInitialized_ = false;

    void* createTargets_[kMaxHookSlots] = {};
    CreateScalarFn origCreate_[kMaxHookSlots] = {};
    int createSlotCount_ = 0;

    void* updateTargets_[kMaxHookSlots] = {};
    UpdateScalarFn origUpdate_[kMaxHookSlots] = {};
    int updateSlotCount_ = 0;

    std::mutex mutex_;
    std::unordered_map<StickPairKey, StickPairState, StickPairKeyHash> pairs_;
    std::unordered_map<vr::VRInputComponentHandle_t, ComponentLookup> components_;
    RedirectRuntimeState runtimeState_{};

    uint64_t redirectCount_ = 0;
    float lastRawX_ = 0.0f;
    float lastRawY_ = 0.0f;
    float lastAppliedX_ = 0.0f;
    float lastAppliedY_ = 0.0f;
};

} // namespace hiploco::driver
