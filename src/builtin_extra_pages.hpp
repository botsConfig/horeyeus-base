#pragma once
// Extra built-in pages: downloads, history, account, passkeys and passwords, plus the saved-sites settings
// section and the Prowseir eye logo SVG. Same HTML on all ports.

#include "ai_tiers.hpp"
#include "config.hpp"
#include "data_import.hpp"
#include "horeyeus_logo_data.hpp"
#include "horeyeus_mark_data.hpp"
#include "page_art.hpp"
#include "extensions_manager.hpp"
#include "navigation.hpp"
#include "page_style.hpp"
#include "passkeys.hpp"
#include "privacy_manager.hpp"
#include "reading_list.hpp"
#include "site_modes.hpp"
#include "vault.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus {

// ==================== SHARED HELPERS AND LOGO ====================
inline std::string extra_html_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

inline std::string extra_json_string(const std::string& s);  // defined below, with the other page script helpers

// Brand mark drawn on built-in pages (start page header, Settings side header, Settings logo tiles). `logo` is one of
// UserConfig::brand_logos(): "classic" (purple square, yellow eye; also the answer for anything unknown), "eye" (black and
// gold eye and key on a white rounded square), "pirate" and "pirate_deluxe" (pirate octopus drawn on its own, no square).
// Only these in-page marks follow the setting: the window icon, tab icons and toolbar are not touched. Callers that pass only
// the size (macOS and Windows) keep getting the classic mark. All four share the class, the label and the 128 box.
inline std::string build_horeyeus_mark_svg(int size_px = 72, const std::string& logo = "classic") {
    const bool eye = logo == "eye";
    const char* art = logo == "pirate" ? kHoreyeusPirateMarkPngBase64 : logo == "pirate_deluxe" ? kHoreyeusPirateDeluxeMarkPngBase64 : nullptr;
    std::ostringstream s;
    if (eye || art) {
        s << "<svg class=\"hyu-mark\" xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 128 128\" "
          << "width=\"" << size_px << "\" height=\"" << size_px << "\" role=\"img\" aria-label=\"Prowseir eye mark\">";
        if (eye) {
            s << "<defs><clipPath id=\"hym-eye-clip\"><rect width=\"128\" height=\"128\" rx=\"28\"/></clipPath></defs>"
              << "<rect width=\"128\" height=\"128\" rx=\"28\" fill=\"#ffffff\"/>"
              << "<image width=\"128\" height=\"128\" clip-path=\"url(#hym-eye-clip)\" href=\"data:image/png;base64," << kHoreyeusEyeMarkPngBase64 << "\"/>";
        } else {
            s << "<image width=\"128\" height=\"128\" href=\"data:image/png;base64," << art << "\"/>";
        }
        s << "</svg>";
        return s.str();
    }
    s << "<svg class=\"hyu-mark\" xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 128 128\" "
      << "width=\"" << size_px << "\" height=\"" << size_px << "\" "
      << "role=\"img\" aria-label=\"Prowseir eye mark\">"
      << "<defs>"
      << "<linearGradient id=\"hym-bg\" x1=\"12\" y1=\"8\" x2=\"116\" y2=\"120\" gradientUnits=\"userSpaceOnUse\">"
      << "<stop offset=\"0%\" stop-color=\"#3b2069\"/><stop offset=\"55%\" stop-color=\"#271647\"/><stop offset=\"100%\" stop-color=\"#190e2f\"/></linearGradient>"
      << "<linearGradient id=\"hym-acc\" x1=\"22\" y1=\"36\" x2=\"106\" y2=\"98\" gradientUnits=\"userSpaceOnUse\">"
      << "<stop offset=\"0%\" stop-color=\"#fff48f\"/><stop offset=\"55%\" stop-color=\"#f2e75a\"/><stop offset=\"100%\" stop-color=\"#ffbe55\"/></linearGradient>"
      << "</defs>"
      << "<rect width=\"128\" height=\"128\" rx=\"32\" fill=\"url(#hym-bg)\"/>"
      << "<path d=\"M97 26l2.4 5.6 5.6 2.4-5.6 2.4-2.4 5.6-2.4-5.6-5.6-2.4 5.6-2.4Z\" fill=\"#fff38a\"/>"
      << "<circle cx=\"29\" cy=\"34\" r=\"2.6\" fill=\"#d3b2ff\" opacity=\"0.85\"/>"
      << "<path d=\"M22 62C33 44 48 35 64 35s31 9 42 27c-11 18-26 27-42 27S33 80 22 62Z\" fill=\"#1c1033\" fill-opacity=\"0.55\" stroke=\"url(#hym-acc)\" stroke-width=\"6.5\" stroke-linejoin=\"round\"/>"
      << "<circle cx=\"64\" cy=\"62\" r=\"13.5\" fill=\"url(#hym-acc)\"/>"
      << "<circle cx=\"64\" cy=\"62\" r=\"5.2\" fill=\"#28164a\"/>"
      << "<circle cx=\"68.5\" cy=\"57.5\" r=\"2.4\" fill=\"#fffbe0\"/>"
      << "<path d=\"M64 76v22m0-7h10\" stroke=\"url(#hym-acc)\" stroke-width=\"6.5\" stroke-linecap=\"round\"/></svg>";
    return s.str();
}

inline std::string build_extra_page_css(const ThemePalette& pal) {
    // Shared page stylesheet (page_style.hpp); only extra-page specifics live here.
    return page_base_css(pal);
}

// ==================== NOT YET ON THIS SYSTEM ====================
// Page for a feature this platform does not have yet (password manager, passkeys), instead of a silent start page.
inline std::string build_unavailable_page_html(const UserConfig& cfg, const std::string& feature, const std::string& why) {
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>" << extra_html_escape(feature) << " // Prowseir</title><style>" << build_extra_page_css(cfg.palette()) << "</style></head><body>"
        << "<main class=\"page\"><header class=\"page-head\"><div><h1>" << extra_html_escape(feature) << "</h1>"
        << "<p>Not available on this system yet.</p></div></header>"
        << "<div class=\"card\"><p>" << extra_html_escape(why) << "</p>"
        << "<div class=\"btn-row\"><a class=\"btn btn-primary\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a></div></div></main></body></html>";
    return out.str();
}

// ==================== LOAD ERROR PAGE ====================
// What went wrong, in plain words, with one hint on what to do. Mapped from the reason text the engine gives
// (the GLib / WebKit error message); pure, so every cause can be tested.
struct LoadErrorInfo {
    std::string cause;    // not-found | offline | refused | certificate | timeout | missing-page | other
    std::string art;      // page_art name
    std::string heading;  // the cause in plain words
    std::string text;     // one sentence of explanation
    std::string hint;     // one thing to try
};

inline LoadErrorInfo classify_load_error(const std::string& reason) {
    std::string low = reason;
    for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto has = [&low](const char* needle) { return low.find(needle) != std::string::npos; };
    LoadErrorInfo e;
    e.cause = "other";
    e.art = "error/server";
    e.heading = "This page did not load";
    e.text = "The site may be down or refusing connections.";
    e.hint = "Try again in a moment. If it keeps failing, check the address and your internet connection.";
    if (has("no such prowseir page")) {
        e.cause = "missing-page";
        e.art = "error/not-found";
        e.heading = "There is no such page";
        e.text = "Check the address, or go back to the start page.";
        e.hint = "Open the start page and use the menu to find what you were looking for.";
    } else if (has("timed out") || has("timeout")) {
        e.cause = "timeout";
        e.art = "error/timeout";
        e.heading = "The site took too long to answer";
        e.text = "It may be busy or down.";
        e.hint = "Try again in a moment.";
    } else if (has("certificate") || has("tls") || has("ssl")) {
        e.cause = "certificate";
        e.art = "error/certificate";
        e.heading = "This connection is not secure";
        e.text = "The site's certificate could not be checked, so the page was not opened.";
        e.hint = "Go back. If you trust the site, check that your computer's date and time are right.";
    } else if (has("resolve") || has("resolving") || has("not known") || has("unknown host") || has("name not found")) {
        e.cause = "not-found";
        e.art = "error/not-found";
        e.heading = "This site could not be found";
        e.text = "No server with this address exists, or the address is mistyped.";
        e.hint = "Check the address for typing mistakes.";
    } else if (has("unreachable") || has("no route") || has("offline") || has("network is down") || has("no internet")) {
        e.cause = "offline";
        e.art = "error/offline";
        e.heading = "You appear to be offline";
        e.text = "Prowseir could not reach the internet.";
        e.hint = "Check your internet connection or Wi-Fi, then try again.";
    } else if (has("refused") || has("reset") || has("could not connect")) {
        e.cause = "refused";
        e.art = "error/disconnected";
        e.heading = "The site refused the connection";
        e.text = "It may be down, or it may not accept connections right now.";
        e.hint = "Try again later. If it keeps happening, the site itself is probably down.";
    }
    return e;
}

// The layout rules shared by the load error page and the HTTP fallback page (the same classes, nothing new).
inline std::string load_error_page_css() {
    return ".err{min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:16px;padding:32px 16px;text-align:center}"
           ".err h1{font-size:24px;line-height:1.2}.err p{margin:0;max-width:56ch}.err .url{color:var(--muted);word-break:break-all;font-size:13px}"
           ".err .actions{justify-content:center}.err details{max-width:560px;font-size:13px;color:var(--muted)}.err summary{cursor:pointer}"
           ".err details p{margin-top:8px;word-break:break-word}";
}

// Shown in place of a page that failed to load (on_load_failed in browser_ui.cpp). The reason text picks the artwork and wording.
// typed_text / engine_name / search_url (all optional): what the user typed, the name of their search engine and the finished
// search address for it. With the "address not found" cause they add a "Search for ... with ..." link. search_url must be http(s).
inline std::string build_load_error_page_html(const UserConfig& cfg, const std::string& url, const std::string& reason,
                                              const std::string& typed_text = "", const std::string& engine_name = "",
                                              const std::string& search_url = "") {
    const auto pal = cfg.palette();
    const LoadErrorInfo err = classify_load_error(reason);
    const bool no_retry = err.cause == "missing-page";
    const bool cert = err.cause == "certificate";

    // Only real navigable schemes get a retry link; javascript: and data: never do. Missing pages never get one.
    const bool retry_ok = !no_retry && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 ||
                          url.rfind("file://", 0) == 0 || url.rfind("horeyeus://", 0) == 0);
    const std::string esc_url = extra_html_escape(url);
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Page did not load // Prowseir</title><style>" << build_extra_page_css(pal) << load_error_page_css()
        << "</style></head><body>"
        << "<main class=\"err\" data-cause=\"" << err.cause << "\">" << art::img(err.art, pal.is_light, 280, 168)
        << "<h1>" << err.heading << "</h1><p>" << err.text << "</p><p class=\"hint\">" << err.hint << "</p>"
        << "<p class=\"url\">" << esc_url << "</p>"
        << "<div class=\"actions\">";
    // Certificate problems: leaving is the safe action, so "Go back" comes first and is the highlighted one.
    if (cert)
        out << "<button type=\"button\" class=\"btn btn-primary\" id=\"err-back\" "
            << "onclick=\"if(history.length>1)history.back();else location.href='horeyeus://home/'\">Go back</button>";
    if (retry_ok) out << "<a class=\"" << (cert ? "btn" : "btn btn-primary") << "\" id=\"err-retry\" href=\"" << esc_url << "\">Try again</a>";
    out << "<a class=\"" << (no_retry ? "btn btn-primary" : "btn") << "\" href=\"horeyeus://home/\">Start page</a></div>";
    if (err.cause == "not-found" && !typed_text.empty() && (search_url.rfind("https://", 0) == 0 || search_url.rfind("http://", 0) == 0))
        out << "<p><a id=\"err-search\" href=\"" << extra_html_escape(search_url) << "\">Search for " << extra_html_escape(typed_text)
            << (engine_name.empty() ? std::string() : " with " + extra_html_escape(engine_name)) << "</a></p>";
    // Offline: say so and load the page again once, as soon as the system reports that the connection is back.
    if (err.cause == "offline" && retry_ok)
        out << "<p class=\"muted\" id=\"err-wait\" role=\"status\">Waiting for the connection\xE2\x80\xA6</p>"
            << "<script>window.addEventListener('online',function(){location.href=" << extra_json_string(url) << ";},{once:true});</script>";
    out
        << "<details><summary>Technical details</summary><p>" << extra_html_escape(reason) << "</p></details>"
        << "</main></body></html>";
    return out.str();
}

// Shown when an https:// address the browser chose by itself could not be reached and navigation.hpp's
// http_fallback_for() found an http:// address to offer. https_url = what was tried, http_url = the offer.
// "Go back" is the highlighted way out; "Continue to the insecure site" is a plain link, shown only for a real
// http:// address. Both addresses are shown as text and escaped.
inline std::string build_http_fallback_page_html(const UserConfig& cfg, const std::string& https_url, const std::string& http_url) {
    const auto pal = cfg.palette();
    const bool http_ok = http_url.size() > 7 && std::equal(http_url.begin(), http_url.begin() + 7, "http://");
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>No secure connection // Prowseir</title><style>" << build_extra_page_css(pal) << load_error_page_css()
        << "</style></head><body>"
        << "<main class=\"err\" data-cause=\"insecure\">" << art::img("error/certificate", pal.is_light, 280, 168)
        << "<h1>This site doesn't offer a secure connection</h1>"
        << "<p>Prowseir tried the secure address first, and the site did not answer on it.</p>"
        << "<p class=\"hint\">If you continue, anything you send or receive on this site can be read or changed by others on the network. "
        << "Do not enter passwords or personal details there.</p>"
        << "<p class=\"url\">" << extra_html_escape(https_url) << "</p>"
        << "<div class=\"actions\"><button type=\"button\" class=\"btn btn-primary\" id=\"err-back\" "
        << "onclick=\"if(history.length>1)history.back();else location.href='horeyeus://home/'\">Go back</button>";
    if (http_ok)
        out << "<a class=\"btn\" id=\"err-insecure\" href=\"" << extra_html_escape(http_url) << "\">Continue to the insecure site</a>";
    out << "</div>";
    if (http_ok) out << "<p class=\"url\">" << extra_html_escape(http_url) << "</p>";
    out << "</main></body></html>";
    return out.str();
}

// ==================== SHARED PAGE SCRIPTS ====================
// "/" focuses the page's search box (not while typing in a field), Esc clears it. Added at the end of <body>, after the box exists.
inline std::string slash_focus_script(const std::string& input_id) {
    return "<script>(function(){var q=document.getElementById('" + input_id + "');if(!q)return;"
           "document.addEventListener('keydown',function(e){if(e.key!=='/'||e.ctrlKey||e.metaKey||e.altKey)return;"
           "var t=e.target,n=t&&t.tagName;if(n==='INPUT'||n==='TEXTAREA'||n==='SELECT'||(t&&t.isContentEditable))return;"
           "e.preventDefault();q.focus();q.select();});"
           "q.addEventListener('keydown',function(e){if(e.key!=='Escape')return;if(q.value){q.value='';q.dispatchEvent(new Event('input'));}else q.blur();});})();</script>";
}

// A string as a JSON / JavaScript string literal that is also safe inside an HTML <script>: control characters, quotes,
// backslashes, < > & and U+2028/2029 are escaped, invalid UTF-8 becomes U+FFFD.
inline std::string extra_json_string(const std::string& s) {
    static const char* hex = "0123456789abcdef";
    std::string out = "\"";
    const size_t n = s.size();
    for (size_t i = 0; i < n;) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        auto u = [&](unsigned v) { out += "\\u"; for (int sh = 12; sh >= 0; sh -= 4) out.push_back(hex[(v >> sh) & 15]); };
        if (c < 0x80) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c < 0x20 || c == '<' || c == '>' || c == '&' || c == 0x7f) u(c);
            else out.push_back(static_cast<char>(c));
            ++i;
            continue;
        }
        size_t len = (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        bool ok = len != 0 && i + len <= n;
        for (size_t k = 1; ok && k < len; ++k) ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (ok && len == 3) {
            const unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
            if ((c == 0xE0 && c1 < 0xA0) || (c == 0xED && c1 >= 0xA0)) ok = false;           // overlong, surrogate
            else if (c == 0xE2 && c1 == 0x80 && (static_cast<unsigned char>(s[i + 2]) & 0xFE) == 0xA8) { u(0x2028 + (s[i + 2] & 1)); i += 3; continue; }
        }
        if (ok && len == 4) {
            const unsigned char c1 = static_cast<unsigned char>(s[i + 1]);
            if ((c == 0xF0 && c1 < 0x90) || (c == 0xF4 && c1 >= 0x90)) ok = false;
        }
        if (!ok) { out += "\\ufffd"; ++i; continue; }
        out.append(s, i, len);
        i += len;
    }
    out += "\"";
    return out;
}

// ==================== DOWNLOADS PAGE ====================
// Where a download stands, from DownloadItemInfo::status ("downloading", "completed", "failed: <reason>", "canceled").
struct DownloadState { std::string kind; std::string reason; };
inline DownloadState download_state(const std::string& status) {
    DownloadState st;
    if (status.rfind("failed", 0) == 0) {
        st.kind = "failed";
        size_t at = status.find(':');
        if (at != std::string::npos) {
            st.reason = status.substr(at + 1);
            const size_t b = st.reason.find_first_not_of(" \t");
            st.reason = b == std::string::npos ? std::string() : st.reason.substr(b);
        }
    } else if (status == "canceled" || status == "cancelled") {
        st.kind = "canceled";
    } else if (status == "completed" || status == "downloading") {
        st.kind = status;
    } else {
        st.kind = status.empty() ? "downloading" : status;
    }
    return st;
}

inline std::string download_size_label(uint64_t bytes) {
    const double kb = static_cast<double>(bytes) / 1024.0;
    std::ostringstream sz;
    sz << std::fixed << std::setprecision(1);
    if (kb >= 1024.0) sz << (kb / 1024.0) << " MB";
    else sz << kb << " KB";
    return sz.str();
}

// Live numbers for a running download that DownloadItemInfo does not carry: total size (bytes, 0 = unknown) and speed (bytes/s,
// 0 = unknown). Keyed by download id; optional everywhere, without them a row shows what it always showed.
struct DownloadLive { uint64_t total = 0; double speed = 0; };
using DownloadLiveMap = std::map<uint64_t, DownloadLive>;

// 4.2 MB, 18 MB, 512 KB, 12 B (1024 based; one decimal below 10, none above). The page script has a twin: dlHuman.
inline std::string download_human_bytes(double b) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    int u = 0;
    while (b >= 1024.0 && u < 4) { b /= 1024.0; ++u; }
    std::ostringstream o;
    o << std::fixed << std::setprecision(u == 0 || b >= 10.0 ? 0 : 1);
    std::string v;
    o << b;
    v = o.str();
    if (v.size() > 2 && v.compare(v.size() - 2, 2, ".0") == 0) v.resize(v.size() - 2);
    return v + " " + units[u];
}

// "12 s", "3 min", "2 h" (rounded; at least 1 s). Twin: dlLeft.
inline std::string download_time_text(double secs) {
    if (secs < 59.5) return std::to_string(std::max(1, static_cast<int>(std::lround(secs)))) + " s";
    if (secs < 3570.0) return std::to_string(static_cast<int>(std::lround(secs / 60.0))) + " min";
    return std::to_string(static_cast<int>(std::lround(secs / 3600.0))) + " h";
}

// "4.2 MB of 18 MB, 1.1 MB/s, about 12 s left". Empty when neither total nor speed is known (the caller then shows the plain size).
// Twin: dlProgress in the page script.
inline std::string download_progress_text(uint64_t bytes, uint64_t total, double speed) {
    if (total == 0 && speed <= 0.0) return "";
    std::string t = download_human_bytes(static_cast<double>(bytes));
    const bool known_total = total > 0 && total >= bytes;
    if (known_total) t += " of " + download_human_bytes(static_cast<double>(total));
    if (speed > 0.0) {
        t += ", " + download_human_bytes(speed) + "/s";
        if (known_total && total > bytes) t += ", about " + download_time_text(static_cast<double>(total - bytes) / speed) + " left";
    }
    return t;
}

// Files a desktop can run when opened. Case-insensitive, last extension only ("a.tar.sh" counts, "script.sh.txt" does not).
inline bool is_runnable_download(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot + 1 >= name.size()) return false;
    std::string ext = name.substr(dot + 1);
    for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    static const char* kRunnable[] = {"sh", "run", "appimage", "desktop", "deb", "rpm", "exe", "bin", "jar", "py"};
    for (const char* r : kRunnable) if (ext == r) return true;
    return false;
}

inline const char* kRunnableWarning = "This file can run programs on your computer. Open only if you trust the site.";

// The buttons of one row. Same markup as the script in the page builds for live updates (data-act is handled by one listener).
// A runnable file's "Open" first only reveals the in-row "Open anyway" (no dialog).
inline std::string download_actions_html(const DownloadItemInfo& d, const DownloadState& st) {
    const std::string id = std::to_string(d.id);
    auto btn = [&](const char* label, const char* act, const char* cls, const char* extra = "") {
        return std::string("<button type=\"button\" class=\"btn ") + cls + "\" data-act=\"" + act + "\" data-id=\"" + id + "\"" + extra + ">" + label + "</button>";
    };
    std::string out;
    if (st.kind == "downloading") out += btn("Cancel", "cancel", "btn-del");
    if (st.kind == "completed") {
        if (is_runnable_download(d.filename.empty() ? d.dest_path : d.filename)) {
            out += btn("Open", "open-check", "btn-sm");
            out += btn("Open anyway", "open", "btn-sm btn-del", " style=\"display:none\"");
        } else {
            out += btn("Open", "open", "btn-sm");
        }
        out += btn("Show in folder", "show", "btn-sm");
    }
    if (st.kind == "failed") out += btn("Retry", "retry", "btn-sm btn-primary");
    if (st.kind != "downloading") out += btn("Copy link", "link", "btn-sm");
    if (!d.dest_path.empty())
        out += "<button type=\"button\" class=\"btn btn-sm\" data-act=\"path\" data-id=\"" + id + "\" data-path=\"" + extra_html_escape(d.dest_path) + "\">Copy path</button>";
    return out;
}

// One download row. Failed rows say "Failed" and the reason when one is known.
inline std::string build_download_row_html(const DownloadItemInfo& d, const DownloadLive* live = nullptr) {
    const DownloadState st = download_state(d.status);
    const int pct = static_cast<int>(std::round(std::clamp(d.progress, 0.0, 1.0) * 100.0));
    std::string badge;
    if (st.kind == "failed") badge = "Failed";
    else if (st.kind == "canceled") badge = "Canceled";
    else {
        std::string detail;
        if (st.kind == "downloading" && live) detail = download_progress_text(d.bytes, live->total, live->speed);
        badge = st.kind + " &middot; " + (detail.empty() ? download_size_label(d.bytes) : extra_html_escape(detail));
    }
    const bool risky = st.kind == "completed" && is_runnable_download(d.filename.empty() ? d.dest_path : d.filename);
    std::ostringstream out;
    out << "<div class=\"row\" data-dl data-id=\"" << d.id << "\" data-status=\"" << extra_html_escape(st.kind) << "\"><div>"
        << "<strong>" << extra_html_escape(d.filename.empty() ? "download" : d.filename) << "</strong> "
        << "<span class=\"badge dl-badge" << (st.kind == "completed" ? " badge-ok" : "") << "\">" << badge << "</span>";
    if (st.kind == "failed" && !st.reason.empty())
        out << " <span class=\"muted dl-reason\">" << extra_html_escape(st.reason) << "</span>";
    if (risky) out << "<div class=\"muted dl-warn\">" << kRunnableWarning << "</div>";
    out << "<div class=\"muted\" style=\"word-break:break-all;margin-top:4px;\">" << extra_html_escape(d.url) << "</div>"
        << "<div class=\"muted\" style=\"word-break:break-all;\">Path: <code>" << extra_html_escape(d.dest_path) << "</code></div>"
        << "<div class=\"pbar\"><div class=\"pfill\" style=\"width:" << pct << "%\"></div></div>"
        << "</div><div class=\"actions\">" << download_actions_html(d, st) << "</div></div>";
    return out.str();
}

// JSON for window.__dlUpdate(rows): an array, oldest download first (the page shows the newest on top), one object per download:
//   {"id":7,"name":"a.zip","url":"https://...","path":"/home/u/Downloads/a.zip","status":"downloading|completed|failed|canceled",
//    "reason":"why it failed or empty","pct":0..100,"bytes":12345,"runnable":false,"total":18874368,"speed":1153433}
// "total" (bytes) and "speed" (bytes/s) are present only when `live` knows them for that id.
inline std::string build_downloads_rows_json(const std::vector<DownloadItemInfo>& downloads, const DownloadLiveMap* live = nullptr) {
    std::string out = "[";
    for (size_t i = 0; i < downloads.size(); ++i) {
        const auto& d = downloads[i];
        const DownloadState st = download_state(d.status);
        if (i) out += ",";
        out += "{\"id\":" + std::to_string(d.id) + ",\"name\":" + extra_json_string(d.filename.empty() ? "download" : d.filename) +
               ",\"url\":" + extra_json_string(d.url) + ",\"path\":" + extra_json_string(d.dest_path) +
               ",\"status\":" + extra_json_string(st.kind) + ",\"reason\":" + extra_json_string(st.reason) +
               ",\"pct\":" + std::to_string(static_cast<int>(std::round(std::clamp(d.progress, 0.0, 1.0) * 100.0))) +
               ",\"bytes\":" + std::to_string(d.bytes) +
               ",\"runnable\":" + (is_runnable_download(d.filename.empty() ? d.dest_path : d.filename) ? "true" : "false");
        if (live) {
            const auto it = live->find(d.id);
            if (it != live->end()) {
                if (it->second.total > 0) out += ",\"total\":" + std::to_string(it->second.total);
                if (it->second.speed > 0.0) out += ",\"speed\":" + std::to_string(static_cast<uint64_t>(it->second.speed));
            }
        }
        out += "}";
    }
    return out + "]";
}

// The script to run in an open downloads tab after every download start / progress / finish / failure / clear. Does nothing on
// any other page (the function does not exist there).
inline std::string build_downloads_update_js(const std::vector<DownloadItemInfo>& downloads, const DownloadLiveMap* live = nullptr) {
    return "if(window.__dlUpdate)window.__dlUpdate(" + build_downloads_rows_json(downloads, live) + ");";
}

// `folder` is where files are saved (shown in the note); empty says "your Downloads folder".
inline std::string build_downloads_page_html(const std::vector<DownloadItemInfo>& downloads,
                                              const UserConfig& cfg, const std::string& folder = "",
                                              const DownloadLiveMap* live = nullptr) {
    const auto pal = cfg.palette();
    const std::string where = folder.empty() ? std::string("your Downloads folder") : folder;
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Downloads // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function copyPath(p,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText)navigator.clipboard.writeText(p);if(btn){const o=btn.textContent;btn.textContent='Copied';setTimeout(()=>{btn.textContent=o;},1200);}}catch(_){}}"
        << R"DLJS(
var DL_ROWS=[];
function dlEl(t,c,x){var e=document.createElement(t);if(c)e.className=c;if(x!==undefined)e.textContent=x;return e;}
function dlSize(b){var kb=b/1024;return kb>=1024?(kb/1024).toFixed(1)+' MB':kb.toFixed(1)+' KB';}
function dlBtn(label,act,id,cls){var b=dlEl('button','btn '+cls,label);b.type='button';b.dataset.act=act;b.dataset.id=id;return b;}
function dlHuman(b){var u=['B','KB','MB','GB','TB'],i=0;while(b>=1024&&i<4){b/=1024;i++;}var v=b.toFixed(i===0||b>=10?0:1);if(/\.0$/.test(v))v=v.slice(0,-2);return v+' '+u[i];}
function dlLeft(s){if(s<59.5)return Math.max(1,Math.round(s))+' s';if(s<3570)return Math.round(s/60)+' min';return Math.round(s/3600)+' h';}
function dlProgress(d){var tot=d.total||0,sp=d.speed||0;if(!tot&&!sp)return '';var t=dlHuman(d.bytes),kt=tot>0&&tot>=d.bytes;if(kt)t+=' of '+dlHuman(tot);if(sp>0){t+=', '+dlHuman(sp)+'/s';if(kt&&tot>d.bytes)t+=', about '+dlLeft((tot-d.bytes)/sp)+' left';}return t;}
function dlBadgeText(d){if(d.status==='failed')return 'Failed';if(d.status==='canceled')return 'Canceled';var p=d.status==='downloading'?dlProgress(d):'';return d.status+' \u00b7 '+(p||dlSize(d.bytes));}
function dlBuild(d){
 var id=String(d.id),row=dlEl('div','row');row.setAttribute('data-dl','');row.dataset.id=id;row.dataset.status=d.status;row.dataset.reason=d.reason||'';row.dataset.js='1';
 var main=dlEl('div');main.appendChild(dlEl('strong','',d.name||'download'));main.appendChild(document.createTextNode(' '));
 var bd=dlEl('span','badge dl-badge'+(d.status==='completed'?' badge-ok':''),dlBadgeText(d));main.appendChild(bd);
 if(d.status==='failed'&&d.reason){main.appendChild(document.createTextNode(' '));main.appendChild(dlEl('span','muted dl-reason',d.reason));}
 if(d.status==='completed'&&d.runnable)main.appendChild(dlEl('div','muted dl-warn','This file can run programs on your computer. Open only if you trust the site.'));
 var u=dlEl('div','muted',d.url);u.style.cssText='word-break:break-all;margin-top:4px;';main.appendChild(u);
 var p=dlEl('div','muted','Path: ');p.style.cssText='word-break:break-all;';p.appendChild(dlEl('code','',d.path));main.appendChild(p);
 var bar=dlEl('div','pbar'),fill=dlEl('div','pfill');fill.style.width=d.pct+'%';bar.appendChild(fill);main.appendChild(bar);
 var act=dlEl('div','actions');
 if(d.status==='downloading')act.appendChild(dlBtn('Cancel','cancel',id,'btn-del'));
 if(d.status==='completed'){if(d.runnable){act.appendChild(dlBtn('Open','open-check',id,'btn-sm'));var oa=dlBtn('Open anyway','open',id,'btn-sm btn-del');oa.style.display='none';act.appendChild(oa);}else act.appendChild(dlBtn('Open','open',id,'btn-sm'));act.appendChild(dlBtn('Show in folder','show',id,'btn-sm'));}
 if(d.status==='failed')act.appendChild(dlBtn('Retry','retry',id,'btn-sm btn-primary'));
 if(d.status!=='downloading')act.appendChild(dlBtn('Copy link','link',id,'btn-sm'));
 if(d.path){var cp=dlBtn('Copy path','path',id,'btn-sm');cp.dataset.path=d.path;act.appendChild(cp);}
 row.appendChild(main);row.appendChild(act);return row;}
function dlPatch(row,d){var bd=row.querySelector('.dl-badge');if(bd)bd.textContent=dlBadgeText(d);var f=row.querySelector('.pfill');if(f)f.style.width=d.pct+'%';}
function dlFilter(){
 var q=(document.getElementById('dl-q').value||'').toLowerCase().trim(),rows=document.querySelectorAll('#dl-list [data-dl]'),shown=0;
 rows.forEach(function(el){var ok=!q||el.textContent.toLowerCase().indexOf(q)>=0;el.style.display=ok?'flex':'none';if(ok)shown++;});
 document.getElementById('dl-count').textContent=rows.length;
 document.getElementById('dl-empty').hidden=rows.length>0;
 var nm=document.getElementById('dl-nomatch');nm.hidden=!(rows.length>0&&shown===0);
 if(!nm.hidden)document.getElementById('dl-nomatch-t').textContent='No matches for \u201c'+q+'\u201d';}
function dlClearSearch(){var i=document.getElementById('dl-q');i.value='';dlFilter();i.focus();}
function dlRender(){
 var list=document.getElementById('dl-list'),have={},seen={};
 Array.prototype.forEach.call(list.querySelectorAll('[data-dl]'),function(r){have[r.dataset.id]=r;});
 DL_ROWS.slice().reverse().forEach(function(d){var id=String(d.id),r=have[id];seen[id]=1;
  if(!r||r.dataset.js!=='1'||r.dataset.status!==d.status||r.dataset.reason!==(d.reason||'')){var n=dlBuild(d);if(r)list.replaceChild(n,r);r=n;}else dlPatch(r,d);
  list.appendChild(r);});
 Object.keys(have).forEach(function(k){if(!seen[k]&&have[k].parentNode)have[k].parentNode.removeChild(have[k]);});
 dlFilter();}
window.__dlUpdate=function(rows){DL_ROWS=Array.isArray(rows)?rows:[];dlRender();};
document.addEventListener('click',function(ev){var b=ev.target.closest&&ev.target.closest('[data-act]');if(!b)return;var id=b.dataset.id,a=b.dataset.act;
 if(a==='cancel')post('dl_cancel:'+id);
 else if(a==='open-check'){b.style.display='none';var oa=b.parentNode.querySelector('[data-act=open]');if(oa)oa.style.display='';}
 else if(a==='open')post('download-open:'+id);
 else if(a==='retry')post('download-retry:'+id);
 else if(a==='show')post('download-show:'+id);
 else if(a==='link'){post('download-copy-link:'+id);var o=b.textContent;b.textContent='Copied';setTimeout(function(){b.textContent=o;},1200);}
 else if(a==='path')copyPath(b.dataset.path,b);});
)DLJS"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/delighted", pal.is_light, 112, 91)
        << "<div><h1>Downloads</h1>"
        << "<div class=\"muted\" id=\"dl-note\">This list clears when Prowseir closes. Your files stay in " << extra_html_escape(where) << ".</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('dl_clear_done:')\">Clear finished</button></div></header>"
        << "<section class=\"card\"><h2>Downloads (<span id=\"dl-count\">" << downloads.size() << "</span>)</h2>"
        << "<div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"dl-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search downloads\" aria-label=\"Search downloads\" oninput=\"dlFilter()\"></div>"
        << "<div id=\"dl-list\">";
    for (auto it = downloads.rbegin(); it != downloads.rend(); ++it) {
        const auto lv = live ? live->find(it->id) : DownloadLiveMap::const_iterator();
        out << build_download_row_html(*it, live && lv != live->end() ? &lv->second : nullptr);
    }
    out << "</div>"
        << "<div class=\"empty\" id=\"dl-empty\"" << (downloads.empty() ? "" : " hidden") << ">" << art::img("empty/downloads", pal.is_light, 220, 132)
        << "<p class=\"empty-title\">No downloads yet</p><p class=\"muted\">Files you download appear here (Ctrl+J).</p></div>"
        << "<div class=\"empty\" id=\"dl-nomatch\" hidden>" << art::img("empty/search", pal.is_light, 220, 132)
        << "<p class=\"empty-title\" id=\"dl-nomatch-t\"></p><p class=\"muted\"><a href=\"#\" onclick=\"dlClearSearch();return false\">Clear search</a></p></div>"
        << "</section><footer><span>Prowseir &middot; Downloads</span><span>by roman a. s. arco</span></footer>"
        << "</main>" << slash_focus_script("dl-q") << "</body></html>";
    return out.str();
}

// ==================== HISTORY PAGE ====================
struct HistoryEntry {
    std::string url;
    long long ts = 0;  // seconds since 1970 (UTC) when it was visited; 0 = not known
    std::string title;  // page title when the browser knows it (shown to the search only); empty = not known
};

// Days since 1970-01-01 of a civil date (proleptic Gregorian) and back (Howard Hinnant's algorithms).
inline long long history_days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}
inline void history_civil_from_days(long long z, long long& y, unsigned& m, unsigned& d) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<long long>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}
inline long long history_floor_div(long long a, long long b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// Seconds this computer's clock is ahead of UTC at time `t` (daylight saving included).
inline int history_local_utc_offset_sec(long long t) {
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm lt{}, gt{};
#if defined(_WIN32)
    if (localtime_s(&lt, &tt) != 0 || gmtime_s(&gt, &tt) != 0) return 0;
#else
    if (!localtime_r(&tt, &lt) || !gmtime_r(&tt, &gt)) return 0;
#endif
    auto secs = [](const std::tm& x) {
        return history_days_from_civil(x.tm_year + 1900LL, static_cast<unsigned>(x.tm_mon + 1), static_cast<unsigned>(x.tm_mday)) * 86400LL +
               x.tm_hour * 3600LL + x.tm_min * 60LL + x.tm_sec;
    };
    return static_cast<int>(secs(lt) - secs(gt));
}

// The heading a visit belongs under: "Today", "Yesterday", a weekday name for the other days of the last week, else the date
// ("12 Nov 2026"). Days are the calendar days of the viewer: `utc_offset_sec` is added to both times. Unknown time: "Earlier".
inline std::string history_day_label(long long ts, long long now, int utc_offset_sec) {
    if (ts <= 0) return "Earlier";
    const long long day = history_floor_div(ts + utc_offset_sec, 86400);
    const long long today = history_floor_div(now + utc_offset_sec, 86400);
    const long long ago = today - day;
    if (ago <= 0) return "Today";
    if (ago == 1) return "Yesterday";
    if (ago <= 6) {
        static const char* names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
        return names[static_cast<size_t>(((day + 4) % 7 + 7) % 7)];  // 1970-01-01 was a Thursday
    }
    static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    long long y = 0; unsigned m = 1, d = 1;
    history_civil_from_days(day, y, m, d);
    return std::to_string(d) + " " + months[m - 1] + " " + std::to_string(y);
}

// Entries are oldest first (the order the browser records them); the page shows the newest first. Passing `now` and the
// utc offset (history_local_utc_offset_sec(now)) groups the rows under day headings; with no time known the list stays flat.
inline std::string build_history_page_dated_html(const std::vector<HistoryEntry>& entries, const UserConfig& cfg,
                                                 long long now, int utc_offset_sec) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>History // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << R"HJS(
/* hq-begin: history search operators, same rules as parse_history_query / history_query_matches in history_suggest.hpp */
function histDayStart(s){var m=/^(\d{4})-(\d{2})-(\d{2})$/.exec(s);if(!m)return 0;var y=+m[1],mo=+m[2],d=+m[3];if(y<1970||mo<1||mo>12||d<1)return 0;
 var dt=new Date(y,mo-1,d);if(dt.getFullYear()!==y||dt.getMonth()!==mo-1||dt.getDate()!==d)return 0;var t=Math.floor(dt.getTime()/1000);return t>0?t:0;}
function histParse(typed){var q={text:'',site:'',title:'',before:0,after:0},rest=[],tw=[];
 String(typed).split(/[ \t\n\v\f\r]+/).forEach(function(w){if(!w)return;var c=w.indexOf(':');
  if(c>0&&c+1<w.length){var key=w.slice(0,c).toLowerCase(),val=w.slice(c+1);
   if(key==='site'){var h=val.toLowerCase(),s=h.indexOf('://');if(s>=0)h=h.slice(s+3);var e=h.search(/[\/?#]/);if(e>=0)h=h.slice(0,e);
    if(h.indexOf('www.')===0&&h.length>4)h=h.slice(4);if(h&&h.indexOf('@')<0){q.site=h;return;}}
   else if(key==='title'){tw.push(val);return;}
   else if(key==='before'||key==='after'){var t=histDayStart(val);if(t>0){q[key]=t;return;}}}
  rest.push(w);});
 q.text=rest.join(' ');q.title=tw.join(' ');return q;}
function histMatch(q,url,title,ts){if(q.before>0&&!(ts>0&&ts<q.before))return false;if(q.after>0&&!(ts>0&&ts>=q.after))return false;
 var u=String(url).toLowerCase();
 if(q.site){var a=u.indexOf('://');a=a<0?0:a+3;var b=u.slice(a).search(/[\/?#]/),h=b<0?u.slice(a):u.slice(a,a+b),at=h.lastIndexOf('@');if(at>=0)h=h.slice(at+1);
  if(h&&h.charAt(0)!=='['){var c=h.indexOf(':');if(c>=0)h=h.slice(0,c);}
  if(h!==q.site&&!(h.length>q.site.length+1&&h.slice(-q.site.length-1)==='.'+q.site))return false;}
 var t=String(title||'').toLowerCase(),ws=q.text.split(' '),tws=q.title.split(' ');
 for(var i=0;i<ws.length;i++){var w=ws[i].toLowerCase();if(w&&u.indexOf(w)<0&&t.indexOf(w)<0)return false;}
 for(var j=0;j<tws.length;j++){var x=tws[j].toLowerCase();if(x&&t.indexOf(x)<0)return false;}return true;}
/* hq-end */
function filterHist(){
 var raw=(document.getElementById('hist-q').value||'').trim(),q=histParse(raw),active=!!(q.text||q.site||q.title||q.before||q.after),n=0,rows=document.querySelectorAll('[data-hist]'),total=rows.length;
 rows.forEach(function(el){var ok=!active||histMatch(q,el.dataset.url||'',el.dataset.title||'',parseInt(el.dataset.ts||'0',10)||0);el.style.display=ok?'flex':'none';if(ok)n++;});
 document.querySelectorAll('[data-day-head]').forEach(function(h){var any=false,s=h.nextElementSibling;while(s&&!s.hasAttribute('data-day-head')){if(s.hasAttribute('data-hist')&&s.style.display!=='none'){any=true;break;}s=s.nextElementSibling;}h.style.display=any?'':'none';});
 document.getElementById('hist-cnt').textContent=n+' entries';
 document.getElementById('hist-empty').hidden=total>0;
 var nm=document.getElementById('hist-nomatch');nm.hidden=!(total>0&&n===0);
 if(!nm.hidden)document.getElementById('hist-nomatch-t').textContent='No matches for \u201c'+raw.toLowerCase()+'\u201d';}
function histSite(a){var i=document.getElementById('hist-q');i.value='site:'+a.dataset.host;filterHist();i.focus();window.scrollTo(0,0);}
function clearHistSearch(){var i=document.getElementById('hist-q');i.value='';filterHist();i.focus();}
function histRemove(btn){var row=btn.closest('[data-hist]');if(!row)return;post('history-remove:'+JSON.stringify({url:row.dataset.url}));row.parentNode.removeChild(row);filterHist();}
)HJS"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/searching", pal.is_light, 112, 91)
        << "<div><h1>History</h1>"
        << "<div class=\"muted\">Isolated and Tor tabs are never recorded. The cache is deleted when you close the browser.</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/?tab=privacy\">Saved sites</a>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('history-export:csv')\">Export as CSV</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('history-export:html')\">Export as HTML</button>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('history_clear:')\">Clear history</button></div></header>"
        << "<section class=\"card\"><div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"hist-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search history\" aria-label=\"Search history\" oninput=\"filterHist()\">"
        << "<span class=\"badge\" id=\"hist-cnt\" style=\"flex:none;white-space:nowrap\">" << entries.size() << " entries</span></div>"
        << "<div class=\"muted\" id=\"hist-hint\" style=\"margin:0 0 12px\">Search words, or narrow with site:example.com, title:word, after:2026-01-31 and before:2026-12-31.</div>";

    std::string last_label;
    bool first = true;
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (it->ts > 0) {
            const std::string label = history_day_label(it->ts, now, utc_offset_sec);
            if (first || label != last_label) out << "<h3 class=\"muted\" data-day-head style=\"margin:16px 0 4px\">" << extra_html_escape(label) << "</h3>";
            last_label = label;
        }
        first = false;
        const std::string safe_u = normalize_browser_input(it->url, cfg);
        out << "<div class=\"row\" data-hist data-url=\"" << extra_html_escape(it->url) << "\""
            << (it->ts > 0 ? " data-ts=\"" + std::to_string(it->ts) + "\"" : std::string())
            << (it->title.empty() ? std::string() : " data-title=\"" + extra_html_escape(it->title) + "\"") << ">"
            << "<a href=\"" << extra_html_escape(safe_u) << "\" style=\"color:inherit;text-decoration:none;word-break:break-all;flex:1;\">"
            << extra_html_escape(it->url) << "</a>";
        // "More from this site": the host fills the search box and filters the list.
        const std::string host = site_modes::host_of_url(it->url);
        if (!host.empty())
            out << "<a class=\"muted\" href=\"#\" data-host=\"" << extra_html_escape(host) << "\" title=\"More from this site\" "
                << "onclick=\"histSite(this);return false\">" << extra_html_escape(host) << "</a>";
        out << "<a class=\"btn btn-sm\" href=\"" << extra_html_escape(safe_u) << "\">Open</a>"
            << "<button type=\"button\" class=\"btn btn-sm btn-ghost\" aria-label=\"Remove from history\" title=\"Remove from history\" "
            << "onclick=\"histRemove(this)\">&times;</button>"
            << "</div>";
    }
    out << "<div class=\"empty\" id=\"hist-empty\"" << (entries.empty() ? "" : " hidden") << ">" << art::img("empty/history", pal.is_light, 220, 132)
        << "<p class=\"empty-title\">No history yet</p><p class=\"muted\">Pages you visit show up here.</p></div>"
        << "<div class=\"empty\" id=\"hist-nomatch\" hidden>" << art::img("empty/search", pal.is_light, 220, 132)
        << "<p class=\"empty-title\" id=\"hist-nomatch-t\"></p><p class=\"muted\"><a href=\"#\" onclick=\"clearHistSearch();return false\">Clear search</a></p></div>"
        << "</section><footer><span>Prowseir &middot; History</span><span>by roman a. s. arco</span></footer>"
        << "</main>" << slash_focus_script("hist-q") << "</body></html>";
    return out.str();
}

// The browser still records addresses only, without times: one flat list (see build_history_page_dated_html for day groups).
inline std::string build_history_page_html(const std::vector<std::string>& history_urls,
                                            const UserConfig& cfg) {
    std::vector<HistoryEntry> entries;
    entries.reserve(history_urls.size());
    for (const auto& u : history_urls) entries.push_back({u, 0});
    return build_history_page_dated_html(entries, cfg, 0, 0);
}

inline std::string build_account_page_html(const AccountSession& acc,
                                            const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::string origin = acc.api_origin.empty() ? "https://horeyeus.com" : acc.api_origin;
    while (!origin.empty() && origin.back() == '/') origin.pop_back();
    const std::string auth_url = origin + "/api/auth";

    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Unified project account // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "const AUTH_API=" << ExtensionsManager::js_string_literal(auth_url) << ";"
        << "const STORE_URL=" << ExtensionsManager::js_string_literal(cfg.extensions_store_url) << ";"
        << "const FORUM_URL=" << ExtensionsManager::js_string_literal(cfg.forum_url) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function setStatus(msg,ok){const el=document.getElementById('acc-msg');if(!el)return;el.textContent=msg;el.style.color=ok?'" << pal.ok << "':'" << pal.danger << "';}"
        << "async function submitAccount(action){"
        << "const u=(document.getElementById('acc-user').value||'').trim();"
        << "const p=(document.getElementById('acc-pass').value||'');"
        << "if(!u||!p){setStatus('Enter username and password.',false);return;}"
        << "setStatus('Connecting to Prowseir server...',true);"
        << "try{const res=await fetch(AUTH_API,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action,username:u,password:p})});"
        << "const data=await res.json();if(!res.ok||!data.token){setStatus((data&&data.error)||'Authentication failed.',false);return;}"
        << "post('account_sync:'+JSON.stringify({username:data.user.username,token:data.token,karma:Number(data.user.karma||0),api_origin:" << ExtensionsManager::js_string_literal(origin) << "}));"
        << "setStatus('Signed in across browser, Extensions Store & Forum!',true);"
        << "setTimeout(()=>location.reload(),260);}catch(err){setStatus('Network error: '+(err&&err.message?err.message:err),false);}}"
        << "function signOutAccount(){post('account_signout:');setStatus('Signed out across browser.',true);setTimeout(()=>location.reload(),200);}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img(acc.is_signed_in() ? "mascot/connected" : "mascot/welcome", pal.is_light, 112, 91)
        << "<div><h1>Forum &amp; project account</h1>"
        << "<div class=\"muted\">One account signs you into this browser, the website, the extensions market &amp; the community forum (no email or phone required)</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a></div></header>";

    if (acc.is_signed_in()) {
        out << "<section class=\"card\"><h2>Active session</h2>"
            << "<div class=\"row\"><div><strong style=\"font-size:18px;\">@" << extra_html_escape(acc.username) << "</strong> "
            << "<span class=\"badge badge-ok\">Signed in</span> "
            << "<span class=\"badge\">Karma: " << acc.karma << "</span>"
            << "<div class=\"muted\" style=\"margin-top:8px;\">Synced automatically with " << extra_html_escape(origin)
            << " &mdash; your Forum, Extensions Store, and Browser share this session.</div></div>"
            << "<div class=\"actions\">"
            << "<a class=\"btn btn-primary\" href=\"" << extra_html_escape(cfg.forum_url) << "\">Open forum</a>"
            << "<a class=\"btn\" href=\"" << extra_html_escape(cfg.extensions_store_url) << "\">Open extensions market</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"signOutAccount()\">Sign out</button>"
            << "</div></div>"
            << "<div id=\"acc-msg\" class=\"muted\" style=\"margin-top:8px;\"></div></section>";
    } else {
        out << "<section class=\"card\"><h2>Sign in or create account</h2>"
            << "<div class=\"muted\" style=\"margin-bottom:12px;\">Uses the official Prowseir Community / Forum account (username + password only). Never exported to config.ini.</div>"
            << "<div class=\"grid-2\" style=\"margin-bottom:12px;\">"
            << "<div><div class=\"muted\" style=\"margin-bottom:4px;\">Username (3&ndash;24 chars: letters, numbers, _ -)</div><input id=\"acc-user\" type=\"text\" autocomplete=\"username\" placeholder=\"your_handle\"></div>"
            << "<div><div class=\"muted\" style=\"margin-bottom:4px;\">Password (6+ characters)</div><input id=\"acc-pass\" type=\"password\" autocomplete=\"current-password\" placeholder=\"********\"></div></div>"
            << "<div class=\"actions\">"
            << "<button type=\"button\" class=\"btn btn-primary\" onclick=\"submitAccount('login')\">Sign in</button>"
            << "<button type=\"button\" class=\"btn\" onclick=\"submitAccount('signup')\">Create account</button></div>"
            << "<div id=\"acc-msg\" class=\"muted\" style=\"margin-top:8px;\"></div></section>";
    }

    out << "<section class=\"card\"><h2>Why one unified account?</h2>"
        << "<div class=\"muted\">Publish custom AI-scaffolded <code>.pext</code> extensions and <code>PTHEME1:</code> themes, vote and comment on the Community Forum, and keep your identity synced seamlessly inside the native browser.</div></section>"
        << "<footer><span>Prowseir &middot; Unified Account</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

// ==================== SAVED SITES SETTINGS SECTION ====================
inline std::string build_saved_sites_settings_section(const PrivacyManager* pm) {
    std::ostringstream out;
    out << "<div class=\"card\"><h2 class=\"h-ico\">" << art::icon("storage") << "<span>Cookies and saved data</span></h2>"
        << "<p class=\"muted\">The cache is always deleted when you close the browser. Keep data only for the sites where you want to stay signed in.</p>"
        << "<div class=\"row\" data-keywords=\"cookies cache delete browsing data clear trackers session\"><div><span class=\"row-title\">Delete browsing data</span>"
        << "<span class=\"row-desc\">Save or clear what this session stored on your computer.</span></div><div class=\"row-ctl\">"
        << "<button type=\"button\" class=\"btn btn-ok\" onclick=\"post('save_all_session')\">Save all session data</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('remove_trackers')\">Remove trackers only</button>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('clear_cookies')\">Clear all cookies</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('purge_cache')\">Purge cache now</button>"
        << "</div></div>";

    if (!pm || pm->saved_sites().empty()) {
        out << "<div class=\"row\" data-keywords=\"saved sites logins\"><div><span class=\"row-title\">No sites saved yet</span>"
            << "<span class=\"row-desc\">Open the top-right menu on any website and choose Save data for this site, or add a host below.</span></div></div>";
    } else {
        for (const auto& site : pm->saved_sites()) {
            out << "<div class=\"row\" data-keywords=\"saved sites logins\"><div><span class=\"row-title\">" << extra_html_escape(site) << "</span>"
                << "<span class=\"row-desc\">Cookies and local storage are kept across restarts</span></div>"
                << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('site_remove:" << extra_html_escape(site)
                << "')\">Forget site</button></div>";
        }
        out << "<div class=\"row\"><div></div><button type=\"button\" class=\"btn btn-del\" onclick=\"post('site_clear_all:')\">Clear all saved sites</button></div>";
    }
    out << "<div class=\"row\" data-keywords=\"saved sites add host\"><div><span class=\"row-title\">Keep data for a site</span>"
        << "<span class=\"row-desc\">Type a host such as example.com</span></div><div class=\"row-ctl\">"
        << "<input id=\"save-host-in\" type=\"text\" placeholder=\"example.com\" style=\"width:220px\">"
        << "<button type=\"button\" class=\"btn btn-primary\" onclick=\"const v=document.getElementById('save-host-in').value.trim();if(v)post('site_save:'+v);\">Save site</button></div></div>"
        << "</div>";
    return out.str();
}

// ==================== READING LIST PAGE ====================
// horeyeus://reading — pages saved with Ctrl+Shift+D. Unread first; the buttons talk to the browser through the
// privileged bridge (reading_toggle / reading_remove / reading_open). Looks like the bookmarks page in every theme.
inline std::string build_reading_page_html(const ReadingList& list, const UserConfig& cfg,
                                           long long now = static_cast<long long>(std::time(nullptr))) {
    const auto pal = cfg.palette();
    std::vector<const ReadingItem*> order;
    for (const auto& i : list.items()) if (!i.read) order.push_back(&i);
    const size_t unread = order.size();
    for (const auto& i : list.items()) if (i.read) order.push_back(&i);
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Reading list // Prowseir</title><style>" << page_base_css(pal)
        << R"READING(
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin-bottom:16px}
.tools input[type=search]{flex:1;min-width:200px}
.item{display:flex;align-items:center;gap:16px;margin-bottom:8px;padding:12px 16px}.item[hidden]{display:none}
.item.is-read .link{color:var(--muted);font-weight:400}
.item .tile-icon{width:40px;height:40px;font-size:15px;flex:none;border-radius:var(--r-ctl)}
.item.is-read .tile-icon{color:var(--muted)}
.copy{min-width:0;flex:1}.link{display:block;font-weight:500;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:var(--fg);text-decoration:none}.link:hover{color:var(--accent)}
.meta{display:flex;flex-wrap:wrap;gap:8px;align-items:center;font-size:12px;color:var(--muted);margin-top:2px}
.row-btns{display:flex;gap:8px;flex:none}
@media (max-width:560px){.item{flex-wrap:wrap}.row-btns{width:100%;justify-content:flex-end}}
)READING"
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << R"READING(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
function rowUrl(el){return el.closest('[data-reading]').dataset.url;}
function readingToggle(btn){post('reading_toggle:'+rowUrl(btn));}
function readingRemove(btn){post('reading_remove:'+rowUrl(btn));}
function readingOpenOffline(btn){post('reading-open-offline:'+JSON.stringify({url:rowUrl(btn)}));}
function readingOpened(a){post('reading_open:'+rowUrl(a));}
let readingMode='all';
function setReadingFilter(m){readingMode=m;document.querySelectorAll('[data-rfilter]').forEach(b=>b.setAttribute('aria-pressed',b.dataset.rfilter===m?'true':'false'));filterReading();}
function filterReading(){const q=document.getElementById('reading-search').value.trim().toLocaleLowerCase();const rows=Array.from(document.querySelectorAll('[data-reading]'));let shown=0;rows.forEach(r=>{r.hidden=!r.querySelector('.copy').textContent.toLocaleLowerCase().includes(q)||(readingMode==='unread'&&r.classList.contains('is-read'));if(!r.hidden)shown++;});document.getElementById('reading-status').textContent=(q||readingMode==='unread')?shown+' of '+rows.length+' items match':document.getElementById('reading-status').dataset.all;const e=document.getElementById('reading-nomatch');e.hidden=!(rows.length&&shown===0);}
)READING"
        << "</script></head><body><main class=\"page\"><header class=\"page-head\"><div class=\"brand\">" << art::img("mascot/reading", pal.is_light, 112, 91)
        << "<div><h1>Reading list</h1>"
        << "<p>Pages you saved to read later. Press <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>D</kbd> on any page to add it.</p></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://bookmarks/\">Bookmarks</a></div></header>";
    if (!order.empty()) {
        const std::string summary = std::to_string(unread) + " unread, " + std::to_string(order.size() - unread) + " read";
        out << "<section aria-label=\"Find saved pages\"><div class=\"tools\"><label class=\"sr-only\" for=\"reading-search\">Search the reading list</label>"
            << "<input id=\"reading-search\" class=\"input\" type=\"search\" autocomplete=\"off\" placeholder=\"Search titles and addresses\" "
            << "oninput=\"filterReading()\" onkeydown=\"if(event.key==='Escape'){this.value='';filterReading();}\">"
            << "<div class=\"segmented\" role=\"group\" aria-label=\"Show\"><button type=\"button\" data-rfilter=\"unread\" aria-pressed=\"false\" onclick=\"setReadingFilter('unread')\">Unread</button>"
            << "<button type=\"button\" data-rfilter=\"all\" aria-pressed=\"true\" onclick=\"setReadingFilter('all')\">All</button></div></div>"
            << "<p class=\"muted\" id=\"reading-status\" role=\"status\" aria-live=\"polite\" data-all=\"" << extra_html_escape(summary) << "\">"
            << extra_html_escape(summary) << "</p></section>";
    }
    out << "<section id=\"reading-items\" aria-label=\"Saved pages\">";
    for (const ReadingItem* it : order) {
        const std::string shown = it->title.empty() ? it->url : it->title;
        const std::string host = site_modes::host_of_url(it->url);
        std::string letter = "?";
        for (char c : host.empty() ? shown : host)
            if (std::isalnum(static_cast<unsigned char>(c))) { letter.assign(1, static_cast<char>(std::toupper(static_cast<unsigned char>(c)))); break; }
        const bool offline = !list.offline_path_of(it->url).empty();
        out << "<article class=\"card item" << (it->read ? " is-read" : "") << "\" data-reading data-url=\"" << extra_html_escape(it->url) << "\">"
            << "<span class=\"tile-icon\" aria-hidden=\"true\">" << extra_html_escape(letter) << "</span><div class=\"copy\">"
            << "<a class=\"link\" href=\"" << extra_html_escape(it->url) << "\" onclick=\"readingOpened(this)\" onauxclick=\"readingOpened(this)\">"
            << extra_html_escape(shown) << "</a><div class=\"meta\"><span>" << extra_html_escape(host.empty() ? it->url : host)
            << "</span>" << (it->words > 0 ? "<span>&middot;</span><span>" + extra_html_escape(reading_minutes_text(it->words)) + "</span>" : std::string())
            << "<span>&middot;</span><span>added " << extra_html_escape(reading_age_text(now, it->added)) << "</span>"
            << (it->read ? "<span class=\"badge\">Read</span>" : "<span class=\"badge badge-acc\">Unread</span>")
            << (offline ? "<span class=\"badge\">Saved offline</span>" : std::string()) << "</div></div>"
            << "<div class=\"row-btns\">"
            << (offline ? "<button class=\"btn btn-sm\" onclick=\"readingOpenOffline(this)\" aria-label=\"Open offline copy: " + extra_html_escape(shown) + "\">Open offline copy</button>"
                        : std::string())
            << "<button class=\"btn btn-sm\" onclick=\"readingToggle(this)\" aria-label=\""
            << (it->read ? "Mark unread: " : "Mark read: ") << extra_html_escape(shown) << "\">" << (it->read ? "Mark unread" : "Mark read") << "</button>"
            << "<button class=\"btn btn-del btn-sm\" onclick=\"readingRemove(this)\" aria-label=\"Remove from reading list: " << extra_html_escape(shown)
            << "\">Remove</button></div></article>";
    }
    out << "</section>";
    if (order.empty())
        out << "<div class=\"empty\">" << art::img("empty/reading", pal.is_light, 220, 132) << "<p class=\"empty-title\">Nothing saved yet</p><p class=\"muted\">Press Ctrl+Shift+D on any page to read it later.</p>"
            << "<p class=\"muted\" id=\"reading-empty-hint\">Use the reading list button or the command palette (Ctrl+K) to add the current page.</p></div>";
    else
        out << "<div class=\"empty\" id=\"reading-nomatch\" hidden>" << art::img("empty/search", pal.is_light, 220, 132) << "<p class=\"empty-title\">No matches</p><p class=\"muted\">No saved page matches your search. Try a different title or address.</p></div>";
    out << "<footer>" << "<span>Prowseir &middot; Reading list</span><span>by roman a. s. arco</span></footer></main>" << slash_focus_script("reading-search") << "</body></html>";
    return out.str();
}

// ==================== PASSKEYS PAGE ====================
// horeyeus://passkeys — list / delete Prowseir Passkeys (deletes go through the privileged bridge).
inline std::string build_passkeys_page_html(const std::vector<passkeys::PasskeyEntry>& entries,
                                            const UserConfig& cfg,
                                            const std::string& load_error = "") {
    const auto pal = cfg.palette();
#if defined(__APPLE__)
    const char* tagline = "Built-in passkey authenticator &middot; private keys stay in your Mac keychain";
    const char* empty_hint = "after you confirm with Touch ID or your Mac login password";
    const char* about =
        "Each use is confirmed with Touch ID or your Mac login password. The private keys live in your Mac keychain "
        "(the Secure Enclave when the system allows it); passkeys.json only lists them.";
#else
    const char* tagline = "Built-in passkey authenticator &middot; keys stay on this computer, locked by your passkey PIN";
    const char* empty_hint = "after you confirm with your passkey PIN";
    const char* about =
        "The private keys in passkeys.json are encrypted with a key derived from your passkey PIN and, when your desktop "
        "has a system keyring (GNOME Keyring, KWallet), a secret kept in that keyring. That is only as strong as the PIN: "
        "someone who copies passkeys.json (and, if one is used, your unlocked keyring) can try to guess the PIN offline, so "
        "use a long one. Without a keyring the PIN must be at least 8 characters and not only digits. "
        "Forgetting the passkey PIN means these passkeys cannot be used again; delete them and create new ones. "
        "Five wrong PINs lock Prowseir Passkeys for 60 seconds.";
#endif
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Passkeys // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function delPasskey(btn){const id=btn.dataset.id,site=btn.dataset.site;"
        << "if(!/^[A-Za-z0-9_-]{1,200}$/.test(id))return;"
        << "if(confirm('Delete this passkey for '+site+'? You will not be able to sign in with it again.'))post('passkey_delete:'+id);}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/wink", pal.is_light, 112, 91)
        << "<div><h1>Prowseir Passkeys</h1>"
        << "<div class=\"muted\">" << tagline << "</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a></div></header>"
        << "<section class=\"card\"><h2>Saved passkeys (" << entries.size() << ")</h2>";
    if (!load_error.empty()) {
        out << "<p class=\"muted\">Could not read the passkey store: " << extra_html_escape(load_error) << "</p>";
    } else if (entries.empty()) {
        out << "<div class=\"empty\">" << art::img("privacy/identity", pal.is_light, 220, 132) << "<p class=\"empty-title\">No passkeys yet</p><p class=\"muted\">Sites that support passkeys will offer to create one when you sign in. "
            << "Prowseir Passkeys then creates it here " << empty_hint << ".</p></div>";
    } else {
        for (const auto& e : entries) {
            char when[32] = "unknown";
            const std::time_t t = static_cast<std::time_t>(e.created_at);
            std::tm tmv{};
#if defined(_WIN32)
            if (e.created_at > 0 && gmtime_s(&tmv, &t) == 0) std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M UTC", &tmv);
#else
            if (e.created_at > 0 && gmtime_r(&t, &tmv)) std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M UTC", &tmv);
#endif
            out << "<div class=\"row\"><div>"
                << "<strong>" << extra_html_escape(e.rp_id) << "</strong> "
                << "<span class=\"badge\">" << extra_html_escape(passkeys::account_label(e.user_name, e.display_name)) << "</span>"
                << "<div class=\"muted\" style=\"margin-top:4px;\">Created " << when << " &middot; used " << e.sign_count << " time(s)</div>"
                << "</div><div class=\"actions\">"
                << "<button type=\"button\" class=\"btn btn-del\" data-id=\"" << extra_html_escape(e.cred_id)
                << "\" data-site=\"" << extra_html_escape(e.rp_id) << "\" onclick=\"delPasskey(this)\">Delete</button>"
                << "</div></div>";
        }
    }
    out << "</section><section class=\"card\"><h2>About</h2><p class=\"muted\">"
        << "Passkeys are bound to the site they were made for and work in normal, Isolation and Tor tabs. "
        << about << "</p></section>"
        << "<footer><span>Prowseir &middot; Passkeys</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

// ==================== PASSWORDS PAGE ====================
// horeyeus://passwords — password vault (all actions go through the privileged bridge). Stored
// passwords are never written into the page; they only leave the vault through "Fill password".
// Which saved passwords are worth a look. Entry ids only: a password is never put into the page for this.
// Script the browser runs on horeyeus://passwords to answer totp-refresh:{"id":..}: shows `code` (exactly 6 digits)
// for `seconds_left` seconds (1..30) on the entry with that id. "" when the code is not 6 digits, so nothing odd
// is ever pushed into the page.
inline std::string build_totp_code_js(const std::string& id, const std::string& code, int seconds_left) {
    if (code.size() != 6) return std::string();
    for (char c : code) if (c < '0' || c > '9') return std::string();
    const int left = seconds_left < 1 ? 1 : (seconds_left > 30 ? 30 : seconds_left);
    return "if(window.__totpCode)window.__totpCode(" + extra_json_string(id) + "," + extra_json_string(code) + "," + std::to_string(left) + ");";
}

struct PasswordHealth {
    std::vector<std::string> reused;  // ids of entries whose password is used more than once
    std::vector<std::string> weak;    // ids of entries with a weak password
};

// health (optional): adds "Reused" / "Weak" badges and a "Needs attention (N)" filter. addresses_json (optional): the saved
// address profile as a JSON object {"name","email","phone","street","city","postcode","country"}; it is handed to the page as one
// string literal and filled into the fields with .value, so nothing in it can act as markup or script.
inline std::string build_passwords_page_html(bool exists, bool unlocked, const std::vector<VaultEntry>& entries,
                                             const UserConfig& cfg, const std::string& load_error = "",
                                             const PasswordHealth* health = nullptr, const std::string& addresses_json = "") {
    const auto in_list = [](const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    size_t attention = 0;
    if (health)
        for (const auto& e : entries) if (in_list(health->reused, e.id) || in_list(health->weak, e.id)) ++attention;
    // Generator controls shared by the add and the edit form (the password field is the form's "pass").
    const std::string gen_controls =
        "<span class=\"pwgen\"><button type=\"button\" class=\"btn btn-sm\" onclick=\"pwGen(this)\">Generate</button>"
        "<label class=\"muted\">Length <input type=\"number\" name=\"pwlen\" min=\"8\" max=\"64\" value=\"20\" aria-label=\"Password length\"></label>"
        "<label class=\"muted\"><input type=\"checkbox\" name=\"pwsym\" checked> Symbols</label>"
        "<span class=\"muted pw-strength\" aria-live=\"polite\"></span></span>";
    const bool off = !cfg.password_manager_enabled;
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Passwords // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "form.vf{display:flex;gap:8px;flex-wrap:wrap;align-items:center;width:100%;}"
        << "form.vf input{flex:1;min-width:180px;width:auto!important;}form.vf[hidden]{display:none;}"
        << ".art-split h2{font-size:16px;margin:0 0 12px}.art-split p{margin:0 0 12px}"
        << ".pwgen{display:flex;gap:8px;align-items:center;flex-wrap:wrap;width:100%}.pwgen label{display:flex;gap:6px;align-items:center}"
        << ".pwgen input[type=number]{flex:none;min-width:0;width:72px!important}.pwgen input[type=checkbox]{flex:none;min-width:0;width:auto!important}"
        << ".addr-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:8px;margin-bottom:12px}"
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "const E=encodeURIComponent;"
        << "function vCreate(f){const a=f.master.value,b=f.again.value;"
        << "if([...a].length<8){alert('Use at least 8 characters.');return false;}"
        << "if(a!==b){alert('The two passwords differ.');return false;}post('vault_create:'+E(a));return false;}"
        << "function vUnlock(f){if(f.master.value)post('vault_unlock:'+E(f.master.value));return false;}"
        << "function vAdd(f){post('vault_add:'+E(f.host.value)+'&'+E(f.user.value)+'&'+E(f.pass.value));return false;}"
        << "function vSave(f){post('vault_update:'+E(f.dataset.id)+'&'+E(f.host.value)+'&'+E(f.user.value)+'&'+E(f.pass.value));return false;}"
        << "function vEdit(b){const f=b.closest('.row').querySelector('form');f.hidden=!f.hidden;if(!f.hidden)f.user.focus();}"
        << "function vDelete(b){if(confirm('Delete the password for '+b.dataset.site+'?'))post('vault_delete:'+b.dataset.id);}"
        << "function pwFilter(){var q=(document.getElementById('pw-q').value||'').toLowerCase().trim(),rows=document.querySelectorAll('[data-pw]'),n=0;"
        << "var at=document.getElementById('pw-attn'),only=!!(at&&at.checked);"
        << "rows.forEach(function(r){var ok=(!q||r.firstElementChild.textContent.toLowerCase().indexOf(q)>=0)&&(!only||r.hasAttribute('data-attn'));r.style.display=ok?'':'none';if(ok)n++;});"
        << "var nm=document.getElementById('pw-nomatch');nm.hidden=!(rows.length&&n===0);"
        << "if(!nm.hidden)document.getElementById('pw-nomatch-t').textContent=q?'No matches for \u201c'+q+'\u201d':'Nothing needs attention';}"
        // Export: the button only opens the warning; "vault-export" is posted by "Export anyway". The browser asks where to save.
        << "function pwExportAsk(){document.getElementById('pw-export').hidden=true;var w=document.getElementById('pw-export-warn');w.hidden=false;document.getElementById('pw-export-cancel').focus();}"
        << "function pwExportCancel(){document.getElementById('pw-export-warn').hidden=true;var b=document.getElementById('pw-export');b.hidden=false;b.focus();}"
        << "function pwExportGo(){pwExportCancel();post('vault-export');}"
        << "document.addEventListener('keydown',function(e){var w=document.getElementById('pw-export-warn');if(e.key==='Escape'&&w&&!w.hidden)pwExportCancel();});"
        << "function pwClearSearch(){var i=document.getElementById('pw-q');i.value='';pwFilter();i.focus();}"
        // Password generator: the browser makes the password (password-generate:{"length":N,"symbols":bool}) and calls
        // window.__pwGenerated(pw) with it; it is put into the password field of the form whose Generate was pressed.
        << "var PW_FORM=null;"
        << "function pwStrength(f){var el=f.querySelector('.pw-strength'),v=f.pass.value;if(!el)return;if(!v){el.textContent='';return;}"
        << "var c=(/[a-z]/.test(v)?1:0)+(/[A-Z]/.test(v)?1:0)+(/[0-9]/.test(v)?1:0)+(/[^A-Za-z0-9]/.test(v)?1:0),L=[...v].length;"
        << "var t=(L<8||c<2)?'Weak':(L<12||c<3)?'Fair':L<16?'Strong':'Very strong';el.textContent='Strength: '+t;}"
        << "function pwGen(b){var f=b.closest('form'),n=parseInt(f.pwlen.value,10);if(!(n>=8))n=8;if(n>64)n=64;f.pwlen.value=n;PW_FORM=f;"
        << "post('password-generate:'+JSON.stringify({length:n,symbols:!!f.pwsym.checked}));}"
        << "window.__pwGenerated=function(pw){var f=PW_FORM;if(!f||typeof pw!=='string')return;f.pass.value=pw;f.pass.type='text';pwStrength(f);};"
        << "document.addEventListener('input',function(e){var t=e.target;if(t&&t.name==='pass'&&t.form)pwStrength(t.form);});"
        // Two-factor codes. Entries with a secret get a [data-totp-id] block; the browser answers each
        // totp-refresh:{"id":..} with window.__totpCode(id,code,secondsLeft). Secrets never reach this page.
        << "function totpCopyText(t,ok){function fb(){var a=document.createElement('textarea');a.value=t;a.style.position='fixed';a.style.opacity='0';document.body.appendChild(a);a.select();"
        << "var r=false;try{r=document.execCommand('copy');}catch(_){}document.body.removeChild(a);if(r)ok();}"
        << "try{navigator.clipboard.writeText(t).then(ok,fb);}catch(_){fb();}}"
        << "function totpCopy(b){var el=b.closest('[data-totp-id]'),c=el&&el.dataset.code;if(!c)return;"
        << "totpCopyText(c,function(){b.textContent='Copied';setTimeout(function(){b.textContent='Copy';},1500);});}"
        << "window.__totpCode=function(id,code,left){if(typeof id!=='string'||typeof code!=='string'||!/^[0-9]{6}$/.test(code))return;"
        << "var n=parseInt(left,10);if(!(n>=1))n=1;if(n>30)n=30;"
        << "document.querySelectorAll('[data-totp-id]').forEach(function(el){if(el.dataset.totpId!==id)return;"
        << "el.querySelector('.totp-code').textContent=code.slice(0,3)+' '+code.slice(3);el.dataset.code=code;el.dataset.until=String(Date.now()+n*1000);"
        << "el.querySelector('button').disabled=false;});totpTick();};"
        << "function totpTick(){var now=Date.now();document.querySelectorAll('[data-totp-id]').forEach(function(el){var left=Math.ceil(((+el.dataset.until||0)-now)/1000);"
        << "var lt=el.querySelector('.totp-left');if(left>0){lt.textContent=left+' s';return;}"
        << "if(el.dataset.code){el.dataset.code='';el.querySelector('.totp-code').textContent='------';el.querySelector('button').disabled=true;}lt.textContent='';"
        << "if(!document.hidden&&now-(+el.dataset.asked||0)>3000){el.dataset.asked=String(now);post('totp-refresh:'+JSON.stringify({id:el.dataset.totpId}));}});}"
        << "setInterval(totpTick,1000);document.addEventListener('DOMContentLoaded',totpTick);"
        << "function totpSet(b){var f=b.closest('form'),v=f.totp.value.trim();"
        << "if(!v){alert('Paste the 2FA secret or an otpauth:// link first.');return;}post('totp-set:'+JSON.stringify({id:f.dataset.id,secret:v}));f.totp.value='';}"
        << "function totpRemove(b){var f=b.closest('form');if(confirm('Remove the 2FA secret for '+b.dataset.site+'?'))post('totp-set:'+JSON.stringify({id:f.dataset.id,secret:''}));}"
        // Addresses (one profile): fill from the saved JSON, save as JSON, delete.
        << "var ADDR_FIELDS=['name','email','phone','street','city','postcode','country'];"
        << "function addrFill(json){try{var o=JSON.parse(json||'{}')||{};ADDR_FIELDS.forEach(function(k){var i=document.getElementById('addr-'+k);if(i&&typeof o[k]==='string')i.value=o[k];});}catch(_){}}"
        << "function addrSave(){var o={};ADDR_FIELDS.forEach(function(k){var i=document.getElementById('addr-'+k);o[k]=i?i.value.trim():'';});post('autofill-save:'+JSON.stringify(o));}"
        << "function addrDelete(){ADDR_FIELDS.forEach(function(k){var i=document.getElementById('addr-'+k);if(i)i.value='';});post('autofill-delete');}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/private", pal.is_light, 112, 91)
        << "<div><h1>Prowseir Passwords</h1>"
        << "<div class=\"muted\">Encrypted on this computer &middot; locked by your master password</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>";
    if (unlocked && !off) out << "<button type=\"button\" class=\"btn\" onclick=\"post('vault_lock:')\">Lock</button>";
    out << "</div></header>";
    if (off) {
        out << "<section class=\"card art-split\">" << art::img("privacy/hidden", pal.is_light, 180, 108)
            << "<div><h2 class=\"card-title\">Password manager is turned off</h2><p class=\"muted\">Your saved passwords "
            << "are kept, encrypted, on this computer. <a href=\"horeyeus://extensions/\">Turn it on in Extensions</a> "
            << "to use them.</p></div></section></main></body></html>";
        return out.str();
    }
    if (!exists) {
        out << "<section class=\"card art-split\">" << art::img("privacy/protected", pal.is_light, 180, 108)
            << "<div><h2 class=\"card-title\">Create your vault</h2>"
            << "<p class=\"muted\">Choose a master password of 8 or more characters. It cannot be recovered.</p>"
            << "<form class=\"vf\" onsubmit=\"return vCreate(this)\">"
            << "<input type=\"password\" name=\"master\" placeholder=\"Master password\" autocomplete=\"off\" autofocus>"
            << "<input type=\"password\" name=\"again\" placeholder=\"Repeat master password\" autocomplete=\"off\">"
            << "<button type=\"submit\" class=\"btn btn-primary\">Create vault</button></form></div></section>";
    } else if (!unlocked) {
        out << "<section class=\"card art-split\">" << art::img("privacy/secure", pal.is_light, 180, 108)
            << "<div><h2 class=\"card-title\">Vault locked</h2><form class=\"vf\" onsubmit=\"return vUnlock(this)\">"
            << "<input type=\"password\" name=\"master\" placeholder=\"Master password\" autocomplete=\"off\" autofocus>"
            << "<button type=\"submit\" class=\"btn btn-primary\">Unlock</button></form></div></section>";
    } else {
        out << "<section class=\"card\"><h2>Add a password</h2><form class=\"vf\" onsubmit=\"return vAdd(this)\">"
            << "<input type=\"text\" name=\"host\" placeholder=\"Site, e.g. example.com\" autocomplete=\"off\" required autofocus>"
            << "<input type=\"text\" name=\"user\" placeholder=\"Username\" autocomplete=\"off\">"
            << "<input type=\"password\" name=\"pass\" placeholder=\"Password\" autocomplete=\"off\" required>"
            << gen_controls
            << "<button type=\"submit\" class=\"btn btn-primary\">Add</button></form></section>"
            << "<section class=\"card\"><h2>Saved passwords (" << entries.size() << ")</h2>";
        if (!entries.empty() && load_error.empty())
            out << "<div style=\"margin-bottom:12px;\"><button type=\"button\" class=\"btn\" id=\"pw-export\" onclick=\"pwExportAsk()\">Export to CSV&hellip;</button>"
                << "<div id=\"pw-export-warn\" role=\"alert\" hidden><p>This file will contain your passwords in plain text.</p>"
                << "<p class=\"muted\">Anyone who gets the file can read every password in it. Keep it somewhere safe and delete it when you are done.</p>"
                << "<div class=\"actions\"><button type=\"button\" class=\"btn btn-del\" onclick=\"pwExportGo()\">Export anyway</button>"
                << "<button type=\"button\" class=\"btn\" id=\"pw-export-cancel\" onclick=\"pwExportCancel()\">Cancel</button></div></div></div>"
                << "<div style=\"margin-bottom:12px;\"><input id=\"pw-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search saved passwords\" "
                << "aria-label=\"Search saved passwords\" oninput=\"pwFilter()\">";
        if (health && !entries.empty() && load_error.empty())
            out << "<label class=\"muted\" style=\"display:flex;gap:6px;align-items:center;margin-top:8px\"><input type=\"checkbox\" id=\"pw-attn\" onchange=\"pwFilter()\"> "
                << "<span>Needs attention (" << attention << ")</span></label>";
        if (!entries.empty() && load_error.empty()) out << "</div>";
        if (!load_error.empty()) out << "<p class=\"muted\">" << extra_html_escape(load_error) << "</p>";
        else if (entries.empty()) out << "<div class=\"empty\">" << art::img("empty/passwords", pal.is_light, 220, 132) << "<p class=\"empty-title\">No saved passwords yet</p><p class=\"muted\">Add a site above and it is kept here, encrypted.</p>"
                                       << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://import/#csv-import\">Import from a CSV file</a>"
                                       << "<a class=\"btn\" href=\"horeyeus://import/\">Import from another browser</a></div></div>";
        for (const auto& e : entries) {
            const std::string id = extra_html_escape(e.id), host = extra_html_escape(e.host), user = extra_html_escape(e.username);
            const bool is_reused = health && in_list(health->reused, e.id), is_weak = health && in_list(health->weak, e.id);
            out << "<div class=\"row\" data-pw" << (is_reused || is_weak ? " data-attn" : "") << "><div><strong>" << host << "</strong> "
                << "<span class=\"badge\">" << (user.empty() ? std::string("no username") : user) << "</span>"
                << (is_reused ? " <span class=\"badge\" data-health=\"reused\">Reused</span>" : "")
                << (is_weak ? " <span class=\"badge\" data-health=\"weak\">Weak</span>" : "") << "</div>"
                << (e.has_totp() ? "<div class=\"muted\" data-totp-id=\"" + id + "\"><span class=\"badge\">2FA</span> <code class=\"totp-code\" aria-label=\"Two-factor code\">------</code> "
                                   "<span class=\"totp-left\" aria-hidden=\"true\"></span> <button type=\"button\" class=\"btn btn-sm\" onclick=\"totpCopy(this)\" disabled>Copy</button></div>"
                                 : std::string())
                << "<div class=\"actions\"><button type=\"button\" class=\"btn\" onclick=\"vEdit(this)\">Edit</button>"
                << "<button type=\"button\" class=\"btn btn-del\" data-id=\"" << id << "\" data-site=\"" << host
                << "\" onclick=\"vDelete(this)\">Delete</button></div>"
                << "<form class=\"vf\" hidden data-id=\"" << id << "\" onsubmit=\"return vSave(this)\">"
                << "<input type=\"text\" name=\"host\" value=\"" << host << "\" autocomplete=\"off\" required>"
                << "<input type=\"text\" name=\"user\" value=\"" << user << "\" autocomplete=\"off\">"
                << "<input type=\"password\" name=\"pass\" placeholder=\"New password (empty keeps it)\" autocomplete=\"off\">"
                << gen_controls
                << "<button type=\"submit\" class=\"btn\">Save</button>"
                << "<input type=\"password\" name=\"totp\" placeholder=\"" << (e.has_totp() ? "Replace the 2FA secret" : "Add 2FA secret or otpauth:// link")
                << "\" aria-label=\"2FA secret or otpauth link\" autocomplete=\"off\" onkeydown=\"if(event.key==='Enter'){event.preventDefault();totpSet(this);}\">"
                << "<button type=\"button\" class=\"btn\" onclick=\"totpSet(this)\">" << (e.has_totp() ? "Replace 2FA" : "Add 2FA") << "</button>"
                << (e.has_totp() ? "<button type=\"button\" class=\"btn btn-del\" data-site=\"" + host + "\" onclick=\"totpRemove(this)\">Remove 2FA</button>" : std::string())
                << "</form></div>";
        }
        if (!entries.empty() && load_error.empty())
            out << "<div class=\"empty\" id=\"pw-nomatch\" hidden><p class=\"empty-title\" id=\"pw-nomatch-t\"></p>"
                << "<p class=\"muted\"><a href=\"#\" onclick=\"pwClearSearch();return false\">Clear search</a></p></div>";
        out << "</section>";
        // One address profile for filling forms: stored by the browser, shown here as plain fields.
        static const struct { const char* key; const char* label; } kAddr[] = {{"name", "Full name"}, {"email", "Email"}, {"phone", "Phone"},
            {"street", "Street"}, {"city", "City"}, {"postcode", "Postcode"}, {"country", "Country"}};
        out << "<section class=\"card\" id=\"addresses\"><h2>Addresses</h2>"
            << "<p class=\"muted\">One address profile that can be used to fill forms. It stays on this computer.</p><div class=\"addr-grid\">";
        for (const auto& f : kAddr)
            out << "<label class=\"muted\">" << f.label << "<input id=\"addr-" << f.key << "\" type=\"text\" autocomplete=\"off\" aria-label=\"" << f.label << "\"></label>";
        out << "</div><div class=\"actions\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"addrSave()\">Save</button>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"addrDelete()\">Delete</button></div>"
            << "<script>addrFill(" << extra_json_string(addresses_json) << ");</script></section>";
    }
    out << "<section class=\"card\"><h2>About</h2><p class=\"muted\">"
        << "Nothing is filled or saved automatically. On an https page use the menu: Page &rarr; Fill password on this page "
        << "(exact site name only). The vault stays unlocked until you press Lock or close the browser.</p></section>"
        << "<footer><span>Prowseir &middot; Passwords</span><span>by roman a. s. arco</span></footer>"
        << "</main>" << slash_focus_script("pw-q") << "</body></html>";
    return out.str();
}

// "bookmarks, history and passwords" for the kinds that are set; "" when none is.
inline std::string import_what_text(bool bookmarks, bool history, bool passwords) {
    std::vector<std::string> k;
    if (bookmarks) k.push_back("bookmarks");
    if (history) k.push_back("history");
    if (passwords) k.push_back("passwords");
    std::string r;
    for (size_t i = 0; i < k.size(); ++i) r += (i == 0 ? "" : (i + 1 == k.size() ? " and " : ", ")) + k[i];
    return r;
}

// The browsers data_import::detect_profiles() looks for (the names it puts in SourceProfile::browser).
inline const std::vector<std::string>& import_known_browsers() {
    static const std::vector<std::string> k = {"Google Chrome", "Chromium", "Brave", "Microsoft Edge", "Vivaldi", "Opera",
                                               "Firefox", "LibreWolf", "Floorp", "Zen"};
    return k;
}

// ==================== IMPORT PAGE ====================
// horeyeus://import — import bookmarks, history and saved passwords from other installed browsers.
// Profile detection happens in native code; the list is passed in. All actions go through the privileged
// bridge. Passwords are only importable on Linux with the vault unlocked.
inline std::string build_import_page_html(const std::vector<data_import::SourceProfile>& profiles,
                                          const UserConfig& cfg, bool vault_available, bool vault_unlocked,
                                          const std::string& status = "") {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Import data // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << ".src{display:flex;align-items:flex-start;gap:10px;padding:10px;border-radius:10px;}"
        << ".src:hover{background:rgba(127,127,127,.08);}.src .meta{flex:1;}"
        << ".what{display:flex;gap:16px;flex-wrap:wrap;margin:8px 0;}"
        << ".what label{display:flex;align-items:center;gap:6px;}"
        << "textarea.csv{width:100%;min-height:120px;font-family:monospace;}"
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "const E=encodeURIComponent;"
        << "function runImport(){const r=document.querySelector('input[name=src]:checked');"
        << "if(!r){alert('Choose a browser profile to import from.');return;}"
        << "let f='';if(document.getElementById('w-bm').checked)f+='b';"
        << "if(document.getElementById('w-hist').checked)f+='h';"
        << "const pw=document.getElementById('w-pass');if(pw&&pw.checked)f+='p';"
        << "if(!f){alert('Choose at least one kind of data to import.');return;}"
        << "post('import_run:'+r.value+'&'+f);}"
        << "function updImportBtn(){const b=document.getElementById('import-btn');if(!b)return;const r=document.querySelector('input[name=src]:checked');"
        << "const has=r?(r.dataset.has||''):'';const want=[];"
        << "if(document.getElementById('w-bm').checked&&has.includes('b'))want.push('bookmarks');"
        << "if(document.getElementById('w-hist').checked&&has.includes('h'))want.push('history');"
        << "const pw=document.getElementById('w-pass');if(pw&&pw.checked&&has.includes('p'))want.push('passwords');"
        << "if(!want.length){b.textContent='Choose what to import';return;}"
        << "const last=want.pop();b.textContent='Import '+(want.length?want.join(', ')+' and '+last:last)+(r&&r.dataset.browser?' from '+r.dataset.browser:'');}";
    // The CSV helpers (and the import_csv: message) exist only where a vault can store the passwords.
    if (vault_available)
        out << "function importCsv(){const t=document.getElementById('csv-box').value;"
            << "if(!t.trim()){alert('Paste a passwords CSV, or choose a file.');return;}post('import_csv:'+E(t));}"
            << "function loadCsvFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;"
            << "const r=new FileReader();r.onload=()=>{document.getElementById('csv-box').value=String(r.result||'');};r.readAsText(f);}";
    // The browser calls this with the result text of an HTML bookmarks import, e.g. "Imported 12 bookmarks into folder Imported".
    out << "window.__importDone=function(t){var e=document.getElementById('import-done');if(!e)return;e.textContent=String(t==null?'':t);e.hidden=!e.textContent;};"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/private", pal.is_light, 112, 91)
        << "<div><h1>Import your data</h1>"
        << "<div class=\"muted\">Bring bookmarks, history and saved passwords over from another browser</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a></div></header>";

    if (!status.empty())
        out << "<section class=\"card\"><p>" << extra_html_escape(status) << "</p></section>";

    out << "<section class=\"card\" id=\"bookmarks-html\"><h2>Bookmarks from an HTML file</h2>"
        << "<p class=\"muted\">Every browser can export its bookmarks as an HTML file. Choose that file to add them to Prowseir.</p>"
        << "<div class=\"actions\"><button type=\"button\" class=\"btn btn-primary\" onclick=\"post('import-bookmarks-html')\">Import bookmarks from an HTML file&hellip;</button></div>"
        << "<p id=\"import-done\" role=\"status\" aria-live=\"polite\" hidden></p></section>";
    out << "<section class=\"card\"><h2>Browsers found on this computer</h2>";
    // Browsers with no profile get a muted "Not installed" row, so every supported browser shows a state.
    const auto not_installed_rows = [&]() {
        std::string r;
        for (const auto& name : import_known_browsers()) {
            bool found = false;
            for (const auto& p : profiles) found = found || p.browser == name;
            if (!found)
                r += "<div class=\"src\"><div class=\"meta\"><strong>" + extra_html_escape(name) +
                     "</strong> <span class=\"muted\">&middot; Not installed</span></div></div>";
        }
        return r;
    };
    if (profiles.empty()) {
        out << "<div class=\"empty\">" << art::img("empty/history", pal.is_light, 220, 132)
            << "<p class=\"empty-title\">No other browsers detected</p>"
            << "<p class=\"muted\">Chrome, Chromium, Brave, Edge, Vivaldi, Opera, Firefox, LibreWolf, Floorp and Zen "
            << "are detected automatically. You can still import a passwords CSV below.</p></div>"
            << not_installed_rows();
    } else {
        out << "<form onsubmit=\"return false\">";
        for (size_t i = 0; i < profiles.size(); ++i) {
            const auto& p = profiles[i];
            std::string tags;
            if (p.has_bookmarks) tags += "<span class=\"badge\">bookmarks</span> ";
            if (p.has_history) tags += "<span class=\"badge\">history</span> ";
            if (p.has_passwords) tags += "<span class=\"badge\">passwords</span> ";
            const std::string has = std::string(p.has_bookmarks ? "b" : "") + (p.has_history ? "h" : "") + (p.has_passwords ? "p" : "");
            out << "<label class=\"src\"><input type=\"radio\" name=\"src\" value=\"" << i << "\" data-has=\"" << has
                << "\" data-browser=\"" << extra_html_escape(p.browser) << "\" onchange=\"updImportBtn()\""
                << (i == 0 ? " checked" : "") << "><div class=\"meta\"><strong>" << extra_html_escape(p.browser)
                << "</strong> <span class=\"muted\">&middot; Found profile: " << extra_html_escape(p.profile_label)
                << "</span><div>" << tags << "</div></div></label>";
        }
        out << not_installed_rows();
        out << "<div class=\"what\"><label><input type=\"checkbox\" id=\"w-bm\" checked onchange=\"updImportBtn()\"> Bookmarks</label>"
            << "<label><input type=\"checkbox\" id=\"w-hist\" checked onchange=\"updImportBtn()\"> History</label>";
        if (vault_available)
            out << "<label><input type=\"checkbox\" id=\"w-pass\"" << (vault_unlocked ? "" : " disabled")
                << " onchange=\"updImportBtn()\"> Passwords" << (vault_unlocked ? "" : " (unlock the vault first)") << "</label>";
        const auto& p0 = profiles[0];
        const std::string first_what = import_what_text(p0.has_bookmarks, p0.has_history, false);
        out << "</div><button type=\"button\" id=\"import-btn\" class=\"btn btn-primary\" onclick=\"runImport()\">"
            << extra_html_escape(first_what.empty() ? std::string("Choose what to import") : "Import " + first_what + " from " + p0.browser)
            << "</button></form>";
    }
    out << "</section>";

    if (vault_available) {
        out << "<section class=\"card\" id=\"csv-import\"><h2>Import passwords from a CSV</h2>"
            << "<p class=\"muted\">Works for any browser. In the other browser, export its saved passwords to a CSV "
            << "file, then paste it here or load the file. ";
        if (!vault_unlocked)
            out << "<strong>Unlock your <a href=\"horeyeus://passwords/\">Prowseir vault</a> first.</strong>";
        out << "</p>"
            << "<textarea id=\"csv-box\" class=\"csv\" placeholder=\"name,url,username,password&#10;...\""
            << (vault_unlocked ? "" : " disabled") << "></textarea>"
            << "<div class=\"actions\" style=\"margin-top:8px\">"
            << "<input type=\"file\" accept=\".csv,text/csv\" onchange=\"loadCsvFile(this)\""
            << (vault_unlocked ? "" : " disabled") << ">"
            << "<button type=\"button\" class=\"btn btn-primary\" onclick=\"importCsv()\""
            << (vault_unlocked ? "" : " disabled") << ">Import CSV</button></div></section>";
    }

    out << "<section class=\"card\"><h2>About</h2><p class=\"muted\">"
        << "Bookmarks and history are read from the other browser's own files on this computer; nothing is sent "
        << "anywhere. Bookmark folders are flattened into one list. Imported passwords are stored in your encrypted "
        << "Prowseir vault.</p></section>"
        << "<footer><span>Prowseir &middot; Import</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}


// horeyeus://ai/ : the AI companion (chat, onboarding, settings). All state arrives from native code through
// window.__aiUpdate(status); every model or web string is shown with textContent, never as HTML. Secrets are typed
// into one password field, posted once to native code and never come back.
// panel=true (horeyeus://ai/?panel=1) is the compact layout of the drop-down under the toolbar's AI button (ai_panel.hpp).
inline std::string build_ai_page_html(const UserConfig& cfg, bool panel = false) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>AI // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "#chat{display:flex;flex-direction:column;gap:8px;max-height:46vh;overflow:auto;padding:4px 2px;}"
        << ".m{padding:8px 12px;border-radius:10px;white-space:pre-wrap;word-break:break-word;max-width:92%;}"
        << ".m.user{align-self:flex-end;background:rgba(127,127,127,.18);}.m.ai{align-self:flex-start;background:rgba(127,127,127,.08);}"
        << ".m.file,.m.info{align-self:flex-start;font-size:.9em;opacity:.85;}.m.error{align-self:flex-start;color:#ff6b6b;}"
        << ".row2{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:8px;}"
        << "#msg{flex:1;min-width:200px;}.bar{height:8px;border-radius:4px;background:rgba(127,127,127,.25);overflow:hidden;min-width:140px;flex:1;}"
        << ".bar i{display:block;height:100%;background:currentColor;opacity:.6;}[hidden]{display:none!important;}"
        // Panel layout: the page is one column that fits the panel (about 420 px). The header is one row, the messages scroll and
        // the composer and quick buttons stay pinned at the bottom of the chat card.
        << (panel ? std::string(
            "html,body{height:100%;overflow:hidden;}body{animation:none;}"
            ".wrap{display:flex;flex-direction:column;height:100%;box-sizing:border-box;max-width:none;margin:0;padding:8px;}"
            ".top{flex:0 0 auto;flex-wrap:nowrap;gap:8px;margin-bottom:8px;}.top h1{font-size:15px;}"
            ".top .eyebrow{display:none;}.top .muted{margin:0;font-size:12px;}"
            ".brand{gap:8px;min-width:0;}.brand img,.brand svg{width:auto!important;height:28px!important;flex:0 0 auto;}"
            // No page-level background artwork behind the compact panel (the full page may have a large outline layer).
            "html::before,body::before,body::after{content:none!important;display:none!important;}"
            ".actions{flex:0 0 auto;flex-wrap:nowrap;}"
            "#aichat{flex:1 1 auto;min-height:0;display:flex;flex-direction:column;margin-bottom:0;padding:8px;}"
            "#aichat #chat{flex:1 1 auto;max-height:none;min-height:0;}"
            "#aichat>.row2{flex:0 0 auto;margin-top:6px;}#aichat>.row2:last-child{flex-wrap:nowrap;overflow-x:auto;}"
            "#aichat>.row2:last-child .btn{flex:0 0 auto;white-space:nowrap;}"
            "#msg{min-width:0;}"
            "#onboard{flex:0 0 auto;max-height:55%;overflow:auto;margin-bottom:8px;}"
            "#settings{flex:0 0 auto;max-height:50%;overflow:auto;margin:8px 0 0;}"
            ".m{max-width:96%;}")
                 : std::string())
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "const E=encodeURIComponent,$=id=>document.getElementById(id);let S=null,detailed=false;"
        << "function usd(m){return '$'+(m/1e6).toFixed(2);}"
        << "function when(t){return t?new Date(t*1000).toLocaleString():'';}"
        << "function el(tag,cls,txt){const e=document.createElement(tag);if(cls)e.className=cls;if(txt!==undefined)e.textContent=txt;return e;}"
        << "window.__aiUpdate=function(s){S=s;render();};"
        << "function render(){if(!S)return;"
        << "$('state').textContent=({off:'Off',loading:'Downloading',ready:'Ready',working:'Working...',error:'Error'})[S.state]||S.state;"
        << "$('mode').textContent=({off:'No mode chosen',local:'Free: local AI',sub:'Subscription: Claude Sonnet',byok:'Your Anthropic key'})[S.mode];"
        << "$('onboard').hidden=!S.onboard;"
        << "const hw=S.hw;const localOk=!hw||hw.ok;"
        << "$('opt-local').disabled=!localOk;$('local-why').textContent=hw&&!hw.ok?('Free option unavailable: '+hw.reason):(hw?('Free: '+hw.model+' (about '+hw.size_text+' GB download, needs about '+hw.need_text+' GB of free RAM)'):'');"
        << "document.querySelectorAll('input[name=mode]').forEach(r=>{r.checked=r.value===S.mode;});"
        << "$('keystate').textContent=S.has_key?'A key is saved (not shown).':'No key saved.';"
        << "$('storage').textContent=S.keyring?'Secrets are kept in the system keyring.':'Secrets are kept in an encrypted file in your Prowseir data folder.';"
        << "$('sandbox').textContent=S.sandbox;$('idle').value=S.idle_min;$('dbg').checked=!!S.debug;"
        << "if(S.local_model!==undefined)$('lmodel').value=S.local_model;"
        << "if(hw){$('hwinfo').textContent='RAM free '+hw.free_text+' GB of '+hw.total_text+' GB, '+hw.cores+' cores. Ollama '+(hw.ollama?'is running':(hw.ollama_installed?'is installed but not running (Set up starts it)':'is not installed'))+(hw.ollama&&hw.ok?(hw.downloaded?'; model downloaded.':'; model not downloaded yet.'):'.');}"
        << "if(hw)$('get-ollama').hidden=!!hw.ollama_installed;"
        << "const p=S.pull;$('pull').hidden=!p.active;$('pullbar').style.width=Math.max(0,p.pct)+'%';$('pulltxt').textContent=p.text;"
        << "const q=S.quota;$('quota').hidden=!(S.mode==='sub'&&q.known);"
        << "if(q.known){$('q5').textContent='5-hour: '+usd(q.used_5h)+' of '+usd(q.cap_5h)+' (resets '+when(q.reset_5h)+')';"
        << "$('qw').textContent='This week: '+usd(q.used_week)+' of '+usd(q.cap_week)+' (resets '+when(q.reset_week)+')';"
        << "$('qm').textContent='This month: '+usd(q.used_month)+' of '+usd(q.cap_month);}"
        << "const chat=$('chat');const stick=chat.scrollTop+chat.clientHeight>=chat.scrollHeight-30;chat.textContent='';"
        << "S.chat.forEach(m=>chat.appendChild(el('div','m '+m.r,m.r==='file'?('Wrote '+m.t):m.t)));"
        << "if(stick)chat.scrollTop=chat.scrollHeight;"
        << "$('send').hidden=S.busy;$('stop').hidden=!S.busy;"
        << "$('switchlocal').hidden=!(S.error&&S.error.indexOf('Usage limit')===0&&hw&&hw.ok);}"
        << "function poll(){if(document.hidden)return;post(detailed||(S&&S.onboard)?'ai_status:d':'ai_status');}"
        << "function sendMsg(){const t=$('msg').value.trim();if(!t)return;$('msg').value='';post('ai_send:'+E(t));}"
        << "function quick(kind){"
        << "if(kind==='page'){post('ai_send_page:'+E('Research this page: summarise it, list its key claims with source links, and save the result as a Markdown file in research/.'));return;}"
        << "const t={notes:'Save a note about: ',organise:'Look at my sandbox folders and propose how to organise them. List the moves first, do not move anything yet.',doc:'Write a new Markdown document in docs/ about: '}[kind];"
        << "$('msg').value=t;$('msg').focus();if(kind==='organise')sendMsg();}"
        << "function setMode(m){post('ai_set_mode:'+m);post('ai_onboard_done');}"
        << "function saveKey(){const f=$('apikey');const v=f.value.trim();if(!v)return;post('ai_save_key:'+E(v));f.value='';}"
        << "function clearSandbox(){if(confirm('Delete everything the AI saved (notes, research, documents)? This cannot be undone.'))post('ai_clear_sandbox');}"
        << "window.addEventListener('DOMContentLoaded',()=>{$('msg').addEventListener('keydown',e=>{if(e.key==='Enter'&&!e.shiftKey){e.preventDefault();sendMsg();}});"
        << "$('settings').addEventListener('toggle',()=>{detailed=$('settings').open;poll();});post('ai_status:d');setInterval(poll,900);});"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/listening", pal.is_light, 112, 91)
        << "<div><h1>Prowseir AI</h1>"
        << "<div class=\"muted\"><span id=\"mode\"></span> &middot; <span id=\"state\"></span></div></div></div>"
        << (panel ? "<div class=\"actions\"><button type=\"button\" class=\"btn btn-sm\" id=\"opentab\" onclick=\"post('ai_open_tab')\">Open in a tab</button></div></header>"
                  : "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a></div></header>")
        // onboarding
        << "<section class=\"card\" id=\"onboard\" hidden><h2>Choose how the AI runs</h2>"
        << "<p class=\"muted\">It can research the web, save notes and write Markdown files, only inside its own sandbox folder. "
        << "You can change this later in Settings below.</p><div class=\"row2\">"
        << "<button class=\"btn btn-primary\" id=\"opt-local\" onclick=\"setMode('local')\">Free: AI on this computer</button>"
        << "<button class=\"btn\" disabled title=\"Not available yet\">Subscription: Claude Sonnet (coming soon)</button>"
        << "<button class=\"btn\" onclick=\"setMode('byok')\">Use my own Anthropic key</button>"
        << "<button class=\"btn btn-ghost\" onclick=\"post('ai_onboard_done')\">Not now</button></div>"
        << "<p class=\"muted\" id=\"local-why\"></p></section>"
        // chat
        << "<section class=\"card\" id=\"aichat\"><div id=\"chat\"></div>"
        << "<div class=\"row2\" id=\"quota\" hidden><span id=\"q5\"></span><span id=\"qw\"></span><span id=\"qm\"></span></div>"
        << "<div class=\"row2\" id=\"pull\" hidden><div class=\"bar\"><i id=\"pullbar\"></i></div><span id=\"pulltxt\" class=\"muted\"></span>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_cancel_download')\">Cancel</button></div>"
        << "<div class=\"row2\"><textarea class=\"input\" id=\"msg\" rows=\"2\" placeholder=\"Ask, research, or write...\" maxlength=\"4000\"></textarea>"
        << "<button class=\"btn btn-primary\" id=\"send\" onclick=\"sendMsg()\">Send</button>"
        << "<button class=\"btn btn-danger\" id=\"stop\" onclick=\"post('ai_cancel')\" hidden>Stop</button></div>"
        << "<div class=\"row2\"><button class=\"btn btn-sm\" onclick=\"quick('page')\">Research this page</button>"
        << "<button class=\"btn btn-sm\" onclick=\"quick('notes')\">Save to notes</button>"
        << "<button class=\"btn btn-sm\" onclick=\"quick('organise')\">Organise sandbox folder</button>"
        << "<button class=\"btn btn-sm\" onclick=\"quick('doc')\">New Markdown document</button>"
        << "<button class=\"btn btn-sm btn-ghost\" onclick=\"post('ai_undo')\">Undo last file change</button>"
        << "<button class=\"btn btn-sm btn-ghost\" onclick=\"post('ai_clear')\">Clear chat</button>"
        << "<button class=\"btn btn-sm\" id=\"switchlocal\" onclick=\"setMode('local')\" hidden>Switch to free local AI</button></div></section>"
        // settings
        << "<details class=\"card\" id=\"settings\"><summary><strong>AI and debug settings</strong></summary>"
        << "<h3>Mode</h3><div class=\"row2\">"
        << "<label><input type=\"radio\" name=\"mode\" value=\"off\" onchange=\"post('ai_set_mode:off')\"> Off</label>"
        << "<label><input type=\"radio\" name=\"mode\" value=\"local\" onchange=\"post('ai_set_mode:local')\"> Free: local AI</label>"
        << "<label><input type=\"radio\" name=\"mode\" value=\"sub\" disabled> Subscription (coming soon)</label>"
        << "<label><input type=\"radio\" name=\"mode\" value=\"byok\" onchange=\"post('ai_set_mode:byok')\"> My own key</label></div>"
        << "<h3>Free local AI</h3><p class=\"muted\" id=\"hwinfo\"></p><div class=\"row2\">"
        << "<label>Model <select class=\"input\" id=\"lmodel\" onchange=\"post('ai_set_local_model:'+E(this.value))\">"
        << "<option value=\"\">Automatic (best for this computer)</option>";
    for (const auto& t : ai::tiers()) out << "<option value=\"" << extra_html_escape(t.model) << "\">" << extra_html_escape(ai::tier_model_label(t)) << "</option>";
    out << "</select></label>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_download_model')\">Set up (start Ollama, get the model)</button>"
        << "<button class=\"btn btn-sm\" id=\"get-ollama\" hidden onclick=\"post('ai_open_ollama')\">Install Ollama</button>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_unload')\">Unload from memory</button>"
        << "<label>Unload after <input class=\"input\" id=\"idle\" type=\"number\" min=\"1\" max=\"240\" style=\"width:70px\" "
        << "onchange=\"post('ai_idle:'+this.value)\"> minutes idle</label></div>"
        << "<p class=\"muted\">Needs <a href=\"https://ollama.com\">Ollama</a> installed on this computer. Set up starts it if needed and downloads the model that fits your free memory. "
        << extra_html_escape(ai::local_ram_note()) << "</p>"
        << "<h3>Subscription</h3><p class=\"muted\" id=\"tokstate\">Coming soon: Claude Sonnet with a monthly plan. Until then use the free local AI or your own key.</p>"
        << "<h3>Your own Anthropic key</h3><p class=\"muted\">Paste an Anthropic API key or an OAuth access token.</p><p class=\"muted\" id=\"keystate\"></p><div class=\"row2\">"
        << "<input class=\"input\" id=\"apikey\" type=\"password\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" "
        << "placeholder=\"sk-ant-...\" style=\"flex:1;min-width:220px\" data-form-type=\"other\">"
        << "<button class=\"btn btn-sm\" onclick=\"saveKey()\">Save key</button>"
        << "<button class=\"btn btn-sm btn-ghost\" onclick=\"post('ai_remove_key')\">Remove key</button></div>"
        << "<p class=\"muted\" id=\"storage\"></p>"
        << "<h3>Sandbox folder</h3><p class=\"muted\">The AI can only read and write here: <code id=\"sandbox\"></code></p><div class=\"row2\">"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_open_folder')\">Open folder</button>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_export')\">Export copy</button>"
        << "<button class=\"btn btn-sm btn-danger\" onclick=\"clearSandbox()\">Clear sandbox</button></div>"
        << "<h3>Debug</h3><label class=\"row2\"><input type=\"checkbox\" id=\"dbg\" onchange=\"post('ai_debug:'+(this.checked?1:0))\"> "
        << "Send debug logs and install debug triggers</label>"
        << "<p class=\"muted\">Off by default. When on, Prowseir keeps a short redacted log (error codes, app version, system, AI mode; never page "
        << "addresses, page content, your chats, files or keys) and sends it to horeyeus.com after a crash or an AI error.</p>"
        << "<div class=\"row2\"><button class=\"btn btn-sm\" onclick=\"post('ai_debug_send')\">Send debug log now</button></div>"
        << "</details>"
        << "</main></body></html>";
    return out.str();
}

} // namespace horeyeus
