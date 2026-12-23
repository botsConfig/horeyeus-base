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
import bisect
import math
import os
import re
import sys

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


# ---------------------------------------------------------------------------
# Suction cups on the tentacles and cheek dots. Applied to every embedded SVG
# (dark and light) after minify. Both variants get the same inserts, so the
# "light derived" check still holds.
# ---------------------------------------------------------------------------

CUP_STROKE = "#211934"
CUP_TINT_A = "#d7beff"
CHEEK_TINT_A = "#b83b78"
MOUTH_TAG = '<path d="M-7 12Q0 21 7 12" fill="none"/>'
BLUSH_END = '<ellipse cx="263" cy="259" rx="18" ry="9"/><ellipse cx="388" cy="259" rx="18" ry="9"/></g>'
OUTLINE_MOUTH_TAG = '<path fill="none" d="M310 254q18 14 29-7"/>'
CHEEKS_A = [(263.0, 259.0), (388.0, 259.0)]
DOTS_A = [(-8.5, -2.5), (8.5, -2.5), (0.0, 3.5)]  # relative to each cheek centre
DOTS_B = [(-36.0, 14.0), (-28.0, 14.0), (-32.0, 20.0), (28.0, 14.0), (36.0, 14.0), (32.0, 20.0)]

# {(piece, tentacle_index): (start, end)}: arc-fraction override for family B tentacles.
CUP_RANGE = {}

# Family A (mascot/*): (anchor, cubic, base t, tip t, side, offset, r0, r1).
# anchor = ("tag", exact tag text) or ("d", start of the path data).
MASCOT_CUPS = [
    (("tag", '<use href="#arm"/>'), ((71, 325), (101, 303), (79, 430), (197, 435)), 0.72, 0.26, "left", 11.0, 6.5, 4.2),
    (("d", "M404 360C537 399"), ((404, 360), (537, 399), (451, 238), (550, 268)), 0.58, 0.98, "right", 10.0, 5.8, 4.0),
    (("d", "M190 335C83 236"), ((181, 222), (181, 249), (63, 342), (181, 407)), 0.62, 0.28, "left", 10.0, 5.8, 4.2),
    (("d", "M436 366C480 363"), ((436, 366), (480, 363), (483, 305), (539, 337)), 0.12, 0.95, "right", 11.0, 6.2, 4.2),
]

# Outline: the four matching paths, with the cubic tail that must lie inside each.
OUTLINE_CUP_PATHS = [
    ("M220 363C134 400", "C101 303 79 430 197 435"),
    ("M404 360C537 399", "C537 399 451 238 550 268"),
    ("M190 335C83 236", "C181 249 63 342 181 407"),
    ("M436 366C480 363", "C480 363 483 305 539 337"),
]

TAG_RE = re.compile(r"<[^>]*>")
_D_RE = re.compile(r'\sd="([^"]*)"')
_ATTR_RE = re.compile(r'([\w:-]+)="([^"]*)"')
_COLOUR_ATTR_RE = re.compile(r'\s(?:fill|stroke)="[^"]*"')
_PATH_TOK = re.compile(r"[MLHVCSQTZmlhvcsqtz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def cubic_points(p0, p1, p2, p3, n=200):
    """Sample a cubic bezier at n+1 evenly spaced t values: [(t, x, y), ...]."""
    seg = (p0, p1, p2, p3)
    return [(i / n,) + _bez(seg, i / n)[0] for i in range(n + 1)]


def _bez(seg, t):
    """Point and derivative (in the cubic's own direction) at t."""
    (x0, y0), (x1, y1), (x2, y2), (x3, y3) = seg
    mt = 1.0 - t
    a, b, c, d = mt * mt * mt, 3 * mt * mt * t, 3 * mt * t * t, t * t * t
    point = (a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3)
    k0, k1, k2 = 3 * mt * mt, 6 * mt * t, 3 * t * t
    slope = (k0 * (x1 - x0) + k1 * (x2 - x1) + k2 * (x3 - x2),
             k0 * (y1 - y0) + k1 * (y2 - y1) + k2 * (y3 - y2))
    return point, slope


def _eval(segs, u):
    """u is segment index + t, so one cubic runs over u in [0, 1]."""
    k = min(max(int(math.floor(u)), 0), len(segs) - 1)
    return _bez(segs[k], u - k)


def _line_seg(p0, p1):
    return (p0, (p0[0] + (p1[0] - p0[0]) / 3, p0[1] + (p1[1] - p0[1]) / 3),
            (p0[0] + 2 * (p1[0] - p0[0]) / 3, p0[1] + 2 * (p1[1] - p0[1]) / 3), p1)


def _quad_seg(p0, q, p2):
    return (p0, (p0[0] + 2 * (q[0] - p0[0]) / 3, p0[1] + 2 * (q[1] - p0[1]) / 3),
            (p2[0] + 2 * (q[0] - p2[0]) / 3, p2[1] + 2 * (q[1] - p2[1]) / 3), p2)


def parse_path(d):
    """Path data (M L H V C S Q T Z, any case) as a list of cubic segments."""
    toks = _PATH_TOK.findall(d)
    segs = []
    pos = 0
    cmd = None
    cur = start = (0.0, 0.0)
    last_c = last_q = None  # control points for S and T reflection

    def take(n):
        nonlocal pos
        if pos + n > len(toks) or any(t.isalpha() for t in toks[pos:pos + n]):
            raise ValueError("unsupported or bad path data: %s" % d[:60])
        vals = [float(t) for t in toks[pos:pos + n]]
        pos += n
        return vals

    while pos < len(toks):
        if toks[pos].isalpha():
            cmd = toks[pos]
            pos += 1
            if cmd in "Zz":
                if cur != start:
                    segs.append(_line_seg(cur, start))
                cur = start
                last_c = last_q = None
                continue
        if cmd is None:
            raise ValueError("path data does not start with a command")
        rel = cmd.islower()
        up = cmd.upper()
        base = cur if rel else (0.0, 0.0)
        if up == "M":
            x, y = take(2)
            cur = start = (x + base[0], y + base[1])
            cmd = "l" if rel else "L"  # further pairs are line-tos
            last_c = last_q = None
        elif up == "L":
            x, y = take(2)
            end = (x + base[0], y + base[1])
            segs.append(_line_seg(cur, end))
            cur, last_c, last_q = end, None, None
        elif up == "H":
            (x,) = take(1)
            end = (x + cur[0] if rel else x, cur[1])
            segs.append(_line_seg(cur, end))
            cur, last_c, last_q = end, None, None
        elif up == "V":
            (y,) = take(1)
            end = (cur[0], y + cur[1] if rel else y)
            segs.append(_line_seg(cur, end))
            cur, last_c, last_q = end, None, None
        elif up == "C":
            x1, y1, x2, y2, x, y = take(6)
            c1 = (x1 + base[0], y1 + base[1])
            c2 = (x2 + base[0], y2 + base[1])
            end = (x + base[0], y + base[1])
            segs.append((cur, c1, c2, end))
            cur, last_c, last_q = end, c2, None
        elif up == "S":
            x2, y2, x, y = take(4)
            c2 = (x2 + base[0], y2 + base[1])
            end = (x + base[0], y + base[1])
            c1 = (2 * cur[0] - last_c[0], 2 * cur[1] - last_c[1]) if last_c else cur
            segs.append((cur, c1, c2, end))
            cur, last_c, last_q = end, c2, None
        elif up == "Q":
            qx, qy, x, y = take(4)
            q = (qx + base[0], qy + base[1])
            end = (x + base[0], y + base[1])
            segs.append(_quad_seg(cur, q, end))
            cur, last_c, last_q = end, None, q
        elif up == "T":
            x, y = take(2)
            end = (x + base[0], y + base[1])
            q = (2 * cur[0] - last_q[0], 2 * cur[1] - last_q[1]) if last_q else cur
            segs.append(_quad_seg(cur, q, end))
            cur, last_c, last_q = end, None, q
        else:
            raise ValueError("unsupported path command %s" % cmd)
    return segs


def arc_place(segs, u0, u1, fracs, per_unit=200):
    """Points at arc-length fractions `fracs` of the run u0..u1. Returns [(u, point, slope)]."""
    count = max(2, int(math.ceil(abs(u1 - u0) * per_unit)))
    us = [u0 + (u1 - u0) * k / count for k in range(count + 1)]
    pts = [_eval(segs, u)[0] for u in us]
    cum = [0.0]
    for a, b in zip(pts, pts[1:]):
        cum.append(cum[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
    out = []
    for f in fracs:
        target = f * cum[-1]
        j = min(max(bisect.bisect_right(cum, target) - 1, 0), count - 1)
        span = cum[j + 1] - cum[j]
        w = (target - cum[j]) / span if span > 0 else 0.0
        u = us[j] + (us[j + 1] - us[j]) * w
        point, slope = _eval(segs, u)
        out.append((u, point, slope))
    return out


def _unit_normal(slope, side):
    dx, dy = slope
    n = math.hypot(dx, dy) or 1.0
    if side == "left":
        return dy / n, -dx / n
    return -dy / n, dx / n


def place_cups(segs, u0, u1, fracs, radii, side, offset):
    """(x, y, r) per cup: arc placement, pushed `offset` along the side normal."""
    out = []
    for (u, point, slope), r in zip(arc_place(segs, u0, u1, fracs), radii):
        nx, ny = _unit_normal(slope, side)
        out.append((point[0] + nx * offset, point[1] + ny * offset, r))
    return out


def _six(a, b):
    """Six values from a to b, evenly spaced, both ends included."""
    return [a + (b - a) * i / 5 for i in range(6)]


def cups(placements, tint=None, stroke_width="1.6"):
    """Group of cup circles. tint None: the circles inherit the outline colours."""
    parts = []
    for x, y, r in placements:
        if tint is None:
            parts.append('<circle cx="%.1f" cy="%.1f" r="%.1f" stroke-width="%s"/>' % (x, y, r, stroke_width))
        else:
            parts.append('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="%s" stroke="%s" stroke-opacity=".5" stroke-width="%s"/>'
                         % (x, y, r, tint, CUP_STROKE, stroke_width))
    return "<g>" + "".join(parts) + "</g>"


def _bend_sum(segs):
    """Sum of cross products of successive unit tangents. > 0 bends to the right normal."""
    pts = []
    for seg in segs:
        pts += [(x, y) for _, x, y in cubic_points(*seg, n=64)]
    dirs = []
    for a, b in zip(pts, pts[1:]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dy)
        if length > 1e-9:
            dirs.append((dx / length, dy / length))
    return sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(dirs, dirs[1:]))


def _mix_white(colour, keep=0.6):
    rgb = [int(colour.lstrip("#")[i:i + 2], 16) for i in (0, 2, 4)]
    return "#%02x%02x%02x" % tuple(int(round(c * keep + 255 * (1 - keep))) for c in rgb)


def _cheek_group_a():
    dots = ['<circle cx="%.1f" cy="%.1f" r="3.4"/>' % (cx + dx, cy + dy) for cx, cy in CHEEKS_A for dx, dy in DOTS_A]
    return '<g fill="%s" stroke="none">%s</g>' % (CHEEK_TINT_A, "".join(dots))


def _cheek_group_b():
    dots = ['<circle cx="%.1f" cy="%.1f" r="2.0"/>' % xy for xy in DOTS_B]
    return '<g fill="#211934" fill-opacity=".42" stroke="none">%s</g>' % "".join(dots)


def _dots_outline():
    return "".join('<circle cx="%.1f" cy="%.1f" r="3.4" fill="#fff" stroke="none"/>' % (cx + dx, cy + dy)
                   for cx, cy in CHEEKS_A for dx, dy in DOTS_A)


def _attrs(tag):
    return dict(_ATTR_RE.findall(tag))


def _tentacle_pair(a, b):
    """First path: outline #211934 at width W; second: colour C at width w, W - w == 7, w >= 21."""
    if a.get("d") is None or a.get("d") != b.get("d"):
        return False
    try:
        wa = float(a["stroke-width"])
        wb = float(b["stroke-width"])
    except (KeyError, ValueError):
        return False
    colour_b = b.get("stroke", "").lower()
    return (a.get("stroke", "").lower() == CUP_STROKE and colour_b not in ("", CUP_STROKE)
            and abs((wa - wb) - 7) < 1e-6 and wb >= 21)


def _find(tags, kind, key):
    """Indices of tags matching an anchor: exact tag text, or a path whose d starts with key."""
    hits = []
    for i, m in enumerate(tags):
        tag = m.group(0)
        if kind == "tag":
            ok = tag == key
        else:
            dm = _D_RE.search(tag)
            ok = tag.startswith("<path") and dm is not None and dm.group(1).startswith(key)
        if ok:
            hits.append(i)
    return hits


def _anchor(tags, anchor, missing, what):
    hits = _find(tags, anchor[0], anchor[1])
    if len(hits) != 1:
        missing.append("%s (%d matches)" % (what, len(hits)))
        return None
    return hits[0]


def _blush_index(text, tags, missing):
    count = text.count(BLUSH_END)
    if count != 1:
        missing.append("blush ellipses (%d matches)" % count)
        return None
    end = text.index(BLUSH_END) + len(BLUSH_END)
    hits = [i for i, m in enumerate(tags) if m.end() == end]
    if len(hits) != 1:
        missing.append("blush end tag")
        return None
    return hits[0]


def plan_piece(name, text):
    """Inserts for one minified SVG: {tag index: [strings placed after that tag]}, and report lines."""
    tags = list(TAG_RE.finditer(text))
    inserts = {}
    notes = []
    missing = []

    def add(index, piece):
        inserts.setdefault(index, []).append(piece)

    if name.startswith("mascot/"):
        dots = 0
        cups_per = []
        blush = _blush_index(text, tags, missing)
        if blush is not None:
            add(blush, _cheek_group_a())
            dots = 6
        for anchor, cubic, t0, t1, side, offset, r0, r1 in MASCOT_CUPS:
            index = _anchor(tags, anchor, missing, "tentacle %s" % anchor[1][:30])
            if index is None:
                cups_per.append(0)
                continue
            placed = place_cups([cubic], t0, t1, _six(0.0, 1.0), _six(r0, r1), side, offset)
            add(index, cups(placed, CUP_TINT_A, "1.6"))
            cups_per.append(len(placed))
        notes.append("%s: family A, cheek dots %d, cups per tentacle %s" % (name, dots, cups_per))
    else:
        hits = _find(tags, "tag", MOUTH_TAG)
        if len(hits) > 1:
            missing.append("mouth (%d matches)" % len(hits))
        elif len(hits) == 0 and re.match(r"(welcome/|scene/|drift/welcome$)", name):
            missing.append("mouth not found")
        elif len(hits) == 1:
            add(hits[0], _cheek_group_b())
            paths = [i for i, m in enumerate(tags) if m.group(0).startswith("<path")]
            cups_per = []
            for j in range(len(paths) - 1):
                a_i, b_i = paths[j], paths[j + 1]
                a = _attrs(tags[a_i].group(0))
                b = _attrs(tags[b_i].group(0))
                if not _tentacle_pair(a, b):
                    continue
                k = len(cups_per)
                f0, f1 = CUP_RANGE.get((name, k), (0.36, 0.94))
                w = float(b["stroke-width"])
                try:
                    segs = parse_path(b["d"])
                except ValueError as exc:
                    missing.append("tentacle %d: %s" % (k, exc))
                    cups_per.append(0)
                    continue
                side = "left" if _bend_sum(segs) < -1e-3 else "right"
                placed = place_cups(segs, 0.0, float(len(segs)), _six(f0, f1),
                                    _six(0.17 * w, 0.115 * w), side, 0.2 * w)
                add(b_i, cups(placed, _mix_white(b["stroke"]), "1.2"))
                cups_per.append(len(placed))
            if not cups_per:
                missing.append("tentacle pairs")
            notes.append("%s: family B, cheek dots 6, cups per tentacle %s" % (name, cups_per))
    notes.extend("NOT FOUND %s: %s" % (name, m) for m in missing)
    return inserts, notes


def plan_outline(text):
    tags = list(TAG_RE.finditer(text))
    inserts = {}
    notes = []
    missing = []
    mouth = _anchor(tags, ("tag", OUTLINE_MOUTH_TAG), missing, "outline mouth")
    if mouth is not None:
        inserts.setdefault(mouth, []).append(_dots_outline())
    cups_per = []
    for i, (prefix, tail) in enumerate(OUTLINE_CUP_PATHS):
        _, cubic, t0, t1, side, offset, r0, r1 = MASCOT_CUPS[i]
        index = _anchor(tags, ("d", prefix), missing, "outline path %s" % prefix)
        if index is None:
            cups_per.append(0)
            continue
        if tail not in tags[index].group(0):
            missing.append("outline tail %s" % tail)
            cups_per.append(0)
            continue
        placed = place_cups([cubic], t0, t1, _six(0.0, 1.0), _six(r0, r1), side, offset)
        inserts.setdefault(index, []).append(cups(placed, None, "1.8"))
        cups_per.append(len(placed))
    notes.append("outline/mascot: cheek dots %d, cups per path %s" % (6 if mouth is not None else 0, cups_per))
    notes.extend("NOT FOUND outline/mascot: %s" % m for m in missing)
    return inserts, notes


def apply_inserts(text, inserts):
    if not inserts:
        return text
    out = []
    last = 0
    for i, m in enumerate(TAG_RE.finditer(text)):
        out.append(text[last:m.end()])
        out.extend(inserts.get(i, []))
        last = m.end()
    out.append(text[last:])
    return "".join(out)


def _same_tags(a, b):
    """True when both texts have the same tags once fill and stroke colours are ignored."""
    def shape(text):
        return [_COLOUR_ATTR_RE.sub("", m.group(0)) for m in TAG_RE.finditer(text)]
    return shape(a) == shape(b)


def build(kit):
    lines = []
    report = []
    for name, folder, stem, derivable in ENTRIES:
        raw_dark = read_svg(kit, folder, "dark", stem)
        dark_inserts, notes = plan_piece(name, raw_dark)
        report.extend(notes)
        dark = apply_inserts(raw_dark, dark_inserts)
        if name.startswith("icon/"):
            dark = icon_markup(name, dark)
            lines.append('        {"%s", %s, nullptr},' % (name, raw_literal(dark)))
            report.append("%s: light derived (inline icon)" % name)
            continue
        raw_light = read_svg(kit, folder, "light", stem)
        if _same_tags(raw_dark, raw_light):
            light_inserts = dark_inserts  # same inserts in both variants
        else:
            light_inserts, _ = plan_piece(name, raw_light)
        light = apply_inserts(raw_light, light_inserts)
        if derivable:
            derived = re.sub(re.escape(SWAP_FROM), SWAP_TO, dark, flags=re.I)
            same = derived.lower() == light.lower()
        else:
            same = False
        if same:
            light_field = "nullptr"
            report.append("%s: light derived" % name)
        else:
            light_field = raw_literal(light)
            report.append("%s: both embedded" % name)
        lines.append('        {"%s", %s, %s},' % (name, raw_literal(dark), light_field))
    # line drawing of the 01-mascot figure; #010203 is replaced by the theme colour
    outline_inserts, outline_notes = plan_outline(OUTLINE_SVG)
    report.extend(outline_notes)
    outline = apply_inserts(OUTLINE_SVG, outline_inserts)
    lines.append('        {"%s", %s, nullptr},' % ("outline/mascot", raw_literal(outline)))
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
