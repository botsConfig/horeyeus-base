#pragma once
// JavaScript and CSS payloads that the browser injects into web pages for page features:
// forced dark mode, scroll position restore, reader view, vim-style keys, address autofill.
// Every function is a pure string builder (no I/O). Every script is an IIFE: it leaks no globals,
// guards against double injection, never throws and sends nothing but the existing page-to-browser
// message (window.webkit.messageHandlers.horeyeus.postMessage(String), the same channel as
// kBootUserScript in js_payloads.hpp). Messages follow the "name:payload" convention.

#include "reader_look.hpp"

#include <string>
#include <vector>

namespace horeyeus {

namespace content_scripts_detail {

// Turns arbitrary bytes into a pure-ASCII, double-quoted JavaScript string literal. Quotes,
// backslashes, control characters, '<' '>' '&' (so "</script>" can never close an HTML script
// element) and every non-ASCII character are written as \uXXXX; invalid UTF-8 becomes U+FFFD.
inline std::string js_literal(const std::string& s) {
    static const char* hex = "0123456789abcdef";
    std::string out = "\"";
    out.reserve(s.size() + 8);
    auto put_u = [&](unsigned cu) {
        out += "\\u";
        out += hex[(cu >> 12) & 15];
        out += hex[(cu >> 8) & 15];
        out += hex[(cu >> 4) & 15];
        out += hex[cu & 15];
    };
    const size_t n = s.size();
    for (size_t i = 0; i < n;) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            ++i;
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20 || c == 0x7f || c == '<' || c == '>' || c == '&' || c == '\'') put_u(c);
                    else out += static_cast<char>(c);
            }
            continue;
        }
        unsigned len = 0, cp = 0, min = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; min = 0x10000; }
        bool ok = len != 0 && i + len <= n;
        for (unsigned k = 1; ok && k < len; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) ok = false;
            else cp = (cp << 6) | (cc & 0x3F);
        }
        if (ok && (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))) ok = false;
        if (!ok) { put_u(0xFFFD); ++i; continue; }
        i += len;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            put_u(0xD800 + (cp >> 10));
            put_u(0xDC00 + (cp & 0x3FF));
        } else {
            put_u(cp);
        }
    }
    out += '"';
    return out;
}

}  // namespace content_scripts_detail

// ==================== A6: FORCED DARK MODE ====================
// The CSS the caller injects (in a <style>) when the guard below says the page is not dark yet.
// The whole page is inverted and hue-rotated (so colours keep their hue), then pictures, video,
// canvas, SVG images, frames and inline background images are inverted back to look natural.
// Pictures nested in an already re-inverted element are left alone (a second inversion would undo it).
inline std::string force_dark_css() {
    return
        "html{filter:invert(1) hue-rotate(180deg) !important;background-color:#fff !important;}"
        "img,video,picture,canvas,svg image,iframe,[style*=\"background-image\"]"
        "{filter:invert(1) hue-rotate(180deg) !important;}"
        "picture img,picture source,[style*=\"background-image\"] img,[style*=\"background-image\"] video,"
        "[style*=\"background-image\"] canvas,iframe img,video img,canvas img"
        "{filter:none !important;}";
}

// Evaluates to true when forced dark mode should be applied and to false when the page already is
// dark (declares only color-scheme dark through meta or CSS, or paints a dark background, or has
// light text on no background) and on any error (fail safe: leave the page alone). Reads only
// computed styles; changes nothing.
inline std::string force_dark_guard_js() {
    return R"JS((function(){
try{
  var d=document,de=d.documentElement,W=window;
  if(!de) return false;
  function onlyDark(v){
    v=String(v||'').toLowerCase();
    return v.indexOf('dark')>=0 && v.indexOf('light')<0;
  }
  var m=d.querySelectorAll('meta[name="color-scheme"]');
  for(var i=0;i<m.length;i++){ if(onlyDark(m[i].getAttribute('content'))) return false; }
  try{ if(onlyDark(W.getComputedStyle(de).colorScheme)) return false; }catch(_){}
  function parse(c){
    c=String(c||'').trim().toLowerCase();
    var r=/^rgba?\(\s*([\d.]+)[\s,]+([\d.]+)[\s,]+([\d.]+)(?:[\s,/]+([\d.]+)(%?))?\s*\)$/.exec(c);
    if(r){
      var a=r[4]===undefined?1:parseFloat(r[4]); if(r[5]==='%') a/=100;
      return {r:+r[1],g:+r[2],b:+r[3],a:a};
    }
    r=/^color\(\s*srgb\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)(?:\s*\/\s*([\d.]+)(%?))?\s*\)$/.exec(c);
    if(r){
      var a2=r[4]===undefined?1:parseFloat(r[4]); if(r[5]==='%') a2/=100;
      return {r:r[1]*255,g:r[2]*255,b:r[3]*255,a:a2};
    }
    return null;
  }
  function lum(c){ return (0.2126*c.r+0.7152*c.g+0.0722*c.b)/255; }
  var els=[d.body,de];
  for(var j=0;j<els.length;j++){
    var el=els[j]; if(!el) continue;
    var bg=parse(W.getComputedStyle(el).backgroundColor);
    if(bg && bg.a>=0.5) return !(lum(bg)<0.4);
  }
  // No background colour anywhere: the canvas is white unless the text is light (dark design with an image or gradient).
  if(d.body){
    var fg=parse(W.getComputedStyle(d.body).color);
    if(fg && lum(fg)>0.75 && !d.body.style.backgroundImage) {
      var bi=W.getComputedStyle(d.body).backgroundImage;
      if(bi && bi!=='none') return false;
    }
  }
  return true;
}catch(_){ return false; }
})();)JS";
}

// ==================== A20: SCROLL POSITION RESTORE ====================
// Saves the scroll offset of the top frame when the page is hidden or unloaded. Posts the page
// message "scroll-pos:{"y":<integer>}" (name "scroll-pos:" followed by a JSON payload).
inline std::string scroll_save_js() {
    return R"JS((function(){
try{
  var W=window;
  if(W.top!==W) return;
  if(W.__horeyeusScrollSave) return;
  W.__horeyeusScrollSave=true;
  function post(m){
    try{
      var h=W.webkit&&W.webkit.messageHandlers&&W.webkit.messageHandlers.horeyeus;
      if(h) h.postMessage(String(m));
    }catch(_){}
  }
  function pos(){
    var d=document,y=W.pageYOffset;
    if(!y&&d.documentElement) y=d.documentElement.scrollTop;
    if(!y&&d.body) y=d.body.scrollTop;
    y=Math.round(+y||0);
    return y>0?y:0;
  }
  var last=-1;
  function save(){
    try{
      var y=pos();
      if(y===last) return;
      last=y;
      post('scroll-pos:'+JSON.stringify({y:y}));
    }catch(_){}
  }
  W.addEventListener('pagehide',save,true);
  document.addEventListener('visibilitychange',function(){
    try{ if(document.visibilityState==='hidden') save(); }catch(_){}
  },true);
}catch(_){}
})();)JS";
}

// Scrolls the top frame to `y` (negative values count as 0) once the document is tall enough,
// retrying every 100 ms for up to 2 s. Gives up without scrolling when the user scrolls (or uses
// the wheel, touch, keys or mouse) first, or when the page never grows tall enough. Runs once.
inline std::string scroll_restore_js(int y) {
    const std::string target = std::to_string(y > 0 ? y : 0);
    return std::string(R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return;
  var Y=)JS") + target + R"JS(;
  if(!(Y>0)) return;
  if(W.__horeyeusScrollRestore) return;
  W.__horeyeusScrollRestore=true;
  var done=false,timer=0,start=Date.now(),deadline=start+2000;
  function cur(){
    var y=W.pageYOffset;
    if(!y&&D.documentElement) y=D.documentElement.scrollTop;
    if(!y&&D.body) y=D.body.scrollTop;
    return Math.round(+y||0);
  }
  var origin=cur();
  var evs=['wheel','touchstart','mousedown','keydown'];
  function stop(){
    done=true;
    if(timer){ try{ W.clearInterval(timer); }catch(_){} timer=0; }
    for(var i=0;i<evs.length;i++){ try{ W.removeEventListener(evs[i],stop,true); }catch(_){} }
  }
  for(var i=0;i<evs.length;i++){ try{ W.addEventListener(evs[i],stop,{capture:true,passive:true}); }catch(_){} }
  function tick(){
    try{
      if(done) return;
      if(Math.abs(cur()-origin)>2){ stop(); return; }
      var de=D.documentElement,b=D.body;
      var h=Math.max(de?de.scrollHeight:0,b?b.scrollHeight:0);
      if(h-(W.innerHeight||0)>=Y){
        try{ W.scrollTo({left:W.pageXOffset||0,top:Y,behavior:'instant'}); }
        catch(_){ W.scrollTo(W.pageXOffset||0,Y); }
        stop();
        return;
      }
      if(Date.now()>=deadline) stop();
    }catch(_){ stop(); }
  }
  timer=W.setInterval(tick,100);
  tick();
}catch(_){}
})();)JS";
}

// ==================== A28: VIM-STYLE KEYS ====================
// j/k scroll a line, d/u half a page, gg / G top / bottom, H / L history back / forward.
// The caller injects this only when vim mode is on. Inert while focus is in an input, textarea,
// select or contenteditable (also inside shadow roots), with Ctrl/Alt/Meta held, while composing
// text, and for every key it does not use (those are neither prevented nor stopped). Listens in the
// bubble phase so a page that handles a key itself (and calls preventDefault) wins.
inline std::string vim_scroll_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return;
  if(W.__horeyeusVimScroll) return;
  W.__horeyeusVimScroll=true;
  var LINE=48,pendingG=0;
  function editable(el){
    try{
      if(!el||el.nodeType!==1) return false;
      var t=(el.tagName||'').toUpperCase();
      if(t==='INPUT'||t==='TEXTAREA'||t==='SELECT') return true;
      if(el.isContentEditable) return true;
      var ce=el.getAttribute&&el.getAttribute('contenteditable');
      if(ce!==null&&ce!==undefined&&String(ce).toLowerCase()!=='false') return true;
      var role=el.getAttribute&&el.getAttribute('role');
      if(role==='textbox'||role==='combobox'||role==='searchbox') return true;
    }catch(_){}
    return false;
  }
  function focusEditable(e){
    try{
      if(D.designMode==='on') return true;
      var path=e.composedPath?e.composedPath():[];
      if(path.length&&editable(path[0])) return true;
      if(editable(e.target)) return true;
      var a=D.activeElement,guard=0;
      while(a&&guard++<20){
        if(editable(a)) return true;
        a=a.shadowRoot?a.shadowRoot.activeElement:null;
      }
    }catch(_){ return true; }
    return false;
  }
  function scrollBy(dy){
    try{ W.scrollBy({left:0,top:dy,behavior:'auto'}); }catch(_){ W.scrollBy(0,dy); }
  }
  function pageH(){
    var de=D.documentElement,b=D.body;
    return Math.max(de?de.scrollHeight:0,b?b.scrollHeight:0);
  }
  W.addEventListener('keydown',function(e){
    try{
      if(e.defaultPrevented||e.isComposing) return;
      if(e.ctrlKey||e.altKey||e.metaKey) return;
      var k=e.key;
      if(pendingG&&Date.now()-pendingG>800) pendingG=0;
      if(focusEditable(e)){ pendingG=0; return; }
      if(k==='g'){
        if(e.repeat){ return; }
        if(pendingG){ pendingG=0; e.preventDefault(); scrollBy(-pageH()); }
        else{ pendingG=Date.now(); e.preventDefault(); }
        return;
      }
      pendingG=0;
      switch(k){
        case 'j': e.preventDefault(); scrollBy(LINE); break;
        case 'k': e.preventDefault(); scrollBy(-LINE); break;
        case 'd': e.preventDefault(); scrollBy(Math.round((W.innerHeight||600)/2)); break;
        case 'u': e.preventDefault(); scrollBy(-Math.round((W.innerHeight||600)/2)); break;
        case 'G': if(e.repeat) return; e.preventDefault(); scrollBy(pageH()); break;
        case 'H': if(e.repeat) return; e.preventDefault(); W.history.back(); break;
        case 'L': if(e.repeat) return; e.preventDefault(); W.history.forward(); break;
        default: break;
      }
    }catch(_){}
  },false);
}catch(_){}
})();)JS";
}

// ==================== A50: ADDRESS AUTOFILL ====================
// Fills the empty address fields of the current page from a profile. `profile_json` is a JSON object
// with the optional string keys name, first_name, last_name, email, phone, street, city, postcode
// (alias zip) and country; it is embedded as an escaped string literal and parsed inside the page, so
// no profile text can break out of the script. Fields are matched by their autocomplete attribute
// first, then by name/id/placeholder/aria-label/label hints. Only empty, visible, enabled text-like
// fields (and a country <select>) are filled; password, credit-card, one-time-code, search, hidden,
// file, checkbox, radio and button fields are never touched; the form is never submitted. input and
// change events are fired so frameworks notice. The script evaluates to the number of fields filled.
inline std::string autofill_fill_js(const std::string& profile_json) {
    return std::string(R"JS((function(){
try{
  var W=window,D=document,filled=0;
  var P;
  try{ P=JSON.parse()JS") + content_scripts_detail::js_literal(profile_json) + R"JS(); }catch(_){ return 0; }
  if(!P||typeof P!=='object') return 0;
  function s(v){ return (typeof v==='string'||typeof v==='number')?String(v).trim():''; }
  var V={
    name:s(P.name),first:s(P.first_name),last:s(P.last_name),email:s(P.email),phone:s(P.phone),
    street:s(P.street),city:s(P.city),postcode:s(P.postcode||P.zip),country:s(P.country)
  };
  var parts=V.name?V.name.split(/\s+/):[];
  if(!V.first&&parts.length) V.first=parts[0];
  if(!V.last&&parts.length>1) V.last=parts.slice(1).join(' ');
  if(!V.name&&(V.first||V.last)) V.name=(V.first+' '+V.last).trim();
  // autocomplete tokens -> key
  var AC={
    'name':'name','given-name':'first','additional-name':'','address-line2':'','address-line3':'','address-level1':'','address-level3':'','address-level4':'','family-name':'last','email':'email',
    'tel':'phone','tel-national':'phone','street-address':'street','address-line1':'street',
    'address-level2':'city','postal-code':'postcode','country':'country','country-name':'country'
  };
  var NOFILL_AC=/^(cc-|current-password|new-password|one-time-code|username|transaction|bday|sex|organization|cc)/;
  var SKIP_TYPE=/^(password|hidden|submit|button|reset|image|file|checkbox|radio|range|color|search|date|datetime-local|month|week|time|number|url)$/;
  var SKIP_HINT=/(pass(word|wd)?|pwd|card|cc[-_ ]?(num|number|exp|csc|cvc|cvv)|cvv|cvc|csc|iban|account[-_ ]?num|otp|one[-_ ]?time|captcha|search|query|coupon|promo|voucher|user[-_ ]?name|login|company|organi[sz]ation|e-?mail[-_ ]?confirm|country[-_ ]?code|dial|display[-_ ]?name|screen[-_ ]?name|nick|(^|[^a-z])(apt|suite|apartment|flat|unit)([^a-z]|$)|line[-_ ]?[23])/;
  var HINTS=[
    ['email',/e-?mail/],
    ['phone',/(^|[^a-z])(phone|tel|telephone|mobile|cell|gsm)([^a-z]|$)/],
    ['postcode',/(post(al)?[-_ ]?code|zip|postcode|(^|[^a-z])psc([^a-z]|$))/],
    ['city',/(^|[^a-z])(city|town|locality|suburb|municipality)([^a-z]|$)/],
    ['country',/(country|nation)/],
    ['street',/(street|address[-_ ]?(line)?[-_ ]?1?|addr(ess)?([^a-z]|$)|adresa|ulice)/],
    ['first',/(first[-_ ]?name|given[-_ ]?name|forename|fname)/],
    ['last',/(last[-_ ]?name|family[-_ ]?name|surname|lname)/],
    ['name',/(^|[^a-z])(full[-_ ]?name|your[-_ ]?name|name)([^a-z]|$)/]
  ];
  function visible(el){
    try{
      if(el.hidden) return false;
      var st=W.getComputedStyle(el);
      if(st.display==='none'||st.visibility==='hidden') return false;
      return el.getClientRects().length>0;
    }catch(_){ return false; }
  }
  function labelText(el){
    var t='';
    try{
      if(el.labels&&el.labels.length){ for(var i=0;i<el.labels.length;i++) t+=' '+el.labels[i].textContent; }
      var al=el.getAttribute('aria-labelledby');
      if(al){
        al.split(/\s+/).forEach(function(id){ var n=id&&D.getElementById(id); if(n) t+=' '+n.textContent; });
      }
    }catch(_){}
    return t;
  }
  function classify(el){
    var ac=(el.getAttribute('autocomplete')||'').toLowerCase().trim();
    if(ac&&ac!=='on'&&ac!=='off'){
      var toks=ac.split(/\s+/),last=toks[toks.length-1];
      if(NOFILL_AC.test(last)||toks.some(function(t){ return NOFILL_AC.test(t); })) return '';
      if(Object.prototype.hasOwnProperty.call(AC,last)) return AC[last];
    }
    var hint=[el.getAttribute('name'),el.id,el.getAttribute('placeholder'),el.getAttribute('aria-label'),labelText(el)]
      .join(' ').toLowerCase().replace(/\s+/g,' ');
    if(SKIP_HINT.test(hint)) return '';
    for(var i=0;i<HINTS.length;i++){ if(HINTS[i][1].test(hint)) return HINTS[i][0]; }
    var ty=(el.getAttribute('type')||'').toLowerCase();
    if(ty==='email') return 'email';
    if(ty==='tel') return 'phone';
    return '';
  }
  var proto={INPUT:W.HTMLInputElement&&W.HTMLInputElement.prototype,TEXTAREA:W.HTMLTextAreaElement&&W.HTMLTextAreaElement.prototype};
  function setValue(el,v){
    var p=proto[el.tagName],d=p&&Object.getOwnPropertyDescriptor(p,'value');
    if(d&&d.set) d.set.call(el,v); else el.value=v;
  }
  function fire(el){
    try{
      var ev;
      try{ ev=new InputEvent('input',{bubbles:true,composed:true,inputType:'insertReplacementText',data:null}); }
      catch(_){ ev=new Event('input',{bubbles:true}); }
      el.dispatchEvent(ev);
      el.dispatchEvent(new Event('change',{bubbles:true}));
    }catch(_){}
  }
  function norm(x){ return String(x||'').toLowerCase().replace(/[^a-z0-9]+/g,' ').trim(); }
  function fillSelect(el,v){
    var want=norm(v);
    if(!want) return false;
    var cur=el.options[el.selectedIndex];
    if(cur&&cur.value!==''&&el.selectedIndex>0) return false;
    if(cur&&cur.value!==''&&el.selectedIndex===0&&!cur.disabled&&!/(select|choose|pick|vyber)/i.test(cur.text)) return false;
    var hit=-1;
    for(var i=0;i<el.options.length;i++){
      var o=el.options[i];
      if(o.disabled||o.value==='') continue;
      var a=norm(o.text),b=norm(o.value);
      if(a===want||b===want){ hit=i; break; }
      if(hit<0&&want.length>3&&a.indexOf(want)===0) hit=i;
    }
    if(hit<0) return false;
    el.selectedIndex=hit;
    fire(el);
    return true;
  }
  var els=D.querySelectorAll('input,textarea,select');
  var limit=Math.min(els.length,600);
  for(var i=0;i<limit;i++){
    var el=els[i];
    try{
      if(el.disabled||el.readOnly) continue;
      var tag=el.tagName;
      if(tag==='INPUT'){
        var ty=(el.getAttribute('type')||'text').toLowerCase();
        if(SKIP_TYPE.test(ty)) continue;
      }
      if(!visible(el)) continue;
      var key=classify(el);
      if(!key) continue;
      var val=V[key];
      if(!val) continue;
      if(tag==='SELECT'){
        if(key==='country'&&fillSelect(el,val)) filled++;
        continue;
      }
      if(String(el.value||'').trim()!=='') continue;
      setValue(el,val);
      fire(el);
      filled++;
    }catch(_){}
  }
  return filled;
}catch(_){ return 0; }
})();)JS";
}

// ==================== A27: READER VIEW ====================
// Evaluates to true when the reader view was opened and to false when the page
// has no article (fewer than 500 characters of paragraph text) so the caller can fall back to the CSS
// reader (port::reader_mode_script). The article is found as the container with the densest
// paragraph text; navigation, aside, footer, header, form, comment, share, advert and hidden
// elements are skipped. The reader is a separate full-window layer inside a closed shadow root
// (the page's own styles cannot reach it and it cannot reach the page) built only from fresh
// elements: title, byline, paragraphs, headings, images and figures, lists, quotes, code blocks and
// links. No script, style, event-handler attribute or other attribute of the page is copied; link
// targets are limited to http, https and mailto and image sources to http, https and data:image.
// The back button (label from `back_label`, default "Back to page") or Escape removes the layer and the original
// page is exactly as it was. The bar also has A- / A+ (5 text sizes), Narrow / Wide (5 line lengths), Font and Colours.
// They start with the look handed in (reader_look.hpp); a change is kept in sessionStorage for the site and the tab
// (access is guarded, a page may deny storage). When the reader is already open the script closes it and evaluates to
// "closed" (with may_close false it stays open and the value is true): the open layer listens for one event of its own
// name, so a page that sends that event can only close the reader.
namespace content_scripts_detail {

// The article finder shared by the reader view and page_to_markdown_js: a JS function declaration
// `extractArticle()` (needs W and D in scope) that returns false or {title, byline, content} where
// content is a detached <div> of freshly built, sanitised elements.
inline std::string article_js_part1() {
    return R"JS(
  function extractArticle(){
  try{
  var body=D.body,html=D.documentElement;
  if(!body||!html) return false;
  var MAXN=40000,visited=0;
  function txt(s){ return String(s||'').replace(/\s+/g,' ').trim(); }
  var tlMemo=new Map();
  function tl(el){
    var n=tlMemo.get(el);
    if(n===undefined){ n=String(el.innerText||el.textContent||'').length; tlMemo.set(el,n); }
    return n;
  }
  var NOISE_TAG={nav:1,aside:1,footer:1,header:1,form:1};
  var NOISE_ROLE=/^(navigation|banner|complementary|contentinfo|search|form)$/i;
  var NOISE_CLS=/(^|[\s_-])(comments?|disqus|respond|replies|sidebar|footer|navbar|nav|menu|related|share|sharing|social|advert|ads?|sponsor(ed)?|promo|cookie|newsletter|subscribe|popup|modal|breadcrumbs?|toolbar|widget|recommend(ed|ations)?|outbrain|taboola)([\s_-]|$)/i;
  var SKIP={script:1,style:1,noscript:1,template:1,iframe:1,frame:1,frameset:1,object:1,embed:1,svg:1,math:1,canvas:1,
    button:1,input:1,textarea:1,select:1,option:1,audio:1,video:1,map:1,dialog:1,link:1,meta:1,head:1,title:1,base:1};
  // An element is noise when it is hidden, or looks like page furniture and holds under half of the
  // text of its scope (so a wrapper like <form> or class "with-sidebar" around the whole page is kept).
  function selfBad(el,total){
    if(el.hidden) return true;
    if(el.getAttribute('aria-hidden')==='true') return true;
    var cs=W.getComputedStyle(el);
    if(cs.display==='none'||cs.visibility==='hidden') return true;
    var tag=el.localName;
    if(tag==='article'||tag==='main'||el.getAttribute('role')==='main') return false;
    var noisy=NOISE_TAG[tag]===1||NOISE_ROLE.test(el.getAttribute('role')||'')||
      NOISE_CLS.test((el.id||'')+' '+(el.getAttribute('class')||''));
    return noisy&&tl(el)<total*0.5;
  }
  var bodyLen=Math.max(1,tl(body));
  var badMemo=new Map();
  function bad(el){
    if(!el||el===body||el===html) return false;
    var m=badMemo.get(el);
    if(m!==undefined) return m;
    var r=false;
    try{ r=selfBad(el,bodyLen); }catch(_){ r=false; }
    if(!r) r=bad(el.parentElement);
    badMemo.set(el,r);
    return r;
  }
  // ---- 1. find the article container ----
  var scores=new Map(),good=[];
  function add(el,v){ if(el) scores.set(el,(scores.get(el)||0)+v); }
  var ps=body.querySelectorAll('p');
  for(var i=0;i<ps.length&&i<6000;i++){
    var p=ps[i];
    if(bad(p)) continue;
    var t=txt(p.innerText||p.textContent);
    if(t.length<25) continue;
    var lt=0,as=p.getElementsByTagName('a');
    for(var a=0;a<as.length;a++) lt+=(as[a].textContent||'').length;
    if(lt>t.length*0.5) continue;
    var par=p.parentElement;
    if(!par) continue;
    good.push({p:p,len:t.length});
    add(par,t.length);
    add(par.parentElement,t.length/2);
  }
  var cand=null,best=0;
  scores.forEach(function(v,el){ if(v>best){ best=v; cand=el; } });
  if(!cand) return false;
  function sumUnder(el){
    var n=0;
    for(var k=0;k<good.length;k++){ if(el.contains(good[k].p)) n+=good[k].len; }
    return n;
  }
  var art=cand.closest?cand.closest('article'):null;
  if(art&&art!==cand&&art.contains(cand)&&sumUnder(art)>=0.9*sumUnder(cand)) cand=art;
  var total=Math.max(1,tl(cand));
  // ---- 2. title and byline ----
  function metaContent(sel){
    var m=D.querySelector(sel);
    return m?txt(m.getAttribute('content')):'';
  }
  var titleEl=null,title='';
  var h1s=cand.querySelectorAll('h1');
  for(var h=0;h<h1s.length&&!titleEl;h++){
    if(txt(h1s[h].textContent).length>2){ try{ if(!(W.getComputedStyle(h1s[h]).display==='none')) titleEl=h1s[h]; }catch(_){} }
  }
  if(!titleEl){
    var all1=body.querySelectorAll('h1');
    for(var h2=0;h2<all1.length&&!titleEl;h2++){
      var c1=all1[h2];
      if(txt(c1.textContent).length>2&&(c1.compareDocumentPosition(cand)&4)&&!bad(c1)) titleEl=c1;
    }
  }
  title=titleEl?txt(titleEl.textContent):(metaContent('meta[property="og:title"]')||txt(D.title));
  if(!title) title=txt(D.title)||location.hostname;
  var byline='',bylineEl=null;
  var bySel='[rel="author"],[itemprop="author"],.byline,.author,.post-author,[class*="byline"]';
  var byEls=cand.querySelectorAll(bySel);
  if(!byEls.length) byEls=body.querySelectorAll(bySel);
  for(var b=0;b<byEls.length&&!byline;b++){
    var bt=txt(byEls[b].textContent);
    if(bt.length>1&&bt.length<100&&!bad(byEls[b])){ byline=bt; bylineEl=byEls[b]; }
  }
  if(!byline) byline=metaContent('meta[name="author"]');
  var dateText='';
  var tm=cand.querySelector('time')||body.querySelector('time');
  if(tm){ var dt=txt(tm.textContent); if(dt.length>3&&dt.length<40) dateText=dt; }
  if(dateText&&byline.indexOf(dateText)<0) byline=byline?byline+' \u00b7 '+dateText:dateText;
)JS";
}

inline std::string article_js_part2() {
    return R"JS(
  // ---- 3. rebuild the article from fresh elements ----
  var BLOCKQ='p,div,ul,ol,li,h1,h2,h3,h4,h5,h6,blockquote,pre,figure,table,section,article,hr';
  var INLINE={a:1,span:1,em:1,i:1,strong:1,b:1,code:1,kbd:1,samp:1,tt:1,sup:1,sub:1,small:1,mark:1,u:1,s:1,del:1,ins:1,
    abbr:1,cite:1,q:1,time:1,br:1,font:1,label:1,bdi:1,bdo:1,data:1,dfn:1,'var':1,wbr:1,big:1};
  var MAP={em:'em',i:'em',cite:'em',dfn:'em','var':'em',strong:'strong',b:'strong',code:'code',kbd:'code',samp:'code',tt:'code',
    sup:'sup',sub:'sub',small:'small',mark:'mark',s:'s',del:'s',ins:'u',u:'u',abbr:'abbr',q:'q'};
  function isInlineEl(e){ return INLINE[e.localName]===1&&!e.querySelector(BLOCKQ); }
  function safeUrl(u,re){
    try{
      var abs=new URL(String(u||'').trim(),D.baseURI).href;
      return re.test(abs)?abs:'';
    }catch(_){ return ''; }
  }
  var RE_LINK=/^(https?:|mailto:)/i;
  var RE_IMG=/^(https?:\/\/|data:image\/(png|jpe?g|gif|webp|avif);)/i;
  function pickSrc(el){
    var c=[el.currentSrc,el.getAttribute('src'),el.getAttribute('data-src'),el.getAttribute('data-lazy-src'),
      el.getAttribute('data-original')];
    var ss=el.getAttribute('srcset')||el.getAttribute('data-srcset');
    if(ss) c.push(String(ss).split(',')[0].trim().split(/\s+/)[0]);
    for(var i=0;i<c.length;i++){
      if(!c[i]) continue;
      if(/^data:/i.test(c[i])&&String(c[i]).length<200) continue;
      var u=safeUrl(c[i],RE_IMG);
      if(u) return u;
    }
    return '';
  }
  function makeImg(el){
    if(!el||el.localName!=='img') return null;
    var w=+el.getAttribute('width')||0,h=+el.getAttribute('height')||0;
    if((w&&w<48)||(h&&h<48)) return null;
    if(el.complete&&el.naturalWidth&&(el.naturalWidth<48||el.naturalHeight<48)) return null;
    var s=pickSrc(el);
    if(!s) return null;
    var im=D.createElement('img');
    im.src=s;
    im.alt=el.getAttribute('alt')||'';
    return im;
  }
  function inlineInto(dst,src,depth){
    if(depth>40) return;
    for(var n=src.firstChild;n;n=n.nextSibling){
      if(++visited>MAXN) return;
      if(n.nodeType===3){ dst.appendChild(D.createTextNode(n.nodeValue)); continue; }
      if(n.nodeType!==1) continue;
      var tag=n.localName;
      if(SKIP[tag]===1) continue;
      try{ if(selfBad(n,total)) continue; }catch(_){}
      if(tag==='br'){ dst.appendChild(D.createElement('br')); continue; }
      if(tag==='img'){ var im=makeImg(n); if(im) dst.appendChild(im); continue; }
      if(tag==='a'){
        var href=safeUrl(n.getAttribute('href'),RE_LINK);
        if(href){
          var an=D.createElement('a');
          an.href=href;
          an.rel='noopener noreferrer';
          inlineInto(an,n,depth+1);
          if(an.firstChild) dst.appendChild(an);
        }else inlineInto(dst,n,depth+1);
        continue;
      }
      var m=MAP[tag];
      if(m){
        var e=D.createElement(m);
        inlineInto(e,n,depth+1);
        if(e.firstChild) dst.appendChild(e);
      }else inlineInto(dst,n,depth+1);
    }
  }
  function hasContent(e){ return !!(txt(e.textContent)||e.querySelector('img')); }
  function figureOf(im,caption){
    var f=D.createElement('figure');
    f.appendChild(im);
    if(caption){
      var fc=D.createElement('figcaption');
      inlineInto(fc,caption,0);
      if(txt(fc.textContent)) f.appendChild(fc);
    }
    return f;
  }
  function walk(src,dst,depth){
    if(depth>60) return;
    var run=null;
    function flush(){
      if(run){ if(hasContent(run)) dst.appendChild(run); run=null; }
    }
    for(var n=src.firstChild;n;n=n.nextSibling){
      if(++visited>MAXN) break;
      if(n.nodeType===3){
        if(run||/\S/.test(n.nodeValue)){
          if(!run) run=D.createElement('p');
          run.appendChild(D.createTextNode(n.nodeValue));
        }
        continue;
      }
      if(n.nodeType!==1) continue;
      var tag=n.localName;
      if(SKIP[tag]===1||n===bylineEl) continue;
      try{ if(selfBad(n,total)) continue; }catch(_){}
      if(isInlineEl(n)){
        if(!run) run=D.createElement('p');
        inlineInto(run,n,0);
        continue;
      }
      flush();
      if(tag==='p'){
        var p=D.createElement('p');
        inlineInto(p,n,0);
        if(hasContent(p)) dst.appendChild(p);
      }else if(/^h[1-6]$/.test(tag)){
        var hd=D.createElement('h'+Math.max(2,+tag.charAt(1)));
        inlineInto(hd,n,0);
        var ht=txt(hd.textContent);
        if(ht&&n!==titleEl&&ht!==title) dst.appendChild(hd);
      }else if(tag==='ul'||tag==='ol'){
        var list=D.createElement(tag);
        for(var c=n.firstElementChild;c;c=c.nextElementSibling){
          if(c.localName!=='li') continue;
          try{ if(selfBad(c,total)) continue; }catch(_){}
          var li=D.createElement('li');
          walk(c,li,depth+1);
          if(li.children.length===1&&li.firstElementChild.localName==='p'){
            var only=li.firstElementChild;
            while(only.firstChild) li.insertBefore(only.firstChild,only);
            li.removeChild(only);
          }
          if(hasContent(li)) list.appendChild(li);
        }
        if(list.firstChild) dst.appendChild(list);
      }else if(tag==='blockquote'){
        var bq=D.createElement('blockquote');
        walk(n,bq,depth+1);
        if(hasContent(bq)) dst.appendChild(bq);
      }else if(tag==='pre'){
        var pre=D.createElement('pre'),code=D.createElement('code');
        code.textContent=String(n.textContent||'').slice(0,20000);
        if(/\S/.test(code.textContent)){ pre.appendChild(code); dst.appendChild(pre); }
      }else if(tag==='figure'){
        var fig=D.createElement('figure'),imgs=n.querySelectorAll('img');
        for(var q=0;q<imgs.length&&q<4;q++){ var fi=makeImg(imgs[q]); if(fi) fig.appendChild(fi); }
        var cap=n.querySelector('figcaption');
        if(fig.firstChild&&cap){
          var fc=D.createElement('figcaption');
          inlineInto(fc,cap,0);
          if(txt(fc.textContent)) fig.appendChild(fc);
        }
        if(fig.firstChild) dst.appendChild(fig);
      }else if(tag==='picture'){
        var pim=makeImg(n.querySelector('img'));
        if(pim) dst.appendChild(figureOf(pim,null));
      }else if(tag==='img'){
        var sim=makeImg(n);
        if(sim) dst.appendChild(figureOf(sim,null));
      }else if(tag==='hr'){
        dst.appendChild(D.createElement('hr'));
      }else{
        walk(n,dst,depth+1);
      }
    }
    flush();
  }
  var content=D.createElement('div');
  walk(cand,content,0);
  if(txt(content.textContent).length<500) return false;
  return {title:title,byline:byline,content:content};
  }catch(_){ return false; }
  }
)JS";
}

inline std::string reader_js_part3(const std::string& back_label, const reader_look::Look& chosen) {
    const reader_look::Look look = reader_look::normalized(chosen);
    std::string sizes, widths;
    for (int i = 0; i < reader_look::kSteps; ++i) {
        sizes += (i ? "," : "") + std::to_string(reader_look::kSizes[i]);
        widths += (i ? "," : "") + std::to_string(reader_look::kWidths[i]);
    }
    return std::string(R"JS(
  // ---- 4. show it in a separate layer ----
  var body=D.body,html=D.documentElement,title=A.title,byline=A.byline,content=A.content;
  var host=D.createElement('div');
  host.id='__horeyeus_reader_root';
  var rtl=false;
  try{ rtl=W.getComputedStyle(html).direction==='rtl'; }catch(_){}
  host.setAttribute('style','all:initial!important;display:block!important;position:fixed!important;top:0!important;left:0!important;'+
    'right:0!important;bottom:0!important;z-index:2147483647!important;direction:'+(rtl?'rtl':'ltr')+'!important;');
  host.setAttribute('lang',html.getAttribute('lang')||'');
  var root=host.attachShadow({mode:'closed'});
  var SANS=)JS" + js_literal(reader_look::kSans) + R"JS(;
  var st=D.createElement('style');
  st.textContent=
    )JS" + js_literal(reader_look::reader_rules()) + R"JS(+
    '*{box-sizing:border-box}'+
    '.scroller{position:absolute;top:0;left:0;right:0;bottom:0;overflow:auto;background:var(--paper);color:var(--text);-webkit-text-size-adjust:100%}'+
    '.bar{position:sticky;top:0;display:flex;align-items:center;flex-wrap:wrap;gap:8px;padding:10px 16px;background:var(--paper);'+
      'border-bottom:1px solid rgba(128,128,128,.3);font:14px/1.3 '+SANS+';z-index:1}'+
    '.ctl{display:flex;flex-wrap:wrap;gap:6px;margin-inline-start:auto}'+
    '.back,.opt{font:inherit;color:inherit;background:transparent;border:1px solid rgba(128,128,128,.55);border-radius:6px;padding:6px 12px;cursor:pointer}'+
    '.opt{min-width:2.6em;padding:6px 10px}'+
    '.back:hover,.back:focus-visible,.opt:hover,.opt:focus-visible{background:rgba(128,128,128,.18)}'+
    '.back:focus-visible,.opt:focus-visible{outline:2px solid currentColor;outline-offset:2px}'+
    '.opt:disabled{opacity:.4;cursor:default;background:transparent}'+
    'article{max-width:var(--mw,68ch);margin:0 auto;padding:32px 20px 96px;font-family:var(--ff);'+
      'font-size:var(--fs,19px);line-height:1.7;overflow-wrap:break-word}'+
    'h1.title{font:700 1.7em/1.25 var(--hf);margin:0 0 .4em}'+
    '.byline{font:.75em/1.4 var(--hf);color:var(--quiet);margin:0 0 2em}'+
    'h2,h3,h4,h5,h6{font-family:var(--hf);line-height:1.3;margin:1.8em 0 .6em}'+
    'h2{font-size:1.3em}h3{font-size:1.15em}h4,h5,h6{font-size:1em}'+
    'p{margin:0 0 1.1em}'+
    'a{color:var(--link);text-decoration:underline}'+
    'img{max-width:100%;height:auto;display:block;margin:1.2em auto}'+
    'p img{display:inline;margin:0}'+
    'figure{margin:1.5em 0}'+
    'figcaption{font:.75em/1.4 var(--hf);color:var(--quiet);text-align:center}'+
    'blockquote{margin:1.2em 0;padding:.1em 1.2em;border-inline-start:3px solid rgba(128,128,128,.5)}'+
    'pre{overflow:auto;padding:14px 16px;background:rgba(128,128,128,.14);border-radius:6px;font:.75em/1.5 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;margin:1.2em 0}'+
    'code{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:.9em;background:rgba(128,128,128,.14);padding:.1em .3em;border-radius:3px}'+
    'pre code{background:none;padding:0;font-size:inherit}'+
    'ul,ol{margin:0 0 1.1em;padding-inline-start:1.6em}li{margin:.3em 0}'+
    'hr{border:0;border-top:1px solid rgba(128,128,128,.4);margin:2em 0}';
  var scroller=D.createElement('div');
  scroller.className='scroller';
  var bar=D.createElement('div');
  bar.className='bar';
  function button(cls,label,aria){
    var b=D.createElement('button');
    b.type='button';
    b.className=cls;
    b.textContent=label;
    if(aria) b.setAttribute('aria-label',aria);
    return b;
  }
  var btn=button('back',)JS") + content_scripts_detail::js_literal(back_label) + R"JS(,'');
  var ctl=D.createElement('div');
  ctl.className='ctl';
  ctl.setAttribute('role','group');
  ctl.setAttribute('aria-label','Reading options');
  var bSmaller=button('opt','A\u2212','Smaller text');
  var bLarger=button('opt','A+','Larger text');
  var bNarrow=button('opt','Narrow','Narrower lines');
  var bWide=button('opt','Wide','Wider lines');
  var bFont=button('opt','');
  var bColors=button('opt','');
  bFont.style.minWidth='11em';
  bColors.style.minWidth='11em';
  ctl.appendChild(bSmaller); ctl.appendChild(bLarger); ctl.appendChild(bNarrow); ctl.appendChild(bWide);
  ctl.appendChild(bFont); ctl.appendChild(bColors);
  bar.appendChild(btn);
  bar.appendChild(ctl);
  // Text size and line length (5 steps each), font and colours: the look from Settings, changed here for this website in
  // this tab (storage may be denied).
  var SIZES=[)JS" + sizes + R"JS(],WIDTHS=[)JS" + widths + R"JS(],KEY_S='__horeyeus_reader_size',KEY_W='__horeyeus_reader_width';
  var FONTS=['serif','sans','mono'],FONT_NAMES=['Serif','Sans serif','Monospace'],KEY_F='__horeyeus_reader_font';
  var COLORS=['auto','light','sepia','dark'],COLOR_NAMES=['System','Light','Sepia','Dark'],KEY_C='__horeyeus_reader_colors';
  function load(k,d){
    try{
      var v=parseInt(W.sessionStorage.getItem(k),10);
      if(v>=0&&v<=4) return v;
    }catch(_){}
    return d;
  }
  function loadWord(k,words,d){
    try{
      var v=words.indexOf(W.sessionStorage.getItem(k));
      if(v>=0) return v;
    }catch(_){}
    return d;
  }
  function save(k,v){ try{ W.sessionStorage.setItem(k,String(v)); }catch(_){} }
  var si=load(KEY_S,)JS" + std::to_string(look.size) + R"JS(),wi=load(KEY_W,)JS" + std::to_string(look.width) + R"JS();
  var fi=loadWord(KEY_F,FONTS,)JS" + std::to_string(reader_look::font_index(look.font)) + R"JS();
  var ci=loadWord(KEY_C,COLORS,)JS" + std::to_string(reader_look::colors_index(look.colors)) + R"JS();
  function applyView(){
    scroller.style.setProperty('--fs',SIZES[si]+'px');
    scroller.style.setProperty('--mw',WIDTHS[wi]+'ch');
    scroller.setAttribute('data-font',FONTS[fi]);
    scroller.setAttribute('data-colors',COLORS[ci]);
    bFont.textContent='Font: '+FONT_NAMES[fi];
    bFont.setAttribute('aria-label','Font: '+FONT_NAMES[fi]+'. Press for the next font.');
    bColors.textContent='Colours: '+COLOR_NAMES[ci];
    bColors.setAttribute('aria-label','Colours: '+COLOR_NAMES[ci]+'. Press for the next colours.');
    bSmaller.disabled=si<=0; bLarger.disabled=si>=4;
    bNarrow.disabled=wi<=0; bWide.disabled=wi>=4;
  }
  function step(which,d){
    if(which==='s') si=Math.max(0,Math.min(4,si+d)); else wi=Math.max(0,Math.min(4,wi+d));
    save(which==='s'?KEY_S:KEY_W,which==='s'?si:wi);
    applyView();
  }
  bFont.addEventListener('click',function(){ fi=(fi+1)%FONTS.length; save(KEY_F,FONTS[fi]); applyView(); },false);
  bColors.addEventListener('click',function(){ ci=(ci+1)%COLORS.length; save(KEY_C,COLORS[ci]); applyView(); },false);
  bSmaller.addEventListener('click',function(){ step('s',-1); },false);
  bLarger.addEventListener('click',function(){ step('s',1); },false);
  bNarrow.addEventListener('click',function(){ step('w',-1); },false);
  bWide.addEventListener('click',function(){ step('w',1); },false);
  applyView();
  var article=D.createElement('article');
  var h=D.createElement('h1');
  h.className='title';
  h.textContent=title;
  article.appendChild(h);
  if(byline){
    var by=D.createElement('p');
    by.className='byline';
    by.textContent=byline;
    article.appendChild(by);
  }
  article.appendChild(content);
  scroller.appendChild(bar);
  scroller.appendChild(article);
  root.appendChild(st);
  root.appendChild(scroller);
  var prevOv=html.style.getPropertyValue('overflow'),prevPr=html.style.getPropertyPriority('overflow');
  var prevInert=false;
  try{ prevInert=!!body.inert; }catch(_){}
  function onKey(e){
    try{ if(e.key==='Escape'&&!e.defaultPrevented){ e.preventDefault(); close(); } }catch(_){}
  }
  function close(){
    try{ W.removeEventListener('keydown',onKey,true); }catch(_){}
    try{ if(host.parentNode) host.parentNode.removeChild(host); }catch(_){}
    try{
      html.style.removeProperty('overflow');
      if(prevOv) html.style.setProperty('overflow',prevOv,prevPr);
    }catch(_){}
    try{ body.inert=prevInert; }catch(_){}
  }
  btn.addEventListener('click',function(e){ e.preventDefault(); close(); },false);
  host.addEventListener('__horeyeus_reader_close',close,false);
  W.addEventListener('keydown',onKey,true);
  html.appendChild(host);
  try{ html.style.setProperty('overflow','hidden','important'); }catch(_){}
  try{ body.inert=true; }catch(_){}
  try{ btn.focus({preventScroll:true}); }catch(_){}
  return true;
}catch(_){ return false; }
})();)JS";
}

}  // namespace content_scripts_detail

inline std::string reader_extract_js(const std::string& back_label = "Back to page", const reader_look::Look& look = {},
                                     bool may_close = true) {
    return std::string("(function(){\nvar W=window,D=document;") + content_scripts_detail::article_js_part1() +
           content_scripts_detail::article_js_part2() +
           R"JS(
try{
  if(W.top!==W) return false;
  var old=D.getElementById('__horeyeus_reader_root');
  if(old){
    if(!)JS" + (may_close ? "true" : "false") + R"JS() return true;
    old.dispatchEvent(new Event('__horeyeus_reader_close'));
    return old.parentNode?false:'closed';
  }
  var A=extractArticle();
  if(!A) return false;
)JS" + content_scripts_detail::reader_js_part3(back_label, look);
}

// ==================== A62: VIDEO SPEED KEYS ====================
// "[" slower, "]" faster (steps of 0.25, range 0.25..4), "\" back to 1. Acts on the video that is
// playing (the one that was last interacted with when several play) or else on the last video the
// user played or clicked; with no such video, while typing in a field, with Ctrl/Alt/Meta held
// (AltGr is allowed, some keyboards need it for "[" and "]") or when the page already handled the key,
// the key is left completely alone. Shows a 1 s "1.5x" toast inside a closed shadow root with
// aria-live. Unlike the other scripts it does not stop at frames: inject it into every frame so
// embedded players work too (each frame handles its own videos only).
inline std::string video_speed_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.__horeyeusVideoSpeed) return;
  W.__horeyeusVideoSpeed=true;
  var last=null,toastHost=null,toastText=null,toastTimer=0;
  function noteVideo(e){
    try{
      var t=e.target;
      if(t&&t.localName==='video') last=t;
      else if(t&&t.closest){ var v=t.closest('video'); if(v) last=v; }
    }catch(_){}
  }
  D.addEventListener('play',noteVideo,true);
  D.addEventListener('playing',noteVideo,true);
  D.addEventListener('pointerdown',noteVideo,true);
  D.addEventListener('click',noteVideo,true);
  function editable(el){
    try{
      if(!el||el.nodeType!==1) return false;
      var t=(el.tagName||'').toUpperCase();
      if(t==='INPUT'||t==='TEXTAREA'||t==='SELECT') return true;
      if(el.isContentEditable) return true;
      var role=el.getAttribute&&el.getAttribute('role');
      return role==='textbox'||role==='combobox'||role==='searchbox';
    }catch(_){ return true; }
  }
  function typing(e){
    try{
      if(D.designMode==='on') return true;
      var path=e.composedPath?e.composedPath():[];
      if(path.length&&editable(path[0])) return true;
      if(editable(e.target)) return true;
      var a=D.activeElement,g=0;
      while(a&&g++<20){ if(editable(a)) return true; a=a.shadowRoot?a.shadowRoot.activeElement:null; }
    }catch(_){ return true; }
    return false;
  }
  function usable(v){
    try{ return v&&v.isConnected&&v.getClientRects().length>0; }catch(_){ return false; }
  }
  function pick(){
    var vs=D.getElementsByTagName('video'),playing=[];
    for(var i=0;i<vs.length;i++){
      var v=vs[i];
      if(!v.paused&&!v.ended&&v.readyState>2&&usable(v)) playing.push(v);
    }
    if(playing.length){
      if(last&&playing.indexOf(last)>=0) return last;
      var best=playing[0],area=0;
      for(var j=0;j<playing.length;j++){
        var r=playing[j].getBoundingClientRect(),a2=r.width*r.height;
        if(a2>area){ area=a2; best=playing[j]; }
      }
      return best;
    }
    return usable(last)?last:null;
  }
  function label(rate){ return String(+rate.toFixed(2))+'\u00d7'; }
  function showToast(text){
    try{
      if(!toastHost){
        toastHost=D.createElement('div');
        toastHost.setAttribute('style','all:initial!important;position:fixed!important;left:50%!important;bottom:12%!important;'+
          'transform:translateX(-50%)!important;z-index:2147483647!important;pointer-events:none!important;display:block!important;');
        var sr=toastHost.attachShadow({mode:'closed'});
        var st=D.createElement('style');
        st.textContent='.t{font:600 18px/1 system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif;color:#fff;background:rgba(20,20,20,.82);'+
          'padding:10px 16px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,.35)}';
        toastText=D.createElement('div');
        toastText.className='t';
        toastText.setAttribute('role','status');
        toastText.setAttribute('aria-live','polite');
        sr.appendChild(st);
        sr.appendChild(toastText);
      }
      toastText.textContent=text;
      var fs=D.fullscreenElement||D.webkitFullscreenElement;
      var parent=(fs&&fs.localName!=='video'&&fs.nodeType===1)?fs:D.documentElement;
      if(toastHost.parentNode!==parent) parent.appendChild(toastHost);
      if(toastTimer) W.clearTimeout(toastTimer);
      toastTimer=W.setTimeout(function(){
        toastTimer=0;
        try{ if(toastHost&&toastHost.parentNode) toastHost.parentNode.removeChild(toastHost); }catch(_){}
      },1000);
    }catch(_){}
  }
  W.addEventListener('keydown',function(e){
    try{
      var k=e.key;
      if(k!=='['&&k!==']'&&k!=='\\') return;
      if(e.defaultPrevented||e.isComposing) return;
      var altGr=false;
      try{ altGr=!!(e.getModifierState&&e.getModifierState('AltGraph')); }catch(_){}
      if((e.ctrlKey||e.altKey||e.metaKey)&&!altGr) return;
      if(typing(e)) return;
      var v=pick();
      if(!v) return;
      var rate;
      if(k==='\\') rate=1;
      else rate=Math.min(4,Math.max(0.25,Math.round((v.playbackRate+(k===']'?0.25:-0.25))*4)/4));
      e.preventDefault();
      last=v;
      v.playbackRate=rate;
      showToast(label(v.playbackRate));
    }catch(_){}
  },false);
}catch(_){}
})();)JS";
}

// ==================== A72: HIDE-ELEMENT PICKER ====================
// True when `s` can be written in front of "{display:none!important}" without breaking the rule or
// the style sheet: not empty, at most 1000 bytes, no '{' '}' '<', no comment markers, no control
// characters, no at-rule, and brackets, parentheses and quotes balanced.
inline bool hide_selector_is_safe(const std::string& s) {
    if (s.empty() || s.size() > 1000) return false;
    size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos || s[first] == '@') return false;
    if (s.find("*/") != std::string::npos || s.find("/*") != std::string::npos) return false;
    std::string stack;
    char quote = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 || c == 0x7f || c == '{' || c == '}' || c == '<') return false;
        if (c == '\\') { ++i; continue; }
        if (quote) { if (c == static_cast<unsigned char>(quote)) quote = 0; continue; }
        if (c == '"' || c == '\'') { quote = static_cast<char>(c); continue; }
        if (c == '(' || c == '[') stack.push_back(static_cast<char>(c));
        else if (c == ')') { if (stack.empty() || stack.back() != '(') return false; stack.pop_back(); }
        else if (c == ']') { if (stack.empty() || stack.back() != '[') return false; stack.pop_back(); }
    }
    return !quote && stack.empty();
}

// "sel1,sel2{display:none!important}" for the selectors the user hid on a site. Selectors that are
// not safe (see hide_selector_is_safe) are dropped; with none left the result is empty.
inline std::string element_hide_css(const std::vector<std::string>& selectors) {
    std::string list;
    for (const std::string& sel : selectors) {
        if (!hide_selector_is_safe(sel)) continue;
        if (!list.empty()) list += ',';
        list += sel;
    }
    return list.empty() ? std::string() : list + "{display:none!important}";
}

// Starts the picker (evaluates to true; false when it cannot run). The element under the mouse gets an
// outline drawn by a separate overlay (the page's elements are not touched), a click picks it (mouse
// and pointer events are kept from the page while the picker runs) and Escape cancels. A pick posts
//   hide-element:{"host":"<hostname>","selector":"<css selector>"}
// and hides the element at once through its inline style. The selector is short and stable: an id when
// unique and not auto-generated looking, else tag plus up to two stable classes and nth-of-type steps,
// at most 300 characters and never containing { } < or */ (no message is posted when none is found).
inline std::string element_picker_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return false;
  if(W.__horeyeusPicker) return true;
  W.__horeyeusPicker=true;
  var host=D.createElement('div');
  host.setAttribute('style','all:initial!important;position:fixed!important;top:0!important;left:0!important;width:0!important;height:0!important;'+
    'z-index:2147483647!important;pointer-events:none!important;display:block!important;');
  var sr=host.attachShadow({mode:'closed'});
  var st=D.createElement('style');
  st.textContent='.o{position:fixed;box-sizing:border-box;border:2px solid #d4380d;background:rgba(212,56,13,.12);pointer-events:none;display:none}'+
    '.l{position:fixed;left:8px;bottom:8px;font:12px/1.3 system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif;color:#fff;background:rgba(20,20,20,.85);'+
    'padding:4px 8px;border-radius:6px;pointer-events:none}';
  var box=D.createElement('div'); box.className='o';
  var tag=D.createElement('div'); tag.className='l'; tag.textContent='Esc';
  sr.appendChild(st); sr.appendChild(box); sr.appendChild(tag);
  D.documentElement.appendChild(host);
  var cur=null;
  function pickable(el){
    return el&&el.nodeType===1&&el!==D.body&&el!==D.documentElement&&el!==host&&!host.contains(el);
  }
  function esc(s){
    try{ if(W.CSS&&W.CSS.escape) return W.CSS.escape(s); }catch(_){}
    return String(s).replace(/[^A-Za-z0-9_\u00a0-\uffff-]/g,function(c){ return '\\'+c; });
  }
  var AUTO_ID=/(\d{3,}|[0-9a-f]{8,}|^(ember|react|radix|headlessui|mui)|__|(^|[-_])(uid|uuid|guid|random)|[a-z]+-(?=[a-z0-9]*\d)[a-z0-9]{6,}$)/i;
  function stableId(id){
    if(!id||!/^[A-Za-z][A-Za-z0-9_-]{0,40}$/.test(id)||AUTO_ID.test(id)) return false;
    try{ return D.querySelectorAll('#'+esc(id)).length===1; }catch(_){ return false; }
  }
  var STATE=/^(active|hover|focus|focused|open|opened|close|closed|show|shown|visible|hidden|selected|current|loaded|loading|disabled|enabled|is-[a-z-]+|has-[a-z-]+|js-[a-z-]+)$/i;
  var AUTO_CLS=/(\d{3,}|^(css|sc|jsx|svelte|ember|styled|emotion|chakra|mui|Mui|_)[-_]|[a-z][A-Z]{2,}[a-z]|^[a-z]{1,2}\d|__(?=[A-Za-z0-9]*(\d|[a-z][A-Z]))[A-Za-z0-9]{5,}$)/;
  function stableClasses(el){
    var out=[],list=el.classList||[];
    for(var i=0;i<list.length&&out.length<2;i++){
      var c=list[i];
      if(!/^[A-Za-z][A-Za-z0-9_-]{1,30}$/.test(c)||STATE.test(c)||AUTO_CLS.test(c)||c.indexOf('horeyeus')>=0) continue;
      out.push('.'+esc(c));
    }
    return out.join('');
  }
  function segment(el){
    var seg=el.localName+stableClasses(el);
    var par=el.parentElement;
    if(par){
      var same=0,idx=0;
      for(var c=par.firstElementChild;c;c=c.nextElementSibling){
        if(c.localName===el.localName){ same++; if(c===el) idx=same; }
      }
      var cls=seg.length>el.localName.length;
      var unique=false;
      if(cls){
        try{ unique=par.querySelectorAll(':scope > '+seg).length===1; }catch(_){ unique=false; }
      }else unique=same===1;
      if(!unique) seg+=':nth-of-type('+idx+')';
    }
    return seg;
  }
  function bad(s){ return /[{}<]|\*\//.test(s)||/[\u0000-\u001f\u007f]/.test(s); }
  function selectorFor(el){
    var parts=[],node=el,depth=0;
    while(node&&node.nodeType===1&&node!==D.documentElement&&depth<10){
      if(stableId(node.id)){ parts.unshift('#'+esc(node.id)); break; }
      if(node===D.body){ parts.unshift('body'); break; }
      parts.unshift(segment(node));
      var sel=parts.join(' > ');
      try{
        var m=D.querySelectorAll(sel);
        if(m.length===1&&m[0]===el){ if(sel.length<=300&&!bad(sel)) return sel; }
      }catch(_){}
      node=node.parentElement; depth++;
    }
    var full=parts.join(' > ');
    try{
      var m2=D.querySelectorAll(full);
      if(m2.length===1&&m2[0]===el&&full.length<=300&&!bad(full)) return full;
    }catch(_){}
    return '';
  }
  function post(m){
    try{
      var h=W.webkit&&W.webkit.messageHandlers&&W.webkit.messageHandlers.horeyeus;
      if(h) h.postMessage(String(m));
    }catch(_){}
  }
  function stop(){
    ['mousemove','mouseover','mousedown','mouseup','click','dblclick','auxclick','contextmenu','pointerdown','pointerup','touchstart','touchend']
      .forEach(function(n){ try{ W.removeEventListener(n,onEvt,true); }catch(_){} });
    try{ W.removeEventListener('keydown',onKey,true); }catch(_){}
    try{ W.removeEventListener('scroll',onScroll,true); }catch(_){}
    try{ if(host.parentNode) host.parentNode.removeChild(host); }catch(_){}
    W.__horeyeusPicker=false;
  }
  function outline(el){
    cur=el;
    if(!pickable(el)){ box.style.display='none'; return; }
    var r=el.getBoundingClientRect();
    box.style.display='block';
    box.style.left=r.left+'px'; box.style.top=r.top+'px';
    box.style.width=r.width+'px'; box.style.height=r.height+'px';
  }
  function onScroll(){ if(cur&&cur.isConnected) outline(cur); }
  function onEvt(e){
    try{
      var t=e.target;
      if(e.type==='mousemove'||e.type==='mouseover'){
        outline(t);
        return;
      }
      e.preventDefault();
      e.stopImmediatePropagation();
      if(e.type!=='click') return;
      if(!pickable(t)) return;
      var sel=selectorFor(t);
      stop();
      try{ t.style.setProperty('display','none','important'); }catch(_){}
      if(sel) post('hide-element:'+JSON.stringify({host:String(W.location.hostname||''),selector:sel}));
    }catch(_){ stop(); }
  }
  function onKey(e){
    try{
      if(e.key==='Escape'){ e.preventDefault(); e.stopImmediatePropagation(); stop(); }
    }catch(_){}
  }
  ['mousemove','mouseover','mousedown','mouseup','click','dblclick','auxclick','contextmenu','pointerdown','pointerup','touchstart','touchend']
    .forEach(function(n){ W.addEventListener(n,onEvt,true); });
  W.addEventListener('keydown',onKey,true);
  W.addEventListener('scroll',onScroll,true);
  return true;
}catch(_){ return false; }
})();)JS";
}

// ==================== A82: SEARCH FORM INFO ====================
// Evaluates to a JSON string describing the search form of the focused text or search input:
//   {"action":"<absolute http(s) URL>","method":"get|post","field":"<input name>","others":[["name","value"],...]}
// or to null when the focused element is not a named text/search/url-less input inside a form (or the
// form action is not http or https). `others` holds the other submittable fields of the form with their
// values; password, file, button and image fields are left out completely, as is any field whose
// name or id looks like a secret (csrf, xsrf, token, auth, session, key, nonce, secret, pass, signature)
// and hidden or long values that look like random tokens. Reads nothing else and sends nothing itself.
inline std::string search_form_info_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return null;
  var el=D.activeElement;
  if(!el||el.localName!=='input') return null;
  var type=(el.getAttribute('type')||'text').toLowerCase();
  if(type!=='text'&&type!=='search') return null;
  var form=el.form;
  if(!form||!el.name) return null;
  var raw=form.getAttribute('action');
  var action;
  try{ action=new URL(raw===null?'':raw,D.baseURI).href; }catch(_){ return null; }
  if(!/^https?:/i.test(action)) return null;
  var method=String(form.getAttribute('method')||'get').toLowerCase();
  if(method!=='post') method='get';
  var SECRET=/(csrf|xsrf|token|auth|session|key|nonce|secret|pass|signature|captcha|otp|jwt|sid$)/i;
  var others=[],els=form.elements;
  for(var i=0;i<els.length&&others.length<50;i++){
    var f=els[i];
    try{
      if(f===el||!f.name||f.disabled) continue;
      var tag=f.localName,t=(f.getAttribute('type')||'').toLowerCase();
      if(tag==='input'&&/^(password|file|button|image|submit|reset)$/.test(t)) continue;
      if(tag==='button'||tag==='fieldset'||tag==='object'||tag==='output') continue;
      if(SECRET.test(f.name)||SECRET.test(f.id||'')) continue;
      if((tag==='input'&&(t==='checkbox'||t==='radio'))&&!f.checked) continue;
      var v=String(f.value===undefined?'':f.value);
      if(v.length>200) continue;
      if(t==='hidden'&&(v.length>=24&&/^[A-Za-z0-9+\/=_.-]+$/.test(v))) continue;
      others.push([f.name,v]);
    }catch(_){}
  }
  return JSON.stringify({action:action,method:method,field:el.name,others:others});
}catch(_){ return null; }
})();)JS";
}

// ==================== A83: LINK TO HIGHLIGHTED TEXT ====================
// Evaluates to the page URL without its old fragment plus "#:~:text=" and the percent-encoded selection
// (the whole text up to 300 characters, else "first five words,last five words"), or to null when
// nothing is selected. Top frame only.
inline std::string text_fragment_url_js() {
    return R"JS((function(){
try{
  var W=window;
  if(W.top!==W) return null;
  var sel=W.getSelection&&W.getSelection();
  if(!sel||sel.rangeCount<1||sel.isCollapsed) return null;
  var text=String(sel.toString()).replace(/\s+/g,' ').trim();
  if(!text) return null;
  function enc(s){
    return encodeURIComponent(s).replace(/-/g,'%2D').replace(/!/g,'%21').replace(/'/g,'%27')
      .replace(/\(/g,'%28').replace(/\)/g,'%29').replace(/\*/g,'%2A').replace(/~/g,'%7E');
  }
  var frag;
  if(text.length<=300) frag=enc(text);
  else{
    var words=text.split(' ');
    frag=enc(words.slice(0,5).join(' '))+','+enc(words.slice(-5).join(' '));
  }
  var base=String(W.location.href).split('#')[0];
  return base+'#:~:text='+frag;
}catch(_){ return null; }
})();)JS";
}

// Runs on load. When the URL carries a ":~:text=" directive that the engine did not handle (a
// handled directive is removed from location.hash by the engine, so nothing is left to find), it
// looks the text up with a TreeWalker over the visible text, scrolls it to the middle of the window and
// wraps it in temporary <mark> elements that the next click removes again. Tries again for up to 3 s
// while the page is still building. Supports "text", "start,end" and the prefix-,start,end,-suffix form
// (prefix and suffix are ignored). Matching is case-insensitive and ignores white-space differences.
inline std::string text_fragment_scroll_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return;
  if(W.__horeyeusTextFragment) return;
  var h=String(W.location.hash||'');
  var at=h.indexOf(':~:text=');
  if(at<0) return;
  W.__horeyeusTextFragment=true;
  var spec=h.slice(at+8).split('&')[0];
  var parts=spec.split(',').map(function(p){ try{ return decodeURIComponent(p.replace(/\+/g,' ')); }catch(_){ return ''; } });
  if(parts.length&&/-$/.test(spec.split(',')[0])) parts.shift();
  var sp=spec.split(',');
  if(sp.length>1&&/^-/.test(sp[sp.length-1])) parts.pop();
  parts=parts.map(function(p){ return p.replace(/\s+/g,' ').trim().toLowerCase(); }).filter(Boolean);
  if(!parts.length) return;
  var startText=parts[0],endText=parts.length>1?parts[parts.length-1]:'';
  var MAXLEN=2000000,SKIP={script:1,style:1,noscript:1,template:1,textarea:1,select:1,option:1,svg:1};
  function visibleParent(n){
    for(var p=n.parentElement;p;p=p.parentElement){
      if(SKIP[p.localName]===1||p.hidden) return false;
      if(p.localName==='mark'&&p.hasAttribute('data-horeyeus-tf')) return false;
    }
    return true;
  }
  function build(){
    var text='',map=[];
    var w=D.createTreeWalker(D.body,4,null,false),n,prevSpace=true;
    while((n=w.nextNode())){
      if(text.length>MAXLEN) break;
      if(!visibleParent(n)) continue;
      var v=n.nodeValue;
      for(var i=0;i<v.length;i++){
        var c=v.charAt(i);
        if(/\s/.test(c)){ if(prevSpace) continue; c=' '; prevSpace=true; }
        else prevSpace=false;
        text+=c.toLowerCase();
        map.push(n,i);
      }
    }
    return {text:text,map:map};
  }
  var marks=[];
  function wrap(node,from,to){
    try{
      var tn=node;
      if(from>0) tn=tn.splitText(from);
      if(to-from<tn.nodeValue.length) tn.splitText(to-from);
      var m=D.createElement('mark');
      m.setAttribute('data-horeyeus-tf','1');
      m.setAttribute('style','background:#ffe58f !important;color:#000 !important;');
      tn.parentNode.insertBefore(m,tn);
      m.appendChild(tn);
      marks.push(m);
    }catch(_){}
  }
  function highlight(idxA,idxB,map){
    // collect (node, from, to) runs first, then wrap them, because wrapping splits nodes
    var runs=[],i=idxA;
    while(i<=idxB){
      var node=map[2*i],from=map[2*i+1],to=from+1,j=i+1;
      while(j<=idxB&&map[2*j]===node){ to=map[2*j+1]+1; j++; }
      runs.push([node,from,to]);
      i=j;
    }
    for(var r=runs.length-1;r>=0;r--) wrap(runs[r][0],runs[r][1],runs[r][2]);
    marks.reverse();
  }
  function attempt(){
    var b=build(),t=b.text;
    var s=t.indexOf(startText);
    if(s<0) return false;
    var e=s+startText.length-1;
    if(endText){
      var f=t.indexOf(endText,s+startText.length);
      if(f<0) return false;
      e=f+endText.length-1;
    }
    highlight(s,e,b.map);
    if(marks.length){
      try{ marks[0].scrollIntoView({block:'center',inline:'nearest'}); }catch(_){ try{ marks[0].scrollIntoView(); }catch(__){} }
      D.addEventListener('click',clear,true);
      return true;
    }
    return false;
  }
  function clear(){
    try{ D.removeEventListener('click',clear,true); }catch(_){}
    for(var i=0;i<marks.length;i++){
      var m=marks[i],p=m.parentNode;
      if(!p) continue;
      while(m.firstChild) p.insertBefore(m.firstChild,m);
      p.removeChild(m);
      try{ p.normalize(); }catch(_){}
    }
    marks=[];
  }
  var tries=0;
  function loop(){
    try{
      if(attempt()) return;
      if(++tries<10) W.setTimeout(loop,300);
    }catch(_){}
  }
  if(D.readyState==='complete') loop();
  else W.addEventListener('load',function(){ loop(); },{once:true});
}catch(_){}
})();)JS";
}

// ==================== A92: PRINT ONLY THE SELECTION ====================
// Prints the selected content alone. Evaluates to false when nothing is selected, else to true once the
// print has been started. The selection is cloned into a hidden, sandboxed same-origin iframe
// (allow-same-origin and allow-modals only, so no script can run in it); scripts, frames, plugins,
// form controls, event-handler attributes, srcdoc, javascript: URLs and style/link/base/meta elements
// are removed from the clone first. The iframe is removed after printing (afterprint, with a 2 minute
// fallback). Top frame only.
inline std::string print_selection_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return false;
  var sel=W.getSelection&&W.getSelection();
  if(!sel||sel.rangeCount<1||sel.isCollapsed||!String(sel.toString()).trim()) return false;
  if(W.__horeyeusPrintSel) return true;
  var frags=[];
  for(var i=0;i<sel.rangeCount&&i<20;i++){ try{ frags.push(sel.getRangeAt(i).cloneContents()); }catch(_){} }
  if(!frags.length) return false;
  W.__horeyeusPrintSel=true;
  var DROP={script:1,style:1,link:1,base:1,meta:1,iframe:1,frame:1,frameset:1,object:1,embed:1,applet:1,noscript:1,template:1,
    form:1,input:1,button:1,select:1,textarea:1,audio:1,video:1,canvas:1,svg:1,math:1,dialog:1,title:1,head:1};
  var URLATTR={href:1,src:1,action:1,formaction:1,poster:1,data:1,background:1,'xlink:href':1};
  function clean(root){
    var all=root.querySelectorAll('*');
    for(var i=all.length-1;i>=0;i--){
      var el=all[i];
      if(!el.parentNode) continue;
      if(DROP[el.localName]===1){ el.parentNode.removeChild(el); continue; }
      var attrs=el.attributes;
      for(var a=attrs.length-1;a>=0;a--){
        var name=attrs[a].name.toLowerCase(),val=String(attrs[a].value);
        if(name.indexOf('on')===0||name==='srcdoc'||name==='ping'){ el.removeAttribute(attrs[a].name); continue; }
        if(URLATTR[name]===1&&/^\s*(javascript|vbscript|data:text)/i.test(val.replace(/[\u0000-\u0020]+/g,''))) el.removeAttribute(attrs[a].name);
      }
    }
  }
  var ifr=D.createElement('iframe');
  ifr.setAttribute('sandbox','allow-same-origin allow-modals');
  ifr.setAttribute('aria-hidden','true');
  ifr.setAttribute('tabindex','-1');
  ifr.setAttribute('style','position:fixed!important;right:0!important;bottom:0!important;width:0!important;height:0!important;border:0!important;visibility:hidden!important;');
  var finished=false;
  function cleanup(){
    if(finished) return;
    finished=true;
    try{ if(ifr.parentNode) ifr.parentNode.removeChild(ifr); }catch(_){}
    W.__horeyeusPrintSel=false;
  }
  ifr.addEventListener('load',function(){
    try{
      var idoc=ifr.contentDocument,iw=ifr.contentWindow;
      if(!idoc||!iw||!idoc.body){ cleanup(); return; }
      var base=idoc.createElement('base');
      base.setAttribute('href',D.baseURI);
      idoc.head.appendChild(base);
      var st=idoc.createElement('style');
      st.textContent='body{margin:0;font:12pt/1.5 Georgia,"Times New Roman",serif;color:#000;background:#fff}'+
        'img{max-width:100%;height:auto}pre{white-space:pre-wrap}a{color:inherit}';
      idoc.head.appendChild(st);
      for(var f=0;f<frags.length;f++){
        var wrap=idoc.createElement('div');
        wrap.appendChild(idoc.importNode(frags[f],true));
        clean(wrap);
        idoc.body.appendChild(wrap);
      }
      iw.addEventListener('afterprint',cleanup);
      W.setTimeout(cleanup,120000);
      var imgs=idoc.images,pending=0,fired=false;
      function go(){
        if(fired) return;
        fired=true;
        try{ iw.focus(); iw.print(); }catch(_){ cleanup(); }
      }
      for(var k=0;k<imgs.length;k++){
        if(!imgs[k].complete){ pending++; imgs[k].addEventListener('load',function(){ if(--pending<=0) go(); }); imgs[k].addEventListener('error',function(){ if(--pending<=0) go(); }); }
      }
      if(!pending) go(); else W.setTimeout(go,2000);
    }catch(_){ cleanup(); }
  });
  ifr.srcdoc='<!doctype html><html><head><meta charset="utf-8"></head><body></body></html>';
  D.documentElement.appendChild(ifr);
  return true;
}catch(_){ return false; }
})();)JS";
}

// ==================== A93: COPY PAGE AS MARKDOWN ====================
// Evaluates to the main article as a Markdown string (title as "#", byline in italics, headings,
// paragraphs, links [text](url) with brackets escaped, lists, quotes, fenced code, images
// ![alt](src)) or to null when the page has no article. It uses the same article finder as the reader
// view (content_scripts_detail::article_js_part1/2), so both agree on what the article is, and reads
// the sanitised copy that finder builds, never the live page. Nothing is shown or changed on the page.
namespace content_scripts_detail {

inline std::string markdown_js_part() {
    return R"JS(
  function mdEsc(t){
    t=String(t).replace(/[\\`*_\[\]<>|]/g,'\\$&');
    return t.replace(/^(\s*)(#|>|[-+]\s|\d+[.)]\s)/,'$1\\$2');
  }
  function mdUrl(u){ return String(u).replace(/ /g,'%20').replace(/\(/g,'%28').replace(/\)/g,'%29').replace(/[\r\n]/g,''); }
  function mdWrap(mark,inner){
    var m=/^(\s*)([\s\S]*?)(\s*)$/.exec(inner);
    if(!m[2]) return inner;
    return m[1]+mark+m[2]+mark+m[3];
  }
  function mdInline(node){
    var out='';
    for(var n=node.firstChild;n;n=n.nextSibling){
      if(n.nodeType===3){ out+=mdEsc(n.nodeValue.replace(/\s+/g,' ')); continue; }
      if(n.nodeType!==1) continue;
      var t=n.localName,inner;
      if(t==='br'){ out+='  \n'; continue; }
      if(t==='img'){ out+='!['+mdEsc(n.getAttribute('alt')||'')+']('+mdUrl(n.getAttribute('src')||'')+')'; continue; }
      if(t==='code'){
        var c=n.textContent,run=0,mx=0,k;
        for(k=0;k<c.length;k++){ if(c.charAt(k)==='`'){ run++; if(run>mx) mx=run; } else run=0; }
        var fence=new Array(mx+2).join('`');
        out+=fence+(c.charAt(0)==='`'||c.charAt(c.length-1)==='`'?' '+c+' ':c)+fence;
        continue;
      }
      inner=mdInline(n);
      if(t==='a'){
        var href=n.getAttribute('href')||'';
        out+=inner.trim()?'['+inner+']('+mdUrl(href)+')':'<'+mdUrl(href)+'>';
      }
      else if(t==='em') out+=mdWrap('*',inner);
      else if(t==='strong') out+=mdWrap('**',inner);
      else if(t==='s') out+=mdWrap('~~',inner);
      else out+=inner;
    }
    return out;
  }
  var MD_BLOCK={p:1,h2:1,h3:1,h4:1,h5:1,h6:1,ul:1,ol:1,blockquote:1,pre:1,figure:1,hr:1};
  function mdBlocks(el){
    var blocks=[],run=document.createElement('p');
    function flush(){
      var s=mdInline(run).trim();
      if(s) blocks.push(s);
      run=document.createElement('p');
    }
    for(var n=el.firstChild;n;n=n.nextSibling){
      if(n.nodeType===3){ run.appendChild(n.cloneNode(false)); continue; }
      if(n.nodeType!==1) continue;
      var t=n.localName;
      if(MD_BLOCK[t]!==1){ run.appendChild(n.cloneNode(true)); continue; }
      flush();
      if(t==='p'){ var s=mdInline(n).trim(); if(s) blocks.push(s); }
      else if(/^h[2-6]$/.test(t)){ var hs=mdInline(n).replace(/\s+/g,' ').trim(); if(hs) blocks.push(new Array(+t.charAt(1)+1).join('#')+' '+hs); }
      else if(t==='ul'||t==='ol'){
        var items=[],num=1;
        for(var li=n.firstElementChild;li;li=li.nextElementSibling){
          if(li.localName!=='li') continue;
          var body=mdBlocks(li).trim();
          if(!body) continue;
          var mark=t==='ul'?'- ':(num++)+'. ';
          var pad=new Array(mark.length+1).join(' ');
          items.push(mark+body.split('\n').map(function(l,i){ return i?(l?pad+l:l):l; }).join('\n'));
        }
        if(items.length) blocks.push(items.join('\n'));
      }
      else if(t==='blockquote'){
        var q=mdBlocks(n).trim();
        if(q) blocks.push(q.split('\n').map(function(l){ return l?'> '+l:'>'; }).join('\n'));
      }
      else if(t==='pre'){
        var code=n.textContent.replace(/\n+$/,''),mx=2,m,re=/`{3,}/g;
        while((m=re.exec(code))) if(m[0].length>mx) mx=m[0].length;
        var f=new Array(mx+2).join('`');
        blocks.push(f+'\n'+code+'\n'+f);
      }
      else if(t==='figure'){
        var parts=[],imgs=n.getElementsByTagName('img');
        for(var i=0;i<imgs.length;i++) parts.push('!['+mdEsc(imgs[i].getAttribute('alt')||'')+']('+mdUrl(imgs[i].getAttribute('src')||'')+')');
        var cap=n.getElementsByTagName('figcaption')[0];
        if(cap&&cap.textContent.trim()) parts.push('*'+mdInline(cap).trim()+'*');
        if(parts.length) blocks.push(parts.join('\n\n'));
      }
      else if(t==='hr') blocks.push('---');
    }
    flush();
    return blocks.join('\n\n');
  }
  var md='# '+mdEsc(A.title.replace(/\s+/g,' '))+'\n\n';
  if(A.byline) md+='*'+mdEsc(A.byline)+'*\n\n';
  md+=mdBlocks(A.content);
  return md.replace(/\n{3,}/g,'\n\n').trim()+'\n';
}catch(_){ return null; }
})();)JS";
}

}  // namespace content_scripts_detail

inline std::string page_to_markdown_js() {
    return std::string("(function(){\nvar W=window,D=document;") + content_scripts_detail::article_js_part1() +
           content_scripts_detail::article_js_part2() +
           R"JS(
try{
  if(W.top!==W) return null;
  var A=extractArticle();
  if(!A) return null;
)JS" + content_scripts_detail::markdown_js_part();
}

// ==================== A100: STRONG PASSWORD OFFER ====================
// When a password input with autocomplete="new-password" (or the second of two password fields in
// one form) gets focus, a small "Use a strong password" button appears under it (closed shadow root,
// neutral styling, removed again on blur, scroll-synced while shown). A click posts
//   password-generate:{"length":20,"symbols":true}
// and defines the one-shot receiver  window.__horeyeusPasswordReceiver(password)  which the browser
// calls with the generated password, e.g. by evaluating
//   window.__horeyeusPasswordReceiver && window.__horeyeusPasswordReceiver("<escaped password>");
// The receiver (valid for 60 s, one call, then deleted) fills the password fields of the same form
// (or the focused field when it has no form) with the native value setter and input/change events;
// fields with autocomplete="current-password" are skipped. It returns true when something was filled.
// The script never reads the value of any field, never submits and never focuses anything. Top frame only.
inline std::string new_password_offer_js() {
    return R"JS((function(){
try{
  var W=window,D=document;
  if(W.top!==W) return;
  if(W.__horeyeusPwOffer) return;
  W.__horeyeusPwOffer=true;
  var host=null,field=null,timer=0;
  function post(m){
    try{
      var h=W.webkit&&W.webkit.messageHandlers&&W.webkit.messageHandlers.horeyeus;
      if(h) h.postMessage(String(m));
    }catch(_){}
  }
  function isPw(el){
    return el&&el.nodeType===1&&el.localName==='input'&&(el.getAttribute('type')||'').toLowerCase()==='password';
  }
  function qualifies(el){
    if(!isPw(el)||el.disabled||el.readOnly) return false;
    var ac=(el.getAttribute('autocomplete')||'').toLowerCase();
    if(ac.indexOf('new-password')>=0) return true;
    if(ac.indexOf('current-password')>=0) return false;
    var form=el.form;
    if(!form) return false;
    var pws=form.querySelectorAll('input[type="password" i]');
    return pws.length===2&&pws[1]===el;
  }
  function removeOffer(){
    try{ if(host&&host.parentNode) host.parentNode.removeChild(host); }catch(_){}
    host=null; field=null;
  }
  function place(){
    try{
      if(!host||!field||!field.isConnected){ removeOffer(); return; }
      var r=field.getBoundingClientRect();
      if(!r.width&&!r.height){ removeOffer(); return; }
      host.style.setProperty('top',Math.round(r.bottom+4)+'px','important');
      host.style.setProperty('left',Math.round(Math.max(4,r.left))+'px','important');
    }catch(_){}
  }
  function fillAll(pw,target){
    var scope=target.form||null,list=[],fields;
    fields=scope?scope.querySelectorAll('input'):[target];
    for(var i=0;i<fields.length;i++){
      var f=fields[i];
      if(!isPw(f)||f.disabled||f.readOnly) continue;
      var ac=(f.getAttribute('autocomplete')||'').toLowerCase();
      if(ac.indexOf('current-password')>=0&&f!==target) continue;
      list.push(f);
    }
    if(list.indexOf(target)<0) list.push(target);
    var n=0,d=Object.getOwnPropertyDescriptor(W.HTMLInputElement.prototype,'value');
    for(var j=0;j<list.length&&j<4;j++){
      var el=list[j];
      try{
        if(d&&d.set) d.set.call(el,pw); else el.value=pw;
        var ev;
        try{ ev=new InputEvent('input',{bubbles:true,composed:true,inputType:'insertReplacementText',data:null}); }
        catch(_){ ev=new Event('input',{bubbles:true}); }
        el.dispatchEvent(ev);
        el.dispatchEvent(new Event('change',{bubbles:true}));
        n++;
      }catch(_){}
    }
    return n>0;
  }
  function arm(target){
    try{ delete W.__horeyeusPasswordReceiver; }catch(_){}
    if(timer){ W.clearTimeout(timer); timer=0; }
    var used=false;
    var receiver=function(pw){
      try{
        if(used||typeof pw!=='string'||pw.length<8||pw.length>256) return false;
        used=true;
        try{ delete W.__horeyeusPasswordReceiver; }catch(_){ W.__horeyeusPasswordReceiver=undefined; }
        if(timer){ W.clearTimeout(timer); timer=0; }
        return fillAll(pw,target);
      }catch(_){ return false; }
    };
    W.__horeyeusPasswordReceiver=receiver;
    timer=W.setTimeout(function(){
      timer=0; used=true;
      try{ if(W.__horeyeusPasswordReceiver===receiver) delete W.__horeyeusPasswordReceiver; }catch(_){}
    },60000);
  }
  function show(el){
    removeOffer();
    field=el;
    host=D.createElement('div');
    host.setAttribute('style','all:initial!important;position:fixed!important;top:0!important;left:0!important;z-index:2147483647!important;display:block!important;');
    var sr=host.attachShadow({mode:'closed'});
    var st=D.createElement('style');
    st.textContent='button{font:12px/1.2 system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif;color:#1d1d1f;background:#f5f5f7;'+
      'border:1px solid #8a8a8f;border-radius:6px;padding:5px 9px;cursor:pointer;box-shadow:0 1px 4px rgba(0,0,0,.25)}'+
      'button:hover,button:focus-visible{background:#e8e8ec}'+
      '@media (prefers-color-scheme:dark){button{color:#f2f2f4;background:#2c2c30;border-color:#6a6a70}button:hover,button:focus-visible{background:#3a3a40}}';
    var b=D.createElement('button');
    b.type='button';
    b.textContent='Use a strong password';
    b.setAttribute('aria-label','Use a strong password');
    // keep focus in the field, so that clicking does not blur it (which would remove this button)
    b.addEventListener('mousedown',function(e){ e.preventDefault(); },false);
    b.addEventListener('click',function(e){
      e.preventDefault();
      var target=field;
      if(!target) return;
      arm(target);
      post('password-generate:'+JSON.stringify({length:20,symbols:true}));
      removeOffer();
    },false);
    sr.appendChild(st);
    sr.appendChild(b);
    D.documentElement.appendChild(host);
    place();
  }
  D.addEventListener('focusin',function(e){
    try{
      var t=e.target;
      if(qualifies(t)) show(t); else if(host&&t!==field) removeOffer();
    }catch(_){}
  },true);
  D.addEventListener('focusout',function(e){
    try{ if(field&&e.target===field) removeOffer(); }catch(_){}
  },true);
  W.addEventListener('scroll',place,{capture:true,passive:true});
  W.addEventListener('resize',place,{passive:true});
}catch(_){}
})();)JS";
}

}  // namespace horeyeus
