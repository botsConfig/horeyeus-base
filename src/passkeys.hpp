#pragma once

// Prowseir Passkeys — built-in WebAuthn platform authenticator (portable core).
//
// Linux WebKitGTK distro builds ship without ENABLE_WEB_AUTHN and macOS WKWebView only does WebAuthn
// for apps holding Apple's restricted browser entitlement, so Prowseir provides its own authenticator:
//   page JS  --(top-frame shim, kPasskeyShimTemplate)-->  "horeyeusPasskey" script message handler
//            --> Authenticator::handle(request, native origin, PromptUi)  --> reply JSON --> shim
// Platform code supplies a CryptoBackend (OpenSSL on Linux: passkeys_openssl.hpp) and a PromptUi
// (non-modal GTK dialog on Linux, NSAlert sheet on macOS), and optionally an OsSecretStore that is mixed
// into the PIN KEK (Linux: Secret Service). Windows WebView2 keeps its native WebAuthn and never loads this shim.
//
// Known limitation: there is no Public Suffix List. rpIds are rejected when they are a single label
// or one of the small hard-coded multi-part public suffixes in kKnownPublicSuffixes; any other
// public suffix (e.g. "example.pvt.k12.ma.us") is not detected.

#include "config.hpp"
#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace horeyeus {
namespace passkeys {

using Bytes = std::vector<uint8_t>;

// ==================== CONSTANTS ====================
inline constexpr const char* kAuthenticatorName = "HOR EYE US Passkeys";
inline constexpr const char* kMessageHandlerName = "horeyeusPasskey";
inline constexpr const char* kStoreFileName = "passkeys.json";
inline constexpr const char* kKdfName = "PBKDF2-HMAC-SHA256";
inline constexpr const char* kPinVerifierPlaintext = "HOR EYE US Passkeys PIN verifier v1";
inline constexpr const char* kPinVerifierAad = "horeyeus-passkey-pin-verifier-v1";
// AAGUID 7b3e91c4-520d-4f8a-b619-e247c05d3a9f (random, fixed for Prowseir Passkeys).
inline constexpr std::array<uint8_t, 16> kAaguid = {0x7b, 0x3e, 0x91, 0xc4, 0x52, 0x0d, 0x4f, 0x8a,
                                                    0xb6, 0x19, 0xe2, 0x47, 0xc0, 0x5d, 0x3a, 0x9f};
inline constexpr const char* kAaguidString = "7b3e91c4-520d-4f8a-b619-e247c05d3a9f";
inline constexpr int kAlgES256 = -7;
inline constexpr uint32_t kPbkdf2Iterations = 600000;
inline constexpr size_t kMinPinLength = 6;          // store bound to an OS keyring secret
inline constexpr size_t kMinPinLengthUnbound = 8;   // no OS secret: longer PIN, not only digits
inline constexpr const char* kKekInfoV2 = "horeyeus-passkey-kek-v2";
inline constexpr long long kMinPromptVisibleMs = 1500;  // page "cancel" cannot close a prompt sooner
inline constexpr long long kBackoffBaseMs = 10000;      // first refusal window after a dismissed prompt
inline constexpr long long kBackoffMaxMs = 300000;
inline constexpr int kMaxPinAttempts = 5;
inline constexpr long long kLockoutMs = 60000;
inline constexpr long long kDefaultTimeoutMs = 300000;
inline constexpr long long kMinTimeoutMs = 10000;
inline constexpr long long kMaxTimeoutMs = 600000;
inline constexpr size_t kMaxRequestBytes = 64 * 1024;
inline constexpr uint8_t kFlagUP = 0x01;
inline constexpr uint8_t kFlagUV = 0x04;
inline constexpr uint8_t kFlagAT = 0x40;

// Small hard-coded list of multi-part public suffixes (no PSL; see header comment).
inline constexpr const char* kKnownPublicSuffixes[] = {
    "co.uk", "org.uk", "ac.uk", "gov.uk", "me.uk", "ltd.uk", "plc.uk",
    "com.au", "net.au", "org.au", "co.nz", "co.jp", "co.za", "co.in", "co.kr",
    "com.br", "com.cn", "com.mx", "com.tr", "com.sg",
    "github.io", "gitlab.io", "pages.dev", "workers.dev", "netlify.app", "vercel.app",
    "herokuapp.com", "web.app", "firebaseapp.com", "appspot.com", "blogspot.com",
    "azurewebsites.net", "cloudfront.net", "s3.amazonaws.com", "glitch.me", "fly.dev", "onrender.com",
};

// ==================== MEMORY HYGIENE ====================
inline void secure_wipe(void* p, size_t n) {
    volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
    while (n--) *v++ = 0;
}
inline void secure_wipe(Bytes& b) {
    if (!b.empty()) secure_wipe(b.data(), b.size());
    b.clear();
}
// Wipes the whole owned buffer (capacity, not just size): after a move or a shrink the old bytes still
// sit in the small-string / heap buffer beyond size(). resize() to capacity never reallocates.
inline void secure_wipe(std::string& s) {
    if (s.capacity() > 0) {
        s.resize(s.capacity());
        secure_wipe(&s[0], s.size());
    }
    s.clear();
}
// Copies a secret and wipes the source (never std::move a secret: SSO moves leave the bytes behind).
inline void take_secret(std::string& dst, std::string& src) {
    secure_wipe(dst);
    dst.assign(src);
    secure_wipe(src);
}
struct WipeGuard {
    Bytes& b;
    ~WipeGuard() { secure_wipe(b); }
};

inline Bytes to_bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
inline std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ==================== UTF-8 HELPERS ====================
inline std::string sanitize_utf8(const std::string& in) {
    static const char kRepl[] = "\xEF\xBF\xBD";
    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    const size_t n = in.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        if (c < 0x80) { out.push_back(static_cast<char>(c)); ++i; continue; }
        size_t len = 0;
        uint32_t cp = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
        else { out += kRepl; ++i; continue; }
        bool ok = (i + len <= n);
        for (size_t k = 1; ok && k < len; ++k) {
            const unsigned char cc = static_cast<unsigned char>(in[i + k]);
            if ((cc & 0xC0) != 0x80) ok = false;
            else cp = (cp << 6) | (cc & 0x3F);
        }
        if (ok && ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
                   (cp >= 0xD800 && cp <= 0xDFFF)))
            ok = false;
        if (!ok) { out += kRepl; ++i; continue; }
        out.append(in, i, len);
        i += len;
    }
    return out;
}

inline size_t utf8_length(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
    return n;
}

inline std::string utf8_truncate(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    return s.substr(0, cut);
}

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// True for code points that can forge extra lines or reorder text in a prompt: C0/C1 controls, DEL,
// zero-width and bidi marks/overrides/isolates, line/paragraph separators, BOM, Arabic letter mark.
inline bool is_display_unsafe_cp(uint32_t cp) {
    return cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || (cp >= 0x200B && cp <= 0x200F) || cp == 0x2028 ||
           cp == 0x2029 || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x2069) || cp == 0xFEFF ||
           cp == 0x061C || cp == 0x180E;
}

// Page-supplied names (rp.name, user.name, user.displayName) shown in prompts and on horeyeus://passkeys:
// valid UTF-8, one line (controls/bidi/zero-width removed, whitespace runs collapsed), at most max_chars
// code points with a trailing ellipsis when cut.
inline std::string sanitize_display_text(const std::string& in, size_t max_chars = 64) {
    const std::string s = sanitize_utf8(in);
    std::string out;
    size_t chars = 0;
    bool pending_space = false;
    bool cut = false;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
        uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
        for (size_t k = 1; k < len && i + k < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
        const bool space = cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x0B || cp == 0x0C ||
                           cp == 0x85 || cp == 0xA0 || cp == 0x2028 || cp == 0x2029 || cp == 0x3000;
        if (space) {
            pending_space = !out.empty();
        } else if (!is_display_unsafe_cp(cp)) {
            if (chars + (pending_space ? 1 : 0) + 1 > max_chars) { cut = true; break; }
            if (pending_space) { out.push_back(' '); ++chars; }
            pending_space = false;
            out.append(s, i, len);
            ++chars;
        }
        i += len;
    }
    if (cut) out += "\xE2\x80\xA6";  // U+2026
    return out;
}

// ==================== BASE64URL ====================
// RFC 4648 section 5, no padding on output.
inline std::string b64url_encode(const uint8_t* data, size_t n) {
    static constexpr char kAlpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve(((n + 2) / 3) * 4);
    size_t i = 0;
    for (; i + 2 < n; i += 3) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | data[i + 2];
        out.push_back(kAlpha[(v >> 18) & 63]);
        out.push_back(kAlpha[(v >> 12) & 63]);
        out.push_back(kAlpha[(v >> 6) & 63]);
        out.push_back(kAlpha[v & 63]);
    }
    if (n - i == 1) {
        const uint32_t v = uint32_t(data[i]) << 16;
        out.push_back(kAlpha[(v >> 18) & 63]);
        out.push_back(kAlpha[(v >> 12) & 63]);
    } else if (n - i == 2) {
        const uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
        out.push_back(kAlpha[(v >> 18) & 63]);
        out.push_back(kAlpha[(v >> 12) & 63]);
        out.push_back(kAlpha[(v >> 6) & 63]);
    }
    return out;
}
inline std::string b64url_encode(const Bytes& b) { return b64url_encode(b.data(), b.size()); }
inline std::string b64url_encode(const std::string& s) {
    return b64url_encode(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

inline bool is_b64url_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

// Strict decoder: base64url alphabet only, optional trailing '=' padding. Returns false on bad input.
inline bool b64url_decode(const std::string& in, Bytes& out) {
    out.clear();
    size_t len = in.size();
    while (len > 0 && in[len - 1] == '=') --len;
    if (in.size() - len > 2 || len % 4 == 1) return false;
    out.reserve((len * 3) / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < len; ++i) {
        const char c = in[i];
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '-') v = 62;
        else if (c == '_') v = 63;
        else { out.clear(); return false; }
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return true;
}

// ==================== MINIMAL JSON ====================
// Parse and serialize.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type(Type::Bool), boolean(b) {}
    Json(int v) : type(Type::Number), number(v) {}
    Json(unsigned v) : type(Type::Number), number(v) {}
    Json(long long v) : type(Type::Number), number(static_cast<double>(v)) {}
    Json(double v) : type(Type::Number), number(v) {}
    Json(const char* s) : type(Type::String), string(s ? s : "") {}
    Json(std::string s) : type(Type::String), string(std::move(s)) {}

    static Json array() { Json j; j.type = Type::Array; return j; }
    static Json object() { Json j; j.type = Type::Object; return j; }

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& m : members) if (m.first == key) return &m.second;
        return nullptr;
    }
    Json& set(const std::string& key, Json v) {
        type = Type::Object;
        for (auto& m : members) if (m.first == key) { m.second = std::move(v); return *this; }
        members.emplace_back(key, std::move(v));
        return *this;
    }
    Json& push(Json v) {
        type = Type::Array;
        items.push_back(std::move(v));
        return *this;
    }
    std::string get_string(const std::string& key, const std::string& fallback = "") const {
        const Json* v = find(key);
        return (v && v->is_string()) ? v->string : fallback;
    }
    double get_number(const std::string& key, double fallback = 0.0) const {
        const Json* v = find(key);
        return (v && v->is_number()) ? v->number : fallback;
    }
    bool get_bool(const std::string& key, bool fallback = false) const {
        const Json* v = find(key);
        return (v && v->is_bool()) ? v->boolean : fallback;
    }
    std::string dump() const;
};

// JSON string literal that is also safe to splice into JavaScript source (escapes < > & U+2028 U+2029).
inline std::string json_quote(const std::string& raw) {
    const std::string s = sanitize_utf8(raw);
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '<': out += "\\u003c"; break;
            case '>': out += "\\u003e"; break;
            case '&': out += "\\u0026"; break;
            default:
                if (c < 0x20 || c == 0x7F) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else if (c == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80 &&
                           (static_cast<unsigned char>(s[i + 2]) == 0xA8 || static_cast<unsigned char>(s[i + 2]) == 0xA9)) {
                    out += (static_cast<unsigned char>(s[i + 2]) == 0xA8) ? "\\u2028" : "\\u2029";
                    i += 2;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}

inline void json_dump_into(const Json& j, std::string& out) {
    switch (j.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += j.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!std::isfinite(j.number)) { out += "null"; break; }
            char buf[40];
            if (std::floor(j.number) == j.number && std::fabs(j.number) < 9007199254740992.0)
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(j.number));
            else
                std::snprintf(buf, sizeof(buf), "%.17g", j.number);
            out += buf;
            break;
        }
        case Json::Type::String: out += json_quote(j.string); break;
        case Json::Type::Array: {
            out.push_back('[');
            for (size_t i = 0; i < j.items.size(); ++i) {
                if (i) out.push_back(',');
                json_dump_into(j.items[i], out);
            }
            out.push_back(']');
            break;
        }
        case Json::Type::Object: {
            out.push_back('{');
            for (size_t i = 0; i < j.members.size(); ++i) {
                if (i) out.push_back(',');
                out += json_quote(j.members[i].first);
                out.push_back(':');
                json_dump_into(j.members[i].second, out);
            }
            out.push_back('}');
            break;
        }
    }
}

inline std::string Json::dump() const {
    std::string out;
    json_dump_into(*this, out);
    return out;
}

// ==================== JSON PARSER ====================
class JsonParser {
public:
    JsonParser(const std::string& text, size_t max_depth) : s_(text), max_depth_(max_depth) {}
    bool parse(Json& out) {
        skip_ws();
        if (!value(out, 0)) return false;
        skip_ws();
        return pos_ == s_.size();
    }

private:
    const std::string& s_;
    size_t max_depth_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }
    bool literal(const char* w) {
        const size_t n = std::strlen(w);
        if (s_.compare(pos_, n, w) != 0) return false;
        pos_ += n;
        return true;
    }
    bool value(Json& out, size_t depth) {
        if (depth > max_depth_ || pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { out = Json(std::string()); return string(out.string); }
        if (c == 't') { if (!literal("true")) return false; out = Json(true); return true; }
        if (c == 'f') { if (!literal("false")) return false; out = Json(false); return true; }
        if (c == 'n') { if (!literal("null")) return false; out = Json(); return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return number(out);
        return false;
    }
    bool object(Json& out, size_t depth) {
        out = Json::object();
        ++pos_;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
        while (pos_ < s_.size()) {
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '"') return false;
            std::string key;
            if (!string(key)) return false;
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            skip_ws();
            Json v;
            if (!value(v, depth + 1)) return false;
            out.set(key, std::move(v));
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == '}') { ++pos_; return true; }
            return false;
        }
        return false;
    }
    bool array(Json& out, size_t depth) {
        out = Json::array();
        ++pos_;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
        while (pos_ < s_.size()) {
            skip_ws();
            Json v;
            if (!value(v, depth + 1)) return false;
            out.items.push_back(std::move(v));
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == ']') { ++pos_; return true; }
            return false;
        }
        return false;
    }
    bool number(Json& out) {
        const size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == '0') ++pos_;
        else if (s_[pos_] >= '1' && s_[pos_] <= '9') { while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_; }
        else return false;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        const std::string text = s_.substr(start, pos_ - start);
        char* end = nullptr;
        const double v = std::strtod(text.c_str(), &end);
        if (!end || *end != '\0') return false;
        out = Json(v);
        return true;
    }
    bool hex4(uint32_t& v) {
        if (pos_ + 4 > s_.size()) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out) {
        out.clear();
        ++pos_;  // opening quote
        while (pos_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[pos_++]);
            if (c == '"') { out = sanitize_utf8(out); return true; }
            if (c < 0x20) return false;
            if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
            if (pos_ >= s_.size()) return false;
            const char e = s_[pos_++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        uint32_t lo = 0;
                        if (pos_ + 6 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            const size_t save = pos_;
                            pos_ += 2;
                            if (hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            else { pos_ = save; cp = 0xFFFD; }
                        } else {
                            cp = 0xFFFD;
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        cp = 0xFFFD;
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
};

inline bool json_parse(const std::string& text, Json& out, size_t max_depth = 32) {
    JsonParser p(text, max_depth);
    Json tmp;
    if (!p.parse(tmp)) return false;
    out = std::move(tmp);
    return true;
}

// ==================== MINIMAL CBOR ENCODER ====================
// RFC 8949 subset used by WebAuthn.
class CborWriter {
public:
    Bytes out;

    void head(uint8_t major, uint64_t v) {
        const uint8_t m = static_cast<uint8_t>(major << 5);
        if (v < 24) out.push_back(static_cast<uint8_t>(m | v));
        else if (v <= 0xFF) { out.push_back(m | 24); out.push_back(static_cast<uint8_t>(v)); }
        else if (v <= 0xFFFF) { out.push_back(m | 25); push_be(v, 2); }
        else if (v <= 0xFFFFFFFFull) { out.push_back(m | 26); push_be(v, 4); }
        else { out.push_back(m | 27); push_be(v, 8); }
    }
    void uint(uint64_t v) { head(0, v); }
    void integer(int64_t v) {
        if (v >= 0) head(0, static_cast<uint64_t>(v));
        else head(1, static_cast<uint64_t>(-(v + 1)));
    }
    void bytes(const uint8_t* d, size_t n) { head(2, n); out.insert(out.end(), d, d + n); }
    void bytes(const Bytes& b) { bytes(b.data(), b.size()); }
    void text(const std::string& s) { head(3, s.size()); out.insert(out.end(), s.begin(), s.end()); }
    void array(size_t n) { head(4, n); }
    void map(size_t n) { head(5, n); }

private:
    void push_be(uint64_t v, int n) {
        for (int i = n - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
    }
};

// ==================== WEBAUTHN DATA BUILDERS ====================
// COSE key, authenticatorData, attestation object, clientDataJSON.
// COSE_Key for an EC2 P-256 ES256 public key in CTAP2 canonical key order {1:2, 3:-7, -1:1, -2:x, -3:y}.
inline Bytes cose_ec2_p256_key(const Bytes& x, const Bytes& y) {
    if (x.size() != 32 || y.size() != 32) return {};
    CborWriter w;
    w.map(5);
    w.integer(1); w.integer(2);           // kty: EC2
    w.integer(3); w.integer(kAlgES256);   // alg: ES256
    w.integer(-1); w.integer(1);          // crv: P-256
    w.integer(-2); w.bytes(x);
    w.integer(-3); w.bytes(y);
    return w.out;
}

// authenticatorData = rpIdHash(32) | flags(1) | signCount(BE32) | [aaguid(16) | credIdLen(BE16) | credId | COSE key]
inline Bytes build_auth_data(const Bytes& rp_id_hash, uint8_t flags, uint32_t sign_count,
                             const Bytes* cred_id = nullptr, const Bytes* cose_key = nullptr) {
    Bytes out;
    if (rp_id_hash.size() != 32) return out;
    out.reserve(37 + (cred_id && cose_key ? 18 + cred_id->size() + cose_key->size() : 0));
    out.insert(out.end(), rp_id_hash.begin(), rp_id_hash.end());
    out.push_back(flags);
    out.push_back(static_cast<uint8_t>((sign_count >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((sign_count >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((sign_count >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(sign_count & 0xFF));
    if (cred_id && cose_key) {
        out.insert(out.end(), kAaguid.begin(), kAaguid.end());
        out.push_back(static_cast<uint8_t>((cred_id->size() >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(cred_id->size() & 0xFF));
        out.insert(out.end(), cred_id->begin(), cred_id->end());
        out.insert(out.end(), cose_key->begin(), cose_key->end());
    }
    return out;
}

// attestationObject {"fmt":"none","attStmt":{},"authData":h'..'} (canonical key order).
inline Bytes build_attestation_object_none(const Bytes& auth_data) {
    CborWriter w;
    w.map(3);
    w.text("fmt"); w.text("none");
    w.text("attStmt"); w.map(0);
    w.text("authData"); w.bytes(auth_data);
    return w.out;
}

// WebAuthn CCDToString: escapes only '"', '\\' and code points below U+0020 (as \u00xx).
inline std::string ccd_json_string(const std::string& raw) {
    const std::string s = sanitize_utf8(raw);
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
            out += buf;
        } else out.push_back(static_cast<char>(c));
    }
    out.push_back('"');
    return out;
}

inline std::string build_client_data_json(const std::string& type, const std::string& challenge_b64url,
                                          const std::string& origin, bool cross_origin = false) {
    return "{\"type\":" + ccd_json_string(type) + ",\"challenge\":" + ccd_json_string(challenge_b64url) +
           ",\"origin\":" + ccd_json_string(origin) + ",\"crossOrigin\":" + (cross_origin ? "true" : "false") + "}";
}

inline bool is_valid_challenge(const std::string& b64) {
    if (b64.empty() || b64.size() > 4096) return false;
    for (char c : b64) if (!is_b64url_char(c)) return false;
    Bytes tmp;
    return b64url_decode(b64, tmp) && !tmp.empty();
}

// ==================== ORIGIN AND RPID VALIDATION ====================
struct Origin {
    bool valid = false;
    std::string scheme;
    std::string host;       // lowercase; IPv6 keeps its brackets
    int port = -1;          // -1 = default port for the scheme
    std::string serialized; // scheme://host[:port]
};

inline Origin parse_origin(const std::string& url) {
    Origin o;
    const size_t sep = url.find("://");
    if (sep == std::string::npos || sep == 0) return o;
    const std::string scheme = to_lower_ascii(url.substr(0, sep));
    if (!std::isalpha(static_cast<unsigned char>(scheme[0]))) return o;
    for (char c : scheme)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '+' && c != '-' && c != '.') return o;
    const size_t start = sep + 3;
    const size_t end = url.find_first_of("/?#", start);
    std::string authority = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);
    if (authority.empty()) return o;
    std::string host;
    std::string port_str;
    if (authority[0] == '[') {
        const size_t rb = authority.find(']');
        if (rb == std::string::npos) return o;
        host = authority.substr(0, rb + 1);
        const std::string rest = authority.substr(rb + 1);
        if (!rest.empty()) {
            if (rest[0] != ':') return o;
            port_str = rest.substr(1);
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            host = authority.substr(0, colon);
            port_str = authority.substr(colon + 1);
        } else {
            host = authority;
        }
    }
    host = to_lower_ascii(host);
    if (host.empty()) return o;
    for (unsigned char c : host)
        if (c <= 0x20 || c >= 0x7F || c == '/' || c == '\\' || c == '"' || c == '<' || c == '>') return o;
    int port = -1;
    if (!port_str.empty()) {
        if (port_str.size() > 5) return o;
        for (char c : port_str) if (!std::isdigit(static_cast<unsigned char>(c))) return o;
        port = std::stoi(port_str);
        if (port < 1 || port > 65535) return o;
    }
    const int def = (scheme == "https") ? 443 : (scheme == "http") ? 80 : -1;
    if (port == def) port = -1;
    o.scheme = scheme;
    o.host = host;
    o.port = port;
    o.serialized = scheme + "://" + host + (port > 0 ? ":" + std::to_string(port) : "");
    o.valid = true;
    return o;
}

inline bool is_ipv4_like(const std::string& h) {
    if (h.empty()) return false;
    for (char c : h) if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.') return false;
    return true;
}

inline bool is_valid_domain(const std::string& d) {
    if (d.empty() || d.size() > 253) return false;
    size_t label_len = 0;
    char prev = '.';
    for (char c : d) {
        if (c == '.') {
            if (label_len == 0 || prev == '-') return false;
            label_len = 0;
        } else {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
            if (!ok) return false;
            if (label_len == 0 && c == '-') return false;
            if (++label_len > 63) return false;
        }
        prev = c;
    }
    return label_len > 0 && prev != '-';
}

inline bool is_known_public_suffix(const std::string& d) {
    for (const char* s : kKnownPublicSuffixes) if (d == s) return true;
    return false;
}

struct RpIdResult {
    bool ok = false;
    std::string rp_id;
    std::string origin;  // serialized origin
    std::string error_name = "SecurityError";
    std::string message;
};

// origin_url comes from native (the origin committed in the sending web view), never from the page.
inline RpIdResult resolve_rp_id(const std::string& origin_url, const std::string& requested, bool requested_present) {
    RpIdResult r;
    const Origin o = parse_origin(origin_url);
    if (!o.valid) { r.message = "Passkeys need a secure https page."; return r; }
    r.origin = o.serialized;
    const bool loopback_ip = (o.host == "127.0.0.1");
    const bool localhost = (o.host == "localhost");
    if (o.scheme == "http") {
        if (!localhost && !loopback_ip) { r.message = "Passkeys need https (plain http is only allowed for localhost)."; return r; }
    } else if (o.scheme != "https") {
        r.message = "Passkeys are not available on " + o.scheme + ": pages.";
        return r;
    }
    const std::string rp = requested_present ? to_lower_ascii(requested) : o.host;
    if (rp.empty()) { r.message = "The rpId must not be empty."; return r; }

    const bool host_is_ip = (o.host[0] == '[') || is_ipv4_like(o.host);
    if (host_is_ip) {
        if (!loopback_ip || rp != o.host) {
            r.message = "IP-address origins cannot use passkeys (only 127.0.0.1 is allowed, for development).";
            return r;
        }
        r.rp_id = rp;
        r.ok = true;
        return r;
    }
    if (!is_valid_domain(rp)) { r.message = "The rpId \"" + rp + "\" is not a valid domain."; return r; }
    if (rp != o.host) {
        const bool suffix = o.host.size() > rp.size() &&
                            o.host.compare(o.host.size() - rp.size(), rp.size(), rp) == 0 &&
                            o.host[o.host.size() - rp.size() - 1] == '.';
        if (!suffix) {
            r.message = "The rpId \"" + rp + "\" is not this site's domain (" + o.host + ") or a parent domain of it.";
            return r;
        }
    }
    if (rp != "localhost" && rp.find('.') == std::string::npos) {
        r.message = "The rpId \"" + rp + "\" is a single-label name.";
        return r;
    }
    const std::string last_label = rp.substr(rp.rfind('.') == std::string::npos ? 0 : rp.rfind('.') + 1);
    if (is_ipv4_like(last_label)) { r.message = "The rpId \"" + rp + "\" looks like part of an IP address."; return r; }
    if (is_known_public_suffix(rp)) { r.message = "The rpId \"" + rp + "\" is a public suffix."; return r; }
    r.rp_id = rp;
    r.ok = true;
    return r;
}

// ==================== BACKEND AND UI INTERFACES ====================
// Platform code plugs in here.
struct GeneratedKey {
    // Linux/OpenSSL: PKCS#8 DER private key (wrapped with the PIN KEK before it is stored).
    // macOS: an opaque keychain reference (label/tag) when wraps_private_keys() is false.
    Bytes private_blob;
    Bytes spki_der;  // SubjectPublicKeyInfo DER
    Bytes x, y;      // raw 32-byte affine coordinates
    GeneratedKey() = default;
    GeneratedKey(const GeneratedKey&) = delete;
    GeneratedKey& operator=(const GeneratedKey&) = delete;
    ~GeneratedKey() { secure_wipe(private_blob); }
};

class CryptoBackend {
public:
    virtual ~CryptoBackend() = default;
    virtual bool random_bytes(uint8_t* out, size_t n) = 0;
    virtual Bytes sha256(const uint8_t* data, size_t n) = 0;
    virtual bool pbkdf2_sha256(const std::string& password, const Bytes& salt, uint32_t iterations,
                               size_t out_len, Bytes& out) = 0;
    // AES-256-GCM, 12-byte IV, ciphertext with the 16-byte tag appended.
    virtual bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& plaintext,
                                   Bytes& ciphertext_and_tag) = 0;
    virtual bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ciphertext_and_tag,
                                   Bytes& plaintext) = 0;
    // New P-256 key for credential cred_id_b64url (macOS can use it as the keychain label/tag).
    virtual bool generate_p256(const std::string& cred_id_b64url, GeneratedKey& out) = 0;
    // ECDSA-SHA256 over message (the backend hashes); DER-encoded signature.
    virtual bool sign_es256(const Bytes& private_blob, const Bytes& message, Bytes& der_signature) = 0;
    // true: private_blob is key material -> stored as privEnc/iv (AES-256-GCM under the PIN KEK).
    // false: private_blob is a reference (keychain tag) -> stored as keyRef, key stays in the OS store.
    virtual bool wraps_private_keys() const { return true; }
    // true (only meaningful with wraps_private_keys() == false): the platform verifies the user itself
    // inside PromptUi::prompt() (macOS: LocalAuthentication + Keychain access control, i.e. Touch ID or
    // the login password). The core then skips the passkey PIN and the KEK entirely.
    virtual bool verifies_user() const { return false; }
    virtual void delete_private_key(const Bytes& private_blob) { (void)private_blob; }

    Bytes hash(const Bytes& b) { return sha256(b.data(), b.size()); }
    Bytes hash(const std::string& s) { return sha256(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }
};

// ==================== HMAC AND HKDF ====================
// HMAC-SHA256 (RFC 2104) on top of the backend's SHA-256.
inline Bytes hmac_sha256(CryptoBackend& crypto, const Bytes& key, const Bytes& msg) {
    Bytes k = key.size() > 64 ? crypto.hash(key) : key;
    k.resize(64, 0);
    Bytes inner(64), outer(64);
    for (size_t i = 0; i < 64; ++i) {
        inner[i] = static_cast<uint8_t>(k[i] ^ 0x36);
        outer[i] = static_cast<uint8_t>(k[i] ^ 0x5c);
    }
    inner.insert(inner.end(), msg.begin(), msg.end());
    Bytes ih = crypto.hash(inner);
    outer.insert(outer.end(), ih.begin(), ih.end());
    Bytes out = crypto.hash(outer);
    secure_wipe(k);
    secure_wipe(inner);
    secure_wipe(outer);
    secure_wipe(ih);
    return out;
}

// HKDF-SHA256 (RFC 5869), out_len <= 255 * 32.
inline Bytes hkdf_sha256(CryptoBackend& crypto, const Bytes& ikm, const Bytes& salt, const Bytes& info, size_t out_len) {
    Bytes prk = hmac_sha256(crypto, salt.empty() ? Bytes(32, 0) : salt, ikm);
    Bytes okm, t;
    for (uint8_t counter = 1; okm.size() < out_len && counter != 0; ++counter) {
        Bytes block = t;
        block.insert(block.end(), info.begin(), info.end());
        block.push_back(counter);
        secure_wipe(t);
        t = hmac_sha256(crypto, prk, block);
        okm.insert(okm.end(), t.begin(), t.end());
    }
    okm.resize(out_len);
    secure_wipe(prk);
    secure_wipe(t);
    return okm;
}

// ==================== OS SECRET STORE AND PROMPT INTERFACES ====================
// OS-held secret that is mixed into the PIN KEK (Linux: Secret Service via libsecret), so that a copied
// passkeys.json alone cannot be brute-forced offline. Implementations may block (keyring unlock prompt);
// they are only called on the ceremony worker thread.
class OsSecretStore {
public:
    virtual ~OsSecretStore() = default;
    virtual std::string provider() const = 0;  // recorded in passkeys.json, e.g. "secret-service"
    virtual bool available() = 0;              // cheap check: worth trying store()/load()
    virtual bool store(const std::string& id, const Bytes& secret) = 0;
    virtual bool load(const std::string& id, Bytes& secret) = 0;
};

enum class CeremonyKind { Create, Get };

struct PromptRequest {
    CeremonyKind kind = CeremonyKind::Create;
    std::string origin;             // serialized origin of the requesting page (show prominently)
    std::string rp_id;              // relying party id the passkey is bound to (show prominently)
    std::string rp_name;            // create: page-supplied display name (untrusted)
    std::string user_name;          // create
    std::string user_display_name;  // create
    std::vector<std::string> accounts;  // get: one label per candidate credential (chooser if > 1)
    bool setup_pin = false;         // no PIN yet: ask for a new PIN + confirmation (see pin_rule)
    std::string pin_rule;           // setup_pin: human-readable PIN rule ("at least 6 characters"...)
    bool pin_required = true;       // false: the platform performs user verification (no PIN field)
    // consent_only: confirm/cancel only, no PIN and no platform user verification (an excludeCredentials
    // match: the page only learns "already registered" after the user confirms). notice is shown.
    bool consent_only = false;
    // notice_only: information with a single Close button (no passkey for this site, locked, keyring
    // unavailable...). The result is ignored; the page gets NotAllowedError after the prompt closes, so
    // it cannot tell "no passkey" from "user cancelled" without the user seeing a prompt.
    bool notice_only = false;
    std::string notice;
    bool private_mode = false;      // Isolation / Tor tab: tell the user passkeys still work here
    std::string error;              // previous attempt failed (wrong PIN, mismatch...)
    int timeout_ms = static_cast<int>(kDefaultTimeoutMs);  // close the prompt (cancel) after this
};

struct PromptResult {
    std::string pin;
    std::string pin_confirm;
    size_t account_index = 0;
    PromptResult() = default;
    PromptResult(const PromptResult&) = delete;
    PromptResult& operator=(const PromptResult&) = delete;
    ~PromptResult() { secure_wipe(pin); secure_wipe(pin_confirm); }
};

class PromptUi {
public:
    virtual ~PromptUi() = default;
    // Show consent + PIN entry (+ account chooser for Get). Return false on cancel / timeout.
    virtual bool prompt(const PromptRequest& request, PromptResult& result) = 0;
};

struct CeremonyContext {
    // Origin of the document that sent the request: the URI committed in the sending web view (tracked
    // natively from load events, see DocumentTracker), never the view's loading URI and never page data.
    std::string origin_url;
    bool private_mode = false;  // tab is in Isolation or Tor mode
};

// ==================== CREDENTIAL METADATA STORE ====================
// The passkeys.json file.
struct PasskeyEntry {
    std::string cred_id;       // b64url(16 random bytes)
    std::string rp_id;
    std::string user_handle;   // b64url
    std::string user_name;
    std::string display_name;
    int alg = kAlgES256;
    long long created_at = 0;  // unix seconds
    uint32_t sign_count = 0;
    std::string public_key;    // b64url SPKI DER
    std::string priv_enc;      // b64url AES-256-GCM(kek, PKCS#8 DER) + tag (wrapping backends)
    std::string iv;            // b64url 12-byte IV for priv_enc
    std::string key_ref;       // b64url backend reference (non-wrapping backends, e.g. macOS keychain tag)
};

struct PasskeyStoreData {
    int version = 1;
    uint32_t iterations = kPbkdf2Iterations;
    std::string salt;         // b64url PBKDF2 salt
    std::string verifier_iv;  // b64url
    std::string verifier;     // b64url AES-256-GCM(kek, kPinVerifierPlaintext) + tag
    // KEK binding to an OS secret: empty = KEK is PBKDF2(PIN) only (v1 stores, or no keyring when the
    // PIN was set). Otherwise KEK = HKDF-SHA256(PBKDF2(PIN) || os_secret, salt, kKekInfoV2).
    std::string os_secret_provider;
    std::string os_secret_id;
    std::vector<PasskeyEntry> entries;
    bool has_pin() const { return !salt.empty() && !verifier.empty() && !verifier_iv.empty(); }
};

class PasskeyStore {
public:
    explicit PasskeyStore(std::filesystem::path path = default_path()) : path_(std::move(path)) {}

    static std::filesystem::path default_path() {
        return std::filesystem::path(UserConfig::data_root_dir()) / kStoreFileName;
    }
    const std::filesystem::path& path() const { return path_; }

    // Missing file -> empty store (true). Unreadable / corrupt file -> false (never overwritten silently).
    bool load(PasskeyStoreData& out, std::string* err = nullptr) const {
        out = PasskeyStoreData{};
        std::error_code ec;
        if (!std::filesystem::exists(path_, ec)) return true;
        std::ifstream in(path_, std::ios::binary);
        if (!in) return fail(err, "cannot open " + path_.string());
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string text = ss.str();
        if (text.size() > 8u * 1024u * 1024u) return fail(err, "passkeys.json is too large");
        Json j;
        if (!json_parse(text, j, 16) || !j.is_object()) return fail(err, "passkeys.json is corrupt");
        out.version = static_cast<int>(j.get_number("version", 1));
        if (const Json* kdf = j.find("kdf"); kdf && kdf->is_object()) {
            if (kdf->get_string("alg", kKdfName) != kKdfName) return fail(err, "unsupported KDF in passkeys.json");
            const double it = kdf->get_number("iterations", kPbkdf2Iterations);
            if (!(it >= 1000 && it <= 10000000)) return fail(err, "invalid KDF iteration count in passkeys.json");
            out.iterations = static_cast<uint32_t>(it);
            out.salt = kdf->get_string("salt");
        }
        if (const Json* pv = j.find("pinVerifier"); pv && pv->is_object()) {
            out.verifier_iv = pv->get_string("iv");
            out.verifier = pv->get_string("ct");
        }
        if (const Json* os = j.find("osSecret"); os && os->is_object()) {
            out.os_secret_provider = os->get_string("provider");
            out.os_secret_id = os->get_string("id");
            if (out.os_secret_provider.empty() || out.os_secret_id.empty())
                return fail(err, "invalid osSecret in passkeys.json");
        }
        if (const Json* creds = j.find("credentials"); creds && creds->is_array()) {
            for (const Json& c : creds->items) {
                if (!c.is_object()) continue;
                PasskeyEntry e;
                e.cred_id = c.get_string("credId");
                e.rp_id = c.get_string("rpId");
                e.user_handle = c.get_string("userHandle");
                e.user_name = c.get_string("userName");
                e.display_name = c.get_string("displayName");
                e.alg = static_cast<int>(c.get_number("alg", kAlgES256));
                e.created_at = static_cast<long long>(c.get_number("createdAt", 0));
                const double sc = c.get_number("signCount", 0);
                e.sign_count = (sc >= 0 && sc <= 4294967295.0) ? static_cast<uint32_t>(sc) : 0;
                e.public_key = c.get_string("publicKey");
                e.priv_enc = c.get_string("privEnc");
                e.iv = c.get_string("iv");
                e.key_ref = c.get_string("keyRef");
                if (e.cred_id.empty() || e.rp_id.empty()) continue;
                out.entries.push_back(std::move(e));
            }
        }
        return true;
    }

    // Atomic write (tmp + rename), file mode 0600 on POSIX.
    bool save(const PasskeyStoreData& d, std::string* err = nullptr) const {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!path_.parent_path().empty()) fs::create_directories(path_.parent_path(), ec);
        Json j = Json::object();
        j.set("version", d.version);
        j.set("authenticator", kAuthenticatorName);
        j.set("aaguid", kAaguidString);
        Json kdf = Json::object();
        kdf.set("alg", kKdfName);
        kdf.set("iterations", static_cast<unsigned>(d.iterations));
        kdf.set("salt", d.salt);
        j.set("kdf", std::move(kdf));
        Json pv = Json::object();
        pv.set("alg", "AES-256-GCM");
        pv.set("iv", d.verifier_iv);
        pv.set("ct", d.verifier);
        j.set("pinVerifier", std::move(pv));
        if (!d.os_secret_id.empty()) {
            Json os = Json::object();
            os.set("provider", d.os_secret_provider);
            os.set("id", d.os_secret_id);
            j.set("osSecret", std::move(os));
        }
        Json creds = Json::array();
        for (const PasskeyEntry& e : d.entries) {
            Json c = Json::object();
            c.set("credId", e.cred_id);
            c.set("rpId", e.rp_id);
            c.set("userHandle", e.user_handle);
            c.set("userName", e.user_name);
            c.set("displayName", e.display_name);
            c.set("alg", e.alg);
            c.set("createdAt", e.created_at);
            c.set("signCount", static_cast<unsigned>(e.sign_count));
            c.set("publicKey", e.public_key);
            if (!e.priv_enc.empty()) { c.set("privEnc", e.priv_enc); c.set("iv", e.iv); }
            if (!e.key_ref.empty()) c.set("keyRef", e.key_ref);
            creds.push(std::move(c));
        }
        j.set("credentials", std::move(creds));
        const std::string text = j.dump() + "\n";

        fs::path tmp = path_;
        tmp += ".tmp-" + std::to_string(platform::current_pid());
#if !defined(_WIN32)
        int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return fail(err, "cannot create " + tmp.string());
        (void)::fchmod(fd, 0600);
        size_t off = 0;
        bool ok = true;
        while (off < text.size()) {
            const ssize_t w = ::write(fd, text.data() + off, text.size() - off);
            if (w < 0) { if (errno == EINTR) continue; ok = false; break; }
            off += static_cast<size_t>(w);
        }
        if (ok && ::fsync(fd) != 0) ok = false;
        if (::close(fd) != 0) ok = false;
        if (!ok) { fs::remove(tmp, ec); return fail(err, "cannot write " + tmp.string()); }
#else
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return fail(err, "cannot create " + tmp.string());
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.close();
            if (!out) { fs::remove(tmp, ec); return fail(err, "cannot write " + tmp.string()); }
        }
#endif
        platform::atomic_replace_file(tmp, path_, ec);
        if (ec) {
            std::error_code rec;
            fs::remove(tmp, rec);
            return fail(err, "cannot replace " + path_.string());
        }
#if !defined(_WIN32)
        fs::permissions(path_, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
#endif
        return true;
    }

private:
    std::filesystem::path path_;
    static bool fail(std::string* err, const std::string& msg) {
        if (err) *err = msg;
        return false;
    }
};

// ==================== REPLY HELPERS ====================
inline std::string error_reply(const std::string& name, const std::string& message) {
    Json j = Json::object();
    j.set("ok", false);
    j.set("name", name);
    j.set("message", message);
    return j.dump();
}

inline bool same_credential_id(const std::string& a_b64, const std::string& b_b64) {
    if (a_b64 == b_b64) return !a_b64.empty();
    Bytes a, b;
    return b64url_decode(a_b64, a) && b64url_decode(b_b64, b) && !a.empty() && a == b;
}

inline std::string account_label(const std::string& raw_name, const std::string& raw_display) {
    const std::string name = sanitize_display_text(raw_name);
    const std::string display = sanitize_display_text(raw_display);
    if (display.empty() || display == name) return name.empty() ? "(unnamed account)" : name;
    if (name.empty()) return display;
    return name + " (" + display + ")";
}

// ==================== AUTHENTICATOR ====================
class Authenticator {
public:
    Authenticator(CryptoBackend& crypto, std::filesystem::path store_path = PasskeyStore::default_path())
        : crypto_(crypto), store_(std::move(store_path)) {
        clock_ = [] {
            return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                              std::chrono::steady_clock::now().time_since_epoch())
                                              .count());
        };
    }

    // ==================== PUBLIC API ====================
    // request_json is the shim message: {"op":"create"|"get","timeout":ms,"publicKey":{...},...}.
    // Returns {"ok":true,"credential":{...}} or {"ok":false,"name":"<DOMException name>","message":"..."}.
    std::string handle(const std::string& request_json, const CeremonyContext& ctx, PromptUi& ui) {
        if (request_json.size() > kMaxRequestBytes) return error_reply("NotAllowedError", "Passkey request is too large.");
        Json req;
        if (!json_parse(request_json, req) || !req.is_object()) return error_reply("TypeError", "Malformed passkey request.");
        const std::string op = req.get_string("op");
        const Json* pk = req.find("publicKey");
        if (!pk || !pk->is_object()) return error_reply("TypeError", "publicKey options are required.");
        double t = req.get_number("timeout", static_cast<double>(kDefaultTimeoutMs));
        if (!std::isfinite(t) || t <= 0) t = static_cast<double>(kDefaultTimeoutMs);
        const long long timeout = std::clamp(static_cast<long long>(t), kMinTimeoutMs, kMaxTimeoutMs);
        const long long deadline = now_ms() + timeout;
        try {
            if (op == "create") return do_create(*pk, ctx, ui, deadline);
            if (op == "get") return do_get(*pk, ctx, ui, deadline);
        } catch (...) {
            return error_reply("UnknownError", "Unexpected passkey failure.");
        }
        return error_reply("NotSupportedError", "Unknown passkey operation.");
    }

    std::vector<PasskeyEntry> list_credentials(std::string* err = nullptr) const {
        PasskeyStoreData d;
        if (!store_.load(d, err)) return {};
        return d.entries;
    }

    bool delete_credential(const std::string& cred_id, std::string* err = nullptr) {
        PasskeyStoreData d;
        if (!store_.load(d, err)) return false;
        auto it = std::find_if(d.entries.begin(), d.entries.end(),
                               [&](const PasskeyEntry& e) { return e.cred_id == cred_id; });
        if (it == d.entries.end()) { if (err) *err = "no such passkey"; return false; }
        const std::string key_ref = it->key_ref;
        d.entries.erase(it);
        if (!store_.save(d, err)) return false;
        if (!crypto_.wraps_private_keys() && !key_ref.empty()) {
            Bytes ref;
            if (b64url_decode(key_ref, ref)) crypto_.delete_private_key(ref);
        }
        return true;
    }

    bool is_locked_out(long long* remaining_ms = nullptr) const {
        const long long now = now_ms();
        if (lockout_until_ms_ > now) {
            if (remaining_ms) *remaining_ms = lockout_until_ms_ - now;
            return true;
        }
        return false;
    }

    // ==================== CONFIGURATION ====================
    const PasskeyStore& store() const { return store_; }
    // Optional OS secret mixed into the PIN KEK (Linux: libsecret). Not owned; must outlive the Authenticator.
    void set_os_secret_store(OsSecretStore* os) { os_ = os; }
    void set_clock(std::function<long long()> clock) { clock_ = std::move(clock); }
    // Iteration count used when a brand-new PIN is set (tests lower it; production keeps 600000).
    void set_new_pin_iterations(uint32_t iterations) { new_pin_iterations_ = iterations; }

private:
    // ==================== STATE ====================
    CryptoBackend& crypto_;
    PasskeyStore store_;
    OsSecretStore* os_ = nullptr;
    std::function<long long()> clock_;
    uint32_t new_pin_iterations_ = kPbkdf2Iterations;
    int failures_ = 0;
    long long lockout_until_ms_ = 0;

    // ==================== PRIVATE HELPERS ====================
    long long now_ms() const { return clock_ ? clock_() : 0; }

    static std::string cred_aad(const std::string& cred_id, const std::string& rp_id) {
        return "horeyeus-passkey-v1|" + cred_id + "|" + rp_id;
    }

    bool fill_random(Bytes& b) { return b.empty() || crypto_.random_bytes(b.data(), b.size()); }

    // ==================== PIN AND KEY DERIVATION ====================
    // KEK = PBKDF2(PIN) when os_secret is empty (v1 stores), else HKDF(PBKDF2(PIN) || os_secret, salt, v2 info).
    bool derive_kek(const std::string& pin, const Bytes& salt, uint32_t iterations, const Bytes& os_secret, Bytes& kek) {
        secure_wipe(kek);
        Bytes pw;
        WipeGuard pwg{pw};
        if (!crypto_.pbkdf2_sha256(pin, salt, iterations, 32, pw) || pw.size() != 32) return false;
        if (os_secret.empty()) {
            kek = pw;
            return true;
        }
        Bytes ikm = pw;
        WipeGuard ikmg{ikm};
        ikm.insert(ikm.end(), os_secret.begin(), os_secret.end());
        kek = hkdf_sha256(crypto_, ikm, salt, to_bytes(kKekInfoV2), 32);
        return kek.size() == 32;
    }

    // bind: create a fresh 32-byte OS secret and store it in the OS keyring first. bind_failed reports a
    // keyring refusal (caller falls back to an unbound store with the stricter PIN rule).
    bool set_new_pin(PasskeyStoreData& data, const std::string& pin, bool bind, Bytes& kek, bool& bind_failed) {
        bind_failed = false;
        Bytes salt(16), iv(12), ct, secret;
        WipeGuard sg{secret};
        std::string secret_id;
        if (!fill_random(salt) || !fill_random(iv)) return false;
        if (bind) {
            Bytes idb(16);
            secret.resize(32);
            if (!fill_random(secret) || !fill_random(idb)) return false;
            secret_id = b64url_encode(idb);
            if (!os_ || !os_->store(secret_id, secret)) {
                bind_failed = true;
                return false;
            }
        }
        if (!derive_kek(pin, salt, new_pin_iterations_, secret, kek)) { secure_wipe(kek); return false; }
        if (!crypto_.aes256gcm_encrypt(kek, iv, to_bytes(kPinVerifierAad), to_bytes(kPinVerifierPlaintext), ct)) {
            secure_wipe(kek);
            return false;
        }
        data.iterations = new_pin_iterations_;
        data.salt = b64url_encode(salt);
        data.verifier_iv = b64url_encode(iv);
        data.verifier = b64url_encode(ct);
        data.os_secret_provider = bind ? os_->provider() : std::string();
        data.os_secret_id = secret_id;
        return true;
    }

    bool verify_pin(const PasskeyStoreData& data, const std::string& pin, const Bytes& os_secret, Bytes& kek) {
        Bytes salt, iv, ct, plain;
        WipeGuard pg{plain};
        if (!b64url_decode(data.salt, salt) || !b64url_decode(data.verifier_iv, iv) || !b64url_decode(data.verifier, ct))
            return false;
        if (!derive_kek(pin, salt, data.iterations, os_secret, kek)) { secure_wipe(kek); return false; }
        if (crypto_.aes256gcm_decrypt(kek, iv, to_bytes(kPinVerifierAad), ct, plain) &&
            plain == to_bytes(kPinVerifierPlaintext))
            return true;
        secure_wipe(kek);
        return false;
    }

    // ==================== PIN RULES AND NOTICES ====================
    // Bound stores (OS secret): at least 6 characters. Unbound stores (passkeys.json alone decides how hard
    // an offline guess is): at least 8 characters and not only digits.
    static bool pin_acceptable(const std::string& pin, bool bound, std::string& why) {
        const size_t n = utf8_length(pin);
        if (bound) {
            if (n >= kMinPinLength) return true;
            why = "The PIN must be at least 6 characters.";
            return false;
        }
        if (n < kMinPinLengthUnbound) {
            why = "The PIN must be at least 8 characters (no system keyring is available to help protect it).";
            return false;
        }
        if (std::all_of(pin.begin(), pin.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            why = "The PIN must not be only digits (no system keyring is available to help protect it).";
            return false;
        }
        return true;
    }

    // Information prompt (single Close button). Blocks until it closes or the deadline passes, so the page
    // learns nothing (no passkey, locked, keyring unavailable) before the user has seen a prompt.
    void show_notice(PromptRequest req, PromptUi& ui, long long deadline, const std::string& notice) {
        const long long now = now_ms();
        if (now >= deadline) return;
        req.notice_only = true;
        req.consent_only = false;
        req.setup_pin = false;
        req.pin_required = false;
        req.accounts.clear();
        req.error.clear();
        req.notice = notice;
        req.timeout_ms = static_cast<int>(std::min<long long>(deadline - now, INT_MAX));
        PromptResult res;
        (void)ui.prompt(req, res);
    }

    // ==================== UNLOCK LOOP ====================
    // PIN loop: set-up on first use, otherwise verify with 5-strikes / 60 s lockout. Fills kek on success.
    bool unlock(PasskeyStoreData& data, PromptRequest& req, PromptUi& ui, long long deadline, Bytes& kek,
                size_t& account_index, std::string& err_name, std::string& err_msg) {
        err_name = "NotAllowedError";
        if (!crypto_.wraps_private_keys() && crypto_.verifies_user()) {
            // Platform user verification (macOS Touch ID / login password): consent + chooser only.
            const long long now = now_ms();
            if (now >= deadline) { err_msg = "The operation timed out."; return false; }
            req.setup_pin = false;
            req.pin_required = false;
            req.timeout_ms = static_cast<int>(std::min<long long>(deadline - now, INT_MAX));
            PromptResult res;
            if (!ui.prompt(req, res)) { err_msg = "The operation either timed out or was not allowed."; return false; }
            account_index = res.account_index;
            return true;
        }
        Bytes os_secret;
        WipeGuard osg{os_secret};
        if (data.has_pin() && !data.os_secret_id.empty()) {
            if (!os_ || os_->provider() != data.os_secret_provider || !os_->load(data.os_secret_id, os_secret) ||
                os_secret.size() != 32) {
                secure_wipe(os_secret);
                err_msg = "The system keyring secret that protects Prowseir Passkeys is unavailable.";
                show_notice(req, ui, deadline,
                            "Prowseir Passkeys cannot unlock your passkeys: the secret kept in your system keyring "
                            "is unavailable. Unlock your keyring (for example GNOME Keyring or KWallet) and try again.");
                return false;
            }
        }
        bool can_bind = !data.has_pin() && os_ && os_->available();
        for (int round = 0; round < 64; ++round) {
            long long remaining = 0;
            if (is_locked_out(&remaining)) {
                const std::string secs = std::to_string((remaining + 999) / 1000);
                err_msg = "Too many wrong passkey PINs. Try again in " + secs + " s.";
                show_notice(req, ui, deadline, "Too many wrong passkey PINs. Prowseir Passkeys is locked; try again in " +
                                                   secs + " seconds.");
                return false;
            }
            const long long now = now_ms();
            if (now >= deadline) { err_msg = "The operation timed out."; return false; }
            req.setup_pin = !data.has_pin();
            req.pin_rule = can_bind ? "at least 6 characters" : "at least 8 characters, not only digits";
            req.timeout_ms = static_cast<int>(std::min<long long>(deadline - now, INT_MAX));
            PromptResult res;
            if (!ui.prompt(req, res)) { err_msg = "The operation either timed out or was not allowed."; return false; }
            account_index = res.account_index;
            if (req.setup_pin) {
                std::string why;
                if (!pin_acceptable(res.pin, can_bind, why)) { req.error = why; continue; }
                if (res.pin != res.pin_confirm) { req.error = "The two PINs do not match."; continue; }
                bool bind_failed = false;
                if (set_new_pin(data, res.pin, can_bind, kek, bind_failed)) return true;
                if (bind_failed) {
                    can_bind = false;
                    if (pin_acceptable(res.pin, false, why) && set_new_pin(data, res.pin, false, kek, bind_failed)) return true;
                    req.error = "Your system keyring could not store the passkey secret. Choose a PIN of at least 8 "
                                "characters that is not only digits.";
                    continue;
                }
                err_name = "UnknownError";
                err_msg = "Could not set up the passkey PIN.";
                return false;
            }
            if (verify_pin(data, res.pin, os_secret, kek)) { failures_ = 0; return true; }
            ++failures_;
            if (failures_ >= kMaxPinAttempts) {
                failures_ = 0;
                lockout_until_ms_ = now_ms() + kLockoutMs;
                err_msg = "Too many wrong passkey PINs. Prowseir Passkeys is locked for 60 seconds.";
                return false;
            }
            req.error = "Wrong PIN. " + std::to_string(kMaxPinAttempts - failures_) + " attempt(s) left.";
        }
        err_msg = "Too many attempts.";
        return false;
    }

    // ==================== CREATE A PASSKEY ====================
    std::string do_create(const Json& pk, const CeremonyContext& ctx, PromptUi& ui, long long deadline) {
        const Json* rp = pk.find("rp");
        const Json* user = pk.find("user");
        if (!rp || !rp->is_object() || !user || !user->is_object())
            return error_reply("TypeError", "publicKey.rp and publicKey.user are required.");
        const Json* rp_id_v = rp->find("id");
        const bool rp_present = rp_id_v && !rp_id_v->is_null();
        if (rp_present && !rp_id_v->is_string()) return error_reply("TypeError", "publicKey.rp.id must be a string.");
        const RpIdResult rr = resolve_rp_id(ctx.origin_url, rp_present ? rp_id_v->string : std::string(), rp_present);
        if (!rr.ok) return error_reply(rr.error_name, rr.message);

        const std::string challenge = pk.get_string("challenge");
        if (!is_valid_challenge(challenge)) return error_reply("TypeError", "publicKey.challenge must be a non-empty BufferSource.");
        Bytes user_id;
        if (!b64url_decode(user->get_string("id"), user_id) || user_id.empty() || user_id.size() > 64)
            return error_reply("TypeError", "publicKey.user.id must be between 1 and 64 bytes.");

        bool es256 = false;
        const Json* params = pk.find("pubKeyCredParams");
        if (!params || !params->is_array() || params->items.empty()) {
            es256 = true;  // empty list: spec default is ES256 + RS256
        } else {
            for (const Json& p : params->items) {
                if (!p.is_object() || p.get_string("type", "public-key") != "public-key") continue;
                if (p.get_number("alg", 0) == kAlgES256) es256 = true;
            }
        }
        if (!es256) return error_reply("NotSupportedError", "Prowseir Passkeys only supports ES256 (alg -7).");
        if (const Json* sel = pk.find("authenticatorSelection"); sel && sel->get_string("authenticatorAttachment") == "cross-platform")
            return error_reply("NotAllowedError", "This site asked for a security key; Prowseir Passkeys is a platform authenticator.");

        PasskeyStoreData data;
        std::string err;
        if (!store_.load(data, &err)) return error_reply("UnknownError", "Passkey store is unreadable: " + err);

        bool excluded = false;
        if (const Json* excl = pk.find("excludeCredentials"); excl && excl->is_array()) {
            for (const Json& d : excl->items) {
                if (!d.is_object() || excluded) continue;
                const std::string excluded_id = d.get_string("id");
                for (const PasskeyEntry& e : data.entries)
                    if (e.rp_id == rr.rp_id && same_credential_id(e.cred_id, excluded_id)) excluded = true;
            }
        }

        PromptRequest req;
        req.kind = CeremonyKind::Create;
        req.origin = rr.origin;
        req.rp_id = rr.rp_id;
        // Untrusted page strings: one line, no controls/bidi overrides, short (they are also stored).
        req.rp_name = sanitize_display_text(rp->get_string("name"));
        req.user_name = sanitize_display_text(user->get_string("name"));
        req.user_display_name = sanitize_display_text(user->get_string("displayName"));
        req.private_mode = ctx.private_mode;

        if (excluded) {
            // WebAuthn: reveal an existing credential only after the user consented (no PIN needed).
            const long long now = now_ms();
            if (now >= deadline) return error_reply("NotAllowedError", "The operation timed out.");
            req.consent_only = true;
            req.pin_required = false;
            req.notice = "Prowseir Passkeys already has a passkey for this account on " + rr.rp_id +
                         ". Continue to tell the site so; no new passkey is created.";
            req.timeout_ms = static_cast<int>(std::min<long long>(deadline - now, INT_MAX));
            PromptResult res;
            if (!ui.prompt(req, res)) return error_reply("NotAllowedError", "The operation either timed out or was not allowed.");
            return error_reply("InvalidStateError", "A passkey for this account already exists in Prowseir Passkeys.");
        }
        Bytes kek;
        WipeGuard kg{kek};
        size_t ignored_index = 0;
        std::string en, em;
        if (!unlock(data, req, ui, deadline, kek, ignored_index, en, em)) return error_reply(en, em);

        Bytes cred_id(16);
        if (!crypto_.random_bytes(cred_id.data(), cred_id.size())) return error_reply("UnknownError", "Random generator failed.");
        const std::string cred_b64 = b64url_encode(cred_id);
        GeneratedKey key;
        if (!crypto_.generate_p256(cred_b64, key) || key.x.size() != 32 || key.y.size() != 32 || key.spki_der.empty() ||
            key.private_blob.empty())
            return error_reply(crypto_.verifies_user() ? "NotAllowedError" : "UnknownError",
                               "Could not generate a passkey key pair.");

        PasskeyEntry e;
        e.cred_id = cred_b64;
        e.rp_id = rr.rp_id;
        e.user_handle = b64url_encode(user_id);
        e.user_name = req.user_name;
        e.display_name = req.user_display_name;
        e.alg = kAlgES256;
        e.created_at = static_cast<long long>(std::time(nullptr));
        e.sign_count = 0;
        e.public_key = b64url_encode(key.spki_der);
        if (crypto_.wraps_private_keys()) {
            Bytes iv(12), ct;
            if (!crypto_.random_bytes(iv.data(), iv.size()) ||
                !crypto_.aes256gcm_encrypt(kek, iv, to_bytes(cred_aad(e.cred_id, e.rp_id)), key.private_blob, ct))
                return error_reply("UnknownError", "Could not protect the passkey private key.");
            e.priv_enc = b64url_encode(ct);
            e.iv = b64url_encode(iv);
        } else {
            e.key_ref = b64url_encode(key.private_blob);
        }

        const Bytes rp_hash = crypto_.hash(rr.rp_id);
        const Bytes cose = cose_ec2_p256_key(key.x, key.y);
        const Bytes auth = build_auth_data(rp_hash, kFlagUP | kFlagUV | kFlagAT, 0, &cred_id, &cose);
        const std::string cdj = build_client_data_json("webauthn.create", challenge, rr.origin);
        const Bytes att = build_attestation_object_none(auth);

        data.entries.push_back(e);
        if (!store_.save(data, &err)) {
            if (!crypto_.wraps_private_keys()) crypto_.delete_private_key(key.private_blob);
            return error_reply("UnknownError", "Could not save the passkey: " + err);
        }

        Json resp = Json::object();
        resp.set("clientDataJSON", b64url_encode(cdj));
        resp.set("attestationObject", b64url_encode(att));
        resp.set("authenticatorData", b64url_encode(auth));
        resp.set("publicKey", e.public_key);
        resp.set("publicKeyAlgorithm", kAlgES256);
        resp.set("transports", Json::array().push("internal"));
        Json ext = Json::object();
        if (const Json* x = pk.find("extensions"); x && x->get_bool("credProps"))
            ext.set("credProps", Json::object().set("rk", true));
        Json cred = Json::object();
        cred.set("id", cred_b64);
        cred.set("rawId", cred_b64);
        cred.set("type", "public-key");
        cred.set("authenticatorAttachment", "platform");
        cred.set("response", std::move(resp));
        cred.set("clientExtensionResults", std::move(ext));
        Json out = Json::object();
        out.set("ok", true);
        out.set("credential", std::move(cred));
        return out.dump();
    }

    // ==================== SIGN IN WITH A PASSKEY ====================
    std::string do_get(const Json& pk, const CeremonyContext& ctx, PromptUi& ui, long long deadline) {
        const Json* rp_id_v = pk.find("rpId");
        const bool rp_present = rp_id_v && !rp_id_v->is_null();
        if (rp_present && !rp_id_v->is_string()) return error_reply("TypeError", "publicKey.rpId must be a string.");
        const RpIdResult rr = resolve_rp_id(ctx.origin_url, rp_present ? rp_id_v->string : std::string(), rp_present);
        if (!rr.ok) return error_reply(rr.error_name, rr.message);
        const std::string challenge = pk.get_string("challenge");
        if (!is_valid_challenge(challenge)) return error_reply("TypeError", "publicKey.challenge must be a non-empty BufferSource.");

        PasskeyStoreData data;
        std::string err;
        if (!store_.load(data, &err)) return error_reply("UnknownError", "Passkey store is unreadable: " + err);

        std::vector<std::string> allow;
        if (const Json* al = pk.find("allowCredentials"); al && al->is_array())
            for (const Json& d : al->items)
                if (d.is_object() && d.get_string("type", "public-key") == "public-key") allow.push_back(d.get_string("id"));

        std::vector<size_t> candidates;
        for (size_t i = 0; i < data.entries.size(); ++i) {
            const PasskeyEntry& e = data.entries[i];
            if (e.rp_id != rr.rp_id || e.alg != kAlgES256) continue;
            if (!allow.empty() &&
                std::none_of(allow.begin(), allow.end(), [&](const std::string& allowed_id) { return same_credential_id(e.cred_id, allowed_id); }))
                continue;
            candidates.push_back(i);
        }
        PromptRequest req;
        req.kind = CeremonyKind::Get;
        req.origin = rr.origin;
        req.rp_id = rr.rp_id;
        req.private_mode = ctx.private_mode;
        if (candidates.empty()) {
            // Same reply as a cancelled prompt, and only after the user closed the notice: a page cannot
            // silently probe which passkeys exist (e.g. to link an Isolation/Tor tab to a known account).
            show_notice(req, ui, deadline,
                        "Prowseir Passkeys has no passkey for " + rr.rp_id +
                            (allow.empty() ? std::string(".") : std::string(" that this site accepts.")));
            return error_reply("NotAllowedError", "The operation either timed out or was not allowed.");
        }
        for (size_t idx : candidates)
            req.accounts.push_back(account_label(data.entries[idx].user_name, data.entries[idx].display_name));
        Bytes kek;
        WipeGuard kg{kek};
        size_t chosen = 0;
        std::string en, em;
        if (!unlock(data, req, ui, deadline, kek, chosen, en, em)) return error_reply(en, em);
        if (chosen >= candidates.size()) chosen = 0;
        PasskeyEntry& e = data.entries[candidates[chosen]];

        Bytes priv;
        WipeGuard privg{priv};
        if (!e.priv_enc.empty()) {
            Bytes iv, ct;
            if (!b64url_decode(e.iv, iv) || !b64url_decode(e.priv_enc, ct) ||
                !crypto_.aes256gcm_decrypt(kek, iv, to_bytes(cred_aad(e.cred_id, e.rp_id)), ct, priv))
                return error_reply("NotAllowedError", "This passkey's key could not be unlocked.");
        } else if (!e.key_ref.empty() && b64url_decode(e.key_ref, priv)) {
            // backend reference (e.g. macOS keychain tag)
        } else {
            return error_reply("NotAllowedError", "This passkey has no key material.");
        }

        if (e.sign_count < 0xFFFFFFFFu) ++e.sign_count;
        const Bytes auth = build_auth_data(crypto_.hash(rr.rp_id), kFlagUP | kFlagUV, e.sign_count);
        const std::string cdj = build_client_data_json("webauthn.get", challenge, rr.origin);
        Bytes msg = auth;
        const Bytes cdj_hash = crypto_.hash(cdj);
        msg.insert(msg.end(), cdj_hash.begin(), cdj_hash.end());
        Bytes sig;
        if (!crypto_.sign_es256(priv, msg, sig) || sig.empty())  // platform-UV backends: usually a refused keychain prompt
            return error_reply(crypto_.verifies_user() ? "NotAllowedError" : "UnknownError", "Could not sign with the passkey.");
        if (!store_.save(data, &err)) return error_reply("UnknownError", "Could not update the passkey: " + err);

        Json resp = Json::object();
        resp.set("clientDataJSON", b64url_encode(cdj));
        resp.set("authenticatorData", b64url_encode(auth));
        resp.set("signature", b64url_encode(sig));
        resp.set("userHandle", e.user_handle);
        Json cred = Json::object();
        cred.set("id", e.cred_id);
        cred.set("rawId", e.cred_id);
        cred.set("type", "public-key");
        cred.set("authenticatorAttachment", "platform");
        cred.set("response", std::move(resp));
        cred.set("clientExtensionResults", Json::object());
        Json out = Json::object();
        out.set("ok", true);
        out.set("credential", std::move(cred));
        return out.dump();
    }
};

// ==================== MESSAGE ENVELOPE HELPERS ====================
// Used by the platform glue.
struct ShimEnvelope {
    bool ok = false;
    std::string op;          // "create" | "get" | "cancel"
    std::string request_id;  // [A-Za-z0-9_-]{1,64}
    // location.origin captured by the top-frame shim at document start (create/get only). Trustworthy as
    // "the origin of the document that sent this" because only the shim knows the token; native still
    // requires it to equal the origin it saw committed in that view (DocumentTracker::begin).
    std::string origin;
};

inline bool constant_time_equals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

// Validates size, JSON shape, the per-session token, op and requestId. Does not look at publicKey.
inline ShimEnvelope parse_shim_envelope(const std::string& msg, const std::string& session_token) {
    ShimEnvelope env;
    if (msg.empty() || msg.size() > kMaxRequestBytes || session_token.empty()) return env;
    Json j;
    if (!json_parse(msg, j) || !j.is_object()) return env;
    if (!constant_time_equals(j.get_string("token"), session_token)) return env;
    env.op = j.get_string("op");
    if (env.op != "create" && env.op != "get" && env.op != "cancel") return env;
    env.request_id = j.get_string("requestId");
    if (env.request_id.empty() || env.request_id.size() > 64) return env;
    for (char c : env.request_id) if (!is_b64url_char(c)) return env;
    if (env.op != "cancel") {
        env.origin = j.get_string("origin");
        const Origin o = parse_origin(env.origin);
        if (!o.valid || o.serialized != env.origin) return env;
    }
    env.ok = true;
    return env;
}

inline long long steady_now_ms() {
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// ==================== PER-VIEW DOCUMENT TRACKING ====================
// Used by the platform glue, main thread only.
// The ceremony origin is the origin COMMITTED in the sending view, never the view's active/loading URI
// (webkit_web_view_get_uri / WKWebView.URL report a provisional URL while a navigation is pending, which
// would let https://evil.example start a navigation to a victim site and get a victim-rpId assertion).
// Every navigation start / redirect / commit bumps the generation; a ceremony's result is delivered only
// while the generation it started with is still current. Also keeps the per-site back-off after the user
// dismissed a prompt (a page cannot re-open prompts in a loop, even by reloading itself).
enum class NavEvent { Started, Redirected, Committed };

struct DocTicket {
    bool ok = false;      // a ceremony may start
    bool doc_ok = false;  // the sender is the committed document (even when ok is false: paused site)
    std::string origin;   // committed origin (serialized) -> CeremonyContext::origin_url
    uint64_t generation = 0;
    std::string error;   // refusal reason (ok == false)
};

class DocumentTracker {
public:
    void navigation(const void* view, NavEvent ev, const std::string& committed_uri = std::string()) {
        State& st = views_[view];
        ++st.generation;
        if (ev != NavEvent::Committed) return;
        const Origin o = parse_origin(committed_uri);
        st.committed_origin = o.valid ? o.serialized : std::string();
        if (st.committed_origin != st.strike_origin) {
            st.strikes = 0;
            st.blocked_until_ms = 0;
            st.strike_origin.clear();
        }
    }
    void forget(const void* view) { views_.erase(view); }

    DocTicket begin(const void* view, const std::string& shim_origin, long long now_ms) const {
        DocTicket t;
        const auto it = views_.find(view);
        if (it == views_.end() || it->second.committed_origin.empty()) {
            t.error = "This page cannot use passkeys yet.";
            return t;
        }
        const State& st = it->second;
        const Origin claimed = parse_origin(shim_origin);
        if (!claimed.valid || claimed.serialized != st.committed_origin) {
            t.error = "The page changed while the passkey request was being sent.";
            return t;
        }
        t.doc_ok = true;
        t.origin = st.committed_origin;
        t.generation = st.generation;
        if (st.blocked_until_ms > now_ms && st.strike_origin == st.committed_origin) {
            t.error = "Passkey requests from this site are paused because the last one was dismissed. Try again in " +
                      std::to_string((st.blocked_until_ms - now_ms + 999) / 1000) + " s.";
            return t;
        }
        t.ok = true;
        return t;
    }

    bool still_current(const void* view, const DocTicket& t) const {
        const auto it = views_.find(view);
        return t.doc_ok && it != views_.end() && it->second.generation == t.generation && it->second.committed_origin == t.origin;
    }

    // The user dismissed (or let time out) a prompt from origin: refuse further requests from it in this
    // view for 10 s, doubling per dismissal up to 5 min. A commit to another origin clears it.
    void record_dismissal(const void* view, const std::string& origin, long long now_ms) {
        const auto it = views_.find(view);
        if (it == views_.end() || origin.empty() || it->second.committed_origin != origin) return;
        State& st = it->second;
        if (st.strike_origin != origin) {
            st.strikes = 0;
            st.strike_origin = origin;
        }
        ++st.strikes;
        long long window = kBackoffBaseMs;
        for (int i = 1; i < st.strikes && window < kBackoffMaxMs; ++i) window *= 2;
        st.blocked_until_ms = now_ms + std::min(window, kBackoffMaxMs);
    }
    void record_success(const void* view) {
        const auto it = views_.find(view);
        if (it == views_.end()) return;
        it->second.strikes = 0;
        it->second.blocked_until_ms = 0;
        it->second.strike_origin.clear();
    }

private:
    struct State {
        std::string committed_origin;
        uint64_t generation = 0;
        int strikes = 0;
        long long blocked_until_ms = 0;
        std::string strike_origin;
    };
    std::map<const void*, State> views_;
};

// True when a reply JSON is a successful ceremony result ({"ok":true,"credential":...}).
inline bool reply_is_success(const std::string& reply_json) {
    Json j;
    return json_parse(reply_json, j) && j.is_object() && j.get_bool("ok") && j.find("credential");
}

// JS snippet for the evaluate_javascript reply fallback. Both values are JSON-encoded (JS-safe).
inline std::string build_shim_delivery_script(const std::string& request_id, const std::string& reply_json) {
    return "(function(){try{var d=window.__horeyeusPasskeyDeliver;if(typeof d==='function')d(" + json_quote(request_id) +
           "," + json_quote(reply_json) + ");}catch(_){}})();";
}

// ==================== JS SHIM ====================
// Inject at document-start, TOP FRAME ONLY; never on Windows.
// __HOREYEUS_PK_TOKEN__ -> per-browser-session random token (JSON string); __HOREYEUS_PK_FORCE__ -> true on macOS.
inline constexpr const char* kPasskeyShimTemplate = R"HPKJS(
(function () {
  'use strict';
  var TOKEN = __HOREYEUS_PK_TOKEN__;
  var FORCE = __HOREYEUS_PK_FORCE__;
  try { if (window.top !== window.self) return; } catch (e) { return; }
  if (window.__horeyeusPasskeyShim) return;
  if (typeof window.PublicKeyCredential !== 'undefined' && !FORCE) return;
  // Origin of THIS document, captured at document start; native requires it to equal the committed origin.
  var ORIGIN = '';
  try { ORIGIN = String(window.location.origin); } catch (e) { ORIGIN = ''; }
  var handler = null;
  try { handler = window.webkit.messageHandlers.horeyeusPasskey; } catch (e) { handler = null; }
  if (!handler || typeof handler.postMessage !== 'function') return;

  // Capture everything we rely on before page scripts run.
  var rawPost = handler.postMessage;
  var apply = Reflect.apply;
  var defineProperty = Object.defineProperty;
  var objCreate = Object.create;
  var jsonStringify = JSON.stringify;
  var jsonParse = JSON.parse;
  var NativePromise = Promise;
  var promiseThen = Promise.prototype.then;
  var promiseResolve = Promise.resolve.bind(Promise);
  var promiseReject = Promise.reject.bind(Promise);
  var U8 = Uint8Array;
  var AB = ArrayBuffer;
  var isView = ArrayBuffer.isView;
  var abSlice = ArrayBuffer.prototype.slice;
  var u8Subarray = Uint8Array.prototype.subarray;
  var DOMEx = window.DOMException;
  var TypeErr = TypeError;
  var fromCharCode = String.fromCharCode;
  var charCodeAt = String.prototype.charCodeAt;
  var strReplace = String.prototype.replace;
  var btoaFn = window.btoa;
  var atobFn = window.atob;
  var setTimeoutFn = window.setTimeout;
  var clearTimeoutFn = window.clearTimeout;
  var cryptoObj = window.crypto;
  var getRandomValues = cryptoObj && cryptoObj.getRandomValues;
  var addEvt = EventTarget.prototype.addEventListener;
  var removeEvt = EventTarget.prototype.removeEventListener;
  var wmGet = WeakMap.prototype.get;
  var wmSet = WeakMap.prototype.set;
  var slots = new WeakMap();
  var pending = objCreate(null);
  var ALLOWED = objCreate(null);
  ALLOWED.NotAllowedError = 1; ALLOWED.InvalidStateError = 1; ALLOWED.NotSupportedError = 1;
  ALLOWED.SecurityError = 1; ALLOWED.AbortError = 1; ALLOWED.ConstraintError = 1;
  ALLOWED.UnknownError = 1; ALLOWED.TypeError = 1;

  function domError(name, message) {
    if (!ALLOWED[name]) name = 'NotAllowedError';
    if (name === 'TypeError') return new TypeErr(message || 'Invalid passkey request.');
    try { return new DOMEx(message || name, name); } catch (e) { var err = new Error(message || name); err.name = name; return err; }
  }
  function str(v) { return (v === undefined || v === null) ? '' : String(v); }
  function toBytes(src, what) {
    if (src instanceof AB) return new U8(src);
    if (isView(src)) return new U8(src.buffer, src.byteOffset, src.byteLength);
    throw new TypeErr(what + ' must be an ArrayBuffer or ArrayBufferView.');
  }
  function b64urlFromBytes(bytes) {
    var bin = '';
    for (var i = 0; i < bytes.length; i += 0x8000) bin += apply(fromCharCode, null, apply(u8Subarray, bytes, [i, i + 0x8000]));
    var b = apply(btoaFn, window, [bin]);
    b = apply(strReplace, b, [/\+/g, '-']);
    b = apply(strReplace, b, [/\//g, '_']);
    return apply(strReplace, b, [/=+$/, '']);
  }
  function b64url(src, what) { return b64urlFromBytes(toBytes(src, what)); }
  function bufFromB64url(s) {
    s = apply(strReplace, String(s || ''), [/-/g, '+']);
    s = apply(strReplace, s, [/_/g, '/']);
    while (s.length % 4) s += '=';
    var bin = apply(atobFn, window, [s]);
    var out = new U8(bin.length);
    for (var i = 0; i < bin.length; i++) out[i] = apply(charCodeAt, bin, [i]);
    return out.buffer;
  }
  function copyBuf(b) { return apply(abSlice, b, [0]); }
  function randomId() {
    var a = new U8(16);
    if (getRandomValues) apply(getRandomValues, cryptoObj, [a]);
    else for (var i = 0; i < 16; i++) a[i] = Math.floor(Math.random() * 256);
    return b64urlFromBytes(a);
  }
  // Only primitives are stringified next to TOKEN, so page-defined toJSON hooks never see it.
  function send(op, requestId, timeout, payload) {
    var msg = '{"token":' + jsonStringify(TOKEN) + ',"op":' + jsonStringify(op) +
              ',"requestId":' + jsonStringify(requestId) + ',"timeout":' + jsonStringify(timeout) +
              ',"origin":' + jsonStringify(ORIGIN) +
              (payload ? ',"publicKey":' + payload : '') + '}';
    return apply(rawPost, handler, [msg]);
  }
  function clampTimeout(t) {
    var n = Number(t);
    if (!(n > 0)) n = 300000;
    if (n < 10000) n = 10000;
    if (n > 600000) n = 600000;
    return Math.floor(n);
  }
  function abortReason(signal) {
    var r = signal && signal.reason;
    return r !== undefined ? r : domError('AbortError', 'The operation was aborted.');
  }
  function encodeDescriptors(list, what) {
    var out = [];
    if (list === undefined || list === null) return out;
    if (typeof list.length !== 'number') throw new TypeErr(what + ' must be a sequence.');
    for (var i = 0; i < list.length; i++) {
      var d = list[i];
      if (!d || typeof d !== 'object') throw new TypeErr(what + ' entries must be objects.');
      if (d.type !== undefined && String(d.type) !== 'public-key') continue;
      out.push({ type: 'public-key', id: b64url(d.id, what + '.id') });
    }
    return out;
  }
  function encodeCreate(pk) {
    if (!pk || typeof pk !== 'object') throw new TypeErr('publicKey options are required.');
    if (!pk.rp || typeof pk.rp !== 'object') throw new TypeErr('publicKey.rp is required.');
    if (!pk.user || typeof pk.user !== 'object') throw new TypeErr('publicKey.user is required.');
    if (pk.challenge === undefined || pk.challenge === null) throw new TypeErr('publicKey.challenge is required.');
    if (!pk.pubKeyCredParams || typeof pk.pubKeyCredParams.length !== 'number') throw new TypeErr('publicKey.pubKeyCredParams is required.');
    var params = [];
    for (var i = 0; i < pk.pubKeyCredParams.length; i++) {
      var p = pk.pubKeyCredParams[i] || {};
      params.push({ type: str(p.type), alg: Number(p.alg) });
    }
    var rp = { name: str(pk.rp.name) };
    if (pk.rp.id !== undefined && pk.rp.id !== null) rp.id = String(pk.rp.id);
    var sel = pk.authenticatorSelection || {};
    var ext = pk.extensions || {};
    return {
      challenge: b64url(pk.challenge, 'publicKey.challenge'),
      rp: rp,
      user: { id: b64url(pk.user.id, 'publicKey.user.id'), name: str(pk.user.name), displayName: str(pk.user.displayName) },
      pubKeyCredParams: params,
      excludeCredentials: encodeDescriptors(pk.excludeCredentials, 'excludeCredentials'),
      authenticatorSelection: {
        authenticatorAttachment: str(sel.authenticatorAttachment), residentKey: str(sel.residentKey),
        requireResidentKey: !!sel.requireResidentKey, userVerification: str(sel.userVerification)
      },
      attestation: str(pk.attestation),
      extensions: { credProps: !!ext.credProps }
    };
  }
  function encodeGet(pk) {
    if (!pk || typeof pk !== 'object') throw new TypeErr('publicKey options are required.');
    if (pk.challenge === undefined || pk.challenge === null) throw new TypeErr('publicKey.challenge is required.');
    var out = {
      challenge: b64url(pk.challenge, 'publicKey.challenge'),
      allowCredentials: encodeDescriptors(pk.allowCredentials, 'allowCredentials'),
      userVerification: str(pk.userVerification)
    };
    if (pk.rpId !== undefined && pk.rpId !== null) out.rpId = String(pk.rpId);
    return out;
  }

  function ceremony(op, body, timeout, signal, build) {
    return new NativePromise(function (resolve, reject) {
      if (signal && signal.aborted) { reject(abortReason(signal)); return; }
      var id = randomId();
      var done = false;
      var timer = 0;
      var payload = jsonStringify(body);
      function finish(err, value) {
        if (done) return;
        done = true;
        delete pending[id];
        if (timer) apply(clearTimeoutFn, window, [timer]);
        if (signal) { try { apply(removeEvt, signal, ['abort', onAbort]); } catch (e) {} }
        if (err) reject(err); else resolve(value);
      }
      function cancelNative() { try { send('cancel', id, 0, ''); } catch (e) {} }
      function onAbort() { cancelNative(); finish(abortReason(signal)); }
      function onReply(text) {
        if (done) return;
        var r = null;
        try { r = (typeof text === 'string') ? jsonParse(text) : null; } catch (e) { r = null; }
        if (!r || typeof r !== 'object') { finish(domError('NotAllowedError', 'Invalid reply from Prowseir Passkeys.')); return; }
        if (!r.ok) { finish(domError(str(r.name), str(r.message))); return; }
        var cred;
        try { cred = build(r.credential); } catch (e) { finish(domError('NotAllowedError', 'Malformed passkey response.')); return; }
        finish(null, cred);
      }
      pending[id] = onReply;
      if (signal) { try { apply(addEvt, signal, ['abort', onAbort]); } catch (e) {} }
      timer = apply(setTimeoutFn, window, [function () {
        cancelNative();
        finish(domError('NotAllowedError', 'The operation either timed out or was not allowed.'));
      }, timeout]);
      var ret;
      try { ret = send(op, id, timeout, payload); } catch (e) { finish(domError('NotAllowedError', 'Prowseir Passkeys is unavailable.')); return; }
      // Reply-capable handlers resolve with the JSON string. Newer WebKit also returns a promise
      // (resolving undefined) for plain handlers; then the reply arrives via __horeyeusPasskeyDeliver.
      if (ret && typeof ret.then === 'function') {
        try {
          apply(promiseThen, ret, [function (v) { if (typeof v === 'string') onReply(v); },
                                   function () { finish(domError('NotAllowedError', 'Prowseir Passkeys request failed.')); }]);
        } catch (e) {}
      }
    });
  }

)HPKJS"  /* split: MSVC limits a single string literal to ~16 KB */ R"HPKJS(
  // Reply fallback for WebKit without script-message replies: native evaluates
  // window.__horeyeusPasskeyDeliver(requestId, json). Non-writable, non-configurable.
  try {
    defineProperty(window, '__horeyeusPasskeyDeliver', {
      value: function (id, text) { var f = pending[String(id)]; if (typeof f === 'function') f(text); },
      writable: false, configurable: false, enumerable: false
    });
  } catch (e) {}

  function illegal() { throw new TypeErr('Illegal constructor'); }
  function slot(o) { var s = (o && typeof o === 'object') ? apply(wmGet, slots, [o]) : undefined; if (!s) throw new TypeErr('Illegal invocation'); return s; }
  function getter(proto, name, fn) { defineProperty(proto, name, { get: fn, enumerable: true, configurable: true }); }
  function method(target, name, fn) { defineProperty(target, name, { value: fn, writable: true, enumerable: true, configurable: true }); }

  var BaseCredential = (typeof window.Credential === 'function') ? window.Credential : function Credential() { illegal(); };
  function PublicKeyCredential() { illegal(); }
  function AuthenticatorResponse() { illegal(); }
  function AuthenticatorAttestationResponse() { illegal(); }
  function AuthenticatorAssertionResponse() { illegal(); }
  PublicKeyCredential.prototype = objCreate(BaseCredential.prototype, { constructor: { value: PublicKeyCredential, writable: true, configurable: true } });
  AuthenticatorAttestationResponse.prototype = objCreate(AuthenticatorResponse.prototype, { constructor: { value: AuthenticatorAttestationResponse, writable: true, configurable: true } });
  AuthenticatorAssertionResponse.prototype = objCreate(AuthenticatorResponse.prototype, { constructor: { value: AuthenticatorAssertionResponse, writable: true, configurable: true } });

  getter(AuthenticatorResponse.prototype, 'clientDataJSON', function () { return slot(this).clientDataJSON; });
  getter(AuthenticatorAttestationResponse.prototype, 'attestationObject', function () { return slot(this).attestationObject; });
  method(AuthenticatorAttestationResponse.prototype, 'getAuthenticatorData', function () { return copyBuf(slot(this).authenticatorData); });
  method(AuthenticatorAttestationResponse.prototype, 'getPublicKey', function () { return copyBuf(slot(this).publicKey); });
  method(AuthenticatorAttestationResponse.prototype, 'getPublicKeyAlgorithm', function () { return slot(this).publicKeyAlgorithm; });
  method(AuthenticatorAttestationResponse.prototype, 'getTransports', function () { slot(this); return ['internal']; });
  getter(AuthenticatorAssertionResponse.prototype, 'authenticatorData', function () { return slot(this).authenticatorData; });
  getter(AuthenticatorAssertionResponse.prototype, 'signature', function () { return slot(this).signature; });
  getter(AuthenticatorAssertionResponse.prototype, 'userHandle', function () { return slot(this).userHandle; });

  getter(PublicKeyCredential.prototype, 'id', function () { return slot(this).id; });
  getter(PublicKeyCredential.prototype, 'rawId', function () { return slot(this).rawId; });
  getter(PublicKeyCredential.prototype, 'type', function () { slot(this); return 'public-key'; });
  getter(PublicKeyCredential.prototype, 'authenticatorAttachment', function () { slot(this); return 'platform'; });
  getter(PublicKeyCredential.prototype, 'response', function () { return slot(this).response; });
  method(PublicKeyCredential.prototype, 'getClientExtensionResults', function () { return jsonParse(slot(this).ext); });
  method(PublicKeyCredential.prototype, 'toJSON', function () {
    var s = slot(this);
    var w = s.wire;
    var r = w.response || {};
    var resp = { clientDataJSON: str(r.clientDataJSON) };
    if (s.kind === 'create') {
      resp.attestationObject = str(r.attestationObject);
      resp.authenticatorData = str(r.authenticatorData);
      resp.publicKey = str(r.publicKey);
      resp.publicKeyAlgorithm = Number(r.publicKeyAlgorithm);
      resp.transports = ['internal'];
    } else {
      resp.authenticatorData = str(r.authenticatorData);
      resp.signature = str(r.signature);
      if (r.userHandle) resp.userHandle = str(r.userHandle);
    }
    return { id: s.id, rawId: s.id, type: 'public-key', authenticatorAttachment: 'platform',
             response: resp, clientExtensionResults: jsonParse(s.ext) };
  });

  method(PublicKeyCredential, 'isUserVerifyingPlatformAuthenticatorAvailable', function () { return promiseResolve(true); });
  method(PublicKeyCredential, 'isConditionalMediationAvailable', function () { return promiseResolve(false); });
  method(PublicKeyCredential, 'getClientCapabilities', function () {
    return promiseResolve({
      conditionalCreate: false, conditionalGet: false, hybridTransport: false,
      passkeyPlatformAuthenticator: true, userVerifyingPlatformAuthenticator: true,
      relatedOrigins: false, signalAllAcceptedCredentials: false, signalCurrentUserDetails: false,
      signalUnknownCredential: false, 'extension:credProps': true
    });
  });
  function cloneDescriptorsFromJSON(list) {
    var out = [];
    if (!list) return out;
    for (var i = 0; i < list.length; i++) {
      var d = list[i] || {};
      var o = { type: d.type || 'public-key', id: bufFromB64url(d.id) };
      if (d.transports) o.transports = d.transports;
      out.push(o);
    }
    return out;
  }
  function shallow(o) { var r = {}; if (o) for (var k in o) r[k] = o[k]; return r; }
  method(PublicKeyCredential, 'parseCreationOptionsFromJSON', function (j) {
    if (!j || typeof j !== 'object' || !j.user) throw new TypeErr('Invalid PublicKeyCredentialCreationOptionsJSON.');
    var o = shallow(j);
    o.challenge = bufFromB64url(j.challenge);
    o.user = shallow(j.user);
    o.user.id = bufFromB64url(j.user.id);
    if (j.excludeCredentials) o.excludeCredentials = cloneDescriptorsFromJSON(j.excludeCredentials);
    return o;
  });
  method(PublicKeyCredential, 'parseRequestOptionsFromJSON', function (j) {
    if (!j || typeof j !== 'object') throw new TypeErr('Invalid PublicKeyCredentialRequestOptionsJSON.');
    var o = shallow(j);
    o.challenge = bufFromB64url(j.challenge);
    if (j.allowCredentials) o.allowCredentials = cloneDescriptorsFromJSON(j.allowCredentials);
    return o;
  });

  function makeCredential(kind, c, resp) {
    if (!c || typeof c !== 'object' || typeof c.id !== 'string') throw new TypeErr('bad credential');
    var cred = objCreate(PublicKeyCredential.prototype);
    apply(wmSet, slots, [cred, { kind: kind, id: c.id, rawId: bufFromB64url(c.rawId || c.id), response: resp,
                                 ext: jsonStringify(c.clientExtensionResults || {}), wire: c }]);
    return cred;
  }
  function buildAttestation(c) {
    var r = (c && c.response) || {};
    var resp = objCreate(AuthenticatorAttestationResponse.prototype);
    apply(wmSet, slots, [resp, {
      clientDataJSON: bufFromB64url(r.clientDataJSON), attestationObject: bufFromB64url(r.attestationObject),
      authenticatorData: bufFromB64url(r.authenticatorData), publicKey: bufFromB64url(r.publicKey),
      publicKeyAlgorithm: Number(r.publicKeyAlgorithm)
    }]);
    return makeCredential('create', c, resp);
  }
  function buildAssertion(c) {
    var r = (c && c.response) || {};
    var resp = objCreate(AuthenticatorAssertionResponse.prototype);
    apply(wmSet, slots, [resp, {
      clientDataJSON: bufFromB64url(r.clientDataJSON), authenticatorData: bufFromB64url(r.authenticatorData),
      signature: bufFromB64url(r.signature), userHandle: r.userHandle ? bufFromB64url(r.userHandle) : null
    }]);
    return makeCredential('get', c, resp);
  }

  function pkCreate(options) {
    var pk = options.publicKey;
    var body;
    try { body = encodeCreate(pk); } catch (e) { return promiseReject(e); }
    return ceremony('create', body, clampTimeout(pk.timeout), options.signal, buildAttestation);
  }
  function pkGet(options) {
    if (options.mediation === 'conditional')
      return promiseReject(domError('NotSupportedError', 'Conditional mediation is not supported by Prowseir Passkeys.'));
    var pk = options.publicKey;
    var body;
    try { body = encodeGet(pk); } catch (e) { return promiseReject(e); }
    return ceremony('get', body, clampTimeout(pk.timeout), options.signal, buildAssertion);
  }
  function wantsPublicKey(options) { return !!(options && typeof options === 'object' && options.publicKey); }

  var creds = null;
  try { creds = navigator.credentials; } catch (e) { creds = null; }
  if (creds && typeof creds.create === 'function' && typeof creds.get === 'function') {
    var origCreate = creds.create;
    var origGet = creds.get;
    method(creds, 'create', function create(options) {
      return wantsPublicKey(options) ? pkCreate(options) : apply(origCreate, creds, [options]);
    });
    method(creds, 'get', function get(options) {
      return wantsPublicKey(options) ? pkGet(options) : apply(origGet, creds, [options]);
    });
  } else {
    var proto = (typeof window.CredentialsContainer === 'function') ? window.CredentialsContainer.prototype : Object.prototype;
    var container = objCreate(proto);
    method(container, 'create', function create(options) {
      return wantsPublicKey(options) ? pkCreate(options)
        : promiseReject(domError('NotSupportedError', 'Only publicKey credentials are supported.'));
    });
    method(container, 'get', function get(options) {
      return wantsPublicKey(options) ? pkGet(options)
        : promiseReject(domError('NotSupportedError', 'Only publicKey credentials are supported.'));
    });
    method(container, 'store', function store() {
      return promiseReject(domError('NotSupportedError', 'Storing credentials is not supported.'));
    });
    method(container, 'preventSilentAccess', function preventSilentAccess() { return promiseResolve(undefined); });
    try {
      defineProperty(Navigator.prototype, 'credentials', { get: function () { return container; }, enumerable: true, configurable: true });
    } catch (e) {
      try { defineProperty(navigator, 'credentials', { value: container, enumerable: true, configurable: true }); } catch (e2) {}
    }
  }

  function expose(name, value) {
    try { defineProperty(window, name, { value: value, writable: true, configurable: true, enumerable: false }); } catch (e) {}
  }
  if (typeof window.Credential !== 'function') expose('Credential', BaseCredential);
  expose('PublicKeyCredential', PublicKeyCredential);
  expose('AuthenticatorResponse', AuthenticatorResponse);
  expose('AuthenticatorAttestationResponse', AuthenticatorAttestationResponse);
  expose('AuthenticatorAssertionResponse', AuthenticatorAssertionResponse);
  try { defineProperty(window, '__horeyeusPasskeyShim', { value: true, writable: false, configurable: false, enumerable: false }); } catch (e) {}
})();
)HPKJS";

// ==================== SHIM SCRIPT BUILDER ====================
// Builds the shim with the session token baked in. force_install=true on macOS (native
// PublicKeyCredential exists but fails without the entitlement); Linux passes false.
inline std::string build_passkey_shim_script(const std::string& session_token, bool force_install) {
    std::string js = kPasskeyShimTemplate;
    auto replace_once = [&js](const std::string& key, const std::string& value) {
        const size_t p = js.find(key);
        if (p != std::string::npos) js.replace(p, key.size(), value);
    };
    replace_once("__HOREYEUS_PK_TOKEN__", json_quote(session_token));
    replace_once("__HOREYEUS_PK_FORCE__", force_install ? "true" : "false");
    return js;
}

}  // namespace passkeys
}  // namespace horeyeus
