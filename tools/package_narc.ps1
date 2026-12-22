# Assembles a ready-to-play NARC folder (-Dest) from the
# Release build, and puts a shortcut on the desktop. The exe carries its play
# settings, so the folder needs no script or environment:
#   narc_recomp.exe, vcruntime140.dll, mkb.ini, CONTROLS.md, game\ (disc files)
# The folder holds the game files: it stays local, never in the repo.
#
#   powershell -ExecutionPolicy Bypass -File tools\package_narc.ps1 -Dest <play folder> -GameFiles <disc files folder>
# -GameFiles is the folder with default.xbe, jarvos.xbe, Data and classic.
param([Parameter(Mandatory = $true)][string]$Dest,
      [Parameter(Mandatory = $true)][string]$GameFiles)

$root = Split-Path $PSScriptRoot
$exe = "$root\build\Release\narc_recomp.exe"
if (-not (Test-Path $exe)) { throw "$exe not found: build Release first." }
if (-not (Test-Path "$GameFiles\default.xbe")) { throw "no default.xbe in $GameFiles" }

New-Item -ItemType Directory -Force "$Dest\game" | Out-Null
Copy-Item $exe, "$root\mkb.ini", "$root\CONTROLS.md" $Dest -Force
# The VC++ runtime, app-local, so a PC without the redistributable still runs it.
$vcrt = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT\vcruntime140.dll" |
        Sort-Object FullName | Select-Object -Last 1
if ($vcrt) { Copy-Item $vcrt.FullName $Dest -Force } else { Write-Warning "vcruntime140.dll not found; the PC needs the VC++ redistributable" }

# Disc contents only: game_files also holds extracted assets and test files.
Copy-Item "$GameFiles\default.xbe", "$GameFiles\jarvos.xbe" "$Dest\game" -Force
foreach ($dir in "Data", "classic") {
    robocopy "$GameFiles\$dir" "$Dest\game\$dir" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "copying $dir failed (robocopy $LASTEXITCODE)" }
}

$lnk = Join-Path ([Environment]::GetFolderPath("Desktop")) "Narc.lnk"
$sh = (New-Object -ComObject WScript.Shell).CreateShortcut($lnk)
$sh.TargetPath = "$Dest\narc_recomp.exe"
$sh.WorkingDirectory = $Dest
$sh.IconLocation = "$Dest\narc_recomp.exe,0"
$sh.Description = "NARC"
$sh.Save()
Write-Host "packaged $Dest; shortcut $lnk"
