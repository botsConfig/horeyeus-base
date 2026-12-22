#pragma once

// Prowseir Passkeys — Linux crypto backend on OpenSSL 3 libcrypto (EVP APIs).
// Private keys leave this backend only as PKCS#8 DER, which the Authenticator wraps with
// AES-256-GCM under the PIN-derived KEK before anything touches disk.

#include "passkeys.hpp"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#include <memory>
#include <string>

namespace horeyeus {
namespace passkeys {

class OpenSslCryptoBackend final : public CryptoBackend {
public:
    // ==================== RANDOM, HASH AND KEY DERIVATION ====================
    bool random_bytes(uint8_t* out, size_t n) override {
        if (n == 0) return true;
        return n <= static_cast<size_t>(INT_MAX) && RAND_bytes(out, static_cast<int>(n)) == 1;
    }

    Bytes sha256(const uint8_t* data, size_t n) override {
        Bytes out(32);
        unsigned int len = 0;
        if (EVP_Digest(data, n, out.data(), &len, EVP_sha256(), nullptr) != 1 || len != 32) return {};
        return out;
    }

    bool pbkdf2_sha256(const std::string& password, const Bytes& salt, uint32_t iterations, size_t out_len,
                       Bytes& out) override {
        out.assign(out_len, 0);
        if (iterations == 0 || iterations > static_cast<uint32_t>(INT_MAX) || out_len > 1024) return false;
        if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), salt.data(),
                              static_cast<int>(salt.size()), static_cast<int>(iterations), EVP_sha256(),
                              static_cast<int>(out_len), out.data()) != 1) {
            secure_wipe(out);
            return false;
        }
        return true;
    }

    // ==================== AES-256-GCM ====================
    bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& plaintext,
                           Bytes& out) override {
        out.clear();
        if (key.size() != 32 || iv.size() != 12) return false;
        CipherCtx ctx(EVP_CIPHER_CTX_new());
        if (!ctx) return false;
        int len = 0;
        out.assign(plaintext.size() + 16, 0);
        if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
            EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) != 1 ||
            EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), iv.data()) != 1)
            return fail(out);
        if (!aad.empty() && EVP_EncryptUpdate(ctx.get(), nullptr, &len, aad.data(), static_cast<int>(aad.size())) != 1)
            return fail(out);
        int total = 0;
        if (!plaintext.empty()) {
            if (EVP_EncryptUpdate(ctx.get(), out.data(), &len, plaintext.data(), static_cast<int>(plaintext.size())) != 1)
                return fail(out);
            total = len;
        }
        if (EVP_EncryptFinal_ex(ctx.get(), out.data() + total, &len) != 1) return fail(out);
        total += len;
        if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, 16, out.data() + total) != 1) return fail(out);
        out.resize(static_cast<size_t>(total) + 16);
        return true;
    }

    bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ct_tag,
                           Bytes& out) override {
        out.clear();
        if (key.size() != 32 || iv.size() != 12 || ct_tag.size() < 16) return false;
        const size_t ct_len = ct_tag.size() - 16;
        CipherCtx ctx(EVP_CIPHER_CTX_new());
        if (!ctx) return false;
        int len = 0;
        out.assign(ct_len + 16, 0);
        Bytes tag(ct_tag.end() - 16, ct_tag.end());
        if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 ||
            EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) != 1 ||
            EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), iv.data()) != 1)
            return fail(out);
        if (!aad.empty() && EVP_DecryptUpdate(ctx.get(), nullptr, &len, aad.data(), static_cast<int>(aad.size())) != 1)
            return fail(out);
        int total = 0;
        if (ct_len > 0) {
            if (EVP_DecryptUpdate(ctx.get(), out.data(), &len, ct_tag.data(), static_cast<int>(ct_len)) != 1)
                return fail(out);
            total = len;
        }
        if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, 16, tag.data()) != 1) return fail(out);
        if (EVP_DecryptFinal_ex(ctx.get(), out.data() + total, &len) != 1) return fail(out);  // tag mismatch
        total += len;
        out.resize(static_cast<size_t>(total));
        return true;
    }

    // ==================== P-256 KEYS AND SIGNATURES ====================
    bool generate_p256(const std::string& cred_id_b64url, GeneratedKey& out) override {
        (void)cred_id_b64url;
        Pkey key(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"));
        if (!key) return false;
        // PKCS#8 DER private key
        PKCS8_PRIV_KEY_INFO* p8 = EVP_PKEY2PKCS8(key.get());
        if (!p8) return false;
        unsigned char* der = nullptr;
        const int der_len = i2d_PKCS8_PRIV_KEY_INFO(p8, &der);
        PKCS8_PRIV_KEY_INFO_free(p8);
        if (der_len <= 0 || !der) return false;
        out.private_blob.assign(der, der + der_len);
        OPENSSL_clear_free(der, static_cast<size_t>(der_len));
        // SPKI DER public key
        unsigned char* spki = nullptr;
        const int spki_len = i2d_PUBKEY(key.get(), &spki);
        if (spki_len <= 0 || !spki) return false;
        out.spki_der.assign(spki, spki + spki_len);
        OPENSSL_free(spki);
        // Raw affine coordinates
        BIGNUM* bx = nullptr;
        BIGNUM* by = nullptr;
        bool ok = EVP_PKEY_get_bn_param(key.get(), OSSL_PKEY_PARAM_EC_PUB_X, &bx) == 1 &&
                  EVP_PKEY_get_bn_param(key.get(), OSSL_PKEY_PARAM_EC_PUB_Y, &by) == 1;
        if (ok) {
            out.x.assign(32, 0);
            out.y.assign(32, 0);
            ok = BN_bn2binpad(bx, out.x.data(), 32) == 32 && BN_bn2binpad(by, out.y.data(), 32) == 32;
        }
        BN_free(bx);
        BN_free(by);
        return ok;
    }

    bool sign_es256(const Bytes& private_blob, const Bytes& message, Bytes& der_signature) override {
        der_signature.clear();
        Pkey key(load_private_key(private_blob));
        if (!key) return false;
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> md(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
        if (!md || EVP_DigestSignInit(md.get(), nullptr, EVP_sha256(), nullptr, key.get()) != 1) return false;
        size_t sig_len = 0;
        if (EVP_DigestSign(md.get(), nullptr, &sig_len, message.data(), message.size()) != 1 || sig_len == 0) return false;
        der_signature.assign(sig_len, 0);
        if (EVP_DigestSign(md.get(), der_signature.data(), &sig_len, message.data(), message.size()) != 1) {
            der_signature.clear();
            return false;
        }
        der_signature.resize(sig_len);
        return true;
    }

    // Not part of CryptoBackend: verification helper (tests, diagnostics).
    static bool verify_es256(const Bytes& spki_der, const Bytes& message, const Bytes& der_signature) {
        const unsigned char* p = spki_der.data();
        Pkey key(d2i_PUBKEY(nullptr, &p, static_cast<long>(spki_der.size())));
        if (!key) return false;
        std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> md(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
        if (!md || EVP_DigestVerifyInit(md.get(), nullptr, EVP_sha256(), nullptr, key.get()) != 1) return false;
        return EVP_DigestVerify(md.get(), der_signature.data(), der_signature.size(), message.data(), message.size()) == 1;
    }

private:
    // ==================== PRIVATE HELPERS ====================
    struct PkeyDel { void operator()(EVP_PKEY* k) const { EVP_PKEY_free(k); } };
    struct CtxDel { void operator()(EVP_CIPHER_CTX* c) const { EVP_CIPHER_CTX_free(c); } };
    using Pkey = std::unique_ptr<EVP_PKEY, PkeyDel>;
    using CipherCtx = std::unique_ptr<EVP_CIPHER_CTX, CtxDel>;

    static bool fail(Bytes& out) {
        secure_wipe(out);
        return false;
    }

    static EVP_PKEY* load_private_key(const Bytes& pkcs8) {
        const unsigned char* p = pkcs8.data();
        PKCS8_PRIV_KEY_INFO* p8 = d2i_PKCS8_PRIV_KEY_INFO(nullptr, &p, static_cast<long>(pkcs8.size()));
        if (!p8) return nullptr;
        EVP_PKEY* key = EVP_PKCS82PKEY(p8);
        PKCS8_PRIV_KEY_INFO_free(p8);
        return key;
    }
};

}  // namespace passkeys
}  // namespace horeyeus
