#pragma once
// Declares PrivacyManager: session directories, tracker and cookie cleanup, history and per-site saved data.

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct WebKitWebsiteDataManager;
struct WebKitWebContext;
struct WebKitCookieManager;
struct WebKitWebView;

namespace horeyeus {

// ==================== PRIVACY STATS ====================
struct PrivacyStats {
    size_t observed_trackers = 0;
    size_t cookie_count = 0;
    bool session_saved = false;
    bool tracker_blocking_active = false;
};

// ==================== COOKIE GROUPING ====================
// One cookie as shown on the cookies page (a plain value type, independent of WebKit).
struct CookieRow {
    std::string domain, name, path;
    int64_t expires = 0;  // unix seconds, 0 = session cookie
    bool secure = false, http_only = false;
};

// Groups cookies by site. The site is the cookie domain lower-cased without a leading dot and without "www.";
// a subdomain is merged into the topmost parent site that is also present (a.b.example.com -> example.com when
// example.com has cookies), otherwise it keeps its own name. Sites are sorted alphabetically, cookies by name
// (then domain, path).
std::vector<std::pair<std::string, std::vector<CookieRow>>> group_cookies_by_site(const std::vector<CookieRow>& rows);

// JSON for a page to render: an array of {"site":S,"cookies":[{"domain","name","path","expires"(number),
// "secure"(bool),"httpOnly"(bool)}]} in group_cookies_by_site order. Strings are fully escaped (quotes,
// backslashes, control characters, "<", ">", "&", U+2028/2029, invalid UTF-8 -> U+FFFD), so the result is safe
// to embed in a script block.
std::string cookies_to_json(const std::vector<CookieRow>& rows);

// ==================== PRIVACY MANAGER ====================
class PrivacyManager {
public:
    PrivacyManager();
    ~PrivacyManager();

    // Initializes ephemeral runtime session directories (perow-session-*)
    // and restores saved browsing data (cookies, storage, trackers, tabs) if `:s` was previously used.
    // Cache is NEVER restored and is ALWAYS auto-deleted on close.
    bool init_directories(const std::string& custom_saved_dir = "");

    // Attaches WebKit context & data manager for live cookie/tracker/cache management.
    void attach_webkit(WebKitWebContext* ctx, WebKitWebsiteDataManager* wdm);

    // Pure classification helpers (unit-tested)
    static bool is_tracker_domain(const std::string& host);
    static bool is_tracker_cookie(const std::string& domain, const std::string& cookie_name);

    // Per-tracker block counters (memory only, never persisted). note_blocked() is called once for each blocked
    // request with the blocked host (lower-cased, leading dot ignored; empty is ignored). top_blocked(n) returns
    // up to n (domain, count) pairs, highest count first, ties alphabetical. Safe to call from any thread.
    void note_blocked(const std::string& domain);
    std::vector<std::pair<std::string, int>> top_blocked(size_t n) const;

    // Record observed third-party hosts and history URLs during browsing
    void observe_third_party_hosts(const std::vector<std::string>& hosts);
    void record_history(const std::string& url);
    void clear_history();
    // Same as record_history but with an explicit visit time (unix seconds); record_history uses the clock.
    void record_history_at(const std::string& url, int64_t visited_unix);
    // Removes every entry visited at or after `since_unix` and persists. since_unix <= 0 means all time (it
    // also removes entries with no timestamp, i.e. those loaded from an old history file). Returns the count.
    size_t clear_history_since(int64_t since_unix);
    // Removes all entries for exactly this URL and persists. Returns true if anything was removed.
    bool remove_history_entry(const std::string& url);
    // "Forget this site": removes every entry whose host equals `host` or is a subdomain of it (case-insensitive,
    // a leading "www." on either side is ignored; notexample.com is not a subdomain of example.com), persists, and
    // returns how many entries were removed. Entries without an http(s) host (file:, about:) are never touched.
    size_t remove_history_for_host(const std::string& host);
    // Export, newest first. CSV: header "url,visited_at", CRLF line ends, RFC 4180 quoting, visited_at as ISO 8601 UTC
    // ("2023-11-14T22:13:20Z") or empty when unknown. HTML: a minimal standalone page (no script, no external
    // resources); every value is escaped and only http, https and file URLs become links.
    std::string export_history_csv() const;
    std::string export_history_html() const;
    // Visit time (unix seconds) of history()[i], parallel to history(); 0 = unknown (old entry).
    int64_t history_time(size_t index) const { return index < history_times_.size() ? history_times_[index] : 0; }
    const std::vector<int64_t>& history_times() const { return history_times_; }
    // Merge imported URLs (oldest first) into the history list, de-duplicated, then persist to disk.
    // Returns how many were newly added.
    size_t import_history(const std::vector<std::string>& urls);
    void persist_history() const;
    static constexpr size_t kMaxHistory = 5000;

    // Per-site data saving (persists site cookies & localStorage across restarts; cache still auto-deletes)
    static std::string extract_site_host(const std::string& url);
    bool is_site_saved(const std::string& host_or_url) const;
    std::vector<std::string> saved_sites() const;
    bool save_site_data(const std::string& host_or_url, const std::string& local_storage_json = "");
    bool remove_saved_site(const std::string& host_or_url);
    // "Whole domain + subdomains": stores "*.<domain>", which covers the domain and every subdomain.
    bool save_site_domain(const std::string& domain);
    bool remove_saved_domain(const std::string& domain);
    size_t clear_all_saved_sites();
    // Reads saved_sites.txt again: every window is a process and changes the same file.
    void refresh_saved_sites();
    bool save_site_storage_snapshot(const std::string& host_or_url, const std::string& local_storage_json);
    std::string load_site_storage_snapshot(const std::string& host_or_url) const;
    std::string build_site_storage_restore_script(const std::string& host_or_url) const;
    bool has_saved_session() const { return stats_.session_saved; }

    // `:s` — Save ALL browsing data (cookies, storage, observed trackers, history, open tabs)
    // Cache is excluded and still auto-deleted when the browser closes.
    void save_all_browsing_data(const std::vector<std::string>& open_tabs,
                                std::function<void(const std::string& status)> on_done);

    // `:rt` — Remove trackers ONLY (tracker cookies, tracker website data, DOM tracker scripts/storage,
    // saved tracker records; enables ITP + strict tracker blocking).
    void remove_trackers(const std::vector<WebKitWebView*>& views,
                         std::function<void(const std::string& status)> on_done);

    // `:rc` — Remove ALL cookies (live cookie store, website data cookies, document.cookie, saved cookies).
    void remove_all_cookies(const std::vector<WebKitWebView*>& views,
                            std::function<void(const std::string& status)> on_done);

    // Refresh live cookie count asynchronously for toolbar status display
    void refresh_cookie_count(std::function<void(size_t count)> on_count);

    // Clear cache immediately (also called automatically on shutdown)
    void purge_cache_now();

    // Guaranteed cleanup called on close / exit: ALWAYS deletes all cache and temp runtime session files!
    void shutdown_and_delete_cache();

    // ==================== DIRECTORY AND STATE ACCESSORS ====================
    const std::string& session_dir() const { return session_dir_; }
    const std::string& cache_dir() const { return cache_dir_; }
    // Website icon database of normal tabs; it goes with the session cache on exit.
    std::string favicon_dir() const { return cache_dir_ + "/favicons"; }
    // Path given to isolated and Tor tabs: never created, so their icons stay in memory only.
    std::string private_favicon_dir() const { return cache_dir_ + "/no-favicons"; }
    const std::string& data_dir() const { return data_dir_; }
    const std::string& cookie_db_path() const { return cookie_db_path_; }
    const std::string& saved_dir() const { return saved_dir_; }
    const std::vector<std::string>& restored_tabs() const { return restored_tabs_; }
    const std::vector<std::string>& history() const { return history_; }
    const std::set<std::string>& observed_trackers() const { return observed_trackers_; }
    const PrivacyStats& stats() const { return stats_; }

private:
    bool persist_saved_sites_index() const;
    // "Keep history" (history_keep.hpp).
    std::string keep_setting() const;  // as config.ini beside saved_dir_ says now
    void keep_new_pages();             // after a visit: write what is not on disk yet, drop what is too old
    size_t drop_from_memory(const std::function<bool(const std::string&, int64_t)>& drop);
    size_t forget_history(const std::function<bool(const std::string&, int64_t)>& drop);  // memory and files
    mutable size_t unwritten_ = 0;  // this many of the newest history_ entries are not in the files yet
    std::string pruned_for_;        // the setting and the day of the last removal of old pages
    int64_t pruned_day_ = 0;
    std::string session_dir_;
    std::string cache_dir_;
    std::string data_dir_;
    std::string cookie_db_path_;
    std::string saved_dir_;

    WebKitWebContext* web_ctx_ = nullptr;
    WebKitWebsiteDataManager* wdm_ = nullptr;
    WebKitCookieManager* cookie_mgr_ = nullptr;

    mutable std::mutex blocked_mu_;
    std::map<std::string, int> blocked_counts_;
    std::set<std::string> observed_trackers_;
    std::set<std::string> saved_sites_;
    std::vector<std::string> history_;
    std::vector<int64_t> history_times_;  // parallel to history_, 0 = unknown
    std::vector<std::string> restored_tabs_;
    PrivacyStats stats_;
    bool cleaned_up_ = false;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
};

} // namespace horeyeus
