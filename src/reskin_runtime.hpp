#pragma once
// Prowseir — Reskin runtime helpers shared by the GTK, macOS and Windows front ends
// (by roman a. s. arco). Pure logic only: installer seed hand-off, bridge payload validation,
// the opt-in anonymous vote body, and the skin broadcast that lets extensions follow a reskin.

#include "beta_layouts.hpp"
#include "config.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace horeyeus::reskin {

// ==================== IDS AND NAMES ====================
inline constexpr size_t kMaxIds = 6;  // classic + the five reskins

// Name shown to users ("Original" for the classic layout).
inline std::string display_name(const std::string& id) {
    if (id == "classic") return "Original";
    if (const beta::Preset* p = beta::find_preset(id)) return p->name;
    return "Custom mix";
}

// True when every comma-separated entry is a known reskin id and there are at most kMaxIds of them.
inline bool parse_ids_csv(const std::string& csv, std::vector<std::string>& out) {
    out.clear();
    if (csv.size() > 128) return false;
    const std::vector<std::string> ids = beta::Layout::split_csv(csv);
    if (ids.size() > kMaxIds) return false;
    for (const auto& id : ids) {
        if (!beta::find_preset(id)) return false;
        bool dup = false;
        for (const auto& o : out) dup = dup || (o == id);
        if (!dup) out.push_back(id);
    }
    return true;
}

// ==================== INSTALLER SEED ====================
// Installer seed (<data_root>/reskins.seed)
inline std::filesystem::path seed_path(const std::string& data_root) {
    return std::filesystem::path(data_root) / "reskins.seed";
}

// Consumes the installer hand-off once: applies installed/active/vote, imports the active reskin's
// theme, then deletes the file (also when it is unreadable, so a bad seed never loops).
// Returns true when a seed file was found. The caller saves the config.
inline bool consume_seed_file(UserConfig& cfg, const std::string& data_root) {
    const std::filesystem::path p = seed_path(data_root);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p, ec)) return false;
    std::string text;
    if (std::filesystem::file_size(p, ec) <= 4096 && !ec) {
        std::ifstream in(p, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::string code = cfg.beta.consume_seed_text(text);
    if (!code.empty()) cfg.import_shared_theme(code, true);
    std::filesystem::remove(p, ec);
    return true;
}

// True when the active theme is one of the reskin themes (so switching to Original restores Obsidian).
inline bool theme_is_reskin_theme(const UserConfig& cfg) {
    if (cfg.theme != ThemeMode::CustomShared || !cfg.has_custom_theme) return false;
    for (const auto& p : beta::presets()) {
        if (*p.theme_code && cfg.custom_theme_label == p.name) return true;
    }
    for (const auto& r : beta::replaced_reskins()) if (cfg.custom_theme_label == r.old_name) return true;
    return false;
}

// ==================== ANONYMOUS VOTE ====================
// Opt-in anonymous vote
inline std::string new_vote_id() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::random_device rd;
    std::string out;
    out.reserve(32);
    for (int i = 0; i < 16; ++i) {
        const unsigned v = rd() & 0xFFu;
        out.push_back(kHex[(v >> 4) & 0xF]);
        out.push_back(kHex[v & 0xF]);
    }
    return out;
}

struct VoteRequest {
    bool ok = false;
    std::string favourite;
    std::vector<std::string> picks;
    std::string error;
    std::string voted_text() const {  // persisted as beta_voted, e.g. "lagoon|lagoon,walnut,classic"
        std::string csv;
        for (const auto& p : picks) csv += (csv.empty() ? "" : ",") + p;
        return favourite + "|" + csv;
    }
};

// Parses the payload after "reskin_vote:" -> "<favourite>:<csv>:1". The trailing "1" is the explicit
// consent click; anything else is refused. The favourite is always part of the picks.
inline VoteRequest parse_vote_payload(const std::string& payload) {
    VoteRequest r;
    if (payload.size() > 160 || payload.size() < 2 || payload.compare(payload.size() - 2, 2, ":1") != 0) {
        r.error = "consent missing";
        return r;
    }
    const std::string body = payload.substr(0, payload.size() - 2);
    const size_t colon = body.find(':');
    if (colon == std::string::npos) { r.error = "malformed vote"; return r; }
    r.favourite = body.substr(0, colon);
    if (!beta::find_preset(r.favourite)) { r.error = "unknown favourite"; return r; }
    if (!parse_ids_csv(body.substr(colon + 1), r.picks)) { r.error = "invalid picks"; return r; }
    bool has_fav = false;
    for (const auto& p : r.picks) has_fav = has_fav || (p == r.favourite);
    if (!has_fav) {
        if (r.picks.size() >= kMaxIds) { r.error = "invalid picks"; return r; }
        r.picks.insert(r.picks.begin(), r.favourite);
    }
    r.ok = true;
    return r;
}

inline std::string json_escape(const std::string& s) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() + 2);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '<': out += "\\u003c"; break;  // safe to embed inside <script> as well
            default:
                if (c < 0x20 || c == 0x7f) {
                    out += "\\u00";
                    out.push_back(kHex[(c >> 4) & 0xF]);
                    out.push_back(kHex[c & 0xF]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

// Body for POST /api/reskin-vote. Returns "" when any field is invalid (nothing is sent then).
inline std::string build_vote_json(const std::string& vote_id, const std::string& favourite,
                                   const std::vector<std::string>& picks, const std::string& version) {
    if (!beta::valid_vote_id(vote_id) || !beta::find_preset(favourite)) return {};
    if (picks.empty() || picks.size() > kMaxIds || version.empty() || version.size() > 32) return {};
    std::string arr;
    bool has_fav = false;
    for (const auto& p : picks) {
        if (!beta::find_preset(p)) return {};
        has_fav = has_fav || (p == favourite);
        arr += (arr.empty() ? "\"" : ",\"") + json_escape(p) + "\"";
    }
    if (!has_fav) return {};
    return "{\"vote_id\":\"" + vote_id + "\",\"favourite\":\"" + json_escape(favourite) + "\",\"picks\":[" + arr +
           "],\"version\":\"" + json_escape(version) + "\"}";
}

// Vote endpoint. Always https://horeyeus.com, except a developer (HOREYEUS_DEV=1) may point
// HOREYEUS_VOTE_ORIGIN at a local test server (http://127.0.0.1:<port> / http://localhost:<port>).
inline std::string vote_url() {
    std::string origin = kDefaultOrigin;
    if (beta::dev_enabled()) {
        const char* o = std::getenv("HOREYEUS_VOTE_ORIGIN");
        const std::string v = o ? o : "";
        bool clean = !v.empty() && v.size() <= 200;
        for (unsigned char c : v) clean = clean && c > 0x20 && c < 0x7f && c != '"' && c != '\'' && c != '\\';
        if (clean && (v.rfind("http://127.0.0.1:", 0) == 0 || v.rfind("http://localhost:", 0) == 0)) origin = v;
    }
    while (!origin.empty() && origin.back() == '/') origin.pop_back();
    return origin + "/api/reskin-vote";
}

// ==================== SKIN BROADCAST ====================
// Skin broadcast (extensions restyle with the reskin without a skin .pext)
struct StyleTokens { int radius; int pill_radius; const char* font; const char* variant; };

inline StyleTokens style_tokens_for_tab_style(const std::string& tab_style) {
    if (tab_style == "folder") return {10, 20, "sans", "folder"};
    if (tab_style == "underline") return {6, 6, "sans", "underline"};
    if (tab_style == "pill") return {8, 14, "sans", "pill"};
    if (tab_style == "bracket") return {4, 4, "mono", "bracket"};
    if (tab_style == "indicator") return {8, 16, "sans", "indicator"};
    return {0, 0, "mono", ""};
}

inline std::string normalize_hex_color(const std::string& v) {
    std::string h = (!v.empty() && v[0] == '#') ? v.substr(1) : v;
    if (h.size() != 6) return {};
    for (char& c : h) {
        if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return {};
    }
    return "#" + h;
}

// JSON skin object for the active reskin, or "" for the Original layout.
// style.radius / style.pill_radius are plain numbers (pixels): the shipped extensions read them
// with Number(...) exactly like the skin .pext files publish them.
inline std::string build_skin_json(const UserConfig& cfg) {
    if (!cfg.beta.active() || cfg.beta.preset == "classic") return {};
    const std::string id = cfg.beta.preset;
    StyleTokens st = style_tokens_for_tab_style(cfg.beta.get(beta::kTabStyle));
    if (const beta::Preset* p = cfg.beta.active_preset()) { st.radius = p->ctl_radius; st.pill_radius = p->card_radius; }
    const ThemePalette pal = cfg.palette();
    const std::pair<const char*, const std::string*> keys[] = {
        {"bg", &pal.bg}, {"bar", &pal.bar}, {"panel", &pal.panel}, {"card", &pal.card}, {"fg", &pal.fg},
        {"muted", &pal.muted}, {"border", &pal.border}, {"strong", &pal.strong}, {"accent", &pal.accent},
        {"accent_fg", &pal.accent_fg}, {"ok", &pal.ok}, {"info", &pal.info}, {"danger", &pal.danger}};
    std::string palette;
    for (const auto& kv : keys) {
        const std::string hex = normalize_hex_color(*kv.second);
        if (hex.empty()) continue;
        palette += std::string(palette.empty() ? "" : ",") + "\"" + kv.first + "\":\"" + hex + "\"";
    }
    return "{\"id\":\"reskin-" + json_escape(id) + "\",\"name\":\"" + json_escape(display_name(id)) +
           "\",\"source\":\"browser\",\"palette\":{" + palette + "},\"style\":{\"radius\":" + std::to_string(st.radius) +
           ",\"pill_radius\":" + std::to_string(st.pill_radius) + ",\"font\":\"" + st.font + "\",\"variant\":\"" +
           st.variant + "\"}}";
}

// Script evaluated in every tab after a theme/reskin change and at document start.
// A skin .pext (no source:'browser') always wins; switching back to Original removes only the
// browser-published skin and dispatches detail:null so extensions restore their defaults.
inline std::string build_skin_broadcast_js(const UserConfig& cfg) {
    const std::string skin = build_skin_json(cfg);
    if (skin.empty()) {
        return "(function(){try{var c=window.__HOREYEUS_SKIN__;if(c&&c.source==='browser'){delete window.__HOREYEUS_SKIN__;"
               "window.dispatchEvent(new CustomEvent('horeyeus-skin-change',{detail:null}));}}catch(_){}})();";
    }
    return "(function(){try{var s=" + skin + ";var c=window.__HOREYEUS_SKIN__;if(!c||c.source==='browser'){"
           "window.__HOREYEUS_SKIN__=s;window.dispatchEvent(new CustomEvent('horeyeus-skin-change',{detail:s}));}}catch(_){}})();";
}

}  // namespace horeyeus::reskin
