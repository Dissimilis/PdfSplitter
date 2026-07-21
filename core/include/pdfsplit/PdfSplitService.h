#pragma once
#include "PageRangeParser.h"

#include <filesystem>
#include <mutex>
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

// PDFium is not thread-safe. GetPdfPageCount/SplitPdf lock this themselves;
// any other code calling PDFium directly (e.g. thumbnail rendering) must hold
// it for the whole open-use-close sequence.
std::mutex& PdfiumMutex();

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
