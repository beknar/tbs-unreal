# Play by itself: every class, both contracts, a defeat and a retry, free roam with its people and traffic, the map, the options,
# a shop, the lifts and the other cities. With -Script powers it tries all 62 powers instead.
#   pipeline\playtest.ps1 [-Hands keys|pad] [-Packaged] [-Res 1600x900] [-Script powers]
# It presses keys or works a gamepad inside the game, so the real keyboard and mouse stay free.
# Without -Packaged it uses the editor's uncooked content. Report and pictures go to Saved\playtest.
param([ValidateSet("keys", "pad")][string]$Hands = "keys", [switch]$Packaged, [string]$Config = "Shipping", [string]$Map = "L_Seattle",
      [string]$Res = "1600x900", [int]$Timeout = 590, [string]$Seed = "", [string]$From = "", [string]$Script = "")
. "$PSScriptRoot\common.ps1"
$out = "$repo\Saved\playtest" + ($Map -eq "L_Seattle" ? "" : "\$Map") + ($Script ? "\$Script" : "")
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\$Hands.json"
Get-ChildItem $out -Filter "$Hands*" | Remove-Item
$w, $h = $Res -split "x"
$from = if ($From) { ' -TBSClass=soldier -TBSFrom="' + $From + '"' } else { '' }
$play = "-windowed -ForceRes -ResX=$w -ResY=$h -unattended -nosplash -TBSPlaytest=`"$report`" -TBSInput=$Hands$($Seed ? " -TBSSeed=$Seed" : '')$from$($Script ? " -TBSScript=$Script" : '')"
if ($Packaged) {
    $exe = Get-ChildItem "$repo\builds\$Config\Windows\TBS\Binaries\Win64" -Filter "TBS*.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $exe) { "no $Config package: run package.ps1 first"; exit 1 }
    $game = Start-Process $exe.FullName -PassThru -ArgumentList "-TBSMap=$Map $play"
}
else {
    $game = Start-Process "$ue\Engine\Binaries\Win64\UnrealEditor.exe" -PassThru -ArgumentList "`"$project`" /Game/TBS/Maps/$Map -game $play -nosound -abslog=`"$out\$Hands.log`""
}
if (-not $game.WaitForExit($Timeout * 1000)) { $game.Kill(); "timed out after $Timeout s"; exit 1 }
if (-not (Test-Path $report)) { "the game exited ($($game.ExitCode)) without a report"; exit 1 }
$r = Get-Content $report -Raw | ConvertFrom-Json
$r.results | ForEach-Object { "{0} {1}  ({2})" -f $(if ($_.passed) { "ok  " } else { "FAIL" }), $_.check, $_.detail }
"$Hands`: $($r.ran) of $($r.steps) steps, $(if ($r.passed) { 'all passed' } else { 'NOT PASSED' })"
exit $(if ($r.passed) { 0 } else { 1 })
