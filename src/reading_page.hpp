#pragma once
// The reading list page (perow://reading/): two views ("To read", "Read"), one button per page, "Undo" after moving
// or removing. Rows, texts, style and page script; build_reading_page_html puts them together.
// Included by builtin_extra_pages.hpp after extra_html_escape and shortcut_kbd, which are used here.

#include "keybinds.hpp"
#include "reading_list.hpp"
#include "site_modes.hpp"

#include <algorithm>
#include <cctype>
#include <climits>
#include <string>
#include <vector>

namespace horeyeus::reading_page {

// ==================== ADDRESSES AND TITLES ====================
// The address as it is shown: without user name and password. Links keep the full address.
inline std::string strip_userinfo(const std::string& url) {
    const std::string head = keybinds::lower(url.substr(0, 8));
    const size_t s = head.rfind("http://", 0) == 0 ? 7 : head.rfind("https://", 0) == 0 ? 8 : 0;
    if (!s) return url;
    const size_t e = url.find_first_of("/?#", s);
    const size_t at = url.substr(0, e).rfind('@');
    if (at == std::string::npos || at < s) return url;
    return url.substr(0, s) + url.substr(at + 1);
}

// A page saved without a title has its address as the title: that is shown like any address.
inline std::string shown_title(const ReadingItem& item) {
    if (item.title.empty() || item.title == item.url || item.title == ReadingList::clean_title(item.url)) return strip_userinfo(item.url);
    return strip_userinfo(item.title);
}

// ==================== VIEWS AND TEXTS ====================
// The pages of one view, in the order of the list (newest first). The pointers are for building the page only.
inline std::vector<const ReadingItem*> rows(const ReadingList& list, bool read) {
    std::vector<const ReadingItem*> out;
    for (const auto& i : list.items())
        if (i.read == read) out.push_back(&i);
    return out;
}

// Pages of unknown length add nothing. The words are added first and rounded once.
inline long long word_sum(const std::vector<const ReadingItem*>& pages) {
    long long sum = 0;
    for (const ReadingItem* i : pages) sum += std::max(i->words, 0);
    return sum;
}

// The line under the title: "3 pages to read, about 25 minutes".
inline std::string summary_text(size_t count, long long words) {
    if (count == 0) return "Nothing left to read";
    std::string out = std::to_string(count) + (count == 1 ? " page to read" : " pages to read");
    const int m = reading_minutes(static_cast<int>(std::clamp<long long>(words, 0, INT_MAX - 229)));
    if (m > 0) out += ", about " + std::to_string(m) + (m == 1 ? " minute" : " minutes");
    return out;
}

inline std::string show_read_text(size_t read) {
    return read == 1 ? std::string("Show the page you have read") : "Show the " + std::to_string(read) + " pages you have read";
}

// The first shortcut of "Save page to reading list", "" when the user has removed them all.
inline std::string read_later_combo(const keybinds::Keymap& keys) {
    const auto list = keys.combos("read_later");
    return list.empty() ? std::string() : list.front();
}

// The sentence of the empty list (markup).
inline std::string empty_text(const std::string& combo) {
    if (combo.empty()) return "Open the menu on a page and choose Save to reading list, under Page.";
    return "Press " + shortcut_kbd(keybinds::display(combo)) + " on a page to save it here.";
}

// ==================== ONE ROW ====================
// `sum_without` is the head line once this row is gone (unread rows only): the page shows it while a removal waits.
inline std::string row_html(const ReadingItem& item, long long now, const std::string& sum_without = std::string()) {
    const std::string shown = shown_title(item);
    const std::string host = site_modes::host_of_url(item.url);
    const std::string name = extra_html_escape(shown), url = extra_html_escape(item.url);
    std::string letter = "?";
    for (char c : host.empty() ? shown : host)
        if (std::isalnum(static_cast<unsigned char>(c))) { letter.assign(1, static_cast<char>(std::toupper(static_cast<unsigned char>(c)))); break; }
    const bool offline = !item.offline_path.empty();

    std::string o = "<article class=\"card item\" data-reading data-read=\"" + std::string(item.read ? "1" : "0") + "\" data-url=\"" + url +
                    "\" data-added=\"" + std::to_string(item.added) + "\"";
    if (!sum_without.empty()) o += " data-sum=\"" + extra_html_escape(sum_without) + "\"";
    if (item.read) o += " hidden";  // the page opens on "To read"
    o += "><span class=\"tile-icon\" aria-hidden=\"true\">" + extra_html_escape(letter) + "</span><div class=\"copy\">"
         "<a class=\"link\" href=\"" + url + "\">" + name + "</a><div class=\"meta\"><span>" +
         extra_html_escape(host.empty() ? strip_userinfo(item.url) : host) + "</span>";
    if (item.words > 0) o += "<span>&middot;</span><span>" + extra_html_escape(reading_minutes_text(item.words)) + "</span>";
    o += "<span>&middot;</span><span>added " + extra_html_escape(reading_age_text(now, item.added)) + "</span>";
    if (offline) o += "<span class=\"badge\">Offline copy</span>";
    const std::string move = item.read ? "Read again" : "Done";
    o += "</div></div><div class=\"row-btns\"><button type=\"button\" class=\"btn btn-sm\" data-act=\"toggle\" aria-label=\"" + move + ": " + name +
         "\">" + move + "</button><details class=\"rd-more\"><summary class=\"btn btn-sm\" aria-label=\"More for " + name +
         "\">More</summary><div class=\"rd-acts\">";
    if (offline)
        o += "<button type=\"button\" class=\"btn btn-sm\" data-act=\"offline\" aria-label=\"Open offline copy: " + name +
             "\">Open offline copy</button>";
    o += "<button type=\"button\" class=\"btn btn-sm btn-del\" data-act=\"remove\" aria-label=\"Remove: " + name +
         "\">Remove</button></div></details></div></article>";
    return o;
}

// ==================== STYLE ====================
inline const char* style_css() {
    return R"CSS(
.tools{display:flex;flex-wrap:wrap;gap:12px;align-items:center;margin-bottom:16px}
.tools input[type=search]{flex:1;min-width:200px}
.item{display:flex;align-items:flex-start;gap:16px;margin-bottom:8px;padding:12px 16px}.item[hidden]{display:none}
.item .tile-icon{width:40px;height:40px;font-size:15px;flex:none;border-radius:var(--r-ctl)}
.copy{min-width:0;flex:1}.link{display:block;font-weight:500;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:var(--fg);text-decoration:none}.link:hover{color:var(--accent)}
.meta{display:flex;flex-wrap:wrap;gap:8px;align-items:center;font-size:12px;color:var(--muted);margin-top:2px}
.row-btns{display:flex;align-items:flex-start;gap:8px;flex:none}
.rd-more{width:152px}.rd-more>summary{list-style:none;width:100%}.rd-more>summary::-webkit-details-marker{display:none}
.rd-more>summary::after{content:"";width:6px;height:6px;margin-top:-3px;border-right:1.5px solid currentColor;border-bottom:1.5px solid currentColor;transform:rotate(45deg)}
.rd-more[open]>summary::after{margin-top:3px;transform:rotate(225deg)}
.rd-acts{display:grid;gap:var(--s1);margin-top:var(--s1)}.rd-acts .btn{width:100%}
#reading-status:empty{margin:0}
@media (max-width:560px){.item{flex-wrap:wrap}.row-btns{width:100%;justify-content:flex-end}}
)CSS";
}

// ==================== PAGE SCRIPT ====================
// Where a removal that still waits is sent while the page is being left. Leaving by the address bar or Back has
// already changed the view's address, so the message bridge refuses it there; the perow://act/ route
// (page_actions.hpp) names its page itself and gets through. Linux only: "" means "use the bridge".
inline std::string leave_url(const std::string& bridge_token) {
#if defined(__linux__)
    std::string tok;
    for (char c : bridge_token) if (std::isalnum(static_cast<unsigned char>(c))) tok.push_back(c);
    if (!tok.empty()) return "perow://act/?t=" + tok + "&back=perow%3A%2F%2Freading%2F";
#else
    (void)bridge_token;
#endif
    return std::string();
}

// In <head>: the bridge, and what the last load of this tab left behind. Expects BRIDGE_PREFIX and RD_LEAVE.
inline const char* head_script() {
    return R"JS(
function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
var RD=null;
try{RD=JSON.parse(sessionStorage.getItem('hy_reading')||'null');}catch(_){}
if(!RD||typeof RD!=='object')RD={};
function rdRecent(){return !!RD.t&&Date.now()-RD.t<10000;}
if(rdRecent())document.documentElement.classList.add('hy-noenter');
if(typeof RD.y==='number'){try{history.scrollRestoration='manual';}catch(_){}}
)JS";
}

// At the end of <body>. Two literals: one must stay under the compiler limit of the Windows build.
inline std::string body_script() {
    std::string js = R"JS(
var rdView='unread',rdTimer=0,rdMsgTimer=0,rdBusy=false,rdStale=false,rdHead='';
function rdEl(id){return document.getElementById(id);}
function rdRows(){return Array.prototype.slice.call(document.querySelectorAll('#reading-items [data-reading]'));}
function rdRow(u){return rdRows().filter(function(r){return r.dataset.url===u;})[0]||null;}
function rdShown(){return rdRows().filter(function(r){return !r.hidden;});}
function rowUrl(el){return el.closest('[data-reading]').dataset.url;}
function rdAddr(u){return u.replace(/^(https?:\/\/)[^\/?#]*@/i,'$1');}
function rdShow(id,on){var e=rdEl(id);if(e)e.hidden=!on;}
function rdSave(){if(rdStale)return;var q=rdEl('reading-search');RD.view=rdView;RD.q=q?q.value:'';RD.y=window.scrollY;
try{sessionStorage.setItem('hy_reading',JSON.stringify(RD));}catch(_){}}
function rdApply(){
var rows=rdRows();if(!rows.length)return;
var q=rdEl('reading-search'),s=q?q.value.trim().toLocaleLowerCase():'',v=rdView==='read'?1:0,total=[0,0],hit=[0,0],head=rdHead;
rows.forEach(function(r){
var k=r.dataset.read==='1'?1:0,gone=r.dataset.gone==='1'||(!!RD.rm&&RD.rm.u===r.dataset.url);
var m=!s||(r.querySelector('.link').textContent+' '+rdAddr(r.dataset.url)).toLocaleLowerCase().indexOf(s)>=0;
if(gone){if(r.dataset.sum)head=r.dataset.sum;}else{total[k]++;if(m)hit[k]++;}
r.hidden=gone||k!==v||!m;});
rdEl('reading-sum').textContent=head;
document.querySelectorAll('.tools [data-view]').forEach(function(b){var read=b.dataset.view==='read';
b.textContent=(read?'Read (':'To read (')+total[read?1:0]+')';b.setAttribute('aria-pressed',b.dataset.view===rdView?'true':'false');});
rdEl('reading-status').textContent=s&&total[v]?hit[v]+' of '+total[v]+(total[v]===1?' page':' pages'):'';
var none=hit[v]===0&&total[0]+total[1]>0,o=1-v;
rdShow('rd-other',none&&!!s&&hit[o]>0);
if(hit[o])rdEl('rd-other-t').textContent='Nothing here, '+hit[o]+' in '+(o?'Read':'To read');
rdShow('reading-nomatch',none&&!!s&&!hit[o]);
rdShow('rd-allread',none&&!s&&v===0);
rdShow('rd-noread',none&&!s&&v===1);
rdEl('rd-show-read').textContent=total[1]===1?'Show the page you have read':'Show the '+total[1]+' pages you have read';}
function rdSetView(v){rdView=v;rdApply();rdSave();}
function rdViewButton(){return document.querySelector('.tools [data-view="'+rdView+'"]');}
function rdWhere(){
var a=document.activeElement;if(!a||a===document.body||!a.closest)return null;
if(a.id==='reading-search')return {k:'search'};
if(a.dataset.view)return {k:'view'};
if(a.closest('#reading-toast'))return {k:'undo'};
var r=a.closest('[data-reading]');if(!r)return null;
var k=a.classList.contains('link')?'title':a.tagName==='SUMMARY'?'more':a.dataset.act;
return k?{k:k,u:r.dataset.url}:null;}
function rdTarget(f){
if(f.k==='search')return rdEl('reading-search');
if(f.k==='view')return rdViewButton();
if(f.k==='undo'){var t=rdEl('reading-toast');return t&&!t.hidden?t.querySelector('button'):null;}
if(f.k==='idx'){var s=rdShown();return s.length?s[Math.min(Math.max(f.i,0),s.length-1)].querySelector('[data-act="toggle"]'):rdViewButton();}
var r=rdRow(f.u);if(!r||r.hidden)return null;
if(f.k==='title')return r.querySelector('.link');
if(f.k==='more')return r.querySelector('summary');
if(f.k!=='toggle')r.querySelector('details').open=true;
return r.querySelector('[data-act="'+f.k+'"]');}
function rdFocus(f,still){var e=f?rdTarget(f):null;if(e)e.focus(still?{preventScroll:true}:undefined);}
function rdToast(text){var t=rdEl('reading-toast');if(!t)return;t.hidden=false;rdEl('reading-toast-t').textContent=text;}
function rdToastOff(){var t=rdEl('reading-toast');if(t)t.hidden=true;}
)JS";
    js += R"JS(
/* The browser loads the page again after a change. It does not when the page is already gone in this window: */
function rdAfter(){rdBusy=true;setTimeout(function(){location.reload();},1500);}
/* The waiting removal, if any, is taken off the clock; the caller sends it. */
function rdTake(){if(!RD.rm)return null;var u=RD.rm.u,r=rdRow(u);clearTimeout(rdTimer);delete RD.rm;if(r)r.dataset.gone='1';return u;}
function rdFlush(){var u=rdTake();if(u===null)return;rdToastOff();rdSave();post('reading_remove:'+u);rdAfter();}
function rdArm(){clearTimeout(rdTimer);rdTimer=setTimeout(rdExpire,Math.max(0,RD.rm.at-Date.now()));}
function rdExpire(){
if(!RD.rm)return;
var all=rdRows(),at=all.indexOf(rdRow(RD.rm.u)),a=document.activeElement,w=rdWhere();
if(!a||a===document.body||(w&&w.k==='undo')){
var shown=function(x){return !x.hidden;},after=all.slice(at+1).filter(shown),before=all.slice(0,Math.max(at,0)).filter(shown);
var n=after[0]||before[before.length-1];w=n?{k:'title',u:n.dataset.url}:{k:'view'};}
RD.focus=w;RD.t=Date.now();rdFlush();rdFocus(w,true);}
function rdRemove(r){
var old=rdTake();clearTimeout(rdMsgTimer);delete RD.msg;delete RD.undo;
RD.rm={u:r.dataset.url,a:r.dataset.added,at:Date.now()+6000};RD.t=Date.now();RD.focus={k:'undo'};
rdApply();rdToast('Removed');rdFocus(RD.focus);rdArm();rdSave();
if(old!==null){post('reading_remove:'+old);rdAfter();}}
function rdMessage(){
clearTimeout(rdMsgTimer);
var left=6000-(Date.now()-RD.t),r=RD.undo?rdRow(RD.undo.u):null;
if(!RD.msg||left<=0||!r||r.dataset.read!==RD.undo.read)return;
rdToast(RD.msg);
rdMsgTimer=setTimeout(function(){var w=rdWhere(),i=RD.focus&&RD.focus.k==='idx'?RD.focus.i:0;
delete RD.msg;delete RD.undo;rdToastOff();if(w&&w.k==='undo')rdFocus({k:'idx',i:i},true);rdSave();},left);}
function rdToggle(r){
var u=r.dataset.url,was=r.dataset.read==='1',i=rdShown().indexOf(r),opened=!was&&r.dataset.opened==='1',old=rdTake();
r.dataset.read=was?'0':'1';delete r.dataset.opened;
RD.msg=was?'Moved to To read':'Marked as read';RD.undo={u:u,read:r.dataset.read};RD.t=Date.now();RD.focus={k:'idx',i:i};
rdApply();rdMessage();rdFocus(RD.focus);rdSave();
if(old!==null)post('reading_remove:'+old);
/* A page opened in another tab is marked already: a second toggle would undo that. */
if(!opened)post('reading_toggle:'+u);else if(old===null){location.reload();return;}
rdAfter();}
function rdUndo(){
if(RD.rm){var gone=RD.rm.u;clearTimeout(rdTimer);delete RD.rm;RD.t=Date.now();RD.focus={k:'more',u:gone};
rdToastOff();rdApply();rdFocus(RD.focus);rdSave();return;}
if(!RD.undo)return;
var u=RD.undo.u,r=rdRow(u);clearTimeout(rdMsgTimer);
if(r)r.dataset.read=RD.undo.read==='1'?'0':'1';
delete RD.msg;delete RD.undo;RD.t=Date.now();RD.focus={k:'toggle',u:u};
rdToastOff();rdApply();rdFocus(RD.focus);rdSave();post('reading_toggle:'+u);rdAfter();}
/* Leaving through this page while a removal waits: remove first, go on after the page has loaded again. */
function rdLater(next){RD.next=next;RD.t=Date.now();rdFlush();}
/* A navigation started while the page still loads would take this page's place in the history: Back must return here. */
function rdGo(url){var go=function(){setTimeout(function(){location.assign(url);},0);};
if(document.readyState==='complete')go();else window.addEventListener('load',go);}
function readingOpened(a,e){
var r=a.closest('[data-reading]'),u=r.dataset.url,stays=e.type==='auxclick'||e.ctrlKey||e.metaKey||e.shiftKey;
if(!stays&&RD.rm){e.preventDefault();rdLater({open:u});return;}
post('reading_open:'+u);r.dataset.opened='1';if(!stays)delete RD.focus;rdSave();}
function readingOpenOffline(btn){var u=rowUrl(btn);RD.t=Date.now();RD.focus={k:'offline',u:u};
if(RD.rm){rdLater({offline:u});return;}rdSave();post('reading-open-offline:'+JSON.stringify({url:u}));}
function rdLeaving(u){
if(RD_LEAVE)new Image().src=RD_LEAVE+'&m='+encodeURIComponent('reading_remove:'+u)+'&n='+Date.now().toString(36)+Math.random().toString(36).slice(2);
else post('reading_remove:'+u);}
window.addEventListener('pagehide',function(){if(RD.rm&&!rdBusy){clearTimeout(rdTimer);RD.rm.at=0;rdLeaving(RD.rm.u);}rdSave();});
window.addEventListener('pageshow',function(e){if(e.persisted){rdStale=true;rdBusy=true;location.reload();}});
document.addEventListener('click',function(e){
var t=e.target;if(!t.closest)return;
var a=t.closest('a[href]');
if(a){
if(a.classList.contains('link')){readingOpened(a,e);return;}
if(a.dataset.act==='other'){e.preventDefault();rdSetView(rdView==='read'?'unread':'read');rdFocus({k:'view'});}
else if(a.dataset.act==='clear'){e.preventDefault();var q=rdEl('reading-search');q.value='';rdApply();rdSave();q.focus();}
else if(RD.rm&&!e.ctrlKey&&!e.metaKey&&!e.shiftKey){e.preventDefault();rdLater({go:a.href});}
return;}
var b=t.closest('button');if(!b)return;
if(b.dataset.view){rdSetView(b.dataset.view);return;}
if(b.id==='rd-show-read'){rdSetView('read');rdFocus({k:'view'});return;}
if(b.closest('#reading-toast')){rdUndo();return;}
var r=b.closest('[data-reading]');if(!r)return;
if(b.dataset.act==='toggle')rdToggle(r);else if(b.dataset.act==='remove')rdRemove(r);else if(b.dataset.act==='offline')readingOpenOffline(b);});
document.addEventListener('auxclick',function(e){var a=e.button===1&&e.target.closest&&e.target.closest('#reading-items a.link');if(a)readingOpened(a,e);});
document.addEventListener('keydown',function(e){if(e.key!=='Escape')return;var m=e.target.closest&&e.target.closest('details.rd-more[open]');if(!m)return;
e.preventDefault();m.open=false;m.querySelector('summary').focus();});
(function(){
if(RD.view==='read')rdView='read';
var q=rdEl('reading-search');if(q){if(RD.q)q.value=RD.q;q.addEventListener('input',function(){rdApply();rdSave();});}
rdHead=rdEl('reading-sum').textContent;
if(RD.rm){var r=rdRow(RD.rm.u);if(!r||r.dataset.added!==RD.rm.a)delete RD.rm;}
rdApply();
if(RD.rm){if(RD.rm.at>Date.now()){rdToast('Removed');rdArm();}else{rdFlush();rdApply();}}
else if(rdRecent())rdMessage();
else{delete RD.msg;delete RD.undo;}
if(typeof RD.y==='number')window.scrollTo(0,RD.y);
if(rdRecent())rdFocus(RD.focus,true);
var n=RD.next;delete RD.next;rdSave();
if(n&&rdRecent()){
if(n.open){delete RD.focus;rdSave();post('reading_open:'+n.open);rdGo(n.open);}
else if(n.go)rdGo(n.go);
else if(n.offline)post('reading-open-offline:'+JSON.stringify({url:n.offline}));}})();
)JS";
    return js;
}

} // namespace horeyeus::reading_page
