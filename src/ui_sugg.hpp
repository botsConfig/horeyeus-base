// [sugg] Pure logic behind the address-bar wiring: inline completion safety rules, "Switch to tab" rows,
// the intranet hint and the Unicode-safe download name. No GTK calls: everything here is unit-tested
// (tests/test_tools.inc), and src/browser_ui.cpp only feeds it the widget state.
#pragma once

#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "config.hpp"
#include "history_suggest.hpp"
#include "navigation.hpp"
#include "port_common.hpp"

namespace horeyeus {

// ==================== B93: INLINE COMPLETION RULES ====================
// Number of UTF-8 code points in `s` (continuation bytes are not counted).
inline size_t sugg_codepoints(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
    return n;
}

// True when `now` is `prev` with exactly ONE character typed at the end. A paste (more than one character), a
// deletion, a replacement or an edit in the middle is not "typing", and never starts a completion. When the user
// types over a selected completion, GTK first deletes the selection (a shorter text) and then inserts the
// character (one appended character), so typing on replaces the completion and then completes again.
inline bool sugg_is_typing_append(const std::string& prev, const std::string& now) {
    if (now.size() <= prev.size() || now.compare(0, prev.size(), prev) != 0) return false;
    return sugg_codepoints(now.substr(prev.size())) == 1;
}

// The part of the completion that must be added after what the user typed ("" = nothing to add). The typed
// letters are kept exactly as typed (case included); the completion has to extend them and may not equal them.
inline std::string sugg_completion_tail(const std::string& typed, const std::string& completion) {
    if (completion.size() <= typed.size()) return {};
    for (size_t i = 0; i < typed.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(typed[i])) != std::tolower(static_cast<unsigned char>(completion[i]))) return {};
    }
    return completion.substr(typed.size());
}

// Visits per address from the plain history list (one entry per visit), in first-seen order, for inline_completion.
inline std::vector<std::pair<std::string, int>> sugg_visit_counts(const std::vector<std::string>& history) {
    std::vector<std::pair<std::string, int>> out;
    std::unordered_map<std::string, size_t> at;
    for (const std::string& url : history) {
        if (url.empty()) continue;
        auto it = at.find(url);
        if (it == at.end()) { at.emplace(url, out.size()); out.emplace_back(url, 1); }
        else if (out[it->second].second < 1000000) ++out[it->second].second;
    }
    return out;
}

// The whole decision in one place. `prev` is the entry text before this change, `now` the text now; `tail` is what
// to append (empty = no completion). `private_tab` = the current tab is Tor or isolated, `whole_tor` = Tor mode for
// the whole browser. `cursor_at_end` and `has_selection` are the widget state at the time of the decision.
inline std::string sugg_inline_tail(const std::string& prev, const std::string& now, bool private_tab, bool whole_tor,
                                    bool cursor_at_end, bool has_selection,
                                    const std::vector<std::pair<std::string, int>>& visit_counts) {
    if (private_tab || whole_tor || !cursor_at_end || has_selection) return {};
    if (!sugg_is_typing_append(prev, now)) return {};
    const auto c = inline_completion(now, visit_counts);
    if (!c) return {};
    return sugg_completion_tail(now, *c);
}

// ==================== B63: "SWITCH TO TAB" ROWS ====================
// Rows that may be marked: only pages and bookmarks with a web address. `open_urls` must already leave out the
// current tab and every Tor or isolated tab (a private tab is never a target, and its address is never matched).
inline std::vector<bool> sugg_switch_rows(const std::vector<std::string>& values, const std::vector<bool>& eligible,
                                          const std::vector<std::string>& open_urls) {
    std::vector<bool> out(values.size(), false);
    if (open_urls.empty()) return out;
    const std::vector<bool> open = mark_open_tabs(values, open_urls);
    for (size_t i = 0; i < values.size(); ++i) out[i] = open[i] && i < eligible.size() && eligible[i];
    return out;
}

// ==================== B83: INTRANET HINT ====================
// "Did you mean http://<word>/ ?" is offered only after a single word was really sent to the search engine:
// `url` (what the address bar opened) must be exactly the search address of the trimmed word.
inline std::optional<std::string> sugg_intranet_offer(const std::string& raw_input, const std::string& url,
                                                      const std::string& search_url_of_word) {
    if (url.empty() || url != search_url_of_word) return std::nullopt;
    return intranet_candidate(raw_input);
}

inline std::string sugg_trim(const std::string& s) {
    const char* ws = " \t\r\n\f\v";
    const auto a = s.find_first_not_of(ws);
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

// ==================== B86: SEARCH LINK ON THE ERROR PAGE ====================
// The text typed in the address bar that led to `failed_url`: only when it is the address that typed text became
// (so a link clicked later never shows a search link), at most `max_age_s` seconds ago, trimmed and cut to 200 bytes.
inline std::string sugg_typed_for_error(const std::string& failed_url, const std::string& last_url, const std::string& last_typed,
                                        long long now_s, long long typed_at_s, long long max_age_s = 300) {
    auto bare = [](std::string u) { while (!u.empty() && u.back() == '/') u.pop_back(); return u; };  // WebKit may add a "/"
    if (failed_url.empty() || last_url.empty() || bare(failed_url) != bare(last_url) || now_s < typed_at_s || now_s - typed_at_s > max_age_s) return {};
    std::string t = sugg_trim(last_typed);
    if (t.size() > 200) {
        size_t cut = 200;
        while (cut > 0 && (static_cast<unsigned char>(t[cut]) & 0xC0) == 0x80) --cut;  // never inside a UTF-8 character
        t.resize(cut);
    }
    return t;
}

// ==================== B54: SAFE DOWNLOAD NAME ====================
// Free path in `dir` for a suggested download name. The name is made safe with port::sanitize_filename (keeps letters
// of other alphabets, blocks "../", reserved device names and control characters); then name-1.ext, name-2.ext ...
// when the file exists. Same collision rule as port::unique_download_path, which still drops non-ASCII letters.
inline std::filesystem::path sugg_safe_download_path(const std::filesystem::path& dir, const std::string& suggested) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string name = port::sanitize_filename(suggested.empty() ? "horeyeus-download.bin" : suggested);
    const size_t dot = name.find_last_of('.');
    const bool has_ext = dot != std::string::npos && dot > 0;
    const std::string stem = has_ext ? name.substr(0, dot) : name, ext = has_ext ? name.substr(dot) : "";
    std::filesystem::path dest = dir / UserConfig::path_from_utf8(name);
    for (int n = 1; n < 1000 && std::filesystem::exists(dest, ec); ++n) dest = dir / UserConfig::path_from_utf8(stem + "-" + std::to_string(n) + ext);
    return dest;
}

}  // namespace horeyeus
