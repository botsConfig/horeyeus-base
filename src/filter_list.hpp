// Converts an Adblock Plus / EasyList subset into WebKit content-blocker JSON (WKContentRuleList / Safari format).
// Pure C++, no GTK, no regex engine: patterns are translated by hand.
//
// The url-filter regex stays inside what WebKit's URLFilterParser accepts: ASCII literals, '.', [...] and [^...],
// the quantifiers ? * +, '^' only as the first and '$' only as the last term, plain (...) groups. No alternation, no
// lookaround, no \d \w \s \b, no {n,m}. One bad rule makes WebKit reject the whole list, so anything doubtful is
// skipped instead of emitted.
//
// Supported
//   ||domain^   ||domain/path   |https://start   plain substrings   * wildcards   ^ separators   trailing |
//   options: third-party, ~third-party (3p, 1p, first-party), domain=a.com|~b.com, match-case, important (ignored),
//            script, image, stylesheet, xmlhttprequest (xhr), font, media, subdocument, popup
//   @@ exceptions (ignore-previous-rules, emitted after every block and hide rule)
//   ##selector (generic), a.com,b.com##selector and ~a.com##selector (if-domain / unless-domain)
// Skipped and counted: regex rules /.../, #@# #?# #$# #%#, ##+js, $csp $redirect $removeparam and every other
// option not listed above, negated resource types, selectors with extended (non-CSS) syntax, non-ASCII patterns or
// domains, mixed positive and negative domain lists (WebKit cannot combine if-domain with unless-domain), rules
// beyond the cap. Comments, the [Adblock ...] header and empty lines are ignored and not counted.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus {
namespace filter_list_detail {

inline std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n' || s[b] == '\f' || s[b] == '\v')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n' || s[e - 1] == '\f' ||
                     s[e - 1] == '\v'))
        --e;
    return s.substr(b, e - b);
}

inline bool starts_with(const std::string& s, const char* p) {
    size_t n = 0;
    while (p[n]) ++n;
    return s.size() >= n && s.compare(0, n, p) == 0;
}

inline bool contains(const std::string& s, const char* p) {
    return s.find(p) != std::string::npos;
}

inline bool valid_utf8(const std::string& s) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len;
        uint32_t cp;
        if (c < 0x80) {
            ++i;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            len = 2;
            cp = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
            cp = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
            cp = c & 0x07;
        } else {
            return false;
        }
        if (i + len > n) return false;
        for (size_t k = 1; k < len; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000)) return false;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += len;
    }
    return true;
}

// Appends s as a JSON string (with quotes). s must be valid UTF-8; control characters are escaped.
inline void json_string(std::string& out, const std::string& s) {
    static const char* hex = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20 || c == 0x7f) {
                    out += "\\u00";
                    out.push_back(hex[c >> 4]);
                    out.push_back(hex[c & 15]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

inline std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// A plain ASCII host name: labels of [a-z0-9_-] separated by single dots.
inline bool valid_domain(const std::string& d) {
    if (d.empty() || d.size() > 253) return false;
    bool label_empty = true;
    for (char c : d) {
        if (c == '.') {
            if (label_empty) return false;
            label_empty = true;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            label_empty = false;
        } else {
            return false;
        }
    }
    return !label_empty;
}

struct DomainSet {
    std::vector<std::string> include;  // WebKit if-domain entries ("*example.com")
    std::vector<std::string> exclude;  // WebKit unless-domain entries
};

// Parses "a.com|~b.com" (sep '|') or "a.com,~b.com" (sep ','). Returns false for anything WebKit cannot express:
// invalid or non-ASCII names, wildcards, a mix of included and excluded domains.
inline bool parse_domain_list(const std::string& list, char sep, DomainSet& out) {
    size_t start = 0;
    for (;;) {
        size_t p = list.find(sep, start);
        std::string e = trim(list.substr(start, p == std::string::npos ? std::string::npos : p - start));
        bool neg = false;
        if (!e.empty() && e[0] == '~') {
            neg = true;
            e = e.substr(1);
        }
        e = lower_ascii(e);
        if (!valid_domain(e)) return false;
        (neg ? out.exclude : out.include).push_back("*" + e);
        if (p == std::string::npos) break;
        start = p + 1;
    }
    if (!out.include.empty() && !out.exclude.empty()) return false;
    return !(out.include.empty() && out.exclude.empty());
}

inline void append_string_array(std::string& out, const char* key, const std::vector<std::string>& v) {
    out += ",\"";
    out += key;
    out += "\":[";
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out.push_back(',');
        json_string(out, v[i]);
    }
    out.push_back(']');
}

inline void append_domains(std::string& out, const DomainSet& d) {
    if (!d.include.empty()) append_string_array(out, "if-domain", d.include);
    if (!d.exclude.empty()) append_string_array(out, "unless-domain", d.exclude);
}

// ABP pattern -> WebKit url-filter. Returns false when the pattern cannot be expressed safely.
inline bool pattern_to_regex(std::string p, std::string& out) {
    bool anchor_domain = false, anchor_start = false, anchor_end = false;
    if (starts_with(p, "||")) {
        anchor_domain = true;
        p.erase(0, 2);
    } else if (!p.empty() && p[0] == '|') {
        anchor_start = true;
        p.erase(0, 1);
    }
    if (!p.empty() && p.back() == '|') {
        anchor_end = true;
        p.pop_back();
    }
    if (!anchor_domain && !anchor_start) {
        size_t k = 0;
        while (k < p.size() && p[k] == '*') ++k;
        p.erase(0, k);
    }
    if (!anchor_end) {
        while (!p.empty() && p.back() == '*') p.pop_back();
    }
    bool has_literal = false;
    for (char c : p)
        if (c != '*' && c != '^') has_literal = true;
    if (!has_literal) return false;

    std::string rx;
    if (anchor_domain) rx = "^[^:]+://+([^:/]+\\.)?";
    else if (anchor_start) rx = "^";
    bool last_star = false;
    for (char ch : p) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c <= 0x20 || c >= 0x7f) return false;  // spaces, controls, non-ASCII: WebKit rejects or ABP never means it
        if (ch == '*') {
            if (!last_star) rx += ".*";
            last_star = true;
            continue;
        }
        last_star = false;
        if (ch == '^') {
            rx += "[^a-zA-Z0-9_.%-]";
            continue;
        }
        switch (ch) {
            case '.': case '+': case '?': case '(': case ')': case '[': case ']': case '{': case '}':
            case '\\': case '$': case '|':
                rx.push_back('\\');
                rx.push_back(ch);
                break;
            default:
                rx.push_back(ch);
        }
    }
    if (anchor_end) rx += "$";
    out = std::move(rx);
    return true;
}

struct NetworkOptions {
    bool third = false, first = false, match_case = false;
    std::vector<std::string> types;  // WebKit resource-type names
    DomainSet domains;
    bool has_domain = false;
    bool ok = true;
};

inline void add_unique(std::vector<std::string>& v, const std::string& s) {
    for (const auto& x : v)
        if (x == s) return;
    v.push_back(s);
}

inline NetworkOptions parse_options(const std::string& opts) {
    NetworkOptions o;
    size_t start = 0;
    for (;;) {
        size_t p = opts.find(',', start);
        std::string raw = trim(opts.substr(start, p == std::string::npos ? std::string::npos : p - start));
        start = p == std::string::npos ? opts.size() : p + 1;
        bool last = p == std::string::npos;
        if (!raw.empty()) {
            bool neg = raw[0] == '~';
            std::string name = lower_ascii(neg ? raw.substr(1) : raw);
            if (starts_with(name, "domain=") && !neg) {
                o.has_domain = true;
                if (!parse_domain_list(name.substr(7), '|', o.domains)) o.ok = false;
            } else if (name == "third-party" || name == "3p") {
                (neg ? o.first : o.third) = true;
            } else if (name == "first-party" || name == "1p") {
                (neg ? o.third : o.first) = true;
            } else if (name == "match-case" && !neg) {
                o.match_case = true;
            } else if ((name == "important" || name == "collapse") && !neg) {
                // no effect on WebKit rules
            } else if (!neg) {
                if (name == "script") add_unique(o.types, "script");
                else if (name == "image") add_unique(o.types, "image");
                else if (name == "stylesheet") add_unique(o.types, "style-sheet");
                else if (name == "xmlhttprequest" || name == "xhr") add_unique(o.types, "raw");
                else if (name == "font") add_unique(o.types, "font");
                else if (name == "media") add_unique(o.types, "media");
                else if (name == "subdocument") add_unique(o.types, "document");
                else if (name == "popup") add_unique(o.types, "popup");
                else o.ok = false;
            } else {
                o.ok = false;  // negated resource types, ~match-case, ...
            }
        }
        if (last) break;
    }
    if (o.third && o.first) o.ok = false;
    return o;
}

// Builds the trigger/action JSON of one network rule; false if the rule is unsupported.
inline bool network_rule(const std::string& body, bool exception, std::string& out) {
    std::string pattern = body, opts;
    size_t d = body.rfind('$');
    if (d != std::string::npos) {
        pattern = body.substr(0, d);
        opts = body.substr(d + 1);
    }
    pattern = trim(pattern);
    if (pattern.size() >= 2 && pattern.front() == '/' && pattern.back() == '/') return false;  // regex rule
    NetworkOptions o = parse_options(opts);
    if (!o.ok) return false;
    std::string rx;
    if (!pattern_to_regex(pattern, rx)) return false;

    bool subdoc = false;
    for (const auto& t : o.types)
        if (t == "document") subdoc = true;

    out = "{\"trigger\":{\"url-filter\":";
    json_string(out, rx);
    if (o.match_case) out += ",\"url-filter-is-case-sensitive\":true";
    // WebKit has no sub-frame-only type: "document" also covers top-level navigation, so a subdocument rule is limited
    // to third-party loads unless the list says otherwise.
    if (o.third || (subdoc && !o.first)) out += ",\"load-type\":[\"third-party\"]";
    else if (o.first) out += ",\"load-type\":[\"first-party\"]";
    if (!o.types.empty()) append_string_array(out, "resource-type", o.types);
    if (o.has_domain) append_domains(out, o.domains);
    out += "},\"action\":{\"type\":";
    out += exception ? "\"ignore-previous-rules\"" : "\"block\"";
    out += "}}";
    return true;
}

// Rejects selectors that are not plain CSS (ABP/uBO extensions) or that could break the rule list.
inline bool selector_ok(const std::string& sel) {
    if (sel.empty() || sel.size() > 4096) return false;
    if (!valid_utf8(sel)) return false;
    for (unsigned char c : sel)
        if (c < 0x20 || c == 0x7f) return false;
    if (sel[0] == '^' || sel[0] == '+') return false;
    static const char* const bad[] = {":-abp-", ":has-text", ":contains(", ":xpath(", ":matches-", ":style(",
                                      ":remove(", ":upward(", ":nth-ancestor(", ":min-text-length(", ":watch-attr(",
                                      ":others(", ":if(", ":if-not(", ":-js-", "script:inject", "{", "}"};
    for (const char* b : bad)
        if (contains(sel, b)) return false;
    // balanced (), [] and quotes
    int paren = 0, bracket = 0;
    char quote = 0;
    for (size_t i = 0; i < sel.size(); ++i) {
        char c = sel[i];
        if (c == '\\') {
            ++i;
            continue;
        }
        if (quote) {
            if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') quote = c;
        else if (c == '(') ++paren;
        else if (c == ')') {
            if (--paren < 0) return false;
        } else if (c == '[') ++bracket;
        else if (c == ']') {
            if (--bracket < 0) return false;
        }
    }
    return paren == 0 && bracket == 0 && quote == 0;
}

enum class CosmeticKind { None, Hide, Unsupported };

// Detects "domains##selector" and its variants. On Hide, fills domains_text and selector.
inline CosmeticKind classify_cosmetic(const std::string& line, std::string& domains_text, std::string& selector) {
    size_t p = line.find('#');
    if (p == std::string::npos) return CosmeticKind::None;
    size_t q = p + 1;
    while (q < line.size() && (line[q] == '@' || line[q] == '?' || line[q] == '$' || line[q] == '%')) ++q;
    if (q >= line.size() || line[q] != '#') return CosmeticKind::None;
    for (size_t i = 0; i < p; ++i) {
        char c = line[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                  c == ',' || c == '~' || c == '*' || c == '_' || c == '-';
        if (!ok) return CosmeticKind::None;  // a '#' inside a URL pattern
    }
    if (q != p + 1) return CosmeticKind::Unsupported;
    domains_text = line.substr(0, p);
    selector = trim(line.substr(q + 1));
    return CosmeticKind::Hide;
}

inline bool hide_rule(const std::string& domains_text, const std::string& selector, std::string& out) {
    if (!selector_ok(selector)) return false;
    DomainSet ds;
    if (!domains_text.empty() && domains_text != "*" && !parse_domain_list(domains_text, ',', ds)) return false;
    out = "{\"trigger\":{\"url-filter\":\".*\"";
    append_domains(out, ds);
    out += "},\"action\":{\"type\":\"css-display-none\",\"selector\":";
    json_string(out, selector);
    out += "}}";
    return true;
}

}  // namespace filter_list_detail

// Converts ABP text to a WebKit content-blocker JSON array. At most max_rules rules are emitted (exceptions are kept
// first, then block rules, then hide rules). *skipped counts unsupported or over-cap rules (not comments or blanks).
inline std::string abp_to_content_rules_json(const std::string& abp_text, size_t max_rules = 50000,
                                             size_t* skipped = nullptr) {
    using namespace filter_list_detail;
    std::vector<std::string> blocks, hides, exceptions;
    size_t skip = 0;

    size_t start = 0;
    while (start <= abp_text.size()) {
        size_t nl = abp_text.find('\n', start);
        std::string line =
            trim(abp_text.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        start = nl == std::string::npos ? abp_text.size() + 1 : nl + 1;
        if (line.empty() || line[0] == '!' || line[0] == '[') continue;

        std::string domains_text, selector, rule;
        CosmeticKind kind = classify_cosmetic(line, domains_text, selector);
        if (kind == CosmeticKind::Hide) {
            if (hide_rule(domains_text, selector, rule)) hides.push_back(std::move(rule));
            else ++skip;
            continue;
        }
        if (kind == CosmeticKind::Unsupported) {
            ++skip;
            continue;
        }
        bool exception = starts_with(line, "@@");
        if (network_rule(exception ? line.substr(2) : line, exception, rule))
            (exception ? exceptions : blocks).push_back(std::move(rule));
        else
            ++skip;
    }

    size_t n_exc = exceptions.size() < max_rules ? exceptions.size() : max_rules;
    size_t room = max_rules - n_exc;
    size_t n_blk = blocks.size() < room ? blocks.size() : room;
    room -= n_blk;
    size_t n_hide = hides.size() < room ? hides.size() : room;
    skip += (exceptions.size() - n_exc) + (blocks.size() - n_blk) + (hides.size() - n_hide);
    if (skipped) *skipped = skip;

    std::string out = "[";
    bool first = true;
    auto emit = [&](const std::vector<std::string>& v, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            if (!first) out.push_back(',');
            first = false;
            out += v[i];
        }
    };
    // WebKit applies ignore-previous-rules only to rules before it, so exceptions go last.
    emit(blocks, n_blk);
    emit(hides, n_hide);
    emit(exceptions, n_exc);
    out.push_back(']');
    return out;
}

// Number of top-level rule objects in a JSON array (string-aware); 0 for anything that is not an array.
inline size_t count_rules(const std::string& json) {
    size_t i = 0, n = json.size();
    while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' || json[i] == '\n')) ++i;
    if (i >= n || json[i] != '[') return 0;
    size_t depth = 0, count = 0;
    bool in_string = false;
    for (; i < n; ++i) {
        char c = json[i];
        if (in_string) {
            if (c == '\\') ++i;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') in_string = true;
        else if (c == '{' || c == '[') {
            if (c == '{' && depth == 1) ++count;
            ++depth;
        } else if (c == '}' || c == ']') {
            if (depth == 0) break;
            --depth;
            if (depth == 0) break;
        }
    }
    return count;
}

}  // namespace horeyeus
