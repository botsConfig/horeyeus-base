#pragma once
// Delete browsing data page (perow://clear-data/): the things and time ranges as data, the sentence shown after a
// deletion, and the page's script. Pure and unit-tested; clear_data_html (tools_pages.hpp) draws the page from this.

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::clear_data_form {

// id is the value the page posts; result is the name used in the "Deleted from ..." sentence.
struct Thing { const char* id; const char* name; const char* sentence; const char* result; };
// button is the text of the delete button; span completes "Deleted from ...".
struct Range { const char* id; const char* name; const char* button; const char* span; };

inline const std::vector<Thing>& things() {
    static const std::vector<Thing> v = {
        {"history", "Browsing history", "Pages you visited. Suggestions in the address bar go too.", "browsing history"},
        {"cookies", "Cookies and site data", "Signs you out of most websites.", "cookies and site data"},
        {"cache", "Cached images and files", "Frees space. Some pages load slower the next time.", "cached files"},
        {"downloads", "Download list", "Only the list. Your files stay. Always the whole list, whatever the time range.", "download list"},
        {"closed_tabs", "Recently closed tabs", "You can no longer reopen them.", "recently closed tabs"}};
    return v;
}

inline const std::vector<Range>& ranges() {
    static const std::vector<Range> v = {
        {"hour", "Last hour", "Delete data from the last hour", "the last hour"},
        {"day", "Last 24 hours", "Delete data from the last 24 hours", "the last 24 hours"},
        {"week", "Last 7 days", "Delete data from the last 7 days", "the last 7 days"},
        {"all", "All time", "Delete data from all time", "all time"}};
    return v;
}

// What is chosen when the page opens.
inline const std::vector<std::string>& default_items() {
    static const std::vector<std::string> v = {"history", "cookies", "cache"};
    return v;
}
inline const char* default_range() { return "hour"; }

inline const char* nothing_text() { return "Choose what to delete"; }
inline const char* waiting_text() { return "Deleting\xE2\x80\xA6"; }
inline const char* signed_out_text() { return "You will be signed out of all websites."; }

// The message after a deletion. The names always come in the order of things(). The download list ignores the time
// range, so with any range but "all" it gets its own sentence. "" for an unknown range or when nothing is known.
inline std::string result_text(const std::vector<std::string>& items, const std::string& range) {
    const Range* when = nullptr;
    for (const Range& r : ranges()) if (range == r.id) when = &r;
    if (!when) return "";
    std::string list;
    bool whole_list = false;
    for (const Thing& t : things()) {
        if (std::find(items.begin(), items.end(), t.id) == items.end()) continue;
        if (std::string(t.id) == "downloads" && range != "all") { whole_list = true; continue; }
        list += (list.empty() ? "" : ", ") + std::string(t.result);
    }
    std::string out = list.empty() ? std::string() : "Deleted from " + std::string(when->span) + ": " + list + ".";
    if (whole_list) out += std::string(out.empty() ? "" : " ") + "The whole download list was cleared.";
    return out;
}

// The page's JavaScript. The tables above are written into it as data: CD_ITEMS (ids in order), CD_BTN (button text
// per range) and CD_DONE (result_text for every range and every set of things; bit i of the index is CD_ITEMS[i]).
//
// The choice and the time of the click are kept in sessionStorage across the reload that follows a message. Deleting
// cookies and site data also wipes this page's sessionStorage before the page is back, so the same two facts travel
// in the address as well (#cd-range-set-time-check). The check uses the bridge prefix, which only this page knows: an
// address written by someone else cannot make the page claim that something was deleted.
inline std::string script() {
    auto quoted = [](const std::string& s) {
        std::string out = "'";
        for (char c : s) {
            if (c == '\\' || c == '\'') out.push_back('\\');
            if (c == '<') out += "\\x3c"; else out.push_back(c);
        }
        return out + "'";
    };
    std::string js = "var CD_ITEMS=[";
    for (const Thing& t : things()) js += quoted(t.id) + ",";
    js.back() = ']';
    js += ",CD_BTN={";
    for (const Range& r : ranges()) js += quoted(r.id) + ":" + quoted(r.button) + ",";
    js.back() = '}';
    js += ",CD_DONE={";
    for (const Range& r : ranges()) {
        js += quoted(r.id) + ":[";
        for (std::size_t mask = 0; mask < (std::size_t{1} << things().size()); ++mask) {
            std::vector<std::string> set;
            for (std::size_t i = 0; i < things().size(); ++i)
                if (mask & (std::size_t{1} << i)) set.push_back(things()[i].id);
            js += quoted(result_text(set, r.id)) + ",";
        }
        js.back() = ']';
        js += ",";
    }
    js.back() = '}';
    js += ",CD_NONE=" + quoted(nothing_text()) + ",CD_WAIT=" + quoted(waiting_text()) + ",CD_WARN=" + quoted(signed_out_text()) +
          ",CD_KEY='hy_cd',CD_BUSY=false;";
    js +=
        "function boxes(){return Array.prototype.slice.call(document.querySelectorAll('input[name=item]'));}"
        "function picked(){return boxes().filter(function(e){return e.checked;}).map(function(e){return e.value;});}"
        "function rangeNow(){var r=document.querySelector('input[name=range]:checked');return r?r.value:'hour';}"
        "function maskOf(items){return CD_ITEMS.reduce(function(m,id,i){return items.indexOf(id)>=0?m|(1<<i):m;},0);}"
        "function syncClear(){if(CD_BUSY)return;var items=picked(),range=rangeNow(),b=document.getElementById('clear-btn');"
        "b.disabled=items.length===0;b.textContent=items.length?CD_BTN[range]:CD_NONE;"
        "document.getElementById('clear-warn').textContent=range==='all'&&items.indexOf('cookies')>=0?CD_WARN:'';}"
        "function updateClear(){document.getElementById('clear-done').hidden=true;syncClear();}"
        "function cdSum(s){var h=2166136261,i;for(i=0;i<s.length;i++){h^=s.charCodeAt(i);h=Math.imul(h,16777619);}return (h>>>0).toString(36);}"
        "function cdAddress(hash){try{history.replaceState(null,'',location.pathname+location.search+hash);}catch(_){}}"
        "function cdFromAddress(){var m=/^#cd-([a-z]+)-(\\d+)-(\\d+)-([0-9a-z]+)$/.exec(location.hash);"
        "if(!m||cdSum(BRIDGE_PREFIX+m[1]+'-'+m[2]+'-'+m[3])!==m[4])return null;"
        "return {items:CD_ITEMS.filter(function(id,i){return (+m[2])&(1<<i);}),range:m[1],t:+m[3]};}"
        "function cdStored(){try{var s=JSON.parse(sessionStorage.getItem(CD_KEY)||'null');return s&&Array.isArray(s.items)?s:null;}catch(_){return null;}}"
        "function cdStore(s){try{sessionStorage.setItem(CD_KEY,JSON.stringify(s));}catch(_){}}"
        "function cdFresh(s){if(!s||typeof s.t!=='number')return false;var age=Date.now()-s.t;return age>=0&&age<=60000;}"
        "function doClear(){if(CD_BUSY)return;var items=picked();if(!items.length)return;var range=rangeNow(),t=Date.now();"
        "CD_BUSY=true;var b=document.getElementById('clear-btn');b.disabled=true;b.textContent=CD_WAIT;"
        "document.getElementById('clear-done').hidden=true;"
        "cdStore({items:items,range:range,t:t});"
        "var head=range+'-'+maskOf(items)+'-'+t;cdAddress('#cd-'+head+'-'+cdSum(BRIDGE_PREFIX+head));"
        "post('clear-data:'+JSON.stringify({items:items,range:range}));}"
        // On opening: a fresh click wins, then the address, then the last choice made in this tab, then the defaults.
        "function openClear(){var kept=cdStored(),sent=cdFromAddress(),done=cdFresh(kept)?kept:(cdFresh(sent)?sent:null);"
        "var q=new URLSearchParams(location.search),items=null,range=null;"
        "if(done||(!q.has('items')&&!q.has('range'))){var from=done||kept;if(from){items=from.items;range=from.range;}}"
        "else{if(q.has('items'))items=q.get('items').split(',');range=q.get('range');}"
        "if(items)boxes().forEach(function(e){e.checked=items.indexOf(e.value)>=0;});"
        "document.querySelectorAll('input[name=range]').forEach(function(e){if(e.value===range)e.checked=true;});"
        "syncClear();"
        "if(location.hash.indexOf('#cd-')===0)cdAddress('');"
        "if(!done)return;var text=CD_DONE[rangeNow()][maskOf(picked())];cdStore({items:picked(),range:rangeNow()});"
        "if(!text)return;document.getElementById('clear-done-t').textContent=text;"
        "var card=document.getElementById('clear-done');card.hidden=false;card.focus();}"
        "document.addEventListener('DOMContentLoaded',openClear);"
        "window.addEventListener('pageshow',syncClear);";
    return js;
}

}  // namespace horeyeus::clear_data_form
