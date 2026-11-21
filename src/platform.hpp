#pragma once

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <process.h>
  #include <windows.h>
#elif defined(__APPLE__)
  #include <mach-o/dyld.h>
  #include <unistd.h>
#else
  #include <unistd.h>
#endif

namespace prowseir::platform {

inline long long current_pid() {
#if defined(_WIN32)
    return static_cast<long long>(_getpid());
#else
    return static_cast<long long>(getpid());
#endif
}

inline std::filesystem::path temp_root_dir() {
    std::error_code ec;
    auto p = std::filesystem::temp_directory_path(ec);
    if (!ec && !p.empty()) return p;
#if defined(_WIN32)
    const char* t = std::getenv("TEMP");
    if (t && *t) return std::filesystem::path(t);
    return std::filesystem::path("C:\\Temp");
#else
    return std::filesystem::path("/tmp");
#endif
}

inline std::string user_data_dir(const std::string& app_name) {
#if defined(_WIN32)
    const char* local_app = std::getenv("LOCALAPPDATA");
    if (local_app && *local_app) {
        return (std::filesystem::path(local_app) / app_name).string();
    }
    const char* profile = std::getenv("USERPROFILE");
    if (profile && *profile) {
        return (std::filesystem::path(profile) / ("." + app_name)).string();
    }
    return (temp_root_dir() / (app_name + "-data")).string();
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return (std::filesystem::path(home) / "Library" / "Application Support" / app_name).string();
    }
    return (temp_root_dir() / (app_name + "-data")).string();
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && *xdg) {
        return (std::filesystem::path(xdg) / app_name).string();
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return (std::filesystem::path(home) / ".local" / "share" / app_name).string();
    }
    return (temp_root_dir() / (app_name + "-data")).string();
#endif
}

inline std::filesystem::path executable_dir() {
#if defined(_WIN32)
    char buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameA(nullptr, buf, static_cast<DWORD>(sizeof(buf)));
    if (n > 0 && n < sizeof(buf)) {
        return std::filesystem::path(buf).parent_path();
    }
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t sz = static_cast<uint32_t>(sizeof(buf));
    if (_NSGetExecutablePath(buf, &sz) == 0) {
        std::error_code ec;
        auto canon = std::filesystem::weakly_canonical(buf, ec);
        return (!ec ? canon : std::filesystem::path(buf)).parent_path();
    }
#else
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        return std::filesystem::path(buf).parent_path();
    }
#endif
    std::error_code ec;
    return std::filesystem::current_path(ec);
}

inline void local_time_safe(std::time_t t, std::tm& out) {
#if defined(_WIN32)
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
}

inline void set_env_no_overwrite(const char* name, const char* value) {
#if defined(_WIN32)
    if (!std::getenv(name)) {
        _putenv_s(name, value);
    }
#else
    setenv(name, value, 0);
#endif
}

inline const char* os_name() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Linux";
#endif
}

} // namespace prowseir::platform
