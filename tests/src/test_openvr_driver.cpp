#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <unordered_map>

#define REQUIRE(cond) do { if (!(cond)) { std::cerr << "FAILED at " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; std::exit(1); } } while (0)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <openvr_driver.h>

#include "hiploco/Math.hpp"
#include "hiploco/SharedState.hpp"

using HmdDriverFactoryFn = void* (*)(const char* pInterfaceName, int* pReturnCode);

namespace {

bool Approx(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

class MockDriverLog final : public vr::IVRDriverLog {
public:
    void Log(const char*) override {}
};

class MockSettings final : public vr::IVRSettings {
public:
    const char* GetSettingsErrorNameFromEnum(vr::EVRSettingsError) override { return "None"; }
    void SetBool(const char*, const char*, bool, vr::EVRSettingsError*) override {}
    void SetInt32(const char*, const char*, int32_t, vr::EVRSettingsError*) override {}
    void SetFloat(const char*, const char*, float, vr::EVRSettingsError*) override {}
    void SetString(const char*, const char*, const char*, vr::EVRSettingsError*) override {}
    bool GetBool(const char*, const char*, vr::EVRSettingsError*) override { return false; }
    int32_t GetInt32(const char*, const char*, vr::EVRSettingsError*) override { return 0; }
    float GetFloat(const char*, const char*, vr::EVRSettingsError*) override { return 0.0f; }
    void GetString(const char*, const char*, char* pchValue, uint32_t unValueLen, vr::EVRSettingsError*) override {
        if (pchValue && unValueLen > 0) pchValue[0] = '\0';
    }
    void RemoveSection(const char*, vr::EVRSettingsError*) override {}
    void RemoveKeyInSection(const char*, const char*, vr::EVRSettingsError*) override {}
};

class MockProperties final : public vr::IVRProperties {
public:
    std::unordered_map<vr::PropertyContainerHandle_t, std::string> serials;
    std::unordered_map<vr::PropertyContainerHandle_t, int32_t> roles;

    vr::ETrackedPropertyError ReadPropertyBatch(
        vr::PropertyContainerHandle_t ulContainerHandle,
        vr::PropertyRead_t* pBatch,
        uint32_t unBatchEntryCount
    ) override {
        for (uint32_t i = 0; i < unBatchEntryCount; ++i) {
            auto& entry = pBatch[i];
            if (entry.prop == vr::Prop_SerialNumber_String) {
                auto it = serials.find(ulContainerHandle);
                if (it != serials.end() && entry.pvBuffer && entry.unBufferSize > 0) {
                    const uint32_t needed = static_cast<uint32_t>(it->second.size() + 1);
                    entry.unRequiredBufferSize = needed;
                    entry.unTag = vr::k_unStringPropertyTag;
                    if (entry.unBufferSize >= needed) {
                        std::memcpy(entry.pvBuffer, it->second.c_str(), needed);
                        entry.eError = vr::TrackedProp_Success;
                    } else {
                        entry.eError = vr::TrackedProp_BufferTooSmall;
                    }
                } else {
                    entry.eError = vr::TrackedProp_UnknownProperty;
                }
            } else if (entry.prop == vr::Prop_ControllerRoleHint_Int32) {
                auto it = roles.find(ulContainerHandle);
                if (it != roles.end() && entry.pvBuffer && entry.unBufferSize >= sizeof(int32_t)) {
                    *reinterpret_cast<int32_t*>(entry.pvBuffer) = it->second;
                    entry.unRequiredBufferSize = sizeof(int32_t);
                    entry.unTag = vr::k_unInt32PropertyTag;
                    entry.eError = vr::TrackedProp_Success;
                } else {
                    entry.eError = vr::TrackedProp_UnknownProperty;
                }
            } else {
                entry.eError = vr::TrackedProp_UnknownProperty;
            }
        }
        return vr::TrackedProp_Success;
    }

    vr::ETrackedPropertyError WritePropertyBatch(vr::PropertyContainerHandle_t, vr::PropertyWrite_t*, uint32_t) override {
        return vr::TrackedProp_Success;
    }
    const char* GetPropErrorNameFromEnum(vr::ETrackedPropertyError) override { return "Success"; }
    vr::PropertyContainerHandle_t TrackedDeviceToPropertyContainer(vr::TrackedDeviceIndex_t nDevice) override {
        return static_cast<vr::PropertyContainerHandle_t>(1000 + nDevice);
    }
};

class MockServerDriverHost final : public vr::IVRServerDriverHost {
public:
    bool TrackedDeviceAdded(const char*, vr::ETrackedDeviceClass, vr::ITrackedDeviceServerDriver*) override { return true; }
    void TrackedDevicePoseUpdated(uint32_t, const vr::DriverPose_t&, uint32_t) override {}
    void VsyncEvent(double) override {}
    void VendorSpecificEvent(uint32_t, vr::EVREventType, const vr::VREvent_Data_t&, double) override {}
    bool IsExiting() override { return false; }
    bool PollNextEvent(vr::VREvent_t*, uint32_t) override { return false; }
    void GetRawTrackedDevicePoses(float, vr::TrackedDevicePose_t*, uint32_t) override {}
    void RequestRestart(const char*, const char*, const char*, const char*) override {}
    uint32_t GetFrameTimings(vr::Compositor_FrameTiming*, uint32_t) override { return 0; }
    void SetDisplayEyeToHead(uint32_t, const vr::HmdMatrix34_t&, const vr::HmdMatrix34_t&) override {}
    void SetDisplayProjectionRaw(uint32_t, const vr::HmdRect2_t&, const vr::HmdRect2_t&) override {}
    void SetRecommendedRenderTargetSize(uint32_t, uint32_t, uint32_t) override {}
};

class MockDriverManager final : public vr::IVRDriverManager {
public:
    uint32_t GetDriverCount() const override { return 1; }
    uint32_t GetDriverName(vr::DriverId_t, char* pchValue, uint32_t unBufferSize) override {
        if (pchValue && unBufferSize > 0) pchValue[0] = '\0';
        return 1;
    }
    vr::DriverHandle_t GetDriverHandle(const char*) override { return 1; }
    bool IsEnabled(vr::DriverId_t) const override { return true; }
};

class MockResources final : public vr::IVRResources {
public:
    uint32_t LoadSharedResource(const char*, char*, uint32_t) override { return 0; }
    uint32_t GetResourceFullPath(const char*, const char*, char*, uint32_t) override { return 0; }
};

// Prevent MSVC from inlining or COMDAT-folding these virtual methods so MinHook detours clean unique x64 functions
class MockDriverInput final : public vr::IVRDriverInput {
public:
    uint64_t nextHandle = 500;
    std::unordered_map<vr::VRInputComponentHandle_t, float> receivedScalars;

    __declspec(noinline) vr::EVRInputError CreateBooleanComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t* pHandle) override {
        *pHandle = ++nextHandle;
        return vr::VRInputError_None;
    }
    __declspec(noinline) vr::EVRInputError UpdateBooleanComponent(vr::VRInputComponentHandle_t, bool, double) override {
        return vr::VRInputError_None;
    }
    __declspec(noinline) vr::EVRInputError CreateScalarComponent(
        vr::PropertyContainerHandle_t,
        const char* pchName,
        vr::VRInputComponentHandle_t* pHandle,
        vr::EVRScalarType,
        vr::EVRScalarUnits
    ) override {
        volatile size_t pad = pchName ? std::strlen(pchName) : 0;
        (void)pad;
        *pHandle = ++nextHandle;
        receivedScalars[*pHandle] = 0.0f;
        return vr::VRInputError_None;
    }
    __declspec(noinline) vr::EVRInputError UpdateScalarComponent(
        vr::VRInputComponentHandle_t ulComponent,
        float fNewValue,
        double fTimeOffset
    ) override {
        volatile double t = fTimeOffset;
        (void)t;
        receivedScalars[ulComponent] = fNewValue;
        return vr::VRInputError_None;
    }
    vr::EVRInputError CreateHapticComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError CreateSkeletonComponent(vr::PropertyContainerHandle_t, const char*, const char*, const char*, vr::EVRSkeletalTrackingLevel, const vr::VRBoneTransform_t*, uint32_t, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdateSkeletonComponent(vr::VRInputComponentHandle_t, vr::EVRSkeletalMotionRange, const vr::VRBoneTransform_t*, uint32_t) override { return vr::VRInputError_None; }
    vr::EVRInputError CreatePoseComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdatePoseComponent(vr::VRInputComponentHandle_t, const vr::HmdMatrix34_t*, double) override { return vr::VRInputError_None; }
    vr::EVRInputError CreateEyeTrackingComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdateEyeTrackingComponent(vr::VRInputComponentHandle_t, const vr::VREyeTrackingData_t*, double) override { return vr::VRInputError_None; }
};

// Mirrors vrserver.exe's CVRDriverInput_004 adapter delegating internally to CVRDriverInputLatest (IVRDriverInput_005)
class MockDriverInput004Adapter final : public vr::IVRDriverInput {
public:
    MockDriverInput* latest = nullptr;
    explicit MockDriverInput004Adapter(MockDriverInput* target) : latest(target) {}

    __declspec(noinline) vr::EVRInputError CreateBooleanComponent(vr::PropertyContainerHandle_t c, const char* n, vr::VRInputComponentHandle_t* h) override {
        return latest->CreateBooleanComponent(c, n, h);
    }
    __declspec(noinline) vr::EVRInputError UpdateBooleanComponent(vr::VRInputComponentHandle_t h, bool v, double t) override {
        return latest->UpdateBooleanComponent(h, v, t);
    }
    __declspec(noinline) vr::EVRInputError CreateScalarComponent(vr::PropertyContainerHandle_t c, const char* n, vr::VRInputComponentHandle_t* h, vr::EVRScalarType ty, vr::EVRScalarUnits u) override {
        volatile int marker = 4;
        (void)marker;
        return latest->CreateScalarComponent(c, n, h, ty, u);
    }
    __declspec(noinline) vr::EVRInputError UpdateScalarComponent(vr::VRInputComponentHandle_t h, float v, double t) override {
        volatile int marker = 40;
        (void)marker;
        return latest->UpdateScalarComponent(h, v, t);
    }
    vr::EVRInputError CreateHapticComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError CreateSkeletonComponent(vr::PropertyContainerHandle_t, const char*, const char*, const char*, vr::EVRSkeletalTrackingLevel, const vr::VRBoneTransform_t*, uint32_t, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdateSkeletonComponent(vr::VRInputComponentHandle_t, vr::EVRSkeletalMotionRange, const vr::VRBoneTransform_t*, uint32_t) override { return vr::VRInputError_None; }
    vr::EVRInputError CreatePoseComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdatePoseComponent(vr::VRInputComponentHandle_t, const vr::HmdMatrix34_t*, double) override { return vr::VRInputError_None; }
    vr::EVRInputError CreateEyeTrackingComponent(vr::PropertyContainerHandle_t, const char*, vr::VRInputComponentHandle_t*) override { return vr::VRInputError_None; }
    vr::EVRInputError UpdateEyeTrackingComponent(vr::VRInputComponentHandle_t, const vr::VREyeTrackingData_t*, double) override { return vr::VRInputError_None; }
};

class MockDriverContext final : public vr::IVRDriverContext {
public:
    MockDriverLog log;
    MockSettings settings;
    MockProperties props;
    MockServerDriverHost host;
    MockDriverManager mgr;
    MockResources res;
    MockDriverInput input005;
    MockDriverInput004Adapter input004{&input005};

    void* GetGenericInterface(const char* ver, vr::EVRInitError* peError) override {
        if (peError) *peError = vr::VRInitError_None;
        if (std::strcmp(ver, vr::IVRServerDriverHost_Version) == 0) return &host;
        if (std::strcmp(ver, vr::IVRSettings_Version) == 0) return &settings;
        if (std::strcmp(ver, vr::IVRProperties_Version) == 0) return &props;
        if (std::strcmp(ver, vr::IVRDriverLog_Version) == 0) return &log;
        if (std::strcmp(ver, vr::IVRDriverManager_Version) == 0) return &mgr;
        if (std::strcmp(ver, vr::IVRResources_Version) == 0) return &res;
        if (std::strcmp(ver, "IVRDriverInput_005") == 0) return &input005;
        if (std::strcmp(ver, "IVRDriverInput_004") == 0) return &input004;
        if (peError) *peError = vr::VRInitError_Init_InterfaceNotFound;
        return nullptr;
    }

    vr::DriverHandle_t GetDriverHandle() override { return 42; }
};

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: test_openvr_driver <path-to-driver-dll>\n";
        return 1;
    }

    HMODULE dll = LoadLibraryA(argv[1]);
    REQUIRE(dll != nullptr);

    auto factory = reinterpret_cast<HmdDriverFactoryFn>(GetProcAddress(dll, "HmdDriverFactory"));
    REQUIRE(factory != nullptr);

    int rc = -1;
    REQUIRE(factory("NonExistentInterface_999", &rc) == nullptr);
    REQUIRE(rc == vr::VRInitError_Init_InterfaceNotFound);

    auto* provider = static_cast<vr::IServerTrackedDeviceProvider*>(
        factory(vr::IServerTrackedDeviceProvider_Version, &rc)
    );
    REQUIRE(provider != nullptr);
    REQUIRE(rc == vr::VRInitError_None);

    // Initialize driver with our mock vrserver context -> installs real MinHook detours onto MockDriverInput!
    MockDriverContext ctx;
    const vr::PropertyContainerHandle_t leftContainer = 1001;
    const vr::PropertyContainerHandle_t rightContainer = 1002;
    ctx.props.serials[leftContainer] = "LHR-MOCK-LEFT";
    ctx.props.serials[rightContainer] = "LHR-MOCK-RIGHT";
    ctx.props.roles[leftContainer] = vr::TrackedControllerRole_LeftHand;
    ctx.props.roles[rightContainer] = vr::TrackedControllerRole_RightHand;

    REQUIRE(provider->Init(&ctx) == vr::VRInitError_None);

    // Simulate SteamVR 2.19.5's driver_oculus.dll calling IVRDriverInput_005 directly, AND an older driver calling IVRDriverInput_004 (which delegates to 005!)
    vr::IVRDriverInput* vrInput005 = &ctx.input005;
    vr::IVRDriverInput* vrInput004 = &ctx.input004;
    vr::VRInputComponentHandle_t lx = 0, ly = 0, rx = 0, ry = 0;
    REQUIRE(vrInput005->CreateScalarComponent(leftContainer, "/input/joystick/x", &lx, vr::VRScalarType_Absolute, vr::VRScalarUnits_NormalizedTwoSided) == vr::VRInputError_None);
    REQUIRE(vrInput005->CreateScalarComponent(leftContainer, "/input/joystick/y", &ly, vr::VRScalarType_Absolute, vr::VRScalarUnits_NormalizedTwoSided) == vr::VRInputError_None);
    REQUIRE(vrInput005->CreateScalarComponent(rightContainer, "/input/joystick/x", &rx, vr::VRScalarType_Absolute, vr::VRScalarUnits_NormalizedTwoSided) == vr::VRInputError_None);
    REQUIRE(vrInput005->CreateScalarComponent(rightContainer, "/input/joystick/y", &ry, vr::VRScalarType_Absolute, vr::VRScalarUnits_NormalizedTwoSided) == vr::VRInputError_None);

    // Publish Hip Locomotion ON, deltaYaw = -90 deg (Hip North, Head East), TargetHand = Left
    hiploco::SharedStateChannel shm;
    REQUIRE(shm.OpenOrCreate());
    hiploco::OpenXrLayerStatus inactiveXr{};
    shm.WriteOpenXrLayerStatus(inactiveXr);

    hiploco::AppStateSnapshot app{};
    app.enabled = 1;
    app.openvrDriverEnabled = 1;
    app.openxrLayerEnabled = 1;
    app.autoMuteOpenvrOnOpenxr = 1;
    app.trackerValid = 1;
    app.dashboardOpen = 0;
    app.targetHand = static_cast<uint32_t>(hiploco::TargetHand::Left);
    app.deltaYawRad = -hiploco::kPi * 0.5f;
    app.deadzone = 0.05f;
    app.heartbeatMs = GetTickCount64();
    std::strcpy(app.leftControllerSerial, "LHR-MOCK-LEFT");
    std::strcpy(app.rightControllerSerial, "LHR-MOCK-RIGHT");
    shm.WriteAppState(app);

    provider->RunFrame();

    // 1. Push real Left Controller stick Forward (0, +1) on IVRDriverInput_005 -> SteamVR MUST receive Left (-1, 0) with ZERO unbinding!
    REQUIRE(vrInput005->UpdateScalarComponent(lx, 0.0f, 0.0) == vr::VRInputError_None);
    REQUIRE(vrInput005->UpdateScalarComponent(ly, 1.0f, 0.0) == vr::VRInputError_None);
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], -1.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 0.0f));

    // 1b. Also test calling via delegating IVRDriverInput_004 -> MUST rotate ONCE (-1, 0), NEVER twice!
    REQUIRE(vrInput004->UpdateScalarComponent(lx, 0.0f, 0.0) == vr::VRInputError_None);
    REQUIRE(vrInput004->UpdateScalarComponent(ly, 1.0f, 0.0) == vr::VRInputError_None);
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], -1.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 0.0f));

    // 2. Push Right Controller stick (0.4, -0.6) -> MUST pass through completely untouched!
    REQUIRE(vrInput005->UpdateScalarComponent(rx, 0.4f, 0.0) == vr::VRInputError_None);
    REQUIRE(vrInput005->UpdateScalarComponent(ry, -0.6f, 0.0) == vr::VRInputError_None);
    REQUIRE(Approx(ctx.input005.receivedScalars[rx], 0.4f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ry], -0.6f));

    // 3. Hold Left stick completely still while head turns to deltaYaw = +90 deg -> RunFrame() MUST rotate held stick to (+1, 0)!
    app.deltaYawRad = +hiploco::kPi * 0.5f;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    provider->RunFrame();
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], +1.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 0.0f));

    // 4. Open SteamVR Dashboard (dashboardOpen = 1) -> MUST immediately restore raw unrotated stick (0, +1)!
    app.dashboardOpen = 1;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    provider->RunFrame();
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], 0.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 1.0f));

    // 5. Close Dashboard, verify redirection resumes, then flip Hip Locomotion Toggle OFF (enabled = 0) -> MUST restore raw (0, +1)!
    app.dashboardOpen = 0;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    provider->RunFrame();
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], +1.0f));

    app.enabled = 0;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    provider->RunFrame();
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], 0.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 1.0f));

    // 6. Re-enable, simulate active OpenXR game -> OpenVR driver MUST auto-mute so there is zero double rotation!
    app.enabled = 1;
    app.heartbeatMs = GetTickCount64();
    shm.WriteAppState(app);
    hiploco::OpenXrLayerStatus activeXr{};
    activeXr.active = 1;
    activeXr.heartbeatMs = GetTickCount64();
    shm.WriteOpenXrLayerStatus(activeXr);
    provider->RunFrame();
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], 0.0f));
    REQUIRE(Approx(ctx.input005.receivedScalars[ly], 1.0f));

    hiploco::OpenVrDriverStatus drvStatus{};
    REQUIRE(shm.ReadOpenVrDriverStatus(drvStatus));
    REQUIRE(drvStatus.hooksInstalled == 1);
    REQUIRE(drvStatus.trackedStickCount == 2);
    REQUIRE(drvStatus.outputMutedByOpenXr == 1);
    REQUIRE(drvStatus.redirectCount >= 1);

    // 7. Cleanup removes MinHook detours cleanly; subsequent raw calls pass straight through
    provider->Cleanup();
    REQUIRE(vrInput005->UpdateScalarComponent(lx, 0.25f, 0.0) == vr::VRInputError_None);
    REQUIRE(Approx(ctx.input005.receivedScalars[lx], 0.25f));

    FreeLibrary(dll);
    std::cout << "[PASS] OpenVR zero-unbinding IVRDriverInput MinHook integration test passed!\n";
    return 0;
}
