#pragma once
// Finds or starts a local Tor SOCKS proxy for Tor tabs and whole-browser Tor mode.

#include "platform.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#if defined(__linux__) || defined(__APPLE__)
  #include <arpa/inet.h>
  #include <fcntl.h>
  #include <netinet/in.h>
  #include <signal.h>
  #include <sys/select.h>
  #include <sys/socket.h>
  #include <sys/wait.h>
  #include <unistd.h>
#endif

namespace horeyeus {

// ==================== TOR STATUS ====================
struct TorStatus {
    bool running = false;
    bool managed_by_horeyeus = false;
    int port = 9050;
    std::string proxy_uri = "socks5://127.0.0.1:9050";
    std::string message;
};

// ==================== TOR MANAGER ====================
class TorManager {
public:
    TorManager() = default;
    ~TorManager() { stop_managed_tor(); }

    TorManager(const TorManager&) = delete;
    TorManager& operator=(const TorManager&) = delete;

    static bool is_local_port_open(int port) {
        if (port <= 0 || port > 65535) return false;
#if defined(__linux__) || defined(__APPLE__)
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return false;
        int flags = ::fcntl(fd, F_GETFL, 0);
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(port));
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

        int res = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        bool ok = false;
        if (res == 0) {
            ok = true;
        } else {
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(fd, &wfds);
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 120000; // 120ms probe
            if (::select(fd + 1, nullptr, &wfds, nullptr, &tv) > 0) {
                int so_err = 0;
                socklen_t len = sizeof(so_err);
                if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &len) == 0 && so_err == 0) {
                    ok = true;
                }
            }
        }
        ::close(fd);
        return ok;
#else
        return false;
#endif
    }

    // Ensures Tor SOCKS5 is ready (checks preferred port, 9050, 9150, or launches managed ephemeral tor on Linux).
    // NEVER called at startup — only invoked when user explicitly turns on Tor Mode or a Tor Tab!
    TorStatus ensure_tor_ready(int preferred_port = 9050) {
        TorStatus st;
        st.port = preferred_port > 0 ? preferred_port : 9050;
        st.proxy_uri = "socks5://127.0.0.1:" + std::to_string(st.port);

        if (is_local_port_open(st.port)) {
            st.running = true;
            st.managed_by_horeyeus = (managed_pid_ > 0 && st.port == managed_port_);
            st.message = "TOR ACTIVE via " + st.proxy_uri;
            return st;
        }
        for (int candidate : {9050, 9150}) {
            if (candidate != st.port && is_local_port_open(candidate)) {
                st.port = candidate;
                st.proxy_uri = "socks5://127.0.0.1:" + std::to_string(candidate);
                st.running = true;
                st.message = "TOR ACTIVE via existing local daemon " + st.proxy_uri;
                return st;
            }
        }
        if (managed_pid_ > 0) {
#if defined(__linux__)
            int status = 0;
            if (::waitpid(managed_pid_, &status, WNOHANG) != 0) {
                managed_pid_ = -1;
            }
#endif
            if (managed_pid_ > 0 && is_local_port_open(managed_port_)) {
                st.port = managed_port_;
                st.proxy_uri = "socks5://127.0.0.1:" + std::to_string(managed_port_);
                st.running = true;
                st.managed_by_horeyeus = true;
                st.message = "TOR ACTIVE via managed Prowseir Tor (" + st.proxy_uri + ")";
                return st;
            }
        }

#if defined(__linux__)
        // Try launching a clean ephemeral Tor daemon if `tor` binary is installed
        const char* tor_bin = nullptr;
        for (const char* p : {"/usr/bin/tor", "/usr/local/bin/tor", "/bin/tor"}) {
            std::error_code ec;
            if (std::filesystem::exists(p, ec)) { tor_bin = p; break; }
        }
        if (tor_bin && managed_pid_ <= 0) {
            managed_port_ = 9055 + static_cast<int>(platform::current_pid() % 40);
            managed_data_dir_ = (platform::temp_root_dir() / ("horeyeus-tor-" + std::to_string(platform::current_pid()))).string();
            std::error_code ec;
            std::filesystem::create_directories(managed_data_dir_, ec);
            std::filesystem::permissions(managed_data_dir_,
                                         std::filesystem::perms::owner_all,
                                         std::filesystem::perm_options::replace, ec);
            std::string torrc_path = (std::filesystem::path(managed_data_dir_) / "torrc").string();
            {
                std::ofstream rc(torrc_path, std::ios::trunc);
                rc << "# Isolated Prowseir ephemeral torrc (ignores /etc/tor/torrc & /run/tor/control)\n";
            }

            pid_t pid = ::fork();
            if (pid == 0) {
                int devnull = ::open("/dev/null", O_RDWR);
                if (devnull >= 0) {
                    ::dup2(devnull, STDOUT_FILENO);
                    ::dup2(devnull, STDERR_FILENO);
                    ::close(devnull);
                }
                std::string socks_arg = "127.0.0.1:" + std::to_string(managed_port_);
                ::execl(tor_bin, "tor",
                        "-f", torrc_path.c_str(),
                        "--defaults-torrc", torrc_path.c_str(),
                        "--SocksPort", socks_arg.c_str(),
                        "--DataDirectory", managed_data_dir_.c_str(),
                        "--RunAsDaemon", "0",
                        nullptr);
                ::_exit(127);
            } else if (pid > 0) {
                managed_pid_ = pid;
                for (int i = 0; i < 20; ++i) {
                    if (is_local_port_open(managed_port_)) break;
                    int st_wait = 0;
                    if (::waitpid(managed_pid_, &st_wait, WNOHANG) != 0) {
                        managed_pid_ = -1;
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(80));
                }
                if (managed_pid_ > 0 && is_local_port_open(managed_port_)) {
                    st.port = managed_port_;
                    st.proxy_uri = "socks5://127.0.0.1:" + std::to_string(managed_port_);
                    st.running = true;
                    st.managed_by_horeyeus = true;
                    st.message = "TOR ACTIVE via managed ephemeral Tor (" + st.proxy_uri + ")";
                    return st;
                }
            }
        }
#endif

        st.running = false;
        st.message = "No local Tor SOCKS5 proxy reachable on 127.0.0.1:" + std::to_string(st.port) +
                     " — Tor blocked (fail-closed); start Tor or change its port in Settings, then retry.";
        return st;
    }

    void stop_managed_tor() {
#if defined(__linux__)
        if (managed_pid_ > 0) {
            ::kill(managed_pid_, SIGTERM);
            int status = 0;
            ::waitpid(managed_pid_, &status, WNOHANG);
            managed_pid_ = -1;
        }
#endif
        if (!managed_data_dir_.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(managed_data_dir_, ec);
            managed_data_dir_.clear();
        }
    }

    int active_port() const { return managed_pid_ > 0 ? managed_port_ : 9050; }
    bool has_managed_tor() const { return managed_pid_ > 0; }

private:
#if defined(__linux__)
    pid_t managed_pid_ = -1;
#else
    int managed_pid_ = -1;
#endif
    int managed_port_ = 9055;
    std::string managed_data_dir_;
};

} // namespace horeyeus
