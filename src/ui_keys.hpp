// Pure logic for the address-bar, keyboard, find-bar and share wiring in browser_ui.cpp (no GTK, unit-tested in
// tests/test_logic_b.inc).
#pragma once

#include "find_options.hpp"

#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace horeyeus {

// [keys] find bar: the count label. `counted` is false from the moment a search is started until WebKit reports the
// number of matches ("found-text" / "counted-matches" / "failed-to-find-text"); the label stays empty meanwhile instead of
// claiming "No matches" for a page that has not been counted yet.
inline std::string find_label_text(bool counted, unsigned current, unsigned total) {
    if (!counted) return "";
    return find_count_label(current, total);
}

// [keys] find bar: the 1-based match index after Next / Previous, wrapping around. total 0 keeps the index at 0.
inline unsigned find_step_index(unsigned current, unsigned total, bool forward) {
    if (total == 0) return 0;
    if (forward) return current >= total ? 1 : current + 1;
    return current <= 1 ? total : current - 1;
}

// [keys] find bar: the match count WebKit reports (guint; G_MAXUINT = "more than the maximum / unknown") turned into a
// usable total. Returns false when the count is unknown and the previous total should stay.
inline bool find_total_from_webkit(unsigned reported, unsigned* total) {
    if (reported == 0xFFFFFFFFu) return false;
    *total = reported;
    return true;
}

// [keys] B40: Ctrl+Enter in the address bar. A single word of letters, digits and hyphens ("example") becomes
// "https://www.example.com"; anything with a dot, a space or another character is left alone (returns ""). A word may
// not start or end with a hyphen and is at most 63 characters (one DNS label). The host is lower-cased.
inline std::string complete_dotcom(const std::string& typed) {
    size_t b = 0, e = typed.size();
    while (b < e && std::isspace(static_cast<unsigned char>(typed[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(typed[e - 1]))) --e;
    if (b == e || e - b > 63) return "";
    std::string word;
    for (size_t i = b; i < e; ++i) {
        const unsigned char c = static_cast<unsigned char>(typed[i]);
        if (!(std::isalnum(c) && c < 0x80) && c != '-') return "";
        word += static_cast<char>(std::tolower(c));
    }
    if (word.front() == '-' || word.back() == '-') return "";
    return "https://www." + word + ".com";
}

// [keys] B61: Ctrl+mouse wheel zoom. `acc` collects smooth-scroll deltas (down = positive, as GDK reports them); every
// whole 1.0 is one 10% step. Returns the steps to zoom: positive = zoom in (wheel up, negative delta), negative = out.
// Tiny deltas of touchpads therefore add up instead of firing a step per event; a direction change drops the remainder.
inline int wheel_zoom_steps(double* acc, double delta_y) {
    if ((*acc > 0 && delta_y < 0) || (*acc < 0 && delta_y > 0)) *acc = 0;
    *acc += delta_y;
    int steps = 0;
    while (*acc >= 1.0) { --steps; *acc -= 1.0; }
    while (*acc <= -1.0) { ++steps; *acc += 1.0; }
    if (steps > 5) steps = 5;
    if (steps < -5) steps = -5;
    return steps;
}

// [keys] A95: "[title](url)" for a Markdown link. In the title `[`, `]`, `(`, `)` and the backslash get a backslash,
// control characters become a space, and an empty title falls back to the address. In the address a space, `(`, `)`,
// `<`, `>` and control characters are percent-encoded so the link cannot end early.
inline std::string markdown_link(const std::string& title, const std::string& url) {
    std::string t;
    for (const unsigned char c : title) {
        if (c < 0x20 || c == 0x7f) { if (!t.empty() && t.back() != ' ') t += ' '; continue; }
        if (c == '[' || c == ']' || c == '(' || c == ')' || c == '\\') t += '\\';
        t += static_cast<char>(c);
    }
    while (!t.empty() && t.back() == ' ') t.pop_back();
    std::string u;
    static const char* hex = "0123456789ABCDEF";
    for (const unsigned char c : url) {
        if (c <= 0x20 || c == 0x7f || c == '(' || c == ')' || c == '<' || c == '>') { u += '%'; u += hex[c >> 4]; u += hex[c & 15]; }
        else u += static_cast<char>(c);
    }
    if (t.empty()) {
        for (const unsigned char c : url) {
            if (c < 0x20 || c == 0x7f) continue;
            if (c == '[' || c == ']' || c == '(' || c == ')' || c == '\\') t += '\\';
            t += static_cast<char>(c);
        }
    }
    return "[" + t + "](" + u + ")";
}

// [keys] B60: text of the zoom chip in the address bar: "" while the zoom is the default (chip hidden), else "125%".
inline std::string zoom_chip_text(double zoom, double default_zoom) {
    if (std::fabs(zoom - default_zoom) < 0.005) return "";
    return std::to_string(static_cast<int>(std::lround(zoom * 100.0))) + "%";
}

// [keys] A31: the address of a hovered link as plain label text. The address comes from the page and is untrusted:
// invalid UTF-8, control characters and text-direction / zero-width format characters are dropped (they could hide or
// reorder what the user reads), and anything longer than max_chars characters is cut in the middle with an ellipsis so
// both the start (host) and the end stay visible. A huge address is reduced to its two ends first.
inline std::string link_hover_text(std::string url, size_t max_chars = 100) {
    if (url.size() > 8192) url = url.substr(0, 4096) + url.substr(url.size() - 4096);
    std::vector<std::string> chars;
    for (size_t i = 0; i < url.size();) {
        const unsigned char c = static_cast<unsigned char>(url[i]);
        size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        if (len == 0 || i + len > url.size()) { ++i; continue; }
        unsigned cp = len == 1 ? c : len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
        bool ok = true;
        for (size_t k = 1; k < len; ++k) {
            const unsigned char cc = static_cast<unsigned char>(url[i + k]);
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if (!ok || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) { ++i; continue; }
        const bool drop = cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) ||
                          (cp >= 0x2060 && cp <= 0x2064) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0xFEFF || cp == 0x2028 || cp == 0x2029;
        if (!drop) chars.push_back(url.substr(i, len));
        i += len;
    }
    if (max_chars < 3) max_chars = 3;
    std::string out;
    if (chars.size() <= max_chars) {
        for (const auto& ch : chars) out += ch;
        return out;
    }
    const size_t keep = max_chars - 1, head = (keep + 1) / 2, tail = keep / 2;
    for (size_t i = 0; i < head; ++i) out += chars[i];
    out += "\xE2\x80\xA6";
    for (size_t i = chars.size() - tail; i < chars.size(); ++i) out += chars[i];
    return out;
}

}  // namespace horeyeus
