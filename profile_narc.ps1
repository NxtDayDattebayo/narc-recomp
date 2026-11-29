# Unattended profiling run: boots NARC, drives the pad from the title screen
# into tutorial gameplay (tools\narc_drive.ps1), holds the left stick forward
# for 60 s while tools\profile\sampler.py samples the process, then closes the
# game and writes profile_report.txt.
param([string]$Config = "Release", [int]$HoldSeconds = 60, [int]$IntroSeconds = 80)

. "$PSScriptRoot\tools\narc_drive.ps1"
Set-Location $NarcRoot
$samples = "$NarcRoot\profile_samples.json"
$report = "$NarcRoot\profile_report.txt"
Remove-Item $samples -ErrorAction SilentlyContinue

# The sampler waits for the game to log that it read the stick hold
# ('PAD: live "lup:2000" at t=...'). Start-Process does not quote its
# arguments, so the trigger must not contain spaces.
$sampler = Start-Process py -PassThru -NoNewWindow -RedirectStandardOutput "$NarcRoot\profile_sampler.out" -ArgumentList @(
    "-3", "tools\profile\sampler.py", $NarcLog, "lup:", "2", ($HoldSeconds - 5), $samples)
Start-Narc $Config

try {
    if ($sampler.HasExited) { throw "sampler exited at start; see profile_sampler.out" }
    Drive-ToGameplay $IntroSeconds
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
    Stop-Narc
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
    Write-Host "no samples; see $NarcRoot\profile_sampler.out and last_run.log"
}
