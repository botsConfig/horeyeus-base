#pragma once
// Reading list ("read later"): a small saved-pages list kept next to the bookmarks file. Plain tab-separated
// text so a damaged line costs one entry, never the list. No UI calls here; the browser and the
// horeyeus://reading/ page both use this class.

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace horeyeus {

struct ReadingItem {
    std::string url;
    std::string title;
    long long added = 0;  // unix time
    bool read = false;
};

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
    bool toggle_read(const std::string& url) {
        ReadingItem* it = find_mut(url);
        if (!it) return false;
        it->read = !it->read;
        save();
        return true;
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
    }

    std::string dir_;
    std::vector<ReadingItem> items_;
};

}  // namespace horeyeus
