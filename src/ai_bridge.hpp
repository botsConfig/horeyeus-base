#pragma once
// Page-to-native bridge of the AI companion, shared by the Linux, macOS and Windows UIs. A UI creates one AiBridge,
// forwards every trusted "ai_*" page message to handle() and runs the returned JavaScript in the page. The UI only
// supplies small callbacks (toast, open a tab, open a folder, run on the UI thread), so this logic is tested once.
#include "ai_service.hpp"
#include "ai_secrets.hpp"
#include "debug_log.hpp"
#include "navigation.hpp"
#include "platform.hpp"
#include "updater.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace horeyeus::ai {

struct BridgeHost {
    std::function<void(const std::string&)> toast;             // short message for the user (UI thread)
    std::function<void(const std::string&)> open_tab;          // opens a URL in a new tab (UI thread)
    std::function<void(const std::string&)> open_folder;       // shows a folder in the file manager (UI thread)
    std::function<void(std::function<void()>)> run_on_ui;      // posts work to the UI thread; may be called from any thread
    std::function<void()> save_config;                         // writes the UserConfig
    std::function<std::string()> last_page;                    // last web page the user looked at ("" if none)
};

class AiBridge {
public:
    AiBridge(UserConfig& cfg, AccountSession& acc, AiService& svc, SecretStore& secrets, BridgeHost host)
        : cfg_(cfg), acc_(acc), svc_(svc), secrets_(secrets), host_(std::move(host)) {
        svc_.on_error = [this](const std::string&) { upload_debug_log("ai-error", false, false); };
        apply();
        refresh_debug_log(true);
    }
    ~AiBridge() {
        alive_->store(false);
        svc_.on_error = nullptr;
    }
    AiBridge(const AiBridge&) = delete;
    AiBridge& operator=(const AiBridge&) = delete;

    // Call after the config or the account changes (sign-in, sign-out).
    void apply() {
        if (!kSubscriptionAvailable && cfg_.ai_mode == "sub") {  // saved by a build that had it; not usable yet
            cfg_.ai_mode = "off";
            if (host_.save_config) host_.save_config();
        }
        const AiSettings st = settings_from(cfg_, acc_);
        svc_.apply_settings(st);
        std::lock_guard<std::mutex> g(copy_m_);
        origin_copy_ = st.origin;
        mode_copy_ = cfg_.ai_mode;
    }

    // Debug logs are strictly opt-in. On: crash trigger installed, a crash left by the last run is uploaded. Off: log emptied.
    void refresh_debug_log(bool at_startup) {
        auto& dl = debuglog::DebugLog::instance();
        const char* home = std::getenv("HOME");
        if (!home) home = std::getenv("USERPROFILE");
        dl.configure(cfg_.debug_logs_enabled, cfg_.data_root_dir(), home ? home : "", updater::kHorEyeUsVersion,
#if defined(__APPLE__)
                     "macos"
#elif defined(_WIN32)
                     "windows"
#else
                     "linux"
#endif
        );
        if (!cfg_.debug_logs_enabled) return;
        dl.install_crash_trigger();
        dl.log("app", at_startup ? "start" : "debug logs enabled");
        if (at_startup && dl.collect_previous_crash()) upload_debug_log("crash", false, false);
    }

    // Uploads on a worker thread with copies of origin and mode. report=true tells the user the real result.
    void upload_debug_log(const std::string& reason, bool force, bool report) {
        std::string origin, mode;
        {
            std::lock_guard<std::mutex> g(copy_m_);
            origin = origin_copy_;
            mode = mode_copy_;
        }
        auto alive = alive_;
        AiBridge* self = this;
        std::thread([self, alive, origin, mode, reason, force, report] {
            if (!alive->load()) return;
            const bool ok = debuglog::DebugLog::instance().upload(http_curl, origin, reason, mode, force);
            if (!report || !alive->load()) return;
            self->host_.run_on_ui([self, alive, ok] {
                if (alive->load() && self->host_.toast)
                    self->host_.toast(ok ? "Debug log sent."
                                         : "Debug log could not be sent (server not reachable or sending too often).");
            });
        }).detach();
    }

    std::string status_js(bool detailed) {
        return "if(window.__aiUpdate)window.__aiUpdate(" + svc_.status_json(cfg_, detailed) + ");";
    }

    // True when this page message belongs to the AI bridge.
    static bool wants(const std::string& msg, const std::string& source_uri) {
        return msg.rfind("ai_", 0) == 0 && source_uri.rfind("horeyeus://ai", 0) == 0;
    }

    // Handles one message ("ai_cmd:percent-encoded-argument"). Returns JavaScript to run in the sending page, or "".
    std::string handle(std::string msg) {
        if (msg.size() > 20000) { passkeys::secure_wipe(msg); return ""; }
        const size_t colon = msg.find(':');
        const std::string cmd = msg.substr(0, colon);
        std::string arg = colon == std::string::npos ? std::string() : url_decode(msg.substr(colon + 1));
        passkeys::secure_wipe(msg);
        struct Wipe { std::string& s; ~Wipe() { passkeys::secure_wipe(s); } } wipe{arg};

        auto toast = [this](const std::string& t) { if (host_.toast) host_.toast(t); };
        bool changed = false, auto_setup = false;
        if (cmd == "ai_status") {
            return status_js(arg == "d");
        } else if (cmd == "ai_send" || cmd == "ai_send_page") {
            std::string page;
            if (cmd == "ai_send_page") {
                page = host_.last_page ? host_.last_page() : std::string();
                if (page.empty()) { toast("Open a web page first, then press Research this page."); return ""; }
            }
            svc_.send(arg.substr(0, 4000), page);
        } else if (cmd == "ai_cancel") {
            svc_.cancel();
        } else if (cmd == "ai_clear") {
            svc_.clear_chat();
        } else if (cmd == "ai_undo") {
            std::string what;
            if (!svc_.undo_last(what)) toast("Nothing to undo: " + what);
        } else if (cmd == "ai_set_mode") {
            static const char* kModes[] = {"off", "local", "sub", "byok"};
            bool valid = false;
            for (const char* m : kModes) valid = valid || arg == m;
            if (!valid) return "";
            if (arg == "sub" && !kSubscriptionAvailable) { toast("The subscription is coming soon."); return ""; }
            if (arg == "local") {
                const TierChoice choice = svc_.local_choice(settings_from(cfg_, acc_));
                if (!choice.ok) { toast("Free local AI is not available on this computer: " + choice.reason); return ""; }
            }
            cfg_.ai_mode = arg;
            changed = true;
            auto_setup = (arg == "local");
            if (arg == "sub" && acc_.is_signed_in()) svc_.link_subscription_async(acc_);
        } else if (cmd == "ai_set_local_model") {
            bool valid = arg.empty();
            for (const auto& t : tiers()) valid = valid || t.model == arg;
            if (!valid) return "";
            cfg_.ai_local_model = arg;
            changed = true;
            auto_setup = (cfg_.ai_mode == "local");
        } else if (cmd == "ai_idle") {
            try { cfg_.ai_idle_unload_min = std::clamp(std::stoi(arg), 1, 240); changed = true; } catch (...) { return ""; }
        } else if (cmd == "ai_download_model") {
            auto_setup = true;
        } else if (cmd == "ai_cancel_download") {
            svc_.cancel_pull();
        } else if (cmd == "ai_unload") {
            svc_.unload_model();
        } else if (cmd == "ai_save_key") {
            std::string key = arg;
            key.erase(std::remove_if(key.begin(), key.end(), [](unsigned char c) { return std::isspace(c) != 0; }), key.end());
            if (key.rfind("sk-ant-", 0) != 0 || key.size() < 20 || key.size() > 400) {
                toast("That does not look like an Anthropic API key or OAuth token (both start with sk-ant-).");
            } else if (secrets_.set("byok_key", key)) {
                toast(is_oauth_token(key) ? "OAuth token saved." : "Key saved.");
                cfg_.ai_mode = "byok";
                changed = true;
            } else {
                toast("Could not save the key.");
            }
            passkeys::secure_wipe(key);
            svc_.invalidate_secrets(); // the status caches "has a key" for a while
        } else if (cmd == "ai_remove_key") {
            secrets_.remove("byok_key");
            svc_.invalidate_secrets();
            if (cfg_.ai_mode == "byok") { cfg_.ai_mode = "off"; changed = true; }
            toast("Key removed.");
        } else if (cmd == "ai_open_ollama") {
            if (host_.open_tab) host_.open_tab("https://ollama.com/download");
        } else if ((cmd == "ai_link_sub" || cmd == "ai_open_checkout" || cmd == "ai_signout_sub") && !kSubscriptionAvailable) {
            toast("The subscription is coming soon.");
            return "";
        } else if (cmd == "ai_link_sub") {
            if (!acc_.is_signed_in()) {
                toast("Sign in to your Prowseir account first.");
                if (host_.open_tab) host_.open_tab(acc_.api_origin + "/");
            } else {
                svc_.link_subscription_async(acc_);
            }
        } else if (cmd == "ai_signout_sub") {
            svc_.sign_out_subscription_async(acc_.api_origin);
            if (cfg_.ai_mode == "sub") { cfg_.ai_mode = "off"; changed = true; }
        } else if (cmd == "ai_open_checkout") {
            if (host_.open_tab) host_.open_tab(acc_.api_origin + "/prowseir-ai");
        } else if (cmd == "ai_onboard_done") {
            cfg_.ai_onboarded_version = onboarding_done_value();
            changed = true;
        } else if (cmd == "ai_debug") {
            cfg_.debug_logs_enabled = (arg == "1");
            changed = true;
            refresh_debug_log(false);
        } else if (cmd == "ai_debug_send") {
            if (!cfg_.debug_logs_enabled) { toast("Turn on debug logs first."); return ""; }
            upload_debug_log("manual", true, true);
        } else if (cmd == "ai_open_folder") {
            if (host_.open_folder) host_.open_folder(svc_.sandbox_path().string());
            toast("AI folder: " + svc_.sandbox_path().string());
        } else if (cmd == "ai_export") {
            std::string err;
            const fs::path dest = platform::downloads_dir() /
                                  ("Prowseir-AI-export-" + std::to_string(static_cast<long long>(std::time(nullptr))));
            toast(svc_.export_sandbox(dest, err) ? "Exported to " + dest.string() : "Export failed: " + err);
        } else if (cmd == "ai_clear_sandbox") {
            toast(svc_.clear_sandbox() ? "AI folder cleared." : "Wait for the AI to finish first.");
        } else {
            return "";
        }
        if (changed) {
            if (host_.save_config) host_.save_config();
            apply();
        }
        if (auto_setup) svc_.download_model();  // finds or starts Ollama, then fetches the model that fits this computer
        return status_js(true);
    }

    // The debug-log switch of the Settings page ("cfg_debuglogs:1|0").
    void set_debug_logs(bool on) {
        cfg_.debug_logs_enabled = on;
        if (host_.save_config) host_.save_config();
        refresh_debug_log(false);
        if (host_.toast) host_.toast(std::string("DEBUG LOGS -> ") + (on ? "ON" : "OFF"));
    }

private:
    UserConfig& cfg_;
    AccountSession& acc_;
    AiService& svc_;
    SecretStore& secrets_;
    BridgeHost host_;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    std::mutex copy_m_;
    std::string origin_copy_, mode_copy_;
};

} // namespace horeyeus::ai
