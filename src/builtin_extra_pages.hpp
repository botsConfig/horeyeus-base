#pragma once
// Extra built-in pages: downloads, history, account, passkeys and passwords, plus the saved-sites settings
// section and the Prowseir eye logo SVG. Same HTML on all ports.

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

// Shown in place of a page that failed to load (on_load_failed in browser_ui.cpp). The reason text picks the artwork and wording.
inline std::string build_load_error_page_html(const UserConfig& cfg, const std::string& url, const std::string& reason) {
    const auto pal = cfg.palette();
    std::string low = reason;
    for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto has = [&low](const char* needle) { return low.find(needle) != std::string::npos; };

    std::string art_name = "error/server";
    std::string heading = "This page did not load";
    std::string text = "The site may be down or refusing connections.";
    const bool no_retry = has("no such prowseir page");
    if (no_retry) {
        art_name = "error/not-found";
        heading = "There is no such page";
        text = "Check the address, or go back to the start page.";
    } else if (has("timed out") || has("timeout")) {
        art_name = "error/timeout";
        heading = "The site took too long to answer";
        text = "It may be busy or down. Try again in a moment.";
    } else if (has("certificate") || has("tls") || has("ssl")) {
        art_name = "error/certificate";
        heading = "This connection is not secure";
        text = "The site's certificate could not be checked, so the page was not opened.";
    } else if (has("resolve") || has("resolving") || has("not known") || has("unknown host")) {
        art_name = "error/not-found";
        heading = "This site could not be found";
        text = "Check the address for typing mistakes, or check your internet connection.";
    } else if (has("unreachable") || has("no route") || has("offline")) {
        art_name = "error/offline";
        heading = "You appear to be offline";
        text = "Check your internet connection, then try again.";
    } else if (has("refused") || has("reset")) {
        art_name = "error/disconnected";
        heading = "The site refused the connection";
        text = "It may be down, or it may not accept connections right now.";
    }

    // Only real navigable schemes get a retry link; javascript: and data: never do. Missing pages never get one.
    const bool retry_ok = !no_retry && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 ||
                          url.rfind("file://", 0) == 0 || url.rfind("horeyeus://", 0) == 0);
    const std::string esc_url = extra_html_escape(url);
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Page did not load // Prowseir</title><style>" << build_extra_page_css(pal)
        << ".err{min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:16px;padding:32px 16px;text-align:center}"
        << ".err h1{font-size:24px;line-height:1.2}.err p{margin:0;max-width:56ch}.err .url{color:var(--muted);word-break:break-all;font-size:13px}"
        << ".err .actions{justify-content:center}.err details{max-width:560px;font-size:13px;color:var(--muted)}.err summary{cursor:pointer}"
        << ".err details p{margin-top:8px;word-break:break-word}"
        << "</style></head><body>"
        << "<main class=\"err\">" << art::img(art_name, pal.is_light, 280, 168)
        << "<h1>" << heading << "</h1><p>" << text << "</p>"
        << "<p class=\"url\">" << esc_url << "</p>"
        << "<div class=\"actions\">";
    if (retry_ok) out << "<a class=\"btn btn-primary\" href=\"" << esc_url << "\">Try again</a>";
    out << "<a class=\"" << (no_retry ? "btn btn-primary" : "btn") << "\" href=\"horeyeus://home/\">Start page</a></div>"
        << "<details><summary>Technical details</summary><p>" << extra_html_escape(reason) << "</p></details>"
        << "</main></body></html>";
    return out.str();
}

// ==================== DOWNLOADS, HISTORY AND ACCOUNT PAGES ====================
inline std::string build_downloads_page_html(const std::vector<DownloadItemInfo>& downloads,
                                              const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Downloads // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function copyPath(p,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText)navigator.clipboard.writeText(p);if(btn){const o=btn.textContent;btn.textContent='Copied';setTimeout(()=>{btn.textContent=o;},1200);}}catch(_){}}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/delighted", pal.is_light, 112, 91)
        << "<div><h1>Downloads</h1>"
        << "<div class=\"muted\">Files saved to your Downloads folder</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('dl_clear_done:')\">Clear finished</button></div></header>"
        << "<section class=\"card\"><h2>Session downloads (" << downloads.size() << ")</h2>";

    if (downloads.empty()) {
        out << "<div class=\"empty\">" << art::img("empty/downloads", pal.is_light, 220, 132) << "<p class=\"empty-title\">No downloads yet</p><p class=\"muted\">Files you download while browsing show up here with live progress and their folder.</p></div>";
    } else {
        for (auto it = downloads.rbegin(); it != downloads.rend(); ++it) {
            const auto& d = *it;
            int pct = static_cast<int>(std::round(std::clamp(d.progress, 0.0, 1.0) * 100.0));
            double kb = static_cast<double>(d.bytes) / 1024.0;
            std::ostringstream sz;
            sz << std::fixed << std::setprecision(1);
            if (kb >= 1024.0) sz << (kb / 1024.0) << " MB";
            else sz << kb << " KB";
            out << "<div class=\"row\"><div>"
                << "<strong>" << extra_html_escape(d.filename.empty() ? "download" : d.filename) << "</strong> "
                << "<span class=\"badge " << (d.status == "completed" ? "badge-ok" : "") << "\">"
                << extra_html_escape(d.status) << " &middot; " << sz.str() << "</span>"
                << "<div class=\"muted\" style=\"word-break:break-all;margin-top:4px;\">" << extra_html_escape(d.url) << "</div>"
                << "<div class=\"muted\" style=\"word-break:break-all;\">Path: <code>" << extra_html_escape(d.dest_path) << "</code></div>"
                << "<div class=\"pbar\"><div class=\"pfill\" style=\"width:" << pct << "%\"></div></div>"
                << "</div><div class=\"actions\">";
            if (d.status == "downloading") {
                out << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('dl_cancel:" << d.id << "')\">Cancel</button>";
            }
            if (!d.dest_path.empty()) {
                out << "<button type=\"button\" class=\"btn\" data-path=\"" << extra_html_escape(d.dest_path)
                    << "\" onclick=\"copyPath(this.dataset.path,this)\">Copy path</button>";
            }
            out << "</div></div>";
        }
    }

    out << "</section><footer><span>Prowseir &middot; Downloads</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

inline std::string build_history_page_html(const std::vector<std::string>& history_urls,
                                            const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>History // Prowseir</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function filterHist(){const q=(document.getElementById('hist-q').value||'').toLowerCase().trim();let n=0;document.querySelectorAll('[data-hist]').forEach(el=>{const ok=!q||el.textContent.toLowerCase().includes(q);el.style.display=ok?'flex':'none';if(ok)n++;});document.getElementById('hist-cnt').textContent=n+' entries';}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/searching", pal.is_light, 112, 91)
        << "<div><h1>History</h1>"
        << "<div class=\"muted\">Isolated and Tor tabs are never recorded. The cache is deleted when you close the browser.</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/?tab=privacy\">Saved sites</a>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('history_clear:')\">Clear history</button></div></header>"
        << "<section class=\"card\"><div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"hist-q\" type=\"search\" placeholder=\"Search history\" oninput=\"filterHist()\">"
        << "<span class=\"badge\" id=\"hist-cnt\" style=\"flex:none;white-space:nowrap\">" << history_urls.size() << " entries</span></div>";

    if (history_urls.empty()) {
        out << "<div class=\"empty\">" << art::img("empty/history", pal.is_light, 220, 132) << "<p class=\"empty-title\">No history yet</p><p class=\"muted\">Pages you visit show up here.</p></div>";
    } else {
        for (auto it = history_urls.rbegin(); it != history_urls.rend(); ++it) {
            const std::string safe_u = normalize_browser_input(*it, cfg);
            out << "<div class=\"row\" data-hist>"
                << "<a href=\"" << extra_html_escape(safe_u) << "\" style=\"color:inherit;text-decoration:none;word-break:break-all;flex:1;\">"
                << extra_html_escape(*it) << "</a>"
                << "<a class=\"btn btn-sm\" href=\"" << extra_html_escape(safe_u) << "\">Open</a>"
                << "</div>";
        }
    }

    out << "</section><footer><span>Prowseir &middot; History</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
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
function readingOpened(a){post('reading_open:'+rowUrl(a));}
function filterReading(){const q=document.getElementById('reading-search').value.trim().toLocaleLowerCase();const rows=Array.from(document.querySelectorAll('[data-reading]'));let shown=0;rows.forEach(r=>{r.hidden=!r.querySelector('.copy').textContent.toLocaleLowerCase().includes(q);if(!r.hidden)shown++;});document.getElementById('reading-status').textContent=q?shown+' of '+rows.length+' items match':document.getElementById('reading-status').dataset.all;const e=document.getElementById('reading-nomatch');e.hidden=!(rows.length&&shown===0);}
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
            << "oninput=\"filterReading()\" onkeydown=\"if(event.key==='Escape'){this.value='';filterReading();}\"></div>"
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
        out << "<article class=\"card item" << (it->read ? " is-read" : "") << "\" data-reading data-url=\"" << extra_html_escape(it->url) << "\">"
            << "<span class=\"tile-icon\" aria-hidden=\"true\">" << extra_html_escape(letter) << "</span><div class=\"copy\">"
            << "<a class=\"link\" href=\"" << extra_html_escape(it->url) << "\" onclick=\"readingOpened(this)\" onauxclick=\"readingOpened(this)\">"
            << extra_html_escape(shown) << "</a><div class=\"meta\"><span>" << extra_html_escape(host.empty() ? it->url : host)
            << "</span><span>&middot;</span><span>added " << extra_html_escape(reading_age_text(now, it->added)) << "</span>"
            << (it->read ? "<span class=\"badge\">Read</span>" : "<span class=\"badge badge-acc\">Unread</span>") << "</div></div>"
            << "<div class=\"row-btns\"><button class=\"btn btn-sm\" onclick=\"readingToggle(this)\" aria-label=\""
            << (it->read ? "Mark unread: " : "Mark read: ") << extra_html_escape(shown) << "\">" << (it->read ? "Mark unread" : "Mark read") << "</button>"
            << "<button class=\"btn btn-del btn-sm\" onclick=\"readingRemove(this)\" aria-label=\"Remove from reading list: " << extra_html_escape(shown)
            << "\">Remove</button></div></article>";
    }
    out << "</section>";
    if (order.empty())
        out << "<div class=\"empty\">" << art::img("empty/reading", pal.is_light, 220, 132) << "<p class=\"empty-title\">Nothing saved yet</p><p class=\"muted\">Press Ctrl+Shift+D on any page to read it later.</p></div>";
    else
        out << "<div class=\"empty\" id=\"reading-nomatch\" hidden>" << art::img("empty/search", pal.is_light, 220, 132) << "<p class=\"empty-title\">No matches</p><p class=\"muted\">No saved page matches your search. Try a different title or address.</p></div>";
    out << "<footer>" << "<span>Prowseir &middot; Reading list</span><span>by roman a. s. arco</span></footer></main></body></html>";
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
        out << "<div class=\"empty\">" << art::img("privacy/identity", pal.is_light, 220, 132) << "<p class=\"empty-title\">No passkeys yet</p><p class=\"muted\">When a site offers &ldquo;Sign in with a passkey&rdquo;, Prowseir Passkeys creates one here " << empty_hint << ".</p></div>";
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
inline std::string build_passwords_page_html(bool exists, bool unlocked, const std::vector<VaultEntry>& entries,
                                             const UserConfig& cfg, const std::string& load_error = "") {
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
            << "<button type=\"submit\" class=\"btn btn-primary\">Add</button></form></section>"
            << "<section class=\"card\"><h2>Saved passwords (" << entries.size() << ")</h2>";
        if (!load_error.empty()) out << "<p class=\"muted\">" << extra_html_escape(load_error) << "</p>";
        else if (entries.empty()) out << "<div class=\"empty\">" << art::img("empty/passwords", pal.is_light, 220, 132) << "<p class=\"empty-title\">Nothing saved yet</p><p class=\"muted\">Add a site above and it is kept here, encrypted.</p></div>";
        for (const auto& e : entries) {
            const std::string id = extra_html_escape(e.id), host = extra_html_escape(e.host), user = extra_html_escape(e.username);
            out << "<div class=\"row\"><div><strong>" << host << "</strong> "
                << "<span class=\"badge\">" << (user.empty() ? std::string("no username") : user) << "</span></div>"
                << "<div class=\"actions\"><button type=\"button\" class=\"btn\" onclick=\"vEdit(this)\">Edit</button>"
                << "<button type=\"button\" class=\"btn btn-del\" data-id=\"" << id << "\" data-site=\"" << host
                << "\" onclick=\"vDelete(this)\">Delete</button></div>"
                << "<form class=\"vf\" hidden data-id=\"" << id << "\" onsubmit=\"return vSave(this)\">"
                << "<input type=\"text\" name=\"host\" value=\"" << host << "\" autocomplete=\"off\" required>"
                << "<input type=\"text\" name=\"user\" value=\"" << user << "\" autocomplete=\"off\">"
                << "<input type=\"password\" name=\"pass\" placeholder=\"New password (empty keeps it)\" autocomplete=\"off\">"
                << "<button type=\"submit\" class=\"btn\">Save</button></form></div>";
        }
        out << "</section>";
    }
    out << "<section class=\"card\"><h2>About</h2><p class=\"muted\">"
        << "Nothing is filled or saved automatically. On an https page use the menu: Page &rarr; Fill password on this page "
        << "(exact site name only). The vault stays unlocked until you press Lock or close the browser.</p></section>"
        << "<footer><span>Prowseir &middot; Passwords</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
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
        << "post('import_run:'+r.value+'&'+f);}";
    // The CSV helpers (and the import_csv: message) exist only where a vault can store the passwords.
    if (vault_available)
        out << "function importCsv(){const t=document.getElementById('csv-box').value;"
            << "if(!t.trim()){alert('Paste a passwords CSV, or choose a file.');return;}post('import_csv:'+E(t));}"
            << "function loadCsvFile(inp){const f=inp&&inp.files&&inp.files[0];if(!f)return;"
            << "const r=new FileReader();r.onload=()=>{document.getElementById('csv-box').value=String(r.result||'');};r.readAsText(f);}";
    out << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/private", pal.is_light, 112, 91)
        << "<div><h1>Import your data</h1>"
        << "<div class=\"muted\">Bring bookmarks, history and saved passwords over from another browser</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">Start page</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">Settings</a></div></header>";

    if (!status.empty())
        out << "<section class=\"card\"><p>" << extra_html_escape(status) << "</p></section>";

    out << "<section class=\"card\"><h2>Browsers found on this computer</h2>";
    if (profiles.empty()) {
        out << "<div class=\"empty\">" << art::img("empty/history", pal.is_light, 220, 132)
            << "<p class=\"empty-title\">No other browsers detected</p>"
            << "<p class=\"muted\">Chrome, Chromium, Brave, Edge, Vivaldi, Opera, Firefox, LibreWolf, Floorp and Zen "
            << "are detected automatically. You can still import a passwords CSV below.</p></div>";
    } else {
        out << "<form onsubmit=\"return false\">";
        for (size_t i = 0; i < profiles.size(); ++i) {
            const auto& p = profiles[i];
            std::string tags;
            if (p.has_bookmarks) tags += "<span class=\"badge\">bookmarks</span> ";
            if (p.has_history) tags += "<span class=\"badge\">history</span> ";
            if (p.has_passwords) tags += "<span class=\"badge\">passwords</span> ";
            out << "<label class=\"src\"><input type=\"radio\" name=\"src\" value=\"" << i << "\""
                << (i == 0 ? " checked" : "") << "><div class=\"meta\"><strong>" << extra_html_escape(p.browser)
                << "</strong> <span class=\"muted\">&middot; " << extra_html_escape(p.profile_label)
                << "</span><div>" << tags << "</div></div></label>";
        }
        out << "<div class=\"what\"><label><input type=\"checkbox\" id=\"w-bm\" checked> Bookmarks</label>"
            << "<label><input type=\"checkbox\" id=\"w-hist\" checked> History</label>";
        if (vault_available)
            out << "<label><input type=\"checkbox\" id=\"w-pass\"" << (vault_unlocked ? "" : " disabled")
                << "> Passwords" << (vault_unlocked ? "" : " (unlock the vault first)") << "</label>";
        out << "</div><button type=\"button\" class=\"btn btn-primary\" onclick=\"runImport()\">Import selected</button>"
            << "</form>";
    }
    out << "</section>";

    if (vault_available) {
        out << "<section class=\"card\"><h2>Import passwords from a CSV</h2>"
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
        << "$('opt-local').disabled=!localOk;$('local-why').textContent=hw&&!hw.ok?('Free option unavailable: '+hw.reason):(hw?('Free: '+hw.model+' (about '+Math.round(hw.size_mb/100)/10+' GB download)'):'');"
        << "document.querySelectorAll('input[name=mode]').forEach(r=>{r.checked=r.value===S.mode;});"
        << "$('keystate').textContent=S.has_key?'A key is saved (not shown).':'No key saved.';"
        << "$('storage').textContent=S.keyring?'Secrets are kept in the system keyring.':'Secrets are kept in an encrypted file in your Prowseir data folder.';"
        << "$('sandbox').textContent=S.sandbox;$('idle').value=S.idle_min;$('dbg').checked=!!S.debug;"
        << "if(S.local_model!==undefined)$('lmodel').value=S.local_model;"
        << "if(hw){$('hwinfo').textContent='RAM free '+Math.round(hw.ram_free_mb/102.4)/10+' GB of '+Math.round(hw.ram_total_mb/102.4)/10+' GB, '+hw.cores+' cores. Ollama '+(hw.ollama?'is running':(hw.ollama_installed?'is installed but not running (Set up starts it)':'is not installed'))+(hw.ollama&&hw.ok?(hw.downloaded?'; model downloaded.':'; model not downloaded yet.'):'.');}"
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
        << "<option value=\"\">Automatic (best for this computer)</option><option value=\"qwen2.5:1.5b\">Tiny: qwen2.5 1.5B</option><option value=\"qwen2.5:3b\">Light: qwen2.5 3B</option>"
        << "<option value=\"qwen2.5:7b\">Small: qwen2.5 7B</option><option value=\"qwen2.5:14b\">Medium: qwen2.5 14B</option></select></label>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_download_model')\">Set up (start Ollama, get the model)</button>"
        << "<button class=\"btn btn-sm\" id=\"get-ollama\" hidden onclick=\"post('ai_open_ollama')\">Install Ollama</button>"
        << "<button class=\"btn btn-sm\" onclick=\"post('ai_unload')\">Unload from memory</button>"
        << "<label>Unload after <input class=\"input\" id=\"idle\" type=\"number\" min=\"1\" max=\"240\" style=\"width:70px\" "
        << "onchange=\"post('ai_idle:'+this.value)\"> minutes idle</label></div>"
        << "<p class=\"muted\">Needs <a href=\"https://ollama.com\">Ollama</a> installed on this computer. Set up starts it if needed and downloads the model that fits your free memory.</p>"
        << "<h3>Subscription</h3><p class=\"muted\" id=\"tokstate\">Coming soon: Claude Sonnet with a monthly plan. Until then use the free local AI or your own key.</p>"
        << "<h3>Your own Anthropic key</h3><p class=\"muted\" id=\"keystate\"></p><div class=\"row2\">"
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
