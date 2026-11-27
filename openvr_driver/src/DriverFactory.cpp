#include <cstring>
#include <memory>

#include <openvr_driver.h>

#include "HipLocoDriver.hpp"

#if defined(_WIN32)
#define HIPLOCO_DRIVER_EXPORT extern "C" __declspec(dllexport)
#else
#define HIPLOCO_DRIVER_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
std::shared_ptr<hiploco::driver::HipLocoDriver> g_driver;
}

HIPLOCO_DRIVER_EXPORT void* HmdDriverFactory(const char* pInterfaceName, int* pReturnCode) {
    if (pInterfaceName && std::strcmp(pInterfaceName, vr::IServerTrackedDeviceProvider_Version) == 0) {
        if (!g_driver) {
            g_driver = std::make_shared<hiploco::driver::HipLocoDriver>();
        }
        if (pReturnCode) {
            *pReturnCode = vr::VRInitError_None;
        }
        return g_driver.get();
    }

    if (pReturnCode) {
        *pReturnCode = vr::VRInitError_Init_InterfaceNotFound;
    }
    return nullptr;
}
