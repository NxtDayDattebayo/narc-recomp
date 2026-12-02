# Regenerate NARC's translated code (src\recomp\gen) from default.xbe with
# xboxrecomp's recompiler. --opt is the default (register promotion, plain
# RAM accesses, the static x87 stack: docs\technical\opt-mode.md in
# xboxrecomp); -NoOpt writes the plain translation. The dispatch table is the
# compact one (--compact-dispatch: sorted read-only arrays, ~170 KB, where the
# flat table took a pointer per byte of code span).
#
#   powershell -ExecutionPolicy Bypass -File tools\regen_narc.ps1 [-NoOpt] [-GenDir <dir>]
#
# Uses xboxrecomp's cached analysis (tools\disasm\output, tools\func_id\output,
# tools\abi_analysis\output) for the XBE in ..\xboxrecomp\game_files.
# The generated code is the game's, translated: it stays out of git.
param([switch]$NoOpt, [string]$GenDir = "", [string]$XboxRecomp = "")

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
if (-not $XboxRecomp) { $XboxRecomp = Join-Path (Split-Path $root -Parent) "xboxrecomp" }
if (-not $GenDir) { $GenDir = Join-Path $root "src\recomp\gen" }
$xbe = Join-Path $XboxRecomp "game_files\default.xbe"
if (-not (Test-Path $xbe)) { throw "no $xbe (put the disc files in xboxrecomp\game_files)" }

$pyArgs = @("-3", "-m", "tools.recomp", $xbe, "--all", "--split", "100", "--gen-dir", $GenDir, "--compact-dispatch",
            "--native", (Join-Path $root "src\native\native.txt"),
            # entry/exit hooks on the guest's GPU waits, timed as spin by the frame log
            "--trace-functions", (Join-Path $root "src\native\spin_functions.json"))
if (-not $NoOpt) { $pyArgs += "--opt" }
Push-Location $XboxRecomp
try {
    & py @pyArgs
    if ($LASTEXITCODE -ne 0) { throw "tools.recomp failed ($LASTEXITCODE)" }
} finally { Pop-Location }

# The one hand change NARC's tree carries: the audio DSP reset in
# sub_0023B1F5 (DSOUND) waits for a DSP state the emulated APU never reaches; skip it
# (the "DSP-reset probe"). Applied to the generated text so a regeneration
# keeps it.
$f = Join-Path $GenDir "recomp_0173.c"
$text = [IO.File]::ReadAllText($f)
$from = "if (CMP_EQ(_fa, _fb)) goto loc_0023B299; /* je: equal / zero */"
$to = "goto loc_0023B299; /* PROBE: skip DSP reset */ /* je: equal / zero */"
$n = ([regex]::Matches($text, [regex]::Escape($from))).Count
if ($n -ne 1) { throw "recomp_0173.c: expected the DSP-reset branch once, found $n" }
[IO.File]::WriteAllText($f, $text.Replace($from, $to))
Write-Host "regenerated $GenDir$(if ($NoOpt) { '' } else { ' (--opt)' }), DSP-reset skip applied"
