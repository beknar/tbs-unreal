# Measure a packaged map and write docs\perf\<label>.json and .csv (video memory and power).
#   pipeline\perf.ps1 -Map L_Packs [-Label name] [-Config Shipping] [-Res 2560x1440] [-Percent 67]
# The resolution may drop below -Percent in long frames, as in the game. -Fixed keeps it still.
# Runs in a window of exactly that size. Leave the PC alone while it measures.
param([Parameter(Mandatory)][string]$Map, [string]$Label = $Map, [string]$Config = "Shipping", [string]$Res = "2560x1440",
      [int]$Percent = 67, [int]$Settle = 10, [int]$Measure = 15, [int]$Timeout = 540, [string]$Seed = "", [string]$Only = "", [switch]$Fixed)
. "$PSScriptRoot\common.ps1"
$exe = Get-ChildItem "$repo\builds\$Config\Windows\TBS\Binaries\Win64" -Filter "TBS*.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $exe) { "no $Config package: run package.ps1 first"; exit 1 }
$others = Get-Process | Where-Object { $_.ProcessName -match '^UnrealEditor|ShaderCompileWorker|-Win64-Shipping$|^blender$' }
if ($others) { "warning: also running, so the numbers may be low: $(($others.ProcessName | Sort-Object -Unique) -join ', ')" }
$out = "$repo\docs\perf\$Label"
New-Item -ItemType Directory -Force $out | Out-Null
$report = "$out\report.json"
if (Test-Path $report) { Remove-Item $report }
$w, $h = $Res -split "x"
function Read-Gpu { nvidia-smi --query-gpu=timestamp,memory.used,power.draw,utilization.gpu,clocks.sm --format=csv,noheader,nounits }
$idle = [int]((Read-Gpu) -split ", ")[1]
# What the game itself holds. The total also counts every other program that is open.
function Read-Own($id) {
    $all = (Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter "Name like 'pid_${id}_%'" -ErrorAction SilentlyContinue | Measure-Object DedicatedUsage -Sum).Sum
    [int]($all / 1MB)
}
$own = 0
$samples = @("time,memory_mb,power_w,gpu_percent,clock_mhz")
$game = Start-Process $exe.FullName -PassThru -ArgumentList "-TBSMap=$Map -windowed -ForceRes -ResX=$w -ResY=$h -unattended -nosound -TBSPerf=`"$report`" -TBSSettle=$Settle -TBSMeasure=$Measure -TBSPercent=$Percent -TBSShots$($Seed ? " -TBSSeed=$Seed" : '')$($Only ? " -TBSOnly=$Only" : '')$($Fixed ? ' -TBSFixed' : '')"
$clock = [Diagnostics.Stopwatch]::StartNew()
try {
    while (-not ($done = $game.WaitForExit(1000)) -and $clock.Elapsed.TotalSeconds -lt $Timeout) {
        $samples += Read-Gpu
        if ($samples.Count % 3 -eq 0) { $own = [math]::Max($own, (Read-Own $game.Id)) }
    }
}
finally {
    if (-not $game.HasExited) { $game.Kill() }
    Set-Content "$out\gpu.csv" $samples
}
if (-not $done) { "timed out after $Timeout s"; exit 1 }
if (-not (Test-Path $report)) { "the game exited ($($game.ExitCode)) without a report"; exit 1 }
$r = Get-Content $report -Raw | ConvertFrom-Json
if ($r.map -ne $Map) { "measured $($r.map), not $Map"; exit 1 }
$peak = ($samples | Select-Object -Skip 1 | ForEach-Object { [int]($_ -split ", ")[1] } | Measure-Object -Maximum).Maximum
"video memory: the game itself held $own MB at most"
"video memory: $peak MB at peak, $idle MB of it already in use before the game started"
"$($r.engine) | $($r.configuration) | $($r.gpu) | $($r.rhi) | $($r.width)x$($r.height)"
$r.settings | Format-List | Out-String
$r.places | Format-Table place, frames, @{n='fps';e={[math]::Round($_.fps,1)}}, @{n='p95';e={[math]::Round($_.p95,1)}}, @{n='p99';e={[math]::Round($_.p99,1)}},
    @{n='longest';e={[math]::Round($_.longest,1)}}, missing, doubled, @{n='standin_m';e={[math]::Round($_.standin_m)}}, @{n='game';e={[math]::Round($_.game,1)}}, @{n='draw';e={[math]::Round($_.draw,1)}}, @{n='gpu';e={[math]::Round($_.gpu,1)}}, @{n='drawn_%';e={[math]::Round($_.percent,1)}} -AutoSize | Out-String
