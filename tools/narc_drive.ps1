# Shared helpers for scripts that boot NARC and drive it through the pad
# (profile_narc.ps1, smoke_narc.ps1). Dot-source it, then call Start-Narc.
#
# The pad is driven through RECOMP_PAD_LIVE (RECOMP_PAD_SCRIPT syntax without
# the times) rather than a fixed RECOMP_PAD_SCRIPT timeline: on the software
# rasteriser how long each screen takes to appear varies from run to run, so
# each press is sent when the run log shows that screen has loaded.

$NarcRoot = "C:\recomp\narc-recomp"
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
    Start-Process powershell -WindowStyle Minimized -ArgumentList @(
        "-ExecutionPolicy", "Bypass", "-File", "$NarcRoot\run_narc.ps1", "-Config", $Config) | Out-Null
    Start-Sleep -Seconds 5
}
function Stop-Narc {
    $g = Get-Process narc_recomp -ErrorAction SilentlyContinue
    if ($g) {
        $g.CloseMainWindow() | Out-Null
        if (-not $g.WaitForExit(15000)) { $g.Kill() }
    }
    Remove-Item Env:RECOMP_PAD_LIVE -ErrorAction SilentlyContinue
}

# Title screen to walking in the tutorial. $OnStage is called with a stage
# name (title, menu, loading, briefing, intro, gameplay) when that screen
# should be up, so a caller can screenshot or start sampling there.
function Drive-ToGameplay([int]$IntroSeconds, [scriptblock]$OnStage = {}) {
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
    # The helicopter intro plays first, and nothing in the log marks its end:
    # the first mission prompt appeared about 65 s after TD_M01.SPL. Wait it
    # out, then press A a few times to dismiss the prompt before walking.
    Start-Sleep -Seconds $IntroSeconds
    & $OnStage intro
    1..6 | ForEach-Object { Press "a"; Start-Sleep -Seconds 3 }
    & $OnStage gameplay
}
