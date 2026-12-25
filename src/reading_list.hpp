#pragma once
// Reading list ("read later"): a small saved-pages list kept next to the bookmarks file. Plain tab-separated
// text so a damaged line costs one entry, never the list. No UI calls here; the browser and the
// horeyeus://reading/ page both use this class.

#include "port_common.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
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
        load();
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
        if (it->words != w) { it->words = w; save(); }
        return true;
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
        if (it) offline_path_out = it->offline_path;
        return remove(url);
    }
    // Offline copies (.mhtml) of saved pages. Kept in reading_offline.tsv beside the list, like the word counts.
    // An empty path clears it; a path with a tab or line break is refused.
    bool set_offline_path(const std::string& url, const std::string& path) {
        ReadingItem* it = find_mut(url);
        if (!it || path.size() > 4096 || path.find_first_of("\t\r\n") != std::string::npos) return false;
        if (it->offline_path != path) { it->offline_path = path; save(); }
        return true;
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

    void load() {
        std::ifstream in(file_path());
        std::string line;
        while (std::getline(in, line) && items_.size() < kMaxItems) {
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
            if (!is_savable_url(item.url) || contains(item.url)) continue;
            if (item.title.empty()) item.title = item.url;
            items_.push_back(std::move(item));
        }
        load_words();
        load_offline();
    }

    // reading_offline.tsv: "<url>\t<path>" lines; missing or damaged lines mean "no offline copy".
    void load_offline() {
        std::ifstream in(offline_list_path());
        std::string line;
        std::unordered_map<std::string, std::string> by_url;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t = line.find('\t');
            if (t == std::string::npos || t + 1 >= line.size()) continue;
            by_url[line.substr(0, t)] = line.substr(t + 1);
        }
        for (auto& i : items_) {
            auto it = by_url.find(i.url);
            if (it != by_url.end()) i.offline_path = it->second;
        }
    }

    void save_offline() const {
        std::error_code ec;
        const std::filesystem::path dest = offline_list_path();
        bool any = false;
        for (const auto& i : items_) if (!i.offline_path.empty()) { any = true; break; }
        if (!any) { std::filesystem::remove(dest, ec); return; }
        std::filesystem::path tmp = dest;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::trunc);
            if (!out) return;
            for (const auto& i : items_) if (!i.offline_path.empty()) out << i.url << '\t' << i.offline_path << '\n';
            out.flush();
            if (!out) { std::filesystem::remove(tmp, ec); return; }
        }
        std::filesystem::rename(tmp, dest, ec);
        if (ec) std::filesystem::remove(tmp, ec);
    }

    // reading_words.tsv: "<url>\t<words>" lines; a missing or damaged file just means "not known" (0).
    void load_words() {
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
        for (auto& i : items_) {
            auto it = by_url.find(i.url);
            if (it != by_url.end()) i.words = it->second;
        }
    }

    void save_words() const {
        std::error_code ec;
        const std::filesystem::path dest = words_path();
        bool any = false;
        for (const auto& i : items_) if (i.words > 0) { any = true; break; }
        if (!any) { std::filesystem::remove(dest, ec); return; }
        std::filesystem::path tmp = dest;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::trunc);
            if (!out) return;
            for (const auto& i : items_) if (i.words > 0) out << i.url << '\t' << i.words << '\n';
            out.flush();
            if (!out) { std::filesystem::remove(tmp, ec); return; }
        }
        std::filesystem::rename(tmp, dest, ec);
        if (ec) std::filesystem::remove(tmp, ec);
    }

    // Written to a temporary file first and renamed over the old one, so a crash never leaves half a list.
    void save() const {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        const std::filesystem::path dest = file_path();
        std::filesystem::path tmp = dest;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::trunc);
            if (!out) return;
            for (const auto& i : items_)
                out << i.url << '\t' << i.title << '\t' << i.added << '\t' << (i.read ? '1' : '0') << '\n';
            out.flush();
            if (!out) { std::filesystem::remove(tmp, ec); return; }
        }
        std::filesystem::rename(tmp, dest, ec);
        if (ec) std::filesystem::remove(tmp, ec);
        save_words();
        save_offline();
    }

    std::string dir_;
    std::vector<std::string> evicted_offline_;
    std::vector<ReadingItem> items_;
};

}  // namespace horeyeus
