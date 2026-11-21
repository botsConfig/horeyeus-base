#include "bookmarks.hpp"
#include "browser_ui.hpp"
#include "config.hpp"
#include "platform.hpp"
#include "privacy_manager.hpp"
#if defined(__linux__)
  #include "gtk_webkit_abi.hpp"
#endif

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

prowseir::PrivacyManager* g_privacy = nullptr;

void cleanup_on_exit() {
    if (g_privacy) g_privacy->shutdown_and_delete_cache();
}

void signal_handler(int sig) {
    if (g_privacy) g_privacy->shutdown_and_delete_cache();
    std::_Exit(128 + sig);
}

void print_help(const char* prog) {
    std::cout
        << "PROWSEIR BASE — Free Lightweight High-Contrast No-AI C++ Browser (by roman a. s. arco)\n"
        << "Copyright (c) 2026 Roman A. S. Arco. All Rights Reserved (Freeware License — see LICENSE file).\n"
        << "Platform: " << prowseir::platform::os_name() << "\n\n"
        << "Usage:\n"
        << "  " << prog << " [URL]\n"
        << "  " << prog << " --help    Show this help message\n\n"
        << "Interactive Shortcuts & Bottom Command Prompt (':'):\n"
        << "  :s       Save browsing data (cookies, trackers, tabs) to isolated profile\n"
        << "  :rt      Remove trackers only (keep normal cookies) + enable 3rd-party blocking\n"
        << "  :rc      Remove all cookies\n"
        << "  :c       Purge cache immediately (cache ALWAYS auto-deletes on close)\n"
        << "  :theme   Cycle or set theme (obsidian / oled / light / cyberpunk / solarized / emerald / crimson)\n"
        << "  :engine  Set search engine (ddg / wikipedia / scholar / brave / startpage)\n"
        << "  :b       Bookmark / unbookmark current page (Ctrl+D)\n"
        << "  :bms     Open bookmarks page\n"
        << "  :find    Find text on page (Ctrl+F)\n"
        << "  :zoom    Set page zoom percentage (Ctrl++ / Ctrl+- / Ctrl+0)\n"
        << "  :q       Quit (auto-deletes all cache)\n\n"
        << "Shortcuts:\n"
        << "  Ctrl+T New tab | Ctrl+W Close tab | Ctrl+Shift+T Reopen closed tab | Ctrl+Tab Next tab\n"
        << "  Ctrl+L Focus URL bar | Ctrl+F Find in page | Ctrl+D Bookmark | Alt+Left/Right History\n";
}

} // namespace

int main(int argc, char** argv) {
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

    prowseir::UserConfig config;
    config.load();

#if defined(__linux__)
    prowseir::platform::set_env_no_overwrite("WEBKIT_DISABLE_DMABUF_RENDERER", "1");
#endif

    prowseir::PrivacyManager privacy;
    privacy.init_directories();
    g_privacy = &privacy;
    std::atexit(cleanup_on_exit);
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    prowseir::BookmarkManager bookmarks;
    bookmarks.init();

#if defined(__linux__)
    gtk_init(&argc, &argv);
#endif

    prowseir::BrowserApp app(privacy, bookmarks, config);
    app.init_ui(initial_url);
    app.run();

    privacy.shutdown_and_delete_cache();
    g_privacy = nullptr;
    return 0;
}
