// [fix4] pure helpers for the page context menu "Search <engine> for selection" entry (no GTK).
#pragma once
#include <deque>
#include <map>
#include <string>
#include <vector>
#include "search_presets.hpp"
#include "ui_life.hpp"

namespace horeyeus::ui_fix4 {

// The entry is added while the menu is built, when the selected text is not known yet (asking the page would need a nested
// main loop inside WebKit's "context-menu" handler). So the label has no phrase; the text is fetched when the entry is used.
// `custom_url` is the saved search address: a preset (Google, Bing, ...) is stored as "custom" and named by its address.
inline std::string search_selection_generic_label(const std::string& engine, const std::string& custom_url = "") {
    const std::string name = ui_life::search_engine_label(engine);
    return "Search " + (engine == "custom" ? search_presets::label_for(custom_url, name) : name) + " for selection";
}

// The script that reads the page selection when the entry is activated: plain text, cut in the page to 2000 UTF-16 units.
inline const char* selection_js() {
    return "(function(){try{var s=window.getSelection();return s?String(s).slice(0,2000):''}catch(_){return ''}})()";
}

// The search phrase from what the page answered (untrusted): one clean line, at most 200 characters; empty if there is none.
// `fetched` is tried first, then `prefetched` (a copy asked for when the menu opened) in case the selection was cleared since.
inline std::string pick_search_phrase(bool has_fetched, const std::string& fetched, const std::string& prefetched) {
    if (has_fetched) {
        const std::string q = ui_life::clean_selection(fetched);
        if (!q.empty()) return q;
    }
    return ui_life::clean_selection(prefetched);
}

// The perow://act/ route used to answer first (the answer sends the page straight back, which loads the page again) and apply
// the page messages in an idle callback afterwards. The page is then built before the setting is saved, so the start page came
// back with the tip or card it had just hidden. Messages that only change a start-page setting (no view is rebuilt or closed
// by them) are applied before the answer, so the reload sees the new config. All messages of the request must qualify.
inline bool act_applies_before_answer(const std::vector<std::string>& messages) {
    if (messages.empty() || messages.size() > 8) return false;
    for (const std::string& m : messages) {
        const bool show = m.size() <= 64 && m.rfind("cfg_home_show:", 0) == 0;
        const bool pin = m.size() <= 8192 && m.rfind("cfg_home_pin:", 0) == 0;  // own start page tiles
        // Saved sessions: these only change session files, and the page that comes back lists them.
        const bool session = m.size() <= 8192 && (m.rfind("session-rename:", 0) == 0 || m.rfind("session-drop-tab:", 0) == 0 ||
                                                  m.rfind("session-save:", 0) == 0 || m.rfind("session-delete:", 0) == 0);
        if (!show && !pin && !session) return false;
    }
    return true;
}

// Page titles for the history page, kept in MEMORY ONLY for this run of the browser (nothing is written to disk). Bounded: at most
// kMaxEntries addresses (the oldest is dropped first) and kMaxTitleChars characters per title (one clean line).
class HistoryTitles {
public:
    static constexpr size_t kMaxEntries = 5000;
    static constexpr size_t kMaxTitleChars = 200;
    static constexpr size_t kMaxUrlBytes = 4096;

    void set(const std::string& url, const std::string& title) {
        if (url.empty() || url.size() > kMaxUrlBytes) return;
        const std::string clean = ui_life::clean_selection(title, kMaxTitleChars);
        auto it = map_.find(url);
        if (clean.empty()) { if (it != map_.end()) erase(url); return; }
        if (it != map_.end()) { it->second = clean; return; }
        map_[url] = clean;
        order_.push_back(url);
        while (map_.size() > kMaxEntries && !order_.empty()) { map_.erase(order_.front()); order_.pop_front(); }
    }
    std::string get(const std::string& url) const {
        auto it = map_.find(url);
        return it == map_.end() ? std::string() : it->second;
    }
    void erase(const std::string& url) {
        if (!map_.erase(url)) return;
        for (auto it = order_.begin(); it != order_.end(); ++it) if (*it == url) { order_.erase(it); break; }
    }
    // After any history removal: drop the titles of addresses that are no longer in the history list.
    void keep_only(const std::vector<std::string>& urls) {
        if (map_.empty()) return;
        std::map<std::string, bool> keep;
        for (const std::string& u : urls) if (map_.count(u)) keep[u] = true;
        for (auto it = map_.begin(); it != map_.end();) it = keep.count(it->first) ? std::next(it) : map_.erase(it);
        for (auto it = order_.begin(); it != order_.end();) it = map_.count(*it) ? std::next(it) : order_.erase(it);
    }
    size_t size() const { return map_.size(); }

private:
    std::map<std::string, std::string> map_;
    std::deque<std::string> order_;
};

}  // namespace horeyeus::ui_fix4
