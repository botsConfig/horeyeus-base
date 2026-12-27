// Several pages at start-up: the saved list (config.ini key startup_pages, one address per line), what may stand in it,
// and the card "When PEROW starts" on Settings > General. Pure C++, header-only, no files and no windows.
#pragma once

#include "config.hpp"
#include "start_tiles.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::startup_pages {

inline constexpr std::size_t kMax = 10;

// Only Linux opens several pages. The other systems keep the single address field.
#if defined(__linux__) && !defined(__APPLE__)
inline constexpr bool kSeveral = true;
#else
inline constexpr bool kSeveral = false;
#endif

namespace detail {

inline std::string trim(const std::string& s) {
    const std::size_t a = s.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n\f\v") - a + 1);
}

inline std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        out.push_back(text.substr(pos, end - pos));
        pos = end + 1;
    }
    return out;
}

// Adds url unless the same address (scheme and host in any case, no path = "/") is listed already.
inline bool add_once(std::vector<std::string>& list, const std::string& url) {
    const std::string key = start_tiles::address_key(url);
    for (const auto& have : list)
        if (start_tiles::address_key(have) == key) return false;
    list.push_back(url);
    return true;
}

inline std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else out.push_back(c);
    }
    return out;
}

}  // namespace detail

// The address as it is saved, from what was typed; "" when it cannot be used. http and https by the rules of a start
// page tile ("example.org" becomes "https://example.org"), perow:// by the rules of the old start-up address. No
// user name or password, no spaces, nothing of any other kind. The page script below repeats these rules.
inline std::string clean(const std::string& typed) {
    const std::string t = migrate_legacy_scheme(detail::trim(typed));
    if (t.rfind("perow://", 0) != 0) return start_tiles::clean_url(t);
    if (!UserConfig::valid_startup_url(t)) return {};
    const std::size_t host = t.find("://") + 3;
    if (t.substr(host, t.find_first_of("/?#", host) - host).find('@') != std::string::npos) return {};
    return t;
}

// The saved text as a list: lines that do not pass clean and repeats are left out, at most kMax remain.
inline std::vector<std::string> parse(const std::string& text) {
    std::vector<std::string> out;
    for (const auto& line : detail::lines(text)) {
        if (out.size() >= kMax) break;
        const std::string url = clean(line);
        if (!url.empty()) detail::add_once(out, url);
    }
    return out;
}

inline std::string serialize(const std::vector<std::string>& list) {
    std::string joined;
    for (const auto& url : list) joined += url + "\n";
    std::string out;
    for (const auto& url : parse(joined)) out += (out.empty() ? "" : "\n") + url;
    return out;
}

// The list sent by the settings page. False, and out unchanged, when one entry cannot be used; empty lines are skipped.
inline bool read_list(const std::string& text, std::string& out) {
    std::vector<std::string> list;
    for (const auto& line : detail::lines(text)) {
        if (detail::trim(line).empty()) continue;
        const std::string url = clean(line);
        if (url.empty()) return false;
        list.push_back(url);
    }
    out = serialize(list);
    return true;
}

// What opens at start-up: the list, else the single address an older version saved, else nothing (the home page).
inline std::vector<std::string> effective(const std::string& startup_pages, const std::string& startup_url) {
    std::vector<std::string> out = parse(startup_pages);
    if (out.empty() && UserConfig::valid_startup_url(startup_url)) out.push_back(startup_url);
    return out;
}

// Saves a list from serialize or read_list. An older version reads startup_url only, so it gets the first page.
template <class Config>
void store(Config& cfg, const std::string& list) {
    cfg.startup_pages = list;
    const std::vector<std::string> pages = parse(list);
    cfg.startup_url = !pages.empty() && UserConfig::valid_startup_url(pages.front()) ? pages.front() : std::string();
}

// ==================== THE PAGES OPEN NOW ====================
struct OpenTab {
    std::string url;
    bool is_private = false;  // isolated, Tor or Driftline
    bool is_self = false;     // the settings tab that asked
};

struct FromTabs {
    std::vector<std::string> urls;  // the first kMax, in tab order
    std::size_t candidates = 0;     // different addresses that could have been saved
};

inline FromTabs from_open_tabs(const std::vector<OpenTab>& tabs, bool tor_whole_browser) {
    std::vector<std::string> all;
    for (const auto& tab : tabs) {
        if (tor_whole_browser || tab.is_private || tab.is_self || tab.url.rfind("perow://act/", 0) == 0) continue;
        const std::string url = clean(tab.url);
        if (!url.empty()) detail::add_once(all, url);
    }
    FromTabs out;
    out.candidates = all.size();
    if (all.size() > kMax) all.resize(kMax);
    out.urls = all;
    return out;
}

inline std::string result_text(std::size_t saved, std::size_t candidates) {
    if (saved == 0) return "There are no pages to save";
    if (candidates > saved) return "Saved " + std::to_string(saved) + " of " + std::to_string(candidates) + " pages";
    return "Saved " + std::to_string(saved) + (saved == 1 ? " page" : " pages");
}

// ==================== THE SETTINGS CARD ====================
namespace detail {

inline std::string address_line(const std::string& url, std::size_t number) {
    const std::string n = std::to_string(number);
    return "<div data-su><div style=\"display:flex;gap:8px;align-items:center;margin-bottom:8px\">"
           "<input type=\"url\" spellcheck=\"false\" autocomplete=\"off\" maxlength=\"2000\" placeholder=\"https://example.com/\" "
           "aria-label=\"Address of page " + n + "\"" + (url.empty() ? std::string() : " value=\"" + escape(url) + "\"") + ">"
           "<button type=\"button\" class=\"btn btn-ghost btn-sm\" aria-label=\"Remove page " + n + "\">Remove</button></div>"
           "<p role=\"alert\" style=\"margin:0 0 8px;font-size:13px;color:var(--danger)\" hidden></p></div>";
}

// post() and the settings switch come from the settings page. suClean gives "" for an empty field, null for an address
// that cannot be used, else the address as clean() saves it. "startup-from-tabs" is kept in a constant because the
// page-message scan reads only letters and underscores in a quoted name.
inline const char* card_script() {
    return R"JS(<script>(function(){
const card=document.getElementById('startup'),list=document.getElementById('su-list'),empty=document.getElementById('su-empty'),
 add=document.getElementById('su-add'),msg=document.getElementById('su-msg'),when=document.getElementById('su-when'),
 tpl=document.getElementById('su-new'),MAX=10,SU_TABS_MSG='startup-from-tabs',FULL='You can open up to 10 pages.';
const lines=()=>Array.from(list.querySelectorAll('[data-su]'));
function suDomain(h){if(!h||h.length>253||h.indexOf('.')<0||h.endsWith('.'))return false;
 return h.split('.').every(l=>l.length>0&&l.length<=63&&/^[a-z0-9-]+$/.test(l)&&!l.startsWith('-')&&!l.endsWith('-'));}
function suV4(h){const p=h.split('.');return p.length===4&&p.every(o=>/^[0-9]{1,3}$/.test(o)&&Number(o)<=255);}
function suV6(h){if(h.length<4||h[0]!=='['||h[h.length-1]!==']')return false;const a=h.slice(1,-1),c=a.indexOf('::');
 if(a.indexOf(':::')>=0||(c>=0&&a.indexOf('::',c+2)>=0))return false;
 if(c<0&&(a.startsWith(':')||a.endsWith(':')))return false;
 const g=a.split(':');let n=0;
 for(let i=0;i<g.length;i++){const x=g[i];if(!x)continue;
  if(x.indexOf('.')>=0){if(i!==g.length-1||!suV4(x)||x.split('.').some(o=>o.length>1&&o[0]==='0'))return false;n+=2;break;}
  if(!/^[0-9a-fA-F]{1,4}$/.test(x))return false;n++;}
 return c<0?n===8:n<8;}
function suWeb(u){const m=/^https?:\/\/(\[[0-9a-fA-F:.]+\]|[A-Za-z0-9.-]+)(?::([0-9]{1,5}))?([^ \t\r\n\f\v\\]*)$/i.exec(u);
 if(!m)return false;const h=m[1].toLowerCase();if(m[2]!==undefined&&(Number(m[2])<1||Number(m[2])>65535))return false;
 if(h[0]==='['?!suV6(h):h!=='localhost'&&h!=='127.0.0.1'&&!suDomain(h))return false;
 return !m[3]||'/?#'.indexOf(m[3][0])>=0;}
function suTypo(t){for(const p of ['http//','https//','http:/','https:/','http:','https:']){
 if(!t.toLowerCase().startsWith(p))continue;const rest=t.slice(p.length);if(!/^[A-Za-z0-9\[]/.test(rest))continue;
 let a=rest.split(/[\/?#]/)[0];const c=a.lastIndexOf(':');if(c>=0&&a[0]!=='[')a=a.slice(0,c);const h=a.toLowerCase();
 if(h==='localhost'||suDomain(h)||suV6(h))return (p.startsWith('https')?'https://':'http://')+rest;}
 return '';}
function suSchemeless(t){if(t[0]==='?'||t[0]==='/')return '';const fixed=suTypo(t);if(fixed)return fixed;
 let h=t.toLowerCase().split(/[\/?#]/)[0];const c=h.lastIndexOf(':');
 if(c>=0&&!(h[0]==='['&&h.indexOf(']')>=0&&c<h.indexOf(']'))){const p=h.slice(c+1);
  if(!/^[0-9]{1,5}$/.test(p)||Number(p)<1||Number(p)>65535)return '';h=h.slice(0,c);}
 const local=h==='localhost'||h==='[::1]'||h==='127.0.0.1',v4=suV4(h),num=/^[0-9.]+$/.test(h);
 if(!(local||(suDomain(h)&&(!num||v4))||suV6(h)))return '';
 return (local||v4||/.\.(local|localhost|lan)$/.test(h)?'http://':'https://')+t;}
function suClean(v){let t=v.replace(/^[ \t\r\n\f\v]+|[ \t\r\n\f\v]+$/g,'');if(!t)return '';
 const size=s=>new TextEncoder().encode(s).length;
 if(size(t)>2000||/[\x00-\x20\x7f<>"\\]/.test(t))return null;
 t=t.replace(/^(horeyeus|prowseir):\/\//i,'perow://');
 if(t.startsWith('perow://')){const rest=t.slice(8);
  return rest&&/^[\x21-\x7e]+$/.test(rest)&&rest.indexOf("'")<0&&rest.split(/[\/?#]/)[0].indexOf('@')<0?t:null;}
 t=t.replace(/'/g,'%27');
 const s=t.indexOf('://'),d=t.search(/[\/?#]/),u=s>=0&&d>=s?t:suSchemeless(t);
 return u&&size(u)<=2000&&suWeb(u)?u:null;}
function suKey(u){const s=u.indexOf('://'),m=u.slice(s+3).search(/[\/?#]/),e=m<0?u.length:s+3+m;
 return u.slice(0,e).toLowerCase()+(u[e]==='/'?'':'/')+u.slice(e);}
function renumber(){const all=lines();
 all.forEach((l,i)=>{l.querySelector('input').setAttribute('aria-label','Address of page '+(i+1));
  l.querySelector('button').setAttribute('aria-label','Remove page '+(i+1));});
 empty.hidden=all.length>0;add.disabled=all.length>=MAX;}
function fine(l){const i=l.querySelector('input'),p=l.querySelector('p');i.removeAttribute('aria-invalid');p.textContent='';p.hidden=true;}
function save(){const seen=new Set(),out=[];let bad=null;
 for(const l of lines()){const i=l.querySelector('input'),u=suClean(i.value);fine(l);
  if(u===null){const p=l.querySelector('p');i.setAttribute('aria-invalid','true');p.textContent='That address cannot be used';p.hidden=false;bad=bad||i;continue;}
  if(u&&!seen.has(suKey(u))){seen.add(suKey(u));out.push(u);}}
 if(bad){msg.textContent='';bad.focus();return;}
 post('cfg_startup_pages:'+out.join('\n'));
 msg.textContent=out.length?'Saved '+out.length+(out.length===1?' page':' pages'):'Saved. PEROW starts with your home page.';}
add.addEventListener('click',()=>{if(lines().length>=MAX)return;list.insertBefore(tpl.content.cloneNode(true),empty);renumber();
 const all=lines();all[all.length-1].querySelector('input').focus();msg.textContent=all.length>=MAX?FULL:'';});
document.getElementById('su-now').addEventListener('click',()=>post(SU_TABS_MSG));
document.getElementById('su-save').addEventListener('click',save);
list.addEventListener('click',e=>{const b=e.target.closest('[data-su] button');if(!b)return;const l=b.closest('[data-su]'),at=lines().indexOf(l);
 l.remove();renumber();msg.textContent='Not saved yet.';const all=lines(),next=all[at]||all[at-1];(next?next.querySelector('button'):add).focus();});
list.addEventListener('input',e=>{const l=e.target.closest('[data-su]');if(l)fine(l);});
list.addEventListener('keydown',e=>{if(e.key==='Enter'&&e.target.tagName==='INPUT'){e.preventDefault();save();}});
card.addEventListener('change',e=>{if(e.target.matches('input[data-post=cfg_restore_tabs]'))when.hidden=!e.target.checked;});
})();</script>)JS";
}

}  // namespace detail

// The card on Settings > General. The page builder passes its heading and its row and switch makers (settings_row,
// settings_switch), so the card looks like every other one. several = false: the single address field.
template <class Config, class Row, class Switch>
std::string card_html(const Config& cfg, const std::string& heading, Row row, Switch toggle, bool several = kSeveral) {
    std::string o = "<div class=\"card\" id=\"startup\" data-keywords=\"startup start up launch open pages reopen restore tabs\">" + heading;
    o += row("Reopen tabs from last time", "Opens the tabs you had when you closed PEROW. Isolated and Tor tabs are never reopened.",
             "restore reopen session tabs startup continue last time",
             toggle("cfg_restore_tabs", cfg.restore_tabs, "Reopen tabs from last time"));
    if (!several) {
        o += row("Open a specific page at start-up", "Leave empty for the usual start. Only http, https and perow:// addresses work.",
                 "startup start up launch open page specific address url",
                 "<input id=\"cfg-startup\" class=\"ctl-wide\" type=\"url\" spellcheck=\"false\" placeholder=\"https://example.com/\" value=\"" +
                     detail::escape(UserConfig::valid_startup_url(cfg.startup_url) ? cfg.startup_url : std::string()) +
                     "\" aria-label=\"Start-up page address\">"
                     "<button type=\"button\" class=\"btn\" onclick=\"post('cfg_startup_url:'+document.getElementById('cfg-startup').value.trim());flashSaved()\">Save</button>");
        return o + "</div>";
    }
    const std::vector<std::string> pages = effective(cfg.startup_pages, cfg.startup_url);
    const bool full = pages.size() >= kMax;
    o += "<div class=\"row art-row\" data-keywords=\"startup start up launch open pages specific address url mail calendar news\">"
         "<div><span class=\"row-title\">Open these pages</span><span class=\"row-desc\">Each page opens in its own tab, the first one in front.</span>"
         "<span class=\"row-desc\" id=\"su-when\"" + std::string(cfg.restore_tabs ? "" : " hidden") +
         ">Used only when there are no tabs to reopen.</span></div>"
         "<div id=\"su-list\" style=\"flex:1 1 100%\">";
    for (std::size_t i = 0; i < pages.size(); ++i) o += detail::address_line(pages[i], i + 1);
    o += "<p class=\"muted\" id=\"su-empty\" style=\"margin:0 0 8px\"" + std::string(pages.empty() ? "" : " hidden") +
         ">PEROW starts with your home page.</p>"
         "<template id=\"su-new\">" + detail::address_line(std::string(), 1) + "</template>"
         "<div class=\"btn-row\"><button type=\"button\" class=\"btn\" id=\"su-add\"" + std::string(full ? " disabled" : "") + ">Add a page</button>"
         "<button type=\"button\" class=\"btn\" id=\"su-now\">Use the pages open now</button>"
         "<button type=\"button\" class=\"btn btn-primary\" id=\"su-save\">Save</button>"
         "<span class=\"muted\" id=\"su-msg\" role=\"status\" aria-live=\"polite\" style=\"align-self:center\">" +
         std::string(full ? "You can open up to 10 pages." : "") + "</span></div></div></div>";
    return o + detail::card_script() + "</div>";
}

}  // namespace horeyeus::startup_pages
