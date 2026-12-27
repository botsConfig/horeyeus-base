// Windows port of the browser window: native Win32 chrome (tab bar, toolbar, menus) with one WebView2 per tab.
// Implements BrowserApp for Windows only; shares builtin pages, config and privacy code with the other ports.
#if defined(_WIN32)
// Same macros as below, set before winsock2.h (which pulls in windows.h): it must come before any other windows.h
// because ai_agent.hpp needs getaddrinfo.
#ifndef NOMINMAX
  #define NOMINMAX
#endif
#ifndef UNICODE
  #define UNICODE
#endif
#ifndef _UNICODE
  #define _UNICODE
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include "navigation.hpp"
#include "copy_address.hpp"
#include "open_file.hpp"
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
#include <windowsx.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <sddl.h>
#include <commdlg.h>
#include "WebView2.h"

#include "ai_bridge.hpp"
#include "ai_service.hpp"
#include "ai_win.hpp"
#include "browser_ui.hpp"
#include "builtin_pages.hpp"
#include "extensions_manager.hpp"
#include "js_payloads.hpp"
#include "community_pages.hpp"
#include "page_messages.hpp"
#include "port_common.hpp"
#include "platform.hpp"
#include "reskin_runtime.hpp"
#include "ui_i18n.hpp"
#include "corner_style.hpp"
#include "chrome_layout.hpp"
#include "page_finish.hpp"
#include "go_udp_process.hpp"
#include "history_suggest.hpp"
#include "web_suggest.hpp"
#include "tab_colors.hpp"
#include "tab_drag.hpp"
#include "command_palette.hpp"
#include "ai_panel.hpp"
#include "favicon_cache.hpp"
#include "favicon_fetch.hpp"
#include "updater.hpp"
#include "password_gen.hpp"
#include "vault.hpp"
#include "content_scripts.hpp"
#include "ui_life.hpp"
#include "ui_gaps.hpp"  // [gaps] pure helpers of the gaps wiring (A77, B51, ...)
#include "search_keywords.hpp"
#include "closed_tabs_store.hpp"
#include "find_options.hpp"
#include "ui_keys.hpp"
#include "ui_sugg.hpp"
#include "site_prefs.hpp"
#include "passkeys.hpp"  // Json parser only (the OpenSSL part is Linux-only and guarded inside)
#include "ui_data.hpp"  // [data] pure helpers of the data-page wiring
#include "ui_save.hpp"
#include "ui_fix.hpp"  // [fix]
#include "ui_fix3.hpp"  // [fix3]
#include "ui_fix4.hpp"  // [fix4]
#include "ui_tabs.hpp"
#include "sessions_store.hpp"
#include "tab_groups.hpp"
#include <ole2.h>
#include "reading_list.hpp"
#include "port_win_part3.hpp"  // 2.7.0 port, part 3 (includes + pure helpers)

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <cstring>
#include <ctime>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#ifdef _MSC_VER
  #pragma comment(lib, "user32.lib")
  #pragma comment(lib, "gdi32.lib")
  #pragma comment(lib, "ole32.lib")
  #pragma comment(lib, "shlwapi.lib")
  #pragma comment(lib, "advapi32.lib")
  #pragma comment(lib, "windowscodecs.lib")
  #pragma comment(lib, "comdlg32.lib")  // Save page as / Save as PDF dialogs (GetSaveFileNameW)
#endif

namespace fs = std::filesystem;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace horeyeus {

namespace {

// ==================== CONTROL IDS AND MESSAGES ====================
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
constexpr int kIdSec = 1018;
constexpr int kIdBookmark = 1019;
constexpr int kIdPrivacy = 1020;
constexpr int kIdCmdBtn = 1021;
constexpr int kIdTabBar = 1022;
constexpr int kIdAiBtn = 1090;         // PEROW AI button on the homebar
constexpr int kIdExt = 1023;            // puzzle-piece button: installed extensions with on/off rows
constexpr int kIdBmBar = 1025;         // bookmarks bar row under the toolbar (Settings -> Browsing, Ctrl+Shift+B)
constexpr int kIdNewTabBtn = 1024;     // + in the toolbar (reskins that put the new-tab button there)
constexpr int kIdMenuNewTab = 2001;
constexpr int kIdMenuDl = 2002;
constexpr int kIdMenuHistory = 2003;
constexpr int kIdMenuBm = 2004;
constexpr int kIdMenuNotes = 2005;
constexpr int kIdMenuImport = 2047;
constexpr int kIdMenuSetup = 2048;       // Set up PEROW (the setup tour, perow://onboarding/)
constexpr int kIdMenuPasswords = 2049;   // Passwords (the vault page)
constexpr int kIdMenuLockVault = 2050;   // Lock passwords
constexpr int kIdMenuFill = 2051;        // Fill password on this page (the one saved login, or the first)
constexpr int kIdMenuFillBase = 2520;    // + n: Fill password with the n-th saved login of this site (see Impl::fill_menu_ids)
constexpr int kIdMenuFillMax = 2527;    // 2500..2519 belong to kIdMenuP0First..Last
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
constexpr int kIdMenuReopenTab = 2016;
constexpr int kIdMenuCloseTab = 2017;
constexpr int kIdMenuZoomIn = 2018;
constexpr int kIdMenuZoomOut = 2019;
constexpr int kIdMenuZoomReset = 2020;
constexpr int kIdMenuScale = 2021;       // Interface size (cycles 85 / 100 / 125 / 150 %)
constexpr int kIdMenuAbout = 2022;
constexpr int kIdMenuDocs = 2023;
constexpr int kIdMenuContact = 2024;
constexpr int kIdMenuConfig = 2025;      // View or edit config
constexpr int kIdMenuShortcuts = 2026;
constexpr int kIdMenuLanguage = 2027;
constexpr int kIdMenuBeta = 2028;        // Developer beta layouts
constexpr int kIdMenuSiteModes = 2029;
constexpr int kIdMenuExtSettings = 2030; // Extensions (.pext)
constexpr int kIdMenuIsoTab = 2031;
constexpr int kIdMenuTorTab = 2032;
constexpr int kIdMenuSwitcher = 2033;
constexpr int kIdMenuSplit = 2034;
constexpr int kIdMenuMute = 2035;
constexpr int kIdMenuReader = 2036;
constexpr int kIdMenuFind = 2037;
constexpr int kIdMenuMarket = 2038;
constexpr int kIdMenuForum = 2039;
constexpr int kIdMenuUpdates = 2040;
constexpr int kIdMenuAi = 2041;           // PEROW AI
constexpr int kIdMenuSaveReading = 2042;  // Save to reading list
constexpr int kIdMenuReading = 2043;      // Reading list (Library)
constexpr int kIdMenuQuickFind = 2044;    // Quick find (command palette)
constexpr int kIdMenuScreenshot = 2045;   // Screenshot of the whole page
constexpr int kIdMenuP0NewWindow = 2500;  // Linux 2.7.0 part 0 menu entries (Impl::menu_command_part0, port_win_part0.inc)
constexpr int kIdMenuP0ReopenWindow = 2501;
constexpr int kIdMenuP0Recent = 2502;
constexpr int kIdMenuP0ViewSource = 2503;
constexpr int kIdMenuP0PageInfo = 2504;
constexpr int kIdMenuP0SavePage = 2505;
constexpr int kIdMenuP0SavePdf = 2506;
constexpr int kIdMenuP0Autoplay = 2507;
constexpr int kIdMenuP0First = 2500, kIdMenuP0Last = 2519;
constexpr int kIdMenuPinTab = 2046;       // Pin tab / Unpin tab
constexpr int kIdPaletteEdit = 1026;      // edit of the command palette
constexpr int kIdCtxBase = 2400;          // + index into Impl::ctx_actions (tab, bookmark and overflow menus)
constexpr int kIdCtxMax = 2499;
constexpr int kIdMenuChooseReskins = 2099;
constexpr int kIdExtToggleBase = 2300;   // + row in Impl::ext_menu_ids (Extensions popup)
constexpr int kIdExtToggleMax = 2399;
constexpr ULONG_PTR kTabCopyData = 0x48594554;  // WM_COPYDATA id of a tab handed over from another window ("HYET")
constexpr int kIdMenuReskinBase = 2100;  // + index into beta::presets()
constexpr UINT kMsgToast = WM_APP + 11;
constexpr UINT kMsgRunFn = WM_APP + 19;  // LPARAM: std::function<void()>* (heap, owned by the receiver); AI bridge callbacks
constexpr UINT_PTR kEngineTimer = 1;
constexpr UINT_PTR kIconFetchTimer = 2;  // a few seconds after start: fetch the icons bookmarks still lack
constexpr UINT_PTR kTabAnimTimer = 2;      // on the tab bar: new-tab grow + fade (kTabAnimMs)
constexpr UINT_PTR kSuggestAnimTimer = 3;  // on the suggestion popup: open fade (kSuggestAnimMs)
constexpr UINT_PTR kTabSlideTimer = 4;     // on the tab bar: rearranging slides, drag edge scroll, Escape during a drag
constexpr ULONGLONG kTabAnimMs = 180;
constexpr ULONGLONG kSuggestAnimMs = 120;
#ifndef SPI_GETCLIENTAREAANIMATION
#define SPI_GETCLIENTAREAANIMATION 0x1042
#endif
// Windows "Show animations in Windows" (Settings > Accessibility > Visual effects); off = no UI motion.
static bool client_animations_on() {
    BOOL on = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) return true;
    return on != FALSE;
}
static double ease_out_cubic(double t) { t = std::clamp(t, 0.0, 1.0); return 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t); }
static COLORREF mix_color(COLORREF a, COLORREF b, double t) {  // a at t=0, b at t=1
    auto ch = [t](int x, int y) { return static_cast<BYTE>(std::lround(x + (y - x) * t)); };
    return RGB(ch(GetRValue(a), GetRValue(b)), ch(GetGValue(a), GetGValue(b)), ch(GetBValue(a), GetBValue(b)));
}
// Website icon as a `size` px HICON from the PNG stream WebView2 hands over (user32 reads PNG icon images).
static HICON icon_from_png(IStream* s, int size) {
    if (!s) return nullptr;
    LARGE_INTEGER zero{};
    s->Seek(zero, STREAM_SEEK_SET, nullptr);
    std::vector<BYTE> data;
    BYTE buf[4096];
    ULONG got = 0;
    while (data.size() < 1024 * 1024 && SUCCEEDED(s->Read(buf, sizeof buf, &got)) && got > 0) data.insert(data.end(), buf, buf + got);
    if (data.size() < 8) return nullptr;
    return CreateIconFromResourceEx(data.data(), static_cast<DWORD>(data.size()), TRUE, 0x00030000, size, size, LR_DEFAULTCOLOR);
}

// Whole content of a stream (from the start), at most `cap` bytes.
static std::string stream_bytes(IStream* s, size_t cap) {
    std::string out;
    if (!s) return out;
    LARGE_INTEGER zero{};
    s->Seek(zero, STREAM_SEEK_SET, nullptr);
    char buf[4096];
    ULONG got = 0;
    while (out.size() < cap && SUCCEEDED(s->Read(buf, sizeof buf, &got)) && got > 0) out.append(buf, got);
    return out;
}

// ----- Windows Imaging Component helpers: bookmark icons and the screenshot clipboard copy -----
static ComPtr<IWICImagingFactory> wic_factory() {
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory),
                     reinterpret_cast<void**>(f.GetAddressOf()));
    return f;
}

// Any image the engine or a site gave (PNG, ICO, GIF, JPEG, ...): the largest frame is scaled down to at most 128 px
// and written as a PNG file. False when it cannot be decoded.
static bool icon_bytes_to_png(const std::string& bytes, const std::wstring& out_path) {
    if (bytes.size() < 8 || bytes.size() > 4 * 1024 * 1024) return false;
    ComPtr<IWICImagingFactory> f = wic_factory();
    if (!f) return false;
    ComPtr<IWICStream> in;
    if (FAILED(f->CreateStream(&in)) || !in) return false;
    if (FAILED(in->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())), static_cast<DWORD>(bytes.size())))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromStream(in.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) || !dec) return false;
    UINT count = 0;
    if (FAILED(dec->GetFrameCount(&count)) || count == 0) return false;
    ComPtr<IWICBitmapFrameDecode> best;
    UINT best_w = 0, best_h = 0;
    for (UINT i = 0; i < count && i < 16; ++i) {
        ComPtr<IWICBitmapFrameDecode> fr;
        UINT w = 0, h = 0;
        if (FAILED(dec->GetFrame(i, &fr)) || !fr || FAILED(fr->GetSize(&w, &h))) continue;
        if (w > 2048 || h > 2048) continue;
        if (!best || w * h > best_w * best_h) { best = fr; best_w = w; best_h = h; }
    }
    if (!best || best_w == 0 || best_h == 0) return false;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(f->CreateFormatConverter(&conv)) || !conv) return false;
    if (FAILED(conv->Initialize(best.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
    ComPtr<IWICBitmapSource> src = conv;
    UINT w = best_w, h = best_h;
    if (w > 128 || h > 128) {
        const double k = 128.0 / static_cast<double>(std::max(w, h));
        w = std::max<UINT>(1, static_cast<UINT>(w * k));
        h = std::max<UINT>(1, static_cast<UINT>(h * k));
        ComPtr<IWICBitmapScaler> sc;
        if (FAILED(f->CreateBitmapScaler(&sc)) || !sc) return false;
        if (FAILED(sc->Initialize(conv.Get(), w, h, WICBitmapInterpolationModeFant))) return false;
        src = sc;
    }
    ComPtr<IWICStream> out;
    if (FAILED(f->CreateStream(&out)) || !out || FAILED(out->InitializeFromFilename(out_path.c_str(), GENERIC_WRITE))) return false;
    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || !enc) return false;
    if (FAILED(enc->Initialize(out.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> fe;
    ComPtr<IPropertyBag2> props;
    if (FAILED(enc->CreateNewFrame(&fe, &props)) || !fe || FAILED(fe->Initialize(props.Get()))) return false;
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(fe->SetSize(w, h)) || FAILED(fe->SetPixelFormat(&pf))) return false;
    if (FAILED(fe->WriteSource(src.Get(), nullptr)) || FAILED(fe->Commit()) || FAILED(enc->Commit())) return false;
    return true;
}

// A square HICON of `size` px from image bytes (PNG of the icon cache): decoded and scaled with WIC.
static HICON icon_from_image_bytes(const std::string& bytes, int size) {
    if (bytes.size() < 8 || bytes.size() > 4 * 1024 * 1024 || size < 8 || size > 256) return nullptr;
    ComPtr<IWICImagingFactory> f = wic_factory();
    if (!f) return nullptr;
    ComPtr<IWICStream> in;
    if (FAILED(f->CreateStream(&in)) || !in) return nullptr;
    if (FAILED(in->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())), static_cast<DWORD>(bytes.size())))) return nullptr;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> fr;
    if (FAILED(f->CreateDecoderFromStream(in.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) || !dec || FAILED(dec->GetFrame(0, &fr)) || !fr) return nullptr;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(f->CreateFormatConverter(&conv)) || !conv) return nullptr;
    if (FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return nullptr;
    ComPtr<IWICBitmapScaler> sc;
    if (FAILED(f->CreateBitmapScaler(&sc)) || !sc) return nullptr;
    if (FAILED(sc->Initialize(conv.Get(), static_cast<UINT>(size), static_cast<UINT>(size), WICBitmapInterpolationModeFant))) return nullptr;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color || !bits) { if (color) DeleteObject(color); return nullptr; }
    HICON icon = nullptr;
    if (SUCCEEDED(sc->CopyPixels(nullptr, static_cast<UINT>(size) * 4, static_cast<UINT>(size) * static_cast<UINT>(size) * 4, static_cast<BYTE*>(bits)))) {
        HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
        ICONINFO ii{};
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        icon = CreateIconIndirect(&ii);
        if (mask) DeleteObject(mask);
    }
    DeleteObject(color);
    return icon;
}

// Puts a PNG file on the clipboard as a bitmap (CF_DIB). Pictures taller than 8000 px are left out: the clipboard copy
// would need hundreds of MB. Failures are silent: the file in the downloads folder is the result.
static void copy_png_file_to_clipboard(HWND owner, const std::wstring& path) {
    ComPtr<IWICImagingFactory> f = wic_factory();
    if (!f) return;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) || !dec) return;
    ComPtr<IWICBitmapFrameDecode> fr;
    UINT w = 0, h = 0;
    if (FAILED(dec->GetFrame(0, &fr)) || !fr || FAILED(fr->GetSize(&w, &h))) return;
    if (w == 0 || h == 0 || h > 8000 || w > 8000 || static_cast<unsigned long long>(w) * h * 4 > 128ull * 1024 * 1024) return;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(f->CreateFormatConverter(&conv)) || !conv) return;
    if (FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;
    const UINT stride = w * 4;
    const size_t image = static_cast<size_t>(stride) * h;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + image);
    if (!mem) return;
    BYTE* p = static_cast<BYTE*>(GlobalLock(mem));
    if (!p) { GlobalFree(mem); return; }
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(bi);
    bi.biWidth = static_cast<LONG>(w);
    bi.biHeight = static_cast<LONG>(h);  // positive: rows run bottom to top
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    bi.biSizeImage = static_cast<DWORD>(image);
    memcpy(p, &bi, sizeof(bi));
    bool ok = true;
    for (UINT y = 0; y < h && ok; ++y) {
        WICRect r{0, static_cast<INT>(y), static_cast<INT>(w), 1};
        BYTE* row = p + sizeof(bi) + static_cast<size_t>(h - 1 - y) * stride;
        ok = SUCCEEDED(conv->CopyPixels(&r, stride, stride, row));
        for (UINT x = 3; ok && x < stride; x += 4) row[x] = 0xFF;  // a page picture is opaque; clipboard readers differ on alpha
    }
    GlobalUnlock(mem);
    if (!ok || !OpenClipboard(owner)) { GlobalFree(mem); return; }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, mem)) GlobalFree(mem);
    CloseClipboard();
}
constexpr UINT kEngineTimeoutMs = 20000;
constexpr UINT kMsgAction = WM_APP + 16;    // WPARAM: index into keybinds::actions() (runs outside the page's own handler)
constexpr UINT kMsgApiReply = WM_APP + 17;  // LPARAM: ApiReply* (heap, owned by the receiver)
constexpr UINT kMsgVoteDone = WM_APP + 12;  // LPARAM: VoteDone* (heap, owned by the receiver)

#include "port_win_part0.hpp"  // Linux 2.7.0 part 0: closed tabs, site prefs, TabExtra, permission queue, ...

// ==================== TAB AND CHROME TYPES ====================
struct ApiReply { int tab_id; std::string request_id; std::string json; };  // market / forum answer for a page
struct VoteDone { bool ok = false; std::string err; std::string previous; };

// Live search suggestions (web_suggest.hpp): the fetch thread posts its answer to the main window.
constexpr UINT kMsgWebSuggest = WM_APP + 18;  // LPARAM: WebSuggestDone* (heap, owned by the receiver)
struct WebSuggestDone {
    unsigned long long gen = 0;  // address bar: the suggest_gen it was asked for
    int tab_id = 0;              // 0 = address bar; otherwise the start page tab (WinTab::id) that asked
    std::string typed;
    std::vector<std::string> web;
};

// One WebView2 per tab. Event handlers capture the WinTab* plus its `alive` flag; the flag is
// cleared before the tab is destroyed so late callbacks never touch freed memory.
struct WinTab {
    int id = 0;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    std::string url = "perow://home/";
    std::string title;
    bool internal_doc = false;
    bool pending_internal_doc = false;
    std::string pending_tor_url;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    // goudp:// (see go_pages.hpp): such a tab gets a WebView2 of its own with no browser or extension scripts;
    // the page talks only to its horeyeus-udp helper.
    bool goudp_view = false;     // this tab's WebView2 was made for a goudp:// app
    bool pending_goudp = false;  // the browser is loading the goudp shell into it
    std::shared_ptr<GoUdpProcess> udp;
    uint64_t udp_serial = 0;     // matches helper lines to the session that sent them
    bool udp_failed = false;
    bool isolated = false;       // private WebView2 profile of its own, gone when the tab closes
    std::wstring profile;        // name of that profile; a pop-up shares its opener's
    bool tor = false;            // Tor tab: websites stay blocked (no verified per-view routing on this port)
    bool reader = false;
    bool string_nav = false;     // the browser itself is loading a built-in page into the view
    bool native_step = false;    // the engine is running a back / forward step between two websites
    port::TabTrail trail;        // back / forward list including the built-in pages
    ComPtr<ICoreWebView2NewWindowRequestedEventArgs> opener_args;  // pop-up: the page that asked for it is waiting
    ComPtr<ICoreWebView2Deferral> opener_deferral;
    HICON favicon = nullptr;     // website icon (ICoreWebView2_15); not drawn on built-in pages
    bool audible = false;        // the page is playing sound: the tab shows a speaker button
    bool pinned = false;         // pinned group at the start of the strip: icon only, no close button (chrome_layout.hpp)
    bool group_hidden = false;   // [tabs] A55: in a collapsed tab group: tab_geom gives it no room
    double slide_from = 0;       // rearranging: offset along the strip that eases back to 0 (tab_drag.hpp)
    ULONGLONG slide_start = 0;
    TabExtra extra;              // memory-only state of Linux 2.7.0 part 0 (memory saver, scroll, group mark, ...)
    WinTab() = default;
    WinTab(const WinTab&) = delete;
    WinTab& operator=(const WinTab&) = delete;
    ~WinTab() { if (favicon) DestroyIcon(favicon); }
    // True when the opener took `view` as its new window, so WebView2 loads the address into it itself.
    bool finish_opener(ICoreWebView2* view) {
        const bool linked = view && opener_args && SUCCEEDED(opener_args->put_NewWindow(view));
        if (opener_deferral) opener_deferral->Complete();
        opener_args.Reset();
        opener_deferral.Reset();
        return linked;
    }
};

struct Chrome {
    COLORREF bg = RGB(9, 11, 16), bar = RGB(17, 20, 28), panel = RGB(13, 16, 23), card = RGB(19, 23, 34);
    COLORREF fg = RGB(255, 255, 255), muted = RGB(182, 191, 204), border = RGB(60, 66, 80), strong = RGB(255, 255, 255);
    COLORREF accent = RGB(255, 212, 0), accent_fg = RGB(0, 0, 0), ok = RGB(0, 255, 102), info = RGB(0, 200, 255);
    COLORREF danger = RGB(255, 51, 85);
    COLORREF tor = RGB(168, 85, 247), on_ok = RGB(0, 0, 0), on_danger = RGB(255, 255, 255);  // palette tor / on_ok / on_danger
};

// ==================== COLOUR, GDI DRAWING AND FONT HELPERS ====================
COLORREF hex_rgb(const std::string& s, COLORREF fallback) {
    size_t i = (!s.empty() && s[0] == '#') ? 1 : 0;
    if (s.size() - i != 6) return fallback;
    unsigned v[3] = {0, 0, 0};
    for (int c = 0; c < 3; ++c) {
        unsigned x = 0;
        for (int k = 0; k < 2; ++k) {
            char ch = s[i + static_cast<size_t>(c) * 2 + static_cast<size_t>(k)];
            unsigned d;
            if (ch >= '0' && ch <= '9') d = static_cast<unsigned>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') d = static_cast<unsigned>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') d = static_cast<unsigned>(ch - 'A' + 10);
            else return fallback;
            x = x * 16 + d;
        }
        v[c] = x;
    }
    return RGB(v[0], v[1], v[2]);
}

// Solid fill with the stock DC brush: no brush objects to leak.
void fill_rc(HDC dc, const RECT& r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void frame_rc(HDC dc, const RECT& r, COLORREF c, int t, bool top = true, bool bottom = true) {
    if (top) fill_rc(dc, RECT{r.left, r.top, r.right, r.top + t}, c);
    if (bottom) fill_rc(dc, RECT{r.left, r.bottom - t, r.right, r.bottom}, c);
    fill_rc(dc, RECT{r.left, r.top, r.left + t, r.bottom}, c);
    fill_rc(dc, RECT{r.right - t, r.top, r.right, r.bottom}, c);
}

// Rounded box: `outside` paints the corners left over around the shape, then a filled rounded rectangle with a
// `t` px outline. radius 0 gives a plain rectangle.
void round_box(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF line, int t, COLORREF outside) {
    if (radius <= 0) { fill_rc(dc, r, fill); frame_rc(dc, r, line, t); return; }
    fill_rc(dc, r, outside);
    HPEN pen = CreatePen(PS_INSIDEFRAME, t, line);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, fill);
    const int d = std::min({radius * 2, static_cast<int>(r.right - r.left), static_cast<int>(r.bottom - r.top)});
    RoundRect(dc, r.left, r.top, r.right, r.bottom, d, d);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

void draw_text_rc(HDC dc, const std::wstring& txt, RECT r, COLORREF c, HFONT f, UINT flags) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    HGDIOBJ old = SelectObject(dc, f);
    DrawTextW(dc, txt.c_str(), static_cast<int>(txt.size()), &r, flags | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(dc, old);
}

// First installed face from the list (GDI substitutes silently, so check the face), else Segoe UI.
HFONT make_face_font(int height, int weight, std::initializer_list<const wchar_t*> faces) {
    for (const wchar_t* face : faces) {
        HFONT f = CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_SWISS, face);
        if (!f) continue;
        wchar_t got[LF_FACESIZE] = {};
        if (HDC dc = GetDC(nullptr)) {
            HGDIOBJ old = SelectObject(dc, f);
            GetTextFaceW(dc, LF_FACESIZE, got);
            SelectObject(dc, old);
            ReleaseDC(nullptr, dc);
        }
        if (lstrcmpiW(got, face) == 0) return f;
        DeleteObject(f);
    }
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_SWISS, L"Segoe UI");
}

// JetBrains Mono when installed, otherwise Consolas (GDI would substitute silently, so check the face).
HFONT make_ui_font(int height, int weight) {
    auto mk = [&](const wchar_t* face) {
        return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, face);
    };
    HFONT f = mk(L"JetBrains Mono");
    if (!f) return mk(L"Consolas");
    HDC dc = GetDC(nullptr);
    wchar_t got[LF_FACESIZE] = {};
    if (dc) {
        HGDIOBJ old = SelectObject(dc, f);
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, old);
        ReleaseDC(nullptr, dc);
    }
    if (lstrcmpiW(got, L"JetBrains Mono") != 0) {
        DeleteObject(f);
        f = mk(L"Consolas");
    }
    return f;
}

// ==================== MESSAGES, TEXT CONVERSION AND CLIPBOARD ====================
constexpr UINT kMsgLocalChatd = WM_APP + 15; // LPARAM: GoUdpLineMsg* from the local chatd (tab_id unused)
constexpr UINT kMsgGoUdp = WM_APP + 14;     // LPARAM: GoUdpLineMsg* (heap, owned by the receiver)
struct GoUdpLineMsg { int tab_id; uint64_t serial; std::string line; bool eof; };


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

// The query of an internal page URL ("?from=setup"), cut at '#', keeping only [A-Za-z0-9=&_.-]: it is put into a
// script and into a URL, so a crafted address can neither leave the string nor the <script> element. "" when none.
std::string safe_page_query(const std::string& url) {
    const size_t q = url.find('?');
    if (q == std::string::npos) return {};
    const size_t end = std::min(url.find('#', q), url.size());
    std::string out = "?";
    for (size_t i = q + 1; i < end && out.size() < 129; ++i) {
        const char c = url[i];
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '=' || c == '&' || c == '_' || c == '.' || c == '-') out.push_back(c);
    }
    return out.size() > 1 ? out : std::string();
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

// ==================== DPI ====================
// The process is made per-monitor DPI aware (manifest first, this call as a fallback) so Windows no longer
// bitmap-stretches the window on scaled monitors. All DPI APIs newer than Windows 7 are looked up at run time.
namespace dpi {
constexpr UINT kBase = 96;

inline HMODULE user32() { return GetModuleHandleW(L"user32.dll"); }

// Called before any window exists. Per-Monitor V2 (Windows 10 1703), else system-aware. The manifest wins when
// present: the call then fails with access denied, which is ignored.
inline void make_process_aware() {
    using SetCtxFn = BOOL(WINAPI*)(void*);
    if (HMODULE u = user32()) {
        auto set_ctx = reinterpret_cast<SetCtxFn>(reinterpret_cast<void*>(GetProcAddress(u, "SetProcessDpiAwarenessContext")));
        if (set_ctx) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 is the pseudo handle -4.
            if (set_ctx(reinterpret_cast<void*>(static_cast<INT_PTR>(-4)))) return;
            if (GetLastError() == ERROR_ACCESS_DENIED) return;  // already set (manifest)
        }
        using SetAwareFn = BOOL(WINAPI*)();
        auto set_aware = reinterpret_cast<SetAwareFn>(reinterpret_cast<void*>(GetProcAddress(u, "SetProcessDPIAware")));
        if (set_aware) set_aware();
    }
}

inline UINT of_system() {
    using Fn = UINT(WINAPI*)();
    if (HMODULE u = user32()) {
        auto f = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(u, "GetDpiForSystem")));
        if (f) if (UINT d = f()) return d;
    }
    UINT d = kBase;
    if (HDC dc = GetDC(nullptr)) {
        const int v = GetDeviceCaps(dc, LOGPIXELSY);
        if (v > 0) d = static_cast<UINT>(v);
        ReleaseDC(nullptr, dc);
    }
    return d;
}

inline UINT of_window(HWND h) {
    using Fn = UINT(WINAPI*)(HWND);
    if (h) if (HMODULE u = user32()) {
        auto f = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(u, "GetDpiForWindow")));
        if (f) if (UINT d = f(h)) return d;
    }
    return of_system();
}

// Effective DPI of a monitor (shcore, Windows 8.1); the system DPI when unavailable.
inline UINT of_monitor(HMONITOR mon) {
    using Fn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    if (mon) if (HMODULE sh = LoadLibraryW(L"shcore.dll")) {
        auto f = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(sh, "GetDpiForMonitor")));
        UINT dx = 0, dy = 0;
        const bool ok = f && SUCCEEDED(f(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx > 0;
        FreeLibrary(sh);
        if (ok) return dx;
    }
    return of_system();
}

inline int scale(int v, UINT d) { return static_cast<int>(std::lround(static_cast<double>(v) * d / kBase)); }
} // namespace dpi

// ==================== PASSWORDS: EXPORT FILE AND SMALL HELPERS ====================
// Native "save file" dialog for the passwords export (*.csv). Empty path when cancelled or unavailable. The file name the user
// picks stays a UTF-16 path (fs::path) until it is written.
fs::path pick_passwords_export_file(HWND owner) {
    ComPtr<IFileSaveDialog> dlg;
    if (FAILED(CoCreateInstance(__uuidof(FileSaveDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) || !dlg) return {};
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
    const COMDLG_FILTERSPEC types[] = {{L"CSV files (*.csv)", L"*.csv"}, {L"All files", L"*.*"}};
    dlg->SetFileTypes(2, types);
    dlg->SetFileTypeIndex(1);
    dlg->SetDefaultExtension(L"csv");
    dlg->SetFileName(L"perow-passwords.csv");
    dlg->SetTitle(L"Export passwords");
    if (FAILED(dlg->Show(owner))) return {};  // cancelled
    ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(&item)) || !item) return {};
    PWSTR raw = nullptr;
    fs::path out;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) && raw) out = fs::path(std::wstring(raw));
    if (raw) CoTaskMemFree(raw);
    return out;
}

// Writes `data` to `target` so that only the current user can open it: a sibling file is created with a protected ACL that
// holds one entry (the owner) and moved over the target, so the file is owner-only from its first byte, also when `target`
// was there before with a wider ACL. If Windows cannot build that ACL the file gets the default one of its folder.
bool write_private_file_win(const fs::path& target, const std::string& data) {
    const fs::path tmp = target.wstring() + L".tmp";
    DeleteFileW(tmp.c_str());
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE};
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &sd, nullptr)) sa.lpSecurityDescriptor = sd;
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, sd ? &sa : nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (sd) LocalFree(sd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    size_t off = 0;
    while (ok && off < data.size()) {
        DWORD wrote = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - off, 1u << 20));
        if (!WriteFile(h, data.data() + off, chunk, &wrote, nullptr) || wrote == 0) ok = false;
        else off += wrote;
    }
    if (ok && !FlushFileBuffers(h)) ok = false;
    if (!CloseHandle(h)) ok = false;
    if (ok) ok = MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

// Wipes every string of a parsed message (a 2FA secret travels in one).
void wipe_json_secrets_win(passkeys::Json& j) {
    Vault::wipe(j.string);
    for (auto& i : j.items) wipe_json_secrets_win(i);
    for (auto& m : j.members) wipe_json_secrets_win(m.second);
}

// ==================== WINDOW PLACEMENT FILE ====================
// window-placement.ini in the data root: where the main window was when it closed (normal rectangle in workspace
// coordinates, maximized or not, and the DPI it was measured at). Written atomically, read once at start.
struct SavedPlacement {
    RECT rc{0, 0, 0, 0};
    bool maximized = false;
    UINT dpi = dpi::kBase;
    bool valid = false;
};

fs::path placement_file() { return fs::path(UserConfig::data_root_dir()) / "window-placement.ini"; }

void save_window_placement(const WINDOWPLACEMENT& wp, UINT win_dpi) {
    const RECT& r = wp.rcNormalPosition;
    if (r.right - r.left < 200 || r.bottom - r.top < 150) return;
    const bool maximized = wp.showCmd == SW_SHOWMAXIMIZED || (wp.flags & WPF_RESTORETOMAXIMIZED) != 0;  // never "minimized"
    std::ostringstream out;
    out << "left=" << r.left << "\ntop=" << r.top << "\nright=" << r.right << "\nbottom=" << r.bottom
        << "\nmaximized=" << (maximized ? 1 : 0) << "\ndpi=" << win_dpi << "\n";
    const fs::path target = placement_file();
    std::error_code ec;
    const fs::path tmp = target.wstring() + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << out.str();
        if (!f) { f.close(); fs::remove(tmp, ec); return; }
    }
    platform::atomic_replace_file(tmp, target, ec);
    if (ec) fs::remove(tmp, ec);
}

// The saved placement when it exists and still lies on a monitor; otherwise !valid (the default size is used).
SavedPlacement load_window_placement() {
    SavedPlacement sp;
    std::ifstream f(placement_file(), std::ios::binary);
    if (!f) return sp;
    std::string line;
    int got = 0;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || line.size() > 64) continue;
        const std::string k = line.substr(0, eq);
        long v = 0;
        try { v = std::stol(line.substr(eq + 1)); } catch (...) { continue; }
        if (k == "left") { sp.rc.left = v; got |= 1; }
        else if (k == "top") { sp.rc.top = v; got |= 2; }
        else if (k == "right") { sp.rc.right = v; got |= 4; }
        else if (k == "bottom") { sp.rc.bottom = v; got |= 8; }
        else if (k == "maximized") sp.maximized = v != 0;
        else if (k == "dpi" && v >= 48 && v <= 1000) sp.dpi = static_cast<UINT>(v);
    }
    if (got != 15) return sp;
    const long w = sp.rc.right - sp.rc.left, h = sp.rc.bottom - sp.rc.top;
    if (w < 200 || h < 150 || w > 20000 || h > 20000) return sp;
    if (!MonitorFromRect(&sp.rc, MONITOR_DEFAULTTONULL)) return sp;  // that monitor is gone
    sp.valid = true;
    return sp;
}
#include "port_win_part1_ns.inc"  // [2.7.0 port, part 1] helpers of the Linux 2.7.0 features (anonymous namespace)

} // namespace

// ==================== BROWSER WINDOW IMPLEMENTATION ====================
struct BrowserApp::Impl {

    // ==================== WINDOW STATE ====================
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;
    ExtensionsManager extensions;
    AccountSession account;
    std::vector<DownloadItemInfo> downloads;
    ReadingList reading;  // "read later" list (perow://reading/), stored next to bookmarks.tsv

    HWND hwnd = nullptr;
    HWND tabbar = nullptr;
    HWND url_edit = nullptr;
    HWND cmd_edit = nullptr;
    HWND toast_lbl = nullptr;
    HWND engine_lbl = nullptr;  // shown over the page area when WebView2 cannot start
    HFONT icon_font = nullptr;  // Segoe Fluent Icons / Segoe MDL2 Assets (else Segoe UI Symbol): the mono fonts lack the glyphs
    bool icons_fluent = false;  // icon_font is Fluent/MDL2 (Private Use glyphs) and not the Segoe UI Symbol fallback
    std::map<int, std::wstring> btn_glyph;     // glyph each icon button draws with icon_font
    std::map<int, std::wstring> btn_fallback;  // text label for icon buttons whose glyph icon_font cannot draw
    HFONT mono_font = nullptr;
    HFONT bold_font = nullptr;
    HFONT url_font = nullptr;   // address bar: rounder, larger face
    HFONT tab_font = nullptr; HFONT tab_font_active = nullptr;
    HFONT menu_font = nullptr; HFONT menu_key_font = nullptr; HFONT menu_head_font = nullptr;
    int url_text_h = 20;
    // Homebar fits the window: narrower windows hide less-used buttons (they move into the ⋮ menu). The tier comes from
    // the width the bar really needs (layout()), as on Linux. A button's rank is the tier from which it is hidden
    // (0 = never): share and the security badge first, then forward / downloads / command / AI, then home / bookmark /
    // privacy / extensions.
    int homebar_fit_tier = 0;
    static int homebar_fit_rank(int id) {
        if (id == kIdShare || id == kIdSec) return 1;
        if (id == kIdFwd || id == kIdDl || id == kIdCmdBtn || id == kIdAiBtn) return 2;
        if (id == kIdHome || id == kIdBookmark || id == kIdPrivacy || id == kIdExt) return 3;
        return 0;
    }
    std::vector<int> homebar_fit_hidden() const {
        std::vector<int> out;
        for (int id : {kIdShare, kIdSec, kIdFwd, kIdDl, kIdCmdBtn, kIdAiBtn, kIdHome, kIdBookmark, kIdPrivacy, kIdExt}) {
            const int rank = homebar_fit_rank(id);
            if (rank > 0 && rank <= homebar_fit_tier) out.push_back(id);
        }
        return out;
    }
    // Window layout from the rules all ports share (chrome_layout.hpp): tab placement, toolbar order, tab look and
    // sizes per density. Values are scaled to screen pixels.
    chrome::Place tab_place() const { return chrome::place_of(config.beta.get(beta::kTabPosition)); }
    chrome::PlusAt plus_at() const { return chrome::plus_of(config.beta.get(beta::kNewTabButton)); }
    chrome::TabLook look() const { return chrome::tab_look(config.beta.get(beta::kTabStyle)); }
    chrome::Metrics sm() const {
        chrome::Metrics m = chrome::metrics(config.beta.get(beta::kDensity), tab_place());
        for (int* v : {&m.strip_h, &m.toolbar_h, &m.button, &m.address_h, &m.tab_min, &m.tab_max, &m.side_w, &m.pad, &m.gap}) *v = px(*v);
        return m;
    }
    bool strip_vertical() const { return tab_place() == chrome::Place::Left; }
    int cap_row_h() const { return is_fullscreen ? 0 : px(32); }  // caption row with the window buttons (none in full screen)
    int home_bar_h() const { return sm().toolbar_h; }
    int tab_bar_h() const { return sm().strip_h; }
    int tool_y = 0;                    // top of the toolbar row
    std::vector<int> plan_hidden_ids;  // toolbar buttons the reskin's toolbar keeps in the menu
    HBRUSH br_bg = nullptr;
    HBRUSH br_bar = nullptr;
    Chrome col;
    int text_h = 16;
    RECT url_outer{0, 0, 0, 0};
    int hover_btn = 0;
    int hover_tab = -1;
    bool hover_close = false;
    bool hover_speaker = false;
    bool hover_plus = false;
    int strip_scroll = 0;          // horizontal strip: how far the tabs are scrolled (tab_geom clamps it)
    ULONGLONG slide_tick = 0;      // last kTabSlideTimer step
    bool tab_tracking = false;
    bool engine_ok = false;  // the first tab controller exists
    int sec_kind = 0;  // 0 LOCAL, 1 HTTPS, 2 HTTP

    ComPtr<ICoreWebView2Environment> env;
    std::vector<std::unique_ptr<WinTab>> tabs;
    WinTab* cur = nullptr;
    int next_tab_id = 1;
    uint64_t next_udp_serial = 1;  // goudp:// helper sessions, see WinTab::udp_serial
    // "Run a server on this PC" (Driftline): a bundled chatd, stopped with the browser.
    std::shared_ptr<GoUdpProcess> local_chatd;
    std::string local_chatd_addr;  // its goudp:// address once it is up
    uint64_t local_chatd_serial = 0;
    std::string fallback_url = "perow://home/";
    // AI companion (ai_bridge.hpp). Secrets: Windows crypto + DPAPI; declared early, destroyed explicitly in ~BrowserApp.
    passkeys::WinCryptoBackend ai_crypto;
    // Password vault (vault.hpp): the same vault.bin in the data root as the other ports, so a profile is portable. Windows
    // crypto (BCrypt). Locked on start (nothing is ever unlocked by itself) and locked again on quit. Declared before the
    // vault so the vault goes first.
    passkeys::WinCryptoBackend vault_crypto;
    std::unique_ptr<Vault> vault;
    std::unique_ptr<passkeys::DpapiOsSecretStore> ai_os_secret;
    std::unique_ptr<ai::SecretStore> ai_secrets;
    std::unique_ptr<ai::AiService> ai_service;
    std::unique_ptr<ai::AiBridge> ai_bridge;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);  // cleared in WM_DESTROY
    std::string initial_url;
    bool is_fullscreen = false;
    int hover_caption = 0; bool window_active = true; bool caption_tracking = false;
    int pressed_caption = 0;  // caption button under the left press (1 min, 2 max, 3 close), 0 none
    int anim_tab_id = 0;           // WinTab::id of the tab growing in (0 none); see tab_anim_progress
    ULONGLONG anim_start = 0;
    ULONGLONG suggest_anim_start = 0;  // suggestion popup fade-in start (0 none)
    bool is_auto_media_fs = false;
    DWORD saved_style = 0;
    WINDOWPLACEMENT saved_placement{sizeof(WINDOWPLACEMENT)};

    keybinds::Keymap keymap;
    site_modes::Rules site_rules;
    std::string kb_recording;     // action whose new shortcut is being recorded
    std::string tap_pending;      // single modifier pressed on its own ("shift_r"), runs on release
    bool native_find = false;     // let the next Ctrl+F through to WebView2's own find bar
    uint64_t next_download_id = 1;
    std::vector<std::pair<uint64_t, ComPtr<ICoreWebView2DownloadOperation>>> active_downloads;
    WinTab* split = nullptr;      // tab shown in the right half
    int last_web_tab = 0;         // id of the last website tab: target of the start page's extension buttons
    const std::string profile_prefix = port::new_private_profile_prefix();
    int next_profile = 1;
    std::wstring new_profile() { return to_wide(profile_prefix + std::to_string(next_profile++)); }

    // Runs a script in every open page, never in a goudp:// app.
    void run_on_pages(const std::string& js) {
        const std::wstring code = to_wide(js);
        for (auto& t : tabs) if (t->webview && !t->goudp_view) t->webview->ExecuteScript(code.c_str(), nullptr);
    }

    ICoreWebView2* wv() const { return cur ? cur->webview.Get() : nullptr; }
    // The active tab's view when it shows a page, never a goudp:// app: browser scripts must not reach an app.
    ICoreWebView2* page_wv() const { return (cur && !cur->goudp_view) ? cur->webview.Get() : nullptr; }
    std::string& cur_url() { return cur ? cur->url : fallback_url; }

    // ==================== CONSTRUCTOR AND PAGE BOOT FLAGS ====================
    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {
        if (config.bridge_token.empty()) config.bridge_token = UserConfig::new_bridge_token();
        // Installer hand-off (reskins picked in the installer): consumed once, then deleted.
        if (reskin::consume_seed_file(config, UserConfig::data_root_dir())) config.save();
        if (ui_i18n::consume_language_seed(config, UserConfig::data_root_dir())) config.save();
        account = load_account_session(UserConfig::data_root_dir());
        extensions.init(config.extensions_dir());
        keymap.load(UserConfig::data_root_dir());
        site_rules.load(UserConfig::data_root_dir());
        reading.init(bookmarks.storage_dir());
        vault = std::make_unique<Vault>(vault_crypto);  // default path: <data root>/vault.bin, locked
        vault->set_enabled(config.password_manager_enabled);
        init_ai();
    }

    void post_ui(std::function<void()> fn) {
        if (!hwnd) return;
        auto* f = new std::function<void()>(std::move(fn));
        if (!PostMessageW(hwnd, kMsgRunFn, 0, reinterpret_cast<LPARAM>(f))) delete f;  // window gone
    }

    // ---- Invisible browser window for the AI companion (browse_page tool) ----
    // A WebView2 in its own private profile (fresh temp folder: no cookies or logins of the user's tabs), on a window that
    // is never shown, no popups. All WebView2 work runs on the UI thread; the agent thread only waits (with a timeout).
    ComPtr<ICoreWebView2Environment> hidden_env;
    struct HiddenJob {
        std::mutex m;
        std::condition_variable cv;
        bool done = false, ok = false, loaded = false;
        std::string text, err;
        ComPtr<ICoreWebView2Controller> ctrl;
        ComPtr<ICoreWebView2> wv;
        HWND host = nullptr;
        std::string shot;  // PNG path when a picture of the page is wanted
    };
    void hidden_finish(const std::shared_ptr<HiddenJob>& job, bool ok, std::string text, std::string err) {  // UI thread
        {
            std::lock_guard<std::mutex> lk(job->m);
            if (job->done) return;
            job->done = true; job->ok = ok; job->text = std::move(text); job->err = std::move(err);
        }
        if (job->ctrl) { job->ctrl->Close(); job->ctrl.Reset(); }
        job->wv.Reset();
        if (job->host) { DestroyWindow(job->host); job->host = nullptr; }
        job->cv.notify_all();
    }
    void hidden_open(const std::shared_ptr<HiddenJob>& job, const std::string& url, const std::shared_ptr<bool>& ia) {  // UI thread
        // 1280 x 800 CSS pixels: the host window is sized in device pixels, so scale by the DPI the process runs at.
        const UINT host_dpi = dpi::of_system();  // the host sits at 0,0 on the primary monitor
        job->host = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, dpi::scale(1280, host_dpi), dpi::scale(800, host_dpi), nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
        hidden_env->CreateCoreWebView2Controller(
            job->host,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, job, url, ia](HRESULT hr2, ICoreWebView2Controller* c) -> HRESULT {
                    if (!*ia || FAILED(hr2) || !c) { hidden_finish(job, false, "", "the hidden browser could not start"); return S_OK; }
                    job->ctrl = c;
                    c->put_IsVisible(FALSE);
                    c->get_CoreWebView2(&job->wv);
                    if (!job->wv) { hidden_finish(job, false, "", "the hidden browser could not start"); return S_OK; }
                    ComPtr<ICoreWebView2Settings> st;
                    if (SUCCEEDED(job->wv->get_Settings(&st)) && st) {
                        st->put_AreDefaultScriptDialogsEnabled(FALSE);
                        st->put_AreDevToolsEnabled(FALSE);
                    }
                    EventRegistrationToken t1{}, t2{};
                    job->wv->add_NewWindowRequested(
                        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                            [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT { a->put_Handled(TRUE); return S_OK; }).Get(), &t1);
                    job->wv->add_NavigationCompleted(
                        Callback<ICoreWebView2NavigationCompletedEventHandler>(
                            [this, job, ia](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
                                BOOL good = FALSE;
                                a->get_IsSuccess(&good);
                                if (!good) { hidden_finish(job, false, "", "the page could not be loaded"); return S_OK; }
                                if (job->loaded) return S_OK;
                                job->loaded = true;
                                // Let the page's own scripts build the content before reading it.
                                std::thread([this, job, ia] {
                                    Sleep(1800);
                                    post_ui([this, job, ia] { hidden_read(job, ia); });
                                }).detach();
                                return S_OK;
                            }).Get(), &t2);
                    job->wv->Navigate(to_wide(url).c_str());
                    return S_OK;
                }).Get());
    }
    bool render_hidden(const std::string& url, const std::string& shot, std::string& text, std::string& err) {  // agent thread
        auto job = std::make_shared<HiddenJob>();
        job->shot = shot;
        std::shared_ptr<bool> ia = alive;
        post_ui([this, job, url, ia] {
            if (!*ia) { hidden_finish(job, false, "", "the browser is closing"); return; }
            if (hidden_env) { hidden_open(job, url, ia); return; }
            const std::wstring dir = to_wide(config.data_root_dir() + "\\ai-hidden-profile");
            const HRESULT started = CreateCoreWebView2EnvironmentWithOptions(
                nullptr, dir.c_str(), nullptr,
                Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                    [this, job, url, ia](HRESULT hr, ICoreWebView2Environment* e) -> HRESULT {
                        if (!*ia) { hidden_finish(job, false, "", "the browser is closing"); return S_OK; }
                        if (FAILED(hr) || !e) { hidden_finish(job, false, "", "the hidden browser could not start"); return S_OK; }
                        hidden_env = e;  // one private browser process group for all hidden pages (reused)
                        hidden_open(job, url, ia);
                        return S_OK;
                    }).Get());
            if (FAILED(started)) hidden_finish(job, false, "", "the hidden browser could not start");
        });
        std::unique_lock<std::mutex> lk(job->m);
        if (!job->cv.wait_for(lk, std::chrono::seconds(30), [&] { return job->done; })) {
            lk.unlock();
            post_ui([this, job] { hidden_finish(job, false, "", "the page took too long"); });
            err = "the page took too long";
            return false;
        }
        text = job->text; err = job->err;
        return job->ok;
    }
    void hidden_read(const std::shared_ptr<HiddenJob>& job, const std::shared_ptr<bool>& ia) {  // UI thread
        if (!*ia || !job->wv) return;
        LPWSTR src = nullptr;
        std::string final_url;
        if (SUCCEEDED(job->wv->get_Source(&src)) && src) { final_url = to_utf8(src); CoTaskMemFree(src); }
        if (!ai::is_public_http_url(final_url, false)) {
            hidden_finish(job, false, "", "the page redirected to a blocked address");
            return;
        }
        job->wv->ExecuteScript(
            L"(function(){try{return document.body?document.body.innerText:'';}catch(_){return '';}})()",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                [this, job](HRESULT, LPCWSTR json) -> HRESULT {
                    std::string out;
                    passkeys::Json v;
                    if (json && passkeys::json_parse(to_utf8(json), v) && v.is_string()) out = v.string;
                    if (job->shot.empty()) { hidden_finish(job, true, std::move(out), ""); return S_OK; }
                    // Picture of the page: size the view to the page (up to a limit), then capture it as PNG.
                    job->wv->ExecuteScript(
                        L"Math.max(document.documentElement.scrollHeight, document.body?document.body.scrollHeight:0)",
                        Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                            [this, job, out](HRESULT, LPCWSTR hjson) mutable -> HRESULT {
                                int h = 800;
                                if (hjson) { try { h = std::stoi(to_utf8(hjson)); } catch (...) {} }
                                h = std::min(std::max(h, 800), 12000);
                                if (job->ctrl) {
                                    const UINT hd = job->host ? dpi::of_window(job->host) : win_dpi;
                                    RECT rc{0, 0, dpi::scale(1280, hd), dpi::scale(h, hd)};
                                    job->ctrl->put_Bounds(rc);
                                }
                                std::thread([this, job, out]() mutable {
                                    Sleep(600);  // let the page draw at the new size
                                    post_ui([this, job, out]() mutable {
                                        if (!job->wv) return;
                                        IStream* stream = nullptr;
                                        if (FAILED(SHCreateStreamOnFileW(to_wide(job->shot).c_str(), STGM_CREATE | STGM_WRITE, &stream)) || !stream) {
                                            hidden_finish(job, false, "", "could not take a picture of the page");
                                            return;
                                        }
                                        const HRESULT cp = job->wv->CapturePreview(
                                            COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream,
                                            Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                                                [this, job, out, stream](HRESULT hr) mutable -> HRESULT {
                                                    stream->Commit(STGC_DEFAULT);
                                                    stream->Release();
                                                    hidden_finish(job, SUCCEEDED(hr), std::move(out), SUCCEEDED(hr) ? "" : "could not take a picture of the page");
                                                    return S_OK;
                                                }).Get());
                                        if (FAILED(cp)) { stream->Release(); hidden_finish(job, false, "", "could not take a picture of the page"); }
                                    });
                                }).detach();
                                return S_OK;
                            }).Get());
                    return S_OK;
                }).Get());
    }

    void init_ai() {
        const std::string data = config.data_root_dir();
        {  // private profiles of earlier hidden-browser runs
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(data, ec))
                if (e.is_directory(ec) && e.path().filename().string().rfind("ai-hidden-", 0) == 0) std::filesystem::remove_all(e.path(), ec);
        }
        ai_os_secret = std::make_unique<passkeys::DpapiOsSecretStore>(std::filesystem::path(data) / "ai-dpapi");
        ai_secrets = std::make_unique<ai::SecretStore>(ai_crypto, ai_os_secret.get(), data);
        ai_service = std::make_unique<ai::AiService>(*ai_secrets, data);
        ai::BridgeHost h;
        h.toast = [this](const std::string& t) { set_toast(t); };
        h.open_tab = [this](const std::string& u) { open_tab(u, true); };
        h.open_folder = [](const std::string& path) {
            ShellExecuteW(nullptr, L"open", to_wide(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        };
        h.run_on_ui = [this](std::function<void()> fn) { post_ui(std::move(fn)); };
        h.save_config = [this]() { config.save(); };
        h.last_page = [this]() -> std::string {
            for (auto it = tabs.rbegin(); it != tabs.rend(); ++it)
                if ((*it)->url.rfind("http://", 0) == 0 || (*it)->url.rfind("https://", 0) == 0) return (*it)->url;
            return std::string();
        };
        ai_bridge = std::make_unique<ai::AiBridge>(config, account, *ai_service, *ai_secrets, std::move(h));
        ai_service->set_renderer([this](const std::string& url, const std::string& shot, std::string& text, std::string& err) {
            return render_hidden(url, shot, text, err);
        });
    }

    std::string build_user_agent() const {
        return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) " +
               user_agent_product(updater::kHorEyeUsVersion) + " (Theme/" + config.theme_name() + ")";
    }

    std::string build_boot_flags_js() const {
        return "(function(){try{window.__HOREYEUS_VIM_MODE__=" + std::string(config.vim_mode_enabled ? "true" : "false") + ";"
               "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config.auto_fullscreen_videos ? "true" : "false") + ";"
               "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config.smooth_media_playback ? "true" : "false") + ";"
               "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(config.theme_name()) + ";"
               "window.__HOREYEUS_BROWSER__={product:'HorEYEuS',tier:'Unified',version:'" + std::string(updater::kHorEyeUsVersion) + "',theme:window.__HOREYEUS_THEME__,bridge:true};"
               "window.dispatchEvent(new CustomEvent('horeyeus-theme-change',{detail:{theme:window.__HOREYEUS_THEME__}}));}catch(_){}})();" +
               reskin::build_skin_broadcast_js(config);
    }

    // Design pixels -> device pixels: the interface-size setting times the DPI of the window's monitor (96 = 100%).
    // The page content is not scaled here: WebView2 follows the monitor DPI itself (see apply_scale).
    UINT win_dpi = dpi::kBase;
    void update_dpi() { win_dpi = hwnd ? dpi::of_window(hwnd) : dpi::of_system(); if (win_dpi < 48) win_dpi = dpi::kBase; }
    int px(int v) const {
        const double sc = std::clamp(config.ui_scale, 0.75, 2.0);
        return std::max(1, static_cast<int>(std::lround(v * sc * win_dpi / static_cast<double>(dpi::kBase))));
    }

    // ==================== CHROME COLOURS AND FONTS ====================
    // Recolours/refonts the native chrome from the current palette. Safe to call repeatedly.
    void rebuild_chrome() {
        const ThemePalette p = config.palette();
        col.bg = hex_rgb(p.bg, col.bg);         col.bar = hex_rgb(p.bar, col.bar);
        col.panel = hex_rgb(p.panel, col.panel); col.card = hex_rgb(p.card, col.card);
        col.fg = hex_rgb(p.fg, col.fg);         col.muted = hex_rgb(p.muted, col.muted);
        col.border = hex_rgb(p.border, col.border); col.strong = hex_rgb(p.strong, col.strong);
        col.accent = hex_rgb(p.accent, col.accent); col.accent_fg = hex_rgb(p.accent_fg, col.accent_fg);
        col.ok = hex_rgb(p.ok, col.ok);         col.info = hex_rgb(p.info, col.info);
        col.danger = hex_rgb(p.danger, col.danger);
        col.tor = hex_rgb(p.tor, col.tor);       col.on_ok = hex_rgb(p.on_ok, col.on_ok);
        col.on_danger = hex_rgb(p.on_danger, col.on_danger);
        HBRUSH old_bg = br_bg, old_bar = br_bar;
        br_bg = CreateSolidBrush(col.bg);
        br_bar = CreateSolidBrush(col.bar);
        const UINT font_dpi = win_dpi;  // the window's monitor, not the screen DC
        const double sc = std::clamp(config.ui_scale, 0.75, 2.0);
        const int h = -static_cast<int>(std::lround(13.0 * sc * font_dpi / 96.0));
        HFONT old_mono = mono_font, old_bold = bold_font, old_icon = icon_font, old_url = url_font, old_tab = tab_font, old_tab_a = tab_font_active;
        HFONT old_menu = menu_font, old_menu_key = menu_key_font, old_menu_head = menu_head_font;
        mono_font = make_ui_font(h, FW_NORMAL);
        bold_font = make_ui_font(h, FW_BOLD);
        const int big_h = -static_cast<int>(std::lround(15.0 * sc * font_dpi / 96.0));
        const int icon_h = -static_cast<int>(std::lround(18.0 * sc * font_dpi / 96.0));
        url_font = make_face_font(big_h, FW_MEDIUM, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        tab_font = make_face_font(h, FW_MEDIUM, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        tab_font_active = make_face_font(h, FW_SEMIBOLD, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        const int sm_h = -static_cast<int>(std::lround(12.0 * sc * font_dpi / 96.0));
        menu_font = make_face_font(h, FW_NORMAL, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        menu_key_font = make_face_font(sm_h, FW_NORMAL, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        menu_head_font = make_face_font(sm_h, FW_SEMIBOLD, {L"Inter", L"Segoe UI Variable Text", L"Segoe UI"});
        // Segoe Fluent Icons (Windows 11), then Segoe MDL2 Assets (Windows 10): the same codepoints. Without either,
        // Segoe UI Symbol draws the old Unicode glyphs; a glyph that font lacks falls back to a text label.
        icon_font = make_face_font(icon_h, FW_NORMAL, {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"});
        icons_fluent = false;
        btn_fallback.clear();
        btn_glyph.clear();
        if (HDC gdc = GetDC(nullptr)) {
            auto has_glyph = [&](const wchar_t* g) {
                WORD gi = 0xFFFF;
                return icon_font && GetGlyphIndicesW(gdc, g, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) == 1 && gi != 0xFFFF;
            };
            HGDIOBJ prev = SelectObject(gdc, icon_font);
            icons_fluent = has_glyph(L"\xE72B");
            if (!icons_fluent) {
                SelectObject(gdc, prev);
                DeleteObject(icon_font);
                icon_font = CreateFontW(icon_h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Symbol");
                SelectObject(gdc, icon_font);
            }
            struct IconBtn { int id; const wchar_t* fluent; const wchar_t* legacy; const wchar_t* text; };
            const IconBtn icons[] = {{kIdBack, L"\xE72B", L"\x2190", L"<"}, {kIdFwd, L"\xE72A", L"\x2192", L">"},
                                     {kIdReload, L"\xE72C", L"\x21BB", L"R"}, {kIdHome, L"\xE80F", L"\x2302", L"H"},
                                     {kIdDl, L"\xE896", L"\x2193", L"DL"}, {kIdShare, L"\xE72D", L"\x2197", L"SH"},
                                     {kIdTheme, L"\xE713", L"\x2699", L"SET"}, {kIdMenu, L"\xE712", L"\x22EE", L"..."},
                                     {kIdBookmark, L"\xE734", L"\x2606", L"*"}, {kIdPrivacy, L"\xEA18", L"\x2625", L"Priv"},
                                     {kIdExt, L"\xEA86", L"\x29C9", L"Ext"}, {kIdNewTabBtn, L"\xE710", L"+", L"+"},
                                     {kIdAiBtn, L"\xE8BD", L"\x2726", L"AI"}};
            for (const IconBtn& ib : icons) {
                const wchar_t* g = icons_fluent ? ib.fluent : ib.legacy;
                if (has_glyph(g)) btn_glyph[ib.id] = g;
                else btn_fallback[ib.id] = ib.text;
            }
            SelectObject(gdc, prev);
            ReleaseDC(nullptr, gdc);
        }
        if (HDC dc = GetDC(nullptr)) {
            HGDIOBJ o = SelectObject(dc, mono_font);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(dc, &tm)) text_h = tm.tmHeight;
            SelectObject(dc, url_font);
            if (GetTextMetricsW(dc, &tm)) url_text_h = tm.tmHeight;
            SelectObject(dc, o);
            ReleaseDC(nullptr, dc);
        }
        if (hwnd) {
            for (int id : {kIdBack, kIdFwd, kIdReload, kIdHome, kIdUrl, kIdSec, kIdBookmark, kIdDl, kIdShare, kIdPrivacy,
                           kIdCmdBtn, kIdExt, kIdAiBtn, kIdTheme, kIdMenu, kIdToast, kIdCmd, kIdRunCmd, kIdNewTabBtn}) {
                HWND c = GetDlgItem(hwnd, id);
                if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(id == kIdUrl ? url_font : ((id == kIdCmd || id == kIdToast) ? mono_font : bold_font)), TRUE);
            }
            if (engine_lbl) SendMessageW(engine_lbl, WM_SETFONT, reinterpret_cast<WPARAM>(mono_font), TRUE);
        }
        if (old_icon) DeleteObject(old_icon);
        if (old_url) DeleteObject(old_url);
        if (old_tab) DeleteObject(old_tab);
        if (old_tab_a) DeleteObject(old_tab_a);
        if (old_menu) DeleteObject(old_menu);
        if (old_menu_key) DeleteObject(old_menu_key);
        if (old_menu_head) DeleteObject(old_menu_head);
        if (old_bg) DeleteObject(old_bg);
        if (old_bar) DeleteObject(old_bar);
        if (old_mono) DeleteObject(old_mono);
        if (old_bold) DeleteObject(old_bold);
        if (hwnd) {
            InvalidateRect(hwnd, nullptr, TRUE);
            if (tabbar) InvalidateRect(tabbar, nullptr, FALSE);
            for (int id : {kIdBack, kIdFwd, kIdReload, kIdHome, kIdSec, kIdBookmark, kIdDl, kIdShare, kIdPrivacy, kIdCmdBtn,
                           kIdExt, kIdAiBtn, kIdTheme, kIdMenu, kIdRunCmd, kIdNewTabBtn}) {
                if (HWND c = GetDlgItem(hwnd, id)) InvalidateRect(c, nullptr, TRUE);
            }
        }
    }

    void invalidate_tabbar() { if (tabbar) InvalidateRect(tabbar, nullptr, FALSE); }
    // Tabs opened or closed: tabs in the toolbar row change its width, the other strips only repaint.
    void tabs_changed() { if (tab_place() == chrome::Place::Inline) layout(); else invalidate_tabbar(); }
    void invalidate_url() { if (hwnd) InvalidateRect(hwnd, &url_outer, FALSE); }

    // ==================== ADDRESS SUGGESTIONS ====================
    // Suggestions under the address box: past searches, pages, bookmarks and starters in one ranked list
    // (suggest_combined in history_suggest.hpp, the same rule as the start page and Linux). The popup never takes
    // the focus: typing stays in the address box, Up/Down move the highlight, Enter or a click opens one.
    HWND suggest_wnd = nullptr;
    std::vector<Suggestion> suggest_items;
    int suggest_sel = -1;
    std::vector<Suggestion> suggest_local;   // local rows of the text now typed (web rows are merged into these)
    unsigned long long suggest_gen = 0;      // bumped on every change/hide; a web answer of an older one is dropped
    int suggest_row_h() const { return px(36); }

    void hide_suggestions() {
        suggest_items.clear();
        ++suggest_gen;  // a web answer still on its way must not reopen the list
        suggest_sel = -1;
        if (suggest_anim_start && suggest_wnd) { KillTimer(suggest_wnd, kSuggestAnimTimer); suggest_anim_start = 0; }
        if (suggest_wnd && IsWindowVisible(suggest_wnd)) ShowWindow(suggest_wnd, SW_HIDE);
    }

    // Suggestion popup fade (layered alpha 0 -> 255 over kSuggestAnimMs) when it opens; instant when the
    // setting is off or Windows animations are off. Rows refreshing while it is open do not restart it.
    void suggest_anim_step() {
        if (!suggest_wnd) return;
        const ULONGLONG el = suggest_anim_start ? GetTickCount64() - suggest_anim_start : kSuggestAnimMs;
        const double p = ease_out_cubic(static_cast<double>(el) / static_cast<double>(kSuggestAnimMs));
        SetLayeredWindowAttributes(suggest_wnd, 0, static_cast<BYTE>(std::lround(255 * p)), LWA_ALPHA);
        if (el >= kSuggestAnimMs) { KillTimer(suggest_wnd, kSuggestAnimTimer); suggest_anim_start = 0; }
    }

    bool suggestions_shown() const { return suggest_wnd && IsWindowVisible(suggest_wnd) && !suggest_items.empty(); }

    void update_suggestions() {
        if (p2_sugg_changed()) return;  // [sugg] B93: our own inline completion is not a new text (part 2)
        // Only what the user typed: SetWindowText (the browser showing an address) clears EM_GETMODIFY.
        if (!suggest_wnd || !url_edit || GetFocus() != url_edit || !SendMessageW(url_edit, EM_GETMODIFY, 0, 0)) {
            hide_suggestions();
            return;
        }
        const std::string typed = p2_sugg_typed_text();  // without the selected inline completion
        std::vector<SuggestBookmark> marks;
        for (const auto& bm : bookmarks.page_bookmarks()) marks.push_back(SuggestBookmark{bm.url, bm.title});
        suggest_local = suggest_combined(privacy.history(), marks, typed, 8);
        p2_add_keyword_hint(suggest_local, typed);  // [sugg] A97
        if (suggest_local.empty()) hide_suggestions();
        else show_suggestion_rows(suggest_local);
        // Live suggestions from the search provider (setting on, never in Tor mode): fetched off the UI thread;
        // on_web_suggest_done merges them in if this is still the newest text.
        const unsigned long long gen = ++suggest_gen;
        if (!web_suggest_wanted(config, typed) || !should_query_web_suggest(typed, cur && p3_private(cur))) return;  // 2.7.0: some typed text is never sent
        HWND target = hwnd;
        const std::string engine = config.search_engine;
        std::thread([target, gen, typed, engine]() {
            auto* done = new WebSuggestDone{};
            done->gen = gen;
            done->typed = typed;
            done->web = fetch_web_suggestions(engine, typed, 8);
            if (done->web.empty() || !PostMessageW(target, kMsgWebSuggest, 0, reinterpret_cast<LPARAM>(done))) delete done;
        }).detach();
    }

    // Start page search box ("websug:<text>" from a trusted internal page): same fetch, answered with hyWebSug().
    void start_home_web_suggest(WinTab* tab, const std::string& typed) {
        if (!tab || !web_suggest_wanted(config, typed) || !should_query_web_suggest(typed, p3_private(tab))) return;
        HWND target = hwnd;
        const int tab_id = tab->id;
        const std::string engine = config.search_engine;
        std::thread([target, tab_id, typed, engine]() {
            auto* done = new WebSuggestDone{};
            done->tab_id = tab_id;
            done->typed = typed;
            done->web = fetch_web_suggestions(engine, typed, 8);
            if (done->web.empty() || !PostMessageW(target, kMsgWebSuggest, 0, reinterpret_cast<LPARAM>(done))) delete done;
        }).detach();
    }

    void on_web_suggest_done(const WebSuggestDone& d) {
        if (d.web.empty() || !web_suggest_wanted(config, d.typed) || !should_query_web_suggest(d.typed, cur && p3_private(cur))) return;
        if (d.tab_id != 0) {
            WinTab* t = find_tab_id(d.tab_id);
            if (!t || !t->webview || !t->internal_doc || t->goudp_view) return;  // closed, or no longer an internal page
            t->webview->ExecuteScript(to_wide(home_web_suggest_reply_js(d.typed, d.web)).c_str(), nullptr);
            return;
        }
        if (d.gen != suggest_gen || suggest_sel >= 0 || !suggest_wnd || !url_edit || GetFocus() != url_edit ||
            !SendMessageW(url_edit, EM_GETMODIFY, 0, 0)) return;
        if (p2_sugg_typed_text() != d.typed) return;
        const std::vector<Suggestion> merged = suggest_merge_web(suggest_local, d.web, d.typed, 8);
        if (!merged.empty()) show_suggestion_rows(merged);
    }

    void show_suggestion_rows(const std::vector<Suggestion>& rows) {
        suggest_items = rows;
        p2_mark_switch_rows(rows);  // [sugg] B63
        suggest_sel = -1;
        if (!IsWindowVisible(suggest_wnd)) {  // opening
            if (config.suggestion_animation_enabled && client_animations_on()) {
                suggest_anim_start = GetTickCount64();
                SetLayeredWindowAttributes(suggest_wnd, 0, 0, LWA_ALPHA);
                SetTimer(suggest_wnd, kSuggestAnimTimer, 15, nullptr);
            } else {
                SetLayeredWindowAttributes(suggest_wnd, 0, 255, LWA_ALPHA);
            }
        }
        POINT at{url_outer.left, url_outer.bottom + px(2)};
        ClientToScreen(hwnd, &at);
        const int w = std::max<int>(px(240), url_outer.right - url_outer.left);
        const int h = static_cast<int>(suggest_items.size()) * suggest_row_h() + px(2);
        SetWindowPos(suggest_wnd, HWND_TOP, at.x, at.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        const int sr = menu_radius(px(36));
        SetWindowRgn(suggest_wnd, sr > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * sr, 2 * sr) : nullptr, TRUE);
        InvalidateRect(suggest_wnd, nullptr, FALSE);
    }

    void move_suggestion(int delta) {
        if (!suggestions_shown()) return;
        const int n = static_cast<int>(suggest_items.size());
        suggest_sel = suggest_sel < 0 ? (delta > 0 ? 0 : n - 1) : (suggest_sel + delta + n) % n;
        InvalidateRect(suggest_wnd, nullptr, FALSE);
    }

    void pick_suggestion(int index) {
        if (index < 0 || index >= static_cast<int>(suggest_items.size())) return;
        const std::string url = suggest_items[static_cast<size_t>(index)].value;
        const bool to_switch = p2_row_is_switch(static_cast<size_t>(index));
        hide_suggestions();
        SetWindowTextW(url_edit, to_wide(url).c_str());
        if (to_switch && p2_pick_switch(index, url)) return;  // [sugg] B63: the tab that has this page opens
        std::optional<std::string> kw;  // [sugg] A97: the "Search Wikipedia for ..." row expands its keyword
        if (suggest_items[static_cast<size_t>(index)].kind == SuggestKind::Recommended) kw = expand_keyword(parse_keywords(config.search_keywords), url);
        navigate(kw ? *kw : url);
        if (cur && cur->controller) cur->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }

    void paint_suggestions(HDC dc, const RECT& rc) {
        fill_rc(dc, rc, col.panel);
        round_box(dc, rc, menu_radius(px(36)), col.panel, col.border, 1, col.panel);
        const int rh = suggest_row_h();
        for (size_t i = 0; i < suggest_items.size(); ++i) {
            RECT r{rc.left + 1, rc.top + 1 + static_cast<int>(i) * rh, rc.right - 1, rc.top + 1 + static_cast<int>(i + 1) * rh};
            const bool sel = static_cast<int>(i) == suggest_sel;
            if (sel) fill_rc(dc, r, col.card);
            RECT tr{r.left + px(10), r.top, r.right - px(8), r.bottom};
            const Suggestion& it = suggest_items[i];
            // Searches (past and recommended) get a magnifier mark and the muted colour, bookmarks a star (or the
            // site's cached icon). Visited pages show their full link; a titled bookmark its title and then the link.
            const bool search = it.kind == SuggestKind::Past || it.kind == SuggestKind::Recommended;
            std::string text = it.label;
            if (it.kind == SuggestKind::Page && is_history_web_url(it.value)) text = it.value;
            else if (it.kind == SuggestKind::Bookmark && is_history_web_url(it.value) && it.label != it.value)
                text = it.label + "  \xE2\x80\x94  " + it.value;
            HICON bicon = it.kind == SuggestKind::Bookmark ? bm_icon(it.value) : nullptr;
            if (p2_row_is_switch(i)) text += "  \xE2\x80\x94  Switch to tab";  // [sugg] B63
            std::wstring label = search ? L"\x2315  " + to_wide(text)
                                 : (it.kind == SuggestKind::Bookmark && !bicon) ? L"\x2605  " + to_wide(text) : to_wide(text);
            if (bicon) {
                const int is = px(16);
                DrawIconEx(dc, tr.left, (r.top + r.bottom) / 2 - is / 2, bicon, is, is, 0, nullptr, DI_NORMAL);
                tr.left += is + px(8);
            }
            draw_text_rc(dc, label, tr, sel ? col.accent : (search ? col.muted : col.fg), menu_font,
                         DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
    }

    // ==================== THREE-DOTS MENU ====================
    // Three-dots menu: owner-drawn popup in the theme colours, two columns of groups (New / Page / Library on
    // the left; Privacy / Appearance / Settings and help on the right). Each group has a header row, groups are
    // separated by a line, on/off items show a check, shortcuts sit in a right-aligned column. Items post the same
    // WM_COMMAND ids as before, so every action keeps its existing handler.
    struct MenuItem {
        std::wstring label;
        bool active = false;   // check mark
        int cmd = 0;           // 0 on a non-header row = plain info text (not clickable)
        std::wstring keys;     // shortcut text, right-aligned
        std::wstring icon;     // Fluent/MDL2 glyph (drawn only when icon_font is Fluent/MDL2)
        bool header = false;
        int column = 0;
    };
    HWND menu_wnd = nullptr;
    std::vector<MenuItem> menu_rows;
    int menu_hover = -1;
    bool menu_is_ext = false;               // the popup shows the Extensions list (one column, under the puzzle button)
    std::vector<std::string> ext_menu_ids;  // extension id per kIdExtToggleBase + n row
    std::vector<std::string> fill_menu_ids;  // saved-login entry id per kIdMenuFillBase + n row (three-dots menu)
    int menu_cols() const { return menu_is_ext ? 1 : 2; }

    // ==================== EXTENSIONS POPUP ====================
    // Extensions popup (puzzle-piece button): one on/off row per installed extension, then Manage extensions.
    void build_ext_menu() {
        menu_rows.clear();
        ext_menu_ids.clear();
        MenuItem h;
        h.label = L"Extensions";
        h.header = true;
        menu_rows.push_back(h);
        for (const auto& ex : extensions.all()) {
            if (static_cast<int>(ext_menu_ids.size()) > kIdExtToggleMax - kIdExtToggleBase) break;
            MenuItem m;
            m.label = to_wide(ex.name.empty() ? ex.id : ex.name);
            m.active = ex.enabled;
            m.cmd = kIdExtToggleBase + static_cast<int>(ext_menu_ids.size());
            menu_rows.push_back(m);
            ext_menu_ids.push_back(ex.id);
        }
        if (ext_menu_ids.empty()) {
            MenuItem none;
            none.label = L"No extensions installed";
            menu_rows.push_back(none);
        }
        MenuItem h2;
        h2.label = L"";
        h2.header = true;
        menu_rows.push_back(h2);
        MenuItem manage;
        manage.label = L"Manage extensions";
        manage.cmd = kIdMenuExts;
        manage.icon = L"\xE713";
        menu_rows.push_back(manage);
    }

    // Flips one extension from the popup, applies it to the open pages, and keeps the popup open (like the
    // switches in the Linux popover).
    void toggle_extension_row(int row) {
        if (row < 0 || static_cast<size_t>(row) >= ext_menu_ids.size()) return;
        const std::string id = ext_menu_ids[static_cast<size_t>(row)];
        const HoreyeusExtension* ex = extensions.find(id);
        if (!ex) return;
        if (!extensions.set_enabled(id, !ex->enabled)) { set_toast("Extension save failed"); return; }
        if (const HoreyeusExtension* up = extensions.find(id)) {
            const std::wstring js = to_wide(ExtensionsManager::build_live_apply_script(*up));
            for (auto& t : tabs)
                if (t->webview && !t->goudp_view && !t->internal_doc) t->webview->ExecuteScript(js.c_str(), nullptr);
        }
        if (cur_url().rfind("perow://settings", 0) == 0 || cur_url().rfind("perow://extensions", 0) == 0) navigate(cur_url());
        show_menu(true);
    }
    int menu_item_h() const { return px(36); }
    int menu_head_h() const { return px(28); }
    int menu_sep_h() const { return px(9); }
    int menu_col_w() const { return px(320); }
    int menu_gap() const { return px(8); }
    int menu_pad() const { return px(8); }
    // Corner size of the active reskin's controls in screen pixels, or -1 when it has none.
    int corner_px() const { const int r = reskin_control_radius(config); return r < 0 ? -1 : px(r); }
    int menu_radius(int h) const { return std::min(corners::native_radius(config.corner_style, h, corner_px()), px(12)); }
    int ctl_radius(int h) const { return std::min(corners::native_radius(config.corner_style, h, corner_px()), px(8)); }

    // ==================== MENU ITEMS ====================
    void build_menu() {
        menu_rows.clear();
        ctx_actions.clear();  // [2.7.0 port, part 1] rows added by p1_menu_row run through ctx_actions
        int column = 0;
        auto group = [&](const wchar_t* title, int col_index) {
            column = col_index;
            MenuItem h;
            h.label = title;
            h.header = true;
            h.column = column;
            menu_rows.push_back(h);
        };
        auto add = [&](const std::wstring& l, bool on, int cmd, const wchar_t* icon = L"", const std::wstring& shortcut = std::wstring()) {
            MenuItem m;
            m.label = l;
            m.active = on;
            m.cmd = cmd;
            m.icon = icon;
            m.keys = shortcut;
            m.column = column;
            menu_rows.push_back(m);
        };
        // Same groups, order and sentence-case labels as the Linux menu. Left out because this port has no action for
        // them: Duplicate tab, Passkeys, Open PDF, Isolate every new tab, Privacy panel. The two columns
        // replace Linux's scrolling list so the popup fits a laptop screen. Shortcuts show the user's current keys.
        auto keys = [&](const char* action) -> std::wstring {
            const auto list = keymap.combos(action);
            return list.empty() ? std::wstring() : to_wide(keybinds::display(list.front()));
        };
        group(L"New", 0);
        add(L"New tab", false, kIdMenuNewTab, L"\xE710", keys("new_tab"));
        add(L"New isolated tab", false, kIdMenuIsoTab, L"\xE72E", keys("new_iso_tab"));
        add(L"New Tor tab", false, kIdMenuTorTab, L"\xE774", keys("new_tor_tab"));
        add(L"Reopen closed tab", false, kIdMenuReopenTab, L"\xE72C", keys("reopen_tab"));
        add(L"New Window", false, kIdMenuP0NewWindow, L"\xE710", keys("new_window"));
        add(L"Reopen closed window", false, kIdMenuP0ReopenWindow, L"\xE72C", keys("reopen_window"));
        add(L"Recently closed", false, kIdMenuP0Recent, L"\xE81C");

        group(L"Tabs", 0);
        add(L"Tab switcher", false, kIdMenuSwitcher, L"\xE7C4", keys("tab_switcher"));
        add(L"Split screen", split != nullptr, kIdMenuSplit, L"\xE745", keys("split"));
        add(L"Mute tab", is_muted(cur), kIdMenuMute, L"\xE74F", keys("mute"));
        add(L"Pin tab", cur && cur->pinned, kIdMenuPinTab, L"\xE718", keys("pin_tab"));
        add(L"Close tab", false, kIdMenuCloseTab, L"\xE711", keys("close_tab"));

        group(L"Page", 0);
        // Buttons a narrow window hides from the bar stay one click away here.
        {
            std::vector<int> gone = homebar_fit_hidden();
            gone.insert(gone.end(), plan_hidden_ids.begin(), plan_hidden_ids.end());
            if (std::find(gone.begin(), gone.end(), kIdFwd) != gone.end()) add(L"Forward", false, kIdFwd, L"\xE72A");
            if (std::find(gone.begin(), gone.end(), kIdHome) != gone.end()) add(L"Home", false, kIdHome, L"\xE80F");
        }
        const std::string host = PrivacyManager::extract_site_host(cur_url());
        add(L"Bookmark this page", bookmarks.find_equivalent(cur_url()) != nullptr, kIdBookmark, L"\xE734", keys("bookmark"));
        const bool saved = !host.empty() && privacy.is_site_saved(host);
        add(host.empty() ? std::wstring(L"Save site data (open a site first)") : L"Always save data for " + to_wide(host),
            saved, kIdMenuSaveSite, L"\xE72E");
        add(L"Save to reading list", false, kIdMenuSaveReading, L"\xE8F1", keys("read_later"));
        add(L"View page source", false, kIdMenuP0ViewSource, L"\xE943", keys("view_source"));
        add(L"Page info", false, kIdMenuP0PageInfo, L"\xE946");
        add(L"Reader mode", cur && cur->reader, kIdMenuReader, L"\xE736");
        add(L"Find in page", false, kIdMenuFind, L"\xE721", keys("find"));
        add(L"Quick find", false, kIdMenuQuickFind, L"\xE721", keys("palette"));
        add(L"Zoom in", false, kIdMenuZoomIn, L"\xE8A3");
        add(L"Zoom out", false, kIdMenuZoomOut);
        add(L"Reset zoom", false, kIdMenuZoomReset);
        add(L"Print or save as PDF", false, kIdMenuPrint, L"\xE749", keys("print"));
        add(L"Save page as\x2026", false, kIdMenuP0SavePage, L"\xE74E", keys("save_page"));
        add(L"Save as PDF\x2026", false, kIdMenuP0SavePdf, L"\xEA90", keys("save_pdf"));
        if (autoplay_menu_visible())  // [save] A86
            add(autoplay_blocked_here() ? L"Allow autoplay on this site" : L"Block autoplay on this site", false, kIdMenuP0Autoplay);
        add(L"Screenshot\x2026", false, kIdMenuScreenshot, L"\xE722", keys("screenshot_full"));
        add(L"Share page\x2026", false, kIdShare, L"\xE72D");
        fill_menu_ids.clear();
        if (config.password_manager_enabled) {
            // Fill is user-initiated only; several saved logins for this site get one row each (as on Linux).
            const auto choices = fill_choices(cur);
            if (choices.size() < 2) {
                add(L"Fill password on this page", false, kIdMenuFill, L"\xE192");
            } else {
                for (const auto& c : choices) {
                    if (fill_menu_ids.size() > static_cast<size_t>(kIdMenuFillMax - kIdMenuFillBase)) break;
                    add(L"Fill password: " + to_wide(c.second), false, kIdMenuFillBase + static_cast<int>(fill_menu_ids.size()), L"\xE192");
                    fill_menu_ids.push_back(c.first);
                }
            }
        }
        p1_menu_page_rows(column);

        group(L"Library", 0);
        add(L"Bookmarks", false, kIdMenuBm, L"\xE734");
        add(L"Reading list", false, kIdMenuReading, L"\xE8F1");
        add(L"History", false, kIdMenuHistory, L"\xE81C");
        add(L"Set up PEROW", false, kIdMenuSetup, L"\xE713");
        add(L"Import data", false, kIdMenuImport, L"\xE896");
        if (config.password_manager_enabled) {
            add(L"Passwords", false, kIdMenuPasswords, L"\xE72E");
            if (vault && vault->unlocked()) add(L"Lock passwords", false, kIdMenuLockVault, L"\xE72E");
        }
        add(L"Downloads", false, kIdMenuDl, L"\xE896");
        add(L"Notes", false, kIdMenuNotes, L"\xE8A5");
        add(L"PEROW AI", false, kIdMenuAi, L"\xE8BD", keys("ai_panel"));
        add(L"Extensions", false, kIdMenuExts, L"\xE80A");
        add(L"Market", false, kIdMenuMarket, L"\xE719");
        add(L"Forum", false, kIdMenuForum, L"\xE8F2");
        add(account.is_signed_in() ? L"Account (@" + to_wide(account.username) + L")" : std::wstring(L"Account (sign in)"), false, kIdMenuAccount);

        group(L"Privacy", 1);
        add(L"Tor for the whole browser", config.tor_whole_browser, kIdMenuTor, L"\xE774");
        add(L"JavaScript blocker", config.js_blocker_enabled, kIdMenuJs, L"\xE756");
        add(L"Site modes (isolated, Tor, standard)\x2026", false, kIdMenuSiteModes);
        p1_menu_privacy_rows(column);  // site settings, cookie manager, privacy report, forget this site, delete browsing data
        {
            const auto& st = privacy.stats();  // full counts (the bar button shows only the tracker count; no panel on this port)
            add(std::to_wstring(static_cast<unsigned long long>(st.observed_trackers)) + L" trackers seen, " +
                    std::to_wstring(static_cast<unsigned long long>(st.cookie_count)) + L" cookies",
                false, 0);
        }

        group(L"Appearance", 1);
        add(L"Themes and corners", false, kIdMenuThemes, L"\xE790");
        const auto& reskins = beta::presets();
        for (size_t i = 0; i < reskins.size(); ++i) {
            const std::string rid = reskins[i].id;
            if (!config.beta.is_installed(rid)) continue;
            const bool on = config.beta.preset == rid || (rid == "classic" && !config.beta.active());
            add(to_wide(reskin::display_name(rid)), on, kIdMenuReskinBase + static_cast<int>(i));
        }
        add(L"Choose reskins\x2026", false, kIdMenuChooseReskins);
        add(L"Interface size (" + std::to_wstring(static_cast<int>(std::lround(config.ui_scale * 100.0))) + L"%)", false, kIdMenuScale);
        add(L"Language", false, kIdMenuLanguage);
        if (beta::dev_enabled()) add(L"Developer beta layouts", config.beta.active(), kIdMenuBeta);

        group(L"Settings and help", 1);
        add(L"All settings", false, kIdMenuSettings, L"\xE713");
        add(L"View or edit config", false, kIdMenuConfig);
        add(L"Extensions (.pext)", false, kIdMenuExtSettings);
        p1_menu_help_rows(column);  // saved sessions, restore previous session, keyboard shortcuts
        add(L"Documentation", false, kIdMenuDocs, L"\xE897");
        add(L"Contact and support", false, kIdMenuContact);
        add(L"Check for updates", false, kIdMenuUpdates, L"\xE895");
        add(L"Developer tools", false, kIdMenuDevtools, L"\xE756", keys("devtools"));
        add(L"About PEROW " + to_wide(updater::kHorEyeUsVersion), false, kIdMenuAbout);
    }

    // ==================== MENU LAYOUT AND PAINTING ====================
    // Row rectangles (client coordinates) and the popup height.
    void menu_layout(std::vector<RECT>& rects, int& total_h) const {
        rects.clear();
        int y[2] = {menu_pad(), menu_pad()};
        bool first[2] = {true, true};
        for (const MenuItem& m : menu_rows) {
            const int c = m.column ? 1 : 0;
            if (m.header && !first[c]) y[c] += menu_sep_h();
            first[c] = false;
            const int h = m.header ? (m.label.empty() ? px(1) : menu_head_h()) : menu_item_h();
            const int x0 = menu_pad() + c * (menu_col_w() + menu_gap());
            rects.push_back(RECT{x0, y[c], x0 + menu_col_w(), y[c] + h});
            y[c] += h;
        }
        total_h = std::max(y[0], y[1]) + menu_pad();
    }

    // `at`: a context menu whose rows were built by ctx_begin()/ctx_add() is shown at that screen point (one column).
    void show_menu(bool ext = false, const POINT* at = nullptr) {
        if (!menu_wnd || !hwnd) return;
        menu_is_ext = ext || at != nullptr;
        if (at) {}
        else if (ext) build_ext_menu();
        else build_menu();
        std::vector<RECT> rr;
        int h = 0;
        menu_layout(rr, h);
        const int w = menu_pad() * 2 + menu_col_w() * menu_cols() + menu_gap() * (menu_cols() - 1);
        RECT br{};
        int x = 0, y = 0;
        if (at) {
            x = at->x;
            y = at->y;
        } else {
            HWND anchor = GetDlgItem(hwnd, ext ? kIdExt : kIdMenu);
            if (!anchor || !IsWindowVisible(anchor)) anchor = GetDlgItem(hwnd, kIdMenu);
            GetWindowRect(anchor, &br);
            x = br.right - w;
            y = br.bottom + px(4);
        }
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            x = std::clamp<int>(x, mi.rcWork.left, std::max<int>(mi.rcWork.left, mi.rcWork.right - w));
            y = std::clamp<int>(y, mi.rcWork.top, std::max<int>(mi.rcWork.top, mi.rcWork.bottom - h));
        }
        menu_hover = -1;
        hide_suggestions();
        SetWindowPos(menu_wnd, HWND_TOP, x, y, w, h, SWP_SHOWWINDOW);
        const int mr = menu_radius(px(36));
        SetWindowRgn(menu_wnd, mr > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * mr, 2 * mr) : nullptr, TRUE);
        SetForegroundWindow(menu_wnd);
        SetFocus(menu_wnd);
        InvalidateRect(menu_wnd, nullptr, FALSE);
    }

    ULONGLONG menu_closed_at = 0;  // a click on ⋮ while open first deactivates the menu: do not reopen it
    void hide_menu() {
        if (menu_wnd && IsWindowVisible(menu_wnd)) { ShowWindow(menu_wnd, SW_HIDE); menu_closed_at = GetTickCount64(); }
    }

    // Index into menu_rows of the clickable item under the point, or -1.
    int menu_hit(int mx, int my) const {
        std::vector<RECT> rr;
        int h = 0;
        menu_layout(rr, h);
        const POINT pt{mx, my};
        for (size_t i = 0; i < rr.size() && i < menu_rows.size(); ++i)
            if (!menu_rows[i].header && menu_rows[i].cmd != 0 && PtInRect(&rr[i], pt)) return static_cast<int>(i);
        return -1;
    }

    void paint_menu(HDC dc, const RECT& rc) {
        fill_rc(dc, rc, col.panel);
        round_box(dc, rc, menu_radius(px(36)), col.panel, col.border, 1, col.panel);
        std::vector<RECT> rr;
        int total = 0;
        menu_layout(rr, total);
        bool seen[2] = {false, false};
        for (size_t i = 0; i < menu_rows.size() && i < rr.size(); ++i) {
            const MenuItem& it = menu_rows[i];
            const RECT& r = rr[i];
            const int c = it.column ? 1 : 0;
            if (it.header) {
                if (seen[c]) fill_rc(dc, RECT{r.left + px(8), r.top - px(5), r.right - px(8), r.top - px(4)}, col.border);
                if (it.label.empty()) continue;
                seen[c] = true;
                draw_text_rc(dc, it.label, RECT{r.left + px(12), r.top + px(4), r.right - px(8), r.bottom}, col.muted, menu_head_font,
                             DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
                continue;
            }
            seen[c] = true;
            const bool clickable = it.cmd != 0;
            const bool hov = clickable && static_cast<int>(i) == menu_hover;
            if (hov) round_box(dc, r, std::min(corners::native_radius(config.corner_style, r.bottom - r.top, corner_px()), px(8)), col.card, col.card, 1, col.panel);
            if (!it.icon.empty() && icons_fluent && icon_font)
                draw_text_rc(dc, it.icon, RECT{r.left + px(8), r.top, r.left + px(30), r.bottom}, clickable ? col.fg : col.muted, icon_font,
                             DT_CENTER | DT_VCENTER);
            const int check_w = px(24);
            if (it.active)  // check at the right edge (Fluent/MDL2 E73E, else the Unicode check mark)
                draw_text_rc(dc, std::wstring(icons_fluent ? L"\xE73E" : L"\x2713"), RECT{r.right - check_w - px(6), r.top, r.right - px(6), r.bottom},
                             col.fg, icon_font ? icon_font : bold_font, DT_CENTER | DT_VCENTER);
            const int keys_w = it.keys.empty() ? 0 : px(96);
            draw_text_rc(dc, it.label, RECT{r.left + px(36), r.top, r.right - check_w - px(8) - keys_w, r.bottom}, clickable ? col.fg : col.muted,
                         menu_font, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            if (!it.keys.empty())
                draw_text_rc(dc, it.keys, RECT{r.right - check_w - px(8) - keys_w, r.top, r.right - check_w - px(8), r.bottom}, col.muted, menu_key_font,
                             DT_RIGHT | DT_VCENTER);
        }
    }

    // ==================== THEME SYNC, FULLSCREEN AND LAYOUT ====================
    void sync_theme_to_webview() {
        rebuild_chrome();
        layout();
        const std::wstring ua = to_wide(build_user_agent());
        const std::wstring js = to_wide(build_boot_flags_js());
        for (auto& t : tabs) {
            if (!t->webview) continue;
            ComPtr<ICoreWebView2Settings> s;
            if (SUCCEEDED(t->webview->get_Settings(&s)) && s) {
                ComPtr<ICoreWebView2Settings2> s2;
                if (SUCCEEDED(s.As(&s2)) && s2) {
                    // a site with its own user agent keeps it (isolated and Tor tabs never have one)
                    const std::string site_ua = site_ua_for(t->url, private_tab_part0(t.get()));
                    s2->put_UserAgent(site_ua.empty() ? ua.c_str() : to_wide(site_ua).c_str());
                }
            }
            if (!t->goudp_view) t->webview->ExecuteScript(js.c_str(), nullptr);
        }
        refresh_ai_panel_if_stale();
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
            set_toast("Press F11 or Esc to exit full screen");  // [keys] B62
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

    void apply_js_policy(WinTab* t = nullptr) {
        if (!t) t = cur;
        if (!t || !t->webview) return;
        ComPtr<ICoreWebView2Settings> st;
        if (SUCCEEDED(t->webview->get_Settings(&st)) && st) {
            BOOL allow = (t->url.rfind("perow://", 0) == 0) || !config.js_blocker_enabled;
            st->put_IsScriptEnabled(allow);
        }
    }

    // The window moved to a monitor with another DPI (or the user changed the scale): fonts and layout follow the new
    // DPI. The page content is rescaled by WebView2 itself, so the zoom factor is left alone.
    void on_dpi_changed(UINT new_dpi) {
        win_dpi = new_dpi >= 48 ? new_dpi : dpi::kBase;
        hide_menu();
        hide_suggestions();
        rebuild_chrome();
        layout();
        if (hwnd) InvalidateRect(hwnd, nullptr, TRUE);
        invalidate_tabbar();
        if (bmbar) InvalidateRect(bmbar, nullptr, TRUE);
    }

    void apply_scale() {
        for (auto& t : tabs) if (t->controller) t->controller->put_ZoomFactor(config.ui_scale * config.default_zoom);
        rebuild_chrome();
        layout();
    }

    // Page area: the active tab fills it, or shares it with the split tab (not in full screen).
    void place_pages(const RECT& area) {
        const bool two = split && split != cur && !is_fullscreen;
        const LONG mid = (area.left + area.right) / 2;
        for (auto& t : tabs) {
            if (!t->controller) continue;
            RECT r = area;
            if (two && t.get() == split) r.left = mid + px(2);
            else if (two) r.right = mid - px(2);
            t->controller->put_IsVisible((t.get() == cur || (two && t.get() == split)) ? TRUE : FALSE);
            t->controller->put_Bounds(r);
        }
    }

    void layout() {
        if (!hwnd) return;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        int show_chrome = is_fullscreen ? SW_HIDE : SW_SHOW;
        for (int id : {kIdTabBar, kIdBack, kIdFwd, kIdReload, kIdHome, kIdUrl, kIdSec, kIdBookmark, kIdDl, kIdShare, kIdPrivacy,
                       kIdCmdBtn, kIdExt, kIdAiBtn, kIdTheme, kIdMenu, kIdToast, kIdNewTabBtn}) {
            if (HWND c = GetDlgItem(hwnd, id)) ShowWindow(c, show_chrome);
        }
        if (bmbar && is_fullscreen) ShowWindow(bmbar, SW_HIDE);
        int show_cmd = (!is_fullscreen && config.vim_mode_enabled) ? SW_SHOW : SW_HIDE;
        ShowWindow(cmd_edit, show_cmd);
        ShowWindow(GetDlgItem(hwnd, kIdRunCmd), show_cmd);
        if (is_fullscreen) {
            RECT wrc{0, 0, w, h};
            place_pages(wrc);
            return;
        }
        const chrome::Metrics m = sm();
        const chrome::Place place = tab_place();
        const chrome::ToolbarPlan plan = chrome::toolbar_plan(config.beta.get(beta::kToolbar), config.beta.get(beta::kTabPosition),
                                                              config.beta.get(beta::kNewTabButton));
        const int strip_h = m.strip_h, home_h = m.toolbar_h, btn_h = m.button, url_h = m.address_h, gap = px(4);
        const int bot_h = config.vim_mode_enabled ? px(52) : px(24);
        const int cap_h = cap_row_h();  // caption row with the window buttons: everything starts below it
        tool_y = cap_h + (place == chrome::Place::Top ? strip_h : 0);
        const int bm_h = bmbar_height();  // the bookmarks bar sits right under the toolbar row
        const int pages_top = tool_y + home_h + bm_h;
        const int pages_bottom = std::max(pages_top + px(100), h - bot_h - (place == chrome::Place::Bottom ? strip_h : 0));
        const int pages_left = place == chrome::Place::Left ? m.side_w : 0;
        const int by = tool_y + (home_h - btn_h) / 2;
        const int uby = tool_y + (home_h - url_h) / 2;
        if (place == chrome::Place::Top) MoveWindow(tabbar, 0, cap_h, w, strip_h, TRUE);
        else if (place == chrome::Place::Bottom) MoveWindow(tabbar, 0, pages_bottom, w, strip_h, TRUE);
        else if (place == chrome::Place::Left) MoveWindow(tabbar, 0, pages_top, m.side_w, pages_bottom - pages_top, TRUE);

        // Toolbar row in the reskin's order. Buttons the order leaves out, the window is too narrow for, or this port
        // lacks are hidden (the menu still offers them).
        auto id_of = [](chrome::Item it) -> int {
            using I = chrome::Item;
            switch (it) {
                case I::Back: return kIdBack;          case I::Forward: return kIdFwd;
                case I::Reload: return kIdReload;      case I::Home: return kIdHome;
                case I::Security: return kIdSec;       case I::Bookmark: return kIdBookmark;
                case I::Downloads: return kIdDl;       case I::Share: return kIdShare;
                case I::Privacy: return kIdPrivacy;    case I::Command: return kIdCmdBtn;
                case I::Settings: return kIdTheme;     case I::Extensions: return kIdExt;
                case I::Menu: return kIdMenu;          case I::NewTab: return kIdNewTabBtn;
                case I::Ai: return kIdAiBtn;
                default: return 0;
            }
        };
        auto width_of = [&](int id) { return id == kIdSec ? px(92) : id == kIdPrivacy ? px(64) : btn_h; };
        plan_hidden_ids.clear();
        for (chrome::Item it : plan.hidden) if (int id = id_of(it)) plan_hidden_ids.push_back(id);
        const int pad = px(6);
        // Fit by measured width: the bar needs the address bar's smallest width, tabs in the toolbar their smallest
        // share, every button its width and a gap. The lowest tier whose buttons all fit is used; a tier just left needs
        // a little room to spare so a width right on an edge does not flicker.
        {
            auto base_off = [&](int id) {  // off for another reason: share lives in the menu only, downloads show once one exists
                return id == kIdShare || (id == kIdDl && downloads.empty()) || (id == kIdCmdBtn && !config.vim_mode_enabled) ||
                       std::find(plan_hidden_ids.begin(), plan_hidden_ids.end(), id) != plan_hidden_ids.end();
            };
            int fixed_w = 2 * pad;
            int extra[4] = {0, 0, 0, 0};  // extra[r]: width of the rank-r buttons that are in the bar or would come back
            for (const auto& sl : plan.order) {
                if (sl.item == chrome::Item::Address) { fixed_w += px(240) + gap; continue; }
                if (sl.item == chrome::Item::InlineTabs) { fixed_w += px(140) + gap; continue; }
                const int id = id_of(sl.item);
                if (!id || base_off(id)) continue;
                const int rank = homebar_fit_rank(id);
                if (rank > 0) extra[rank] += width_of(id) + gap;
                else fixed_w += width_of(id) + gap;
            }
            int tier = 3;
            for (int t = 0; t <= 3; ++t) {
                int need = fixed_w;
                for (int r = t + 1; r <= 3; ++r) need += extra[r];
                const int spare = t < homebar_fit_tier ? px(16) : 0;
                if (need + spare <= w) { tier = t; break; }
            }
            homebar_fit_tier = tier;
        }
        const std::vector<int> fit_hidden = homebar_fit_hidden();
        auto fit_off = [&](int id) {
            return id == kIdShare || (id == kIdDl && downloads.empty()) ||
                   std::find(fit_hidden.begin(), fit_hidden.end(), id) != fit_hidden.end();
        };
        for (int id : fit_hidden) if (HWND c = GetDlgItem(hwnd, id)) ShowWindow(c, SW_HIDE);
        if (HWND c = GetDlgItem(hwnd, kIdShare)) ShowWindow(c, SW_HIDE);
        if (downloads.empty()) if (HWND c = GetDlgItem(hwnd, kIdDl)) ShowWindow(c, SW_HIDE);
        std::vector<int> placed;
        int fixed = 0, n_fixed = 0;
        for (const auto& sl : plan.order) {
            const int id = id_of(sl.item);
            if (!id || fit_off(id) || (id == kIdCmdBtn && !config.vim_mode_enabled)) continue;
            if (std::find(plan_hidden_ids.begin(), plan_hidden_ids.end(), id) != plan_hidden_ids.end()) continue;
            placed.push_back(id);
            fixed += width_of(id);
            ++n_fixed;
        }
        for (int id : {kIdBack, kIdFwd, kIdReload, kIdHome, kIdSec, kIdBookmark, kIdDl, kIdShare, kIdPrivacy, kIdCmdBtn, kIdTheme, kIdExt,
                       kIdAiBtn, kIdMenu, kIdNewTabBtn}) {
            if (std::find(placed.begin(), placed.end(), id) == placed.end())
                if (HWND c = GetDlgItem(hwnd, id)) ShowWindow(c, SW_HIDE);
        }
        const int n_specials = 1 + (plan.inline_tabs ? 1 : 0);  // address (+ inline tabs); spacers take no gap
        int room = std::max(0, w - 2 * pad - fixed - gap * (n_fixed + n_specials - 1));
        int inline_w = 0;
        if (plan.inline_tabs) {
            inline_w = std::min(chrome::inline_strip_width(tabs.size(), plus_at(), m), room * 55 / 100);
            room -= inline_w;
        }
        int addr_w = std::max(px(100), room), spacer_w = 0;
        if (plan.centered) {
            addr_w = std::max(px(100), std::min(px(760), room));
            spacer_w = std::max(0, (room - addr_w) / 2);
        }
        int x = pad;
        for (const auto& sl : plan.order) {
            if (sl.item == chrome::Item::SpacerLeft || sl.item == chrome::Item::SpacerRight) { x += spacer_w; continue; }
            if (sl.item == chrome::Item::InlineTabs) {
                MoveWindow(tabbar, x, tool_y + (home_h - btn_h) / 2, inline_w, btn_h, TRUE);
                x += inline_w + gap;
                continue;
            }
            if (sl.item == chrome::Item::Address) {
                url_outer = RECT{x, uby, x + addr_w, uby + url_h};
                x += addr_w + gap;
                continue;
            }
            const int id = id_of(sl.item);
            if (std::find(placed.begin(), placed.end(), id) == placed.end()) continue;
            MoveWindow(GetDlgItem(hwnd, id), x, by, width_of(id), btn_h, TRUE);
            x += width_of(id) + gap;
        }
        const int eh = std::min(url_text_h, url_h - px(4));
        MoveWindow(url_edit, url_outer.left + px(12), uby + (url_h - eh) / 2, (url_outer.right - url_outer.left) - px(24) - p1_zoom_reserved(), eh, TRUE);  // [keys] B60: room for the zoom chip
        if (bmbar) {
            if (bm_h > 0) { MoveWindow(bmbar, 0, tool_y + home_h, w, bm_h, TRUE); ShowWindow(bmbar, SW_SHOW); InvalidateRect(bmbar, nullptr, FALSE); }
            else ShowWindow(bmbar, SW_HIDE);
        }

        const int web_h = pages_bottom - pages_top;
        RECT wrc{pages_left, pages_top, w, pages_bottom};
        place_pages(wrc);
        if (engine_lbl) MoveWindow(engine_lbl, pages_left + px(24), pages_top + px(24), std::max(px(100), w - pages_left - 2 * px(24)), std::max(px(40), web_h - 2 * px(24)), TRUE);
        MoveWindow(toast_lbl, px(6), h - bot_h + px(2), w - px(12), px(18), TRUE);
        p1_layout_chrome(pages_left, pages_bottom, w);  // [2.7.0 port, part 1] zoom chip and link bar
        MoveWindow(cmd_edit, px(4), h - px(28), w - px(66), px(24), TRUE);
        MoveWindow(GetDlgItem(hwnd, kIdRunCmd), w - px(58), h - px(28), px(54), px(24), TRUE);
        RECT row{0, 0, w, tool_y + home_h};  // caption row too: its buttons move with the width
        InvalidateRect(hwnd, &row, FALSE);
        invalidate_tabbar();
    }

    // ==================== BADGES AND NAVIGATION ====================
    // Refreshes the security badge, bookmark star and privacy counters for the active tab.
    void update_badges() {
        if (!hwnd) return;
        const std::string& u = cur_url();
        // [fix] security state as on Linux (addrbar::security_state): Driftline / Secure / Local / Not secure
        const addrbar::Security sec = addrbar::security_state(is_goudp_url(u) ? std::string("goudp://") : u, p3_on_error_page(cur));
        sec_kind = (sec == addrbar::Security::Driftline || sec == addrbar::Security::Secure) ? 1 : (sec == addrbar::Security::NotSecure ? 2 : 0);
        SetWindowTextW(GetDlgItem(hwnd, kIdSec), sec == addrbar::Security::Driftline ? L"Driftline"
                                                 : sec == addrbar::Security::Secure ? L"Secure"
                                                 : sec == addrbar::Security::NotSecure ? L"Not secure" : L"Local");
        // [data] an address that differs only by http/https, www., a trailing slash or a #fragment is the same bookmark
        SetWindowTextW(GetDlgItem(hwnd, kIdBookmark), bookmarks.find_equivalent(u) ? L"\x2605" : L"\x2606");
        p2_bmbar_follow();  // [data] bookmarks bar mode "new tab only" follows the shown tab
        // Shield glyph (drawn by draw_item) + the tracker count; the menu shows the full counts. Empty when none seen.
        const auto& st = privacy.stats();
        SetWindowTextW(GetDlgItem(hwnd, kIdPrivacy),
                       st.observed_trackers ? std::to_wstring(static_cast<unsigned long long>(st.observed_trackers)).c_str() : L"");
        for (int id : {kIdSec, kIdBookmark, kIdPrivacy}) InvalidateRect(GetDlgItem(hwnd, id), nullptr, TRUE);
        p1_link_set(std::string());  // [2.7.0 port, part 1] the hovered-link bar belongs to the page that was shown
        p1_zoom_update();
    }

    void toggle_bookmark() {
        const std::string u = cur_url();
        if (!cur || u.empty() || u.rfind("perow://bookmarks", 0) == 0) return;
        if (const PageBookmark* equiv = bookmarks.find_equivalent(u)) {  // [data] B94: removal can be undone
            const std::string gone = equiv->url;  // a copy: the removal changes the list `equiv` points into
            bookmarks.remove_page(gone);
            forget_bookmark_icon(gone);
            bookmarks_changed();
            show_status_toast_action("REMOVED BOOKMARK: " + gone, "Undo", [this]() { undo_bookmark_removal(); });
            return;
        } else {
            bookmarks.add_or_update_page(u, cur->title.empty() ? u : cur->title);
            set_toast("BOOKMARKED: " + u);
            fetch_favicon(cur);  // the page's own icon is stored once it arrives (save_bookmark_icon)
            fetch_missing_bookmark_icons();
        }
        bookmarks_changed();
    }

    void navigate(std::string raw) { navigate_tab(cur, raw); }

    void navigate_tab(WinTab* t, std::string raw) {
        if (!t) return;
        if (t == cur && is_auto_media_fs) set_fullscreen(false, false);
        std::string u = raw=="perow://tor-blocked/"?raw:normalize_url(raw, config);
        p3_note_typed(t, raw, u, p3_from_bar);  // 2.7.0: what the user typed (error page search link, https offer)
        p3_from_bar = false;
        t->pending_internal_doc = u.rfind("perow://",0)==0;
        t->internal_doc = t->internal_doc && t->pending_internal_doc;
        if((config.tor_whole_browser || t->tor) && !t->pending_internal_doc) {
            t->pending_tor_url=u;
            set_toast("Tor blocked (fail-closed): this WebView2 build has no verified per-view SOCKS routing.");
            if (t->webview) t->webview->Stop();
            u="perow://tor-blocked/";t->pending_internal_doc=true;
        }
        t->url = u;
        t->reader = false;
        if (t->pending_internal_doc || is_goudp_url(u)) t->trail.visit(u);  // websites are added once they are really shown
        if (t == cur) { SetWindowTextW(url_edit, to_wide(u).c_str()); update_badges(); }
        invalidate_tabbar();
        if (!t->webview) return;  // controller still being created: setup_tab navigates to t->url
        apply_js_policy(t);
        go_udp_stop(t, false);
        if (is_goudp_url(u)) {
            t->pending_internal_doc = false;
            if (!t->goudp_view) { recreate_view(t, true); return; }  // setup_tab comes back here
            t->udp_serial = next_udp_serial++;
            t->udp_failed = false;
            t->pending_goudp = true;
            t->webview->NavigateToString(to_wide(go_udp_shell_html()).c_str());
            return;
        }
        if (t->goudp_view) { recreate_view(t, false); return; }  // leave the app's WebView2 behind
        if (u.rfind("perow://", 0) == 0) {
            std::string html;
            const bool lang_page = u.find("perow://settings") == 0 || u.find("perow://extensions") == 0;
            if (u.find("perow://settings") == 0) {
                const std::string pick = ui_i18n::lang_from_uri(u);
                if (!pick.empty() && pick != config.ui_language) { config.ui_language = pick; config.save(); }
                const std::string corner = corners::style_from_uri(u);
                if (!corner.empty() && corner != config.corner_style) {
                    config.corner_style = corner; config.save();
                    if (hwnd) RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);  // new corners
                }
            }
            if(u=="perow://tor-blocked/") html=build_tor_blocked_page_html(config);
            else if (p3_serves_page(u) && p3_page(t, u, html)) {}  // 2.7.0 pages: cookies, sessions, page info, site settings, history (dated), ...
            else if (u.find("perow://bookmarks") == 0) { const std::set<std::string> icon_hosts = bookmark_icon_hosts(); html = build_bookmarks_page_html(bookmarks, config, &icon_hosts); }
            else if (u.find("perow://reading") == 0) html = build_reading_page_html(reading, config);
            else if (u.find("perow://market") == 0) html = build_market_page_html(config);
            else if (u.find("perow://forum") == 0) html = build_forum_page_html(config, account);
            else if (u.find("perow://downloads") == 0) html = build_downloads_page_html(downloads, config, UserConfig::path_to_utf8(config.download_folder(platform::downloads_dir())), &p2_dl_live);
            else if (u.find("perow://account") == 0) html = build_account_page_html(account, config);
            else if (u.find("perow://import") == 0) {
                html = build_import_page_html(data_import::detect_profiles(), config, /*vault_available=*/true,
                                              /*vault_unlocked=*/vault && vault->unlocked(), import_status);
                import_status.clear();  // shown once
            }
            else if (u.find("perow://notes") == 0) { ai::notes_page_opened(); html = build_notes_page_html(config); }  // the page now holds what the companion wrote
            else if (u.find("perow://passwords") == 0) {
                // Same page as on Linux. Saved passwords are never written into it (they only leave the vault through "Fill password").
                std::vector<VaultEntry> entries;
                std::string err;
                const bool unlocked = vault && vault->unlocked();
                if (unlocked && !vault->load(entries)) err = "Could not read the vault file.";
                PasswordHealth health;  // reused / weak flags by entry id only, computed here, nothing leaves the process
                if (unlocked && err.empty()) {
                    const VaultHealth vh = vault_health(entries);
                    health.reused = vh.reused_ids;
                    health.weak = vh.weak_ids;
                }
                html = build_passwords_page_html(vault && vault->exists(), unlocked, entries, config, err,
                                                 (unlocked && err.empty()) ? &health : nullptr, config.autofill_profile);
                Vault::wipe(entries);
            }
            else if (u.find("perow://passkeys") == 0) html = build_unavailable_page_html(config, "Passkeys", "Built-in passkeys are not ready on this system yet. Websites can still use the passkeys of your system or a security key.");
            else if (u.find("perow://ai") == 0) html = build_ai_page_html(config, ai_panel::wants_panel_layout(u));
            else if (u.find("perow://reskins") == 0) {
                const std::vector<std::string> import_names = p3_import_names(!config.beta.prompted);  // first-run: offer to bring bookmarks
                html = build_reskins_page_html(config, !config.beta.prompted, import_names.empty() ? nullptr : &import_names);
            }
            else if (u.find("perow://settings") == 0 || u.find("perow://extensions") == 0) {
                std::string tab = "general";
                if (u.find("perow://extensions") == 0) tab = "extensions";
                // ?tab=<id>: any settings section or old tab id (build_settings_page_html maps it to its section).
                static const char* const kTabs[] = {"general", "appearance", "privacy", "browsing", "account", "extensions", "shortcuts",
                                                    "advanced", "themes", "reskins", "corners", "site-modes", "security", "tabs", "beta"};
                const size_t at = u.find("tab=");
                if (at != std::string::npos) {
                    size_t end = at + 4;
                    while (end < u.size() && (std::isalnum(static_cast<unsigned char>(u[end])) || u[end] == '-')) ++end;
                    const std::string want = u.substr(at + 4, end - (at + 4));
                    for (const char* t2 : kTabs) if (want == t2) { tab = want; break; }
                }
                const std::vector<SettingsKeywordRow> keyword_rows = p3_keyword_rows();  // empty = the page lists the built-in keywords
                html = build_settings_page_html(config, extensions, tab, &privacy, account, false, keyword_rows.empty() ? nullptr : &keyword_rows);
            } else {
                // Home for perow://home/ and a bare perow://; any other name is a page that does not exist.
                std::string page_host = u.substr(std::string("perow://").size());
                page_host = page_host.substr(0, page_host.find_first_of("/?#"));
                if (page_host == "home" || page_host.empty()) {
                    const EngagementStats eng_stats = engagement_open_home(config);
                    const std::set<std::string> icon_hosts = bookmark_icon_hosts();
                    // The "bring your data" card lists the browsers found on this PC, unless the user hid the card.
                    const std::vector<std::string> import_names = config.is_home_card_hidden("import")
                        ? std::vector<std::string>() : ui_data::import_browser_names(data_import::detect_profiles());
                    html = build_home_page_html(bookmarks, config, &privacy, account, &extensions.all(), &eng_stats, &icon_hosts,
                                                import_names.empty() ? nullptr : &import_names);
                } else {
                    html = build_load_error_page_html(config, u, "not known: there is no such PEROW page");
                }
            }
            html = finish_builtin_page(html, config, lang_page);
            inline_bookmark_icons(html);  // perow://favicon/?host= has no scheme handler here: inline the cached PNGs
            html.insert(0,"<script>window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m))}}}};</script>");
            // NavigateToString pages have no location.search: hand the (sanitized) query over for the pages that read it.
            if (const std::string pq = safe_page_query(u); !pq.empty())
                html.insert(0, "<script>window.__pageQuery=\"" + pq + "\";</script>");
            t->string_nav = true;
            t->webview->NavigateToString(to_wide(html).c_str());
        } else {
            t->webview->Navigate(to_wide(u).c_str());
        }
    }

    // ==================== GOUDP APP TABS AND LOCAL SERVER ====================
    // Replaces the tab's WebView2: a goudp:// app gets one without browser scripts, and other pages never
    // share one with an app. Callbacks of the old view see a dead `alive` flag and do nothing.
    void recreate_view(WinTab* t, bool goudp) {
        if (!env || !hwnd) return;
        *t->alive = false;
        t->alive = std::make_shared<bool>(true);
        if (t->controller) t->controller->Close();
        t->webview.Reset();
        t->controller.Reset();
        t->goudp_view = goudp;
        t->pending_goudp = false;
        std::shared_ptr<bool> ta = t->alive;
        std::shared_ptr<bool> ia = alive;
        create_controller(t, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, t, ta, ia](HRESULT chr, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (FAILED(chr) || !ctrl) return S_OK;
                    if (!*ia || !*ta) { ctrl->Close(); return S_OK; }
                    setup_tab(t, ctrl);
                    return S_OK;
                }).Get());
    }

    // Isolated tabs get a private WebView2 profile of their own. When the runtime cannot do that, the tab must not open
    // the website in the shared profile as if it were isolated: it shows the start page instead.
    void create_controller(WinTab* t, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* done) {
        if (t->isolated && !t->goudp_view) {
            ComPtr<ICoreWebView2Environment10> e10;
            ComPtr<ICoreWebView2ControllerOptions> opt;
            if (SUCCEEDED(env.As(&e10)) && e10 && SUCCEEDED(e10->CreateCoreWebView2ControllerOptions(&opt)) && opt &&
                SUCCEEDED(opt->put_ProfileName(t->profile.c_str())) && SUCCEEDED(opt->put_IsInPrivateModeEnabled(TRUE)) &&
                SUCCEEDED(e10->CreateCoreWebView2ControllerWithOptions(hwnd, opt.Get(), done)))
                return;
            t->isolated = false;
            t->url = "perow://home/";
            t->finish_opener(nullptr);
            set_toast("Isolated tabs need a newer WebView2 Runtime. Update Microsoft Edge WebView2 and try again.");
        }
        env->CreateCoreWebView2Controller(hwnd, done);
    }

    // Deletes an isolated tab's private profile once no other tab uses it. Its name is never used again, so the folder
    // would stay behind. Skipped while downloads run: they may belong to it.
    void drop_private_profile(WinTab* t) {
        if (!t->isolated || t->goudp_view || !t->webview || !active_downloads.empty()) return;
        for (auto& o : tabs) if (o.get() != t && o->isolated && o->profile == t->profile) return;
        ComPtr<ICoreWebView2_13> view;
        ComPtr<ICoreWebView2Profile> profile;
        ComPtr<ICoreWebView2Profile8> deletable;
        BOOL priv = FALSE;
        if (SUCCEEDED(t->webview.As(&view)) && view && SUCCEEDED(view->get_Profile(&profile)) && profile &&
            SUCCEEDED(profile->get_IsInPrivateModeEnabled(&priv)) && priv && SUCCEEDED(profile.As(&deletable)) && deletable)
            deletable->Delete();
    }

    // Ends the tab's helper: EOF lets it store what is queued (now = kill at once).
    void go_udp_stop(WinTab* t, bool now) {
        if (!t || !t->udp) return;
        t->udp->stop(now);
        t->udp.reset();
        ++t->udp_serial;  // lines still in flight belong to no session now
    }

    void go_udp_feed(WinTab* t, const std::string& kind, const std::string& value) {
        if (!t->webview || !t->goudp_view || !is_goudp_url(t->url)) return;
        t->webview->PostWebMessageAsString(to_wide(kind + " " + value).c_str());
    }

    // A message from the goudp shell page ("goudp " already removed).
    void go_udp_page_message(WinTab* t, const std::string& message) {
        if (!t->goudp_view || !is_valid_goudp_url(t->url)) return;
        const std::string line = go_udp_command_for(message, t->udp ? t->udp->queued() : 0);
        if (line.empty()) return;
        if (line != "READY") {
            if (t->udp) t->udp->write_line(line);
            return;
        }
        if (t->udp || config.tor_whole_browser) return;
        const std::string helper = find_go_file(go_udp_helper_name());
        if (helper.empty()) { go_udp_feed(t, "ERR", "horeyeus-udp.exe is not installed next to the browser."); return; }
        std::error_code ec;
        const std::filesystem::path state = std::filesystem::path(UserConfig::data_root_dir()) / "udp";
        std::filesystem::create_directories(state, ec);
        HWND target = hwnd;
        const int tab_id = t->id;
        const uint64_t serial = t->udp_serial;
        std::string err;
        t->udp = GoUdpProcess::start(helper, goudp_base(t->url), state.string(),
            [target, tab_id, serial](std::string line, bool eof) {
                auto* m = new GoUdpLineMsg{tab_id, serial, std::move(line), eof};
                if (!PostMessageW(target, kMsgGoUdp, 0, reinterpret_cast<LPARAM>(m))) delete m;  // window gone
            }, err);
        if (!t->udp) go_udp_feed(t, "ERR", err);
        else if (const std::string dm = goudp_dm(t->url); !dm.empty()) go_udp_feed(t, "OPEN", dm);  // before the helper's lines
    }

    void local_chatd_start() {
        if (local_chatd && !local_chatd_addr.empty()) {
            copy_text_win32(hwnd, local_chatd_addr);
            set_toast("Your server is running: " + local_chatd_addr + " (address copied)");
            open_tab(local_chatd_addr, true);
            return;
        }
        if (local_chatd) return;  // starting
        const std::string chatd = find_go_file(chatd_name()), app = find_go_file("app.wasm");
        if (chatd.empty() || app.empty()) { set_toast("Driftline server: chatd.exe is not installed next to the browser."); return; }
        std::error_code ec;
        const std::filesystem::path dir = std::filesystem::path(UserConfig::data_root_dir()) / "driftline-local";
        std::filesystem::create_directories(dir, ec);
        HWND target = hwnd;
        const uint64_t serial = ++local_chatd_serial;
        std::string err;
        local_chatd = GoUdpProcess::start_argv(local_chatd_argv(chatd, app, dir.string()),
            [target, serial](std::string line, bool eof) {
                auto* m = new GoUdpLineMsg{-1, serial, std::move(line), eof};
                if (!PostMessageW(target, kMsgLocalChatd, 0, reinterpret_cast<LPARAM>(m))) delete m;
            }, err);
        set_toast(local_chatd ? "Starting your Driftline server..." : "Driftline server: " + err);
    }

    void local_chatd_line(const GoUdpLineMsg& m) {
        if (m.serial != local_chatd_serial || !local_chatd) return;
        if (m.eof) {
            local_chatd.reset();
            if (local_chatd_addr.empty()) set_toast("Driftline server: it stopped before it was up.");
            local_chatd_addr.clear();
            return;
        }
        if (!local_chatd_addr.empty()) return;
        const std::string url = local_chatd_url(m.line);
        if (url.empty()) return;
        local_chatd_addr = url;
        copy_text_win32(hwnd, url);
        set_toast("Your server is running: " + url + " (address copied, share it to invite people)");
        open_tab(url, true);
    }

    // A helper line, on the UI thread.
    void go_udp_line(const GoUdpLineMsg& m) {
        WinTab* t = find_tab_id(m.tab_id);
        if (!t || m.serial != t->udp_serial || !t->udp) return;
        if (m.eof) {
            t->udp.reset();
            if (!t->udp_failed) go_udp_feed(t, "ERR", "The goudp helper stopped.");
            return;
        }
        const auto parsed = go_udp_filter_line(m.line);
        if (!parsed) return;
        t->udp_failed = t->udp_failed || parsed->fatal;
        go_udp_feed(t, parsed->kind, parsed->value);
    }

    // ==================== COMMANDS AND RESKINS ====================
    // Addresses of the open web tabs, for "save browsing data" (none while Tor mode is on, same as Linux).
    std::vector<std::string> open_urls() const {
        std::vector<std::string> urls;
        for (const auto& t : tabs) if (!config.tor_whole_browser && !t->goudp_view && !t->isolated && !t->tor && !t->url.empty()) urls.push_back(t->url);
        return urls;
    }

    // Deletes all cookies, or only those of known tracker domains, in every profile an open tab uses.
    void clear_cookies(bool trackers_only) {
        for (auto& t : tabs) if (t->webview && !t->goudp_view) clear_cookies_of(t->webview.Get(), trackers_only);
    }

    void clear_cookies_of(ICoreWebView2* view, bool trackers_only) {
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> jar;
        if (FAILED(view->QueryInterface(IID_PPV_ARGS(&w2))) || !w2 || FAILED(w2->get_CookieManager(&jar)) || !jar) return;
        if (!trackers_only) { jar->DeleteAllCookies(); return; }
        jar->GetCookies(L"", Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [jar](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                UINT n = 0;
                if (FAILED(hr) || !list || FAILED(list->get_Count(&n))) return S_OK;
                for (UINT i = 0; i < n; ++i) {
                    ComPtr<ICoreWebView2Cookie> c;
                    if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                    LPWSTR domain = nullptr, name = nullptr;
                    c->get_Domain(&domain);
                    c->get_Name(&name);
                    if (PrivacyManager::is_tracker_cookie(domain ? to_utf8(domain) : "", name ? to_utf8(name) : "")) jar->DeleteCookie(c.Get());
                    CoTaskMemFree(domain);
                    CoTaskMemFree(name);
                }
                return S_OK;
            }).Get());
    }

    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") DestroyWindow(hwnd);
        else if (cmd == "s") privacy.save_all_browsing_data(open_urls(), [this](const std::string& st) { set_toast(st); });
        else if (cmd == "rt") {
            run_on_pages(kStripDomTrackersScript);
            clear_cookies(true);
            privacy.remove_trackers({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "rc") {
            run_on_pages(kClearDocCookiesScript);
            clear_cookies(false);  // the page script above cannot see HttpOnly cookies
            privacy.remove_all_cookies({}, [this](const std::string& st) { set_toast(st); });
        } else if (cmd == "isolate" || cmd == "iso") {
            config.isolate_tabs = !config.isolate_tabs;
            config.save();  // [2.7.0 port, part 1] kept for the next start
            set_toast(config.isolate_tabs ? "TAB ISOLATION ON (new tabs get a private profile of their own)" : "TAB ISOLATION OFF");
        } else if (cmd == "tor") {
            config.tor_whole_browser = !config.tor_whole_browser;
            config.save();  // [2.7.0 port, part 1] kept for the next start
            if(config.tor_whole_browser)navigate(cur_url());
            set_toast(config.tor_whole_browser ? "TOR BLOCKED (FAIL-CLOSED): SOCKS routing unavailable in this build" : "TOR MODE OFF");
        } else if (cmd == "js" || cmd == "jsblock") {
            config.js_blocker_enabled = !config.js_blocker_enabled;
            config.save();  // [2.7.0 port, part 1] kept for the next start
            apply_js_policy();
            if (wv() && cur_url().rfind("perow://", 0) != 0) wv()->Reload();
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
            if (cur_url().rfind("perow://", 0) == 0) navigate(cur_url());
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
        } else if (cmd.rfind("engine ", 0) == 0 && cmd.find_first_not_of(' ', 7) != std::string::npos) {  // [fix] :engine <name>
            std::string arg = cmd.substr(cmd.find_first_not_of(' ', 7));
            while (!arg.empty() && std::isspace(static_cast<unsigned char>(arg.back()))) arg.pop_back();
            if (!is_known_engine(arg)) {
                set_toast("Unknown search engine \"" + arg + "\". Known engines: " + known_engines_hint());
            } else {
                std::string eng = arg;
                for (auto& ch : eng) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                config.search_engine = eng;
                config.save();
                set_toast("SEARCH ENGINE -> " + eng);
            }
        } else if (cmd == "b") { toggle_bookmark(); }
        else if (cmd == "bms") navigate("perow://bookmarks/");
        else if (cmd == "home") navigate(config.homepage);
        else if (cmd == "settings") navigate("perow://settings/");
        else if (cmd == "c") {
            ComPtr<ICoreWebView2_13> w13;
            ComPtr<ICoreWebView2Profile> profile;
            ComPtr<ICoreWebView2Profile2> p2;
            if (page_wv() && SUCCEEDED(page_wv()->QueryInterface(IID_PPV_ARGS(&w13))) && w13 && SUCCEEDED(w13->get_Profile(&profile)) && profile &&
                SUCCEEDED(profile.As(&p2)) && p2)
                p2->ClearBrowsingData(COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE,
                                      Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>([](HRESULT) -> HRESULT { return S_OK; }).Get());
            privacy.purge_cache_now();
            set_toast("CACHE PURGED NOW (all cache also auto-deletes on close).");
        }
        else if (cmd == "devtools") {if(wv())wv()->OpenDevToolsWindow();}
        else if (cmd == "cleantrack") {config.strip_tracking_params=!config.strip_tracking_params;config.save();}
        else if (cmd == "tortab" || cmd.rfind("tortab ",0)==0) open_tab(cmd.size()>7?normalize_url(cmd.substr(7),config):"perow://home/",true,true,true);
        else if (cmd == "tiso" || cmd.rfind("tiso ",0)==0) open_tab(cmd.size()>5?normalize_url(cmd.substr(5),config):"perow://home/",true,true);
        else if (cmd == "popups") {config.allow_popups=!config.allow_popups;config.save();set_toast(config.allow_popups?"Pop-up windows allowed":"Pop-up windows blocked");}
        else if (cmd == "split") toggle_split();
        else if (cmd == "reader") toggle_reader_mode();
        else if (cmd == "mute") toggle_mute();
        else if (cmd == "update") check_for_updates();
        else if (!cmd.empty()) navigate(cmd);
    }

    bool vote_in_flight = false;  // one anonymous reskin vote request at a time
    std::string import_status;    // result text of the last import, shown once by the next perow://import/ page

    // Re-renders the visible internal page so it picks up the new look.
    void reload_reskin_pages() {
        for (const char* p : {"perow://home", "perow://settings", "perow://reskins", "perow://extensions",
                              "perow://bookmarks", "perow://reading", "perow://downloads", "perow://history", "perow://account"}) {
            if (cur_url().rfind(p, 0) == 0) { navigate(cur_url()); return; }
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
        if (!code.empty() && config.theme_follows_reskin) config.import_shared_theme(code, true);  // keep colours the user picked
        if (id == "classic" && reskin::theme_is_reskin_theme(config)) config.set_theme_by_name("obsidian");
        config.save();
        sync_theme_to_webview();
        layout();  // tab placement, toolbar order and sizes of the reskin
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
        if (cur_url().rfind("perow://reskins", 0) == 0 || cur_url().rfind("perow://settings", 0) == 0) navigate(cur_url());
    }

    // ==================== TAB TOOLS: READER, MUTE, SPLIT, BACK / FORWARD ====================
    static bool is_web(const WinTab* t) { return t && t->webview && !t->goudp_view && !t->internal_doc && parse_web_address(t->url).valid; }

    // toggle_reader_mode(): article reader first, CSS reader as the fallback -> port_win_part0.inc

    static bool is_muted(const WinTab* t) {
        ComPtr<ICoreWebView2_8> w8;
        BOOL on = FALSE;
        return t && t->webview && SUCCEEDED(t->webview.As(&w8)) && w8 && SUCCEEDED(w8->get_IsMuted(&on)) && on;
    }

    void toggle_mute() { toggle_mute_tab(cur); }
    void toggle_mute_tab(WinTab* t) {
        ComPtr<ICoreWebView2_8> w8;
        if (!t || !t->webview || FAILED(t->webview.As(&w8)) || !w8) return;
        const bool on = !is_muted(t);
        w8->put_IsMuted(on ? TRUE : FALSE);
        set_toast(on ? "Tab muted" : "Tab sound on");
        invalidate_tabbar();
    }

    void set_favicon(WinTab* t, HICON icon) {
        if (t->favicon) DestroyIcon(t->favicon);
        t->favicon = icon;
        invalidate_tabbar();
    }
    void fetch_favicon(WinTab* t) {
        ComPtr<ICoreWebView2_15> w15;
        if (!t || !t->webview || FAILED(t->webview.As(&w15)) || !w15) return;
        LPWSTR uri = nullptr;
        const bool has = SUCCEEDED(w15->get_FaviconUri(&uri)) && uri && *uri;
        CoTaskMemFree(uri);
        if (!has) { set_favicon(t, nullptr); return; }
        std::shared_ptr<bool> ta = t->alive;
        w15->GetFavicon(COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG, Callback<ICoreWebView2GetFaviconCompletedHandler>(
            [this, t, ta](HRESULT hr, IStream* stream) -> HRESULT {
                if (!*ta) return S_OK;
                set_favicon(t, SUCCEEDED(hr) ? icon_from_png(stream, px(16)) : nullptr);
                if (SUCCEEDED(hr) && stream && !t->internal_doc) save_bookmark_icon(t, stream_bytes(stream, 256 * 1024));  // only for a bookmarked site
                return S_OK;
            }).Get());
    }

    void toggle_split() {
        if (split) {
            split = nullptr;
            layout();
            set_toast("Split screen off");
            return;
        }
        if (!cur) return;
        const int i = tab_index(cur);
        WinTab* second = nullptr;
        if (tabs.size() > 1) second = tabs[static_cast<size_t>(i + 1 < static_cast<int>(tabs.size()) ? i + 1 : i - 1)].get();
        else second = open_tab("perow://home/", false);
        p1_split_prepare(second);  // [2.7.0 port, part 1] an unloaded tab loads before it is shown
        split = second;
        layout();
        set_toast("Split screen on. Click the second tab to leave it.");
    }

    // Built-in pages are not in WebView2's own history, so the tab keeps the list; a step between two websites still uses
    // the engine (it restores the scroll position and form contents).
    void go_step(WinTab* t, int step) {
        if (!t || !t->webview) return;
        const std::string from = t->url, to = t->trail.move(step);
        BOOL can = FALSE;
        if (step < 0) t->webview->get_CanGoBack(&can);
        else t->webview->get_CanGoForward(&can);
        const bool web_step = is_web(t) && (to.empty() || parse_web_address(to).valid);
        if (web_step && can) {
            t->native_step = true;
            if (step < 0) t->webview->GoBack();
            else t->webview->GoForward();
        } else if (!to.empty()) {
            t->native_step = true;
            navigate_tab(t, to);
        }
    }

    void reload_tab(WinTab* t) {
        if (!t || !t->webview) return;
        if (is_web(t)) t->webview->Reload();
        else navigate_tab(t, t->url);  // built-in pages are rebuilt, goudp:// apps restart
    }

    // ==================== EXTENSION ACTIONS, UPDATE CHECK, MARKET AND FORUM DATA ====================
    void run_extension_action(const std::string& payload) {
        const port::ExtAction act = port::find_ext_action(payload, extensions.all());
        if (!act.ext) {
            if (!act.error.empty()) set_toast(act.error);
            return;
        }
        const std::string name = act.ext->name;
        WinTab* target = is_web(cur) ? cur : find_tab_id(last_web_tab);
        if (!is_web(target)) { set_toast("Open a website first: " + name + " works on web pages"); return; }
        if (target != cur) select_tab(target);
        target->webview->ExecuteScript(to_wide(act.script).c_str(), nullptr);
        set_toast(name + ": " + act.label);
    }

    void check_for_updates() {
        set_toast("Checking for PEROW updates...");
        std::thread([target = hwnd, manifest = config.update_manifest_url]() {
            auto* text = new std::string(port::run_update_check(manifest));
            if (!PostMessageW(target, kMsgToast, 0, reinterpret_cast<LPARAM>(text))) delete text;  // window gone
        }).detach();
    }

    // "<request id>:<perow://api/__api/...>" from the market or forum page.
    void answer_api_call(WinTab* t, const std::string& payload) {
        const size_t colon = payload.find(':');
        if (colon == std::string::npos || colon > 9 || payload.find_first_not_of("0123456789") != colon) return;
        const port::ApiCall call = port::parse_api_call(payload.substr(colon + 1), config.bridge_token);
        const bool tor = config.tor_whole_browser;  // no verified Tor route on this port: refuse instead of going direct
        std::thread([target = hwnd, tab_id = t->id, id = payload.substr(0, colon), call, tor, origin = account.api_origin, token = account.token,
                     theme = config.theme_name(), root = UserConfig::data_root_dir()]() {
            auto* reply = new ApiReply{tab_id, id, tor ? community::error_json("Tor mode is on and this build cannot route it through Tor.")
                                                       : port::run_api_call(call, origin, token, theme, "", root)};
            if (!PostMessageW(target, kMsgApiReply, 0, reinterpret_cast<LPARAM>(reply))) delete reply;
        }).detach();
    }

    void on_api_reply(const ApiReply& r) {
        WinTab* t = find_tab_id(r.tab_id);
        if (!t || !t->webview || !t->internal_doc) return;  // the page is gone
        t->webview->ExecuteScript(to_wide("window.__hyApiReply&&window.__hyApiReply(" + r.request_id + "," +
                                          ExtensionsManager::js_string_literal(r.json) + ")").c_str(), nullptr);
    }

    // ==================== DOWNLOADS ====================
    DownloadItemInfo* find_download(uint64_t id) {
        for (auto& d : downloads) if (d.id == id) return &d;
        return nullptr;
    }

    void downloads_changed() {
        layout();  // the toolbar button shows once a download exists
        for (auto& t : tabs) if (t->internal_doc && t->url.rfind("perow://downloads", 0) == 0) navigate_tab(t.get(), t->url);
    }

    void start_download(ICoreWebView2DownloadStartingEventArgs* args) {
        ComPtr<ICoreWebView2DownloadOperation> op;
        if (FAILED(args->get_DownloadOperation(&op)) || !op) return;
        LPWSTR uri = nullptr, path = nullptr;
        op->get_Uri(&uri);
        args->get_ResultFilePath(&path);
        const std::string suggested = path ? to_utf8(path) : "";
        // [sugg] B54: the suggested name keeps letters of every alphabet; "../", device names and control characters are made safe.
        std::filesystem::path dest = sugg_safe_download_path(config.download_folder(platform::downloads_dir()), suggested.substr(suggested.find_last_of("\\/") + 1));
        if (config.ask_download_location && !p2_ask_download_path(dest)) {  // [save] "ask where to save each download"; Cancel = no download
            DownloadItemInfo gone;
            gone.id = next_download_id++;
            gone.url = uri ? to_utf8(uri) : "";
            gone.filename = UserConfig::path_to_utf8(dest.filename());  // the row and the toast carry the suggested name
            gone.status = "canceled";
            CoTaskMemFree(uri);
            CoTaskMemFree(path);
            args->put_Cancel(TRUE);
            args->put_Handled(TRUE);
            downloads.push_back(gone);
            downloads_changed();
            set_toast("Download cancelled: " + gone.filename);
            return;
        }
        DownloadItemInfo item;
        item.id = next_download_id++;
        item.url = uri ? to_utf8(uri) : "";
        item.filename = UserConfig::path_to_utf8(dest.filename());
        item.dest_path = UserConfig::path_to_utf8(dest);  // UTF-8, like every other text shown on pages
        CoTaskMemFree(uri);
        CoTaskMemFree(path);
        args->put_ResultFilePath(dest.wstring().c_str());
        args->put_Handled(TRUE);  // the browser has its own downloads page
        downloads.push_back(item);
        active_downloads.emplace_back(item.id, op);
        const uint64_t id = item.id;
        std::shared_ptr<bool> ia = alive;
        EventRegistrationToken token{};
        op->add_BytesReceivedChanged(Callback<ICoreWebView2BytesReceivedChangedEventHandler>(
            [this, ia, id](ICoreWebView2DownloadOperation* o, IUnknown*) -> HRESULT {
                DownloadItemInfo* d = *ia ? find_download(id) : nullptr;
                INT64 got = 0, total = 0;
                if (!d || !o || FAILED(o->get_BytesReceived(&got))) return S_OK;
                o->get_TotalBytesToReceive(&total);
                d->bytes = static_cast<uint64_t>(std::max<INT64>(0, got));
                d->progress = total > 0 ? std::clamp(static_cast<double>(got) / static_cast<double>(total), 0.0, 1.0) : 0.0;
                p2_download_progress(id, got, total);  // [save] live size and speed on the downloads page
                return S_OK;
            }).Get(), &token);
        op->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>(
            [this, ia, id](ICoreWebView2DownloadOperation* o, IUnknown*) -> HRESULT {
                DownloadItemInfo* d = *ia ? find_download(id) : nullptr;
                COREWEBVIEW2_DOWNLOAD_STATE state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
                if (!d || !o || FAILED(o->get_State(&state)) || state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) return S_OK;
                const bool ok = state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
                if (d->status == "downloading") {
                    d->status = ok ? "completed" : "failed: " + p2_download_failure(o);  // [save] the reason, not just "interrupted"
                    if (ok) d->progress = 1.0;
                }
                const bool canceled = d->status == "canceled";
                active_downloads.erase(std::remove_if(active_downloads.begin(), active_downloads.end(),
                                                      [&](const auto& a) { return a.first == id; }), active_downloads.end());
                const DownloadItemInfo finished = *d;
                p2_download_finished(finished, ok && finished.status == "completed", canceled);  // [gaps] B91: toast with "Open", taskbar flash
                downloads_changed();
                return S_OK;
            }).Get(), &token);
        downloads_changed();
        set_toast("Downloading to " + UserConfig::path_to_utf8(dest.parent_path()) + "...");  // [fix] after the destination is chosen
    }

    void cancel_download(const std::string& id) {
        ComPtr<ICoreWebView2DownloadOperation> op;
        for (auto& a : active_downloads) if (std::to_string(a.first) == id) {
            op = a.second;
            if (DownloadItemInfo* d = find_download(a.first)) d->status = "canceled";  // the state change keeps this
        }
        if (op) op->Cancel();
        downloads_changed();
    }

    // ==================== ADDRESSES TYPED BY THE USER ====================
    // A site's saved mode (isolated / Tor / standard) decides how it opens; a site never visited before and without a
    // rule is asked about first. Links, history and bookmarks never ask (same rules as Linux).
    void apply_site_mode(const std::string& mode, const std::string& url) {
        if (!cur) return;
        if (mode != "iso" && mode != "tor") { navigate(url); return; }
        drop_private_profile(cur);
        cur->isolated = true;
        cur->tor = port::tor_after_site_mode(cur->tor, mode);  // stays blocked on this port, never opened directly
        cur->profile = new_profile();
        cur->url = url;
        recreate_view(cur, false);  // the new view opens cur->url
        invalidate_tabbar();
    }

    void navigate_typed_inner(const std::string& raw) {  // the old navigate_typed; navigate_typed (part 2 file) expands keywords first
        const std::string url = normalize_url(raw, config);
        p3_from_bar = true;  // 2.7.0: the https offer (what was typed is kept in g_sugg by navigate_typed)
        const std::string host = is_goudp_url(url) ? std::string() : site_modes::host_of_url(url);
        // The project's own site (account, forum, extensions market) shares the account session with the browser; in an
        // isolated or Tor tab that session is missing, so a site rule or the "how to open" question never applies to it.
        const std::string own_host = site_modes::host_of_url(account.api_origin.empty() ? "https://horeyeus.com" : account.api_origin);
        const bool own_site = !host.empty() && !own_host.empty() && site_modes::base_domain(host) == site_modes::base_domain(own_host);
        if (host.empty() || own_site || config.tor_whole_browser) { navigate(raw); return; }
        const std::string mode = site_rules.mode_for(host);
        if (!mode.empty()) { apply_site_mode(mode, url); return; }
        if (!site_rules.ask || port::host_in_history(host, privacy.history())) { navigate(raw); return; }
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | MF_DISABLED, 0, to_wide("How should " + host + " open?").c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 1, L"&Standard");
        AppendMenuW(m, MF_STRING, 2, L"&Isolated");
        AppendMenuW(m, MF_STRING, 3, L"&Tor");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 4, L"Standard, and do not ask about new sites again");
        POINT at{url_outer.left, url_outer.bottom};
        ClientToScreen(hwnd, &at);
        const int pick = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, at.x, at.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (pick <= 0) return;
        const std::string chosen = pick == 2 ? "iso" : pick == 3 ? "tor" : "std";
        if (pick == 4) site_rules.ask = false;
        site_rules.set(host, chosen);
        site_rules.save(UserConfig::data_root_dir());
        apply_site_mode(chosen, url);
    }

    // ==================== SHORTCUTS ====================
    void show_tab_switcher() {
        HMENU m = CreatePopupMenu();
        for (size_t i = 0; i < tabs.size(); ++i) {
            std::wstring label = to_wide(tabs[i]->title.empty() ? tabs[i]->url : tabs[i]->title);
            if (label.size() > 70) label = label.substr(0, 70) + L"\x2026";
            for (size_t p = 0; (p = label.find(L'&', p)) != std::wstring::npos; p += 2) label.insert(p, L"&");
            AppendMenuW(m, MF_STRING | (tabs[i].get() == cur ? MF_CHECKED : 0), i + 1, label.c_str());
        }
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        const int pick = TrackPopupMenu(m, TPM_RETURNCMD | TPM_CENTERALIGN | TPM_VCENTERALIGN, (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (pick > 0 && static_cast<size_t>(pick) <= tabs.size()) select_tab(tabs[static_cast<size_t>(pick) - 1].get());
    }

    // WebView2 has a find bar of its own: hand it one Ctrl+F.
    void open_find() {
        if (!cur || !cur->controller) return;
        cur->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        native_find = true;
        INPUT in[4] = {};
        const WORD vk[4] = {VK_CONTROL, 'F', 'F', VK_CONTROL};
        for (int i = 0; i < 4; ++i) {
            in[i].type = INPUT_KEYBOARD;
            in[i].ki.wVk = vk[i];
            in[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
        }
        SendInput(4, in, sizeof(INPUT));
    }

    void find_step(bool backwards) {
        if (!native_find) open_find();
        if (backwards) {
            INPUT in[4] = {};
            for (auto& e : in) e.type = INPUT_KEYBOARD;
            in[0].ki.wVk = VK_SHIFT;
            in[1].ki.wVk = VK_RETURN;
            in[2].ki.wVk = VK_RETURN; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
            in[3].ki.wVk = VK_SHIFT; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
            // Shift+Enter moves to the preceding match in WebView2's find bar.
            SendInput(4, in, sizeof(INPUT));
        } else {
            INPUT in[2] = {};
            in[0].type = in[1].type = INPUT_KEYBOARD;
            in[0].ki.wVk = in[1].ki.wVk = VK_RETURN;
            in[1].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(2, in, sizeof(INPUT));
        }
    }

    void open_file_dialog() {
        wchar_t file[MAX_PATH * 4] = {};
        std::wstring filter = L"Files PEROW can show (";
        const auto& endings = open_file::patterns();
        for (size_t i = 0; i < endings.size(); ++i) {
            if (i) filter += L";";
            filter += L"*.";
            filter += to_wide(endings[i]);
        }
        filter += L")";
        filter.push_back(L'\0');
        for (size_t i = 0; i < endings.size(); ++i) {
            if (i) filter += L";";
            filter += L"*.";
            filter += to_wide(endings[i]);
        }
        filter.push_back(L'\0');
        filter += L"All files";
        filter.push_back(L'\0');
        filter += L"*.*";
        filter.push_back(L'\0');
        filter.push_back(L'\0');
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFile = file;
        ofn.nMaxFile = static_cast<DWORD>(sizeof(file) / sizeof(file[0]));
        ofn.lpstrTitle = L"Open file";
        ofn.lpstrFilter = filter.c_str();
        ofn.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (!GetOpenFileNameW(&ofn)) return;
        const std::string path = to_utf8(std::wstring(file));
        if (open_file::showable(path)) open_tab(p3win::file_uri_from_generic_path(to_utf8(fs::path(file).generic_wstring())), true);
        else set_toast("PEROW cannot show this kind of file.");
    }

    void set_zoom(double delta) {
        config.default_zoom = delta == 0 ? 1.0 : std::clamp(config.default_zoom + delta, 0.5, 2.5);
        config.save();
        apply_scale();
        set_toast("Zoom " + std::to_string(static_cast<int>(std::lround(config.default_zoom * 100))) + "%");
    }

    void run_action(const std::string& id) {
        if (id != "ai_panel" && ai_panel_visible()) close_ai_panel();  // any other action takes over from the drop-down
        // actions added in 2.7.0, implemented in port_win_part2.inc (p2_run_action)
        if (id == "tab_search" || id == "new_window" || id == "reopen_window" || id == "move_tab_right" || id == "move_tab_left" ||
            id == "close_window" || id == "quit_app" || id == "hard_reload" || id == "clear_data" || id == "save_offline" ||
            id == "hide_element" || id == "copy_text_link" || id == "print_selection" || id == "copy_markdown" ||
            id == "add_search_keyword" || id == "fill_address") p2_run_action(id);
        else if (id == "tab_switcher") show_tab_switcher();
        else if (id == "new_tab") open_tab(config.new_tab_url(), true);
        else if (id == "new_iso_tab") open_tab("perow://home/", true, true);
        else if (id == "new_tor_tab") open_tab("perow://home/", true, true, true);
        else if (id == "reopen_tab") reopen_closed_tab();
        else if (id == "close_tab") close_tab_guarded(cur);
        else if (id == "pin_tab") toggle_pin_tab(cur);
        else if (id == "palette") toggle_palette();
        else if (id == "read_later") save_current_to_reading_list();
        else if (id == "save_page") save_page_as();  // [save] A56
        else if (id == "page_info") page_info_open();      // port_win_part0.inc
        else if (id == "view_source") view_source_open();  // port_win_part0.inc
        else if (id == "save_pdf") save_page_pdf();  // [save] A65
        // port-check: hidden caret_browsing  (A85: WebView2 has no caret browsing switch; part 0 skips it)
        else if (id == "bookmarks_bar") toggle_bookmarks_bar();
        else if (id == "screenshot") take_screenshot(false);
        else if (id == "screenshot_full") take_screenshot(true);
        else if (id == "ai_panel") toggle_ai_panel();
        else if (id == "next_tab") next_tab(1);
        else if (id == "prev_tab") next_tab(-1);
        else if (id == "focus_url") focus_address();
        else if (id == "reload") reload_tab(cur);
        else if (id == "back") go_step(cur, -1);
        else if (id == "forward") go_step(cur, 1);
        else if (id == "find") open_find();
        else if (id == "find_next") find_step(false);
        else if (id == "find_prev") find_step(true);
        else if (id == "open_file") open_file_dialog();
        else if (id == "reader") toggle_reader_mode();
        else if (id == "home") navigate(config.homepage);
        else if (id == "bookmarks_page") open_page("perow://bookmarks/");
        else if (id == "notes") open_page("perow://notes/");
        else if (id == "reading_list") open_reading_list();
        else if (id == "close_other_tabs") close_other_tabs(cur);
        else if (id == "close_tabs_right") close_tabs_to_the_right(cur);
        else if (id == "duplicate_tab") { if (cur) open_tab(cur->url, true, cur->isolated, cur->tor); }
        else if (id == "copy_address" || id == "copy_clean_address") { const auto copy = id == "copy_address" ? copy_address::plain(cur_url()) : copy_address::clean(cur_url()); if (!copy.text.empty()) copy_text_win32(hwnd, copy.text); set_toast(copy.message); }
        else if (id == "recently_closed") open_page("perow://recently-closed/");
        else if (id == "tabs_page") open_page("perow://tabs/");
        else if (id == "bookmark") toggle_bookmark();
        else if (id == "downloads") open_page("perow://downloads/");
        else if (id == "history") open_page("perow://history/");
        else if (id == "mute") toggle_mute();
        else if (id == "print") { if (wv()) wv()->ExecuteScript(L"window.print()", nullptr); }
        else if (id == "settings") open_page("perow://settings/");
        else if (id == "menu") show_menu();
        else if (id == "split") toggle_split();
        else if (id == "zoom_in") set_zoom(0.1);
        else if (id == "zoom_out") set_zoom(-0.1);
        else if (id == "zoom_reset") set_zoom(0);
        else if (id == "fullscreen") {
            const bool was_auto = is_auto_media_fs;
            set_fullscreen(!is_fullscreen, false);
            if (was_auto) leave_page_fullscreen();
        }
        else if (id == "devtools") { if (page_wv()) page_wv()->OpenDevToolsWindow(); }
        else if (id == "hide_element") p3_start_element_picker();
    }

    void leave_page_fullscreen() {
        if (page_wv()) page_wv()->ExecuteScript(L"try{if(window.__horeyeusExitMediaFs)window.__horeyeusExitMediaFs();}catch(_){}", nullptr);
    }

    void record_shortcut(const std::string& combo) {
        const std::string action = kb_recording;
        kb_recording.clear();
        const std::string note = port::save_recorded_shortcut(action, combo, keymap, UserConfig::data_root_dir());
        if (!note.empty()) set_toast(note);
        if (cur_url().rfind("perow://settings", 0) == 0) navigate(cur_url());
    }

    // Every key press in the window or in a page. True = used up. The action itself runs from the message queue, never
    // inside the page's own key handler (closing a tab there would free the handler that is running).
    bool handle_key(unsigned vk, unsigned scan, bool extended, bool down) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool right_alt = (GetKeyState(VK_RMENU) & 0x8000) != 0, altgr = port::is_altgr(ctrl, right_alt);
        const bool win = ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0;
        auto run = [&](const std::string& action) {
            if (palette_visible() && action != "palette" && action != "tab_search") return;  // no browser shortcut while the palette is open
            const auto& list = keybinds::actions();
            for (size_t i = 0; i < list.size(); ++i) if (action == list[i].id) PostMessageW(hwnd, kMsgAction, i, 0);
        };
        std::string mod;  // a single modifier pressed and released on its own is a shortcut too ("Right Shift")
        if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) mod = scan == 0x36 ? "shift_r" : "shift_l";
        else if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) mod = extended ? "control_r" : "control_l";
        if (!mod.empty()) {
            const std::string pending = tap_pending;
            tap_pending = down && (pending.empty() || pending == mod) && int(ctrl) + int(shift) + int(alt) <= 1 ? mod : "";
            if (down || right_alt || pending != mod) return false;  // right Alt: the Ctrl half of AltGr
            if (!kb_recording.empty()) record_shortcut(mod);
            else run(keymap.action_for(mod));
            return false;
        }
        tap_pending.clear();
        if (!down || altgr) return false;  // AltGr types a character
        if (vk == 'F' && ctrl && native_find) { native_find = false; return false; }
        const std::string key = port::key_name_from_windows_vk(vk);
        if (key.empty()) return false;
        if (!kb_recording.empty()) {
            if (key == "escape") { kb_recording.clear(); set_toast("Shortcut not changed."); return true; }
            record_shortcut(std::string(ctrl ? "ctrl+" : "") + (alt ? "alt+" : "") + (shift ? "shift+" : "") + (win ? "super+" : "") + key);
            return true;
        }
        if (key == "escape" && is_auto_media_fs) { set_fullscreen(false, false); leave_page_fullscreen(); return true; }
        const std::string action = keymap.match(ctrl, alt, shift, win, key);
        if (action.empty()) return false;
        run(action);
        return true;
    }

    // ==================== PASSWORDS ====================
    // The address a website tab really shows (the engine's own value, not the tab's label); "" for built-in pages.
    std::string tab_web_uri(WinTab* t) const {
        if (!t || !t->webview) return {};
        LPWSTR src = nullptr;
        std::string u;
        if (SUCCEEDED(t->webview->get_Source(&src)) && src) u = to_utf8(src);
        if (src) CoTaskMemFree(src);
        return u;
    }

    // The saved logins of the site this tab shows, as {entry id, label}: only with the manager on, the vault unlocked and an
    // https website in a normal tab (never a perow:// page or a goudp app). Usernames are shortened for the label; no password.
    std::vector<std::pair<std::string, std::string>> fill_choices(WinTab* t) {
        std::vector<std::pair<std::string, std::string>> out;
        if (!config.password_manager_enabled || !vault || !vault->unlocked() || !t || !t->webview || t->internal_doc || t->goudp_view) return out;
        const std::string uri = tab_web_uri(t);
        if (uri.rfind("https://", 0) != 0) return out;
        std::vector<VaultEntry> fills = vault->for_host(Vault::normalize_host(uri));
        for (const auto& e : fills)
            out.emplace_back(e.id, e.username.empty() ? std::string("(no username)") : passkeys::sanitize_display_text(e.username, 40));
        Vault::wipe(fills);
        return out;
    }

    // "Fill password": https only, vault unlocked, exact host, the entry the user picked (or the first one for this host). Runs
    // only on a user action (menu or page context menu); the script checks the host again inside the page.
    void fill_password(WinTab* t, const std::string& entry_id) {
        if (!config.password_manager_enabled) { set_toast("Password Manager is turned off."); return; }
        if (!t || !t->webview || t->internal_doc || t->pending_internal_doc || t->goudp_view || t->udp) return;  // never a built-in page or an app
        const std::string uri = tab_web_uri(t);
        if (uri.rfind("https://", 0) != 0) { set_toast("Passwords are only filled on https pages."); return; }
        if (!vault || !vault->unlocked()) {
            set_toast("Unlock your passwords first.");
            open_tab("perow://passwords/", true);
            return;
        }
        const std::string host = Vault::normalize_host(uri);
        std::vector<VaultEntry> matches = vault->for_host(host);
        std::string script;
        for (const auto& e : matches) {
            if (entry_id.empty() || e.id == entry_id) {
                script = build_vault_fill_script(host, e.username, e.password);
                break;
            }
        }
        Vault::wipe(matches);
        if (script.empty()) { set_toast("No saved password for " + (host.empty() ? std::string("this site") : host)); return; }
        std::wstring wide = to_wide(script);
        Vault::wipe(script);
        std::shared_ptr<bool> ta = t->alive;
        t->webview->ExecuteScript(wide.c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this, ta](HRESULT, LPCWSTR result) -> HRESULT {
                if (!*ta) return S_OK;
                const std::string r = result ? to_utf8(result) : std::string();
                set_toast(r == "\"ok\"" ? "PASSWORD FILLED"
                          : r == "\"nofield\"" ? "No password field found on this page."
                                               : "Password not filled.");
                return S_OK;
            }).Get());
        SecureZeroMemory(&wide[0], wide.size() * sizeof(wchar_t));
    }

    // True for an http(s) website in a normal tab, with address autofill on and an address saved (never a built-in page or a goudp app).
    bool address_fill_available(WinTab* t) {
        if (!config.autofill_enabled || config.autofill_profile.empty() || !t || !t->webview || t->internal_doc || t->goudp_view || t->udp) return false;
        const std::string uri = tab_web_uri(t);
        return uri.rfind("https://", 0) == 0 || uri.rfind("http://", 0) == 0;
    }

    // "Fill address form": only on request, only on a web page, only with address autofill on and a saved address.
    void fill_address(WinTab* t) {
        if (!address_fill_available(t)) return;
        std::wstring wide = to_wide(autofill_fill_js(config.autofill_profile));
        std::shared_ptr<bool> ta = t->alive;
        t->webview->ExecuteScript(wide.c_str(), Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [this, ta](HRESULT, LPCWSTR result) -> HRESULT {
                if (!*ta) return S_OK;
                const std::string n = result ? to_utf8(result) : std::string();
                const bool has = !n.empty() && n != "null" && n != "0";
                set_toast(has ? "Filled " + n + (n == "1" ? " field" : " fields") + " from your address" : std::string("No address fields found on this page."));
                return S_OK;
            }).Get());
        SecureZeroMemory(&wide[0], wide.size() * sizeof(wchar_t));
    }

    // Adds "Fill password ..." to the page's own context menu (WebView2 ContextMenuRequested), after a separator. Only for
    // https websites in a normal tab and with the manager on; a built-in page or a goudp app never gets it.
    void add_fill_context_items(WinTab* t, ICoreWebView2ContextMenuRequestedEventArgs* args) {
        if (!t || !args || !t->webview || t->internal_doc || t->goudp_view || t->udp) return;
        const bool want_pw = config.password_manager_enabled && tab_web_uri(t).rfind("https://", 0) == 0;
        const bool want_addr = address_fill_available(t);
        if (!want_pw && !want_addr) return;
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2Environment> wenv;
        ComPtr<ICoreWebView2Environment9> env9;
        if (FAILED(t->webview.As(&w2)) || !w2 || FAILED(w2->get_Environment(&wenv)) || !wenv || FAILED(wenv.As(&env9)) || !env9) return;
        ComPtr<ICoreWebView2ContextMenuItemCollection> items;
        if (FAILED(args->get_MenuItems(&items)) || !items) return;
        UINT32 count = 0;
        items->get_Count(&count);
        std::vector<std::pair<std::string, std::string>> choices;
        if (want_pw) {
            choices = fill_choices(t);
            if (choices.size() < 2) choices = {{std::string(), std::string()}};  // one entry: locked, no login yet, or a single login
        }
        {
            ComPtr<ICoreWebView2ContextMenuItem> sep;
            if (SUCCEEDED(env9->CreateContextMenuItem(L"", nullptr, COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR, &sep)) && sep)
                items->InsertValueAtIndex(count++, sep.Get());
        }
        std::shared_ptr<bool> ta = t->alive;
        for (const auto& c : choices) {
            ComPtr<ICoreWebView2ContextMenuItem> item;
            const std::wstring label = c.first.empty() ? std::wstring(L"Fill password on this page") : L"Fill password: " + to_wide(c.second);
            if (FAILED(env9->CreateContextMenuItem(label.c_str(), nullptr, COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND, &item)) || !item) continue;
            EventRegistrationToken tok{};
            item->add_CustomItemSelected(Callback<ICoreWebView2CustomItemSelectedEventHandler>(
                [this, t, ta, id = c.first](ICoreWebView2ContextMenuItem*, IUnknown*) -> HRESULT {
                    if (*ta) fill_password(t, id);
                    return S_OK;
                }).Get(), &tok);
            items->InsertValueAtIndex(count++, item.Get());
        }
        if (want_addr) {
            ComPtr<ICoreWebView2ContextMenuItem> item;
            if (SUCCEEDED(env9->CreateContextMenuItem(L"Fill address form", nullptr, COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND, &item)) && item) {
                EventRegistrationToken tok{};
                item->add_CustomItemSelected(Callback<ICoreWebView2CustomItemSelectedEventHandler>(
                    [this, t, ta](ICoreWebView2ContextMenuItem*, IUnknown*) -> HRESULT {
                        if (*ta) fill_address(t);
                        return S_OK;
                    }).Get(), &tok);
                items->InsertValueAtIndex(count++, item.Get());
            }
        }
    }

    // After a change to the vault the open passwords pages show it.
    void reload_password_tabs() {
        for (const auto& t : tabs)
            if (t->url.rfind("perow://passwords", 0) == 0) navigate_tab(t.get(), "perow://passwords/");
    }

    // The "Password Manager" extension switch (Settings / Extensions). Off also locks the vault; the vault file is not touched.
    void toggle_password_manager() {
        config.password_manager_enabled = !config.password_manager_enabled;
        config.save();
        if (vault) vault->set_enabled(config.password_manager_enabled);
        set_toast(config.password_manager_enabled ? "PASSWORD MANAGER ON" : "PASSWORD MANAGER OFF");
        for (const auto& t : tabs) {
            if (t->url.rfind("perow://passwords", 0) == 0) navigate_tab(t.get(), "perow://passwords/");
            else if (t->url.rfind("perow://extensions", 0) == 0 || t->url.rfind("perow://settings", 0) == 0)
                navigate_tab(t.get(), "perow://extensions/");
        }
    }

    // Actions of perow://passwords (vault_create/unlock/lock/add/update/delete). The caller has checked the bridge token and
    // the source page. Master passwords and passwords are wiped after use; toasts carry no secret.
    void handle_vault_message(const std::string& msg) {
        if (!vault || msg.size() > 16 * 1024) return;
        if (!config.password_manager_enabled) { set_toast("Password Manager is turned off."); return; }
        const size_t colon = msg.find(':');
        if (colon == std::string::npos) return;
        const std::string action = msg.substr(0, colon);
        std::vector<std::string> args;
        for (size_t start = colon + 1; args.size() < 4;) {
            const size_t amp = msg.find('&', start);
            args.push_back(page_actions::url_decode(msg.substr(start, amp == std::string::npos ? amp : amp - start)));
            if (amp == std::string::npos) break;
            start = amp + 1;
        }
        args.resize(4);
        std::string err, done;
        if (action == "vault_create") { err = vault->create(args[0]); done = "PASSWORD VAULT CREATED"; }
        else if (action == "vault_unlock") { err = vault->unlock(args[0]); done = "PASSWORDS UNLOCKED"; }
        else if (action == "vault_lock") { vault->lock(); done = "PASSWORDS LOCKED"; }
        else if (action == "vault_add") { err = vault->add(args[0], args[1], args[2]); done = "PASSWORD SAVED"; }
        else if (action == "vault_update") { err = vault->update(args[0], args[1], args[2], args[3]); done = "PASSWORD UPDATED"; }
        else if (action == "vault_delete") { err = vault->remove(args[0]); done = "PASSWORD DELETED"; }
        else { for (auto& a : args) Vault::wipe(a); return; }
        for (auto& a : args) Vault::wipe(a);
        set_toast(err.empty() ? done : err);
        reload_password_tabs();
    }

    // totp-refresh: / totp-set: / vault-export of perow://passwords. Two-factor secrets stay out of logs, page HTML and toasts;
    // every copy is wiped. `msg` is wiped here.
    void handle_vault_secret_message(WinTab* tab, std::string& msg) {
        if (!vault || !config.password_manager_enabled || !vault->unlocked()) {
            if (msg != "vault-export" && msg.rfind("totp-refresh:", 0) == 0) return;  // a code request simply gets no answer
            set_toast("Unlock the vault first.");
            Vault::wipe(msg);
            return;
        }
        if (msg == "vault-export") {
            std::vector<VaultEntry> all;
            if (!vault->load(all)) { set_toast("The vault could not be read."); return; }
            std::string csv = export_vault_csv(all);
            Vault::wipe(all);
            const fs::path picked = pick_passwords_export_file(hwnd);
            if (!picked.empty())
                set_toast(write_private_file_win(picked, csv) ? "Passwords exported (plain text, keep the file safe)." : "The passwords could not be exported.");
            Vault::wipe(csv);
            return;
        }
        const bool setting = msg.rfind("totp-set:", 0) == 0;
        if (msg.size() > 2048) { Vault::wipe(msg); return; }
        passkeys::Json j;
        std::string id, secret;
        const bool parsed = passkeys::json_parse(msg.substr(setting ? 9 : 13), j, 4) && j.is_object();
        if (parsed) {
            const passkeys::Json* ji = j.find("id");
            if (ji && ji->is_string()) id = ji->string;
            if (setting) if (const passkeys::Json* js = j.find("secret")) if (js->is_string()) secret = js->string;
        }
        wipe_json_secrets_win(j);
        Vault::wipe(msg);
        if (id.empty() || id.size() > 128) { Vault::wipe(secret); return; }
        if (!setting) {
            std::string code = vault->totp_now(id, static_cast<int64_t>(std::time(nullptr)));
            std::string js = code.empty() ? std::string() : build_totp_code_js(id, code, totp_seconds_left(std::time(nullptr)));
            Vault::wipe(code);
            if (!js.empty() && tab && tab->webview) tab->webview->ExecuteScript(to_wide(js).c_str(), nullptr);
            Vault::wipe(js);
            return;
        }
        if (secret.size() > 1024) { Vault::wipe(secret); return; }
        const bool ok = vault->set_totp(id, secret);
        const bool removing = secret.empty();
        Vault::wipe(secret);
        set_toast(ok ? (removing ? "2FA SECRET REMOVED" : "2FA SECRET SAVED")
                     : "NOT A VALID 2FA SECRET (only 6-digit, 30 s codes are supported)");
        reload_password_tabs();
    }

    // import_csv: of perow://import: the page read the file itself and posts its text (url-encoded). Needs the vault unlocked.
    void handle_import_csv(WinTab* tab, std::string& msg) {
        std::string csv = page_actions::url_decode(msg.substr(11));
        Vault::wipe(msg);
        const data_import::ImportResult res = data_import::apply_passwords_csv(csv, vault.get());
        Vault::wipe(csv);
        const std::string summary = data_import::summarize(res);
        set_toast(summary);
        import_status = summary;  // shown once by the import page loaded next
        navigate_tab(tab, "perow://import/" + safe_page_query(tab->url));  // keeps ?from=setup
    }

    // ==================== PAGE MESSAGE BRIDGE ====================
    // Split screen: `tab` is the half that sent the message, not always the active tab. Replies load there.
    void handle_message(WinTab* tab, std::string msg, const std::string& source) {
        if(!tab)return;
        if(msg.size()>24*1024*1024)return;
        const std::string prefix="@internal:"+config.bridge_token+":";
        std::string allowedProj=origin_of_win(account.api_origin.empty()?"https://horeyeus.com":account.api_origin);
        bool trusted=tab->internal_doc && source=="about:blank" && msg.rfind(prefix,0)==0;
        if(trusted)msg.erase(0,prefix.size());
        else if(msg=="open_cmd") {if(config.vim_mode_enabled)SetFocus(cmd_edit);return;}
        else if(msg=="media_fs:enter") {
            if(tab==cur && config.auto_fullscreen_videos && !tab->internal_doc && cur_url().rfind("perow://",0)!=0) set_fullscreen(true,true);
            return;
        } else if(msg=="media_fs:exit") {
            if(tab==cur && is_auto_media_fs) set_fullscreen(false,false);
            return;
        } else if(msg.rfind("resources:",0)==0) {
            const auto hosts=port::parse_resource_hosts(msg);
            if(!hosts.empty()) {privacy.observe_third_party_hosts(hosts);p3_note_blocked(tab,hosts);update_badges();}
            return;
        }
        else if(msg.rfind("ext_install:",0)==0 && msg.size()<=1024*1024 && source.rfind("https://",0)==0) {}
        else if(msg.rfind("theme_install:",0)==0 && msg.size()<=65536 && source.rfind("https://",0)==0) {}
        else if((msg.rfind("account_sync:",0)==0 || msg=="account_signout:") && msg.size()<=8192 && !allowedProj.empty() && origin_of_win(source)==allowedProj) {}
        else if(p3_web_message(tab,msg,source))return;  // 2.7.0: scroll-pos:, hide-element:, password-generate: from a web page
        else return;
        if(trusted && msg=="ai_open_tab" && tab->url.rfind("perow://ai",0)==0) {close_ai_panel();open_page("perow://ai/");return;}
        if(trusted && msg.rfind("cfg_bmbar:",0)==0) {
            config.bookmarks_bar_enabled=msg.substr(10)=="1";
            config.save();
            apply_bookmarks_bar();
            set_toast(std::string("BOOKMARKS BAR -> ")+(config.bookmarks_bar_enabled?"ON":"OFF"));
            return;
        }
        // reading_toggle: / reading_remove: / reading_open: / reading-open-offline: are handled in p3_trusted_message (below).
        if(trusted && ai::AiBridge::wants(msg, tab->url)) {  // AI page: all logic is in ai_bridge.hpp
            if(ai_bridge && tab->webview) {
                const std::string js=ai_bridge->handle(std::move(msg));
                if(!js.empty())tab->webview->ExecuteScript(to_wide(js).c_str(),nullptr);
            }
            return;
        }
        if(msg=="tor_retry") {set_toast("Tor still blocked: no verified per-view SOCKS routing in this build");return;}
        if(msg=="tor_direct") {config.tor_whole_browser=false;tab->tor=false;auto target=tab->pending_tor_url;tab->pending_tor_url.clear();if(!target.empty())navigate_tab(tab,target);return;}
        if(msg=="devtools" || msg=="cfg_devtools") {if(wv())wv()->OpenDevToolsWindow();return;}
        if(trusted && !page_messages::data_command(msg).empty()) {execute_command(page_messages::data_command(msg));return;}
        if(trusted && p3_trusted_message(tab,msg))return;  // 2.7.0 port, part 3
        if(trusted) {
            const port::SettingResult set=port::apply_setting(msg,config,keymap,site_rules,UserConfig::data_root_dir());
            if(set.handled) {
                if(msg.rfind("cfg_restore_tabs:",0)==0)closed_tabs_save();  // the closed list follows the setting at once
                if(set.layout_changed) sync_theme_to_webview();  // Settings -> Layout: rebuilds chrome and lays the window out
                // A plain cfg_* switch saves without a reload (the page shows "Saved" itself); redraw only when the page content changed.
                if(msg.rfind("cfg_",0)!=0||set.pages_changed||set.layout_changed)navigate_tab(tab,tab->url);
                if(!set.toast.empty())set_toast(set.toast);
                return;
            }
            if(msg.rfind("api_call:",0)==0) {answer_api_call(tab,msg.substr(9));return;}
            if(msg.rfind("ext_action:",0)==0) {run_extension_action(msg.substr(11));return;}
            if(msg.rfind("dl_cancel:",0)==0) {cancel_download(msg.substr(10));return;}
            if(msg.rfind("kb_record:",0)==0) {
                if(const auto* a=keybinds::find_action(msg.substr(10))) {
                    kb_recording=a->id;
                    set_toast(std::string("Press the new shortcut for \"")+a->label+"\" (Esc cancels). A quick tap on a single Shift or Ctrl also works.");
                }
                return;
            }
        }
        if(msg=="check_updates") {check_for_updates();return;}
        if(msg=="split_toggle") {toggle_split();return;}
        if(msg=="bm_export") {
            const std::string path=port::export_bookmarks_file(bookmarks);
            set_toast(path.empty()?std::string("Bookmark export failed"):"Bookmarks exported: "+path);return;
        }
        if(msg=="share_url") {copy_text_win32(hwnd,cur_url());set_toast("SHARE LINK COPIED -> "+cur_url());return;}
        if(msg=="dl_clear_done:") {port::drop_finished_downloads(downloads);downloads_changed();return;}
        if(msg.rfind("site_save:",0)==0) {privacy.save_site_data(msg.substr(10),"{}");navigate_tab(tab,"perow://settings/?tab=privacy");return;}
        if(msg.rfind("site_remove:",0)==0) {privacy.remove_saved_site(msg.substr(12));navigate_tab(tab,"perow://settings/?tab=privacy");return;}
        if(msg=="site_clear_all:") {privacy.clear_all_saved_sites();navigate_tab(tab,"perow://settings/?tab=privacy");return;}
        if(msg=="history_clear:") {privacy.clear_history();p3win::g_history_titles.keep_only(privacy.history());navigate_tab(tab,"perow://history/");return;}
        // Password vault: the privileged bridge and the passwords page only (the same rules as the Linux port).
        if(trusted && msg.rfind("vault_",0)==0 && tab->url.rfind("perow://passwords",0)==0) {
            handle_vault_message(msg);
            Vault::wipe(msg);
            return;
        }
        if(trusted && (msg.rfind("totp-refresh:",0)==0 || msg.rfind("totp-set:",0)==0 || msg=="vault-export") && tab->url.rfind("perow://passwords",0)==0) {
            handle_vault_secret_message(tab,msg);
            return;
        }
        if(trusted && msg=="pwm_toggle" && (tab->url.rfind("perow://extensions",0)==0 || tab->url.rfind("perow://settings",0)==0)) {
            toggle_password_manager();
            return;
        }
        if(trusted && msg.rfind("import_csv:",0)==0 && tab->url.rfind("perow://import",0)==0) {
            handle_import_csv(tab,msg);
            return;
        }
        if(msg.rfind("import_run:",0)==0 && tab->url.rfind("perow://import",0)==0) {
            const std::string payload=msg.substr(11);
            const size_t amp=payload.find('&');
            if(amp!=std::string::npos){
                const int index=std::atoi(payload.substr(0,amp).c_str());
                const std::string flags=payload.substr(amp+1);
                auto profiles=data_import::detect_profiles();
                if(index>=0 && index<(int)profiles.size()){
                    auto res=data_import::apply_import(profiles[index], flags.find('b')!=std::string::npos,
                        flags.find('h')!=std::string::npos, flags.find('p')!=std::string::npos, bookmarks, privacy, vault.get());
                    if(res.bookmarks>0)bookmarks_changed();
                    // The page reloads below: keep what the import said (the note, e.g. what could not be read) for it.
                    import_status=data_import::summarize(res);
                    set_toast(import_status);
                }
            }
            navigate_tab(tab,"perow://import/"+safe_page_query(tab->url));return;  // keeps ?from=setup, so "Continue setup" stays
        }
        if(trusted && msg=="set-default-browser") {
            // Windows only lets the user pick the default browser: open Settings -> Default apps.
            const HINSTANCE r=ShellExecuteW(nullptr,L"open",L"ms-settings:defaultapps",nullptr,nullptr,SW_SHOWNORMAL);
            if(reinterpret_cast<INT_PTR>(r)<=32)set_toast("Open Windows Settings -> Apps -> Default apps and choose PEROW.");
            else set_toast("Choose PEROW in Windows Settings -> Default apps");
            return;
        }
        if(msg=="driftline_local_start" && tab->url.rfind("perow://home",0)==0) {local_chatd_start();return;}
        if(msg=="driftline_local_stop" && tab->url.rfind("perow://home",0)==0) {
            if(local_chatd)local_chatd->stop(false);
            local_chatd.reset();local_chatd_addr.clear();++local_chatd_serial;
            set_toast("Your Driftline server is stopped.");return;
        }
        if(msg.rfind("account_sync:",0)==0) {
            std::string p=msg.substr(13),u=extract_json_str_win(p,"username"),t=extract_json_str_win(p,"token");
            if(!u.empty()&&!t.empty()) {account.username=u;account.token=t;save_account_session(account,UserConfig::data_root_dir());if(ai_bridge)ai_bridge->apply();if(tab->internal_doc)navigate_tab(tab,"perow://account/");set_toast("Signed in -> @"+u);}
            return;
        }
        if(msg=="account_signout:") {account=AccountSession{};if(ai_bridge)ai_bridge->apply();clear_account_session(UserConfig::data_root_dir());if(tab->internal_doc)navigate_tab(tab,"perow://account/");set_toast("Signed out");return;}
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
            if(tab->url.rfind("perow://reskins",0)==0)navigate_tab(tab,config.homepage);
            return;
        }
        if(msg.rfind("cfg_auto_update:",0)==0) {config.auto_update_enabled=msg.substr(16)=="1";config.save();return;}
        if(msg.rfind("cfg_strict_trk:",0)==0) {config.strict_tracker_block_on_start=msg.substr(15)=="1";config.save();return;}
        if(msg=="priv_isolate_toggle")execute_command("isolate");
        else if(msg=="priv_new_iso_tab")run_action("new_iso_tab");
        else if(msg=="priv_new_tor_tab")run_action("new_tor_tab");
        else if(msg=="priv_tor_browser_toggle")execute_command("tor");
        else if(msg=="priv_js_toggle")execute_command("js");
        else if(msg.rfind("priv_scale:",0)==0)execute_command("scale "+msg.substr(11));
        else if(msg.rfind("cfg_autofs:",0)==0) {
            config.auto_fullscreen_videos=msg.substr(11)=="1";config.save();sync_theme_to_webview();
            set_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ")+(config.auto_fullscreen_videos?"ON":"OFF"));return;
        } else if(msg.rfind("cfg_smooth_media:",0)==0) {
            config.smooth_media_playback=msg.substr(17)=="1";config.save();sync_theme_to_webview();
            set_toast(std::string("SMOOTH MEDIA PLAYBACK -> ")+(config.smooth_media_playback?"ON":"OFF"));return;
        }
        else if(msg.rfind("cfg_hardware:",0)==0)config.hardware_acceleration=msg.substr(13)=="1";
        else if(msg.rfind("cfg_cleantrack:",0)==0)config.strip_tracking_params=msg.substr(15)=="1";
        else if(msg.rfind("cfg_debuglogs:",0)==0) {if(ai_bridge)ai_bridge->set_debug_logs(msg.substr(14)=="1");return;}
        else if(msg.rfind("cfg_engage:",0)==0)config.engagement_badges_enabled=msg.substr(11)=="1";
        else if(msg.rfind("cfg_suganim:",0)==0)config.suggestion_animation_enabled=msg.substr(12)=="1";
        else if(msg.rfind("cfg_websug:",0)==0)config.web_suggestions_enabled=msg.substr(11)=="1";
        else if(msg.rfind("cfg_tab_min:",0)==0) {if(!config.set_tab_min_size(msg.substr(12)))return;layout();invalidate_tabbar();set_toast("Smallest tab size changed.");}
        else if(msg.rfind("cfg_tab_close:",0)==0) {if(!config.set_tab_close_button(msg.substr(14)))return;invalidate_tabbar();set_toast("Close button on tabs changed.");}
        else if(msg.rfind("cfg_tab_drag:",0)==0) {if(!config.set_tab_drag_mode(msg.substr(13)))return;set_toast(config.tab_drag_mode=="off"?"Tabs now stay in place when dragged.":"Rearranging tabs by dragging changed.");}
        else if(msg.rfind("websug:",0)==0) {if(trusted)start_home_web_suggest(tab,msg.substr(7));return;}  // nothing to save or redraw
        else if(msg.rfind("cfg_engine:",0)==0)config.search_engine=msg.substr(11);
        else if(msg.rfind("cfg_theme:",0)==0) {
            const std::string want=msg.substr(10);
            if(want=="reskin") {
                config.theme_follows_reskin=true;
                const std::string code=beta::preset_theme_code(config.beta.preset);
                if(code.empty() || !config.import_shared_theme(code,true))config.set_theme_by_name("obsidian");
            } else {
                config.theme_follows_reskin=false;
                if(want=="cycle")config.cycle_theme();else config.set_theme_by_name(want);
            }
            sync_theme_to_webview();
            // The reskins chooser also sends this; only Settings should jump to its Themes tab.
            if(tab->url.rfind("perow://settings",0)==0)navigate_tab(tab,"perow://settings/?tab=themes");
        }
        else if(msg.rfind("theme_import:",0)==0 || msg.rfind("theme_install:",0)==0) {
            size_t off=(msg.rfind("theme_install:",0)==0)?14:13;
            if(config.import_shared_theme(msg.substr(off),true)) {
                sync_theme_to_webview();
                if(off==13)navigate_tab(tab,"perow://settings/?tab=themes");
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
        else if(msg.rfind("notes_sync:",0)==0) {if(!ai::save_notes_store_keep_ai(msg.substr(11)))set_toast("Notes save failed");else p3_notes_adopt(tab);}
        else if(msg.rfind("notes_save:",0)==0) {if(handle_notes_save_file_message(msg.substr(11)).empty())set_toast("Note export failed");}
        else if(msg.rfind("bm_del_page:",0)==0) {const std::string du=msg.substr(12);bookmarks.remove_page(du);forget_bookmark_icon(du);bookmarks_changed();navigate_tab(tab,"perow://bookmarks/");show_status_toast_action("DELETED BOOKMARK: "+du,"Undo",[this](){undo_bookmark_removal();});}  // [data] B94
        else if(msg.rfind("ext_install:",0)==0 || msg.rfind("ext_save:",0)==0) {
            bool install=msg.rfind("ext_install:",0)==0;
            auto ext=ExtensionsManager::parse_json_payload(msg.substr(install?12:9));
            if(install) {
                const std::string pext_why=validate_pext(ext);  // advice only: shows why a package is refused
                if(!pext_why.empty())set_toast("Extension: "+pext_why);
                // Yes = apply to all sites, No = only this site, Cancel = do not install (a MessageBox cannot relabel its
                // buttons, so the choice is spelled out in the text).
                const int answer=MessageBoxW(hwnd,to_wide("Install extension: "+ext.name+"?\n\nYes: apply to all sites\nNo: only this site\nCancel: do not install").c_str(),
                                             L"PEROW extension",MB_YESNOCANCEL|MB_ICONQUESTION);
                if(answer!=IDYES && answer!=IDNO)return;
                ext.global=(answer==IDYES);
                if(ext.global)ext.site_pattern="*";
            }
            auto saved=extensions.install_or_update(ext);
            if(saved.id.empty()) {set_toast("Extension save failed");return;}
            run_on_pages(ExtensionsManager::build_live_apply_script(saved));
        } else if(msg.rfind("ext_toggle:",0)==0) {auto id=msg.substr(11);if(auto* ex=extensions.find(id)) {extensions.set_enabled(id,!ex->enabled);if(auto* up=extensions.find(id))run_on_pages(ExtensionsManager::build_live_apply_script(*up));}}
        else if(msg.rfind("ext_delete:",0)==0) {extensions.remove(msg.substr(11));run_on_pages(ExtensionsManager::build_live_remove_script(msg.substr(11)));}
        config.save();
        if(trusted && (msg.rfind("ext_save:",0)==0 || msg.rfind("ext_toggle:",0)==0 || msg.rfind("ext_delete:",0)==0)) {navigate_tab(tab,tab->url);return;}
    }

    // ==================== ADDRESS BAR AND ENGINE ERROR ====================
    // Updates the address bar unless the user is typing in it.
    void set_address(const std::string& u) {
        if (url_edit && GetFocus() != url_edit) SetWindowTextW(url_edit, to_wide(u).c_str());
    }

    void focus_address() {
        SetFocus(url_edit);
        SendMessageW(url_edit, EM_SETSEL, 0, -1);
    }

    void engine_failed(HRESULT hr) {
        std::ostringstream m;
        m << "The page engine could not start (error 0x" << std::hex << std::uppercase << static_cast<unsigned long>(hr) << ").\n\n"
             "PEROW needs the Microsoft Edge WebView2 Runtime. Install it from\n"
             "https://developer.microsoft.com/microsoft-edge/webview2/\n"
             "and start the browser again.";
        if (engine_lbl) { SetWindowTextW(engine_lbl, to_wide(m.str()).c_str()); ShowWindow(engine_lbl, SW_SHOW); }
        set_toast("WebView2 Runtime unavailable: pages cannot be shown");
    }

    // ==================== TABS ====================
    WinTab* find_tab_id(int id) {
        for (auto& t : tabs) if (t->id == id) return t.get();
        return nullptr;
    }

    int tab_index(const WinTab* t) const {
        for (size_t i = 0; i < tabs.size(); ++i) if (tabs[i].get() == t) return static_cast<int>(i);
        return -1;
    }

    void select_tab(WinTab* t) {
        if (!t) return;
        if (is_auto_media_fs && t != cur) set_fullscreen(false, false);
        p1_select_before(t);  // [2.7.0 port, part 1]
        cur = t;
        if (t == split) split = nullptr;  // showing the right half's own tab ends split screen
        SetWindowTextW(url_edit, to_wide(t->url).c_str());
        p1_select_after(t);  // a restored tab loads on its first showing; an unloaded one wakes
        layout();
        reveal_tab(t);
        if (t->controller) t->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        update_badges();
        if (tab_groups_.groups().size()) tab_groups_refresh();  // a collapsed group keeps the open tab visible
        invalidate_tabbar();
    }

    void next_tab(int dir) {
        if (tabs.size() < 2 || !cur) return;
        int n = static_cast<int>(tabs.size());
        select_tab(tabs[static_cast<size_t>((tab_index(cur) + dir + n) % n)].get());
    }

    WinTab* open_tab(const std::string& url, bool switch_to = true, bool isolated = false, bool tor = false, WinTab* opener = nullptr,
                     ICoreWebView2NewWindowRequestedEventArgs* opener_args = nullptr) {
        if (!env || !hwnd) return nullptr;
        auto owned = std::make_unique<WinTab>();
        owned->id = next_tab_id++;
        owned->url = migrate_legacy_scheme(url);
        isolated = port::opens_isolated(isolated || tor, config.isolate_tabs, opener && opener_args, opener && opener->isolated);
        owned->isolated = isolated;
        owned->tor = tor;
        if (isolated) owned->profile = (opener && opener->isolated) ? opener->profile : new_profile();
        if (opener_args && SUCCEEDED(opener_args->GetDeferral(&owned->opener_deferral))) owned->opener_args = opener_args;
        WinTab* t = owned.get();
        // New tabs grow in (tab_geom) and fade in (paint_tabbar) over kTabAnimMs; the first tab at startup, the
        // replacement for a closed last tab, and Windows with animations off show at once.
        const bool animate_in = !tabs.empty() && tabbar && client_animations_on();
        tabs.push_back(std::move(owned));
        if (animate_in) {
            anim_tab_id = t->id;
            anim_start = GetTickCount64();
            SetTimer(tabbar, kTabAnimTimer, 15, nullptr);
        }
        p1_open_hook(t, switch_to);  // [2.7.0 port, part 1] a restored tab starts unloaded
        if (switch_to || !cur) select_tab(t);
        else tabs_changed();
        std::shared_ptr<bool> ta = t->alive;
        std::shared_ptr<bool> ia = alive;
        create_controller(t, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, t, ta, ia](HRESULT chr, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (!*ia) { if (ctrl) ctrl->Close(); return S_OK; }  // window went away meanwhile
                    if ((FAILED(chr) || !ctrl) && *ta) t->finish_opener(nullptr);
                    if (FAILED(chr) || !ctrl) { if (!engine_ok) engine_failed(FAILED(chr) ? chr : E_FAIL); return S_OK; }
                    if (!engine_ok) {
                        engine_ok = true;
                        KillTimer(hwnd, kEngineTimer);
                        if (engine_lbl) ShowWindow(engine_lbl, SW_HIDE);
                    }
                    if (!*ta) { ctrl->Close(); return S_OK; }  // tab went away meanwhile
                    setup_tab(t, ctrl);
                    return S_OK;
                }).Get());
        return t;
    }

    void close_tab(WinTab* t) {
        int idx = tab_index(t);
        if (idx < 0) return;
        if (t == split) split = nullptr;
        t->finish_opener(nullptr);
        p1_closing(t, idx);  // [2.7.0 port, part 1] "recently closed" entry (place, pin, time) and group membership
        const bool was_cur = (t == cur);
        if (was_cur && is_auto_media_fs) set_fullscreen(false, false);
        *t->alive = false;  // late callbacks must not touch this tab
        go_udp_stop(t, false);
        drop_private_profile(t);
        if (t->controller) t->controller->Close();
        t->webview.Reset();
        t->controller.Reset();
        tabs.erase(tabs.begin() + idx);
        hover_tab = -1; hover_close = false;
        hover_card_hide();  // [tabs] A75
        if (tabs.empty()) {
            cur = nullptr;
            open_tab("perow://home/", true);
        } else if (was_cur) {
            cur = nullptr;
            select_tab(tabs[static_cast<size_t>(std::min<int>(idx, static_cast<int>(tabs.size()) - 1))].get());
        }
        tabs_changed();
    }

    // Opens a page in a new tab; settings / extensions / reskins reuse a tab that already shows one (same as Linux).
    void open_page(const std::string& url) {
        std::vector<std::string> reuse;
        if (url.rfind("perow://settings", 0) == 0 || url.rfind("perow://extensions", 0) == 0) reuse = {"perow://settings", "perow://extensions"};
        else if (url.rfind("perow://reskins", 0) == 0) reuse = {"perow://reskins"};
        else if (url.rfind("perow://onboarding", 0) == 0) reuse = {"perow://onboarding"};
        else if (url.rfind("perow://ai", 0) == 0) reuse = {"perow://ai"};
        for (auto& t : tabs)
            for (const std::string& pre : reuse)
                if (t->url.rfind(pre, 0) == 0) { select_tab(t.get()); navigate_tab(t.get(), url); return; }
        open_tab(url, true);
    }

    // reopen_closed_tab(): see port_win_part1.inc (the "recently closed" list is g_closed_tabs).

    // ==================== PINNED TABS ====================
    // Pinned tabs form a group at the start of the strip (chrome_layout.hpp): the website icon only, a fixed small
    // width, no close button. A drag stays inside its group; new tabs open behind the group.
    std::vector<bool> pinned_flags() const {
        std::vector<bool> flags;
        flags.reserve(tabs.size());
        for (const auto& t : tabs) flags.push_back(t->pinned);
        return flags;
    }
    size_t pin_clamped_slot(const WinTab* t, size_t target) const {
        const int i = tab_index(t);
        return i < 0 ? target : chrome::clamp_drop_slot(pinned_flags(), static_cast<size_t>(i), target);
    }
    // Pinning moves the tab to the end of the pinned group, unpinning to the start of the others.
    void set_tab_pinned(WinTab* t, bool pinned, bool announce) {
        const int i = tab_index(t);
        if (i < 0 || t->pinned == pinned) return;
        const size_t slot = chrome::pin_slot(pinned_flags(), static_cast<size_t>(i));
        t->pinned = pinned;
        if (static_cast<size_t>(i) != slot && slot < tabs.size()) move_tab(static_cast<size_t>(i), slot);
        layout();
        invalidate_tabbar();
        if (announce) set_toast(pinned ? "TAB PINNED" : "TAB UNPINNED");
    }
    void toggle_pin_tab(WinTab* t) { if (t) set_tab_pinned(t, !t->pinned, true); }
    // Ctrl+W: a pinned tab is never closed by accident. It hands over to the next unpinned tab, or does nothing.
    void close_tab_guarded(WinTab* t) {
        if (!t) return;
        if (!t->pinned) { close_tab(t); return; }
        const int i = tab_index(t);
        if (i >= 0 && t == cur) {
            if (const auto next = chrome::next_unpinned(pinned_flags(), static_cast<size_t>(i))) { select_tab(tabs[*next].get()); return; }
        }
        set_toast("Pinned tab: unpin it first to close it.");
    }
    void close_other_tabs(WinTab* keep) {
        const int ci = tab_index(keep);
        if (ci < 0) return;
        std::vector<int> doomed;  // ids first: closing changes `tabs`
        for (size_t i : chrome::close_others_slots(pinned_flags(), static_cast<size_t>(ci))) doomed.push_back(tabs[i]->id);
        for (int id : doomed) if (WinTab* t = find_tab_id(id)) close_tab(t);
    }
    void close_tabs_to_the_right(WinTab* from) {
        const int ci = tab_index(from);
        if (ci < 0) return;
        std::vector<int> doomed;
        for (size_t i : chrome::close_right_slots(pinned_flags(), static_cast<size_t>(ci))) doomed.push_back(tabs[i]->id);
        for (int id : doomed) if (WinTab* t = find_tab_id(id)) close_tab(t);
    }

    // ==================== THEMED CONTEXT MENUS ====================
    // Tab, bookmarks-bar and overflow menus reuse the owner-drawn popup of the three-dots menu (one column, theme
    // colours). Each row's action is kept in ctx_actions and runs when its row is picked (WM_COMMAND kIdCtxBase + n).
    std::vector<std::function<void()>> ctx_actions;
    void ctx_begin() { menu_rows.clear(); ctx_actions.clear(); }
    void ctx_add(const std::wstring& label, std::function<void()> fn, bool on = false, const wchar_t* icon = L"") {
        if (ctx_actions.size() > static_cast<size_t>(kIdCtxMax - kIdCtxBase)) return;
        MenuItem m;
        m.label = label;
        m.active = on;
        m.cmd = kIdCtxBase + static_cast<int>(ctx_actions.size());
        m.icon = icon;
        menu_rows.push_back(m);
        ctx_actions.push_back(std::move(fn));
    }
    void ctx_sep() {
        MenuItem h;
        h.header = true;  // a header row without text is the separator line
        menu_rows.push_back(h);
    }
    void ctx_show(POINT screen_at) { show_menu(false, &screen_at); }
    void run_ctx_action(int id) {
        const size_t k = static_cast<size_t>(id - kIdCtxBase);
        if (k >= ctx_actions.size()) return;
        std::function<void()> fn = ctx_actions[k];  // a copy: the action may open another menu
        if (fn) fn();
    }

    // Right click on a tab (the Linux rows, minus Rename and the per-site rows).
    void show_tab_menu(WinTab* t, POINT screen_at) {
        if (!t || tab_index(t) < 0) return;
        const int id = t->id;
        auto tab_of = [this, id]() { return find_tab_id(id); };
        ctx_begin();
        ctx_add(t->pinned ? L"Unpin tab" : L"Pin tab", [this, tab_of]() { toggle_pin_tab(tab_of()); }, false, L"\xE718");
        ctx_sep();
        p1_tab_menu_site_rows(t);  // [2.7.0 port, part 1] user agent and extensions for this site
        ctx_add(L"Reload tab", [this, tab_of]() { p1_reload_from_menu(tab_of()); }, false, L"\xE72C");  // an unloaded tab loads instead
        ctx_add(L"Unload tab", [this, tab_of]() { unload_tab(tab_of()); });
        ctx_add(L"Duplicate tab", [this, tab_of]() { if (WinTab* x = tab_of()) open_tab(x->url, true, x->isolated, x->tor); }, false, L"\xE8C8");
        ctx_add(L"Copy link", [this, tab_of]() {
            WinTab* x = tab_of();
            if (x && !x->url.empty()) { copy_text_win32(hwnd, x->url); set_toast("Link copied."); }
        }, false, L"\xE71B");
        p1_tab_menu_group_rows(t);  // [2.7.0 port, part 1] add to / remove from a tab group
        ctx_sep();
        ctx_add(L"Close tab", [this, tab_of]() { close_tab_guarded(tab_of()); }, false, L"\xE711");
        ctx_add(L"Close other tabs", [this, tab_of]() { close_other_tabs(tab_of()); });
        ctx_add(L"Close tabs to the right", [this, tab_of]() { close_tabs_to_the_right(tab_of()); });
        ctx_show(screen_at);
    }

    // ==================== READING LIST ====================
    void save_current_to_reading_list() {
        if (!cur || cur->url.empty()) return;
        if (cur->isolated || cur->tor || config.tor_whole_browser) {
            set_toast("The reading list is not used in Tor and isolated tabs.");
            return;
        }
        const auto added_result = reading.add(cur->url, cur->title);
        reading_delete_evicted();  // [data] offline copies of items that left the list
        switch (added_result) {
            case ReadingList::AddResult::Added: set_toast("Saved to reading list"); reading_count_words(cur); break;  // [data] A47
            case ReadingList::AddResult::Already: set_toast("Already in reading list"); break;
            case ReadingList::AddResult::Full: set_toast("Reading list is full (500). Remove some items first."); break;
            case ReadingList::AddResult::Rejected: set_toast("Only web pages (http or https) can go on the reading list."); break;
        }
    }
    void open_reading_list() { open_tab("perow://reading/", true); }

    // ==================== PAGE SCREENSHOT ====================
    // CapturePreview renders the page itself. The PNG goes to the downloads folder and, when it is not huge, onto the
    // clipboard. The whole-page shot widens the tab's view to the page height for the capture, then restores it.
    bool screenshot_busy = false;
    void screenshot_capture(WinTab* t, const fs::path& dest, RECT before, bool resized) {
        std::shared_ptr<bool> ia = alive, ta = t->alive;
        auto fail = [this, ia, ta, t, before, resized](const std::string& why) {
            if (!*ia) return;
            if (resized && *ta && t->controller) { t->controller->put_Bounds(before); layout(); }
            screenshot_busy = false;
            set_toast(why);
        };
        IStream* stream = nullptr;
        if (!t->webview || FAILED(SHCreateStreamOnFileW(dest.c_str(), STGM_CREATE | STGM_WRITE, &stream)) || !stream) {
            fail("Screenshot failed: could not write " + to_utf8(dest.wstring()));
            return;
        }
        const HRESULT cp = t->webview->CapturePreview(
            COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream,
            Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                [this, ia, ta, t, dest, before, resized, stream](HRESULT hr) -> HRESULT {
                    stream->Commit(STGC_DEFAULT);
                    stream->Release();
                    if (!*ia) return S_OK;
                    if (resized && *ta && t->controller) { t->controller->put_Bounds(before); layout(); }
                    screenshot_busy = false;
                    if (FAILED(hr)) { set_toast("Screenshot failed: the page could not be captured."); return S_OK; }
                    copy_png_file_to_clipboard(hwnd, dest.wstring());  // only pictures up to 8000 px tall
                    set_toast("Screenshot saved: " + to_utf8(dest.filename().wstring()));
                    return S_OK;
                }).Get());
        if (FAILED(cp)) {
            stream->Release();
            fail("Screenshot failed: the page could not be captured.");
        }
    }
    void take_screenshot(bool full) {
        if (screenshot_busy || !cur || !cur->webview || !cur->controller || cur->goudp_view) return;
        const std::string url = cur->url;
        if (port::screenshot_blocked_for(url)) {
            set_toast("No screenshots of pages that show passwords or passkeys.");
            return;
        }
        std::time_t now = std::time(nullptr);
        std::tm tmv{};
        platform::local_time_safe(now, tmv);
        const fs::path dest = port::unique_download_path(config.download_folder(platform::downloads_dir()), port::screenshot_file_name(url, tmv));
        WinTab* t = cur;
        RECT before{};
        t->controller->get_Bounds(&before);
        screenshot_busy = true;
        set_toast(full ? "Taking a screenshot of the whole page..." : "Taking a screenshot...");
        if (!full) { screenshot_capture(t, dest, before, false); return; }
        std::shared_ptr<bool> ia = alive, ta = t->alive;
        const HRESULT hr = t->webview->ExecuteScript(
            L"Math.max(document.documentElement?document.documentElement.scrollHeight:0,document.body?document.body.scrollHeight:0)",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                [this, ia, ta, t, dest, before](HRESULT res, LPCWSTR json) -> HRESULT {
                    if (!*ia) return S_OK;
                    if (!*ta) { screenshot_busy = false; return S_OK; }
                    const long page_h_css = (SUCCEEDED(res) && json) ? std::wcstol(json, nullptr, 10) : 0;
                    const long page_h = dpi::scale(static_cast<int>(std::min<long>(page_h_css, 100000)), win_dpi);  // CSS px -> device px
                    const long view_h = before.bottom - before.top;
                    const long want = std::min<long>(page_h, 16000);  // beyond this the picture would be cut by the GPU texture limit
                    if (want <= view_h + 8) { screenshot_capture(t, dest, before, false); return S_OK; }
                    t->controller->put_Bounds(RECT{before.left, before.top, before.right, before.top + want});
                    std::thread([this, ia, ta, t, dest, before]() {
                        Sleep(600);  // let the page lay out at the new size
                        if (!*ia) return;
                        post_ui([this, ia, ta, t, dest, before]() {
                            if (!*ia) return;
                            if (!*ta) { screenshot_busy = false; return; }
                            screenshot_capture(t, dest, before, true);
                        });
                    }).detach();
                    return S_OK;
                }).Get());
        if (FAILED(hr)) screenshot_capture(t, dest, before, false);
    }

    // ==================== PORT 2.7.0, PART 2 (tabs, keys, suggestions, data, life, save, gaps, fix) ====================
#include "port_win_part2.inc"

    // ==================== BOOKMARK ICONS ====================
    // A bookmarked site's icon is kept as a small PNG (favicon_cache.hpp) for the start page, the bookmarks page and the
    // bookmarks bar. Same privacy rules as on Linux: only for a bookmarked host, never from Tor or isolated tabs.
    fs::path icon_root() const { return UserConfig::path_from_utf8(bookmarks.storage_dir()); }
    std::map<std::string, HICON> bm_icons;  // host -> 16 px icon (nullptr: none), for the bookmarks bar
    void clear_bm_icons() {
        for (auto& kv : bm_icons) if (kv.second) DestroyIcon(kv.second);
        bm_icons.clear();
    }
    HICON bm_icon(const std::string& url) {
        const std::string host = favicon_cache::host_of(url);
        if (host.empty()) return nullptr;
        auto it = bm_icons.find(host);
        if (it != bm_icons.end()) return it->second;
        std::string png;
        HICON ic = favicon_cache::read(icon_root(), host, png) ? icon_from_image_bytes(png, px(16)) : nullptr;
        bm_icons[host] = ic;
        return ic;
    }
    std::set<std::string> bookmark_icon_hosts() const {
        std::set<std::string> out;
        const fs::path root = icon_root();
        for (const auto& b : bookmarks.page_bookmarks()) {
            const std::string host = favicon_cache::host_of(b.url);
            if (!host.empty() && favicon_cache::has(root, host)) out.insert(host);
        }
        return out;
    }
    // Built-in pages are loaded with NavigateToString, so perow://favicon/?host=<h> has no scheme handler here: the
    // address is swapped for the cached PNG as a data: address. Only plain host names, within a size budget (the page
    // string may not pass 2 MB); an address left as it was fails to load and the page shows its letter instead.
    void inline_bookmark_icons(std::string& html) const {
        static const std::string kMark = "perow://favicon/?host=";
        const fs::path root = icon_root();
        size_t at = 0, used = 0;
        constexpr size_t kBudget = 400 * 1024;
        while ((at = html.find(kMark, at)) != std::string::npos) {
            const size_t b = at + kMark.size();
            size_t e = b;
            while (e < html.size() && ((html[e] >= 'a' && html[e] <= 'z') || (html[e] >= '0' && html[e] <= '9') || html[e] == '.' || html[e] == '-')) ++e;
            const std::string host = html.substr(b, e - b);
            std::string png;
            if (favicon_cache::valid_host(host) && favicon_cache::read(root, host, png) && png.size() <= 40 * 1024 && used + png.size() * 4 / 3 + 32 <= kBudget) {
                const std::string uri = "data:image/png;base64," + art::base64(png);
                html.replace(at, e - at, uri);
                used += uri.size();
                at += uri.size();
            } else {
                at = e;
            }
        }
    }
    bool host_is_bookmarked(const std::string& host) const {
        for (const auto& b : bookmarks.page_bookmarks()) if (favicon_cache::host_of(b.url) == host) return true;
        return false;
    }
    // The tab's own icon (PNG from WebView2) is stored when its site is bookmarked and the stored file is older than a week.
    void save_bookmark_icon(WinTab* t, const std::string& png) {
        if (!t || png.empty() || t->tor || t->isolated || t->goudp_view || config.tor_whole_browser) return;
        const std::string host = favicon_cache::host_of(t->url);
        if (host.empty() || !host_is_bookmarked(host)) return;
        const fs::path root = icon_root();
        if (favicon_cache::fresh(root, host)) return;
        std::error_code ec;
        fs::create_directories(favicon_cache::dir_of(root), ec);
        const fs::path tmp = favicon_cache::temp_path_for(root, host);
        if (tmp.empty() || !icon_bytes_to_png(png, tmp.wstring()) || !favicon_cache::commit(root, host)) {
            if (!tmp.empty()) fs::remove(tmp, ec);
            return;
        }
        clear_bm_icons();
        bmbar_changed();
    }
    // After a removal: the icon goes when no other bookmark is on the same host.
    void forget_bookmark_icon(const std::string& url) {
        const std::string host = favicon_cache::host_of(url);
        if (host.empty() || host_is_bookmarked(host)) return;
        favicon_cache::remove(icon_root(), host);
        clear_bm_icons();
    }

    // Icons of bookmarked hosts that have none yet are fetched in the background: at most 3 at a time, each host once per
    // run, never in whole-browser Tor mode, and as the host's site rule allows (favicon_cache::fetch_host).
    std::set<std::string> icon_fetch_tried;
    std::deque<std::string> icon_fetch_queue;
    int icon_fetch_running = 0;
    void fetch_missing_bookmark_icons() {
        if (config.tor_whole_browser) return;
        const fs::path root = icon_root();
        const long long now = static_cast<long long>(std::time(nullptr));
        const favicon_cache::Failures failed = favicon_cache::read_failures(root);
        for (const auto& b : bookmarks.page_bookmarks()) {
            const std::string plain = favicon_cache::host_of(b.url);
            if (plain.empty()) continue;
            const std::string mode = site_rules.mode_for("www." + plain);  // a rule for www.x.com also covers x.com
            const std::string host = favicon_cache::fetch_host(b.url, config.tor_whole_browser, mode);
            if (host.empty() || icon_fetch_tried.count(host) || favicon_cache::has(root, host) || favicon_cache::recently_failed(failed, host, now)) continue;
            icon_fetch_tried.insert(host);
            icon_fetch_queue.push_back(host);
        }
        pump_icon_fetches();
    }
    void pump_icon_fetches() {
        while (icon_fetch_running < 3 && !icon_fetch_queue.empty()) {
            const std::string host = icon_fetch_queue.front();
            icon_fetch_queue.pop_front();
            ++icon_fetch_running;
            std::shared_ptr<bool> ia = alive;
            const std::string ua = build_user_agent();
            std::thread([this, ia, host, ua]() {
                favicon_fetch::Result r = favicon_fetch::fetch_icon(host, ua);
                if (!*ia) return;
                post_ui([this, ia, host, r]() { if (*ia) finish_icon_fetch(host, r); });
            }).detach();
        }
    }
    // On the UI thread: a fetched icon is decoded and stored as a small PNG, a failure is remembered. An icon the visited
    // page already saved is never overwritten.
    void finish_icon_fetch(const std::string& host, const favicon_fetch::Result& res) {
        if (icon_fetch_running > 0) --icon_fetch_running;
        const fs::path root = icon_root();
        const long long now = static_cast<long long>(std::time(nullptr));
        if (host_is_bookmarked(host) && !config.tor_whole_browser) {
            if (res.outcome == favicon_fetch::Outcome::Icon) {
                if (!favicon_cache::has(root, host)) {
                    std::error_code ec;
                    fs::create_directories(favicon_cache::dir_of(root), ec);
                    const fs::path tmp = favicon_cache::temp_path_for(root, host);
                    if (!tmp.empty() && icon_bytes_to_png(res.bytes, tmp.wstring()) && favicon_cache::commit(root, host)) {
                        favicon_cache::clear_failure(root, host);
                        clear_bm_icons();
                        bmbar_changed();
                    } else {
                        if (!tmp.empty()) fs::remove(tmp, ec);
                        favicon_cache::note_failure(root, host, now);
                    }
                }
            } else if (res.outcome == favicon_fetch::Outcome::Failed) {
                favicon_cache::note_failure(root, host, now);
            }
        }
        pump_icon_fetches();
    }
    void prune_bookmark_icons() {
        std::set<std::string> keep;
        for (const auto& b : bookmarks.page_bookmarks()) {
            const std::string host = favicon_cache::host_of(b.url);
            if (!host.empty()) keep.insert(host);
        }
        favicon_cache::prune(icon_root(), keep);
    }
    // A bookmark was added or removed: the star, the bookmarks bar and the icons follow.
    void bookmarks_changed() {
        update_badges();
        bmbar_changed();
    }

    // ==================== AI DROP-DOWN PANEL ====================
    // The AI page in a small window under the toolbar's AI button (ai_panel.hpp): one WebView2 of its own, created the
    // first time and then only shown and hidden. Closing it never stops an answer (the AI service runs on its own); the
    // page keeps its state. The panel speaks only the AI bridge; links in it open real tabs.
    HWND ai_panel_wnd = nullptr;
    ComPtr<ICoreWebView2Controller> ai_panel_ctrl;
    ComPtr<ICoreWebView2> ai_panel_view;
    bool ai_panel_creating = false;
    bool ai_panel_show_when_ready = false;
    bool ai_panel_load_pending = false;  // the browser itself is loading the page (NavigationStarting lets it through)
    size_t ai_panel_page_key = 0;
    ULONGLONG ai_panel_closed_at = 0;

    size_t ai_panel_key() const { return std::hash<std::string>{}(build_ai_page_html(config, true) + config.ui_language); }
    bool ai_panel_visible() const { return ai_panel_wnd && IsWindowVisible(ai_panel_wnd); }
    void close_ai_panel() {
        ai_panel_show_when_ready = false;
        if (ai_panel_visible()) { ShowWindow(ai_panel_wnd, SW_HIDE); ai_panel_closed_at = GetTickCount64(); }
    }
    void fit_ai_panel_view() {
        if (!ai_panel_ctrl || !ai_panel_wnd) return;
        RECT rc{};
        GetClientRect(ai_panel_wnd, &rc);
        ai_panel_ctrl->put_Bounds(rc);
    }
    void load_ai_panel_page() {
        if (!ai_panel_view) return;
        std::string html = finish_builtin_page(build_ai_page_html(config, true), config, false);
        ai_panel_page_key = ai_panel_key();
        ai_panel_load_pending = true;
        ai_panel_view->NavigateToString(to_wide(html).c_str());
    }
    // The panel page has its colours, language and scale baked in: loaded again when one of them changed.
    void refresh_ai_panel_if_stale() {
        if (!ai_panel_view) return;
        if (ai_panel_ctrl) ai_panel_ctrl->put_ZoomFactor(std::clamp(config.ui_scale, 0.5, 3.0));
        if (ai_panel_key() != ai_panel_page_key) load_ai_panel_page();
    }
    // A message of the panel page: only the AI bridge ("@internal:<token>:ai_...") from the page the browser loaded.
    void ai_panel_message(std::string msg, const std::string& source) {
        const std::string prefix = "@internal:" + config.bridge_token + ":";
        if (source != "about:blank" || msg.rfind(prefix + "ai_", 0) != 0) return;
        msg.erase(0, prefix.size());
        if (msg == "ai_open_tab") {  // "Open in a tab": the drop-down closes and the full page shows
            close_ai_panel();
            open_page("perow://ai/");
            return;
        }
        if (!ai_bridge || !ai_panel_view || !ai::AiBridge::wants(msg, "perow://ai/")) return;
        const std::string js = ai_bridge->handle(std::move(msg));
        if (!js.empty()) ai_panel_view->ExecuteScript(to_wide(js).c_str(), nullptr);
    }
    void setup_ai_panel(ICoreWebView2Controller* ctrl) {
        ai_panel_ctrl = ctrl;
        ctrl->get_CoreWebView2(&ai_panel_view);
        if (!ai_panel_view) return;
        ICoreWebView2* wv = ai_panel_view.Get();
        fit_ai_panel_view();
        ctrl->put_ZoomFactor(std::clamp(config.ui_scale, 0.5, 3.0));
        ComPtr<ICoreWebView2Settings> st;
        if (SUCCEEDED(wv->get_Settings(&st)) && st) {
            ComPtr<ICoreWebView2Settings2> s2;
            if (SUCCEEDED(st.As(&s2)) && s2) s2->put_UserAgent(to_wide(build_user_agent()).c_str());
        }
        wv->AddScriptToExecuteOnDocumentCreated(
            L"window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m));}}}};", nullptr);
        std::shared_ptr<bool> ia = alive;
        EventRegistrationToken token{};
        wv->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, ia](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (!*ia) return S_OK;
                LPWSTR value = nullptr, source = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value) {
                    args->get_Source(&source);
                    ai_panel_message(to_utf8(value), source ? to_utf8(source) : std::string());
                }
                CoTaskMemFree(value);
                CoTaskMemFree(source);
                return S_OK;
            }).Get(), &token);
        wv->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this, ia](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                if (!*ia) return S_OK;
                LPWSTR raw = nullptr;
                args->get_Uri(&raw);
                const std::string u = migrate_legacy_scheme(raw ? to_utf8(raw) : std::string());
                CoTaskMemFree(raw);
                if (ai_panel_load_pending && (u == "about:blank" || u.rfind("data:text/html", 0) == 0)) { ai_panel_load_pending = false; return S_OK; }
                args->put_Cancel(TRUE);
                if (ai_panel::stays_in_panel(u) || u.rfind("data:text/html", 0) == 0) { load_ai_panel_page(); return S_OK; }  // the page reloading itself
                if (parse_web_address(u).valid || u.rfind("perow://", 0) == 0) { close_ai_panel(); open_tab(u, true); }  // links go to real tabs
                return S_OK;
            }).Get(), &token);
        wv->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [this, ia](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                args->put_Handled(TRUE);
                if (!*ia) return S_OK;
                LPWSTR raw = nullptr;
                args->get_Uri(&raw);
                const std::string u = migrate_legacy_scheme(raw ? to_utf8(raw) : std::string());
                CoTaskMemFree(raw);
                if (parse_web_address(u).valid || u.rfind("perow://", 0) == 0) { close_ai_panel(); open_tab(u, true); }
                return S_OK;
            }).Get(), &token);
        wv->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [this, ia](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT {
                if (*ia) load_ai_panel_page();  // the chat itself lives in the AI service: the page asks for it again
                return S_OK;
            }).Get(), &token);
        // Escape (and the AI shortcut again) close the panel while the page has the keyboard focus.
        ctrl->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [this, ia](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
                if (!*ia) return S_OK;
                UINT key = 0;
                COREWEBVIEW2_KEY_EVENT_KIND kind{};
                args->get_VirtualKey(&key);
                args->get_KeyEventKind(&kind);
                COREWEBVIEW2_PHYSICAL_KEY_STATUS phys{};
                args->get_PhysicalKeyStatus(&phys);
                const bool down = kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN;
                if (down && key == VK_ESCAPE && !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
                    close_ai_panel();
                    if (hwnd) SetForegroundWindow(hwnd);
                    args->put_Handled(TRUE);
                    return S_OK;
                }
                if (handle_key(key, phys.ScanCode, phys.IsExtendedKey == TRUE, down)) args->put_Handled(TRUE);
                return S_OK;
            }).Get(), &token);
        load_ai_panel_page();
        if (ai_panel_show_when_ready) { ai_panel_show_when_ready = false; show_ai_panel(); }
    }
    void ensure_ai_panel_view() {
        if (ai_panel_view || ai_panel_creating || !env || !ai_panel_wnd) return;
        ai_panel_creating = true;
        std::shared_ptr<bool> ia = alive;
        env->CreateCoreWebView2Controller(ai_panel_wnd,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, ia](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (!*ia) { if (ctrl) ctrl->Close(); return S_OK; }
                    ai_panel_creating = false;
                    if (FAILED(hr) || !ctrl) {
                        ai_panel_show_when_ready = false;
                        set_toast("The AI panel could not start: opening the AI page instead.");
                        open_page("perow://ai/");
                        return S_OK;
                    }
                    setup_ai_panel(ctrl);
                    return S_OK;
                }).Get());
    }
    // Under the AI button; when a narrow toolbar hides it, under the menu button or the address bar.
    void show_ai_panel() {
        if (!hwnd || !ai_panel_wnd || !ai_panel_view) return;
        HWND anchor = nullptr;
        for (HWND w : {GetDlgItem(hwnd, kIdAiBtn), GetDlgItem(hwnd, kIdMenu), url_edit})
            if (w && IsWindowVisible(w)) { anchor = w; break; }
        if (!anchor) return;
        RECT ar{}, wr{}, cr{};
        GetWindowRect(anchor, &ar);
        GetWindowRect(hwnd, &wr);
        GetClientRect(hwnd, &cr);
        POINT below{ar.left, ar.bottom};
        ScreenToClient(hwnd, &below);
        // ai_panel::clamp_size sizes for the interface scale only; scale its result by the monitor DPI and clamp again.
        ai_panel::Size sz = ai_panel::clamp_size(config.ui_scale, cr.right, cr.bottom, below.y);
        if (win_dpi != dpi::kBase) {
            sz.w = std::max(px(220), std::min(dpi::scale(sz.w, win_dpi), static_cast<int>(cr.right) - px(24)));
            sz.h = std::max(px(220), std::min(dpi::scale(sz.h, win_dpi), static_cast<int>(cr.bottom) - std::max(0, static_cast<int>(below.y)) - px(24)));
        }
        int x = ar.right - sz.w, y = ar.bottom + px(4);
        x = std::clamp<int>(x, wr.left + px(8), std::max<int>(wr.left + px(8), wr.right - sz.w - px(8)));
        refresh_ai_panel_if_stale();
        SetWindowPos(ai_panel_wnd, HWND_TOPMOST, x, y, sz.w, sz.h, SWP_SHOWWINDOW);
        fit_ai_panel_view();
        if (ai_panel_ctrl) {
            ai_panel_ctrl->put_IsVisible(TRUE);
            ai_panel_ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        SetForegroundWindow(ai_panel_wnd);
        ai_panel_closed_at = 0;
    }
    void open_ai_panel() {
        if (!hwnd || !ai_panel_wnd || !env) { open_page("perow://ai/"); return; }
        if (!ai_panel_view) {  // first use: the view is created, then shown
            ai_panel_show_when_ready = true;
            ensure_ai_panel_view();
            return;
        }
        show_ai_panel();
    }
    void toggle_ai_panel() {
        // A click on the AI button while the panel is open first deactivates it (it hides), so that click counts as
        // "close" and must not open it again.
        if (ai_panel_visible()) { close_ai_panel(); return; }
        if (ai_panel_closed_at && GetTickCount64() - ai_panel_closed_at < 250) return;
        open_ai_panel();
    }

    // ==================== BOOKMARKS BAR ====================
    // A row under the toolbar with the bookmarks (icon and title, at most 18 characters). Too many for the width: the
    // rest sits behind ». Left click opens in this tab, middle click or Ctrl+click in a new tab, right click shows a menu.
    // Same setting as Linux (bookmarks_bar_enabled); hidden in fullscreen like the toolbar.
    HWND bmbar = nullptr;
    int bmbar_hover = -1;  // slot index under the pointer, -2 for »
    bool bmbar_tracking = false;
    int bmbar_height() const { return (p2_bmbar_wanted() && !is_fullscreen) ? px(30) : 0; }  // [data] bar modes always / new tab only / never (part 2 file)
    void bmbar_changed() { if (bmbar && IsWindowVisible(bmbar)) InvalidateRect(bmbar, nullptr, FALSE); }
    void apply_bookmarks_bar() {
        clear_bm_icons();  // sized for the current UI scale
        layout();
        bmbar_changed();
    }
    void toggle_bookmarks_bar() {
        config.bookmarks_bar_enabled = !config.bookmarks_bar_enabled;
        config.save();
        apply_bookmarks_bar();
        set_toast(std::string("BOOKMARKS BAR -> ") + (config.bookmarks_bar_enabled ? "ON" : "OFF"));
        if (cur && cur->url.rfind("perow://settings", 0) == 0) navigate_tab(cur, "perow://settings/?tab=browsing");  // the switch follows the shortcut
    }
    void open_bookmark(const std::string& url, bool new_tab) {
        const std::string target = normalize_url(url, config);
        if (new_tab || !cur) open_tab(target, true);
        else navigate(target);
    }
    static std::wstring bm_label(const PageBookmark& b) {
        std::string t = b.title;
        if (t.empty()) { t = favicon_cache::host_of(b.url); if (t.empty()) t = b.url; }
        std::wstring w = to_wide(t);
        if (w.size() > 18) { w.resize(17); w += L'\x2026'; }
        return w;
    }
    struct BmSlot { RECT r; size_t index; };
    struct BmLayout { std::vector<BmSlot> slots; RECT more{0, 0, 0, 0}; bool has_more = false; };
    BmLayout bmbar_layout(HDC dc, int width, int height) const {
        BmLayout L;
        const auto& all = bookmarks.page_bookmarks();
        constexpr size_t kMaxButtons = 60;  // the rest only exist in the » list
        const int side = px(8), padx = px(8), icon = px(16), icon_gap = px(6), gap = px(2), more_w = px(28);
        const int top = px(3), bottom = height - px(3);
        std::vector<int> widths;
        HGDIOBJ old = SelectObject(dc, menu_font);
        for (size_t i = 0; i < all.size() && i < kMaxButtons; ++i) {
            const std::wstring lbl = bm_label(all[i]);
            SIZE sz{};
            GetTextExtentPoint32W(dc, lbl.c_str(), static_cast<int>(lbl.size()), &sz);
            widths.push_back(padx + icon + icon_gap + sz.cx + padx);
        }
        SelectObject(dc, old);
        int total = 0;
        for (int wv : widths) total += wv + gap;
        const bool all_fit = widths.size() == all.size() && total <= width - 2 * side;
        const int limit = all_fit ? width - side : width - side - more_w - gap;
        int x = side;
        for (size_t i = 0; i < widths.size(); ++i) {
            if (x + widths[i] > limit) break;
            L.slots.push_back(BmSlot{RECT{x, top, x + widths[i], bottom}, i});
            x += widths[i] + gap;
        }
        L.has_more = L.slots.size() < all.size();
        if (L.has_more) L.more = RECT{width - side - more_w, top, width - side, bottom};
        return L;
    }
    void paint_bmbar(HDC dc, const RECT& rc) {
        fill_rc(dc, rc, col.bar);
        fill_rc(dc, RECT{rc.left, rc.bottom - 1, rc.right, rc.bottom}, col.border);
        const auto& all = bookmarks.page_bookmarks();
        if (all.empty()) {
            draw_text_rc(dc, L"Bookmark a page with Ctrl+D and it shows up here", RECT{px(12), rc.top, rc.right - px(12), rc.bottom}, col.muted, menu_font,
                         DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            return;
        }
        const BmLayout L = bmbar_layout(dc, rc.right - rc.left, rc.bottom - rc.top);
        const int rad = std::min(corners::native_radius(config.corner_style, px(24), corner_px()), px(8));
        for (const BmSlot& s : L.slots) {
            const PageBookmark& b = all[s.index];
            if (bmbar_hover == static_cast<int>(s.index)) round_box(dc, s.r, rad, col.card, col.card, 1, col.bar);
            const int is = px(16), cy = (s.r.top + s.r.bottom) / 2;
            const RECT ir{s.r.left + px(8), cy - is / 2, s.r.left + px(8) + is, cy - is / 2 + is};
            if (HICON ic = bm_icon(b.url)) {
                DrawIconEx(dc, ir.left, ir.top, ic, is, is, 0, nullptr, DI_NORMAL);
            } else {  // no icon yet: the first letter of the title
                const std::wstring lbl = bm_label(b);
                draw_text_rc(dc, lbl.empty() ? std::wstring(L"?") : std::wstring(1, static_cast<wchar_t>(std::towupper(lbl[0]))), ir, col.muted, bold_font,
                             DT_CENTER | DT_VCENTER);
            }
            draw_text_rc(dc, bm_label(b), RECT{ir.right + px(6), s.r.top, s.r.right - px(6), s.r.bottom}, col.fg, menu_font, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
        if (L.has_more) {
            if (bmbar_hover == -2) round_box(dc, L.more, rad, col.card, col.card, 1, col.bar);
            draw_text_rc(dc, L"\x00BB", L.more, col.fg, bold_font, DT_CENTER | DT_VCENTER);
        }
    }
    // Slot index (into page_bookmarks()) under the point, -2 for », -1 for nothing.
    int bmbar_hit(int x, int y) {
        if (!bmbar) return -1;
        RECT rc{};
        GetClientRect(bmbar, &rc);
        HDC dc = GetDC(bmbar);
        const BmLayout L = bmbar_layout(dc, rc.right, rc.bottom);
        ReleaseDC(bmbar, dc);
        const POINT p{x, y};
        if (L.has_more && PtInRect(&L.more, p)) return -2;
        for (const BmSlot& s : L.slots) if (PtInRect(&s.r, p)) return static_cast<int>(s.index);
        return -1;
    }
    void bmbar_mouse_move(int x, int y) {
        const int hit = bmbar_hit(x, y);
        if (hit != bmbar_hover) { bmbar_hover = hit; InvalidateRect(bmbar, nullptr, FALSE); }
    }
    void bmbar_overflow_menu() {
        RECT rc{};
        GetClientRect(bmbar, &rc);
        HDC dc = GetDC(bmbar);
        const BmLayout L = bmbar_layout(dc, rc.right, rc.bottom);
        ReleaseDC(bmbar, dc);
        const auto& all = bookmarks.page_bookmarks();
        ctx_begin();
        for (size_t i = L.slots.size(); i < all.size() && ctx_actions.size() < 80; ++i) {
            std::wstring name = to_wide(all[i].title.empty() ? all[i].url : all[i].title);
            if (name.size() > 44) { name.resize(43); name += L'\x2026'; }
            const std::string url = all[i].url;
            ctx_add(name, [this, url]() { open_bookmark(url, false); });
        }
        if (menu_rows.empty()) return;
        POINT at{L.more.left, rc.bottom};
        ClientToScreen(bmbar, &at);
        ctx_show(at);
    }
    // button: 0 left, 1 middle, 2 right
    void bmbar_click(int button, int x, int y, bool ctrl) {
        const int hit = bmbar_hit(x, y);
        const auto& all = bookmarks.page_bookmarks();
        if (hit == -2) { if (button == 0) bmbar_overflow_menu(); return; }
        if (hit < 0 || static_cast<size_t>(hit) >= all.size()) return;
        const std::string url = all[static_cast<size_t>(hit)].url;
        if (button == 2) {
            ctx_begin();
            ctx_add(L"Open in new tab", [this, url]() { open_bookmark(url, true); }, false, L"\xE710");
            ctx_add(L"Copy link", [this, url]() { copy_text_win32(hwnd, url); set_toast("COPIED LINK: " + url); }, false, L"\xE71B");
            ctx_add(L"Remove bookmark", [this, url]() { p2_remove_bookmark_with_undo(url); }, false, L"\xE74D");  // [data] B94: with Undo
            POINT at{x, y};
            ClientToScreen(bmbar, &at);
            ctx_show(at);
            return;
        }
        if (button == 1 || ctrl) { open_bookmark_background(url); return; }  // [tabs] B72: middle / Ctrl+click opens behind the current tab
        open_bookmark(url, false);
    }

    // ==================== COMMAND PALETTE ====================
    // Ctrl+K: one box that finds open tabs, actions, bookmarks and visited pages. The matching and ranking is
    // command_palette.hpp (no window code, unit-tested); this part builds the rows and the owner-drawn popup.
    // Prefixes: > actions, @ tabs, * bookmarks, # history. Enter runs, Ctrl+Enter opens a page in a new tab.
    enum class PaletteKind { Tab, Action, Bookmark, History, Web };
    struct PaletteRow {
        PaletteKind kind = PaletteKind::Action;
        std::string label, detail, shortcut, action;
        int tab_id = 0;
        std::function<void()> fn;
    };
    HWND palette_wnd = nullptr;
    HWND palette_edit = nullptr;
    HBRUSH palette_brush = nullptr;
    std::vector<PaletteRow> palette_rows;
    int palette_sel = 0, palette_scroll = 0, palette_hover = -1;
    bool palette_hint_on = true;

    bool palette_visible() const { return palette_wnd && IsWindowVisible(palette_wnd); }
    int palette_pad() const { return px(10); }
    int palette_edit_h() const { return px(38); }
    int palette_row_h() const { return px(34); }
    int palette_rows_top() const { return palette_pad() + palette_edit_h() + (palette_hint_on ? px(24) : px(6)); }
    int palette_visible_rows() const { return std::min<int>(9, std::max<int>(1, static_cast<int>(palette_rows.size()))); }
    int palette_width() const {
        RECT cr{};
        GetClientRect(hwnd, &cr);
        return std::max(px(240), std::min(px(640), static_cast<int>(cr.right) - px(32)));
    }
    RECT palette_row_rect(int slot) const {
        const int top = palette_rows_top() + slot * palette_row_h();
        return RECT{palette_pad(), top, palette_width() - palette_pad(), top + palette_row_h()};
    }

    static std::string palette_pretty_url(const std::string& url) {  // no scheme, no "www.", no trailing slash
        if (!is_history_web_url(url)) return url;
        std::string t = suggest_url_key(url);
        if (!t.empty() && t.back() == '/') t.pop_back();
        return t.empty() ? url : t;
    }

    void palette_refill() {
        if (!palette_edit) return;
        if (p2_tab_search_mode) { tab_search_refill(); return; }  // [tabs] A54: Ctrl+Shift+E lists only the open tabs
        wchar_t buf[512] = {};
        GetWindowTextW(palette_edit, buf, 511);
        const std::string raw = to_utf8(buf);
        const palette::Query q = palette::parse_query(raw);
        using palette::Filter;
        const bool all = q.filter == Filter::All;
        std::vector<PaletteRow> cand;
        std::vector<palette::Item> items;
        auto add = [&](PaletteRow r, int floor = 0) {
            items.push_back({r.label, r.detail, floor});
            cand.push_back(std::move(r));
        };
        // 1. Open tabs, in tab order.
        if (all || q.filter == Filter::Tabs) {
            for (const auto& t : tabs) {
                PaletteRow r;
                r.kind = PaletteKind::Tab;
                r.tab_id = t->id;
                r.label = !t->title.empty() ? t->title : t->url;
                r.detail = t->url;
                add(std::move(r));
            }
        }
        // 2. Actions: the rebindable ones of keybinds.hpp (through run_action, the keybind dispatcher) and a few without a shortcut.
        if (all || q.filter == Filter::Actions) {
            auto key_of = [&](const std::string& id) {
                const auto list = keymap.combos(id);
                return list.empty() ? std::string() : keybinds::display(list.front());
            };
            auto bound = [&](const std::string& id) {
                const keybinds::Action* a = keybinds::find_action(id);
                if (!a) return;
                PaletteRow r;
                r.kind = PaletteKind::Action;
                r.label = a->label;
                r.shortcut = key_of(id);
                r.action = id;
                add(std::move(r));
            };
            auto extra = [&](const std::string& label, std::function<void()> fn) {
                PaletteRow r;
                r.kind = PaletteKind::Action;
                r.label = label;
                r.fn = std::move(fn);
                add(std::move(r));
            };
            static const char* kFirst[] = {"new_tab", "new_iso_tab", "reopen_tab", "bookmark", "history", "downloads", "settings",
                                           "find", "focus_url", "tab_switcher"};
            for (const char* id : kFirst) bound(id);
            extra("Bookmarks page", [this]() { open_tab("perow://bookmarks/", true); });
            extra("Reading list", [this]() { open_reading_list(); });
            extra("Notes", [this]() { open_tab("perow://notes/", true); });
            extra("Reader mode", [this]() { toggle_reader_mode(); });
            extra("Extensions", [this]() { open_tab("perow://extensions/", true); });
            extra("Clear browsing data", [this]() { open_page("perow://settings/?tab=privacy"); });
            for (const auto& a : keybinds::actions()) {
                const std::string id = a.id;
                if (id == "palette") continue;  // this very window
                if (std::find(std::begin(kFirst), std::end(kFirst), id) != std::end(kFirst)) continue;
                bound(id);
            }
            extra("Duplicate tab", [this]() { if (cur) open_tab(cur->url, true, cur->isolated, cur->tor); });
            extra("Share page", [this]() { copy_text_win32(hwnd, cur_url()); set_toast("Link copied: " + cur_url()); });
            extra("PEROW AI", [this]() { open_page("perow://ai/"); });
            extra("Check for updates", [this]() { check_for_updates(); });
        }
        // 3. Bookmarks and visited pages: the same sources and ranking as the address bar (suggest_combined), so the
        // privacy rules apply unchanged.
        const bool want_marks = all || q.filter == Filter::Bookmarks;
        const bool want_pages = all || q.filter == Filter::History;
        if (want_marks || want_pages) {
            if (q.text.empty()) {
                std::set<std::string> seen;  // only reachable with a prefix: the newest entries
                if (want_marks && !all) {
                    const auto& marks = bookmarks.page_bookmarks();
                    for (size_t i = marks.size(); i-- > 0 && cand.size() < palette::kMaxResults;) {
                        if (!is_history_web_url(marks[i].url) || !seen.insert(marks[i].url).second) continue;
                        PaletteRow r;
                        r.kind = PaletteKind::Bookmark;
                        r.label = marks[i].title.empty() ? palette_pretty_url(marks[i].url) : marks[i].title;
                        r.detail = marks[i].url;
                        add(std::move(r));
                    }
                }
                if (want_pages && !all) {
                    const auto& hist = privacy.history();
                    for (size_t i = hist.size(); i-- > 0 && cand.size() < palette::kMaxResults;) {
                        if (!is_history_web_url(hist[i]) || !search_query_from_url(hist[i]).empty() || !seen.insert(hist[i]).second) continue;
                        PaletteRow r;
                        r.kind = PaletteKind::History;
                        r.label = palette_pretty_url(hist[i]);
                        r.detail = hist[i];
                        add(std::move(r));
                    }
                }
            } else {
                std::vector<SuggestBookmark> marks;
                for (const auto& b : bookmarks.page_bookmarks()) marks.push_back(SuggestBookmark{b.url, b.title});
                for (const Suggestion& s : suggest_combined(privacy.history(), marks, q.text, all ? 16 : 40)) {
                    PaletteRow r;
                    if (s.kind == SuggestKind::Bookmark && want_marks) {
                        r.kind = PaletteKind::Bookmark;
                        r.label = is_history_web_url(s.label) ? palette_pretty_url(s.label) : s.label;
                    } else if (s.kind == SuggestKind::Page && want_pages) {
                        r.kind = PaletteKind::History;
                        r.label = palette_pretty_url(s.value);
                    } else {
                        continue;  // past and recommended searches are not pages
                    }
                    r.detail = s.value;
                    add(std::move(r), 300);  // already ranked by the address-bar rules: keep it listed
                }
            }
        }
        std::vector<PaletteRow> rows;
        for (size_t i : palette::rank(items, q.text)) rows.push_back(cand[i]);
        // 4. The last row always searches the web with what was typed.
        if (all && !q.text.empty()) {
            PaletteRow r;
            r.kind = PaletteKind::Web;
            r.label = "Search the web for \"" + q.text + "\"";
            r.detail = q.text;
            rows.push_back(std::move(r));
        }
        palette_rows = std::move(rows);
        palette_sel = 0;
        palette_scroll = 0;
        palette_hover = -1;
        palette_hint_on = raw.empty();
        palette_place();
        if (palette_wnd) InvalidateRect(palette_wnd, nullptr, FALSE);
    }

    // Size and position: centred over the page area near the top, as many rows as there are (at most nine).
    void palette_place() {
        if (!palette_wnd || !hwnd) return;
        const int w = palette_width();
        const int h = palette_rows_top() + palette_visible_rows() * palette_row_h() + palette_pad();
        POINT at{(0), 0};
        RECT cr{};
        GetClientRect(hwnd, &cr);
        at.x = std::max<LONG>(0, (cr.right - w) / 2);
        at.y = tool_y + home_bar_h() + bmbar_height() + px(14);
        ClientToScreen(hwnd, &at);
        SetWindowPos(palette_wnd, HWND_TOPMOST, at.x, at.y, w, h, SWP_NOACTIVATE | (palette_visible() ? 0 : SWP_SHOWWINDOW));
        const int mr = menu_radius(px(36));
        SetWindowRgn(palette_wnd, mr > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * mr, 2 * mr) : nullptr, TRUE);
        if (palette_edit) {
            const int eh = std::min(url_text_h, palette_edit_h() - px(4));
            MoveWindow(palette_edit, palette_pad() + px(12), palette_pad() + (palette_edit_h() - eh) / 2, w - 2 * palette_pad() - px(24), eh, TRUE);
        }
    }

    void toggle_palette() {
        if (palette_visible()) { close_palette(); return; }
        if (!hwnd || !palette_wnd || !palette_edit) { p2_tab_search_pending = false; return; }
        p2_tab_search_mode = p2_tab_search_pending;  // [tabs] A54: the same popup lists only the open tabs
        p2_tab_search_pending = false;
        hide_suggestions();
        hide_menu();
        close_ai_panel();
        if (palette_brush) DeleteObject(palette_brush);
        palette_brush = CreateSolidBrush(col.card);
        SetWindowTextW(palette_edit, L"");
        SendMessageW(palette_edit, WM_SETFONT, reinterpret_cast<WPARAM>(url_font), TRUE);
        palette_hint_on = true;
        palette_refill();
        ShowWindow(palette_wnd, SW_SHOW);
        SetForegroundWindow(palette_wnd);
        SetFocus(palette_edit);
        InvalidateRect(palette_wnd, nullptr, FALSE);
    }
    void close_palette(bool give_back_focus = true) {
        if (!palette_visible()) return;
        p2_tab_search_mode = false;
        ShowWindow(palette_wnd, SW_HIDE);
        if (give_back_focus && hwnd) SetForegroundWindow(hwnd);
    }
    void palette_select(int index) {
        const int n = static_cast<int>(palette_rows.size());
        if (n == 0) return;
        palette_sel = std::clamp(index, 0, n - 1);
        const int vis = palette_visible_rows();
        if (palette_sel < palette_scroll) palette_scroll = palette_sel;
        else if (palette_sel >= palette_scroll + vis) palette_scroll = palette_sel - vis + 1;
        InvalidateRect(palette_wnd, nullptr, FALSE);
    }
    // Runs a row: the palette closes first, the action starts on the next UI turn so focus is settled.
    void palette_run(size_t index, bool new_tab) {
        if (index >= palette_rows.size()) return;
        const PaletteRow r = palette_rows[index];  // a copy: the list is rebuilt when the palette is reused
        close_palette(true);
        post_ui([this, r, new_tab]() {
            switch (r.kind) {
                case PaletteKind::Tab: if (WinTab* t = find_tab_id(r.tab_id)) select_tab(t); break;
                case PaletteKind::Action:
                    if (!r.action.empty()) run_action(r.action);
                    else if (r.fn) r.fn();
                    break;
                case PaletteKind::Bookmark:
                case PaletteKind::History:
                    if (new_tab) open_tab(normalize_url(r.detail, config), true);
                    else navigate_typed(r.detail);
                    break;
                case PaletteKind::Web:
                    if (new_tab) open_tab(normalize_url(r.detail, config), true);
                    else navigate_typed(r.detail);
                    break;
            }
        });
    }
    // Keys of the open palette (message loop, before the browser shortcuts). true = handled here; everything else
    // (typing, Backspace, ...) reaches the edit.
    bool palette_key(WPARAM vk) {
        if (!palette_visible()) return false;
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const int n = static_cast<int>(palette_rows.size());
        auto step = [&](int delta) { if (n > 0) palette_select(((palette_sel + delta) % n + n) % n); };  // wraps at both ends
        if (vk == VK_ESCAPE) { close_palette(); return true; }
        if (vk == VK_DOWN) { step(1); return true; }
        if (vk == VK_UP) { step(-1); return true; }
        if (vk == VK_TAB && !ctrl) { step(shift ? -1 : 1); return true; }
        if (vk == VK_NEXT) { if (n > 0) palette_select(std::min(n - 1, palette_sel + 9)); return true; }
        if (vk == VK_PRIOR) { if (n > 0) palette_select(std::max(0, palette_sel - 9)); return true; }
        if (vk == VK_RETURN) { if (n > 0) palette_run(static_cast<size_t>(palette_sel), ctrl); return true; }
        return false;
    }
    int palette_hit(int x, int y) const {
        const POINT p{x, y};
        for (int k = 0; k < palette_visible_rows(); ++k) {
            const int idx = palette_scroll + k;
            if (idx >= static_cast<int>(palette_rows.size())) break;
            const RECT r = palette_row_rect(k);
            if (PtInRect(&r, p)) return idx;
        }
        return -1;
    }
    void palette_wheel(int delta) {
        const int n = static_cast<int>(palette_rows.size()), vis = palette_visible_rows();
        if (n <= vis) return;
        palette_scroll = std::clamp(palette_scroll + (delta > 0 ? -3 : 3), 0, n - vis);
        InvalidateRect(palette_wnd, nullptr, FALSE);
    }
    void paint_palette(HDC dc, const RECT& rc) {
        fill_rc(dc, rc, col.panel);
        round_box(dc, rc, menu_radius(px(36)), col.panel, col.border, 1, col.panel);
        const int pad = palette_pad();
        const RECT eb{pad, pad, rc.right - pad, pad + palette_edit_h()};
        round_box(dc, eb, ctl_radius(palette_edit_h()), col.card, col.border, 1, col.panel);
        if (palette_hint_on)
            draw_text_rc(dc, L"Prefix:  > actions    @ tabs    * bookmarks    # history", RECT{pad + px(6), eb.bottom, rc.right - pad, palette_rows_top()},
                         col.muted, menu_key_font, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        if (palette_rows.empty()) {
            draw_text_rc(dc, L"No matches", palette_row_rect(0), col.muted, menu_font, DT_LEFT | DT_VCENTER);
            return;
        }
        for (int k = 0; k < palette_visible_rows(); ++k) {
            const int idx = palette_scroll + k;
            if (idx >= static_cast<int>(palette_rows.size())) break;
            const PaletteRow& r = palette_rows[static_cast<size_t>(idx)];
            const RECT row = palette_row_rect(k);
            const bool sel = idx == palette_sel, hov = idx == palette_hover;
            if (sel || hov) round_box(dc, row, std::min(corners::native_radius(config.corner_style, row.bottom - row.top, corner_px()), px(8)),
                                      sel ? col.card : mix_color(col.panel, col.card, 0.5), sel ? col.accent : col.card, 1, col.panel);
            const RECT ir{row.left + px(8), row.top, row.left + px(34), row.bottom};
            WinTab* tab = r.kind == PaletteKind::Tab ? find_tab_id(r.tab_id) : nullptr;
            if (tab && tab->favicon && !tab->internal_doc) {
                const int is = px(16), cy = (row.top + row.bottom) / 2;
                DrawIconEx(dc, ir.left + px(4), cy - is / 2, tab->favicon, is, is, 0, nullptr, DI_NORMAL);
            } else {
                const wchar_t* fluent = r.kind == PaletteKind::Tab ? L"\xE774" : r.kind == PaletteKind::Bookmark ? L"\xE734"
                                        : r.kind == PaletteKind::History ? L"\xE81C" : r.kind == PaletteKind::Web ? L"\xE721" : L"\xE756";
                const wchar_t* plain = r.kind == PaletteKind::Bookmark ? L"*" : r.kind == PaletteKind::Web ? L"?" : r.kind == PaletteKind::Action ? L">" : L"o";
                draw_glyph(dc, fluent, plain, ir, col.muted);
            }
            const wchar_t* kind = r.kind == PaletteKind::Tab ? L"Tab" : r.kind == PaletteKind::Action ? L"Action"
                                  : r.kind == PaletteKind::Bookmark ? L"Bookmark" : r.kind == PaletteKind::History ? L"History" : L"Web";
            const int kind_w = px(74), mid_w = px(190);
            RECT kr{row.right - px(8) - kind_w, row.top, row.right - px(8), row.bottom};
            draw_text_rc(dc, kind, kr, col.muted, menu_key_font, DT_RIGHT | DT_VCENTER);
            std::wstring mid;
            if (!r.shortcut.empty()) mid = to_wide(r.shortcut);
            else if (r.kind == PaletteKind::Tab || r.kind == PaletteKind::Bookmark) mid = to_wide(palette_pretty_url(r.detail));
            RECT mr{kr.left - px(8) - mid_w, row.top, kr.left - px(8), row.bottom};
            const bool has_mid = !mid.empty() && (mr.left - ir.right > px(120));
            if (has_mid) draw_text_rc(dc, mid, mr, col.muted, menu_key_font, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
            draw_text_rc(dc, to_wide(r.label), RECT{ir.right, row.top, (has_mid ? mr.left : kr.left) - px(8), row.bottom}, col.fg, menu_font,
                         DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
    }

    // ==================== TAB SETUP AND WEBVIEW2 EVENTS ====================
    void setup_tab(WinTab* t, ICoreWebView2Controller* ctrl) {
        t->controller = ctrl;
        ctrl->get_CoreWebView2(&t->webview);
        if (!t->webview) return;
        std::shared_ptr<bool> ta = t->alive;
        ICoreWebView2* wvp = t->webview.Get();
        ctrl->put_ZoomFactor(config.ui_scale * config.default_zoom);
        layout();
        ComPtr<ICoreWebView2Settings> st;
        if (SUCCEEDED(wvp->get_Settings(&st)) && st) {
            ComPtr<ICoreWebView2Settings2> s2;
            if (SUCCEEDED(st.As(&s2)) && s2) s2->put_UserAgent(to_wide(build_user_agent()).c_str());
        }
        EventRegistrationToken token{};
        if (t->goudp_view) {
            // The app gets nothing of the browser: no bridge, no host objects, no dev tools, no context menu.
            if (st) {
                st->put_AreHostObjectsAllowed(FALSE);
                st->put_AreDevToolsEnabled(FALSE);
                st->put_AreDefaultContextMenusEnabled(FALSE);
            }
        } else {
            wvp->AddScriptToExecuteOnDocumentCreated(
                L"window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m));}}}};",nullptr);
            wvp->AddScriptToExecuteOnDocumentCreated(to_wide(kBootUserScript).c_str(),nullptr);
            wvp->AddScriptToExecuteOnDocumentCreated(to_wide(build_boot_flags_js()).c_str(),nullptr);
            wvp->ExecuteScript(to_wide(build_boot_flags_js()).c_str(), nullptr);
            p3_install_scripts(wvp);  // 2.7.0: scroll position reporter, strong password button
        }
        tab_attach_part0(t);  // Linux 2.7.0 part 0: scripts, permission prompts, notifications, certificate events
        if (!t->goudp_view) p1_setup_tab_events(t, ctrl);  // [2.7.0 port, part 1] page menu entries, permissions, link bar, zoom chip
        wvp->add_ContainsFullScreenElementChanged(
            Callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(
                [this, t, ta](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                    if (!*ta || t != cur) return S_OK;  // background tabs never drive fullscreen
                    BOOL fs = FALSE;
                    if (sender && SUCCEEDED(sender->get_ContainsFullScreenElement(&fs))) set_fullscreen(fs == TRUE, false);
                    return S_OK;
                }).Get(),
            &token);
        wvp->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (!*ta) return S_OK;
                if (t->goudp_view) {  // an app tab speaks only goudp, also in the background
                    LPWSTR value = nullptr;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value) {
                        std::string m = to_utf8(value);
                        if (m.size() <= 2 * 1024 * 1024 && m.rfind("goudp ", 0) == 0) go_udp_page_message(t, m.substr(6));
                    }
                    CoTaskMemFree(value);
                    return S_OK;
                }
                if (t != cur && t != split) return S_OK;  // ignore background tabs
                LPWSTR value=nullptr,source=nullptr;
                if(SUCCEEDED(args->TryGetWebMessageAsString(&value)) && value) {
                    args->get_Source(&source);handle_message(t,to_utf8(value),source?to_utf8(source):"");
                }
                CoTaskMemFree(value);CoTaskMemFree(source);return S_OK;
            }).Get(),&token);
        wvp->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                if (!*ta) return S_OK;
                LPWSTR raw=nullptr;args->get_Uri(&raw);std::string u=raw?to_utf8(raw):"";CoTaskMemFree(raw);
                if(t==cur && is_auto_media_fs)set_fullscreen(false,false);
                if(t->goudp_view) {  // the app may not navigate: only the browser loads its shell, once
                    if(t->pending_goudp && (u=="about:blank" || u.rfind("data:text/html",0)==0)) {t->pending_goudp=false;return S_OK;}
                    args->put_Cancel(TRUE);return S_OK;
                }
                if(is_goudp_url(u)) {  // a link to an app: only when the user clicked it
                    args->put_Cancel(TRUE);BOOL user=FALSE;args->get_IsUserInitiated(&user);
                    if(user)navigate_tab(t,u);
                    return S_OK;
                }
                if(has_legacy_scheme(u)) {  // an old link: loaded again as perow://
                    args->put_Cancel(TRUE);navigate_tab(t,migrate_legacy_scheme(u));return S_OK;
                }
                t->internal_doc=false;
                if(u=="about:blank" || u.rfind("data:text/html",0)==0) {
                    if(t->string_nav && t->pending_internal_doc) {t->string_nav=false;return S_OK;}
                    // Not started by the browser: the page reloads itself, or a back / forward gesture reached the empty
                    // entry a built-in page leaves in WebView2's history. Both show the page again, newly built.
                    if(t->pending_internal_doc) {args->put_Cancel(TRUE);navigate_tab(t,t->url);return S_OK;}
                    for(int step : {-1,1}) if(t->trail.peek(step).rfind("perow://",0)==0) {
                        args->put_Cancel(TRUE);const std::string to=t->trail.move(step);navigate_tab(t,to);return S_OK;
                    }
                    if(u=="about:blank")return S_OK;  // an empty pop-up its opener fills
                }
                t->pending_internal_doc=false;
                if(u.rfind("perow://",0)==0) {args->put_Cancel(TRUE);navigate_tab(t,u);return S_OK;}
                if(!parse_web_address(u).valid || config.tor_whole_browser || t->tor) {args->put_Cancel(TRUE);return S_OK;}
                t->url=u;apply_js_policy(t);tab_navigation_starting_part0(t,u);
                p3_on_nav_start(t,u);  // 2.7.0: back/forward flag, error-page mark, reader off
                if(t==cur){set_address(u);update_badges();}
                invalidate_tabbar();
                return S_OK;
            }).Get(),&token);
        wvp->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                args->put_Handled(TRUE);
                if(!*ta || t->goudp_view)return S_OK;
                LPWSTR raw=nullptr;args->get_Uri(&raw);const std::string u=migrate_legacy_scheme(raw?to_utf8(raw):"");CoTaskMemFree(raw);
                BOOL user=FALSE;args->get_IsUserInitiated(&user);
                if(p2_open_all_popup(t, u)) return S_OK;  // [data] B50: "Open all in tabs" on the bookmarks page
                if(!site_allows_popups(t) && !user) {set_toast("POP-UP BLOCKED (change it for this site in Site settings, or in Settings)");return S_OK;}  // [untagged] per-site pop-up choice
                if(is_goudp_url(u) || u.rfind("perow://",0)==0) {  // apps only on a click, built-in pages only from built-in pages
                    if(user && (is_goudp_url(u) || t->internal_doc))open_tab(u,true,t->isolated,t->tor);
                    return S_OK;
                }
                if(p3_background_link(t,u,user!=FALSE))return S_OK;  // 2.7.0: Ctrl/middle click -> background tab
                // The new tab stays linked to this page (sign-in windows need that) and shares its profile.
                if(t->internal_doc)open_tab(u,true,t->isolated,t->tor,t);
                else open_tab(u.empty()?"about:blank":u,true,t->isolated,t->tor,t,args);
                return S_OK;
            }).Get(),&token);
        wvp->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [this, t, ta](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                if (!*ta) return S_OK;
                LPWSTR title = nullptr;
                if (sender && SUCCEEDED(sender->get_DocumentTitle(&title)) && title && !p1_asleep(t)) t->title = to_utf8(title);  // an unloaded tab keeps its title
                CoTaskMemFree(title);
                p3_on_title(t);
                invalidate_tabbar();
                return S_OK;
            }).Get(),&token);
        ComPtr<ICoreWebView2_8> w8;
        if (SUCCEEDED(t->webview.As(&w8)) && w8) {
            w8->add_IsDocumentPlayingAudioChanged(Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
                [this, t, ta](ICoreWebView2*, IUnknown*) -> HRESULT {
                    if (!*ta) return S_OK;
                    ComPtr<ICoreWebView2_8> v;
                    BOOL on = FALSE;
                    if (t->webview && SUCCEEDED(t->webview.As(&v)) && v) v->get_IsDocumentPlayingAudio(&on);
                    t->audible = on != FALSE;
                    invalidate_tabbar();
                    return S_OK;
                }).Get(),&token);
            w8->add_IsMutedChanged(Callback<ICoreWebView2IsMutedChangedEventHandler>(
                [this, ta](ICoreWebView2*, IUnknown*) -> HRESULT { if (*ta) invalidate_tabbar(); return S_OK; }).Get(),&token);
        }
        ComPtr<ICoreWebView2_11> w11;
        if (!t->goudp_view && SUCCEEDED(t->webview.As(&w11)) && w11) {
            // The page's own context menu gets "Fill password on this page" (https websites only; see add_fill_context_items).
            w11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(
                [this, t, ta](ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* args) -> HRESULT {
                    if (*ta) add_fill_context_items(t, args);
                    return S_OK;
                }).Get(),&token);
        }
        ComPtr<ICoreWebView2_15> w15;
        if (SUCCEEDED(t->webview.As(&w15)) && w15) {
            w15->add_FaviconChanged(Callback<ICoreWebView2FaviconChangedEventHandler>(
                [this, t, ta](ICoreWebView2*, IUnknown*) -> HRESULT { if (*ta && !p1_asleep(t)) fetch_favicon(t); return S_OK; }).Get(),&token);
        }
        wvp->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
            [this, t, ta](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                if (!*ta || t->pending_internal_doc || t->internal_doc) return S_OK;
                LPWSTR src = nullptr;
                if (sender && SUCCEEDED(sender->get_Source(&src)) && src) {
                    std::string u = to_utf8(src);
                    if (u != "about:blank" && parse_web_address(u).valid) {
                        t->url = u;
                        if (t->native_step) t->trail.correct(u);
                        else t->trail.visit(u);
                        if (t == cur) { set_address(u); update_badges(); }
                    }
                }
                CoTaskMemFree(src);
                return S_OK;
            }).Get(),&token);
        wvp->add_ContentLoading(Callback<ICoreWebView2ContentLoadingEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs*) -> HRESULT {
                if (*ta && !t->goudp_view) p3_on_commit(t);  // 2.7.0: the page's own zoom, hidden elements
                return S_OK;
            }).Get(),&token);
        wvp->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT {
                if (*ta && t == cur) set_toast("The page engine stopped responding. Press reload, or restart the browser.");
                return S_OK;
            }).Get(),&token);
        ctrl->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
            [this, ta](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) -> HRESULT {
                if (!*ta) return S_OK;
                UINT key=0;COREWEBVIEW2_KEY_EVENT_KIND kind{};args->get_VirtualKey(&key);args->get_KeyEventKind(&kind);
                COREWEBVIEW2_PHYSICAL_KEY_STATUS phys{};args->get_PhysicalKeyStatus(&phys);
                const bool down=kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || kind==COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN;
                if(handle_key(key,phys.ScanCode,phys.IsExtendedKey==TRUE,down))args->put_Handled(TRUE);
                return S_OK;
            }).Get(),&token);
        wvp->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this, t, ta](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                if (!*ta || !t->webview) return S_OK;
                BOOL ok=FALSE;args->get_IsSuccess(&ok);if(!ok)debuglog::log("load","load failed");
                if(!ok && !t->pending_internal_doc && !t->internal_doc && !t->goudp_view && is_history_web_url(t->url)) {
                    COREWEBVIEW2_WEB_ERROR_STATUS status=COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                    args->get_WebErrorStatus(&status);
                    const std::string reason=web_error_text(status);
                    if(!reason.empty()) {if(!p3_http_fallback(t,reason))show_load_error(t, reason);return S_OK;}
                }
                t->internal_doc=t->pending_internal_doc && ok;
                t->native_step=false;
                if(is_web(t))last_web_tab=t->id;
                if(ok && !t->internal_doc && !t->goudp_view)t->webview->ExecuteScript(to_wide(extensions.build_all_active_script()).c_str(),nullptr);
                if(ok && !t->goudp_view)t->webview->ExecuteScript(to_wide(reskin::build_skin_broadcast_js(config)).c_str(),nullptr);
                // History (address-bar recommendations, perow://history): visited web pages, never with Tor.
                const bool private_tab=t->isolated || t->tor || config.tor_whole_browser;
                if(ok && !t->goudp_view && !t->internal_doc && !private_tab && is_history_web_url(t->url) && !p3_is_offline_copy(t->url))
                    privacy.record_history(t->url);
                if(ok && !t->goudp_view && !t->internal_doc && !private_tab)engagement_note_page(config, t->url);
                tab_navigation_completed_part0(t,ok!=FALSE);
                if(ok)p3_on_loaded(t);  // 2.7.0: reader default, dark pages, scroll position, bookmarks bar
                if(t==cur)update_badges();
                return S_OK;
            }).Get(),&token);
        ComPtr<ICoreWebView2_4> w4;
        if (!t->goudp_view && SUCCEEDED(t->webview.As(&w4)) && w4)
            w4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
                [this, ta](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                    if (*ta && args) start_download(args);
                    return S_OK;
                }).Get(), &token);
        if (t->opener_deferral) {
            t->pending_internal_doc = false;
            apply_js_policy(t);
            if (t->finish_opener(wvp)) return;  // WebView2 loads the pop-up's address itself
        }
        if (p1_lazy_skip_load(t)) return;  // [2.7.0 port, part 1] a restored tab loads when it is first shown (select_tab)
        navigate_tab(t, t->url);
    }

    // ==================== LOAD ERROR PAGE ====================
    // Words the load-error page (builtin_extra_pages.hpp) picks its artwork and text from; same vocabulary as Linux.
    static std::string web_error_text(COREWEBVIEW2_WEB_ERROR_STATUS st) {
        switch (st) {
            case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT: return "Connection timed out";
            case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_COMMON_NAME_IS_INCORRECT:
            case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED:
            case COREWEBVIEW2_WEB_ERROR_STATUS_CLIENT_CERTIFICATE_CONTAINS_ERRORS:
            case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_REVOKED:
            case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_IS_INVALID: return "The TLS certificate is not valid";
            case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED: return "Name not known: the host name could not be resolved";
            case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE: return "Server unreachable";
            case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED: return "No route: the network is offline";
            case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT: return "Connection refused";
            case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET: return "Connection reset";
            case COREWEBVIEW2_WEB_ERROR_STATUS_ERROR_HTTP_INVALID_SERVER_RESPONSE: return "Invalid server response";
            case COREWEBVIEW2_WEB_ERROR_STATUS_REDIRECT_FAILED: return "Redirect failed";
            // UNKNOWN is also what WebView2 reports for an HTTP 4xx/5xx answer: the site's own page has rendered then
            // (a 404, a Cloudflare challenge) and must stay. Cancelled and aborted loads are not failures either.
            default: return "";
        }
    }
    // Replaces the failed page with the error page. t->url stays the failing address, so Reload tries it again.
    void show_load_error(WinTab* t, const std::string& reason) {
        if (!t || !t->webview) return;
        std::string html = finish_builtin_page(p3_error_html(t, reason), config, false);
        html.insert(0, "<script>window.webkit={messageHandlers:{horeyeus:{postMessage:function(m){window.chrome.webview.postMessage(String(m))}}}};</script>");
        t->string_nav = true;
        t->pending_internal_doc = true;
        t->webview->NavigateToString(to_wide(html).c_str());
        if (t == cur) update_badges();  // the error page counts as "Not secure"
        set_toast("Page did not load: " + reason);
    }

    // ==================== 2.7.0 PORT, PART 3: MEMBERS ====================
#include "port_win_part3.inc"

    // ==================== 2.7.0 PORT, PART 3: PAGE-MESSAGE DISPATCH AND HOOKS ====================
    // The bodies are in port_win_part3.inc (Impl members, same file group); this is only the routing, so each message name
    // can be found here. Linux names are kept (handle_page_message in browser_ui.cpp).
    // The built-in 2.7.0 pages built by p3_page (port_win_part3.inc); the address test is here, next to the other routes.
    static bool p3_serves_page(const std::string& u) {
        return u.rfind("perow://cookies", 0) == 0 || u.rfind("perow://privacy-report", 0) == 0 ||
               u.rfind("perow://sessions", 0) == 0 || u.rfind("perow://shortcuts", 0) == 0 ||
               u.rfind("perow://source", 0) == 0 || u.rfind("perow://qr", 0) == 0 ||
               u.rfind("perow://page-info", 0) == 0 || u.rfind("perow://site-settings", 0) == 0 ||
               u.rfind("perow://clear-data", 0) == 0 || u.rfind("perow://recently-closed", 0) == 0 ||
               u.rfind("perow://onboarding", 0) == 0 || u.rfind("perow://history", 0) == 0;
    }

    // From an ordinary web page's own script (never trusted): scroll position, element picker, strong password.
    bool p3_web_message(WinTab* tab, const std::string& msg, const std::string& source) {
        if (tab->goudp_view) return false;
        if (msg.rfind("scroll-pos:", 0) == 0) { p3_scroll_pos(tab, msg.substr(11), source); return true; }
        if (msg.rfind("hide-element:", 0) == 0) { p3_hide_element(tab, msg.substr(13), source); return true; }
        if (msg.rfind("password-generate:", 0) == 0) { p3_password_web(tab, msg, source); return true; }
        return false;
    }

    // From a built-in page through the privileged bridge. True = used up. `page` gates what only one page may send.
    bool p3_trusted_message(WinTab* tab, const std::string& msg) {
        const std::string& page = tab->url;
        auto on = [&page](const char* prefix) { return page.rfind(prefix, 0) == 0; };
        auto starts = [&msg](const char* p) { return msg.rfind(p, 0) == 0; };
        auto arg = [&msg](const char* p) { return msg.substr(std::strlen(p)); };
        bool flag = false;
        if (starts("reopen-closed:")) { p3_reopen_closed(arg("reopen-closed:")); return true; }
        if (starts("download-open:") || starts("download-show:") || starts("download-copy-link:")) {
            p3_download_row(starts("download-open:") ? "open" : starts("download-show:") ? "show" : "copy", msg.substr(msg.find(':') + 1));
            return true;
        }
        if (starts("download-retry:")) { p3_download_retry(arg("download-retry:")); return true; }
        if (starts("site-pref-set:") && (on("perow://site-settings") || on("perow://page-info"))) { p3_site_pref(tab, false, arg("site-pref-set:")); return true; }
        if (starts("site-pref-clear:") && on("perow://site-settings")) { p3_site_pref(tab, true, arg("site-pref-clear:")); return true; }
        if (on("perow://sessions") && (starts("session-save:") || starts("session-open:") || starts("session-delete:"))) {
            const std::string verb = msg.substr(0, msg.find(':') + 1);
            p3_session(tab, verb, msg.substr(verb.size()));
            return true;
        }
        if (starts("cookie-delete:") && on("perow://cookies")) { p3_cookie_delete(tab, arg("cookie-delete:")); return true; }
        if (starts("clear-site-data:") && on("perow://page-info")) { p3_clear_site_data(arg("clear-site-data:")); return true; }
        if (starts("clear-data:") && on("perow://clear-data")) { p3_clear_data(tab, arg("clear-data:")); return true; }
        if (starts("history-remove:")) {
            const std::string url = p3win::json_str_field(arg("history-remove:"), "url");
            if (!url.empty()) { privacy.remove_history_entry(url); p3win::g_history_titles.keep_only(privacy.history()); }
            return true;
        }
        if (starts("history-export:") && on("perow://history")) { p3_history_export(arg("history-export:")); return true; }
        if (starts("import-bookmarks-html") && on("perow://import")) { p3_import_bookmarks_html(tab); return true; }
        if (starts("password-generate:") && on("perow://passwords")) { p3_password_page(tab, arg("password-generate:")); return true; }
        if (starts("cfg_gestures:")) {
            if (!p3_flag(arg("cfg_gestures:"), flag)) return true;
            config.mouse_gestures = flag;
            config.save();
            set_toast(std::string("MOUSE GESTURES -> ") + (flag ? "ON (saved; right-button gestures are not available with this page engine)" : "OFF"));
            return true;
        }
        if (starts("cfg_autofill:")) {
            if (!p3_flag(arg("cfg_autofill:"), flag)) return true;
            config.autofill_enabled = flag;
            config.save();
            set_toast(std::string("ADDRESS AUTOFILL -> ") + (flag ? "ON (fill from the menu: Fill address form)" : "OFF"));
            return true;
        }
        if (starts("autofill-save:") && on("perow://passwords")) { p3_autofill_save(arg("autofill-save:")); return true; }
        if ((msg == "autofill-delete" || msg == "autofill-delete:") && on("perow://passwords")) {
            config.autofill_profile.clear();
            config.save();
            set_toast("ADDRESS DELETED");
            return true;
        }
        if (starts("cfg_smooth_scroll:")) {
            if (!p3_flag(arg("cfg_smooth_scroll:"), flag)) return true;
            config.smooth_scrolling = flag;
            config.save();
            set_toast(std::string("SMOOTH SCROLLING -> ") + (flag ? "ON" : "OFF") + " (saved; WebView2 cannot switch it while running)");
            return true;
        }
        if (starts("cfg_min_font:")) {
            const std::string v = arg("cfg_min_font:");
            if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return true;
            config.min_font_size = UserConfig::clamp_min_font_size(std::stoll(v));
            config.save();
            set_toast(config.min_font_size ? "SMALLEST TEXT SIZE -> " + std::to_string(config.min_font_size) + " px (saved; WebView2 has no such control)"
                                           : std::string("SMALLEST TEXT SIZE -> OFF"));
            return true;
        }
        if (starts("cfg_bmbar_mode:")) {
            if (!config.set_bookmarks_bar_mode(arg("cfg_bmbar_mode:"))) return true;
            config.save();
            apply_bookmarks_bar();
            set_toast("BOOKMARKS BAR -> " + config.bookmarks_bar_mode_effective());
            return true;
        }
        if (starts("cfg_unload_minutes:")) {
            const std::string v = arg("cfg_unload_minutes:");
            if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return true;
            const long long n = std::stoll(v);
            if (!UserConfig::valid_unload_idle_minutes(n)) return true;
            config.unload_idle_tabs_minutes = static_cast<int>(n);
            config.save();
            set_toast(n ? "MEMORY SAVER -> UNLOAD TABS AFTER " + std::to_string(n) + " MIN" : std::string("MEMORY SAVER -> OFF"));
            return true;
        }
        if (starts("cfg_clear_cookies_exit:")) {
            if (!p3_flag(arg("cfg_clear_cookies_exit:"), flag)) return true;
            config.clear_cookies_on_exit = flag;
            config.save();
            set_toast(std::string("CLEAR COOKIES WHEN CLOSING -> ") + (flag ? "ON" : "OFF"));
            return true;
        }
        if (starts("cfg_cookie_keep:")) {
            if (msg.size() > 16 + 8192) return true;
            config.cookie_keep_sites = UserConfig::sanitize_cookie_keep_sites(arg("cfg_cookie_keep:"));
            config.save();
            if (on("perow://settings")) navigate_tab(tab, "perow://settings/?tab=privacy");  // the field shows the cleaned list
            set_toast(config.cookie_keep_sites.empty() ? "KEPT COOKIE SITES -> NONE" : "KEPT COOKIE SITES SAVED");
            return true;
        }
        if (msg == "reload_tabs") { p3_reload_tabs(); return true; }
        if (starts("cfg_confirm_close:")) {
            config.confirm_close_tabs = (arg("cfg_confirm_close:") == "1");
            config.save();
            set_toast(std::string("CONFIRM CLOSING MANY TABS -> ") + (config.confirm_close_tabs ? "ON" : "OFF"));
            return true;
        }
        if (msg == "cfg_reset_defaults" && on("perow://settings")) { p3_reset_defaults(); return true; }
        if (starts("cfg_ask_download:")) {
            if (!p3_flag(arg("cfg_ask_download:"), flag)) return true;
            config.ask_download_location = flag;
            config.save();
            set_toast(std::string("ASK WHERE TO SAVE DOWNLOADS -> ") + (flag ? "ON" : "OFF"));
            return true;
        }
        if (starts("cfg_startup_url:")) {
            const std::string v = arg("cfg_startup_url:");
            if (!v.empty() && !UserConfig::valid_startup_url(v)) { set_toast("That start-up address is not accepted: use http://, https:// or perow://"); return true; }
            config.startup_url = v;
            config.save();
            set_toast(v.empty() ? "START-UP PAGE: the usual start" : "START-UP PAGE SAVED");
            return true;
        }
        if (starts("cfg_spell:") || starts("cfg_spell_langs:")) {
            // WebView2 has no run-time switch for the spelling checker: the choice is saved and read by the next start.
            if (starts("cfg_spell:")) {
                if (!p3_flag(arg("cfg_spell:"), flag)) return true;
                config.spell_check = flag;
            } else {
                if (msg.size() > 200) return true;
                config.spell_check_languages = UserConfig::sanitize_spell_languages(arg("cfg_spell_langs:"));
            }
            config.save();
            set_toast(std::string("SPELL CHECK -> ") + (config.spell_check ? "ON" : "OFF") + " (saved; WebView2 cannot switch it while running)");
            return true;
        }
        if (starts("cfg_adblock:")) {
            if (!p3_flag(arg("cfg_adblock:"), flag)) return true;
            config.adblock_enabled = flag;
            config.save();
            set_toast("Saved. Filter lists are not applied by this page engine yet.");
            return true;
        }
        if (starts("cfg_filter_list:")) {
            const std::string v = arg("cfg_filter_list:");
            if (!v.empty() && !UserConfig::valid_filter_list_path(v)) { set_toast("The filter list needs a full file path."); return true; }
            config.filter_list_path = v;
            config.save();
            if (!v.empty() && !config.filter_list_file_exists()) set_toast("That file does not exist or is not a regular file.");
            return true;
        }
        if (starts("cfg_force_dark:")) {
            config.force_dark_web = (arg("cfg_force_dark:") == "1");
            config.save();
            force_dark_setting_changed();  // open web tabs follow at once
            set_toast(std::string("DARK WEBSITES -> ") + (config.force_dark_web ? "ON" : "OFF"));
            return true;
        }
        if (starts("cfg_search_keywords:")) { p3_search_keywords(arg("cfg_search_keywords:")); return true; }
        if (starts("top-site-hide:")) {
            const std::string payload = arg("top-site-hide:");
            const std::string host = p3win::json_str_field(payload, "host");
            if (!host.empty() && host.size() <= 255) {
                const bool undo = payload.find("\"undo\"") != std::string::npos && payload.find("true", payload.find("\"undo\"")) != std::string::npos;
                if (undo ? config.unhide_top_site(host) : config.hide_top_site(host)) config.save();
            }
            return true;
        }
        if (starts("bookmark-keyword:") && on("perow://bookmarks")) { p3_bookmark_keyword(arg("bookmark-keyword:")); return true; }
        if (starts("bookmark-edit:") && on("perow://bookmarks")) { p3_bookmark_edit_move(false, arg("bookmark-edit:")); return true; }
        if (starts("bookmark-move:") && on("perow://bookmarks")) { p3_bookmark_edit_move(true, arg("bookmark-move:")); return true; }
        if (starts("reading-open-offline:") && on("perow://reading")) { p3_reading_open_offline(tab, arg("reading-open-offline:")); return true; }
        // Reading list buttons (with the colon, as on the page_messages list).
        if ((starts("reading_toggle:") || starts("reading_remove:") || starts("reading_open:")) && on("perow://reading")) {
            const size_t colon = msg.find(':');
            const std::string verb = msg.substr(0, colon + 1);
            const std::string rurl = msg.substr(colon + 1);
            if (rurl.size() > ReadingList::kMaxUrl) return true;
            bool changed = false;
            if (verb == "reading_toggle:") changed = reading.toggle_read(rurl);
            else if (verb == "reading_remove:") {
                std::string offline;
                changed = reading.remove(rurl, offline);
                p3_delete_offline_copy(offline);  // the offline copy goes with the item
            }
            else if (verb == "reading_open:") reading.set_read(rurl, true);  // the link itself navigates; no reload
            if (changed) navigate_tab(tab, "perow://reading/");
            return true;
        }
        return false;
    }

    // ==================== WEBVIEW2 ENGINE STARTUP ====================
    void init_webview() {
        part0_load_profile();  // closed tabs and per-site preferences (Linux 2.7.0 part 0)
        std::wstring user_data = to_wide(privacy.data_dir());
        std::shared_ptr<bool> ia = alive;
        const HRESULT started = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, user_data.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this, ia](HRESULT hr, ICoreWebView2Environment* created_env) -> HRESULT {
                    if (!*ia) return S_OK;
                    if (FAILED(hr) || !created_env) { engine_failed(FAILED(hr) ? hr : E_FAIL); return S_OK; }
                    env = created_env;
                    p1_open_startup_tabs();  // [2.7.0 port, part 1] restore (lazily), start-up page, first run, AI choice
                    prune_bookmark_icons();
                    SetTimer(hwnd, kIconFetchTimer, 6000, nullptr);  // not while the first page is loading
                    p1_after_start();  // [2.7.0 port, part 1] data files, crash recovery, timers
                    return S_OK;
                }).Get());
        if (FAILED(started)) engine_failed(started);
        else if (!engine_ok) SetTimer(hwnd, kEngineTimer, kEngineTimeoutMs, nullptr);  // it can die without calling back
    }

    // ==================== TAB DRAG AND DROP ====================
    // tab drag (tab_drag.hpp): press + move past 8px. The pill follows the pointer along the strip and the
    // other tabs take their new slots as it passes them. Letting go well outside the strip or the window opens the
    // tab in a new window; letting go over another PEROW window's tab strip moves it there.
    struct TabDragState {
        int tab_id = 0;
        bool pressed = false;   // button 1 is down on the tab
        bool active = false;    // moved past the threshold: a drag, not a click
        bool out = false;       // pointer is outside the strip / window
        POINT press{0, 0};      // tab bar coordinates of the press
        int grab = 0;           // pointer position inside the tab at the press
        double visual = 0;      // where the dragged pill is drawn (left edge, tab bar coordinates)
        int orig_index = -1;    // slot at the press: Escape puts the tab back there
        POINT last{0, 0};       // latest pointer (tab bar coordinates), for edge scrolling without motion
    } tab_drag;

    // Settings -> tab_drag_mode: "instant" skips the slides, "off" leaves only the pull-out.
    bool tab_rearrange_on() const { return config.tab_drag_mode != "off"; }
    bool tab_slides_on() const { return config.tab_drag_mode == "animated" && config.page_animations && client_animations_on(); }

    void tab_drag_reset() {
        tab_drag = TabDragState{};
        invalidate_tabbar();
    }

    double tab_slide_offset(const WinTab* t) const {
        if (!t || t->slide_start == 0) return 0.0;
        return tabdrag::slide_offset(t->slide_from, static_cast<double>(GetTickCount64() - t->slide_start));
    }
    // `t` jumped by `delta` px along the strip: it is drawn where it was and eases into its new slot.
    void start_slide(WinTab* t, double delta) {
        if (!t || !tab_slides_on() || delta == 0) return;
        t->slide_from = tab_slide_offset(t) - delta;
        t->slide_start = GetTickCount64();
        ensure_slide_timer();
    }
    void ensure_slide_timer() {
        if (!tabbar) return;
        slide_tick = GetTickCount64();
        SetTimer(tabbar, kTabSlideTimer, 15, nullptr);
    }

    // kTabSlideTimer: slides, Escape and edge scrolling during a drag. Stops itself when nothing moves.
    void tab_slide_step() {
        const ULONGLONG now = GetTickCount64();
        const double dt = static_cast<double>(now - slide_tick);
        slide_tick = now;
        bool busy = false;
        for (const auto& t : tabs) {
            if (t->slide_start == 0) continue;
            if (static_cast<double>(now - t->slide_start) >= tabdrag::kSlideMs) { t->slide_start = 0; t->slide_from = 0; }
            else busy = true;
        }
        if (tab_drag.active) {
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { tab_drag_cancel(); return; }
            busy = true;
            RECT rc{};
            GetClientRect(tabbar, &rc);
            const TabGeom g = tab_geom(rc.right, rc.bottom);
            if (!g.vertical && g.scroll_max > 0 && !tab_drag.out && tab_rearrange_on()) {
                const double v = tabdrag::edge_scroll_speed(tab_drag.last.x - g.lo, g.hi - g.lo);
                const int step = static_cast<int>(std::lround(v * std::min(dt, 50.0)));
                const int before = strip_scroll;
                strip_scroll = std::clamp(strip_scroll + step, 0, g.scroll_max);
                if (strip_scroll != before) tab_drag_motion(tab_drag.last.x, tab_drag.last.y);  // slots moved under the held tab
            }
        }
        if (!busy) KillTimer(tabbar, kTabSlideTimer);
        invalidate_tabbar();
    }

    // Escape during a drag: the tab goes back to its slot and nothing opens.
    void tab_drag_cancel() {
        WinTab* t = find_tab_id(tab_drag.tab_id);
        const int from = t ? tab_index(t) : -1;
        const int to = tab_drag.orig_index;
        const double visual = tab_drag.visual;
        tab_drag_reset();
        if (GetCapture() == tabbar) ReleaseCapture();
        if (!t || from < 0) return;
        if (to >= 0 && to != from) move_tab_animated(static_cast<size_t>(from), static_cast<size_t>(to));
        settle_dragged(t, visual);
    }

    // The dragged tab is let go at `visual`: it eases from there into its slot.
    void settle_dragged(WinTab* t, double visual) {
        std::vector<int> starts, sizes;
        tab_slots(starts, sizes);
        const int i = tab_index(t);
        if (i < 0 || static_cast<size_t>(i) >= starts.size()) return;
        t->slide_start = 0;
        start_slide(t, starts[static_cast<size_t>(i)] - visual);
    }

    // Reorder during a drag: the tabs between the two slots slide into their new places.
    void move_tab_animated(size_t from, size_t to) {
        if (from >= tabs.size() || to >= tabs.size() || from == to) return;
        std::vector<int> starts, sizes;
        tab_slots(starts, sizes);
        const WinTab* dragged = tabs[from].get();
        if (starts.size() == tabs.size()) {
            const tabdrag::Reordered r = tabdrag::reorder_layout(starts, sizes, from, to);
            for (size_t k = 0; k < tabs.size(); ++k)
                if (tabs[k].get() != dragged && r.deltas[k] != 0) start_slide(tabs[k].get(), r.deltas[k]);
        }
        move_tab(from, to);
    }

    // Scrolls the horizontal strip so `t` is fully in view.
    void reveal_tab(const WinTab* t) {
        if (!tabbar || !t) return;
        RECT rc{};
        GetClientRect(tabbar, &rc);
        const TabGeom g = tab_geom(rc.right, rc.bottom);
        const int i = tab_index(t);
        if (g.vertical || g.scroll_max <= 0 || i < 0 || static_cast<size_t>(i) >= g.tabs.size()) return;
        const RECT& r = g.tabs[static_cast<size_t>(i)];
        int s = strip_scroll;
        if (r.left < g.lo) s -= g.lo - r.left;
        else if (r.right > g.hi) s += r.right - g.hi;
        strip_scroll = std::clamp(s, 0, g.scroll_max);
        invalidate_tabbar();
    }

    // Slots of every tab along the strip, in tabs order.
    void tab_slots(std::vector<int>& starts, std::vector<int>& sizes) const {
        starts.clear();
        sizes.clear();
        RECT rc{};
        GetClientRect(tabbar, &rc);
        const TabGeom g = tab_geom(rc.right, rc.bottom);
        for (const RECT& r : g.tabs) {
            starts.push_back(g.vertical ? r.top : r.left);
            sizes.push_back(g.vertical ? r.bottom - r.top : r.right - r.left);
        }
    }

    void move_tab(size_t from, size_t to) {
        if (from >= tabs.size() || to >= tabs.size() || from == to) return;
        auto moving = std::move(tabs[from]);
        tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(from));
        tabs.insert(tabs.begin() + static_cast<std::ptrdiff_t>(to), std::move(moving));
        hover_tab = -1;
        hover_close = false;
        invalidate_tabbar();
    }

    void tab_drag_motion(int mx, int my) {
        WinTab* t = find_tab_id(tab_drag.tab_id);
        if (!t) { tab_drag_reset(); return; }
        tab_drag.last = POINT{mx, my};
        if (!tab_drag.active) {
            if (!tabdrag::exceeds_threshold(mx - tab_drag.press.x, my - tab_drag.press.y)) return;
            tab_drag.active = true;
            tab_drag.orig_index = tab_index(t);
            ensure_slide_timer();  // Escape and edge scrolling are checked on its ticks
        }
        RECT rc{};
        GetClientRect(tabbar, &rc);
        POINT in_main{mx, my};
        MapWindowPoints(tabbar, hwnd, &in_main, 1);
        RECT mrc{};
        GetClientRect(hwnd, &mrc);
        const bool vertical = strip_vertical();
        // Along the strip the pointer may overshoot the window a little and still rearrange (tabdrag::left_window).
        tab_drag.out = tabdrag::pulled_out(vertical ? mx : my, vertical ? rc.right : rc.bottom) ||
                       tabdrag::left_window(vertical ? in_main.y : in_main.x, vertical ? in_main.x : in_main.y,
                                            vertical ? mrc.bottom : mrc.right, vertical ? mrc.right : mrc.bottom);
        std::vector<int> starts, sizes;
        tab_slots(starts, sizes);
        const int idx = tab_index(t);
        if (idx >= 0 && static_cast<size_t>(idx) < starts.size()) {
            const size_t cur_i = static_cast<size_t>(idx);
            if (!tab_rearrange_on()) tab_drag.visual = starts[cur_i];  // stays in place; only the pull-out works
            else {
                // A pinned tab stays among the pinned ones, any other behind them.
                const auto range = chrome::group_range(pinned_flags(), cur_i);
                const size_t lo_i = std::min(range.first, starts.size() - 1), hi_i = std::min(range.second, starts.size() - 1);
                tab_drag.visual = tabdrag::clamp_start((vertical ? my : mx) - tab_drag.grab, starts[lo_i], starts[hi_i] + sizes[hi_i], sizes[cur_i]);
            }
            if (!tab_drag.out && tab_rearrange_on()) {
                const size_t target = pin_clamped_slot(t, tabdrag::target_index_visual(starts, sizes, cur_i, tab_drag.visual));
                if (target != cur_i) move_tab_animated(cur_i, target);
            }
        }
        invalidate_tabbar();
    }

    // Starts another browser process showing `url` (a second window).
    bool spawn_window(const std::string& url) {
        wchar_t exe[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) return false;
        std::string arg;
        for (char c : url) { if (c == '"') arg += "%22"; else arg.push_back(c); }  // never a quote inside the quoted argument
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\" \"" + to_wide(arg) + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    // The dragged tab was let go outside this window's strip (screen position `at`).
    void tab_drop_outside(WinTab* t, POINT at) {
        if (tab_index(t) < 0) return;
        if (config.tor_whole_browser || t->tor) { set_toast("Tor tabs stay in this window."); return; }
        if (t->isolated) { set_toast("Isolated tabs stay in this window."); return; }
        // Only the address and a label travel: no cookies, no session, no bridge token (see tab_drag.hpp).
        const std::string payload = tabdrag::encode_payload(t->url, t->title);
        if (payload.empty()) { set_toast("This tab stays in this window."); return; }
        HWND under = WindowFromPoint(at);
        HWND top = under ? GetAncestor(under, GA_ROOT) : nullptr;
        wchar_t cls[64] = {};
        if (under && top && top != hwnd && GetClassNameW(under, cls, 63) && std::wstring(cls) == L"PerowTabBar") {
            COPYDATASTRUCT cds{};
            cds.dwData = kTabCopyData;
            cds.cbData = static_cast<DWORD>(payload.size());
            cds.lpData = const_cast<char*>(payload.data());
            DWORD_PTR taken = 0;
            if (SendMessageTimeoutW(top, WM_COPYDATA, reinterpret_cast<WPARAM>(hwnd), reinterpret_cast<LPARAM>(&cds),
                                    SMTO_ABORTIFHUNG, 3000, &taken) && taken == 1) {
                if (tabs.size() > 1) close_tab(t);  // never the last tab: then the other window just got a copy
                return;
            }
            set_toast("Could not move the tab to that window.");
            return;
        }
        if (!spawn_window(t->url)) { set_toast("Could not open a new window."); return; }
        set_toast("Opened in a new window");
        if (tabs.size() > 1) close_tab(t);
    }

    // A tab handed over by another window (WM_COPYDATA): validated, opened here under this window's own privacy
    // mode, and put in the slot under the pointer. Returns true when it was taken.
    bool accept_tab_payload(const char* data, size_t len) {
        const auto payload = tabdrag::decode_payload(data, len);
        if (!payload || !env || !hwnd) return false;
        WinTab* nt = open_tab(payload->url, true);
        if (!nt) return false;
        POINT cp{};
        if (GetCursorPos(&cp) && ScreenToClient(tabbar, &cp)) {
            std::vector<int> starts, sizes;
            tab_slots(starts, sizes);
            const int idx = tab_index(nt);
            if (idx >= 0 && static_cast<size_t>(idx) < starts.size())
                move_tab(static_cast<size_t>(idx), pin_clamped_slot(nt, tabdrag::target_index(starts, sizes, static_cast<size_t>(idx), strip_vertical() ? cp.y : cp.x)));
        }
        SetForegroundWindow(hwnd);
        return true;
    }

    // ==================== NATIVE DRAWING ====================
    // lo..hi: the stretch of a horizontal strip the tabs show in; scroll_max > 0 when they need more and scroll.
    struct TabGeom {
        std::vector<RECT> tabs; std::vector<RECT> closes; RECT plus{0, 0, 0, 0}; bool vertical = false;
        int lo = 0, hi = 0, scroll_max = 0;
    };

    // 0..1 eased progress of the tab growing in (1 when none is animating).
    double tab_anim_progress(const WinTab* t) const {
        if (!t || anim_tab_id == 0 || t->id != anim_tab_id) return 1.0;
        return ease_out_cubic(static_cast<double>(GetTickCount64() - anim_start) / static_cast<double>(kTabAnimMs));
    }
    void tab_anim_step() {
        if (!tabbar) return;
        if (anim_tab_id == 0 || GetTickCount64() - anim_start >= kTabAnimMs) { KillTimer(tabbar, kTabAnimTimer); anim_tab_id = 0; }
        invalidate_tabbar();
    }

    TabGeom tab_geom(int width, int height) const {
        const chrome::Metrics m = sm();
        const bool vertical = strip_vertical();
        const int close_w = std::min(m.button, vertical ? m.strip_h : height);
        const chrome::StripGeom sg = chrome::strip_geom(tabs.size(), width, height, vertical, plus_at(), m, close_w);
        auto rc = [](const chrome::Box& b) { return RECT{b.x, b.y, b.x + b.w, b.y + b.h}; };
        TabGeom g;
        g.vertical = vertical;
        for (const auto& b : sg.tabs) g.tabs.push_back(rc(b));
        for (const auto& b : sg.closes) g.closes.push_back(rc(b));
        g.plus = rc(sg.plus);
        if (!vertical) {
            // Tabs shrink with the window down to the "Smallest tab size" setting, then the strip scrolls. The active
            // tab keeps room for its title and close button; a playing tab too small for its speaker gets a little more.
            const bool has_plus = plus_at() != chrome::PlusAt::Toolbar;
            const int plus_w = has_plus ? m.strip_h + m.gap : 0;
            g.lo = m.pad + (plus_at() == chrome::PlusAt::Start ? plus_w : 0);
            g.hi = std::max(g.lo, width - m.pad - (plus_at() == chrome::PlusAt::End ? plus_w : 0));
            const int avail = g.hi - g.lo;
            const int smallest = px(chrome::tab_min_width(config.tab_min_size, chrome::metrics(config.beta.get(beta::kDensity), tab_place())));
            // Pinned tabs take a small fixed width each (icon only); the others share what is left.
            const size_t np = chrome::pinned_count(pinned_flags());
            const int pinned_w = px(chrome::kPinnedTabW);
            const int active_min = (cur && cur->pinned) ? 0 : px(120);
            chrome::TabFit fit = chrome::tab_fit_pinned(tabs.size(), np, avail, m.gap, pinned_w, smallest, m.tab_max, active_min);
            int speakers = 0, speaker_extra = 0;
            for (const auto& t : tabs) if (!t->pinned && t.get() != cur && (t->audible || is_muted(t.get()))) ++speakers;
            if (speakers > 0 && fit.tab < px(72)) {
                speaker_extra = px(22);
                fit = chrome::tab_fit_pinned(tabs.size(), np, avail - speakers * speaker_extra, m.gap, pinned_w, smallest, m.tab_max, active_min);
                if (fit.tab >= px(72)) speaker_extra = 0;
            }
            int x = g.lo;
            for (size_t i = 0; i < tabs.size() && i < g.tabs.size(); ++i) {
                const WinTab* t = tabs[i].get();
                if (t->group_hidden) { g.tabs[i] = RECT{x, 0, x, height}; g.closes[i] = g.tabs[i]; continue; }  // [2.7.0 port, part 1] collapsed group
                const bool speaker = !t->pinned && t != cur && (t->audible || is_muted(t));
                const int w = t->pinned ? pinned_w : (t == cur ? fit.active : fit.tab) + (speaker ? speaker_extra : 0);
                g.tabs[i] = RECT{x, 0, x + w, height};
                g.closes[i] = t->pinned ? RECT{x + w, 0, x + w, height} : RECT{x + w - close_w, 0, x + w, height};  // pinned: no close button
                x += w + m.gap;
            }
            const int content = tabs.empty() ? 0 : x - m.gap - g.lo;
            g.scroll_max = std::max(0, content - avail);
            const int s = std::clamp(strip_scroll, 0, g.scroll_max);
            for (size_t i = 0; i < g.tabs.size(); ++i) { OffsetRect(&g.tabs[i], -s, 0); OffsetRect(&g.closes[i], -s, 0); }
            if (plus_at() == chrome::PlusAt::End) {
                // Right after the last tab while they all fit; pinned to the end once the strip scrolls.
                const int pl = std::min(x - s, g.hi + m.gap);
                g.plus = RECT{pl, 0, pl + m.strip_h, height};
            }
        }
        // A new tab grows from zero to its final size along the strip; later tabs and a + at the end shift with
        // it. Hit-testing and drag slots use this same geometry.
        for (size_t i = 0; i < tabs.size() && i < g.tabs.size(); ++i) {
            const double p = tab_anim_progress(tabs[i].get());
            if (p >= 1.0) continue;
            RECT& r = g.tabs[i];
            const int full = vertical ? r.bottom - r.top : r.right - r.left;
            const int len = static_cast<int>(std::lround(full * p));
            const int back = full - len + m.gap - static_cast<int>(std::lround(m.gap * p));
            auto shift = [&](RECT& x) { OffsetRect(&x, vertical ? 0 : -back, vertical ? -back : 0); };
            if (vertical) {
                r.bottom = r.top + len;
                g.closes[i].bottom = r.bottom;
            } else {
                r.right = r.left + len;
                g.closes[i] = RECT{std::max<LONG>(r.left, r.right - close_w), r.top, r.right, r.bottom};
            }
            for (size_t k = i + 1; k < g.tabs.size(); ++k) { shift(g.tabs[k]); shift(g.closes[k]); }
            if (plus_at() == chrome::PlusAt::End) shift(g.plus);
        }
        return g;
    }

    RECT caption_rect(int kind, int width) const {  // 1 minimize, 2 maximize, 3 close; 46x32, right-aligned
        const int cw = px(46), h = cap_row_h();
        const int right = width - (3 - kind) * cw;
        return RECT{right - cw, 0, right, h};
    }
    int caption_at(int x, int y, int width) const {
        const POINT p{x, y};
        for (int k = 1; k <= 3; ++k) { const RECT r = caption_rect(k, width); if (PtInRect(&r, p)) return k; }
        return 0;
    }
    void draw_caption(HDC dc, const RECT& r, int kind) {
        const bool hov = hover_caption == kind;
        fill_rc(dc, r, hov ? (kind == 3 ? col.danger : col.card) : col.bar);
        const COLORREF fgc = (hov && kind == 3) ? col.on_danger : (window_active ? col.fg : col.muted);
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, s = px(5);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1)), fgc);
        HGDIOBJ op = SelectObject(dc, pen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        if (kind == 1) { MoveToEx(dc, cx - s, cy, nullptr); LineTo(dc, cx + s + 1, cy); }
        else if (kind == 2 && !IsZoomed(hwnd)) { Rectangle(dc, cx - s, cy - s, cx + s + 1, cy + s + 1); }
        else if (kind == 2) {
            const int o = px(2);
            Rectangle(dc, cx - s, cy - s + o, cx + s - o + 1, cy + s + 1);
            MoveToEx(dc, cx - s + o, cy - s + o, nullptr); LineTo(dc, cx - s + o, cy - s); LineTo(dc, cx + s, cy - s);
            LineTo(dc, cx + s, cy + s - o); LineTo(dc, cx + s - o, cy + s - o);
        } else {
            MoveToEx(dc, cx - s, cy - s, nullptr); LineTo(dc, cx + s + 1, cy + s + 1);
            MoveToEx(dc, cx + s, cy - s, nullptr); LineTo(dc, cx - s - 1, cy + s + 1);
        }
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(pen);
    }

    // Glyph from icon_font (Fluent/MDL2 codepoint), or the plain text when only the fallback face exists.
    void draw_glyph(HDC dc, const wchar_t* fluent, const wchar_t* text, const RECT& r, COLORREF c) {
        if (icons_fluent && icon_font) draw_text_rc(dc, fluent, r, c, icon_font, DT_CENTER | DT_VCENTER);
        else draw_text_rc(dc, text, r, c, bold_font, DT_CENTER | DT_VCENTER);
    }

    // Corner size of a tab for its look: the corner setting still wins when it is not "round".
    int tab_radius(const chrome::TabLook& lk, int h) const {
        if (lk.mark == chrome::Mark::ShortLine || config.corner_style != "round") return menu_radius(h);
        if (lk.radius < 0) return h / 2;
        return std::min(px(lk.radius), h / 2);
    }

    // Where a tab's pieces go (tab `r` already shifted to where it is drawn). Close button: always on the active tab;
    // on the others per Settings ("hover" | "always" | "active"), and only on the active one once tabs are small.
    // Too narrow for a few letters beside its buttons, a tab shows only its website icon, centred.
    struct TabParts { RECT icon{}, speaker{}, close{}, text{}; bool show_close = false, show_speaker = false, show_title = true; };
    TabParts tab_parts(const WinTab* t, const RECT& r, const RECT& close_rc, bool vertical, bool hovered) const {
        TabParts p;
        const bool active = t == cur;
        const int len = vertical ? r.bottom - r.top : r.right - r.left;
        const std::string& mode = config.tab_close_button;
        const bool only_active = mode == "active" || (!vertical && len < px(112) && !active);
        const bool pinned = t->pinned;  // a pinned tab has no close button (Ctrl+W is guarded too)
        const bool may_close = !pinned && (active || !only_active);
        p.show_close = !pinned && (active || (may_close && (mode == "always" || hovered)));
        p.show_speaker = !pinned && (t->audible || is_muted(t));
        const int close_w = close_rc.right - close_rc.left;
        const int buttons = (p.show_speaker ? px(24) : 0) + (may_close ? close_w : 0);
        p.show_title = vertical || (!pinned && len - buttons >= px(active ? 72 : 68));
        int right = r.right - px(4);
        if (pinned && vertical) right -= px(24);  // room for the pin mark
        if (may_close) { p.close = close_rc; right = close_rc.left; }
        if (!p.show_close) p.close = RECT{};
        if (p.show_speaker) { p.speaker = RECT{right - px(24), r.top, right, r.bottom}; right -= px(24); }
        const int is = px(16), cy = (r.top + r.bottom) / 2;
        const bool icon = t->favicon && !t->internal_doc;
        int left = r.left + px(12);
        if (!p.show_title) {
            // Centred in the room the buttons leave (the whole tab when there are none).
            const int room_r = p.show_close || p.show_speaker ? right : r.right;
            left = std::max<int>(r.left + px(4), (r.left + room_r - is) / 2);
        }
        if (icon) { p.icon = RECT{left, cy - is / 2, left + is, cy - is / 2 + is}; left += is + px(8); }
        p.text = RECT{left, r.top, right, r.bottom};
        return p;
    }

    void paint_tabbar(HDC dc, const RECT& rc) {
        const chrome::Place place = tab_place();
        const chrome::TabLook lk = look();
        const bool vertical = place == chrome::Place::Left;
        fill_rc(dc, rc, vertical ? col.panel : col.bar);
        if (place == chrome::Place::Top) fill_rc(dc, RECT{rc.left, rc.bottom - 1, rc.right, rc.bottom}, col.border);
        else if (place == chrome::Place::Bottom) fill_rc(dc, RECT{rc.left, rc.top, rc.right, rc.top + 1}, col.border);
        else if (vertical) fill_rc(dc, RECT{rc.right - 1, rc.top, rc.right, rc.bottom}, col.border);
        const COLORREF strip_bg = vertical ? col.panel : col.bar;
        const TabGeom g = tab_geom(rc.right - rc.left, rc.bottom - rc.top);
        const int inset = vertical ? px(2) : px(4);
        // Inactive tabs get their own fill and a contrasting border, so they stand out from the strip (tab_colors.hpp).
        const ThemePalette pal = config.palette();
        const tabcolors::TabColors tc = tabcolors::tab_colors(pal, vertical ? pal.panel : pal.bar);
        const COLORREF tab_fill = hex_rgb(tc.fill, col.card), tab_hover = hex_rgb(tc.hover, col.card);
        const COLORREF tab_line = hex_rgb(tc.line, col.border), tab_text = hex_rgb(tc.text, col.muted);
        // The dragged tab is drawn last, at the pointer; the others sit in their slots (plus any rearranging slide).
        const int dragged = (tab_drag.active && find_tab_id(tab_drag.tab_id)) ? tab_index(find_tab_id(tab_drag.tab_id)) : -1;
        const int saved = SaveDC(dc);
        if (!vertical && g.hi > g.lo) IntersectClipRect(dc, g.lo, 0, g.hi, rc.bottom);  // a scrolled strip stops at the + button
        auto draw_tab = [&](size_t i, int d) {
            const bool active = tabs[i].get() == cur;
            const bool hov = hover_tab == static_cast<int>(i) && dragged < 0;
            const COLORREF in_fill = hov ? tab_hover : tab_fill;
            RECT hit = g.tabs[i];
            OffsetRect(&hit, vertical ? 0 : d, vertical ? d : 0);
            // Growing in: colours fade from the strip colour (GDI has no alpha); text and close only once it fits.
            const double ap = tab_anim_progress(tabs[i].get());
            auto fade = [&](COLORREF c) { return ap >= 1.0 ? c : mix_color(strip_bg, c, ap); };
            Chrome fc = col;  // the palette at the tab's current strength
            if (ap < 1.0)
                for (COLORREF* c : {&fc.bg, &fc.bar, &fc.card, &fc.border, &fc.fg, &fc.muted, &fc.accent, &fc.accent_fg}) *c = fade(*c);
            const int len = vertical ? hit.bottom - hit.top : hit.right - hit.left;
            if (len < px(8)) return;
            const bool roomy = ap >= 1.0 || len >= (vertical ? px(28) : px(72));
            RECT pill = vertical ? RECT{hit.left, hit.top + inset, hit.right, hit.bottom - inset}
                                 : RECT{hit.left, hit.top + inset, hit.right, hit.bottom - inset};
            if (lk.mark == chrome::Mark::Folder && place == chrome::Place::Top) pill.bottom = hit.bottom;
            if (lk.mark == chrome::Mark::Folder && place == chrome::Place::Bottom) pill.top = hit.top;
            const int ph = pill.bottom - pill.top, rad = tab_radius(lk, ph);
            COLORREF pill_bg = strip_bg, text = active ? fc.fg : fade(tab_text);
            auto inactive_box = [&](int radius) { pill_bg = fade(in_fill); round_box(dc, pill, radius, pill_bg, fade(tab_line), 1, strip_bg); };
            switch (lk.mark) {
                case chrome::Mark::ShortLine:
                    if (active) { pill_bg = fc.card; round_box(dc, pill, rad, fc.card, fc.border, 1, strip_bg); }
                    else inactive_box(rad);
                    if (active) {
                        if (vertical) fill_rc(dc, RECT{pill.left, pill.top + px(8), pill.left + px(2), pill.bottom - px(8)}, fc.accent);
                        else fill_rc(dc, RECT{pill.left + px(12), pill.bottom - px(2), pill.right - px(12), pill.bottom}, fc.accent);
                    }
                    break;
                case chrome::Mark::Underline:
                    if (!active) inactive_box(rad);
                    if (active) fill_rc(dc, RECT{pill.left, pill.bottom - px(2), pill.right, pill.bottom}, fc.accent);
                    break;
                case chrome::Mark::Fill:
                    if (active) { pill_bg = fc.accent; round_box(dc, pill, rad, pill_bg, fc.accent, 1, strip_bg); text = fc.accent_fg; }
                    else inactive_box(rad);
                    break;
                case chrome::Mark::Folder: {
                    // Rounded on the side away from the page; the active tab takes the toolbar colour and joins it.
                    pill_bg = active ? fc.bar : (hov ? fc.card : fc.bg);
                    round_box(dc, pill, rad, pill_bg, fc.border, 1, strip_bg);
                    if (place == chrome::Place::Top || place == chrome::Place::Bottom) {
                        const bool top = place == chrome::Place::Top;
                        const RECT sq = top ? RECT{pill.left, pill.bottom - rad - 1, pill.right, pill.bottom}
                                            : RECT{pill.left, pill.top, pill.right, pill.top + rad + 1};
                        fill_rc(dc, sq, pill_bg);
                        fill_rc(dc, RECT{sq.left, sq.top, sq.left + 1, sq.bottom}, fc.border);
                        fill_rc(dc, RECT{sq.right - 1, sq.top, sq.right, sq.bottom}, fc.border);
                        if (!active) fill_rc(dc, top ? RECT{sq.left, sq.bottom - 1, sq.right, sq.bottom} : RECT{sq.left, sq.top, sq.right, sq.top + 1}, fc.border);
                    }
                    break;
                }
                case chrome::Mark::Brackets:
                    if (active) {
                        pill_bg = fc.card;
                        fill_rc(dc, pill, fc.card);
                        fill_rc(dc, RECT{pill.left, pill.top, pill.left + 1, pill.bottom}, fc.accent);
                        fill_rc(dc, RECT{pill.right - 1, pill.top, pill.right, pill.bottom}, fc.accent);
                        fill_rc(dc, RECT{pill.left, pill.top, pill.right, pill.top + 1}, fc.accent);
                        text = fc.accent;
                    } else {
                        inactive_box(0);
                    }
                    break;
                case chrome::Mark::SideBar:
                    if (active) { pill_bg = fc.card; fill_rc(dc, pill, fc.card); }
                    else inactive_box(0);
                    if (active) fill_rc(dc, RECT{pill.left, pill.top, pill.left + px(3), pill.bottom}, fc.accent);
                    break;
            }
            if (tabs[i]->extra.grouped)  // [tabs] A55: a tab of a group gets an accent top border (left edge in a side strip)
                fill_rc(dc, vertical ? RECT{pill.left, pill.top + px(4), pill.left + px(2), pill.bottom - px(4)}
                                     : RECT{pill.left + px(6), pill.top, pill.right - px(6), pill.top + px(2)}, fc.accent);
            if (tabs[i]->extra.sleeping) text = fade(text);  // [gaps] A77: an unloaded tab's label is dimmed
            if (!roomy) return;
            RECT c = g.closes[i];
            OffsetRect(&c, vertical ? 0 : d, vertical ? d : 0);
            const WinTab* tab = tabs[i].get();
            TabParts parts = tab_parts(tab, pill, c, vertical, hover_tab == static_cast<int>(i));
            int text_left = parts.text.left;
            const bool tor_dot = config.tor_whole_browser || tab->tor;
            if ((tor_dot || tab->isolated) && parts.show_title) {  // 6px status dot, same rule as Linux: Tor first, else isolated
                const int dd = px(6), cy = (pill.top + pill.bottom) / 2, dl = pill.left + px(12);
                round_box(dc, RECT{dl, cy - dd / 2, dl + dd, cy - dd / 2 + dd}, dd / 2, tor_dot ? col.tor : col.info, tor_dot ? col.tor : col.info, 1, pill_bg);
                const int shift = dd + px(8);
                if (parts.icon.right > parts.icon.left) OffsetRect(&parts.icon, shift, 0);
                text_left += shift;
            }
            if (parts.icon.right > parts.icon.left)
                DrawIconEx(dc, parts.icon.left, parts.icon.top, tab->favicon, parts.icon.right - parts.icon.left,
                           parts.icon.bottom - parts.icon.top, 0, nullptr, DI_NORMAL);
            const int cd = px(24);
            auto chip_of = [cd](const RECT& b) {
                return RECT{(b.left + b.right - cd) / 2, (b.top + b.bottom - cd) / 2, (b.left + b.right + cd) / 2, (b.top + b.bottom + cd) / 2};
            };
            if (parts.show_speaker) {
                const bool hs = hover_tab == static_cast<int>(i) && hover_speaker && dragged < 0;
                if (hs) round_box(dc, chip_of(parts.speaker), ctl_radius(cd), col.border, col.border, 1, pill_bg);
                const bool muted = is_muted(tab);
                draw_glyph(dc, muted ? L"\xE74F" : L"\xE767", muted ? L"\x00D7" : L"\x266A", parts.speaker, hs ? fade(col.fg) : text);
            }
            if (parts.show_close) {
                const bool hc = hover_tab == static_cast<int>(i) && hover_close && dragged < 0;
                if (hc) round_box(dc, chip_of(parts.close), ctl_radius(cd), col.border, col.border, 1, pill_bg);
                draw_glyph(dc, L"\xE8BB", L"\x00D7", parts.close, hc ? fade(col.fg) : text);
            }
            if (tab->pinned && vertical)  // pin mark where the close button would be
                draw_glyph(dc, L"\xE718", L"*", RECT{pill.right - px(28), pill.top, pill.right - px(4), pill.bottom}, col.muted);
            if (tab->pinned && !vertical && !(parts.icon.right > parts.icon.left)) {  // no icon yet: the first letter stands for the site
                std::string t1 = tab->title.empty() ? tab->url : tab->title;
                size_t a = t1.find("://");
                if (tab->title.empty() && a != std::string::npos) t1 = t1.substr(a + 3);
                if (t1.rfind("www.", 0) == 0) t1 = t1.substr(4);
                std::string first;
                if (!t1.empty()) { first = t1.substr(0, 1); if (first[0] >= 'a' && first[0] <= 'z') first[0] = static_cast<char>(first[0] - 32); }
                if (!first.empty()) draw_text_rc(dc, to_wide(first), pill, text, bold_font, DT_CENTER | DT_VCENTER);
            }
            if (!parts.show_title) return;
            std::string label = p1_tab_label_prefix(tab) + (tab->title.empty() ? tab->url : tab->title);  // [2.7.0 port, part 1] group chip text first
            if (lk.mono_caps) for (char& ch : label) if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 32);
            RECT tr{text_left, pill.top, parts.text.right, pill.bottom};
            if (tr.right - tr.left > px(16))
                draw_text_rc(dc, to_wide(label), tr, text, lk.mono_caps ? mono_font : active ? tab_font_active : tab_font,
                             DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        };
        for (size_t i = 0; i < tabs.size(); ++i)
            if (static_cast<int>(i) != dragged) draw_tab(i, static_cast<int>(std::lround(tab_slide_offset(tabs[i].get()))));
        if (dragged >= 0 && static_cast<size_t>(dragged) < g.tabs.size()) {
            const RECT& dr = g.tabs[static_cast<size_t>(dragged)];
            draw_tab(static_cast<size_t>(dragged), static_cast<int>(std::lround(tab_drag.visual)) - (vertical ? dr.top : dr.left));
        }
        RestoreDC(dc, saved);
        if (g.plus.right > g.plus.left) {
            const bool hp = hover_plus;
            const RECT pb{g.plus.left, g.plus.top + inset, g.plus.right, g.plus.bottom - inset};
            if (hp) round_box(dc, pb, ctl_radius(pb.bottom - pb.top), col.card, col.card, 1, strip_bg);
            if (vertical) {  // the side strip names the button, like Linux
                RECT gl{pb.left, pb.top, pb.left + px(36), pb.bottom};
                draw_glyph(dc, L"\xE710", L"+", gl, hp ? col.fg : col.muted);
                draw_text_rc(dc, L"New tab", RECT{gl.right, pb.top, pb.right, pb.bottom}, hp ? col.fg : col.muted, mono_font, DT_LEFT | DT_VCENTER);
            } else {
                draw_glyph(dc, L"\xE710", L"+", g.plus, hp ? col.fg : col.muted);
            }
        }
    }

    struct TabHit { int tab = -1; bool close = false; bool speaker = false; bool plus = false; };

    TabHit hit_test(int mx, int my) const {
        TabHit h;
        RECT rc{};
        GetClientRect(tabbar, &rc);
        const TabGeom g = tab_geom(rc.right, rc.bottom);
        POINT p{mx, my};
        h.plus = PtInRect(&g.plus, p) != 0;
        if (h.plus) return h;
        if (!g.vertical && g.hi > g.lo && (mx < g.lo || mx >= g.hi)) return h;  // scrolled-away part of the strip
        for (size_t i = 0; i < g.tabs.size(); ++i) {
            if (PtInRect(&g.tabs[i], p)) {
                h.tab = static_cast<int>(i);
                const TabParts parts = tab_parts(tabs[i].get(), g.tabs[i], g.closes[i], g.vertical, true);
                h.close = parts.show_close && PtInRect(&parts.close, p) != 0;
                h.speaker = parts.show_speaker && PtInRect(&parts.speaker, p) != 0;
                return h;
            }
        }
        return h;
    }

    // ==================== CONTROL AND WINDOW PAINTING ====================
    void draw_item(const DRAWITEMSTRUCT* d) {
        HDC dc = d->hDC;
        RECT r = d->rcItem;
        const int id = static_cast<int>(d->CtlID);
        wchar_t buf[128] = {};
        GetWindowTextW(d->hwndItem, buf, 127);
        const bool hot = (hover_btn == id) || (d->itemState & ODS_SELECTED);
        // One neutral look: no fill at rest, card fill on hover, text/icon in the palette fg. Only the security
        // badge keeps a status colour (ok / danger, muted for local pages).
        COLORREF fill = hot ? col.card : col.bar, text = col.fg;
        if (id == kIdSec) {
            fill = col.bar;
            text = sec_kind == 1 ? col.ok : (sec_kind == 2 ? col.danger : col.muted);
        }
        const bool icon_btn = id == kIdBack || id == kIdFwd || id == kIdReload || id == kIdHome || id == kIdBookmark ||
                              id == kIdDl || id == kIdShare || id == kIdTheme || id == kIdMenu || id == kIdPrivacy || id == kIdExt ||
                              id == kIdNewTabBtn || id == kIdAiBtn;
        round_box(dc, r, icon_btn ? corners::native_radius(config.corner_style, r.bottom - r.top, corner_px()) : ctl_radius(r.bottom - r.top), fill, fill, 1, col.bar);
        HFONT font = bold_font;
        std::wstring label = buf;
        if (icon_btn) {
            auto fb = btn_fallback.find(id);
            if (fb != btn_fallback.end()) {
                label = fb->second;
            } else {
                if (icon_font) font = icon_font;
                auto gl = btn_glyph.find(id);
                if (gl != btn_glyph.end() && id != kIdPrivacy) label = gl->second;
                if (id == kIdBookmark) {
                    const bool on = cur && bookmarks.find_equivalent(cur->url) != nullptr;
                    label = icons_fluent ? (on ? L"\xE735" : L"\xE734") : std::wstring(buf);  // legacy: window text is the star
                }
                if (id == kIdPrivacy) {
                    // Shield glyph, then the tracker count (window text; empty when none seen).
                    const std::wstring count = buf;
                    label = (gl != btn_glyph.end()) ? gl->second : std::wstring(L"Priv");
                    RECT gr = r;
                    if (!count.empty()) {
                        gr.right = r.left + px(36);
                        draw_text_rc(dc, count, RECT{r.left + px(36), r.top, r.right - px(6), r.bottom}, col.muted, bold_font,
                                     DT_LEFT | DT_VCENTER);
                    }
                    draw_text_rc(dc, label, gr, text, font, DT_CENTER | DT_VCENTER);
                    return;
                }
            }
        }
        draw_text_rc(dc, label, r, text, font, DT_CENTER | DT_VCENTER);
    }

    void paint_main(HDC dc, const RECT& client) {
        if (is_fullscreen) return;
        const int home_h = home_bar_h();
        fill_rc(dc, RECT{0, 0, client.right, cap_row_h()}, col.bar);
        for (int k = 1; k <= 3; ++k) draw_caption(dc, caption_rect(k, client.right), k);
        fill_rc(dc, RECT{0, tool_y, client.right, tool_y + home_h}, col.bar);
        fill_rc(dc, RECT{0, tool_y + home_h - 1, client.right, tool_y + home_h}, col.border);
        const bool focused = GetFocus() == url_edit;  // accent only on the address focus ring
        round_box(dc, url_outer, corners::native_radius(config.corner_style, url_outer.bottom - url_outer.top, corner_px()), col.bg,
                  focused ? col.accent : col.border, focused ? 2 : 1, col.bar);
    }

    // ==================== LINUX 2.7.0 PART 0 (port_win_part0.hpp / .inc) ====================
#include "port_win_part0.inc"
#include "port_win_part1.inc"  // [2.7.0 port, part 1] members for the Linux 2.7.0 features between the three-dots menu and tab groups
};

// ==================== SUGGESTION POPUP WINDOW PROC ====================
// The history recommendation popup: painted rows, highlight follows the mouse, click opens. It is never
// activated, so the address box keeps the keyboard.
static LRESULT CALLBACK horeyeus_suggest_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            impl->paint_suggestions(dc, rc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            const int row = (GET_Y_LPARAM(lp) - 1) / std::max(1, impl->suggest_row_h());
            if (row != impl->suggest_sel && row >= 0 && row < static_cast<int>(impl->suggest_items.size())) {
                impl->suggest_sel = row;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == kSuggestAnimTimer) { impl->suggest_anim_step(); return 0; }
            return DefWindowProcW(h, msg, wp, lp);
        case WM_LBUTTONDOWN: return 0;  // no focus change
        case WM_LBUTTONUP: {
            impl->pick_suggestion((GET_Y_LPARAM(lp) - 1) / std::max(1, impl->suggest_row_h()));
            return 0;
        }
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== MENU POPUP WINDOW PROC ====================
static LRESULT CALLBACK horeyeus_menu_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            // Paint off-screen first: no flicker while the highlight moves.
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            impl->paint_menu(mem, rc);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) impl->hide_menu();  // a click anywhere else closes it
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { impl->hide_menu(); SetForegroundWindow(impl->hwnd); }
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            const int hit = impl->menu_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit != impl->menu_hover) {
                impl->menu_hover = hit;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            impl->menu_hover = -1;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            const int hit = impl->menu_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit >= 0 && static_cast<size_t>(hit) < impl->menu_rows.size()) {
                const int cmd = impl->menu_rows[static_cast<size_t>(hit)].cmd;
                impl->hide_menu();
                SetForegroundWindow(impl->hwnd);
                PostMessageW(impl->hwnd, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
            }
            return 0;
        }
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== AI PANEL WINDOW PROC ====================
// The drop-down under the AI button: a small owned popup that hosts its own WebView2 (see setup_ai_panel).
static LRESULT CALLBACK horeyeus_aipanel_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: impl->fit_ai_panel_view(); return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) {
                // WebView2 renders in its own child process window (class Chrome_WidgetWin_*): focus moving there
                // is still "inside" the panel. Any other window takes the focus away and closes it.
                wchar_t cls[64] = {};
                if (lp) GetClassNameW(reinterpret_cast<HWND>(lp), cls, 63);
                if (std::wstring(cls).rfind(L"Chrome_WidgetWin", 0) != 0) impl->close_ai_panel();
            }
            return 0;
        case WM_CLOSE: impl->close_ai_panel(); return 0;
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== BOOKMARKS BAR WINDOW PROC ====================
static LRESULT CALLBACK horeyeus_bmbar_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom));
            if (mem && bmp) {
                HGDIOBJ old = SelectObject(mem, bmp);
                impl->paint_bmbar(mem, rc);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!impl->bmbar_tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                impl->bmbar_tracking = true;
            }
            impl->bmbar_mouse_move(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSELEAVE:
            impl->bmbar_tracking = false;
            impl->bmbar_hover = -1;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: impl->bmbar_click(0, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (GetKeyState(VK_CONTROL) & 0x8000) != 0); return 0;
        case WM_MBUTTONUP: impl->bmbar_click(1, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false); return 0;
        case WM_RBUTTONUP: impl->bmbar_click(2, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false); return 0;
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== COMMAND PALETTE WINDOW PROC ====================
static LRESULT CALLBACK horeyeus_palette_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom));
            if (mem && bmp) {
                HGDIOBJ old = SelectObject(mem, bmp);
                impl->paint_palette(mem, rc);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == kIdPaletteEdit && HIWORD(wp) == EN_CHANGE) impl->palette_refill();
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, impl->col.fg);
            SetBkColor(dc, impl->col.card);
            if (!impl->palette_brush) impl->palette_brush = CreateSolidBrush(impl->col.card);
            return reinterpret_cast<LRESULT>(impl->palette_brush);
        }
        case WM_ACTIVATE:
            // A click anywhere else closes it. Focus handed to the palette's own edit is not a deactivation.
            if (LOWORD(wp) == WA_INACTIVE) impl->close_palette(false);
            return 0;
        case WM_MOUSEMOVE: {
            const int hit = impl->palette_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit != impl->palette_hover) { impl->palette_hover = hit; InvalidateRect(h, nullptr, FALSE); }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            impl->palette_hover = -1;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL: impl->palette_wheel(GET_WHEEL_DELTA_WPARAM(wp)); return 0;
        case WM_LBUTTONUP: {
            const int hit = impl->palette_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit >= 0) impl->palette_run(static_cast<size_t>(hit), (GetKeyState(VK_CONTROL) & 0x8000) != 0);
            return 0;
        }
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== TAB BAR WINDOW PROC ====================
static LRESULT CALLBACK horeyeus_tabbar_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!impl) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_TIMER:
            if (wp == kTabAnimTimer) { impl->tab_anim_step(); return 0; }
            if (wp == kTabSlideTimer) { impl->tab_slide_step(); return 0; }
            if (impl->p2_hover_timer(wp)) return 0;  // [tabs] A75: the hover card opens
            return DefWindowProcW(h, msg, wp, lp);
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            // The wheel scrolls a horizontal strip that has more tabs than room.
            RECT rc{};
            GetClientRect(h, &rc);
            const auto g = impl->tab_geom(rc.right, rc.bottom);
            if (g.vertical || g.scroll_max <= 0) return DefWindowProcW(h, msg, wp, lp);
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            const int step = impl->px(48) * delta / WHEEL_DELTA;
            impl->strip_scroll = std::clamp(impl->strip_scroll + (msg == WM_MOUSEHWHEEL ? step : -step), 0, g.scroll_max);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom));
            if (mem && bmp) {
                HGDIOBJ old = SelectObject(mem, bmp);
                impl->paint_tabbar(mem, rc);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (impl->tab_drag.pressed) {
                if (GetCapture() != h || !(wp & MK_LBUTTON)) impl->tab_drag_reset();
                else { impl->tab_drag_motion(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0; }
            }
            auto hit = impl->hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (!impl->tab_tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
                impl->tab_tracking = true;
            }
            if (hit.tab != impl->hover_tab || hit.close != impl->hover_close || hit.speaker != impl->hover_speaker || hit.plus != impl->hover_plus) {
                const bool tab_changed = hit.tab != impl->hover_tab;
                impl->hover_tab = hit.tab; impl->hover_close = hit.close; impl->hover_speaker = hit.speaker; impl->hover_plus = hit.plus;
                if (tab_changed) impl->hover_card_arm(hit.tab >= 0 ? impl->tabs[static_cast<size_t>(hit.tab)].get() : nullptr);  // [tabs] A75: restarts the delay, or hides the card
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            impl->hover_card_hide();
            impl->tab_tracking = false;
            impl->hover_tab = -1; impl->hover_close = false; impl->hover_speaker = false; impl->hover_plus = false;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            impl->hover_card_hide();
            auto hit = impl->hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit.tab >= 0) {
                WinTab* t = impl->tabs[static_cast<size_t>(hit.tab)].get();
                if (hit.close) { impl->close_tab(t); return 0; }
                if (hit.speaker) { impl->toggle_mute_tab(t); return 0; }
                impl->select_tab(t);
                // The press may become a drag (reorder / pull out); select_tab moved the focus, capture follows the mouse.
                RECT rc{};
                GetClientRect(h, &rc);
                const auto g = impl->tab_geom(rc.right, rc.bottom);
                impl->tab_drag = BrowserApp::Impl::TabDragState{};
                impl->tab_drag.tab_id = t->id;
                impl->tab_drag.pressed = true;
                impl->tab_drag.press = POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                const RECT& tr = g.tabs[static_cast<size_t>(hit.tab)];
                impl->tab_drag.grab = g.vertical ? GET_Y_LPARAM(lp) - tr.top : GET_X_LPARAM(lp) - tr.left;
                impl->tab_drag.visual = g.vertical ? tr.top : tr.left;
                SetCapture(h);
            } else if (hit.plus) {
                impl->open_tab(impl->config.new_tab_url(), true);
            } else {
                impl->tab_strip_press(POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, 1);  // [2.7.0 port, part 1] double click on the empty strip
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!impl->tab_drag.pressed) return 0;
            const BrowserApp::Impl::TabDragState d = impl->tab_drag;
            impl->tab_drag_reset();
            if (GetCapture() == h) ReleaseCapture();
            if (d.active && d.out) {
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(h, &at);
                if (WinTab* t = impl->find_tab_id(d.tab_id)) impl->tab_drop_outside(t, at);
            } else if (d.active) {
                if (WinTab* t = impl->find_tab_id(d.tab_id)) impl->settle_dragged(t, d.visual);  // eases into its slot
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (impl->tab_drag.pressed) impl->tab_drag_reset();  // capture lost (Alt+Tab, another window): nothing moves
            return 0;
        case WM_MBUTTONUP: {
            impl->hover_card_hide();
            auto hit = impl->hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit.tab >= 0) {
                WinTab* t = impl->tabs[static_cast<size_t>(hit.tab)].get();
                if (!t->pinned) impl->close_tab(t);  // a pinned tab is not closed by accident
            } else if (!hit.plus) {
                impl->tab_strip_press(POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, 2);  // [2.7.0 port, part 1] middle click on the empty strip
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            impl->hover_card_hide();
            auto hit = impl->hit_test(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit.tab >= 0) {
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(h, &at);
                impl->show_tab_menu(impl->tabs[static_cast<size_t>(hit.tab)].get(), at);
            } else if (hit.plus) {
                impl->p1_plus_right_click(POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});  // [2.7.0 port, part 1] recently closed tabs
            } else {
                impl->tab_strip_press(POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, 3);   // [2.7.0 port, part 1] recently closed tabs
            }
            return 0;
        }
        default: return DefWindowProcW(h, msg, wp, lp);
    }
}

// ==================== BUTTON AND ADDRESS EDIT SUBCLASSES ====================
static WNDPROC g_old_btn_proc = nullptr;
static WNDPROC g_old_edit_proc = nullptr;

static LRESULT CALLBACK horeyeus_btn_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(GetParent(h), GWLP_USERDATA));
    if (impl) {
        const int id = GetDlgCtrlID(h);
        if (msg == WM_MOUSEMOVE && impl->hover_btn != id) {
            impl->hover_btn = id;
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(h, nullptr, TRUE);
        } else if (msg == WM_MOUSELEAVE) {
            if (impl->hover_btn == id) impl->hover_btn = 0;
            InvalidateRect(h, nullptr, TRUE);
        }
    }
    return CallWindowProcW(g_old_btn_proc, h, msg, wp, lp);
}

static LRESULT CALLBACK horeyeus_edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(GetParent(h), GWLP_USERDATA));
    if (impl && GetDlgCtrlID(h) == kIdUrl) {
        if (impl->p2_edit_hook(h, msg, wp, lp)) return 0;  // [keys] B40 / B41 / A35: Ctrl+Enter, Alt+Enter, Paste and go
        if (msg == WM_KEYDOWN && (wp == VK_DOWN || wp == VK_UP) && impl->suggestions_shown()) {
            impl->move_suggestion(wp == VK_DOWN ? 1 : -1);
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_RETURN && impl->suggestions_shown() && impl->suggest_sel >= 0) {
            impl->pick_suggestion(impl->suggest_sel);
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE && impl->suggestions_shown()) {
            impl->hide_suggestions();
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_RETURN) impl->hide_suggestions();
        if (msg == WM_KEYDOWN && wp == VK_RETURN) {
            wchar_t b[2048] = {};
            GetWindowTextW(h, b, 2047);
            impl->navigate_typed(to_utf8(b));
            if (impl->cur && impl->cur->controller) impl->cur->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            SetWindowTextW(h, to_wide(impl->cur_url()).c_str());
            return 0;
        }
        if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;  // no beep
        if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
            LRESULT r = CallWindowProcW(g_old_edit_proc, h, msg, wp, lp);
            if (msg == WM_KILLFOCUS) impl->hide_suggestions();
            // Select the whole address on focus (like other browsers), so a click-then-type replaces it.
            // Posted so it runs after the click's button-up, which would otherwise reset the selection.
            if (msg == WM_SETFOCUS) PostMessageW(h, EM_SETSEL, 0, -1);
            impl->invalidate_url();
            return r;
        }
    }
    return CallWindowProcW(g_old_edit_proc, h, msg, wp, lp);
}

// Resize frame thickness for the window's monitor DPI. GetDpiForWindow / GetSystemMetricsForDpi need
// Windows 10 1607, so they are looked up at run time; older systems use the system-DPI metrics.
static int frame_inset(HWND h) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    using GetSystemMetricsForDpiFn = int(WINAPI*)(int, UINT);
    static GetDpiForWindowFn get_dpi = nullptr;
    static GetSystemMetricsForDpiFn get_metric = nullptr;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        if (HMODULE u = GetModuleHandleW(L"user32.dll")) {
            get_dpi = reinterpret_cast<GetDpiForWindowFn>(reinterpret_cast<void*>(GetProcAddress(u, "GetDpiForWindow")));
            get_metric = reinterpret_cast<GetSystemMetricsForDpiFn>(reinterpret_cast<void*>(GetProcAddress(u, "GetSystemMetricsForDpi")));
        }
    }
    if (get_dpi && get_metric) {
        const UINT dpi = get_dpi(h);
        if (dpi) return get_metric(SM_CYFRAME, dpi) + get_metric(SM_CXPADDEDBORDER, dpi);
    }
    return GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
}

// ==================== MAIN WINDOW PROC ====================
static LRESULT CALLBACK horeyeus_priv_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* impl = reinterpret_cast<BrowserApp::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!impl) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp && !impl->is_fullscreen) {
                auto* ncp = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                const LONG top = ncp->rgrc[0].top;
                const LRESULT r = DefWindowProcW(hwnd, msg, wp, lp);
                ncp->rgrc[0].top = top;  // keep the side and bottom frame (resize, snap); drop the caption
                if (IsZoomed(hwnd)) ncp->rgrc[0].top += frame_inset(hwnd);
                return r;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_NCHITTEST: {
            const LRESULT ht = DefWindowProcW(hwnd, msg, wp, lp);
            if (impl->is_fullscreen || ht != HTCLIENT) return ht;
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            RECT rc{}; GetClientRect(hwnd, &rc);
            const int edge = frame_inset(hwnd);
            if (!IsZoomed(hwnd) && pt.y < edge) return pt.x < edge ? HTTOPLEFT : (pt.x >= rc.right - edge ? HTTOPRIGHT : HTTOP);
            if (pt.y < impl->cap_row_h()) {
                const int k = impl->caption_at(pt.x, pt.y, rc.right);
                if (k == 0) return HTCAPTION;
                if (k == 2) return HTMAXBUTTON;  // Windows 11 Snap Layouts flyout; handled in WM_NC* below
            }
            return HTCLIENT;
        }
        // Maximize button: it hit-tests as HTMAXBUTTON, so its mouse input arrives as non-client messages.
        case WM_NCMOUSEMOVE:
            if (wp == HTMAXBUTTON) {
                if (impl->hover_caption != 2) {
                    impl->hover_caption = 2;
                    RECT rc{}; GetClientRect(hwnd, &rc); RECT row{0, 0, rc.right, impl->cap_row_h()}; InvalidateRect(hwnd, &row, FALSE);
                }
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE | TME_NONCLIENT, hwnd, 0}; TrackMouseEvent(&t);
                return 0;
            }
            if (impl->hover_caption == 2) {
                impl->hover_caption = 0;
                RECT rc{}; GetClientRect(hwnd, &rc); RECT row{0, 0, rc.right, impl->cap_row_h()}; InvalidateRect(hwnd, &row, FALSE);
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_NCMOUSELEAVE:
            if (impl->hover_caption == 2) {  // the client-area buttons clear their own hover in WM_MOUSELEAVE
                impl->hover_caption = 0;
                RECT rc{}; GetClientRect(hwnd, &rc); RECT row{0, 0, rc.right, impl->cap_row_h()}; InvalidateRect(hwnd, &row, FALSE);
            }
            return 0;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (wp == HTMAXBUTTON) {  // never let DefWindowProc run its classic caption-button loop
                impl->pressed_caption = 2;
                SetCapture(hwnd);  // the release then arrives as WM_LBUTTONUP (client coordinates)
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_NCLBUTTONUP:
            if (wp == HTMAXBUTTON) {
                const bool act = impl->pressed_caption == 2;
                impl->pressed_caption = 0;
                if (GetCapture() == hwnd) ReleaseCapture();
                if (act) ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_ACTIVATE:
            impl->window_active = LOWORD(wp) != WA_INACTIVE;
            InvalidateRect(hwnd, nullptr, FALSE);
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_MOUSEMOVE: {
            RECT rc{}; GetClientRect(hwnd, &rc);
            const int k = impl->caption_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), rc.right);
            if (k != impl->hover_caption) {
                impl->hover_caption = k;
                RECT row{0, 0, rc.right, impl->cap_row_h()}; InvalidateRect(hwnd, &row, FALSE);
            }
            if (!impl->caption_tracking) { TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&t); impl->caption_tracking = true; }
            return 0;
        }
        case WM_MOUSELEAVE: {
            impl->caption_tracking = false;
            if (impl->hover_caption && impl->hover_caption != 2) { impl->hover_caption = 0; RECT rc{}; GetClientRect(hwnd, &rc); RECT row{0, 0, rc.right, impl->cap_row_h()}; InvalidateRect(hwnd, &row, FALSE); }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (impl->p1_main_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) return 0;  // [2.7.0 port, part 1] security badge, zoom chip
            RECT rc{}; GetClientRect(hwnd, &rc);
            const int k = impl->caption_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), rc.right);
            if (k == 0) return DefWindowProcW(hwnd, msg, wp, lp);
            impl->pressed_caption = k;  // a caption button acts only when pressed and released on it
            SetCapture(hwnd);
            return 0;
        }
        case WM_LBUTTONUP: {
            const int pressed = impl->pressed_caption;  // read first: ReleaseCapture sends WM_CAPTURECHANGED
            if (pressed == 0) return DefWindowProcW(hwnd, msg, wp, lp);
            impl->pressed_caption = 0;
            if (GetCapture() == hwnd) ReleaseCapture();
            RECT rc{}; GetClientRect(hwnd, &rc);
            if (impl->caption_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), rc.right) == pressed) {
                switch (pressed) {
                    case 1: ShowWindow(hwnd, SW_MINIMIZE); break;
                    case 2: ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
                    case 3: PostMessageW(hwnd, WM_CLOSE, 0, 0); break;
                }
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            impl->pressed_caption = 0;
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_SIZE: impl->hide_suggestions(); impl->layout(); return 0;
        case WM_DPICHANGED: {
            // lParam: the size and position Windows suggests for the new DPI (same physical size on the new monitor).
            const auto* sug = reinterpret_cast<const RECT*>(lp);
            impl->win_dpi = HIWORD(wp) ? HIWORD(wp) : dpi::kBase;
            if (sug && !impl->is_fullscreen && !IsIconic(hwnd))
                SetWindowPos(hwnd, nullptr, sug->left, sug->top, sug->right - sug->left, sug->bottom - sug->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            impl->on_dpi_changed(HIWORD(wp));
            return 0;
        }
        case WM_CLOSE:  // [2.7.0 port, part 1] several tabs and no "reopen my tabs": ask first
            if (!impl->p1_close_ok()) return 0;
            impl->clear_cookies_at_exit();  // [2.7.0 port, part 0] Settings -> Privacy, while the tabs are still alive
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_TIMER:
            if (impl->p1_timer(wp)) return 0;  // [2.7.0 port, part 1] crash recovery, autosave, memory saver
            if (wp == kIconFetchTimer) {
                KillTimer(hwnd, kIconFetchTimer);
                impl->fetch_missing_bookmark_icons();
                return 0;
            }
            if (wp == kEngineTimer) {
                KillTimer(hwnd, kEngineTimer);
                if (!impl->engine_ok) impl->engine_failed(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
            }
            return 0;
        case WM_MOVE:
            impl->hide_suggestions();
            for (auto& tb : impl->tabs) if (tb->controller) tb->controller->NotifyParentWindowPositionChanged();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize = {impl->px(560), impl->px(320)};
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            fill_rc(reinterpret_cast<HDC>(wp), rc, impl->col.bg);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            impl->paint_main(dc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DRAWITEM: {
            auto* d = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d && (d->CtlType == ODT_BUTTON || d->CtlType == ODT_STATIC)) { impl->draw_item(d); return TRUE; }
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CTLCOLOREDIT: {
            if (!impl->br_bg) return DefWindowProcW(hwnd, msg, wp, lp);
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, impl->col.fg);
            SetBkColor(dc, impl->col.bg);
            return reinterpret_cast<LRESULT>(impl->br_bg);
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp);
            if (HBRUSH pb = impl->p1_ctlcolor(reinterpret_cast<HWND>(lp), dc)) return reinterpret_cast<LRESULT>(pb);  // [2.7.0 port, part 1]
            if (impl->br_bg && impl->engine_lbl && reinterpret_cast<HWND>(lp) == impl->engine_lbl) {
                SetTextColor(dc, impl->col.fg);
                SetBkColor(dc, impl->col.bg);
                return reinterpret_cast<LRESULT>(impl->br_bg);
            }
            if (!impl->br_bar || reinterpret_cast<HWND>(lp) != impl->toast_lbl) return DefWindowProcW(hwnd, msg, wp, lp);
            SetTextColor(dc, impl->col.muted);
            SetBkColor(dc, impl->col.bar);
            return reinterpret_cast<LRESULT>(impl->br_bar);
        }
        case WM_COPYDATA: {  // a tab dragged here from another PEROW window; everything in it is untrusted
            const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lp);
            if (!cds || cds->dwData != kTabCopyData || !cds->lpData || !*impl->alive) return 0;
            return impl->accept_tab_payload(static_cast<const char*>(cds->lpData), cds->cbData) ? 1 : 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == kIdUrl && HIWORD(wp) == EN_CHANGE) { impl->update_suggestions(); return 0; }
            if (impl->cur && impl->cur->goudp_view && id == kIdBack && impl->cur->trail.peek(-1).empty())
                impl->navigate_tab(impl->cur, "perow://home/");  // leaves the app
            else if (id == kIdBack) impl->go_step(impl->cur, -1);
            else if (id == kIdFwd) impl->go_step(impl->cur, 1);
            else if (id == kIdReload) impl->p2_reload_clicked();  // [keys] B82: Shift+click reloads without the cache
            else if (id == kIdHome) impl->navigate(impl->config.homepage);
            else if (id == kIdBookmark) impl->toggle_bookmark();
            else if (id == kIdAiBtn) impl->toggle_ai_panel();
            else if (id == kIdPrivacy) impl->navigate("perow://settings/?tab=privacy");
            else if (id == kIdCmdBtn) { if (impl->config.vim_mode_enabled) SetFocus(impl->cmd_edit); }
            else if (id == kIdDl) impl->navigate("perow://downloads/");
            else if (id == kIdShare) impl->share_current_url();  // [keys] A95: Copy link / Markdown link / QR code
            else if (id >= kIdMenuP0First && id <= kIdMenuP0Last) impl->menu_command_part0(id);
            else if (id == kIdTheme) impl->navigate("perow://settings/");
            else if (id == kIdNewTabBtn) impl->open_tab(impl->config.new_tab_url(), true);
            else if (id == kIdMenu) {
                if (impl->menu_wnd && IsWindowVisible(impl->menu_wnd)) impl->hide_menu();
                else if (GetTickCount64() - impl->menu_closed_at > 250) impl->show_menu();
            }
            else if (id == kIdExt) {
                if (impl->menu_wnd && IsWindowVisible(impl->menu_wnd)) impl->hide_menu();
                else if (GetTickCount64() - impl->menu_closed_at > 250) impl->show_menu(true);
            }
            else if (id >= kIdExtToggleBase && id <= kIdExtToggleMax) impl->toggle_extension_row(id - kIdExtToggleBase);
            else if (id == kIdMenuNewTab) impl->run_action("new_tab");
            else if (id == kIdMenuIsoTab) impl->run_action("new_iso_tab");
            else if (id == kIdMenuTorTab) impl->run_action("new_tor_tab");
            else if (id == kIdMenuSwitcher) impl->show_tab_switcher();
            else if (id == kIdMenuSplit) impl->toggle_split();
            else if (id == kIdMenuMute) impl->toggle_mute();
            else if (id == kIdMenuReader) impl->toggle_reader_mode();
            else if (id == kIdMenuFind) impl->open_find();
            else if (id == kIdMenuMarket) impl->open_page("perow://market/");
            else if (id == kIdMenuForum) impl->open_page("perow://forum/");
            else if (id == kIdMenuUpdates) impl->check_for_updates();
            else if (id == kIdMenuReopenTab) impl->reopen_closed_tab();
            else if (id == kIdMenuCloseTab) impl->close_tab_guarded(impl->cur);
            else if (id == kIdMenuPinTab) impl->toggle_pin_tab(impl->cur);
            else if (id == kIdMenuSaveReading) impl->save_current_to_reading_list();
            else if (id == kIdMenuReading) impl->open_reading_list();
            else if (id == kIdMenuQuickFind) impl->toggle_palette();
            else if (id == kIdMenuScreenshot) impl->take_screenshot(true);
            else if (id >= kIdCtxBase && id <= kIdCtxMax) impl->run_ctx_action(id);
            else if (id == kIdMenuDl) impl->open_page("perow://downloads/");
            else if (id == kIdMenuHistory) impl->open_page("perow://history/");
            else if (id == kIdMenuBm) impl->open_page("perow://bookmarks/");
            else if (id == kIdMenuNotes) impl->open_page("perow://notes/");
            else if (id == kIdMenuImport) impl->open_page("perow://import/");
            else if (id == kIdMenuPasswords) impl->open_page("perow://passwords/");
            else if (id == kIdMenuLockVault) impl->handle_vault_message("vault_lock:");
            else if (id == kIdMenuFill) impl->fill_password(impl->cur, "");
            else if (id >= kIdMenuFillBase && id <= kIdMenuFillMax) {
                const size_t n = static_cast<size_t>(id - kIdMenuFillBase);
                if (n < impl->fill_menu_ids.size()) impl->fill_password(impl->cur, impl->fill_menu_ids[n]);
            }
            else if (id == kIdMenuSetup) impl->open_page("perow://onboarding/");
            else if (id == kIdMenuAi) impl->open_ai_panel();
            else if (id == kIdMenuAccount) impl->open_page("perow://settings/?tab=account");
            else if (id == kIdMenuSaveSite) {
                std::string host = PrivacyManager::extract_site_host(impl->cur_url());
                if (host.empty()) impl->set_toast("Open a website first to save site data.");
                else if (impl->privacy.is_site_saved(host)) { impl->privacy.remove_saved_site(host); impl->set_toast("REMOVED SAVED SITE DATA: " + host); }
                else { impl->privacy.save_site_data(host, "{}"); impl->set_toast("SAVED SITE DATA FOR: " + host); }
            }
            else if (id == kIdMenuZoomIn || id == kIdMenuZoomOut || id == kIdMenuZoomReset)
                impl->set_zoom(id == kIdMenuZoomIn ? 0.1 : id == kIdMenuZoomOut ? -0.1 : 0.0);
            else if (id == kIdMenuPrint && impl->wv()) impl->wv()->ExecuteScript(L"window.print()", nullptr);
                        else if (id == kIdMenuTor) impl->execute_command("tor");
            else if (id == kIdMenuJs) impl->execute_command("js");
            else if (id == kIdMenuThemes) impl->open_page("perow://settings/?tab=appearance");
            else if (id == kIdMenuExts) impl->open_page("perow://extensions/");
            else if (id == kIdMenuSettings) impl->open_page("perow://settings/");
            else if (id == kIdMenuConfig) impl->open_page("perow://settings/?tab=advanced");
            else if (id == kIdMenuExtSettings) impl->open_page("perow://settings/?tab=extensions");
            else if (id == kIdMenuShortcuts) impl->open_page("perow://settings/?tab=shortcuts");
            else if (id == kIdMenuLanguage) impl->open_page("perow://settings/?tab=general");
            else if (id == kIdMenuSiteModes) impl->open_page("perow://settings/?tab=privacy");
            else if (id == kIdMenuBeta) impl->open_page("perow://settings/?tab=beta");
            else if (id == kIdMenuDocs) impl->open_page("https://horeyeus.com/#docs");
            else if (id == kIdMenuContact) impl->open_page("https://horeyeus.com/contact.html");
            else if (id == kIdMenuAbout)
                impl->set_toast(std::string("PEROW ") + updater::kHorEyeUsVersion + " - free native browser by roman a. s. arco - horeyeus.com");
            else if (id == kIdMenuScale) {  // same 85 / 100 / 125 / 150 cycle as Linux
                const int pct = static_cast<int>(std::lround(impl->config.ui_scale * 100.0));
                const double next = (pct < 100) ? 1.00 : (pct < 120) ? 1.25 : (pct < 145) ? 1.50 : 0.85;
                impl->execute_command("scale " + std::to_string(next));
            }
            else if (id == kIdMenuDevtools && impl->wv()) impl->wv()->OpenDevToolsWindow();
            else if (id == kIdMenuChooseReskins) impl->open_page("perow://reskins/");
            else if (id >= kIdMenuReskinBase && id < kIdMenuReskinBase + static_cast<int>(beta::presets().size()))
                impl->switch_reskin(beta::presets()[static_cast<size_t>(id - kIdMenuReskinBase)].id);
            else if (id == kIdRunCmd) { wchar_t b[512]={}; GetWindowTextW(impl->cmd_edit, b, 511); SetWindowTextW(impl->cmd_edit, L""); impl->execute_command(to_utf8(b)); }
            return 0;
        }
        case kMsgWebSuggest: {
            std::unique_ptr<WebSuggestDone> done(reinterpret_cast<WebSuggestDone*>(lp));
            if (done) impl->on_web_suggest_done(*done);
            return 0;
        }
        case kMsgAction:
            if (*impl->alive && wp < keybinds::actions().size()) impl->run_action(keybinds::actions()[wp].id);
            return 0;
        case kMsgApiReply: {
            std::unique_ptr<ApiReply> reply(reinterpret_cast<ApiReply*>(lp));
            if (reply && *impl->alive) impl->on_api_reply(*reply);
            return 0;
        }
        case kMsgVoteDone: {
            std::unique_ptr<VoteDone> done(reinterpret_cast<VoteDone*>(lp));
            if (done) impl->on_vote_done(done.get());
            return 0;
        }
        case kMsgRunFn: {
            std::unique_ptr<std::function<void()>> fn(reinterpret_cast<std::function<void()>*>(lp));
            if (fn && *fn) (*fn)();
            return 0;
        }
        case kMsgNoticeIcon:  // [save] A66/B91: a balloon notice was clicked or went away
            if (*impl->alive) impl->notice_icon_event(lp);
            return 0;
        case kMsgToast: {
            auto* s = reinterpret_cast<std::string*>(lp);
            if (s) { SetWindowTextW(impl->toast_lbl, to_wide(*s).c_str()); delete s; }
            return 0;
        }
        case kMsgLocalChatd: {
            std::unique_ptr<GoUdpLineMsg> m(reinterpret_cast<GoUdpLineMsg*>(lp));
            if (m && *impl->alive) impl->local_chatd_line(*m);
            return 0;
        }
        case kMsgGoUdp: {
            std::unique_ptr<GoUdpLineMsg> m(reinterpret_cast<GoUdpLineMsg*>(lp));
            if (m && *impl->alive) impl->go_udp_line(*m);
            return 0;
        }
        case WM_DESTROY: {
            {
                WINDOWPLACEMENT wpl{sizeof(WINDOWPLACEMENT)};
                if (impl->is_fullscreen) wpl = impl->saved_placement;  // the window before full screen, not the monitor-sized one
                else GetWindowPlacement(hwnd, &wpl);
                if (wpl.length == sizeof(WINDOWPLACEMENT)) save_window_placement(wpl, impl->win_dpi);
            }
            impl->notice_icon_remove();
            std::vector<port::SavedTab> saved;  // never Tor, isolated or goudp:// app tabs; pinned ones are marked
            for (const auto& tb : impl->tabs) if (!tb->isolated && !tb->tor && !tb->goudp_view) saved.push_back({tb->url, tb->pinned});
            port::save_open_session(impl->config, saved, UserConfig::data_root_dir());
            impl->p2_on_destroy();  // [life] [tabs] [fix] closed window list, selected tab, tab groups, recovery lock (port_win_part2.inc)
        }
            impl->p1_on_destroy();  // [2.7.0 port, part 1] timers, drop target, crash-recovery lock
            *impl->alive = false;
            KillTimer(hwnd, kIconFetchTimer);
            impl->close_ai_panel();
            if (impl->ai_panel_ctrl) { impl->ai_panel_ctrl->Close(); impl->ai_panel_ctrl.Reset(); impl->ai_panel_view.Reset(); }
            if (impl->palette_visible()) ShowWindow(impl->palette_wnd, SW_HIDE);
            impl->clear_bm_icons();
            if (impl->tabbar) { KillTimer(impl->tabbar, kTabAnimTimer); KillTimer(impl->tabbar, kTabSlideTimer); }
            if (impl->suggest_wnd) KillTimer(impl->suggest_wnd, kSuggestAnimTimer);
            impl->anim_tab_id = 0; impl->suggest_anim_start = 0;
            if (impl->local_chatd) impl->local_chatd->stop(true);
            for (auto& tb : impl->tabs) {
                impl->go_udp_stop(tb.get(), false);
                *tb->alive = false;
                impl->drop_private_profile(tb.get());
                tb->isolated = false;  // the next tab of the same profile may now be its last
                if (tb->controller) tb->controller->Close();
                tb->webview.Reset(); tb->controller.Reset();
            }
            impl->tabs.clear(); impl->cur = nullptr;
            if (impl->vault) impl->vault->lock();  // the key is wiped when the window closes
            impl->privacy.shutdown_and_delete_cache();
            PostQuitMessage(0);
            return 0;
        default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// ==================== BROWSERAPP PUBLIC API ====================
BrowserApp::BrowserApp(PrivacyManager& privacy, BookmarkManager& bookmarks, UserConfig& config)
    : impl_((dpi::make_process_aware(), std::make_unique<Impl>(privacy, bookmarks, config))) {}
BrowserApp::~BrowserApp() {
    impl_->vault.reset();  // locks (wipes the key) before anything else goes
    impl_->hidden_env.Reset();
    impl_->ai_bridge.reset();  // then the AI service (joins its threads) and its secret store
    impl_->ai_service.reset();
    impl_->ai_secrets.reset();
    impl_->ai_os_secret.reset();
    if (impl_->mono_font) DeleteObject(impl_->mono_font);
    if (impl_->bold_font) DeleteObject(impl_->bold_font);
    if (impl_->icon_font) DeleteObject(impl_->icon_font);
    if (impl_->url_font) DeleteObject(impl_->url_font);
    if (impl_->tab_font) DeleteObject(impl_->tab_font);
    if (impl_->tab_font_active) DeleteObject(impl_->tab_font_active);
    if (impl_->menu_font) DeleteObject(impl_->menu_font);
    if (impl_->menu_key_font) DeleteObject(impl_->menu_key_font);
    if (impl_->menu_head_font) DeleteObject(impl_->menu_head_font);
    if (impl_->br_bg) DeleteObject(impl_->br_bg);
    if (impl_->br_bar) DeleteObject(impl_->br_bar);
    impl_->privacy.shutdown_and_delete_cache();
}
void BrowserApp::init_ui(const std::string& initial_url) {
    dpi::make_process_aware();  // no-op when the manifest or the constructor already did it; must precede every window
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    impl_->initial_url = initial_url;
    WNDCLASSW wc{};
    wc.lpfnWndProc = horeyeus_priv_wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PerowWindowClass";
    wc.hbrBackground = nullptr;  // painted in WM_ERASEBKGND with the theme colour
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wchar_t exe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) {
        const fs::path ico = fs::path(exe).parent_path() / L"assets" / L"perow.ico";
        wc.hIcon = static_cast<HICON>(LoadImageW(nullptr, ico.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE));
    }
    RegisterClassW(&wc);
    WNDCLASSW tc{};
    tc.lpfnWndProc = horeyeus_tabbar_proc;
    tc.hInstance = wc.hInstance;
    tc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    tc.lpszClassName = L"PerowTabBar";
    RegisterClassW(&tc);
    WNDCLASSW sc{};
    sc.lpfnWndProc = horeyeus_suggest_proc;
    sc.hInstance = wc.hInstance;
    sc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32649));  // hand
    sc.lpszClassName = L"PerowSuggest";
    RegisterClassW(&sc);
    WNDCLASSW mc{};
    mc.lpfnWndProc = horeyeus_menu_proc;
    mc.hInstance = wc.hInstance;
    mc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32649));  // hand
    mc.lpszClassName = L"PerowMenu";
    RegisterClassW(&mc);
    WNDCLASSW bc{};
    bc.lpfnWndProc = horeyeus_bmbar_proc;
    bc.hInstance = wc.hInstance;
    bc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    bc.lpszClassName = L"PerowBmBar";
    RegisterClassW(&bc);
    WNDCLASSW ac{};
    ac.lpfnWndProc = horeyeus_aipanel_proc;
    ac.hInstance = wc.hInstance;
    ac.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    ac.lpszClassName = L"PerowAiPanel";
    RegisterClassW(&ac);
    WNDCLASSW pc{};
    pc.lpfnWndProc = horeyeus_palette_proc;
    pc.hInstance = wc.hInstance;
    pc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    pc.lpszClassName = L"PerowPalette";
    RegisterClassW(&pc);
    // 1340 x 860 design pixels, scaled by the DPI of the monitor the window opens on (the primary one) and kept
    // inside its work area, so a small or highly scaled screen still shows the whole window.
    int start_w = 1340, start_h = 860;
    int start_x = CW_USEDEFAULT, start_y = CW_USEDEFAULT;
    SavedPlacement last = load_window_placement();  // where the window was when it was closed
    if (last.valid) {
        // Create the window on that monitor from the start, so it opens with that monitor's DPI and is not rescaled.
        const HMONITOR mon = MonitorFromRect(&last.rc, MONITOR_DEFAULTTONEAREST);
        const UINT mon_dpi = dpi::of_monitor(mon);
        impl_->win_dpi = mon_dpi >= 48 ? mon_dpi : dpi::kBase;
        // The monitor's scale may have changed since: keep the size in design pixels.
        if (last.dpi != impl_->win_dpi) {
            const double f = static_cast<double>(impl_->win_dpi) / last.dpi;
            last.rc.right = last.rc.left + static_cast<LONG>(std::lround((last.rc.right - last.rc.left) * f));
            last.rc.bottom = last.rc.top + static_cast<LONG>(std::lround((last.rc.bottom - last.rc.top) * f));
        }
        start_x = last.rc.left;
        start_y = last.rc.top;
        start_w = last.rc.right - last.rc.left;
        start_h = last.rc.bottom - last.rc.top;
    } else {
        const HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        const UINT mon_dpi = dpi::of_monitor(mon);
        impl_->win_dpi = mon_dpi >= 48 ? mon_dpi : dpi::kBase;  // px() is right from the first call
        start_w = dpi::scale(start_w, impl_->win_dpi);
        start_h = dpi::scale(start_h, impl_->win_dpi);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            start_w = std::min<int>(start_w, std::max<int>(dpi::scale(560, impl_->win_dpi), mi.rcWork.right - mi.rcWork.left));
            start_h = std::min<int>(start_h, std::max<int>(dpi::scale(320, impl_->win_dpi), mi.rcWork.bottom - mi.rcWork.top));
        }
    }
    impl_->hwnd = CreateWindowExW(0, wc.lpszClassName, L"PEROW // by roman a. s. arco",
                                  WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN, start_x, start_y, start_w, start_h,
                                  nullptr, nullptr, wc.hInstance, impl_.get());
    impl_->update_dpi();  // the DPI of the monitor the window really landed on
    SetWindowPos(impl_->hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    impl_->tabbar = CreateWindowExW(0, tc.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 100, 30,
                                    impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdTabBar)), wc.hInstance, impl_.get());
    impl_->suggest_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_LAYERED, sc.lpszClassName, L"",
                                         WS_POPUP, 0, 0, 10, 10, impl_->hwnd, nullptr, wc.hInstance, impl_.get());
    // Layered (for the open fade): a layered window stays invisible until it has attributes, so start opaque.
    if (impl_->suggest_wnd) SetLayeredWindowAttributes(impl_->suggest_wnd, 0, 255, LWA_ALPHA);
    impl_->menu_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, mc.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10,
                                      impl_->hwnd, nullptr, wc.hInstance, impl_.get());
    impl_->bmbar = CreateWindowExW(0, bc.lpszClassName, L"", WS_CHILD, 0, 0, 100, 30, impl_->hwnd,
                                   reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdBmBar)), wc.hInstance, impl_.get());
    impl_->ai_panel_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, ac.lpszClassName, L"",
                                          WS_POPUP | WS_BORDER | WS_CLIPCHILDREN, 0, 0, 10, 10, impl_->hwnd, nullptr, wc.hInstance, impl_.get());
    impl_->palette_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, pc.lpszClassName, L"", WS_POPUP | WS_CLIPCHILDREN,
                                         0, 0, 10, 10, impl_->hwnd, nullptr, wc.hInstance, impl_.get());
    if (impl_->palette_wnd)
        impl_->palette_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 100, 20, impl_->palette_wnd,
                                              reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdPaletteEdit)), wc.hInstance, nullptr);
    auto mkBtn = [&](int id, const wchar_t* lbl) {
        HWND b = CreateWindowW(L"BUTTON", lbl, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 40, 28,
                               impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), wc.hInstance, nullptr);
        WNDPROC old = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(b, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(horeyeus_btn_proc)));
        if (!g_old_btn_proc) g_old_btn_proc = old;
    };
    mkBtn(kIdBack, L"\x2190"); mkBtn(kIdFwd, L"\x2192"); mkBtn(kIdReload, L"\x21BB"); mkBtn(kIdHome, L"\x2302");
    mkBtn(kIdBookmark, L"\x2606"); mkBtn(kIdDl, L"\x2193"); mkBtn(kIdShare, L"\x2197");
    mkBtn(kIdCmdBtn, L":"); mkBtn(kIdTheme, L"\x2699"); mkBtn(kIdMenu, L"\x22EE"); mkBtn(kIdRunCmd, L"Run");
    mkBtn(kIdExt, L"Ext");
    mkBtn(kIdNewTabBtn, L"+");
    mkBtn(kIdAiBtn, L"AI");
    CreateWindowW(L"STATIC", L"LOCAL", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 0, 60, 28,
                  impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdSec)), wc.hInstance, nullptr);
    CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 100, 28,
                  impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdPrivacy)), wc.hInstance, nullptr);
    {
        HWND pb = GetDlgItem(impl_->hwnd, kIdPrivacy);
        SetWindowLongPtrW(pb, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(horeyeus_btn_proc));
    }
    impl_->url_edit = CreateWindowExW(0, L"EDIT", L"perow://home/", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      0, 0, 400, 20, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdUrl)), wc.hInstance, nullptr);
    g_old_edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(impl_->url_edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(horeyeus_edit_proc)));
    impl_->cmd_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
                                      0, 0, 400, 24, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdCmd)), wc.hInstance, nullptr);
    impl_->toast_lbl = CreateWindowW(L"STATIC", L"PEROW // 100% Free Native Browser (Privacy Controls Opt-In)",
                                     WS_CHILD | WS_VISIBLE, 0, 0, 600, 18, impl_->hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdToast)), wc.hInstance, nullptr);
    impl_->engine_lbl = CreateWindowW(L"STATIC", L"", WS_CHILD | SS_CENTER, 0, 0, 100, 100,
                                      impl_->hwnd, nullptr, wc.hInstance, nullptr);
    if (last.valid) {  // back to where the window was (maximized or its normal rectangle); never starts minimized
        WINDOWPLACEMENT wpl{sizeof(WINDOWPLACEMENT)};
        wpl.rcNormalPosition = last.rc;
        wpl.showCmd = last.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        SetWindowPlacement(impl_->hwnd, &wpl);
        impl_->update_dpi();
    }
    impl_->p1_create_chrome(wc.hInstance);  // [2.7.0 port, part 1] link bar, zoom chip
    impl_->p1_register_drop_target();       // links and text dropped on the tab strip
    impl_->rebuild_chrome();
    impl_->layout();
    impl_->init_webview();
}
void BrowserApp::run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // First click into the address bar selects the whole address, like other browsers.
        if (msg.message == WM_LBUTTONDOWN && msg.hwnd == impl_->url_edit && GetFocus() != impl_->url_edit) {
            impl_->focus_address();
            continue;
        }
        // The command palette takes the list keys first; typing reaches its edit as usual.
        if (msg.message == WM_KEYDOWN && impl_->palette_visible()) {
            if (impl_->palette_key(msg.wParam)) continue;
            if (msg.wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000) && msg.hwnd == impl_->palette_edit) {
                SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
                continue;
            }
        }
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN || msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP) {
            const bool down = msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN;
            if (impl_->handle_key(static_cast<unsigned>(msg.wParam), (msg.lParam >> 16) & 0xFF, (msg.lParam & (1 << 24)) != 0, down)) continue;
        }
        if (msg.message == WM_KEYDOWN) {
            // The address bar handles its own Enter (subclass); the single-line command edit ignores it.
            if (msg.wParam == VK_RETURN && msg.hwnd == impl_->cmd_edit) {
                SetFocus(impl_->hwnd);
                SendMessageW(impl_->hwnd, WM_COMMAND, kIdRunCmd, 0);
                continue;
            }
            // Without a comctl32 v6 manifest, EDIT controls have no Ctrl+A of their own.
            if (msg.wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000) && (msg.hwnd == impl_->url_edit || msg.hwnd == impl_->cmd_edit)) {
                SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
}

} // namespace horeyeus

#endif // defined(_WIN32)
