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
#include <openssl/evp.h>
#include <openssl/hmac.h>

#include "password_gen.hpp"
#endif

#include <algorithm>
#include <cerrno>
#include <cstdint>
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

#if defined(__linux__)
// ==================== TWO-FACTOR CODES (TOTP, RFC 6238 / RFC 4226, HMAC-SHA1) ====================
// Decode RFC 4648 base32: case-insensitive, spaces/tabs/hyphens ignored, trailing '=' optional.
// False for any other character, stray padding, or an empty secret.
inline bool totp_base32_decode(const std::string& in, std::string& out) {
    out.clear();
    uint32_t buf = 0;
    int bits = 0;
    bool padding = false;
    size_t chars = 0;
    for (char ch : in) {
        if (ch == ' ' || ch == '\t' || ch == '-' || ch == '\r' || ch == '\n') continue;
        if (ch == '=') {
            padding = true;
            continue;
        }
        if (padding) return false;  // data after padding
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a';
        else if (ch >= '2' && ch <= '7') v = ch - '2' + 26;
        else return false;
        buf = (buf << 5) | static_cast<uint32_t>(v);
        bits += 5;
        ++chars;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buf >> bits) & 0xFF));
        }
    }
    if (chars == 0 || out.empty()) return false;
    return true;
}

// Zero-padded code for the time step containing unix_time. "" for an invalid secret, digits outside
// 6..8, period <= 0 or a negative time.
inline std::string totp_code(const std::string& base32_secret, int64_t unix_time, int digits = 6, int period = 30) {
    if (digits < 6 || digits > 8 || period <= 0 || unix_time < 0) return std::string();
    std::string key;
    if (!totp_base32_decode(base32_secret, key)) return std::string();
    const uint64_t counter = static_cast<uint64_t>(unix_time) / static_cast<uint64_t>(period);
    unsigned char msg[8];
    for (int i = 7; i >= 0; --i) msg[7 - i] = static_cast<unsigned char>((counter >> (i * 8)) & 0xFF);
    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    unsigned char* r = HMAC(EVP_sha1(), key.data(), static_cast<int>(key.size()), msg, sizeof msg, mac, &mac_len);
    OPENSSL_cleanse(&key[0], key.size());
    if (!r || mac_len != 20) return std::string();
    const int off = mac[19] & 0x0F;
    const uint32_t bin = ((static_cast<uint32_t>(mac[off]) & 0x7F) << 24) | (static_cast<uint32_t>(mac[off + 1]) << 16) |
                         (static_cast<uint32_t>(mac[off + 2]) << 8) | static_cast<uint32_t>(mac[off + 3]);
    uint32_t mod = 1;
    for (int i = 0; i < digits; ++i) mod *= 10;
    std::string code = std::to_string(bin % mod);
    if (code.size() < static_cast<size_t>(digits)) code.insert(0, static_cast<size_t>(digits) - code.size(), '0');
    return code;
}

// Seconds until the current code changes (1..period). 0 for period <= 0.
inline int totp_seconds_left(int64_t unix_time, int period = 30) {
    if (period <= 0) return 0;
    int64_t m = unix_time % period;
    if (m < 0) m += period;
    return static_cast<int>(period - m);
}

namespace totp_detail {
// Percent-decode; false on a malformed %XX.
inline bool pct_decode(const std::string& in, std::string& out) {
    out.clear();
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] != '%') {
            out.push_back(in[i]);
            continue;
        }
        if (i + 2 >= in.size()) return false;
        auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        const int a = hv(in[i + 1]), b = hv(in[i + 2]);
        if (a < 0 || b < 0) return false;
        out.push_back(static_cast<char>(a * 16 + b));
        i += 2;
    }
    return true;
}
inline std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return std::string();
    return s.substr(a, s.find_last_not_of(" \t") - a + 1);
}
inline bool parse_small_int(const std::string& s, int lo, int hi, int& v) {
    if (s.empty() || s.size() > 6) return false;
    long n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        n = n * 10 + (c - '0');
    }
    if (n < lo || n > hi) return false;
    v = static_cast<int>(n);
    return true;
}
}  // namespace totp_detail

// otpauth://totp/Issuer:account?secret=...&issuer=...&digits=6&period=30[&algorithm=SHA1]
// Rejects hotp, algorithms other than SHA1, a missing/invalid secret, digits outside 6..8 and a period
// outside 1..86400. On success `secret` is normalized (upper case, no spaces/hyphens/padding); the out
// parameters are untouched on failure. The issuer parameter wins over the label prefix.
inline bool parse_otpauth_uri(const std::string& uri, std::string& secret, std::string& issuer,
                              std::string& account, int& digits, int& period) {
    using namespace totp_detail;
    static const std::string scheme = "otpauth://";
    if (uri.size() <= scheme.size() || lower(uri.substr(0, scheme.size())) != scheme) return false;
    std::string rest = uri.substr(scheme.size());
    const size_t frag = rest.find('#');
    if (frag != std::string::npos) rest.erase(frag);
    const size_t slash = rest.find('/');
    if (slash == std::string::npos) return false;
    if (lower(rest.substr(0, slash)) != "totp") return false;
    std::string label_raw = rest.substr(slash + 1), query;
    const size_t q = label_raw.find('?');
    if (q != std::string::npos) {
        query = label_raw.substr(q + 1);
        label_raw.erase(q);
    }
    std::string label;
    if (!pct_decode(label_raw, label)) return false;
    std::string label_issuer, label_account = label;
    const size_t colon = label.find(':');
    if (colon != std::string::npos) {
        label_issuer = trim(label.substr(0, colon));
        label_account = trim(label.substr(colon + 1));
    }
    std::string p_secret, p_issuer, p_alg, p_digits, p_period;
    bool has_secret = false, has_issuer = false, has_alg = false, has_digits = false, has_period = false;
    size_t pos = 0;
    while (pos <= query.size() && !query.empty()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        const std::string kv = query.substr(pos, amp - pos);
        pos = amp + 1;
        const size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k, v;
        if (!pct_decode(kv.substr(0, eq), k) || !pct_decode(kv.substr(eq + 1), v)) return false;
        k = lower(k);
        if (k == "secret" && !has_secret) { p_secret = v; has_secret = true; }
        else if (k == "issuer" && !has_issuer) { p_issuer = v; has_issuer = true; }
        else if (k == "algorithm" && !has_alg) { p_alg = v; has_alg = true; }
        else if (k == "digits" && !has_digits) { p_digits = v; has_digits = true; }
        else if (k == "period" && !has_period) { p_period = v; has_period = true; }
    }
    if (!has_secret) return false;
    if (has_alg && lower(trim(p_alg)) != "sha1") return false;
    int d = 6, per = 30;
    if (has_digits && !parse_small_int(trim(p_digits), 6, 8, d)) return false;
    if (has_period && !parse_small_int(trim(p_period), 1, 86400, per)) return false;
    std::string decoded;
    if (!totp_base32_decode(p_secret, decoded)) return false;
    OPENSSL_cleanse(&decoded[0], decoded.size());
    std::string norm;
    for (char c : p_secret) {
        if (c == ' ' || c == '\t' || c == '-' || c == '=' || c == '\r' || c == '\n') continue;
        norm.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
    }
    secret = norm;
    issuer = has_issuer && !trim(p_issuer).empty() ? trim(p_issuer) : label_issuer;
    account = label_account;
    digits = d;
    period = per;
    return true;
}
#endif  // __linux__ (TOTP needs OpenSSL)

// ==================== VAULT ENTRY ====================
struct VaultEntry {
    std::string id;
    std::string host;  // exact host, lower case, no scheme/port/path
    std::string username;
    std::string password;
    std::string totp{};  // optional normalized base32 TOTP secret; empty = none. Never shown on pages or exported.
    bool has_totp() const { return !totp.empty(); }  // the only thing pages may see about it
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
            wipe(e.totp);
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
                // A missing "totp" key reads as empty, so vault files written before 2FA load unchanged.
                out.push_back({item.get_string("id"), item.get_string("host"), item.get_string("user"),
                               item.get_string("pass"), item.get_string("totp")});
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

#if defined(__linux__)
    // ==================== TWO-FACTOR SECRET ====================
    // Store, replace or clear (empty string) the TOTP secret of one entry. Accepts a bare base32 secret
    // (spaces, hyphens, lower case and padding are fine) or an otpauth://totp/ URI. Only the default
    // 6 digits / 30 second SHA1 codes are stored, because only the secret is kept: a URI asking for other
    // digits or period is refused rather than producing wrong codes. Returns false and changes nothing for
    // invalid input, an unknown id, or a locked vault.
    bool set_totp(const std::string& id, const std::string& secret_or_uri) {
        std::string normalized;
        const Wiper wn{normalized};
        if (!secret_or_uri.empty()) {
            if (secret_or_uri.size() > 1024) return false;
            std::string raw = totp_detail::trim(secret_or_uri);
            const Wiper wr{raw};
            if (totp_detail::lower(raw.substr(0, 10)) == "otpauth://") {
                std::string issuer, account;
                int digits = 0, period = 0;
                if (!parse_otpauth_uri(raw, normalized, issuer, account, digits, period)) return false;
                if (digits != 6 || period != 30) return false;
            } else {
                std::string decoded;
                if (!totp_base32_decode(raw, decoded)) return false;
                wipe(decoded);
                for (char c : raw) {
                    if (c == ' ' || c == '\t' || c == '-' || c == '=' || c == '\r' || c == '\n') continue;
                    normalized.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
                }
            }
        }
        std::vector<VaultEntry> all;
        if (!load(all)) return false;
        bool found = false, ok = false;
        for (auto& e : all) {
            if (e.id != id) continue;
            found = true;
            e.totp = normalized;
            ok = save(all).empty();
            break;
        }
        wipe(all);
        return found && ok;
    }

    // Current 6 digit code of the entry, "" when the entry has no secret, is unknown, or the vault is locked.
    std::string totp_now(const std::string& id, int64_t unix_time) const {
        std::vector<VaultEntry> all;
        if (!load(all)) return std::string();
        std::string code;
        for (const auto& e : all)
            if (e.id == id && !e.totp.empty()) code = totp_code(e.totp, unix_time);
        wipe(all);
        return code;
    }
#endif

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
            if (!e.totp.empty()) item.set("totp", e.totp);  // absent when unused: same bytes as before 2FA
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

// ==================== EXPORT (CSV) ====================
// Passwords CSV in the common Chrome/Firefox columns: name,url,username,password,note (RFC 4180: CRLF
// rows, fields with a comma, quote, CR or LF are quoted with the quotes doubled). The vault stores only
// host, username and password, so name = host, url = https://host and note stays empty. No spreadsheet
// formula-injection prefix is added to any column: usernames and passwords must round trip exactly through
// the CSV import (parse_passwords_csv in data_import.hpp), and a leading '+' or '=' is legal in both.
// The caller owns the returned plaintext: show/save it only on an explicit user action, then Vault::wipe it.
inline std::string csv_quote_field(const std::string& f) {
    if (f.find_first_of(",\"\r\n") == std::string::npos) return f;
    std::string o = "\"";
    for (char c : f) {
        if (c == '"') o += "\"\"";
        else o.push_back(c);
    }
    o += "\"";
    return o;
}

inline std::string export_vault_csv(const std::vector<VaultEntry>& entries) {
    std::string out = "name,url,username,password,note\r\n";
    for (const VaultEntry& e : entries) {
        out += csv_quote_field(e.host) + ",";
        out += csv_quote_field(e.host.empty() ? std::string() : "https://" + e.host) + ",";
        out += csv_quote_field(e.username) + ",";
        out += csv_quote_field(e.password) + ",\r\n";
    }
    return out;
}

#if defined(__linux__)
// ==================== PASSWORD HEALTH ====================
// Ids only, never the passwords. reused = the same non-empty password on 2+ entries; weak =
// password_strength() < 2. Both lists keep the order of the input.
struct VaultHealth {
    std::vector<std::string> reused_ids, weak_ids;
};

inline VaultHealth vault_health(const std::vector<VaultEntry>& entries) {
    VaultHealth h;
    // Sort indices by password instead of copying the passwords into a map.
    std::vector<size_t> idx(entries.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return entries[a].password < entries[b].password; });
    std::vector<char> reused(entries.size(), 0);
    for (size_t i = 0; i < idx.size();) {
        size_t j = i + 1;
        while (j < idx.size() && entries[idx[j]].password == entries[idx[i]].password) ++j;
        if (j - i >= 2 && !entries[idx[i]].password.empty())
            for (size_t k = i; k < j; ++k) reused[idx[k]] = 1;
        i = j;
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        if (reused[i]) h.reused_ids.push_back(entries[i].id);
        if (password_strength(entries[i].password) < 2) h.weak_ids.push_back(entries[i].id);
    }
    return h;
}

// {"reused":[ids],"weak":[ids],"reused_count":N,"weak_count":N}
inline std::string vault_health_json(const VaultHealth& h) {
    auto arr = [](const std::vector<std::string>& v) {
        std::string o = "[";
        for (size_t i = 0; i < v.size(); ++i) o += (i ? "," : "") + passkeys::json_quote(v[i]);
        return o + "]";
    };
    return "{\"reused\":" + arr(h.reused_ids) + ",\"weak\":" + arr(h.weak_ids) +
           ",\"reused_count\":" + std::to_string(h.reused_ids.size()) +
           ",\"weak_count\":" + std::to_string(h.weak_ids.size()) + "}";
}

#endif  // __linux__ (password health needs OpenSSL)

}  // namespace horeyeus
