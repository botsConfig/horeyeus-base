// HOR EYE US Passkeys — interop harness.
//
// Drives the REAL portable core (horeyeus::passkeys::Authenticator + OpenSslCryptoBackend) the
// same way the Linux glue does (parse_shim_envelope -> Authenticator::handle), with a scripted
// prompt (fixed PIN, auto-consent) and a store under horeyeus::platform::temp_root_dir().
//
// Usage:
//   passkey_interop --op create|get --origin <url> --store <name> --pin <pin> [--pick <n>]
//                   [--timeout <ms>] [--reset]
// stdin : the publicKey options exactly as the shim serialises them (BufferSources as b64url).
// stdout: the native reply exactly as the shim receives it ({"ok":true,"credential":{...}} or
//         {"ok":false,"name":...,"message":...}).
// stderr: one JSON line per prompt shown ({"prompt":{kind,origin,rpId,...}}), for assertions.
// Exit code: 0 when a reply was produced (even an error reply), 2 on usage errors.

#include "../../src/passkeys.hpp"
#include "../../src/passkeys_openssl.hpp"

#include <cstdlib>
#include <iostream>
#include <iterator>
#include <string>

using namespace horeyeus;
using namespace horeyeus::passkeys;

namespace {

// ==================== SCRIPTED PROMPT ====================
class ScriptedPrompt final : public PromptUi {
public:
    ScriptedPrompt(std::string pin, size_t pick) : pin_(std::move(pin)), pick_(pick) {}
    int calls = 0;

    bool prompt(const PromptRequest& r, PromptResult& out) override {
        ++calls;
        Json p = Json::object();
        p.set("kind", r.kind == CeremonyKind::Create ? "create" : "get");
        p.set("origin", r.origin);
        p.set("rpId", r.rp_id);
        p.set("rpName", r.rp_name);
        p.set("userName", r.user_name);
        p.set("userDisplayName", r.user_display_name);
        Json acc = Json::array();
        for (const auto& a : r.accounts) acc.push(a);
        p.set("accounts", std::move(acc));
        p.set("setupPin", r.setup_pin);
        p.set("pinRule", r.pin_rule);
        p.set("consentOnly", r.consent_only);
        p.set("noticeOnly", r.notice_only);
        p.set("notice", r.notice);
        p.set("privateMode", r.private_mode);
        p.set("error", r.error);
        p.set("timeoutMs", r.timeout_ms);
        Json line = Json::object();
        line.set("prompt", std::move(p));
        std::cerr << line.dump() << "\n";
        // A retry means our fixed PIN was rejected: behave like a user who gives up. Notices are closed.
        if (!r.error.empty() || r.notice_only) return false;
        out.pin = pin_;
        out.pin_confirm = pin_;
        out.account_index = pick_;
        return true;
    }

private:
    std::string pin_;
    size_t pick_;
};

// ==================== COMMAND-LINE HELPERS ====================
int usage() {
    std::cerr << "usage: passkey_interop --op create|get --origin <url> --store <name> --pin <pin> "
                 "[--pick n] [--timeout ms] [--reset] < publicKey.json\n";
    return 2;
}

bool safe_store_name(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) if (!is_b64url_char(c)) return false;
    return true;
}

}  // namespace

// ==================== MAIN ====================
int main(int argc, char** argv) {
    std::string op, origin, store_name, pin;
    size_t pick = 0;
    long long timeout = 60000;
    bool reset = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](std::string& v) { if (i + 1 >= argc) return false; v = argv[++i]; return true; };
        std::string v;
        if (a == "--op" && next(v)) op = v;
        else if (a == "--origin" && next(v)) origin = v;
        else if (a == "--store" && next(v)) store_name = v;
        else if (a == "--pin" && next(v)) pin = v;
        else if (a == "--pick" && next(v)) pick = static_cast<size_t>(std::strtoul(v.c_str(), nullptr, 10));
        else if (a == "--timeout" && next(v)) timeout = std::strtoll(v.c_str(), nullptr, 10);
        else if (a == "--reset") reset = true;
        else return usage();
    }
    if ((op != "create" && op != "get") || origin.empty() || pin.empty() || !safe_store_name(store_name)) return usage();

    const std::string options((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
    Json pk;
    if (!json_parse(options, pk) || !pk.is_object()) {
        std::cout << error_reply("TypeError", "harness: stdin is not a publicKey JSON object") << "\n";
        return 0;
    }

    const std::filesystem::path dir = platform::temp_root_dir() / ("horeyeus-passkey-interop-" + store_name);
    std::error_code ec;
    if (reset) std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
#if !defined(_WIN32)
    std::filesystem::permissions(dir, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
#endif

    OpenSslCryptoBackend crypto;
    Authenticator auth(crypto, dir / kStoreFileName);

    // Mirror the browser glue: the view committed --origin; the shim sends its document-start location.origin.
    const Origin committed = parse_origin(origin);
    if (!committed.valid) {
        std::cout << error_reply("SecurityError", "harness: --origin is not a URL with an origin") << "\n";
        return 0;
    }
    DocumentTracker docs;
    int view_obj = 0;
    docs.navigation(&view_obj, NavEvent::Started);
    docs.navigation(&view_obj, NavEvent::Committed, origin);

    // Build the message exactly like the shim's send(): token, op, requestId, timeout, origin, publicKey.
    Bytes tok(32), rid(12);
    if (!crypto.random_bytes(tok.data(), tok.size()) || !crypto.random_bytes(rid.data(), rid.size())) {
        std::cout << error_reply("UnknownError", "harness: RNG failed") << "\n";
        return 0;
    }
    const std::string token = b64url_encode(tok);
    const std::string message = std::string("{\"token\":") + json_quote(token) + ",\"op\":" + json_quote(op) +
                                ",\"requestId\":" + json_quote(b64url_encode(rid)) +
                                ",\"timeout\":" + std::to_string(timeout) + ",\"origin\":" + json_quote(committed.serialized) +
                                ",\"publicKey\":" + pk.dump() + "}";
    const ShimEnvelope env = parse_shim_envelope(message, token);
    if (!env.ok || env.op != op) {
        std::cout << error_reply("NotAllowedError", "harness: envelope rejected") << "\n";
        return 0;
    }

    const DocTicket ticket = docs.begin(&view_obj, env.origin, steady_now_ms());
    if (!ticket.ok) {
        std::cout << error_reply("NotAllowedError", "harness: " + ticket.error) << "\n";
        return 0;
    }

    ScriptedPrompt ui(pin, pick);
    CeremonyContext ctx;
    ctx.origin_url = ticket.origin;  // committed origin of the sending view (native), as in the browser
    ctx.private_mode = false;
    std::cout << auth.handle(message, ctx, ui) << "\n";
    return 0;
}
