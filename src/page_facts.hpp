#pragma once
// Page info: the plain words about one page (by roman a. s. arco). Pure functions, no engine and no other header of the
// browser. Addresses and certificate names are untrusted: nothing here escapes HTML, the page builder does that.
// A fact is only stated when the browser knows it; a part that is unknown is left out.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus::page_facts {

// What the engine told about the certificate of an https page. "" and 0 mean unknown.
struct Certificate {
    std::string subject, issuer;  // distinguished names, e.g. "CN=example.org,O=Example,C=US"
    int64_t valid_until = 0;      // unix seconds
    bool problems = false;
};

namespace detail {

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline bool starts(const std::string& s, const char* prefix) {
    size_t i = 0;
    for (; prefix[i]; ++i)
        if (i >= s.size() || lower(s[i]) != prefix[i]) return false;
    return true;
}

inline int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = lower(c);
    return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}

}  // namespace detail

// The value of the first attribute `key` ("CN", "O") of a distinguished name, in any order of the attributes. Quoted
// values, "\," and "\2C" escapes are resolved and control characters are dropped. "" when the part is missing.
inline std::string name_part(const std::string& dn, const std::string& key) {
    size_t i = 0;
    const size_t n = dn.size();
    while (i < n) {
        std::string name;
        while (i < n && dn[i] != '=' && dn[i] != ',' && dn[i] != ';' && dn[i] != '+') {
            if (dn[i] != ' ') name += detail::lower(dn[i]);
            ++i;
        }
        if (i >= n) break;
        if (dn[i] != '=') { ++i; continue; }
        ++i;
        while (i < n && dn[i] == ' ') ++i;
        std::string value;
        size_t keep = 0;  // length without the unescaped spaces at the end
        bool quoted = false;
        for (; i < n; ++i) {
            const char c = dn[i];
            if (c == '\\' && i + 1 < n) {
                const int a = detail::hex(dn[i + 1]), b = i + 2 < n ? detail::hex(dn[i + 2]) : -1;
                if (a >= 0 && b >= 0) { value += static_cast<char>(a * 16 + b); i += 2; }
                else { value += dn[i + 1]; ++i; }
                keep = value.size();
            } else if (c == '"') {
                quoted = !quoted;
                keep = value.size();
            } else if (!quoted && (c == ',' || c == ';' || c == '+')) {
                break;
            } else {
                value += c;
                if (quoted || c != ' ') keep = value.size();
            }
        }
        if (i < n) ++i;  // the separator
        value.resize(keep);
        std::string wanted;
        for (char c : key) wanted += detail::lower(c);
        if (name != wanted) continue;
        std::string out;
        for (char c : value)
            if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
        return out;
    }
    return std::string();
}

// A plain name ("Example, Inc.") as the CN of a distinguished name, for engines that give only the name; "" stays "".
inline std::string as_common_name(const std::string& name) {
    if (name.empty()) return std::string();
    std::string out = "CN=\"";
    for (char c : name) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

enum class PageKind { Https, HttpsProblem, Http, BuiltIn, File, Failed, Other };

inline PageKind kind_of(const std::string& url, bool failed, const Certificate& certificate) {
    if (failed) return PageKind::Failed;
    if (detail::starts(url, "https://")) return certificate.problems ? PageKind::HttpsProblem : PageKind::Https;
    if (detail::starts(url, "http://")) return PageKind::Http;
    if (detail::starts(url, "perow://")) return PageKind::BuiltIn;
    if (detail::starts(url, "file://")) return PageKind::File;
    return PageKind::Other;
}

inline bool is_website(PageKind k) { return k == PageKind::Https || k == PageKind::HttpsProblem || k == PageKind::Http; }

// "perow://market/x?y" -> "market"; "" for any other address.
inline std::string builtin_name(const std::string& url) {
    if (!detail::starts(url, "perow://")) return std::string();
    const size_t start = std::string("perow://").size();
    const size_t end = url.find_first_of("/?#", start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

// The address as it may be shown: without user name and password.
inline std::string shown_address(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    const size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#\\", start);
    if (end == std::string::npos) end = url.size();
    if (end <= start) return url;
    const size_t at = url.rfind('@', end - 1);
    if (at == std::string::npos || at < start) return url;
    return url.substr(0, start) + url.substr(at + 1);
}

// At most `limit` characters (UTF-8), with "…" where something was cut off.
inline std::string cut_text(const std::string& s, size_t limit) {
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (chars++ == limit) return s.substr(0, i) + "\xE2\x80\xA6";
    }
    return s;
}

// The UTC day of a unix time as "3 March 2027"; "" for 0 and for times outside the years 1970 to 9999.
inline std::string date_words(int64_t unix_time) {
    if (unix_time <= 0 || unix_time > 253402300799LL) return std::string();
    static const char* const kMonths[] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
    // Days since 1970-01-01 as a calendar date, counted in eras of 400 years that start on 1 March.
    const int64_t z = unix_time / 86400 + 719468;
    const int64_t era = z / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t day = doy - (153 * mp + 2) / 5 + 1;
    const int64_t month = mp < 10 ? mp + 3 : mp - 9;
    const int64_t year = yoe + era * 400 + (month <= 2 ? 1 : 0);
    return std::to_string(day) + " " + kMonths[month - 1] + " " + std::to_string(year);
}

// "Certificate for example.org, issued by Let's Encrypt, valid until 3 March 2027." with the unknown parts left out;
// "" when nothing is known. The issuer is named by its organisation, else by its common name.
inline std::string certificate_text(const Certificate& certificate) {
    const std::string subject = name_part(certificate.subject, "CN");
    std::string issuer = name_part(certificate.issuer, "O");
    if (issuer.empty()) issuer = name_part(certificate.issuer, "CN");
    const std::string until = date_words(certificate.valid_until);
    std::vector<std::string> parts;
    if (!subject.empty()) parts.push_back("for " + subject);
    if (!issuer.empty()) parts.push_back("issued by " + issuer);
    if (!until.empty()) parts.push_back("valid until " + until);
    if (parts.empty()) return std::string();
    std::string out = "Certificate ";
    for (size_t i = 0; i < parts.size(); ++i) out += (i ? ", " : "") + parts[i];
    return out + ".";
}

struct Connection {
    std::string pill_class, pill;  // "" for a kind without a pill
    std::string text;
    std::string certificate;       // the certificate sentence, https only; may be ""
};

// `host` is the site of a website; for a built-in page it is the page's name (builtin_name()).
inline Connection connection_text(PageKind kind, const std::string& host, const Certificate& certificate) {
    switch (kind) {
        case PageKind::Https:
            return {"pill ok", "Encrypted",
                    "The connection" + (host.empty() ? std::string() : " to " + host) +
                        " is encrypted. Others on the network cannot read or change what you send.",
                    certificate_text(certificate)};
        case PageKind::HttpsProblem:
            return {"pill danger", "Certificate problem", "The certificate of this site has problems. Do not enter passwords here.", ""};
        case PageKind::Http:
            return {"pill danger", "Not secure", "Others on the network can read and change what you send and receive here.", ""};
        case PageKind::BuiltIn: {
            std::string text = "This page is part of PEROW.";
            if (host != "market" && host != "forum") text += " Nothing is sent over the network to show it.";  // these two load data
            return {"pill", "Part of PEROW", text, ""};
        }
        case PageKind::File:
            return {"pill", "On this computer", "This file is on your computer.", ""};
        case PageKind::Failed:
            return {"pill", "Did not load", "This page did not load, so there is no connection to describe.", ""};
        case PageKind::Other:
            break;
    }
    return {"", "", "PEROW has no details about this kind of address.", ""};
}

inline std::string cookies_text(int n) {
    if (n <= 0) return "No cookies";
    return std::to_string(n) + (n == 1 ? " cookie" : " cookies");
}

inline std::string trackers_text(int n) {
    if (n <= 0) return "No tracker addresses seen in this window since it was opened";
    if (n == 1) return "1 tracker address seen in this window since it was opened";
    return std::to_string(n) + " tracker addresses seen in this window since it was opened, on all pages together";
}

// A choice sent by the Page info page counts only for the site the browser itself remembered when the page was opened,
// never for an isolated or Tor tab, and only for the kinds that page offers.
inline bool may_choose(const std::string& host, const std::string& target_host, bool private_tab, const std::string& kind) {
    if (private_tab || host.empty() || host != target_host) return false;
    for (const char* k : {"camera", "microphone", "location", "notifications", "popups", "autoplay", "zoom", "reader"})
        if (kind == k) return true;
    return false;
}

}  // namespace horeyeus::page_facts
