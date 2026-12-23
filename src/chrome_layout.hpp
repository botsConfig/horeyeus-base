#pragma once
// Prowseir window layout rules shared by all three ports (by roman a. s. arco): toolbar order, tab placement,
// tab look, sizes per density, and where every tab and the new-tab button sit in the tab strip.
// No GUI types: each port maps the items to its own widgets, so the rules are unit-tested without a display.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::chrome {

// ==================== TOOLBAR ORDER ====================
// Every control a toolbar can hold. A port skips the ones it does not have (for example Passwords).
enum class Item {
    Back, Forward, Reload, Home, Security, Address, Bookmark, Downloads, Share, Passwords, Ai, Privacy, Command,
    Settings, Extensions, Menu, InlineTabs, NewTab, SpacerLeft, SpacerRight
};

struct Slot { Item item; bool expand; };

struct ToolbarPlan {
    std::vector<Slot> order;    // left to right
    std::vector<Item> hidden;   // kept out of the toolbar (still reachable from the menu)
    bool centered = false;      // address in the middle between two spacers
    bool inline_tabs = false;   // the tab strip sits in the toolbar row

    bool has(Item it) const {
        for (const auto& s : order) if (s.item == it) return true;
        return false;
    }
    bool is_hidden(Item it) const { return std::find(hidden.begin(), hidden.end(), it) != hidden.end(); }
};

// toolbar: classic | centered | split | minimal | cockpit. tab_position: top | bottom | left | inline.
// newtab_button: end | start | toolbar.
inline ToolbarPlan toolbar_plan(const std::string& toolbar, const std::string& tab_position, const std::string& newtab_button) {
    ToolbarPlan p;
    p.inline_tabs = (tab_position == "inline");
    p.centered = (toolbar == "centered");
    auto add = [&](std::initializer_list<Item> items) { for (Item i : items) p.order.push_back({i, false}); };
    auto address = [&](bool with_badge) {
        if (p.inline_tabs) add({Item::InlineTabs});
        if (p.centered) p.order.push_back({Item::SpacerLeft, true});
        if (with_badge) add({Item::Security});
        p.order.push_back({Item::Address, !p.centered});
        if (newtab_button == "toolbar") add({Item::NewTab});
        if (p.centered) p.order.push_back({Item::SpacerRight, true});
    };
    if (toolbar == "split") {
        add({Item::Settings, Item::Extensions, Item::Menu, Item::Privacy, Item::Downloads, Item::Share, Item::Passwords, Item::Ai, Item::Command});
        address(true);
        add({Item::Bookmark, Item::Back, Item::Forward, Item::Reload, Item::Home});
    } else if (toolbar == "minimal") {
        add({Item::Back, Item::Reload});
        address(false);
        add({Item::Extensions, Item::Menu});
        p.hidden = {Item::Forward, Item::Home, Item::Security, Item::Bookmark, Item::Downloads, Item::Share, Item::Passwords, Item::Ai,
                    Item::Privacy, Item::Command, Item::Settings, Item::Extensions};
    } else if (toolbar == "cockpit") {
        add({Item::Privacy, Item::Downloads, Item::Security});
        address(false);
        add({Item::Bookmark, Item::Share, Item::Passwords, Item::Ai, Item::Command, Item::Back, Item::Forward, Item::Reload, Item::Home,
             Item::Settings, Item::Extensions, Item::Menu});
    } else {  // classic and centered
        add({Item::Back, Item::Forward, Item::Reload, Item::Home});
        address(true);
        add({Item::Bookmark, Item::Downloads, Item::Share, Item::Passwords, Item::Ai, Item::Privacy, Item::Command, Item::Settings,
             Item::Extensions, Item::Menu});
    }
    return p;
}

// ==================== TAB PLACEMENT ====================
enum class Place { Top, Bottom, Left, Inline };
inline Place place_of(const std::string& tab_position) {
    if (tab_position == "bottom") return Place::Bottom;
    if (tab_position == "left") return Place::Left;
    if (tab_position == "inline") return Place::Inline;
    return Place::Top;
}

enum class PlusAt { Start, End, Toolbar };
inline PlusAt plus_of(const std::string& newtab_button) {
    if (newtab_button == "start") return PlusAt::Start;
    if (newtab_button == "toolbar") return PlusAt::Toolbar;
    return PlusAt::End;
}

// ==================== TAB LOOK ====================
// How a port draws one tab. Same looks as the GTK stylesheet (browser_ui.cpp build_beta_css).
enum class Mark {
    ShortLine,  // classic: card behind the active tab, short accent line along its bottom (left edge when vertical)
    Underline,  // no card, full-width accent line under the active tab
    Fill,       // outlined pills; the active one is filled with the accent colour
    Folder,     // card with rounded corners on the side away from the page; the active one joins the toolbar
    Brackets,   // square, accent lines on both sides of the active tab, monospace capitals
    SideBar,    // flat rows, 3px accent bar on the leading edge of the active tab
};

struct TabLook {
    Mark mark = Mark::ShortLine;
    int radius = 8;           // corner size in unscaled px; -1 = fully round
    bool outline = false;     // every tab has a border
    bool mono_caps = false;   // monospace capitals in the title
    bool fills_accent = false;  // the active tab's text uses the colour on the accent
};

inline TabLook tab_look(const std::string& tab_style) {
    TabLook l;
    if (tab_style == "folder") { l.mark = Mark::Folder; l.radius = 10; l.outline = true; }
    else if (tab_style == "underline") { l.mark = Mark::Underline; l.radius = 0; }
    else if (tab_style == "pill") { l.mark = Mark::Fill; l.radius = -1; l.outline = true; l.fills_accent = true; }
    else if (tab_style == "bracket") { l.mark = Mark::Brackets; l.radius = 0; l.mono_caps = true; }
    else if (tab_style == "indicator") { l.mark = Mark::SideBar; l.radius = 0; }
    return l;
}

// ==================== SIZES PER DENSITY ====================
// Unscaled pixels (points on macOS). Ports multiply by the interface scale.
struct Metrics {
    int strip_h;     // height of a horizontal tab strip (and of a row in the side strip)
    int toolbar_h;   // height of the toolbar row
    int button;      // toolbar button hit area
    int address_h;   // address field height
    int tab_min, tab_max;  // tab width range in a horizontal strip
    int side_w;      // width of the left tab strip
    int pad, gap;    // strip padding and the gap between tabs
};

inline Metrics metrics(const std::string& density, Place place) {
    Metrics m{44, 52, 44, 36, 96, 220, 220, 8, 4};
    if (density == "compact") m = Metrics{36, 40, 36, 32, 84, 200, 200, 6, 2};
    else if (density == "comfortable") m = Metrics{50, 54, 48, 44, 110, 240, 240, 10, 6};
    if (place == Place::Inline) { m.tab_min = 72; m.tab_max = 160; }
    return m;
}

// Characters of a tab title shown for the placement (same as GTK).
inline int title_chars(Place place) {
    return place == Place::Inline ? 14 : place == Place::Left ? 26 : 24;
}

// ==================== STRIP GEOMETRY ====================
struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return w > 0 && h > 0 && px >= x && px < x + w && py >= y && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
};

struct StripGeom {
    std::vector<Box> tabs;
    std::vector<Box> closes;  // close button inside each tab
    Box plus;                 // empty when the + lives in the toolbar
    bool vertical = false;
};

// Tabs along a strip of width x height (already scaled values in `m` and `close_w`).
inline StripGeom strip_geom(std::size_t n, int width, int height, bool vertical, PlusAt plus, const Metrics& m, int close_w) {
    StripGeom g;
    g.vertical = vertical;
    const bool has_plus = plus != PlusAt::Toolbar;
    const int plus_size = has_plus ? m.strip_h : 0;
    if (vertical) {
        const int w = std::max(0, width - 2 * m.pad);
        int y = m.pad;
        if (has_plus && plus == PlusAt::Start) { g.plus = Box{m.pad, y, w, m.strip_h}; y += m.strip_h + m.gap; }
        for (std::size_t i = 0; i < n; ++i) {
            const Box b{m.pad, y, w, m.strip_h};
            g.tabs.push_back(b);
            g.closes.push_back(Box{b.x + b.w - close_w, b.y, close_w, b.h});
            y += m.strip_h + m.gap;
        }
        if (has_plus && plus == PlusAt::End) g.plus = Box{m.pad, y, w, m.strip_h};
        return g;
    }
    int x = m.pad;
    if (has_plus && plus == PlusAt::Start) { g.plus = Box{x, 0, plus_size, height}; x += plus_size + m.gap; }
    const int avail = width - x - m.pad - (has_plus && plus == PlusAt::End ? plus_size + m.gap : 0);
    int tw = n > 0 ? avail / static_cast<int>(n) - m.gap : m.tab_max;
    tw = std::min(m.tab_max, std::max(m.tab_min, tw));
    for (std::size_t i = 0; i < n; ++i) {
        const Box b{x, 0, tw, height};
        g.tabs.push_back(b);
        g.closes.push_back(Box{b.x + b.w - close_w, 0, close_w, height});
        x += tw + m.gap;
    }
    if (has_plus && plus == PlusAt::End) g.plus = Box{x, 0, plus_size, height};
    return g;
}

// Tab widths that share a horizontal strip of `avail` pixels (the + button already taken off). Tabs shrink from
// tab_max to tab_min; the active one keeps at least active_min so its title and close button stay usable.
struct TabFit { int tab = 0; int active = 0; };
inline TabFit tab_fit(std::size_t n, int avail, int gap, int tab_min, int tab_max, int active_min) {
    if (n == 0) return TabFit{tab_max, tab_max};
    const int count = static_cast<int>(n);
    const int room = avail - (count - 1) * gap;
    auto fit = [&](int w) { return std::min(tab_max, std::max(tab_min, w)); };
    active_min = std::min(tab_max, std::max(tab_min, active_min));
    const int even = fit(room / count);
    if (even >= active_min) return TabFit{even, even};
    if (count == 1) return TabFit{active_min, active_min};
    return TabFit{fit((room - active_min) / (count - 1)), active_min};
}

// ==================== PINNED TABS ====================
// Pinned tabs form a group at the start of the strip: only the website icon in a horizontal strip, a fixed small
// width. `pinned[i]` says whether the tab in slot i is pinned. The helpers keep the group contiguous.
constexpr int kPinnedTabW = 40;  // unscaled width of a pinned tab in a horizontal strip

inline std::size_t pinned_count(const std::vector<bool>& pinned) {
    return static_cast<std::size_t>(std::count(pinned.begin(), pinned.end(), true));
}

// Slot a tab belongs in after its pin flag was just flipped: the end of the pinned group when it became pinned, the
// start of the unpinned group when it was unpinned. Both come out as the number of OTHER pinned tabs.
inline std::size_t pin_slot(const std::vector<bool>& pinned, std::size_t idx) {
    std::size_t others = 0;
    for (std::size_t i = 0; i < pinned.size(); ++i) if (i != idx && pinned[i]) ++others;
    return others;
}

// First and last slot (inclusive) tab `idx` may sit in: pinned tabs stay in the pinned group, the others behind it.
inline std::pair<std::size_t, std::size_t> group_range(const std::vector<bool>& pinned, std::size_t idx) {
    const std::size_t n = pinned.size(), p = pinned_count(pinned);
    if (n == 0) return {0, 0};
    if (idx < n && pinned[idx]) return {0, p > 0 ? p - 1 : 0};
    return {std::min(p, n - 1), n - 1};
}

// Drop slot for tab `idx`, kept inside its own group (a drag never moves a tab across the pinned border).
inline std::size_t clamp_drop_slot(const std::vector<bool>& pinned, std::size_t idx, std::size_t target) {
    if (pinned.empty()) return target;
    const auto r = group_range(pinned, idx);
    return std::min(r.second, std::max(r.first, target));
}

// Slot for a new tab that wants `wanted`: never inside the pinned group.
inline std::size_t new_tab_slot(const std::vector<bool>& pinned, std::size_t wanted) {
    return std::max(wanted, pinned_count(pinned));
}

// tab_fit for a strip that also holds `n_pinned` pinned tabs of `pinned_w` each: they are taken out of the share.
// The result is for the unpinned tabs; with none the full width is returned.
inline TabFit tab_fit_pinned(std::size_t n, std::size_t n_pinned, int avail, int gap, int pinned_w, int tab_min, int tab_max,
                             int active_min) {
    n_pinned = std::min(n_pinned, n);
    const int fixed = static_cast<int>(n_pinned) * (pinned_w + gap);
    return tab_fit(n - n_pinned, std::max(0, avail - fixed), gap, tab_min, tab_max, active_min);
}

// Tab to show instead of a pinned one that Ctrl+W was pressed on: the next unpinned tab after `cur` (wrapping).
inline std::optional<std::size_t> next_unpinned(const std::vector<bool>& pinned, std::size_t cur) {
    const std::size_t n = pinned.size();
    for (std::size_t k = 1; k <= n; ++k) {
        const std::size_t i = (cur + k) % n;
        if (!pinned[i]) return i;
    }
    return std::nullopt;
}

// Slots "Close other tabs" closes (never pinned ones, never `cur`).
inline std::vector<std::size_t> close_others_slots(const std::vector<bool>& pinned, std::size_t cur) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < pinned.size(); ++i) if (i != cur && !pinned[i]) out.push_back(i);
    return out;
}

// Slots "Close tabs to the right" closes (never pinned ones).
inline std::vector<std::size_t> close_right_slots(const std::vector<bool>& pinned, std::size_t cur) {
    std::vector<std::size_t> out;
    for (std::size_t i = cur + 1; i < pinned.size(); ++i) if (!pinned[i]) out.push_back(i);
    return out;
}

// Smallest tab width for the "Smallest tab size" setting (tiny | small | readable).
inline int tab_min_width(const std::string& size, const Metrics& m) {
    return size == "readable" ? m.tab_min : size == "small" ? 64 : 36;
}

// Width an inline strip wants for n tabs (the toolbar gives it at most this much).
inline int inline_strip_width(std::size_t n, PlusAt plus, const Metrics& m) {
    const int plus_w = plus == PlusAt::Toolbar ? 0 : m.strip_h + m.gap;
    return 2 * m.pad + plus_w + static_cast<int>(n) * (m.tab_max + m.gap);
}

// Position of a box along the strip's axis and across it, for the tab-drag maths (tab_drag.hpp).
inline int along(const Box& b, bool vertical) { return vertical ? b.y : b.x; }
inline int length(const Box& b, bool vertical) { return vertical ? b.h : b.w; }

}  // namespace horeyeus::chrome
