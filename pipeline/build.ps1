# Build the C++ module: pipeline\build.ps1 [-Target TBSEditor|TBS] [-Config Development|Shipping]
param([string]$Target = "TBSEditor", [string]$Config = "Development")
. "$PSScriptRoot\common.ps1"
if ($Target -eq "TBSEditor" -and (Get-OpenEditor)) { "close this project's editor first"; exit 1 }
# Marketplace plugins installed in the engine without source stop the build tool. Leave them out
# of this build; nothing here uses them.
$skip = Get-ChildItem "$ue\Engine\Plugins\Marketplace" -Recurse -Depth 2 -Filter *.uplugin -ErrorAction SilentlyContinue |
    Where-Object { -not (Test-Path (Join-Path $_.DirectoryName "Source")) } | ForEach-Object { "-DisablePlugin=$($_.BaseName)" }
& "$ue\Engine\Build\BatchFiles\Build.bat" $Target Win64 $Config "-Project=$project" -WaitMutex -NoHotReloadFromIDE @skip
exit $LASTEXITCODE
