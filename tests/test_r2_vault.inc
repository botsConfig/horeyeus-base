// Tests for round 2, unit "vault" (shared code): portable AES-256-GCM (gcm_portable.hpp), pure C++ SHA-1 /
// HMAC-SHA1 for TOTP, and the vault working through them with the on-disk format unchanged. Included by
// tests/test_suite.cpp after the CHECK macro. Every path lives under horeyeus::platform::temp_root_dir().
#include "../src/gcm_portable.hpp"
#include "../src/sha1_portable.hpp"
#include "../src/password_gen.hpp"
#include "test_crypto.hpp"

#if defined(__linux__)
#include <openssl/hmac.h>
#endif

namespace r2vault {

namespace gcm = horeyeus::gcm;
using horeyeus::passkeys::Bytes;

// AES-256 single-block encrypt of the platform (ECB): the primitive macOS CommonCrypto offers.
static gcm::BlockFn ecb_block_fn(const Bytes& key32) { return test_crypto::aes256_block_fn(key32); }

// A deliberately wrong factory: flips one output bit of the last byte.
static gcm::BlockFn wrong_block_fn(const Bytes& key32) {
    gcm::BlockFn good = ecb_block_fn(key32);
    if (!good) return nullptr;
    return [good](const uint8_t in[16], uint8_t out[16]) {
        if (!good(in, out)) return false;
        out[15] ^= 0x01;
        return true;
    };
}

static Bytes rnd(test_crypto::PlatformCryptoBackend& c, size_t n) {
    Bytes b(n);
    if (n) c.random_bytes(b.data(), n);
    return b;
}

static std::string hex_encode(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string o;
    for (uint8_t c : b) {
        o.push_back(d[c >> 4]);
        o.push_back(d[c & 15]);
    }
    return o;
}

static Bytes hex(const std::string& h) {
    Bytes o;
    auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10; };
    for (size_t i = 0; i + 1 < h.size(); i += 2) o.push_back(static_cast<uint8_t>(hv(h[i]) * 16 + hv(h[i + 1])));
    return o;
}

// CryptoBackend that runs AES-GCM through gcm_portable (as the macOS backend will) and everything else
// through the platform's crypto.
class PortableGcmBackend final : public horeyeus::passkeys::CryptoBackend {
public:
    bool random_bytes(uint8_t* out, size_t n) override { return base_.random_bytes(out, n); }
    Bytes sha256(const uint8_t* d, size_t n) override { return base_.sha256(d, n); }
    bool pbkdf2_sha256(const std::string& p, const Bytes& s, uint32_t it, size_t len, Bytes& out) override {
        return base_.pbkdf2_sha256(p, s, it, len, out);
    }
    bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& pt, Bytes& out) override {
        return gcm::seal(ecb_block_fn(key), iv, aad, pt, out);
    }
    bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ct, Bytes& out) override {
        return gcm::open(ecb_block_fn(key), iv, aad, ct, out);
    }
    bool generate_p256(const std::string& id, horeyeus::passkeys::GeneratedKey& out) override { return base_.generate_p256(id, out); }
    bool sign_es256(const Bytes& blob, const Bytes& msg, Bytes& sig) override { return base_.sign_es256(blob, msg, sig); }

private:
    test_crypto::PlatformCryptoBackend base_;
};

}  // namespace r2vault

static int r2_vault_tests() {
    namespace gcm = horeyeus::gcm;
    namespace hy = horeyeus;
    using r2vault::hex;
    using r2vault::Bytes;
    test_crypto::PlatformCryptoBackend native;

    // ---- S1: known-answer vectors and self test
    CHECK(gcm::self_test(r2vault::ecb_block_fn), "gcm self_test passes with a correct AES-256 block function");
    CHECK(!gcm::self_test(r2vault::wrong_block_fn), "gcm self_test fails with a wrong block function");
    CHECK(!gcm::self_test(gcm::KeyedBlockFactory()), "gcm self_test fails without a factory");
    {
        const Bytes key = hex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
        const Bytes iv = hex("cafebabefacedbaddecaf888");
        const Bytes aad = hex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
        const Bytes pt = hex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
        Bytes out;
        CHECK(gcm::seal(r2vault::ecb_block_fn(key), iv, aad, pt, out) &&
                  out == hex("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f66276fc6ece0f4e1768cddf8853bb2d551b"),
              "gcm McGrew-Viega test case 16 (AAD, 60 bytes)");
        // Only 96-bit IVs.
        CHECK(!gcm::seal(r2vault::ecb_block_fn(key), Bytes(16, 1), aad, pt, out) && out.empty(), "gcm rejects a 128-bit IV");
        CHECK(!gcm::seal(r2vault::ecb_block_fn(key), Bytes(8, 1), aad, pt, out), "gcm rejects a 64-bit IV");
        Bytes plain;
        CHECK(!gcm::open(r2vault::ecb_block_fn(key), Bytes(13, 1), aad, Bytes(40, 0), plain), "gcm open rejects a 13-byte IV");
        CHECK(!gcm::open(r2vault::ecb_block_fn(key), iv, aad, Bytes(15, 0), plain), "gcm open rejects input shorter than a tag");
        CHECK(!gcm::seal(gcm::BlockFn(), iv, aad, pt, out), "gcm seal rejects an empty block function");
        gcm::BlockFn failing = [](const uint8_t*, uint8_t*) { return false; };
        CHECK(!gcm::seal(failing, iv, aad, pt, out) && out.empty(), "gcm seal reports a failing block function");
    }

    // ---- S1: 200 random cases against the platform's GCM, byte for byte (on macOS both sides are gcm_portable)
    for (int i = 0; i < 200; ++i) {
        const Bytes key = r2vault::rnd(native, 32), iv = r2vault::rnd(native, 12);
        Bytes lens = r2vault::rnd(native, 2);
        const Bytes aad = r2vault::rnd(native, i % 4 == 0 ? 0 : lens[0] % 40);
        const size_t plen = static_cast<size_t>(lens[1]) * 301 / 256;  // 0..300
        const Bytes pt = r2vault::rnd(native, i < 20 ? static_cast<size_t>(i * 17 % 301) : plen);
        Bytes mine, theirs, back;
        const gcm::BlockFn enc = r2vault::ecb_block_fn(key);
        CHECK(gcm::seal(enc, iv, aad, pt, mine) && native.aes256gcm_encrypt(key, iv, aad, pt, theirs), "gcm random: both seal");
        CHECK(mine == theirs, "gcm random: seal equals the platform's byte for byte");
        CHECK(gcm::open(enc, iv, aad, theirs, back) && back == pt, "gcm random: open accepts the platform's output");
        CHECK(native.aes256gcm_decrypt(key, iv, aad, mine, back) && back == pt, "gcm random: the platform accepts our output");
    }

    // ---- S1: tampering
    {
        const Bytes key = r2vault::rnd(native, 32), iv = r2vault::rnd(native, 12), aad = r2vault::rnd(native, 20);
        const Bytes pt = r2vault::rnd(native, 77);
        const gcm::BlockFn enc = r2vault::ecb_block_fn(key);
        Bytes sealed, out;
        CHECK(gcm::seal(enc, iv, aad, pt, sealed) && sealed.size() == pt.size() + 16, "gcm tamper: seal");
        Bytes bad = sealed;
        bad[10] ^= 0x04;
        CHECK(!gcm::open(enc, iv, aad, bad, out) && out.empty(), "gcm tamper: flipped ciphertext bit is rejected");
        bad = sealed;
        bad.back() ^= 0x80;
        CHECK(!gcm::open(enc, iv, aad, bad, out) && out.empty(), "gcm tamper: flipped tag bit is rejected");
        bad = sealed;
        bad.erase(bad.begin());
        CHECK(!gcm::open(enc, iv, aad, bad, out), "gcm tamper: truncated input is rejected");
        Bytes aad2 = aad;
        aad2[0] ^= 1;
        CHECK(!gcm::open(enc, iv, aad2, sealed, out) && out.empty(), "gcm tamper: changed AAD is rejected");
        Bytes iv2 = iv;
        iv2[11] ^= 1;
        CHECK(!gcm::open(enc, iv2, aad, sealed, out) && out.empty(), "gcm tamper: changed IV is rejected");
        const Bytes key2 = r2vault::rnd(native, 32);
        CHECK(!gcm::open(r2vault::ecb_block_fn(key2), iv, aad, sealed, out), "gcm tamper: another key is rejected");
        CHECK(gcm::open(enc, iv, aad, sealed, out) && out == pt, "gcm tamper: the untouched input still opens");
    }

    // ---- S2: SHA-1 and HMAC-SHA1 (RFC 3174 / RFC 2202)
    {
        auto sha_hex = [](const std::string& s) {
            const auto d = hy::sha1::digest(reinterpret_cast<const uint8_t*>(s.data()), s.size());
            return r2vault::hex_encode(d);
        };
        CHECK(sha_hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1 abc");
        CHECK(sha_hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709", "sha1 empty");
        CHECK(sha_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "84983e441c3bd26ebaae4aa1f95129e5e54670f1",
              "sha1 two-block message");
        CHECK(sha_hex(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f", "sha1 million a");
        auto hm = [](const Bytes& key, const std::string& msg) {
            return r2vault::hex_encode(hy::sha1::hmac(key.data(), key.size(), reinterpret_cast<const uint8_t*>(msg.data()), msg.size()));
        };
        CHECK(hm(Bytes(20, 0x0b), "Hi There") == "b617318655057264e28bc0b6fb378c8ef146be00", "hmac-sha1 RFC 2202 case 1");
        CHECK(hm(Bytes{'J', 'e', 'f', 'e'}, "what do ya want for nothing?") == "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79",
              "hmac-sha1 RFC 2202 case 2");
        CHECK(hm(Bytes(20, 0xaa), std::string(50, '\xdd')) == "125d7342b9ac11cd91a39af48aa17b4f63f175d3", "hmac-sha1 RFC 2202 case 3");
        CHECK(hm(hex("0102030405060708090a0b0c0d0e0f10111213141516171819"), std::string(50, '\xcd')) ==
                  "4c9007f4026250c6bc8414f9bf50c86c2d7235da", "hmac-sha1 RFC 2202 case 4");
        CHECK(hm(Bytes(20, 0x0c), "Test With Truncation") == "4c1a03424b55e07fe7f27be1d58bb9324a9a5a04", "hmac-sha1 RFC 2202 case 5");
        CHECK(hm(Bytes(80, 0xaa), "Test Using Larger Than Block-Size Key - Hash Key First") == "aa4ae5e15272d00e95705637ce8a3b55ed402112",
              "hmac-sha1 RFC 2202 case 6 (key longer than the block)");
        CHECK(hm(Bytes(80, 0xaa), "Test Using Larger Than Block-Size Key and Larger Than One Block-Size Data") ==
                  "e8e99d0f45237d786d6bbaa7965c7808bbff1a91", "hmac-sha1 RFC 2202 case 7");
#if defined(__linux__)
        // Cross-check against OpenSSL on random inputs, key and message lengths around the block size.
        for (int i = 0; i < 100; ++i) {
            const Bytes key = r2vault::rnd(native, static_cast<size_t>(i * 3 % 131)), msg = r2vault::rnd(native, static_cast<size_t>(i * 7 % 200));
            unsigned char mac[EVP_MAX_MD_SIZE];
            unsigned int mlen = 0;
            static const unsigned char kNone = 0;  // OpenSSL treats a null key pointer as "reuse the old key"
            HMAC(EVP_sha1(), key.empty() ? &kNone : key.data(), static_cast<int>(key.size()), msg.empty() ? &kNone : msg.data(), msg.size(), mac, &mlen);
            const auto mine = hy::sha1::hmac(key.data(), key.size(), msg.data(), msg.size());
            CHECK(mlen == 20 && Bytes(mac, mac + 20) == mine, "hmac-sha1 equals OpenSSL");
        }
#endif
    }

    // ---- S2: TOTP (RFC 6238 appendix B, SHA1, 8 digits, secret "12345678901234567890")
    {
        const std::string sec = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
        CHECK(hy::totp_code(sec, 59, 8) == "94287082", "totp RFC 6238 t=59");
        CHECK(hy::totp_code(sec, 1111111109, 8) == "07081804", "totp RFC 6238 t=1111111109");
        CHECK(hy::totp_code(sec, 1111111111, 8) == "14050471", "totp RFC 6238 t=1111111111");
        CHECK(hy::totp_code(sec, 1234567890, 8) == "89005924", "totp RFC 6238 t=1234567890");
        CHECK(hy::totp_code(sec, 2000000000, 8) == "69279037", "totp RFC 6238 t=2000000000");
        CHECK(hy::totp_code(sec, 20000000000LL, 8) == "65353130", "totp RFC 6238 t=20000000000");
        CHECK(hy::totp_code("JBSWY3DPEHPK3PXP", 1111111111) == "358462", "totp default 6 digits");
        CHECK(hy::totp_code("not base32!", 59).empty(), "totp rejects a bad secret");
    }

    // ---- S3: password generator still works with the system random source
    {
        const std::string a = hy::generate_password(24, true), b = hy::generate_password(24, true);
        CHECK(a.size() == 24 && b.size() == 24 && a != b, "password generator returns distinct random passwords");
    }

    // ---- S2: vault format unchanged. Fixture written by an independent implementation (PBKDF2 + AES-GCM in
    // Python, fixed salt a0..af and IV 10..1b) before the portable rewrite.
    {
        const std::string fixture =
            "48595641554c5431a0a1a2a3a4a5a6a7a8a9aaabacadaeaf101112131415161718191a1b7171cdb1e27c21bbab6b998281d8f523196810731958a4df0a474e1ba66d8ecd3cd66d7b0a3a6fe47ebc85c4619637e5205750c85be7855f6df96fd17a724cd8a2aa346de0606192169a99b770c845e09eebccce853126b15e5b51ee96b3a35a9c4d13688baad4f444c2350e6ee0ada47aa474a65d31d45c5fe71ad0391cfd7af4222694af6819e3f2505199a2dc999adda45c405e3cd8fe8f6ea4f289232f8b4c4d498f49abb285f7273ca59d541e9cb0dc6e00729910e05df83f38af4fe4491d5e40afbb386f023bde9f41e98b63651265ef23cbd9c688a91cb6b41922f1";
        const Bytes file = hex(fixture);
        const fs::path dir = test_tmp_path("r2-vault-dir");
        fs::remove_all(dir);
        fs::create_directories(dir);
        for (int backend = 0; backend < 2; ++backend) {
            // backend 0: the platform's GCM, backend 1: gcm_portable on an ECB block function
            r2vault::PortableGcmBackend portable;
            hy::passkeys::CryptoBackend& crypto = backend == 0 ? static_cast<hy::passkeys::CryptoBackend&>(native) : portable;
            const fs::path path = dir / ("old-" + std::to_string(backend) + ".bin");
            {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
            }
            hy::Vault v(crypto, path);
            CHECK(v.unlock("wrong master password").size() > 0 && !v.unlocked(), "old vault: wrong master password is refused");
            CHECK(v.unlock("correct horse battery staple").empty() && v.unlocked(), "old vault file opens (format unchanged)");
            std::vector<hy::VaultEntry> all = v.list();
            CHECK(all.size() == 2, "old vault: two entries");
            if (all.size() == 2) {
                CHECK(all[0].host == "example.com" && all[0].username == "alice" && all[0].password == "pw\xc3\xa9 one" && !all[0].has_totp(),
                      "old vault: entry without 2FA");
                CHECK(all[1].host == "mail.example.org" && all[1].password == "S3cret!/x" && all[1].totp == "JBSWY3DPEHPK3PXP",
                      "old vault: entry with a TOTP secret");
                CHECK(v.totp_now(all[1].id, 1111111111) == "358462", "old vault: totp_now");
            }
            // Writing through the new code keeps the header and stays readable by the other backend.
            CHECK(v.add("https://New.Example.com/login", "carol", "pa55word-new").empty(), "old vault: add an entry");
            CHECK(v.list().size() == 3, "old vault: three entries after add");
            v.lock();
            Bytes after;
            {
                std::ifstream in(path, std::ios::binary);
                after.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            CHECK(after.size() > 52 && std::equal(file.begin(), file.begin() + 24, after.begin()),
                  "vault rewrite keeps magic and salt");
            CHECK(after != file, "vault rewrite uses a fresh IV and content");
            hy::passkeys::CryptoBackend& other = backend == 0 ? static_cast<hy::passkeys::CryptoBackend&>(portable) : native;
            hy::Vault v2(other, path);
            CHECK(v2.unlock("correct horse battery staple").empty() && v2.list().size() == 3,
                  "vault written by one GCM implementation opens with the other");
        }
        // A fresh vault through the portable backend: create, add, set_totp, lock, unlock.
        r2vault::PortableGcmBackend portable;
        const fs::path path = dir / "fresh.bin";
        hy::Vault v(portable, path);
        CHECK(v.create("a long enough master").empty() && v.unlocked(), "portable backend: create");
        CHECK(v.add("example.com", "dave", "pw-for-dave").empty(), "portable backend: add");
        const auto list = v.list();
        CHECK(list.size() == 1 && v.set_totp(list[0].id, "jbsw y3dp-ehpk3pxp") && v.totp_now(list[0].id, 59) == "996554",
              "portable backend: set_totp and totp_now");
        const hy::VaultHealth health = hy::vault_health(v.list());
        CHECK(health.reused_ids.empty(), "vault_health compiles and runs on every platform");
        v.lock();
        CHECK(!v.unlocked() && v.unlock("a long enough master").empty() && v.list().size() == 1, "portable backend: lock and unlock");
        fs::remove_all(dir);
    }
    return 0;
}
