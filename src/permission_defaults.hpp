// "Never ask me for this": kinds of permission refused for every website without asking.
// Pure C++, header-only. There is no "allow everything": the stored text only ever names refused kinds, so a broken or
// unknown value means "ask". config.hpp includes this file, so this file must not include config.hpp or a page builder.
#pragma once

#include "site_prefs.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::permission_defaults {

// The names used in site_prefs.hpp, in the order they are stored.
inline constexpr const char* kKinds[] = {"camera", "microphone", "location", "notifications"};

// "Location , bogus,location" -> "location": the refused kinds only, known names, no repeats, fixed order.
inline std::string sanitize(const std::string& text) {
    std::vector<std::string> named;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t comma = text.find(',', pos);
        if (comma == std::string::npos) comma = text.size();
        std::string word;
        for (std::size_t i = pos; i < comma; ++i) word += site_prefs_detail::lower(text[i]);
        const std::size_t b = word.find_first_not_of(" \t\r\n"), e = word.find_last_not_of(" \t\r\n");
        if (b != std::string::npos) named.push_back(word.substr(b, e - b + 1));
        pos = comma + 1;
    }
    std::string out;
    for (const char* kind : kKinds) {
        for (const auto& w : named) {
            if (w != kind) continue;
            if (!out.empty()) out += ',';
            out += kind;
            break;
        }
    }
    return out;
}

inline bool blocked(const std::string& text, const std::string& kind) {
    const std::string list = ',' + sanitize(text) + ',';
    return !kind.empty() && kind.find(',') == std::string::npos && list.find(',' + kind + ',') != std::string::npos;
}

// value is "ask" or "block". Anything else, "allow" included, changes nothing and returns false.
inline bool set(std::string& text, const std::string& kind, const std::string& value) {
    bool known = false;
    for (const char* k : kKinds)
        if (kind == k) known = true;
    if (!known || (value != "ask" && value != "block")) return false;
    std::string next;
    for (const char* k : kKinds) {
        const bool on = kind == k ? value == "block" : blocked(text, k);
        if (!on) continue;
        if (!next.empty()) next += ',';
        next += k;
    }
    text = next;
    return true;
}

// True when a request has to be refused because of these settings. site_answers holds the site's own stored choice for
// each entry of kinds (all Ask in an isolated tab). A site's own Allow counts more than "never". A site's own Block is
// left to the per-site path, which refuses it without a message.
inline bool refuse(const std::vector<std::string>& kinds, const std::vector<Perm>& site_answers, const std::string& text) {
    bool hit = false;
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        const Perm own = i < site_answers.size() ? site_answers[i] : Perm::Ask;
        if (own == Perm::Block) return false;
        if (own != Perm::Allow && blocked(text, kinds[i])) hit = true;
    }
    return hit;
}

// what is the verb phrase of the question bar ("use your camera", "show notifications"). An empty host (isolated tab)
// reads "A site".
inline std::string notice_text(const std::string& host, const std::string& what) {
    const std::string asked = what == "use your location" ? "asked for your location" : "asked to " + what;
    return (host.empty() ? std::string("A site") : host) + " " + asked + ". Refused by your settings.";
}

// The card on Settings > Privacy and security. The page builder passes its heading and its row and drop-down makers
// (settings_row, settings_choice), so the card looks like every other one.
template <class Config, class Row, class Choice>
std::string card_html(const Config& cfg, const std::string& heading, Row row, Choice choice) {
    struct Line { const char* kind; const char* title; const char* desc; const char* keywords; };
    static const Line kLines[] = {
        {"notifications", "Notifications", "Messages from websites on your desktop", "notifications push messages never ask permission sites"},
        {"location", "Location", "Where you are", "location position gps never ask permission sites"},
        {"camera", "Camera", "Video from your camera", "camera video webcam never ask permission sites"},
        {"microphone", "Microphone", "Sound from your microphone", "microphone sound audio never ask permission sites"}};
    // onchange stops here: the section's "Applies to pages you load from now on" hint does not fit these choices.
    std::string o = "<div class=\"card\" id=\"site-asks\" data-keywords=\"permissions ask notifications location camera microphone\" "
                    "onchange=\"event.stopPropagation()\">" +
                    heading +
                    "<p class=\"muted\">Refuse a question from all websites at once. Allowing is always decided site by site.</p>"
                    "<style>#site-asks select{width:260px;max-width:100%}</style>";
    for (const Line& line : kLines) {
        const std::string kind = line.kind;
        const std::vector<std::pair<std::string, std::string>> options = {{kind + "=ask", "Ask me each time"},
                                                                          {kind + "=block", "Never: refuse without asking"}};
        o += row(line.title, line.desc, line.keywords,
                 choice("cfg_perm_default", kind + (blocked(cfg.permission_defaults, kind) ? "=block" : "=ask"), options, line.title));
    }
    o += row("Exceptions for single sites", "Sites you allowed or blocked on their own. They count more than the choices above.",
             "exceptions site settings allow block", "<a class=\"btn\" href=\"perow://site-settings/\">Open site settings</a>");
    return o + "</div>";
}

}  // namespace horeyeus::permission_defaults
