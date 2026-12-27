#pragma once
// Combines the changes several windows made to one bookmark list. Pure: no files, no clock. by roman a. s. arco
//
// base = the list as this window last read or wrote it, mine = this window's list now, disk = the file now.
// The key is the address (an address listed twice is matched in order of appearance).

#include "bookmarks.hpp"

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::bookmark_merge {

inline bool same(const PageBookmark& a, const PageBookmark& b) {
    return a.url == b.url && a.title == b.title && a.added_at == b.added_at && a.folder == b.folder &&
           a.keyword == b.keyword;
}

inline bool same_list(const std::vector<PageBookmark>& a, const std::vector<PageBookmark>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (!same(a[i], b[i])) return false;
    return true;
}

using Key = std::pair<std::string, size_t>;  // address, how often it came before

inline std::vector<Key> keys_of(const std::vector<PageBookmark>& list) {
    std::map<std::string, size_t> seen;
    std::vector<Key> keys;
    keys.reserve(list.size());
    for (const auto& b : list) keys.emplace_back(b.url, seen[b.url]++);
    return keys;
}

inline std::map<Key, const PageBookmark*> index_of(const std::vector<PageBookmark>& list) {
    std::map<Key, const PageBookmark*> out;
    const std::vector<Key> keys = keys_of(list);
    for (size_t i = 0; i < list.size(); ++i) out.emplace(keys[i], &list[i]);
    return out;
}

// A file that is not whole says nothing about what was removed: its list gets back every entry of `base` it lacks.
inline void add_missing(const std::vector<PageBookmark>& base, std::vector<PageBookmark>& disk) {
    const std::vector<Key> have_keys = keys_of(disk);
    const std::set<Key> have(have_keys.begin(), have_keys.end());
    const std::vector<Key> keys = keys_of(base);
    for (size_t i = 0; i < base.size(); ++i)
        if (!have.count(keys[i])) disk.push_back(base[i]);
}

// Both windows' changes stay. The same bookmark changed in both: `mine` (the later change). Changed on one side and
// removed on the other: it stays. Order: this window's; what only the disk has comes first, where new bookmarks go.
// A keyword used twice stays with the earlier bookmark.
inline std::vector<PageBookmark> merge(const std::vector<PageBookmark>& base, const std::vector<PageBookmark>& mine,
                                       const std::vector<PageBookmark>& disk) {
    const auto in_base = index_of(base);
    const auto in_disk = index_of(disk);
    const std::vector<Key> mine_keys = keys_of(mine);
    const std::set<Key> in_mine(mine_keys.begin(), mine_keys.end());
    const std::vector<Key> disk_keys = keys_of(disk);

    std::vector<PageBookmark> out;
    for (size_t i = 0; i < disk.size(); ++i) {
        if (in_mine.count(disk_keys[i])) continue;
        const auto was = in_base.find(disk_keys[i]);
        // New there, or removed here but changed there.
        if (was == in_base.end() || !same(disk[i], *was->second)) out.push_back(disk[i]);
    }
    for (size_t i = 0; i < mine.size(); ++i) {
        const auto was = in_base.find(mine_keys[i]);
        const auto there = in_disk.find(mine_keys[i]);
        const bool unchanged_here = was != in_base.end() && same(mine[i], *was->second);
        if (there == in_disk.end()) {
            if (!unchanged_here) out.push_back(mine[i]);  // else: removed there
        } else {
            out.push_back(unchanged_here ? *there->second : mine[i]);
        }
    }
    std::set<std::string> keywords;
    for (auto& b : out)
        if (!b.keyword.empty() && !keywords.insert(b.keyword).second) b.keyword.clear();
    return out;
}

}  // namespace horeyeus::bookmark_merge
