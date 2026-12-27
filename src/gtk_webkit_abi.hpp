#pragma once
// Hand-written extern "C" ABI of GLib, GTK3 and WebKit2GTK used by the Linux port (no dev headers needed).

#include <cstddef>
#include <cstdint>

extern "C" {

// ==================== GLIB / GOBJECT / GIO ====================
typedef int gboolean;
typedef char gchar;
typedef unsigned int guint;
typedef int gint;
typedef long glong;
typedef unsigned long gulong;
typedef int64_t gint64;
typedef uint64_t guint64;
typedef size_t gsize;
typedef intptr_t gssize;
typedef void* gpointer;
typedef const void* gconstpointer;
typedef gulong GType;
typedef int64_t GTimeSpan;

struct GList {
    gpointer data;
    GList* next;
    GList* prev;
};

struct GError {
    uint32_t domain;
    gint code;
    gchar* message;
};

struct GObject;
struct GCancellable;
struct GAsyncResult;
typedef void (*GCallback)(void);
typedef void (*GClosureNotify)(gpointer data, void* closure);
typedef void (*GAsyncReadyCallback)(GObject* source_object, GAsyncResult* res, gpointer user_data);
typedef gboolean (*GSourceFunc)(gpointer user_data);
typedef void (*GDestroyNotify)(gpointer data);

struct GInputStream;

void g_free(gpointer mem);
const gchar* g_quark_to_string(uint32_t quark);
gpointer g_malloc(gsize n_bytes);
void g_error_free(GError* error);
void g_list_free(GList* list);
GList* g_list_prepend(GList* list, gpointer data);
void g_list_free_full(GList* list, void (*free_func)(gpointer));
GList* g_list_append(GList* list, gpointer data);
guint g_list_length(GList* list);
void g_strfreev(gchar** str_array);
gboolean g_source_remove(guint tag);
guint g_timeout_add(guint interval, GSourceFunc function, gpointer data);
guint g_idle_add(GSourceFunc function, gpointer data);
GInputStream* g_memory_input_stream_new_from_data(const void* data, gssize len, GDestroyNotify destroy);

// Subprocess pipes (goudp:// helper) and custom scheme replies (go:// runtime).
struct GOutputStream;
struct GDataInputStream;
struct GSubprocess;
struct SoupMessageHeaders;
enum GSubprocessFlags : int { G_SUBPROCESS_FLAGS_STDIN_PIPE = 1 << 0, G_SUBPROCESS_FLAGS_STDOUT_PIPE = 1 << 2 };
inline constexpr GSubprocessFlags operator|(GSubprocessFlags a, GSubprocessFlags b) {
    return static_cast<GSubprocessFlags>(static_cast<int>(a) | static_cast<int>(b));
}
enum SoupMessageHeadersType : int { SOUP_MESSAGE_HEADERS_RESPONSE = 1 };
GSubprocess* g_subprocess_newv(const gchar* const* argv, GSubprocessFlags flags, GError** error);
GOutputStream* g_subprocess_get_stdin_pipe(GSubprocess* subprocess);
GInputStream* g_subprocess_get_stdout_pipe(GSubprocess* subprocess);
void g_subprocess_force_exit(GSubprocess* subprocess);
GDataInputStream* g_data_input_stream_new(GInputStream* base_stream);
void g_data_input_stream_read_line_async(GDataInputStream* stream, gint io_priority, GCancellable* cancellable,
                                         GAsyncReadyCallback callback, gpointer user_data);
char* g_data_input_stream_read_line_finish(GDataInputStream* stream, GAsyncResult* result, gsize* length, GError** error);
void g_output_stream_write_all_async(GOutputStream* stream, const void* buffer, gsize count, gint io_priority,
                                     GCancellable* cancellable, GAsyncReadyCallback callback, gpointer user_data);
gboolean g_output_stream_write_all_finish(GOutputStream* stream, GAsyncResult* result, gsize* bytes_written, GError** error);
gboolean g_output_stream_close(GOutputStream* stream, GCancellable* cancellable, GError** error);
uint32_t g_quark_from_static_string(const gchar* string);
GError* g_error_new_literal(uint32_t domain, gint code, const gchar* message);
SoupMessageHeaders* soup_message_headers_new(SoupMessageHeadersType type);
void soup_message_headers_append(SoupMessageHeaders* headers, const char* name, const char* value);

gpointer g_object_new(GType object_type, const gchar* first_property_name, ...);
gpointer g_object_ref(gpointer object);
void g_object_unref(gpointer object);
void g_object_set(gpointer object, const gchar* first_property_name, ...);
gulong g_signal_connect_data(gpointer instance,
                             const gchar* detailed_signal,
                             GCallback c_handler,
                             gpointer data,
                             GClosureNotify destroy_data,
                             int connect_flags);

inline gulong horeyeus_signal_connect(gpointer instance, const gchar* sig, GCallback cb, gpointer data) {
    return g_signal_connect_data(instance, sig, cb, data, nullptr, 0);
}

// ==================== GDK 3 AND GDKPIXBUF ====================
struct GdkScreen;
struct GdkEvent;
struct GdkEventKey;
struct GdkPixbuf;
struct GdkWindow;

GdkPixbuf* gdk_pixbuf_new_from_file_at_scale(const char* filename,
                                             int width,
                                             int height,
                                             gboolean preserve_aspect_ratio,
                                             GError** error);

enum GdkModifierType : guint {
    GDK_SHIFT_MASK = 1u << 0,
    GDK_CONTROL_MASK = 1u << 2,
    GDK_MOD1_MASK = 1u << 3,
    GDK_SUPER_MASK = 1u << 26
};

constexpr gint GDK_ENTER_NOTIFY_MASK = 1 << 12;
constexpr gint GDK_LEAVE_NOTIFY_MASK = 1 << 13;
constexpr gint GDK_BUTTON_PRESS_MASK = 1 << 8;
constexpr gint GDK_BUTTON_PRESS = 4;  // [tabs] B33: middle click on empty tab strip space
constexpr gint GDK_2BUTTON_PRESS = 5;
// GdkWindowEdge (gtk_window_begin_resize_drag)
constexpr gint GDK_WINDOW_EDGE_NORTH_WEST = 0;
constexpr gint GDK_WINDOW_EDGE_NORTH = 1;
constexpr gint GDK_WINDOW_EDGE_NORTH_EAST = 2;
constexpr gint GDK_WINDOW_EDGE_WEST = 3;
constexpr gint GDK_WINDOW_EDGE_EAST = 4;
constexpr gint GDK_WINDOW_EDGE_SOUTH_WEST = 5;
constexpr gint GDK_WINDOW_EDGE_SOUTH = 6;
constexpr gint GDK_WINDOW_EDGE_SOUTH_EAST = 7;

constexpr guint GDK_KEY_colon = 0x03a;
constexpr guint GDK_KEY_Escape = 0xff1b;
constexpr guint GDK_KEY_Return = 0xff0d;
constexpr guint GDK_KEY_Tab = 0xff09;
constexpr guint GDK_KEY_ISO_Left_Tab = 0xfe20;
constexpr guint GDK_KEY_t = 0x074;
constexpr guint GDK_KEY_w = 0x077;
constexpr guint GDK_KEY_l = 0x06c;
constexpr guint GDK_KEY_i = 0x069;
constexpr guint GDK_KEY_r = 0x072;
constexpr guint GDK_KEY_d = 0x064;
constexpr guint GDK_KEY_f = 0x066;
constexpr guint GDK_KEY_plus = 0x02b;
constexpr guint GDK_KEY_equal = 0x03d;
constexpr guint GDK_KEY_minus = 0x02d;
constexpr guint GDK_KEY_c = 0x063;
constexpr guint GDK_KEY_h = 0x068;
constexpr guint GDK_KEY_j = 0x06a;
constexpr guint GDK_KEY_m = 0x06d;
constexpr guint GDK_KEY_p = 0x070;
constexpr guint GDK_KEY_0 = 0x030;
constexpr guint GDK_KEY_1 = 0x031;
constexpr guint GDK_KEY_9 = 0x039;
constexpr guint GDK_KEY_semicolon = 0x03b;
constexpr guint GDK_KEY_comma = 0x02c;
constexpr guint GDK_KEY_backslash = 0x05c;
constexpr guint GDK_KEY_Left = 0xff51;
constexpr guint GDK_KEY_Right = 0xff53;
constexpr guint GDK_KEY_F5 = 0xffc2;
constexpr guint GDK_KEY_F11 = 0xffc8;
constexpr guint GDK_KEY_F12 = 0xffc9;

typedef void* GdkAtom;
struct GtkClipboard;
GdkScreen* gdk_screen_get_default(void);
GdkAtom gdk_atom_intern(const gchar* atom_name, gboolean only_if_exists);
gboolean gdk_event_get_keyval(const GdkEvent* event, guint* keyval);
gboolean gdk_event_get_state(const GdkEvent* event, guint* state);
gboolean gdk_event_get_scroll_direction(const GdkEvent* event, guint* direction);  // [keys] B61 (GDK_SCROLL_UP 0, DOWN 1, LEFT 2, RIGHT 3, SMOOTH 4)
gboolean gdk_event_get_scroll_deltas(const GdkEvent* event, double* delta_x, double* delta_y);  // [keys] B61
gboolean gtk_get_current_event_state(guint* state);  // [keys] B82: Shift+click on the reload button
// [fix] item 1: host-side mouse gestures keep a copy of the right-button press and replay it when no gesture was drawn
GdkEvent* gdk_event_copy(const GdkEvent* event);
void gdk_event_free(GdkEvent* event);
constexpr gint GDK_BUTTON3_MOTION_MASK = 1 << 7;
constexpr gint GDK_BUTTON_RELEASE_MASK = 1 << 9;
constexpr guint GDK_BUTTON3_MASK = 1u << 10;

// ==================== GTK 3 ====================
struct GtkWidget;
struct GtkContainer;
struct GtkWindow;
struct GtkBox;
struct GtkButton;
struct GtkEntry;
struct GtkLabel;
struct GtkNotebook;
struct GtkPaned;
struct GtkPopover;
struct GtkScrolledWindow;
struct GtkProgressBar;
struct GtkStyleContext;
struct GtkStyleProvider;
struct GtkCssProvider;
struct GtkEditable;

enum GtkPositionType : int {
    GTK_POS_LEFT = 0,
    GTK_POS_RIGHT = 1,
    GTK_POS_TOP = 2,
    GTK_POS_BOTTOM = 3
};

enum GtkWindowType : int {
    GTK_WINDOW_TOPLEVEL = 0,
    GTK_WINDOW_POPUP = 1
};

enum GtkOrientation : int {
    GTK_ORIENTATION_HORIZONTAL = 0,
    GTK_ORIENTATION_VERTICAL = 1
};

enum GtkPolicyType : int {
    GTK_POLICY_ALWAYS = 0,
    GTK_POLICY_AUTOMATIC = 1,
    GTK_POLICY_NEVER = 2,
    GTK_POLICY_EXTERNAL = 3  // GTK 3.16+: no scrollbar, and the child's width does not set the minimum
};

enum GtkAlign : int {
    GTK_ALIGN_FILL = 0,
    GTK_ALIGN_START = 1,
    GTK_ALIGN_END = 2,
    GTK_ALIGN_CENTER = 3
};

constexpr guint GTK_STYLE_PROVIDER_PRIORITY_APPLICATION = 600;

void gtk_init(int* argc, char*** argv);
void gtk_main(void);
void gtk_main_quit(void);

GtkWidget* gtk_window_new(GtkWindowType type);
void gtk_window_set_title(GtkWindow* window, const gchar* title);
void gtk_window_set_default_size(GtkWindow* window, gint width, gint height);
void gtk_window_set_icon_name(GtkWindow* window, const gchar* name);
gboolean gtk_window_set_icon_from_file(GtkWindow* window, const gchar* filename, GError** err);
GtkWidget* gtk_window_get_focus(GtkWindow* window);
void gtk_window_set_transient_for(GtkWindow* window, GtkWindow* parent);
void gtk_window_set_modal(GtkWindow* window, gboolean modal);
void gtk_window_set_position(GtkWindow* window, int position);
void gtk_window_fullscreen(GtkWindow* window);
void gtk_window_unfullscreen(GtkWindow* window);
void gtk_window_present(GtkWindow* window);
gboolean gtk_window_is_active(GtkWindow* window);
void gtk_window_set_urgency_hint(GtkWindow* window, gboolean setting);  // [save] B91
void gtk_window_iconify(GtkWindow* window);
void gtk_window_maximize(GtkWindow* window);
void gtk_window_unmaximize(GtkWindow* window);
gboolean gtk_window_is_maximized(GtkWindow* window);
void gtk_window_begin_move_drag(GtkWindow* window, gint button, gint root_x, gint root_y, uint32_t timestamp);
void gtk_window_begin_resize_drag(GtkWindow* window, gint edge, gint button, gint root_x, gint root_y, uint32_t timestamp);
void gtk_window_set_resizable(GtkWindow* window, gboolean resizable);
void gtk_window_set_destroy_with_parent(GtkWindow* window, gboolean setting);

GtkWidget* gtk_box_new(GtkOrientation orientation, gint spacing);
void gtk_box_pack_start(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);
void gtk_box_pack_end(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);
void gtk_box_reorder_child(GtkBox* box, GtkWidget* child, gint position);
void gtk_box_set_child_packing(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding, int pack_type);
struct GtkOrientable;
void gtk_orientable_set_orientation(GtkOrientable* orientable, GtkOrientation orientation);

GtkWidget* gtk_paned_new(GtkOrientation orientation);
void gtk_paned_pack1(GtkPaned* paned, GtkWidget* child, gboolean resize, gboolean shrink);
void gtk_paned_pack2(GtkPaned* paned, GtkWidget* child, gboolean resize, gboolean shrink);
void gtk_paned_set_position(GtkPaned* paned, gint position);

GtkWidget* gtk_notebook_new(void);
void gtk_notebook_set_show_tabs(GtkNotebook* notebook, gboolean show_tabs);
void gtk_notebook_set_show_border(GtkNotebook* notebook, gboolean show_border);
gint gtk_notebook_append_page(GtkNotebook* notebook, GtkWidget* child, GtkWidget* tab_label);
void gtk_notebook_remove_page(GtkNotebook* notebook, gint page_num);
void gtk_notebook_set_current_page(GtkNotebook* notebook, gint page_num);
gint gtk_notebook_page_num(GtkNotebook* notebook, GtkWidget* child);

GtkWidget* gtk_scrolled_window_new(void* hadjustment, void* vadjustment);
void gtk_scrolled_window_set_policy(GtkScrolledWindow* sw, GtkPolicyType hpol, GtkPolicyType vpol);
void gtk_scrolled_window_set_propagate_natural_width(GtkScrolledWindow* sw, gboolean propagate);
void gtk_scrolled_window_set_max_content_width(GtkScrolledWindow* sw, gint width);

GtkWidget* gtk_button_new(void);
GtkWidget* gtk_button_new_with_label(const gchar* label);
void gtk_button_set_label(GtkButton* button, const gchar* label);
void gtk_button_set_image(GtkButton* button, GtkWidget* image);

GtkWidget* gtk_image_new_from_pixbuf(GdkPixbuf* pixbuf);
void gtk_image_set_from_pixbuf(GtkWidget* image, GdkPixbuf* pixbuf);

GtkWidget* gtk_entry_new(void);
void gtk_entry_set_text(GtkEntry* entry, const gchar* text);

// Address-bar recommendations (GtkEntryCompletion over a one-column string list).
struct GtkEntryCompletion;
struct GtkListStore;
struct GtkTreeModel;
struct GtkTreeIter { gint stamp; gpointer user_data; gpointer user_data2; gpointer user_data3; };
inline constexpr GType HOREYEUS_G_TYPE_STRING = 16 << 2;  // G_TYPE_STRING (fundamental 16)
typedef gboolean (*GtkEntryCompletionMatchFunc)(GtkEntryCompletion* completion, const gchar* key, GtkTreeIter* iter,
                                                gpointer user_data);
GtkEntryCompletion* gtk_entry_completion_new(void);
void gtk_entry_set_completion(GtkEntry* entry, GtkEntryCompletion* completion);
void gtk_entry_completion_set_model(GtkEntryCompletion* completion, GtkTreeModel* model);
void gtk_entry_completion_set_text_column(GtkEntryCompletion* completion, gint column);
void gtk_entry_completion_set_match_func(GtkEntryCompletion* completion, GtkEntryCompletionMatchFunc func,
                                         gpointer func_data, GDestroyNotify func_notify);
void gtk_entry_completion_set_minimum_key_length(GtkEntryCompletion* completion, gint length);
void gtk_entry_completion_set_inline_completion(GtkEntryCompletion* completion, gboolean inline_completion);
void gtk_entry_completion_set_popup_completion(GtkEntryCompletion* completion, gboolean popup_completion);
void gtk_entry_completion_set_popup_single_match(GtkEntryCompletion* completion, gboolean popup_single_match);
GtkListStore* gtk_list_store_new(gint n_columns, ...);
void gtk_list_store_clear(GtkListStore* list_store);
void gtk_list_store_insert_with_values(GtkListStore* list_store, GtkTreeIter* iter, gint position, ...);
void gtk_tree_model_get(GtkTreeModel* tree_model, GtkTreeIter* iter, ...);
const gchar* gtk_entry_get_text(GtkEntry* entry);
void gtk_entry_set_placeholder_text(GtkEntry* entry, const gchar* text);
void gtk_entry_set_visibility(GtkEntry* entry, gboolean visible);

// File chooser ("Open PDF...").
struct GtkFileChooser;
struct GtkFileChooserNative;
struct GtkNativeDialog;
struct GtkFileFilter;
GtkFileChooserNative* gtk_file_chooser_native_new(const gchar* title, GtkWindow* parent, gint action,
                                                  const gchar* accept_label, const gchar* cancel_label);
gint gtk_native_dialog_run(GtkNativeDialog* self);
struct GtkDialog;
GtkWidget* gtk_dialog_new(void);
GtkWidget* gtk_dialog_add_button(GtkDialog* dialog, const gchar* button_text, gint response_id);
GtkWidget* gtk_dialog_get_content_area(GtkDialog* dialog);
void gtk_dialog_set_default_response(GtkDialog* dialog, gint response_id);
gint gtk_dialog_run(GtkDialog* dialog);
GtkFileFilter* gtk_file_filter_new(void);
void gtk_file_filter_set_name(GtkFileFilter* filter, const gchar* name);
void gtk_file_filter_add_pattern(GtkFileFilter* filter, const gchar* pattern);
void gtk_file_chooser_add_filter(GtkFileChooser* chooser, GtkFileFilter* filter);
gchar* gtk_file_chooser_get_filename(GtkFileChooser* chooser);
gboolean gtk_file_chooser_set_current_folder(GtkFileChooser* chooser, const gchar* filename);
void gtk_file_chooser_set_current_name(GtkFileChooser* chooser, const gchar* name);
void gtk_file_chooser_set_do_overwrite_confirmation(GtkFileChooser* chooser, gboolean do_overwrite_confirmation);
void gtk_entry_set_max_length(GtkEntry* entry, gint max);
void gtk_entry_set_width_chars(GtkEntry* entry, gint n_chars);
void gtk_entry_set_max_width_chars(GtkEntry* entry, gint n_chars);
void gtk_editable_select_region(GtkEditable* editable, gint start_pos, gint end_pos);
// [sugg] B93/A35: inline address completion and paste-and-go.
gboolean gtk_editable_get_selection_bounds(GtkEditable* editable, gint* start, gint* end);
gint gtk_editable_get_position(GtkEditable* editable);
void gtk_editable_insert_text(GtkEditable* editable, const gchar* new_text, gint new_text_length, gint* position);
typedef void (*GtkClipboardTextReceivedFunc)(GtkClipboard* clipboard, const gchar* text, gpointer user_data);
void gtk_clipboard_request_text(GtkClipboard* clipboard, GtkClipboardTextReceivedFunc callback, gpointer user_data);

GtkWidget* gtk_label_new(const gchar* str);
void gtk_label_set_text(GtkLabel* label, const gchar* str);
void gtk_label_set_line_wrap(GtkLabel* label, gboolean wrap);
void gtk_label_set_line_wrap_mode(GtkLabel* label, int pango_wrap_mode);
void gtk_label_set_xalign(GtkLabel* label, float xalign);
void gtk_label_set_mnemonic_widget(GtkLabel* label, GtkWidget* widget);
void gtk_label_set_selectable(GtkLabel* label, gboolean setting);
void gtk_label_set_ellipsize(GtkLabel* label, int mode);
void gtk_label_set_max_width_chars(GtkLabel* label, gint n_chars);
void gtk_label_set_width_chars(GtkLabel* label, gint n_chars);

// GtkRevealer (new-tab slide-in)
struct GtkRevealer;
constexpr int GTK_REVEALER_TRANSITION_TYPE_NONE = 0;
constexpr int GTK_REVEALER_TRANSITION_TYPE_SLIDE_RIGHT = 2;
constexpr int GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN = 5;
GtkWidget* gtk_revealer_new(void);
void gtk_revealer_set_transition_type(GtkRevealer* revealer, int transition);
void gtk_revealer_set_transition_duration(GtkRevealer* revealer, guint duration);
void gtk_revealer_set_reveal_child(GtkRevealer* revealer, gboolean reveal_child);

struct GtkComboBox;
struct GtkComboBoxText;
GtkWidget* gtk_combo_box_text_new(void);
void gtk_combo_box_text_append_text(GtkComboBoxText* combo_box, const gchar* text);
void gtk_combo_box_set_active(GtkComboBox* combo_box, gint index_);
gint gtk_combo_box_get_active(GtkComboBox* combo_box);

GtkWidget* gtk_progress_bar_new(void);
void gtk_progress_bar_set_fraction(GtkProgressBar* pbar, double fraction);

void gtk_container_add(GtkContainer* container, GtkWidget* widget);
void gtk_container_remove(GtkContainer* container, GtkWidget* widget);
GList* gtk_container_get_children(GtkContainer* container);

void gtk_widget_show(GtkWidget* widget);
void gtk_widget_show_all(GtkWidget* widget);
void gtk_widget_hide(GtkWidget* widget);
void gtk_widget_destroy(GtkWidget* widget);
void gtk_widget_set_sensitive(GtkWidget* widget, gboolean sensitive);
void gtk_widget_grab_focus(GtkWidget* widget);
gboolean gtk_widget_has_focus(GtkWidget* widget);
gboolean gtk_widget_is_visible(GtkWidget* widget);
void gtk_widget_set_size_request(GtkWidget* widget, gint width, gint height);
void gtk_widget_get_size_request(GtkWidget* widget, gint* width, gint* height);
void gtk_widget_get_preferred_width(GtkWidget* widget, gint* minimum_width, gint* natural_width);
void gtk_widget_set_tooltip_text(GtkWidget* widget, const gchar* text);
// [tabs] B51: tab tooltips are built when asked (query-tooltip), always as plain text
void gtk_widget_set_has_tooltip(GtkWidget* widget, gboolean has_tooltip);
struct GtkTooltip;
void gtk_tooltip_set_text(GtkTooltip* tooltip, const gchar* text);
void gtk_widget_set_hexpand(GtkWidget* widget, gboolean expand);
void gtk_widget_set_vexpand(GtkWidget* widget, gboolean expand);
void gtk_widget_set_halign(GtkWidget* widget, GtkAlign align);
void gtk_widget_set_name(GtkWidget* widget, const gchar* name);
void gtk_widget_add_events(GtkWidget* widget, gint events);
gboolean gtk_widget_event(GtkWidget* widget, GdkEvent* event);  // [fix] item 1: replay of the held right-button press
GtkWidget* gtk_event_box_new(void);
void gtk_event_box_set_visible_window(GtkWidget* event_box, gboolean visible_window);
struct GtkAllocation { int x; int y; int width; int height; };
gboolean gtk_widget_get_visible(GtkWidget* widget);
GdkWindow* gtk_widget_get_window(GtkWidget* widget);
void gtk_widget_get_allocation(GtkWidget* widget, GtkAllocation* allocation);
gint gdk_event_get_event_type(const GdkEvent* event);
gint gdk_window_get_origin(GdkWindow* window, gint* x, gint* y);
GtkWidget* gtk_widget_get_parent(GtkWidget* widget);
gint gtk_widget_get_allocated_width(GtkWidget* widget);
GtkStyleContext* gtk_widget_get_style_context(GtkWidget* widget);
void gtk_style_context_add_class(GtkStyleContext* context, const gchar* class_name);
void gtk_style_context_remove_class(GtkStyleContext* context, const gchar* class_name);

GtkCssProvider* gtk_css_provider_new(void);
gboolean gtk_css_provider_load_from_data(GtkCssProvider* provider, const gchar* data, gssize length, GError** error);
void gtk_style_context_add_provider_for_screen(GdkScreen* screen, GtkStyleProvider* provider, guint priority);
void gtk_style_context_remove_provider_for_screen(GdkScreen* screen, GtkStyleProvider* provider);

// Per-widget style provider + frame-clock tick (tab drag slide animation).
struct GdkFrameClock;
struct GtkBorder { int16_t left, right, top, bottom; };
typedef gboolean (*GtkTickCallback)(GtkWidget* widget, GdkFrameClock* frame_clock, gpointer user_data);
void gtk_style_context_add_provider(GtkStyleContext* context, GtkStyleProvider* provider, guint priority);
void gtk_style_context_remove_provider(GtkStyleContext* context, GtkStyleProvider* provider);
void gtk_style_context_get_margin(GtkStyleContext* context, guint state, GtkBorder* margin);
void gtk_style_context_get_border(GtkStyleContext* context, guint state, GtkBorder* border);
void gtk_style_context_get_padding(GtkStyleContext* context, guint state, GtkBorder* padding);
guint gtk_widget_add_tick_callback(GtkWidget* widget, GtkTickCallback callback, gpointer user_data, GDestroyNotify notify);
void gtk_widget_remove_tick_callback(GtkWidget* widget, guint id);
gint64 gdk_frame_clock_get_frame_time(GdkFrameClock* frame_clock);
gint64 g_get_monotonic_time(void);

GtkWidget* gtk_popover_new(GtkWidget* relative_to);
void gtk_popover_set_relative_to(GtkPopover* popover, GtkWidget* relative_to);
void gtk_popover_set_position(GtkPopover* popover, GtkPositionType position);
// Quick find palette: centred under a point of the page area. GdkRectangle has the layout of GtkAllocation.
void gtk_popover_set_pointing_to(GtkPopover* popover, const GtkAllocation* rect);
void gtk_popover_popup(GtkPopover* popover);
void gtk_popover_popdown(GtkPopover* popover);
// Address-bar suggestions: a popover that never takes the keyboard, rows that never take focus.
void gtk_popover_set_modal(GtkPopover* popover, gboolean modal);
void gtk_widget_set_can_focus(GtkWidget* widget, gboolean can_focus);
void gtk_widget_set_focus_on_click(GtkWidget* widget, gboolean focus_on_click);
GtkWidget* gtk_separator_new(GtkOrientation orientation);
void gtk_widget_set_margin_start(GtkWidget* widget, gint margin);
void gtk_widget_set_margin_end(GtkWidget* widget, gint margin);
void gtk_widget_set_margin_top(GtkWidget* widget, gint margin);
void gtk_widget_set_margin_bottom(GtkWidget* widget, gint margin);
GtkClipboard* gtk_clipboard_get(GdkAtom selection);
void gtk_clipboard_set_text(GtkClipboard* clipboard, const gchar* text, gint len);
void gtk_clipboard_set_image(GtkClipboard* clipboard, GdkPixbuf* pixbuf);

// ==================== SOUP 3 ====================
struct SoupCookie;
const char* soup_cookie_get_name(SoupCookie* cookie);
const char* soup_cookie_get_value(SoupCookie* cookie);
const char* soup_cookie_get_domain(SoupCookie* cookie);
const char* soup_cookie_get_path(SoupCookie* cookie);
gboolean soup_cookie_get_secure(SoupCookie* cookie);
gboolean soup_cookie_get_http_only(SoupCookie* cookie);
void soup_cookie_free(SoupCookie* cookie);
struct GDateTime;
GDateTime* soup_cookie_get_expires(SoupCookie* cookie);
gint64 g_date_time_to_unix(GDateTime* datetime);
GDateTime* g_date_time_new_from_unix_utc(gint64 t);
void g_date_time_unref(GDateTime* datetime);
enum SoupSameSitePolicy { SOUP_SAME_SITE_POLICY_NONE = 0, SOUP_SAME_SITE_POLICY_LAX = 1, SOUP_SAME_SITE_POLICY_STRICT = 2 };
SoupCookie* soup_cookie_new(const char* name, const char* value, const char* domain, const char* path, int max_age);
void soup_cookie_set_expires(SoupCookie* cookie, GDateTime* expires);
void soup_cookie_set_secure(SoupCookie* cookie, gboolean secure);
void soup_cookie_set_http_only(SoupCookie* cookie, gboolean http_only);
SoupSameSitePolicy soup_cookie_get_same_site_policy(SoupCookie* cookie);
void soup_cookie_set_same_site_policy(SoupCookie* cookie, SoupSameSitePolicy policy);

// ==================== JAVASCRIPTCORE ====================
struct JSCValue;
struct JSCContext;
gboolean jsc_value_is_string(JSCValue* value);
gboolean jsc_value_is_boolean(JSCValue* value);
gboolean jsc_value_is_null(JSCValue* value);
gboolean jsc_value_is_undefined(JSCValue* value);
gboolean jsc_value_to_boolean(JSCValue* value);
gchar* jsc_value_to_string(JSCValue* value);
JSCContext* jsc_value_get_context(JSCValue* value);
JSCValue* jsc_value_new_string(JSCContext* context, const char* string);

// ==================== WEBKIT2GTK 4.1 ====================
struct WebKitWebsiteDataManager;
struct WebKitWebsiteData;
struct WebKitWebContext;
struct WebKitCookieManager;
struct WebKitUserContentManager;
struct WebKitUserScript;
struct WebKitJavascriptResult;
struct WebKitWebView;
struct WebKitSettings;
struct WebKitURIRequest;
struct WebKitURISchemeRequest;
struct WebKitNavigationAction;
struct WebKitPolicyDecision;
struct WebKitNavigationPolicyDecision;
struct WebKitResponsePolicyDecision;
struct WebKitFindController;
struct WebKitNetworkProxySettings;
struct WebKitDownload;
struct WebKitURIResponse;

typedef void (*WebKitURISchemeRequestCallback)(WebKitURISchemeRequest* request, gpointer user_data);

enum WebKitWebsiteDataTypes : guint {
    WEBKIT_WEBSITE_DATA_MEMORY_CACHE = 1u << 0,
    WEBKIT_WEBSITE_DATA_DISK_CACHE = 1u << 1,
    WEBKIT_WEBSITE_DATA_OFFLINE_APPLICATION_CACHE = 1u << 2,
    WEBKIT_WEBSITE_DATA_SESSION_STORAGE = 1u << 3,
    WEBKIT_WEBSITE_DATA_LOCAL_STORAGE = 1u << 4,
    WEBKIT_WEBSITE_DATA_WEBSQL_DATABASES = 1u << 5,
    WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES = 1u << 6,
    WEBKIT_WEBSITE_DATA_PLUGIN_DATA = 1u << 7,
    WEBKIT_WEBSITE_DATA_COOKIES = 1u << 8,
    WEBKIT_WEBSITE_DATA_DEVICE_ID_HASH_SALT = 1u << 9,
    WEBKIT_WEBSITE_DATA_HSTS_CACHE = 1u << 10,
    WEBKIT_WEBSITE_DATA_ITP = 1u << 11,
    WEBKIT_WEBSITE_DATA_SERVICE_WORKER_REGISTRATIONS = 1u << 12,
    WEBKIT_WEBSITE_DATA_DOM_CACHE = 1u << 13,
    WEBKIT_WEBSITE_DATA_ALL_CACHES =
        WEBKIT_WEBSITE_DATA_MEMORY_CACHE |
        WEBKIT_WEBSITE_DATA_DISK_CACHE |
        WEBKIT_WEBSITE_DATA_OFFLINE_APPLICATION_CACHE |
        WEBKIT_WEBSITE_DATA_HSTS_CACHE |
        WEBKIT_WEBSITE_DATA_DOM_CACHE
};

enum WebKitNetworkProxyMode : int {
    WEBKIT_NETWORK_PROXY_MODE_DEFAULT = 0,
    WEBKIT_NETWORK_PROXY_MODE_NO_PROXY = 1,
    WEBKIT_NETWORK_PROXY_MODE_CUSTOM = 2
};

enum WebKitCookiePersistentStorage : int {
    WEBKIT_COOKIE_PERSISTENT_STORAGE_TEXT = 0,
    WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE = 1
};

enum WebKitCookieAcceptPolicy : int {
    WEBKIT_COOKIE_POLICY_ACCEPT_ALWAYS = 0,
    WEBKIT_COOKIE_POLICY_ACCEPT_NEVER = 1,
    WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY = 2
};

enum WebKitUserContentInjectedFrames : int {
    WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES = 0,
    WEBKIT_USER_CONTENT_INJECT_TOP_FRAME = 1
};

enum WebKitUserScriptInjectionTime : int {
    WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START = 0,
    WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END = 1
};

enum WebKitNavigationType : int {
    WEBKIT_NAVIGATION_TYPE_LINK_CLICKED = 0,
    WEBKIT_NAVIGATION_TYPE_FORM_SUBMITTED = 1,
    WEBKIT_NAVIGATION_TYPE_BACK_FORWARD = 2,
    WEBKIT_NAVIGATION_TYPE_RELOAD = 3,
    WEBKIT_NAVIGATION_TYPE_FORM_RESUBMITTED = 4,
    WEBKIT_NAVIGATION_TYPE_OTHER = 5
};

enum WebKitLoadEvent : int {
    WEBKIT_LOAD_STARTED = 0,
    WEBKIT_LOAD_REDIRECTED = 1,
    WEBKIT_LOAD_COMMITTED = 2,
    WEBKIT_LOAD_FINISHED = 3
};

enum WebKitCacheModel : int {
    WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER = 0,
    WEBKIT_CACHE_MODEL_WEB_BROWSER = 1,
    WEBKIT_CACHE_MODEL_DOCUMENT_BROWSER = 2
};

enum WebKitPolicyDecisionType : int {
    WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION = 0,
    WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION = 1,
    WEBKIT_POLICY_DECISION_TYPE_RESPONSE = 2
};

enum WebKitHardwareAccelerationPolicy : int {
    WEBKIT_HARDWARE_ACCELERATION_POLICY_ON_DEMAND = 0,
    WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS = 1,
    WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER = 2
};

enum WebKitFindOptions : guint {
    WEBKIT_FIND_OPTIONS_NONE = 0,
    WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE = 1u << 0,
    WEBKIT_FIND_OPTIONS_WRAP_AROUND = 1u << 4
};

WebKitNetworkProxySettings* webkit_network_proxy_settings_new(const gchar* default_proxy_uri,
                                                              const gchar* const* ignore_hosts);
void webkit_network_proxy_settings_free(WebKitNetworkProxySettings* proxy_settings);

WebKitWebsiteDataManager* webkit_website_data_manager_new(const gchar* first_option_name, ...);
WebKitWebsiteDataManager* webkit_website_data_manager_new_ephemeral(void);
gboolean webkit_website_data_manager_is_ephemeral(WebKitWebsiteDataManager* manager);
void webkit_website_data_manager_set_network_proxy_settings(WebKitWebsiteDataManager* manager,
                                                            WebKitNetworkProxyMode proxy_mode,
                                                            WebKitNetworkProxySettings* proxy_settings);
WebKitCookieManager* webkit_website_data_manager_get_cookie_manager(WebKitWebsiteDataManager* manager);
void webkit_website_data_manager_set_itp_enabled(WebKitWebsiteDataManager* manager, gboolean enabled);
void webkit_website_data_manager_clear(WebKitWebsiteDataManager* manager,
                                       WebKitWebsiteDataTypes types,
                                       GTimeSpan timespan,
                                       GCancellable* cancellable,
                                       GAsyncReadyCallback callback,
                                       gpointer user_data);
void webkit_website_data_manager_fetch(WebKitWebsiteDataManager* manager,
                                       WebKitWebsiteDataTypes types,
                                       GCancellable* cancellable,
                                       GAsyncReadyCallback callback,
                                       gpointer user_data);
GList* webkit_website_data_manager_fetch_finish(WebKitWebsiteDataManager* manager,
                                                GAsyncResult* result,
                                                GError** error);
void webkit_website_data_manager_remove(WebKitWebsiteDataManager* manager,
                                        WebKitWebsiteDataTypes types,
                                        GList* website_data,
                                        GCancellable* cancellable,
                                        GAsyncReadyCallback callback,
                                        gpointer user_data);
const char* webkit_website_data_get_name(WebKitWebsiteData* data);
void webkit_website_data_unref(WebKitWebsiteData* data);

WebKitWebContext* webkit_web_context_new_with_website_data_manager(WebKitWebsiteDataManager* manager);
void webkit_web_context_set_cache_model(WebKitWebContext* context, WebKitCacheModel cache_model);
void webkit_web_context_clear_cache(WebKitWebContext* context);
struct WebKitFaviconDatabase;
void webkit_web_context_set_favicon_database_directory(WebKitWebContext* context, const gchar* path);
void webkit_web_context_set_spell_checking_enabled(WebKitWebContext* context, gboolean enabled);
void webkit_web_context_set_spell_checking_languages(WebKitWebContext* context, const gchar* const* languages);
WebKitFaviconDatabase* webkit_web_context_get_favicon_database(WebKitWebContext* context);
void webkit_favicon_database_clear(WebKitFaviconDatabase* database);
WebKitCookieManager* webkit_web_context_get_cookie_manager(WebKitWebContext* context);
void webkit_web_context_register_uri_scheme(WebKitWebContext* context,
                                            const gchar* scheme,
                                            WebKitURISchemeRequestCallback callback,
                                            gpointer user_data,
                                            GDestroyNotify user_data_destroy_func);
const gchar* webkit_uri_scheme_request_get_uri(WebKitURISchemeRequest* request);
WebKitWebView* webkit_uri_scheme_request_get_web_view(WebKitURISchemeRequest* request);
void webkit_uri_scheme_request_finish(WebKitURISchemeRequest* request,
                                      GInputStream* stream,
                                      gint64 stream_length,
                                      const gchar* content_type);

struct WebKitSecurityManager;
struct WebKitURISchemeResponse;
WebKitSecurityManager* webkit_web_context_get_security_manager(WebKitWebContext* context);
void webkit_security_manager_register_uri_scheme_as_secure(WebKitSecurityManager* manager, const gchar* scheme);
void webkit_security_manager_register_uri_scheme_as_cors_enabled(WebKitSecurityManager* manager, const gchar* scheme);
void webkit_uri_scheme_request_finish_error(WebKitURISchemeRequest* request, GError* error);
WebKitURISchemeResponse* webkit_uri_scheme_response_new(GInputStream* stream, gint64 stream_length);
void webkit_uri_scheme_response_set_content_type(WebKitURISchemeResponse* response, const gchar* content_type);
void webkit_uri_scheme_response_set_http_headers(WebKitURISchemeResponse* response, SoupMessageHeaders* headers);
void webkit_uri_scheme_request_finish_with_response(WebKitURISchemeRequest* request, WebKitURISchemeResponse* response);

void webkit_cookie_manager_set_persistent_storage(WebKitCookieManager* cookie_manager,
                                                  const gchar* filename,
                                                  WebKitCookiePersistentStorage storage);
void webkit_cookie_manager_set_accept_policy(WebKitCookieManager* cookie_manager,
                                             WebKitCookieAcceptPolicy policy);
void webkit_cookie_manager_get_all_cookies(WebKitCookieManager* cookie_manager,
                                          GCancellable* cancellable,
                                          GAsyncReadyCallback callback,
                                          gpointer user_data);
GList* webkit_cookie_manager_get_all_cookies_finish(WebKitCookieManager* cookie_manager,
                                                    GAsyncResult* result,
                                                    GError** error);
void webkit_cookie_manager_delete_cookie(WebKitCookieManager* cookie_manager,
                                         SoupCookie* cookie,
                                         GCancellable* cancellable,
                                         GAsyncReadyCallback callback,
                                         gpointer user_data);
void webkit_cookie_manager_delete_all_cookies(WebKitCookieManager* cookie_manager);
gboolean webkit_cookie_manager_delete_cookie_finish(WebKitCookieManager* cookie_manager, GAsyncResult* result, GError** error);
void webkit_cookie_manager_add_cookie(WebKitCookieManager* cookie_manager, SoupCookie* cookie, GCancellable* cancellable,
                                      GAsyncReadyCallback callback, gpointer user_data);
gboolean webkit_cookie_manager_add_cookie_finish(WebKitCookieManager* cookie_manager, GAsyncResult* result, GError** error);
struct GMainContext;
gboolean g_main_context_iteration(GMainContext* context, gboolean may_block);

WebKitUserContentManager* webkit_user_content_manager_new(void);
struct WebKitWebInspector;
WebKitWebInspector* webkit_web_view_get_inspector(WebKitWebView* view);
void webkit_web_inspector_show(WebKitWebInspector* inspector);
WebKitUserScript* webkit_user_script_new(const gchar* source,
                                         WebKitUserContentInjectedFrames injected_frames,
                                         WebKitUserScriptInjectionTime injection_time,
                                         const gchar* const* allow_list,
                                         const gchar* const* block_list);
void webkit_user_script_unref(WebKitUserScript* user_script);
void webkit_user_content_manager_add_script(WebKitUserContentManager* manager, WebKitUserScript* script);
void webkit_user_content_manager_remove_all_scripts(WebKitUserContentManager* manager);
struct GBytes;
GBytes* g_bytes_new(const void* data, gsize size);
void g_bytes_unref(GBytes* bytes);
struct WebKitUserContentFilterStore;
struct WebKitUserContentFilter;
WebKitUserContentFilterStore* webkit_user_content_filter_store_new(const gchar* storage_path);
void webkit_user_content_filter_store_save(WebKitUserContentFilterStore* store, const gchar* identifier, GBytes* source,
                                           GCancellable* cancellable, GAsyncReadyCallback callback, gpointer user_data);
WebKitUserContentFilter* webkit_user_content_filter_store_save_finish(WebKitUserContentFilterStore* store, GAsyncResult* result,
                                                                      GError** error);
void webkit_user_content_manager_add_filter(WebKitUserContentManager* manager, WebKitUserContentFilter* filter);
void webkit_user_content_manager_remove_all_filters(WebKitUserContentManager* manager);
void webkit_user_content_filter_unref(WebKitUserContentFilter* filter);
gboolean webkit_user_content_manager_register_script_message_handler(WebKitUserContentManager* manager,
                                                                     const gchar* name);
void webkit_user_content_manager_unregister_script_message_handler(WebKitUserContentManager* manager, const gchar* name);
JSCValue* webkit_javascript_result_get_js_value(WebKitJavascriptResult* js_result);

// WebKitGTK >= 2.40 script-message replies ("script-message-with-reply-received::<name>" passes
// JSCValue* + WebKitScriptMessageReply* and returns gboolean). Never linked directly: resolved with
// dlsym at runtime so the browser still loads on older WebKitGTK (passkeys then fall back to
// webkit_web_view_evaluate_javascript replies).
struct WebKitScriptMessageReply;
typedef gboolean (*HoreyeusRegisterMessageHandlerWithReplyFn)(WebKitUserContentManager* manager,
                                                              const gchar* name,
                                                              const gchar* world_name);
typedef WebKitScriptMessageReply* (*HoreyeusScriptMessageReplyRefFn)(WebKitScriptMessageReply* reply);
typedef void (*HoreyeusScriptMessageReplyUnrefFn)(WebKitScriptMessageReply* reply);
typedef void (*HoreyeusScriptMessageReplyReturnValueFn)(WebKitScriptMessageReply* reply, JSCValue* value);

GType webkit_web_view_get_type(void);
void webkit_web_view_load_uri(WebKitWebView* web_view, const gchar* uri);
struct GFile;
GFile* g_file_new_for_path(const char* path);
typedef gint WebKitSaveMode;  // WEBKIT_SAVE_MODE_MHTML = 0
void webkit_web_view_save_to_file(WebKitWebView* web_view, GFile* file, WebKitSaveMode save_mode, GCancellable* cancellable,
                                  GAsyncReadyCallback callback, gpointer user_data);
gboolean webkit_web_view_save_to_file_finish(WebKitWebView* web_view, GAsyncResult* result, GError** error);
// [save] A65: print a page to a PDF file (WebKitPrintOperation + GtkPrintSettings "output-uri"). All present in libwebkit2gtk-4.1 / libgtk-3.
struct WebKitPrintOperation;
struct GtkPrintSettings;
struct GtkPrinter;
typedef gint WebKitPrintOperationResponse;  // WEBKIT_PRINT_OPERATION_RESPONSE_PRINT = 0, _CANCEL = 1
WebKitPrintOperation* webkit_print_operation_new(WebKitWebView* web_view);
void webkit_print_operation_set_print_settings(WebKitPrintOperation* op, GtkPrintSettings* settings);
void webkit_print_operation_print(WebKitPrintOperation* op);
WebKitPrintOperationResponse webkit_print_operation_run_dialog(WebKitPrintOperation* op, GtkWindow* parent);
GtkPrintSettings* gtk_print_settings_new(void);
void gtk_print_settings_set(GtkPrintSettings* settings, const gchar* key, const gchar* value);
typedef gboolean (*GtkPrinterFunc)(GtkPrinter* printer, gpointer data);
void gtk_enumerate_printers(GtkPrinterFunc func, gpointer data, GDestroyNotify destroy, gboolean wait);
const gchar* gtk_printer_get_name(GtkPrinter* printer);
const gchar* g_dgettext(const gchar* domain, const gchar* msgid);
// [save] A66/B91: desktop notifications over the freedesktop notification service (session bus, GIO and GLib, already linked).
struct GVariant;
struct GVariantType;
struct GVariantBuilder;
struct GDBusConnection;
typedef void (*GDBusSignalCallback)(GDBusConnection* connection, const gchar* sender_name, const gchar* object_path,
                                    const gchar* interface_name, const gchar* signal_name, GVariant* parameters, gpointer user_data);
void g_bus_get(gint bus_type, GCancellable* cancellable, GAsyncReadyCallback callback, gpointer user_data);  // G_BUS_TYPE_SESSION = 2
GDBusConnection* g_bus_get_finish(GAsyncResult* res, GError** error);
void g_dbus_connection_call(GDBusConnection* connection, const gchar* bus_name, const gchar* object_path, const gchar* interface_name,
                            const gchar* method_name, GVariant* parameters, const GVariantType* reply_type, gint flags, gint timeout_msec,
                            GCancellable* cancellable, GAsyncReadyCallback callback, gpointer user_data);
GVariant* g_dbus_connection_call_finish(GDBusConnection* connection, GAsyncResult* res, GError** error);
guint g_dbus_connection_signal_subscribe(GDBusConnection* connection, const gchar* sender, const gchar* interface_name,
                                         const gchar* member, const gchar* object_path, const gchar* arg0, gint flags,
                                         GDBusSignalCallback callback, gpointer user_data, GDestroyNotify user_data_free_func);
GVariant* g_variant_new(const gchar* format_string, ...);
GVariant* g_variant_new_string(const gchar* string);
GVariant* g_variant_new_strv(const gchar* const* strv, gssize length);
void g_variant_get(GVariant* value, const gchar* format_string, ...);
void g_variant_unref(GVariant* value);
GVariantBuilder* g_variant_builder_new(const GVariantType* type);
void g_variant_builder_add(GVariantBuilder* builder, const gchar* format_string, ...);
GVariant* g_variant_builder_end(GVariantBuilder* builder);
void g_variant_builder_unref(GVariantBuilder* builder);
void webkit_web_view_load_html(WebKitWebView* web_view, const gchar* content, const gchar* base_uri);
void webkit_web_view_load_alternate_html(WebKitWebView* web_view, const gchar* content, const gchar* content_uri,
                                         const gchar* base_uri);
const gchar* webkit_web_view_get_uri(WebKitWebView* web_view);
struct WebKitWebResource;
WebKitWebResource* webkit_web_view_get_main_resource(WebKitWebView* web_view);
void webkit_web_resource_get_data(WebKitWebResource* resource, GCancellable* cancellable, GAsyncReadyCallback callback,
                                  gpointer user_data);
unsigned char* webkit_web_resource_get_data_finish(WebKitWebResource* resource, GAsyncResult* result, gsize* length, GError** error);
struct GTlsCertificate;
gboolean webkit_web_view_get_tls_info(WebKitWebView* web_view, GTlsCertificate** certificate, guint* errors);
const gchar* webkit_web_view_get_title(WebKitWebView* web_view);
double webkit_web_view_get_estimated_load_progress(WebKitWebView* web_view);
gboolean webkit_web_view_is_loading(WebKitWebView* web_view);
// Memory saver: the history of a view is kept as session state while its page is unloaded, and restored on wake-up.
struct WebKitWebViewSessionState;
struct WebKitBackForwardList;
struct WebKitBackForwardListItem;
WebKitWebViewSessionState* webkit_web_view_get_session_state(WebKitWebView* web_view);
void webkit_web_view_restore_session_state(WebKitWebView* web_view, const WebKitWebViewSessionState* state);
void webkit_web_view_session_state_unref(WebKitWebViewSessionState* state);
WebKitBackForwardList* webkit_web_view_get_back_forward_list(WebKitWebView* web_view);
WebKitBackForwardListItem* webkit_back_forward_list_get_current_item(WebKitBackForwardList* back_forward_list);
void webkit_web_view_go_to_back_forward_list_item(WebKitWebView* web_view, WebKitBackForwardListItem* list_item);
void webkit_web_view_go_back(WebKitWebView* web_view);
void webkit_web_view_go_forward(WebKitWebView* web_view);
gboolean webkit_web_view_can_go_back(WebKitWebView* web_view);
gboolean webkit_web_view_can_go_forward(WebKitWebView* web_view);
void webkit_web_view_reload(WebKitWebView* web_view);
void webkit_web_view_reload_bypass_cache(WebKitWebView* web_view);  // [keys] B82
void webkit_web_view_stop_loading(WebKitWebView* web_view);
void webkit_web_view_set_zoom_level(WebKitWebView* web_view, double zoom_level);
double webkit_web_view_get_zoom_level(WebKitWebView* web_view);
WebKitSettings* webkit_web_view_get_settings(WebKitWebView* web_view);
void webkit_settings_set_hardware_acceleration_policy(WebKitSettings* settings,
                                                      WebKitHardwareAccelerationPolicy policy);
void webkit_settings_set_enable_javascript(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_javascript_markup(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_user_agent(WebKitSettings* settings, const gchar* user_agent);
void webkit_settings_set_javascript_can_open_windows_automatically(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_developer_extras(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_dns_prefetching(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_hyperlink_auditing(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_fullscreen(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_media(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_mediasource(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_media_capabilities(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_webaudio(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_webgl(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_accelerated_2d_canvas(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_smooth_scrolling(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_minimum_font_size(WebKitSettings* settings, guint font_size);
void webkit_settings_set_enable_page_cache(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_encrypted_media(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_site_specific_quirks(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_enable_caret_browsing(WebKitSettings* settings, gboolean enabled);  // [keys] A85
void webkit_settings_set_zoom_text_only(WebKitSettings* settings, gboolean zoom_text_only);  // [keys] A87
void webkit_settings_set_media_playback_allows_inline(WebKitSettings* settings, gboolean enabled);
void webkit_settings_set_media_playback_requires_user_gesture(WebKitSettings* settings, gboolean enabled);
gboolean webkit_web_view_is_playing_audio(WebKitWebView* web_view);
void webkit_web_view_set_is_muted(WebKitWebView* web_view, gboolean muted);
gboolean webkit_web_view_get_is_muted(WebKitWebView* web_view);
WebKitFindController* webkit_web_view_get_find_controller(WebKitWebView* web_view);
GtkWidget* gtk_overlay_new(void);  // [keys] A31
void gtk_overlay_add_overlay(GtkWidget* overlay, GtkWidget* widget);  // [keys] A31 (a GtkOverlay*)
void gtk_overlay_set_overlay_pass_through(GtkWidget* overlay, GtkWidget* widget, gboolean pass_through);  // [keys] A31
void webkit_find_controller_search(WebKitFindController* fc, const gchar* search_text, guint find_options, guint max_match_count);
void webkit_find_controller_search_next(WebKitFindController* fc);
void webkit_find_controller_search_previous(WebKitFindController* fc);
void webkit_find_controller_search_finish(WebKitFindController* fc);

void webkit_web_view_evaluate_javascript(WebKitWebView* web_view,
                                         const gchar* script,
                                         gint64 length,
                                         const gchar* world_name,
                                         const gchar* source_uri,
                                         GCancellable* cancellable,
                                         GAsyncReadyCallback callback,
                                         gpointer user_data);
JSCValue* webkit_web_view_evaluate_javascript_finish(WebKitWebView* web_view,
                                                     GAsyncResult* result,
                                                     GError** error);

WebKitNavigationAction* webkit_navigation_policy_decision_get_navigation_action(WebKitNavigationPolicyDecision* decision);
WebKitURIRequest* webkit_navigation_action_get_request(WebKitNavigationAction* navigation);
gboolean webkit_navigation_action_is_user_gesture(WebKitNavigationAction* navigation);
WebKitNavigationType webkit_navigation_action_get_navigation_type(WebKitNavigationAction* navigation);
// [life] A43: the mouse button (1 left, 2 middle, 0 none) and the GdkModifierType bits of the click that started a navigation.
guint webkit_navigation_action_get_mouse_button(WebKitNavigationAction* navigation);
guint webkit_navigation_action_get_modifiers(WebKitNavigationAction* navigation);
// [life] A44: page context menu ("context-menu" signal: view, WebKitContextMenu*, GdkEvent*, WebKitHitTestResult*, user data).
struct WebKitContextMenu;
struct WebKitContextMenuItem;
struct WebKitHitTestResult;
struct GAction;
struct GSimpleAction;
GSimpleAction* g_simple_action_new(const gchar* name, const GVariantType* parameter_type);
WebKitContextMenuItem* webkit_context_menu_item_new_from_gaction(GAction* action, const gchar* label, GVariant* target);
WebKitContextMenuItem* webkit_context_menu_item_new_separator(void);
void webkit_context_menu_append(WebKitContextMenu* menu, WebKitContextMenuItem* item);
gboolean webkit_hit_test_result_context_is_link(WebKitHitTestResult* hit_test_result);
gboolean webkit_hit_test_result_context_is_selection(WebKitHitTestResult* hit_test_result);
gboolean webkit_hit_test_result_context_is_editable(WebKitHitTestResult* hit_test_result);
const gchar* webkit_hit_test_result_get_link_uri(WebKitHitTestResult* hit_test_result);
const gchar* webkit_uri_request_get_uri(WebKitURIRequest* request);
WebKitURIResponse* webkit_response_policy_decision_get_response(WebKitResponsePolicyDecision* decision);
gboolean webkit_response_policy_decision_is_mime_type_supported(WebKitResponsePolicyDecision* decision);
const gchar* webkit_uri_response_get_suggested_filename(WebKitURIResponse* response);
guint64 webkit_uri_response_get_content_length(WebKitURIResponse* response);
void webkit_policy_decision_use(WebKitPolicyDecision* decision);
void webkit_policy_decision_ignore(WebKitPolicyDecision* decision);
void webkit_policy_decision_download(WebKitPolicyDecision* decision);

void webkit_download_set_destination(WebKitDownload* download, const gchar* uri);
const gchar* webkit_download_get_destination(WebKitDownload* download);
void webkit_download_set_allow_overwrite(WebKitDownload* download, gboolean allow_overwrite);
WebKitURIRequest* webkit_download_get_request(WebKitDownload* download);
WebKitURIResponse* webkit_download_get_response(WebKitDownload* download);
double webkit_download_get_estimated_progress(WebKitDownload* download);
guint64 webkit_download_get_received_data_length(WebKitDownload* download);
void webkit_download_cancel(WebKitDownload* download);
WebKitDownload* webkit_web_context_download_uri(WebKitWebContext* context, const gchar* uri);

// ==================== SITE-MODE BAR, SHORTCUTS, TAB MENU, TAB SWITCHER ====================
// by roman a. s. arco
struct GtkToggleButton;
struct GtkMenu;
struct GtkMenuShell;
struct GtkMenuItem;
struct GtkGrid;
struct cairo_surface_t;
GtkWidget* gtk_check_button_new_with_label(const gchar* label);
gboolean gtk_toggle_button_get_active(GtkToggleButton* toggle_button);
void gtk_toggle_button_set_active(GtkToggleButton* toggle_button, gboolean is_active);
const gchar* gdk_keyval_name(guint keyval);
guint gdk_keyval_to_lower(guint keyval);
guint gdk_event_get_time(const GdkEvent* event);
gboolean gdk_event_get_button(const GdkEvent* event, guint* button);
GtkWidget* gtk_menu_new(void);
GtkWidget* gtk_menu_item_new_with_label(const gchar* label);
GtkWidget* gtk_separator_menu_item_new(void);
void gtk_menu_item_set_submenu(GtkMenuItem* menu_item, GtkWidget* submenu);
void gtk_menu_shell_append(GtkMenuShell* menu_shell, GtkWidget* child);
void gtk_menu_popup_at_pointer(GtkMenu* menu, const GdkEvent* trigger_event);
// [fix3] 1: GdkGravity values are plain ints here (NORTH_WEST=1, SOUTH_WEST=7). Pops a menu up without a trigger event.
void gtk_menu_popup_at_widget(GtkMenu* menu, GtkWidget* widget, gint widget_anchor, gint menu_anchor, const GdkEvent* trigger_event);
void gtk_menu_attach_to_widget(GtkMenu* menu, GtkWidget* attach_widget, void* detacher);
GtkWidget* gtk_grid_new(void);
void gtk_grid_attach(GtkGrid* grid, GtkWidget* child, gint left, gint top, gint width, gint height);
void gtk_grid_set_row_spacing(GtkGrid* grid, guint spacing);
void gtk_grid_set_column_spacing(GtkGrid* grid, guint spacing);
void gtk_window_set_decorated(GtkWindow* window, gboolean setting);
void gtk_window_set_skip_taskbar_hint(GtkWindow* window, gboolean setting);
void gtk_window_set_type_hint(GtkWindow* window, gint hint);
void gtk_window_close(GtkWindow* window);
GtkWidget* gtk_image_new(void);
void webkit_web_view_get_snapshot(WebKitWebView* web_view, gint region, gint options, GCancellable* cancellable,
                                  GAsyncReadyCallback callback, gpointer user_data);
cairo_surface_t* webkit_web_view_get_snapshot_finish(WebKitWebView* web_view, GAsyncResult* result, GError** error);
GdkPixbuf* gdk_pixbuf_get_from_surface(cairo_surface_t* surface, gint src_x, gint src_y, gint width, gint height);
GdkPixbuf* gdk_pixbuf_scale_simple(const GdkPixbuf* src, gint dest_width, gint dest_height, gint interp_type);
gint gdk_pixbuf_get_width(const GdkPixbuf* pixbuf);
gint gdk_pixbuf_get_height(const GdkPixbuf* pixbuf);
// Decoding icon bytes that came from the network (bookmark icon fetcher): any format GdkPixbuf has a loader for.
struct GdkPixbufLoader;
GdkPixbufLoader* gdk_pixbuf_loader_new(void);
gboolean gdk_pixbuf_loader_write(GdkPixbufLoader* loader, const unsigned char* buf, gsize count, GError** error);
gboolean gdk_pixbuf_loader_close(GdkPixbufLoader* loader, GError** error);
GdkPixbuf* gdk_pixbuf_loader_get_pixbuf(GdkPixbufLoader* loader);  // borrowed: owned by the loader
gboolean gdk_pixbuf_save(GdkPixbuf* pixbuf, const char* filename, const char* type, GError** error, ...);  // list ends with NULL
int cairo_surface_write_to_png(cairo_surface_t* surface, const char* filename);
GtkWidget* gtk_offscreen_window_new(void);
gint cairo_image_surface_get_width(cairo_surface_t* surface);
gint cairo_image_surface_get_height(cairo_surface_t* surface);
void cairo_surface_destroy(cairo_surface_t* surface);
void cairo_surface_set_device_scale(cairo_surface_t* surface, double x_scale, double y_scale);
cairo_surface_t* webkit_web_view_get_favicon(WebKitWebView* web_view);  // borrowed: do not destroy
struct GtkImage;
void gtk_image_set_from_surface(GtkImage* image, cairo_surface_t* surface);
void gtk_image_clear(GtkImage* image);
gint gtk_widget_get_scale_factor(GtkWidget* widget);
void gtk_widget_set_visible(GtkWidget* widget, gboolean visible);
constexpr gint GDK_INTERP_BILINEAR = 2;
constexpr gint WEBKIT_SNAPSHOT_REGION_VISIBLE = 0;
constexpr gint WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT = 1;
constexpr gint WEBKIT_SNAPSHOT_OPTIONS_NONE = 0;
constexpr gint GDK_WINDOW_TYPE_HINT_DIALOG = 1;
constexpr guint GDK_KEY_Shift_R = 0xffe2;
constexpr guint GDK_KEY_Up = 0xff52;
constexpr guint GDK_KEY_Down = 0xff54;
constexpr guint GDK_KEY_KP_Enter = 0xff8d;
constexpr guint GDK_KEY_Page_Up = 0xff55;
constexpr guint GDK_KEY_Page_Down = 0xff56;

// ==================== REDESIGN: CAIRO-DRAWN ICONS, SWITCH, SETTINGS, SCROLLED MENU ====================
// by roman a. s. arco
struct cairo_t;
struct GtkSettings;
struct GtkSwitch;
struct GdkRGBA {
    double red;
    double green;
    double blue;
    double alpha;
};
typedef gboolean (*GtkDrawCallback)(GtkWidget* widget, cairo_t* cr, gpointer user_data);
void cairo_save(cairo_t* cr);
void cairo_restore(cairo_t* cr);
void cairo_translate(cairo_t* cr, double tx, double ty);
void cairo_scale(cairo_t* cr, double sx, double sy);
void cairo_new_path(cairo_t* cr);
void cairo_move_to(cairo_t* cr, double x, double y);
void cairo_line_to(cairo_t* cr, double x, double y);
void cairo_curve_to(cairo_t* cr, double x1, double y1, double x2, double y2, double x3, double y3);
void cairo_close_path(cairo_t* cr);
void cairo_set_line_width(cairo_t* cr, double width);
void cairo_set_line_cap(cairo_t* cr, int line_cap);
void cairo_set_line_join(cairo_t* cr, int line_join);
void cairo_set_source_rgba(cairo_t* cr, double red, double green, double blue, double alpha);
void cairo_fill_preserve(cairo_t* cr);
void cairo_stroke(cairo_t* cr);
// Thumbnail downscale on the cairo side (no full-size pixbuf copy)
struct cairo_pattern_t;
cairo_surface_t* cairo_image_surface_create(int format, int width, int height);
cairo_t* cairo_create(cairo_surface_t* target);
void cairo_destroy(cairo_t* cr);
void cairo_set_source_surface(cairo_t* cr, cairo_surface_t* surface, double x, double y);
cairo_pattern_t* cairo_get_source(cairo_t* cr);
void cairo_pattern_set_filter(cairo_pattern_t* pattern, int filter);
void cairo_paint(cairo_t* cr);
constexpr int CAIRO_FORMAT_ARGB32 = 0;
constexpr int CAIRO_FILTER_GOOD = 1;
constexpr int CAIRO_LINE_CAP_ROUND = 1;
constexpr int CAIRO_LINE_JOIN_ROUND = 1;
GtkWidget* gtk_drawing_area_new(void);
void gtk_widget_queue_draw(GtkWidget* widget);
gint gtk_widget_get_allocated_height(GtkWidget* widget);
void gtk_widget_set_valign(GtkWidget* widget, GtkAlign align);
guint gtk_style_context_get_state(GtkStyleContext* context);
void gtk_style_context_get_color(GtkStyleContext* context, guint state, GdkRGBA* color);
void g_object_get(gpointer object, const gchar* first_property_name, ...);
void g_object_set_data(gpointer object, const gchar* key, gpointer data);
gpointer g_object_get_data(gpointer object, const gchar* key);
void g_object_set_data_full(gpointer object, const gchar* key, gpointer data, GDestroyNotify destroy);
GtkSettings* gtk_settings_get_default(void);
GtkWidget* gtk_switch_new(void);
void gtk_switch_set_active(GtkSwitch* sw, gboolean is_active);
gboolean gtk_switch_get_active(GtkSwitch* sw);
void gtk_scrolled_window_set_min_content_height(GtkScrolledWindow* sw, gint height);
void gtk_scrolled_window_set_max_content_height(GtkScrolledWindow* sw, gint height);
void gtk_scrolled_window_set_min_content_width(GtkScrolledWindow* sw, gint width);
void gtk_scrolled_window_set_propagate_natural_height(GtkScrolledWindow* sw, gboolean propagate);
void gtk_button_set_relief(GtkButton* button, int newstyle);
constexpr int GTK_RELIEF_NONE = 2;
void gtk_widget_set_opacity(GtkWidget* widget, double opacity);
GType gtk_menu_shell_get_type(void);
gboolean g_type_check_instance_is_a(gpointer instance, GType iface_type);
const gchar* g_type_name_from_instance(gpointer instance);
void gtk_widget_set_no_show_all(GtkWidget* widget, gboolean no_show_all);

// ==================== TAB DRAG (REORDER / PULL OUT INTO A NEW WINDOW) ====================
constexpr gint GDK_BUTTON1_MOTION_MASK = 1 << 5;
constexpr guint GDK_BUTTON1_MASK = 1u << 8;
gboolean gdk_event_get_coords(const GdkEvent* event, double* x_win, double* y_win);
gboolean gdk_event_get_root_coords(const GdkEvent* event, double* x_root, double* y_root);
gboolean gtk_widget_translate_coordinates(GtkWidget* src_widget, GtkWidget* dest_widget,
                                          gint src_x, gint src_y, gint* dest_x, gint* dest_y);
// Pointer position relative to the widget's allocation, computed by GTK (deprecated in GTK3 but present). Valid in
// press, motion and release handlers, including under an implicit grab, unlike raw event coordinates.
void gtk_widget_get_pointer(GtkWidget* widget, gint* x, gint* y);
gboolean gtk_widget_get_realized(GtkWidget* widget);
GtkOrientation gtk_orientable_get_orientation(GtkOrientable* orientable);
void gtk_window_move(GtkWindow* window, gint x, gint y);
// Window geometry for "reopen at the last size and place" (window_state.hpp). GtkAllocation has the layout of GdkRectangle.
struct GdkDisplay;
void gtk_window_get_size(GtkWindow* window, gint* width, gint* height);
void gtk_window_get_position(GtkWindow* window, gint* root_x, gint* root_y);
void gtk_window_resize(GtkWindow* window, gint width, gint height);
gint gdk_screen_get_monitor_at_point(GdkScreen* screen, gint x, gint y);
void gdk_screen_get_monitor_workarea(GdkScreen* screen, gint monitor_num, GtkAllocation* dest);
GdkDisplay* gdk_display_get_default(void);
const gchar* gdk_display_get_name(GdkDisplay* display);
struct GtkAdjustment;
GtkAdjustment* gtk_scrolled_window_get_hadjustment(GtkScrolledWindow* sw);
GtkAdjustment* gtk_scrolled_window_get_vadjustment(GtkScrolledWindow* sw);
double gtk_adjustment_get_value(GtkAdjustment* adjustment);
void gtk_adjustment_set_value(GtkAdjustment* adjustment, double value);
double gtk_adjustment_get_lower(GtkAdjustment* adjustment);
double gtk_adjustment_get_upper(GtkAdjustment* adjustment);
double gtk_adjustment_get_page_size(GtkAdjustment* adjustment);
void gtk_container_propagate_draw(GtkContainer* container, GtkWidget* child, cairo_t* cr);
const gchar* gtk_label_get_text(GtkLabel* label);

// ==================== TAB DRAG BETWEEN WINDOWS (GTK DRAG-AND-DROP) ====================
struct GdkDragContext;
struct GtkSelectionData;
struct GtkTargetList;
struct GtkTargetEntry {
    gchar* target;
    guint flags;  // GtkTargetFlags: 0 = usable by this app and by other apps
    guint info;
};
constexpr guint GDK_ACTION_COPY = 1u << 1;  // [tabs] A96: links and text dropped on the tab strip
constexpr guint GDK_ACTION_MOVE = 1u << 2;
constexpr guint GDK_ACTION_LINK = 1u << 3;
constexpr guint GTK_DEST_DEFAULT_MOTION = 1u << 0;
// GtkDragResult values delivered to "drag-failed".
constexpr gint GTK_DRAG_RESULT_SUCCESS = 0;
constexpr gint GTK_DRAG_RESULT_NO_TARGET = 1;
constexpr gint GTK_DRAG_RESULT_USER_CANCELLED = 2;
GtkTargetList* gtk_target_list_new(const GtkTargetEntry* targets, guint ntargets);
void gtk_target_list_unref(GtkTargetList* list);
GdkDragContext* gtk_drag_begin_with_coordinates(GtkWidget* widget, GtkTargetList* targets, guint actions, gint button,
                                                GdkEvent* event, gint x, gint y);
void gtk_drag_set_icon_widget(GdkDragContext* context, GtkWidget* widget, gint hot_x, gint hot_y);
void gtk_drag_dest_set(GtkWidget* widget, guint flags, const GtkTargetEntry* targets, gint n_targets, guint actions);
void gtk_drag_get_data(GtkWidget* widget, GdkDragContext* context, GdkAtom target, guint time);
void gtk_drag_finish(GdkDragContext* context, gboolean success, gboolean del, guint time);
GtkWidget* gtk_drag_get_source_widget(GdkDragContext* context);
GList* gdk_drag_context_list_targets(GdkDragContext* context);
void gdk_drag_status(GdkDragContext* context, guint action, guint time);
void gtk_selection_data_set(GtkSelectionData* selection_data, GdkAtom type, gint format, const unsigned char* data, gint length);
GdkAtom gtk_selection_data_get_target(const GtkSelectionData* selection_data);
const unsigned char* gtk_selection_data_get_data(const GtkSelectionData* selection_data);
gint gtk_selection_data_get_length(const GtkSelectionData* selection_data);
GtkWidget* gtk_widget_get_toplevel(GtkWidget* widget);

} // extern "C"
