param(
    [string]$BuildDir = "$PSScriptRoot\..\build",
    [string]$Config = "Release",
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path "$PSScriptRoot\..").Path

function Import-VcVars64 {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vcvars = $null
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
        if ($vsPath) {
            $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $candidate) { $vcvars = $candidate }
        }
    }
    if (-not $vcvars) {
        throw "Could not find a Visual Studio installation with C++ x64 build tools."
    }
    Write-Host "==> Importing MSVC x64 toolchain from $vcvars" -ForegroundColor Cyan
    $envLines = cmd /c "`"$vcvars`" >nul 2>&1 && set"
    if ($LASTEXITCODE -ne 0) { throw "Failed to run vcvars64.bat" }
    foreach ($line in $envLines) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) {
            $k = $line.Substring(0, $eq)
            $v = $line.Substring($eq + 1)
            [System.Environment]::SetEnvironmentVariable($k, $v, "Process")
        }
    }
}

$useNinja = [bool](Get-Command ninja -ErrorAction SilentlyContinue)
if (Test-Path $BuildDir) {
    Remove-Item -Recurse -Force $BuildDir
}

if ($useNinja) {
    Import-VcVars64
    Write-Host "==> Configuring CMake project (Ninja / $Config)..." -ForegroundColor Cyan
    cmake -S $RepoRoot -B $BuildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config" -DCMAKE_POLICY_DEFAULT_CMP0141=NEW -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

    Write-Host "==> Building all targets..." -ForegroundColor Cyan
    cmake --build $BuildDir --parallel
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }

    if (-not $SkipTests) {
        Write-Host "==> Running automated test suite..." -ForegroundColor Cyan
        ctest --test-dir $BuildDir --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "Automated tests failed" }
    }
    $BinDir = Join-Path $BuildDir "bin"
} else {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
    Write-Host "==> Configuring CMake project (Visual Studio / $Config)..." -ForegroundColor Cyan
    cmake -S $RepoRoot -B $BuildDir -A x64 "-DCMAKE_GENERATOR_INSTANCE=$vsPath"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

    Write-Host "==> Building all targets ($Config)..." -ForegroundColor Cyan
    cmake --build $BuildDir --config $Config --parallel
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }

    if (-not $SkipTests) {
        Write-Host "==> Running automated test suite..." -ForegroundColor Cyan
        ctest --test-dir $BuildDir -C $Config --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "Automated tests failed" }
    }
    $BinDir = Join-Path $BuildDir "bin\$Config"
}

Write-Host "==> Staging distribution payload from $BinDir ..." -ForegroundColor Cyan
$StageDir = Join-Path $BuildDir "stage"
if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
New-Item -ItemType Directory -Path $StageDir | Out-Null

Copy-Item "$BinDir\HipLocomotionApp.exe" $StageDir
Copy-Item "$BinDir\openvr_api.dll" $StageDir
Copy-Item "$BinDir\HipLocomotionSetup.exe" $StageDir
Copy-Item -Recurse "$BinDir\resources" "$StageDir\resources"
Copy-Item -Recurse "$BinDir\driver" "$StageDir\driver"
Copy-Item -Recurse "$BinDir\openxr" "$StageDir\openxr"

Write-Host "==> Building Inno Setup 6 installer..." -ForegroundColor Cyan
$IsccCmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
if ($IsccCmd) {
    $Iscc = $IsccCmd.Source
} elseif (Test-Path "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") {
    $Iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
} else {
    throw "ISCC.exe (Inno Setup 6) not found in PATH or LocalAppData."
}

$DistDir = Join-Path $RepoRoot "dist"
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

& $Iscc "/DStageDir=$StageDir" "/DOutputDir=$DistDir" "$PSScriptRoot\HipLocomotionVR.iss"
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }

Write-Host "==> Installer built successfully in $DistDir" -ForegroundColor Green
Get-ChildItem $DistDir | Format-Table Name, Length, LastWriteTime -AutoSize
