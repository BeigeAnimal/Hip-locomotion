#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "hiploco/Config.hpp"
#include "hiploco/Math.hpp"
#include "hiploco/SharedState.hpp"
#include "hiploco/TrackerRoles.hpp"

#define REQUIRE(cond) do { if (!(cond)) { std::cerr << "FAILED at " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; std::exit(1); } } while (0)

using namespace hiploco;

namespace {

bool Approx(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

// Right-handed rotation around Y (yaw, counter-clockwise when looking down +Y -> -yaw is clockwise from North to East)
Mat3 RotY(float ccwRad) {
    const float c = std::cos(ccwRad);
    const float s = std::sin(ccwRad);
    Mat3 m;
    m.m[0][0] = c;  m.m[0][1] = 0; m.m[0][2] = s;
    m.m[1][0] = 0;  m.m[1][1] = 1; m.m[1][2] = 0;
    m.m[2][0] = -s; m.m[2][1] = 0; m.m[2][2] = c;
    return m;
}

Mat3 RotX(float rad) {
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    Mat3 m;
    m.m[0][0] = 1; m.m[0][1] = 0;  m.m[0][2] = 0;
    m.m[1][0] = 0; m.m[1][1] = c;  m.m[1][2] = -s;
    m.m[2][0] = 0; m.m[2][1] = s;  m.m[2][2] = c;
    return m;
}

Mat3 RotZ(float rad) {
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    Mat3 m;
    m.m[0][0] = c; m.m[0][1] = -s; m.m[0][2] = 0;
    m.m[1][0] = s; m.m[1][1] = c;  m.m[1][2] = 0;
    m.m[2][0] = 0; m.m[2][1] = 0;  m.m[2][2] = 1;
    return m;
}

Mat3 MulMat(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
        }
    }
    return r;
}

void TestStickRotationSignConventions() {
    // Scenario 1: Hip faces North (0), Head faces East (+90 deg) => deltaYaw = -90 deg
    // Pushing stick forward (0, +1) should output Left (-1, 0) relative to Head => walks North!
    {
        const Vec2 out = RotateStickVector(0.0f, 1.0f, -kPi * 0.5f);
        REQUIRE(Approx(out.x, -1.0f) && Approx(out.y, 0.0f));
    }
    // Scenario 2: Hip faces East (+90 deg), Head faces North (0) => deltaYaw = +90 deg
    // Pushing stick forward (0, +1) should output Right (+1, 0) relative to Head => walks East!
    {
        const Vec2 out = RotateStickVector(0.0f, 1.0f, +kPi * 0.5f);
        REQUIRE(Approx(out.x, 1.0f) && Approx(out.y, 0.0f));
    }
    // Scenario 3: Hip North, Head East (delta = -90 deg), strafing Right (+1, 0) => Forward (0, +1)
    {
        const Vec2 out = RotateStickVector(1.0f, 0.0f, -kPi * 0.5f);
        REQUIRE(Approx(out.x, 0.0f) && Approx(out.y, 1.0f));
    }
    // Scenario 4: Aligned (delta = 0) => unchanged
    {
        const Vec2 out = RotateStickVector(0.6f, -0.8f, 0.0f);
        REQUIRE(Approx(out.x, 0.6f) && Approx(out.y, -0.8f));
    }
}

void TestArbitraryMountingAndNoGimbalLock() {
    const Mat3 hmdNorth = RotY(0.0f);

    // Mount 1: Tracker pointing straight UP (pitch +90 deg, classic horizontal belt / pocket failure case!)
    const Mat3 mountFlatUp = RotX(kPi * 0.5f);
    // Mount 2: Tracker strapped sideways on left hip, tilted 37 deg, rolled 120 deg
    const Mat3 mountWild = MulMat(RotY(1.23f), MulMat(RotX(-0.65f), RotZ(2.1f)));

    for (const Mat3& mount : {mountFlatUp, mountWild}) {
        HipCalibration cal;
        cal.Calibrate(hmdNorth, mount);
        REQUIRE(cal.valid);

        // Immediately after calibration, hip yaw must be 0 (North)
        REQUIRE(Approx(cal.ComputeHipYaw(mount), 0.0f, 1e-3f));

        // Turn hips 90 deg clockwise toward East (RotY(-pi/2) around +Y rotates -Z toward +X)
        const Mat3 turnedEast = MulMat(RotY(-kPi * 0.5f), mount);
        REQUIRE(Approx(cal.ComputeHipYaw(turnedEast), +kPi * 0.5f, 1e-3f));

        // Now bend forward 85 degrees (crouching/tying shoes) while facing East!
        // Pitch forward around East's right axis (+Z) -> RotZ(-85 deg) in world space!
        const Mat3 bentForward = MulMat(RotZ(-85.0f * kDegToRad), turnedEast);
        REQUIRE(Approx(cal.ComputeHipYaw(bentForward), +kPi * 0.5f, 5e-3f));

        // Lean sideways 80 degrees while facing North (roll around -Z -> RotZ(80 deg))
        const Mat3 leanedSideways = MulMat(RotZ(80.0f * kDegToRad), mount);
        REQUIRE(Approx(cal.ComputeHipYaw(leanedSideways), 0.0f, 5e-3f));
    }
}

void TestAngleWrappingAndSmoothing() {
    // Crossing +/-180 degree boundary smoothly
    const float current = 175.0f * kDegToRad;
    const float target = -175.0f * kDegToRad;
    const float delta = AngleDelta(target, current);
    REQUIRE(Approx(delta, 10.0f * kDegToRad, 1e-3f));

    const float mid = SmoothAngle(current, target, 0.5f);
    REQUIRE(Approx(mid, 180.0f * kDegToRad, 1e-3f) || Approx(mid, -180.0f * kDegToRad, 1e-3f));
}

void TestTrackerRoleParsing() {
    REQUIRE(ParseTrackerRole("TrackerRole_Waist") == TrackerRole::Waist);
    REQUIRE(ParseTrackerRole("vive_tracker_waist") == TrackerRole::Waist);
    REQUIRE(ParseTrackerRole("/user/vive_tracker_htcx/role/chest") == TrackerRole::Chest);
    REQUIRE(ParseTrackerRole("TrackerRole_LeftFoot") == TrackerRole::LeftFoot);
    REQUIRE(ParseTrackerRole("vive_tracker_right_knee") == TrackerRole::RightKnee);
    REQUIRE(ParseTrackerRole("TrackerRole_LeftElbow") == TrackerRole::LeftElbow);
    REQUIRE(ParseTrackerRole("TrackerRole_RightShoulder") == TrackerRole::RightShoulder);
    REQUIRE(ParseTrackerRole("vive_tracker_handed") == TrackerRole::Handheld);
    REQUIRE(ParseTrackerRole("vive_tracker") == TrackerRole::None);
    REQUIRE(ParseTrackerRole("") == TrackerRole::None);

    const auto waistVis = GetTrackerRoleVisual(TrackerRole::Waist);
    REQUIRE(std::string(waistVis.openxrRolePath) == "/user/vive_tracker_htcx/role/waist");
    REQUIRE(waistVis.onBodyDiagram);
}

void TestSharedStateAndConfig() {
    const wchar_t* testMemName = L"Local\\HipLocomotionVR_UnitTest_Shm";
    SharedStateChannel writer;
    SharedStateChannel reader;
    REQUIRE(writer.OpenOrCreate(testMemName));
    REQUIRE(reader.OpenOrCreate(testMemName));

    AppStateSnapshot in{};
    in.enabled = 1;
    in.dashboardOpen = 0;
    in.deltaYawRad = -0.75f;
    in.heartbeatMs = GetTickCount64();
    std::strcpy(in.selectedTrackerSerial, "LHR-TEST-123");
    std::strcpy(in.leftControllerSerial, "LHR-LEFT-001");
    writer.WriteAppState(in);

    AppStateSnapshot out{};
    REQUIRE(reader.ReadAppState(out));
    REQUIRE(out.enabled == 1);
    REQUIRE(out.dashboardOpen == 0);
    REQUIRE(Approx(out.deltaYawRad, -0.75f));
    REQUIRE(std::string(out.selectedTrackerSerial) == "LHR-TEST-123");
    REQUIRE(std::string(out.leftControllerSerial) == "LHR-LEFT-001");
    REQUIRE(SharedStateChannel::IsFresh(out.heartbeatMs));

    // Config JSON round-trip
    const auto tmpCfg = std::filesystem::temp_directory_path() / "hiploco_test_config.json";
    AppConfig c1{};
    c1.selectedTrackerSerial = "LHR-WAIST-999";
    c1.targetHand = TargetHand::Right;
    c1.recalibrateTimerSec = 3.0f;
    c1.manualYawOffsetDeg = 12.5f;
    c1.yawSmoothing = 0.33f;
    c1.hasSavedCalibration = true;
    c1.calibratedTrackerSerial = "LHR-WAIST-999";
    c1.calibratedLocalForward = {0.0f, 1.0f, 0.0f};
    c1.calibratedLocalRight = {1.0f, 0.0f, 0.0f};
    REQUIRE(SaveConfig(c1, tmpCfg));

    AppConfig c2{};
    REQUIRE(LoadConfig(c2, tmpCfg));
    REQUIRE(c2.selectedTrackerSerial == "LHR-WAIST-999");
    REQUIRE(c2.targetHand == TargetHand::Right);
    REQUIRE(Approx(c2.recalibrateTimerSec, 3.0f));
    REQUIRE(Approx(c2.manualYawOffsetDeg, 12.5f));
    REQUIRE(Approx(c2.yawSmoothing, 0.33f));
    REQUIRE(c2.hasSavedCalibration);
    REQUIRE(Approx(c2.calibratedLocalForward.y, 1.0f));
    std::filesystem::remove(tmpCfg);
}

} // namespace

int main() {
    TestStickRotationSignConventions();
    TestArbitraryMountingAndNoGimbalLock();
    TestAngleWrappingAndSmoothing();
    TestTrackerRoleParsing();
    TestSharedStateAndConfig();
    std::cout << "[PASS] All core math, tracker role, IPC, and config tests passed!\n";
    return 0;
}
