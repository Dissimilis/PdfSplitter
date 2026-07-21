#include <pdfsplit/PageRangeParser.h>
#include <pdfsplit/PdfSplitService.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace pdfsplit;

namespace {

// Core error strings and output paths are UTF-8; print them as-is on a UTF-8
// console instead of mixing wcout (whose codepage conversion garbles them).
std::string PathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

int Usage() {
    std::cout << R"(Usage: pdfsplit <input.pdf> [options]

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
    ::SetConsoleOutputCP(CP_UTF8);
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
    for (const auto& f : res.createdFiles) std::cout << PathToUtf8(f) << "\n";
    return 0;
}
