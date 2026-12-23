#pragma once
// Windows pieces of the AI companion: a CNG (bcrypt) crypto backend for the encrypted secret file, and a DPAPI store
// that protects the file's key for the current Windows user. Header only; empty on other platforms.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include "passkeys.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

namespace horeyeus::passkeys {

// Only what ai::SecretStore needs: random bytes, SHA-256 and AES-256-GCM. The passkey-only calls report failure.
class WinCryptoBackend final : public CryptoBackend {
public:
    bool random_bytes(uint8_t* out, size_t n) override {
        if (n == 0) return true;
        return out && BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
    }

    Bytes sha256(const uint8_t* data, size_t n) override {
        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        Bytes out;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return out;
        static const uint8_t kEmpty = 0;
        Bytes digest(32);
        if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
            if (BCryptHashData(hash, const_cast<PUCHAR>(data ? data : &kEmpty), static_cast<ULONG>(n), 0) >= 0 &&
                BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0)
                out = std::move(digest);
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
        return out;
    }

    bool pbkdf2_sha256(const std::string& password, const Bytes& salt, uint32_t iterations, size_t out_len, Bytes& out) override {
        out.assign(out_len, 0);
        BCRYPT_ALG_HANDLE alg = nullptr;
        if (out_len == 0 || iterations == 0) return false;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return false;
        static const uint8_t kEmpty = 0;
        const NTSTATUS st = BCryptDeriveKeyPBKDF2(alg, reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())), static_cast<ULONG>(password.size()),
                                                  const_cast<PUCHAR>(salt.empty() ? &kEmpty : salt.data()), static_cast<ULONG>(salt.size()),
                                                  iterations, out.data(), static_cast<ULONG>(out.size()), 0);
        BCryptCloseAlgorithmProvider(alg, 0);
        if (st < 0) { secure_wipe(out); out.clear(); return false; }
        return true;
    }

    bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& plaintext, Bytes& ct_and_tag) override {
        if (key.size() != 32 || iv.size() != 12) return false;
        Key k;
        if (!k.open(key)) return false;
        Bytes tag(16);
        Bytes ct(plaintext.size());
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = const_cast<PUCHAR>(iv.data());
        info.cbNonce = static_cast<ULONG>(iv.size());
        info.pbAuthData = aad.empty() ? nullptr : const_cast<PUCHAR>(aad.data());
        info.cbAuthData = static_cast<ULONG>(aad.size());
        info.pbTag = tag.data();
        info.cbTag = static_cast<ULONG>(tag.size());
        ULONG done = 0;
        static const uint8_t kEmpty = 0;
        if (BCryptEncrypt(k.h, const_cast<PUCHAR>(plaintext.empty() ? &kEmpty : plaintext.data()), static_cast<ULONG>(plaintext.size()), &info,
                          nullptr, 0, ct.empty() ? const_cast<PUCHAR>(&kEmpty) : ct.data(), static_cast<ULONG>(ct.size()), &done, 0) < 0)
            return false;
        ct.resize(done);
        ct.insert(ct.end(), tag.begin(), tag.end());
        ct_and_tag = std::move(ct);
        return true;
    }

    bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ct_and_tag, Bytes& plaintext) override {
        if (key.size() != 32 || iv.size() != 12 || ct_and_tag.size() < 16) return false;
        Key k;
        if (!k.open(key)) return false;
        const size_t n = ct_and_tag.size() - 16;
        Bytes tag(ct_and_tag.end() - 16, ct_and_tag.end());
        Bytes ct(ct_and_tag.begin(), ct_and_tag.begin() + static_cast<std::ptrdiff_t>(n));
        Bytes out(n);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = const_cast<PUCHAR>(iv.data());
        info.cbNonce = static_cast<ULONG>(iv.size());
        info.pbAuthData = aad.empty() ? nullptr : const_cast<PUCHAR>(aad.data());
        info.cbAuthData = static_cast<ULONG>(aad.size());
        info.pbTag = tag.data();
        info.cbTag = static_cast<ULONG>(tag.size());
        ULONG done = 0;
        static const uint8_t kEmpty = 0;
        if (BCryptDecrypt(k.h, const_cast<PUCHAR>(ct.empty() ? &kEmpty : ct.data()), static_cast<ULONG>(ct.size()), &info, nullptr, 0,
                          out.empty() ? const_cast<PUCHAR>(&kEmpty) : out.data(), static_cast<ULONG>(out.size()), &done, 0) < 0)
            return false; // wrong key or tampered data
        out.resize(done);
        plaintext = std::move(out);
        return true;
    }

    bool generate_p256(const std::string&, GeneratedKey&) override { return false; }
    bool sign_es256(const Bytes&, const Bytes&, Bytes&) override { return false; }

private:
    struct Key {
        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_KEY_HANDLE h = nullptr;
        bool open(const Bytes& key) {
            if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return false;
            if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                                  sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0)
                return false;
            return BCryptGenerateSymmetricKey(alg, &h, nullptr, 0, const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0) >= 0;
        }
        ~Key() {
            if (h) BCryptDestroyKey(h);
            if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        }
    };
};

// Keeps each secret as a DPAPI blob (bound to the signed-in Windows user) in <dir>/<id>.dpapi.
class DpapiOsSecretStore final : public OsSecretStore {
public:
    explicit DpapiOsSecretStore(std::filesystem::path dir) : dir_(std::move(dir)) {}
    std::string provider() const override { return "dpapi"; }
    bool available() override { return true; }

    bool store(const std::string& id, const Bytes& secret) override {
        if (!valid_id(id) || secret.empty()) return false;
        DATA_BLOB in{static_cast<DWORD>(secret.size()), const_cast<BYTE*>(secret.data())}, out{};
        if (!CryptProtectData(&in, L"Prowseir AI", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        std::ofstream f(path_for(id), std::ios::binary | std::ios::trunc);
        if (f) f.write(reinterpret_cast<const char*>(out.pbData), static_cast<std::streamsize>(out.cbData));
        const bool ok = static_cast<bool>(f);
        LocalFree(out.pbData);
        return ok;
    }

    bool load(const std::string& id, Bytes& secret) override {
        secure_wipe(secret);
        secret.clear();
        if (!valid_id(id)) return false;
        std::ifstream f(path_for(id), std::ios::binary);
        if (!f) return false;
        std::vector<char> blob((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (blob.empty() || blob.size() > 65536) return false;
        DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(blob.data())}, out{};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
        secret.assign(out.pbData, out.pbData + out.cbData);
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
        return true;
    }

private:
    static bool valid_id(const std::string& id) {
        if (id.empty() || id.size() > 64) return false;
        for (unsigned char c : id) if (!(std::isalnum(c) || c == '-' || c == '_')) return false; // no path characters
        return true;
    }
    std::filesystem::path path_for(const std::string& id) const { return dir_ / (id + ".dpapi"); }
    std::filesystem::path dir_;
};

} // namespace horeyeus::passkeys
#endif
