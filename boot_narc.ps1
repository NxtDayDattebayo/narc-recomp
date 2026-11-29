# Repeated cold boots to the title screen, for boot races. Each boot passes
# when the front end has loaded (FRONTEND\FRONTHUI.xbk) and the game is still
# up -HoldSeconds later with no [CRASH] line in its log. Exits 0 only if every
# boot passed; failing boots' logs are kept as boot_fail_N.log.
#
#   boot_narc.ps1 -Count 20
#   -Cpu: the CPU rasteriser instead of the D3D11 back end.
param([int]$Count = 20, [string]$Config = "Release", [int]$HoldSeconds = 10, [switch]$Cpu)

. "$PSScriptRoot\tools\narc_drive.ps1"
Set-Location $NarcRoot
if ($Cpu) { Remove-Item Env:RECOMP_NV2A_D3D11 -ErrorAction SilentlyContinue } else { $env:RECOMP_NV2A_D3D11 = "1" }

$failed = 0
$since = Get-Date
for ($i = 1; $i -le $Count; $i++) {
    $why = ""
    Start-Narc $Config
    try { Wait-For 'FRONTEND\FRONTHUI.xbk' 180; Start-Sleep -Seconds $HoldSeconds } catch { $why = "$_" }
    if (-not $why -and -not (Get-Process narc_recomp -ErrorAction SilentlyContinue)) { $why = "game exited" }
    Stop-Narc
    $log = Log-Text
    if ($log -match '\[CRASH\][^\r\n]*') { $why = $Matches[0] }
    $dsound = ([regex]::Matches($log, 'KeConnectInterrupt: vector 5 ')).Count
    $late = ([regex]::Matches($log, 'still running after 1 s')).Count
    if ($why) { $failed++; Copy-Item $NarcLog "$NarcRoot\boot_fail_$i.log" }
    "boot {0,2}: {1}  (DSound connects {2}, late ISR/DPC {3})" -f $i, $(if ($why) { "FAIL $why" } else { "ok" }), $dsound, $late
}
$wer = Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $since } -ErrorAction SilentlyContinue |
       Where-Object { $_.Message -match 'narc_recomp' }
"{0}/{1} boots passed; {2} WER crash events for narc_recomp" -f ($Count - $failed), $Count, @($wer).Count
Remove-Item Env:RECOMP_NV2A_D3D11 -ErrorAction SilentlyContinue
exit $(if ($failed -or $wer) { 1 } else { 0 })
