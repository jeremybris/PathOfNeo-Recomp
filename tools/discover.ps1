# Build, run, and whenever the game stops on "indirect call to X has no recompiled function", add X to
# [functions] in config\game.toml and go again. Stops when a run brings no new address.
#   tools\discover.ps1 -Build C:\short\build\dir -Iso D:\path\game.iso [-Seconds 30] [-Rounds 12]
param(
    [Parameter(Mandatory)] [string]$Build,
    [Parameter(Mandatory)] [string]$Iso,
    [int]$Seconds = 30,
    [int]$Rounds = 12
)
$root = Split-Path $PSScriptRoot -Parent
$cfg = "$root\config\game.toml"
for ($round = 1; $round -le $Rounds; $round++) {
    cmd /c "`"$root\tools\env.bat`" cmake --build `"$Build`" > `"$root\out_build.log`" 2>&1"
    if ($LASTEXITCODE -ne 0) { "round ${round}: build failed"; Get-Content "$root\out_build.log" -Tail 30; return }
    $run = Join-Path $Build ("run_" + (Get-Date -Format 'HHmmss'))
    New-Item -ItemType Directory -Force $run | Out-Null
    Copy-Item "$Build\PathOfNeo.exe" $run
    $env:XBE_LOG_ALL = '1'
    $p = Start-Process -FilePath "$run\PathOfNeo.exe" -WorkingDirectory $run -PassThru `
        -ArgumentList '--game', "`"$Iso`"", '--no-dialogs', '--saves', "`"$Build\saves`""
    $null = $p.WaitForExit($Seconds * 1000)
    $state = if ($p.HasExited) { "exited 0x{0:X}" -f $p.ExitCode } else { Stop-Process -Id $p.Id -Force; "running after ${Seconds}s" }
    $log = Get-Content (Get-ChildItem "$run\logs\*.log" | Select-Object -First 1).FullName
    $found = @($log | Select-String 'error: add (0x[0-9A-Fa-f]+) to \[functions\]' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique)
    $text = Get-Content $cfg -Raw
    $new = @($found | Where-Object { $text -notmatch [regex]::Escape("$_ = ") })
    "round ${round}: $state, $($log.Count) log lines, new entries: $($new -join ' ')"
    if ($new.Count -eq 0) { "last run: $run"; return }
    $lines = ($new | ForEach-Object { "$_ = `"`"" }) -join "`n"
    $text = $text -replace '(?m)^\[functions\]\r?\n', "[functions]`n$lines`n"
    [IO.File]::WriteAllText($cfg, $text)
}
