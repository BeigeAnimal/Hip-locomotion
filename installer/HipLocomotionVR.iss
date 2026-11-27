; Hip Locomotion VR 2.1 - Windows Installer Script (Inno Setup 6)
; Installs the SteamVR Dashboard Tab App, Zero-Unbinding OpenVR Input Driver (00hiplocomotion),
; OpenXR Implicit API Layer, and cleanly registers/unregisters all VR runtimes.

#define MyAppName "Hip Locomotion VR"
#define MyAppVersion "2.1.1"
#define MyAppPublisher "Hip Locomotion VR Contributors"
#define MyAppExeName "HipLocomotionApp.exe"

#ifndef StageDir
  #define StageDir "..\build\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
AppId={{8F64D4A2-7D3B-4E12-9A61-31B24B89E901}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\HipLocomotionVR
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
LicenseFile=..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=HipLocomotionVR-Setup-{#MyAppVersion}
SetupIconFile=hiplocomotion.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Full Installation (OpenVR + OpenXR + SteamVR Dashboard Tab)"
Name: "openvr_only"; Description: "OpenVR / SteamVR Only"
Name: "openxr_only"; Description: "OpenXR + Dashboard Only"
Name: "custom"; Description: "Custom Installation"; Flags: iscustom

[Components]
Name: "app"; Description: "SteamVR Dashboard Tab & Desktop Companion App (Required)"; Types: full openvr_only openxr_only custom; Flags: fixed
Name: "openvr"; Description: "OpenVR / SteamVR Direct Input Driver (Zero controller unbinding needed)"; Types: full openvr_only
Name: "openxr"; Description: "OpenXR Implicit API Layer (Automatic thumbstick redirection in OpenXR games)"; Types: full openxr_only

[Tasks]
Name: "autolaunch"; Description: "Auto-launch Hip Locomotion Dashboard tab when SteamVR starts"; GroupDescription: "SteamVR Integration:"; Components: app
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Core Dashboard App & Setup Helper
Source: "{#StageDir}\HipLocomotionApp.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#StageDir}\openvr_api.dll"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#StageDir}\HipLocomotionSetup.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#StageDir}\resources\*"; DestDir: "{app}\resources"; Components: app; Flags: ignoreversion recursesubdirs createallsubdirs

; OpenVR SteamVR Direct Input Driver (00hiplocomotion)
Source: "{#StageDir}\driver\*"; DestDir: "{app}\driver"; Components: openvr; Flags: ignoreversion recursesubdirs createallsubdirs

; OpenXR Implicit API Layer
Source: "{#StageDir}\openxr\*"; DestDir: "{app}\openxr"; Components: openxr; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
; Register OpenVR driver in openvrpaths.vrpath
Filename: "{app}\HipLocomotionSetup.exe"; Parameters: "--install-openvr-driver ""{app}\driver\00hiplocomotion"""; Components: openvr; Flags: runhidden waituntilterminated; StatusMsg: "Registering OpenVR direct input driver with SteamVR..."

; Register SteamVR overlay manifest (with optional auto-launch)
Filename: "{app}\HipLocomotionSetup.exe"; Parameters: "--install-vrmanifest ""{app}\resources\hiplocomotion.vrmanifest"" --autolaunch"; Components: app; Tasks: autolaunch; Flags: runhidden waituntilterminated; StatusMsg: "Registering SteamVR Dashboard tab (auto-launch enabled)..."
Filename: "{app}\HipLocomotionSetup.exe"; Parameters: "--install-vrmanifest ""{app}\resources\hiplocomotion.vrmanifest"""; Components: app; Tasks: not autolaunch; Flags: runhidden waituntilterminated; StatusMsg: "Registering SteamVR Dashboard tab..."

; Register OpenXR implicit API layer in Khronos OpenXR Registry
Filename: "{app}\HipLocomotionSetup.exe"; Parameters: "--install-openxr-layer ""{app}\openxr\XR_APILAYER_HIPLOCOMOTION_redirect.json"""; Components: openxr; Flags: runhidden waituntilterminated; StatusMsg: "Registering OpenXR implicit API layer..."

; Optional post-install launch
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\HipLocomotionSetup.exe"; Parameters: "--uninstall-openvr-driver --uninstall-vrmanifest --uninstall-openxr-layer"; Flags: runhidden waituntilterminated; RunOnceId: "UnregisterHipLocomotionVR"
