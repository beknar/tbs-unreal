# Shared by the build and package scripts. The engine install is used by other projects: it is
# only ever run from here, never written to.
$repo = Split-Path -Parent $PSScriptRoot
$ue = "E:\Program Files\Epic Games\UE_5.9"
$project = "$repo\TBS.uproject"

# UE's SwarmInterface rules ask for a .NET Framework SDK even though that module is precompiled.
# Without one installed, point the build at a stand-in SDK folder, for this process only.
if (-not (Test-Path "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Microsoft SDKs\NETFXSDK\4.6.2") -and -not $env:UE_SDKS_ROOT) {
    $sdk = Join-Path $env:TEMP "tbs_autosdk"
    $kit = "$sdk\HostWin64\Win64\Windows Kits\NETFXSDK\4.6.2"
    New-Item -ItemType Directory -Force "$kit\Include\um", "$kit\Lib\um\x64" | Out-Null
    Set-Content "$kit\Include\um\mscoree.h" "// stand-in for UnrealBuildTool"
    $env:UE_SDKS_ROOT = $sdk
}

function Get-OpenEditor {
    # Only an editor that has this project open is in the way.
    Get-CimInstance Win32_Process -Filter "Name like 'UnrealEditor%'" |
        Where-Object { $_.CommandLine -and $_.CommandLine.Replace('/', '\') -like "*$project*" }
}
