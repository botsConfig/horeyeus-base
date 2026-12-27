#pragma once
// Import browsing data (bookmarks, history and saved passwords) from other installed browsers.
//
// Two browser families are supported:
//   - Chromium family (Chrome, Chromium, Brave, Edge, Vivaldi, Opera): bookmarks from the `Bookmarks`
//     JSON file, history from the `History` SQLite DB, logins from the `Login Data` SQLite DB.
//   - Firefox family (Firefox, LibreWolf, Floorp, Zen): bookmarks and history from `places.sqlite`.
//
// SQLite is loaded at runtime (dlopen "libsqlite3.so.0" / ".dylib" / "sqlite3.dll"); it is NOT a build
// dependency. The source DB is copied to a throwaway temp file before reading, so a running browser that
// holds a lock on its own database does not block the import.
//
// Passwords: only the Linux Chromium path can decrypt in place (OpenSSL AES-128-CBC with the key from the
// login keyring, or the fixed "peanuts" key for v10 blobs). Everywhere else, and for every Firefox profile,
// passwords come in through the browser's exported passwords CSV (import_passwords_csv). Imported passwords
// are written into the encrypted PEROW vault, which only exists on Linux, so password import is a no-op
// on macOS and Windows.

#include "bookmarks.hpp"
#include "passkeys.hpp"
#include "platform.hpp"
#include "privacy_manager.hpp"
#include "vault.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#if defined(__linux__)
#include <openssl/evp.h>
#endif

namespace horeyeus::data_import {

namespace fs = std::filesystem;

// ==================== TYPES ====================
enum class Family { Chromium, Firefox };

struct SourceProfile {
    Family family = Family::Chromium;
    std::string browser;       // "Google Chrome", "Firefox", ...
    std::string profile_label; // "Default", "roman", ...
    fs::path dir;              // the profile directory
    bool has_bookmarks = false;
    bool has_history = false;
    bool has_passwords = false; // a logins DB exists (decryptable only on Linux Chromium)
};

struct ImportedBookmark {
    std::string url;
    std::string title;
};

struct ImportedLogin {
    std::string host;
    std::string username;
    std::string password;
};

struct ImportResult {
    size_t bookmarks = 0;
    size_t history = 0;
    size_t passwords = 0;
    size_t passwords_skipped = 0; // encrypted entries that could not be decrypted here
    size_t bookmarks_duplicates = 0;  // bookmarks that were already saved (left untouched, not counted as imports)
    size_t bookmarks_skipped = 0;     // links that are not http/https/ftp/file or are malformed
    std::string folder;               // bookmark folder the imported links went into ("" = none)
    std::string error;            // non-empty => nothing was imported
    std::string note;             // advisory, e.g. "use CSV export for the rest"
};

// ==================== SQLITE RUNTIME LOADER ====================
// Minimal subset of the SQLite C API, bound with dlopen so SQLite is not a link-time dependency.
class Sqlite {
public:
    static constexpr int kOk = 0;
    static constexpr int kRow = 100;
    static constexpr int kOpenReadonly = 0x00000001;

    using sqlite3 = void;
    using sqlite3_stmt = void;

    static const Sqlite& api() {
        static const Sqlite s;
        return s;
    }

    bool ok() const { return ok_; }

    int (*open_v2)(const char*, sqlite3**, int, const char*) = nullptr;
    int (*prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**) = nullptr;
    int (*step)(sqlite3_stmt*) = nullptr;
    const unsigned char* (*column_text)(sqlite3_stmt*, int) = nullptr;
    const void* (*column_blob)(sqlite3_stmt*, int) = nullptr;
    int (*column_bytes)(sqlite3_stmt*, int) = nullptr;
    long long (*column_int64)(sqlite3_stmt*, int) = nullptr;
    int (*finalize)(sqlite3_stmt*) = nullptr;
    int (*close)(sqlite3*) = nullptr;
    // Optional (not needed for reading): sqlite3_exec, used by tests to build fixture databases.
    int (*exec)(sqlite3*, const char*, void*, void*, char**) = nullptr;

private:
    bool ok_ = false;

    Sqlite() {
#if defined(_WIN32)
        HMODULE h = LoadLibraryA("winsqlite3.dll");
        if (!h) h = LoadLibraryA("sqlite3.dll");
        if (!h) return;
        open_v2 = reinterpret_cast<decltype(open_v2)>(GetProcAddress(h, "sqlite3_open_v2"));
        prepare_v2 = reinterpret_cast<decltype(prepare_v2)>(GetProcAddress(h, "sqlite3_prepare_v2"));
        step = reinterpret_cast<decltype(step)>(GetProcAddress(h, "sqlite3_step"));
        column_text = reinterpret_cast<decltype(column_text)>(GetProcAddress(h, "sqlite3_column_text"));
        column_blob = reinterpret_cast<decltype(column_blob)>(GetProcAddress(h, "sqlite3_column_blob"));
        column_bytes = reinterpret_cast<decltype(column_bytes)>(GetProcAddress(h, "sqlite3_column_bytes"));
        column_int64 = reinterpret_cast<decltype(column_int64)>(GetProcAddress(h, "sqlite3_column_int64"));
        finalize = reinterpret_cast<decltype(finalize)>(GetProcAddress(h, "sqlite3_finalize"));
        close = reinterpret_cast<decltype(close)>(GetProcAddress(h, "sqlite3_close"));
        exec = reinterpret_cast<decltype(exec)>(GetProcAddress(h, "sqlite3_exec"));
        ok_ = open_v2 && prepare_v2 && step && column_text && column_blob && column_bytes &&
              column_int64 && finalize && close;
#else
#if defined(__APPLE__)
        const char* names[] = {"libsqlite3.dylib", "libsqlite3.0.dylib"};
#else
        const char* names[] = {"libsqlite3.so.0", "libsqlite3.so"};
#endif
        void* h = nullptr;
        for (const char* n : names) {
            h = dlopen(n, RTLD_NOW | RTLD_LOCAL);
            if (h) break;
        }
        if (!h) return;  // intentionally never dlclose'd
        open_v2 = reinterpret_cast<decltype(open_v2)>(dlsym(h, "sqlite3_open_v2"));
        prepare_v2 = reinterpret_cast<decltype(prepare_v2)>(dlsym(h, "sqlite3_prepare_v2"));
        step = reinterpret_cast<decltype(step)>(dlsym(h, "sqlite3_step"));
        column_text = reinterpret_cast<decltype(column_text)>(dlsym(h, "sqlite3_column_text"));
        column_blob = reinterpret_cast<decltype(column_blob)>(dlsym(h, "sqlite3_column_blob"));
        column_bytes = reinterpret_cast<decltype(column_bytes)>(dlsym(h, "sqlite3_column_bytes"));
        column_int64 = reinterpret_cast<decltype(column_int64)>(dlsym(h, "sqlite3_column_int64"));
        finalize = reinterpret_cast<decltype(finalize)>(dlsym(h, "sqlite3_finalize"));
        close = reinterpret_cast<decltype(close)>(dlsym(h, "sqlite3_close"));
        exec = reinterpret_cast<decltype(exec)>(dlsym(h, "sqlite3_exec"));
        ok_ = open_v2 && prepare_v2 && step && column_text && column_blob && column_bytes &&
              column_int64 && finalize && close;
#endif
    }
};

// UTF-8 form of a path for SQLite and for display (path::string() is the ANSI code page on Windows, which
// garbles or throws on a profile folder with non-ANSI characters).
inline std::string path_utf8(const fs::path& p) {
#if defined(_WIN32)
    const auto u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
#else
    return p.string();
#endif
}

// Copy one file for reading. fs::copy_file first; on Windows a browser that is running may hold the file with a
// sharing mode that makes CopyFile fail, so a second attempt opens it with every share flag and streams the bytes.
// Returns false and fills `why` (human text) when the file could not be copied.
inline bool copy_for_reading(const fs::path& from, const fs::path& to, std::string& why) {
    std::error_code ec;
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (!ec) return true;
#if defined(_WIN32)
    HANDLE h = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        bool ok = static_cast<bool>(out);
        char buf[64 * 1024];
        DWORD got = 0;
        while (ok && ReadFile(h, buf, sizeof(buf), &got, nullptr) && got > 0) {
            out.write(buf, static_cast<std::streamsize>(got));
            ok = static_cast<bool>(out);
        }
        out.close();
        CloseHandle(h);
        if (ok && !out.fail()) return true;
    }
    why = "the file is locked by the other browser. Close that browser completely and try again";
#else
    why = ec.message();
#endif
    return false;
}

// Copy a SQLite DB (and its -wal/-shm sidecars) to a throwaway temp file so a running browser's lock does
// not block reading, then run `row` for every row of `query`. `stmt` is passed to `row` to read columns.
// Returns false when SQLite is unavailable or the DB cannot be opened/copied/queried; then `error` (when given)
// holds a short human reason.
inline bool with_query(const fs::path& db, const std::string& query,
                       const std::function<void(Sqlite::sqlite3_stmt*)>& row, std::string* error = nullptr) {
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const Sqlite& sq = Sqlite::api();
    if (!sq.ok()) return fail("the system SQLite library is not available");
    std::error_code ec;
    if (!fs::exists(db, ec)) return fail(path_utf8(db.filename()) + " was not found");

    // pid + process-wide counter: unique across sequential and concurrent calls (a stack address is not).
    static std::atomic<unsigned long long> counter{0};
    const fs::path tmp = platform::temp_root_dir() /
                         ("perow-import-" + std::to_string(platform::current_pid()) + "-" +
                          std::to_string(counter.fetch_add(1)) + ".sqlite");
    auto with_suffix = [](fs::path p, const char* suf) { p += suf; return p; };

    // Armed before the first copy so a partial/failed copy is removed on every return path.
    struct TempCleaner {
        fs::path p;
        ~TempCleaner() {
            std::error_code e;
            fs::remove(p, e);
            for (const char* suf : {"-wal", "-shm"}) {
                fs::path side = p;
                side += suf;
                fs::remove(side, e);
            }
        }
    } cleaner{tmp};

    std::string why;
    if (!copy_for_reading(db, tmp, why)) return fail("could not read " + path_utf8(db.filename()) + ": " + why);
    for (const char* suf : {"-wal", "-shm"}) {
        const fs::path side = with_suffix(db, suf);
        std::error_code e2;
        std::string ignored;
        if (fs::exists(side, e2)) copy_for_reading(side, with_suffix(tmp, suf), ignored);
    }

    Sqlite::sqlite3* conn = nullptr;
    if (sq.open_v2(path_utf8(tmp).c_str(), &conn, Sqlite::kOpenReadonly, nullptr) != Sqlite::kOk || !conn) {
        if (conn) sq.close(conn);
        return fail(path_utf8(db.filename()) + " could not be opened");
    }
    Sqlite::sqlite3_stmt* stmt = nullptr;
    bool opened = sq.prepare_v2(conn, query.c_str(), -1, &stmt, nullptr) == Sqlite::kOk && stmt;
    if (opened) {
        while (sq.step(stmt) == Sqlite::kRow) row(stmt);
        sq.finalize(stmt);
    }
    sq.close(conn);
    return opened ? true : fail(path_utf8(db.filename()) + " is not in the expected format");
}

inline std::string col_text(Sqlite::sqlite3_stmt* stmt, int i) {
    const unsigned char* p = Sqlite::api().column_text(stmt, i);
    return p ? std::string(reinterpret_cast<const char*>(p)) : std::string();
}

// ==================== PROFILE DETECTION ====================
// Where to look: home-like roots (HOME, or LOCALAPPDATA and APPDATA on Windows) plus, on Linux, the XDG config
// directory when it is not the default ~/.config. Tests pass their own roots.
struct SearchRoots {
    std::vector<fs::path> homes;
    fs::path xdg_config;  // empty = not set
};

inline std::vector<fs::path> home_candidates() {
    std::vector<fs::path> roots;
#if defined(_WIN32)
    const char* local = std::getenv("LOCALAPPDATA");
    const char* roaming = std::getenv("APPDATA");
    if (local && *local) roots.emplace_back(local);
    if (roaming && *roaming) roots.emplace_back(roaming);
#else
    const char* home = std::getenv("HOME");
    if (home && *home) roots.emplace_back(home);
#endif
    return roots;
}

inline SearchRoots default_search_roots() {
    SearchRoots r;
    r.homes = home_candidates();
#if defined(__linux__)
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg && fs::path(xdg).is_absolute()) r.xdg_config = xdg;
#endif
    return r;
}

// Chromium "user data" directories per installed browser, relative to a home/appdata root.
inline std::vector<std::pair<std::string, fs::path>> chromium_user_data_dirs(const SearchRoots& roots) {
    std::vector<std::pair<std::string, fs::path>> out;
    auto push = [&](const std::string& name, const fs::path& p) {
        std::error_code ec;
        if (!fs::exists(p, ec)) return;
        for (const auto& e : out)
            if (e.second == p) return;
        out.emplace_back(name, p);
    };
    auto add = [&](const std::string& name, const fs::path& rel) {
        for (const auto& root : roots.homes) push(name, root / rel);
    };
    #if defined(_WIN32)
    add("Google Chrome", fs::path("Google") / "Chrome" / "User Data");
    add("Google Chrome Beta", fs::path("Google") / "Chrome Beta" / "User Data");
    add("Chromium", fs::path("Chromium") / "User Data");
    add("Brave", fs::path("BraveSoftware") / "Brave-Browser" / "User Data");
    add("Microsoft Edge", fs::path("Microsoft") / "Edge" / "User Data");
    add("Vivaldi", fs::path("Vivaldi") / "User Data");
    add("Thorium", fs::path("Thorium") / "User Data");
    add("Opera", fs::path("Opera Software") / "Opera Stable");
    add("Opera GX", fs::path("Opera Software") / "Opera GX Stable");
#elif defined(__APPLE__)
    const fs::path as = fs::path("Library") / "Application Support";
    add("Google Chrome", as / "Google" / "Chrome");
    add("Google Chrome Beta", as / "Google" / "Chrome Beta");
    add("Chromium", as / "Chromium");
    add("Brave", as / "BraveSoftware" / "Brave-Browser");
    add("Microsoft Edge", as / "Microsoft Edge");
    add("Vivaldi", as / "Vivaldi");
    add("Thorium", as / "Thorium");
    add("Arc", as / "Arc" / "User Data");
    add("Opera", as / "com.operasoftware.Opera");
    add("Opera GX", as / "com.operasoftware.OperaGX");
#else
    // Config-relative: ~/.config, and $XDG_CONFIG_HOME when it points somewhere else.
    auto add_cfg = [&](const std::string& name, const fs::path& rel) {
        if (!roots.xdg_config.empty()) push(name, roots.xdg_config / rel);
        add(name, fs::path(".config") / rel);
    };
    add_cfg("Google Chrome", "google-chrome");
    add_cfg("Google Chrome Beta", "google-chrome-beta");
    add_cfg("Chromium", "chromium");
    add_cfg("Brave", fs::path("BraveSoftware") / "Brave-Browser");
    add_cfg("Microsoft Edge", "microsoft-edge");
    add_cfg("Vivaldi", "vivaldi");
    add_cfg("Thorium", "thorium");
    add_cfg("Opera", "opera");
    // Snap and Flatpak locations
    add("Chromium", fs::path("snap") / "chromium" / "common" / "chromium");
    const fs::path var_app = fs::path(".var") / "app";
    add("Google Chrome", var_app / "com.google.Chrome" / "config" / "google-chrome");
    add("Brave", var_app / "com.brave.Browser" / "config" / "BraveSoftware" / "Brave-Browser");
    add("Chromium", var_app / "org.chromium.Chromium" / "config" / "chromium");
    add("Microsoft Edge", var_app / "com.microsoft.Edge" / "config" / "microsoft-edge");
    add("Vivaldi", var_app / "com.vivaldi.Vivaldi" / "config" / "vivaldi");
    add("Opera", var_app / "com.opera.Opera" / "config" / "opera");
#endif
    return out;
}
inline std::vector<std::pair<std::string, fs::path>> chromium_user_data_dirs() {
    return chromium_user_data_dirs(default_search_roots());
}

// Firefox-family profile root directories (each contains one or more profile subdirs).
inline std::vector<std::pair<std::string, fs::path>> firefox_roots(const SearchRoots& roots) {
    std::vector<std::pair<std::string, fs::path>> out;
    auto add = [&](const std::string& name, const fs::path& rel) {
        for (const auto& root : roots.homes) {
            fs::path p = root / rel;
            std::error_code ec;
            if (!fs::exists(p, ec)) continue;
            bool known = false;
            for (const auto& e : out) known = known || e.second == p;
            if (!known) out.emplace_back(name, p);
        }
    };
#if defined(_WIN32)
    add("Firefox", fs::path("Mozilla") / "Firefox" / "Profiles");
    add("LibreWolf", fs::path("librewolf") / "Profiles");
    add("Floorp", fs::path("Floorp") / "Profiles");
    add("Zen", fs::path("zen") / "Profiles");
#elif defined(__APPLE__)
    const fs::path as = fs::path("Library") / "Application Support";
    add("Firefox", as / "Firefox" / "Profiles");
    add("LibreWolf", as / "LibreWolf" / "Profiles");
    add("Floorp", as / "Floorp" / "Profiles");
    add("Zen", as / "zen" / "Profiles");
#else
    add("Firefox", fs::path(".mozilla") / "firefox");
    if (!roots.xdg_config.empty()) {
        const fs::path p = roots.xdg_config / "mozilla" / "firefox";
        std::error_code ec;
        if (fs::exists(p, ec)) out.emplace_back("Firefox", p);
    }
    add("Firefox", fs::path(".config") / "mozilla" / "firefox");
    add("LibreWolf", fs::path(".librewolf"));
    add("Floorp", fs::path(".floorp"));
    add("Zen", fs::path(".zen"));
    add("Firefox", fs::path("snap") / "firefox" / "common" / ".mozilla" / "firefox");
    add("Firefox", fs::path(".var") / "app" / "org.mozilla.firefox" / ".mozilla" / "firefox");
#endif
    return out;
}
inline std::vector<std::pair<std::string, fs::path>> firefox_roots() { return firefox_roots(default_search_roots()); }

// Immediate sub-directories of `dir`, sorted. Never throws (error_code overloads only).
inline std::vector<fs::path> list_subdirs(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    const fs::directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2) && !e2) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Reads a whole regular file (at most `max_bytes`). False when it is not a regular file, is too large or cannot be
// read; never throws (reading a directory through a stream throws on some libraries).
inline bool read_small_file(const fs::path& file, size_t max_bytes, std::string& out, const char** why = nullptr) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || ec) return fail("is not a regular file");
    const auto size = fs::file_size(file, ec);
    if (ec) return fail("could not be read");
    if (size > max_bytes) return fail("is too large");
    try {
        std::ifstream in(file, std::ios::binary);
        if (!in) return fail("could not be opened (is the other browser running?)");
        out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    } catch (...) {
        return fail("could not be read");
    }
    return true;
}

// Chromium: profile display names live in "<user data>/Local State" at profile.info_cache.<dir>.name.
inline bool load_json_file(const fs::path& file, passkeys::Json& root) {
    std::string text;
    if (!read_small_file(file, 64 * 1024 * 1024, text)) return false;
    return passkeys::JsonParser(text, 200).parse(root) && root.is_object();
}

inline std::string chromium_profile_name(const passkeys::Json& local_state, const std::string& dir_name) {
    const passkeys::Json* profile = local_state.find("profile");
    const passkeys::Json* cache = profile && profile->is_object() ? profile->find("info_cache") : nullptr;
    const passkeys::Json* entry = cache && cache->is_object() ? cache->find(dir_name) : nullptr;
    const passkeys::Json* name = entry && entry->is_object() ? entry->find("name") : nullptr;
    if (name && name->is_string()) {
        std::string n;
        for (unsigned char c : name->string)
            if (c >= 0x20 && c != 0x7f) n.push_back(static_cast<char>(c));
        while (!n.empty() && n.back() == ' ') n.pop_back();
        while (!n.empty() && n.front() == ' ') n.erase(n.begin());
        if (!n.empty() && n.size() <= 80) return n;
    }
    return dir_name;
}

// Firefox names profile folders "<8 random characters>.<name>". Without a known display name the part after the salt
// is shown ("2zwoKjc3.Profile 3" -> "Profile 3"); anything that does not look salted is returned unchanged.
inline std::string strip_firefox_salt(const std::string& dir_name) {
    if (dir_name.size() > 9 && dir_name[8] == '.') {
        for (size_t i = 0; i < 8; ++i)
            if (!std::isalnum(static_cast<unsigned char>(dir_name[i]))) return dir_name;
        return dir_name.substr(9);
    }
    return dir_name;
}

// Last component of a profile path from profiles.ini or the profile-group database (relative like "Profiles/x.y",
// absolute, with forward or back slashes).
inline std::string firefox_path_leaf(std::string path) {
    while (!path.empty() && (path.back() == '/' || path.back() == '\\')) path.pop_back();
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// Firefox: profile display names come from the "Profile Groups/<store>.sqlite" database of newer Firefox (the names
// shown in its profile manager) and from "Name=" / "Path=" pairs in profiles.ini. Returns profile directory name ->
// display name; the profile-group names come first so they win.
inline std::vector<std::pair<std::string, std::string>> firefox_profile_names(const fs::path& root) {
    std::vector<std::pair<std::string, std::string>> out;
    const fs::path bases[] = {root, root.parent_path()};

    for (const fs::path& base : bases) {
        const fs::path groups = base / "Profile Groups";
        std::error_code ec;
        if (!fs::is_directory(groups, ec)) continue;
        fs::directory_iterator it(groups, fs::directory_options::skip_permission_denied, ec);
        const fs::directory_iterator end;
        std::vector<fs::path> dbs;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (it->is_regular_file(e2) && !e2 && it->path().extension() == ".sqlite") dbs.push_back(it->path());
        }
        std::sort(dbs.begin(), dbs.end());
        for (const fs::path& db : dbs) {
            with_query(db, "SELECT path, name FROM Profiles",
                       [&](Sqlite::sqlite3_stmt* s) {
                           const std::string leaf = firefox_path_leaf(col_text(s, 0));
                           std::string name = col_text(s, 1);
                           if (!leaf.empty() && !name.empty() && name.size() <= 200) out.emplace_back(leaf, std::move(name));
                       });
        }
        if (!out.empty()) break;
    }

    for (const fs::path& ini : {root / "profiles.ini", root.parent_path() / "profiles.ini"}) {
        std::ifstream in(ini, std::ios::binary);
        if (!in) continue;
        std::string line, name, path;
        bool found = false;
        auto flush = [&]() {
            if (!name.empty() && !path.empty()) {
                out.emplace_back(firefox_path_leaf(path), name);
                found = true;
            }
            name.clear();
            path.clear();
        };
        size_t lines = 0;
        while (std::getline(in, line) && ++lines < 2000) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && line[0] == '[') { flush(); continue; }
            if (line.compare(0, 5, "Name=") == 0) name = line.substr(5);
            else if (line.compare(0, 5, "Path=") == 0) path = line.substr(5);
        }
        flush();
        if (found) break;
    }
    return out;
}

inline std::vector<SourceProfile> detect_profiles(const SearchRoots& roots) {
    std::vector<SourceProfile> out;
    std::error_code ec;

    auto add_chromium = [&](const std::string& browser, const fs::path& dir, const std::string& label) {
        SourceProfile p;
        p.family = Family::Chromium;
        p.browser = browser;
        p.profile_label = label;
        p.dir = dir;
        p.has_bookmarks = fs::exists(dir / "Bookmarks", ec);
        p.has_history = fs::exists(dir / "History", ec);
        p.has_passwords = fs::exists(dir / "Login Data", ec);
        if (p.has_bookmarks || p.has_history || p.has_passwords) out.push_back(std::move(p));
    };

    for (const auto& [name, user_data] : chromium_user_data_dirs(roots)) {
        passkeys::Json local_state;
        const bool have_names = load_json_file(user_data / "Local State", local_state);
        // Opera keeps one profile directly in its data directory instead of in Default / Profile N.
        add_chromium(name, user_data, "Default");
        for (const fs::path& sub : list_subdirs(user_data)) {
            const std::string leaf = path_utf8(sub.filename());
            if (leaf != "Default" && leaf.rfind("Profile ", 0) != 0) continue;
            add_chromium(name, sub, have_names ? chromium_profile_name(local_state, leaf) : leaf);
        }
    }

    for (const auto& [name, root] : firefox_roots(roots)) {
        const auto names = firefox_profile_names(root);
        for (const fs::path& sub : list_subdirs(root)) {
            if (!fs::exists(sub / "places.sqlite", ec)) continue;
            SourceProfile p;
            p.family = Family::Firefox;
            p.browser = name;
            const std::string leaf = path_utf8(sub.filename());
            p.profile_label = strip_firefox_salt(leaf);
            for (const auto& n : names)
                if (n.first == leaf) { p.profile_label = n.second; break; }
            p.dir = sub;
            p.has_bookmarks = true;
            p.has_history = true;
            p.has_passwords = fs::exists(sub / "logins.json", ec);  // decryptable only via CSV here
            out.push_back(std::move(p));
        }
    }
    return out;
}
inline std::vector<SourceProfile> detect_profiles() { return detect_profiles(default_search_roots()); }

// ==================== BOOKMARK READERS ====================
inline void collect_chromium_bookmarks(const passkeys::Json& node, std::vector<ImportedBookmark>& out) {
    if (node.is_object()) {
        const passkeys::Json* type = node.find("type");
        if (type && type->is_string() && type->string == "url") {
            const passkeys::Json* url = node.find("url");
            const passkeys::Json* name = node.find("name");
            if (url && url->is_string() && !url->string.empty())
                out.push_back({url->string, name && name->is_string() ? name->string : std::string()});
        }
        const passkeys::Json* children = node.find("children");
        if (children && children->is_array())
            for (const auto& c : children->items) collect_chromium_bookmarks(c, out);
    }
}

// Chromium Bookmarks file. `error` (optional) is set when the file exists but cannot be used; a profile without
// a Bookmarks file simply has no bookmarks.
inline std::vector<ImportedBookmark> read_chromium_bookmarks(const fs::path& profile_dir, std::string* error = nullptr) {
    std::vector<ImportedBookmark> out;
    std::error_code ec;
    const fs::path file = profile_dir / "Bookmarks";
    if (!fs::exists(file, ec)) return out;
    auto fail = [&](const char* why) {
        if (error) *error = std::string("the Bookmarks file ") + why;
        return out;
    };
    std::string text;
    const char* why = nullptr;
    if (!read_small_file(file, 64 * 1024 * 1024, text, &why)) return fail(why ? why : "could not be read");
    passkeys::Json root;
    if (!passkeys::JsonParser(text, 200).parse(root) || !root.is_object()) return fail("is not valid");
    const passkeys::Json* roots = root.find("roots");
    if (roots && roots->is_object())
        for (const auto& [key, val] : roots->members) collect_chromium_bookmarks(val, out);
    return out;
}

inline std::vector<ImportedBookmark> read_firefox_bookmarks(const fs::path& profile_dir, std::string* error = nullptr) {
    std::vector<ImportedBookmark> out;
    with_query(profile_dir / "places.sqlite",
               "SELECT p.url, b.title FROM moz_bookmarks b JOIN moz_places p ON b.fk = p.id "
               "WHERE b.type = 1 AND p.url IS NOT NULL "
               // A tag is a folder under the tags root holding one entry per tagged page: not a bookmark of its own.
               "AND b.parent NOT IN (SELECT t.id FROM moz_bookmarks t WHERE t.parent = "
               "(SELECT r.id FROM moz_bookmarks r WHERE r.guid = 'tags________'))",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (!url.empty() && url.rfind("place:", 0) != 0) out.push_back({url, col_text(s, 1)});
               },
               error);
    return out;
}

// ==================== HISTORY READERS ====================
// History keeps only http(s) pages that were really visited and are not hidden, newest kMaxImportedHistory of them,
// returned oldest first (PrivacyManager::import_history expects that order).
constexpr size_t kMaxImportedHistory = 50000;

inline bool is_http_url(const std::string& url) {
    auto starts = [&](const char* pre) {
        const size_t n = std::strlen(pre);
        if (url.size() < n) return false;
        for (size_t i = 0; i < n; ++i)
            if (std::tolower(static_cast<unsigned char>(url[i])) != pre[i]) return false;
        return true;
    };
    return starts("http://") || starts("https://");
}

inline std::vector<std::string> read_chromium_history(const fs::path& profile_dir, std::string* error = nullptr) {
    std::vector<std::string> out;
    with_query(profile_dir / "History",
               "SELECT url FROM (SELECT url, last_visit_time FROM urls "
               "WHERE hidden = 0 AND last_visit_time > 0 AND (url LIKE 'http://%' OR url LIKE 'https://%') "
               "ORDER BY last_visit_time DESC LIMIT " + std::to_string(kMaxImportedHistory) + ") ORDER BY last_visit_time ASC",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (is_http_url(url)) out.push_back(std::move(url));
               },
               error);
    return out;
}

inline std::vector<std::string> read_firefox_history(const fs::path& profile_dir, std::string* error = nullptr) {
    std::vector<std::string> out;
    with_query(profile_dir / "places.sqlite",
               "SELECT url FROM (SELECT url, last_visit_date FROM moz_places "
               "WHERE hidden = 0 AND url IS NOT NULL AND last_visit_date IS NOT NULL "
               "AND (url LIKE 'http://%' OR url LIKE 'https://%') "
               "ORDER BY last_visit_date DESC LIMIT " + std::to_string(kMaxImportedHistory) + ") ORDER BY last_visit_date ASC",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (is_http_url(url)) out.push_back(std::move(url));
               },
               error);
    return out;
}

// ==================== PASSWORD CSV ====================
// Parse one record from a browser's exported passwords CSV. Columns vary, but every exporter includes
// `url`, `username` and `password` headers; we locate them by name. Handles quoted fields with embedded
// commas, quotes ("") and newlines.
inline std::vector<ImportedLogin> parse_passwords_csv(const std::string& csv) {
    std::vector<ImportedLogin> out;
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool in_quotes = false;
    for (size_t i = 0; i < csv.size(); ++i) {
        const char c = csv[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < csv.size() && csv[i + 1] == '"') { field.push_back('"'); ++i; }
                else in_quotes = false;
            } else {
                field.push_back(c);
            }
        } else if (c == '"') {
            in_quotes = true;
        } else if (c == ',') {
            row.push_back(std::move(field));
            field.clear();
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < csv.size() && csv[i + 1] == '\n') ++i;
            row.push_back(std::move(field));
            field.clear();
            if (row.size() > 1 || !row[0].empty()) rows.push_back(std::move(row));
            row.clear();
        } else {
            field.push_back(c);
        }
    }
    if (!field.empty() || !row.empty()) {
        row.push_back(std::move(field));
        rows.push_back(std::move(row));
    }
    if (rows.empty()) return out;
    // Strip a UTF-8 BOM (Excel/Edge exports) so the first header still matches.
    if (!rows[0].empty() && rows[0][0].compare(0, 3, "\xEF\xBB\xBF") == 0) rows[0][0].erase(0, 3);

    int url_col = -1, user_col = -1, pass_col = -1;
    for (size_t i = 0; i < rows[0].size(); ++i) {
        std::string h = rows[0][i];
        while (!h.empty() && std::isspace(static_cast<unsigned char>(h.back()))) h.pop_back();
        size_t lead = 0;
        while (lead < h.size() && std::isspace(static_cast<unsigned char>(h[lead]))) ++lead;
        h.erase(0, lead);
        std::transform(h.begin(), h.end(), h.begin(), [](unsigned char ch) { return std::tolower(ch); });
        if (url_col < 0 && (h == "url" || h == "origin" || h == "login_uri" || h == "website"))
            url_col = static_cast<int>(i);
        else if (user_col < 0 && (h == "username" || h == "user name" || h == "login" || h == "login_username"))
            user_col = static_cast<int>(i);
        else if (pass_col < 0 && (h == "password" || h == "login_password")) pass_col = static_cast<int>(i);
    }
    if (pass_col < 0) {  // not a recognizable passwords CSV
        for (auto& r : rows) for (auto& f : r) Vault::wipe(f);
        return out;
    }

    for (size_t r = 1; r < rows.size(); ++r) {
        const auto& cells = rows[r];
        auto at = [&](int c) -> std::string {
            return c >= 0 && c < static_cast<int>(cells.size()) ? cells[c] : std::string();
        };
        ImportedLogin login{at(url_col), at(user_col), at(pass_col)};
        if (!login.password.empty() || !login.username.empty()) out.push_back(std::move(login));
    }
    for (auto& r : rows) for (auto& f : r) Vault::wipe(f);  // drop the plaintext copies of the passwords
    return out;
}

// ==================== LINUX CHROMIUM PASSWORD DECRYPTION ====================
#if defined(__linux__)
namespace detail {

// Look up the Chromium "Safe Storage" secret from the login keyring via libsecret (dlopen'd). Returns
// empty when libsecret or the keyring entry is unavailable (then only v10/"peanuts" blobs decrypt).
inline std::string chromium_keyring_secret(const std::string& app_attr) {
    struct SchemaAttribute { const char* name; int type; };
    struct Schema {
        const char* name;
        int flags;
        SchemaAttribute attributes[32];
        int reserved;
        void* r1; void* r2; void* r3; void* r4; void* r5; void* r6; void* r7;
    };
    using LookupFn = char* (*)(const Schema*, void*, void**, ...);
    using FreeFn = void (*)(char*);

    static void* h = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!h) return {};
    static auto lookup = reinterpret_cast<LookupFn>(dlsym(h, "secret_password_lookup_sync"));
    static auto pfree = reinterpret_cast<FreeFn>(dlsym(h, "secret_password_free"));
    if (!lookup || !pfree) return {};

    Schema schema{};
    schema.name = "chrome_libsecret_os_crypt_password_v2";
    schema.flags = 0;
    schema.attributes[0] = {"application", 0};
    schema.attributes[1] = {nullptr, 0};

    // error out-param is optional; passing NULL avoids leaking a GError we cannot free here.
    char* secret = lookup(&schema, nullptr, nullptr, "application", app_attr.c_str(), nullptr);
    if (!secret) return {};
    std::string out(secret);
    pfree(secret);
    return out;
}

inline const char* keyring_app_attr(const std::string& browser) {
    if (browser.find("Brave") != std::string::npos) return "brave";
    if (browser.find("Edge") != std::string::npos) return "chromium";  // Edge uses the chromium attr on Linux
    if (browser.find("Chromium") != std::string::npos) return "chromium";
    if (browser.find("Vivaldi") != std::string::npos) return "vivaldi";
    if (browser.find("Opera") != std::string::npos) return "chromium";
    if (browser.find("Thorium") != std::string::npos) return "chromium";
    return "chrome";
}

// PBKDF2-HMAC-SHA1(secret, "saltysalt", 1, 16) -> AES-128 key, as Chromium derives it on Linux.
inline bool derive_key(const std::string& secret, unsigned char out[16]) {
    static const unsigned char salt[] = {'s', 'a', 'l', 't', 'y', 's', 'a', 'l', 't'};
    return PKCS5_PBKDF2_HMAC_SHA1(secret.data(), static_cast<int>(secret.size()), salt, sizeof(salt), 1,
                                  16, out) == 1;
}

// Decrypt one Chromium `password_value` blob. v10/v11 prefix + AES-128-CBC, IV = 16 bytes of 0x20.
inline bool decrypt_blob(const std::string& blob, const unsigned char key[16], std::string& out) {
    if (blob.size() < 3) return false;
    const std::string prefix = blob.substr(0, 3);
    if (prefix != "v10" && prefix != "v11") return false;  // plaintext or unknown scheme
    const std::string ct = blob.substr(3);
    if (ct.empty() || ct.size() % 16 != 0) return false;
    unsigned char iv[16];
    std::memset(iv, ' ', sizeof(iv));
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    std::string plain(ct.size() + 16, '\0');  // EVP needs room for inl + one block
    int len = 0, total = 0;
    bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, key, iv) == 1 &&
              EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(&plain[0]), &len,
                                reinterpret_cast<const unsigned char*>(ct.data()),
                                static_cast<int>(ct.size())) == 1;
    if (ok) { total = len; ok = EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(&plain[0]) + len, &len) == 1; }
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) { Vault::wipe(plain); return false; }
    total += len;
    plain.resize(total);
    out = std::move(plain);
    return true;
}

}  // namespace detail

// Read and decrypt Chromium logins on Linux. `skipped` counts entries that stayed encrypted (keyring
// unavailable), which the caller surfaces as "export a CSV for the rest".
inline std::vector<ImportedLogin> read_chromium_logins(const SourceProfile& profile, size_t& skipped,
                                                       std::string* error = nullptr) {
    std::vector<ImportedLogin> out;
    skipped = 0;
    std::string secret = detail::chromium_keyring_secret(detail::keyring_app_attr(profile.browser));

    unsigned char key_keyring[16], key_peanuts[16];
    const bool have_keyring = !secret.empty() && detail::derive_key(secret, key_keyring);
    const bool have_peanuts = detail::derive_key("peanuts", key_peanuts);

    with_query(profile.dir / "Login Data",
               "SELECT origin_url, username_value, password_value FROM logins",
               [&](Sqlite::sqlite3_stmt* s) {
                   const std::string url = col_text(s, 0);
                   const std::string user = col_text(s, 1);
                   // SQLite requires column_blob() before column_bytes() for a blob.
                   const void* p = Sqlite::api().column_blob(s, 2);
                   const int n = Sqlite::api().column_bytes(s, 2);
                   if (n <= 0 || !p) return;
                   const std::string blob(reinterpret_cast<const char*>(p), static_cast<size_t>(n));
                   std::string pass;
                   bool ok = false;
                   // v10 = fixed "peanuts" key, v11 = keyring key. A v11 blob is never retried with the
                   // wrong key: a bad key passes the PKCS7 check ~1/256 of the time and would import garbage.
                   if (blob.size() >= 3) {
                       const std::string prefix = blob.substr(0, 3);
                       if (prefix == "v11" && have_keyring) ok = detail::decrypt_blob(blob, key_keyring, pass);
                       else if (prefix == "v10" && have_peanuts) ok = detail::decrypt_blob(blob, key_peanuts, pass);
                   }
                   if (ok && !pass.empty()) out.push_back({url, user, std::move(pass)});
                   else { Vault::wipe(pass); ++skipped; }
               },
               error);
    Vault::wipe(secret);
    std::memset(key_keyring, 0, sizeof(key_keyring));
    std::memset(key_peanuts, 0, sizeof(key_peanuts));
    return out;
}
#endif  // __linux__

// ==================== BOOKMARK WRITING ====================
// Only these links are worth keeping as bookmarks: javascript:, data:, chrome://, about: and so on are dropped.
inline bool is_importable_link(const std::string& url) {
    if (url.empty() || url.size() > 2048) return false;
    for (unsigned char c : url)
        if (c < 0x20 || c == 0x7f) return false;
    auto starts = [&](const char* pre) {
        const size_t n = std::strlen(pre);
        if (url.size() <= n) return false;
        for (size_t i = 0; i < n; ++i)
            if (std::tolower(static_cast<unsigned char>(url[i])) != pre[i]) return false;
        return true;
    };
    return starts("http://") || starts("https://") || starts("ftp://") || starts("file://");
}

constexpr size_t kMaxImportedBookmarks = 5000;  // every add rewrites the bookmark file, so keep one run bounded

struct BookmarkStats {
    size_t added = 0;       // new bookmarks created
    size_t duplicates = 0;  // already saved (same address, ignoring http/https, www, trailing slash, #fragment)
    size_t skipped = 0;     // unsupported or malformed links, and links beyond the per-run limit
};

// Adds new links into `folder` ("" = top level). Existing bookmarks are never changed (no title overwrite, no move).
inline BookmarkStats add_bookmarks(BookmarkManager& bm, const std::vector<ImportedBookmark>& list,
                                   const std::string& folder) {
    BookmarkStats st;
    std::string folder_ok;
    if (!BookmarkManager::normalize_folder_name(folder, folder_ok)) folder_ok.clear();
    for (const ImportedBookmark& b : list) {
        if (!is_importable_link(b.url)) { ++st.skipped; continue; }
        if (bm.find_equivalent(b.url)) { ++st.duplicates; continue; }
        if (st.added >= kMaxImportedBookmarks) { ++st.skipped; continue; }
        if (!bm.add_or_update_page(b.url, b.title)) { ++st.skipped; continue; }
        if (!folder_ok.empty()) bm.move_to_folder(b.url, folder_ok);
        ++st.added;
    }
    return st;
}

// "Imported 42 bookmarks, 3 duplicates skipped" (+ ", 2 unsupported links skipped").
inline std::string bookmark_stats_text(const BookmarkStats& st) {
    auto plural = [](size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };
    std::string t = "Imported " + plural(st.added, "bookmark", "bookmarks");
    if (st.duplicates) t += ", " + plural(st.duplicates, "duplicate", "duplicates") + " skipped";
    if (st.skipped) t += ", " + plural(st.skipped, "unsupported link", "unsupported links") + " skipped";
    return t;
}

// Shared by all three ports: parse a Netscape bookmarks HTML export (what every browser can export), add its links
// into the folder "Imported" and return one line of text for the user. The caller refreshes its bookmark views.
inline std::string apply_bookmarks_html(const std::string& html, BookmarkManager& bm) {
    if (html.size() > 8u * 1024 * 1024) return "That file is not a bookmarks file or is larger than 8 MB.";
    const std::vector<PageBookmark> parsed = parse_netscape_bookmarks(html);
    if (parsed.empty()) return "No bookmarks found in that file. Choose the HTML file a browser exports as bookmarks.";
    std::vector<ImportedBookmark> list;
    list.reserve(parsed.size());
    for (const PageBookmark& b : parsed) list.push_back({b.url, b.title});
    BookmarkStats st = add_bookmarks(bm, list, "Imported");
    return bookmark_stats_text(st);
}

// ==================== ORCHESTRATION ====================
// One line the user can read after an import: counts, then what was skipped, then any note.
inline std::string summarize(const ImportResult& r) {
    if (!r.error.empty()) return r.error;
    std::string t = "Imported " + std::to_string(r.bookmarks) + (r.bookmarks == 1 ? " bookmark" : " bookmarks");
    if (!r.folder.empty() && r.bookmarks) t += " into the folder \"" + r.folder + "\"";
    if (r.bookmarks_duplicates) t += " (" + std::to_string(r.bookmarks_duplicates) + " already saved)";
    if (r.bookmarks_skipped) t += " (" + std::to_string(r.bookmarks_skipped) + " unsupported links skipped)";
    t += ", " + std::to_string(r.history) + " history entries, " + std::to_string(r.passwords) + " passwords";
    if (!r.note.empty()) t += ". " + r.note;
    return t;
}

// Write imported bookmarks/history into the managers. Passwords are written to the vault only when it is
// unlocked (Linux). `vault` may be null on platforms without a vault.
// A part that could not be read is reported (in `error` when nothing at all was imported, else in `note`),
// never as a silent "Imported 0".
inline ImportResult apply_import(const SourceProfile& profile, bool want_bookmarks, bool want_history,
                                 bool want_passwords, BookmarkManager& bookmarks, PrivacyManager& privacy,
                                 Vault* vault) {
    ImportResult res;
    const Sqlite& sq = Sqlite::api();
    const bool needs_sqlite = want_history || (profile.family == Family::Firefox && want_bookmarks);
    if (needs_sqlite && !sq.ok()) {
        res.error = "SQLite is not available on this system, so history and Firefox bookmarks cannot be read. "
                    "Install the system sqlite3 library, or export a bookmarks HTML file from the other browser.";
        return res;
    }
    std::vector<std::string> problems;  // "bookmarks: the Bookmarks file is not valid", ...

    if (want_bookmarks) {
        std::string err;
        std::vector<ImportedBookmark> bms = profile.family == Family::Chromium
                                                ? read_chromium_bookmarks(profile.dir, &err)
                                                : read_firefox_bookmarks(profile.dir, &err);
        if (!err.empty()) problems.push_back("Bookmarks could not be read: " + err + ".");
        const std::string folder = "Imported from " + profile.browser;
        const BookmarkStats st = add_bookmarks(bookmarks, bms, folder);
        res.bookmarks = st.added;
        res.bookmarks_duplicates = st.duplicates;
        res.bookmarks_skipped = st.skipped;
        if (st.added) res.folder = folder;
    }

    if (want_history) {
        std::string err;
        std::vector<std::string> urls = profile.family == Family::Chromium
                                            ? read_chromium_history(profile.dir, &err)
                                            : read_firefox_history(profile.dir, &err);
        if (!err.empty() && !(profile.family == Family::Chromium && !profile.has_history))
            problems.push_back("History could not be read: " + err + ".");
        res.history = privacy.import_history(urls);
    }

    if (want_passwords) {
#if defined(__linux__)
        if (!vault || !vault->unlocked()) {
            res.note = "Passwords were not imported: unlock your PEROW vault first, then import again.";
        } else if (profile.family == Family::Chromium && !sq.ok()) {
            res.note = "Passwords were not imported: the system SQLite library is not available. "
                       "Export a passwords CSV from the other browser and import that below.";
        } else if (profile.family == Family::Chromium) {
            size_t skipped = 0;
            std::string err;
            std::vector<ImportedLogin> logins = read_chromium_logins(profile, skipped, &err);
            if (!err.empty() && profile.has_passwords) problems.push_back("Passwords could not be read: " + err + ".");
            for (auto& l : logins) {
                if (vault->add(l.host, l.username, l.password).empty()) ++res.passwords;
                Vault::wipe(l.password);
            }
            res.passwords_skipped = skipped;
            if (skipped > 0)
                res.note = std::to_string(skipped) +
                           " password(s) could not be decrypted here (login keyring locked or unavailable). "
                           "Export a passwords CSV from the other browser and import that below.";
        } else {
            res.note = "Firefox passwords cannot be read directly. Export a passwords CSV from Firefox "
                       "(Settings \u2192 Passwords \u2192 Export) and import it below.";
        }
#else
        (void)vault;
        res.note = "Saved passwords cannot be read from the other browser directly on this system. "
                   "Export a passwords CSV from that browser and import it below.";
#endif
    }

    if (!problems.empty()) {
        std::string text;
        for (const auto& p : problems) text += (text.empty() ? "" : " ") + p;
        const bool imported_any = res.bookmarks || res.history || res.passwords;
        if (!imported_any && res.bookmarks_duplicates == 0) {
            res.error = text + " Nothing was imported.";
        } else {
            res.note = res.note.empty() ? text : text + " " + res.note;
        }
    }
    return res;
}

// Import logins from a pasted/loaded passwords CSV into the vault (all platforms; vault must be unlocked).
inline ImportResult apply_passwords_csv(const std::string& csv, Vault* vault) {
    ImportResult res;
    if (!vault || !vault->unlocked()) {
        res.error = "Unlock your PEROW vault first, then import the CSV.";
        return res;
    }
    std::vector<ImportedLogin> logins = parse_passwords_csv(csv);
    if (logins.empty()) {
        res.error = "No passwords found in that CSV. Make sure it is an exported passwords file with "
                    "url, username and password columns.";
        return res;
    }
    for (auto& l : logins) {
        if (vault->add(l.host, l.username, l.password).empty()) ++res.passwords;
        Vault::wipe(l.password);
    }
    return res;
}

}  // namespace horeyeus::data_import
