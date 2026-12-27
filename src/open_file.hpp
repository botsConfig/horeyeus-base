#pragma once
// "Open file" (by roman a. s. arco): which files the chooser offers and which ones are opened. Pure text, no browser
// calls. The file name's ending decides: a file of another kind would be copied into the downloads folder, not shown.

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::open_file {

// The endings of the files a browser can show, in lower case: web pages, pictures, PDF, text, sound and video.
inline const std::vector<std::string>& patterns() {
    static const std::vector<std::string> k = {
        "html", "htm", "xhtml", "mhtml", "mht",
        "svg", "png", "jpg", "jpeg", "gif", "webp", "avif", "bmp", "ico",
        "pdf",
        "txt", "log", "json", "xml", "css", "js",
        "mp4", "webm", "mp3", "ogg", "oga", "wav", "flac",
    };
    return k;
}

// The chooser's pattern for an ending, matching any letter case: "pdf" -> "*.[pP][dD][fF]".
inline std::string glob(const std::string& ending) {
    std::string out = "*.";
    for (const char c : ending) {
        if (c >= 'a' && c <= 'z') out += std::string("[") + c + static_cast<char>(c - 'a' + 'A') + "]";
        else out.push_back(c);
    }
    return out;
}

// True when the file name ends in one of the endings above (any letter case). A name without an ending is not shown.
inline bool showable(const std::string& path) {
    const size_t dot = path.rfind('.');
    const size_t slash = path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return false;
    std::string ending = path.substr(dot + 1);
    for (char& c : ending)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return std::find(patterns().begin(), patterns().end(), ending) != patterns().end();
}

}  // namespace horeyeus::open_file
