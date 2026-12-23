#!/usr/bin/env python3
"""Generate src/page_art.hpp from the HOREYEUS-VISUAL-KIT artwork.

Usage (from anywhere):
    python3 -I scripts/gen_page_art.py [--kit DIR] [--out FILE]

Defaults: DIR = <repo>/HOREYEUS-VISUAL-KIT, FILE = <repo>/src/page_art.hpp.

Each SVG is minified (XML declaration, comments, <title>/<desc> and the
whitespace between tags are removed) and embedded as a raw string literal.
Empty-state and error artwork only embeds the dark file when the light file
is exactly the dark file with #49376c swapped for #eee7ff; the header then
derives the light variant at runtime. Otherwise both files are embedded.
Names starting with "icon/" embed only the dark file, rewritten as an inline
line icon: stroke #eee7ff becomes currentColor and the root tag gets class "ki".
Kit files are read from <kit>/<folder>/<variant>/<stem>.svg, or from
<kit>/<folder>/<stem>.svg when the folder has no variant subfolders.
"""

import argparse
import os
import re
import sys
import xml.etree.ElementTree as ET

SWAP_FROM = "#49376c"
SWAP_TO = "#eee7ff"

# (name, kit folder, file stem, derive light when possible)
ENTRIES = [
    ("empty/bookmarks", "05-empty-states", "bookmarks", True),
    ("empty/downloads", "05-empty-states", "downloads", True),
    ("empty/history", "05-empty-states", "history", True),
    ("empty/search", "05-empty-states", "search", True),
    ("error/offline", "04-error-pages", "offline", True),
    ("error/not-found", "04-error-pages", "not-found", True),
    ("error/timeout", "04-error-pages", "timeout", True),
    ("error/certificate", "04-error-pages", "certificate", True),
    ("error/server", "04-error-pages", "server", True),
    ("welcome/hello", "06-onboarding", "hello", False),
    ("scene/orbit", "07-backgrounds", "orbit", False),
    ("scene/daydream", "07-backgrounds", "daydream", False),
    ("scene/tidal", "07-backgrounds", "tidal", False),
    ("scene/eclipse", "07-backgrounds", "eclipse", False),
    ("scene/sunrise", "07-backgrounds", "sunrise", False),
    ("mascot/saved", "01-mascot", "saved", True),
    ("mascot/delighted", "01-mascot", "delighted", True),
    ("mascot/searching", "01-mascot", "searching", True),
    ("mascot/reading", "01-mascot", "reading", True),
    ("mascot/welcome", "01-mascot", "welcome", True),
    ("mascot/connected", "01-mascot", "connected", True),
    ("mascot/wink", "01-mascot", "wink", True),
    ("mascot/private", "01-mascot", "private", True),
    ("mascot/inspired", "01-mascot", "inspired", True),
    ("mascot/exploring", "01-mascot", "exploring", True),
    ("mascot/chatting", "01-mascot", "chatting", True),
    ("mascot/focused", "01-mascot", "focused", True),
    ("mascot/browsing", "01-mascot", "browsing", True),
    ("mascot/puzzled", "01-mascot", "puzzled", True),
    ("mascot/listening", "01-mascot", "listening", True),
    ("mascot/amazed", "01-mascot", "amazed", True),
    ("mascot/asleep", "01-mascot", "asleep", True),
    ("empty/reading", "05-empty-states", "reading", True),
    ("empty/extensions", "05-empty-states", "extensions", True),
    ("empty/messages", "05-empty-states", "messages", True),
    ("empty/passwords", "05-empty-states", "passwords", True),
    ("error/blocked", "04-error-pages", "blocked", True),
    ("error/disconnected", "04-error-pages", "disconnected", True),
    ("privacy/secure", "09-privacy-security", "secure", True),
    ("privacy/protected", "09-privacy-security", "protected", True),
    ("privacy/hidden", "09-privacy-security", "hidden", True),
    ("privacy/identity", "09-privacy-security", "identity", True),
    ("welcome/customise", "06-onboarding", "customise", False),
    ("welcome/discover", "06-onboarding", "discover", False),
    ("welcome/protect", "06-onboarding", "protect", False),
    ("badge/sun", "11-badges", "sun", True),
    ("badge/star", "11-badges", "star", True),
    ("badge/shield", "11-badges", "shield", True),
    ("badge/moon", "11-badges", "moon", True),
    ("badge/check", "11-badges", "check", True),
    ("badge/globe", "11-badges", "globe", True),
    ("badge/book-open", "11-badges", "book-open", True),
    ("badge/wand", "11-badges", "wand", True),
    ("drift/chat", "10-driftline", "chat", True),
    ("drift/account", "10-driftline", "account", True),
    ("drift/share", "10-driftline", "share", True),
    ("drift/welcome", "volume-03", "bubblegum-mix", True),
    ("deco/sparkle", "08-decorations", "sparkle", True),
    ("icon/launch", "03-settings-icons", "launch", True),
    ("icon/history", "03-settings-icons", "history", True),
    ("icon/sync", "03-settings-icons", "sync", True),
    ("icon/moon", "03-settings-icons", "moon", True),
    ("icon/wand", "03-settings-icons", "wand", True),
    ("icon/focus", "03-settings-icons", "focus", True),
    ("icon/display", "03-settings-icons", "display", True),
    ("icon/flag", "03-settings-icons", "flag", True),
    ("icon/type", "03-settings-icons", "type", True),
    ("icon/eye", "03-settings-icons", "eye", True),
    ("icon/sun", "03-settings-icons", "sun", True),
    ("icon/mail", "03-settings-icons", "mail", True),
    ("icon/blocked", "03-settings-icons", "blocked", True),
    ("icon/filter", "03-settings-icons", "filter", True),
    ("icon/location", "03-settings-icons", "location", True),
    ("icon/storage", "03-settings-icons", "storage", True),
    ("icon/layers", "03-settings-icons", "layers", True),
    ("icon/camera", "03-settings-icons", "camera", True),
    ("icon/code", "03-settings-icons", "code", True),
    ("icon/account", "03-settings-icons", "account", True),
    ("icon/cloud", "03-settings-icons", "cloud", True),
    ("icon/power", "03-settings-icons", "power", True),
    ("icon/keyboard", "03-settings-icons", "keyboard", True),
    ("icon/speed", "03-settings-icons", "speed", True),
    ("icon/network", "03-settings-icons", "network", True),
    ("icon/archive", "03-settings-icons", "archive", True),
]

# line drawing of the 01-mascot figure; #010203 is replaced by the theme colour
# Black fills inside the mask hide lines that lie behind other shapes.
OUTLINE_SVG = r'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="26 6 588 470" width="588" height="470"><mask id="m" maskUnits="userSpaceOnUse" x="26" y="6" width="588" height="470"><g fill="#000" stroke="#fff" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"><path fill="none" stroke-width="25.2" d="M194 204C175-8 466-24 475 212"/><path fill="none" stroke="#000" stroke-width="20" d="M194 204C175-8 466-24 475 212"/><path d="M220 363C134 400 148 246 69 276C13 298 54 364 82 336C95 322 71 313 71 325C101 303 79 430 197 435"/><path d="M404 360C537 399 451 238 550 268C603 285 565 349 540 325Q529 313 542 309C540 397 527 426 424 433"/><path d="M190 335C83 236 248 234 214 197C170 148 118 226 157 239Q184 246 181 222C181 249 63 342 181 407"/><path d="M186 363C259 318 155 281 203 174C258 53 435 74 464 211C477 276 404 319 480 366L420 432H210Z"/><path d="M436 366C480 363 483 305 539 337C588 366 550 419 516 401Q499 389 519 380C487 381 510 473 391 446"/><rect x="169" y="190" width="52" height="97" rx="24" transform="rotate(8 195 240)"/><rect x="205" y="188" width="21" height="100" rx="10" transform="rotate(8 215 240)"/><rect x="438" y="183" width="56" height="100" rx="26" transform="rotate(-7 464 233)"/><rect x="434" y="182" width="22" height="104" rx="11" transform="rotate(-7 445 234)"/><circle cx="276" cy="225" r="11"/><circle cx="372" cy="225" r="11"/><path fill="none" d="M310 254q18 14 29-7"/><path d="M132 307q-4-17 14-17h244q17 0 20 17l28 130H161Z"/><path d="M132 307q-4-17 14-17h232q17 0 20 17l28 130H161Z"/><path d="M160 430h343q7 25-22 25H187q-22 0-27-25Z"/><g transform="translate(278 364) skewX(12)"><path d="M-44 0Q0-51 44 0Q0 51-44 0Z"/><circle r="23"/><circle r="10"/></g></g></mask><rect x="26" y="6" width="588" height="470" fill="#010203" mask="url(#m)"/></svg>'''

HEADER = r'''// Artwork from HOREYEUS-VISUAL-KIT, generated by scripts/gen_page_art.py. Do not edit.
#pragma once

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace horeyeus::art {

struct Piece {
    const char* name;
    const char* dark;
    const char* light;  // nullptr: derive from dark, swapping #49376c for #eee7ff
};

inline const std::vector<Piece>& pieces() {
    static const std::vector<Piece> kPieces = {
'''

FOOTER = r'''    };
    return kPieces;
}

inline const Piece* find_piece(const std::string& name) {
    for (const auto& p : pieces()) {
        if (name == p.name) return &p;
    }
    return nullptr;
}

// Case-insensitive replace of every occurrence of `from` in `text`.
inline std::string replace_ci(const std::string& text, const std::string& from, const std::string& to) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        bool hit = i + from.size() <= text.size();
        for (std::size_t k = 0; hit && k < from.size(); ++k) {
            const auto a = static_cast<unsigned char>(text[i + k]);
            const auto b = static_cast<unsigned char>(from[k]);
            if (std::tolower(a) != std::tolower(b)) hit = false;
        }
        if (hit) {
            out += to;
            i += from.size();
        } else {
            out += text[i];
            ++i;
        }
    }
    return out;
}

// SVG markup for a piece. Returns "" for unknown names.
inline std::string svg(const std::string& name, bool light) {
    const Piece* p = find_piece(name);
    if (!p) return {};
    if (!light) return p->dark;
    if (p->light) return p->light;
    return replace_ci(p->dark, "#49376c", "#eee7ff");
}

inline std::string base64(const std::string& in) {
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    std::size_t i = 0;
    while (i + 2 < in.size()) {
        const unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                           (static_cast<unsigned char>(in[i + 1]) << 8) |
                           static_cast<unsigned char>(in[i + 2]);
        out += kTable[(v >> 18) & 63];
        out += kTable[(v >> 12) & 63];
        out += kTable[(v >> 6) & 63];
        out += kTable[v & 63];
        i += 3;
    }
    const std::size_t rest = in.size() - i;
    if (rest == 1) {
        const unsigned v = static_cast<unsigned char>(in[i]) << 16;
        out += kTable[(v >> 18) & 63];
        out += kTable[(v >> 12) & 63];
        out += "==";
    } else if (rest == 2) {
        const unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                           (static_cast<unsigned char>(in[i + 1]) << 8);
        out += kTable[(v >> 18) & 63];
        out += kTable[(v >> 12) & 63];
        out += kTable[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

// "data:image/svg+xml;base64,..." for a piece. Returns "" for unknown names.
inline std::string data_uri(const std::string& name, bool light) {
    const std::string s = svg(name, light);
    if (s.empty()) return {};
    return "data:image/svg+xml;base64," + base64(s);
}

// <img class="art"> tag with a data URI source. Returns "" for unknown names.
inline std::string img(const std::string& name, bool light, int w, int h) {
    const std::string uri = data_uri(name, light);
    if (uri.empty()) return {};
    return "<img class=\"art\" src=\"" + uri + "\" width=\"" + std::to_string(w) +
           "\" height=\"" + std::to_string(h) + "\" alt=\"\" draggable=\"false\">";
}

inline std::string icon(const std::string& name) { return svg("icon/" + name, false); }  // inline line icon, drawn in the text colour

}  // namespace horeyeus::art
'''


def minify(text):
    text = text.lstrip("\ufeff")
    text = re.sub(r"^\s*<\?xml[^>]*\?>", "", text)
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    text = re.sub(r"<(title|desc)\b[^>]*>.*?</\1\s*>", "", text, flags=re.S | re.I)
    text = re.sub(r">\s+<", "><", text)
    return text.strip()


def read_svg(kit, folder, variant, stem):
    path = os.path.join(kit, folder, variant, stem + ".svg")
    if not os.path.exists(path):
        path = os.path.join(kit, folder, stem + ".svg")
    with open(path, encoding="utf-8") as fh:
        return minify(fh.read())


def raw_literal(svg_text):
    if ")SVG\"" in svg_text:
        raise SystemExit("raw string delimiter found inside SVG")
    return 'R"SVG(' + svg_text + ')SVG"'


def icon_markup(name, svg_text):
    # Inline line icon: stroke becomes currentColor, root tag becomes class "ki".
    text = re.sub(r'stroke="#eee7ff"', 'stroke="currentColor"', svg_text, flags=re.I)
    match = re.match(r"<svg\b([^>]*)>", text)
    if not match:
        raise SystemExit("icon %s has no svg root tag" % name)
    attrs = re.findall(r'([\w:-]+)="([^"]*)"', match.group(1))
    view_box = dict(attrs).get("viewBox", "0 0 24 24")
    head = '<svg class="ki" aria-hidden="true" viewBox="%s"' % view_box
    for key, value in attrs:
        if key not in ("xmlns", "width", "height", "viewBox", "class", "aria-hidden"):
            head += ' %s="%s"' % (key, value)
    text = head + ">" + text[match.end():]
    if "currentColor" not in text:
        raise SystemExit("icon %s has no currentColor stroke" % name)
    return text


def check_svg(piece, text):
    """Every emitted SVG must parse as XML; the error names the piece."""
    try:
        ET.fromstring(text)
    except ET.ParseError as exc:
        raise SystemExit("error: %s is not well-formed SVG: %s" % (piece, exc))


def build(kit):
    lines = []
    report = []
    for name, folder, stem, derivable in ENTRIES:
        dark = read_svg(kit, folder, "dark", stem)
        if name.startswith("icon/"):
            dark = icon_markup(name, dark)
            check_svg("%s (dark)" % name, dark)
            lines.append('        {"%s", %s, nullptr},' % (name, raw_literal(dark)))
            report.append("%s: light derived (inline icon)" % name)
            continue
        check_svg("%s (dark)" % name, dark)
        light = read_svg(kit, folder, "light", stem)
        if derivable:
            derived = re.sub(re.escape(SWAP_FROM), SWAP_TO, dark, flags=re.I)
            same = derived.lower() == light.lower()
        else:
            same = False
        if same:
            light_field = "nullptr"
            report.append("%s: light derived" % name)
        else:
            check_svg("%s (light)" % name, light)
            light_field = raw_literal(light)
            report.append("%s: both embedded" % name)
        lines.append('        {"%s", %s, %s},' % (name, raw_literal(dark), light_field))
    # line drawing of the 01-mascot figure; #010203 is replaced by the theme colour
    check_svg("outline/mascot", OUTLINE_SVG)
    lines.append('        {"%s", %s, nullptr},' % ("outline/mascot", raw_literal(OUTLINE_SVG)))
    return HEADER + "\n".join(lines) + "\n" + FOOTER, report


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(here)
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--kit", default=os.path.join(repo, "HOREYEUS-VISUAL-KIT"))
    parser.add_argument("--out", default=os.path.join(repo, "src", "page_art.hpp"))
    args = parser.parse_args()

    try:
        text, report = build(args.kit)
    except OSError as exc:
        print("error: cannot read kit: %s" % exc, file=sys.stderr)
        return 1

    with open(args.out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)
    for line in report:
        print(line)
    print("wrote %s (%d bytes)" % (args.out, len(text.encode("utf-8"))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
