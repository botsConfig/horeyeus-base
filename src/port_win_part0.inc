// Windows port of Linux 2.7.0 "part 0": members of BrowserApp::Impl (the namespace-scope state is in port_win_part0.hpp).
// Included inside `struct BrowserApp::Impl` in browser_ui_windows.cpp. The member names are the ones browser_ui.cpp uses, so
// code ported from the other parts calls them unchanged. Nothing here is a copy of shared logic: the decisions are in the
// shared headers (ui_life, ui_gaps, ui_save, ui_keys, ui_data, site_prefs, content_scripts, closed_tabs_store).

// ==================== PAGE SCRIPT HELPERS ====================
// Evaluates a script in a tab and tells the result when it is the boolean true. The callback runs only while the tab (and the
// app) is still alive. (Linux: eval_js_bool.)
void eval_js_bool(WinTab* t, const std::string& js, std::function<void(WinTab*, bool)> done) {
    if (!t || !t->webview) return;
    std::shared_ptr<bool> ta = t->alive;
    t->webview->ExecuteScript(
        to_wide(js).c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>([t, ta, done = std::move(done)](HRESULT hr, LPCWSTR result) -> HRESULT {
            if (!*ta) return S_OK;
            const bool yes = SUCCEEDED(hr) && result && std::wstring(result) == L"true";
            if (done) done(t, yes);
            return S_OK;
        }).Get());
}
// Runs a script and hands back what it evaluated to as text: `has_value` is false for null, undefined or an error.
// (Linux: eval_js_text.)
void eval_js_text(WinTab* t, const std::string& js, std::function<void(WinTab*, bool has_value, std::string)> done) {
    if (!t || !t->webview) return;
    std::shared_ptr<bool> ta = t->alive;
    t->webview->ExecuteScript(
        to_wide(js).c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>([t, ta, done = std::move(done)](HRESULT hr, LPCWSTR result) -> HRESULT {
            if (!*ta) return S_OK;
            std::string text = (SUCCEEDED(hr) && result) ? json_unquote(to_utf8(result)) : std::string();
            const bool has = SUCCEEDED(hr) && result && text != "null";
            if (done) done(t, has, has ? std::move(text) : std::string());
            return S_OK;
        }).Get());
}

// The tab that owns a view (nullptr when it is gone).
WinTab* tab_of_view(ICoreWebView2* v) {
    for (auto& t : tabs) if (v && t->webview.Get() == v) return t.get();
    return nullptr;
}
TabExtra& tab_extra(WinTab* t) { return t->extra; }

bool private_tab_part0(const WinTab* t) const { return !t || t->isolated || t->tor || config.tor_whole_browser; }

// ==================== MEMORY SAVER (A77) AND LAZY TABS (A76) ====================
// WebKitGTK unloads the page and keeps its session state. WebView2 has the same idea built in: TrySuspend frees the page's
// memory and Resume brings it back with its state (scroll, forms, history), so no reload and no session state are needed.
// The tab must be hidden for TrySuspend; the caller (idle timer, tab menu) has made all the checks.
void memory_saver_put_to_sleep(WinTab* t) {
    if (!t || !t->webview || t->extra.sleeping || t == cur) return;
    ComPtr<ICoreWebView2_3> w3;
    if (FAILED(t->webview.As(&w3)) || !w3) return;
    if (t->controller) t->controller->put_IsVisible(FALSE);
    std::shared_ptr<bool> ta = t->alive;
    w3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>([this, t, ta](HRESULT hr, BOOL ok) -> HRESULT {
        if (!*ta || !*alive) return S_OK;
        if (SUCCEEDED(hr) && ok) { t->extra.sleeping = true; invalidate_tabbar(); }  // [gaps] A77: the label is dimmed
        return S_OK;
    }).Get());
}
// Wake-up: the page comes back as it was; the scroll position is kept by the engine.
void memory_saver_wake(WinTab* t) {
    if (!t || !t->webview) return;
    TabExtra& ex = t->extra;
    if (!ex.sleeping) return;
    ex.sleeping = false;
    ex.last_active = memory_saver_now();
    ComPtr<ICoreWebView2_3> w3;
    if (SUCCEEDED(t->webview.As(&w3)) && w3) w3->Resume();
    invalidate_tabbar();
}
// [life] A76: the address a session file holds for a tab. A tab that was never loaded keeps its pending address.
std::string life_session_address(WinTab* t) {
    if (!t) return std::string();
    std::string view_uri;
    if (t->webview) {
        LPWSTR src = nullptr;
        if (SUCCEEDED(t->webview->get_Source(&src)) && src) view_uri = to_utf8(src);
        CoTaskMemFree(src);
    }
    const bool lazy = t->extra.lazy;
    return ui_life::session_address(t->url, lazy ? t->url : std::string(), lazy, view_uri);
}

// ==================== FORCED DARK MODE ====================
// The browser decides per page (guard script) and then adds or removes one style sheet. Web pages only.
void force_dark_apply_to_view(WinTab* t) {
    if (!t || !t->webview || t->goudp_view || t->internal_doc || !is_web_uri(t->url)) return;
    eval_js_bool(t, force_dark_guard_js(), [](WinTab* tt, bool apply) {
        if (!apply || !g_force_dark_on || !tt->webview || !is_web_uri(tt->url)) return;
        tt->webview->ExecuteScript(to_wide(force_dark_apply_js()).c_str(), nullptr);
    });
}
// The setting changed: every open page follows.
void force_dark_setting_changed() {
    g_force_dark_on = config.force_dark_web;
    for (auto& t : tabs) {
        if (!t->webview || t->goudp_view || t->internal_doc) continue;
        if (g_force_dark_on) force_dark_apply_to_view(t.get());
        else t->webview->ExecuteScript(to_wide(force_dark_remove_js()).c_str(), nullptr);
    }
}

// ==================== PER-SITE SETTINGS APPLIED TO A VIEW ====================
// Called before a navigation commits (typed address, link, back/forward). Isolated and Tor tabs never read the stored site
// preferences. The user agent is a WebView2 setting; pop-ups are decided when the page asks (site_allows_popups); autoplay
// has no per-view switch in WebView2, so a site set to Block gets a document-created script (autoplay_block_js).
bool site_allows_popups(WinTab* t) {
    if (private_tab_part0(t) || !is_web_uri(t->url)) return config.allow_popups;
    const std::string host = SitePrefs::host_of(t->url);
    const Perm p = host.empty() ? Perm::Ask : g_site_prefs.permission(host, "popups");
    return p == Perm::Allow ? true : p == Perm::Block ? false : config.allow_popups;
}
void apply_site_view_settings(WinTab* t, const std::string& url) {
    if (!t || !t->webview || t->goudp_view) return;
    const bool priv = private_tab_part0(t);
    ComPtr<ICoreWebView2Settings> st;
    ComPtr<ICoreWebView2Settings2> s2;
    if (SUCCEEDED(t->webview->get_Settings(&st)) && st && SUCCEEDED(st.As(&s2)) && s2) {
        const std::string ua = site_ua_for(url, priv);
        s2->put_UserAgent(to_wide(ua.empty() ? build_user_agent() : ua).c_str());
    }
    const std::string host = (!priv && is_web_uri(url)) ? SitePrefs::host_of(url) : std::string();
    const bool block_autoplay = !host.empty() && g_site_prefs.permission(host, "autoplay") == Perm::Block;
    if (!t->extra.autoplay_script.empty()) {
        t->webview->RemoveScriptToExecuteOnDocumentCreated(t->extra.autoplay_script.c_str());
        t->extra.autoplay_script.clear();
    }
    if (block_autoplay) {
        std::shared_ptr<bool> ta = t->alive;
        t->webview->AddScriptToExecuteOnDocumentCreated(
            to_wide(autoplay_block_js()).c_str(),
            Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([t, ta](HRESULT hr, LPCWSTR id) -> HRESULT {
                if (*ta && SUCCEEDED(hr) && id) t->extra.autoplay_script = id;
                return S_OK;
            }).Get());
    }
}
// The setting changed (Settings or the site menu): every tab of that site (or every tab) follows.
void apply_site_view_settings_all(const std::string& only_host = std::string()) {
    for (auto& t : tabs) {
        if (!t->webview || t->goudp_view) continue;
        if (!only_host.empty() && SitePrefs::host_of(t->url) != only_host) continue;
        apply_site_view_settings(t.get(), t->url);
    }
}

// ==================== SITE PERMISSION PROMPTS ====================
// WebView2 raises PermissionRequested with a deferral. A stored Allow or Block answers at once; otherwise the request waits in
// g_perm_queue and a native popup menu at the address bar asks (header "<host> wants to ...", Allow, Block, and the same two
// with "remember for this site"). Dismissing the menu denies. Other kinds keep WebView2's own handling.
bool perm_prompt_open = false;

void perm_finish(PermPending& p, bool allow, bool remember) {
    if (allow && std::find(p.kinds.begin(), p.kinds.end(), "notifications") != p.kinds.end() && p.tab)
        g_notif_session_allow.insert({p.tab->id, p.host});
    if (p.can_remember && remember) {
        for (const auto& k : p.kinds) g_site_prefs.set_permission(p.host, k, allow ? Perm::Allow : Perm::Block);
        site_prefs_save();
    }
    if (p.args) {
        ComPtr<ICoreWebView2PermissionRequestedEventArgs3> a3;
        if (SUCCEEDED(p.args.As(&a3)) && a3) a3->put_SavesInProfile(FALSE);  // our own site_prefs.ini is the one store
        p.args->put_State(allow ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
    }
    if (p.deferral) p.deferral->Complete();
}
void perm_prompt_front() {
    while (!g_perm_queue.empty() && *alive) {
        PermPending p = std::move(g_perm_queue.front());
        g_perm_queue.pop_front();
        if (!p.tab_alive || !*p.tab_alive) { perm_finish(p, false, false); continue; }
        enum { kAllow = 1, kBlock, kAllowKeep, kBlockKeep };
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | MF_DISABLED, 0, to_wide(p.host + " wants to " + p.what).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, kAllow, L"Allow");
        AppendMenuW(m, MF_STRING, kBlock, L"Block");
        if (p.can_remember) {
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(m, MF_STRING, kAllowKeep, L"Allow and remember for this site");
            AppendMenuW(m, MF_STRING, kBlockKeep, L"Block and remember for this site");
        }
        RECT r{};
        GetWindowRect(url_edit ? url_edit : hwnd, &r);
        SetForegroundWindow(hwnd);
        const int pick = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, hwnd, nullptr);
        DestroyMenu(m);
        const bool still = *p.tab_alive;  // the tab may have closed while the menu was open
        perm_finish(p, still && (pick == kAllow || pick == kAllowKeep), still && (pick == kAllowKeep || pick == kBlockKeep));
    }
    perm_prompt_open = false;
}
void perm_show_front() {
    if (perm_prompt_open || g_perm_queue.empty()) return;
    perm_prompt_open = true;
    post_ui([this]() { perm_prompt_front(); });
}
// Denies everything still waiting for this tab (it navigated away or was closed).
void perm_drop_view(WinTab* t) {
    if (!t) return;
    for (auto it = g_notif_session_allow.begin(); it != g_notif_session_allow.end();)
        it = it->first == t->id ? g_notif_session_allow.erase(it) : std::next(it);
    for (auto it = g_perm_queue.begin(); it != g_perm_queue.end();) {
        if (it->tab == t) { perm_finish(*it, false, false); it = g_perm_queue.erase(it); }
        else ++it;
    }
}
void tab_permission_requested(WinTab* t, ICoreWebView2PermissionRequestedEventArgs* args) {
    if (!t || !args || t->goudp_view) return;
    LPWSTR uriw = nullptr;
    args->get_Uri(&uriw);
    const std::string uri = uriw ? to_utf8(uriw) : std::string();
    CoTaskMemFree(uriw);
    if (!is_web_uri(uri)) return;  // built-in pages keep WebView2's default
    COREWEBVIEW2_PERMISSION_KIND kind{};
    args->get_PermissionKind(&kind);
    std::vector<std::string> kinds;
    std::string what;
    switch (kind) {
        case COREWEBVIEW2_PERMISSION_KIND_CAMERA: kinds = {"camera"}; what = "use your camera"; break;
        case COREWEBVIEW2_PERMISSION_KIND_MICROPHONE: kinds = {"microphone"}; what = "use your microphone"; break;
        case COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION: kinds = {"location"}; what = "use your location"; break;
        case COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS: kinds = {"notifications"}; what = "show notifications"; break;
        default: return;  // other kinds keep WebView2's default
    }
    auto set_state = [&](bool allow) {
        ComPtr<ICoreWebView2PermissionRequestedEventArgs3> a3;
        if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&a3))) && a3) a3->put_SavesInProfile(FALSE);
        args->put_State(allow ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
    };
    const std::string host = SitePrefs::host_of(uri);
    const bool tor = t->tor || config.tor_whole_browser;
    if (tor || host.empty()) { set_state(false); return; }
    const bool store = !t->isolated;  // an isolated tab asks every time and remembers nothing
    bool any_block = false, all_allow = store;
    if (store) {
        for (const auto& k : kinds) {
            const Perm p = g_site_prefs.permission(host, k);
            if (p == Perm::Block) any_block = true;
            if (p != Perm::Allow) all_allow = false;
        }
    }
    if (any_block) { set_state(false); return; }
    if (all_allow) { set_state(true); return; }
    if (g_perm_queue.size() >= 6) { set_state(false); return; }
    PermPending p;
    p.args = args;
    args->GetDeferral(&p.deferral);
    p.tab = t;
    p.tab_alive = t->alive;
    p.host = host;
    p.kinds = kinds;
    p.what = what;
    p.can_remember = store;
    g_perm_queue.push_back(std::move(p));
    perm_show_front();
}

// ==================== NOTICES (A66, B91) ====================
// WebKitGTK uses the freedesktop notification service. Here: the task bar button flashes, and the notice is a Shell balloon
// (a hidden notification-area icon). A click on the balloon is the "default" action. Balloons have no buttons, so the labelled
// actions of a download notice (B91) cannot be shown: a click runs the first of them ("Open").
struct NoticeAction { std::string key, label; std::function<void()> run; };
std::function<void()> notice_click;
bool notice_icon_added = false;
static constexpr UINT kNoticeIconId = 0x7050;

// A notice for a window that is not the focused one: the task bar button flashes until the window comes to the front.
void notice_window_if_unfocused() {
    if (!hwnd || GetForegroundWindow() == hwnd) return;
    FLASHWINFO fi{};
    fi.cbSize = sizeof(fi);
    fi.hwnd = hwnd;
    fi.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    FlashWindowEx(&fi);
}
void notice_icon_remove() {
    if (!notice_icon_added || !hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kNoticeIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    notice_icon_added = false;
}
void desktop_notify(const NoticeText& text, std::function<void()> on_click, std::function<void()> on_unavailable,
                    std::vector<NoticeAction> actions = {}) {
    if (!hwnd) { if (on_unavailable) on_unavailable(); return; }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kNoticeIconId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_INFO | NIF_STATE;
    nid.uCallbackMessage = kMsgNoticeIcon;
    nid.dwState = NIS_HIDDEN;  // no permanent icon: only the balloon
    nid.dwStateMask = NIS_HIDDEN;
    HICON ic = reinterpret_cast<HICON>(SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0));
    nid.hIcon = ic ? ic : LoadIconW(nullptr, IDI_APPLICATION);
    wcsncpy_s(nid.szTip, L"PEROW", _TRUNCATE);
    wcsncpy_s(nid.szInfoTitle, to_wide(text.summary).c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, to_wide(text.body).c_str(), _TRUNCATE);
    nid.dwInfoFlags = NIIF_INFO;
    if (!Shell_NotifyIconW(notice_icon_added ? NIM_MODIFY : NIM_ADD, &nid)) {
        notice_icon_added = false;
        if (on_unavailable) on_unavailable();
        return;
    }
    notice_icon_added = true;
    if (on_click) notice_click = std::move(on_click);
    else if (!actions.empty()) notice_click = std::move(actions.front().run);
    else notice_click = nullptr;
}
// A balloon was clicked, timed out or hidden (kMsgNoticeIcon in the window procedure).
void notice_icon_event(LPARAM lp) {
    const UINT ev = LOWORD(lp);
    if (ev == NIN_BALLOONUSERCLICK) {
        std::function<void()> fn = std::move(notice_click);
        notice_click = nullptr;
        notice_icon_remove();
        if (fn && *alive) fn();
    } else if (ev == NIN_BALLOONTIMEOUT || ev == NIN_BALLOONHIDE) {
        notice_click = nullptr;
        notice_icon_remove();
    }
}
// [gaps] B91: "Open" / "Show in folder" of a finished download, from its own saved path (never from page input). Programs and
// scripts are not opened (the Downloads page rule); a file that is gone says so.
void gaps_open_download(const std::string& dest_path, bool show_folder) {
    if (dest_path.empty()) return;
    std::error_code ec;
    const fs::path dest = UserConfig::path_from_utf8(dest_path);
    if (!fs::exists(dest, ec)) { set_toast("The file is gone: " + dest.filename().string()); return; }
    if (show_folder) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + dest.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    if (!ui_gaps::download_openable(dest.filename().string())) {
        set_toast("Programs are not opened from here; use Show in folder.");
        return;
    }
    open_path_detached(dest.string());
}
// A web notification from a page that was allowed to notify: the text is shown as a balloon (plain text, cut short); the toast
// is the fallback. Only for an Allow stored for the site or a click on Allow for this page (g_notif_session_allow).
void tab_notification_received(WinTab* t, ICoreWebView2NotificationReceivedEventArgs* args) {
    if (!t || !args) return;
    args->put_Handled(TRUE);  // WebView2 shows nothing of its own; this browser decides below
    LPWSTR origin = nullptr;
    args->get_SenderOrigin(&origin);
    const std::string host = origin ? SitePrefs::host_of(to_utf8(origin)) : std::string();
    CoTaskMemFree(origin);
    if (host.empty() || (g_site_prefs.permission(host, "notifications") != Perm::Allow && !g_notif_session_allow.count({t->id, host}))) return;
    ComPtr<ICoreWebView2Notification> n;
    if (FAILED(args->get_Notification(&n)) || !n) return;
    LPWSTR title = nullptr, body = nullptr;
    n->get_Title(&title);
    n->get_Body(&body);
    const std::string ntitle = title ? to_utf8(title) : std::string(), nbody = body ? to_utf8(body) : std::string();
    CoTaskMemFree(title);
    CoTaskMemFree(body);
    const int tab_id = t->id;
    const std::string line = notification_line(host, ntitle, nbody);
    auto toast = [this, line]() { set_toast(line); notice_window_if_unfocused(); };
    if (private_tab_part0(t)) { toast(); return; }  // isolated and Tor tabs get the toast only
    desktop_notify(web_notice_text(host, ntitle, nbody),
                   [this, tab_id]() {
                       if (WinTab* x = find_tab_id(tab_id)) select_tab(x);
                       if (hwnd) { ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(hwnd); }
                   },
                   toast);
    notice_window_if_unfocused();
}

// ==================== PAGE CERTIFICATE (page info) ====================
// WebView2 has no certificate object. The DevTools Security domain reports it with the visible security state.
void tab_security_events(WinTab* t) {
    if (!t || !t->webview || t->goudp_view) return;
    std::shared_ptr<bool> ta = t->alive;
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> rcv;
    if (FAILED(t->webview->GetDevToolsProtocolEventReceiver(L"Security.visibleSecurityStateChanged", &rcv)) || !rcv) return;
    EventRegistrationToken token{};
    rcv->add_DevToolsProtocolEventReceived(
        Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
            [t, ta](ICoreWebView2*, ICoreWebView2DevToolsProtocolEventReceivedEventArgs* a) -> HRESULT {
                if (!*ta || !a) return S_OK;
                LPWSTR js = nullptr;
                a->get_ParameterObjectAsJson(&js);
                const std::string text = js ? to_utf8(js) : std::string();
                CoTaskMemFree(js);
                passkeys::Json j;
                t->extra.certificate = {};
                if (text.size() > 65536 || !passkeys::json_parse(text, j, 12)) return S_OK;
                const passkeys::Json* vs = j.find("visibleSecurityState");
                const passkeys::Json* cert = vs ? vs->find("certificateSecurityState") : nullptr;
                if (!cert) return S_OK;
                auto str = [&](const char* k) {
                    const passkeys::Json* m = cert->find(k);
                    return (m && m->is_string()) ? m->string : std::string();
                };
                const std::string subj = str("subjectName"), iss = str("issuer");
                page_facts::Certificate out;
                out.subject = page_facts::as_common_name(page_facts::cut_text(subj, 200));
                out.issuer = page_facts::as_common_name(page_facts::cut_text(iss, 200));
                const passkeys::Json* until = cert->find("validTo");  // unix seconds
                if (until && until->is_number() && until->number > 0 && until->number < 253402300800.0)
                    out.valid_until = static_cast<int64_t>(until->number);
                const passkeys::Json* state = vs->find("securityState");
                out.problems = state && state->is_string() && state->string == "insecure";
                t->extra.certificate = out;
                return S_OK;
            }).Get(),
        &token);
    t->webview->CallDevToolsProtocolMethod(L"Security.enable", L"{}", nullptr);
}
// The certificate of a loaded https page (empty when unknown).
page_facts::Certificate certificate_for(WinTab* t) {
    return (t && t->url.rfind("https://", 0) == 0) ? t->extra.certificate : page_facts::Certificate{};
}

// ==================== TAB HOOKS CALLED FROM THE PORT FILE ====================
// One call from setup_tab for every page tab: scripts, DevTools events, permission and notification handlers.
void tab_attach_part0(WinTab* t) {
    if (!t || !t->webview) return;
    std::shared_ptr<bool> ta = t->alive;
    ICoreWebView2* wvp = t->webview.Get();
    EventRegistrationToken token{};
    ComPtr<ICoreWebView2Settings> st;
    if (SUCCEEDED(wvp->get_Settings(&st)) && st) st->put_IsStatusBarEnabled(FALSE);  // [keys] A31: the hovered link shows in the link bar (p1_link_set), not in WebView2's bubble
    if (t->goudp_view) return;  // an app tab gets none of this
    // Web pages only (the guard in web_pages_only_js): scroll position memory, and video speed keys in every frame.
    const std::string deferred_pre = "(function(){function r(){try{";
    const std::string deferred_post = "}catch(_){}}if(document.readyState==='loading')document.addEventListener('DOMContentLoaded',r);else r();})();";
    wvp->AddScriptToExecuteOnDocumentCreated(to_wide(deferred_pre + web_pages_only_js(scroll_save_js()) + deferred_post).c_str(), nullptr);
    wvp->AddScriptToExecuteOnDocumentCreated(to_wide(deferred_pre + web_pages_only_js(video_speed_js()) + deferred_post).c_str(), nullptr);
    wvp->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                if (*ta && *alive) tab_permission_requested(t, args);
                return S_OK;
            }).Get(),
        &token);
    ComPtr<ICoreWebView2_24> w24;
    if (SUCCEEDED(t->webview.As(&w24)) && w24)
        w24->add_NotificationReceived(
            Callback<ICoreWebView2NotificationReceivedEventHandler>(
                [this, t, ta](ICoreWebView2*, ICoreWebView2NotificationReceivedEventArgs* args) -> HRESULT {
                    if (*ta && *alive) tab_notification_received(t, args);
                    return S_OK;
                }).Get(),
            &token);
    tab_security_events(t);
}
// A navigation is about to start (NavigationStarting): per-site settings for the address it goes to, and the end of the old page's
// permission questions.
void tab_navigation_starting_part0(WinTab* t, const std::string& url) {
    if (!t || t->goudp_view) return;
    perm_drop_view(t);
    t->extra.certificate = {};
    apply_site_view_settings(t, url);
}
// A navigation finished (NavigationCompleted): forced dark mode and the scroll position after back/forward.
void tab_navigation_completed_part0(WinTab* t, bool ok) {
    if (!t || !ok || t->goudp_view || t->internal_doc) return;
    g_force_dark_on = config.force_dark_web;
    if (g_force_dark_on) force_dark_apply_to_view(t);
    TabExtra& ex = t->extra;
    if (ex.back_forward) {
        ex.back_forward = false;
        const auto hit = ex.scroll.find(t->url);
        if (hit != ex.scroll.end() && hit->second > 0) t->webview->ExecuteScript(to_wide(scroll_restore_js(hit->second)).c_str(), nullptr);
    }
}

// ==================== SHARE MENU (A95) ====================
// A small menu (Copy link, Copy as Markdown link, QR code) instead of copying at once. It opens on the next turn of the message
// loop, so the menu or button that started it is gone first.
void share_current_url() {
    if (!cur || cur->url.empty()) return;
    RECT r{};
    GetWindowRect(GetDlgItem(hwnd, kIdShare) && IsWindowVisible(GetDlgItem(hwnd, kIdShare)) ? GetDlgItem(hwnd, kIdShare) : (url_edit ? url_edit : hwnd), &r);
    const POINT at{r.left, r.bottom};
    const int id = cur->id;
    post_ui([this, at, id]() {
        WinTab* tab = find_tab_id(id);
        if (!tab || tab->url.empty()) return;
        ctx_begin();
        ctx_add(L"Copy link", [this, id]() {
            WinTab* x = find_tab_id(id);
            if (!x || x->url.empty()) return;
            copy_text_win32(hwnd, x->url);
            set_toast("SHARE LINK COPIED -> " + x->url);
        }, false, L"\xE71B");
        ctx_add(L"Copy as Markdown link", [this, id]() {
            WinTab* x = find_tab_id(id);
            if (!x || x->url.empty()) return;
            copy_text_win32(hwnd, markdown_link(x->title, x->url));
            set_toast("Markdown link copied");
        });
        ctx_add(L"QR code", [this, id]() {
            WinTab* x = find_tab_id(id);
            if (!x || x->url.empty()) return;
            g_qr_url = x->url;
            // The code opens in a tab of the same kind (isolated / Tor), so the address never reaches a standard tab.
            for (auto& t : tabs)
                if (t->url.rfind("perow://qr", 0) == 0 && t->isolated == x->isolated && t->tor == x->tor) {
                    select_tab(t.get());
                    navigate_tab(t.get(), "perow://qr/");
                    return;
                }
            open_tab("perow://qr/", true, x->isolated, x->tor);
        });
        ctx_show(at);
    });
}

// ==================== READER MODE (article reader first) ====================
// Replaces the plain CSS reader as the first try: the article reader (reader_extract_js) opens when the page has an article; the
// CSS reader is the fallback, except when the reader was started by a stored per-site choice (g_reader_auto).
void toggle_reader_mode() {
    if (!is_web(cur)) { set_toast("Reader mode works on websites."); return; }
    if (!cur->reader) {
        WinTab* tab = cur;
        const int id = tab->id;
        const bool allow_fallback = !g_reader_auto;
        g_reader_auto = false;
        eval_js_bool(tab, reader_extract_js("Back to page", {}, false), [this, id, allow_fallback](WinTab* x, bool opened) {
            if (find_tab_id(id) != x) return;
            if (opened) { set_toast("READER MODE ON (press Esc or the button to close)"); return; }
            if (!allow_fallback) return;
            x->reader = true;
            x->webview->ExecuteScript(to_wide(port::reader_mode_script(config.palette(), true)).c_str(), nullptr);
            set_toast("READER MODE ON (click again to restore full layout)");
        });
        return;
    }
    cur->reader = false;
    cur->webview->ExecuteScript(to_wide(port::reader_mode_script(config.palette(), false)).c_str(), nullptr);
    set_toast("READER MODE OFF");
}

// ==================== READING LIST (A47, offline copies) ====================
// The word count of the page just saved, so the reading page can say "N min read". Nothing is sent anywhere.
void reading_count_words(WinTab* t) {
    if (!t || !t->webview || t->goudp_view || t->reader || t->internal_doc) return;
    const std::string saved_url = t->url;
    eval_js_text(t, ui_data::word_count_js(), [this, saved_url](WinTab* x, bool has, std::string text) {
        if (!has || x->url != saved_url) return;  // the tab moved on: that count is for another page
        const int words = ui_data::reading_words_clamped(std::strtod(text.c_str(), nullptr));
        if (words > 0) reading.set_words(saved_url, words);
    });
}
// Offline copies of items that left the list are deleted.
void reading_delete_evicted() {
    for (const std::string& gone : reading.take_evicted_offline_paths())
        delete_offline_copy(UserConfig::path_to_utf8(UserConfig::path_from_utf8(bookmarks.storage_dir()) / "reading_offline"), gone);
}

// ==================== SAVE PAGE AS (A56) AND SAVE AS PDF (A65) ====================
// A save dialog that confirms an overwrite; the suggested name is made from the title (page_save_name). MHTML comes from the
// DevTools Page.captureSnapshot call, the PDF from WebView2's PrintToPdf (no print dialog, no printer).
std::string save_dialog_pick(const wchar_t* title, const std::string& folder, const std::string& name, const wchar_t* filter, const wchar_t* ext) {
    wchar_t file[MAX_PATH * 2] = {};
    wcsncpy_s(file, to_wide(name).c_str(), _TRUNCATE);
    const std::wstring dir = to_wide(folder);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(file) / sizeof(file[0]));
    ofn.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
    ofn.lpstrTitle = title;
    ofn.lpstrDefExt = ext;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetSaveFileNameW(&ofn) ? to_utf8(file) : std::string();
}

void save_page_as() {
    if (!cur || !cur->webview || cur->goudp_view) return;
    const std::string url = cur->url;
    if (is_goudp_url(url) || url.rfind("go://", 0) == 0 || url.rfind("perow://", 0) == 0) { set_toast("This page cannot be saved."); return; }
    const std::string suggested = page_save_name(cur->title, url, ".mhtml");
    const std::string picked = save_dialog_pick(L"Save page as", config.download_folder(platform::downloads_dir()).string(), suggested,
                                                L"Web page, single file (*.mhtml)\0*.mhtml\0All files\0*.*\0", L"mhtml");
    if (picked.empty()) return;
    std::shared_ptr<bool> ta = cur->alive;
    set_toast("Saving the page...");
    cur->webview->CallDevToolsProtocolMethod(
        L"Page.captureSnapshot", L"{\"format\":\"mhtml\"}",
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([this, ta, picked](HRESULT hr, LPCWSTR json) -> HRESULT {
            if (!*ta || !*alive) return S_OK;
            bool ok = false;
            // The snapshot can be large: the member "data" is cut out by hand (string escapes are skipped) and decoded.
            const std::string text = (SUCCEEDED(hr) && json) ? to_utf8(json) : std::string();
            const size_t k = text.find("\"data\":\"");
            if (k != std::string::npos) {
                const size_t from = k + 7;
                size_t to = from + 1;
                while (to < text.size() && text[to] != '"') to += (text[to] == '\\') ? 2 : 1;
                if (to < text.size()) {
                    const std::string data = json_unquote(text.substr(from, to - from + 1));
                    std::ofstream out(UserConfig::path_from_utf8(picked), std::ios::binary | std::ios::trunc);
                    out.write(data.data(), static_cast<std::streamsize>(data.size()));
                    ok = out.good();
                }
            }
            set_toast(ok ? "SAVED PAGE: " + picked : std::string("The page could not be saved."));
            return S_OK;
        }).Get());
}

void save_page_pdf() {
    if (!cur || !cur->webview || cur->goudp_view) return;
    const std::string url = cur->url;
    if (is_goudp_url(url) || url.rfind("go://", 0) == 0) { set_toast("This page cannot be saved."); return; }
    ComPtr<ICoreWebView2_7> w7;
    if (FAILED(cur->webview.As(&w7)) || !w7) { set_toast("The PDF could not be saved."); return; }
    const std::string suggested = page_save_name(cur->title, url, ".pdf");
    const std::string picked = save_dialog_pick(L"Save as PDF", config.download_folder(platform::downloads_dir()).string(), suggested,
                                                L"PDF document (*.pdf)\0*.pdf\0All files\0*.*\0", L"pdf");
    if (picked.empty()) return;
    std::shared_ptr<bool> ta = cur->alive;
    set_toast("Saving the PDF...");
    w7->PrintToPdf(to_wide(picked).c_str(), nullptr,
                   Callback<ICoreWebView2PrintToPdfCompletedHandler>([this, ta, picked](HRESULT hr, BOOL ok) -> HRESULT {
                       if (!*ta || !*alive) return S_OK;
                       set_toast(SUCCEEDED(hr) && ok ? "SAVED PDF: " + picked : std::string("The PDF could not be saved."));
                       return S_OK;
                   }).Get());
}

// ==================== COOKIES AT EXIT (fix #2) ====================
// Settings -> Privacy "Clear cookies when the browser closes": deletes every cookie of the shared profile except those of the
// kept sites (UserConfig::keeps_cookies_for), waiting at most 2 seconds (the message loop keeps running meanwhile). Call it
// while the window and the tabs are still alive (WM_CLOSE), before anything is torn down. The cookie file copy of the Linux
// version (saved-session data) has no equivalent: WebView2 keeps its profile folder itself.
void clear_cookies_at_exit() {
    if (!config.clear_cookies_on_exit) return;
    WinTab* src = nullptr;
    for (auto& t : tabs) if (t->webview && !t->isolated && !t->goudp_view) { src = t.get(); break; }
    if (!src) return;
    ComPtr<ICoreWebView2_2> w2;
    ComPtr<ICoreWebView2CookieManager> cm;
    if (FAILED(src->webview.As(&w2)) || !w2 || FAILED(w2->get_CookieManager(&cm)) || !cm) return;
    struct State { int pending = 0; bool listed = false; };
    auto st = std::make_shared<State>();
    UserConfig keep;
    keep.cookie_keep_sites = config.cookie_keep_sites;
    cm->GetCookies(nullptr, Callback<ICoreWebView2GetCookiesCompletedHandler>(
        [st, cm, keep](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
            UINT n = 0;
            if (SUCCEEDED(hr) && list) list->get_Count(&n);
            for (UINT i = 0; i < n; ++i) {
                ComPtr<ICoreWebView2Cookie> ck;
                if (FAILED(list->GetValueAtIndex(i, &ck)) || !ck) continue;
                LPWSTR dom = nullptr;
                ck->get_Domain(&dom);
                const std::string key = cookie_site_key(dom ? to_utf8(dom).c_str() : "");
                CoTaskMemFree(dom);
                if (!keep.keeps_cookies_for(key)) cm->DeleteCookie(ck.Get());
            }
            st->listed = true;
            return S_OK;
        }).Get());
    const ULONGLONG deadline = GetTickCount64() + 2000;
    while (GetTickCount64() < deadline && !st->listed) {
        MSG msg;
        if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        else MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    }
}

// ==================== PAGE INFO AND VIEW SOURCE (run_action "page_info" / "view_source") ====================
// Linux: run_action page_info / view_source. The pages (perow://page-info/, perow://source/) are built by part 3 from
// g_page_info_* and g_source_*; these fill the state and open (or reload) the one page tab.
void open_or_reload_page(const char* prefix, const std::string& url) {
    for (const auto& t : tabs) if (t->url.rfind(prefix, 0) == 0) { select_tab(t.get()); navigate_tab(t.get(), url); return; }
    open_tab(url, true);
}
void page_info_open() {
    if (!cur || !cur->webview) return;
    WinTab* tab = cur;
    const std::string url = tab->url;
    g_page_info_target = url.size() > 2048 ? std::string() : url;
    g_page_info_failed = p3_on_error_page(tab);
    g_page_info_certificate = (is_web_uri(url) && url.rfind("https://", 0) == 0 && !g_page_info_failed) ? certificate_for(tab) : page_facts::Certificate{};
    g_page_info_tor = tab->tor || config.tor_whole_browser;
    g_page_info_private = tab->isolated || g_page_info_tor;
    g_page_info_cookies = 0;
    const std::string host = SitePrefs::host_of(url);
    if (host.empty() || tab->goudp_view) { open_or_reload_page("perow://page-info", "perow://page-info/"); return; }
    std::shared_ptr<bool> ia = alive;
    p3_list_cookies(tab->webview.Get(), L"", [this, host, ia](ComPtr<ICoreWebView2CookieManager>, std::vector<P3Cookie>& cookies) {
        if (!*ia) return;
        int n = 0;
        for (const auto& c : cookies) {
            std::string dom = c.row.domain;
            while (!dom.empty() && dom.front() == '.') dom.erase(dom.begin());
            for (auto& ch : dom) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (dom == host || (dom.size() > host.size() && dom.compare(dom.size() - host.size(), host.size(), host) == 0 &&
                                dom[dom.size() - host.size() - 1] == '.') ||
                (host.size() > dom.size() && host.compare(host.size() - dom.size(), dom.size(), dom) == 0 &&
                 host[host.size() - dom.size() - 1] == '.'))
                ++n;
        }
        g_page_info_cookies = n;
        open_or_reload_page("perow://page-info", "perow://page-info/");
    });
}
// WebKit hands over the main resource; WebView2 has no such call, so the DevTools protocol gives the main frame id
// (Page.getFrameTree) and then its document as received (Page.getResourceContent).
void view_source_open() {
    if (!cur || !cur->webview) return;
    const std::string url = cur->url;
    if (!source_viewable(url)) { set_toast("The source of this page cannot be shown: only web and file pages have a viewable source."); return; }
    const int id = cur->id;
    std::shared_ptr<bool> ta = cur->alive, ia = alive;
    cur->webview->CallDevToolsProtocolMethod(L"Page.getFrameTree", L"{}",
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([this, id, ta, ia, url](HRESULT hr, LPCWSTR json) -> HRESULT {
            if (!*ia || !*ta) return S_OK;
            WinTab* t = find_tab_id(id);
            if (!t || !t->webview) return S_OK;
            std::string frame;
            passkeys::Json j;
            if (SUCCEEDED(hr) && json && passkeys::json_parse(to_utf8(json), j, 64) && j.is_object()) {
                const passkeys::Json* ft = j.find("frameTree");
                const passkeys::Json* fr = ft ? ft->find("frame") : nullptr;
                const passkeys::Json* fid = fr ? fr->find("id") : nullptr;
                if (fid && fid->is_string()) frame = fid->string;
            }
            if (frame.empty()) { set_toast("This page has not loaded yet."); return S_OK; }
            const std::string params = "{\"frameId\":" + passkeys::json_quote(frame) + ",\"url\":" + passkeys::json_quote(url) + "}";
            t->webview->CallDevToolsProtocolMethod(L"Page.getResourceContent", to_wide(params).c_str(),
                Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>([this, ta, ia, url](HRESULT hr2, LPCWSTR body) -> HRESULT {
                    if (!*ia || !*ta) return S_OK;
                    passkeys::Json r;
                    const passkeys::Json* content = nullptr;
                    if (SUCCEEDED(hr2) && body && passkeys::json_parse(to_utf8(body), r, 4) && r.is_object()) content = r.find("content");
                    if (!content || !content->is_string()) { set_toast("The source of this page is not available."); return S_OK; }
                    const passkeys::Json* b64 = r.find("base64Encoded");
                    std::string data = (b64 && b64->type == passkeys::Json::Type::Bool && b64->boolean) ? platform::base64_decode(content->string) : content->string;
                    const bool cut = data.size() > kSourceCap;
                    if (cut) { data.resize(kSourceCap); data += "\n... (shown up to 5 MB, the page is larger)\n"; }
                    g_source_text = std::move(data);
                    g_source_url = url;
                    open_or_reload_page("perow://source", "perow://source/");
                    return S_OK;
                }).Get());
            return S_OK;
        }).Get());
}

// ==================== MENU ENTRIES ====================
// One command range for the entries of this part (WM_COMMAND hook: menu_command_part0).
void menu_command_part0(int id) {
    switch (id) {
        case kIdMenuP0NewWindow: run_action("new_window"); break;
        case kIdMenuP0ReopenWindow: run_action("reopen_window"); break;
        case kIdMenuP0Recent: open_tab("perow://recently-closed/", true); break;
        case kIdMenuP0ViewSource: run_action("view_source"); break;
        case kIdMenuP0PageInfo: run_action("page_info"); break;
        case kIdMenuP0SavePage: save_page_as(); break;
        case kIdMenuP0SavePdf: save_page_pdf(); break;
        case kIdMenuP0Autoplay: toggle_site_autoplay(); break;
        default: break;
    }
}
// [save] A86: autoplay per site (the same switch as in Site settings); a blocked site needs a click before media plays.
bool autoplay_menu_visible() {
    return cur && !cur->goudp_view && !private_tab_part0(cur) && is_web_uri(cur->url) && !SitePrefs::host_of(cur->url).empty();
}
bool autoplay_blocked_here() {
    return autoplay_menu_visible() && g_site_prefs.permission(SitePrefs::host_of(cur->url), "autoplay") == Perm::Block;
}
void toggle_site_autoplay() {
    if (!autoplay_menu_visible()) return;
    const std::string host = SitePrefs::host_of(cur->url);
    const bool blocked = g_site_prefs.permission(host, "autoplay") == Perm::Block;
    g_site_prefs.set_permission(host, "autoplay", blocked ? Perm::Allow : Perm::Block);  // [gaps] A86: Allow, not Ask: autoplay has no Ask
    site_prefs_save();
    apply_site_view_settings_all(host);
    set_toast(blocked ? "Autoplay allowed on " + host : "Autoplay blocked on " + host + " (media starts after a click; reload the page)");
}
// Loads the stored files of this part once the profile folder is known (init_webview, before the first tab opens).
void part0_load_profile() {
    closed_tabs_load(UserConfig::data_root_dir(), config);
    site_prefs_load(UserConfig::data_root_dir());
    g_force_dark_on = config.force_dark_web;
}
