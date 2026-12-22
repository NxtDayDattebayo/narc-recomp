# Shared helpers for scripts that boot NARC and drive it through the pad
# (profile_narc.ps1, smoke_narc.ps1). Dot-source it, then call Start-Narc.
#
# The pad is driven through RECOMP_PAD_LIVE (RECOMP_PAD_SCRIPT syntax without
# the times) rather than a fixed RECOMP_PAD_SCRIPT timeline: on the software
# rasteriser how long each screen takes to appear varies from run to run, so
# each press is sent when the run log shows that screen has loaded.

$NarcRoot = Split-Path $PSScriptRoot -Parent   # the repo root (this file is in tools\)
$NarcLog = "$NarcRoot\last_run.log"
$NarcLive = "$NarcRoot\pad_live.txt"

# ReadAllText cannot open the log while run_narc.ps1 has it open for writing.
function Log-Text {
    try {
        $fs = [IO.File]::Open($NarcLog, 'Open', 'Read', 'ReadWrite')
        $sr = New-Object IO.StreamReader($fs)
        try { $sr.ReadToEnd() } finally { $sr.Close() }
    } catch { "" }
}
function Has([string]$s) { (Log-Text).Contains($s) }

# The game's own clock: flips so far, from the executor's "[GPU] ... (N flips)"
# report (every 2 s, RECOMP_PB_REPORT_MS in Start-Narc). Waits measured in
# seconds drift with the frame rate -- the faster the renderer, the sooner a
# prompt is up -- so presses that must land at a point in the game wait for
# flips instead.
function Current-Flips {
    $m = [regex]::Matches((Log-Text), '\((\d+) flips\)')
    if ($m.Count) { [int]$m[$m.Count - 1].Groups[1].Value } else { 0 }
}
function Wait-Flips([int]$n, [int]$timeoutSec = 900) {
    $start = Current-Flips; $t = (Get-Date).AddSeconds($timeoutSec)
    while ((Current-Flips) - $start -lt $n) {
        if ((Get-Date) -gt $t) { throw "timed out waiting for $n flips" }
        if (-not (Get-Process narc_recomp -ErrorAction SilentlyContinue)) { throw "game exited while waiting for flips" }
        Start-Sleep -Milliseconds 500
    }
}
function Press([string]$line) {
    Add-Content -Path $NarcLive -Value $line -Encoding ascii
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

# Boots the game through run_narc.ps1 (minimised console, log to last_run.log)
# with live pad input from an empty pad_live.txt.
function Start-Narc([string]$Config) {
    if (Get-Process narc_recomp -ErrorAction SilentlyContinue) {
        throw "narc_recomp is already running; close it first."
    }
    Set-Content -Path $NarcLive -Value $null -Encoding ascii
    Remove-Item $NarcLog -ErrorAction SilentlyContinue
    $env:RECOMP_PAD_LIVE = $NarcLive
    $env:RECOMP_PB_REPORT_MS = "2000"           # the flip clock, see Current-Flips
    # Driven runs leave the mouse alone (MKB hides and confines the pointer
    # while the game is in front) unless the caller asked for it.
    if (-not $env:RECOMP_MKB) { $env:RECOMP_MKB = "0" }
    # run_narc.ps1 clears the environment it inherits, so this session's
    # RECOMP_ settings (the pad file, capture trigger, D3D11 off for -Cpu...)
    # go over as -Set.
    $set = (Get-ChildItem Env:RECOMP_* | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ';'
    Start-Process powershell -WindowStyle Minimized -ArgumentList @(
        "-ExecutionPolicy", "Bypass", "-File", "`"$NarcRoot\run_narc.ps1`"", "-Config", $Config,
        "-Set", "`"$set`"") | Out-Null
    Start-Sleep -Seconds 5
}
function Stop-Narc {
    $g = Get-Process narc_recomp -ErrorAction SilentlyContinue
    if ($g) {
        $g.CloseMainWindow() | Out-Null
        if (-not $g.WaitForExit(15000)) { $g.Kill() }
    }
    Remove-Item Env:RECOMP_PAD_LIVE, Env:RECOMP_PB_REPORT_MS -ErrorAction SilentlyContinue
}

# Title screen to walking in the tutorial. $OnStage is called with a stage
# name (title, menu, loading, briefing, intro, gameplay) when that screen
# should be up, so a caller can screenshot or start sampling there.
#
# The tutorial part is timed in flips, not seconds, so it lands at the same
# point in the game whatever the frame rate. Calibrated 2026-11-29 from
# screenshots tagged with flips since TD_M01.SPL: the first prompt ("Eddie
# Jackson has just taken...") is up 18-34 flips in. The old fixed 80 s left
# it waiting for ~500 flips at 6-9 fps, so faster configurations measured a
# different stretch of the tutorial than slower ones.
function Drive-ToGameplay([int]$IntroFlips = 40, [scriptblock]$OnStage = {},
                          [int]$Prompts = 8, [int]$PromptFlips = 20) {
    Wait-For 'FRONTEND\FRONTHUI.xbk'
    Start-Sleep -Seconds 8
    & $OnStage title
    Press "start"
    Start-Sleep -Seconds 6
    & $OnStage menu
    Press-Until @("a", "start") 'GLOBAL\GAME.CFG'
    & $OnStage loading
    Wait-For 'AUDIO\MUSIC\'
    Start-Sleep -Seconds 10
    & $OnStage briefing
    Press-Until @("a") 'US_M01.NAI'
    Wait-For 'TD_M01.SPL'
    Wait-Flips $IntroFlips
    & $OnStage intro
    # The tutorial's prompts, one A each, a press every $PromptFlips flips.
    1..$Prompts | ForEach-Object { Press "a"; Wait-Flips $PromptFlips }
    & $OnStage gameplay
}
