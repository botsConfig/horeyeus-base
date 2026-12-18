#!/usr/bin/env python3
"""Writes app/src/main/assets/{shell,connect}.html from the desktop sources, so the Android app runs the
goudp:// app exactly as the browser does: same CSP, same Go loader (go_wasm_exec.hpp) and bridge
(kGoUdpJs in go_pages.hpp), same Driftline stylesheet. Run by build_android.sh; the output is committed."""
import re, pathlib, sys

here = pathlib.Path(__file__).resolve().parent
base = here.parent
pages = (base / "src/go_pages.hpp").read_text()
wasm = (base / "src/go_wasm_exec.hpp").read_text()
css = (base / "goweb/udpchat/design/style.css").read_text()

exec_js = "".join(re.findall(r'R"GOEXEC\((.*?)\)GOEXEC"', wasm, re.S))
udp_js = re.search(r'kGoUdpJs = R"GOJS\((.*?)\)GOJS"', pages, re.S).group(1)
fn = re.search(r'inline std::string go_udp_shell_html\(\) \{(.*?)\n\}', pages, re.S).group(1)
head = fn.split(") +")[0]
literals = re.findall(r'"((?:[^"\\]|\\.)*)"', head)
prefix = "".join(literals).replace('\\"', '"').replace("\\n", "\n")
if not exec_js or "horeyeusUDPFeed" not in udp_js or "Content-Security-Policy" not in prefix:
    sys.exit("gen_assets: could not extract the shell from the desktop sources")
shell = prefix + exec_js + udp_js + "</script></body></html>"

connect = """<!doctype html><html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; form-action 'none'; base-uri 'none'">
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>""" + css + """
.dl-gate{position:relative;min-height:100vh;inset:auto;display:block;padding:28px 16px 48px;background:radial-gradient(ellipse at 78% 8%,rgba(168,85,247,.38),transparent 52%),radial-gradient(circle at 15% 18%,rgba(242,231,90,.15),transparent 42%),var(--bg)}
.dl-card{width:min(480px,100%);margin:0 auto;padding:24px;border-radius:22px;box-shadow:0 22px 60px rgba(8,3,20,.45)}
.dl-card h1{font-size:34px;letter-spacing:-.04em}.dl-card p{line-height:1.55}.dl-kicker{color:var(--accent);font-size:11px;letter-spacing:.15em;font-weight:700;text-transform:uppercase}
.dl-card .dl-input,.dl-card .dl-btn{min-height:48px}.dl-card .dl-btn-primary{border-radius:12px}.dl-card details{color:var(--muted);font-size:13px}.dl-card summary{cursor:pointer;color:var(--accent);padding:10px 0}
.dl-recent{display:flex;flex-direction:column;gap:6px;max-height:40vh;overflow:auto}
.dl-recent button{text-align:left;padding:10px 12px;border-radius:10px;background:var(--bg);border:1px solid var(--line);
 font:12px/1.3 var(--mono);color:var(--text);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.dl-recent button:active{border-color:var(--accent)}
.dl-error{color:var(--bad);font-size:13px;min-height:1em}
.dl-note{font-size:12px!important}
.dl-find{display:flex;gap:8px}.dl-find .dl-input{flex:1;min-width:0}#fh,#mh{font-weight:600;color:var(--text)!important}
.dl-recent .dl-dm{border-color:var(--accent);color:var(--accent)}
</style></head><body>
<div class="dl-gate"><form class="dl-card" id="f" autocomplete="off">
<span class="dl-kicker">Your space to connect</span><h1>Driftline</h1>
<p>Stay close with encrypted conversations. Paste a chat address to get started.</p>
<input class="dl-input" id="u" type="url" inputmode="url" spellcheck="false" autocapitalize="off"
 placeholder="Paste a chat address" aria-label="Chat address">
<div class="dl-error" id="e" role="alert"></div>
<button class="dl-btn dl-btn-primary" type="submit">Connect</button>
<p id="rh" hidden>Recent servers</p>
<div class="dl-recent" id="r"></div>
<p id="fh">Find someone</p>
<div class="dl-find"><input class="dl-input" id="fn" type="text" autocapitalize="off" spellcheck="false" maxlength="40"
 placeholder="HorEYEuS account name" aria-label="Account name"><button class="dl-btn" type="button" id="fb">Find</button></div>
<div class="dl-recent" id="fo" aria-live="polite"></div>
<p id="mh">No server</p>
<p class="dl-note">Chat and call directly with other Driftline apps over the mesh. Nobody hosts anything; people you talk to can see your IP address. Your phone keeps a node running (with a notification) so friends can reach you.</p>
<div class="dl-find"><input class="dl-input" id="mn" type="text" spellcheck="false" maxlength="40"
 placeholder="Your name (shown to contacts)" aria-label="Your name"><button class="dl-btn dl-btn-primary" type="button" id="mb">Start</button></div>
<details><summary>More about Driftline</summary>
<button class="dl-btn" type="button" id="hosted">Learn about hosted chats</button>
<p class="dl-note">Hosted services are still being set up. Connections may be direct if a relay is unavailable. Use servers you trust and compare safety numbers with your contacts.</p>
</details>
</form></div>
<script>
(()=>{
const A=window.HoreyeusAndroid, u=document.getElementById('u'), e=document.getElementById('e');
document.getElementById('mb').addEventListener('click',()=>{e.textContent='Starting the mesh node...';A.postMessage('mesh '+document.getElementById('mn').value.trim())});
window.showError=t=>{e.textContent=t};
document.getElementById('f').addEventListener('submit',ev=>{ev.preventDefault();e.textContent='';A.postMessage('connect '+u.value.trim())});
window.showError=t=>{e.textContent=t};
window.setAddress=t=>{u.value=t};
window.setRecent=list=>{
 const r=document.getElementById('r');r.textContent='';
 document.getElementById('rh').hidden=!list.length;
 for(const url of list){const b=document.createElement('button');b.type='button';b.textContent=url;
  b.addEventListener('click',()=>{u.value=url;e.textContent='';A.postMessage('connect '+url)});r.appendChild(b)}
};
const fo=document.getElementById('fo'), fn=document.getElementById('fn');
const ok=u=>/^goudp:\\/\\/[a-z0-9.\\-\\[\\]:]+:[0-9]{1,5}\\/[a-z0-9_-]+$/i.test(u);
const go=(text,url,cls)=>{const b=document.createElement('button');b.type='button';b.textContent=text;if(cls)b.className=cls;
 b.addEventListener('click',()=>{e.textContent='';A.postMessage('connect '+url)});fo.appendChild(b)};
document.getElementById('fb').addEventListener('click',()=>{fo.textContent='Looking\u2026';A.postMessage('find '+fn.value)});
fn.addEventListener('keydown',ev=>{if(ev.key==='Enter'){ev.preventDefault();document.getElementById('fb').click()}});
document.getElementById('hosted').addEventListener('click',()=>A.postMessage('hosted'));
window.showFound=(p,msg)=>{
 fo.textContent='';
 if(!p){fo.textContent=msg||'';return}
 if(p.home&&ok(p.home.url)&&/^[a-z0-9_.-]{1,32}$/.test(p.home.chatName))go('Chat with @'+p.name,p.home.url+'#dm='+p.home.chatName,'dl-dm');
 for(const s of (p.servers||[]))if(ok(s.url))go('Join '+String(s.name).slice(0,40),s.url);
 if(!fo.childNodes.length)fo.textContent='This profile shares nothing yet.';
};
A.postMessage('loaded');
})();
</script></body></html>
"""
out = here / "app/src/main/assets"
out.mkdir(parents=True, exist_ok=True)
(out / "shell.html").write_text(shell)
(out / "connect.html").write_text(connect)
print("wrote", out / "shell.html", len(shell), "bytes;", out / "connect.html", len(connect), "bytes")
