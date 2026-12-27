// Implements BookmarkManager: tab-separated bookmark storage and editing.
#include "bookmarks.hpp"
#include "bookmark_backups.hpp"
#include "bookmark_merge.hpp"
#include "legacy_names.hpp"
#include "platform.hpp"

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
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

// Lenient cleaner for data read from disk or from an import: trims, drops control characters, cuts at
// kMaxFolderBytes on a UTF-8 boundary.
std::string clean_folder_name(const std::string& in) {
    std::string t;
    for (char c : in) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) t.push_back(' ');
        else t.push_back(c);
    }
    size_t a = 0, b = t.size();
    while (a < b && t[a] == ' ') ++a;
    while (b > a && t[b - 1] == ' ') --b;
    t = t.substr(a, b - a);
    if (t.size() > BookmarkManager::kMaxFolderBytes) {
        size_t cut = BookmarkManager::kMaxFolderBytes;
        while (cut > 0 && (static_cast<unsigned char>(t[cut]) & 0xC0) == 0x80) --cut;
        t.resize(cut);
        while (!t.empty() && t.back() == ' ') t.pop_back();
    }
    return t;
}

// One window at a time between reading and writing the file (a lock on the folder itself; no extra file). The
// pattern of download_log::FolderLock: after 100 ms it goes on without the lock.
struct FolderLock {
#if !defined(_WIN32)
    int fd = -1;
    explicit FolderLock(const std::string& dir) : fd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {
        for (int i = 0; fd >= 0 && i < 50 && ::flock(fd, LOCK_EX | LOCK_NB) != 0; ++i) ::usleep(2000);
    }
    ~FolderLock() { if (fd >= 0) ::close(fd); }
#else
    explicit FolderLock(const std::string&) {}
#endif
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;
};

// The records of a list in the format of bookmarks.tsv. A line needs three columns.
std::vector<PageBookmark> parse_tsv(const std::string& text) {
    std::vector<PageBookmark> out;
    std::set<std::string> keywords;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        auto cols = split_tsv(line);
        if (cols.size() < 3) continue;
        PageBookmark b;
        b.url = migrate_legacy_scheme(cols[0]);
        b.title = cols[1];
        b.added_at = cols[2];
        if (cols.size() >= 4) b.folder = clean_folder_name(cols[3]);
        if (cols.size() >= 5) {
            std::string kw;
            if (BookmarkManager::normalize_keyword(cols[4], kw) && !kw.empty() && keywords.insert(kw).second) b.keyword = kw;
        }
        out.push_back(std::move(b));
    }
    return out;
}

// Fields must already be free of tabs and line breaks.
std::string to_tsv(const std::vector<PageBookmark>& list) {
    std::ostringstream out;
    for (const auto& b : list) {
        out << b.url << '\t' << b.title << '\t' << b.added_at;
        // Old builds read three columns and ignore any further one, so the folder column is only written when set.
        // The keyword is a 5th column, written (after a possibly empty folder column) only when set. An older build
        // reads the first three columns and ignores the rest, so old builds still load these files but drop folders
        // and keywords the next time they save.
        if (!b.folder.empty() || !b.keyword.empty()) out << '\t' << b.folder;
        if (!b.keyword.empty()) out << '\t' << b.keyword;
        out << '\n';
    }
    return out.str();
}

std::filesystem::path list_file(const std::string& storage_dir) {
    return std::filesystem::path(storage_dir) / "bookmarks.tsv";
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
    base_.clear();
    base_text_.clear();
    last_removed_.reset();
    if (!custom_dir.empty()) {
        storage_dir_ = custom_dir;
    } else {
        storage_dir_ = platform::user_data_dir("perow");
    }

    std::error_code ec;
    fs::create_directories(storage_dir_, ec);
    load();
    return true;
}

void BookmarkManager::load() {
    // A file that cannot be read leaves both lists empty: the next save reads it again and keeps what it holds.
    if (bookmark_backups::read_file(list_file(storage_dir_), base_text_) != bookmark_backups::Read::Ok) return;
    pages_ = parse_tsv(base_text_);
    base_ = pages_;
}

bool BookmarkManager::merge_with_file(std::vector<PageBookmark>& merged, std::string& stored, std::string& before,
                                      bool& missing) const {
    const bookmark_backups::Read state = bookmark_backups::read_file(list_file(storage_dir_), stored);
    if (state == bookmark_backups::Read::Failed) return false;
    missing = state == bookmark_backups::Read::Missing;
    before = stored;
    if (missing) {  // not the same as an empty list: nothing was removed by anyone
        merged = pages_;
        return true;
    }
    // Lines no build can read would be lost with the next write: one copy of such a file is kept aside.
    const bool damaged = bookmark_backups::has_damaged_lines(stored);
    if (damaged) {
        const fs::path aside = fs::path(storage_dir_) / "bookmarks.tsv.damaged";
        std::error_code ec;
        if (!fs::exists(aside, ec)) bookmark_backups::write_whole(aside, stored);
    }
    if (stored == base_text_) {
        merged = pages_;
        return true;
    }
    std::vector<PageBookmark> disk = parse_tsv(stored);
    if (damaged || (!stored.empty() && stored.back() != '\n')) {
        bookmark_merge::add_missing(base_, disk);
        before = to_tsv(disk);
    }
    merged = bookmark_merge::merge(base_, pages_, disk);
    return true;
}

bool BookmarkManager::save_pages() {
    std::error_code ec;
    fs::create_directories(storage_dir_, ec);
    const FolderLock lock(storage_dir_);
    // As they will be read back.
    for (auto& b : pages_) {
        b.url = sanitize_field(b.url);
        b.title = sanitize_field(b.title);
        b.added_at = sanitize_field(b.added_at);
    }
    std::vector<PageBookmark> merged;
    std::string stored, before;
    bool missing = false;
    if (!merge_with_file(merged, stored, before, missing)) return false;
    const std::string text = to_tsv(merged);
    if (missing || text != stored) {
        const fs::path backups = bookmark_backups::folder(storage_dir_);
        std::string made;
        if (bookmark_backups::kAutomatic) made = bookmark_backups::before_change(backups, before, std::time(nullptr));
        // Owner-only file, replaced atomically (a crash mid-write cannot truncate the bookmarks).
        if (!bookmark_backups::write_whole(list_file(storage_dir_), text)) return false;
        if (!made.empty()) bookmark_backups::prune(backups, bookmark_backups::kKeep, made);
    }
    if (!bookmark_merge::same_list(pages_, merged)) pages_ = std::move(merged);
    base_ = pages_;
    base_text_ = text;
    return true;
}

BookmarkManager::RestoreResult BookmarkManager::restore_backup(const std::string& name) {
    RestoreResult result;
    result.status = RestoreStatus::Missing;
    if (!bookmark_backups::valid_name(name)) return result;
    const FolderLock lock(storage_dir_);
    const fs::path backups = bookmark_backups::folder(storage_dir_);
    std::string wanted;
    const bookmark_backups::Read state = bookmark_backups::read_file(backups / name, wanted);
    if (state == bookmark_backups::Read::Missing) return result;
    result.status = RestoreStatus::Unreadable;
    if (state != bookmark_backups::Read::Ok || bookmark_backups::count_bookmarks(wanted) == 0) return result;

    result.status = RestoreStatus::NotSaved;
    std::vector<PageBookmark> current;
    std::string stored, before;
    bool missing = false;
    if (!merge_with_file(current, stored, before, missing)) return result;
    std::string made;
    if (!current.empty()) {
        made = bookmark_backups::keep(backups, to_tsv(current), std::time(nullptr));
        if (made.empty()) return result;
    }
    std::vector<PageBookmark> restored = parse_tsv(wanted);
    const std::string text = to_tsv(restored);
    if (!bookmark_backups::write_whole(list_file(storage_dir_), text)) return result;

    std::set<std::string> kept;
    for (const auto& b : restored) kept.insert(b.url);
    for (const auto& b : current)
        if (!kept.count(b.url)) result.removed.push_back(b.url);
    pages_ = std::move(restored);
    base_ = pages_;
    base_text_ = text;
    last_removed_.reset();
    if (!made.empty()) bookmark_backups::prune(backups, bookmark_backups::kKeep, made);
    result.status = RestoreStatus::Done;
    result.count = pages_.size();
    return result;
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
    size_t first = pages_.size();
    for (size_t i = 0; i < pages_.size(); ++i) {
        if (pages_[i].url == url) { first = i; break; }
    }
    if (first == pages_.size()) return false;
    last_removed_ = Removed{pages_[first], first};
    pages_.erase(std::remove_if(pages_.begin(), pages_.end(),
                                [&](const PageBookmark& b) { return b.url == url; }),
                 pages_.end());
    save_pages();
    return true;
}

bool BookmarkManager::restore_last_removed() {
    if (!last_removed_) return false;
    for (const auto& b : pages_) {
        if (b.url == last_removed_->bookmark.url) return false;
    }
    PageBookmark bm = last_removed_->bookmark;
    if (!bm.keyword.empty()) {
        for (const auto& b : pages_) {
            if (b.keyword == bm.keyword) { bm.keyword.clear(); break; }
        }
    }
    const size_t at = std::min(last_removed_->index, pages_.size());
    pages_.insert(pages_.begin() + static_cast<std::ptrdiff_t>(at), std::move(bm));
    last_removed_.reset();
    save_pages();
    return true;
}

bool BookmarkManager::is_bookmarked(const std::string& url) const {
    for (const auto& b : pages_) {
        if (b.url == url) return true;
    }
    return false;
}

bool BookmarkManager::normalize_folder_name(const std::string& in, std::string& out) {
    size_t a = 0, b = in.size();
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; };
    while (a < b && is_ws(in[a])) ++a;
    while (b > a && is_ws(in[b - 1])) --b;
    const std::string t = in.substr(a, b - a);
    if (t.size() > kMaxFolderBytes) return false;
    for (char c : t) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) return false;
    }
    out = t;
    return true;
}

std::vector<std::string> BookmarkManager::folders() const {
    std::vector<std::string> out;
    for (const auto& b : pages_) {
        if (!b.folder.empty()) out.push_back(b.folder);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool BookmarkManager::move_to_folder(const std::string& url, const std::string& folder) {
    std::string name;
    if (!normalize_folder_name(folder, name)) return false;
    for (auto& b : pages_) {
        if (b.url == url) {
            b.folder = name;
            save_pages();
            return true;
        }
    }
    return false;
}

// ==================== BULK EDITS ====================
size_t BookmarkManager::move_many(const std::vector<std::string>& urls, const std::string& folder) {
    std::string name;
    if (!normalize_folder_name(folder, name)) return 0;
    const std::set<std::string> wanted(urls.begin(), urls.end());
    size_t found = 0;
    bool changed = false;
    for (auto& b : pages_) {
        if (!wanted.count(b.url)) continue;
        ++found;
        if (b.folder != name) {
            b.folder = name;
            changed = true;
        }
    }
    if (changed) save_pages();
    return found;
}

size_t BookmarkManager::remove_many(const std::vector<std::string>& urls) {
    const std::set<std::string> wanted(urls.begin(), urls.end());
    const size_t before = pages_.size();
    pages_.erase(std::remove_if(pages_.begin(), pages_.end(),
                                [&](const PageBookmark& b) { return wanted.count(b.url) != 0; }),
                 pages_.end());
    const size_t removed = before - pages_.size();
    if (removed) {
        last_removed_.reset();
        save_pages();
    }
    return removed;
}

size_t BookmarkManager::rename_folder(const std::string& from, const std::string& to) {
    std::string name;
    if (from.empty() || !normalize_folder_name(to, name) || name == from) return 0;
    size_t moved = 0;
    for (auto& b : pages_) {
        if (b.folder == from) {
            b.folder = name;
            ++moved;
        }
    }
    if (moved) save_pages();
    return moved;
}

std::string BookmarkManager::equivalence_key(const std::string& url) {
    size_t rest = 0;
    auto starts_ci = [&](const char* p) {
        const size_t n = std::char_traits<char>::length(p);
        if (url.size() < n) return false;
        for (size_t i = 0; i < n; ++i) {
            char c = url[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (c != p[i]) return false;
        }
        return true;
    };
    if (starts_ci("https://")) rest = 8;
    else if (starts_ci("http://")) rest = 7;
    else return url;  // other schemes: exact match only
    const size_t auth_end = url.find_first_of("/?#", rest);
    std::string host = url.substr(rest, auth_end == std::string::npos ? std::string::npos : auth_end - rest);
    for (char& c : host) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (host.rfind("www.", 0) == 0 && host.size() > 4) host.erase(0, 4);
    std::string tail = auth_end == std::string::npos ? std::string() : url.substr(auth_end);
    const size_t frag = tail.find('#');
    if (frag != std::string::npos) tail.erase(frag);
    const size_t q = tail.find('?');
    std::string path = q == std::string::npos ? tail : tail.substr(0, q);
    const std::string query = q == std::string::npos ? std::string() : tail.substr(q);
    if (!path.empty() && path.back() == '/') path.pop_back();
    return "web://" + host + path + query;
}

const PageBookmark* BookmarkManager::find_equivalent(const std::string& url) const {
    for (const auto& b : pages_) {
        if (b.url == url) return &b;
    }
    const std::string key = equivalence_key(url);
    for (const auto& b : pages_) {
        if (equivalence_key(b.url) == key) return &b;
    }
    return nullptr;
}

bool BookmarkManager::normalize_keyword(const std::string& in, std::string& out) {
    std::string t;
    for (char c : in) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
        t.push_back(c);
    }
    if (t.size() > kMaxKeywordChars) return false;
    out = t;
    return true;
}

bool BookmarkManager::set_keyword(const std::string& url, const std::string& keyword) {
    std::string kw;
    if (!normalize_keyword(keyword, kw)) return false;
    PageBookmark* target = nullptr;
    for (auto& b : pages_) {
        if (b.url == url) target = &b;
        else if (!kw.empty() && b.keyword == kw) return false;
    }
    if (!target) return false;
    target->keyword = kw;
    const std::string address = url;  // `url` may point into the list, which the save replaces
    save_pages();
    if (kw.empty()) return true;
    // Another window may have given the keyword to an earlier bookmark: then this one did not get it.
    for (const auto& b : pages_) {
        if (b.url == address) return b.keyword == kw;
    }
    return false;
}

std::optional<std::string> BookmarkManager::expand_keyword(const std::string& typed) const {
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    size_t a = 0, b = typed.size();
    while (a < b && is_ws(typed[a])) ++a;
    while (b > a && is_ws(typed[b - 1])) --b;
    size_t sp = a;
    while (sp < b && !is_ws(typed[sp])) ++sp;
    std::string kw;
    if (sp == a || !normalize_keyword(typed.substr(a, sp - a), kw) || kw.empty()) return std::nullopt;
    size_t r = sp;
    while (r < b && is_ws(typed[r])) ++r;
    const std::string rest = typed.substr(r, b - r);
    for (const auto& bm : pages_) {
        if (bm.keyword != kw) continue;
        if (bm.url.find("%s") == std::string::npos) {
            if (!rest.empty()) return std::nullopt;
            return bm.url;
        }
        if (rest.empty()) return std::nullopt;
        static const char* kHex = "0123456789ABCDEF";
        std::string enc;
        for (unsigned char c : rest) {
            if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') enc.push_back(static_cast<char>(c));
            else { enc.push_back('%'); enc.push_back(kHex[c >> 4]); enc.push_back(kHex[c & 15]); }
        }
        std::string out;
        for (size_t i = 0; i < bm.url.size(); ++i) {
            if (bm.url[i] == '%' && i + 1 < bm.url.size() && bm.url[i + 1] == 's') { out += enc; ++i; }
            else out.push_back(bm.url[i]);
        }
        return out;
    }
    return std::nullopt;
}

bool BookmarkManager::update(const std::string& old_url, const std::string& title, const std::string& new_url) {
    size_t a = 0, b = new_url.size();
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    while (a < b && is_ws(new_url[a])) ++a;
    while (b > a && is_ws(new_url[b - 1])) --b;
    const std::string url = new_url.substr(a, b - a);
    if (url.empty()) return false;
    for (char c : url) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) return false;
    }
    PageBookmark* target = nullptr;
    for (auto& p : pages_) {
        if (p.url == old_url) target = &p;
        else if (p.url == url) return false;
    }
    if (!target) return false;
    // A title with tabs or newlines would be flattened on save; store it the way it will be read back.
    const std::string clean_title = sanitize_field(title);
    if (!clean_title.empty()) target->title = clean_title;
    target->url = url;
    save_pages();
    return true;
}

std::string BookmarkManager::export_all_text() const {
    std::ostringstream out;
    out << "================================================================\n";
    out << "PEROW — BOOKMARKS (by roman a. s. arco)\n";
    out << "================================================================\n\n";
    out << "--- SAVED BOOKMARKS (" << pages_.size() << ") ---\n";
    for (const auto& p : pages_) {
        out << "[BOOKMARK] " << p.title << " — " << p.url << " (" << p.added_at << ")\n";
    }
    return out.str();
}

// ==================== DUPLICATE FINDER ====================
std::vector<std::vector<std::string>> find_duplicate_bookmarks(const BookmarkManager& manager) {
    std::vector<std::vector<std::string>> groups;
    std::vector<std::string> keys;  // key of each group, same index
    for (const auto& b : manager.page_bookmarks()) {
        const std::string key = BookmarkManager::equivalence_key(b.url);
        size_t g = 0;
        while (g < keys.size() && keys[g] != key) ++g;
        if (g == keys.size()) {
            keys.push_back(key);
            groups.emplace_back();
        }
        groups[g].push_back(b.url);
    }
    groups.erase(std::remove_if(groups.begin(), groups.end(),
                                [](const std::vector<std::string>& g) { return g.size() < 2; }),
                 groups.end());
    return groups;
}

// ==================== HTML BOOKMARK IMPORT ====================
namespace {

std::string ascii_lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

void append_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string decode_entities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { out.push_back(s[i]); continue; }
        const size_t semi = s.find(';', i + 1);
        if (semi == std::string::npos || semi - i > 12) { out.push_back('&'); continue; }
        const std::string name = s.substr(i + 1, semi - i - 1);
        bool done = true;
        if (name == "amp") out.push_back('&');
        else if (name == "lt") out.push_back('<');
        else if (name == "gt") out.push_back('>');
        else if (name == "quot") out.push_back('"');
        else if (name == "apos") out.push_back('\'');
        else if (name == "nbsp") out.push_back(' ');
        else if (name.size() >= 2 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            const std::string digits = name.substr(hex ? 2 : 1);
            unsigned long cp = 0;
            bool ok = !digits.empty();
            for (char c : digits) {
                int d;
                if (c >= '0' && c <= '9') d = c - '0';
                else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                else { ok = false; break; }
                cp = cp * (hex ? 16 : 10) + static_cast<unsigned long>(d);
                if (cp > 0x10FFFF) { ok = false; break; }
            }
            if (ok && cp != 0 && !(cp >= 0xD800 && cp <= 0xDFFF)) append_utf8(out, static_cast<unsigned>(cp));
            else if (ok) append_utf8(out, 0xFFFD);
            else done = false;
        } else done = false;
        if (done) i = semi;
        else out.push_back('&');
    }
    return out;
}

struct HtmlTag {
    std::string name;  // lower-case, "/" prefix for closing tags
    std::vector<std::pair<std::string, std::string>> attrs;  // lower-case name, raw value
    size_t end = std::string::npos;  // index just past the tag (or where to resume if broken)
    bool ok = false;
    const std::string* attr(const char* n) const {
        for (const auto& a : attrs) if (a.first == n) return &a.second;
        return nullptr;
    }
};

// Parses the tag starting at html[pos] == '<'. A tag that never closes or has a runaway quote is returned with
// ok=false and `end` at the next '<' (npos when there is none), so the caller can resume there.
HtmlTag parse_html_tag(const std::string& h, size_t pos) {
    HtmlTag t;
    const size_t n = h.size();
    auto broken = [&]() {
        t.ok = false;
        t.end = h.find('<', pos + 1);
        return t;
    };
    size_t i = pos + 1;
    if (i < n && h[i] == '/') { t.name = "/"; ++i; }
    const size_t name_start = i;
    while (i < n && (std::isalnum(static_cast<unsigned char>(h[i])) || h[i] == '-' || h[i] == ':')) ++i;
    if (i == name_start) return broken();
    t.name += ascii_lower(h.substr(name_start, i - name_start));
    while (true) {
        while (i < n && std::isspace(static_cast<unsigned char>(h[i]))) ++i;
        if (i >= n) return broken();
        if (h[i] == '>') { t.ok = true; t.end = i + 1; return t; }
        if (h[i] == '/') { ++i; continue; }
        if (h[i] == '<') return broken();
        const size_t an = i;
        while (i < n && !std::isspace(static_cast<unsigned char>(h[i])) && h[i] != '=' && h[i] != '>' && h[i] != '/' &&
               h[i] != '<') ++i;
        if (i == an) { ++i; continue; }
        std::string aname = ascii_lower(h.substr(an, i - an));
        std::string value;
        size_t j = i;
        while (j < n && std::isspace(static_cast<unsigned char>(h[j]))) ++j;
        if (j < n && h[j] == '=') {
            ++j;
            while (j < n && std::isspace(static_cast<unsigned char>(h[j]))) ++j;
            if (j < n && (h[j] == '"' || h[j] == '\'')) {
                const size_t close = h.find(h[j], j + 1);
                if (close == std::string::npos) return broken();
                value = h.substr(j + 1, close - j - 1);
                if (value.find('<') != std::string::npos) return broken();
                i = close + 1;
            } else {
                const size_t vs = j;
                while (j < n && !std::isspace(static_cast<unsigned char>(h[j])) && h[j] != '>' && h[j] != '<') ++j;
                value = h.substr(vs, j - vs);
                i = j;
            }
        }
        t.attrs.emplace_back(std::move(aname), std::move(value));
    }
}

// Collects text from `pos` up to (not including) the next tag that is one of the terminators; other tags are dropped.
std::string html_text_until(const std::string& h, size_t& pos, std::initializer_list<const char*> stop) {
    std::string raw;
    while (pos < h.size()) {
        if (h[pos] != '<') { raw.push_back(h[pos++]); continue; }
        const HtmlTag t = parse_html_tag(h, pos);
        if (t.ok) {
            for (const char* s : stop) if (t.name == s) return decode_entities(raw);
            pos = t.end;
        } else {
            if (t.end == std::string::npos) { pos = h.size(); break; }
            // not a tag: keep the '<' as text only when it does not start something tag-like
            pos = t.end;
        }
    }
    return decode_entities(raw);
}

std::string collapse_spaces(const std::string& s) {
    std::string out;
    bool pending = false;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f || c == ' ') { pending = !out.empty(); continue; }
        if (pending) out.push_back(' ');
        pending = false;
        out.push_back(c);
    }
    return out;
}

bool importable_url(const std::string& url) {
    const std::string low = ascii_lower(url.substr(0, 8));
    if (low.rfind("http://", 0) != 0 && low.rfind("https://", 0) != 0 && low.rfind("file:", 0) != 0) return false;
    for (char c : url) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u == 0x7f || c == '<' || c == '>') return false;
    }
    return true;
}

std::string add_date_text(const std::string& raw) {
    if (raw.empty() || raw.size() > 18) return "";
    long long v = 0;
    for (char c : raw) {
        if (c < '0' || c > '9') return "";
        v = v * 10 + (c - '0');
    }
    if (v <= 0) return "";
    if (v > 100000000000000LL) v /= 1000000;  // microseconds
    else if (v > 100000000000LL) v /= 1000;   // milliseconds
    if (v > 253402300799LL) return "";
    std::time_t t = static_cast<std::time_t>(v);
    std::tm tm_buf{};
    platform::local_time_safe(t, tm_buf);
    std::ostringstream ss;
    ss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M");
    return ss.str();
}

} // namespace

std::vector<PageBookmark> parse_netscape_bookmarks(const std::string& html) {
    std::vector<PageBookmark> out;
    std::vector<std::string> stack;  // folder name per open <DL>
    std::string pending_folder;
    bool have_pending = false;
    constexpr size_t kMaxDepth = 64;
    size_t pos = 0;
    const size_t n = html.size();
    while (pos < n) {
        const size_t lt = html.find('<', pos);
        if (lt == std::string::npos) break;
        if (html.compare(lt, 4, "<!--") == 0) {
            const size_t close = html.find("-->", lt + 4);
            if (close == std::string::npos) break;
            pos = close + 3;
            continue;
        }
        const HtmlTag tag = parse_html_tag(html, lt);
        if (!tag.ok) {
            if (tag.end == std::string::npos) break;
            pos = tag.end;
            continue;
        }
        pos = tag.end;
        if (tag.name == "h3") {
            const std::string text = html_text_until(html, pos, {"/h3", "h3", "a", "dt", "dl", "/dl"});
            pending_folder = clean_folder_name(collapse_spaces(text));
            have_pending = true;
        } else if (tag.name == "dl") {
            if (stack.size() < kMaxDepth) {
                if (have_pending) stack.push_back(pending_folder);
                else stack.push_back(stack.empty() ? std::string() : stack.back());
            }
            have_pending = false;
        } else if (tag.name == "/dl") {
            if (!stack.empty()) stack.pop_back();
            have_pending = false;
        } else if (tag.name == "a") {
            const std::string* href = tag.attr("href");
            const std::string text = html_text_until(html, pos, {"/a", "a", "dt", "dl", "/dl", "h3"});
            if (!href) continue;
            std::string url = decode_entities(*href);
            size_t a = 0, b = url.size();
            while (a < b && std::isspace(static_cast<unsigned char>(url[a]))) ++a;
            while (b > a && std::isspace(static_cast<unsigned char>(url[b - 1]))) --b;
            url = url.substr(a, b - a);
            if (!importable_url(url)) continue;
            PageBookmark bm;
            bm.url = url;
            bm.title = collapse_spaces(text);
            if (bm.title.empty()) bm.title = url;
            if (const std::string* ad = tag.attr("add_date")) bm.added_at = add_date_text(*ad);
            if (!stack.empty()) bm.folder = stack.back();
            out.push_back(std::move(bm));
        }
    }
    return out;
}

} // namespace horeyeus
