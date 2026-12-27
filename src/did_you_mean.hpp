#pragma once
// "Did you mean" for mistyped addresses, and perow://pages/, the list of all built-in pages. Used by the load error
// page on all ports. Everything is decided on this computer from the tables below: nothing is looked up, opened or
// remembered. The typed address is untrusted text; an offered link is always built from these tables or from a checked
// host name and starts with https:// or perow://.

#include "config.hpp"
#include "navigation.hpp"
#include "page_art.hpp"
#include "page_style.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

// ==================== BUILT-IN PAGES ====================
struct InternalPage {
    const char* host;
    const char* title;
    const char* text;
};

// Only pages that work on this system and are meant to be opened by hand. One page per line.
inline const std::vector<InternalPage>& internal_pages() {
    static const std::vector<InternalPage> pages = [] {
        std::vector<InternalPage> v = {
            {"home", "Start page", "Search, your top sites and the tools."},
            {"bookmarks", "Bookmarks", "Pages you saved, in folders."},
            {"history", "History", "Pages you visited, day by day."},
            {"downloads", "Downloads", "Files you downloaded and their progress."},
#if defined(__linux__)
            {"reading", "Reading list", "Pages you saved to read later."},
#endif
            {"notes", "Notes", "Notes, checklists and mind maps on one board."},
#if defined(__linux__)
            {"sessions", "Saved sessions", "Groups of tabs you saved to open again."},
            {"recently-closed", "Recently closed tabs", "Tabs you closed, ready to open again."},
            {"tabs", "All open tabs", "Search, close and save the tabs of this window."},
#endif
            {"settings", "Settings", "Everything you can change in PEROW."},
#if defined(__linux__)
            {"shortcuts", "Keyboard shortcuts", "Every action and its keys."},
            {"onboarding", "Set up PEROW", "The short walkthrough from the first start."},
            {"help", "Where is it?", "Names from Chrome and Firefox, and what they are called here."},
            {"import", "Import from another browser", "Bring bookmarks and history from Chrome, Firefox and others."},
            {"site-settings", "Site settings", "Zoom and permissions for single websites."},
            {"cookies", "Cookies", "Which sites stored cookies, and how to delete them."},
            {"privacy-report", "Privacy report", "What was blocked and what was stored."},
            {"storage", "Stored on this computer", "Every kind of data PEROW keeps, and its size."},
            {"clear-data", "Delete browsing data", "Remove history, cookies and more for a time range."},
            {"passwords", "Passwords", "Your saved logins."},
            {"passkeys", "Passkeys", "Sign in to websites without a password."},
#endif
            {"extensions", "Extensions", "Add-ons that change how PEROW works."},
#if defined(__linux__)
            {"reskins", "Reskins", "Complete looks for the whole browser."},
            {"market", "Extensions and themes market", "Extensions and themes made by others."},
            {"forum", "Forum", "Questions and answers from other users."},
#endif
            {"account", "Account", "Sign in for the forum and the market."},
        };
#if defined(__linux__)
        if (kAiCompanionAvailable) v.push_back({"ai", "PEROW AI", "The assistant and its settings."});
        v.push_back({"about", "About PEROW", "Version and details for a bug report."});
#endif
        return v;
    }();
    return pages;
}

namespace did_you_mean_detail {

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string escape(const std::string& s) {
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

// Well-known sites a mistyped name is compared with.
inline const std::vector<std::string>& known_sites() {
    static const std::vector<std::string> sites = {
        "google.com",       "youtube.com",    "wikipedia.org",   "github.com",     "gitlab.com",     "facebook.com",
        "instagram.com",    "twitter.com",    "reddit.com",      "amazon.com",     "netflix.com",    "linkedin.com",
        "whatsapp.com",     "yahoo.com",      "duckduckgo.com",  "bing.com",       "microsoft.com",  "apple.com",
        "paypal.com",       "twitch.tv",      "discord.com",     "spotify.com",    "tiktok.com",     "ebay.com",
        "openai.com",       "claude.ai",      "stackoverflow.com", "mozilla.org",  "pinterest.com",  "telegram.org",
        "zoom.us",          "dropbox.com",    "gmail.com",       "outlook.com",    "office.com",     "imdb.com",
        "steampowered.com", "cloudflare.com", "proton.me",       "archive.org",    "aliexpress.com", "brave.com",
        "startpage.com",    "horeyeus.com",
    };
    return sites;
}

inline bool is_known_site(const std::string& host) {
    const auto& k = known_sites();
    return std::find(k.begin(), k.end(), host) != k.end();
}

// The built-in page another name stands for, "" for none. The names are too far off for the edit distance; the page
// may be missing from this build, so the caller looks it up in internal_pages().
inline std::string page_for_other_name(const std::string& name) {
    static const std::pair<const char*, const char*> kOther[] = {
        {"reading-list", "reading"},  {"readinglist", "reading"},  {"read-later", "reading"},
        {"preferences", "settings"},  {"options", "settings"},     {"addons", "extensions"},
        {"add-ons", "extensions"},    {"plugins", "extensions"},   {"bookmark", "bookmarks"},
        {"favorites", "bookmarks"},   {"closed-tabs", "recently-closed"},
    };
    for (const auto& [other, host] : kOther)
        if (name == other) return host;
    return "";
}

// "www.name.tld" -> "name.tld" ("www.com" stays).
inline std::string strip_www(const std::string& host) {
    if (host.rfind("www.", 0) == 0 && host.find('.', 4) != std::string::npos) return host.substr(4);
    return host;
}

// "ww.name.tld", "wwww.name.tld" and "wwwname.tld": `rest` gets the name without the damaged part.
inline bool damaged_www(const std::string& host, std::string& rest) {
    std::string r;
    if (host.rfind("ww.", 0) == 0) r = host.substr(3);
    else if (host.rfind("wwww.", 0) == 0) r = host.substr(5);
    else if (host.rfind("www", 0) == 0 && host.size() > 3 && std::isalpha(static_cast<unsigned char>(host[3]))) r = host.substr(3);
    else return false;
    if (!is_browser_domain(r)) return false;  // needs a name and an ending of its own
    rest = r;
    return true;
}

// A mistyped ending (".con") becomes the one that was meant.
inline std::string fix_ending(const std::string& host) {
    const auto dot = host.rfind('.');
    if (dot == std::string::npos) return host;
    const std::string end = host.substr(dot + 1);
    const auto any = [&end](std::initializer_list<const char*> list) {
        for (const char* e : list)
            if (end == e) return true;
        return false;
    };
    const std::string name = host.substr(0, dot + 1);
    if (any({"con", "cmo", "ocm", "cim", "vom", "xom", "comm", "cm", "co"})) return name + "com";
    if (any({"nte", "ent", "met"})) return name + "net";
    if (any({"ogr", "rog", "orgg"})) return name + "org";
    return host;
}

// The host of an http(s) address, lower case; "" when nothing may be offered for it (no web address, a port or a user
// name in it, an IP address, localhost, a local network name, or not a plain host name).
inline std::string web_host(const std::string& url) {
    const std::string low = lower(url.substr(0, 8));
    size_t start = 0;
    if (low.rfind("https://", 0) == 0) start = 8;
    else if (low.rfind("http://", 0) == 0) start = 7;
    else return "";
    const size_t end = url.find_first_of("/?#", start);
    std::string host = lower(url.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (!host.empty() && host.back() == '.') host.pop_back();
    if (!is_browser_domain(host)) return "";  // also refuses ':' (ports, IPv6), '@' and single words such as localhost
    if (is_ipv4_literal(host) || is_local_network_host(host)) return "";
    if (host.find_first_not_of("0123456789.") == std::string::npos) return "";
    return host;
}

}  // namespace did_you_mean_detail

// ==================== SUGGESTIONS ====================
// How many letters are wrong, missing, extra or swapped with the neighbour. Anything above `limit` is limit + 1.
inline int edit_distance(const std::string& a, const std::string& b, int limit) {
    const size_t n = a.size(), m = b.size();
    if ((n > m ? n - m : m - n) > static_cast<size_t>(limit)) return limit + 1;
    std::vector<int> two(m + 1), one(m + 1), cur(m + 1);
    for (size_t j = 0; j <= m; ++j) one[j] = static_cast<int>(j);
    for (size_t i = 1; i <= n; ++i) {
        cur[0] = static_cast<int>(i);
        for (size_t j = 1; j <= m; ++j) {
            int d = (std::min)({one[j] + 1, cur[j - 1] + 1, one[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) d = (std::min)(d, two[j - 2] + 1);
            cur[j] = d;
        }
        two.swap(one);
        one.swap(cur);
    }
    return (std::min)(one[m], limit + 1);
}

// Up to three built-in pages whose name is at most two letters off the one in a perow:// address, best first. A known
// other name of a page offers that page alone.
inline std::vector<const InternalPage*> suggest_internal(const std::string& url) {
    std::vector<const InternalPage*> out;
    const std::string low = did_you_mean_detail::lower(url);
    if (low.rfind("perow://", 0) != 0) return out;
    const size_t end = low.find_first_of("/?#", 8);
    const std::string host = low.substr(8, end == std::string::npos ? std::string::npos : end - 8);
    if (host.empty()) return out;
    const std::string meant = did_you_mean_detail::page_for_other_name(host);
    for (const auto& p : internal_pages())
        if (meant == p.host) return {&p};
    std::vector<std::pair<int, const InternalPage*>> hits;
    for (const auto& p : internal_pages()) {
        const std::string name = p.host;
        const int d = edit_distance(host, name, 2);
        if (d <= 2 && d < static_cast<int>(name.size())) hits.push_back({d, &p});  // "zz" is not a mistyped "ai"
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& h : hits) {
        if (out.size() == 3 || (hits.front().first == 0 && h.first != 0)) break;  // only the letter case was wrong
        out.push_back(h.second);
    }
    return out;
}

// "https://host/" for a web address that looks like a typing mistake, else "". Only the start of the site: path and
// query could carry private details to another site.
inline std::string suggest_website(const std::string& url) {
    namespace dym = did_you_mean_detail;
    const std::string host = dym::web_host(url);
    if (host.empty() || dym::is_known_site(host) || dym::is_known_site(dym::strip_www(host))) return "";

    std::string name = dym::strip_www(host);
    bool www = name != host;
    std::string rest;
    const bool broken_www = dym::damaged_www(host, rest);
    if (broken_www) {
        name = dym::strip_www(rest);
        www = true;
    }
    const std::string fixed = dym::fix_ending(name);
    if (dym::is_known_site(fixed)) return "https://" + fixed + "/";
    for (const auto& site : dym::known_sites())
        if (edit_distance(fixed, site, 1) == 1) return "https://" + site + "/";
    if (!broken_www && fixed == name) return "";
    return "https://" + std::string(www ? "www." : "") + fixed + "/";
}

// The "Did you mean ...?" paragraph of the load error page; "" when there is nothing to offer. `cause` is the one of
// classify_load_error(): websites only for "not-found", built-in pages only for "missing-page".
inline std::string guess_offer_html(const std::string& cause, const std::string& url) {
    std::vector<std::pair<std::string, std::string>> offers;  // address, name
    if (cause == "not-found") {
        const std::string site = suggest_website(url);
        if (!site.empty()) offers.push_back({site, site.substr(8, site.size() - 9)});
    } else if (cause == "missing-page") {
        for (const InternalPage* p : suggest_internal(url)) offers.push_back({std::string("perow://") + p->host + "/", p->title});
    }
    if (offers.empty()) return "";
    std::string out = "<p id=\"err-guess\" style=\"font-size:var(--t-lead)\">Did you mean ";
    for (size_t i = 0; i < offers.size(); ++i) {
        if (i) out += i + 1 == offers.size() ? " or " : ", ";
        out += "<a href=\"" + did_you_mean_detail::escape(offers[i].first) + "\">" + did_you_mean_detail::escape(offers[i].second) + "</a>";
    }
    return out + "?</p>";
}

// ==================== perow://pages/ ====================
inline bool is_pages_request(const std::string& url) {
    const std::string low = did_you_mean_detail::lower(url.substr(0, 14));
    return low.rfind("perow://pages", 0) == 0 && (low.size() == 13 || low[13] == '/' || low[13] == '?' || low[13] == '#');
}

inline std::string pages_html(const UserConfig& cfg) {
    const auto pal = cfg.palette();
    const auto& pages = internal_pages();
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>All PEROW pages // PEROW</title><style>" << page_base_css(pal)
        << ".pg-row{color:var(--fg);text-decoration:none}.pg-row:hover .row-title{color:var(--accent)}.pg-row code{flex:none}"
        << "</style></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/exploring", pal.is_light, 112, 91)
        << "<div><h1>All PEROW pages</h1>"
        << "<div class=\"muted\">Everything built into PEROW. You can also type these addresses in the address bar.</div></div></div>"
        << "<div class=\"actions\"><a class=\"btn\" href=\"perow://home/\">Start page</a></div></header>"
        << "<section class=\"card\"><div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px;\">"
        << "<input id=\"pg-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search pages\" aria-label=\"Search pages\">"
        << "<span class=\"badge\" id=\"pg-cnt\" role=\"status\" aria-live=\"polite\" style=\"flex:none;white-space:nowrap\">" << pages.size()
        << " pages</span></div>";
    for (const auto& p : pages)
        out << "<a class=\"row pg-row\" href=\"perow://" << p.host << "/\" data-page><div><span class=\"row-title\">" << p.title
            << "</span><span class=\"row-desc\">" << p.text << "</span></div><code class=\"muted\">perow://" << p.host << "/</code></a>";
    out << "<div class=\"empty\" id=\"pg-none\" hidden>" << art::img("empty/search", pal.is_light, 220, 132)
        << "<p class=\"empty-title\" id=\"pg-none-t\"></p><p class=\"muted\"><a href=\"#\" id=\"pg-clear\">Clear search</a></p></div>"
        << "</section><footer><span>PEROW &middot; All pages</span><span>by roman a. s. arco</span></footer></main>"
        << R"PGJS(<script>(function(){
var q=document.getElementById('pg-q'),cnt=document.getElementById('pg-cnt'),none=document.getElementById('pg-none'),rows=document.querySelectorAll('[data-page]');
function run(){var t=q.value.trim(),l=t.toLowerCase(),n=0;
 rows.forEach(function(r){var ok=!l||r.textContent.toLowerCase().indexOf(l)>=0;r.style.display=ok?'flex':'none';if(ok)n++;});
 cnt.textContent=n===1?'1 page':(l?n+' of '+rows.length:rows.length)+' pages';
 none.hidden=n>0;if(!n)document.getElementById('pg-none-t').textContent='No matches for \u201c'+t+'\u201d';}
q.addEventListener('input',run);
document.getElementById('pg-clear').addEventListener('click',function(e){e.preventDefault();q.value='';run();q.focus();});
document.addEventListener('keydown',function(e){if(e.key!=='/'||e.ctrlKey||e.metaKey||e.altKey)return;
 var t=e.target,n=t&&t.tagName;if(n==='INPUT'||n==='TEXTAREA'||n==='SELECT'||(t&&t.isContentEditable))return;
 e.preventDefault();q.focus();q.select();});
q.addEventListener('keydown',function(e){if(e.key!=='Escape')return;if(q.value){q.value='';run();}else q.blur();});
run();
})();</script></body></html>)PGJS";
    return out.str();
}

}  // namespace horeyeus
