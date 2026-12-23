#pragma once
// Small on-disk cache of site icons for bookmarked sites only: one PNG per host under <data root>/bookmark-icons/.
// Pure C++ and std::filesystem, no GTK, so the rules (host names, file names, size cap, pruning) are unit-tested.
// Privacy: callers store an icon only for a host that has a bookmark, never for plain browsing history.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

namespace horeyeus::favicon_cache {

constexpr std::uintmax_t kMaxIconBytes = 256 * 1024;  // bigger files are not icons: reject them
constexpr int kRefreshDays = 7;                       // a saved icon is refetched after this long

// Only plain host names ever reach a file name or a URL: lower-case letters, digits, '.' and '-'.
inline bool valid_host(const std::string& host) {
    if (host.empty() || host.size() > 253) return false;
    for (char c : host) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Lower-case host of an http(s) address without "www."; "" for anything else (other schemes, IP v6, bad names).
inline std::string host_of(const std::string& url) {
    size_t i = 0;
    if (url.compare(0, 8, "https://") == 0) i = 8;
    else if (url.compare(0, 7, "http://") == 0) i = 7;
    else return "";
    size_t end = url.find_first_of("/?#", i);
    if (end == std::string::npos) end = url.size();
    std::string auth = url.substr(i, end - i);
    const size_t at = auth.rfind('@');
    if (at != std::string::npos) auth.erase(0, at + 1);
    const size_t colon = auth.find(':');
    if (colon != std::string::npos) auth.erase(colon);
    std::string host;
    host.reserve(auth.size());
    for (char c : auth) host.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
    while (!host.empty() && host.back() == '.') host.pop_back();
    if (host.compare(0, 4, "www.") == 0) host.erase(0, 4);
    return valid_host(host) ? host : "";
}

// FNV-1a 64 bit of the host as 16 hex digits: the file name, so no host text is ever part of a path.
inline std::string hash_name(const std::string& host) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : host) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    static const char* digits = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<size_t>(i)] = digits[h & 0xF];
        h >>= 4;
    }
    return out;
}

inline std::filesystem::path dir_of(const std::filesystem::path& root) { return root / "bookmark-icons"; }

// "" when the host is not a valid name.
inline std::filesystem::path path_for(const std::filesystem::path& root, const std::string& host) {
    if (!valid_host(host)) return {};
    return dir_of(root) / (hash_name(host) + ".png");
}

inline bool has(const std::filesystem::path& root, const std::string& host) {
    const auto p = path_for(root, host);
    if (p.empty()) return false;
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    return !ec && size > 0 && size <= kMaxIconBytes;
}

// True when the icon exists and was written less than `days` days ago (no need to write it again).
inline bool fresh(const std::filesystem::path& root, const std::string& host, int days = kRefreshDays) {
    if (!has(root, host)) return false;
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(path_for(root, host), ec);
    if (ec) return false;
    return std::filesystem::file_time_type::clock::now() - written < std::chrono::hours(24 * days);
}

inline bool remove(const std::filesystem::path& root, const std::string& host) {
    const auto p = path_for(root, host);
    if (p.empty()) return false;
    std::error_code ec;
    return std::filesystem::remove(p, ec) && !ec;
}

// Where a writer puts the new PNG first; commit() then moves it over the real file.
inline std::filesystem::path temp_path_for(const std::filesystem::path& root, const std::string& host) {
    auto p = path_for(root, host);
    if (!p.empty()) p += ".tmp";
    return p;
}

// Moves the finished temp file into place when it is a sane size; otherwise deletes it. Returns true when stored.
inline bool commit(const std::filesystem::path& root, const std::string& host) {
    const auto tmp = temp_path_for(root, host);
    if (tmp.empty()) return false;
    std::error_code ec;
    const auto size = std::filesystem::file_size(tmp, ec);
    if (ec || size == 0 || size > kMaxIconBytes) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    std::filesystem::rename(tmp, path_for(root, host), ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

// The PNG bytes, or false when there is no (usable) icon.
inline bool read(const std::filesystem::path& root, const std::string& host, std::string& out) {
    if (!has(root, host)) return false;
    std::ifstream in(path_for(root, host), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty() && out.size() <= kMaxIconBytes;
}

// Deletes every icon (and leftover temp file) whose host is not in `keep`. Returns how many files went.
inline size_t prune(const std::filesystem::path& root, const std::set<std::string>& keep) {
    std::set<std::string> keep_names;
    for (const auto& h : keep)
        if (valid_host(h)) keep_names.insert(hash_name(h) + ".png");
    std::error_code ec;
    size_t removed = 0;
    for (std::filesystem::directory_iterator it(dir_of(root), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const bool is_icon = name.size() == 20 && name.compare(16, 4, ".png") == 0;
        const bool is_tmp = name.size() == 24 && name.compare(16, 8, ".png.tmp") == 0;
        if (!is_icon && !is_tmp) continue;  // never touch files that are not ours
        if (is_icon && keep_names.count(name)) continue;
        std::error_code rm_ec;
        if (std::filesystem::remove(it->path(), rm_ec)) ++removed;
    }
    return removed;
}

}  // namespace horeyeus::favicon_cache
