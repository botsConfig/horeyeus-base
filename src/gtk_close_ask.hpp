#pragma once
// The Linux (GTK3) question before a window with running downloads closes. The texts come from close_guard.hpp.

#include <string>
#if !defined(_WIN32) && !defined(__APPLE__)
#include "gtk_webkit_abi.hpp"

namespace horeyeus {

// True only for "Close anyway": Enter, Esc and the dialog's own close keep the window. Also true when no dialog can
// be made, so that closing never gets stuck.
inline bool close_anyway(GtkWidget* window, const std::string& heading, const std::string& detail) {
    GtkWidget* dlg = window ? gtk_dialog_new() : nullptr;
    if (!dlg) return true;
    gtk_widget_set_name(dlg, "ext-dialog");  // the theme's panel colors: the heading is unreadable on a plain dialog
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "Downloads still running");
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    // The window can go while the question is open (a signal ends the program). The question goes with it:
    // otherwise its own main loop would keep the program running.
    gtk_window_set_destroy_with_parent(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_resizable(reinterpret_cast<GtkWindow*>(dlg), 0);
    GtkWidget* box = gtk_dialog_get_content_area(reinterpret_cast<GtkDialog*>(dlg));
    auto add_label = [box](const std::string& text, const char* css_class, guint padding) {
        GtkWidget* l = gtk_label_new(text.c_str());  // plain text, never markup
        if (css_class) gtk_style_context_add_class(gtk_widget_get_style_context(l), css_class);
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
        gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(l), 1);
        gtk_label_set_line_wrap_mode(reinterpret_cast<GtkLabel*>(l), 2);  // a long name without spaces wraps too
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(l), 48);
        gtk_widget_set_margin_start(l, 16);
        gtk_widget_set_margin_end(l, 16);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), l, 0, 0, padding);
    };
    add_label(heading, "panel-title", 12);
    add_label(detail, nullptr, 6);
    GtkWidget* keep = gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Keep downloading", 1);
    gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Close anyway", 2);
    gtk_dialog_set_default_response(reinterpret_cast<GtkDialog*>(dlg), 1);
    gtk_widget_grab_focus(keep);
    gtk_widget_show_all(box);
    g_object_ref(dlg);  // still valid to destroy below if it went with its window
    const gint answer = gtk_dialog_run(reinterpret_cast<GtkDialog*>(dlg));
    gtk_widget_destroy(dlg);
    g_object_unref(dlg);
    return answer == 2;
}

}  // namespace horeyeus
#endif
