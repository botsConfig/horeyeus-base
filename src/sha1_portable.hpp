#pragma once

// SHA-1 and HMAC-SHA1 in plain C++ (FIPS 180-4, RFC 2104). Used only for TOTP codes (RFC 6238 is defined
// over HMAC-SHA1), where SHA-1's collision weakness does not matter. No OpenSSL, no platform headers.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace horeyeus::sha1 {

namespace detail {
inline uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
inline void wipe(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    while (n--) *v++ = 0;
}
}  // namespace detail

struct Ctx {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint8_t buf[64] = {0};
    size_t used = 0;
    uint64_t total = 0;

    void block(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = (static_cast<uint32_t>(p[i * 4]) << 24) | (static_cast<uint32_t>(p[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(p[i * 4 + 2]) << 8) | static_cast<uint32_t>(p[i * 4 + 3]);
        for (int i = 16; i < 80; ++i) w[i] = detail::rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const uint32_t t = detail::rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = detail::rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
        detail::wipe(w, sizeof w);
    }

    void update(const uint8_t* data, size_t n) {
        total += n;
        while (n > 0) {
            const size_t take = n < 64 - used ? n : 64 - used;
            std::memcpy(buf + used, data, take);
            used += take;
            data += take;
            n -= take;
            if (used == 64) {
                block(buf);
                used = 0;
            }
        }
    }

    void finish(uint8_t out[20]) {
        const uint64_t bits = total * 8;
        const uint8_t pad80 = 0x80, zero = 0;
        update(&pad80, 1);
        while (used != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
        update(len, 8);
        for (int i = 0; i < 5; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
            out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
            out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
        detail::wipe(buf, sizeof buf);
    }
};

inline std::vector<uint8_t> digest(const uint8_t* data, size_t n) {
    Ctx c;
    c.update(data, n);
    std::vector<uint8_t> out(20);
    c.finish(out.data());
    return out;
}

// HMAC-SHA1 (RFC 2104). Returns 20 bytes. Key and inner state are wiped before returning.
inline std::vector<uint8_t> hmac(const uint8_t* key, size_t key_len, const uint8_t* msg, size_t msg_len) {
    uint8_t k[64] = {0};
    if (key_len > 64) {
        Ctx c;
        c.update(key, key_len);
        c.finish(k);  // 20 bytes, rest stays zero
    } else if (key_len > 0) {
        std::memcpy(k, key, key_len);
    }
    uint8_t ipad[64], opad[64], inner[20];
    for (int i = 0; i < 64; ++i) {
        ipad[i] = static_cast<uint8_t>(k[i] ^ 0x36);
        opad[i] = static_cast<uint8_t>(k[i] ^ 0x5c);
    }
    Ctx a;
    a.update(ipad, 64);
    a.update(msg, msg_len);
    a.finish(inner);
    Ctx b;
    b.update(opad, 64);
    b.update(inner, 20);
    std::vector<uint8_t> out(20);
    b.finish(out.data());
    detail::wipe(k, sizeof k);
    detail::wipe(ipad, sizeof ipad);
    detail::wipe(opad, sizeof opad);
    detail::wipe(inner, sizeof inner);
    return out;
}

}  // namespace horeyeus::sha1
