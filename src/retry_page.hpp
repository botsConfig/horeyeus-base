#pragma once
// The load error page tries again by itself. Pure text: the seconds between tries, which causes retry, the offline
// wording and the page script. A try asks the same site for /favicon.ico only; the page itself is loaded once, after
// an answer. Used by build_load_error_page_html (builtin_extra_pages.hpp).
#include "page_art.hpp"

#include <string>
#include <vector>

namespace horeyeus {

inline std::string extra_json_string(const std::string& s);  // defined in builtin_extra_pages.hpp

namespace retry_page {

constexpr int kGiveUpSeconds = 30 * 60;

// Seconds before each try: 5, 10, 20, 40, then every 60 for as long as they fit into 30 minutes. One entry per try.
inline std::vector<int> waits() {
    std::vector<int> w{5, 10, 20, 40};
    for (int total = 75; total + 60 <= kGiveUpSeconds; total += 60) w.push_back(60);
    return w;
}

// What a try asks for: /favicon.ico on the same scheme, host and port. Nothing else of the address (user name, path,
// query) is in it. "" unless `url` is an http(s) address with a host.
inline std::string probe_url(const std::string& url) {
    const size_t start = url.rfind("http://", 0) == 0 ? 7 : url.rfind("https://", 0) == 0 ? 8 : 0;
    if (start == 0) return "";
    const size_t end = url.find_first_of("/?#\\", start);
    std::string host = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    const size_t at = host.rfind('@');
    if (at != std::string::npos) host.erase(0, at + 1);
    if (host.empty() || host[0] == ':') return "";
    return url.substr(0, start) + host + "/favicon.ico";
}

// Whether the page tries by itself on a timer. The other causes only react to the system losing the network.
inline bool may_retry(const std::string& cause, const std::string& url) {
    return (cause == "offline" || cause == "refused") && !probe_url(url).empty();
}

// Heading, text and hint of the offline case, hidden until the script needs them (no network, whatever the engine said).
// It stands in front of what the page says at first: the script shows the one or the other, up to the address.
inline std::string offline_block_html(bool is_light) {
    return "<div id=\"err-offline\" style=\"display:contents\" hidden>" + art::img("error/offline", is_light, 280, 168) +
           "<h1>You appear to be offline</h1><p>PEROW could not reach the internet.</p>"
           "<p class=\"hint\">Check your internet connection or Wi-Fi. The page comes back by itself.</p></div>";
}

// The line under the buttons: what happens, the time to the next try and "Stop". Hidden until the script runs.
// Only the first part is announced to screen readers; the seconds stand outside of it.
inline std::string line_html() {
    return "<style>.err-wait{display:flex;flex-wrap:wrap;align-items:center;justify-content:center;gap:var(--s2);min-height:32px}"
           ".err-wait p{font-variant-numeric:tabular-nums}</style>"
           "<div class=\"err-wait\" id=\"err-wait\" hidden>"
           "<p class=\"muted\"><span id=\"err-wait-t\" role=\"status\">PEROW tries again by itself.</span> <span id=\"err-wait-n\"></span></p>"
           "<button type=\"button\" class=\"btn btn-ghost btn-sm\" id=\"err-stop\">Stop</button></div>";
}

// The page script; "" for an address that is not http(s). Goes after the elements it uses (err-offline, err-wait,
// err-retry). The search offer is the paragraph that follows the line, when there is one; its id is not
// named here, so a page without the offer does not hold it anywhere.
// The error page has no history entry of its own, so the page is loaded with location.assign: Back then leads to the
// page before it. location.replace would overwrite that page. An address with a #fragment would only move inside the
// error page, so it first gets an entry of its own, which the load then replaces.
// If the load fails after the site answered, the next error page takes over the count of tries and the 30 minutes
// (one sessionStorage entry, read once), so the two can never go round without end.
// A port that shows the page without the site's origin (Windows) cannot ask the site first: there the page is only
// loaded when the system reports the network back, once per report, and nothing is tried on a timer.
inline std::string script(const std::string& cause, const std::string& url) {
    const std::string probe = probe_url(url);
    if (probe.empty()) return "";
    std::string list;
    for (int s : waits()) list += (list.empty() ? "" : ",") + std::to_string(s);
    return "<script>(function(){var url=" + extra_json_string(url) + ",probe=" + extra_json_string(probe) +
           ",timed=" + (may_retry(cause, url) ? "true" : "false") + ",waits=[" + list + "],limit=" +
           std::to_string(kGiveUpSeconds * 1000) + ";" + R"JS(
function $(i){return document.getElementById(i);}
var line=$('err-wait'),say=$('err-wait-t'),num=$('err-wait-n'),stop=$('err-stop'),off=$('err-offline'),said=[],next=line.nextElementSibling,search=next&&next.tagName==='P'?next:null;
for(var el=off&&off.nextElementSibling;el&&el.className!=='url';el=el.nextElementSibling)said.push(el);
var end=Date.now()+limit,tries=0,due=0,timer=0,busy=false,again=false,done=false,active=timed,ctl=null;
var BY_ITSELF='PEROW tries again by itself.',NO_NET='PEROW tries again as soon as the network is back.',OVER='Not trying any more.';
var retry=$('err-retry'),KEY='perow-retry',prior=null,own=location.origin===new URL(probe).origin;
try{prior=JSON.parse(sessionStorage.getItem(KEY));sessionStorage.removeItem(KEY);}catch(e){}
if(prior&&prior.u===url&&Date.now()-prior.at<120000){tries=prior.n|0;end=Math.min(end,prior.e);}
function load(){if(!own||url.indexOf('#')<0){location.assign(url);return;}history.pushState(null,'','/perow-retry');location.replace(url);}
function put(a,b,button){line.hidden=false;if(say.textContent!==a)say.textContent=a;num.textContent=b;stop.hidden=!button;}
function face(lost){if(!off)return;off.hidden=!lost;said.forEach(function(e){e.hidden=lost;});if(search)search.hidden=lost;}
function idle(){clearTimeout(timer);timer=setTimeout(over,Math.max(0,end-Date.now()));}
function over(){done=true;clearTimeout(timer);if(ctl)ctl.abort();if(active)put(OVER,'',false);}
function lost(){face(true);if(done){put(OVER,'',false);return;}active=true;put(NO_NET,'',true);if(!busy)idle();}
function wait(){if(tries>=waits.length){over();return;}due=Date.now()+waits[tries]*1000;tick();}
function tick(){
clearTimeout(timer);if(done||busy)return;
var now=Date.now();if(now>=end){over();return;}
var s=Math.ceil((due-now)/1000);if(s<=0){go();return;}
put(BY_ITSELF,'Next try in '+s+(s===1?' second.':' seconds.'),true);
if(document.hidden)idle();else timer=setTimeout(tick,(due-now)%1000||1000);
}
function go(){
if(done||busy)return;
if(Date.now()>=end||tries>=waits.length){over();return;}
if(!navigator.onLine){lost();return;}
if(document.hidden){idle();return;}
if(!own){done=true;clearTimeout(timer);load();return;}
clearTimeout(timer);busy=true;tries++;put(BY_ITSELF,'Trying now\u2026',true);
var began=Date.now(),c=ctl=new AbortController(),cut=setTimeout(function(){c.abort();},8000);
function answer(ok){clearTimeout(cut);setTimeout(function(){busy=false;after(ok);},Math.max(0,500-(Date.now()-began)));}
fetch(probe,{mode:'no-cors',credentials:'omit',cache:'no-store',referrerPolicy:'no-referrer',redirect:'manual',signal:c.signal})
.then(function(){answer(true);},function(){answer(false);});
}
function after(ok){
if(done)return;
if(ok){
try{sessionStorage.setItem(KEY,JSON.stringify({u:url,n:tries,e:end,at:Date.now()}));}catch(e){over();return;}
done=true;clearTimeout(timer);put('The site is back. Loading the page\u2026','',false);load();return;
}
if(!navigator.onLine){again=false;lost();return;}
if(again){again=false;go();return;}
face(false);
if(!timed){active=false;clearTimeout(timer);line.hidden=true;return;}
wait();
}
window.addEventListener('offline',lost);
window.addEventListener('online',function(){if(done){face(false);return;}if(!active)return;if(busy){again=true;return;}go();});
document.addEventListener('visibilitychange',function(){if(done||!active||busy)return;if(document.hidden)idle();else go();});
stop.addEventListener('click',function(){if(retry)retry.focus();over();});
if(retry&&url.indexOf('#')>=0)retry.addEventListener('click',function(e){if(e.button||e.ctrlKey||e.metaKey||e.shiftKey||e.altKey)return;e.preventDefault();load();});
if(!navigator.onLine)lost();else if(timed&&own)wait();
})();</script>)JS";
}

}  // namespace retry_page
}  // namespace horeyeus
