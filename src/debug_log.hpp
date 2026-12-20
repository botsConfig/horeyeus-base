#pragma once
// Opt-in debug logging (Settings > AI and debug > "Send debug logs"). OFF by default.
//  - While off, log() does nothing and no trigger is installed.
//  - While on: a redacted ring buffer keeps the last events; triggers (crash signal handler, AI errors, page load
//    failures, update-check failures) add events; an upload to <origin>/api/debuglog is sent on a crash found at
//    the next start, on an error event, or when the user presses "Send now". Uploads are rate limited and capped.
// What is logged: category, short message, error codes, app version, OS, AI mode. NEVER page URLs, page content,
// chat text, file contents or secrets: every line goes through ai::redact and has the home folder masked.
#include "ai_core.hpp"
#include "ai_http.hpp"
#include "passkeys.hpp"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#endif

namespace horeyeus::debuglog {

constexpr std::size_t kMaxLines = 400;
constexpr std::size_t kMaxLineChars = 300;
constexpr std::size_t kMaxUploadBytes = 48 * 1024;
constexpr long long kMinUploadGapSec = 600; // at most one upload per 10 minutes
constexpr std::size_t kCrashTailBytes = 16 * 1024;

inline std::string mask_paths(std::string s, const std::string& home) {
    if (home.size() > 3) for (std::size_t p = 0; (p = s.find(home, p)) != std::string::npos; p += 1) s.replace(p, home.size(), "~");
    return s;
}

// Everything a log line may contain goes through here.
inline std::string clean_line(const std::string& raw, const std::string& home) {
    std::string s = mask_paths(ai::redact(raw), home);
    for (char& c : s) if (static_cast<unsigned char>(c) < 32 && c != '\t') c = ' ';
    if (s.size() > kMaxLineChars) s.resize(kMaxLineChars);
    return s;
}

class DebugLog {
public:
    using Clock = std::function<long long()>; // epoch seconds, injectable for tests

    static DebugLog& instance() {
        static DebugLog d;
        return d;
    }

    void configure(bool enabled, const std::string& data_dir, const std::string& home, const std::string& version,
                   const std::string& os, Clock clock = nullptr) {
        std::lock_guard<std::mutex> g(m_);
        enabled_ = enabled;
        data_dir_ = data_dir;
        home_ = home;
        version_ = version;
        os_ = os;
        if (clock) clock_ = std::move(clock);
        if (!enabled_) { lines_.clear(); tail_len_ = 0; }
    }
    bool enabled() const { std::lock_guard<std::mutex> g(m_); return enabled_; }

    void log(const std::string& category, const std::string& message) {
        std::lock_guard<std::mutex> g(m_);
        if (!enabled_) return;
        lines_.push_back(std::to_string(now()) + " [" + clean_line(category, home_).substr(0, 24) + "] " + clean_line(message, home_));
        if (lines_.size() > kMaxLines) lines_.pop_front();
        refresh_tail();
    }

    // Plain text, newest last, with a short header. Safe to show to the user before sending.
    std::string snapshot(const std::string& ai_mode) const {
        std::lock_guard<std::mutex> g(m_);
        std::string out = "app " + version_ + " os " + os_ + " ai_mode " + ai_mode + "\n";
        for (const auto& l : lines_) out += l + "\n";
        return out;
    }

    // Upload rules: enabled, not too soon after the last one, never empty. Returns false when it must not be sent.
    bool may_upload() const {
        std::lock_guard<std::mutex> g(m_);
        return enabled_ && !lines_.empty() && (last_upload_ == 0 || now() - last_upload_ >= kMinUploadGapSec);
    }
    void note_uploaded() { std::lock_guard<std::mutex> g(m_); last_upload_ = now(); }

    std::string upload_body(const std::string& reason, const std::string& ai_mode) const {
        std::string text = snapshot(ai_mode);
        if (text.size() > kMaxUploadBytes) text = text.substr(text.size() - kMaxUploadBytes); // keep the newest part
        passkeys::Json j = passkeys::Json::object();
        j.set("v", 1).set("app", version()).set("os", os()).set("reason", reason).set("log", text);
        return j.dump();
    }

    // Sends the log. `force` (the "Send now" button) skips the rate gap but still needs the setting on.
    bool upload(const ai::HttpFn& http, const std::string& origin, const std::string& reason, const std::string& ai_mode, bool force) {
        if (!enabled()) return false;
        if (!force && !may_upload()) return false;
        if (force && snapshot(ai_mode).find('\n') == std::string::npos) return false;
        ai::HttpRequest req;
        req.method = "POST";
        req.url = origin + "/api/debuglog";
        req.body = upload_body(reason, ai_mode);
        req.timeout_ms = 10000;
        req.headers = {"content-type: application/json"};
        const ai::HttpResult r = http(req);
        if (!r.ok()) return false;
        note_uploaded();
        return true;
    }

    // ---- crash trigger -----------------------------------------------------------------------------------
    // Installs SIGSEGV/SIGABRT/SIGBUS/SIGFPE/SIGILL handlers that write the newest log tail to debug-crash.log with
    // async-signal-safe calls only (open/write/close), then re-raise. Does nothing while the setting is off.
    bool install_crash_trigger() {
#if !defined(_WIN32)
        std::lock_guard<std::mutex> g(m_);
        if (!enabled_ || data_dir_.empty()) return false;
        const std::string path = (std::filesystem::path(data_dir_) / "debug-crash.log").string();
        if (path.size() >= sizeof(crash_path_)) return false;
        std::memcpy(crash_path_, path.c_str(), path.size() + 1);
        refresh_tail();
        struct sigaction sa {};
        sa.sa_handler = &DebugLog::on_signal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND; // second fault uses the default action
        for (int s : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) sigaction(s, &sa, nullptr);
        installed_ = true;
        return true;
#else
        std::lock_guard<std::mutex> g(m_);
        if (!enabled_ || data_dir_.empty()) return false;
        const std::string path = (std::filesystem::path(data_dir_) / "debug-crash.log").string();
        if (path.size() >= sizeof(crash_path_)) return false;
        std::memcpy(crash_path_, path.c_str(), path.size() + 1);
        refresh_tail();
        SetUnhandledExceptionFilter(&DebugLog::on_exception);
        installed_ = true;
        return true;
#endif
    }
    bool crash_trigger_installed() const { std::lock_guard<std::mutex> g(m_); return installed_; }

    // At start: moves a crash file left by the last run into the ring (so it can be uploaded). Returns true if found.
    bool collect_previous_crash() {
        std::string dir;
        { std::lock_guard<std::mutex> g(m_); if (!enabled_) return false; dir = data_dir_; }
        const std::filesystem::path p = std::filesystem::path(dir) / "debug-crash.log";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec)) return false;
        std::ifstream in(p, std::ios::binary);
        std::string line;
        std::size_t n = 0;
        while (std::getline(in, line) && n++ < 200) log("crash", line);
        in.close();
        std::filesystem::remove(p, ec);
        return n > 0;
    }

    std::string version() const { std::lock_guard<std::mutex> g(m_); return version_; }
    std::string os() const { std::lock_guard<std::mutex> g(m_); return os_; }
    std::size_t line_count() const { std::lock_guard<std::mutex> g(m_); return lines_.size(); }

private:
    mutable std::mutex m_;
    bool enabled_ = false, installed_ = false;
    std::string data_dir_, home_, version_, os_;
    std::deque<std::string> lines_;
    long long last_upload_ = 0;
    Clock clock_;

    // fixed buffers the signal handler reads (no allocation, no locks)
    static inline char crash_path_[512] = {0};
    static inline char tail_[kCrashTailBytes] = {0};
    static inline volatile std::size_t tail_len_ = 0;

    long long now() const {
        return clock_ ? clock_() : std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    }
    void refresh_tail() {
        std::string t;
        for (auto it = lines_.rbegin(); it != lines_.rend() && t.size() < kCrashTailBytes - 400; ++it) t = *it + "\n" + t;
        const std::size_t n = std::min(t.size(), kCrashTailBytes - 1);
        std::memcpy(tail_, t.data() + (t.size() - n), n);
        tail_len_ = n;
    }
#if !defined(_WIN32)
    static void on_signal(int sig) {
        if (crash_path_[0]) {
            const int fd = ::open(crash_path_, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd >= 0) {
                const char head[] = "crash signal ";
                (void)!::write(fd, head, sizeof(head) - 1);
                char num[4] = {static_cast<char>('0' + (sig / 10) % 10), static_cast<char>('0' + sig % 10), '\n', 0};
                (void)!::write(fd, num, 3);
                (void)!::write(fd, tail_, tail_len_);
                ::close(fd);
            }
        }
        ::raise(sig);
    }
#else
    // Windows: a crash (unhandled exception) writes the log tail with plain file calls, then lets Windows continue.
    static LONG WINAPI on_exception(EXCEPTION_POINTERS*) {
        if (crash_path_[0]) {
            HANDLE h = CreateFileA(crash_path_, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                const char head[] = "crash exception\n";
                DWORD w = 0;
                WriteFile(h, head, sizeof(head) - 1, &w, nullptr);
                WriteFile(h, tail_, static_cast<DWORD>(tail_len_), &w, nullptr);
                CloseHandle(h);
            }
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
#endif
};

inline void log(const std::string& category, const std::string& message) { DebugLog::instance().log(category, message); }

} // namespace horeyeus::debuglog
