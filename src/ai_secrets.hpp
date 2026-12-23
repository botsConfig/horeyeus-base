#pragma once
// Secrets of the AI companion: the user's Anthropic key (BYOK) and the per-user gateway token (subscription).
// Native side only: nothing here is ever handed to page JavaScript, the model, logs or config.ini.
//
// Storage order: the OS keyring when the caller supplies one that is available (Linux Secret Service today);
// otherwise an AES-256-GCM file (ai-secrets.bin) whose key sits in a separate 0600 file (ai-secrets.key).
// The file fallback keeps secrets out of logs, backups of the config and accidental disclosure; it does not stop
// an attacker who can already read this user's files. macOS Keychain and Windows DPAPI are not wired yet.
#include "passkeys.hpp"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace horeyeus::ai {

class SecretStore {
public:
    SecretStore(passkeys::CryptoBackend& crypto, passkeys::OsSecretStore* os, std::filesystem::path dir)
        : crypto_(crypto), os_(os), dir_(std::move(dir)) {}

    static bool valid_name(const std::string& n) {
        if (n.empty() || n.size() > 32) return false;
        for (char c : n) if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_')) return false;
        return true;
    }

    bool uses_os_keyring() {
        std::lock_guard<std::recursive_mutex> lock(mu_); return os_ && os_->available(); }

    bool set(const std::string& name, const std::string& value) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        if (!valid_name(name) || value.empty() || value.size() > 4096) return false;
        if (uses_os_keyring()) {
            passkeys::Bytes b(value.begin(), value.end());
            const bool ok = os_->store(os_id(name), b);
            passkeys::secure_wipe(b);
            if (ok) return true; // keyring refused (locked, no service): fall through to the file
        }
        passkeys::Json m;
        if (!read_file_map(m)) return false;
        m.set(name, value);
        return write_file_map(m);
    }

    bool get(const std::string& name, std::string& out) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        passkeys::secure_wipe(out);
        out.clear();
        if (!valid_name(name)) return false;
        if (uses_os_keyring()) {
            passkeys::Bytes b;
            if (os_->load(os_id(name), b) && !is_tombstone(b) && !b.empty()) {
                out.assign(b.begin(), b.end());
                passkeys::secure_wipe(b);
                return true;
            }
            passkeys::secure_wipe(b);
        }
        passkeys::Json m;
        if (!read_file_map(m)) return false;
        const passkeys::Json* v = m.find(name);
        if (!v || !v->is_string() || v->string.empty()) return false;
        out = v->string;
        return true;
    }

    bool has(const std::string& name) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        std::string v;
        const bool ok = get(name, v);
        passkeys::secure_wipe(v);
        return ok;
    }

    // Removes the secret from the keyring (overwritten with a tombstone: the interface has no delete) and the file.
    bool remove(const std::string& name) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        if (!valid_name(name)) return false;
        if (uses_os_keyring()) os_->store(os_id(name), passkeys::Bytes{0});
        passkeys::Json m;
        if (!read_file_map(m)) return false;
        if (m.find(name)) {
            passkeys::Json n = passkeys::Json::object();
            for (auto& kv : m.members) if (kv.first != name) n.set(kv.first, kv.second);
            return write_file_map(n);
        }
        return true;
    }

    std::filesystem::path data_path() const { return dir_ / "ai-secrets.bin"; }
    std::filesystem::path key_path() const { return dir_ / "ai-secrets.key"; }

private:
    std::recursive_mutex mu_; // workers and the UI thread both use the store
    passkeys::CryptoBackend& crypto_;
    passkeys::OsSecretStore* os_;
    std::filesystem::path dir_;

    static std::string os_id(const std::string& name) { return "hyai-" + name; }
    static bool is_tombstone(const passkeys::Bytes& b) { return b.size() == 1 && b[0] == 0; }
    static constexpr char kMagic[] = "HYAISEC1";

    static bool write_private(const std::filesystem::path& p, const passkeys::Bytes& data) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::filesystem::path tmp = p;
        tmp += ".tmp";
#if !defined(_WIN32)
        ::unlink(tmp.c_str());
        const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        bool ok = ::fchmod(fd, 0600) == 0;
        std::size_t off = 0;
        while (ok && off < data.size()) {
            const ssize_t w = ::write(fd, data.data() + off, data.size() - off);
            if (w <= 0) ok = false; else off += static_cast<std::size_t>(w);
        }
        ::close(fd);
#else
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        const bool ok = static_cast<bool>(out);
        out.close();
#endif
        if (ok) std::filesystem::rename(tmp, p, ec);
        if (!ok || ec) { std::filesystem::remove(tmp, ec); return false; }
        return true;
    }

    static bool read_all(const std::filesystem::path& p, passkeys::Bytes& out) {
        std::ifstream in(p, std::ios::binary);
        if (!in) return false;
        std::stringstream b;
        b << in.rdbuf();
        const std::string s = b.str();
        out.assign(s.begin(), s.end());
        return true;
    }

    bool load_key(passkeys::Bytes& key, bool create) {
        std::error_code ec;
        if (std::filesystem::exists(key_path(), ec)) return read_all(key_path(), key) && key.size() == 32;
        if (!create) return false;
        key.assign(32, 0);
        if (!crypto_.random_bytes(key.data(), key.size())) return false;
        return write_private(key_path(), key);
    }

    bool read_file_map(passkeys::Json& out) {
        out = passkeys::Json::object();
        std::error_code ec;
        if (!std::filesystem::exists(data_path(), ec)) return true; // nothing stored yet
        passkeys::Bytes file, key;
        if (!read_all(data_path(), file) || file.size() < 8 + 12 + 16 || !load_key(key, false)) return false;
        if (std::string(file.begin(), file.begin() + 8) != kMagic) return false;
        const passkeys::Bytes aad(file.begin(), file.begin() + 8);
        const passkeys::Bytes iv(file.begin() + 8, file.begin() + 20);
        const passkeys::Bytes ct(file.begin() + 20, file.end());
        passkeys::Bytes plain;
        const bool ok = crypto_.aes256gcm_decrypt(key, iv, aad, ct, plain);
        passkeys::secure_wipe(key);
        if (!ok) return false;
        std::string text(plain.begin(), plain.end());
        passkeys::secure_wipe(plain);
        const bool parsed = passkeys::json_parse(text, out, 4) && out.is_object();
        passkeys::secure_wipe(text);
        return parsed;
    }

    bool write_file_map(const passkeys::Json& m) {
        passkeys::Bytes key;
        if (!load_key(key, true)) return false;
        std::string text = m.dump();
        passkeys::Bytes plain(text.begin(), text.end());
        passkeys::secure_wipe(text);
        passkeys::Bytes file(kMagic, kMagic + 8);
        const passkeys::Bytes aad = file;
        passkeys::Bytes iv(12), ct;
        const bool ok = crypto_.random_bytes(iv.data(), iv.size()) && crypto_.aes256gcm_encrypt(key, iv, aad, plain, ct);
        passkeys::secure_wipe(plain);
        passkeys::secure_wipe(key);
        if (!ok) return false;
        file.insert(file.end(), iv.begin(), iv.end());
        file.insert(file.end(), ct.begin(), ct.end());
        return write_private(data_path(), file);
    }
};

} // namespace horeyeus::ai
