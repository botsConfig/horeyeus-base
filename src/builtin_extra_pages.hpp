#pragma once

#include "config.hpp"
#include "extensions_manager.hpp"
#include "navigation.hpp"
#include "passkeys.hpp"
#include "privacy_manager.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus {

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

inline std::string build_horeyeus_mark_svg(int size_px = 72) {
    std::ostringstream s;
    s << "<svg class=\"hyu-mark\" xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 180 180\" "
      << "width=\"" << size_px << "\" height=\"" << size_px << "\" "
      << "role=\"img\" aria-label=\"HOR EYE US 3x3 Sacred Emblem\">"
      << "<rect x=\"3\" y=\"3\" width=\"174\" height=\"174\" rx=\"14\" fill=\"#090B10\" stroke=\"#D4AF37\" stroke-width=\"2.6\"/>"
      << "<rect x=\"8\" y=\"8\" width=\"164\" height=\"164\" rx=\"10\" fill=\"none\" stroke=\"#D4AF37\" stroke-opacity=\"0.24\" stroke-width=\"1\"/>"
      << "<g stroke=\"#D4AF37\" stroke-opacity=\"0.22\" stroke-width=\"1\">"
      << "<line x1=\"60\" y1=\"10\" x2=\"60\" y2=\"170\"/><line x1=\"120\" y1=\"10\" x2=\"120\" y2=\"170\"/>"
      << "<line x1=\"10\" y1=\"60\" x2=\"170\" y2=\"60\"/><line x1=\"10\" y1=\"120\" x2=\"170\" y2=\"120\"/></g>"
      // Row 1: H | O (triangle centered) | R
      << "<g stroke=\"#F4EFE2\" stroke-width=\"4.4\" stroke-linecap=\"square\" stroke-linejoin=\"miter\" fill=\"none\">"
      << "<path d=\"M18 14 V46 M42 14 V46 M18 30 H42\"/>"
      << "<circle cx=\"90\" cy=\"30\" r=\"16\"/>"
      << "<path d=\"M139 46 V14 H153 C161.5 14 162.5 29 153 30 H139 M151 30 L162 46\"/></g>"
      << "<polygon points=\"90,20 81.3,35 98.7,35\" fill=\"none\" stroke=\"#D4AF37\" stroke-width=\"2.4\"/>"
      // Row 2: X-axis flipped capital E | Flipped Masonic compass Y + subtle dotted ruler | X-axis flipped capital E
      << "<g transform=\"translate(60, 0) scale(-1, 1)\" stroke=\"#F4EFE2\" stroke-width=\"4.4\" stroke-linecap=\"square\" stroke-linejoin=\"miter\" fill=\"none\">"
      << "<path d=\"M40 74 H20 V106 H40 M20 90 H36\"/></g>"
      << "<g fill=\"none\">"
      << "<path d=\"M72 80 L90 102 L108 80\" stroke=\"#D4AF37\" stroke-opacity=\"0.46\" stroke-width=\"1.4\" stroke-dasharray=\"2.2 2.8\" stroke-linecap=\"round\"/>"
      << "<path d=\"M76 76 L90 95 L104 76\" stroke=\"#2DD4BF\" stroke-opacity=\"0.35\" stroke-width=\"1.2\" stroke-dasharray=\"1.8 3\" stroke-linecap=\"round\"/>"
      << "<path d=\"M74 73 L90 92 L106 73 M90 92 V108\" stroke=\"#F4EFE2\" stroke-width=\"4.4\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
      << "<circle cx=\"90\" cy=\"92\" r=\"3.8\" fill=\"#090B10\" stroke=\"#D4AF37\" stroke-width=\"2.2\"/></g>"
      << "<g transform=\"translate(300, 0) scale(-1, 1)\" stroke=\"#F4EFE2\" stroke-width=\"4.4\" stroke-linecap=\"square\" stroke-linejoin=\"miter\" fill=\"none\">"
      << "<path d=\"M160 74 H140 V106 H160 M140 90 H156\"/></g>"
      // Row 3: U | S | Custom Eye of Horus
      << "<g stroke=\"#F4EFE2\" stroke-width=\"4.4\" stroke-linecap=\"square\" fill=\"none\">"
      << "<path d=\"M18 133 V152 C18 164 42 164 42 152 V133\"/>"
      << "<path d=\"M101 138 C101 132 79 132 79 140 C79 148 102 147 102 156 C102 164 78 164 78 158\" stroke-linecap=\"round\"/></g>"
      << "<g fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
      << "<path d=\"M129 138 C139 130 159 130 171 138\" stroke=\"#D4AF37\" stroke-width=\"2.5\"/>"
      << "<path d=\"M129 147 C139 138 159 138 170 147 C159 156 139 156 129 147 Z\" stroke=\"#F4EFE2\" stroke-width=\"2.4\"/>"
      << "<circle cx=\"149.5\" cy=\"147\" r=\"4.8\" fill=\"#D4AF37\"/>"
      << "<circle cx=\"149.5\" cy=\"147\" r=\"2.1\" fill=\"#090B10\"/>"
      << "<circle cx=\"151.1\" cy=\"145.6\" r=\"0.9\" fill=\"#2DD4BF\"/>"
      << "<path d=\"M129 147 L124 146\" stroke=\"#F4EFE2\" stroke-width=\"2.1\"/>"
      << "<path d=\"M144 155 L141 169\" stroke=\"#D4AF37\" stroke-width=\"2.5\"/>"
      << "<path d=\"M153 155 C158 162 167 167 171 163 C173 160 169.5 156.5 166.5 159.5\" stroke=\"#F4EFE2\" stroke-width=\"2.3\"/></g>"
      << "</svg>";
    return s.str();
}

inline std::string build_extra_page_css(const ThemePalette& pal) {
    std::ostringstream css;
    css << "*{box-sizing:border-box;}"
        << "body{margin:0;background:" << pal.bg << ";color:" << pal.fg
        << ";font-family:'DejaVu Sans',system-ui,sans-serif;padding:28px 22px;line-height:1.55;}"
        << ".wrap{max-width:1020px;margin:0 auto;}"
        << ".top{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:16px;"
        << "border-bottom:2px solid #D4AF37;padding-bottom:14px;margin-bottom:20px;}"
        << ".brand{display:flex;align-items:center;gap:14px;}"
        << ".eyebrow{font:11px monospace;letter-spacing:1.8px;text-transform:uppercase;color:#D4AF37;}"
        << "h1{margin:2px 0 4px;font-size:clamp(22px,3vw,30px);letter-spacing:1px;}"
        << ".muted{color:" << pal.muted << ";font-size:13px;}"
        << ".actions{display:flex;gap:8px;flex-wrap:wrap;align-items:center;}"
        << ".card{background:" << pal.bar << ";border:1px solid " << pal.border
        << ";border-top:3px solid #D4AF37;padding:18px;margin-bottom:16px;border-radius:10px;}"
        << ".card h2{margin:0 0 10px;font-size:14px;color:#D4AF37;text-transform:uppercase;letter-spacing:1.3px;}"
        << ".row{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap;"
        << "padding:12px 0;border-bottom:1px solid " << pal.border << ";}"
        << ".row:last-child{border-bottom:none;}"
        << ".btn{background:" << pal.bg << ";color:" << pal.fg << ";border:1px solid " << pal.border
        << ";padding:8px 14px;font-size:12px;font-weight:700;cursor:pointer;text-decoration:none;display:inline-block;border-radius:7px;}"
        << ".btn:hover{border-color:#D4AF37;color:#D4AF37;}"
        << ".btn-gold{background:linear-gradient(135deg,#F6D365,#D4AF37);color:#090B10;border-color:#D4AF37;}"
        << ".btn-gold:hover{color:#090B10;opacity:0.92;}"
        << ".btn-ok{border-color:" << pal.ok << ";color:" << pal.ok << ";}"
        << ".btn-del{border-color:" << pal.danger << ";color:" << pal.danger << ";}"
        << "input[type=text],input[type=password],input[type=search]{width:100%;background:" << pal.bg
        << ";color:" << pal.fg << ";border:1px solid " << pal.border
        << ";padding:10px 12px;font-size:13px;border-radius:7px;}"
        << "input:focus{outline:none;border-color:#D4AF37;}"
        << ".pbar{height:8px;width:100%;background:" << pal.bg << ";border:1px solid " << pal.border
        << ";border-radius:999px;overflow:hidden;margin:8px 0 4px;}"
        << ".pfill{height:100%;background:linear-gradient(90deg,#2DD4BF,#D4AF37);}"
        << ".badge{display:inline-block;padding:2px 8px;border:1px solid #D4AF37;color:#D4AF37;font:11px monospace;border-radius:999px;}"
        << ".badge-ok{border-color:" << pal.ok << ";color:" << pal.ok << ";}"
        << ".grid-2{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:14px;}"
        << "footer{margin-top:26px;padding-top:14px;border-top:1px solid " << pal.border
        << ";display:flex;justify-content:space-between;flex-wrap:wrap;gap:10px;font:11px monospace;color:" << pal.muted << ";}"
        << "@media(max-width:640px){body{padding:16px;}}";
    return css.str();
}

inline std::string build_downloads_page_html(const std::vector<DownloadItemInfo>& downloads,
                                              const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>HOR EYE US // Downloads Manager</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function copyPath(p,btn){try{if(navigator.clipboard&&navigator.clipboard.writeText)navigator.clipboard.writeText(p);if(btn){const o=btn.textContent;btn.textContent='COPIED';setTimeout(()=>{btn.textContent=o;},1200);}}catch(_){}}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << build_horeyeus_mark_svg(56)
        << "<div><span class=\"eyebrow\">HOR EYE US // TRANSFERS</span><h1>Downloads Manager</h1>"
        << "<div class=\"muted\">Saved locally inside your Downloads directory &middot; Auto-refresh or inspect paths below</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">&larr; Home</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">&#9881; Settings</a>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('clear_downloads')\">Clear Finished</button></div></header>"
        << "<section class=\"card\"><h2>Session Downloads (" << downloads.size() << ")</h2>";

    if (downloads.empty()) {
        out << "<p class=\"muted\">No downloads yet in this session. Any file downloaded while browsing appears here automatically with live progress and folder location.</p>";
    } else {
        for (auto it = downloads.rbegin(); it != downloads.rend(); ++it) {
            const auto& d = *it;
            int pct = static_cast<int>(std::round(std::clamp(d.progress, 0.0, 1.0) * 100.0));
            double kb = static_cast<double>(d.bytes) / 1024.0;
            std::ostringstream sz;
            sz << std::fixed << std::setprecision(1);
            if (kb >= 1024.0) sz << (kb / 1024.0) << " MB";
            else sz << kb << " KB";
            out << "<div class=\"row\"><div style=\"flex:1;min-width:240px;\">"
                << "<strong>" << extra_html_escape(d.filename.empty() ? "download" : d.filename) << "</strong> "
                << "<span class=\"badge " << (d.status == "completed" ? "badge-ok" : "") << "\">"
                << extra_html_escape(d.status) << " &middot; " << sz.str() << "</span>"
                << "<div class=\"muted\" style=\"word-break:break-all;margin-top:4px;\">" << extra_html_escape(d.url) << "</div>"
                << "<div class=\"muted\" style=\"word-break:break-all;\">Path: <code>" << extra_html_escape(d.dest_path) << "</code></div>"
                << "<div class=\"pbar\"><div class=\"pfill\" style=\"width:" << pct << "%\"></div></div>"
                << "</div><div class=\"actions\">";
            if (d.status == "downloading") {
                out << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('cancel_download:" << d.id << "')\">Cancel</button>";
            }
            if (!d.dest_path.empty()) {
                out << "<button type=\"button\" class=\"btn\" data-path=\"" << extra_html_escape(d.dest_path)
                    << "\" onclick=\"copyPath(this.dataset.path,this)\">Copy Path</button>";
            }
            out << "</div></div>";
        }
    }

    out << "</section><footer><span>HOR EYE US &middot; Downloads Manager</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

inline std::string build_history_page_html(const std::vector<std::string>& history_urls,
                                            const UserConfig& cfg) {
    const auto pal = cfg.palette();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>HOR EYE US // Session History</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function filterHist(){const q=(document.getElementById('hist-q').value||'').toLowerCase().trim();let n=0;document.querySelectorAll('[data-hist]').forEach(el=>{const ok=!q||el.textContent.toLowerCase().includes(q);el.style.display=ok?'flex':'none';if(ok)n++;});document.getElementById('hist-cnt').textContent=n+' entries';}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << build_horeyeus_mark_svg(56)
        << "<div><span class=\"eyebrow\">HOR EYE US // LOG</span><h1>Browsing History</h1>"
        << "<div class=\"muted\">Isolated &amp; Tor tabs are never recorded &middot; Cache always auto-deletes on close</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">&larr; Home</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/?tab=privacy\">Saved Sites</a>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('clear_history')\">Clear History</button></div></header>"
        << "<section class=\"card\"><div style=\"display:flex;gap:10px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"hist-q\" type=\"search\" placeholder=\"Filter session history URLs...\" oninput=\"filterHist()\">"
        << "<span class=\"badge\" id=\"hist-cnt\">" << history_urls.size() << " entries</span></div>";

    if (history_urls.empty()) {
        out << "<p class=\"muted\">No standard session history entries yet.</p>";
    } else {
        for (auto it = history_urls.rbegin(); it != history_urls.rend(); ++it) {
            const std::string safe_u = normalize_browser_input(*it, cfg);
            out << "<div class=\"row\" data-hist>"
                << "<a href=\"" << extra_html_escape(safe_u) << "\" style=\"color:inherit;text-decoration:none;word-break:break-all;flex:1;\">"
                << extra_html_escape(*it) << "</a>"
                << "<a class=\"btn btn-ok\" href=\"" << extra_html_escape(safe_u) << "\">Open</a>"
                << "</div>";
        }
    }

    out << "</section><footer><span>HOR EYE US &middot; History</span><span>by roman a. s. arco</span></footer>"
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
        << "<title>HOR EYE US // Unified Project Account</title><style>"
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
        << "setStatus('Connecting to HOR EYE US server...',true);"
        << "try{const res=await fetch(AUTH_API,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action,username:u,password:p})});"
        << "const data=await res.json();if(!res.ok||!data.token){setStatus((data&&data.error)||'Authentication failed.',false);return;}"
        << "post('account_save:'+JSON.stringify({username:data.user.username,token:data.token,karma:Number(data.user.karma||0),api_origin:" << ExtensionsManager::js_string_literal(origin) << "}));"
        << "setStatus('Signed in across browser, Extensions Store & Forum!',true);"
        << "setTimeout(()=>location.reload(),260);}catch(err){setStatus('Network error: '+(err&&err.message?err.message:err),false);}}"
        << "function signOutAccount(){post('account_signout:');setStatus('Signed out across browser.',true);setTimeout(()=>location.reload(),200);}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << build_horeyeus_mark_svg(64)
        << "<div><span class=\"eyebrow\">HOR EYE US // UNIFIED IDENTITY</span><h1>Forum &amp; Project Account</h1>"
        << "<div class=\"muted\">One account signs you into this Browser, the Website, Extensions Market &amp; Community Forum (no email or phone required)</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">&larr; Home</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">&#9881; Settings</a></div></header>";

    if (acc.is_signed_in()) {
        out << "<section class=\"card\"><h2>Active Session</h2>"
            << "<div class=\"row\"><div><strong style=\"font-size:18px;\">@" << extra_html_escape(acc.username) << "</strong> "
            << "<span class=\"badge badge-ok\">SIGNED IN</span> "
            << "<span class=\"badge\">Karma: " << acc.karma << "</span>"
            << "<div class=\"muted\" style=\"margin-top:6px;\">Synced automatically with " << extra_html_escape(origin)
            << " &mdash; your Forum, Extensions Store, and Browser share this session.</div></div>"
            << "<div class=\"actions\">"
            << "<a class=\"btn btn-gold\" href=\"" << extra_html_escape(cfg.forum_url) << "\">Open Forum</a>"
            << "<a class=\"btn btn-ok\" href=\"" << extra_html_escape(cfg.extensions_store_url) << "\">Open Extensions Market</a>"
            << "<button type=\"button\" class=\"btn btn-del\" onclick=\"signOutAccount()\">Sign Out</button>"
            << "</div></div>"
            << "<div id=\"acc-msg\" class=\"muted\" style=\"margin-top:8px;\"></div></section>";
    } else {
        out << "<section class=\"card\"><h2>Sign In or Create Account</h2>"
            << "<div class=\"muted\" style=\"margin-bottom:12px;\">Uses the official HOR EYE US Community / Forum account (username + password only). Never exported to config.ini.</div>"
            << "<div class=\"grid-2\" style=\"margin-bottom:12px;\">"
            << "<div><div class=\"muted\" style=\"margin-bottom:4px;\">Username (3&ndash;24 chars: letters, numbers, _ -)</div><input id=\"acc-user\" type=\"text\" autocomplete=\"username\" placeholder=\"your_handle\"></div>"
            << "<div><div class=\"muted\" style=\"margin-bottom:4px;\">Password (6+ characters)</div><input id=\"acc-pass\" type=\"password\" autocomplete=\"current-password\" placeholder=\"********\"></div></div>"
            << "<div class=\"actions\">"
            << "<button type=\"button\" class=\"btn btn-gold\" onclick=\"submitAccount('login')\">Sign In</button>"
            << "<button type=\"button\" class=\"btn btn-ok\" onclick=\"submitAccount('signup')\">Create Account</button></div>"
            << "<div id=\"acc-msg\" class=\"muted\" style=\"margin-top:10px;\"></div></section>";
    }

    out << "<section class=\"card\"><h2>Why One Unified Account?</h2>"
        << "<div class=\"muted\">Publish custom AI-scaffolded <code>.pext</code> extensions and <code>PTHEME1:</code> themes, vote and comment on the Community Forum, and keep your identity synced seamlessly inside the native browser.</div></section>"
        << "<footer><span>HOR EYE US &middot; Unified Account</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

inline std::string build_saved_sites_settings_section(const PrivacyManager* pm) {
    std::ostringstream out;
    out << "<div class=\"card\"><h2>Per-Site Data Saving &amp; Cache Policy</h2>"
        << "<div class=\"muted\" style=\"margin-bottom:10px;\"><strong>Cache ALWAYS auto-deletes on close.</strong> "
        << "Save data only for sites where you want to keep logins/preferences, or use full session controls below.</div>"
        << "<div style=\"display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px;\">"
        << "<button type=\"button\" class=\"btn btn-ok\" onclick=\"post('save_all_session')\">Save All Session Data</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('remove_trackers')\">Remove Trackers Only</button>"
        << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('clear_cookies')\">Clear All Cookies</button>"
        << "<button type=\"button\" class=\"btn\" onclick=\"post('purge_cache')\">Purge Cache Now</button>"
        << "</div>";

    if (!pm || pm->saved_sites().empty()) {
        out << "<div class=\"muted\">No individual sites saved yet. Visit any website and open the top-right <strong>&vellip;</strong> menu &rarr; <strong>Save Data for This Site</strong> (or add a host below).</div>";
    } else {
        for (const auto& site : pm->saved_sites()) {
            out << "<div class=\"row\"><div><strong>" << extra_html_escape(site) << "</strong>"
                << "<div class=\"muted\">Saved cookies &amp; localStorage snapshot preserved across restarts</div></div>"
                << "<button type=\"button\" class=\"btn btn-del\" onclick=\"post('forget_site:" << extra_html_escape(site)
                << "')\">Forget Site</button></div>";
        }
        out << "<div style=\"margin-top:10px;\"><button type=\"button\" class=\"btn btn-del\" onclick=\"post('clear_saved_sites')\">Clear All Saved Sites</button></div>";
    }
    out << "<div class=\"row\" style=\"margin-top:8px;\"><div style=\"flex:1;min-width:220px;\">"
        << "<input id=\"save-host-in\" type=\"text\" placeholder=\"example.com (save site data preference)\"></div>"
        << "<button type=\"button\" class=\"btn btn-accent\" onclick=\"const v=document.getElementById('save-host-in').value.trim();if(v)post('save_site:'+v);\">Save Site Host</button></div>"
        << "</div>";
    return out.str();
}

// horeyeus://passkeys — list / delete HOR EYE US Passkeys (deletes go through the privileged bridge).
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
        "Five wrong PINs lock HOR EYE US Passkeys for 60 seconds.";
#endif
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>HOR EYE US // Passkeys</title><style>"
        << build_extra_page_css(pal)
        << "</style><script>"
        << "const BRIDGE_PREFIX=" << ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) << ";"
        << "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
        << "function delPasskey(btn){const id=btn.dataset.id,site=btn.dataset.site;"
        << "if(!/^[A-Za-z0-9_-]{1,200}$/.test(id))return;"
        << "if(confirm('Delete this passkey for '+site+'? You will not be able to sign in with it again.'))post('passkey_delete:'+id);}"
        << "</script></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << build_horeyeus_mark_svg(56)
        << "<div><span class=\"eyebrow\">HOR EYE US // PASSKEYS</span><h1>HOR EYE US Passkeys</h1>"
        << "<div class=\"muted\">" << tagline << "</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"horeyeus://home/\">&larr; Home</a>"
        << "<a class=\"btn\" href=\"horeyeus://settings/\">&#9881; Settings</a></div></header>"
        << "<section class=\"card\"><h2>Saved passkeys (" << entries.size() << ")</h2>";
    if (!load_error.empty()) {
        out << "<p class=\"muted\">Could not read the passkey store: " << extra_html_escape(load_error) << "</p>";
    } else if (entries.empty()) {
        out << "<p class=\"muted\">No passkeys yet. When a site offers &ldquo;Sign in with a passkey&rdquo;, HOR EYE US Passkeys creates one here " << empty_hint << ".</p>";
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
            out << "<div class=\"row\"><div style=\"flex:1;min-width:240px;\">"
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
        << "<footer><span>HOR EYE US &middot; Passkeys</span><span>by roman a. s. arco</span></footer>"
        << "</main></body></html>";
    return out.str();
}

} // namespace horeyeus
