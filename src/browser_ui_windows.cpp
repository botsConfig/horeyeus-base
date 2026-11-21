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
#include "js_payloads.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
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

namespace prowseir {

namespace {

constexpr int kIdBack = 1001;
constexpr int kIdFwd = 1002;
constexpr int kIdReload = 1003;
constexpr int kIdHome = 1004;
constexpr int kIdUrl = 1005;
constexpr int kIdGo = 1006;
constexpr int kIdBm = 1007;
constexpr int kIdBms = 1008;
constexpr int kIdTheme = 1009;
constexpr int kIdCmd = 1010;
constexpr int kIdRunCmd = 1011;
constexpr int kIdToast = 1012;
constexpr UINT kMsgToast = WM_APP + 11;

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

std::string normalize_url(const std::string& raw, const UserConfig& cfg) {
    std::string s = raw;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (s.empty() || s == "about:home") return "prowseir://home/";
    if (s == "about:bookmarks") return "prowseir://bookmarks/";
    if (s.rfind("?w ", 0) == 0) return "https://en.wikipedia.org/w/index.php?search=" + url_encode(s.substr(3));
    if (s.rfind("?s ", 0) == 0) return "https://scholar.google.com/scholar?q=" + url_encode(s.substr(3));
    if (s.rfind("?b ", 0) == 0) return "https://search.brave.com/search?q=" + url_encode(s.substr(3));
    if (s.rfind("?ddg ", 0) == 0) return "https://duckduckgo.com/?q=" + url_encode(s.substr(5));
    if (s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0 ||
        s.rfind("file://", 0) == 0 || s.rfind("prowseir://", 0) == 0) {
        return s;
    }
    if (s.find('.') != std::string::npos && s.find(' ') == std::string::npos) {
        return "https://" + s;
    }
    return cfg.search_url_for(url_encode(s));
}

std::string inline_logo_data_uri() {
    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {exe / "assets/prowseir.svg", fs::path("assets/prowseir.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream ss; ss << in.rdbuf();
            return "data:image/svg+xml;utf8," + url_encode(ss.str());
        }
    }
    return {};
}

std::string replace_logo_uri(std::string html) {
    std::string data_uri = inline_logo_data_uri();
    if (data_uri.empty()) return html;
    std::string needle = "prowseir://logo/";
    size_t pos = 0;
    while ((pos = html.find(needle, pos)) != std::string::npos) {
        html.replace(pos, needle.size(), data_uri);
        pos += data_uri.size();
    }
    return html;
}

} // namespace

struct BrowserApp::Impl {
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;

    HWND hwnd = nullptr;
    HWND url_edit = nullptr;
    HWND cmd_edit = nullptr;
    HWND toast_lbl = nullptr;
    HFONT mono_font = nullptr;
    HBRUSH bg_brush = nullptr;

    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    std::string current_url = "prowseir://home/";
    std::string initial_url;

    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {}

    void set_toast(const std::string& msg) {
        if (!hwnd) return;
        auto* copy = new std::string(msg);
        PostMessageW(hwnd, kMsgToast, 0, reinterpret_cast<LPARAM>(copy));
    }

    void layout() {
        if (!hwnd) return;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        int top_h = 36;
        int bot_h = 52;

        int x = 4;
        auto place = [&](int id, int bw) {
            MoveWindow(GetDlgItem(hwnd, id), x, 4, bw, 28, TRUE);
            x += bw + 4;
        };
        place(kIdBack, 30);
        place(kIdFwd, 30);
        place(kIdReload, 32);
        place(kIdHome, 54);
        int right_btns = 40 + 32 + 38 + 64 + 20;
        int url_w = std::max(140, w - x - right_btns);
        MoveWindow(url_edit, x, 4, url_w, 28, TRUE);
        x += url_w + 4;
        place(kIdGo, 36);
        place(kIdBm, 28);
        place(kIdBms, 34);
        place(kIdTheme, 60);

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
        std::string u = normalize_url(raw, config);
        current_url = u;
        SetWindowTextW(url_edit, to_wide(u).c_str());
        if (!webview) return;

        if (u.rfind("prowseir://", 0) == 0) {
            std::string html;
            if (u.find("prowseir://bookmarks") == 0) {
                html = build_bookmarks_page_html(bookmarks, config);
            } else {
                html = build_home_page_html(bookmarks, config);
            }
            html = replace_logo_uri(std::move(html));
            webview->NavigateToString(to_wide(html).c_str());
        } else {
            webview->Navigate(to_wide(u).c_str());
        }
    }

    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") {
            DestroyWindow(hwnd);
        } else if (cmd == "s" || cmd == "save") {
            privacy.save_all_browsing_data({current_url}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "rt" || cmd == "rmtrackers") {
            if (webview) webview->ExecuteScript(to_wide(kStripDomTrackersScript).c_str(), nullptr);
            privacy.remove_trackers({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "rc" || cmd == "rmcookies") {
            if (webview) webview->ExecuteScript(to_wide(kClearDocCookiesScript).c_str(), nullptr);
            privacy.remove_all_cookies({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "c" || cmd == "clearcache") {
            privacy.purge_cache_now();
            set_toast("CACHE PURGED NOW (auto-deletes on close).");
        } else if (cmd.rfind("theme ", 0) == 0) {
            config.set_theme_by_name(cmd.substr(6));
            config.save();
            set_toast("Theme switched to: " + config.theme_name());
            if (current_url.rfind("prowseir://", 0) == 0) navigate(current_url);
        } else if (cmd == "theme") {
            config.cycle_theme();
            config.save();
            set_toast("Theme switched to: " + config.theme_name());
            if (current_url.rfind("prowseir://", 0) == 0) navigate(current_url);
        } else if (cmd.rfind("engine ", 0) == 0) {
            config.search_engine = cmd.substr(7);
            config.save();
            set_toast("Search engine: " + config.search_engine);
        } else if (cmd == "b" || cmd == "bm") {
            bookmarks.add_or_update_page(current_url, current_url);
            set_toast("BOOKMARKED: " + current_url);
        } else if (cmd == "bms" || cmd == "bookmarks") {
            navigate("prowseir://bookmarks/");
        } else if (cmd == "home") {
            navigate("prowseir://home/");
        } else if (!cmd.empty()) {
            navigate(cmd);
        }
    }

    void init_webview() {
        std::wstring user_data = to_wide(privacy.data_dir());
        CreateCoreWebView2EnvironmentWithOptions(
            nullptr, user_data.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT hr, ICoreWebView2Environment* created_env) -> HRESULT {
                    if (FAILED(hr) || !created_env) {
                        set_toast("Microsoft Edge WebView2 Runtime is required (pre-installed on Windows 10/11).");
                        return S_OK;
                    }
                    env = created_env;
                    env->CreateCoreWebView2Controller(
                        hwnd,
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [this](HRESULT chr, ICoreWebView2Controller* ctrl) -> HRESULT {
                                if (FAILED(chr) || !ctrl) return S_OK;
                                controller = ctrl;
                                controller->get_CoreWebView2(&webview);
                                layout();

                                const wchar_t* shim =
                                    L"window.webkit={messageHandlers:{prowseir:{postMessage:function(m){"
                                    L"window.chrome.webview.postMessage(String(m));}}}};";
                                webview->AddScriptToExecuteOnDocumentCreated(shim, nullptr);
                                webview->AddScriptToExecuteOnDocumentCreated(to_wide(kBootUserScript).c_str(), nullptr);

                                EventRegistrationToken tok{};
                                webview->add_WebMessageReceived(
                                    Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                        [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                            LPWSTR wmsg = nullptr;
                                            if (SUCCEEDED(args->TryGetWebMessageAsString(&wmsg)) && wmsg) {
                                                std::string msg = to_utf8(wmsg);
                                                CoTaskMemFree(wmsg);
                                                if (msg == "open_cmd") {
                                                    SetFocus(cmd_edit);
                                                } else if (msg == "cfg_theme:cycle") {
                                                    execute_command("theme");
                                                } else if (msg.rfind("cfg_theme:", 0) == 0) {
                                                    execute_command("theme " + msg.substr(10));
                                                } else if (msg.rfind("cfg_engine:", 0) == 0) {
                                                    config.search_engine = msg.substr(11);
                                                    config.save();
                                                    set_toast("Search engine: " + config.search_engine);
                                                } else if (msg.rfind("resources:", 0) == 0) {
                                                    std::vector<std::string> hosts;
                                                    std::istringstream ss(msg.substr(10));
                                                    std::string h;
                                                    while (std::getline(ss, h, ',')) if (!h.empty()) hosts.push_back(h);
                                                    privacy.observe_third_party_hosts(hosts);
                                                } else if (msg.rfind("bm_del_page:", 0) == 0) {
                                                    bookmarks.remove_page(msg.substr(12));
                                                    navigate("prowseir://bookmarks/");
                                                }
                                            }
                                            return S_OK;
                                        }).Get(),
                                    &tok);

                                webview->add_NavigationStarting(
                                    Callback<ICoreWebView2NavigationStartingEventHandler>(
                                        [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                                            LPWSTR wuri = nullptr;
                                            if (SUCCEEDED(args->get_Uri(&wuri)) && wuri) {
                                                std::string u = to_utf8(wuri);
                                                CoTaskMemFree(wuri);
                                                if (u.rfind("prowseir://", 0) == 0) {
                                                    args->put_Cancel(TRUE);
                                                    navigate(u);
                                                } else if (u.rfind("http", 0) == 0) {
                                                    current_url = u;
                                                    SetWindowTextW(url_edit, to_wide(u).c_str());
                                                    privacy.record_history(u);
                                                }
                                            }
                                            return S_OK;
                                        }).Get(),
                                    &tok);

                                navigate(initial_url.empty() ? "prowseir://home/" : initial_url);
                                return S_OK;
                            }).Get());
                    return S_OK;
                }).Get());
    }
};

static LRESULT CALLBACK prowseir_base_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_SIZE:
            impl->layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == kIdBack && impl->webview) impl->webview->GoBack();
            else if (id == kIdFwd && impl->webview) impl->webview->GoForward();
            else if (id == kIdReload && impl->webview) impl->webview->Reload();
            else if (id == kIdHome) impl->navigate("prowseir://home/");
            else if (id == kIdGo) {
                wchar_t buf[2048] = {};
                GetWindowTextW(impl->url_edit, buf, 2047);
                impl->navigate(to_utf8(buf));
            } else if (id == kIdBm) impl->execute_command("b");
            else if (id == kIdBms) impl->navigate("prowseir://bookmarks/");
            else if (id == kIdTheme) impl->execute_command("theme");
            else if (id == kIdRunCmd) {
                wchar_t buf[512] = {};
                GetWindowTextW(impl->cmd_edit, buf, 511);
                SetWindowTextW(impl->cmd_edit, L"");
                impl->execute_command(to_utf8(buf));
            }
            return 0;
        }
        case kMsgToast: {
            auto* s = reinterpret_cast<std::string*>(lp);
            if (s) {
                SetWindowTextW(impl->toast_lbl, to_wide(*s).c_str());
                delete s;
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, RGB(255, 255, 255));
            SetBkColor(hdc, RGB(9, 11, 16));
            return reinterpret_cast<LRESULT>(impl->bg_brush);
        }
        case WM_DESTROY:
            impl->controller.Reset();
            impl->webview.Reset();
            impl->privacy.shutdown_and_delete_cache();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

BrowserApp::BrowserApp(PrivacyManager& privacy,
                       BookmarkManager& bookmarks,
                       UserConfig& config)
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
    wc.lpfnWndProc = prowseir_base_wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ProwseirBaseWindowClass";
    wc.hbrBackground = impl_->bg_brush;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);

    impl_->hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"PROWSEIR BASE (FREE NO-AI BROWSER) // by roman a. s. arco",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 1320, 840,
        nullptr, nullptr, wc.hInstance, impl_.get());

    auto mkBtn = [&](int id, const wchar_t* label) {
        HWND b = CreateWindowW(L"BUTTON", label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                               0, 0, 40, 28, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)),
                               wc.hInstance, nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(impl_->mono_font), TRUE);
    };

    mkBtn(kIdBack, L"<");
    mkBtn(kIdFwd, L">");
    mkBtn(kIdReload, L"R");
    mkBtn(kIdHome, L"HOME");
    mkBtn(kIdGo, L"GO");
    mkBtn(kIdBm, L"*");
    mkBtn(kIdBms, L"BM");
    mkBtn(kIdTheme, L"THEME");
    mkBtn(kIdRunCmd, L"RUN :");

    impl_->url_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"prowseir://home/",
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      0, 0, 400, 28, impl_->hwnd,
                                      reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdUrl)), wc.hInstance, nullptr);
    impl_->cmd_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      0, 0, 400, 24, impl_->hwnd,
                                      reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdCmd)), wc.hInstance, nullptr);
    impl_->toast_lbl = CreateWindowW(L"STATIC", L"PROWSEIR BASE (NO AI) // Auto-delete cache ON // by roman a. s. arco",
                                     WS_CHILD | WS_VISIBLE,
                                     0, 0, 600, 18, impl_->hwnd,
                                     reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdToast)), wc.hInstance, nullptr);

    for (HWND h : {impl_->url_edit, impl_->cmd_edit, impl_->toast_lbl}) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(impl_->mono_font), TRUE);
    }

    impl_->layout();
    impl_->init_webview();
}

void BrowserApp::run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
}

} // namespace prowseir

#endif // defined(_WIN32)
