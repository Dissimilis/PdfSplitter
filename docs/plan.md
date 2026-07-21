# PdfSplitter Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A native Windows PDF page-extraction tool: shared C++ core + `pdfsplit.exe` CLI + WinUI 3 GUI, extracting typed page ranges into new PDFs in an `OutputPdfs/` folder next to the source.

**Architecture:** `core/` static-lib logic (`PageRangeParser`, `PdfSplitService` on PDFium) with zero UI dependencies; `cli/` and `gui/` are thin frontends. Core + CLI + tests build with CMake; the WinUI 3 GUI builds with its own vcxproj (msbuild) and compiles the core sources directly.

**Tech Stack:** C++20, PDFium (prebuilt, bblanchon/pdfium-binaries), Catch2 v3 (amalgamated), C++/WinRT + WinUI 3 (Windows App SDK 1.6, unpackaged self-contained), CMake + MSBuild.

## Global Constraints

- Windows x64 only; Visual Studio 2022 toolset (v143), C++20 (`stdcpp20`), CMake ≥ 3.21.
- PDFium is the ONLY PDF dependency; fetched by `tools/get-deps.ps1` into `third_party/pdfium/` (gitignored).
- GUI: `WindowsPackageType=None`, `WindowsAppSDKSelfContained=true`, no MSIX/packaging ever.
- Output naming (verbatim): separate mode `{stem}_p7.pdf` / `{stem}_p2-3.pdf` per group; merged mode `{stem}_extracted.pdf`; on name collision append `_2`, `_3`, …
- Default output dir: `OutputPdfs` inside the source PDF's folder. CLI `--out <dir>` overrides; GUI has no override.
- The source PDF is never modified.
- Page numbers are 1-based in core/UI/CLI; only raw PDFium calls are 0-based.
- Core returns errors as strings in result structs; no exceptions across the core boundary.
- Commit at the end of every task. Do not commit `third_party/`, `build/`, or `OutputPdfs/` (gitignored).
- Prerequisites (already true on this machine, verify if build fails): VS 2022 with "Desktop development with C++", Windows 10 SDK 10.0.22621+, CMake and msbuild on PATH (use a VS developer shell), internet access for `get-deps.ps1` and NuGet restore.

## File Structure (final)

```
tools/get-deps.ps1                     # fetches PDFium + Catch2
CMakeLists.txt                         # core lib, pdfsplit.exe, tests.exe
core/include/pdfsplit/PageRangeParser.h
core/include/pdfsplit/PdfSplitService.h
core/src/PageRangeParser.cpp
core/src/PdfSplitService.cpp
cli/main.cpp
tests/catch2/catch_amalgamated.{hpp,cpp}   # downloaded, committed
tests/test_sanity.cpp
tests/test_PageRangeParser.cpp
tests/TestPdf.{h,cpp}                  # tiny-PDF generator + inspection helpers
tests/test_PdfSplitService.cpp
gui/PdfSplitterApp.vcxproj
gui/pch.{h,cpp}  gui/app.manifest
gui/App.{xaml,xaml.h,xaml.cpp}
gui/MainWindow.{idl,xaml,xaml.h,xaml.cpp}
samples/*.pdf                          # already committed
```

---

### Task 1: Dependencies and build skeleton

**Files:**
- Create: `tools/get-deps.ps1`
- Create: `CMakeLists.txt`
- Create: `tests/test_sanity.cpp`

**Interfaces:**
- Produces: `third_party/pdfium/{include,lib/pdfium.dll.lib,bin/pdfium.dll}`, `tests/catch2/catch_amalgamated.{hpp,cpp}`, a `tests` CMake target later tasks add sources to.

- [ ] **Step 1: Write `tools/get-deps.ps1`**

```powershell
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

# --- PDFium (prebuilt, https://github.com/bblanchon/pdfium-binaries, BSD) ---
$pdfiumDir = Join-Path $root 'third_party\pdfium'
if (-not (Test-Path (Join-Path $pdfiumDir 'bin\pdfium.dll'))) {
    New-Item -ItemType Directory -Force $pdfiumDir | Out-Null
    $tgz = Join-Path $env:TEMP 'pdfium-win-x64.tgz'
    # Starts at latest; pinned to an exact release in the step below after the first fetch.
    $pdfiumUrl = 'https://github.com/bblanchon/pdfium-binaries/releases/latest/download/pdfium-win-x64.tgz'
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
```

- [ ] **Step 2: Run it and verify**

Run: `powershell -ExecutionPolicy Bypass -File tools\get-deps.ps1`
Expected: `third_party\pdfium\bin\pdfium.dll`, `third_party\pdfium\lib\pdfium.dll.lib`, `third_party\pdfium\include\fpdfview.h`, and both `tests\catch2\catch_amalgamated.*` files exist. (If the tgz layout differs, adjust paths in CMakeLists accordingly — check with `Get-ChildItem -Recurse third_party\pdfium -Depth 1`.)

Then pin the PDFium version for reproducibility: read `third_party\pdfium\VERSION` (it records the fetched build, e.g. `BUILD=7442`), and edit `$pdfiumUrl` in `get-deps.ps1` from `releases/latest/download/pdfium-win-x64.tgz` to `releases/download/chromium%2F<BUILD>/pdfium-win-x64.tgz` using that build number, so future clean fetches get the same binaries.

- [ ] **Step 3: Write `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.21)
project(PdfSplitter CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_compile_options(/utf-8)   # sources are UTF-8; needed for non-ASCII string literals in tests

set(PDFIUM_DIR ${CMAKE_SOURCE_DIR}/third_party/pdfium)

add_executable(tests
    tests/catch2/catch_amalgamated.cpp
    tests/test_sanity.cpp
)
target_include_directories(tests PRIVATE tests/catch2 ${PDFIUM_DIR}/include)
target_link_libraries(tests PRIVATE ${PDFIUM_DIR}/lib/pdfium.dll.lib)

foreach(t tests)
    add_custom_command(TARGET ${t} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${PDFIUM_DIR}/bin/pdfium.dll $<TARGET_FILE_DIR:${t}>)
endforeach()
```

- [ ] **Step 4: Write `tests/test_sanity.cpp`** — proves Catch2 runs and pdfium.dll links/loads.

```cpp
#include <catch_amalgamated.hpp>
#include <fpdfview.h>

TEST_CASE("catch2 runs") {
    REQUIRE(1 + 1 == 2);
}

TEST_CASE("pdfium dll links and loads") {
    // Any call into the DLL proves the import lib + dll wiring works.
    (void)FPDF_GetLastError();
    SUCCEED();
}
```

- [ ] **Step 5: Configure, build, run**

Run: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64` then `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: `All tests passed (1 assertion in 2 test cases)` (SUCCEED counts as 0 assertions).

- [ ] **Step 6: Commit**

```bash
git add tools/get-deps.ps1 CMakeLists.txt tests/test_sanity.cpp tests/catch2
git commit -m "chore: build skeleton with PDFium + Catch2 wiring"
```

---

### Task 2: PageRangeParser

**Files:**
- Create: `core/include/pdfsplit/PageRangeParser.h`, `core/src/PageRangeParser.cpp`
- Create: `tests/test_PageRangeParser.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `pdfsplit::PageRange{int first,last}` (1-based inclusive), `pdfsplit::ParseResult{groups,error,ok()}`, `pdfsplit::ParsePageRanges(const std::string&, int pageCount)`. Later tasks (`PdfSplitService`, CLI, GUI) consume exactly these.

- [ ] **Step 1: Write the header `core/include/pdfsplit/PageRangeParser.h`**

```cpp
#pragma once
#include <string>
#include <vector>

namespace pdfsplit {

// 1-based inclusive page range. A single page is {n, n}.
struct PageRange {
    int first = 0;
    int last = 0;
    bool operator==(const PageRange&) const = default;
};

struct ParseResult {
    std::vector<PageRange> groups;   // in input order; duplicates allowed
    std::string error;               // empty when parsing succeeded
    bool ok() const { return error.empty(); }
};

// Parses text like "1-3, 7, 10-12" against a document with pageCount pages.
// Empty/whitespace-only input, malformed tokens, page 0, reversed ranges,
// and pages beyond pageCount all produce an error.
ParseResult ParsePageRanges(const std::string& text, int pageCount);

}  // namespace pdfsplit
```

- [ ] **Step 2: Write the failing tests `tests/test_PageRangeParser.cpp`**

```cpp
#include <catch_amalgamated.hpp>
#include <pdfsplit/PageRangeParser.h>

using namespace pdfsplit;
using Groups = std::vector<PageRange>;

TEST_CASE("single page") {
    auto r = ParsePageRanges("7", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{7, 7}});
}

TEST_CASE("simple range") {
    auto r = ParsePageRanges("2-5", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{2, 5}});
}

TEST_CASE("mixed groups with spaces") {
    auto r = ParsePageRanges(" 1-3 , 7 ,10-12 ", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{1, 3}, {7, 7}, {10, 12}});
}

TEST_CASE("empty tokens are tolerated") {
    // Deliberate leniency: the GUI parses on every keystroke, so transient states
    // like "1," or "1,,2" must not flash errors at the user.
    auto r = ParsePageRanges("1-2,", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{1, 2}});
    CHECK(ParsePageRanges("1,,2", 12).ok());
}

TEST_CASE("duplicates are allowed") {
    auto r = ParsePageRanges("3,3", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{3, 3}, {3, 3}});
}

TEST_CASE("empty or whitespace-only input is an error") {
    CHECK_FALSE(ParsePageRanges("", 12).ok());
    CHECK_FALSE(ParsePageRanges("  , ", 12).ok());
}

TEST_CASE("malformed tokens are errors") {
    CHECK_FALSE(ParsePageRanges("abc", 12).ok());
    CHECK_FALSE(ParsePageRanges("1-2-3", 12).ok());
    CHECK_FALSE(ParsePageRanges("1--2", 12).ok());
    CHECK_FALSE(ParsePageRanges("1.5", 12).ok());
}

TEST_CASE("page numbers below 1 are errors") {
    CHECK_FALSE(ParsePageRanges("0", 12).ok());
    CHECK_FALSE(ParsePageRanges("-1", 12).ok());
}

TEST_CASE("reversed range is an error") {
    auto r = ParsePageRanges("5-3", 12);
    REQUIRE_FALSE(r.ok());
    CHECK(r.error.find("reversed") != std::string::npos);
}

TEST_CASE("page beyond document is an error naming the page count") {
    auto r = ParsePageRanges("13", 12);
    REQUIRE_FALSE(r.ok());
    CHECK(r.error.find("12") != std::string::npos);
}
```

- [ ] **Step 3: Add core to `CMakeLists.txt`** — insert after the `set(PDFIUM_DIR ...)` line, and add `core` to the tests target:

```cmake
add_library(core STATIC
    core/src/PageRangeParser.cpp
)
target_include_directories(core PUBLIC core/include ${PDFIUM_DIR}/include)
target_link_libraries(core PUBLIC ${PDFIUM_DIR}/lib/pdfium.dll.lib)
```

and change the tests target to:

```cmake
add_executable(tests
    tests/catch2/catch_amalgamated.cpp
    tests/test_sanity.cpp
    tests/test_PageRangeParser.cpp
)
target_include_directories(tests PRIVATE tests/catch2)
target_link_libraries(tests PRIVATE core)
```

(The explicit pdfium include/lib lines on `tests` can go — they now flow from `core`'s PUBLIC usage requirements.)

- [ ] **Step 4: Run tests to verify they fail to build** (no implementation yet)

Run: `cmake --build build --config Debug`
Expected: linker/compile error — `ParsePageRanges` undefined. Create `core/src/PageRangeParser.cpp` as an empty file first if CMake complains about a missing source.

- [ ] **Step 5: Implement `core/src/PageRangeParser.cpp`**

```cpp
#include "pdfsplit/PageRangeParser.h"

#include <cctype>
#include <sstream>

namespace pdfsplit {
namespace {

std::string Trim(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t");
    if (b == std::string::npos) return "";
    const size_t e = s.find_last_not_of(" \t");
    return s.substr(b, e - b + 1);
}

bool ParseInt(const std::string& s, int& out) {
    if (s.empty() || s.size() > 9) return false;
    for (const char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    out = std::stoi(s);
    return true;
}

}  // namespace

ParseResult ParsePageRanges(const std::string& text, int pageCount) {
    ParseResult r;
    std::stringstream ss(text);
    std::string token;
    while (std::getline(ss, token, ',')) {
        token = Trim(token);
        if (token.empty()) continue;

        PageRange range;
        const auto dash = token.find('-');
        if (dash == std::string::npos) {
            if (!ParseInt(token, range.first)) {
                r.error = "Invalid page number: \"" + token + "\"";
                return r;
            }
            range.last = range.first;
        } else {
            const std::string left = Trim(token.substr(0, dash));
            const std::string right = Trim(token.substr(dash + 1));
            if (!ParseInt(left, range.first) || !ParseInt(right, range.last)) {
                r.error = "Invalid range: \"" + token + "\"";
                return r;
            }
        }

        if (range.first < 1) {
            r.error = "Page numbers start at 1: \"" + token + "\"";
            return r;
        }
        if (range.last < range.first) {
            r.error = "Range is reversed: \"" + token + "\"";
            return r;
        }
        if (range.last > pageCount) {
            r.error = "Page " + std::to_string(range.last) +
                      " is out of range (document has " +
                      std::to_string(pageCount) + " pages)";
            return r;
        }
        r.groups.push_back(range);
    }
    if (r.groups.empty() && r.error.empty())
        r.error = "Enter at least one page or range, e.g. 1-3, 7";
    return r;
}

}  // namespace pdfsplit
```

Note: `"-1"` splits at the dash into `""` and `"1"`; the empty left side fails `ParseInt`, giving "Invalid range" — which satisfies the test.

- [ ] **Step 6: Build and run tests**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: all test cases PASS.

- [ ] **Step 7: Commit**

```bash
git add core CMakeLists.txt tests/test_PageRangeParser.cpp
git commit -m "feat: page range parser with validation"
```

---

### Task 3: PDFium bootstrap, page count, and test-PDF helpers

**Files:**
- Create: `core/include/pdfsplit/PdfSplitService.h`, `core/src/PdfSplitService.cpp` (bootstrap + `GetPdfPageCount` only; `SplitPdf` comes in Task 4)
- Create: `tests/TestPdf.h`, `tests/TestPdf.cpp`, `tests/test_PdfSplitService.cpp`
- Modify: `CMakeLists.txt` (add the new sources to `core` and `tests`)

**Interfaces:**
- Produces (core): `pdfsplit::EnsurePdfiumInitialized()`, `pdfsplit::GetPdfPageCount(path, std::string& error) -> int` (−1 on error), plus the `SplitMode`/`SplitResult`/`SplitPdf` declarations used from Task 4 on.
- Produces (tests): `testpdf::MakeTestPdf(path, pageCount)` — page i (0-based) is (100+i)×200 pt; `testpdf::GetPageCount(path) -> int`; `testpdf::GetPageWidth(path, pageIndex) -> double` (−1 on failure).

- [ ] **Step 1: Write `core/include/pdfsplit/PdfSplitService.h`** (complete — includes Task 4's declarations)

```cpp
#pragma once
#include "PageRangeParser.h"

#include <filesystem>
#include <string>
#include <vector>

namespace pdfsplit {

enum class SplitMode {
    SeparateFiles,  // one output PDF per group
    SingleFile      // all selected pages into one output PDF
};

struct SplitResult {
    std::vector<std::filesystem::path> createdFiles;
    std::string error;  // empty on success
    bool ok() const { return error.empty(); }
};

// Idempotent PDFium init; safe to call from any code before direct PDFium use.
// GetPdfPageCount/SplitPdf call it themselves.
void EnsurePdfiumInitialized();

// Returns the page count, or -1 with `error` set
// (missing file / corrupt PDF / password-protected PDF).
int GetPdfPageCount(const std::filesystem::path& pdf, std::string& error);

// Extracts `groups` from sourcePdf into outputDir (created if missing).
// SeparateFiles: "{stem}_p7.pdf" / "{stem}_p2-3.pdf" per group.
// SingleFile:    "{stem}_extracted.pdf".
// Existing names get "_2", "_3", ... appended. Source file is never modified.
SplitResult SplitPdf(const std::filesystem::path& sourcePdf,
                     const std::vector<PageRange>& groups,
                     SplitMode mode,
                     const std::filesystem::path& outputDir);

}  // namespace pdfsplit
```

- [ ] **Step 2: Write `tests/TestPdf.h`**

```cpp
#pragma once
#include <filesystem>

namespace testpdf {

// Creates a PDF with pageCount blank pages; page i (0-based) is (100+i) x 200 points,
// so tests can identify which source pages ended up in an output file by width.
void MakeTestPdf(const std::filesystem::path& path, int pageCount);

int GetPageCount(const std::filesystem::path& path);              // -1 on failure
double GetPageWidth(const std::filesystem::path& path, int pageIndex);  // -1 on failure

}  // namespace testpdf
```

- [ ] **Step 3: Write `tests/TestPdf.cpp`**

```cpp
#include "TestPdf.h"

#include <pdfsplit/PdfSplitService.h>

#include <fpdf_edit.h>
#include <fpdf_save.h>
#include <fpdfview.h>

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace testpdf {
namespace {

// Minimal FPDF_SaveAsCopy sink (test-local duplicate of core's writer, by design).
struct FileWriter : public FPDF_FILEWRITE {
    std::ofstream stream;
    explicit FileWriter(const std::filesystem::path& p)
        : stream(p, std::ios::binary) {
        version = 1;
        WriteBlock = &FileWriter::WriteThunk;
    }
    static int WriteThunk(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
        auto* w = static_cast<FileWriter*>(self);
        w->stream.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        return w->stream.good() ? 1 : 0;
    }
};

std::vector<char> ReadAll(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

}  // namespace

void MakeTestPdf(const std::filesystem::path& path, int pageCount) {
    pdfsplit::EnsurePdfiumInitialized();
    FPDF_DOCUMENT doc = FPDF_CreateNewDocument();
    if (!doc) throw std::runtime_error("MakeTestPdf: FPDF_CreateNewDocument failed");
    for (int i = 0; i < pageCount; ++i) {
        FPDF_PAGE page = FPDFPage_New(doc, i, 100.0 + i, 200.0);
        if (!page || !FPDFPage_GenerateContent(page))
            throw std::runtime_error("MakeTestPdf: page creation failed");
        FPDF_ClosePage(page);
    }
    FileWriter writer(path);
    const bool saved =
        writer.stream && FPDF_SaveAsCopy(doc, &writer, FPDF_NO_INCREMENTAL);
    writer.stream.flush();
    FPDF_CloseDocument(doc);
    if (!saved || !writer.stream.good())
        throw std::runtime_error("MakeTestPdf: saving failed");
}

int GetPageCount(const std::filesystem::path& path) {
    pdfsplit::EnsurePdfiumInitialized();
    auto bytes = ReadAll(path);
    FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr);
    if (!doc) return -1;
    const int count = FPDF_GetPageCount(doc);
    FPDF_CloseDocument(doc);
    return count;
}

double GetPageWidth(const std::filesystem::path& path, int pageIndex) {
    pdfsplit::EnsurePdfiumInitialized();
    auto bytes = ReadAll(path);
    FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr);
    if (!doc) return -1;
    double width = -1;
    if (FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex)) {
        width = FPDF_GetPageWidthF(page);
        FPDF_ClosePage(page);
    }
    FPDF_CloseDocument(doc);
    return width;
}

}  // namespace testpdf
```

- [ ] **Step 4: Write the failing tests `tests/test_PdfSplitService.cpp`** (page-count portion only for now)

```cpp
#include <catch_amalgamated.hpp>
#include <pdfsplit/PdfSplitService.h>

#include "TestPdf.h"

#include <fstream>

using namespace pdfsplit;
namespace fs = std::filesystem;

// Fresh, empty directory under %TEMP% for one test case.
static fs::path FreshDir(const std::string& name) {
    const fs::path dir = fs::temp_directory_path() / "pdfsplit_tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

TEST_CASE("GetPdfPageCount returns the page count") {
    const auto dir = FreshDir("count");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 5);

    std::string err;
    CHECK(GetPdfPageCount(pdf, err) == 5);
    CHECK(err.empty());
}

TEST_CASE("GetPdfPageCount reports a missing file") {
    const auto dir = FreshDir("missing");  // exists and is empty
    std::string err;
    CHECK(GetPdfPageCount(dir / "nope" / "missing.pdf", err) == -1);
    CHECK_FALSE(err.empty());
}

TEST_CASE("GetPdfPageCount reports a corrupt file") {
    const auto dir = FreshDir("corrupt");
    const auto pdf = dir / "bad.pdf";
    std::ofstream(pdf) << "this is not a pdf";

    std::string err;
    CHECK(GetPdfPageCount(pdf, err) == -1);
    CHECK_FALSE(err.empty());
}
```

- [ ] **Step 5: Add sources to `CMakeLists.txt`**

`core` target sources become:

```cmake
add_library(core STATIC
    core/src/PageRangeParser.cpp
    core/src/PdfSplitService.cpp
)
```

`tests` target sources become:

```cmake
add_executable(tests
    tests/catch2/catch_amalgamated.cpp
    tests/test_sanity.cpp
    tests/test_PageRangeParser.cpp
    tests/TestPdf.cpp
    tests/test_PdfSplitService.cpp
)
```

- [ ] **Step 6: Implement the first slice of `core/src/PdfSplitService.cpp`** (bootstrap, file reading, load-error text, `GetPdfPageCount`; `SplitPdf` returns a stub error until Task 4)

```cpp
#include "pdfsplit/PdfSplitService.h"

#include <fpdf_edit.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
#include <fpdfview.h>

#include <fstream>
#include <iterator>
#include <mutex>

namespace pdfsplit {
namespace {

// UTF-8 for error messages; .string() would use the ANSI codepage and can
// throw/mangle on non-ASCII filenames.
std::string PathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

std::vector<char> ReadFileBytes(const std::filesystem::path& p, std::string& error) {
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        error = "Cannot open file: " + PathToUtf8(p);
        return {};
    }
    std::vector<char> bytes{std::istreambuf_iterator<char>(f),
                            std::istreambuf_iterator<char>()};
    if (bytes.empty()) error = "File is empty: " + PathToUtf8(p);
    return bytes;
}

std::string LoadErrorText() {
    switch (FPDF_GetLastError()) {
        case FPDF_ERR_PASSWORD: return "The PDF is password-protected.";
        case FPDF_ERR_FORMAT:   return "The file is not a valid PDF.";
        case FPDF_ERR_FILE:     return "The file could not be read.";
        default:                return "The PDF could not be opened.";
    }
}

}  // namespace

void EnsurePdfiumInitialized() {
    static std::once_flag once;
    std::call_once(once, [] { FPDF_InitLibrary(); });
}

int GetPdfPageCount(const std::filesystem::path& pdf, std::string& error) {
    EnsurePdfiumInitialized();
    const auto bytes = ReadFileBytes(pdf, error);
    if (!error.empty()) return -1;
    FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr);
    if (!doc) {
        error = LoadErrorText();
        return -1;
    }
    const int count = FPDF_GetPageCount(doc);
    FPDF_CloseDocument(doc);
    return count;
}

SplitResult SplitPdf(const std::filesystem::path&, const std::vector<PageRange>&,
                     SplitMode, const std::filesystem::path&) {
    SplitResult r;
    r.error = "not implemented";  // Task 4
    return r;
}

}  // namespace pdfsplit
```

- [ ] **Step 7: Build and run tests**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: all PASS (the SplitPdf stub has no test yet).

- [ ] **Step 8: Commit**

```bash
git add core tests CMakeLists.txt
git commit -m "feat: pdfium bootstrap, page count, test-pdf helpers"
```

---

### Task 4: SplitPdf — separate-files mode

**Files:**
- Modify: `core/src/PdfSplitService.cpp` (replace the stub)
- Modify: `tests/test_PdfSplitService.cpp` (append tests)

**Interfaces:**
- Consumes: `testpdf::*` helpers, `PageRange`, header signature of `SplitPdf` from Task 3.
- Produces: working `SplitPdf` for `SplitMode::SeparateFiles`, plus internal helpers reused by Task 5 (`FileWriter`, `GroupToRangeString`, `GroupFileSuffix`, `UniqueOutputPath`, `SavePages`).

- [ ] **Step 1: Append the failing tests to `tests/test_PdfSplitService.cpp`**

```cpp
TEST_CASE("SeparateFiles writes one file per group with the right pages") {
    const auto dir = FreshDir("separate");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 5);  // page widths: 100,101,102,103,104
    const auto out = dir / "OutputPdfs";

    const auto res = SplitPdf(pdf, {{2, 3}, {5, 5}}, SplitMode::SeparateFiles, out);

    REQUIRE(res.ok());
    REQUIRE(res.createdFiles ==
            std::vector<fs::path>{out / "src_p2-3.pdf", out / "src_p5.pdf"});
    CHECK(testpdf::GetPageCount(out / "src_p2-3.pdf") == 2);
    CHECK(testpdf::GetPageWidth(out / "src_p2-3.pdf", 0) == Catch::Approx(101.0));
    CHECK(testpdf::GetPageWidth(out / "src_p2-3.pdf", 1) == Catch::Approx(102.0));
    CHECK(testpdf::GetPageCount(out / "src_p5.pdf") == 1);
    CHECK(testpdf::GetPageWidth(out / "src_p5.pdf", 0) == Catch::Approx(104.0));
}

TEST_CASE("SplitPdf creates the output directory") {
    const auto dir = FreshDir("mkdir");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 3);
    const auto out = dir / "deep" / "OutputPdfs";

    const auto res = SplitPdf(pdf, {{1, 1}}, SplitMode::SeparateFiles, out);

    REQUIRE(res.ok());
    CHECK(fs::exists(out / "src_p1.pdf"));
}

TEST_CASE("SplitPdf reports a corrupt source") {
    const auto dir = FreshDir("splitcorrupt");
    const auto pdf = dir / "bad.pdf";
    std::ofstream(pdf) << "nope";

    const auto res = SplitPdf(pdf, {{1, 1}}, SplitMode::SeparateFiles, dir / "out");
    CHECK_FALSE(res.ok());
}

TEST_CASE("SplitPdf with no groups is an error") {
    const auto dir = FreshDir("nogroups");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 3);

    const auto res = SplitPdf(pdf, {}, SplitMode::SeparateFiles, dir / "out");
    CHECK_FALSE(res.ok());
}
```

- [ ] **Step 2: Run tests to verify the new ones fail**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: the four new cases FAIL (stub returns "not implemented"); all earlier cases still PASS.

- [ ] **Step 3: Implement.** In `core/src/PdfSplitService.cpp`, add these helpers to the anonymous namespace and replace the `SplitPdf` stub:

```cpp
// --- add to the anonymous namespace ---

struct FileWriter : public FPDF_FILEWRITE {
    std::ofstream stream;
    explicit FileWriter(const std::filesystem::path& p)
        : stream(p, std::ios::binary) {
        version = 1;
        WriteBlock = &FileWriter::WriteThunk;
    }
    static int WriteThunk(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
        auto* w = static_cast<FileWriter*>(self);
        w->stream.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        return w->stream.good() ? 1 : 0;
    }
};

// {2,3} -> "2-3", {7,7} -> "7" (FPDF_ImportPages range syntax, 1-based)
std::string GroupToRangeString(const PageRange& g) {
    return g.first == g.last
               ? std::to_string(g.first)
               : std::to_string(g.first) + "-" + std::to_string(g.last);
}

// {2,3} -> "_p2-3", {7,7} -> "_p7" (always ASCII)
std::string GroupFileSuffix(const PageRange& g) {
    return "_p" + GroupToRangeString(g);
}

// ASCII only — for the digit/dash suffixes above, never for user filenames.
std::wstring Widen(const std::string& ascii) {
    return std::wstring(ascii.begin(), ascii.end());
}

// dir/baseName.pdf, or dir/baseName_2.pdf, _3.pdf, ... if taken.
// Wide throughout so non-ASCII source names survive intact.
std::filesystem::path UniqueOutputPath(const std::filesystem::path& dir,
                                       const std::wstring& baseName) {
    auto candidate = dir / (baseName + L".pdf");
    for (int i = 2; std::filesystem::exists(candidate); ++i)
        candidate = dir / (baseName + L"_" + std::to_wstring(i) + L".pdf");
    return candidate;
}

// Imports `pageRange` (e.g. "2-3" or "2-3,7") from source into a new PDF at outFile.
bool SavePages(FPDF_DOCUMENT source, const std::string& pageRange,
               const std::filesystem::path& outFile, std::string& error) {
    FPDF_DOCUMENT dest = FPDF_CreateNewDocument();
    if (!dest) {
        error = "Failed to create output document.";
        return false;
    }
    bool ok = FPDF_ImportPages(dest, source, pageRange.c_str(), 0);
    if (ok) {
        FileWriter writer(outFile);
        ok = writer.stream && FPDF_SaveAsCopy(dest, &writer, FPDF_NO_INCREMENTAL);
        writer.stream.flush();          // surface buffered-write failures (disk full etc.)
        ok = ok && writer.stream.good();
    }
    FPDF_CloseDocument(dest);
    if (!ok) {
        error = "Failed to write " + PathToUtf8(outFile);
        std::error_code ec;
        std::filesystem::remove(outFile, ec);
    }
    return ok;
}
```

```cpp
// --- replace the SplitPdf stub ---

SplitResult SplitPdf(const std::filesystem::path& sourcePdf,
                     const std::vector<PageRange>& groups,
                     SplitMode mode,
                     const std::filesystem::path& outputDir) {
    SplitResult result;
    EnsurePdfiumInitialized();

    if (groups.empty()) {
        result.error = "No pages selected.";
        return result;
    }

    const auto bytes = ReadFileBytes(sourcePdf, result.error);
    if (!result.error.empty()) return result;
    FPDF_DOCUMENT source = FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr);
    if (!source) {
        result.error = LoadErrorText();
        return result;
    }

    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    if (ec) {
        result.error = "Cannot create output folder: " + PathToUtf8(outputDir);
        FPDF_CloseDocument(source);
        return result;
    }

    const std::wstring stem = sourcePdf.stem().wstring();

    if (mode == SplitMode::SingleFile) {
        std::string ranges;
        for (const auto& g : groups) {
            if (!ranges.empty()) ranges += ",";
            ranges += GroupToRangeString(g);
        }
        const auto outFile = UniqueOutputPath(outputDir, stem + L"_extracted");
        if (SavePages(source, ranges, outFile, result.error))
            result.createdFiles.push_back(outFile);
    } else {
        for (const auto& g : groups) {
            const auto outFile =
                UniqueOutputPath(outputDir, stem + Widen(GroupFileSuffix(g)));
            if (!SavePages(source, GroupToRangeString(g), outFile, result.error)) break;
            result.createdFiles.push_back(outFile);
        }
    }

    // Don't hide a partial extraction: earlier groups' files stay on disk by design.
    if (!result.error.empty() && !result.createdFiles.empty())
        result.error += " (" + std::to_string(result.createdFiles.size()) +
                        " file(s) were already written before the failure)";

    FPDF_CloseDocument(source);
    return result;
}
```

(SingleFile mode is implemented here too because it falls out naturally; its tests come in Task 5.)

- [ ] **Step 4: Build and run tests**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: all PASS.

- [ ] **Step 5: Commit**

```bash
git add core/src/PdfSplitService.cpp tests/test_PdfSplitService.cpp
git commit -m "feat: SplitPdf separate-files mode"
```

---

### Task 5: SplitPdf — single-file mode and collision suffixes

**Files:**
- Modify: `tests/test_PdfSplitService.cpp` (append tests)
- Modify: `core/src/PdfSplitService.cpp` (only if a test exposes a bug)

**Interfaces:**
- Consumes: everything from Tasks 3–4.
- Produces: verified `SplitMode::SingleFile` behavior and `_2` collision suffixing — the exact behaviors CLI and GUI rely on.

- [ ] **Step 1: Append the failing/verifying tests**

```cpp
TEST_CASE("SingleFile merges all groups into one pdf in group order") {
    const auto dir = FreshDir("merge");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 5);
    const auto out = dir / "OutputPdfs";

    const auto res = SplitPdf(pdf, {{2, 3}, {5, 5}}, SplitMode::SingleFile, out);

    REQUIRE(res.ok());
    REQUIRE(res.createdFiles == std::vector<fs::path>{out / "src_extracted.pdf"});
    REQUIRE(testpdf::GetPageCount(out / "src_extracted.pdf") == 3);
    CHECK(testpdf::GetPageWidth(out / "src_extracted.pdf", 0) == Catch::Approx(101.0));
    CHECK(testpdf::GetPageWidth(out / "src_extracted.pdf", 1) == Catch::Approx(102.0));
    CHECK(testpdf::GetPageWidth(out / "src_extracted.pdf", 2) == Catch::Approx(104.0));
}

TEST_CASE("existing output names get numeric suffixes") {
    const auto dir = FreshDir("collide");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 5);
    const auto out = dir / "OutputPdfs";

    REQUIRE(SplitPdf(pdf, {{2, 3}}, SplitMode::SeparateFiles, out).ok());
    const auto second = SplitPdf(pdf, {{2, 3}}, SplitMode::SeparateFiles, out);

    REQUIRE(second.ok());
    REQUIRE(second.createdFiles == std::vector<fs::path>{out / "src_p2-3_2.pdf"});
    CHECK(testpdf::GetPageCount(out / "src_p2-3_2.pdf") == 2);

    const auto third = SplitPdf(pdf, {{2, 3}}, SplitMode::SeparateFiles, out);
    REQUIRE(third.ok());
    REQUIRE(third.createdFiles == std::vector<fs::path>{out / "src_p2-3_3.pdf"});
}

TEST_CASE("non-ASCII source names are preserved in output names") {
    const auto dir = FreshDir("unicode");
    const auto pdf = dir / L"ąžuolas.pdf";   // needs /utf-8 compile flag (set in Task 1)
    testpdf::MakeTestPdf(pdf, 2);
    const auto out = dir / "OutputPdfs";

    const auto res = SplitPdf(pdf, {{1, 1}}, SplitMode::SeparateFiles, out);

    REQUIRE(res.ok());
    REQUIRE(res.createdFiles == std::vector<fs::path>{out / L"ąžuolas_p1.pdf"});
}
```

- [ ] **Step 2: Build and run tests**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: all PASS (Task 4 already implemented both modes; if anything fails, fix `PdfSplitService.cpp` until green).

- [ ] **Step 3: Commit**

```bash
git add tests/test_PdfSplitService.cpp
git commit -m "test: single-file merge and collision suffixes"
```

---

### Task 6: CLI (`pdfsplit.exe`)

**Files:**
- Create: `cli/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `ParsePageRanges`, `GetPdfPageCount`, `SplitPdf`, `SplitMode`.
- Produces: `pdfsplit.exe` — `pdfsplit <input.pdf> [--pages "1-3, 7"] [--merge] [--out <dir>]`; no `--pages` prints the page count. Exit codes: 0 success, 1 error, 2 bad usage. Prints one created-file path per line.

- [ ] **Step 1: Write `cli/main.cpp`**

```cpp
#include <pdfsplit/PageRangeParser.h>
#include <pdfsplit/PdfSplitService.h>

#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace pdfsplit;

namespace {

int Usage() {
    std::wcout << LR"(Usage: pdfsplit <input.pdf> [options]

  (no options)         print the page count and exit
  --pages "1-3, 7"     pages/groups to extract
  --merge              write all selected pages into one file
                       (default: one file per comma-separated group)
  --out <dir>          output directory (default: <input dir>\OutputPdfs)
)";
    return 2;
}

// Page-range text is digits, dashes, commas, spaces — plain narrowing is safe.
std::string Narrow(const std::wstring& w) {
    std::string s;
    s.reserve(w.size());
    for (const wchar_t c : w) s += static_cast<char>(c);
    return s;
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 2) return Usage();

    const fs::path input = argv[1];
    std::string pages;
    bool merge = false;
    fs::path outDir;

    for (int i = 2; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--merge") merge = true;
        else if (arg == L"--pages" && i + 1 < argc) pages = Narrow(argv[++i]);
        else if (arg == L"--out" && i + 1 < argc) outDir = argv[++i];
        else return Usage();
    }

    std::string err;
    const int pageCount = GetPdfPageCount(input, err);
    if (pageCount < 0) {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }
    if (pages.empty()) {
        std::cout << pageCount << " pages\n";
        return 0;
    }

    const auto parsed = ParsePageRanges(pages, pageCount);
    if (!parsed.ok()) {
        std::cerr << "Error: " << parsed.error << "\n";
        return 1;
    }

    if (outDir.empty()) outDir = input.parent_path() / "OutputPdfs";
    const auto res = SplitPdf(input, parsed.groups,
                              merge ? SplitMode::SingleFile : SplitMode::SeparateFiles,
                              outDir);
    if (!res.ok()) {
        std::cerr << "Error: " << res.error << "\n";
        return 1;
    }
    for (const auto& f : res.createdFiles) std::wcout << f.c_str() << L"\n";
    return 0;
}
```

- [ ] **Step 2: Add to `CMakeLists.txt`** — after the `core` target:

```cmake
add_executable(pdfsplit cli/main.cpp)
target_link_libraries(pdfsplit PRIVATE core)
```

and widen the dll-copy loop: `foreach(t tests pdfsplit)`.

- [ ] **Step 3: Build**

Run: `cmake --build build --config Debug`
Expected: builds clean.

- [ ] **Step 4: Smoke-test against the committed samples**

Run each and check:

```
build\bin\Debug\pdfsplit.exe                                  → usage text, exit 2
build\bin\Debug\pdfsplit.exe samples\tracemonkey.pdf          → "14 pages"
build\bin\Debug\pdfsplit.exe samples\dummy.pdf                → "1 pages"
build\bin\Debug\pdfsplit.exe samples\tracemonkey.pdf --pages "1-3, 7"
    → prints samples\OutputPdfs\tracemonkey_p1-3.pdf and tracemonkey_p7.pdf
build\bin\Debug\pdfsplit.exe samples\OutputPdfs\tracemonkey_p1-3.pdf   → "3 pages"
build\bin\Debug\pdfsplit.exe samples\OutputPdfs\tracemonkey_p7.pdf     → "1 pages"
build\bin\Debug\pdfsplit.exe samples\tracemonkey.pdf --pages "1-3,7" --merge
    → prints samples\OutputPdfs\tracemonkey_extracted.pdf
build\bin\Debug\pdfsplit.exe samples\OutputPdfs\tracemonkey_extracted.pdf → "4 pages"
build\bin\Debug\pdfsplit.exe samples\tracemonkey.pdf --pages "99"      → range error, exit 1
```

(If tracemonkey.pdf's page count isn't 14, use whatever the first command reports — the point is that extracted counts match the ranges.) Then clean up: `Remove-Item -Recurse samples\OutputPdfs` (it's gitignored regardless).

- [ ] **Step 5: Commit**

```bash
git add cli CMakeLists.txt
git commit -m "feat: pdfsplit CLI"
```

---

### Task 7: GUI scaffold — WinUI 3 window builds and shows

**Files:**
- Create: `gui/PdfSplitterApp.vcxproj`, `gui/pch.h`, `gui/pch.cpp`, `gui/app.manifest`, `gui/App.xaml`, `gui/App.xaml.h`, `gui/App.xaml.cpp`, `gui/MainWindow.idl`, `gui/MainWindow.xaml`, `gui/MainWindow.xaml.h`, `gui/MainWindow.xaml.cpp`

**Interfaces:**
- Produces: a running unpackaged WinUI 3 window with the full layout (controls named `OpenButton`, `FileInfoText`, `ThumbGrid`, `PagesBox`, `ValidationText`, `SeparateMode`, `MergeMode`, `ExtractButton`, `OpenFolderLink`, `StatusText`) and handler stubs Tasks 8–9 fill in.

Note for the implementer: this project is hand-authored (no VS template run). If msbuild reports missing WindowsAppSDK targets, run the restore step again; NuGet package versions may be bumped to the latest 1.6.x if these exact versions are unavailable.

- [ ] **Step 1: Write `gui/PdfSplitterApp.vcxproj`**

```xml
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Debug|x64">
      <Configuration>Debug</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|x64">
      <Configuration>Release</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <CppWinRTOptimized>true</CppWinRTOptimized>
    <CppWinRTRootNamespaceAutoMerge>true</CppWinRTRootNamespaceAutoMerge>
    <MinimalCoreWin>true</MinimalCoreWin>
    <ProjectGuid>{7f2a9c11-3b41-4b8e-9a10-000000000001}</ProjectGuid>
    <ProjectName>PdfSplitterApp</ProjectName>
    <RootNamespace>PdfSplitterApp</RootNamespace>
    <AppxPackage>false</AppxPackage>
    <WindowsPackageType>None</WindowsPackageType>
    <WindowsAppSDKSelfContained>true</WindowsAppSDKSelfContained>
    <AppContainerApplication>false</AppContainerApplication>
    <DesktopCompatible>true</DesktopCompatible>
    <DefaultLanguage>en-US</DefaultLanguage>
    <ApplicationType>Windows Store</ApplicationType>
    <ApplicationTypeRevision>10.0</ApplicationTypeRevision>
    <WindowsTargetPlatformVersion>10.0.22621.0</WindowsTargetPlatformVersion>
    <WindowsTargetPlatformMinVersion>10.0.17763.0</WindowsTargetPlatformMinVersion>
    <UseWinUI>true</UseWinUI>
    <EnableMsixTooling>true</EnableMsixTooling>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>Application</ConfigurationType>
    <PlatformToolset>v143</PlatformToolset>
    <CharacterSet>Unicode</CharacterSet>
  </PropertyGroup>
  <PropertyGroup Condition="'$(Configuration)'=='Debug'">
    <UseDebugLibraries>true</UseDebugLibraries>
    <LinkIncremental>true</LinkIncremental>
  </PropertyGroup>
  <PropertyGroup Condition="'$(Configuration)'=='Release'">
    <UseDebugLibraries>false</UseDebugLibraries>
    <WholeProgramOptimization>true</WholeProgramOptimization>
    <LinkIncremental>false</LinkIncremental>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <ItemDefinitionGroup>
    <ClCompile>
      <PrecompiledHeader>Use</PrecompiledHeader>
      <PrecompiledHeaderFile>pch.h</PrecompiledHeaderFile>
      <LanguageStandard>stdcpp20</LanguageStandard>
      <AdditionalIncludeDirectories>$(ProjectDir)..\core\include;$(ProjectDir)..\third_party\pdfium\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <PreprocessorDefinitions>WIN32_LEAN_AND_MEAN;NOMINMAX;%(PreprocessorDefinitions)</PreprocessorDefinitions>
    </ClCompile>
    <Link>
      <AdditionalDependencies>$(ProjectDir)..\third_party\pdfium\lib\pdfium.dll.lib;shell32.lib;%(AdditionalDependencies)</AdditionalDependencies>
    </Link>
  </ItemDefinitionGroup>
  <!-- Hybrid CRT: static VC runtime + OS universal CRT, so Release builds run
       without the VC++ redistributable (matches the self-contained goal). -->
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Release'">
    <ClCompile>
      <RuntimeLibrary>MultiThreaded</RuntimeLibrary>
    </ClCompile>
    <Link>
      <AdditionalOptions>%(AdditionalOptions) /DEFAULTLIB:ucrt.lib /NODEFAULTLIB:libucrt.lib</AdditionalOptions>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClInclude Include="pch.h" />
    <ClInclude Include="App.xaml.h">
      <DependentUpon>App.xaml</DependentUpon>
    </ClInclude>
    <ClInclude Include="MainWindow.xaml.h">
      <DependentUpon>MainWindow.xaml</DependentUpon>
    </ClInclude>
  </ItemGroup>
  <ItemGroup>
    <ApplicationDefinition Include="App.xaml" />
    <Page Include="MainWindow.xaml" />
  </ItemGroup>
  <ItemGroup>
    <ClCompile Include="pch.cpp">
      <PrecompiledHeader>Create</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="App.xaml.cpp">
      <DependentUpon>App.xaml</DependentUpon>
    </ClCompile>
    <ClCompile Include="MainWindow.xaml.cpp">
      <DependentUpon>MainWindow.xaml</DependentUpon>
    </ClCompile>
    <ClCompile Include="..\core\src\PageRangeParser.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="..\core\src\PdfSplitService.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="$(GeneratedFilesDir)module.g.cpp" />
  </ItemGroup>
  <ItemGroup>
    <Midl Include="MainWindow.idl">
      <DependentUpon>MainWindow.xaml</DependentUpon>
    </Midl>
  </ItemGroup>
  <ItemGroup>
    <Manifest Include="app.manifest" />
  </ItemGroup>
  <ItemGroup>
    <PackageReference Include="Microsoft.Windows.CppWinRT" Version="2.0.240111.5" />
    <PackageReference Include="Microsoft.WindowsAppSDK" Version="1.6.250108002" />
    <PackageReference Include="Microsoft.Windows.SDK.BuildTools" Version="10.0.22621.3233" />
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
  <Target Name="CopyPdfium" AfterTargets="Build">
    <Copy SourceFiles="$(ProjectDir)..\third_party\pdfium\bin\pdfium.dll"
          DestinationFolder="$(OutDir)" SkipUnchangedFiles="true" />
  </Target>
</Project>
```

- [ ] **Step 2: Write `gui/pch.h`**

```cpp
#pragma once
#include <windows.h>
#include <unknwn.h>
#include <restrictederrorinfo.h>
#include <hstring.h>
#include <shellapi.h>
#include <shobjidl_core.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
```

and `gui/pch.cpp`:

```cpp
#include "pch.h"
```

- [ ] **Step 3: Write `gui/app.manifest`**

```xml
<?xml version="1.0" encoding="utf-8"?>
<assembly manifestVersion="1.0" xmlns="urn:schemas-microsoft-com:asm.v1">
  <assemblyIdentity version="1.0.0.0" name="PdfSplitterApp" />
  <application xmlns="urn:schemas-microsoft-com:asm.v3">
    <windowsSettings>
      <dpiAwareness xmlns="http://schemas.microsoft.com/SMI/2016/WindowsSettings">PerMonitorV2</dpiAwareness>
    </windowsSettings>
  </application>
  <compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1">
    <application>
      <!-- Windows 10 and 11 -->
      <supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}" />
    </application>
  </compatibility>
</assembly>
```

- [ ] **Step 4: Write `gui/App.xaml`**

```xml
<Application
    x:Class="PdfSplitterApp.App"
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Application.Resources>
        <ResourceDictionary>
            <ResourceDictionary.MergedDictionaries>
                <XamlControlsResources xmlns="using:Microsoft.UI.Xaml.Controls" />
            </ResourceDictionary.MergedDictionaries>
        </ResourceDictionary>
    </Application.Resources>
</Application>
```

`gui/App.xaml.h`:

```cpp
#pragma once
#include "App.xaml.g.h"

namespace winrt::PdfSplitterApp::implementation
{
    struct App : AppT<App>
    {
        App();
        void OnLaunched(winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

    private:
        winrt::Microsoft::UI::Xaml::Window window{ nullptr };
    };
}
```

`gui/App.xaml.cpp`:

```cpp
#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::PdfSplitterApp::implementation
{
    App::App()
    {
        InitializeComponent();
    }

    void App::OnLaunched(LaunchActivatedEventArgs const&)
    {
        window = make<MainWindow>();
        window.Activate();
    }
}
```

- [ ] **Step 5: Write `gui/MainWindow.idl`**

```
namespace PdfSplitterApp
{
    [default_interface]
    runtimeclass MainWindow : Microsoft.UI.Xaml.Window
    {
        MainWindow();
    }
}
```

- [ ] **Step 6: Write `gui/MainWindow.xaml`** (full final layout)

```xml
<Window
    x:Class="PdfSplitterApp.MainWindow"
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
    <Grid x:Name="RootGrid" Padding="16" RowSpacing="12" AllowDrop="True"
          DragOver="OnDragOver" Drop="OnDrop">
        <Grid.RowDefinitions>
            <RowDefinition Height="Auto" />
            <RowDefinition Height="*" />
            <RowDefinition Height="Auto" />
            <RowDefinition Height="Auto" />
        </Grid.RowDefinitions>

        <StackPanel Orientation="Horizontal" Spacing="12">
            <Button x:Name="OpenButton" Content="Open PDF…" Click="OnOpenClicked" />
            <TextBlock x:Name="FileInfoText" VerticalAlignment="Center"
                       Text="Drop a PDF here or click Open" />
        </StackPanel>

        <GridView x:Name="ThumbGrid" Grid.Row="1" SelectionMode="None"
                  IsItemClickEnabled="False"
                  ScrollViewer.VerticalScrollBarVisibility="Auto" />

        <StackPanel Grid.Row="2" Spacing="8">
            <TextBox x:Name="PagesBox" Header="Pages to extract"
                     PlaceholderText="e.g. 1-3, 7, 10-12" IsEnabled="False"
                     TextChanged="OnPagesTextChanged" />
            <TextBlock x:Name="ValidationText" Foreground="OrangeRed" />
            <StackPanel Orientation="Horizontal" Spacing="16">
                <RadioButton x:Name="SeparateMode" Content="Separate file per group"
                             IsChecked="True" />
                <RadioButton x:Name="MergeMode" Content="One combined file" />
            </StackPanel>
        </StackPanel>

        <StackPanel Grid.Row="3" Orientation="Horizontal" Spacing="12">
            <Button x:Name="ExtractButton" Content="Extract" IsEnabled="False"
                    Style="{StaticResource AccentButtonStyle}" Click="OnExtractClicked" />
            <HyperlinkButton x:Name="OpenFolderLink" Content="Open output folder"
                             Visibility="Collapsed" Click="OnOpenFolderClicked" />
            <TextBlock x:Name="StatusText" VerticalAlignment="Center" />
        </StackPanel>
    </Grid>
</Window>
```

- [ ] **Step 7: Write `gui/MainWindow.xaml.h`** (final shape; Task 8–9 fill the bodies)

```cpp
#pragma once
#include "MainWindow.xaml.g.h"

#include <pdfsplit/PageRangeParser.h>
#include <pdfsplit/PdfSplitService.h>

#include <filesystem>
#include <vector>

namespace winrt::PdfSplitterApp::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        winrt::fire_and_forget OnOpenClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPagesTextChanged(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        winrt::fire_and_forget OnExtractClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnOpenFolderClicked(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDragOver(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::DragEventArgs const&);
        winrt::fire_and_forget OnDrop(
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Microsoft::UI::Xaml::DragEventArgs const&);

    private:
        winrt::fire_and_forget LoadPdfAsync(std::filesystem::path path);
        void UpdateHighlights();

        std::filesystem::path m_sourcePath;
        int m_pageCount = 0;
        uint32_t m_loadGeneration = 0;  // bumps on every LoadPdfAsync; stale loads bail out
        std::vector<pdfsplit::PageRange> m_groups;  // last valid parse
        std::vector<winrt::Microsoft::UI::Xaml::Controls::Border> m_thumbBorders;
        std::filesystem::path m_lastOutputDir;
    };
}

namespace winrt::PdfSplitterApp::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
```

- [ ] **Step 8: Write `gui/MainWindow.xaml.cpp`** with stub bodies (compiles, does nothing yet):

```cpp
#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::PdfSplitterApp::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();
        Title(L"PDF Splitter");
    }

    winrt::fire_and_forget MainWindow::OnOpenClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&) { co_return; }

    void MainWindow::OnPagesTextChanged(
        Windows::Foundation::IInspectable const&,
        Controls::TextChangedEventArgs const&) {}

    winrt::fire_and_forget MainWindow::OnExtractClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&) { co_return; }

    void MainWindow::OnOpenFolderClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {}

    void MainWindow::OnDragOver(
        Windows::Foundation::IInspectable const&, DragEventArgs const&) {}

    winrt::fire_and_forget MainWindow::OnDrop(
        Windows::Foundation::IInspectable const&, DragEventArgs const&) { co_return; }

    winrt::fire_and_forget MainWindow::LoadPdfAsync(std::filesystem::path) { co_return; }

    void MainWindow::UpdateHighlights() {}
}
```

- [ ] **Step 9: Build and launch** (from a VS developer shell)

Run: `msbuild gui\PdfSplitterApp.vcxproj /restore /p:Configuration=Debug /p:Platform=x64`
Expected: build succeeds. Launch `gui\x64\Debug\PdfSplitterApp\PdfSplitterApp.exe` (exact output path is printed by msbuild) — a "PDF Splitter" window appears with the Open button, empty grid, disabled Pages box, mode radios, and disabled Extract button. Close it.

- [ ] **Step 10: Commit**

```bash
git add gui
git commit -m "feat: WinUI 3 scaffold with full layout and handler stubs"
```

---

### Task 8: GUI — open a PDF and show thumbnails

**Files:**
- Modify: `gui/MainWindow.xaml.cpp` (replace stubs for open/drag-drop/load; add the render helper)

**Interfaces:**
- Consumes: `pdfsplit::GetPdfPageCount`, `pdfsplit::EnsurePdfiumInitialized`, PDFium render API, controls from Task 7.
- Produces: `LoadPdfAsync` populating `ThumbGrid` and `m_thumbBorders` — Task 9's `UpdateHighlights` depends on `m_thumbBorders[i]` being page i's Border.

- [ ] **Step 1: Add the render helper** to an anonymous namespace at the top of `gui/MainWindow.xaml.cpp` (after the includes):

```cpp
#include <fpdfview.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
    struct RenderedPage
    {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> bgra;
    };

    // A blank white thumbnail; stands in for pages that fail to render so the
    // grid always has exactly one entry per PDF page (highlighting relies on this).
    RenderedPage BlankPage(int w, int h)
    {
        RenderedPage rp;
        rp.width = w;
        rp.height = h;
        rp.bgra.assign(static_cast<size_t>(w) * h * 4, 0xFF);
        return rp;
    }

    // Renders every page at targetWidth px wide — always exactly pageCount entries.
    // Call on a background thread only.
    std::vector<RenderedPage> RenderThumbnails(const std::filesystem::path& path,
                                               int targetWidth, std::string& error)
    {
        std::vector<RenderedPage> out;
        pdfsplit::EnsurePdfiumInitialized();

        std::ifstream f(path, std::ios::binary);
        if (!f) { error = "Cannot open file."; return out; }
        std::vector<char> bytes{std::istreambuf_iterator<char>(f),
                                std::istreambuf_iterator<char>()};

        FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr);
        if (!doc) { error = "Could not open the PDF."; return out; }

        const int count = FPDF_GetPageCount(doc);
        const int fallbackH = targetWidth * 4 / 3;
        for (int i = 0; i < count; ++i)
        {
            FPDF_PAGE page = FPDF_LoadPage(doc, i);
            if (!page)
            {
                out.push_back(BlankPage(targetWidth, fallbackH));
                continue;
            }
            const double pw = FPDF_GetPageWidthF(page);
            const double ph = FPDF_GetPageHeightF(page);
            const int w = targetWidth;
            const int h = (pw > 0 && ph > 0)
                              ? std::clamp(static_cast<int>(ph / pw * targetWidth), 1, 4 * targetWidth)
                              : fallbackH;

            RenderedPage rp;
            rp.width = w;
            rp.height = h;
            rp.bgra.resize(static_cast<size_t>(w) * h * 4);
            FPDF_BITMAP bmp =
                FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, rp.bgra.data(), w * 4);
            if (!bmp)
            {
                FPDF_ClosePage(page);
                out.push_back(BlankPage(w, h));
                continue;
            }
            FPDFBitmap_FillRect(bmp, 0, 0, w, h, 0xFFFFFFFF);
            FPDF_RenderPageBitmap(bmp, page, 0, 0, w, h, 0, 0);
            FPDFBitmap_Destroy(bmp);
            FPDF_ClosePage(page);
            out.push_back(std::move(rp));
        }
        FPDF_CloseDocument(doc);
        return out;
    }
}
```

- [ ] **Step 2: Replace the `OnOpenClicked`, `OnDragOver`, `OnDrop`, and `LoadPdfAsync` stubs**

```cpp
    winrt::fire_and_forget MainWindow::OnOpenClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        try
        {
            Windows::Storage::Pickers::FileOpenPicker picker;
            picker.FileTypeFilter().Append(L".pdf");

            auto windowNative = this->try_as<::IWindowNative>();
            if (!windowNative) co_return;
            HWND hwnd{};
            winrt::check_hresult(windowNative->get_WindowHandle(&hwnd));
            winrt::check_hresult(picker.as<::IInitializeWithWindow>()->Initialize(hwnd));

            auto file = co_await picker.PickSingleFileAsync();
            if (file)
                LoadPdfAsync(std::filesystem::path{std::wstring{file.Path()}});
        }
        catch (winrt::hresult_error const& e)
        {
            // An unhandled exception in fire_and_forget terminates the process.
            StatusText().Text(e.message());
        }
    }

    void MainWindow::OnDragOver(
        Windows::Foundation::IInspectable const&, DragEventArgs const& e)
    {
        e.AcceptedOperation(
            Windows::ApplicationModel::DataTransfer::DataPackageOperation::Copy);
    }

    winrt::fire_and_forget MainWindow::OnDrop(
        Windows::Foundation::IInspectable const&, DragEventArgs const& e)
    {
        auto lifetime = get_strong();
        try
        {
            using Windows::ApplicationModel::DataTransfer::StandardDataFormats;
            if (!e.DataView().Contains(StandardDataFormats::StorageItems())) co_return;
            auto items = co_await e.DataView().GetStorageItemsAsync();
            for (auto const& item : items)
            {
                std::filesystem::path p{std::wstring{item.Path()}};
                if (_wcsicmp(p.extension().c_str(), L".pdf") == 0)
                {
                    LoadPdfAsync(p);
                    break;
                }
            }
        }
        catch (winrt::hresult_error const& e2)
        {
            StatusText().Text(e2.message());
        }
    }

    winrt::fire_and_forget MainWindow::LoadPdfAsync(std::filesystem::path path)
    {
        auto lifetime = get_strong();
        const uint32_t generation = ++m_loadGeneration;  // stale loads bail out below
        try
        {
        FileInfoText().Text(L"Loading…");
        ThumbGrid().Items().Clear();
        m_thumbBorders.clear();
        PagesBox().IsEnabled(false);
        ExtractButton().IsEnabled(false);
        OpenFolderLink().Visibility(Visibility::Collapsed);
        StatusText().Text(L"");

        std::string error;
        int pageCount = 0;
        std::vector<RenderedPage> pages;

        co_await winrt::resume_background();
        try
        {
            pageCount = pdfsplit::GetPdfPageCount(path, error);
            if (pageCount > 0) pages = RenderThumbnails(path, 140, error);
        }
        catch (std::exception const& e)
        {
            // Never let a background exception escape fire_and_forget (process death);
            // funnel it into the normal error path instead.
            error = e.what();
            pageCount = -1;
        }
        co_await winrt::resume_foreground(DispatcherQueue());

        if (generation != m_loadGeneration) co_return;  // superseded by a newer open

        if (pageCount <= 0)
        {
            FileInfoText().Text(winrt::to_hstring(error));
            co_return;
        }
        if (static_cast<int>(pages.size()) != pageCount)
        {
            FileInfoText().Text(L"Failed to render page thumbnails.");
            co_return;
        }

        m_sourcePath = path;
        m_pageCount = pageCount;
        FileInfoText().Text(path.filename().wstring() + L" — " +
                            std::to_wstring(pageCount) + L" pages");

        using namespace Windows::Graphics::Imaging;
        using namespace Microsoft::UI::Xaml::Controls;
        using namespace Microsoft::UI::Xaml::Media::Imaging;

        for (size_t i = 0; i < pages.size(); ++i)
        {
            auto const& rp = pages[i];

            SoftwareBitmap bmp(BitmapPixelFormat::Bgra8, rp.width, rp.height,
                               BitmapAlphaMode::Premultiplied);
            Windows::Storage::Streams::Buffer buffer(
                static_cast<uint32_t>(rp.bgra.size()));
            memcpy(buffer.data(), rp.bgra.data(), rp.bgra.size());
            buffer.Length(static_cast<uint32_t>(rp.bgra.size()));
            bmp.CopyFromBuffer(buffer);

            SoftwareBitmapSource source;
            co_await source.SetBitmapAsync(bmp);
            // SetBitmapAsync yields to the message loop — another open may have started.
            if (generation != m_loadGeneration) co_return;

            Image img;
            img.Source(source);
            img.Width(rp.width);
            img.Height(rp.height);

            TextBlock label;
            label.Text(winrt::to_hstring(i + 1));
            label.HorizontalAlignment(HorizontalAlignment::Center);

            StackPanel panel;
            panel.Children().Append(img);
            panel.Children().Append(label);

            Border border;
            border.BorderThickness({2, 2, 2, 2});
            border.CornerRadius({4, 4, 4, 4});
            border.Padding({4, 4, 4, 4});
            border.BorderBrush(Media::SolidColorBrush{Microsoft::UI::Colors::Transparent()});
            border.Child(panel);

            ThumbGrid().Items().Append(border);
            m_thumbBorders.push_back(border);
        }

        PagesBox().IsEnabled(true);
        UpdateHighlights();
        }
        catch (winrt::hresult_error const& e)
        {
            FileInfoText().Text(e.message());
        }
    }
```

(The outer try block is deliberately not re-indented so the diff against Step 2's structure stays readable; format however clang-format settles it.)

Also add `#include <microsoft.ui.xaml.window.h>` (for `IWindowNative`) next to the other includes at the top of the file.

- [ ] **Step 3: Build and verify manually**

Run: `msbuild gui\PdfSplitterApp.vcxproj /p:Configuration=Debug /p:Platform=x64` and launch the exe.
Expected: clicking Open and choosing `samples\tracemonkey.pdf` shows "tracemonkey.pdf — 14 pages" and a scrollable grid of numbered page thumbnails; dragging `samples\dummy.pdf` from Explorer onto the window loads it too; opening a non-PDF renamed to .pdf shows the friendly error in `FileInfoText`. The UI stays responsive while `drylab.pdf` (largest sample) loads.

- [ ] **Step 4: Commit**

```bash
git add gui/MainWindow.xaml.cpp
git commit -m "feat: open PDF via picker/drag-drop with thumbnail grid"
```

---

### Task 9: GUI — range parsing, live highlight, extract

**Files:**
- Modify: `gui/MainWindow.xaml.cpp` (replace remaining stubs)

**Interfaces:**
- Consumes: `pdfsplit::ParsePageRanges`, `pdfsplit::SplitPdf`, `m_thumbBorders` from Task 8.
- Produces: the finished app.

- [ ] **Step 1: Replace `OnPagesTextChanged`, `UpdateHighlights`, `OnExtractClicked`, `OnOpenFolderClicked`**

```cpp
    void MainWindow::OnPagesTextChanged(
        Windows::Foundation::IInspectable const&,
        Controls::TextChangedEventArgs const&)
    {
        UpdateHighlights();
    }

    void MainWindow::UpdateHighlights()
    {
        using Microsoft::UI::Xaml::Media::SolidColorBrush;

        const std::string text = winrt::to_string(PagesBox().Text());
        const auto parsed = pdfsplit::ParsePageRanges(text, m_pageCount);

        m_groups.clear();
        if (parsed.ok())
        {
            m_groups = parsed.groups;
            ValidationText().Text(L"");
        }
        else
        {
            // Stay quiet while the box is empty; complain once the user typed something.
            ValidationText().Text(text.empty() ? L"" : winrt::to_hstring(parsed.error));
        }
        ExtractButton().IsEnabled(parsed.ok() && m_pageCount > 0);

        std::vector<bool> selected(static_cast<size_t>(m_pageCount), false);
        for (auto const& g : m_groups)
            for (int p = g.first; p <= g.last; ++p)
                selected[static_cast<size_t>(p) - 1] = true;

        const SolidColorBrush accent{Microsoft::UI::Colors::CornflowerBlue()};
        const SolidColorBrush none{Microsoft::UI::Colors::Transparent()};
        for (size_t i = 0; i < m_thumbBorders.size(); ++i)
            m_thumbBorders[i].BorderBrush(
                i < selected.size() && selected[i] ? accent : none);
    }

    winrt::fire_and_forget MainWindow::OnExtractClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        try
        {
        const auto groups = m_groups;
        const auto source = m_sourcePath;
        const bool merge = MergeMode().IsChecked().Value();
        const auto outDir = source.parent_path() / "OutputPdfs";

        ExtractButton().IsEnabled(false);
        StatusText().Text(L"Extracting…");
        OpenFolderLink().Visibility(Visibility::Collapsed);

        pdfsplit::SplitResult result;
        co_await winrt::resume_background();
        try
        {
            result = pdfsplit::SplitPdf(
                source, groups,
                merge ? pdfsplit::SplitMode::SingleFile
                      : pdfsplit::SplitMode::SeparateFiles,
                outDir);
        }
        catch (std::exception const& e)
        {
            result.error = e.what();
        }
        co_await winrt::resume_foreground(DispatcherQueue());

        if (result.ok())
        {
            m_lastOutputDir = outDir;
            StatusText().Text(L"Created " + std::to_wstring(result.createdFiles.size()) +
                              L" file(s) in OutputPdfs");
            OpenFolderLink().Visibility(Visibility::Visible);
        }
        else
        {
            StatusText().Text(winrt::to_hstring(result.error));
            if (!result.createdFiles.empty())
            {
                // Partial extraction: some files exist — let the user get at them.
                m_lastOutputDir = outDir;
                OpenFolderLink().Visibility(Visibility::Visible);
            }
        }
        // Re-validate instead of blindly re-enabling: the range text and mode
        // stayed editable while the background split ran.
        UpdateHighlights();
        }
        catch (winrt::hresult_error const& e)
        {
            StatusText().Text(e.message());
            UpdateHighlights();
        }
    }

    void MainWindow::OnOpenFolderClicked(
        Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_lastOutputDir.empty())
            ShellExecuteW(nullptr, L"open", m_lastOutputDir.c_str(), nullptr, nullptr,
                          SW_SHOWNORMAL);
    }
```

- [ ] **Step 2: Build and verify the full flow manually**

Run: `msbuild gui\PdfSplitterApp.vcxproj /p:Configuration=Debug /p:Platform=x64`, launch, then walk through:

1. Open `samples\tracemonkey.pdf` → thumbnails appear, Extract disabled.
2. Type `1-3, 7` → pages 1, 2, 3, 7 get a blue border; Extract enables.
3. Type `1-99` → inline "out of range" message names 14 pages; Extract disables; no highlight.
4. Fix to `1-3, 7`, keep "Separate file per group", click Extract → status "Created 2 file(s) in OutputPdfs"; "Open output folder" link opens `samples\OutputPdfs` in Explorer containing `tracemonkey_p1-3.pdf` and `tracemonkey_p7.pdf`.
5. Verify counts with the CLI: `build\bin\Debug\pdfsplit.exe samples\OutputPdfs\tracemonkey_p1-3.pdf` → `3 pages`.
6. Select "One combined file", Extract again → `tracemonkey_extracted.pdf` (4 pages via CLI).
7. Extract once more in separate mode → files get `_2` suffixes.
8. Delete `samples\OutputPdfs` afterwards.

- [ ] **Step 3: Commit**

```bash
git add gui/MainWindow.xaml.cpp
git commit -m "feat: live range highlighting and extraction"
```

---

### Task 10: Final verification and docs sync

**Files:**
- Modify: `CLAUDE.md` (only if reality drifted from it — build commands, paths, versions)

- [ ] **Step 1: Full test run**

Run: `cmake --build build --config Debug` then `build\bin\Debug\tests.exe`
Expected: all PASS.

- [ ] **Step 2: CLI smoke over every sample**

Run `build\bin\Debug\pdfsplit.exe samples\<each>.pdf` for all four samples — each prints a positive page count. Extract `--pages "1"` from each into `%TEMP%\pdfsplit_smoke` via `--out`, and confirm each output reports `1 pages`. Clean up `%TEMP%\pdfsplit_smoke`.

- [ ] **Step 3: GUI once-over**

Launch the GUI, open `samples\somatosensory.pdf`, extract `2-3`, confirm the output opens in a PDF viewer (Edge) and shows the expected two pages.

- [ ] **Step 4: Docs check**

Compare CLAUDE.md's build commands and layout section with reality; fix any drift. Verify `git status` shows no untracked files that should be committed (and no `third_party/`, `build/`, or `OutputPdfs/` tracked).

- [ ] **Step 5: Commit**

```bash
git add -A
git commit -m "chore: final verification pass"
```
