# Take the TBSPerf pictures of a map without packaging it: pipeline\preview.ps1 -Map L_Buildings
# Uses the editor's uncooked content, so ignore its frame rates. Pictures go to Saved\preview\<map>.
param([Parameter(Mandatory)][string]$Map, [string]$Res = "1600x900", [int]$Settle = 6, [int]$Timeout = 540,
      # Compare settings: -Only 2_avenue+9_above -Cvars "r.X=1,r.Y=2" -Label name -Percent 67 -Measure 4
      [string]$Only = "", [string]$Cvars = "", [string]$Label = $Map, [int]$Percent = 100, [int]$Measure = 1, [string]$Seed = "", [switch]$Rooms, [string]$View = "", [string]$Try = "")
. "$PSScriptRoot\common.ps1"
$out = "$repo\Saved\preview\$Label"
$more = ($Only ? " -TBSOnly=$Only" : "") + ($Cvars ? " -dpcvars=$Cvars" : "") + ($Seed ? " -TBSSeed=$Seed" : "") + ($Rooms ? " -TBSRooms" : "") + ($View ? " -TBSView=$View" : "") + ($Try ? " -TBSTry=$Try" : "")
if (Test-Path $out) { Remove-Item $out -Recurse }
New-Item -ItemType Directory -Force $out | Out-Null
$w, $h = $Res -split "x"
$game = Start-Process "$ue\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList "`"$project`" /Game/TBS/Maps/$Map -game -windowed -ForceRes -ResX=$w -ResY=$h -unattended -nosound -nosplash -TBSPerf=`"$out\report.json`" -TBSSettle=$Settle -TBSMeasure=$Measure -TBSPercent=$Percent -TBSShots$more"
if (-not $game.WaitForExit($Timeout * 1000)) { $game.Kill(); "timed out after $Timeout s"; exit 1 }
Get-ChildItem $out -Filter *.png | ForEach-Object FullName
(Get-Content "$out\report.json" -Raw | ConvertFrom-Json).places | ForEach-Object { "$($_.place): gpu $([math]::Round($_.gpu, 1)) ms, missing $($_.missing), doubled $($_.doubled), stand-in at $([math]::Round($_.standin_m)) m, longest $([math]::Round($_.longest)) ms" }
