#include "InputHookManager.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <MinHook.h>

#include "hiploco/Math.hpp"
#include "hiploco/TrackerRoles.hpp"

namespace hiploco::driver {

namespace {

// OpenVR IVRDriverInput vtable slots (verified identical across IVRDriverInput_001 .. IVRDriverInput_005):
//   slot 0: CreateBooleanComponent
//   slot 1: UpdateBooleanComponent
//   slot 2 (0x10): CreateScalarComponent
//   slot 3 (0x18): UpdateScalarComponent
constexpr size_t kCreateScalarVtableIndex = 2;
constexpr size_t kUpdateScalarVtableIndex = 3;

// Thread-local re-entrancy guards prevent double-interception when a legacy IVRDriverInput_001..004
// adapter inside vrserver.exe delegates internally to CVRDriverInputLatest (IVRDriverInput_005+).
thread_local bool t_inCreateScalarHook = false;
thread_local bool t_inUpdateScalarHook = false;

struct ScopedReentrancyGuard {
    bool& flag;
    explicit ScopedReentrancyGuard(bool& f) noexcept : flag(f) { flag = true; }
    ~ScopedReentrancyGuard() noexcept { flag = false; }
};

void DriverLog(const std::string& msg) {
    if (auto* log = vr::VRDriverLog()) {
        log->Log((msg + "\n").c_str());
    }
}

bool ParseStickComponentPath(const char* name, StickKind& outKind, bool& outIsX) {
    if (!name) {
        return false;
    }
    const std::string lower = ToLowerCopy(name);
    if (lower == "/input/joystick/x" || lower == "/input/thumbstick/x") {
        outKind = StickKind::Thumbstick;
        outIsX = true;
        return true;
    }
    if (lower == "/input/joystick/y" || lower == "/input/thumbstick/y") {
        outKind = StickKind::Thumbstick;
        outIsX = false;
        return true;
    }
    if (lower == "/input/trackpad/x") {
        outKind = StickKind::Trackpad;
        outIsX = true;
        return true;
    }
    if (lower == "/input/trackpad/y") {
        outKind = StickKind::Trackpad;
        outIsX = false;
        return true;
    }
    return false;
}

} // namespace

InputHookManager& InputHookManager::Instance() {
    static InputHookManager inst;
    return inst;
}

template <int Slot>
vr::EVRInputError InputHookManager::DetourCreateScalar(
    void* self,
    vr::PropertyContainerHandle_t ulContainer,
    const char* pchName,
    vr::VRInputComponentHandle_t* pHandle,
    vr::EVRScalarType eType,
    vr::EVRScalarUnits eUnits
) {
    return Instance().HandleCreateScalar(Slot, self, ulContainer, pchName, pHandle, eType, eUnits);
}

template <int Slot>
vr::EVRInputError InputHookManager::DetourUpdateScalar(
    void* self,
    vr::VRInputComponentHandle_t ulComponent,
    float fNewValue,
    double fTimeOffset
) {
    return Instance().HandleUpdateScalar(Slot, self, ulComponent, fNewValue, fTimeOffset);
}

bool InputHookManager::InstallHooks(vr::IVRDriverContext* pDriverContext) {
    if (hooksInstalled_.load(std::memory_order_acquire)) {
        return true;
    }
    if (!pDriverContext) {
        return false;
    }

    if (!minhookInitialized_) {
        const MH_STATUS initSt = MH_Initialize();
        if (initSt != MH_OK && initSt != MH_ERROR_ALREADY_INITIALIZED) {
            return false;
        }
        minhookInitialized_ = true;
    }

    // Probe IVRDriverInput_009 down to IVRDriverInput_001 so we hook SteamVR 2.x's
    // CVRDriverInputLatest (IVRDriverInput_005 used by oculus/lighthouse/vrlink/VirtualDesktop)
    // as well as older third-party drivers (001..004) and future revisions (006..009).
    static constexpr const char* kInputVersions[] = {
        "IVRDriverInput_009",
        "IVRDriverInput_008",
        "IVRDriverInput_007",
        "IVRDriverInput_006",
        "IVRDriverInput_005",
        "IVRDriverInput_004",
        "IVRDriverInput_003",
        "IVRDriverInput_002",
        "IVRDriverInput_001"
    };

    static constexpr CreateScalarFn kCreateDetours[kMaxHookSlots] = {
        &InputHookManager::DetourCreateScalar<0>,
        &InputHookManager::DetourCreateScalar<1>,
        &InputHookManager::DetourCreateScalar<2>,
        &InputHookManager::DetourCreateScalar<3>,
        &InputHookManager::DetourCreateScalar<4>,
        &InputHookManager::DetourCreateScalar<5>,
        &InputHookManager::DetourCreateScalar<6>,
        &InputHookManager::DetourCreateScalar<7>
    };

    static constexpr UpdateScalarFn kUpdateDetours[kMaxHookSlots] = {
        &InputHookManager::DetourUpdateScalar<0>,
        &InputHookManager::DetourUpdateScalar<1>,
        &InputHookManager::DetourUpdateScalar<2>,
        &InputHookManager::DetourUpdateScalar<3>,
        &InputHookManager::DetourUpdateScalar<4>,
        &InputHookManager::DetourUpdateScalar<5>,
        &InputHookManager::DetourUpdateScalar<6>,
        &InputHookManager::DetourUpdateScalar<7>
    };

    createSlotCount_ = 0;
    updateSlotCount_ = 0;
    std::string hookedSummary;

    for (const char* ver : kInputVersions) {
        vr::EVRInitError err = vr::VRInitError_None;
        void* iface = pDriverContext->GetGenericInterface(ver, &err);
        if (!iface || err != vr::VRInitError_None) {
            continue;
        }

        void** vtable = *reinterpret_cast<void***>(iface);
        if (!vtable) {
            continue;
        }

        void* createFn = vtable[kCreateScalarVtableIndex];
        void* updateFn = vtable[kUpdateScalarVtableIndex];
        bool hookedAnyOnThisVer = false;

        if (createFn && createSlotCount_ < kMaxHookSlots) {
            bool already = false;
            for (int i = 0; i < createSlotCount_; ++i) {
                if (createTargets_[i] == createFn) {
                    already = true;
                    break;
                }
            }
            if (!already) {
                const int slot = createSlotCount_;
                if (MH_CreateHook(createFn, reinterpret_cast<LPVOID>(kCreateDetours[slot]), reinterpret_cast<LPVOID*>(&origCreate_[slot])) == MH_OK &&
                    MH_EnableHook(createFn) == MH_OK) {
                    createTargets_[slot] = createFn;
                    ++createSlotCount_;
                    hookedAnyOnThisVer = true;
                }
            }
        }

        if (updateFn && updateSlotCount_ < kMaxHookSlots) {
            bool already = false;
            for (int i = 0; i < updateSlotCount_; ++i) {
                if (updateTargets_[i] == updateFn) {
                    already = true;
                    break;
                }
            }
            if (!already) {
                const int slot = updateSlotCount_;
                if (MH_CreateHook(updateFn, reinterpret_cast<LPVOID>(kUpdateDetours[slot]), reinterpret_cast<LPVOID*>(&origUpdate_[slot])) == MH_OK &&
                    MH_EnableHook(updateFn) == MH_OK) {
                    updateTargets_[slot] = updateFn;
                    ++updateSlotCount_;
                    hookedAnyOnThisVer = true;
                }
            }
        }

        if (hookedAnyOnThisVer) {
            if (!hookedSummary.empty()) hookedSummary += ", ";
            hookedSummary += ver;
        }
    }

    const bool ok = (createSlotCount_ > 0 && updateSlotCount_ > 0);
    hooksInstalled_.store(ok, std::memory_order_release);

    if (ok) {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "[HipLocomotion] Installed IVRDriverInput direct hooks (%d create, %d update): %s",
                      createSlotCount_, updateSlotCount_, hookedSummary.c_str());
        DriverLog(buf);
    } else {
        DriverLog("[HipLocomotion] Warning: Failed to hook any IVRDriverInput interface.");
    }
    return ok;
}

void InputHookManager::RemoveHooks() {
    hooksInstalled_.store(false, std::memory_order_release);

    for (int i = 0; i < createSlotCount_; ++i) {
        if (createTargets_[i]) {
            MH_DisableHook(createTargets_[i]);
            MH_RemoveHook(createTargets_[i]);
            createTargets_[i] = nullptr;
            origCreate_[i] = nullptr;
        }
    }
    for (int i = 0; i < updateSlotCount_; ++i) {
        if (updateTargets_[i]) {
            MH_DisableHook(updateTargets_[i]);
            MH_RemoveHook(updateTargets_[i]);
            updateTargets_[i] = nullptr;
            origUpdate_[i] = nullptr;
        }
    }
    createSlotCount_ = 0;
    updateSlotCount_ = 0;

    if (minhookInitialized_) {
        MH_Uninitialize();
        minhookInitialized_ = false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    pairs_.clear();
    components_.clear();
    redirectCount_ = 0;
    lastRawX_ = lastRawY_ = lastAppliedX_ = lastAppliedY_ = 0.0f;
}

ControllerHand InputHookManager::ResolveControllerHandLocked(StickPairState& pair, const RedirectRuntimeState& st) {
    const uint64_t now = GetTickCount64();
    if (pair.lastHandCheckMs != 0 && (now - pair.lastHandCheckMs) < 400 && pair.cachedHand != ControllerHand::Unknown) {
        return pair.cachedHand;
    }
    pair.lastHandCheckMs = now;
    const ControllerHand prevHand = pair.cachedHand;

    if (auto* props = vr::VRProperties()) {
        if (pair.cachedSerial.empty()) {
            vr::ETrackedPropertyError err = vr::TrackedProp_Success;
            const std::string serial = props->GetStringProperty(pair.container, vr::Prop_SerialNumber_String, &err);
            if (err == vr::TrackedProp_Success && !serial.empty()) {
                pair.cachedSerial = serial;
            }
        }

        // 1. Exact serial match against active SteamVR left/right controllers reported by HipLocomotionApp
        if (!pair.cachedSerial.empty()) {
            if (!st.leftControllerSerial.empty() && pair.cachedSerial == st.leftControllerSerial) {
                pair.cachedHand = ControllerHand::Left;
            } else if (!st.rightControllerSerial.empty() && pair.cachedSerial == st.rightControllerSerial) {
                pair.cachedHand = ControllerHand::Right;
            }
        }

        // 2. Fallback: query Prop_ControllerRoleHint_Int32 directly from SteamVR properties
        if (pair.cachedHand == ControllerHand::Unknown) {
            vr::ETrackedPropertyError roleErr = vr::TrackedProp_Success;
            const int32_t roleHint = props->GetInt32Property(pair.container, vr::Prop_ControllerRoleHint_Int32, &roleErr);
            if (roleErr == vr::TrackedProp_Success) {
                if (roleHint == vr::TrackedControllerRole_LeftHand) {
                    pair.cachedHand = ControllerHand::Left;
                } else if (roleHint == vr::TrackedControllerRole_RightHand) {
                    pair.cachedHand = ControllerHand::Right;
                } else if (roleHint == vr::TrackedControllerRole_Treadmill || roleHint == vr::TrackedControllerRole_OptOut) {
                    pair.cachedHand = ControllerHand::NonController;
                }
            }
        }
    }

    if (pair.cachedHand != prevHand && pair.cachedHand != ControllerHand::Unknown) {
        const char* handName = (pair.cachedHand == ControllerHand::Left) ? "Left"
            : (pair.cachedHand == ControllerHand::Right) ? "Right" : "NonController";
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "[HipLocomotion] Resolved stick container=%llu serial='%s' -> %s",
                      static_cast<unsigned long long>(pair.container),
                      pair.cachedSerial.c_str(),
                      handName);
        DriverLog(buf);
    }

    return pair.cachedHand;
}

vr::EVRInputError InputHookManager::HandleCreateScalar(
    int slot,
    void* self,
    vr::PropertyContainerHandle_t ulContainer,
    const char* pchName,
    vr::VRInputComponentHandle_t* pHandle,
    vr::EVRScalarType eType,
    vr::EVRScalarUnits eUnits
) {
    CreateScalarFn orig = (slot >= 0 && slot < kMaxHookSlots) ? origCreate_[slot] : nullptr;
    if (!orig) {
        return vr::VRInputError_IPCError;
    }

    if (t_inCreateScalarHook) {
        return orig(self, ulContainer, pchName, pHandle, eType, eUnits);
    }
    ScopedReentrancyGuard guard(t_inCreateScalarHook);

    const vr::EVRInputError res = orig(self, ulContainer, pchName, pHandle, eType, eUnits);
    if (res != vr::VRInputError_None || !pHandle || *pHandle == vr::k_ulInvalidInputComponentHandle) {
        return res;
    }

    StickKind kind = StickKind::Thumbstick;
    bool isX = true;
    if (ParseStickComponentPath(pchName, kind, isX)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const StickPairKey key{ulContainer, kind};
            auto& pair = pairs_[key];
            pair.container = ulContainer;
            pair.kind = kind;
            pair.driverInputInstance = self;
            if (isX) {
                pair.xHandle = *pHandle;
            } else {
                pair.yHandle = *pHandle;
            }
            components_[*pHandle] = ComponentLookup{key, isX};
        }

        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "[HipLocomotion] Captured stick axis '%s' handle=%llu container=%llu (slot %d)",
                      pchName,
                      static_cast<unsigned long long>(*pHandle),
                      static_cast<unsigned long long>(ulContainer),
                      slot);
        DriverLog(buf);
    }

    return res;
}

vr::EVRInputError InputHookManager::HandleUpdateScalar(
    int slot,
    void* self,
    vr::VRInputComponentHandle_t ulComponent,
    float fNewValue,
    double fTimeOffset
) {
    UpdateScalarFn orig = (slot >= 0 && slot < kMaxHookSlots) ? origUpdate_[slot] : nullptr;
    if (!orig) {
        return vr::VRInputError_IPCError;
    }

    if (t_inUpdateScalarHook) {
        return orig(self, ulComponent, fNewValue, fTimeOffset);
    }
    ScopedReentrancyGuard guard(t_inUpdateScalarHook);

    if (!std::isfinite(fNewValue)) {
        fNewValue = 0.0f;
    }

    bool shouldSendSibling = false;
    vr::VRInputComponentHandle_t siblingHandle = vr::k_ulInvalidInputComponentHandle;
    float valueToSend = fNewValue;
    float siblingValueToSend = 0.0f;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto compIt = components_.find(ulComponent);
        if (compIt == components_.end()) {
            return orig(self, ulComponent, fNewValue, fTimeOffset);
        }

        auto pairIt = pairs_.find(compIt->second.key);
        if (pairIt == pairs_.end()) {
            return orig(self, ulComponent, fNewValue, fTimeOffset);
        }

        StickPairState& pair = pairIt->second;
        pair.driverInputInstance = self;
        pair.updateHookSlot = slot;

        const bool isX = compIt->second.isX;
        if (isX) {
            pair.rawX = fNewValue;
        } else {
            pair.rawY = fNewValue;
        }

        const ControllerHand hand = ResolveControllerHandLocked(pair, runtimeState_);
        const bool isTargetHand =
            (runtimeState_.targetHand == TargetHand::Left && hand == ControllerHand::Left) ||
            (runtimeState_.targetHand == TargetHand::Right && hand == ControllerHand::Right);

        if (isTargetHand && runtimeState_.active) {
            const Vec2 dz = ApplyRadialDeadzone(pair.rawX, pair.rawY, runtimeState_.deadzone);
            const Vec2 rotated = RotateStickVector(dz.x, dz.y, runtimeState_.deltaYawRad);

            valueToSend = isX ? rotated.x : rotated.y;
            siblingHandle = isX ? pair.yHandle : pair.xHandle;
            siblingValueToSend = isX ? rotated.y : rotated.x;
            const float prevSiblingSent = isX ? pair.lastSentY : pair.lastSentX;

            if (siblingHandle != vr::k_ulInvalidInputComponentHandle &&
                std::fabs(siblingValueToSend - prevSiblingSent) > 1e-4f) {
                shouldSendSibling = true;
            }

            if (isX) {
                pair.lastSentX = valueToSend;
                if (shouldSendSibling) pair.lastSentY = siblingValueToSend;
            } else {
                pair.lastSentY = valueToSend;
                if (shouldSendSibling) pair.lastSentX = siblingValueToSend;
            }
            pair.wasRedirected = true;

            ++redirectCount_;
            lastRawX_ = pair.rawX;
            lastRawY_ = pair.rawY;
            lastAppliedX_ = rotated.x;
            lastAppliedY_ = rotated.y;
        } else {
            if (isX) pair.lastSentX = fNewValue;
            else pair.lastSentY = fNewValue;
            pair.wasRedirected = false;

            if (isTargetHand) {
                lastRawX_ = pair.rawX;
                lastRawY_ = pair.rawY;
                lastAppliedX_ = pair.rawX;
                lastAppliedY_ = pair.rawY;
            }
        }
    }

    // Invoke original SteamVR functions OUTSIDE mutex (while still inside ScopedReentrancyGuard!)
    const vr::EVRInputError res = orig(self, ulComponent, valueToSend, fTimeOffset);
    if (shouldSendSibling) {
        orig(self, siblingHandle, siblingValueToSend, fTimeOffset);
    }
    return res;
}

void InputHookManager::UpdateRuntimeStateAndRefreshSticks(
    const RedirectRuntimeState& nextState,
    HookTelemetry& outTelemetry
) {
    struct PendingPush {
        UpdateScalarFn orig = nullptr;
        void* self = nullptr;
        vr::VRInputComponentHandle_t handle = vr::k_ulInvalidInputComponentHandle;
        float value = 0.0f;
    };
    PendingPush pushes[8];
    int pushCount = 0;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        runtimeState_ = nextState;

        for (auto& [key, pair] : pairs_) {
            if (!pair.driverInputInstance || pair.updateHookSlot < 0 || pair.updateHookSlot >= kMaxHookSlots) {
                continue;
            }
            UpdateScalarFn orig = origUpdate_[pair.updateHookSlot];
            if (!orig) {
                continue;
            }

            const ControllerHand hand = ResolveControllerHandLocked(pair, runtimeState_);
            const bool isTargetHand =
                (runtimeState_.targetHand == TargetHand::Left && hand == ControllerHand::Left) ||
                (runtimeState_.targetHand == TargetHand::Right && hand == ControllerHand::Right);

            if (isTargetHand && runtimeState_.active) {
                const bool stickNonZero = (std::fabs(pair.rawX) > 1e-4f || std::fabs(pair.rawY) > 1e-4f);
                if (stickNonZero || pair.wasRedirected) {
                    const Vec2 dz = ApplyRadialDeadzone(pair.rawX, pair.rawY, runtimeState_.deadzone);
                    const Vec2 rotated = RotateStickVector(dz.x, dz.y, runtimeState_.deltaYawRad);

                    if (pair.xHandle != vr::k_ulInvalidInputComponentHandle &&
                        std::fabs(rotated.x - pair.lastSentX) > 1e-4f && pushCount < 8) {
                        pushes[pushCount++] = {orig, pair.driverInputInstance, pair.xHandle, rotated.x};
                        pair.lastSentX = rotated.x;
                    }
                    if (pair.yHandle != vr::k_ulInvalidInputComponentHandle &&
                        std::fabs(rotated.y - pair.lastSentY) > 1e-4f && pushCount < 8) {
                        pushes[pushCount++] = {orig, pair.driverInputInstance, pair.yHandle, rotated.y};
                        pair.lastSentY = rotated.y;
                    }
                    pair.wasRedirected = stickNonZero;
                    lastRawX_ = pair.rawX;
                    lastRawY_ = pair.rawY;
                    lastAppliedX_ = rotated.x;
                    lastAppliedY_ = rotated.y;
                }
            } else if (pair.wasRedirected) {
                if (pair.xHandle != vr::k_ulInvalidInputComponentHandle &&
                    std::fabs(pair.rawX - pair.lastSentX) > 1e-4f && pushCount < 8) {
                    pushes[pushCount++] = {orig, pair.driverInputInstance, pair.xHandle, pair.rawX};
                    pair.lastSentX = pair.rawX;
                }
                if (pair.yHandle != vr::k_ulInvalidInputComponentHandle &&
                    std::fabs(pair.rawY - pair.lastSentY) > 1e-4f && pushCount < 8) {
                    pushes[pushCount++] = {orig, pair.driverInputInstance, pair.yHandle, pair.rawY};
                    pair.lastSentY = pair.rawY;
                }
                pair.wasRedirected = false;
                if (isTargetHand) {
                    lastRawX_ = pair.rawX;
                    lastRawY_ = pair.rawY;
                    lastAppliedX_ = pair.rawX;
                    lastAppliedY_ = pair.rawY;
                }
            }
        }

        outTelemetry.redirectCount = redirectCount_;
        outTelemetry.trackedStickCount = static_cast<uint32_t>(pairs_.size());
        outTelemetry.lastRawX = lastRawX_;
        outTelemetry.lastRawY = lastRawY_;
        outTelemetry.lastAppliedX = lastAppliedX_;
        outTelemetry.lastAppliedY = lastAppliedY_;
    }

    if (pushCount > 0) {
        ScopedReentrancyGuard guard(t_inUpdateScalarHook);
        for (int i = 0; i < pushCount; ++i) {
            pushes[i].orig(pushes[i].self, pushes[i].handle, pushes[i].value, 0.0);
        }
    }
}

} // namespace hiploco::driver
