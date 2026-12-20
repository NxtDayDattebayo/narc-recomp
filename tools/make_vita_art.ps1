# Draws the PS Vita bubble and LiveArea art into vita\sce_sys\. All of it is
# original art: plain text in Segoe UI or Arial, a red and blue light bar on
# dark ink, nothing taken from the game (no box art, logo, characters or
# screenshots).
#   icon0.png            128x128  the bubble (NARC00001): "Narc" / "Vita port"
#   icon0_test.png       128x128  the test build's bubble (NARC00002): "N" + "TEST" tag
#   pic0.png             960x544  the splash: "Narc Vita port"
#   livearea\bg.png      840x500  LiveArea background: "Narc Vita port"
#   livearea\startup.png 280x158  LiveArea start button: "N  START"
# The Vita wants 8-bit palette PNGs: the 32-bit drawings go through pngquant
# in WSL. Rerun only to change the art; the results are committed.
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = "Stop"
$root = Join-Path $PSScriptRoot "..\vita\sce_sys"
New-Item -ItemType Directory -Force (Join-Path $root "livearea") | Out-Null

$ink   = [Drawing.Color]::FromArgb(255, 18, 18, 24)
$ink2  = [Drawing.Color]::FromArgb(255, 30, 30, 40)
$red   = [Drawing.Color]::FromArgb(255, 230, 30, 30)
$blue  = [Drawing.Color]::FromArgb(255, 40, 90, 240)
$grey  = [Drawing.Color]::FromArgb(255, 170, 170, 180)
$white = [Drawing.Color]::White

function New-Rounded([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $p.AddArc($x, $y, $r, $r, 180, 90); $p.AddArc($x + $w - $r, $y, $r, $r, 270, 90)
    $p.AddArc($x + $w - $r, $y + $h - $r, $r, $r, 0, 90); $p.AddArc($x, $y + $h - $r, $r, $r, 90, 90)
    $p.CloseFigure(); $p
}

function Draw-Text($g, [string]$text, [string]$font, [single]$px, $color, [single]$x, [single]$y, [single]$w, [single]$h,
                   [Drawing.FontStyle]$style = [Drawing.FontStyle]::Bold) {
    $f = New-Object Drawing.Font $font, $px, $style, ([Drawing.GraphicsUnit]::Pixel)
    $fmt = New-Object Drawing.StringFormat; $fmt.Alignment = "Center"; $fmt.LineAlignment = "Center"
    $g.DrawString($text, $f, (New-Object Drawing.SolidBrush $color), (New-Object Drawing.RectangleF $x, $y, $w, $h), $fmt)
}

# The light bar: red and blue halves.
function Draw-Bar($g, [single]$x, [single]$y, [single]$w, [single]$h) {
    $g.FillRectangle((New-Object Drawing.SolidBrush $red), $x, $y, $w / 2, $h)
    $g.FillRectangle((New-Object Drawing.SolidBrush $blue), $x + $w / 2, $y, $w / 2, $h)
}

# Faint diagonal stripes, a plain background texture.
function Draw-Stripes($g, [int]$w, [int]$h) {
    $pen = New-Object Drawing.Pen $ink2, 18
    for ($x = -$h; $x -lt $w; $x += 60) { $g.DrawLine($pen, $x, $h, $x + $h, 0) }
}

function New-Canvas([int]$w, [int]$h) {
    $bmp = New-Object Drawing.Bitmap $w, $h
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = "AntiAlias"; $g.TextRenderingHint = "AntiAliasGridFit"
    $g.Clear($ink)
    , @($bmp, $g)
}

function Save-Png($bmp, $g, [string]$path) {
    $g.Dispose(); $bmp.Save($path, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
}

$regular = [Drawing.FontStyle]::Regular

# The bubble: on a full square (the Vita masks it to a circle).
$c = New-Canvas 128 128; $bmp = $c[0]; $g = $c[1]
Draw-Bar $g 24 24 80 12
Draw-Text $g "Narc" "Segoe UI Semibold" 38 $white 0 36 128 50 $regular
Draw-Text $g "Vita port" "Segoe UI" 19 $grey 0 80 128 26 $regular
Save-Png $bmp $g (Join-Path $root "icon0.png")

# The test build's bubble: the Windows icon's "N" under the bar, tagged TEST.
$c = New-Canvas 128 128; $bmp = $c[0]; $g = $c[1]
Draw-Bar $g 20 22 88 18
Draw-Text $g "N" "Arial Black" 74 $white 0 22 128 104
$g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 250, 200, 40))), (New-Rounded 34 96 60 20 8))
Draw-Text $g "TEST" "Arial" 13 $ink 34 96 60 20
Save-Png $bmp $g (Join-Path $root "icon0_test.png")

# The splash and the LiveArea background: one layout, scaled to the height
# (bars top and bottom, the title, a two-colour rule, a subtitle).
function Draw-Page([int]$w, [int]$h, [string]$path) {
    $c = New-Canvas $w $h; $bmp = $c[0]; $g = $c[1]
    Draw-Stripes $g $w $h
    Draw-Bar $g 0 0 $w ([int]($h * 0.05))
    Draw-Bar $g 0 ($h - [int]($h * 0.02)) $w ([int]($h * 0.02))
    $s = $h / 500.0
    Draw-Text $g "Narc Vita port" "Segoe UI Semibold" (88 * $s) $white 0 (130 * $s) $w (130 * $s) $regular
    $rw = 360 * $s; Draw-Bar $g (($w - $rw) / 2) (268 * $s) $rw (6 * $s)
    Draw-Text $g "unofficial static recompilation" "Segoe UI" (28 * $s) $grey 0 (290 * $s) $w (50 * $s) $regular
    Save-Png $bmp $g $path
}
Draw-Page 960 544 (Join-Path $root "pic0.png")
Draw-Page 840 500 (Join-Path $root "livearea\bg.png")

# The start button.
$c = New-Canvas 280 158; $bmp = $c[0]; $g = $c[1]
Draw-Bar $g 0 0 280 14
Draw-Text $g "N" "Arial Black" 70 $white 0 20 120 138
Draw-Text $g "START" "Arial Black" 34 $white 100 20 180 138
Save-Png $bmp $g (Join-Path $root "livearea\startup.png")

# To 8-bit palette PNGs.
$wsl = (& wsl wslpath -a ($root -replace '\\', '/')).Trim()
& wsl -e pngquant --force --ext .png 256 "$wsl/icon0.png" "$wsl/icon0_test.png" "$wsl/pic0.png" "$wsl/livearea/bg.png" "$wsl/livearea/startup.png"
if ($LASTEXITCODE -ne 0) { throw "pngquant failed ($LASTEXITCODE)" }
Get-ChildItem -Recurse $root -Filter *.png | Select-Object FullName, Length
