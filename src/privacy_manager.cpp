// Implements PrivacyManager: ephemeral session dirs, tracker/cookie removal, saved sites and cache deletion on exit.
#include "privacy_manager.hpp"

#include "config.hpp"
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

namespace horeyeus {

namespace {

// ==================== STRING AND FILE HELPERS ====================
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

// ==================== LIFECYCLE AND DIRECTORIES ====================
PrivacyManager::~PrivacyManager() {
    if (alive_) alive_->store(false, std::memory_order_release);
    shutdown_and_delete_cache();
}

bool PrivacyManager::init_directories(const std::string& custom_saved_dir) {
    cleaned_up_ = false;
    alive_ = std::make_shared<std::atomic<bool>>(true);
    const long long pid = platform::current_pid();
    fs::path tmp_root = platform::temp_root_dir();
    session_dir_ = (tmp_root / ("horeyeus-base-session-" + std::to_string(pid) + "-" + UserConfig::new_bridge_token().substr(0, 12))).string();
    cache_dir_ = (fs::path(session_dir_) / "cache").string();
    data_dir_ = (fs::path(session_dir_) / "data").string();
    cookie_db_path_ = (fs::path(data_dir_) / "cookies.sqlite").string();

    if (!custom_saved_dir.empty()) {
        saved_dir_ = custom_saved_dir;
    } else {
        saved_dir_ = (fs::path(platform::user_data_dir("horeyeus-base")) / "saved_data").string();
    }

    std::error_code ec;
    fs::remove_all(session_dir_, ec);
    fs::create_directories(session_dir_, ec);
    if (ec) return false;
#if !defined(_WIN32)
    fs::permissions(session_dir_, fs::perms::owner_all, fs::perm_options::replace, ec);
#endif
    fs::create_directories(cache_dir_, ec);
    if (ec) return false;
    fs::create_directories(data_dir_, ec);
    if (ec) return false;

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

    // Restore per-site saved hosts
    {
        saved_sites_.clear();
        std::ifstream in(fs::path(saved_dir_) / "saved_sites.txt");
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const bool whole_domain = line.rfind("*.", 0) == 0;
            std::string h = extract_site_host(whole_domain ? line.substr(2) : line);
            if (!h.empty()) saved_sites_.insert(whole_domain ? "*." + h : h);
        }
    }

    // Restore history if present
    {
        history_.clear();
        std::ifstream in(fs::path(saved_dir_) / "history.txt");
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) history_.push_back(line);
            if (history_.size() > kMaxHistory) history_.erase(history_.begin());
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

// ==================== TRACKER CLASSIFICATION ====================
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

// ==================== HISTORY ====================
void PrivacyManager::record_history(const std::string& url) {
    if (url.empty() || url.rfind("about:", 0) == 0) return;
    if (!history_.empty() && history_.back() == url) return;
    history_.push_back(url);
    if (history_.size() > kMaxHistory) history_.erase(history_.begin());
}

size_t PrivacyManager::import_history(const std::vector<std::string>& urls) {
    std::set<std::string> seen(history_.begin(), history_.end());
    std::vector<std::string> fresh;
    for (const auto& url : urls) {
        if (url.empty() || url.rfind("about:", 0) == 0) continue;
        if (!seen.insert(url).second) continue;
        fresh.push_back(url);
    }
    // Imported entries are older than what the user already browsed here: put them first, and only keep as
    // many (the newest of them) as still fit under the cap, so the existing history is never evicted.
    const size_t room = history_.size() < kMaxHistory ? kMaxHistory - history_.size() : 0;
    if (fresh.size() > room) fresh.erase(fresh.begin(), fresh.end() - static_cast<std::ptrdiff_t>(room));
    if (fresh.empty()) return 0;
    history_.insert(history_.begin(), fresh.begin(), fresh.end());
    persist_history();
    return fresh.size();
}

void PrivacyManager::persist_history() const {
    if (saved_dir_.empty()) return;
    std::error_code ec;
    fs::create_directories(saved_dir_, ec);
    std::ofstream out(fs::path(saved_dir_) / "history.txt", std::ios::trunc);
    for (const auto& u : history_) out << u << "\n";
}

void PrivacyManager::clear_history() {
    history_.clear();
    std::error_code ec;
    if (!saved_dir_.empty()) {
        fs::remove(fs::path(saved_dir_) / "history.txt", ec);
    }
}

// ==================== SAVED SITES INDEX ====================
std::string PrivacyManager::extract_site_host(const std::string& raw_url) {
    std::string s = raw_url;
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    size_t j = s.size();
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    s = s.substr(i, j - i);
    if (s.empty()) return {};

    size_t scheme_pos = s.find("://");
    if (scheme_pos != std::string::npos) {
        std::string scheme = lower_str(s.substr(0, scheme_pos));
        if (scheme != "http" && scheme != "https") return {};
        s = s.substr(scheme_pos + 3);
    } else if (s.rfind("about:", 0) == 0 || s.rfind("data:", 0) == 0 ||
               s.rfind("javascript:", 0) == 0 || s.rfind("horeyeus:", 0) == 0) {
        return {};
    }

    size_t cut = s.find_first_of("/?#");
    if (cut != std::string::npos) s = s.substr(0, cut);
    size_t at = s.rfind('@');
    if (at != std::string::npos) s = s.substr(at + 1);
    size_t colon = s.rfind(':');
    if (colon != std::string::npos) s = s.substr(0, colon);

    s = trim_dot(s);
    while (!s.empty() && s.back() == '.') s.pop_back();
    if (s.empty() || s.size() > 253 || s.find("..") != std::string::npos) return {};
    for (unsigned char c : s) {
        if (!(std::isalnum(c) || c == '.' || c == '-')) return {};
    }
    return s;
}

bool PrivacyManager::persist_saved_sites_index() const {
    if (saved_dir_.empty()) return false;
    std::error_code ec;
    fs::create_directories(saved_dir_, ec);
    if (ec) return false;
    std::ofstream out(fs::path(saved_dir_) / "saved_sites.txt", std::ios::trunc);
    if (!out) return false;
    for (const auto& site : saved_sites_) {
        out << site << "\n";
    }
    return true;
}

bool PrivacyManager::is_site_saved(const std::string& host_or_url) const {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty()) return false;
    if (saved_sites_.count(host) > 0) return true;
    // "*.example.com" entries cover example.com and all of its subdomains.
    std::string h = host;
    while (true) {
        if (saved_sites_.count("*." + h) > 0) return true;
        const size_t dot = h.find('.');
        if (dot == std::string::npos) break;
        h = h.substr(dot + 1);
    }
    return false;
}

bool PrivacyManager::save_site_domain(const std::string& domain_in) {
    const std::string domain = extract_site_host(domain_in);
    if (domain.empty() || domain.find('.') == std::string::npos || saved_dir_.empty()) return false;
    std::error_code ec;
    fs::create_directories(saved_dir_, ec);
    saved_sites_.insert("*." + domain);
    if (!persist_saved_sites_index()) return false;
    if (!data_dir_.empty() && fs::exists(data_dir_, ec)) {
        copy_dir_recursive_safe(data_dir_, fs::path(saved_dir_) / "webkit_data");
    }
    return true;
}

bool PrivacyManager::remove_saved_domain(const std::string& domain_in) {
    const std::string domain = extract_site_host(domain_in);
    if (domain.empty()) return false;
    const size_t erased = saved_sites_.erase("*." + domain);
    persist_saved_sites_index();
    return erased > 0;
}

std::vector<std::string> PrivacyManager::saved_sites() const {
    return std::vector<std::string>(saved_sites_.begin(), saved_sites_.end());
}

// ==================== SITE STORAGE SNAPSHOTS ====================
bool PrivacyManager::save_site_storage_snapshot(const std::string& host_or_url,
                                                const std::string& local_storage_json) {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty() || saved_dir_.empty()) return false;
    std::error_code ec;
    fs::path site_dir = fs::path(saved_dir_) / "sites" / host;
    fs::create_directories(site_dir, ec);
    if (ec) return false;
    if (!local_storage_json.empty()) {
        std::ofstream ls_out(site_dir / "local_storage.json", std::ios::trunc);
        if (!ls_out) return false;
        ls_out << local_storage_json;
    }
    return true;
}

std::string PrivacyManager::load_site_storage_snapshot(const std::string& host_or_url) const {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty() || saved_dir_.empty()) return {};
    std::ifstream in(fs::path(saved_dir_) / "sites" / host / "local_storage.json");
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string PrivacyManager::build_site_storage_restore_script(const std::string& host_or_url) const {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty() || !is_site_saved(host)) return {};
    const std::string raw = load_site_storage_snapshot(host);
    if (raw.empty() || raw == "{}" || raw.size() > 512 * 1024) return {};

    // Hex-encode or JS-escape raw JSON string safely so arbitrary characters never break the script
    std::ostringstream esc;
    for (unsigned char c : raw) {
        if (c == '\\') esc << "\\\\";
        else if (c == '\'') esc << "\\'";
        else if (c == '\n') esc << "\\n";
        else if (c == '\r') esc << "\\r";
        else if (c == '<') esc << "\\u003c";
        else if (c == '>') esc << "\\u003e";
        else esc << static_cast<char>(c);
    }

    std::ostringstream js;
    js << "(function(){try{"
       << "var h=(location.hostname||'').toLowerCase();"
       << "if(h!=='" << host << "')return;"
       << "var d=JSON.parse('" << esc.str() << "');"
       << "if(!d||typeof d!=='object')return;"
       << "Object.keys(d).forEach(function(k){try{if(localStorage.getItem(k)===null)localStorage.setItem(k,String(d[k]));}catch(_){}});"
       << "}catch(_){}})();";
    return js.str();
}

bool PrivacyManager::save_site_data(const std::string& host_or_url, const std::string& local_storage_json) {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty() || saved_dir_.empty()) return false;
    std::error_code ec;
    fs::create_directories(saved_dir_, ec);
    if (ec) return false;

    saved_sites_.insert(host);
    if (!persist_saved_sites_index()) return false;

    fs::path site_dir = fs::path(saved_dir_) / "sites" / host;
    fs::create_directories(site_dir, ec);
    if (!local_storage_json.empty()) {
        save_site_storage_snapshot(host, local_storage_json);
    }
    if (!data_dir_.empty() && fs::exists(data_dir_, ec)) {
        fs::path dst_webkit = fs::path(saved_dir_) / "webkit_data";
        copy_dir_recursive_safe(data_dir_, dst_webkit);
    }
    return true;
}

bool PrivacyManager::remove_saved_site(const std::string& host_or_url) {
    const std::string host = extract_site_host(host_or_url);
    if (host.empty()) return false;
    const size_t erased = saved_sites_.erase(host);
    persist_saved_sites_index();
    std::error_code ec;
    if (!saved_dir_.empty()) {
        fs::remove_all(fs::path(saved_dir_) / "sites" / host, ec);
        if (saved_sites_.empty() && !stats_.session_saved) {
            fs::remove_all(fs::path(saved_dir_) / "webkit_data", ec);
        }
    }
    return erased > 0;
}

size_t PrivacyManager::clear_all_saved_sites() {
    const size_t count = saved_sites_.size();
    saved_sites_.clear();
    persist_saved_sites_index();
    std::error_code ec;
    if (!saved_dir_.empty()) {
        fs::remove_all(fs::path(saved_dir_) / "sites", ec);
        fs::remove(fs::path(saved_dir_) / "saved_sites.txt", ec);
        if (!stats_.session_saved) {
            fs::remove_all(fs::path(saved_dir_) / "webkit_data", ec);
        }
    }
    return count;
}

// ==================== SAVE ALL BROWSING DATA ====================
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
        std::shared_ptr<std::atomic<bool>> alive;
        size_t saved_tabs;
        std::function<void(const std::string&)> cb;
    };
    auto* ctx = new SaveCtx{this, alive_, saved_tabs, std::move(on_done)};

    webkit_cookie_manager_get_all_cookies(
        cookie_mgr_, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* c = static_cast<SaveCtx*>(user_data);
            GError* err = nullptr;
            GList* cookies = webkit_cookie_manager_get_all_cookies_finish(
                reinterpret_cast<WebKitCookieManager*>(source), res, &err);
            if (!c->alive || !c->alive->load(std::memory_order_acquire) || !c->self) {
                for (GList* it = cookies; it != nullptr; it = it->next) {
                    if (it->data) soup_cookie_free(static_cast<SoupCookie*>(it->data));
                }
                g_list_free(cookies);
                if (err) g_error_free(err);
                delete c;
                return;
            }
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

// ==================== TRACKER AND COOKIE CLEANUP ====================
void PrivacyManager::remove_trackers(const std::vector<WebKitWebView*>& views,
                                     std::function<void(const std::string& status)> on_done) {
    stats_.tracker_blocking_active = true;
    std::error_code snapshot_ec;
    fs::remove_all(fs::path(saved_dir_) / "webkit_data", snapshot_ec);
    fs::remove(fs::path(saved_dir_) / "cookies_export.tsv", snapshot_ec);
    stats_.session_saved = false;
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
        std::shared_ptr<std::atomic<bool>> alive;
        size_t cleared_hosts;
        std::function<void(const std::string&)> cb;
    };
    auto* ctx = new RtCtx{this, alive_, cleared_hosts, std::move(on_done)};

    webkit_cookie_manager_get_all_cookies(
        cookie_mgr_, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
            auto* c = static_cast<RtCtx*>(user_data);
            auto* cm = reinterpret_cast<WebKitCookieManager*>(source);
            GError* err = nullptr;
            GList* cookies = webkit_cookie_manager_get_all_cookies_finish(cm, res, &err);
            if (!c->alive || !c->alive->load(std::memory_order_acquire) || !c->self) {
                for (GList* it = cookies; it != nullptr; it = it->next) {
                    if (it->data) soup_cookie_free(static_cast<SoupCookie*>(it->data));
                }
                g_list_free(cookies);
                if (err) g_error_free(err);
                delete c;
                return;
            }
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
        std::shared_ptr<std::atomic<bool>> alive;
        std::function<void(size_t)> cb;
    };
    auto* ctx = new CountCtx{this, alive_, std::move(on_count)};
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
            if (c->alive && c->alive->load(std::memory_order_acquire) && c->self) {
                c->self->stats_.cookie_count = cnt;
                if (c->cb) c->cb(cnt);
            }
            delete c;
        },
        ctx);
#else
    if (on_count) on_count(stats_.cookie_count);
#endif
}

// ==================== CACHE PURGE AND SHUTDOWN ====================
void PrivacyManager::purge_cache_now() {
#if defined(__linux__)
    if (web_ctx_) {
        webkit_web_context_clear_cache(web_ctx_);
        // The icon database is open: empty it through WebKit. On exit its folder is deleted instead.
        if (!cleaned_up_) {
            if (auto* icons = webkit_web_context_get_favicon_database(web_ctx_)) webkit_favicon_database_clear(icons);
        }
    }
    if (wdm_) {
        webkit_website_data_manager_clear(wdm_, WEBKIT_WEBSITE_DATA_ALL_CACHES, 0, nullptr, nullptr, nullptr);
    }
#endif
    std::error_code ec;
    if (!cache_dir_.empty() && fs::exists(cache_dir_, ec)) {
        for (const auto& entry : fs::directory_iterator(cache_dir_, ec)) {
            if (entry.path() == fs::path(favicon_dir())) continue;  // deleting an open database would stop new icons
            fs::remove_all(entry.path(), ec);
        }
    }
}

void PrivacyManager::shutdown_and_delete_cache() {
    if (alive_) alive_->store(false, std::memory_order_release);
    if (cleaned_up_) return;
    cleaned_up_ = true;

    purge_cache_now();

    std::error_code ec;
    if (!cache_dir_.empty()) {
        fs::remove_all(cache_dir_, ec);
    }
    if (!session_dir_.empty() && session_dir_.find("horeyeus-base-session-") != std::string::npos) {
        fs::remove_all(session_dir_, ec);
    }
}

} // namespace horeyeus
