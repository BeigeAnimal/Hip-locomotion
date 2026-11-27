#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hiploco {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Row-major 3x3 rotation matrix: m[row][col], where columns are local +X, +Y, +Z in world space.
// Matches OpenVR HmdMatrix34_t upper-left 3x3 and OpenXR right-handed coordinates (+X right, +Y up, -Z forward).
struct Mat3 {
    float m[3][3] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}
    };
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 operator-(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vec3 operator*(const Vec3& v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

inline float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float LengthSq(const Vec3& v) {
    return Dot(v, v);
}

inline float Length(const Vec3& v) {
    return std::sqrt(LengthSq(v));
}

inline Vec3 Normalize(const Vec3& v, const Vec3& fallback = {0.0f, 0.0f, -1.0f}) {
    const float len = Length(v);
    if (len < 1e-6f) {
        return fallback;
    }
    return {v.x / len, v.y / len, v.z / len};
}

inline Vec3 Mul(const Mat3& r, const Vec3& v) {
    return {
        r.m[0][0] * v.x + r.m[0][1] * v.y + r.m[0][2] * v.z,
        r.m[1][0] * v.x + r.m[1][1] * v.y + r.m[1][2] * v.z,
        r.m[2][0] * v.x + r.m[2][1] * v.y + r.m[2][2] * v.z
    };
}

inline Vec3 MulTranspose(const Mat3& r, const Vec3& v) {
    return {
        r.m[0][0] * v.x + r.m[1][0] * v.y + r.m[2][0] * v.z,
        r.m[0][1] * v.x + r.m[1][1] * v.y + r.m[2][1] * v.z,
        r.m[0][2] * v.x + r.m[1][2] * v.y + r.m[2][2] * v.z
    };
}

inline Mat3 QuatToMat3(const Quat& qIn) {
    const float norm = std::sqrt(qIn.w * qIn.w + qIn.x * qIn.x + qIn.y * qIn.y + qIn.z * qIn.z);
    Quat q = norm > 1e-6f ? Quat{qIn.w / norm, qIn.x / norm, qIn.y / norm, qIn.z / norm} : Quat{};

    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;

    Mat3 r;
    r.m[0][0] = 1.0f - 2.0f * (yy + zz);
    r.m[0][1] = 2.0f * (xy - wz);
    r.m[0][2] = 2.0f * (xz + wy);

    r.m[1][0] = 2.0f * (xy + wz);
    r.m[1][1] = 1.0f - 2.0f * (xx + zz);
    r.m[1][2] = 2.0f * (yz - wx);

    r.m[2][0] = 2.0f * (xz - wy);
    r.m[2][1] = 2.0f * (yz + wx);
    r.m[2][2] = 1.0f - 2.0f * (xx + yy);
    return r;
}

inline Mat3 FromRowMajor34(const float m34[3][4]) {
    Mat3 r;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            r.m[row][col] = m34[row][col];
        }
    }
    return r;
}

// Wrap angle to (-pi, pi]
inline float WrapAngle(float rad) {
    while (rad > kPi) {
        rad -= kTwoPi;
    }
    while (rad <= -kPi) {
        rad += kTwoPi;
    }
    return rad;
}

// Shortest angular difference (target - current) in (-pi, pi]
inline float AngleDelta(float targetRad, float currentRad) {
    return WrapAngle(targetRad - currentRad);
}

// Exponential smoothing on circular angle. smoothing in [0, 0.98], 0 = no smoothing (instant).
inline float SmoothAngle(float currentRad, float targetRad, float smoothing) {
    const float alpha = std::clamp(1.0f - smoothing, 0.02f, 1.0f);
    return WrapAngle(currentRad + AngleDelta(targetRad, currentRad) * alpha);
}

// Extract horizontal forward vector on the XZ plane from a standard VR device (-Z forward, +Y up, +X right).
// Handles looking straight up or straight down without losing horizontal heading.
inline Vec3 ExtractHorizontalForward(const Mat3& rot) {
    // Device -Z axis in world space
    Vec3 fwd = {-rot.m[0][2], 0.0f, -rot.m[2][2]};
    // Device +X (right) axis in world space -> WorldUp x Right = (rz, 0, -rx)
    Vec3 rightHorizForward = {rot.m[2][0], 0.0f, -rot.m[0][0]};

    const float fwdLenSq = LengthSq(fwd);
    const float rightLenSq = LengthSq(rightHorizForward);

    Vec3 combined;
    if (Dot(fwd, rightHorizForward) >= 0.0f) {
        combined = fwd + rightHorizForward;
    } else {
        combined = (fwdLenSq >= rightLenSq) ? fwd : rightHorizForward;
    }

    return Normalize(combined, {0.0f, 0.0f, -1.0f});
}

// Clockwise yaw in radians from North (-Z) toward East (+X):
// North (0,0,-1) -> 0, East (+1,0,0) -> +pi/2, West (-1,0,0) -> -pi/2, South (0,0,+1) -> pi
inline float HorizontalForwardToYaw(const Vec3& fwd) {
    return std::atan2(fwd.x, -fwd.z);
}

inline float ExtractDeviceYaw(const Mat3& rot) {
    return HorizontalForwardToYaw(ExtractHorizontalForward(rot));
}

// Stores tracker-local forward and right vectors captured when user stands straight facing reference forward.
// Eliminates gimbal lock regardless of tracker mounting orientation (front, side, back, tilted, flat, pocket)
// and stays accurate while crouching, leaning, or bending forward.
struct HipCalibration {
    Vec3 localForward = {0.0f, 0.0f, -1.0f};
    Vec3 localRight = {1.0f, 0.0f, 0.0f};
    bool valid = false;

    void Calibrate(const Mat3& referenceRot, const Mat3& trackerRot) {
        const Vec3 refFwd = ExtractHorizontalForward(referenceRot);
        // Right = refFwd x WorldUp(0,1,0) = (-refFwd.z, 0, refFwd.x)
        const Vec3 refRight = Normalize({-refFwd.z, 0.0f, refFwd.x}, {1.0f, 0.0f, 0.0f});

        localForward = Normalize(MulTranspose(trackerRot, refFwd), {0.0f, 0.0f, -1.0f});
        localRight = Normalize(MulTranspose(trackerRot, refRight), {1.0f, 0.0f, 0.0f});
        valid = true;
    }

    // Extract current world-space horizontal forward vector of the calibrated hip tracker.
    Vec3 ComputeHipForward(const Mat3& trackerRot) const {
        const Vec3 wFwd = Mul(trackerRot, localForward);
        const Vec3 wRight = Mul(trackerRot, localRight);

        // Candidate 1: direct horizontal projection of calibrated forward axis
        const Vec3 f1 = {wFwd.x, 0.0f, wFwd.z};
        // Candidate 2: WorldUp(0,1,0) x wRight = (wRight.z, 0, -wRight.x)
        // Remains full length when bending/crouching forward 90 degrees!
        const Vec3 f2 = {wRight.z, 0.0f, -wRight.x};

        const float lenSq1 = LengthSq(f1);
        const float lenSq2 = LengthSq(f2);

        Vec3 combined;
        if (Dot(f1, f2) >= 0.0f) {
            combined = f1 + f2;
        } else {
            combined = (lenSq1 >= lenSq2) ? f1 : f2;
        }
        return Normalize(combined, {0.0f, 0.0f, -1.0f});
    }

    float ComputeHipYaw(const Mat3& trackerRot) const {
        return HorizontalForwardToYaw(ComputeHipForward(trackerRot));
    }
};

// Rotate 2D thumbstick vector (x=right, y=forward) by deltaYawRad = WrapAngle(hipYaw - refYaw).
// Example: Hips face North (0), Head faces East (+90 deg) => deltaYaw = -90 deg.
// Pushing stick forward (0, +1) outputs (-1, 0) = Left relative to Head => walks North (hip forward).
inline Vec2 RotateStickVector(float x, float y, float deltaYawRad) {
    const float c = std::cos(deltaYawRad);
    const float s = std::sin(deltaYawRad);
    Vec2 out{
        x * c + y * s,
        -x * s + y * c
    };
    // Preserve unit circle / clamp numeric overshoot while keeping diagonal magnitude intact
    const float rawMag = std::hypot(x, y);
    const float outMag = std::hypot(out.x, out.y);
    if (outMag > 1.0f && rawMag <= 1.0f) {
        out.x /= outMag;
        out.y /= outMag;
    }
    out.x = std::clamp(out.x, -1.0f, 1.0f);
    out.y = std::clamp(out.y, -1.0f, 1.0f);
    return out;
}

inline Vec2 ApplyRadialDeadzone(float x, float y, float deadzone) {
    if (deadzone <= 0.0f) {
        return {x, y};
    }
    const float mag = std::hypot(x, y);
    if (mag <= deadzone) {
        return {0.0f, 0.0f};
    }
    return {x, y};
}

} // namespace hiploco
