# Captures the game window at the given seconds after the game starts (tests: what the player sees, with the port's
# own drawing over the game's picture, which the game's own screenshots leave out).
#   tools\screencap.ps1 -Out <folder> -At 56,63,67
param([string]$Out, [double[]]$At, [string]$Process = 'PathOfNeo')
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Cap {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
}
'@
[Cap]::SetProcessDPIAware() | Out-Null
New-Item -ItemType Directory -Force $Out | Out-Null
$p = $null
for ($i = 0; $i -lt 600 -and -not $p; $i++) { $p = Get-Process $Process -ErrorAction SilentlyContinue | Select-Object -First 1; if (-not $p) { Start-Sleep -Milliseconds 100 } }
if (-not $p) { 'no game'; exit 1 }
$start = $p.StartTime
foreach ($t in ($At | Sort-Object)) {
    $wait = ($start.AddSeconds($t) - (Get-Date)).TotalMilliseconds
    if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]$wait) }
    $p.Refresh()
    if ($p.HasExited -or $p.MainWindowHandle -eq 0) { continue }
    $r = New-Object Cap+RECT
    [Cap]::GetClientRect($p.MainWindowHandle, [ref]$r) | Out-Null
    $o = New-Object Cap+POINT
    [Cap]::ClientToScreen($p.MainWindowHandle, [ref]$o) | Out-Null
    $w = $r.R - $r.L; $h = $r.B - $r.T
    if ($w -le 0 -or $h -le 0) { continue }
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    # the window's own picture from the compositor (2: PW_RENDERFULLCONTENT, 1: client only), so a window in front of
    # the game is not in it
    $dc = $g.GetHdc()
    $ok = [Cap]::PrintWindow($p.MainWindowHandle, $dc, 3)
    $g.ReleaseHdc($dc)
    if (-not $ok) { $g.CopyFromScreen($o.X, $o.Y, 0, 0, $bmp.Size) }
    $file = Join-Path $Out ('cap_{0:000.0}.png' -f $t)
    $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    $file
}
