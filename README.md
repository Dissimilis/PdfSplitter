# PDF Splitter

A small Windows app for cutting pages out of PDF files. Open a PDF, type which
pages you want, get new PDF files. That's it.

![screenshot](docs/screenshot.png)

## How it works

1. Open a PDF (button, drag & drop, or pass a path on the command line)
2. Type page ranges like `1-3, 7, 10-12` — matching thumbnails highlight as you type
3. Pick whether each comma-separated group becomes its own file or everything
   goes into one combined file
4. Extract. Files land in an `OutputPdfs` folder next to the source PDF

Output files are named after the source: `report_p1-3.pdf`, `report_p7.pdf`,
or `report_extracted.pdf` for combined mode. Existing files are never
overwritten; a `_2`, `_3`, ... suffix is added instead. The source PDF is
never touched.

There is also a command line tool:

```
pdfsplit report.pdf                          print page count
pdfsplit report.pdf --pages "1-3, 7"         one file per group
pdfsplit report.pdf --pages "1-3, 7" --merge single combined file
pdfsplit report.pdf --pages "5" --out C:\tmp custom output folder
```

## Download

Grab `PdfSplitter.exe` from the releases page. It is a single self-contained
exe (about 22 MB) for 64-bit Windows 10/11 — no installation, no runtimes to
install. It unpacks itself to a temp folder on launch, so the first start
takes a second or two.

Note: the exe is not code-signed, so SmartScreen may warn on first run.

## Building from source

Requirements:

- Visual Studio 2022 Build Tools (or the IDE) with the C++ workload,
  a Windows 11 SDK, and the "Universal Windows Platform build tools"
  component group (the C++ WinUI 3 project type needs its MSBuild targets)
- CMake 3.21+
- 7-Zip on PATH (only for the single-exe packaging step)

```powershell
.\tools\get-deps.ps1        # fetches PDFium, Catch2 and test sample PDFs

# core library, CLI and tests
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
build\bin\Debug\tests.exe

# GUI
msbuild gui\PdfSplitterApp.vcxproj /restore /p:Configuration=Release /p:Platform=x64

# optional: package everything into a single self-extracting exe (dist\PdfSplitter.exe)
.\tools\make-single-exe.ps1
```

## Project layout

```
core/    page range parser + split logic on top of PDFium, no UI dependencies
cli/     pdfsplit.exe
gui/     WinUI 3 app (C++/WinRT), thin layer over core
tests/   Catch2 unit tests; test PDFs are generated on the fly
tools/   dependency fetching and packaging scripts
```

PDFium does all the PDF work: `FPDF_ImportPages` for extraction and
`FPDF_RenderPageBitmap` for the thumbnails. Prebuilt binaries come from
[pdfium-binaries](https://github.com/bblanchon/pdfium-binaries), pinned to a
specific release in `tools/get-deps.ps1`.

## License

MIT, see [LICENSE](LICENSE). Copyright (c) 2026 Dissimilis.

PDFium is BSD-licensed by the PDFium authors. The sample PDFs fetched by
`get-deps.ps1` are third-party documents used for testing only and are not
part of this repository.
