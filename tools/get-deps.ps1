$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

# --- PDFium (prebuilt, https://github.com/bblanchon/pdfium-binaries, BSD) ---
$pdfiumDir = Join-Path $root 'third_party\pdfium'
if (-not (Test-Path (Join-Path $pdfiumDir 'bin\pdfium.dll'))) {
    New-Item -ItemType Directory -Force $pdfiumDir | Out-Null
    $tgz = Join-Path $env:TEMP 'pdfium-win-x64.tgz'
    # Pinned for reproducibility (chromium/7961 = PDFium 152.0.7961.0). Bump deliberately.
    $pdfiumUrl = 'https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F7961/pdfium-win-x64.tgz'
    curl.exe -sL -o $tgz $pdfiumUrl
    tar -xzf $tgz -C $pdfiumDir
    Remove-Item $tgz
    Write-Host "PDFium fetched -> $pdfiumDir"
} else { Write-Host 'PDFium already present.' }

# --- Catch2 v3 amalgamated (tests only) ---
$catchDir = Join-Path $root 'tests\catch2'
New-Item -ItemType Directory -Force $catchDir | Out-Null
$base = 'https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/extras'
foreach ($f in 'catch_amalgamated.hpp', 'catch_amalgamated.cpp') {
    $dest = Join-Path $catchDir $f
    if (-not (Test-Path $dest)) { curl.exe -sL -o $dest "$base/$f"; Write-Host "Fetched $f" }
}
