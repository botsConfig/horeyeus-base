#pragma once

#include "config.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// Local-only engagement stats for the home page (by roman a. s. arco). No network. File: <data_root_dir>/engagement.ini

namespace horeyeus {

// ==================== STATS AND DAY COUNTING ====================
struct EngagementStats {
    int last_day = 0;         // YYYYMMDD of the last day Prowseir was used (local time)
    int current_streak = 0;
    int best_streak = 0;
    int days_used = 0;
    long long pages_total = 0;
    int pages_today = 0;
    std::vector<int> recent_days; // YYYYMMDD values inside the last 7 days
};

inline std::string engagement_path(const std::string& data_dir = UserConfig::data_root_dir()) {
    return (std::filesystem::path(data_dir) / "engagement.ini").string();
}

// Local calendar day as YYYYMMDD.
inline int engagement_day_key(std::time_t t) {
    std::tm tm_local{};
#ifdef _WIN32
    localtime_s(&tm_local, &t);
#else
    localtime_r(&t, &tm_local);
#endif
    return (tm_local.tm_year + 1900) * 10000 + (tm_local.tm_mon + 1) * 100 + tm_local.tm_mday;
}

// Days since 1970-01-01 for a YYYYMMDD key (Howard Hinnant's days_from_civil).
inline long engagement_day_number(int key) {
    long y = key / 10000;
    const long m = key / 100 % 100;
    const long d = key % 100;
    y -= m <= 2 ? 1 : 0;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

inline int engagement_days_between(int a, int b) {
    return static_cast<int>(engagement_day_number(b) - engagement_day_number(a));
}

inline void engagement_mark_day(EngagementStats& s, int today) {
    if (s.last_day == today) return;
    if (s.last_day != 0 && engagement_days_between(s.last_day, today) == 1) {
        ++s.current_streak;
    } else {
        s.current_streak = 1;
    }
    s.best_streak = std::max(s.best_streak, s.current_streak);
    ++s.days_used;
    s.pages_today = 0;
    s.last_day = today;
    s.recent_days.push_back(today);
    s.recent_days.erase(std::remove_if(s.recent_days.begin(), s.recent_days.end(),
                                       [today](int d) {
                                           const int gap = engagement_days_between(d, today);
                                           return gap > 6 || gap < 0;
                                       }),
                        s.recent_days.end());
}

inline void engagement_record_page(EngagementStats& s, int today) {
    engagement_mark_day(s, today);
    ++s.pages_today;
    ++s.pages_total;
}

inline int engagement_week_count(const EngagementStats& s, int today) {
    int count = 0;
    for (int d : s.recent_days) {
        const int gap = engagement_days_between(d, today);
        if (gap >= 0 && gap <= 6) ++count;
    }
    return count;
}

inline int engagement_next_milestone(int streak) {
    static const int kMilestones[] = {3, 7, 14, 30, 60, 100, 365};
    for (int m : kMilestones) {
        if (m > streak) return m;
    }
    return 365;
}

// ==================== LOAD AND SAVE ====================
namespace engagement_detail {

inline long long parse_count(const std::string& text) {
    try {
        const long long v = std::stoll(text);
        return v < 0 ? 0 : v;
    } catch (...) {
        return 0;
    }
}

} // namespace engagement_detail

inline EngagementStats load_engagement(const std::string& path) {
    EngagementStats s;
    std::ifstream in(path);
    if (!in) return s;

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);

        if (key == "last_day") {
            s.last_day = static_cast<int>(engagement_detail::parse_count(value));
        } else if (key == "current_streak") {
            s.current_streak = static_cast<int>(engagement_detail::parse_count(value));
        } else if (key == "best_streak") {
            s.best_streak = static_cast<int>(engagement_detail::parse_count(value));
        } else if (key == "days_used") {
            s.days_used = static_cast<int>(engagement_detail::parse_count(value));
        } else if (key == "pages_total") {
            s.pages_total = engagement_detail::parse_count(value);
        } else if (key == "pages_today") {
            s.pages_today = static_cast<int>(engagement_detail::parse_count(value));
        } else if (key == "recent_days") {
            s.recent_days.clear();
            std::istringstream parts(value);
            std::string item;
            while (std::getline(parts, item, ',')) {
                if (item.empty()) continue;
                s.recent_days.push_back(static_cast<int>(engagement_detail::parse_count(item)));
            }
        }
    }
    return s;
}

inline void save_engagement(const EngagementStats& s, const std::string& path) {
    std::error_code ec;
    const std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);

    std::ofstream out(path, std::ios::trunc);
    if (!out) return;
    out << "# Prowseir local stats (this computer only)\n";
    out << "last_day=" << s.last_day << "\n";
    out << "current_streak=" << s.current_streak << "\n";
    out << "best_streak=" << s.best_streak << "\n";
    out << "days_used=" << s.days_used << "\n";
    out << "pages_total=" << s.pages_total << "\n";
    out << "pages_today=" << s.pages_today << "\n";
    out << "recent_days=";
    for (size_t i = 0; i < s.recent_days.size(); ++i) {
        if (i) out << ",";
        out << s.recent_days[i];
    }
    out << "\n";
}

// ==================== BADGES ====================
struct EngagementBadge {
    const char* id;
    const char* title;
    const char* rule;
};

inline const std::vector<EngagementBadge>& engagement_badges() {
    static const std::vector<EngagementBadge> kBadges = {
        {"first_day", "First day", "Use Prowseir on one day"},
        {"streak3", "Three in a row", "Use Prowseir 3 days in a row"},
        {"streak7", "Week strong", "Use Prowseir 7 days in a row"},
        {"streak30", "Month strong", "Use Prowseir 30 days in a row"},
        {"days30", "Regular", "Use Prowseir on 30 days"},
        {"pages100", "Explorer", "Visit 100 pages"},
        {"bookmarks10", "Collector", "Save 10 bookmarks"},
        {"make_it_yours", "Made it yours", "Turn on an extension or pick your own colours"},
    };
    return kBadges;
}

inline bool engagement_badge_earned(const std::string& id, const EngagementStats& s, size_t bookmarks,
                                    size_t exts_on, bool custom_colours) {
    if (id == "first_day") return s.days_used >= 1;
    if (id == "streak3") return s.best_streak >= 3;
    if (id == "streak7") return s.best_streak >= 7;
    if (id == "streak30") return s.best_streak >= 30;
    if (id == "days30") return s.days_used >= 30;
    if (id == "pages100") return s.pages_total >= 100;
    if (id == "bookmarks10") return bookmarks >= 10;
    if (id == "make_it_yours") return exts_on >= 1 || custom_colours;
    return false;
}

// True only on the day the badge was earned (the home page shows a "New" tag for it).
inline bool engagement_badge_new(const std::string& id, const EngagementStats& s, int today) {
    if (s.last_day != today) return false;
    if (id == "first_day") return s.days_used == 1;
    if (id == "streak3") return s.current_streak == 3 && s.best_streak == 3;
    if (id == "streak7") return s.current_streak == 7 && s.best_streak == 7;
    if (id == "streak30") return s.current_streak == 30 && s.best_streak == 30;
    if (id == "days30") return s.days_used == 30;
    return false;
}

// ==================== PAGE AND HOME HOOKS FOR THE PORTS ====================
// Port hooks: page count after a committed/finished top-level load, day mark on home render. Local file only.
inline bool engagement_counts_url(const std::string& u) {
    return u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0;
}

inline void engagement_note_page(const UserConfig& cfg, const std::string& url, const std::string& path = engagement_path()) {
    if (!cfg.engagement_badges_enabled || cfg.tor_whole_browser || !engagement_counts_url(url)) return;
    EngagementStats s = load_engagement(path);
    engagement_record_page(s, engagement_day_key(std::time(nullptr)));
    save_engagement(s, path);
}

inline EngagementStats engagement_open_home(const UserConfig& cfg, const std::string& path = engagement_path()) {
    EngagementStats s = load_engagement(path);
    if (cfg.engagement_badges_enabled && !cfg.tor_whole_browser) {
        engagement_mark_day(s, engagement_day_key(std::time(nullptr)));
        save_engagement(s, path);
    }
    return s;
}

} // namespace horeyeus
