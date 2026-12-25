#pragma once
// Prowseir rebindable keyboard shortcuts (by roman a. s. arco).
// Every browser action has default shortcuts; the user can add more (several per action) or remove
// them in Settings -> Shortcuts. Overrides live in <data_root>/keybinds.ini as "action=combo|combo".
// A combo is canonical "ctrl+alt+shift+super+<key>" with GDK key names in lower case ("ctrl+t",
// "ctrl+shift+tab", "f5", "alt+left"). A lone modifier key ("shift_r") is a tap: it fires when the key
// is released without any other key pressed in between.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::keybinds {

// ==================== ACTION TABLE ====================
struct Action {
    const char* id;
    const char* label;
    std::vector<std::string> defaults;
};

inline const std::vector<Action>& actions() {
    static const std::vector<Action> k = {
        {"tab_switcher", "Tab switcher with previews", {"shift_r"}},
        {"tab_search", "Search open tabs", {"ctrl+shift+e"}},  // [tabs] A54
        {"new_tab", "New tab", {"ctrl+t"}},
        {"new_window", "New window", {"ctrl+n"}},
        {"new_iso_tab", "New isolated tab", {"ctrl+alt+i"}},
        {"new_tor_tab", "New Tor tab", {"ctrl+alt+o"}},
        {"reopen_tab", "Reopen closed tab", {"ctrl+shift+t"}},
        {"reopen_window", "Reopen closed window", {"ctrl+shift+n"}},
        {"close_tab", "Close tab", {"ctrl+w"}},
        // [keys] B42: closes the window through the same confirmation as the window close button
        {"close_window", "Close window", {"ctrl+shift+w"}},
        // [fix5] 3: quit through the window close button path (the "Close N tabs?" question and the exit clean-up)
        {"quit_app", "Quit Prowseir", {"ctrl+q"}},
        {"next_tab", "Next tab", {"ctrl+tab", "ctrl+page_down"}},
        {"prev_tab", "Previous tab", {"ctrl+shift+tab", "ctrl+page_up"}},
        {"move_tab_right", "Move tab right", {"ctrl+shift+page_down"}},
        {"move_tab_left", "Move tab left", {"ctrl+shift+page_up"}},
        {"focus_url", "Focus address bar", {"ctrl+l", "alt+d", "f6", "ctrl+e"}},
        {"reload", "Reload", {"ctrl+r", "f5"}},
        // [keys] B82: reload without the cache
        {"hard_reload", "Reload without cache", {"ctrl+shift+r", "shift+f5"}},
        {"back", "Back", {"alt+left"}},
        {"forward", "Forward", {"alt+right"}},
        {"find", "Find in page", {"ctrl+f"}},
        {"palette", "Quick find (tabs, actions, bookmarks, history)", {"ctrl+k", "ctrl+shift+a"}},
        {"bookmark", "Bookmark page", {"ctrl+d"}},
        {"read_later", "Save page to reading list", {"ctrl+shift+d"}},
        {"downloads", "Downloads", {"ctrl+j"}},
        {"clear_data", "Delete browsing data", {"ctrl+shift+delete"}},
        {"view_source", "View page source", {"ctrl+u"}},
        {"history", "History", {"ctrl+h"}},
        {"bookmarks_bar", "Show or hide the bookmarks bar", {"ctrl+shift+b"}},
        {"mute", "Mute tab", {"ctrl+m"}},
        {"pin_tab", "Pin or unpin tab", {"ctrl+shift+p"}},
        {"print", "Print / save PDF", {"ctrl+p"}},
        {"save_page", "Save page as", {"ctrl+s"}},
        {"save_pdf", "Save page as PDF", {}},
        {"screenshot", "Screenshot of the visible page", {"ctrl+shift+s"}},
        {"screenshot_full", "Screenshot of the whole page", {"ctrl+alt+s"}},
        {"settings", "Settings", {"ctrl+comma"}},
        {"menu", "Open menu", {"alt+m"}},
        {"split", "Split screen", {"ctrl+backslash"}},
        {"ai_panel", "Open Prowseir AI", {"ctrl+shift+space"}},
        {"zoom_in", "Zoom in", {"ctrl+plus", "ctrl+equal"}},
        {"zoom_out", "Zoom out", {"ctrl+minus"}},
        {"zoom_reset", "Reset zoom", {"ctrl+0"}},
        // [keys] A85: caret browsing (session only)
        {"caret_browsing", "Caret browsing on/off", {"f7"}},
        {"fullscreen", "Full screen", {"f11"}},
        {"devtools", "Developer tools", {"f12", "ctrl+shift+i"}},
        {"copy_text_link", "Copy link to selected text", {"ctrl+alt+c"}},
        {"print_selection", "Print selection", {"ctrl+alt+p"}},
        {"copy_markdown", "Copy page as Markdown", {"ctrl+alt+m"}},
        {"hide_element", "Hide an element on this page", {"ctrl+alt+h"}},
        {"add_search_keyword", "Add search keyword from the focused search box", {}},
    };
    return k;
}

inline const Action* find_action(const std::string& id) {
    for (const auto& a : actions()) if (id == a.id) return &a;
    return nullptr;
}

// ==================== KEY NAME HELPERS ====================
inline std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool is_modifier_key(const std::string& key) {
    static const char* k[] = {"shift_l", "shift_r", "control_l", "control_r", "alt_l", "alt_r",
                              "super_l", "super_r", "meta_l", "meta_r", "iso_level3_shift"};
    for (const char* m : k) if (key == m) return true;
    return false;
}

// Readable key name -> GDK key name ("," -> "comma", "Right Shift" -> "shift_r").
inline std::string key_from_display(std::string k) {
    static const std::map<std::string, std::string> sym = {
        {",", "comma"}, {".", "period"}, {"/", "slash"}, {"\\", "backslash"}, {"+", "plus"}, {"=", "equal"},
        {"-", "minus"}, {";", "semicolon"}, {"'", "apostrophe"}, {"[", "bracketleft"}, {"]", "bracketright"},
        {"`", "grave"}, {"right shift", "shift_r"}, {"left shift", "shift_l"}, {"right ctrl", "control_r"},
        {"left ctrl", "control_l"}, {"right alt", "alt_r"}, {"left alt", "alt_l"}, {"esc", "escape"},
        {"enter", "return"}, {"del", "delete"}, {"pgup", "page_up"}, {"pgdn", "page_down"}};
    const std::string l = lower(k);
    auto it = sym.find(l);
    if (it != sym.end()) return it->second;
    if (l == "iso_left_tab") return "tab";
    return l;
}

// ==================== COMBO CANONICAL FORM ====================
// Canonical form of any combo text ("Ctrl+Shift+T", "ctrl+,", "SHIFT+ctrl+t") or "" when invalid.
inline std::string canonical(const std::string& text) {
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        // A '+' is a separator unless it is the key itself ("Ctrl++" or a lone "+").
        if (c == '+' && !cur.empty()) { parts.push_back(cur); cur.clear(); continue; }
        if (c == '+' && cur.empty() && i + 1 < text.size() && text[i + 1] != '+') continue;
        if (c == ' ' && cur.empty()) continue;
        cur.push_back(c);
    }
    if (!cur.empty()) parts.push_back(cur);
    if (parts.empty()) return "";
    bool ctrl = false, alt = false, shift = false, super = false;
    std::string key;
    for (size_t i = 0; i < parts.size(); ++i) {
        std::string p = parts[i];
        while (!p.empty() && p.back() == ' ') p.pop_back();
        const std::string l = lower(p);
        const bool last = (i + 1 == parts.size());
        if (!last && (l == "ctrl" || l == "control" || l == "primary")) ctrl = true;
        else if (!last && (l == "alt" || l == "option")) alt = true;
        else if (!last && l == "shift") shift = true;
        else if (!last && (l == "super" || l == "win" || l == "meta" || l == "cmd")) super = true;
        else if (last) key = key_from_display(p);
        else return "";
    }
    if (key.empty() || key.size() > 24) return "";
    static const char* kModWords[] = {"ctrl", "control", "primary", "alt", "option", "shift", "super", "win", "meta", "cmd"};
    for (const char* m : kModWords) if (key == m) return "";  // "Ctrl+" has no key
    for (char c : key) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return "";
    if (is_modifier_key(key)) return (ctrl || alt || shift || super) ? "" : key;  // taps stand alone
    std::string out;
    if (ctrl) out += "ctrl+";
    if (alt) out += "alt+";
    if (shift) out += "shift+";
    if (super) out += "super+";
    return out + key;
}

// False for combos that would break normal typing: a printable key (letter, digit, punctuation,
// space, Enter, Backspace, Tab...) with no Ctrl/Alt/Super. F-keys, navigation keys and taps are fine.
inline bool is_safe(const std::string& combo) {
    const std::string c = canonical(combo);
    if (c.empty()) return false;
    if (is_modifier_key(c)) return true;
    if (c.find("ctrl+") != std::string::npos || c.find("alt+") != std::string::npos || c.find("super+") != std::string::npos)
        return true;
    const std::string key = c.substr(c.rfind('+') == std::string::npos ? 0 : c.rfind('+') + 1);
    if (key.size() >= 2 && key[0] == 'f' && std::isdigit(static_cast<unsigned char>(key[1]))) return true;
    static const char* kNav[] = {"escape", "insert", "home", "end", "page_up", "page_down", "pause", "print", "menu"};
    for (const char* k : kNav) if (key == k) return true;
    return false;
}

// "ctrl+shift+t" -> "Ctrl+Shift+T", "shift_r" -> "Right Shift".
inline std::string display(const std::string& combo) {
    static const std::map<std::string, std::string> names = {
        {"comma", ","}, {"period", "."}, {"slash", "/"}, {"backslash", "\\"}, {"plus", "+"}, {"equal", "="},
        {"minus", "-"}, {"semicolon", ";"}, {"apostrophe", "'"}, {"bracketleft", "["}, {"bracketright", "]"},
        {"grave", "`"}, {"shift_r", "Right Shift"}, {"shift_l", "Left Shift"}, {"control_r", "Right Ctrl"},
        {"control_l", "Left Ctrl"}, {"alt_r", "Right Alt"}, {"alt_l", "Left Alt"}, {"super_l", "Super"},
        {"super_r", "Right Super"}, {"escape", "Esc"}, {"return", "Enter"}, {"page_up", "PgUp"},
        {"page_down", "PgDn"}};
    std::string out, part;
    auto emit = [&](const std::string& p, bool is_key) {
        if (!out.empty()) out += "+";
        auto it = names.find(p);
        if (is_key && it != names.end()) { out += it->second; return; }
        std::string q = p;
        if (!q.empty()) q[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(q[0])));
        out += q;
    };
    std::vector<std::string> parts;
    for (char c : combo) { if (c == '+') { parts.push_back(part); part.clear(); } else part.push_back(c); }
    parts.push_back(part);
    for (size_t i = 0; i < parts.size(); ++i) emit(parts[i], i + 1 == parts.size());
    return out;
}

// ==================== KEYMAP ====================
class Keymap {
public:
    // Only actions the user changed are stored; others use their defaults.
    std::map<std::string, std::vector<std::string>> overrides;

    std::vector<std::string> combos(const std::string& action) const {
        auto it = overrides.find(action);
        if (it != overrides.end()) return it->second;
        const Action* a = find_action(action);
        return a ? a->defaults : std::vector<std::string>{};
    }

    // Adds a shortcut to an action; the combo is taken away from any other action first.
    bool add(const std::string& action, const std::string& combo_text) {
        const std::string c = canonical(combo_text);
        if (c.empty() || !find_action(action) || !is_safe(c)) return false;
        for (const auto& a : actions()) {
            if (a.id == action) continue;
            auto list = combos(a.id);
            auto pos = std::find(list.begin(), list.end(), c);
            if (pos != list.end()) { list.erase(pos); overrides[a.id] = list; }
        }
        auto list = combos(action);
        if (std::find(list.begin(), list.end(), c) == list.end()) list.push_back(c);
        overrides[action] = list;
        return true;
    }

    bool remove(const std::string& action, const std::string& combo_text) {
        const std::string c = canonical(combo_text);
        auto list = combos(action);
        auto pos = std::find(list.begin(), list.end(), c);
        if (pos == list.end()) return false;
        list.erase(pos);
        overrides[action] = list;
        return true;
    }

    void reset(const std::string& action) { overrides.erase(action); }
    void reset_all() { overrides.clear(); }

    // ==================== ACTION MATCHING ====================
    // Action bound to a canonical combo, or "".
    std::string action_for(const std::string& combo) const {
        if (combo.empty()) return "";
        for (const auto& a : actions()) {
            for (const auto& c : combos(a.id)) if (c == combo) return a.id;
        }
        return "";
    }

    // Resolves a key press: exact match first, then without Shift (so "Ctrl++" typed as Ctrl+Shift+= works).
    std::string match(bool ctrl, bool alt, bool shift, bool super, const std::string& gdk_key_name) const {
        std::string key = key_from_display(gdk_key_name);
        if (is_modifier_key(key)) return "";
        auto build = [&](bool sh) {
            std::string out;
            if (ctrl) out += "ctrl+";
            if (alt) out += "alt+";
            if (sh) out += "shift+";
            if (super) out += "super+";
            return out + key;
        };
        std::string a = action_for(build(shift));
        if (a.empty() && shift) a = action_for(build(false));
        return a;
    }

    // ==================== PERSISTENCE ====================
    std::string serialize() const {
        std::string out = "# HorEYEuS keyboard shortcuts (by roman a. s. arco). action=combo|combo\n";
        for (const auto& [id, list] : overrides) {
            out += id + "=";
            for (size_t i = 0; i < list.size(); ++i) out += (i ? "|" : "") + list[i];
            out += "\n";
        }
        return out;
    }

    void parse(const std::string& text) {
        overrides.clear();
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            start = (end == std::string::npos) ? text.size() + 1 : end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string id = line.substr(0, eq);
            if (!find_action(id)) continue;
            std::vector<std::string> list;
            std::string rest = line.substr(eq + 1), cur;
            for (size_t i = 0; i <= rest.size(); ++i) {
                if (i == rest.size() || rest[i] == '|') {
                    const std::string c = canonical(cur);
                    if (!c.empty() && std::find(list.begin(), list.end(), c) == list.end()) list.push_back(c);
                    cur.clear();
                } else cur.push_back(rest[i]);
            }
            overrides[id] = list;
        }
    }

    static std::filesystem::path path(const std::string& data_root) {
        return std::filesystem::path(data_root) / "keybinds.ini";
    }
    void load(const std::string& data_root) {
        std::ifstream in(path(data_root), std::ios::binary);
        if (!in) return;
        parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    }
    void save(const std::string& data_root) const {
        std::error_code ec;
        std::filesystem::create_directories(data_root, ec);
        std::ofstream(path(data_root), std::ios::binary | std::ios::trunc) << serialize();
    }
};

} // namespace horeyeus::keybinds
