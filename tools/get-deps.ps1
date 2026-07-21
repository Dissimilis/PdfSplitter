$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

function Assert-Hash([string]$path, [string]$expected) {
    $actual = (Get-FileHash $path -Algorithm SHA256).Hash
    if ($actual -ne $expected) {
        Remove-Item $path -Force
        throw "SHA256 mismatch for $path`n  expected $expected`n  got      $actual"
    }
}

# --- PDFium (prebuilt, https://github.com/bblanchon/pdfium-binaries, BSD) ---
$pdfiumDir = Join-Path $root 'third_party\pdfium'
if (-not (Test-Path (Join-Path $pdfiumDir 'bin\pdfium.dll'))) {
    New-Item -ItemType Directory -Force $pdfiumDir | Out-Null
    $tgz = Join-Path $env:TEMP 'pdfium-win-x64.tgz'
    # Pinned for reproducibility (chromium/7961 = PDFium 152.0.7961.0). Bump deliberately
    # and update the hash below.
    $pdfiumUrl = 'https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F7961/pdfium-win-x64.tgz'
    curl.exe -sL -o $tgz $pdfiumUrl
    Assert-Hash $tgz '88276459349B291C41F10422DAD0210F007C04D919C8FA56472B6B7C6406ADF4'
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
$catchHashes = @{
    'catch_amalgamated.hpp' = '91D47E2DDFB2949DF22FF582D6C292554184DA743E11D3811DCDD06B5B0A159B'
    'catch_amalgamated.cpp' = '450FC5F213A87668F0F48C91A2AFA4F4226186FEF453D36E6FA3BC184CCDB9BA'
}
foreach ($f in $catchHashes.Keys) {
    $dest = Join-Path $catchDir $f
    if (-not (Test-Path $dest)) {
        curl.exe -sL -o $dest "$base/$f"
        Assert-Hash $dest $catchHashes[$f]
        Write-Host "Fetched $f"
    }
}
