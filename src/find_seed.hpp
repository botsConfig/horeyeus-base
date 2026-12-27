#pragma once
// PEROW find bar (by roman a. s. arco): the words selected on the page become the search text, and "Find next" /
// "Find previous" decide what to do. Pure logic, no GTK; the wiring is in browser_ui.cpp.

#include <cstddef>
#include <cstdint>
#include <string>

namespace horeyeus::find_seed {

constexpr size_t kMaxSeedChars = 100;

// Reads the UTF-8 character at s[i] into cp and returns its length in bytes, 0 when the bytes there are not valid UTF-8.
inline size_t decode_utf8(const std::string& s, size_t i, uint32_t& cp) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    size_t n = 0;
    uint32_t min = 0;
    if (c < 0x80) { cp = c; return 1; }
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1Fu; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0Fu; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07u; min = 0x10000; }
    else return 0;
    if (n > s.size() - i) return 0;
    for (size_t k = 1; k < n; ++k) {
        const unsigned char t = static_cast<unsigned char>(s[i + k]);
        if ((t & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (t & 0x3Fu);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return n;
}

inline bool is_line_break(uint32_t cp) {
    return (cp >= 0x0A && cp <= 0x0D) || cp == 0x85 || cp == 0x2028 || cp == 0x2029;
}

// Cut from both ends of a selection: white space, line ends, no-break spaces, zero-width and direction marks.
inline bool is_cut_at_ends(uint32_t cp) {
    return cp == 0x20 || cp == 0x09 || is_line_break(cp) || cp == 0xA0 || cp == 0x1680 || cp == 0x061C || cp == 0x3000 ||
           cp == 0xFEFF || (cp >= 0x2000 && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202F) || cp == 0x205F || cp == 0x2060 ||
           (cp >= 0x2066 && cp <= 0x2069);
}

// The search text for a selection (untrusted page text), or "" when it cannot be used: it has to be one line of
// 1 to 100 characters (not bytes) of valid UTF-8 after the ends are cut.
inline std::string seed_from_selection(const std::string& raw) {
    size_t begin = std::string::npos, end = 0;
    uint32_t cp = 0;
    for (size_t i = 0; i < raw.size();) {
        const size_t n = decode_utf8(raw, i, cp);
        if (n == 0) return "";
        if (!is_cut_at_ends(cp)) {
            if (begin == std::string::npos) begin = i;
            end = i + n;
        }
        i += n;
    }
    if (begin == std::string::npos) return "";
    size_t chars = 0;
    for (size_t i = begin; i < end; ++chars) {
        i += decode_utf8(raw, i, cp);
        const bool control = (cp < 0x20 && cp != 0x09) || (cp >= 0x7F && cp <= 0x9F);
        if (control || is_line_break(cp) || chars >= kMaxSeedChars) return "";
    }
    return raw.substr(begin, end - begin);
}

// Whether two search texts find the same matches. Without match case only ASCII letters are folded here.
inline bool same_search(const std::string& a, const std::string& b, bool match_case) {
    if (a.size() != b.size()) return false;
    auto fold = [match_case](char c) { return !match_case && c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    for (size_t i = 0; i < a.size(); ++i)
        if (fold(a[i]) != fold(b[i])) return false;
    return true;
}

// The label of a search that began from a selection: only the number, the current match is not known then.
inline std::string count_only_text(bool counted, unsigned total) {
    if (!counted) return "";
    if (total == 0) return "No matches";
    return std::to_string(total) + (total == 1 ? " match" : " matches");
}

enum class Step { OpenBar, Next, Previous };

// What "find_next" / "find_prev" do; has_text = the find field is not empty.
inline Step step_for(const std::string& action, bool has_text) {
    if (has_text && action == "find_next") return Step::Next;
    if (has_text && action == "find_prev") return Step::Previous;
    return Step::OpenBar;
}

}  // namespace horeyeus::find_seed
