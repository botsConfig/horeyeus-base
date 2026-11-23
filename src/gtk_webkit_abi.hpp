#pragma once

#include <cstddef>
#include <cstdint>

extern "C" {

// ==================== GLib / GObject / GIO ====================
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
gpointer g_malloc(gsize n_bytes);
void g_error_free(GError* error);
void g_list_free(GList* list);
GList* g_list_append(GList* list, gpointer data);
guint g_list_length(GList* list);
void g_strfreev(gchar** str_array);
guint g_timeout_add(guint interval, GSourceFunc function, gpointer data);
guint g_idle_add(GSourceFunc function, gpointer data);
GInputStream* g_memory_input_stream_new_from_data(const void* data, gssize len, GDestroyNotify destroy);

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

inline gulong prowseir_signal_connect(gpointer instance, const gchar* sig, GCallback cb, gpointer data) {
    return g_signal_connect_data(instance, sig, cb, data, nullptr, 0);
}

// ==================== GDK 3 & GdkPixbuf ====================
struct GdkScreen;
struct GdkEvent;
struct GdkEventKey;
struct GdkPixbuf;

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

constexpr guint GDK_KEY_colon = 0x03a;
constexpr guint GDK_KEY_Escape = 0xff1b;
constexpr guint GDK_KEY_Return = 0xff0d;
constexpr guint GDK_KEY_Tab = 0xff09;
constexpr guint GDK_KEY_ISO_Left_Tab = 0xfe20;
constexpr guint GDK_KEY_t = 0x074;
constexpr guint GDK_KEY_w = 0x077;
constexpr guint GDK_KEY_l = 0x06c;
constexpr guint GDK_KEY_r = 0x072;
constexpr guint GDK_KEY_d = 0x064;
constexpr guint GDK_KEY_f = 0x066;
constexpr guint GDK_KEY_plus = 0x02b;
constexpr guint GDK_KEY_equal = 0x03d;
constexpr guint GDK_KEY_minus = 0x02d;
constexpr guint GDK_KEY_0 = 0x030;
constexpr guint GDK_KEY_1 = 0x031;
constexpr guint GDK_KEY_9 = 0x039;
constexpr guint GDK_KEY_semicolon = 0x03b;
constexpr guint GDK_KEY_comma = 0x02c;
constexpr guint GDK_KEY_backslash = 0x05c;
constexpr guint GDK_KEY_Left = 0xff51;
constexpr guint GDK_KEY_Right = 0xff53;
constexpr guint GDK_KEY_F5 = 0xffc2;

GdkScreen* gdk_screen_get_default(void);
gboolean gdk_event_get_keyval(const GdkEvent* event, guint* keyval);
gboolean gdk_event_get_state(const GdkEvent* event, guint* state);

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
struct GtkScrolledWindow;
struct GtkProgressBar;
struct GtkStyleContext;
struct GtkStyleProvider;
struct GtkCssProvider;
struct GtkEditable;

enum GtkWindowType : int {
    GTK_WINDOW_TOPLEVEL = 0
};

enum GtkOrientation : int {
    GTK_ORIENTATION_HORIZONTAL = 0,
    GTK_ORIENTATION_VERTICAL = 1
};

enum GtkPolicyType : int {
    GTK_POLICY_ALWAYS = 0,
    GTK_POLICY_AUTOMATIC = 1,
    GTK_POLICY_NEVER = 2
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

GtkWidget* gtk_box_new(GtkOrientation orientation, gint spacing);
void gtk_box_pack_start(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);
void gtk_box_pack_end(GtkBox* box, GtkWidget* child, gboolean expand, gboolean fill, guint padding);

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

GtkWidget* gtk_button_new(void);
GtkWidget* gtk_button_new_with_label(const gchar* label);
void gtk_button_set_label(GtkButton* button, const gchar* label);
void gtk_button_set_image(GtkButton* button, GtkWidget* image);

GtkWidget* gtk_image_new_from_pixbuf(GdkPixbuf* pixbuf);
void gtk_image_set_from_pixbuf(GtkWidget* image, GdkPixbuf* pixbuf);

GtkWidget* gtk_entry_new(void);
void gtk_entry_set_text(GtkEntry* entry, const gchar* text);
const gchar* gtk_entry_get_text(GtkEntry* entry);
void gtk_entry_set_placeholder_text(GtkEntry* entry, const gchar* text);
void gtk_editable_select_region(GtkEditable* editable, gint start_pos, gint end_pos);

GtkWidget* gtk_label_new(const gchar* str);
void gtk_label_set_text(GtkLabel* label, const gchar* str);
void gtk_label_set_line_wrap(GtkLabel* label, gboolean wrap);
void gtk_label_set_line_wrap_mode(GtkLabel* label, int pango_wrap_mode);
void gtk_label_set_xalign(GtkLabel* label, float xalign);
void gtk_label_set_selectable(GtkLabel* label, gboolean setting);
void gtk_label_set_ellipsize(GtkLabel* label, int mode);
void gtk_label_set_max_width_chars(GtkLabel* label, gint n_chars);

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
void gtk_widget_set_tooltip_text(GtkWidget* widget, const gchar* text);
void gtk_widget_set_hexpand(GtkWidget* widget, gboolean expand);
void gtk_widget_set_vexpand(GtkWidget* widget, gboolean expand);
void gtk_widget_set_halign(GtkWidget* widget, GtkAlign align);
void gtk_widget_set_name(GtkWidget* widget, const gchar* name);
void gtk_widget_add_events(GtkWidget* widget, gint events);
GtkWidget* gtk_widget_get_parent(GtkWidget* widget);
gint gtk_widget_get_allocated_width(GtkWidget* widget);
GtkStyleContext* gtk_widget_get_style_context(GtkWidget* widget);
void gtk_style_context_add_class(GtkStyleContext* context, const gchar* class_name);
void gtk_style_context_remove_class(GtkStyleContext* context, const gchar* class_name);

GtkCssProvider* gtk_css_provider_new(void);
gboolean gtk_css_provider_load_from_data(GtkCssProvider* provider, const gchar* data, gssize length, GError** error);
void gtk_style_context_add_provider_for_screen(GdkScreen* screen, GtkStyleProvider* provider, guint priority);
void gtk_style_context_remove_provider_for_screen(GdkScreen* screen, GtkStyleProvider* provider);

// ==================== Soup 3 ====================
struct SoupCookie;
const char* soup_cookie_get_name(SoupCookie* cookie);
const char* soup_cookie_get_value(SoupCookie* cookie);
const char* soup_cookie_get_domain(SoupCookie* cookie);
const char* soup_cookie_get_path(SoupCookie* cookie);
gboolean soup_cookie_get_secure(SoupCookie* cookie);
gboolean soup_cookie_get_http_only(SoupCookie* cookie);
void soup_cookie_free(SoupCookie* cookie);

// ==================== JavaScriptCore ====================
struct JSCValue;
gboolean jsc_value_is_string(JSCValue* value);
gchar* jsc_value_to_string(JSCValue* value);

// ==================== WebKit2GTK 4.1 ====================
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
struct WebKitFindController;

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

enum WebKitNetworkProxyMode : int {
    WEBKIT_NETWORK_PROXY_MODE_DEFAULT = 0,
    WEBKIT_NETWORK_PROXY_MODE_NO_PROXY = 1,
    WEBKIT_NETWORK_PROXY_MODE_CUSTOM = 2
};

struct WebKitNetworkProxySettings;

WebKitWebsiteDataManager* webkit_website_data_manager_new(const gchar* first_option_name, ...);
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
WebKitCookieManager* webkit_web_context_get_cookie_manager(WebKitWebContext* context);
void webkit_web_context_register_uri_scheme(WebKitWebContext* context,
                                            const gchar* scheme,
                                            WebKitURISchemeRequestCallback callback,
                                            gpointer user_data,
                                            GDestroyNotify user_data_destroy_func);
const gchar* webkit_uri_scheme_request_get_uri(WebKitURISchemeRequest* request);
void webkit_uri_scheme_request_finish(WebKitURISchemeRequest* request,
                                      GInputStream* stream,
                                      gint64 stream_length,
                                      const gchar* content_type);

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

WebKitUserContentManager* webkit_user_content_manager_new(void);
WebKitUserScript* webkit_user_script_new(const gchar* source,
                                         WebKitUserContentInjectedFrames injected_frames,
                                         WebKitUserScriptInjectionTime injection_time,
                                         const gchar* const* allow_list,
                                         const gchar* const* block_list);
void webkit_user_script_unref(WebKitUserScript* user_script);
void webkit_user_content_manager_add_script(WebKitUserContentManager* manager, WebKitUserScript* script);
void webkit_user_content_manager_remove_all_scripts(WebKitUserContentManager* manager);
gboolean webkit_user_content_manager_register_script_message_handler(WebKitUserContentManager* manager,
                                                                     const gchar* name);
JSCValue* webkit_javascript_result_get_js_value(WebKitJavascriptResult* js_result);

GType webkit_web_view_get_type(void);
void webkit_web_view_load_uri(WebKitWebView* web_view, const gchar* uri);
void webkit_web_view_load_html(WebKitWebView* web_view, const gchar* content, const gchar* base_uri);
const gchar* webkit_web_view_get_uri(WebKitWebView* web_view);
const gchar* webkit_web_view_get_title(WebKitWebView* web_view);
double webkit_web_view_get_estimated_load_progress(WebKitWebView* web_view);
void webkit_web_view_go_back(WebKitWebView* web_view);
void webkit_web_view_go_forward(WebKitWebView* web_view);
gboolean webkit_web_view_can_go_back(WebKitWebView* web_view);
gboolean webkit_web_view_can_go_forward(WebKitWebView* web_view);
void webkit_web_view_reload(WebKitWebView* web_view);
void webkit_web_view_stop_loading(WebKitWebView* web_view);
void webkit_web_view_set_zoom_level(WebKitWebView* web_view, double zoom_level);
double webkit_web_view_get_zoom_level(WebKitWebView* web_view);
WebKitSettings* webkit_web_view_get_settings(WebKitWebView* web_view);
void webkit_settings_set_hardware_acceleration_policy(WebKitSettings* settings,
                                                      WebKitHardwareAccelerationPolicy policy);
void webkit_settings_set_user_agent(WebKitSettings* settings, const gchar* user_agent);
void webkit_settings_set_javascript_can_open_windows_automatically(WebKitSettings* settings, gboolean enabled);
WebKitFindController* webkit_web_view_get_find_controller(WebKitWebView* web_view);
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
const gchar* webkit_uri_request_get_uri(WebKitURIRequest* request);
void webkit_policy_decision_use(WebKitPolicyDecision* decision);
void webkit_policy_decision_ignore(WebKitPolicyDecision* decision);

} // extern "C"
