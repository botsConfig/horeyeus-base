#pragma once
// "Copy page address" with and without tracking tags (by roman a. s. arco): what goes on the clipboard and what the
// user is told. Pure text, no browser calls. A user name and password in the address are never copied, and the
// message never names the address.

#include "navigation.hpp"    // strip_tracking_parameters
#include "session_edit.hpp"  // visible_url

#include <cstddef>
#include <string>

namespace horeyeus::copy_address {

struct Copy {
    std::string text;     // empty: nothing to copy, the clipboard stays as it is
    std::string message;
};

namespace detail {

// Number of parts in the query, split the way strip_tracking_parameters reads it.
inline size_t query_parts(const std::string& url) {
    const size_t q = url.find('?');
    if (q == std::string::npos) return 0;
    const size_t h = url.find('#', q);
    const size_t end = h == std::string::npos ? url.size() : h;
    size_t n = 0;
    for (size_t i = q + 1, start = q + 1; i <= end; ++i) {
        if (i < end && url[i] != '&') continue;
        if (i > start) ++n;
        start = i + 1;
    }
    return n;
}

}  // namespace detail

// The address of a tab as it is; an empty tab has none.
inline Copy plain(const std::string& url) {
    if (url.empty() || url == "about:blank") return {"", "This tab has no address to copy."};
    return {session_edit::visible_url(url), "Address copied"};
}

// The same without utm_source and the like, whatever the setting for links says.
inline Copy clean(const std::string& url) {
    Copy out = plain(url);
    if (out.text.empty()) return out;
    const std::string stripped = strip_tracking_parameters(out.text);
    // An address without tags is copied untouched (stripping would also tidy an empty "?" or "&&" away).
    if (detail::query_parts(stripped) == detail::query_parts(out.text)) {
        out.message = "Address copied. It had no tracking tags.";
    } else {
        out.text = stripped;
        out.message = "Address copied without tracking tags";
    }
    return out;
}

}  // namespace horeyeus::copy_address
