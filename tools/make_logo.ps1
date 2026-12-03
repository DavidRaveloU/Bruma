# Builds assets/bruma.ico (the icon of Bruma.exe) from a square PNG, scaled with GDI+; no other tool is needed.
# Run from the repository root: powershell -File tools/make_logo.ps1 <logo.png>
# The icon of the Files windows is a different one (assets/files.ico, drawn by tools/make_icon.py).
param([Parameter(Mandatory)][string]$Source)

Add-Type -AssemblyName System.Drawing

$sizes = 16, 24, 32, 48, 64, 128, 256
$original = [Drawing.Image]::FromFile((Resolve-Path $Source).Path)
if ($original.Width -ne $original.Height) { throw "The logo must be square, it is $($original.Width)x$($original.Height)" }

function Scale($image, [int]$size) {
    $bitmap = New-Object Drawing.Bitmap $size, $size, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $canvas = [Drawing.Graphics]::FromImage($bitmap)
    $canvas.InterpolationMode = 'HighQualityBicubic'
    $canvas.PixelOffsetMode = 'HighQuality'
    $canvas.SmoothingMode = 'HighQuality'
    $canvas.DrawImage($image, 0, 0, $size, $size)
    $canvas.Dispose()
    $bitmap
}

# Halving until it is under twice the target keeps the detail that one big step would lose.
function Frame($size) {
    $current = $original
    while ([int]($current.Width / 2) -ge $size) {
        $next = Scale $current ([int]($current.Width / 2))
        if ($current -ne $original) { $current.Dispose() }
        $current = $next
    }
    $final = Scale $current $size
    if ($current -ne $original) { $current.Dispose() }
    $stream = New-Object IO.MemoryStream
    $final.Save($stream, [Drawing.Imaging.ImageFormat]::Png)
    $final.Dispose()
    , $stream.ToArray()
}

$frames = foreach ($size in $sizes) { , (Frame $size) }
$original.Dispose()

$out = New-Object IO.MemoryStream
$writer = New-Object IO.BinaryWriter $out
$writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dimension = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
    $writer.Write([byte]$dimension); $writer.Write([byte]$dimension); $writer.Write([byte]0); $writer.Write([byte]0)
    $writer.Write([uint16]1); $writer.Write([uint16]32)
    $writer.Write([uint32]$frames[$i].Length); $writer.Write([uint32]$offset)
    $offset += $frames[$i].Length
}
foreach ($frame in $frames) { $writer.Write($frame) }
$writer.Flush()

$target = Join-Path $PSScriptRoot '..\assets\bruma.ico'
[IO.File]::WriteAllBytes($target, $out.ToArray())
"{0} {1} bytes, {2} sizes" -f (Resolve-Path $target).Path, $out.Length, $sizes.Count
