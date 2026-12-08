# Builds the game, runs it for a while against a disc image, and prints the end of its log.
#   tools\try.ps1 -Build C:\short\build\dir -Iso D:\path\game.iso [-Seconds 45] [-NoBuild]
param(
    [Parameter(Mandatory)] [string]$Build,
    [Parameter(Mandatory)] [string]$Iso,
    [int]$Seconds = 45,
    [int]$Tail = 45,
    [string]$Shots = '',   # presented frame numbers to screenshot, e.g. '300,900'
    [string]$PadScript = '',  # file of scripted presses: '<seconds> <button> [held]' or '<seconds> SHOT'
    [string]$Settings = '',
    [string]$Saves = '',      # the saves folder for the run (default: the build's test_saves)   # a settings.toml for the run (the run folder starts without one: the defaults)
    [switch]$NoBuild
)
$root = Split-Path $PSScriptRoot -Parent
if (-not $NoBuild) {
    cmd /c "`"$root\tools\env.bat`" cmake --build `"$Build`" > `"$root\out_build.log`" 2>&1"
    "build exit=$LASTEXITCODE"
    if ($LASTEXITCODE -ne 0) { Get-Content "$root\out_build.log" -Tail 40; return }
}
# a fresh run folder each time, so logs and dumps never mix
$run = Join-Path $Build ("run_" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $run | Out-Null
Copy-Item "$Build\PathOfNeo.exe" $run
if ($Settings) { Copy-Item $Settings "$run\settings.toml" }
$env:XBE_LOG_ALL = '1'
$env:XBE_SHOT_FRAMES = $Shots
if ($PadScript) { $env:XBE_PAD_SCRIPT = (Resolve-Path $PadScript).Path } else { Remove-Item Env:XBE_PAD_SCRIPT -ErrorAction SilentlyContinue }
$p = Start-Process -FilePath "$run\PathOfNeo.exe" -WorkingDirectory $run -PassThru `
    -ArgumentList '--game', "`"$Iso`"", '--no-dialogs', '--saves', "`"$(if ($Saves) { $Saves } else { "$Build\test_saves" })`"", '--screenshots', "`"$run\shots`""
$null = $p.WaitForExit($Seconds * 1000)
if ($p.HasExited) { "exited code=0x{0:X}" -f $p.ExitCode }
else {
    "still running after ${Seconds}s; cpu=$([int]$p.TotalProcessorTime.TotalSeconds)s mem=$([int]($p.WorkingSet64/1MB))MB"
    Stop-Process -Id $p.Id -Force
}
$logFile = Get-ChildItem "$run\logs\*.log" | Select-Object -First 1
$log = Get-Content $logFile.FullName
"run folder: $run"
"log lines: $($log.Count)"
$log | Select-Object -Last $Tail

