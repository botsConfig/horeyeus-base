#pragma once

// Recently closed tabs and windows (reopen closed tab, "Recently closed" list). Pure logic,
// no GTK, no I/O: the wiring serializes to a file under the profile directory and calls
// to_json() for a built-in page.
//
// Order: items() and windows() are most-recent-first (front = last closed), so items()[0]
// is what pop() returns and the JSON array lists the newest entry first.

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

struct ClosedTab {
    std::string url, title;
    bool pinned = false;
    int index = 0;  // position the tab had in the tab strip
    int64_t closed_at = 0;  // unix seconds
};

class ClosedTabsStore {
public:
    static constexpr size_t kMaxTabs = 30;
    static constexpr size_t kMaxWindows = 5;

    void push(ClosedTab t) {
        tabs_.push_front(std::move(t));
        while (tabs_.size() > kMaxTabs) tabs_.pop_back();
    }

    std::optional<ClosedTab> pop() {
        if (tabs_.empty()) return std::nullopt;
        ClosedTab t = std::move(tabs_.front());
        tabs_.pop_front();
        return t;
    }

    // A closed window is a group of tabs restored together. An empty group is ignored.
    void push_window(std::vector<ClosedTab> w) {
        if (w.empty()) return;
        windows_.push_front(std::move(w));
        while (windows_.size() > kMaxWindows) windows_.pop_back();
    }

    std::optional<std::vector<ClosedTab>> pop_window() {
        if (windows_.empty()) return std::nullopt;
        std::vector<ClosedTab> w = std::move(windows_.front());
        windows_.pop_front();
        return w;
    }

    const std::deque<ClosedTab>& items() const { return tabs_; }
    const std::deque<std::vector<ClosedTab>>& windows() const { return windows_; }

    // Remove the i-th entry of items() (0 = newest), e.g. after restoring it from the list.
    bool remove_at(size_t i) {
        if (i >= tabs_.size()) return false;
        tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(i));
        return true;
    }

    void clear() {
        tabs_.clear();
        windows_.clear();
    }

    // Forget everything closed at or after since_unix ("clear the last hour"). A window is
    // dropped when any of its tabs was closed at or after that time.
    void clear_since(int64_t since_unix) {
        std::deque<ClosedTab> keep;
        for (ClosedTab& t : tabs_)
            if (t.closed_at < since_unix) keep.push_back(std::move(t));
        tabs_ = std::move(keep);
        std::deque<std::vector<ClosedTab>> keepw;
        for (std::vector<ClosedTab>& w : windows_) {
            bool recent = false;
            for (const ClosedTab& t : w)
                if (t.closed_at >= since_unix) recent = true;
            if (!recent) keepw.push_back(std::move(w));
        }
        windows_ = std::move(keepw);
    }

    // Line format, one record per line, tab separated, newest first:
    //   T <TAB> index <TAB> pinned(0/1) <TAB> closed_at <TAB> url <TAB> title
    //   W <TAB> window_no <TAB> index <TAB> pinned <TAB> closed_at <TAB> url <TAB> title
    // url and title are escaped (backslash, tab, newline, CR and every other control byte as
    // \xHH), so any bytes survive and a record is always exactly one line.
    std::string serialize() const {
        std::string out;
        for (const ClosedTab& t : tabs_) {
            out += "T\t";
            append_record(out, t);
        }
        size_t no = 0;
        for (const std::vector<ClosedTab>& w : windows_) {
            for (const ClosedTab& t : w) {
                out += "W\t" + std::to_string(no) + "\t";
                append_record(out, t);
            }
            ++no;
        }
        return out;
    }

    // Lenient: malformed lines are skipped, never an error. Caps are applied.
    static ClosedTabsStore parse(const std::string& text) {
        ClosedTabsStore s;
        std::vector<std::pair<long long, std::vector<ClosedTab>>> wins;  // window_no -> tabs
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            std::string line = text.substr(pos, nl - pos);
            pos = nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> f = split_tabs(line);
            if (f[0] == "T" && f.size() == 6) {
                ClosedTab t;
                if (!read_record(f, 1, t)) continue;
                if (s.tabs_.size() < kMaxTabs) s.tabs_.push_back(std::move(t));
            } else if (f[0] == "W" && f.size() == 7) {
                long long no = 0;
                ClosedTab t;
                if (!to_int(f[1], no) || !read_record(f, 2, t)) continue;
                bool found = false;
                for (auto& w : wins)
                    if (w.first == no) {
                        w.second.push_back(std::move(t));
                        found = true;
                        break;
                    }
                if (!found) {
                    wins.emplace_back(no, std::vector<ClosedTab>());
                    wins.back().second.push_back(std::move(t));
                }
            }
        }
        for (auto& w : wins) {
            if (s.windows_.size() >= kMaxWindows) break;
            s.windows_.push_back(std::move(w.second));
        }
        return s;
    }

    // JSON array of {index, url, title, closed_at}, newest first; index is the position in
    // items() (what remove_at() takes). Output is valid JSON and safe inside an inline
    // <script>: control characters, quotes, backslashes, '<', '>', '&' and U+2028/2029 are
    // escaped, and bytes that are not valid UTF-8 become U+FFFD.
    std::string to_json() const {
        std::string out = "[";
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (i) out += ",";
            out += "{\"index\":" + std::to_string(i) + ",\"url\":" + json_string(tabs_[i].url) +
                   ",\"title\":" + json_string(tabs_[i].title) +
                   ",\"closed_at\":" + std::to_string(tabs_[i].closed_at) + "}";
        }
        out += "]";
        return out;
    }

    static std::string json_string(const std::string& s) {
        static const char* hex = "0123456789abcdef";
        auto u16 = [&](std::string& o, unsigned cp) {
            o += "\\u";
            for (int sh = 12; sh >= 0; sh -= 4) o.push_back(hex[(cp >> sh) & 0xF]);
        };
        std::string o = "\"";
        size_t i = 0;
        while (i < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) {
                ++i;
                switch (c) {
                    case '"': o += "\\\""; break;
                    case '\\': o += "\\\\"; break;
                    case '\n': o += "\\n"; break;
                    case '\r': o += "\\r"; break;
                    case '\t': o += "\\t"; break;
                    case '\b': o += "\\b"; break;
                    case '\f': o += "\\f"; break;
                    case '<': case '>': case '&': u16(o, c); break;
                    default:
                        if (c < 0x20 || c == 0x7f) u16(o, c);
                        else o.push_back(static_cast<char>(c));
                }
                continue;
            }
            size_t n = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 && c < 0xE0 ? 2 : 0;
            if (c > 0xF4 || n == 0 || i + n > s.size()) {
                u16(o, 0xFFFD);
                ++i;
                continue;
            }
            unsigned cp = n == 2 ? (c & 0x1Fu) : n == 3 ? (c & 0x0Fu) : (c & 0x07u);
            bool ok = true;
            for (size_t k = 1; k < n; ++k) {
                unsigned char cc = static_cast<unsigned char>(s[i + k]);
                if ((cc & 0xC0) != 0x80) { ok = false; break; }
                cp = (cp << 6) | (cc & 0x3Fu);
            }
            if (ok && ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
                       (cp >= 0xD800 && cp <= 0xDFFF)))
                ok = false;
            if (!ok) {
                u16(o, 0xFFFD);
                ++i;
                continue;
            }
            if (cp == 0x2028 || cp == 0x2029) u16(o, cp);
            else o.append(s, i, n);
            i += n;
        }
        o += "\"";
        return o;
    }

private:
    std::deque<ClosedTab> tabs_;
    std::deque<std::vector<ClosedTab>> windows_;

    static std::string escape_field(const std::string& s) {
        static const char* hex = "0123456789abcdef";
        std::string o;
        for (unsigned char c : s) {
            if (c == '\\') o += "\\\\";
            else if (c == '\t') o += "\\t";
            else if (c == '\n') o += "\\n";
            else if (c == '\r') o += "\\r";
            else if (c < 0x20 || c == 0x7f) {
                o += "\\x";
                o.push_back(hex[c >> 4]);
                o.push_back(hex[c & 0xF]);
            } else o.push_back(static_cast<char>(c));
        }
        return o;
    }

    // Returns false on a malformed escape.
    static bool unescape_field(const std::string& s, std::string& out) {
        out.clear();
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] != '\\') {
                out.push_back(s[i]);
                continue;
            }
            if (++i >= s.size()) return false;
            switch (s[i]) {
                case '\\': out.push_back('\\'); break;
                case 't': out.push_back('\t'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 'x': {
                    if (i + 2 >= s.size()) return false;
                    int v = 0;
                    for (int k = 1; k <= 2; ++k) {
                        if (i + k >= s.size()) return false;
                        char h = s[i + k];
                        int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10
                              : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                        if (d < 0) return false;
                        v = v * 16 + d;
                    }
                    out.push_back(static_cast<char>(v));
                    i += 2;
                    break;
                }
                default: return false;
            }
        }
        return true;
    }

    static void append_record(std::string& out, const ClosedTab& t) {
        out += std::to_string(t.index) + "\t" + (t.pinned ? "1" : "0") + "\t" +
               std::to_string(t.closed_at) + "\t" + escape_field(t.url) + "\t" +
               escape_field(t.title) + "\n";
    }

    static std::vector<std::string> split_tabs(const std::string& line) {
        std::vector<std::string> f;
        size_t start = 0;
        while (true) {
            size_t tab = line.find('\t', start);
            if (tab == std::string::npos) {
                f.push_back(line.substr(start));
                break;
            }
            f.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }
        return f;
    }

    static bool to_int(const std::string& s, long long& v) {
        if (s.empty()) return false;
        auto r = std::from_chars(s.data(), s.data() + s.size(), v);
        return r.ec == std::errc() && r.ptr == s.data() + s.size();
    }

    // f[at..at+4] = index, pinned, closed_at, url, title
    static bool read_record(const std::vector<std::string>& f, size_t at, ClosedTab& t) {
        long long idx = 0, pin = 0, ts = 0;
        if (!to_int(f[at], idx) || !to_int(f[at + 1], pin) || !to_int(f[at + 2], ts)) return false;
        if (idx < -1000000 || idx > 1000000 || (pin != 0 && pin != 1)) return false;
        if (!unescape_field(f[at + 3], t.url) || !unescape_field(f[at + 4], t.title)) return false;
        t.index = static_cast<int>(idx);
        t.pinned = pin == 1;
        t.closed_at = ts;
        return true;
    }
};

}  // namespace horeyeus
