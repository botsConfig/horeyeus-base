#pragma once
// PEROW page actions without the WebKit message bridge (by roman a. s. arco).
// Built-in perow:// pages call post('<message>'). On builds where the script-message bridge does not
// deliver, the page's post() is replaced after load by one that batches messages and navigates to
//   perow://act/?t=<bridge token>&m=<msg>[&m=<msg>...]&back=<perow:// page>
// The scheme handler checks the token (same secret as the bridge's "@internal:<token>:" prefix, so web
// pages cannot forge it), runs each message through the same handler the bridge uses, then returns to
// the page it came from. The bridge itself is unchanged.

#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::page_actions {

// ==================== URL PARSING ====================
inline std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '+') out.push_back(' ');
        else if (c == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                 std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else out.push_back(c);
    }
    return out;
}

// All key/value pairs of a URL's query, in order (repeated keys kept), percent-decoded.
inline std::vector<std::pair<std::string, std::string>> parse_query(const std::string& uri) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t q = uri.find('?');
    if (q == std::string::npos) return out;
    size_t end = uri.find('#', q);
    const std::string qs = uri.substr(q + 1, end == std::string::npos ? std::string::npos : end - q - 1);
    size_t start = 0;
    while (start <= qs.size()) {
        size_t amp = qs.find('&', start);
        const std::string part = qs.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
        start = (amp == std::string::npos) ? qs.size() + 1 : amp + 1;
        if (part.empty()) continue;
        size_t eq = part.find('=');
        if (eq == std::string::npos) out.emplace_back(url_decode(part), "");
        else out.emplace_back(url_decode(part.substr(0, eq)), url_decode(part.substr(eq + 1)));
    }
    return out;
}

inline std::string first(const std::vector<std::pair<std::string, std::string>>& q, const std::string& key) {
    for (const auto& kv : q) if (kv.first == key) return kv.second;
    return "";
}

struct ActRequest {
    bool ok = false;
    std::vector<std::string> messages;
    std::string back = "perow://home/";
    std::string nonce;
};

// ==================== ACT REQUEST AND RETURN PAGE ====================
// Validates a perow://act/ URI against the bridge token. back must be a perow:// page.
inline ActRequest parse_act(const std::string& uri, const std::string& token) {
    ActRequest r;
    if (token.empty() || uri.size() > 2 * 1024 * 1024) return r;
    const auto q = parse_query(uri);
    if (first(q, "t") != token) return r;
    for (const auto& kv : q) {
        if (kv.first == "m" && !kv.second.empty() && r.messages.size() < 16) r.messages.push_back(kv.second);
    }
    r.nonce = first(q, "n").substr(0, 64);
    const std::string back = first(q, "back");
    if (back.rfind("perow://", 0) == 0 && back.rfind("perow://act", 0) != 0 && back.find('"') == std::string::npos &&
        back.find('<') == std::string::npos)
        r.back = back;
    r.ok = !r.messages.empty();
    return r;
}

// Page that sends the user straight back without adding a history entry.
inline std::string return_page(const std::string& back) {
    std::string safe;
    for (char c : back) {
        if (c == '\\' || c == '\'' || c == '"' || c == '<' || c == '>') continue;
        safe.push_back(c);
    }
    return "<!doctype html><meta charset=utf-8><title>PEROW</title><body style=\"background:#090B10\">"
           "<script>location.replace('" + safe + "')</script></body>";
}

// ==================== ROUTING SCRIPT ====================
constexpr std::size_t kMaxMessageChars = 1000000;  // longer page messages are dropped by the script below

// Message prefixes that keep the real bridge instead of the perow://act/ round trip. Each one is either sent
// while the user is typing, or answered by a script the browser runs in the live page (window.__pwGenerated,
// __totpCode, __importDone, __dlUpdate), or acts on one row without a reload. A reload would throw away the
// typed text, the filter, the scroll position and the callback target (e.g. the form whose Generate was pressed).
inline const std::vector<std::string>& live_page_messages() {
    static const std::vector<std::string> k = {
        "websug:", "password-generate:", "totp-refresh:", "import-bookmarks-html",
        "history-remove:", "history-export:", "download-open:", "download-show:", "download-copy-link:", "download-retry:",
        "dl_clear_done:",  // the page removes the rows in place; a reload would take its "files stay" message away
        "cfg_search_custom:",
        "cfg_clear_cookies_exit:", "cfg_restore_tabs:", "cfg_debuglogs:",
        "site-pref-",
        "cfg_perm_default:",
        "tabs-",
        "top-site-hide:",  // the tile is hidden in the page; a reload would take its 5 second Undo away
        "cfg_remember_downloads:",
        "cfg_startup_pages:", "startup-from-tabs",
        "cfg_email_links:",
        "cfg_release_seen:",
        "cfg_home_sites",  // both start page tile rows: the settings page keeps the chosen value
        "cfg_history_keep:",
        "cookie-delete:",  // the handler loads the page again itself; the page keeps search, place and its line
        "reading_",  // a reload after a click on a title would stop the page from opening
        "cfg_reader:",  // the sample follows each choice; a reload would move the page
        "cfg_tab_links:", "cfg_tab_after_close:",  // the choice stays and the focus stays in its list
        "kb_record:"};  // the row says "press the keys now"; a reload would take that away
    return k;
}

// Settings (perow://settings/): every cfg_* message keeps the real bridge. The settings page was written for it: a plain
// switch or drop-down saves with a "Saved" flash and no reload, and a control that does change what the page shows reloads
// the page itself (data-reload, location.reload()) or is redrawn by its handler. A perow://act/ round trip would instead
// reload the whole page after every single change. The page keeps its section and scroll position across any reload
// (sessionStorage "hy_sec", see build_settings_page_html). The other settings messages (shortcuts, site modes, extensions,
// reskins ...) keep the act route: their lists are redrawn by the reload that comes with it.
inline const std::vector<std::string>& settings_direct_messages() {
    static const std::vector<std::string> k = {"cfg_"};
    return k;
}

// Script injected into built-in pages (GTK): reroutes post() through perow://act/ after load.
// `extra_direct` are further message prefixes of this one page that keep the real bridge (see settings_direct_messages()).
//
// An act round trip loads the page again. So that the user does not notice it, the script remembers the scroll position
// (and calls the page's own window.__hyKeep() hook, which the settings page uses to remember its open section) just before
// it navigates, and the page that comes back within 5 seconds scrolls to the same place without its entrance animation.
inline std::string route_script(const std::string& token, const std::vector<std::string>& extra_direct = {}) {
    std::string tok;
    for (char c : token) if (std::isalnum(static_cast<unsigned char>(c))) tok.push_back(c);
    // "websug:" (start page, sent on every typed key) keeps the real bridge: a perow://act/ navigation per key
    // would reload the start page and throw away what the user is typing in its search field. The other prefixes
    // of live_page_messages() keep it for the reason given there.
    std::string live = "[";
    auto add_prefix = [&](const std::string& p) {
        std::string safe;
        for (char c : p) if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':') safe.push_back(c);
        if (safe.empty()) return;
        live += std::string(live.size() > 1 ? "," : "") + "'" + safe + "'";
    };
    for (const std::string& p : live_page_messages()) add_prefix(p);
    for (const std::string& p : extra_direct) add_prefix(p);
    live += "]";
    return "<script>(function(){var T='" + tok + "',L=" + live + ",Q=[],timer=0,direct=null;"
           // Back from an act round trip: same scroll position, no entrance animation. Same page (address without ?/#), under 5 s.
           "function pg(){return location.href.replace(/[?#].*$/,'');}"
           "function keep(){try{if(typeof window.__hyKeep==='function')window.__hyKeep();"
           "sessionStorage.setItem('hy_pos',JSON.stringify({p:pg(),y:Math.round(window.pageYOffset||0),t:Date.now()}));}catch(_){}}"
           "(function(){try{var o=JSON.parse(sessionStorage.getItem('hy_pos')||'null');if(!o)return;sessionStorage.removeItem('hy_pos');"
           "if(Date.now()-o.t>5000||o.p!==pg())return;document.documentElement.classList.add('hy-noenter');"
           "var go=function(){window.scrollTo(0,o.y);};go();document.addEventListener('DOMContentLoaded',go);"
           "window.addEventListener('load',go);setTimeout(go,150);}catch(_){}})();"
           "function flush(){timer=0;if(!Q.length)return;var u='perow://act/?t='+T;"
           "Q.forEach(function(m){u+='&m='+encodeURIComponent(m);});Q=[];"
           "u+='&n='+Date.now().toString(36)+Math.random().toString(36).slice(2);"
           "u+='&back='+encodeURIComponent(location.href);keep();location.replace(u);}"
           // No message bridge in this build: a "direct" message takes the act route too instead of being lost.
           "function bridge(){try{return !!window.webkit.messageHandlers.horeyeus;}catch(_){return false;}}"
           "function routed(m){m=String(m);if(m.length>" + std::to_string(kMaxMessageChars) + ")return;"
           "for(var i=0;i<L.length;i++)if(m.lastIndexOf(L[i],0)===0&&direct&&bridge()){try{direct(m);}catch(_){}return;}Q.push(m);if(!timer)timer=setTimeout(flush,0);}"
           "function install(){if(window.post!==routed){if(typeof window.post==='function')direct=window.post;window.post=routed;}}"
           "if(document.readyState==='loading')document.addEventListener('DOMContentLoaded',install);else install();"
           "window.addEventListener('load',install);})();</script>";
}

} // namespace horeyeus::page_actions
