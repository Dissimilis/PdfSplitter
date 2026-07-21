# Packages the Release GUI build into a single self-extracting PdfSplitter.exe.
# WinUI 3 self-contained deployment is inherently multi-file, so "single exe"
# means a 7-Zip SFX: extracts silently to %TEMP%, runs the app, cleans up on exit.
#
# Prerequisites: 7z on PATH; a Release build:
#   MSBuild gui\PdfSplitterApp.vcxproj /restore /p:Configuration=Release /p:Platform=x64
# Output: dist\PdfSplitter.exe
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$src = Join-Path $root 'gui\x64\Release\PdfSplitterApp'
if (-not (Test-Path (Join-Path $src 'PdfSplitterApp.exe'))) { throw "Release build not found at $src" }

# 7zSD.sfx (extract-and-run stub) ships in the LZMA SDK, not the main 7-Zip install.
$sfx = Join-Path $env:TEMP '7zSD.sfx'
if (-not (Test-Path $sfx)) {
    curl.exe -sL -o "$env:TEMP\lzma.7z" https://www.7-zip.org/a/lzma1900.7z
    7z e -y -o"$env:TEMP" "$env:TEMP\lzma.7z" 'bin\7zSD.sfx' | Out-Null
}

# Stage a copy trimmed to the languages we care about.
$stage = Join-Path $env:TEMP 'pdfsplitter-stage'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$src\*" $stage -Recurse
$keep = 'en-us', 'en-GB', 'lt-LT', 'Microsoft.UI.Xaml'
Get-ChildItem $stage -Directory | Where-Object { $_.Name -notin $keep } | Remove-Item -Recurse -Force

$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $dist | Out-Null
$archive = Join-Path $env:TEMP 'pdfsplitter-app.7z'
if (Test-Path $archive) { Remove-Item -Force $archive }
7z a -mx7 $archive "$stage\*" | Out-Null

$config = Join-Path $env:TEMP 'pdfsplitter-sfx-config.txt'
$cfg = ";!@Install@!UTF-8!`nTitle=`"PDF Splitter`"`nGUIMode=`"2`"`nRunProgram=`"PdfSplitterApp.exe`"`n;!@InstallEnd@!`n"
[System.IO.File]::WriteAllText($config, $cfg, (New-Object System.Text.UTF8Encoding($false)))

$out = Join-Path $dist 'PdfSplitter.exe'
cmd /c "copy /b `"$sfx`" + `"$config`" + `"$archive`" `"$out`"" | Out-Null
'{0}: {1:N1} MB' -f $out, ((Get-Item $out).Length / 1MB)

# Deliver to a USB stick when one is plugged in.
$usb = Get-Volume | Where-Object { $_.DriveType -eq 'Removable' -and $_.DriveLetter } | Select-Object -First 1
if ($usb) {
    $dest = "$($usb.DriveLetter):\PdfSplitter.exe"
    Copy-Item $out $dest -Force
    "copied to $dest ($($usb.FileSystemLabel))"
} else {
    'no removable drive found - exe left in dist\ only'
}
