#pragma once
// What one row of the downloads page says and offers. Pure: no page markup, no browser calls.
// Included by builtin_extra_pages.hpp after the download helpers used here (download_state, DownloadLive,
// download_human_bytes, download_progress_text, is_runnable_download, kRunnableWarning).

#include "config.hpp"
#include "site_modes.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace horeyeus::download_rows {

// Link: the file name opens it. Ask: it can run programs, so "Open" asks a second time. Refused: the browser does not open it.
enum class OpenKind { Link = 0, Ask = 1, Refused = 2 };

inline std::string lower_ascii(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

inline OpenKind open_kind(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return OpenKind::Link;
    const std::string ext = lower_ascii(name.substr(dot + 1));
    // A copy of kRisky in the "download-open:" branch of handle_page_message (src/browser_ui.cpp): keep both the same.
    static const char* const kRefused[] = {"desktop", "sh", "run", "bin", "appimage", "jar", "exe", "bat", "cmd", "com", "scr", "ps1", "command"};
    for (const char* r : kRefused)
        if (ext == r) return OpenKind::Refused;
    return is_runnable_download(name) ? OpenKind::Ask : OpenKind::Link;
}

// The name shown and the file on disk can differ (the browser judges the file on disk): the stricter answer counts.
inline OpenKind open_kind(const DownloadItemInfo& d) { return std::max(open_kind(d.filename), open_kind(d.dest_path)); }

inline const char* open_kind_name(OpenKind k) { return k == OpenKind::Refused ? "refused" : k == OpenKind::Ask ? "ask" : "link"; }

inline std::string shown_name(const DownloadItemInfo& d) { return d.filename.empty() ? std::string("download") : d.filename; }

// The address without a user name and password.
inline std::string without_user(const std::string& url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    const size_t start = scheme + 3;
    const size_t end = url.find_first_of("/?#", start);
    const std::string authority = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    const size_t at = authority.rfind('@');
    if (at == std::string::npos) return url;
    return url.substr(0, start) + url.substr(start + at + 1);
}

// The site an http(s) address (also inside "blob:") belongs to, without "www."; "" when there is none.
inline std::string site_of(const std::string& url) {
    std::string host = site_modes::host_of_url(url.rfind("blob:", 0) == 0 ? url.substr(5) : url);
    if (host.rfind("www.", 0) == 0) host.erase(0, 4);
    return host;
}

// The words in front of the second line that name a state: "Failed: <reason>" or "Cancelled"; "" for the others.
inline std::string state_text(const DownloadState& st) {
    if (st.kind == "failed") return st.reason.empty() ? std::string("Failed") : "Failed: " + st.reason;
    if (st.kind == "canceled") return "Cancelled";
    return std::string();
}

// The quiet text of the second line (behind state_text where there is one).
inline std::string second_line(const DownloadItemInfo& d, const DownloadLive* live = nullptr) {
    const DownloadState st = download_state(d.status);
    const std::string site = site_of(d.url);
    if (st.kind == "failed" || st.kind == "canceled") return site.empty() ? std::string() : "From " + site;
    const std::string from = site.empty() ? std::string() : ", from " + site;
    const std::string size = download_human_bytes(static_cast<double>(d.bytes));
    if (st.kind == "downloading") {
        if (d.bytes == 0) return "Starting" + from;
        const std::string progress = live ? download_progress_text(d.bytes, live->total, live->speed) : std::string();
        return progress.empty() ? size + from : progress;
    }
    if (st.kind == "completed") {
        const OpenKind kind = open_kind(d);
        if (kind == OpenKind::Ask) return size + from + ". " + kRunnableWarning;
        if (kind == OpenKind::Refused) return size + from + ". A program. Open it from the folder if you trust the site.";
    }
    return size + from;
}

// What the search box looks in: name, site, address and path, in lower case.
inline std::string search_text(const DownloadItemInfo& d) {
    return lower_ascii(shown_name(d) + "\n" + site_of(d.url) + "\n" + without_user(d.url) + "\n" + d.dest_path);
}

}  // namespace horeyeus::download_rows
