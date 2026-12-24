#pragma once
// Declares PrivacyManager: session directories, tracker and cookie cleanup, history and per-site saved data.

#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>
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

// ==================== PRIVACY MANAGER ====================
class PrivacyManager {
public:
    PrivacyManager();
    ~PrivacyManager();

    // Initializes ephemeral runtime session directories (horeyeus-base-session-*)
    // and restores saved browsing data (cookies, storage, trackers, tabs) if `:s` was previously used.
    // Cache is NEVER restored and is ALWAYS auto-deleted on close.
    bool init_directories(const std::string& custom_saved_dir = "");

    // Attaches WebKit context & data manager for live cookie/tracker/cache management.
    void attach_webkit(WebKitWebContext* ctx, WebKitWebsiteDataManager* wdm);

    // Pure classification helpers (unit-tested)
    static bool is_tracker_domain(const std::string& host);
    static bool is_tracker_cookie(const std::string& domain, const std::string& cookie_name);

    // Record observed third-party hosts and history URLs during browsing
    void observe_third_party_hosts(const std::vector<std::string>& hosts);
    void record_history(const std::string& url);
    void clear_history();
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
    std::string session_dir_;
    std::string cache_dir_;
    std::string data_dir_;
    std::string cookie_db_path_;
    std::string saved_dir_;

    WebKitWebContext* web_ctx_ = nullptr;
    WebKitWebsiteDataManager* wdm_ = nullptr;
    WebKitCookieManager* cookie_mgr_ = nullptr;

    std::set<std::string> observed_trackers_;
    std::set<std::string> saved_sites_;
    std::vector<std::string> history_;
    std::vector<std::string> restored_tabs_;
    PrivacyStats stats_;
    bool cleaned_up_ = false;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
};

} // namespace horeyeus
