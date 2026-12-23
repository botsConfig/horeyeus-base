#pragma once
// Small blocking HTTP client for the AI companion. libcurl is loaded at run time (dlopen), like libsecret in
// passkeys_libsecret.hpp, so it is not a build dependency. Where libcurl is missing every call returns an error and
// the AI panel says so. Windows uses WinHTTP (no SOCKS proxy: with Tor on, requests are refused, never sent direct). Secrets travel only in `headers`; nothing here logs.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdarg>
#include <functional>
#include <map>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <dlfcn.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace horeyeus::ai {

// A worker thread points this at its cancel flag; a running request then aborts within about a second of it being set.
inline thread_local const std::atomic<bool>* tl_cancel = nullptr;

struct HttpRequest {
    std::string method = "GET";      // GET | POST
    std::string url;                 // http:// or https:// only
    std::vector<std::string> headers; // "Name: value"
    std::string body;
    long timeout_ms = 30000;
    long connect_timeout_ms = 5000;
    std::size_t max_bytes = 4 * 1024 * 1024; // response cap (ignored when on_data is set)
    std::string proxy;               // e.g. "socks5h://127.0.0.1:9050" for Tor
    std::function<bool(const char*, std::size_t)> on_data; // streaming sink; return false to abort
};

struct HttpResult {
    int status = 0;                  // 0 = no HTTP answer (see error)
    std::string body;
    std::map<std::string, std::string> headers; // lower-case names
    std::string error;
    bool ok() const { return status >= 200 && status < 300; }
};

using HttpFn = std::function<HttpResult(const HttpRequest&)>; // injectable, so tests need no network

#if !defined(_WIN32)
namespace curl_detail {
constexpr int kUrl = 10002, kWriteData = 10001, kWriteFn = 20011, kTimeoutMs = 155, kConnectMs = 156, kPost = 47,
              kPostFields = 10015, kPostSize = 60, kHeader = 10023, kNoSignal = 99, kHeaderFn = 20079,
              kHeaderData = 10029, kProxy = 10004, kFollow = 52, kUserAgent = 10018, kInfoCode = 0x200002,
              kNoProgress = 43, kXferFn = 20219, kXferData = 10057;
using InitFn = void* (*)();
using CleanupFn = void (*)(void*);
using SetoptFn = int (*)(void*, int, ...);
using PerformFn = int (*)(void*);
using GetinfoFn = int (*)(void*, int, ...);
using AppendFn = void* (*)(void*, const char*);
using FreeAllFn = void (*)(void*);
using StrerrFn = const char* (*)(int);

struct Api {
    bool ok = false;
    InitFn init = nullptr; CleanupFn cleanup = nullptr; SetoptFn setopt = nullptr; PerformFn perform = nullptr;
    GetinfoFn getinfo = nullptr; AppendFn append = nullptr; FreeAllFn free_all = nullptr; StrerrFn strerr = nullptr;
};
inline const Api& api() {
    static const Api a = [] {
        Api r;
        void* h = nullptr;
        for (const char* n : {"libcurl.so.4", "libcurl.4.dylib", "libcurl.dylib", "libcurl.so"})
            if ((h = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
        if (!h) return r; // never dlclose'd
        r.init = reinterpret_cast<InitFn>(dlsym(h, "curl_easy_init"));
        r.cleanup = reinterpret_cast<CleanupFn>(dlsym(h, "curl_easy_cleanup"));
        r.setopt = reinterpret_cast<SetoptFn>(dlsym(h, "curl_easy_setopt"));
        r.perform = reinterpret_cast<PerformFn>(dlsym(h, "curl_easy_perform"));
        r.getinfo = reinterpret_cast<GetinfoFn>(dlsym(h, "curl_easy_getinfo"));
        r.append = reinterpret_cast<AppendFn>(dlsym(h, "curl_slist_append"));
        r.free_all = reinterpret_cast<FreeAllFn>(dlsym(h, "curl_slist_free_all"));
        r.strerr = reinterpret_cast<StrerrFn>(dlsym(h, "curl_easy_strerror"));
        r.ok = r.init && r.cleanup && r.setopt && r.perform && r.getinfo && r.append && r.free_all;
        return r;
    }();
    return a;
}
struct Sink {
    const HttpRequest* req;
    HttpResult* res;
    bool aborted = false;
    bool too_big = false;
};
inline std::size_t on_body(char* p, std::size_t sz, std::size_t n, void* u) {
    auto* s = static_cast<Sink*>(u);
    const std::size_t len = sz * n;
    if (s->req->on_data) {
        if (!s->req->on_data(p, len)) { s->aborted = true; return 0; }
        return len;
    }
    if (s->res->body.size() + len > s->req->max_bytes) { s->too_big = true; return 0; }
    s->res->body.append(p, len);
    return len;
}
inline int on_progress(void*, long long, long long, long long, long long) {
    return (tl_cancel && tl_cancel->load()) ? 1 : 0; // non-zero aborts the transfer
}
inline std::size_t on_header(char* p, std::size_t sz, std::size_t n, void* u) {
    auto* res = static_cast<HttpResult*>(u);
    std::string line(p, sz * n);
    const auto c = line.find(':');
    if (c != std::string::npos) {
        std::string k = line.substr(0, c), v = line.substr(c + 1);
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return std::tolower(ch); });
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
        if (res->headers.size() < 64) res->headers[k] = v.substr(0, 256);
    }
    return sz * n;
}
} // namespace curl_detail

inline HttpResult http_curl(const HttpRequest& req) {
    HttpResult res;
    if (req.url.rfind("http://", 0) != 0 && req.url.rfind("https://", 0) != 0) { res.error = "only http and https links are allowed"; return res; }
    const auto& a = curl_detail::api();
    if (!a.ok) { res.error = "libcurl is not installed"; return res; }
    void* c = a.init();
    if (!c) { res.error = "network init failed"; return res; }
    void* hdrs = nullptr;
    for (const auto& h : req.headers) hdrs = a.append(hdrs, h.c_str());
    curl_detail::Sink sink{&req, &res};
    a.setopt(c, curl_detail::kUrl, req.url.c_str());
    a.setopt(c, curl_detail::kFollow, 0L); // redirects are handled by the caller, which re-checks every address
    a.setopt(c, curl_detail::kNoSignal, 1L);
    a.setopt(c, curl_detail::kTimeoutMs, req.timeout_ms);
    a.setopt(c, curl_detail::kConnectMs, req.connect_timeout_ms);
    a.setopt(c, curl_detail::kUserAgent, "Prowseir-AI");
    a.setopt(c, curl_detail::kWriteFn, curl_detail::on_body);
    a.setopt(c, curl_detail::kWriteData, &sink);
    a.setopt(c, curl_detail::kHeaderFn, curl_detail::on_header);
    a.setopt(c, curl_detail::kHeaderData, &res);
    a.setopt(c, curl_detail::kNoProgress, 0L);
    a.setopt(c, curl_detail::kXferFn, curl_detail::on_progress);
    a.setopt(c, curl_detail::kXferData, nullptr);
    if (!req.proxy.empty()) a.setopt(c, curl_detail::kProxy, req.proxy.c_str());
    if (hdrs) a.setopt(c, curl_detail::kHeader, hdrs);
    if (req.method == "POST") {
        a.setopt(c, curl_detail::kPost, 1L);
        a.setopt(c, curl_detail::kPostSize, static_cast<long>(req.body.size()));
        a.setopt(c, curl_detail::kPostFields, req.body.c_str());
    }
    const int rc = a.perform(c);
    long code = 0;
    a.getinfo(c, curl_detail::kInfoCode, &code);
    res.status = static_cast<int>(code);
    if (rc != 0 && tl_cancel && tl_cancel->load()) res.error = "stopped";
    else if (rc != 0 && !sink.aborted) res.error = sink.too_big ? "response too large" : (a.strerr ? a.strerr(rc) : "network error");
    if (hdrs) a.free_all(hdrs);
    a.cleanup(c);
    return res;
}
#else
namespace winhttp_detail {
inline std::wstring wide(const std::string& u) {
    if (u.empty()) return L"";
    const int n = MultiByteToWideChar(CP_UTF8, 0, u.data(), static_cast<int>(u.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, u.data(), static_cast<int>(u.size()), w.data(), n);
    return w;
}
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET x = nullptr) : h(x) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
inline void parse_headers(const std::string& raw, HttpResult& res) {
    std::size_t pos = 0;
    while (pos < raw.size()) {
        std::size_t end = raw.find("\r\n", pos);
        if (end == std::string::npos) end = raw.size();
        const std::string line = raw.substr(pos, end - pos);
        pos = end + 2;
        const auto c = line.find(':');
        if (c == std::string::npos) continue;
        std::string k = line.substr(0, c), v = line.substr(c + 1);
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
        if (res.headers.size() < 64) res.headers[k] = v.substr(0, 256);
    }
}
} // namespace winhttp_detail

inline HttpResult http_curl(const HttpRequest& req) {
    using namespace winhttp_detail;
    HttpResult res;
    if (req.url.rfind("http://", 0) != 0 && req.url.rfind("https://", 0) != 0) { res.error = "only http and https links are allowed"; return res; }
    if (!req.proxy.empty()) { res.error = "the AI client cannot use the Tor proxy on Windows, so it refuses to connect"; return res; }
    if (tl_cancel && tl_cancel->load()) { res.error = "stopped"; return res; }
    const std::wstring wurl = wide(req.url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = uc.dwHostNameLength = uc.dwUrlPathLength = uc.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc) || !uc.lpszHostName) { res.error = "bad address"; return res; }
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    const std::wstring path = std::wstring(uc.lpszUrlPath ? uc.lpszUrlPath : L"/", uc.lpszUrlPath ? uc.dwUrlPathLength : 1) +
                              std::wstring(uc.lpszExtraInfo ? uc.lpszExtraInfo : L"", uc.lpszExtraInfo ? uc.dwExtraInfoLength : 0);
    Handle session(WinHttpOpen(L"Prowseir-AI", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) { res.error = "network init failed"; return res; }
    const int t = static_cast<int>(req.timeout_ms);
    WinHttpSetTimeouts(session.h, 5000, static_cast<int>(req.connect_timeout_ms), t, t);
    Handle conn(WinHttpConnect(session.h, host.c_str(), uc.nPort, 0));
    if (!conn.h) { res.error = "network error"; return res; }
    const bool tls = uc.nScheme == INTERNET_SCHEME_HTTPS;
    Handle rq(WinHttpOpenRequest(conn.h, req.method == "POST" ? L"POST" : L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, tls ? WINHTTP_FLAG_SECURE : 0));
    if (!rq.h) { res.error = "network error"; return res; }
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; // redirects are handled by the caller, which re-checks every address
    WinHttpSetOption(rq.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    std::wstring hdrs;
    for (const auto& h : req.headers) hdrs += wide(h) + L"\r\n";
    const BOOL sent = WinHttpSendRequest(rq.h, hdrs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdrs.c_str(),
                                         static_cast<DWORD>(hdrs.size()), req.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(req.body.data()),
                                         static_cast<DWORD>(req.body.size()), static_cast<DWORD>(req.body.size()), 0);
    for (auto& ch : hdrs) ch = L'\0'; // headers can hold the key
    if (!sent || !WinHttpReceiveResponse(rq.h, nullptr)) { res.error = (tl_cancel && tl_cancel->load()) ? "stopped" : "network error"; return res; }
    DWORD code = 0, sz = sizeof(code);
    WinHttpQueryHeaders(rq.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    res.status = static_cast<int>(code);
    DWORD hl = 0;
    WinHttpQueryHeaders(rq.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &hl, WINHTTP_NO_HEADER_INDEX);
    if (hl > 0 && hl < 65536) {
        std::wstring wh(hl / sizeof(wchar_t) + 1, L'\0');
        if (WinHttpQueryHeaders(rq.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, wh.data(), &hl, WINHTTP_NO_HEADER_INDEX)) {
            wh.resize(hl / sizeof(wchar_t));
            std::string raw(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, wh.c_str(), -1, nullptr, 0, nullptr, nullptr)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wh.c_str(), -1, raw.data(), static_cast<int>(raw.size()), nullptr, nullptr);
            parse_headers(raw, res);
        }
    }
    std::vector<char> buf(16384);
    for (;;) {
        if (tl_cancel && tl_cancel->load()) { res.error = "stopped"; break; }
        DWORD got = 0;
        if (!WinHttpReadData(rq.h, buf.data(), static_cast<DWORD>(buf.size()), &got)) { res.error = "network error"; break; }
        if (got == 0) break;
        if (req.on_data) {
            if (!req.on_data(buf.data(), got)) break; // the caller asked to stop
        } else {
            if (res.body.size() + got > req.max_bytes) { res.error = "response too large"; break; }
            res.body.append(buf.data(), got);
        }
    }
    return res;
}
#endif

} // namespace horeyeus::ai
