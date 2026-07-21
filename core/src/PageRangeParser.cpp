#include "pdfsplit/PageRangeParser.h"

#include <cctype>
#include <sstream>

namespace pdfsplit {
namespace {

std::string Trim(const std::string& s) {
    // \r\n show up in text pasted from emails/editors with CRLF wrapping.
    constexpr const char* kWhitespace = " \t\r\n";
    const size_t b = s.find_first_not_of(kWhitespace);
    if (b == std::string::npos) return "";
    const size_t e = s.find_last_not_of(kWhitespace);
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
