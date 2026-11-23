#pragma once

#include "platform.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace prowseir {

inline std::string url_encode(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out += "%20";
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

enum class ThemeMode {
    DarkObsidian = 0,      // Balanced high-contrast obsidian (#090B10 + #FFFFFF + #FFD400)
    PureBlack = 1,         // Pure OLED black (#000000 + #FFFFFF + #FFD400)
    HighContrastLight = 2, // Crisp high-contrast daylight (#F8F9FA + #0A0A0A + #B86B00)
    CyberpunkNeon = 3,     // Midnight violet/black (#07040F + #00F0FF + #FF2A85)
    SolarizedDark = 4,     // Deep Solarized teal (#002B36 + #FDF6E3 + #B58900)
    EmeraldMatrix = 5,     // Terminal phosphor green (#040A06 + #D8FFE4 + #00FF66)
    CrimsonHorus = 6       // Royal Horus crimson & gold (#0D0507 + #FFF5F5 + #FF3355)
};

struct ThemePalette {
    std::string bg;
    std::string bar;
    std::string panel;
    std::string card;
    std::string fg;
    std::string muted;
    std::string border;
    std::string strong;
    std::string accent;
    std::string accent_fg;
    std::string ok;
    std::string info;
    std::string danger;
    bool is_light = false;
};

struct UserConfig {
    ThemeMode theme = ThemeMode::DarkObsidian;
    std::string search_engine = "ddg"; // ddg | wikipedia | scholar | brave | startpage
    double default_zoom = 1.0;
    bool strict_tracker_block_on_start = false;
    bool allow_popups = true;
    bool vim_mode_enabled = false;
    std::string homepage = "prowseir://home/";
    std::string extensions_store_url = "https://prowseir.prowseir.workers.dev/extensions";
    std::string forum_url = "https://prowseir.prowseir.workers.dev/forum";

    std::string config_path() const {
        return (std::filesystem::path(data_root_dir()) / "config.ini").string();
    }

    std::string extensions_dir() const {
        return (std::filesystem::path(data_root_dir()) / "extensions").string();
    }

    static std::string data_root_dir() {
        return platform::user_data_dir("prowseir-base");
    }

    static const std::vector<std::pair<std::string, std::string>>& all_themes() {
        static const std::vector<std::pair<std::string, std::string>> kThemes = {
            {"obsidian", "Obsidian"},
            {"oled", "OLED Black"},
            {"light", "Daylight"},
            {"cyberpunk", "Cyberpunk"},
            {"solarized", "Solarized"},
            {"emerald", "Emerald"},
            {"crimson", "Crimson Horus"}
        };
        return kThemes;
    }

    std::string theme_name() const {
        switch (theme) {
            case ThemeMode::DarkObsidian: return "obsidian";
            case ThemeMode::PureBlack: return "oled";
            case ThemeMode::HighContrastLight: return "light";
            case ThemeMode::CyberpunkNeon: return "cyberpunk";
            case ThemeMode::SolarizedDark: return "solarized";
            case ThemeMode::EmeraldMatrix: return "emerald";
            case ThemeMode::CrimsonHorus: return "crimson";
        }
        return "obsidian";
    }

    void set_theme_by_name(const std::string& n) {
        if (n == "oled" || n == "black") theme = ThemeMode::PureBlack;
        else if (n == "light" || n == "daylight") theme = ThemeMode::HighContrastLight;
        else if (n == "cyberpunk" || n == "neon") theme = ThemeMode::CyberpunkNeon;
        else if (n == "solarized" || n == "teal") theme = ThemeMode::SolarizedDark;
        else if (n == "emerald" || n == "matrix" || n == "green") theme = ThemeMode::EmeraldMatrix;
        else if (n == "crimson" || n == "horus" || n == "red") theme = ThemeMode::CrimsonHorus;
        else theme = ThemeMode::DarkObsidian;
    }

    void cycle_theme() {
        int next = (static_cast<int>(theme) + 1) % 7;
        theme = static_cast<ThemeMode>(next);
    }

    ThemePalette palette() const {
        switch (theme) {
            case ThemeMode::PureBlack:
                return {"#000000", "#080808", "#050505", "#000000", "#FFFFFF", "#BBBBBB",
                        "#444444", "#FFFFFF", "#FFD400", "#000000", "#00FFAA", "#00D4FF", "#FF4444", false};
            case ThemeMode::HighContrastLight:
                return {"#F8F9FA", "#FFFFFF", "#F0F2F5", "#FFFFFF", "#0A0A0A", "#444B59",
                        "#1A1A1A", "#000000", "#B86B00", "#FFFFFF", "#006B4B", "#0055AA", "#C61A1A", true};
            case ThemeMode::CyberpunkNeon:
                return {"#07040F", "#120924", "#0D061A", "#160B2C", "#F4EEFF", "#B8A4E0",
                        "#3D1F6D", "#00F0FF", "#00F0FF", "#000000", "#00FF9D", "#FF2A85", "#FF2A85", false};
            case ThemeMode::SolarizedDark:
                return {"#002B36", "#073642", "#04232C", "#073642", "#FDF6E3", "#93A1A1",
                        "#2A5B68", "#EEE8D5", "#B58900", "#000000", "#2AA198", "#268BD2", "#DC322F", false};
            case ThemeMode::EmeraldMatrix:
                return {"#040A06", "#09160E", "#061009", "#0B1B11", "#D8FFE4", "#7BC293",
                        "#1D472B", "#00FF66", "#00FF66", "#000000", "#00E5A8", "#55FFAA", "#FF4D4D", false};
            case ThemeMode::CrimsonHorus:
                return {"#0D0507", "#180A0E", "#12070A", "#1D0C11", "#FFF5F5", "#D1A3AE",
                        "#4D1D29", "#FFD400", "#FF3355", "#FFFFFF", "#FFD400", "#FF884D", "#FF3333", false};
            case ThemeMode::DarkObsidian:
            default:
                return {"#090B10", "#11141C", "#0D1017", "#131722", "#FFFFFF", "#B6BFCC",
                        "#353E52", "#FFFFFF", "#FFD400", "#000000", "#00E5A8", "#00D4FF", "#FF4D4D", false};
        }
    }

    std::string search_url_for(const std::string& encoded_query) const {
        if (search_engine == "wikipedia" || search_engine == "wiki") {
            return "https://en.wikipedia.org/w/index.php?search=" + encoded_query;
        }
        if (search_engine == "scholar") {
            return "https://scholar.google.com/scholar?q=" + encoded_query;
        }
        if (search_engine == "brave") {
            return "https://search.brave.com/search?q=" + encoded_query;
        }
        if (search_engine == "startpage") {
            return "https://www.startpage.com/sp/search?query=" + encoded_query;
        }
        return "https://duckduckgo.com/?q=" + encoded_query;
    }

    void import_config_text(const std::string& text) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            if (k == "theme") set_theme_by_name(v);
            else if (k == "search_engine" && !v.empty()) search_engine = v;
            else if (k == "default_zoom") {
                try { default_zoom = std::stod(v); } catch (...) {}
                if (default_zoom < 0.5 || default_zoom > 2.5) default_zoom = 1.0;
            } else if (k == "strict_tracker_block_on_start") {
                strict_tracker_block_on_start = (v == "1" || v == "true");
            } else if (k == "allow_popups") {
                allow_popups = (v == "1" || v == "true");
            } else if (k == "vim_mode_enabled") {
                vim_mode_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "homepage" && !v.empty()) {
                homepage = v;
            } else if (k == "extensions_store_url" && !v.empty()) {
                extensions_store_url = v;
            } else if (k == "forum_url" && !v.empty()) {
                forum_url = v;
            }
        }
    }

    std::string export_config_text() const {
        std::ostringstream out;
        out << "# PROWSEIR BASE Config Export (by roman a. s. arco)\n"
            << "theme=" << theme_name() << "\n"
            << "search_engine=" << search_engine << "\n"
            << "default_zoom=" << default_zoom << "\n"
            << "strict_tracker_block_on_start=" << (strict_tracker_block_on_start ? "1" : "0") << "\n"
            << "allow_popups=" << (allow_popups ? "1" : "0") << "\n"
            << "vim_mode_enabled=" << (vim_mode_enabled ? "1" : "0") << "\n"
            << "homepage=" << homepage << "\n"
            << "extensions_store_url=" << extensions_store_url << "\n"
            << "forum_url=" << forum_url << "\n";
        return out.str();
    }

    std::string export_config_to_file(const std::string& override_dir = "") const {
        std::error_code ec;
        std::filesystem::path dir = override_dir.empty()
            ? (std::filesystem::path(data_root_dir()) / "exports")
            : std::filesystem::path(override_dir);
        std::filesystem::create_directories(dir, ec);
        std::filesystem::path out_path = dir / ("prowseir-base-config-" + std::to_string(static_cast<long long>(std::time(nullptr))) + ".ini");
        std::ofstream out(out_path, std::ios::trunc);
        out << export_config_text();
        return out_path.string();
    }

    void load(const std::string& override_path = "") {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::ifstream in(p);
        if (!in) return;
        std::ostringstream ss;
        ss << in.rdbuf();
        import_config_text(ss.str());
    }

    void save(const std::string& override_path = "") const {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(p).parent_path(), ec);
        std::ofstream out(p, std::ios::trunc);
        out << "theme=" << theme_name() << "\n"
            << "search_engine=" << search_engine << "\n"
            << "default_zoom=" << default_zoom << "\n"
            << "strict_tracker_block_on_start=" << (strict_tracker_block_on_start ? "1" : "0") << "\n"
            << "allow_popups=" << (allow_popups ? "1" : "0") << "\n"
            << "vim_mode_enabled=" << (vim_mode_enabled ? "1" : "0") << "\n"
            << "homepage=" << homepage << "\n"
            << "extensions_store_url=" << extensions_store_url << "\n"
            << "forum_url=" << forum_url << "\n";
    }
};

} // namespace prowseir
