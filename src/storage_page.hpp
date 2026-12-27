#pragma once
// perow://storage/ "Stored on this computer": every kind of data in the browser's folder with its size, the way to
// the page that manages it, and "Delete" for what no other page can delete (exported files, crash log, website icons).
// by roman a. s. arco. No GTK: the walk, the deleting and the page builder are all unit-tested.
//
// Only std::filesystem calls that do not throw. Symbolic links are neither followed nor counted, no file content is
// ever put on the page, and a delete names one of three fixed kinds, never a path.

#include "bookmark_backups.hpp"
#include "config.hpp"
#include "favicon_cache.hpp"
#include "page_art.hpp"
#include "page_style.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace horeyeus::storage_page {

// ==================== KINDS ====================
// `button` "Delete" has no address: the row deletes itself. `one` / `many` name the entries, "" shows only the size.
struct Kind {
    const char* id;
    const char* group;
    const char* title;
    const char* text;
    const char* button;
    const char* href;
    const char* one;
    const char* many;
};

struct Group {
    const char* id;
    const char* title;
};

inline const std::vector<Group>& groups() {
    static const std::vector<Group> list = {{"did", "What you did"},
                                            {"collected", "What you collected"},
                                            {"set-up", "How PEROW is set up"},
                                            {"left-over", "Left over"},
                                            {"perow-itself", "PEROW itself"}};
    return list;
}

// In the order of the page.
inline const std::vector<Kind>& kinds() {
    static const std::vector<Kind> list = {
        {"history", "did", "History", "Addresses of the pages you visited.", "Open history", "perow://history/", "page", "pages"},
        {"closed-tabs", "did", "Recently closed tabs", "Tabs you can open again.", "Open list", "perow://recently-closed/", "tab", "tabs"},
        {"next-tabs", "did", "Tabs for the next start", "Your open tabs, so that they can come back after a restart.", "Open setting",
         "perow://settings/?tab=general#startup", "tab", "tabs"},
        {"sessions", "did", "Saved sessions", "Groups of tabs you saved under a name.", "Open sessions", "perow://sessions/", "session", "sessions"},
        {"downloads", "did", "List of downloads", "Names and addresses, not the files themselves.", "Open downloads", "perow://downloads/",
         "download", "downloads"},
        {"session-data", "did", "Saved session data and cookies", "What keeps you signed in after a restart.", "Open setting",
         "perow://settings/?tab=privacy#stay-signed-in", "", ""},
        {"bookmarks", "collected", "Bookmarks", "Pages you saved, in folders.", "Open bookmarks", "perow://bookmarks/", "bookmark", "bookmarks"},
        {"backups", "collected", "Bookmark backups", "Older copies of your bookmarks.", "Open bookmarks", "perow://bookmarks/", "backup", "backups"},
        {"reading", "collected", "Reading list", "Pages you saved to read later.", "Open reading list", "perow://reading/", "page", "pages"},
        {"offline", "collected", "Offline copies", "Whole pages from your reading list.", "Open reading list", "perow://reading/", "page", "pages"},
        {"notes", "collected", "Notes", "Your notes and boards.", "Open notes", "perow://notes/", "", ""},
        {"passwords", "collected", "Passwords", "Your saved logins, encrypted.", "Open passwords", "perow://passwords/", "", ""},
        {"passkeys", "collected", "Passkeys", "For signing in without a password. Their private keys are encrypted.", "Open passkeys",
         "perow://passkeys/", "", ""},
        {"account", "collected", "Account", "Your sign-in for the forum and the market.", "Open account", "perow://account/", "", ""},
        {"settings", "set-up", "Settings", "Everything you chose in Settings.", "Open settings", "perow://settings/", "", ""},
        {"shortcuts", "set-up", "Shortcuts", "Keys you changed.", "Open shortcuts", "perow://settings/?tab=shortcuts", "", ""},
        {"sites", "set-up", "Settings for single websites", "Zoom, permissions and site modes.", "Open site settings", "perow://site-settings/", "", ""},
        {"extensions", "set-up", "Extensions", "Extensions you installed.", "Open extensions", "perow://extensions/", "extension", "extensions"},
        {"picture", "set-up", "Start page picture", "The picture behind your start page.", "Open setting",
         "perow://settings/?tab=appearance#start-page", "", ""},
        {"filters", "set-up", "Prepared filter list", "Made from your list file, so that pages load faster.", "Open setting",
         "perow://settings/?tab=privacy#cfg-filter-list", "", ""},
        {"exports", "left-over", "Exported files", "Settings, bookmarks and other files you exported. Copies you moved elsewhere stay.", "Delete", "",
         "file", "files"},
        {"crash-log", "left-over", "Crash log", "Notes about crashes, for a bug report.", "Delete", "", "", ""},
        {"icons", "left-over", "Website icons", "Small pictures beside your bookmarks. They come back when you visit the websites again.", "Delete", "",
         "icon", "icons"},
        {"other", "perow-itself", "Everything else", "Files PEROW needs to work.", "", "", "file", "files"}};
    return list;
}

// ==================== TEXTS ====================
// Fixed rules, never locale-formatted: 1024-based, one decimal with a point, ".0" left out.
inline std::string size_text(std::uint64_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + (bytes == 1 ? " byte" : " bytes");
    static const char* const units[] = {"KB", "MB", "GB", "TB"};
    std::uint64_t unit = 1024;
    int u = 0;
    while (u < 3 && bytes / unit >= 1024) {
        unit *= 1024;
        ++u;
    }
    std::uint64_t tenths = (bytes / unit) * 10 + ((bytes % unit) * 10 + unit / 2) / unit;
    if (tenths >= 10240 && u < 3) {  // rounded up to 1024 of this unit: that is 1 of the next one
        tenths = 10;
        ++u;
    }
    std::string out = std::to_string(tenths / 10);
    if (tenths % 10) out += "." + std::to_string(tenths % 10);
    return out + " " + units[u];
}

// 20000 -> "20,000".
inline std::string grouped(std::uint64_t n) {
    std::string s = std::to_string(n);
    for (int at = static_cast<int>(s.size()) - 3; at > 0; at -= 3) s.insert(static_cast<size_t>(at), ",");
    return s;
}

inline std::string count_text(std::uint64_t n, const char* one, const char* many) { return grouped(n) + " " + (n == 1 ? one : many); }

// `path` with the home folder written as "~". Only a whole folder name matches.
inline std::string short_path(const std::string& path, std::string home) {
    while (!home.empty() && (home.back() == '/' || home.back() == '\\')) home.pop_back();
    if (home.empty() || path.compare(0, home.size(), home) != 0) return path;
    if (path.size() == home.size()) return "~";
    const char next = path[home.size()];
    return next == '/' || next == '\\' ? "~" + path.substr(home.size()) : path;
}

inline std::string home_dir() {
    const char* home = std::getenv("HOME");
#if defined(_WIN32)
    if (!home || !*home) home = std::getenv("USERPROFILE");
#endif
    return home ? home : "";
}

// ==================== WHICH KIND A FILE BELONGS TO ====================
namespace detail {

inline std::string name_of(const std::filesystem::path& p) { return bookmark_backups::file_name(p); }  // does not throw

inline bool ends_with(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// The names favicon_cache::prune removes: 16 characters and ".png", or that with ".tmp".
inline bool is_icon_name(const std::string& n) {
    return (n.size() == 20 && n.compare(16, 4, ".png") == 0) || (n.size() == 24 && n.compare(16, 8, ".png.tmp") == 0);
}

// `rel` is the path below the data root, with '/'. A half-written "x.tmp" belongs to the kind of "x".
inline const char* kind_of(const std::string& rel) {
    const size_t slash = rel.find('/');
    if (slash == std::string::npos) {
        if (rel == "debug-crash.log") return "crash-log";  // exactly this name: it is also the one that is deleted
        std::string n = rel;
        if (ends_with(n, ".tmp")) n.resize(n.size() - 4);
        if (n == "closed_tabs.txt") return "closed-tabs";
        if (n == "open-tabs.txt" || n == "open-tab-groups.txt" || (n.rfind("running-", 0) == 0 && ends_with(n, ".lock"))) return "next-tabs";
        if (n == "downloads.tsv") return "downloads";
        if (n.rfind("bookmarks.tsv", 0) == 0) return "bookmarks";
        if (n == "reading_list.tsv" || n == "reading_words.tsv") return "reading";
        if (n == "reading_offline.tsv") return "offline";
        if (n.rfind("notes_boards.json", 0) == 0) return "notes";
        if (n == "vault.bin") return "passwords";
        if (n == "passkeys.json") return "passkeys";
        if (n == "account.ini") return "account";
        if (n == "config.ini" || n == "window-state.ini" || n == "engagement.ini") return "settings";
        if (n == "keybinds.ini") return "shortcuts";
        if (n == "site_prefs.ini" || n == "site_modes.ini") return "sites";
        if (n == "home-background.txt") return "picture";
        return "other";
    }
    const std::string top = rel.substr(0, slash), rest = rel.substr(slash + 1);
    const bool direct = rest.find('/') == std::string::npos;
    if (top == "saved_data") {
        std::string n = rest;
        if (ends_with(n, ".tmp")) n.resize(n.size() - 4);
        return n == "history.txt" || n == "history_times.txt" ? "history" : "session-data";
    }
    if (top == "sessions") return "sessions";
    if (top == "bookmark-backups") return "backups";
    if (top == "reading_offline") return "offline";
    if (top == "extensions") return "extensions";
    if (top == "filters") return "filters";
    // What "Delete" removes is what the row counts: the files directly in the folder.
    if (top == "exports") return direct ? "exports" : "other";
    if (top == "bookmark-icons") return direct && is_icon_name(rest) ? "icons" : "other";
    return "other";
}

// The kinds that lose files when the folder `rel` ("" = the data root) cannot be read to its end.
inline std::vector<std::string> kinds_in(const std::string& rel) {
    std::vector<std::string> out;
    if (rel.empty()) {
        for (const Kind& k : kinds()) out.push_back(k.id);
    } else if (rel == "saved_data") {
        out = {"history", "session-data"};
    } else if (rel == "bookmark-icons") {
        out = {"icons"};  // only files with an icon name are icons, so the folder is named here
    } else {
        out = {kind_of(rel + "/x")};
    }
    return out;
}

// Lines of a list file that hold an entry; false when the file cannot be read.
inline bool count_lines(const std::filesystem::path& file, size_t min_tabs, bool closed_tabs, std::uint64_t& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (closed_tabs && line.rfind("T\t", 0) != 0 && line.rfind("W\t", 0) != 0) continue;
        if (static_cast<size_t>(std::count(line.begin(), line.end(), '\t')) < min_tabs) continue;
        ++out;
    }
    return !in.bad();
}

// How many entries the file stands for; false when it cannot be read.
inline bool entries_of(const std::string& kind, const std::string& rel, const std::filesystem::path& file, std::uint64_t& out) {
    out = 0;
    if (kind == "history") return rel != "saved_data/history.txt" || count_lines(file, 0, false, out);
    if (kind == "closed-tabs") return rel != "closed_tabs.txt" || count_lines(file, 0, true, out);
    if (kind == "next-tabs") return rel != "open-tabs.txt" || count_lines(file, 0, false, out);
    if (kind == "downloads") return rel != "downloads.tsv" || count_lines(file, 6, false, out);
    if (kind == "bookmarks") return rel != "bookmarks.tsv" || count_lines(file, 2, false, out);
    if (kind == "reading") return rel != "reading_list.tsv" || count_lines(file, 3, false, out);
    const size_t slash = rel.find('/');
    const bool direct = slash != std::string::npos && rel.find('/', slash + 1) == std::string::npos;
    if (kind == "sessions") out = direct && ends_with(rel, ".session") ? 1 : 0;
    else if (kind == "extensions") out = direct && ends_with(rel, ".pext") ? 1 : 0;
    else if (kind == "backups") out = direct && bookmark_backups::valid_name(rel.substr(slash + 1)) ? 1 : 0;
    else if (kind == "offline") out = direct ? 1 : 0;
    else if (kind == "exports" || kind == "icons" || kind == "other") out = 1;
    return true;
}

}  // namespace detail

// ==================== MEASURING ====================
inline constexpr size_t kMaxFiles = 20000;  // the page stops counting here and says "more than"

struct Amount {
    std::uint64_t bytes = 0, files = 0, entries = 0;
    bool unreadable = false;  // something of this kind could not be read; it counts as 0
    bool partial = false;     // counting stopped before this kind was done
};

struct Measured {
    std::string folder;
    std::map<std::string, Amount> kinds;  // by id; a missing id has nothing
    std::uint64_t bytes = 0, files = 0;
    bool readable = true;    // false: the folder is missing or cannot be read
    bool truncated = false;  // more than max_files files
    size_t max_files = kMaxFiles;

    Amount of(const std::string& id) const {
        const auto it = kinds.find(id);
        return it == kinds.end() ? Amount{} : it->second;
    }
};

inline Measured measure(const std::string& data_root, size_t max_files = kMaxFiles) {
    namespace fs = std::filesystem;
    Measured m;
    m.folder = data_root;
    m.max_files = max_files;
    std::error_code ec;
    const fs::path root(data_root);
    const fs::file_status at_root = fs::status(root, ec);  // the folder itself may be a link to another disk
    if (at_root.type() == fs::file_type::not_found) {
        m.readable = false;
        return m;
    }
    std::deque<std::pair<fs::path, std::string>> queue = {{root, std::string()}};
    const auto failed = [&](const std::string& rel) {
        if (rel.empty()) m.readable = false;
        for (const std::string& id : detail::kinds_in(rel)) m.kinds[id].unreadable = true;
    };
    while (!queue.empty() && !m.truncated) {
        const fs::path dir = queue.front().first;
        const std::string rel_dir = queue.front().second;
        queue.pop_front();
        std::error_code list_error;
        fs::directory_iterator it(dir, list_error), end;
        for (; !list_error && it != end; it.increment(list_error)) {
            const fs::path path = it->path();
            const std::string name = detail::name_of(path);
            const std::string rel = rel_dir.empty() ? name : rel_dir + "/" + name;
            std::error_code stat_error;
            const fs::file_status st = fs::symlink_status(path, stat_error);
            if (stat_error) {
                if (stat_error != std::errc::no_such_file_or_directory) m.kinds[detail::kind_of(rel)].unreadable = true;
                continue;
            }
            if (st.type() == fs::file_type::directory) {
                queue.push_back({path, rel});
                continue;
            }
            if (st.type() != fs::file_type::regular) continue;  // links, sockets: not counted
            const std::string id = detail::kind_of(rel);
            if (m.files >= max_files) {
                m.truncated = true;
                m.kinds[id].partial = true;
                for (const std::string& k : detail::kinds_in(rel_dir)) m.kinds[k].partial = true;
                break;
            }
            std::error_code size_error;
            std::uint64_t size = fs::file_size(path, size_error);
            std::uint64_t entries = 0;
            if (size_error == std::errc::no_such_file_or_directory) continue;  // deleted just now, by another window
            Amount& a = m.kinds[id];
            if (size_error || !detail::entries_of(id, rel, path, entries)) {
                a.unreadable = true;
                size = 0;
                entries = 0;
            }
            ++a.files;
            a.bytes += size;
            a.entries += entries;
            ++m.files;
            m.bytes += size;
        }
        if (list_error && list_error != std::errc::no_such_file_or_directory) failed(rel_dir);
        if (rel_dir.empty())  // left-over folders first, so their rows stay exact when counting stops
            std::stable_sort(queue.begin(), queue.end(), [](const auto& x, const auto& y) {
                const auto rank = [](const std::string& n) {
                    return n == "exports" || n == "bookmark-icons" ? 0 : detail::kinds_in(n).front() != "other" ? 1 : 2;
                };
                return rank(x.second) < rank(y.second);
            });
    }
    for (const auto& left : queue)
        for (const std::string& id : detail::kinds_in(left.second)) m.kinds[id].partial = true;
    return m;
}

// ==================== DELETING ====================
// Only "exports", "crash-log" and "icons": the three kinds no other page can delete.
struct Deleted {
    bool known = false;
    std::uint64_t files = 0, bytes = 0;
    bool failed = false;
    std::string message;  // for the toast; "" for an unknown id
};

namespace detail {

// A real folder, not a link to one: nothing outside the data root is ever reached.
inline bool real_folder(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::symlink_status(p, ec).type() == std::filesystem::file_type::directory;
}

// The plain files directly in `dir`, with their sizes; `only` picks by name (nullptr = all). False: could not be listed.
inline bool plain_files(const std::filesystem::path& dir, bool (*only)(const std::string&),
                        std::vector<std::pair<std::filesystem::path, std::uint64_t>>& out) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (fs::symlink_status(it->path(), one).type() != fs::file_type::regular) continue;
        if (only && !only(name_of(it->path()))) continue;
        const std::uint64_t size = fs::file_size(it->path(), one);
        out.push_back({it->path(), one ? 0 : size});
    }
    return !ec || ec == std::errc::no_such_file_or_directory;
}

inline void remove_one(const std::filesystem::path& file, std::uint64_t size, Deleted& d) {
    std::error_code ec;
    if (std::filesystem::remove(file, ec) && !ec) {
        ++d.files;
        d.bytes += size;
    } else if (ec && ec != std::errc::no_such_file_or_directory) {  // already gone is no error
        d.failed = true;
    }
}

}  // namespace detail

inline Deleted delete_kind(const std::string& data_root, const std::string& id) {
    namespace fs = std::filesystem;
    Deleted d;
    d.known = id == "exports" || id == "crash-log" || id == "icons";
    if (!d.known || data_root.empty()) return d;
    const fs::path root(data_root);
    std::vector<std::pair<fs::path, std::uint64_t>> files;
    if (id == "exports") {
        const fs::path dir = root / "exports";
        if (detail::real_folder(dir)) {
            if (!detail::plain_files(dir, nullptr, files)) d.failed = true;
            for (const auto& f : files) detail::remove_one(f.first, f.second, d);
        }
    } else if (id == "crash-log") {
        const fs::path log = root / "debug-crash.log";
        std::error_code ec;
        if (fs::symlink_status(log, ec).type() == fs::file_type::regular) {
            const std::uint64_t size = fs::file_size(log, ec);
            detail::remove_one(log, ec ? 0 : size, d);
        }
    } else if (detail::real_folder(favicon_cache::dir_of(root))) {
        if (!detail::plain_files(favicon_cache::dir_of(root), &detail::is_icon_name, files)) d.failed = true;
        favicon_cache::prune(root, {});  // the cache's own delete: every icon, nothing else in the folder
        for (const auto& f : files) {
            std::error_code ec;
            if (fs::symlink_status(f.first, ec).type() == fs::file_type::not_found) {
                ++d.files;
                d.bytes += f.second;
            } else {
                d.failed = true;
            }
        }
    }
    const std::string size = " (" + size_text(d.bytes) + ").";
    if (d.failed) d.message = "Some files could not be deleted.";
    else if (d.files == 0) d.message = "There was nothing to delete.";
    else if (id == "exports") d.message = count_text(d.files, "exported file", "exported files") + " deleted" + size;
    else if (id == "crash-log") d.message = "Crash log deleted" + size;
    else d.message = count_text(d.files, "website icon", "website icons") + " deleted" + size;
    return d;
}

// ==================== THE PAGE ====================
inline bool is_request(const std::string& url) {
#if defined(__linux__)
    std::string low = url.substr(0, 16);
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return low.rfind("perow://storage", 0) == 0 && (low.size() == 15 || low[15] == '/' || low[15] == '?' || low[15] == '#');
#else
    (void)url;
    return false;
#endif
}

namespace detail {

inline std::string esc(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool nothing_stored(const Kind& k, const Amount& a) {
    if (a.unreadable || a.partial) return false;
    if (a.files == 0) return true;
    return std::string(k.group) != "left-over" && a.bytes == 0 && a.entries == 0;
}

// "3 pages, 4.1 KB", "4.1 KB", "Could not be read".
inline std::string amount_text(const Kind& k, const Amount& a) {
    if (a.unreadable) return "Could not be read";
    if (a.partial && a.files == 0) return "Not counted";
    std::string out = a.partial ? "more than " : "";
    if (*k.one && a.entries > 0) out += count_text(a.entries, k.one, k.many) + ", ";
    return out + size_text(a.bytes);
}

inline std::string delete_question(const std::string& id, std::uint64_t files) {
    if (id == "crash-log") return "Delete the crash log?";
    return "Delete " + (id == "icons" ? count_text(files, "icon", "icons") : count_text(files, "file", "files")) + "?";
}

inline std::string row_html(const Kind& k, const Amount& a) {
    std::ostringstream out;
    const std::string button = k.button, title = k.title;
    out << "<div class=\"row\" data-kind=\"" << k.id << "\"><div><span class=\"row-title\">" << title << " <span class=\"muted st-n\">"
        << amount_text(k, a) << "</span></span><span class=\"row-desc\">" << k.text << "</span></div>";
    if (button == "Delete") {
        if (a.files > 0) {
            const std::string question = delete_question(k.id, a.files);
            out << "<div class=\"row-ctl\"><button type=\"button\" class=\"btn btn-sm btn-del\" data-del aria-label=\"Delete " << lower(title)
                << "\">Delete</button><span class=\"confirm\" role=\"group\" aria-label=\"" << question << "\"><span role=\"status\">" << question
                << "</span><button type=\"button\" class=\"btn btn-sm btn-del\" data-yes>Delete</button>"
                << "<button type=\"button\" class=\"btn btn-sm\" data-no>Cancel</button></span></div>";
        }
    } else if (!button.empty()) {
        out << "<div class=\"row-ctl\"><a class=\"btn btn-sm\" href=\"" << k.href << "\"";
        if (button == "Open list" || button == "Open setting") out << " aria-label=\"" << button << ": " << lower(title) << "\"";
        out << ">" << button << "</a></div>";
    }
    out << "</div>";
    return out.str();
}

}  // namespace detail

inline std::string page_html(const UserConfig& cfg, const Measured& m, const std::string& home = home_dir()) {
    const auto pal = cfg.palette();
    std::string token;
    for (char c : cfg.bridge_token)
        if (std::isalnum(static_cast<unsigned char>(c))) token.push_back(c);
    std::ostringstream out;
    out << "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        << "<title>Stored on this computer // PEROW</title><style>" << page_base_css(pal)
        << ".confirm{display:none;gap:var(--s2);align-items:center;flex-wrap:wrap}.confirm.show{display:flex}"
        << ".st-path{display:flex;flex-wrap:wrap;align-items:center;gap:var(--s2);margin:var(--s3) 0}.st-path code{overflow-wrap:anywhere}"
        << ".st-n{font-weight:400;margin-left:var(--s2)}"
        << ".wrap .row{flex-wrap:wrap}.wrap .row-ctl{margin-left:auto}"
        << "</style></head><body><main class=\"wrap\">"
        << "<header class=\"top\"><div class=\"brand\">" << art::img("mascot/private", pal.is_light, 112, 91)
        << "<div><h1>Stored on this computer</h1>"
        << "<div class=\"muted\">What PEROW keeps in its folder, and where you manage it. Nothing of isolated and Tor tabs is stored.</div>"
        << "</div></div><div class=\"actions\"><a class=\"btn\" href=\"perow://privacy-report/\">Privacy report</a></div></header>"
        << "<section class=\"card\"><p style=\"margin:0\"><strong style=\"font-size:var(--t-h2)\">";
    if (!m.readable) {
        out << "&mdash;</strong> <span class=\"muted\">The folder could not be read</span></p>";
    } else if (m.truncated) {
        out << "More than " << size_text(m.bytes) << "</strong> <span class=\"muted\">in more than " << grouped(m.max_files) << " files</span></p>";
    } else {
        out << size_text(m.bytes) << "</strong> <span class=\"muted\">in " << count_text(m.files, "file", "files") << "</span></p>";
    }
    out << "<div class=\"st-path\"><code>" << detail::esc(short_path(m.folder, home)) << "</code>"
        << "<button type=\"button\" class=\"btn btn-sm\" id=\"st-copy\" data-path=\"" << detail::esc(m.folder) << "\">Copy path</button>"
        << "<span class=\"sr-only\" id=\"st-say\" role=\"status\" aria-live=\"polite\"></span></div>"
        << "<p class=\"muted\" style=\"margin:0\">Downloaded files and the cache of this window are not counted. "
           "The cache is deleted when you close the window.</p></section>";
    for (const Group& g : groups()) {
        std::string rows, empty;
        for (const Kind& k : kinds()) {
            if (std::string(k.group) != g.id) continue;
            const Amount a = m.of(k.id);
            if (detail::nothing_stored(k, a)) empty += (empty.empty() ? "" : ", ") + detail::lower(k.title);
            else rows += detail::row_html(k, a);
        }
        out << "<section class=\"card\" id=\"" << g.id << "\"><h2>" << g.title << "</h2>" << rows;
        if (!empty.empty())
            out << "<p class=\"muted\" style=\"margin:" << (rows.empty() ? "0" : "12px 0 0") << "\">Nothing stored: " << empty << ".</p>";
        out << "</section>";
    }
    out << "<footer><span>PEROW &middot; Stored on this computer</span><span>by roman a. s. arco</span></footer></main>"
        << "<script>const BRIDGE_PREFIX='" << (token.empty() ? std::string() : "@internal:" + token + ":") << "';"
        << R"STJS(function post(m){try{window.webkit.messageHandlers.horeyeus.postMessage(BRIDGE_PREFIX+m);}catch(_){}}
(function(){
var KEY='hy_storage',ORDER=['exports','crash-log','icons'],timer=0;
function $(s,r){return (r||document).querySelector(s);}
function del(id){return $('[data-kind="'+id+'"] [data-del]');}
function keep(s){try{sessionStorage.setItem(KEY,JSON.stringify(s));}catch(_){}}
function shut(row,focus){$('.confirm',row).classList.remove('show');var b=$('[data-del]',row);b.hidden=false;if(focus)b.focus();}
function ask(b){document.querySelectorAll('.confirm.show').forEach(function(c){shut(c.closest('.row'));});
 var row=b.closest('.row');b.hidden=true;$('.confirm',row).classList.add('show');$('[data-no]',row).focus();}
function yes(b){var id=b.closest('.row').dataset.kind;b.disabled=true;keep({y:scrollY,id:id,t:Date.now()});post('storage-delete:'+id);}
function copied(b,ok){var say=ok?'Copied':'Could not copy';b.textContent=say;$('#st-say').textContent=say;clearTimeout(timer);
 timer=setTimeout(function(){b.textContent='Copy path';$('#st-say').textContent='';},1200);}
function byHand(b,t){var a=document.createElement('textarea');a.value=t;a.style.position='fixed';a.style.opacity='0';document.body.appendChild(a);a.select();
 var ok=false;try{ok=document.execCommand('copy');}catch(_){}document.body.removeChild(a);b.focus();copied(b,ok);}
function copy(b){var t=b.dataset.path;try{navigator.clipboard.writeText(t).then(function(){copied(b,true);},function(){byHand(b,t);});}catch(_){byHand(b,t);}}
document.addEventListener('click',function(e){var b=e.target.closest('button');if(!b)return;
 if(b.hasAttribute('data-del'))ask(b);else if(b.hasAttribute('data-no'))shut(b.closest('.row'),true);
 else if(b.hasAttribute('data-yes'))yes(b);else if(b.id==='st-copy')copy(b);});
document.addEventListener('keydown',function(e){if(e.key!=='Escape')return;var c=$('.confirm.show');if(!c)return;e.preventDefault();shut(c.closest('.row'),true);});
// After a delete the page is loaded again: same place, and the focus on the next "Delete".
function back(){var s=null;try{s=JSON.parse(sessionStorage.getItem(KEY));}catch(_){}
 if(!s||Date.now()-s.t>5000)return;
 // Loaded before the files were gone: once more.
 if(del(s.id)&&!s.again){s.again=1;keep(s);setTimeout(function(){location.reload();},600);return;}
 try{sessionStorage.removeItem(KEY);}catch(_){}
 scrollTo(0,s.y);var next=null;for(var i=Math.max(ORDER.indexOf(s.id),0);i<ORDER.length&&!next;i++)next=del(ORDER[i]);
 (next||$('#st-copy')).focus({preventScroll:true});}
window.addEventListener('load',function(){setTimeout(back,0);});
})();</script></body></html>)STJS";
    return out.str();
}

}  // namespace horeyeus::storage_page
