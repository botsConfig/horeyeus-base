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
// are written into the encrypted Prowseir vault, which only exists on Linux, so password import is a no-op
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
        ok_ = open_v2 && prepare_v2 && step && column_text && column_blob && column_bytes &&
              column_int64 && finalize && close;
#endif
    }
};

// Copy a SQLite DB (and its -wal/-shm sidecars) to a throwaway temp file so a running browser's lock does
// not block reading, then run `row` for every row of `query`. `stmt` is passed to `row` to read columns.
// Returns false when SQLite is unavailable or the DB cannot be opened/copied.
// UTF-8 form of a path for SQLite (path::string() is the ANSI code page on Windows).
inline std::string path_utf8(const fs::path& p) {
#if defined(_WIN32)
    const auto u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
#else
    return p.string();
#endif
}

inline bool with_query(const fs::path& db, const std::string& query,
                       const std::function<void(Sqlite::sqlite3_stmt*)>& row) {
    const Sqlite& sq = Sqlite::api();
    if (!sq.ok()) return false;
    std::error_code ec;
    if (!fs::exists(db, ec)) return false;

    // pid + process-wide counter: unique across sequential and concurrent calls (a stack address is not).
    static std::atomic<unsigned long long> counter{0};
    const fs::path tmp = platform::temp_root_dir() /
                         ("horeyeus-import-" + std::to_string(platform::current_pid()) + "-" +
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

    fs::copy_file(db, tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    for (const char* suf : {"-wal", "-shm"}) {
        const fs::path side = with_suffix(db, suf);
        std::error_code e2;
        if (fs::exists(side, e2)) fs::copy_file(side, with_suffix(tmp, suf),
                                                fs::copy_options::overwrite_existing, e2);
    }

    Sqlite::sqlite3* conn = nullptr;
    if (sq.open_v2(path_utf8(tmp).c_str(), &conn, Sqlite::kOpenReadonly, nullptr) != Sqlite::kOk || !conn) {
        if (conn) sq.close(conn);
        return false;
    }
    Sqlite::sqlite3_stmt* stmt = nullptr;
    bool opened = sq.prepare_v2(conn, query.c_str(), -1, &stmt, nullptr) == Sqlite::kOk && stmt;
    if (opened) {
        while (sq.step(stmt) == Sqlite::kRow) row(stmt);
        sq.finalize(stmt);
    }
    sq.close(conn);
    return opened;
}

inline std::string col_text(Sqlite::sqlite3_stmt* stmt, int i) {
    const unsigned char* p = Sqlite::api().column_text(stmt, i);
    return p ? std::string(reinterpret_cast<const char*>(p)) : std::string();
}

// ==================== PROFILE DETECTION ====================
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

// Chromium "user data" directories per installed browser, relative to a home/appdata root.
inline std::vector<std::pair<std::string, fs::path>> chromium_user_data_dirs() {
    std::vector<std::pair<std::string, fs::path>> out;
    auto add = [&](const std::string& name, const fs::path& rel) {
        for (const auto& root : home_candidates()) {
            fs::path p = root / rel;
            std::error_code ec;
            if (fs::exists(p, ec)) out.emplace_back(name, p);
        }
    };
#if defined(_WIN32)
    add("Google Chrome", fs::path("Google") / "Chrome" / "User Data");
    add("Chromium", fs::path("Chromium") / "User Data");
    add("Brave", fs::path("BraveSoftware") / "Brave-Browser" / "User Data");
    add("Microsoft Edge", fs::path("Microsoft") / "Edge" / "User Data");
    add("Vivaldi", fs::path("Vivaldi") / "User Data");
    add("Opera", fs::path("Opera Software") / "Opera Stable");
#elif defined(__APPLE__)
    const fs::path as = fs::path("Library") / "Application Support";
    add("Google Chrome", as / "Google" / "Chrome");
    add("Chromium", as / "Chromium");
    add("Brave", as / "BraveSoftware" / "Brave-Browser");
    add("Microsoft Edge", as / "Microsoft Edge");
    add("Vivaldi", as / "Vivaldi");
    add("Opera", as / "com.operasoftware.Opera");
#else
    add("Google Chrome", fs::path(".config") / "google-chrome");
    add("Chromium", fs::path(".config") / "chromium");
    add("Brave", fs::path(".config") / "BraveSoftware" / "Brave-Browser");
    add("Microsoft Edge", fs::path(".config") / "microsoft-edge");
    add("Vivaldi", fs::path(".config") / "vivaldi");
    add("Opera", fs::path(".config") / "opera");
    // Flatpak locations
    add("Google Chrome", fs::path(".var") / "app" / "com.google.Chrome" / "config" / "google-chrome");
    add("Brave", fs::path(".var") / "app" / "com.brave.Browser" / "config" / "BraveSoftware" / "Brave-Browser");
    add("Chromium", fs::path(".var") / "app" / "org.chromium.Chromium" / "config" / "chromium");
#endif
    return out;
}

// Firefox-family profile root directories (each contains one or more profile subdirs).
inline std::vector<std::pair<std::string, fs::path>> firefox_roots() {
    std::vector<std::pair<std::string, fs::path>> out;
    auto add = [&](const std::string& name, const fs::path& rel) {
        for (const auto& root : home_candidates()) {
            fs::path p = root / rel;
            std::error_code ec;
            if (fs::exists(p, ec)) out.emplace_back(name, p);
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
    add("LibreWolf", fs::path(".librewolf"));
    add("Floorp", fs::path(".floorp"));
    add("Zen", fs::path(".zen"));
    add("Firefox", fs::path(".var") / "app" / "org.mozilla.firefox" / ".mozilla" / "firefox");
#endif
    return out;
}

inline std::vector<SourceProfile> detect_profiles() {
    std::vector<SourceProfile> out;
    std::error_code ec;

    for (const auto& [name, user_data] : chromium_user_data_dirs()) {
        for (const auto& entry : fs::directory_iterator(user_data, ec)) {
            if (ec || !entry.is_directory()) continue;
            const std::string leaf = entry.path().filename().string();
            if (leaf != "Default" && leaf.rfind("Profile ", 0) != 0) continue;
            SourceProfile p;
            p.family = Family::Chromium;
            p.browser = name;
            p.profile_label = leaf;
            p.dir = entry.path();
            p.has_bookmarks = fs::exists(entry.path() / "Bookmarks", ec);
            p.has_history = fs::exists(entry.path() / "History", ec);
            p.has_passwords = fs::exists(entry.path() / "Login Data", ec);
            if (p.has_bookmarks || p.has_history || p.has_passwords) out.push_back(std::move(p));
        }
    }

    for (const auto& [name, root] : firefox_roots()) {
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (ec || !entry.is_directory()) continue;
            const fs::path places = entry.path() / "places.sqlite";
            if (!fs::exists(places, ec)) continue;
            SourceProfile p;
            p.family = Family::Firefox;
            p.browser = name;
            p.profile_label = entry.path().filename().string();
            p.dir = entry.path();
            p.has_bookmarks = true;
            p.has_history = true;
            p.has_passwords = fs::exists(entry.path() / "logins.json", ec);  // decryptable only via CSV here
            out.push_back(std::move(p));
        }
    }
    return out;
}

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

inline std::vector<ImportedBookmark> read_chromium_bookmarks(const fs::path& profile_dir) {
    std::vector<ImportedBookmark> out;
    std::ifstream in(profile_dir / "Bookmarks", std::ios::binary);
    if (!in) return out;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.size() > 64 * 1024 * 1024) return out;
    passkeys::Json root;
    if (!passkeys::JsonParser(text, 200).parse(root) || !root.is_object()) return out;
    const passkeys::Json* roots = root.find("roots");
    if (roots && roots->is_object())
        for (const auto& [key, val] : roots->members) collect_chromium_bookmarks(val, out);
    return out;
}

inline std::vector<ImportedBookmark> read_firefox_bookmarks(const fs::path& profile_dir) {
    std::vector<ImportedBookmark> out;
    with_query(profile_dir / "places.sqlite",
               "SELECT p.url, b.title FROM moz_bookmarks b JOIN moz_places p ON b.fk = p.id "
               "WHERE b.type = 1 AND p.url IS NOT NULL",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (!url.empty() && url.rfind("place:", 0) != 0) out.push_back({url, col_text(s, 1)});
               });
    return out;
}

// ==================== HISTORY READERS ====================
inline std::vector<std::string> read_chromium_history(const fs::path& profile_dir) {
    std::vector<std::string> out;
    with_query(profile_dir / "History",
               "SELECT url FROM urls ORDER BY last_visit_time ASC",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (!url.empty()) out.push_back(std::move(url));
               });
    return out;
}

inline std::vector<std::string> read_firefox_history(const fs::path& profile_dir) {
    std::vector<std::string> out;
    with_query(profile_dir / "places.sqlite",
               "SELECT url FROM moz_places WHERE hidden = 0 AND url IS NOT NULL ORDER BY last_visit_date ASC",
               [&](Sqlite::sqlite3_stmt* s) {
                   std::string url = col_text(s, 0);
                   if (!url.empty() && url.rfind("place:", 0) != 0) out.push_back(std::move(url));
               });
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
        std::transform(h.begin(), h.end(), h.begin(), [](unsigned char ch) { return std::tolower(ch); });
        if (url_col < 0 && (h == "url" || h == "origin" || h == "login_uri")) url_col = static_cast<int>(i);
        else if (user_col < 0 && (h == "username" || h == "login" || h == "login_username"))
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
inline std::vector<ImportedLogin> read_chromium_logins(const SourceProfile& profile, size_t& skipped) {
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
               });
    Vault::wipe(secret);
    std::memset(key_keyring, 0, sizeof(key_keyring));
    std::memset(key_peanuts, 0, sizeof(key_peanuts));
    return out;
}
#endif  // __linux__

// ==================== ORCHESTRATION ====================
// Write imported bookmarks/history into the managers. Passwords are written to the vault only when it is
// unlocked (Linux). `vault` may be null on platforms without a vault.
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

    if (want_bookmarks) {
        std::vector<ImportedBookmark> bms = profile.family == Family::Chromium
                                                ? read_chromium_bookmarks(profile.dir)
                                                : read_firefox_bookmarks(profile.dir);
        for (const auto& b : bms)
            if (bookmarks.add_or_update_page(b.url, b.title)) ++res.bookmarks;
    }

    if (want_history) {
        std::vector<std::string> urls = profile.family == Family::Chromium
                                            ? read_chromium_history(profile.dir)
                                            : read_firefox_history(profile.dir);
        res.history = privacy.import_history(urls);
    }

    if (want_passwords) {
#if defined(__linux__)
        if (!vault || !vault->unlocked()) {
            res.note = "Passwords were not imported: unlock your Prowseir vault first, then import again.";
        } else if (profile.family == Family::Chromium && !sq.ok()) {
            res.note = "Passwords were not imported: the system SQLite library is not available. "
                       "Export a passwords CSV from the other browser and import that below.";
        } else if (profile.family == Family::Chromium) {
            size_t skipped = 0;
            std::vector<ImportedLogin> logins = read_chromium_logins(profile, skipped);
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
        res.note = "Saved passwords are kept only by the Linux version for now.";
#endif
    }
    return res;
}

// Import logins from a pasted/loaded passwords CSV into the vault (Linux only; vault must be unlocked).
inline ImportResult apply_passwords_csv(const std::string& csv, Vault* vault) {
    ImportResult res;
#if defined(__linux__)
    if (!vault || !vault->unlocked()) {
        res.error = "Unlock your Prowseir vault first, then import the CSV.";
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
#else
    (void)csv;
    (void)vault;
    res.error = "Saved passwords are kept only by the Linux version for now.";
#endif
    return res;
}

}  // namespace horeyeus::data_import
