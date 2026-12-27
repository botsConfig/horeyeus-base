#pragma once
// The downloads list kept across restarts (Settings -> General, off by default): <data root>/downloads.tsv, one
// download per line, readable by its owner only. Downloads of isolated and Tor tabs are never written. Every window
// is its own process with its own list: a save reads the setting and the file again, keeps the lines other windows
// wrote and never brings back a row another window removed.

#include "config.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace horeyeus::download_log {

inline constexpr size_t kMaxEntries = 200;
inline constexpr size_t kMaxFileBytes = 4u * 1024 * 1024;  // a larger file is not one this browser wrote
inline constexpr size_t kMaxAddress = 8192;
inline constexpr const char* kInterrupted = "failed: PEROW was closed before it finished";

struct Entry {
    std::string key;    // "<process id>-<download id>" of the window that made it; set once
    long long pid = 0;  // the owning process while the download runs, else 0
    DownloadItemInfo item;
};
using Keys = std::map<uint64_t, std::string>;  // download id in this window -> key in the file
using Alive = std::function<bool(long long)>;

inline std::filesystem::path path(const std::string& data_root) { return std::filesystem::path(data_root) / "downloads.tsv"; }

inline bool may_write(const UserConfig& cfg) { return cfg.remember_downloads && !cfg.tor_whole_browser; }

inline bool process_alive(long long pid) {
#if defined(_WIN32)
    (void)pid;  // the list is only kept on Linux
    return false;
#else
    if (pid <= 0 || pid > 0x7fffffffLL) return false;
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

// ==================== TEXT FORM ====================
inline std::string escape(const std::string& v) {
    std::string out;
    out.reserve(v.size());
    for (char c : v) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

inline std::string unescape(const std::string& v) {
    std::string out;
    out.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 >= v.size()) { out.push_back(v[i]); continue; }
        const char n = v[++i];
        out.push_back(n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n);
    }
    return out;
}

// Only http and https addresses are kept, without a user name or password; anything else becomes empty.
inline std::string clean_address(const std::string& url) {
    std::string head = url.substr(0, 8);
    for (auto& c : head) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const size_t start = head.rfind("https://", 0) == 0 ? 8 : head.rfind("http://", 0) == 0 ? 7 : 0;
    if (!start) return "";
    size_t end = url.find_first_of("/?#\\", start);
    if (end == std::string::npos) end = url.size();
    std::string out = url;
    if (end > start) {
        const size_t at = url.rfind('@', end - 1);
        if (at != std::string::npos && at >= start) out.erase(start, at + 1 - start);
    }
    return out.size() > kMaxAddress ? std::string() : out;
}

inline bool parse_number(const std::string& v, uint64_t& out) {
    if (v.empty() || v.size() > 18) return false;
    out = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + static_cast<uint64_t>(c - '0');
    }
    return true;
}

// Every good line as stored, oldest first; a damaged line is skipped and a key that appears twice is kept once.
inline std::vector<Entry> parse(const std::string& text) {
    std::vector<Entry> out;
    if (text.size() > kMaxFileBytes) return out;
    std::map<std::string, size_t> seen;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        size_t from = 0;
        for (;;) {
            const size_t tab = line.find('\t', from);
            f.push_back(line.substr(from, tab == std::string::npos ? std::string::npos : tab - from));
            if (tab == std::string::npos || f.size() > 7) break;
            from = tab + 1;
        }
        if (f.size() != 7) continue;  // key, status, pid, bytes, name, address, path
        Entry e;
        e.key = f[0];
        e.item.status = unescape(f[1]);
        uint64_t pid = 0;
        const bool key_ok = !e.key.empty() && e.key.size() <= 64 && e.key.find_first_not_of("0123456789-") == std::string::npos;
        const bool status_ok = e.item.status == "completed" || e.item.status == "canceled" || e.item.status == "downloading" ||
                               e.item.status.rfind("failed", 0) == 0;
        if (!key_ok || !status_ok || !parse_number(f[2], pid) || !parse_number(f[3], e.item.bytes)) continue;
        e.pid = static_cast<long long>(pid);
        e.item.filename = unescape(f[4]);
        e.item.url = clean_address(unescape(f[5]));
        e.item.dest_path = unescape(f[6]);
        const auto it = seen.find(e.key);
        if (it != seen.end()) out[it->second] = e;
        else { seen[e.key] = out.size(); out.push_back(e); }
    }
    return out;
}

inline std::string line_of(const Entry& e) {
    return e.key + "\t" + escape(e.item.status) + "\t" + std::to_string(e.pid) + "\t" + std::to_string(e.item.bytes) + "\t" +
           escape(e.item.filename) + "\t" + escape(clean_address(e.item.url)) + "\t" + escape(e.item.dest_path) + "\n";
}

// The file contents; at most kMaxEntries lines and kMaxFileBytes, the oldest (first) go first.
inline std::string serialize(const std::vector<Entry>& entries) {
    std::vector<std::string> lines;
    size_t size = 0;
    for (auto it = entries.rbegin(); it != entries.rend() && lines.size() < kMaxEntries; ++it) {
        std::string line = line_of(*it);
        if (size + line.size() > kMaxFileBytes) break;
        size += line.size();
        lines.push_back(std::move(line));
    }
    std::string out;
    out.reserve(size);
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) out += *it;
    return out;
}

// The entries of this window's list, private downloads left out. A download without a key gets one here.
inline std::vector<Entry> entries_of(const std::vector<DownloadItemInfo>& items, const std::set<uint64_t>& private_ids, Keys& keys,
                                     long long pid) {
    std::set<std::string> used;
    for (const auto& k : keys) used.insert(k.second);
    std::vector<Entry> out;
    for (const auto& d : items) {
        if (private_ids.count(d.id)) continue;
        std::string& key = keys[d.id];
        if (key.empty()) {
            // A process id can come back after a restart, so a key loaded from the file is never taken again.
            const std::string base = std::to_string(pid) + "-" + std::to_string(d.id);
            key = base;
            for (int n = 2; used.count(key); ++n) key = base + "-" + std::to_string(n);
            used.insert(key);
        }
        out.push_back({key, d.status == "downloading" ? pid : 0, d});
    }
    return out;
}

inline std::string to_text(const std::vector<DownloadItemInfo>& items, const std::set<uint64_t>& private_ids) {
    Keys keys;
    return serialize(entries_of(items, private_ids, keys, platform::current_pid()));
}

// What a window lists after a start: ids from first_id on, oldest first. A download whose process is gone failed; one
// still running in another window is left out until that window has finished it.
inline std::vector<Entry> from_text(const std::string& text, uint64_t first_id, const Alive& is_alive) {
    std::vector<Entry> out;
    for (Entry& e : parse(text)) {
        if (e.item.status == "downloading") {
            if (is_alive && is_alive(e.pid)) continue;
            e.item.status = kInterrupted;
        }
        e.pid = 0;
        out.push_back(std::move(e));
    }
    if (out.size() > kMaxEntries) out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(kMaxEntries));
    for (Entry& e : out) {
        e.item.id = first_id++;
        e.item.progress = e.item.status == "completed" ? 1.0 : 0.0;
    }
    return out;
}

// The new file: lines of other windows (unknown keys) stay, a known key that left this window's list goes, this
// window's entries replace their old lines or are added in their own order. No key is ever there twice.
inline std::vector<Entry> merge(const std::vector<Entry>& from_file, const std::vector<Entry>& own, const std::set<std::string>& known_keys) {
    std::set<std::string> listed;
    for (const auto& e : own) listed.insert(e.key);
    std::vector<Entry> out;
    std::set<std::string> taken;
    for (const auto& e : from_file) {
        if (known_keys.count(e.key) && !listed.count(e.key)) continue;
        if (taken.insert(e.key).second) out.push_back(e);
    }
    size_t at = out.size();  // walking own entries newest first: a new one goes right before the next newer one
    for (auto it = own.rbegin(); it != own.rend(); ++it) {
        if (taken.insert(it->key).second) {
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), *it);
            continue;
        }
        for (size_t i = 0; i < out.size(); ++i)
            if (out[i].key == it->key) { out[i] = *it; at = i; break; }
    }
    if (out.size() > kMaxEntries) out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(kMaxEntries));
    return out;
}

// ==================== FILE ====================
inline std::string read_file(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return "";
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size > kMaxFileBytes) return "";
    std::ifstream in(file, std::ios::binary);
    if (!in) return "";
    std::string text(static_cast<size_t>(size), '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(in.gcount()));
    return text;
}

// One window at a time between reading and writing the file (a lock on the folder itself; no extra file).
struct FolderLock {
#if !defined(_WIN32)
    int fd = -1;
    explicit FolderLock(const std::string& dir) : fd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {
        for (int i = 0; fd >= 0 && i < 50 && ::flock(fd, LOCK_EX | LOCK_NB) != 0; ++i) ::usleep(2000);  // never hangs the window
    }
    ~FolderLock() { if (fd >= 0) ::close(fd); }
#else
    explicit FolderLock(const std::string&) {}
#endif
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;
};

struct Window {
    Keys keys;                                // every key this window has loaded or written
    std::map<std::string, std::string> seen;  // key -> its line as this window last read or wrote it
    std::set<std::string> gone;               // rows another window removed: maybe still on this screen, not written again
    std::set<uint64_t> never;                 // downloads first seen while whole-browser Tor was on: not written later either
};

// The setting as config.ini says now: every window is a process, and another one may have switched it.
inline bool stored_setting(const std::string& data_root) {
    UserConfig on_disk;
    on_disk.load((std::filesystem::path(data_root) / "config.ini").string());
    return on_disk.remember_downloads;
}

inline void remove_files(const std::string& data_root) {
    std::error_code ec;
    std::filesystem::remove(path(data_root), ec);
    std::filesystem::remove(std::filesystem::path(path(data_root).string() + ".tmp"), ec);
}

inline void forget(const std::string& data_root) {
    const FolderLock lock(data_root);  // not between another window's read of the setting and its write
    remove_files(data_root);
}

struct Loaded {
    std::vector<DownloadItemInfo> items;
    Keys keys;
    std::map<std::string, std::string> seen;
};

inline Loaded load(const std::string& data_root, uint64_t first_id) {
    const long long self = platform::current_pid();
    // Nothing of this window runs yet, so a line carrying its own process id is left over from an earlier one.
    const Alive alive = [self](long long pid) { return pid != self && process_alive(pid); };
    Loaded out;
    for (Entry& e : from_text(read_file(path(data_root)), first_id, alive)) {
        out.keys[e.item.id] = e.key;
        out.seen[e.key] = line_of(e);
        out.items.push_back(std::move(e.item));
    }
    return out;
}

// Writes this window's list. With the setting off in config.ini nothing is written and the file goes. Else a row is
// kept when the file still has it, or this window added or changed it since it last read or wrote the file; a row
// this window removed is taken out. With add_new false (whole-browser Tor) rows are only ever taken out.
inline bool save(const std::string& data_root, const std::vector<DownloadItemInfo>& items, const std::set<uint64_t>& private_ids,
                 Window& w, bool add_new = true) {
    std::error_code ec;
    std::filesystem::create_directories(data_root, ec);
    const FolderLock lock(data_root);
    const std::filesystem::path file = path(data_root);
    const std::vector<Entry> rows = entries_of(items, private_ids, w.keys, platform::current_pid());
    if (!stored_setting(data_root)) {
        for (const auto& e : rows) w.seen[e.key] = line_of(e);  // on screen only: not written if it comes back on
        remove_files(data_root);
        return true;
    }
    const std::vector<Entry> before = parse(read_file(file));
    std::set<std::string> stored, listed, removed;
    for (const auto& e : before) stored.insert(e.key);
    std::vector<Entry> own;
    for (const auto& e : rows) {
        listed.insert(e.key);
        const auto last = w.seen.find(e.key);
        if (last != w.seen.end() && last->second == line_of(e) && !stored.count(e.key)) w.gone.insert(e.key);
        else own.push_back(e);
    }
    for (const auto& k : w.keys)
        if (!listed.count(k.second)) removed.insert(k.second);
    std::vector<Entry> after;
    if (add_new) {
        after = merge(before, own, removed);
        for (const auto& e : own) { w.seen[e.key] = line_of(e); w.gone.erase(e.key); }
    } else {
        for (const auto& e : before)
            if (!removed.count(e.key)) after.push_back(e);
        if (after.size() == before.size()) return true;
    }
    if (after.empty() && !std::filesystem::exists(file, ec)) return true;
    return platform::write_private_file(file, serialize(after));
}

// ==================== ONE WINDOW ====================
// At the start of a window: the saved list comes back, or (setting off) any leftover file goes.
inline void open(Window& w, const UserConfig& cfg, const std::string& data_root, std::vector<DownloadItemInfo>& list, uint64_t& next_id) {
    if (!cfg.remember_downloads) { forget(data_root); return; }
    Loaded l = load(data_root, next_id);
    next_id += l.items.size();
    list = std::move(l.items);
    w.keys = std::move(l.keys);
    w.seen = std::move(l.seen);
}

// After every change of the list's state (not the progress ticks).
inline void changed(Window& w, UserConfig& cfg, const std::string& data_root, const std::vector<DownloadItemInfo>& list,
                    const std::set<uint64_t>& private_ids) {
    if (cfg.tor_whole_browser)
        for (const auto& d : list)
            if (!w.keys.count(d.id)) w.never.insert(d.id);
    cfg.remember_downloads = stored_setting(data_root);  // the switch shows the truth
    cfg.adopt("remember_downloads");
    std::set<uint64_t> skip = private_ids;
    skip.insert(w.never.begin(), w.never.end());
    save(data_root, list, skip, w, may_write(cfg));
}

// The switch was used in this window. Off (called before the file goes): note what other windows had removed. On:
// the rows on this screen are saved again, except those.
inline void switched(Window& w, bool on, const std::string& data_root) {
    if (on) {
        for (auto it = w.seen.begin(); it != w.seen.end();)
            it = w.gone.count(it->first) ? std::next(it) : w.seen.erase(it);
        return;
    }
    const FolderLock lock(data_root);
    std::error_code ec;
    if (!std::filesystem::exists(path(data_root), ec)) return;
    std::set<std::string> stored;
    for (const auto& e : parse(read_file(path(data_root)))) stored.insert(e.key);
    for (const auto& s : w.seen)
        if (!stored.count(s.first)) w.gone.insert(s.first);
}

// Set by the window: called when the switch is used, so switching on saves the list on screen without waiting for the
// next download.
inline std::function<void(bool)>& on_switched() {
    static std::function<void(bool)> f;
    return f;
}

}  // namespace horeyeus::download_log
