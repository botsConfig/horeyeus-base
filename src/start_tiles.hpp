#pragma once
// PEROW start page: the user's own sites (by roman a. s. arco).
// Tiles the user added, in the user's order, kept in config.ini (home_pins) as one tile per line: address TAB name.
// Pure, no file access. build_home_page_html draws the tiles; the page posts cfg_home_pin: messages that apply() handles.

#include "navigation.hpp"
#include "page_actions.hpp"
#include "ui_life.hpp"

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::start_tiles {

// ==================== THE LIST ====================
struct Tile { std::string url, title; };

inline constexpr size_t kMaxTiles = 8;
inline constexpr size_t kMaxUrlBytes = 2000;
inline constexpr size_t kMaxNameChars = 60;

// The address as it is saved, from what was typed; "" when it cannot be used. Only http and https, no user name or
// password, no spaces. "example.com" becomes "https://example.com" (the address bar's own rule, https_first).
inline std::string clean_url(const std::string& typed) {
    const size_t a = typed.find_first_not_of(" \t\r\n\f\v");
    if (a == std::string::npos) return {};
    const std::string trimmed = typed.substr(a, typed.find_last_not_of(" \t\r\n\f\v") - a + 1);
    if (trimmed.size() > kMaxUrlBytes) return {};
    std::string safe;
    for (const char c : trimmed) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u == 0x7f || c == '<' || c == '>' || c == '"' || c == '\\') return {};
        if (c == '\'') safe += "%27";  // the address bar reads a bare quote as search text
        else safe.push_back(c);
    }
    const std::string url = https_first(safe);
    // parse_web_address accepts http:// and https:// only, and no "user@" before the host.
    if (url.size() > kMaxUrlBytes || !parse_web_address(url).valid) return {};
    return url;
}

// The name of a tile: one line, at most 60 characters; the host when nothing was entered.
inline std::string clean_name(const std::string& name, const std::string& url) {
    const std::string clean = ui_life::clean_selection(name, kMaxNameChars);
    return clean.empty() ? ui_life::clean_selection(parse_web_address(url).host, kMaxNameChars) : clean;
}

// Two spellings of one address: scheme and host in any case, and no path is the same as "/".
inline std::string address_key(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    size_t end = url.find_first_of("/?#", scheme + 3);
    if (end == std::string::npos) end = url.size();
    std::string key = url.substr(0, end);
    for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (end == url.size() || url[end] != '/') key.push_back('/');
    return key + url.substr(end);
}

inline int index_of(const std::vector<Tile>& tiles, const std::string& url) {
    const std::string key = address_key(url);
    for (size_t i = 0; i < tiles.size(); ++i)
        if (address_key(tiles[i].url) == key) return static_cast<int>(i);
    return -1;
}

// The saved text is read with the same checks as the form: lines that do not pass are left out.
inline std::vector<Tile> parse(const std::string& text) {
    std::vector<Tile> out;
    for (size_t start = 0; start < text.size() && out.size() < kMaxTiles;) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t tab = line.find('\t');
        const std::string url = clean_url(line.substr(0, tab));
        if (url.empty() || index_of(out, url) >= 0) continue;
        out.push_back({url, clean_name(tab == std::string::npos ? std::string() : line.substr(tab + 1), url)});
    }
    return out;
}

inline std::string serialize(const std::vector<Tile>& tiles) {
    std::string out;
    for (const Tile& t : tiles) out += (out.empty() ? "" : "\n") + t.url + "\t" + t.title;
    return out;
}

// ==================== CHANGES ====================
// Each change returns the message to show ("" = nothing to say).
inline std::string add(std::vector<Tile>& tiles, const std::string& name, const std::string& typed) {
    const std::string url = clean_url(typed);
    if (url.empty()) return "That address cannot be used";
    const std::string title = clean_name(name, url);
    const int at = index_of(tiles, url);
    if (at >= 0) {  // already an own site: a new name, never a second tile
        tiles[at].title = title;
        return "Updated " + title;
    }
    if (tiles.size() >= kMaxTiles) return "You can keep up to 8 sites";
    tiles.push_back({url, title});
    return "Added " + title;
}

inline std::string edit(std::vector<Tile>& tiles, const std::string& old_url, const std::string& name, const std::string& typed) {
    const int at = index_of(tiles, old_url);
    if (at < 0) return {};
    const std::string url = clean_url(typed);
    if (url.empty()) return "That address cannot be used";
    const std::string title = clean_name(name, url);
    const int other = index_of(tiles, url);
    if (other >= 0 && other != at) {  // the new address is another own site: keep that one, drop the edited one
        tiles[other].title = title;
        tiles.erase(tiles.begin() + at);
        return "Updated " + title;
    }
    tiles[at] = {url, title};
    return "Saved " + title;
}

inline std::string remove(std::vector<Tile>& tiles, const std::string& url) {
    const int at = index_of(tiles, url);
    if (at < 0) return {};
    const std::string title = tiles[at].title;
    tiles.erase(tiles.begin() + at);
    return "Removed " + title;
}

// Puts a tile at another place (0-based, kept inside the list). No message.
inline void move(std::vector<Tile>& tiles, const std::string& url, int to) {
    const int at = index_of(tiles, url);
    if (at < 0) return;
    const Tile t = tiles[at];
    tiles.erase(tiles.begin() + at);
    if (to < 0) to = 0;
    if (to > static_cast<int>(tiles.size())) to = static_cast<int>(tiles.size());
    tiles.insert(tiles.begin() + to, t);
}

// ==================== PAGE MESSAGE ====================
struct Applied { std::string text, message; };

// The payload of cfg_home_pin: (fields percent-encoded): add|name|url, edit|old url|name|url, del|url, move|url|place.
// Returns the new text of home_pins (the old text unchanged when nothing changes) and the message to show.
inline Applied apply(const std::string& payload, const std::string& text) {
    std::vector<std::string> f;
    for (size_t start = 0; f.size() < 5;) {
        const size_t bar = payload.find('|', start);
        f.push_back(page_actions::url_decode(payload.substr(start, bar == std::string::npos ? std::string::npos : bar - start)));
        if (bar == std::string::npos) break;
        start = bar + 1;
    }
    std::vector<Tile> tiles = parse(text);
    const std::string before = serialize(tiles);
    std::string message;
    if (f[0] == "add" && f.size() == 3) {
        message = add(tiles, f[1], f[2]);
    } else if (f[0] == "edit" && f.size() == 4) {
        message = edit(tiles, f[1], f[2], f[3]);
    } else if (f[0] == "del" && f.size() == 2) {
        message = remove(tiles, f[1]);
    } else if (f[0] == "move" && f.size() == 3 && f[2].size() == 1 && f[2][0] >= '0' && f[2][0] <= '9') {
        move(tiles, f[1], f[2][0] - '0');
    }
    const std::string after = serialize(tiles);
    return {after == before ? text : after, message};
}

// ==================== PAGE MARKUP ====================
// `icon` is the plus sign of the shared icon set. In the tile row the button is a tile of its own; under the
// "no sites yet" text it is an ordinary button.
inline std::string add_button_html(bool as_tile, const std::string& icon) {
    const std::string open = "<button type=\"button\" class=\"" + std::string(as_tile ? "tile tile-add" : "btn btn-sm") +
                             "\" id=\"site-add\" aria-expanded=\"false\" aria-controls=\"site-form\">";
    if (as_tile)
        return open + "<span class=\"tile-icon\" aria-hidden=\"true\">" + icon + "</span><span class=\"tile-label\">Add site</span></button>";
    return open + icon + "Add site</button>";
}

// The one form of the page, hidden until the script opens it.
inline const char* form_html() {
    return "<div class=\"site-form\" id=\"site-form\" hidden><form class=\"card\" onsubmit=\"siteSave();return false\" aria-labelledby=\"site-form-h\">"
           "<h2 id=\"site-form-h\">Add a site</h2>"
           "<label class=\"muted\" for=\"site-url\">Address</label><input id=\"site-url\" class=\"input\" type=\"text\" inputmode=\"url\" autocomplete=\"off\" spellcheck=\"false\" maxlength=\"2000\" placeholder=\"example.com\" aria-describedby=\"site-err\">"
           "<p id=\"site-err\" class=\"site-err\" role=\"alert\"></p>"
           "<label class=\"muted\" for=\"site-name\">Name (optional)</label><input id=\"site-name\" class=\"input\" type=\"text\" autocomplete=\"off\" maxlength=\"60\" aria-describedby=\"site-name-h\">"
           "<p class=\"muted\" id=\"site-name-h\">Leave empty to use the site's address as its name.</p>"
           "<div class=\"actions\"><button type=\"submit\" class=\"btn btn-primary\">Save</button><button type=\"button\" class=\"btn btn-ghost\" onclick=\"siteClose()\">Cancel</button></div>"
           "<div class=\"actions\" id=\"site-more\" hidden><button type=\"button\" class=\"btn btn-sm\" id=\"site-earlier\" onclick=\"siteMove(-1)\">Move earlier</button>"
           "<button type=\"button\" class=\"btn btn-sm\" id=\"site-later\" onclick=\"siteMove(1)\">Move later</button>"
           "<button type=\"button\" class=\"btn btn-sm btn-del\" aria-label=\"Remove site from the start page\" onclick=\"siteRemove()\">Remove</button></div>"
           "</form></div>";
}

// Part of the start page script (post() and validSearchHost() come from home_page_script_body).
inline const char* script() {
    return R"PIN(
// Own sites: one form under the tiles, opened by "Add site" or a tile's "Edit site" button.
let siteEdit=null,siteOpener=null;
function siteEl(id){return document.getElementById(id);}
function siteEnc(a){return a.map(encodeURIComponent).join('|');}
// The same rule as the browser's own check (which runs again): a web address without spaces, user name or password.
function siteUrl(raw){const u=raw.trim();if(!u||u.length>2000||/[\x00-\x20\x7f<>"\\]/.test(u))return false;
 const host=u.replace(/^https?:\/\//i,'').split(/[/?#]/)[0].toLowerCase(),m=host.match(/^(\[[0-9a-f:.]+\]|[a-z0-9-]+(?:\.[a-z0-9-]+)*)(?::([0-9]{1,5}))?$/);
 if(!m||(m[2]&&!(+m[2]>0&&+m[2]<=65535)))return false;
 return (m[1]==='localhost'||m[1][0]==='['||m[1].includes('.'))&&validSearchHost(m[1]);}
function siteError(bad){const f=siteEl('site-url');siteEl('site-err').textContent=bad?'Enter a web address like example.com':'';
 if(bad){f.setAttribute('aria-invalid','true');f.focus();}else f.removeAttribute('aria-invalid');}
function siteBusy(on){siteEl('site-form').querySelectorAll('button').forEach(b=>{b.disabled=on;});}
function sitePost(parts){siteBusy(true);post('cfg_home_pin:'+siteEnc(parts));}
function siteOpen(opener,tile){const wrap=siteEl('site-form');if(!wrap)return;if(siteOpener)siteOpener.setAttribute('aria-expanded','false');
 const d=tile?tile.dataset:null;siteOpener=opener;siteEdit=d?{url:d.pinUrl,i:+d.pinI,n:+d.pinN}:null;
 siteEl('site-form-h').textContent=d?'Edit site':'Add a site';
 const url=siteEl('site-url');url.value=d?d.pinUrl:'';siteEl('site-name').value=d?d.pinName:'';
 siteBusy(false);siteError(false);siteEl('site-more').hidden=!d;
 if(d){siteEl('site-earlier').disabled=siteEdit.i<=0;siteEl('site-later').disabled=siteEdit.i>=siteEdit.n-1;}
 wrap.hidden=false;opener.setAttribute('aria-expanded','true');url.focus();if(d)url.select();}
function siteClose(){const wrap=siteEl('site-form');if(!wrap||wrap.hidden)return;wrap.hidden=true;siteEdit=null;
 if(siteOpener){siteOpener.setAttribute('aria-expanded','false');siteOpener.focus();}siteOpener=null;}
function siteSave(){const url=siteEl('site-url').value.trim(),name=siteEl('site-name').value;
 if(!siteUrl(url)){siteError(true);return;}
 sitePost(siteEdit?['edit',siteEdit.url,name,url]:['add',name,url]);}
function siteRemove(){if(siteEdit)sitePost(['del',siteEdit.url]);}
// A move loads the page again: remember the site and the button so the form opens there once more.
function siteMove(step){if(!siteEdit)return;const to=siteEdit.i+step;if(to<0||to>=siteEdit.n)return;
 try{sessionStorage.hy_site_edit=JSON.stringify({url:siteEdit.url,act:step<0?'earlier':'later',t:Date.now()});}catch(_){}
 sitePost(['move',siteEdit.url,String(to)]);}
function siteRestore(){let s=null;try{s=JSON.parse(sessionStorage.hy_site_edit||'null');delete sessionStorage.hy_site_edit;}catch(_){}
 if(!s||!(Date.now()-s.t<10000))return;
 const tile=Array.from(document.querySelectorAll('.tile-own')).find(t=>t.dataset.pinUrl===s.url);if(!tile)return;
 siteOpen(tile.querySelector('[data-pin-act]'),tile);
 let b=siteEl(s.act==='earlier'?'site-earlier':'site-later');if(b.disabled)b=siteEl(s.act==='earlier'?'site-later':'site-earlier');b.focus();}
function siteAct(b){if(b.dataset.pinAct==='keep')post('cfg_home_pin:'+siteEnc(['add',b.dataset.pinName||'',b.dataset.pinUrl||'']));
 else siteOpen(b,b.closest('.tile'));}
document.addEventListener('click',e=>{const t=e.target&&e.target.closest?e.target.closest('[data-pin-act],#site-add'):null;if(!t)return;
 e.preventDefault();if(t.id==='site-add'){siteOpen(t,null);return;}e.stopPropagation();siteAct(t);},true);
document.addEventListener('keydown',e=>{if(e.key!=='Enter'&&e.key!==' ')return;const b=e.target&&e.target.getAttribute&&e.target.getAttribute('data-pin-act')?e.target:null;
 if(b){e.preventDefault();e.stopPropagation();siteAct(b);}},true);
document.addEventListener('keydown',e=>{if(e.key!=='Escape'||e.isComposing)return;const w=siteEl('site-form');
 if(w&&!w.hidden&&(w.contains(e.target)||e.target===siteOpener||e.target===document.body)){e.preventDefault();siteClose();}});
document.addEventListener('input',e=>{if(e.target&&e.target.id==='site-url')siteError(false);});
document.addEventListener('DOMContentLoaded',siteRestore);
)PIN";
}

}  // namespace horeyeus::start_tiles
