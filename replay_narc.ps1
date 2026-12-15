# Replays captured frames (capture_narc.ps1) through the pushbuffer executor:
# no guest code, no kernel threads, no window. Each replay compares every
# colour surface and depth buffer with the capture; the script exits 0 only
# if every capture passes.
#
#   replay_narc.ps1                          every capture in captures\
#   replay_narc.ps1 captures\capture_f412    one capture
#   -Dump: on a mismatch, write captured/replayed BMPs next to the capture
#   -Survey: also count the frame's pipeline state (RECOMP_PB_SURVEY) into
#            <capture>\survey.txt
#   -D3D11:  also draw through the D3D11 back end and validate it against the
#            CPU rasteriser at every surface change and flip ([D3DV] lines;
#            exit 3 when only the back end mismatched). With -Dump, failing
#            compare points are written as <capture>\d3dv_NNN_cpu/gpu/diff.bmp.
#   -Gpu:    the D3D11 back end draws alone, as in the game (surfaces stay on
#            the GPU, render targets are sampled in place); at each compare
#            point its surfaces are synced to guest memory and compared with
#            the capture's CPU result ([REPLAY] lines, exit 1 on a mismatch).
#   -Tolerance n: per-channel difference validation lets through (default 0:
#            bit-exact).
#   -Fast:   fast mode (RECOMP_NV2A_FAST=1: hardware rasterisation and
#            sampling), which is not bit-exact; with -Gpu, each compare point
#            reports pixels off, max channel error and PSNR. -ReplayTolerance n:
#            a -Gpu compare point passes when no pixel is off by more than n.
#   With -D3D11 or -Gpu, vertex programs run on the GPU (the default); with
#            -D3D11 each vertex's outputs are compared with the interpreter's
#            ([D3DV] vertex programs line). -CpuVsh: keep them on the CPU
#            interpreter (RECOMP_NV2A_GPU_VSH=0). -VshTolerance n: ULP allowed
#            on position components (default 0; 16 where oPos depends on
#            EXP/LOG/LIT). -GpuVsh: as -D3D11 (kept for old command lines).
param([string[]]$Capture = @(), [string]$Config = "Release", [switch]$Dump, [switch]$Survey,
      [switch]$D3D11, [switch]$Gpu, [int]$Tolerance = -1, [switch]$GpuVsh, [switch]$CpuVsh,
      [int]$VshTolerance = -1, [switch]$Fast, [int]$ReplayTolerance = -1)
if ($GpuVsh -and -not $Gpu) { $D3D11 = $true }
if ($Gpu) { $D3D11 = $true }

Set-Location P:\Roberts Game Projects\recomps\PCPorts\narc-recomp
if (-not $Capture) { $Capture = Get-ChildItem captures -Directory | ForEach-Object FullName }
# The capture's env.txt supplies the switches; clear the run script's so
# they do not override it.
Get-ChildItem Env:RECOMP_* | ForEach-Object { Remove-Item "Env:$($_.Name)" }

$failed = 0
foreach ($c in $Capture) {
    $c = (Resolve-Path $c).Path
    $env:RECOMP_PB_REPLAY = $c
    if ($Dump) { $env:RECOMP_PB_REPLAY_DUMP = "$c\diff_" } else { Remove-Item Env:RECOMP_PB_REPLAY_DUMP -ErrorAction SilentlyContinue }
    if ($Survey) { $env:RECOMP_PB_SURVEY = "1" } else { Remove-Item Env:RECOMP_PB_SURVEY -ErrorAction SilentlyContinue }
    if ($D3D11) { $env:RECOMP_NV2A_D3D11 = "1" } else { Remove-Item Env:RECOMP_NV2A_D3D11 -ErrorAction SilentlyContinue }
    if ($Gpu) { $env:RECOMP_PB_REPLAY_GPU = "1" } else { Remove-Item Env:RECOMP_PB_REPLAY_GPU -ErrorAction SilentlyContinue }
    if ($Tolerance -ge 0) { $env:RECOMP_NV2A_VALIDATE_TOLERANCE = "$Tolerance" } else { Remove-Item Env:RECOMP_NV2A_VALIDATE_TOLERANCE -ErrorAction SilentlyContinue }
    if ($CpuVsh) { $env:RECOMP_NV2A_GPU_VSH = "0" } else { Remove-Item Env:RECOMP_NV2A_GPU_VSH -ErrorAction SilentlyContinue }
    if ($VshTolerance -ge 0) { $env:RECOMP_NV2A_VSH_TOLERANCE = "$VshTolerance" } else { Remove-Item Env:RECOMP_NV2A_VSH_TOLERANCE -ErrorAction SilentlyContinue }
    if ($D3D11 -and $Dump) { $env:RECOMP_NV2A_VALIDATE_DUMP = "$c\d3dv_" } else { Remove-Item Env:RECOMP_NV2A_VALIDATE_DUMP -ErrorAction SilentlyContinue }
    if ($Fast) { $env:RECOMP_NV2A_FAST = "1" } else { Remove-Item Env:RECOMP_NV2A_FAST -ErrorAction SilentlyContinue }
    if ($ReplayTolerance -ge 0) { $env:RECOMP_PB_REPLAY_TOLERANCE = "$ReplayTolerance" } else { Remove-Item Env:RECOMP_PB_REPLAY_TOLERANCE -ErrorAction SilentlyContinue }
    $lines = & ".\build\$Config\narc_recomp.exe" 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match '^\[(REPLAY|CAPTURE|SURVEY|D3DV|D3D11)\]' }
    $rc = $LASTEXITCODE
    $lines | Where-Object { $_ -match '^\[SURVEY\]' } | ForEach-Object { $_.Substring(9) } | Out-File -Encoding utf8 "$c\survey.txt"
    $lines | Where-Object { $_ -notmatch '^\[SURVEY\]' } | ForEach-Object { "  $_" }
    "{0}: exit {1}" -f (Split-Path $c -Leaf), $rc
    if ($rc -ne 0) { $failed++ }
}
Remove-Item Env:RECOMP_PB_REPLAY, Env:RECOMP_PB_REPLAY_DUMP, Env:RECOMP_PB_SURVEY, Env:RECOMP_NV2A_D3D11, Env:RECOMP_NV2A_VALIDATE_DUMP, Env:RECOMP_PB_REPLAY_GPU -ErrorAction SilentlyContinue
exit $(if ($failed) { 1 } else { 0 })
