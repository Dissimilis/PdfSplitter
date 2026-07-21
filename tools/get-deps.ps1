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

# --- Sample PDFs for manual / e2e testing (not redistributed with the repo) ---
$samplesDir = Join-Path $root 'samples'
New-Item -ItemType Directory -Force $samplesDir | Out-Null
$samples = @{
    'tracemonkey.pdf'   = 'https://raw.githubusercontent.com/mozilla/pdf.js/master/web/compressed.tracemonkey-pldi-09.pdf'
    'dummy.pdf'         = 'https://www.w3.org/WAI/ER/tests/xhtml/testfiles/resources/pdf/dummy.pdf'
    'somatosensory.pdf' = 'https://css4.pub/2015/textbook/somatosensory.pdf'
    'drylab.pdf'        = 'https://css4.pub/2017/newsletter/drylab.pdf'
}
foreach ($name in $samples.Keys) {
    $dest = Join-Path $samplesDir $name
    if (-not (Test-Path $dest)) { curl.exe -sL -o $dest $samples[$name]; Write-Host "Fetched sample $name" }
}

# --- Catch2 v3 amalgamated (tests only) ---
$catchDir = Join-Path $root 'tests\catch2'
New-Item -ItemType Directory -Force $catchDir | Out-Null
$base = 'https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/extras'
foreach ($f in 'catch_amalgamated.hpp', 'catch_amalgamated.cpp') {
    $dest = Join-Path $catchDir $f
    if (-not (Test-Path $dest)) { curl.exe -sL -o $dest "$base/$f"; Write-Host "Fetched $f" }
}
