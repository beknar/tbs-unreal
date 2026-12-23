# Every check that needs no playing: pipeline\test.ps1 [-Only Seeds]. Maps, streets and rooms are checked for each city.
# The seeded cities, powers and stamina are compared with the browser game's own code, so tbs-threejs must stand beside this folder.
param([string]$Only = "")
. "$PSScriptRoot\common.ps1"
foreach ($script in "export_plans.mjs", "export_rules.mjs") { node "$PSScriptRoot\$script"; if ($LASTEXITCODE) { exit $LASTEXITCODE } }
$log = "$repo\Saved\Logs\test.log"
$what = if ($Only) { "TBS.$Only" } else { "TBS." }
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project "-ExecCmds=Automation RunTests $what;Quit" -nullrhi -unattended -nosplash -nopause -nosound "-abslog=$log" > $null
$lines = Select-String -Path $log -Pattern 'LogAutomationController: Error|seeds: \d+ of|tests: |Test Completed' | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
$lines | Select-Object -First 60
$passed = @($lines -match 'Result=\{Success\}').Count
$each = 'Map', 'Streets', 'Rooms'          # one test for each of the six cities
$want = if ($Only) { $Only -in $each ? 6 : 1 } else { 24 }
if ($passed -lt $want -or ($lines -match 'Result=\{Fail')) { "$passed of $want tests passed, log: $log"; exit 1 }
"$passed tests passed"
