#pragma once
// Prowseir built-in Extensions & Themes market (horeyeus://market/) and Forum (horeyeus://forum/)
// (by roman a. s. arco). Rendered locally in the browser's own theme; all data goes through the
// browser's native connection (community_api.hpp) via same-origin /__api/ requests. Server data is
// only ever inserted as text (textContent), never as HTML.

#include "config.hpp"
#include "extensions_manager.hpp"
#include "page_art.hpp"
#include "page_style.hpp"

#include <sstream>
#include <string>

namespace horeyeus {

// ==================== PAGE HELPERS ====================
inline std::string community_escape(const std::string& in) {
    std::string out;
    for (char c : in) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out.push_back(c);
        }
    }
    return out;
}

inline std::string community_page_head(const UserConfig& cfg, const std::string& title) {
    std::ostringstream o;
    o << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      << "<title>" << title << "</title><style>" << page_base_css(cfg.palette())
      // Page-specific rules only; the shared sheet provides cards, buttons, inputs and pills.
      << ".wrap{max-width:1180px}.bar{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-bottom:16px}"
      << ".btn.pri{background:var(--accent);color:var(--accent-fg);border-color:var(--accent)}"
      << ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(300px,1fr));gap:16px}"
      << ".card{display:flex;flex-direction:column;gap:8px;margin-bottom:0}.card h2,.card h3{margin:0;font-size:16px}.desc{flex:1;font-size:14px}"
      << ".meta{display:flex;gap:12px;flex-wrap:wrap;font-size:12px;color:var(--muted)}.acts{display:flex;gap:8px;flex-wrap:wrap}"
      << "pre{white-space:pre-wrap;word-break:break-word;background:var(--bg);border:1px solid var(--border);border-radius:var(--r-ctl);padding:8px;font-size:12px;max-height:240px;overflow:auto;margin:0}"
      << ".msg{padding:12px;border:1px solid var(--border);border-radius:var(--r-ctl);background:var(--panel);margin:12px 0}.err{border-color:var(--danger);color:var(--danger)}"
      << ".reply{border-left:3px solid var(--border);padding:4px 12px;margin:8px 0}.reply.top{border-left-color:var(--accent);display:block;margin:8px 0;border-bottom:0}.empty{margin:12px 0}.empty[hidden]{display:none}"
      << "</style></head><body><main class=\"wrap\">";
    return o.str();
}

inline std::string community_api_js(const UserConfig& cfg) {
    std::string tok;
    for (char c : cfg.bridge_token) if (std::isalnum(static_cast<unsigned char>(c))) tok.push_back(c);
    return "<script>const HX_T='" + tok + "';"
           "function api(ep,params,body){let u='/__api/'+ep+'?t='+HX_T;if(params)u+='&'+params;"
           "if(body)u+='&post=1&body='+encodeURIComponent(JSON.stringify(body));"
           "const read=t=>{let j={};try{j=JSON.parse(t);}catch(_){j={error:'Unexpected reply from horeyeus.com'};}return {status:j&&j.error?400:200,data:j};};"  // the native side always answers; failures carry `error`
           // Windows shows built-in pages as about:blank, which cannot fetch: there the request goes over the bridge.
           "if(location.protocol==='about:')return new Promise(ok=>{const id=++HX_N;HX_Q[id]=ok;post('api_call:'+id+':horeyeus://api'+u);}).then(read);"
           "return fetch(u).then(r=>r.text()).then(read)"
           ".catch(()=>({status:0,data:{error:'Could not reach horeyeus.com'}}));}"
           "let HX_N=0;const HX_Q={};window.__hyApiReply=function(id,t){const f=HX_Q[id];delete HX_Q[id];if(f)f(t);};"
           "const BRIDGE_PREFIX=" + ExtensionsManager::js_string_literal(cfg.bridge_token.empty() ? std::string() : ("@internal:" + cfg.bridge_token + ":")) + ";"
           "function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}"
           "function el(tag,cls,text){const e=document.createElement(tag);if(cls)e.className=cls;if(text!=null)e.textContent=String(text);return e;}"
           "function when(s){if(!s)return '';const d=new Date(s);return isNaN(d)?'':d.toLocaleDateString();}"
           "</script>";
}

// ==================== MARKET PAGE ====================
inline std::string build_market_page_html(const UserConfig& cfg) {
    const bool light = cfg.palette().is_light;
    std::ostringstream o;
    o << community_page_head(cfg, "Extensions &amp; Themes // Prowseir")
      << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/exploring", light, 112, 91)
      << "<div><div class=\"eyebrow\">Prowseir // by roman a. s. arco</div><h1>Extensions &amp; Themes</h1>"
      << "<div class=\"muted\">Built into the browser. Every extension's full source is shown before you install it.</div></div></div>"
      << "<div class=\"acts\"><a class=\"btn\" href=\"horeyeus://settings/?tab=extensions\">Installed extensions</a>"
      << "<a class=\"btn\" href=\"horeyeus://settings/?tab=themes\">Themes &amp; corners</a><a class=\"btn\" href=\"horeyeus://forum/\">Forum</a></div></header>"
      << "<div class=\"bar\"><div class=\"segmented\" role=\"group\" aria-label=\"Category\"><button type=\"button\" class=\"on\" aria-pressed=\"true\" data-cat=\"extension\">Extensions</button><button type=\"button\" aria-pressed=\"false\" data-cat=\"theme\">Themes</button></div>"
      << "<input id=\"q\" type=\"search\" placeholder=\"Search name, author or site\" style=\"flex:1;min-width:200px\">"
      << "<select id=\"sort\"><option value=\"downloads\">Most downloaded</option><option value=\"rating\">Top rated</option><option value=\"newest\">Newest</option></select></div>"
      << "<div id=\"status\" class=\"msg\">Loading&hellip;</div>"
      << "<div id=\"none\" class=\"empty\" hidden>" << art::img("empty/extensions", light, 220, 132) << "<p class=\"empty-title\">Nothing here yet</p><p class=\"muted\">Try another search or category.</p></div>"
      << "<div id=\"fail\" class=\"empty\" hidden>" << art::img("error/disconnected", light, 220, 132) << "<p class=\"empty-title\">The market did not load</p><p class=\"muted\" id=\"fail-why\"></p><button type=\"button\" class=\"btn\" onclick=\"load()\">Try again</button></div>"
      << "<div id=\"list\" class=\"grid\"></div>"
      << "</main>" << community_api_js(cfg) << R"JS(<script>
let cat='extension',timer=0;
const $=s=>document.querySelector(s);
function load(){
  const st=$('#status');st.hidden=false;st.className='msg';st.textContent='Loading...';
  $('#none').hidden=true;$('#fail').hidden=true;
  const p='category='+cat+'&sort='+encodeURIComponent($('#sort').value)+'&q='+encodeURIComponent($('#q').value.trim());
  api('extensions',p).then(({status,data})=>{
    const list=$('#list');list.textContent='';
    if(status!==200||!Array.isArray(data.extensions)){st.hidden=true;$('#fail-why').textContent=data.error||data.message||('Could not load the market (HTTP '+status+').');$('#fail').hidden=false;return;}
    if(!data.extensions.length){st.hidden=true;$('#none').hidden=false;return;}
    st.hidden=true;
    data.extensions.forEach(x=>list.appendChild(card(x)));
  });
}
function card(x){
  const c=el('article','card');
  c.appendChild(el('h2',null,x.name+'  v'+(x.version||'1.0.0')));
  const m=el('div','meta');
  m.appendChild(el('span',null,'by '+(x.author||'anonymous')));
  m.appendChild(el('span',null,'★ '+(Number(x.ratingAvg)||0).toFixed(1)+' ('+(x.ratingCount||0)+')'));
  m.appendChild(el('span',null,'↓ '+(x.downloads||0)));
  if(x.category!=='theme')m.appendChild(el('span',null,'Runs on: '+(x.site_pattern||'*')));
  c.appendChild(m);
  c.appendChild(el('div','desc',x.description||''));
  const code=el('pre');code.hidden=true;
  code.textContent=x.category==='theme'?(x.theme_code||''):('// JavaScript\n'+(x.js_code||'')+'\n\n/* CSS */\n'+(x.css_code||''));
  const a=el('div','acts');
  const view=el('button','btn',x.category==='theme'?'Show theme code':'Read source');
  view.onclick=()=>{code.hidden=!code.hidden;};
  const go=el('button','btn pri',x.category==='theme'?'Apply theme':'Install');
  go.onclick=()=>{
    api('extensions',null,{action:'download',id:x.id});
    if(x.category==='theme'){if(x.theme_code)post('theme_import:'+x.theme_code);return;}
    api('extensions','id='+encodeURIComponent(x.id)).then(({status,data})=>{
      if(status===200&&data.extension)post('ext_install:'+JSON.stringify(data.extension));
      else alert(data.error||'Could not download this extension.');
    });
  };
  a.appendChild(go);a.appendChild(view);c.appendChild(a);c.appendChild(code);
  return c;
}
document.querySelectorAll('[data-cat]').forEach(b=>b.onclick=()=>{cat=b.dataset.cat;document.querySelectorAll('[data-cat]').forEach(x=>{x.classList.toggle('on',x===b);x.setAttribute('aria-pressed',x===b?'true':'false');});load();});
$('#sort').onchange=load;
$('#q').oninput=()=>{clearTimeout(timer);timer=setTimeout(load,300);};
load();
</script></body></html>)JS";
    return o.str();
}

// ==================== FORUM PAGE ====================
inline std::string build_forum_page_html(const UserConfig& cfg, const AccountSession& acc) {
    const bool light = cfg.palette().is_light;
    std::ostringstream o;
    o << community_page_head(cfg, "Forum // Prowseir")
      << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/chatting", light, 112, 91)
      << "<div><div class=\"eyebrow\">Prowseir // by roman a. s. arco</div><h1>Forum</h1>"
      << "<div class=\"muted\">Built into the browser. Replies from members with more karma are shown higher.</div></div></div>"
      << "<div class=\"acts\"><a class=\"btn\" href=\"horeyeus://market/\">Extensions &amp; Themes</a>"
      << "<a class=\"btn\" href=\"horeyeus://settings/?tab=account\">" << (acc.is_signed_in() ? ("@" + community_escape(acc.username)) : std::string("Sign in")) << "</a></div></header>";
    if (!acc.is_signed_in()) {
        o << "<div class=\"empty\">" << art::img("empty/messages", light, 220, 132)
          << "<p class=\"empty-title\">Sign in to join the forum</p>"
          << "<p class=\"muted\">Sign in to read and post in the forum (username and password only, no email).</p>"
          << "<a class=\"btn btn-primary\" href=\"horeyeus://account/\">Sign in</a></div></main></body></html>";
        return o.str();
    }
    o << "<section id=\"listview\"><div class=\"bar\"><select id=\"cat\"><option value=\"all\">All categories</option>"
      << "<option>General</option><option>Extensions</option><option>Themes</option><option>Help</option><option>Ideas</option><option>Bugs</option></select>"
      << "<input id=\"q\" type=\"search\" placeholder=\"Search threads\" style=\"flex:1;min-width:200px\">"
      << "<button class=\"btn pri\" id=\"newbtn\">New thread</button></div>"
      << "<form id=\"newform\" class=\"card\" hidden><h3>New thread</h3><input id=\"nt-title\" maxlength=\"140\" placeholder=\"Title (3-140 characters)\">"
      << "<select id=\"nt-cat\"><option>General</option><option>Extensions</option><option>Themes</option><option>Help</option><option>Ideas</option><option>Bugs</option></select>"
      << "<textarea id=\"nt-body\" maxlength=\"8000\" placeholder=\"What's on your mind? (5-8000 characters)\"></textarea>"
      << "<div class=\"acts\"><button class=\"btn pri\" type=\"submit\">Post</button><button class=\"btn\" type=\"button\" id=\"nt-cancel\">Cancel</button></div></form>"
      << "<div id=\"status\" class=\"msg\">Loading&hellip;</div>"
      << "<div id=\"none\" class=\"empty\" hidden>" << art::img("empty/messages", light, 220, 132) << "<p class=\"empty-title\">No threads yet</p><p class=\"muted\">Start the first one!</p></div>"
      << "<div id=\"fail\" class=\"empty\" hidden>" << art::img("error/disconnected", light, 220, 132) << "<p class=\"empty-title\">The forum did not load</p><p class=\"muted\" id=\"fail-why\"></p><button type=\"button\" class=\"btn\" onclick=\"loadList()\">Try again</button></div>"
      << "<div id=\"threads\"></div></section>"
      << "<section id=\"threadview\" hidden><button class=\"btn\" id=\"back\">All threads</button><div id=\"thread\"></div></section>"
      << "</main>" << community_api_js(cfg) << R"JS(<script>
const $=s=>document.querySelector(s);let timer=0,current=null;
function status(text,err){const s=$('#status');s.hidden=!text;s.className='msg'+(err?' err':'');s.textContent=text||'';}
function loadList(){
  status('Loading...');
  $('#none').hidden=true;$('#fail').hidden=true;
  const p='category='+encodeURIComponent($('#cat').value)+'&q='+encodeURIComponent($('#q').value.trim());
  api('forum',p).then(({status:code,data})=>{
    const box=$('#threads');box.textContent='';
    if(code!==200||!Array.isArray(data.threads)){status('');$('#fail-why').textContent=data.message||data.error||('Could not load the forum (HTTP '+code+').');$('#fail').hidden=false;return;}
    if(!data.threads.length){status('');$('#none').hidden=false;return;}
    status('');
    data.threads.forEach(t=>{
      const c=el('article','card');c.style.marginBottom='10px';c.style.cursor='pointer';
      c.appendChild(el('h3',null,t.title));
      const m=el('div','meta');
      m.appendChild(el('span',null,t.category||'General'));m.appendChild(el('span',null,'by '+(t.author||'?')));
      m.appendChild(el('span',null,when(t.createdAt)));
      m.appendChild(el('span',null,'▲ '+(t.upvotes!=null?t.upvotes:(t.karma||0))));
      m.appendChild(el('span',null,(t.replyCount!=null?t.replyCount:0)+' replies'));
      c.appendChild(m);
      c.onclick=()=>openThread(t.id);
      box.appendChild(c);
    });
  });
}
function openThread(id){
  current=id;$('#listview').hidden=true;$('#threadview').hidden=false;
  const box=$('#thread');box.textContent='Loading...';
  api('forum','id='+encodeURIComponent(id)).then(({status:code,data})=>{
    box.textContent='';
    if(code!==200||!data.thread){box.appendChild(el('div','msg err',data.error||'Could not load this thread.'));return;}
    const t=data.thread;
    const c=el('article','card');
    c.appendChild(el('h2',null,t.title));
    const m=el('div','meta');m.appendChild(el('span',null,(t.category||'General')+' · by '+(t.author||'?')+' · '+when(t.createdAt)));c.appendChild(m);
    const b=el('div','desc',t.body);b.style.whiteSpace='pre-wrap';c.appendChild(b);
    const up=el('button','btn','▲ Upvote ('+(t.upvotes!=null?t.upvotes:(t.karma||0))+')');
    up.onclick=()=>api('forum',null,{action:'karma',threadId:t.id}).then(()=>openThread(t.id));
    c.appendChild(up);box.appendChild(c);
    const reps=Array.isArray(t.replies)?t.replies:[];
    box.appendChild(el('h3',null,reps.length+' replies'));
    reps.forEach((r,i)=>{
      const d=el('div','reply'+(i===0?' top':''));
      d.appendChild(el('div','muted',(r.author||'?')+' · '+when(r.createdAt)+' · ▲ '+(r.upvotes!=null?r.upvotes:(r.karma||0))));
      const rb=el('div',null,r.body);rb.style.whiteSpace='pre-wrap';d.appendChild(rb);
      const ru=el('button','btn','▲');ru.style.marginTop='4px';
      ru.onclick=()=>api('forum',null,{action:'karma',threadId:t.id,replyId:r.id}).then(()=>openThread(t.id));
      d.appendChild(ru);box.appendChild(d);
    });
    const f=el('form','card');f.style.marginTop='12px';
    const ta=el('textarea');ta.maxLength=5000;ta.placeholder='Write a reply (2-5000 characters)';
    const send=el('button','btn pri','Reply');send.type='submit';
    f.appendChild(ta);f.appendChild(send);
    f.onsubmit=e=>{e.preventDefault();const v=ta.value.trim();if(v.length<2)return;send.disabled=true;
      api('forum',null,{action:'reply',threadId:t.id,body:v}).then(({status:code2,data:d2})=>{
        if(code2===201||code2===200)openThread(t.id);else{send.disabled=false;alert(d2.error||'Reply failed.');}});};
    box.appendChild(f);
  });
}
$('#back').onclick=()=>{$('#threadview').hidden=true;$('#listview').hidden=false;current=null;loadList();};
$('#newbtn').onclick=()=>{$('#newform').hidden=false;$('#nt-title').focus();};
$('#nt-cancel').onclick=()=>{$('#newform').hidden=true;};
$('#newform').onsubmit=e=>{e.preventDefault();
  const body={action:'create_thread',title:$('#nt-title').value.trim(),category:$('#nt-cat').value,body:$('#nt-body').value.trim()};
  api('forum',null,body).then(({status:code,data})=>{
    if((code===201||code===200)&&data.thread){$('#newform').hidden=true;$('#nt-title').value='';$('#nt-body').value='';openThread(data.thread.id);}
    else alert(data.error||'Could not post the thread.');});};
$('#cat').onchange=loadList;
$('#q').oninput=()=>{clearTimeout(timer);timer=setTimeout(loadList,300);};
loadList();
</script></body></html>)JS";
    return o.str();
}

} // namespace horeyeus
