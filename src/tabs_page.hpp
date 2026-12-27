#pragma once
// "All open tabs" (perow://tabs/), by roman a. s. arco. The tabs of one window as a list to sort out: go to a tab, close
// several, copy their addresses, save them as bookmarks. Pure functions; the browser fills the rows and handles the messages.
//
// Messages the page posts: tabs-select:<id>  tabs-close:<id,id,...>  tabs-bookmark:{"folder":"...","ids":"1,2,3"}
// Private tabs (isolated, Tor, Driftline) reach the page as a kind and a number only: no title, no address.

#include "bookmarks.hpp"
#include "tools_pages.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus::tabs_page {

// ==================== ROWS ====================
enum class Kind { Web, Page, Isolated, Tor, Driftline };  // Page = one of PEROW's own pages

struct TabRow {
    uint64_t id = 0;
    std::string title, url;
    bool pinned = false, playing = false, muted = false, unloaded = false, current = false;
    Kind kind = Kind::Web;
};

constexpr size_t kMaxIds = 500;  // per message; the page splits a longer close into several messages

inline bool is_private(Kind k) { return k == Kind::Isolated || k == Kind::Tor || k == Kind::Driftline; }

// Tor implies isolated, so it is asked first.
inline Kind classify(const std::string& url, bool isolated, bool tor, bool driftline) {
    if (driftline || url.rfind("goudp://", 0) == 0) return Kind::Driftline;
    if (tor) return Kind::Tor;
    if (isolated) return Kind::Isolated;
    return url.rfind("perow://", 0) == 0 ? Kind::Page : Kind::Web;
}

// A private row without its title and address; any other row unchanged.
inline TabRow private_row(TabRow row) {
    if (is_private(row.kind)) {
        row.title.clear();
        row.url.clear();
    }
    return row;
}

inline const char* private_title(Kind k) {
    return k == Kind::Tor ? "Tor tab" : k == Kind::Driftline ? "Driftline tab" : "Isolated tab";
}

// The name of one of PEROW's own pages.
inline std::string page_name(const std::string& url) {
    static const std::map<std::string, std::string> kNames = {
        {"", "Start page"},           {"home", "Start page"},           {"about", "About PEROW"},
        {"account", "Account"},       {"ai", "PEROW AI"},            {"bookmarks", "Bookmarks"},
        {"clear-data", "Clear browsing data"},                          {"cookies", "Cookies"},
        {"downloads", "Downloads"},   {"extensions", "Extensions"},     {"forum", "Forum"},
        {"history", "History"},       {"import", "Import data"},        {"market", "Market"},
        {"notes", "Notes"},           {"onboarding", "Set up PEROW"}, {"page-info", "Page info"},
        {"passkeys", "Passkeys"},     {"passwords", "Passwords"},       {"privacy-report", "Privacy report"},
        {"qr", "QR code"},            {"reading", "Reading list"},      {"recently-closed", "Recently closed"},
        {"reskins", "Reskins"},       {"sessions", "Saved sessions"},   {"settings", "Settings"},
        {"shortcuts", "Keyboard shortcuts"},                            {"site-settings", "Site settings"},
        {"source", "View source"},    {"tabs", "All open tabs"},        {"tor-blocked", "Tor is not ready"}};
    const std::string rest = url.rfind("perow://", 0) == 0 ? url.substr(8) : url;
    const auto it = kNames.find(rest.substr(0, rest.find_first_of("/?#")));
    return it == kNames.end() ? "PEROW page" : it->second;
}

// Only addresses that mean something outside this window: not private, not PEROW's own, not an empty page.
inline bool can_copy(const TabRow& row) {
    return row.kind == Kind::Web && !row.url.empty() && row.url.rfind("about:", 0) != 0 && row.url.rfind("perow://", 0) != 0;
}

// ==================== DUPLICATES ====================
// Same page = same address without the part after '#'. "" for a row that is never counted (private or without address).
inline std::string page_key(const TabRow& row) {
    return is_private(row.kind) ? std::string() : row.url.substr(0, row.url.find('#'));
}

// The tabs "Close duplicates" closes, in list order. A group keeps its pinned tabs; without one the current tab, else the
// first. A pinned tab is never in the result.
inline std::vector<uint64_t> duplicate_ids(const std::vector<TabRow>& rows) {
    std::map<std::string, std::vector<const TabRow*>> groups;
    for (const TabRow& r : rows) {
        const std::string key = page_key(r);
        if (!key.empty()) groups[key].push_back(&r);
    }
    std::set<const TabRow*> doomed;
    for (const auto& g : groups) {
        if (g.second.size() < 2) continue;
        const TabRow* keep = nullptr;
        bool any_pinned = false;
        for (const TabRow* r : g.second) {
            any_pinned = any_pinned || r->pinned;
            if (r->current && !keep) keep = r;
        }
        if (any_pinned) keep = nullptr;
        else if (!keep) keep = g.second.front();
        for (const TabRow* r : g.second) if (!r->pinned && r != keep) doomed.insert(r);
    }
    std::vector<uint64_t> out;
    for (const TabRow& r : rows) if (doomed.count(&r)) out.push_back(r.id);
    return out;
}

// ==================== MESSAGE PAYLOADS ====================
// "1,2,3": digits and commas, at most `max` numbers that fit 64 bits, no repeats. Anything else gives an empty list.
inline std::vector<uint64_t> parse_ids(const std::string& text, size_t max = kMaxIds) {
    std::vector<uint64_t> out;
    std::set<uint64_t> seen;
    uint64_t v = 0;
    bool digits = false;
    for (size_t i = 0; i <= text.size(); ++i) {
        const char c = i < text.size() ? text[i] : ',';
        if (c >= '0' && c <= '9') {
            const uint64_t d = static_cast<uint64_t>(c - '0');
            if (v > (UINT64_MAX - d) / 10) return {};
            v = v * 10 + d;
            digits = true;
        } else if (c == ',' && digits && out.size() < max && seen.insert(v).second) {
            out.push_back(v);
            v = 0;
            digits = false;
        } else {
            return {};
        }
    }
    return out;
}

struct SavePayload {
    bool ok = false;
    std::string folder;
    std::vector<uint64_t> ids;
};

// {"folder":"...","ids":"1,2,3"}; other keys are ignored. The folder must have a name without control characters; a name
// longer than the bookmarks allow is cut at a character boundary.
inline SavePayload parse_save_payload(const std::string& json) {
    SavePayload out;
    passkeys::Json j;
    if (json.size() > 8192 || !passkeys::json_parse(json, j, 4) || !j.is_object()) return out;
    const passkeys::Json* folder = j.find("folder");
    const passkeys::Json* ids = j.find("ids");
    if (!folder || !folder->is_string() || !ids || !ids->is_string()) return out;
    std::string name = folder->string;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) == 0x7f) return out;
    if (name.size() > BookmarkManager::kMaxFolderBytes) {
        size_t cut = BookmarkManager::kMaxFolderBytes;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;
        name.resize(cut);
    }
    if (!BookmarkManager::normalize_folder_name(name, out.folder) || out.folder.empty()) return out;
    out.ids = parse_ids(ids->string);
    out.ok = !out.ids.empty();
    return out;
}

// The browser's message after "Save as bookmarks".
inline std::string saved_message(size_t saved, size_t already) {
    if (saved == 0) {
        if (already == 0) return "There are no web pages to save.";
        return already == 1 ? std::string("It was already saved") : "All " + std::to_string(already) + " were already saved";
    }
    std::string out = "Saved " + std::to_string(saved) + (saved == 1 ? " bookmark" : " bookmarks");
    if (already) out += ", " + std::to_string(already) + (already == 1 ? " was" : " were") + " already saved";
    return out;
}

}  // namespace horeyeus::tabs_page

#define HOREYEUS_TABS_PAGE_ROWS
#include "tabs_by_site.hpp"  // the order "By site": needs TabRow

namespace horeyeus::tabs_page {

// ==================== PAGE ====================
namespace detail {

inline const char* css() {
    return "<style>"
           ".sel-bar{position:sticky;top:0;z-index:5;display:flex;flex-wrap:wrap;align-items:center;gap:8px;min-height:48px;padding:8px 0;background:var(--panel);border-bottom:1px solid var(--border)}"
           ".sel-all{display:flex;align-items:center;gap:8px;min-height:32px;padding-left:8px;margin-right:8px;cursor:pointer}"
           ".pick-row{gap:8px;padding:8px 0}.pick-c{display:grid;place-items:center;flex:none;width:32px;height:32px;cursor:pointer}"
           ".pick-go{flex:1;min-width:0;color:var(--fg);text-decoration:none}.pick-go:hover .row-title{color:var(--accent)}"
           ".pick-go span{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.pick-marks{display:flex;flex-wrap:wrap;gap:4px;flex:none;max-width:50%;justify-content:flex-end}"
           "#tb-search{flex-wrap:wrap}#tb-q{flex:1 1 200px;width:auto}"
           ".tb-gh{display:flex;align-items:center;gap:var(--s2);min-height:40px;margin-top:var(--s4)}"
           ".tb-gh:first-child{margin-top:var(--s2)}.tb-gh h3{font-size:var(--t-body);font-weight:600;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}"
           ".tb-gh>.muted{flex:none}.tb-gh>.btn{margin-left:auto;flex:none}.tb-gh .pick-c:has(input[hidden]){cursor:default}"
           "</style>";
}

// One row. `group` > 0 marks rows that show the same page; `n` is its place in the window, the order "Window order" keeps.
inline std::string row_html(const TabRow& row, int group, size_t n = 0) {
    namespace d = tools_pages_detail;
    const TabRow r = private_row(row);
    const bool priv = is_private(r.kind);
    const std::string title = priv ? std::string(private_title(r.kind)) : !r.title.empty() ? r.title : r.url;
    const bool desc = !priv && !r.url.empty() && !r.title.empty();
    std::ostringstream o;
    o << "<div class=\"row pick-row\" data-id=\"" << r.id << "\" data-kind=\"" << (priv ? "private" : can_copy(r) ? "web" : "page") << "\""
      << " data-site=\"" << d::esc(tabs_by_site::site_key(r)) << "\" data-n=\"" << n << "\"";
    if (!priv) o << " data-url=\"" << d::esc(r.url) << "\"";
    if (r.pinned) o << " data-pinned=\"1\"";
    if (r.current) o << " data-current=\"1\"";
    if (group > 0) o << " data-group=\"" << group << "\"";
    o << "><label class=\"pick-c\"><input type=\"checkbox\" autocomplete=\"off\" aria-label=\"Select " << d::esc(title) << "\"></label>"
      << "<a class=\"pick-go\" href=\"#\" aria-label=\"Go to tab: " << d::esc(title) << "\"><span class=\"row-title\">" << d::esc(title) << "</span>";
    if (desc) o << "<span class=\"row-desc\">" << d::esc(r.url) << "</span>";
    o << "</a><span class=\"pick-marks\">";
    if (r.current) o << "<span class=\"badge badge-acc\">Current</span>";
    if (r.pinned) o << "<span class=\"badge\">Pinned</span>";
    if (r.playing) o << "<span class=\"badge\">Playing sound</span>";
    if (r.muted) o << "<span class=\"badge\">Muted</span>";
    if (r.unloaded) o << "<span class=\"badge\">Unloaded</span>";
    o << "</span><button type=\"button\" class=\"btn btn-ghost btn-sm\" aria-label=\"Close tab: " << d::esc(title) << "\">Close</button></div>";
    return o.str();
}

inline const char* script() {
    return R"JS(
var TB_ASK=null,TB_T=0;
function el(i){return document.getElementById(i);}
function rows(){return Array.prototype.slice.call(document.querySelectorAll('#tb-list .pick-row'));}
function shown(){return rows().filter(function(r){return !r.hidden;});}
function box(r){return r.querySelector('input[type=checkbox]');}
function ticked(){return rows().filter(function(r){return box(r).checked;});}
function web(a){return a.filter(function(r){return r.dataset.kind==='web';});}
function plural(n,one,many){return n+' '+(n===1?one:many);}
function toast(t){var e=el('tb-toast');e.textContent=t;e.hidden=false;clearTimeout(TB_T);TB_T=setTimeout(function(){e.hidden=true;},4000);}
function dups(){var g={},out=[];rows().forEach(function(r){var k=r.dataset.group;if(k)(g[k]=g[k]||[]).push(r);});
Object.keys(g).forEach(function(k){var a=g[k];if(a.length<2)return;
var keep=a.some(function(r){return r.dataset.pinned;})?null:(a.filter(function(r){return r.dataset.current;})[0]||a[0]);
a.forEach(function(r){if(!r.dataset.pinned&&r!==keep)out.push(r);});});return out;}
function filterRows(){var raw=el('tb-q').value,q=raw.toLowerCase().trim(),all=rows(),m=0;
all.forEach(function(r){var ok=!q||(r.dataset.kind!=='private'&&(r.querySelector('.row-title').textContent+' '+r.dataset.url).toLowerCase().indexOf(q)>=0);r.hidden=!ok;if(ok)m++;});
el('tb-shown').hidden=!q;el('tb-shown').textContent=m+' of '+plural(all.length,'tab','tabs');
el('tb-none').hidden=!(q&&!m&&all.length);el('tb-none-t').textContent='No matches for \u201C'+raw.trim()+'\u201D';}
function sync(){filterRows();var all=rows(),sel=ticked(),n=sel.length,w=web(sel).length;
el('tb-n').textContent=all.length;
var pick=shown().filter(function(r){return !r.dataset.pinned;}),a=el('tb-all');
var full=pick.length>0&&pick.every(function(r){return box(r).checked;});a.checked=full;a.indeterminate=!full&&n>0;
el('tb-sel').hidden=!n;el('tb-sel').textContent=n?n+' selected'+(w<n?', '+w+' can be copied or saved':''):'';
el('tb-close').hidden=el('tb-copy').hidden=el('tb-save').hidden=!n;el('tb-copy').disabled=el('tb-save').disabled=!w;
var d=el('tb-dup');if(d){var k=dups().length;d.hidden=!k;d.textContent='Close duplicates ('+k+')';}
el('tb-empty').hidden=all.length>0;el('tb-search').hidden=el('tb-bar').hidden=!all.length;tbHeads();}
function endAsk(focus){if(!TB_ASK)return;var o=TB_ASK.opener;TB_ASK=null;el('tb-ask-close').hidden=el('tb-ask-save').hidden=true;el('tb-main').hidden=false;sync();
if(focus)(o&&!o.hidden&&!o.disabled?o:el('tb-all')).focus();}
function closeRows(list,one,many){list=list.filter(function(r){return r.isConnected;});if(!list.length)return;
var ids=list.map(function(r){return r.dataset.id;});for(var i=0;i<ids.length;i+=500)post('tabs-close:'+ids.slice(i,i+500).join(','));
list.forEach(function(r){r.remove();});toast('Closed '+plural(list.length,one,many));sync();}
function requestClose(list,one,many,opener,question,after){endAsk(false);if(!list.length)return;
if(list.length<=10){closeRows(list,one,many);if(after)after();else if(!el('tb-bar').hidden)el('tb-all').focus();return;}
TB_ASK={opener:opener,list:list,one:one,many:many,after:after};el('tb-main').hidden=true;el('tb-ask-close').hidden=false;
el('tb-ask-q').textContent=question||'Close '+list.length+' tabs?';el('tb-yes').textContent='Close '+list.length+' tabs';el('tb-no').focus();}
function askSave(){endAsk(false);var M=['Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'],d=new Date();
TB_ASK={opener:el('tb-save')};el('tb-main').hidden=true;el('tb-ask-save').hidden=false;
var f=el('tb-folder');f.value=tbSiteName()||'Tabs '+d.getDate()+' '+M[d.getMonth()]+' '+d.getFullYear();el('tb-ok').disabled=false;f.focus();f.select();}
function saveNow(){var name=el('tb-folder').value.trim();if(!name)return;var ids=web(ticked()).map(function(r){return r.dataset.id;});
if(ids.length>500){toast('Save at most 500 tabs at a time.');return;}
if(ids.length){post('tabs-bookmark:'+JSON.stringify({folder:name,ids:ids.join(',')}));rows().forEach(function(r){box(r).checked=false;});}
endAsk(false);el('tb-all').focus();}
function copyText(t){var ok=false,a=document.createElement('textarea');a.value=t;a.style.position='fixed';a.style.opacity='0';
document.body.appendChild(a);a.select();try{ok=document.execCommand('copy');}catch(_){}a.remove();
if(ok)return Promise.resolve();
return navigator.clipboard&&navigator.clipboard.writeText?navigator.clipboard.writeText(t):Promise.reject();}
function copyNow(){var list=web(ticked());if(!list.length)return;
copyText(list.map(function(r){return r.dataset.url;}).join('\n')).then(function(){toast('Copied '+plural(list.length,'address','addresses'));},
function(){toast('Could not copy. Try again.');});el('tb-copy').focus();}
function closeOne(r){var v=shown(),i=v.indexOf(r),next=v[i+1]||v[i-1],after=tbEmptied(r);closeRows([r],'tab','tabs');
if(after)after();else if(next)next.querySelector('button').focus();else if(!el('tb-search').hidden)el('tb-q').focus();}
function tbInit(){var q=el('tb-q');try{q.value=sessionStorage.getItem('hy_tabs_q')||'';}catch(_){}
q.addEventListener('input',function(){try{sessionStorage.setItem('hy_tabs_q',q.value);}catch(_){}sync();});
el('tb-clear').addEventListener('click',function(e){e.preventDefault();q.value='';q.dispatchEvent(new Event('input'));q.focus();});
el('tb-list').addEventListener('click',function(e){var r=e.target.closest('.pick-row');if(!r)return;
if(e.target.closest('.pick-go')){e.preventDefault();post('tabs-select:'+r.dataset.id);}else if(e.target.closest('button'))closeOne(r);});
el('tb-list').addEventListener('change',function(){if(TB_ASK&&TB_ASK.list)endAsk(false);sync();});
el('tb-all').addEventListener('change',function(){var on=el('tb-all').checked;
shown().forEach(function(r){if(!on||!r.dataset.pinned)box(r).checked=on;});sync();});
el('tb-close').addEventListener('click',function(){requestClose(ticked(),'tab','tabs',el('tb-close'));});
el('tb-copy').addEventListener('click',copyNow);el('tb-save').addEventListener('click',askSave);
var d=el('tb-dup');if(d)d.addEventListener('click',function(){requestClose(dups(),'duplicate','duplicates',d);});
el('tb-yes').addEventListener('click',function(){var a=TB_ASK;if(!a)return;endAsk(false);closeRows(a.list,a.one,a.many);if(a.after)a.after();else if(!el('tb-bar').hidden)el('tb-all').focus();});
el('tb-no').addEventListener('click',function(){endAsk(true);});el('tb-no2').addEventListener('click',function(){endAsk(true);});
el('tb-ok').addEventListener('click',saveNow);
el('tb-folder').addEventListener('input',function(){el('tb-ok').disabled=!el('tb-folder').value.trim();});
el('tb-folder').addEventListener('keydown',function(e){if(e.key==='Enter'){e.preventDefault();saveNow();}});
document.addEventListener('keydown',function(e){if(e.key==='Escape'&&TB_ASK&&e.target!==q){e.preventDefault();endAsk(true);}});
document.addEventListener('visibilitychange',function(){if(!document.hidden)location.reload();});
tbBySite();sync();}
)JS";
}

}  // namespace detail

// `rows`: the tabs of the window in strip order, without the tab that shows the page.
inline std::string tabs_page_html(const std::vector<TabRow>& rows, const UserConfig* cfg = nullptr) {
    namespace d = tools_pages_detail;
    std::map<std::string, int> count, group;
    for (const TabRow& r : rows) {
        const std::string key = page_key(r);
        if (!key.empty()) ++count[key];
    }
    for (const auto& c : count) if (c.second > 1) group.emplace(c.first, static_cast<int>(group.size()) + 1);

    const size_t dup = duplicate_ids(rows).size();
    std::string actions;
    if (dup) actions = "<button type=\"button\" class=\"btn\" id=\"tb-dup\">Close duplicates (" + std::to_string(dup) + ")</button>";
    actions += "<a class=\"btn\" href=\"perow://recently-closed/\">Recently closed</a>";

    const std::string hide_empty = rows.empty() ? " hidden" : "";
    std::ostringstream body;
    body << detail::css() << "<section class=\"card\"><h2>Open tabs (<span id=\"tb-n\">" << rows.size() << "</span>)</h2>"
         << "<div class=\"searchrow\" id=\"tb-search\"" << hide_empty << "><input id=\"tb-q\" type=\"search\" autocomplete=\"off\" "
            "placeholder=\"Search open tabs\" aria-label=\"Search open tabs\">"
            "<span class=\"badge\" id=\"tb-shown\" role=\"status\" aria-live=\"polite\" style=\"flex:none;white-space:nowrap\" hidden></span>"
            "<div class=\"segmented\" id=\"tb-by\" role=\"group\" aria-label=\"Order of the list\" style=\"flex:none\">"
            "<button type=\"button\" data-by=\"window\" aria-pressed=\"true\">Window order</button>"
            "<button type=\"button\" data-by=\"site\" aria-pressed=\"false\">By site</button></div></div>"
         << "<div class=\"sel-bar\" id=\"tb-bar\" role=\"group\" aria-label=\"Selected tabs\"" << hide_empty << ">"
            "<div id=\"tb-main\" style=\"display:contents\">"
            "<label class=\"sel-all\"><input type=\"checkbox\" id=\"tb-all\" autocomplete=\"off\"> Select all</label>"
            "<span class=\"muted\" id=\"tb-sel\" role=\"status\" aria-live=\"polite\" hidden></span>"
            "<button type=\"button\" class=\"btn btn-sm btn-del\" id=\"tb-close\" hidden>Close</button>"
            "<button type=\"button\" class=\"btn btn-sm\" id=\"tb-copy\" hidden>Copy addresses</button>"
            "<button type=\"button\" class=\"btn btn-sm\" id=\"tb-save\" hidden>Save as bookmarks</button></div>"
            "<div id=\"tb-ask-close\" style=\"display:contents\" hidden><span id=\"tb-ask-q\" role=\"status\"></span>"
            "<button type=\"button\" class=\"btn btn-sm btn-del\" id=\"tb-yes\"></button>"
            "<button type=\"button\" class=\"btn btn-sm\" id=\"tb-no\">Cancel</button></div>"
            "<div id=\"tb-ask-save\" style=\"display:contents\" hidden><label for=\"tb-folder\">Folder</label>"
            "<input id=\"tb-folder\" type=\"text\" maxlength=\"80\" autocomplete=\"off\" style=\"width:240px\">"
            "<button type=\"button\" class=\"btn btn-sm btn-primary\" id=\"tb-ok\">Save</button>"
            "<button type=\"button\" class=\"btn btn-ghost btn-sm\" id=\"tb-no2\">Cancel</button></div></div>"
         << "<div id=\"tb-list\">";
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto g = group.find(page_key(rows[i]));
        body << detail::row_html(rows[i], g == group.end() ? 0 : g->second, i);
    }
    body << "</div><div id=\"tb-heads\" hidden>";
    for (const tabs_by_site::Group& g : tabs_by_site::group(rows)) body << tabs_by_site::group_head_html(g);
    body << "</div><div class=\"empty\" id=\"tb-empty\"" << (rows.empty() ? "" : " hidden")
         << "><p class=\"empty-title\">No other tabs are open</p>"
            "<p class=\"muted\">Open a few tabs, then come back here to sort them out.</p></div>"
            "<div class=\"empty\" id=\"tb-none\" hidden><p class=\"empty-title\" id=\"tb-none-t\"></p>"
            "<a href=\"#\" id=\"tb-clear\">Clear search</a></div></section>"
         << "<div class=\"toast\" id=\"tb-toast\" role=\"status\" aria-live=\"polite\" hidden></div>"
         << "<script>tbInit();</script>" << slash_focus_script("tb-q");
    return d::page("All open tabs", "The tabs of this window", actions, body.str(),
                   std::string(tabs_by_site::script()) + detail::script(), "All open tabs", cfg);
}

}  // namespace horeyeus::tabs_page
