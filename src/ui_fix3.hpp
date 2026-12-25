#pragma once
// [fix3] Pure logic for the FIX3 round of the Linux browser (no GTK).
//
// Item 4: which tab was selected when the browser closed. It is kept as one extra line "sel <n>" at the END of the saved
// session file (open-tabs.txt). <n> is the position of the tab in the order the session is read back (pinned tabs first,
// see port_common.hpp load_open_session). Older builds read every line as an address and skip a line that is none, so a
// file with this line still loads there; a file without the line (every older file) still loads here and selects tab 1.
// Item 5: whether a page address is an offline reading copy (no history row for it).

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace horeyeus::fix3 {

constexpr size_t kSessionFileMaxBytes = 2u * 1024u * 1024u;  // 100 tabs of at most 4096 bytes fit well inside

// "sel 3\n"
inline std::string selected_line(size_t index) { return "sel " + std::to_string(index) + "\n"; }

// The selected position written in `text` (a whole session file), or nothing when there is no valid "sel <n>" line or it
// points past the `tab_count` tabs that were loaded. Only one to three plain digits are accepted; the first valid line wins.
inline std::optional<size_t> parse_selected(const std::string& text, size_t tab_count) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("sel ", 0) != 0) continue;
        const std::string digits = line.substr(4);
        if (digits.empty() || digits.size() > 3) continue;
        bool ok = true;
        for (char c : digits) if (c < '0' || c > '9') ok = false;
        if (!ok) continue;
        const size_t n = static_cast<size_t>(std::stoul(digits));
        if (n < tab_count) return n;
        return std::nullopt;
    }
    return std::nullopt;
}

// Position of the tab with this id in the session order (the ids of the tabs that are saved, in file order).
inline std::optional<size_t> selected_position(const std::vector<uint64_t>& order, uint64_t tab_id) {
    for (size_t i = 0; i < order.size(); ++i) if (order[i] == tab_id) return i;
    return std::nullopt;
}

// Adds the "sel" line to an existing session file. Nothing is created: when the file is not there (the setting is off, or
// there was nothing to keep) no selection is written either.
inline bool append_selected(const std::string& path, size_t index) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (!out) return false;
    out << selected_line(index);
    return static_cast<bool>(out);
}

// The selected position stored in a session file (capped read), see parse_selected.
inline std::optional<size_t> read_selected(const std::string& path, size_t tab_count) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string text(kSessionFileMaxBytes, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(in.gcount()));
    return parse_selected(text, tab_count);
}

// ==================== item 5: offline reading copies ====================
// Percent-decoding of a file URI path; nothing when an escape is malformed or decodes to a NUL byte.
inline std::optional<std::string> percent_decode(const std::string& in) {
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] != '%') { out.push_back(in[i]); continue; }
        if (i + 2 >= in.size()) return std::nullopt;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        const int h = hex(in[i + 1]), l = hex(in[i + 2]);
        if (h < 0 || l < 0) return std::nullopt;
        const int v = h * 16 + l;
        if (v == 0) return std::nullopt;
        out.push_back(static_cast<char>(v));
        i += 2;
    }
    return out;
}

// True when `uri` is a file:// address of something inside `offline_dir` (the profile's reading_offline folder): such
// a page is a saved copy the user opened, not a visit, so it is not written to the history. Dot segments are resolved
// first, so "reading_offline/../x" does not count; the folder itself does not count either.
inline bool is_offline_copy_uri(const std::string& uri, const std::string& offline_dir) {
    if (uri.rfind("file://", 0) != 0 || offline_dir.empty()) return false;
    std::string rest = uri.substr(7);
    if (rest.rfind("localhost/", 0) == 0) rest.erase(0, 9);
    const size_t cut = rest.find_first_of("?#");
    if (cut != std::string::npos) rest.erase(cut);
    if (rest.empty() || rest[0] != '/') return false;
    const auto decoded = percent_decode(rest);
    if (!decoded) return false;
    const std::string path = std::filesystem::path(*decoded).lexically_normal().generic_string();
    std::string dir = std::filesystem::path(offline_dir).lexically_normal().generic_string();
    while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
    if (dir.empty() || dir[0] != '/') return false;
    return path.size() > dir.size() + 1 && path.compare(0, dir.size(), dir) == 0 && path[dir.size()] == '/';
}

// ==================== item 2: tab group chip ====================
// The chip text: a collapsed group is marked with a small right-pointing triangle in front of its name, so a click that
// changes nothing else is still visible (a collapsed group keeps its first tab and the open tab on show, so with the open
// tab inside a two-tab group nothing disappears). An expanded group shows the plain name.
inline std::string chip_text(const std::string& label, bool collapsed) {
    return collapsed ? std::string("\xE2\x96\xB8 ") + label : label;
}

// ==================== item 8: the AI page opens by itself once per options revision ====================
// `needs_onboarding` is ai::needs_onboarding(ai_onboarded_version) (the page's own choices, left alone); `shown` is
// config ai_autoopen_shown, the revision for which the page was already opened at start-up ("" = never, anything that
// is not a number counts as never). The page opens by itself only while onboarding is pending AND this revision was not
// opened yet; the caller then stores `revision` in ai_autoopen_shown and saves.
inline bool ai_autoopen_due(bool needs_onboarding, const std::string& shown, int revision) {
    if (!needs_onboarding) return false;
    int seen = 0;
    if (!shown.empty() && shown.size() <= 9) {
        bool ok = true;
        for (char c : shown) if (c < '0' || c > '9') ok = false;
        if (ok) seen = std::stoi(shown);
    }
    return seen < revision;
}

}  // namespace horeyeus::fix3
