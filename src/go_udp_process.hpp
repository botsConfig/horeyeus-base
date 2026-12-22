#pragma once

// The horeyeus-udp helper as a child process, for the macOS and Windows ports (Linux uses GSubprocess,
// see go_native_linux.hpp). Started without a shell; stdin and stdout are pipes; stderr goes nowhere.
// Lines are read and written on worker threads, so the UI never blocks; each stdout line, and finally
// end of output, is handed to `deliver` on the reader thread: the caller moves it to its UI thread.

#include "go_udp_core.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
  #include <windows.h>
#else
  #include <csignal>
  #include <fcntl.h>
  #include <spawn.h>
  #include <sys/types.h>
  #include <sys/wait.h>
  #include <unistd.h>
extern char** environ;
#endif

namespace horeyeus {

// ==================== GOUDP PROCESS ====================
class GoUdpProcess : public std::enable_shared_from_this<GoUdpProcess> {
public:
    // line: one stdout line without "\n"; eof: the helper closed its output (line is empty then).
    using Deliver = std::function<void(std::string line, bool eof)>;

    // ==================== PUBLIC API ====================
    // nullptr and err set when the helper cannot be started.
    static std::shared_ptr<GoUdpProcess> start(const std::string& helper, const std::string& url,
                                               const std::string& state_dir, Deliver deliver, std::string& err) {
        return start_argv({helper, url, state_dir}, std::move(deliver), err);
    }

    // Any program: argv[0] is its path. Used for the helper and for a local chatd.
    static std::shared_ptr<GoUdpProcess> start_argv(const std::vector<std::string>& argv, Deliver deliver,
                                                    std::string& err) {
        auto p = std::shared_ptr<GoUdpProcess>(new GoUdpProcess());
        p->deliver_ = std::move(deliver);
        if (argv.empty() || !p->spawn(argv, err)) return nullptr;
        std::thread([p] { p->read_loop(); }).detach();
        std::thread([p] { p->write_loop(); }).detach();
        return p;
    }

    // Queues a complete line ("MSG ...\n"); dropped once stopping or after the helper is gone.
    void write_line(std::string line) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (closing_ || broken_) return;
            queued_ += line.size();
            queue_.push_back(std::move(line));
        }
        cv_.notify_all();
    }

    size_t queued() {
        std::lock_guard<std::mutex> lock(mu_);
        return queued_;
    }

    // EOF on stdin lets the helper store what is queued and exit; it is killed after 3 s, or at once.
    void stop(bool now) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (closing_) { if (!now) return; }
            closing_ = true;
            if (now) { queue_.clear(); queued_ = 0; }
        }
        cv_.notify_all();
        if (now) { kill(); return; }
        auto self = shared_from_this();
        std::thread([self] {
            std::unique_lock<std::mutex> lock(self->mu_);
            self->exit_cv_.wait_for(lock, std::chrono::seconds(3), [&] { return self->exited_; });
            lock.unlock();
            self->kill();
        }).detach();
    }

    ~GoUdpProcess() {
#if defined(_WIN32)
        if (in_) CloseHandle(in_);
        if (out_) CloseHandle(out_);
        if (process_) CloseHandle(process_);
#else
        if (in_ >= 0) ::close(in_);
        if (out_ >= 0) ::close(out_);
#endif
    }

private:
    GoUdpProcess() = default;

// ==================== WINDOWS PROCESS ====================
#if defined(_WIN32)
    HANDLE process_ = nullptr, in_ = nullptr, out_ = nullptr;

    static std::wstring widen(const std::string& s) {
        if (s.empty()) return {};
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
    // One argument quoted for CommandLineToArgvW / the MSVC runtime.
    static void append_arg(std::wstring& cmd, const std::wstring& arg) {
        if (!cmd.empty()) cmd += L' ';
        cmd += L'"';
        size_t slashes = 0;
        for (wchar_t c : arg) {
            if (c == L'\\') { ++slashes; continue; }
            if (c == L'"') cmd.append(slashes * 2 + 1, L'\\');
            else cmd.append(slashes, L'\\');
            slashes = 0;
            cmd += c;
        }
        cmd.append(slashes * 2, L'\\');
        cmd += L'"';
    }

    bool spawn(const std::vector<std::string>& argv, std::string& err) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE child_in = nullptr, child_out = nullptr;
        if (!CreatePipe(&child_in, &in_, &sa, 0)) { err = "Cannot create a pipe."; return false; }
        if (!CreatePipe(&out_, &child_out, &sa, 0)) {
            CloseHandle(child_in); err = "Cannot create a pipe."; return false;
        }
        SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

        // Only these three handles reach the child.
        HANDLE inherit[3] = {child_in, child_out, nul != INVALID_HANDLE_VALUE ? nul : child_out};
        SIZE_T attr_size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
        std::vector<unsigned char> attr_buf(attr_size);
        auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
        const DWORD n_inherit = inherit[2] == child_out ? 2 : 3;
        bool ok = InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size) &&
                  UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, n_inherit * sizeof(HANDLE),
                                            nullptr, nullptr);

        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = child_in;
        si.StartupInfo.hStdOutput = child_out;
        si.StartupInfo.hStdError = inherit[2];
        si.lpAttributeList = attrs;

        const std::wstring exe = widen(argv[0]);
        std::wstring cmd;
        for (const auto& a : argv) append_arg(cmd, widen(a));
        PROCESS_INFORMATION pi{};
        ok = ok && CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
        if (attrs) DeleteProcThreadAttributeList(attrs);
        CloseHandle(child_in);
        CloseHandle(child_out);
        if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        if (!ok) {
            err = "Cannot start " + std::filesystem::path(argv[0]).filename().string() + " (error " +
                  std::to_string(GetLastError()) + ").";
            return false;
        }
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
        return true;
    }

    long read_some(char* buf, size_t n) {
        DWORD got = 0;
        if (!ReadFile(out_, buf, static_cast<DWORD>(n), &got, nullptr)) return -1;
        return static_cast<long>(got);
    }
    bool write_all(const std::string& s) {
        size_t done = 0;
        while (done < s.size()) {
            DWORD put = 0;
            if (!WriteFile(in_, s.data() + done, static_cast<DWORD>(s.size() - done), &put, nullptr)) return false;
            done += put;
        }
        return true;
    }
    void close_input() {
        if (in_) { CloseHandle(in_); in_ = nullptr; }
    }
    void wait_exit() { WaitForSingleObject(process_, INFINITE); }
    void reap() {}  // the handle keeps the process object, so a late TerminateProcess is harmless
    void kill() {
        std::lock_guard<std::mutex> lock(mu_);
        if (!exited_ && process_) TerminateProcess(process_, 1);
    }
#else
    // ==================== POSIX PROCESS ====================
    pid_t pid_ = -1;
    int in_ = -1, out_ = -1;

    bool spawn(const std::vector<std::string>& args, std::string& err) {
        std::signal(SIGPIPE, SIG_IGN);  // a helper that died must not take the browser with it
        int to_child[2], from_child[2];
        if (::pipe(to_child) != 0) { err = "Cannot create a pipe."; return false; }
        if (::pipe(from_child) != 0) {
            ::close(to_child[0]); ::close(to_child[1]); err = "Cannot create a pipe."; return false;
        }
        for (int fd : {to_child[1], from_child[0]}) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, to_child[0], 0);
        posix_spawn_file_actions_adddup2(&actions, from_child[1], 1);
        posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_addclose(&actions, to_child[0]);
        posix_spawn_file_actions_addclose(&actions, from_child[1]);
        posix_spawnattr_t attr;
        posix_spawnattr_init(&attr);
#if defined(POSIX_SPAWN_CLOEXEC_DEFAULT)
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);  // macOS: nothing else is inherited
#endif
        std::vector<std::string> owned = args;
        std::vector<char*> argv;
        for (auto& a : owned) argv.push_back(a.data());
        argv.push_back(nullptr);
        const int rc = posix_spawn(&pid_, owned[0].c_str(), &actions, &attr, argv.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
        posix_spawnattr_destroy(&attr);
        ::close(to_child[0]);
        ::close(from_child[1]);
        in_ = to_child[1];
        out_ = from_child[0];
        if (rc != 0) {
            pid_ = -1;
            err = "Cannot start " + std::filesystem::path(args[0]).filename().string() + ": " + std::strerror(rc);
            return false;
        }
        return true;
    }

    long read_some(char* buf, size_t n) {
        for (;;) {
            const ssize_t got = ::read(out_, buf, n);
            if (got < 0 && errno == EINTR) continue;
            return static_cast<long>(got);
        }
    }
    bool write_all(const std::string& s) {
        size_t done = 0;
        while (done < s.size()) {
            const ssize_t put = ::write(in_, s.data() + done, s.size() - done);
            if (put < 0 && errno == EINTR) continue;
            if (put <= 0) return false;
            done += static_cast<size_t>(put);
        }
        return true;
    }
    void close_input() {
        if (in_ >= 0) { ::close(in_); in_ = -1; }
    }
    // Waits without reaping: until exited_ is set under the lock, kill() may still signal this pid safely.
    void wait_exit() {
        siginfo_t info{};
        while (::waitid(P_PID, static_cast<id_t>(pid_), &info, WEXITED | WNOWAIT) < 0 && errno == EINTR) {}
    }
    void reap() {
        int status = 0;
        while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
    }
    void kill() {
        std::lock_guard<std::mutex> lock(mu_);
        if (!exited_ && pid_ > 0) ::kill(pid_, SIGKILL);  // not yet reaped, so the pid is still ours
    }
#endif

    // ==================== IO THREADS ====================
    void read_loop() {
        std::string pending;
        std::vector<char> buf(64 * 1024);
        bool too_long = false;
        for (;;) {
            const long got = read_some(buf.data(), buf.size());
            if (got <= 0) break;
            size_t start = 0;
            for (long i = 0; i < got; ++i) {
                if (buf[static_cast<size_t>(i)] != '\n') continue;
                pending.append(buf.data() + start, static_cast<size_t>(i) - start);
                deliver_(std::move(pending), false);
                pending.clear();
                start = static_cast<size_t>(i) + 1;
            }
            pending.append(buf.data() + start, static_cast<size_t>(got) - start);
            if (pending.size() > kGoUdpMaxLine) { too_long = true; break; }
        }
        if (too_long) {
            deliver_("ERR The goudp helper sent a line that is too long.", false);
            kill();
        }
        wait_exit();
        {
            std::lock_guard<std::mutex> lock(mu_);
            exited_ = true;
            broken_ = true;
            queue_.clear();
            queued_ = 0;
        }
        reap();
        exit_cv_.notify_all();
        cv_.notify_all();
        deliver_(std::string(), true);
    }

    void write_loop() {
        for (;;) {
            std::string line;
            {
                std::unique_lock<std::mutex> lock(mu_);
                cv_.wait(lock, [&] { return !queue_.empty() || closing_ || broken_; });
                if (queue_.empty() || broken_) break;  // closing with nothing left, or the helper is gone
                line = std::move(queue_.front());
                queue_.pop_front();
            }
            const bool ok = write_all(line);
            std::lock_guard<std::mutex> lock(mu_);
            queued_ -= std::min(queued_, line.size());
            if (!ok) { broken_ = true; queue_.clear(); queued_ = 0; break; }
        }
        std::lock_guard<std::mutex> lock(mu_);
        close_input();
    }

    Deliver deliver_;
    std::mutex mu_;
    std::condition_variable cv_, exit_cv_;
    std::deque<std::string> queue_;
    size_t queued_ = 0;
    bool closing_ = false, broken_ = false, exited_ = false;
};

} // namespace horeyeus
