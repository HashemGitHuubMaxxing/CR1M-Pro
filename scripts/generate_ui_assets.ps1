param(
    [string]$SourceLogo = ""
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent $PSScriptRoot
$resDir = Join-Path $root "resources"
$masterLogo = Join-Path $resDir "source_logo.png"

if ($SourceLogo -and (Test-Path -LiteralPath $SourceLogo)) {
    Copy-Item -LiteralPath $SourceLogo -Destination $masterLogo -Force
}
if (-not (Test-Path -LiteralPath $masterLogo)) {
    throw "Master logo not found: $masterLogo"
}

function New-RoundedRectPath([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $d = [float]($r * 2.0)
    $path.AddArc($x, $y, $d, $d, 180, 90)
    $path.AddArc([float]($x + $w - $d), $y, $d, $d, 270, 90)
    $path.AddArc([float]($x + $w - $d), [float]($y + $h - $d), $d, $d, 0, 90)
    $path.AddArc($x, [float]($y + $h - $d), $d, $d, 90, 90)
    $path.CloseFigure()
    return $path
}

function Draw-ObsidianPlate($g, [float]$x, [float]$y, [float]$s, [float]$radius, [float]$rimWidth) {
    $plate = New-RoundedRectPath $x $y $s $s $radius
    $pTop = [System.Drawing.PointF]::new($x, $y)
    $pBot = [System.Drawing.PointF]::new($x, [float]($y + $s))
    $pEnd = [System.Drawing.PointF]::new([float]($x + $s), [float]($y + $s))

    $bgBrush = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
        $pTop, $pBot,
        [System.Drawing.Color]::FromArgb(255, 24, 32, 46),
        [System.Drawing.Color]::FromArgb(255, 7, 9, 14)
    )
    $g.FillPath($bgBrush, $plate)
    $bgBrush.Dispose()

    $state = $g.Save()
    $g.SetClip($plate)
    $auraPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $auraPath.AddEllipse([float]($x - $s * 0.16), [float]($y - $s * 0.42), [float]($s * 1.32), [float]($s * 0.96))
    $auraBrush = [System.Drawing.Drawing2D.PathGradientBrush]::new($auraPath)
    $auraBrush.CenterColor = [System.Drawing.Color]::FromArgb(56, 224, 236, 255)
    $auraBrush.SurroundColors = [System.Drawing.Color[]]@([System.Drawing.Color]::FromArgb(0, 150, 170, 200))
    $g.FillPath($auraBrush, $auraPath)
    $auraBrush.Dispose(); $auraPath.Dispose()

    $sheenBrush = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
        $pTop, $pEnd,
        [System.Drawing.Color]::FromArgb(34, 255, 255, 255),
        [System.Drawing.Color]::FromArgb(0, 255, 255, 255)
    )
    $g.FillRectangle($sheenBrush, $x, $y, $s, $s)
    $sheenBrush.Dispose()
    $g.Restore($state)

    $rimBrush = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
        $pTop, $pEnd,
        [System.Drawing.Color]::FromArgb(245, 246, 250, 255),
        [System.Drawing.Color]::FromArgb(145, 146, 166, 198)
    )
    $pen = [System.Drawing.Pen]::new($rimBrush, $rimWidth)
    $g.DrawPath($pen, $plate)
    $pen.Dispose(); $rimBrush.Dispose(); $plate.Dispose()
}

function Apply-OpticalSharpen([System.Drawing.Bitmap]$bmp, [double]$amount) {
    $w = $bmp.Width; $h = $bmp.Height
    $out = [System.Drawing.Bitmap]::new($w, $h, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $h; $y++) {
        for ($x = 0; $x -lt $w; $x++) {
            $c = $bmp.GetPixel($x, $y)
            if ($c.A -eq 0 -or $x -eq 0 -or $y -eq 0 -or $x -eq ($w - 1) -or $y -eq ($h - 1)) {
                $out.SetPixel($x, $y, $c)
                continue
            }
            $n1 = $bmp.GetPixel($x - 1, $y)
            $n2 = $bmp.GetPixel($x + 1, $y)
            $n3 = $bmp.GetPixel($x, $y - 1)
            $n4 = $bmp.GetPixel($x, $y + 1)
            $avgR = ($n1.R + $n2.R + $n3.R + $n4.R) * 0.25
            $avgG = ($n1.G + $n2.G + $n3.G + $n4.G) * 0.25
            $avgB = ($n1.B + $n2.B + $n3.B + $n4.B) * 0.25
            $r = [int][Math]::Max(0, [Math]::Min(255, [Math]::Round($c.R + ($c.R - $avgR) * $amount)))
            $g = [int][Math]::Max(0, [Math]::Min(255, [Math]::Round($c.G + ($c.G - $avgG) * $amount)))
            $b = [int][Math]::Max(0, [Math]::Min(255, [Math]::Round($c.B + ($c.B - $avgB) * $amount)))
            $out.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($c.A, $r, $g, $b))
        }
    }
    return $out
}

function Draw-ShadowedSprite($g, [System.Drawing.Bitmap]$sprite, [float]$dx, [float]$dy, [float]$dw, [float]$dh, [float]$shOffY, [double]$shAlpha) {
    $sh = [System.Drawing.Bitmap]::new($sprite.Width, $sprite.Height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $sprite.Height; $y++) {
        for ($x = 0; $x -lt $sprite.Width; $x++) {
            $a = $sprite.GetPixel($x, $y).A
            if ($a -gt 0) {
                $sa = [int][Math]::Min(255, [Math]::Round($a * $shAlpha))
                $sh.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($sa, 0, 2, 6))
            }
        }
    }
    $g.DrawImage($sh, $dx, [float]($dy + $shOffY), $dw, $dh)
    $sh.Dispose()
    $g.DrawImage($sprite, $dx, $dy, $dw, $dh)
}

function Write-DeterministicIcoFrames([System.Collections.Generic.List[object]]$frames, [string]$outPath) {
    $ms = [System.IO.MemoryStream]::new()
    $bw = [System.IO.BinaryWriter]::new($ms)
    $bw.Write([uint16]0)
    $bw.Write([uint16]1)
    $bw.Write([uint16]$frames.Count)

    $offset = 6 + ($frames.Count * 16)
    foreach ($f in $frames) {
        [byte[]]$fb = $f.Bytes
        $dim = if ($f.Size -ge 256) { [byte]0 } else { [byte]$f.Size }
        $bw.Write($dim)
        $bw.Write($dim)
        $bw.Write([byte]0)
        $bw.Write([byte]0)
        $bw.Write([uint16]1)
        $bw.Write([uint16]32)
        $bw.Write([uint32]$fb.Length)
        $bw.Write([uint32]$offset)
        $offset += $fb.Length
    }
    foreach ($f in $frames) {
        [byte[]]$fb = $f.Bytes
        $bw.Write($fb, 0, $fb.Length)
    }
    $bw.Flush()
    [System.IO.File]::WriteAllBytes($outPath, $ms.ToArray())
    $bw.Dispose(); $ms.Dispose()
}

function Build-AppExeIcon([System.Drawing.Bitmap]$cr1mWord, [System.Drawing.Bitmap]$cGlyph, [string]$outPath) {
    # Bright, high-contrast sculpted chrome grading so every metallic bevel gleams on dark & light Windows shells
    $cr1mBright = Grade-MetallicChrome $cr1mWord $true
    $cBright    = Grade-MetallicChrome $cGlyph   $true

    $sizes = @(256, 128, 64, 48, 40, 32, 24, 20, 16)
    $frames = New-Object System.Collections.Generic.List[object]

    foreach ($sz in $sizes) {
        $ss = if ($sz -ge 256) { 256 } else { $sz * 4 }
        $canvas = [System.Drawing.Bitmap]::new($ss, $ss, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($canvas)
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
        $g.Clear([System.Drawing.Color]::Transparent)

        # Near full-bleed Fluent squircle plate with crisp high-visibility platinum rim
        $inset = if ($sz -ge 48) { [float]($ss * 0.032) } elseif ($sz -ge 24) { [float]($ss * 0.025) } else { [float]($ss * 0.015) }
        $plateS = [float]($ss - 2.0 * $inset)
        $radius = [float]($plateS * 0.23)
        $rimW   = if ($sz -ge 128) { [float]($ss * 0.014) } elseif ($sz -ge 48) { [float]($ss * 0.018) } elseif ($sz -ge 24) { [float]($ss * 0.034) } else { [float]($ss * 0.052) }

        Draw-ObsidianPlate $g $inset $inset $plateS $radius $rimW

        if ($sz -ge 24) {
            # Every Desktop, Start Menu, Alt+Tab, and Taskbar size (24..256px):
            # Clean centered sculpted chrome "CR1M" scaled comfortably inside the obsidian plate
            $plateClip = New-RoundedRectPath $inset $inset $plateS $plateS $radius
            $stGlow = $g.Save()
            $g.SetClip($plateClip)
            $glowPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
            $glowPath.AddEllipse([float]($inset + $plateS * 0.06), [float]($inset + $plateS * 0.22), [float]($plateS * 0.88), [float]($plateS * 0.56))
            $glowBrush = [System.Drawing.Drawing2D.PathGradientBrush]::new($glowPath)
            $glowBrush.CenterColor = [System.Drawing.Color]::FromArgb(36, 220, 234, 255)
            $glowBrush.SurroundColors = [System.Drawing.Color[]]@([System.Drawing.Color]::FromArgb(0, 140, 165, 205))
            $g.FillPath($glowBrush, $glowPath)
            $glowBrush.Dispose(); $glowPath.Dispose()
            $g.Restore($stGlow)
            $plateClip.Dispose()

            if ($sz -ge 48) {
                $inMargin = [float]($rimW * 1.45)
                $inner = New-RoundedRectPath ([float]($inset + $inMargin)) ([float]($inset + $inMargin)) ([float]($plateS - 2.0 * $inMargin)) ([float]($plateS - 2.0 * $inMargin)) ([float]($radius - $inMargin * 0.6))
                $inPen = [System.Drawing.Pen]::new([System.Drawing.Color]::FromArgb(30, 255, 255, 255), [float][Math]::Max(1.0, $ss * 0.004))
                $g.DrawPath($inPen, $inner)
                $inPen.Dispose(); $inner.Dispose()
            }

            $cwFrac  = if ($sz -ge 48) { 0.83 } elseif ($sz -ge 32) { 0.85 } else { 0.86 }
            $cVBoost = if ($sz -ge 48) { 1.15 } elseif ($sz -ge 32) { 1.21 } else { 1.25 }

            $cw = [float]($plateS * $cwFrac)
            $ch = [float](($cw * $cr1mBright.Height / [double]$cr1mBright.Width) * $cVBoost)
            $cx = [float]($inset + ($plateS - $cw) * 0.5)
            $cy = [float]($inset + ($plateS - $ch) * 0.5)

            $shOff = if ($sz -ge 48) { [float]($ss * 0.024) } else { [float]($ss * 0.028) }
            $shAlp = if ($sz -ge 48) { 0.66 } else { 0.74 }
            Draw-ShadowedSprite $g $cr1mBright $cx $cy $cw $ch $shOff $shAlp
        } else {
            # Micro icons (16px, 20px - Explorer Details list & tiny small icon):
            # Sculpted chrome "C" filling 72% of the matching obsidian squircle
            $gw = [float]($plateS * 0.72)
            $gh = [float]($gw * $cBright.Height / [double]$cBright.Width)
            $gx = [float]($inset + ($plateS - $gw) * 0.5)
            $gy = [float]($inset + ($plateS - $gh) * 0.5)
            Draw-ShadowedSprite $g $cBright $gx $gy $gw $gh ([float]($ss * 0.032)) 0.70
        }

        $g.Dispose()

        $finalBmp = if ($ss -eq $sz) { $canvas } else {
            $down = Resize-Bitmap $canvas $sz $sz
            $canvas.Dispose()
            $down
        }

        if ($sz -le 48 -and $sz -ge 20) {
            $sharpAmt = if ($sz -le 20) { 0.18 } elseif ($sz -le 24) { 0.28 } elseif ($sz -le 32) { 0.25 } else { 0.18 }
            $sharpened = Apply-OpticalSharpen $finalBmp $sharpAmt
            $finalBmp.Dispose()
            $finalBmp = $sharpened
        }

        [byte[]]$data = if ($sz -ge 256) {
            Get-PngBytes $finalBmp
        } else {
            Get-IcoDibBytes $finalBmp
        }
        $finalBmp.Dispose()
        if ($data.Length -lt 100) { throw "App ICO frame $sz too small ($($data.Length) bytes)" }
        $frames.Add([PSCustomObject]@{ Size = $sz; Bytes = $data })
    }

    $cr1mBright.Dispose()
    $cBright.Dispose()
    Write-DeterministicIcoFrames $frames $outPath
}

function Resize-Bitmap([System.Drawing.Bitmap]$srcBmp, [int]$tw, [int]$th) {
    $dst = [System.Drawing.Bitmap]::new($tw, $th, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($dst)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.DrawImage($srcBmp, 0, 0, $tw, $th)
    $g.Dispose()
    return $dst
}

function Grade-MetallicChrome([System.Drawing.Bitmap]$srcBmp, [bool]$darkBg) {
    $w = $srcBmp.Width
    $h = $srcBmp.Height
    $out = [System.Drawing.Bitmap]::new($w, $h, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $h; $y++) {
        for ($x = 0; $x -lt $w; $x++) {
            $p = $srcBmp.GetPixel($x, $y)
            if ($p.A -eq 0) { continue }
            $r = $p.R / 255.0; $gr = $p.G / 255.0; $b = $p.B / 255.0
            if ($darkBg) {
                # High-luster liquid chrome for dark taskbar / dark UI
                $r = [Math]::Max(0.0, [Math]::Min(1.0, (($r * 1.10) - 0.5) * 1.12 + 0.5))
                $gr = [Math]::Max(0.0, [Math]::Min(1.0, (($gr * 1.10) - 0.5) * 1.12 + 0.5))
                $b = [Math]::Max(0.0, [Math]::Min(1.0, (($b * 1.12) - 0.5) * 1.12 + 0.5))
            } else {
                # Deep sculpted dark titanium chrome for light taskbar / light UI
                $r = [Math]::Max(0.0, [Math]::Min(1.0, (($r * 0.36) - 0.5) * 1.52 + 0.5))
                $gr = [Math]::Max(0.0, [Math]::Min(1.0, (($gr * 0.37) - 0.5) * 1.52 + 0.5))
                $b = [Math]::Max(0.0, [Math]::Min(1.0, (($b * 0.40) - 0.5) * 1.52 + 0.5))
            }
            $out.SetPixel($x, $y, [System.Drawing.Color]::FromArgb(
                $p.A,
                [int][Math]::Round($r * 255.0),
                [int][Math]::Round($gr * 255.0),
                [int][Math]::Round($b * 255.0)
            ))
        }
    }
    return $out
}

function Get-PngBytes([System.Drawing.Bitmap]$bmp) {
    $ms = [System.IO.MemoryStream]::new()
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    [byte[]]$bytes = $ms.ToArray()
    $ms.Dispose()
    return ,$bytes
}

function Get-IcoDibBytes([System.Drawing.Bitmap]$bmp) {
    $w = $bmp.Width
    $h = $bmp.Height
    $andStride = [int]([Math]::Ceiling($w / 32.0) * 4)
    $xorSize = $w * $h * 4
    $andSize = $andStride * $h
    $ms = [System.IO.MemoryStream]::new(40 + $xorSize + $andSize)
    $bw = [System.IO.BinaryWriter]::new($ms)
    # BITMAPINFOHEADER (40 bytes), biHeight = 2 * h per ICO spec
    $bw.Write([uint32]40)
    $bw.Write([int32]$w)
    $bw.Write([int32]($h * 2))
    $bw.Write([uint16]1)
    $bw.Write([uint16]32)
    $bw.Write([uint32]0)
    $bw.Write([uint32]($xorSize + $andSize))
    $bw.Write([int32]0)
    $bw.Write([int32]0)
    $bw.Write([uint32]0)
    $bw.Write([uint32]0)
    # Bottom-up BGRA XOR bitmap
    for ($y = $h - 1; $y -ge 0; $y--) {
        for ($x = 0; $x -lt $w; $x++) {
            $p = $bmp.GetPixel($x, $y)
            $bw.Write([byte]$p.B)
            $bw.Write([byte]$p.G)
            $bw.Write([byte]$p.R)
            $bw.Write([byte]$p.A)
        }
    }
    # Bottom-up 1bpp AND mask (1 = transparent where alpha == 0)
    for ($y = $h - 1; $y -ge 0; $y--) {
        $row = New-Object byte[] $andStride
        for ($x = 0; $x -lt $w; $x++) {
            if ($bmp.GetPixel($x, $y).A -eq 0) {
                $byteIdx = [int][Math]::Floor($x / 8)
                $bitIdx = 7 - ($x % 8)
                $row[$byteIdx] = $row[$byteIdx] -bor (1 -shl $bitIdx)
            }
        }
        $bw.Write($row, 0, $row.Length)
    }
    $bw.Flush()
    [byte[]]$bytes = $ms.ToArray()
    $bw.Dispose(); $ms.Dispose()
    return ,$bytes
}

function Write-DeterministicIco([System.Drawing.Bitmap]$master256, [int[]]$sizes, [string]$outPath) {
    $frames = New-Object System.Collections.Generic.List[object]
    foreach ($sz in $sizes) {
        $resized = if ($sz -eq $master256.Width -and $sz -eq $master256.Height) {
            $master256.Clone()
        } else {
            Resize-Bitmap $master256 $sz $sz
        }
        # Native 32bpp DIB BMP frames for <=64px (universal Win32/Shell/.NET support), PNG for 256px
        [byte[]]$data = if ($sz -ge 256) {
            Get-PngBytes $resized
        } else {
            Get-IcoDibBytes $resized
        }
        $resized.Dispose()
        if ($data.Length -lt 100) { throw "ICO frame $sz too small ($($data.Length) bytes)" }
        $frames.Add([PSCustomObject]@{ Size = $sz; Bytes = $data })
    }

    $ms = [System.IO.MemoryStream]::new()
    $bw = [System.IO.BinaryWriter]::new($ms)
    $bw.Write([uint16]0)
    $bw.Write([uint16]1)
    $bw.Write([uint16]$frames.Count)

    $offset = 6 + ($frames.Count * 16)
    foreach ($f in $frames) {
        [byte[]]$fb = $f.Bytes
        $dim = if ($f.Size -ge 256) { [byte]0 } else { [byte]$f.Size }
        $bw.Write($dim)
        $bw.Write($dim)
        $bw.Write([byte]0)
        $bw.Write([byte]0)
        $bw.Write([uint16]1)
        $bw.Write([uint16]32)
        $bw.Write([uint32]$fb.Length)
        $bw.Write([uint32]$offset)
        $offset += $fb.Length
    }
    foreach ($f in $frames) {
        [byte[]]$fb = $f.Bytes
        $bw.Write($fb, 0, $fb.Length)
    }
    $bw.Flush()
    [System.IO.File]::WriteAllBytes($outPath, $ms.ToArray())
    $bw.Dispose(); $ms.Dispose()
}

function Build-GradedWordmark([System.Drawing.Bitmap]$tightFull, [bool]$darkTheme, [string]$outPath) {
    # Crisp 2x high-DPI wordmark (720x304) so 150%-200% monitors never blur the hero logo
    $outW = 720; $outH = 304
    $logoW = 640; $logoH = 234
    $offX = 40; $offY = 24
    $scaled = Resize-Bitmap $tightFull $logoW $logoH

    $graded = [System.Drawing.Bitmap]::new($logoW, $logoH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $logoH; $y++) {
        for ($x = 0; $x -lt $logoW; $x++) {
            $p = $scaled.GetPixel($x, $y)
            if ($p.A -eq 0) { continue }
            $r = $p.R / 255.0; $gr = $p.G / 255.0; $b = $p.B / 255.0
            if ($darkTheme) {
                $r = [Math]::Min(1.0, $r * 1.07)
                $gr = [Math]::Min(1.0, $gr * 1.07)
                $b = [Math]::Min(1.0, $b * 1.07)
            } else {
                $r = [Math]::Max(0.0, [Math]::Min(1.0, (($r * 0.40) - 0.5) * 1.46 + 0.5))
                $gr = [Math]::Max(0.0, [Math]::Min(1.0, (($gr * 0.40) - 0.5) * 1.46 + 0.5))
                $b = [Math]::Max(0.0, [Math]::Min(1.0, (($b * 0.42) - 0.5) * 1.46 + 0.5))
            }
            $graded.SetPixel($x, $y, [System.Drawing.Color]::FromArgb(
                $p.A,
                [int][Math]::Round($r * 255.0),
                [int][Math]::Round($gr * 255.0),
                [int][Math]::Round($b * 255.0)
            ))
        }
    }
    $scaled.Dispose()

    $canvas = [System.Drawing.Bitmap]::new($outW, $outH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $gc = [System.Drawing.Graphics]::FromImage($canvas)
    $gc.Clear([System.Drawing.Color]::Transparent)
    $gc.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $gc.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality

    $shadowMask = [System.Drawing.Bitmap]::new($logoW, $logoH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $shR = if ($darkTheme) { 0 } else { 11 }
    $shG = if ($darkTheme) { 0 } else { 14 }
    $shB = if ($darkTheme) { 0 } else { 20 }
    $shScale = if ($darkTheme) { 0.14 } else { 0.045 }
    for ($y = 0; $y -lt $logoH; $y++) {
        for ($x = 0; $x -lt $logoW; $x++) {
            $a = $graded.GetPixel($x, $y).A
            if ($a -gt 0) {
                $sa = [int][Math]::Min(255, [Math]::Round($a * $shScale))
                $shadowMask.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($sa, $shR, $shG, $shB))
            }
        }
    }
    $taps = @(
        @(-6, 10), @(0, 10), @(6, 10),
        @(-10, 16), @(0, 16), @(10, 16),
        @(-4, 22), @(4, 22)
    )
    foreach ($t in $taps) {
        $gc.DrawImage($shadowMask, [int]($offX + $t[0]), [int]($offY + $t[1]), $logoW, $logoH)
    }
    $gc.DrawImage($graded, $offX, $offY, $logoW, $logoH)
    $gc.Dispose()
    $shadowMask.Dispose()
    $graded.Dispose()

    [System.IO.File]::WriteAllBytes($outPath, (Get-PngBytes $canvas))
    $canvas.Dispose()
}

# Build pure sculpted single-letter "C" tray icon (transparent background, crisp edge silhouette,
# dark/light taskbar adaptive, optional emerald live status dot).
function Build-AdaptiveTrayC([System.Drawing.Bitmap]$cGlyph, [bool]$forDarkTaskbar, [bool]$activeDot, [string]$icoName, [string]$toastPngName) {
    $gradedC = Grade-MetallicChrome $cGlyph $forDarkTaskbar

    $t256 = [System.Drawing.Bitmap]::new(256, 256, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $gt = [System.Drawing.Graphics]::FromImage($t256)
    $gt.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $gt.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $gt.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $gt.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $gt.Clear([System.Drawing.Color]::Transparent)

    # Fit pure sculpted "C" generously inside 256x256 (236px wide -> ~211px tall, bold and unmistakable at 16-32px!)
    $gw = 232
    $gh = [int][Math]::Round($gradedC.Height * ($gw / [double]$gradedC.Width))
    $ox = [int]((256 - $gw) / 2)
    $oy = [int]((256 - $gh) / 2)

    # Subtle contrast halo/outline behind the letter so small 16px/20px taskbar icons stay razor-crisp on any wallpaper/acrylic tint
    $outline = [System.Drawing.Bitmap]::new($gradedC.Width, $gradedC.Height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $oR = if ($forDarkTaskbar) { 4 } else { 255 }
    $oG = if ($forDarkTaskbar) { 6 } else { 255 }
    $oB = if ($forDarkTaskbar) { 10 } else { 255 }
    $oScale = if ($forDarkTaskbar) { 0.55 } else { 0.40 }
    for ($y = 0; $y -lt $gradedC.Height; $y++) {
        for ($x = 0; $x -lt $gradedC.Width; $x++) {
            $a = $gradedC.GetPixel($x, $y).A
            if ($a -gt 0) {
                $oa = [int][Math]::Min(255, [Math]::Round($a * $oScale))
                $outline.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($oa, $oR, $oG, $oB))
            }
        }
    }
    foreach ($off in @(@(-4, 0), @(4, 0), @(0, -4), @(0, 4), @(0, 7))) {
        $gt.DrawImage($outline, [int]($ox + $off[0]), [int]($oy + $off[1]), $gw, $gh)
    }
    $outline.Dispose()

    $gt.DrawImage($gradedC, $ox, $oy, $gw, $gh)
    $gradedC.Dispose()

    if ($activeDot) {
        $ringCol = if ($forDarkTaskbar) {
            [System.Drawing.Color]::FromArgb(255, 8, 11, 17)
        } else {
            [System.Drawing.Color]::FromArgb(255, 245, 248, 252)
        }
        $dotCol = if ($forDarkTaskbar) {
            [System.Drawing.Color]::FromArgb(255, 52, 211, 153)
        } else {
            [System.Drawing.Color]::FromArgb(255, 16, 185, 129)
        }
        $ringB = [System.Drawing.SolidBrush]::new($ringCol)
        $gt.FillEllipse($ringB, 156, 156, 94, 94)
        $ringB.Dispose()
        $dotB = [System.Drawing.SolidBrush]::new($dotCol)
        $gt.FillEllipse($dotB, 170, 170, 66, 66)
        $dotB.Dispose()
    }
    $gt.Dispose()

    Write-DeterministicIco $t256 @(256, 64, 48, 32, 24, 20, 16) (Join-Path $resDir $icoName)

    if ($toastPngName) {
        # High-DPI 96x96 crisp PNG sprite for 36-40 DIP corner toast (2.5x retina crispness)
        $toast96 = Resize-Bitmap $t256 96 96
        [System.IO.File]::WriteAllBytes((Join-Path $resDir $toastPngName), (Get-PngBytes $toast96))
        $toast96.Dispose()
    }
    $t256.Dispose()
}

$src = [System.Drawing.Bitmap]::FromFile($masterLogo)

# 1. Exact tight full CR1M PRO lockup (326..1677 x 777..1262 => 1352x486)
$tightFull = [System.Drawing.Bitmap]::new(1352, 486, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$gf = [System.Drawing.Graphics]::FromImage($tightFull)
$gf.Clear([System.Drawing.Color]::Transparent)
$gf.DrawImage($src, (New-Object System.Drawing.Rectangle(0, 0, 1352, 486)), 326, 777, 1352, 486, [System.Drawing.GraphicsUnit]::Pixel)
$gf.Dispose()

# 2. Exact CR1M top wordmark (1352x321) and sculpted chrome letter "C" glyph (356x318)
$cr1mWord = [System.Drawing.Bitmap]::new(1352, 321, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$gcr = [System.Drawing.Graphics]::FromImage($cr1mWord)
$gcr.Clear([System.Drawing.Color]::Transparent)
$gcr.DrawImage($src, (New-Object System.Drawing.Rectangle(0, 0, 1352, 321)), 326, 777, 1352, 321, [System.Drawing.GraphicsUnit]::Pixel)
$gcr.Dispose()

$cW = 356; $cH = 318
$cGlyph = [System.Drawing.Bitmap]::new($cW, $cH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$gcGlyph = [System.Drawing.Graphics]::FromImage($cGlyph)
$gcGlyph.Clear([System.Drawing.Color]::Transparent)
$gcGlyph.DrawImage($src, (New-Object System.Drawing.Rectangle(0, 0, $cW, $cH)), 326, 779, $cW, $cH, [System.Drawing.GraphicsUnit]::Pixel)
$gcGlyph.Dispose()
$src.Dispose()

# 3. High-Res Optically Crafted Desktop, Start Menu & Taskbar App Icon (9 native sizes: 256..16)
Build-AppExeIcon $cr1mWord $cGlyph (Join-Path $resDir "cr1m_icon.ico")
$cr1mWord.Dispose()

# 4. System-Adaptive Single-Letter "C" Tray Icons (Dark & Light x Idle & Active) + Toast PNGs
Build-AdaptiveTrayC $cGlyph $true  $false "tray_c_dark_idle.ico"   "toast_c_dark_96.png"
Build-AdaptiveTrayC $cGlyph $true  $true  "tray_c_dark_active.ico" ""
Build-AdaptiveTrayC $cGlyph $false $false "tray_c_light_idle.ico"  "toast_c_light_96.png"
Build-AdaptiveTrayC $cGlyph $false $true  "tray_c_light_active.ico" ""

# 5. High-DPI Dark & Light Graded Wordmark Sprites (720x304 with baked shadow)
Build-GradedWordmark $tightFull $true  (Join-Path $resDir "logo_wordmark_dark.png")
Build-GradedWordmark $tightFull $false (Join-Path $resDir "logo_wordmark_light.png")

$tightFull.Dispose()
$cGlyph.Dispose()

# Clean up superseded C1 / low-res assets
foreach ($old in @("tray_c1_idle.ico", "tray_c1_active.ico", "badge_c1_32.png", "badge_c1_active_32.png", "app_icon_48.png")) {
    $op = Join-Path $resDir $old
    if (Test-Path -LiteralPath $op) { Remove-Item -LiteralPath $op -Force }
}

Write-Host "=== GENERATED UI ASSETS ===" -ForegroundColor Green
@(
    "cr1m_icon.ico",
    "tray_c_dark_idle.ico", "tray_c_dark_active.ico",
    "tray_c_light_idle.ico", "tray_c_light_active.ico",
    "logo_wordmark_dark.png", "logo_wordmark_light.png",
    "toast_c_dark_96.png", "toast_c_light_96.png"
) | ForEach-Object {
    $p = Join-Path $resDir $_
    $h = (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host ("  {0,-26} {1,7} bytes  {2}" -f $_, (Get-Item $p).Length, $h)
}
