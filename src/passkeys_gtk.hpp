#pragma once

// Prowseir Passkeys — Linux glue (GTK 3 / WebKitGTK 4.1).
//
//  * Registers the unprivileged "horeyeusPasskey" script message handler on each tab's
//    WebKitUserContentManager. With WebKitGTK >= 2.40 it uses the reply-capable handler
//    (resolved with dlsym), otherwise replies go back through webkit_web_view_evaluate_javascript
//    calling the shim's closure-captured window.__horeyeusPasskeyDeliver(requestId, json).
//  * Every message must carry the per-browser-session token baked into the top-frame-only shim.
//  * The origin is the origin COMMITTED in the sending web view (DocumentTracker, fed from load-changed),
//    never webkit_web_view_get_uri() (that is the loading URI during a navigation) and never page data.
//    The shim's document-start location.origin must match it, and results are delivered only while no
//    navigation started/redirected/committed in that view since the request (generation check).
//  * Only the current tab of the active browser window may start a ceremony; after the user dismisses a
//    prompt the site is refused without prompting for 10 s (doubling, max 5 min; see DocumentTracker).
//  * A page "cancel" (AbortSignal / timeout) cannot close a prompt before it was visible kMinPromptVisibleMs.
//  * One ceremony per web view at a time. Each ceremony runs Authenticator::handle() on a worker
//    thread (PBKDF2 and the blocking PromptUi stay off the GTK main loop); the worker hands each
//    prompt to the main thread, which shows a NON-modal dialog transient for the browser window (the
//    user can always switch or close the tab, which cancels it) and wakes the worker with the result.
//    Ceremonies of different tabs are serialized by PasskeyCore::mutex.
//  * The PIN KEK is bound to a Secret Service secret when one is available (passkeys_libsecret.hpp).
//  * Every main-loop callback checks both the app alive flag and the bridge alive flag.

#if defined(__linux__)

#include "gtk_webkit_abi.hpp"
#include "passkeys.hpp"
#include "passkeys_libsecret.hpp"
#include "passkeys_openssl.hpp"

#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace horeyeus {
namespace passkeys {

// ==================== WEBKITGTK REPLY API ====================
// Runtime-resolved WebKitGTK >= 2.40 reply API.
struct WebKitReplyApi {
    HoreyeusRegisterMessageHandlerWithReplyFn register_with_reply = nullptr;
    HoreyeusScriptMessageReplyRefFn ref = nullptr;
    HoreyeusScriptMessageReplyUnrefFn unref = nullptr;
    HoreyeusScriptMessageReplyReturnValueFn return_value = nullptr;

    bool available() const { return register_with_reply && ref && unref && return_value; }

    static const WebKitReplyApi& get() {
        static const WebKitReplyApi api = [] {
            WebKitReplyApi a;
            // Lets developers exercise the evaluate_javascript fallback on new WebKit.
            const char* force = std::getenv("HOREYEUS_PASSKEY_EVAL_REPLY");
            if (force && *force == '1') return a;
            a.register_with_reply = reinterpret_cast<HoreyeusRegisterMessageHandlerWithReplyFn>(
                dlsym(RTLD_DEFAULT, "webkit_user_content_manager_register_script_message_handler_with_reply"));
            a.ref = reinterpret_cast<HoreyeusScriptMessageReplyRefFn>(dlsym(RTLD_DEFAULT, "webkit_script_message_reply_ref"));
            a.unref = reinterpret_cast<HoreyeusScriptMessageReplyUnrefFn>(dlsym(RTLD_DEFAULT, "webkit_script_message_reply_unref"));
            a.return_value = reinterpret_cast<HoreyeusScriptMessageReplyReturnValueFn>(
                dlsym(RTLD_DEFAULT, "webkit_script_message_reply_return_value"));
            if (!a.available()) a = WebKitReplyApi{};
            return a;
        }();
        return api;
    }
};

// ==================== SHARED STATE ====================
struct PasskeyCore {
    OpenSslCryptoBackend crypto;
    LibsecretOsSecretStore os_secret;
    Authenticator auth{crypto};
    std::mutex mutex;  // one Authenticator::handle() at a time (store file, PIN lockout state)
    PasskeyCore() { auth.set_os_secret_store(&os_secret); }
};

class GtkPasskeyBridge;

struct BridgeShared {
    std::atomic<bool> alive{true};
    GtkPasskeyBridge* bridge = nullptr;  // valid while alive; only dereferenced on the main thread
    std::shared_ptr<std::atomic<bool>> app_alive;
    bool ok() const { return alive.load() && app_alive && app_alive->load(); }
};

struct GtkCeremony {
    uint64_t serial = 0;
    std::string request_id;
    std::string request_json;
    CeremonyContext ctx;
    DocTicket ticket;  // committed origin + navigation generation at request time
    // Main thread only:
    WebKitWebView* view = nullptr;              // g_object_ref'd
    WebKitScriptMessageReply* reply = nullptr;  // ref'd when the reply API is used
    JSCContext* jsc = nullptr;                  // ref'd with reply
    GtkWidget* dialog = nullptr;
    uint64_t dialog_seq = 0;
    long long dialog_shown_ms = 0;  // first prompt of this ceremony became visible (steady clock)
    bool cancel_deferred = false;   // a page cancel is waiting for kMinPromptVisibleMs
    // Guarded by m:
    std::mutex m;
    std::condition_variable cv;
    bool cancelled = false;
    bool dismissed = false;  // the user closed a prompt without confirming (or it timed out)
    uint64_t prompt_seq = 0;
    bool prompt_done = false;
    bool prompt_ok = false;
    std::string pin;
    std::string pin_confirm;
    size_t account_index = 0;

    ~GtkCeremony() {
        secure_wipe(pin);
        secure_wipe(pin_confirm);
    }
};

inline std::string jsc_string(JSCValue* v) {
    if (!v || !jsc_value_is_string(v)) return {};
    gchar* s = jsc_value_to_string(v);
    std::string out = s ? s : "";
    if (s) g_free(s);
    return out;
}

inline void reply_with_json(WebKitScriptMessageReply* reply, JSCContext* ctx, const std::string& json) {
    const WebKitReplyApi& api = WebKitReplyApi::get();
    if (!reply || !ctx || !api.available()) return;
    JSCValue* v = jsc_value_new_string(ctx, json.c_str());
    if (!v) return;
    api.return_value(reply, v);
    g_object_unref(v);
}

inline void deliver_by_eval(WebKitWebView* view, const std::string& request_id, const std::string& json) {
    if (!view) return;
    const std::string js = build_shim_delivery_script(request_id, json);
    webkit_web_view_evaluate_javascript(view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

// ==================== PROMPT DIALOG ====================
// Main-thread dialog (deliberately non-modal, see show_prompt_dialog).
namespace gtk_detail {

inline GtkWidget* label(const std::string& text, const char* css_class, bool selectable = false) {
    GtkWidget* l = gtk_label_new(text.c_str());  // plain text, never markup
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(l), 1);
    gtk_label_set_line_wrap_mode(reinterpret_cast<GtkLabel*>(l), 2);  // PANGO_WRAP_WORD_CHAR
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(l), 56);
    if (selectable) gtk_label_set_selectable(reinterpret_cast<GtkLabel*>(l), 1);
    if (css_class) gtk_style_context_add_class(gtk_widget_get_style_context(l), css_class);
    return l;
}

inline GtkWidget* pin_entry(const char* placeholder) {
    GtkWidget* e = gtk_entry_new();
    gtk_widget_set_name(e, "url-entry");
    gtk_entry_set_visibility(reinterpret_cast<GtkEntry*>(e), 0);
    gtk_entry_set_max_length(reinterpret_cast<GtkEntry*>(e), 128);
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(e), placeholder);
    return e;
}

inline std::string take_entry_text(GtkWidget* entry) {
    if (!entry) return {};
    const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(entry));
    std::string out = t ? t : "";
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(entry), "");  // GtkEntryBuffer wipes freed text
    return out;
}

struct DialogState {
    std::shared_ptr<GtkCeremony> c;
    std::shared_ptr<BridgeShared> sh;
    uint64_t seq = 0;
    GtkWidget* win = nullptr;
    GtkWidget* pin1 = nullptr;
    GtkWidget* pin2 = nullptr;
    GtkWidget* chooser = nullptr;
    guint timeout_id = 0;
    bool finished = false;
    bool notice = false;  // notice_only prompt: any close is a dismissal
};

// ok=true reads the entries. destroy_window=false when called from the "destroy" handler.
// user_action=false when the bridge closes the dialog itself (cancel, tab switch, navigation).
inline void finish_dialog(DialogState* st, bool ok, bool destroy_window, bool user_action = true) {
    if (st->finished) return;
    st->finished = true;
    if (st->timeout_id) {
        g_source_remove(st->timeout_id);
        st->timeout_id = 0;
    }
    std::string p1, p2;
    size_t idx = 0;
    if (ok) {
        p1 = take_entry_text(st->pin1);
        p2 = take_entry_text(st->pin2);
        if (st->chooser) {
            const gint a = gtk_combo_box_get_active(reinterpret_cast<GtkComboBox*>(st->chooser));
            idx = a > 0 ? static_cast<size_t>(a) : 0;
        }
    }
    {
        std::lock_guard<std::mutex> lk(st->c->m);
        if (st->c->prompt_seq == st->seq && !st->c->prompt_done) {
            st->c->prompt_ok = ok;
            take_secret(st->c->pin, p1);
            take_secret(st->c->pin_confirm, p2);
            st->c->account_index = idx;
            st->c->prompt_done = true;
            if (user_action && !st->c->cancelled && (!ok || st->notice)) st->c->dismissed = true;
        }
    }
    st->c->cv.notify_all();
    secure_wipe(p1);
    secure_wipe(p2);
    if (st->c->dialog == st->win) st->c->dialog = nullptr;
    if (destroy_window && st->win) gtk_widget_destroy(st->win);
}

inline void show_prompt_dialog(GtkWindow* parent, const std::shared_ptr<GtkCeremony>& c,
                               const std::shared_ptr<BridgeShared>& sh, const PromptRequest& req, uint64_t seq) {
    const bool create = (req.kind == CeremonyKind::Create);
    const bool notice = req.notice_only;
    const bool consent = req.consent_only;
    GtkWidget* dlg = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(dlg, "ext-dialog");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg),
                         create ? "Prowseir Passkeys — Create a passkey" : "Prowseir Passkeys — Sign in");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(dlg), 520, notice ? 200 : 300);
    gtk_window_set_resizable(reinterpret_cast<GtkWindow*>(dlg), 0);
    if (parent) {
        gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), parent);
        gtk_window_set_destroy_with_parent(reinterpret_cast<GtkWindow*>(dlg), 1);
    }
    // Deliberately NOT modal: the browser stays usable, so a page that keeps asking can always be
    // closed (closing / switching the tab cancels this prompt; see GtkPasskeyBridge::on_tab_selected).
    gtk_window_set_position(reinterpret_cast<GtkWindow*>(dlg), 4);  // GTK_WIN_POS_CENTER_ON_PARENT

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_container_add(reinterpret_cast<GtkContainer*>(dlg), box);
    auto add = [box](GtkWidget* w) { gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), w, 0, 1, 0); };

    // Trusted lines first (from native: committed origin + validated rpId).
    add(label(create ? "CREATE A PASSKEY" : "SIGN IN WITH A PASSKEY", "panel-title"));
    add(label("Site (passkey is bound to): " + req.rp_id, "panel-title", true));
    add(label("Requested by: " + req.origin, "panel-title", true));
    // Page-claimed strings (already one-line sanitized by the core), visually separate.
    if (create && !notice) {
        if (!req.rp_name.empty()) add(label("The page calls itself: “" + req.rp_name + "”", "panel-meta"));
        add(label("Account (named by the page): " + account_label(req.user_name, req.user_display_name), "panel-meta", true));
        if (!consent) add(label("The passkey is saved in Prowseir Passkeys on this computer.", "panel-summary"));
    }

    auto* st = new DialogState{c, sh, seq, dlg, nullptr, nullptr, nullptr, 0, false, notice};
    if (!create && !notice) {
        if (req.accounts.size() > 1) {
            add(label("Choose an account:", "panel-summary"));
            st->chooser = gtk_combo_box_text_new();
            for (const std::string& a : req.accounts)
                gtk_combo_box_text_append_text(reinterpret_cast<GtkComboBoxText*>(st->chooser), a.c_str());
            gtk_combo_box_set_active(reinterpret_cast<GtkComboBox*>(st->chooser), 0);
            add(st->chooser);
        } else if (!req.accounts.empty()) {
            add(label("Account: " + req.accounts[0], "panel-meta", true));
        }
    }
    if (!req.notice.empty()) add(label(req.notice, "panel-summary"));
    if (req.private_mode && !notice)
        add(label("This tab is in Isolation / Tor mode. Prowseir Passkeys still work here, and using one "
                  "lets this site recognise your account.",
                  "panel-summary"));
    if (!notice && !consent) {
        if (req.setup_pin) {
            add(label("Set a passkey PIN (" + (req.pin_rule.empty() ? std::string("at least 6 characters") : req.pin_rule) +
                          "). It protects every Prowseir passkey and is asked each time a passkey is used. A long PIN "
                          "matters: anyone who copies your passkey file can try to guess it.",
                      "panel-summary"));
            st->pin1 = pin_entry("New passkey PIN");
            st->pin2 = pin_entry("Confirm passkey PIN");
            add(st->pin1);
            add(st->pin2);
        } else {
            add(label("Enter your passkey PIN to continue.", "panel-summary"));
            st->pin1 = pin_entry("Passkey PIN");
            add(st->pin1);
        }
    }
    if (!req.error.empty()) add(label(req.error, "panel-meta"));

    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* cancel_btn = gtk_button_new_with_label(notice ? "CLOSE" : "CANCEL");
    gtk_style_context_add_class(gtk_widget_get_style_context(cancel_btn), "plain-btn");
    GtkWidget* ok_btn = nullptr;
    if (!notice) {
        ok_btn = gtk_button_new_with_label(consent ? "CONTINUE" : create ? "CREATE PASSKEY" : "SIGN IN");
        gtk_style_context_add_class(gtk_widget_get_style_context(ok_btn), "plain-btn");
        gtk_style_context_add_class(gtk_widget_get_style_context(ok_btn), "bm-active");
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), ok_btn, 0, 0, 0);
    }
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), cancel_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(box), row, 0, 1, 4);

    auto on_ok = +[](GtkWidget*, gpointer d) {
        auto* s = static_cast<DialogState*>(d);
        if (!s->sh->ok()) return;
        finish_dialog(s, true, true);
    };
    if (ok_btn) horeyeus_signal_connect(ok_btn, "clicked", reinterpret_cast<GCallback>(on_ok), st);
    if (st->pin1) horeyeus_signal_connect(st->pin1, "activate", reinterpret_cast<GCallback>(on_ok), st);
    if (st->pin2) horeyeus_signal_connect(st->pin2, "activate", reinterpret_cast<GCallback>(on_ok), st);
    horeyeus_signal_connect(cancel_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
        finish_dialog(static_cast<DialogState*>(d), false, true);
    }), st);
    horeyeus_signal_connect(dlg, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        guint kv = 0;
        if (gdk_event_get_keyval(ev, &kv) && kv == GDK_KEY_Escape) {
            finish_dialog(static_cast<DialogState*>(d), false, true);
            return 1;
        }
        return 0;
    }), st);
    // Closing the window (or its parent going away) cancels; the state is freed with the window.
    // A close done by the bridge itself sets c->cancelled first, so it is not counted as a dismissal.
    g_signal_connect_data(dlg, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
        finish_dialog(static_cast<DialogState*>(d), false, false);
    }), st, +[](gpointer d, void*) { delete static_cast<DialogState*>(d); }, 0);

    const guint timeout = static_cast<guint>(std::clamp<long long>(req.timeout_ms, 1000, kMaxTimeoutMs));
    st->timeout_id = g_timeout_add(timeout, +[](gpointer d) -> gboolean {
        auto* s = static_cast<DialogState*>(d);
        s->timeout_id = 0;
        if (!s->sh->app_alive || !s->sh->app_alive->load()) return 0;
        finish_dialog(s, false, true);
        return 0;
    }, st);

    c->dialog = dlg;
    c->dialog_seq = seq;
    if (c->dialog_shown_ms == 0) c->dialog_shown_ms = steady_now_ms();
    gtk_widget_show_all(dlg);
    gtk_window_present(reinterpret_cast<GtkWindow*>(dlg));
    gtk_widget_grab_focus(st->pin1 ? st->pin1 : (ok_btn ? ok_btn : cancel_btn));
}

}  // namespace gtk_detail

// ==================== WORKER-SIDE PROMPTUI ====================
class WorkerPromptUi final : public PromptUi {
public:
    WorkerPromptUi(std::shared_ptr<GtkCeremony> c, std::shared_ptr<BridgeShared> sh) : c_(std::move(c)), sh_(std::move(sh)) {}

    bool prompt(const PromptRequest& request, PromptResult& result) override;

private:
    std::shared_ptr<GtkCeremony> c_;
    std::shared_ptr<BridgeShared> sh_;
};

// ==================== BRIDGE ====================
class GtkPasskeyBridge {
public:
    struct Sender {
        WebKitWebView* view = nullptr;
        bool private_mode = false;  // Isolation / Tor tab
        bool foreground = false;    // current tab of the active browser window
    };
    using SenderLookup = std::function<Sender(WebKitUserContentManager*)>;
    using ParentWindow = std::function<GtkWindow*()>;

    // ==================== CONSTRUCTION AND SETUP ====================
    GtkPasskeyBridge(SenderLookup lookup, ParentWindow parent, std::shared_ptr<std::atomic<bool>> app_alive)
        : lookup_(std::move(lookup)), parent_(std::move(parent)), core_(std::make_shared<PasskeyCore>()),
          shared_(std::make_shared<BridgeShared>()) {
        shared_->bridge = this;
        shared_->app_alive = std::move(app_alive);
        Bytes t(32);
        if (!core_->crypto.random_bytes(t.data(), t.size())) {
            // RAND_bytes failure is fatal for the token: leave it empty, which disables the bridge.
            token_.clear();
        } else {
            token_ = b64url_encode(t);
        }
        shim_ = token_.empty() ? std::string() : build_passkey_shim_script(token_, false);
    }

    ~GtkPasskeyBridge() {
        shared_->alive.store(false);
        std::map<WebKitWebView*, std::shared_ptr<GtkCeremony>> open;
        open.swap(active_);
        for (auto& kv : open) cancel(kv.second);
        for (auto& kv : threads_)
            if (kv.second.joinable()) kv.second.join();
        for (auto& kv : open) release(kv.second);
    }

    GtkPasskeyBridge(const GtkPasskeyBridge&) = delete;
    GtkPasskeyBridge& operator=(const GtkPasskeyBridge&) = delete;

    // Top-frame, document-start user script (empty when the bridge is disabled).
    const std::string& shim_script() const { return shim_; }
    static bool replies_supported() { return WebKitReplyApi::get().available(); }

    // Registers "horeyeusPasskey" on a tab's user content manager.
    void attach(WebKitUserContentManager* ucm) {
        if (!ucm || token_.empty()) return;
        auto* hc = new std::shared_ptr<BridgeShared>(shared_);
        const WebKitReplyApi& api = WebKitReplyApi::get();
        if (api.available() && api.register_with_reply(ucm, kMessageHandlerName, nullptr)) {
            g_signal_connect_data(ucm, "script-message-with-reply-received::horeyeusPasskey",
                                  reinterpret_cast<GCallback>(on_message_with_reply), hc,
                                  +[](gpointer d, void*) { delete static_cast<std::shared_ptr<BridgeShared>*>(d); }, 0);
        } else {
            webkit_user_content_manager_register_script_message_handler(ucm, kMessageHandlerName);
            g_signal_connect_data(ucm, "script-message-received::horeyeusPasskey",
                                  reinterpret_cast<GCallback>(on_message_eval), hc,
                                  +[](gpointer d, void*) { delete static_cast<std::shared_ptr<BridgeShared>*>(d); }, 0);
        }
    }

    // ==================== TAB AND NAVIGATION EVENTS ====================
    // load-changed of a tab's web view (main thread). STARTED / REDIRECTED / COMMITTED all bump the view's
    // navigation generation and close any open prompt; COMMITTED records the committed origin.
    void on_load_event(WebKitWebView* view, WebKitLoadEvent ev) {
        if (!view) return;
        if (ev == WEBKIT_LOAD_STARTED) docs_.navigation(view, NavEvent::Started);
        else if (ev == WEBKIT_LOAD_REDIRECTED) docs_.navigation(view, NavEvent::Redirected);
        else if (ev == WEBKIT_LOAD_COMMITTED) {
            const gchar* u = webkit_web_view_get_uri(view);  // == the committed URI at this point
            docs_.navigation(view, NavEvent::Committed, u ? u : "");
        } else {
            return;
        }
        cancel_for_view(view);
    }

    // Tab closed or its web view replaced: drop the ceremony and the view's document state.
    void forget_view(WebKitWebView* view) {
        cancel_for_view(view);
        docs_.forget(view);
    }

    // The user switched tabs: prompts of other tabs are closed (prompts are tied to the visible tab).
    void on_tab_selected(WebKitWebView* view) {
        std::vector<WebKitWebView*> others;
        for (const auto& kv : active_)
            if (kv.first != view) others.push_back(kv.first);
        for (WebKitWebView* v : others) cancel_for_view(v);
    }

    // Drop any open ceremony of a view (it gets NotAllowedError).
    void cancel_for_view(WebKitWebView* view) {
        auto it = active_.find(view);
        if (it == active_.end()) return;
        std::shared_ptr<GtkCeremony> c = it->second;
        active_.erase(it);
        cancel(c);
    }

    // ==================== PASSKEY MANAGEMENT PAGE ====================
    // horeyeus://passkeys helpers (main thread). Listing reads the atomically-replaced file directly.
    std::vector<PasskeyEntry> list(std::string* err = nullptr) const {
        PasskeyStoreData d;
        if (!core_->auth.store().load(d, err)) return {};
        return d.entries;
    }
    bool remove(const std::string& cred_id, std::string* err = nullptr) {
        std::unique_lock<std::mutex> lk(core_->mutex, std::try_to_lock);
        if (!lk.owns_lock()) {
            if (err) *err = "a passkey request is in progress";
            return false;
        }
        return core_->auth.delete_credential(cred_id, err);
    }

    // ==================== RESULT DELIVERY ====================
    // Worker -> main thread delivery.
    void finish(const std::shared_ptr<GtkCeremony>& c, const std::string& json) {
        auto t = threads_.find(c->serial);
        if (t != threads_.end()) {
            if (t->second.joinable()) t->second.join();
            threads_.erase(t);
        }
        auto it = active_.find(c->view);
        if (it != active_.end() && it->second == c) active_.erase(it);
        bool cancelled, dismissed;
        {
            std::lock_guard<std::mutex> lk(c->m);
            cancelled = c->cancelled;
            dismissed = c->dismissed;
        }
        // Only the document that asked, still committed and not navigating, receives a credential.
        const bool current = c->view && docs_.still_current(c->view, c->ticket);
        const bool success = reply_is_success(json);
        std::string out = json;
        if (success && (!current || cancelled))
            out = error_reply("NotAllowedError", "The page changed or the request was cancelled before it finished.");
        if (c->view) {
            if (success && current && !cancelled) docs_.record_success(c->view);
            else if (!success && dismissed) docs_.record_dismissal(c->view, c->ticket.origin, steady_now_ms());
        }
        if (c->reply) {
            reply_with_json(c->reply, c->jsc, out);
        } else if (c->view && current) {
            deliver_by_eval(c->view, c->request_id, out);
        }
        release(c);
    }

    static void release(const std::shared_ptr<GtkCeremony>& c) {
        if (c->reply) {
            const WebKitReplyApi& api = WebKitReplyApi::get();
            if (api.available()) api.unref(c->reply);
            c->reply = nullptr;
        }
        if (c->jsc) {
            g_object_unref(c->jsc);
            c->jsc = nullptr;
        }
        if (c->view) {
            g_object_unref(c->view);
            c->view = nullptr;
        }
    }

    GtkWindow* parent_window() const { return parent_ ? parent_() : nullptr; }

private:
    // ==================== STATE ====================
    SenderLookup lookup_;
    ParentWindow parent_;
    std::shared_ptr<PasskeyCore> core_;
    std::shared_ptr<BridgeShared> shared_;
    std::string token_;
    std::string shim_;
    DocumentTracker docs_;
    std::map<WebKitWebView*, std::shared_ptr<GtkCeremony>> active_;
    std::map<uint64_t, std::thread> threads_;
    uint64_t next_serial_ = 1;

    // ==================== CANCELLATION ====================
    static void cancel(const std::shared_ptr<GtkCeremony>& c) {
        {
            std::lock_guard<std::mutex> lk(c->m);
            c->cancelled = true;
        }
        c->cv.notify_all();
        if (c->dialog) gtk_widget_destroy(c->dialog);  // "destroy" handler wakes the worker too
    }

    // Page cancel (abort / shim timeout): a prompt that has been visible for less than kMinPromptVisibleMs
    // stays up until then, so aborting immediately cannot be used to probe silently.
    void page_cancel(WebKitWebView* view, const std::shared_ptr<GtkCeremony>& c) {
        const long long now = steady_now_ms();
        const long long shown = c->dialog_shown_ms;
        if (shown == 0 || now - shown >= kMinPromptVisibleMs) {
            cancel_for_view(view);
            return;
        }
        if (c->cancel_deferred) return;
        c->cancel_deferred = true;
        struct Deferred { std::shared_ptr<BridgeShared> sh; WebKitWebView* view; uint64_t serial; };
        g_timeout_add(static_cast<guint>(kMinPromptVisibleMs - (now - shown)), +[](gpointer d) -> gboolean {
            std::unique_ptr<Deferred> job(static_cast<Deferred*>(d));
            if (!job->sh->ok()) return 0;
            GtkPasskeyBridge* b = job->sh->bridge;
            auto it = b->active_.find(job->view);  // pointer used as a key only
            if (it != b->active_.end() && it->second->serial == job->serial) b->cancel_for_view(job->view);
            return 0;
        }, new Deferred{shared_, view, c->serial});
    }

    // ==================== MESSAGE HANDLING ====================
    static gboolean on_message_with_reply(WebKitUserContentManager* ucm, JSCValue* value,
                                          WebKitScriptMessageReply* reply, gpointer data) {
        auto* sh = static_cast<std::shared_ptr<BridgeShared>*>(data);
        JSCContext* ctx = value ? jsc_value_get_context(value) : nullptr;
        if (!sh || !(*sh)->ok()) {
            reply_with_json(reply, ctx, error_reply("NotAllowedError", "Prowseir Passkeys is shutting down."));
            return 1;
        }
        (*sh)->bridge->on_message(ucm, jsc_string(value), reply, ctx);
        return 1;
    }

    static void on_message_eval(WebKitUserContentManager* ucm, WebKitJavascriptResult* res, gpointer data) {
        auto* sh = static_cast<std::shared_ptr<BridgeShared>*>(data);
        if (!sh || !(*sh)->ok() || !res) return;
        (*sh)->bridge->on_message(ucm, jsc_string(webkit_javascript_result_get_js_value(res)), nullptr, nullptr);
    }

    // Immediate refusal. The eval fallback only delivers while the sender's document is still committed.
    void reply_now(WebKitScriptMessageReply* reply, JSCContext* ctx, WebKitWebView* view, const std::string& request_id,
                   const std::string& json, const DocTicket* ticket = nullptr) {
        if (reply) reply_with_json(reply, ctx, json);
        else if (view && !request_id.empty() && ticket && docs_.still_current(view, *ticket))
            deliver_by_eval(view, request_id, json);
    }

    void on_message(WebKitUserContentManager* ucm, const std::string& msg, WebKitScriptMessageReply* reply, JSCContext* ctx) {
        const ShimEnvelope env = parse_shim_envelope(msg, token_);
        if (!env.ok) {
            // No/wrong token (e.g. a cross-origin iframe) or malformed: never reaches the authenticator.
            if (reply) reply_with_json(reply, ctx, error_reply("NotAllowedError", "Passkey request rejected."));
            return;
        }
        const Sender s = lookup_ ? lookup_(ucm) : Sender{};
        if (!s.view) {
            if (reply) reply_with_json(reply, ctx, error_reply("NotAllowedError", "Passkey request from an unknown view."));
            return;
        }
        auto it = active_.find(s.view);
        if (env.op == "cancel") {
            if (it != active_.end() && it->second->request_id == env.request_id) page_cancel(s.view, it->second);
            if (reply) reply_with_json(reply, ctx, "{\"ok\":true}");
            return;
        }
        // Origin = committed origin of this view, and the shim's document-start origin must equal it.
        const DocTicket ticket = docs_.begin(s.view, env.origin, steady_now_ms());
        if (!ticket.ok) {
            // The eval fallback only answers when the sender is the committed document (e.g. a paused site).
            reply_now(reply, ctx, s.view, env.request_id, error_reply("NotAllowedError", ticket.error), &ticket);
            return;
        }
        if (!s.foreground) {
            reply_now(reply, ctx, s.view, env.request_id,
                      error_reply("NotAllowedError", "Passkeys can only be used from the tab you are looking at."), &ticket);
            return;
        }
        if (it != active_.end()) {
            reply_now(reply, ctx, s.view, env.request_id,
                      error_reply("NotAllowedError", "Another passkey request is already open in this tab."), &ticket);
            return;
        }
        auto c = std::make_shared<GtkCeremony>();
        c->serial = next_serial_++;
        c->request_id = env.request_id;
        c->request_json = msg;
        c->ticket = ticket;
        c->ctx.origin_url = ticket.origin;
        c->ctx.private_mode = s.private_mode;
        c->view = static_cast<WebKitWebView*>(g_object_ref(s.view));
        if (reply && ctx) {
            c->reply = WebKitReplyApi::get().ref(reply);
            c->jsc = static_cast<JSCContext*>(g_object_ref(ctx));
        }
        active_[s.view] = c;

        std::shared_ptr<PasskeyCore> core = core_;
        std::shared_ptr<BridgeShared> sh = shared_;
        try {
            threads_[c->serial] = std::thread([core, sh, c] {
                std::string out;
                {
                    std::lock_guard<std::mutex> lk(core->mutex);
                    bool cancelled;
                    {
                        std::lock_guard<std::mutex> clk(c->m);
                        cancelled = c->cancelled;
                    }
                    if (cancelled) {
                        out = error_reply("NotAllowedError", "The operation either timed out or was not allowed.");
                    } else {
                        WorkerPromptUi ui(c, sh);
                        out = core->auth.handle(c->request_json, c->ctx, ui);
                    }
                }
                struct Delivery { std::shared_ptr<BridgeShared> sh; std::shared_ptr<GtkCeremony> c; std::string json; };
                g_idle_add(+[](gpointer d) -> gboolean {
                    std::unique_ptr<Delivery> job(static_cast<Delivery*>(d));
                    if (job->sh->ok()) job->sh->bridge->finish(job->c, job->json);
                    else GtkPasskeyBridge::release(job->c);
                    return 0;
                }, new Delivery{sh, c, std::move(out)});
            });
        } catch (...) {
            active_.erase(s.view);
            reply_now(c->reply, c->jsc, c->view, c->request_id, error_reply("UnknownError", "Could not start the passkey request."),
                      &c->ticket);
            release(c);
        }
    }
};

// ==================== WORKER PROMPT DEFINITION ====================
// Out-of-class definition of WorkerPromptUi::prompt (needs GtkPasskeyBridge above).
inline bool WorkerPromptUi::prompt(const PromptRequest& request, PromptResult& result) {
    std::unique_lock<std::mutex> lk(c_->m);
    if (c_->cancelled) return false;
    const uint64_t seq = ++c_->prompt_seq;
    c_->prompt_done = false;
    c_->prompt_ok = false;
    lk.unlock();

    struct ShowJob { std::shared_ptr<GtkCeremony> c; std::shared_ptr<BridgeShared> sh; PromptRequest req; uint64_t seq; };
    g_idle_add(+[](gpointer d) -> gboolean {
        std::unique_ptr<ShowJob> j(static_cast<ShowJob*>(d));
        bool show = j->sh->ok();
        {
            std::lock_guard<std::mutex> clk(j->c->m);
            if (j->c->cancelled || j->c->prompt_seq != j->seq) show = false;
            if (!show && j->c->prompt_seq == j->seq) {
                j->c->prompt_done = true;
                j->c->prompt_ok = false;
            }
        }
        if (!show) {
            j->c->cv.notify_all();
            return 0;
        }
        gtk_detail::show_prompt_dialog(j->sh->bridge->parent_window(), j->c, j->sh, j->req, j->seq);
        return 0;
    }, new ShowJob{c_, sh_, request, seq});

    lk.lock();
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(request.timeout_ms, 1000)) +
                       std::chrono::seconds(5);
    const bool woke = c_->cv.wait_until(lk, until, [&] { return c_->prompt_done || c_->cancelled; });
    if (!woke || c_->cancelled || !c_->prompt_ok) {
        const bool need_close = !c_->prompt_done;
        c_->prompt_done = true;  // late dialog results for this seq are ignored
        lk.unlock();
        if (need_close) {
            struct CloseJob { std::shared_ptr<GtkCeremony> c; std::shared_ptr<BridgeShared> sh; uint64_t seq; };
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<CloseJob> j(static_cast<CloseJob*>(d));
                if (j->sh->ok() && j->c->dialog && j->c->dialog_seq == j->seq) gtk_widget_destroy(j->c->dialog);
                return 0;
            }, new CloseJob{c_, sh_, seq});
        }
        return false;
    }
    take_secret(result.pin, c_->pin);
    take_secret(result.pin_confirm, c_->pin_confirm);
    result.account_index = c_->account_index;
    return true;
}

}  // namespace passkeys
}  // namespace horeyeus

#endif  // __linux__
