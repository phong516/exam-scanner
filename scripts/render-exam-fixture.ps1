# Renders the print-styled sample exam (samples/*.md, raw HTML + inline CSS)
# to a page PNG fixture using headless Microsoft Edge (no extra dependencies;
# Edge ships with Windows). Used for the M8 E1/E2 measurement gate
# (docs/EXAM-PAPER-SCANNING.md section 4): text-line detection + line OCR
# quality on real exam content.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\render-exam-fixture.ps1
# Optional overrides:
#   -Source <md file> -Output <png> -ViewportHeight <px> -ScaleFactor <n>

param(
    [string]$Source = (Join-Path $PSScriptRoot "..\samples\de-thi-hoa-10-hk1-2022-2023.md"),
    [string]$Output = (Join-Path $PSScriptRoot "..\tests\fixtures\exam\sample-exam-page.png"),
    [string]$Edge = "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    [int]$ViewportWidth = 964,     # CSS px; .exam-paper is max-width 900 + 20px margins
    [int]$ViewportHeight = 2600,   # CSS px; must exceed the content height
    [double]$ScaleFactor = 2.0,    # render at 2x for sharper text fed to OCR
    [int]$Margin = 24              # device px of white margin kept around content
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $Edge)) { $Edge = "C:\Program Files\Microsoft\Edge\Application\msedge.exe" }
if (-not (Test-Path $Edge)) { throw "Microsoft Edge not found (required for headless rendering)." }
if (-not (Test-Path $Source)) { throw "Source not found: $Source" }

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$workDir = Join-Path $repoRoot "out\render-exam-fixture"
New-Item -ItemType Directory -Force -Path $workDir | Out-Null

# 1. Wrap the raw HTML with a charset declaration so Vietnamese diacritics
#    render correctly regardless of file-system encoding detection.
$htmlPath = Join-Path $workDir "exam.html"
$content = [System.IO.File]::ReadAllText($Source, [System.Text.Encoding]::UTF8)
[System.IO.File]::WriteAllText(
    $htmlPath,
    "<!DOCTYPE html><html><head><meta charset=`"utf-8`"></head><body>" + $content + "</body></html>",
    (New-Object System.Text.UTF8Encoding($false)))

# 2. Headless screenshot at the requested window size and device scale.
$rawPng = Join-Path $workDir "raw.png"
if (Test-Path $rawPng) { Remove-Item $rawPng }
$edgeArgs = @(
    "--headless", "--disable-gpu",
    "--hide-scrollbars",
    # Grayscale anti-aliasing: subpixel (ClearType) AA gives every text edge
    # R!=G!=B fringes that would defeat colored-ink separation. A photographed
    # printed page has no subpixel fringes, so the fixture must not either.
    "--disable-lcd-text",
    "--force-device-scale-factor=$ScaleFactor",
    "--window-size=$ViewportWidth,$ViewportHeight",
    "--default-background-color=FFFFFFFF",
    "--screenshot=`"$rawPng`"",
    "`"file:///$($htmlPath -replace '\\','/')`""
)
& $Edge @edgeArgs | Out-Null
if (-not (Test-Path $rawPng)) { throw "Edge did not produce $rawPng" }

# 3. Crop to the content bounding box (the render is white; the exam paper is
#    dark text on white, so any pixel below the near-white threshold is
#    content). Fast LockBits scan via an inline C# helper.
Add-Type -AssemblyName System.Drawing
if (-not ([System.Management.Automation.PSTypeName]'ContentCrop').Type) {
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class ContentCrop
{
    public static Rectangle Bounds(string path, byte threshold)
    {
        using (Bitmap bmp = new Bitmap(path))
        {
            int w = bmp.Width, h = bmp.Height;
            BitmapData data = bmp.LockBits(
                new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
            int stride = data.Stride;
            byte[] pixels = new byte[stride * h];
            Marshal.Copy(data.Scan0, pixels, 0, pixels.Length);
            bmp.UnlockBits(data);

            int minX = w, minY = h, maxX = -1, maxY = -1;
            for (int y = 0; y < h; y++)
            {
                for (int x = 0; x < w; x++)
                {
                    int i = y * stride + x * 3;
                    byte b = pixels[i + 0], g = pixels[i + 1], r = pixels[i + 2];
                    if (r < threshold || g < threshold || b < threshold)
                    {
                        if (x < minX) minX = x;
                        if (x > maxX) maxX = x;
                        if (y < minY) minY = y;
                        if (y > maxY) maxY = y;
                    }
                }
            }
            if (maxX < 0) return Rectangle.Empty;
            return Rectangle.FromLTRB(minX, minY, maxX + 1, maxY + 1);
        }
    }

    public static Size SizeOf(string path)
    {
        using (Bitmap bmp = new Bitmap(path)) return bmp.Size;
    }

    public static void SaveCropped(string source, string target, Rectangle bounds)
    {
        using (Bitmap bmp = new Bitmap(source))
        using (Bitmap crop = bmp.Clone(bounds, bmp.PixelFormat))
        {
            crop.Save(target, ImageFormat.Png);
        }
    }
}
"@
}

$bounds = [ContentCrop]::Bounds($rawPng, 245)
if ($bounds.Width -le 0 -or $bounds.Height -le 0) { throw "Render appears blank; nothing to crop." }

# Truncation guard: if ink reaches the bottom of the viewport the content
# continues past it and the fixture would be silently incomplete. Re-run
# with a larger -ViewportHeight.
$rawSize = [ContentCrop]::SizeOf($rawPng)
if (($bounds.Bottom + $Margin) -ge $rawSize.Height) {
    throw ("Content touches the bottom of the {0}px viewport (content bottom {1}); " -f $rawSize.Height, $bounds.Bottom) +
        "the render may be truncated. Re-run with a larger -ViewportHeight."
}

$bounds = [System.Drawing.Rectangle]::Inflate($bounds, $Margin, $Margin)
if ($bounds.X -lt 0) { $bounds.X = 0 }
if ($bounds.Y -lt 0) { $bounds.Y = 0 }
if ($bounds.Right -gt $rawSize.Width) { $bounds.Width = $rawSize.Width - $bounds.X }
if ($bounds.Bottom -gt $rawSize.Height) { $bounds.Height = $rawSize.Height - $bounds.Y }

$outDir = Split-Path -Parent $Output
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
[ContentCrop]::SaveCropped($rawPng, $Output, $bounds)

$finalSize = [ContentCrop]::SizeOf($Output)
Write-Output ("Fixture written: {0} ({1}x{2})" -f $Output, $finalSize.Width, $finalSize.Height)
