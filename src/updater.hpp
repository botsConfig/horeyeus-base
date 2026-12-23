#pragma once
// Auto-updater: release manifest parsing, SHA-256 and version checks, download and apply of update packages.

#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// ==================== PLATFORM INCLUDES ====================
#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <sys/wait.h>
  #include <unistd.h>
#endif

namespace horeyeus::updater {

// ==================== VERSION AND LAUNCH MARKER ====================
constexpr const char* kHorEyeUsVersion = "2.6.1";
// Set for the browser the launcher starts, so that the browser does not hand back to the launcher.
constexpr const char* kLaunchedMarker = "HOREYEUS_LAUNCHED";

// ==================== PLATFORM KEY AND STRING HELPERS ====================
inline std::string current_platform_key() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
  #if defined(__aarch64__) || defined(__arm64__)
    return "macos_arm64";
  #else
    return "macos_x64";
  #endif
#else
    return "linux";
#endif
}

inline std::string trim_copy(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    size_t j = s.size();
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    return s.substr(i, j - i);
}

inline std::string to_lower_copy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ==================== SHA-256 ====================
class Sha256 {
public:
    Sha256() { reset(); }

    void reset() {
        state_ = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                  0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        bitlen_ = 0;
        buflen_ = 0;
    }

    void update(const uint8_t* data, size_t len) {
        for (size_t i = 0; i < len; ++i) {
            buf_[buflen_++] = data[i];
            if (buflen_ == 64) {
                transform(buf_.data());
                bitlen_ += 512;
                buflen_ = 0;
            }
        }
    }

    std::string digest_hex() {
        uint64_t i = buflen_;
        if (buflen_ < 56) {
            buf_[i++] = 0x80;
            while (i < 56) buf_[i++] = 0x00;
        } else {
            buf_[i++] = 0x80;
            while (i < 64) buf_[i++] = 0x00;
            transform(buf_.data());
            std::memset(buf_.data(), 0, 56);
        }
        bitlen_ += static_cast<uint64_t>(buflen_) * 8u;
        for (int k = 0; k < 8; ++k) {
            buf_[63 - k] = static_cast<uint8_t>((bitlen_ >> (k * 8)) & 0xffu);
        }
        transform(buf_.data());

        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (uint32_t w : state_) {
            for (int shift = 28; shift >= 0; shift -= 4) {
                out.push_back(kHex[(w >> shift) & 0x0fu]);
            }
        }
        return out;
    }

private:
    static inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

    void transform(const uint8_t block[64]) {
        static constexpr std::array<uint32_t, 64> K = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };
        std::array<uint32_t, 64> m{};
        for (int i = 0; i < 16; ++i) {
            m[static_cast<size_t>(i)] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                                        (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                                        (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                                        (static_cast<uint32_t>(block[i * 4 + 3]));
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(m[static_cast<size_t>(i - 15)], 7) ^ rotr(m[static_cast<size_t>(i - 15)], 18) ^ (m[static_cast<size_t>(i - 15)] >> 3);
            uint32_t s1 = rotr(m[static_cast<size_t>(i - 2)], 17) ^ rotr(m[static_cast<size_t>(i - 2)], 19) ^ (m[static_cast<size_t>(i - 2)] >> 10);
            m[static_cast<size_t>(i)] = m[static_cast<size_t>(i - 16)] + s0 + m[static_cast<size_t>(i - 7)] + s1;
        }
        uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = h + S1 + ch + K[static_cast<size_t>(i)] + m[static_cast<size_t>(i)];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    std::array<uint32_t, 8> state_{};
    std::array<uint8_t, 64> buf_{};
    uint64_t bitlen_ = 0;
    size_t buflen_ = 0;
};

inline std::string sha256_bytes(const void* data, size_t len) {
    Sha256 ctx;
    if (data && len > 0) ctx.update(static_cast<const uint8_t*>(data), len);
    return ctx.digest_hex();
}

inline std::string sha256_string(const std::string& s) {
    return sha256_bytes(s.data(), s.size());
}

inline std::string sha256_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    Sha256 ctx;
    std::array<uint8_t, 65536> buf{};
    while (in) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        std::streamsize n = in.gcount();
        if (n > 0) ctx.update(buf.data(), static_cast<size_t>(n));
    }
    return ctx.digest_hex();
}

// ==================== SEMANTIC VERSIONS ====================
struct Semver {
    int major = 0;
    int minor = 0;
    int patch = 0;
    std::string pre;
};

inline Semver parse_semver(std::string s) {
    s = trim_copy(s);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(s.begin());
    Semver out;
    size_t dash = s.find('-');
    if (dash != std::string::npos) {
        out.pre = s.substr(dash + 1);
        s = s.substr(0, dash);
    }
    size_t p1 = s.find('.');
    if (p1 == std::string::npos) {
        try { out.major = std::stoi(s); } catch (...) {}
        return out;
    }
    size_t p2 = s.find('.', p1 + 1);
    try { out.major = std::stoi(s.substr(0, p1)); } catch (...) {}
    if (p2 == std::string::npos) {
        try { out.minor = std::stoi(s.substr(p1 + 1)); } catch (...) {}
        return out;
    }
    try { out.minor = std::stoi(s.substr(p1 + 1, p2 - p1 - 1)); } catch (...) {}
    try { out.patch = std::stoi(s.substr(p2 + 1)); } catch (...) {}
    return out;
}

inline int compare_semver(const std::string& a, const std::string& b) {
    const Semver sa = parse_semver(a);
    const Semver sb = parse_semver(b);
    if (sa.major != sb.major) return (sa.major < sb.major) ? -1 : 1;
    if (sa.minor != sb.minor) return (sa.minor < sb.minor) ? -1 : 1;
    if (sa.patch != sb.patch) return (sa.patch < sb.patch) ? -1 : 1;
    if (sa.pre.empty() && !sb.pre.empty()) return 1;
    if (!sa.pre.empty() && sb.pre.empty()) return -1;
    if (sa.pre != sb.pre) return (sa.pre < sb.pre) ? -1 : 1;
    return 0;
}

// ==================== URL SAFETY AND JSON SCANNING ====================
inline bool is_safe_update_url(const std::string& url) {
    if (url.empty() || url.size() > 2048) return false;
    for (unsigned char c : url) {
        if (c <= 0x20 || c >= 0x7f || c == '"' || c == '\'' || c == '\\' || c == ';' || c == '`') return false;
    }
    if (url.rfind("https://", 0) == 0) return true;
    if (url.rfind("http://127.0.0.1", 0) == 0 || url.rfind("http://localhost", 0) == 0) return true;
    return false;
}

namespace detail {

inline std::string find_json_object_for_key(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = json.find(pat, pos)) != std::string::npos) {
        size_t i = pos + pat.size();
        while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
        if (i < json.size() && json[i] == ':') {
            ++i;
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            if (i < json.size() && json[i] == '{') {
                size_t start = i;
                int depth = 0;
                bool in_str = false;
                while (i < json.size()) {
                    char c = json[i++];
                    if (in_str) {
                        if (c == '\\' && i < json.size()) ++i;
                        else if (c == '"') in_str = false;
                    } else {
                        if (c == '"') in_str = true;
                        else if (c == '{') ++depth;
                        else if (c == '}') {
                            --depth;
                            if (depth == 0) return json.substr(start, i - start);
                        }
                    }
                }
            }
        }
        pos += pat.size();
    }
    return {};
}

inline std::string find_json_string_for_key(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = json.find(pat, pos)) != std::string::npos) {
        size_t i = pos + pat.size();
        while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
        if (i < json.size() && json[i] == ':') {
            ++i;
            while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
            if (i < json.size() && json[i] == '"') {
                ++i;
                std::string val;
                while (i < json.size()) {
                    char c = json[i++];
                    if (c == '\\' && i < json.size()) {
                        char esc = json[i++];
                        if (esc == 'n') val.push_back('\n');
                        else if (esc == 't') val.push_back('\t');
                        else val.push_back(esc);
                    } else if (c == '"') {
                        return val;
                    } else {
                        val.push_back(c);
                    }
                }
            }
        }
        pos += pat.size();
    }
    return {};
}

// ==================== CHILD PROCESS RUNNER ====================
inline bool run_argv(const std::vector<std::string>& args, std::string* captured_out = nullptr, int* exit_code = nullptr) {
    if (args.empty()) return false;
#if defined(_WIN32)
    std::string cmdline;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdline += ' ';
        cmdline += '"';
        for (char c : args[i]) {
            if (c == '"') cmdline += '\\';
            cmdline += c;
        }
        cmdline += '"';
    }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (captured_out && CreatePipe(&rd, &wr, &sa, 0)) {
        SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = wr;
        si.hStdError = wr;
    }
    std::vector<char> mutable_cmd(cmdline.begin(), cmdline.end());
    mutable_cmd.push_back('\0');
    BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, captured_out ? TRUE : FALSE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (wr) CloseHandle(wr);
    if (!ok) {
        if (rd) CloseHandle(rd);
        return false;
    }
    if (captured_out && rd) {
        char buf[1024];
        DWORD n = 0;
        while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0) {
            captured_out->append(buf, n);
            if (captured_out->size() > 2 * 1024 * 1024) break;
        }
        CloseHandle(rd);
    }
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exit_code) *exit_code = static_cast<int>(code);
    return code == 0;
#else
    int pipefd[2]{-1, -1};
    if (captured_out && ::pipe(pipefd) != 0) return false;
    pid_t pid = ::fork();
    if (pid == 0) {
        if (captured_out) {
            ::close(pipefd[0]);
            ::dup2(pipefd[1], STDOUT_FILENO);
            ::close(pipefd[1]);
        }
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));
        argv.push_back(nullptr);
        ::execvp(args[0].c_str(), argv.data());
        ::_exit(127);
    }
    if (pid < 0) {
        if (captured_out) { ::close(pipefd[0]); ::close(pipefd[1]); }
        return false;
    }
    if (captured_out) {
        ::close(pipefd[1]);
        char buf[2048];
        ssize_t n = 0;
        while ((n = ::read(pipefd[0], buf, sizeof(buf))) > 0) {
            captured_out->append(buf, static_cast<size_t>(n));
            if (captured_out->size() > 2 * 1024 * 1024) break;
        }
        ::close(pipefd[0]);
    }
    int status = 0;
    if (::waitpid(pid, &status, 0) < 0) return false;
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (exit_code) *exit_code = code;
    return code == 0;
#endif
}

} // namespace detail

// ==================== RELEASE MANIFEST ====================
struct ReleaseManifest {
    std::string version;
    std::string url;
    std::string sha256;
    std::string file;
    bool valid() const { return !version.empty() && !url.empty(); }
};

inline ReleaseManifest parse_release_manifest(const std::string& json, const std::string& platform_key = current_platform_key()) {
    ReleaseManifest res;
    std::string scope = detail::find_json_object_for_key(json, "downloads");
    if (scope.empty()) {
        std::string eds = detail::find_json_object_for_key(json, "editions");
        std::string base = detail::find_json_object_for_key(eds, "base");
        scope = detail::find_json_object_for_key(base, "downloads");
    }
    std::string plat = detail::find_json_object_for_key(scope, platform_key);
    res.version = detail::find_json_string_for_key(plat, "version");
    if (res.version.empty()) {
        std::string eds = detail::find_json_object_for_key(json, "editions");
        std::string base = detail::find_json_object_for_key(eds, "base");
        res.version = detail::find_json_string_for_key(base, "version");
    }
    if (res.version.empty()) res.version = detail::find_json_string_for_key(json, "version");
    res.url = detail::find_json_string_for_key(plat, "url");
    res.sha256 = to_lower_copy(detail::find_json_string_for_key(plat, "sha256"));
    res.file = detail::find_json_string_for_key(plat, "file");
    return res;
}

// ==================== INSTALLED VERSION STATE ====================
inline std::filesystem::path installed_version_path(const std::string& data_dir) {
    return std::filesystem::path(data_dir) / "installed_version.ini";
}

inline std::string read_installed_version(const std::string& data_dir) {
    std::ifstream in(installed_version_path(data_dir));
    if (!in) return kHorEyeUsVersion;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("version=", 0) == 0) {
            std::string v = trim_copy(line.substr(8));
            if (!v.empty()) {
                return (compare_semver(v, kHorEyeUsVersion) >= 0) ? v : std::string(kHorEyeUsVersion);
            }
        }
    }
    return kHorEyeUsVersion;
}

inline std::string read_installed_sha256(const std::string& data_dir) {
    std::ifstream in(installed_version_path(data_dir));
    if (!in) return {};
    std::string line, ver, sha;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("version=", 0) == 0) ver = trim_copy(line.substr(8));
        else if (line.rfind("sha256=", 0) == 0) sha = to_lower_copy(trim_copy(line.substr(7)));
    }
    if (ver.empty() || compare_semver(ver, kHorEyeUsVersion) < 0) return {};
    return sha;
}

inline bool should_apply_update(const ReleaseManifest& manifest,
                                const std::string& installed_ver,
                                const std::string& installed_sha = {}) {
    if (!manifest.valid()) return false;
    const int cmp = compare_semver(manifest.version, installed_ver);
    if (cmp > 0) return true;
    if (cmp == 0 && !installed_sha.empty() && !manifest.sha256.empty() &&
        to_lower_copy(installed_sha) != to_lower_copy(manifest.sha256)) {
        return true;
    }
    return false;
}

inline bool write_installed_version(const std::string& data_dir, const std::string& version, const std::string& sha256) {
    std::error_code ec;
    const auto p = installed_version_path(data_dir);
    std::filesystem::create_directories(p.parent_path(), ec);
    const auto tmp = std::filesystem::path(p.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << "version=" << version << "\nsha256=" << sha256 << "\n";
    }
    platform::atomic_replace_file(tmp, p, ec);
    return !ec;
}

// ==================== NETWORK FETCH AND DOWNLOAD ====================
inline bool fetch_url_text(const std::string& url, std::string& out_body, std::string& err_out) {
    if (!is_safe_update_url(url)) {
        err_out = "Unsafe update manifest URL";
        return false;
    }
    std::string curl_bin =
#if defined(_WIN32)
        "curl.exe";
#else
        "curl";
#endif
    int code = 1;
    out_body.clear();
    bool ok = detail::run_argv({curl_bin, "--silent", "--show-error", "--fail", "--location",
                                "--connect-timeout", "3", "--max-time", "5", url},
                               &out_body, &code);
    if (!ok) {
        err_out = "Manifest request failed (exit " + std::to_string(code) + ")";
        return false;
    }
    return true;
}

// POSTs a small JSON body (no shell: argv runner + curl). proxy_uri is optional (e.g. socks5h://...
// so a request follows whole-browser Tor). err_out gets a short human-readable reason on failure.
inline bool post_json(const std::string& url, const std::string& json, std::string& err_out,
                      const std::string& proxy_uri = std::string()) {
    if (!is_safe_update_url(url)) {
        err_out = "unsafe address";
        return false;
    }
    if (json.empty() || json.size() > 8192) {
        err_out = "invalid request";
        return false;
    }
    std::string curl_bin =
#if defined(_WIN32)
        "curl.exe";
#else
        "curl";
#endif
    std::vector<std::string> args = {curl_bin, "--silent", "--show-error", "--fail", "--max-time", "10",
                                     "-H", "Content-Type: application/json", "--data-raw", json};
    if (!proxy_uri.empty()) {
        if (proxy_uri.size() > 200 ||
            (proxy_uri.rfind("socks5h://127.0.0.1:", 0) != 0 && proxy_uri.rfind("socks5://127.0.0.1:", 0) != 0)) {
            err_out = "invalid proxy";
            return false;
        }
        args.push_back("--proxy");
        args.push_back(proxy_uri);
    }
    args.push_back(url);
    int code = -1;
    std::string sink;
    if (detail::run_argv(args, &sink, &code)) return true;
    switch (code) {
        case -1: case 127: err_out = "curl is not available"; break;
        case 5: case 6: err_out = "could not resolve the server (offline?)"; break;
        case 7: err_out = "could not connect to the server"; break;
        case 22: err_out = "the server refused the request"; break;
        case 28: err_out = "the request timed out"; break;
        case 35: case 51: case 58: case 60: err_out = "secure connection failed"; break;
        case 97: err_out = "the Tor proxy refused the request"; break;
        default: err_out = "request failed (curl exit " + std::to_string(code) + ")"; break;
    }
    return false;
}

inline bool download_url_to_file(const std::string& url, const std::filesystem::path& dest, std::string& err_out,
                                 const char* max_seconds = "120") {
    if (!is_safe_update_url(url)) {
        err_out = "Unsafe package download URL";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(dest.parent_path(), ec);
    std::string curl_bin =
#if defined(_WIN32)
        "curl.exe";
#else
        "curl";
#endif
    int code = 1;
    std::string sink;
    bool ok = detail::run_argv({curl_bin, "--silent", "--show-error", "--fail", "--location",
                                "--connect-timeout", "6", "--max-time", max_seconds,
                                "--output", dest.string(), url},
                               &sink, &code);
    if (!ok) {
        std::filesystem::remove(dest, ec);
        err_out = "Package download failed (exit " + std::to_string(code) + ")";
        return false;
    }
    return true;
}

// ==================== APPLY UPDATE PACKAGE ====================
inline bool apply_update_package(const std::filesystem::path& package_path,
                                 const ReleaseManifest& manifest,
                                 const std::filesystem::path& /*launcher_dir*/,
                                 const std::string& data_dir,
                                 std::string& err_out) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(package_path, ec)) {
        err_out = "Downloaded package missing";
        return false;
    }
    const std::string actual_sha = sha256_file(package_path);
    if (actual_sha.empty()) {
        err_out = "Could not hash package";
        return false;
    }
    if (!manifest.sha256.empty() && actual_sha != to_lower_copy(manifest.sha256)) {
        std::filesystem::remove(package_path, ec);
        err_out = "SHA-256 checksum mismatch (aborting update)";
        return false;
    }

#if defined(_WIN32)
    std::string ext = to_lower_copy(package_path.extension().string());
    if (ext == ".exe") {
        int code = 1;
        bool ok = detail::run_argv({package_path.string(), "/VERYSILENT", "/NORESTART", "/CLOSEAPPLICATIONS"}, nullptr, &code);
        if (!ok) {
            err_out = "Installer exited with code " + std::to_string(code);
            return false;
        }
        write_installed_version(data_dir, manifest.version, actual_sha);
        return true;
    }
#elif defined(__APPLE__)
    std::string ext = to_lower_copy(package_path.extension().string());
    if (ext == ".pkg") {
        int code = 1;
        detail::run_argv({"/usr/bin/open", package_path.string()}, nullptr, &code);
        err_out = "Opened macOS installer package";
        return code == 0;
    }
#endif

    // Extract .tar.gz into user-writable staging and swap atomically into <data_dir>/app/
    const std::filesystem::path app_dir = std::filesystem::path(data_dir) / "app";
    const std::filesystem::path stage = std::filesystem::path(data_dir) / "app.staging";
    const std::filesystem::path backup = std::filesystem::path(data_dir) / "app.backup";
    std::filesystem::remove_all(stage, ec);
    std::filesystem::remove_all(backup, ec);
    std::filesystem::create_directories(stage, ec);

    int code = 1;
    if (!detail::run_argv({"tar", "-xzf", package_path.string(), "-C", stage.string()}, nullptr, &code)) {
        std::filesystem::remove_all(stage, ec);
        err_out = "Failed to extract update archive (tar exit " + std::to_string(code) + ")";
        return false;
    }

    // Locate extracted payload root (either stage directly or single inner directory)
    std::filesystem::path payload_root = stage;
    const std::string bin_name =
#if defined(_WIN32)
        "horeyeus-base.exe";
#else
        "horeyeus-base";
#endif
    if (!std::filesystem::is_regular_file(payload_root / bin_name, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(stage, ec)) {
            if (entry.is_directory(ec) && std::filesystem::is_regular_file(entry.path() / bin_name, ec)) {
                payload_root = entry.path();
                break;
            }
        }
    }
    if (!std::filesystem::is_regular_file(payload_root / bin_name, ec)) {
        std::filesystem::remove_all(stage, ec);
        err_out = "Extracted package missing " + bin_name;
        return false;
    }

#if !defined(_WIN32)
    auto set_exec_perms = [&](const std::filesystem::path& p) {
        std::filesystem::permissions(p,
                                     std::filesystem::perms::owner_all |
                                     std::filesystem::perms::group_read | std::filesystem::perms::group_exec |
                                     std::filesystem::perms::others_read | std::filesystem::perms::others_exec,
                                     std::filesystem::perm_options::replace, ec);
    };
    set_exec_perms(payload_root / bin_name);
    if (std::filesystem::is_regular_file(payload_root / "horeyeus-launcher", ec)) {
        set_exec_perms(payload_root / "horeyeus-launcher");
    }
#endif

    if (std::filesystem::exists(app_dir, ec)) {
        std::filesystem::rename(app_dir, backup, ec);
    }
    std::filesystem::rename(payload_root, app_dir, ec);
    if (ec) {
        if (std::filesystem::exists(backup)) std::filesystem::rename(backup, app_dir, ec);
        std::filesystem::remove_all(stage, ec);
        err_out = "Failed activating staged update";
        return false;
    }
    std::filesystem::remove_all(stage, ec);
    std::filesystem::remove_all(backup, ec);
    return write_installed_version(data_dir, manifest.version, actual_sha);
}

// ==================== BROWSER BINARY RESOLUTION ====================
inline std::filesystem::path resolve_browser_binary(const std::filesystem::path& launcher_dir,
                                                    const std::string& data_dir) {
    std::error_code ec;
    const std::string bin_name =
#if defined(_WIN32)
        "horeyeus-base.exe";
#else
        "horeyeus-base";
#endif
    const std::filesystem::path updated = std::filesystem::path(data_dir) / "app" / bin_name;
    // The version on record, not read_installed_version(): that one never goes below this binary's own,
    // which would start a stale download in app/ instead of a newer installed browser.
    std::ifstream in(installed_version_path(data_dir));
    std::string line, recorded;
    while (std::getline(in, line))
        if (line.rfind("version=", 0) == 0) recorded = trim_copy(line.substr(8));
    if (!recorded.empty() && compare_semver(recorded, kHorEyeUsVersion) >= 0 && std::filesystem::is_regular_file(updated, ec)) {
        return updated;
    }
    return launcher_dir / bin_name;
}

} // namespace horeyeus::updater
