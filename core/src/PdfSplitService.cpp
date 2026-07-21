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

// Closes a PDFium document even when an exception unwinds past it.
struct ScopedDocument {
    FPDF_DOCUMENT doc = nullptr;
    ~ScopedDocument() {
        if (doc) FPDF_CloseDocument(doc);
    }
    explicit operator bool() const { return doc != nullptr; }
};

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
    ScopedDocument dest{FPDF_CreateNewDocument()};
    if (!dest) {
        error = "Failed to create output document.";
        return false;
    }
    if (!FPDF_ImportPages(dest.doc, source, pageRange.c_str(), 0)) {
        error = "Failed to extract pages " + pageRange + " from the source PDF.";
        return false;
    }
    FileWriter writer(outFile);
    bool ok = writer.stream && FPDF_SaveAsCopy(dest.doc, &writer, FPDF_NO_INCREMENTAL);
    writer.stream.flush();          // surface buffered-write failures (disk full etc.)
    ok = ok && writer.stream.good();
    if (!ok) {
        error = "Failed to write " + PathToUtf8(outFile);
        std::error_code ec;
        std::filesystem::remove(outFile, ec);
    }
    return ok;
}

}  // namespace

void EnsurePdfiumInitialized() {
    static std::once_flag once;
    std::call_once(once, [] { FPDF_InitLibrary(); });
}

std::mutex& PdfiumMutex() {
    static std::mutex m;
    return m;
}

int GetPdfPageCount(const std::filesystem::path& pdf, std::string& error) {
    EnsurePdfiumInitialized();
    error.clear();
    const auto bytes = ReadFileBytes(pdf, error);
    if (!error.empty()) return -1;
    const std::lock_guard lock(PdfiumMutex());
    ScopedDocument doc{FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr)};
    if (!doc) {
        error = LoadErrorText();
        return -1;
    }
    return FPDF_GetPageCount(doc.doc);
}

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
    const std::lock_guard lock(PdfiumMutex());
    ScopedDocument source{FPDF_LoadMemDocument64(bytes.data(), bytes.size(), nullptr)};
    if (!source) {
        result.error = LoadErrorText();
        return result;
    }

    // Don't trust callers to have run the parser: reject invalid ranges here too.
    const int pageCount = FPDF_GetPageCount(source.doc);
    for (const auto& g : groups) {
        if (g.first < 1 || g.last < g.first || g.last > pageCount) {
            result.error = "Invalid page range " + GroupToRangeString(g) +
                           " (document has " + std::to_string(pageCount) + " pages)";
            return result;
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    if (ec) {
        result.error = "Cannot create output folder: " + PathToUtf8(outputDir);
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
        if (SavePages(source.doc, ranges, outFile, result.error))
            result.createdFiles.push_back(outFile);
    } else {
        for (const auto& g : groups) {
            const auto outFile =
                UniqueOutputPath(outputDir, stem + Widen(GroupFileSuffix(g)));
            if (!SavePages(source.doc, GroupToRangeString(g), outFile, result.error))
                break;
            result.createdFiles.push_back(outFile);
        }
    }

    // Don't hide a partial extraction: earlier groups' files stay on disk by design.
    if (!result.error.empty() && !result.createdFiles.empty())
        result.error += " (" + std::to_string(result.createdFiles.size()) +
                        " file(s) were already written before the failure)";

    return result;
}

}  // namespace pdfsplit
