# Package the game: pipeline\package.ps1 [-Config Shipping|Development] [-Out <folder>] [-Maps /Game/...,...]
# -Cooks: how many processes cook side by side. Each takes up to 10 GB of memory.
# The package holds cooked content from licensed packs, so builds\ stays out of the repository.
param([string]$Config = "Shipping", [string]$Out = "", [int]$Cooks = 3, [string[]]$Maps = @("/Game/TBS/Maps/L_Empty", "/Game/TBS/Maps/L_Packs", "/Game/TBS/Maps/L_Buildings", "/Game/TBS/Maps/L_Seattle", "/Game/TBS/Maps/L_Warsaw",
    "/Game/TBS/Maps/L_Moscow", "/Game/TBS/Maps/L_Berlin", "/Game/TBS/Maps/L_Paris", "/Game/TBS/Maps/L_Midtown", "/Game/TBS/Maps/L_Seeds"))
. "$PSScriptRoot\common.ps1"
if (Get-OpenEditor) { "close this project's editor first"; exit 1 }
if (-not $Out) { $Out = "$repo\builds\$Config" } elseif (-not [IO.Path]::IsPathRooted($Out)) { $Out = Join-Path (Get-Location).Path $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
$clock = [Diagnostics.Stopwatch]::StartNew()
& "$ue\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$project" -noP4 -utf8output -unattended -platform=Win64 "-clientconfig=$Config" `
    -build -nocompileeditor -cook "-AdditionalCookerOptions=-CookProcessCount=$Cooks" "-map=$($Maps -join '+')" -stage -pak -iostore -compressed -nodebuginfo `
    "-applocaldirectory=$ue\Engine\Binaries\ThirdParty\AppLocalDependencies" -archive "-archivedirectory=$Out" > "$Out\package.log" 2>&1
$code = $LASTEXITCODE
$errors = Select-String -Path "$Out\package.log" -Pattern ': Error: |error C\d+|ERROR: ' | Select-Object -ExpandProperty Line -Unique
$errors | Select-Object -First 30
if ($code) { "PACKAGE FAILED ($code), log: $Out\package.log"; exit $code }
$files = Get-ChildItem "$Out\Windows" -Recurse -File
"packaged in {0:N1} min: {1:N0} MB in {2} files, {3} error lines" -f $clock.Elapsed.TotalMinutes, (($files | Measure-Object Length -Sum).Sum / 1MB), $files.Count, @($errors).Count
