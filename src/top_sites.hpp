#pragma once
// PEROW start page: the sites that fill the tiles after the user's own ones (by roman a. s. arco).
// Pure: it works only on the history and bookmarks handed in; nothing is read from or written to disk. Isolated and
// Tor tabs are not in the history, so they are never counted here.

#include "config.hpp"
#include "history_suggest.hpp"
#include "privacy_manager.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace horeyeus::top_sites {

// One visited site: `host` without www., `url` the address of it that was opened most often.
struct Site { std::string host, url; int score = 0; size_t visits = 0; };
// One automatic tile of the start page.
struct Tile { std::string url, label; bool bookmarked = false; };

// The values of the two settings: home_sites and home_sites_count.
inline bool valid_source(const std::string& value) { return value == "bookmarks" || value == "visited" || value == "own"; }
inline bool valid_count(const std::string& value) { return value == "4" || value == "8" || value == "12" || value == "16"; }

// The address without "user:password@": a tile never shows either.
inline std::string without_login(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    const size_t begin = scheme + 3;
    size_t end = url.find_first_of("/?#", begin);
    if (end == std::string::npos) end = url.size();
    const size_t at = url.rfind('@', end - 1);
    if (at == std::string::npos || at < begin) return url;
    return url.substr(0, begin) + url.substr(at + 1);
}

// javascript:, data: and vbscript: addresses never get a tile.
inline bool runs_script(const std::string& url) {
    std::string head;
    for (const char c : url) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20) continue;  // spaces, tabs and line breaks do not hide the scheme
        head.push_back(static_cast<char>(std::tolower(u)));
        if (c == ':' || head.size() > 11) break;
    }
    return head == "javascript:" || head == "data:" || head == "vbscript:";
}

// The visited sites by use, best first, at most `max`. `history` is oldest first and `times` runs parallel to it
// (unix seconds, 0 = not known; a time in the future counts as today). A visit in the last 7 days counts 3, in the
// last 30 days 2, any other 1; at the same score the site visited last comes first. Only http and https count, and
// the result pages of search engines do not.
inline std::vector<Site> rank(const std::vector<std::string>& history, const std::vector<int64_t>& times, int64_t now, size_t max) {
    if (max == 0) return {};
    constexpr int64_t kDay = 86400;
    struct Page { size_t visits = 0, last = 0; };
    struct Tally { int score = 0; size_t visits = 0, last = 0; std::unordered_map<std::string, Page> pages; };
    std::unordered_map<std::string, Tally> sites;
    for (size_t i = 0; i < history.size(); ++i) {
        const std::string& address = history[i];
        if (!is_history_web_url(address) || !search_query_from_url(address).empty()) continue;
        const std::string host = UserConfig::normalize_top_site_host(PrivacyManager::extract_site_host(address));
        if (host.empty()) continue;
        const int64_t time = i < times.size() ? times[i] : 0;
        Tally& site = sites[host];
        site.score += time <= 0 ? 1 : now - time <= 7 * kDay ? 3 : now - time <= 30 * kDay ? 2 : 1;
        ++site.visits;
        site.last = i;
        Page& page = site.pages[without_login(address)];
        ++page.visits;
        page.last = i;
    }
    std::vector<std::pair<size_t, Site>> found;  // first: where the site was visited last
    found.reserve(sites.size());
    for (const auto& [host, tally] : sites) {
        const std::string* url = nullptr;
        Page best;
        for (const auto& [address, page] : tally.pages) {
            if (url && (page.visits < best.visits || (page.visits == best.visits && page.last < best.last))) continue;
            url = &address;
            best = page;
        }
        found.push_back({tally.last, Site{host, *url, tally.score, tally.visits}});
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.second.score != b.second.score ? a.second.score > b.second.score : a.first > b.first;
    });
    std::vector<Site> out;
    for (auto& f : found) {
        if (out.size() >= max) break;
        out.push_back(std::move(f.second));
    }
    return out;
}

// The automatic tiles in order. Together with the `own_count` own tiles they make up `count` tiles. "bookmarks" (and
// any unknown value): bookmarks first, then visited sites not among them; "visited": visited sites only; "own": none.
// `bookmarks` is a list of {url, title}; `is_left_out(url)` says whether an address was removed or is an own tile.
template <class Bookmarks, class LeftOut>
std::vector<Tile> choose(const std::string& source, size_t count, size_t own_count, const Bookmarks& bookmarks,
                         const std::vector<Site>& ranked, LeftOut is_left_out) {
    std::vector<Tile> out;
    if (source == "own" || count <= own_count) return out;
    const size_t room = count - own_count;
    std::set<std::string> hosts;  // sites that have a tile already
    if (source != "visited") {
        for (const auto& b : bookmarks) {
            if (out.size() >= room) break;
            if (runs_script(b.url) || is_left_out(b.url)) continue;
            const std::string url = without_login(b.url);
            hosts.insert(UserConfig::normalize_top_site_host(PrivacyManager::extract_site_host(url)));
            out.push_back({url, b.title.empty() || b.title == b.url ? url : b.title, true});
        }
    }
    for (const Site& s : ranked) {
        if (out.size() >= room) break;
        if (is_left_out(s.url) || !hosts.insert(s.host).second) continue;
        out.push_back({s.url, s.host, false});
    }
    return out;
}

}  // namespace horeyeus::top_sites
