#pragma once
// [tabs] Pure logic for where a tab opened from a page stands, which tab comes up when the shown one is closed and how long
// a window remembers which page a tab came from. No GTK, no WebKit, no I/O: src/browser_ui.cpp calls these and
// tests/test_b3_02.inc checks them. Tabs are named by their id; an index is only good for the strip it was asked about.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus::tab_order {

struct Ref {
    uint64_t id = 0;         // never 0, never reused in a window
    uint64_t opener = 0;     // the page this tab was opened from; 0 = none (or forgotten)
    bool pinned = false;
    int64_t last_shown = 0;  // a counter that grows with every tab shown; 0 = never shown
    int group = 0;           // tab group, 0 = none
};

inline bool valid_links(const std::string& v) { return v == "beside" || v == "end"; }
inline bool valid_after_close(const std::string& v) { return v == "opener" || v == "recent" || v == "next"; }

// Position of the tab with this id; strip.size() when there is none.
inline size_t index_of(const std::vector<Ref>& strip, uint64_t id) {
    for (size_t i = 0; i < strip.size(); ++i)
        if (strip[i].id == id) return i;
    return strip.size();
}
inline int group_of(const std::vector<Ref>& strip, uint64_t id) {
    const size_t i = index_of(strip, id);
    return i < strip.size() ? strip[i].group : 0;
}

// "Beside the page": right of the page, behind the tabs that were already opened from it (and from those). A link from a
// pinned page goes behind the pinned tabs. The run never leaves the page's group, so no group is split. Unknown page: the end.
inline size_t link_slot(const std::vector<Ref>& strip, uint64_t from) {
    const size_t i = index_of(strip, from);
    if (i == strip.size()) return strip.size();
    size_t at = i + 1;
    if (strip[i].pinned)
        while (at < strip.size() && strip[at].pinned) ++at;
    std::vector<uint64_t> family{from};
    while (at < strip.size() && strip[at].group == strip[i].group &&
           std::find(family.begin(), family.end(), strip[at].opener) != family.end())
        family.push_back(strip[at++].id);
    return at;
}

// "At the end": the end of the strip, or the end of the page's group when it is in one (the new tab joins that group).
inline size_t end_slot(const std::vector<Ref>& strip, uint64_t from) {
    const int group = group_of(strip, from);
    if (group != 0)
        for (size_t i = strip.size(); i > 0; --i)
            if (strip[i - 1].group == group) return i;
    return strip.size();
}

// `mode` is the setting tab_links_open.
inline size_t new_link_slot(const std::vector<Ref>& strip, uint64_t from, const std::string& mode) {
    return mode == "end" ? end_slot(strip, from) : link_slot(strip, from);
}

// Which tab of `left` (the strip without the closed tab) comes up when the shown tab is closed. `closed_index` is where it
// stood, `opener` the page it came from, `mode` the setting tab_after_close. An empty strip gives 0.
inline size_t after_close(const std::vector<Ref>& left, size_t closed_index, uint64_t opener, const std::string& mode) {
    if (left.empty()) return 0;
    const size_t neighbour = std::min(closed_index, left.size() - 1);
    if (mode == "next") return neighbour;
    if (mode == "recent") {
        size_t best = neighbour;
        int64_t seen = 0;
        for (size_t i = 0; i < left.size(); ++i)
            if (left[i].last_shown > seen) { seen = left[i].last_shown; best = i; }
        return best;
    }
    if (opener == 0) return neighbour;
    for (size_t i = closed_index; i < left.size(); ++i)
        if (left[i].opener == opener) return i;  // the next tab opened from the same page
    const size_t page = index_of(left, opener);
    return page < left.size() ? page : neighbour;
}

// One was opened from the other, or both from the same page.
inline bool same_family(const Ref& a, const Ref& b) {
    return a.id == b.id || (b.id != 0 && a.opener == b.id) || (a.id != 0 && b.opener == a.id) || (a.opener != 0 && a.opener == b.opener);
}

// True when going from the tab `from` to the tab `to` ends the memory of who opened whom. A tab that is gone (just closed)
// ends nothing.
inline bool leaves_family(const std::vector<Ref>& strip, uint64_t from, uint64_t to) {
    const size_t a = index_of(strip, from), b = index_of(strip, to);
    return a < strip.size() && b < strip.size() && !same_family(strip[a], strip[b]);
}

}  // namespace horeyeus::tab_order
