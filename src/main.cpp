// Program entry of the browser: parses the command line, loads config and privacy state, then runs BrowserApp.
// Shared by all platforms; the Linux branches set GTK/WebKit environment variables first.
#include "bookmarks.hpp"
#include "browser_ui.hpp"
#include "config.hpp"
#include "platform.hpp"
#include "privacy_manager.hpp"
#if defined(__linux__)
  #include "gtk_webkit_abi.hpp"
#endif

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#if !defined(_WIN32)
  #include "updater.hpp"
  #include <signal.h>
  #include <sys/stat.h>
  #include <sys/types.h>
  #include <unistd.h>
#endif

// ==================== SHUTDOWN FLAG, SIGNALS AND HELP ====================
namespace horeyeus {
volatile std::sig_atomic_t g_shutdown_requested = 0;
}

namespace {

horeyeus::PrivacyManager* g_privacy = nullptr;

void cleanup_on_exit() {
    if (g_privacy) g_privacy->shutdown_and_delete_cache();
}

void signal_handler(int) {
    horeyeus::g_shutdown_requested = 1;
}

void print_help(const char* prog) {
    std::cout
        << "PEROW — Free Lightweight High-Contrast No-AI C++ Browser (by roman a. s. arco)\n"
        << "Copyright (c) 2026 Roman A. S. Arco. All Rights Reserved (Freeware License — see LICENSE file).\n"
        << "Platform: " << horeyeus::platform::os_name() << "\n\n"
        << "Usage:\n"
        << "  " << prog << " [URL]\n"
        << "  " << prog << " --help    Show this help message\n\n"
        << "All features are accessible directly from the top toolbar ('⋮' menu & '⚙' Settings).\n"
        << "  --help       Show CLI options\n\n"
        << "Highlights:\n"
        << "  - Auto-deletes browser cache on close; per-site data saving & full session save in Settings\n"
        << "  - Built-in Downloads Manager (Ctrl+J), History (Ctrl+H), Unified Project Account\n"
        << "  - Share Link (Copy URL), Bookmark (Ctrl+D), Mute Tab (Ctrl+M), Print/PDF (Ctrl+P)\n"
        << "  - Smooth inline media playback (manual F11 / player fullscreen; auto-fullscreen OFF by default)\n"
        << "  - Opt-in Privacy Controls (Tab Isolation, Tor routing, JS Blocker, Window Scale 75-200%)\n"
        << "  - 7 Themes, 5 Search Engines, Detective Notes, .pext Extensions, Settings (Ctrl+,)\n\n"
        << "Shortcuts:\n"
        << "  Ctrl+T New tab | Ctrl+W Close tab | Ctrl+Shift+T Reopen closed tab | Ctrl+Tab Next tab\n"
        << "  Ctrl+L Focus URL bar | Ctrl+F Find in page | Ctrl+D Bookmark | Ctrl+J Downloads | Ctrl+H History\n"
        << "  Ctrl+M Mute tab | Ctrl+P Print/PDF | Ctrl+, Settings | F11 Fullscreen | F12 DevTools | Alt+Left/Right History\n";
}

// ==================== TEMPORARY SESSION DIRECTORY SWEEP ====================
// The browser keeps all WebKit data and cache of a run (and of isolated and Tor tabs, which use their own
// in-memory contexts but share the session cache folder) in <temp>/perow-session-<pid>-<token>.
// PrivacyManager deletes it at exit, but WebKit's network process can write to it again afterwards
// (HSTS, resource-load statistics and storage files contain the visited host names), and a killed
// browser never deletes it. Only directories with exactly this name pattern are ever touched.
// "perow-session-<pid>-<token>" (or the older prefix) -> pid, or -1 when the name is not one of ours.
long long session_dir_pid(const std::string& name) {
    size_t i = 0;
    for (const char* prefix : horeyeus::kSessionDirPrefixes)
        if (name.rfind(prefix, 0) == 0) { i = std::char_traits<char>::length(prefix); break; }
    if (i == 0 || name.size() <= i) return -1;
    long long pid = 0;
    size_t digits = 0;
    while (i < name.size() && name[i] >= '0' && name[i] <= '9' && digits < 10) { pid = pid * 10 + (name[i] - '0'); ++i; ++digits; }
    if (digits == 0 || i >= name.size() || name[i] != '-' || i + 1 >= name.size()) return -1;
    for (size_t k = i + 1; k < name.size(); ++k) {
        const char c = name[k];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return -1;
    }
    return pid;
}

#if defined(__linux__)
void sweep_stale_session_dirs() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = horeyeus::platform::temp_root_dir();
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const long long pid = session_dir_pid(name);
        if (pid <= 0) continue;
        std::error_code sec;
        const fs::file_status st = it->symlink_status(sec);
        if (sec || st.type() != fs::file_type::directory) continue;  // never follow a link
        struct stat sb;
        if (::lstat(it->path().c_str(), &sb) != 0 || sb.st_uid != ::geteuid()) continue;  // only our own
        if (::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM) continue;  // that browser still runs
        fs::remove_all(it->path(), sec);
    }
}

void final_session_sweep(const std::string& session_dir) {
    namespace fs = std::filesystem;
    if (session_dir.empty()) return;
    if (session_dir_pid(fs::path(session_dir).filename().string()) < 0) return;
    std::error_code ec;
    int stable = 0;
    for (int round = 0; round < 6 && stable < 2; ++round) {
        if (fs::exists(session_dir, ec)) { fs::remove_all(session_dir, ec); stable = 0; }
        else ++stable;
        ::usleep(120 * 1000);  // give WebKit's helper processes time to finish their last write
    }
    if (fs::exists(session_dir, ec)) fs::remove_all(session_dir, ec);
}
#else
void sweep_stale_session_dirs() {}
void final_session_sweep(const std::string&) {}
#endif

// ==================== HAND-OVER TO THE LAUNCHER ====================
// Started directly with perow-launcher next to it: the launcher checks for an update and starts the
// newest installed browser, with the same arguments. Windows shortcuts start the launcher themselves.
void hand_over_to_launcher(int argc, char** argv) {
#if !defined(_WIN32)
    const char* marker = horeyeus::updater::kLaunchedMarker;
    if (std::getenv(marker)) {
        ::unsetenv(marker);  // one hop only: a browser started from this one checks again
        ::unsetenv("PEROW_LAUNCHED");
        return;
    }
    const std::string launcher = horeyeus::find_program(horeyeus::platform::executable_dir(), horeyeus::kLauncherNames).string();
    if (launcher.empty() || ::access(launcher.c_str(), X_OK) != 0) return;
    std::vector<char*> args{const_cast<char*>(launcher.c_str()), const_cast<char*>("--")};
    args.insert(args.end(), argv + 1, argv + argc);
    args.push_back(nullptr);
    ::setenv(marker, "1", 1);  // also for a launcher too old to set it
    ::execv(launcher.c_str(), args.data());
    ::unsetenv(marker);  // could not start it: run this browser
#endif
}

} // namespace

// ==================== PROGRAM ENTRY ====================
int main(int argc, char** argv) {
    horeyeus::apply_env_aliases();  // PEROW_* variables, before anything reads the environment
    std::string initial_url;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_help(argv[0]);
            return 0;
        } else if (arg.rfind("--", 0) != 0) {
            initial_url = arg;
        }
    }

    hand_over_to_launcher(argc, argv);

    horeyeus::migrate_legacy_data_dir();  // no-op unless a pre-rename data dir exists and the new one doesn't
#if !defined(_WIN32)
    horeyeus::platform::ensure_private_dir(horeyeus::UserConfig::data_root_dir());  // profile root: owner-only (0700)
#endif
    horeyeus::UserConfig config;
    config.load();
    config.reset_session_privacy_controls();  // only clamps ui_scale now; the privacy switches persist
    sweep_stale_session_dirs();  // browser sessions of earlier runs that were killed or crashed

#if defined(__linux__)
    std::error_code dri_ec;
    bool has_gpu_render_node = std::filesystem::exists("/dev/dri/renderD128", dri_ec) ||
                               std::filesystem::exists("/dev/dri/card0", dri_ec);
    if (!config.hardware_acceleration && (!config.smooth_media_playback || !has_gpu_render_node)) {
        horeyeus::platform::set_env_no_overwrite("WEBKIT_DISABLE_DMABUF_RENDERER", "1");
    }
    // Software AV1 decoding is costly. Without these, WebKit reports AV1 only when a
    // hardware decoder (va*) exists, so sites send VP9 or H.264 instead.
    horeyeus::platform::set_env_no_overwrite("GST_PLUGIN_FEATURE_RANK", "dav1ddec:NONE,avdec_av1:NONE,av1dec:NONE");
#endif

    horeyeus::PrivacyManager privacy;
    if (!privacy.init_directories()) {
        std::cerr << "Error: cannot initialize private session directories.\n";
        return 1;
    }
    g_privacy = &privacy;
    std::atexit(cleanup_on_exit);
#ifdef SIGHUP
    std::signal(SIGHUP, signal_handler);
#endif
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    horeyeus::BookmarkManager bookmarks;
    bookmarks.init();

#if defined(__linux__)
    // On an X11 session GTK would still pick up a stray wayland-0 socket (e.g. a headless
    // compositor) and open its window where nobody can see it.
    if (std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY"))
        horeyeus::platform::set_env_no_overwrite("GDK_BACKEND", "x11");
    gtk_init(&argc, &argv);
#endif

    {
        horeyeus::BrowserApp app(privacy, bookmarks, config);
        app.init_ui(initial_url);
        app.run();
    }  // the web contexts are released here; WebKit's network process may write once more as it ends

    privacy.shutdown_and_delete_cache();
    final_session_sweep(privacy.session_dir());
    g_privacy = nullptr;
    return 0;
}
