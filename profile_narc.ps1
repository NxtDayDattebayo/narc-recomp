# Unattended profiling run: boots Narc, drives the pad from the title screen
# into tutorial gameplay, holds the left stick forward for 60 s while
# tools\profile\sampler.py samples the process, then closes the game and
# writes profile_report.txt.
#
# The pad is driven through RECOMP_PAD_LIVE (RECOMP_PAD_SCRIPT syntax without
# the times) rather than a fixed RECOMP_PAD_SCRIPT timeline: on the software
# rasteriser how long each screen takes to appear varies from run to run, so
# each press is sent when the run log shows that screen has loaded.
#
#   title     front end loaded (FRONTHUI.xbk)     -> start, then a, repeated
#   New Game  until GLOBAL\GAME.CFG is opened
#   briefing  level music banks loaded            -> a, repeated
#             until the mission (US_M01.NAI) loads
#   intro     mission script (TD_M01.SPL) loaded  -> wait IntroSeconds,
#             then a x6 for the first mission prompt
#   gameplay                                      -> lup held for 60 s, in 2 s
#                                                    pieces (see below)
param([string]$Config = "Release", [int]$HoldSeconds = 60, [int]$IntroSeconds = 80)

$root = "C:\recomp\narc-recomp"
Set-Location $root
$log = "$root\last_run.log"
$live = "$root\pad_live.txt"
$samples = "$root\profile_samples.json"
$report = "$root\profile_report.txt"

if (Get-Process narc_recomp -ErrorAction SilentlyContinue) {
    Write-Host "narc_recomp is already running; close it first."; exit 1
}
Set-Content -Path $live -Value $null -Encoding ascii
Remove-Item $log, $samples -ErrorAction SilentlyContinue
$env:RECOMP_PAD_LIVE = $live

# ReadAllText cannot open the log while run_narc.ps1 has it open for writing.
function Log-Text {
    try {
        $fs = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
        $sr = New-Object IO.StreamReader($fs)
        try { $sr.ReadToEnd() } finally { $sr.Close() }
    } catch { "" }
}
function Has([string]$s) { (Log-Text).Contains($s) }
function Press([string]$line) {
    Add-Content -Path $live -Value $line -Encoding ascii
    Write-Host ("{0:HH:mm:ss}  press {1}" -f (Get-Date), $line)
}
function Wait-For([string]$s, [int]$timeoutSec = 900) {
    $t = (Get-Date).AddSeconds($timeoutSec)
    while (-not (Has $s)) {
        if ((Get-Date) -gt $t) { throw "timed out waiting for '$s'" }
        if (-not (Get-Process narc_recomp -ErrorAction SilentlyContinue)) { throw "game exited while waiting for '$s'" }
        Start-Sleep -Seconds 1
    }
    Write-Host ("{0:HH:mm:ss}  saw {1}" -f (Get-Date), $s)
}
# Press `buttons` in turn every `everySec` seconds until `until` shows up.
function Press-Until([string[]]$buttons, [string]$until, [int]$everySec = 5, [int]$timeoutSec = 600) {
    $t = (Get-Date).AddSeconds($timeoutSec); $i = 0
    while (-not (Has $until)) {
        if ((Get-Date) -gt $t) { throw "timed out pressing for '$until'" }
        if (-not (Get-Process narc_recomp -ErrorAction SilentlyContinue)) { throw "game exited before '$until'" }
        Press $buttons[$i % $buttons.Count]; $i++
        Start-Sleep -Seconds $everySec
    }
    Write-Host ("{0:HH:mm:ss}  saw {1}" -f (Get-Date), $until)
}

# The sampler waits for the game to log that it read the stick hold
# ('PAD: live "lup:60000" at t=...'). Start-Process does not quote its
# arguments, so the trigger must not contain spaces.
$sampler = Start-Process py -PassThru -NoNewWindow -RedirectStandardOutput "$root\profile_sampler.out" -ArgumentList @(
    "-3", "tools\profile\sampler.py", $log, "lup:", "2", ($HoldSeconds - 5), $samples)
Start-Process powershell -WindowStyle Minimized -ArgumentList @(
    "-ExecutionPolicy", "Bypass", "-File", "$root\run_narc.ps1", "-Config", $Config) | Out-Null
Start-Sleep -Seconds 5

try {
    if ($sampler.HasExited) { throw "sampler exited at start; see profile_sampler.out" }
    Wait-For 'FRONTEND\FRONTHUI.xbk'
    Start-Sleep -Seconds 8
    Press-Until @("start", "a") 'GLOBAL\GAME.CFG'
    Wait-For 'AUDIO\MUSIC\'
    Start-Sleep -Seconds 10
    Press-Until @("a") 'US_M01.NAI'
    Wait-For 'TD_M01.SPL'
    # The helicopter intro plays first, and nothing in the log marks its end:
    # the first mission prompt appeared about 65 s after TD_M01.SPL. Wait it
    # out, then press A a few times to dismiss the prompt before walking.
    Start-Sleep -Seconds $IntroSeconds
    1..6 | ForEach-Object { Press "a"; Start-Sleep -Seconds 3 }
    # Live presses run one after another (with a 200 ms release between), so
    # one long hold would block any extra press for its whole length. Hold the
    # stick in 2 s pieces instead: a line appended to pad_live.txt by hand
    # ("a") then gets in within about 2 s.
    $end = (Get-Date).AddSeconds($HoldSeconds)
    while ((Get-Date) -lt $end -and -not $sampler.HasExited) {
        Press "lup:2000"
        Start-Sleep -Milliseconds 2200
    }
    $sampler.WaitForExit()
} catch {
    Write-Host "ABORT: $_"
    if (-not $sampler.HasExited) { $sampler.Kill() }
} finally {
    $g = Get-Process narc_recomp -ErrorAction SilentlyContinue
    if ($g) {
        $g.CloseMainWindow() | Out-Null
        if (-not $g.WaitForExit(15000)) { $g.Kill() }
    }
    Remove-Item Env:RECOMP_PAD_LIVE -ErrorAction SilentlyContinue
}

if (Test-Path $samples) {
    $text = Log-Text
    $i = $text.IndexOf('PAD: live "lup')
    $fps = if ($i -ge 0) { [regex]::Matches($text.Substring($i), '\[GPU\] [0-9.]+ fps \(\d+ flips\)') | ForEach-Object Value } else { @() }
    & {
        "Narc $Config profile, $(Get-Date -Format 'yyyy-MM-dd HH:mm'), stick held $HoldSeconds s"
        ""
        "fps while sampled:"
        $fps | ForEach-Object { "  $_" }
        ""
        py -3 tools\profile\attribute.py $samples "build\$Config\narc_recomp.map"
    } | Out-File -Encoding utf8 $report
    Write-Host "report: $report"
} else {
    Write-Host "no samples; see $root\profile_sampler.out and last_run.log"
}
