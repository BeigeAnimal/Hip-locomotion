#pragma once

#include <cstdint>

#include <openvr_driver.h>

#include "hiploco/SharedState.hpp"

namespace hiploco::driver {

class HipLocoDriver final : public vr::IServerTrackedDeviceProvider {
public:
    HipLocoDriver() = default;
    virtual ~HipLocoDriver() = default;

    // vr::IServerTrackedDeviceProvider
    vr::EVRInitError Init(vr::IVRDriverContext* pDriverContext) override;
    void Cleanup() override;
    const char* const* GetInterfaceVersions() override { return vr::k_InterfaceVersions; }
    void RunFrame() override;
    bool ShouldBlockStandbyMode() override { return false; }
    void EnterStandby() override {}
    void LeaveStandby() override {}

private:
    SharedStateChannel sharedState_;
    uint64_t frameCount_ = 0;
};

} // namespace hiploco::driver
