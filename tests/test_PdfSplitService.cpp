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

TEST_CASE("SplitPdf rejects invalid ranges without touching disk") {
    const auto dir = FreshDir("invalidrange");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 3);
    const auto out = dir / "OutputPdfs";

    CHECK_FALSE(SplitPdf(pdf, {{0, 1}}, SplitMode::SeparateFiles, out).ok());
    CHECK_FALSE(SplitPdf(pdf, {{3, 2}}, SplitMode::SeparateFiles, out).ok());
    CHECK_FALSE(SplitPdf(pdf, {{1, 99}}, SplitMode::SeparateFiles, out).ok());
    CHECK_FALSE(fs::exists(out));
}

TEST_CASE("GetPdfPageCount clears a stale error from the caller") {
    const auto dir = FreshDir("staleerr");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 2);

    std::string err = "leftover from a previous failure";
    CHECK(GetPdfPageCount(pdf, err) == 2);
    CHECK(err.empty());
}

TEST_CASE("SplitPdf with no groups is an error") {
    const auto dir = FreshDir("nogroups");
    const auto pdf = dir / "src.pdf";
    testpdf::MakeTestPdf(pdf, 3);

    const auto res = SplitPdf(pdf, {}, SplitMode::SeparateFiles, dir / "out");
    CHECK_FALSE(res.ok());
}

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
    const auto pdf = dir / L"ąžuolas.pdf";  // needs the /utf-8 compile flag
    testpdf::MakeTestPdf(pdf, 2);
    const auto out = dir / "OutputPdfs";

    const auto res = SplitPdf(pdf, {{1, 1}}, SplitMode::SeparateFiles, out);

    REQUIRE(res.ok());
    REQUIRE(res.createdFiles == std::vector<fs::path>{out / L"ąžuolas_p1.pdf"});
}
