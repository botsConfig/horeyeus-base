#pragma once

// Find-in-page options: pure logic, no GTK. The wiring in browser_ui.cpp passes
// webkit_find_flags() to webkit_find_controller_search() and, for whole-word mode,
// runs is_whole_word_match() as a post-filter on the matches.

#include <cstddef>
#include <cstdint>
#include <string>

namespace horeyeus {

struct FindOptions {
    bool match_case = false;
    bool whole_word = false;
    bool backwards = false;
};

// WebKitFindOptions bit values (src/gtk_webkit_abi.hpp declares only the two it uses;
// these are the values from WebKitGTK's webkit-find-controller.h).
// WebKit has AT_WORD_STARTS (1 << 1) but no whole-word flag: AT_WORD_STARTS only checks
// the start of the match, so whole_word is not mapped to any bit and the caller must
// filter with is_whole_word_match().
constexpr uint32_t kFindCaseInsensitive = 1u << 0;
constexpr uint32_t kFindAtWordStarts = 1u << 1;
constexpr uint32_t kFindBackwards = 1u << 3;
constexpr uint32_t kFindWrapAround = 1u << 4;

inline uint32_t webkit_find_flags(const FindOptions& o) {
    uint32_t f = kFindWrapAround;
    if (!o.match_case) f |= kFindCaseInsensitive;
    if (o.backwards) f |= kFindBackwards;
    return f;
}

// A byte that counts as part of a word: ASCII letters, digits, '_', and any byte of a
// multi-byte UTF-8 sequence (non-ASCII letters are treated as word characters).
inline bool is_word_byte(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || c >= 0x80;
}

// True when the match text[pos, pos+len) is not glued to a word character on either
// side. An out-of-range or empty match is never a whole-word match.
inline bool is_whole_word_match(const std::string& text, size_t pos, size_t len) {
    if (len == 0 || pos > text.size() || len > text.size() - pos) return false;
    if (pos > 0 && is_word_byte(static_cast<unsigned char>(text[pos - 1]))) return false;
    size_t end = pos + len;
    if (end < text.size() && is_word_byte(static_cast<unsigned char>(text[end]))) return false;
    return true;
}

// "3 of 12", or "No matches" when total is 0. current is 1-based; it is clamped to
// 1..total so the label never reads "0 of 5" or "7 of 5".
inline std::string find_count_label(unsigned current, unsigned total) {
    if (total == 0) return "No matches";
    if (current < 1) current = 1;
    if (current > total) current = total;
    return std::to_string(current) + " of " + std::to_string(total);
}

}  // namespace horeyeus
