#pragma once
// The one form for editing a saved bookmark on perow://bookmarks: name, address, folder and keyword, one field
// under the other. The page holds it once as a <template>; the script copies it into the row that is edited and takes
// it away again. Save posts bookmark-edit, bookmark-keyword and bookmark-move, only for what changed.
// The C++ functions below are twins of the checks in the script, for the tests.

#include "bookmarks.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::bookmark_form {

// The browser refuses a longer title, and a changed address from kMaxAddressBytes + 1 bytes on.
inline constexpr size_t kMaxNameBytes = 300;
inline constexpr size_t kMaxAddressBytes = 4095;

// ==================== CHECKS ====================
// Each returns the message shown at the field, or "" when the value can be saved.
inline bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

inline std::string trimmed(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && is_space(s[a])) ++a;
    while (b > a && is_space(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// "word:" in front, but not "host:8080".
inline bool has_scheme(const std::string& v) {
    const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const size_t colon = v.find(':');
    if (colon == std::string::npos || colon == 0 || !alpha(v[0])) return false;
    bool host = true;
    for (size_t i = 0; i < colon; ++i) {
        const char c = v[i];
        if (c == '+') host = false;
        else if (!alpha(c) && !digit(c) && c != '.' && c != '-') return false;
    }
    size_t end = colon + 1;
    while (end < v.size() && digit(v[end])) ++end;
    const size_t digits = end - colon - 1;
    const bool port = digits >= 1 && digits <= 5 && (end == v.size() || v[end] == '/' || v[end] == '?' || v[end] == '#');
    return !(host && port);
}

// `old_url` is the address the bookmark has now: left as it is, it is not checked at all.
inline std::string address_problem(const std::string& typed, const std::string& old_url, const std::vector<PageBookmark>& saved) {
    const std::string v = trimmed(typed);
    if (typed == old_url || v == old_url) return "";
    if (v.empty()) return "Enter an address.";
    if (!has_scheme(v)) return "The address needs https:// in front.";
    for (size_t i = 0; i < v.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(v[i]);
        if (c <= 0x20 || c == 0x7f || (c == 0xc2 && i + 1 < v.size() && static_cast<unsigned char>(v[i + 1]) == 0xa0))
            return "An address cannot contain spaces.";
    }
    if (v.rfind("http://", 0) != 0 && v.rfind("https://", 0) != 0 && v.rfind("file://", 0) != 0)
        return "Only web and file addresses can be saved.";
    if (v.size() > kMaxAddressBytes) return "This address is too long.";
    for (const auto& b : saved)
        if (b.url == v) return "You already saved this address.";
    return "";
}

// `own_url` is the address the bookmark has now.
inline std::string keyword_problem(const std::string& typed, const std::string& own_url, const std::vector<PageBookmark>& saved) {
    std::string kw;
    if (!BookmarkManager::normalize_keyword(trimmed(typed), kw)) return "Use letters, digits and hyphens, up to 20 characters.";
    if (kw.empty()) return "";
    for (const auto& b : saved)
        if (b.url != own_url && b.keyword == kw) return "This keyword belongs to " + (b.title.empty() ? b.url : b.title) + ".";
    return "";
}

// The name typed for "New folder...".
inline std::string folder_problem(const std::string& typed) {
    std::string name = typed;
    for (char& c : name)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    name = trimmed(name);
    if (name.empty()) return "Enter a folder name.";
    if (name.size() > BookmarkManager::kMaxFolderBytes) return "This folder name is too long.";
    return "";
}

// ==================== PAGE ====================
// `folder_options`: one <option value="f:Name">Name</option> per folder, already escaped, in name order.
inline std::string form_html(const std::string& folder_options) {
    return "<template id=\"bm-form-t\"><form class=\"bm-form\" aria-label=\"Edit bookmark\">"
           "<label class=\"muted\" for=\"bm-name\">Name</label>"
           "<input id=\"bm-name\" class=\"input\" type=\"text\" maxlength=\"300\" autocomplete=\"off\">"
           "<p class=\"bm-err\" id=\"bm-name-e\" role=\"alert\"></p>"
           "<label class=\"muted\" for=\"bm-url\">Address</label>"
           "<input id=\"bm-url\" class=\"input\" type=\"text\" inputmode=\"url\" spellcheck=\"false\" autocomplete=\"off\" aria-describedby=\"bm-url-e\">"
           "<p class=\"bm-err\" id=\"bm-url-e\" role=\"alert\"></p>"
           "<label class=\"muted\" for=\"bm-folder\">Folder</label>"
           "<select id=\"bm-folder\"><option value=\"\">No folder</option>" + folder_options +
           "<option value=\"new\">New folder&hellip;</option></select>"
           "<div id=\"bm-new\" hidden><label class=\"muted\" for=\"bm-new-name\">New folder name</label>"
           "<input id=\"bm-new-name\" class=\"input\" type=\"text\" maxlength=\"80\" autocomplete=\"off\" aria-describedby=\"bm-new-e\">"
           "<p class=\"bm-err\" id=\"bm-new-e\" role=\"alert\"></p></div>"
           "<label class=\"muted\" for=\"bm-kw\">Keyword (optional)</label>"
           "<input id=\"bm-kw\" class=\"input\" type=\"text\" maxlength=\"32\" spellcheck=\"false\" autocomplete=\"off\" aria-describedby=\"bm-kw-e bm-kw-h\">"
           "<p class=\"bm-err\" id=\"bm-kw-e\" role=\"alert\"></p>"
           "<p class=\"muted\" id=\"bm-kw-h\">Type this word in the address bar to open the bookmark.</p>"
           "<details class=\"bm-more\"><summary class=\"muted\">Use it for searches</summary><p class=\"muted\">Put %s in the address where your words go, "
           "for example https://example.org/search?q=%s. Then type the keyword, a space and your words.</p></details>"
           "<div class=\"actions\" id=\"bm-go\"><button type=\"submit\" class=\"btn btn-primary\">Save</button>"
           "<button type=\"button\" class=\"btn btn-ghost\" data-act=\"cancel\">Cancel</button></div>"
           "<div class=\"actions\" id=\"bm-ask\" role=\"group\" aria-labelledby=\"bm-ask-q\" hidden><span id=\"bm-ask-q\" role=\"status\">Save your changes?</span>"
           "<button type=\"button\" class=\"btn btn-primary\" data-act=\"ask-save\">Save</button>"
           "<button type=\"button\" class=\"btn\" data-act=\"discard\">Discard</button>"
           "<button type=\"button\" class=\"btn btn-ghost\" data-act=\"keep\">Keep editing</button></div>"
           "</form></template>";
}

inline std::string style_html() {
    return R"CSS(<style>
.item[data-editing]>:not(.bm-form){display:none}
.bm-form{flex:1;min-width:0;max-width:560px}
.bm-form label{display:block;margin:12px 0 4px}.bm-form>label:first-child{margin-top:0}
.bm-form select{width:100%;min-height:40px;font-size:16px}
.bm-form p{margin:4px 0 0}.bm-form p.muted{font-size:12px}
.bm-err{color:var(--danger);font-size:13px}.bm-err:empty{display:none}
.bm-more>summary{cursor:pointer;width:max-content;margin-top:4px}
.bm-form .actions{margin-top:16px}
.item[data-mark]{outline:2px solid var(--accent);outline-offset:2px}
</style>)CSS";
}

// Goes after the saved pages; uses the page's own post(), bmRow(), updateLibrary() and BM_*_MSG names.
// Gives the page bmEdit(button) for the rows and bmCloseForm() for the selection mode.
inline std::string script_html() {
    std::string s = R"BMF(<script>(function(){
const MAX_NAME=300,MAX_URL=4095,MAX_FOLDER=80,SAVED_KEY='bm-saved';
const IDS=['bm-name','bm-url','bm-folder','bm-new-name','bm-kw'];
const ERR={'bm-name':'bm-name-e','bm-url':'bm-url-e','bm-new-name':'bm-new-e','bm-kw':'bm-kw-e'};
let open=null,fromList=false;
const rows=()=>Array.from(document.querySelectorAll('#saved-pages [data-saved-page]'));
const el=id=>open.form.querySelector('#'+id);
const bytes=v=>new TextEncoder().encode(v).length;
const clean=v=>v.replace(/[\u0000-\u001f\u007f]/g,' ').trim();
const hasScheme=v=>/^[a-z][a-z0-9+.-]*:/i.test(v)&&!/^[a-z0-9.-]+:\d{1,5}([\/?#]|$)/i.test(v);
const editButton=row=>row.querySelector('[data-edit]');
const values=()=>IDS.map(id=>id==='bm-new-name'&&el('bm-folder').value!=='new'?'':el(id).value);
const dirty=()=>values().some((v,i)=>v!==open.init[i]);
function unfold(row){const d=row.closest('details.folder');if(d)d.open=true;}
function reveal(row){unfold(row);row.scrollIntoView({block:'center'});row.setAttribute('data-mark','');clearTimeout(row.bmMark);row.bmMark=setTimeout(()=>row.removeAttribute('data-mark'),1600);}
function say(id,text){const f=el(id);el(ERR[id]).textContent=text;if(text)f.setAttribute('aria-invalid','true');else f.removeAttribute('aria-invalid');}
function asking(on){el('bm-go').hidden=on;el('bm-ask').hidden=!on;}
function disable(o,on){o.form.querySelectorAll('button').forEach(b=>b.disabled=on);}
function close(back){if(!open)return;const o=open;open=null;o.form.remove();o.row.removeAttribute('data-editing');if(back){const b=editButton(o.row);if(b)b.focus();}}
function keep(){asking(false);open.next=null;(open.last||el('bm-name')).focus();}
function showOther(other){if(other.hidden){document.getElementById('library-search').value='';updateLibrary();}reveal(other);}
)BMF";
    s += R"BMF(function checkAddress(){
 const d=open.row.dataset,raw=el('bm-url').value,v=raw.trim();
 if(raw===open.init[1]||v===d.url)return;
 if(!v){say('bm-url','Enter an address.');return;}
 if(!hasScheme(v)){
  say('bm-url','The address needs https:// in front.');
  const b=document.createElement('button');b.type='button';b.className='btn btn-sm';b.textContent='Add https://';
  b.addEventListener('click',()=>{el('bm-url').value='https://'+v.replace(/^\/+/,'');say('bm-url','');el('bm-url').focus();});
  el('bm-url-e').append(' ',b);return;}
 if(/[\s\u0000-\u001f\u007f]/.test(v)){say('bm-url','An address cannot contain spaces.');return;}
 if(!/^(https?|file):\/\//.test(v)){say('bm-url','Only web and file addresses can be saved.');return;}
 if(bytes(v)>MAX_URL||bytes(JSON.stringify({old_url:d.url,title:el('bm-name').value,url:v}))>5900){say('bm-url','This address is too long.');return;}
 const other=rows().find(r=>r!==open.row&&r.dataset.url===v);
 if(other){
  say('bm-url','You already saved this address.');
  const a=document.createElement('a');a.href='#';a.textContent='Show it';
  a.addEventListener('click',e=>{e.preventDefault();showOther(other);a.focus({preventScroll:true});});
  el('bm-url-e').append(' ',a);}
}
function check(){
 Object.keys(ERR).forEach(id=>say(id,''));
 const name=el('bm-name').value;
 if(name!==open.init[0]&&bytes(name.trim())>MAX_NAME)say('bm-name','This name is too long.');
 checkAddress();
 if(el('bm-folder').value==='new'){const f=clean(el('bm-new-name').value);
  if(!f)say('bm-new-name','Enter a folder name.');else if(bytes(f)>MAX_FOLDER)say('bm-new-name','This folder name is too long.');}
 const kw=el('bm-kw').value.trim().toLowerCase();
 if(el('bm-kw').value!==open.init[4]&&kw){
  const other=rows().find(r=>r!==open.row&&r.dataset.keyword===kw);
  if(!/^[a-z0-9-]{1,20}$/.test(kw))say('bm-kw','Use letters, digits and hyphens, up to 20 characters.');
  else if(other)say('bm-kw','This keyword belongs to '+(other.dataset.title||other.dataset.url)+'.');}
 const bad=open.form.querySelector('[aria-invalid]');
 if(!bad)return true;
 keep();bad.focus();return false;
}
)BMF";
    s += R"BMF(// Stops "?edit=" from opening the form again when the page is back.
function forgetEdit(){try{const h=location.href.split('#')[0],q=h.indexOf('?');if(q<0)return;
 const rest=h.slice(q+1).split('&').filter(p=>p&&!/^edit(=|$)/.test(p));history.replaceState(null,'',h.slice(0,q)+(rest.length?'?'+rest.join('&'):''));}catch(_){}}
function save(){
 if(!open||open.busy)return;
 const o=open,next=o.next;
 if(!check())return;
 const d=o.row.dataset,name=el('bm-name').value.trim(),url=el('bm-url').value.trim(),sel=el('bm-folder').value,kw=el('bm-kw').value.trim().toLowerCase();
 const newName=el('bm-name').value!==o.init[0]&&name!==''&&name!==d.title;
 const newUrl=el('bm-url').value!==o.init[1]&&url!==d.url;
 const newKw=el('bm-kw').value!==o.init[4]&&kw!==(d.keyword||'');
 const folder=sel==='new'?clean(el('bm-new-name').value):sel.slice(2);
 const newFolder=sel!==o.init[2]&&folder!==d.folder;
 const at=newUrl?url:d.url;
 if(!newName&&!newUrl&&!newKw&&!newFolder){close(!next);if(next)show(next);return;}
 o.busy=true;disable(o,true);
 try{sessionStorage.setItem(SAVED_KEY,at);}catch(_){}
 forgetEdit();
 // An empty title keeps the stored one, also one that is too long to be sent back.
 if(newName||newUrl)post(BM_EDIT_MSG+':'+JSON.stringify({old_url:d.url,title:newName?name:(bytes(d.title)>MAX_NAME?'':d.title),url:at}));
 if(newKw)post(BM_KEYWORD_MSG+':'+JSON.stringify({url:at,keyword:kw}));
 if(newFolder)post(BM_MOVE_MSG+':'+JSON.stringify({url:at,folder:folder}));
 // The page is loaded again by the browser. Where it is not, the form must not stay locked.
 setTimeout(()=>{if(open===o){o.busy=false;disable(o,false);}},4000);
}
function show(row){
 close(false);
 const form=document.importNode(document.getElementById('bm-form-t').content.querySelector('form'),true);
 row.appendChild(form);row.setAttribute('data-editing','');
 open={row:row,form:form,init:[],next:null,last:null,busy:false};
 el('bm-name').value=row.dataset.title;el('bm-url').value=row.dataset.url;
 el('bm-folder').value=row.dataset.folder?'f:'+row.dataset.folder:'';el('bm-kw').value=row.dataset.keyword||'';
 open.init=values();
 form.addEventListener('submit',e=>{e.preventDefault();if(!fromList)save();});
 form.addEventListener('input',e=>{if(ERR[e.target.id])say(e.target.id,'');});
 form.addEventListener('change',e=>{if(e.target.id==='bm-folder'){el('bm-new').hidden=e.target.value!=='new';say('bm-new-name','');}});
 form.addEventListener('focusin',e=>{if(e.target.matches('input,select'))open.last=e.target;});
 form.addEventListener('keydown',e=>{
  if(e.isComposing)return;
  if(e.key==='Escape'){e.preventDefault();if(open.busy)return;if(el('bm-ask').hidden)close(true);else keep();}
  // Enter on the folder list opens the list; it does not save.
  else if(e.key==='Enter'&&e.target.tagName==='SELECT'){fromList=true;setTimeout(()=>{fromList=false;},0);}
 });
 form.addEventListener('click',e=>{
  const b=e.target.closest('[data-act]');if(!b)return;
  const act=b.dataset.act;
  if(act==='cancel')close(true);
  else if(act==='ask-save')save();
  else if(act==='discard')show(open.next);
  else keep();
 });
 el('bm-name').focus();el('bm-name').select();
}
)BMF";
    s += R"BMF(window.bmCloseForm=function(){close(false);};
window.bmEdit=function(btn){
 const row=bmRow(btn);if(!row||(open&&(open.busy||open.row===row)))return;
 if(open&&dirty()){
  open.next=row;open.row.hidden=false;unfold(open.row);asking(true);
  open.form.scrollIntoView({block:'nearest'});open.form.querySelector('[data-act=ask-save]').focus();return;}
 show(row);
};
// Back from saving: the changed bookmark in view. Or "?edit=<address>": its form. An address that is not saved opens nothing.
function start(){
 let saved='',want='';
 try{saved=sessionStorage.getItem(SAVED_KEY)||'';sessionStorage.removeItem(SAVED_KEY);}catch(_){}
 try{want=new URLSearchParams(location.search||window.__pageQuery||'').get('edit')||'';}catch(_){}
 const find=u=>u?rows().find(r=>r.dataset.url===u):undefined;
 const done=find(saved),row=find(want);
 if(done){reveal(done);editButton(done).focus({preventScroll:true});}
 else if(row){unfold(row);show(row);row.scrollIntoView({block:'center'});}
}
if(document.readyState==='complete')start();else window.addEventListener('load',start);
})();</script>)BMF";
    return s;
}

} // namespace horeyeus::bookmark_form
