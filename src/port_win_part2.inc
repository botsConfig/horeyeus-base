// Windows port of the Linux 2.7.0 browser_ui.cpp changes, part 02 (tabs, keys, suggestions, data, life, save, gaps, fix).
// This file is #included INSIDE `struct BrowserApp::Impl` in browser_ui_windows.cpp: it holds member functions and data
// members only (no namespace, no includes). Names that exist on Linux keep their Linux name (tab_groups_save,
// show_status_toast_action, undo_bookmark_removal, sugg_paste_and_go ...); everything new that Linux keeps as a local helper
// of browser_ui.cpp is written natively here with a p2_ prefix.
//
// Used from other parts (defined by the part that owns them, see the report): g_closed_tabs, closed_tabs_save(),
// closed_tab_storable(), g_site_prefs, site_prefs_save(), g_sugg, tab_groups_ (TabGroups), tab_groups_refresh(),
// life_recovery_end().

// ==================== SMALL HELPERS ====================
static constexpr UINT_PTR kHoverCardTimer = 5;  // on the tab bar: the hover card opens kHoverCardDelayMs after the pointer rests

static bool p2_is_web_url(const std::string& u) { return u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0; }

// Tor and isolated tabs, and everything while the whole browser is in Tor mode.
bool p2_private_tab(const WinTab* t) const { return !t || t->isolated || t->tor || config.tor_whole_browser; }

// Runs `js` in `view`; done(ok, json) gets the JSON text the page returned ("" when the script failed). Guarded by the app's
// liveness flag: nothing is called after the window is gone.
void p2_eval(ICoreWebView2* view, const std::string& js, std::function<void(bool, std::string)> done) {
    if (!view) { if (done) done(false, std::string()); return; }
    std::shared_ptr<bool> ia = alive;
    const HRESULT hr = view->ExecuteScript(
        to_wide(js).c_str(),
        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this, ia, done](HRESULT res, LPCWSTR json) -> HRESULT {
                if (!*ia) return S_OK;
                const bool ok = SUCCEEDED(res) && json != nullptr;
                if (done) done(ok, ok ? to_utf8(json) : std::string());
                return S_OK;
            }).Get());
    if (FAILED(hr) && done) done(false, std::string());
}

// Like p2_eval, with the value as text: has is false for null / undefined / an error; a JSON string is unquoted.
void p2_eval_text(ICoreWebView2* view, const std::string& js, std::function<void(bool, std::string)> done) {
    p2_eval(view, js, [done](bool ok, std::string json) {
        if (!done) return;
        if (!ok || json.empty() || json == "null") { done(false, std::string()); return; }
        passkeys::Json v;
        if (passkeys::json_parse(json, v) && v.is_string()) { done(true, v.string); return; }
        done(true, json);
    });
}

// ==================== POP-UP CARDS (hover card, toast with action) ====================
// Two small owner-drawn top-level windows with the look of the other popups (panel colour, border, menu fonts). They never
// take the focus (WS_EX_NOACTIVATE) and belong to the main window, so they go away with it.
struct P2Popup {
    Impl* app = nullptr;
    int kind = 0;  // 0 hover card, 1 toast with an action button, 2 tab group name box
    std::wstring line1, line2, button;
    RECT button_rc{0, 0, 0, 0};
    HWND edit = nullptr;           // kind 2: the name field
    WNDPROC old_edit_proc = nullptr;
    int tab_id = 0;                // kind 2: the tab that gets the new group
    HBRUSH brush = nullptr;        // kind 2: background of the field
};
static constexpr UINT kP2MsgNameDone = WM_APP + 41;  // wParam 1 = commit, 0 = cancel (posted by the name field)
HWND p2_hover_wnd = nullptr;
HWND p2_toast_wnd = nullptr;
HWND p2_name_wnd = nullptr;
P2Popup p2_hover_data;
P2Popup p2_toast_data;
P2Popup p2_name_data;
std::function<void()> p2_toast_action;
int p2_hover_tab_id = 0;

static LRESULT CALLBACK p2_popup_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto* d = reinterpret_cast<P2Popup*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!d || !d->app) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE:
            if (d->kind == 2) break;  // the name box takes the focus
            return MA_NOACTIVATE;
        case kP2MsgNameDone: d->app->p2_name_finish(wp != 0); return 0;
        case WM_CTLCOLOREDIT:
            if (d->kind == 2 && d->brush) {
                SetTextColor(reinterpret_cast<HDC>(wp), d->app->col.fg);
                SetBkColor(reinterpret_cast<HDC>(wp), d->app->col.card);
                return reinterpret_cast<LRESULT>(d->brush);
            }
            break;
        case WM_NCHITTEST:
            if (d->kind == 0) return HTTRANSPARENT;  // the hover card never takes the mouse from the tab strip
            break;
        case WM_PAINT: d->app->p2_popup_paint(h, *d); return 0;
        case WM_LBUTTONUP:
            if (d->kind == 1) d->app->p2_toast_click(lp);
            return 0;
        case WM_TIMER:
            if (wp == 1 && d->kind == 1) d->app->p2_toast_hide();
            return 0;
        default: break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void p2_register_popup_class() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSW wc{};
    wc.lpfnWndProc = p2_popup_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"HoreyeusP2Popup";
    RegisterClassW(&wc);
}

HWND p2_make_popup(P2Popup* data) {
    p2_register_popup_class();
    const DWORD ex = WS_EX_TOOLWINDOW | WS_EX_TOPMOST | (data->kind == 2 ? 0 : WS_EX_NOACTIVATE);
    return CreateWindowExW(ex, L"HoreyeusP2Popup", L"", WS_POPUP, 0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), data);
}

void p2_popup_paint(HWND h, const P2Popup& d) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(h, &ps);
    RECT rc{};
    GetClientRect(h, &rc);
    fill_rc(dc, rc, col.panel);
    round_box(dc, rc, menu_radius(px(36)), col.panel, col.border, 1, col.panel);
    const int pad = px(10);
    if (d.kind == 2) {
        // only the frame: the name field is a child window
    } else if (d.kind == 0) {
        const int lh = text_h + px(2);
        draw_text_rc(dc, d.line1, RECT{pad, pad, rc.right - pad, pad + lh}, col.fg, menu_font,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (!d.line2.empty())
            draw_text_rc(dc, d.line2, RECT{pad, pad + lh, rc.right - pad, pad + 2 * lh}, col.muted, menu_key_font,
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else {
        const RECT br = d.button_rc;
        draw_text_rc(dc, d.line1, RECT{pad, 0, br.left - pad, rc.bottom}, col.fg, menu_font,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        round_box(dc, br, ctl_radius(br.bottom - br.top), col.card, col.accent, 1, col.panel);
        draw_text_rc(dc, d.button, br, col.accent, menu_font, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    EndPaint(h, &ps);
}

// ---- hover card (A75, B51) ----
// Full title and the address (a built-in page only by its name, a local file as "Local file") under the tab after
// kHoverCardDelayMs. Not while a tab is dragged, and only with Windows animations on (otherwise the plain behaviour stays).
// The page picture of the Linux card is left out: this port has no tab thumbnail capture.
void hover_card_hide() {
    if (tabbar) KillTimer(tabbar, kHoverCardTimer);
    p2_hover_tab_id = 0;
    if (p2_hover_wnd && IsWindowVisible(p2_hover_wnd)) ShowWindow(p2_hover_wnd, SW_HIDE);
}

void hover_card_arm(WinTab* tab) {
    hover_card_hide();
    if (!tab || tab_index(tab) < 0 || !tabbar || !client_animations_on()) return;
    if (tab_drag.pressed || tab_drag.active) return;
    p2_hover_tab_id = tab->id;
    SetTimer(tabbar, kHoverCardTimer, static_cast<UINT>(uitabs::kHoverCardDelayMs), nullptr);
}

bool p2_hover_timer(UINT_PTR timer_id) {
    if (timer_id != kHoverCardTimer) return false;
    if (tabbar) KillTimer(tabbar, kHoverCardTimer);
    hover_card_show(find_tab_id(p2_hover_tab_id));
    return true;
}

// The tab's rectangle in tab bar coordinates; false until the strip is laid out.
bool p2_tab_rect(const WinTab* t, RECT& out) const {
    const int idx = tab_index(t);
    if (idx < 0 || !tabbar) return false;
    RECT rc{};
    GetClientRect(tabbar, &rc);
    const TabGeom g = tab_geom(rc.right, rc.bottom);
    if (static_cast<size_t>(idx) >= g.tabs.size()) return false;
    out = g.tabs[static_cast<size_t>(idx)];
    return true;
}

// The picture of the page on the Linux card is left out: this port has no tab thumbnail capture, so nothing arrives later.
void hover_card_thumb_ready(WinTab*) {}

void hover_card_show(WinTab* t) {
    RECT tr{};
    if (!t || !hwnd || tab_drag.pressed || tab_drag.active || tab_index(t) != hover_tab || !p2_tab_rect(t, tr)) return;
    const std::string title = !t->title.empty() ? t->title : t->url;
    std::string host = t->url.rfind("file://", 0) == 0 ? std::string("Local file") : uitabs::hover_host(t->url);
    if (t->url.rfind("file://", 0) != 0) {
        const std::string addr = ui_gaps::tab_address_line(t->url);  // [gaps] B51: the address, middle-cut; a built-in page only by name
        if (!addr.empty()) host = addr;
    }
    p2_hover_data.app = this;
    p2_hover_data.kind = 0;
    p2_hover_data.line1 = to_wide(uitabs::plain_line(title, 120));
    p2_hover_data.line2 = to_wide(host);
    if (!p2_hover_wnd) p2_hover_wnd = p2_make_popup(&p2_hover_data);
    if (!p2_hover_wnd) return;
    const int w = px(320), lh = text_h + px(2);
    const int h = px(20) + lh * (host.empty() ? 1 : 2);
    POINT at{tr.left, tr.bottom + px(4)};
    const chrome::Place place = tab_place();
    if (place == chrome::Place::Bottom) at = POINT{tr.left, tr.top - h - px(4)};
    else if (place == chrome::Place::Left) at = POINT{tr.right + px(4), tr.top};
    ClientToScreen(tabbar, &at);
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    at.x = std::max<LONG>(wr.left, std::min<LONG>(at.x, wr.right - w));
    SetWindowPos(p2_hover_wnd, HWND_TOPMOST, at.x, at.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    const int r = menu_radius(px(36));
    SetWindowRgn(p2_hover_wnd, r > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * r, 2 * r) : nullptr, TRUE);
    InvalidateRect(p2_hover_wnd, nullptr, FALSE);
}

// ---- toast with an action button (B94, B91) ----
// Linux puts a button into its toast bar; this port's toast is a plain label, so the action version is a small popup at the
// bottom of the window: text, one button, hides after duration_ms or on a click.
void p2_toast_hide() {
    p2_toast_action = nullptr;
    if (!p2_toast_wnd) return;
    KillTimer(p2_toast_wnd, 1);
    if (IsWindowVisible(p2_toast_wnd)) ShowWindow(p2_toast_wnd, SW_HIDE);
}

void p2_toast_click(LPARAM lp) {
    const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    const bool on_button = PtInRect(&p2_toast_data.button_rc, p) != FALSE;
    std::function<void()> fn = std::move(p2_toast_action);
    p2_toast_hide();
    if (on_button && fn) fn();
}

void show_status_toast_action(const std::string& msg, const std::string& action_label, std::function<void()> action, int duration_ms = 4000) {
    if (!hwnd || !action) { set_toast(msg); return; }
    p2_toast_hide();
    p2_toast_data.app = this;
    p2_toast_data.kind = 1;
    const std::wstring wm = to_wide(uitabs::plain_line(msg, 200)), wb = to_wide(action_label);
    if (!p2_toast_wnd) p2_toast_wnd = p2_make_popup(&p2_toast_data);
    if (!p2_toast_wnd) { set_toast(msg); return; }
    RECT mt{0, 0, 0, 0}, bt{0, 0, 0, 0};
    if (HDC dc = GetDC(hwnd)) {
        HGDIOBJ old = SelectObject(dc, menu_font);
        DrawTextW(dc, wm.c_str(), -1, &mt, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        DrawTextW(dc, wb.c_str(), -1, &bt, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(hwnd, dc);
    }
    RECT cr{};
    GetClientRect(hwnd, &cr);
    const int pad = px(10), btn_w = static_cast<int>(bt.right) + px(24), btn_h = text_h + px(10), h = btn_h + 2 * pad;
    const int w = std::max(px(220), std::min(static_cast<int>(mt.right) + btn_w + 3 * pad, static_cast<int>(cr.right) - px(32)));
    p2_toast_data.line1 = wm;
    p2_toast_data.button = wb;
    p2_toast_data.button_rc = RECT{w - pad - btn_w, pad, w - pad, pad + btn_h};
    p2_toast_action = std::move(action);
    POINT at{(cr.right - w) / 2, cr.bottom - h - px(40)};
    ClientToScreen(hwnd, &at);
    SetWindowPos(p2_toast_wnd, HWND_TOPMOST, at.x, at.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    const int r = menu_radius(px(36));
    SetWindowRgn(p2_toast_wnd, r > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * r, 2 * r) : nullptr, TRUE);
    SetTimer(p2_toast_wnd, 1, static_cast<UINT>(std::max(1, duration_ms)), nullptr);
    InvalidateRect(p2_toast_wnd, nullptr, FALSE);
}

// ==================== TAB SEARCH (A54) ====================
// Ctrl+Shift+E: the open tabs of this window, fuzzy-ranked (uitabs::rank_tabs). It is the command palette in a tab-only mode
// (same popup, edit, keys and row painting); the palette_refill hook sends it to tab_search_refill while the mode is on.
bool p2_tab_search_mode = false;
bool p2_tab_search_pending = false;  // set by toggle_tab_search, taken over by toggle_palette when the popup opens

bool tab_search_open() const { return p2_tab_search_mode && palette_visible(); }

void toggle_tab_search() {
    if (tab_search_open()) { close_tab_search(); return; }
    if (palette_visible()) close_palette(false);
    p2_tab_search_pending = true;
    toggle_palette();
    p2_tab_search_pending = false;
}

void close_tab_search(bool instant = false) {
    (void)instant;
    if (tab_search_open()) close_palette(true);
}

void tab_search_refill() {
    if (!palette_edit) return;
    wchar_t buf[512] = {};
    GetWindowTextW(palette_edit, buf, 511);
    const std::string query = to_utf8(buf);
    std::vector<uitabs::TabEntry> entries;
    for (const auto& t : tabs) entries.push_back(uitabs::TabEntry{!t->title.empty() ? t->title : t->url, t->url});
    const std::vector<size_t> order = uitabs::rank_tabs(query, entries);
    std::vector<PaletteRow> rows;
    int sel = 0;
    for (size_t pos = 0; pos < order.size(); ++pos) {
        const WinTab* t = tabs[order[pos]].get();
        if (query.empty() && t == cur) sel = static_cast<int>(pos);  // starts on the tab you are on
        PaletteRow r;
        r.kind = PaletteKind::Tab;
        r.tab_id = t->id;
        r.label = uitabs::plain_line(entries[order[pos]].title, 120);
        r.detail = t->url;
        rows.push_back(std::move(r));
    }
    palette_rows = std::move(rows);
    palette_sel = 0;
    palette_scroll = 0;
    palette_hover = -1;
    palette_hint_on = false;
    palette_place();
    palette_select(sel);
    if (palette_wnd) InvalidateRect(palette_wnd, nullptr, FALSE);
}

void tab_search_select(int index) { palette_select(index); }
void tab_search_run(size_t index) { palette_run(index, false); }

// ==================== TABS: ORDER, BOOKMARK TABS, WINDOWS ====================
// B72: middle click or Ctrl+click on a bookmark opens it in a tab behind the current one.
void open_bookmark_background(const std::string& url) { open_tab(normalize_url(url, config), false); }

// Moves `tab` to slot `target` in the strip (a drop never crosses the border of the pinned group). With `animate` the tabs
// whose slot changed slide into their new places (move_tab_animated).
void tab_move_to_index(WinTab* tab, size_t target, bool animate) {
    if (!tab) return;
    target = pin_clamped_slot(tab, target);
    const int from = tab_index(tab);
    if (from < 0 || target >= tabs.size() || static_cast<size_t>(from) == target) return;
    if (animate) move_tab_animated(static_cast<size_t>(from), target);
    else move_tab(static_cast<size_t>(from), target);
}

void p2_move_current_tab(bool right) {
    const int i = tab_index(cur);
    if (i < 0) return;
    if (right ? static_cast<size_t>(i) + 1 >= tabs.size() : i == 0) return;
    tab_move_to_index(cur, right ? static_cast<size_t>(i) + 1 : static_cast<size_t>(i) - 1, true);
}

// ==================== TAB GROUP NAME BOX (A55) ====================
// "Add to new group...": a small box under the tab with a name field. Return makes the group and puts the tab in it; Escape
// or a click elsewhere closes it without a group. The group itself is part 1's TabGroups model (tab_groups_, tab_group_assign).
static LRESULT CALLBACK p2_name_edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* d = reinterpret_cast<P2Popup*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!d) return DefWindowProcW(h, msg, wp, lp);
    HWND box = GetParent(h);
    if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        PostMessageW(box, kP2MsgNameDone, wp == VK_RETURN ? 1 : 0, 0);  // closed outside this procedure: the edit is destroyed with it
        return 0;
    }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;  // no beep
    if (msg == WM_KILLFOCUS) PostMessageW(box, kP2MsgNameDone, 0, 0);
    return CallWindowProcW(d->old_edit_proc, h, msg, wp, lp);
}

void p2_name_finish(bool commit) {
    if (!p2_name_wnd) return;
    std::string typed;
    if (commit && p2_name_data.edit) {
        wchar_t b[256] = {};
        GetWindowTextW(p2_name_data.edit, b, 255);
        typed = to_utf8(b);
    }
    const int tab_id = p2_name_data.tab_id;
    HWND w = p2_name_wnd;
    p2_name_wnd = nullptr;
    p2_name_data.edit = nullptr;
    if (p2_name_data.brush) { DeleteObject(p2_name_data.brush); p2_name_data.brush = nullptr; }
    DestroyWindow(w);
    if (hwnd) SetForegroundWindow(hwnd);
    if (!commit) return;
    WinTab* t = find_tab_id(tab_id);
    if (!t || t->pinned) return;
    const int g = tab_groups_.create(uitabs::clean_group_name(typed));
    if (g) tab_group_assign(t, g);
}

void tab_group_new(WinTab* tab) {
    RECT tr{};
    if (!tab || tab->pinned || !hwnd || !p2_tab_rect(tab, tr)) return;
    if (p2_name_wnd) p2_name_finish(false);
    p2_name_data = P2Popup();
    p2_name_data.app = this;
    p2_name_data.kind = 2;
    p2_name_data.tab_id = tab->id;
    p2_name_data.brush = CreateSolidBrush(col.card);
    p2_name_wnd = p2_make_popup(&p2_name_data);
    if (!p2_name_wnd) { if (p2_name_data.brush) DeleteObject(p2_name_data.brush); p2_name_data.brush = nullptr; return; }
    const int pad = px(8), w = px(260), eh = text_h + px(12), h = eh + 2 * pad;
    p2_name_data.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, pad, pad, w - 2 * pad, eh, p2_name_wnd,
                                        nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!p2_name_data.edit) { p2_name_finish(false); return; }
    SendMessageW(p2_name_data.edit, WM_SETFONT, reinterpret_cast<WPARAM>(menu_font), TRUE);
    SendMessageW(p2_name_data.edit, EM_LIMITTEXT, static_cast<WPARAM>(uitabs::kGroupNameChars), 0);
    SendMessageW(p2_name_data.edit, 0x1501 /* EM_SETCUEBANNER */, FALSE, reinterpret_cast<LPARAM>(L"Group name"));
    SetWindowLongPtrW(p2_name_data.edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&p2_name_data));
    p2_name_data.old_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(p2_name_data.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Impl::p2_name_edit_proc)));
    POINT at{tr.left, tr.bottom + px(4)};
    const chrome::Place place = tab_place();
    if (place == chrome::Place::Bottom) at = POINT{tr.left, tr.top - h - px(4)};
    else if (place == chrome::Place::Left) at = POINT{tr.right + px(4), tr.top};
    ClientToScreen(tabbar, &at);
    SetWindowPos(p2_name_wnd, HWND_TOPMOST, at.x, at.y, w, h, SWP_SHOWWINDOW);
    const int r = menu_radius(px(36));
    SetWindowRgn(p2_name_wnd, r > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * r, 2 * r) : nullptr, TRUE);
    SetForegroundWindow(p2_name_wnd);
    SetFocus(p2_name_data.edit);
}

// Reopen Closed Window: the last closed window's tabs come back in their old order (pinned ones pinned again).
void p2_reopen_window() {
    std::optional<std::vector<ClosedTab>> w = g_closed_tabs.pop_window();
    if (!w) { set_toast("No closed window to reopen."); return; }
    closed_tabs_save();
    bool first = true;
    std::vector<ClosedTab> sorted = *w;
    std::stable_sort(sorted.begin(), sorted.end(), [](const ClosedTab& a, const ClosedTab& b) { return a.index < b.index; });
    for (const auto& ct : sorted) {
        WinTab* t = open_tab(ct.url, first);
        if (t && ct.pinned) set_tab_pinned(t, true, false);
        first = false;
    }
    set_toast("REOPENED WINDOW: " + std::to_string(sorted.size()) + " tab(s)");
}

// ==================== TAB GROUPS SAVED WITH THE SESSION (A55) ====================
// Next to the saved session (same rules: only with "reopen my tabs" on, never in whole-browser Tor mode, never a private,
// Tor or Driftline tab), by position in the order the session is read back. Tab ids are WinTab::id.
void tab_groups_save() {
    const fs::path path = fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt";
    std::error_code ec;
    std::vector<uitabs::SessionTabInfo> strip;
    for (const auto& t : tabs)
        strip.push_back(uitabs::SessionTabInfo{static_cast<uint64_t>(t->id), t->pinned,
                                               !t->isolated && !t->tor && !t->goudp_view && port::reopenable_url(t->url)});
    const std::string text = tab_groups_.serialize_by_position(uitabs::session_order(strip));
    if (!config.restore_tabs || config.tor_whole_browser || text.find("\nt ") == std::string::npos) {
        fs::remove(path, ec);
        return;
    }
    platform::write_private_file(path, text);  // owner-only from creation, replaced atomically
}

void tab_groups_load(const std::vector<uint64_t>& new_tab_ids_in_session_order) {
    if (!config.restore_tabs || config.tor_whole_browser) return;
    std::ifstream in(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", std::ios::binary);
    if (!in) return;
    std::string text(65536, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(in.gcount()));
    tab_groups_ = TabGroups::parse_by_position(text, new_tab_ids_in_session_order);
    tab_groups_refresh();
}

// Start of the session restore: with "reopen my tabs" off no saved tab groups are left behind. Returns the position of the
// tab that was selected at exit (default 0), see p2_on_destroy.
size_t p2_restore_selected(size_t tab_count) {
    if (!config.restore_tabs) {
        std::error_code gec;
        fs::remove(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
    }
    return fix3::read_selected(port::open_tabs_path(UserConfig::data_root_dir()), tab_count).value_or(0);
}

// Clean exit (called from WM_DESTROY right after the session file is written): closed windows, selected tab, tab groups,
// recovery lock. Private tabs never reach any of these files.
void p2_on_destroy() {
    hover_card_hide();
    p2_toast_hide();
    {
        std::vector<ClosedTab> win;  // the tabs of this window can come back together (Reopen closed window)
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < tabs.size(); ++i) {
            const auto& t = tabs[i];
            if (closed_tab_storable(t->url, t->isolated, t->tor || config.tor_whole_browser))
                win.push_back(ClosedTab{t->url, t->title == "New Tab" ? std::string() : t->title, t->pinned, static_cast<int>(i), now});
        }
        if (!win.empty()) g_closed_tabs.push_window(std::move(win));
        closed_tabs_save();  // writes the list only while restore_tabs is on; otherwise removes the file at a clean exit
    }
    {
        std::vector<uitabs::SessionTabInfo> strip;  // [fix3] 4: the selected tab, as its position in the saved order
        for (const auto& t : tabs)
            strip.push_back(uitabs::SessionTabInfo{static_cast<uint64_t>(t->id), t->pinned,
                                                   !t->isolated && !t->tor && !t->goudp_view && port::reopenable_url(t->url)});
        if (cur)
            if (const auto at = fix3::selected_position(uitabs::session_order(strip), static_cast<uint64_t>(cur->id)))
                fix3::append_selected(port::open_tabs_path(UserConfig::data_root_dir()), *at);
    }
    tab_groups_save();     // [tabs] A55
    life_recovery_end();   // [life] B92: a clean exit leaves no lock and no addresses
}

// ==================== BOOKMARKS: UNDO, EQUIVALENT ADDRESSES, BAR MODES ====================
// B94: the "Undo" action of the bookmark-removed toast.
void undo_bookmark_removal() {
    if (!bookmarks.restore_last_removed()) {
        set_toast("NOTHING TO RESTORE");
        return;
    }
    bookmarks_changed();
    for (auto& t : tabs) if (t->internal_doc && t->url.rfind("horeyeus://bookmarks", 0) == 0) navigate_tab(t.get(), "horeyeus://bookmarks/");
    set_toast("BOOKMARK RESTORED");
}

// Removes the bookmark with this address and offers Undo in a toast.
void p2_remove_bookmark_with_undo(const std::string& url) {
    bookmarks.remove_page(url);
    forget_bookmark_icon(url);
    bookmarks_changed();
    if (cur && cur->url.rfind("horeyeus://bookmarks", 0) == 0) navigate_tab(cur, "horeyeus://bookmarks/");
    show_status_toast_action("REMOVED BOOKMARK: " + url, "Undo", [this]() { undo_bookmark_removal(); });
}

// always: shown everywhere; new_tab_only: only while the current tab shows the start page or an empty new tab; never: hidden.
bool p2_bmbar_wanted() const {
    const std::string mode = config.bookmarks_bar_mode_effective();
    if (mode == "always") return true;
    if (mode != "new_tab_only" || !cur) return false;
    const std::string& u = cur->url;
    return u.empty() || u == "about:blank" || u.rfind("horeyeus://home", 0) == 0 || u == config.new_tab_url();
}

// The bar follows the tab shown in "new tab only" mode: re-layout when it has to appear or disappear.
bool p2_bmbar_shown_last = false;
void p2_bmbar_follow() {
    if (!hwnd) return;
    const bool now = p2_bmbar_wanted();
    if (now == p2_bmbar_shown_last) return;
    p2_bmbar_shown_last = now;
    layout();
    bmbar_changed();
}

// ==================== KEYS: ADDRESS BAR, RELOAD, ACTIONS ====================
// B82: reload without the cache (Chrome DevTools protocol: Page.reload with ignoreCache). Built-in pages are rebuilt as usual.
void p2_hard_reload(WinTab* t) {
    if (!t || !t->webview) return;
    if (!is_web(t)) { reload_tab(t); return; }
    t->webview->CallDevToolsProtocolMethod(L"Page.reload", L"{\"ignoreCache\":true}", nullptr);
}

// Reload button: Shift+click skips the cache.
void p2_reload_clicked() {
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) p2_hard_reload(cur);
    else reload_tab(cur);
}

void p2_focus_page() {
    if (cur && cur->controller) cur->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

// Keys and messages of the address edit, before its own handling. true = used up.
// B40 / B41: Ctrl+Enter completes "word" to https://www.word.com; Alt+Enter opens the typed address or search in a new
// foreground tab. A35: Ctrl+Shift+V and the edit's context menu entry "Paste and go".
bool p2_edit_hook(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (msg == WM_CHAR && wp == 0x0A) return true;  // Ctrl+Enter makes a line feed: no beep
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wp == VK_RETURN && ctrl != alt) {
        wchar_t b[2048] = {};
        GetWindowTextW(h, b, 2047);
        std::string text = to_utf8(b);
        hide_suggestions();
        if (ctrl) {
            const std::string done = complete_dotcom(text);
            if (!done.empty()) text = done;
            navigate_typed(text);
        } else if (!text.empty()) {
            open_tab(config.new_tab_url(), true);  // the new tab is the current one when it loads the text
            navigate_typed(text);
        }
        p2_focus_page();
        return true;
    }
    if (msg == WM_KEYDOWN && wp == 'V' && ctrl && shift && !alt) { sugg_paste_and_go(); return true; }
    if (msg == WM_CONTEXTMENU) {
        POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (at.x == -1 && at.y == -1) {  // from the keyboard: under the edit
            RECT r{};
            GetWindowRect(h, &r);
            at = POINT{r.left, r.bottom};
        }
        DWORD s = 0, e = 0;
        SendMessageW(h, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
        const bool has_sel = s != e;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (has_sel ? 0 : MF_GRAYED), 1, L"Cu&t");
        AppendMenuW(m, MF_STRING | (has_sel ? 0 : MF_GRAYED), 2, L"&Copy");
        AppendMenuW(m, MF_STRING, 3, L"&Paste");
        AppendMenuW(m, MF_STRING, 4, L"Paste and &go");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 5, L"Select &all");
        const int pick = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, at.x, at.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (pick == 1) SendMessageW(h, WM_CUT, 0, 0);
        else if (pick == 2) SendMessageW(h, WM_COPY, 0, 0);
        else if (pick == 3) SendMessageW(h, WM_PASTE, 0, 0);
        else if (pick == 4) sugg_paste_and_go();
        else if (pick == 5) SendMessageW(h, EM_SETSEL, 0, -1);
        return true;
    }
    return false;
}

// Actions of the keyboard / palette dispatcher that this part adds. true = handled here.
bool p2_run_action(const std::string& id) {
    if (id == "tab_search") { toggle_tab_search(); return true; }
    if (id == "new_window") {
        // Another window with one home tab, started the way a torn-off tab is (a new process).
        if (!spawn_window(config.homepage.empty() ? std::string("horeyeus://home/") : config.homepage)) set_toast("Could not open a new window.");
        return true;
    }
    if (id == "reopen_window") { p2_reopen_window(); return true; }
    if (id == "move_tab_right" || id == "move_tab_left") { p2_move_current_tab(id == "move_tab_right"); return true; }
    if (id == "close_window" || id == "quit_app") {  // B42 / fix5 3: like the close button
        if (hwnd) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return true;
    }
    if (id == "hard_reload") { p2_hard_reload(cur); return true; }
    if (id == "clear_data") {
        for (auto& t : tabs) if (t->url.rfind("horeyeus://clear-data", 0) == 0) { select_tab(t.get()); return true; }
        open_tab("horeyeus://clear-data/", true);
        return true;
    }
    if (id == "save_offline") { p2_save_offline(); return true; }
    if (id == "hide_element") {
        if (!is_web(cur) || p2_private_tab(cur)) { set_toast("Hiding elements works on normal web pages (not private or Tor tabs)."); return true; }
        p3_start_element_picker();  // defined in part 3: arms the hide-element: message for two minutes, runs element_picker_js()
        return true;
    }
    if (id == "copy_text_link") {
        if (!is_web(cur)) return true;
        p2_eval_text(cur->webview.Get(), text_fragment_url_js(), [this](bool has, std::string url) {
            if (has && p2_is_web_url(url) && url.size() < 8192) { copy_text_win32(hwnd, url); set_toast("Link to the selected text copied"); }
            else set_toast("Select some text on the page first.");
        });
        return true;
    }
    if (id == "print_selection") {
        auto print_page = [this]() { if (wv()) wv()->ExecuteScript(L"window.print()", nullptr); };
        if (!is_web(cur)) { print_page(); return true; }
        p2_eval(cur->webview.Get(), print_selection_js(), [print_page](bool ok, std::string json) { if (!(ok && json == "true")) print_page(); });
        return true;
    }
    if (id == "copy_markdown") {
        if (!is_web(cur)) return true;
        p2_eval_text(cur->webview.Get(), page_to_markdown_js(), [this](bool has, std::string md) {
            if (has && !md.empty() && md.size() < 8 * 1024 * 1024) { copy_text_win32(hwnd, md); set_toast("Page copied as Markdown"); }
            else set_toast("No article found on this page to copy.");
        });
        return true;
    }
    if (id == "add_search_keyword") { p2_add_search_keyword(); return true; }
    if (id == "fill_address") {
        // Only on request, only on a web page, only with address autofill on and a saved address.
        if (!is_web(cur) || !config.autofill_enabled || config.autofill_profile.empty()) return true;
        p2_eval_text(cur->webview.Get(), autofill_fill_js(config.autofill_profile), [this](bool has, std::string n) {
            set_toast(has && n != "0" ? "Filled " + n + (n == "1" ? " field" : " fields") + " from your address"
                                      : std::string("No address fields found on this page."));
        });
        return true;
    }
    return false;
}

// ==================== SAVE FOR OFFLINE READING (fix3 5a) ====================
// Linux saves the page as MHTML through WebKit. WebView2 has no such call; the nearest is the DevTools protocol command
// Page.captureSnapshot with format mhtml, written to the same reading_offline folder.
static void p2_delete_offline_copy(const std::string& dir, const std::string& path) {
    if (path.empty() || dir.empty()) return;
    std::error_code ec;
    const fs::path p = UserConfig::path_from_utf8(path).lexically_normal();
    if (p.parent_path() != UserConfig::path_from_utf8(dir).lexically_normal() || p.extension() != ".mhtml") return;
    if (fs::is_regular_file(fs::symlink_status(p, ec)) && !ec) fs::remove(p, ec);
}

void p2_save_offline() {
    if (!cur || !cur->webview || p2_private_tab(cur) || cur->goudp_view || !p2_is_web_url(cur->url)) {
        set_toast("Offline copies work for normal web pages (not private or Tor tabs).");
        return;
    }
    if (cur->internal_doc || cur->pending_internal_doc) {
        set_toast("This page did not load, so there is nothing to save for offline reading.");
        return;
    }
    const std::string url = cur->url;
    if (url.size() > ReadingList::kMaxUrl) return;
    const fs::path dir = fs::path(UserConfig::path_from_utf8(bookmarks.storage_dir())) / "reading_offline";
    bool listed = false;
    for (const auto& it : reading.items()) if (it.url == url) { listed = true; break; }
    if (!listed) {
        const auto r = reading.add(url, cur->title);
        for (const std::string& gone : reading.take_evicted_offline_paths()) p2_delete_offline_copy(UserConfig::path_to_utf8(dir), gone);
        if (r != ReadingList::AddResult::Added) {
            set_toast(r == ReadingList::AddResult::Full ? "Reading list is full (500)." : "This page cannot go on the reading list.");
            return;
        }
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) { set_toast("The offline folder could not be created."); return; }
    const fs::path file = offline_file_for(dir, url);
    std::shared_ptr<bool> ia = alive, ta = cur->alive;
    WinTab* t = cur;
    const HRESULT hr = t->webview->CallDevToolsProtocolMethod(
        L"Page.captureSnapshot", L"{\"format\":\"mhtml\"}",
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [this, ia, ta, t, url, file](HRESULT res, LPCWSTR result_json) -> HRESULT {
                if (!*ia) return S_OK;
                (void)ta;
                (void)t;
                bool ok = false;
                if (SUCCEEDED(res) && result_json) {
                    passkeys::Json v;
                    if (passkeys::json_parse(to_utf8(result_json), v) && v.is_object()) {
                        if (const passkeys::Json* data = v.find("data")) {
                            if (data->is_string() && !data->string.empty()) {
                                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                                out << data->string;
                                out.close();
                                ok = static_cast<bool>(out);
                            }
                        }
                    }
                }
                if (ok && reading.set_offline_path(url, UserConfig::path_to_utf8(file))) set_toast("Saved for offline reading");
                else {
                    std::error_code e2;
                    fs::remove(file, e2);
                    set_toast("The offline copy could not be saved.");
                }
                return S_OK;
            }).Get());
    if (FAILED(hr)) set_toast("The offline copy could not be saved.");
}

// ==================== SEARCH KEYWORDS (A97, "add search keyword") ====================
// Short keyword for a search address: the name part of the host ("search.brave.com" -> "brave"), lower case, letters, digits
// and '-', at most 12, made unique among the existing keys.
static std::string p2_keyword_key_for_host(const std::string& host, const std::vector<SearchKeyword>& existing) {
    std::vector<std::string> labels;
    std::string part;
    for (char c : host) { if (c == '.') { labels.push_back(part); part.clear(); } else part.push_back(c); }
    labels.push_back(part);
    std::string base = labels.size() >= 2 ? labels[labels.size() - 2] : labels[0];
    if (labels.size() >= 3 && labels.back().size() == 2 && base.size() <= 3) base = labels[labels.size() - 3];
    std::string key;
    for (char c : base) {
        const char l = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '-') key.push_back(l);
    }
    if (key.size() > 12) key.resize(12);
    if (key.empty()) key = "site";
    auto taken = [&](const std::string& k) { for (const auto& e : existing) if (e.key == k) return true; return false; };
    std::string out = key;
    for (int n = 2; taken(out) && n < 100; ++n) out = key + std::to_string(n);
    return taken(out) ? std::string() : out;
}

void p2_add_search_keyword() {
    if (!is_web(cur)) return;
    const std::string page = cur->url;
    p2_eval_text(cur->webview.Get(), search_form_info_js(), [this, page](bool has, std::string json) {
        auto no = [this]() { set_toast("Click into a website's search box first, then try again."); };
        if (!has || json.size() > 8192 || !cur || cur->url != page) { no(); return; }
        passkeys::Json j;
        if (!passkeys::json_parse(json, j, 6) || !j.is_object()) { no(); return; }
        std::string action, method, field;
        std::vector<std::pair<std::string, std::string>> others;
        for (const auto& m : j.members) {
            if (m.first == "action" && m.second.is_string()) action = m.second.string;
            else if (m.first == "method" && m.second.is_string()) method = m.second.string;
            else if (m.first == "field" && m.second.is_string()) field = m.second.string;
            else if (m.first == "others" && m.second.type == passkeys::Json::Type::Array)
                for (const auto& pair : m.second.items)
                    if (pair.type == passkeys::Json::Type::Array && pair.items.size() == 2 && pair.items[0].is_string() &&
                        pair.items[1].is_string() && others.size() < 40)
                        others.emplace_back(pair.items[0].string, pair.items[1].string);
        }
        const auto kw = keyword_from_form(action, method, field, others);
        if (!kw) { set_toast("This search box cannot be added (it needs a plain GET search)."); return; }
        std::vector<SearchKeyword> list = parse_keywords(config.search_keywords);
        SearchKeyword add = *kw;
        add.key = p2_keyword_key_for_host(add.name, list);
        if (add.key.empty() || add.url_template.size() > 1800) { set_toast("Could not make a keyword for this site."); return; }
        show_status_toast_action("Add search keyword \"" + add.key + "\" for " + add.name + "? Then type \"" + add.key + " words\" in the address bar.",
                                 "Add", [this, add]() {
            std::vector<SearchKeyword> now = parse_keywords(config.search_keywords);
            for (const auto& e : now) if (e.key == add.key || e.url_template == add.url_template) { set_toast("That keyword already exists."); return; }
            now.push_back(add);
            const std::string text = serialize_keywords(now);
            if (text.size() > UserConfig::kMaxSearchKeywordsText) { set_toast("The keyword list is full."); return; }
            config.search_keywords = text;
            config.save();
            set_toast("Search keyword \"" + add.key + "\" added (rename it in Settings > Search)");
        }, 12000);
    });
}

// ==================== ADDRESS BAR SUGGESTIONS ====================
// Typed text of the address edit: without a selected inline completion (the selection that runs to the end).
std::string p2_sugg_typed_text() {
    if (!url_edit) return std::string();
    wchar_t b[2048] = {};
    GetWindowTextW(url_edit, b, 2047);
    std::wstring w = b;
    DWORD s = 0, e = 0;
    SendMessageW(url_edit, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
    if (s < e && e >= w.size() && s <= w.size()) w.resize(s);
    return to_utf8(w);
}

static std::string p2_utf8_prefix_chars(const std::string& s, size_t chars) {
    size_t n = 0, i = 0;
    for (; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (n == chars) break;
            ++n;
        }
    }
    return s.substr(0, i);
}

// Called first in update_suggestions (every change of the address edit). Remembers the text before each change and, for plain
// typing at the end, completes the host as a SELECTED suffix once the edit has settled (B93). true = this change is our own
// completion: nothing else to do. Never in a Tor or isolated tab, nor in whole-browser Tor mode.
bool p2_sugg_changed() {
    if (!url_edit) return false;
    if (g_sugg.setting) return true;
    wchar_t b[2048] = {};
    GetWindowTextW(url_edit, b, 2047);
    const std::string now = to_utf8(b);
    std::string prev = g_sugg.prev_text;
    // Typing over a selected completion: what counts as "before" is the typed part only.
    if (!g_sugg.completed_full.empty() && prev == g_sugg.completed_full) prev = p2_utf8_prefix_chars(prev, g_sugg.completed_typed_chars);
    g_sugg.prev_text = now;
    if (now != g_sugg.completed_full) g_sugg.completed_full.clear();
    if (GetFocus() != url_edit || !SendMessageW(url_edit, EM_GETMODIFY, 0, 0)) return false;
    if (!sugg_is_typing_append(prev, now)) return false;
    const unsigned long long gen = ++g_sugg.idle_gen;
    std::shared_ptr<bool> ia = alive;
    post_ui([this, ia, gen, prev, now]() {
        if (!*ia || gen != g_sugg.idle_gen || !url_edit || GetFocus() != url_edit || suggest_sel >= 0) return;
        wchar_t c[2048] = {};
        GetWindowTextW(url_edit, c, 2047);
        if (to_utf8(c) != now) return;  // the text moved on
        DWORD s = 0, e = 0;
        SendMessageW(url_edit, EM_GETSEL, reinterpret_cast<WPARAM>(&s), reinterpret_cast<LPARAM>(&e));
        const size_t wlen = to_wide(now).size();
        const bool has_sel = s != e, at_end = e == wlen;
        const bool priv = cur && (cur->tor || cur->isolated);
        const std::string tail = sugg_inline_tail(prev, now, priv, config.tor_whole_browser, at_end, has_sel, sugg_visit_counts(privacy.history()));
        if (tail.empty()) return;
        g_sugg.setting = true;
        SendMessageW(url_edit, EM_SETSEL, static_cast<WPARAM>(wlen), static_cast<LPARAM>(wlen));
        const std::wstring wtail = to_wide(tail);
        SendMessageW(url_edit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(wtail.c_str()));
        SendMessageW(url_edit, EM_SETSEL, static_cast<WPARAM>(wlen), static_cast<LPARAM>(-1));  // selected: typing on replaces it
        g_sugg.setting = false;
        g_sugg.prev_text = now + tail;
        g_sugg.completed_full = g_sugg.prev_text;
        g_sugg.completed_typed_chars = sugg_codepoints(now);
    });
    return false;
}

// Search keyword hint row ("Search Wikipedia for rust lang") first in the list; opening it expands the keyword.
void p2_add_keyword_hint(std::vector<Suggestion>& rows, const std::string& typed) {
    if (const auto hint = keyword_hint(parse_keywords(config.search_keywords), typed))
        rows.insert(rows.begin(), Suggestion{SuggestKind::Recommended, *hint, typed});
}

// Web suggestions are not asked for in private (Tor or isolated) tabs.
bool p2_web_suggest_ok(const std::string& typed) const {
    return should_query_web_suggest(typed, cur && (cur->tor || cur->isolated));
}

// B63: the open tab a "Switch to tab" row stands for: not the current tab, never a Tor or isolated one.
WinTab* sugg_switch_target(const std::string& url) {
    if (config.tor_whole_browser) return nullptr;
    for (const auto& t : tabs) {
        if (t.get() == cur || t->tor || t->isolated || t->url.empty()) continue;
        if (mark_open_tabs({url}, {t->url})[0]) return t.get();
    }
    return nullptr;
}

// Called when the suggestion rows change: marks the rows that stand for a page open in another tab.
void p2_mark_switch_rows(const std::vector<Suggestion>& rows) {
    std::vector<std::string> vals, open_urls;
    std::vector<bool> ok;
    for (const Suggestion& s : rows) {
        vals.push_back(s.value);
        ok.push_back((s.kind == SuggestKind::Page || s.kind == SuggestKind::Bookmark) && is_history_web_url(s.value));
    }
    if (!config.tor_whole_browser)
        for (const auto& t : tabs) if (t.get() != cur && !t->tor && !t->isolated && !t->url.empty()) open_urls.push_back(t->url);
    g_sugg.switch_rows = sugg_switch_rows(vals, ok, open_urls);
}

bool p2_row_is_switch(size_t i) const { return i < g_sugg.switch_rows.size() && g_sugg.switch_rows[i]; }

// A picked "Switch to tab" row activates that tab (the page is opened as usual when the tab is gone). true = handled.
bool p2_pick_switch(int index, const std::string& url) {
    if (index < 0 || !p2_row_is_switch(static_cast<size_t>(index))) return false;
    WinTab* t = sugg_switch_target(url);
    if (!t) return false;
    select_tab(t);
    return true;
}

// A35: "Paste and go": the clipboard text, cleaned (joined broken URL, first URL of a longer text), opened as if typed.
void sugg_paste_and_go() {
    std::string raw;
    if (OpenClipboard(hwnd)) {
        if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(data))) {
                raw = to_utf8(std::wstring(w));
                GlobalUnlock(data);
            }
        }
        CloseClipboard();
    }
    if (raw.size() > 20000) {
        size_t cut = 20000;
        while (cut > 0 && (static_cast<unsigned char>(raw[cut]) & 0xC0) == 0x80) --cut;
        raw.resize(cut);
    }
    const std::string clean = clean_pasted_input(raw);
    if (clean.empty()) { set_toast("Nothing to paste and go: the clipboard has no text."); return; }
    hide_suggestions();
    if (url_edit) SetWindowTextW(url_edit, to_wide(clean).c_str());
    navigate_typed(clean);
    p2_focus_page();
}

// B83: after ONE plain word went to the search engine, ask whether a machine of that name on the local network was meant.
// It only asks; nothing is opened until the button is pressed.
void sugg_offer_intranet(const std::string& raw_input, const std::string& url) {
    if (!cur || cur->tor || config.tor_whole_browser) return;
    const auto cand = sugg_intranet_offer(raw_input, url, config.search_url_for(url_encode(sugg_trim(raw_input))));
    if (!cand) return;
    g_sugg.intranet_bar_shown = true;
    // "router/" is the typed form of http://router/ (a bare http://router/ would be searched)
    show_status_toast_action("Did you mean " + *cand + " ?", "Open", [this, target = cand->substr(7)]() { navigate_typed(target); }, 12000);
}

// What the user typed: search keywords ("w rust lang") and bookmark keywords ("wiki rust") are expanded first, then the
// usual address and search rules (the former navigate_typed, now navigate_typed_inner) apply.
void navigate_typed(const std::string& raw_input) {
    if (g_sugg.intranet_bar_shown) { p2_toast_hide(); g_sugg.intranet_bar_shown = false; }  // B83: a new address ends the old question
    const std::optional<std::string> keyword_url = expand_keyword(parse_keywords(config.search_keywords), raw_input);
    // A97: a bookmark keyword counts only on an exact first-word match and after the search keywords.
    const std::optional<std::string> bookmark_url = keyword_url ? std::nullopt : bookmarks.expand_keyword(raw_input);
    const bool plain = !keyword_url && !bookmark_url;
    const std::string expanded = keyword_url ? *keyword_url : bookmark_url ? *bookmark_url : raw_input;
    const std::string url = normalize_url(expanded, config);
    if (plain) {  // B86: what was typed, for the error page's search link
        g_sugg.last_raw = raw_input.substr(0, 400);
        g_sugg.last_url = url;
        g_sugg.last_at = static_cast<long long>(std::time(nullptr));
    }
    navigate_typed_inner(expanded);
    if (plain) sugg_offer_intranet(raw_input, url);  // B83
}

// ==================== POP-UPS: "OPEN ALL IN TABS", PER-SITE CHOICE ====================
// B50: "Open all in tabs" on the bookmarks page calls window.open once per bookmark. Those become background tabs of this
// window (no pop-up windows, not subject to the pop-up setting); web and file addresses only, 50 per click. true = consumed.
bool p2_open_all_popup(const WinTab* opener, const std::string& want) {
    if (!opener || !ui_data::is_bookmarks_page_uri(opener->url)) return false;
    static ui_data::OpenAllBurst burst;
    if (ui_data::open_all_address_ok(want) && burst.allow(static_cast<int64_t>(GetTickCount64()))) open_tab(want, false);
    return true;  // no new window either way
}

// A site with its own pop-up choice (Site settings) wins over the global switch; isolated and Tor tabs never have one.
bool p2_popups_allowed(const WinTab* opener) const {
    bool ok = config.allow_popups;
    if (!opener || p2_private_tab(opener)) return ok;
    const std::string h = SitePrefs::host_of(opener->url);
    if (h.empty()) return ok;
    const Perm p = g_site_prefs.permission(h, "popups");
    if (p == Perm::Allow) ok = true;
    else if (p == Perm::Block) ok = false;
    return ok;
}

// ==================== DOWNLOADS: DESTINATION, LIVE NUMBERS, FINISH ====================
DownloadLiveMap p2_dl_live;
std::map<uint64_t, std::pair<ULONGLONG, uint64_t>> p2_dl_sample;  // id -> (tick, bytes) for the speed
ULONGLONG p2_dl_push_tick = 0;

// "Ask where to save each download": a save dialog started in the download folder with the suggested name.
bool p2_ask_download_path(fs::path& dest) {
    wchar_t file[MAX_PATH * 4] = {};
    const std::wstring name = dest.filename().wstring();
    const size_t cap = sizeof(file) / sizeof(file[0]);
    for (size_t i = 0; i < name.size() && i + 1 < cap; ++i) file[i] = name[i];
    const std::wstring dir = dest.parent_path().wstring();
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = file;
    ofn.nMaxFile = static_cast<DWORD>(cap);
    ofn.lpstrInitialDir = dir.c_str();
    ofn.lpstrTitle = L"Save download";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return false;
    dest = fs::path(std::wstring(file));
    return true;
}

// Why a download stopped, in the words of the Linux build (port::download_failure_reason).
static std::string p2_download_failure(ICoreWebView2DownloadOperation* o) {
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON why = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    if (o) o->get_InterruptReason(&why);
    if (why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_ACCESS_DENIED || why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_NO_SPACE)
        return "Disk full or no permission to write";
    if (why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED || why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_TIMEOUT ||
        why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_DISCONNECTED)
        return "Network problem";
    if (why == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED) return "Cancelled";
    return "Download failed";
}

// Running download: total size and a smoothed speed for the downloads page (pushed at most twice a second).
void p2_download_progress(uint64_t id, INT64 got, INT64 total) {
    DownloadLive& live = p2_dl_live[id];
    if (total > 0) live.total = static_cast<uint64_t>(total);
    else if (live.total == 0) {
        const DownloadItemInfo* d = find_download(id);
        if (d && d->progress > 0.01 && d->progress < 1.0) live.total = static_cast<uint64_t>(static_cast<double>(got) / d->progress);
    }
    const ULONGLONG now = GetTickCount64();
    auto& smp = p2_dl_sample[id];
    if (smp.first == 0) smp = {now, static_cast<uint64_t>(std::max<INT64>(0, got))};
    else if (now - smp.first >= 500) {
        const double inst = static_cast<double>(static_cast<uint64_t>(std::max<INT64>(0, got)) - smp.second) * 1000.0 / static_cast<double>(now - smp.first);
        live.speed = live.speed > 0 ? live.speed * 0.6 + inst * 0.4 : inst;
        smp = {now, static_cast<uint64_t>(std::max<INT64>(0, got))};
    }
    if (now - p2_dl_push_tick >= 500) { p2_dl_push_tick = now; p2_downloads_push(); }
}

void p2_downloads_push() {
    const std::string js = build_downloads_update_js(downloads, &p2_dl_live);
    for (auto& t : tabs)
        if (t->webview && t->internal_doc && t->url.rfind("horeyeus://downloads", 0) == 0) t->webview->ExecuteScript(to_wide(js).c_str(), nullptr);
}

void p2_download_forget(uint64_t id) {
    p2_dl_live.erase(id);
    p2_dl_sample.erase(id);
}

// B91: "Open" on a finished download, with the same rule as the Downloads page (programs and scripts are only shown in the
// folder, never started from here).
void p2_open_download(const std::string& dest, bool folder) {
    const fs::path p = UserConfig::path_from_utf8(dest);
    std::error_code ec;
    if (!fs::exists(p, ec)) { set_toast("The file is gone: " + dest); return; }
    if (!folder && ui_gaps::download_openable(UserConfig::path_to_utf8(p.filename()))) {
        ShellExecuteW(hwnd, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        const std::wstring args = L"/select,\"" + p.wstring() + L"\"";
        ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }
}

// A finished or stopped download: the toast (with "Open" on success), the taskbar flash while the window is not in front.
void p2_download_finished(const DownloadItemInfo& d, bool ok, bool canceled) {
    p2_download_forget(d.id);
    p2_downloads_push();
    if (canceled) {
        set_toast("Download cancelled: " + d.filename);
    } else if (ok) {
        const std::string dest = d.dest_path;
        if (!dest.empty()) show_status_toast_action("DOWNLOADED: " + dest, "Open", [this, dest]() { p2_open_download(dest, false); }, 7000);
        else set_toast("DOWNLOADED: " + d.filename);
        // B91: no toast notification service here; the taskbar button flashes when the window is not in front.
        if (hwnd && GetForegroundWindow() != hwnd) {
            FLASHWINFO fi{};
            fi.cbSize = sizeof(fi);
            fi.hwnd = hwnd;
            fi.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG;
            fi.uCount = 3;
            FlashWindowEx(&fi);
        }
    } else {
        set_toast("DOWNLOAD FAILED: " + d.filename);
    }
}
