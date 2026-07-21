# PdfSplitter

Simple Windows tool to "cut out" pages from a PDF into new PDF files. Two frontends over one core:
a WinUI 3 desktop app and a `pdfsplit` CLI. Native C++ only — **no .NET**.

## What it does

User opens a PDF, types page ranges like `1-3, 7, 10-12`, chooses "separate file per group" or
"one combined file", and the app writes new PDFs into an auto-created `OutputPdfs/` folder next to
the source file. The GUI shows a thumbnail grid where pages matching the typed ranges highlight live.
The source PDF is never modified.

## Key decisions (agreed with the user — do not change without asking)

- Page selection is **typed ranges** (`1-3, 7, 10-12`), not click-selection; thumbnails are read-only visual verification.
- Toggle per extraction: one file per comma-separated group vs. one merged file.
- Output always goes to `OutputPdfs/` next to the source PDF (CLI may override with `--out`).
- Naming: `{stem}_p2-3.pdf`, `{stem}_p7.pdf` (separate mode), `{stem}_extracted.pdf` (merged mode);
  name collisions get `_2`, `_3`, … appended.
- Stack: C++20, C++/WinRT + WinUI 3 (Windows App SDK, unpackaged, self-contained), **PDFium** as the
  only PDF dependency (splitting via `FPDF_ImportPages`, thumbnails via `FPDF_RenderPageBitmap`).
- Unpackaged exe — no MSIX, no installer, no Store.

## Layout

- `core/` — static-lib logic, no UI dependencies: `PageRangeParser` (parse/validate range text),
  `PdfSplitService` (PDFium wrapper that writes the output files). **All logic lives here.**
- `cli/` — `pdfsplit.exe` console frontend; also the main harness for testing during development.
- `gui/` — WinUI 3 app (`PdfSplitterApp`), thin code-behind over `core`. Built with its own vcxproj
  (WinUI can't reasonably be built from CMake); it compiles `core/src/*.cpp` directly.
- `tests/` — Catch2 (amalgamated) unit tests for core; tests generate their own tiny PDFs via PDFium.
- `samples/` — real downloaded PDFs for manual/e2e testing (tracemonkey.pdf ≈14 pages, dummy.pdf 1 page,
  somatosensory.pdf, drylab.pdf). Committed; do not modify them.
- `third_party/pdfium/` — prebuilt PDFium (gitignored; fetched by `tools/get-deps.ps1`).
- `plan.md` — the implementation plan. Follow it task by task.

## Build & test

```powershell
# once, or after clean clone: fetch PDFium + Catch2
.\tools\get-deps.ps1

# core + cli + tests (CMake, x64)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
build\bin\Debug\tests.exe                 # run unit tests
build\bin\Debug\pdfsplit.exe samples\tracemonkey.pdf --pages "1-3, 7"

# GUI (msbuild, from a VS dev shell)
msbuild gui\PdfSplitterApp.vcxproj /restore /p:Configuration=Debug /p:Platform=x64
```

## Conventions

- TDD for everything in `core/`; the GUI stays thin enough to be verified manually.
- Errors are returned as strings in result structs (`ParseResult.error`, `SplitResult.error`), never
  thrown across the core boundary; frontends show them inline (GUI) or on stderr (CLI).
- Page numbers are 1-based everywhere in core and UI; only raw PDFium calls use 0-based indices.
