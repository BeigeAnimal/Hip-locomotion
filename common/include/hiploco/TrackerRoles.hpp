#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace hiploco {

enum class TrackerRole {
    None = 0,
    Waist,
    Chest,
    LeftFoot,
    RightFoot,
    LeftKnee,
    RightKnee,
    LeftElbow,
    RightElbow,
    LeftShoulder,
    RightShoulder,
    LeftWrist,
    RightWrist,
    LeftAnkle,
    RightAnkle,
    Handheld,
    Camera,
    Keyboard,
    Treadmill,
    Other
};

struct TrackerRoleVisual {
    TrackerRole role = TrackerRole::None;
    const char* canonicalKey = "TrackerRole_None";
    const char* displayName = "Unassigned";
    const char* shortBadge = "NONE";
    const char* openxrRolePath = "";
    // Normalized (x, y) coordinates on the front-facing human body silhouette [0..1]
    // x = 0.5 is centerline; viewer's left is user's right (mirror view) or user's left.
    // Using anatomical mirror view (facing user): user's left is on right side of diagram (x > 0.5)
    // wait: standard VR FBT diagrams (SteamVR / SlimeVR / VRChat) place Left on viewer's left for intuitive L/R reading!
    float bodyX = 0.50f;
    float bodyY = 0.50f;
    bool onBodyDiagram = false;
};

inline std::string ToLowerCopy(std::string_view input) {
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

// Resolves a TrackerRole from any SteamVR source string:
// - steamvr.vrsettings "trackers" value (e.g., "TrackerRole_Waist", "TrackerRole_LeftFoot")
// - Prop_ControllerType_String (e.g., "vive_tracker_waist", "vive_tracker_chest", "vive_tracker_handed")
// - OpenXR XR_HTCX_vive_tracker_interaction role path (e.g., "/user/vive_tracker_htcx/role/waist")
// - SlimeVR / Standable / AprilTag / owoTrack descriptive strings
inline TrackerRole ParseTrackerRole(std::string_view raw) {
    if (raw.empty()) {
        return TrackerRole::None;
    }
    const std::string s = ToLowerCopy(raw);

    auto has = [&](std::string_view sub) {
        return s.find(sub) != std::string::npos;
    };

    if (has("waist") || has("hip") || has("pelvis")) {
        return TrackerRole::Waist;
    }
    if (has("chest") || has("torso") || has("spine")) {
        return TrackerRole::Chest;
    }
    if (has("left_foot") || has("leftfoot")) {
        return TrackerRole::LeftFoot;
    }
    if (has("right_foot") || has("rightfoot")) {
        return TrackerRole::RightFoot;
    }
    if (has("left_knee") || has("leftknee")) {
        return TrackerRole::LeftKnee;
    }
    if (has("right_knee") || has("rightknee")) {
        return TrackerRole::RightKnee;
    }
    if (has("left_elbow") || has("leftelbow")) {
        return TrackerRole::LeftElbow;
    }
    if (has("right_elbow") || has("rightelbow")) {
        return TrackerRole::RightElbow;
    }
    if (has("left_shoulder") || has("leftshoulder")) {
        return TrackerRole::LeftShoulder;
    }
    if (has("right_shoulder") || has("rightshoulder")) {
        return TrackerRole::RightShoulder;
    }
    if (has("left_wrist") || has("leftwrist")) {
        return TrackerRole::LeftWrist;
    }
    if (has("right_wrist") || has("rightwrist")) {
        return TrackerRole::RightWrist;
    }
    if (has("left_ankle") || has("leftankle")) {
        return TrackerRole::LeftAnkle;
    }
    if (has("right_ankle") || has("rightankle")) {
        return TrackerRole::RightAnkle;
    }
    if (has("handed") || has("handheld") || has("held_in_hand")) {
        return TrackerRole::Handheld;
    }
    if (has("camera")) {
        return TrackerRole::Camera;
    }
    if (has("keyboard")) {
        return TrackerRole::Keyboard;
    }
    if (has("treadmill")) {
        return TrackerRole::Treadmill;
    }
    if (has("disabled") || has("none") || s == "vive_tracker" || s == "generic") {
        return TrackerRole::None;
    }
    if (has("trackerrole_")) {
        return TrackerRole::Other;
    }
    return TrackerRole::None;
}

inline TrackerRoleVisual GetTrackerRoleVisual(TrackerRole role) {
    switch (role) {
        case TrackerRole::Waist:
            return {role, "TrackerRole_Waist", "Waist / Hip", "WAIST", "/user/vive_tracker_htcx/role/waist", 0.50f, 0.47f, true};
        case TrackerRole::Chest:
            return {role, "TrackerRole_Chest", "Chest", "CHEST", "/user/vive_tracker_htcx/role/chest", 0.50f, 0.30f, true};
        case TrackerRole::LeftShoulder:
            return {role, "TrackerRole_LeftShoulder", "Left Shoulder", "L-SHLDR", "/user/vive_tracker_htcx/role/left_shoulder", 0.33f, 0.24f, true};
        case TrackerRole::RightShoulder:
            return {role, "TrackerRole_RightShoulder", "Right Shoulder", "R-SHLDR", "/user/vive_tracker_htcx/role/right_shoulder", 0.67f, 0.24f, true};
        case TrackerRole::LeftElbow:
            return {role, "TrackerRole_LeftElbow", "Left Elbow", "L-ELBOW", "/user/vive_tracker_htcx/role/left_elbow", 0.24f, 0.39f, true};
        case TrackerRole::RightElbow:
            return {role, "TrackerRole_RightElbow", "Right Elbow", "R-ELBOW", "/user/vive_tracker_htcx/role/right_elbow", 0.76f, 0.39f, true};
        case TrackerRole::LeftWrist:
            return {role, "TrackerRole_LeftWrist", "Left Wrist", "L-WRIST", "/user/vive_tracker_htcx/role/left_wrist", 0.19f, 0.52f, true};
        case TrackerRole::RightWrist:
            return {role, "TrackerRole_RightWrist", "Right Wrist", "R-WRIST", "/user/vive_tracker_htcx/role/right_wrist", 0.81f, 0.52f, true};
        case TrackerRole::LeftKnee:
            return {role, "TrackerRole_LeftKnee", "Left Knee", "L-KNEE", "/user/vive_tracker_htcx/role/left_knee", 0.41f, 0.69f, true};
        case TrackerRole::RightKnee:
            return {role, "TrackerRole_RightKnee", "Right Knee", "R-KNEE", "/user/vive_tracker_htcx/role/right_knee", 0.59f, 0.69f, true};
        case TrackerRole::LeftAnkle:
            return {role, "TrackerRole_LeftAnkle", "Left Ankle", "L-ANKLE", "/user/vive_tracker_htcx/role/left_ankle", 0.40f, 0.83f, true};
        case TrackerRole::RightAnkle:
            return {role, "TrackerRole_RightAnkle", "Right Ankle", "R-ANKLE", "/user/vive_tracker_htcx/role/right_ankle", 0.60f, 0.83f, true};
        case TrackerRole::LeftFoot:
            return {role, "TrackerRole_LeftFoot", "Left Foot", "L-FOOT", "/user/vive_tracker_htcx/role/left_foot", 0.39f, 0.91f, true};
        case TrackerRole::RightFoot:
            return {role, "TrackerRole_RightFoot", "Right Foot", "R-FOOT", "/user/vive_tracker_htcx/role/right_foot", 0.61f, 0.91f, true};
        case TrackerRole::Handheld:
            return {role, "TrackerRole_Handed", "Held in Hand", "HAND", "/user/vive_tracker_htcx/role/handheld_object", 0.16f, 0.56f, false};
        case TrackerRole::Camera:
            return {role, "TrackerRole_Camera", "Camera", "CAM", "/user/vive_tracker_htcx/role/camera", 0.84f, 0.16f, false};
        case TrackerRole::Keyboard:
            return {role, "TrackerRole_Keyboard", "Keyboard", "KEYBD", "/user/vive_tracker_htcx/role/keyboard", 0.84f, 0.56f, false};
        case TrackerRole::Treadmill:
            return {role, "TrackerRole_Treadmill", "Treadmill", "TREAD", "", 0.50f, 0.95f, false};
        case TrackerRole::Other:
            return {role, "TrackerRole_Other", "Custom Role", "ROLE", "", 0.50f, 0.50f, false};
        case TrackerRole::None:
        default:
            return {TrackerRole::None, "TrackerRole_None", "No Role Assigned", "NO ROLE", "", 0.50f, 0.50f, false};
    }
}

} // namespace hiploco
