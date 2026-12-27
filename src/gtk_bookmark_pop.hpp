#pragma once
// The small "Bookmark added" / "Edit bookmark" window (GTK, Linux only). It is built from the pure parts in
// bookmark_edit.hpp and knows nothing about the browser: Done, Remove and Closed are reported through callbacks.

#include "bookmark_edit.hpp"
#include "gtk_webkit_abi.hpp"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::bookmark_pop {

struct Spec {
    bool just_added = false;
    std::string name;    // the saved name
    std::string folder;  // the saved folder ("" = none)
    std::vector<std::string> folders;
    std::string last_folder;  // chosen last in this browser window
    int width = 320;
};

struct Entered {
    std::string name;    // "" when the name was not touched
    std::string folder;  // "" = no folder
    bool chosen = true;  // false: "New folder..." without a name
};

// Exactly one of done (accepted), closed and remove happens for one window.
struct Callbacks {
    std::function<bookmark_edit::Result(const Entered&)> done;  // BadFolder keeps the window open
    std::function<void(const Entered&)> closed;                 // Esc, a click elsewhere, a second press
    std::function<void()> remove;                               // runs later, from an idle callback
};

namespace detail {

inline constexpr const char* kOpen = "bookmark-pop-open";    // on the browser window: the open popover
inline constexpr const char* kState = "bookmark-pop-state";  // on the popover

struct State {
    Callbacks cb;
    std::vector<bookmark_edit::Choice> choices;
    std::string initial_name, saved_folder;
    GtkWidget *window = nullptr, *pop = nullptr, *name = nullptr, *list = nullptr, *new_label = nullptr,
              *new_name = nullptr, *error = nullptr;
    bool done = false;
};

inline std::string text_of(GtkWidget* entry) {
    const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(entry));
    return t ? t : "";
}

inline const bookmark_edit::Choice& selected(const State* s) {
    const gint i = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(s->list));
    return s->choices[i < 0 || static_cast<size_t>(i) >= s->choices.size() ? 0 : static_cast<size_t>(i)];
}

inline Entered entered(const State* s) {
    Entered in;
    in.name = text_of(s->name);
    if (in.name == s->initial_name) in.name.clear();  // untouched: a title longer than the field is not cut
    const bookmark_edit::Choice& c = selected(s);
    const std::string typed = c.is_new ? text_of(s->new_name) : std::string();
    in.folder = bookmark_edit::picked_folder(c, typed, s->saved_folder);
    in.chosen = !c.is_new || !bookmark_edit::blank(typed);
    return in;
}

// The window is finished: it is no longer "the open one", closes and is destroyed from an idle callback.
inline void dispose(State* s) {
    s->done = true;
    if (g_object_get_data(s->window, kOpen) == s->pop) g_object_set_data(s->window, kOpen, nullptr);
    GtkWidget* pop = s->pop;
    g_object_ref(pop);
    gtk_popover_popdown(reinterpret_cast<GtkPopover*>(pop));
    g_idle_add(+[](gpointer p) -> gboolean {
        gtk_widget_destroy(static_cast<GtkWidget*>(p));
        g_object_unref(p);
        return 0;
    }, pop);
}

// Closed in any other way than by a button: what was entered is kept.
inline void close(State* s) {
    if (s->done) return;
    s->done = true;
    const Entered in = entered(s);
    if (s->cb.closed) s->cb.closed(in);
    dispose(s);
}

inline void accept(State* s) {
    if (s->done) return;
    s->done = true;  // before the callback: it must not be able to commit a second time
    if (s->cb.done && s->cb.done(entered(s)) == bookmark_edit::Result::BadFolder) {
        s->done = false;
        gtk_widget_show(s->error);
        gtk_widget_grab_focus(s->new_name);
        gtk_editable_select_region(reinterpret_cast<GtkEditable*>(s->new_name), 0, -1);
        return;
    }
    dispose(s);
}

inline void remove(State* s) {
    if (s->done) return;
    s->done = true;
    if (s->cb.remove) {
        // Removing rebuilds the bookmarks bar: not from inside the click handler.
        g_idle_add(+[](gpointer p) -> gboolean {
            auto* fn = static_cast<std::function<void()>*>(p);
            (*fn)();
            delete fn;
            return 0;
        }, new std::function<void()>(s->cb.remove));
    }
    dispose(s);
}

// "activate" and an explicit Return / KP_Enter press on a field are both "Done".
inline void enter_is_done(GtkWidget* entry, State* s) {
    g_signal_connect_data(entry, "activate", reinterpret_cast<GCallback>(+[](GtkEntry*, gpointer d) {
        accept(static_cast<State*>(d));
    }), s, nullptr, 0);
    g_signal_connect_data(entry, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        guint keyval = 0;
        gdk_event_get_keyval(ev, &keyval);
        if (keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter) return 0;
        accept(static_cast<State*>(d));
        return 1;
    }), s, nullptr, 0);
}

inline GtkWidget* label(const char* text, const char* css_class) {
    GtkWidget* l = gtk_label_new(text);
    if (css_class) gtk_style_context_add_class(gtk_widget_get_style_context(l), css_class);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
    return l;
}

inline GtkWidget* field(const std::string& text, int max_length) {
    GtkWidget* e = gtk_entry_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(e), "palette-entry");
    gtk_entry_set_max_length(reinterpret_cast<GtkEntry*>(e), max_length);
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(e), text.c_str());
    return e;
}

}  // namespace detail

// Closes the open window of this browser window like Esc does. False when none is open.
inline bool close_open(GtkWidget* window) {
    if (!window) return false;
    auto* pop = static_cast<GtkWidget*>(g_object_get_data(window, detail::kOpen));
    if (!pop) return false;
    detail::close(static_cast<detail::State*>(g_object_get_data(pop, detail::kState)));
    return true;
}

// Opens the window under `anchor`, a widget of `window`.
inline void open(GtkWidget* window, GtkWidget* anchor, const Spec& spec, Callbacks callbacks) {
    using detail::State;
    close_open(window);
    auto* s = new State;
    s->cb = std::move(callbacks);
    s->choices = bookmark_edit::folder_choices(spec.folders);
    s->saved_folder = spec.folder;
    s->window = window;
    s->pop = gtk_popover_new(anchor);
    g_object_set_data_full(s->pop, detail::kState, s, +[](gpointer p) { delete static_cast<State*>(p); });
    g_object_set_data(window, detail::kOpen, s->pop);
    gtk_style_context_add_class(gtk_widget_get_style_context(s->pop), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(s->pop), GTK_POS_BOTTOM);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);
    gtk_widget_set_size_request(box, spec.width, -1);
    auto add = [box](GtkWidget* w) { gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), w, 0, 0, 0); };
    auto tie = [](GtkWidget* l, GtkWidget* target) {
        gtk_label_set_mnemonic_widget(reinterpret_cast<GtkLabel*>(l), target);
    };

    add(detail::label(spec.just_added ? "Bookmark added" : "Edit bookmark", "panel-title"));

    s->name = detail::field(spec.name, 300);
    s->initial_name = detail::text_of(s->name);
    GtkWidget* name_label = detail::label("Name", "panel-meta");
    tie(name_label, s->name);
    add(name_label);
    add(s->name);

    s->list = gtk_combo_box_text_new();
    for (const auto& c : s->choices) {
        gtk_combo_box_text_append_text(reinterpret_cast<GtkComboBoxText*>(s->list), c.label.c_str());
    }
    gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(s->list),
                             bookmark_edit::start_index(s->choices, spec.folder, spec.last_folder, spec.just_added));
    GtkWidget* folder_label = detail::label("Folder", "panel-meta");
    tie(folder_label, s->list);
    add(folder_label);
    add(s->list);

    s->new_label = detail::label("New folder name", "panel-meta");
    s->new_name = detail::field("", static_cast<int>(BookmarkManager::kMaxFolderBytes));
    tie(s->new_label, s->new_name);
    s->error = detail::label("This folder name cannot be used", nullptr);
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(s->error), 1);
    for (GtkWidget* w : {s->new_label, s->new_name, s->error}) {
        gtk_widget_set_no_show_all(w, 1);
        add(w);
    }

    GtkWidget* buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* remove_btn = gtk_button_new_with_label("Remove");
    gtk_style_context_add_class(gtk_widget_get_style_context(remove_btn), "plain-btn");
    GtkWidget* done_btn = gtk_button_new_with_label("Done");
    gtk_style_context_add_class(gtk_widget_get_style_context(done_btn), "plain-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(done_btn), "bm-active");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(buttons), remove_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(buttons), done_btn, 0, 0, 0);
    add(buttons);

    detail::enter_is_done(s->name, s);
    detail::enter_is_done(s->new_name, s);
    g_signal_connect_data(remove_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        detail::remove(static_cast<State*>(d));
    }), s, nullptr, 0);
    g_signal_connect_data(done_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        detail::accept(static_cast<State*>(d));
    }), s, nullptr, 0);
    g_signal_connect_data(s->list, "changed", reinterpret_cast<GCallback>(+[](GtkComboBox*, gpointer d) {
        auto* st = static_cast<State*>(d);
        gtk_widget_hide(st->error);
        if (detail::selected(st).is_new) {
            gtk_widget_show(st->new_label);
            gtk_widget_show(st->new_name);
            gtk_widget_grab_focus(st->new_name);
        } else {
            gtk_widget_hide(st->new_label);
            gtk_widget_hide(st->new_name);
        }
    }), s, nullptr, 0);
    g_signal_connect_data(s->new_name, "changed", reinterpret_cast<GCallback>(+[](GtkEditable*, gpointer d) {
        gtk_widget_hide(static_cast<State*>(d)->error);
    }), s, nullptr, 0);
    // A released Shift or Ctrl stays inside the window: the browser would take it for a tap on a modifier shortcut,
    // because it never saw the letters typed in between.
    g_signal_connect_data(s->pop, "key-release-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer) -> gboolean {
        guint keyval = 0;
        gdk_event_get_keyval(ev, &keyval);
        return (keyval >= 0xffe1 && keyval <= 0xffee) || keyval == 0xfe03;  // Shift .. Hyper, AltGr
    }), nullptr, nullptr, 0);
    // Esc and a click elsewhere: "closed"; "hide" also covers an anchor that disappears.
    for (const char* signal : {"closed", "hide"}) {
        g_signal_connect_data(s->pop, signal, reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            detail::close(static_cast<State*>(d));
        }), s, nullptr, 0);
    }

    gtk_container_add(reinterpret_cast<GtkContainer*>(s->pop), box);
    gtk_widget_show_all(box);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(s->pop));
    gtk_widget_grab_focus(s->name);
    gtk_editable_select_region(reinterpret_cast<GtkEditable*>(s->name), 0, -1);
}

}  // namespace horeyeus::bookmark_pop
