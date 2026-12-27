#pragma once
// "Stay signed in", the Linux side (by roman a. s. arco): fills the shared cookie store from kept_cookies.tsv
// before the first page, and stores the cookies of the listed sites again. Only the shared store is passed in:
// isolated and Tor tabs have their own and never take part. With Tor for the whole browser nothing is read,
// stored or deleted. All calls run on the GTK main thread.

#include "gtk_webkit_abi.hpp"
#include "kept_cookies.hpp"

#include <chrono>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace horeyeus::gtk_kept {

// What this window knows about the file.
struct Session {
    kept_cookies::Store base;    // per site, the cookies this window last read or wrote
    bool loading = false;        // the start is not finished: nothing is stored yet
    bool old_copy = false;       // the cookie files of an "Always save data" copy go after the next good store
    gint64 last_page_store = 0;
};
inline Session& session() {
    static Session s;
    return s;
}

// The live cookie store, as plain values and as the objects WebKit handed over (same order).
struct Live {
    std::vector<kept_cookies::Cookie> cookies;
    std::vector<SoupCookie*> raw;
    Live() = default;
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    ~Live() {
        for (SoupCookie* c : raw) soup_cookie_free(c);
    }
};

inline void fetch(WebKitCookieManager* cm, std::function<void(bool ok, const Live&)> done) {
    struct Ctx { WebKitCookieManager* cm; std::function<void(bool, const Live&)> done; };
    webkit_cookie_manager_get_all_cookies(cm, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
        std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
        GError* err = nullptr;
        GList* list = webkit_cookie_manager_get_all_cookies_finish(ctx->cm, res, &err);
        Live live;
        const auto text = [](const char* s) { return std::string(s ? s : ""); };
        for (GList* l = list; l; l = l->next) {
            auto* ck = static_cast<SoupCookie*>(l->data);
            kept_cookies::Cookie c;
            c.name = text(soup_cookie_get_name(ck));
            c.value = text(soup_cookie_get_value(ck));
            c.domain = text(soup_cookie_get_domain(ck));
            c.path = text(soup_cookie_get_path(ck));
            if (GDateTime* when = soup_cookie_get_expires(ck)) {
                const gint64 unix_s = g_date_time_to_unix(when);
                c.expires = unix_s > 0 ? static_cast<int64_t>(unix_s) : 1;
            }
            c.secure = soup_cookie_get_secure(ck) != 0;
            c.http_only = soup_cookie_get_http_only(ck) != 0;
            const int same_site = static_cast<int>(soup_cookie_get_same_site_policy(ck));
            c.same_site = same_site >= 0 && same_site <= 2 ? same_site : 1;
            live.cookies.push_back(std::move(c));
            live.raw.push_back(ck);
        }
        g_list_free(list);
        const bool ok = err == nullptr;
        if (err) g_error_free(err);
        ctx->done(ok, live);
    }, new Ctx{cm, std::move(done)});
}

inline void add_cookie(WebKitCookieManager* cm, const kept_cookies::Cookie& c, std::function<void()> done) {
    SoupCookie* ck = soup_cookie_new(c.name.c_str(), c.value.c_str(), c.domain.c_str(), c.path.c_str(), -1);
    if (!ck) { done(); return; }
    if (c.expires > 0) {
        constexpr int64_t kLast = 253402300799;  // the end of the year 9999
        if (GDateTime* when = g_date_time_new_from_unix_utc(c.expires < kLast ? c.expires : kLast)) {
            soup_cookie_set_expires(ck, when);
            g_date_time_unref(when);
        }
    }
    soup_cookie_set_secure(ck, c.secure ? 1 : 0);
    soup_cookie_set_http_only(ck, c.http_only ? 1 : 0);
    // libsoup refuses "SameSite=None" on a cookie that is not Secure.
    const int same_site = c.same_site == 0 && !c.secure ? 1 : c.same_site;
    soup_cookie_set_same_site_policy(ck, static_cast<SoupSameSitePolicy>(same_site));
    struct Ctx { WebKitCookieManager* cm; std::function<void()> done; };
    webkit_cookie_manager_add_cookie(cm, ck, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
        std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
        GError* err = nullptr;
        webkit_cookie_manager_add_cookie_finish(ctx->cm, res, &err);
        if (err) g_error_free(err);
        ctx->done();
    }, new Ctx{cm, std::move(done)});
    soup_cookie_free(ck);
}

// Runs the main loop until `done`, at most 2 seconds. The callbacks own their state, so a late one is harmless.
inline void wait_for(const std::shared_ptr<bool>& done) {
    const gint64 deadline = g_get_monotonic_time() + 2000000;
    while (g_get_monotonic_time() < deadline && !*done) {
        if (!g_main_context_iteration(nullptr, 0)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// Stores the cookies of the listed sites. `wait` holds the caller until that is done (at closing).
inline void store(WebKitCookieManager* cm, const UserConfig& cfg, const std::string& saved_dir, bool wait) {
    if (!cm || saved_dir.empty() || cfg.tor_whole_browser || session().loading) return;
    std::error_code ec;
    const auto list = kept_cookies::list_on_disk(saved_dir, cfg.config_path(), cfg.cookie_keep_sites);
    if (!list || (list->empty() && !std::filesystem::exists(kept_cookies::file_in(saved_dir), ec))) return;
    auto done = std::make_shared<bool>(false);
    const unsigned generation = kept_cookies::generation();
    const std::string config_path = cfg.config_path(), fallback = cfg.cookie_keep_sites;
    fetch(cm, [saved_dir, config_path, fallback, generation, done](bool ok, const Live& live) {
        *done = true;
        if (!ok || generation != kept_cookies::generation()) return;
        Session& s = session();
        if (!kept_cookies::store_now(saved_dir, config_path, fallback, live.cookies, s.base,
                                     static_cast<int64_t>(std::time(nullptr))))
            return;
        if (s.old_copy) {
            kept_cookies::remove_saved_cookie_files(saved_dir);
            s.old_copy = false;
        }
    });
    if (wait) wait_for(done);
}

// At the start, before the first page: the kept cookies go into the live store, and what must not sign the user in
// (kept_cookies::plan_start) leaves it. With no site chosen this only drops an old cookie copy. Waits at most 2 seconds.
inline void load(WebKitCookieManager* cm, const UserConfig& cfg, const std::string& saved_dir) {
    if (!cm || saved_dir.empty() || cfg.tor_whole_browser) return;
    const auto list = kept_cookies::list_on_disk(saved_dir, cfg.config_path(), cfg.cookie_keep_sites);
    if (!list) return;
    std::error_code ec;
    kept_cookies::StartFacts facts;
    facts.cookie_copy = std::filesystem::exists(std::filesystem::path(saved_dir) / "webkit_data" / "cookies.sqlite", ec);
    facts.tabs_file = std::filesystem::exists(std::filesystem::path(saved_dir) / "tabs.txt", ec);
    if (list->empty() && (!facts.cookie_copy || facts.tabs_file)) return;
    const auto text = kept_cookies::read_text(kept_cookies::file_in(saved_dir));
    if (!text) return;
    const std::vector<std::string> sites = *list;
    const kept_cookies::Store file =
        kept_cookies::without_expired(kept_cookies::parse(*text), static_cast<int64_t>(std::time(nullptr)));
    session().loading = true;
    auto done = std::make_shared<bool>(false);
    const UserConfig settings = cfg;
    fetch(cm, [cm, settings, saved_dir, sites, file, facts, done](bool ok, const Live& live) {
        if (!ok) { session().loading = false; *done = true; return; }
        const kept_cookies::StartPlan plan = kept_cookies::plan_start(file, live.cookies, sites, facts);
        auto pending = std::make_shared<int>(1);
        const bool old_copy = plan.old_copy;
        // Once every change is in: remember what the store holds now for the sites the file knows.
        const std::function<void()> step = [cm, settings, saved_dir, sites, file, old_copy, done, pending]() {
            if (--*pending > 0) return;
            if (sites.empty()) {  // store() does nothing without a list, so the old copy's files go here
                kept_cookies::remove_saved_cookie_files(saved_dir);
                session().loading = false;
                *done = true;
                return;
            }
            fetch(cm, [cm, settings, saved_dir, sites, file, old_copy, done](bool read, const Live& after) {
                Session& s = session();
                s.loading = false;
                *done = true;
                if (!read) return;
                const kept_cookies::Store mine = kept_cookies::by_site(after.cookies, sites, static_cast<int64_t>(std::time(nullptr)));
                for (const std::string& site : sites)
                    if (file.sites.count(site)) s.base.sites[site] = kept_cookies::cookies_of(mine, site);
                s.old_copy = old_copy;
                if (old_copy) store(cm, settings, saved_dir, false);
            });
        };
        for (const kept_cookies::Cookie& gone : plan.remove) {
            for (std::size_t i = 0; i < live.cookies.size(); ++i) {
                if (!kept_cookies::same_cookie(live.cookies[i], gone)) continue;
                ++*pending;
                struct Ctx { WebKitCookieManager* cm; std::function<void()> done; };
                webkit_cookie_manager_delete_cookie(cm, live.raw[i], nullptr, +[](GObject*, GAsyncResult* r, gpointer d) {
                    std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
                    GError* err = nullptr;
                    webkit_cookie_manager_delete_cookie_finish(ctx->cm, r, &err);
                    if (err) g_error_free(err);
                    ctx->done();
                }, new Ctx{cm, step});
            }
        }
        for (const kept_cookies::Cookie& c : plan.add) {
            ++*pending;
            add_cookie(cm, c, step);
        }
        step();
    });
    wait_for(done);
}

// A page finished loading: store when it belongs to a listed site, at most once in 30 seconds.
inline void page_loaded(WebKitCookieManager* cm, const UserConfig& cfg, const std::string& saved_dir, const std::string& url) {
    Session& s = session();
    const gint64 now = g_get_monotonic_time();
    if (!cm || cfg.tor_whole_browser || s.loading || (s.last_page_store != 0 && now - s.last_page_store < 30000000)) return;
    const auto list = kept_cookies::list_on_disk(saved_dir, cfg.config_path(), cfg.cookie_keep_sites);
    if (!list || kept_cookies::site_for(PrivacyManager::extract_site_host(url), *list).empty()) return;
    s.last_page_store = now;
    store(cm, cfg, saved_dir, false);
}

// ==================== THE LIST, AS THE WINDOW CHANGES IT ====================
inline bool is_on(UserConfig& cfg, PrivacyManager& pm, const std::string& site) {
    return kept_cookies::is_on(cfg, pm, cfg.config_path(), site);
}

// Switches a site on or off and returns the message for the user.
inline std::string set_site(UserConfig& cfg, PrivacyManager& pm, WebKitCookieManager* cm, const std::string& site, bool on) {
    if (!kept_cookies::set_site(cfg, pm, cfg.config_path(), site, on))
        return "The list could not be saved. Nothing was changed.";
    if (!on) return "PEROW forgets your sign-in on " + site + " when this window closes.";
    session().base.sites.erase(site);  // store it as it is now
    store(cm, cfg, pm.saved_dir(), false);
    return "You stay signed in on " + site + ", also after closing PEROW.";
}

inline std::string clear_list(UserConfig& cfg, PrivacyManager& pm) {
    if (!kept_cookies::clear_list(cfg, pm, cfg.config_path())) return "The list could not be saved. Nothing was changed.";
    return "The list is empty. You are signed out everywhere when this window closes.";
}

// A whole new list at once ("cfg_cookie_keep:").
inline void replace_list(UserConfig& cfg, PrivacyManager& pm, WebKitCookieManager* cm, const std::string& raw) {
    kept_cookies::adopt_list(cfg, cfg.config_path());
    pm.refresh_saved_sites();
    const std::vector<std::string> before = kept_cookies::sites(cfg.cookie_keep_sites, pm.saved_sites());
    const std::vector<std::string> after = kept_cookies::sites(UserConfig::sanitize_cookie_keep_sites(raw), {});
    for (const std::string& site : before)
        if (!kept_cookies::listed(after, site)) set_site(cfg, pm, cm, site, false);
    for (const std::string& site : after)
        if (!kept_cookies::listed(before, site)) set_site(cfg, pm, cm, site, true);
}

// "Delete browsing data": the listed sites are stored as signed out, then as they are.
inline void forget_all(const UserConfig& cfg, const std::string& saved_dir) {
    const auto list = kept_cookies::list_on_disk(saved_dir, cfg.config_path(), cfg.cookie_keep_sites);
    if (!list || list->empty()) { kept_cookies::remove_file(saved_dir); return; }
    kept_cookies::drop_cookies(saved_dir, *list, true);
    session().base.sites.clear();
}

// "Delete browsing data for <site>": the same for one site.
inline void forget_site(const UserConfig& cfg, const std::string& saved_dir, const std::string& site) {
    const auto list = kept_cookies::list_on_disk(saved_dir, cfg.config_path(), cfg.cookie_keep_sites);
    if (!list || !kept_cookies::listed(*list, site)) return;
    kept_cookies::drop_cookies(saved_dir, {site}, true);
    session().base.sites.erase(site);
}

}  // namespace horeyeus::gtk_kept
