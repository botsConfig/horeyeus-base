// perow-launcher: checks the update manifest, downloads and verifies a newer package, then starts the newest browser.
// Windows shortcuts start this instead of the browser; on other systems the browser hands over to it.
#include "config.hpp"
#include "platform.hpp"
#include "updater.hpp"
#include "launcher_ui.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <thread>
#include <string>
#include <vector>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <poll.h>
  #include <sys/wait.h>
  #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

// Keep GTK responsive while a network or archive operation runs.  This is
// intentionally also used by headless/no-op UI builds so the launcher follows
// one code path on every platform.
template <typename Fn>
auto wait_with_ui(horeyeus::launcher_ui::Window& ui, Fn&& fn) -> decltype(fn()) {
    auto work = std::async(std::launch::async, std::forward<Fn>(fn));
    while (work.wait_for(std::chrono::milliseconds(40)) != std::future_status::ready) {
        ui.pulse();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return work.get();
}

// ==================== HELP TEXT ====================
void print_help() {
    std::cout << "PEROW Auto-Updating Launcher v" << horeyeus::updater::kHorEyeUsVersion << " (by roman a. s. arco)\n"
              << "Usage: perow-launcher [options] [--] [url_or_browser_args...]\n\n"
              << "Options:\n"
              << "  --check-only         Check remote manifest and report whether an update exists\n"
              << "  --update-only        Download, SHA-256 verify, and stage any newer update without launching\n"
              << "  --no-update          Skip update check and launch immediately\n"
              << "  --manifest-url <u >  Override update manifest URL\n"
              << "  --version            Print installed version\n"
              << "  --help               Show this help text\n";
}

// ==================== BACKGROUND DOWNLOAD ====================
#if !defined(_WIN32)
// Downloads in a detached process and waits for it up to budget_ms. A slower download goes on while
// the browser starts, and the next start applies it: startup never hangs on a slow server.
void download_within(const std::string& url, const fs::path& dest, int budget_ms,
                     horeyeus::launcher_ui::Window* ui) {
    int done[2];
    if (::pipe(done) != 0) return;
    const pid_t child = ::fork();
    if (child == 0) {
        ::close(done[0]);
        if (::fork() != 0) ::_exit(0);
        ::setsid();
        const int null = ::open("/dev/null", O_RDWR);
        for (int fd : {0, 1, 2}) ::dup2(null, fd);
        const fs::path part = dest.string() + ".part" + std::to_string(::getpid());
        std::string err;
        std::error_code ec;
        if (horeyeus::updater::download_url_to_file(url, part, err, "1800")) fs::rename(part, dest, ec);
        ::_exit(0);
    }
    ::close(done[1]);
    if (child > 0) {
        ::waitpid(child, nullptr, 0);
        pollfd ended{done[0], POLLIN, 0};
        const auto began = std::chrono::steady_clock::now();
        int left = budget_ms;
        while (left > 0) {
            ::poll(&ended, 1, std::min(left, 100));  // the pipe closes when the download ends
            if (ui) ui->pulse();
            if (ended.revents & (POLLIN | POLLHUP | POLLERR)) break;
            left = budget_ms - static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - began).count());
        }
    }
    ::close(done[0]);
}
#endif

// ==================== STARTING THE BROWSER ====================
int launch_binary(const fs::path& bin_path, const std::vector<std::string>& pass_args) {
#if defined(_WIN32)
    ::_putenv_s(horeyeus::updater::kLaunchedMarker, "1");
    std::string cmd = "\"" + bin_path.string() + "\"";
    for (const auto& a : pass_args) {
        cmd += " \"";
        for (char c : a) {
            if (c == '"') cmd += "\\\"";
            else cmd += c;
        }
        cmd += "\"";
    }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<char> buf(cmd.begin(), cmd.end());
    buf.push_back('\0');
    if (!CreateProcessA(bin_path.string().c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::cerr << "[launcher] Failed to launch " << bin_path.string() << "\n";
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
#else
    std::vector<char*> argv;
    argv.reserve(pass_args.size() + 2);
    std::string argv0 = bin_path.string();
    argv.push_back(const_cast<char*>(argv0.c_str()));
    for (const auto& a : pass_args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    ::setenv(horeyeus::updater::kLaunchedMarker, "1", 1);
    ::execv(bin_path.c_str(), argv.data());
    std::perror("[launcher] execv failed");
    return 127;
#endif
}

} // namespace

// ==================== LAUNCHER ENTRY ====================
int main(int argc, char* argv[]) {
    horeyeus::apply_env_aliases();  // PEROW_* variables
    horeyeus::migrate_legacy_data_dir();  // carry pre-rename user data forward before anything reads it
    bool check_only = false;
    bool update_only = false;
    bool no_update = false;
    std::string manifest_override;
    std::vector<std::string> pass_args;

    bool pass_all = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i] ? argv[i] : "";
        if (!pass_all && a == "--") {
            pass_all = true;
            continue;
        }
        if (!pass_all && (a == "--help" || a == "-h")) {
            print_help();
            return 0;
        }
        if (!pass_all && (a == "--version" || a == "-v")) {
            std::cout << "PEROW " << horeyeus::updater::read_installed_version(horeyeus::UserConfig::data_root_dir()) << "\n";
            return 0;
        }
        if (!pass_all && a == "--check-only") {
            check_only = true;
            continue;
        }
        if (!pass_all && a == "--update-only") {
            update_only = true;
            continue;
        }
        if (!pass_all && a == "--no-update") {
            no_update = true;
            continue;
        }
        if (!pass_all && a == "--manifest-url" && i + 1 < argc) {
            manifest_override = argv[++i] ? argv[i] : "";
            continue;
        }
        pass_args.push_back(a);
    }

    horeyeus::UserConfig cfg;
    cfg.load();
    const fs::path exe_dir = horeyeus::platform::executable_dir();
    std::string data_dir = horeyeus::UserConfig::data_root_dir();
#if !defined(_WIN32)
    // When an older launcher starts a browser from its legacy app directory,
    // stage subsequent updates where that launcher will look for them.
    std::error_code dir_ec;
    for (const char* legacy : horeyeus::kLegacyDataDirNames) {
        const fs::path root = horeyeus::platform::user_data_dir(legacy);
        if (fs::equivalent(exe_dir, root / "app", dir_ec) && !dir_ec) {
            data_dir = root.string();
            break;
        }
        dir_ec.clear();
    }
#endif
    const std::string installed_ver = horeyeus::updater::read_installed_version(data_dir);
    const std::string installed_sha = horeyeus::updater::read_installed_sha256(data_dir);
    const std::string manifest_url = manifest_override.empty() ? cfg.update_manifest_url : manifest_override;
    const bool should_check = !no_update && (check_only || update_only || cfg.auto_update_enabled);
    // Explicit checks are intended for scripts and terminals; never pop up a
    // window for --check-only.  Auto-update and --update-only remain visual.
    horeyeus::launcher_ui::Window update_window((should_check && !check_only) ? installed_ver : "");
    if (should_check) update_window.set_status("Checking for updates…", "Current version  " + installed_ver);
    if (should_check) {
        const auto began = std::chrono::steady_clock::now();
        std::string body, err;
        const bool fetched = wait_with_ui(update_window, [&] {
            return horeyeus::updater::fetch_url_text(manifest_url, body, err);
        });
        if (!fetched) {
            if (check_only || update_only) {
                update_window.close();
                std::cout << "Update check unavailable (" << err << ") — current v" << installed_ver << "\n";
                return update_only ? 1 : 0;
            }
            std::cerr << "[launcher] Offline/skip update check (" << err << ")\n";
        } else {
            auto man = horeyeus::updater::parse_release_manifest(body, horeyeus::updater::current_platform_key());
            if (!man.valid()) {
                if (check_only || update_only) {
                    std::cout << "PEROW v" << installed_ver << " (no remote package in manifest)\n";
                    update_window.close();
                    return update_only ? 1 : 0;
                }
            } else if (horeyeus::updater::should_apply_update(man, installed_ver, installed_sha)) {
                if (check_only) {
                    update_window.close();
                    if (horeyeus::updater::compare_semver(man.version, installed_ver) > 0) {
                        std::cout << "Update available: v" << installed_ver << " -> v" << man.version << " (" << man.file << ")\n";
                    } else {
                        std::cout << "Update available: v" << man.version << " rebuild (" << man.file << ")\n";
                    }
                    return 0;
                }
                std::string pkg_name = man.file.empty() ? "perow-update.pkg" : horeyeus::platform::sanitize_filename(man.file, "perow-update.pkg");
                update_window.set_status("Downloading the update…", "PEROW " + installed_ver + " → " + man.version);
                fs::path tmp_pkg = horeyeus::platform::temp_root_dir() / ("perow-upd-" + pkg_name);
                bool have_package = false;
#if defined(_WIN32)
                // Keep the native status window responsive during the synchronous
                // WinHTTP transfer; this path cannot use the detached POSIX helper.
                have_package = wait_with_ui(update_window, [&] {
                    return horeyeus::updater::download_url_to_file(man.url, tmp_pkg, err);
                });
#else
                if (update_only) {  // asked for from the browser: nothing waits for the window
                    have_package = wait_with_ui(update_window, [&] {
                        return horeyeus::updater::download_url_to_file(man.url, tmp_pkg, err);
                    });
                } else {
                    std::error_code dir_ec;
                    tmp_pkg = fs::path(data_dir) / "updates" / pkg_name;
                    fs::create_directories(tmp_pkg.parent_path(), dir_ec);
                    have_package = !man.sha256.empty() && fs::is_regular_file(tmp_pkg, dir_ec) &&
                        horeyeus::updater::sha256_file(tmp_pkg) == horeyeus::updater::to_lower_copy(man.sha256);
                    if (!have_package) {
                        fs::remove(tmp_pkg, dir_ec);
                        const auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - began).count();
                        download_within(man.url, tmp_pkg, spent < 5000 ? static_cast<int>(5000 - spent) : 0, &update_window);
                        have_package = fs::is_regular_file(tmp_pkg, dir_ec);
                        if (!have_package) err = "still downloading; applied at the next start";
                    }
                }
#endif
                const bool applied = have_package && wait_with_ui(update_window, [&] {
                    return horeyeus::updater::apply_update_package(tmp_pkg, man, exe_dir, data_dir, err);
                });
                if (applied) {
                    update_window.set_status("Update installed", "PEROW " + man.version + " is ready");
                    std::error_code ec;
                    fs::remove(tmp_pkg, ec);
                    if (update_only) {
                        update_window.close();
                        std::cout << "Updated PEROW to v" << man.version << " — restart browser to apply\n";
                        return 0;
                    }
                    std::cout << "Updated PEROW to v" << man.version << "\n";
                } else {
                    update_window.set_status("Update will continue next time", err.empty() ? "The browser can start safely" : err);
                    std::error_code ec;
                    fs::remove(tmp_pkg, ec);
                    if (update_only) {
                        update_window.close();
                        std::cerr << "Update failed (" << err << ")\n";
                        return 1;
                    }
                    std::cerr << "[launcher] Update skipped (" << err << ")\n";
                }
            } else if (check_only || update_only) {
                update_window.close();
                std::cout << "PEROW is up to date (v" << installed_ver << ")\n";
                return 0;
            }
        }
    }

    update_window.close();
    if (check_only || update_only) return 0;

    return launch_binary(horeyeus::updater::resolve_browser_binary(exe_dir, data_dir), pass_args);
}
