// "All open tabs", sorted by site, by roman a. s. arco. Which group a tab belongs to, the order of the groups, their heads
// and the script that moves the rows of the page between the two orders. Pure functions.
//
// Part of tabs_page.hpp, which includes this file after TabRow; including this file first works too (hence no pragma once).
#ifndef HOREYEUS_TABS_PAGE_ROWS
#include "tabs_page.hpp"
#elif !defined(HOREYEUS_TABS_BY_SITE_HPP)
#define HOREYEUS_TABS_BY_SITE_HPP

#include "session_edit.hpp"
#include "site_modes.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus::tabs_by_site {

using tabs_page::TabRow;

// Keys of the groups that are no website. A host name cannot hold '#', so these never meet a site; private rows have the
// plain word, and a host of that name gets another key.
constexpr const char* kPagesKey = "#pages";
constexpr const char* kFilesKey = "#files";
constexpr const char* kOtherKey = "#other";
constexpr const char* kPrivateKey = "private";
constexpr const char* kPrivateHostKey = "private#site";

// The group of a row. A private row is decided by its kind alone: its address is never looked at.
inline std::string site_key(const TabRow& row) {
    namespace se = session_edit;
    if (tabs_page::is_private(row.kind)) return kPrivateKey;
    if (row.kind == tabs_page::Kind::Page || row.url.empty() || se::detail::starts_with_scheme(row.url, "perow://") ||
        se::detail::starts_with_scheme(row.url, "about:"))
        return kPagesKey;
    if (se::detail::starts_with_scheme(row.url, "file:")) return kFilesKey;
    const std::string host = se::site_of(row.url);  // without user name, password, port and "www."
    if (host.empty()) return kOtherKey;
    const std::string base = site_modes::base_domain(host);
    const std::string key = base.empty() ? host : base;  // base_domain refuses names with other characters
    return key == kPrivateKey ? std::string(kPrivateHostKey) : key;
}

struct Group {
    std::string key, title;
    std::vector<size_t> rows;  // positions in the list given to group(), in its order
    size_t closable = 0;       // the tabs that are not pinned
};

namespace detail {

// Websites first, then the browser's own pages, files, anything else and the private tabs.
inline int rank(const std::string& key) {
    return key == kPagesKey ? 1 : key == kFilesKey ? 2 : key == kOtherKey ? 3 : key == kPrivateKey ? 4 : 0;
}

inline std::string title_of(const std::string& key) {
    switch (rank(key)) {
        case 1: return "PEROW pages";
        case 2: return "Files";
        case 3: return "Other pages";
        case 4: return "Private tabs";
        default: return key == kPrivateHostKey ? std::string(kPrivateKey) : key;
    }
}

// "tab of example.org" / "tabs of example.org", "file" / "files": what the sentences of a head are made of.
inline std::string noun(const Group& g, size_t n) {
    const bool one = n == 1;
    switch (rank(g.key)) {
        case 1: return one ? "PEROW page" : "PEROW pages";
        case 2: return one ? "file" : "files";
        case 3: return one ? "other page" : "other pages";
        case 4: return one ? "private tab" : "private tabs";
        default: return (one ? "tab of " : "tabs of ") + g.title;
    }
}

}  // namespace detail

// The largest websites first, the same size in the order of the alphabet; the other groups after them.
inline std::vector<Group> group(const std::vector<TabRow>& rows) {
    std::map<std::string, Group> by_key;
    for (size_t i = 0; i < rows.size(); ++i) {
        const std::string key = site_key(rows[i]);
        Group& g = by_key[key];
        g.key = key;
        g.rows.push_back(i);
        if (!rows[i].pinned) ++g.closable;
    }
    std::vector<Group> out;
    for (auto& entry : by_key) {
        entry.second.title = detail::title_of(entry.first);
        out.push_back(std::move(entry.second));
    }
    std::sort(out.begin(), out.end(), [](const Group& a, const Group& b) {
        const int ra = detail::rank(a.key), rb = detail::rank(b.key);
        if (ra != rb) return ra < rb;
        if (a.rows.size() != b.rows.size()) return a.rows.size() > b.rows.size();
        return a.title != b.title ? a.title < b.title : a.key < b.key;
    });
    return out;
}

// The head of a group as the page loads. A group with one tab has the name and number only (the row below has the tick box
// and the button already); a group of pinned tabs has a tick box that is off.
inline std::string group_head_html(const Group& g) {
    namespace d = tools_pages_detail;
    const size_t n = g.rows.size();
    const bool single = n == 1, pinned_only = g.closable == 0;
    const std::string one = detail::noun(g, 1), many = detail::noun(g, 2);
    const std::string tick = pinned_only ? "All " + many + " are pinned" : "Select all " + many;
    const bool every = g.closable == n || pinned_only;  // a button that is not shown counts nothing
    const std::string text = every ? std::string("Close all") : "Close " + std::to_string(g.closable);
    const std::string name = every ? "Close all " + many : "Close " + std::to_string(g.closable) + " " + detail::noun(g, g.closable);
    std::ostringstream o;
    o << "<div class=\"tb-gh\" data-key=\"" << d::esc(g.key) << "\" data-name=\"" << d::esc(g.title) << "\" data-one=\"" << d::esc(one)
      << "\" data-many=\"" << d::esc(many) << "\"" << (detail::rank(g.key) == 0 ? " data-web=\"1\"" : "") << ">"
      << "<label class=\"pick-c\"><input type=\"checkbox\" autocomplete=\"off\" aria-label=\"" << d::esc(tick) << "\""
      << (pinned_only ? " disabled" : "") << (single ? " hidden" : "") << "></label>"
      << "<h3>" << d::esc(g.title) << "</h3><span class=\"muted\">" << n << (single ? " tab" : " tabs") << "</span>"
      << "<button type=\"button\" class=\"btn btn-ghost btn-sm\" aria-label=\"" << d::esc(name) << "\""
      << (single || pinned_only ? " hidden" : "") << ">" << text << "</button></div>";
    return o.str();
}

// Part of the script of the tabs page: uses its el, rows, box, ticked, plural, endAsk, requestClose and TB_ASK.
inline const char* script() {
    return R"JS(
var TB_BY='window',TB_HEADS=[];
function tbGroupRows(h){return rows().filter(function(r){return r.dataset.site===h.dataset.key;});}
function tbHeadOf(key){return TB_HEADS.filter(function(h){return h.dataset.key===key;})[0];}
function tbByN(a,b){return a.dataset.n-b.dataset.n;}
function tbLayout(){var list=el('tb-list'),store=el('tb-heads'),all=rows().sort(tbByN);
if(TB_BY==='site')TB_HEADS.forEach(function(h){list.appendChild(h);all.forEach(function(r){if(r.dataset.site===h.dataset.key)list.appendChild(r);});});
else{all.forEach(function(r){list.appendChild(r);});TB_HEADS.forEach(function(h){store.appendChild(h);});}}
function tbHeads(){var q=el('tb-q').value.trim();
TB_HEADS=TB_HEADS.filter(function(h){var a=tbGroupRows(h);if(!a.length){h.remove();return false;}
var vis=a.filter(function(r){return !r.hidden;}),pick=vis.filter(function(r){return !r.dataset.pinned;});
var free=a.some(function(r){return !r.dataset.pinned;}),single=a.length===1,every=pick.length===a.length;
var c=h.querySelector('input'),b=h.querySelector('button'),n=pick.filter(function(r){return box(r).checked;}).length;
h.hidden=!vis.length;h.querySelector('.muted').textContent=(q?vis.length+' of ':'')+plural(a.length,'tab','tabs');
c.hidden=single;c.disabled=!pick.length;c.checked=n>0&&n===pick.length;c.indeterminate=n>0&&n<pick.length;
c.setAttribute('aria-label',free?'Select all '+h.dataset.many:'All '+h.dataset.many+' are pinned');
b.hidden=single||!pick.length;b.textContent=every?'Close all':'Close '+pick.length;
b.setAttribute('aria-label',every?'Close all '+h.dataset.many:'Close '+pick.length+' '+(pick.length===1?h.dataset.one:h.dataset.many));
return true;});}
function tbAfterGroup(h){var next=TB_HEADS.slice(TB_HEADS.indexOf(h)+1);return function(){
var g=next.filter(function(x){return x.isConnected&&!x.hidden;})[0];
if(g){var c=g.querySelector('input');if(!c.hidden&&!c.disabled){c.focus();return;}
var r=tbGroupRows(g).filter(function(x){return !x.hidden;})[0];if(r)r.querySelector('.pick-go').focus();return;}
if(rows().length)el('tb-q').focus();else document.querySelector('a[href="perow://recently-closed/"]').focus();};}
function tbEmptied(r){if(TB_BY!=='site')return null;var h=tbHeadOf(r.dataset.site);return h&&tbGroupRows(h).length===1?tbAfterGroup(h):null;}
function tbSiteName(){var sel=ticked();if(sel.length<2)return '';var h=tbHeadOf(sel[0].dataset.site);if(!h||!h.dataset.web)return '';
var free=tbGroupRows(h).filter(function(r){return !r.dataset.pinned;});
return free.length===sel.length&&free.every(function(r){return box(r).checked;})?h.dataset.name:'';}
function tbShowBy(by){TB_BY=by;Array.prototype.forEach.call(document.querySelectorAll('#tb-by button'),function(b){
b.setAttribute('aria-pressed',b.dataset.by===by?'true':'false');});tbLayout();}
function tbKeepBy(by){try{sessionStorage.setItem('hy_tabs_by',by);}catch(_){}}
function tbPickBy(by){if(TB_ASK&&TB_ASK.opener.closest('.tb-gh'))endAsk(false);tbShowBy(by);tbKeepBy(by);
try{history.replaceState(null,'',by==='site'?'perow://tabs/?by=site':'perow://tabs/');}catch(_){}}
function tbBySite(){TB_HEADS=Array.prototype.slice.call(document.querySelectorAll('.tb-gh'));
TB_HEADS.forEach(function(h){var c=h.querySelector('input'),b=h.querySelector('button');
c.addEventListener('change',function(){tbGroupRows(h).forEach(function(r){if(!r.hidden&&!r.dataset.pinned)box(r).checked=c.checked;});});
b.addEventListener('click',function(){var list=tbGroupRows(h).filter(function(r){return !r.hidden&&!r.dataset.pinned;});
requestClose(list,'tab','tabs',b,'Close '+list.length+' '+h.dataset.many+'?',tbAfterGroup(h));});});
Array.prototype.forEach.call(document.querySelectorAll('#tb-by button'),function(b){b.addEventListener('click',function(){tbPickBy(b.dataset.by);});});
var by=null;try{by=new URLSearchParams(location.search||window.__pageQuery||'').get('by');}catch(_){}
if(by===null){try{by=sessionStorage.getItem('hy_tabs_by');}catch(_){}}else tbKeepBy(by==='site'?'site':'window');
tbShowBy(by==='site'?'site':'window');}
)JS";
}

}  // namespace horeyeus::tabs_by_site

#endif
