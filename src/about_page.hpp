#pragma once
// The About page (perow://about/): version, system details and the settings that matter for a bug report, with one
// button that copies them as plain text. Everything on the page and in the copied text comes from AboutInfo, which holds
// no addresses, names, tokens or search text, and the home folder is written as "~". Nothing here uses the network.

#include "tools_pages.hpp"
#include "updater.hpp"
#include "whats_new.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sys/utsname.h>
#endif

namespace horeyeus {

// Empty strings mean "unknown": the page and the copied text leave that detail out.
struct AboutInfo {
    std::string version, engine, toolkit, system, processor, display, data_dir;
    std::string release, release_date;  // the beta release id and its date (release_info.hpp); "" = not a beta build
    bool is_beta = true;
    bool hardware_acceleration = false;
    bool js_blocker = false;
    bool isolate_tabs = false;
    bool tor_whole_browser = false;
    bool strict_trackers = false;
    bool filter_list = false;
    bool force_dark = false;
    int extensions_on = 0;
};

// `path` with the home folder written as "~". Only a whole folder name matches: /home/anna2 is not inside /home/anna.
inline std::string mask_home(const std::string& path, const std::string& home) {
    std::string h = home;
    while (!h.empty() && (h.back() == '/' || h.back() == '\\')) h.pop_back();
    if (h.empty() || path.compare(0, h.size(), h) != 0) return path;
    if (path.size() == h.size()) return "~";
    const char next = path[h.size()];
    return next == '/' || next == '\\' ? "~" + path.substr(h.size()) : path;
}

// PRETTY_NAME from the text of /etc/os-release without its quotes; "" when there is none.
inline std::string os_release_name(const std::string& text) {
    static const std::string key = "PRETTY_NAME=";
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (line.compare(0, key.size(), key) != 0) continue;
        std::string v = line.substr(key.size());
        while (!v.empty() && (v.back() == '\r' || v.back() == ' ' || v.back() == '\t')) v.pop_back();
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
            v = v.substr(1, v.size() - 2);
        return v;
    }
    return "";
}

// engine, toolkit and display are what the port found out ("WebKitGTK 2.50.1", "GTK 3.24.43", "Wayland"); "" = unknown.
inline AboutInfo collect(const UserConfig& cfg, int extensions_on, const std::string& engine, const std::string& toolkit,
                         const std::string& display) {
    AboutInfo info;
    info.version = updater::kHorEyeUsVersion;
    info.release = kBetaRelease;
    info.is_beta = false;  // Stable release; keep the release notes.
    info.release_date = kBetaDate;
    info.engine = engine;
    info.toolkit = toolkit;
    info.display = display;
#if defined(__linux__)
    std::ifstream os_release("/etc/os-release");
    std::ostringstream text;
    text << os_release.rdbuf();
    info.system = os_release_name(text.str());
    utsname un{};
    if (uname(&un) == 0) info.processor = un.machine;
#elif defined(_WIN32)
    info.system = "Windows";
#elif defined(__APPLE__)
    info.system = "macOS";
#endif
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    info.data_dir = mask_home(UserConfig::data_root_dir(), home ? home : "");
    info.hardware_acceleration = cfg.hardware_acceleration;
    info.js_blocker = cfg.js_blocker_enabled;
    info.isolate_tabs = cfg.isolate_tabs;
    info.tor_whole_browser = cfg.tor_whole_browser;
    info.strict_trackers = cfg.strict_tracker_block_on_start;
    info.filter_list = cfg.filter_list_file_exists();  // on or off only: the file name stays private
    info.force_dark = cfg.force_dark_web;
    info.extensions_on = extensions_on;
    return info;
}

namespace about_detail {

using Rows = std::vector<std::pair<std::string, std::string>>;

// The "Details" rows, unknown ones left out.
inline Rows details(const AboutInfo& i) {
    Rows rows;
    for (const auto& [label, value] : Rows{{"Web engine", i.engine}, {"Toolkit", i.toolkit}, {"System", i.system},
                                           {"Processor", i.processor}, {"Display", i.display}, {"Data folder", i.data_dir}})
        if (!value.empty()) rows.emplace_back(label, value);
    return rows;
}

inline Rows settings(const AboutInfo& i) {
    auto on = [](bool v) { return std::string(v ? "On" : "Off"); };
    return {{"Hardware acceleration", on(i.hardware_acceleration)}, {"JavaScript blocker", on(i.js_blocker)},
            {"Isolate tabs", on(i.isolate_tabs)}, {"Tor for the whole browser", on(i.tor_whole_browser)},
            {"Strict tracker blocking", on(i.strict_trackers)}, {"Filter list", on(i.filter_list)},
            {"Make websites dark", on(i.force_dark)}, {"Extensions switched on", std::to_string(i.extensions_on)}};
}

}  // namespace about_detail

// What "Copy details" copies: the two groups as plain text, one detail per line.
inline std::string report_text(const AboutInfo& info) {
    std::string out = "PEROW " + info.version + "\n";
    if (info.is_beta && !info.release.empty()) out += "Beta release: " + info.release + "\n";
    for (const auto& [label, value] : about_detail::details(info)) out += label + ": " + value + "\n";
    out += "\nSettings\n";
    for (const auto& [label, value] : about_detail::settings(info)) out += label + ": " + value + "\n";
    return out;
}

inline std::string about_page_html(const AboutInfo& info, const UserConfig& cfg) {
    namespace d = tools_pages_detail;
    std::ostringstream body;
    body << "<style>.ab-v{font-size:var(--t-h3);line-height:1.2}</style>"
         // Shown only when copying fails. The textarea is also where the script reads the text from.
         << "<section class=\"card\" id=\"ab-manual\" hidden><label for=\"ab-text\">Copying did not work. Press Ctrl+C to copy "
            "the selected text.</label><textarea id=\"ab-text\" readonly rows=\"16\" style=\"margin-top:8px\">"
         << d::esc(report_text(info)) << "</textarea></section>"
         << "<section class=\"card\"><div class=\"brand\">" << build_horeyeus_mark_svg(72, cfg.brand_logo)
         << "<div><h2 class=\"ab-v\">PEROW " << d::esc(info.version)
         << "</h2>"
         << (!info.is_beta || info.release.empty() ? std::string() : "<p class=\"muted\">" + d::esc(whats_new::release_line(info.release, info.release_date)) + "</p>")
         << "<p class=\"muted\">Free native browser by roman a. s. arco</p></div></div>"
         << "<div class=\"actions\" style=\"margin-top:16px\">"
         << "<button type=\"button\" class=\"btn\" onclick=\"post('check_updates')\">Check for updates</button>"
         << "<a class=\"btn\" href=\"perow://shortcuts/\">Keyboard shortcuts</a>"
         << "<a class=\"btn\" href=\"https://horeyeus.com/contact.html\" target=\"_blank\" rel=\"noopener\">Contact and support</a>"
         << "<a class=\"btn\" href=\"https://horeyeus.com/legal.html\" target=\"_blank\" rel=\"noopener\">Licence</a>"
         << "</div></section>"
         << (info.release.empty() ? std::string() : whats_new::about_card_html(cfg))
         << "<section class=\"card\"><h2>Details</h2><dl class=\"kv\">";
    for (const auto& [label, value] : about_detail::details(info)) {
        body << "<dt>" << d::esc(label) << "</dt><dd>";
        if (label == "Data folder") body << "<code>" << d::esc(value) << "</code>";
        else body << d::esc(value);
        body << "</dd>";
    }
    body << "</dl></section><section class=\"card\"><h2>Settings that matter for a report</h2><dl class=\"kv\">";
    for (const auto& [label, value] : about_detail::settings(info))
        body << "<dt>" << d::esc(label) << "</dt><dd>" << d::esc(value) << "</dd>";
    body << "</dl><p class=\"muted\" style=\"margin:12px 0 0\">Copy details takes only what you see on this page. It never "
            "holds addresses, names or history.</p></section>";
    const std::string actions =
        "<button type=\"button\" class=\"btn btn-primary\" id=\"ab-copy\" onclick=\"abCopy()\">Copy details</button>"
        "<span class=\"sr-only\" role=\"status\" aria-live=\"polite\" id=\"ab-say\"></span>";
    // The clipboard API first, then a copy command on a throwaway field, then the box to copy by hand.
    const std::string script =
        "let abTimer=0;"
        "function abDone(){const b=document.getElementById('ab-copy'),s=document.getElementById('ab-say');"
        "b.textContent='Copied';s.textContent='Copied';clearTimeout(abTimer);"
        "abTimer=setTimeout(function(){b.textContent='Copy details';s.textContent='';},1400);}"
        "function abManual(){const c=document.getElementById('ab-manual'),a=document.getElementById('ab-text');"
        "c.hidden=false;a.focus();a.select();}"
        "function abFallback(t){const was=document.activeElement,a=document.createElement('textarea');a.value=t;"
        "a.style.position='fixed';a.style.opacity='0';document.body.appendChild(a);a.select();"
        "let ok=false;try{ok=document.execCommand('copy');}catch(_){}document.body.removeChild(a);"
        "if(was&&was.focus)was.focus();if(ok)abDone();else abManual();}"
        "function abCopy(){const t=document.getElementById('ab-text').value;"
        "try{navigator.clipboard.writeText(t).then(abDone,function(){abFallback(t);});}catch(_){abFallback(t);}}";
    return d::page("About PEROW", "Version, system details and help", actions, body.str(), script + whats_new::about_script(cfg), "About", &cfg);
}

}  // namespace horeyeus
