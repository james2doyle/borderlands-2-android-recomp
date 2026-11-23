<#
.SYNOPSIS
  One-shot setup: check prerequisites, fetch the ReXGlue SDK, recompile YOUR copy
  of the game's XEX, and build the PC executable. Run via build.bat.

.DESCRIPTION
  Nothing from the game is included in this repository. You must supply your own
  legally dumped copy of the game in .\game (see game\README.md).
  Steps:
    1. checks LLVM (clang/lld), CMake >= 3.25, Ninja, Windows SDK
    2. checks game\default.xex (and warns if its SHA-256 differs from the tested one)
    3. downloads rexglue-sdk 0.10.0 (win-amd64) and verifies its SHA-256
    4. runs `rexglue codegen` on YOUR xex -> generated\default  (~5-6 min)
    5. cmake --preset win-amd64-relwithdebinfo ; cmake --build   (~10-15 min)
  Afterwards run Play.bat.
#>
param(
  [switch]$ForceCodegen,
  [switch]$SkipBuild,
  [string]$Preset = 'win-amd64-relwithdebinfo'
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

$SdkUrl    = 'https://github.com/rexglue/rexglue-sdk/releases/download/v0.10.0/rexglue-sdk-0.10.0-win-amd64.zip'
$SdkSha256 = 'AD4485DA853FBE932E9F5DBB643F9B5FE85DC73775EBBAD4DF6879FE6DF0C11B'
$SdkDir    = Join-Path $Root 'tools\rexglue-sdk-bin\win-amd64'
# Tested Xbox 360 Borderlands 2 build (Title ID 0x5454087C).
$TestedXex = '0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16'
$Llvm      = 'C:\Program Files\LLVM\bin'

function Fail($m) { Write-Host "ERROR: $m" -ForegroundColor Red; exit 1 }
function Step($m) { Write-Host "==> $m" -ForegroundColor Cyan }

Step 'Checking prerequisites'
$missing = @()
if (-not (Test-Path "$Llvm\clang++.exe")) { $missing += 'LLVM/Clang at C:\Program Files\LLVM (winget install LLVM.LLVM)' }
if (-not (Test-Path "$Llvm\lld-link.exe")) { $missing += 'lld-link (part of LLVM)' }
$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmake) { $missing += 'CMake >= 3.25 (winget install Kitware.CMake)' }
else {
  $v = [version](((& cmake --version)[0] -split ' ')[-1] -replace '-.*$','')
  if ($v -lt [version]'3.25') { $missing += "CMake >= 3.25 (found $v)" }
}
if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) { $missing += 'Ninja (winget install Ninja-build.Ninja)' }
if (-not (Test-Path 'C:\Program Files (x86)\Windows Kits\10\Include')) { $missing += 'Windows 10/11 SDK + MSVC build tools (Visual Studio Build Tools, "Desktop development with C++")' }
if ($missing) { Fail ("missing prerequisites:`n  - " + ($missing -join "`n  - ")) }
$env:PATH = "$Llvm;$env:PATH"

Step 'Checking game files'
$xex = Get-ChildItem (Join-Path $Root 'game') -Filter 'default.xex' -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $xex) { Fail 'game\default.xex not found. Copy your own dumped game files into .\game (see game\README.md).' }
if (-not (Test-Path (Join-Path $Root 'game\WillowGame'))) { Write-Warning 'game\WillowGame not found - the build will work but the game will not run without its data.' }
$h = (Get-FileHash $xex.FullName -Algorithm SHA256).Hash
if ($h -ne $TestedXex) {
  Write-Warning "default.xex SHA-256 is $h; the tested Borderlands 2 build is $TestedXex. Other versions, title updates, or regions may need different functions_gaps.toml entries (see game\README.md)."
}

Step 'ReXGlue SDK 0.10.0'
$rex = Get-ChildItem $SdkDir -Recurse -Filter rexglue.exe -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $rex) {
  New-Item -ItemType Directory -Force $SdkDir | Out-Null
  $zip = Join-Path $Root 'tools\rexglue-sdk-0.10.0-win-amd64.zip'
  if (-not (Test-Path $zip)) { Write-Host "downloading $SdkUrl"; Invoke-WebRequest -Uri $SdkUrl -OutFile $zip }
  $zh = (Get-FileHash $zip -Algorithm SHA256).Hash
  if ($zh -ne $SdkSha256) { Remove-Item $zip; Fail "SDK zip hash mismatch ($zh). Deleted; re-run to download again." }
  Expand-Archive -Path $zip -DestinationPath $SdkDir -Force
  $rex = Get-ChildItem $SdkDir -Recurse -Filter rexglue.exe | Select-Object -First 1
  if (-not $rex) { Fail 'rexglue.exe not found after extracting the SDK zip.' }
}
$SdkPrefix = Split-Path -Parent (Split-Path -Parent $rex.FullName)   # folder containing bin\
Write-Host "SDK: $SdkPrefix"

if (Get-Process -Name borderlands -ErrorAction SilentlyContinue) { Fail 'borderlands.exe is running - close the game before building.' }

Step 'Recompiling your default.xex (rexglue codegen, ~5-6 minutes)'
if ($ForceCodegen -or -not (Test-Path (Join-Path $Root 'generated\default\sources.cmake'))) {
  & $rex.FullName codegen (Join-Path $Root 'borderlands_manifest.toml') --ignore-stamp
  if ($LASTEXITCODE -ne 0) { Fail "codegen failed (exit $LASTEXITCODE)" }
} else { Write-Host 'generated\default already present (use -ForceCodegen to redo)' }

if ($SkipBuild) { Write-Host 'Skipping build (-SkipBuild).'; exit 0 }

Step "Configuring ($Preset)"
& cmake --preset $Preset "-DCMAKE_PREFIX_PATH=$($SdkPrefix -replace '\\','/')"
if ($LASTEXITCODE -ne 0) { Fail 'cmake configure failed' }
Step 'Building (10-15 minutes on a fast PC)'
& cmake --build --preset $Preset
if ($LASTEXITCODE -ne 0) { Fail 'build failed' }

$exe = Join-Path $Root "out\build\$Preset\borderlands.exe"
if (-not (Test-Path $exe)) { Fail "build finished but $exe is missing" }
Step "Done. Start the game with Play.bat"
