#pragma once
// PEROW keyboard shortcuts as the user reads them (by roman a. s. arco): the groups both pages use, the rows of the
// Settings card with their style and script, and the "Ready-made shortcuts" controls. Pure text, no browser calls.
// keybinds.hpp stays the only place that knows which actions exist; an action this table does not name is shown under
// "Other", so a new one is never missing.

#include "builtin_extra_pages.hpp"
#include "keybinds.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace horeyeus::shortcut_groups {

// ==================== GROUPS ====================
struct Group {
    const char* title;
    std::vector<const char*> actions;
};

inline constexpr const char* kOther = "Other";

inline const std::vector<Group>& groups() {
    static const std::vector<Group> k = {
        {"Tabs", {"new_tab", "close_tab", "reopen_tab", "duplicate_tab", "close_other_tabs", "close_tabs_right", "next_tab",
                  "prev_tab", "move_tab_left", "move_tab_right", "tab_search", "tabs_page", "recently_closed", "tab_switcher",
                  "pin_tab", "mute", "split", "new_iso_tab", "new_tor_tab"}},
        {"Windows", {"new_window", "close_window", "reopen_window", "fullscreen", "quit_app"}},
        {"Moving around", {"focus_url", "back", "forward", "home", "reload", "hard_reload", "open_file"}},
        {"On the page", {"find", "find_next", "find_prev", "reader", "page_info", "zoom_in", "zoom_out", "zoom_reset", "print",
                         "print_selection", "save_page", "save_pdf", "screenshot", "screenshot_full", "copy_text_link", "copy_address",
                         "copy_clean_address", "copy_markdown", "hide_element", "caret_browsing", "view_source"}},
        {"Library", {"bookmark", "bookmarks_bar", "bookmarks_page", "read_later", "reading_list", "history", "downloads", "notes",
                     "clear_data"}},
        {"PEROW", {"palette", "settings", "menu", "ai_panel", "add_search_keyword", "devtools"}},
    };
    return k;
}

// Title of the group an action stands in; "Other" for an action the table does not know.
inline const char* group_of(const std::string& action) {
    for (const Group& g : groups())
        for (const char* id : g.actions)
            if (action == id) return g.title;
    return kOther;
}

// Every action of `all`, in the order the pages show them.
inline std::vector<const keybinds::Action*> sorted_actions(const std::vector<keybinds::Action>& all = keybinds::actions()) {
    std::vector<const keybinds::Action*> out;
    out.reserve(all.size());
    for (const Group& g : groups())
        for (const char* id : g.actions)
            for (const auto& a : all)
                if (std::string(a.id) == id) out.push_back(&a);
    for (const auto& a : all)
        if (group_of(a.id) == std::string(kOther)) out.push_back(&a);
    return out;
}

// The read-only page gets only the names of the actions.
inline const keybinds::Action* action_by_label(const std::string& label) {
    for (const auto& a : keybinds::actions())
        if (label == a.label) return &a;
    return nullptr;
}

// ==================== WHAT WAS CHANGED ====================
inline bool same_keys(std::vector<std::string> a, std::vector<std::string> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

// Default shortcuts of an action in words: "Ctrl+M", "Ctrl+Tab, Ctrl+PgDn" or "no shortcut".
inline std::string default_text(const std::string& action) {
    std::string out;
    if (const keybinds::Action* a = keybinds::find_action(action))
        for (const auto& c : a->defaults) out += (out.empty() ? "" : ", ") + shortcut_text(keybinds::display(c));
    return out.empty() ? std::string("no shortcut") : out;
}

// Number of actions whose keys differ between two keymaps.
inline int difference(const keybinds::Keymap& a, const keybinds::Keymap& b) {
    int n = 0;
    for (const auto& x : keybinds::actions())
        if (!same_keys(a.combos(x.id), b.combos(x.id))) ++n;
    return n;
}

struct SetState {
    std::string nearest;  // "default" or "firefox"
    int changed = 0;      // own changes compared with it; 0 = that set is in use
};

inline SetState set_state(const keybinds::Keymap& km) {
    SetState s{"default", difference(km, keybinds::Keymap{})};
    keybinds::Keymap firefox;
    keybinds::apply_preset(firefox, "firefox");
    const int n = difference(km, firefox);
    if (n < s.changed) s = {"firefox", n};
    return s;
}

// Own changes: actions whose keys differ from the nearer one of the two ready-made sets.
inline int changed_count(const keybinds::Keymap& km) { return set_state(km).changed; }

// ==================== CARD "READY-MADE SHORTCUTS" ====================
inline std::string set_description(const keybinds::Keymap& km) {
    const int n = changed_count(km);
    std::string out;
    if (n > 0) out = "You changed " + std::to_string(n) + (n == 1 ? " shortcut. " : " shortcuts. ");
    return out + "Replaces all shortcuts at once. Firefox: " + shortcut_text("Ctrl+K") + " focuses the address bar, " +
           shortcut_text("Ctrl+Shift+P") + " opens an isolated tab, " + shortcut_text("Ctrl+Shift+Y") + " opens downloads.";
}

inline std::string set_control_html(const keybinds::Keymap& km) {
    const SetState s = set_state(km);
    auto button = [&](const std::string& id, const char* label) {
        const bool on = s.changed == 0 && s.nearest == id;
        return "<button type=\"button\" data-set=\"" + id + "\"" + (on ? " class=\"on\" aria-pressed=\"true\"" : " aria-pressed=\"false\"") + ">" +
               label + "</button>";
    };
    return "<div class=\"segmented\" id=\"kb-set\" role=\"group\" aria-label=\"Shortcut set\" data-changed=\"" + std::to_string(s.changed) + "\">" +
           button("default", "PEROW default") + button("firefox", "Firefox") + "</div>";
}

// The question before own changes are lost (nothing without changes) and the line that says which set is in use now.
inline std::string set_question_html(const keybinds::Keymap& km) {
    const int n = changed_count(km);
    std::string out;
    if (n > 0)
        out = "<div id=\"kb-ask\" role=\"group\" aria-labelledby=\"kb-ask-q\" hidden><p id=\"kb-ask-q\"><strong>This replaces the " +
              std::to_string(n) + (n == 1 ? " shortcut" : " shortcuts") +
              " you changed.</strong></p><div class=\"btn-row\"><button type=\"button\" class=\"btn btn-del\" id=\"kb-ask-yes\">" +
              (n == 1 ? "Replace it" : "Replace them") +
              "</button><button type=\"button\" class=\"btn\" id=\"kb-ask-no\">Cancel</button></div></div>";
    return out + "<p id=\"kb-set-say\" class=\"muted\" role=\"status\" style=\"margin:8px 0 0\" hidden></p>";
}

// ==================== ROWS OF THE SETTINGS CARD ====================
// "Ctrl+Shift+T" -> "ctrl shift t", the form the search compares with.
inline std::string find_text(const std::string& shown) {
    std::string out;
    for (const auto& part : shortcut_keys(shown, false)) out += (out.empty() ? "" : " ") + keybinds::lower(part);
    return out;
}

inline std::string row_html(const keybinds::Action& a, const keybinds::Keymap& km) {
    const std::string id = extra_html_escape(a.id), name = extra_html_escape(a.label);
    const auto list = km.combos(a.id);
    const bool changed = !same_keys(list, a.defaults);
    std::string words = std::string("shortcut keyboard ") + a.label, chips;
    for (const auto& c : list) {
        const std::string shown = keybinds::display(c), text = shortcut_text(shown), find = find_text(shown);
        words += " " + keybinds::lower(shown) + " " + find;
        const std::string remove = "Remove " + extra_html_escape(text) + " from " + name;
        chips += "<span class=\"pill kb-chip\" translate=\"no\" data-c=\"" + extra_html_escape(c) + "\" data-text=\"" + extra_html_escape(text) +
                 "\" data-find=\"" + extra_html_escape(find) + "\">" + shortcut_kbd(shown) +
                 "<button type=\"button\" class=\"btn btn-ghost\" data-kb=\"del\" title=\"" + remove + "\" aria-label=\"" + remove +
                 "\">&times;</button></span>";
    }
    if (list.empty()) chips = "<span class=\"muted\">No shortcut</span>";
    if (changed) chips += "<button type=\"button\" class=\"btn btn-ghost btn-sm\" data-kb=\"reset\" aria-label=\"Use the default for " + name +
                          "\">Use default</button>";
    chips += "<button type=\"button\" class=\"btn btn-sm\" data-kb=\"add\" aria-label=\"Add a shortcut to " + name + "\">Add</button>";
    return "<div class=\"row kb-row\" id=\"kb-" + id + "\" data-action=\"" + id + "\" data-keywords=\"" + extra_html_escape(words) +
           "\"><div><span class=\"row-title\">" + name + "</span>" +
           (changed ? "<span class=\"row-desc\">Default: " + extra_html_escape(default_text(a.id)) + "</span>" : std::string()) +
           "</div><div class=\"row-ctl\"><div class=\"kb-list\">" + chips +
           "</div></div><p class=\"kb-say\" role=\"status\" aria-live=\"polite\" hidden></p></div>";
}

// Last line of the group "Tabs", on both pages.
inline std::string tab_number_note() {
    return "<p class=\"muted\">" + extra_html_escape(shortcut_text("Ctrl+1")) + " to " + extra_html_escape(shortcut_text("Ctrl+9")) +
           " jump to a tab. These cannot be changed.</p>";
}

inline std::string rows_html(const keybinds::Keymap& km) {
    std::string out, open;
    auto close = [&] {
        if (open.empty()) return;
        if (open == "Tabs") out += tab_number_note();
        out += "</div>";
    };
    for (const keybinds::Action* a : sorted_actions()) {
        const std::string title = group_of(a->id);
        if (title != open) {
            close();
            open = title;
            out += "<div class=\"kb-group\"><h3 class=\"kb-h\">" + title + "</h3>";
        }
        out += row_html(*a, km);
    }
    close();
    return out;
}

// Everything inside the card "Keyboard shortcuts".
inline std::string card_body_html(const keybinds::Keymap& km) {
    const std::string n = std::to_string(keybinds::actions().size());
    return "<h2>Keyboard shortcuts</h2>"
           "<p class=\"muted\">An action can have several shortcuts. A quick tap on a single modifier, such as Right Shift, also counts. "
           "<a href=\"perow://shortcuts/\">Show all on one page to read or print</a></p>"
           "<div style=\"display:flex;gap:8px;align-items:center;margin-bottom:12px\"><input id=\"kb-q\" type=\"search\" autocomplete=\"off\" "
           "placeholder=\"Search shortcuts\" aria-label=\"Search shortcuts by name or keys\">"
           "<span class=\"badge\" id=\"kb-cnt\" role=\"status\" aria-live=\"polite\" style=\"flex:none;white-space:nowrap\">" + n +
           " shortcuts</span></div>" + rows_html(km) +
           "<div class=\"empty\" id=\"kb-none\" hidden><p class=\"empty-title\">No shortcut matches</p><a href=\"#\">Clear search</a></div>";
}

// ==================== STYLE AND SCRIPT OF THE CARDS ====================
inline std::string card_style() {
    return "<style>.kb-row{flex-wrap:wrap}.kb-off{display:none!important}"
           ".kb-group:not(:has(.kb-row:not([hidden]):not(.kb-off))){display:none}"
           ".kb-h{font-size:14px;font-weight:600;margin:24px 0 4px}.kb-say{flex:0 0 100%;margin:0;font-size:13px}"
           ".kb-row[data-wait],.kb-row[data-mark]{outline:2px solid var(--accent);outline-offset:4px}</style>";
}

// Uses post() and setSection() of the Settings page. A change makes the browser draw the page again, so what was done is
// kept in sessionStorage for a moment and compared with the new page. Nothing of it is sent anywhere.
inline std::string card_script() {
    return R"KB(<script>(function(){
const KEY='hy_kb';let waiting=null,beat=0,asked=null;
const byId=id=>document.getElementById(id);
const rows=()=>Array.from(document.querySelectorAll('.kb-row'));
const row=a=>{const r=byId('kb-'+a);return r&&r.classList.contains('kb-row')?r:null;};
const title=r=>r.querySelector('.row-title').textContent;
function store(s){try{sessionStorage.setItem(KEY,JSON.stringify(s));}catch(_){}}
function load(){try{return JSON.parse(sessionStorage.getItem(KEY)||'null');}catch(_){return null;}}
function drop(){try{sessionStorage.removeItem(KEY);}catch(_){}}
function keys(){const m={};rows().forEach(r=>{m[r.dataset.action]=Array.from(r.querySelectorAll('.kb-chip')).map(c=>[c.dataset.c,c.dataset.text]);});return m;}
function remember(k,a,s){store({k:k,a:a,s:s,q:byId('kb-q').value,t:Date.now(),b:keys()});}
// The address names the row, so that a page the browser loads again opens there.
function place(tail){try{if(location.protocol==='perow:')history.replaceState(null,'','perow://settings/?tab=shortcuts'+tail);}catch(_){}}
function norm(t){t=t.toLowerCase().trim();if(t.length>1)t=t.replace(/\+/g,' ').replace(/\s+/g,' ').trim();return t;}
function filter(){const q=norm(byId('kb-q').value),all=rows();let n=0;
 all.forEach(r=>{const hit=!q||title(r).toLowerCase().includes(q)||Array.from(r.querySelectorAll('.kb-chip')).some(c=>c.dataset.find.includes(q));r.classList.toggle('kb-off',!hit);if(hit)n++;});
 byId('kb-cnt').textContent=q?n+' of '+all.length+' shortcuts':all.length+' shortcuts';byId('kb-none').hidden=n>0;}
function clear(){byId('kb-q').value='';filter();}
function say(r,text,other){const p=r.querySelector('.kb-say');p.textContent=text;
 if(other){const l=document.createElement('a');l.href='#kb-'+other.dataset.action;l.textContent=title(other);p.appendChild(l);p.appendChild(document.createTextNode('.'));}
 p.hidden=false;}
function quiet(){rows().forEach(r=>{const p=r.querySelector('.kb-say');p.textContent='';p.hidden=true;});}
function show(r){r.scrollIntoView({block:'center'});r.setAttribute('data-mark','');setTimeout(()=>r.removeAttribute('data-mark'),1600);
 const b=r.querySelector('[data-kb=add]');if(b)b.focus({preventScroll:true});}
// Scrolls again once everything is loaded: pictures above the card and the jump to the address can move the row.
function reveal(r){show(r);if(document.readyState!=='complete')window.addEventListener('load',()=>setTimeout(()=>r.scrollIntoView({block:'center'}),50),{once:true});}
function stop(){if(!waiting)return;clearInterval(beat);waiting.removeAttribute('data-wait');waiting=null;
 document.querySelectorAll('.kb-row [data-kb=add]').forEach(b=>{b.disabled=false;});}
function record(r){const a=r.dataset.action;quiet();remember('add',a);waiting=r;r.setAttribute('data-wait','');say(r,'Press the new keys now. Esc cancels.');
 document.querySelectorAll('.kb-row [data-kb=add]').forEach(b=>{b.disabled=true;});
 beat=setInterval(()=>{const s=load();if(s){s.t=Date.now();store(s);}},5000);
 post('kb_record:'+a);}
function add(r){const a=r.dataset.action;if(waiting)return;
 // The browser loads this page again after recording only when the address says tab=shortcuts.
 if(location.protocol==='perow:'&&location.href.indexOf('tab=shortcuts')<0){remember('start',a);location.href='perow://settings/?tab=shortcuts#kb-'+a;return;}
 place('#kb-'+a);record(r);}
function change(k,r,c){const a=r.dataset.action;stop();remember(k,a);place('#kb-'+a);
 if(k==='del')post('kb_del:'+a+'|'+c);else post('kb_reset:'+a);}
function useSet(set){stop();remember('set','',set);place('');
 if(set==='firefox')post('kb_preset:firefox');else post('kb_preset:default');
 setTimeout(()=>location.reload(),400);}
function closeAsk(){byId('kb-ask').hidden=true;if(asked)asked.focus();}
function after(s){const now=keys(),r=row(s.a);if(!r)return;
 const has=(l,c)=>(l||[]).some(x=>x[0]===c),was=s.b[s.a]||[],is=now[s.a]||[];
 r.classList.remove('kb-off');
 if(s.k==='add'){let from=null,key=null;
  Object.keys(now).forEach(id=>{if(id===s.a||from)return;const m=(s.b[id]||[]).find(x=>!has(now[id],x[0])&&has(is,x[0]));if(m){from=row(id);key=m[1];}});
  const added=is.find(x=>!has(was,x[0]));
  if(from)say(r,key+' now runs '+title(r)+'. It was the shortcut of ',from);else say(r,added?'Added '+added[1]+'.':'Nothing was changed.');}
 else if(s.k==='del'){const gone=was.find(x=>!has(is,x[0]));
  say(r,gone?'Removed '+gone[1]+'.'+(is.length?'':' This action has no shortcut now.'):'Nothing was changed.');}
 else say(r,was.length===is.length&&was.every(x=>has(is,x[0]))?'Nothing was changed.':'Back to the default.');
 reveal(r);}
function fromHash(){let h='';try{h=decodeURIComponent((location.hash||'').slice(1));}catch(_){return;}
 const r=h.indexOf('kb-')===0?row(h.slice(3)):null;if(r){if(r.classList.contains('kb-off'))clear();reveal(r);}}
function restore(){const s=load();drop();
 if(!s||!s.b||Date.now()-s.t>30000){fromHash();return;}
 setSection('shortcuts');byId('kb-q').value=s.q||'';filter();
 if(s.k==='start'){const r=row(s.a);if(r){r.classList.remove('kb-off');reveal(r);record(r);}return;}
 if(s.k==='set'){const p=byId('kb-set-say');p.textContent='Now using the '+(s.s==='firefox'?'Firefox':'PEROW default')+' shortcuts.';p.hidden=false;
  const b=document.querySelector('#kb-set [data-set="'+(s.s==='firefox'?'firefox':'default')+'"]');if(b)b.focus({preventScroll:true});return;}
 after(s);}
function escape(e){if((e.key!=='Escape'&&e.key!=='Esc')||e.ctrlKey||e.altKey||e.shiftKey||e.metaKey)return;
 if(waiting){const r=waiting;stop();drop();say(r,'Nothing was changed.');}
 else if(byId('kb-ask')&&!byId('kb-ask').hidden)closeAsk();}
byId('kb-edit').addEventListener('click',e=>{const t=e.target;if(!t.closest)return;
 const b=t.closest('[data-kb]'),r=t.closest('.kb-row'),l=t.closest('a[href^="#"]');
 if(b&&r){if(b.dataset.kb==='add')add(r);else if(b.dataset.kb==='reset')change('reset',r);else change('del',r,b.closest('.kb-chip').dataset.c);return;}
 if(!l)return;e.preventDefault();
 if(l.closest('#kb-none')){clear();byId('kb-q').focus();return;}
 const to=row(l.getAttribute('href').slice(4));if(to){if(to.classList.contains('kb-off'))clear();reveal(to);}});
byId('kb-sets').addEventListener('click',e=>{const b=e.target.closest?e.target.closest('button'):null;if(!b)return;
 const ask=byId('kb-ask');
 if(b.id==='kb-ask-yes'){useSet(asked.dataset.set);return;}
 if(b.id==='kb-ask-no'){closeAsk();return;}
 if(!b.dataset.set)return;
 if(Number(byId('kb-set').dataset.changed)>0&&ask){asked=b;ask.hidden=false;byId('kb-ask-no').focus();return;}
 useSet(b.dataset.set);});
byId('kb-q').addEventListener('input',filter);
byId('kb-q').addEventListener('keydown',e=>{if(e.key==='Escape'&&!waiting){e.preventDefault();clear();}});
document.addEventListener('keydown',escape);document.addEventListener('keyup',escape);
window.addEventListener('hashchange',fromHash);
document.addEventListener('DOMContentLoaded',()=>{
 // The search of the whole page must find every row, so it empties the search of this card.
 const s=byId('s-q');if(s)s.addEventListener('input',()=>{if(byId('kb-q').value)clear();});
 restore();});
})();</script>)KB";
}

} // namespace horeyeus::shortcut_groups
