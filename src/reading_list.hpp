#pragma once
// Reading list ("read later"): a small saved-pages list kept next to the bookmarks file. Plain tab-separated
// text so a damaged line costs one entry, never the list. No UI calls here; the browser and the
// perow://reading/ page both use this class. Every browser window is its own process, so saving reads the files
// again under a folder lock and combines them with what this window changed: no window drops or restores another's work.

#include "platform.hpp"
#include "port_common.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace horeyeus {

struct ReadingItem {
    std::string url;
    std::string title;
    long long added = 0;  // unix time
    bool read = false;
    int words = 0;        // length of the page in words, 0 = not known (old saved lists, pages not counted yet)
    std::string offline_path;  // saved offline copy (.mhtml) on this computer, "" = none
};

// The file for an offline copy of `url` inside `dir`: a readable part of the address, a short hash of the whole
// address (so two addresses never share a file and one address always gets the same file) and ".mhtml".
// The name is made safe with port::sanitize_filename, so it never holds a path separator and the file always
// lies directly inside `dir`. Nothing is created.
inline std::filesystem::path offline_file_for(const std::filesystem::path& dir, const std::string& url) {
    std::string base = url;
    for (const char* scheme : {"https://", "http://"}) {
        const std::string sc(scheme);
        if (base.size() >= sc.size() && std::equal(sc.begin(), sc.end(), base.begin(),
                [](char a, char b) { return a == static_cast<char>(std::tolower(static_cast<unsigned char>(b))); })) { base.erase(0, sc.size()); break; }
    }
    for (char& c : base) if (c == '/' || c == '\\' || c == '?' || c == '&' || c == '=' || c == '#' || c == '%') c = '-';
    for (size_t p = base.find(".."); p != std::string::npos; p = base.find("..")) base.erase(p, 1);
    if (base.size() > 80) {
        size_t cut = 80;
        while (cut > 0 && (static_cast<unsigned char>(base[cut]) & 0xC0) == 0x80) --cut;
        base.resize(cut);
    }
    unsigned long long h = 1469598103934665603ULL;  // FNV-1a
    for (unsigned char c : url) { h ^= c; h *= 1099511628211ULL; }
    char hex[16];
    std::snprintf(hex, sizeof(hex), "%08llx", h & 0xffffffffULL);
    std::string name = port::sanitize_filename(base + "-" + hex);
    // sanitize_filename keeps a name's own extension; ours is added after, so the result is always <name>.mhtml.
    name += ".mhtml";
    return dir / std::filesystem::path(name).filename();
}

// Minutes to read `words` words at 230 words a minute, rounded up; at least 1 for any text, 0 for none.
inline int reading_minutes(int words) {
    if (words <= 0) return 0;
    const long long w = words;
    return static_cast<int>((w + 229) / 230);
}

// "5 min read" for a known length, "" when the word count is not known.
inline std::string reading_minutes_text(int words) {
    const int m = reading_minutes(words);
    return m > 0 ? std::to_string(m) + " min read" : std::string();
}

// "just now", "5 minutes ago", "3 days ago", "2 months ago"; a time in the future counts as just now.
inline std::string reading_age_text(long long now, long long added) {
    const long long d = now - added;
    auto plural = [](long long n, const char* unit) {
        return std::to_string(n) + " " + unit + (n == 1 ? "" : "s") + " ago";
    };
    if (added <= 0 || d < 60) return "just now";
    if (d < 3600) return plural(d / 60, "minute");
    if (d < 86400) return plural(d / 3600, "hour");
    if (d < 86400LL * 30) return plural(d / 86400, "day");
    if (d < 86400LL * 365) return plural(d / (86400LL * 30), "month");
    return plural(d / (86400LL * 365), "year");
}

class ReadingList {
public:
    static constexpr size_t kMaxItems = 500;
    static constexpr size_t kMaxUrl = 2048;
    static constexpr size_t kMaxTitle = 300;
    enum class AddResult { Added, Already, Rejected, Full };

    // `dir` is the folder that also holds bookmarks.tsv. Loads whatever is readable.
    bool init(const std::string& dir) {
        dir_ = dir;
        items_.clear();
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        {
            const platform::FolderLock lock(dir_);
            load(items_);
        }
        base_ = items_;
        return true;
    }

    // Only http and https pages with a plain address are kept (no javascript:, file: or internal pages).
    static bool is_savable_url(const std::string& url) {
        if (url.empty() || url.size() > kMaxUrl) return false;
        const bool http = url.rfind("http://", 0) == 0 && url.size() > 7;
        const bool https = url.rfind("https://", 0) == 0 && url.size() > 8;
        if (!http && !https) return false;
        for (unsigned char c : url) if (c <= 0x20 || c == 0x7f) return false;
        return true;
    }

    // New items go to the front. A full list drops its oldest read item; with none read it refuses (Full)
    // rather than silently losing something unread.
    AddResult add(const std::string& url, const std::string& title, long long now = static_cast<long long>(std::time(nullptr))) {
        if (!is_savable_url(url)) return AddResult::Rejected;
        if (contains(url)) return AddResult::Already;
        if (items_.size() >= kMaxItems) {
            auto it = std::find_if(items_.rbegin(), items_.rend(), [](const ReadingItem& i) { return i.read; });
            if (it == items_.rend()) return AddResult::Full;
            if (!it->offline_path.empty()) evicted_offline_.push_back(it->offline_path);
            items_.erase(std::next(it).base());
        }
        ReadingItem item;
        item.url = url;
        item.title = clean_title(title.empty() ? url : title);
        item.added = now;
        items_.insert(items_.begin(), std::move(item));
        save();
        return AddResult::Added;
    }

    bool contains(const std::string& url) const { return find(url) != nullptr; }

    bool set_read(const std::string& url, bool read) {
        ReadingItem* it = find_mut(url);
        if (!it) return false;
        if (it->read != read) { it->read = read; save(); }
        return true;
    }
    // Remembers how many words the saved page has (counted by the page when it is read). Returns false when the
    // page is not in the list. Kept in reading_words.tsv beside the list so the list file keeps its old layout:
    // an older browser opening the folder still reads every item.
    bool set_words(const std::string& url, int words) {
        ReadingItem* it = find_mut(url);
        if (!it) return false;
        const int w = std::clamp(words, 0, 10000000);
        if (it->words == w) return true;
        it->words = w;
        save();
        return contains(url);  // false when another window removed the page meanwhile
    }
    int words_of(const std::string& url) const {
        const ReadingItem* it = find(url);
        return it ? it->words : 0;
    }
    std::filesystem::path words_path() const { return std::filesystem::path(dir_) / "reading_words.tsv"; }
    bool toggle_read(const std::string& url) {
        ReadingItem* it = find_mut(url);
        if (!it) return false;
        it->read = !it->read;
        save();
        return true;
    }
    // Same as remove(url), and says where the removed item's offline copy was ("" when it had none) so the caller
    // can delete that file.
    bool remove(const std::string& url, std::string& offline_path_out) {
        offline_path_out.clear();
        const ReadingItem* it = find(url);
        if (it) {
            offline_path_out = it->offline_path;
            // Another window may have saved (or moved) the copy since this one read the list.
            std::vector<ReadingItem> file;
            {
                const platform::FolderLock lock(dir_);
                load(file);
            }
            for (const auto& f : file) if (f.url == url && !f.offline_path.empty()) offline_path_out = f.offline_path;
        }
        return remove(url);
    }
    // Offline copies (.mhtml) of saved pages. Kept in reading_offline.tsv beside the list, like the word counts.
    // An empty path clears it; a path with a tab or line break is refused.
    bool set_offline_path(const std::string& url, const std::string& path) {
        ReadingItem* it = find_mut(url);
        if (!it || path.size() > 4096 || path.find_first_of("\t\r\n") != std::string::npos) return false;
        it->offline_path = path;
        // Saved even when the path is the same: a page another window removed meanwhile must answer false here, so the
        // caller deletes the copy it has just written.
        save();
        return contains(url);
    }
    std::string offline_path_of(const std::string& url) const {
        const ReadingItem* it = find(url);
        return it ? it->offline_path : std::string();
    }
    std::filesystem::path offline_list_path() const { return std::filesystem::path(dir_) / "reading_offline.tsv"; }
    // Offline copies of items dropped by add() to make room in a full list; the caller deletes these files.
    std::vector<std::string> take_evicted_offline_paths() {
        std::vector<std::string> out;
        out.swap(evicted_offline_);
        return out;
    }
    bool remove(const std::string& url) {
        auto it = std::remove_if(items_.begin(), items_.end(), [&](const ReadingItem& i) { return i.url == url; });
        if (it == items_.end()) return false;
        items_.erase(it, items_.end());
        save();
        return true;
    }

    const std::vector<ReadingItem>& items() const { return items_; }
    size_t unread_count() const {
        return static_cast<size_t>(std::count_if(items_.begin(), items_.end(), [](const ReadingItem& i) { return !i.read; }));
    }
    std::filesystem::path file_path() const { return std::filesystem::path(dir_) / "reading_list.tsv"; }

    // Tabs and line breaks would break the file format; very long titles are cut on a character boundary.
    static std::string clean_title(const std::string& in) {
        std::string out;
        out.reserve(std::min(in.size(), kMaxTitle));
        for (char c : in) out.push_back((c == '\t' || c == '\n' || c == '\r') ? ' ' : c);
        if (out.size() > kMaxTitle) {
            size_t cut = kMaxTitle;
            while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
            out.resize(cut);
        }
        return out;
    }

private:
    const ReadingItem* find(const std::string& url) const {
        for (const auto& i : items_) if (i.url == url) return &i;
        return nullptr;
    }
    ReadingItem* find_mut(const std::string& url) {
        for (auto& i : items_) if (i.url == url) return &i;
        return nullptr;
    }

    enum class FileState { Missing, Read, Unreadable };

    // Reads the three files into `out` (expected empty). Up to 2 * kMaxItems: two windows may each have added some.
    FileState load(std::vector<ReadingItem>& out) const {
        std::error_code ec;
        const std::filesystem::file_status st = std::filesystem::status(file_path(), ec);
        if (st.type() == std::filesystem::file_type::not_found) return FileState::Missing;
        if (!std::filesystem::is_regular_file(st)) return FileState::Unreadable;
        std::ifstream in(file_path());
        if (!in) return FileState::Unreadable;
        std::unordered_set<std::string> seen;
        std::string line;
        while (std::getline(in, line) && out.size() < 2 * kMaxItems) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t1 = line.find('\t');
            if (t1 == std::string::npos) continue;
            const size_t t2 = line.find('\t', t1 + 1);
            if (t2 == std::string::npos) continue;
            const size_t t3 = line.find('\t', t2 + 1);
            if (t3 == std::string::npos) continue;
            ReadingItem item;
            item.url = line.substr(0, t1);
            item.title = clean_title(line.substr(t1 + 1, t2 - t1 - 1));
            const std::string when = line.substr(t2 + 1, t3 - t2 - 1);
            const std::string flag = line.substr(t3 + 1);
            char* end = nullptr;
            item.added = std::strtoll(when.c_str(), &end, 10);
            if (when.empty() || *end != '\0' || item.added < 0) continue;
            if (flag != "0" && flag != "1") continue;
            item.read = flag == "1";
            if (!is_savable_url(item.url) || !seen.insert(item.url).second) continue;
            if (item.title.empty()) item.title = item.url;
            out.push_back(std::move(item));
        }
        if (in.bad()) return FileState::Unreadable;
        load_words(out);
        load_offline(out);
        return FileState::Read;
    }

    // reading_offline.tsv: "<url>\t<path>" lines; missing or damaged lines mean "no offline copy".
    void load_offline(std::vector<ReadingItem>& out) const {
        std::ifstream in(offline_list_path());
        std::string line;
        std::unordered_map<std::string, std::string> by_url;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t = line.find('\t');
            if (t == std::string::npos || t + 1 >= line.size()) continue;
            by_url[line.substr(0, t)] = line.substr(t + 1);
        }
        std::error_code ec;
        for (auto& i : out) {
            auto it = by_url.find(i.url);
            if (it == by_url.end()) continue;
            // The data folder was renamed: a copy recorded in the older folder is taken from this one when it is here.
            const std::filesystem::path recorded(it->second);
            const std::filesystem::path here = std::filesystem::path(dir_) / "reading_offline" / recorded.filename();
            const bool moved = recorded.parent_path().filename() == "reading_offline" && recorded != here &&
                               std::filesystem::is_regular_file(here, ec);
            i.offline_path = moved ? here.string() : it->second;
        }
    }

    // reading_words.tsv: "<url>\t<words>" lines; a missing or damaged file just means "not known" (0).
    void load_words(std::vector<ReadingItem>& out) const {
        std::ifstream in(words_path());
        std::string line;
        std::unordered_map<std::string, int> by_url;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t = line.rfind('\t');
            if (t == std::string::npos) continue;
            char* end = nullptr;
            const std::string num = line.substr(t + 1);
            const long long w = std::strtoll(num.c_str(), &end, 10);
            if (num.empty() || *end != '\0' || w <= 0 || w > 10000000) continue;
            by_url[line.substr(0, t)] = static_cast<int>(w);
        }
        for (auto& i : out) {
            auto it = by_url.find(i.url);
            if (it != by_url.end()) i.words = it->second;
        }
    }

    // Written to a temporary file first and renamed over the old one, so a crash never leaves half a list.
    static bool replace_file(const std::filesystem::path& dest, const std::string& content) {
        std::error_code ec;
        std::filesystem::path tmp = dest;
        tmp += ".tmp";
        if (!platform::write_private_file(tmp, content)) { std::filesystem::remove(tmp, ec); return false; }
        platform::atomic_replace_file(tmp, dest, ec);
        if (!ec) return true;
        std::filesystem::remove(tmp, ec);
        return false;
    }

    // A side list with nothing in it has no file.
    static void save_side(const std::filesystem::path& dest, const std::string& content) {
        std::error_code ec;
        if (content.empty()) std::filesystem::remove(dest, ec);
        else replace_file(dest, content);
    }

    // Three-way combine by address: `base` is the list as this window last saw it, `here` its list now, `file` the list
    // on disk. New entries come first (newest first), the others keep the file's order.
    static std::vector<ReadingItem> combine(const std::vector<ReadingItem>& base, const std::vector<ReadingItem>& here,
                                            const std::vector<ReadingItem>& file) {
        auto index = [](const std::vector<ReadingItem>& v) {
            std::unordered_map<std::string, const ReadingItem*> m;
            for (const auto& i : v) m.emplace(i.url, &i);
            return m;
        };
        const auto was = index(base), mine = index(here), theirs = index(file);
        std::vector<ReadingItem> fresh, kept;
        // Only here: kept when new; one that was in `base` has been removed by another window.
        for (const auto& h : here) if (!was.count(h.url) && !theirs.count(h.url)) fresh.push_back(h);
        for (const auto& f : file) {
            const auto b = was.find(f.url);
            const auto h = mine.find(f.url);
            ReadingItem item = f;
            if (b == was.end()) {
                if (h != mine.end()) {  // added in both
                    if (item.words == 0) item.words = h->second->words;
                    if (item.offline_path.empty()) item.offline_path = h->second->offline_path;
                }
                fresh.push_back(std::move(item));
            } else if (h != mine.end()) {  // not here but in `base`: removed by this window
                const ReadingItem& old = *b->second;
                const ReadingItem& now = *h->second;
                if (now.title != old.title) item.title = now.title;
                if (now.read != old.read) item.read = now.read;
                if (now.words != old.words) item.words = now.words;
                if (now.offline_path != old.offline_path) item.offline_path = now.offline_path;
                kept.push_back(std::move(item));
            }
        }
        std::stable_sort(fresh.begin(), fresh.end(), [](const ReadingItem& a, const ReadingItem& b) { return a.added > b.added; });
        fresh.insert(fresh.end(), kept.begin(), kept.end());
        return fresh;
    }

    // Reads the files again, combines them with this window's changes and writes the result. Replaces items_: no
    // reference, pointer or iterator into it survives this call. Nothing changes when it returns false.
    bool save() {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        const platform::FolderLock lock(dir_);
        std::vector<ReadingItem> file;
        const FileState state = load(file);
        if (state == FileState::Unreadable) return false;
        std::vector<ReadingItem> merged = state == FileState::Missing ? items_ : combine(base_, items_, file);
        std::string list, words, offline;
        for (const auto& i : merged) {
            list += i.url + '\t' + i.title + '\t' + std::to_string(i.added) + '\t' + (i.read ? '1' : '0') + '\n';
            if (i.words > 0) words += i.url + '\t' + std::to_string(i.words) + '\n';
            if (!i.offline_path.empty()) offline += i.url + '\t' + i.offline_path + '\n';
        }
        if (!replace_file(file_path(), list)) return false;
        save_side(words_path(), words);
        save_side(offline_list_path(), offline);
        items_ = merged;
        base_ = std::move(merged);
        return true;
    }

    std::string dir_;
    std::vector<std::string> evicted_offline_;
    std::vector<ReadingItem> items_;
    std::vector<ReadingItem> base_;  // items_ as last read from or written to the files
};

}  // namespace horeyeus
