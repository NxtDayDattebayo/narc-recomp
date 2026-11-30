# Unattended frame captures: boots NARC with RECOMP_PB_CAPTURE pointed at a
# trigger file, drives the pad from the title screen into the tutorial
# (tools\narc_drive.ps1), and at each stage named in -Stages creates the
# trigger file so the next frame is captured into captures\capture_f<flip>.
# Replay a capture with replay_narc.ps1.
#
#   -Stages: any of title, menu, loading, briefing, intro, gameplay
param([string]$Config = "Release", [string[]]$Stages = @("title"), [int]$IntroFlips = 40)

. "$PSScriptRoot\tools\narc_drive.ps1"
Set-Location $NarcRoot
# powershell -File passes "-Stages a,b" as one string.
$Stages = $Stages | ForEach-Object { $_ -split ',' } | Where-Object { $_ }
$trigger = "$NarcRoot\capture.trigger"
Remove-Item $trigger -ErrorAction SilentlyContinue
$env:RECOMP_PB_CAPTURE = $trigger
$env:RECOMP_PB_CAPTURE_DIR = "$NarcRoot\captures"
# Exact mode: run_narc.ps1 defaults to fast mode, and captures hold exact output.
$env:RECOMP_NV2A_FAST = "0"
$last = ($Stages | ForEach-Object { @("title", "menu", "loading", "briefing", "intro", "gameplay").IndexOf($_) } | Measure-Object -Maximum).Maximum

function Captures-Done { ([regex]::Matches((Log-Text), '\[CAPTURE\] frame after flip \d+ done')).Count }
function Capture([string]$stage) {
    $before = Captures-Done
    Set-Content -Path $trigger -Value $stage -Encoding ascii
    $t = (Get-Date).AddMinutes(10)
    while ((Captures-Done) -eq $before) {
        if ((Get-Date) -gt $t) { throw "capture at $stage did not finish" }
        if (-not (Get-Process narc_recomp -ErrorAction SilentlyContinue)) { throw "game exited during capture at $stage" }
        Start-Sleep -Seconds 1
    }
    $m = [regex]::Matches((Log-Text), '\[CAPTURE\] frame after flip (\d+) -> (\S+)') | Select-Object -Last 1
    Write-Host ("{0:HH:mm:ss}  captured {1}: {2}" -f (Get-Date), $stage, $m.Groups[2].Value)
}

Start-Narc $Config
try {
    Drive-ToGameplay $IntroFlips {
        param($stage)
        if ($Stages -contains $stage) { Capture $stage }
        if (@("title", "menu", "loading", "briefing", "intro", "gameplay").IndexOf($stage) -ge $last) {
            throw "done"
        }
    }
} catch {
    if ("$_" -ne "done") { Write-Host "ABORT: $_" }
} finally {
    Stop-Narc
    Remove-Item Env:RECOMP_PB_CAPTURE, Env:RECOMP_PB_CAPTURE_DIR, Env:RECOMP_NV2A_FAST -ErrorAction SilentlyContinue
    Remove-Item $trigger -ErrorAction SilentlyContinue
}
[regex]::Matches((Log-Text), '\[CAPTURE\][^\r\n]*') | ForEach-Object { "  " + $_.Value }
