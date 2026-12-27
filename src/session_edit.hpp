// What the page "Saved sessions" shows about one session and the two changes made there: renaming it and taking one
// tab out of it. Pure C++, header-only, no GTK; the files are those of sessions_store.hpp. Every change reads the
// file again right before it writes, because each window is its own process.
#pragma once

#include "passkeys.hpp"  // Json, json_parse
#include "sessions_store.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace horeyeus::session_edit {

inline constexpr size_t kMaxMessageBytes = 8192;

// ==================== ADDRESSES ====================
namespace detail {

inline std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Where the host part of an address starts and ends; false for an address without one (javascript:, data:, text).
inline bool authority(const std::string& url, size_t& begin, size_t& end) {
    const size_t colon = url.find(':');
    if (colon == std::string::npos || colon == 0) return false;
    const std::string scheme = lower_ascii(url.substr(0, colon));
    const bool web = scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss" || scheme == "ftp";
    size_t b = colon + 1;
    if (web) {  // browsers accept any number of slashes and backslashes here
        while (b < url.size() && (url[b] == '/' || url[b] == '\\')) ++b;
    } else if (url.compare(b, 2, "//") == 0) {
        b += 2;
    } else {
        return false;
    }
    const size_t e = url.find_first_of(web ? "/\\?#" : "/?#", b);
    begin = b;
    end = e == std::string::npos ? url.size() : e;
    return true;
}

inline bool starts_with_scheme(const std::string& url, const char* scheme) {
    const std::string p(scheme);
    return url.size() >= p.size() && lower_ascii(url.substr(0, p.size())) == p;
}

inline bool is_web(const std::string& url) { return starts_with_scheme(url, "http://") || starts_with_scheme(url, "https://"); }

}  // namespace detail

// The address without user name and password. This is only for showing; the saved file keeps what it has.
inline std::string visible_url(const std::string& url) {
    size_t b = 0, e = 0;
    if (!detail::authority(url, b, e) || e <= b) return url;
    const size_t at = url.rfind('@', e - 1);
    if (at == std::string::npos || at < b) return url;
    return url.substr(0, b) + url.substr(at + 1);
}

// True for web and PEROW addresses: only those become links.
inline bool linkable(const std::string& url) { return detail::is_web(url) || detail::starts_with_scheme(url, "perow://"); }

// The site of an address: the host name without "www.", "PEROW pages" for internal pages, "" for anything else.
inline std::string site_of(const std::string& url) {
    if (detail::starts_with_scheme(url, "perow://")) return "PEROW pages";
    size_t b = 0, e = 0;
    if (!detail::is_web(url) || !detail::authority(url, b, e)) return "";
    std::string host = url.substr(b, e - b);
    const size_t at = host.rfind('@');
    if (at != std::string::npos) host.erase(0, at + 1);
    if (!host.empty() && host[0] == '[') {  // [::1]:8080
        const size_t close = host.find(']');
        if (close != std::string::npos) host.erase(close + 1);
    } else {
        const size_t colon = host.find(':');
        if (colon != std::string::npos) host.erase(colon);
    }
    host = detail::lower_ascii(host);
    if (host.size() > 4 && host.compare(0, 4, "www.") == 0) host.erase(0, 4);
    return host;
}

// The title to show, or "" when the tab has none of its own (no title, or the address as title).
inline std::string visible_title(const SessionTab& t) {
    const std::string shown = visible_url(t.url);
    if (t.title.empty() || t.title == t.url || t.title == shown) return "";
    std::string title = visible_url(t.title);
    size_t b = 0, e = 0;  // a user name and password quoted inside the title
    if (detail::authority(t.url, b, e)) {
        const size_t at = t.url.substr(b, e - b).rfind('@');
        if (at != std::string::npos && at > 0) {
            const std::string secret = t.url.substr(b, at + 1);
            for (size_t p = title.find(secret); p != std::string::npos; p = title.find(secret)) title.erase(p, secret.size());
        }
    }
    return title;
}

// ==================== TEXTS ====================
// The first three sites of a session, each named once: "a.example, b.example, c.example and 5 more" (further sites).
inline std::string summary(const std::vector<SessionTab>& tabs) {
    std::vector<std::string> sites;
    for (const SessionTab& t : tabs) {
        const std::string s = site_of(t.url);
        if (!s.empty() && std::find(sites.begin(), sites.end(), s) == sites.end()) sites.push_back(s);
    }
    std::string out;
    for (size_t i = 0; i < sites.size() && i < 3; ++i) out += (i ? ", " : "") + sites[i];
    if (sites.size() > 3) out += " and " + std::to_string(sites.size() - 3) + " more";
    return out;
}

inline std::string count_text(size_t tabs) { return std::to_string(tabs) + (tabs == 1 ? " tab" : " tabs"); }

// The question before a session is overwritten; 0 tabs stands for a session that cannot be read.
inline std::string replace_question(const std::string& name, size_t tabs) {
    const std::string what = tabs == 0 ? name : "the " + count_text(tabs) + " in " + name;
    return "Replace " + what + " with the tabs of this window?";
}

// Seconds since the file was written (both times from the file clock), -1 when it cannot be told.
inline long long age_seconds(const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::file_time_type written = fs::last_write_time(path, ec);
    if (ec) return -1;
    const long long s = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - written).count();
    return s < 0 ? 0 : s;
}

inline std::filesystem::path file_of(const std::string& dir, const std::string& name) {
    return sessions_store_detail::session_path(dir, sanitize_session_name(name));
}

// True when a session with this name is stored now, whatever list a page still shows: another window may have saved it.
inline bool stored(const std::string& dir, const std::string& name) {
    std::error_code ec;
    return !dir.empty() && !sanitize_session_name(name).empty() && std::filesystem::exists(file_of(dir, name), ec);
}

// ==================== RENAME ====================
// Lower case for comparing names: ASCII, Latin, Greek and Cyrillic letters (two-byte UTF-8).
inline std::string fold_name(const std::string& name) {
    std::string out = detail::lower_ascii(name);
    for (size_t i = 0; i + 1 < out.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(out[i]), b = static_cast<unsigned char>(out[i + 1]);
        if ((a & 0xE0) != 0xC0 || (b & 0xC0) != 0x80) continue;
        unsigned cp = static_cast<unsigned>((a & 0x1F) << 6) | (b & 0x3F);
        const bool even_pair = (cp >= 0x100 && cp <= 0x137) || (cp >= 0x14A && cp <= 0x177);
        const bool odd_pair = (cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E);
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) || (cp >= 0x410 && cp <= 0x42F))
            cp += 32;
        else if (cp >= 0x400 && cp <= 0x40F) cp += 80;
        else if (cp == 0x178) cp = 0xFF;
        else if ((even_pair && cp % 2 == 0) || (odd_pair && cp % 2 == 1)) cp += 1;
        out[i] = static_cast<char>(0xC0 | (cp >> 6));
        out[i + 1] = static_cast<char>(0x80 | (cp & 0x3F));
        ++i;
    }
    return out;
}

enum class Rename { Renamed, Unchanged, NoName, Taken, Missing, Failed };

// Gives the session `from` the name `to`. Another session's file is never replaced, and a name that differs from another
// session's only in letter case is refused. The file keeps its time, so the session keeps its place in the list.
inline Rename rename(const std::string& dir, const std::string& from, const std::string& to) {
    namespace fs = std::filesystem;
    const std::string old_name = sanitize_session_name(from), new_name = sanitize_session_name(to);
    if (new_name.empty()) return Rename::NoName;
    std::error_code ec;
    if (dir.empty() || old_name.empty() || !fs::is_regular_file(file_of(dir, old_name), ec)) return Rename::Missing;
    if (old_name == new_name) return Rename::Unchanged;
    const std::string folded = fold_name(new_name);
    for (const std::string& other : list_sessions(dir))
        if (other != old_name && fold_name(other) == folded) return Rename::Taken;
    const fs::path source = file_of(dir, old_name), target = file_of(dir, new_name);
    if (fs::exists(target, ec)) {
        // The same file under both names: only the letter case changes, on a file system that ignores it.
        if (!fs::equivalent(source, target, ec) || ec || fold_name(old_name) != folded) return Rename::Taken;
    } else {
        // A hard link fails when the target exists, so a session another window saves just now is not replaced.
        fs::create_hard_link(source, target, ec);
        if (!ec) {
            fs::remove(source, ec);
            if (!ec) return Rename::Renamed;
            fs::remove(target, ec);
            return Rename::Failed;
        }
        if (fs::exists(target, ec)) return Rename::Taken;  // otherwise: a file system without hard links
    }
    fs::rename(source, target, ec);
    return ec ? Rename::Failed : Rename::Renamed;
}

inline std::string message(Rename r, const std::string& to) {
    switch (r) {
        case Rename::Renamed: return "Renamed to " + sanitize_session_name(to);
        case Rename::Unchanged: return "";
        case Rename::NoName: return "Enter a name.";
        case Rename::Taken: return "There is already a session with this name";
        case Rename::Missing: return "This session no longer exists";
        case Rename::Failed: break;
    }
    return "The session could not be renamed.";
}

// ==================== REMOVE ONE TAB ====================
enum class Drop { Removed, Changed, Missing, LastTab, Unreadable, Failed };

// Takes the tab at `index` (0 = first) out of the session, but only if it still has the address `url` (as stored, or as
// shown without user name and password). `removed` receives the title to name in the message.
inline Drop drop_tab(const std::string& dir, const std::string& name, size_t index, const std::string& url,
                     std::string* removed = nullptr) {
    std::error_code ec;
    if (dir.empty() || sanitize_session_name(name).empty() || !std::filesystem::is_regular_file(file_of(dir, name), ec))
        return Drop::Missing;
    std::vector<SessionTab> tabs = load_named_session(dir, name);
    if (tabs.empty()) return Drop::Unreadable;
    if (index >= tabs.size() || (tabs[index].url != url && visible_url(tabs[index].url) != url)) return Drop::Changed;
    if (tabs.size() == 1) return Drop::LastTab;
    std::string title = visible_title(tabs[index]);
    if (title.empty()) title = visible_url(tabs[index].url);
    tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(index));
    if (!save_named_session(dir, name, tabs)) return Drop::Failed;
    if (removed) *removed = title;
    return Drop::Removed;
}

inline std::string message(Drop r, const std::string& name, const std::string& title) {
    switch (r) {
        case Drop::Removed: return "Removed " + title + " from " + sanitize_session_name(name);
        case Drop::Changed: return "This session has changed. The list was updated.";
        case Drop::Missing: return "This session no longer exists";
        case Drop::LastTab: return "Delete the session instead of removing its last tab.";
        case Drop::Unreadable: return "This session cannot be read";
        case Drop::Failed: break;
    }
    return "The session could not be saved.";
}

// ==================== PAGE MESSAGES ====================
// session-rename:{"name":..,"to":..} and session-drop-tab:{"name":..,"index":..,"url":..}. Returns the text to tell the
// user; "" when there is nothing to say, which includes a message that is not exactly of this form (nothing happens).
inline std::string apply(const std::string& msg, const std::string& dir) {
    if (msg.size() > kMaxMessageBytes) return "";
    const bool is_rename = msg.rfind("session-rename:", 0) == 0;
    if (!is_rename && msg.rfind("session-drop-tab:", 0) != 0) return "";
    passkeys::Json j;
    if (!passkeys::json_parse(msg.substr(msg.find(':') + 1), j, 4) || !j.is_object()) return "";
    const passkeys::Json* name = j.find("name");
    if (!name || !name->is_string()) return "";
    if (is_rename) {
        const passkeys::Json* to = j.find("to");
        if (j.members.size() != 2 || !to || !to->is_string()) return "";
        return message(rename(dir, name->string, to->string), to->string);
    }
    const passkeys::Json* index = j.find("index");
    const passkeys::Json* url = j.find("url");
    if (j.members.size() != 3 || !index || !index->is_number() || !url || !url->is_string()) return "";
    const double n = index->number;
    if (!(n >= 0 && n <= 1000000) || n != static_cast<double>(static_cast<size_t>(n))) return "";
    std::string title;
    const Drop r = drop_tab(dir, name->string, static_cast<size_t>(n), url->string, &title);
    return message(r, name->string, title);
}

}  // namespace horeyeus::session_edit
