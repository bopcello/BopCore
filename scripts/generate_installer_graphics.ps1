# PowerShell script to generate custom WiX installer banners and app_icon.ico from assets\app_icon.png
Add-Type -AssemblyName System.Drawing

$srcLogoPath = "assets\app_icon.png"
if (-not (Test-Path $srcLogoPath)) {
    Write-Error "Source app_icon.png not found at $srcLogoPath"
}

$resolvedSrc = (Resolve-Path $srcLogoPath).Path
$srcLogo = [System.Drawing.Image]::FromFile($resolvedSrc)

New-Item -ItemType Directory -Force -Path "windows\installer\resources" | Out-Null

# 0. Generate multi-resolution app_icon.ico (256, 64, 48, 32, 16)
$sizes = @(256, 64, 48, 32, 16)
$pngBytesList = New-Object System.Collections.Generic.List[byte[]]
foreach ($sz in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap($sz, $sz)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.DrawImage($srcLogo, 0, 0, $sz, $sz)
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngBytesList.Add($ms.ToArray())
    $ms.Dispose()
    $g.Dispose()
    $bmp.Dispose()
}

$icoPath = "windows\installer\resources\app_icon.ico"
$fs = [System.IO.File]::Create($icoPath)
$bw = New-Object System.IO.BinaryWriter($fs)
# ICONDIR header
$bw.Write([uint16]0) # Reserved
$bw.Write([uint16]1) # Type (1 = ICO)
$bw.Write([uint16]$sizes.Count) # Count
$offset = 6 + (16 * $sizes.Count)
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $sz = $sizes[$i]
    $bytes = $pngBytesList[$i]
    $dimByte = if ($sz -ge 256) { [byte]0 } else { [byte]$sz }
    $bw.Write($dimByte) # Width
    $bw.Write($dimByte) # Height
    $bw.Write([byte]0)  # Color count
    $bw.Write([byte]0)  # Reserved
    $bw.Write([uint16]1) # Color planes
    $bw.Write([uint16]32) # Bits per pixel
    $bw.Write([uint32]$bytes.Length) # Size of image data
    $bw.Write([uint32]$offset) # Offset of image data
    $offset += $bytes.Length
}
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $bw.Write($pngBytesList[$i])
}
$bw.Flush()
$bw.Dispose()
$fs.Dispose()

# 1. Generate WixUIDialogBmp (493 x 312) - Welcome/Completion Dialog Banner
$dlgWidth = 493
$dlgHeight = 312
$dlgBmp = New-Object System.Drawing.Bitmap($dlgWidth, $dlgHeight)
$gDlg = [System.Drawing.Graphics]::FromImage($dlgBmp)
$gDlg.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$gDlg.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality

# Dark sleek background for the left 164px sidebar panel
$brushLeft = New-Object System.Drawing.SolidBrush([System.Drawing.ColorTranslator]::FromHtml("#0F172A"))
$gDlg.FillRectangle($brushLeft, 0, 0, 164, 312)

# White background for right side 329px where text is displayed
$brushRight = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::White)
$gDlg.FillRectangle($brushRight, 164, 0, 329, 312)

# Draw Logo centered on the left 164x312 sidebar
$logoSize = 120
$logoX = [int]((164 - $logoSize) / 2)
$logoY = [int]((312 - $logoSize) / 2)
$gDlg.DrawImage($srcLogo, $logoX, $logoY, $logoSize, $logoSize)

$dlgBmp.Save("windows\installer\dlgbmp.bmp", [System.Drawing.Imaging.ImageFormat]::Bmp)
$gDlg.Dispose()
$dlgBmp.Dispose()

# 2. Generate WixUIBannerBmp (493 x 58) - Interior Dialog Header Banner
$bannerWidth = 493
$bannerHeight = 58
$bannerBmp = New-Object System.Drawing.Bitmap($bannerWidth, $bannerHeight)
$gBanner = [System.Drawing.Graphics]::FromImage($bannerBmp)
$gBanner.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$gBanner.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality

# White background for top header banner
$gBanner.FillRectangle($brushRight, 0, 0, $bannerWidth, $bannerHeight)

# Draw small logo on right side of top banner
$smLogoSize = 46
$gBanner.DrawImage($srcLogo, ($bannerWidth - $smLogoSize - 10), 6, $smLogoSize, $smLogoSize)

$bannerBmp.Save("windows\installer\bannrbmp.bmp", [System.Drawing.Imaging.ImageFormat]::Bmp)
$gBanner.Dispose()
$bannerBmp.Dispose()
$srcLogo.Dispose()
$brushLeft.Dispose()
$brushRight.Dispose()

Write-Host "Successfully generated installer graphics:"
Write-Host "- windows\installer\resources\app_icon.ico"
Write-Host "- windows\installer\dlgbmp.bmp"
Write-Host "- windows\installer\bannrbmp.bmp"

