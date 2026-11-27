#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace hiploco {

constexpr uint32_t kSharedStateMagic = 0x4849504Cu; // "HIPL"
constexpr uint32_t kSharedStateVersion = 2;
constexpr const wchar_t* kSharedMemoryName = L"Local\\HipLocomotionVR_SharedState_v2";

enum class TargetHand : uint32_t {
    Left = 0,
    Right = 1
};

enum class ReferenceMode : uint32_t {
    HMD = 0,
    LeftController = 1,
    RightController = 2
};

// Written solely by HipLocomotionApp (Dashboard Overlay / Service)
struct AppStateSnapshot {
    uint32_t enabled = 1;
    uint32_t openvrDriverEnabled = 1;
    uint32_t openxrLayerEnabled = 1;
    uint32_t autoMuteOpenvrOnOpenxr = 1;
    uint32_t targetHand = static_cast<uint32_t>(TargetHand::Left);
    uint32_t referenceMode = static_cast<uint32_t>(ReferenceMode::HMD);
    uint32_t trackerValid = 0;
    uint32_t calibrated = 0;
    uint32_t dashboardOpen = 0;     // Pause stick redirection while SteamVR Dashboard is open

    float deltaYawRad = 0.0f;       // Signed yaw delta to rotate thumbstick by (includes invert/manual offset/smoothing)
    float hipYawRad = 0.0f;         // Current hip heading in world space
    float refYawRad = 0.0f;         // Current HMD/controller heading in world space
    float deadzone = 0.05f;

    uint64_t heartbeatMs = 0;       // GetTickCount64() from Dashboard App
    char selectedTrackerSerial[128] = {};
    char selectedTrackerRole[64] = {};
    char leftControllerSerial[128] = {};
    char rightControllerSerial[128] = {};
};

// Written solely by driver_00hiplocomotion.dll (running inside vrserver.exe)
struct OpenVrDriverStatus {
    uint64_t heartbeatMs = 0;
    uint64_t frameCount = 0;
    uint64_t redirectCount = 0;
    uint32_t hooksInstalled = 0;
    uint32_t trackedStickCount = 0;
    uint32_t outputMutedByOpenXr = 0;
    uint32_t pausedForDashboard = 0;
    float lastRawX = 0.0f;
    float lastRawY = 0.0f;
    float lastAppliedX = 0.0f;
    float lastAppliedY = 0.0f;
};

// Written solely by XR_APILAYER_HIPLOCOMOTION_redirect.dll (running inside the OpenXR game process)
struct OpenXrLayerStatus {
    uint64_t heartbeatMs = 0;
    uint64_t redirectCount = 0;
    uint32_t active = 0;
    uint32_t usingStandaloneFallback = 0;
    float lastRawX = 0.0f;
    float lastRawY = 0.0f;
    float lastOutX = 0.0f;
    float lastOutY = 0.0f;
    float activeDeltaYawRad = 0.0f;
    char activeAppName[128] = {};
};

// Lock-free seqlock slot for safe cross-process snapshots without deadlocking on crashes.
template <typename T>
struct SeqLockSlot {
    static_assert(std::is_trivially_copyable_v<T>, "SeqLockSlot payload must be trivially copyable");
    std::atomic<uint32_t> seq{0};
    uint32_t reserved = 0;
    T data{};

    void Write(const T& value) noexcept {
        const uint32_t s = seq.load(std::memory_order_relaxed);
        seq.store(s + 1, std::memory_order_release); // odd = write in progress
        std::memcpy(&data, &value, sizeof(T));
        seq.store(s + 2, std::memory_order_release); // even = write complete
    }

    bool Read(T& out) const noexcept {
        for (int attempt = 0; attempt < 8; ++attempt) {
            const uint32_t s1 = seq.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0u) {
                continue;
            }
            std::memcpy(&out, &data, sizeof(T));
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint32_t s2 = seq.load(std::memory_order_relaxed);
            if (s1 == s2) {
                return true;
            }
        }
        return false;
    }
};

struct SharedMemoryLayout {
    uint32_t magic = 0;
    uint32_t version = 0;
    SeqLockSlot<AppStateSnapshot> app;
    SeqLockSlot<OpenVrDriverStatus> openvrDriver;
    SeqLockSlot<OpenXrLayerStatus> openxrLayer;
};

class SharedStateChannel {
public:
    SharedStateChannel() = default;
    ~SharedStateChannel() { Close(); }

    SharedStateChannel(const SharedStateChannel&) = delete;
    SharedStateChannel& operator=(const SharedStateChannel&) = delete;

    // Creates or opens the named shared memory block. Safe to call from any participant.
    bool OpenOrCreate(const wchar_t* name = kSharedMemoryName) {
        Close();
        mapping_ = CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            static_cast<DWORD>(sizeof(SharedMemoryLayout)),
            name
        );
        if (!mapping_) {
            return false;
        }
        const bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
        void* view = MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedMemoryLayout));
        if (!view) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
            return false;
        }
        layout_ = static_cast<SharedMemoryLayout*>(view);
        if (!alreadyExisted || layout_->magic != kSharedStateMagic || layout_->version != kSharedStateVersion) {
            std::memset(layout_, 0, sizeof(SharedMemoryLayout));
            layout_->magic = kSharedStateMagic;
            layout_->version = kSharedStateVersion;
        }
        return true;
    }

    void Close() {
        if (layout_) {
            UnmapViewOfFile(layout_);
            layout_ = nullptr;
        }
        if (mapping_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
    }

    bool IsOpen() const noexcept { return layout_ != nullptr; }

    void WriteAppState(const AppStateSnapshot& state) noexcept {
        if (layout_) {
            layout_->app.Write(state);
        }
    }

    bool ReadAppState(AppStateSnapshot& out) const noexcept {
        return layout_ ? layout_->app.Read(out) : false;
    }

    void WriteOpenVrDriverStatus(const OpenVrDriverStatus& status) noexcept {
        if (layout_) {
            layout_->openvrDriver.Write(status);
        }
    }

    bool ReadOpenVrDriverStatus(OpenVrDriverStatus& out) const noexcept {
        return layout_ ? layout_->openvrDriver.Read(out) : false;
    }

    void WriteOpenXrLayerStatus(const OpenXrLayerStatus& status) noexcept {
        if (layout_) {
            layout_->openxrLayer.Write(status);
        }
    }

    bool ReadOpenXrLayerStatus(OpenXrLayerStatus& out) const noexcept {
        return layout_ ? layout_->openxrLayer.Read(out) : false;
    }

    static bool IsFresh(uint64_t heartbeatMs, uint64_t maxAgeMs = 2000) noexcept {
        if (heartbeatMs == 0) {
            return false;
        }
        const uint64_t now = GetTickCount64();
        return now >= heartbeatMs && (now - heartbeatMs) <= maxAgeMs;
    }

private:
    HANDLE mapping_ = nullptr;
    SharedMemoryLayout* layout_ = nullptr;
};

} // namespace hiploco
