#pragma once
// Background download of site icons for bookmarked hosts that have none yet (Linux). Blocking: run it on a worker
// thread, never on the UI thread. The caller (BrowserApp) decides WHICH hosts may be contacted with
// favicon_cache::fetch_host(): never in Tor mode, never for "tor"/"iso" site rules, never for local names.
// Privacy: requests go only to sites the user bookmarked; no cookies, no referrer, the browser's generic user agent.
// Same mechanism as the live search suggestions: curl through the updater's argv runner (no shell).

#include "ai_agent.hpp"
#include "favicon_cache.hpp"
#include "updater.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace horeyeus::favicon_fetch {

constexpr int kMaxRedirects = 3;
constexpr size_t kMaxHtmlBytes = 200 * 1024;

enum class Outcome {
    Icon,    // `bytes` holds an image of a known format and a sane size
    Retry,   // site not reachable (offline, DNS, refused, timeout) or not allowed: try again next run, remember nothing
    Failed,  // the site answered but has no usable icon: remembered for a week
};

struct Result {
    Outcome outcome = Outcome::Failed;
    std::string bytes;
};

namespace detail {

struct Page {
    Outcome outcome = Outcome::Failed;  // Retry = unreachable, Failed = answered without a usable body
    bool got = false;                   // true: `body` is the answer
    std::string body;
    std::string final_url;
};

// One GET of an https address, redirects followed by hand (https only, at most kMaxRedirects, every hop checked
// against the public-address rules). `max_bytes` caps what is kept; `ranged` asks the server for the first bytes only.
inline Page get(const std::string& url, const std::string& user_agent, size_t max_bytes, bool ranged) {
    Page page;
    std::string cur = url;
    for (int hop = 0; hop <= kMaxRedirects; ++hop) {
        page.final_url = cur;
        if (cur.compare(0, 8, "https://") != 0 || !updater::is_safe_update_url(cur) || !ai::is_public_http_url(cur, true)) {
            page.outcome = Outcome::Retry;  // cannot tell a private name from a failed lookup: skip it, ask again next run
            return page;
        }
        std::vector<std::string> args = {"curl", "--silent", "--fail", "--proto", "=https", "--max-time", "8", "--connect-timeout", "5",
                                         "--max-filesize", std::to_string(max_bytes), "--user-agent", user_agent,
                                         "-H", "Accept: text/html,image/*;q=0.8,*/*;q=0.5"};
        if (ranged) { args.push_back("--range"); args.push_back("0-" + std::to_string(max_bytes - 1)); }
        // No cookie options and no --referer: curl sends neither. The marker after the body carries status + redirect.
        args.push_back("-w");
        args.push_back("\n__HXI__%{http_code} %{redirect_url}");
        args.push_back(cur);
        std::string out;
        int code = -1;
        updater::detail::run_argv(args, &out, &code);
        const size_t mark = out.rfind("\n__HXI__");
        if (mark == std::string::npos) {  // curl printed nothing: no answer at all
            const bool network = code == -1 || code == 5 || code == 6 || code == 7 || code == 28 || code == 127;
            page.outcome = network ? Outcome::Retry : Outcome::Failed;
            return page;
        }
        const std::string info = out.substr(mark + 8);
        out.erase(mark);
        const int status = std::atoi(info.c_str());
        const size_t sp = info.find(' ');
        std::string next = sp == std::string::npos ? "" : info.substr(sp + 1);
        while (!next.empty() && (next.back() == '\n' || next.back() == '\r')) next.pop_back();
        if (status >= 300 && status < 400 && !next.empty()) {
            cur = next;
            continue;
        }
        if (code == 0 && (status == 200 || status == 206) && out.size() <= max_bytes) {
            page.got = true;
            page.body = std::move(out);
            return page;
        }
        page.outcome = Outcome::Failed;
        return page;
    }
    page.outcome = Outcome::Failed;  // too many redirects
    return page;
}

}  // namespace detail

// Looks for the icon of https://<host>/: the page's <link rel=icon ...> first (largest raster up to 192 px), then
// /favicon.ico. Only images with a readable PNG/GIF/ICO/JPEG header of a sane size are returned; the caller decodes
// them with GdkPixbuf on the UI thread.
inline Result fetch_icon(const std::string& host, const std::string& user_agent) {
    Result res;
    if (!favicon_cache::valid_host(host)) return res;
    const std::string origin = "https://" + host + "/";
    const detail::Page page = detail::get(origin, user_agent, kMaxHtmlBytes, true);
    if (page.outcome == Outcome::Retry) {
        res.outcome = Outcome::Retry;
        return res;
    }
    std::vector<std::string> candidates;
    if (page.got) candidates = favicon_cache::icon_candidates(page.body, page.final_url);
    const std::string ico = origin + "favicon.ico";
    if (std::find(candidates.begin(), candidates.end(), ico) == candidates.end()) candidates.push_back(ico);
    if (candidates.size() > 3) candidates.resize(3);
    bool unreachable = false;
    for (const auto& url : candidates) {
        detail::Page img = detail::get(url, user_agent, favicon_cache::kMaxIconBytes, false);
        if (img.outcome == Outcome::Retry) { unreachable = true; continue; }
        int w = 0, h = 0;
        if (img.got && favicon_cache::image_dims(img.body, w, h)) {
            res.outcome = Outcome::Icon;
            res.bytes = std::move(img.body);
            return res;
        }
    }
    res.outcome = unreachable && !page.got ? Outcome::Retry : Outcome::Failed;
    return res;
}

}  // namespace horeyeus::favicon_fetch
