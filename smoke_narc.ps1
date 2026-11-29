# Unattended smoke run: boots NARC, drives the pad from the title screen into
# tutorial gameplay (tools\narc_drive.ps1), and screenshots the game window at
# each screen into smoke\: title, menu, loading, briefing, intro, gameplay
# (three shots while walking). Then closes the game and lists the fps lines.
#
# -LoadingShots n: n shots 2 s apart from New Game on (the loading screen is
# up for only a few seconds in Release). -StopAfter <stage>: end the run there.
param([string]$Config = "Release", [int]$IntroFlips = 40, [int]$WalkSeconds = 20,
      [int]$LoadingShots = 1, [string]$StopAfter = "")

. "$PSScriptRoot\tools\narc_drive.ps1"
Set-Location $NarcRoot
$out = "$NarcRoot\smoke"
New-Item -ItemType Directory -Force $out | Out-Null
Remove-Item "$out\*.png" -ErrorAction SilentlyContinue

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class NarcWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@

# PrintWindow with PW_CLIENTONLY | PW_RENDERFULLCONTENT reads the window's
# own contents, so the shot is right even when another window covers it.
function Shot([string]$name) {
    $p = Get-Process narc_recomp -ErrorAction SilentlyContinue
    if (-not $p -or $p.MainWindowHandle -eq 0) { Write-Host "no game window for $name"; return }
    $r = New-Object NarcWin+RECT
    [NarcWin]::GetClientRect($p.MainWindowHandle, [ref]$r) | Out-Null
    $bmp = New-Object Drawing.Bitmap ([Math]::Max(1, $r.R)), ([Math]::Max(1, $r.B))
    $gfx = [Drawing.Graphics]::FromImage($bmp)
    $hdc = $gfx.GetHdc()
    [NarcWin]::PrintWindow($p.MainWindowHandle, $hdc, 3) | Out-Null
    $gfx.ReleaseHdc($hdc); $gfx.Dispose()
    $file = "$out\{0:HHmmss}_$name.png" -f (Get-Date)
    $bmp.Save($file, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    Write-Host ("{0:HH:mm:ss}  shot {1}" -f (Get-Date), $file)
}

Start-Narc $Config
try {
    Drive-ToGameplay $IntroFlips {
        param($stage)
        if ($stage -eq "loading") {
            1..$LoadingShots | ForEach-Object { Shot "loading$_"; if ($_ -lt $LoadingShots) { Start-Sleep -Seconds 2 } }
        } else {
            Shot $stage
        }
        if ($stage -eq $StopAfter) { throw "stopping after $stage (-StopAfter)" }
    }
    # The walk is the measured window: flips over wall time from its start to
    # its end, which a reader can compare across configurations because the
    # driver reached it at the same point in the game (Drive-ToGameplay).
    $f0 = Current-Flips; $t0 = Get-Date
    $end = $t0.AddSeconds($WalkSeconds); $n = 0
    while ((Get-Date) -lt $end) {
        Press "lup:2000"; Start-Sleep -Milliseconds 2200
        if ((++$n % 3) -eq 0) { Shot "walk$n" }
    }
    $f1 = Current-Flips; $t1 = Get-Date
    $walk = "walk: {0} flips in {1:F1} s = {2:F2} fps" -f ($f1 - $f0), ($t1 - $t0).TotalSeconds, (($f1 - $f0) / ($t1 - $t0).TotalSeconds)
} catch {
    Write-Host "ABORT: $_"
} finally {
    Stop-Narc
}
[regex]::Matches((Log-Text), '\[GPU\] [0-9.]+ fps \(\d+ flips\)') | Select-Object -Last 8 | ForEach-Object { "  " + $_.Value }
if ($walk) { "  $walk" }
