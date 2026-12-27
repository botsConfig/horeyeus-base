#pragma once
// PEROW per-site tab modes (by roman a. s. arco).
// When a link is entered, the site's saved mode decides how its tab opens:
//   iso - always in an isolated container    tor - always over Tor (isolated)    std - standard site
// Sites without a rule trigger a one-time question (unless "don't ask again" turned asking off).
// A rule for example.com also covers www.example.com and any other subdomain unless that has its own.
// Stored in <data_root>/site_modes.ini: "ask=1" and "site.<host>=iso|tor|std". Every window is its own process, so
// save() combines what changed here with what the file holds by then.

#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "platform.hpp"
#include "site_prefs.hpp"  // site_prefs_detail::read_state_file

namespace horeyeus::site_modes {

// ==================== MODE NAMES ====================
inline bool is_mode(const std::string& m) { return m == "iso" || m == "tor" || m == "std"; }

inline std::string mode_label(const std::string& m) {
    if (m == "iso") return "Always isolated";
    if (m == "tor") return "Always Tor";
    if (m == "std") return "Standard site";
    return "";
}

// ==================== HOST HELPERS ====================
// Lower-case host without a trailing dot; "" when it does not look like a host name.
inline std::string normalize_host(std::string h) {
    for (auto& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    while (!h.empty() && h.back() == '.') h.pop_back();
    if (h.empty() || h.size() > 253) return "";
    for (char c : h) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':' || c == '[' || c == ']')) return "";
    return h;
}

// Host of an http(s) URL ("https://Sub.Example.com:8443/x" -> "sub.example.com"), else "".
inline std::string host_of_url(const std::string& url) {
    size_t p = url.find("://");
    if (p == std::string::npos) return "";
    const std::string scheme = url.substr(0, p);
    if (scheme != "http" && scheme != "https") return "";
    size_t s = p + 3, e = url.find_first_of("/?#", s);
    std::string auth = url.substr(s, e == std::string::npos ? std::string::npos : e - s);
    size_t at = auth.rfind('@');
    if (at != std::string::npos) auth = auth.substr(at + 1);
    if (!auth.empty() && auth[0] != '[') { size_t colon = auth.find(':'); if (colon != std::string::npos) auth = auth.substr(0, colon); }
    return normalize_host(auth);
}

// Registrable domain for "whole domain + subdomains": last two labels ("a.b.example.com" ->
// "example.com"), or three for two-letter country suffixes with a short second level ("x.co.uk" ->
// "x.co.uk", "shop.x.co.uk" -> "x.co.uk"). IP addresses and single labels are returned unchanged.
inline std::string base_domain(const std::string& host_in) {
    const std::string h = normalize_host(host_in);
    if (h.empty() || h.find(':') != std::string::npos || h.find('.') == std::string::npos) return h;
    bool numeric = true;
    for (char c : h) if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '.')) numeric = false;
    if (numeric) return h;
    std::vector<std::string> labels;
    std::string cur;
    for (char c : h) { if (c == '.') { labels.push_back(cur); cur.clear(); } else cur.push_back(c); }
    labels.push_back(cur);
    size_t keep = 2;
    if (labels.size() >= 3) {
        const std::string& tld = labels[labels.size() - 1];
        const std::string& sld = labels[labels.size() - 2];
        static const char* kSecond[] = {"co", "com", "net", "org", "gov", "edu", "ac", "or", "ne", "go"};
        bool second = false;
        for (const char* k : kSecond) if (sld == k) second = true;
        if (tld.size() == 2 && second) keep = 3;
    }
    if (labels.size() <= keep) return h;
    std::string out;
    for (size_t i = labels.size() - keep; i < labels.size(); ++i) out += (out.empty() ? "" : ".") + labels[i];
    return out;
}

// ==================== RULES ====================
class Rules {
public:
    bool ask = true;
    std::map<std::string, std::string> sites;  // host -> iso | tor | std

    // Mode for a host: its own rule, else the closest parent domain's rule, else "".
    std::string mode_for(const std::string& host_in) const {
        std::string h = normalize_host(host_in);
        while (!h.empty()) {
            auto it = sites.find(h);
            if (it != sites.end()) return it->second;
            size_t dot = h.find('.');
            if (dot == std::string::npos) break;
            h = h.substr(dot + 1);
            if (h.find('.') == std::string::npos) break;  // never match a bare TLD
        }
        return "";
    }

    bool set(const std::string& host, const std::string& mode) {
        const std::string h = normalize_host(host);
        if (h.empty() || !is_mode(mode)) return false;
        sites[h] = mode;
        return true;
    }
    bool remove(const std::string& host) { return sites.erase(normalize_host(host)) > 0; }

    // True when a newly entered link for this host should show the question.
    bool should_ask(const std::string& host) const { return ask && !normalize_host(host).empty() && mode_for(host).empty(); }

    // ==================== PERSISTENCE ====================
    std::string serialize() const {
        std::string out = "# HorEYEuS site modes (by roman a. s. arco)\nask=" + std::string(ask ? "1" : "0") + "\n";
        for (const auto& [h, m] : sites) out += "site." + h + "=" + m + "\n";
        return out;
    }
    void parse(const std::string& text) {
        sites.clear();
        ask = true;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            start = (end == std::string::npos) ? text.size() + 1 : end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            size_t eq = line.find('=');
            if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "ask") ask = (v != "0");
            else if (k.rfind("site.", 0) == 0) set(k.substr(5), v);
        }
    }

    static std::filesystem::path path(const std::string& data_root) {
        return std::filesystem::path(data_root) / "site_modes.ini";
    }
    void load(const std::string& data_root) {
        std::string text;
        const auto state = site_prefs_detail::read_state_file(path(data_root), text);
        if (state == site_prefs_detail::FileState::Ok) {
            parse(text);
            base_sites_ = sites;
            base_ask_ = ask;
        } else if (state == site_prefs_detail::FileState::Missing) {
            base_sites_.clear();
            base_ask_ = true;
        }
    }
    // Reads the file again, puts the changes made here (rules set or removed, the ask switch) on top of it, writes the
    // result and takes it over. False, with nothing changed, when the file cannot be read or written.
    bool save(const std::string& data_root) {
        std::error_code ec;
        std::filesystem::create_directories(data_root, ec);
        const platform::FolderLock lock(data_root);
        std::string text;
        const auto state = site_prefs_detail::read_state_file(path(data_root), text);
        if (state == site_prefs_detail::FileState::Unreadable) return false;
        Rules merged = *this;
        if (state == site_prefs_detail::FileState::Ok) {
            merged.parse(text);
            for (const auto& [h, m] : base_sites_)
                if (sites.count(h) == 0) merged.sites.erase(h);  // removed here
            for (const auto& [h, m] : sites) {
                const auto it = base_sites_.find(h);
                if (it == base_sites_.end() || it->second != m) merged.sites[h] = m;
            }
            if (ask != base_ask_) merged.ask = ask;
        }
        if (!platform::write_private_file(path(data_root), merged.serialize())) return false;
        sites = merged.sites;
        ask = merged.ask;
        base_sites_ = sites;
        base_ask_ = ask;
        return true;
    }

private:
    std::map<std::string, std::string> base_sites_;  // the state last read from or written to the file
    bool base_ask_ = true;
};

} // namespace horeyeus::site_modes
