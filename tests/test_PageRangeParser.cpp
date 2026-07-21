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

TEST_CASE("CRLF from pasted text is tolerated") {
    auto r = ParsePageRanges("1-3,\r\n7\r", 12);
    REQUIRE(r.ok());
    REQUIRE(r.groups == Groups{{1, 3}, {7, 7}});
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
