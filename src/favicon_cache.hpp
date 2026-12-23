#pragma once
// Small on-disk cache of site icons for bookmarked sites only: one PNG per host under <data root>/bookmark-icons/.
// Pure C++ and std::filesystem, no GTK, so the rules (host names, file names, size cap, pruning) are unit-tested.
// Privacy: callers store an icon only for a host that has a bookmark, never for plain browsing history. The background
// fetcher (favicon_fetch.hpp) contacts only sites the user bookmarked, never in Tor mode and never for hosts with a
// "tor" or "iso" site rule; the rules for that and the HTML parsing it needs are the pure functions at the end of this file.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace horeyeus::favicon_cache {

constexpr std::uintmax_t kMaxIconBytes = 256 * 1024;  // bigger files are not icons: reject them
constexpr int kRefreshDays = 7;                       // a saved icon is refetched after this long

// Only plain host names ever reach a file name or a URL: lower-case letters, digits, '.' and '-'.
inline bool valid_host(const std::string& host) {
    if (host.empty() || host.size() > 253) return false;
    for (char c : host) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Lower-case host of an http(s) address without "www."; "" for anything else (other schemes, IP v6, bad names).
inline std::string host_of(const std::string& url) {
    size_t i = 0;
    if (url.compare(0, 8, "https://") == 0) i = 8;
    else if (url.compare(0, 7, "http://") == 0) i = 7;
    else return "";
    size_t end = url.find_first_of("/?#", i);
    if (end == std::string::npos) end = url.size();
    std::string auth = url.substr(i, end - i);
    const size_t at = auth.rfind('@');
    if (at != std::string::npos) auth.erase(0, at + 1);
    const size_t colon = auth.find(':');
    if (colon != std::string::npos) auth.erase(colon);
    std::string host;
    host.reserve(auth.size());
    for (char c : auth) host.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
    while (!host.empty() && host.back() == '.') host.pop_back();
    if (host.compare(0, 4, "www.") == 0) host.erase(0, 4);
    return valid_host(host) ? host : "";
}

// FNV-1a 64 bit of the host as 16 hex digits: the file name, so no host text is ever part of a path.
inline std::string hash_name(const std::string& host) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : host) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    static const char* digits = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<size_t>(i)] = digits[h & 0xF];
        h >>= 4;
    }
    return out;
}

inline std::filesystem::path dir_of(const std::filesystem::path& root) { return root / "bookmark-icons"; }

// "" when the host is not a valid name.
inline std::filesystem::path path_for(const std::filesystem::path& root, const std::string& host) {
    if (!valid_host(host)) return {};
    return dir_of(root) / (hash_name(host) + ".png");
}

inline bool has(const std::filesystem::path& root, const std::string& host) {
    const auto p = path_for(root, host);
    if (p.empty()) return false;
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    return !ec && size > 0 && size <= kMaxIconBytes;
}

// True when the icon exists and was written less than `days` days ago (no need to write it again).
inline bool fresh(const std::filesystem::path& root, const std::string& host, int days = kRefreshDays) {
    if (!has(root, host)) return false;
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(path_for(root, host), ec);
    if (ec) return false;
    return std::filesystem::file_time_type::clock::now() - written < std::chrono::hours(24 * days);
}

inline bool remove(const std::filesystem::path& root, const std::string& host) {
    const auto p = path_for(root, host);
    if (p.empty()) return false;
    std::error_code ec;
    return std::filesystem::remove(p, ec) && !ec;
}

// Where a writer puts the new PNG first; commit() then moves it over the real file.
inline std::filesystem::path temp_path_for(const std::filesystem::path& root, const std::string& host) {
    auto p = path_for(root, host);
    if (!p.empty()) p += ".tmp";
    return p;
}

// Moves the finished temp file into place when it is a sane size; otherwise deletes it. Returns true when stored.
inline bool commit(const std::filesystem::path& root, const std::string& host) {
    const auto tmp = temp_path_for(root, host);
    if (tmp.empty()) return false;
    std::error_code ec;
    const auto size = std::filesystem::file_size(tmp, ec);
    if (ec || size == 0 || size > kMaxIconBytes) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    std::filesystem::rename(tmp, path_for(root, host), ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

// The PNG bytes, or false when there is no (usable) icon.
inline bool read(const std::filesystem::path& root, const std::string& host, std::string& out) {
    if (!has(root, host)) return false;
    std::ifstream in(path_for(root, host), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty() && out.size() <= kMaxIconBytes;
}

// Deletes every icon (and leftover temp file) whose host is not in `keep`. Returns how many files went.
inline size_t prune(const std::filesystem::path& root, const std::set<std::string>& keep) {
    std::set<std::string> keep_names;
    for (const auto& h : keep)
        if (valid_host(h)) keep_names.insert(hash_name(h) + ".png");
    std::error_code ec;
    size_t removed = 0;
    for (std::filesystem::directory_iterator it(dir_of(root), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const bool is_icon = name.size() == 20 && name.compare(16, 4, ".png") == 0;
        const bool is_tmp = name.size() == 24 && name.compare(16, 8, ".png.tmp") == 0;
        if (!is_icon && !is_tmp) continue;  // never touch files that are not ours
        if (is_icon && keep_names.count(name)) continue;
        std::error_code rm_ec;
        if (std::filesystem::remove(it->path(), rm_ec)) ++removed;
    }
    return removed;
}

// ==================== BACKGROUND FETCH: RULES AND PARSING (pure, unit-tested) ====================

constexpr int kFailRetryDays = 7;        // a host whose fetch failed is not tried again for this long
constexpr int kMaxFailureEntries = 500;  // failed.tsv never grows past this
constexpr int kMaxFetchSide = 2048;      // a downloaded image wider or taller than this is not an icon

// The host to fetch an icon for, or "" when it must not be contacted: not an http(s) bookmark, whole-browser Tor on,
// a site rule of "tor" or "iso" (the user wants that site kept away from direct requests), an IP address, a name
// without a dot, or a local/private name. `site_mode` is the rule for the host ("" = none).
inline std::string fetch_host(const std::string& bookmark_url, bool tor_whole_browser, const std::string& site_mode) {
    if (tor_whole_browser || site_mode == "tor" || site_mode == "iso") return "";
    const std::string host = host_of(bookmark_url);
    if (host.empty() || host == "localhost" || host.find('.') == std::string::npos) return "";
    if (host.front() == '.' || host.front() == '-' || host.find("..") != std::string::npos) return "";
    // The top-level label of a real name has a letter; "10.0.0.1" and "0x7f.1" do not qualify.
    const std::string tld = host.substr(host.rfind('.') + 1);
    if (tld.empty() || std::none_of(tld.begin(), tld.end(), [](char c) { return c >= 'a' && c <= 'z'; })) return "";
    if (tld.rfind("xn--", 0) != 0 && !std::all_of(tld.begin(), tld.end(), [](char c) { return c >= 'a' && c <= 'z'; })) return "";
    for (const char* bad : {".local", ".localhost", ".internal", ".lan", ".home", ".corp", ".intranet", ".localdomain"}) {
        const std::string b = bad;
        if (host.size() > b.size() && host.compare(host.size() - b.size(), b.size(), b) == 0) return "";
    }
    return host;
}

namespace detail {

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
inline bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
inline std::string lower_str(std::string s) {
    for (char& c : s) c = lower(c);
    return s;
}
inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && is_space(s[a])) ++a;
    while (b > a && is_space(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// The few character references that show up inside a href ("&amp;" above all).
inline std::string unescape_attr(const std::string& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '&') { out += v[i]; continue; }
        const size_t semi = v.find(';', i);
        if (semi == std::string::npos || semi - i > 8) { out += v[i]; continue; }
        const std::string ent = v.substr(i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "quot") out += '"';
        else if (ent == "apos" || ent == "#39" || ent == "#x27") out += '\'';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else { out += v[i]; continue; }
        i = semi;
    }
    return out;
}

// Case-insensitive find of an ASCII needle (already lower-case).
inline size_t ifind(const std::string& hay, const char* needle, size_t from) {
    const size_t n = std::char_traits<char>::length(needle);
    if (n == 0 || hay.size() < n) return std::string::npos;
    for (size_t i = from; i + n <= hay.size(); ++i) {
        size_t k = 0;
        while (k < n && lower(hay[i + k]) == needle[k]) ++k;
        if (k == n) return i;
    }
    return std::string::npos;
}

// Reads the attributes of one tag starting right after "<link". Names are lower-cased. Returns the position after the
// closing '>', or npos when the tag never ends (then nothing from it is used).
inline size_t read_attrs(const std::string& h, size_t i, std::map<std::string, std::string>& attrs) {
    while (i < h.size()) {
        while (i < h.size() && (is_space(h[i]) || h[i] == '/')) ++i;
        if (i >= h.size()) return std::string::npos;
        if (h[i] == '>') return i + 1;
        const size_t ns = i;
        while (i < h.size() && !is_space(h[i]) && h[i] != '=' && h[i] != '>' && h[i] != '/') ++i;
        std::string name = lower_str(h.substr(ns, i - ns));
        while (i < h.size() && is_space(h[i])) ++i;
        std::string value;
        if (i < h.size() && h[i] == '=') {
            ++i;
            while (i < h.size() && is_space(h[i])) ++i;
            if (i < h.size() && (h[i] == '"' || h[i] == '\'')) {
                const char q = h[i++];
                const size_t e = h.find(q, i);
                if (e == std::string::npos) return std::string::npos;
                value = h.substr(i, e - i);
                i = e + 1;
            } else {
                const size_t vs = i;
                while (i < h.size() && !is_space(h[i]) && h[i] != '>') ++i;
                value = h.substr(vs, i - vs);
            }
        }
        if (!name.empty() && !attrs.count(name)) attrs[name] = unescape_attr(value);
    }
    return std::string::npos;
}

// Largest side named in a sizes="16x16 32x32" list; 0 for "any" or nothing usable.
inline int declared_size(const std::string& sizes) {
    int best = 0;
    std::istringstream in(lower_str(sizes));
    std::string tok;
    while (in >> tok) {
        const size_t x = tok.find('x');
        if (x == std::string::npos || x == 0 || x + 1 >= tok.size() || tok.size() > 11) continue;
        const bool digits = std::all_of(tok.begin(), tok.end(), [](char c) { return (c >= '0' && c <= '9') || c == 'x'; });
        if (!digits || tok.find('x', x + 1) != std::string::npos) continue;
        const int w = std::atoi(tok.substr(0, x).c_str()), hgt = std::atoi(tok.substr(x + 1).c_str());
        best = std::max(best, std::max(w, hgt));
    }
    return best;
}

inline bool url_chars_ok(const std::string& u) {
    if (u.empty() || u.size() > 2048) return false;
    for (unsigned char c : u)
        if (c <= 0x20 || c >= 0x7f || c == '"' || c == '\'' || c == '\\' || c == '`' || c == '<' || c == '>' || c == ';') return false;
    return true;
}

// Removes "." and ".." segments from a path that starts with '/'; a trailing "/", "." or ".." keeps a trailing '/'.
inline std::string collapse_dots(const std::string& path) {
    std::vector<std::string> parts;
    std::string last;
    size_t i = 0;
    while (i <= path.size()) {
        const size_t e = path.find('/', i);
        last = path.substr(i, e == std::string::npos ? std::string::npos : e - i);
        if (last == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (last != "." && !last.empty()) parts.push_back(last);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    std::string out;
    for (const auto& p : parts) out += "/" + p;
    if (out.empty() || last.empty() || last == "." || last == "..") out += "/";
    return out;
}

}  // namespace detail

// An absolute https address for `ref` (as found in a href) relative to the https page `base`; "" for anything else:
// data:, http:, javascript:, a non-443 port, user names, odd characters. Fragments are dropped.
inline std::string resolve_url(const std::string& base, const std::string& ref_in) {
    using namespace detail;
    const std::string ref = trim(ref_in);
    if (!url_chars_ok(ref) || !url_chars_ok(base) || base.compare(0, 8, "https://") != 0) return "";
    const size_t bend = base.find_first_of("/?#", 8);
    const std::string origin = base.substr(0, bend == std::string::npos ? base.size() : bend);
    std::string base_path = bend == std::string::npos ? "/" : base.substr(bend);
    base_path = base_path.substr(0, base_path.find_first_of("?#"));
    if (base_path.empty() || base_path[0] != '/') base_path = "/" + base_path;

    std::string abs;
    const std::string low = lower_str(ref.substr(0, 8));
    if (ref.compare(0, 2, "//") == 0) abs = "https:" + ref;
    else if (low == "https://") abs = ref;
    else if (ref[0] == '#') return "";
    else if (ref[0] == '/') abs = origin + ref;
    else if (ref[0] == '?') abs = origin + base_path + ref;
    else {
        const size_t colon = ref.find(':'), slash = ref.find_first_of("/?#");
        if (colon != std::string::npos && (slash == std::string::npos || colon < slash)) return "";  // data:, http:, mailto: ...
        abs = origin + base_path.substr(0, base_path.rfind('/') + 1) + ref;
    }
    if (const size_t frag = abs.find('#'); frag != std::string::npos) abs.erase(frag);
    if (lower_str(abs.substr(0, 8)) == "https://") abs.replace(0, 8, "https://");
    const size_t aend = abs.find_first_of("/?", 8);
    std::string auth = abs.substr(8, aend == std::string::npos ? std::string::npos : aend - 8);
    std::string rest = aend == std::string::npos ? "/" : abs.substr(aend);
    if (auth.empty() || auth.find('@') != std::string::npos || auth.find('[') != std::string::npos) return "";
    if (const size_t colon = auth.find(':'); colon != std::string::npos) {
        if (auth.substr(colon + 1) != "443") return "";
        auth.erase(colon);
    }
    auth = lower_str(auth);
    while (!auth.empty() && auth.back() == '.') auth.pop_back();
    if (!valid_host(auth)) return "";
    if (rest[0] == '?') rest = "/" + rest;
    const size_t q = rest.find('?');
    const std::string path = collapse_dots(rest.substr(0, q));
    const std::string out = "https://" + auth + path + (q == std::string::npos ? "" : rest.substr(q));
    return url_chars_ok(out) ? out : "";
}

// Icon <link> candidates of an HTML page, best first, as absolute https addresses (at most 4). rel may be icon,
// "shortcut icon", apple-touch-icon(-precomposed). SVG, data: and non-https addresses are dropped. Order: the
// largest declared size up to 192 px first, then icons without a declared size (an apple-touch-icon first, else page order), then bigger ones,
// smallest first. Only the part of the page before <body> is read.
inline std::vector<std::string> icon_candidates(const std::string& html, const std::string& base_url) {
    using namespace detail;
    struct Cand { std::string url; int group; int key; size_t order; };
    std::vector<Cand> found;
    const size_t body = ifind(html, "<body", 0);
    const std::string head = html.substr(0, body == std::string::npos ? html.size() : body);
    size_t pos = 0;
    while (pos < head.size()) {
        const size_t lt = head.find('<', pos);
        if (lt == std::string::npos) break;
        if (head.compare(lt, 4, "<!--") == 0) {
            const size_t e = head.find("-->", lt + 4);
            if (e == std::string::npos) break;
            pos = e + 3;
            continue;
        }
        const bool is_link = lt + 5 < head.size() && ifind(head.substr(lt, 5), "<link", 0) == 0 &&
                             (is_space(head[lt + 5]) || head[lt + 5] == '/');
        if (!is_link) { pos = lt + 1; continue; }
        std::map<std::string, std::string> attrs;
        const size_t after = read_attrs(head, lt + 5, attrs);
        if (after == std::string::npos) break;
        pos = after;
        bool icon_rel = false;
        bool apple = false;
        std::istringstream rel(lower_str(attrs["rel"]));
        for (std::string tok; rel >> tok;) {
            if (tok == "icon") icon_rel = true;
            if (tok == "apple-touch-icon" || tok == "apple-touch-icon-precomposed") icon_rel = apple = true;
        }
        if (!icon_rel) continue;
        const std::string href = trim(attrs["href"]);
        if (href.empty()) continue;
        std::string path = lower_str(href.substr(0, href.find_first_of("?#")));
        if (lower_str(attrs["type"]).find("svg") != std::string::npos || (path.size() >= 4 && path.compare(path.size() - 4, 4, ".svg") == 0)) continue;
        const std::string url = resolve_url(base_url, href);
        if (url.empty()) continue;
        const int size = declared_size(attrs["sizes"]);
        Cand c{url, 1, 0, found.size()};
        if (size >= 1 && size <= 192) { c.group = 0; c.key = -size; }
        else if (size > 192) { c.group = 2; c.key = size; }
        else if (apple) { c.key = -180; }  // apple-touch-icon without sizes is 180 px by convention
        found.push_back(c);
    }
    std::stable_sort(found.begin(), found.end(), [](const Cand& a, const Cand& b) {
        if (a.group != b.group) return a.group < b.group;
        return a.key < b.key;
    });
    std::vector<std::string> out;
    for (const auto& c : found) {
        if (std::find(out.begin(), out.end(), c.url) == out.end()) out.push_back(c.url);
        if (out.size() >= 4) break;
    }
    return out;
}

// Width and height named in the header of a PNG, GIF, ICO (largest entry) or JPEG, so an image that would need
// huge memory to decode is refused before it reaches GdkPixbuf. False for other formats or truncated files.
inline bool image_dims(const std::string& b, int& w, int& h) {
    auto u8 = [&](size_t i) { return i < b.size() ? static_cast<unsigned>(static_cast<unsigned char>(b[i])) : 0u; };
    w = h = 0;
    if (b.size() >= 24 && b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) {
        w = static_cast<int>((u8(16) << 24 | u8(17) << 16 | u8(18) << 8 | u8(19)) & 0x7fffffff);
        h = static_cast<int>((u8(20) << 24 | u8(21) << 16 | u8(22) << 8 | u8(23)) & 0x7fffffff);
    } else if (b.size() >= 10 && (b.compare(0, 6, "GIF87a") == 0 || b.compare(0, 6, "GIF89a") == 0)) {
        w = static_cast<int>(u8(6) | u8(7) << 8);
        h = static_cast<int>(u8(8) | u8(9) << 8);
    } else if (b.size() >= 22 && u8(0) == 0 && u8(1) == 0 && u8(2) == 1 && u8(3) == 0) {
        const unsigned n = u8(4) | u8(5) << 8;
        if (n == 0 || n > 64 || b.size() < 6 + 16u * n) return false;
        for (unsigned i = 0; i < n; ++i) {
            const int ew = u8(6 + 16 * i) ? static_cast<int>(u8(6 + 16 * i)) : 256, eh = u8(7 + 16 * i) ? static_cast<int>(u8(7 + 16 * i)) : 256;
            if (ew * eh > w * h) { w = ew; h = eh; }
        }
    } else if (b.size() >= 4 && u8(0) == 0xFF && u8(1) == 0xD8) {
        size_t i = 2;
        while (i + 9 < b.size()) {
            if (u8(i) != 0xFF) { ++i; continue; }
            const unsigned m = u8(i + 1);
            if (m == 0xFF) { ++i; continue; }
            if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
            const size_t len = u8(i + 2) << 8 | u8(i + 3);
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                h = static_cast<int>(u8(i + 5) << 8 | u8(i + 6));
                w = static_cast<int>(u8(i + 7) << 8 | u8(i + 8));
                break;
            }
            if (len < 2) return false;
            i += 2 + len;
        }
    } else {
        return false;
    }
    return w > 0 && h > 0 && w <= kMaxFetchSide && h <= kMaxFetchSide;
}

// ----- failed.tsv: one "host<TAB>unix time" line per host whose fetch failed (next to the icons) -----
using Failures = std::map<std::string, long long>;

inline std::filesystem::path failures_path(const std::filesystem::path& root) { return dir_of(root) / "failed.tsv"; }

inline Failures read_failures(const std::filesystem::path& root) {
    Failures out;
    std::ifstream in(failures_path(root));
    std::string line;
    while (std::getline(in, line) && out.size() < static_cast<size_t>(kMaxFailureEntries) * 2) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string host = line.substr(0, tab), num = line.substr(tab + 1);
        if (!valid_host(host) || num.empty() || num.size() > 12 || !std::all_of(num.begin(), num.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
        out[host] = std::atoll(num.c_str());
    }
    return out;
}

// True while the last failure is younger than `days` (a time in the future counts as expired: the clock was changed).
inline bool recently_failed(const Failures& f, const std::string& host, long long now, int days = kFailRetryDays) {
    const auto it = f.find(host);
    if (it == f.end()) return false;
    const long long age = now - it->second;
    return age >= 0 && age < static_cast<long long>(days) * 86400;
}

inline bool write_failures(const std::filesystem::path& root, const Failures& f_in) {
    Failures f;
    for (const auto& kv : f_in)
        if (valid_host(kv.first)) f.insert(kv);
    while (f.size() > static_cast<size_t>(kMaxFailureEntries)) {  // drop the oldest
        auto oldest = f.begin();
        for (auto it = f.begin(); it != f.end(); ++it)
            if (it->second < oldest->second) oldest = it;
        f.erase(oldest);
    }
    std::error_code ec;
    std::filesystem::create_directories(dir_of(root), ec);
    const auto tmp = failures_path(root).string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        for (const auto& kv : f) out << kv.first << '\t' << kv.second << '\n';
        if (!out) { std::filesystem::remove(tmp, ec); return false; }
    }
    std::filesystem::rename(tmp, failures_path(root), ec);
    if (ec) { std::filesystem::remove(tmp, ec); return false; }
    return true;
}

// Remembers that `host` failed at `now`; entries older than the retry time are dropped on the way.
inline bool note_failure(const std::filesystem::path& root, const std::string& host, long long now) {
    if (!valid_host(host)) return false;
    Failures f = read_failures(root);
    for (auto it = f.begin(); it != f.end();) {
        if (!recently_failed(f, it->first, now)) it = f.erase(it);
        else ++it;
    }
    f[host] = now;
    return write_failures(root, f);
}

inline void clear_failure(const std::filesystem::path& root, const std::string& host) {
    Failures f = read_failures(root);
    if (f.erase(host)) write_failures(root, f);
}

}  // namespace horeyeus::favicon_cache
