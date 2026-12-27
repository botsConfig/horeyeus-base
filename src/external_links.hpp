#pragma once
// Links that another program has to open (mailto:, tel:, magnet: and the like), the web mail choice for email links and
// the Settings card for it. Pure logic, no toolkit calls, so all three ports can compile it and the tests can run it.
// The address handed to another program or to a web mail is always rebuilt and encoded here, never passed on raw.

#include "config.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace horeyeus::external_links {

constexpr size_t kMaxLaunchChars = 4000;   // longest address handed to another program
constexpr size_t kMaxRecipients = 20;      // to, cc and bcc together
constexpr size_t kMaxShownChars = 60;      // the recipient or number in the question
constexpr size_t kMaxShownScheme = 20;
inline constexpr const char* kGmailTemplate = "https://mail.google.com/mail/?extsrc=mailto&url=%s";

enum class Kind { NotExternal, Email, Known, Unknown };

struct Mail {
    std::vector<std::string> to, cc, bcc;
    std::string subject, body;  // body line breaks are '\n'
};

// What a click on such a link does: open the web mail page, ask before starting a program, or only say something.
struct Step {
    enum What { WebMail, Ask, Tell };
    What what = Tell;
    std::string text;  // the question or the message
    std::string url;   // WebMail: the page to open. Ask: the address for the other program.
};

// ==================== SCHEMES ====================
inline bool ascii_alpha(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool ascii_alnum(unsigned char c) { return ascii_alpha(c) || (c >= '0' && c <= '9'); }
inline char ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

inline std::string lower(std::string s) {
    for (char& c : s) c = ascii_lower(c);
    return s;
}

// The scheme in lower case, "" when the text has none. A single letter is a drive ("C:/x"), not a scheme.
inline std::string scheme_of(const std::string& uri) {
    const size_t colon = uri.find(':');
    if (colon == std::string::npos || colon < 2 || !ascii_alpha(static_cast<unsigned char>(uri[0]))) return "";
    for (size_t i = 1; i < colon; ++i) {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        if (!ascii_alnum(c) && c != '+' && c != '-' && c != '.') return "";
    }
    return lower(uri.substr(0, colon));
}

inline Kind kind_of(const std::string& uri) {
    const std::string s = scheme_of(uri);
    if (s.empty()) return Kind::NotExternal;
    // Handled by the browser or by WebKit itself (its PDF viewer and inspector load their own schemes in frames).
    for (const char* own : {"http", "https", "file", "about", "data", "blob", "javascript", "perow", "horeyeus", "prowseir", "go", "goudp",
                            "view-source", "ws", "wss", "resource"})
        if (s == own) return Kind::NotExternal;
    if (s.rfind("webkit", 0) == 0) return Kind::NotExternal;
    if (s == "mailto") return Kind::Email;
    for (const char* k : {"tel", "sms", "magnet", "webcal", "xmpp", "sip", "irc", "ircs", "zoommtg", "msteams", "slack", "tg",
                          "spotify", "steam"})
        if (s == k) return Kind::Known;
    return Kind::Unknown;
}

// ==================== EMAIL LINKS ====================
inline int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = ascii_lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// %XX becomes the byte; '+' stays a plus sign and a broken '%' stays as typed.
inline std::string percent_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex_value(s[i + 1]) >= 0 && hex_value(s[i + 2]) >= 0) {
            out.push_back(static_cast<char>(hex_value(s[i + 1]) * 16 + hex_value(s[i + 2])));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

// Drops control characters; the body keeps tabs and its line breaks (as '\n').
inline std::string without_controls(const std::string& s, bool body) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (body && c == '\r') {
            if (i + 1 >= s.size() || s[i + 1] != '\n') out.push_back('\n');
        } else if (body && (c == '\n' || c == '\t')) {
            out.push_back(static_cast<char>(c));
        } else if (c >= 0x20 && c != 0x7F) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

// Only to, cc, bcc, subject and body are read; everything else (above all attach) is dropped.
inline Mail parse_mailto(const std::string& uri) {
    Mail mail;
    if (kind_of(uri) != Kind::Email) return mail;
    std::string rest = uri.substr(uri.find(':') + 1);
    while (!rest.empty() && rest[0] == '/') rest.erase(0, 1);
    auto add = [](std::vector<std::string>& list, const std::string& raw) {
        const std::string all = without_controls(percent_decode(raw), false);
        size_t at = 0;
        while (at <= all.size()) {
            size_t comma = all.find(',', at);
            if (comma == std::string::npos) comma = all.size();
            const std::string one = all.substr(at, comma - at);
            const size_t a = one.find_first_not_of(' '), b = one.find_last_not_of(' ');
            if (a != std::string::npos) list.push_back(one.substr(a, b - a + 1));
            at = comma + 1;
        }
    };
    const size_t query = rest.find('?');
    add(mail.to, rest.substr(0, query));
    size_t at = query == std::string::npos ? rest.size() : query + 1;
    while (at < rest.size()) {
        size_t amp = rest.find('&', at);
        if (amp == std::string::npos) amp = rest.size();
        const std::string field = rest.substr(at, amp - at);
        at = amp + 1;
        const size_t eq = field.find('=');
        if (eq == std::string::npos) continue;
        const std::string name = lower(percent_decode(field.substr(0, eq)));
        const std::string value = field.substr(eq + 1);
        if (name == "to") add(mail.to, value);
        else if (name == "cc") add(mail.cc, value);
        else if (name == "bcc") add(mail.bcc, value);
        else if (name == "subject") mail.subject = without_controls(percent_decode(value), false);
        else if (name == "body") mail.body = without_controls(percent_decode(value), true);
    }
    return mail;
}

// Every byte that is not an ASCII letter, digit or one of -_.~ (and, for addresses, @) is encoded.
inline std::string encode(const std::string& s, bool keep_at) {
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if (ascii_alnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || (keep_at && c == '@')) {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

// The mailto: address built again from the parsed parts.
inline std::string mailto_uri(const Mail& mail) {
    auto list = [](const std::vector<std::string>& v) {
        std::string out;
        for (const auto& a : v) out += (out.empty() ? "" : ",") + encode(a, true);
        return out;
    };
    std::string out = "mailto:" + list(mail.to);
    char sep = '?';
    auto field = [&](const char* name, const std::string& value) {
        if (value.empty()) return;
        out += sep;
        out += name;
        out += '=';
        out += value;
        sep = '&';
    };
    field("cc", list(mail.cc));
    field("bcc", list(mail.bcc));
    field("subject", encode(mail.subject, true));
    std::string body;
    for (char c : mail.body) {
        if (c == '\n') body += '\r';
        body += c;
    }
    field("body", encode(body, true));
    return out;
}

inline bool too_long(const Mail& mail) {
    return mail.to.size() + mail.cc.size() + mail.bcc.size() > kMaxRecipients || mailto_uri(mail).size() > kMaxLaunchChars;
}

// The web mail page for this message, "" when email links open in the email program (also: no valid own address yet).
inline std::string webmail_url(const std::string& choice, const std::string& custom, const Mail& mail) {
    std::string out;
    if (choice == "gmail") out = kGmailTemplate;
    else if (choice == "custom" && UserConfig::valid_custom_search_url(custom)) out = custom;
    else return "";
    out.replace(out.find("%s"), 2, encode(mailto_uri(mail), false));
    return out;
}

// ==================== HANDING OVER TO ANOTHER PROGRAM ====================
// A known scheme, printable ASCII only, nothing a command line could trip over, and not too long.
inline bool safe_for_launch(const std::string& uri) {
    const Kind kind = kind_of(uri);
    if ((kind != Kind::Email && kind != Kind::Known) || uri.size() > kMaxLaunchChars) return false;
    for (unsigned char c : uri)
        if (c <= 0x20 || c >= 0x7F || c == '"' || c == '\'' || c == '`' || c == '\\' || c == '<' || c == '>') return false;
    return true;
}

// The address for the other program: email links are built again from their parts, the other known kinds get every
// character outside the usual URL ones encoded and lose control characters.
inline std::string launch_uri(const std::string& uri) {
    const Kind kind = kind_of(uri);
    if (kind == Kind::Email) return mailto_uri(parse_mailto(uri));
    if (kind != Kind::Known) return "";
    const std::string plain = ":/?#[]@!$&()*+,;=-._~";
    std::string out = scheme_of(uri) + ":";
    for (size_t i = uri.find(':') + 1; i < uri.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        if (c < 0x20 || c == 0x7F) continue;
        const bool escape = c == '%' && i + 2 < uri.size() && hex_value(uri[i + 1]) >= 0 && hex_value(uri[i + 2]) >= 0;
        if (escape || ascii_alnum(c) || plain.find(static_cast<char>(c)) != std::string::npos) {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

// ==================== TEXTS ====================
// Text from a link as it may stand in the question: valid UTF-8, no control, direction or invisible characters, and at
// most 60 characters.
inline std::string shown_text(const std::string& s) {
    std::vector<std::string> chars;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
        if (n == 0 || i + n > s.size()) { ++i; continue; }
        unsigned long cp = n == 1 ? c : c & (0xFF >> (n + 1));
        bool ok = true;
        for (size_t k = 1; k < n; ++k) {
            const unsigned char d = static_cast<unsigned char>(s[i + k]);
            if ((d & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (!ok || (n == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF))) {
            ++i;
            continue;
        }
        const bool hidden = cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || cp == 0xAD || cp == 0x061C || cp == 0x180E ||
                            (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) ||
                            cp == 0xFEFF || (cp >= 0xFFF9 && cp <= 0xFFFB) || (cp >= 0xE0000 && cp <= 0xE007F);
        if (!hidden) chars.push_back(s.substr(i, n));
        i += n;
    }
    const bool cut = chars.size() > kMaxShownChars;
    if (cut) chars.resize(kMaxShownChars - 1);
    std::string out;
    for (const auto& ch : chars) out += ch;
    if (cut) out += "\xE2\x80\xA6";
    return out;
}

// The question for the bar at the bottom of the window; "" for a link that is not opened.
inline std::string question_text(const std::string& uri, bool tor) {
    const Kind kind = kind_of(uri);
    if (kind != Kind::Email && kind != Kind::Known) return "";
    const std::string s = scheme_of(uri);
    std::string q;
    if (kind == Kind::Email) {
        const Mail mail = parse_mailto(uri);
        const size_t count = mail.to.size() + mail.cc.size() + mail.bcc.size();
        const std::string first = !mail.to.empty() ? mail.to[0] : !mail.cc.empty() ? mail.cc[0] : !mail.bcc.empty() ? mail.bcc[0] : "";
        const std::string who = shown_text(first);
        if (who.empty()) q = "Write an email in your email program?";
        else q = "Write an email to " + who + (count > 1 ? " and " + std::to_string(count - 1) + " more" : std::string()) +
                 " in your email program?";
    } else if (s == "tel" || s == "sms") {
        std::string number = uri.substr(uri.find(':') + 1);
        while (!number.empty() && number[0] == '/') number.erase(0, 1);
        number = shown_text(percent_decode(number.substr(0, number.find_first_of("?;"))));
        q = "Call or text " + (number.empty() ? std::string("a number") : number) + " in your phone program?";
    } else if (s == "magnet") {
        q = "Open this download link in your torrent program?";
    } else if (s == "webcal") {
        q = "Add this calendar in your calendar program?";
    } else if (s == "xmpp" || s == "sip" || s == "irc" || s == "ircs") {
        q = "Open this chat or call link in another program?";
    } else {
        const char* name = s == "zoommtg" ? "Zoom" : s == "msteams" ? "Microsoft Teams" : s == "slack" ? "Slack"
                           : s == "tg" ? "Telegram" : s == "spotify" ? "Spotify" : "Steam";
        q = std::string("Open this link in the ") + name + " program?";
    }
    if (tor) q += " That program does not use Tor.";
    return q;
}

// What a click on this link does, with the saved choice for email links.
inline Step plan(const std::string& uri, const std::string& choice, const std::string& custom, bool tor) {
    Step step;
    const Kind kind = kind_of(uri);
    if (kind == Kind::NotExternal) return step;
    if (kind == Kind::Unknown) {
        std::string s = scheme_of(uri);
        if (s.size() > kMaxShownScheme) s.resize(kMaxShownScheme);
        step.text = "This link needs a program PEROW does not know (" + s + ":). Nothing was opened.";
        return step;
    }
    if (kind == Kind::Email) {
        const Mail mail = parse_mailto(uri);
        if (too_long(mail)) {
            step.text = "This email link is too long. Nothing was opened.";
            return step;
        }
        step.url = webmail_url(choice, custom, mail);
        if (!step.url.empty()) {
            step.what = Step::WebMail;
            return step;
        }
    }
    step.url = launch_uri(uri);
    if (!safe_for_launch(step.url)) {
        step.url.clear();
        step.text = "This link is too long. Nothing was opened.";
        return step;
    }
    step.what = Step::Ask;
    step.text = question_text(uri, tor);
    return step;
}

// ==================== SETTING ====================
// The page message "cfg_email_links:<value>": program, gmail, custom or custom=<address>. False = nothing changed.
inline bool apply_choice(const std::string& value, std::string& choice, std::string& url) {
    if (value == "program" || value == "gmail") {
        choice = value;
        return true;
    }
    if (value == "custom") {
        if (!UserConfig::valid_custom_search_url(url)) return false;
        choice = value;
        return true;
    }
    if (value.rfind("custom=", 0) != 0 || !UserConfig::valid_custom_search_url(value.substr(7))) return false;
    url = value.substr(7);
    choice = "custom";
    return true;
}

inline std::string attribute_text(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out.push_back(c);
    }
    return out;
}

// The card "Email links" of Settings > Tabs and browsing, WITHOUT its closing </div> (the settings page builder's next
// "</div>" closes it). Uses post(), flashSaved() and csProblem() of the settings page.
inline std::string card_html(const UserConfig& cfg, const std::string& heading) {
    const std::string choice = cfg.email_links == "gmail" || cfg.email_links == "custom" ? cfg.email_links : "program";
    const std::string url = UserConfig::valid_custom_search_url(cfg.email_links_url) ? cfg.email_links_url : std::string();
    auto option = [&](const char* value, const char* label) {
        return "<option value=\"" + std::string(value) + "\"" + (choice == value ? " selected" : "") + ">" + label + "</option>";
    };
    const std::string no_address = "Save an address first. Until then, email links open in your email program.";
    std::string o = "<div class=\"card\" id=\"email-links\" data-keywords=\"email mail mailto links gmail web mail program\">" +
                    heading +
                    "<div class=\"row art-row\" data-keywords=\"email mail mailto links open gmail web mail program default\">"
                    "<div><span class=\"row-title\">Open email links in</span>"
                    "<span class=\"row-desc\">A click on an email address starts a new message there.</span></div>"
                    "<div class=\"row-ctl\"><select class=\"ctl-mid\" id=\"el-choice\" aria-label=\"Open email links in\">" +
                    option("program", "My email program") + option("gmail", "Gmail") + option("custom", "Another web mail") +
                    "</select></div>"
                    "<div id=\"el-own\" style=\"flex:1 1 100%\"" + (choice == "custom" ? "" : " hidden") + ">"
                    "<label for=\"el-url\" style=\"display:block;margin-bottom:4px\">Web mail address</label>"
                    "<div style=\"display:flex;gap:8px;align-items:center\">"
                    "<input id=\"el-url\" type=\"url\" spellcheck=\"false\" autocomplete=\"off\" style=\"flex:1;min-width:0\" "
                    "placeholder=\"https://mail.example.com/compose?to=%s\" aria-describedby=\"el-help el-msg\" value=\"" +
                    attribute_text(url) + "\">"
                    "<button type=\"button\" class=\"btn\" id=\"el-save\">Save</button></div>"
                    "<p class=\"muted\" id=\"el-help\" style=\"margin:4px 0 0;font-size:12px\">The address must start with https:// "
                    "and contain %s once. The email link goes there.</p>"
                    "<p id=\"el-msg\" role=\"status\" aria-live=\"polite\" style=\"margin:4px 0 0;font-size:13px\">" +
                    (choice == "custom" && url.empty() ? no_address : std::string()) + "</p></div></div>";
    o += "<script>(function(){"
         "var s=document.getElementById('el-choice'),o=document.getElementById('el-own'),u=document.getElementById('el-url'),"
         "m=document.getElementById('el-msg'),saved=u.value,used=s.value;if(used==='custom'&&!saved)used='program';"
         "function say(t,bad){m.textContent=t;m.style.color=bad?'var(--danger)':'';"
         "if(bad)u.setAttribute('aria-invalid','true');else u.removeAttribute('aria-invalid');}"
         "s.addEventListener('change',function(){var v=s.value;o.hidden=v!=='custom';say('');"
         "if(v!=='custom'){used=v;post('cfg_email_links:'+v);flashSaved();return;}"
         "if(saved){used=v;post('cfg_email_links:custom='+saved);flashSaved();return;}"
         "u.focus();say('Save an address first. Until then, email links open in '+(used==='gmail'?'Gmail':'your email program')+'.');});"
         "function save(){var v=u.value.trim(),p=v?csProblem(v):'Enter an address.';if(p){say(p,true);u.focus();return;}"
         "saved=v;used='custom';say('');post('cfg_email_links:custom='+v);flashSaved();}"
         "document.getElementById('el-save').addEventListener('click',save);"
         "u.addEventListener('keydown',function(e){if(e.key==='Enter'){e.preventDefault();save();}});"
         "})();</script>";
    return o;
}

}  // namespace horeyeus::external_links
