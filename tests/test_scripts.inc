// Tests for ideas unit "scripts". Included by tests/test_suite.cpp after the CHECK macro.
// Include the headers under test here, the same way test_suite.cpp does.
#include "../src/content_scripts.hpp"

static int run_scripts_tests() {
    using namespace horeyeus;
    // ---- js_literal ----
    {
        const std::string lit = content_scripts_detail::js_literal(std::string("a\"b\\c\n</script>\xE2\x80\xA8\xFF"));
        CHECK(lit.front() == '"' && lit.back() == '"', "js_literal quotes the value");
        CHECK(lit.find('<') == std::string::npos && lit.find('>') == std::string::npos, "js_literal escapes angle brackets");
        CHECK(lit.find('\n') == std::string::npos, "js_literal escapes newlines");
        CHECK(lit.find("\\u2028") != std::string::npos, "js_literal escapes U+2028");
        CHECK(lit.find("\\ufffd") != std::string::npos, "js_literal turns invalid UTF-8 into U+FFFD");
        for (unsigned char c : lit) CHECK(c < 0x80, "js_literal output is ASCII only");
    }
    // ---- A6 forced dark mode ----
    {
        const std::string css = force_dark_css();
        CHECK(css.find("html{filter:invert(1) hue-rotate(180deg)") != std::string::npos, "dark css inverts html");
        for (const char* sel : {"img", "video", "picture", "canvas", "svg image", "iframe", "[style*=\"background-image\"]"})
            CHECK(css.find(sel) != std::string::npos, std::string("dark css re-inverts ") + sel);
        const std::string g = force_dark_guard_js();
        CHECK(g.find("meta[name=\"color-scheme\"]") != std::string::npos, "dark guard checks the color-scheme meta");
        CHECK(g.find("colorScheme") != std::string::npos, "dark guard checks CSS color-scheme");
        CHECK(g.find("backgroundColor") != std::string::npos, "dark guard checks the computed background");
        CHECK(g.find("catch(_){ return false; }") != std::string::npos, "dark guard fails safe");
        CHECK(g.rfind("(function(){", 0) == 0, "dark guard is an IIFE");
    }
    // ---- A20 scroll position restore ----
    {
        const std::string sv = scroll_save_js();
        CHECK(sv.rfind("(function(){", 0) == 0, "scroll save is an IIFE");
        CHECK(sv.find("addEventListener('pagehide'") != std::string::npos, "scroll save listens for pagehide");
        CHECK(sv.find("visibilitychange") != std::string::npos && sv.find("visibilityState==='hidden'") != std::string::npos,
              "scroll save listens for visibility hidden");
        CHECK(sv.find("scroll-pos:") != std::string::npos && sv.find("JSON.stringify({y:y})") != std::string::npos,
              "scroll save posts scroll-pos with y");
        CHECK(sv.find("messageHandlers.horeyeus") != std::string::npos, "scroll save uses the horeyeus message handler");
        CHECK(sv.find("__horeyeusScrollSave") != std::string::npos, "scroll save guards double injection");
        const std::string r = scroll_restore_js(1234);
        CHECK(r.find("var Y=1234;") != std::string::npos, "scroll restore embeds y as a number");
        CHECK(scroll_restore_js(-50).find("var Y=0;") != std::string::npos, "negative y is treated as 0");
        CHECK(scroll_restore_js(0).find("var Y=0;") != std::string::npos, "zero y");
        CHECK(r.find("deadline=start+2000") != std::string::npos, "scroll restore retries for 2 s");
        CHECK(r.find("'wheel'") != std::string::npos && r.find("'touchstart'") != std::string::npos &&
                  r.find("'keydown'") != std::string::npos, "scroll restore gives up on user input");
        CHECK(r.find("Math.abs(cur()-origin)>2") != std::string::npos, "scroll restore gives up when the user scrolled");
        CHECK(r.find("__horeyeusScrollRestore") != std::string::npos, "scroll restore guards double injection");
        CHECK(r.find("scrollHeight") != std::string::npos, "scroll restore waits for the document to be tall enough");
    }
    // ---- A28 vim-style keys ----
    {
        const std::string v = vim_scroll_js();
        CHECK(v.rfind("(function(){", 0) == 0, "vim script is an IIFE");
        CHECK(v.find("__horeyeusVimScroll") != std::string::npos, "vim script guards double injection");
        for (const char* k : {"case 'j'", "case 'k'", "case 'd'", "case 'u'", "case 'G'", "case 'H'", "case 'L'", "k==='g'"})
            CHECK(v.find(k) != std::string::npos, std::string("vim script handles ") + k);
        CHECK(v.find("history.back()") != std::string::npos && v.find("history.forward()") != std::string::npos,
              "vim script navigates history");
        CHECK(v.find("'INPUT'") != std::string::npos && v.find("'TEXTAREA'") != std::string::npos &&
                  v.find("'SELECT'") != std::string::npos && v.find("isContentEditable") != std::string::npos,
              "vim script is inactive in editable elements");
        CHECK(v.find("e.ctrlKey||e.altKey||e.metaKey") != std::string::npos, "vim script ignores modified keys");
        CHECK(v.find("default: break;") != std::string::npos, "vim script leaves other keys alone");
        CHECK(v.find("e.defaultPrevented") != std::string::npos, "vim script yields to pages that handle the key");
    }
    // ---- A50 address autofill ----
    {
        const std::string hostile =
            "{\"name\":\"Ann \\\"Q\\\" O'Neil\",\"street\":\"1 </script><script>alert(1)</script>\\n\xE2\x80\xA8x\","
            "\"email\":\"a@b.c\",\"city\":\"\\\\\"}";
        const std::string a = autofill_fill_js(hostile);
        CHECK(a.find("JSON.parse(\"") != std::string::npos, "autofill embeds the profile as an escaped string literal");
        CHECK(a.find("</script>") == std::string::npos && a.find("<script") == std::string::npos,
              "autofill output cannot close or open a script element");
        CHECK(a.find("\\u003c/script\\u003e") != std::string::npos, "hostile angle brackets are escaped");
        CHECK(a.find("\xE2\x80\xA8") == std::string::npos && a.find("\\u2028") != std::string::npos, "U+2028 is escaped");
        CHECK(a.find("alert(1)</") == std::string::npos, "no raw markup in the payload");
        CHECK(autofill_fill_js("").find("JSON.parse(\"\")") != std::string::npos, "an empty profile is embedded as an empty string");
        for (const char* k : {"autocomplete", "given-name", "family-name", "street-address", "postal-code", "address-level2",
                              "country", "'tel'", "email"})
            CHECK(a.find(k) != std::string::npos, std::string("autofill matches ") + k);
        for (const char* x : {"password", "hidden", "cc-", "checkbox", "radio", "file", "one-time-code", "readOnly", "disabled"})
            CHECK(a.find(x) != std::string::npos, std::string("autofill excludes ") + x);
        CHECK(a.find("dispatchEvent(ev)") != std::string::npos && a.find("new Event('change'") != std::string::npos,
              "autofill fires input and change events");
        CHECK(a.find("String(el.value||'').trim()!==''") != std::string::npos, "autofill fills empty fields only");
        CHECK(a.find(".submit(") == std::string::npos && a.find("requestSubmit") == std::string::npos &&
                  a.find("'submit'") == std::string::npos, "autofill never submits the form");
    }
    // ---- A27 reader view ----
    {
        const std::string r = reader_extract_js();
        CHECK(r.rfind("(function(){", 0) == 0, "reader is an IIFE");
        CHECK(r.find("__horeyeus_reader_root") != std::string::npos, "reader guards double injection and names its layer");
        CHECK(r.find("return false") != std::string::npos && r.find("<500") != std::string::npos, "reader evaluates to false without an article");
        for (const char* skip : {"nav:1", "aside:1", "footer:1", "header:1", "form:1", "comments?", "aria-hidden", "script:1", "style:1", "iframe:1"})
            CHECK(r.find(skip) != std::string::npos, std::string("reader skips ") + skip);
        for (const char* el : {"createElement('p')", "createElement('figure')", "createElement('blockquote')", "createElement('pre')",
                               "createElement('figcaption')", "createElement(tag)", "createElement('h'+", "createElement('hr')", "createElement('img')",
                               "createElement('a')", "\"Back to page\""})
            CHECK(r.find(el) != std::string::npos, std::string("reader builds ") + el);
        CHECK(r.find("byline") != std::string::npos && r.find("[rel=\"author\"]") != std::string::npos, "reader finds a byline");
        CHECK(r.find("prefers-color-scheme:dark") != std::string::npos, "reader respects prefers-color-scheme");
        CHECK(r.find("attachShadow({mode:'closed'})") != std::string::npos, "reader isolates its styles in a shadow root");
        CHECK(r.find("RE_LINK=/^(https?:|mailto:)/i") != std::string::npos, "reader limits link schemes");
        CHECK(r.find("data:image") != std::string::npos, "reader limits image sources");
        CHECK(r.find("innerHTML") == std::string::npos && r.find("outerHTML") == std::string::npos && r.find("insertAdjacentHTML") == std::string::npos &&
                  r.find("cloneNode") == std::string::npos && r.find("eval(") == std::string::npos && r.find("document.write") == std::string::npos,
              "reader never copies page markup (no innerHTML, cloneNode, eval)");
        CHECK(r.find("setAttribute('on") == std::string::npos && r.find("createElement('script')") == std::string::npos,
              "reader creates no script or event-handler attributes");
        CHECK(r.find("fetch(") == std::string::npos && r.find("XMLHttpRequest") == std::string::npos && r.find("postMessage") == std::string::npos &&
                  r.find("sendBeacon") == std::string::npos, "reader sends nothing anywhere");
        CHECK(r.find("e.key==='Escape'") != std::string::npos && r.find("btn.addEventListener('click'") != std::string::npos,
              "reader has a Back to page control and Escape");
        for (unsigned char c : r) CHECK(c < 0x80, "reader script is ASCII only");
    }
    // ---- B85 reader controls and translated label ----
    {
        const std::string r = reader_extract_js();
        const std::string t = reader_extract_js("Zp\xC4\x9Bt na str\xC3\xA1nku \"</script>");
        CHECK(t.find("Zp\\u011bt na str\\u00e1nku \\\"\\u003c/script\\u003e") != std::string::npos, "reader label is escaped into the script");
        CHECK(t.find("</script>") == std::string::npos, "reader label cannot close a script element");
        for (const char* x : {"Smaller text", "Larger text", "Narrower lines", "Wider lines", "sessionStorage", "SIZES=[16,18,19,21,24]",
                              "WIDTHS=[48,58,68,80,96]", "--fs", "--mw"})
            CHECK(r.find(x) != std::string::npos, std::string("reader controls: ") + x);
        CHECK(r.find("aria-label") != std::string::npos, "reader controls have aria-labels");
        CHECK(r.find("try{ var v=parseInt") == std::string::npos && r.find("catch(_){}\n    return d;") != std::string::npos &&
                  r.find("var si=load(KEY_S,2),wi=load(KEY_W,2);") != std::string::npos,
              "reader storage access is guarded");
        CHECK(r.find("e.key==='Escape'") != std::string::npos, "Escape still closes the reader");
        for (unsigned char c : t) CHECK(c < 0x80, "translated reader script is ASCII only");
    }
    // ---- A62 video speed keys ----
    {
        const std::string v = video_speed_js();
        CHECK(v.rfind("(function(){", 0) == 0 && v.find("__horeyeusVideoSpeed") != std::string::npos, "video speed: IIFE with double-injection guard");
        for (const char* x : {"k!=='['&&k!==']'&&k!=='\\\\'", "0.25", "Math.min(4,", "rate=1", "attachShadow({mode:'closed'})", "aria-live", "setTimeout(function(){",
                              "},1000)", "\\u00d7", "typing(e)", "e.ctrlKey||e.altKey||e.metaKey", "AltGraph", "if(!v) return;", "e.defaultPrevented"})
            CHECK(v.find(x) != std::string::npos, std::string("video speed has ") + x);
        CHECK(v.find("e.stopPropagation") == std::string::npos, "video speed never stops propagation");
        CHECK(v.find("e.preventDefault()") > v.find("if(!v) return;"), "video speed prevents the key only after finding a video");
        for (unsigned char c : v) CHECK(c < 0x80, "video speed script is ASCII only");
    }
    // ---- A72 hide-element picker ----
    {
        CHECK(element_hide_css({}) == "", "no selectors, no css");
        CHECK(element_hide_css({"#ad", ".banner > div:nth-of-type(2)"}) == "#ad,.banner > div:nth-of-type(2){display:none!important}", "hide css format");
        CHECK(element_hide_css({"a[href=\"x\"]"}) == "a[href=\"x\"]{display:none!important}", "balanced quotes are fine");
        const std::vector<std::string> hostile = {"a{color:red}", "a}b", "x</style><script>", "a/*b", "a */ b", std::string("a\nb"), std::string("a\x01" "b"),
                                                  std::string("a\x7f" "b"), "", "   ", "@import url(x)", "a[href=\"x", "a(b", "a]b", "a\tb\r"};
        for (const std::string& h : hostile)
            CHECK(element_hide_css({h}) == "", std::string("hostile selector dropped: ") + h);
        CHECK(element_hide_css({"a{x}", "#keep", "b<c", ".ok"}) == "#keep,.ok{display:none!important}", "only the hostile ones are dropped");
        CHECK(element_hide_css({std::string(1001, 'a')}) == "", "overlong selector dropped");
        const std::string p = element_picker_js();
        CHECK(p.rfind("(function(){", 0) == 0 && p.find("__horeyeusPicker") != std::string::npos, "picker: IIFE with guard");
        for (const char* x : {"hide-element:", "JSON.stringify({host:", "selector:sel", "stopImmediatePropagation", "e.key==='Escape'", "attachShadow({mode:'closed'})",
                              "setProperty('display','none','important')", ":nth-of-type(", "stableId", "sel.length<=300", "/[{}<]|\\*\\//"})
            CHECK(p.find(x) != std::string::npos, std::string("picker has ") + x);
        CHECK(p.find("'click'") != std::string::npos && p.find("'mousedown'") != std::string::npos && p.find("'pointerdown'") != std::string::npos,
              "picker keeps mouse events from the page");
        CHECK(p.find("outerHTML") == std::string::npos && p.find("innerHTML") == std::string::npos && p.find("fetch(") == std::string::npos, "picker sends and copies nothing");
        for (unsigned char c : p) CHECK(c < 0x80, "picker script is ASCII only");
    }
    // ---- A82 search form info ----
    {
        const std::string s = search_form_info_js();
        CHECK(s.rfind("(function(){", 0) == 0, "search form info is an IIFE");
        for (const char* x : {"JSON.stringify({action:action,method:method,field:el.name,others:others})", "activeElement", "el.form", "D.baseURI", "/^https?:/i.test(action)",
                              "csrf", "token", "auth", "session", "key", "password|file", "type!=='text'&&type!=='search'", "return null"})
            CHECK(s.find(x) != std::string::npos, std::string("search form info has ") + x);
        CHECK(s.find("fetch(") == std::string::npos && s.find("postMessage") == std::string::npos, "search form info sends nothing");
        for (unsigned char c : s) CHECK(c < 0x80, "search form info is ASCII only");
    }
    // ---- A83 link to highlighted text ----
    {
        const std::string u = text_fragment_url_js();
        for (const char* x : {"#:~:text=", "text.length<=300", "words.slice(0,5)", "words.slice(-5)", "split('#')[0]", "encodeURIComponent", "%2D", "return null"})
            CHECK(u.find(x) != std::string::npos, std::string("text fragment url has ") + x);
        const std::string s = text_fragment_scroll_js();
        for (const char* x : {":~:text=", "createTreeWalker", "scrollIntoView", "createElement('mark')", "data-horeyeus-tf", "addEventListener('click',clear,true)", "__horeyeusTextFragment",
                              "tries", "toLowerCase"})
            CHECK(s.find(x) != std::string::npos, std::string("text fragment scroll has ") + x);
        CHECK(s.find("innerHTML") == std::string::npos && u.find("innerHTML") == std::string::npos, "text fragment scripts use no innerHTML");
        for (unsigned char c : u + s) CHECK(c < 0x80, "text fragment scripts are ASCII only");
    }
    // ---- A92 print only the selection ----
    {
        const std::string p = print_selection_js();
        for (const char* x : {"sel.isCollapsed", "return false", "cloneContents", "sandbox", "allow-same-origin allow-modals", "script:1", "iframe:1", "name.indexOf('on')===0", "srcdoc",
                              "javascript|vbscript", "afterprint", "removeChild(ifr)", "iw.print()", "__horeyeusPrintSel"})
            CHECK(p.find(x) != std::string::npos, std::string("print selection has ") + x);
        CHECK(p.find("allow-scripts") == std::string::npos, "print selection frame cannot run scripts");
        CHECK(p.find("innerHTML") == std::string::npos && p.find("document.write") == std::string::npos, "print selection uses no innerHTML or document.write");
        for (unsigned char c : p) CHECK(c < 0x80, "print selection script is ASCII only");
    }
    // ---- A93 copy page as Markdown ----
    {
        const std::string m = page_to_markdown_js();
        CHECK(m.rfind("(function(){", 0) == 0, "markdown is an IIFE");
        CHECK(m.find("function extractArticle()") != std::string::npos, "markdown shares the reader's article finder");
        const std::string r = reader_extract_js();
        const size_t at = r.find("function extractArticle()");
        const size_t end_at = r.find("\ntry{\n  if(W.top!==W) return false;", at);
        CHECK(at != std::string::npos && end_at != std::string::npos && m.find(r.substr(at, end_at - at)) != std::string::npos,
              "markdown and reader embed the identical article finder text");
        for (const char* x : {"'# '+mdEsc(", "mdBlocks", "'!['+", "\\\\$&", "'- '", "'> '", "mdUrl", "return null"})
            CHECK(m.find(x) != std::string::npos, std::string("markdown has ") + x);
        CHECK(m.find("innerHTML") == std::string::npos && m.find("fetch(") == std::string::npos && m.find("postMessage") == std::string::npos, "markdown sends and shows nothing");
        for (unsigned char c : m) CHECK(c < 0x80, "markdown script is ASCII only");
    }
    // ---- A100 strong password offer ----
    {
        const std::string o = new_password_offer_js();
        CHECK(o.rfind("(function(){", 0) == 0 && o.find("__horeyeusPwOffer") != std::string::npos, "password offer: IIFE with guard");
        for (const char* x : {"new-password", "current-password", "pws.length===2&&pws[1]===el", "Use a strong password", "attachShadow({mode:'closed'})",
                              "password-generate:'+JSON.stringify({length:20,symbols:true})", "__horeyeusPasswordReceiver", "'focusin'", "'focusout'", "getOwnPropertyDescriptor",
                              "new Event('change'", "e.preventDefault()", "setTimeout(function(){", "60000"})
            CHECK(o.find(x) != std::string::npos, std::string("password offer has ") + x);
        {
            size_t n = 0;
            for (size_t at = o.find(".value"); at != std::string::npos; at = o.find(".value", at + 1)) ++n;
            CHECK(n == 1 && o.find("el.value=pw") != std::string::npos, "password offer only ever writes .value");
        }
        CHECK(o.find(".submit(") == std::string::npos && o.find("requestSubmit") == std::string::npos && o.find(".focus(") == std::string::npos, "password offer never submits or focuses");
        for (unsigned char c : o) CHECK(c < 0x80, "password offer script is ASCII only");
    }
    return 0;
}
