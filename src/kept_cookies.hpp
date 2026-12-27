#pragma once
// "Stay signed in" (by roman a. s. arco): the cookies of the sites the user picked, kept in
// saved_data/kept_cookies.tsv from one start to the next. Every other cookie is still forgotten.
// Portable, no WebKit: the Linux side that reads and fills the cookie store is gtk_kept_cookies.hpp.
// The file holds sign-in secrets: a cookie value never goes into a page, a message or a log, the file is written
// privately, and every window reads it again under the folder lock before it writes.

#include "config.hpp"
#include "platform.hpp"
#include "privacy_manager.hpp"
#include "site_modes.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace horeyeus::kept_cookies {

inline constexpr const char* kFileName = "kept_cookies.tsv";
inline constexpr const char* kHeader = "# kept cookies 1";
inline constexpr std::size_t kMaxPerSite = 200;
inline constexpr std::size_t kMaxBytes = 2u * 1024u * 1024u;

struct Cookie {
    std::string name, value, domain, path;
    int64_t expires = 0;  // unix seconds, 0 = no end date
    bool secure = false, http_only = false;
    int same_site = 1;    // libsoup's numbers: 0 none, 1 lax, 2 strict
};

// site -> cookies. A site that is signed out is kept as an empty entry.
struct Store {
    std::map<std::string, std::vector<Cookie>> sites;
};

inline bool same_cookie(const Cookie& a, const Cookie& b) {
    return a.name == b.name && a.value == b.value && a.domain == b.domain && a.path == b.path;
}
inline bool same_slot(const Cookie& a, const Cookie& b) { return a.name == b.name && a.domain == b.domain && a.path == b.path; }

// ==================== TEXT ====================
inline std::string encode(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '%') out += "%25";
        else if (c == '\t') out += "%09";
        else if (c == '\n') out += "%0A";
        else if (c == '\r') out += "%0D";
        else out += c;
    }
    return out;
}

inline std::string decode(const std::string& s) {
    const auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

inline std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == sep) out.emplace_back();
        else out.back() += c;
    }
    return out;
}

// ==================== SITES ====================
// The listed site a cookie (or host) belongs to, "" when none. "notexample.org" is not under "example.org".
inline std::string site_for(const std::string& cookie_domain, const std::vector<std::string>& sites) {
    std::size_t first = 0;
    while (first < cookie_domain.size() && cookie_domain[first] == '.') ++first;
    const std::string d = site_modes::normalize_host(cookie_domain.substr(first));
    std::string best;
    if (d.empty()) return best;
    for (const std::string& s : sites) {
        const bool hit = d == s || (d.size() > s.size() && d.compare(d.size() - s.size(), s.size(), s) == 0 && d[d.size() - s.size() - 1] == '.');
        if (hit && s.size() > best.size()) best = s;
    }
    return best;
}

// The list the user sees: config.ini's cookie_keep_sites and the older saved_sites.txt entries, as base domains,
// without repeats, in the order of the alphabet.
inline std::vector<std::string> sites(const std::string& config_list, const std::vector<std::string>& saved_sites) {
    std::set<std::string> out;
    const auto add = [&out](std::string host) {
        if (host.rfind("*.", 0) == 0) host.erase(0, 2);
        const std::string base = site_modes::base_domain(host);
        if (!base.empty()) out.insert(base);
    };
    for (const std::string& h : split(config_list, ',')) add(h);
    for (const std::string& h : saved_sites) add(h);
    return std::vector<std::string>(out.begin(), out.end());
}

inline bool listed(const std::vector<std::string>& list, const std::string& site) {
    return std::find(list.begin(), list.end(), site) != list.end();
}

// ==================== THE FILE'S TEXT ====================
// Adds one cookie; a later one with the same name, domain and path takes the earlier one's place.
inline void put(std::vector<Cookie>& into, const Cookie& c) {
    for (Cookie& have : into)
        if (same_slot(have, c)) { have = c; return; }
    if (into.size() < kMaxPerSite) into.push_back(c);
}

// A damaged line loses only itself.
inline Store parse(const std::string& text) {
    Store out;
    std::string current;
    std::size_t read = 0;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        read += line.size() + 1;
        if (read > kMaxBytes + 64 * 1024) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::vector<std::string> f = split(line, '\t');
        if (f.size() == 2 && f[0] == "site") {
            current = site_modes::normalize_host(decode(f[1]));
            if (!current.empty()) out.sites[current];
            continue;
        }
        if (f.size() != 9 || f[0] != "cookie") continue;
        Cookie c;
        c.domain = decode(f[1]);
        c.path = decode(f[2]);
        c.name = decode(f[7]);
        c.value = decode(f[8]);
        const std::string& when = f[3];
        if (c.domain.empty() || c.path.empty() || when.empty() || when.size() > 18 ||
            when.find_first_not_of("0123456789") != std::string::npos)
            continue;
        if ((f[4] != "0" && f[4] != "1") || (f[5] != "0" && f[5] != "1") || (f[6] != "0" && f[6] != "1" && f[6] != "2")) continue;
        for (char d : when) c.expires = c.expires * 10 + (d - '0');
        c.secure = f[4] == "1";
        c.http_only = f[5] == "1";
        c.same_site = f[6][0] - '0';
        // Under the site written above it; after a damaged site line, under the site its own domain names.
        std::string site = current;
        if (site.empty() || site_for(c.domain, {site}).empty())
            site = site_modes::base_domain(c.domain.front() == '.' ? c.domain.substr(1) : c.domain);
        if (!site.empty()) put(out.sites[site], c);
    }
    return out;
}

inline std::string serialize(const Store& store) {
    std::string out = std::string(kHeader) + "\n";
    for (const auto& [site, cookies] : store.sites) {
        const std::string head = "site\t" + encode(site) + "\n";
        if (out.size() + head.size() > kMaxBytes) break;
        out += head;
        std::size_t n = 0;
        for (const Cookie& c : cookies) {
            if (n >= kMaxPerSite) break;
            const std::string line = "cookie\t" + encode(c.domain) + "\t" + encode(c.path) + "\t" + std::to_string(c.expires) + "\t" +
                                     (c.secure ? "1" : "0") + "\t" + (c.http_only ? "1" : "0") + "\t" + std::to_string(c.same_site) +
                                     "\t" + encode(c.name) + "\t" + encode(c.value) + "\n";
            if (out.size() + line.size() > kMaxBytes) continue;
            out += line;
            ++n;
        }
    }
    return out;
}

// ==================== RULES ====================
inline Store without_expired(Store store, int64_t now) {
    for (auto& [site, cookies] : store.sites) {
        cookies.erase(std::remove_if(cookies.begin(), cookies.end(), [now](const Cookie& c) { return c.expires != 0 && c.expires <= now; }),
                      cookies.end());
    }
    return store;
}

inline bool same_cookies(const std::vector<Cookie>& a, const std::vector<Cookie>& b) {
    if (a.size() != b.size()) return false;
    for (const Cookie& x : a)
        if (std::none_of(b.begin(), b.end(), [&x](const Cookie& y) { return same_cookie(x, y); })) return false;
    return true;
}

inline std::vector<Cookie> cookies_of(const Store& store, const std::string& site) {
    const auto it = store.sites.find(site);
    return it == store.sites.end() ? std::vector<Cookie>() : it->second;
}

// The live cookie store as this window has it: an entry for every listed site, also an empty one.
inline Store by_site(const std::vector<Cookie>& live, const std::vector<std::string>& list, int64_t now) {
    Store out;
    for (const std::string& s : list) out.sites[s];
    for (const Cookie& c : live) {
        const std::string s = site_for(c.domain, list);
        if (!s.empty() && (c.expires == 0 || c.expires > now)) put(out.sites[s], c);
    }
    return out;
}

// What is written: a site this window changed since it last read or wrote it (`base`) is taken from `mine`; any
// other keeps the entry of the file, which another window may have written. Sites off the list are dropped.
inline Store merge(const Store& file, const Store& base, const Store& mine, const std::vector<std::string>& list) {
    Store out;
    for (const std::string& s : list) {
        const std::vector<Cookie> here = cookies_of(mine, s);
        const auto theirs = file.sites.find(s);
        if (!same_cookies(here, cookies_of(base, s))) {
            out.sites[s] = here;
        } else if (theirs != file.sites.end()) {
            std::vector<Cookie> entry = theirs->second;
            // The same sign-in with a later end date (sites push it forward on every visit) keeps the later one.
            if (same_cookies(entry, here))
                for (Cookie& c : entry)
                    for (const Cookie& m : here)
                        if (same_cookie(c, m) && m.expires > c.expires) c = m;
            out.sites[s] = entry;
        }
    }
    return out;
}

struct StartFacts {
    bool cookie_copy = false;        // saved_data/webkit_data holds a cookie file
    bool tabs_file = false;          // saved_data/tabs.txt: the copy is a session saved with "Save all session data"
    bool tor_whole_browser = false;
};
struct StartPlan {
    std::vector<Cookie> add;     // from the file into the live store
    std::vector<Cookie> remove;  // live cookies that must not sign the user in
    bool old_copy = false;       // the cookie copy came from "Always save data": taken over once, then deleted
};

inline StartPlan plan_start(const Store& file, const std::vector<Cookie>& live, const std::vector<std::string>& list,
                            const StartFacts& facts) {
    StartPlan plan;
    if (facts.tor_whole_browser) return plan;
    // With no site chosen only an old copy matters: every cookie it brought back is removed.
    plan.old_copy = facts.cookie_copy && !facts.tabs_file;
    for (const Cookie& c : live) {
        const std::string s = site_for(c.domain, list);
        if (s.empty()) {
            if (plan.old_copy) plan.remove.push_back(c);
            continue;
        }
        const auto entry = file.sites.find(s);
        if (entry != file.sites.end() &&
            std::none_of(entry->second.begin(), entry->second.end(), [&c](const Cookie& k) { return same_slot(k, c); }))
            plan.remove.push_back(c);
    }
    for (const std::string& s : list)
        for (const Cookie& c : cookies_of(file, s))
            if (!site_for(c.domain, {s}).empty()) plan.add.push_back(c);
    return plan;
}

// ==================== FILES ====================
inline std::filesystem::path file_in(const std::string& saved_dir) { return std::filesystem::path(saved_dir) / kFileName; }

// "" for a file that is not there, nothing for one that cannot be read (it is then left as it is).
inline std::optional<std::string> read_text(const std::filesystem::path& file) {
    std::error_code ec;
    const auto status = std::filesystem::status(file, ec);
    if (status.type() == std::filesystem::file_type::not_found) return std::string();
    if (!std::filesystem::is_regular_file(status)) return std::nullopt;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size > 4 * kMaxBytes) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream out;
    if (size > 0 && !(out << in.rdbuf())) return std::nullopt;
    return out.str();
}

// Raised when stored cookies were deleted: a snapshot of the live store taken before that is then dropped.
inline unsigned& generation() {
    static unsigned g = 0;
    return g;
}

// Deletes everything kept ("Clear all cookies").
inline void remove_file(const std::string& saved_dir) {
    if (saved_dir.empty()) return;
    ++generation();
    std::error_code ec;
    if (!std::filesystem::is_directory(saved_dir, ec)) return;
    const platform::FolderLock lock{std::filesystem::path(saved_dir)};
    std::filesystem::remove(file_in(saved_dir), ec);
    std::filesystem::remove(std::filesystem::path(file_in(saved_dir).string() + ".tmp"), ec);
}

// Takes a site out of the file (it left the list), or keeps it as signed out (`keep_entry`).
inline void drop_cookies(const std::string& saved_dir, const std::vector<std::string>& which, bool keep_entry) {
    if (saved_dir.empty() || which.empty()) return;
    ++generation();
    std::error_code ec;
    std::filesystem::create_directories(saved_dir, ec);
    const platform::FolderLock lock{std::filesystem::path(saved_dir)};
    const auto text = read_text(file_in(saved_dir));
    if (!text) return;
    Store store = parse(*text);
    for (const std::string& s : which) {
        if (keep_entry) store.sites[s].clear();
        else store.sites.erase(s);
    }
    if (text->empty() && !keep_entry) return;
    platform::write_private_file(file_in(saved_dir), serialize(store));
}

// The cookie files of a saved session (and the unused export beside them).
inline void remove_saved_cookie_files(const std::string& saved_dir) {
    if (saved_dir.empty()) return;
    std::error_code ec;
    const std::filesystem::path dir(saved_dir);
    for (const char* name : {"webkit_data/cookies.sqlite", "webkit_data/cookies.sqlite-wal", "webkit_data/cookies.sqlite-shm", "cookies_export.tsv"})
        std::filesystem::remove(dir / name, ec);
}

// A session saved with "Save all session data", with its cookies.
inline bool saved_session_has_cookies(const std::filesystem::path& saved_dir) {
    std::error_code ec;
    return std::filesystem::exists(saved_dir / "tabs.txt", ec) && std::filesystem::exists(saved_dir / "webkit_data" / "cookies.sqlite", ec);
}

// The list as the files say now (other windows change them). Nothing when config.ini cannot be read.
inline std::optional<std::vector<std::string>> list_on_disk(const std::string& saved_dir, const std::string& config_path,
                                                            const std::string& config_fallback) {
    const auto config = read_text(config_path);
    const auto old = read_text(std::filesystem::path(saved_dir) / "saved_sites.txt");
    if (!config || !old) return std::nullopt;
    std::string list = config_fallback;
    if (!config->empty()) {
        UserConfig on_disk;
        on_disk.import_config_text(*config);
        list = on_disk.cookie_keep_sites;
    }
    std::vector<std::string> lines = split(*old, '\n');
    for (std::string& line : lines)
        if (!line.empty() && line.back() == '\r') line.pop_back();
    return sites(list, lines);
}

// One store of this window's cookies: the list and the file are read again under the folder lock, the merge is
// written and `base` follows it. False when something could not be read or written.
inline bool store_now(const std::string& saved_dir, const std::string& config_path, const std::string& config_fallback,
                      const std::vector<Cookie>& live, Store& base, int64_t now) {
    if (saved_dir.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_directory(saved_dir, ec)) {
        std::filesystem::create_directories(saved_dir, ec);
        if (ec) return false;
        std::filesystem::permissions(saved_dir, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
    }
    const platform::FolderLock lock{std::filesystem::path(saved_dir)};
    const auto list = list_on_disk(saved_dir, config_path, config_fallback);
    const auto text = read_text(file_in(saved_dir));
    if (!list || !text) return false;
    if (list->empty() && text->empty()) return true;  // nothing is kept and nothing ever was
    const Store mine = by_site(live, *list, now);
    const std::string out = serialize(merge(without_expired(parse(*text), now), without_expired(base, now), mine, *list));
    if (out != *text && !platform::write_private_file(file_in(saved_dir), out)) return false;
    for (const std::string& s : *list) base.sites[s] = cookies_of(mine, s);
    return true;
}

// ==================== THE LIST ====================
// Takes over cookie_keep_sites as config.ini has it now, without counting it as a change made in this window.
inline void adopt_list(UserConfig& cfg, const std::string& config_path) {
    const auto text = read_text(config_path);
    if (!text || text->empty()) return;
    UserConfig on_disk;
    on_disk.import_config_text(*text);
    cfg.cookie_keep_sites = on_disk.cookie_keep_sites;
    cfg.adopt("cookie_keep_sites");
}

inline bool is_on(UserConfig& cfg, PrivacyManager& pm, const std::string& config_path, const std::string& site) {
    adopt_list(cfg, config_path);
    pm.refresh_saved_sites();
    return listed(sites(cfg.cookie_keep_sites, pm.saved_sites()), site);
}

// Switches one site (a base domain) on or off, in both lists. Another window's choices stay. Switching off deletes
// the stored cookies at once. False when the list could not be saved.
inline bool set_site(UserConfig& cfg, PrivacyManager& pm, const std::string& config_path, const std::string& site, bool on) {
    if (site.empty()) return false;
    adopt_list(cfg, config_path);
    pm.refresh_saved_sites();
    const std::vector<std::string> before = split(cfg.cookie_keep_sites, ',');
    std::string list;
    bool there = false;
    for (const std::string& h : before) {
        if (h.empty()) continue;
        const bool match = site_modes::base_domain(h) == site;
        if (match && !on) continue;
        there = there || match;
        list += (list.empty() ? "" : ",") + h;
    }
    if (on && !there) list += (list.empty() ? "" : ",") + site;
    cfg.cookie_keep_sites = UserConfig::sanitize_cookie_keep_sites(list);
    cfg.save(config_path);
    UserConfig on_disk;
    const auto text = read_text(config_path);
    if (!text || text->empty()) return false;
    on_disk.import_config_text(*text);
    const bool saved = listed(sites(on_disk.cookie_keep_sites, {}), site) == on;
    adopt_list(cfg, config_path);
    if (!saved) return false;
    if (!on) {
        for (const std::string& entry : pm.saved_sites()) {
            const bool whole = entry.rfind("*.", 0) == 0;
            const std::string host = whole ? entry.substr(2) : entry;
            if (site_modes::base_domain(host) != site) continue;
            if (whole) pm.remove_saved_domain(host);
            else pm.remove_saved_site(host);
        }
        drop_cookies(pm.saved_dir(), {site}, false);
    }
    return true;
}

// Empties the list and what is kept for it. False when the list could not be saved.
inline bool clear_list(UserConfig& cfg, PrivacyManager& pm, const std::string& config_path) {
    adopt_list(cfg, config_path);
    cfg.cookie_keep_sites.clear();
    cfg.save(config_path);
    const auto text = read_text(config_path);
    if (!text || text->empty()) return false;
    UserConfig on_disk;
    on_disk.import_config_text(*text);
    if (!on_disk.cookie_keep_sites.empty()) return false;
    adopt_list(cfg, config_path);
    pm.clear_all_saved_sites();
    remove_file(pm.saved_dir());
    return true;
}

}  // namespace horeyeus::kept_cookies
