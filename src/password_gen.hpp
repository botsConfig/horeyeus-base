#pragma once

// Password generator and strength meter. Pure logic over the operating system's secure random source
// (platform::secure_random_bytes, so it builds on Linux, macOS and Windows). No GTK.

#include "platform.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus {

namespace pwgen_detail {

inline const char* lower_set() { return "abcdefghijklmnopqrstuvwxyz"; }
inline const char* upper_set() { return "ABCDEFGHIJKLMNOPQRSTUVWXYZ"; }
inline const char* digit_set() { return "0123456789"; }
// No quotes, backslash, space or angle brackets: safe to paste in forms, shells and HTML.
inline const char* symbol_set() { return "!@#$%^&*()-_=+[]{};:,.?"; }

// Uniform value in [0, n) by rejection sampling on random bytes (no modulo bias).
// Returns false if the random source fails.
inline bool uniform(size_t n, size_t& out) {
    if (n == 0 || n > 256) return false;
    const unsigned limit = static_cast<unsigned>(256 - (256 % n));
    for (int tries = 0; tries < 10000; ++tries) {
        unsigned char b = 0;
        if (!platform::secure_random_bytes(&b, 1)) return false;
        if (b < limit) {
            out = b % n;
            return true;
        }
    }
    return false;
}

inline bool pick(const std::string& set, char& out) {
    size_t i = 0;
    if (!uniform(set.size(), i)) return false;
    out = set[i];
    return true;
}

inline std::string lower_copy(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return r;
}

// Longest stretch of s (lowercased) that is a substring of one keyboard row or of the
// alphabet / digits in order, forwards or backwards.
inline size_t longest_sequence_run(const std::string& s) {
    static const char* rows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm", "1234567890",
                                 "abcdefghijklmnopqrstuvwxyz", "azertyuiop", "qwertzuiop"};
    size_t best = 0;
    for (const char* r : rows) {
        std::string fwd = r, rev(fwd.rbegin(), fwd.rend());
        for (const std::string* row : {&fwd, &rev}) {
            for (size_t i = 0; i < s.size(); ++i) {
                size_t pos = row->find(s[i]);
                if (pos == std::string::npos) continue;
                size_t n = 1;
                while (i + n < s.size() && pos + n < row->size() && (*row)[pos + n] == s[i + n]) ++n;
                best = std::max(best, n);
            }
        }
    }
    return best;
}

inline bool is_weak_pattern(const std::string& pw) {
    if (pw.empty()) return true;
    // One character repeated.
    if (pw.find_first_not_of(pw[0]) == std::string::npos) return true;
    // A short unit repeated ("abab", "abcabcabc").
    for (size_t unit = 2; unit * 2 <= pw.size() && unit <= 4; ++unit) {
        if (pw.size() % unit != 0) continue;
        bool rep = true;
        for (size_t i = unit; i < pw.size() && rep; ++i) rep = pw[i] == pw[i - unit];
        if (rep) return true;
    }
    std::string low = lower_copy(pw);
    // Well-known weak words and number runs that make up at least half of the password.
    static const char* tokens[] = {"password", "passw0rd", "passwort", "p@ssword", "p@ssw0rd",
                                   "123456",   "12345",    "qwerty",   "letmein",  "iloveyou",
                                   "admin",    "welcome",  "monkey",   "dragon",   "111111",
                                   "000000",   "abc123"};
    for (const char* t : tokens) {
        std::string tok = t;
        if (low.find(tok) != std::string::npos && tok.size() * 2 >= low.size()) return true;
    }
    // Keyboard or alphabet run covering at least half of the password (min 5 chars).
    size_t run = longest_sequence_run(low);
    if (run >= 5 && run * 2 >= low.size()) return true;
    return false;
}

}  // namespace pwgen_detail

// Random password of len characters (clamped to 8..128) with at least one lowercase, one
// uppercase, one digit and, when symbols is true, one symbol. Returns an empty string only
// if the system random source fails.
inline std::string generate_password(size_t len = 20, bool symbols = true) {
    using namespace pwgen_detail;
    if (len < 8) len = 8;
    if (len > 128) len = 128;
    std::vector<std::string> classes = {lower_set(), upper_set(), digit_set()};
    if (symbols) classes.push_back(symbol_set());
    std::string all;
    for (const std::string& c : classes) all += c;

    std::string out;
    out.reserve(len);
    for (const std::string& c : classes) {  // one guaranteed character per class
        char ch = 0;
        if (!pick(c, ch)) return std::string();
        out.push_back(ch);
    }
    while (out.size() < len) {
        char ch = 0;
        if (!pick(all, ch)) return std::string();
        out.push_back(ch);
    }
    // Fisher-Yates shuffle so the guaranteed characters are not always up front.
    for (size_t i = out.size() - 1; i > 0; --i) {
        size_t j = 0;
        if (!uniform(i + 1, j)) return std::string();
        std::swap(out[i], out[j]);
    }
    return out;
}

// 0 = Very weak .. 4 = Strong, from length and character classes. Common weak patterns
// (one repeated character, "password", "123456", keyboard runs, ...) are forced to 0.
inline int password_strength(const std::string& pw) {
    using namespace pwgen_detail;
    if (pw.size() < 8 || is_weak_pattern(pw)) return 0;
    bool lower = false, upper = false, digit = false, other = false;
    std::string distinct;
    for (unsigned char c : pw) {
        if (c >= 'a' && c <= 'z') lower = true;
        else if (c >= 'A' && c <= 'Z') upper = true;
        else if (c >= '0' && c <= '9') digit = true;
        else other = true;
        if (distinct.find(static_cast<char>(c)) == std::string::npos) distinct.push_back(static_cast<char>(c));
    }
    int classes = int(lower) + int(upper) + int(digit) + int(other);
    int by_len = pw.size() < 12 ? 1 : pw.size() < 16 ? 2 : pw.size() < 20 ? 3 : 4;
    int cap = classes <= 1 ? 2 : classes == 2 ? 3 : 4;
    int score = std::min(by_len, cap);
    if (distinct.size() * 3 < pw.size()) score = std::min(score, 1);  // few distinct chars
    return score;
}

inline std::string strength_label(int strength) {
    switch (strength) {
        case 0: return "Very weak";
        case 1: return "Weak";
        case 2: return "Fair";
        case 3: return "Good";
        default: return strength < 0 ? "Very weak" : "Strong";
    }
}

}  // namespace horeyeus
