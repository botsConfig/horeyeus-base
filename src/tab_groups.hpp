// Data model for tab groups: pure C++, no GTK. The UI maps a group's color_index() onto its existing tab colours.
//
// Rules
//  - Group ids are positive, unique and never reused within one instance (they grow with creation order).
//  - A tab is in at most one group; assign() moves it. Assigning to an unknown group does nothing.
//  - A group that loses its last tab (unassign or move) is deleted. A freshly created, still empty group stays until
//    its first tab leaves.
//  - tabs_in() returns tabs in assignment order.
//  - color_index() is (creation order) % 8, so it is stable for the life of the group, also across serialize/parse.
//
// Persistence: names may hold any bytes, so they are hex-coded. Tab ids change between runs, so session restore uses
// serialize_by_position() / parse_by_position(), which store the tab's index in the tab strip instead of its id.
#pragma once

#include <algorithm>
#include <climits>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace horeyeus {

class TabGroups {
public:
    // Returns the new group id (always > 0), or 0 if the id space is exhausted (never in practice).
    int create(const std::string& name) {
        if (next_id_ >= INT_MAX) return 0;
        int id = next_id_++;
        Group g;
        g.id = id;
        g.name = name;
        groups_.push_back(std::move(g));
        return id;
    }

    void rename(int group, const std::string& name) {
        if (Group* g = find(group)) g->name = name;
    }

    // Deletes the group; its tabs become ungrouped.
    void remove(int group) {
        size_t i = index_of(group);
        if (i == npos) return;
        for (uint64_t t : groups_[i].tabs) tab_group_.erase(t);
        groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(i));
    }

    // Puts the tab at the end of the group, taking it out of its previous group first.
    void assign(uint64_t tab_id, int group) {
        if (!find(group)) return;
        auto it = tab_group_.find(tab_id);
        if (it != tab_group_.end() && it->second == group) return;  // already there: keep its position
        unassign(tab_id);  // may delete the old group, so look the target up afterwards
        Group* g = find(group);
        if (!g) return;
        g->tabs.push_back(tab_id);
        tab_group_[tab_id] = group;
    }

    void unassign(uint64_t tab_id) {
        auto it = tab_group_.find(tab_id);
        if (it == tab_group_.end()) return;
        size_t gi = index_of(it->second);
        tab_group_.erase(it);
        if (gi == npos) return;
        auto& tabs = groups_[gi].tabs;
        tabs.erase(std::remove(tabs.begin(), tabs.end(), tab_id), tabs.end());
        if (tabs.empty()) groups_.erase(groups_.begin() + static_cast<std::ptrdiff_t>(gi));
    }

    std::optional<int> group_of(uint64_t tab_id) const {
        auto it = tab_group_.find(tab_id);
        if (it == tab_group_.end()) return std::nullopt;
        return it->second;
    }

    std::vector<uint64_t> tabs_in(int group) const {
        const Group* g = find(group);
        return g ? g->tabs : std::vector<uint64_t>{};
    }

    // Group ids in creation order.
    std::vector<int> groups() const {
        std::vector<int> out;
        out.reserve(groups_.size());
        for (const Group& g : groups_) out.push_back(g.id);
        return out;
    }

    std::string name(int group) const {
        const Group* g = find(group);
        return g ? g->name : std::string();
    }

    bool collapsed(int group) const {
        const Group* g = find(group);
        return g && g->collapsed;
    }

    void set_collapsed(int group, bool value) {
        if (Group* g = find(group)) g->collapsed = value;
    }

    // 0..7, stable per group. Unknown group: 0.
    int color_index(int group) const {
        if (group < 1) return 0;
        return (group - 1) % 8;
    }

    // Persists by tab id (only meaningful within one run).
    std::string serialize() const {
        return write(nullptr);
    }

    static TabGroups parse(const std::string& text) {
        return read(text, nullptr);
    }

    // Persists by tab position in tab_order. Grouped tabs that are not in tab_order are left out.
    std::string serialize_by_position(const std::vector<uint64_t>& tab_order) const {
        return write(&tab_order);
    }

    // Rebuilds the groups for a new run: stored position p is attached to new_tab_order[p]. Positions outside the new
    // order are dropped, and groups left without any tab are dropped (ids stay reserved).
    static TabGroups parse_by_position(const std::string& text, const std::vector<uint64_t>& new_tab_order) {
        return read(text, &new_tab_order);
    }

private:
    struct Group {
        int id = 0;
        std::string name;
        bool collapsed = false;
        std::vector<uint64_t> tabs;
    };

    static constexpr size_t npos = static_cast<size_t>(-1);
    static constexpr const char* kHeader = "TG1";

    std::vector<Group> groups_;  // creation order
    std::unordered_map<uint64_t, int> tab_group_;
    int next_id_ = 1;

    size_t index_of(int group) const {
        for (size_t i = 0; i < groups_.size(); ++i)
            if (groups_[i].id == group) return i;
        return npos;
    }
    Group* find(int group) {
        size_t i = index_of(group);
        return i == npos ? nullptr : &groups_[i];
    }
    const Group* find(const int group) const {
        size_t i = index_of(group);
        return i == npos ? nullptr : &groups_[i];
    }

    static std::string hex_encode(const std::string& s) {
        static const char* digits = "0123456789abcdef";
        std::string out;
        out.reserve(s.size() * 2);
        for (unsigned char c : s) {
            out.push_back(digits[c >> 4]);
            out.push_back(digits[c & 15]);
        }
        return out;
    }

    static int hex_val(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // Returns false on odd length or a non-hex digit.
    static bool hex_decode(const std::string& in, std::string& out) {
        if (in.size() % 2 != 0) return false;
        out.clear();
        out.reserve(in.size() / 2);
        for (size_t i = 0; i < in.size(); i += 2) {
            int hi = hex_val(in[i]), lo = hex_val(in[i + 1]);
            if (hi < 0 || lo < 0) return false;
            out.push_back(static_cast<char>((hi << 4) | lo));
        }
        return true;
    }

    static bool parse_u64(const std::string& s, uint64_t& out) {
        if (s.empty() || s.size() > 20) return false;
        uint64_t v = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return false;
            uint64_t d = static_cast<uint64_t>(c - '0');
            if (v > (UINT64_MAX - d) / 10) return false;
            v = v * 10 + d;
        }
        out = v;
        return true;
    }

    static std::vector<std::string> split_spaces(const std::string& line) {
        std::vector<std::string> out;
        size_t start = 0;
        for (;;) {
            size_t sp = line.find(' ', start);
            if (sp == std::string::npos) {
                out.push_back(line.substr(start));
                break;
            }
            out.push_back(line.substr(start, sp - start));
            start = sp + 1;
        }
        return out;
    }

    std::string write(const std::vector<uint64_t>* order) const {
        std::unordered_map<uint64_t, size_t> pos;
        if (order) {
            for (size_t i = 0; i < order->size(); ++i) pos.emplace((*order)[i], i);  // first occurrence wins
        }
        std::string out = std::string(kHeader) + "\n";
        out += "n " + std::to_string(next_id_) + "\n";
        for (const Group& g : groups_) {
            out += "g " + std::to_string(g.id) + " " + (g.collapsed ? "1" : "0") + " " + hex_encode(g.name) + "\n";
        }
        for (const Group& g : groups_) {
            for (uint64_t t : g.tabs) {
                if (order) {
                    auto it = pos.find(t);
                    if (it == pos.end()) continue;
                    out += "t " + std::to_string(it->second) + " " + std::to_string(g.id) + "\n";
                } else {
                    out += "t " + std::to_string(t) + " " + std::to_string(g.id) + "\n";
                }
            }
        }
        return out;
    }

    static TabGroups read(const std::string& text, const std::vector<uint64_t>* order) {
        TabGroups tg;
        int declared_next = 1;
        bool header_seen = false;
        size_t start = 0;
        while (start <= text.size()) {
            size_t nl = text.find('\n', start);
            std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
            start = nl == std::string::npos ? text.size() + 1 : nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (!header_seen) {
                if (line != kHeader) return TabGroups();  // not our data at all
                header_seen = true;
                continue;
            }
            std::vector<std::string> tok = split_spaces(line);
            if (tok[0] == "n" && tok.size() >= 2) {
                uint64_t v = 0;
                if (parse_u64(tok[1], v) && v < static_cast<uint64_t>(INT_MAX)) declared_next = static_cast<int>(v);
            } else if (tok[0] == "g" && tok.size() >= 3) {
                uint64_t id = 0;
                if (!parse_u64(tok[1], id) || id < 1 || id >= static_cast<uint64_t>(INT_MAX)) continue;
                if (tg.find(static_cast<int>(id))) continue;  // duplicate id: first wins
                Group g;
                g.id = static_cast<int>(id);
                g.collapsed = tok[2] == "1";
                if (tok.size() >= 4 && !tok[3].empty() && !hex_decode(tok[3], g.name)) g.name.clear();
                tg.groups_.push_back(std::move(g));
            } else if (tok[0] == "t" && tok.size() >= 3) {
                uint64_t key = 0, gid = 0;
                if (!parse_u64(tok[1], key) || !parse_u64(tok[2], gid)) continue;
                if (gid < 1 || gid >= static_cast<uint64_t>(INT_MAX)) continue;
                uint64_t tab = key;
                if (order) {
                    if (key >= order->size()) continue;
                    tab = (*order)[static_cast<size_t>(key)];
                }
                Group* g = tg.find(static_cast<int>(gid));
                if (!g) continue;                                    // unknown group
                if (tg.tab_group_.count(tab)) continue;              // already placed: first wins
                g->tabs.push_back(tab);
                tg.tab_group_[tab] = g->id;
            }
            // anything else: ignored
        }
        if (!header_seen) return TabGroups();
        int max_id = 0;
        for (const Group& g : tg.groups_) max_id = std::max(max_id, g.id);
        tg.next_id_ = std::max(declared_next, max_id + 1);
        if (order) {
            tg.groups_.erase(std::remove_if(tg.groups_.begin(), tg.groups_.end(),
                                            [](const Group& g) { return g.tabs.empty(); }),
                             tg.groups_.end());
        }
        return tg;
    }
};

}  // namespace horeyeus
