#pragma once

// AES-256-GCM built on a single-block encrypt callback. Pure C++: no OpenSSL, no platform headers, so a
// platform that only offers a raw AES block primitive (macOS CommonCrypto ECB) can still produce and
// verify standard GCM. Output layout matches passkeys::CryptoBackend: ciphertext || 16-byte tag.
//
//   H  = E(0^128)                       (hash subkey)
//   J0 = IV(96 bit) || 0x00000001       (only 96-bit IVs are accepted)
//   C  = P xor E(inc32(J0)), E(inc32^2(J0)), ...
//   T  = E(J0) xor GHASH_H(A, C)        (GF(2^128), NIST SP 800-38D)
//
// Nothing here logs. The hash subkey, key stream and counter blocks are wiped on exit.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace horeyeus::gcm {

using Bytes = std::vector<uint8_t>;
// AES-256 encrypt of ONE 16-byte block under a fixed key.
using BlockFn = std::function<bool(const uint8_t in[16], uint8_t out[16])>;
using KeyedBlockFactory = std::function<BlockFn(const Bytes& key32)>;

namespace detail {

inline void wipe(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    while (n--) *v++ = 0;
}

struct Wipe {
    void* p;
    size_t n;
    ~Wipe() { wipe(p, n); }
};

inline uint64_t load64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}
inline void store64(uint8_t* p, uint64_t v) {
    for (int i = 7; i >= 0; --i) {
        p[i] = static_cast<uint8_t>(v & 0xFF);
        v >>= 8;
    }
}

struct Block128 {
    uint64_t hi = 0, lo = 0;
};

// X * H in GF(2^128) with the GCM bit order. Branch-free in the secret data.
inline Block128 gf_mul(const Block128& x, const Block128& h) {
    Block128 z, v = h;
    for (int i = 0; i < 128; ++i) {
        const uint64_t bit = i < 64 ? (x.hi >> (63 - i)) & 1 : (x.lo >> (127 - i)) & 1;
        const uint64_t mask = 0 - bit;
        z.hi ^= v.hi & mask;
        z.lo ^= v.lo & mask;
        const uint64_t lsb_mask = 0 - (v.lo & 1);
        v.lo = (v.lo >> 1) | (v.hi << 63);
        v.hi = (v.hi >> 1) ^ (0xE100000000000000ULL & lsb_mask);
    }
    return z;
}

// Feeds data, zero padded to a whole number of blocks, into the running GHASH state y.
inline void ghash_update(Block128& y, const Block128& h, const uint8_t* data, size_t n) {
    size_t off = 0;
    while (off < n) {
        uint8_t blk[16] = {0};
        const size_t take = n - off < 16 ? n - off : 16;
        std::memcpy(blk, data + off, take);
        y.hi ^= load64(blk);
        y.lo ^= load64(blk + 8);
        y = gf_mul(y, h);
        off += take;
    }
}

constexpr uint64_t kMaxBlocks = 0xFFFFFFFEULL;  // 2^32 - 2 counter blocks after J0

inline bool size_ok(size_t aad_len, size_t text_len) {
    const uint64_t t = static_cast<uint64_t>(text_len);
    if (t > kMaxBlocks * 16) return false;
    if (static_cast<uint64_t>(aad_len) >= (1ULL << 61)) return false;
    return true;
}

inline void inc32(uint8_t ctr[16]) {
    for (int i = 15; i >= 12; --i)
        if (++ctr[i] != 0) break;
}

// Computes GHASH(aad, ct) xor E(J0) into tag16. False when the block function fails.
inline bool compute_tag(const BlockFn& enc, const Bytes& iv, const Bytes& aad, const uint8_t* ct, size_t ct_len,
                        uint8_t tag16[16]) {
    uint8_t zero[16] = {0}, hbytes[16] = {0}, j0[16] = {0}, ej0[16] = {0};
    const Wipe w1{hbytes, sizeof hbytes}, w2{ej0, sizeof ej0};
    if (!enc(zero, hbytes)) return false;
    std::memcpy(j0, iv.data(), 12);
    j0[15] = 1;
    if (!enc(j0, ej0)) return false;
    Block128 h;
    h.hi = load64(hbytes);
    h.lo = load64(hbytes + 8);
    const Wipe wh{&h, sizeof h};
    Block128 y;
    ghash_update(y, h, aad.data(), aad.size());
    ghash_update(y, h, ct, ct_len);
    y.hi ^= static_cast<uint64_t>(aad.size()) * 8;
    y.lo ^= static_cast<uint64_t>(ct_len) * 8;
    y = gf_mul(y, h);
    store64(tag16, y.hi ^ load64(ej0));
    store64(tag16 + 8, y.lo ^ load64(ej0 + 8));
    return true;
}

// out = in xor keystream starting at inc32(J0). in and out may be the same buffer.
inline bool ctr_xor(const BlockFn& enc, const Bytes& iv, const uint8_t* in, size_t n, uint8_t* out) {
    uint8_t ctr[16] = {0}, ks[16] = {0};
    const Wipe w1{ctr, sizeof ctr}, w2{ks, sizeof ks};
    std::memcpy(ctr, iv.data(), 12);
    ctr[15] = 1;
    size_t off = 0;
    while (off < n) {
        inc32(ctr);
        if (!enc(ctr, ks)) return false;
        const size_t take = n - off < 16 ? n - off : 16;
        for (size_t i = 0; i < take; ++i) out[off + i] = static_cast<uint8_t>(in[off + i] ^ ks[i]);
        off += take;
    }
    return true;
}

}  // namespace detail

// output = ciphertext || 16-byte tag.
inline bool seal(const BlockFn& enc, const Bytes& iv12, const Bytes& aad, const Bytes& plaintext,
                 Bytes& ciphertext_and_tag) {
    ciphertext_and_tag.clear();
    if (!enc || iv12.size() != 12 || !detail::size_ok(aad.size(), plaintext.size())) return false;
    Bytes out(plaintext.size() + 16);
    if (!detail::ctr_xor(enc, iv12, plaintext.data(), plaintext.size(), out.data())) return false;
    if (!detail::compute_tag(enc, iv12, aad, out.data(), plaintext.size(), out.data() + plaintext.size())) {
        detail::wipe(out.data(), out.size());
        return false;
    }
    ciphertext_and_tag.swap(out);
    return true;
}

// False on a bad tag (constant-time compare, nothing decrypted) or bad input; plaintext is left empty.
inline bool open(const BlockFn& enc, const Bytes& iv12, const Bytes& aad, const Bytes& ciphertext_and_tag,
                 Bytes& plaintext) {
    plaintext.clear();
    if (!enc || iv12.size() != 12 || ciphertext_and_tag.size() < 16) return false;
    const size_t ct_len = ciphertext_and_tag.size() - 16;
    if (!detail::size_ok(aad.size(), ct_len)) return false;
    uint8_t tag[16] = {0};
    const detail::Wipe wt{tag, sizeof tag};
    if (!detail::compute_tag(enc, iv12, aad, ciphertext_and_tag.data(), ct_len, tag)) return false;
    uint8_t diff = 0;
    for (int i = 0; i < 16; ++i) diff = static_cast<uint8_t>(diff | (tag[i] ^ ciphertext_and_tag[ct_len + i]));
    if (diff != 0) return false;
    Bytes out(ct_len);
    if (!detail::ctr_xor(enc, iv12, ciphertext_and_tag.data(), ct_len, out.data())) {
        detail::wipe(out.data(), out.size());
        return false;
    }
    plaintext.swap(out);
    return true;
}

namespace detail {

inline Bytes unhex(const char* s) {
    Bytes out;
    auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10; };
    for (; s[0] && s[1]; s += 2) out.push_back(static_cast<uint8_t>(hv(s[0]) * 16 + hv(s[1])));
    return out;
}

struct Vector {
    const char *key, *iv, *aad, *pt, *ct, *tag;
};

}  // namespace detail

// AES-256-GCM known-answer vectors: McGrew-Viega test cases 13-16 (empty, one block, multi-block, non block
// multiple with AAD) plus two cases with AAD checked against an independent implementation (empty plaintext
// with AAD, a single partial block). True only if every vector seals to the expected bytes AND opens back,
// and a flipped tag bit is rejected.
inline bool self_test(const KeyedBlockFactory& make) {
    using detail::unhex;
    static const char* kZeroKey = "0000000000000000000000000000000000000000000000000000000000000000";
    static const char* kKey = "feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308";
    static const char* kIv = "cafebabefacedbaddecaf888";
    static const char* kPt64 =
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b391aafd255";
    static const char* kCt64 =
        "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
        "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662898015ad";
    static const char* kPt60 =
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39";
    static const char* kCt60 =
        "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
        "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662";
    static const char* kAad20 = "feedfacedeadbeeffeedfacedeadbeefabaddad2";
    static const detail::Vector kVectors[] = {
        {kZeroKey, "000000000000000000000000", "", "", "", "530f8afbc74536b9a963b4f1c4cb738b"},
        {kZeroKey, "000000000000000000000000", "", "00000000000000000000000000000000",
         "cea7403d4d606b6e074ec5d3baf39d18", "d0d1c8a799996bf0265b98b5d48ab919"},
        {kKey, kIv, "", kPt64, kCt64, "b094dac5d93471bdec1a502270e3cc6c"},
        {kKey, kIv, kAad20, kPt60, kCt60, "76fc6ece0f4e1768cddf8853bb2d551b"},
        {kKey, kIv, kAad20, "", "", "9f6be07603c0b0bd1272854063e9c9ba"},
        {kKey, kIv, "abaddad2", "d9313225f8", "522dc1f099", "a1ba7a7c6d7bf8a70dc926b12822d661"},
    };
    if (!make) return false;
    for (const detail::Vector& v : kVectors) {
        const Bytes key = unhex(v.key), iv = unhex(v.iv), aad = unhex(v.aad), pt = unhex(v.pt);
        Bytes expect = unhex(v.ct);
        const Bytes tag = unhex(v.tag);
        expect.insert(expect.end(), tag.begin(), tag.end());
        const BlockFn enc = make(key);
        if (!enc) return false;
        Bytes sealed, opened;
        if (!seal(enc, iv, aad, pt, sealed) || sealed != expect) return false;
        if (!open(enc, iv, aad, sealed, opened) || opened != pt) return false;
        Bytes bad = sealed;
        bad.back() = static_cast<uint8_t>(bad.back() ^ 0x01);
        if (open(enc, iv, aad, bad, opened) || !opened.empty()) return false;
        // A flipped ciphertext bit or a different AAD must fail as well.
        if (!pt.empty()) {
            Bytes bad_ct = sealed;
            bad_ct[0] = static_cast<uint8_t>(bad_ct[0] ^ 0x80);
            if (open(enc, iv, aad, bad_ct, opened)) return false;
        }
        Bytes other_aad = aad;
        other_aad.push_back(0x5a);
        if (open(enc, iv, other_aad, sealed, opened)) return false;
    }
    return true;
}

}  // namespace horeyeus::gcm
