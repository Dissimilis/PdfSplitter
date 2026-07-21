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
# The archive hash is pinned; the stub is re-extracted and re-patched on EVERY run so
# a stale or planted file in %TEMP% can never end up inside the shipped exe.
$lzma = Join-Path $env:TEMP 'lzma1900.7z'
if (-not (Test-Path $lzma)) {
    curl.exe -sL -o $lzma https://www.7-zip.org/a/lzma1900.7z
}
$lzmaHash = (Get-FileHash $lzma -Algorithm SHA256).Hash
if ($lzmaHash -ne '00F569E624B3D9ED89CF8D40136662C4C5207EACEB92A70B1044C77F84234BAD') {
    Remove-Item $lzma -Force
    throw "SHA256 mismatch for $lzma (got $lzmaHash) - re-run to re-download"
}
$sfx = Join-Path $env:TEMP '7zSD.sfx'
Remove-Item $sfx -Force -ErrorAction SilentlyContinue
7z e -y -o"$env:TEMP" $lzma 'bin\7zSD.sfx' | Out-Null

# CRITICAL: the raw stub has no manifest, so Windows installer-detection heuristics
# auto-elevate it via UAC — and the app inherits elevation, breaking file pickers.
# Embed an asInvoker manifest so the packaged app runs with normal user rights.
$sfxPatched = Join-Path $env:TEMP '7zSD-asinvoker.sfx'
Remove-Item $sfxPatched -Force -ErrorAction SilentlyContinue
$mt = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter mt.exe |
    Where-Object FullName -match 'x64' | Select-Object -First 1 -ExpandProperty FullName
if (-not $mt) { throw 'mt.exe not found (Windows SDK required)' }
$manifest = Join-Path $env:TEMP 'asinvoker.manifest'
@'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">
    <security>
      <requestedPrivileges>
        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>
      </requestedPrivileges>
    </security>
  </trustInfo>
</assembly>
'@ | Set-Content $manifest -Encoding utf8
Copy-Item $sfx $sfxPatched -Force
& $mt -nologo -manifest $manifest -outputresource:"$sfxPatched;#1"
if ($LASTEXITCODE -ne 0) { throw 'mt.exe failed to embed manifest' }
$sfx = $sfxPatched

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
