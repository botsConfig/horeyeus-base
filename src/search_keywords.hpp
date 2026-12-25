// Search keywords for the address bar: type "w rust lang" to search Wikipedia directly.
// Pure C++, header-only, no GTK. The address bar wiring calls expand_keyword / keyword_hint.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

struct SearchKeyword {
    std::string key, name, url_template;  // url_template contains %s where the percent-encoded query goes
};

inline std::vector<SearchKeyword> default_keywords() {
    return {
        {"w", "Wikipedia", "https://en.wikipedia.org/w/index.php?search=%s"},
        {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q=%s"},
        {"b", "Brave Search", "https://search.brave.com/search?q=%s"},
        {"sp", "Startpage", "https://www.startpage.com/do/search?query=%s"},
        {"gh", "GitHub search", "https://github.com/search?q=%s"},
        {"yt", "YouTube search", "https://www.youtube.com/results?search_query=%s"},
    };
}

namespace search_keywords_detail {

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline std::string lower_str(std::string s) {
    for (char& c : s) c = lower(c);
    return s;
}

inline bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

inline std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && is_space(s[b])) ++b;
    while (e > b && is_space(s[e - 1])) --e;
    return s.substr(b, e - b);
}

// True if the text starts with "scheme:" (letter, then letters/digits/+.-, then a colon).
inline bool starts_with_scheme(const std::string& s) {
    if (s.empty() || !((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z'))) return false;
    for (size_t i = 1; i < s.size(); ++i) {
        char c = s[i];
        if (c == ':') return true;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' ||
                  c == '.' || c == '-';
        if (!ok) return false;
    }
    return false;
}

// Percent-encodes every byte except RFC 3986 unreserved characters. Bytes of UTF-8 text are encoded byte by byte,
// space becomes %20.
inline std::string encode_query(const std::string& q) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (char ch : q) {
        unsigned char c = static_cast<unsigned char>(ch);
        bool unreserved = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                          c == '.' || c == '_' || c == '~';
        if (unreserved) {
            out += ch;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// Splits typed text into keyword and query. The query has surrounding space removed and inner runs of white space
// collapsed to one space. Returns false when there is no query.
inline bool split_typed(const std::string& typed, std::string& key, std::string& query) {
    std::string t = trim(typed);
    if (t.empty() || starts_with_scheme(t)) return false;
    size_t sp = 0;
    while (sp < t.size() && !is_space(t[sp])) ++sp;
    if (sp >= t.size()) return false;  // a lone keyword
    key = t.substr(0, sp);
    std::string rest = trim(t.substr(sp));
    if (rest.empty()) return false;
    query.clear();
    bool pending_space = false;
    for (char c : rest) {
        if (is_space(c)) {
            pending_space = true;
            continue;
        }
        if (pending_space) query += ' ';
        pending_space = false;
        query += c;
    }
    return !query.empty();
}

// The last entry with a matching key wins, so a user entry placed after the defaults overrides a default.
inline const SearchKeyword* find_keyword(const std::vector<SearchKeyword>& list, const std::string& key) {
    std::string k = lower_str(key);
    for (size_t i = list.size(); i-- > 0;)
        if (lower_str(list[i].key) == k) return &list[i];
    return nullptr;
}

inline std::string replace_all_s(const std::string& tmpl, const std::string& value) {
    std::string out;
    size_t i = 0;
    while (i < tmpl.size()) {
        if (tmpl[i] == '%' && i + 1 < tmpl.size() && tmpl[i + 1] == 's') {
            out += value;
            i += 2;
        } else {
            out += tmpl[i++];
        }
    }
    return out;
}

inline bool has_s(const std::string& tmpl) {
    for (size_t i = 0; i + 1 < tmpl.size(); ++i)
        if (tmpl[i] == '%' && tmpl[i + 1] == 's') return true;
    return false;
}

inline bool is_http_url(const std::string& u) {
    auto starts = [&](const char* p) {
        size_t n = 0;
        while (p[n]) ++n;
        if (u.size() <= n) return false;
        for (size_t i = 0; i < n; ++i)
            if (lower(u[i]) != p[i]) return false;
        return true;
    };
    return starts("http://") || starts("https://");
}

// One line, no raw separators: '%', '|', ';', '#', white space, control bytes and 0x7F are percent encoded.
inline std::string field_escape(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (char ch : s) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c <= 0x20 || c == 0x7F || c == '%' || c == '|' || c == ';' || c == '#') {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += ch;
        }
    }
    return out;
}

inline int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

inline std::string field_unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            out += static_cast<char>(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

}  // namespace search_keywords_detail

namespace search_keywords_detail {

// Parameter names that must never end up in a stored template.
inline bool sensitive_name(const std::string& name) {
    std::string n = lower_str(name);
    for (const char* bad : {"password", "passwd", "pwd", "token", "csrf", "auth", "session", "key"})
        if (n.find(bad) != std::string::npos) return true;
    return false;
}

// For the search field itself only credential-like names count: "keyword" or "author" are normal search fields.
inline bool credential_name(const std::string& name) {
    std::string n = lower_str(name);
    for (const char* bad : {"password", "passwd", "pwd", "token", "csrf"})
        if (n.find(bad) != std::string::npos) return true;
    return false;
}

// A literal "%s" in a kept part of the URL must not become a placeholder.
inline std::string defuse_placeholder(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 1 < s.size() && s[i + 1] == 's') {
            out += "%25";
        } else {
            out += s[i];
        }
    }
    return out;
}

inline std::string raw_param_name(const std::string& param) {
    size_t eq = param.find('=');
    return eq == std::string::npos ? param : param.substr(0, eq);
}

}  // namespace search_keywords_detail

// Builds a keyword from a GET search form (the "add as search engine" action of a page's search field).
//   action_url   the form's absolute action URL (http or https, no credentials in it)
//   method       the form's method; "" means GET; anything but GET gives nullopt
//   field_name   name of the search text field; its value becomes %s
//   other_fields the other fields of the form (hidden inputs, selects ...), kept with percent-encoded name and value
// The action's own query is kept, minus parameters named like the search field or like credentials. Other fields whose
// names look like credentials (password, passwd, pwd, token, csrf, auth, session, key) are dropped.
// The result has an empty key (the caller asks the user) and the host as its name.
inline std::optional<SearchKeyword> keyword_from_form(const std::string& action_url, const std::string& method,
                                                      const std::string& field_name,
                                                      const std::vector<std::pair<std::string, std::string>>& other_fields) {
    using namespace search_keywords_detail;
    std::string m = lower_str(trim(method));
    if (!m.empty() && m != "get") return std::nullopt;
    if (field_name.empty() || credential_name(field_name)) return std::nullopt;
    for (char c : field_name)
        if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;

    std::string url = trim(action_url);
    if (!is_http_url(url)) return std::nullopt;
    size_t hash = url.find('#');
    if (hash != std::string::npos) url.resize(hash);
    size_t scheme_end = url.find("://") + 3;
    size_t auth_end = url.find_first_of("/?", scheme_end);
    std::string authority = url.substr(scheme_end, auth_end == std::string::npos ? std::string::npos : auth_end - scheme_end);
    if (authority.empty() || authority.find('@') != std::string::npos) return std::nullopt;  // no credentials in a stored URL
    for (char c : authority)
        if (is_space(c) || static_cast<unsigned char>(c) < 0x20 || c == '%') return std::nullopt;

    std::string path_part, query;
    if (auth_end == std::string::npos) {
        path_part = "/";
    } else {
        size_t q = url.find('?', auth_end);
        path_part = url.substr(auth_end, q == std::string::npos ? std::string::npos : q - auth_end);
        if (q != std::string::npos) query = url.substr(q + 1);
        if (path_part.empty()) path_part = "/";
    }

    // Keep the action's own parameters, except the search field and anything credential-like.
    std::string kept;
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        std::string param = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        pos = amp == std::string::npos ? query.size() + 1 : amp + 1;
        if (param.empty()) continue;
        std::string pname = raw_param_name(param);
        if (pname == field_name || encode_query(field_name) == pname || sensitive_name(pname)) continue;
        if (!kept.empty()) kept += '&';
        kept += defuse_placeholder(param);
    }
    for (const auto& f : other_fields) {
        if (f.first.empty() || f.first == field_name || sensitive_name(f.first)) continue;
        bool ctl = false;
        for (char c : f.first) if (static_cast<unsigned char>(c) < 0x20) ctl = true;
        if (ctl) continue;
        if (!kept.empty()) kept += '&';
        kept += encode_query(f.first) + "=" + encode_query(f.second);
    }
    if (!kept.empty()) kept += '&';
    kept += encode_query(field_name) + "=%s";

    SearchKeyword kw;
    kw.url_template = url.substr(0, scheme_end) + authority + defuse_placeholder(path_part) + "?" + kept;
    // Name: the host, lowercase, without port and a leading "www.".
    std::string host = lower_str(authority);
    if (!host.empty() && host[0] == '[') {
        size_t close = host.find(']');
        if (close != std::string::npos) host = host.substr(0, close + 1);
    } else {
        size_t colon = host.find(':');
        if (colon != std::string::npos) host = host.substr(0, colon);
    }
    if (host.compare(0, 4, "www.") == 0 && host.size() > 4) host = host.substr(4);
    kw.name = host;
    if (!is_http_url(kw.url_template) || !has_s(kw.url_template)) return std::nullopt;
    return kw;
}

// "w rust lang" -> the Wikipedia search URL. nullopt for a lone keyword, an unknown keyword, or text that starts
// with a URL scheme. Keys match case-insensitively; when a key appears twice in the list the last entry wins.
inline std::optional<std::string> expand_keyword(const std::vector<SearchKeyword>& list, const std::string& typed) {
    using namespace search_keywords_detail;
    std::string key, query;
    if (!split_typed(typed, key, query)) return std::nullopt;
    const SearchKeyword* kw = find_keyword(list, key);
    if (!kw || !has_s(kw->url_template)) return std::nullopt;
    return replace_all_s(kw->url_template, encode_query(query));
}

// Text for the suggestion row: "Search Wikipedia for rust lang". nullopt whenever expand_keyword is nullopt.
inline std::optional<std::string> keyword_hint(const std::vector<SearchKeyword>& list, const std::string& typed) {
    using namespace search_keywords_detail;
    std::string key, query;
    if (!split_typed(typed, key, query)) return std::nullopt;
    const SearchKeyword* kw = find_keyword(list, key);
    if (!kw || !has_s(kw->url_template)) return std::nullopt;
    return "Search " + (kw->name.empty() ? kw->key : kw->name) + " for " + query;
}

// One line safe for a config.ini value: entries joined with ';', fields with '|', every separator, space and control
// byte percent encoded.
inline std::string serialize_keywords(const std::vector<SearchKeyword>& list) {
    using namespace search_keywords_detail;
    std::string out;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i) out += ';';
        out += field_escape(list[i].key) + '|' + field_escape(list[i].name) + '|' + field_escape(list[i].url_template);
    }
    return out;
}

// Empty (or blank) text gives the defaults. Entries with an empty key, a key containing spaces, or a template
// without %s or not http(s) are dropped. A repeated key keeps only the last entry, in the position of the first.
inline std::vector<SearchKeyword> parse_keywords(const std::string& text) {
    using namespace search_keywords_detail;
    if (trim(text).empty()) return default_keywords();
    std::vector<SearchKeyword> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t semi = text.find(';', pos);
        std::string entry = text.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
        pos = semi == std::string::npos ? text.size() + 1 : semi + 1;
        size_t p1 = entry.find('|');
        if (p1 == std::string::npos) continue;
        size_t p2 = entry.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        if (entry.find('|', p2 + 1) != std::string::npos) continue;
        SearchKeyword kw;
        kw.key = field_unescape(entry.substr(0, p1));
        kw.name = trim(field_unescape(entry.substr(p1 + 1, p2 - p1 - 1)));
        kw.url_template = trim(field_unescape(entry.substr(p2 + 1)));
        if (kw.key.empty() || !is_http_url(kw.url_template) || !has_s(kw.url_template)) continue;
        bool bad_key = false;
        for (char c : kw.key)
            if (is_space(c) || static_cast<unsigned char>(c) < 0x20) bad_key = true;
        if (bad_key) continue;
        if (kw.name.empty()) kw.name = kw.key;
        bool replaced = false;
        for (auto& e : out) {
            if (lower_str(e.key) == lower_str(kw.key)) {
                e = kw;
                replaced = true;
                break;
            }
        }
        if (!replaced) out.push_back(std::move(kw));
    }
    if (out.empty()) return default_keywords();  // nothing valid left: same as no setting
    return out;
}

}  // namespace horeyeus
