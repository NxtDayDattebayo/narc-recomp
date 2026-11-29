param([string]$Config = "Debug")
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
Remove-Item Env:RECOMP_PB_WALK, Env:RECOMP_WATCHDOG_SECS, Env:RECOMP_FB_DUMP, Env:RECOMP_FB_DUMP_FLIPS, Env:RECOMP_FRAME_TRACE, Env:RECOMP_FRAME_TRACE_METHODS, Env:RECOMP_TEX_DUMP, Env:RECOMP_TEX_DUMP_EVERY, Env:RECOMP_FIND_NAN -ErrorAction SilentlyContinue
Set-Location C:\recomp\narc-recomp
# Written line by line (Out-File buffers), so a reader polling the log sees
# each line as the game prints it.
$w = New-Object IO.StreamWriter("$PWD\last_run.log", $false, (New-Object Text.UTF8Encoding($false)))
$w.AutoFlush = $true
try {
    & ".\build\$Config\narc_recomp.exe" 2>&1 | ForEach-Object { $w.WriteLine("$_") }
} finally {
    $w.Close()
}
