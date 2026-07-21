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
