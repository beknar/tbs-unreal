# Compare the seeded city generator with the browser game's own code: pipeline\test_seeds.ps1
. "$PSScriptRoot\common.ps1"
node "$PSScriptRoot\export_plans.mjs"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$log = "$repo\Saved\Logs\test_seeds.log"
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project "-ExecCmds=Automation RunTests TBS.Seeds;Quit" -nullrhi -unattended -nosplash -nopause -nosound "-abslog=$log" > $null
$lines = Select-String -Path $log -Pattern 'seeds: \d+ of|browser .* here|Test Completed|run pipeline' | ForEach-Object { $_.Line }
$lines | Select-Object -First 20
if (-not ($lines -match 'Result=\{Success\}')) { "seeds differ or the test did not run, log: $log"; exit 1 }
