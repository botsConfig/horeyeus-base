#pragma once
// Toolbar / menu / tab icons for the Linux (GTK3) port: Lucide-style outlines on a 24x24 grid, stroke 1.75,
// drawn with cairo in the widget's CSS `color` (so hover, disabled and theme changes recolour them for
// free). The path data is embedded: no SVG pixbuf loader and no installed files are needed. The same data
// is shipped as assets/icons/<name>.svg (stroke="currentColor") for reference and the other ports.
// Written by roman a. s. arco.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#if !defined(_WIN32) && !defined(__APPLE__)
#include "gtk_webkit_abi.hpp"
#endif

namespace horeyeus::gtk_icons {

// ==================== ICON DATA ====================
struct IconDef {
    const char* name;
    const char* d;  // SVG path data; subpaths separated by normal M commands
};

// Supported commands: M L H V C A Z, absolute and relative.
inline const IconDef kIcons[] = {
    {"arrow-left", "M19 12H5 M12 19l-7-7 7-7"},
    {"arrow-right", "M5 12h14 M12 5l7 7-7 7"},
    {"rotate-cw", "M21 12a9 9 0 1 1-9-9c2.52 0 4.93 1 6.74 2.74L21 8 M21 3v5h-5"},
    {"house", "M15 21v-8a1 1 0 0 0-1-1h-4a1 1 0 0 0-1 1v8 M3 10a2 2 0 0 1 .709-1.528l7-5.999a2 2 0 0 1 2.582 0l7 5.999A2 2 0 0 1 21 10v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"},
    {"download", "M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4 M7 10l5 5 5-5 M12 15V3"},
    {"share", "M4 12v8a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-8 M16 6l-4-4-4 4 M12 2v13"},
    {"shield", "M20 13c0 5-3.5 7.5-7.66 8.95a1 1 0 0 1-.67-.01C7.5 20.5 4 18 4 13V6a1 1 0 0 1 1-1c2 0 4.5-1.2 6.24-2.72a1.17 1.17 0 0 1 1.52 0C14.51 3.81 17 5 19 5a1 1 0 0 1 1 1z"},
    {"ellipsis-vertical", "M11 12a1 1 0 1 0 2 0a1 1 0 1 0-2 0 M11 5a1 1 0 1 0 2 0a1 1 0 1 0-2 0 M11 19a1 1 0 1 0 2 0a1 1 0 1 0-2 0"},
    {"x", "M18 6L6 18 M6 6l12 12"},
    {"plus", "M5 12h14 M12 5v14"},
    {"pin", "M12 17v5 M9 10.76a2 2 0 0 1-1.11 1.79l-1.78.9A2 2 0 0 0 5 15.24V16a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1v-.76a2 2 0 0 0-1.11-1.79l-1.78-.9A2 2 0 0 1 15 10.76V7a1 1 0 0 1 1-1 2 2 0 0 0 0-4H8a2 2 0 0 0 0 4 1 1 0 0 1 1 1z"},
    {"volume-2", "M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z M16 9a5 5 0 0 1 0 6 M19.364 18.364a9 9 0 0 0 0-12.728"},
    {"volume-x", "M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z M22 9l-6 6 M16 9l6 6"},
    {"lock", "M5 11h14a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2z M7 11V7a5 5 0 0 1 10 0v4"},
    {"star", "M12 2L15.09 8.26L22 9.27L17 14.14L18.18 21.02L12 17.77L5.82 21.02L7 14.14L2 9.27L8.91 8.26z"},
    {"bookmark", "M17 3a2 2 0 0 1 2 2v15a1 1 0 0 1-1.496.868l-4.512-2.578a2 2 0 0 0-1.984 0l-4.512 2.578A1 1 0 0 1 5 20V5a2 2 0 0 1 2-2z"},
    {"search", "M11 3a8 8 0 1 0 0 16a8 8 0 1 0 0-16 M21 21l-4.3-4.3"},
    {"zoom-in", "M11 3a8 8 0 1 0 0 16a8 8 0 1 0 0-16 M21 21l-4.3-4.3 M11 8v6 M8 11h6"},
    {"clock", "M12 2a10 10 0 1 0 0 20a10 10 0 1 0 0-20 M12 6v6l4 2"},
    {"camera", "M4 8h3l2-3h6l2 3h3a1 1 0 0 1 1 1v9a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V9a1 1 0 0 1 1-1z M12 10.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7"},
    {"list-plus", "M11 12H3 M16 6H3 M16 18H3 M18 9v6 M21 12h-6"},
    {"trash", "M3 6h18 M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6 M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2"},
    {"sliders", "M21 4H14 M10 4H3 M21 12H12 M8 12H3 M21 20H16 M12 20H3 M14 2v4 M8 10v4 M16 18v4"},
    {"circle-help", "M12 2a10 10 0 1 0 0 20a10 10 0 1 0 0-20 M9.09 9a3 3 0 0 1 5.83 1c0 2-3 3-3 3 M12 17h.01"},
    {"file-text", "M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z M14 2v6h6 M16 13H8 M16 17H8 M10 9H8"},
    {"printer", "M6 18H4a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2h16a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2h-2 M6 9V2h12v7 M6 14h12v8H6z"},
    {"book-open", "M12 7v14 M3 18a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1h5a4 4 0 0 1 4 4a4 4 0 0 1 4-4h5a1 1 0 0 1 1 1v13a1 1 0 0 1-1 1h-6a3 3 0 0 0-3 3a3 3 0 0 0-3-3z"},
    {"layout-grid", "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z"},
    {"globe", "M12 2a10 10 0 1 0 0 20a10 10 0 1 0 0-20 M2 12h20 M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"},
    {"contrast", "M12 2a10 10 0 1 0 0 20a10 10 0 1 0 0-20 M12 2v20"},
    {"check", "M20 6L9 17l-5-5"},
    {"copy", "M10 8h10a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H10a2 2 0 0 1-2-2V10a2 2 0 0 1 2-2z M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2"},
    {"terminal", "M4 17l6-6-6-6 M12 19h8"},
    {"puzzle", "M15.39 4.39a1 1 0 0 0 1.68-.474 2.5 2.5 0 1 1 3.014 3.015 1 1 0 0 0-.474 1.68l1.683 1.682a2.414 2.414 0 0 1 0 3.414L19.61 15.39a1 1 0 0 1-1.68-.474 2.5 2.5 0 1 0-3.014 3.015 1 1 0 0 1 .474 1.68l-1.683 1.682a2.414 2.414 0 0 1-3.414 0L8.61 19.61a1 1 0 0 0-1.68.474 2.5 2.5 0 1 1-3.014-3.015 1 1 0 0 0 .474-1.68l-1.683-1.682a2.414 2.414 0 0 1 0-3.414L4.39 8.61a1 1 0 0 1 1.68.474 2.5 2.5 0 1 0 3.014-3.015 1 1 0 0 1-.474-1.68l1.683-1.682a2.414 2.414 0 0 1 3.414 0z"},
    {"key", "M7.5 11a4.5 4.5 0 1 0 0 9a4.5 4.5 0 1 0 0-9 M10.7 12.3L21 2 M18 5l3 3 M15 8l2 2"},
    {"sparkles", "M12 3l1.9 5.1L19 10l-5.1 1.9L12 17l-1.9-5.1L5 10l5.1-1.9z M19 15l.8 2.2L22 18l-2.2.8L19 21l-.8-2.2L16 18l2.2-.8z"},
    {"user", "M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2 M12 3a4 4 0 1 0 0 8a4 4 0 1 0 0-8"},
    {"keyboard", "M4 6h16a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2z M6 10h.01 M10 10h.01 M14 10h.01 M18 10h.01 M8 14h8"},
};

inline const IconDef* find(const char* name) {
    if (!name) return nullptr;
    for (const IconDef& i : kIcons)
        if (std::strcmp(i.name, name) == 0) return &i;
    return nullptr;
}

// ==================== SVG PATH PARSER ====================
// Parses `d` and feeds the sink: move_to(x,y), line_to(x,y), curve_to(x1,y1,x2,y2,x3,y3), close(). Arcs become
// cubic beziers. Returns false on a command outside the supported set or malformed numbers.
template <class Sink>
bool parse_path(const char* d, Sink& sink) {
    const char* p = d;
    char cmd = 0;
    double cx = 0, cy = 0, sx = 0, sy = 0;
    auto skip = [&]() {
        while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t') ++p;
    };
    auto num = [&](double& out) {
        skip();
        char* end = nullptr;
        out = std::strtod(p, &end);
        if (end == p) return false;
        p = end;
        return true;
    };
    auto flag = [&](int& out) {
        skip();
        if (*p != '0' && *p != '1') return false;
        out = *p - '0';
        ++p;
        return true;
    };
    while (true) {
        skip();
        if (!*p) break;
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) {
            cmd = *p++;
            if (cmd == 'Z' || cmd == 'z') {
                sink.close();
                cx = sx;
                cy = sy;
                continue;
            }
        } else if (!cmd) {
            return false;
        }
        const bool rel = cmd >= 'a';
        const char C = static_cast<char>(rel ? cmd - 32 : cmd);
        double a, b, c2, d2, e, f;
        int fa = 0, fs = 0;
        switch (C) {
        case 'M':
            if (!num(a) || !num(b)) return false;
            if (rel) { a += cx; b += cy; }
            sink.move_to(a, b);
            cx = sx = a;
            cy = sy = b;
            cmd = rel ? 'l' : 'L';  // extra pairs are implicit line-tos
            break;
        case 'L':
            if (!num(a) || !num(b)) return false;
            if (rel) { a += cx; b += cy; }
            sink.line_to(a, b);
            cx = a;
            cy = b;
            break;
        case 'H':
            if (!num(a)) return false;
            if (rel) a += cx;
            sink.line_to(a, cy);
            cx = a;
            break;
        case 'V':
            if (!num(a)) return false;
            if (rel) a += cy;
            sink.line_to(cx, a);
            cy = a;
            break;
        case 'C':
            if (!num(a) || !num(b) || !num(c2) || !num(d2) || !num(e) || !num(f)) return false;
            if (rel) { a += cx; b += cy; c2 += cx; d2 += cy; e += cx; f += cy; }
            sink.curve_to(a, b, c2, d2, e, f);
            cx = e;
            cy = f;
            break;
        case 'A': {
            double rx, ry, rot, x, y;
            if (!num(rx) || !num(ry) || !num(rot) || !flag(fa) || !flag(fs) || !num(x) || !num(y)) return false;
            if (rel) { x += cx; y += cy; }
            rx = std::fabs(rx);
            ry = std::fabs(ry);
            if ((cx == x && cy == y)) break;
            if (rx == 0 || ry == 0) { sink.line_to(x, y); cx = x; cy = y; break; }
            const double pi = 3.14159265358979323846;
            const double phi = rot * pi / 180.0, cp = std::cos(phi), sp = std::sin(phi);
            const double dx = (cx - x) / 2, dy = (cy - y) / 2;
            const double x1p = cp * dx + sp * dy, y1p = -sp * dx + cp * dy;
            const double lam = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry);
            if (lam > 1) { const double s = std::sqrt(lam); rx *= s; ry *= s; }
            const double nume = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
            const double deno = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
            double co = std::sqrt(std::max(0.0, deno == 0 ? 0.0 : nume / deno));
            if (fa == fs) co = -co;
            const double cxp = co * rx * y1p / ry, cyp = -co * ry * x1p / rx;
            const double ccx = cp * cxp - sp * cyp + (cx + x) / 2, ccy = sp * cxp + cp * cyp + (cy + y) / 2;
            auto ang = [](double ux, double uy, double vx, double vy) { return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy); };
            const double th1 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry);
            double dth = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry);
            if (!fs && dth > 0) dth -= 2 * pi;
            else if (fs && dth < 0) dth += 2 * pi;
            const int n = std::max(1, static_cast<int>(std::ceil(std::fabs(dth) / (pi / 2) - 1e-9)));
            const double step = dth / n, t = 4.0 / 3.0 * std::tan(step / 4);
            auto pt = [&](double ux, double uy, double& ox, double& oy) {
                const double X = rx * ux, Y = ry * uy;
                ox = cp * X - sp * Y + ccx;
                oy = sp * X + cp * Y + ccy;
            };
            for (int i = 0; i < n; ++i) {
                const double a1 = th1 + i * step, a2 = a1 + step;
                const double c1 = std::cos(a1), s1 = std::sin(a1), cc2 = std::cos(a2), s2 = std::sin(a2);
                double p1x, p1y, p2x, p2y, p3x, p3y;
                pt(c1 - t * s1, s1 + t * c1, p1x, p1y);
                pt(cc2 + t * s2, s2 - t * cc2, p2x, p2y);
                pt(cc2, s2, p3x, p3y);
                if (i == n - 1) { p3x = x; p3y = y; }
                sink.curve_to(p1x, p1y, p2x, p2y, p3x, p3y);
            }
            cx = x;
            cy = y;
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

#if !defined(_WIN32) && !defined(__APPLE__)
// ==================== CAIRO DRAWING ====================
struct CairoSink {
    cairo_t* cr;
    void move_to(double x, double y) { cairo_move_to(cr, x, y); }
    void line_to(double x, double y) { cairo_line_to(cr, x, y); }
    void curve_to(double a, double b, double c, double d, double e, double f) { cairo_curve_to(cr, a, b, c, d, e, f); }
    void close() { cairo_close_path(cr); }
};

// "draw" handler of the icon widget: colour = CSS `color` of the widget in its current state.
inline gboolean on_draw(GtkWidget* w, cairo_t* cr, gpointer) {
    const auto* def = static_cast<const IconDef*>(g_object_get_data(w, "hy-icon"));
    if (!def) return 0;
    const bool fill = g_object_get_data(w, "hy-fill") != nullptr;
    GtkStyleContext* sc = gtk_widget_get_style_context(w);
    GdkRGBA col{0.5, 0.5, 0.5, 1.0};
    gtk_style_context_get_color(sc, gtk_style_context_get_state(sc), &col);
    const int aw = gtk_widget_get_allocated_width(w), ah = gtk_widget_get_allocated_height(w);
    const double size = static_cast<double>(aw < ah ? aw : ah);
    if (size <= 0) return 0;
    cairo_save(cr);
    cairo_translate(cr, (aw - size) / 2.0, (ah - size) / 2.0);
    cairo_scale(cr, size / 24.0, size / 24.0);
    cairo_set_source_rgba(cr, col.red, col.green, col.blue, col.alpha);
    cairo_set_line_width(cr, 1.75);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_new_path(cr);
    CairoSink sink{cr};
    parse_path(def->d, sink);
    if (fill) cairo_fill_preserve(cr);
    cairo_stroke(cr);
    cairo_restore(cr);
    return 0;
}

// An icon widget; its size comes from CSS (.icon / .icon-sm), its colour from `color`.
inline GtkWidget* make(const char* name, bool filled = false, int size = 20) {
    GtkWidget* a = gtk_drawing_area_new();
    gtk_widget_set_size_request(a, size, size);
    gtk_style_context_add_class(gtk_widget_get_style_context(a), "icon");
    gtk_widget_set_halign(a, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(a, GTK_ALIGN_CENTER);
    g_object_set_data(a, "hy-icon", const_cast<IconDef*>(find(name)));
    g_object_set_data(a, "hy-fill", filled ? reinterpret_cast<gpointer>(1) : nullptr);
    horeyeus_signal_connect(a, "draw", reinterpret_cast<GCallback>(on_draw), nullptr);
    return a;
}

inline void set(GtkWidget* a, const char* name, bool filled = false) {
    if (!a) return;
    g_object_set_data(a, "hy-icon", const_cast<IconDef*>(find(name)));
    g_object_set_data(a, "hy-fill", filled ? reinterpret_cast<gpointer>(1) : nullptr);
    gtk_widget_queue_draw(a);
}
#endif

}  // namespace horeyeus::gtk_icons
