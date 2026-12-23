// Implements BookmarkManager: tab-separated bookmark storage and editing.
#include "bookmarks.hpp"
#include "platform.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace horeyeus {

namespace {

// ==================== TSV HELPERS ====================
std::vector<std::string> split_tsv(const std::string& line) {
    std::vector<std::string> cols;
    size_t start = 0;
    while (true) {
        size_t pos = line.find('\t', start);
        if (pos == std::string::npos) {
            cols.push_back(line.substr(start));
            break;
        }
        cols.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return cols;
}

} // namespace

std::string BookmarkManager::sanitize_field(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\t' || c == '\n' || c == '\r') out.push_back(' ');
        else out.push_back(c);
    }
    return out;
}

std::string BookmarkManager::now_timestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm_buf{};
    platform::local_time_safe(t, tm_buf);
    std::ostringstream ss;
    ss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M");
    return ss.str();
}

// ==================== LOAD AND SAVE ====================
bool BookmarkManager::init(const std::string& custom_dir) {
    pages_.clear();
    if (!custom_dir.empty()) {
        storage_dir_ = custom_dir;
    } else {
        storage_dir_ = platform::user_data_dir("horeyeus-base");
    }

    std::error_code ec;
    fs::create_directories(storage_dir_, ec);
    load();
    return true;
}

void BookmarkManager::load() {
    std::ifstream in(fs::path(storage_dir_) / "bookmarks.tsv");
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto cols = split_tsv(line);
        if (cols.size() < 3) continue;
        PageBookmark b;
        b.url = cols[0];
        b.title = cols[1];
        b.added_at = cols[2];
        pages_.push_back(std::move(b));
    }
}

void BookmarkManager::save_pages() const {
    std::error_code ec;
    fs::create_directories(storage_dir_, ec);
    std::ofstream out(fs::path(storage_dir_) / "bookmarks.tsv", std::ios::trunc);
    for (const auto& b : pages_) {
        out << sanitize_field(b.url) << '\t'
            << sanitize_field(b.title) << '\t'
            << sanitize_field(b.added_at) << '\n';
    }
}

// ==================== BOOKMARK EDITS ====================
bool BookmarkManager::add_or_update_page(const std::string& url, const std::string& title) {
    if (url.empty()) return false;
    for (auto& b : pages_) {
        if (b.url == url) {
            if (!title.empty()) b.title = title;
            save_pages();
            return true;
        }
    }
    PageBookmark b;
    b.url = url;
    b.title = title.empty() ? url : title;
    b.added_at = now_timestamp();
    pages_.insert(pages_.begin(), std::move(b));
    save_pages();
    return true;
}

bool BookmarkManager::remove_page(const std::string& url) {
    auto it = std::remove_if(pages_.begin(), pages_.end(),
                             [&](const PageBookmark& b) { return b.url == url; });
    if (it == pages_.end()) return false;
    pages_.erase(it, pages_.end());
    save_pages();
    return true;
}

bool BookmarkManager::is_bookmarked(const std::string& url) const {
    for (const auto& b : pages_) {
        if (b.url == url) return true;
    }
    return false;
}

std::string BookmarkManager::export_all_text() const {
    std::ostringstream out;
    out << "================================================================\n";
    out << "Prowseir — BOOKMARKS (by roman a. s. arco)\n";
    out << "================================================================\n\n";
    out << "--- SAVED BOOKMARKS (" << pages_.size() << ") ---\n";
    for (const auto& p : pages_) {
        out << "[BOOKMARK] " << p.title << " — " << p.url << " (" << p.added_at << ")\n";
    }
    return out.str();
}

} // namespace horeyeus
