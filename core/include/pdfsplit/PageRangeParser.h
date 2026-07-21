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
