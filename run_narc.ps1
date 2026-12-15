# Development launcher (the exe also runs on its own: it carries these
# settings as defaults; tools\package_narc.ps1 builds the play folder).
# Starts NARC to play: the Release build, the D3D11 back end in fast mode,
# vertex programs on the GPU, movies through the PVIDEO overlay (Data\FMV), an Xbox controller
# and mouse+keyboard at the same time (CONTROLS.md, mkb.ini). Every RECOMP_
# variable already in the environment is cleared first, so nothing left over
# from an earlier session changes how it runs.
#
#   powershell -ExecutionPolicy Bypass -File P:\Roberts Game Projects\recomps\PCPorts\narc-recomp\run_narc.ps1
#
#   -Config Debug: build\Debug instead (rebuild it first; it goes stale).
#   $env:NARC_BUILD_DIR = "build32": run another build tree (see below).
#   -Set "NAME=value;NAME=value": extra RECOMP_ settings, applied after the
#        defaults (the test scripts pass theirs this way; tools\narc_drive.ps1).
# The game's output goes to last_run.log.
param([string]$Config = "Release", [string]$Set = "")

Get-ChildItem Env:RECOMP_* | ForEach-Object { Remove-Item "Env:$($_.Name)" }

$env:RECOMP_VBLANK = "paced"
$env:RECOMP_PB_EXEC = "1"
$env:RECOMP_AC97_READY = "1"
$env:RECOMP_FB_WINDOW = "1"
$env:RECOMP_TITLE_KEVENTS = "1"
$env:RECOMP_KEYBOARD = "1"
$env:RECOMP_USB = "1"
$env:RECOMP_CONTIG_AVOID_IMAGE = "1"
$env:RECOMP_FB_VA = "0x8244C000"
$env:RECOMP_FB_PITCH = "2560"
$env:RECOMP_NV2A_D3D11 = "1"         # GPU back end
$env:RECOMP_NV2A_GPU_VSH = "1"       # vertex programs on the GPU
$env:RECOMP_NV2A_DIRECT_PRESENT = "1" # frames to the window from the GPU, no readback
$env:RECOMP_NV2A_FAST = "1"           # hardware raster and sampling, not bit-exact
                                      # (exact mode: -Set "RECOMP_NV2A_FAST=0")
# Controller and mouse+keyboard together, merged into one pad (no switching).
# Mouse+keyboard settings and key map: mkb.ini. F9 frees the mouse.
$env:RECOMP_MKB = "1"
# A stall of 8 s without a frame dumps every guest thread (waits, IRQL, DPC
# queue, native stacks) to the log, once per stall: the intermittent early
# hang has to be caught in normal play to be understood.
$env:RECOMP_HANG_DUMP = "8"
$env:RECOMP_MKB_INI = "P:\Roberts Game Projects\recomps\PCPorts\narc-recomp\mkb.ini"

foreach ($kv in ($Set -split ';' | Where-Object { $_ -match '^RECOMP_\w+=' })) {
    $name, $value = $kv -split '=', 2
    Set-Item "Env:$name" $value
}

Set-Location P:\Roberts Game Projects\recomps\PCPorts\narc-recomp
# NARC_BUILD_DIR picks another build tree (build32 = the Win32 build,
# build_block = x64 with the guest block); the smoke and profile scripts
# pass it through untouched.
$buildDir = if ($env:NARC_BUILD_DIR) { $env:NARC_BUILD_DIR } else { "build" }
$exe = ".\$buildDir\$Config\narc_recomp.exe"
if (-not (Test-Path $exe)) { throw "$exe not found: build the $Config configuration first." }
Write-Host ("{0} (built {1:yyyy-MM-dd HH:mm})" -f (Resolve-Path $exe), (Get-Item $exe).LastWriteTime)
# Written line by line (Out-File buffers), so a reader polling the log sees
# each line as the game prints it.
$w = New-Object IO.StreamWriter("$PWD\last_run.log", $false, (New-Object Text.UTF8Encoding($false)))
$w.AutoFlush = $true
try {
    & $exe 2>&1 | ForEach-Object { $w.WriteLine("$_") }
} finally {
    $w.Close()
}
