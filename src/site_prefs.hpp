// Per-site preferences (zoom, permissions, user agent) and the user-agent presets.
// Pure C++, header-only, no GTK. The browser UI hooks this in; this file only holds the data and its text formats.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <locale>
#include <sstream>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "platform.hpp"

namespace horeyeus {

enum class Perm { Ask, Allow, Block };

namespace site_prefs_detail {

inline constexpr std::array<const char*, 6> kKinds = {"camera",     "microphone", "location",
                                                      "notifications", "popups",  "autoplay"};

inline int kind_index(const std::string& kind) {
    for (size_t i = 0; i < kKinds.size(); ++i)
        if (kind == kKinds[i]) return static_cast<int>(i);
    return -1;
}

inline char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline std::string lower_str(std::string s) {
    for (char& c : s) c = lower(c);
    return s;
}

inline bool ieq_prefix(const std::string& s, const char* prefix) {
    size_t i = 0;
    for (; prefix[i]; ++i) {
        if (i >= s.size() || lower(s[i]) != prefix[i]) return false;
    }
    return true;
}

// A host is acceptable if it has no whitespace, control characters or section/line syntax characters.
// Bytes >= 0x80 (internationalised names) are allowed. A bracketed IPv6 literal is allowed.
inline bool valid_host(const std::string& h) {
    if (h.empty() || h.size() > 253) return false;
    if (h.front() == '[') {
        if (h.size() < 3 || h.back() != ']') return false;
        for (size_t i = 1; i + 1 < h.size(); ++i) {
            char c = h[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == ':' || c == '.')) return false;
        }
        return true;
    }
    for (char ch : h) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 0x80) continue;
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

inline std::string normalize_host(const std::string& raw) {
    std::string h = lower_str(raw);
    size_t b = 0, e = h.size();
    while (b < e && (h[b] == ' ' || h[b] == '\t')) ++b;
    while (e > b && (h[e - 1] == ' ' || h[e - 1] == '\t')) --e;
    h = h.substr(b, e - b);
    return valid_host(h) ? h : std::string();
}

// Length of the valid UTF-8 sequence starting at s[i], or 0 if it is not valid there.
inline size_t utf8_seq_len(const std::string& s, size_t i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return 1;
    size_t n = 0;
    uint32_t cp = 0, min = 0;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; min = 0x10000; }
    else return 0;
    if (i + n > s.size()) return 0;
    for (size_t k = 1; k < n; ++k) {
        unsigned char cc = static_cast<unsigned char>(s[i + k]);
        if ((cc & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (cc & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return n;
}

inline std::string json_escape(const std::string& s) {
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() + 2);
    out += '"';
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    // Control characters and characters that could close a surrounding <script> are \u escaped.
                    if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == '&' || c == '\'') {
                        out += "\\u00";
                        out += hex[c >> 4];
                        out += hex[c & 15];
                    } else {
                        out += static_cast<char>(c);
                    }
            }
            ++i;
            continue;
        }
        size_t n = utf8_seq_len(s, i);
        if (n == 0) {
            out += "\\ufffd";  // invalid byte: replacement character
            ++i;
            continue;
        }
        if (n == 3 && c == 0xE2 && static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(s[i + 2]) == 0xA8 || static_cast<unsigned char>(s[i + 2]) == 0xA9)) {
            out += static_cast<unsigned char>(s[i + 2]) == 0xA8 ? "\\u2028" : "\\u2029";
        } else {
            out.append(s, i, n);
        }
        i += n;
    }
    out += '"';
    return out;
}

// Floating point text conversion. std::to_chars / std::from_chars for double need macOS 13.3 or newer, and the
// browser supports macOS 12, so every port uses these locale-independent stream versions: the shortest text that
// reads back as the same value.
inline std::string num_to_string_portable(double v) {
    if (!std::isfinite(v)) return "1";
    for (int prec = 1; prec <= 17; ++prec) {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o << std::setprecision(prec) << v;
        const std::string text = o.str();
        double back = 0;
        std::istringstream in(text);
        in.imbue(std::locale::classic());
        if ((in >> back) && back == v) return text;
    }
    return "1";
}

inline bool parse_double_portable(const std::string& s, double& out) {
    if (s.empty()) return false;
    const unsigned char c0 = static_cast<unsigned char>(s[0]);
    if (!(std::isdigit(c0) || c0 == '-' || c0 == '.')) return false;  // no spaces, no '+', like from_chars
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    if (!(in >> v)) return false;
    if (in.peek() != std::char_traits<char>::eof()) return false;
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}

inline std::string num_to_string(double v) { return num_to_string_portable(v); }

inline bool parse_double(const std::string& s, double& out) { return parse_double_portable(s, out); }

inline const char* perm_name(Perm p) {
    switch (p) {
        case Perm::Allow: return "allow";
        case Perm::Block: return "block";
        default: return "ask";
    }
}

inline Perm perm_from(const std::string& s) {
    std::string l = lower_str(s);
    if (l == "allow") return Perm::Allow;
    if (l == "block") return Perm::Block;
    return Perm::Ask;
}

// The user agent is stored on one line: '%' and every byte outside printable ASCII + UTF-8 text is percent encoded.
inline std::string ua_escape(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (char ch : s) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c == '%' || c < 0x20 || c == 0x7F) {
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

inline std::string ua_unescape(const std::string& s) {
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

// A stored selector must never break out of a style rule such as "<selector> { display: none !important }".
// Rejected: empty, over 300 bytes, control characters, { } < , "/*" and "*/", a leading '@', a trailing backslash,
// unbalanced quotes, [] or ().
inline constexpr size_t kMaxSelectorBytes = 300;
inline constexpr size_t kMaxHiddenPerHost = 100;

inline bool selector_ok(const std::string& sel) {
    if (sel.empty() || sel.size() > kMaxSelectorBytes || sel[0] == '@') return false;
    char quote = 0;
    int brackets = 0, parens = 0;
    for (size_t i = 0; i < sel.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(sel[i]);
        if (c < 0x20 || c == 0x7F || c == '{' || c == '}' || c == '<') return false;
        if (c == '*' && i + 1 < sel.size() && sel[i + 1] == '/') return false;
        if (c == '/' && i + 1 < sel.size() && sel[i + 1] == '*') return false;
        if (c == '\\') {
            if (i + 1 >= sel.size()) return false;
            ++i;  // the escaped character is literal
            unsigned char n = static_cast<unsigned char>(sel[i]);
            if (n < 0x20 || n == 0x7F || n == '{' || n == '}' || n == '<') return false;
            continue;
        }
        if (quote) {
            if (c == static_cast<unsigned char>(quote)) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') { quote = static_cast<char>(c); continue; }
        if (c == '[') ++brackets;
        else if (c == ']') { if (--brackets < 0) return false; }
        else if (c == '(') ++parens;
        else if (c == ')') { if (--parens < 0) return false; }
    }
    return quote == 0 && brackets == 0 && parens == 0;
}

inline std::string trim_ws(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
    return s.substr(b, e - b);
}

// What reading a shared settings file gave. Missing and Unreadable differ: a missing file may be written, a file that
// is there but cannot be read must never be replaced.
enum class FileState { Missing, Ok, Unreadable };

inline FileState read_state_file(const std::filesystem::path& file, std::string& out) {
    std::error_code ec;
    const auto status = std::filesystem::status(file, ec);
    if (status.type() == std::filesystem::file_type::not_found) return FileState::Missing;
    if (!std::filesystem::is_regular_file(status)) return FileState::Unreadable;
    std::ifstream in(file, std::ios::binary);
    if (!in) return FileState::Unreadable;
    out.clear();
    char buf[4096];
    while (in.read(buf, sizeof(buf)) || in.gcount() > 0) out.append(buf, static_cast<size_t>(in.gcount()));
    return in.bad() ? FileState::Unreadable : FileState::Ok;
}

}  // namespace site_prefs_detail

class SitePrefs {
public:
    static constexpr double kMinZoom = 0.5;
    static constexpr double kMaxZoom = 2.5;

    // Host part of an http(s) URL: lowercase, without scheme, userinfo, port, path and a leading "www.".
    // Returns "" for anything that is not an http(s) URL with a usable host.
    static std::string host_of(const std::string& url) {
        using namespace site_prefs_detail;
        size_t start = 0;
        while (start < url.size() && (url[start] == ' ' || url[start] == '\t')) ++start;
        std::string u = url.substr(start);
        size_t skip = 0;
        if (ieq_prefix(u, "https://")) skip = 8;
        else if (ieq_prefix(u, "http://")) skip = 7;
        else return "";
        std::string rest = u.substr(skip);
        size_t end = rest.find_first_of("/?#\\");
        std::string auth = end == std::string::npos ? rest : rest.substr(0, end);
        size_t at = auth.rfind('@');
        if (at != std::string::npos) auth = auth.substr(at + 1);
        std::string host;
        if (!auth.empty() && auth[0] == '[') {
            size_t close = auth.find(']');
            if (close == std::string::npos) return "";
            host = auth.substr(0, close + 1);
        } else {
            size_t colon = auth.find(':');
            host = colon == std::string::npos ? auth : auth.substr(0, colon);
        }
        host = lower_str(host);
        while (!host.empty() && host.back() == '.') host.pop_back();
        if (host.compare(0, 4, "www.") == 0) host = host.substr(4);
        return valid_host(host) ? host : std::string();
    }

    std::optional<double> zoom(const std::string& host) const {
        const Entry* e = find(host);
        if (!e) return std::nullopt;
        return e->zoom;
    }

    void set_zoom(const std::string& host, double z) {
        std::string h = site_prefs_detail::normalize_host(host);
        if (h.empty() || !std::isfinite(z)) return;
        z = std::clamp(z, kMinZoom, kMaxZoom);
        data_[h].zoom = z;
    }

    void clear_zoom(const std::string& host) {
        auto it = data_.find(site_prefs_detail::normalize_host(host));
        if (it == data_.end()) return;
        it->second.zoom.reset();
        prune(it);
    }

    Perm permission(const std::string& host, const std::string& kind) const {
        int k = site_prefs_detail::kind_index(kind);
        const Entry* e = find(host);
        if (k < 0 || !e) return Perm::Ask;
        return e->perms[static_cast<size_t>(k)];
    }

    void set_permission(const std::string& host, const std::string& kind, Perm p) {
        int k = site_prefs_detail::kind_index(kind);
        std::string h = site_prefs_detail::normalize_host(host);
        if (k < 0 || h.empty()) return;
        if (p == Perm::Ask) {
            auto it = data_.find(h);
            if (it == data_.end()) return;
            it->second.perms[static_cast<size_t>(k)] = Perm::Ask;
            prune(it);
            return;
        }
        data_[h].perms[static_cast<size_t>(k)] = p;
    }

    std::string user_agent(const std::string& host) const {
        const Entry* e = find(host);
        return e ? e->ua : std::string();
    }

    void set_user_agent(const std::string& host, const std::string& ua) {
        std::string h = site_prefs_detail::normalize_host(host);
        if (h.empty()) return;
        if (ua.empty()) {
            auto it = data_.find(h);
            if (it == data_.end()) return;
            it->second.ua.clear();
            prune(it);
            return;
        }
        data_[h].ua = ua;
    }

    // A69: always open pages of this host in reader view.
    bool reader_default(const std::string& host) const {
        const Entry* e = find(host);
        return e && e->reader;
    }

    void set_reader_default(const std::string& host, bool on) {
        std::string h = site_prefs_detail::normalize_host(host);
        if (h.empty()) return;
        if (!on) {
            auto it = data_.find(h);
            if (it == data_.end()) return;
            it->second.reader = false;
            prune(it);
            return;
        }
        data_[h].reader = true;
    }

    // A78: CSS selectors of page elements the user hid on this host, in the order they were added.
    std::vector<std::string> hidden_selectors(const std::string& host) const {
        const Entry* e = find(host);
        return e ? e->hidden : std::vector<std::string>();
    }

    // True when the selector is stored afterwards (added now or already there). False when it was rejected (see
    // site_prefs_detail::selector_ok), the host is invalid, or the host already has 100 selectors.
    bool add_hidden_selector(const std::string& host, const std::string& selector) {
        using namespace site_prefs_detail;
        std::string h = normalize_host(host);
        std::string sel = trim_ws(selector);
        if (h.empty() || !selector_ok(sel)) return false;
        auto it = data_.find(h);
        if (it != data_.end()) {
            const auto& v = it->second.hidden;
            if (std::find(v.begin(), v.end(), sel) != v.end()) return true;
            if (v.size() >= kMaxHiddenPerHost) return false;
        }
        data_[h].hidden.push_back(sel);
        return true;
    }

    void clear_hidden_selectors(const std::string& host) {
        auto it = data_.find(site_prefs_detail::normalize_host(host));
        if (it == data_.end()) return;
        it->second.hidden.clear();
        prune(it);
    }

    // Hosts that have at least one setting, sorted.
    std::vector<std::string> hosts() const {
        std::vector<std::string> out;
        out.reserve(data_.size());
        for (const auto& kv : data_) out.push_back(kv.first);
        return out;
    }

    void clear(const std::string& host) {
        const std::string h = site_prefs_detail::normalize_host(host);
        if (h.empty()) return;
        data_.erase(h);
        cleared_.insert(h);  // also when unknown here: another window may have stored something for it
    }

    // Every browser window is its own process, so the shared file is combined with it, never just overwritten.

    // Takes the file as it is. False, with nothing changed, when it is missing or unreadable.
    bool load_file(const std::filesystem::path& file) {
        Entries disk;
        if (read_entries(file, disk) != site_prefs_detail::FileState::Ok) return false;
        data_ = disk;
        base_ = std::move(disk);
        cleared_.clear();
        return true;
    }

    // Reads the file again, combines it with what changed here (see combined()) and writes the result. False, with
    // nothing changed here or on disk, when the file cannot be read or written.
    bool save_file(const std::filesystem::path& file) {
        const std::filesystem::path dir = folder_of(file);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const platform::FolderLock lock(dir);
        Entries disk;
        const auto state = read_entries(file, disk);
        if (state == site_prefs_detail::FileState::Unreadable) return false;
        SitePrefs merged;
        merged.data_ = state == site_prefs_detail::FileState::Missing ? data_ : combined(std::move(disk));
        if (!platform::write_private_file(file, merged.serialize())) return false;
        data_ = merged.data_;
        base_ = std::move(merged.data_);
        cleared_.clear();
        return true;
    }

    // Like save_file but writes nothing: shows what other windows stored, and keeps the changes made here pending.
    void refresh(const std::filesystem::path& file) {
        const platform::FolderLock lock(folder_of(file));
        Entries disk;
        const auto state = read_entries(file, disk);
        if (state == site_prefs_detail::FileState::Unreadable) return;
        if (state == site_prefs_detail::FileState::Ok) data_ = combined(disk);
        base_ = std::move(disk);
    }

    bool operator==(const SitePrefs& o) const { return data_ == o.data_; }
    bool operator!=(const SitePrefs& o) const { return !(*this == o); }

    // INI-like text: "[host]" sections with zoom=, <kind>= (allow|block) and user_agent= lines.
    std::string serialize() const {
        using namespace site_prefs_detail;
        std::string out;
        for (const auto& kv : data_) {
            out += '[' + kv.first + "]\n";
            if (kv.second.zoom) out += "zoom=" + num_to_string(*kv.second.zoom) + "\n";
            for (size_t i = 0; i < kKinds.size(); ++i) {
                if (kv.second.perms[i] != Perm::Ask)
                    out += std::string(kKinds[i]) + "=" + perm_name(kv.second.perms[i]) + "\n";
            }
            if (!kv.second.ua.empty()) out += "user_agent=" + ua_escape(kv.second.ua) + "\n";
            if (kv.second.reader) out += "reader=1\n";
            for (const auto& sel : kv.second.hidden) out += "hidden=" + ua_escape(sel) + "\n";
            out += '\n';
        }
        return out;
    }

    // Tolerant: unknown keys, malformed lines and settings before the first section are ignored.
    static SitePrefs parse(const std::string& text) {
        using namespace site_prefs_detail;
        SitePrefs sp;
        std::string cur;
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t nl = text.find('\n', pos);
            std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            pos = nl == std::string::npos ? text.size() + 1 : nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            if (line[0] == '[') {
                size_t close = line.rfind(']');
                if (close == std::string::npos || close == 0) { cur.clear(); continue; }
                cur = normalize_host(line.substr(1, close - 1));
                continue;
            }
            if (cur.empty()) continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = lower_str(line.substr(0, eq));
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
            std::string val = line.substr(eq + 1);
            if (key == "user_agent") {
                sp.set_user_agent(cur, ua_unescape(val));
            } else if (key == "reader") {
                std::string v = lower_str(trim_ws(val));
                sp.set_reader_default(cur, v == "1" || v == "true" || v == "yes" || v == "on");
            } else if (key == "hidden") {
                sp.add_hidden_selector(cur, ua_unescape(val));
            } else if (key == "zoom") {
                double z = 0;
                std::string v = val;
                while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
                while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                if (parse_double(v, z)) sp.set_zoom(cur, z);
            } else if (kind_index(key) >= 0) {
                std::string v = val;
                while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
                while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                sp.set_permission(cur, key, perm_from(v));
            }
        }
        return sp;
    }

    // JSON array for a page: [{host, zoom (number or null), camera, ..., autoplay ("ask"|"allow"|"block"), user_agent,
    // reader (bool), hidden (number of hidden selectors)}].
    std::string to_json() const {
        using namespace site_prefs_detail;
        std::string out = "[";
        bool first = true;
        for (const auto& kv : data_) {
            if (!first) out += ',';
            first = false;
            out += "{\"host\":" + json_escape(kv.first);
            out += ",\"zoom\":";
            out += kv.second.zoom ? num_to_string(*kv.second.zoom) : std::string("null");
            for (size_t i = 0; i < kKinds.size(); ++i)
                out += std::string(",\"") + kKinds[i] + "\":\"" + perm_name(kv.second.perms[i]) + "\"";
            out += ",\"user_agent\":" + json_escape(kv.second.ua);
            out += std::string(",\"reader\":") + (kv.second.reader ? "true" : "false");
            out += ",\"hidden\":" + std::to_string(kv.second.hidden.size()) + "}";
        }
        out += "]";
        return out;
    }

private:
    struct Entry {
        std::optional<double> zoom;
        std::array<Perm, 6> perms{Perm::Ask, Perm::Ask, Perm::Ask, Perm::Ask, Perm::Ask, Perm::Ask};
        std::string ua;
        bool reader = false;
        std::vector<std::string> hidden;
        bool empty() const {
            if (zoom || !ua.empty() || reader || !hidden.empty()) return false;
            for (Perm p : perms)
                if (p != Perm::Ask) return false;
            return true;
        }
        bool operator==(const Entry& o) const {
            return zoom == o.zoom && perms == o.perms && ua == o.ua && reader == o.reader && hidden == o.hidden;
        }
    };

    const Entry* find(const std::string& host) const {
        auto it = data_.find(site_prefs_detail::normalize_host(host));
        return it == data_.end() ? nullptr : &it->second;
    }

    void prune(std::map<std::string, Entry>::iterator it) {
        if (it->second.empty()) data_.erase(it);
    }

    using Entries = std::map<std::string, Entry>;

    static std::filesystem::path folder_of(const std::filesystem::path& file) {
        return file.has_parent_path() ? file.parent_path() : std::filesystem::path(".");
    }

    static site_prefs_detail::FileState read_entries(const std::filesystem::path& file, Entries& out) {
        std::string text;
        const auto state = site_prefs_detail::read_state_file(file, text);
        if (state == site_prefs_detail::FileState::Ok) out = parse(text).data_;
        return state;
    }

    // Field by field: the value here counts when it differs from the one last read or written, otherwise the file's.
    // A permission changed on both sides stays Block if either side says Block.
    static Entry combine_entry(const Entry& base, const Entry& here, const Entry& file) {
        Entry out = file;
        if (here.zoom != base.zoom) out.zoom = here.zoom;
        for (size_t i = 0; i < out.perms.size(); ++i) {
            if (here.perms[i] == base.perms[i]) continue;
            const bool file_blocked_too = file.perms[i] != base.perms[i] && file.perms[i] == Perm::Block;
            out.perms[i] = file_blocked_too ? Perm::Block : here.perms[i];
        }
        if (here.ua != base.ua) out.ua = here.ua;
        if (here.reader != base.reader) out.reader = here.reader;

        const auto has = [](const std::vector<std::string>& v, const std::string& s) {
            return std::find(v.begin(), v.end(), s) != v.end();
        };
        out.hidden.clear();
        const auto add = [&](const std::string& s) {
            if (out.hidden.size() < site_prefs_detail::kMaxHiddenPerHost && !has(out.hidden, s)) out.hidden.push_back(s);
        };
        for (const auto& s : file.hidden)
            if (!has(base.hidden, s) || has(here.hidden, s)) add(s);  // else: removed here
        for (const auto& s : here.hidden)
            if (!has(base.hidden, s)) add(s);  // added here
        return out;
    }

    Entries combined(Entries file) const {
        Entries base = base_;
        for (const auto& h : cleared_) {
            file.erase(h);
            base.erase(h);
        }
        std::set<std::string> all;
        for (const auto& kv : file) all.insert(kv.first);
        for (const auto& kv : data_) all.insert(kv.first);
        const Entry none;
        const auto at = [&none](const Entries& m, const std::string& h) -> const Entry& {
            const auto it = m.find(h);
            return it == m.end() ? none : it->second;
        };
        Entries out;
        for (const auto& h : all) {
            Entry e = combine_entry(at(base, h), at(data_, h), at(file, h));
            if (!e.empty()) out.emplace(h, std::move(e));
        }
        return out;
    }

    Entries data_;
    Entries base_;                   // the state last read from or written to the file
    std::set<std::string> cleared_;  // hosts passed to clear() since then
};

// ---------------------------------------------------------------------------------------------------------------
// User-agent presets (A25). The version numbers are plain strings; refresh them now and then.
struct UaPreset {
    std::string id, label, ua;
};

inline std::vector<UaPreset> ua_presets() {
    return {
        {"default", "Default (PEROW)", ""},
        {"firefox-linux", "Firefox on Linux",
         "Mozilla/5.0 (X11; Linux x86_64; rv:146.0) Gecko/20100101 Firefox/146.0"},
        {"chrome-linux", "Chrome on Linux",
         "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Safari/537.36"},
        {"chrome-windows", "Chrome on Windows",
         "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 "
         "Safari/537.36"},
        {"safari-macos", "Safari on macOS",
         "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 "
         "Safari/605.1.15"},
        {"android-mobile", "Chrome on Android (mobile)",
         "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Mobile "
         "Safari/537.36"},
    };
}

inline const UaPreset* find_ua_preset(const std::string& id) {
    static const std::vector<UaPreset> presets = ua_presets();
    for (const auto& p : presets)
        if (p.id == id) return &p;
    return nullptr;
}

}  // namespace horeyeus
