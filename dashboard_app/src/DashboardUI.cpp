#include "DashboardUI.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include <imgui.h>
#include <nlohmann/json.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>

namespace hiploco::app {

namespace {

ImVec4 RoleAccentColor(TrackerRole role) {
    switch (role) {
        case TrackerRole::Waist:         return ImVec4(0.13f, 0.83f, 0.93f, 1.0f); // Cyan
        case TrackerRole::Chest:         return ImVec4(0.20f, 0.83f, 0.60f, 1.0f); // Emerald
        case TrackerRole::LeftFoot:
        case TrackerRole::RightFoot:     return ImVec4(0.51f, 0.55f, 0.97f, 1.0f); // Indigo
        case TrackerRole::LeftKnee:
        case TrackerRole::RightKnee:     return ImVec4(0.65f, 0.55f, 0.98f, 1.0f); // Violet
        case TrackerRole::LeftElbow:
        case TrackerRole::RightElbow:
        case TrackerRole::LeftShoulder:
        case TrackerRole::RightShoulder: return ImVec4(0.98f, 0.75f, 0.14f, 1.0f); // Amber
        case TrackerRole::LeftWrist:
        case TrackerRole::RightWrist:
        case TrackerRole::LeftAnkle:
        case TrackerRole::RightAnkle:    return ImVec4(0.38f, 0.65f, 0.98f, 1.0f); // Sky
        case TrackerRole::Handheld:
        case TrackerRole::Camera:
        case TrackerRole::Keyboard:      return ImVec4(0.96f, 0.45f, 0.71f, 1.0f); // Pink
        case TrackerRole::None:
        default:                         return ImVec4(0.58f, 0.64f, 0.72f, 1.0f); // Slate
    }
}

ImU32 ToU32(const ImVec4& c, float alphaMul = 1.0f) {
    return IM_COL32(
        static_cast<int>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c.w * alphaMul, 0.0f, 1.0f) * 255.0f)
    );
}

std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), len, nullptr, nullptr);
    return out;
}

bool CheckOpenXrLayerRegistry(HKEY rootKey, std::string& outPath) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(rootKey, L"SOFTWARE\\Khronos\\OpenXR\\1\\ApiLayers\\Implicit", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }

    bool found = false;
    DWORD index = 0;
    wchar_t valueName[512];
    DWORD valueNameLen = 512;
    DWORD type = 0;
    DWORD data = 0;
    DWORD dataSize = sizeof(data);

    while (RegEnumValueW(hKey, index++, valueName, &valueNameLen, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &dataSize) == ERROR_SUCCESS) {
        const std::string s = WideToUtf8(std::wstring(valueName, valueNameLen));
        if (s.find("XR_APILAYER_HIPLOCOMOTION_redirect.json") != std::string::npos && data == 0) {
            outPath = s;
            found = true;
            break;
        }
        valueNameLen = 512;
        dataSize = sizeof(data);
    }

    RegCloseKey(hKey);
    return found;
}

bool CheckOpenVrDriverRegistered(std::string& outPath) {
    PWSTR localAppData = nullptr;
    if (!SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) || !localAppData) {
        return false;
    }
    std::filesystem::path vrPathFile = std::filesystem::path(localAppData) / "openvr" / "openvrpaths.vrpath";
    CoTaskMemFree(localAppData);

    try {
        if (!std::filesystem::exists(vrPathFile)) {
            return false;
        }
        std::ifstream f(vrPathFile);
        nlohmann::json j;
        f >> j;
        if (j.contains("external_drivers") && j["external_drivers"].is_array()) {
            for (const auto& entry : j["external_drivers"]) {
                if (entry.is_string()) {
                    const std::string p = entry.get<std::string>();
                    std::string lower = ToLowerCopy(p);
                    if (lower.find("hiplocomotion") != std::string::npos) {
                        outPath = p;
                        return true;
                    }
                }
            }
        }
    } catch (...) {
    }
    return false;
}

void DrawStatusPill(const char* label, const char* value, const ImVec4& color) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    char text[160];
    std::snprintf(text, sizeof(text), "%s: %s", label, value);
    const ImVec2 textSz = ImGui::CalcTextSize(text);
    const float padX = 11.0f;
    const float padY = 5.0f;
    const float dotR = 4.5f;
    const ImVec2 pillSize(textSz.x + padX * 2.0f + 14.0f, textSz.y + padY * 2.0f);

    dl->AddRectFilled(pos, ImVec2(pos.x + pillSize.x, pos.y + pillSize.y), ToU32(color, 0.16f), 14.0f);
    dl->AddRect(pos, ImVec2(pos.x + pillSize.x, pos.y + pillSize.y), ToU32(color, 0.55f), 14.0f, 0, 1.2f);
    dl->AddCircleFilled(ImVec2(pos.x + padX + dotR, pos.y + pillSize.y * 0.5f), dotR, ToU32(color));
    dl->AddText(ImVec2(pos.x + padX + 14.0f, pos.y + padY), IM_COL32(236, 245, 255, 255), text);

    ImGui::Dummy(pillSize);
}

void TextDisabledWrapped(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

// Large VR-friendly sliding toggle switch widget
bool DrawHipLocoToggleSwitch(const char* id, bool* value, float width, float height) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + width, p0.y + height);

    ImGui::InvisibleButton(id, ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    bool toggled = false;
    if (ImGui::IsItemClicked()) {
        *value = !*value;
        toggled = true;
    }

    const bool on = *value;
    const ImU32 cardBg = on
        ? (hovered ? IM_COL32(18, 78, 66, 245) : IM_COL32(15, 62, 54, 235))
        : (hovered ? IM_COL32(42, 52, 68, 240) : IM_COL32(28, 36, 48, 235));
    const ImU32 cardBorder = on ? IM_COL32(52, 211, 153, 255) : IM_COL32(95, 112, 136, 210);

    dl->AddRectFilled(p0, p1, cardBg, 10.0f);
    dl->AddRect(p0, p1, cardBorder, 10.0f, 0, 2.0f);

    // Label on the left side of the card
    dl->AddText(ImVec2(p0.x + 14.0f, p0.y + 7.0f), IM_COL32(178, 198, 220, 255), "Hip Locomotion");
    dl->AddText(
        ImVec2(p0.x + 14.0f, p0.y + 27.0f),
        on ? IM_COL32(82, 236, 178, 255) : IM_COL32(165, 178, 196, 255),
        on ? "ENABLED" : "OFF (Native Stick)"
    );

    // Sliding pill switch on the right side
    const float swW = 54.0f;
    const float swH = 28.0f;
    const float swX = p1.x - swW - 14.0f;
    const float swY = p0.y + (height - swH) * 0.5f;
    const ImU32 trackCol = on ? IM_COL32(34, 197, 140, 255) : IM_COL32(68, 82, 104, 255);
    dl->AddRectFilled(ImVec2(swX, swY), ImVec2(swX + swW, swY + swH), trackCol, swH * 0.5f);
    dl->AddRect(ImVec2(swX, swY), ImVec2(swX + swW, swY + swH), IM_COL32(255, 255, 255, 70), swH * 0.5f, 0, 1.2f);

    const float knobR = (swH - 6.0f) * 0.5f;
    const float knobX = on ? (swX + swW - knobR - 3.0f) : (swX + knobR + 3.0f);
    const float knobY = swY + swH * 0.5f;
    dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, IM_COL32(246, 252, 255, 255), 24);

    return toggled;
}

} // namespace

DashboardUI::DashboardUI() {
    BuildDemoTrackers();
}

void DashboardUI::BuildDemoTrackers() {
    demoTrackers_.clear();

    auto makeDemo = [](vr::TrackedDeviceIndex_t idx, const char* serial, const char* model,
                       const char* rawRole, TrackerRole role, float batt, bool valid) {
        TrackedDeviceInfo d{};
        d.index = idx;
        d.deviceClass = vr::TrackedDeviceClass_GenericTracker;
        d.serial = serial;
        d.model = model;
        d.manufacturer = "HTC / Demo";
        d.rawRoleString = rawRole;
        d.role = role;
        d.hasAssignedRole = (role != TrackerRole::None);
        d.isConnected = true;
        d.poseValid = valid;
        d.trackingResult = valid ? vr::TrackingResult_Running_OK : vr::TrackingResult_Running_OutOfRange;
        d.hasBattery = true;
        d.batteryPercent = batt;
        return d;
    };

    demoTrackers_.push_back(makeDemo(3, "LHR-DEMO-WAIST", "VIVE Tracker 3.0 (Demo)", "TrackerRole_Waist", TrackerRole::Waist, 0.86f, true));
    demoTrackers_.push_back(makeDemo(4, "LHR-DEMO-CHEST", "Tundra Tracker (Demo)", "TrackerRole_Chest", TrackerRole::Chest, 0.72f, true));
    demoTrackers_.push_back(makeDemo(5, "LHR-DEMO-LFOOT", "VIVE Tracker 3.0 (Demo)", "TrackerRole_LeftFoot", TrackerRole::LeftFoot, 0.64f, true));
    demoTrackers_.push_back(makeDemo(6, "LHR-DEMO-RFOOT", "VIVE Tracker 3.0 (Demo)", "TrackerRole_RightFoot", TrackerRole::RightFoot, 0.61f, true));
    demoTrackers_.push_back(makeDemo(7, "SLIME-DEMO-005", "SlimeVR Tracker (Demo)", "", TrackerRole::None, 0.93f, true));
}

void DashboardUI::ApplyTheme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(18, 16);
    s.FramePadding = ImVec2(14, 10);
    s.CellPadding = ImVec2(10, 8);
    s.ItemSpacing = ImVec2(12, 10);
    s.ItemInnerSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 18.0f;
    s.GrabMinSize = 18.0f;

    s.WindowRounding = 0.0f;
    s.ChildRounding = 12.0f;
    s.FrameRounding = 8.0f;
    s.PopupRounding = 10.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding = 8.0f;
    s.TabRounding = 8.0f;
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.93f, 0.96f, 0.99f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.55f, 0.63f, 0.72f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.06f, 0.09f, 0.14f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.09f, 0.13f, 0.19f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.08f, 0.12f, 0.18f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.18f, 0.25f, 0.35f, 0.85f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.13f, 0.18f, 0.26f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.17f, 0.24f, 0.34f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.13f, 0.42f, 0.54f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.13f, 0.83f, 0.93f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.13f, 0.83f, 0.93f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.30f, 0.92f, 0.98f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.15f, 0.22f, 0.32f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.18f, 0.33f, 0.46f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.13f, 0.55f, 0.68f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.13f, 0.42f, 0.54f, 0.65f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.15f, 0.52f, 0.66f, 0.80f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.13f, 0.65f, 0.78f, 0.95f);
    c[ImGuiCol_Separator]            = ImVec4(0.18f, 0.26f, 0.36f, 1.00f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.07f, 0.10f, 0.15f, 0.80f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.24f, 0.34f, 0.46f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.32f, 0.44f, 0.58f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.13f, 0.83f, 0.93f, 1.00f);
}

void DashboardUI::ConfigureScreenshotMode(int tabIndex, bool showRecalibratingBanner) {
    screenshotMode_ = true;
    showDemoPreview_ = true;
    screenshotRecalBanner_ = showRecalibratingBanner;
    activeTab_ = static_cast<ActiveTab>(std::clamp(tabIndex, 0, 2));
}

void DashboardUI::RefreshSystemDiagnostics() {
    if (screenshotMode_) {
        openvrDriverRegistered_ = true;
        openvrDriverPathFound_ = "C:\\Program Files\\HipLocomotionVR\\driver\\00hiplocomotion";
        openxrLayerRegisteredHklm_ = true;
        openxrLayerRegisteredHkcu_ = false;
        openxrManifestPathFound_ = "C:\\Program Files\\HipLocomotionVR\\openxr\\XR_APILAYER_HIPLOCOMOTION_redirect.json";
        return;
    }
    const uint64_t now = GetTickCount64();
    if (lastDiagCheckMs_ != 0 && (now - lastDiagCheckMs_) < 3000) {
        return;
    }
    lastDiagCheckMs_ = now;
    openxrManifestPathFound_.clear();
    openxrLayerRegisteredHklm_ = CheckOpenXrLayerRegistry(HKEY_LOCAL_MACHINE, openxrManifestPathFound_);
    openxrLayerRegisteredHkcu_ = CheckOpenXrLayerRegistry(HKEY_CURRENT_USER, openxrManifestPathFound_);
    openvrDriverPathFound_.clear();
    openvrDriverRegistered_ = CheckOpenVrDriverRegistered(openvrDriverPathFound_);
}

void DashboardUI::RenderCalibrationHudToast(
    float canvasWidth,
    float canvasHeight,
    const TelemetrySnapshot& telemetry
) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(canvasWidth, canvasHeight), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::Begin("##CalHudRoot", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0(6.0f, 6.0f);
    const ImVec2 p1(canvasWidth - 6.0f, canvasHeight - 6.0f);

    if (telemetry.recalibrating) {
        const float progress = std::clamp(
            1.0f - (telemetry.recalibrateRemainingSec / std::max(0.1f, telemetry.recalibrateTotalSec)),
            0.0f, 1.0f
        );
        const int wholeSec = std::max(1, static_cast<int>(std::ceil(telemetry.recalibrateRemainingSec)));

        dl->AddRectFilled(p0, p1, IM_COL32(12, 22, 36, 238), 16.0f);
        dl->AddRect(p0, p1, IM_COL32(34, 211, 238, 255), 16.0f, 0, 2.5f);

        char title[96];
        std::snprintf(title, sizeof(title), "CALIBRATING HIP FORWARD IN %d...", wholeSec);
        ImGui::SetWindowFontScale(1.15f);
        dl->AddText(ImVec2(26.0f, 22.0f), IM_COL32(125, 240, 255, 255), title);
        ImGui::SetWindowFontScale(1.0f);
        dl->AddText(ImVec2(26.0f, 54.0f), IM_COL32(215, 232, 248, 255), "Stand straight & look straight ahead");

        // Progress bar
        const ImVec2 bar0(26.0f, canvasHeight - 36.0f);
        const ImVec2 bar1(canvasWidth - 26.0f, canvasHeight - 20.0f);
        dl->AddRectFilled(bar0, bar1, IM_COL32(28, 44, 66, 255), 8.0f);
        dl->AddRectFilled(bar0, ImVec2(bar0.x + (bar1.x - bar0.x) * progress, bar1.y), IM_COL32(34, 211, 238, 255), 8.0f);
    } else if (telemetry.calibrationFlashActive) {
        dl->AddRectFilled(p0, p1, IM_COL32(12, 46, 38, 242), 16.0f);
        dl->AddRect(p0, p1, IM_COL32(52, 211, 153, 255), 16.0f, 0, 2.5f);
        ImGui::SetWindowFontScale(1.3f);
        dl->AddText(ImVec2(28.0f, 34.0f), IM_COL32(82, 236, 178, 255), "HIP FORWARD CALIBRATED!");
        ImGui::SetWindowFontScale(1.0f);
        dl->AddText(ImVec2(28.0f, 74.0f), IM_COL32(215, 242, 232, 255), "Alignment saved for active tracker.");
    } else if (telemetry.calibrationFailedFlash) {
        dl->AddRectFilled(p0, p1, IM_COL32(54, 24, 28, 242), 16.0f);
        dl->AddRect(p0, p1, IM_COL32(251, 113, 133, 255), 16.0f, 0, 2.5f);
        ImGui::SetWindowFontScale(1.2f);
        dl->AddText(ImVec2(28.0f, 34.0f), IM_COL32(251, 146, 162, 255), "CALIBRATION FAILED");
        ImGui::SetWindowFontScale(1.0f);
        dl->AddText(ImVec2(28.0f, 74.0f), IM_COL32(242, 218, 222, 255), "Selected tracker has no valid pose.");
    }

    ImGui::End();
    ImGui::PopStyleColor();
}

UIActions DashboardUI::Render(
    float canvasWidth,
    float canvasHeight,
    bool isVrOverlayMode,
    const TrackerManager& trackerManager,
    const LocomotionEngine& engine,
    AppConfig& config
) {
    UIActions actions{};
    RefreshSystemDiagnostics();

    TelemetrySnapshot telemetry = engine.GetTelemetry();
    if (screenshotMode_) {
        telemetry.vrConnected = true;
        telemetry.trackerFound = true;
        telemetry.trackerPoseValid = true;
        telemetry.calibrated = true;
        telemetry.deltaYawRad = 28.5f * kDegToRad;
        telemetry.rawStickX = 0.0f;
        telemetry.rawStickY = 1.0f;
        const Vec2 rot = RotateStickVector(telemetry.rawStickX, telemetry.rawStickY, telemetry.deltaYawRad);
        telemetry.outStickX = rot.x;
        telemetry.outStickY = rot.y;
        telemetry.openvrDriverAlive = true;
        telemetry.openvrStatus.hooksInstalled = 1;
        telemetry.openvrStatus.trackedStickCount = 2;
        telemetry.openvrStatus.redirectCount = 4820;
        telemetry.openxrLayerAlive = true;
        telemetry.openxrStatus.active = 1;
        telemetry.openxrStatus.redirectCount = 1940;
        std::strncpy(telemetry.openxrStatus.activeAppName, "BONELAB", sizeof(telemetry.openxrStatus.activeAppName) - 1);
        if (screenshotRecalBanner_) {
            telemetry.recalibrating = true;
            telemetry.recalibrateTotalSec = 3.0f;
            telemetry.recalibrateRemainingSec = 1.8f;
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(canvasWidth, canvasHeight), ImGuiCond_Always);
    const ImGuiWindowFlags rootFlags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("##HipLocomotionRoot", nullptr, rootFlags);

    RenderHeaderBar(telemetry, config, actions);

    // Live 3-second Recalibrate Countdown Banner (visible right below header while counting down)
    if (telemetry.recalibrating) {
        const float progress = std::clamp(
            1.0f - (telemetry.recalibrateRemainingSec / std::max(0.1f, telemetry.recalibrateTotalSec)),
            0.0f, 1.0f
        );
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 10.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.22f, 0.30f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.13f, 0.83f, 0.93f, 1.0f));
        ImGui::BeginChild("##RecalBanner", ImVec2(0.0f, 54.0f), true, ImGuiWindowFlags_NoScrollbar);
        ImGui::SetCursorPosY(16.0f);
        ImGui::TextColored(
            ImVec4(0.45f, 0.94f, 1.0f, 1.0f),
            "Stand straight & look forward — recalibrating in %.1fs  (you may close the SteamVR dashboard now)",
            telemetry.recalibrateRemainingSec
        );
        ImGui::SameLine(ImGui::GetWindowWidth() - 348.0f);
        ImGui::SetCursorPosY(14.0f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.13f, 0.83f, 0.93f, 1.0f));
        ImGui::ProgressBar(progress, ImVec2(214.0f, 26.0f), "");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::SetCursorPosY(10.0f);
        if (ImGui::Button("Cancel", ImVec2(104.0f, 34.0f))) {
            actions.requestCancelRecalibrate = true;
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();
    } else if (telemetry.calibrationFailedFlash) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.30f, 0.11f, 0.14f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.98f, 0.45f, 0.52f, 1.0f));
        ImGui::BeginChild("##CalFailBanner", ImVec2(0.0f, 40.0f), true, ImGuiWindowFlags_NoScrollbar);
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.70f, 1.0f),
                           "Calibration failed: no valid tracking pose for the selected tracker. Ensure your tracker is powered on and tracked.");
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
    }

    ImGui::Spacing();

    // Large VR-friendly navigation buttons
    auto navButton = [&](const char* label, ActiveTab tab) {
        const bool selected = (activeTab_ == tab);
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.54f, 0.67f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.13f, 0.62f, 0.76f, 1.0f));
        }
        if (ImGui::Button(label, ImVec2(220.0f, 42.0f))) {
            activeTab_ = tab;
        }
        if (selected) {
            ImGui::PopStyleColor(2);
        }
    };

    navButton("Trackers & Role Preview", ActiveTab::Trackers);
    ImGui::SameLine();
    navButton("Locomotion Settings", ActiveTab::Settings);
    ImGui::SameLine();
    navButton("OpenVR / OpenXR Setup", ActiveTab::Diagnostics);

    if (!telemetry.vrConnected && !isVrOverlayMode && !screenshotMode_) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 290.0f);
        if (ImGui::Button(showDemoPreview_ ? "Hide Sample Preview" : "Preview Sample Trackers", ImVec2(270.0f, 42.0f))) {
            showDemoPreview_ = !showDemoPreview_;
        }
    } else if (telemetry.vrConnected && !screenshotMode_) {
        showDemoPreview_ = false;
    }

    ImGui::Separator();
    ImGui::Spacing();

    if (activeTab_ == ActiveTab::Trackers) {
        const std::vector<TrackedDeviceInfo>& devices = showDemoPreview_ ? demoTrackers_ : trackerManager.GetDevices();
        const TrackedDeviceInfo* resolvedActive = nullptr;
        if (showDemoPreview_) {
            if (!config.selectedTrackerSerial.empty()) {
                for (const auto& d : demoTrackers_) {
                    if (d.serial == config.selectedTrackerSerial) {
                        resolvedActive = &d;
                        break;
                    }
                }
            }
            if (!resolvedActive && !demoTrackers_.empty()) {
                resolvedActive = &demoTrackers_[0];
            }
        } else {
            resolvedActive = trackerManager.ResolveSelectedTracker(config.selectedTrackerSerial, config.showControllersInList);
        }

        RenderTrackersTab(devices, resolvedActive, telemetry, config, actions);
    } else if (activeTab_ == ActiveTab::Settings) {
        RenderSettingsTab(config, actions);
    } else {
        RenderDiagnosticsTab(telemetry, config);
    }

    ImGui::End();
    return actions;
}

void DashboardUI::RenderHeaderBar(
    const TelemetrySnapshot& telemetry,
    AppConfig& config,
    UIActions& actions
) {
    ImGui::BeginChild("##HeaderBar", ImVec2(0.0f, 88.0f), true, ImGuiWindowFlags_NoScrollbar);

    // Left: Brand + Status Pills
    ImGui::BeginGroup();
    ImGui::SetWindowFontScale(1.35f);
    ImGui::TextColored(ImVec4(0.13f, 0.83f, 0.93f, 1.0f), "HIP LOCOMOTION VR");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine();
    ImGui::TextDisabled("v2.1.1  |  Zero-Unbind OpenVR + OpenXR");

    const ImVec4 green(0.20f, 0.83f, 0.60f, 1.0f);
    const ImVec4 cyan(0.13f, 0.83f, 0.93f, 1.0f);
    const ImVec4 amber(0.98f, 0.75f, 0.14f, 1.0f);
    const ImVec4 slate(0.55f, 0.63f, 0.72f, 1.0f);

    DrawStatusPill("SteamVR", telemetry.vrConnected ? "Connected" : "Waiting", telemetry.vrConnected ? green : amber);
    ImGui::SameLine();

    const char* ovrLabel = "Offline";
    ImVec4 ovrColor = slate;
    if (telemetry.openvrDriverAlive) {
        if (telemetry.openvrStatus.outputMutedByOpenXr) {
            ovrLabel = "Standby (OpenXR)";
            ovrColor = amber;
        } else if (telemetry.openvrStatus.hooksInstalled && config.openvrDriverEnabled) {
            ovrLabel = config.enabled ? "Direct Hook ON" : "Hook Ready (OFF)";
            ovrColor = config.enabled ? green : slate;
        } else if (!telemetry.openvrStatus.hooksInstalled) {
            ovrLabel = "Hook Inactive";
            ovrColor = amber;
        } else {
            ovrLabel = "Disabled";
            ovrColor = slate;
        }
    }
    DrawStatusPill("OpenVR", ovrLabel, ovrColor);
    ImGui::SameLine();

    char oxrText[128] = "Standby";
    ImVec4 oxrColor = (openxrLayerRegisteredHklm_ || openxrLayerRegisteredHkcu_) ? cyan : amber;
    if (telemetry.openxrLayerAlive) {
        std::snprintf(oxrText, sizeof(oxrText), "Active (%s)", telemetry.openxrStatus.activeAppName);
        oxrColor = green;
    } else if (!openxrLayerRegisteredHklm_ && !openxrLayerRegisteredHkcu_) {
        std::snprintf(oxrText, sizeof(oxrText), "Not Registered");
    }
    DrawStatusPill("OpenXR", oxrText, oxrColor);
    ImGui::EndGroup();

    // Right: Prominent Hip Locomotion Toggle Switch + Recalibrate (3s) Button
    const float toggleW = 248.0f;
    const float calBtnW = 212.0f;
    const float rightStart = ImGui::GetWindowWidth() - (toggleW + calBtnW + 34.0f);
    ImGui::SameLine(std::max(rightStart, 630.0f));

    ImGui::BeginGroup();
    ImGui::SetCursorPosY(14.0f);
    if (DrawHipLocoToggleSwitch("##MasterHipLocoToggle", &config.enabled, toggleW, 56.0f)) {
        actions.requestSaveConfig = true;
    }

    ImGui::SameLine();
    char calLabel[64];
    if (telemetry.recalibrating) {
        const int sec = std::max(1, static_cast<int>(std::ceil(telemetry.recalibrateRemainingSec)));
        std::snprintf(calLabel, sizeof(calLabel), "Calibrating... %d", sec);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.48f, 0.08f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.56f, 0.12f, 1.0f));
    } else if (telemetry.calibrationFlashActive) {
        std::snprintf(calLabel, sizeof(calLabel), "Calibrated!");
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.65f, 0.47f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.74f, 0.54f, 1.0f));
    } else {
        std::snprintf(calLabel, sizeof(calLabel), "Recalibrate (%ds)", static_cast<int>(std::round(config.recalibrateTimerSec)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.48f, 0.66f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.60f, 0.80f, 1.0f));
    }

    if (ImGui::Button(calLabel, ImVec2(calBtnW, 56.0f))) {
        if (telemetry.recalibrating) {
            actions.requestCancelRecalibrate = true;
        } else {
            actions.requestStartRecalibrate = true;
        }
    }
    ImGui::PopStyleColor(2);
    ImGui::EndGroup();

    ImGui::EndChild();
}

void DashboardUI::RenderTrackersTab(
    const std::vector<TrackedDeviceInfo>& devices,
    const TrackedDeviceInfo* resolvedActive,
    const TelemetrySnapshot& telemetry,
    AppConfig& config,
    UIActions& actions
) {
    const float totalW = ImGui::GetContentRegionAvail().x;
    const float leftW = totalW * 0.51f;

    // LEFT COLUMN: Tracker Selection List
    ImGui::BeginChild("##TrackerListPane", ImVec2(leftW, 0.0f), true);

    ImGui::SetWindowFontScale(1.15f);
    ImGui::Text("Select Locomotion Tracker");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 245.0f);
    if (ImGui::Checkbox("Include Controllers", &config.showControllersInList)) {
        actions.requestSaveConfig = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Refresh")) {
        actions.requestRefreshDevices = true;
    }

    ImGui::TextDisabled("Click any tracker below or on the role preview map. Applies live to OpenVR & OpenXR.");
    ImGui::Spacing();

    hoveredTrackerSerial_.clear();

    // Auto-select option card
    {
        const bool isAuto = config.selectedTrackerSerial.empty();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float cardW = ImGui::GetContentRegionAvail().x;
        const float cardH = 66.0f;
        const ImVec2 p1(p0.x + cardW, p0.y + cardH);

        ImGui::InvisibleButton("##AutoTrackerCard", ImVec2(cardW, cardH));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) {
            config.selectedTrackerSerial.clear();
            actions.requestTrackerChanged = true;
            actions.requestSaveConfig = true;
        }

        const ImU32 bg = isAuto ? IM_COL32(18, 66, 86, 235) : (hovered ? IM_COL32(28, 42, 60, 230) : IM_COL32(20, 30, 44, 210));
        const ImU32 border = isAuto ? IM_COL32(34, 211, 238, 255) : IM_COL32(55, 75, 102, 180);
        dl->AddRectFilled(p0, p1, bg, 10.0f);
        dl->AddRect(p0, p1, border, 10.0f, 0, isAuto ? 2.2f : 1.0f);

        dl->AddRectFilled(ImVec2(p0.x + 14, p0.y + 18), ImVec2(p0.x + 86, p0.y + 46), IM_COL32(34, 211, 238, 45), 6.0f);
        dl->AddRect(ImVec2(p0.x + 14, p0.y + 18), ImVec2(p0.x + 86, p0.y + 46), IM_COL32(34, 211, 238, 190), 6.0f);
        dl->AddText(ImVec2(p0.x + 28, p0.y + 24), IM_COL32(125, 240, 255, 255), "AUTO");

        dl->AddText(ImVec2(p0.x + 102, p0.y + 13), IM_COL32(240, 248, 255, 255), "Auto-Select (SteamVR Waist Role)");
        char sub[192];
        if (isAuto && resolvedActive) {
            const auto vis = GetTrackerRoleVisual(resolvedActive->role);
            std::snprintf(sub, sizeof(sub), "Currently using: %s (%s) - Role: %s",
                          resolvedActive->model.c_str(), resolvedActive->serial.c_str(), vis.displayName);
        } else {
            std::snprintf(sub, sizeof(sub), "Automatically picks Waist role, then Chest, then first tracked device");
        }
        dl->AddText(ImVec2(p0.x + 102, p0.y + 37), IM_COL32(150, 172, 196, 255), sub);
    }

    ImGui::Spacing();

    int visibleCount = 0;
    for (const auto& dev : devices) {
        if (dev.IsController() && !config.showControllersInList) {
            continue;
        }
        ++visibleCount;

        const bool isExplicitSelected = (!config.selectedTrackerSerial.empty() && config.selectedTrackerSerial == dev.serial);
        const bool isEffectiveActive = (resolvedActive && resolvedActive->serial == dev.serial);
        const TrackerRoleVisual roleVis = GetTrackerRoleVisual(dev.role);
        const ImVec4 accent = RoleAccentColor(dev.role);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float cardW = ImGui::GetContentRegionAvail().x;
        const float cardH = 82.0f;
        const ImVec2 p1(p0.x + cardW, p0.y + cardH);

        ImGui::PushID(dev.serial.c_str());
        ImGui::InvisibleButton("##TrackerCard", ImVec2(cardW, cardH));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) {
            hoveredTrackerSerial_ = dev.serial;
        }
        if (ImGui::IsItemClicked()) {
            config.selectedTrackerSerial = dev.serial;
            if (roleVis.openxrRolePath[0] != '\0') {
                config.openxrFallbackRolePath = roleVis.openxrRolePath;
            }
            actions.requestTrackerChanged = true;
            actions.requestSaveConfig = true;
        }
        ImGui::PopID();

        const ImU32 bg = isExplicitSelected
            ? IM_COL32(18, 66, 86, 240)
            : (isEffectiveActive ? IM_COL32(20, 48, 64, 225) : (hovered ? IM_COL32(28, 42, 60, 230) : IM_COL32(18, 26, 39, 215)));
        const ImU32 border = isExplicitSelected
            ? IM_COL32(34, 211, 238, 255)
            : (isEffectiveActive ? ToU32(accent, 0.85f) : (hovered ? IM_COL32(100, 130, 165, 220) : IM_COL32(48, 66, 90, 170)));

        dl->AddRectFilled(p0, p1, bg, 10.0f);
        dl->AddRect(p0, p1, border, 10.0f, 0, isExplicitSelected ? 2.4f : (isEffectiveActive ? 1.8f : 1.0f));

        // Left Role Badge Pill
        const ImVec2 badge0(p0.x + 14.0f, p0.y + 16.0f);
        const ImVec2 badge1(p0.x + 104.0f, p0.y + 44.0f);
        dl->AddRectFilled(badge0, badge1, ToU32(accent, dev.hasAssignedRole ? 0.22f : 0.12f), 6.0f);
        dl->AddRect(badge0, badge1, ToU32(accent, dev.hasAssignedRole ? 0.85f : 0.40f), 6.0f);
        const ImVec2 badgeTextSz = ImGui::CalcTextSize(roleVis.shortBadge);
        dl->AddText(
            ImVec2(badge0.x + (90.0f - badgeTextSz.x) * 0.5f, badge0.y + (28.0f - badgeTextSz.y) * 0.5f),
            ToU32(accent),
            roleVis.shortBadge
        );

        // Tracking status dot under badge
        const ImU32 trackCol = dev.poseValid ? IM_COL32(52, 211, 153, 255) : IM_COL32(251, 191, 36, 255);
        dl->AddCircleFilled(ImVec2(p0.x + 22.0f, p0.y + 62.0f), 4.5f, trackCol);
        dl->AddText(ImVec2(p0.x + 32.0f, p0.y + 54.0f), trackCol, dev.poseValid ? "Tracking" : "No Pose");

        // Center: Device model, serial & role display
        dl->AddText(ImVec2(p0.x + 118.0f, p0.y + 13.0f), IM_COL32(240, 248, 255, 255), dev.model.c_str());

        char line2[192];
        std::snprintf(line2, sizeof(line2), "Serial: %s   |   Role: %s",
                      dev.serial.c_str(), roleVis.displayName);
        dl->AddText(ImVec2(p0.x + 118.0f, p0.y + 35.0f), IM_COL32(165, 188, 212, 255), line2);

        char line3[192];
        if (!dev.rawRoleString.empty()) {
            std::snprintf(line3, sizeof(line3), "SteamVR Role ID: %s", dev.rawRoleString.c_str());
        } else {
            std::snprintf(line3, sizeof(line3), "No SteamVR role assigned (assign in SteamVR -> Manage Trackers or use directly)");
        }
        dl->AddText(ImVec2(p0.x + 118.0f, p0.y + 56.0f), IM_COL32(120, 142, 168, 255), line3);

        // Right: Active tag + battery meter
        if (isEffectiveActive) {
            const char* tag = isExplicitSelected ? "SELECTED" : "ACTIVE (AUTO)";
            const ImVec2 tagSz = ImGui::CalcTextSize(tag);
            dl->AddRectFilled(
                ImVec2(p1.x - tagSz.x - 24.0f, p0.y + 10.0f),
                ImVec2(p1.x - 10.0f, p0.y + 32.0f),
                IM_COL32(34, 211, 238, 45),
                6.0f
            );
            dl->AddText(ImVec2(p1.x - tagSz.x - 17.0f, p0.y + 13.0f), IM_COL32(125, 240, 255, 255), tag);
        }

        if (dev.hasBattery) {
            const int pct = static_cast<int>(std::round(dev.batteryPercent * 100.0f));
            char battStr[32];
            std::snprintf(battStr, sizeof(battStr), "%d%%%s", pct, dev.isCharging ? "+" : "");
            const ImU32 battCol = pct > 30 ? IM_COL32(52, 211, 153, 255) : (pct > 15 ? IM_COL32(251, 191, 36, 255) : IM_COL32(251, 113, 133, 255));
            const float barW = 54.0f;
            const float bx = p1.x - barW - 14.0f;
            const float by = p1.y - 22.0f;
            dl->AddRect(ImVec2(bx, by), ImVec2(bx + barW, by + 11.0f), IM_COL32(100, 120, 145, 200), 3.0f);
            dl->AddRectFilled(ImVec2(bx + 2.0f, by + 2.0f), ImVec2(bx + 2.0f + (barW - 4.0f) * dev.batteryPercent, by + 9.0f), battCol, 2.0f);
            const ImVec2 bSz = ImGui::CalcTextSize(battStr);
            dl->AddText(ImVec2(bx - bSz.x - 8.0f, by - 3.0f), battCol, battStr);
        }

        ImGui::Dummy(ImVec2(0.0f, 6.0f));
    }

    if (visibleCount == 0) {
        ImGui::Spacing();
        ImGui::BeginChild("##NoTrackersBox", ImVec2(0.0f, 150.0f), true);
        ImGui::TextColored(ImVec4(0.98f, 0.75f, 0.14f, 1.0f), "No SteamVR Trackers Detected");
        ImGui::Spacing();
        ImGui::TextWrapped(
            "Turn on your Vive Tracker, Tundra Tracker, SlimeVR, AprilTag, or owoTrack waist tracker. "
            "If you want to use a spare VR controller as a hip tracker, check 'Include Controllers' above."
        );
        if (!telemetry.vrConnected) {
            ImGui::Spacing();
            ImGui::TextDisabled("SteamVR is not currently connected. Launch SteamVR or click 'Preview Sample Trackers' above.");
        }
        ImGui::EndChild();
    }

    ImGui::EndChild();

    // RIGHT COLUMN: Tracker Role Preview Map + Live Heading Compass & Stick Radar
    ImGui::SameLine();
    ImGui::BeginChild("##RightPreviewColumn", ImVec2(0.0f, 0.0f), false);

    const TrackedDeviceInfo* previewed = resolvedActive;
    if (!hoveredTrackerSerial_.empty()) {
        for (const auto& d : devices) {
            if (d.serial == hoveredTrackerSerial_) {
                previewed = &d;
                break;
            }
        }
    }

    RenderBodyRolePreview(devices, resolvedActive, previewed, config, actions);
    ImGui::Spacing();
    RenderCompassAndStickPreview(telemetry, config);

    ImGui::EndChild();
}

void DashboardUI::RenderBodyRolePreview(
    const std::vector<TrackedDeviceInfo>& devices,
    const TrackedDeviceInfo* resolvedActive,
    const TrackedDeviceInfo* previewedDevice,
    AppConfig& config,
    UIActions& actions
) {
    const float panelH = std::max(320.0f, ImGui::GetContentRegionAvail().y - 205.0f);
    ImGui::BeginChild("##RolePreviewPane", ImVec2(0.0f, panelH), true, ImGuiWindowFlags_NoScrollbar);

    ImGui::SetWindowFontScale(1.12f);
    ImGui::Text("Tracker Roles Preview");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 190.0f);
    ImGui::TextDisabled("Click body node to select");

    const float availW = ImGui::GetContentRegionAvail().x;
    const float diagramW = 236.0f;
    const float diagramH = std::max(260.0f, panelH - 58.0f);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(origin, ImVec2(origin.x + diagramW, origin.y + diagramH), IM_COL32(13, 20, 31, 255), 10.0f);
    dl->AddRect(origin, ImVec2(origin.x + diagramW, origin.y + diagramH), IM_COL32(42, 58, 82, 180), 10.0f);

    auto pt = [&](float nx, float ny) {
        return ImVec2(origin.x + nx * diagramW, origin.y + ny * diagramH);
    };

    const ImU32 bodyFill = IM_COL32(34, 48, 68, 165);
    const ImU32 bodyLine = IM_COL32(72, 98, 130, 210);
    dl->AddCircleFilled(pt(0.50f, 0.11f), 18.0f, bodyFill, 24);
    dl->AddCircle(pt(0.50f, 0.11f), 18.0f, bodyLine, 24, 1.8f);
    dl->AddLine(pt(0.50f, 0.17f), pt(0.50f, 0.22f), bodyLine, 5.0f);
    ImVec2 torso[4] = {pt(0.35f, 0.23f), pt(0.65f, 0.23f), pt(0.60f, 0.50f), pt(0.40f, 0.50f)};
    dl->AddConvexPolyFilled(torso, 4, bodyFill);
    dl->AddPolyline(torso, 4, bodyLine, ImDrawFlags_Closed, 1.8f);
    dl->AddLine(pt(0.39f, 0.47f), pt(0.61f, 0.47f), IM_COL32(34, 211, 238, 95), 2.0f);
    dl->AddLine(pt(0.35f, 0.24f), pt(0.24f, 0.39f), bodyLine, 8.0f);
    dl->AddLine(pt(0.24f, 0.39f), pt(0.18f, 0.54f), bodyLine, 6.5f);
    dl->AddLine(pt(0.65f, 0.24f), pt(0.76f, 0.39f), bodyLine, 8.0f);
    dl->AddLine(pt(0.76f, 0.39f), pt(0.82f, 0.54f), bodyLine, 6.5f);
    dl->AddLine(pt(0.43f, 0.50f), pt(0.41f, 0.70f), bodyLine, 10.0f);
    dl->AddLine(pt(0.41f, 0.70f), pt(0.39f, 0.90f), bodyLine, 8.0f);
    dl->AddLine(pt(0.57f, 0.50f), pt(0.59f, 0.70f), bodyLine, 10.0f);
    dl->AddLine(pt(0.59f, 0.70f), pt(0.61f, 0.90f), bodyLine, 8.0f);
    dl->AddRectFilled(pt(0.42f, 0.085f), pt(0.58f, 0.125f), IM_COL32(56, 189, 248, 190), 4.0f);

    constexpr TrackerRole kBodySlots[] = {
        TrackerRole::Chest, TrackerRole::Waist,
        TrackerRole::LeftShoulder, TrackerRole::RightShoulder,
        TrackerRole::LeftElbow, TrackerRole::RightElbow,
        TrackerRole::LeftWrist, TrackerRole::RightWrist,
        TrackerRole::LeftKnee, TrackerRole::RightKnee,
        TrackerRole::LeftAnkle, TrackerRole::RightAnkle,
        TrackerRole::LeftFoot, TrackerRole::RightFoot
    };

    for (TrackerRole slotRole : kBodySlots) {
        const TrackerRoleVisual vis = GetTrackerRoleVisual(slotRole);
        const ImVec2 center = pt(vis.bodyX, vis.bodyY);
        const TrackedDeviceInfo* occupant = nullptr;
        for (const auto& d : devices) {
            if (d.role == slotRole) {
                occupant = &d;
                break;
            }
        }

        if (!occupant) {
            dl->AddCircleFilled(center, 4.0f, IM_COL32(70, 88, 112, 110));
            continue;
        }

        const bool isActive = (resolvedActive && resolvedActive->serial == occupant->serial);
        const bool isPreviewed = (previewedDevice && previewedDevice->serial == occupant->serial);
        const ImVec4 col = RoleAccentColor(slotRole);

        if (isActive) {
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
            dl->AddCircle(center, 13.0f + pulse * 4.5f, ToU32(col, 0.70f - pulse * 0.35f), 24, 2.2f);
        }
        if (isPreviewed && !isActive) {
            dl->AddCircle(center, 12.5f, IM_COL32(255, 255, 255, 190), 24, 1.8f);
        }

        dl->AddCircleFilled(center, isActive ? 9.5f : 7.5f, ToU32(col));
        dl->AddCircle(center, isActive ? 9.5f : 7.5f, IM_COL32(245, 252, 255, 230), 20, 1.5f);

        ImGui::SetCursorScreenPos(ImVec2(center.x - 14.0f, center.y - 14.0f));
        ImGui::PushID(occupant->serial.c_str());
        if (ImGui::InvisibleButton("##BodyNode", ImVec2(28.0f, 28.0f))) {
            config.selectedTrackerSerial = occupant->serial;
            if (vis.openxrRolePath[0] != '\0') {
                config.openxrFallbackRolePath = vis.openxrRolePath;
            }
            actions.requestTrackerChanged = true;
            actions.requestSaveConfig = true;
        }
        if (ImGui::IsItemHovered()) {
            hoveredTrackerSerial_ = occupant->serial;
            ImGui::BeginTooltip();
            ImGui::TextColored(col, "%s", vis.displayName);
            ImGui::Text("%s (%s)", occupant->model.c_str(), occupant->serial.c_str());
            if (!occupant->rawRoleString.empty()) {
                ImGui::TextDisabled("SteamVR Role: %s", occupant->rawRoleString.c_str());
            }
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }

    ImGui::SetCursorScreenPos(ImVec2(origin.x + diagramW + 14.0f, origin.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));
    ImGui::BeginChild("##RoleDetailsBox", ImVec2(availW - diagramW - 14.0f, diagramH), true);

    if (previewedDevice) {
        const TrackerRoleVisual vis = GetTrackerRoleVisual(previewedDevice->role);
        const ImVec4 accent = RoleAccentColor(previewedDevice->role);
        const bool isCurrentlyActive = (resolvedActive && resolvedActive->serial == previewedDevice->serial);

        ImGui::TextDisabled(isCurrentlyActive ? "ACTIVE LOCOMOTION TRACKER" : "PREVIEWING TRACKER");
        ImGui::SetWindowFontScale(1.18f);
        ImGui::TextColored(accent, "%s", vis.displayName);
        ImGui::SetWindowFontScale(1.0f);

        ImGui::Separator();

        ImGui::TextDisabled("Model & Serial");
        ImGui::TextWrapped("%s  (%s)", previewedDevice->model.c_str(), previewedDevice->serial.c_str());

        ImGui::TextDisabled("SteamVR Assigned Role");
        if (previewedDevice->hasAssignedRole && !previewedDevice->rawRoleString.empty()) {
            ImGui::TextColored(accent, "%s", previewedDevice->rawRoleString.c_str());
        } else {
            ImGui::TextColored(ImVec4(0.98f, 0.75f, 0.14f, 1.0f), "Unassigned (No Role)");
        }

        ImGui::TextDisabled("OpenXR Role Path");
        if (vis.openxrRolePath[0] != '\0') {
            ImGui::TextWrapped("%s", vis.openxrRolePath);
        } else {
            TextDisabledWrapped("Shared-memory bridge (any tracker)");
        }

        ImGui::TextDisabled("Tracking / Battery");
        ImGui::TextColored(
            previewedDevice->poseValid ? ImVec4(0.20f, 0.83f, 0.60f, 1.0f) : ImVec4(0.98f, 0.75f, 0.14f, 1.0f),
            "%s",
            previewedDevice->poseValid ? "Pose Valid" : "Out of Range / No Pose"
        );
        if (previewedDevice->hasBattery) {
            ImGui::SameLine();
            ImGui::Text("  |  %d%%", static_cast<int>(std::round(previewedDevice->batteryPercent * 100.0f)));
        }
    } else {
        ImGui::TextDisabled("TRACKER ROLE DETAILS");
        ImGui::Spacing();
        ImGui::TextWrapped("Select or hover any tracker to preview its SteamVR role assignment, OpenXR role path, and tracking telemetry.");
    }

    int withRoles = 0;
    int withoutRoles = 0;
    for (const auto& d : devices) {
        if (d.IsTracker()) {
            if (d.hasAssignedRole) ++withRoles;
            else ++withoutRoles;
        }
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("Trackers: %d with role, %d unassigned", withRoles, withoutRoles);

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::EndChild();
}

void DashboardUI::RenderCompassAndStickPreview(
    const TelemetrySnapshot& telemetry,
    const AppConfig& config
) {
    ImGui::BeginChild("##CompassStickPane", ImVec2(0.0f, 0.0f), true, ImGuiWindowFlags_NoScrollbar);

    const float availW = ImGui::GetContentRegionAvail().x;
    const float availH = ImGui::GetContentRegionAvail().y;
    const float radius = std::clamp(std::min(availW * 0.17f, availH * 0.35f), 40.0f, 66.0f);

    const ImVec2 base = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Left Gauge: Top-Down Heading Compass (HMD/Ref vs Hip)
    const ImVec2 c1(base.x + availW * 0.25f, base.y + availH * 0.56f);
    dl->AddText(ImVec2(base.x + 10.0f, base.y + 4.0f), IM_COL32(220, 236, 252, 255), "Live Heading Compass");

    dl->AddCircleFilled(c1, radius, IM_COL32(13, 21, 33, 255), 40);
    dl->AddCircle(c1, radius, IM_COL32(55, 78, 108, 220), 40, 1.6f);
    dl->AddCircle(c1, radius * 0.5f, IM_COL32(42, 60, 84, 120), 32, 1.0f);
    dl->AddLine(ImVec2(c1.x - radius, c1.y), ImVec2(c1.x + radius, c1.y), IM_COL32(42, 60, 84, 120), 1.0f);
    dl->AddLine(ImVec2(c1.x, c1.y - radius), ImVec2(c1.x, c1.y + radius), IM_COL32(42, 60, 84, 120), 1.0f);

    const float refLen = radius * 0.74f;
    dl->AddLine(c1, ImVec2(c1.x, c1.y - refLen), IM_COL32(96, 165, 250, 240), 3.0f);
    dl->AddCircleFilled(ImVec2(c1.x, c1.y - refLen), 4.5f, IM_COL32(96, 165, 250, 255));

    const float delta = telemetry.trackerPoseValid ? telemetry.deltaYawRad : 0.0f;
    const float hipLen = radius * 0.84f;
    const ImVec2 hipTip(c1.x + std::sin(delta) * hipLen, c1.y - std::cos(delta) * hipLen);
    dl->AddLine(c1, hipTip, IM_COL32(52, 211, 153, 255), 3.6f);
    dl->AddCircleFilled(hipTip, 5.5f, IM_COL32(52, 211, 153, 255));
    dl->AddCircleFilled(c1, 4.0f, IM_COL32(230, 245, 255, 255));

    char deltaBuf[64];
    std::snprintf(deltaBuf, sizeof(deltaBuf), "Delta: %+.1f deg", delta * kRadToDeg);
    dl->AddText(ImVec2(base.x + 10.0f, base.y + availH - 22.0f), IM_COL32(52, 211, 153, 255), deltaBuf);

    // Right Gauge: Live Stick Redirection Visualizer
    const ImVec2 c2(base.x + availW * 0.74f, base.y + availH * 0.56f);
    dl->AddText(ImVec2(base.x + availW * 0.51f, base.y + 4.0f), IM_COL32(220, 236, 252, 255), "Stick Redirect Preview");

    dl->AddCircleFilled(c2, radius, IM_COL32(13, 21, 33, 255), 40);
    dl->AddCircle(c2, radius, IM_COL32(55, 78, 108, 220), 40, 1.6f);
    if (config.stickDeadzone > 0.01f) {
        dl->AddCircle(c2, radius * config.stickDeadzone, IM_COL32(120, 140, 168, 120), 24, 1.0f);
    }

    const ImVec2 rawTip(c2.x + telemetry.rawStickX * radius * 0.88f, c2.y - telemetry.rawStickY * radius * 0.88f);
    const ImVec2 outTip(c2.x + telemetry.outStickX * radius * 0.88f, c2.y - telemetry.outStickY * radius * 0.88f);

    dl->AddLine(c2, rawTip, IM_COL32(180, 198, 220, 180), 2.5f);
    dl->AddCircleFilled(rawTip, 5.0f, IM_COL32(220, 232, 246, 220));

    dl->AddLine(c2, outTip, IM_COL32(34, 211, 238, 255), 3.4f);
    dl->AddCircleFilled(outTip, 6.0f, IM_COL32(34, 211, 238, 255));

    char stickBuf[96];
    std::snprintf(stickBuf, sizeof(stickBuf), "Raw (%.2f, %.2f) -> Out (%.2f, %.2f)",
                  telemetry.rawStickX, telemetry.rawStickY, telemetry.outStickX, telemetry.outStickY);
    dl->AddText(ImVec2(base.x + availW * 0.51f, base.y + availH - 22.0f), IM_COL32(140, 218, 240, 255), stickBuf);

    ImGui::EndChild();
}

void DashboardUI::RenderSettingsTab(AppConfig& config, UIActions& actions) {
    const float halfW = (ImGui::GetContentRegionAvail().x - 14.0f) * 0.5f;

    // Left Panel: Movement & Calibration
    ImGui::BeginChild("##MovementSettings", ImVec2(halfW, 0.0f), true);
    ImGui::SetWindowFontScale(1.15f);
    ImGui::Text("Locomotion & Calibration");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::Spacing();

    int handIdx = static_cast<int>(config.targetHand);
    ImGui::Text("Movement Stick / Trackpad");
    if (ImGui::RadioButton("Left Hand (Default)", &handIdx, 0)) {
        config.targetHand = TargetHand::Left;
        actions.requestSaveConfig = true;
    }
    ImGui::SameLine(250.0f);
    if (ImGui::RadioButton("Right Hand", &handIdx, 1)) {
        config.targetHand = TargetHand::Right;
        actions.requestSaveConfig = true;
    }

    ImGui::Spacing();
    int refIdx = static_cast<int>(config.referenceMode);
    ImGui::Text("Game Locomotion Reference Direction");
    TextDisabledWrapped("Match your in-game movement orientation setting (Head / HMD is recommended):");
    if (ImGui::RadioButton("HMD / Head-Oriented (Recommended)", &refIdx, 0)) {
        config.referenceMode = ReferenceMode::HMD;
        actions.requestSaveConfig = true;
    }
    if (ImGui::RadioButton("Left Controller-Oriented", &refIdx, 1)) {
        config.referenceMode = ReferenceMode::LeftController;
        actions.requestSaveConfig = true;
    }
    if (ImGui::RadioButton("Right Controller-Oriented", &refIdx, 2)) {
        config.referenceMode = ReferenceMode::RightController;
        actions.requestSaveConfig = true;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("Recalibrate Countdown Timer");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##RecalTimer", &config.recalibrateTimerSec, 1.0f, 5.0f, "%.0f seconds")) {
        config.recalibrateTimerSec = std::round(config.recalibrateTimerSec);
        actions.requestSaveConfig = true;
    }
    TextDisabledWrapped("Opening/closing the SteamVR Dashboard will NOT overwrite calibration. Use 'Recalibrate (3s)' whenever you want to re-align.");

    ImGui::Spacing();
    if (ImGui::Checkbox("Invert Yaw Rotation Direction", &config.invertYaw)) {
        actions.requestSaveConfig = true;
    }

    ImGui::Spacing();
    ImGui::Text("Manual Yaw Fine-Tune Offset");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 120.0f);
    if (ImGui::SliderFloat("##ManualYaw", &config.manualYawOffsetDeg, -180.0f, 180.0f, "%.1f deg")) {
        actions.requestSaveConfig = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset 0°", ImVec2(108.0f, 38.0f))) {
        config.manualYawOffsetDeg = 0.0f;
        actions.requestSaveConfig = true;
    }

    ImGui::Spacing();
    ImGui::Text("Yaw Smoothing");
    float smoothPct = config.yawSmoothing * 100.0f;
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##YawSmooth", &smoothPct, 0.0f, 92.0f, "%.0f%%")) {
        config.yawSmoothing = smoothPct / 100.0f;
        actions.requestSaveConfig = true;
    }

    ImGui::Text("Stick Radial Deadzone");
    float dzPct = config.stickDeadzone * 100.0f;
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##StickDz", &dzPct, 0.0f, 35.0f, "%.0f%%")) {
        config.stickDeadzone = dzPct / 100.0f;
        actions.requestSaveConfig = true;
    }

    ImGui::EndChild();

    // Right Panel: OpenVR & OpenXR Backends
    ImGui::SameLine();
    ImGui::BeginChild("##BackendSettings", ImVec2(0.0f, 0.0f), true);
    ImGui::SetWindowFontScale(1.15f);
    ImGui::Text("OpenVR & OpenXR Runtime Backends");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Checkbox("Enable OpenVR Direct Stick Redirection Driver", &config.openvrDriverEnabled)) {
        actions.requestSaveConfig = true;
    }
    TextDisabledWrapped("Rotates your real controller's thumbstick/trackpad directly in SteamVR — zero controller unbinding needed.");

    ImGui::Spacing();
    if (ImGui::Checkbox("Enable OpenXR Thumbstick Redirection Layer", &config.openxrLayerEnabled)) {
        actions.requestSaveConfig = true;
    }
    TextDisabledWrapped("Automatically redirects left/right thumbstick & trackpad input inside OpenXR games.");

    ImGui::Spacing();
    if (ImGui::Checkbox("Auto-Mute OpenVR Driver while OpenXR Game is Active", &config.autoMuteOpenvrOnOpenxr)) {
        actions.requestSaveConfig = true;
    }
    TextDisabledWrapped("Prevents double stick rotation when playing OpenXR titles through SteamVR.");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Checkbox("Enable OpenXR Standalone Tracker Fallback", &config.openxrStandaloneFallback)) {
        actions.requestSaveConfig = true;
    }
    TextDisabledWrapped("If an OpenXR game launches while this app is closed, use XR_HTCX_vive_tracker_interaction directly.");

    ImGui::Spacing();
    ImGui::Text("Standalone OpenXR Fallback Role");
    constexpr const char* kFallbackRoles[] = {
        "/user/vive_tracker_htcx/role/waist",
        "/user/vive_tracker_htcx/role/chest",
        "/user/vive_tracker_htcx/role/left_foot",
        "/user/vive_tracker_htcx/role/right_foot",
        "/user/vive_tracker_htcx/role/left_shoulder",
        "/user/vive_tracker_htcx/role/right_shoulder"
    };
    constexpr const char* kFallbackNames[] = {
        "Waist / Hip (Recommended)",
        "Chest",
        "Left Foot",
        "Right Foot",
        "Left Shoulder",
        "Right Shoulder"
    };
    int roleIdx = 0;
    for (int i = 0; i < 6; ++i) {
        if (config.openxrFallbackRolePath == kFallbackRoles[i]) {
            roleIdx = i;
            break;
        }
    }
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##StandaloneXrRole", &roleIdx, kFallbackNames, 6)) {
        config.openxrFallbackRolePath = kFallbackRoles[roleIdx];
        actions.requestSaveConfig = true;
    }

    ImGui::EndChild();
}

void DashboardUI::RenderDiagnosticsTab(const TelemetrySnapshot& telemetry, const AppConfig& config) {
    const float halfW = (ImGui::GetContentRegionAvail().x - 14.0f) * 0.5f;

    ImGui::BeginChild("##DiagLeft", ImVec2(halfW, 0.0f), true);
    ImGui::SetWindowFontScale(1.15f);
    ImGui::Text("Installation & Runtime Status");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::Spacing();

    const ImVec4 okCol(0.20f, 0.83f, 0.60f, 1.0f);
    const ImVec4 warnCol(0.98f, 0.75f, 0.14f, 1.0f);

    ImGui::TextColored(openvrDriverRegistered_ ? okCol : warnCol,
                       "OpenVR Driver (00hiplocomotion): %s",
                       openvrDriverRegistered_ ? "Registered in openvrpaths.vrpath" : "Not found in openvrpaths.vrpath");
    if (!openvrDriverPathFound_.empty()) {
        ImGui::TextDisabled("Path: %s", openvrDriverPathFound_.c_str());
    }
    ImGui::Text("Direct Input Hooks: %s  |  Tracked Sticks: %u  |  Redirects: %llu",
                telemetry.openvrStatus.hooksInstalled ? "Active" : "Waiting for SteamVR",
                telemetry.openvrStatus.trackedStickCount,
                static_cast<unsigned long long>(telemetry.openvrStatus.redirectCount));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const bool xrReg = openxrLayerRegisteredHklm_ || openxrLayerRegisteredHkcu_;
    ImGui::TextColored(xrReg ? okCol : warnCol,
                       "OpenXR Implicit API Layer: %s",
                       xrReg ? "Registered in Windows Registry" : "Not Registered");
    if (!openxrManifestPathFound_.empty()) {
        ImGui::TextWrapped("Manifest: %s", openxrManifestPathFound_.c_str());
    }
    ImGui::Text("OpenXR Active Application: %s",
                telemetry.openxrLayerAlive ? telemetry.openxrStatus.activeAppName : "None running");
    ImGui::Text("OpenXR Redirected Stick Queries: %llu",
                static_cast<unsigned long long>(telemetry.openxrStatus.redirectCount));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const std::string cfgPath = screenshotMode_
        ? "%APPDATA%\\HipLocomotionVR\\config.json"
        : GetDefaultConfigPath().string();
    ImGui::TextDisabled("Saved Config Path:");
    ImGui::TextWrapped("%s", cfgPath.c_str());
    ImGui::Text("Saved Calibration: %s",
                screenshotMode_ ? "LHR-DEMO-WAIST"
                : (config.hasSavedCalibration ? config.calibratedTrackerSerial.c_str() : "Not yet calibrated"));

    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##DiagRight", ImVec2(0.0f, 0.0f), true);
    ImGui::SetWindowFontScale(1.15f);
    ImGui::Text("Quick Usage Guide (Zero Binding Edits!)");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(ImVec4(0.13f, 0.83f, 0.93f, 1.0f), "1. Zero Controller Unbinding (OpenVR & OpenXR)");
    ImGui::TextWrapped(
        "Both the OpenVR driver (00hiplocomotion) and the OpenXR API layer rotate your real controller's "
        "thumbstick/trackpad directly in place. You never need to unbind your joystick position in SteamVR bindings! "
        "Just set your game's locomotion direction to Head / HMD."
    );

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.20f, 0.83f, 0.60f, 1.0f), "2. Instant On / Off Toggle");
    ImGui::TextWrapped(
        "Use the 'Hip Locomotion' toggle switch in the top bar anytime inside VR to flip between hip-oriented "
        "locomotion and standard native controller movement instantly. Stick rotation also pauses automatically "
        "whenever the SteamVR Dashboard is open."
    );

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.98f, 0.75f, 0.14f, 1.0f), "3. 3-Second Recalibrate Timer");
    ImGui::TextWrapped(
        "Click 'Recalibrate (3s)' to start a 3-second countdown. You can close the dashboard immediately while "
        "it counts down, stand straight looking forward, and it will lock in your hip alignment with a floating VR "
        "HUD confirmation and gentle haptic pulse — works at any tracker angle and while crouching."
    );

    ImGui::EndChild();
}

} // namespace hiploco::app
