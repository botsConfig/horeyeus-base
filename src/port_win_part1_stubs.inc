    // ==================== PART 0 STUBS (Impl members) ====================
    // TEMPORARY. Part 0 of the Windows port defines these (Linux: memory_saver_* and tab_extra in browser_ui.cpp). They are here only
    // so that this branch type-checks and works alone; the merger deletes this file and its #include (inside Impl, next to
    // port_win_part1.inc) once part 0 is merged. If part 0 uses other signatures, adapt the calls in port_win_part1.inc.
    std::map<int, TabExtra> p0_extras;  // keyed by WinTab::id
    TabExtra& tab_extra(const WinTab* t) { return p0_extras[t->id]; }

    // Show an unloaded tab's page again (Linux: restore_session_state; here a plain load of the address the tab remembers).
    void memory_saver_wake(WinTab* t) {
        if (!t) return;
        TabExtra& ex = tab_extra(t);
        if (!ex.sleeping) return;
        ex.sleeping = false;
        ex.last_active = memory_saver_now();
        navigate_tab(t, t->url);
    }
    // Free the page of a background tab: the view shows about:blank, t->url and t->title stay for the strip and for sessions.
    void memory_saver_put_to_sleep(WinTab* t) {
        if (!t || !t->webview) return;
        TabExtra& ex = tab_extra(t);
        if (ex.sleeping) return;
        ex.sleeping = true;
        t->webview->Navigate(L"about:blank");
    }
    // The address a session file holds for a tab: an unloaded or never loaded tab keeps its pending address.
    std::string life_session_address(const WinTab* t) {
        if (!t) return std::string();
        const bool unloaded = tab_extra(t).lazy || tab_extra(t).sleeping;
        return ui_life::session_address(t->url, unloaded ? t->url : std::string(), unloaded, std::string());
    }

    // Per-site view settings (Linux: apply_site_view_settings in browser_ui.cpp, part 0): here only the per-site user agent.
    void apply_site_view_settings(WinTab* t, const std::string& uri, bool isolated, bool tor, const std::string& default_ua, bool /*allow_popups*/) {
        ComPtr<ICoreWebView2Settings> st;
        ComPtr<ICoreWebView2Settings2> s2;
        if (!t || !t->webview || FAILED(t->webview->get_Settings(&st)) || !st || FAILED(st.As(&s2)) || !s2) return;
        const std::string ua = (isolated || tor) ? std::string() : g_site_prefs.user_agent(SitePrefs::host_of(uri));
        s2->put_UserAgent(to_wide(ua.empty() ? default_ua : ua).c_str());
    }

    // ---------- part 2 stand-ins ----------
    void hover_card_arm(WinTab*) {}  // part 2: the tab hover card after 600 ms
    void hover_card_hide() {}
    // Move a tab to a strip slot (Linux: tab_move_to_index, part 2).
    void tab_move_to_index(WinTab* t, size_t index, bool /*animate*/) {
        const int from = tab_index(t);
        if (from < 0 || index >= tabs.size()) return;
        move_tab(static_cast<size_t>(from), index);
    }
    // Tab groups return after a restart, matched by tab position (Linux: tab_groups_load / tab_groups_save, part 2).
    void tab_groups_load(const std::vector<uint64_t>& /*new_tab_ids_in_session_order*/) {}
    // "Add to new group..." (Linux: a popover asking for the name, part 2). Stand-in: a group named "Group".
    void tab_group_new(WinTab* t) {
        if (!p1_alive(t) || t->pinned) return;
        tab_group_assign(t, tab_groups_.create("Group"));
    }
