// Prowseir for Android — the two page scripts of the password manager: one watches the top page for a
// sign-in form and for the password being sent, one fills a saved sign-in. by roman a. s. arco
package com.prowseir.browser.core

object LoginScript {
    /** Name of the message channel the watcher talks to. The browser checks the sender itself. */
    const val BRIDGE = "prowseirLogin"

    private const val HELPERS = "function vis(e){if(!e||e.disabled||e.readOnly)return false;var r=e.getBoundingClientRect();" +
        "return r.width>1&&r.height>1;}" +
        "function pws(){var a=document.querySelectorAll('input[type=password]'),o=[];for(var i=0;i<a.length;i++)if(vis(a[i]))o.push(a[i]);return o;}" +
        "function userFor(p){var a=(p.form||document).querySelectorAll('input'),best=null;for(var i=0;i<a.length;i++){var e=a[i];" +
        "if(e===p)break;var t=(e.getAttribute('type')||'text').toLowerCase();" +
        "if((t==='text'||t==='email'||t==='tel')&&vis(e))best=e;}return best;}"

    /**
     * Runs once per page, top frame only. Tells the browser when a password field is on screen ("form"), what was
     * typed when the form is sent ("save"), and when the form has gone without a page load ("gone").
     */
    const val WATCH = "(function(){if(window.__prowseirLoginWatch||window.top!==window)return;" +
        "var port=window." + BRIDGE + ";if(!port||!port.postMessage)return;window.__prowseirLoginWatch=1;" +
        HELPERS +
        "function hiddenUser(p){var a=(p.form||document).querySelectorAll('input[autocomplete=username],input[type=email]," +
        "input[name=identifier],input[name*=email i],input[name*=user i],input[name*=login i]');" +
        "for(var i=0;i<a.length;i++)if(a[i].value&&a[i].type!=='password')return a[i];return null;}" +
        "var told=false,sent='',had=false,timer=0;" +
        "function scan(){var p=pws();if(p.length){had=true;if(!told){told=true;port.postMessage(JSON.stringify({t:'form'}));}}" +
        "else if(had&&sent){had=false;port.postMessage(JSON.stringify({t:'gone'}));}}" +
        "function capture(go){var p=pws(),f=null,i;if(!p.length)return;" +
        "for(i=0;i<p.length;i++)if(p[i].value&&(p[i].getAttribute('autocomplete')||'').toLowerCase()==='new-password'){f=p[i];break;}" +
        "if(!f){var v=[];for(i=0;i<p.length;i++)if(p[i].value)v.push(p[i]);if(!v.length)return;f=v.length>=3?v[1]:v[0];}" +
        "if(f.value.length>512)return;var u=userFor(p[0])||hiddenUser(p[0]);" +
        "var m=JSON.stringify({t:'save',s:go?1:0,u:u?String(u.value).slice(0,256):'',p:f.value});" +
        "if(m!==sent){sent=m;port.postMessage(m);}}" +
        "document.addEventListener('submit',function(){capture(true);},true);" +
        "document.addEventListener('click',function(e){var t=e.target;if(t&&t.closest&&" +
        "t.closest('button,input[type=submit],input[type=button],input[type=image],[role=button],a'))capture(true);},true);" +
        "document.addEventListener('keydown',function(e){if(e.key==='Enter')capture(true);},true);" +
        "document.addEventListener('change',function(e){var t=e.target;if(t&&t.type==='password')capture(false);},true);" +
        "document.addEventListener('focusin',function(){if(!told)scan();},true);" +
        "try{new MutationObserver(function(){clearTimeout(timer);timer=setTimeout(scan,500);})" +
        ".observe(document.documentElement,{childList:true,subtree:true});}catch(e){}" +
        "scan();if(document.readyState==='loading')document.addEventListener('DOMContentLoaded',scan);})();"

    private const val FILL = "(function(o,u,p){if(window.top!==window||location.origin!==o)return 'origin';" +
        HELPERS +
        "function set(e,v){try{Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(e,v);}catch(x){e.value=v;}" +
        "e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));}" +
        "var f=pws();if(f.length!==1)return f.length?'many':'none';" +
        "if((f[0].getAttribute('autocomplete')||'').toLowerCase()==='new-password')return 'new';" +
        "var us=userFor(f[0]);if(us&&u)set(us,u);set(f[0],p);return 'ok';})"

    /**
     * Script that fills one sign-in. It does nothing unless the page it lands on is still `origin` and shows exactly
     * one password field (two or more mean a sign-up or change-password form). Evaluates to "ok" when filled.
     */
    fun fill(origin: String, username: String, password: String): String =
        FILL + "(" + js(origin) + "," + js(username) + "," + js(password) + ");"

    /** A JavaScript string literal for any text; nothing in it can end the literal or the script. */
    fun js(s: String): String {
        val b = StringBuilder(s.length + 16).append('"')
        for (c in s) {
            when {
                c == '\\' -> b.append("\\\\")
                c == '"' -> b.append("\\\"")
                c < ' ' || c == '<' || c == '>' || c == '&' || c == '\u2028' || c == '\u2029' || c == '\u007f' ->
                    b.append("\\u").append(String.format("%04x", c.code))
                else -> b.append(c)
            }
        }
        return b.append('"').toString()
    }
}
