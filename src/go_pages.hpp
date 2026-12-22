#pragma once

#include "go_wasm_exec.hpp"

#include <cctype>
#include <string>

// go://host/path runs a whole page written in Go and compiled to WebAssembly: the browser supplies
// the HTML shell and Go's wasm_exec.js, the site serves only the .wasm file.
namespace horeyeus {

// ==================== GO URLS ====================
inline bool is_go_url(const std::string& url) {
    return url.size() >= 5 && std::tolower(static_cast<unsigned char>(url[0])) == 'g' &&
           std::tolower(static_cast<unsigned char>(url[1])) == 'o' && url.compare(2, 3, "://") == 0;
}

// Where the .wasm of a go:// page is fetched from: https, or http on this machine. "" if invalid.
inline std::string go_target_url(const std::string& url) {
    if (!is_go_url(url) || url.find_first_of(" \t\r\n\f\v<>\"'\\") != std::string::npos) return {};
    const std::string rest = url.substr(5);
    const std::string authority = rest.substr(0, rest.find_first_of("/?#"));
    if (authority.find('@') != std::string::npos) return {};
    std::string host = authority;
    if (!host.empty() && host.front() == '[') {
        const auto close = host.find(']');
        if (close == std::string::npos || (close + 1 < host.size() && host[close + 1] != ':')) return {};
        host.resize(close + 1);
    } else {
        host = host.substr(0, host.find(':'));
    }
    if (host.empty()) return {};
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool local = host == "localhost" || host == "127.0.0.1" || host == "[::1]";
    return (local ? "http://" : "https://") + rest;
}

// Lower-case scheme://host[:port] of a go:// target, as a browser writes it in the Origin header.
inline std::string go_origin(const std::string& url) {
    std::string target = go_target_url(url);
    if (target.empty()) return {};
    const auto start = target.find("://") + 3;
    target = target.substr(0, target.find_first_of("/?#", start));
    for (char& c : target) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string standard = target.rfind("https://", 0) == 0 ? ":443" : ":80";
    if (target.size() > standard.size() && target.compare(target.size() - standard.size(), standard.size(), standard) == 0)
        target.resize(target.size() - standard.size());
    return target;
}

// ==================== GOUDP URLS ====================
inline bool is_goudp_url(const std::string& url) {
    return url.size() >= 8 && std::tolower(static_cast<unsigned char>(url[0])) == 'g' &&
           std::tolower(static_cast<unsigned char>(url[1])) == 'o' && std::tolower(static_cast<unsigned char>(url[2])) == 'u' &&
           std::tolower(static_cast<unsigned char>(url[3])) == 'd' && std::tolower(static_cast<unsigned char>(url[4])) == 'p' &&
           url.compare(5, 3, "://") == 0;
}

// "#dm=<chat name>" after a goudp:// address asks the app to open a direct chat with that user.
inline bool is_goudp_chat_name(const std::string& n) {
    if (n.empty() || n.size() > 32) return false;
    for (unsigned char c : n)
        if (!(std::islower(c) || std::isdigit(c) || c == '_' || c == '.' || c == '-')) return false;
    return true;
}

// The address without "#dm=..." (what the helper connects to).
inline std::string goudp_base(const std::string& url) { return url.substr(0, url.find('#')); }

// The chat name in "#dm=<name>", "" if there is none.
inline std::string goudp_dm(const std::string& url) {
    const auto hash = url.find('#');
    if (hash == std::string::npos || url.compare(hash, 4, "#dm=") != 0) return {};
    const std::string n = url.substr(hash + 4);
    return is_goudp_chat_name(n) ? n : std::string();
}

// goudp://host:port/<fingerprint>, optionally followed by "#dm=<chat name>", nothing else. The helper
// checks the fingerprint itself.
inline bool is_valid_goudp_url(const std::string& full) {
    const auto hash = full.find('#');
    if (hash != std::string::npos && goudp_dm(full).empty()) return false;
    const std::string url = goudp_base(full);
    if (!is_goudp_url(url) || url.size() > 512) return false;
    const auto slash = url.find('/', 8);
    if (slash == std::string::npos || slash + 1 >= url.size()) return false;
    const std::string authority = url.substr(8, slash - 8), print = url.substr(slash + 1);
    const auto colon = authority.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= authority.size() || authority.size() - colon > 6) return false;
    for (size_t i = colon + 1; i < authority.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(authority[i]))) return false;
    for (size_t i = 0; i < colon; ++i) {
        const auto c = static_cast<unsigned char>(authority[i]);
        if (!std::isalnum(c) && c != '.' && c != '-' && c != '[' && c != ']' && c != ':') return false;
    }
    for (unsigned char c : print)
        if (!std::isalnum(c) && c != '-' && c != '_') return false;
    return true;
}

// ==================== GO PAGE DISPATCH SCRIPT ====================
// Picks what a go:// page is by its Content-Type. Runs before anything the server sent does.
inline constexpr const char* kGoDispatchJs = R"GOJS(
(async()=>{
const base=document.baseURI, here=new URL(base);
const leave=()=>location.replace(base.split('#')[0]);
const fail=e=>{document.body.textContent='Go page failed to load: '+e};
let r;
try{r=await fetch(base,{mode:'same-origin'})}catch(e){leave();return}
const local=['localhost','127.0.0.1','[::1]'].includes(here.hostname);
const type=(r.headers.get('Content-Type')||'').split(';')[0].trim().toLowerCase();
if((!local&&r.headers.get('Horeyeus-Go')!=='1')||!['application/wasm','text/x-go','text/html'].includes(type)){leave();return}
try{
 if(type==='application/wasm'){
  const go=new Go(), m=await WebAssembly.instantiateStreaming(r,go.importObject);
  go.run(m.instance);return;
 }
 const runtime=async()=>{
  let w;
  try{w=await fetch('horeyeus-go://runtime/goruntime.wasm')}catch(e){throw 'the Go runtime is not installed (make go-runtime)'}
  const go=new Go(), m=await WebAssembly.instantiate(await w.arrayBuffer(),go.importObject);
  return ()=>go.run(m.instance);
 };
 const text=await r.text();
 if(type==='text/x-go'){
  const start=await runtime();
  document.body.textContent='';
  window.horeyeusGoScripts=[{name:here.pathname,code:text}];
  start();return;
 }
 const page=new DOMParser().parseFromString(text,'text/html'), scripts=[];
 for(const s of page.querySelectorAll('script[type="text/go"]')){
  const src=s.getAttribute('src');
  if(src===null){scripts.push({name:'script '+(scripts.length+1),code:s.textContent});continue}
  const at=new URL(src,r.url);
  if(at.origin!==here.origin)throw 'text/go source from another origin: '+src;
  const f=await fetch(at,{mode:'same-origin'});
  if(!f.ok)throw src+': HTTP '+f.status;
  scripts.push({name:src,code:await f.text()});
 }
 const start=scripts.length?await runtime():null;
 // No JavaScript of the page may run: neither script elements nor on... attributes nor javascript: links.
 const policy=document.createElement('meta');
 policy.httpEquiv='Content-Security-Policy';
 policy.content="script-src 'wasm-unsafe-eval'; object-src 'none'; frame-src 'none'";
 document.head.appendChild(policy);
 page.querySelectorAll('script').forEach(s=>s.remove());
 if(r.redirected&&!page.querySelector('base')){const b=page.createElement('base');b.href=r.url;page.head.prepend(b)}
 for(const a of page.documentElement.attributes)document.documentElement.setAttribute(a.name,a.value);
 document.documentElement.replaceChild(document.adoptNode(page.head),document.head);
 document.documentElement.replaceChild(document.adoptNode(page.body),document.body);
 if(start){window.horeyeusGoScripts=scripts;start()}
}catch(e){fail(e)}
})();
)GOJS";

inline std::string go_shell_html() {
    return std::string("<!doctype html><html><head><meta charset=\"utf-8\">"
                       "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"></head><body>"
                       "<noscript>Turn off the JavaScript blocker to run Go pages.</noscript><script>\n") +
           kGoWasmExecJs + kGoDispatchJs + "</script></body></html>";
}

// ==================== GOUDP PAGE SCRIPT ====================
// The goudp:// app gets identity, stored data and messages from the native helper, and no network:
// the policy forbids every request, and the browser refuses navigations the page starts.
inline constexpr const char* kGoUdpJs = R"GOJS(
(()=>{
// WebKit (Linux, macOS): a dedicated message handler. WebView2 (Windows): the one web message channel,
// with a "goudp " prefix, and helper lines come back as "KIND value" messages.
// Android app: an injected HoreyeusAndroid object; helper lines come back through horeyeusUDPFeed.
const W=window.chrome&&window.chrome.webview, A=window.HoreyeusAndroid;
const post=W?s=>W.postMessage('goudp '+s):A?s=>A.postMessage(String(s)):s=>window.webkit.messageHandlers.horeyeusgoudp.postMessage(s);
let onmessage=null,onstate=null,missed=null,app=null,connected=false,started=false;
const queue=[];
const drain=()=>{while(onmessage&&queue.length){try{onmessage(queue.shift())}catch(e){console.error(e)}}};
window.horeyeusUDP={identity:'',data:'',openChat:'',ondgram:null,
 send:b=>post('send '+b), save:b=>post('save '+b), dgram:b=>post('dgram '+b),
 get onmessage(){return onmessage}, set onmessage(f){onmessage=f;setTimeout(drain,0)},
 get onstate(){return onstate}, set onstate(f){onstate=f;setTimeout(()=>{if(onstate&&missed!==null){onstate(missed);missed=null}},0)}};
const say=t=>{
 if(!started){document.body.textContent=t;return}
 const d=document.createElement('div');d.textContent=t;
 d.style.cssText='position:fixed;left:0;right:0;bottom:0;padding:8px;background:#b00020;color:#fff';
 document.body.appendChild(d);
};
const start=async()=>{
 if(started||!app||!connected)return;
 started=true;document.body.textContent='';
 try{const go=new Go(),m=await WebAssembly.instantiate(app,go.importObject);app=null;go.run(m.instance)}
 catch(e){say('The app failed to start: '+e)}
};
window.horeyeusUDPFeed=(kind,value)=>{
 if(kind==='OPEN'){if(!started&&/^[a-z0-9_.-]{1,32}$/.test(value))window.horeyeusUDP.openChat=value;return}
 if(kind==='ID')window.horeyeusUDP.identity=value;
 else if(kind==='DATA')window.horeyeusUDP.data=value;
 else if(kind==='APP'){const s=atob(value);app=new Uint8Array(s.length);for(let i=0;i<s.length;i++)app[i]=s.charCodeAt(i);start()}
 else if(kind==='STATE'){
  // The app starts connected: it is only told about changes after that.
  if(!started){if(value==='connected'){connected=true;start()}else say('Connecting... '+value)}
  else if(onstate)onstate(value);
  else missed=value;
 }
 else if(kind==='MSG'){queue.push(value);drain()}
 else if(kind==='DGRAM'){const f=window.horeyeusUDP.ondgram;if(f){try{f(value)}catch(e){}}}
 else if(kind==='ERR')say(value);
};
if(W)W.addEventListener('message',e=>{const d=String(e.data),i=d.indexOf(' ');window.horeyeusUDPFeed(i<0?d:d.slice(0,i),i<0?'':d.slice(i+1))});
post('ready');
})();
)GOJS";

inline std::string go_udp_shell_html() {
    return std::string("<!doctype html><html><head><meta charset=\"utf-8\">"
                       "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
                       "script-src 'unsafe-inline' 'wasm-unsafe-eval'; style-src 'unsafe-inline'; img-src data: blob:; "
                       "form-action 'none'; base-uri 'none'\">"
                       "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                       "<style>html,body{margin:0;padding:0;width:100%;height:100%}</style></head><body>"
                       "<noscript>Turn off the JavaScript blocker to run Go apps.</noscript><script>\n") +
           kGoWasmExecJs + kGoUdpJs + "</script></body></html>";
}

// For a Tor tab: the helper speaks UDP directly, so it is never started.
inline std::string go_udp_blocked_html() {
    return "<!doctype html><html><head><meta charset=\"utf-8\"><title>Blocked</title></head>"
           "<body style=\"background:#111;color:#eee;font-family:monospace;padding:36px\">"
           "<h1>BLOCKED: goudp:// cannot use Tor</h1><p>goudp:// talks UDP directly to the server, which Tor cannot carry. "
           "Nothing was started and nothing was sent.</p><p>Open the address in a normal tab to use it.</p></body></html>";
}

} // namespace horeyeus
