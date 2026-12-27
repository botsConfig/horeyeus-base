#pragma once
// Well-known search engines offered in one click under Settings > General > Search (every platform). A preset is stored
// like any own search address (search_engine=custom plus custom_search_url), so searching, Tor and isolated tabs work
// as for any custom engine; only the name shown differs. None of them is ever chosen by itself.

#include "config.hpp"

#include <string>
#include <vector>

namespace horeyeus::search_presets {

struct Preset {
    std::string id;
    std::string name;
    std::string url;  // search address with %s where the words go
};

inline const std::vector<Preset>& all() {
    static const std::vector<Preset> list = {
        {"google", "Google", "https://www.google.com/search?q=%s"},
        {"bing", "Bing", "https://www.bing.com/search?q=%s"},
        {"ecosia", "Ecosia", "https://www.ecosia.org/search?q=%s"},
        {"qwant", "Qwant", "https://www.qwant.com/?q=%s"},
        {"mojeek", "Mojeek", "https://www.mojeek.com/search?q=%s"}};
    return list;
}

// The preset with exactly this search address, or nullptr for an own address.
inline const Preset* find_by_url(const std::string& url) {
    for (const Preset& p : all())
        if (p.url == url) return &p;
    return nullptr;
}

// The name to show for a custom search address: the preset's name, or `fallback` for an own address.
inline std::string label_for(const std::string& url, const std::string& fallback) {
    const Preset* p = find_by_url(url);
    return p ? p->name : fallback;
}

// The host of an own search address that a preset would replace, escaped for HTML; "" when nothing of the user's own
// would be lost (no usable address saved, or it is a preset's).
inline std::string own_host_html(const UserConfig& cfg) {
    const std::string& u = cfg.custom_search_url;
    if (!UserConfig::valid_custom_search_url(u) || find_by_url(u)) return "";
    std::string host = u.substr(8, u.find_first_of("/?#", 8) - 8);  // 8: length of "https://"
    const size_t at = host.rfind('@');
    if (at != std::string::npos) host.erase(0, at + 1);  // never show a user name or password
    std::string out;
    for (char c : host) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else out += c;
    }
    return out;
}

// The "More search engines" row of the settings page (same markup as settings_row) and its script. The page's post()
// must exist. "cfg_search_custom:" keeps the real bridge (page_actions::live_page_messages), so the engine is saved
// before the reload.
inline std::string settings_row_html(const UserConfig& cfg) {
    std::string buttons;
    for (const Preset& p : all()) {
        const bool on = cfg.search_engine == "custom" && cfg.custom_search_url == p.url;
        buttons += "<button type=\"button\"" + std::string(on ? " class=\"on\"" : "") + " aria-pressed=\"" + (on ? "true" : "false") +
                   "\" data-url=\"" + p.url + "\">" + p.name + "</button>";
    }
    std::string ask;
    const std::string host = own_host_html(cfg);
    if (!host.empty())
        ask = "<div class=\"muted\" id=\"sp-ask\" role=\"group\" aria-label=\"Replace your search address\" hidden "
              "style=\"flex:1 0 100%;display:flex;flex-wrap:wrap;gap:8px;align-items:center;justify-content:flex-end\">"
              "<span>This replaces your own search address <b>" + host + "</b>.</span>"
              "<button type=\"button\" class=\"btn btn-sm\">Replace</button>"
              "<button type=\"button\" class=\"btn btn-ghost btn-sm\">Cancel</button></div>";
    return "<div class=\"row\" data-keywords=\"more search engines google bing ecosia qwant mojeek default change\">"
           "<div><span class=\"row-title\">More search engines</span>"
           "<span class=\"row-desc\">Google and Bing can link your searches to you.</span></div>"
           "<div class=\"row-ctl\"><div class=\"segmented\" role=\"group\" aria-label=\"More search engines\" id=\"sp-group\">" +
           buttons + "</div>" + ask + "</div></div>"
           "<script>(function(){var g=document.getElementById('sp-group'),a=document.getElementById('sp-ask'),pick=null;"
           "function set(){document.querySelectorAll('#sp-group>button,#sp-ask>button').forEach(function(x){x.disabled=true;});"
           "post('cfg_search_custom:'+pick.getAttribute('data-url'));setTimeout(function(){location.reload();},150);}"
           "function close(){a.hidden=true;pick.focus();}"
           "g.querySelectorAll('button').forEach(function(b){b.addEventListener('click',function(){pick=b;if(!a){set();return;}"
           "if(a.hidden){a.hidden=false;a.querySelectorAll('button')[1].focus();}});});"
           "if(a){a.querySelectorAll('button')[0].addEventListener('click',set);a.querySelectorAll('button')[1].addEventListener('click',close);"
           "document.addEventListener('keydown',function(e){if(e.key==='Escape'&&!a.hidden){e.preventDefault();close();}});}})();</script>";
}

}  // namespace horeyeus::search_presets
