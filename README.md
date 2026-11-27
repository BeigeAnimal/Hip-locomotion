# Hip Locomotion VR (Zero-Unbind OpenVR + OpenXR)

A modernized fork of [`ju1ce/Simple-OpenVR-Bridge-Driver` (`hip-locomotion` branch)](https://github.com/ju1ce/Simple-OpenVR-Bridge-Driver/tree/hip-locomotion) (originally based on [`terminal29/Simple-OpenVR-Driver-Tutorial`](https://github.com/terminal29/Simple-OpenVR-Driver-Tutorial)), rebuilt from the ground up with **zero controller unbinding** for both **OpenVR** and **OpenXR**, a native **SteamVR Dashboard Tab** with tracker selection and visual tracker role previews, a **3-second Recalibrate timer**, gimbal-lock-free orientation math, and a one-click Windows installer.

> [!NOTE]
> ### AI-Assisted Development Disclaimer
>I'm sorry for everyone's code I touched with AI I just wanted hip locomotion that wasn't scuffed, supported OpenXR, and I had a subsciption to Antigravity. Minimal testing was done on a Q3, I loaded VRChat, Compound, and Bonelabs just to make it worked with OpenVR and XR
> 
> Significant portions of this modernized v2.x fork — including the OpenVR `IVRDriverInput` hook driver (`driver_00hiplocomotion`), the OpenXR implicit API layer (`XR_APILAYER_HIPLOCOMOTION_redirect`), the DirectX 11 + Dear ImGui SteamVR Dashboard Tab UI, the gimbal-lock-free calibration math, the Inno Setup installer, and the automated unit/integration test suite — were developed with AI assistance using **Google Gemini 4** (via **Google Antigravity**).
>
> While all components compile cleanly and pass automated unit and mock-runtime integration tests, VR runtimes, drivers, and headsets vary widely across setups. Please review the code, test carefully on your hardware, and report any issues you encounter.

## Screenshots

| Trackers & Role Preview | Locomotion Settings | OpenVR / OpenXR Setup & Diagnostics |
| :---: | :---: | :---: |
| <img src="docs/screenshots/dashboard-trackers.png" alt="Trackers and Role Preview" width="420"> | <img src="docs/screenshots/dashboard-settings.png" alt="Locomotion Settings" width="420"> | <img src="docs/screenshots/dashboard-setup.png" alt="OpenVR and OpenXR Diagnostics" width="420"> |

## Key Features

- **Zero Controller Unbinding in OpenVR (`driver_00hiplocomotion`)**:
  - Uses MinHook to intercept `IVRDriverInput::CreateScalarComponent` / `UpdateScalarComponent` across `IVRDriverInput_001` through `IVRDriverInput_009` (including SteamVR 2.x's `IVRDriverInput_005` / `CVRDriverInputLatest` used by `oculus`, `lighthouse`, `vrlink`, and `VirtualDesktop`).
  - Rotates your physical controller's thumbstick/trackpad in place — works in **every OpenVR game** without editing SteamVR bindings or unbinding your joystick position.
  - Dynamically keeps held sticks rotated as you turn your head or hips, pauses automatically while the SteamVR Dashboard is open, and auto-mutes whenever an OpenXR game is actively handled by our OpenXR layer.
- **OpenXR Hip Locomotion (`XR_APILAYER_HIPLOCOMOTION_redirect`)**:
  - Implicit OpenXR API layer that automatically intercepts and rotates movement thumbstick/trackpad inputs (`Vector2f` **and** split `Float` X/Y bindings) in OpenXR games with zero binding changes.
  - Includes optional standalone `XR_HTCX_vive_tracker_interaction` fallback if you launch an OpenXR game without running the companion app.
- **SteamVR Dashboard Tab & Desktop Companion (`HipLocomotionApp`)**:
  - **Instant Hip Locomotion Toggle Switch**: Flip seamlessly between hip-oriented locomotion and standard native controller movement anytime inside VR.
  - **3-Second Recalibrate Timer**: Click **Recalibrate (3s)** instead of overwriting calibration every time you open/close the SteamVR Dashboard. Stand straight looking forward — if you close the dashboard during the countdown, a floating VR HMD toast counts down `3... 2... 1... Calibrated!` with gentle controller haptic pulses.
  - **Tracker Selector & Tracker Roles Preview**: Choose **Auto-Select (SteamVR Waist Role)** or any individual connected tracker (Vive Tracker, Tundra, SlimeVR, AprilTag, owoTrack, or optionally a spare controller). Displays assigned SteamVR roles on an interactive body silhouette map and role detail panel, plus a live Heading Compass & Stick Redirect Visualizer.
- **Gimbal-Lock-Free Orientation Math**:
  - Captures calibrated tracker-local forward **and** right vectors, supporting any tracker mounting orientation (belt, sideways, back, pocket tilt) without yaw flips while crouching, bending, or leaning.
- **Windows Installer (`HipLocomotionVR-Setup-2.1.1.exe`)**:
  - Inno Setup 6 installer with selectable components (Dashboard App, OpenVR Direct Input Driver, OpenXR Implicit API Layer), optional SteamVR auto-launch, and clean uninstallation.

## Quick Usage (OpenVR & OpenXR)

1. Run `HipLocomotionVR-Setup-2.1.1.exe` (keep **OpenVR** and **OpenXR** checked) and restart SteamVR.
2. Open the **Hip Locomotion** tab in your SteamVR Dashboard.
3. Choose your tracker (or leave on **Auto-Select (SteamVR Waist Role)**) and toggle **Hip Locomotion ON**.
4. Click **Recalibrate (3s)**, stand straight looking forward (you can close the dashboard immediately while the timer counts down), and wait for the confirmation pulse.
5. Set your game's movement direction to **Head / HMD** and play — no SteamVR binding edits or controller unbinding required!

## Building from Source

Requirements: Windows 10/11 x64, Visual Studio 2019/2022/2026 (C++20 desktop workload), CMake 3.20+, Ninja (optional, auto-detected), and Inno Setup 6 (`ISCC.exe`) for packaging the installer.

```powershell
# Clone with all third-party SDK submodules
git clone --recursive https://github.com/<your-username>/<your-fork>.git
cd <your-fork>

# Build Release x64, run all unit & integration tests, and build the Windows installer
.\installer\build_installer.ps1
```

The compiled installer is output to `dist\HipLocomotionVR-Setup-2.1.1.exe`.

## Contributors & Attribution

- **AI Contributor:** **Google Gemini 4** (via **Google Antigravity**) — credited via GitHub `Co-authored-by` commit trailers (`gemini-code-assist[bot]`)
- **Upstream Authors:**
  - [ju1ce](https://github.com/ju1ce) — original `Simple-OpenVR-Bridge-Driver` (`hip-locomotion` branch)
  - [Korejan](https://github.com/korejan) — original hip-locomotion SteamVR input assistance
  - [Jacob Hilton (Terminal29)](https://github.com/terminal29) — original `Simple-OpenVR-Driver-Tutorial`

## License

MIT License — see [LICENSE](LICENSE) for full details and third-party dependency licenses.
