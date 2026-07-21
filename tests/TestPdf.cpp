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
