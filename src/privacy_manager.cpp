#include "privacy_manager.hpp"

#include "js_payloads.hpp"
#include "platform.hpp"
#if defined(__linux__)
  #include "gtk_webkit_abi.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace prowseir {

namespace {

std::string lower_str(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim_dot(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == '.' || std::isspace(static_cast<unsigned char>(s[i])))) ++i;
    size_t j = s.size();
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    return lower_str(s.substr(i, j - i));
}

bool host_matches_suffix(const std::string& host, const std::string& suffix) {
    if (host == suffix) return true;
    if (host.size() > suffix.size() &&
        host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0 &&
        host[host.size() - suffix.size() - 1] == '.') {
        return true;
    }
    return false;
}

void copy_dir_recursive_safe(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (!fs::exists(src, ec)) return;
    fs::create_directories(dst, ec);
    for (const auto& entry : fs::recursive_directory_iterator(src, fs::directory_options::skip_permission_denied, ec)) {
        auto rel = fs::relative(entry.path(), src, ec);
        if (ec) continue;
        fs::path target = dst / rel;
        if (entry.is_directory(ec)) {
            fs::create_directories(target, ec);
        } else if (entry.is_regular_file(ec)) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, ec);
        }
    }
}

} // namespace

PrivacyManager::PrivacyManager() = default;

PrivacyManager::~PrivacyManager() {
    shutdown_and_delete_cache();
}

bool PrivacyManager::init_directories(const std::string& custom_saved_dir) {
    cleaned_up_ = false;
    const long long pid = platform::current_pid();
    fs::path tmp_root = platform::temp_root_dir();
    session_dir_ = (tmp_root / ("prowseir-base-session-" + std::to_string(pid))).string();
    cache_dir_ = (fs::path(session_dir_) / "cache").string();
    data_dir_ = (fs::path(session_dir_) / "data").string();
    cookie_db_path_ = (fs::path(data_dir_) / "cookies.sqlite").string();

    if (!custom_saved_dir.empty()) {
        saved_dir_ = custom_saved_dir;
    } else {
        saved_dir_ = (fs::path(platform::user_data_dir("prowseir-base")) / "saved_data").string();
    }

    std::error_code ec;
    fs::remove_all(session_dir_, ec);
    fs::create_directories(cache_dir_, ec);
    fs::create_directories(data_dir_, ec);

    // If the user previously ran `:s`, restore saved browsing data (cookies, storage, trackers, tabs).
    // Note: cache is NEVER saved or restored.
    fs::path saved_webkit_data = fs::path(saved_dir_) / "webkit_data";
    if (fs::exists(saved_webkit_data, ec)) {
        copy_dir_recursive_safe(saved_webkit_data, data_dir_);
        stats_.session_saved = true;
    }

    // Restore saved trackers log if present
    {
        std::ifstream tin(fs::path(saved_dir_) / "trackers.txt");
        std::string line;
        while (std::getline(tin, line)) {
            if (!line.empty()) observed_trackers_.insert(line);
        }
        stats_.observed_trackers = observed_trackers_.size();
    }

    // Restore saved open tabs if present
    {
        std::ifstream in(fs::path(saved_dir_) / "tabs.txt");
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty()) restored_tabs_.push_back(line);
        }
    }

    return true;
}

void PrivacyManager::attach_webkit(WebKitWebContext* ctx, WebKitWebsiteDataManager* wdm) {
#if defined(__linux__)
    web_ctx_ = ctx;
    wdm_ = wdm;
    if (wdm_) {
        cookie_mgr_ = webkit_website_data_manager_get_cookie_manager(wdm_);
    } else if (web_ctx_) {
        cookie_mgr_ = webkit_web_context_get_cookie_manager(web_ctx_);
    }
    if (cookie_mgr_) {
        webkit_cookie_manager_set_persistent_storage(
            cookie_mgr_, cookie_db_path_.c_str(), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
        webkit_cookie_manager_set_accept_policy(cookie_mgr_, WEBKIT_COOKIE_POLICY_ACCEPT_ALWAYS);
    }
#else
    (void)ctx;
    (void)wdm;
#endif
}

bool PrivacyManager::is_tracker_domain(const std::string& raw_host) {
    const std::string host = trim_dot(raw_host);
    if (host.empty()) return false;

    static const std::vector<std::string> kTrackerDomains = {
        "doubleclick.net", "google-analytics.com", "googletagmanager.com",
        "googlesyndication.com", "googleadservices.com", "adservice.google.com",
        "facebook.net", "connect.facebook.net", "pixel.facebook.com",
        "analytics.tiktok.com", "ads.tiktok.com", "ads-twitter.com", "analytics.twitter.com",
        "t.co", "amazon-adsystem.com", "criteo.com", "criteo.net",
        "taboola.com", "outbrain.com", "scorecardresearch.com", "quantserve.com",
        "hotjar.com", "hotjar.io", "mixpanel.com", "segment.io", "segment.com",
        "amplitude.com", "fullstory.com", "clarity.ms", "bat.bing.com",
        "adroll.com", "pubmatic.com", "rubiconproject.com", "adnxs.com", "openx.net",
        "casalemedia.com", "demdex.net", "omtrdc.net", "bluekai.com", "krxd.net",
        "rlcdn.com", "tapad.com", "exelator.com", "mathtag.com", "adsrvr.org",
        "bidswitch.net", "sharethrough.com", "indexww.com", "33across.com",
        "mc.yandex.ru", "hubspot.com", "hs-analytics.net", "hs-scripts.com",
        "intercom.io", "pardot.com", "marketo.net", "mktoresp.com",
        "licdn.com", "px.ads.linkedin.com", "ct.pinterest.com", "sc-static.net",
        "tr.snapchat.com", "branch.io", "appsflyer.com", "braze.com",
        "mouseflow.com", "crazyegg.com", "optimizely.com", "newrelic.com",
        "nr-data.net", "chartbeat.com", "chartbeat.net", "parsely.com",
        "comscore.com", "moatads.com", "doubleverify.com", "adsafeprotected.com",
        "teads.tv", "smartadserver.com", "zemanta.com", "revcontent.com",
        "mgid.com", "zedo.com", "yieldmo.com", "triplelift.com", "spotxchange.com"
    };

    for (const auto& td : kTrackerDomains) {
        if (host_matches_suffix(host, td)) return true;
    }

    static const std::vector<std::string> kPrefixes = {
        "ads.", "ad.", "adserver.", "analytics.", "telemetry.", "tracker.",
        "tracking.", "pixel.", "metrics.", "beacon.", "tag.", "stats."
    };
    for (const auto& p : kPrefixes) {
        if (host.rfind(p, 0) == 0) return true;
    }
    return false;
}

bool PrivacyManager::is_tracker_cookie(const std::string& domain, const std::string& cookie_name) {
    if (is_tracker_domain(domain)) return true;
    const std::string n = lower_str(cookie_name);
    static const std::vector<std::string> kExact = {
        "_ga", "_gid", "_gat", "_fbp", "_fbc", "fr", "ide", "nid", "dsid",
        "test_cookie", "muc_ads", "personalization_id", "guest_id_ads",
        "guest_id_marketing", "anj", "uuid2", "bkdc", "bku", "tuuid", "tuuid_lu",
        "demdex", "dpm", "everest_g_v2", "kuid", "uid", "c_user_ads", "_uetsid",
        "_uetvid", "_clck", "_clsk", "_tt_enable_cookie", "_ttp", "m_pixel_ratio"
    };
    for (const auto& e : kExact) {
        if (n == e) return true;
    }
    static const std::vector<std::string> kPrefix = {
        "_ga_", "_gat_", "_gcl_", "_hj", "_uet", "_tt_", "ajs_", "mp_", "amp_",
        "__utm", "utm_", "hubspot", "__hs", "intercom-", "crto_", "optimizely",
        "fs_", "mixpanel", "s_cc", "s_sq", "s_vi", "_pin_unauth", "_scid", "_rdt_uuid"
    };
    for (const auto& p : kPrefix) {
        if (n.rfind(p, 0) == 0) return true;
    }
    return false;
}

void PrivacyManager::observe_third_party_hosts(const std::vector<std::string>& hosts) {
    for (const auto& h : hosts) {
        if (is_tracker_domain(h)) {
            observed_trackers_.insert(trim_dot(h));
        }
    }
    stats_.observed_trackers = observed_trackers_.size();
}

void PrivacyManager::record_history(const std::string& url) {
    if (url.empty() || url.rfind("about:", 0) == 0) return;
    if (!history_.empty() && history_.back() == url) return;
    history_.push_back(url);
    if (history_.size() > 500) history_.erase(history_.begin());
}

void PrivacyManager::save_all_browsing_data(const std::vector<std::string>& open_tabs,
                                            std::function<void(const std::string& status)> on_done) {
    std::error_code ec;
    fs::create_directories(saved_dir_, ec);

    // 1. Copy WebKit persistent data directory (cookies.sqlite, localStorage, IndexedDB, etc.)
    //    NEVER copies cache_dir_ — cache is always auto-deleted on close!
    fs::path dst_webkit = fs::path(saved_dir_) / "webkit_data";
    fs::remove_all(dst_webkit, ec);
    copy_dir_recursive_safe(data_dir_, dst_webkit);

    // 2. Save trackers list
    {
        std::ofstream out(fs::path(saved_dir_) / "trackers.txt", std::ios::trunc);
        for (const auto& t : observed_trackers_) out << t << "\n";
    }

    // 3. Save history
    {
        std::ofstream out(fs::path(saved_dir_) / "history.txt", std::ios::trunc);
        for (const auto& u : history_) out << u << "\n";
    }

    // 4. Save open tabs
    size_t saved_tabs = 0;
    {
        std::ofstream out(fs::path(saved_dir_) / "tabs.txt", std::ios::trunc);
        for (const auto& u : open_tabs) {
            if (!u.empty()) {
                out << u << "\n";
                ++saved_tabs;
            }
        }
    }

    stats_.session_saved = true;

#if defined(__linux__)
    if (!cookie_mgr_) {
        if (on_done) {
            on_done("SAVED ALL DATA (" + std::to_string(observed_trackers_.size()) +
                    " trackers, " + std::to_string(saved_tabs) + " tabs) -> " + saved_dir_ +
                    " [cache still auto-deletes on close]");
        }
        return;
    }

    struct SaveCtx {
        PrivacyManager* self;
        size_t saved_tabs;
        std::function<void(const std::string&)> cb;
    };
    auto* ctx = new SaveCtx{this, saved_tabs, std::move(on_done)};

    webkit_cookie_manager_get_all_cookies(
        cookie_mgr_, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* c = static_cast<SaveCtx*>(user_data);
            GError* err = nullptr;
            GList* cookies = webkit_cookie_manager_get_all_cookies_finish(
                reinterpret_cast<WebKitCookieManager*>(source), res, &err);
            size_t count = 0;
            size_t trk_cookies = 0;
            if (!err) {
                std::ofstream cout(fs::path(c->self->saved_dir_) / "cookies_export.tsv", std::ios::trunc);
                cout << "domain\tname\tpath\tsecure\thttp_only\tis_tracker\tvalue\n";
                for (GList* it = cookies; it != nullptr; it = it->next) {
                    auto* ck = static_cast<SoupCookie*>(it->data);
                    if (!ck) continue;
                    const char* dom = soup_cookie_get_domain(ck);
                    const char* name = soup_cookie_get_name(ck);
                    const char* path = soup_cookie_get_path(ck);
                    const char* val = soup_cookie_get_value(ck);
                    bool is_trk = PrivacyManager::is_tracker_cookie(dom ? dom : "", name ? name : "");
                    if (is_trk) ++trk_cookies;
                    cout << (dom ? dom : "") << '\t'
                         << (name ? name : "") << '\t'
                         << (path ? path : "/") << '\t'
                         << (soup_cookie_get_secure(ck) ? "1" : "0") << '\t'
                         << (soup_cookie_get_http_only(ck) ? "1" : "0") << '\t'
                         << (is_trk ? "1" : "0") << '\t'
                         << (val ? val : "") << '\n';
                    soup_cookie_free(ck);
                    ++count;
                }
                g_list_free(cookies);
            } else {
                g_error_free(err);
            }
            c->self->stats_.cookie_count = count;
            if (c->cb) {
                std::ostringstream msg;
                msg << "SAVED ALL DATA: " << count << " cookies (" << trk_cookies << " tracker), "
                    << c->self->observed_trackers_.size() << " tracker hosts, "
                    << c->saved_tabs << " tabs -> " << c->self->saved_dir_
                    << " (cache still auto-deletes on close)";
                c->cb(msg.str());
            }
            delete c;
        },
        ctx);
#else
    if (on_done) {
        on_done("SAVED ALL DATA (" + std::to_string(observed_trackers_.size()) +
                " trackers, " + std::to_string(saved_tabs) + " tabs) -> " + saved_dir_ +
                " [cache still auto-deletes on close]");
    }
#endif
}

void PrivacyManager::remove_trackers(const std::vector<WebKitWebView*>& views,
                                     std::function<void(const std::string& status)> on_done) {
    stats_.tracker_blocking_active = true;
    const size_t cleared_hosts = observed_trackers_.size();
    observed_trackers_.clear();
    stats_.observed_trackers = 0;

    std::error_code ec;
    fs::remove(fs::path(saved_dir_) / "trackers.txt", ec);

#if defined(__linux__)
    for (WebKitWebView* v : views) {
        if (v) {
            webkit_web_view_evaluate_javascript(v, kStripDomTrackersScript, -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
    }
    if (wdm_) {
        webkit_website_data_manager_set_itp_enabled(wdm_, 1);
    }
    if (cookie_mgr_) {
        webkit_cookie_manager_set_accept_policy(cookie_mgr_, WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    }

    if (wdm_) {
        webkit_website_data_manager_fetch(
            wdm_,
            static_cast<WebKitWebsiteDataTypes>(
                WEBKIT_WEBSITE_DATA_LOCAL_STORAGE | WEBKIT_WEBSITE_DATA_SESSION_STORAGE |
                WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES | WEBKIT_WEBSITE_DATA_ITP),
            nullptr,
            [](GObject* source, GAsyncResult* res, gpointer) {
                auto* mgr = reinterpret_cast<WebKitWebsiteDataManager*>(source);
                GError* err = nullptr;
                GList* items = webkit_website_data_manager_fetch_finish(mgr, res, &err);
                if (err) { g_error_free(err); return; }
                GList* to_remove = nullptr;
                for (GList* it = items; it != nullptr; it = it->next) {
                    auto* d = static_cast<WebKitWebsiteData*>(it->data);
                    const char* name = d ? webkit_website_data_get_name(d) : nullptr;
                    if (name && PrivacyManager::is_tracker_domain(name)) {
                        to_remove = g_list_append(to_remove, d);
                    }
                }
                if (to_remove) {
                    webkit_website_data_manager_remove(
                        mgr,
                        static_cast<WebKitWebsiteDataTypes>(
                            WEBKIT_WEBSITE_DATA_LOCAL_STORAGE | WEBKIT_WEBSITE_DATA_SESSION_STORAGE |
                            WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES | WEBKIT_WEBSITE_DATA_ITP),
                        to_remove, nullptr, nullptr, nullptr);
                    g_list_free(to_remove);
                }
                for (GList* it = items; it != nullptr; it = it->next) {
                    if (it->data) webkit_website_data_unref(static_cast<WebKitWebsiteData*>(it->data));
                }
                g_list_free(items);
            },
            nullptr);
    }

    if (!cookie_mgr_) {
        if (on_done) {
            on_done("TRACKERS REMOVED: cleared " + std::to_string(cleared_hosts) +
                    " tracker hosts + DOM trackers; ITP & 3rd-party blocking ON.");
        }
        return;
    }

    struct RtCtx {
        PrivacyManager* self;
        size_t cleared_hosts;
        std::function<void(const std::string&)> cb;
    };
    auto* ctx = new RtCtx{this, cleared_hosts, std::move(on_done)};

    webkit_cookie_manager_get_all_cookies(
        cookie_mgr_, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* c = static_cast<RtCtx*>(user_data);
            auto* cm = reinterpret_cast<WebKitCookieManager*>(source);
            GError* err = nullptr;
            GList* cookies = webkit_cookie_manager_get_all_cookies_finish(cm, res, &err);
            size_t removed_cookies = 0;
            size_t kept_cookies = 0;
            if (!err) {
                for (GList* it = cookies; it != nullptr; it = it->next) {
                    auto* ck = static_cast<SoupCookie*>(it->data);
                    if (!ck) continue;
                    const char* dom = soup_cookie_get_domain(ck);
                    const char* name = soup_cookie_get_name(ck);
                    if (PrivacyManager::is_tracker_cookie(dom ? dom : "", name ? name : "")) {
                        webkit_cookie_manager_delete_cookie(cm, ck, nullptr, nullptr, nullptr);
                        ++removed_cookies;
                    } else {
                        ++kept_cookies;
                    }
                    soup_cookie_free(ck);
                }
                g_list_free(cookies);
            } else {
                g_error_free(err);
            }
            c->self->stats_.cookie_count = kept_cookies;
            if (c->cb) {
                std::ostringstream msg;
                msg << "TRACKERS REMOVED (:rt): purged " << removed_cookies
                    << " tracker cookies & " << c->cleared_hosts
                    << " tracker hosts (" << kept_cookies
                    << " non-tracker cookies kept) | ITP + 3P block ON";
                c->cb(msg.str());
            }
            delete c;
        },
        ctx);
#else
    (void)views;
    if (on_done) {
        on_done("TRACKERS REMOVED (:rt): cleared " + std::to_string(cleared_hosts) +
                " tracker hosts + DOM trackers; strict tracker blocking ON.");
    }
#endif
}

void PrivacyManager::remove_all_cookies(const std::vector<WebKitWebView*>& views,
                                        std::function<void(const std::string& status)> on_done) {
#if defined(__linux__)
    for (WebKitWebView* v : views) {
        if (v) {
            webkit_web_view_evaluate_javascript(v, kClearDocCookiesScript, -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
    }
    if (cookie_mgr_) {
        webkit_cookie_manager_delete_all_cookies(cookie_mgr_);
    }
    if (wdm_) {
        webkit_website_data_manager_clear(wdm_, WEBKIT_WEBSITE_DATA_COOKIES, 0, nullptr, nullptr, nullptr);
    }
#else
    (void)views;
#endif

    std::error_code ec;
    fs::remove(fs::path(saved_dir_) / "cookies_export.tsv", ec);
    fs::remove(fs::path(saved_dir_) / "webkit_data/cookies.sqlite", ec);
    fs::remove(fs::path(saved_dir_) / "webkit_data/cookies.sqlite-wal", ec);
    fs::remove(fs::path(saved_dir_) / "webkit_data/cookies.sqlite-shm", ec);

    size_t prev = stats_.cookie_count;
    stats_.cookie_count = 0;

    if (on_done) {
        std::ostringstream msg;
        msg << "ALL COOKIES REMOVED (:rc): purged all cookies across every domain"
            << (prev > 0 ? " (previously " + std::to_string(prev) + ")" : "") << ".";
        on_done(msg.str());
    }
}

void PrivacyManager::refresh_cookie_count(std::function<void(size_t count)> on_count) {
#if defined(__linux__)
    if (!cookie_mgr_) {
        if (on_count) on_count(0);
        return;
    }
    struct CountCtx {
        PrivacyManager* self;
        std::function<void(size_t)> cb;
    };
    auto* ctx = new CountCtx{this, std::move(on_count)};
    webkit_cookie_manager_get_all_cookies(
        cookie_mgr_, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* c = static_cast<CountCtx*>(user_data);
            GError* err = nullptr;
            GList* cookies = webkit_cookie_manager_get_all_cookies_finish(
                reinterpret_cast<WebKitCookieManager*>(source), res, &err);
            size_t cnt = 0;
            if (!err) {
                for (GList* it = cookies; it != nullptr; it = it->next) {
                    if (it->data) soup_cookie_free(static_cast<SoupCookie*>(it->data));
                    ++cnt;
                }
                g_list_free(cookies);
            } else {
                g_error_free(err);
            }
            c->self->stats_.cookie_count = cnt;
            if (c->cb) c->cb(cnt);
            delete c;
        },
        ctx);
#else
    if (on_count) on_count(stats_.cookie_count);
#endif
}

void PrivacyManager::purge_cache_now() {
#if defined(__linux__)
    if (web_ctx_) {
        webkit_web_context_clear_cache(web_ctx_);
    }
    if (wdm_) {
        webkit_website_data_manager_clear(wdm_, WEBKIT_WEBSITE_DATA_ALL_CACHES, 0, nullptr, nullptr, nullptr);
    }
#endif
    std::error_code ec;
    if (!cache_dir_.empty() && fs::exists(cache_dir_, ec)) {
        for (const auto& entry : fs::directory_iterator(cache_dir_, ec)) {
            fs::remove_all(entry.path(), ec);
        }
    }
}

void PrivacyManager::shutdown_and_delete_cache() {
    if (cleaned_up_) return;
    cleaned_up_ = true;

    purge_cache_now();

    std::error_code ec;
    if (!cache_dir_.empty()) {
        fs::remove_all(cache_dir_, ec);
    }
    if (!session_dir_.empty() && session_dir_.find("prowseir-base-session-") != std::string::npos) {
        fs::remove_all(session_dir_, ec);
    }
}

} // namespace prowseir
