#pragma once
// Installs, stores and applies user extensions (.pext) and builds the page scripts that run them.

#include "navigation.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

// ==================== EXTENSION RECORD ====================
struct HoreyeusExtension {
    std::string id;
    std::string name;
    std::string version = "1.0.0";
    std::string author = "local";
    std::string description;
    std::string site_pattern = "*";
    std::string js_code;
    std::string css_code;
    bool global = true;
    bool enabled = true;
    std::string installed_at;
    // Optional start-page dock metadata (dev beta layouts).
    std::string dock_icon;      // eye|lock|book|palette|shield|star|bolt|grid, else empty
    std::string dock_subtitle;  // plain text, <= 40 chars
    std::vector<std::pair<std::string, std::string>> dock_actions;  // id -> label, max 4
    // Hosts where the user turned this extension off (a host also covers its subdomains). Stored as an extra
    // "excluded_hosts=a.org,b.org" line; older files have none and older browsers ignore the line.
    std::vector<std::string> excluded_hosts;
};

// ==================== EXTENSIONS MANAGER ====================
class ExtensionsManager {
public:
    // ==================== LIFECYCLE AND LOOKUP ====================
    void init(const std::string& dir) {
        dir_ = dir;
        extensions_.clear();
        if (dir_.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        if (!std::filesystem::exists(dir_, ec)) return;

        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(dir_, ec)) {
            if (entry.is_regular_file() && entry.path().extension() == ".pext") {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            HoreyeusExtension ext;
            if (load_pext_file(f, ext)) {
                extensions_.push_back(std::move(ext));
            }
        }
    }

    const std::string& storage_dir() const { return dir_; }
    const std::vector<HoreyeusExtension>& all() const { return extensions_; }

    const HoreyeusExtension* find(const std::string& id) const {
        for (const auto& e : extensions_) {
            if (e.id == id) return &e;
        }
        return nullptr;
    }

    HoreyeusExtension* find_mut(const std::string& id) {
        for (auto& e : extensions_) {
            if (e.id == id) return &e;
        }
        return nullptr;
    }

    HoreyeusExtension install_or_update(HoreyeusExtension ext) {
        ext.id = sanitize_id(ext.id.empty() ? ext.name : ext.id);
        if (ext.id.empty()) {
            ext.id = "ext-" + std::to_string(static_cast<long long>(std::time(nullptr)));
        }
        if (ext.name.empty()) ext.name = ext.id;
        if (ext.version.empty()) ext.version = "1.0.0";
        if (ext.author.empty()) ext.author = "local";
        if (ext.global) {
            if (ext.site_pattern.empty()) ext.site_pattern = "*";
        } else {
            if (ext.site_pattern.empty() || ext.site_pattern == "*") {
                ext.site_pattern = "example.com";
            }
        }
        if (ext.installed_at.empty()) ext.installed_at = current_timestamp();
        if (ext.excluded_hosts.empty()) {
            // Pages that edit an extension do not know its per-site exclusions: keep what is stored.
            if (const HoreyeusExtension* old = find(ext.id)) ext.excluded_hosts = old->excluded_hosts;
        }

        if (!save_pext_file(ext)) return {};
        for (auto& existing : extensions_) {
            if (existing.id == ext.id) {
                existing = ext;
                return existing;
            }
        }
        extensions_.push_back(ext);
        return extensions_.back();
    }

    bool remove(const std::string& id) {
        auto it = std::find_if(extensions_.begin(), extensions_.end(),
                               [&](const HoreyeusExtension& e) { return e.id == id; });
        if (it == extensions_.end()) return false;
        if (!dir_.empty()) {
            std::error_code ec;
            std::filesystem::remove(std::filesystem::path(dir_) / (id + ".pext"), ec);
            if (ec) return false;
        }
        extensions_.erase(it);
        return true;
    }

    bool set_enabled(const std::string& id, bool enabled) {
        HoreyeusExtension* ext = find_mut(id);
        if (!ext) return false;
        HoreyeusExtension updated = *ext;
        updated.enabled = enabled;
        if (!save_pext_file(updated)) return false;
        *ext = updated;
        return true;
    }

    bool set_scope(const std::string& id, bool global, const std::string& site_pattern) {
        HoreyeusExtension* ext = find_mut(id);
        if (!ext) return false;
        HoreyeusExtension updated = *ext;
        updated.global = global;
        updated.site_pattern = global ? "*" : (site_pattern.empty() ? "example.com" : site_pattern);
        if (!save_pext_file(updated)) return false;
        *ext = updated;
        return true;
    }

    // ==================== TURNING AN EXTENSION OFF PER SITE ====================
    // The lower-case host of an address or a bare host name ("" when it is neither); "www." is kept.
    static std::string normalize_exclusion_host(const std::string& url_or_host) {
        std::string h = url_or_host;
        const auto a = h.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return {};
        h = h.substr(a, h.find_last_not_of(" \t\r\n") - a + 1);
        const auto scheme = h.find("://");
        if (scheme != std::string::npos) h.erase(0, scheme + 3);
        h = h.substr(0, h.find_first_of("/?#:"));
        for (char& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        while (!h.empty() && h.back() == '.') h.pop_back();
        if (h.empty() || h.size() > 253 || h.front() == '.' || h.front() == '-') return {};
        for (unsigned char c : h) if (!(std::isalnum(c) || c == '-' || c == '.')) return {};
        if (h.find("..") != std::string::npos) return {};
        return h;
    }

    // Turns the extension off (excluded = true) or back on (false) for a host and its subdomains. False when the
    // extension is unknown, the host is not valid or the file cannot be saved. Adding a host twice and removing a
    // host that is not listed both succeed.
    bool set_extension_excluded(const std::string& ext_id, const std::string& host, bool excluded) {
        HoreyeusExtension* ext = find_mut(ext_id);
        const std::string h = normalize_exclusion_host(host);
        if (!ext || h.empty()) return false;
        HoreyeusExtension updated = *ext;
        auto it = std::find(updated.excluded_hosts.begin(), updated.excluded_hosts.end(), h);
        if (excluded && it == updated.excluded_hosts.end()) {
            if (updated.excluded_hosts.size() >= kMaxExcludedHosts) return false;
            updated.excluded_hosts.push_back(h);
        } else if (!excluded && it != updated.excluded_hosts.end()) {
            updated.excluded_hosts.erase(it);
        } else {
            return true;
        }
        if (!save_pext_file(updated)) return false;
        *ext = updated;
        return true;
    }

    std::vector<std::string> excluded_hosts(const std::string& ext_id) const {
        const HoreyeusExtension* ext = find(ext_id);
        return ext ? ext->excluded_hosts : std::vector<std::string>();
    }

    // False when the extension is unknown or when the host of `url_or_host`, or a parent domain of it, is on the
    // extension's excluded list; true otherwise. This is only the per-site switch: whether the extension is enabled
    // and whether its site_pattern fits is still decided by matches_url and the page script, unchanged.
    bool is_extension_allowed(const std::string& ext_id, const std::string& url_or_host) const {
        const HoreyeusExtension* ext = find(ext_id);
        if (!ext) return false;
        return !host_is_excluded(*ext, url_or_host);
    }

    static bool host_is_excluded(const HoreyeusExtension& ext, const std::string& url_or_host) {
        const std::string h = normalize_exclusion_host(url_or_host);
        if (h.empty()) return false;
        for (const std::string& x : ext.excluded_hosts) {
            if (h == x) return true;
            if (h.size() > x.size() + 1 && h.compare(h.size() - x.size(), x.size(), x) == 0 && h[h.size() - x.size() - 1] == '.') return true;
        }
        return false;
    }

    static constexpr size_t kMaxExcludedHosts = 200;

    // ==================== ID AND URL MATCHING ====================
    static std::string sanitize_id(const std::string& raw) {
        std::string out;
        out.reserve(raw.size());
        for (unsigned char c : raw) {
            if (std::isalnum(c) || c == '-' || c == '_') {
                out.push_back(static_cast<char>(std::tolower(c)));
            } else if (c == ' ' || c == '.') {
                if (!out.empty() && out.back() != '-') out.push_back('-');
            }
        }
        while (!out.empty() && out.front() == '-') out.erase(out.begin());
        while (!out.empty() && out.back() == '-') out.pop_back();
        if (out.size() > 48) out.resize(48);
        return out;
    }

    static std::string extract_host(const std::string& url) {
        size_t pos = url.find("://");
        size_t start = (pos == std::string::npos) ? 0 : pos + 3;
        size_t end = url.find_first_of(":/?#", start);
        std::string host = (end == std::string::npos) ? url.substr(start) : url.substr(start, end - start);
        for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return host;
    }

    static bool matches_url(const HoreyeusExtension& ext, const std::string& url) {
        const auto u = parse_web_address(url);
        if (!ext.enabled || !u.valid) return false;
        if (ext.global) return true;

        std::string patterns = ext.site_pattern;
        for (char& c : patterns) {
            if (c == ';' || std::isspace(static_cast<unsigned char>(c))) c = ',';
        }
        std::istringstream in(patterns);
        std::string t;
        while (std::getline(in, t, ',')) {
            if (t.empty()) continue;
            if (t == "*" || t == "<all_urls>") return true;
            const bool absolute = (t.find("://") != std::string::npos);
            const bool wildcard = (t.rfind("*.", 0) == 0);
            if (wildcard) t = t.substr(2);
            const auto p = parse_web_address(absolute ? t : ("https://" + t));
            if (!p.valid) continue;
            const bool allow_subdomains = wildcard || (!absolute && p.path == "/");
            const bool host_ok = (u.host == p.host) ||
                (allow_subdomains && u.host.size() > p.host.size() + 1 &&
                 u.host.compare(u.host.size() - p.host.size(), p.host.size(), p.host) == 0 &&
                 u.host[u.host.size() - p.host.size() - 1] == '.');
            if (!host_ok) continue;
            if (absolute && u.scheme != p.scheme) continue;
            if (u.port != p.port) continue;
            const bool path_ok = (p.path == "/") ||
                (u.path == p.path) ||
                (u.path.rfind(p.path.back() == '/' ? p.path : (p.path + "/"), 0) == 0);
            if (path_ok) return true;
        }
        return false;
    }

    // ==================== SCRIPT GENERATION ====================
    static std::string js_string_literal(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 16);
        out.push_back('"');
        for (unsigned char c : s) {
            switch (c) {
                case '\\': out += "\\\\"; break;
                case '"': out += "\\\""; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '<': out += "\\u003c"; break;
                case '>': out += "\\u003e"; break;
                case '&': out += "\\u0026"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                        out += buf;
                    } else {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
            }
        }
        out.push_back('"');
        return out;
    }

    static std::string excluded_hosts_js(const std::vector<std::string>& hosts) {
        std::string out = "[";
        for (size_t i = 0; i < hosts.size(); ++i) out += (i ? "," : "") + js_string_literal(hosts[i]);
        return out + "]";
    }

    static std::string build_live_remove_script(const std::string& ext_id) {
        std::ostringstream js;
        js << "(function(){\n"
           << "  try {\n"
           << "    var id = " << js_string_literal(ext_id) << ";\n"
           << "    if (window.__horeyeusExtCleanup && typeof window.__horeyeusExtCleanup[id] === 'function') {\n"
           << "      try { window.__horeyeusExtCleanup[id](); } catch(_) {}\n"
           << "      delete window.__horeyeusExtCleanup[id];\n"
           << "    }\n"
           << "    document.querySelectorAll('[data-horeyeus-ext=\"' + id + '\"]').forEach(function(el){ el.remove(); });\n"
           << "    if (window.__horeyeusExtensions) delete window.__horeyeusExtensions[id];\n"
           << "  } catch(_) {}\n"
           << "})();\n";
        return js.str();
    }

    static std::string build_live_apply_script(const HoreyeusExtension& ext) {
        if (!ext.enabled) return build_live_remove_script(ext.id);
        std::ostringstream js;
        js << "(function(){\n"
           << "  try {\n"
           << "    var href = String(location.href || '');\n"
           << "    if (href.indexOf('perow://') === 0 || href.indexOf('about:') === 0) return;\n"
           << "    var host = String(location.hostname || '').toLowerCase();\n"
           << "    var isGlobal = " << (ext.global ? "true" : "false") << ";\n"
           << "    var pattern = " << js_string_literal(ext.site_pattern) << ";\n"
           << "    function matchSite() {\n"
           << "      var u; try {u=new URL(href);} catch(_){return false;}\n"
           << "      if (!/^https?:$/.test(u.protocol)) return false;\n"
           << (ext.excluded_hosts.empty() ? std::string() :
               "      var excluded = " + excluded_hosts_js(ext.excluded_hosts) + ";\n"
               "      for (var xi = 0; xi < excluded.length; xi++) { if (u.hostname === excluded[xi] || u.hostname.slice(-(excluded[xi].length + 1)) === '.' + excluded[xi]) return false; }\n")
           << "      if (isGlobal) return true;\n"
           << "      return pattern.split(/[,;\\s]+/).some(function(t){\n"
           << "        if(t==='*'||t==='<all_urls>')return true;\n"
           << "        var absolute=t.indexOf('://')>=0, wildcard=t.indexOf('*.')===0;\n"
           << "        if(wildcard)t=t.slice(2);\n"
           << "        if(!/^(https?:\\/\\/)?(\\[[0-9a-fA-F:]+\\]|[A-Za-z0-9.-]+)(:[0-9]{1,5})?([^\\s\\\\]*)$/.test(t))return false;\n"
           << "        try {var p=new URL(absolute?t:'https://'+t);\n"
           << "          return (u.hostname===p.hostname||(wildcard&&u.hostname.endsWith('.'+p.hostname)))&&(!absolute||u.protocol===p.protocol)&&u.port===p.port&&u.pathname.indexOf(p.pathname)===0;\n"
           << "        }catch(_){return false;}\n"
           << "      });\n"
           << "    }\n"
           << "    var id = " << js_string_literal(ext.id) << ";\n"
           << "    window.__horeyeusExtCleanup = window.__horeyeusExtCleanup || {};\n"
           << "    window.__horeyeusExtensions = window.__horeyeusExtensions || {};\n"
           << "    if (typeof window.__horeyeusExtCleanup[id] === 'function') {\n"
           << "      try { window.__horeyeusExtCleanup[id](); } catch(_) {}\n"
           << "      delete window.__horeyeusExtCleanup[id];\n"
           << "    }\n"
           << "    document.querySelectorAll('[data-horeyeus-ext=\"' + id + '\"]').forEach(function(el){ el.remove(); });\n"
           << "    if (!matchSite()) { delete window.__horeyeusExtensions[id]; return; }\n"
           << "    var css = " << js_string_literal(ext.css_code) << ";\n"
           << "    if (css && css.trim()) {\n"
           << "      var st = document.createElement('style');\n"
           << "      st.setAttribute('data-horeyeus-ext', id);\n"
           << "      st.textContent = css;\n"
           << "      (document.head || document.documentElement).appendChild(st);\n"
           << "    }\n"
           << "    var perowExt = {\n"
           << "      id: id,\n"
           << "      name: " << js_string_literal(ext.name) << ",\n"
           << "      version: " << js_string_literal(ext.version) << ",\n"
           << "      appendCSS: function(c) {\n"
           << "        var s = document.createElement('style');\n"
           << "        s.setAttribute('data-horeyeus-ext', id);\n"
           << "        s.textContent = String(c || '');\n"
           << "        (document.head || document.documentElement).appendChild(s);\n"
           << "        return s;\n"
           << "      },\n"
           << "      appendHTML: function(sel, html) {\n"
           << "        var target = sel ? document.querySelector(sel) : document.body;\n"
           << "        if (!target) return null;\n"
           << "        var wrap = document.createElement('div');\n"
           << "        wrap.setAttribute('data-horeyeus-ext', id);\n"
           << "        wrap.innerHTML = String(html || '');\n"
           << "        target.appendChild(wrap);\n"
           << "        return wrap;\n"
           << "      },\n"
           << "      onCleanup: function(fn) { if (typeof fn === 'function') window.__horeyeusExtCleanup[id] = fn; }\n"
           << "    };\n"
           << "    window.__horeyeusExtensions[id] = { name: perowExt.name, version: perowExt.version, active: true };\n"
           << "    var code = " << js_string_literal(ext.js_code) << ";\n"
           << "    if (code && code.trim()) {\n"
           << "      var fn = new Function('perowExt', 'horeyeusExt', 'prowseirExt', code);\n"  // older names: .pext files of earlier releases
           << "      fn(perowExt, perowExt, perowExt);\n"
           << "    }\n"
           << "  } catch(err) {\n"
           << "    try { console.error('[PEROW Ext Error]', err); } catch(_) {}\n"
           << "  }\n"
           << "})();\n";
        return js.str();
    }

    std::string build_all_active_script() const {
        std::ostringstream out;
        for (const auto& ext : extensions_) {
            if (ext.enabled) {
                out << build_live_apply_script(ext) << "\n";
            }
        }
        return out.str();
    }

    // ==================== EXPORT AND PAYLOAD PARSING ====================
    std::string export_all_json() const {
        std::ostringstream out;
        out << "[";
        for (size_t i = 0; i < extensions_.size(); ++i) {
            const auto& e = extensions_[i];
            if (i > 0) out << ",";
            out << "{"
                << "\"id\":" << js_string_literal(e.id) << ","
                << "\"name\":" << js_string_literal(e.name) << ","
                << "\"version\":" << js_string_literal(e.version) << ","
                << "\"author\":" << js_string_literal(e.author) << ","
                << "\"description\":" << js_string_literal(e.description) << ","
                << "\"site_pattern\":" << js_string_literal(e.site_pattern) << ","
                << "\"js_code\":" << js_string_literal(e.js_code) << ","
                << "\"css_code\":" << js_string_literal(e.css_code) << ","
                << "\"global\":" << (e.global ? "true" : "false") << ","
                << "\"enabled\":" << (e.enabled ? "true" : "false") << ","
                << "\"installed_at\":" << js_string_literal(e.installed_at) << ","
                << "\"dock_icon\":" << js_string_literal(e.dock_icon) << ","
                << "\"dock_subtitle\":" << js_string_literal(e.dock_subtitle) << ","
                << "\"dock_actions\":" << js_string_literal(format_dock_actions(e.dock_actions))
                << "}";
        }
        out << "]";
        return out.str();
    }

    // Minimal resilient JSON object parser for extension install/save bridge payloads
    static HoreyeusExtension parse_json_payload(const std::string& json) {
        HoreyeusExtension ext;
        ext.id = extract_json_string(json, "id");
        ext.name = extract_json_string(json, "name");
        ext.version = extract_json_string(json, "version");
        ext.author = extract_json_string(json, "author");
        ext.description = extract_json_string(json, "description");
        ext.site_pattern = extract_json_string(json, "site_pattern");
        ext.js_code = extract_json_string(json, "js_code");
        ext.css_code = extract_json_string(json, "css_code");
        bool has_global = false;
        bool gval = extract_json_bool(json, "global", has_global);
        if (has_global) ext.global = gval;
        else ext.global = (ext.site_pattern.empty() || ext.site_pattern == "*");
        bool has_enabled = false;
        bool eval = extract_json_bool(json, "enabled", has_enabled);
        if (has_enabled) ext.enabled = eval;
        ext.dock_icon = clean_dock_icon(extract_json_string(json, "dock_icon"));
        ext.dock_subtitle = clean_dock_subtitle(extract_json_string(json, "dock_subtitle"));
        ext.dock_actions = parse_dock_actions(extract_json_string(json, "dock_actions"));
        if (ext.version.empty()) ext.version = "1.0.0";
        if (ext.author.empty()) ext.author = "local";
        return ext;
    }

    // ==================== DOCK METADATA ====================
    static std::string clean_dock_icon(const std::string& v) {
        static const char* kIcons[] = {"eye", "lock", "book", "palette", "shield", "star", "bolt", "grid"};
        for (const char* i : kIcons) if (v == i) return v;
        return {};
    }
    static std::string printable_ascii_or_utf8(const std::string& s, size_t max_chars) {
        std::string out;
        size_t chars = 0;
        for (unsigned char c : s) {
            if (c < 0x20 || c == 0x7f) continue;       // strip control chars
            if ((c & 0xC0) != 0x80) {                  // start of a code point
                if (chars >= max_chars) break;
                ++chars;
            }
            out.push_back(static_cast<char>(c));
        }
        size_t b = out.find_first_not_of(' ');
        size_t e = out.find_last_not_of(' ');
        return b == std::string::npos ? std::string() : out.substr(b, e - b + 1);
    }
    static std::string clean_dock_subtitle(const std::string& v) { return printable_ascii_or_utf8(v, 40); }
    static bool valid_dock_action_id(const std::string& id) {
        if (id.empty() || id.size() > 24) return false;
        for (char c : id) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
        }
        return true;
    }
    static std::vector<std::pair<std::string, std::string>> parse_dock_actions(const std::string& raw) {
        std::vector<std::pair<std::string, std::string>> out;
        size_t pos = 0;
        while (pos <= raw.size() && out.size() < 4) {
            size_t bar = raw.find('|', pos);
            std::string item = raw.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
            size_t colon = item.find(':');
            if (colon != std::string::npos) {
                std::string id = item.substr(0, colon);
                std::string label = printable_ascii_or_utf8(item.substr(colon + 1), 18);
                if (valid_dock_action_id(id) && !label.empty()) out.emplace_back(id, label);
            }
            if (bar == std::string::npos) break;
            pos = bar + 1;
        }
        return out;
    }
    static std::string format_dock_actions(const std::vector<std::pair<std::string, std::string>>& acts) {
        std::string out;
        for (const auto& a : acts) {
            if (!out.empty()) out += "|";
            std::string label;
            for (char c : a.second) if (c != '|') label.push_back(c);
            out += a.first + ":" + label;
        }
        return out;
    }

    // The text of a .pext file: "key=value" lines, then "---CODE---" and the script, then "---CSS---" and the style.
    static void parse_pext_text(const std::string& content, HoreyeusExtension& ext) {
        const std::string kCodeMarker = "\n---CODE---\n";
        const std::string kCssMarker = "\n---CSS---\n";
        size_t code_pos = content.find(kCodeMarker);
        std::string header = (code_pos == std::string::npos) ? content : content.substr(0, code_pos);
        if (code_pos != std::string::npos) {
            std::string rest = content.substr(code_pos + kCodeMarker.size());
            size_t css_pos = rest.find(kCssMarker);
            if (css_pos == std::string::npos) {
                ext.js_code = rest;
            } else {
                ext.js_code = rest.substr(0, css_pos);
                ext.css_code = rest.substr(css_pos + kCssMarker.size());
            }
        }

        std::istringstream hs(header);
        std::string line;
        while (std::getline(hs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            if (k == "id") ext.id = v;
            else if (k == "name") ext.name = v;
            else if (k == "version") ext.version = v;
            else if (k == "author") ext.author = v;
            else if (k == "description") ext.description = v;
            else if (k == "site_pattern") ext.site_pattern = v;
            else if (k == "global") ext.global = (v == "1" || v == "true");
            else if (k == "enabled") ext.enabled = (v == "1" || v == "true");
            else if (k == "installed_at") ext.installed_at = v;
            else if (k == "dock_icon") ext.dock_icon = clean_dock_icon(v);
            else if (k == "dock_subtitle") ext.dock_subtitle = clean_dock_subtitle(v);
            else if (k == "dock_actions") ext.dock_actions = parse_dock_actions(v);
            else if (k == "excluded_hosts") ext.excluded_hosts = parse_excluded_hosts(v);
        }
    }

    // "a.org,b.org" -> clean, lower-case, no duplicates; anything that is not a host is dropped.
    static std::vector<std::string> parse_excluded_hosts(const std::string& v) {
        std::vector<std::string> out;
        std::istringstream in(v);
        std::string t;
        while (std::getline(in, t, ',') && out.size() < kMaxExcludedHosts) {
            const std::string h = normalize_exclusion_host(t);
            if (!h.empty() && std::find(out.begin(), out.end(), h) == out.end()) out.push_back(h);
        }
        return out;
    }

private:
    // ==================== PERSISTENCE (.PEXT FILES) ====================
    static std::string current_timestamp() {
        std::time_t now = std::time(nullptr);
        char buf[32] = {};
        std::tm* tm_ptr = std::gmtime(&now);
        if (tm_ptr) {
            std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M UTC", tm_ptr);
        }
        return buf;
    }

    static std::string strip_newlines(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == '\r' || c == '\n') out.push_back(' ');
            else out.push_back(c);
        }
        return out;
    }

    bool save_pext_file(const HoreyeusExtension& ext) const {
        if (dir_.empty() || ext.id.empty()) return false;
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        std::filesystem::path target = std::filesystem::path(dir_) / (ext.id + ".pext");
        std::filesystem::path tmp = target;
        tmp += ".tmp." + std::to_string(platform::current_pid());
        {
            std::ofstream out(tmp, std::ios::trunc | std::ios::binary);
            if (!out) return false;
            out << "id=" << strip_newlines(ext.id) << "\n"
                << "name=" << strip_newlines(ext.name) << "\n"
                << "version=" << strip_newlines(ext.version) << "\n"
                << "author=" << strip_newlines(ext.author) << "\n"
                << "description=" << strip_newlines(ext.description) << "\n"
                << "site_pattern=" << strip_newlines(ext.site_pattern) << "\n"
                << "global=" << (ext.global ? "1" : "0") << "\n"
                << "enabled=" << (ext.enabled ? "1" : "0") << "\n"
                << "installed_at=" << strip_newlines(ext.installed_at) << "\n";
            if (!ext.dock_icon.empty()) out << "dock_icon=" << strip_newlines(ext.dock_icon) << "\n";
            if (!ext.dock_subtitle.empty()) out << "dock_subtitle=" << strip_newlines(ext.dock_subtitle) << "\n";
            if (!ext.dock_actions.empty()) out << "dock_actions=" << strip_newlines(format_dock_actions(ext.dock_actions)) << "\n";
            if (!ext.excluded_hosts.empty()) {
                out << "excluded_hosts=";
                for (size_t i = 0; i < ext.excluded_hosts.size(); ++i) out << (i ? "," : "") << strip_newlines(ext.excluded_hosts[i]);
                out << "\n";
            }
            out << "---CODE---\n"
                << ext.js_code << "\n"
                << "---CSS---\n"
                << ext.css_code;
            out.flush();
            if (!out.good()) {
                std::filesystem::remove(tmp, ec);
                return false;
            }
        }
        std::filesystem::rename(tmp, target, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
        return true;
    }

    static bool load_pext_file(const std::filesystem::path& path, HoreyeusExtension& ext) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        std::string content = ss.str();

        parse_pext_text(content, ext);
        if (ext.id.empty()) ext.id = path.stem().string();
        if (ext.id != sanitize_id(ext.id)) return false;
        if (ext.name.empty()) ext.name = ext.id;
        return !ext.id.empty();
    }

    // ==================== JSON SCAN HELPERS ====================
    static size_t find_json_key(const std::string& json, const std::string& key) {
        std::string needle = "\"" + key + "\"";
        size_t pos = 0;
        while ((pos = json.find(needle, pos)) != std::string::npos) {
            size_t after = pos + needle.size();
            while (after < json.size() && std::isspace(static_cast<unsigned char>(json[after]))) ++after;
            if (after < json.size() && json[after] == ':') {
                ++after;
                while (after < json.size() && std::isspace(static_cast<unsigned char>(json[after]))) ++after;
                return after;
            }
            pos += needle.size();
        }
        return std::string::npos;
    }

    static std::string extract_json_string(const std::string& json, const std::string& key) {
        size_t val_pos = find_json_key(json, key);
        if (val_pos == std::string::npos || val_pos >= json.size() || json[val_pos] != '"') return {};
        std::string out;
        size_t i = val_pos + 1;
        while (i < json.size()) {
            char c = json[i++];
            if (c == '"') break;
            if (c == '\\' && i < json.size()) {
                char e = json[i++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'u':
                        if (i + 4 <= json.size()) {
                            unsigned int code = 0;
                            std::istringstream hex(json.substr(i, 4));
                            hex >> std::hex >> code;
                            if (code < 0x80) out.push_back(static_cast<char>(code));
                            i += 4;
                        }
                        break;
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    static bool extract_json_bool(const std::string& json, const std::string& key, bool& found) {
        found = false;
        size_t val_pos = find_json_key(json, key);
        if (val_pos == std::string::npos) return false;
        if (json.compare(val_pos, 4, "true") == 0) { found = true; return true; }
        if (json.compare(val_pos, 5, "false") == 0) { found = true; return false; }
        return false;
    }

    std::string dir_;
    std::vector<HoreyeusExtension> extensions_;
};

// ==================== INSTALL CHECKS IN PLAIN WORDS ====================
// The largest .pext file the install page should take: a script and a style, not a program.
constexpr size_t kMaxPextBytes = 512 * 1024;

// Why an extension cannot work, in a sentence a person understands; "" when it is fine. Only explains: what
// install_or_update accepts is unchanged.
inline std::string validate_pext(const HoreyeusExtension& ext) {
    auto blank = [](const std::string& v) { return v.find_first_not_of(" \t\r\n") == std::string::npos; };
    if (blank(ext.name)) return "The extension has no name. Add a name (a line name=My extension).";
    if (!ext.global && !ext.site_pattern.empty() && ext.site_pattern != "*") {
        std::string patterns = ext.site_pattern;
        for (char& c : patterns) {
            if (c == ';' || std::isspace(static_cast<unsigned char>(c))) c = ',';
        }
        std::istringstream in(patterns);
        std::string t;
        while (std::getline(in, t, ',')) {
            if (t.empty() || t == "*" || t == "<all_urls>") continue;
            const bool absolute = t.find("://") != std::string::npos;
            std::string host_part = t;
            if (host_part.rfind("*.", 0) == 0) host_part = host_part.substr(2);
            if (!parse_web_address(absolute ? host_part : ("https://" + host_part)).valid)
                return "The site pattern \"" + t + "\" is not valid. Use a site like example.com, *.example.com or https://example.com/page.";
        }
    }
    if (blank(ext.js_code) && blank(ext.css_code))
        return "The extension has no script and no style, so it would do nothing. Add a script after ---CODE--- or a style after ---CSS---.";
    return {};
}

// The same for a file about to be installed: `file_name` is the name it has on disk or in the file picker
// ("" when not known), `content` its text (a .pext file, or the JSON the install page sends).
inline std::string validate_pext(const std::string& file_name, const std::string& content) {
    if (!file_name.empty()) {
        const auto dot = file_name.rfind('.');
        std::string ext = dot == std::string::npos ? std::string() : file_name.substr(dot);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".pext" && ext != ".json" && ext != ".txt")
            return "This is not a .pext file. Extension files end in .pext.";
    }
    if (content.size() > kMaxPextBytes)
        return "The file is too large (" + std::to_string((content.size() + 1023) / 1024) + " KB). A .pext file can be at most " +
               std::to_string(kMaxPextBytes / 1024) + " KB.";
    const auto first = content.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "The file is empty, so there is no extension to install.";
    HoreyeusExtension ext;
    if (content[first] == '{') {
        ext = ExtensionsManager::parse_json_payload(content);
    } else {
        const bool has_marker = content.find("---CODE---") != std::string::npos;
        bool has_key = false;
        std::istringstream hs(content.substr(0, content.find("\n---CODE---\n")));
        std::string line;
        while (std::getline(hs, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq);
            if (k == "id" || k == "name" || k == "version" || k == "author" || k == "description" || k == "site_pattern" ||
                k == "global" || k == "enabled") has_key = true;
        }
        if (!has_marker && !has_key) return "This is not a .pext file: it has no name= line and no ---CODE--- section.";
        ExtensionsManager::parse_pext_text(content, ext);
    }
    if (ext.name.empty()) ext.name = ext.id;  // a file with only an id is named after it, as when it is loaded from disk
    return validate_pext(ext);
}


} // namespace horeyeus
