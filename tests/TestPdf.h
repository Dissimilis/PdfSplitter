#pragma once
#include <filesystem>

namespace testpdf {

// Creates a PDF with pageCount blank pages; page i (0-based) is (100+i) x 200 points,
// so tests can identify which source pages ended up in an output file by width.
void MakeTestPdf(const std::filesystem::path& path, int pageCount);

int GetPageCount(const std::filesystem::path& path);                    // -1 on failure
double GetPageWidth(const std::filesystem::path& path, int pageIndex);  // -1 on failure

}  // namespace testpdf
