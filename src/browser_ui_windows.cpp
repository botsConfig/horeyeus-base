#include "navigation.hpp"
#if defined(_WIN32)

#ifndef NOMINMAX
  #define NOMINMAX
#endif
#ifndef UNICODE
  #define UNICODE
#endif
#ifndef _UNICODE
  #define _UNICODE
#endif

#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wrl.h>
#include "WebView2.h"

#include "browser_ui.hpp"
#include "builtin_pages.hpp"
#include "extensions_manager.hpp"
#include "js_payloads.hpp"
#include "platform.hpp"
#include "reskin_runtime.hpp"
#include "ui_i18n.hpp"
#include "corner_style.hpp"
#include "updater.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _MSC_VER
  #pragma comment(lib, "user32.lib")
  #pragma comment(lib, "gdi32.lib")
  #pragma comment(lib, "ole32.lib")
  #pragma comment(lib, "shlwapi.lib")
  #pragma comment(lib, "advapi32.lib")
#endif

namespace fs = std::filesystem;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace horeyeus {

namespace {

constexpr int kIdBack = 1001;
constexpr int kIdFwd = 1002;
constexpr int kIdReload = 1003;
constexpr int kIdHome = 1004;
constexpr int kIdUrl = 1005;
constexpr int kIdGo = 1006;
constexpr int kIdIso = 1007;
constexpr int kIdTor = 1008;
constexpr int kIdJs = 1009;
constexpr int kIdScale = 1010;
constexpr int kIdTheme = 1011;
constexpr int kIdCmd = 1012;
constexpr int kIdRunCmd = 1013;
constexpr int kIdToast = 1014;
constexpr int kIdDl = 1015;
constexpr int kIdShare = 1016;
constexpr int kIdMenu = 1017;
constexpr int kIdMenuNewTab = 2001;
constexpr int kIdMenuDl = 2002;
constexpr int kIdMenuHistory = 2003;
constexpr int kIdMenuBm = 2004;
constexpr int kIdMenuNotes = 2005;
constexpr int kIdMenuAccount = 2006;
constexpr int kIdMenuSaveSite = 2007;
constexpr int kIdMenuPrint = 2008;
constexpr int kIdMenuIso = 2009;
constexpr int kIdMenuTor = 2010;
constexpr int kIdMenuJs = 2011;
constexpr int kIdMenuThemes = 2012;
constexpr int kIdMenuExts = 2013;
constexpr int kIdMenuSettings = 2014;
constexpr int kIdMenuDevtools = 2015;
constexpr int kIdMenuChooseReskins = 2099;
constexpr int kIdMenuReskinBase = 2100;  // + index into beta::presets()
constexpr UINT kMsgToast = WM_APP + 11;
constexpr UINT kMsgVoteDone = WM_APP + 12;  // LPARAM: VoteDone* (heap, owned by the receiver)

struct VoteDone { bool ok = false; std::string err; std::string previous; };

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string normalize_url(const std::string& raw, const UserConfig& cfg) { return normalize_browser_input(raw, cfg); }

void copy_text_win32(HWND hwnd, const std::string& utf8) {
    if (utf8.empty() || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    std::wstring w = to_wide(utf8);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (mem) {
        void* ptr = GlobalLock(mem);
        if (ptr) {
            memcpy(ptr, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
}

std::string origin_of_win(const std::string& raw) {
    size_t pos = raw.find("://");
    if (pos == std::string::npos) return {};
    size_t s = pos + 3, e = raw.find_first_of("/?#", s);
    std::string sch = raw.substr(0, pos), host = (e == std::string::npos) ? raw.substr(s) : raw.substr(s, e - s);
    for (char& c : sch) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return host.empty() ? std::string{} : (sch + "://" + host);
}

// NavigateToString documents: WebView2 reports them as a data:text/html URI in NavigationStarting
// (and as the WebMessage source), and as about:blank on some runtimes. Both mean "our built-in page".
bool is_string_doc_uri(const std::string& u) {
    return u == "about:blank" || u.rfind("data:text/html", 0) == 0;
}

// Startup/failure log for WebView2 (no page URLs — privacy): %LOCALAPPDATA%\horeyeus-base\webview2.log
void wv2_log(const std::string& line) {
    static bool first = true;
    std::error_code ec;
    const fs::path dir = platform::user_data_dir("horeyeus-base");
    fs::create_directories(dir, ec);
    std::ofstream f(dir / "webview2.log", first ? std::ios::trunc : std::ios::app);
    first = false;
    if (f) f << GetTickCount64() << "ms " << line << "\n";
}

std::string hr_hex(HRESULT hr) {
    char b[16];
    std::snprintf(b, sizeof(b), "0x%08lX", static_cast<unsigned long>(hr));
    return b;
}

std::string extract_json_str_win(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string v;
    while (i < json.size()) {
        char ch = json[i++];
        if (ch == '\\' && i < json.size()) v.push_back(json[i++]);
        else if (ch == '"') return v;
        else if (static_cast<unsigned char>(ch) >= 0x20) v.push_back(ch);
    }
    return {};
}

} // namespace

struct BrowserApp::Impl {
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;
    ExtensionsManager extensions;
    AccountSession account;
    std::vector<DownloadItemInfo> downloads;

    HWND hwnd = nullptr;
    HWND url_edit = nullptr;
    HWND cmd_edit = nullptr;
    HWND toast_lbl = nullptr;
    HFONT mono_font = nullptr;
    HBRUSH bg_brush = nullptr;

    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    std::string current_url = "horeyeus://home/";
    std::string initial_url;
    bool internal_doc = false;
    bool pending_internal_doc = false;
    std::string pending_tor_url;
    bool is_fullscreen = false;
    bool is_auto_media_fs = false;
    DWORD saved_style = 0;
    WINDOWPLACEMENT saved_placement{sizeof(WINDOWPLACEMENT)};

    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {
        if (config.bridge_token.empty()) config.bridge_token = UserConfig::new_bridge_token();
        // Installer hand-off (reskins picked in the installer): consumed once, then deleted.
        if (reskin::consume_seed_file(config, UserConfig::data_root_dir())) config.save();
        if (ui_i18n::consume_language_seed(config, UserConfig::data_root_dir())) config.save();
        account = load_account_session(UserConfig::data_root_dir());
        extensions.init(config.extensions_dir());
    }

    std::string build_user_agent() const {
        return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Horeyeus/" +
               std::string(updater::kHorEyeUsVersion) + " (Theme/" + config.theme_name() + ")";
    }

    std::string build_boot_flags_js() const {
        return "(function(){try{window.__HOREYEUS_VIM_MODE__=" + std::string(config.vim_mode_enabled ? "true" : "false") + ";"
               "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config.auto_fullscreen_videos ? "true" : "false") + ";"
               "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config.smooth_media_playback ? "true" : "false") + ";"
               "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(config.theme_name()) + ";"
               "window.__HOREYEUS_BROWSER__={product:'HoreYeuS',tier:'Unified',version:'" + std::string(updater::kHorEyeUsVersion) + "',theme:window.__HOREYEUS_THEME__,bridge:true};"
               "window.dispatchEvent(new CustomEvent('horeyeus-theme-change',{detail:{theme:window.__HOREYEUS_THEME__}}));}catch(_){}})();" +
               reskin::build_skin_broadcast_js(config);
    }

    void sync_theme_to_webview() {
        if (!webview) return;
        ComPtr<ICoreWebView2Settings> s;
        if (SUCCEEDED(webview->get_Settings(&s)) && s) {
            ComPtr<ICoreWebView2Settings2> s2;
            if (SUCCEEDED(s.As(&s2)) && s2) s2->put_UserAgent(to_wide(build_user_agent()).c_str());
        }
        webview->ExecuteScript(to_wide(build_boot_flags_js()).c_str(), nullptr);
    }

    void set_fullscreen(bool enable, bool from_auto_media = false) {
        if (!hwnd) return;
        if (enable == is_fullscreen) {
            if (enable) is_auto_media_fs = is_auto_media_fs || from_auto_media;
            return;
        }
        is_fullscreen = enable;
        is_auto_media_fs = enable && from_auto_media;
        if (enable) {
            saved_style = static_cast<DWORD>(GetWindowLongW(hwnd, GWL_STYLE));
            saved_placement.length = sizeof(WINDOWPLACEMENT);
            GetWindowPlacement(hwnd, &saved_placement);
            MONITORINFO mi{sizeof(MONITORINFO)};
            if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
                SetWindowLongW(hwnd, GWL_STYLE, saved_style & ~WS_OVERLAPPEDWINDOW);
                SetWindowPos(hwnd, HWND_TOP,
                             mi.rcMonitor.left, mi.rcMonitor.top,
                             mi.rcMonitor.right - mi.rcMonitor.left,
                             mi.rcMonitor.bottom - mi.rcMonitor.top,
                             SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            }
        } else {
            SetWindowLongW(hwnd, GWL_STYLE, saved_style ? saved_style : (WS_OVERLAPPEDWINDOW | WS_VISIBLE));
            SetWindowPlacement(hwnd, &saved_placement);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        layout();
    }

    void set_toast(const std::string& msg) {
        if (!hwnd) return;
        PostMessageW(hwnd, kMsgToast, 0, reinterpret_cast<LPARAM>(new std::string(msg)));
    }

    void apply_js_policy() {
        if (!webview) return;
        ComPtr<ICoreWebView2Settings> st;
        if (SUCCEEDED(webview->get_Settings(&st)) && st) {
            BOOL allow = (current_url.rfind("horeyeus://", 0) == 0) || !config.js_blocker_enabled;
            st->put_IsScriptEnabled(allow);
        }
    }

    void apply_scale() {
        if (controller) controller->put_ZoomFactor(config.ui_scale * config.default_zoom);
    }

    void layout() {
        if (!hwnd) return;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        int show_chrome = is_fullscreen ? SW_HIDE : SW_SHOW;
        for (int id : {kIdBack, kIdFwd, kIdReload, kIdHome, kIdUrl, kIdGo, kIdDl, kIdShare, kIdTheme, kIdMenu, kIdToast}) {
            ShowWindow(GetDlgItem(hwnd, id), show_chrome);
        }
        int show_cmd = (!is_fullscreen && config.vim_mode_enabled) ? SW_SHOW : SW_HIDE;
        ShowWindow(cmd_edit, show_cmd);
        ShowWindow(GetDlgItem(hwnd, kIdRunCmd), show_cmd);
        if (is_fullscreen) {
            if (controller) {
                RECT wrc{0, 0, w, h};
                controller->put_Bounds(wrc);
            }
            return;
        }
        int top_h = 36, bot_h = config.vim_mode_enabled ? 52 : 24;
        int x = 4;
        auto place = [&](int id, int bw) { MoveWindow(GetDlgItem(hwnd, id), x, 4, bw, 28, TRUE); x += bw + 4; };
        place(kIdBack, 32); place(kIdFwd, 32); place(kIdReload, 32); place(kIdHome, 34);
        int right_btns = 40 + 40 + 40 + 40 + 40 + 16;
        int url_w = std::max(140, w - x - right_btns);
        MoveWindow(url_edit, x, 4, url_w, 28, TRUE);
        x += url_w + 4;
        place(kIdGo, 36); place(kIdDl, 36); place(kIdShare, 36); place(kIdTheme, 36); place(kIdMenu, 36);

        int web_h = std::max(100, h - top_h - bot_h);
        if (controller) {
            RECT wrc{0, top_h, w, top_h + web_h};
            controller->put_Bounds(wrc);
        }
        MoveWindow(toast_lbl, 6, h - bot_h + 2, w - 12, 18, TRUE);
        MoveWindow(cmd_edit, 4, h - 28, w - 66, 24, TRUE);
        MoveWindow(GetDlgItem(hwnd, kIdRunCmd), w - 58, h - 28, 54, 24, TRUE);
    }

    void navigate(const std::string& raw) {
        if (is_auto_media_fs) set_fullscreen(false, false);
        std::string u = raw=="horeyeus://tor-blocked/"?raw:normalize_url(raw, config);
        internal_doc = false;
        pending_internal_doc = u.rfind("horeyeus://",0)==0;
        if(config.tor_whole_browser && !pending_internal_doc) {
            pending_tor_url=u;
            set_toast("Tor blocked (fail-closed): this WebView2 build has no verified per-view SOCKS routing.");
            webview->Stop();
            u="horeyeus://tor-blocked/";pending_internal_doc=true;
        }
        current_url = u;
        SetWindowTextW(url_edit, to_wide(u).c_str());
        if (!webview) return;
        apply_js_policy();
        if (u.rfind("horeyeus://", 0) == 0) {
            std::string html;
            const bool lang_page = u.find("horeyeus://settings") == 0 || u.find("horeyeus://extensions") == 0;
            if (u.find("horeyeus://settings") == 0) {
                const std::string pick = ui_i18n::lang_from_uri(u);
                if (!pick.empty() && pick != config.ui_language) { config.ui_language = pick; config.save(); }
                const std::string corner = corners::style_from_uri(u);
                if (!corner.empty() && corner != config.corner_style) { config.corner_style = corner; config.save(); }
            }
            if(u=="horeyeus://tor-blocked/") html=build_tor_blocked_page_html(config);
            else if (u.find("horeyeus://bookmarks") == 0) html = build_bookmarks_page_html(bookmarks, config);
            else if (u.find("horeyeus://downloads") == 0) html = build_downloads_page_html(downloads, config);
            else if (u.find("horeyeus://history") == 0) html = build_history_page_html(privacy.history(), config);
            else if (u.find("horeyeus://account") == 0) html = build_account_page_html(account, config);
            else if (u.find("horeyeus://notes") == 0) html = build_notes_page_html(config);
            else if (u.find("horeyeus://reskins") == 0) html = build_reskins_page_html(config, !config.beta.prompted);
            else if (u.find("horeyeus://settings") == 0 || u.find("horeyeus://extensions") == 0) {
                std::string tab = "general";
                if (u.find("horeyeus://extensions") == 0 || u.find("tab=extensions") != std::string::npos) tab = "extensions";
                else if (u.find("tab=privacy") != std::string::npos) tab = "privacy";
                else if (u.find("tab=account") != std::string::npos) tab = "account";
                else if (u.find("tab=themes") != std::string::npos) tab = "themes";
                else if (u.find("tab=advanced") != std::string::npos) tab = "advanced";
                else if (u.find("tab=reskins") != std::string::npos) tab = "reskins";
                else if (u.find("tab=beta") != std::string::npos) tab = "beta";
                else if (u.find("tab=shortcuts") != std::string::npos) tab = "shortcuts";
                html = build_settings_page_html(config, extensions, tab, &privacy, account);
            } else html = build_home_page_html(bookmarks, config, &privacy, account);
            html = ui_i18n::localize(corners::apply_to_page(html, config.corner_style), config.ui_language, lang_page);
            html.insert(0,"<script>window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m))}}}};</script>");
            const HRESULT nav_hr = webview->NavigateToString(to_wide(html).c_str());
            if (FAILED(nav_hr)) wv2_log("NavigateToString " + hr_hex(nav_hr) + " bytes=" + std::to_string(html.size()));
        } else {
            webview->Navigate(to_wide(u).c_str());
        }
    }

    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") DestroyWindow(hwnd);
        else if (cmd == "s") privacy.save_all_browsing_data({current_url}, [this](const std::string& st) { set_toast(st); });
        else if (cmd == "rt") {
            if (webview) webview->ExecuteScript(to_wide(kStripDomTrackersScript).c_str(), nullptr);
            privacy.remove_trackers({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "rc") {
            if (webview) webview->ExecuteScript(to_wide(kClearDocCookiesScript).c_str(), nullptr);
            privacy.remove_all_cookies({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "isolate" || cmd == "iso") {
            config.isolate_tabs = !config.isolate_tabs;
            config.isolate_tabs=false;
            set_toast("ISO unavailable: this WebView2 build uses one profile; isolation has not been enabled.");
        } else if (cmd == "tor") {
            config.tor_whole_browser = !config.tor_whole_browser;
            if(config.tor_whole_browser)navigate(current_url);
            set_toast(config.tor_whole_browser ? "TOR BLOCKED (FAIL-CLOSED): SOCKS routing unavailable in this build" : "TOR MODE OFF");
        } else if (cmd == "js" || cmd == "jsblock") {
            config.js_blocker_enabled = !config.js_blocker_enabled;
            apply_js_policy();
            if (webview && current_url.rfind("horeyeus://", 0) != 0) webview->Reload();
            set_toast(config.js_blocker_enabled ? "JS BLOCKER ON" : "JS BLOCKER OFF");
        } else if (cmd.rfind("scale ", 0) == 0) {
            try {
                double v = std::stod(cmd.substr(6));
                if (v > 3.0) v /= 100.0;
                config.set_ui_scale(v); config.save(); apply_scale();
                set_toast("WINDOW SCALE -> " + std::to_string(static_cast<int>(std::round(config.ui_scale * 100.0))) + "%");
            } catch (...) {}
        } else if (cmd == "theme") {
            config.cycle_theme(); config.save();
            sync_theme_to_webview();
            set_toast("Theme: " + config.theme_name());
            if (current_url.rfind("horeyeus://", 0) == 0) navigate(current_url);
        } else if (cmd == "fs" || cmd == "fullscreen") {
            set_fullscreen(!is_fullscreen, false);
        } else if (cmd == "autofs") {
            config.auto_fullscreen_videos = !config.auto_fullscreen_videos;
            config.save();
            sync_theme_to_webview();
            set_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (config.auto_fullscreen_videos ? "ON" : "OFF"));
        } else if (cmd == "smoothmedia" || cmd == "smooth") {
            config.smooth_media_playback = !config.smooth_media_playback;
            config.save();
            sync_theme_to_webview();
            set_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (config.smooth_media_playback ? "ON" : "OFF"));
        } else if (cmd == "b") { bookmarks.add_or_update_page(current_url, current_url); set_toast("BOOKMARKED"); }
        else if (cmd == "bms") navigate("horeyeus://bookmarks/");
        else if (cmd == "home") navigate(config.homepage);
        else if (cmd == "settings") navigate("horeyeus://settings/");
        else if (cmd == "c") privacy.purge_cache_now();
        else if (cmd == "devtools") {if(webview)webview->OpenDevToolsWindow();}
        else if (cmd == "cleantrack") {config.strip_tracking_params=!config.strip_tracking_params;config.save();}
        else if (cmd.rfind("tortab",0)==0) {config.tor_whole_browser=true;set_toast("Tor blocked (fail-closed): SOCKS routing unavailable");}
        else if (cmd.rfind("tiso",0)==0) set_toast("ISO unavailable: no independent WebView2 profile");
        else if (!cmd.empty()) navigate(cmd);
    }

    bool vote_in_flight = false;  // one anonymous reskin vote request at a time

    // Re-renders the visible internal page so it picks up the new look.
    void reload_reskin_pages() {
        for (const char* p : {"horeyeus://home", "horeyeus://settings", "horeyeus://reskins", "horeyeus://extensions",
                              "horeyeus://bookmarks", "horeyeus://downloads", "horeyeus://history", "horeyeus://account"}) {
            if (current_url.rfind(p, 0) == 0) { navigate(current_url); return; }
        }
    }

    // Activates an installed reskin live ("classic" = Original).
    void switch_reskin(const std::string& id) {
        if (!beta::find_preset(id)) return;
        if (!config.beta.is_installed(id) && !beta::dev_enabled()) {
            set_toast("Reskin not installed: " + reskin::display_name(id) + " (choose it in Reskins first)");
            return;
        }
        const std::string code = config.beta.apply_preset(id);
        if (!code.empty()) config.import_shared_theme(code, true);
        if (id == "classic" && reskin::theme_is_reskin_theme(config)) config.set_theme_by_name("obsidian");
        config.save();
        sync_theme_to_webview();
        reload_reskin_pages();
        set_toast("RESKIN -> " + reskin::display_name(id));
    }

    // "<fav>:<csv>:1" from the reskins page (explicit consent click). Sent off the UI thread.
    void send_reskin_vote(const std::string& payload) {
        const reskin::VoteRequest req = reskin::parse_vote_payload(payload);
        if (!req.ok) { set_toast("Vote not sent: " + req.error); return; }
        if (vote_in_flight) { set_toast("Vote not sent: the previous vote is still being sent"); return; }
        if (config.tor_whole_browser) { set_toast("Vote not sent: Tor mode is on and this build cannot route it through Tor"); return; }
        if (!beta::valid_vote_id(config.beta.vote_id)) config.beta.vote_id = reskin::new_vote_id();
        const std::string json = reskin::build_vote_json(config.beta.vote_id, req.favourite, req.picks, updater::kHorEyeUsVersion);
        if (json.empty()) { set_toast("Vote not sent: invalid vote"); return; }
        const std::string previous = config.beta.voted;
        config.beta.vote_consent = true;
        config.beta.voted = req.voted_text();
        config.save();
        vote_in_flight = true;
        set_toast("Sending anonymous vote...");
        const std::string url = reskin::vote_url();
        HWND target = hwnd;
        std::thread([target, url, json, previous]() {
            auto* done = new VoteDone{};
            done->ok = updater::post_json(url, json, done->err);
            done->previous = previous;
            if (!PostMessageW(target, kMsgVoteDone, 0, reinterpret_cast<LPARAM>(done))) delete done;  // window already gone
        }).detach();
    }

    void on_vote_done(VoteDone* done) {
        vote_in_flight = false;
        if (done->ok) {
            set_toast("Vote counted, thank you");
        } else {
            config.beta.voted = done->previous;  // nothing was counted; keep the old state
            config.save();
            set_toast("Vote not sent: " + done->err);
        }
        if (current_url.rfind("horeyeus://reskins", 0) == 0 || current_url.rfind("horeyeus://settings", 0) == 0) navigate(current_url);
    }

    void handle_message(std::string msg, const std::string& source) {
        if(msg.size()>24*1024*1024)return;
        const std::string prefix="@internal:"+config.bridge_token+":";
        std::string allowedProj=origin_of_win(account.api_origin.empty()?"https://horeyeus.com":account.api_origin);
        bool trusted=internal_doc && is_string_doc_uri(source) && msg.rfind(prefix,0)==0;
        if(trusted)msg.erase(0,prefix.size());
        else if(msg=="open_cmd") {if(config.vim_mode_enabled)SetFocus(cmd_edit);return;}
        else if(msg=="media_fs:enter") {
            if(config.auto_fullscreen_videos && !internal_doc && current_url.rfind("horeyeus://",0)!=0) set_fullscreen(true,true);
            return;
        } else if(msg=="media_fs:exit") {
            if(is_auto_media_fs) set_fullscreen(false,false);
            return;
        } else if(msg.rfind("resources:",0)==0) {
            std::vector<std::string> hosts;std::istringstream ss(msg.substr(10));std::string h;
            while(std::getline(ss,h,','))if(!h.empty())hosts.push_back(h);
            privacy.observe_third_party_hosts(hosts);return;
        }
        else if(msg.rfind("ext_install:",0)==0 && msg.size()<=1024*1024 && source.rfind("https://",0)==0) {}
        else if(msg.rfind("theme_install:",0)==0 && msg.size()<=65536 && source.rfind("https://",0)==0) {}
        else if((msg.rfind("account_sync:",0)==0 || msg=="account_signout:") && msg.size()<=8192 && !allowedProj.empty() && origin_of_win(source)==allowedProj) {}
        else return;
        if(msg=="tor_retry") {set_toast("Tor still blocked: no verified per-view SOCKS routing in this build");return;}
        if(msg=="tor_direct") {config.tor_whole_browser=false;auto target=pending_tor_url;pending_tor_url.clear();if(!target.empty())navigate(target);return;}
        if(msg=="devtools" || msg=="cfg_devtools") {if(webview)webview->OpenDevToolsWindow();return;}
        if(msg=="share_url") {copy_text_win32(hwnd,current_url);set_toast("SHARE LINK COPIED -> "+current_url);return;}
        if(msg=="dl_clear_done:") {downloads.clear();navigate("horeyeus://downloads/");return;}
        if(msg.rfind("site_save:",0)==0) {privacy.save_site_data(msg.substr(10),"{}");navigate("horeyeus://settings/?tab=privacy");return;}
        if(msg.rfind("site_remove:",0)==0) {privacy.remove_saved_site(msg.substr(12));navigate("horeyeus://settings/?tab=privacy");return;}
        if(msg=="site_clear_all:") {privacy.clear_all_saved_sites();navigate("horeyeus://settings/?tab=privacy");return;}
        if(msg=="history_clear:") {privacy.clear_history();navigate("horeyeus://history/");return;}
        if(msg.rfind("account_sync:",0)==0) {
            std::string p=msg.substr(13),u=extract_json_str_win(p,"username"),t=extract_json_str_win(p,"token");
            if(!u.empty()&&!t.empty()) {account.username=u;account.token=t;save_account_session(account,UserConfig::data_root_dir());if(internal_doc)navigate("horeyeus://account/");set_toast("Signed in -> @"+u);}
            return;
        }
        if(msg=="account_signout:") {account=AccountSession{};clear_account_session(UserConfig::data_root_dir());if(internal_doc)navigate("horeyeus://account/");set_toast("Signed out");return;}
        if(trusted && msg.rfind("reskins_install:",0)==0) {
            std::vector<std::string> ids;
            if(!reskin::parse_ids_csv(msg.substr(16),ids)) {set_toast("Unknown reskin selection.");return;}
            const std::string before=config.beta.preset;
            config.beta.set_installed(ids);config.beta.prompted=true;config.save();
            if(config.beta.preset!=before)switch_reskin("classic");
            set_toast("RESKINS INSTALLED -> "+std::to_string(config.beta.installed.size())+" (Original always included)");
            return;
        }
        if(trusted && msg.rfind("reskin_switch:",0)==0) {switch_reskin(msg.substr(14));return;}
        if(trusted && msg.rfind("reskin_vote:",0)==0) {send_reskin_vote(msg.substr(12));return;}
        if(trusted && msg=="reskins_done") {
            config.beta.prompted=true;config.save();
            if(current_url.rfind("horeyeus://reskins",0)==0)navigate(config.homepage);
            return;
        }
        if(msg.rfind("cfg_auto_update:",0)==0) {config.auto_update_enabled=msg.substr(16)=="1";config.save();navigate("horeyeus://settings/");return;}
        if(msg.rfind("cfg_strict_trk:",0)==0) {config.strict_tracker_block_on_start=msg.substr(15)=="1";config.save();navigate("horeyeus://settings/?tab=privacy");return;}
        if(msg=="priv_isolate_toggle" || msg=="priv_new_iso_tab")execute_command("isolate");
        else if(msg=="priv_tor_browser_toggle" || msg=="priv_new_tor_tab")execute_command("tor");
        else if(msg=="priv_js_toggle")execute_command("js");
        else if(msg.rfind("priv_scale:",0)==0)execute_command("scale "+msg.substr(11));
        else if(msg.rfind("cfg_autofs:",0)==0) {
            config.auto_fullscreen_videos=msg.substr(11)=="1";config.save();sync_theme_to_webview();navigate("horeyeus://settings/");
            set_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ")+(config.auto_fullscreen_videos?"ON":"OFF"));return;
        } else if(msg.rfind("cfg_smooth_media:",0)==0) {
            config.smooth_media_playback=msg.substr(17)=="1";config.save();sync_theme_to_webview();navigate("horeyeus://settings/");
            set_toast(std::string("SMOOTH MEDIA PLAYBACK -> ")+(config.smooth_media_playback?"ON":"OFF"));return;
        }
        else if(msg.rfind("cfg_hardware:",0)==0)config.hardware_acceleration=msg.substr(13)=="1";
        else if(msg.rfind("cfg_cleantrack:",0)==0)config.strip_tracking_params=msg.substr(15)=="1";
        else if(msg.rfind("cfg_engine:",0)==0)config.search_engine=msg.substr(11);
        else if(msg.rfind("cfg_theme:",0)==0) {if(msg.substr(10)=="cycle")config.cycle_theme();else config.set_theme_by_name(msg.substr(10));sync_theme_to_webview();if(current_url.rfind("horeyeus://",0)==0)navigate("horeyeus://settings/?tab=themes");}
        else if(msg.rfind("theme_import:",0)==0 || msg.rfind("theme_install:",0)==0) {
            size_t off=(msg.rfind("theme_install:",0)==0)?14:13;
            if(config.import_shared_theme(msg.substr(off),true)) {
                sync_theme_to_webview();
                if(off==13)navigate("horeyeus://settings/?tab=themes");
                set_toast("Shared theme applied -> "+config.custom_theme_label);
            }
        }
        else if(msg.rfind("cfg_vim_mode:",0)==0) {config.vim_mode_enabled=msg.substr(13)=="1";layout();sync_theme_to_webview();}
        else if(msg.rfind("cfg_homepage:",0)==0)config.homepage=normalize_browser_input(msg.substr(13),config);
        else if(msg.rfind("cfg_popups:",0)==0)config.allow_popups=msg.substr(11)=="1";
        else if(msg.rfind("cfg_zoom:",0)==0) {try {double z=std::stod(msg.substr(9))/100;if(std::isfinite(z))config.default_zoom=std::clamp(z,0.5,2.5);apply_scale();}catch(...) {}}
        else if(msg.rfind("cfg_tor_port:",0)==0) {try{int port=std::stoi(msg.substr(13));if(port>0&&port<=65535)config.tor_socks_port=port;}catch(...) {}}
        else if(msg=="cfg_export")set_toast("Config exported -> "+config.export_config_to_file());
        else if(msg.rfind("cfg_import:",0)==0) {config.import_config_text(msg.substr(11));layout();apply_scale();}
        else if(msg.rfind("notes_sync:",0)==0) {if(!save_notes_store_json(msg.substr(11)))set_toast("Notes save failed");}
        else if(msg.rfind("notes_save:",0)==0) {if(handle_notes_save_file_message(msg.substr(11)).empty())set_toast("Note export failed");}
        else if(msg.rfind("bm_del_page:",0)==0) {bookmarks.remove_page(msg.substr(12));navigate("horeyeus://bookmarks/");}
        else if(msg.rfind("ext_install:",0)==0 || msg.rfind("ext_save:",0)==0) {
            bool install=msg.rfind("ext_install:",0)==0;
            auto ext=ExtensionsManager::parse_json_payload(msg.substr(install?12:9));
            if(install && MessageBoxW(hwnd,to_wide("Install extension: "+ext.name+"?").c_str(),L"HoreYeuS Extension Consent",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
            auto saved=extensions.install_or_update(ext);
            if(saved.id.empty()) {set_toast("Extension save failed");return;}
            if(webview)webview->ExecuteScript(to_wide(ExtensionsManager::build_live_apply_script(saved)).c_str(),nullptr);
        } else if(msg.rfind("ext_toggle:",0)==0) {auto id=msg.substr(11);if(auto* ex=extensions.find(id))extensions.set_enabled(id,!ex->enabled);}
        else if(msg.rfind("ext_delete:",0)==0)extensions.remove(msg.substr(11));
        config.save();
    }

    void init_webview() {
        std::wstring user_data = to_wide(privacy.data_dir());
        wv2_log("init_webview: HoreYeuS " + std::string(updater::kHorEyeUsVersion));
        const HRESULT start_hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, user_data.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Environment* created_env) -> HRESULT {
                    wv2_log("environment: " + hr_hex(hr));
                    if (FAILED(hr) || !created_env) { webview2_failed("create the WebView2 environment", hr); return S_OK; }
                    env = created_env;
                    const HRESULT ctrl_hr = env->CreateCoreWebView2Controller(
                        hwnd,
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [this](HRESULT chr, ICoreWebView2Controller* ctrl) -> HRESULT {
                                wv2_log("controller: " + hr_hex(chr));
                                if (FAILED(chr) || !ctrl) { webview2_failed("create the WebView2 view", chr); return S_OK; }
                                controller = ctrl;
                                controller->get_CoreWebView2(&webview);
                                layout();
                                apply_scale();
                                ComPtr<ICoreWebView2Settings> st;
                                if (SUCCEEDED(webview->get_Settings(&st)) && st) {
                                    ComPtr<ICoreWebView2Settings2> s2;
                                    if (SUCCEEDED(st.As(&s2)) && s2) s2->put_UserAgent(to_wide(build_user_agent()).c_str());
                                }
                                EventRegistrationToken token{};
                                webview->AddScriptToExecuteOnDocumentCreated(
                                    L"window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m));}}}};",nullptr);
                                webview->AddScriptToExecuteOnDocumentCreated(to_wide(kBootUserScript).c_str(),nullptr);
                                webview->AddScriptToExecuteOnDocumentCreated(to_wide(build_boot_flags_js()).c_str(),nullptr);
                                sync_theme_to_webview();
                                webview->add_ContainsFullScreenElementChanged(
                                    Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
                                        [this](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                                            BOOL fs = FALSE;
                                            if (sender && SUCCEEDED(sender->get_ContainsFullScreenElement(&fs))) {
                                                set_fullscreen(fs == TRUE, false);
                                            }
                                            return S_OK;
                                        }).Get(),
                                    &token);
                                webview->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [this](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* args)->HRESULT {
                                        LPWSTR value=nullptr,source=nullptr;
                                        if(SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value) {
                                            args->get_Source(&source);handle_message(to_utf8(value),source?to_utf8(source):"");
                                        }
                                        CoTaskMemFree(value);CoTaskMemFree(source);return S_OK;
                                    }).Get(),&token);
                                webview->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
                                    [this](ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs* args)->HRESULT {
                                        LPWSTR raw=nullptr;args->get_Uri(&raw);std::string u=raw?to_utf8(raw):"";CoTaskMemFree(raw);
                                        if(is_auto_media_fs)set_fullscreen(false,false);
                                        internal_doc=false;
                                        if(pending_internal_doc && is_string_doc_uri(u))return S_OK;
                                        pending_internal_doc=false;
                                        if(u.rfind("horeyeus://",0)==0) {args->put_Cancel(TRUE);navigate(u);return S_OK;}
                                        if(!parse_web_address(u).valid || config.tor_whole_browser) {wv2_log("blocked navigation, scheme: "+u.substr(0,std::min<size_t>(u.find(':'),16)));args->put_Cancel(TRUE);return S_OK;}
                                        current_url=u;apply_js_policy();return S_OK;
                                    }).Get(),&token);
                                webview->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                    [this](ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs* args)->HRESULT {
                                        args->put_Handled(TRUE);
                                        if(config.allow_popups) {LPWSTR raw=nullptr;args->get_Uri(&raw);if(raw)navigate(to_utf8(raw));CoTaskMemFree(raw);}
                                        return S_OK;
                                    }).Get(),&token);
                                controller->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
                                    [this](ICoreWebView2Controller*,ICoreWebView2AcceleratorKeyPressedEventArgs* args)->HRESULT {
                                        UINT key=0;COREWEBVIEW2_KEY_EVENT_KIND kind{};args->get_VirtualKey(&key);args->get_KeyEventKind(&kind);
                                        if(kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN) {
                                            if(key==VK_F11) {
                                                bool was_auto=is_auto_media_fs;
                                                set_fullscreen(!is_fullscreen,false);
                                                if(was_auto && webview)webview->ExecuteScript(L"try{if(window.__horeyeusExitMediaFs)window.__horeyeusExitMediaFs();}catch(_){}",nullptr);
                                                args->put_Handled(TRUE);
                                            } else if(key==VK_ESCAPE && is_auto_media_fs) {
                                                set_fullscreen(false,false);
                                                if(webview)webview->ExecuteScript(L"try{if(window.__horeyeusExitMediaFs)window.__horeyeusExitMediaFs();}catch(_){}",nullptr);
                                                args->put_Handled(TRUE);
                                            } else if(key==VK_F12 && webview) {
                                                webview->OpenDevToolsWindow();
                                                args->put_Handled(TRUE);
                                            }
                                        }
                                        return S_OK;
                                    }).Get(),&token);
                                webview->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [this](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs* args)->HRESULT {
                                        BOOL ok=FALSE;args->get_IsSuccess(&ok);internal_doc=pending_internal_doc && ok;
                                        if(!ok){COREWEBVIEW2_WEB_ERROR_STATUS st{};args->get_WebErrorStatus(&st);wv2_log(std::string("navigation failed, internal=")+(pending_internal_doc?"1":"0")+" status="+std::to_string(static_cast<int>(st)));}
                                        else if(internal_doc)wv2_log("built-in page shown");
                                        if(ok && !internal_doc)webview->ExecuteScript(to_wide(extensions.build_all_active_script()).c_str(),nullptr);
                                        if(ok)webview->ExecuteScript(to_wide(reskin::build_skin_broadcast_js(config)).c_str(),nullptr);
                                        return S_OK;
                                    }).Get(),&token);
                                // First run (fresh install, or first launch after updating from a build without reskins).
                                if(!config.beta.prompted) navigate("horeyeus://reskins/");
                                else navigate(initial_url.empty() ? config.homepage : initial_url);
                                return S_OK;
                            }).Get());
                    if (FAILED(ctrl_hr)) webview2_failed("create the WebView2 view", ctrl_hr);
                    return S_OK;
                }).Get());
        if (FAILED(start_hr)) webview2_failed("start Microsoft Edge WebView2", start_hr);
    }

    // Without this, a missing/broken WebView2 Runtime just leaves an empty window.
    void webview2_failed(const char* step, HRESULT hr) {
        wv2_log(std::string("FAILED to ") + step + ": " + hr_hex(hr));
        std::wstring text = L"HoreYeuS could not " + to_wide(step) + L" (error " + to_wide(hr_hex(hr)) + L").\n\n"
                            L"Install or repair the Microsoft Edge WebView2 Runtime from\n"
                            L"https://go.microsoft.com/fwlink/p/?LinkId=2124703\nand start HoreYeuS again.";
        MessageBoxW(hwnd, text.c_str(), L"HoreYeuS", MB_ICONERROR);
    }
};

static LRESULT CALLBACK horeyeus_priv_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_SIZE: impl->layout(); return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == kIdBack && impl->webview) impl->webview->GoBack();
            else if (id == kIdFwd && impl->webview) impl->webview->GoForward();
            else if (id == kIdReload && impl->webview) impl->webview->Reload();
            else if (id == kIdHome) impl->navigate(impl->config.homepage);
            else if (id == kIdGo) { wchar_t b[2048]={}; GetWindowTextW(impl->url_edit, b, 2047); impl->navigate(to_utf8(b)); }
            else if (id == kIdDl) impl->navigate("horeyeus://downloads/");
            else if (id == kIdShare) { copy_text_win32(hwnd, impl->current_url); impl->set_toast("SHARE LINK COPIED -> " + impl->current_url); }
            else if (id == kIdTheme) impl->navigate("horeyeus://settings/");
            else if (id == kIdMenu) {
                HMENU hmenu = CreatePopupMenu();
                AppendMenuW(hmenu, MF_STRING, kIdMenuNewTab, L"New Home Tab");
                AppendMenuW(hmenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hmenu, MF_STRING, kIdMenuDl, L"Downloads Manager");
                AppendMenuW(hmenu, MF_STRING, kIdMenuHistory, L"History");
                AppendMenuW(hmenu, MF_STRING, kIdMenuBm, L"Bookmarks");
                AppendMenuW(hmenu, MF_STRING, kIdMenuNotes, L"Detective Notes");
                AppendMenuW(hmenu, MF_STRING, kIdMenuAccount, L"Project Account");
                AppendMenuW(hmenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hmenu, MF_STRING, kIdMenuSaveSite, L"Save / Forget Current Site Data");
                AppendMenuW(hmenu, MF_STRING, kIdMenuPrint, L"Print / Save PDF");
                AppendMenuW(hmenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hmenu, MF_STRING, kIdMenuIso, L"Toggle Tab Isolation");
                AppendMenuW(hmenu, MF_STRING, kIdMenuTor, L"Toggle Whole-Browser Tor");
                AppendMenuW(hmenu, MF_STRING, kIdMenuJs, L"Toggle JS Blocker");
                AppendMenuW(hmenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hmenu, MF_STRING, kIdMenuThemes, L"Themes & Custom Studio");
                AppendMenuW(hmenu, MF_STRING, kIdMenuExts, L"Extensions Manager");
                AppendMenuW(hmenu, MF_STRING, kIdMenuSettings, L"All Settings");
                AppendMenuW(hmenu, MF_STRING, kIdMenuDevtools, L"DevTools Inspector");
                AppendMenuW(hmenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hmenu, MF_STRING | MF_GRAYED, 0, L"Reskin");
                const auto& reskins = beta::presets();
                for (size_t i = 0; i < reskins.size(); ++i) {
                    const std::string rid = reskins[i].id;
                    if (!impl->config.beta.is_installed(rid)) continue;
                    const bool on = impl->config.beta.preset == rid || (rid == "classic" && !impl->config.beta.active());
                    AppendMenuW(hmenu, MF_STRING | (on ? MF_CHECKED : MF_UNCHECKED), kIdMenuReskinBase + static_cast<int>(i),
                                to_wide(reskin::display_name(rid)).c_str());
                }
                AppendMenuW(hmenu, MF_STRING, kIdMenuChooseReskins, L"Choose reskins...");
                RECT br{}; GetWindowRect(GetDlgItem(hwnd, kIdMenu), &br);
                TrackPopupMenu(hmenu, TPM_RIGHTALIGN | TPM_TOPALIGN, br.right, br.bottom, 0, hwnd, nullptr);
                DestroyMenu(hmenu);
            }
            else if (id == kIdMenuNewTab) impl->navigate("horeyeus://home/");
            else if (id == kIdMenuDl) impl->navigate("horeyeus://downloads/");
            else if (id == kIdMenuHistory) impl->navigate("horeyeus://history/");
            else if (id == kIdMenuBm) impl->navigate("horeyeus://bookmarks/");
            else if (id == kIdMenuNotes) impl->navigate("horeyeus://notes/");
            else if (id == kIdMenuAccount) impl->navigate("horeyeus://account/");
            else if (id == kIdMenuSaveSite) {
                std::string host = PrivacyManager::extract_site_host(impl->current_url);
                if (host.empty()) impl->set_toast("Open a website first to save site data.");
                else if (impl->privacy.is_site_saved(host)) { impl->privacy.remove_saved_site(host); impl->set_toast("REMOVED SAVED SITE DATA: " + host); }
                else { impl->privacy.save_site_data(host, "{}"); impl->set_toast("SAVED SITE DATA FOR: " + host); }
            }
            else if (id == kIdMenuPrint && impl->webview) impl->webview->ExecuteScript(L"window.print()", nullptr);
            else if (id == kIdMenuIso) impl->execute_command("isolate");
            else if (id == kIdMenuTor) impl->execute_command("tor");
            else if (id == kIdMenuJs) impl->execute_command("js");
            else if (id == kIdMenuThemes) impl->navigate("horeyeus://settings/?tab=themes");
            else if (id == kIdMenuExts) impl->navigate("horeyeus://extensions/");
            else if (id == kIdMenuSettings) impl->navigate("horeyeus://settings/");
            else if (id == kIdMenuDevtools && impl->webview) impl->webview->OpenDevToolsWindow();
            else if (id == kIdMenuChooseReskins) impl->navigate("horeyeus://reskins/");
            else if (id >= kIdMenuReskinBase && id < kIdMenuReskinBase + static_cast<int>(beta::presets().size()))
                impl->switch_reskin(beta::presets()[static_cast<size_t>(id - kIdMenuReskinBase)].id);
            else if (id == kIdRunCmd) { wchar_t b[512]={}; GetWindowTextW(impl->cmd_edit, b, 511); SetWindowTextW(impl->cmd_edit, L""); impl->execute_command(to_utf8(b)); }
            return 0;
        }
        case kMsgVoteDone: {
            std::unique_ptr<VoteDone> done(reinterpret_cast<VoteDone*>(lp));
            if (done) impl->on_vote_done(done.get());
            return 0;
        }
        case kMsgToast: {
            auto* s = reinterpret_cast<std::string*>(lp);
            if (s) { SetWindowTextW(impl->toast_lbl, to_wide(*s).c_str()); delete s; }
            return 0;
        }
        case WM_DESTROY:
            impl->controller.Reset(); impl->webview.Reset();
            impl->privacy.shutdown_and_delete_cache();
            PostQuitMessage(0);
            return 0;
        default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

BrowserApp::BrowserApp(PrivacyManager& privacy, BookmarkManager& bookmarks, UserConfig& config)
    : impl_(std::make_unique<Impl>(privacy, bookmarks, config)) {}
BrowserApp::~BrowserApp() {
    if (impl_->mono_font) DeleteObject(impl_->mono_font);
    if (impl_->bg_brush) DeleteObject(impl_->bg_brush);
    impl_->privacy.shutdown_and_delete_cache();
}
void BrowserApp::init_ui(const std::string& initial_url) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    impl_->initial_url = initial_url;
    impl_->bg_brush = CreateSolidBrush(RGB(9, 11, 16));
    impl_->mono_font = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    WNDCLASSW wc{};
    wc.lpfnWndProc = horeyeus_priv_wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"HoreyeusBaseWindowClass";
    wc.hbrBackground = impl_->bg_brush;
    RegisterClassW(&wc);
    impl_->hwnd = CreateWindowExW(0, wc.lpszClassName, L"HoreYeuS // by roman a. s. arco",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1340, 860,
                                  nullptr, nullptr, wc.hInstance, impl_.get());
    auto mkBtn = [&](int id, const wchar_t* lbl) {
        HWND b = CreateWindowW(L"BUTTON", lbl, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 40, 28,
                               impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), wc.hInstance, nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(impl_->mono_font), TRUE);
    };
    mkBtn(kIdBack, L"\x2190"); mkBtn(kIdFwd, L"\x2192"); mkBtn(kIdReload, L"\x21BB"); mkBtn(kIdHome, L"\x2302");
    mkBtn(kIdGo, L"GO"); mkBtn(kIdDl, L"\x2193"); mkBtn(kIdShare, L"\x2197");
    mkBtn(kIdTheme, L"\x2699"); mkBtn(kIdMenu, L"\x22EE"); mkBtn(kIdRunCmd, L"RUN :");
    impl_->url_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"horeyeus://home/", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      0, 0, 400, 28, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdUrl)), wc.hInstance, nullptr);
    impl_->cmd_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
                                      0, 0, 400, 24, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdCmd)), wc.hInstance, nullptr);
    impl_->toast_lbl = CreateWindowW(L"STATIC", L"HoreYeuS // 100% Free Native Browser (Privacy Controls Opt-In)",
                                     WS_CHILD | WS_VISIBLE, 0, 0, 600, 18, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdToast)), wc.hInstance, nullptr);
    impl_->layout();
    impl_->init_webview();
}
void BrowserApp::run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    CoUninitialize();
}

} // namespace horeyeus

#endif // defined(_WIN32)
