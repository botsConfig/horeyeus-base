#pragma once
// Settings > Extensions: the installed extensions (switch, "where it runs", More), the way to the market and the
// tools for developers. One builder for all three ports; it posts ext_toggle:, ext_save:, ext_delete:, ext_install:,
// pwm_toggle and notes_save: (Export) and nothing else.
// Names, descriptions and code of extensions are untrusted text: everything written into the page is escaped, and the
// code travels only as string literals in the page script until "Edit code" copies it into a text field.

#include "builtin_extra_pages.hpp"  // extra_html_escape
#include "config.hpp"
#include "extensions_manager.hpp"
#include "page_art.hpp"

#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus::extensions_section {

// ==================== WHERE AN EXTENSION RUNS ====================
// The patterns of site_pattern, split the way ExtensionsManager::matches_url splits them.
inline std::vector<std::string> pattern_tokens(const std::string& pattern) {
    std::string p = pattern;
    for (char& c : p) {
        if (c == ';' || std::isspace(static_cast<unsigned char>(c))) c = ',';
    }
    std::vector<std::string> out;
    std::istringstream in(p);
    std::string t;
    while (std::getline(in, t, ',')) {
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

inline bool runs_everywhere(const HoreyeusExtension& ext) {
    if (ext.global) return true;
    for (const auto& t : pattern_tokens(ext.site_pattern)) {
        if (t == "*" || t == "<all_urls>") return true;
    }
    return false;
}

// "a", "a and b", "a, b and c".
inline std::string join_words(const std::vector<std::string>& words) {
    std::string out;
    for (size_t i = 0; i < words.size(); ++i) {
        if (i) out += i + 1 == words.size() ? " and " : ", ";
        out += words[i];
    }
    return out;
}

// Plain text (the caller escapes it). Only patterns that matches_url can use are named.
inline std::string runs_on_text(const HoreyeusExtension& ext) {
    if (runs_everywhere(ext)) return "Runs on every website";
    std::vector<std::string> sites;
    for (std::string t : pattern_tokens(ext.site_pattern)) {
        const bool absolute = t.find("://") != std::string::npos;
        if (t.rfind("*.", 0) == 0) t = t.substr(2);
        if (parse_web_address(absolute ? t : ("https://" + t)).valid) sites.push_back(t);
    }
    if (sites.empty()) return "Runs nowhere: no website is set";
    if (sites.size() <= 3) return "Runs only on " + join_words(sites);
    return "Runs only on " + sites[0] + ", " + sites[1] + " and " + std::to_string(sites.size() - 2) + " more websites";
}

// "" when the extension is not switched off on single websites.
inline std::string excluded_text(const HoreyeusExtension& ext) {
    const size_t n = ext.excluded_hosts.size();
    if (n == 0) return {};
    return "Off on " + std::to_string(n) + (n == 1 ? " website" : " websites");
}

// ==================== ONE ROW ====================
// The switch with its word. `label` is already escaped.
inline std::string switch_html(const char* key, bool on, const std::string& label) {
    return std::string("<span class=\"muted\" data-exs-word aria-hidden=\"true\">") + (on ? "On" : "Off") +
           "</span><label class=\"switch\"><span class=\"sr-only\">" + label + "</span><input type=\"checkbox\" role=\"switch\" data-exs=\"" + key +
           "\" autocomplete=\"off\"" + (on ? " checked" : "") + "><span class=\"track\"></span></label>";
}

// The built-in password manager: the same row, without "More" and without a way to remove it.
inline std::string builtin_row_html(bool on) {
    std::string o = "<div class=\"ext-item\" id=\"builtin-passwords\" data-ext=\"*\"><div class=\"ext-head\"><div class=\"ext-what\">"
                    "<strong>Password manager</strong> <span class=\"pill\">Built in</span>"
                    "<p>Saves your passwords, encrypted on this computer, and fills them in only when you ask.</p><p class=\"muted\">";
    o += on ? "Works on https pages of the same website"
            : "Saved passwords stay on this computer. They are not offered until you switch it on again.";
    o += "</p></div><div class=\"ext-ctl\">" + switch_html("pwm", on, "Password manager");
    if (on) o += "<a class=\"btn btn-sm\" data-exs=\"passwords\" href=\"perow://passwords/\">Open passwords</a>";
    return o + "</div></div></div>";
}

// An installed extension, with what "More" opens. The code is not part of it.
inline std::string row_html(const HoreyeusExtension& ext) {
    const std::string name = extra_html_escape(ext.name.empty() ? ext.id : ext.name);
    const std::string id = extra_html_escape(ext.id);
    const bool everywhere = runs_everywhere(ext);
    const std::string excluded = excluded_text(ext);
    std::ostringstream o;
    o << "<div class=\"ext-item\" data-ext=\"" << id << "\"><div class=\"ext-head\"><div class=\"ext-what\"><strong translate=\"no\">" << name << "</strong>";
    if (ext.description.find_first_not_of(" \t\r\n") == std::string::npos) o << "<p class=\"muted\">The author did not say what it does.</p>";
    else o << "<p translate=\"no\">" << extra_html_escape(ext.description) << "</p>";
    o << "<p class=\"muted\">" << extra_html_escape(runs_on_text(ext)) << (excluded.empty() ? std::string() : ". " + excluded) << "</p></div>"
      << "<div class=\"ext-ctl\">" << switch_html("toggle", ext.enabled, name)
      << "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"more\" aria-expanded=\"false\" aria-label=\"More for " << name << "\">More</button></div></div>";

    // ---- What "More" opens: where it runs ----
    o << "<div class=\"ext-edit\" hidden><h3 class=\"eyebrow\" style=\"margin:0 0 8px\">Where it runs</h3>"
      << "<div class=\"segmented\" role=\"radiogroup\" aria-label=\"Where " << name << " runs\">"
      << "<label><input type=\"radio\" name=\"exs-where-" << id << "\" value=\"all\" data-exs=\"where\" autocomplete=\"off\""
      << (everywhere ? " checked" : "") << ">Every website</label>"
      << "<label><input type=\"radio\" name=\"exs-where-" << id << "\" value=\"only\" data-exs=\"where\" autocomplete=\"off\""
      << (everywhere ? "" : " checked") << ">Only these websites</label></div>"
      << "<div data-exs-only" << (everywhere ? " hidden" : "") << "><input type=\"text\" data-exs=\"site\" spellcheck=\"false\" autocomplete=\"off\""
      << " placeholder=\"wikipedia.org, example.com\" aria-label=\"Websites, separated by commas\" style=\"margin-top:8px\" value=\""
      << (ext.site_pattern == "*" ? std::string() : extra_html_escape(ext.site_pattern)) << "\">"
      << "<p class=\"muted\" style=\"margin:4px 0 0\">Separate several with commas. Subdomains are included.</p></div>"
      << "<p role=\"alert\" data-exs-err hidden style=\"margin:8px 0;font-size:13px;color:var(--danger)\"></p>"
      << "<div style=\"margin-top:8px\"><button type=\"button\" class=\"btn btn-sm btn-primary\" data-exs=\"save\" disabled>Save</button></div>";
    if (!ext.excluded_hosts.empty()) {
        o << "<p class=\"muted\">Off on " << extra_html_escape(join_words(ext.excluded_hosts)) << ". To change that, right-click a tab with "
          << (ext.excluded_hosts.size() == 1 ? "that website" : "one of those websites") << " and choose Extensions on this site.</p>";
    }

    // ---- Version, export, code, remove ----
    o << "<p class=\"muted\">Version " << extra_html_escape(ext.version) << " by " << extra_html_escape(ext.author) << "</p>"
      << "<div class=\"btn-row\" data-exs-actions><button type=\"button\" class=\"btn btn-sm\" data-exs=\"export\">Export</button>"
      << "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"edit\">Edit code</button>"
      << "<button type=\"button\" class=\"btn btn-sm btn-del\" data-exs=\"remove\">Remove</button></div>"
      << "<div role=\"group\" aria-label=\"Remove " << name << "?\" data-exs-ask hidden>"
      << "<p style=\"margin:12px 0 0\">Remove " << name << "? Its settings and code are deleted.</p>"
      << "<div class=\"btn-row\" style=\"margin-top:8px\"><button type=\"button\" class=\"btn btn-sm btn-del\" data-exs=\"yes\">Remove</button>"
      << "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"export\">Export first</button>"
      << "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"no\">Cancel</button></div></div>"
      << "<div data-exs-code hidden></div></div></div>";
    return o.str();
}

// ==================== FOR DEVELOPERS ====================
inline std::string developer_html(const UserConfig& cfg, const ExtensionsManager& exts) {
    auto head = [](const char* text) { return std::string("<h3 class=\"eyebrow\" style=\"margin:16px 0 8px\">") + text + "</h3>"; };
    std::ostringstream o;
    o << "<details class=\"card\" id=\"ext-dev\" data-keywords=\"developer create extension import export pext json docs reference api forum code\">"
      << "<summary>For developers</summary>"
      << head("Import and export")
      << "<div class=\"btn-row\" style=\"margin:0\"><button type=\"button\" class=\"btn\" id=\"ext-import\" data-exs=\"import\">Import a file</button>"
      << "<button type=\"button\" class=\"btn\" id=\"ext-export-all\" data-exs=\"export-all\">Export all</button></div>"
      << "<input type=\"file\" id=\"ext-file\" data-exs=\"file\" accept=\".pext,.json,.txt\" hidden>"
      << head("Create an extension")
      << "<div class=\"grid-2\"><div><label class=\"field\"><span>Name</span><input id=\"nx-name\" type=\"text\" placeholder=\"My Live Tweaker\"></label>"
      << "<p id=\"nx-err\" role=\"alert\" hidden style=\"margin:0 0 12px;font-size:13px;color:var(--danger)\"></p></div>"
      << "<label class=\"field\"><span>Version</span><input id=\"nx-ver\" type=\"text\" value=\"1.0.0\"></label>"
      << "<label class=\"field\"><span>ID (optional)</span><input id=\"nx-id\" type=\"text\" placeholder=\"auto-generated\"></label>"
      << "<label class=\"field\"><span>Websites (* means every website)</span><input id=\"nx-site\" type=\"text\" value=\"*\"></label></div>"
      << "<label class=\"field\"><span>Description</span><input id=\"nx-desc\" type=\"text\" placeholder=\"What does this extension change?\"></label>"
      << "<label class=\"field\"><span>JavaScript</span>"
      << "<textarea id=\"nx-js\" spellcheck=\"false\" placeholder=\"// Example: perowExt.appendCSS('body { outline: 2px solid #FFD400; }');\"></textarea></label>"
      << "<label class=\"field\"><span>CSS (optional)</span><textarea id=\"nx-css\" spellcheck=\"false\" placeholder=\"/* Optional live CSS */\"></textarea></label>"
      << "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-primary\" id=\"nx-install\" data-exs=\"install\">Install extension</button>"
      << "<button type=\"button\" class=\"btn\" id=\"nx-draft\" data-exs=\"export-draft\">Export draft</button></div>"
      << head("Reference")
      << "<div class=\"muted\">Every <code>.pext</code> file in <code>" << extra_html_escape(exts.storage_dir())
      << "</code> auto-loads on startup and receives <code>perowExt</code>: "
      << "<code>perowExt.appendCSS(css)</code>, <code>perowExt.appendHTML(selector, html)</code>, <code>perowExt.onCleanup(fn)</code>, "
      << "plus <code>window.perowBridge.installExtension(obj)</code> and <code>window.perowBridge.installTheme(code)</code>. "
      << "Download the free <strong>Extension Scaffold (.zip)</strong> in the market to start building your own extensions.</div>"
      << head("Help")
      << "<div class=\"btn-row\" style=\"margin:0\"><a class=\"btn\" href=\"https://horeyeus.com/#docs\">Documentation</a>"
      << "<a class=\"btn btn-ghost\" href=\"" << extra_html_escape(cfg.forum_url) << "\">Forum</a></div></details>";
    return o.str();
}

// ==================== STYLE ====================
inline const char* style() {
    return R"CSS(<style>
.ext-item{border:1px solid var(--border);border-radius:var(--r-card);background:var(--bg);padding:12px;margin-bottom:12px}
.ext-head{display:flex;justify-content:space-between;align-items:flex-start;gap:12px;flex-wrap:nowrap}
.ext-what{min-width:0;flex:1 1 auto;overflow-wrap:anywhere}.ext-what p{margin:var(--s1) 0 0;overflow-wrap:anywhere}
.ext-ctl{display:flex;align-items:center;gap:var(--s2);flex:none}
.ext-edit{margin-top:12px;padding-top:12px;border-top:1px solid var(--border)}
#sec-extensions .btn-primary:disabled{background:transparent;border-color:var(--border);color:var(--muted);filter:none;box-shadow:none}
@media(max-width:640px){.ext-head{flex-wrap:wrap}.ext-what{flex-basis:100%}.ext-ctl{margin-left:auto}}
</style>)CSS";
}

// ==================== SCRIPT ====================
// The fields that "Edit code" adds to a row (filled by the script, so no code stands in the page before).
inline const char* code_template() {
    return "<template id=\"exs-code\"><label class=\"field\" style=\"margin-top:12px\"><span>JavaScript</span>"
           "<textarea data-exs=\"js\" spellcheck=\"false\" translate=\"no\"></textarea></label>"
           "<label class=\"field\"><span>CSS</span><textarea data-exs=\"css\" spellcheck=\"false\" translate=\"no\"></textarea></label>"
           "<div class=\"btn-row\" data-exs-codebtns style=\"margin:0 0 8px\">"
           "<button type=\"button\" class=\"btn btn-sm btn-primary\" data-exs=\"savecode\" disabled>Save code</button>"
           "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"closecode\">Close</button></div>"
           "<div role=\"group\" aria-label=\"Close without saving?\" data-exs-discard hidden><p style=\"margin:0\">Close without saving?</p>"
           "<div class=\"btn-row\" style=\"margin:8px 0\"><button type=\"button\" class=\"btn btn-sm btn-del\" data-exs=\"discard\">Discard changes</button>"
           "<button type=\"button\" class=\"btn btn-sm\" data-exs=\"keep\">Keep editing</button></div></div>"
           "<span class=\"muted\" role=\"status\" data-exs-unsaved></span></template>";
}

// Export and import of files. Uses EXT_LIST and the settings page's post().
inline const char* script_files() {
    return R"JS(
function extById(id){return EXT_LIST.find(e=>e.id===id);}
function buildPextContent(ext){return ['id='+(ext.id||'custom-ext'),'name='+(ext.name||'Custom Extension'),'version='+(ext.version||'1.0.0'),'author='+(ext.author||'local'),'description='+String(ext.description||'').replace(/\r?\n/g,' '),'site_pattern='+(ext.site_pattern||'*'),'global='+(ext.global?'1':'0'),'enabled='+(ext.enabled===false?'0':'1')].concat(ext.dock_icon?['dock_icon='+ext.dock_icon]:[],ext.dock_subtitle?['dock_subtitle='+String(ext.dock_subtitle).replace(/\r?\n/g,' ')]:[],ext.dock_actions?['dock_actions='+String(ext.dock_actions).replace(/\r?\n/g,' ')]:[],['---CODE---',ext.js_code||'','---CSS---',ext.css_code||'']).join('\n');}
function extDownload(fn,txt,type){const b=new Blob([txt],{type:type});const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=fn;a.click();}
function exportExtPext(id){const ext=extById(id);if(!ext)return;const txt=buildPextContent(ext);const fn=(ext.id||'extension')+'.pext';post('notes_save:utf8:'+fn+'\n'+txt);extDownload(fn,txt,'text/plain;charset=utf-8');}
function exportAllExtJson(){const txt=JSON.stringify(EXT_LIST,null,2);post('notes_save:utf8:perow-extensions.json\n'+txt);extDownload('perow-extensions.json',txt,'application/json;charset=utf-8');}
function nxValue(id){return document.getElementById(id).value;}
function exportDraftPext(){const nm=nxValue('nx-name').trim()||'Draft Extension';const id=(nxValue('nx-id').trim()||nm).toLowerCase().replace(/[^a-z0-9_-]+/g,'-').replace(/^-+|-+$/g,'')||'draft-ext';const site=nxValue('nx-site').trim()||'*';const txt=buildPextContent({id,name:nm,version:nxValue('nx-ver').trim()||'1.0.0',author:'local',description:nxValue('nx-desc').trim(),site_pattern:site,global:site==='*',enabled:true,js_code:nxValue('nx-js'),css_code:nxValue('nx-css')});post('notes_save:utf8:'+id+'.pext\n'+txt);extDownload(id+'.pext',txt,'text/plain;charset=utf-8');}
// The extensions a picked file holds, ready for ext_install; an empty list when it is not an extension file.
function extFromFile(name,raw){
 if(!/\.(pext|json|txt)$/i.test(name))return [];
 const t=raw.trim();
 if(t.startsWith('{')||t.startsWith('[')){try{const p=JSON.parse(raw);
   return (Array.isArray(p)?p:[p]).filter(x=>x&&typeof x==='object'&&((typeof x.name==='string'&&x.name)||(typeof x.id==='string'&&x.id)));}catch(_){}}
 const cm='\n---CODE---\n',sm='\n---CSS---\n',ci=raw.indexOf(cm);const hdr=ci<0?raw:raw.slice(0,ci),rest=ci<0?'':raw.slice(ci+cm.length),si=rest.indexOf(sm);
 const kv=Object.create(null);hdr.split(/\r?\n/).forEach(l=>{const eq=l.indexOf('=');if(eq>0)kv[l.slice(0,eq).trim()]=l.slice(eq+1).trim();});
 if(raw.indexOf('---CODE---')<0&&!['id','name','version','author','description','site_pattern','global','enabled'].some(k=>k in kv))return [];
 const nl=s=>s.replace(/\r\n?/g,'\n');
 return [{id:kv.id||'',name:kv.name||name.replace(/\.pext$/i,''),version:kv.version||'1.0.0',author:'local',description:kv.description||'',site_pattern:kv.site_pattern||'*',js_code:nl(si<0?rest:rest.slice(0,si)),css_code:nl(si<0?'':rest.slice(si+sm.length))}];
}
function extAsksText(items){
 if(items.length===1)return 'PEROW asks in a window of its own where '+(items[0].name||items[0].id)+' may run. It is installed when you answer.';
 return 'PEROW asks in a window of its own for each of the '+items.length+' extensions where it may run. Each is installed when you answer.';
}
function extSendInstall(items){
 extRemember({k:'import'});
 for(const x of items)post('ext_install:'+JSON.stringify(x));
 extSay(extAsksText(items));
}
function importExtPextFile(inp){
 const f=inp&&inp.files&&inp.files[0];if(!f)return;
 const no=why=>{extSay(why);extShowSay();};
 const notOne=f.name+' is not an extension. Nothing was installed.';
 const r=new FileReader();
 r.onerror=()=>{inp.value='';no(notOne);};
 r.onload=()=>{inp.value='';const raw=String(r.result||'');
  if(f.size>EXT_MAX&&raw.trim()[0]!=='['){no(f.name+' is too large. A .pext file can be at most '+(EXT_MAX/1024)+' KB. Nothing was installed.');return;}
  const items=extFromFile(f.name,raw);
  if(!items.length){no(notOne);return;}
  extSendInstall(items);extShowSay();};
 r.readAsText(f);
}
function installLocalExt(){
 const name=document.getElementById('nx-name'),err=document.getElementById('nx-err');
 const obj={id:nxValue('nx-id').trim(),name:name.value.trim(),version:nxValue('nx-ver').trim()||'1.0.0',author:'local',description:nxValue('nx-desc').trim(),site_pattern:nxValue('nx-site').trim()||'*',js_code:nxValue('nx-js'),css_code:nxValue('nx-css')};
 err.hidden=!!obj.name;err.textContent=obj.name?'':'Enter a name for the extension.';
 if(!obj.name){name.focus();return;}
 extSendInstall([obj]);
}
)JS";
}

// What is kept across a reload of the page, and what the page says afterwards.
inline const char* script_memory() {
    return R"JS(
const EXT_KEY='hy_ext';
function extSec(){return document.getElementById('sec-extensions');}
function extRows(){return Array.from(document.querySelectorAll('#ext-list .ext-item'));}
function extRow(k){return extRows().find(r=>r.dataset.ext===k)||null;}
function extPart(row,k){return row.querySelector('[data-exs="'+k+'"]');}
function extNl(s){return String(s||'').replace(/\r\n?/g,'\n');}
function extHash(s){let h=5381;for(let i=0;i<s.length;i++)h=((h*33)^s.charCodeAt(i))>>>0;return s.length+':'+h;}
function extSig(e){return extHash(JSON.stringify([e.name,e.version,e.author,e.description,e.site_pattern,e.global,e.enabled,e.installed_at,e.js_code,e.css_code]));}
function extRunSig(e){return extHash(JSON.stringify([e.global,e.site_pattern,e.js_code,e.css_code]));}
function extSay(text){const s=document.getElementById('ext-say');s.textContent=text;s.hidden=!text;}
function extShowSay(){document.getElementById('ext-say').scrollIntoView({block:'nearest'});}
// Written before a message is sent: most of them make the browser load the page again.
function extRemember(act){
 const sec=extSec(),dev=document.getElementById('ext-dev');
 CUR_SEC='extensions';
 const o={t:Date.now(),y:window.scrollY,dev:dev.open,act:act||null,open:[],code:{},order:[],had:{},focus:null};
 for(const e of EXT_LIST)o.had[e.id]={n:e.name,s:extSig(e)};
 for(const row of extRows()){
  const k=row.dataset.ext;o.order.push(k);
  const box=row.querySelector('.ext-edit'),js=extPart(row,'js'),css=extPart(row,'css'),e=extById(k);
  if(box&&!box.hidden)o.open.push(k);
  if(js&&e)o.code[k]=(js.value!==extNl(e.js_code)||css.value!==extNl(e.css_code))?[js.value,css.value]:null;
 }
 const a=document.activeElement;
 if(a&&sec.contains(a)){const row=a.closest('.ext-item');o.focus=row?{k:row.dataset.ext,c:a.dataset.exs||''}:{id:a.id};}
 try{sessionStorage.setItem(EXT_KEY,JSON.stringify(o));}catch(_){
  for(const k in o.code)o.code[k]=null;
  try{sessionStorage.setItem(EXT_KEY,JSON.stringify(o));}catch(_){try{sessionStorage.removeItem(EXT_KEY);}catch(_){}}
 }
}
function extNames(a){return a.length<2?a.join(''):a.slice(0,-1).join(', ')+' and '+a[a.length-1];}
// Only what the new page shows to be different counts as done.
function extOutcome(o){
 const act=o.act;if(!act)return '';
 if(act.k==='remove')return o.had[act.id]&&!extById(act.id)?'Removed '+o.had[act.id].n+'.':'';
 if(act.k==='save'){const e=extById(act.id);return e&&act.want!==act.was&&extRunSig(e)===act.want?'Saved '+e.name+'.':'';}
 const fresh=[],changed=[],out=[];
 for(const e of EXT_LIST){const h=Object.prototype.hasOwnProperty.call(o.had,e.id)?o.had[e.id]:null;if(!h)fresh.push(e.name);else if(h.s!==extSig(e))changed.push(e.name);}
 if(fresh.length)out.push('Installed '+extNames(fresh)+'.');
 if(changed.length)out.push('Updated '+extNames(changed)+'.');
 return out.join(' ');
}
function extFocus(el){if(!el||el.disabled||!el.getClientRects().length)return false;el.focus({preventScroll:true,focusVisible:true});return true;}
// The entry stays: the page can be loaded twice.
function extRestore(){
 let o=null;try{o=JSON.parse(sessionStorage.getItem(EXT_KEY)||'null');}catch(_){}
 if(!o||!o.had)return;
 const age=Date.now()-o.t,recent=age>=0&&age<10000,imported=!!(o.act&&o.act.k==='import')&&age>=0&&age<600000;
 if(!recent&&!imported)return;
 const said=extOutcome(o);if(said)extSay(said);
 if(!recent)return;
 document.getElementById('ext-dev').open=!!o.dev;
 for(const row of extRows()){
  const k=row.dataset.ext;
  if(o.open.indexOf(k)>=0)extMore(row,true);
  if(Object.prototype.hasOwnProperty.call(o.code,k)&&extById(k))extCode(row,o.code[k]);
 }
 window.scrollTo(0,o.y||0);
 if(o.act&&o.act.k==='remove'&&!extById(o.act.id)){
  const i=o.order.indexOf(o.act.id);
  for(const k of o.order.slice(i+1).concat(o.order.slice(0,i).reverse())){const row=extRow(k);if(row&&extFocus(row.querySelector('.switch input')))return;}
  extFocus(document.querySelector('#sec-extensions [data-exs="market"]'));
 }else if(o.focus){
  if(o.focus.id){extFocus(document.getElementById(o.focus.id));}
  else{const row=extRow(o.focus.k);if(!row||!o.focus.c)return;
   // A "Save" is off after the reload: the focus goes to what it saved.
   const c=o.focus.c==='save'?'where':o.focus.c==='savecode'?'js':o.focus.c;
   const el=c==='where'?row.querySelector('[data-exs="where"]:checked'):extPart(row,c);
   if(!extFocus(el))extFocus(extPart(row,'more'));}
 }
 if(said&&imported)extShowSay();
}
)JS";
}

// What the controls of a row do.
inline const char* script_rows() {
    return R"JS(
function extMore(row,open){
 const b=extPart(row,'more'),name=row.querySelector('strong').textContent;
 row.querySelector('.ext-edit').hidden=!open;
 if(!open&&!row.querySelector('[data-exs-ask]').hidden)extAsk(row,false);
 b.setAttribute('aria-expanded',open?'true':'false');b.textContent=open?'Less':'More';b.setAttribute('aria-label',(open?'Less for ':'More for ')+name);
}
function extAsk(row,on){
 row.querySelector('[data-exs-actions]').hidden=on;row.querySelector('[data-exs-ask]').hidden=!on;
 extFocus(extPart(row,on?'no':'remove'));
}
function extOnly(row){return row.querySelector('[data-exs="where"][value="only"]');}
function extWhere(row){
 const only=extOnly(row),site=extPart(row,'site'),err=row.querySelector('[data-exs-err]');
 row.querySelector('[data-exs-only]').hidden=!only.checked;
 extPart(row,'save').disabled=!(only.checked!==only.defaultChecked||(only.checked&&site.value.trim()!==site.defaultValue.trim()));
 err.hidden=true;err.textContent='';
}
function extSaveWhere(row){
 const e=extById(row.dataset.ext),only=extOnly(row).checked,site=extPart(row,'site'),v=site.value.trim();
 if(!e)return;
 if(only&&!v.split(/[,;\s]+/).some(t=>t&&t!=='*')){const err=row.querySelector('[data-exs-err]');err.hidden=false;err.textContent='Enter at least one website, for example wikipedia.org.';site.focus();return;}
 const u=Object.assign({},e,{global:!only,site_pattern:v||'*'});
 extRemember({k:'save',id:e.id,was:extRunSig(e),want:extRunSig(u)});
 post('ext_save:'+JSON.stringify(u));
}
function extCode(row,draft){
 const box=row.querySelector('[data-exs-code]'),e=extById(row.dataset.ext);if(!e)return;
 if(!box.firstElementChild){box.appendChild(document.getElementById('exs-code').content.cloneNode(true));
  extPart(row,'js').value=extNl(e.js_code);extPart(row,'css').value=extNl(e.css_code);}
 if(draft){extPart(row,'js').value=draft[0];extPart(row,'css').value=draft[1];}
 box.hidden=false;extDirty(row);
}
function extChanged(row){const e=extById(row.dataset.ext);return !!e&&(extPart(row,'js').value!==extNl(e.js_code)||extPart(row,'css').value!==extNl(e.css_code));}
function extDirty(row){
 const d=extChanged(row);extPart(row,'savecode').disabled=!d;
 row.querySelector('[data-exs-unsaved]').textContent=d?'Not saved yet. Changes are lost when you leave this page.':'';
}
function extSaveCode(row){
 const e=extById(row.dataset.ext);if(!e)return;
 const u=Object.assign({},e,{js_code:extPart(row,'js').value,css_code:extPart(row,'css').value});
 extRemember({k:'save',id:e.id,was:extRunSig(e),want:extRunSig(u)});
 post('ext_save:'+JSON.stringify(u));
}
function extCloseCode(row){
 const box=row.querySelector('[data-exs-code]');box.hidden=true;box.textContent='';
 extFocus(extPart(row,'edit'));
}
function extAskDiscard(row,on){
 row.querySelector('[data-exs-codebtns]').hidden=on;row.querySelector('[data-exs-discard]').hidden=!on;
 extFocus(extPart(row,on?'keep':'js'));
}
extSec().addEventListener('click',ev=>{
 const b=ev.target.closest?ev.target.closest('button[data-exs]'):null;if(!b||b.disabled)return;
 const row=b.closest('.ext-item'),id=row?row.dataset.ext:'';
 switch(b.dataset.exs){
  case 'more':extMore(row,b.getAttribute('aria-expanded')!=='true');break;
  case 'save':extSaveWhere(row);break;
  case 'export':exportExtPext(id);break;
  case 'edit':extCode(row,null);extFocus(extPart(row,'js'));break;
  case 'savecode':extSaveCode(row);break;
  case 'closecode':if(extChanged(row))extAskDiscard(row,true);else extCloseCode(row);break;
  case 'discard':extCloseCode(row);break;
  case 'keep':extAskDiscard(row,false);break;
  case 'remove':extAsk(row,true);break;
  case 'no':extAsk(row,false);break;
  case 'yes':extRemember({k:'remove',id:id});post('ext_delete:'+id);break;
  case 'import':document.getElementById('ext-file').click();break;
  case 'export-all':exportAllExtJson();break;
  case 'install':installLocalExt();break;
  case 'export-draft':exportDraftPext();break;
 }
});
extSec().addEventListener('change',ev=>{
 const t=ev.target,k=t.dataset?t.dataset.exs:'',row=t.closest('.ext-item');
 if(k==='toggle'||k==='pwm'){
  row.querySelector('[data-exs-word]').textContent=t.checked?'On':'Off';
  extRemember(null);
  if(k==='pwm')post('pwm_toggle');else post('ext_toggle:'+row.dataset.ext);
 }else if(k==='where')extWhere(row);
 else if(k==='file')importExtPextFile(t);
});
extSec().addEventListener('input',ev=>{
 const k=ev.target.dataset?ev.target.dataset.exs:'',row=ev.target.closest('.ext-item');
 if(k==='site')extWhere(row);else if(k==='js'||k==='css')extDirty(row);
});
// Enter in the websites field saves; Esc answers an open question with "no", else closes "More".
extSec().addEventListener('keydown',ev=>{
 const row=ev.target.closest?ev.target.closest('.ext-item'):null;if(!row)return;
 if(ev.key==='Enter'&&ev.target.dataset.exs==='site'){ev.preventDefault();if(!extPart(row,'save').disabled)extSaveWhere(row);return;}
 if(ev.key!=='Escape'||!ev.target.closest('.ext-edit'))return;
 ev.preventDefault();
 const ask=row.querySelector('[data-exs-ask]'),discard=row.querySelector('[data-exs-discard]');
 if(!ask.hidden)extAsk(row,false);
 else if(discard&&!discard.hidden)extAskDiscard(row,false);
 else{extMore(row,false);extFocus(extPart(row,'more'));}
});
document.addEventListener('DOMContentLoaded',extRestore);
)JS";
}

// ==================== THE SECTION ====================
// `open_tag` is the page's <section> start tag; `builtin_passwords` is true on platforms with a password vault.
inline std::string section_html(const UserConfig& cfg, const ExtensionsManager& exts, bool builtin_passwords, const std::string& open_tag) {
    const bool light = cfg.palette().is_light;
    const auto& all = exts.all();
    auto title = [](const char* icon, const std::string& text) {
        return "<h2 class=\"h-ico\">" + art::icon(icon) + "<span>" + text + "</span></h2>";
    };
    const char* market_words = "extensions themes market store more get add-on chrome firefox";
    std::ostringstream o;
    o << open_tag << style() << "<div class=\"card\" id=\"ext-list\" data-keywords=\"extensions extension add-on addon plugin installed pext";
    if (builtin_passwords) o << " password manager";
    for (const auto& e : all) o << " " << extra_html_escape(e.name.empty() ? e.id : e.name);
    if (all.empty()) o << " " << market_words;  // the market card is left out then
    o << "\">" << title("power", "Installed extensions (" + std::to_string(all.size() + (builtin_passwords ? 1 : 0)) + ")")
      << "<p id=\"ext-say\" class=\"muted\" role=\"status\" aria-live=\"polite\" hidden></p>";
    if (builtin_passwords) o << builtin_row_html(cfg.password_manager_enabled);
    for (const auto& e : all) o << row_html(e);
    if (all.empty()) {
        o << "<div class=\"empty\">" << art::img("empty/extensions", light, 220, 132) << "<p class=\"empty-title\">No extensions yet</p>"
          << "<p class=\"muted\">Extensions add useful tools to websites. Extensions for Chrome and Firefox do not run in PEROW.</p>"
          << "<a class=\"btn btn-primary\" data-exs=\"market\" href=\"perow://market/\">Open the market</a></div>";
    }
    o << "</div>";
    if (!all.empty()) {
        o << "<div class=\"card\" id=\"ext-more\" data-keywords=\"" << market_words << "\">" << title("cloud", "Get more extensions")
          << "<p class=\"muted\">Extensions and themes made by others. Extensions for Chrome and Firefox do not run in PEROW.</p>"
          << "<a class=\"btn\" data-exs=\"market\" href=\"perow://market/\">Open the market</a></div>";
    }
    o << developer_html(cfg, exts) << code_template()
      << "<script>const EXT_LIST=" << exts.export_all_json() << ";const EXT_MAX=" << kMaxPextBytes << ";"
      << script_files() << script_memory() << script_rows() << "</script></section>";
    return o.str();
}

}  // namespace horeyeus::extensions_section
