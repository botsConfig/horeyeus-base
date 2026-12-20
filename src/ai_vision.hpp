#pragma once
// Reading a page as a picture: the hidden browser window saves a screenshot (PNG) and this reads the text off it with
// Tesseract when the user has it installed (like Ollama, it is never installed by the browser). Works for pages whose
// text is drawn into canvas/images or kept out of the page source. No logins, no CAPTCHA solving.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace horeyeus::ai {

inline std::string find_tesseract() {
    namespace fs = std::filesystem;
    std::vector<fs::path> dirs;
#if defined(_WIN32)
    const char sep = ';';
    const char* exe = "tesseract.exe";
    dirs.push_back("C:\\Program Files\\Tesseract-OCR");
    dirs.push_back("C:\\Program Files (x86)\\Tesseract-OCR");
    if (const char* la = std::getenv("LOCALAPPDATA")) dirs.push_back(fs::path(la) / "Programs" / "Tesseract-OCR");
#else
    const char sep = ':';
    const char* exe = "tesseract";
    for (const char* d : {"/usr/local/bin", "/opt/homebrew/bin", "/usr/bin"}) dirs.push_back(d);
#endif
    if (const char* path = std::getenv("PATH")) {
        const std::string p = path;
        std::size_t i = 0;
        while (i <= p.size()) {
            const std::size_t e = p.find(sep, i);
            const std::string part = p.substr(i, e == std::string::npos ? std::string::npos : e - i);
            if (!part.empty()) dirs.insert(dirs.begin(), fs::path(part));
            if (e == std::string::npos) break;
            i = e + 1;
        }
    }
    std::error_code ec;
    for (const auto& d : dirs) {
        const fs::path f = d / exe;
        if (fs::is_regular_file(f, ec)) return f.string();
    }
    return "";
}

// True when a path is safe to put inside a quoted command line (our own sandbox paths always are).
inline bool shell_safe_path(const std::string& p) {
    if (p.empty() || p.size() > 500) return false;
    for (unsigned char c : p)
        if (c < 32 || c == '"' || c == '\'' || c == '`' || c == '$' || c == '%' || c == '!' || c == '&' || c == '|' || c == ';' || c == '<' || c == '>') return false;
    return true;
}

// Runs `tesseract <png> stdout` and returns the text (capped at 200 KB). false + err when unavailable or failed.
inline bool ocr_png(const std::string& png_path, std::string& text, std::string& err, const std::string& tesseract_override = "") {
    const std::string bin = tesseract_override.empty() ? find_tesseract() : tesseract_override;
    if (bin.empty()) { err = "Tesseract is not installed (install it to read text from page pictures)"; return false; }
    if (!shell_safe_path(png_path) || !shell_safe_path(bin)) { err = "path not allowed"; return false; }
#if defined(_WIN32)
    const std::string cmd = "\"\"" + bin + "\" \"" + png_path + "\" stdout 2>NUL\"";
    FILE* f = _popen(cmd.c_str(), "rb");
#else
    const std::string cmd = "'" + bin + "' '" + png_path + "' stdout 2>/dev/null";
    FILE* f = popen(cmd.c_str(), "r");
#endif
    if (!f) { err = "could not start Tesseract"; return false; }
    char buf[4096];
    std::size_t n;
    text.clear();
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && text.size() < 200000) text.append(buf, n);
#if defined(_WIN32)
    const int rc = _pclose(f);
#else
    const int rc = pclose(f);
#endif
    if (rc != 0 && text.empty()) { err = "Tesseract could not read the picture"; return false; }
    return true;
}

}  // namespace horeyeus::ai
