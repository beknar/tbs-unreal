# Run a Python script in this project's editor without a window: pipeline\editor_script.ps1 <script.py> [-City warsaw]
param([Parameter(Mandatory)][string]$Script, [string]$City = "")
. "$PSScriptRoot\common.ps1"
# Scripts for different cities, and a preview, can run side by side.
if (Get-OpenEditor | Where-Object { $_.CommandLine -notmatch '-run=pythonscript|-game' }) { "close this project's editor first"; exit 1 }
$path = (Resolve-Path $Script).Path
$log = "$repo\Saved\Logs\$([IO.Path]::GetFileNameWithoutExtension($path))$($City ? "_$City" : '').log"
if ($City) { $env:TBS_CITY = $City }
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project -run=pythonscript "-script=$path" -AllowCommandletRendering -unattended -nosplash -nopause "-abslog=$log" > $null
$code = $LASTEXITCODE
Select-String -Path $log -Pattern 'LogPython|: Error: ' | Select-Object -Last 40 | ForEach-Object { $_.Line }
"exit $code, log: $log"
exit $code
