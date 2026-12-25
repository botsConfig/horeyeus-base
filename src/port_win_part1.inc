    // ==================== WINDOWS PORT 2.7.0, PART 1 (members of Impl) ====================
    // Included by browser_ui_windows.cpp inside `struct BrowserApp::Impl`. Ports the Linux functions of the 2.7.0 diff that sit
    // between rebuild_three_dots_menu and tab_group_new (browser_ui.cpp): menu rows, forget site, tab menu rows, unload tab,
    // crash recovery, recently closed, tab groups, page context-menu entries, permissions, link bar, zoom chip, start-up and
    // timers. Names that exist on Linux keep their Linux names; helpers of this part start with p1_.
    // Functions of other parts that this file calls (declared nowhere here, see port_win_part1_stubs*.inc for stand-ins):
    //   part 0: tab_extra, memory_saver_now / _wake / _put_to_sleep, g_closed_tabs, closed_tabs_save / _load, g_site_prefs,
    //           site_prefs_save / _load, apply_site_view_settings, g_restore_defer_shown, filter_list_reload, g_filter_loaded
    //   part 2: tab_group_new, tab_groups_load, tab_move_to_index, hover_card_arm / hover_card_hide, run_action ids
    //           (fill_address, save_offline, hide_element, copy_text_link, print_selection, copy_markdown, add_search_keyword,
    //           clear_data, view_source, page_info)

    // ---------- state (same names as the Linux members) ----------
    TabGroups tab_groups_;                // [tabs] A55: the model (tab_groups.hpp); a WinTab's id is the tab id
    bool life_lazy_open_ = false;         // [life] A76: tabs opened now start unloaded and load when first selected
    std::string life_lock_path_, life_lock_last_;  // [life] B92: this window's crash-recovery lock and its last text
    HWND p1_link_bar = nullptr;           // [keys] A31: hovered link address, bottom-left of the page area
    HWND p1_zoom_chip = nullptr;          // [keys] B60: zoom level beside the address bar, click resets
    std::wstring p1_zoom_text;            // what the chip shows ("" = hidden)
    int p1_pages_left = 0, p1_pages_bottom = 0, p1_client_w = 0;  // set by layout(): where the page area is
    ULONGLONG p1_strip_click_at = 0;      // [tabs] B33: time of the last left click on the empty strip (double-click test)
    POINT p1_strip_click_pt{0, 0};
    IDropTarget* p1_drop_target = nullptr;  // [tabs] A96: links and text dropped on the strip

    bool p1_alive(const WinTab* t) const { return t && tab_index(t) >= 0; }
    bool p1_private(const WinTab* t) const { return t->isolated || t->tor || t->goudp_view || config.tor_whole_browser; }
    std::wstring p1_keys(const char* action) {
        const auto list = keymap.combos(action);
        return list.empty() ? std::wstring() : to_wide(keybinds::display(list.front()));
    }

    // Runs `js` in the tab and tells the answer (true only for the JSON text "true"). `fail` is what a failed run answers.
    void p1_eval_bool(WinTab* t, const std::string& js, bool fail, std::function<void(WinTab*, bool)> done) {
        if (!t || !t->webview) { done(t, fail); return; }
        const int id = t->id;
        std::shared_ptr<bool> ta = t->alive, ia = alive;
        const HRESULT hr = t->webview->ExecuteScript(to_wide(js).c_str(),
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>([this, id, ta, ia, fail, done](HRESULT err, LPCWSTR result) -> HRESULT {
                if (!*ia || !*ta) return S_OK;
                WinTab* x = find_tab_id(id);
                if (!x) return S_OK;
                done(x, SUCCEEDED(err) && result ? std::wstring(result) == L"true" : fail);
                return S_OK;
            }).Get());
        if (FAILED(hr)) done(t, fail);
    }
    // Same for a script that returns a string; has = the page answered with one.
    void p1_eval_text(WinTab* t, const std::string& js, std::function<void(WinTab*, bool, std::string)> done) {
        if (!t || !t->webview) return;
        const int id = t->id;
        std::shared_ptr<bool> ta = t->alive, ia = alive;
        t->webview->ExecuteScript(to_wide(js).c_str(),
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>([this, id, ta, ia, done](HRESULT err, LPCWSTR result) -> HRESULT {
                if (!*ia || !*ta) return S_OK;
                WinTab* x = find_tab_id(id);
                if (!x) return S_OK;
                std::string text;
                const bool has = SUCCEEDED(err) && result && p1_json_text(result, text);
                done(x, has, text);
                return S_OK;
            }).Get());
    }

    // ==================== THREE-DOTS MENU ROWS ====================
    // build_menu() clears ctx_actions and calls these; rows run through the same ctx machinery as the tab menu.
    void p1_menu_row(int column, const std::wstring& label, std::function<void()> fn, const wchar_t* icon = L"",
                     const std::wstring& shortcut = std::wstring()) {
        if (ctx_actions.size() > static_cast<size_t>(kIdCtxMax - kIdCtxBase)) return;
        MenuItem m;
        m.label = label;
        m.cmd = kIdCtxBase + static_cast<int>(ctx_actions.size());
        m.icon = icon;
        m.keys = shortcut;
        m.column = column;
        menu_rows.push_back(m);
        ctx_actions.push_back(std::move(fn));
    }
    void p1_ctx_header(const std::wstring& label) {  // a titled divider inside a tab / context menu
        MenuItem h;
        h.header = true;
        h.label = label;
        menu_rows.push_back(h);
    }
    // After "Share page": the page tools added in 2.7.0.
    void p1_menu_page_rows(int column) {
        if (config.autofill_enabled && !config.autofill_profile.empty() && cur && is_web_uri(cur->url))
            p1_menu_row(column, L"Fill address form", [this]() { run_action("fill_address"); }, L"\xE8A5");
        p1_menu_row(column, L"Save page for offline reading", [this]() { run_action("save_offline"); });
        p1_menu_row(column, L"Hide an element on this page", [this]() { run_action("hide_element"); }, L"", p1_keys("hide_element"));
        p1_menu_row(column, L"Copy link to selected text", [this]() { run_action("copy_text_link"); }, L"\xE8C8", p1_keys("copy_text_link"));
        p1_menu_row(column, L"Print selection", [this]() { run_action("print_selection"); }, L"\xE749", p1_keys("print_selection"));
        p1_menu_row(column, L"Copy page as Markdown", [this]() { run_action("copy_markdown"); }, L"\xE8C8", p1_keys("copy_markdown"));
        p1_menu_row(column, L"Add search keyword from the focused search box", [this]() { run_action("add_search_keyword"); }, L"",
                    p1_keys("add_search_keyword"));
    }
    // Privacy group: replaces the single "Delete browsing data..." row.
    void p1_menu_privacy_rows(int column) {
        p1_menu_row(column, L"Site settings (zoom, permissions, user agent)", [this]() { open_tab("horeyeus://site-settings/", true); }, L"\xE713");
        p1_menu_row(column, L"Cookie manager", [this]() { open_tab("horeyeus://cookies/", true); });
        p1_menu_row(column, L"Privacy report", [this]() { open_tab("horeyeus://privacy-report/", true); });  // [data] A61
        const std::string cur_host = PrivacyManager::extract_site_host(cur_url());
        p1_menu_row(column, to_wide("Forget this site" + std::string(cur_host.empty() ? " (open a site first)" : (": " + cur_host))),
                    [this]() { if (cur) forget_site_for_tab(cur); }, L"\xE74D");  // [data] A49
        p1_menu_row(column, L"Delete browsing data\x2026", [this]() { run_action("clear_data"); }, L"\xE74D", p1_keys("clear_data"));
    }
    // Settings and help group: replaces the single "Keyboard shortcuts" row.
    void p1_menu_help_rows(int column) {
        p1_menu_row(column, L"Saved sessions", [this]() { open_tab("horeyeus://sessions/", true); });
        // [gaps] A59: "Restore previous session" opens the newest autosave (written only while "Reopen tabs from last time" is on).
        if (last_autosave(sessions_dir())) {
            p1_menu_row(column, L"Restore previous session", [this]() {
                const auto prev = last_autosave(sessions_dir());
                if (!prev) { set_toast("No previous session saved."); return; }
                size_t opened = 0;
                life_lazy_open_ = true;  // [life] A76: opened in the background, each tab loads when first selected
                for (const auto& st : *prev) {
                    if (opened >= 100) break;
                    if (!session_url_ok(st.url)) continue;
                    WinTab* nt = open_tab(st.url, false);
                    if (nt && st.pinned) set_tab_pinned(nt, true, false);
                    ++opened;
                }
                life_lazy_open_ = false;
                if (opened) set_toast("Restored previous session (" + std::to_string(opened) + " tabs)");
                else set_toast("The previous session has no tabs to open.");
            });
        }
        p1_menu_row(column, L"Keyboard shortcuts", [this]() { open_tab("horeyeus://shortcuts/", true); });
    }

    // ==================== FORGET THIS SITE (A49) ====================
    // Cookies and stored data of one site in this tab's profile: the cookies whose domain is the site or a subdomain, and
    // the page's own storage and caches (WebView2 has no per-site "remove website data" call). The tab reloads when done.
    void p1_delete_site_data(WinTab* tab) {
        if (!p1_alive(tab) || !tab->webview) return;
        const std::string host = PrivacyManager::extract_site_host(tab->url);
        if (host.empty()) { set_toast("Open a website first: this tab has no site data."); return; }
        const std::string domain = site_modes::base_domain(host);
        privacy.remove_saved_site(host);
        privacy.remove_saved_domain(domain);
        const int id = tab->id;
        std::shared_ptr<bool> ta = tab->alive, ia = alive;
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> jar;
        if (SUCCEEDED(tab->webview.As(&w2)) && w2 && SUCCEEDED(w2->get_CookieManager(&jar)) && jar) {
            jar->GetCookies(L"", Callback<ICoreWebView2GetCookiesCompletedHandler>(
                [jar, domain](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                    UINT n = 0;
                    if (FAILED(hr) || !list || FAILED(list->get_Count(&n))) return S_OK;
                    for (UINT i = 0; i < n; ++i) {
                        ComPtr<ICoreWebView2Cookie> c;
                        if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                        LPWSTR d = nullptr;
                        c->get_Domain(&d);
                        std::string cd = d ? to_utf8(d) : std::string();
                        CoTaskMemFree(d);
                        while (!cd.empty() && cd.front() == '.') cd.erase(cd.begin());
                        const bool hit = cd == domain || (cd.size() > domain.size() && cd.compare(cd.size() - domain.size() - 1, std::string::npos, "." + domain) == 0);
                        if (hit) jar->DeleteCookie(c.Get());
                    }
                    return S_OK;
                }).Get());
        }
        tab->webview->ExecuteScript(
            L"try{localStorage.clear();sessionStorage.clear();}catch(_){}"
            L"try{if(window.caches)caches.keys().then(function(k){k.forEach(function(n){caches.delete(n)})})}catch(_){}"
            L"try{if(indexedDB&&indexedDB.databases)indexedDB.databases().then(function(l){l.forEach(function(d){indexedDB.deleteDatabase(d.name)})})}catch(_){}",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>([this, id, ta, ia, domain](HRESULT, LPCWSTR) -> HRESULT {
                if (!*ia || !*ta) return S_OK;
                set_toast("Deleted cookies, storage and cache for " + domain + " and its subdomains.");
                if (WinTab* x = find_tab_id(id)) reload_tab(x);
                return S_OK;
            }).Get());
    }

    // [data] A49: "Forget this site" = history of the host and its subdomains, cookies and other site data, the site's saved
    // settings and its entries in "recently closed". Bookmarks stay. Asks first.
    void forget_site_for_tab(WinTab* tab) {
        if (!p1_alive(tab)) return;
        const std::string site = SitePrefs::host_of(tab->url);  // lower-case, no "www."; "" for internal pages
        if (site.empty()) { set_toast("Open a website first: this tab has no site to forget."); return; }
        const int id = tab->id;
        if (!p1_confirm(hwnd, "Forget this site",
                        "Forget " + site + "?\nIts history, cookies and stored data, its site settings and its recently closed tabs are deleted. Bookmarks stay.",
                        "Forget this site"))
            return;
        tab = find_tab_id(id);  // the question is modal: the tab may be gone
        if (!tab) return;
        const size_t history_removed = privacy.remove_history_for_host(site);
        g_history_titles.keep_only(privacy.history());  // [fix4] 3
        for (const auto& h : ui_data::site_prefs_hosts_for(g_site_prefs, site)) g_site_prefs.clear(h);
        site_prefs_save();
        g_closed_tabs = ui_data::closed_tabs_without_host(g_closed_tabs, site);
        closed_tabs_save();
        for (const auto& t : tabs)
            if (t->webview && t->url.rfind("horeyeus://history", 0) == 0) navigate_tab(t.get(), "horeyeus://history/");
        set_toast("Forgot " + site + ": " + std::to_string(history_removed) + (history_removed == 1 ? " history entry" : " history entries") + " removed.");
        p1_delete_site_data(tab);  // cookies, storage and cache; reloads the tab when done
    }

    // ==================== TAB MENU ROWS ====================
    // Windows menus have no submenus: a titled divider and the rows below it stand for the Linux submenu.
    void p1_apply_site_view(WinTab* t) {
        if (t && t->webview) apply_site_view_settings(t, t->url, false, false, build_user_agent(), config.allow_popups);
    }
    // After "Pin tab": per-site user agent and per-site extension switches.
    void p1_tab_menu_site_rows(WinTab* t) {
        const int id = t->id;
        const std::string site = SitePrefs::host_of(t->url);
        if (!t->isolated && !t->tor && !config.tor_whole_browser && !site.empty()) {
            // Per-site user agent: stored in Site settings and used for every visit to this site.
            const std::string cur_ua = g_site_prefs.user_agent(site);
            p1_ctx_header(L"User agent");
            for (const auto& up : ua_presets()) {
                const bool on = up.ua == cur_ua;
                ctx_add(to_wide((on ? "\xE2\x97\x8F " : "\xE2\x97\x8B ") + up.label), [this, id, site, up]() {
                    g_site_prefs.set_user_agent(site, up.ua);
                    site_prefs_save();
                    WinTab* x = find_tab_id(id);
                    p1_apply_site_view(x);
                    set_toast("User agent for " + site + ": " + up.label);
                    if (x) reload_tab(x);
                });
            }
        }
        // [data] A90: turn an enabled extension off (or on again) for this site and its subdomains. Web pages only.
        if (!t->goudp_view && ui_data::extension_site_menu_applies(t->url)) {
            std::vector<std::pair<std::string, std::string>> enabled_exts;  // id, name
            for (const auto& e : extensions.all()) if (e.enabled) enabled_exts.emplace_back(e.id, e.name);
            if (!enabled_exts.empty()) {
                p1_ctx_header(L"Extensions on this site");
                for (const auto& [ext_id, ext_name] : enabled_exts) {
                    ctx_add(to_wide(ui_data::extension_site_label(ext_name, extensions.is_extension_allowed(ext_id, t->url))), [this, id, ext_id = ext_id]() {
                        WinTab* x = find_tab_id(id);
                        if (!x) return;
                        const bool run_here = extensions.is_extension_allowed(ext_id, x->url);
                        if (!extensions.set_extension_excluded(ext_id, x->url, run_here)) {
                            set_toast("The extension setting could not be saved.");
                            return;
                        }
                        set_toast(run_here ? "Extension turned off on this site." : "Extension turned on for this site.");
                        reload_tab(x);  // extension scripts are applied when a page finishes loading: a reload applies the change
                    });
                }
            }
        }
        ctx_sep();
    }
    // "Reload tab" on an unloaded tab shows it (the page loads then); otherwise the normal reload.
    void p1_reload_from_menu(WinTab* x) {
        if (!x) return;
        if (tab_extra(x).sleeping || tab_extra(x).lazy) { select_tab(x); return; }
        reload_tab(x);
    }
    // [tabs] A55: tab groups (a pinned tab is never grouped). Windows has no chip widget: the group name shows in front of the
    // first tab of the group, and "Collapse / Expand group" below does what a click on the chip does on Linux.
    void p1_tab_menu_group_rows(WinTab* t) {
        if (t->pinned) return;
        const int id = t->id;
        ctx_sep();
        ctx_add(L"Add to new group...", [this, id]() { if (WinTab* x = find_tab_id(id)) tab_group_new(x); });
        const std::vector<int> group_ids = tab_groups_.groups();
        if (!group_ids.empty()) {
            p1_ctx_header(L"Add to group");
            size_t shown = 0;
            for (int g : group_ids) {
                if (++shown > 20) break;
                ctx_add(to_wide(uitabs::group_chip_label(tab_groups_.name(g))), [this, id, g]() { if (WinTab* x = find_tab_id(id)) tab_group_assign(x, g); });
            }
        }
        if (const auto grp = tab_groups_.group_of(static_cast<uint64_t>(id))) {
            const int g = *grp;
            ctx_add(tab_groups_.collapsed(g) ? L"Expand group" : L"Collapse group", [this, g]() {
                tab_groups_.set_collapsed(g, !tab_groups_.collapsed(g));
                tab_groups_refresh();
            });
            ctx_add(L"Remove from group", [this, id]() { tab_groups_.unassign(static_cast<uint64_t>(id)); tab_groups_refresh(); });
        }
    }

    // ==================== TAB GROUPS (A55) ====================
    // The model is tab_groups.hpp. A collapsed group shows only its first tab and the open tab (WinTab::group_hidden makes
    // tab_geom give the others no room). Pinned tabs are never grouped.
    void tab_groups_refresh() {
        for (const auto& t : tabs)
            if (t->pinned && tab_groups_.group_of(static_cast<uint64_t>(t->id))) tab_groups_.unassign(static_cast<uint64_t>(t->id));
        std::set<int> met;
        for (const auto& t : tabs) {
            const std::optional<int> g = tab_groups_.group_of(static_cast<uint64_t>(t->id));
            if (!g) { t->group_hidden = false; continue; }
            const bool first = met.insert(*g).second;
            t->group_hidden = !strip_vertical() && !uitabs::group_tab_visible(tab_groups_.collapsed(*g), first, t.get() == cur);
        }
        layout();
        invalidate_tabbar();
    }
    // Text in front of a tab's title: the group chip on the first tab of a group.
    std::string p1_tab_label_prefix(const WinTab* t) const {
        const std::optional<int> g = tab_groups_.group_of(static_cast<uint64_t>(t->id));
        if (!g) return std::string();
        for (const auto& x : tabs) {
            if (tab_groups_.group_of(static_cast<uint64_t>(x->id)) != g) continue;
            if (x.get() != t) return std::string();
            return fix3::chip_text(uitabs::group_chip_label(tab_groups_.name(*g)), tab_groups_.collapsed(*g)) + "  ";
        }
        return std::string();
    }
    bool p1_tab_grouped(const WinTab* t) const { return tab_groups_.group_of(static_cast<uint64_t>(t->id)).has_value(); }

    void tab_group_assign(WinTab* tab, int group) {
        if (!p1_alive(tab) || tab->pinned) return;
        tab_groups_.assign(static_cast<uint64_t>(tab->id), group);
        const std::optional<int> now = tab_groups_.group_of(static_cast<uint64_t>(tab->id));
        if (!now || *now != group) return;  // the group is gone
        std::vector<size_t> others;
        size_t at = 0;
        for (size_t i = 0; i < tabs.size(); ++i) {
            if (tabs[i].get() == tab) at = i;
            else if (tab_groups_.group_of(static_cast<uint64_t>(tabs[i]->id)) == group) others.push_back(i);
        }
        const size_t slot = uitabs::group_join_slot(at, others);  // the group's tabs stay side by side
        if (slot != at) tab_move_to_index(tab, slot, true);
        tab_groups_refresh();
    }

    // ==================== UNLOAD A TAB (A77) ====================
    // "Unload tab" in the tab menu. Same rules and the same unload as the memory saver (memory_saver_put_to_sleep): never private,
    // loading or split tabs, nor a page with typed-in text; a pinned or audio-playing tab only after a question [gaps]; the current
    // tab only when another tab can be shown first.
    void unload_tab(WinTab* tab) {
        if (!tab || !tab->webview) return;
        // [gaps] A77: `asked` = the user confirmed unloading a pinned tab or one that plays sound (those two rules are then waived)
        auto facts_for = [this](WinTab* t, bool asked) {
            ui_life::UnloadFacts f;
            f.web_page = is_web_uri(t->url);
            f.private_tab = p1_private(t);
            f.pinned = t->pinned && !asked;
            f.playing_audio = t->audible && !asked;
            f.loading = false;  // WebView2 keeps no loading flag in this port; a page still loading is covered by the unsaved-input check
            f.already_unloaded = tab_extra(t).sleeping;
            f.split_pane = t == split;
            f.current = t == cur;
            f.tab_count = tabs.size();
            return f;
        };
        bool asked = false;
        ui_life::UnloadVerdict v = ui_life::unload_verdict(facts_for(tab, false));
        if (v == ui_life::UnloadVerdict::Pinned || v == ui_life::UnloadVerdict::PlayingAudio) {
            // [gaps] A77: a pinned tab or one that plays sound is not refused: the user is asked first; the other rules (private,
            // loading, split pane, only tab, unsaved input) still apply.
            const int id = tab->id;
            const std::string ask = ui_gaps::unload_ask_text(tab->pinned, tab->audible);
            if (!p1_confirm(hwnd, "Unload tab", ask, "Unload tab")) return;
            tab = find_tab_id(id);
            if (!tab || !tab->webview) return;
            asked = true;
            v = ui_life::unload_verdict(facts_for(tab, true));
        }
        if (v != ui_life::UnloadVerdict::Ok) { set_toast(ui_life::unload_refusal_text(v)); return; }
        p1_eval_bool(tab, memory_saver_unsaved_js(), true, [this, facts_for, asked](WinTab* t, bool unsaved) {
            if (!t) return;
            if (unsaved) { set_toast(ui_life::unsaved_input_refusal_text()); return; }
            const ui_life::UnloadVerdict again = ui_life::unload_verdict(facts_for(t, asked));  // the page may have changed meanwhile
            if (again != ui_life::UnloadVerdict::Ok) { set_toast(ui_life::unload_refusal_text(again)); return; }
            if (t == cur) {
                std::vector<bool> sleeping;
                size_t at = 0;
                for (size_t i = 0; i < tabs.size(); ++i) {
                    if (tabs[i].get() == t) at = i;
                    sleeping.push_back(tab_extra(tabs[i].get()).sleeping);
                }
                const int next = ui_life::neighbour_to_select(at, sleeping);
                if (next < 0) { set_toast(ui_life::unload_refusal_text(ui_life::UnloadVerdict::OnlyTab)); return; }
                select_tab(tabs[static_cast<size_t>(next)].get());
                if (t == cur) return;  // the other tab could not be shown: keep this one
            }
            memory_saver_put_to_sleep(t);
            invalidate_tabbar();
            set_toast("Tab unloaded. It loads again when you select it.");
        });
    }

    // A restored or reopened tab that starts unloaded (lazy): decided when the tab is opened, before it is selected.
    void p1_open_hook(WinTab* t, bool switch_to) {
        if (!t || !life_lazy_open_ || t->goudp_view) return;
        const bool shown = (switch_to || !cur) && !g_restore_defer_shown;
        if (!ui_life::starts_unloaded(shown, t->tor, true) || t->url == "horeyeus://tor-blocked/") return;
        TabExtra& lx = tab_extra(t);
        lx.lazy = true;
        lx.sleeping = true;
        lx.last_active = memory_saver_now();
        t->title = ui_life::lazy_tab_title(t->url);
    }
    // Before the shown tab changes: the tab being left counts as used just now.
    void p1_select_before(WinTab* t) {
        if (cur && cur != t) tab_extra(cur).last_active = memory_saver_now();
    }
    // After it changed: the first time a restored tab is shown it loads its page; an unloaded one wakes.
    void p1_select_after(WinTab* t) {
        TabExtra& lx = tab_extra(t);
        if (lx.lazy) {  // [life] A76
            lx.lazy = false;
            lx.sleeping = false;
            if (t->webview) navigate_tab(t, t->url);  // no view yet: setup_tab loads it
        }
        memory_saver_wake(t);
        lx.last_active = memory_saver_now();
        if (config.bookmarks_bar_mode_effective() == "new_tab_only") apply_bookmarks_bar();
    }
    // setup_tab: a lazy tab does not load yet (its view stays empty until it is first selected).
    bool p1_lazy_skip_load(WinTab* t) { return tab_extra(t).lazy; }
    bool p1_asleep(WinTab* t) { return tab_extra(t).sleeping; }
    // A tab shown in the split pane must have its page.
    void p1_split_prepare(WinTab* t) {
        TabExtra& lx = tab_extra(t);
        if (lx.lazy) { lx.lazy = false; lx.sleeping = false; if (t->webview) navigate_tab(t, t->url); }
        else memory_saver_wake(t);
    }

    // ==================== CLOSE, REOPEN AND RECENTLY CLOSED ====================
    // close_tab: the entry for "recently closed" (with place, pin and time) and the tab leaves its group.
    void p1_closing(WinTab* t, int idx) {
        if (closed_tab_storable(t->url, t->isolated, t->tor || config.tor_whole_browser)) {
            ClosedTab ct;
            ct.url = t->url;
            ct.title = t->title == "New Tab" ? std::string() : t->title;
            ct.pinned = t->pinned;
            ct.index = idx;
            ct.closed_at = static_cast<int64_t>(std::time(nullptr));
            g_closed_tabs.push(ct);
            closed_tabs_save();
        }
        tab_groups_.unassign(static_cast<uint64_t>(t->id));
        p0_extras.erase(t->id);
    }
    void reopen_closed_tab() {
        std::optional<ClosedTab> ct = g_closed_tabs.pop();
        if (!ct) { set_toast("No recently closed tabs"); return; }  // [tabs] B81
        closed_tabs_save();
        WinTab* t = open_tab(ct->url, true);
        if (t) {
            if (ct->pinned) set_tab_pinned(t, true, false);
            else if (ct->index >= 0 && static_cast<size_t>(ct->index) < tabs.size()) tab_move_to_index(t, static_cast<size_t>(ct->index), false);
        }
        set_toast("REOPENED TAB: " + ct->url);
    }
    // [tabs] A45: reopens one entry of the closed-tabs store (found again by what identifies it, since the list may have
    // changed while the menu was open) at its old place, pinned as before, like Ctrl+Shift+T.
    void restore_closed_entry(const std::string& url, int64_t closed_at, int index) {
        const auto& items = g_closed_tabs.items();
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].url != url || items[i].closed_at != closed_at || items[i].index != index) continue;
            const ClosedTab ct = items[i];
            g_closed_tabs.remove_at(i);
            closed_tabs_save();
            WinTab* t = open_tab(ct.url, true);
            if (t) {
                if (ct.pinned) set_tab_pinned(t, true, false);
                else if (ct.index >= 0 && static_cast<size_t>(ct.index) < tabs.size()) tab_move_to_index(t, static_cast<size_t>(ct.index), false);
            }
            set_toast("REOPENED TAB: " + ct.url);
            return;
        }
        set_toast("That tab is no longer in the list.");
    }
    // [tabs] A45: "Recently closed" list (last 10 entries of the closed-tabs store) on the strip and the + button. The titles come
    // from web pages: they go into plain labels, cut to 50 characters by uitabs::recent_label.
    void show_recent_closed_menu(POINT screen_at) {
        ctx_begin();
        p1_ctx_header(L"Recently closed");
        const auto& items = g_closed_tabs.items();
        const size_t n = std::min(items.size(), uitabs::kRecentMenuEntries);
        for (size_t i = 0; i < n; ++i) {
            const ClosedTab& c = items[i];
            const std::string url = c.url;
            const int64_t at = c.closed_at;
            const int index = c.index;
            ctx_add(to_wide(uitabs::recent_label(c.title, c.url)), [this, url, at, index]() { restore_closed_entry(url, at, index); });
        }
        if (n == 0) {
            MenuItem none;
            none.label = L"No recently closed tabs";  // cmd 0: a plain row that does nothing
            menu_rows.push_back(none);
        }
        ctx_show(screen_at);
    }
    // [tabs] B33 B52 A45: a press on the empty part of the tab strip (not on a tab, not on the + button). Middle click and
    // double click open a new tab; right click shows the "Recently closed" list. `client` is in tab bar coordinates.
    // kind: 1 left press (a second press close to the first one is the double click), 2 middle, 3 right. True = used up.
    bool tab_strip_press(POINT client, int kind) {
        if (!tabbar || tabs.empty()) return false;
        if (kind == 3) {
            POINT at = client;
            ClientToScreen(tabbar, &at);
            show_recent_closed_menu(at);
            return true;
        }
        if (kind == 2) { open_tab(config.new_tab_url(), true); return true; }
        const ULONGLONG now = GetTickCount64();
        const bool dbl = p1_strip_click_at != 0 && now - p1_strip_click_at <= GetDoubleClickTime() &&
                         std::abs(client.x - p1_strip_click_pt.x) <= GetSystemMetrics(SM_CXDOUBLECLK) &&
                         std::abs(client.y - p1_strip_click_pt.y) <= GetSystemMetrics(SM_CYDOUBLECLK);
        p1_strip_click_at = dbl ? 0 : now;
        p1_strip_click_pt = client;
        if (!dbl) return false;
        open_tab(config.new_tab_url(), true);
        return true;
    }
    // A press on the + button with the right mouse button lists the recently closed tabs too.
    void p1_plus_right_click(POINT client) {
        ClientToScreen(tabbar, &client);
        show_recent_closed_menu(client);
    }

    // [tabs] A96: a link or text dropped on the strip (`client` = tab bar coordinates). Onto a tab it loads there; onto empty
    // space it opens a new tab. Only http, https and file addresses open; anything else is searched as text with the current engine.
    void tab_drop_external(POINT client, const std::string& data) {
        const uitabs::DropAction act = uitabs::classify_drop(data);
        if (act.kind == uitabs::DropAction::Kind::None) return;
        const std::string target = act.kind == uitabs::DropAction::Kind::OpenUrl ? act.value : config.search_url_for(url_encode(act.value));
        WinTab* hit = nullptr;
        const TabHit h = hit_test(client.x, client.y);
        if (h.tab >= 0 && static_cast<size_t>(h.tab) < tabs.size()) hit = tabs[static_cast<size_t>(h.tab)].get();
        if (hit && hit->webview && !hit->goudp_view) {  // a Driftline app tab keeps its page: the link opens beside it
            select_tab(hit);
            navigate_tab(hit, target);
        } else {
            open_tab(target, true);
        }
    }

    // ==================== CRASH RECOVERY (B92) ====================
    // While a window process runs it keeps <data_root>/running-<pid>.lock (owner-only): the process id and start time, and the
    // addresses (http, https) of its ordinary tabs; nothing about isolated, Tor or goudp:// tabs, and nothing at all with Tor for
    // the whole browser. A clean exit removes it. A lock whose process is gone marks a crash: the next start reads it, deletes it
    // at once, and offers to reopen those tabs.
    void life_recovery_write(bool force) {
        if (life_lock_path_.empty() || config.tor_whole_browser) return;
        std::vector<ui_life::RecoveryTab> rt;
        for (const auto& t : tabs) {
            if (t->isolated || t->tor || t->goudp_view) continue;
            rt.push_back({life_session_address(t.get()), t->pinned});
        }
        const long long pid = platform::current_pid();
        const std::string text = ui_life::serialize_recovery_lock(pid, p1_proc_start(pid), rt);
        if (!force && text == life_lock_last_) return;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(life_lock_path_).parent_path(), ec);
        if (platform::write_private_file(life_lock_path_, text)) life_lock_last_ = text;
    }
    void life_recovery_end() {
        if (life_lock_path_.empty()) return;
        std::error_code ec;
        std::filesystem::remove(life_lock_path_, ec);
        std::filesystem::remove(life_lock_path_ + ".tmp", ec);
        life_lock_path_.clear();
    }
    void life_recovery_start() {
        const std::string root = UserConfig::data_root_dir();
        const long long me = platform::current_pid();
        std::vector<ui_life::RecoveryTab> found;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const long long pid = ui_life::recovery_lock_pid(to_utf8(it->path().filename().wstring()));
            if (pid <= 0 || pid == me) continue;
            std::error_code e2;
            if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(it->path(), e2)) || e2 ||
                std::filesystem::file_size(it->path(), e2) > (1u << 20))
                continue;
            std::ifstream in(it->path(), std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            in.close();
            const ui_life::RecoveryLock lock = ui_life::parse_recovery_lock(text);
            if (lock.valid && ui_life::lock_owner_alive(p1_pid_exists(pid), lock.start, p1_proc_start(pid))) continue;  // another window runs
            found.insert(found.end(), lock.tabs.begin(), lock.tabs.end());
            std::filesystem::remove(it->path(), e2);  // read once: whatever the answer, the addresses leave the disk now
        }
        if (!config.tor_whole_browser) life_lock_path_ = (std::filesystem::path(root) / ui_life::recovery_lock_name(me)).string();
        life_recovery_write(true);
        std::vector<std::string> open_urls;
        for (const auto& t : tabs) open_urls.push_back(t->url);
        const std::vector<ui_life::RecoveryTab> offer = ui_life::recovery_to_offer(found, open_urls);
        if (offer.empty()) return;
        std::shared_ptr<bool> ia = alive;
        post_ui([this, ia, offer]() {  // after the first window paint: the question must not hold the start-up
            if (!*ia) return;
            if (!p1_confirm(hwnd, "Restore tabs", ui_life::recovery_offer_text(offer.size()), "Restore")) return;
            life_lazy_open_ = true;  // the first tab loads, the others when first selected
            bool first = true;
            for (const auto& t : offer) {
                WinTab* nt = open_tab(t.url, first);
                if (nt && t.pinned) set_tab_pinned(nt, true, false);
                first = false;
            }
            life_lazy_open_ = false;
            set_toast("Restored " + std::to_string(offer.size()) + (offer.size() == 1 ? " tab" : " tabs"));
        });
    }

    // ==================== TIMERS ====================
    // [data] A59: crash-safe autosave once a minute (http/https tabs of normal tabs only), while ui_data::autosave_wanted(cfg).
    void p1_autosave() {
        if (!ui_data::autosave_wanted(config)) return;
        std::vector<SessionTab> st;
        for (const auto& t : tabs) {
            if (!t->webview || t->goudp_view) continue;
            if (!ui_data::autosave_tab_storable(t->url, t->isolated, t->tor || config.tor_whole_browser)) continue;
            if (!session_url_ok(t->url)) continue;
            st.push_back({t->url, t->title.size() > 300 ? t->title.substr(0, 300) : t->title, t->pinned});
        }
        autosave_session(sessions_dir(), st);
    }
    // Memory saver (Settings -> Browsing): once a minute, background web tabs idle for the chosen time are unloaded.
    void p1_memory_saver_tick() {
        const int64_t now = memory_saver_now();
        const int minutes = config.unload_idle_tabs_minutes;
        std::vector<port::TabActivity> acts;
        std::vector<int> by_id;  // TabActivity::id - 1 -> WinTab::id
        for (const auto& t : tabs) {
            if (!t->webview) continue;
            TabExtra& ex = tab_extra(t.get());
            if (t.get() == cur) { ex.last_active = now; if (ex.sleeping && !ex.lazy) memory_saver_wake(t.get()); }
            if (ex.last_active == 0) ex.last_active = now;
            if (!UserConfig::valid_unload_idle_minutes(minutes) || minutes <= 0) continue;
            // Never: goudp:// tabs, isolated and Tor tabs (their session lives only in the view), built-in pages, the split-screen
            // pane or a view in full screen.
            if (t->goudp_view || t->isolated || t->tor || !is_web_uri(t->url) || t.get() == split || (is_fullscreen && t.get() == cur)) continue;
            port::TabActivity a;
            a.id = by_id.size() + 1;
            a.last_active = ex.last_active;
            a.pinned = t->pinned;
            a.playing_audio = t->audible;
            a.loaded = !ex.sleeping;
            a.is_current = (t.get() == cur);
            acts.push_back(a);
            by_id.push_back(t->id);
        }
        for (uint64_t aid : port::tabs_to_unload(acts, now, minutes)) {
            if (aid == 0 || aid > by_id.size()) continue;
            WinTab* t = find_tab_id(by_id[static_cast<size_t>(aid - 1)]);
            if (!t) continue;
            // A page with typed-in text stays loaded (see memory_saver_unsaved_js).
            p1_eval_bool(t, memory_saver_unsaved_js(), true, [this](WinTab* x, bool unsaved) {
                if (unsaved || !x || x == cur || x == split || x->pinned || x->isolated || x->tor || x->goudp_view || !is_web_uri(x->url) || x->audible) return;
                memory_saver_put_to_sleep(x);
                invalidate_tabbar();
            });
        }
    }
    // WM_TIMER on the main window. True = it was one of ours.
    bool p1_timer(UINT_PTR timer_id) {
        if (timer_id == kP1RecoveryTimer) { life_recovery_write(false); return true; }
        if (timer_id == kP1AutosaveTimer) { p1_autosave(); return true; }
        if (timer_id == kP1SaverTimer) { p1_memory_saver_tick(); return true; }
        return false;
    }

    // ==================== WINDOW CLOSE (confirm) ====================
    // Several tabs and no "reopen my tabs": ask first. true = go on closing. The Windows message box has three buttons:
    // Yes closes, No closes and never asks again, Cancel keeps the window.
    bool p1_close_ok() {
        if (!config.confirm_close_tabs || config.restore_tabs || tabs.size() < 2) return true;
        const std::wstring text = L"Close " + std::to_wstring(tabs.size()) + L" tabs?\n\nYes: close the window\nNo: close it and don't ask again\nCancel: keep it open";
        const int answer = MessageBoxW(hwnd, text.c_str(), L"Close tabs", MB_YESNOCANCEL | MB_DEFBUTTON3 | MB_ICONQUESTION | MB_APPLMODAL);
        if (answer == IDCANCEL) return false;
        if (answer == IDNO) { config.confirm_close_tabs = false; config.save(); }
        return true;
    }

    // ==================== LINK BAR AND ZOOM CHIP (A31, B60) ====================
    void p1_create_chrome(HINSTANCE inst) {
        p1_link_bar = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, 0, 0, 10, 10, hwnd, nullptr, inst, nullptr);
        p1_zoom_chip = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_CENTER | SS_NOPREFIX | SS_CENTERIMAGE, 0, 0, 10, 10, hwnd, nullptr, inst, nullptr);
        if (p1_link_bar) SendMessageW(p1_link_bar, WM_SETFONT, reinterpret_cast<WPARAM>(mono_font), TRUE);
        if (p1_zoom_chip) SendMessageW(p1_zoom_chip, WM_SETFONT, reinterpret_cast<WPARAM>(bold_font), TRUE);
    }
    HBRUSH p1_ctlcolor(HWND ctl, HDC dc) {
        if (!ctl || (ctl != p1_link_bar && ctl != p1_zoom_chip) || !br_bar) return nullptr;
        SetTextColor(dc, ctl == p1_zoom_chip ? col.accent : col.fg);
        SetBkColor(dc, col.bar);
        return br_bar;
    }
    // Width the zoom chip takes from the address entry (0 while hidden).
    int p1_zoom_reserved() const { return p1_zoom_text.empty() ? 0 : px(52); }
    // Called at the end of layout(): where the page area is now; places the chip and the link bar.
    void p1_layout_chrome(int pages_left, int pages_bottom, int w) {
        p1_pages_left = pages_left;
        p1_pages_bottom = pages_bottom;
        p1_client_w = w;
        if (p1_zoom_chip) {
            if (p1_zoom_text.empty()) ShowWindow(p1_zoom_chip, SW_HIDE);
            else {
                const int cw = px(48), ch = std::min(px(22), static_cast<int>(url_outer.bottom - url_outer.top) - 4);
                SetWindowPos(p1_zoom_chip, HWND_TOP, url_outer.right - px(10) - cw, (url_outer.top + url_outer.bottom - ch) / 2, cw, ch,
                             SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
        p1_link_place();
    }
    void p1_link_place() {
        if (!p1_link_bar || !IsWindowVisible(p1_link_bar)) return;
        const int bh = px(22);
        const int bw = std::min(std::max(px(120), static_cast<int>(GetWindowTextLengthW(p1_link_bar)) * px(8) + px(16)),
                                std::max(px(120), p1_client_w - p1_pages_left));
        SetWindowPos(p1_link_bar, HWND_TOP, p1_pages_left, p1_pages_bottom - bh, bw, bh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    // The address of the hovered link of the shown tab, as plain text (keys link_hover_text); never logged or stored.
    void p1_link_set(const std::string& url) {
        if (!p1_link_bar) return;
        const std::string text = url.empty() ? std::string() : link_hover_text(url);
        if (text.empty()) { ShowWindow(p1_link_bar, SW_HIDE); return; }
        SetWindowTextW(p1_link_bar, to_wide(text).c_str());
        ShowWindow(p1_link_bar, SW_SHOWNOACTIVATE);
        p1_link_place();
    }
    // Zoom chip text of the shown tab: "" while the zoom is the default, else "125%". Called when the shown tab, its zoom or its
    // page changes (update_badges and the ZoomFactorChanged event).
    void p1_zoom_update() {
        std::wstring text;
        if (cur && cur->controller) {
            double z = 1.0;
            if (SUCCEEDED(cur->controller->get_ZoomFactor(&z))) text = to_wide(zoom_chip_text(z, config.ui_scale * config.default_zoom));
        }
        if (text == p1_zoom_text) return;
        p1_zoom_text = text;
        if (p1_zoom_chip) SetWindowTextW(p1_zoom_chip, text.c_str());
        layout();  // the address entry gives the chip its room
    }
    // A click on the main window that is not on a caption button: the security badge opens page info, the zoom chip resets.
    // The two are STATIC controls without notifications, so their clicks arrive here. True = used up.
    bool p1_main_click(int x, int y) {
        auto inside = [&](HWND c) {
            if (!c || !IsWindowVisible(c)) return false;
            RECT r{};
            GetWindowRect(c, &r);
            POINT a{r.left, r.top}, b{r.right, r.bottom};
            ScreenToClient(hwnd, &a);
            ScreenToClient(hwnd, &b);
            return x >= a.x && x < b.x && y >= a.y && y < b.y;
        };
        if (inside(p1_zoom_chip)) { run_action("zoom_reset"); return true; }
        if (inside(GetDlgItem(hwnd, kIdSec))) { run_action("page_info"); return true; }  // [untagged] click on the security badge
        return false;
    }

    // ==================== PAGE EVENTS (setup_tab) ====================
    // [life] A44: entries added to the end of the page's own right-click menu (the defaults stay).
    void p1_extend_context_menu(WinTab* src, ICoreWebView2ContextMenuRequestedEventArgs* args) {
        if (!src || !args || src->goudp_view || !env) return;  // goudp:// apps keep the plain menu
        ComPtr<ICoreWebView2ContextMenuTarget> target;
        if (FAILED(args->get_ContextMenuTarget(&target)) || !target) return;
        COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND kind = COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE;
        target->get_Kind(&kind);
        BOOL has_link = FALSE, editable = FALSE;
        target->get_HasLinkUri(&has_link);
        target->get_IsEditable(&editable);
        std::string link_uri;
        if (has_link) {
            LPWSTR lu = nullptr;
            if (SUCCEEDED(target->get_LinkUri(&lu)) && lu) {
                const std::string s = to_utf8(lu);
                if (s.size() <= 4096 && is_web_uri(s)) link_uri = s;
            }
            CoTaskMemFree(lu);
        }
        const bool selection = kind == COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_SELECTED_TEXT;
        const bool bare = !has_link && !editable && !selection && kind == COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE;
        if (link_uri.empty() && !selection && !bare) return;
        ComPtr<ICoreWebView2Environment9> e9;
        ComPtr<ICoreWebView2ContextMenuItemCollection> items;
        if (FAILED(env.As(&e9)) || !e9 || FAILED(args->get_MenuItems(&items)) || !items) return;
        const int src_id = src->id;
        std::shared_ptr<bool> ta = src->alive, ia = alive;
        auto add_item = [&](const std::wstring& label, std::function<void(WinTab*)> fn) {
            ComPtr<ICoreWebView2ContextMenuItem> item;
            if (FAILED(e9->CreateContextMenuItem(label.c_str(), nullptr, COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND, &item)) || !item) return;
            EventRegistrationToken tk{};
            item->add_CustomItemSelected(Callback<ICoreWebView2CustomItemSelectedEventHandler>(
                [this, src_id, ta, ia, fn](ICoreWebView2ContextMenuItem*, IUnknown*) -> HRESULT {
                    if (!*ia || !*ta) return S_OK;
                    post_ui([this, src_id, ta, ia, fn]() {  // out of the menu's own callback
                        if (!*ia || !*ta) return;
                        if (WinTab* x = find_tab_id(src_id)) fn(x);
                    });
                    return S_OK;
                }).Get(), &tk);
            UINT count = 0;
            items->get_Count(&count);
            items->InsertValueAtIndex(count, item.Get());
        };
        ComPtr<ICoreWebView2ContextMenuItem> sep;
        if (SUCCEEDED(e9->CreateContextMenuItem(L"", nullptr, COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR, &sep)) && sep) {
            UINT count = 0;
            items->get_Count(&count);
            items->InsertValueAtIndex(count, sep.Get());
        }
        if (!link_uri.empty()) {
            add_item(L"Open Link in New Tab", [this, link_uri](WinTab* x) {
                const ui_life::TabMode m = ui_life::inherited_tab_mode(x->isolated, x->tor, config.tor_whole_browser);
                if (!is_web_uri(link_uri)) return;
                open_tab(link_uri, false, m.isolated, m.tor);
                set_toast("Link opened in a new tab.");
            });
            add_item(L"Open Link in Isolated Tab", [this, link_uri](WinTab* x) {
                const ui_life::TabMode m = ui_life::inherited_tab_mode(x->isolated, x->tor, config.tor_whole_browser);
                if (!is_web_uri(link_uri)) return;
                open_tab(link_uri, false, true, m.tor);
                set_toast("Link opened in an isolated tab.");
            });
        }
        if (selection) {
            // A copy of the selection, asked for without waiting, in case the page clears it before the entry is used.
            auto pre = std::make_shared<std::string>();
            p1_eval_text(src, ui_fix4::selection_js(), [pre](WinTab*, bool has, std::string text) { if (has) *pre = ui_life::clean_selection(text); });
            add_item(to_wide(ui_fix4::search_selection_generic_label(config.search_engine)), [this, pre](WinTab* x) {
                // [fix4] 1: the selection is read now; the new tab takes the mode of the source tab.
                p1_eval_text(x, ui_fix4::selection_js(), [this, pre](WinTab* st, bool has, std::string text) {
                    const std::string q = ui_fix4::pick_search_phrase(has, text, *pre);
                    if (q.empty()) return;
                    const ui_life::TabMode mm = ui_life::inherited_tab_mode(st->isolated, st->tor, config.tor_whole_browser);
                    open_tab(config.search_url_for(url_encode(q)), true, mm.isolated, mm.tor);
                });
            });
        }
        if (bare) {
            add_item(L"View Page Source", [this](WinTab* x) { select_tab(x); run_action("view_source"); });
            add_item(L"Page Info", [this](WinTab* x) { select_tab(x); run_action("page_info"); });
        }
    }

    // Web pages: camera, microphone, location and notifications follow the stored site choice. Block denies, Allow allows; "ask"
    // leaves the decision to WebView2's own permission prompt (the nearest native feature to Linux's question bar). goudp://
    // apps and built-in pages are left alone; Tor tabs, empty hosts and private-mode needs deny. An isolated tab asks every
    // time and remembers nothing on this side.
    void p1_on_permission(int tab_id, ICoreWebView2PermissionRequestedEventArgs* args) {
        if (!args) return;
        LPWSTR uri_w = nullptr;
        args->get_Uri(&uri_w);
        const std::string uri = uri_w ? to_utf8(uri_w) : std::string();
        CoTaskMemFree(uri_w);
        if (!is_web_uri(uri)) return;
        COREWEBVIEW2_PERMISSION_KIND pk = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
        args->get_PermissionKind(&pk);
        std::string kind;
        switch (pk) {
            case COREWEBVIEW2_PERMISSION_KIND_MICROPHONE: kind = "microphone"; break;
            case COREWEBVIEW2_PERMISSION_KIND_CAMERA: kind = "camera"; break;
            case COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION: kind = "location"; break;
            case COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS: kind = "notifications"; break;
            default: return;  // other kinds keep WebView2's default
        }
        WinTab* tab = find_tab_id(tab_id);
        if (tab && tab->goudp_view) return;
        const std::string host = SitePrefs::host_of(uri);
        const bool tor = tab && (tab->tor || config.tor_whole_browser);
        if (!tab || tor || host.empty()) { args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY); return; }
        if (tab->isolated) return;  // asks every time (WebView2's prompt)
        const Perm p = g_site_prefs.permission(host, kind);
        if (p == Perm::Block) args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
        else if (p == Perm::Allow) args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
    }

    // Events of one tab's view that belong to this part. Called from setup_tab for every view except a goudp:// app's.
    void p1_setup_tab_events(WinTab* t, ICoreWebView2Controller* ctrl) {
        const int id = t->id;
        std::shared_ptr<bool> ta = t->alive;
        EventRegistrationToken token{};
        ComPtr<ICoreWebView2_11> w11;
        if (SUCCEEDED(t->webview.As(&w11)) && w11)
            w11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(
                [this, id, ta](ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* args) -> HRESULT {
                    if (*ta) if (WinTab* x = find_tab_id(id)) p1_extend_context_menu(x, args);
                    return S_OK;
                }).Get(), &token);
        t->webview->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [this, id, ta](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                if (*ta) p1_on_permission(id, args);
                return S_OK;
            }).Get(), &token);
        // [keys] A31: the address of the hovered link, only for the visible tab
        ComPtr<ICoreWebView2_12> w12;
        if (SUCCEEDED(t->webview.As(&w12)) && w12)
            w12->add_StatusBarTextChanged(Callback<ICoreWebView2StatusBarTextChangedEventHandler>(
                [this, id, ta](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                    if (!*ta) return S_OK;
                    WinTab* x = find_tab_id(id);
                    if (!x || x != cur) return S_OK;
                    ComPtr<ICoreWebView2_12> v;
                    LPWSTR text = nullptr;
                    std::string link;
                    if (sender && SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&v))) && v && SUCCEEDED(v->get_StatusBarText(&text)) && text) link = to_utf8(text);
                    CoTaskMemFree(text);
                    p1_link_set(link);
                    return S_OK;
                }).Get(), &token);
        // [keys] B60: the zoom chip follows the zoom of the shown tab (also Ctrl + wheel, which WebView2 handles itself)
        ctrl->add_ZoomFactorChanged(Callback<ICoreWebView2ZoomFactorChangedEventHandler>(
            [this, id, ta](ICoreWebView2Controller*, IUnknown*) -> HRESULT {
                if (*ta) if (WinTab* x = find_tab_id(id)) if (x == cur) p1_zoom_update();
                return S_OK;
            }).Get(), &token);
    }

    // ==================== LINKS AND TEXT DROPPED ON THE STRIP (A96) ====================
    void p1_register_drop_target() {
        if (!tabbar || p1_drop_target) return;
        std::shared_ptr<bool> ia = alive;
        p1_drop_target = new P1DropTarget([this, ia](POINT screen, const std::string& data) {
            if (!*ia || !tabbar) return;
            ScreenToClient(tabbar, &screen);
            tab_drop_external(screen, data);
        });
        OleInitialize(nullptr);  // drag and drop needs OLE (a no-op when the thread is already set up)
        if (FAILED(RegisterDragDrop(tabbar, p1_drop_target))) { p1_drop_target->Release(); p1_drop_target = nullptr; }
    }
    void p1_revoke_drop_target() {
        if (tabbar && p1_drop_target) RevokeDragDrop(tabbar);
        if (p1_drop_target) { p1_drop_target->Release(); p1_drop_target = nullptr; }
    }

    // ==================== START-UP ====================
    // Replaces the first-tab logic of init_webview: reopen last tabs (selected tab, unloaded others, groups), start-up page,
    // first run, and the AI choice once per options revision.
    void p1_open_startup_tabs() {
        closed_tabs_load(UserConfig::data_root_dir(), config);
        site_prefs_load(UserConfig::data_root_dir());
        g_filter_loaded = [this](bool, const std::string& message) { if (!message.empty()) set_toast(message); };
        filter_list_reload(config);
        const bool first_run = !config.beta.prompted;
        if (!config.restore_tabs) {  // [fix] item 9: with "reopen my tabs" off, no saved tab groups are left behind
            std::error_code gec;
            std::filesystem::remove(std::filesystem::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
        }
        const std::vector<port::SavedTab> saved = initial_url.empty() ? port::load_open_session(config, UserConfig::data_root_dir())
                                                                       : std::vector<port::SavedTab>{};
        std::vector<std::string> reopen;
        for (const auto& st : saved) reopen.push_back(st.url);
        if (!initial_url.empty()) {
            open_tab(initial_url, true);
        } else if (!reopen.empty()) {  // Settings -> Reopen last tabs; pinned ones come first and are pinned again
            life_lazy_open_ = true;  // [life] A76: the first tab loads, the others start unloaded and load when first selected
            std::vector<uint64_t> restored_ids;  // [tabs] A55: tab groups come back by position
            // [fix3] 4: the tab that was selected at exit comes back selected (default: the first). Only that tab loads; while the
            // others are opened, none of them counts as "the shown one" (g_restore_defer_shown), so the first does not load either.
            const size_t want_sel = fix3::read_selected(port::open_tabs_path(UserConfig::data_root_dir()), reopen.size()).value_or(0);
            g_restore_defer_shown = want_sel != 0;
            WinTab* sel_tab = nullptr;
            for (size_t i = 0; i < saved.size(); ++i) {
                WinTab* nt = open_tab(saved[i].url, i == want_sel);
                if (i == want_sel) sel_tab = nt;
                if (nt && saved[i].pinned) set_tab_pinned(nt, true, false);
                restored_ids.push_back(nt ? static_cast<uint64_t>(nt->id) : 0);
            }
            g_restore_defer_shown = false;
            if (sel_tab && sel_tab != cur && p1_alive(sel_tab)) select_tab(sel_tab);
            life_lazy_open_ = false;
            tab_groups_load(restored_ids);
        } else if (!first_run) {
            // Settings -> General "Open this page at start-up" replaces the home page (reopened tabs still win above).
            open_tab(!config.startup_url.empty() && UserConfig::valid_startup_url(config.startup_url) ? config.startup_url
                     : config.homepage.empty() ? "horeyeus://home/" : config.homepage, true);
        }
        // At most ONE tab opens by itself next to the tabs the user asked for. First run (fresh install, or first launch after
        // updating from a build without reskins): only the onboarding page. Later runs: the AI choice, once per options revision,
        // never blocks the first tab, and not when one of the opened tabs is already the AI page.
        if (first_run) {
            open_tab("horeyeus://reskins/", initial_url.empty());
        } else if (fix3::ai_autoopen_due(ai::needs_onboarding(config.ai_onboarded_version), config.ai_autoopen_shown, ai::kOnboardingRevision) &&
                   !port::opens_page(reopen, "horeyeus://ai")) {
            open_tab("horeyeus://ai/", false);
            // [fix3] 8: it opens by itself once per options revision (the page still shows its choices whenever it is opened, because
            // it reads ai_onboarded_version, which stays as it is until the user answers).
            config.ai_autoopen_shown = ai::onboarding_done_value();
            config.save();
        }
    }
    // Once the first tabs exist: crash recovery and the timers.
    void p1_after_start() {
        // [life] B92: offer the tabs of a crashed window, write this window's lock, and keep it in step with the open tabs.
        life_recovery_start();
        SetTimer(hwnd, kP1RecoveryTimer, 20000, nullptr);
        SetTimer(hwnd, kP1AutosaveTimer, 60000, nullptr);  // [data] A59
        SetTimer(hwnd, kP1SaverTimer, 60000, nullptr);     // memory saver
    }
    void p1_on_destroy() {
        KillTimer(hwnd, kP1RecoveryTimer);
        KillTimer(hwnd, kP1AutosaveTimer);
        KillTimer(hwnd, kP1SaverTimer);
        p1_revoke_drop_target();
        life_recovery_end();
    }

#include "port_win_part1_stubs.inc"  // PART 0 / PART 2 STUBS: delete this line when parts 0 and 2 are merged
