// ==================== 2.7.0 PORT, PART 3 (Windows): member functions ====================
// Included by browser_ui_windows.cpp INSIDE `struct BrowserApp::Impl`, so everything here is an Impl member and can use
// config, tabs, cur, hwnd, set_toast, open_tab, navigate_tab and the rest. The pure helpers are in port_win_part3.hpp
// (namespace horeyeus::p3win). The message dispatch itself (with the message names) is in browser_ui_windows.cpp.
//
// Shared state this part READS and that another part DEFINES (declared before Impl in browser_ui_windows.cpp):
//   g_site_prefs, site_prefs_save()           part 0 (loads the file at start-up)
//   g_closed_tabs, closed_tabs_save()         part 0 (closed-tab store)
//   g_page_info_target / _tls / _cookies / _failed, g_source_url, g_source_text, g_qr_url   the menu actions that open those pages

    // ----- per-tab state of this part, a small helper set -----
    std::map<int, p3win::TabExtra> p3_extra;
    // Page-info and error-page state kept per tab id (not part of TabExtra because it holds no history).
    std::set<int> p3_error_tabs;            // tabs now showing the built-in error page ("Not secure" badge)
    std::map<int, std::string> p3_https_chosen;  // tab id -> https address the browser chose itself (typed without a scheme)
    std::string p3_last_typed_raw, p3_last_typed_url;
    long long p3_last_typed_at = 0;
    bool p3_from_bar = false;               // the next navigate_tab comes from the address bar (navigate_typed)
    std::string p3_zoom_host;               // not per tab: only used to skip needless zoom changes (see p3_apply_zoom)

    static int64_t p3_now_ms() { return static_cast<int64_t>(GetTickCount64()); }

    p3win::TabExtra& p3_ex(WinTab* t) {
        if (p3_extra.size() > 64) {  // forget closed tabs
            for (auto it = p3_extra.begin(); it != p3_extra.end();) {
                bool live = false;
                for (auto& x : tabs) if (x->id == it->first) { live = true; break; }
                if (live) ++it; else it = p3_extra.erase(it);
            }
        }
        return p3_extra[t->id];
    }
    bool p3_tab_alive(const WinTab* t) const {
        for (const auto& x : tabs) if (x.get() == t) return true;
        return false;
    }
    static fs::path p3_path(const std::string& utf8) { return fs::path(to_wide(utf8)); }
    static std::string p3_u8(const fs::path& p) { return to_utf8(p.wstring()); }
    static std::string p3_u8_generic(const fs::path& p) { return to_utf8(p.generic_wstring()); }
    bool p3_private(const WinTab* t) const { return t->isolated || t->tor || config.tor_whole_browser; }
    void p3_run(WinTab* t, const std::string& js) {
        if (t && t->webview && !t->goudp_view) t->webview->ExecuteScript(to_wide(js).c_str(), nullptr);
    }
    // The built-in pages of this part are rebuilt where they are open.
    void p3_refresh_pages(const char* prefix) {
        for (auto& t : tabs) if (t->internal_doc && t->url.rfind(prefix, 0) == 0) navigate_tab(t.get(), t->url);
    }

    // ----- file dialogs (choose_file_path of the Linux port) -----
    // A save or open dialog; "" when cancelled. `html_filter` limits the open dialog to .html/.htm files.
    std::string p3_choose_file_path(const char* title, bool save, const std::string& suggested, bool html_filter) {
        wchar_t file[MAX_PATH * 2] = {0};
        const std::wstring sug = to_wide(suggested);
        if (!sug.empty() && sug.size() < MAX_PATH) wcsncpy_s(file, sug.c_str(), _TRUNCATE);
        const std::wstring wtitle = to_wide(title);
        static const wchar_t kHtmlFilter[] = L"Bookmark files (*.html;*.htm)\0*.html;*.htm\0All files\0*.*\0";
        static const wchar_t kAnyFilter[] = L"All files\0*.*\0";
        OPENFILENAMEW ofn;
        ZeroMemory(&ofn, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFile = file;
        ofn.nMaxFile = static_cast<DWORD>(sizeof(file) / sizeof(file[0]));
        ofn.lpstrTitle = wtitle.c_str();
        ofn.lpstrFilter = html_filter ? kHtmlFilter : kAnyFilter;
        ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST));
        const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
        return ok ? to_utf8(std::wstring(file)) : std::string();
    }

    // ----- cookies (WebView2 cookie manager of the shared profile) -----
    struct P3Cookie {
        CookieRow row;
        ComPtr<ICoreWebView2Cookie> ref;
    };
    bool p3_cookie_jar(ICoreWebView2* view, ComPtr<ICoreWebView2CookieManager>& jar) {
        ComPtr<ICoreWebView2_2> w2;
        if (!view || FAILED(view->QueryInterface(IID_PPV_ARGS(&w2))) || !w2 || FAILED(w2->get_CookieManager(&jar)) || !jar) return false;
        return true;
    }
    // Lists the cookies that apply to `uri` (L"" = all of the profile). Names, domains and paths only: values are never read.
    // `done` runs on the window's thread; the caller guards liveness inside it.
    void p3_list_cookies(ICoreWebView2* view, const std::wstring& uri,
                         std::function<void(ComPtr<ICoreWebView2CookieManager>, std::vector<P3Cookie>&)> done) {
        ComPtr<ICoreWebView2CookieManager> jar;
        if (!p3_cookie_jar(view, jar)) {
            std::vector<P3Cookie> none;
            done(jar, none);
            return;
        }
        jar->GetCookies(uri.c_str(), Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [jar, done](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                std::vector<P3Cookie> rows;
                UINT n = 0;
                if (SUCCEEDED(hr) && list && SUCCEEDED(list->get_Count(&n))) {
                    for (UINT i = 0; i < n && rows.size() < 20000; ++i) {
                        ComPtr<ICoreWebView2Cookie> c;
                        if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                        P3Cookie pc;
                        LPWSTR domain = nullptr, name = nullptr, path = nullptr;
                        c->get_Domain(&domain);
                        c->get_Name(&name);
                        c->get_Path(&path);
                        pc.row.domain = domain ? to_utf8(domain) : std::string();
                        pc.row.name = name ? to_utf8(name) : std::string();
                        pc.row.path = path ? to_utf8(path) : std::string("/");
                        CoTaskMemFree(domain);
                        CoTaskMemFree(name);
                        CoTaskMemFree(path);
                        BOOL flag = FALSE;
                        c->get_IsSecure(&flag);
                        pc.row.secure = flag != FALSE;
                        flag = FALSE;
                        c->get_IsHttpOnly(&flag);
                        pc.row.http_only = flag != FALSE;
                        BOOL session = TRUE;
                        c->get_IsSession(&session);
                        double expires = 0;
                        if (!session) c->get_Expires(&expires);
                        pc.row.expires = session ? 0 : static_cast<int64_t>(expires);
                        pc.ref = c;
                        rows.push_back(std::move(pc));
                    }
                }
                done(jar, rows);
                return S_OK;
            }).Get());
    }

    // ----- loading one of the built-in pages from a string (the same steps as navigate_tab) -----
    void p3_load_html(WinTab* t, std::string html, bool lang_page = false) {
        if (!t || !t->webview) return;
        html = finish_builtin_page(html, config, lang_page);
        html.insert(0, "<script>window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m))}}}};</script>");
        t->string_nav = true;
        t->pending_internal_doc = true;
        t->webview->NavigateToString(to_wide(html).c_str());
    }
    static std::string p3_placeholder_html() {
        return "<!doctype html><html><head><meta charset=\"utf-8\"><title>Prowseir</title></head><body></body></html>";
    }

    // The cookies page and the privacy report: the cookie list comes asynchronously, the page is loaded when it is here.
    void p3_cookies_page(WinTab* t, const std::string& u, bool report) {
        std::shared_ptr<bool> ia = alive, ta = t->alive;
        p3_list_cookies(t->webview.Get(), L"", [this, t, u, report, ia, ta](ComPtr<ICoreWebView2CookieManager>, std::vector<P3Cookie>& cookies) {
            if (!*ia || !*ta || t->url != u || !t->webview) return;
            std::vector<CookieRow> rows;
            for (const auto& c : cookies) rows.push_back(c.row);
            std::string html;
            if (!report) {
                html = cookies_html(cookies_to_json(rows), &config);
            } else {
                const std::vector<std::pair<std::string, int>> all_blocked = privacy.top_blocked(100000);
                size_t blocked_total = 0;
                for (const auto& b : all_blocked) blocked_total += static_cast<size_t>(b.second);
                std::vector<std::pair<std::string, int>> top(all_blocked.begin(),
                    all_blocked.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(all_blocked.size(), 10)));
                // Only the domain is read: no names, no values.
                std::vector<CookieRow> domains;
                for (const auto& r : rows) { CookieRow d; d.domain = r.domain; domains.push_back(d); }
                const int sites = static_cast<int>(group_cookies_by_site(domains).size());
                html = privacy_report_html(ui_data::privacy_report_json(top, sites, static_cast<int>(rows.size()), blocked_total), &config);
            }
            p3_load_html(t, html);
        });
    }

    std::vector<SettingsKeywordRow> p3_keyword_rows() const {
        std::vector<SettingsKeywordRow> rows;  // empty = the page lists the built-in keywords
        if (!config.search_keywords.empty())
            for (const auto& k : parse_keywords(config.search_keywords)) rows.push_back({k.key, k.name, k.url_template});
        return rows;
    }
    std::vector<std::string> p3_import_names(bool wanted) const {
        if (!wanted) return {};
        return ui_data::import_browser_names(data_import::detect_profiles());
    }

    // The built-in pages added in 2.7.0. True = handled (`html` is the page, or a placeholder for a page that loads itself).
    bool p3_page(WinTab* t, const std::string& u, std::string& html) {
        namespace d = tools_pages_detail;
        if (u.find("horeyeus://cookies") == 0) { p3_cookies_page(t, u, false); html = p3_placeholder_html(); return true; }
        if (u.find("horeyeus://privacy-report") == 0) { p3_cookies_page(t, u, true); html = p3_placeholder_html(); return true; }
        if (u.find("horeyeus://sessions") == 0) { html = sessions_html(list_sessions(p3win::sessions_dir()), &config); return true; }
        if (u.find("horeyeus://shortcuts") == 0) { html = shortcuts_help_html(p3win::shortcuts_rows_json(keymap), &config); return true; }
        if (u.find("horeyeus://source") == 0) { html = source_view_html(g_source_url, g_source_text, &config); return true; }
        if (u.find("horeyeus://qr") == 0) {  // the address is the last "QR code" share choice, kept in memory only
            const std::string svg = qr_svg(g_qr_url);
            const std::string body = svg.empty()
                ? "<section class=\"card\"><p>" + std::string(g_qr_url.empty() ? "There is no address to show." : "This address is too long for a QR code (up to 213 bytes).") + "</p></section>"
                : "<section class=\"card\">" + svg + "<p class=\"muted\">" + d::esc(g_qr_url) + "</p></section>";
            html = d::page("QR code", "Scan it with a phone", "", body, "", "QR code", &config);
            return true;
        }
        if (u.find("horeyeus://page-info") == 0) {
            PageInfoData info;
            info.url = g_page_info_target;
            info.host = SitePrefs::host_of(info.url);
            info.secure = !g_page_info_failed && addrbar::security_state(info.url, false) == addrbar::Security::Secure;
            info.tls_summary = g_page_info_tls;
            info.cookie_count = g_page_info_cookies;
            info.tracker_count = static_cast<int>(privacy.stats().observed_trackers);
            if (!info.host.empty()) {
                static const char* const kKinds[] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
                info.perms_json = "{";
                for (size_t i = 0; i < 6; ++i) {
                    const Perm p = g_site_prefs.permission(info.host, kKinds[i]);
                    info.perms_json += std::string(i ? "," : "") + "\"" + kKinds[i] + "\":\"" +
                                       (p == Perm::Allow ? "allow" : p == Perm::Block ? "block" : i == 5 ? "allow" : "ask") + "\"";  // autoplay is allowed unless blocked
                }
                info.perms_json += "}";
            }
            html = page_info_html(info, &config);
            return true;
        }
        if (u.find("horeyeus://site-settings") == 0) {
            std::vector<std::array<std::string, 3>> presets;
            for (const auto& up : ua_presets()) presets.push_back({up.id, up.label, up.ua});
            html = ui_gaps::autoplay_without_ask(site_settings_html(g_site_prefs.to_json(), presets, &config));
            return true;
        }
        if (u.find("horeyeus://clear-data") == 0) { html = clear_data_html(&config); return true; }
        if (u.find("horeyeus://recently-closed") == 0) { html = recently_closed_html(g_closed_tabs.to_json(), 0, &config); return true; }
        if (u.find("horeyeus://onboarding") == 0) {
            const std::vector<std::string> names = p3_import_names(true);
            html = build_onboarding_page_html(config, names.empty() ? nullptr : &names);
            return true;
        }
        if (u.find("horeyeus://history") == 0) {
            const auto& urls = privacy.history();
            std::vector<HistoryEntry> entries;
            entries.reserve(urls.size());
            for (size_t i = 0; i < urls.size(); ++i) {
                HistoryEntry e;
                e.url = urls[i];
                e.ts = privacy.history_time(i);
                e.title = p3win::g_history_titles.get(urls[i]);  // remembered titles (memory only)
                entries.push_back(std::move(e));
            }
            const long long now = static_cast<long long>(std::time(nullptr));
            html = build_history_page_dated_html(entries, config, now, history_local_utc_offset_sec(now));
            return true;
        }
        return false;
    }

    // ----- scroll position, element picker, strong password (messages from the page's own script) -----
    void p3_scroll_pos(WinTab* tab, const std::string& body, const std::string& source) {
        // Plain web content: never trusted, only ever a number that is remembered in memory.
        if (body.size() > 64 || !p3win::is_web_uri(source) || tab->udp) return;
        int y = 0;
        if (!p3win::parse_scroll_y(body, y)) return;
        p3win::TabExtra& ex = p3_ex(tab);
        if (ex.scroll.size() >= 200 && !ex.scroll.count(source)) ex.scroll.erase(ex.scroll.begin());
        ex.scroll[source] = y;
    }

    // Starts the element picker on the shown tab (menu action "Hide an element on this page").
    void p3_start_element_picker() {
        if (!cur || !cur->webview || cur->goudp_view || !p3win::is_web_uri(cur->url) || p3_private(cur)) {
            set_toast("Open a normal website first to hide an element on it.");
            return;
        }
        p3_ex(cur).picker_until_ms = p3_now_ms() + 120000;  // a few minutes at most
        p3_run(cur, element_picker_js());
        set_toast("Click the element to hide (Esc cancels).");
    }

    void p3_hide_element(WinTab* tab, const std::string& payload, const std::string& source) {
        // Posted by the element picker the user started from the menu, for the page of the sending tab: the host must be that
        // page's own host and the selector must pass the same checks as when it is applied.
        if (payload.size() > 400 || tab->udp || p3_private(tab) || !p3win::is_web_uri(source)) return;
        p3win::TabExtra& ex = p3_ex(tab);
        if (ex.picker_until_ms == 0 || p3_now_ms() > ex.picker_until_ms) return;
        std::map<std::string, std::string> f;
        if (!p3win::json_string_members(payload, f) || !f.count("host") || !f.count("selector")) return;
        const std::string site = SitePrefs::host_of(source);
        const std::string sel = f["selector"];
        if (site.empty() || f["host"] != site || sel.empty() || sel.size() > 300 || !hide_selector_is_safe(sel)) return;
        for (unsigned char ch : sel) if (ch < 0x20 || ch == 0x7F || ch == '{' || ch == '}' || ch == '<') return;
        if (sel.find("*/") != std::string::npos) return;
        ex.picker_until_ms = 0;  // one click per start
        if (g_site_prefs.add_hidden_selector(site, sel)) {
            site_prefs_save();
            set_toast("Hidden on " + site + ". Undo in Site settings.");
        } else {
            set_toast("Could not remember this element (limit reached or already hidden).");
        }
    }

    // "Use a strong password" of a sign-up form on an ordinary web page (untrusted): only the tab shown, only with the password
    // manager on, at most one answer per 300 ms; the payload is ignored (20 characters, with symbols).
    void p3_password_web(WinTab* tab, const std::string& msg, const std::string& source) {
        if (msg.size() > 200 || tab != cur || tab->udp || !config.password_manager_enabled || !p3win::is_web_uri(source)) return;
        p3win::TabExtra& ex = p3_ex(tab);
        const int64_t now_ms = p3_now_ms();
        if (now_ms - ex.last_pw_ms < 300) return;
        ex.last_pw_ms = now_ms;
        std::string pw = generate_password(20, true);
        if (pw.size() != 20) return;  // the random source failed: never offer a weak password
        p3_run(tab, "window.__horeyeusPasswordReceiver&&window.__horeyeusPasswordReceiver(" + content_scripts_detail::js_literal(pw) + ")");
        std::fill(pw.begin(), pw.end(), '\0');
    }
    // The passwords page generator ({"length":N,"symbols":bool}); the answer goes to window.__pwGenerated of the asking tab.
    // (The passwords page is a notice page on this system, so this is reachable only if a vault is added later.)
    void p3_password_page(WinTab* tab, const std::string& payload) {
        if (payload.size() > 200) return;
        const int len = std::clamp(p3win::json_int_field(payload, "length", 20), 8, 64);
        const bool symbols = payload.find("\"symbols\":false") == std::string::npos;
        p3win::TabExtra& ex = p3_ex(tab);
        const int64_t now_ms = p3_now_ms();
        if (now_ms - ex.last_pw_ms < 150) return;
        ex.last_pw_ms = now_ms;
        std::string pw = generate_password(static_cast<size_t>(len), symbols);
        if (pw.size() != static_cast<size_t>(len)) { set_toast("Could not make a password: no secure random source."); return; }
        p3_run(tab, "window.__pwGenerated&&window.__pwGenerated(" + content_scripts_detail::js_literal(pw) + ")");
        std::fill(pw.begin(), pw.end(), '\0');
    }

    // ----- closed tabs, downloads rows -----
    void p3_reopen_closed(const std::string& payload) {
        const int idx = p3win::json_int_field(payload, "index", -1);
        if (idx < 0 || static_cast<size_t>(idx) >= g_closed_tabs.items().size()) return;
        const ClosedTab ct = g_closed_tabs.items()[static_cast<size_t>(idx)];
        g_closed_tabs.remove_at(static_cast<size_t>(idx));
        closed_tabs_save();
        WinTab* nt = open_tab(ct.url, true);
        if (nt && ct.pinned) set_tab_pinned(nt, true, false);
    }

    const DownloadItemInfo* p3_find_download(const std::string& id) const {
        for (const auto& d : downloads) if (std::to_string(d.id) == id) return &d;
        return nullptr;
    }
    // Row actions: the id must be one of our own list entries; the page never supplies a path.
    void p3_download_row(const std::string& verb, const std::string& id) {
        const DownloadItemInfo* hit = p3_find_download(id);
        if (!hit) return;
        if (verb == "copy") {
            if (!hit->url.empty()) { copy_text_win32(hwnd, hit->url); set_toast("LINK COPIED"); }
            return;
        }
        if (hit->status != "completed" || hit->dest_path.empty()) { set_toast("That download is not finished."); return; }
        std::error_code fec;
        const fs::path dest = p3_path(hit->dest_path);
        if (!fs::exists(dest, fec)) { set_toast("The file is gone: " + p3_u8(dest.filename())); return; }
        if (verb == "show") {
            const std::wstring arg = L"/select,\"" + dest.wstring() + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
        if (p3win::risky_download_extension(p3_u8(dest.extension()))) {
            set_toast("Programs are not opened from here; use Show in folder.");
            return;
        }
        ShellExecuteW(nullptr, L"open", dest.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    // Starts a failed download again from its stored address (in a background tab: the engine turns it into a download again).
    void p3_download_retry(const std::string& id) {
        size_t at = downloads.size();
        for (size_t i = 0; i < downloads.size(); ++i) if (std::to_string(downloads[i].id) == id) { at = i; break; }
        if (at >= downloads.size()) return;
        const DownloadItemInfo old = downloads[at];
        if (old.status.rfind("failed", 0) != 0 || !p3win::is_web_uri(old.url) || old.url.size() > 8192) return;
        downloads.erase(downloads.begin() + static_cast<std::ptrdiff_t>(at));  // the new attempt takes its place
        downloads_changed();
        open_tab(old.url, false);
    }

    // ----- site settings -----
    // The zoom a page opens at: the remembered zoom of its site, otherwise the default.
    void p3_apply_zoom(WinTab* t) {
        if (!t || !t->controller || t->goudp_view) return;
        double want = config.default_zoom;
        if (!p3_private(t) && p3win::is_web_uri(t->url)) {
            const std::optional<double> z = g_site_prefs.zoom(SitePrefs::host_of(t->url));
            if (z) want = *z;
        }
        t->controller->put_ZoomFactor(config.ui_scale * std::clamp(want, 0.5, 2.5));
    }
    // Per-site user agent (the page chooses nothing: the engine setting follows the site the navigation goes to).
    void p3_apply_site_view_settings(WinTab* t, const std::string& uri) {
        if (!t || !t->webview || t->goudp_view) return;
        ComPtr<ICoreWebView2Settings> st;
        ComPtr<ICoreWebView2Settings2> s2;
        if (FAILED(t->webview->get_Settings(&st)) || !st || FAILED(st.As(&s2)) || !s2) return;
        std::string ua = build_user_agent();
        if (p3win::is_web_uri(uri) && !p3_private(t)) {
            const std::string site_ua = g_site_prefs.user_agent(SitePrefs::host_of(uri));
            if (!site_ua.empty()) ua = site_ua;
        }
        s2->put_UserAgent(to_wide(ua).c_str());
    }
    // Pop-ups of a script without a click: the site's own choice first, then the global setting.
    bool p3_popups_allowed(WinTab* t) const {
        if (!p3_private(t) && p3win::is_web_uri(t->url)) {
            const Perm p = g_site_prefs.permission(SitePrefs::host_of(t->url), "popups");
            if (p == Perm::Allow) return true;
            if (p == Perm::Block) return false;
        }
        return config.allow_popups;
    }

    void p3_site_pref(WinTab* tab, bool clearing, const std::string& payload) {
        std::map<std::string, std::string> f;
        if (!p3win::json_string_members(payload, f)) return;
        const std::string host = f.count("host") ? f["host"] : std::string();
        const auto known = g_site_prefs.hosts();
        if (host.empty() || host.size() > 253 || std::find(known.begin(), known.end(), host) == known.end()) return;
        std::string what_changed;
        if (clearing) {
            g_site_prefs.clear(host);
            what_changed = "cleared";
        } else {
            const std::string kind = f.count("kind") ? f["kind"] : std::string();
            const std::string value = f.count("value") ? f["value"] : std::string();
            if (kind == "zoom") {
                if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos) return;
                const int pct = std::stoi(value);
                if (pct < 50 || pct > 250) return;
                g_site_prefs.set_zoom(host, pct / 100.0);
            } else if (kind == "camera" || kind == "microphone" || kind == "location" || kind == "notifications" ||
                       kind == "popups" || kind == "autoplay") {
                if (value != "ask" && value != "allow" && value != "block") return;
                g_site_prefs.set_permission(host, kind, value == "allow" ? Perm::Allow : value == "block" ? Perm::Block : Perm::Ask);
            } else if (kind == "user_agent") {
                if (value == "default") g_site_prefs.set_user_agent(host, "");
                else if (const UaPreset* up = find_ua_preset(value)) g_site_prefs.set_user_agent(host, up->ua);
                else return;
            } else if (kind == "reader") {
                if (value != "1" && value != "0") return;
                g_site_prefs.set_reader_default(host, value == "1");
            } else if (kind == "hidden") {
                if (value != "clear") return;
                g_site_prefs.clear_hidden_selectors(host);
            } else {
                return;
            }
            what_changed = kind;
        }
        site_prefs_save();
        // Open tabs on that site follow now (zoom, user agent); the rest applies on the next load.
        for (auto& t : tabs) {
            if (!t->webview || t->udp || p3_private(t.get())) continue;
            if (SitePrefs::host_of(t->url) != host) continue;
            p3_apply_zoom(t.get());
            p3_apply_site_view_settings(t.get(), t->url);
        }
        (void)tab;
        set_toast("Site settings for " + host + ": " + what_changed + (what_changed == "user_agent" ? " (reload the site to use it)" : ""));
    }

    // ----- named sessions -----
    void p3_session(WinTab*, const std::string& verb_colon, const std::string& payload) {
        std::map<std::string, std::string> f;
        if (payload.size() > 1024 || !p3win::json_string_members(payload, f) || !f.count("name")) return;
        const std::string name = sanitize_session_name(f["name"]);
        if (name.empty()) { set_toast("Give the session a name first."); return; }
        const std::string dir = p3win::sessions_dir();
        if (verb_colon == "session-save:") {
            std::vector<SessionTab> list;
            for (const auto& t : tabs) {
                if (!t->webview || p3_private(t.get()) || t->goudp_view) continue;
                if (!p3win::session_url_ok(t->url)) continue;
                list.push_back({t->url, t->title.size() > 300 ? t->title.substr(0, 300) : t->title, t->pinned});
            }
            if (list.empty()) { set_toast("There are no web tabs to save yet."); return; }
            set_toast(save_named_session(dir, name, list) ? "Saved session \"" + name + "\" (" + std::to_string(list.size()) + " tabs)"
                                                          : std::string("The session could not be saved."));
            return;
        }
        const auto known = list_sessions(dir);
        if (std::find(known.begin(), known.end(), name) == known.end()) return;
        if (verb_colon == "session-delete:") {
            if (delete_session(dir, name)) set_toast("Deleted session \"" + name + "\"");
            return;
        }
        size_t opened = 0;
        for (const auto& st : load_named_session(dir, name)) {
            if (opened >= 100) break;
            if (!p3win::session_url_ok(st.url)) continue;
            WinTab* nt = open_tab(st.url, opened == 0);
            if (nt && st.pinned) set_tab_pinned(nt, true, false);
            ++opened;
        }
        set_toast(opened ? "Opened session \"" + name + "\" (" + std::to_string(opened) + " tabs)" : std::string("That session has no tabs to open."));
    }

    // ----- cookie manager, site data, browsing data -----
    void p3_cookie_delete(WinTab* tab, const std::string& payload) {
        // The site and name only select among the cookies the manager itself lists.
        std::map<std::string, std::string> f;
        if (payload.size() > 1024 || !p3win::json_string_members(payload, f) || !f.count("domain") || !tab->webview) return;
        const std::string site = p3win::cookie_site_key(f["domain"]);
        const std::string name = f.count("name") ? f["name"] : std::string();
        if (site.empty() || site.size() > 253) return;
        std::shared_ptr<bool> ia = alive;
        p3_list_cookies(tab->webview.Get(), L"", [this, site, name, ia](ComPtr<ICoreWebView2CookieManager> jar, std::vector<P3Cookie>& cookies) {
            if (!*ia || !jar) return;
            // One cookie: prefer the one on exactly that domain, else any on the site. A whole site: every cookie under it.
            bool exact = false;
            if (!name.empty())
                for (const auto& c : cookies) if (p3win::cookie_site_key(c.row.domain) == site && c.row.name == name) exact = true;
            int removed = 0;
            for (const auto& c : cookies) {
                const std::string key = p3win::cookie_site_key(c.row.domain);
                const bool hit = name.empty() ? p3win::cookie_domain_under(key, site)
                                              : (exact ? key == site : p3win::cookie_domain_under(key, site)) && name == c.row.name;
                if (hit && c.ref) { jar->DeleteCookie(c.ref.Get()); ++removed; }
            }
            update_badges();
            p3_refresh_pages("horeyeus://cookies");
            set_toast(removed ? "Deleted " + std::to_string(removed) + (removed == 1 ? " cookie" : " cookies") + " of " + site
                              : std::string("No matching cookie found."));
        });
    }

    // Everything a site keeps in one open tab: its cookies and the page's own storage, then the page reloads.
    void p3_delete_site_data(WinTab* hit) {
        if (!hit || !hit->webview) return;
        const std::string host = SitePrefs::host_of(hit->url);
        std::shared_ptr<bool> ia = alive, ta = hit->alive;
        const std::string url = hit->url;
        p3_list_cookies(hit->webview.Get(), to_wide(url), [this, hit, host, ia, ta](ComPtr<ICoreWebView2CookieManager> jar, std::vector<P3Cookie>& cookies) {
            if (!*ia || !*ta) return;
            int removed = 0;
            if (jar) for (const auto& c : cookies) if (c.ref) { jar->DeleteCookie(c.ref.Get()); ++removed; }
            p3_run(hit,
                "(async function(){try{localStorage.clear();sessionStorage.clear();}catch(_){}"
                "try{if(window.caches){for(const k of await caches.keys())await caches.delete(k);}}catch(_){}"
                "try{if(indexedDB&&indexedDB.databases){for(const d of await indexedDB.databases())indexedDB.deleteDatabase(d.name);}}catch(_){}"
                "try{const r=await navigator.serviceWorker.getRegistrations();for(const x of r)await x.unregister();}catch(_){}})()");
            update_badges();
            set_toast("Deleted the data of " + host + " (" + std::to_string(removed) + " cookies). Reload the page to start fresh.");
        });
    }
    void p3_clear_site_data(const std::string& payload) {
        // Page info button: only the site this page was opened for, and only a tab that still shows it.
        std::map<std::string, std::string> f;
        if (!p3win::json_string_members(payload, f) || !f.count("host")) return;
        const std::string host = SitePrefs::host_of(g_page_info_target);
        if (host.empty() || f["host"] != host) return;
        WinTab* hit = nullptr;
        for (const auto& t : tabs) if (t->webview && !t->goudp_view && SitePrefs::host_of(t->url) == host) { hit = t.get(); break; }
        if (!hit) { set_toast("Open " + host + " in a tab first, then delete its data."); return; }
        p3_delete_site_data(hit);
    }

    void p3_clear_data(WinTab* tab, const std::string& payload) {
        // Delete browsing data page: the payload is checked against the page's own item and range names first.
        if (payload.size() > 512 || !valid_clear_data_payload(payload)) return;
        passkeys::Json j;
        if (!passkeys::json_parse(payload, j, 8)) return;
        const passkeys::Json* items = j.find("items");
        const passkeys::Json* range = j.find("range");
        if (!items || !range) return;
        std::set<std::string> what;
        for (const auto& it : items->items) what.insert(it.string);
        int64_t span_s = 0;  // 0 = everything
        if (range->string == "hour") span_s = 3600;
        else if (range->string == "day") span_s = 86400;
        else if (range->string == "week") span_s = 7 * 86400;
        const int64_t now_s = static_cast<int64_t>(std::time(nullptr));
        const int64_t since = span_s > 0 ? now_s - span_s : 0;
        if (what.count("history")) { privacy.clear_history_since(since); p3win::g_history_titles.keep_only(privacy.history()); }
        if (what.count("history") && span_s == 0) {  // the saved tab groups go with the history of everything
            std::error_code gec;
            fs::remove(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
        }
        if (what.count("history")) clear_autosaves(p3win::sessions_dir());  // the autosaves hold open-tab addresses
        if (what.count("closed_tabs")) {
            if (span_s > 0) g_closed_tabs.clear_since(since); else g_closed_tabs.clear();
            closed_tabs_save();
        }
        if (what.count("downloads")) {
            // The list keeps no times: finished, failed and cancelled rows go whatever the range; running ones stay.
            port::drop_finished_downloads(downloads);
            downloads_changed();
        }
        if (tab->webview && (what.count("cookies") || what.count("cache"))) {
            ComPtr<ICoreWebView2_13> w13;
            ComPtr<ICoreWebView2Profile> profile;
            ComPtr<ICoreWebView2Profile2> p2;
            if (SUCCEEDED(tab->webview->QueryInterface(IID_PPV_ARGS(&w13))) && w13 && SUCCEEDED(w13->get_Profile(&profile)) && profile &&
                SUCCEEDED(profile.As(&p2)) && p2) {
                int kinds = 0;
                if (what.count("cookies")) kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES | COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_DOM_STORAGE;
                if (what.count("cache")) kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE;
                auto done = Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>([](HRESULT) -> HRESULT { return S_OK; });
                const COREWEBVIEW2_BROWSING_DATA_KINDS k = static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(kinds);
                if (span_s > 0) p2->ClearBrowsingDataInTimeRange(k, static_cast<double>(since), static_cast<double>(now_s + 60), done.Get());
                else p2->ClearBrowsingData(k, done.Get());
            }
            if (what.count("cache")) privacy.purge_cache_now();
        }
        update_badges();
        set_toast("Cleared");
    }

    // ----- history export, bookmarks import -----
    void p3_history_export(const std::string& kind) {
        if (kind != "csv" && kind != "html") return;
        const std::string data = kind == "csv" ? privacy.export_history_csv() : privacy.export_history_html();
        const std::string picked = p3_choose_file_path("Export history", true, "prowseir-history." + kind, false);
        if (picked.empty()) return;
        set_toast(platform::write_private_file(p3_path(picked), data) ? "History exported." : "The history could not be exported.");
    }
    void p3_import_bookmarks_html(WinTab* tab) {
        // A bookmarks file of another browser (Netscape HTML): read as text, links kept only when http(s), put in the folder "Imported".
        const std::string picked = p3_choose_file_path("Import bookmarks", false, "", true);
        if (picked.empty()) return;
        auto answer = [this, tab](const std::string& text) {
            p3_run(tab, "window.__importDone&&window.__importDone(" + content_scripts_detail::js_literal(text) + ")");
        };
        std::error_code ec;
        const fs::path file = p3_path(picked);
        const auto size = fs::is_regular_file(file, ec) ? fs::file_size(file, ec) : static_cast<uintmax_t>(-1);
        if (ec || size > 8u * 1024 * 1024) { answer("That file is not a bookmarks file or is larger than 8 MB."); return; }
        std::ifstream in(file, std::ios::binary);
        std::string html((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        size_t added = 0, known = 0;
        for (const PageBookmark& b : parse_netscape_bookmarks(html)) {
            if (added >= 2000) break;
            if (!p3win::is_web_uri(b.url) || b.url.size() > 2048 || b.url.find_first_of("\t\r\n") != std::string::npos) continue;
            if (bookmarks.find_equivalent(b.url)) { ++known; continue; }
            if (!bookmarks.add_or_update_page(b.url, b.title)) continue;
            bookmarks.move_to_folder(b.url, "Imported");
            ++added;
        }
        bookmarks_changed();
        answer(added ? "Imported " + std::to_string(added) + (added == 1 ? " bookmark" : " bookmarks") + " into folder Imported" +
                           (known ? " (" + std::to_string(known) + " were already saved)" : std::string())
                     : std::string(known ? "Nothing new: all links were already saved." : "No bookmarks found in that file."));
    }

    // ----- bookmarks page -----
    void p3_bookmark_keyword(const std::string& payload) {
        // A bookmark keyword typed in the address bar ({"url":..,"keyword":..}); an empty keyword clears it.
        std::map<std::string, std::string> f;
        if (payload.size() > 6000 || !p3win::json_string_members(payload, f) || !f.count("url")) return;
        const std::string url = f["url"];
        const std::string kw = f.count("keyword") ? f["keyword"] : std::string();
        if (kw.size() > 32 || kw.find_first_of(" \t\r\n\f\v") != std::string::npos) {
            set_toast("A keyword is up to " + std::to_string(BookmarkManager::kMaxKeywordChars) + " letters, digits or hyphens, without spaces.");
            return;
        }
        bool known = false;
        for (const auto& b : bookmarks.page_bookmarks()) if (b.url == url) { known = true; break; }
        if (!known) return;
        if (bookmarks.set_keyword(url, kw)) {
            set_toast(kw.empty() ? "Bookmark keyword removed." : "Bookmark keyword set. Type \"" + kw + "\" in the address bar.");
            bookmarks_changed();
            p3_refresh_pages("horeyeus://bookmarks");
        } else {
            set_toast("That keyword cannot be used: it needs 1-" + std::to_string(BookmarkManager::kMaxKeywordChars) +
                      " letters, digits or hyphens, and another bookmark may already have it.");
        }
    }
    void p3_bookmark_edit_move(bool moving, const std::string& payload) {
        std::map<std::string, std::string> f;
        if (payload.size() > 6000 || !p3win::json_string_members(payload, f)) return;
        bool ok = false;
        if (moving) {
            std::string folder;
            if (!f.count("url") || !BookmarkManager::normalize_folder_name(f.count("folder") ? f["folder"] : std::string(), folder)) return;
            ok = bookmarks.move_to_folder(f["url"], folder);
        } else {
            if (!f.count("old_url")) return;
            const std::string old_url = f["old_url"];
            const std::string new_url = f.count("url") ? f["url"] : old_url;
            const std::string title = f.count("title") ? f["title"] : std::string();
            if (title.size() > 300) return;
            // A saved page stays a web or file address; only an unchanged address may keep any other scheme.
            const auto web = [](const std::string& u) {
                return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0 || u.rfind("file://", 0) == 0);
            };
            if (new_url != old_url && !web(new_url)) { set_toast("A bookmark address must start with http://, https:// or file://"); return; }
            ok = bookmarks.update(old_url, title, new_url);
            if (ok && new_url != old_url) forget_bookmark_icon(old_url);
            if (!ok) set_toast("The bookmark could not be changed (address missing or already saved).");
        }
        if (ok) {
            bookmarks_changed();
            p3_refresh_pages("horeyeus://bookmarks");
        }
    }
    // Undo of the last bookmark removal (the command ":undo"; Windows has no clickable toast).
    bool undo_bookmark_removal() {
        if (!bookmarks.restore_last_removed()) return false;
        bookmarks_changed();
        p3_refresh_pages("horeyeus://bookmarks");
        set_toast("Bookmark restored");
        return true;
    }

    // ----- reading list -----
    // reading_remove: also deletes the offline copy (only a regular .mhtml file directly inside reading_offline).
    void p3_delete_offline_copy(const std::string& path) {
        if (path.empty()) return;
        std::error_code ec;
        const fs::path dir = fs::path(bookmarks.storage_dir()) / "reading_offline";
        const fs::path p = p3_path(path).lexically_normal();
        if (p.parent_path() != dir.lexically_normal() || p.extension() != ".mhtml") return;
        if (fs::is_regular_file(fs::symlink_status(p, ec)) && !ec) fs::remove(p, ec);
    }
    void p3_reading_open_offline(WinTab* tab, const std::string& payload) {
        // The path comes only from the list (offline_path_of(url)), never from the message.
        std::map<std::string, std::string> f;
        if (payload.size() > 4200 || !p3win::json_string_members(payload, f) || !f.count("url")) return;
        const std::string url = f["url"];
        if (url.empty() || url.size() > ReadingList::kMaxUrl) return;
        const std::string stored = reading.offline_path_of(url);
        if (stored.empty()) { set_toast("No offline copy of this page."); return; }
        std::error_code ec;
        const fs::path dir = fs::weakly_canonical(fs::path(bookmarks.storage_dir()) / "reading_offline", ec);
        const fs::path file = ec ? fs::path() : fs::canonical(p3_path(stored), ec);
        if (ec || file.empty() || dir.empty() || file.parent_path() != dir || file.extension() != ".mhtml" || !fs::is_regular_file(file, ec) || ec) {
            set_toast("The offline copy is missing.");
            return;
        }
        (void)tab;
        open_tab(p3win::file_uri_from_generic_path(p3_u8_generic(file)), true);
    }
    // An offline reading copy opened from the reading list (file:// inside reading_offline) is no visit.
    bool p3_is_offline_copy(const std::string& url) const {
        if (url.rfind("file://", 0) != 0) return false;
        const fs::path off = fs::path(bookmarks.storage_dir()) / "reading_offline";
        std::error_code ec;
        return fix3::is_offline_copy_uri(url, p3_u8_generic(off)) ||
               fix3::is_offline_copy_uri(url, p3_u8_generic(fs::weakly_canonical(off, ec)));
    }

    // ----- settings -----
    void p3_reload_tabs() {
        // Settings -> Privacy "Reload open tabs": every web page, not built-in pages or goudp:// tabs.
        int n = 0;
        for (const auto& t : tabs) {
            if (!t->webview || t->goudp_view || !is_web(t.get())) continue;
            t->webview->Reload();
            ++n;
        }
        set_toast(n ? "Reloading " + std::to_string(n) + (n == 1 ? " tab" : " tabs") : std::string("No web pages to reload"));
    }
    void p3_reset_defaults() {
        // Settings -> Advanced -> Reset settings. Bookmarks, history, passwords and extensions are other files.
        const bool tor_was_on = config.tor_whole_browser;
        config.reset_to_defaults();
        config.save();
        closed_tabs_save();
        sync_theme_to_webview();
        apply_scale();
        apply_bookmarks_bar();
        layout();
        for (const auto& t : tabs) {
            if (!t->webview || t->goudp_view) continue;
            if (t->url.rfind("horeyeus://", 0) == 0) { navigate_tab(t.get(), t->url); continue; }
            p3_apply_zoom(t.get());
        }
        set_toast(tor_was_on ? "Settings reset. Tor for the whole browser stays active until you restart." : "Settings reset to the defaults.");
    }
    void p3_force_dark_apply(WinTab* t) {
        if (!t || !t->webview || t->goudp_view || !p3win::is_web_uri(t->url)) return;
        std::shared_ptr<bool> ta = t->alive;
        t->webview->ExecuteScript(to_wide(force_dark_guard_js()).c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this, t, ta](HRESULT hr, LPCWSTR result) -> HRESULT {
                if (!*ta || FAILED(hr) || !result || !config.force_dark_web) return S_OK;
                if (std::wstring(result) != L"true") return S_OK;  // the guard says the page is already dark
                if (!t->webview || !p3win::is_web_uri(t->url)) return S_OK;
                p3_run(t, p3win::force_dark_apply_js());
                return S_OK;
            }).Get());
    }
    void p3_force_dark_changed() {
        for (const auto& t : tabs) {
            if (!t->webview || t->goudp_view || !p3win::is_web_uri(t->url)) continue;
            if (config.force_dark_web) p3_force_dark_apply(t.get());
            else p3_run(t.get(), p3win::force_dark_remove_js());
        }
    }
    void p3_search_keywords(const std::string& payload) {
        // Rows are validated by parse_search_keywords_payload; an empty payload goes back to the built-in keywords ("").
        std::vector<SearchKeyword> list;
        for (const auto& r : parse_search_keywords_payload(payload)) list.push_back({r.key, r.name, r.url});
        config.search_keywords = list.empty() ? std::string() : serialize_keywords(list);
        config.save();
        set_toast(list.empty() ? "SEARCH KEYWORDS -> BUILT-IN" : "SEARCH KEYWORDS SAVED");
    }
    void p3_autofill_save(const std::string& payload) {
        // One address profile in config.ini. Only the known keys, strings, control characters dropped, 200 characters each.
        if (!config.autofill_enabled) { set_toast("Turn on address autofill in Settings first."); return; }
        std::map<std::string, std::string> f;
        if (payload.size() > 4200 || !p3win::json_string_members(payload, f)) return;
        size_t kept = 0;
        const std::string json = p3win::clean_autofill_json(f, kept);
        if (!UserConfig::valid_autofill_profile(json)) return;
        config.autofill_profile = json;
        config.save();
        set_toast(kept ? "ADDRESS SAVED" : "ADDRESS CLEARED");
    }
    // A boolean setting message: "1" or "0" only.
    bool p3_flag(const std::string& v, bool& out) const {
        if (v != "1" && v != "0") return false;
        out = (v == "1");
        return true;
    }
    void p3_notes_adopt(WinTab* sender) {
        // The page learns the stored revision (and what other Notes tabs saved): the sender and every other Notes tab.
        const std::string js = ai::notes_adopt_script();
        if (js.empty()) return;
        p3_run(sender, js);
        for (const auto& t : tabs)
            if (t.get() != sender && t->webview && t->internal_doc && t->url.rfind("horeyeus://notes", 0) == 0) p3_run(t.get(), js);
    }

    // ----- Ctrl+click / middle-click on a link: a background tab with the privacy of the tab the click was in -----
    bool p3_background_link(WinTab* t, const std::string& u, bool user) {
        if (!user || !p3win::is_web_uri(u) || t->goudp_view || t->internal_doc) return false;
        unsigned mods = 0;
        if (GetKeyState(VK_SHIFT) & 0x8000) mods |= ui_life::kModShift;
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= ui_life::kModCtrl;
        if (GetKeyState(VK_MENU) & 0x8000) mods |= ui_life::kModAlt;
        if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) mods |= ui_life::kModSuper;
        const unsigned button = (GetKeyState(VK_MBUTTON) & 0x8000) ? 2u : 1u;
        const ui_life::LinkOpen lo = ui_life::link_open_mode(true, true, button, mods);
        if (lo == ui_life::LinkOpen::Normal) return false;
        const ui_life::TabMode m = ui_life::inherited_tab_mode(t->isolated, t->tor, config.tor_whole_browser);
        open_tab(u, lo == ui_life::LinkOpen::Foreground, m.isolated, m.tor);
        return true;
    }

    // ----- page load hooks (called from setup_tab) -----
    // Scripts every web page gets: the scroll position reporter and the "Use a strong password" button of sign-up forms.
    void p3_install_scripts(ICoreWebView2* wvp) {
        wvp->AddScriptToExecuteOnDocumentCreated(to_wide(scroll_save_js()).c_str(), nullptr);
        if (config.password_manager_enabled)
            wvp->AddScriptToExecuteOnDocumentCreated(
                to_wide("if(/^https?:$/.test(location.protocol)){" + new_password_offer_js() + "\n}").c_str(), nullptr);
    }
    // A navigation to a web address starts (NavigationStarting).
    void p3_on_nav_start(WinTab* t, const std::string& u) {
        if (!p3win::is_web_uri(u)) return;
        p3_ex(t).back_forward = t->native_step;  // a back / forward step opens the page at its old scroll position
        p3_error_tabs.erase(t->id);              // a new address ends the error page's "Not secure" mark
        t->reader = false;
        p3_apply_site_view_settings(t, u);
    }
    // The page committed (ContentLoading): its own zoom, and the elements the user hid on that site.
    void p3_on_commit(WinTab* t) {
        if (!t || !t->webview || t->goudp_view || !p3win::is_web_uri(t->url)) return;
        const std::string host = SitePrefs::host_of(t->url);
        if (p3_https_chosen.count(t->id) && !p3_error_tabs.count(t->id)) p3_https_chosen[t->id].clear();  // a page that loaded ends the https offer
        if (!p3_private(t)) {
            const std::optional<double> z = g_site_prefs.zoom(host);
            if (z || p3_zoom_host != host) p3_apply_zoom(t);
            p3_zoom_host = host;
            if (!host.empty()) {
                const std::string css = element_hide_css(g_site_prefs.hidden_selectors(host));
                if (!css.empty()) p3_run(t, p3win::site_css_js(css));
            }
        }
    }
    // The page finished loading (NavigationCompleted, successful).
    void p3_on_loaded(WinTab* t) {
        if (!t || !t->webview || t->goudp_view) return;
        if (config.bookmarks_bar_mode_effective() == "new_tab_only") apply_bookmarks_bar();  // navigation off/onto the start page
        if (!p3win::is_web_uri(t->url)) return;
        if (!p3_private(t) && t == cur && !t->reader && is_web(t) && g_site_prefs.reader_default(SitePrefs::host_of(t->url)))
            toggle_reader_mode();
        if (config.force_dark_web) p3_force_dark_apply(t);
        p3win::TabExtra& ex = p3_ex(t);
        if (ex.back_forward) {
            ex.back_forward = false;
            const auto hit = ex.scroll.find(t->url);
            if (hit != ex.scroll.end() && hit->second > 0) p3_run(t, scroll_restore_js(hit->second));
        }
    }
    // The page title changed: remembered for the history page (same conditions as recording the visit).
    void p3_on_title(WinTab* t) {
        if (!t->goudp_view && !p3_private(t) && should_record_history(t->url, false)) p3win::g_history_titles.set(t->url, t->title);
    }
    // Third-party hosts a page loaded (resources: message): per-tracker counts for the privacy report, memory only.
    void p3_note_blocked(WinTab* t, const std::vector<std::string>& hosts) {
        if (!t || p3_private(t) || !config.strict_tracker_block_on_start) return;
        for (const auto& h : hosts) if (PrivacyManager::is_tracker_domain(h)) privacy.note_blocked(h);
    }

    // ----- load errors -----
    // What the user typed in the address bar (for the error page's search link and the "https chosen" offer).
    void p3_note_typed(WinTab* t, const std::string& raw, const std::string& resolved, bool from_address_bar) {
        if (from_address_bar) {
            p3_last_typed_raw = raw.substr(0, 400);
            p3_last_typed_url = resolved;
            p3_last_typed_at = static_cast<long long>(std::time(nullptr));
        }
        // An https address the browser chose itself (no scheme typed): remembered so a refused or timed-out connection can
        // offer the plain http address instead (never for a typed https:// or a link).
        const size_t sch = raw.find("://");
        const bool typed_scheme = sch != std::string::npos && raw.find_first_of("/?# ") > sch;
        const bool chosen = from_address_bar && resolved.rfind("https://", 0) == 0 && !typed_scheme && raw.rfind("go://", 0) != 0;
        p3_https_chosen[t->id] = chosen ? resolved : std::string();
    }
    bool p3_on_error_page(const WinTab* t) const { return t && p3_error_tabs.count(t->id) != 0; }
    // The load-error page, with the search offer when the failed address is what the user just typed.
    std::string p3_error_html(WinTab* t, const std::string& reason) {
        p3_error_tabs.insert(t->id);
        const std::string typed = sugg_typed_for_error(t->url, p3_last_typed_url, p3_last_typed_raw,
                                                       static_cast<long long>(std::time(nullptr)), p3_last_typed_at);
        if (typed.empty()) return build_load_error_page_html(config, t->url, reason);
        return build_load_error_page_html(config, t->url, reason, typed, settings_engine_name(config),
                                          config.search_url_for(url_encode(typed)));
    }
    // A failed load that the browser itself started on https: offer http instead (once). True = the offer page is shown.
    bool p3_http_fallback(WinTab* t, const std::string& reason) {
        auto it = p3_https_chosen.find(t->id);
        if (it == p3_https_chosen.end() || it->second.empty() || it->second != t->url) return false;
        it->second.clear();  // at most once per navigation
        const std::optional<std::string> fb = http_fallback_for(t->url, "", 0, false, reason);
        if (!fb || fb->rfind("http://", 0) != 0) return false;
        p3_error_tabs.insert(t->id);
        p3_load_html(t, build_http_fallback_page_html(config, t->url, *fb));
        set_toast("The secure connection to this site failed.");
        return true;
    }
