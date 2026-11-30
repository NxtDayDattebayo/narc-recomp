# Draws src\narc.ico: a red "N" over a police light bar, at 256, 48, 32 and
# 16 px, each stored as a PNG inside the .ico. Rerun only to change the icon.
Add-Type -AssemblyName System.Drawing
$out = Join-Path $PSScriptRoot "..\src\narc.ico"
$sizes = 256, 48, 32, 16
$pngs = foreach ($s in $sizes) {
    $bmp = New-Object Drawing.Bitmap $s, $s
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = "AntiAlias"; $g.TextRenderingHint = "AntiAliasGridFit"
    $r = [single]($s * 0.18)
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $w = [single]($s - 1)
    $path.AddArc(0, 0, $r, $r, 180, 90); $path.AddArc($w - $r, 0, $r, $r, 270, 90)
    $path.AddArc($w - $r, $w - $r, $r, $r, 0, 90); $path.AddArc(0, $w - $r, $r, $r, 90, 90)
    $path.CloseFigure()
    $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 18, 18, 24))), $path)
    # Light bar: red and blue halves along the top.
    $bar = [single]($s * 0.16); $inset = [single]($s * 0.12)
    $half = [single](($s - 2 * $inset) / 2)
    $g.FillRectangle((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 230, 30, 30))), $inset, $inset, $half, $bar)
    $g.FillRectangle((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 40, 90, 240))), $inset + $half, $inset, $half, $bar)
    $font = New-Object Drawing.Font "Arial Black", ([single]($s * 0.58)), ([Drawing.FontStyle]::Bold), ([Drawing.GraphicsUnit]::Pixel)
    $fmt = New-Object Drawing.StringFormat; $fmt.Alignment = "Center"; $fmt.LineAlignment = "Center"
    $rect = New-Object Drawing.RectangleF 0, ([single]($s * 0.14)), $s, ([single]($s * 0.9))
    $g.DrawString("N", $font, [Drawing.Brushes]::White, $rect, $fmt)
    $g.Dispose()
    $ms = New-Object IO.MemoryStream
    $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    , $ms.ToArray()
}
$f = New-Object IO.BinaryWriter ([IO.File]::Create($out))
$f.Write([uint16]0); $f.Write([uint16]1); $f.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $d = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
    $f.Write([byte]$d); $f.Write([byte]$d); $f.Write([byte]0); $f.Write([byte]0)
    $f.Write([uint16]1); $f.Write([uint16]32)
    $f.Write([uint32]$pngs[$i].Length); $f.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $f.Write($p) }
$f.Close()
Write-Host "wrote $out"
