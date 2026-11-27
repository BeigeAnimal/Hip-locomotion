#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "hiploco/TrackerRoles.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>

namespace fs = std::filesystem;

namespace {

constexpr const wchar_t* kOpenXrImplicitKey = L"SOFTWARE\\Khronos\\OpenXR\\1\\ApiLayers\\Implicit";
constexpr const char* kOpenXrManifestFileName = "XR_APILAYER_HIPLOCOMOTION_redirect.json";
constexpr const char* kAppKey = "hiplocomotion.vr.overlay";

fs::path GetOpenVrPathsFile() {
    PWSTR localAppData = nullptr;
    fs::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        result = fs::path(localAppData) / "openvr" / "openvrpaths.vrpath";
        CoTaskMemFree(localAppData);
    }
    return result;
}

bool LoadJsonFile(const fs::path& p, nlohmann::json& out) {
    try {
        if (!fs::exists(p)) {
            return false;
        }
        std::ifstream f(p);
        if (!f.is_open()) {
            return false;
        }
        f >> out;
        return out.is_object();
    } catch (...) {
        return false;
    }
}

bool SaveJsonFile(const fs::path& p, const nlohmann::json& j) {
    try {
        if (p.has_parent_path()) {
            fs::create_directories(p.parent_path());
        }
        const fs::path tmp = p.wstring() + L".tmp";
        {
            std::ofstream f(tmp, std::ios::trunc);
            if (!f.is_open()) {
                return false;
            }
            f << j.dump(3) << "\n";
        }
        std::error_code ec;
        fs::rename(tmp, p, ec);
        if (ec) {
            fs::copy_file(tmp, p, fs::copy_options::overwrite_existing, ec);
            fs::remove(tmp, ec);
        }
        return !ec;
    } catch (...) {
        return false;
    }
}

fs::path FindSteamConfigDir() {
    // 1. Prefer SteamVR's own openvrpaths.vrpath "config" entry
    nlohmann::json vrPaths;
    if (LoadJsonFile(GetOpenVrPathsFile(), vrPaths) && vrPaths.contains("config") && vrPaths["config"].is_array()) {
        for (const auto& entry : vrPaths["config"]) {
            if (entry.is_string()) {
                fs::path candidate(entry.get<std::string>());
                if (fs::exists(candidate)) {
                    return candidate;
                }
            }
        }
    }

    // 2. Fallback: query HKCU\Software\Valve\Steam\SteamPath
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH] = {};
        DWORD size = sizeof(buf);
        if (RegQueryValueExW(hKey, L"SteamPath", nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &size) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            fs::path candidate = fs::path(buf) / "config";
            if (fs::exists(candidate)) {
                return candidate;
            }
        } else {
            RegCloseKey(hKey);
        }
    }

    // 3. Common Windows default
    fs::path def = "C:\\Program Files (x86)\\Steam\\config";
    if (fs::exists(def)) {
        return def;
    }
    return {};
}

bool InstallOpenVrDriver(const fs::path& driverDir) {
    const fs::path vrPathsFile = GetOpenVrPathsFile();
    if (vrPathsFile.empty()) {
        std::cerr << "[Setup] Could not resolve LocalAppData path.\n";
        return false;
    }

    nlohmann::json j;
    if (!LoadJsonFile(vrPathsFile, j)) {
        j = {
            {"config", nlohmann::json::array()},
            {"external_drivers", nlohmann::json::array()},
            {"jsonid", "vrpathreg"},
            {"log", nlohmann::json::array()},
            {"runtime", nlohmann::json::array()},
            {"version", 1}
        };
    }

    if (!j.contains("external_drivers") || !j["external_drivers"].is_array()) {
        j["external_drivers"] = nlohmann::json::array();
    }

    // Remove stale previous hiplocomotion registrations
    auto& drivers = j["external_drivers"];
    nlohmann::json cleaned = nlohmann::json::array();
    for (const auto& entry : drivers) {
        if (!entry.is_string()) continue;
        const std::string lower = hiploco::ToLowerCopy(entry.get<std::string>());
        if (lower.find("hiplocomotion") != std::string::npos) {
            continue;
        }
        cleaned.push_back(entry);
    }

    std::error_code ec;
    fs::path absDir = fs::weakly_canonical(driverDir, ec);
    if (ec) absDir = fs::absolute(driverDir);
    cleaned.push_back(absDir.string());
    j["external_drivers"] = cleaned;

    if (!SaveJsonFile(vrPathsFile, j)) {
        std::cerr << "[Setup] Failed writing openvrpaths.vrpath\n";
        return false;
    }

    // Ensure driver is enabled, high priority (loads before VirtualDesktop/vrlink/oculus/lighthouse), and not blocked
    const fs::path steamCfg = FindSteamConfigDir();
    if (!steamCfg.empty()) {
        const fs::path settingsFile = steamCfg / "steamvr.vrsettings";
        nlohmann::json settings;
        if (LoadJsonFile(settingsFile, settings)) {
            settings["driver_00hiplocomotion"]["enable"] = true;
            settings["driver_00hiplocomotion"]["blocked_by_safe_mode"] = false;
            settings["driver_00hiplocomotion"]["loadPriority"] = 1000;
            SaveJsonFile(settingsFile, settings);
        }
    }

    std::cout << "[Setup] Registered OpenVR driver: " << absDir.string() << "\n";
    return true;
}

bool UninstallOpenVrDriver() {
    const fs::path vrPathsFile = GetOpenVrPathsFile();
    nlohmann::json j;
    if (!LoadJsonFile(vrPathsFile, j)) {
        return true;
    }

    if (j.contains("external_drivers") && j["external_drivers"].is_array()) {
        nlohmann::json cleaned = nlohmann::json::array();
        for (const auto& entry : j["external_drivers"]) {
            if (!entry.is_string()) continue;
            const std::string lower = hiploco::ToLowerCopy(entry.get<std::string>());
            if (lower.find("hiplocomotion") != std::string::npos) {
                continue;
            }
            cleaned.push_back(entry);
        }
        j["external_drivers"] = cleaned;
        SaveJsonFile(vrPathsFile, j);
    }
    std::cout << "[Setup] Unregistered OpenVR driver.\n";
    return true;
}

bool InstallVrManifest(const fs::path& manifestPath, bool autoLaunch) {
    const fs::path steamCfg = FindSteamConfigDir();
    if (steamCfg.empty()) {
        std::cout << "[Setup] Steam config directory not found; skipping SteamVR manifest registration.\n";
        return true;
    }

    std::error_code ec;
    fs::path absManifest = fs::weakly_canonical(manifestPath, ec);
    if (ec) absManifest = fs::absolute(manifestPath);

    // Register in SteamVR appconfig.json
    const fs::path appCfgFile = steamCfg / "appconfig.json";
    nlohmann::json appCfg;
    if (!LoadJsonFile(appCfgFile, appCfg)) {
        appCfg = {{"manifest_paths", nlohmann::json::array()}};
    }
    if (!appCfg.contains("manifest_paths") || !appCfg["manifest_paths"].is_array()) {
        appCfg["manifest_paths"] = nlohmann::json::array();
    }

    nlohmann::json cleaned = nlohmann::json::array();
    for (const auto& entry : appCfg["manifest_paths"]) {
        if (!entry.is_string()) continue;
        const std::string lower = hiploco::ToLowerCopy(entry.get<std::string>());
        if (lower.find("hiplocomotion.vrmanifest") != std::string::npos) {
            continue;
        }
        cleaned.push_back(entry);
    }
    cleaned.push_back(absManifest.string());
    appCfg["manifest_paths"] = cleaned;
    SaveJsonFile(appCfgFile, appCfg);

    // Configure auto-launch preference in steamvr.vrsettings (and clean up any legacy invalid key)
    const fs::path settingsFile = steamCfg / "steamvr.vrsettings";
    nlohmann::json settings;
    if (LoadJsonFile(settingsFile, settings)) {
        if (settings.contains("applications") && settings["applications"].is_object()) {
            settings["applications"].erase(kAppKey);
            if (settings["applications"].empty()) {
                settings.erase("applications");
            }
        }
        settings["autolaunch"][kAppKey] = autoLaunch;
        SaveJsonFile(settingsFile, settings);
    }

    std::cout << "[Setup] Registered SteamVR overlay manifest (autolaunch=" << (autoLaunch ? "true" : "false") << "): "
              << absManifest.string() << "\n";
    return true;
}

bool UninstallVrManifest() {
    const fs::path steamCfg = FindSteamConfigDir();
    if (steamCfg.empty()) {
        return true;
    }

    const fs::path appCfgFile = steamCfg / "appconfig.json";
    nlohmann::json appCfg;
    if (LoadJsonFile(appCfgFile, appCfg) && appCfg.contains("manifest_paths") && appCfg["manifest_paths"].is_array()) {
        nlohmann::json cleaned = nlohmann::json::array();
        for (const auto& entry : appCfg["manifest_paths"]) {
            if (!entry.is_string()) continue;
            const std::string lower = hiploco::ToLowerCopy(entry.get<std::string>());
            if (lower.find("hiplocomotion.vrmanifest") != std::string::npos) {
                continue;
            }
            cleaned.push_back(entry);
        }
        appCfg["manifest_paths"] = cleaned;
        SaveJsonFile(appCfgFile, appCfg);
    }

    const fs::path settingsFile = steamCfg / "steamvr.vrsettings";
    nlohmann::json settings;
    if (LoadJsonFile(settingsFile, settings)) {
        if (settings.contains("applications") && settings["applications"].is_object()) {
            settings["applications"].erase(kAppKey);
        }
        if (settings.contains("autolaunch") && settings["autolaunch"].is_object()) {
            settings["autolaunch"].erase(kAppKey);
        }
        SaveJsonFile(settingsFile, settings);
    }
    std::cout << "[Setup] Unregistered SteamVR overlay manifest.\n";
    return true;
}

std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), len, nullptr, nullptr);
    return out;
}

void RemoveOpenXrValuesInHive(HKEY rootKey) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(rootKey, kOpenXrImplicitKey, 0, KEY_READ | KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return;
    }

    std::vector<std::wstring> toDelete;
    DWORD index = 0;
    wchar_t nameBuf[512];
    DWORD nameLen = 512;
    while (RegEnumValueW(hKey, index++, nameBuf, &nameLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        std::wstring ws(nameBuf, nameLen);
        std::string s = WideToUtf8(ws);
        if (hiploco::ToLowerCopy(s).find(hiploco::ToLowerCopy(kOpenXrManifestFileName)) != std::string::npos) {
            toDelete.push_back(ws);
        }
        nameLen = 512;
    }

    for (const auto& valName : toDelete) {
        RegDeleteValueW(hKey, valName.c_str());
    }
    RegCloseKey(hKey);
}

bool InstallOpenXrLayer(const fs::path& manifestJsonPath, bool preferHkcu) {
    std::error_code ec;
    fs::path absJson = fs::weakly_canonical(manifestJsonPath, ec);
    if (ec) absJson = fs::absolute(manifestJsonPath);
    const std::wstring valueName = absJson.wstring();

    // Try HKLM first unless --hkcu requested; fall back to HKCU if not elevated
    HKEY targetRoot = preferHkcu ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    HKEY hKey = nullptr;
    LONG res = RegCreateKeyExW(targetRoot, kOpenXrImplicitKey, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &hKey, nullptr);
    if (res != ERROR_SUCCESS && !preferHkcu) {
        targetRoot = HKEY_CURRENT_USER;
        res = RegCreateKeyExW(targetRoot, kOpenXrImplicitKey, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &hKey, nullptr);
    }
    if (res != ERROR_SUCCESS) {
        std::cerr << "[Setup] Failed opening Khronos OpenXR registry key (error " << res << ").\n";
        return false;
    }
    RegCloseKey(hKey);

    // Clean any old registrations in target hive before writing new path
    RemoveOpenXrValuesInHive(targetRoot);

    res = RegOpenKeyExW(targetRoot, kOpenXrImplicitKey, 0, KEY_WRITE, &hKey);
    if (res != ERROR_SUCCESS) {
        return false;
    }
    const DWORD enabledZero = 0; // Khronos OpenXR implicit layer spec: DWORD 0 = enabled, non-zero = disabled
    res = RegSetValueExW(hKey, valueName.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&enabledZero), sizeof(enabledZero));
    RegCloseKey(hKey);

    if (res != ERROR_SUCCESS) {
        std::cerr << "[Setup] Failed setting OpenXR implicit layer registry value (error " << res << ").\n";
        return false;
    }

    std::cout << "[Setup] Registered OpenXR implicit API layer in "
              << (targetRoot == HKEY_LOCAL_MACHINE ? "HKLM" : "HKCU")
              << ": " << absJson.string() << "\n";
    return true;
}

bool UninstallOpenXrLayer() {
    RemoveOpenXrValuesInHive(HKEY_LOCAL_MACHINE);
    RemoveOpenXrValuesInHive(HKEY_CURRENT_USER);
    std::cout << "[Setup] Unregistered OpenXR implicit API layer.\n";
    return true;
}

void PrintStatus() {
    std::cout << "=== Hip Locomotion VR Setup Status ===\n";

    // OpenVR Driver
    nlohmann::json vrPaths;
    bool drvFound = false;
    if (LoadJsonFile(GetOpenVrPathsFile(), vrPaths) && vrPaths.contains("external_drivers") && vrPaths["external_drivers"].is_array()) {
        for (const auto& entry : vrPaths["external_drivers"]) {
            if (entry.is_string() && hiploco::ToLowerCopy(entry.get<std::string>()).find("hiplocomotion") != std::string::npos) {
                std::cout << "OpenVR Driver: REGISTERED (" << entry.get<std::string>() << ")\n";
                drvFound = true;
            }
        }
    }
    if (!drvFound) {
        std::cout << "OpenVR Driver: NOT REGISTERED\n";
    }

    // OpenXR Layer
    auto checkHive = [](HKEY root, const char* label) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, kOpenXrImplicitKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
            return false;
        }
        bool found = false;
        DWORD idx = 0;
        wchar_t nameBuf[512];
        DWORD nameLen = 512;
        DWORD val = 0, valSz = sizeof(val);
        while (RegEnumValueW(hKey, idx++, nameBuf, &nameLen, nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &valSz) == ERROR_SUCCESS) {
            const std::string s = WideToUtf8(std::wstring(nameBuf, nameLen));
            if (hiploco::ToLowerCopy(s).find(hiploco::ToLowerCopy(kOpenXrManifestFileName)) != std::string::npos) {
                std::cout << "OpenXR Layer (" << label << "): " << (val == 0 ? "ENABLED" : "DISABLED") << " (" << s << ")\n";
                found = true;
            }
            nameLen = 512;
            valSz = sizeof(val);
        }
        RegCloseKey(hKey);
        return found;
    };
    const bool oxrHklm = checkHive(HKEY_LOCAL_MACHINE, "HKLM");
    const bool oxrHkcu = checkHive(HKEY_CURRENT_USER, "HKCU");
    if (!oxrHklm && !oxrHkcu) {
        std::cout << "OpenXR Layer: NOT REGISTERED\n";
    }
}

void PrintUsage() {
    std::cout << "HipLocomotionSetup - Registration helper for OpenVR Driver, SteamVR Overlay, and OpenXR API Layer\n"
              << "Usage:\n"
              << "  --install-openvr-driver <driver_dir>\n"
              << "  --uninstall-openvr-driver\n"
              << "  --install-vrmanifest <vrmanifest_path> [--autolaunch]\n"
              << "  --uninstall-vrmanifest\n"
              << "  --install-openxr-layer <layer_json_path> [--hkcu]\n"
              << "  --uninstall-openxr-layer\n"
              << "  --status\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    bool ok = true;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--install-openvr-driver" && i + 1 < argc) {
            ok &= InstallOpenVrDriver(argv[++i]);
        } else if (arg == "--uninstall-openvr-driver") {
            ok &= UninstallOpenVrDriver();
        } else if (arg == "--install-vrmanifest" && i + 1 < argc) {
            const fs::path manifestPath = argv[++i];
            bool autoLaunch = false;
            if (i + 1 < argc && std::string(argv[i + 1]) == "--autolaunch") {
                autoLaunch = true;
                ++i;
            }
            ok &= InstallVrManifest(manifestPath, autoLaunch);
        } else if (arg == "--uninstall-vrmanifest") {
            ok &= UninstallVrManifest();
        } else if (arg == "--install-openxr-layer" && i + 1 < argc) {
            const fs::path jsonPath = argv[++i];
            bool hkcu = false;
            if (i + 1 < argc && std::string(argv[i + 1]) == "--hkcu") {
                hkcu = true;
                ++i;
            }
            ok &= InstallOpenXrLayer(jsonPath, hkcu);
        } else if (arg == "--uninstall-openxr-layer") {
            ok &= UninstallOpenXrLayer();
        } else if (arg == "--status") {
            PrintStatus();
        } else {
            std::cerr << "Unknown or incomplete argument: " << arg << "\n";
            PrintUsage();
            return 1;
        }
    }

    return ok ? 0 : 1;
}
