#pragma once
// Prowseir — Developer Beta Layouts (by roman a. s. arco)
//
// Reskins: each preset is one complete direction (palette + tab look + tab placement + new-tab
// behaviour + toolbar arrangement + start page layout + density), "classic" being the original.
//
// User-facing: people pick which reskins to install (installer or first-run chooser, several
// allowed), switch between installed ones in Settings, and may cast an opt-in anonymous vote.
// Developer mode (HOREYEUS_DEV=1): additionally every single option can be mixed by hand.

#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::beta {

// ==================== OPTION AND PRESET DATA ====================
struct Choice { const char* value; const char* label; const char* hint; };
struct Option { const char* key; const char* label; std::vector<Choice> choices; };
struct Preset {
    const char* id;
    const char* name;
    const char* blurb;
    const char* theme_code;  // PTHEME1 share code applied with the preset ("" = keep current theme)
    std::vector<std::pair<const char*, const char*>> values;  // option key -> value
};

// Option keys (stable: persisted in config.ini as beta_<key>=<value>).
inline constexpr const char* kTabStyle = "tab_style";
inline constexpr const char* kTabPosition = "tab_position";
inline constexpr const char* kNewTabButton = "newtab_button";
inline constexpr const char* kNewTabOpens = "newtab_opens";
inline constexpr const char* kToolbar = "toolbar";
inline constexpr const char* kHome = "home";
inline constexpr const char* kDensity = "density";

inline const std::vector<Option>& options() {
    static const std::vector<Option> opts = {
        {kTabStyle, "Tab look", {
            {"classic", "Classic", "Current flat tabs"},
            {"folder", "Folder", "Rounded top corners, active tab merges into the toolbar"},
            {"underline", "Underline", "Text-only tabs, 2px accent underline on the active one"},
            {"pill", "Pill", "Fully rounded pills, active pill filled with the accent"},
            {"bracket", "Bracket", "Square HUD tabs, monospace caps, corner-bracket active mark"},
            {"indicator", "Indicator bar", "Flat rows with a 3px accent bar on the active tab"}}},
        {kTabPosition, "Tab placement", {
            {"top", "Top", "Tab strip above the toolbar"},
            {"bottom", "Bottom", "Tab strip along the bottom edge"},
            {"left", "Left sidebar", "Vertical tab list beside the page"},
            {"inline", "In toolbar", "Tabs share one row with the address bar"}}},
        {kNewTabButton, "New-tab button", {
            {"end", "After tabs", "+ follows the last tab"},
            {"start", "Before tabs", "+ leads the tab strip"},
            {"toolbar", "In toolbar", "+ lives next to the address bar"}}},
        {kNewTabOpens, "New tabs open", {
            {"end", "At the end", "New tabs append to the end of the strip"},
            {"next", "Next to current", "New tabs open right after the active tab"}}},
        {kToolbar, "Toolbar arrangement", {
            {"classic", "Classic", "Nav left, address, all actions right"},
            {"centered", "Centered address", "Nav left, address centred, actions right"},
            {"split", "Split", "Actions left, address, nav right"},
            {"minimal", "Minimal", "Back, reload, address; secondary actions grouped behind the menu"},
            {"cockpit", "Cockpit", "Status cluster (privacy, downloads) left, address, nav and menu right"}}},
        {kHome, "Start page layout", {
            {"classic", "Classic", "Current start page"},
            {"dock", "Docked cards", "Left menu, left-aligned hero, docked extension cards on the right"},
            {"centered", "Centered", "Centered hero and search, slim extension column"},
            {"cards", "Action cards", "Search inside a raised panel, extension cards with action pills"},
            {"hud", "HUD", "Corner registration ticks, monospace labels, instrument-style cards"},
            {"panels", "Three panels", "Menu panel, centre panel, extension panel with left indicator bars"}}},
        {kDensity, "Density", {
            {"regular", "Regular", "Default spacing"},
            {"compact", "Compact", "Tighter tabs and toolbar"},
            {"comfortable", "Comfortable", "Larger targets and more air"}}},
    };
    return opts;
}

inline const std::vector<Preset>& presets() {
    static const std::vector<Preset> list = {
        {"classic", "Classic (no beta)", "The current shipping layout.", "",
         {{kTabStyle, "classic"}, {kTabPosition, "top"}, {kNewTabButton, "end"}, {kNewTabOpens, "end"},
          {kToolbar, "classic"}, {kHome, "classic"}, {kDensity, "regular"}}},
        {"terracotta", "Terracotta Architect", "Sunlit clay daylight: folder tabs, roomy classic toolbar, docked start-page cards.",
         "PTHEME1:Terracotta%20Architect|F5ECE2|EDE2D4|FAF4EC|FFFFFF|231A15|6E5D52|DFCBB8|231A15|C65D3B|FFFFFF|6B7A4B|8C6239|B83B28|1",
         {{kTabStyle, "folder"}, {kTabPosition, "top"}, {kNewTabButton, "end"}, {kNewTabOpens, "next"},
          {kToolbar, "classic"}, {kHome, "dock"}, {kDensity, "comfortable"}}},
        {"ultraviolet", "Velvet Ultraviolet", "Matte plum: tabs live inside the toolbar row, underline tabs, minimal toolbar, centred start page.",
         "PTHEME1:Velvet%20Ultraviolet|161020|110C1A|1B1428|211932|F1ECF8|A89BBF|3A2D54|E2E8F0|9D5CF6|FFFFFF|4ADE80|C4B5FD|F43F5E|0",
         {{kTabStyle, "underline"}, {kTabPosition, "inline"}, {kNewTabButton, "start"}, {kNewTabOpens, "end"},
          {kToolbar, "minimal"}, {kHome, "centered"}, {kDensity, "compact"}}},
        {"sage", "Sage and Brass", "Pine slate with brass: pill tabs along the bottom, centred address, action-card start page.",
         "PTHEME1:Sage%20and%20Brass|0E1613|131D19|15211C|1A2822|E4EFE9|95AEA2|2D4238|D4A857|C99B49|0E1613|34D399|7BB89E|E05A5A|0",
         {{kTabStyle, "pill"}, {kTabPosition, "bottom"}, {kNewTabButton, "end"}, {kNewTabOpens, "next"},
          {kToolbar, "centered"}, {kHome, "cards"}, {kDensity, "comfortable"}}},
        {"avionics", "Orbital Avionics", "Cockpit slate and amber: bracket HUD tabs, cockpit toolbar, + in the toolbar, HUD start page.",
         "PTHEME1:Orbital%20Avionics|07090C|0E1116|11151B|151A22|E8EEF5|8D99A8|28313E|E8EEF5|E8A42A|07090C|38D39F|60A5FA|EF4444|0",
         {{kTabStyle, "bracket"}, {kTabPosition, "top"}, {kNewTabButton, "toolbar"}, {kNewTabOpens, "end"},
          {kToolbar, "cockpit"}, {kHome, "hud"}, {kDensity, "compact"}}},
        {"abyss", "Bioluminescent Abyss", "Midnight navy: vertical tab sidebar with indicator bars, split toolbar, three-panel start page.",
         "PTHEME1:Bioluminescent%20Abyss|040A12|07101C|081322|0C1B2E|E6F6FF|7FA6C2|18445E|38F2FF|22D3EE|040A12|14E3A8|38F2FF|F87171|0",
         {{kTabStyle, "indicator"}, {kTabPosition, "left"}, {kNewTabButton, "start"}, {kNewTabOpens, "next"},
          {kToolbar, "split"}, {kHome, "panels"}, {kDensity, "regular"}}},
    };
    return list;
}

// ==================== LOOKUPS AND VALIDATION ====================
inline bool dev_enabled() {
    const char* v = std::getenv("HOREYEUS_DEV");
    return v && std::string(v) == "1";
}

inline const Option* find_option(const std::string& key) {
    for (const auto& o : options()) if (key == o.key) return &o;
    return nullptr;
}

inline const Preset* find_preset(const std::string& id) {
    for (const auto& p : presets()) if (id == p.id) return &p;
    return nullptr;
}

// PTHEME1 colours a reskin ships with ("" for Original / unknown ids).
inline std::string preset_theme_code(const std::string& id) {
    const Preset* p = find_preset(id);
    return (p && p->theme_code) ? std::string(p->theme_code) : std::string();
}

inline bool valid_value(const std::string& key, const std::string& value) {
    const Option* o = find_option(key);
    if (!o) return false;
    for (const auto& c : o->choices) if (value == c.value) return true;
    return false;
}

inline std::string default_value(const std::string& key) {
    const Option* o = find_option(key);
    return (o && !o->choices.empty()) ? o->choices.front().value : std::string();
}

inline bool valid_vote_id(const std::string& v) {
    if (v.size() != 32) return false;
    for (char c : v) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// ==================== PERSISTED LAYOUT STATE ====================
// Persisted state. Lives inside UserConfig as `beta`.
struct Layout {
    std::string preset = "classic";  // preset id, or "custom" after hand-mixing (dev only)
    std::vector<std::pair<std::string, std::string>> values;  // stored choices (validated)
    std::vector<std::string> installed = {"classic"};  // reskins the user chose to install
    bool prompted = false;           // first-run / post-update chooser already shown
    bool vote_consent = false;       // user opted in to an anonymous vote
    std::string vote_id;             // random 32-hex id so a re-vote replaces the old one
    std::string voted;               // last vote sent ("" = never), e.g. "abyss|abyss,sage,classic"

    bool is_installed(const std::string& id) const {
        if (id == "classic") return true;
        for (const auto& i : installed) if (i == id) return true;
        return false;
    }
    // Replaces the installed set (unknown ids dropped, classic always kept). Falls back to
    // classic when the active reskin is no longer installed.
    void set_installed(const std::vector<std::string>& ids) {
        installed = {"classic"};
        for (const auto& id : ids) if (id != "classic" && find_preset(id) && !is_installed(id)) installed.push_back(id);
        if (preset != "custom" && !is_installed(preset)) apply_preset("classic");
    }
    static std::vector<std::string> split_csv(const std::string& csv) {
        std::vector<std::string> out; std::string cur;
        for (char c : csv + ",") { if (c == ',') { if (!cur.empty()) out.push_back(cur); cur.clear(); } else if (c != ' ') cur.push_back(c); }
        return out;
    }
    std::string installed_csv() const {
        std::string out;
        for (const auto& i : installed) out += (out.empty() ? "" : ",") + i;
        return out;
    }

    std::string stored(const std::string& key) const {
        for (const auto& kv : values) if (kv.first == key) return kv.second;
        return default_value(key);
    }
    // Effective value: dev mode -> any stored mix; users -> the active installed reskin's values.
    std::string get(const std::string& key) const {
        if (dev_enabled()) return stored(key);
        if (preset != "custom" && is_installed(preset)) return stored(key);
        return default_value(key);
    }
    bool active() const {
        if (dev_enabled()) return preset != "classic";
        return preset != "classic" && preset != "custom" && is_installed(preset);
    }

    bool set(const std::string& key, const std::string& value) {
        if (!valid_value(key, value)) return false;
        for (auto& kv : values) if (kv.first == key) { kv.second = value; preset = "custom"; return true; }
        values.emplace_back(key, value);
        preset = "custom";
        return true;
    }
    // Applies all option values of a preset. Returns the preset's theme code ("" if none / unknown).
    // Users may only activate installed reskins (dev mode: any preset).
    std::string apply_preset(const std::string& id) {
        const Preset* p = find_preset(id);
        if (!p) return {};
        if (!dev_enabled() && !is_installed(id)) return {};
        values.clear();
        for (const auto& kv : p->values) values.emplace_back(kv.first, kv.second);
        preset = p->id;
        return p->theme_code;
    }
    // config.ini round-trip: beta_preset=<id>, beta_<key>=<value>
    bool import_kv(const std::string& k, const std::string& v) {
        if (k == "beta_reskins_installed") { set_installed(split_csv(v)); return true; }
        if (k == "beta_reskins_prompted") { prompted = (v == "1"); return true; }
        if (k == "beta_vote_consent") { vote_consent = (v == "1"); return true; }
        if (k == "beta_vote_id") { if (valid_vote_id(v)) vote_id = v; return true; }
        if (k == "beta_voted") { voted = v.substr(0, 200); return true; }
        if (k == "beta_preset") {
            if (v == "custom" || find_preset(v)) preset = v;
            return true;
        }
        if (k.rfind("beta_", 0) != 0) return false;
        const std::string key = k.substr(5);
        if (!valid_value(key, v)) return true;
        for (auto& kv : values) if (kv.first == key) { kv.second = v; return true; }
        values.emplace_back(key, v);
        return true;
    }
    std::string export_text() const {
        std::string out = "beta_preset=" + preset + "\n"
            + "beta_reskins_installed=" + installed_csv() + "\n"
            + "beta_reskins_prompted=" + (prompted ? "1" : "0") + "\n"
            + "beta_vote_consent=" + (vote_consent ? "1" : "0") + "\n"
            + (vote_id.empty() ? std::string() : "beta_vote_id=" + vote_id + "\n")
            + (voted.empty() ? std::string() : "beta_voted=" + voted + "\n");
        for (const auto& o : options()) out += std::string("beta_") + o.key + "=" + stored(o.key) + "\n";
        return out;
    }
    // Installer hand-off. The installers write <data_dir>/reskins.seed:
    //   installed=classic,terracotta,abyss   active=abyss   vote=0|1
    // The browser consumes it once at startup (then deletes it) and skips the first-run chooser.
    // Returns the theme code of the activated reskin ("" if none) so the caller can import it.
    std::string consume_seed_text(const std::string& text) {
        std::vector<std::string> ids; std::string active_id; bool vote = false;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t nl = text.find('\n', pos);
            std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            pos = (nl == std::string::npos) ? text.size() : nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "installed") ids = split_csv(v);
            else if (k == "active") active_id = v;
            else if (k == "vote") vote = (v == "1");
        }
        set_installed(ids);
        prompted = true;
        vote_consent = vote;
        if (!active_id.empty() && is_installed(active_id)) return apply_preset(active_id);
        return {};
    }
};

}  // namespace horeyeus::beta
