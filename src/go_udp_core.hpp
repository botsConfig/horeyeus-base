#pragma once

// goudp:// rules shared by every platform: which helper lines reach the page, what the page may send to
// the helper, and where the helper is installed. No GLib, Cocoa or Win32 here (see go_native_linux.hpp,
// go_udp_process.hpp for the process side).

#include "platform.hpp"

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <system_error>

namespace horeyeus {

// ==================== HELPER LINE FILTER ====================
inline bool is_base64(const std::string& s) {
    for (unsigned char c : s)
        if (!std::isalnum(c) && c != '+' && c != '/' && c != '=') return false;
    return true;
}

// Largest line the helper writes: "APP " + base64 of a 64 MiB app, with room to spare.
inline constexpr size_t kGoUdpMaxLine = 96u * 1024 * 1024;
// What the page may queue for the helper before further lines are dropped.
inline constexpr size_t kGoUdpMaxQueued = 4u * 1024 * 1024;

struct GoUdpLine {
    std::string kind;   // ID, DATA, APP, MSG, DGRAM, STATE or ERR
    std::string value;
    bool fatal = false;  // ERR: the helper is giving up
};

// One helper stdout line (without its "\n") -> what the page gets, or nothing for anything unexpected.
inline std::optional<GoUdpLine> go_udp_filter_line(const std::string& line) {
    const auto space = line.find(' ');
    GoUdpLine out;
    out.kind = line.substr(0, space);
    out.value = space == std::string::npos ? std::string() : line.substr(space + 1);
    if (!out.value.empty() && out.value.back() == '\r') out.value.pop_back();
    if (out.kind == "ID" || out.kind == "DATA" || out.kind == "APP" || out.kind == "MSG" || out.kind == "DGRAM") {
        if (!is_base64(out.value)) return std::nullopt;
        return out;
    }
    if (out.kind == "STATE" || out.kind == "ERR") {
        for (char& c : out.value)
            if (static_cast<unsigned char>(c) < 0x20) c = ' ';
        out.fatal = out.kind == "ERR";
        return out;
    }
    return std::nullopt;
}

// ==================== HELPER COMMAND AND LOCATION ====================
// A page message ("ready", "send <b64>", "save <b64>", "dgram <b64>": call media) -> the helper stdin line,
// "" to drop it.
// "ready" maps to "READY" and never reaches the helper: the caller starts the helper instead.
inline std::string go_udp_command_for(const std::string& message, size_t queued) {
    if (message == "ready") return "READY";
    std::string command, payload;
    if (message.rfind("send ", 0) == 0) { command = "MSG"; payload = message.substr(5); }
    else if (message.rfind("save ", 0) == 0) { command = "SAVE"; payload = message.substr(5); }
    else if (message.rfind("dgram ", 0) == 0) { command = "DGRAM"; payload = message.substr(6); }
    else return {};
    // base64 of 1 MiB, of a 1150-byte datagram, of 64 KiB
    const size_t limit = command == "SAVE" ? 1400000 : command == "DGRAM" ? 1536 : 87400;
    if (payload.empty() || payload.size() > limit || !is_base64(payload) || queued > kGoUdpMaxQueued) return {};
    return command + " " + payload + "\n";
}

inline const char* go_udp_helper_name() {
#if defined(_WIN32)
    return "horeyeus-udp.exe";
#else
    return "horeyeus-udp";
#endif
}

// Looks next to the browser binary, in its build/ and in ../share/perow/ (older installs: horeyeus-base). "" if missing.
inline std::string find_go_file(const char* name) {
    const std::filesystem::path dir = platform::executable_dir();
    for (const auto& path : {dir / name, dir / "build" / name, dir / ".." / "share" / "perow" / name,
                             dir / ".." / "share" / "horeyeus-base" / name}) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec)) return path.string();
    }
    return {};
}

// JavaScript string literal body for a helper value (single-quoted, control characters blanked).
inline std::string go_udp_js_escape(const std::string& value) {
    std::string text;
    text.reserve(value.size());
    for (unsigned char c : value) {
        if (c == '\\' || c == '\'') text += '\\';
        text += c < 0x20 ? ' ' : static_cast<char>(c);
    }
    return text;
}

// ==================== LOCAL CHAT SERVER ====================
// "Run a server on this PC": a bundled chatd that registers with the PEROW relay (reachable from
// anywhere, no port forwarding; the LAN address while no relay is published) and stops when its
// stdin closes, so it never outlives the browser.
inline const char* chatd_name() {
#if defined(_WIN32)
    return "chatd.exe";
#else
    return "chatd";
#endif
}

inline std::vector<std::string> local_chatd_argv(const std::string& chatd, const std::string& app, const std::string& dir) {
    return {chatd, "-relay", "auto", "-exit-on-stdin-eof", "-listen", ":46433", "-app", app, "-data", dir};
}

// The address chatd prints when it is up, "" for any other line.
inline std::string local_chatd_url(const std::string& line) {
    std::string l = line;
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    return l.rfind("goudp://", 0) == 0 && l.size() <= 512 ? l : std::string();
}

} // namespace horeyeus
