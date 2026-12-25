// Windows port of the Linux 2.7.0 "part 3" features (page-message handlers, load hooks, built-in pages).
// This header holds the includes and the pure (no Win32, no WebView2) helpers; the member functions live in
// port_win_part3.inc, which browser_ui_windows.cpp includes inside BrowserApp::Impl.
// Everything here is in namespace horeyeus::p3win so it cannot clash with names the other parts add to the port file.
#pragma once

// tools_pages.hpp (shared header) calls the POSIX gmtime_r, which MSVC does not have: map it to gmtime_s here, before that
// header is read. (A real fix belongs in tools_pages.hpp; see the report.)
#if defined(_WIN32) && !defined(gmtime_r)
#include <time.h>
#define gmtime_r(timer, result) (gmtime_s((result), (timer)) == 0 ? (result) : nullptr)
#endif

#include <algorithm>
#include <cstdio>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai_notes_board.hpp"
#include "bookmarks.hpp"
#include "builtin_extra_pages.hpp"
#include "closed_tabs_store.hpp"
#include "content_scripts.hpp"
#include "data_import.hpp"
#include "extensions_manager.hpp"
#include "keybinds.hpp"
#include "navigation.hpp"
#include "passkeys.hpp"
#include "password_gen.hpp"
#include "privacy_manager.hpp"
#include "reading_list.hpp"
#include "search_keywords.hpp"
#include "sessions_store.hpp"
#include "site_prefs.hpp"
#include "tools_pages.hpp"
#include "ui_data.hpp"
#include "ui_fix.hpp"
#include "ui_fix3.hpp"
#include "ui_fix4.hpp"
#include "ui_gaps.hpp"
#include "ui_life.hpp"
#include "ui_save.hpp"
#include "ui_sugg.hpp"
#include "web_suggest.hpp"

namespace horeyeus {
namespace p3win {

inline bool is_web_uri(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
}

// The string members of a flat JSON object ({"a":"b"}); false for anything else (other value types, too deep, too long).
inline bool json_string_members(const std::string& payload, std::map<std::string, std::string>& out) {
    passkeys::Json j;
    if (payload.size() > 4096 || !passkeys::json_parse(payload, j, 4) || !j.is_object()) return false;
    for (const auto& m : j.members) {
        if (!m.second.is_string()) return false;
        out[m.first] = m.second.string;
    }
    return true;
}

// One string field of a JSON object text, found by key ("" when missing).
inline std::string json_str_field(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string val;
    while (i < json.size()) {
        const char ch = json[i++];
        if (ch == '\\' && i < json.size()) {
            const char esc = json[i++];
            if (esc == 'n') val.push_back('\n');
            else if (esc == 'r') val.push_back('\r');
            else if (esc == 't') val.push_back('\t');
            else val.push_back(esc);
        } else if (ch == '"') {
            return val;
        } else {
            val.push_back(ch);
        }
    }
    return {};
}

inline int json_int_field(const std::string& json, const std::string& key, int fallback = 0) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return fallback;
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return fallback;
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    size_t j = i;
    if (j < json.size() && (json[j] == '-' || json[j] == '+')) ++j;
    while (j < json.size() && std::isdigit(static_cast<unsigned char>(json[j]))) ++j;
    if (j == i || j - i > 9) return fallback;
    try { return std::stoi(json.substr(i, j - i)); } catch (...) { return fallback; }
}

inline std::string trim_ws(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return std::string();
    return s.substr(a, s.find_last_not_of(" \t\r\n\f\v") - a + 1);
}

// Adds one style sheet to the page (an adopted sheet is not stopped by the page's own policy). Used for hidden elements.
inline std::string site_css_js(const std::string& css) {
    return "(function(){try{var D=document,css=" + content_scripts_detail::js_literal(css) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);}catch(_){}})()";
}

// Forced dark mode: the browser decides per page (guard script) and then adds or removes one style sheet.
inline std::string force_dark_apply_js() {
    return "(function(){try{var D=document;if(window.__horeyeusFD)return;var css=" +
           content_scripts_detail::js_literal(force_dark_css()) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);window.__horeyeusFD=sh;return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);window.__horeyeusFD=s;}catch(_){}})()";
}
inline std::string force_dark_remove_js() {
    return "(function(){try{var h=window.__horeyeusFD;if(!h)return;"
           "if(typeof CSSStyleSheet!=='undefined'&&h instanceof CSSStyleSheet){document.adoptedStyleSheets=document.adoptedStyleSheets.filter(function(x){return x!==h;});}"
           "else if(h.parentNode){h.parentNode.removeChild(h);}window.__horeyeusFD=null;}catch(_){}})()";
}

// Named sessions live in <data_root>/sessions. Only ordinary web tabs are saved.
inline std::string sessions_dir() { return (std::filesystem::path(UserConfig::data_root_dir()) / "sessions").string(); }
inline bool session_url_ok(const std::string& u) {
    return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0);
}

// Cookie manager. The site key of a cookie is its domain without leading dots and "www.", lower-case.
inline std::string cookie_site_key(const std::string& domain) {
    std::string d = domain;
    while (!d.empty() && d.front() == '.') d.erase(d.begin());
    for (auto& ch : d) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (d.rfind("www.", 0) == 0) d.erase(0, 4);
    return d;
}
inline bool cookie_domain_under(const std::string& key, const std::string& site) {
    return key == site || (key.size() > site.size() && key.compare(key.size() - site.size(), site.size(), site) == 0 &&
                           key[key.size() - site.size() - 1] == '.');
}

// A Windows path ("C:/dir/a b.mhtml", forward slashes, UTF-8) as a file:// address.
inline std::string file_uri_from_generic_path(const std::string& generic) {
    std::string out = "file://";
    if (generic.empty() || generic[0] != '/') out += "/";  // C:/x -> file:///C:/x
    for (unsigned char c : generic) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

// The y of {"y":123} from a scroll-pos: message, clamped; false when there is none.
inline bool parse_scroll_y(const std::string& body, int& y_out) {
    const size_t k = body.find("\"y\"");
    if (k == std::string::npos) return false;
    size_t q = body.find(':', k + 3);
    if (q == std::string::npos) return false;
    ++q;
    while (q < body.size() && (body[q] == ' ' || body[q] == '\t')) ++q;
    long long y = 0;
    size_t digits = 0;
    for (; q < body.size() && body[q] >= '0' && body[q] <= '9' && digits < 12; ++q, ++digits) y = y * 10 + (body[q] - '0');
    if (digits == 0) return false;
    y_out = static_cast<int>(std::clamp<long long>(y, 0, 10000000));
    return true;
}

// The address profile for config.autofill_profile, built from the fields the passwords page sent. "" = nothing kept.
inline std::string clean_autofill_json(std::map<std::string, std::string>& f, size_t& kept) {
    std::string json = "{";
    kept = 0;
    for (const char* key : {"name", "email", "phone", "street", "city", "postcode", "country"}) {
        auto it = f.find(key);
        if (it == f.end()) continue;
        std::string clean;
        for (unsigned char ch : it->second) if (ch >= 0x20 && ch != 0x7F) clean.push_back(static_cast<char>(ch));
        clean = trim_ws(clean);
        if (clean.size() > 200) {
            clean.resize(200);
            while (!clean.empty() && (static_cast<unsigned char>(clean.back()) & 0xC0) == 0x80) clean.pop_back();
        }
        if (clean.empty()) continue;
        json += std::string(kept ? "," : "") + "\"" + key + "\":" + content_scripts_detail::js_literal(clean);
        ++kept;
    }
    json += "}";
    if (!kept) json.clear();
    return json;
}

// A download file that must never be started from the downloads page (programs and scripts).
inline bool risky_download_extension(std::string ext) {
    for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    static const char* const kRisky[] = {".exe", ".bat", ".cmd", ".com", ".scr", ".ps1", ".msi", ".vbs", ".js", ".jse", ".wsf",
                                         ".lnk", ".reg", ".hta", ".jar", ".cpl", ".sh", ".run", ".bin", ".appimage", ".desktop", ".command"};
    for (const char* r : kRisky) if (ext == r) return true;
    return false;
}

// The rows of the shortcuts help page: [{"action":label,"keys":[...]}].
template <class Keymap>
inline std::string shortcuts_rows_json(const Keymap& km) {
    auto q = [](const std::string& v) {
        std::string o = "\"";
        for (const char ch : v) {
            if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
            else if (static_cast<unsigned char>(ch) < 0x20) o += ' ';
            else o += ch;
        }
        return o + "\"";
    };
    std::string rows = "[";
    bool first = true;
    for (const auto& a : keybinds::actions()) {
        if (!first) rows += ",";
        first = false;
        rows += "{\"action\":" + q(a.label) + ",\"keys\":[";
        bool fk = true;
        for (const auto& c : km.combos(a.id)) {
            if (!fk) rows += ",";
            fk = false;
            rows += q(keybinds::display(c));
        }
        rows += "]}";
    }
    rows += "]";
    return rows;
}

// Per-tab state of this part (kept beside WinTab, keyed by WinTab::id).
struct TabExtra {
    std::map<std::string, int> scroll;  // page address -> last scroll y (memory only)
    bool back_forward = false;          // the navigation now running is a back / forward step
    int64_t last_pw_ms = 0;             // last password offer (rate limit)
    int64_t picker_until_ms = 0;        // the element picker may answer until then (0 = not running)
    std::string last_site_zoom_url;     // address the per-site zoom was last applied for
};

// Page titles remembered for the history page (memory only).
inline ui_fix4::HistoryTitles g_history_titles;

}  // namespace p3win
}  // namespace horeyeus
