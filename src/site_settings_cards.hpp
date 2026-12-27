#pragma once
// Site settings page: one card per site (by roman a. s. arco). Pure functions; tools_pages.hpp puts the page together.
// A closed card says in plain words what differs from the normal behaviour; an open card has the controls.
// Site names and stored values are untrusted and HTML-escaped. A browser identity that matches no preset is shown as
// "Custom" and its text is not written into the page. An unknown permission value is "ask", never "allow".

#include "builtin_extra_pages.hpp"
#include "passkeys.hpp"

#include <array>
#include <string>
#include <vector>

namespace horeyeus::site_cards {

// ==================== ONE SITE ====================
inline constexpr size_t kPerms = 6;
inline constexpr size_t kSearchFrom = 6;  // from this many sites on, the page has a search field

struct SiteView {
    std::string host;
    int zoom = 0;            // percent; 0 = no zoom of its own
    int default_zoom = 100;  // percent
    std::array<std::string, kPerms> perms{"ask", "ask", "ask", "ask", "ask", "ask"};  // order of perm_kind()
    std::string ua;          // full user-agent string; "" = default
    bool has_reader = false, reader = false;
    bool has_hidden = false;
    long long hidden = 0;    // count of hidden elements
};

using UaPresets = std::vector<std::array<std::string, 3>>;  // {id, label, ua}

inline const char* perm_kind(size_t i) {
    static const char* const k[kPerms] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
    return k[i];
}
inline const char* perm_label(size_t i) {
    static const char* const k[kPerms] = {"Camera", "Microphone", "Location", "Notifications", "Pop-ups", "Autoplay"};
    return k[i];
}

// A stored zoom (factor when 5 or less, else percent) as percent; 0 when it is missing or out of range.
inline int zoom_percent(double z) {
    if (z <= 5.0) z *= 100.0;
    if (!(z >= 25.0 && z <= 500.0)) return 0;
    return static_cast<int>(z + 0.5);
}

inline SiteView site_view(const std::string& host, const passkeys::Json& e, double default_zoom = 1.0) {
    SiteView v;
    v.host = host;
    if (const int d = zoom_percent(default_zoom)) v.default_zoom = d;
    v.zoom = zoom_percent(e.get_number("zoom", 0.0));
    for (size_t i = 0; i < kPerms; ++i) {
        const std::string p = e.get_string(perm_kind(i));
        if (p == "allow" || p == "block") v.perms[i] = p;
    }
    v.ua = e.get_string("user_agent");
    v.has_reader = e.find("reader") != nullptr;
    v.reader = e.get_bool("reader");
    v.has_hidden = e.find("hidden") != nullptr;
    const double n = e.get_number("hidden", 0.0);
    if (n >= 1.0 && n < 1e9) v.hidden = static_cast<long long>(n);
    return v;
}

// The sites of prefs_json: an array of {host, ...} or an object {host: {...}}. Malformed input gives none.
inline std::vector<SiteView> read_sites(const std::string& prefs_json, double default_zoom = 1.0) {
    std::vector<SiteView> out;
    passkeys::Json root;
    if (!passkeys::json_parse(prefs_json, root, 16)) return out;
    if (root.is_object()) {
        for (const auto& m : root.members)
            if (!m.first.empty()) out.push_back(site_view(m.first, m.second, default_zoom));
    } else if (root.is_array()) {
        for (const auto& it : root.items) {
            const std::string h = it.get_string("host");
            if (!h.empty()) out.push_back(site_view(h, it, default_zoom));
        }
    }
    return out;
}

// ==================== SUMMARY WORDS ====================
// Each returns "" when the setting behaves as on any other website. The card marks a control exactly when it has words.
inline std::string zoom_words(const SiteView& v) {
    return v.zoom && v.zoom != v.default_zoom ? "Zoom " + std::to_string(v.zoom) + "%" : std::string();
}

inline std::string perm_words(const SiteView& v, size_t i) {
    const bool autoplay = std::string(perm_kind(i)) == "autoplay";  // playing is normal, so only "blocked" is news
    if (v.perms[i] == "block") return std::string(perm_label(i)) + " blocked";
    if (v.perms[i] == "allow" && !autoplay) return std::string(perm_label(i)) + " allowed";
    return "";
}

inline std::string reader_words(const SiteView& v) { return v.reader ? "Opens in reader view" : ""; }

inline std::string hidden_words(const SiteView& v) {
    if (v.hidden <= 0) return "";
    return std::to_string(v.hidden) + (v.hidden == 1 ? " hidden element" : " hidden elements");
}

inline std::string identity_words(const SiteView& v, const UaPresets& ua_presets) {
    if (v.ua.empty()) return "";
    for (const auto& p : ua_presets)
        if (p[2] == v.ua) return "Identifies as " + p[1];
    return "Identifies as another browser";
}

// Plain text (not escaped), in a fixed order.
inline std::string summary(const SiteView& v, const UaPresets& ua_presets) {
    std::string out;
    auto add = [&out](const std::string& w) {
        if (w.empty()) return;
        if (!out.empty()) out += ", ";
        out += w;
    };
    add(zoom_words(v));
    for (size_t i = 0; i < kPerms; ++i) add(perm_words(v, i));
    add(reader_words(v));
    add(hidden_words(v));
    add(identity_words(v, ua_presets));
    return out.empty() ? std::string("Same as other websites") : out;
}

// ==================== CARD ====================
namespace detail {

inline std::string esc(const std::string& s) { return extra_html_escape(s); }

inline std::string option(const std::string& value, const std::string& text, bool on) {
    return "<option value=\"" + esc(value) + "\"" + (on ? " selected" : "") + ">" + esc(text) + "</option>";
}

inline std::string aria(const std::string& what, const std::string& host, bool changed) {
    return " aria-label=\"" + esc(what + " for " + host + (changed ? ", changed" : "")) + "\"";
}

// Start of one control line: the element and its visible text, with the "Changed" mark.
inline std::string field(const char* tag, const std::string& text, bool changed, const char* extra_class = "") {
    return std::string("<") + tag + " class=\"site-f" + extra_class + "\"" + (changed ? " data-changed" : "") + "><span>" + esc(text) +
           (changed ? " <span class=\"badge badge-acc\">Changed</span>" : "") + "</span>";
}

inline std::string select_open(const std::string& host, const std::string& kind, const std::string& what, bool changed) {
    return "<select data-host=\"" + esc(host) + "\" data-kind=\"" + kind + "\"" + aria(what, host, changed) + " onchange=\"setPref(this)\">";
}

inline std::string zoom_control(const SiteView& v) {
    static const int kZooms[] = {50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250};  // the browser accepts 50 to 250
    const bool changed = !zoom_words(v).empty();
    const int sel = v.zoom ? v.zoom : v.default_zoom;
    auto percent = [sel](int z) { return option(std::to_string(z), std::to_string(z) + "%", z == sel); };
    std::string out = field("label", "Zoom", changed) + select_open(v.host, "zoom", "Zoom", changed);
    bool listed = false;
    for (int z : kZooms) {
        if (!listed && sel <= z) {
            if (sel < z) out += percent(sel);
            listed = true;
        }
        out += percent(z);
    }
    if (!listed) out += percent(sel);
    return out + "</select></label>";
}

inline std::string identity_control(const SiteView& v, const UaPresets& ua_presets) {
    const bool changed = !identity_words(v, ua_presets).empty();
    if (ua_presets.empty()) {
        return field("div", "Browser identity", changed, " site-ua") + "<span class=\"muted\" style=\"word-break:break-all\">" +
               (v.ua.empty() ? std::string("Default") : esc(v.ua)) + "</span></div>";
    }
    std::string out = field("label", "Browser identity", changed, " site-ua") + select_open(v.host, "user_agent", "Browser identity", changed);
    bool has_default = false;
    for (const auto& p : ua_presets) has_default = has_default || p[2].empty();
    bool matched = false;
    if (!has_default) {
        out += option("default", "Default", v.ua.empty());
        matched = v.ua.empty();
    }
    for (const auto& p : ua_presets) {
        const bool on = !matched && p[2] == v.ua;
        matched = matched || on;
        out += option(p[0], p[1], on);
    }
    if (!matched) out += "<option value=\"\" selected disabled>Custom</option>";
    return out + "</select></label><p class=\"muted\">Tells the site it is another browser. Try this if a site refuses to work.</p>";
}

}  // namespace detail

inline std::string card_html(const SiteView& v, const UaPresets& ua_presets) {
    using namespace detail;
    const std::string host = esc(v.host);
    std::string out = "<details class=\"card site\" data-host=\"" + host + "\"><summary><span class=\"site-h\">" + host +
                      "</span><span class=\"muted site-sum\">" + esc(summary(v, ua_presets)) + "</span></summary>";

    out += "<h3 class=\"eyebrow\">Permissions</h3><div class=\"grid-2 site-g\">";
    for (size_t i = 0; i < kPerms; ++i) {
        const bool changed = !perm_words(v, i).empty();
        out += field("label", perm_label(i), changed) + select_open(v.host, perm_kind(i), perm_label(i), changed) +
               option("ask", "Ask", v.perms[i] == "ask") + option("allow", "Allow", v.perms[i] == "allow") +
               option("block", "Block", v.perms[i] == "block") + "</select></label>";
    }

    out += "</div><h3 class=\"eyebrow\">Display</h3><div class=\"grid-2 site-g\">" + zoom_control(v);
    if (v.has_reader) {
        const bool changed = !reader_words(v).empty();
        out += field("label", "Open in reader view", changed) + "<span class=\"switch\"><input type=\"checkbox\" role=\"switch\" data-host=\"" +
               host + "\"" + aria("Reader view", v.host, changed) + " onchange=\"setReader(this)\"" + (v.reader ? " checked" : "") +
               "><span class=\"track\"></span></span></label>";
    }
    if (v.hidden > 0) {
        out += field("div", hidden_words(v), true) + "<button type=\"button\" class=\"btn btn-sm\" data-host=\"" + host +
               "\" aria-label=\"" + esc("Show hidden elements on " + v.host + " again") + "\" onclick=\"showHidden(this)\">Show them again</button></div>";
    }

    out += "</div><h3 class=\"eyebrow\">Advanced</h3><div class=\"site-g\">" + identity_control(v, ua_presets) + "</div>";

    const std::string question = esc("Forget all settings for " + v.host + "?");
    out += "<div class=\"site-end\"><button type=\"button\" class=\"btn btn-sm btn-del site-reset\" aria-label=\"" +
           esc("Reset this site, " + v.host) + "\" onclick=\"askReset(this)\">Reset this site</button>"
           "<div class=\"confirm\" role=\"group\" aria-label=\"" + question + "\" onkeydown=\"resetKey(event,this)\"><span>" + question +
           "</span><button type=\"button\" class=\"btn btn-sm btn-del\" aria-label=\"" + esc("Reset " + v.host) +
           "\" onclick=\"resetSite(this)\">Reset</button><button type=\"button\" class=\"btn btn-sm\" aria-label=\"" +
           esc("Cancel, keep the settings for " + v.host) + "\" onclick=\"cancelReset(this)\">Cancel</button></div></div></details>";
    return out;
}

// ==================== STYLE AND SCRIPT ====================
// Only what the shared stylesheet does not have: label and control side by side.
inline const char* style_html() {
    return "<style>"
           ".site>summary .site-h{word-break:break-all}.site>summary .site-sum{display:block;margin-top:4px;font-weight:400}"
           ".site h3{margin:16px 0 4px}.site-g{gap:0 24px}"
           ".site-f{display:flex;align-items:center;justify-content:space-between;gap:12px;min-height:44px}.site-f[data-changed]{font-weight:600}.site-f select{flex:none;width:auto;max-width:180px}"
           ".site-f.site-ua select{max-width:280px}"
           ".site-end{margin-top:12px;padding-top:12px;border-top:1px solid var(--border)}.site-end .confirm span{overflow-wrap:anywhere}"
           "</style>";
}

// Saves at once through the page bridge and reloads, keeping the open cards, the place and the focus in sessionStorage.
inline std::string script() {
    return R"JS(
var siteState=null,siteTimer=0;
try{var o=JSON.parse(sessionStorage.getItem('hy_site')||'null');sessionStorage.removeItem('hy_site');
if(o&&Date.now()-o.t<10000){siteState=o;document.documentElement.classList.add('hy-noenter');history.scrollRestoration='manual';}}catch(_){}
function siteCards(){return Array.prototype.slice.call(document.querySelectorAll('#sites>details.site'));}
function siteCard(h){return siteCards().filter(function(c){return c.dataset.host===h;})[0];}
function keepPlace(host,kind){try{var f=document.getElementById('site-q');
sessionStorage.setItem('hy_site',JSON.stringify({open:siteCards().filter(function(c){return c.open;}).map(function(c){return c.dataset.host;}),
y:window.scrollY,host:host,kind:kind,q:f?f.value:'',t:Date.now()}));}catch(_){}}
function reloadSoon(){clearTimeout(siteTimer);siteTimer=setTimeout(function(){location.reload();},150);}
function setPref(s){keepPlace(s.dataset.host,s.dataset.kind);post('site-pref-set:'+JSON.stringify({host:s.dataset.host,kind:s.dataset.kind,value:s.value}));reloadSoon();}
function setReader(c){keepPlace(c.dataset.host,'reader');post('site-pref-set:'+JSON.stringify({host:c.dataset.host,kind:'reader',value:c.checked?'1':'0'}));reloadSoon();}
function showHidden(b){keepPlace(b.dataset.host,'hidden');post('site-pref-set:'+JSON.stringify({host:b.dataset.host,kind:'hidden',value:'clear'}));reloadSoon();}
function askReset(b){b.hidden=true;var c=b.parentNode.querySelector('.confirm');c.classList.add('show');c.querySelector('button:last-child').focus();}
function cancelReset(b){var end=b.closest('.site-end'),r=end.querySelector('.site-reset');end.querySelector('.confirm').classList.remove('show');r.hidden=false;r.focus();}
function resetKey(e,el){if(e.key!=='Escape')return;e.preventDefault();cancelReset(el);}
function resetSite(b){var h=b.closest('.site').dataset.host;keepPlace(h,'clear');post('site-pref-clear:'+JSON.stringify({host:h}));reloadSoon();}
function siteFilter(keep){var f=document.getElementById('site-q');if(!f)return;var raw=f.value.trim(),q=raw.toLowerCase(),all=siteCards(),n=0;
all.forEach(function(c){var on=!q||c.dataset.host===keep||(c.dataset.host+' '+c.querySelector('.site-sum').textContent).toLowerCase().indexOf(q)>=0;c.hidden=!on;if(on)n++;});
document.getElementById('site-cnt').textContent=(q?n+' of ':'')+all.length+' sites';
document.getElementById('site-nomatch').hidden=n>0;
if(!n)document.getElementById('site-nomatch-t').textContent='No matches for \u201c'+raw+'\u201d';}
function siteClear(){var f=document.getElementById('site-q');f.value='';siteFilter();f.focus();}
document.addEventListener('DOMContentLoaded',function(){
var s=siteState,c;
if(s){var f=document.getElementById('site-q');if(f){f.value=s.q||'';if(s.q)siteFilter(s.host);}
siteCards().forEach(function(x){if(s.open.indexOf(x.dataset.host)>=0)x.open=true;});
window.scrollTo(0,s.y);
c=siteCard(s.host);
if(c){var el=c.querySelector(s.kind==='reader'?'input[role=switch]':'[data-kind="'+s.kind+'"]');(el||c.querySelector('summary')).focus({preventScroll:true});}
return;}
var want=new URLSearchParams(location.search).get('site');
c=want&&siteCard(want.toLowerCase());
if(c){c.open=true;c.scrollIntoView();c.querySelector('summary').focus({preventScroll:true});}
});
)JS";
}

}  // namespace horeyeus::site_cards
