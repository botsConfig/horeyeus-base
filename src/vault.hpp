#pragma once

// Prowseir password vault: one encrypted local file.
//   "HYVAULT1" | salt(16) | iv(12) | AES-256-GCM(entries JSON) + tag(16)
// Key = PBKDF2-HMAC-SHA256(master, salt, 600000); magic + salt are authenticated as AAD, every write
// uses a fresh IV. Only the key stays in memory while unlocked; entries are decrypted per call.
// File mode 0600, written as temp file + fsync + rename. Nothing here logs entries.

#include "navigation.hpp"
#include "passkeys.hpp"

#if defined(__linux__)
#include <openssl/crypto.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace horeyeus {

// ==================== VAULT ENTRY ====================
struct VaultEntry {
    std::string id;
    std::string host;  // exact host, lower case, no scheme/port/path
    std::string username;
    std::string password;
};

// ==================== VAULT ====================
class Vault {
public:
    // ==================== LIMITS AND STATIC HELPERS ====================
    static constexpr size_t kMinMasterChars = 8;
    static constexpr uint32_t kIterations = 600000;
    static constexpr size_t kMaxEntries = 5000;
    static constexpr size_t kMaxFileBytes = 16 * 1024 * 1024;

    explicit Vault(passkeys::CryptoBackend& crypto, std::filesystem::path path = default_path())
        : crypto_(crypto), path_(std::move(path)) {}
    ~Vault() { lock(); }
    Vault(const Vault&) = delete;
    Vault& operator=(const Vault&) = delete;

    static std::filesystem::path default_path() {
        return std::filesystem::path(platform::user_data_dir("horeyeus-base")) / "vault.bin";
    }

    static void wipe(std::string& s) {
#if defined(__linux__)
        if (s.capacity() > 0) {
            s.resize(s.capacity());
            OPENSSL_cleanse(&s[0], s.size());
        }
        s.clear();
#else
        passkeys::secure_wipe(s);
#endif
    }
    static void wipe(std::vector<VaultEntry>& entries) {
        for (auto& e : entries) {
            wipe(e.username);
            wipe(e.password);
        }
        entries.clear();
    }

    // "https://Example.com/login" or "example.com" -> "example.com"; "" when it is not a web host.
    static std::string normalize_host(const std::string& raw) {
        const size_t a = raw.find_first_not_of(" \t\r\n");
        if (a == std::string::npos || raw.size() > 2048) return {};
        std::string s = raw.substr(a, raw.find_last_not_of(" \t\r\n") - a + 1);
        if (s.find("://") == std::string::npos) s = "https://" + s;
        const WebAddress u = parse_web_address(s.substr(0, s.find_first_of("/?#", s.find("://") + 3)));
        return u.valid ? u.host : std::string();
    }

    // ==================== STATE AND SWITCH ====================
    bool exists() const {
        std::error_code ec;
        return std::filesystem::exists(path_, ec);
    }
    bool unlocked() const { return !key_.empty(); }

    // The built-in "Password Manager" extension. Off: locked, so nothing can be read, filled or
    // changed. The vault file is not touched.
    void set_enabled(bool on) {
        enabled_ = on;
        if (!on) lock();
    }
    bool enabled() const { return enabled_; }

    // ==================== MASTER PASSWORD AND LOCKING ====================
    // All mutating calls return "" on success, otherwise a message for the user.
    std::string create(std::string master) {
        const Wiper w{master};
        if (!enabled_) return turned_off();
        if (passkeys::utf8_length(master) < kMinMasterChars) return "Master password must be at least 8 characters";
        if (exists()) return "A vault already exists";
        passkeys::Bytes salt(16);
        passkeys::Bytes key;
        if (!crypto_.random_bytes(salt.data(), salt.size()) ||
            !crypto_.pbkdf2_sha256(master, salt, kIterations, 32, key))
            return "Cannot create the vault key";
        lock();
        key_ = key;
        salt_ = salt;
        passkeys::secure_wipe(key);
        const std::string err = save({});
        if (!err.empty()) lock();
        return err;
    }

    std::string unlock(std::string master) {
        const Wiper w{master};
        lock();
        if (!enabled_) return turned_off();
        passkeys::Bytes file;
        if (!read_file(file)) return exists() ? "Cannot read the vault file" : "No vault yet";
        if (!header_ok(file)) return "The vault file is damaged";
        const passkeys::Bytes salt(file.begin() + 8, file.begin() + 24);
        passkeys::Bytes key;
        if (!crypto_.pbkdf2_sha256(master, salt, kIterations, 32, key)) return "Cannot derive the vault key";
        key_ = key;
        salt_ = salt;
        passkeys::secure_wipe(key);
        std::vector<VaultEntry> entries;
        const bool ok = load(entries);
        wipe(entries);
        if (ok) return {};
        lock();
        return "Wrong master password or damaged vault file";
    }

    void lock() {
        if (!key_.empty()) {
#if defined(__linux__)
            OPENSSL_cleanse(key_.data(), key_.size());
#endif
            passkeys::secure_wipe(key_);
        }
        salt_.clear();
    }

    // ==================== ENTRIES ====================
    // False when locked or the file cannot be decrypted (never treat that as "empty").
    bool load(std::vector<VaultEntry>& out) const {
        wipe(out);
        if (!unlocked()) return false;
        passkeys::Bytes file;
        if (!read_file(file) || !header_ok(file)) return false;
        const passkeys::Bytes aad(file.begin(), file.begin() + 24);
        const passkeys::Bytes iv(file.begin() + 24, file.begin() + 36);
        const passkeys::Bytes ct(file.begin() + 36, file.end());
        passkeys::Bytes plain;
        if (!crypto_.aes256gcm_decrypt(key_, iv, aad, ct, plain)) return false;
        std::string text(plain.begin(), plain.end());
        passkeys::secure_wipe(plain);
        passkeys::Json j;
        const bool ok = passkeys::JsonParser(text, 4).parse(j) && j.is_array();
        wipe(text);
        if (ok) {
            for (const auto& item : j.items) {
                out.push_back({item.get_string("id"), item.get_string("host"), item.get_string("user"),
                               item.get_string("pass")});
            }
        }
        wipe_json(j);
        return ok;
    }

    std::vector<VaultEntry> list() const {
        std::vector<VaultEntry> out;
        load(out);
        return out;
    }

    std::vector<VaultEntry> for_host(const std::string& host) const {
        std::vector<VaultEntry> all = list();
        std::vector<VaultEntry> out;
        for (const auto& e : all)
            if (!host.empty() && e.host == host) out.push_back(e);
        wipe(all);
        return out;
    }

    std::string add(const std::string& host, const std::string& username, const std::string& password) {
        VaultEntry e{"", normalize_host(host), username, password};
        std::string err = check(e);
        if (!err.empty()) return err;
        passkeys::Bytes id(12);
        if (!crypto_.random_bytes(id.data(), id.size())) return "Random generator failed";
        e.id = passkeys::b64url_encode(id);
        std::vector<VaultEntry> all;
        if (!load(all)) return unreadable();
        if (all.size() >= kMaxEntries) err = "The vault is full";
        else {
            all.push_back(e);
            err = save(all);
        }
        wipe(all);
        wipe(e.password);
        return err;
    }

    // An empty password keeps the stored one.
    std::string update(const std::string& id, const std::string& host, const std::string& username,
                       const std::string& password) {
        std::vector<VaultEntry> all;
        if (!load(all)) return unreadable();
        std::string err = "Entry not found";
        for (auto& e : all) {
            if (e.id != id) continue;
            e.host = normalize_host(host);
            e.username = username;
            if (!password.empty()) e.password = password;
            err = check(e);
            if (err.empty()) err = save(all);
            break;
        }
        wipe(all);
        return err;
    }

    std::string remove(const std::string& id) {
        std::vector<VaultEntry> all;
        if (!load(all)) return unreadable();
        const size_t before = all.size();
        all.erase(std::remove_if(all.begin(), all.end(), [&](const VaultEntry& e) { return e.id == id; }), all.end());
        const std::string err = all.size() == before ? std::string("Entry not found") : save(all);
        wipe(all);
        return err;
    }

private:
    // ==================== PRIVATE HELPERS ====================
    struct Wiper {
        std::string& s;
        ~Wiper() { wipe(s); }
    };

    passkeys::CryptoBackend& crypto_;
    std::filesystem::path path_;
    passkeys::Bytes key_;
    passkeys::Bytes salt_;
    bool enabled_ = true;

    static std::string turned_off() { return "Password Manager is turned off"; }
    static std::string unreadable() { return "Vault is locked or cannot be read"; }

    static std::string check(const VaultEntry& e) {
        if (e.host.empty()) return "Enter a site such as example.com";
        if (e.password.empty()) return "Enter a password";
        if (e.username.size() > 512 || e.password.size() > 4096) return "Username or password is too long";
        return {};
    }

    static void wipe_json(passkeys::Json& j) {
        wipe(j.string);
        for (auto& i : j.items) wipe_json(i);
        for (auto& m : j.members) wipe_json(m.second);
    }

    static bool header_ok(const passkeys::Bytes& file) {
        static const char kMagic[] = "HYVAULT1";
        return file.size() >= 36 + 16 && std::equal(kMagic, kMagic + 8, file.begin());
    }

    // ==================== FILE FORMAT AND ATOMIC WRITE ====================
    bool read_file(passkeys::Bytes& out) const {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path_, ec);
        if (ec || size > kMaxFileBytes) return false;
        std::ifstream in(path_, std::ios::binary);
        if (!in) return false;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    std::string save(const std::vector<VaultEntry>& entries) const {
        passkeys::Json j = passkeys::Json::array();
        for (const auto& e : entries) {
            passkeys::Json item = passkeys::Json::object();
            item.set("id", e.id);
            item.set("host", e.host);
            item.set("user", e.username);
            item.set("pass", e.password);
            j.push(std::move(item));
        }
        std::string text = j.dump();
        wipe_json(j);
        passkeys::Bytes plain(text.begin(), text.end());
        wipe(text);

        static const char kMagic[] = "HYVAULT1";
        passkeys::Bytes file(kMagic, kMagic + 8);
        file.insert(file.end(), salt_.begin(), salt_.end());
        const passkeys::Bytes aad = file;
        passkeys::Bytes iv(12);
        passkeys::Bytes ct;
        const bool ok = crypto_.random_bytes(iv.data(), iv.size()) &&
                        crypto_.aes256gcm_encrypt(key_, iv, aad, plain, ct);
        passkeys::secure_wipe(plain);
        if (!ok) return "Encryption failed";
        file.insert(file.end(), iv.begin(), iv.end());
        file.insert(file.end(), ct.begin(), ct.end());
        return write_atomic(file) ? std::string() : std::string("Could not save the vault file");
    }

    bool write_atomic(const passkeys::Bytes& data) const {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!path_.parent_path().empty()) fs::create_directories(path_.parent_path(), ec);
        fs::path tmp = path_;
        tmp += ".tmp-" + std::to_string(platform::current_pid());
#if !defined(_WIN32)
        ::unlink(tmp.c_str());
        const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        bool ok = ::fchmod(fd, 0600) == 0;
        size_t off = 0;
        while (ok && off < data.size()) {
            const ssize_t w = ::write(fd, data.data() + off, data.size() - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                ok = false;
            } else off += static_cast<size_t>(w);
        }
        if (ok && ::fsync(fd) != 0) ok = false;
        if (::close(fd) != 0) ok = false;
        if (!ok) {
            fs::remove(tmp, ec);
            return false;
        }
#else
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            out.close();
            if (!out) {
                fs::remove(tmp, ec);
                return false;
            }
        }
#endif
        platform::atomic_replace_file(tmp, path_, ec);
        if (ec) {
            std::error_code rec;
            fs::remove(tmp, rec);
            return false;
        }
#if !defined(_WIN32)
        const fs::path dir = path_.parent_path().empty() ? fs::path(".") : path_.parent_path();
        const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd >= 0) {
            (void)::fsync(dfd);
            ::close(dfd);
        }
#endif
        return true;
    }
};

// ==================== FILL SCRIPT ====================
// Fill script for a user-initiated "Fill password" action; run it in an isolated script world. The page
// location is checked again inside the page, so a navigation in between cannot receive the values.
inline std::string build_vault_fill_script(const std::string& host, const std::string& username,
                                           const std::string& password) {
    return "(function(h,u,p){if(location.protocol!=='https:'||location.hostname!==h)return 'host';"
           "function seen(e){return !e.disabled&&!e.readOnly&&e.getClientRects().length>0&&getComputedStyle(e).visibility!=='hidden';}"
           "var all=Array.prototype.slice.call(document.querySelectorAll('input'));"
           "var pw=all.filter(function(e){return e.type==='password'&&seen(e);})[0];if(!pw)return 'nofield';"
           "var before=all.slice(0,all.indexOf(pw)).filter(function(e){return e.form===pw.form&&/^(text|email|tel)$/.test(e.type)&&seen(e);});"
           "function set(e,v){e.focus();e.value=v;e.dispatchEvent(new Event('input',{bubbles:true}));"
           "e.dispatchEvent(new Event('change',{bubbles:true}));}"
           "if(u&&before.length)set(before[before.length-1],u);set(pw,p);return 'ok';})(" +
           passkeys::json_quote(host) + "," + passkeys::json_quote(username) + "," + passkeys::json_quote(password) + ")";
}

}  // namespace horeyeus
