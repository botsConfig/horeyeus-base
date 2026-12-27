#pragma once

// Rows of the history page (every platform): the visits of one day to one address are one row, with the time of day
// and an address people can read. Pure and unit-tested; build_history_page_dated_html only draws what this returns.

#include "site_modes.hpp"

#include <cctype>
#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::history_page {

inline constexpr long long kNoDay = (std::numeric_limits<long long>::min)();  // Row::day when no time is known (brackets: windows.h)

struct Row {
    std::string url;          // the address as recorded
    std::string title;        // "" = not known
    std::string link_text;    // the title, else the readable address
    std::string second_line;  // "site/path" under a title; "" without a title
    std::string host;         // value of the "More from this site" filter; "" = no filter (not a web page)
    std::string time_text;    // "14:32"; "" = not known
    int visits = 0;
    long long ts = 0;         // latest visit of the row, seconds since 1970 (UTC); 0 = not known
    long long day = kNoDay;   // calendar day of the viewer, days since 1970
};

inline long long floor_div(long long a, long long b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// Time of day on the viewer's clock ("14:32"); "" when the time is not known.
inline std::string clock_text(long long ts, int utc_offset_sec) {
    if (ts <= 0) return "";
    const long long local = ts + utc_offset_sec;
    const int minutes = static_cast<int>((local - floor_div(local, 86400) * 86400) / 60);
    auto two = [](int v) { return std::string(v < 10 ? "0" : "") + std::to_string(v); };
    return two(minutes / 60) + ":" + two(minutes % 60);
}

// ==================== READABLE ADDRESSES ====================
// False for characters that are invisible, turn the text around or only look like a space: they stay percent-encoded.
inline bool printable_code_point(unsigned long cp) {
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0xA0)) return false;
    if (cp == 0xAD || cp == 0x34F || cp == 0x61C || cp == 0x115F || cp == 0x1160 || cp == 0x1680 || cp == 0x180E) return false;
    if ((cp >= 0x2000 && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202F) || (cp >= 0x205F && cp <= 0x206F)) return false;
    if (cp == 0x2800 || cp == 0x3000 || cp == 0x3164 || cp == 0xFEFF || cp == 0xFFA0) return false;
    if ((cp >= 0xFFF0 && cp <= 0xFFFF) || (cp >= 0xE0000 && cp <= 0xE007F)) return false;
    return true;
}

// Bytes of the UTF-8 character that starts at s[i], with its code point; 0 when s[i] does not start a valid one.
inline size_t utf8_char(const std::string& s, size_t i, unsigned long& cp) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) { cp = c; return 1; }
    const size_t len = (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    if (len == 0 || i + len > s.size()) return 0;
    cp = c & (0x7F >> len);
    for (size_t k = 1; k < len; ++k) {
        const unsigned char n = static_cast<unsigned char>(s[i + k]);
        if ((n & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (n & 0x3F);
    }
    if ((len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return 0;
    return len;
}

// The byte written as "%XX" at s[i], or -1.
inline int percent_byte(const std::string& s, size_t i) {
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    if (i + 2 >= s.size() || s[i] != '%') return -1;
    const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
    return hi < 0 || lo < 0 ? -1 : hi * 16 + lo;
}

// `s` as text to show: characters that cannot be seen are written "%XX". With `decode`, percent signs are turned back
// into characters where the result is printable and cannot be taken for a part of the address ("/ ? # % & =" stay).
inline std::string visible_text(const std::string& s, bool decode) {
    static const char* hex = "0123456789ABCDEF";
    static const std::string keep = "/?#%&=";
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const int first = decode ? percent_byte(s, i) : -1;
        if (first >= 0) {
            std::string bytes(1, static_cast<char>(first));
            for (size_t at = i + 3; first >= 0x80 && bytes.size() < 4; at += 3) {
                const int next = percent_byte(s, at);
                if (next < 0x80 || next > 0xBF) break;
                bytes.push_back(static_cast<char>(next));
            }
            unsigned long cp = 0;
            const size_t len = utf8_char(bytes, 0, cp);
            if (len && printable_code_point(cp) && !(cp < 0x80 && keep.find(static_cast<char>(cp)) != std::string::npos)) {
                out.append(bytes, 0, len);
                i += 3 * len;
            } else {
                out.append(s, i, 3);
                i += 3;
            }
            continue;
        }
        unsigned long cp = 0;
        const size_t len = utf8_char(s, i, cp);
        if (len && printable_code_point(cp)) {
            out.append(s, i, len);
            i += len;
        } else {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
            ++i;
        }
    }
    return out;
}

// A host name as people say it: lower case and without "www." (kept when nothing but the ending would be left).
inline std::string display_site(std::string site) {
    for (auto& c : site) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (site.rfind("www.", 0) == 0 && site.find('.', 4) != std::string::npos) site.erase(0, 4);
    return site;
}

struct AddressParts {
    std::string scheme;  // as shown: "" for https
    std::string site;    // host without user name, password and port
    std::string rest;    // port, path, query and fragment
};

inline AddressParts address_parts(const std::string& url) {
    AddressParts p;
    const size_t sep = url.find("://");
    if (sep == std::string::npos) { p.rest = visible_text(url, false); return p; }
    std::string scheme = url.substr(0, sep);
    for (auto& c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool web = scheme == "http" || scheme == "https";
    const size_t start = sep + 3, end = url.find_first_of(web ? "/?#\\" : "/?#", start);
    std::string authority = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    std::string tail = end == std::string::npos ? std::string() : url.substr(end);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos) authority.erase(0, at + 1);  // the host must be what stands first
    size_t port = std::string::npos;
    if (!authority.empty() && authority[0] == '[') {
        const size_t close = authority.find(']');
        if (close != std::string::npos) port = close + 1;
    } else {
        port = authority.find(':');
    }
    const std::string site = port == std::string::npos ? authority : authority.substr(0, port);
    p.site = visible_text(web ? display_site(site) : site, false);
    if (tail == "/" && !p.site.empty()) tail.clear();
    p.rest = (port == std::string::npos ? std::string() : visible_text(authority.substr(port), false)) + visible_text(tail, true);
    if (scheme != "https" || p.site.empty()) p.scheme = scheme + "://";
    return p;
}

// The address without "https://", "www.", user name and password; never cut, so the host is always there.
inline std::string readable_address(const std::string& url) {
    const AddressParts p = address_parts(url);
    const std::string out = p.scheme + p.site + p.rest;
    return out.empty() ? url : out;
}

// ==================== ROWS ====================
// `entries` (with url, ts and title; ts 0 = not known) are oldest first, as the browser records them. Rows are newest
// first, one per day and address; all visits without a time count as one day.
template <class Entry>
inline std::vector<Row> rows(const std::vector<Entry>& entries, long long now, int utc_offset) {
    std::vector<Row> out;
    std::map<std::pair<long long, std::string>, size_t> index;
    const long long today = floor_div(now + utc_offset, 86400);
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        const long long ts = it->ts > 0 ? static_cast<long long>(it->ts) : 0;
        long long day = kNoDay;
        if (ts > 0) {
            day = floor_div(ts + utc_offset, 86400);
            if (now > 0 && day > today) day = today;  // a clock that was ahead: still under "Today"
        }
        const auto found = index.emplace(std::make_pair(day, it->url), out.size());
        if (found.second) {
            out.emplace_back();
            out.back().url = it->url;
            out.back().day = day;
        }
        Row& row = out[found.first->second];
        ++row.visits;
        if (ts > row.ts) row.ts = ts;
        if (row.title.empty() && it->title.find_first_not_of(" \t\r\n\f\v") != std::string::npos) row.title = it->title;
    }
    for (Row& row : out) {
        row.host = site_modes::host_of_url(row.url);
        row.time_text = clock_text(row.ts, utc_offset);
        if (row.title.empty()) {
            row.link_text = readable_address(row.url);
        } else {
            row.link_text = row.title;
            const AddressParts p = address_parts(row.url);
            // Under a title a web page needs no scheme: site and path.
            row.second_line = row.host.empty() ? readable_address(row.url) : p.site + p.rest;
        }
    }
    return out;
}

}  // namespace horeyeus::history_page
