#pragma once
// Actions on many bookmarks at once: the "bookmarks-bulk:" message of the bookmarks page, what it does, and the
// markup, style and script for selecting bookmarks and for the folder menu. by roman a. s. arco

#include "bookmark_backups.hpp"
#include "bookmarks.hpp"
#include "passkeys.hpp"  // Json, json_parse

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::bookmarks_bulk {

// ==================== MESSAGE ====================
inline constexpr size_t kMaxUrls = 500;  // bookmarks per action
inline constexpr size_t kMaxMessageBytes = 2 * 1024 * 1024;

struct Request {
    enum class Op { Move, Delete, RenameFolder, RemoveFolder, Restore, DeleteBackups };
    Op op = Op::Move;
    std::vector<std::string> urls;  // move, delete
    std::string folder;             // move: the target ("" = top level); folder actions: the folder
    std::string to;                 // rename-folder: the new name
    bool delete_bookmarks = false;  // remove-folder
    std::string backup;             // restore: the file name of the backup
};

// Exactly one of these forms, nothing missing and nothing extra:
//   {"op":"move","urls":[...],"folder":"News"}      {"op":"delete","urls":[...]}
//   {"op":"rename-folder","folder":"Old","to":"New"}  {"op":"remove-folder","folder":"Old","delete":true|false}
//   {"op":"restore","backup":"bookmarks-20261224-090000.tsv"}  {"op":"delete-backups"}
inline std::optional<Request> parse(const std::string& text) {
    passkeys::Json j;
    if (text.size() > kMaxMessageBytes || !passkeys::json_parse(text, j, 4) || !j.is_object()) return std::nullopt;
    const auto only = [&](std::initializer_list<const char*> keys) {
        if (j.members.size() != keys.size()) return false;
        for (const char* k : keys)
            if (!j.find(k)) return false;
        return true;
    };
    const auto name = [&](const char* key, bool may_be_empty, std::string& out) {
        const passkeys::Json* v = j.find(key);
        return v && v->is_string() && BookmarkManager::normalize_folder_name(v->string, out) && (may_be_empty || !out.empty());
    };
    const auto urls = [&](std::vector<std::string>& out) {
        const passkeys::Json* v = j.find("urls");
        if (!v || !v->is_array() || v->items.empty() || v->items.size() > kMaxUrls) return false;
        for (const auto& item : v->items) {
            if (!item.is_string() || item.string.empty()) return false;
            out.push_back(item.string);
        }
        return true;
    };

    Request r;
    const std::string op = j.get_string("op");
    if (op == "move") {
        r.op = Request::Op::Move;
        if (!only({"op", "urls", "folder"}) || !urls(r.urls) || !name("folder", true, r.folder)) return std::nullopt;
    } else if (op == "delete") {
        r.op = Request::Op::Delete;
        if (!only({"op", "urls"}) || !urls(r.urls)) return std::nullopt;
    } else if (op == "rename-folder") {
        r.op = Request::Op::RenameFolder;
        if (!only({"op", "folder", "to"}) || !name("folder", false, r.folder) || !name("to", false, r.to)) return std::nullopt;
    } else if (op == "remove-folder") {
        r.op = Request::Op::RemoveFolder;
        const passkeys::Json* del = j.find("delete");
        if (!only({"op", "folder", "delete"}) || !name("folder", false, r.folder) || !del || !del->is_bool()) return std::nullopt;
        r.delete_bookmarks = del->boolean;
    } else if (op == "restore") {
        r.op = Request::Op::Restore;
        const passkeys::Json* v = j.find("backup");
        if (!only({"op", "backup"}) || !v || !v->is_string() || !bookmark_backups::valid_name(v->string)) return std::nullopt;
        r.backup = v->string;
    } else if (op == "delete-backups") {
        r.op = Request::Op::DeleteBackups;
        if (!only({"op"})) return std::nullopt;
    } else {
        return std::nullopt;
    }
    return r;
}

// ==================== ACTION ====================
struct Outcome {
    std::string message;               // what happened, for the user ("" = nothing to say)
    std::vector<std::string> removed;  // addresses whose bookmarks are gone
};

inline std::string count_text(size_t n) { return std::to_string(n) + (n == 1 ? " bookmark" : " bookmarks"); }

// A bookmark that another window changed stays when it is deleted here: it is not gone.
inline void drop_kept(const BookmarkManager& bm, std::vector<std::string>& removed) {
    std::set<std::string> there;
    for (const auto& b : bm.page_bookmarks()) there.insert(b.url);
    removed.erase(std::remove_if(removed.begin(), removed.end(), [&](const std::string& u) { return there.count(u) != 0; }),
                  removed.end());
}

inline Outcome apply(BookmarkManager& bm, const Request& r) {
    Outcome out;
    size_t n = 0;
    switch (r.op) {
        case Request::Op::Move:
            n = bm.move_many(r.urls, r.folder);
            if (n) out.message = "Moved " + count_text(n) + " to " + (r.folder.empty() ? std::string("the top level") : r.folder);
            break;
        case Request::Op::Delete: {
            const std::set<std::string> wanted(r.urls.begin(), r.urls.end());
            for (const auto& b : bm.page_bookmarks())
                if (wanted.count(b.url)) out.removed.push_back(b.url);
            n = bm.remove_many(out.removed);
            drop_kept(bm, out.removed);
            if (n) out.message = "Deleted " + count_text(n);
            break;
        }
        case Request::Op::RenameFolder: {
            if (r.folder == r.to) return out;
            const std::vector<std::string> names = bm.folders();
            const bool merged = std::find(names.begin(), names.end(), r.to) != names.end();
            n = bm.rename_folder(r.folder, r.to);
            if (n) out.message = merged ? "Put " + count_text(n) + " into " + r.to : "Renamed folder to " + r.to;
            break;
        }
        case Request::Op::RemoveFolder:
            if (r.delete_bookmarks) {
                for (const auto& b : bm.page_bookmarks())
                    if (b.folder == r.folder) out.removed.push_back(b.url);
                n = bm.remove_many(out.removed);
                drop_kept(bm, out.removed);
                if (n) out.message = "Removed the folder " + r.folder + " and " + count_text(n);
            } else {
                n = bm.rename_folder(r.folder, "");
                if (n) out.message = "Removed the folder " + r.folder + ". " + count_text(n) + " moved to the top level";
            }
            break;
        case Request::Op::Restore: {
            const BookmarkManager::RestoreResult done = bm.restore_backup(r.backup);
            switch (done.status) {
                case BookmarkManager::RestoreStatus::Done: out.message = "Restored " + count_text(done.count); break;
                case BookmarkManager::RestoreStatus::Missing: out.message = "This backup no longer exists."; break;
                case BookmarkManager::RestoreStatus::Unreadable: out.message = "This backup cannot be read. Nothing was changed."; break;
                case BookmarkManager::RestoreStatus::NotSaved: out.message = "The bookmarks could not be saved. Nothing was changed."; break;
            }
            out.removed = done.removed;
            return out;
        }
        case Request::Op::DeleteBackups: {
            const size_t gone = bookmark_backups::remove_all(bookmark_backups::folder(bm.storage_dir()));
            std::error_code ec;  // the copy of a damaged file holds old bookmarks too
            std::filesystem::remove(std::filesystem::path(bm.storage_dir()) / "bookmarks.tsv.damaged", ec);
            if (gone) out.message = "Deleted " + std::to_string(gone) + (gone == 1 ? " backup" : " backups");
            return out;
        }
    }
    if (!n) out.message = "These bookmarks no longer exist";
    return out;
}

// ==================== PAGE MARKUP ====================
// The controls are drawn only where the message is handled. Every name passed in is already HTML-escaped.
#if defined(__linux__) && !defined(__APPLE__)
inline constexpr bool kDrawn = true;
#else
inline constexpr bool kDrawn = false;
#endif

inline std::string head_button_html(bool has_bookmarks) {
    if (!kDrawn) return std::string();
    return std::string("<button type=\"button\" class=\"btn\" id=\"bm-pick\" aria-pressed=\"false\" onclick=\"bmPick(true)\"") +
           (has_bookmarks ? "" : " disabled") + ">Select</button>";
}

inline std::string row_tick_html(const std::string& title) {
    if (!kDrawn) return std::string();
    return "<label class=\"pick-c\"><input type=\"checkbox\" data-pick autocomplete=\"off\" aria-label=\"Select " + title + "\"></label>";
}

inline std::string folder_menu_html(const std::string& folder, const std::string& icon) {
    if (!kDrawn) return std::string();
    return "<details class=\"fold-menu\"><summary class=\"btn btn-sm\" aria-label=\"Folder menu: " + folder + "\" title=\"Folder menu\">" + icon +
           "</summary><div class=\"fold-list\"><button type=\"button\" class=\"btn btn-ghost btn-sm\" data-fold=\"rename\">Rename</button>"
           "<button type=\"button\" class=\"btn btn-ghost btn-sm\" data-fold=\"remove\">Remove folder</button></div></details>";
}

inline std::string bar_html(const std::string& move_options) {
    if (!kDrawn) return std::string();
    return "<div class=\"sel-bar\" id=\"bm-bar\" role=\"group\" aria-label=\"Selected bookmarks\" hidden>"
           "<label class=\"sel-all\"><input type=\"checkbox\" id=\"bm-all\" autocomplete=\"off\"> Select all</label>"
           "<span class=\"muted\" id=\"bm-sel\" role=\"status\" aria-live=\"polite\">0 selected</span>"
           "<button type=\"button\" class=\"btn btn-sm\" id=\"bm-open\" disabled>Open</button>"
           "<select class=\"ctl-mid\" id=\"bm-to\" aria-label=\"Move selected bookmarks to\" disabled>" + move_options + "</select>"
           "<button type=\"button\" class=\"btn btn-sm btn-del\" id=\"bm-delete\" disabled>Delete</button>"
           "<button type=\"button\" class=\"btn btn-ghost btn-sm\" id=\"bm-done\">Done</button></div>";
}

inline std::string style_html() {
    if (!kDrawn) return std::string();
    return R"CSS(<style>
.sel-bar{position:sticky;top:0;z-index:5;display:flex;flex-wrap:wrap;align-items:center;gap:8px;min-height:48px;margin-bottom:8px;padding:8px 0;background:var(--bg);border-bottom:1px solid var(--border)}
.sel-all{display:flex;align-items:center;gap:8px;min-height:32px;padding-left:16px;margin-right:8px;cursor:pointer}
.pick-c{display:none;place-items:center;flex:none;width:32px;height:32px;margin:0 -8px 0 -8px;cursor:pointer}.folder .pick-f{display:none;margin:0 var(--s4) 0 var(--s2);vertical-align:-3px}
[data-picking] .pick-c{display:grid}[data-picking] .folder .pick-f{display:inline-block}[data-picking] .item .acts{display:none}
.item[data-picked]{border-color:var(--accent)}
.fold-menu{position:relative}.fold-menu>summary{list-style:none;padding:0 8px}.fold-menu>summary::-webkit-details-marker{display:none}
.fold-list{position:absolute;left:0;top:calc(100% + 4px);z-index:6;display:grid;gap:4px;min-width:160px;padding:8px;background:var(--panel);border:1px solid var(--border);border-radius:var(--r-card);box-shadow:var(--e2)}.fold-list .btn{justify-content:flex-start}
.sel-bar[data-asking]>:not(.sel-q),.folder-tools[data-asking]>:not(.sel-q){display:none!important}.sel-q{display:contents}.sel-bar .sel-q>:first-child{margin-left:16px}
</style>)CSS";
}

// Goes after the saved pages; uses the page's own post(), bmCloseForm() and updateLibrary(). It also puts the tick box of
// each folder into the folder's heading.
inline std::string script_html() {
    if (!kDrawn) return std::string();
    std::string s = R"BULK(<script>(function(){
const BM_BULK_MSG='bookmarks-bulk',MAX=500;
const byId=id=>document.getElementById(id);
const main=document.querySelector('main.page'),bar=byId('bm-bar'),all=byId('bm-all'),status=byId('bm-sel'),to=byId('bm-to'),pick=byId('bm-pick');
let last=null,asked=null,busy=false;
const rows=()=>Array.from(document.querySelectorAll('#saved-pages [data-saved-page]'));
const visible=()=>rows().filter(r=>!r.hidden);
const tick=r=>r.querySelector('[data-pick]');
const picked=()=>rows().filter(r=>tick(r).checked);
const urls=()=>picked().map(r=>r.dataset.url);
const picking=()=>main.hasAttribute('data-picking');
const plural=n=>n===1?'1 bookmark':n+' bookmarks';
const inFolder=el=>Array.from(el.closest('details.folder').querySelectorAll('[data-saved-page]'));
const folderNames=()=>Array.from(document.querySelectorAll('details.folder>[data-group]')).map(g=>g.dataset.group);
const clean=v=>v.replace(/[\u0000-\u001f\u007f]/g,' ').trim();
const tooLong=v=>new TextEncoder().encode(v).length>80;
function make(tag,cls,text){const e=document.createElement(tag);e.className=cls;if(text!==undefined)e.textContent=text;return e;}
function button(cls,text,fn){const b=make('button','btn btn-sm'+(cls?' '+cls:''),text);b.type='button';b.addEventListener('click',fn);return b;}
function question(text){const s=make('span','muted',text);s.setAttribute('role','alert');return s;}
function field(label,value){const i=make('input','input');i.type='text';i.autocomplete='off';i.setAttribute('aria-label',label);i.style.cssText='width:240px;font-size:14px;min-height:36px';i.value=value;return i;}
function onEnter(i,fn){i.addEventListener('keydown',e=>{if(e.key==='Enter'){e.preventDefault();fn();}});}
function ask(box,nodes,back){closeAsk();const q=make('div','sel-q');nodes.forEach(n=>q.appendChild(n));box.appendChild(q);box.setAttribute('data-asking','');asked={box:box,q:q,back:back};}
function closeAsk(focus){if(!asked)return;const a=asked;asked=null;a.q.remove();a.box.removeAttribute('data-asking');if(focus)a.back.focus();}
function cancel(){return button('btn-ghost','Cancel',()=>closeAsk(true));}
function mark(box,list,some){box.checked=list.length>0&&list.every(r=>tick(r).checked);box.indeterminate=!box.checked&&some;}
function refresh(){
 rows().forEach(r=>r.toggleAttribute('data-picked',tick(r).checked));
 const n=picked().length;
 status.textContent=n>MAX?'Select up to 500 at a time':n+' selected';
 [byId('bm-open'),to,byId('bm-delete')].forEach(e=>e.disabled=busy||n===0||n>MAX);
 mark(all,visible(),n>0);
 document.querySelectorAll('[data-pick-folder]').forEach(b=>{const rs=inFolder(b);mark(b,rs.filter(r=>!r.hidden),rs.some(r=>tick(r).checked));});
}
function changed(){if(asked&&asked.box===bar)closeAsk();refresh();}
function ticked(row,shift){
 if(shift&&last){const v=visible(),a=v.indexOf(last),b=v.indexOf(row);if(a>=0&&b>=0)v.slice(Math.min(a,b),Math.max(a,b)+1).forEach(r=>tick(r).checked=true);}
 last=row;changed();
}
function send(req){
 if(busy)return;
 const m=BM_BULK_MSG+':'+JSON.stringify(req);
 if(m.length>999999){closeAsk(true);status.textContent='Select fewer at a time';return;}
 busy=true;
 document.querySelectorAll('#bm-bar button,#bm-bar select,#bm-bar input,.folder-tools button,.folder-tools input').forEach(e=>e.disabled=true);
 post(m);
}
)BULK";
    s += R"BULK(function move(folder){send({op:'move',urls:urls(),folder:folder});}
function newFolder(){
 const i=field('Folder name',''),er=question('');i.maxLength=60;i.placeholder='Folder name';
 const go=()=>{const name=clean(i.value);if(!name)return;if(tooLong(name)){er.textContent='This name is too long.';return;}move(name);};
 const ok=button('btn-primary','Move',go);ok.disabled=true;
 i.addEventListener('input',()=>{ok.disabled=!clean(i.value);er.textContent='';});onEnter(i,go);
 ask(bar,[i,ok,cancel(),er],to);i.focus();
}
function openPicked(){picked().forEach(r=>{const a=r.querySelector('.link');if(a&&a.href)window.open(a.href,'_blank','noopener');});}
byId('bm-open').addEventListener('click',()=>{const n=picked().length;if(n<=10){openPicked();return;}
 const yes=button('btn-primary','Open them',()=>{closeAsk(true);openPicked();});
 ask(bar,[question('Open '+n+' tabs at once?'),yes,cancel()],byId('bm-open'));yes.focus();});
byId('bm-delete').addEventListener('click',()=>{const n=picked().length,no=cancel();
 ask(bar,[question('Delete '+plural(n)+'? This cannot be undone.'),button('btn-del','Delete',()=>send({op:'delete',urls:urls()})),no],byId('bm-delete'));no.focus();});
to.addEventListener('change',()=>{const v=to.value;to.selectedIndex=0;if(v==='top')move('');else if(v.startsWith('f:'))move(v.slice(2));else if(v==='new')newFolder();});
function folderAction(item){
 const tools=item.closest('.folder-tools'),group=item.closest('details.folder').querySelector('[data-group]'),name=group.dataset.group,n=inFolder(item).length;
 const menu=item.closest('.fold-menu'),back=menu.querySelector('summary');menu.open=false;
 if(item.dataset.fold==='rename'){
  const i=field('New folder name',name),er=question('');
  const go=()=>{const v=clean(i.value);
   if(!v){er.textContent='Enter a folder name.';i.focus();return;}
   if(v===name){closeAsk(true);return;}
   if(tooLong(v)){er.textContent='This name is too long.';i.focus();return;}
   const run=()=>send({op:'rename-folder',folder:name,to:v});
   if(!folderNames().includes(v)){run();return;}
   const yes=button('btn-primary','Put them together',run);
   ask(tools,[question('Put '+(n===1?'this bookmark':'these '+plural(n))+' into the existing folder '+v+'?'),yes,cancel()],back);yes.focus();};
  onEnter(i,go);
  ask(tools,[i,button('btn-primary','Save',go),cancel(),er],back);i.focus();i.select();return;}
 const keep=button('btn-primary','Keep the bookmarks',()=>send({op:'remove-folder',folder:name,delete:false}));
 const gone=button('btn-del','Delete the folder and its '+(n===1?'bookmark':plural(n)),()=>send({op:'remove-folder',folder:name,delete:true}));
 ask(tools,[question('Remove the folder '+name+'?'),keep,gone,cancel(),make('span','muted','Kept bookmarks move to the top level.')],back);keep.focus();
}
document.querySelectorAll('details.folder').forEach(g=>{
 const b=make('input','pick-f');b.type='checkbox';b.autocomplete='off';b.setAttribute('data-pick-folder','');
 b.setAttribute('aria-label','Select all in '+g.querySelector('[data-group]').dataset.group);
 b.addEventListener('click',e=>e.stopPropagation());g.querySelector('summary').prepend(b);
});
window.bmPick=function(on){
 if(busy)return;
 closeAsk();
 if(on){
  if(!rows().length)return;
  bmCloseForm();
  if(document.activeElement===pick)setTimeout(()=>all.focus(),0);
 }else{rows().forEach(r=>tick(r).checked=false);last=null;}
 main.toggleAttribute('data-picking',on);bar.hidden=!on;pick.hidden=on;pick.setAttribute('aria-pressed',on?'true':'false');
 refresh();
};
)BULK";
    s += R"BULK(function endPicking(){bmPick(false);pick.focus();}
byId('bm-done').addEventListener('click',endPicking);
document.addEventListener('toggle',e=>{const m=e.target;if(m.classList.contains('fold-menu')&&m.open)document.querySelectorAll('.fold-menu[open]').forEach(o=>{if(o!==m)o.open=false;});},true);
document.addEventListener('click',e=>{document.querySelectorAll('.fold-menu[open]').forEach(m=>{if(m.contains(e.target))return;m.open=false;
 if(document.activeElement===document.body||m.contains(document.activeElement))m.querySelector('summary').focus({preventScroll:true});});},true);
document.addEventListener('mousedown',e=>{if(picking()&&e.shiftKey&&e.target.closest('[data-saved-page]'))e.preventDefault();});
document.addEventListener('click',e=>{
 const item=e.target.closest('[data-fold]');if(item){folderAction(item);return;}
 if(!picking()||busy)return;
 if(e.target.matches('[data-pick]')){ticked(e.target.closest('[data-saved-page]'),e.shiftKey);return;}
 const a=e.target.closest('#saved-pages a.link');if(!a||e.ctrlKey||e.metaKey)return;
 const row=a.closest('[data-saved-page]');e.preventDefault();tick(row).checked=e.shiftKey||!tick(row).checked;ticked(row,e.shiftKey);
});
document.addEventListener('change',e=>{const t=e.target;
 if(t===all){(t.checked?visible():rows()).forEach(r=>tick(r).checked=t.checked);changed();}
 else if(t.matches('[data-pick-folder]')){inFolder(t).forEach(r=>{if(!t.checked)tick(r).checked=false;else if(!r.hidden)tick(r).checked=true;});changed();}});
document.addEventListener('keydown',e=>{
 if(e.key!=='Escape'||e.defaultPrevented||e.target.id==='library-search')return;
 const m=document.querySelector('.fold-menu[open]');
 if(m){e.preventDefault();m.open=false;m.querySelector('summary').focus();}
 else if(asked){e.preventDefault();if(!busy)closeAsk(true);}
 else if(picking()&&!e.target.closest('.bm-form')){e.preventDefault();endPicking();}
});
const search=window.updateLibrary;window.updateLibrary=function(){search();if(picking())refresh();};
if(/[?&]select=1(&|$)/.test(location.search||window.__pageQuery||''))bmPick(true);
})();</script>)BULK";
    return s;
}

} // namespace horeyeus::bookmarks_bulk
