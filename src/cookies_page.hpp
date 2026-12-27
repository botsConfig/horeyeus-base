// The page "Cookies" (perow://cookies/): which websites remember the user, in plain words. Pure C++, header-only.
// Included by tools_pages.hpp at the place of cookies_html, after tools_pages_detail::page, which page_html uses: include
// that header, not this one.
//
// rows_json: groups as cookies_to_json gives them, [{"site":S,"cookies":[{domain,name,path,expires (unix seconds, 0 or
// missing = until the window closes),secure,httpOnly}]}], rendered as given. A flat array of cookies {domain,name,
// expires,secure,http_only|httpOnly,same_site} is accepted too and grouped by domain. A cookie's value is a sign-in
// secret: it is never read, so it cannot reach the page.
// The page sends cookie-delete:{domain} (a whole website), cookie-delete:{domain,name} (one cookie: its own domain, else
// the website's) and, after a question in the page, clear_cookies (the message the privacy page already uses).
#pragma once

#include "builtin_extra_pages.hpp"  // extra_html_escape, history_civil_from_days, slash_focus_script
#include "passkeys.hpp"             // Json, json_parse

#include <algorithm>
#include <cstddef>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::cookies_page {

inline constexpr long long kLastExpiry = 253402300799LL;  // 31 December 9999, the last date with a four digit year

// ==================== WHAT IS LISTED ====================
struct Cookie {
    std::string name, domain;
    long long expires = 0;     // unix seconds; 0 = until the window closes
    std::string expires_text;  // an end date that was given as words
    bool secure = false, http_only = false;
    std::string same_site;
};

struct Site {
    std::string key;
    std::vector<Cookie> cookies;
};

inline std::vector<Site> read(const std::string& rows_json) {
    std::vector<Site> sites;
    passkeys::Json root;
    if (!passkeys::json_parse(rows_json, root, 16) || !root.is_array()) return sites;
    const auto cookie = [](const passkeys::Json& it) {
        Cookie c;
        c.name = it.get_string("name");
        c.domain = it.get_string("domain");
        const passkeys::Json* ex = it.find("expires");
        if (ex && ex->is_number() && ex->number > 0)
            c.expires = ex->number < static_cast<double>(kLastExpiry) ? static_cast<long long>(ex->number) : kLastExpiry;
        else if (ex && ex->is_string())
            c.expires_text = ex->string;
        c.secure = it.get_bool("secure");
        c.http_only = it.get_bool("http_only", it.get_bool("httpOnly"));
        c.same_site = it.get_string("same_site", it.get_string("sameSite"));
        return c;
    };
    for (const auto& it : root.items) {
        if (!it.is_object()) continue;
        const passkeys::Json* group = it.find("cookies");
        if (group && group->is_array()) {  // already grouped: keep the groups as given
            Site s;
            s.key = it.get_string("site");
            if (s.key.empty()) continue;
            for (const auto& c : group->items)
                if (c.is_object()) s.cookies.push_back(cookie(c));
            sites.push_back(std::move(s));
            continue;
        }
        const std::string domain = it.get_string("domain");
        if (domain.empty()) continue;
        auto at = std::find_if(sites.begin(), sites.end(), [&](const Site& s) { return s.key == domain; });
        if (at == sites.end()) {
            sites.push_back({domain, {}});
            at = sites.end() - 1;
        }
        at->cookies.push_back(cookie(it));
    }
    return sites;
}

// ==================== TEXTS ====================
inline std::string count_text(std::size_t n, const char* word) {
    return std::to_string(n) + " " + word + (n == 1 ? "" : "s");
}

// A website's name as it is shown: without anything that reads like a user name and password.
inline std::string shown_site(const std::string& name) {
    const std::size_t at = name.rfind('@');
    return at == std::string::npos ? name : name.substr(at + 1);
}

// "1 January 2027", the day in UTC.
inline std::string date_text(long long t) {
    static const char* const months[] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};
    long long year = 0;
    unsigned month = 1, day = 1;
    history_civil_from_days(t / 86400, year, month, day);
    return std::to_string(day) + " " + months[month - 1] + " " + std::to_string(year);
}

inline std::string valid_text(long long expires, long long now) {
    if (expires <= 0) return "Until you close this window";
    if (expires <= now) return "Ended";
    return "Valid until " + date_text(expires);
}

inline std::string flags_text(const Cookie& c) {
    std::string out;
    const auto add = [&out](const std::string& f) { out += (out.empty() ? "" : ", ") + f; };
    if (c.secure) add("Secure");
    if (c.http_only) add("HttpOnly");
    if (!c.same_site.empty()) add("SameSite=" + c.same_site);
    return out.empty() ? "None" : out;
}

// The line after a website was deleted.
inline std::string deleted_text(std::size_t count, const std::string& site) {
    return "Deleted " + count_text(count, "cookie") + " of " + site + ". You are signed out there.";
}

// The question before everything is deleted.
inline std::string ask_text(std::size_t websites) {
    if (websites == 1) return "Delete the cookies of this website? You will be signed out there.";
    return "Delete the cookies of all " + std::to_string(websites) + " websites? You will be signed out everywhere.";
}

// ==================== THE PAGE ====================
// The page's JavaScript. It takes a deleted row away at once and keeps, in sessionStorage, what the page needs to look
// the same after the browser loaded it again: search, opened websites, place, and for ten seconds the line and focus.
// Names reach the page only through textContent.
inline const char* script() {
    return R"JS(
const CK_KEY='hy_cookies';
function ckEl(id){return document.getElementById(id);}
function ckSites(){return Array.from(document.querySelectorAll('#ck-list [data-site]'));}
function ckRows(s){return Array.from(s.querySelectorAll('[data-cookie]'));}
function ckCount(n,word){return n+' '+word+(n===1?'':'s');}
function ckName(s){return s.querySelector('.row-title').textContent;}
function ckHost(d){d=d.toLowerCase().replace(/^\.+/,'');return d.length>4&&d.indexOf('www.')===0?d.slice(4):d;}
// The rows the browser deletes with one cookie: the same name on the same host. An empty name is a name like any other.
function ckSame(x,name,host){return x.dataset.name===name&&ckHost(x.dataset.domain)===host;}
function ckSay(text){const m=ckEl('ck-msg');m.hidden=!text;m.textContent=text;}
function ckAskOff(){ckEl('ck-ask').classList.remove('show');ckEl('ck-all').hidden=false;}
function ckRefresh(){const all=ckSites(),typed=ckEl('ck-q').value.trim(),q=typed.toLowerCase();let shown=0;
all.forEach(function(s){s.querySelector('.ck-n').textContent=ckCount(ckRows(s).length,'cookie');
s.hidden=!!q&&s.dataset.q.toLowerCase().indexOf(q)<0;if(!s.hidden)shown++;});
const none=!all.length;
ckEl('ck-search').hidden=none;ckEl('ck-list').hidden=none;ckEl('ck-empty').hidden=!none;
ckEl('ck-none').hidden=none||shown>0;ckEl('ck-end').hidden=!shown;ckEl('ck-what').textContent=typed;
ckEl('ck-cnt').textContent=(q?shown+' of ':'')+ckCount(all.length,'website');
ckEl('ck-ask-q').textContent=all.length===1?'Delete the cookies of this website? You will be signed out there.'
:'Delete the cookies of all '+all.length+' websites? You will be signed out everywhere.';}
function ckOpen(s,on){const b=s.querySelector('.ck-show');s.querySelector('.ck-list').hidden=!on;
b.textContent=on?'Hide cookies':'Show cookies';b.setAttribute('aria-expanded',on?'true':'false');
b.setAttribute('aria-label',(on?'Hide':'Show')+' the cookies of '+ckName(s));}
// The focus as data, so that it is found again after the page was loaded again.
function ckDescribe(e){if(e.id==='ck-q')return{k:'q'};if(e.id==='ck-privacy')return{k:'empty'};
const s=e.closest('[data-site]'),r=e.closest('[data-cookie]');
return r?{k:'cookie',s:s.dataset.domain,n:r.dataset.name,d:r.dataset.domain}:{k:'site',s:s.dataset.domain};}
function ckFind(f){if(f.k==='q')return ckEl('ck-q');if(f.k==='empty')return ckEl('ck-privacy');
const s=ckSites().find(function(x){return x.dataset.domain===f.s;});if(!s)return null;
if(f.k==='cookie'){const r=ckRows(s).find(function(x){return x.dataset.name===f.n&&x.dataset.domain===f.d;});
if(r)return r.querySelector('.ck-one');}
return s.querySelector('.ck-del');}
function ckSeen(e){return !!e&&e.getClientRects().length>0;}
function ckFirst(){const all=ckSites(),s=all.find(function(x){return !x.hidden;});
return s?s.querySelector('.ck-del'):ckEl(all.length?'ck-q':'ck-privacy');}
// After the website at place i went: the next one shown, else the one before, else the search field or the empty page.
function ckNextSite(all,i){const s=all.slice(i+1).concat(all.slice(0,i).reverse()).find(function(x){return x.isConnected&&!x.hidden;});
return s?s.querySelector('.ck-del'):ckFirst();}
function ckSave(focus){try{const m=ckEl('ck-msg');sessionStorage.setItem(CK_KEY,JSON.stringify({q:ckEl('ck-q').value,
open:ckSites().filter(function(s){return !s.querySelector('.ck-list').hidden;}).map(function(s){return s.dataset.domain;}),
y:window.scrollY,msg:m.hidden?'':m.textContent,focus:focus,t:Date.now()}));}catch(_){}}
// After a deletion: the line, the focus and the state, all before the message leaves the page.
function ckDone(text,focus){ckAskOff();ckSay(text);focus.focus();ckSave(ckDescribe(focus));}
function toggleSite(b){const s=b.closest('[data-site]');ckOpen(s,s.querySelector('.ck-list').hidden);ckSay('');ckSave(null);}
function delSite(b){const s=b.closest('[data-site]'),all=ckSites(),i=all.indexOf(s),text=s.dataset.done;
s.remove();ckRefresh();ckDone(text,ckNextSite(all,i));
post('cookie-delete:'+JSON.stringify({domain:s.dataset.domain}));}
function delCookie(b){const r=b.closest('[data-cookie]'),s=r.closest('[data-site]'),all=ckSites(),i=all.indexOf(s);
const rows=ckRows(s),at=rows.indexOf(r),name=r.dataset.name,host=ckHost(r.dataset.domain||s.dataset.domain),site=ckName(s);
const gone=rows.filter(function(x){return x===r||ckSame(x,name,host);});
gone.forEach(function(x){s.querySelector('tr[data-i="'+x.dataset.i+'"]').remove();x.remove();});
const left=ckRows(s),counted=/^Deleted \d+ cookies?/;
const text='Deleted the cookie '+(name||'without a name')+' of '+site+'.';
if(!left.length)s.remove();else{s.dataset.done=s.dataset.done.replace(counted,'Deleted '+ckCount(left.length,'cookie'));
s.dataset.q=[site].concat(left.map(function(x){return x.dataset.name;})).join(' ');}
ckRefresh();
const next=rows.slice(at+1).find(function(x){return x.isConnected;});
ckDone(text,s.isConnected&&!s.hidden?(next?next.querySelector('.ck-one'):s.querySelector('.ck-del')):ckNextSite(all,i));
post('cookie-delete:'+JSON.stringify({domain:r.dataset.domain||s.dataset.domain,name:r.dataset.name}));}
function ckAsk(on){if(on){ckSay('');ckSave(null);}ckEl('ck-ask').classList.toggle('show',on);ckEl('ck-all').hidden=on;
ckEl(on?'ck-no':'ck-all').focus();}
function askKey(e){if(e.key==='Escape'){e.preventDefault();ckAsk(false);}}
function confirmAll(){ckSites().forEach(function(s){s.remove();});ckRefresh();
ckDone('Deleted all cookies. You are signed out everywhere.',ckEl('ck-privacy'));post('clear_cookies');}
function ckSearch(){ckAskOff();ckSay('');ckRefresh();ckSave(null);}
function ckClear(e){e.preventDefault();const q=ckEl('ck-q');q.value='';ckSearch();q.focus();}
document.addEventListener('DOMContentLoaded',function(){let st=null;
try{st=JSON.parse(sessionStorage.getItem(CK_KEY)||'null');}catch(_){}
if(!st)return;
ckEl('ck-q').value=st.q||'';
const open=st.open||[];ckSites().forEach(function(s){if(open.indexOf(s.dataset.domain)>=0)ckOpen(s,true);});
ckRefresh();
const age=Date.now()-st.t;
if(age>=0&&age<10000){ckSay(st.msg||'');if(st.focus){const f=ckFind(st.focus);(ckSeen(f)?f:ckFirst()).focus();}}
window.scrollTo(0,st.y||0);});
)JS";
}

// One website: its row and, hidden until asked for, its cookies and their technical details.
inline void write_site(std::ostringstream& out, const Site& s, std::size_t index, long long now) {
    const std::string name = shown_site(s.key), e = extra_html_escape(name), id = "ck-" + std::to_string(index);
    std::string q = name;
    for (const auto& c : s.cookies) q += " " + c.name;
    out << "<div class=\"ck\" data-site data-domain=\"" << extra_html_escape(s.key) << "\" data-q=\"" << extra_html_escape(q)
        << "\" data-done=\"" << extra_html_escape(deleted_text(s.cookies.size(), name)) << "\"><div class=\"row\">"
        << "<div><span class=\"row-title\">" << e << "</span><span class=\"row-desc ck-n\">" << count_text(s.cookies.size(), "cookie")
        << "</span></div><div class=\"row-ctl\">"
        << "<button type=\"button\" class=\"btn btn-sm btn-ghost ck-show\" aria-expanded=\"false\" aria-controls=\"" << id
        << "\" aria-label=\"Show the cookies of " << e << "\" onclick=\"toggleSite(this)\">Show cookies</button>"
        << "<button type=\"button\" class=\"btn btn-sm btn-del ck-del\" aria-label=\"Delete the cookies of " << e
        << "\" onclick=\"delSite(this)\">Delete</button></div></div><div class=\"ck-list\" id=\"" << id << "\" hidden>";
    std::ostringstream table;
    for (std::size_t i = 0; i < s.cookies.size(); ++i) {
        const Cookie& c = s.cookies[i];
        const std::string& domain = c.domain.empty() ? s.key : c.domain;
        const std::string title = extra_html_escape(c.name.empty() ? std::string("(no name)") : c.name);
        const std::string until = c.expires_text.empty() ? valid_text(c.expires, now) : "Valid until " + c.expires_text;
        std::string exact = c.expires_text;
        if (c.expires > 0) exact = tools_pages_detail::utc_text(c.expires);
        if (exact.empty()) exact = c.expires > 0 ? date_text(c.expires) : std::string("When the window closes");
        out << "<div class=\"row\" data-cookie data-i=\"" << i << "\" data-name=\"" << extra_html_escape(c.name) << "\" data-domain=\""
            << extra_html_escape(domain) << "\"><div><span class=\"row-title\">" << title << "</span><span class=\"row-desc\">"
            << extra_html_escape(until) << "</span></div><button type=\"button\" class=\"btn btn-sm btn-ghost ck-one\" "
            << "aria-label=\"Delete the cookie " << title << " of " << e << "\" onclick=\"delCookie(this)\">Delete</button></div>";
        table << "<tr data-i=\"" << i << "\"><td>" << title << "</td><td>" << extra_html_escape(shown_site(domain)) << "</td><td>"
              << extra_html_escape(exact) << "</td><td>" << extra_html_escape(flags_text(c)) << "</td></tr>";
    }
    out << "<details class=\"ck-tech\"><summary>Technical details</summary><div class=\"tablewrap\"><table class=\"sitegrid\">"
        << "<thead><tr><th>Name</th><th>Domain</th><th>Expires</th><th>Flags</th></tr></thead><tbody>" << table.str()
        << "</tbody></table></div></details></div></div>";
}

inline std::string page_html(const std::string& rows_json, const UserConfig* cfg, long long now) {
    const std::vector<Site> sites = read(rows_json);
    const bool none = sites.empty();
    const char* const gone = none ? " hidden" : "";
    std::ostringstream body;
    body << "<section class=\"card\"><div class=\"searchrow\" id=\"ck-search\"" << gone << ">"
         << "<input id=\"ck-q\" type=\"search\" autocomplete=\"off\" placeholder=\"Search websites and cookies\" "
            "aria-label=\"Search websites and cookies\" oninput=\"ckSearch()\">"
            "<span class=\"badge\" id=\"ck-cnt\" role=\"status\" aria-live=\"polite\" style=\"flex:none;white-space:nowrap\">"
         << count_text(sites.size(), "website") << "</span></div>"
         << "<p id=\"ck-msg\" class=\"ck-msg\" role=\"status\" hidden></p><div id=\"ck-list\"" << gone << ">";
    for (std::size_t i = 0; i < sites.size(); ++i) write_site(body, sites[i], i, now);
    body << "</div><div class=\"empty\" id=\"ck-none\" hidden><p class=\"empty-title\" style=\"overflow-wrap:anywhere;max-width:100%\">"
            "Nothing found for &ldquo;<span id=\"ck-what\"></span>&rdquo;</p>"
            "<a href=\"#\" onclick=\"ckClear(event)\">Clear search</a></div>"
         << "<div class=\"ck-end\" id=\"ck-end\"" << gone << ">"
            "<button type=\"button\" class=\"btn btn-del\" id=\"ck-all\" onclick=\"ckAsk(true)\">Delete all cookies</button>"
            "<div class=\"confirm\" id=\"ck-ask\" role=\"group\" aria-labelledby=\"ck-ask-q\" onkeydown=\"askKey(event)\">"
            "<span id=\"ck-ask-q\">" << ask_text(sites.size()) << "</span>"
            "<button type=\"button\" class=\"btn btn-del\" onclick=\"confirmAll()\">Delete all</button>"
            "<button type=\"button\" class=\"btn\" id=\"ck-no\" onclick=\"ckAsk(false)\">Cancel</button></div></div>"
         << "<div class=\"empty\" id=\"ck-empty\"" << (none ? "" : " hidden") << "><p class=\"empty-title\">No cookies right now</p>"
            "<p class=\"muted\">Websites you visit put them here. Cookies are forgotten when you close the browser, unless you "
            "choose otherwise under <a id=\"ck-privacy\" href=\"perow://settings/?tab=privacy#stay-signed-in\">"
            "Privacy and security</a>.</p></div></section>"
         << slash_focus_script("ck-q");
    return tools_pages_detail::page(
        "Cookies",
        "With cookies a website remembers you, for example that you are signed in. Cookies of isolated and Tor tabs are not "
        "listed here.",
        "<a class=\"btn\" href=\"perow://site-settings/\">Settings for single websites</a>"
        "<a class=\"btn\" href=\"perow://clear-data/\">Delete browsing data</a>",
        body.str(), script(), "Cookies", cfg);
}

}  // namespace horeyeus::cookies_page
