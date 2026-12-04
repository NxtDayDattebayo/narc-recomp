# Regenerate NARC's translated code (src\recomp\gen) from default.xbe with
# xboxrecomp's recompiler. --opt is the default (register promotion, plain
# RAM accesses, the static x87 stack: docs\technical\opt-mode.md in
# xboxrecomp); -NoOpt writes the plain translation. The dispatch table is the
# compact one (--compact-dispatch: sorted read-only arrays, ~170 KB, where the
# flat table took a pointer per byte of code span).
#
#   powershell -ExecutionPolicy Bypass -File tools\regen_narc.ps1 [-NoOpt] [-GenDir <dir>]
#              [-TraceFunctions <json>]
#
# -TraceFunctions adds entry/exit hooks on more functions (a JSON object of
# "0xVA": "note", merged with src\native\spin_functions.json); use it with
# -GenDir for a traced tree, and build that with -DNARC_GEN_DIR=<dir>.
#
# Uses xboxrecomp's cached analysis (tools\disasm\output, tools\func_id\output,
# tools\abi_analysis\output) for the XBE in ..\xboxrecomp\game_files.
# The generated code is the game's, translated: it stays out of git.
param([switch]$NoOpt, [string]$GenDir = "", [string]$XboxRecomp = "", [string]$TraceFunctions = "")

$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
if (-not $XboxRecomp) { $XboxRecomp = Join-Path (Split-Path $root -Parent) "xboxrecomp" }
if (-not $GenDir) { $GenDir = Join-Path $root "src\recomp\gen" }
$xbe = Join-Path $XboxRecomp "game_files\default.xbe"
if (-not (Test-Path $xbe)) { throw "no $xbe (put the disc files in xboxrecomp\game_files)" }

# entry/exit hooks on the guest's GPU waits, timed as spin by the frame log
$traceJson = Join-Path $root "src\native\spin_functions.json"
if ($TraceFunctions) {
    $merged = @{}
    foreach ($j in @($traceJson, $TraceFunctions)) {
        (Get-Content $j -Raw | ConvertFrom-Json).PSObject.Properties | ForEach-Object { $merged[$_.Name] = $_.Value }
    }
    $traceJson = Join-Path $env:TEMP "narc_trace_functions.json"
    $merged | ConvertTo-Json | Set-Content $traceJson -Encoding ascii
    Write-Host "tracing $($merged.Count) functions ($traceJson)"
}
$pyArgs = @("-3", "-m", "tools.recomp", $xbe, "--all", "--split", "100", "--gen-dir", $GenDir, "--compact-dispatch",
            "--native", (Join-Path $root "src\native\native.txt"),
            "--trace-functions", $traceJson)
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
