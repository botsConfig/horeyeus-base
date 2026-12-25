#pragma once
// The AI companion's brain: one object per browser, no UI toolkit code. The UI layer feeds it page messages and
// shows status_json(). All slow work (model calls, downloads) runs on worker threads; shared state sits behind a mutex.
// Secrets are read from the SecretStore only inside the worker, for one request, and never enter status_json().
#include "ai_agent.hpp"
#include "ai_notes_board.hpp"
#include "ai_secrets.hpp"
#include "config.hpp"
#include "debug_log.hpp"

#include <atomic>
#include <condition_variable>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace horeyeus::ai {

struct ChatLine {
    std::string role; // user | ai | file | info | error
    std::string text;
};

// Values copied from UserConfig on the UI thread, so workers never touch the live config.
struct AiSettings {
    std::string mode = "off"; // off | local | sub | byok
    std::string local_model;  // "" = auto
    int idle_unload_min = 10;
    bool tor = false;
    int tor_port = 9050;
    std::string origin = kDefaultOrigin;
};

inline AiSettings settings_from(const UserConfig& c, const AccountSession& acc) {
    AiSettings s;
    s.mode = c.ai_mode;
    s.local_model = c.ai_local_model;
    s.idle_unload_min = c.ai_idle_unload_min;
    s.tor = c.tor_whole_browser;
    s.tor_port = c.tor_socks_port;
    s.origin = acc.api_origin.empty() ? std::string(kDefaultOrigin) : acc.api_origin;
    return s;
}

class AiService {
public:
    AiService(SecretStore& secrets, fs::path data_dir, HttpFn http = http_curl)
        : secrets_(secrets), data_dir_(std::move(data_dir)), sandbox_(data_dir_ / "ai-sandbox"), http_(std::move(http)) {
        sandbox_.ensure_layout();
        reaper_ = std::thread([this] { reaper_loop(); });
    }
    ~AiService() {
        cancel_.store(true);
        cancel_pull_.store(true);
        cancel_aux_.store(true);
        {
            std::lock_guard<std::mutex> g(m_);
            stop_ = true;
        }
        cv_.notify_all();
        if (reaper_.joinable()) reaper_.join();
        if (worker_.joinable()) worker_.join();
        if (puller_.joinable()) puller_.join();
        if (aux_.joinable()) aux_.join();
    }

    // Called (outside any lock, on a worker thread) when a task, download or link fails. Used for debug-log triggers.
    std::function<void(const std::string&)> on_error;
    using RenderFn = std::function<bool(const std::string& url, const std::string& shot_png, std::string& text, std::string& err)>;
    // The host's hidden browser window (set once at startup, before any task). Without it browse_page reports "not available".
    void set_renderer(RenderFn fn) { std::lock_guard<std::mutex> lk(m_); render_ = std::move(fn); }

    AiService(const AiService&) = delete;
    AiService& operator=(const AiService&) = delete;

    Sandbox& sandbox() { return sandbox_; }
    const fs::path& sandbox_path() const { return sandbox_.root(); }

    void apply_settings(const AiSettings& s) {
        std::lock_guard<std::mutex> g(m_);
        settings_ = s;
    }

    // ---- chat --------------------------------------------------------------------------------------------
    bool send(const std::string& text, const std::string& page_url) {
        if (text.empty()) return false;
        AiSettings s;
        {
            std::lock_guard<std::mutex> g(m_);
            if (busy_) return false;
            s = settings_;
            busy_ = true;
            error_.clear();
            cancel_.store(false);
            chat_.push_back({"user", redact(text).substr(0, 4000)});
        }
        // busy_ was false, so the previous worker has finished its work (it clears busy_ last) and only has to exit.
        // Join it before reusing the handle: assigning over a joinable std::thread would call std::terminate.
        if (worker_.joinable()) worker_.join();
        worker_ = std::thread([this, text, page_url, s] { run(text, page_url, s); });
        return true;
    }
    void cancel() { cancel_.store(true); }
    bool busy() { std::lock_guard<std::mutex> g(m_); return busy_; }
    // Deletes everything the AI made (not while a task runs).
    bool clear_sandbox() {
        std::lock_guard<std::mutex> g(m_);
        if (busy_) return false;
        history_.clear();
        chat_.clear();
        return sandbox_.clear();
    }
    // Copies the sandbox (without the hidden .ai bookkeeping) to dest, which must not exist yet.
    bool export_sandbox(const fs::path& dest, std::string& error) {
        std::lock_guard<std::mutex> g(m_);
        std::error_code ec;
        if (fs::exists(dest, ec)) { error = "Export folder already exists"; return false; }
        fs::create_directories(dest, ec);
        if (ec) { error = "Could not create the export folder"; return false; }
        for (const auto& e : fs::directory_iterator(sandbox_.root(), ec)) {
            if (e.path().filename() == ".ai") continue;
            fs::copy(e.path(), dest / e.path().filename(), fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
            if (ec) { error = "Copy failed"; return false; }
        }
        return true;
    }
    void clear_chat() {
        std::lock_guard<std::mutex> g(m_);
        if (busy_) return;
        history_.clear();
        chat_.clear();
        error_.clear();
    }
    bool undo_last(std::string& what) {
        std::lock_guard<std::mutex> g(m_);
        if (busy_) return false;
        const ToolResult r = sandbox_.undo_last();
        what = r.ok ? r.data : r.error;
        if (r.ok) chat_.push_back({"info", "Undone: " + r.data});
        return r.ok;
    }

    // ---- local model -------------------------------------------------------------------------------------
    // Chosen tier: the user's manual choice if it fits the disk, else the largest that fits free RAM.
    TierChoice local_choice(const AiSettings& s) {
        const Hardware hw = scan_hardware(data_dir_.string());
        TierChoice c = pick_tier(hw);
        if (!s.local_model.empty()) {
            for (const Tier& t : tiers())
                if (t.model == s.local_model) { c.tier = t; c.ok = true; c.reason.clear(); }
        }
        return c;
    }

    void download_model() {
        AiSettings s;
        {
            std::lock_guard<std::mutex> g(m_);
            if (pulling_ || busy_) return;
            s = settings_;
            pulling_ = true;
            pull_pct_ = 0;
            pull_text_ = "starting";
            error_.clear();
        }
        join_pull();
        const TierChoice c = local_choice(s);
        if (!c.ok) { finish_pull(false, c.reason); return; }
        cancel_pull_.store(false);
        puller_ = std::thread([this, model = c.tier.model] {
            tl_cancel = &cancel_pull_;
            std::string err;
            // 1. Ollama must be answering: if it is installed but not running, start it.
            if (!ollama_status(http_).running) {
                set_pull_text("starting Ollama");
                if (!starter_(err)) { finish_pull(false, err); return; }
                bool up = false;
                for (int i = 0; i < 60 && !cancel_pull_.load() && !stop_ && !(up = ollama_status(http_).running); ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                if (!up) { finish_pull(false, cancel_pull_.load() ? "" : "Ollama did not start. Open it once by hand, then press Set up again."); return; }
            }
            // 2. Nothing to download when the model is already there.
            if (ollama_has_model(ollama_status(http_), model)) { finish_pull(true, ""); return; }
            set_pull_text("downloading " + model);
            const bool ok = ollama_pull(http_, model, [this](int pct, const std::string& st) {
                std::lock_guard<std::mutex> g(m_);
                pull_pct_ = pct;
                pull_text_ = st.substr(0, 60);
                return !stop_ && !cancel_pull_.load();
            }, err);
            finish_pull(ok, ok ? "" : err);
        });
    }
    void cancel_pull() { cancel_pull_.store(true); }
    // Replaceable for tests: starts a user-installed Ollama. Default finds `ollama` and runs `ollama serve`.
    void set_ollama_starter(std::function<bool(std::string&)> fn) { starter_ = std::move(fn); }
    // Call after a secret was saved, removed or linked, so the next status shows it.
    void invalidate_secrets() { std::lock_guard<std::mutex> g(m_); secret_check_ = 0; }

    void unload_model() {
        std::string model;
        {
            std::lock_guard<std::mutex> g(m_);
            model = loaded_model_;
            loaded_model_.clear();
        }
        if (!model.empty()) ollama_unload(http_, model);
    }

    // ---- subscription ------------------------------------------------------------------------------------
    // Trades the signed-in account session for the per-user gateway token. The token goes straight to the secret store.
    bool link_subscription(const AccountSession& acc, std::string& error) {
        if (!acc.is_signed_in()) { error = "Sign in to your Prowseir account first"; return false; }
        HttpRequest req;
        req.method = "POST";
        req.url = acc.api_origin + "/api/ai/token";
        req.body = "{}";
        req.timeout_ms = 15000;
        req.headers = {"content-type: application/json", "authorization: Bearer " + acc.token};
        const HttpResult r = http_(req);
        passkeys::secure_wipe(req.headers.back());
        passkeys::Json j;
        if (!r.ok() || !passkeys::json_parse(r.body, j, 8) || !j.is_object()) {
            error = r.status == 402 || r.status == 403 ? "No active subscription on this account" : "Could not reach the subscription service";
            return false;
        }
        std::string tok = j.get_string("token");
        const bool good = tok.rfind(kGatewayTokenPrefix, 0) == 0 && secrets_.set("gateway_token", tok);
        passkeys::secure_wipe(tok);
        if (!good) error = "The service returned no valid token";
        return good;
    }
    void link_subscription_async(AccountSession acc) {
        if (aux_busy_.exchange(true)) {
            std::lock_guard<std::mutex> g(m_);
            chat_.push_back({"info", "Another subscription request is still running. Try again in a moment."});
            return;
        }
        if (aux_.joinable()) aux_.join();
        cancel_aux_.store(false);
        aux_ = std::thread([this, acc] {
            tl_cancel = &cancel_aux_;
            std::string err;
            const bool ok = link_subscription(acc, err);
            if (cancel_aux_.load()) { aux_busy_ = false; return; } // signed out meanwhile: stay quiet
            {
                std::lock_guard<std::mutex> g(m_);
                secret_check_ = 0;
                chat_.push_back({ok ? "info" : "error", ok ? "Subscription linked. Choose Subscription mode to use it." : err});
                if (!ok) error_ = err;
            }
            if (!ok) notify_error("subscription link failed");
            aux_busy_ = false;
        });
    }
    // Always runs: a link that is still in flight is cancelled and joined first, so it cannot store a token after sign-out.
    void sign_out_subscription_async(std::string origin) {
        cancel_aux_.store(true);
        if (aux_.joinable()) aux_.join();
        cancel_aux_.store(false);
        aux_busy_ = true;
        aux_ = std::thread([this, origin] {
            tl_cancel = &cancel_aux_;
            sign_out_subscription(origin);
            {
                std::lock_guard<std::mutex> g(m_);
                secret_check_ = 0;
                chat_.push_back({"info", "Signed out of the subscription on this device."});
            }
            aux_busy_ = false;
        });
    }

    // Deletes the token locally and asks the server to revoke it.
    void sign_out_subscription(const std::string& origin) {
        std::string tok;
        if (secrets_.get("gateway_token", tok)) {
            HttpRequest req;
            req.method = "POST";
            req.url = origin + "/api/ai/revoke";
            req.body = "{}";
            req.timeout_ms = 8000;
            req.headers = {"content-type: application/json", "authorization: Bearer " + tok};
            http_(req);
            passkeys::secure_wipe(req.headers.back());
            passkeys::secure_wipe(tok);
        }
        secrets_.remove("gateway_token");
        std::lock_guard<std::mutex> g(m_);
        quota_ = Quota{};
    }

    // ---- status for the page -----------------------------------------------------------------------------
    std::string status_json(const UserConfig& cfg, bool detailed) {
        using J = passkeys::Json;
        AiSettings s;
        {
            std::lock_guard<std::mutex> g(m_);
            s = settings_;
        }
        J j = J::object();
        j.set("mode", s.mode);
        j.set("onboard", needs_onboarding(cfg.ai_onboarded_version));
        j.set("idle_min", s.idle_unload_min);
        j.set("debug", cfg.debug_logs_enabled);
        j.set("local_model", cfg.ai_local_model);
        j.set("sandbox", sandbox_.root().string());
        {
            // keyring lookups can be slow or prompt the user, so they are cached for 30 s
            std::unique_lock<std::mutex> g(m_);
            if (now_s() - secret_check_ > 30) {
                g.unlock();
                const bool k = secrets_.has("byok_key"), t = secrets_.has("gateway_token");
                g.lock();
                has_key_ = k;
                has_token_ = t;
                secret_check_ = now_s();
            }
            j.set("has_key", has_key_);
            j.set("has_token", has_token_);
        }
        j.set("keyring", secrets_.uses_os_keyring());
        {
            std::lock_guard<std::mutex> g(m_);
            j.set("busy", busy_);
            j.set("error", error_);
            std::string state = "off";
            if (s.mode != "off") state = busy_ ? "working" : pulling_ ? "loading" : error_.empty() ? "ready" : "error";
            j.set("state", state);
            J chat = J::array();
            for (const auto& l : chat_) { J o = J::object(); o.set("r", l.role).set("t", l.text); chat.push(o); }
            j.set("chat", chat);
            J q = J::object();
            q.set("known", quota_.known);
            q.set("used_5h", static_cast<long long>(quota_.used_5h)).set("cap_5h", static_cast<long long>(quota_.cap_5h)).set("reset_5h", static_cast<long long>(quota_.reset_5h));
            q.set("used_week", static_cast<long long>(quota_.used_week)).set("cap_week", static_cast<long long>(quota_.cap_week)).set("reset_week", static_cast<long long>(quota_.reset_week));
            q.set("used_month", static_cast<long long>(quota_.used_month)).set("cap_month", static_cast<long long>(quota_.cap_month));
            j.set("quota", q);
            J pull = J::object();
            pull.set("active", pulling_).set("pct", pull_pct_).set("text", pull_text_);
            j.set("pull", pull);
        }
        if (detailed) {
            const Hardware hw = scan_hardware(data_dir_.string());
            const TierChoice c = local_choice(s);
            J h = J::object();
            h.set("ram_total_mb", static_cast<long long>(hw.ram_total_mb)).set("ram_free_mb", static_cast<long long>(hw.ram_free_mb));
            h.set("cores", static_cast<int>(hw.cores)).set("ok", c.ok).set("tier", c.tier.name).set("model", c.tier.model).set("reason", c.reason);
            h.set("size_mb", static_cast<long long>(c.tier.disk_mb));
            // Ready-made texts (ai_tiers.hpp) so the page shows the same figures and rounding as the refusal reason. When no tier
            // fits, the figures are those of the smallest one, which is what the reason talks about.
            const Tier& shown = c.ok ? c.tier : tiers().front();
            h.set("need_free_mb", static_cast<long long>(free_ram_needed_mb(shown))).set("need_text", gb_text_up(free_ram_needed_mb(shown)));
            h.set("size_text", gb_text_up(shown.disk_mb)).set("free_text", gb_text_down(hw.ram_free_mb)).set("total_text", gb_text_near(hw.ram_total_mb));
            const OllamaStatus os = ollama_status(http_);
            h.set("ollama", os.running).set("ollama_installed", os.running || !find_ollama_binary().empty());
            h.set("downloaded", c.ok && ollama_has_model(os, c.tier.model));
            j.set("hw", h);
        }
        return j.dump();
    }

private:
    SecretStore& secrets_;
    fs::path data_dir_;
    Sandbox sandbox_;
    HttpFn http_;
    RenderFn render_;
    std::function<bool(std::string&)> starter_ = [](std::string& e) { return start_ollama_server(find_ollama_binary(), e); };
    AiSettings settings_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::thread worker_, puller_, reaper_, aux_;
    std::atomic<bool> aux_busy_{false};
    std::atomic<bool> cancel_aux_{false};
    std::atomic<bool> cancel_{false};
    bool stop_ = false, busy_ = false, pulling_ = false;
    std::atomic<bool> cancel_pull_{false};
    long long secret_check_ = 0;
    bool has_key_ = false, has_token_ = false;
    int pull_pct_ = 0;
    std::string pull_text_, error_, loaded_model_;
    std::vector<ChatLine> chat_;
    std::vector<Turn> history_;
    Quota quota_;
    long long last_used_ = 0;

    static long long now_s() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

    void join_pull() { if (puller_.joinable()) puller_.join(); }
    bool busy_snapshot() { std::lock_guard<std::mutex> g(m_); return busy_; }

    void set_pull_text(const std::string& t) {
        std::lock_guard<std::mutex> g(m_);
        pull_text_ = t.substr(0, 60);
    }
    void finish_pull(bool ok, const std::string& err) {
        std::lock_guard<std::mutex> g(m_);
        pulling_ = false;
        pull_pct_ = ok ? 100 : 0;
        if (!ok && !err.empty()) { error_ = err; debuglog::log("ai", "model download failed: " + err); }
    }

    void notify_error(const std::string& what) {
        debuglog::log("ai", "error: " + what);
        if (on_error) on_error(what);
    }

    void fail(const std::string& msg) {
        {
            std::lock_guard<std::mutex> g(m_);
            error_ = msg;
            chat_.push_back({"error", msg});
            busy_ = false;
        }
        notify_error(msg);
    }

    void run(const std::string& text, const std::string& page_url, AiSettings s) {
        tl_cancel = &cancel_;
        std::string key; // wiped on every way out of this function
        struct Wipe { std::string& k; ~Wipe() { passkeys::secure_wipe(k); } } wipe_guard{key};
        ToolEnv env;
        env.http = http_;
        {
            std::lock_guard<std::mutex> lk(m_);
            env.render = render_;
        }
        env.board_note = [this](const std::string& t, const std::string& x, const std::string& u) {
            return add_note_to_board(data_dir_ / "notes_boards.json", t, x, u);
        };
        env.notes_create = [this](const passkeys::Json& args) { return notes_create_from_args(data_dir_ / "notes_boards.json", args); };
        env.notes_list = [this](const std::string& board) { return notes_list_text(data_dir_ / "notes_boards.json", board); };
        env.tor = s.tor;
        if (s.tor) env.proxy = "socks5h://127.0.0.1:" + std::to_string(s.tor_port);
        const std::time_t t = std::time(nullptr);
        char d[16], hm[8];
        std::tm tmv{};
#if defined(_WIN32)
        localtime_s(&tmv, &t);
#else
        localtime_r(&t, &tmv);
#endif
        std::strftime(d, sizeof(d), "%Y-%m-%d", &tmv);
        std::strftime(hm, sizeof(hm), "%H:%M", &tmv);
        env.today = d;
        env.now_hm = hm;

        ChatFn chat;
        bool small_model = false;
        std::string model;
        if (s.mode == "local") {
            small_model = true;
            const TierChoice c = local_choice(s);
            if (!c.ok) return fail("This computer cannot run the free local AI: " + c.reason);
            model = c.tier.model;
            const OllamaStatus os = ollama_status(http_);
            if (!os.running) return fail("Ollama is not running. Install it from ollama.com and start it.");
            if (!ollama_has_model(os, model)) return fail("The local model is not downloaded yet. Press Download in AI settings.");
            const int idle = s.idle_unload_min;
            chat = [this, model, idle](const std::string& sys, const std::vector<Turn>& h, const std::vector<ToolDef>& tools) {
                {
                    std::lock_guard<std::mutex> g(m_);
                    loaded_model_ = model;
                    last_used_ = now_s();
                }
                return call_ollama(http_, build_ollama_body(model, sys, h, tools, idle));
            };
        } else if (s.mode == "sub" || s.mode == "byok") {
            const bool gw = s.mode == "sub";
            if (!secrets_.get(gw ? "gateway_token" : "byok_key", key)) return fail(gw ? "Subscription is not active. Open AI settings to subscribe or sign in." : "No API key saved. Paste your Anthropic key in AI settings.");
            const std::string proxy = env.proxy;
            const std::string origin = s.origin;
            chat = [this, &key, gw, origin, proxy](const std::string& sys, const std::vector<Turn>& h, const std::vector<ToolDef>& tools) {
                Reply r = call_anthropic(http_, key, gw, origin, build_anthropic_body(sys, h, tools, gw), proxy);
                if (r.quota.known) { std::lock_guard<std::mutex> g(m_); quota_ = r.quota; }
                return r;
            };
        } else {
            return fail("AI is turned off. Choose a mode in AI settings.");
        }
        std::vector<Turn> history;
        {
            std::lock_guard<std::mutex> g(m_);
            history = history_;
        }
        RunResult rr = run_task(chat, sandbox_, env, history, text, small_model, page_url, &cancel_);
        std::string failure;
        {
        std::lock_guard<std::mutex> g(m_);
        history_ = history;
        if (rr.quota.known) quota_ = rr.quota;
        if (rr.ok) chat_.push_back({"ai", rr.text});
        for (const auto& f : rr.files_written) chat_.push_back({"file", f});
        if (!rr.ok) {
            error_ = rr.cap_hit ? "Usage limit reached. It resets at the time shown in the meter; on desktop you can switch to the free local AI." : rr.error;
            chat_.push_back({"error", error_});
            if (!rr.cancelled) failure = rr.cap_hit ? "usage cap reached" : "task failed: " + rr.error;
        }
        busy_ = false;
        }
        if (!failure.empty()) notify_error(failure);
    }

    // Frees the local model's RAM after the idle time.
    void reaper_loop() {
        std::unique_lock<std::mutex> lk(m_);
        while (!stop_) {
            cv_.wait_for(lk, std::chrono::seconds(20));
            if (stop_) break;
            if (loaded_model_.empty() || busy_) continue;
            if (now_s() - last_used_ >= static_cast<long long>(settings_.idle_unload_min) * 60) {
                const std::string model = loaded_model_;
                loaded_model_.clear();
                lk.unlock();
                ollama_unload(http_, model);
                lk.lock();
            }
        }
    }
};

} // namespace horeyeus::ai
