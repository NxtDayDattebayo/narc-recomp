# Draws the PS Vita bubble and LiveArea art into vita\sce_sys\ (original art:
# the Windows icon's design, tools\make_icon.ps1 -- a white "N" under a red
# and blue police light bar -- nothing taken from the game):
#   icon0.png            128x128  the bubble (NARC00001)
#   icon0_test.png       128x128  the same with a "TEST" tag (NARC00002)
#   livearea\bg.png      840x500  LiveArea background
#   livearea\startup.png 280x158  LiveArea start button
# The Vita wants 8-bit palette PNGs: the 32-bit drawings go through pngquant
# in WSL. Rerun only to change the art; the results are committed.
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = "Stop"
$root = Join-Path $PSScriptRoot "..\vita\sce_sys"
New-Item -ItemType Directory -Force (Join-Path $root "livearea") | Out-Null

$ink   = [Drawing.Color]::FromArgb(255, 18, 18, 24)
$red   = [Drawing.Color]::FromArgb(255, 230, 30, 30)
$blue  = [Drawing.Color]::FromArgb(255, 40, 90, 240)

function New-Rounded([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $p.AddArc($x, $y, $r, $r, 180, 90); $p.AddArc($x + $w - $r, $y, $r, $r, 270, 90)
    $p.AddArc($x + $w - $r, $y + $h - $r, $r, $r, 0, 90); $p.AddArc($x, $y + $h - $r, $r, $r, 90, 90)
    $p.CloseFigure(); $p
}

function Draw-Text($g, [string]$text, [string]$font, [single]$px, $color, [single]$x, [single]$y, [single]$w, [single]$h) {
    $f = New-Object Drawing.Font $font, $px, ([Drawing.FontStyle]::Bold), ([Drawing.GraphicsUnit]::Pixel)
    $fmt = New-Object Drawing.StringFormat; $fmt.Alignment = "Center"; $fmt.LineAlignment = "Center"
    $g.DrawString($text, $f, (New-Object Drawing.SolidBrush $color), (New-Object Drawing.RectangleF $x, $y, $w, $h), $fmt)
}

# The light bar: red and blue halves.
function Draw-Bar($g, [single]$x, [single]$y, [single]$w, [single]$h) {
    $g.FillRectangle((New-Object Drawing.SolidBrush $red), $x, $y, $w / 2, $h)
    $g.FillRectangle((New-Object Drawing.SolidBrush $blue), $x + $w / 2, $y, $w / 2, $h)
}

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object Drawing.Bitmap $w, $h
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = "AntiAlias"; $g.TextRenderingHint = "AntiAliasGridFit"
    , @($bmp, $g)
}

function Save-Png($bmp, [string]$path) {
    $bmp.Save($path, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
}

# The bubble: the Windows icon at 128 px, on a full square (the Vita masks
# it to a circle), optionally tagged.
function Draw-Icon([string]$path, [string]$tag) {
    $c = New-Canvas 128 128; $bmp = $c[0]; $g = $c[1]
    $g.Clear($ink)
    Draw-Bar $g 20 22 88 18
    Draw-Text $g "N" "Arial Black" 74 ([Drawing.Color]::White) 0 22 128 104
    if ($tag) {
        $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 250, 200, 40))),
                    (New-Rounded 34 96 60 20 8))
        Draw-Text $g $tag "Arial" 13 $ink 34 96 60 20
    }
    $g.Dispose(); Save-Png $bmp $path
}

Draw-Icon (Join-Path $root "icon0.png") ""
Draw-Icon (Join-Path $root "icon0_test.png") "TEST"

# LiveArea background: the light bar across the top, the name, a line under it.
$c = New-Canvas 840 500; $bmp = $c[0]; $g = $c[1]
$g.Clear($ink)
Draw-Bar $g 0 0 840 26
Draw-Text $g "NARC" "Arial Black" 150 ([Drawing.Color]::White) 0 120 840 200
Draw-Text $g "static recompilation" "Arial" 30 ([Drawing.Color]::FromArgb(255, 170, 170, 180)) 0 310 840 50
$g.Dispose(); Save-Png $bmp (Join-Path $root "livearea\bg.png")

# The start button.
$c = New-Canvas 280 158; $bmp = $c[0]; $g = $c[1]
$g.Clear($ink)
Draw-Bar $g 0 0 280 14
Draw-Text $g "N" "Arial Black" 70 ([Drawing.Color]::White) 0 20 120 138
Draw-Text $g "START" "Arial Black" 34 ([Drawing.Color]::White) 100 20 180 138
$g.Dispose(); Save-Png $bmp (Join-Path $root "livearea\startup.png")

# To 8-bit palette PNGs.
$wsl = (& wsl wslpath -a ($root -replace '\\', '/')).Trim()
& wsl -e pngquant --force --ext .png 256 "$wsl/icon0.png" "$wsl/icon0_test.png" "$wsl/livearea/bg.png" "$wsl/livearea/startup.png"
if ($LASTEXITCODE -ne 0) { throw "pngquant failed ($LASTEXITCODE)" }
Get-ChildItem -Recurse $root -Filter *.png | Select-Object FullName, Length
