// ui_save.hpp: pure logic for saving pages, downloads and notifications (Linux wiring, tag "save"). No GTK calls.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>

#include "port_common.hpp"

namespace horeyeus {

// [save] download defects: is a "load failed" report really a navigation that turned into a download?
// WebKit reports such a hand-off as a failure of the page load: WebKitPolicyError ("webkit-policy-error-quark")
// FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE = 102 ("Frame load interrupted"), or WebKitNetworkError
// ("webkit-network-error-quark") CANCELLED = 302. Such a failure must not show the error page and must not mark
// the tab as an error page. The domain is compared case-insensitively, as a substring, so both the quark string
// and the class name ("WebKitPolicyError") are accepted.
inline bool is_download_handoff_failure(const std::string& domain, int code) {
    std::string d = domain;
    for (char& c : d) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (d.find("policy") != std::string::npos) return code == 102;
    if (d.find("network") != std::string::npos) return code == 302;
    return false;
}

// [save] A56/A65: the suggested file name for "Save page as" (ext = ".mhtml") and "Save as PDF" (ext = ".pdf"). It is the
// page title (path separators turned into "_"), else the host of the address, else "page"; always through
// port::sanitize_filename, so control characters, reserved names and over-long names are handled in one place.
inline std::string page_save_name(const std::string& title, const std::string& url, const std::string& ext) {
    std::string base;
    for (char c : title) base.push_back(c == '/' || c == '\\' ? '_' : c);
    const auto first = base.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) base.clear();
    else base = base.substr(first);
    if (base.empty()) {
        const auto scheme = url.find("://");
        if (scheme != std::string::npos) {
            const auto start = scheme + 3;
            const auto end = url.find_first_of("/?#:", start);
            base = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
        }
    }
    if (base.empty()) base = "page";
    return port::sanitize_filename(base + ext);
}

// [save] A66: text of a web notification is untrusted. Plain text only: control characters become spaces, runs of
// spaces collapse, bytes that are not valid UTF-8 are dropped, and the result holds at most `max_chars` characters
// (code points), never cut inside a multi-byte character.
inline std::string clean_notification_text(const std::string& in, size_t max_chars) {
    std::string out;
    size_t chars = 0;
    bool pending_space = false;
    for (size_t i = 0; i < in.size() && chars < max_chars;) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        bool ok = len != 0 && i + len <= in.size();
        for (size_t k = 1; ok && k < len; ++k) ok = (static_cast<unsigned char>(in[i + k]) & 0xC0) == 0x80;
        if (!ok) { ++i; continue; }
        if (len == 1 && (c < 0x20 || c == 0x7F || c == ' ')) { pending_space = !out.empty(); ++i; continue; }
        if (len == 2 && c == 0xC2 && static_cast<unsigned char>(in[i + 1]) < 0xA0) { pending_space = !out.empty(); i += 2; continue; }  // C1 controls
        if (pending_space) { out.push_back(' '); pending_space = false; if (++chars >= max_chars) break; }
        out.append(in, i, len);
        i += len;
        ++chars;
    }
    return out;
}

// What a notification from `host` shows: "<host>: <title> - <body>", title at most 80 and body at most 200 characters.
inline std::string notification_line(const std::string& host, const std::string& title, const std::string& body) {
    const std::string t = clean_notification_text(title, 80), b = clean_notification_text(body, 200);
    std::string out = host + ": " + t;
    if (!b.empty()) out += " - " + b;
    return out;
}

// [save] A66/B91: texts for a desktop notification sent over the freedesktop notification service. A server may
// interpret simple markup in the BODY, so &, < and > are escaped there (the summary is plain text by the spec). Only the
// host of a site is ever shown, never a path or a query, and only the file NAME of a download, never its folder.
inline std::string escape_notification_body(const std::string& in) {
    std::string out;
    for (char c : in) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out.push_back(c);
    }
    return out;
}

struct NoticeText { std::string summary, body; };

// A web notification of a site set to Allow: summary = its title (at most 80 characters; the host when it has none), body =
// its text (at most 200 characters) and, on a last line, the host.
inline NoticeText web_notice_text(const std::string& host, const std::string& title, const std::string& body) {
    const std::string h = clean_notification_text(host, 80);
    NoticeText n;
    n.summary = clean_notification_text(title, 80);
    if (n.summary.empty()) n.summary = h;
    const std::string b = clean_notification_text(body, 200);
    n.body = escape_notification_body(b);
    if (!h.empty()) n.body += (n.body.empty() ? "" : "\n") + escape_notification_body(h);
    return n;
}

// "Download finished" for a file: the body is the file name only (the last path component, at most 200 characters).
inline NoticeText download_notice_text(const std::string& file_name) {
    const auto cut = file_name.find_last_of("/\\");
    const std::string name = cut == std::string::npos ? file_name : file_name.substr(cut + 1);
    NoticeText n;
    n.summary = "Download finished";
    n.body = escape_notification_body(clean_notification_text(name, 200));
    return n;
}

}  // namespace horeyeus
