#pragma once
// The crypto of the platform the tests run on: OpenSSL on Linux, CNG (bcrypt) on Windows, CommonCrypto on macOS.
// PlatformCryptoBackend is the CryptoBackend the vault tests use; aes256_block_fn is the single AES block that
// gcm_portable.hpp builds on.
#include "../src/gcm_portable.hpp"
#include "../src/passkeys.hpp"

#include <memory>

#if defined(__linux__)
#include "../src/passkeys_openssl.hpp"
#include <openssl/evp.h>
#elif defined(_WIN32)
#include "../src/ai_win.hpp"
#elif defined(__APPLE__)
#include <CommonCrypto/CommonCrypto.h>
#include <CommonCrypto/CommonRandom.h>
#endif

namespace test_crypto {

// AES-256 encryption of one block (ECB, no padding). Empty when the key is not 32 bytes.
inline horeyeus::gcm::BlockFn aes256_block_fn(const horeyeus::passkeys::Bytes& key32) {
    if (key32.size() != 32) return nullptr;
#if defined(__linux__)
    std::shared_ptr<EVP_CIPHER_CTX> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_ecb(), nullptr, key32.data(), nullptr) != 1) return nullptr;
    EVP_CIPHER_CTX_set_padding(ctx.get(), 0);
    return [ctx](const uint8_t in[16], uint8_t out[16]) {
        int n = 0;
        return EVP_EncryptUpdate(ctx.get(), out, &n, in, 16) == 1 && n == 16;
    };
#elif defined(_WIN32)
    struct Aes {
        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_KEY_HANDLE key = nullptr;
        ~Aes() {
            if (key) BCryptDestroyKey(key);  // the key goes before its provider
            if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        }
    };
    const std::shared_ptr<Aes> aes = std::make_shared<Aes>();
    if (BCryptOpenAlgorithmProvider(&aes->alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return nullptr;
    if (BCryptSetProperty(aes->alg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
                          sizeof(BCRYPT_CHAIN_MODE_ECB), 0) < 0)
        return nullptr;
    if (BCryptGenerateSymmetricKey(aes->alg, &aes->key, nullptr, 0, const_cast<PUCHAR>(key32.data()),
                                   static_cast<ULONG>(key32.size()), 0) < 0)
        return nullptr;
    return [aes](const uint8_t in[16], uint8_t out[16]) {
        ULONG done = 0;
        return BCryptEncrypt(aes->key, const_cast<PUCHAR>(in), 16, nullptr, nullptr, 0, out, 16, &done, 0) >= 0 && done == 16;
    };
#elif defined(__APPLE__)
    return [key = key32](const uint8_t in[16], uint8_t out[16]) {
        size_t moved = 0;
        return CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, key.data(), key.size(), nullptr, in, 16, out, 16,
                       &moved) == kCCSuccess &&
               moved == 16;
    };
#endif
}

#if defined(__linux__)
using PlatformCryptoBackend = horeyeus::passkeys::OpenSslCryptoBackend;
#elif defined(_WIN32)
using PlatformCryptoBackend = horeyeus::passkeys::WinCryptoBackend;
#elif defined(__APPLE__)
// CommonCrypto only (libSystem, no Security.framework). It has no public GCM, so AES-256-GCM is gcm_portable on
// the ECB block above. The passkey calls report failure.
class PlatformCryptoBackend final : public horeyeus::passkeys::CryptoBackend {
public:
    using Bytes = horeyeus::passkeys::Bytes;

    bool random_bytes(uint8_t* out, size_t n) override {
        if (n == 0) return true;
        return out && CCRandomGenerateBytes(out, n) == kCCSuccess;
    }

    Bytes sha256(const uint8_t* data, size_t n) override {
        if (n > 0xFFFFFFFFu) return {};
        Bytes out(CC_SHA256_DIGEST_LENGTH);
        static const uint8_t kEmpty = 0;
        CC_SHA256(data ? data : &kEmpty, static_cast<CC_LONG>(n), out.data());
        return out;
    }

    bool pbkdf2_sha256(const std::string& password, const Bytes& salt, uint32_t iterations, size_t out_len,
                       Bytes& out) override {
        out.assign(out_len, 0);
        if (out_len == 0 || iterations == 0) return false;
        static const uint8_t kEmpty = 0;
        if (CCKeyDerivationPBKDF(kCCPBKDF2, password.data(), password.size(), salt.empty() ? &kEmpty : salt.data(),
                                 salt.size(), kCCPRFHmacAlgSHA256, iterations, out.data(), out.size()) != kCCSuccess) {
            horeyeus::passkeys::secure_wipe(out);
            out.clear();
            return false;
        }
        return true;
    }

    bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& plaintext,
                           Bytes& ciphertext_and_tag) override {
        return horeyeus::gcm::seal(aes256_block_fn(key), iv, aad, plaintext, ciphertext_and_tag);
    }
    bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ciphertext_and_tag,
                           Bytes& plaintext) override {
        return horeyeus::gcm::open(aes256_block_fn(key), iv, aad, ciphertext_and_tag, plaintext);
    }

    bool generate_p256(const std::string&, horeyeus::passkeys::GeneratedKey&) override { return false; }
    bool sign_es256(const Bytes&, const Bytes&, Bytes&) override { return false; }
};
#endif

}  // namespace test_crypto
