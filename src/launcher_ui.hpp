#pragma once

// Small, deliberately self-contained update status window.  The launcher must
// still work on headless systems and on ports which do not have a windowing
// dependency, so those builds get the same no-op interface.

#if defined(PEROW_LAUNCHER_GTK)
#  include <gtk/gtk.h>
#elif defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <commctrl.h>
#elif defined(__APPLE__)
// Cocoa is implemented in launcher_ui_macos.mm.  Keeping the C++ launcher
// translation unit free of Objective-C syntax also lets it remain portable.
#  include <cstddef>
#endif

#include <string>

namespace horeyeus::launcher_ui {

#if defined(__APPLE__)
namespace detail {
void* create_macos_window(const char* version);
void macos_set_status(void*, const char*, const char*);
void macos_pulse(void*);
void macos_pump(void*);
void macos_close(void*);
}
#endif

class Window {
public:
    explicit Window(const std::string& version) {
#if defined(PEROW_LAUNCHER_GTK)
        if (version.empty()) return;
        if (!gtk_init_check(nullptr, nullptr)) return;
        ready_ = true;
        window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_title(GTK_WINDOW(window_), "PEROW");
        // Keep widgets alive until the update operation finishes.
        g_signal_connect(window_, "delete-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean { return TRUE; }), nullptr);
        gtk_window_set_default_size(GTK_WINDOW(window_), 470, 292);
        gtk_window_set_resizable(GTK_WINDOW(window_), FALSE);
        gtk_window_set_position(GTK_WINDOW(window_), GTK_WIN_POS_CENTER);
        gtk_window_set_skip_taskbar_hint(GTK_WINDOW(window_), FALSE);

        GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_container_set_border_width(GTK_CONTAINER(root), 0);
        gtk_container_add(GTK_CONTAINER(window_), root);

        GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
        gtk_widget_set_margin_start(top, 28); gtk_widget_set_margin_end(top, 28);
        gtk_widget_set_margin_top(top, 27); gtk_widget_set_margin_bottom(top, 18);
        gtk_box_pack_start(GTK_BOX(root), top, FALSE, FALSE, 0);

        mark_ = gtk_label_new("◉");
        gtk_box_pack_start(GTK_BOX(top), mark_, FALSE, FALSE, 0);
        GtkWidget* titles = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_box_pack_start(GTK_BOX(top), titles, TRUE, TRUE, 0);
        GtkWidget* name = gtk_label_new("PEROW");
        gtk_widget_set_halign(name, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(titles), name, FALSE, FALSE, 0);
        GtkWidget* subtitle = gtk_label_new("Keeping your browser current");
        gtk_widget_set_halign(subtitle, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(titles), subtitle, FALSE, FALSE, 0);

        GtkWidget* card = gtk_frame_new(nullptr);
        gtk_widget_set_margin_start(card, 24); gtk_widget_set_margin_end(card, 24);
        gtk_widget_set_margin_bottom(card, 18);
        gtk_box_pack_start(GTK_BOX(root), card, TRUE, TRUE, 0);
        GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        gtk_widget_set_margin_start(body, 20); gtk_widget_set_margin_end(body, 20);
        gtk_widget_set_margin_top(body, 19); gtk_widget_set_margin_bottom(body, 18);
        gtk_container_add(GTK_CONTAINER(card), body);
        status_ = gtk_label_new("Checking for updates…");
        gtk_widget_set_halign(status_, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(body), status_, FALSE, FALSE, 0);
        detail_ = gtk_label_new(("Current version  " + version).c_str());
        gtk_widget_set_halign(detail_, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(body), detail_, FALSE, FALSE, 0);
        progress_ = gtk_progress_bar_new();
        gtk_progress_bar_set_pulse_step(GTK_PROGRESS_BAR(progress_), 0.08);
        gtk_box_pack_start(GTK_BOX(body), progress_, FALSE, FALSE, 4);
        spinner_ = gtk_spinner_new();
        gtk_widget_set_halign(spinner_, GTK_ALIGN_END);
        gtk_box_pack_start(GTK_BOX(body), spinner_, FALSE, FALSE, 0);

        GtkWidget* foot = gtk_label_new("Updates are verified before they are installed");
        gtk_widget_set_margin_bottom(foot, 16);
        gtk_box_pack_end(GTK_BOX(root), foot, FALSE, FALSE, 0);

        GtkCssProvider* css = gtk_css_provider_new();
        gtk_css_provider_load_from_data(css,
            "window { background: #10131b; color: #eef2ff; }"
            "label { color: #eef2ff; }"
            "label:nth-child(2) { color: #aab4ca; }"
            "frame { border: 1px solid #2d3850; border-radius: 12px; background: #171d29; }"
            "progressbar trough { min-height: 7px; border-radius: 5px; background: #28334a; }"
            "progressbar progress { min-height: 7px; border-radius: 5px; background: #d6a64a; }", -1, nullptr);
        gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(window_), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_object_unref(css);
        gtk_widget_show_all(window_);
        gtk_spinner_start(GTK_SPINNER(spinner_));
#elif defined(_WIN32)
        if (version.empty()) return;
        INITCOMMONCONTROLSEX common{sizeof(common), ICC_PROGRESS_CLASS};
        InitCommonControlsEx(&common);
        WNDCLASSA wc{};
        wc.lpfnWndProc = &Window::wnd_proc;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.lpszClassName = "PEROWLauncherUpdateWindow";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassA(&wc);
        window_ = CreateWindowExA(WS_EX_APPWINDOW, wc.lpszClassName, "PEROW",
                                  WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 470, 292,
                                  nullptr, nullptr, wc.hInstance, this);
        if (!window_) return;
        SetWindowLongPtrA(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        status_ = CreateWindowExA(0, "STATIC", "Checking for updates...", WS_CHILD | WS_VISIBLE,
                                  30, 82, 405, 26, window_, nullptr, wc.hInstance, nullptr);
        detail_ = CreateWindowExA(0, "STATIC", ("Current version  " + version).c_str(), WS_CHILD | WS_VISIBLE,
                                  30, 112, 405, 22, window_, nullptr, wc.hInstance, nullptr);
        progress_ = CreateWindowExA(0, PROGRESS_CLASSA, nullptr, WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
                                    30, 153, 405, 12, window_, nullptr, wc.hInstance, nullptr);
        SendMessageA(progress_, PBM_SETMARQUEE, TRUE, 80);
        ready_ = true;
        ShowWindow(window_, SW_SHOW);
        UpdateWindow(window_);
#elif defined(__APPLE__)
        if (!version.empty()) handle_ = detail::create_macos_window(version.c_str());
#else
        (void)version;
#endif
    }

    ~Window() { close(); }

    void set_status(const std::string& status, const std::string& detail = {}) {
#if defined(PEROW_LAUNCHER_GTK)
        if (!ready_) return;
        gtk_label_set_text(GTK_LABEL(status_), status.c_str());
        if (!detail.empty()) gtk_label_set_text(GTK_LABEL(detail_), detail.c_str());
        pump();
#elif defined(_WIN32)
        if (!ready_) return;
        SetWindowTextA(status_, status.c_str());
        if (!detail.empty()) SetWindowTextA(detail_, detail.c_str());
        pump();
#elif defined(__APPLE__)
        if (handle_) detail::macos_set_status(handle_, status.c_str(), detail.c_str());
#else
        (void)status; (void)detail;
#endif
    }

    void pulse() {
#if defined(PEROW_LAUNCHER_GTK)
        if (!ready_) return;
        gtk_progress_bar_pulse(GTK_PROGRESS_BAR(progress_));
        pump();
#elif defined(_WIN32)
        if (ready_) pump();
#elif defined(__APPLE__)
        if (handle_) detail::macos_pulse(handle_);
#endif
    }

    void pump() {
#if defined(PEROW_LAUNCHER_GTK)
        if (!ready_) return;
        while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
#elif defined(_WIN32)
        if (!ready_) return;
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
#elif defined(__APPLE__)
        if (handle_) detail::macos_pump(handle_);
#endif
    }

    void close() {
#if defined(PEROW_LAUNCHER_GTK)
        if (window_) { gtk_widget_destroy(window_); window_ = nullptr; }
        mark_ = nullptr;
        status_ = nullptr;
        detail_ = nullptr;
        progress_ = nullptr;
        spinner_ = nullptr;
        ready_ = false;
#elif defined(_WIN32)
        if (window_) DestroyWindow(window_);
        window_ = nullptr; status_ = nullptr; detail_ = nullptr; progress_ = nullptr;
        ready_ = false;
#elif defined(__APPLE__)
        if (handle_) detail::macos_close(handle_);
        handle_ = nullptr;
#endif
    }

private:
#if defined(PEROW_LAUNCHER_GTK)
    bool ready_ = false;
    GtkWidget* window_ = nullptr;
    GtkWidget* mark_ = nullptr;
    GtkWidget* status_ = nullptr;
    GtkWidget* detail_ = nullptr;
    GtkWidget* progress_ = nullptr;
    GtkWidget* spinner_ = nullptr;
#elif defined(_WIN32)
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_CLOSE) return 0; // the update must not be interrupted
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }
    bool ready_ = false;
    HWND window_ = nullptr;
    HWND status_ = nullptr;
    HWND detail_ = nullptr;
    HWND progress_ = nullptr;
#elif defined(__APPLE__)
    void* handle_ = nullptr;
#endif
};

} // namespace horeyeus::launcher_ui
