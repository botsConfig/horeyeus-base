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
    int card_radius = 0;     // corners of cards and panels in px (0 = the normal corners)
    int ctl_radius = 0;      // corners of buttons and fields in px

    std::string value(const std::string& key) const {
        for (const auto& kv : values) if (key == kv.first) return kv.second;
        return {};
    }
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
            {"desk", "Desk", "Search and sites side by side, cards below"},
            {"stage", "Stage", "One column with a contact sheet of sites"},
            {"shelf", "Shelf", "Greeting beside search, sites on a full-width shelf"},
            {"board", "Board", "Dense ruled board with a site list"},
            {"rail", "Rail", "Open page with a tool rail on the right"}}},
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
        {"atrium", "Green Atrium", "Daylight on pale paper with bottle green: underlined tabs, a centred address and a start page of neat tiles.",
         "PTHEME1:Green%20Atrium|EFF3EE|E2E9E1|FAFCF9|FFFFFF|16231C|4F6157|C3D0C5|5F7166|1D6B4F|FFFFFF|476A12|1F5F8B|B3261E|1",
         {{kTabStyle, "underline"}, {kTabPosition, "top"}, {kNewTabButton, "end"}, {kNewTabOpens, "next"},
          {kToolbar, "centered"}, {kHome, "desk"}, {kDensity, "comfortable"}}, 16, 8},
        {"darkroom", "Silver Darkroom", "Black, silver and nothing else: tabs share the address row and your top sites sit in a contact sheet.",
         "PTHEME1:Silver%20Darkroom|0C0C0C|141414|191918|232322|DAD8D4|9D9A94|353432|6F6C67|FFFFFF|0C0C0C|8FCB9B|9DB8D9|FF8A80|0",
         {{kTabStyle, "indicator"}, {kTabPosition, "inline"}, {kNewTabButton, "toolbar"}, {kNewTabOpens, "end"},
          {kToolbar, "minimal"}, {kHome, "stage"}, {kDensity, "compact"}}, 4, 4},
        {"walnut", "Walnut and Moss", "Warm wood and moss: folder tabs along the bottom and your sites lined up on a shelf.",
         "PTHEME1:Walnut%20and%20Moss|1D1613|261D19|2A211C|342922|F3E9DF|BCA896|4A3B31|8F7A69|B7CC73|1D1613|7FD08F|8FC1D6|FF8F7D|0",
         {{kTabStyle, "folder"}, {kTabPosition, "bottom"}, {kNewTabButton, "end"}, {kNewTabOpens, "next"},
          {kToolbar, "split"}, {kHome, "shelf"}, {kDensity, "comfortable"}}, 20, 16},
        {"switchyard", "Switchyard", "Steel and signal orange: compact bracket tabs, status controls first and a dense start page board.",
         "PTHEME1:Switchyard|171C1F|1F2629|232B2F|2C363B|EAF0F2|A3B1B7|3C494F|7C8C93|FF8F3A|171C1F|62D39B|74BFF2|FF7F8C|0",
         {{kTabStyle, "bracket"}, {kTabPosition, "top"}, {kNewTabButton, "start"}, {kNewTabOpens, "end"},
          {kToolbar, "cockpit"}, {kHome, "board"}, {kDensity, "compact"}}, 2, 2},
        {"lagoon", "Sandbar Lagoon", "Deep petrol and pale sand: pill tabs down the left, an open start page and a tool rail on the right.",
         "PTHEME1:Sandbar%20Lagoon|0B2226|0F2C31|12343A|194149|E8F6F5|9CC0C2|2A5860|6FA0A5|F2D6A0|0B2226|6FE0A8|7CCBFF|FF8D85|0",
         {{kTabStyle, "pill"}, {kTabPosition, "left"}, {kNewTabButton, "start"}, {kNewTabOpens, "next"},
          {kToolbar, "classic"}, {kHome, "rail"}, {kDensity, "regular"}}, 12, 12},
    };
    return list;
}

// ==================== REPLACED RESKINS ====================
// The five reskins of 2.2.5 and older. People who used one get its replacement (same tab placement).
struct Replaced { const char* old_id; const char* old_name; const char* id; const char* old_home; };
inline const std::vector<Replaced>& replaced_reskins() {
    static const std::vector<Replaced> list = {
        {"terracotta", "Terracotta Architect", "atrium", "dock"},
        {"ultraviolet", "Velvet Ultraviolet", "darkroom", "centered"},
        {"sage", "Sage and Brass", "walnut", "cards"},
        {"avionics", "Orbital Avionics", "switchyard", "hud"},
        {"abyss", "Bioluminescent Abyss", "lagoon", "panels"},
    };
    return list;
}
inline const Replaced* find_replaced(const std::string& old_id) {
    for (const auto& r : replaced_reskins()) if (old_id == r.old_id) return &r;
    return nullptr;
}
// Today's id for a saved or installer-given id (unknown ids come back unchanged).
inline std::string current_id(const std::string& id) {
    const Replaced* r = find_replaced(id);
    return r ? r->id : id;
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

// "['classic','atrium',...]" for the scripts of the built-in pages.
inline std::string preset_ids_js() {
    std::string out = "[";
    for (const auto& p : presets()) out += std::string(out.size() > 1 ? "," : "") + "'" + p.id + "'";
    return out + "]";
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
    std::string preset = "classic";  // preset id, or "custom" after hand-mixing (Settings -> Layout)
    std::vector<std::pair<std::string, std::string>> values;  // stored choices (validated)
    std::vector<std::string> installed = {"classic"};  // reskins the user chose to install
    bool prompted = false;           // first-run / post-update chooser already shown
    bool vote_consent = false;       // user opted in to an anonymous vote
    std::string vote_id;             // random 32-hex id so a re-vote replaces the old one
    std::string voted;               // last vote sent ("" = never), e.g. "lagoon|lagoon,walnut,classic"
    std::string replaced_theme;      // name of the old reskin's colours when this load moved to a new reskin
    bool skip_stored_options = false;  // the options in this file belong to a replaced reskin

    bool is_installed(const std::string& id) const {
        if (id == "classic") return true;
        for (const auto& i : installed) if (i == id) return true;
        return false;
    }
    // Replaces the installed set (unknown ids dropped, classic always kept). Falls back to
    // classic when the active reskin is no longer installed.
    void set_installed(const std::vector<std::string>& ids) {
        installed = {"classic"};
        for (const auto& saved : ids) {
            const std::string id = current_id(saved);
            if (id != "classic" && find_preset(id) && !is_installed(id)) installed.push_back(id);
        }
        if (preset != "custom" && !is_installed(preset)) apply_preset("classic");
    }
    static std::vector<std::string> split_csv(const std::string& csv) {
        std::vector<std::string> out; std::string cur;
        for (char c : csv + ",") { if (c == ',') { if (!cur.empty()) out.push_back(cur); cur.clear(); } else if (c != ' ') cur.push_back(c); }
        return out;
    }
    // The active reskin's data, or nullptr for Original and hand-mixed layouts.
    const Preset* active_preset() const {
        return (active() && preset != "classic") ? find_preset(preset) : nullptr;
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
    // Effective value: the user's own mix (Settings -> Layout), or the active installed reskin's values.
    // Developer mode shows any stored values, also of reskins that are not installed.
    std::string get(const std::string& key) const {
        if (dev_enabled() || preset == "custom") return stored(key);
        if (is_installed(preset)) return stored(key);
        return default_value(key);
    }
    bool active() const {
        if (dev_enabled() || preset == "custom") return preset != "classic";
        return preset != "classic" && is_installed(preset);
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
    // Call before reading a config text: forgets what an earlier text said about replaced reskins.
    void begin_import() { replaced_theme.clear(); skip_stored_options = false; }
    // config.ini round-trip: beta_preset=<id>, beta_<key>=<value>
    bool import_kv(const std::string& k, const std::string& v) {
        if (k == "beta_reskins_installed") { set_installed(split_csv(v)); return true; }
        if (k == "beta_reskins_prompted") { prompted = (v == "1"); return true; }
        if (k == "beta_vote_consent") { vote_consent = (v == "1"); return true; }
        if (k == "beta_vote_id") { if (valid_vote_id(v)) vote_id = v; return true; }
        if (k == "beta_voted") {
            // A vote for a reskin that no longer exists does not count for its replacement: let people vote again.
            voted = v.substr(0, 200);
            std::string ids = voted;
            for (char& c : ids) if (c == '|') c = ',';
            for (const auto& id : split_csv(ids)) if (find_replaced(id)) voted.clear();
            return true;
        }
        if (k == "beta_preset") {
            skip_stored_options = false;
            if (const Replaced* r = find_replaced(v)) {
                // The options stored next to an old id describe the old reskin: use the new one's own.
                values.clear();
                for (const auto& kv : find_preset(r->id)->values) values.emplace_back(kv.first, kv.second);
                preset = r->id;
                replaced_theme = r->old_name;
                skip_stored_options = true;
            } else if (v == "custom" || find_preset(v)) {
                preset = v;
            }
            return true;
        }
        if (k.rfind("beta_", 0) != 0) return false;
        const std::string key = k.substr(5);
        std::string value = v;
        if (key == kHome) for (const auto& r : replaced_reskins()) if (value == r.old_home) value = find_preset(r.id)->value(kHome);
        if (skip_stored_options || !valid_value(key, value)) return true;
        for (auto& kv : values) if (kv.first == key) { kv.second = value; return true; }
        values.emplace_back(key, value);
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
    //   installed=classic,atrium,lagoon   active=lagoon   vote=0|1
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
            else if (k == "active") active_id = current_id(v);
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
