// macOS port of the browser window (Objective-C++, ARC): WKWebView tabs, AppKit toolbar and pill tab strip,
// PEROW Passkeys glue, goudp:// app tabs and the perow:// page scheme handler.
// ==================== INCLUDES ====================
#include "navigation.hpp"
#include "copy_address.hpp"
#include "open_file.hpp"
#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

#include "browser_ui.hpp"
#include "ai_bridge.hpp"
#include "ai_service.hpp"
#include "builtin_pages.hpp"
#include "community_api.hpp"
#include "community_pages.hpp"
#include "extensions_manager.hpp"
#include "js_payloads.hpp"
#include "page_messages.hpp"
#include "passkeys.hpp"
#include "platform.hpp"
#include "port_common.hpp"
#include "reskin_runtime.hpp"
#include "ui_i18n.hpp"
#include "corner_style.hpp"
#include "chrome_layout.hpp"
#include "page_finish.hpp"
#include "go_udp_process.hpp"
#include "history_suggest.hpp"
#include "web_suggest.hpp"
#include "tab_drag.hpp"
#include "tab_colors.hpp"
#include "updater.hpp"
#include "command_palette.hpp"
#include "ai_panel.hpp"
#include "ai_notes_board.hpp"
#include "favicon_cache.hpp"
#include "favicon_fetch.hpp"
#include "reading_list.hpp"
#include "gcm_portable.hpp"
#include "vault.hpp"
#include "password_gen.hpp"
// The 2.7.0 port lives in src/port_mac_part0.inc .. part3.inc (included below). The members and selectors below are
// defined in those files, which the checker does not read:
// port-check: hidden p0_closed_window_push, p0LinkHover:, p0RunAction:, p0LinkHover, p0RunAction, tab_groups_save, perm_drop_view, p0_share_menu, p0_reading_after_add, p0_fullscreen_hint, p0_find_show, p0_find_run
#include "content_scripts.hpp"
#include "closed_tabs_store.hpp"
#include "find_options.hpp"
#include "filter_list.hpp"
#include "search_keywords.hpp"
#include "site_prefs.hpp"
#include "ui_data.hpp"
#include "ui_fix.hpp"
#include "ui_fix4.hpp"
#include "ui_gaps.hpp"
#include "ui_keys.hpp"
#include "ui_life.hpp"
#include "ui_save.hpp"
#include "ui_sugg.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// 2.7.0 port, part 2 (tabs, keys, suggestions, data, life, save, gaps): see port_mac_part2.inc
#define PORT_MAC_P2_SECTION 0
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION

// ==================== PASSKEY SYSTEM IMPORTS ====================
// PEROW Passkeys (macOS): Security.framework keys, LocalAuthentication user verification,
// CommonCrypto SHA-256 / PBKDF2. Imported after the portable headers so no Apple macro touches them.
#import <LocalAuthentication/LocalAuthentication.h>
#import <Security/Security.h>
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonDigest.h>
#include <CommonCrypto/CommonKeyDerivation.h>

typedef void (^HoreyeusPasskeyReplyBlock)(id reply, NSString* errorMessage);

namespace fs = std::filesystem;

// ==================== GOUDP TAB INTERFACE ====================
// goudp:// (see go_pages.hpp): one per app tab. It owns that tab's WKWebView set-up: serves the shell for
// the one goudp:// address (no other request and no navigation), takes the page's messages, and runs the
// horeyeus-udp helper. The view has no browser scripts, no bridge and a data store of its own.
@interface HoreyeusGoUdpTab : NSObject <WKScriptMessageHandler, WKNavigationDelegate, WKURLSchemeHandler>
@property (nonatomic, weak) WKWebView* webView;
@property (nonatomic, assign) BOOL blocked;  // Tor: explain why, never start the helper
@property (nonatomic, assign) BOOL loaded;   // the shell is in; nothing else may load
- (instancetype)initWithUrl:(const std::string&)url dataDir:(const std::string&)dir;
- (void)stop;
@end

// ==================== AI COMPANION: HIDDEN PAGE LOADER ====================
// Invisible page loader for the AI companion's browse_page tool (never shown, private session). Global scope: ObjC.
@interface HoreyeusHiddenLoader : NSObject <WKNavigationDelegate>
@property (nonatomic, strong) WKWebView* view;
@property (nonatomic, copy) void (^done)(BOOL ok, NSString* text, NSString* err);
@property (nonatomic, assign) BOOL finished;
@property (nonatomic, assign) BOOL loaded;
@property (nonatomic, strong) NSWindow* win;      // never shown: gives the view a size to render into
@property (nonatomic, copy) NSString* shotPath;   // PNG to write, or nil
@property (nonatomic, copy) NSString* pageText;
- (void)startWithURL:(NSString*)url userAgent:(NSString*)ua shot:(NSString*)shot;
@end

// ==================== PART 0 (Linux 2.7.0): OBJECTIVE-C CLASSES ====================
#define HY_P0_SECTION 1
#include "port_mac_part0.inc"
#undef HY_P0_SECTION
@class HoreyeusBaseMacController;   // used by the port part 3 prototypes inside namespace horeyeus
@class HoreyeusBaseSchemeHandler;

// ==================== FILE-LOCAL HELPERS ====================
namespace horeyeus {

namespace {

std::string normalize_input_url(const std::string& raw, const UserConfig& cfg) { return normalize_browser_input(raw, cfg); }

// The query of an internal page URL ("?from=setup"), cut at '#', keeping only [A-Za-z0-9=&_.-]. "" when none. Used to
// send a page back to its own address (with ?from=setup) after an action, without trusting the rest of the URL.
std::string safe_page_query(const std::string& url) {
    const size_t q = url.find('?');
    if (q == std::string::npos) return {};
    const size_t end = std::min(url.find('#', q), url.size());
    std::string out = "?";
    for (size_t i = q + 1; i < end && out.size() < 129; ++i) {
        const char c = url[i];
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '=' || c == '&' || c == '_' || c == '.' || c == '-') out.push_back(c);
    }
    return out.size() > 1 ? out : std::string();
}

std::string load_logo_svg() {
    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/perow-mark.svg",
             exe.parent_path() / "Resources/assets/perow-mark.svg",
             fs::path("assets/perow-mark.svg"),
             exe / "assets/perow.svg",
             exe.parent_path() / "Resources/assets/perow.svg",
             fs::path("assets/perow.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream ss; ss << in.rdbuf();
            return ss.str();
        }
    }
    return {};
}

std::string origin_of(const std::string& raw) {
    size_t pos = raw.find("://");
    if (pos == std::string::npos) return {};
    size_t s = pos + 3, e = raw.find_first_of("/?#", s);
    std::string sch = raw.substr(0, pos), host = (e == std::string::npos) ? raw.substr(s) : raw.substr(s, e - s);
    for (char& c : sch) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return host.empty() ? std::string{} : (sch + "://" + host);
}

std::string extract_json_str(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string v;
    while (i < json.size()) {
        char ch = json[i++];
        if (ch == '\\' && i < json.size()) v.push_back(json[i++]);
        else if (ch == '"') return v;
        else if (static_cast<unsigned char>(ch) >= 0x20) v.push_back(ch);
    }
    return {};
}

int extract_json_num(const std::string& json, const std::string& key, int fb = 0) {
    std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return fb;
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return fb;
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    size_t j = i;
    if (j < json.size() && (json[j] == '-' || json[j] == '+')) ++j;
    while (j < json.size() && std::isdigit(static_cast<unsigned char>(json[j]))) ++j;
    if (j == i) return fb;
    try { return std::stoi(json.substr(i, j - i)); } catch (...) { return fb; }
}

} // namespace

// ==================== PASSKEYS: MACOS GLUE ====================
// PEROW Passkeys — macOS glue
//  * Shim: build_passkey_shim_script(token, /*force_install=*/true) as a document-start WKUserScript,
//    forMainFrameOnly:YES, page world (the native PublicKeyCredential fails without Apple's entitlement).
//  * Handler "horeyeusPasskey": WKScriptMessageHandlerWithReply on macOS 11+, otherwise a plain
//    WKScriptMessageHandler + evaluateJavaScript(build_shim_delivery_script(...)).
//  * Origin = the origin COMMITTED in the view (DocumentTracker, fed from didStartProvisionalNavigation /
//    didReceiveServerRedirect / didCommitNavigation; WKWebView.URL is the provisional URL during a load and
//    is never used). The shim's document-start location.origin and the MAIN frame's securityOrigin must both
//    equal it; results are delivered only while no navigation happened since the request (generation).
//  * Only the visible tab of the main window may ask; after the user dismisses a sheet the site is refused
//    without prompting for 10 s (doubling, max 5 min). A page cancel cannot close a sheet before it was
//    visible kMinPromptVisibleMs. One ceremony per web view; all ceremonies run one at a time on a
//    serial dispatch queue (Authenticator::handle() blocks inside PromptUi::prompt()).
//  * Keys: Security.framework P-256, Secure Enclave + kSecAccessControlUserPresence when available, else a
//    software key in the login keychain. User verification = LocalAuthentication
//    (LAPolicyDeviceOwnerAuthentication: Touch ID or the login password); the evaluated LAContext is handed to
//    SecItemCopyMatching so the Secure Enclave key's own UserPresence check is satisfied without a 2nd prompt.
//    No passkey PIN on macOS (CryptoBackend::verifies_user() == true); passkeys.json stays the shared store.
namespace passkeys {
namespace mac {

// ==================== PASSKEYS: STRING HELPERS ====================
inline NSString* ns_utf8(const std::string& s) {
    NSString* r = [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding];
    return r ? r : @"";
}

inline std::string std_utf8(NSString* s) {
    if (!s) return {};
    const char* c = [s UTF8String];
    return c ? std::string(c) : std::string();
}

inline constexpr const char* kKeychainTagPrefix = "org.horeyeus.passkey.";
inline constexpr const char* kKeychainLabel = "HorEYEuS Passkey";

// ==================== PASSKEYS: CRYPTO BACKEND ====================
class MacCryptoBackend final : public CryptoBackend {
public:
    bool random_bytes(uint8_t* out, size_t n) override {
        if (n == 0) return true;
        return out && SecRandomCopyBytes(kSecRandomDefault, n, out) == errSecSuccess;
    }

    Bytes sha256(const uint8_t* data, size_t n) override {
        if (n > 0xFFFFFFFFu) return {};
        Bytes out(CC_SHA256_DIGEST_LENGTH);
        static const uint8_t kEmpty = 0;
        CC_SHA256(data ? static_cast<const void*>(data) : static_cast<const void*>(&kEmpty), static_cast<CC_LONG>(n), out.data());
        return out;
    }

    bool pbkdf2_sha256(const std::string& password, const Bytes& salt, uint32_t iterations, size_t out_len,
                       Bytes& out) override {
        out.assign(out_len, 0);
        if (out_len == 0 || iterations == 0) return false;
        static const uint8_t kEmpty = 0;
        const int rc = CCKeyDerivationPBKDF(kCCPBKDF2, password.data(), password.size(),
                                            salt.empty() ? &kEmpty : salt.data(), salt.size(), kCCPRFHmacAlgSHA256,
                                            iterations, out.data(), out.size());
        if (rc != kCCSuccess) {
            secure_wipe(out);
            out.clear();
            return false;
        }
        return true;
    }

    // AES-256-GCM for the password vault. CommonCrypto has no public GCM, so gcm_portable.hpp builds it on one
    // AES block (CCCrypt, ECB, no padding). Only a backend made with with_gcm == true does it: the passkey core
    // never reaches GCM here (verifies_user() skips the PIN/KEK and wraps_private_keys() is false below), and the
    // AI secret store keeps its keychain-only behaviour, so both stay on the default (false).
    explicit MacCryptoBackend(bool with_gcm = false) : with_gcm_(with_gcm) {}

    // True once the known-answer vectors of gcm::self_test passed on this machine (checked once, then cached).
    // When false the vault reports itself unavailable, so a broken build can never write a badly encrypted vault.
    static bool gcm_self_test_ok() {
        static const bool ok = ::horeyeus::gcm::self_test(&MacCryptoBackend::make_block_fn);
        return ok;
    }

    bool aes256gcm_encrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& plaintext,
                           Bytes& ciphertext_and_tag) override {
        ciphertext_and_tag.clear();
        if (!with_gcm_ || key.size() != 32 || iv.size() != 12 || !gcm_self_test_ok()) return false;
        return ::horeyeus::gcm::seal(make_block_fn(key), iv, aad, plaintext, ciphertext_and_tag);
    }
    bool aes256gcm_decrypt(const Bytes& key, const Bytes& iv, const Bytes& aad, const Bytes& ciphertext_and_tag,
                           Bytes& plaintext) override {
        plaintext.clear();
        if (!with_gcm_ || key.size() != 32 || iv.size() != 12 || ciphertext_and_tag.size() < 16 || !gcm_self_test_ok()) return false;
        return ::horeyeus::gcm::open(make_block_fn(key), iv, aad, ciphertext_and_tag, plaintext);
    }

    bool generate_p256(const std::string& cred_id_b64url, GeneratedKey& out) override {
        @autoreleasepool {
            if (cred_id_b64url.empty()) return false;
            const std::string tag = std::string(kKeychainTagPrefix) + cred_id_b64url;
            bool enclave = true;
            SecKeyRef priv = create_key(tag, true);
            if (!priv) {
                enclave = false;  // no Secure Enclave, or the build lacks the data-protection keychain entitlement
                priv = create_key(tag, false);
            }
            if (!priv) return false;
            const std::string blob_str = std::string(enclave ? "se:" : "kc:") + tag;
            const Bytes blob(blob_str.begin(), blob_str.end());
            SecKeyRef pub = SecKeyCopyPublicKey(priv);
            CFRelease(priv);
            if (!pub) {
                delete_private_key(blob);
                return false;
            }
            CFErrorRef err = NULL;
            CFDataRef raw = SecKeyCopyExternalRepresentation(pub, &err);
            CFRelease(pub);
            if (err) CFRelease(err);
            if (!raw) {
                delete_private_key(blob);
                return false;
            }
            const UInt8* p = CFDataGetBytePtr(raw);
            const CFIndex len = CFDataGetLength(raw);
            if (!p || len != 65 || p[0] != 0x04) {
                CFRelease(raw);
                delete_private_key(blob);
                return false;
            }
            // SubjectPublicKeyInfo DER for id-ecPublicKey / prime256v1, followed by the 65-byte point 04||x||y.
            static const uint8_t kSpkiPrefix[] = {0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce,
                                                  0x3d, 0x02, 0x01, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d,
                                                  0x03, 0x01, 0x07, 0x03, 0x42, 0x00};
            out.spki_der.assign(kSpkiPrefix, kSpkiPrefix + sizeof(kSpkiPrefix));
            out.spki_der.insert(out.spki_der.end(), p, p + 65);
            out.x.assign(p + 1, p + 33);
            out.y.assign(p + 33, p + 65);
            CFRelease(raw);
            out.private_blob = blob;  // a keychain reference, not key material
            return true;
        }
    }

    bool sign_es256(const Bytes& private_blob, const Bytes& message, Bytes& der_signature) override {
        @autoreleasepool {
            der_signature.clear();
            SecKeyRef key = copy_private_key(private_blob, auth_context_);
            if (!key) return false;
            NSData* data = [NSData dataWithBytes:message.data() length:message.size()];
            CFErrorRef err = NULL;
            // The backend hashes (SHA-256) and returns an X9.62 DER ECDSA signature.
            CFDataRef sig = SecKeyCreateSignature(key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                                  (__bridge CFDataRef)data, &err);
            CFRelease(key);
            if (err) CFRelease(err);
            if (!sig) return false;
            const UInt8* p = CFDataGetBytePtr(sig);
            const CFIndex len = CFDataGetLength(sig);
            if (p && len > 0) der_signature.assign(p, p + len);
            CFRelease(sig);
            return !der_signature.empty();
        }
    }

    bool wraps_private_keys() const override { return false; }
    bool verifies_user() const override { return true; }

    void delete_private_key(const Bytes& private_blob) override {
        @autoreleasepool {
            bool enclave = false;
            std::string tag;
            if (!parse_blob(private_blob, enclave, tag)) return;
            NSMutableDictionary* q = base_query(tag, enclave);
            (void)SecItemDelete((__bridge CFDictionaryRef)q);
        }
    }

    // Worker thread only (ceremonies are serialized): the LAContext evaluated by the prompt for this ceremony.
    void set_auth_context(LAContext* ctx) { auth_context_ = ctx; }
    LAContext* auth_context() const { return auth_context_; }

private:
    bool with_gcm_ = false;

    // One AES-256 block under `key`, through CommonCrypto (ECB, no padding). The key copy is wiped when the last
    // copy of the returned function goes away. Returns true only for kCCSuccess with exactly 16 bytes written.
    static ::horeyeus::gcm::BlockFn make_block_fn(const Bytes& key) {
        std::shared_ptr<Bytes> k(new Bytes(key), [](Bytes* p) { secure_wipe(*p); delete p; });
        return [k](const uint8_t in[16], uint8_t out[16]) -> bool {
            if (k->size() != static_cast<size_t>(kCCKeySizeAES256)) return false;
            size_t moved = 0;
            const CCCryptorStatus st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, k->data(), kCCKeySizeAES256,
                                               NULL, in, 16, out, 16, &moved);
            return st == kCCSuccess && moved == 16;
        };
    }

    LAContext* auth_context_ = nil;

    static NSData* tag_data(const std::string& tag) { return [NSData dataWithBytes:tag.data() length:tag.size()]; }

    // Only references created by this backend are accepted (a tampered passkeys.json cannot point at other keys).
    static bool parse_blob(const Bytes& blob, bool& enclave, std::string& tag) {
        const std::string s(blob.begin(), blob.end());
        if (s.size() < 4 || s.size() > 256) return false;
        if (s.compare(0, 3, "se:") == 0) enclave = true;
        else if (s.compare(0, 3, "kc:") == 0) enclave = false;
        else return false;
        tag = s.substr(3);
        const std::string prefix = kKeychainTagPrefix;
        if (tag.size() <= prefix.size() || tag.compare(0, prefix.size(), prefix) != 0) return false;
        for (size_t i = prefix.size(); i < tag.size(); ++i)
            if (!is_b64url_char(tag[i])) return false;
        return true;
    }

    static NSMutableDictionary* base_query(const std::string& tag, bool enclave) {
        NSMutableDictionary* q = [NSMutableDictionary dictionary];
        q[(__bridge id)kSecClass] = (__bridge id)kSecClassKey;
        q[(__bridge id)kSecAttrKeyClass] = (__bridge id)kSecAttrKeyClassPrivate;
        q[(__bridge id)kSecAttrApplicationTag] = tag_data(tag);
        if (enclave) {
            if (@available(macOS 10.15, *)) q[(__bridge id)kSecUseDataProtectionKeychain] = @YES;
        }
        return q;
    }

    static SecKeyRef create_key(const std::string& tag, bool enclave) {
        NSMutableDictionary* priv_attrs = [NSMutableDictionary dictionary];
        priv_attrs[(__bridge id)kSecAttrIsPermanent] = @YES;
        priv_attrs[(__bridge id)kSecAttrApplicationTag] = tag_data(tag);
        priv_attrs[(__bridge id)kSecAttrLabel] = [NSString stringWithUTF8String:kKeychainLabel];
        SecAccessControlRef access = NULL;
        if (enclave) {
            CFErrorRef ac_err = NULL;
            access = SecAccessControlCreateWithFlags(kCFAllocatorDefault, kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
                                                     kSecAccessControlPrivateKeyUsage | kSecAccessControlUserPresence,
                                                     &ac_err);
            if (ac_err) CFRelease(ac_err);
            if (!access) return NULL;
            priv_attrs[(__bridge id)kSecAttrAccessControl] = (__bridge id)access;
        }
        NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
        attrs[(__bridge id)kSecAttrKeyType] = (__bridge id)kSecAttrKeyTypeECSECPrimeRandom;
        attrs[(__bridge id)kSecAttrKeySizeInBits] = @256;
        attrs[(__bridge id)kSecPrivateKeyAttrs] = priv_attrs;
        if (enclave) attrs[(__bridge id)kSecAttrTokenID] = (__bridge id)kSecAttrTokenIDSecureEnclave;
        CFErrorRef err = NULL;
        SecKeyRef key = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attrs, &err);
        if (err) CFRelease(err);
        if (access) CFRelease(access);
        return key;
    }

    static SecKeyRef copy_private_key(const Bytes& blob, LAContext* ctx) {
        bool enclave = false;
        std::string tag;
        if (!parse_blob(blob, enclave, tag)) return NULL;
        NSMutableDictionary* q = base_query(tag, enclave);
        q[(__bridge id)kSecReturnRef] = @YES;
        q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
        if (ctx) q[(__bridge id)kSecUseAuthenticationContext] = ctx;
        CFTypeRef result = NULL;
        const OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)q, &result);
        if (st != errSecSuccess || !result) {
            if (result) CFRelease(result);
            return NULL;
        }
        if (CFGetTypeID(result) != SecKeyGetTypeID()) {
            CFRelease(result);
            return NULL;
        }
        return (SecKeyRef)result;
    }
};

// ==================== PASSKEYS: CEREMONY STATE ====================
struct MacPasskeyCore {
    MacCryptoBackend crypto;
    Authenticator auth{crypto};
    std::mutex mutex;  // held around Authenticator::handle(); perow://passkeys deletes use try_lock
};

class MacPasskeyBridge;

struct MacBridgeShared {
    std::atomic<bool> alive{true};
    MacPasskeyBridge* bridge = nullptr;  // only dereferenced on the main thread while alive
    bool ok() const { return alive.load(); }
};

struct MacCeremony {
    uint64_t serial = 0;
    std::string request_id;
    std::string request_json;
    CeremonyContext ctx;
    DocTicket ticket;  // committed origin + navigation generation at request time
    // Main thread only:
    const void* view_key = nullptr;
    WKWebView* view = nil;
    HoreyeusPasskeyReplyBlock reply = nil;  // macOS 11+ reply handler; must be called exactly once
    NSAlert* alert = nil;
    uint64_t alert_seq = 0;
    long long alert_shown_ms = 0;  // first sheet of this ceremony became visible (steady clock)
    bool cancel_deferred = false;  // a page cancel is waiting for kMinPromptVisibleMs
    // Guarded by m:
    std::mutex m;
    std::condition_variable cv;
    bool cancelled = false;
    bool dismissed = false;  // the user closed a sheet without confirming
    uint64_t prompt_seq = 0;
    bool prompt_done = false;
    bool prompt_ok = false;
    size_t account_index = 0;
    LAContext* la = nil;
};

// Main thread: dismiss the consent sheet of a ceremony (its completion handler then reports "cancel").
inline void close_alert(const std::shared_ptr<MacCeremony>& c) {
    NSAlert* a = c->alert;
    c->alert = nil;
    if (!a) return;
    NSWindow* sheet = a.window;
    NSWindow* parent = sheet.sheetParent;
    if (parent) [parent endSheet:sheet returnCode:NSModalResponseCancel];
}

class MacPromptUi final : public PromptUi {
public:
    MacPromptUi(std::shared_ptr<MacCeremony> c, std::shared_ptr<MacBridgeShared> sh, std::shared_ptr<MacPasskeyCore> core)
        : c_(std::move(c)), sh_(std::move(sh)), core_(std::move(core)) {}
    bool prompt(const PromptRequest& request, PromptResult& result) override;

private:
    std::shared_ptr<MacCeremony> c_;
    std::shared_ptr<MacBridgeShared> sh_;
    std::shared_ptr<MacPasskeyCore> core_;
    bool verify_user(const PromptRequest& request);
};

// ==================== PASSKEYS: BRIDGE ====================
class MacPasskeyBridge {
public:
    struct Sender {
        bool known = false;
        bool private_mode = false;  // Isolation / Tor tab
        bool foreground = false;    // visible tab of the main window, app active
    };
    using SenderLookup = std::function<Sender(WKWebView*)>;
    using ParentWindow = std::function<NSWindow*()>;

    MacPasskeyBridge(SenderLookup lookup, ParentWindow parent)
        : lookup_(std::move(lookup)), parent_(std::move(parent)), core_(std::make_shared<MacPasskeyCore>()),
          shared_(std::make_shared<MacBridgeShared>()) {
        shared_->bridge = this;
        queue_ = dispatch_queue_create("org.horeyeus.passkeys", DISPATCH_QUEUE_SERIAL);
        Bytes t(32);
        if (core_->crypto.random_bytes(t.data(), t.size())) token_ = b64url_encode(t);
        shim_ = token_.empty() ? std::string() : build_passkey_shim_script(token_, /*force_install=*/true);
    }

    ~MacPasskeyBridge() {
        shared_->alive.store(false);
        std::map<const void*, std::shared_ptr<MacCeremony>> open;
        open.swap(active_);
        for (auto& kv : open) {
            cancel(kv.second);
            send_reply(kv.second, error_reply("NotAllowedError", "PEROW Passkeys is shutting down."), false);
            kv.second->view = nil;
        }
    }

    MacPasskeyBridge(const MacPasskeyBridge&) = delete;
    MacPasskeyBridge& operator=(const MacPasskeyBridge&) = delete;

    const std::string& shim_script() const { return shim_; }
    NSWindow* parent_window() const { return parent_ ? parent_() : nil; }

    // reply == nil: pre-macOS 11 handler; results go back through evaluateJavaScript.
    void on_message(WKScriptMessage* message, HoreyeusPasskeyReplyBlock reply) {
        std::string msg;
        if ([message.body isKindOfClass:[NSString class]]) msg = std_utf8((NSString*)message.body);
        const ShimEnvelope env = parse_shim_envelope(msg, token_);
        if (!env.ok) {
            // No/wrong token (e.g. a cross-origin iframe calling the handler directly) or malformed.
            if (reply) reply(ns_utf8(error_reply("NotAllowedError", "Passkey request rejected.")), nil);
            return;
        }
        WKWebView* view = message.webView;
        WKFrameInfo* frame = message.frameInfo;
        const Sender s = (view && lookup_) ? lookup_(view) : Sender{};
        if (!view || !frame || !frame.mainFrame || !s.known) {
            if (reply) reply(ns_utf8(error_reply("NotAllowedError", "Passkeys are only available to the top-level page of a tab.")), nil);
            return;
        }
        const void* key = (__bridge const void*)view;
        auto it = active_.find(key);
        if (env.op == "cancel") {
            if (it != active_.end() && it->second->request_id == env.request_id) page_cancel(view, it->second);
            if (reply) reply(@"{\"ok\":true}", nil);
            return;
        }
        // Origin = the committed origin of this view (never WKWebView.URL, which is the provisional URL during
        // a load). The shim's document-start origin and the main frame's security origin must both equal it.
        const DocTicket ticket = docs_.begin(key, env.origin, steady_now_ms());
        const Origin from_frame = parse_origin(origin_from_security_origin(frame.securityOrigin));
        if (!ticket.doc_ok || !from_frame.valid || from_frame.serialized != ticket.origin) {
            if (reply) reply(ns_utf8(error_reply("NotAllowedError", ticket.doc_ok ? "The page changed while the passkey request was being sent."
                                                                                : ticket.error)),
                             nil);
            return;
        }
        if (!ticket.ok) {  // committed document, but the site is paused after a dismissed prompt
            reply_now(reply, view, env.request_id, error_reply("NotAllowedError", ticket.error), &ticket);
            return;
        }
        if (!s.foreground) {
            reply_now(reply, view, env.request_id,
                      error_reply("NotAllowedError", "Passkeys can only be used from the tab you are looking at."), &ticket);
            return;
        }
        if (it != active_.end()) {
            reply_now(reply, view, env.request_id,
                      error_reply("NotAllowedError", "Another passkey request is already open in this tab."), &ticket);
            return;
        }

        auto c = std::make_shared<MacCeremony>();
        c->serial = next_serial_++;
        c->request_id = env.request_id;
        c->request_json = msg;
        c->ticket = ticket;
        c->ctx.origin_url = ticket.origin;
        c->ctx.private_mode = s.private_mode;
        c->view_key = key;
        c->view = view;
        c->reply = reply;  // ARC retains (copies) the block
        active_[key] = c;

        std::shared_ptr<MacPasskeyCore> core = core_;
        std::shared_ptr<MacBridgeShared> sh = shared_;
        dispatch_async(queue_, ^{
            std::string out;
            {
                std::lock_guard<std::mutex> lk(core->mutex);
                bool was_cancelled;
                {
                    std::lock_guard<std::mutex> clk(c->m);
                    was_cancelled = c->cancelled;
                }
                if (was_cancelled) {
                    out = error_reply("NotAllowedError", "The operation either timed out or was not allowed.");
                } else {
                    MacPromptUi ui(c, sh, core);
                    out = core->auth.handle(c->request_json, c->ctx, ui);
                }
                LAContext* used = core->crypto.auth_context();
                core->crypto.set_auth_context(nil);
                if (used) [used invalidate];  // one evaluation per ceremony
            }
            const std::string json = out;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (sh->ok() && sh->bridge) sh->bridge->finish(c, json);
            });
        });
    }

    // Navigation start / server redirect / commit in a tab (main thread): bumps the view's generation,
    // records the committed origin, and drops any open ceremony of that view.
    void on_navigation(WKWebView* view, NavEvent ev) {
        if (!view) return;
        docs_.navigation((__bridge const void*)view, ev,
                         ev == NavEvent::Committed ? std_utf8(view.URL.absoluteString) : std::string());
        cancel_for_view(view);
    }

    // Drop the open ceremony of a view (the page gets NotAllowedError).
    void cancel_for_view(WKWebView* view) {
        auto it = active_.find((__bridge const void*)view);
        if (it == active_.end()) return;
        std::shared_ptr<MacCeremony> c = it->second;
        active_.erase(it);
        cancel(c);
        send_reply(c, error_reply("NotAllowedError", "The operation either timed out or was not allowed."),
                   docs_.still_current(c->view_key, c->ticket));
        c->view = nil;  // the worker's later result is not delivered a second time
    }

    // perow://passkeys helpers (main thread).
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

    void finish(const std::shared_ptr<MacCeremony>& c, const std::string& json) {
        auto it = active_.find(c->view_key);
        if (it != active_.end() && it->second == c) active_.erase(it);
        close_alert(c);
        bool cancelled, dismissed;
        {
            std::lock_guard<std::mutex> lk(c->m);
            cancelled = c->cancelled;
            dismissed = c->dismissed;
        }
        // Only the document that asked, still committed and not navigating, receives a credential.
        const bool current = docs_.still_current(c->view_key, c->ticket);
        const bool success = reply_is_success(json);
        std::string out = json;
        if (success && (!current || cancelled))
            out = error_reply("NotAllowedError", "The page changed or the request was cancelled before it finished.");
        if (success && current && !cancelled) docs_.record_success(c->view_key);
        else if (!success && dismissed) docs_.record_dismissal(c->view_key, c->ticket.origin, steady_now_ms());
        send_reply(c, out, current);
        c->view = nil;
    }

private:
    SenderLookup lookup_;
    ParentWindow parent_;
    std::shared_ptr<MacPasskeyCore> core_;
    std::shared_ptr<MacBridgeShared> shared_;
    dispatch_queue_t queue_ = nil;
    std::string token_;
    std::string shim_;
    std::map<const void*, std::shared_ptr<MacCeremony>> active_;
    DocumentTracker docs_;
    uint64_t next_serial_ = 1;

    // Page cancel (abort / shim timeout): a sheet visible for less than kMinPromptVisibleMs stays up until
    // then, so an immediate abort cannot be used to probe silently.
    void page_cancel(WKWebView* view, const std::shared_ptr<MacCeremony>& c) {
        const long long now = steady_now_ms();
        const long long shown = c->alert_shown_ms;
        if (shown == 0 || now - shown >= kMinPromptVisibleMs) {
            cancel_for_view(view);
            return;
        }
        if (c->cancel_deferred) return;
        c->cancel_deferred = true;
        std::shared_ptr<MacBridgeShared> sh = shared_;
        const void* key = c->view_key;
        const uint64_t serial = c->serial;
        const long long wait_ms = kMinPromptVisibleMs - (now - shown);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, wait_ms * static_cast<long long>(NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
            if (!sh->ok() || !sh->bridge) return;
            MacPasskeyBridge* b = sh->bridge;
            auto found = b->active_.find(key);
            if (found != b->active_.end() && found->second->serial == serial && found->second->view)
                b->cancel_for_view(found->second->view);
        });
    }

    static std::string origin_from_security_origin(WKSecurityOrigin* so) {
        if (!so) return {};
        std::string scheme = to_lower_ascii(std_utf8(so.protocol));
        std::string host = to_lower_ascii(std_utf8(so.host));
        if (scheme.empty() || host.empty()) return {};
        if (host.find(':') != std::string::npos && host.front() != '[') host = "[" + host + "]";
        std::string u = scheme + "://" + host;
        if (so.port > 0 && so.port <= 65535) u += ":" + std::to_string(static_cast<long>(so.port));
        return u + "/";
    }

    // Main thread. Delivers once: the reply handler (macOS 11+, bound to the sender's JS context) or, for
    // the fallback, an evaluateJavaScript call into the shim's closure-captured resolver, only while the
    // sender's document is still the committed one (doc_current).
    static void send_reply(const std::shared_ptr<MacCeremony>& c, const std::string& json, bool doc_current) {
        if (c->reply) {
            HoreyeusPasskeyReplyBlock r = c->reply;
            c->reply = nil;
            r(ns_utf8(json), nil);
            return;
        }
        WKWebView* view = c->view;
        if (!view || !doc_current) return;
        [view evaluateJavaScript:ns_utf8(build_shim_delivery_script(c->request_id, json)) completionHandler:nil];
    }

    void reply_now(HoreyeusPasskeyReplyBlock reply, WKWebView* view, const std::string& request_id,
                   const std::string& json, const DocTicket* ticket = nullptr) {
        if (reply) reply(ns_utf8(json), nil);
        else if (view && !request_id.empty() && ticket && docs_.still_current((__bridge const void*)view, *ticket))
            [view evaluateJavaScript:ns_utf8(build_shim_delivery_script(request_id, json)) completionHandler:nil];
    }

    static void cancel(const std::shared_ptr<MacCeremony>& c) {
        LAContext* la = nil;
        {
            std::lock_guard<std::mutex> lk(c->m);
            c->cancelled = true;
            la = c->la;
        }
        c->cv.notify_all();
        if (la) [la invalidate];  // ends a pending Touch ID / password sheet
        close_alert(c);
    }
};

// ==================== PASSKEYS: CONSENT SHEET AND USER VERIFICATION ====================
// Main thread: consent (+ account chooser) sheet on the browser window.
inline void show_consent_sheet(const std::shared_ptr<MacCeremony>& c, const std::shared_ptr<MacBridgeShared>& sh,
                               const PromptRequest& req, uint64_t seq) {
    const bool notice = req.notice_only;
    const bool consent = req.consent_only;
    auto report = [notice](const std::shared_ptr<MacCeremony>& cer, uint64_t s, bool ok, size_t idx, bool user_action) {
        {
            std::lock_guard<std::mutex> lk(cer->m);
            if (cer->prompt_seq == s && !cer->prompt_done) {
                cer->prompt_done = true;
                cer->prompt_ok = ok && !cer->cancelled;
                cer->account_index = idx;
                if (user_action && !cer->cancelled && (!ok || notice)) cer->dismissed = true;
            }
        }
        cer->cv.notify_all();
    };
    NSWindow* parent = (sh->ok() && sh->bridge) ? sh->bridge->parent_window() : nil;
    if (!parent) {
        report(c, seq, false, 0, false);
        return;
    }
    const bool create = (req.kind == CeremonyKind::Create);
    // Trusted lines first (committed origin + validated rpId); page-claimed names are one-line sanitized.
    std::string info = "Site: " + req.origin + "\nPasskey for: " + req.rp_id + "\n";
    if (create && !notice) {
        if (!req.rp_name.empty()) info += "\nThe page calls itself: \u201c" + req.rp_name + "\u201d\n";
        std::string acct = account_label(req.user_name, req.user_display_name);
        info += "Account (named by the page): " + acct + "\n";
    } else if (!notice && req.accounts.size() == 1) {
        info += "Account: " + req.accounts[0] + "\n";
    } else if (!notice && req.accounts.size() > 1) {
        info += "Choose the account to sign in with:\n";
    }
    if (!req.notice.empty()) info += "\n" + req.notice;
    if (!notice && !consent) info += "\nYou will confirm with Touch ID or your Mac login password.";
    if (req.private_mode && !notice)
        info += "\n\nThis tab is in Isolation/Tor mode. PEROW Passkeys still works here, and the site will "
                "recognise the passkey's account.";
    if (!req.error.empty()) info += "\n\n" + req.error;

    NSAlert* alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleInformational;
    alert.messageText = create ? @"PEROW Passkeys: create a passkey?" : @"PEROW Passkeys: sign in with a passkey?";
    alert.informativeText = ns_utf8(info);
    if (notice) {
        [alert addButtonWithTitle:@"Close"];
    } else {
        [alert addButtonWithTitle:(consent ? @"Continue" : create ? @"Create Passkey" : @"Continue")];
        [alert addButtonWithTitle:@"Cancel"];
    }
    NSPopUpButton* chooser = nil;
    if (!create && !notice && req.accounts.size() > 1) {
        chooser = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 320, 26) pullsDown:NO];
        // NSMenu keeps duplicate titles (NSPopUpButton -addItemWithTitle: would drop them).
        for (const std::string& label : req.accounts)
            [[chooser menu] addItemWithTitle:ns_utf8(label) action:nil keyEquivalent:@""];
        [chooser selectItemAtIndex:0];
        alert.accessoryView = chooser;
    }
    c->alert = alert;
    c->alert_seq = seq;
    if (c->alert_shown_ms == 0) c->alert_shown_ms = steady_now_ms();
    std::shared_ptr<MacCeremony> cer = c;
    [alert beginSheetModalForWindow:parent
                  completionHandler:^(NSModalResponse response) {
                      // NSModalResponseCancel comes from close_alert() (bridge-initiated); buttons give 1000+.
                      const bool user_action = (response != NSModalResponseCancel);
                      const bool ok = !notice && (response == NSAlertFirstButtonReturn);
                      size_t idx = 0;
                      if (chooser) {
                          const NSInteger sel = chooser.indexOfSelectedItem;
                          idx = sel > 0 ? static_cast<size_t>(sel) : 0;
                      }
                      if (cer->alert_seq == seq) cer->alert = nil;
                      report(cer, seq, ok, idx, user_action);
                  }];
}

inline bool MacPromptUi::verify_user(const PromptRequest& request) {
    LAContext* la = [[LAContext alloc] init];
    {
        std::lock_guard<std::mutex> lk(c_->m);
        if (c_->cancelled) return false;
        c_->la = la;
    }
    bool ok = false;
    NSError* err = nil;
    if ([la canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:&err]) {
        const std::string reason = (request.kind == CeremonyKind::Create ? "create a passkey for " : "sign in to ") +
                                   request.rp_id + (request.kind == CeremonyKind::Create ? "" : " with a passkey");
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block BOOL success = NO;
        [la evaluatePolicy:LAPolicyDeviceOwnerAuthentication
            localizedReason:ns_utf8(reason)
                      reply:^(BOOL result, NSError* error) {
                          (void)error;
                          success = result;
                          dispatch_semaphore_signal(done);
                      }];
        const long long wait_ms = std::max(request.timeout_ms, 1000);
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, wait_ms * static_cast<long long>(NSEC_PER_MSEC))) != 0) {
            [la invalidate];
            (void)dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * static_cast<long long>(NSEC_PER_SEC)));
            ok = false;
        } else {
            ok = (success == YES);
        }
    }
    bool cancelled;
    {
        std::lock_guard<std::mutex> lk(c_->m);
        c_->la = nil;
        cancelled = c_->cancelled;
    }
    if (!ok || cancelled) {
        [la invalidate];
        return false;
    }
    core_->crypto.set_auth_context(la);  // used by sign_es256 (kSecUseAuthenticationContext), invalidated after
    return true;
}

inline bool MacPromptUi::prompt(const PromptRequest& request, PromptResult& result) {
    uint64_t seq;
    {
        std::lock_guard<std::mutex> lk(c_->m);
        if (c_->cancelled) return false;
        seq = ++c_->prompt_seq;
        c_->prompt_done = false;
        c_->prompt_ok = false;
    }
    std::shared_ptr<MacCeremony> c = c_;
    std::shared_ptr<MacBridgeShared> sh = sh_;
    const PromptRequest req = request;
    dispatch_async(dispatch_get_main_queue(), ^{
        bool show = sh->ok();
        {
            std::lock_guard<std::mutex> lk(c->m);
            if (c->cancelled || c->prompt_seq != seq) show = false;
            if (!show && c->prompt_seq == seq) {
                c->prompt_done = true;
                c->prompt_ok = false;
            }
        }
        if (!show) {
            c->cv.notify_all();
            return;
        }
        show_consent_sheet(c, sh, req, seq);
    });

    std::unique_lock<std::mutex> lk(c_->m);
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(request.timeout_ms, 1000)) +
                       std::chrono::seconds(5);
    const bool woke = c_->cv.wait_until(lk, until, [&] { return c_->prompt_done || c_->cancelled; });
    if (!woke || c_->cancelled || !c_->prompt_ok) {
        const bool need_close = !c_->prompt_done;
        c_->prompt_done = true;  // a late sheet answer for this seq is ignored
        lk.unlock();
        if (need_close) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (sh->ok() && c->alert && c->alert_seq == seq) close_alert(c);
            });
        }
        return false;
    }
    result.account_index = c_->account_index;
    lk.unlock();
    // Consent-only (excludeCredentials match) needs no user verification; notices never get here (ok=false).
    if (request.consent_only || request.notice_only) return !request.notice_only;
    // Consent given: now the platform user verification (Touch ID / login password).
    return verify_user(request);
}

}  // namespace mac

// The AI companion keeps its secrets (own Anthropic key, gateway token) as generic passwords in the login keychain.
class MacKeychainSecretStore final : public OsSecretStore {
public:
    std::string provider() const override { return "keychain"; }
    bool available() override { return true; }

    bool store(const std::string& key_id, const Bytes& secret) override {
        if (key_id.empty() || secret.empty()) return false;
        @autoreleasepool {
            NSData* data = [NSData dataWithBytes:secret.data() length:secret.size()];
            NSDictionary* query = base_query(key_id);
            OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)query, (__bridge CFDictionaryRef)@{(__bridge id)kSecValueData: data});
            if (st == errSecItemNotFound) {
                NSMutableDictionary* add = [query mutableCopy];
                add[(__bridge id)kSecValueData] = data;
                add[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
                st = SecItemAdd((__bridge CFDictionaryRef)add, nullptr);
            }
            return st == errSecSuccess;
        }
    }

    bool load(const std::string& key_id, Bytes& secret) override {
        secure_wipe(secret);
        secret.clear();
        if (key_id.empty()) return false;
        @autoreleasepool {
            NSMutableDictionary* q = [base_query(key_id) mutableCopy];
            q[(__bridge id)kSecReturnData] = @YES;
            q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
            CFTypeRef out = nullptr;
            if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &out) != errSecSuccess || !out) return false;
            NSData* data = (__bridge_transfer NSData*)out;
            const uint8_t* p = static_cast<const uint8_t*>(data.bytes);
            secret.assign(p, p + data.length);
            return !secret.empty();
        }
    }

private:
    static NSDictionary* base_query(const std::string& key_id) {
        return @{(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
                 (__bridge id)kSecAttrService: @"org.horeyeus.ai",
                 (__bridge id)kSecAttrAccount: [NSString stringWithUTF8String:key_id.c_str()]};
    }
};

}  // namespace passkeys

// ==================== TOOLBAR AND TAB-STRIP HELPERS ====================
// Toolbar and tab-strip helpers: theme palette -> AppKit (redesign step 5)
// "#RRGGBB" -> NSColor; anything else falls back to the system label colour.
static NSColor* hy_color(const std::string& hex, CGFloat alpha = 1.0) {
    if (hex.size() != 7 || hex[0] != '#') return [NSColor labelColor];
    unsigned v = 0;
    for (size_t k = 1; k < 7; ++k) {
        const char c = hex[k];
        const unsigned d = (c >= '0' && c <= '9') ? static_cast<unsigned>(c - '0')
                                                  : static_cast<unsigned>((c | 0x20) - 'a' + 10) & 0xFu;
        v = (v << 4) | d;
    }
    return [NSColor colorWithSRGBRed:((v >> 16) & 0xFF) / 255.0 green:((v >> 8) & 0xFF) / 255.0
                                blue:(v & 0xFF) / 255.0 alpha:alpha];
}

// SF Symbol (macOS 11+) at `pt` points, medium weight; nil when unavailable (callers keep a text fallback).
static NSImage* hy_symbol(NSString* name, NSString* desc, CGFloat pt) {
    if (!name) return nil;
    if (@available(macOS 11.0, *)) {
        NSImage* img = [NSImage imageWithSystemSymbolName:name accessibilityDescription:desc];
        if (!img) return nil;
        NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:pt weight:NSFontWeightMedium];
        NSImage* sized = [img imageWithSymbolConfiguration:cfg];
        return sized ?: img;
    }
    return nil;
}

// Chrome text face: Inter when installed, else the system font.
static NSFont* hy_ui_font(CGFloat size) {
    return [NSFont fontWithName:@"Inter-Medium" size:size]
               ?: [NSFont fontWithName:@"Inter" size:size]
               ?: [NSFont systemFontOfSize:size weight:NSFontWeightMedium];
}

// ==================== PART 0 (Linux 2.7.0): GLOBALS AND HELPERS ====================
#define HY_P0_SECTION 2
#include "port_mac_part0.inc"
#undef HY_P0_SECTION
// ==================== PORT PART 3: PROTOTYPES (bodies in port_mac_part3.inc) ====================
// (HoreyeusBaseMacController and HoreyeusBaseSchemeHandler are forward-declared at global scope above namespace horeyeus.)
// tab_extra, g_closed_tabs, g_site_prefs, g_page_info_*, g_source_*, g_qr_url: port_mac_part0.inc section 2 (just above).
namespace p3 {
// Page-message names this part handles (the test that scans this file for every mac message looks for these literals).
static const char* const kPart3Messages[] = {
    "scroll-pos:", "hide-element:", "password-generate:", "reopen-closed:", "download-open:", "download-show:",
    "download-copy-link:", "download-retry:", "site-pref-set:", "site-pref-clear:", "session-save:", "session-open:",
    "session-delete:", "cookie-delete:", "clear-site-data:", "clear-data:", "history-remove:", "history-export:",
    "import-bookmarks-html", "cfg_gestures:", "cfg_autofill:", "autofill-save:", "autofill-delete", "cfg_smooth_scroll:",
    "cfg_min_font:", "cfg_bmbar_mode:", "cfg_unload_minutes:", "cfg_clear_cookies_exit:", "cfg_cookie_keep:", "reload_tabs",
    "cfg_confirm_close:", "cfg_reset_defaults", "cfg_ask_download:", "cfg_startup_url:", "cfg_spell:", "cfg_spell_langs:",
    "cfg_adblock:", "cfg_filter_list:", "cfg_force_dark:", "cfg_search_keywords:", "top-site-hide:", "bookmark-keyword:",
    "bookmark-edit:", "bookmark-move:", "reading-open-offline:", "reading_toggle:", "reading_remove:", "reading_open:"};
bool handle_page_message(HoreyeusBaseMacController* c, WKScriptMessage* message, const std::string& msg, bool trusted, const std::string& source);
bool serve_page(HoreyeusBaseSchemeHandler* h, id<WKURLSchemeTask> task, const std::string& host);
std::vector<SettingsKeywordRow> keyword_rows(const UserConfig& cfg);
void add_user_scripts(WKUserContentController* ucc, BrowserApp::Impl* impl);
void on_commit(HoreyeusBaseMacController* c, WKWebView* wv);
void on_finish(HoreyeusBaseMacController* c, WKWebView* wv);
bool load_failed_hook(HoreyeusBaseMacController* c, WKWebView* wv, NSError* error);
int policy_hook(HoreyeusBaseMacController* c, WKWebView* wv, WKNavigationAction* action);
void note_navigation(WKWebView* wv, const std::string& raw, const std::string& resolved);
void history_cleared(BrowserApp::Impl* impl);
void notes_synced(HoreyeusBaseMacController* c, WKWebView* from);
void blocked_resources(BrowserApp::Impl* impl, WKWebView* from, const std::vector<std::string>& hosts);
void delete_offline_copy(BrowserApp::Impl* impl, const std::string& path);
bool view_shows_error_page(WKWebView* wv);  // for the address-bar "Not secure" badge
}  // namespace p3
#define PORT_MAC_P2_SECTION 1
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION

// ==================== BROWSER APP IMPL ====================
struct BrowserApp::Impl {
    // ==================== STATE ====================
    PrivacyManager& privacy;
    BookmarkManager& bookmarks;
    UserConfig& config;
    ExtensionsManager extensions;
    TorManager tor;
    AccountSession account;
    std::vector<DownloadItemInfo> downloads;
    std::string pending_import_status;  // result text of the last import, shown once on perow://import

    NSWindow* window = nil;
    NSView* top_bar = nil;
    NSLayoutConstraint* bar_h = nil;
    NSLayoutConstraint* toast_h = nil;
    NSLayoutConstraint* cmd_h = nil;
    NSTextField* url_field = nil;
    std::vector<NSButton*> bar_buttons;  // address-bar row buttons, shaped by apply_corner_style()
    NSButton* downloads_btn = nil;       // hidden until a download exists
    NSButton* bookmark_btn = nil;        // star / star.fill for the active page
    NSButton* privacy_btn = nil;         // shield + tracker count
    NSStackView* tab_strip = nil;        // pill tab strip (the NSTabView only holds the pages)
    NSView* strip_line = nil;            // 1pt separator under the tab strip (apply_toolbar_colors)
    NSView* bar_line = nil;              // 1pt separator under the toolbar
    NSView* url_box = nil;               // 36pt pill around the address field (apply_url_box_style)
    NSLayoutConstraint* strip_h = nil;   // height of a horizontal strip (nil for the side strip)
    NSLayoutConstraint* strip_w = nil;   // width of the side strip (nil otherwise)
    NSLayoutConstraint* strip_inline_w = nil;  // widest an inline strip may get; follows the number of tabs
    NSView* root_view = nil;             // window content view
    NSView* pages_view = nil;            // split view holding the pages
    NSView* find_view = nil;             // find field under the pages
    NSView* spacer_l = nil;              // flexible space around a centred address
    NSView* spacer_r = nil;
    std::vector<NSLayoutConstraint*> btn_size;  // height and minimum width of every bar button (density)
    std::vector<float> bar_prio;                // narrow-window priority per bar button (same order as bar_buttons)
    NSArray<NSLayoutConstraint*>* place_constraints = nil;  // tab placement and toolbar order of apply_layout()
    std::vector<NSView*> tab_pills;      // pills in tab order (the strip may also hold the + button)
    std::function<void()> refresh_tabs;  // rebuilds the tab strip (set in init_ui)
    std::function<void()> rebuild_bm_bar;     // rebuilds the bookmarks bar (set in init_ui)
    std::function<void()> refresh_ai_panel;   // reloads the AI drop-down when its colours, language or scale changed
    std::function<void()> close_ai_panel;     // closes the AI drop-down
    NSTextField* cmd_field = nil;
    NSTextField* toast_label = nil;
    NSTabView* tab_view = nil;
    WKWebsiteDataStore* shared_store = nil;
    std::vector<WKWebView*> tabs;
    std::vector<HoreyeusGoUdpTab*> tab_goudp;  // nil, or the goudp:// app shown in that tab
    std::vector<bool> tab_isolated;
    std::vector<bool> tab_tor;
    std::vector<bool> tab_pinned;                      // pinned tabs form a group at the start of the strip (chrome_layout.hpp)
    std::vector<std::string> pending_tor_urls;
    ReadingList reading;                               // perow://reading (Ctrl+Shift+D)
    // Quick find palette (Ctrl+K): the rows now listed. kind 0 tab, 1 action / command, 2 bookmark, 3 history, 4 web search.
    struct PaletteRow {
        int kind = 0;
        std::string label, detail, shortcut, action;
        WKWebView* view = nil;
    };
    std::vector<PaletteRow> palette_rows;
    // Bookmarks bar (Ctrl+Shift+B): a thin row between the toolbar and the pages; AppKit detaches what does not fit.
    NSView* bm_bar = nil;
    NSStackView* bm_stack = nil;
    NSLayoutConstraint* bm_h = nil;
    // Bookmark icons fetched in the background (favicon_fetch.hpp): at most 3 at once, each host tried once per run.
    std::deque<std::string> icon_fetch_queue;
    std::set<std::string> icon_fetch_tried;
    int icon_fetch_running = 0;
    keybinds::Keymap keymap;
    site_modes::Rules site_rules;
    std::string kb_recording;                         // action whose new shortcut is being recorded
    uint64_t next_download_id = 1;
    std::vector<std::pair<uint64_t, WKDownload*>> active_downloads;
    WKWebView* __weak last_web_view = nil;            // last website shown: target of the start page's extension buttons
    NSHashTable<WKWebView*>* reader_views = [NSHashTable weakObjectsHashTable];
    NSHashTable<WKWebView*>* muted_views = [NSHashTable weakObjectsHashTable];
    NSHashTable<WKWebView*>* playing_views = [NSHashTable weakObjectsHashTable];  // a page reported sound playing
    // Website icons of normal tabs, in memory only (isolated, Tor and goudp tabs never fetch one).
    NSMapTable<WKWebView*, NSImage*>* tab_icons = [NSMapTable weakToStrongObjectsMapTable];
    NSMapTable<WKWebView*, NSString*>* tab_icon_hosts = [NSMapTable weakToStrongObjectsMapTable];
    NSView* split_pane = nil;                         // right half of the window in split screen, hidden otherwise
    WKWebView* split_view = nil;                      // the tab shown there
    NSTextField* link_bar = nil;                      // hovered link, bottom left of the page (A31)
    std::function<void(WKWebView*)> wake_view;        // loads a tab that was restored or unloaded (A76/A77)
    NSSearchField* find_field = nil;
    NSLayoutConstraint* find_h = nil;
    bool in_media_fs = false;
    bool vote_in_flight = false;  // one anonymous reskin vote request at a time
    unsigned long long suggest_gen = 0;      // bumped on every address-bar change; an older web answer is dropped
    std::vector<Suggestion> suggest_local;   // local rows of the text now typed (web rows are merged into these)
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);  // async UI guard
    std::unique_ptr<passkeys::mac::MacPasskeyBridge> passkey_bridge;  // PEROW Passkeys
    // Password vault (vault.hpp): the same vault.bin as on Linux (data root of perow). The backend does the
    // AES-GCM through gcm_portable; the vault is destroyed (and so locked) before it. Locked from the start.
    passkeys::mac::MacCryptoBackend vault_crypto{true};
    std::unique_ptr<Vault> vault;
    // The vault exists and the AES-GCM self-test passed on this machine; otherwise the passwords page says unavailable.
    bool vault_available() const { return vault && passkeys::mac::MacCryptoBackend::gcm_self_test_ok(); }
    bool vault_unlocked() const { return vault_available() && vault->unlocked(); }
    // AI companion (ai_bridge.hpp). Secrets use the encrypted-file store; declared last so they are destroyed first.
    passkeys::mac::MacCryptoBackend ai_crypto;  // AES-GCM is not implemented there; the keychain store holds the secrets
    passkeys::MacKeychainSecretStore ai_keychain;
    std::unique_ptr<ai::SecretStore> ai_secrets;
    std::unique_ptr<ai::AiService> ai_service;
    std::unique_ptr<ai::AiBridge> ai_bridge;

    // Hosts of bookmarks that have a cached icon (start page and bookmarks page show them; others show a letter).
    std::set<std::string> bookmark_icon_hosts() const {
        std::set<std::string> out;
        const std::string root = bookmarks.storage_dir();
        for (const auto& b : bookmarks.page_bookmarks()) {
            const std::string host = favicon_cache::host_of(b.url);
            if (!host.empty() && favicon_cache::has(root, host)) out.insert(host);
        }
        return out;
    }

    void init_ai() {
        ai_secrets = std::make_unique<ai::SecretStore>(ai_crypto, &ai_keychain, config.data_root_dir());
        ai_service = std::make_unique<ai::AiService>(*ai_secrets, config.data_root_dir());
        ai::BridgeHost h;
        h.toast = [this](const std::string& t) { show_toast(t); };
        h.open_tab = [this](const std::string& u) { if (create_tab) create_tab(u, false, false); };
        h.open_folder = [](const std::string& path) {
            NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
            if (url) [[NSWorkspace sharedWorkspace] openURL:url];
        };
        h.run_on_ui = [](std::function<void()> fn) {
            auto shared = std::make_shared<std::function<void()>>(std::move(fn));
            dispatch_async(dispatch_get_main_queue(), ^{ (*shared)(); });
        };
        h.save_config = [this]() { config.save(); };
        h.last_page = [this]() -> std::string {
            for (auto it = tabs.rbegin(); it != tabs.rend(); ++it) {  // newest web page the user has open
                NSString* scheme = (*it).URL.scheme;
                if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"])
                    return std::string((*it).URL.absoluteString.UTF8String ?: "");
            }
            return std::string();
        };
        ai_bridge = std::make_unique<ai::AiBridge>(config, account, *ai_service, *ai_secrets, std::move(h));
        ai_service->set_renderer([this](const std::string& url, const std::string& shot, std::string& text, std::string& err) -> bool {
            struct State { std::mutex m; std::condition_variable cv; bool done = false, ok = false; std::string text, err; };
            auto st = std::make_shared<State>();
            const std::string ua = build_user_agent();
            dispatch_async(dispatch_get_main_queue(), ^{
                HoreyeusHiddenLoader* loader = [[HoreyeusHiddenLoader alloc] init];
                loader.done = ^(BOOL ok, NSString* t, NSString* e) {
                    { std::lock_guard<std::mutex> lk(st->m);
                      st->done = true; st->ok = ok;
                      st->text = t ? std::string(t.UTF8String ?: "") : std::string();
                      st->err = e ? std::string(e.UTF8String ?: "") : std::string(); }
                    st->cv.notify_all();
                };
                [loader startWithURL:[NSString stringWithUTF8String:url.c_str()] userAgent:[NSString stringWithUTF8String:ua.c_str()]
                                shot:shot.empty() ? nil : [NSString stringWithUTF8String:shot.c_str()]];
            });
            std::unique_lock<std::mutex> lk(st->m);
            if (!st->cv.wait_for(lk, std::chrono::seconds(35), [&] { return st->done; })) { err = "the page took too long"; return false; }
            text = st->text; err = st->err;
            return st->ok;
        });
    }

    // ==================== PASSWORD VAULT ====================
    // Mirrors the Linux port (browser_ui.cpp: handle_vault_message, fill_password, toggle_password_manager and the
    // totp / export / generate branches). Nothing here logs, titles or toasts a password, a master password, a key or
    // a TOTP secret; the std::string copies are wiped after use (an NSString made for a script cannot be).
    static void wipe_json_secrets(passkeys::Json& j) {
        Vault::wipe(j.string);
        for (auto& i : j.items) wipe_json_secrets(i);
        for (auto& m : j.members) wipe_json_secrets(m.second);
    }

    // Loads the passwords page again in every tab that shows it.
    void reload_passwords_tabs() {
        for (WKWebView* wv : tabs)
            if ([wv.URL.scheme isEqualToString:@"perow"] && [wv.URL.host isEqualToString:@"passwords"]) navigate_in(wv, "perow://passwords/");
    }

    // vault_create: / vault_unlock: / vault_lock: / vault_add: / vault_update: / vault_delete: of perow://passwords.
    // The caller has already checked the bridge token and the source page.
    void handle_vault_message(const std::string& msg) {
        if (!vault_available() || msg.size() > 16 * 1024) return;
        if (!config.password_manager_enabled) {
            show_toast("Password Manager is turned off.");
            return;
        }
        const size_t colon = msg.find(':');
        if (colon == std::string::npos) return;
        const std::string action = msg.substr(0, colon);
        std::vector<std::string> args;
        for (size_t start = colon + 1; args.size() < 4;) {
            const size_t amp = msg.find('&', start);
            args.push_back(page_actions::url_decode(msg.substr(start, amp == std::string::npos ? amp : amp - start)));
            if (amp == std::string::npos) break;
            start = amp + 1;
        }
        args.resize(4);
        std::string err, done;
        if (action == "vault_create") { err = vault->create(args[0]); done = "PASSWORD VAULT CREATED"; }
        else if (action == "vault_unlock") { err = vault->unlock(args[0]); done = "PASSWORDS UNLOCKED"; }
        else if (action == "vault_lock") { vault->lock(); done = "PASSWORDS LOCKED"; }
        else if (action == "vault_add") { err = vault->add(args[0], args[1], args[2]); done = "PASSWORD SAVED"; }
        else if (action == "vault_update") { err = vault->update(args[0], args[1], args[2], args[3]); done = "PASSWORD UPDATED"; }
        else if (action == "vault_delete") { err = vault->remove(args[0]); done = "PASSWORD DELETED"; }
        else { for (auto& a : args) Vault::wipe(a); return; }
        for (auto& a : args) Vault::wipe(a);
        show_toast(err.empty() ? done : err);
        reload_passwords_tabs();
    }

    // pwm_toggle (settings / extensions page): the built-in Password Manager on or off. Off also locks the vault.
    void toggle_password_manager() {
        config.password_manager_enabled = !config.password_manager_enabled;
        config.save();
        if (vault) vault->set_enabled(config.password_manager_enabled);
        show_toast(config.password_manager_enabled ? "PASSWORD MANAGER ON" : "PASSWORD MANAGER OFF");
        for (WKWebView* wv : tabs) {
            if (![wv.URL.scheme isEqualToString:@"perow"]) continue;
            NSString* h = wv.URL.host;
            if ([h isEqualToString:@"passwords"]) navigate_in(wv, "perow://passwords/");
            else if ([h isEqualToString:@"extensions"] || [h isEqualToString:@"settings"]) navigate_in(wv, "perow://extensions/");
        }
    }

    // totp-refresh: / totp-set: / vault-export of perow://passwords (the caller checked token and source page).
    void handle_vault_secret_message(std::string msg, WKWebView* from) {
        if (!vault_available() || !config.password_manager_enabled || !vault->unlocked()) {
            if (msg != "vault-export" && msg.rfind("totp-refresh:", 0) == 0) { Vault::wipe(msg); return; }  // no answer
            show_toast("Unlock the vault first.");
            Vault::wipe(msg);
            return;
        }
        if (msg == "vault-export") { start_vault_export(); return; }
        const bool setting = msg.rfind("totp-set:", 0) == 0;
        if (msg.size() > 2048) { Vault::wipe(msg); return; }
        passkeys::Json j;
        std::string id, secret;
        const bool parsed = passkeys::json_parse(msg.substr(setting ? 9 : 13), j, 4) && j.is_object();
        if (parsed) {
            const passkeys::Json* ji = j.find("id");
            if (ji && ji->is_string()) id = ji->string;
            if (setting) if (const passkeys::Json* js = j.find("secret")) if (js->is_string()) secret = js->string;
        }
        wipe_json_secrets(j);
        Vault::wipe(msg);
        if (id.empty() || id.size() > 128) { Vault::wipe(secret); return; }
        if (!setting) {
            std::string code = vault->totp_now(id, static_cast<int64_t>(std::time(nullptr)));
            const std::string js = code.empty() ? std::string() : build_totp_code_js(id, code, totp_seconds_left(std::time(nullptr)));
            Vault::wipe(code);
            if (!js.empty() && from) [from evaluateJavaScript:[NSString stringWithUTF8String:js.c_str()] completionHandler:nil];
            return;
        }
        if (secret.size() > 1024) { Vault::wipe(secret); return; }
        const bool ok = vault->set_totp(id, secret);
        const bool removing = secret.empty();
        Vault::wipe(secret);
        show_toast(ok ? (removing ? "2FA SECRET REMOVED" : "2FA SECRET SAVED")
                      : "NOT A VALID 2FA SECRET (only 6-digit, 30 s codes are supported)");
        reload_passwords_tabs();
    }

    // "Export anyway" on the passwords page: the plain text CSV goes where the user picks, written owner-only (0600).
    void start_vault_export() {
        std::vector<VaultEntry> all;
        if (!vault->load(all)) { show_toast("The vault could not be read."); return; }
        auto csv = std::make_shared<std::string>(export_vault_csv(all));
        Vault::wipe(all);
        NSSavePanel* panel = [NSSavePanel savePanel];
        panel.message = @"Export passwords (plain text, keep the file safe)";
        panel.nameFieldStringValue = @"perow-passwords.csv";
        panel.canCreateDirectories = YES;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        panel.allowedFileTypes = @[@"csv"];
#pragma clang diagnostic pop
        auto guard = alive;
        __weak NSSavePanel* weakPanel = panel;  // the panel keeps this block: no strong reference back to it
        auto finish = ^(NSModalResponse r) {
            NSSavePanel* chosen = weakPanel;
            std::string picked;
            if (r == NSModalResponseOK && chosen.URL.path) picked = std::string(chosen.URL.path.UTF8String ?: "");
            bool ok = false;
            if (!picked.empty()) ok = platform::write_private_file(picked, *csv);
            Vault::wipe(*csv);
            if (!picked.empty() && guard->load())
                show_toast(ok ? "Passwords exported (plain text, keep the file safe)." : "The passwords could not be exported.");
        };
        if (window) [panel beginSheetModalForWindow:window completionHandler:finish];
        else finish([panel runModal]);
    }

    // ==================== ADDRESS AUTOFILL ====================
    // The page messages (cfg_autofill:, autofill-save:, autofill-delete, password-generate:) are handled in port_mac_part3.inc.
    // "Fill address form": only on request, only on a web page, only with address autofill on and a saved address.
    void fill_address() {
        WKWebView* wv = active_view();
        if (!wv || !config.autofill_enabled || config.autofill_profile.empty()) return;
        const std::string uri = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        if (uri.rfind("https://", 0) != 0 && uri.rfind("http://", 0) != 0) return;
        const size_t index = index_of(wv);
        if (index < tab_goudp.size() && tab_goudp[index] != nil) return;
        auto guard = alive;
        [wv evaluateJavaScript:[NSString stringWithUTF8String:autofill_fill_js(config.autofill_profile).c_str()]
             completionHandler:^(id result, NSError* error) {
                 if (!guard->load()) return;
                 const long n = [result isKindOfClass:[NSNumber class]] ? [(NSNumber*)result longValue] : 0;
                 show_toast(n > 0 ? "Filled " + std::to_string(n) + (n == 1 ? " field" : " fields") + " from your address"
                                  : std::string("No address fields found on this page."));
             }];
    }

    // "Fill password" (Options menu, File menu): https only, vault unlocked, exact host, the tab shown. Runs in a script
    // world of its own: the page sees only the filled fields, never the vault. Never in perow:// or goudp app tabs.
    void fill_password(const std::string& entry_id) {
        if (!config.password_manager_enabled) { show_toast("Password Manager is turned off."); return; }
        WKWebView* wv = active_view();
        if (!wv) return;
        const size_t index = index_of(wv);
        if (index < tab_goudp.size() && tab_goudp[index] != nil) { show_toast("Passwords are only filled on https pages."); return; }
        const std::string uri = wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        if (uri.rfind("https://", 0) != 0) { show_toast("Passwords are only filled on https pages."); return; }
        if (!vault_unlocked()) {
            show_toast("Unlock your passwords first.");
            if (vault_available() && create_tab) create_tab("perow://passwords/", false, false);
            return;
        }
        const std::string host = Vault::normalize_host(uri);
        std::vector<VaultEntry> matches = vault->for_host(host);
        std::string script;
        for (const auto& e : matches) {
            if (entry_id.empty() || e.id == entry_id) {
                script = build_vault_fill_script(host, e.username, e.password);
                break;
            }
        }
        Vault::wipe(matches);
        if (script.empty()) { show_toast("No saved password for " + (host.empty() ? std::string("this site") : host)); return; }
        NSString* js = [NSString stringWithUTF8String:script.c_str()];
        Vault::wipe(script);
        auto guard = alive;
        [wv evaluateJavaScript:js inFrame:nil inContentWorld:[WKContentWorld worldWithName:@"horeyeus_vault"]
             completionHandler:^(id result, NSError* error) {
                 if (!guard->load()) return;
                 NSString* r = [result isKindOfClass:[NSString class]] ? (NSString*)result : nil;
                 show_toast([r isEqualToString:@"ok"] ? "PASSWORD FILLED"
                            : [r isEqualToString:@"nofield"] ? "No password field found on this page."
                                                             : "Password not filled.");
             }];
    }

    // ==================== PART 0 (Linux 2.7.0) ====================
#define HY_P0_SECTION 3
#include "port_mac_part0.inc"
#undef HY_P0_SECTION

    // ==================== CONSTRUCTOR ====================
    Impl(PrivacyManager& p, BookmarkManager& b, UserConfig& c)
        : privacy(p), bookmarks(b), config(c) {
        config.bridge_token=UserConfig::new_bridge_token();
        vault = std::make_unique<Vault>(vault_crypto);
        vault->set_enabled(config.password_manager_enabled);
        // Installer hand-off (reskins picked in the installer): consumed once, then deleted.
        if (reskin::consume_seed_file(config, UserConfig::data_root_dir())) config.save();
        if (ui_i18n::consume_language_seed(config, UserConfig::data_root_dir())) config.save();
        account = load_account_session(UserConfig::data_root_dir());
        shared_store = [WKWebsiteDataStore nonPersistentDataStore];
        extensions.init(config.extensions_dir());
        keymap.load(UserConfig::data_root_dir());
        site_rules.load(UserConfig::data_root_dir());
        reading.init(bookmarks.storage_dir());
        p0_init_stores();  // closed tabs, site prefs, filter list, spell checking (port_mac_part0.inc)
        {   // Bookmark icons of hosts that no longer have a bookmark are removed at start (as on Linux).
            std::set<std::string> keep;
            for (const auto& bm : bookmarks.page_bookmarks()) {
                const std::string h = favicon_cache::host_of(bm.url);
                if (!h.empty()) keep.insert(h);
            }
            favicon_cache::prune(bookmarks.storage_dir(), keep);
        }
        passkey_bridge = std::make_unique<passkeys::mac::MacPasskeyBridge>(
            [this](WKWebView* view) {
                passkeys::mac::MacPasskeyBridge::Sender s;
                auto it = std::find(tabs.begin(), tabs.end(), view);
                if (it == tabs.end()) return s;
                const size_t i = static_cast<size_t>(it - tabs.begin());
                s.known = true;
                s.private_mode = (i < tab_isolated.size() && tab_isolated[i]) || (i < tab_tor.size() && tab_tor[i]) ||
                                 config.tor_whole_browser;
                // Only the visible tab of the main window (app active) may open a passkey sheet.
                s.foreground = (view == active_view()) && window && [window isMainWindow] && [NSApp isActive];
                return s;
            },
            [this]() -> NSWindow* { return window; });
    }

    // ==================== BOOKMARKS BAR (Ctrl+Shift+B) ====================
    // Shows or hides the row under the toolbar (setting, hidden in media fullscreen like the toolbar).
    void apply_bookmarks_bar() {
        const bool show = p2_bookmarks_bar_wanted() && !in_media_fs;  // always / new_tab_only / never
        if (bm_h) bm_h.constant = show ? static_cast<CGFloat>(std::lround(28 * std::clamp(config.ui_scale, 0.75, 2.0))) : 0;
        if (bm_bar) bm_bar.hidden = !show;
        if (show && rebuild_bm_bar) rebuild_bm_bar();
    }
    void toggle_bookmarks_bar() {
        config.bookmarks_bar_enabled = !config.bookmarks_bar_enabled;
        config.save();
        apply_bookmarks_bar();
        show_toast(std::string("BOOKMARKS BAR -> ") + (config.bookmarks_bar_enabled ? "ON" : "OFF"));
        // The switch on an open settings page follows the shortcut.
        for (WKWebView* wv : tabs)
            if ([wv.URL.scheme isEqualToString:@"perow"] && [wv.URL.host isEqualToString:@"settings"]) [wv reload];
    }
    // After a bookmark was added or removed: the star and the bar follow.
    void bookmarks_changed() {
        update_toolbar_state();
        if (rebuild_bm_bar) rebuild_bm_bar();
    }

    // ==================== USER AGENT, FULLSCREEN, CLIPBOARD ====================
    std::string build_user_agent() const {
        return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) " +
               horeyeus::user_agent_product(updater::kHorEyeUsVersion) + " (Theme/" + config.theme_name() + ")";
    }

    void set_media_fullscreen(bool enter) {
        if (!window || in_media_fs == enter) return;
        in_media_fs = enter;
        if (top_bar) [top_bar setHidden:(enter ? YES : NO)];
        if (tab_strip) [tab_strip setHidden:(enter ? YES : NO)];
        if (strip_h) strip_h.constant = enter ? 0 : metrics_now().strip_h;
        if (strip_w) strip_w.constant = enter ? 0 : metrics_now().side_w;
        if (toast_label) [toast_label setHidden:(enter ? YES : NO)];
        if (cmd_field) [cmd_field setHidden:((enter || !config.vim_mode_enabled) ? YES : NO)];
        if (bar_h) bar_h.constant = enter ? 0 : metrics_now().toolbar_h;
        apply_bookmarks_bar();
        if (toast_h) toast_h.constant = enter ? 0 : 18;
        if (cmd_h) cmd_h.constant = (enter || !config.vim_mode_enabled) ? 0 : 26;
        BOOL isWinFs = (([window styleMask] & NSWindowStyleMaskFullScreen) != 0);
        if (isWinFs != (enter ? YES : NO)) {
            [window toggleFullScreen:nil];
        }
    }

    std::string build_boot_flags_js() const {
        return "(function(){try{window.__HOREYEUS_VIM_MODE__=" + std::string(config.vim_mode_enabled ? "true" : "false") + ";"
               "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config.auto_fullscreen_videos ? "true" : "false") + ";"
               "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config.smooth_media_playback ? "true" : "false") + ";"
               "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(config.theme_name()) + ";"
               "window.__HOREYEUS_BROWSER__={product:'HorEYEuS',tier:'Unified',version:'" + std::string(updater::kHorEyeUsVersion) + "',theme:window.__HOREYEUS_THEME__,bridge:true};"
               "window.dispatchEvent(new CustomEvent('horeyeus-theme-change',{detail:{theme:window.__HOREYEUS_THEME__}}));}catch(_){}})();" +
               reskin::build_skin_broadcast_js(config);
    }

    void copy_to_clipboard(const std::string& text) {
        if (text.empty()) return;
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        [pb setString:[NSString stringWithUTF8String:text.c_str()] forType:NSPasteboardTypeString];
    }

    void share_current_url() {
        WKWebView* wv = active_view();
        std::string u = (wv && wv.URL.absoluteString) ? std::string([wv.URL.absoluteString UTF8String]) : "";
        if (u.empty() && url_field) u = std::string([[url_field stringValue] UTF8String]);
        if (!u.empty()) {
            copy_to_clipboard(u);
            show_toast("Link copied: " + u);
        }
    }

    // ==================== THEME AND TOOLBAR STATE ====================
    void sync_theme_to_tabs() {
        NSString* ua = [NSString stringWithUTF8String:build_user_agent().c_str()];
        NSString* njs = [NSString stringWithUTF8String:build_boot_flags_js().c_str()];
        for (WKWebView* wv : web_tabs()) {
            wv.customUserAgent = ua;
            [wv evaluateJavaScript:njs completionHandler:nil];
        }
        apply_toolbar_colors();
    }

    // Toolbar and tab strip follow the active theme palette: one neutral icon colour (fg), the accent only on
    // the active-tab indicator. The window appearance follows the palette so system controls stay readable.
    void apply_toolbar_colors() {
        const ThemePalette p = config.palette();
        if (window) {
            if (@available(macOS 10.14, *))
                window.appearance = [NSAppearance appearanceNamed:(p.is_light ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua)];
            window.backgroundColor = hy_color(p.bar);
        }
        if (top_bar) {
            top_bar.wantsLayer = YES;
            top_bar.layer.backgroundColor = hy_color(p.bar).CGColor;
        }
        if (tab_strip) {
            tab_strip.wantsLayer = YES;
            tab_strip.layer.backgroundColor = hy_color(tab_place() == chrome::Place::Left ? p.panel : p.bar).CGColor;
        }
        if (strip_line) { strip_line.wantsLayer = YES; strip_line.layer.backgroundColor = hy_color(p.border).CGColor; }
        if (bar_line) { bar_line.wantsLayer = YES; bar_line.layer.backgroundColor = hy_color(p.border).CGColor; }
        apply_url_box_style(false);
        NSColor* fg = hy_color(p.fg);
        for (NSButton* b : bar_buttons) b.contentTintColor = fg;
        if (bm_bar) { bm_bar.wantsLayer = YES; bm_bar.layer.backgroundColor = hy_color(p.bar).CGColor; }
        if (refresh_tabs) refresh_tabs();
        if (rebuild_bm_bar) rebuild_bm_bar();   // the bar's text and icons take the new colours
        if (refresh_ai_panel) refresh_ai_panel();
    }

    // Bookmark star, privacy count and downloads button follow the active tab / download list. Main thread only.
    void update_toolbar_state() {
        WKWebView* wv = active_view();
        const std::string u = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
        if (bookmark_btn) {
            const bool on = !u.empty() && bookmarks.find_equivalent(u) != nullptr;
            NSString* desc = on ? @"Remove bookmark" : @"Add bookmark";
            NSImage* img = hy_symbol(on ? @"star.fill" : @"star", desc, 18);
            if (img) bookmark_btn.image = img;
            else bookmark_btn.title = on ? @"\xE2\x98\x85" : @"\xE2\x98\x86";
            bookmark_btn.toolTip = desc;
        }
        if (privacy_btn) {
            const auto& st = privacy.stats();
            const size_t n = st.observed_trackers;
            NSString* label = n ? [NSString stringWithUTF8String:std::to_string(n).c_str()] : @"";
            privacy_btn.attributedTitle = [[NSAttributedString alloc] initWithString:label attributes:@{
                NSFontAttributeName: [NSFont systemFontOfSize:12 weight:NSFontWeightSemibold],
                NSForegroundColorAttributeName: hy_color(config.palette().muted)}];
            privacy_btn.toolTip = [NSString stringWithUTF8String:("Privacy: " + std::to_string(n) + " trackers seen, " +
                                                                   std::to_string(st.cookie_count) + " cookies").c_str()];
        }
        if (downloads_btn) downloads_btn.hidden = downloads.empty();
        p2_sync_bookmarks_bar();  // bookmarks bar mode "new tab only" follows the shown page
    }

    // ==================== TAB ACCESS, TOAST, LAYOUT ====================
    size_t active_index() const {
        if (!tab_view || tabs.empty()) return 0;
        NSTabViewItem* item = [tab_view selectedTabViewItem];
        if (!item) return 0;
        NSInteger idx = [tab_view indexOfTabViewItem:item];
        return (idx >= 0 && static_cast<size_t>(idx) < tabs.size()) ? static_cast<size_t>(idx) : 0;
    }

    WKWebView* active_view() const { return tabs.empty() ? nil : tabs[active_index()]; }

    void show_toast(const std::string& msg) {
        if (!toast_label) return;
        NSString* ns = [NSString stringWithUTF8String:msg.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{ [toast_label setStringValue:ns ?: @""]; p2::toast_action_hide(); });  // a plain toast has no action button
    }

    void apply_popup_setting() {
        for (WKWebView* wv : web_tabs()) wv.configuration.preferences.javaScriptCanOpenWindowsAutomatically = config.allow_popups ? YES : NO;
    }

    void apply_scale() {
        for (WKWebView* wv : tabs) p0_apply_zoom(wv);  // a tab with its own zoom (remembered site, zoom steps) keeps it
        apply_bookmarks_bar();
        if (refresh_ai_panel) refresh_ai_panel();
    }

    // ==================== WINDOW LAYOUT ====================
    // Tab placement, toolbar order, tab look and sizes from the rules all ports share (chrome_layout.hpp).
    chrome::Place tab_place() const { return chrome::place_of(config.beta.get(beta::kTabPosition)); }
    chrome::Metrics metrics_now() const { return chrome::metrics(config.beta.get(beta::kDensity), tab_place()); }
    // Corner size of a tab `h` points tall for its look; a corner setting other than "round" still wins.
    CGFloat tab_radius(const chrome::TabLook& lk, int h) const {
        if (lk.mark == chrome::Mark::ShortLine || config.corner_style != "round")
            return std::min(corners::native_radius(config.corner_style, h, reskin_control_radius(config)), 18);
        if (lk.radius < 0) return h / 2.0;
        return std::min(lk.radius, h / 2);
    }

    // Rebuilds the toolbar row and places the tab strip. Main thread only.
    void apply_layout() {
        NSStackView* bar = (NSStackView*)top_bar;
        NSStackView* strip = tab_strip;
        if (!bar || !strip || !root_view || !pages_view || !find_view || !url_field) return;
        const chrome::Place place = tab_place();
        const chrome::ToolbarPlan plan = chrome::toolbar_plan(config.beta.get(beta::kToolbar), config.beta.get(beta::kTabPosition),
                                                              config.beta.get(beta::kNewTabButton));
        const chrome::Metrics m = metrics_now();
        // bar_buttons: back, forward, reload, home, bookmark, privacy, downloads, new tab, extensions, AI, settings, menu.
        auto view_of = [&](chrome::Item it) -> NSView* {
            using I = chrome::Item;
            const auto& bb = bar_buttons;
            auto at = [&](size_t i) -> NSView* { return i < bb.size() ? bb[i] : nil; };
            switch (it) {
                case I::Back: return at(0);       case I::Forward: return at(1);   case I::Reload: return at(2);
                case I::Home: return at(3);       case I::Bookmark: return at(4);  case I::Privacy: return at(5);
                case I::Downloads: return at(6);  case I::NewTab: return at(7);    case I::Extensions: return at(8);
                case I::Ai: return at(9);         case I::Settings: return at(10); case I::Menu: return at(11);     case I::Address: return url_box ? url_box : url_field;
                case I::InlineTabs: return strip; case I::SpacerLeft: return spacer_l;
                case I::SpacerRight: return spacer_r;
                default: return nil;  // security badge, share, passwords and the command button live elsewhere here
            }
        };
        if (place_constraints) [NSLayoutConstraint deactivateConstraints:place_constraints];
        for (NSView* v in [bar.arrangedSubviews copy]) { [bar removeArrangedSubview:v]; [v removeFromSuperview]; }
        if (strip.superview) [strip removeFromSuperview];
        for (const auto& sl : plan.order) {
            if (plan.is_hidden(sl.item)) continue;
            if (NSView* v = view_of(sl.item)) [bar addArrangedSubview:v];
        }
        for (size_t i = 0; i < bar_buttons.size() && i < bar_prio.size(); ++i)
            if (bar_buttons[i].superview == bar) [bar setVisibilityPriority:bar_prio[i] forView:bar_buttons[i]];
        if (place != chrome::Place::Inline) [root_view addSubview:strip];
        bar_h.constant = m.toolbar_h;
        for (NSLayoutConstraint* c : btn_size) c.constant = m.button;

        const bool vertical = place == chrome::Place::Left;
        strip.orientation = vertical ? NSUserInterfaceLayoutOrientationVertical : NSUserInterfaceLayoutOrientationHorizontal;
        strip.alignment = vertical ? NSLayoutAttributeWidth : NSLayoutAttributeCenterY;
        strip.spacing = m.gap;
        strip.edgeInsets = NSEdgeInsetsMake(vertical ? m.pad : 0, m.pad, vertical ? m.pad : 0, m.pad);

        NSView* root = root_view;
        NSView* pages = pages_view;
        NSMutableArray<NSLayoutConstraint*>* c = [NSMutableArray array];
        strip_h = nil;
        strip_w = nil;
        strip_inline_w = nil;
        if (place == chrome::Place::Top) {
            strip_h = [strip.heightAnchor constraintEqualToConstant:m.strip_h];
            [c addObjectsFromArray:@[[strip.topAnchor constraintEqualToAnchor:root.topAnchor],
                                     [strip.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                     [strip.trailingAnchor constraintEqualToAnchor:root.trailingAnchor], strip_h,
                                     [bar.topAnchor constraintEqualToAnchor:strip.bottomAnchor],
                                     [pages.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                     [pages.bottomAnchor constraintEqualToAnchor:find_view.topAnchor]]];
        } else if (place == chrome::Place::Bottom) {
            strip_h = [strip.heightAnchor constraintEqualToConstant:m.strip_h];
            [c addObjectsFromArray:@[[bar.topAnchor constraintEqualToAnchor:root.topAnchor],
                                     [pages.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                     [pages.bottomAnchor constraintEqualToAnchor:strip.topAnchor],
                                     [strip.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                     [strip.trailingAnchor constraintEqualToAnchor:root.trailingAnchor], strip_h,
                                     [strip.bottomAnchor constraintEqualToAnchor:find_view.topAnchor]]];
        } else if (vertical) {
            strip_w = [strip.widthAnchor constraintEqualToConstant:m.side_w];
            [c addObjectsFromArray:@[[bar.topAnchor constraintEqualToAnchor:root.topAnchor],
                                     [strip.topAnchor constraintEqualToAnchor:bar.bottomAnchor],
                                     [strip.leadingAnchor constraintEqualToAnchor:root.leadingAnchor], strip_w,
                                     [strip.bottomAnchor constraintEqualToAnchor:find_view.topAnchor],
                                     [pages.leadingAnchor constraintEqualToAnchor:strip.trailingAnchor],
                                     [pages.bottomAnchor constraintEqualToAnchor:find_view.topAnchor]]];
        } else {  // inline: the strip is one of the toolbar's items
            strip_inline_w = [strip.widthAnchor constraintLessThanOrEqualToConstant:
                                            chrome::inline_strip_width(tabs.size(), chrome::plus_of(config.beta.get(beta::kNewTabButton)), m)];
            [c addObjectsFromArray:@[[bar.topAnchor constraintEqualToAnchor:root.topAnchor],
                                     [strip.heightAnchor constraintEqualToConstant:m.button], strip_inline_w,
                                     [pages.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                     [pages.bottomAnchor constraintEqualToAnchor:find_view.topAnchor]]];
        }
        if (bm_bar) {  // the bookmarks bar sits between the toolbar and the pages (right of a side strip)
            [c addObjectsFromArray:@[[bm_bar.topAnchor constraintEqualToAnchor:bar.bottomAnchor],
                                     [bm_bar.leadingAnchor constraintEqualToAnchor:(vertical ? strip.trailingAnchor : root.leadingAnchor)],
                                     [bm_bar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor], bm_h,
                                     [pages.topAnchor constraintEqualToAnchor:bm_bar.bottomAnchor]]];
        } else {
            [c addObject:[pages.topAnchor constraintEqualToAnchor:bar.bottomAnchor]];
        }
        if (strip_line) {  // 1pt line on the strip's edge next to the page; none for an inline strip
            NSView* sl = strip_line;
            sl.hidden = place == chrome::Place::Inline;
            if (place == chrome::Place::Top)
                [c addObjectsFromArray:@[[sl.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                         [sl.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
                                         [sl.bottomAnchor constraintEqualToAnchor:strip.bottomAnchor],
                                         [sl.heightAnchor constraintEqualToConstant:1]]];
            else if (place == chrome::Place::Bottom)
                [c addObjectsFromArray:@[[sl.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                         [sl.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
                                         [sl.topAnchor constraintEqualToAnchor:strip.topAnchor],
                                         [sl.heightAnchor constraintEqualToConstant:1]]];
            else if (vertical)
                [c addObjectsFromArray:@[[sl.topAnchor constraintEqualToAnchor:strip.topAnchor],
                                         [sl.bottomAnchor constraintEqualToAnchor:strip.bottomAnchor],
                                         [sl.trailingAnchor constraintEqualToAnchor:strip.trailingAnchor],
                                         [sl.widthAnchor constraintEqualToConstant:1]]];
            else
                [c addObjectsFromArray:@[[sl.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
                                         [sl.topAnchor constraintEqualToAnchor:root.topAnchor],
                                         [sl.widthAnchor constraintEqualToConstant:0], [sl.heightAnchor constraintEqualToConstant:0]]];
        }
        if (plan.centered) {
            [c addObject:[spacer_l.widthAnchor constraintEqualToAnchor:spacer_r.widthAnchor]];
            [c addObject:[(url_box ? url_box : url_field).widthAnchor constraintLessThanOrEqualToConstant:760]];
        }
        place_constraints = [c copy];
        [NSLayoutConstraint activateConstraints:place_constraints];
        apply_corner_style();
        apply_toolbar_colors();  // also rebuilds the strip
    }

    // Address-bar row shape (Themes -> Corners): round buttons and a pill address field unless the user
    // picked square or angled corners. Main thread only.
    void apply_corner_style() {
        const bool round = horeyeus::corners::native_radius(config.corner_style, 28, horeyeus::reskin_control_radius(config)) >= 14;
        for (NSButton* b : bar_buttons) b.bezelStyle = round ? NSBezelStyleCircular : NSBezelStyleSmallSquare;
        if (url_field && ![url_field isKindOfClass:[NSComboBox class]]) {  // a combo box draws its own rounded bezel
            url_field.bezeled = YES;
            url_field.bezelStyle = round ? NSTextFieldRoundedBezel : NSTextFieldSquareBezel;
        }
        apply_url_box_style(false);
    }

    // Address field box: palette bg fill, 1pt border (2pt accent while focused), 36pt pill. Main thread only.
    void apply_url_box_style(bool focused) {
        const ThemePalette p = config.palette();
        if (url_box) {
            url_box.wantsLayer = YES;
            url_box.layer.backgroundColor = hy_color(p.bg).CGColor;
            url_box.layer.borderColor = hy_color(focused ? p.accent : p.border).CGColor;
            url_box.layer.borderWidth = focused ? 2 : 1;
            url_box.layer.cornerRadius = horeyeus::corners::native_radius(config.corner_style, 36, horeyeus::reskin_control_radius(config));
        }
        if (url_field) url_field.textColor = hy_color(p.fg);
    }

    // Every tab but goudp:// apps: browser scripts and extensions never reach an app.
    std::vector<WKWebView*> web_tabs() const {
        std::vector<WKWebView*> out;
        for (size_t i = 0; i < tabs.size(); ++i)
            if (i >= tab_goudp.size() || !tab_goudp[i]) out.push_back(tabs[i]);
        return out;
    }

    // Every data store in use: the shared one plus the private ones of isolated tabs.
    NSSet<WKWebsiteDataStore*>* data_stores() const {
        NSMutableSet<WKWebsiteDataStore*>* out = [NSMutableSet set];
        if (shared_store) [out addObject:shared_store];
        for (WKWebView* wv : web_tabs()) if (wv.configuration.websiteDataStore) [out addObject:wv.configuration.websiteDataStore];
        return out;
    }

    bool active_is_goudp() const {
        const size_t i = active_index();
        return i < tab_goudp.size() && tab_goudp[i] != nil;
    }

    // ==================== RUNNING EXTENSIONS, READER MODE, MUTE ====================
    size_t index_of(WKWebView* wv) const {
        return static_cast<size_t>(std::find(tabs.begin(), tabs.end(), wv) - tabs.begin());  // tabs.size() = not a tab
    }

    std::string active_url() const {
        WKWebView* wv = active_view();
        return wv.URL.absoluteString ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    }

    static bool is_web_view(WKWebView* wv) {
        return [wv.URL.scheme isEqualToString:@"https"] || [wv.URL.scheme isEqualToString:@"http"];
    }

    static void run_js(WKWebView* wv, const std::string& js) {
        NSString* code = [NSString stringWithUTF8String:js.c_str()];
        if (wv && code) [wv evaluateJavaScript:code completionHandler:nil];
    }

    void run_extension_action(const std::string& payload) {
        const port::ExtAction act = port::find_ext_action(payload, extensions.all());
        if (!act.ext) {
            if (!act.error.empty()) show_toast(act.error);
            return;
        }
        WKWebView* target = is_web_view(active_view()) ? active_view() : last_web_view;
        const size_t i = index_of(target);
        if (!target || i >= tabs.size() || !is_web_view(target)) {
            show_toast("Open a website first: " + act.ext->name + " works on web pages");
            return;
        }
        if (i != active_index()) [tab_view selectTabViewItemAtIndex:static_cast<NSInteger>(i)];
        run_js(target, act.script);
        show_toast(act.ext->name + ": " + act.label);
        if (refresh_tabs) refresh_tabs();
    }

    void toggle_reader_mode() {
        WKWebView* wv = active_view();
        if (!is_web_view(wv)) { show_toast("Reader mode works on websites."); return; }
        if (![reader_views containsObject:wv]) {
            // The article reader first; when the page has no article it falls back to the plain CSS reader below.
            const bool allow_fallback = !g_reader_auto;
            g_reader_auto = false;
            auto guard = alive;
            Impl* me = this;
            [wv evaluateJavaScript:[NSString stringWithUTF8String:reader_extract_js("Back to page", {}, false).c_str()] completionHandler:^(id value, NSError* err) {
                if (!guard->load()) return;
                const bool opened = !err && [value isKindOfClass:[NSNumber class]] && [(NSNumber*)value boolValue];
                if (opened) { me->show_toast("READER MODE ON (press Esc or the button to close)"); return; }
                if (!allow_fallback) return;
                [me->reader_views addObject:wv];
                run_js(wv, port::reader_mode_script(me->config.palette(), true));
                me->show_toast("READER MODE ON (click again to restore full layout)");
            }];
            return;
        }
        [reader_views removeObject:wv];
        run_js(wv, port::reader_mode_script(config.palette(), false));
        show_toast("READER MODE OFF");
    }

    // WKWebView has no public mute switch: this sets every player on the page, including ones added later.
    static std::string mute_script(bool on) {
        return std::string("(function(){try{var on=") + (on ? "true" : "false") +
               ";window.__hyMuted=on;var f=function(){document.querySelectorAll('video,audio').forEach(function(m){m.muted=window.__hyMuted;});};f();"
               "if(!window.__hyMuteHook){window.__hyMuteHook=1;document.addEventListener('play',function(e){if(window.__hyMuted&&e.target)e.target.muted=true;},true);}}catch(_){}})();";
    }

    void toggle_mute() { toggle_mute_of(active_view()); }

    void toggle_mute_of(WKWebView* wv) {
        if (!is_web_view(wv)) { show_toast("Open a website first to mute it."); return; }
        const bool on = ![muted_views containsObject:wv];
        if (on) [muted_views addObject:wv];
        else [muted_views removeObject:wv];
        run_js(wv, mute_script(on));
        show_toast(on ? "Tab muted" : "Tab sound on");
        if (refresh_tabs) refresh_tabs();  // the tab's speaker button follows
    }

    // Reports to the browser whether the page plays sound (the tab's speaker button). Main frame only.
    static const char* audio_watch_script() {
        return "(function(){if(window.__hyAudio)return;window.__hyAudio=1;var last=null;"
               "function chk(){var on=false;document.querySelectorAll('video,audio').forEach(function(m){"
               "if(!m.paused&&!m.ended&&!m.muted&&m.volume>0)on=true;});var v=on?'audio:1':'audio:0';"
               "if(v!==last){last=v;try{window.webkit.messageHandlers.horeyeus.postMessage(v);}catch(_){}}}"
               "['play','playing','pause','ended','volumechange','emptied'].forEach(function(e){"
               "document.addEventListener(e,function(){setTimeout(chk,0);},true);});})();";
    }

    // ==================== SPLIT SCREEN ====================
    // The second tab's page moves into the right pane; its own slot in the tab view holds an empty view meanwhile.
    void close_split() {
        if (!split_view) return;
        WKWebView* wv = split_view;
        split_view = nil;
        [wv removeFromSuperview];
        const size_t i = index_of(wv);
        if (i < tabs.size()) [tab_view tabViewItemAtIndex:static_cast<NSInteger>(i)].view = wv;
        [split_pane setHidden:YES];
    }

    void toggle_split() {
        if (split_view) { close_split(); show_toast("Split screen off"); return; }
        if (!split_pane) return;
        const size_t left = active_index();
        if (tabs.size() < 2 && create_tab) {
            create_tab("perow://home/", false, false);
            [tab_view selectTabViewItemAtIndex:static_cast<NSInteger>(left)];
        }
        const size_t right = left + 1 < tabs.size() ? left + 1 : left - 1;
        if (tabs.size() < 2 || right >= tabs.size()) return;
        WKWebView* wv = tabs[right];
        if (wake_view) wake_view(wv);  // a restored or unloaded tab loads its page when it is shown here
        [tab_view tabViewItemAtIndex:static_cast<NSInteger>(right)].view = [[NSView alloc] initWithFrame:NSZeroRect];
        [wv removeFromSuperview];
        wv.frame = split_pane.bounds;
        wv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [split_pane addSubview:wv];
        [split_pane setHidden:NO];
        split_view = wv;
        NSSplitView* split = [split_pane.superview isKindOfClass:[NSSplitView class]] ? (NSSplitView*)split_pane.superview : nil;
        [split adjustSubviews];
        [split setPosition:split.bounds.size.width / 2 ofDividerAtIndex:0];
        show_toast("Split screen on. Click the second tab to leave it.");
        if (refresh_tabs) refresh_tabs();
    }

    // ==================== DOWNLOADS ====================
    DownloadItemInfo* find_download(uint64_t id) {
        for (auto& d : downloads) if (d.id == id) return &d;
        return nullptr;
    }

    DownloadItemInfo* find_download(WKDownload* handle) {
        for (const auto& a : active_downloads) if (a.second == handle) return find_download(a.first);
        return nullptr;
    }

    // WebKit reports progress through NSProgress: read it when the list is drawn.
    void refresh_download_progress() {
        for (const auto& a : active_downloads) {
            DownloadItemInfo* d = find_download(a.first);
            if (!d) continue;
            NSProgress* p = a.second.progress;
            d->progress = std::clamp(p.fractionCompleted, 0.0, 1.0);
            d->bytes = static_cast<uint64_t>(std::max<int64_t>(0, p.completedUnitCount));
            p2::download_live_update(a.first, d->bytes, static_cast<uint64_t>(std::max<int64_t>(0, p.totalUnitCount)), d->progress);
        }
    }

    void downloads_changed() {
        update_toolbar_state();
        for (WKWebView* wv : tabs)
            if ([wv.URL.scheme isEqualToString:@"perow"] && [wv.URL.host isEqualToString:@"downloads"]) [wv reload];
    }

    void cancel_download(const std::string& id) {
        for (const auto& a : active_downloads) {
            if (std::to_string(a.first) != id) continue;
            if (DownloadItemInfo* d = find_download(a.first)) d->status = "canceled";
            [a.second cancel:nil];
            active_downloads.erase(std::remove_if(active_downloads.begin(), active_downloads.end(),
                                                  [&](const auto& x) { return std::to_string(x.first) == id; }), active_downloads.end());
            break;
        }
        downloads_changed();
    }

    // ==================== UPDATE CHECK ====================
    void check_for_updates() {
        show_toast("Checking for PEROW updates...");
        const std::string manifest = config.update_manifest_url;
        auto guard = alive;
        Impl* owner = this;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            const std::string result = port::run_update_check(manifest);
            dispatch_async(dispatch_get_main_queue(), ^{ if (guard->load()) owner->show_toast(result); });
        });
    }

    // ==================== ADDRESSES TYPED BY THE USER ====================
    // A site's saved mode (isolated / Tor / standard) decides how it opens; a site never visited before and without a
    // rule is asked about first. Links, history and bookmarks never ask (same rules as Linux).
    void apply_site_mode(const std::string& mode, const std::string& url) {
        const size_t i = active_index();
        if ((mode == "iso" || mode == "tor") && i < tabs.size() && replace_view) {
            tab_isolated[i] = true;
            tab_tor[i] = port::tor_after_site_mode(tab_tor[i], mode);  // blocked on this port (fail-closed), never opened directly
            replace_view(i, url);
            if (refresh_tabs) refresh_tabs();
        } else {
            navigate(url);
        }
    }

    void navigate_typed_core(const std::string& raw) {  // navigate_typed (port_mac_part2.inc) expands keywords first, then calls this
        const std::string url = normalize_input_url(raw, config);
        const std::string host = is_goudp_url(url) ? std::string() : site_modes::host_of_url(url);
        if (host.empty() || config.tor_whole_browser) { navigate(raw); return; }
        // The project's own site (account, forum, extensions market) shares the account session with the browser. In an
        // isolated or Tor tab that session is not there, so a site rule or the "how to open" question never applies to it.
        const std::string own_host = site_modes::host_of_url(account.api_origin.empty() ? "https://horeyeus.com" : account.api_origin);
        if (!own_host.empty() && site_modes::base_domain(host) == site_modes::base_domain(own_host)) { navigate(raw); return; }
        const std::string mode = site_rules.mode_for(host);
        if (!mode.empty()) { apply_site_mode(mode, url); return; }
        if (!site_rules.ask || port::host_in_history(host, privacy.history())) { navigate(raw); return; }
        NSAlert* ask = [[NSAlert alloc] init];
        ask.messageText = [NSString stringWithUTF8String:("How should " + host + " open?").c_str()] ?: @"How should this site open?";
        ask.informativeText = @"Your choice is saved for this site. Change it any time in Settings, Privacy.";
        [ask addButtonWithTitle:@"Standard"];
        [ask addButtonWithTitle:@"Isolated"];
        [ask addButtonWithTitle:@"Tor"];
        [ask addButtonWithTitle:@"Cancel"];
        ask.showsSuppressionButton = YES;
        ask.suppressionButton.title = @"Do not ask about new sites again";
        auto guard = alive;
        Impl* owner = this;
        [ask beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) {
            if (!guard->load() || r < NSAlertFirstButtonReturn || r > NSAlertThirdButtonReturn) return;
            const std::string picked = r == NSAlertFirstButtonReturn ? "std" : r == NSAlertSecondButtonReturn ? "iso" : "tor";
            if (ask.suppressionButton.state == NSControlStateValueOn) owner->site_rules.ask = false;
            owner->site_rules.set(host, picked);
            owner->site_rules.save(UserConfig::data_root_dir());
            owner->apply_site_mode(picked, url);
        }];
    }

    std::function<void(size_t, const std::string&)> replace_view;  // see replaceViewAt:withUrl:

    // ==================== LOCAL DRIFTLINE SERVER ====================
    // "Run a server on this PC" (Driftline): a bundled chatd, stopped with the browser.
    std::shared_ptr<GoUdpProcess> local_chatd;
    std::string local_chatd_addr;
    uint64_t local_chatd_serial = 0;

    void local_chatd_start() {
        if (local_chatd && !local_chatd_addr.empty()) {
            copy_to_clipboard(local_chatd_addr);
            show_toast("Your server is running: " + local_chatd_addr + " (address copied)");
            if (create_tab) create_tab(local_chatd_addr, false, false);
            return;
        }
        if (local_chatd) return;  // starting
        const std::string chatd = find_go_file(chatd_name()), app = find_go_file("app.wasm");
        if (chatd.empty() || app.empty()) { show_toast("Driftline server: chatd is not installed in the app."); return; }
        std::error_code ec;
        const std::filesystem::path dir = std::filesystem::path(UserConfig::data_root_dir()) / "driftline-local";
        std::filesystem::create_directories(dir, ec);
        const uint64_t serial = ++local_chatd_serial;
        auto live = alive;
        std::string err;
        local_chatd = GoUdpProcess::start_argv(local_chatd_argv(chatd, app, dir.string()),
            [this, serial, live](std::string line, bool eof) {
                auto held = std::make_shared<std::string>(std::move(line));
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (live->load()) local_chatd_line(serial, *held, eof);
                });
            }, err);
        show_toast(local_chatd ? std::string("Starting your Driftline server...") : "Driftline server: " + err);
    }

    void local_chatd_line(uint64_t serial, const std::string& line, bool eof) {
        if (serial != local_chatd_serial || !local_chatd) return;
        if (eof) {
            local_chatd.reset();
            if (local_chatd_addr.empty()) show_toast("Driftline server: it stopped before it was up.");
            local_chatd_addr.clear();
            return;
        }
        if (!local_chatd_addr.empty()) return;
        const std::string url = local_chatd_url(line);
        if (url.empty()) return;
        local_chatd_addr = url;
        copy_to_clipboard(url);
        show_toast("Your server is running: " + url + " (address copied, share it to invite people)");
        if (create_tab) create_tab(url, false, false);
    }

    void local_chatd_stop(bool now) {
        if (local_chatd) local_chatd->stop(now);
        local_chatd.reset();
        local_chatd_addr.clear();
        ++local_chatd_serial;
    }

    // ==================== NAVIGATION ====================
    void navigate(const std::string& raw) { navigate_in(active_view(), raw); }

    // Loads an address in one view: the active one, or the split half whose page asked for it.
    void navigate_in(WKWebView* wv, const std::string& raw) {
        const size_t index = index_of(wv);
        if (!wv || index >= tabs.size()) return;
        std::string u = normalize_input_url(raw, config);
        p3::note_navigation(wv, raw, u);  // port part 3: what was typed, for the HTTP fallback and the search offer
        // A goudp:// app gets a WKWebView of its own; leaving one gets an ordinary view back.
        if ((is_goudp_url(u) || (index < tab_goudp.size() && tab_goudp[index] != nil)) && replace_view) {
            replace_view(index, u);
            return;
        }
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:u.c_str()]];
        if (url) {
            [wv loadRequest:[NSURLRequest requestWithURL:url]];
            if (url_field && wv == active_view()) [url_field setStringValue:[NSString stringWithUTF8String:u.c_str()]];
        }
    }

    std::function<void(const std::string&,bool,bool)> create_tab;

    // ==================== RESKINS ====================
    void reload_reskin_pages() {
        for (WKWebView* wv : tabs) {
            if (![wv.URL.scheme isEqualToString:@"perow"]) continue;
            const std::string host = wv.URL.host ? std::string([wv.URL.host UTF8String]) : "";
            if (host == "home" || host == "settings" || host == "reskins" || host == "extensions" || host == "bookmarks" ||
                host == "downloads" || host == "history" || host == "account" || host == "reading")
                [wv reload];
        }
    }

    // Activates an installed reskin live ("classic" = Original).
    void switch_reskin(const std::string& id) {
        if (!beta::find_preset(id)) return;
        if (!config.beta.is_installed(id) && !beta::dev_enabled()) {
            show_toast("Reskin not installed: " + reskin::display_name(id) + " (choose it in Reskins first)");
            return;
        }
        const std::string code = config.beta.apply_preset(id);
        if (!code.empty() && config.theme_follows_reskin) config.import_shared_theme(code, true);  // keep colours the user picked
        if (id == "classic" && reskin::theme_is_reskin_theme(config)) config.set_theme_by_name("obsidian");
        config.save();
        apply_layout();  // tab placement, toolbar order, sizes and corners of the reskin
        sync_theme_to_tabs();
        reload_reskin_pages();
        show_toast("RESKIN -> " + reskin::display_name(id));
    }

    // "<fav>:<csv>:1" from the reskins page (explicit consent click). Sent off the UI thread.
    void send_reskin_vote(const std::string& payload) {
        const reskin::VoteRequest req = reskin::parse_vote_payload(payload);
        if (!req.ok) { show_toast("Vote not sent: " + req.error); return; }
        if (vote_in_flight) { show_toast("Vote not sent: the previous vote is still being sent"); return; }
        if (config.tor_whole_browser) { show_toast("Vote not sent: Tor mode is on and this build cannot route it through Tor"); return; }
        if (!beta::valid_vote_id(config.beta.vote_id)) config.beta.vote_id = reskin::new_vote_id();
        const std::string json = reskin::build_vote_json(config.beta.vote_id, req.favourite, req.picks, updater::kHorEyeUsVersion);
        if (json.empty()) { show_toast("Vote not sent: invalid vote"); return; }
        const std::string previous = config.beta.voted;
        config.beta.vote_consent = true;
        config.beta.voted = req.voted_text();
        config.save();
        vote_in_flight = true;
        show_toast("Sending anonymous vote...");
        const std::string url = reskin::vote_url();
        auto guard = alive;
        Impl* owner = this;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            std::string err;
            const bool ok = updater::post_json(url, json, err);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!guard || !guard->load()) return;
                owner->vote_in_flight = false;
                if (ok) {
                    owner->show_toast("Vote counted, thank you");
                } else {
                    owner->config.beta.voted = previous;  // nothing was counted; keep the old state
                    owner->config.save();
                    owner->show_toast("Vote not sent: " + err);
                }
                for (WKWebView* wv : owner->tabs) {
                    const std::string host = wv.URL.host ? std::string([wv.URL.host UTF8String]) : "";
                    if ([wv.URL.scheme isEqualToString:@"perow"] && (host == "reskins" || host == "settings")) [wv reload];
                }
            });
        });
    }
    // ==================== VIM-STYLE COMMANDS ====================
    void execute_command(const std::string& raw) {
        std::string cmd = raw;
        while (!cmd.empty() && (cmd.front() == ':' || std::isspace(static_cast<unsigned char>(cmd.front())))) cmd.erase(cmd.begin());
        if (cmd == "q" || cmd == "quit") {
            privacy.shutdown_and_delete_cache();
            [NSApp terminate:nil];
        } else if (cmd == "s") {
            std::vector<std::string> urls;
            for (size_t i = 0; i < tabs.size(); ++i) {  // never private tabs (same as Linux)
                if (config.tor_whole_browser || tab_isolated[i] || tab_tor[i] || tab_goudp[i]) continue;
                if (tabs[i].URL.absoluteString) urls.emplace_back([tabs[i].URL.absoluteString UTF8String]);
            }
            privacy.save_all_browsing_data(urls, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rt") {
            for (WKWebView* wv : web_tabs()) [wv evaluateJavaScript:[NSString stringWithUTF8String:kStripDomTrackersScript] completionHandler:nil];
            // Only the sites on the tracker list lose their stored data.
            NSSet<NSString*>* kinds = [WKWebsiteDataStore allWebsiteDataTypes];
            for (WKWebsiteDataStore* store in data_stores())
                [store fetchDataRecordsOfTypes:kinds completionHandler:^(NSArray<WKWebsiteDataRecord*>* records) {
                    NSMutableArray<WKWebsiteDataRecord*>* bad = [NSMutableArray array];
                    for (WKWebsiteDataRecord* r in records)
                        if (PrivacyManager::is_tracker_domain(r.displayName.UTF8String ?: "")) [bad addObject:r];
                    if (bad.count) [store removeDataOfTypes:kinds forDataRecords:bad completionHandler:^{}];
                }];
            privacy.remove_trackers({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "rc") {
            for (WKWebView* wv : web_tabs()) [wv evaluateJavaScript:[NSString stringWithUTF8String:kClearDocCookiesScript] completionHandler:nil];
            // The page script above cannot see HttpOnly cookies: clear the stores themselves too.
            for (WKWebsiteDataStore* store in data_stores())
                [store removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeCookies] modifiedSince:[NSDate distantPast] completionHandler:^{}];
            privacy.remove_all_cookies({}, [this](const std::string& st) { show_toast(st); });
        } else if (cmd == "isolate" || cmd == "iso") {
            config.isolate_tabs = !config.isolate_tabs;
            config.save();  // the switch is kept for the next start
            show_toast(config.isolate_tabs ? "TAB ISOLATION ON (new tabs get dedicated ephemeral data stores)" : "TAB ISOLATION OFF");
        } else if (cmd == "tor") {
            config.tor_whole_browser = !config.tor_whole_browser;
            config.save();  // the switch is kept for the next start
            if(config.tor_whole_browser)for(WKWebView* view:tabs) {
                [view stopLoading];NSURL* target=view.URL;
                if(target && ![target.scheme isEqualToString:@"perow"]) [view loadRequest:[NSURLRequest requestWithURL:target]];
            }
            show_toast(config.tor_whole_browser ? "TOR BLOCKED (FAIL-CLOSED): this WKWebView build has no verified SOCKS routing" : "TOR MODE OFF");
        } else if (cmd == "js" || cmd == "jsblock") {
            config.js_blocker_enabled = !config.js_blocker_enabled;
            config.save();  // the switch is kept for the next start
            show_toast(config.js_blocker_enabled ? "JS BLOCKER ON (external JS disabled)" : "JS BLOCKER OFF");
            WKWebView* wv = active_view();
            if (wv) [wv reload];
        } else if (cmd.rfind("scale ", 0) == 0) {
            try {
                double v = std::stod(cmd.substr(6));
                if (v > 3.0) v /= 100.0;
                config.set_ui_scale(v);
                config.save();
                apply_scale();
                show_toast("WINDOW SCALE -> " + std::to_string(static_cast<int>(std::round(config.ui_scale * 100.0))) + "%");
            } catch (...) {}
        } else if (cmd == "theme") {
            config.cycle_theme();
            config.save();
            apply_toolbar_colors();
            show_toast("Theme: " + config.theme_name());
            navigate("perow://home/");
        } else if (cmd == "b") {
            WKWebView* wv = active_view();
            if (wv && wv.URL.absoluteString) {
                std::string u([wv.URL.absoluteString UTF8String]);
                std::string t = wv.title ? std::string([wv.title UTF8String]) : u;
                bookmarks.add_or_update_page(u, t);
                show_toast("BOOKMARKED: " + t);
                bookmarks_changed();
            }
        } else if (cmd == "bms") navigate("perow://bookmarks/");
        else if (cmd == "home") navigate(config.homepage);
        else if (cmd == "settings") navigate("perow://settings/");
        else if (cmd == "c") {
            NSSet<NSString*>* kinds = [NSSet setWithObjects:WKWebsiteDataTypeDiskCache, WKWebsiteDataTypeMemoryCache, nil];
            for (WKWebsiteDataStore* store in data_stores())
                [store removeDataOfTypes:kinds modifiedSince:[NSDate distantPast] completionHandler:^{}];
            privacy.purge_cache_now();
            show_toast("CACHE PURGED NOW (all cache also auto-deletes on close).");
        }
        else if (cmd == "tiso" || cmd.rfind("tiso ",0)==0) {if(create_tab)create_tab(cmd.size()>5?normalize_browser_input(cmd.substr(5),config):"perow://home/",true,false);}
        else if (cmd == "tortab" || cmd.rfind("tortab ",0)==0) {if(create_tab)create_tab(cmd.size()>7?normalize_browser_input(cmd.substr(7),config):"perow://home/",true,true);}
        else if (cmd == "cleantrack") {config.strip_tracking_params=!config.strip_tracking_params;config.save();}
        else if (cmd == "popups") {
            config.allow_popups = !config.allow_popups;
            config.save();
            apply_popup_setting();
            show_toast(config.allow_popups ? "Pop-up windows allowed" : "Pop-up windows blocked");
        }
        else if (cmd == "split") toggle_split();
        else if (cmd == "reader") toggle_reader_mode();
        else if (cmd == "mute") toggle_mute();
        else if (cmd == "update") check_for_updates();
        else if (cmd == "fs" || cmd == "fullscreen") { set_media_fullscreen(!in_media_fs); }
        else if (cmd == "autofs") { config.auto_fullscreen_videos = !config.auto_fullscreen_videos; config.save(); sync_theme_to_tabs(); show_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (config.auto_fullscreen_videos ? "ON" : "OFF")); }
        else if (cmd == "smoothmedia" || cmd == "smooth") { config.smooth_media_playback = !config.smooth_media_playback; config.save(); sync_theme_to_tabs(); show_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (config.smooth_media_playback ? "ON" : "OFF")); }
        else if (!cmd.empty()) navigate(cmd);
    }

    // Port part 2 (2.7.0), defined in port_mac_part2.inc section 5
    bool p2_tab_private(size_t i) const;
    void navigate_typed(const std::string& raw_in);  // expands search / bookmark keywords, then navigate_typed_core
    // Tab groups (A55): the model of port_mac_part1.inc, saved next to the session by tab_groups_save (port_mac_part2.inc).
    TabGroups tab_groups_;
    void tab_groups_refresh() { if (refresh_tabs) refresh_tabs(); }

#define PORT_MAC_P2_SECTION 2
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION
};

#define PORT_MAC_P2_SECTION 5
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION

} // namespace horeyeus

// ==================== AI COMPANION: HIDDEN PAGE LOADER IMPLEMENTATION ====================
@implementation HoreyeusHiddenLoader
static NSMutableSet* gHiddenLoaders = nil;  // keeps a running loader alive (WKWebView holds its delegate weakly)
- (void)startWithURL:(NSString*)url userAgent:(NSString*)ua shot:(NSString*)shot {
    self.shotPath = shot.length ? shot : nil;
    if (!gHiddenLoaders) gHiddenLoaders = [NSMutableSet set];
    [gHiddenLoaders addObject:self];
    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];  // no cookies or logins of the user's tabs
    cfg.preferences.javaScriptCanOpenWindowsAutomatically = NO;
    self.view = [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 1280, 800) configuration:cfg];
    self.view.navigationDelegate = self;
    self.view.customUserAgent = ua;
    self.win = [[NSWindow alloc] initWithContentRect:NSMakeRect(-20000, -20000, 1280, 800) styleMask:NSWindowStyleMaskBorderless
                                             backing:NSBackingStoreBuffered defer:NO];
    self.win.releasedWhenClosed = NO;
    self.win.contentView = self.view;  // never ordered front, so it never appears
    NSURL* u = [NSURL URLWithString:url];
    if (!u) { [self finishOk:NO text:nil err:@"bad address"]; return; }
    [self.view loadRequest:[NSURLRequest requestWithURL:u]];
    __weak HoreyeusHiddenLoader* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        [weakSelf finishOk:NO text:nil err:@"the page took too long"];
    });
}
- (void)finishOk:(BOOL)ok text:(NSString*)t err:(NSString*)e {
    if (self.finished) return;
    self.finished = YES;
    self.view.navigationDelegate = nil;
    [self.view stopLoading];
    self.view = nil;
    [self.win close];
    self.win = nil;
    if (self.done) self.done(ok, t, e);
    self.done = nil;
    [gHiddenLoaders removeObject:self];
}
- (void)webView:(WKWebView*)wv decidePolicyForNavigationAction:(WKNavigationAction*)action decisionHandler:(void (^)(WKNavigationActionPolicy))handler {
    NSString* scheme = action.request.URL.scheme.lowercaseString;
    handler(([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)webView:(WKWebView*)wv didFinishNavigation:(WKNavigation*)nav {
    if (self.loaded || self.finished) return;
    self.loaded = YES;
    __weak HoreyeusHiddenLoader* weakSelf = self;
    // Let the page's own scripts build the content before reading it.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        HoreyeusHiddenLoader* me = weakSelf;
        if (!me || me.finished || !me.view) return;
        const std::string finalUrl = std::string(me.view.URL.absoluteString.UTF8String ?: "");
        if (!horeyeus::ai::is_public_http_url(finalUrl, false)) { [me finishOk:NO text:nil err:@"the page redirected to a blocked address"]; return; }
        [me.view evaluateJavaScript:@"(function(){try{return document.body?document.body.innerText:'';}catch(_){return '';}})()"
                  completionHandler:^(id result, NSError* error) {
            NSString* text = [result isKindOfClass:[NSString class]] ? result : @"";
            if (!me.shotPath) { [me finishOk:YES text:text err:nil]; return; }
            me.pageText = text;
            // Make the view as tall as the page (up to a limit), give it a moment to draw, then take the picture.
            [me.view evaluateJavaScript:@"Math.max(document.documentElement.scrollHeight, document.body?document.body.scrollHeight:0)"
                      completionHandler:^(id h, NSError* e2) {
                const CGFloat height = std::min<CGFloat>(std::max<CGFloat>([h isKindOfClass:[NSNumber class]] ? [h doubleValue] : 800, 800), 12000);
                if (me.finished || !me.view) return;
                [me.win setContentSize:NSMakeSize(1280, height)];
                me.view.frame = NSMakeRect(0, 0, 1280, height);
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.6 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    if (me.finished || !me.view) return;
                    WKSnapshotConfiguration* sc = [[WKSnapshotConfiguration alloc] init];
                    [me.view takeSnapshotWithConfiguration:sc completionHandler:^(NSImage* image, NSError* e3) {
                        BOOL saved = NO;
                        if (image) {
                            NSData* tiff = [image TIFFRepresentation];
                            NSBitmapImageRep* rep = tiff ? [NSBitmapImageRep imageRepWithData:tiff] : nil;
                            NSData* png = rep ? [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] : nil;
                            saved = png && [png writeToFile:me.shotPath atomically:YES];
                        }
                        [me finishOk:saved text:me.pageText err:saved ? nil : @"could not take a picture of the page"];
                    }];
                });
            }];
        }];
    });
}
- (void)webView:(WKWebView*)wv didFailNavigation:(WKNavigation*)nav withError:(NSError*)error {
    [self finishOk:NO text:nil err:@"the page could not be loaded"];
}
- (void)webView:(WKWebView*)wv didFailProvisionalNavigation:(WKNavigation*)nav withError:(NSError*)error {
    [self finishOk:NO text:nil err:@"the page could not be loaded"];
}
@end

// ==================== PEROW:// SCHEME HANDLER ====================
@interface HoreyeusBaseSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, assign) horeyeus::BrowserApp::Impl* impl;
@property (nonatomic, strong) NSHashTable* waiting;  // market/forum requests still running; a stopped one must not be answered
@end

@implementation HoreyeusBaseSchemeHandler
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    std::string host = urlSchemeTask.request.URL.host ? std::string([urlSchemeTask.request.URL.host UTF8String]) : "home";
    std::string body, mime = "text/html";
    if ([urlSchemeTask.request.URL.path hasPrefix:@"/__api/"]) { [self answerApiTask:urlSchemeTask]; return; }
    if (horeyeus::p3::serve_page(self, urlSchemeTask, host)) return;  // port part 3: cookies, sessions, tools pages, history, downloads, ...
    if (host == "settings" && urlSchemeTask.request.URL.absoluteString) {
        const std::string pick = horeyeus::ui_i18n::lang_from_uri(std::string([urlSchemeTask.request.URL.absoluteString UTF8String]));
        if (!pick.empty() && pick != self.impl->config.ui_language) { self.impl->config.ui_language = pick; self.impl->config.save(); }
        const std::string corner = horeyeus::corners::style_from_uri(std::string([urlSchemeTask.request.URL.absoluteString UTF8String]));
        if (!corner.empty() && corner != self.impl->config.corner_style) {
            self.impl->config.corner_style = corner; self.impl->config.save();
            horeyeus::BrowserApp::Impl* impl = self.impl;
            dispatch_async(dispatch_get_main_queue(), ^{ impl->apply_corner_style(); });
        }
    }
    if (host == "logo") { body = horeyeus::load_logo_svg(); mime = "image/svg+xml"; }
    else if (host == "creator") { body = horeyeus::build_creator_arch_svg(self.impl->config.palette().fg); mime = "image/svg+xml"; }
    else if (host == "favicon") {
        // perow://favicon/?host=<host>: the cached icon of a bookmarked site, for built-in pages only. Anything that
        // is not a plain host name, or has no icon, is an error, so the page's <img onerror> shows the letter.
        NSString* from = webView.URL.absoluteString ?: @"";
        const std::string full = urlSchemeTask.request.URL.absoluteString ? std::string(urlSchemeTask.request.URL.absoluteString.UTF8String ?: "") : "";
        std::string want;
        const size_t qpos = full.find("?host=");
        if (qpos != std::string::npos) { want = full.substr(qpos + 6); want = want.substr(0, want.find_first_of("&#")); }
        std::string png;
        if (![from hasPrefix:@"perow://"] || !horeyeus::favicon_cache::valid_host(want) ||
            !horeyeus::favicon_cache::read(self.impl->bookmarks.storage_dir(), want, png)) {
            [urlSchemeTask didFailWithError:[NSError errorWithDomain:@"horeyeus-favicon" code:404 userInfo:nil]];
            return;
        }
        body = png; mime = "image/png";
    }
    else if (host == "reading") { body = horeyeus::build_reading_page_html(self.impl->reading, self.impl->config); }
    else if (host == "bookmarks") { const std::set<std::string> icon_hosts = self.impl->bookmark_icon_hosts(); body = horeyeus::build_bookmarks_page_html(self.impl->bookmarks, self.impl->config, &icon_hosts); }
    else if (host == "market") { body = horeyeus::build_market_page_html(self.impl->config); }
    else if (host == "forum") { body = horeyeus::build_forum_page_html(self.impl->config, self.impl->account); }
    // downloads, history, onboarding, reskins, clear-data, recently-closed, source: served above by horeyeus::p3::serve_page
    else if (host == "import") {
        // The result of the last import is shown once, then forgotten.
        const std::string import_status = std::move(self.impl->pending_import_status);
        self.impl->pending_import_status.clear();
        body = horeyeus::build_import_page_html(horeyeus::data_import::detect_profiles(), self.impl->config, /*vault_available=*/self.impl->vault_available(), /*vault_unlocked=*/self.impl->vault_unlocked(), import_status);
    }
    else if (host == "account") { body = horeyeus::build_account_page_html(self.impl->account, self.impl->config); }
    else if(host=="tor-blocked") {body=horeyeus::build_tor_blocked_page_html(self.impl->config);}
    else if (host == "notes") { horeyeus::ai::notes_page_opened(); body = horeyeus::build_notes_page_html(self.impl->config); }
    else if (host == "passwords") {
        if (!self.impl->vault_available()) {
            // The AES-GCM self-test failed on this machine: nothing is ever stored.
            body = horeyeus::build_unavailable_page_html(self.impl->config, "Passwords", "The password vault could not start on this Mac: its encryption self-test failed, so nothing is stored here.");
        } else {
            std::vector<horeyeus::VaultEntry> entries;
            std::string err;
            const bool unlocked = self.impl->vault->unlocked();
            if (unlocked && !self.impl->vault->load(entries)) err = "Could not read the vault file.";
            horeyeus::PasswordHealth health;  // reused / weak flags by entry id only, computed here
            if (unlocked && err.empty()) {
                const horeyeus::VaultHealth vh = horeyeus::vault_health(entries);
                health.reused = vh.reused_ids;
                health.weak = vh.weak_ids;
            }
            body = horeyeus::build_passwords_page_html(self.impl->vault->exists(), unlocked, entries, self.impl->config, err,
                                                       (unlocked && err.empty()) ? &health : nullptr, self.impl->config.autofill_profile);
            horeyeus::Vault::wipe(entries);
        }
    }
    else if (host == "ai") {
        const std::string ai_uri = urlSchemeTask.request.URL.absoluteString ? std::string(urlSchemeTask.request.URL.absoluteString.UTF8String ?: "") : "";
        body = horeyeus::build_ai_page_html(self.impl->config, horeyeus::ai_panel::wants_panel_layout(ai_uri));
    }
    else if (host == "passkeys") {
        std::string err;
        std::vector<horeyeus::passkeys::PasskeyEntry> entries;
        if (self.impl->passkey_bridge) entries = self.impl->passkey_bridge->list(&err);
        body = horeyeus::build_passkeys_page_html(entries, self.impl->config, err);
    }
    else if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        std::string full = urlSchemeTask.request.URL.absoluteString ? std::string([urlSchemeTask.request.URL.absoluteString UTF8String]) : "";
        {
            // ?tab=<id>: any settings section or old tab id (build_settings_page_html maps it to its section).
            static const char* const kTabs[] = {"general", "appearance", "privacy", "browsing", "account", "extensions", "shortcuts",
                                                "advanced", "themes", "reskins", "corners", "site-modes", "security", "tabs", "beta"};
            const size_t at = full.find("tab=");
            if (at != std::string::npos) {
                size_t end = at + 4;
                while (end < full.size() && (std::isalnum(static_cast<unsigned char>(full[end])) || full[end] == '-')) ++end;
                const std::string want = full.substr(at + 4, end - (at + 4));
                for (const char* t : kTabs) if (want == t) { tab = want; break; }
            }
        }
        const std::vector<horeyeus::SettingsKeywordRow> kw_rows = horeyeus::p3::keyword_rows(self.impl->config);  // port part 3
        body = horeyeus::build_settings_page_html(self.impl->config, self.impl->extensions, tab, &self.impl->privacy, self.impl->account,
                                                  /*builtin_passwords=*/false, kw_rows.empty() ? nullptr : &kw_rows);
    }
    else if (host == "home" || host.empty()) {
        const horeyeus::EngagementStats eng_stats = horeyeus::engagement_open_home(self.impl->config);
        const std::set<std::string> icon_hosts = self.impl->bookmark_icon_hosts();
        // The import card lists the other browsers found on this Mac, unless the user hid it.
        const std::vector<std::string> import_names = self.impl->config.is_home_card_hidden("import")
            ? std::vector<std::string>() : horeyeus::ui_data::import_browser_names(horeyeus::data_import::detect_profiles());
        body = horeyeus::build_home_page_html(self.impl->bookmarks, self.impl->config, &self.impl->privacy, self.impl->account, &self.impl->extensions.all(), &eng_stats, &icon_hosts,
                                              import_names.empty() ? nullptr : &import_names);
    }
    else {  // no such built-in page: say so (with artwork) instead of showing the start page
        body = horeyeus::build_load_error_page_html(self.impl->config, std::string(urlSchemeTask.request.URL.absoluteString.UTF8String ?: ""),
                                                    "not known: there is no such PEROW page");
    }
    if (mime == "text/html")
        body = horeyeus::finish_builtin_page(body, self.impl->config, host == "settings" || host == "extensions");
    NSData* data = [NSData dataWithBytes:body.data() length:body.size()];
    NSURLResponse* resp = [[NSURLResponse alloc] initWithURL:urlSchemeTask.request.URL
                                                    MIMEType:[NSString stringWithUTF8String:mime.c_str()]
                                       expectedContentLength:static_cast<NSInteger>(data.length)
                                            textEncodingName:@"utf-8"];
    [urlSchemeTask didReceiveResponse:resp];
    [urlSchemeTask didReceiveData:data];
    [urlSchemeTask didFinish];
}
- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask { [self.waiting removeObject:urlSchemeTask]; }

// Market and forum data: the browser makes the request natively, off the main thread (port_common.hpp).
- (void)answerApiTask:(id<WKURLSchemeTask>)task {
    auto* impl = self.impl;
    if (!self.waiting) self.waiting = [NSHashTable hashTableWithOptions:NSPointerFunctionsStrongMemory | NSPointerFunctionsObjectPointerPersonality];
    [self.waiting addObject:task];
    const horeyeus::port::ApiCall call = horeyeus::port::parse_api_call(std::string(task.request.URL.absoluteString.UTF8String ?: ""), impl->config.bridge_token);
    const std::string origin = impl->account.api_origin, token = impl->account.token, theme = impl->config.theme_name();
    const std::string root = horeyeus::UserConfig::data_root_dir();
    const bool tor = impl->config.tor_whole_browser;  // no verified Tor route on this port: refuse instead of going direct
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const std::string json = tor ? horeyeus::community::error_json("Tor mode is on and this build cannot route it through Tor.")
                                     : horeyeus::port::run_api_call(call, origin, token, theme, "", root);
        NSData* data = [NSData dataWithBytes:json.data() length:json.size()];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (![self.waiting containsObject:task]) return;
            [self.waiting removeObject:task];
            NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1"
                                                                headerFields:@{@"Content-Type": @"application/json; charset=utf-8"}];
            [task didReceiveResponse:resp];
            [task didReceiveData:data];
            [task didFinish];
        });
    });
}
@end

// ==================== PASSKEY MESSAGE HANDLER ====================
// Unprivileged "horeyeusPasskey" handler (never the privileged "horeyeus" bridge or its @internal token).
@interface HoreyeusPasskeyHandler : NSObject <WKScriptMessageHandler, WKScriptMessageHandlerWithReply>
@property (nonatomic, assign) horeyeus::BrowserApp::Impl* impl;
@end

@implementation HoreyeusPasskeyHandler
// Pre-macOS 11 path: results come back through evaluateJavaScript.
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if (self.impl && self.impl->passkey_bridge) self.impl->passkey_bridge->on_message(message, nil);
}
// macOS 11+: the reply resolves the page's postMessage() promise; it is always called exactly once.
- (void)userContentController:(WKUserContentController*)ucc
      didReceiveScriptMessage:(WKScriptMessage*)message
                 replyHandler:(void (^)(id reply, NSString* errorMessage))replyHandler {
    if (self.impl && self.impl->passkey_bridge) {
        self.impl->passkey_bridge->on_message(message, replyHandler);
    } else {
        replyHandler(@"{\"ok\":false,\"name\":\"NotAllowedError\",\"message\":\"PEROW Passkeys is unavailable.\"}", nil);
    }
}
@end

// ==================== GOUDP APP TAB ====================
@implementation HoreyeusGoUdpTab {
    std::string url_;  // the goudp:// address without "#dm=..."
    std::string dm_;   // chat name from "#dm=", opened by the app once signed in
    std::string dataDir_;
    std::shared_ptr<horeyeus::GoUdpProcess> proc_;
    uint64_t serial_;  // matches helper lines to the session that sent them
    BOOL failed_;
}

- (instancetype)initWithUrl:(const std::string&)url dataDir:(const std::string&)dir {
    if ((self = [super init])) {
        url_ = horeyeus::goudp_base(url);
        dm_ = horeyeus::goudp_dm(url);
        dataDir_ = dir;
        serial_ = 1;
    }
    return self;
}

// EOF lets the helper store what is queued; it is killed after 3 s.
- (void)stop {
    ++serial_;
    if (proc_) { proc_->stop(false); proc_.reset(); }
}

- (BOOL)showsApp {
    WKWebView* wv = self.webView;
    return wv && wv.URL && horeyeus::goudp_base(std::string(wv.URL.absoluteString.UTF8String ?: "")) == url_;
}

- (void)feed:(const std::string&)kind value:(const std::string&)value {
    if (![self showsApp]) return;
    WKWebView* wv = self.webView;
    if (@available(macOS 11.0, *)) {
        NSString* k = [NSString stringWithUTF8String:kind.c_str()];
        NSString* v = [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding] ?: @"";
        [wv callAsyncJavaScript:@"if(window.horeyeusUDPFeed)window.horeyeusUDPFeed(k,v);"
                      arguments:@{@"k": k, @"v": v}
                        inFrame:nil
                 inContentWorld:WKContentWorld.pageWorld
              completionHandler:nil];
    } else {
        const std::string js = "window.horeyeusUDPFeed&&window.horeyeusUDPFeed('" + kind + "','" +
                               horeyeus::go_udp_js_escape(value) + "')";
        [wv evaluateJavaScript:[NSString stringWithUTF8String:js.c_str()] completionHandler:nil];
    }
}

- (void)helperLine:(const std::string&)line eof:(BOOL)eof serial:(uint64_t)serial {
    if (serial != serial_ || !proc_) return;
    if (eof) {
        proc_.reset();
        if (!failed_) [self feed:"ERR" value:"The goudp helper stopped."];
        return;
    }
    const auto parsed = horeyeus::go_udp_filter_line(line);
    if (!parsed) return;
    failed_ = failed_ || parsed->fatal;
    [self feed:parsed->kind value:parsed->value];
}

- (void)startHelper {
    if (proc_ || self.blocked) return;
    const std::string helper = horeyeus::find_go_file(horeyeus::go_udp_helper_name());
    if (helper.empty()) { [self feed:"ERR" value:"horeyeus-udp is not installed next to the browser."]; return; }
    std::error_code ec;
    const std::filesystem::path state = std::filesystem::path(dataDir_) / "udp";
    std::filesystem::create_directories(state, ec);
    __weak HoreyeusGoUdpTab* weakSelf = self;
    const uint64_t serial = serial_;
    failed_ = NO;
    std::string err;
    proc_ = horeyeus::GoUdpProcess::start(helper, url_, state.string(),
        [weakSelf, serial](std::string line, bool eof) {
            auto held = std::make_shared<std::string>(std::move(line));
            dispatch_async(dispatch_get_main_queue(), ^{
                HoreyeusGoUdpTab* strongSelf = weakSelf;
                if (strongSelf) [strongSelf helperLine:*held eof:eof serial:serial];
            });
        }, err);
    if (!proc_) [self feed:"ERR" value:err];
    else if (!dm_.empty()) [self feed:"OPEN" value:dm_];  // before the helper's first line arrives
}

// "ready", "send <b64>", "save <b64>" from the shell; nothing else reaches the helper.
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if (message.webView != self.webView || !message.frameInfo.mainFrame || ![self showsApp]) return;
    if (![message.body isKindOfClass:[NSString class]]) return;
    NSString* body = (NSString*)message.body;
    if (body.length > 2 * 1024 * 1024) return;
    const std::string line = horeyeus::go_udp_command_for(std::string(body.UTF8String ?: ""), proc_ ? proc_->queued() : 0);
    if (line.empty()) return;
    if (line == "READY") [self startHelper];
    else if (proc_) proc_->write_line(line);
}

// The shell for the one address of this tab; every other request fails.
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
    NSURL* asked = task.request.URL;
    if (webView != self.webView || !asked || horeyeus::goudp_base(std::string(asked.absoluteString.UTF8String ?: "")) != url_) {
        [task didFailWithError:[NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorResourceUnavailable userInfo:nil]];
        return;
    }
    const std::string html = self.blocked ? horeyeus::go_udp_blocked_html() : horeyeus::go_udp_shell_html();
    NSData* data = [NSData dataWithBytes:html.data() length:html.size()];
    NSURLResponse* response = [[NSURLResponse alloc] initWithURL:asked MIMEType:@"text/html"
                                           expectedContentLength:static_cast<NSInteger>(data.length)
                                                textEncodingName:@"utf-8"];
    [task didReceiveResponse:response];
    [task didReceiveData:data];
    [task didFinish];
}

- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {}

// The app may not navigate: only its own address loads, once. The browser replaces the view to move on.
- (void)webView:(WKWebView*)webView decidePolicyForNavigationAction:(WKNavigationAction*)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    const std::string to = action.request.URL.absoluteString.UTF8String ?: "";
    if (!self.loaded && action.targetFrame.isMainFrame && horeyeus::goudp_base(to) == url_) {
        self.loaded = YES;
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }
    decisionHandler(WKNavigationActionPolicyCancel);
}
@end

// ==================== TAB STRIP VIEWS ====================
// A tab on its way to another window travels as this pasteboard type: "url\ntitle" (tab_drag.hpp), nothing else.
static NSPasteboardType const kHoreyeusTabPasteboardType = @"org.horeyeus.base.tab";

// Bookmark icons: any image WebKit/AppKit can decode becomes a PNG of at most 128 px (favicon_cache.hpp keeps only those).
static bool hy_icon_data_to_png(NSData* data, const std::string& out_path) {
    if (data.length == 0) return false;
    NSImage* img = [[NSImage alloc] initWithData:data];
    if (!img) return false;
    NSInteger w = 0, h = 0;
    for (NSImageRep* r in img.representations) {  // an .ico holds several sizes: take the largest
        if (r.pixelsWide * r.pixelsHigh > w * h) { w = r.pixelsWide; h = r.pixelsHigh; }
    }
    if (w <= 0 || h <= 0) { w = static_cast<NSInteger>(img.size.width); h = static_cast<NSInteger>(img.size.height); }
    if (w <= 0 || h <= 0) return false;
    const double k = std::max(w, h) > 128 ? 128.0 / static_cast<double>(std::max(w, h)) : 1.0;
    const NSInteger nw = std::max<NSInteger>(1, std::lround(w * k)), nh = std::max<NSInteger>(1, std::lround(h * k));
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:nw pixelsHigh:nh bitsPerSample:8
                                                               samplesPerPixel:4 hasAlpha:YES isPlanar:NO
                                                                colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    if (!rep) return false;
    NSGraphicsContext* ctx = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    if (!ctx) return false;
    [NSGraphicsContext saveGraphicsState];
    [NSGraphicsContext setCurrentContext:ctx];
    ctx.imageInterpolation = NSImageInterpolationHigh;
    [img drawInRect:NSMakeRect(0, 0, nw, nh) fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1.0];
    [NSGraphicsContext restoreGraphicsState];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSString* path = [NSString stringWithUTF8String:out_path.c_str()];
    return png && path && [png writeToFile:path atomically:YES];
}

@interface HoreyeusBaseMacController : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate,
                                           WKDownloadDelegate, NSTabViewDelegate, NSComboBoxDelegate, NSDraggingSource,
                                           NSTableViewDataSource, NSTableViewDelegate, NSPopoverDelegate, NSWindowDelegate>
@property (nonatomic, assign) horeyeus::BrowserApp::Impl* impl;
@property (nonatomic, strong) HoreyeusBaseSchemeHandler* schemeHandler;
@property (nonatomic, strong) HoreyeusPasskeyHandler* passkeyHandler;
// Tab drag (see -trackTabPress:event:): the web view of the tab being carried by a drag session, and whether
// that session ended on this window's own strip (then the tab was only reordered).
@property (nonatomic, strong) WKWebView* dragView;
@property (nonatomic, assign) BOOL dragDroppedHere;
// New-tab animation: the tab created last and when (rebuildTabStrip grows its pill in over 180ms; a rebuild
// during that time continues the motion from where it is). Not set for the first tab or under reduced motion.
@property (nonatomic, weak) WKWebView* animateInView;
@property (nonatomic, assign) NSTimeInterval animateInStart;
@property (nonatomic, strong) id keyMonitor;
@property (nonatomic, strong) NSString* pendingTap;  // single modifier pressed on its own ("shift_r"), runs on release
// Links other apps asked this browser to open (default browser): held until the first window has its tab.
@property (nonatomic, strong) NSMutableArray<NSString*>* pendingOpenUrls;
// AI drop-down under the toolbar's AI button (ai_panel.hpp): one web view for the whole session, shown in a popover.
@property (nonatomic, strong) NSPopover* aiPopover;
@property (nonatomic, strong) WKWebView* aiPanelView;
@property (nonatomic, assign) NSUInteger aiPanelKey;          // hash of the page the panel shows (colours, language)
@property (nonatomic, assign) NSTimeInterval aiPanelClosedAt;  // a click on the AI button that closed the popover must not reopen it
// Quick find palette (command_palette.hpp): a sheet with a search field and a list.
@property (nonatomic, strong) NSPanel* palettePanel;
@property (nonatomic, strong) NSTextField* paletteField;
@property (nonatomic, strong) NSTableView* paletteTable;
@property (nonatomic, strong) NSTextField* paletteHint;
- (void)trackTabPress:(NSButton*)button event:(NSEvent*)down;
- (BOOL)acceptTabDrop:(id<NSDraggingInfo>)info;
- (void)closeTabAtIndex:(NSInteger)idx;
- (void)showTabMenuAtIndex:(NSInteger)idx event:(NSEvent*)event;
- (void)rebuildBookmarksBar;
- (void)refreshAiPanelIfStale;
- (void)closeAiPanel;
- (void)fetchMissingBookmarkIcons;
- (void)setPinned:(BOOL)pin atIndex:(NSInteger)idx announce:(BOOL)announce;
- (void)togglePinAtIndex:(NSInteger)idx;
- (void)fitTabs;
- (void)openExternalUrls:(NSArray<NSURL*>*)urls;
- (void)flushPendingOpenUrls;
@end

// Part 1 of the 2.7.0 port (src/port_mac_part1.inc, included after this class's @implementation).
@interface HoreyeusBaseMacController (Part1)
// Methods of the controller that the part 1 code calls (defined in the main @implementation).
- (WKWebView*)createTabWithUrl:(NSString*)urlStr isolated:(BOOL)iso tor:(BOOL)useTor;
- (WKWebView*)makeWebViewIsolated:(BOOL)iso tor:(BOOL)useTor;
- (void)addTabWithView:(WKWebView*)wv isolated:(BOOL)iso tor:(BOOL)useTor;
- (void)selectTabAtIndex:(NSInteger)idx;
- (void)rebuildTabStrip;
- (void)moveTabFrom:(size_t)from to:(size_t)to animate:(BOOL)animate;
- (void)runAction:(const std::string&)action;
- (void)applyZoomDelta:(double)delta;
- (void)p1MenuPageItems:(NSMenu*)m;
- (void)p1MenuPrivacyItems:(NSMenu*)m;
- (void)p1MenuHelpItems:(NSMenu*)m;
- (void)p1ForgetSiteAtIndex:(NSInteger)idx;
- (void)p1TabMenuExtras:(NSMenu*)m index:(NSInteger)idx;
- (BOOL)p1SelectIfUnloaded:(NSInteger)idx;
- (void)p1TabShown:(WKWebView*)wv;
- (WKWebView*)p1OpenLazy:(NSString*)url;
- (void)p1RecordClosedTab:(size_t)i;
- (void)p1TabRemoved:(WKWebView*)wv;
- (void)p1ReopenClosedTab;
- (BOOL)p1StripMouse:(NSEvent*)event kind:(int)kind;
- (void)p1AttachPlusRightClick:(NSButton*)b;
- (BOOL)p1CanTakeDrop:(id<NSDraggingInfo>)info;
- (BOOL)p1TabDrop:(id<NSDraggingInfo>)info;
- (NSString*)p1TitleForView:(WKWebView*)wv;
- (NSString*)p1TooltipForView:(WKWebView*)wv title:(NSString*)title;
- (void)p1DecorateStrip;
- (void)p1OpenInitialTabs:(const std::string&)initial_url start:(const std::string&)start_url reopen:(std::vector<std::string>*)reopen_out;
- (void)p1MaybeAiOnboarding:(const std::vector<std::string>&)reopen;
- (void)p1SaveSessionAtExit;
- (void)p1StartTimers;
- (void)p1AddLinkBar;
- (void)p1LinkHover:(WKWebView*)wv href:(const std::string&)href;
@end

// Page view of the browser: adds the context-menu entries (A44) and Cmd+wheel zoom (B61). Defined in port_mac_part1.inc.
@interface HoreyeusP1WebView : WKWebView
@property (nonatomic, weak) HoreyeusBaseMacController* controller;
@property (nonatomic, copy) NSString* hoverHref;  // last link under the pointer, as the page reported it
@end

#define PORT_MAC_P2_SECTION 3
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION

// Part 2 of the 2.7.0 port: tab hover card, tab search, address bar keys, downloads, saving pages, extra actions.
@interface HoreyeusBaseMacController (Part2)
- (BOOL)p2RunAction:(const std::string&)action;
- (NSInteger)p2OpenTab:(NSString*)url select:(BOOL)select;
- (void)p2ToggleTabSearch;
- (BOOL)p2TabSearchRefill;
- (void)p2HoverArm:(NSButton*)tabButton;
- (void)p2HoverHide;
- (void)p2HoverShow;
- (BOOL)p2HandleUrlKey:(NSEvent*)event;
- (void)p2ApplyZoomDelta:(double)delta;
- (void)p2DecideDestination:(WKDownload*)download name:(NSString*)name completion:(void (^)(NSURL*))completion;
- (void)p2DownloadFinished:(const std::string&)dest name:(const std::string&)name downloadId:(uint64_t)did;
- (void)p2SaveOffline;
@end

// Title area of a tab pill: a press selects the tab and may turn into a drag (reorder / pull out).
@interface HoreyeusTabButton : NSButton
@end

@implementation HoreyeusTabButton
- (void)mouseDown:(NSEvent*)event {
    id t = self.target;
    if ([t isKindOfClass:[HoreyeusBaseMacController class]]) [(HoreyeusBaseMacController*)t trackTabPress:self event:event];
    else [super mouseDown:event];
}
// A middle click closes the tab, as on Linux.
- (void)otherMouseUp:(NSEvent*)event {
    id t = self.target;
    if (event.buttonNumber == 2 && [t isKindOfClass:[HoreyeusBaseMacController class]]) {
        [(HoreyeusBaseMacController*)t closeTabAtIndex:self.tag];  // ignores a pinned tab
        return;
    }
    [super otherMouseUp:event];
}
// Right click: the tab menu (pin, reload, duplicate, copy link, close ...).
- (void)rightMouseDown:(NSEvent*)event {
    id t = self.target;
    if ([t isKindOfClass:[HoreyeusBaseMacController class]]) [(HoreyeusBaseMacController*)t showTabMenuAtIndex:self.tag event:event];
    else [super rightMouseDown:event];
}
@end

// Address field: reports focus as soon as it is gained (click or Cmd+L), so the box shows its accent
// border before the first keystroke. Blur is still reported by controlTextDidEndEditing:.
@interface HoreyeusUrlCombo : NSComboBox
@property (nonatomic, copy) void (^onFocus)(BOOL focused);
@end

@implementation HoreyeusUrlCombo
- (BOOL)becomeFirstResponder {
    const BOOL ok = [super becomeFirstResponder];
    if (ok && self.onFocus) self.onFocus(YES);
    // Select the whole address on focus (like other browsers), so a click-then-type replaces it. Deferred
    // so it runs after the click's mouse-up, which would otherwise collapse the selection to a caret.
    if (ok) dispatch_async(dispatch_get_main_queue(), ^{
        if (self.currentEditor) [self selectText:nil];  // still focused when the deferred block runs
    });
    return ok;
}
@end

// One tab of the strip. -fitTabs sizes it and decides what it shows (tab_fit in chrome_layout.hpp, as on Linux).
@interface HoreyeusTabPill : NSView
@property (nonatomic, strong) NSLayoutConstraint* widthConstraint;  // horizontal strips only
@property (nonatomic, weak) NSButton* titleButton;
@property (nonatomic, weak) NSButton* closeButton;
@property (nonatomic, weak) NSButton* speakerButton;
@property (nonatomic, assign) BOOL activeTab;
@property (nonatomic, assign) BOOL hasIcon;
@property (nonatomic, assign) BOOL closeOnHover;  // close button shows only while the pointer is over the tab
@property (nonatomic, assign) BOOL hovered;
@property (nonatomic, assign) BOOL pinned;        // pinned tab: icon only, fixed width, no close button
@end

@implementation HoreyeusTabPill
@end

// A tab pill's card: a non-active tab takes the hover colour while the pointer is over it.
@interface HoreyeusTabHoverView : NSView
@property (nonatomic, assign) BOOL activeTab;
@property (nonatomic, strong) NSColor* hoverColor;
@property (nonatomic, strong) NSColor* restColor;
@property (nonatomic, weak) HoreyeusTabPill* pill;
@end

@implementation HoreyeusTabHoverView
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* area in self.trackingAreas) [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                       options:(NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect)
                                                         owner:self
                                                      userInfo:nil]];
}
- (void)mouseEntered:(NSEvent*)event {
    if (!self.activeTab) self.layer.backgroundColor = self.hoverColor.CGColor;
    HoreyeusTabPill* pill = self.pill;
    pill.hovered = YES;
    if (pill.closeOnHover) pill.closeButton.alphaValue = 0.55;
    id owner = pill.titleButton.target;  // the hover card of the tab opens after a short delay (A75)
    if ([owner isKindOfClass:[HoreyeusBaseMacController class]]) [(HoreyeusBaseMacController*)owner p2HoverArm:pill.titleButton];
}
- (void)mouseExited:(NSEvent*)event {
    if (!self.activeTab) self.layer.backgroundColor = (self.restColor ?: [NSColor clearColor]).CGColor;
    HoreyeusTabPill* pill = self.pill;
    pill.hovered = NO;
    if (pill.closeOnHover) pill.closeButton.alphaValue = 0.0;
    id owner = pill.titleButton.target;
    if ([owner isKindOfClass:[HoreyeusBaseMacController class]]) [(HoreyeusBaseMacController*)owner p2HoverHide];
}
@end

// The tab strip is a drop target for tabs dragged from this or another PEROW window.
@interface HoreyeusTabStrip : NSStackView
@property (nonatomic, weak) HoreyeusBaseMacController* controller;
@property (nonatomic, assign) CGFloat fittedWidth;
@end

@implementation HoreyeusTabStrip
// Tabs shrink and grow with the window: a new strip width refits them (after this layout pass).
- (void)layout {
    [super layout];
    const CGFloat w = NSWidth(self.bounds);
    if (std::fabs(w - self.fittedWidth) < 0.5) return;
    self.fittedWidth = w;
    HoreyeusBaseMacController* c = self.controller;
    if (c) dispatch_async(dispatch_get_main_queue(), ^{ [c fitTabs]; });
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    if ([[sender draggingPasteboard] availableTypeFromArray:@[kHoreyeusTabPasteboardType]]) return NSDragOperationMove;
    return [self.controller p1CanTakeDrop:sender] ? NSDragOperationCopy : NSDragOperationNone;  // a link or text (A96)
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
    if ([[sender draggingPasteboard] availableTypeFromArray:@[kHoreyeusTabPasteboardType]]) return NSDragOperationMove;
    return [self.controller p1CanTakeDrop:sender] ? NSDragOperationCopy : NSDragOperationNone;
}
// Empty part of the strip: double click and middle click open a tab, right click lists the recently closed tabs.
- (void)mouseDown:(NSEvent*)event {
    if (![self.controller p1StripMouse:event kind:0]) [super mouseDown:event];
}
- (void)otherMouseUp:(NSEvent*)event {
    if (![self.controller p1StripMouse:event kind:1]) [super otherMouseUp:event];
}
- (void)rightMouseDown:(NSEvent*)event {
    if (![self.controller p1StripMouse:event kind:2]) [super rightMouseDown:event];
}
- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)sender { return YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    HoreyeusBaseMacController* c = self.controller;
    if (c && ![[sender draggingPasteboard] availableTypeFromArray:@[kHoreyeusTabPasteboardType]]) return [c p1TabDrop:sender];
    return c ? [c acceptTabDrop:sender] : NO;
}
@end

@implementation HoreyeusBaseMacController
- (void)webView:(WKWebView*)wv didFailProvisionalNavigation:(WKNavigation*)nav withError:(NSError*)error {
    if (horeyeus::p3::load_failed_hook(self, wv, error)) return;  // port part 3: HTTP fallback, search offer, download hand-off
    horeyeus::debuglog::log("load", "load failed, code " + std::to_string((long)error.code));
    // A page that did not load gets the artwork page with the reason (as on Linux). Cancelled loads (a click that
    // moved on, a policy that turned the load into a download) are not errors.
    if (error.code == NSURLErrorCancelled || (error.code == 102 && [error.domain isEqualToString:@"WebKitErrorDomain"])) return;
    auto* impl = self.impl;
    if (!impl || impl->index_of(wv) >= impl->tabs.size()) return;
    NSString* failing = error.userInfo[NSURLErrorFailingURLStringErrorKey];
    if (![failing isKindOfClass:[NSString class]] || !([failing hasPrefix:@"http://"] || [failing hasPrefix:@"https://"])) return;
    const std::string uri = failing.UTF8String ?: "";
    const std::string msg = error.localizedDescription.length ? std::string(error.localizedDescription.UTF8String ?: "Load failed") : "Load failed";
    const std::string html = horeyeus::build_load_error_page_html(impl->config, uri, msg);
    NSURL* base = [NSURL URLWithString:failing];
    [wv loadHTMLString:[NSString stringWithUTF8String:html.c_str()] baseURL:base];
    impl->show_toast("Page did not load: " + msg);
}

// ==================== CONTROLLER: WEB VIEW CREATION ====================
- (void)adoptWebView:(WKWebView*)wv {
    wv.navigationDelegate = self;
    wv.UIDelegate = self;
    wv.pageZoom = self.impl->config.ui_scale * self.impl->config.default_zoom;
}

- (WKWebView*)makeWebViewIsolated:(BOOL)iso tor:(BOOL)useTor {
    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = (iso || useTor || self.impl->config.isolate_tabs)
        ? [WKWebsiteDataStore nonPersistentDataStore]
        : self.impl->shared_store;
    if (@available(macOS 12.3, *)) {
        cfg.preferences.elementFullscreenEnabled = YES;
    }
    cfg.preferences.javaScriptCanOpenWindowsAutomatically = self.impl->config.allow_popups ? YES : NO;
    [cfg.preferences setValue:@YES forKey:@"developerExtrasEnabled"];  // "Inspect Element" in the page's context menu
    cfg.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    cfg.allowsAirPlayForMediaPlayback = YES;
    [cfg setURLSchemeHandler:self.schemeHandler forURLScheme:@"perow"];
    WKUserContentController* ucc = [[WKUserContentController alloc] init];
    [ucc addScriptMessageHandler:self name:@"horeyeus"];
    WKUserScript* boot = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:horeyeus::kBootUserScript]
                                                injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                             forMainFrameOnly:NO];
    [ucc addUserScript:boot];
    WKUserScript* flags = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:self.impl->build_boot_flags_js().c_str()]
                                                 injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                              forMainFrameOnly:NO];
    [ucc addUserScript:flags];
    WKUserScript* audio = [[WKUserScript alloc] initWithSource:[NSString stringWithUTF8String:horeyeus::BrowserApp::Impl::audio_watch_script()]
                                                 injectionTime:WKUserScriptInjectionTimeAtDocumentEnd
                                              forMainFrameOnly:YES];
    [ucc addUserScript:audio];
#define HY_P0_SECTION 7
#include "port_mac_part0.inc"
#undef HY_P0_SECTION
    // PEROW Passkeys: forced shim (native WebAuthn needs Apple's browser entitlement), top frame only.
    if (self.passkeyHandler && self.impl->passkey_bridge && !self.impl->passkey_bridge->shim_script().empty()) {
        WKUserScript* pk = [[WKUserScript alloc] initWithSource:horeyeus::passkeys::mac::ns_utf8(self.impl->passkey_bridge->shim_script())
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                               forMainFrameOnly:YES];
        [ucc addUserScript:pk];
        NSString* pkName = [NSString stringWithUTF8String:horeyeus::passkeys::kMessageHandlerName];
        if (@available(macOS 11.0, *)) {
            [ucc addScriptMessageHandlerWithReply:self.passkeyHandler contentWorld:[WKContentWorld pageWorld] name:pkName];
        } else {
            [ucc addScriptMessageHandler:self.passkeyHandler name:pkName];
        }
    }
    horeyeus::p3::add_user_scripts(ucc, self.impl);  // port part 3: scroll memory, password offer, filter list
    cfg.userContentController = ucc;

    HoreyeusP1WebView* wv = [[HoreyeusP1WebView alloc] initWithFrame:NSZeroRect configuration:cfg];
    wv.controller = self;
    wv.customUserAgent = [NSString stringWithUTF8String:self.impl->build_user_agent().c_str()];
    [self adoptWebView:wv];
    return wv;
}

// A WKWebView for a goudp:// app: nothing of the browser in it (see HoreyeusGoUdpTab).
- (WKWebView*)makeGoUdpView:(HoreyeusGoUdpTab*)app {
    WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [cfg setURLSchemeHandler:app forURLScheme:@"goudp"];
    WKUserContentController* ucc = [[WKUserContentController alloc] init];
    [ucc addScriptMessageHandler:app name:@"horeyeusgoudp"];
    cfg.userContentController = ucc;
    WKWebView* wv = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:cfg];
    wv.navigationDelegate = app;
    wv.pageZoom = self.impl->config.ui_scale * self.impl->config.default_zoom;
    app.webView = wv;
    return wv;
}

// Puts a new WKWebView into tab i: a goudp:// app view, or an ordinary one when an app tab moves on.
- (void)replaceViewAt:(size_t)i withUrl:(const std::string&)u {
    auto* impl = self.impl;
    if (i >= impl->tabs.size()) return;
    if (impl->split_view == impl->tabs[i]) impl->close_split();
    if (horeyeus::is_goudp_url(u) && !horeyeus::is_valid_goudp_url(u)) return;
    NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:u.c_str()]];
    if (!url) return;
    if (impl->tab_goudp[i]) { [impl->tab_goudp[i] stop]; impl->tab_goudp[i] = nil; }
    WKWebView* old = impl->tabs[i];
    WKWebView* wv = nil;
    if (horeyeus::is_goudp_url(u)) {
        HoreyeusGoUdpTab* app = [[HoreyeusGoUdpTab alloc] initWithUrl:std::string(url.absoluteString.UTF8String ?: "")
                                                              dataDir:horeyeus::UserConfig::data_root_dir()];
        app.blocked = impl->tab_tor[i] || impl->config.tor_whole_browser;
        wv = [self makeGoUdpView:app];
        impl->tab_goudp[i] = app;
    } else {
        wv = [self makeWebViewIsolated:impl->tab_isolated[i] tor:impl->tab_tor[i]];
    }
    if (old && impl->passkey_bridge) impl->passkey_bridge->cancel_for_view(old);
    [old stopLoading];
    NSTabViewItem* item = [impl->tab_view tabViewItemAtIndex:static_cast<NSInteger>(i)];
    item.view = wv;
    impl->tabs[i] = wv;
    [wv loadRequest:[NSURLRequest requestWithURL:url]];
    if (impl->url_field && i == impl->active_index()) [impl->url_field setStringValue:url.absoluteString];
}

// ==================== CONTROLLER: PILL TAB STRIP ====================
// Pill tab strip (the NSTabView itself is NSTabViewTypeNoTabs and only holds the pages)
// One pill per tab: card background + 2pt accent indicator when active, a 6pt status dot for isolated
// (info) and Tor (tor) tabs, a 44pt title hit area and a 44pt close hit area. Rebuilt on every change.
- (NSView*)makeTabPillAt:(size_t)i active:(BOOL)active palette:(const horeyeus::ThemePalette&)p {
    namespace ch = horeyeus::chrome;
    auto* impl = self.impl;
    const ch::Place place = impl->tab_place();
    const bool vertical = place == ch::Place::Left;
    const ch::TabLook lk = ch::tab_look(impl->config.beta.get(horeyeus::beta::kTabStyle));
    const ch::Metrics m = impl->metrics_now();
    // Same rule as Linux: Tor (tab or whole browser) shows the Tor dot, else an isolated tab shows the info dot.
    const bool tor = (i < impl->tab_tor.size() && impl->tab_tor[i]) || impl->config.tor_whole_browser;
    const bool iso = !tor && i < impl->tab_isolated.size() && impl->tab_isolated[i];
    // Inactive tabs get their own fill and a 3:1 outline so they stand out from the strip (tab_colors.hpp, as on Linux).
    const horeyeus::tabcolors::TabColors tc = horeyeus::tabcolors::tab_colors(p, vertical ? p.panel : p.bar);
    std::string text_hex = active ? p.fg : tc.text;
    if (active && lk.fills_accent) text_hex = p.accent_fg;
    if (active && lk.mark == ch::Mark::Brackets) text_hex = tc.accent_text;
    NSColor* fg = horeyeus::hy_color(text_hex);
    const CGFloat tall = place == ch::Place::Inline ? m.button : m.strip_h;

    HoreyeusTabPill* pill = [[HoreyeusTabPill alloc] initWithFrame:NSZeroRect];
    pill.translatesAutoresizingMaskIntoConstraints = NO;
    pill.wantsLayer = YES;  // the drag moves and slides it with a layer transform
    pill.activeTab = active;
    const bool pinned = i < impl->tab_pinned.size() && impl->tab_pinned[i];
    pill.pinned = pinned;
    [pill.heightAnchor constraintEqualToConstant:tall].active = YES;
    if (!vertical) {  // -fitTabs sets the width; just below required so the new-tab animation can override it
        pill.widthConstraint = [pill.widthAnchor constraintEqualToConstant:m.tab_max];
        pill.widthConstraint.priority = 990;
        pill.widthConstraint.active = YES;
    }

    // Visible card inside the hit area. Folder tabs reach the edge next to the toolbar and join it. A hover view:
    // inactive tabs without their own fill light up while the pointer is over them.
    CGFloat top_in = vertical ? 2 : 4, bottom_in = top_in;
    if (lk.mark == ch::Mark::Folder && place == ch::Place::Top) bottom_in = 0;
    if (lk.mark == ch::Mark::Folder && place == ch::Place::Bottom) top_in = 0;
    HoreyeusTabHoverView* card = [[HoreyeusTabHoverView alloc] initWithFrame:NSZeroRect];
    card.hoverColor = horeyeus::hy_color(tc.hover);
    card.pill = pill;
    card.translatesAutoresizingMaskIntoConstraints = NO;
    card.wantsLayer = YES;
    card.layer.cornerRadius = impl->tab_radius(lk, static_cast<int>(tall - top_in - bottom_in));
    NSColor* clear = [NSColor clearColor];
    NSColor* card_bg = clear;
    NSColor* inactive_fill = horeyeus::hy_color(tc.fill);
    switch (lk.mark) {
        case ch::Mark::ShortLine: case ch::Mark::SideBar:
            card_bg = horeyeus::hy_color(active ? tc.active : tc.fill);
            if (!active) {
                card.layer.borderWidth = 1;
                card.layer.borderColor = horeyeus::hy_color(tc.line).CGColor;
            }
            break;
        case ch::Mark::Underline: card_bg = horeyeus::hy_color(active ? tc.active : tc.fill); break;
        case ch::Mark::Fill:
            card_bg = active ? horeyeus::hy_color(p.accent) : inactive_fill;
            card.layer.borderWidth = 1;
            card.layer.borderColor = horeyeus::hy_color(active ? p.accent : tc.line).CGColor;
            break;
        case ch::Mark::Folder:
            card_bg = horeyeus::hy_color(active ? p.bar : p.bg);
            card.layer.borderWidth = 1;
            card.layer.borderColor = horeyeus::hy_color(p.border).CGColor;
            if (place == ch::Place::Top) card.layer.maskedCorners = kCALayerMinXMaxYCorner | kCALayerMaxXMaxYCorner;
            else if (place == ch::Place::Bottom) card.layer.maskedCorners = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner;
            break;
        case ch::Mark::Brackets:
            card_bg = horeyeus::hy_color(active ? tc.active : tc.fill);
            card.layer.borderWidth = 1;
            card.layer.borderColor = horeyeus::hy_color(active ? p.accent : tc.line).CGColor;
            break;
    }
    card.layer.backgroundColor = card_bg.CGColor;
    card.restColor = card_bg;
    // Inactive tabs light up while the pointer is over them; folder tabs keep their look.
    card.activeTab = active || lk.mark == ch::Mark::Folder;
    [pill addSubview:card];
    [NSLayoutConstraint activateConstraints:@[
        [card.leadingAnchor constraintEqualToAnchor:pill.leadingAnchor],
        [card.trailingAnchor constraintEqualToAnchor:pill.trailingAnchor],
        [card.topAnchor constraintEqualToAnchor:pill.topAnchor constant:top_in],
        [card.bottomAnchor constraintEqualToAnchor:pill.bottomAnchor constant:-bottom_in],
    ]];
    if (active && (lk.mark == ch::Mark::ShortLine || lk.mark == ch::Mark::Underline || lk.mark == ch::Mark::SideBar)) {
        NSView* ind = [[NSView alloc] initWithFrame:NSZeroRect];
        ind.translatesAutoresizingMaskIntoConstraints = NO;
        ind.wantsLayer = YES;
        ind.layer.cornerRadius = lk.mark == ch::Mark::ShortLine ? 1 : 0;
        ind.layer.backgroundColor = horeyeus::hy_color(p.accent).CGColor;
        [pill addSubview:ind];
        const bool side = lk.mark == ch::Mark::SideBar || (lk.mark == ch::Mark::ShortLine && vertical);
        if (side) {
            const CGFloat inset = lk.mark == ch::Mark::SideBar ? 0 : 8;
            [NSLayoutConstraint activateConstraints:@[
                [ind.leadingAnchor constraintEqualToAnchor:card.leadingAnchor],
                [ind.topAnchor constraintEqualToAnchor:card.topAnchor constant:inset],
                [ind.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-inset],
                [ind.widthAnchor constraintEqualToConstant:(lk.mark == ch::Mark::SideBar ? 3 : 2)],
            ]];
        } else {
            const CGFloat inset = lk.mark == ch::Mark::ShortLine ? 12 : 0;
            [NSLayoutConstraint activateConstraints:@[
                [ind.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:inset],
                [ind.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-inset],
                [ind.bottomAnchor constraintEqualToAnchor:card.bottomAnchor],
                [ind.heightAnchor constraintEqualToConstant:2],
            ]];
        }
    }

    NSStackView* row = [[NSStackView alloc] initWithFrame:NSZeroRect];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeCenterY;
    // Let the title consume the remaining width so controls stay at the trailing edge.
    row.distribution = NSStackViewDistributionFill;
    row.spacing = 6;
    row.edgeInsets = NSEdgeInsetsMake(0, (pinned && !vertical) ? 0 : 12, 0, (pinned && !vertical) ? 0 : 4);
    row.translatesAutoresizingMaskIntoConstraints = NO;
    [pill addSubview:row];
    [NSLayoutConstraint activateConstraints:@[
        [row.leadingAnchor constraintEqualToAnchor:pill.leadingAnchor],
        [row.trailingAnchor constraintEqualToAnchor:pill.trailingAnchor],
        [row.topAnchor constraintEqualToAnchor:pill.topAnchor],
        [row.bottomAnchor constraintEqualToAnchor:pill.bottomAnchor],
    ]];

    if (tor || iso) {  // status dot instead of a coloured border
        NSView* dot = [[NSView alloc] initWithFrame:NSZeroRect];
        dot.translatesAutoresizingMaskIntoConstraints = NO;
        dot.wantsLayer = YES;
        dot.layer.cornerRadius = 3;
        dot.layer.backgroundColor = horeyeus::hy_color(tor ? tc.dot_tor : tc.dot_iso).CGColor;
        dot.toolTip = tor ? @"Tor tab" : @"Isolated tab";
        [dot.widthAnchor constraintEqualToConstant:6].active = YES;
        [dot.heightAnchor constraintEqualToConstant:6].active = YES;
        [row addArrangedSubview:dot];
    }

    WKWebView* wv = impl->tabs[i];
    NSString* title = wv.title.length ? wv.title : nil;
    if (!title) {
        const BOOL internal = [wv.URL.scheme isEqualToString:@"perow"];
        title = (!internal && wv.URL.host.length) ? wv.URL.host : @"New tab";
    }
    if (NSString* pending = [self p1TitleForView:wv]) title = pending;  // restored or unloaded tab: its saved title
    NSFont* font = active  // main's tab weights: semibold for the active tab
        ? ([NSFont fontWithName:@"Inter-SemiBold" size:13] ?: [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold])
        : ([NSFont fontWithName:@"Inter-Medium" size:13] ?: [NSFont systemFontOfSize:13 weight:NSFontWeightMedium]);
    NSString* shown = title;
    // A pinned tab without a website icon shows the first letter instead (it has no room for a title).
    if (pinned && !vertical && ![impl->tab_icons objectForKey:wv] && title.length) shown = [[title substringToIndex:1] uppercaseString];
    if (lk.mono_caps) {
        font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightMedium];
        shown = [title uppercaseString];
    }
    NSMutableParagraphStyle* ps = [[NSMutableParagraphStyle alloc] init];
    ps.lineBreakMode = NSLineBreakByTruncatingTail;
    ps.alignment = NSTextAlignmentLeft;
    NSButton* tb = [HoreyeusTabButton buttonWithTitle:@"" target:self action:@selector(onSelectTab:)];
    tb.bordered = NO;
    tb.tag = static_cast<NSInteger>(i);
    tb.alignment = NSTextAlignmentLeft;
    tb.lineBreakMode = NSLineBreakByTruncatingTail;
    tb.toolTip = [self p1TooltipForView:wv title:title];  // [tabs] B51: full title and address
    tb.attributedTitle = [[NSAttributedString alloc] initWithString:shown attributes:@{
        NSFontAttributeName: font,
        NSForegroundColorAttributeName: fg,
        NSParagraphStyleAttributeName: ps}];
    // The website's icon sits before the title; -fitTabs drops the title when a tab is too small for letters.
    if (NSImage* icon = [impl->tab_icons objectForKey:wv]) {
        tb.image = icon;
        tb.imagePosition = NSImageLeft;
        tb.imageHugsTitle = YES;
        tb.imageScaling = NSImageScaleProportionallyDown;
        pill.hasIcon = YES;
    }
    if (horeyeus::tab_extra(wv).sleeping) tb.alphaValue = 0.55;  // an unloaded tab has a dimmed label
    pill.titleButton = tb;
    [tb setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [tb setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [tb.heightAnchor constraintEqualToConstant:tall].active = YES;
    [row addArrangedSubview:tb];

    const CGFloat close_w = std::min<CGFloat>(m.button, tall);
    // Speaker: the page plays sound, or the tab is muted. A click mutes or unmutes this tab.
    const BOOL muted = [impl->muted_views containsObject:wv];
    if (!pinned && (muted || [impl->playing_views containsObject:wv])) {
        NSString* sym = muted ? @"speaker.slash.fill" : @"speaker.wave.2.fill";
        NSString* tip = muted ? @"Unmute tab" : @"Mute tab";
        NSImage* si = horeyeus::hy_symbol(sym, tip, 11);
        NSButton* sb = si ? [NSButton buttonWithImage:si target:self action:@selector(onTabSpeaker:)]
                          : [NSButton buttonWithTitle:(muted ? @"\xF0\x9F\x94\x87" : @"\xF0\x9F\x94\x8A") target:self action:@selector(onTabSpeaker:)];
        sb.bordered = NO;
        if (si) sb.imagePosition = NSImageOnly;
        sb.tag = static_cast<NSInteger>(i);
        sb.toolTip = tip;
        sb.contentTintColor = fg;
        [sb.widthAnchor constraintEqualToConstant:20].active = YES;
        [sb.heightAnchor constraintEqualToConstant:close_w].active = YES;
        [row addArrangedSubview:sb];
        pill.speakerButton = sb;
    }
    NSImage* xi = horeyeus::hy_symbol(@"xmark", @"Close tab", 12);
    NSButton* cb = xi ? [NSButton buttonWithImage:xi target:self action:@selector(onCloseTab:)]
                      : [NSButton buttonWithTitle:@"\xC3\x97" target:self action:@selector(onCloseTab:)];
    cb.bordered = NO;
    if (xi) cb.imagePosition = NSImageOnly;
    cb.tag = static_cast<NSInteger>(i);
    cb.toolTip = @"Close tab";
    cb.contentTintColor = fg;
    cb.alphaValue = active ? 1.0 : 0.55;  // full strength on the active tab; dimmed on the others (-fitTabs refines)
    cb.hidden = pinned;                   // a pinned tab has no close button (unpin it first)
    [cb.widthAnchor constraintEqualToConstant:close_w].active = YES;
    [cb.heightAnchor constraintEqualToConstant:close_w].active = YES;
    [row addArrangedSubview:cb];
    pill.closeButton = cb;
    return pill;
}

- (void)onTabSpeaker:(NSButton*)sender {
    auto* impl = self.impl;
    if (sender.tag < 0 || static_cast<size_t>(sender.tag) >= impl->tabs.size()) return;
    impl->toggle_mute_of(impl->tabs[static_cast<size_t>(sender.tag)]);
}

// Tab widths from the strip's width and the "Smallest tab size" setting; which tabs show the close button
// ("Close button on tabs") and the title (it gives way to the icon when there is no room for letters). Same
// thresholds as Linux's fit_tabs_to_window().
- (void)fitTabs {
    namespace ch = horeyeus::chrome;
    auto* impl = self.impl;
    HoreyeusTabStrip* strip = (HoreyeusTabStrip*)impl->tab_strip;
    const size_t n = impl->tab_pills.size();
    if (!strip || n == 0) return;
    const ch::Place place = impl->tab_place();
    const bool vertical = place == ch::Place::Left;
    const ch::Metrics m = impl->metrics_now();
    const std::string& close = impl->config.tab_close_button;
    ch::TabFit fit{m.tab_max, m.tab_max};
    const double pin_scale = std::clamp(impl->config.ui_scale, 0.75, 2.0);
    const int pinned_w = static_cast<int>(std::lround(ch::kPinnedTabW * pin_scale));
    const size_t n_pinned = ch::pinned_count(impl->tab_pinned);
    if (!vertical) {
        CGFloat avail = place == ch::Place::Inline ? (impl->strip_inline_w ? impl->strip_inline_w.constant : 0) : NSWidth(strip.bounds);
        if (avail <= 1) return;  // not laid out yet; the strip's first layout comes back here
        avail -= strip.edgeInsets.left + strip.edgeInsets.right;
        if (ch::plus_of(impl->config.beta.get(horeyeus::beta::kNewTabButton)) != ch::PlusAt::Toolbar) avail -= m.strip_h + strip.spacing;
        // Pinned tabs have a fixed width of their own; the others share what is left.
        fit = ch::tab_fit_pinned(n, n_pinned, static_cast<int>(avail), static_cast<int>(strip.spacing), pinned_w,
                                 ch::tab_min_width(impl->config.tab_min_size, m), m.tab_max, 120);
    }
    const bool only_active = close == "active" || (!vertical && fit.tab < 112);
    for (NSView* v : impl->tab_pills) {
        if (![v isKindOfClass:[HoreyeusTabPill class]]) continue;
        HoreyeusTabPill* pill = (HoreyeusTabPill*)v;
        const bool act = pill.activeTab;
        if (pill.pinned) {  // icon only, fixed width, no close button
            pill.closeButton.hidden = YES;
            if (!vertical && pill.widthConstraint && pill.widthConstraint.constant != pinned_w) pill.widthConstraint.constant = pinned_w;
            NSButton* ptb = pill.titleButton;
            if (pill.hasIcon && !vertical) { ptb.imagePosition = NSImageOnly; ptb.alignment = NSTextAlignmentCenter; }
            else if (!vertical) ptb.alignment = NSTextAlignmentCenter;
            continue;
        }
        const bool show_close = act || !only_active;
        pill.closeButton.hidden = !show_close;
        pill.closeOnHover = !act && show_close && close == "hover";
        pill.closeButton.alphaValue = act ? 1.0 : (pill.closeOnHover && !pill.hovered ? 0.0 : 0.55);
        const int w = act ? fit.active : fit.tab;
        if (pill.widthConstraint && pill.widthConstraint.constant != w) pill.widthConstraint.constant = w;
        const int buttons = (pill.speakerButton ? 24 : 0) + (show_close ? 44 : 0);
        const bool show_title = vertical || !pill.hasIcon || w - buttons >= (act ? 72 : 68);
        NSButton* tb = pill.titleButton;
        if (pill.hasIcon) {
            tb.imagePosition = show_title ? NSImageLeft : NSImageOnly;
            tb.alignment = show_title ? NSTextAlignmentLeft : NSTextAlignmentCenter;
        }
    }
}

// The + of the tab strip (before or after the tabs; none when the reskin keeps it in the toolbar).
- (NSView*)makeStripPlusVertical:(BOOL)vertical palette:(const horeyeus::ThemePalette&)p {
    const horeyeus::chrome::Metrics m = self.impl->metrics_now();
    NSImage* img = horeyeus::hy_symbol(@"plus", @"New tab", 14);
    NSButton* b = img ? [NSButton buttonWithImage:img target:self action:@selector(onNewTab:)]
                      : [NSButton buttonWithTitle:@"+" target:self action:@selector(onNewTab:)];
    b.bordered = NO;
    b.toolTip = @"New tab";
    b.contentTintColor = horeyeus::hy_color(p.muted);
    if (vertical) {  // the side strip names the button, like Linux
        b.title = @"New tab";
        if (img) b.imagePosition = NSImageLeft;
        b.alignment = NSTextAlignmentLeft;
    } else if (img) {
        b.imagePosition = NSImageOnly;
        [b.widthAnchor constraintEqualToConstant:m.strip_h].active = YES;
    }
    b.translatesAutoresizingMaskIntoConstraints = NO;
    [b.heightAnchor constraintEqualToConstant:std::min(m.strip_h, m.button)].active = YES;
    [self p1AttachPlusRightClick:b];  // right click lists the recently closed tabs (A45)
    return b;
}

- (void)rebuildTabStrip {
    auto* impl = self.impl;
    NSStackView* strip = impl->tab_strip;
    if (!strip) return;
    NSArray<NSView*>* old = [strip.arrangedSubviews copy];
    for (NSView* v in old) {
        [strip removeArrangedSubview:v];
        [v removeFromSuperview];
    }
    // A rebuild often runs inside a click or drag on one of the old pills: they stay alive until that returns.
    if (old.count) dispatch_async(dispatch_get_main_queue(), ^{ (void)old.count; });
    const horeyeus::ThemePalette p = impl->config.palette();
    const size_t active = impl->active_index();
    const bool vertical = impl->tab_place() == horeyeus::chrome::Place::Left;
    const horeyeus::chrome::PlusAt plus = horeyeus::chrome::plus_of(impl->config.beta.get(horeyeus::beta::kNewTabButton));
    if (impl->strip_inline_w)
        impl->strip_inline_w.constant = horeyeus::chrome::inline_strip_width(impl->tabs.size(), plus, impl->metrics_now());
    impl->tab_pills.clear();
    if (plus == horeyeus::chrome::PlusAt::Start) [strip addArrangedSubview:[self makeStripPlusVertical:vertical palette:p]];
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        NSView* pill = [self makeTabPillAt:i active:(i == active) palette:p];
        impl->tab_pills.push_back(pill);
        [strip addArrangedSubview:pill];
    }
    if (plus == horeyeus::chrome::PlusAt::End) [strip addArrangedSubview:[self makeStripPlusVertical:vertical palette:p]];
    [self p1DecorateStrip];  // tab groups: chips and collapsed groups (A55)
    [self fitTabs];

    // A newly created tab grows to its size along the strip while fading in (180ms). The pill sits at its index
    // from the start, so drag slots and clicks stay right; the temporary size constraint is removed at the end.
    WKWebView* animWv = self.animateInView;
    if (animWv) {
        const NSTimeInterval kDur = 0.18;
        const NSTimeInterval el = [NSDate timeIntervalSinceReferenceDate] - self.animateInStart;
        size_t idx = impl->tab_pills.size();
        for (size_t i = 0; i < impl->tabs.size(); ++i)
            if (impl->tabs[i] == animWv) { idx = i; break; }
        if (el < 0 || el >= kDur || idx >= impl->tab_pills.size()) {
            self.animateInView = nil;
        } else {
            NSView* pill = impl->tab_pills[idx];
            [strip layoutSubtreeIfNeeded];
            const CGFloat target = vertical ? NSHeight(pill.frame) : NSWidth(pill.frame);
            if (target > 1) {
                const double t = el / kDur;
                const double from = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);  // where an earlier rebuild left it
                NSLayoutConstraint* w = vertical ? [pill.heightAnchor constraintEqualToConstant:target * from]
                                                 : [pill.widthAnchor constraintEqualToConstant:target * from];
                w.priority = NSLayoutPriorityRequired - 1;  // the pill's own content minimum still wins
                w.active = YES;
                pill.alphaValue = from;
                [strip layoutSubtreeIfNeeded];
                [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
                    context.duration = kDur - el;
                    context.allowsImplicitAnimation = YES;
                    w.animator.constant = target;
                    pill.animator.alphaValue = 1.0;
                    [strip layoutSubtreeIfNeeded];
                } completionHandler:^{
                    w.active = NO;  // back to the pill's own sizing (the same size)
                    pill.alphaValue = 1.0;
                }];
            }
        }
    }
}

- (void)selectTabAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    [impl->tab_view selectTabViewItemAtIndex:idx];
    WKWebView* wv = impl->tabs[static_cast<size_t>(idx)];
    if (impl->url_field && wv.URL.absoluteString) [impl->url_field setStringValue:wv.URL.absoluteString];
    [self rebuildTabStrip];
    impl->update_toolbar_state();
}

- (void)onSelectTab:(NSButton*)sender { [self selectTabAtIndex:sender.tag]; }

// ==================== CONTROLLER: TAB DRAG ====================
// Tab drag (tab_drag.hpp; same rules as Linux)
// Slots of the pills along the strip, in tab order (strip coordinates).
- (void)tabSlotsStarts:(std::vector<int>&)starts sizes:(std::vector<int>&)sizes {
    starts.clear();
    sizes.clear();
    NSStackView* strip = self.impl->tab_strip;
    [strip layoutSubtreeIfNeeded];
    // Positions along the strip's axis, growing in tab order (a side strip lists tabs top down).
    const bool vertical = self.impl->tab_place() == horeyeus::chrome::Place::Left;
    const CGFloat h = NSHeight(strip.bounds);
    for (NSView* v : self.impl->tab_pills) {
        const NSRect f = v.frame;
        const CGFloat start = !vertical ? NSMinX(f) : (strip.isFlipped ? NSMinY(f) : h - NSMaxY(f));
        starts.push_back(static_cast<int>(std::lround(start)));
        sizes.push_back(static_cast<int>(std::lround(vertical ? NSHeight(f) : NSWidth(f))));
    }
}

// Moves the tab at `from` to slot `to`: the page list, the per-tab state and the strip.
- (void)moveTabFrom:(size_t)from to:(size_t)to { [self moveTabFrom:from to:to animate:NO]; }

// With `animate`, the tabs that make room slide from their old place into the new one.
- (void)moveTabFrom:(size_t)from to:(size_t)to animate:(BOOL)animate {
    auto* impl = self.impl;
    std::vector<int> old_starts, old_sizes;
    std::vector<WKWebView*> old_order;
    if (animate) {
        [self tabSlotsStarts:old_starts sizes:old_sizes];
        old_order = impl->tabs;
    }
    const size_t n = impl->tabs.size();
    if (from >= n || to >= n || from == to) return;
    if (impl->tab_goudp.size() != n || impl->tab_isolated.size() != n || impl->tab_tor.size() != n || impl->pending_tor_urls.size() != n || impl->tab_pinned.size() != n) return;
    NSTabViewItem* selected = [impl->tab_view selectedTabViewItem];
    NSTabViewItem* item = [impl->tab_view tabViewItemAtIndex:static_cast<NSInteger>(from)];
    [impl->tab_view removeTabViewItem:item];
    [impl->tab_view insertTabViewItem:item atIndex:static_cast<NSInteger>(to)];
    if (selected) [impl->tab_view selectTabViewItem:selected];
    const std::ptrdiff_t f = static_cast<std::ptrdiff_t>(from), t = static_cast<std::ptrdiff_t>(to);
    { WKWebView* x = impl->tabs[from]; impl->tabs.erase(impl->tabs.begin() + f); impl->tabs.insert(impl->tabs.begin() + t, x); }
    { HoreyeusGoUdpTab* x = impl->tab_goudp[from]; impl->tab_goudp.erase(impl->tab_goudp.begin() + f); impl->tab_goudp.insert(impl->tab_goudp.begin() + t, x); }
    { const bool x = impl->tab_isolated[from]; impl->tab_isolated.erase(impl->tab_isolated.begin() + f); impl->tab_isolated.insert(impl->tab_isolated.begin() + t, x); }
    { const bool x = impl->tab_tor[from]; impl->tab_tor.erase(impl->tab_tor.begin() + f); impl->tab_tor.insert(impl->tab_tor.begin() + t, x); }
    { const bool x = impl->tab_pinned[from]; impl->tab_pinned.erase(impl->tab_pinned.begin() + f); impl->tab_pinned.insert(impl->tab_pinned.begin() + t, x); }
    { const std::string x = impl->pending_tor_urls[from]; impl->pending_tor_urls.erase(impl->pending_tor_urls.begin() + f); impl->pending_tor_urls.insert(impl->pending_tor_urls.begin() + t, x); }
    [self rebuildTabStrip];
    if (!animate || old_starts.size() != old_order.size()) return;
    std::vector<int> starts, sizes;
    [self tabSlotsStarts:starts sizes:sizes];
    const bool vertical = impl->tab_place() == horeyeus::chrome::Place::Left;
    WKWebView* moved = impl->tabs[to];
    for (size_t k = 0; k < impl->tabs.size() && k < starts.size() && k < impl->tab_pills.size(); ++k) {
        WKWebView* v = impl->tabs[k];
        if (v == moved) continue;  // the carried tab follows the pointer instead
        auto it = std::find(old_order.begin(), old_order.end(), v);
        if (it == old_order.end()) continue;
        const double d = old_starts[static_cast<size_t>(it - old_order.begin())] - starts[k];
        if (std::fabs(d) >= 1) [self slidePill:impl->tab_pills[k] from:d vertical:vertical flipped:impl->tab_strip.isFlipped];
    }
}

- (NSInteger)indexOfTabView:(WKWebView*)wv {
    auto* impl = self.impl;
    auto it = std::find(impl->tabs.begin(), impl->tabs.end(), wv);
    return (wv && it != impl->tabs.end()) ? static_cast<NSInteger>(it - impl->tabs.begin()) : -1;
}

// A press on a tab title: selects the tab, then follows the pointer while the button is held. Past 8pt it is a
// drag: the tab takes the slot under the pointer as it passes its neighbours. Once the pointer leaves the strip
// (or the window) the press becomes a real drag session, so the tab can be dropped on another window's strip or,
// dropped anywhere else, opened in a new window.
- (void)trackTabPress:(NSButton*)button event:(NSEvent*)down {
    namespace td = horeyeus::tabdrag;
    auto* impl = self.impl;
    const NSInteger tag = button.tag;
    if (tag < 0 || static_cast<size_t>(tag) >= impl->tabs.size()) return;
    WKWebView* wv = impl->tabs[static_cast<size_t>(tag)];
    NSWindow* win = impl->window;
    NSStackView* strip = impl->tab_strip;
    [self selectTabAtIndex:tag];
    if (!win || !strip) return;
    // Settings -> "Rearrange tabs by dragging": animated (neighbours slide aside), instant, or off (pull-out only).
    const std::string& mode = impl->config.tab_drag_mode;
    const bool rearrange = mode != "off";
    const bool slides = mode == "animated" && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    std::vector<int> starts, sizes;
    [self tabSlotsStarts:starts sizes:sizes];
    const NSPoint start = down.locationInWindow;
    const bool vertical = impl->tab_place() == horeyeus::chrome::Place::Left;
    // Pointer position along the strip's axis, in the same direction as the slots.
    auto along = [&](NSPoint sp) -> double {
        if (!vertical) return sp.x;
        return strip.isFlipped ? sp.y : NSHeight(strip.bounds) - sp.y;
    };
    // A shift along the axis as a layer transform (layer y grows upwards unless the strip is flipped).
    auto shift = [&](double d) -> CATransform3D {
        return vertical ? CATransform3DMakeTranslation(0, strip.isFlipped ? d : -d, 0) : CATransform3DMakeTranslation(d, 0, 0);
    };
    const double press_at = along([strip convertPoint:start fromView:nil]);
    const double grab = static_cast<size_t>(tag) < starts.size() ? press_at - starts[static_cast<size_t>(tag)] : 0.0;
    const size_t origin = static_cast<size_t>(tag);
    BOOL dragging = NO;
    double offset = 0;  // the carried tab's distance from its slot
    auto carried = [&]() -> NSView* {
        const NSInteger cur = [self indexOfTabView:wv];
        return (cur >= 0 && static_cast<size_t>(cur) < impl->tab_pills.size()) ? impl->tab_pills[static_cast<size_t>(cur)] : nil;
    };
    auto lift = [&](NSView* pill, double d) {
        if (!pill) return;
        pill.wantsLayer = YES;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        pill.layer.zPosition = 10;  // above its neighbours
        pill.layer.transform = shift(d);
        [CATransaction commit];
        pill.alphaValue = 0.85;
    };
    // Back into its slot: a short ease-out when sliding is on.
    auto settle = [&](NSView* pill, double from) {
        if (!pill) return;
        pill.alphaValue = 1.0;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        pill.layer.transform = CATransform3DIdentity;
        pill.layer.zPosition = 0;
        [CATransaction commit];
        if (slides && std::fabs(from) >= 1) [self slidePill:pill from:from vertical:vertical flipped:strip.isFlipped];
    };
    for (;;) {
        NSEvent* ev = [win nextEventMatchingMask:(NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp | NSEventMaskKeyDown)];
        if (!ev || ev.type == NSEventTypeLeftMouseUp) break;
        if (ev.type == NSEventTypeKeyDown) {
            if (ev.keyCode != 53 || !dragging) continue;  // Escape puts the tab back where it was
            const NSInteger cur = [self indexOfTabView:wv];
            if (cur >= 0 && static_cast<size_t>(cur) != origin) [self moveTabFrom:static_cast<size_t>(cur) to:origin animate:slides];
            settle(carried(), 0);
            return;
        }
        const NSPoint w = ev.locationInWindow;
        if (!dragging) {
            if (!td::exceeds_threshold(w.x - start.x, w.y - start.y)) continue;
            dragging = YES;
        }
        const NSInteger cur = [self indexOfTabView:wv];
        if (cur < 0) return;  // the tab went away meanwhile
        const size_t idx = static_cast<size_t>(cur);
        const NSPoint s = [strip convertPoint:w fromView:nil];
        NSView* content = win.contentView;
        const NSPoint c = [content convertPoint:w fromView:nil];
        const double cw = NSWidth(content.bounds), chh = NSHeight(content.bounds);
        // Along the strip some overshoot past the window's ends still rearranges (tabdrag::left_window).
        const bool left = vertical ? td::left_window(chh - c.y, c.x, static_cast<int>(chh), static_cast<int>(cw))
                                   : td::left_window(c.x, chh - c.y, static_cast<int>(cw), static_cast<int>(chh));
        const bool out = td::pulled_out(vertical ? s.x : s.y,
                                        static_cast<int>(vertical ? NSWidth(strip.bounds) : NSHeight(strip.bounds))) || left;
        if (out) {
            settle(carried(), 0);
            [self beginTabHandoverAt:idx event:ev];
            return;
        }
        if (!rearrange) continue;
        [self tabSlotsStarts:starts sizes:sizes];
        if (idx >= starts.size()) continue;
        const double visual = td::clamp_start(along(s) - grab, starts.front(), starts.back() + sizes.back(), sizes[idx]);
        // A drag never crosses the border of the pinned group (pinned tabs stay first).
        const size_t target = horeyeus::chrome::clamp_drop_slot(impl->tab_pinned, idx, td::target_index_visual(starts, sizes, idx, visual));
        if (target != idx) {
            [self moveTabFrom:idx to:target animate:slides];
            [self tabSlotsStarts:starts sizes:sizes];
        }
        if (target < starts.size()) {
            offset = visual - starts[target];
            lift(carried(), offset);
        }
    }
    if (dragging) settle(carried(), offset);
}

// Slides a pill from `from` (points along the strip) back to its slot in tabdrag::kSlideMs, easing out.
- (void)slidePill:(NSView*)pill from:(double)from vertical:(bool)vertical flipped:(BOOL)flipped {
    if (!pill.layer) return;
    NSString* key = vertical ? @"transform.translation.y" : @"transform.translation.x";
    CABasicAnimation* a = [CABasicAnimation animationWithKeyPath:key];
    a.fromValue = @(vertical ? (flipped ? from : -from) : from);
    a.toValue = @0;
    a.duration = horeyeus::tabdrag::kSlideMs / 1000.0;
    a.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    [pill.layer addAnimation:a forKey:@"hy-slide"];
}

// The pointer left the strip with a tab: carry it as a drag session (payload: address + label only).
- (void)beginTabHandoverAt:(size_t)idx event:(NSEvent*)ev {
    auto* impl = self.impl;
    NSStackView* strip = impl->tab_strip;
    if (idx >= impl->tabs.size() || !strip) return;
    if ((idx < impl->tab_tor.size() && impl->tab_tor[idx]) || impl->config.tor_whole_browser) {
        impl->show_toast("Tor tabs stay in this window.");
        return;
    }
    WKWebView* wv = impl->tabs[idx];
    const std::string url = wv.URL.absoluteString.UTF8String ?: "";
    const std::string title = wv.title.UTF8String ?: "";
    const std::string payload = horeyeus::tabdrag::encode_payload(url, title);
    const std::vector<NSView*>& pills = impl->tab_pills;  // the strip may also hold the + button
    if (payload.empty() || idx >= pills.size()) {
        impl->show_toast("This tab stays in this window.");
        return;
    }
    NSView* pill = pills[idx];
    NSPasteboardItem* pb = [[NSPasteboardItem alloc] init];
    [pb setData:[NSData dataWithBytes:payload.data() length:payload.size()] forType:kHoreyeusTabPasteboardType];
    NSDraggingItem* item = [[NSDraggingItem alloc] initWithPasteboardWriter:pb];
    NSImage* img = [[NSImage alloc] initWithData:[pill dataWithPDFInsideRect:pill.bounds]];
    [item setDraggingFrame:[strip convertRect:pill.bounds fromView:pill] contents:img];
    self.dragView = wv;
    self.dragDroppedHere = NO;
    NSDraggingSession* session = [strip beginDraggingSessionWithItems:@[item] event:ev source:self];
    session.animatesToStartingPositionsOnCancelOrFail = NO;
}

- (NSDragOperation)draggingSession:(NSDraggingSession*)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    return NSDragOperationMove;
}

// The drag session is over: reordered here (nothing more to do), taken by another window (close it here), or
// dropped on nothing (open it in a new window).
- (void)draggingSession:(NSDraggingSession*)session endedAtPoint:(NSPoint)screenPoint operation:(NSDragOperation)operation {
    WKWebView* wv = self.dragView;
    const BOOL here = self.dragDroppedHere;
    self.dragView = nil;
    self.dragDroppedHere = NO;
    const NSInteger idx = [self indexOfTabView:wv];
    if (idx < 0 || here) return;
    if (operation != NSDragOperationNone) {
        if (self.impl->tabs.size() > 1) [self removeTabAtIndex:idx];  // never the last tab: the other window got a copy
        return;
    }
    [self openTabInNewWindow:static_cast<size_t>(idx)];
}

// A tab dropped on this window's strip. From this window: it goes to the slot under the pointer. From another
// window (another process): everything in the payload is untrusted, so it is validated and then opened here as a
// new tab under this window's own privacy mode.
- (BOOL)acceptTabDrop:(id<NSDraggingInfo>)info {
    auto* impl = self.impl;
    NSStackView* strip = impl->tab_strip;
    NSData* data = [[info draggingPasteboard] dataForType:kHoreyeusTabPasteboardType];
    if (!data || !strip) return NO;
    const auto payload = horeyeus::tabdrag::decode_payload(static_cast<const char*>(data.bytes), static_cast<size_t>(data.length));
    if (!payload) return NO;
    const NSPoint dp = [strip convertPoint:[info draggingLocation] fromView:nil];
    const bool vertical = self.impl->tab_place() == horeyeus::chrome::Place::Left;
    const double along = !vertical ? dp.x : (strip.isFlipped ? dp.y : NSHeight(strip.bounds) - dp.y);
    std::vector<int> starts, sizes;
    [self tabSlotsStarts:starts sizes:sizes];
    if ([info draggingSource] == self) {
        const NSInteger cur = [self indexOfTabView:self.dragView];
        if (cur < 0) return NO;
        self.dragDroppedHere = YES;
        if (static_cast<size_t>(cur) < starts.size())
            [self moveTabFrom:static_cast<size_t>(cur)
                           to:horeyeus::chrome::clamp_drop_slot(impl->tab_pinned, static_cast<size_t>(cur),
                                  horeyeus::tabdrag::target_index(starts, sizes, static_cast<size_t>(cur), along))];
        return YES;
    }
    const size_t before = impl->tabs.size();
    size_t slot = before;
    if (!starts.empty() && starts.size() == before) {
        starts.push_back(starts.back() + sizes.back());  // a stand-in for the new tab at the end
        sizes.push_back(100);
        slot = horeyeus::tabdrag::target_index(starts, sizes, before, along);
    }
    NSString* url = [[NSString alloc] initWithBytes:payload->url.data() length:payload->url.size() encoding:NSUTF8StringEncoding];
    if (!url.length) return NO;
    [self createTabWithUrl:url isolated:NO tor:NO];
    if (impl->tabs.size() != before + 1) return NO;
    [self moveTabFrom:before to:std::min(horeyeus::chrome::new_tab_slot(impl->tab_pinned, slot), before)];
    [NSApp activateIgnoringOtherApps:YES];
    [impl->window makeKeyAndOrderFront:nil];
    return YES;
}

// Opens the tab's page in a new window (another browser process) and closes it here; the last tab stays, so
// the window then just gets a copy. Tor tabs stay: a new window starts without this session's privacy controls.
- (void)openTabInNewWindow:(size_t)idx {
    auto* impl = self.impl;
    if (idx >= impl->tabs.size()) return;
    if ((idx < impl->tab_tor.size() && impl->tab_tor[idx]) || impl->config.tor_whole_browser) {
        impl->show_toast("Tor tabs stay in this window.");
        return;
    }
    WKWebView* wv = impl->tabs[idx];
    std::string url = wv.URL.absoluteString.UTF8String ?: "";
    if (!horeyeus::tabdrag::transferable_url(url)) url = "perow://home/";
    const std::string exe = (horeyeus::platform::executable_dir() / "perow").string();
    NSString* exePath = [NSString stringWithUTF8String:exe.c_str()];
    NSString* arg = [NSString stringWithUTF8String:url.c_str()];
    BOOL started = NO;
    if (exePath && arg && [[NSFileManager defaultManager] isExecutableFileAtPath:exePath]) {
        NSTask* task = [[NSTask alloc] init];
        task.executableURL = [NSURL fileURLWithPath:exePath];
        task.arguments = @[arg];
        NSError* err = nil;
        started = [task launchAndReturnError:&err];
    }
    if (!started) {
        impl->show_toast("Could not open a new window.");
        return;
    }
    impl->show_toast("Opened in a new window");
    if (impl->tabs.size() > 1) [self removeTabAtIndex:static_cast<NSInteger>(idx)];
}

// ==================== CONTROLLER: CLOSE AND CREATE TABS ====================
- (void)onCloseTab:(NSButton*)sender { [self closeTabAtIndex:sender.tag]; }
- (void)onCloseActiveTab:(id)sender { [self closeActiveTabGuarded]; }

// Close button, middle click, menus: a pinned tab is never closed by accident (unpin it first).
- (void)closeTabAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx >= 0 && static_cast<size_t>(idx) < impl->tab_pinned.size() && impl->tab_pinned[static_cast<size_t>(idx)]) return;
    [self removeTabAtIndex:idx];
}

// Ctrl+W: a pinned tab hands over to the next unpinned tab, or says why it stays.
- (void)closeActiveTabGuarded {
    auto* impl = self.impl;
    const size_t cur = impl->active_index();
    if (cur >= impl->tab_pinned.size() || !impl->tab_pinned[cur]) { [self removeTabAtIndex:static_cast<NSInteger>(cur)]; return; }
    if (const auto next = horeyeus::chrome::next_unpinned(impl->tab_pinned, cur)) [self selectTabAtIndex:static_cast<NSInteger>(*next)];
    else impl->show_toast("Pinned tab: unpin it first to close it.");
}

// Pins or unpins one tab: its flag flips and it moves to the end of the pinned group (or the start of the others).
- (void)setPinned:(BOOL)pin atIndex:(NSInteger)idx announce:(BOOL)announce {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tab_pinned.size()) return;
    const size_t i = static_cast<size_t>(idx);
    if (impl->tab_pinned[i] == (pin ? true : false)) return;
    impl->tab_pinned[i] = pin;
    const size_t slot = horeyeus::chrome::pin_slot(impl->tab_pinned, i);
    if (slot != i && slot < impl->tabs.size()) [self moveTabFrom:i to:slot animate:NO];
    else [self rebuildTabStrip];
    if (announce) impl->show_toast(pin ? "TAB PINNED" : "TAB UNPINNED");
}
- (void)togglePinAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tab_pinned.size()) return;
    [self setPinned:!impl->tab_pinned[static_cast<size_t>(idx)] atIndex:idx announce:YES];
}

// "Close other tabs" / "Close tabs to the right": pinned tabs stay. The doomed slots are turned into views first,
// because every close shifts the indices.
- (void)closeTabsOtherThan:(NSInteger)keep rightOnly:(BOOL)rightOnly {
    auto* impl = self.impl;
    if (keep < 0 || static_cast<size_t>(keep) >= impl->tabs.size() || impl->tab_pinned.size() != impl->tabs.size()) return;
    const size_t cur = static_cast<size_t>(keep);
    const std::vector<size_t> slots = rightOnly ? horeyeus::chrome::close_right_slots(impl->tab_pinned, cur)
                                                : horeyeus::chrome::close_others_slots(impl->tab_pinned, cur);
    std::vector<WKWebView*> doomed;
    for (size_t s : slots) if (s < impl->tabs.size()) doomed.push_back(impl->tabs[s]);
    [self selectTabAtIndex:keep];
    for (WKWebView* v : doomed) {
        const NSInteger at = [self indexOfTabView:v];
        if (at >= 0) [self removeTabAtIndex:at];
    }
}

// Right click on a tab.
- (void)showTabMenuAtIndex:(NSInteger)idx event:(NSEvent*)event {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Tab"];
    auto add = [&](NSString* title, SEL sel) {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:sel keyEquivalent:@""];
        it.target = self;
        it.tag = idx;
        [m addItem:it];
    };
    const bool pinned = static_cast<size_t>(idx) < impl->tab_pinned.size() && impl->tab_pinned[static_cast<size_t>(idx)];
    add(pinned ? @"Unpin tab" : @"Pin tab", @selector(onTabMenuPin:));
    [m addItem:[NSMenuItem separatorItem]];
    add(@"Reload tab", @selector(onTabMenuReload:));
    add(@"Duplicate tab", @selector(onTabMenuDuplicate:));
    add(@"Copy link", @selector(onTabMenuCopy:));
    [m addItem:[NSMenuItem separatorItem]];
    [self p1TabMenuExtras:m index:idx];  // unload, groups, user agent, extensions per site
    [m addItem:[NSMenuItem separatorItem]];
    add(@"Close tab", @selector(onTabMenuClose:));
    add(@"Close other tabs", @selector(onTabMenuCloseOthers:));
    add(@"Close tabs to the right", @selector(onTabMenuCloseRight:));
    [NSMenu popUpContextMenu:m withEvent:event forView:impl->tab_strip];
}
- (void)onTabMenuPin:(NSMenuItem*)it { [self togglePinAtIndex:it.tag]; }
- (void)onTabMenuReload:(NSMenuItem*)it {
    auto* impl = self.impl;
    if ([self p1SelectIfUnloaded:it.tag]) return;  // an unloaded tab loads its page when shown
    if (it.tag >= 0 && static_cast<size_t>(it.tag) < impl->tabs.size()) [impl->tabs[static_cast<size_t>(it.tag)] reload];
}
- (void)onTabMenuDuplicate:(NSMenuItem*)it { [self duplicateTabAtIndex:it.tag]; }
- (void)duplicateTabAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    const size_t i = static_cast<size_t>(idx);
    NSString* u = impl->tabs[i].URL.absoluteString;
    if (!u.length || [u hasPrefix:@"goudp:"]) { impl->show_toast("This tab cannot be duplicated."); return; }
    [self createTabWithUrl:u isolated:impl->tab_isolated[i] tor:impl->tab_tor[i]];
}
- (void)onTabMenuCopy:(NSMenuItem*)it {
    auto* impl = self.impl;
    if (it.tag < 0 || static_cast<size_t>(it.tag) >= impl->tabs.size()) return;
    NSString* u = impl->tabs[static_cast<size_t>(it.tag)].URL.absoluteString;
    if (!u.length) return;
    impl->copy_to_clipboard(std::string(u.UTF8String ?: ""));
    impl->show_toast("Link copied.");
}
- (void)onTabMenuClose:(NSMenuItem*)it { [self closeTabAtIndex:it.tag]; }
- (void)onTabMenuCloseOthers:(NSMenuItem*)it { [self closeTabsOtherThan:it.tag rightOnly:NO]; }
- (void)onTabMenuCloseRight:(NSMenuItem*)it { [self closeTabsOtherThan:it.tag rightOnly:YES]; }

// Removes the tab whatever its pin state (closeTabAtIndex: and the others guard pinned tabs first).
- (void)removeTabAtIndex:(NSInteger)idx {
    auto* impl = self.impl;
    if (idx < 0 || static_cast<size_t>(idx) >= impl->tabs.size()) return;
    const size_t i = static_cast<size_t>(idx);
    if (impl->tabs.size() == 1) [self createTabWithUrl:@"perow://home/" isolated:NO tor:NO];  // never leave the window empty
    impl->close_split();
    const size_t activeBefore = impl->active_index();
    WKWebView* old = impl->tabs[i];
    impl->perm_drop_view(old);  // nothing may answer a prompt of a view that is going away
    [self p1RecordClosedTab:i];  // recently closed tabs (never private ones), kept across restarts when tabs are
    [self p1TabRemoved:old];
    if (impl->tab_goudp[i]) { [impl->tab_goudp[i] stop]; }
    if (impl->passkey_bridge) impl->passkey_bridge->cancel_for_view(old);
    [old stopLoading];
    old.navigationDelegate = nil;
    old.UIDelegate = nil;
    NSTabViewItem* item = [impl->tab_view tabViewItemAtIndex:idx];
    [impl->tab_view removeTabViewItem:item];
    impl->tabs.erase(impl->tabs.begin() + static_cast<std::ptrdiff_t>(i));
    impl->tab_goudp.erase(impl->tab_goudp.begin() + static_cast<std::ptrdiff_t>(i));
    impl->tab_isolated.erase(impl->tab_isolated.begin() + static_cast<std::ptrdiff_t>(i));
    impl->tab_tor.erase(impl->tab_tor.begin() + static_cast<std::ptrdiff_t>(i));
    impl->tab_pinned.erase(impl->tab_pinned.begin() + static_cast<std::ptrdiff_t>(i));
    impl->pending_tor_urls.erase(impl->pending_tor_urls.begin() + static_cast<std::ptrdiff_t>(i));
    if (i == activeBefore) {  // the closed tab was showing: land on its right neighbour (or the last tab)
        const NSInteger next = std::min<NSInteger>(idx, static_cast<NSInteger>(impl->tabs.size()) - 1);
        [impl->tab_view selectTabViewItemAtIndex:next];
    }
    WKWebView* cur = impl->active_view();
    if (impl->url_field && cur.URL.absoluteString) [impl->url_field setStringValue:cur.URL.absoluteString];
    [self rebuildTabStrip];
    impl->update_toolbar_state();
}

- (WKWebView*)createTabWithUrl:(NSString*)urlStr isolated:(BOOL)iso tor:(BOOL)useTor {
    WKWebView* wv = [self makeWebViewIsolated:iso tor:useTor];
    [self addTabWithView:wv isolated:iso tor:useTor];
    const std::string first = horeyeus::migrate_legacy_scheme(urlStr ? std::string(urlStr.UTF8String ?: "") : std::string("perow://home/"));
    if (horeyeus::is_goudp_url(first)) {
        [self replaceViewAt:self.impl->tabs.size() - 1 withUrl:first];
        return self.impl->tabs.back();
    }
    NSURL* u = [NSURL URLWithString:[NSString stringWithUTF8String:first.c_str()] ?: @"perow://home/"];
    if (u) [wv loadRequest:[NSURLRequest requestWithURL:u]];
    return wv;
}

// Appends a ready web view as the last tab and shows it.
- (void)addTabWithView:(WKWebView*)wv isolated:(BOOL)iso tor:(BOOL)useTor {
    self.impl->close_split();
    NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:@(self.impl->tabs.size())];
    item.label = useTor ? @"Tor tab" : ((iso || self.impl->config.isolate_tabs) ? @"Isolated tab" : @"Tab");
    item.view = wv;
    [self.impl->tab_view addTabViewItem:item];
    [self.impl->tab_view selectTabViewItem:item];
    self.impl->tabs.push_back(wv);
    self.impl->tab_isolated.push_back(iso || useTor || self.impl->config.isolate_tabs);
    self.impl->tab_tor.push_back(useTor);
    self.impl->tab_pinned.push_back(false);  // a new tab always lands behind the pinned group (they are at the strip's start)
    self.impl->pending_tor_urls.push_back("");
    self.impl->tab_goudp.push_back(nil);
    // Animate every tab but the first one (the start-up tab) unless the user asked macOS to reduce motion.
    if (self.impl->tabs.size() > 1 && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
        self.animateInView = wv;
        self.animateInStart = [NSDate timeIntervalSinceReferenceDate];
    }
    [self rebuildTabStrip];
}

// Showing the tab that sits in the right half ends split screen.
- (void)tabView:(NSTabView*)tabView didSelectTabViewItem:(NSTabViewItem*)item {
    auto* impl = self.impl;
    if ([item.view isKindOfClass:[WKWebView class]]) [self p1TabShown:(WKWebView*)item.view];  // last used time; an unloaded tab loads
    if (!impl->split_view || !item) return;
    const NSInteger i = [tabView indexOfTabViewItem:item];
    if (i >= 0 && static_cast<size_t>(i) == impl->index_of(impl->split_view)) impl->close_split();
}

// ==================== CONTROLLER: NAVIGATION POLICY AND PASSKEY HOOKS ====================
- (void)webView:(WKWebView*)webView decidePolicyForNavigationAction:(WKNavigationAction*)navigationAction
    preferences:(WKWebpagePreferences*)preferences
    decisionHandler:(void (^)(WKNavigationActionPolicy, WKWebpagePreferences*))decisionHandler {
    NSString* scheme = navigationAction.request.URL.scheme;
    BOOL isInternal = [scheme isEqualToString:@"perow"];
    auto found=std::find(self.impl->tabs.begin(),self.impl->tabs.end(),webView);
    if (self.aiPanelView && webView == self.aiPanelView) {
        // AI drop-down: only its own pages load inside it; any other link opens in a real tab and the panel closes.
        const std::string target = navigationAction.request.URL.absoluteString.UTF8String ?: "";
        if (!navigationAction.targetFrame.mainFrame || target.empty() || horeyeus::ai_panel::stays_in_panel(target)) {
            decisionHandler(WKNavigationActionPolicyAllow, preferences);
            return;
        }
        decisionHandler(WKNavigationActionPolicyCancel, preferences);
        if (navigationAction.navigationType == WKNavigationTypeLinkActivated) {
            NSString* ns = [NSString stringWithUTF8String:target.c_str()];
            dispatch_async(dispatch_get_main_queue(), ^{
                [self closeAiPanel];
                if (ns) [self createTabWithUrl:ns isolated:NO tor:NO];
            });
        }
        return;
    }
    if ([scheme.lowercaseString isEqualToString:@"goudp"]) {
        // A link to a goudp:// app opens it in this tab, and only when the user clicked it.
        decisionHandler(WKNavigationActionPolicyCancel, preferences);
        if (navigationAction.navigationType == WKNavigationTypeLinkActivated && found != self.impl->tabs.end()) {
            const size_t index = static_cast<size_t>(found - self.impl->tabs.begin());
            const std::string target = navigationAction.request.URL.absoluteString.UTF8String ?: "";
            dispatch_async(dispatch_get_main_queue(), ^{ [self replaceViewAt:index withUrl:target]; });
        }
        return;
    }
    const std::string asked = navigationAction.request.URL.absoluteString.UTF8String ?: "";
    if (horeyeus::has_legacy_scheme(asked)) {
        // A link or script with an older internal scheme: loaded again as perow://, only on a click.
        decisionHandler(WKNavigationActionPolicyCancel, preferences);
        if (navigationAction.navigationType == WKNavigationTypeLinkActivated && found != self.impl->tabs.end()) {
            const size_t index = static_cast<size_t>(found - self.impl->tabs.begin());
            const std::string target = horeyeus::migrate_legacy_scheme(asked);
            const bool newTab = navigationAction.targetFrame == nil;
            const bool iso = self.impl->tab_isolated[index];
            const bool tor = self.impl->tab_tor[index];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (newTab) [self createTabWithUrl:[NSString stringWithUTF8String:target.c_str()] isolated:iso tor:tor];
                else self.impl->navigate_in(webView, target);
            });
        }
        return;
    }
    bool tabTor=found!=self.impl->tabs.end() && self.impl->tab_tor[static_cast<size_t>(found-self.impl->tabs.begin())];
    if(!isInternal && (tabTor || self.impl->config.tor_whole_browser)) {
        self.impl->show_toast("Tor blocked (fail-closed): no verified WKWebView SOCKS routing; disable Tor explicitly for clearnet.");
        if(found!=self.impl->tabs.end())self.impl->pending_tor_urls[static_cast<size_t>(found-self.impl->tabs.begin())]=navigationAction.request.URL.absoluteString.UTF8String;
        decisionHandler(WKNavigationActionPolicyCancel,preferences);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"perow://tor-blocked/"]]];return;
    }
    {   // port part 3: per-site settings, background tabs (Cmd/middle click), saved offline reading copies (file:)
        const int hook = horeyeus::p3::policy_hook(self, webView, navigationAction);
        if (hook == 1) { decisionHandler(WKNavigationActionPolicyCancel, preferences); return; }
        if (hook == 2) { decisionHandler(WKNavigationActionPolicyAllow, preferences); return; }
    }
    if (navigationAction.shouldPerformDownload && !isInternal) { decisionHandler(WKNavigationActionPolicyDownload, preferences); return; }
    // about: covers srcdoc frames and blank pop-ups; blob: and data: may only fill a frame, never the whole tab.
    const BOOL frameOnly = navigationAction.targetFrame && !navigationAction.targetFrame.mainFrame;
    if ([scheme isEqualToString:@"about"] || (frameOnly && ([scheme isEqualToString:@"blob"] || [scheme isEqualToString:@"data"]))) {
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
        return;
    }
    if(!isInternal && ![scheme isEqualToString:@"https"] && ![scheme isEqualToString:@"http"]) {decisionHandler(WKNavigationActionPolicyCancel,preferences);return;}
    preferences.allowsContentJavaScript = isInternal || !self.impl->config.js_blocker_enabled;
    decisionHandler(WKNavigationActionPolicyAllow, preferences);
}

// Files the page view cannot show, and responses marked as attachments, are downloaded.
- (void)webView:(WKWebView*)webView decidePolicyForNavigationResponse:(WKNavigationResponse*)navigationResponse
    decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler {
    BOOL attachment = NO;
    if ([navigationResponse.response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSString* how = [(NSHTTPURLResponse*)navigationResponse.response valueForHTTPHeaderField:@"Content-Disposition"];
        attachment = [how.lowercaseString hasPrefix:@"attachment"];
    }
    decisionHandler((attachment || !navigationResponse.canShowMIMEType) ? WKNavigationResponsePolicyDownload : WKNavigationResponsePolicyAllow);
}

- (void)webView:(WKWebView*)webView navigationAction:(WKNavigationAction*)action didBecomeDownload:(WKDownload*)download {
    [self trackDownload:download];
}
- (void)webView:(WKWebView*)webView navigationResponse:(WKNavigationResponse*)response didBecomeDownload:(WKDownload*)download {
    [self trackDownload:download];
}

// ==================== CONTROLLER: DOWNLOADS ====================
- (void)trackDownload:(WKDownload*)download {
    auto* impl = self.impl;
    horeyeus::DownloadItemInfo item;
    item.id = impl->next_download_id++;
    item.url = download.originalRequest.URL.absoluteString.UTF8String ?: "";
    item.filename = "perow-download";
    impl->downloads.push_back(item);
    impl->active_downloads.emplace_back(item.id, download);
    download.delegate = self;
    if (@available(macOS 11.3, *)) {  // a download of an isolated or Tor tab never goes through a notification
        WKWebView* src = download.webView;
        const NSInteger vi = src ? [self indexOfTabView:src] : -1;
        if (vi >= 0 && impl->p2_tab_private(static_cast<size_t>(vi))) horeyeus::p2::g_download_private.insert(item.id);
    }
    impl->downloads_changed();
    // [fix] item 4: the "Downloading to <folder>..." toast is shown from the destination choice (p2DecideDestination)
}

- (void)download:(WKDownload*)download decideDestinationUsingResponse:(NSURLResponse*)response suggestedFilename:(NSString*)name
    completionHandler:(void (^)(NSURL*))completionHandler {
    // Safe suggested name, optional "ask where to save" panel, then the toast with the folder (port_mac_part2.inc)
    [self p2DecideDestination:download name:name completion:completionHandler];
}

- (void)finishDownload:(WKDownload*)download status:(const std::string&)status {
    auto* impl = self.impl;
    auto* d = impl->find_download(download);
    if (!d) return;  // canceled from the downloads page: already settled
    impl->refresh_download_progress();
    const bool wasCanceled = d->status == "canceled";  // the save panel was cancelled: the failure that follows keeps that
    if (!wasCanceled) d->status = status;
    if (status == "completed") d->progress = 1.0;
    const uint64_t did = d->id;
    const std::string name = d->filename, dest = d->dest_path;
    auto& running = impl->active_downloads;
    running.erase(std::remove_if(running.begin(), running.end(), [&](const auto& a) { return a.second == download; }), running.end());
    impl->downloads_changed();
    if (status == "completed") {
        [self p2DownloadFinished:dest name:name downloadId:did];  // toast with "Open", notice while the window is behind
    } else {
        horeyeus::p2::download_live_forget(did);  // a private download stays marked: download-retry refuses it
        impl->show_toast((wasCanceled ? "Download cancelled: " : "DOWNLOAD FAILED: ") + name);
    }
}
- (void)downloadDidFinish:(WKDownload*)download { [self finishDownload:download status:"completed"]; }
- (void)download:(WKDownload*)download didFailWithError:(NSError*)error resumeData:(NSData*)resumeData {
    const std::string reason = horeyeus::port::download_failure_reason(std::string(error.domain.UTF8String ?: ""), static_cast<int>(error.code),
                                                                       std::string(error.localizedDescription.UTF8String ?: ""));
    [self finishDownload:download status:std::string("failed: ") + reason];
}

// ==================== CONTROLLER: NEW WINDOWS, DIALOGS, FILE PICKER ====================
// target=_blank links and window.open() become a tab that keeps the opener's isolation and Tor state. The view must be
// built from the configuration WebKit passes, so the page keeps its link to the opener (sign-in windows need it).
- (WKWebView*)webView:(WKWebView*)webView createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
    forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features {
    auto* impl = self.impl;
    if (self.aiPanelView && webView == self.aiPanelView) {  // a link that wants a new window in the AI drop-down: a real tab
        NSURL* target = action.request.URL;
        dispatch_async(dispatch_get_main_queue(), ^{
            [self closeAiPanel];
            if (target.absoluteString.length) [self createTabWithUrl:target.absoluteString isolated:NO tor:NO];
        });
        return nil;
    }
    const size_t i = impl->index_of(webView);
    if (i >= impl->tabs.size()) return nil;
    {
        // [data] B50: "Open all in tabs" on the bookmarks page calls window.open once per bookmark. Those become background
        // tabs of this window (no pop-up windows, not subject to the pop-up setting); web and file addresses only, 50 per click.
        const std::string opener = webView.URL.absoluteString.UTF8String ?: "";
        if (horeyeus::ui_data::is_bookmarks_page_uri(opener)) {
            const std::string want = action.request.URL.absoluteString.UTF8String ?: "";
            static horeyeus::ui_data::OpenAllBurst burst;
            if (horeyeus::ui_data::open_all_address_ok(want) && burst.allow(horeyeus::p2::now_ms()))
                [self p2OpenTab:[NSString stringWithUTF8String:want.c_str()] select:NO];
            return nil;  // no new window either way
        }
    }
    bool popupsOk = impl->config.allow_popups;
    if (!impl->p2_tab_private(i)) {
        // A site with its own pop-up choice (Site settings) wins over the global switch; private tabs never have one.
        const std::string h = horeyeus::SitePrefs::host_of(webView.URL.absoluteString.UTF8String ?: "");
        const horeyeus::Perm perm = h.empty() ? horeyeus::Perm::Ask : horeyeus::g_site_prefs.permission(h, "popups");
        if (perm == horeyeus::Perm::Allow) popupsOk = true;
        else if (perm == horeyeus::Perm::Block) popupsOk = false;
    }
    if (!popupsOk && action.navigationType != WKNavigationTypeLinkActivated) {
        impl->show_toast("POP-UP BLOCKED (change it for this site in Site settings, or in Settings)");
        return nil;
    }
    const BOOL iso = impl->tab_isolated[i], tor = impl->tab_tor[i];
    WKWebView* wv = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration];
    wv.customUserAgent = webView.customUserAgent;
    [self adoptWebView:wv];
    [self addTabWithView:wv isolated:iso tor:tor];
    return wv;
}

- (void)webViewDidClose:(WKWebView*)webView {
    const size_t i = self.impl->index_of(webView);
    if (i < self.impl->tabs.size()) [self closeTabAtIndex:static_cast<NSInteger>(i)];
}

// Page dialogs always name the site, so a page cannot pass one off as the browser's own.
- (NSAlert*)pageDialog:(NSString*)message frame:(WKFrameInfo*)frame {
    NSAlert* a = [[NSAlert alloc] init];
    NSString* host = frame.securityOrigin.host;
    a.messageText = host.length ? [host stringByAppendingString:@" says"] : @"This page says";
    a.informativeText = message.length > 4000 ? [message substringToIndex:4000] : (message ?: @"");
    [a addButtonWithTitle:@"OK"];
    return a;
}
- (void)webView:(WKWebView*)webView runJavaScriptAlertPanelWithMessage:(NSString*)message initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(void))completionHandler {
    [[self pageDialog:message frame:frame] beginSheetModalForWindow:self.impl->window completionHandler:^(NSModalResponse r) { completionHandler(); }];
}
- (void)webView:(WKWebView*)webView runJavaScriptConfirmPanelWithMessage:(NSString*)message initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(BOOL))completionHandler {
    NSAlert* a = [self pageDialog:message frame:frame];
    [a addButtonWithTitle:@"Cancel"];
    [a beginSheetModalForWindow:self.impl->window completionHandler:^(NSModalResponse r) { completionHandler(r == NSAlertFirstButtonReturn); }];
}
- (void)webView:(WKWebView*)webView runJavaScriptTextInputPanelWithPrompt:(NSString*)prompt defaultText:(NSString*)defaultText
    initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(NSString*))completionHandler {
    NSAlert* a = [self pageDialog:prompt frame:frame];
    [a addButtonWithTitle:@"Cancel"];
    NSTextField* input = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 280, 24)];
    input.stringValue = defaultText ?: @"";
    a.accessoryView = input;
    [a beginSheetModalForWindow:self.impl->window completionHandler:^(NSModalResponse r) {
        completionHandler(r == NSAlertFirstButtonReturn ? input.stringValue : nil);
    }];
}
- (void)webView:(WKWebView*)webView runOpenPanelWithParameters:(WKOpenPanelParameters*)parameters initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(NSArray<NSURL*>*))completionHandler {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.allowsMultipleSelection = parameters.allowsMultipleSelection;
    panel.canChooseDirectories = parameters.allowsDirectories;
    panel.canChooseFiles = YES;
    [panel beginSheetModalForWindow:self.impl->window completionHandler:^(NSModalResponse r) { completionHandler(r == NSModalResponseOK ? panel.URLs : nil); }];
}

// Passkeys: track committed origin + navigation generation; any start / redirect / commit closes an open prompt.
- (void)webView:(WKWebView*)webView didStartProvisionalNavigation:(WKNavigation*)navigation {
    if (self.impl->passkey_bridge) self.impl->passkey_bridge->on_navigation(webView, horeyeus::passkeys::NavEvent::Started);
}

- (void)webView:(WKWebView*)webView didReceiveServerRedirectForProvisionalNavigation:(WKNavigation*)navigation {
    if (self.impl->passkey_bridge) self.impl->passkey_bridge->on_navigation(webView, horeyeus::passkeys::NavEvent::Redirected);
}

- (void)webView:(WKWebView*)webView didCommitNavigation:(WKNavigation*)navigation {
    if (self.impl->passkey_bridge) self.impl->passkey_bridge->on_navigation(webView, horeyeus::passkeys::NavEvent::Committed);
    [self.impl->reader_views removeObject:webView];  // reader mode covers one page
    self.impl->perm_drop_view(webView);  // a prompt of the old page is answered "deny" (port_mac_part0.inc)
    horeyeus::p3::on_commit(self, webView);  // port part 3: site zoom and settings, error-page mark, hidden elements
}

// ==================== CONTROLLER: TOOLBAR AND PAGE ACTIONS ====================
// An app's WKWebView has no history of its own: back leaves the app, reload restarts it.
- (void)onBack:(id)sender {
    if (self.impl->active_is_goudp()) { self.impl->navigate("perow://home/"); return; }
    [self.impl->active_view() goBack];
}
- (void)onFwd:(id)sender { if (!self.impl->active_is_goudp()) [self.impl->active_view() goForward]; }
- (void)onReload:(id)sender {
    if (self.impl->active_is_goudp()) {
        WKWebView* wv = self.impl->active_view();
        if (wv.URL) [self replaceViewAt:self.impl->active_index() withUrl:std::string(wv.URL.absoluteString.UTF8String ?: "")];
        return;
    }
    // [keys] B82: Shift+click reloads without the cache
    if (NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift) [self.impl->active_view() reloadFromOrigin];
    else [self.impl->active_view() reload];
}
- (void)onHome:(id)sender { self.impl->navigate(self.impl->config.homepage); }
- (void)onDownloads:(id)sender { self.impl->navigate("perow://downloads/"); }
- (void)onShare:(id)sender { self.impl->p0_share_menu(self, @selector(onShareCopyLink:), @selector(onShareCopyMarkdown:), @selector(onShareQr:)); }
- (void)onHistory:(id)sender { self.impl->navigate("perow://history/"); }
- (void)onBookmarks:(id)sender { self.impl->navigate("perow://bookmarks/"); }
- (void)onNotes:(id)sender { self.impl->navigate("perow://notes/"); }
- (void)onAccount:(id)sender { [self openPageTab:@"perow://settings/?tab=account" reusing:@[@"perow://settings", @"perow://extensions"]]; }
- (void)onPasskeys:(id)sender { self.impl->navigate("perow://passkeys/"); }
- (void)onSaveSite:(id)sender {
    WKWebView* wv = self.impl->active_view();
    std::string u = (wv && wv.URL.absoluteString) ? std::string([wv.URL.absoluteString UTF8String]) : "";
    std::string host = horeyeus::PrivacyManager::extract_site_host(u);
    if (host.empty()) { self.impl->show_toast("Open a website first to save its site data."); return; }
    if (self.impl->privacy.is_site_saved(host)) {
        self.impl->privacy.remove_saved_site(host);
        self.impl->show_toast("REMOVED SAVED SITE DATA: " + host);
    } else {
        self.impl->privacy.save_site_data(host, "{}");
        self.impl->show_toast("SAVED SITE DATA FOR: " + host);
    }
}
- (void)onPrint:(id)sender {
    [self printPage];
}
- (void)onNewTab:(id)sender {
    [self createTabWithUrl:[NSString stringWithUTF8String:self.impl->config.new_tab_url().c_str()] isolated:NO tor:NO];
}
- (void)onNewIsoTab:(id)sender { [self createTabWithUrl:@"perow://home/" isolated:YES tor:NO]; }
- (void)onNewTorTab:(id)sender { [self createTabWithUrl:@"perow://home/" isolated:YES tor:YES]; }
- (void)onPrivacy:(id)sender { self.impl->navigate("perow://settings/?tab=privacy"); }
- (void)onToggleBookmark:(id)sender {
    WKWebView* wv = self.impl->active_view();
    const std::string u = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    if (u.empty() || u.rfind("perow://bookmarks", 0) == 0) return;
    // An address that only differs by http/https, www., a trailing slash or a #fragment counts as the same bookmark.
    const horeyeus::PageBookmark* equiv = self.impl->bookmarks.find_equivalent(u);
    if (equiv) {
        const std::string gone = equiv->url;  // a copy: `equiv` points into the list the removal changes
        self.impl->bookmarks.remove_page(gone);
        [self forgetBookmarkIconForUrl:gone];
        auto* im = self.impl;
        auto guard = im->alive;
        im->show_toast_action("REMOVED BOOKMARK: " + gone, "Undo", [im, guard]() { if (guard && guard->load()) im->undo_bookmark_removal(); });  // [data] B94
    } else {
        const std::string t = wv.title ? std::string(wv.title.UTF8String ?: "") : std::string();
        self.impl->bookmarks.add_or_update_page(u, t.empty() ? u : t);
        self.impl->show_toast("Bookmarked: " + (t.empty() ? u : t));
        [self refreshFaviconFor:wv];  // fetches the site icon again; it is stored for the bookmark (normal tabs only)
    }
    self.impl->bookmarks_changed();
}
// Page zoom (default_zoom, 50%..250%); delta 0 resets to 100%.
- (void)applyZoomDelta:(double)delta {
    [self p2ApplyZoomDelta:delta];  // zoom of the shown tab with per-site memory; Cmd+0 returns to the default zoom
}
- (void)onZoomIn:(id)sender { [self applyZoomDelta:0.1]; }
- (void)onZoomOut:(id)sender { [self applyZoomDelta:-0.1]; }
- (void)onZoomReset:(id)sender { [self applyZoomDelta:0]; }
- (void)onIso:(id)sender { self.impl->execute_command("isolate"); }
- (void)onTor:(id)sender { self.impl->execute_command("tor"); [self rebuildTabStrip]; }  // Tor dot follows the mode
- (void)onScale:(id)sender {  // Interface size: same 85 / 100 / 125 / 150 cycle as Linux
    const int pct = static_cast<int>(std::round(self.impl->config.ui_scale * 100.0));
    const double next = (pct < 100) ? 1.00 : (pct < 120) ? 1.25 : (pct < 145) ? 1.50 : 0.85;
    self.impl->execute_command("scale " + std::to_string(next));
}
- (void)onAbout:(id)sender {
    self.impl->show_toast(std::string("PEROW ") + horeyeus::updater::kHorEyeUsVersion + " - free native browser by roman a. s. arco - horeyeus.com");
}
// Opens a page in a new tab; settings / extensions / reskins reuse a tab that already shows one (like Linux).
- (void)openPageTab:(NSString*)url reusing:(NSArray<NSString*>*)prefixes {
    auto* impl = self.impl;
    for (size_t i = 0; prefixes && i < impl->tabs.size(); ++i) {
        NSString* cur = impl->tabs[i].URL.absoluteString ?: @"";
        for (NSString* pre in prefixes) {
            if (![cur hasPrefix:pre]) continue;
            NSURL* u = [NSURL URLWithString:url];
            [impl->tab_view selectTabViewItemAtIndex:static_cast<NSInteger>(i)];
            if (u) [impl->tabs[i] loadRequest:[NSURLRequest requestWithURL:u]];
            if (impl->url_field) [impl->url_field setStringValue:url];
            [self rebuildTabStrip];
            impl->update_toolbar_state();
            return;
        }
    }
    [self createTabWithUrl:url isolated:NO tor:NO];
}
// Menu items that just open a page carry its address in representedObject.
- (void)onOpenPage:(NSMenuItem*)sender {
    NSString* url = [sender.representedObject isKindOfClass:[NSString class]] ? (NSString*)sender.representedObject : nil;
    if (!url) return;
    NSArray<NSString*>* reuse = nil;
    if ([url hasPrefix:@"perow://settings"] || [url hasPrefix:@"perow://extensions"]) reuse = @[@"perow://settings", @"perow://extensions"];
    else if ([url hasPrefix:@"perow://reskins"]) reuse = @[@"perow://reskins"];
    [self openPageTab:url reusing:reuse];
}
- (void)onJs:(id)sender { self.impl->execute_command("js"); }
- (void)onSettings:(id)sender { self.impl->navigate("perow://settings/"); }
- (void)onAi:(id)sender { [self toggleAiPanel]; }
- (void)onThemes:(id)sender { self.impl->navigate("perow://settings/?tab=themes"); }
- (void)onExtensions:(id)sender { self.impl->navigate("perow://extensions/"); }
- (void)onReskin:(NSMenuItem*)sender {
    const auto& list = horeyeus::beta::presets();
    if (sender.tag >= 0 && static_cast<size_t>(sender.tag) < list.size()) self.impl->switch_reskin(list[static_cast<size_t>(sender.tag)].id);
}
- (void)onChooseReskins:(id)sender { self.impl->navigate("perow://reskins/"); }
// ==================== CONTROLLER: READING LIST AND SCREENSHOTS ====================
// Ctrl+Shift+D: the page goes on the reading list (perow://reading). Not for isolated or Tor tabs.
- (void)saveCurrentToReadingList {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    const size_t cur = impl->active_index();
    NSString* u = wv.URL.absoluteString;
    if (!wv || !u.length || cur >= impl->tabs.size()) return;
    if (impl->tab_isolated[cur] || impl->tab_tor[cur] || impl->config.tor_whole_browser) {
        impl->show_toast("The reading list is not used in Tor and isolated tabs.");
        return;
    }
    const std::string url = u.UTF8String ?: "", title = wv.title.length ? std::string(wv.title.UTF8String ?: "") : std::string();
    switch (impl->reading.add(url, title)) {
        case horeyeus::ReadingList::AddResult::Added: impl->show_toast("Saved to reading list"); impl->p0_reading_after_add(wv, url); break;
        case horeyeus::ReadingList::AddResult::Already: impl->show_toast("Already in reading list"); break;
        case horeyeus::ReadingList::AddResult::Full: impl->show_toast("Reading list is full (500). Remove some items first."); break;
        case horeyeus::ReadingList::AddResult::Rejected: impl->show_toast("Only web pages (http or https) can go on the reading list."); break;
    }
}

// Ctrl+Shift+S (visible part) / Ctrl+Alt+S (whole page): a PNG in the downloads folder, and on the clipboard when it is
// not huge. WKWebView renders the snapshot itself (takeSnapshotWithConfiguration:, macOS 10.13+). Pages that show
// passwords or passkeys are never written to a picture. The address is copied up front, so a tab closed while
// WebKit renders only makes the snapshot fail, never touches a freed view.
- (void)takeScreenshotFull:(BOOL)full {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    const size_t cur = impl->active_index();
    if (!wv || cur >= impl->tabs.size() || (cur < impl->tab_goudp.size() && impl->tab_goudp[cur])) return;
    const std::string url = wv.URL.absoluteString.UTF8String ?: "";
    if (horeyeus::port::screenshot_blocked_for(url)) {
        impl->show_toast("No screenshots of pages that show passwords or passkeys.");
        return;
    }
    impl->show_toast(full ? "Taking a screenshot of the whole page..." : "Taking a screenshot...");
    __weak WKWebView* weakView = wv;
    auto guard = impl->alive;
    HoreyeusBaseMacController* me = self;
    auto snap = ^(NSRect rect) {
        WKWebView* v = weakView;
        if (!guard->load() || !v) return;
        WKSnapshotConfiguration* conf = [[WKSnapshotConfiguration alloc] init];
        if (!NSIsEmptyRect(rect)) conf.rect = NSRectToCGRect(rect);
        conf.afterScreenUpdates = YES;
        [v takeSnapshotWithConfiguration:conf completionHandler:^(NSImage* image, NSError* error) {
            if (!guard->load()) return;
            auto* im = me.impl;
            if (!image || error) { im->show_toast("Screenshot failed: the page could not be captured."); return; }
            NSBitmapImageRep* rep = nil;
            for (NSImageRep* r in image.representations)
                if ([r isKindOfClass:[NSBitmapImageRep class]]) { rep = (NSBitmapImageRep*)r; break; }
            if (!rep) {
                NSData* tiff = image.TIFFRepresentation;
                rep = tiff ? [[NSBitmapImageRep alloc] initWithData:tiff] : nil;
            }
            const NSInteger pw = rep ? rep.pixelsWide : 0, ph = rep ? rep.pixelsHigh : 0;
            if (pw <= 0 || ph <= 0 || ph > 32000) {
                im->show_toast(ph > 32000 ? "Screenshot failed: the page is too tall. Use the visible-page screenshot." : "Screenshot failed: the page is empty.");
                return;
            }
            std::time_t now = std::time(nullptr);
            std::tm tmv{};
            horeyeus::platform::local_time_safe(now, tmv);
            const fs::path dest = horeyeus::port::unique_download_path(im->config.download_folder(horeyeus::platform::downloads_dir()),
                                                                       horeyeus::port::screenshot_file_name(url, tmv));
            NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            NSString* path = [NSString stringWithUTF8String:dest.string().c_str()];
            const BOOL saved = png && path && [png writeToFile:path atomically:YES];
            if (saved && ph <= 8000) {  // very tall pages stay file-only: the clipboard would hold a full copy
                NSPasteboard* pb = [NSPasteboard generalPasteboard];
                [pb clearContents];
                [pb writeObjects:@[image]];
            }
            im->show_toast(saved ? "Screenshot saved: " + dest.filename().string() : "Screenshot failed: could not write " + dest.string());
        }];
    };
    if (!full) { snap(NSZeroRect); return; }
    // Whole page: the document's size decides the rectangle to render.
    [wv evaluateJavaScript:@"(function(){var d=document.documentElement,b=document.body;return Math.ceil(Math.max(d.scrollWidth,b?b.scrollWidth:0))+','+Math.ceil(Math.max(d.scrollHeight,b?b.scrollHeight:0));})()"
         completionHandler:^(id result, NSError* error) {
        double w = 0, h = 0;
        if ([result isKindOfClass:[NSString class]]) sscanf([(NSString*)result UTF8String], "%lf,%lf", &w, &h);
        if (w < 1 || h < 1) { me.impl->show_toast("Screenshot failed: the page is empty."); return; }
        if (h > 32000) { me.impl->show_toast("Screenshot failed: the page is too tall. Use the visible-page screenshot."); return; }
        snap(NSMakeRect(0, 0, w, h));
    }];
}

// ==================== CONTROLLER: BOOKMARK ICONS ====================
// An icon is stored only for a normal tab (never Tor, isolated or goudp) on a site that has a bookmark, and not again
// while the saved file is younger than a week. Only PNG files up to 128 px are kept (favicon_cache.hpp).

- (void)saveBookmarkIconData:(NSData*)data forUrl:(NSString*)urlStr {
    auto* impl = self.impl;
    const std::string url = urlStr.UTF8String ?: "";
    const std::string host = horeyeus::favicon_cache::host_of(url);
    if (host.empty() || impl->config.tor_whole_browser) return;
    bool bookmarked = false;
    for (const auto& b : impl->bookmarks.page_bookmarks())
        if (horeyeus::favicon_cache::host_of(b.url) == host) { bookmarked = true; break; }
    if (!bookmarked) return;
    const std::string root = impl->bookmarks.storage_dir();
    if (horeyeus::favicon_cache::fresh(root, host)) return;
    std::error_code ec;
    fs::create_directories(horeyeus::favicon_cache::dir_of(root), ec);
    const std::string tmp = horeyeus::favicon_cache::temp_path_for(root, host).string();
    if (tmp.empty()) return;
    if (!hy_icon_data_to_png(data, tmp) || !horeyeus::favicon_cache::commit(root, host)) { fs::remove(tmp, ec); return; }
    [self rebuildBookmarksBar];  // the bar shows the new icon at once
}

// After a removal: the icon goes when no other bookmark is on the same host.
- (void)forgetBookmarkIconForUrl:(const std::string&)url {
    auto* impl = self.impl;
    const std::string host = horeyeus::favicon_cache::host_of(url);
    if (host.empty()) return;
    for (const auto& b : impl->bookmarks.page_bookmarks())
        if (horeyeus::favicon_cache::host_of(b.url) == host) return;
    horeyeus::favicon_cache::remove(impl->bookmarks.storage_dir(), host);
}

// Starts downloads for bookmarked hosts without an icon. Rules (favicon_cache::fetch_host): never in whole-browser Tor
// mode, never for hosts with a "tor" or "iso" site rule, only public http(s) names. Privacy: requests go only to
// sites the user bookmarked. A host is tried once per run, and not again for a week after a failure (failed.tsv).
- (void)fetchMissingBookmarkIcons {
    auto* impl = self.impl;
    if (impl->config.tor_whole_browser) return;
    const std::string root = impl->bookmarks.storage_dir();
    const long long now = static_cast<long long>(std::time(nullptr));
    const horeyeus::favicon_cache::Failures failed = horeyeus::favicon_cache::read_failures(root);
    for (const auto& b : impl->bookmarks.page_bookmarks()) {
        const std::string plain = horeyeus::favicon_cache::host_of(b.url);
        if (plain.empty()) continue;
        // A rule for www.example.com also covers a bookmark that host_of() shows as example.com.
        const std::string mode = impl->site_rules.mode_for("www." + plain);
        const std::string host = horeyeus::favicon_cache::fetch_host(b.url, impl->config.tor_whole_browser, mode);
        if (host.empty() || impl->icon_fetch_tried.count(host) || horeyeus::favicon_cache::has(root, host) ||
            horeyeus::favicon_cache::recently_failed(failed, host, now))
            continue;
        impl->icon_fetch_tried.insert(host);
        impl->icon_fetch_queue.push_back(host);
    }
    [self pumpIconFetches];
}

- (void)pumpIconFetches {
    auto* impl = self.impl;
    while (impl->icon_fetch_running < 3 && !impl->icon_fetch_queue.empty()) {
        const std::string host = impl->icon_fetch_queue.front();
        impl->icon_fetch_queue.pop_front();
        ++impl->icon_fetch_running;
        auto guard = impl->alive;
        const std::string ua = impl->build_user_agent();
        __weak HoreyeusBaseMacController* weakSelf = self;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            auto res = std::make_shared<horeyeus::favicon_fetch::Result>(horeyeus::favicon_fetch::fetch_icon(host, ua));  // blocking (curl)
            dispatch_async(dispatch_get_main_queue(), ^{
                HoreyeusBaseMacController* me = weakSelf;
                if (!guard->load() || !me || !me.impl) return;
                [me finishIconFetch:host outcome:static_cast<int>(res->outcome) bytes:res->bytes];
            });
        });
    }
}

// On the main thread: stores a fetched icon (decoded and re-saved as PNG, then the normal commit checks) or remembers
// the failure. An icon the visited page already saved is never overwritten by a fetched one.
- (void)finishIconFetch:(const std::string&)host outcome:(int)outcomeInt bytes:(const std::string&)bytes {
    auto* impl = self.impl;
    if (impl->icon_fetch_running > 0) --impl->icon_fetch_running;
    const auto outcome = static_cast<horeyeus::favicon_fetch::Outcome>(outcomeInt);
    const std::string root = impl->bookmarks.storage_dir();
    const long long now = static_cast<long long>(std::time(nullptr));
    bool still = false;
    for (const auto& b : impl->bookmarks.page_bookmarks())
        if (horeyeus::favicon_cache::host_of(b.url) == host) { still = true; break; }
    if (still && !impl->config.tor_whole_browser) {
        if (outcome == horeyeus::favicon_fetch::Outcome::Icon) {
            if (!horeyeus::favicon_cache::has(root, host)) {
                std::error_code ec;
                fs::create_directories(horeyeus::favicon_cache::dir_of(root), ec);
                const std::string tmp = horeyeus::favicon_cache::temp_path_for(root, host).string();
                NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
                if (!tmp.empty() && hy_icon_data_to_png(data, tmp) && horeyeus::favicon_cache::commit(root, host)) {
                    horeyeus::favicon_cache::clear_failure(root, host);
                    [self rebuildBookmarksBar];  // the bar shows the new icon at once; open pages are not reloaded
                } else {
                    if (!tmp.empty()) fs::remove(tmp, ec);
                    horeyeus::favicon_cache::note_failure(root, host, now);
                }
            }
        } else if (outcome == horeyeus::favicon_fetch::Outcome::Failed) {
            horeyeus::favicon_cache::note_failure(root, host, now);
        }
    }
    [self pumpIconFetches];
}

// ==================== CONTROLLER: BOOKMARKS BAR ====================
// The row under the toolbar (Ctrl+Shift+B). Buttons leave the row from the end when the window is narrow (the stack
// view measures the width, like the toolbar); the » button lists what is not shown.
- (void)rebuildBookmarksBar {
    auto* impl = self.impl;
    NSStackView* st = impl->bm_stack;
    if (!st) return;
    for (NSView* v in [st.arrangedSubviews copy]) { [st removeArrangedSubview:v]; [v removeFromSuperview]; }
    if (impl->config.bookmarks_bar_mode_effective() == "never") return;  // built when the bar is shown (apply_bookmarks_bar)
    const horeyeus::ThemePalette p = impl->config.palette();
    NSColor* fg = horeyeus::hy_color(p.fg);
    const double sc = std::clamp(impl->config.ui_scale, 0.75, 2.0);
    NSFont* font = [NSFont fontWithName:@"Inter" size:12 * sc] ?: [NSFont systemFontOfSize:12 * sc];
    const auto& all = impl->bookmarks.page_bookmarks();
    if (all.empty()) {
        NSTextField* empty = [NSTextField labelWithString:@"Bookmark a page with Ctrl+D and it shows up here"];
        empty.font = font;
        empty.textColor = horeyeus::hy_color(p.muted);
        [st addArrangedSubview:empty];
        return;
    }
    constexpr size_t kMaxButtons = 60;  // the rest only exist in the overflow list
    const std::string root = impl->bookmarks.storage_dir();
    for (size_t i = 0; i < all.size() && i < kMaxButtons; ++i) {
        const auto& bm = all[i];
        std::string title = bm.title;
        if (title.empty()) { title = horeyeus::favicon_cache::host_of(bm.url); if (title.empty()) title = bm.url; }
        NSButton* b = [NSButton buttonWithTitle:@"" target:self action:@selector(onBookmarkBarClick:)];
        b.bordered = NO;
        b.tag = static_cast<NSInteger>(i);
        b.toolTip = [NSString stringWithUTF8String:bm.url.c_str()];
        b.lineBreakMode = NSLineBreakByTruncatingTail;
        NSMutableParagraphStyle* ps = [[NSMutableParagraphStyle alloc] init];
        ps.lineBreakMode = NSLineBreakByTruncatingTail;
        b.attributedTitle = [[NSAttributedString alloc] initWithString:[NSString stringWithUTF8String:title.c_str()] ?: @""
                                                            attributes:@{NSFontAttributeName: font, NSForegroundColorAttributeName: fg,
                                                                         NSParagraphStyleAttributeName: ps}];
        NSImage* icon = nil;
        const std::string host = horeyeus::favicon_cache::host_of(bm.url);
        if (!host.empty() && horeyeus::favicon_cache::has(root, host)) {
            const std::string path = horeyeus::favicon_cache::path_for(root, host).string();
            icon = [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:path.c_str()]];
        }
        if (!icon) icon = horeyeus::hy_symbol(@"globe", @"Bookmark", 13);
        if (icon) {
            icon.size = NSMakeSize(16 * sc, 16 * sc);
            b.image = icon;
            b.imagePosition = NSImageLeft;
            b.imageScaling = NSImageScaleProportionallyDown;
            if (!horeyeus::favicon_cache::has(root, host)) b.contentTintColor = fg;
        }
        [b.widthAnchor constraintLessThanOrEqualToConstant:std::round(190 * sc)].active = YES;
        [st addArrangedSubview:b];
        [st setVisibilityPriority:static_cast<float>(900 - static_cast<int>(i)) forView:b];  // the last ones go first
    }
    NSButton* more = [NSButton buttonWithTitle:@"\xC2\xBB" target:self action:@selector(onBookmarkBarMore:)];
    more.bordered = NO;
    more.tag = -1;
    more.toolTip = @"More bookmarks";
    more.font = font;
    [st addArrangedSubview:more];
    [st setVisibilityPriority:NSStackViewVisibilityPriorityMustHold forView:more];
}

- (void)openBookmarkAtIndex:(NSInteger)idx newTab:(BOOL)newTab {
    auto* impl = self.impl;
    const auto& all = impl->bookmarks.page_bookmarks();
    if (idx < 0 || static_cast<size_t>(idx) >= all.size()) return;
    const std::string url = all[static_cast<size_t>(idx)].url;
    if (newTab) [self createTabWithUrl:[NSString stringWithUTF8String:url.c_str()] isolated:NO tor:NO];
    else impl->navigate(url);
}
- (void)onBookmarkBarClick:(NSButton*)sender {
    const BOOL cmd = (NSApp.currentEvent.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0;
    if (cmd) {  // [tabs] B72: Ctrl/Cmd+click (middle click on Linux) opens it in a tab behind the current one
        const auto& all = self.impl->bookmarks.page_bookmarks();
        if (sender.tag >= 0 && static_cast<size_t>(sender.tag) < all.size()) {
            const std::string url = horeyeus::normalize_input_url(all[static_cast<size_t>(sender.tag)].url, self.impl->config);
            [self p2OpenTab:[NSString stringWithUTF8String:url.c_str()] select:NO];
        }
        return;
    }
    [self openBookmarkAtIndex:sender.tag newTab:NO];
}
- (void)onBookmarkMenuPick:(NSMenuItem*)it {  // by address: the list can change while the menu is open
    if ([it.representedObject isKindOfClass:[NSString class]]) self.impl->navigate(((NSString*)it.representedObject).UTF8String ?: "");
}
- (void)onBookmarkBarMore:(NSButton*)sender {
    auto* impl = self.impl;
    NSStackView* st = impl->bm_stack;
    NSMutableArray<NSNumber*>* hidden = [NSMutableArray array];
    [st layoutSubtreeIfNeeded];
    for (NSView* v in st.detachedViews)
        if ([v isKindOfClass:[NSButton class]] && ((NSButton*)v).tag >= 0) [hidden addObject:@(((NSButton*)v).tag)];
    const auto& all = impl->bookmarks.page_bookmarks();
    NSMutableArray<NSNumber*>* list = hidden;
    for (size_t i = 60; i < all.size(); ++i) [list addObject:@(i)];  // those past the button limit are always listed
    if (list.count == 0) for (size_t i = 0; i < all.size(); ++i) [list addObject:@(i)];
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Bookmarks"];
    for (NSNumber* n in [list sortedArrayUsingSelector:@selector(compare:)]) {
        const auto& bm = all[n.unsignedLongValue];
        std::string title = bm.title.empty() ? bm.url : bm.title;
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:title.c_str()] ?: @""
                                                    action:@selector(onBookmarkMenuPick:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = [NSString stringWithUTF8String:bm.url.c_str()];
        it.toolTip = [NSString stringWithUTF8String:bm.url.c_str()];
        [m addItem:it];
    }
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, sender.bounds.size.height + 2) inView:sender];
}

// ==================== CONTROLLER: AI DROP-DOWN PANEL ====================
// The AI button opens the AI page in a popover under it (ai_panel.hpp) instead of a tab. One web view for the whole
// session: closing the panel never stops an answer (the AI service runs on its own) and reopening shows the
// conversation where it was. The view has the same set-up as an internal tab ("horeyeus" bridge, passkey shim, boot
// scripts) but only its ai_* messages are accepted, and its links never navigate inside it.
- (NSUInteger)aiPanelPageKey {
    return std::hash<std::string>{}(horeyeus::build_ai_page_html(self.impl->config, true) + self.impl->config.ui_language);
}
- (void)ensureAiPanelView {
    if (self.aiPanelView) return;
    WKWebView* wv = [self makeWebViewIsolated:NO tor:NO];
    wv.pageZoom = std::clamp(self.impl->config.ui_scale, 0.5, 3.0);
    self.aiPanelView = wv;
    self.aiPanelKey = [self aiPanelPageKey];
    NSURL* u = [NSURL URLWithString:[NSString stringWithUTF8String:horeyeus::ai_panel::kPanelUrl]];
    if (u) [wv loadRequest:[NSURLRequest requestWithURL:u]];
}
// The panel page has its colours, language and scale baked in: load it again when one of them changed.
- (void)refreshAiPanelIfStale {
    if (!self.aiPanelView) return;
    self.aiPanelView.pageZoom = std::clamp(self.impl->config.ui_scale, 0.5, 3.0);
    const NSUInteger key = [self aiPanelPageKey];
    if (key == self.aiPanelKey) return;
    self.aiPanelKey = key;
    [self.aiPanelView reload];
}
- (void)closeAiPanel {
    if (self.aiPopover.shown) [self.aiPopover close];
}
- (void)popoverDidClose:(NSNotification*)notification {
    self.aiPanelClosedAt = [NSDate timeIntervalSinceReferenceDate];
}
- (void)toggleAiPanel {
    // A click on the AI button while the popover is open first dismisses it (click outside), so that click counts as
    // "close" and must not open it again.
    if (self.aiPopover.shown) { [self closeAiPanel]; return; }
    if (self.aiPanelClosedAt > 0 && [NSDate timeIntervalSinceReferenceDate] - self.aiPanelClosedAt < 0.25) return;
    [self openAiPanel];
}
- (void)openAiPanel {
    auto* impl = self.impl;
    if (!impl->window) return;
    [self closePalette];
    [self ensureAiPanelView];
    // Under the AI button; when the toolbar is narrow and hides it, under the menu button or the address bar.
    NSStackView* bar = (NSStackView*)impl->top_bar;
    auto usable = [&](NSView* v) { return v && v.window == impl->window && !v.hidden && ![bar.detachedViews containsObject:v]; };
    NSView* anchor = nil;
    const auto& bb = impl->bar_buttons;
    for (NSView* cand : {bb.size() > 9 ? (NSView*)bb[9] : (NSView*)nil, bb.size() > 11 ? (NSView*)bb[11] : (NSView*)nil,
                         impl->url_box ? impl->url_box : (NSView*)impl->url_field}) {
        if (usable(cand)) { anchor = cand; break; }
    }
    if (!anchor) return;
    const NSRect inWindow = [anchor convertRect:anchor.bounds toView:nil];
    const NSRect content = impl->window.contentView.bounds;
    const int toolbarBottom = static_cast<int>(std::lround(NSHeight(content) - NSMinY(inWindow)));
    const horeyeus::ai_panel::Size sz = horeyeus::ai_panel::clamp_size(impl->config.ui_scale, static_cast<int>(NSWidth(content)),
                                                                       static_cast<int>(NSHeight(content)), toolbarBottom);
    if (!self.aiPopover) {
        NSPopover* pop = [[NSPopover alloc] init];
        pop.behavior = NSPopoverBehaviorTransient;  // a click outside and Esc close it
        pop.delegate = self;
        NSViewController* vc = [[NSViewController alloc] init];
        vc.view = self.aiPanelView;
        pop.contentViewController = vc;
        self.aiPopover = pop;
    }
    self.aiPopover.animates = !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    self.aiPopover.contentSize = NSMakeSize(sz.w, sz.h);
    // Same context as the AI tab: the page the user was on is what "Research this page" refers to (BridgeHost::last_page).
    [self refreshAiPanelIfStale];
    [self.aiPopover showRelativeToRect:anchor.bounds ofView:anchor preferredEdge:NSRectEdgeMinY];
    [self.aiPopover.contentViewController.view.window makeFirstResponder:self.aiPanelView];
    if (impl->ai_bridge) {  // the page shows the conversation as it is right now
        NSString* js = [NSString stringWithUTF8String:impl->ai_bridge->status_js(true).c_str()];
        if (js) [self.aiPanelView evaluateJavaScript:js completionHandler:nil];
    }
}

// ==================== CONTROLLER: QUICK FIND PALETTE ====================
// Ctrl/Cmd+K: a sheet over the window with a search field and a ranked list of open tabs, actions, bookmarks and
// visited pages (command_palette.hpp ranks; the address bar's suggest_combined supplies the bookmarks and history, so
// the same privacy rules apply). Prefixes: > actions  @ tabs  * bookmarks  # history. Enter runs the row (Cmd+Enter in
// a new tab), Esc and the shortcut again close it.
- (void)togglePalette {
    auto* impl = self.impl;
    if (self.palettePanel) { [self closePalette]; return; }
    if (!impl->window || impl->window.attachedSheet) return;
    [self closeAiPanel];
    const horeyeus::ThemePalette p = impl->config.palette();
    const CGFloat width = std::round(560 * std::clamp(impl->config.ui_scale, 0.75, 1.5));
    NSPanel* panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, width, 420) styleMask:NSWindowStyleMaskTitled
                                                  backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed = NO;
    panel.appearance = impl->window.appearance;
    panel.backgroundColor = horeyeus::hy_color(p.bar);
    NSView* content = panel.contentView;

    NSTextField* field = [[NSTextField alloc] initWithFrame:NSZeroRect];
    field.translatesAutoresizingMaskIntoConstraints = NO;
    field.placeholderString = @"Find tabs, actions, bookmarks and history";
    field.font = [NSFont systemFontOfSize:16];
    field.textColor = horeyeus::hy_color(p.fg);
    field.focusRingType = NSFocusRingTypeNone;
    field.delegate = self;
    NSTextField* hint = [NSTextField labelWithString:@"Prefix:  > actions    @ tabs    * bookmarks    # history"];
    hint.translatesAutoresizingMaskIntoConstraints = NO;
    hint.textColor = horeyeus::hy_color(p.muted);
    hint.font = [NSFont systemFontOfSize:12];
    NSTableView* table = [[NSTableView alloc] initWithFrame:NSZeroRect];
    NSTableColumn* col = [[NSTableColumn alloc] initWithIdentifier:@"row"];
    col.resizingMask = NSTableColumnAutoresizingMask;
    [table addTableColumn:col];
    table.headerView = nil;
    table.rowHeight = 30;
    table.backgroundColor = horeyeus::hy_color(p.bar);
    table.usesAlternatingRowBackgroundColors = NO;
    table.intercellSpacing = NSMakeSize(0, 2);
    table.dataSource = self;
    table.delegate = self;
    table.target = self;
    table.action = @selector(onPaletteClick:);
    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.documentView = table;
    scroll.hasVerticalScroller = YES;
    scroll.drawsBackground = NO;
    [content addSubview:field];
    [content addSubview:hint];
    [content addSubview:scroll];
    [NSLayoutConstraint activateConstraints:@[
        [field.topAnchor constraintEqualToAnchor:content.topAnchor constant:14],
        [field.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:14],
        [field.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-14],
        [hint.topAnchor constraintEqualToAnchor:field.bottomAnchor constant:6],
        [hint.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:16],
        [hint.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-14],
        [scroll.topAnchor constraintEqualToAnchor:hint.bottomAnchor constant:6],
        [scroll.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:8],
        [scroll.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-8],
        [scroll.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-10],
        [scroll.heightAnchor constraintEqualToConstant:std::round(300 * std::clamp(impl->config.ui_scale, 0.75, 1.5))],
    ]];
    self.palettePanel = panel;
    self.paletteField = field;
    self.paletteTable = table;
    self.paletteHint = hint;
    [self paletteRefill];
    [impl->window beginSheet:panel completionHandler:^(NSModalResponse r) {}];
    [panel makeFirstResponder:field];
}

- (void)closePalette {
    NSPanel* panel = self.palettePanel;
    if (!panel) return;
    gP2TabSearch = NO;
    self.palettePanel = nil;
    self.paletteField = nil;
    self.paletteTable = nil;
    self.paletteHint = nil;
    self.impl->palette_rows.clear();
    if (panel.sheetParent) [panel.sheetParent endSheet:panel];
    [panel orderOut:nil];
}

- (void)paletteRefill {
    if ([self p2TabSearchRefill]) return;  // tab search (Cmd+Shift+E): the open tabs only, ranked
    namespace pal = horeyeus::palette;
    using Row = horeyeus::BrowserApp::Impl::PaletteRow;
    auto* impl = self.impl;
    const std::string raw = self.paletteField.stringValue.UTF8String ?: "";
    const pal::Query q = pal::parse_query(raw);
    const bool all = q.filter == pal::Filter::All;
    std::vector<Row> cand;
    std::vector<pal::Item> items;
    auto add = [&](Row r, int floor = 0) {
        items.push_back({r.label, r.detail, floor});
        cand.push_back(std::move(r));
    };
    // Address as shown in the list: no scheme, no "www.", no trailing slash (same as the address-bar suggestions).
    auto pretty = [](const std::string& url) {
        if (!horeyeus::is_history_web_url(url)) return url;
        std::string t = horeyeus::suggest_url_key(url);
        if (!t.empty() && t.back() == '/') t.pop_back();
        return t.empty() ? url : t;
    };
    // 1. Open tabs (source order = tab order).
    if (all || q.filter == pal::Filter::Tabs) {
        for (WKWebView* wv : impl->tabs) {
            Row r;
            r.kind = 0;
            r.view = wv;
            r.detail = wv.URL.absoluteString.UTF8String ?: "";
            r.label = wv.title.length ? std::string(wv.title.UTF8String ?: "") : r.detail;
            add(std::move(r));
        }
    }
    // 2. Actions: the rebindable ones from keybinds.hpp (through runAction, the shortcut dispatcher) and a few page
    // commands without a shortcut. The most useful first, so an empty query shows those after the tabs.
    if (all || q.filter == pal::Filter::Actions) {
        auto bound = [&](const std::string& id) {
            const horeyeus::keybinds::Action* a = horeyeus::keybinds::find_action(id);
            if (!a) return;
            Row r;
            r.kind = 1;
            r.label = a->label;
            const auto list = impl->keymap.combos(id);
            r.shortcut = list.empty() ? std::string() : horeyeus::keybinds::display(list.front());
            r.action = id;
            add(std::move(r));
        };
        auto extra = [&](const std::string& label, const std::string& action) {
            Row r;
            r.kind = 1;
            r.label = label;
            r.action = action;
            add(std::move(r));
        };
        static const char* kFirst[] = {"new_tab", "new_iso_tab", "reopen_tab", "bookmark", "history", "downloads", "settings",
                                       "find", "focus_url", "tab_switcher"};
        for (const char* id : kFirst) bound(id);
        extra("Bookmarks page", "page:perow://bookmarks/");
        extra("Notes", "page:perow://notes/");
        extra("Reader mode", "x:reader");
        extra("Extensions", "page:perow://extensions/");
        extra("Clear browsing data", "page:perow://settings/?tab=privacy");
        for (const auto& a : horeyeus::keybinds::actions()) {
            const std::string id = a.id;
            if (id == "palette") continue;  // this very window
            if (std::find(std::begin(kFirst), std::end(kFirst), id) != std::end(kFirst)) continue;
            bound(id);
        }
        extra("Duplicate tab", "x:duplicate");
        extra("Share page", "x:share");
        extra("Reading list", "page:perow://reading/");
        extra("Passkeys", "page:perow://passkeys/");
        extra("Check for updates", "x:updates");
    }
    // 3. Bookmarks and visited pages: the same sources and ranking the address bar uses (suggest_combined over the
    // history and the bookmarks), so the existing privacy rules apply unchanged.
    const bool wantMarks = all || q.filter == pal::Filter::Bookmarks;
    const bool wantPages = all || q.filter == pal::Filter::History;
    if (wantMarks || wantPages) {
        if (q.text.empty()) {
            // Only reachable with a prefix: show the newest entries.
            std::set<std::string> seen;
            if (wantMarks && !all) {
                const auto& marks = impl->bookmarks.page_bookmarks();
                for (size_t i = marks.size(); i-- > 0 && cand.size() < pal::kMaxResults;) {
                    if (!horeyeus::is_history_web_url(marks[i].url) || !seen.insert(marks[i].url).second) continue;
                    Row r;
                    r.kind = 2;
                    r.label = marks[i].title.empty() ? pretty(marks[i].url) : marks[i].title;
                    r.detail = marks[i].url;
                    add(std::move(r));
                }
            }
            if (wantPages && !all) {
                const auto& hist = impl->privacy.history();
                for (size_t i = hist.size(); i-- > 0 && cand.size() < pal::kMaxResults;) {
                    if (!horeyeus::is_history_web_url(hist[i]) || !horeyeus::search_query_from_url(hist[i]).empty() || !seen.insert(hist[i]).second) continue;
                    Row r;
                    r.kind = 3;
                    r.label = pretty(hist[i]);
                    r.detail = hist[i];
                    add(std::move(r));
                }
            }
        } else {
            std::vector<horeyeus::SuggestBookmark> marks;
            for (const auto& b : impl->bookmarks.page_bookmarks()) marks.push_back(horeyeus::SuggestBookmark{b.url, b.title});
            for (const horeyeus::Suggestion& s : horeyeus::suggest_combined(impl->privacy.history(), marks, q.text, all ? 16 : 40)) {
                Row r;
                if (s.kind == horeyeus::SuggestKind::Bookmark && wantMarks) {
                    r.kind = 2;
                    r.label = horeyeus::is_history_web_url(s.label) ? pretty(s.label) : s.label;
                } else if (s.kind == horeyeus::SuggestKind::Page && wantPages) {
                    r.kind = 3;
                    r.label = pretty(s.value);
                } else {
                    continue;  // past searches and recommended searches are not pages
                }
                r.detail = s.value;
                add(std::move(r), 300);  // already ranked by the address-bar rules: keep it listed
            }
        }
    }
    std::vector<Row> rows;
    for (size_t i : pal::rank(items, q.text)) rows.push_back(cand[i]);
    // 4. The last row always searches the web with what was typed (same path as the address bar).
    if (all && !q.text.empty()) {
        Row r;
        r.kind = 4;
        r.label = "Search the web for \"" + q.text + "\"";
        r.detail = q.text;
        rows.push_back(std::move(r));
    }
    impl->palette_rows = std::move(rows);
    self.paletteHint.stringValue = raw.empty() ? @"Prefix:  > actions    @ tabs    * bookmarks    # history"
                                               : (impl->palette_rows.empty() ? @"No matches" : @"");
    [self.paletteTable reloadData];
    if (!impl->palette_rows.empty()) {
        [self.paletteTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [self.paletteTable scrollRowToVisible:0];
    }
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView {
    return tableView == self.paletteTable ? static_cast<NSInteger>(self.impl->palette_rows.size()) : 0;
}
- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)tableColumn row:(NSInteger)row {
    auto* impl = self.impl;
    if (tableView != self.paletteTable || row < 0 || static_cast<size_t>(row) >= impl->palette_rows.size()) return nil;
    const auto& r = impl->palette_rows[static_cast<size_t>(row)];
    const horeyeus::ThemePalette p = impl->config.palette();
    auto label = [&](const std::string& text, NSColor* color, CGFloat size) {
        NSTextField* t = [NSTextField labelWithString:[NSString stringWithUTF8String:text.c_str()] ?: @""];
        t.textColor = color;
        t.font = [NSFont systemFontOfSize:size];
        t.lineBreakMode = NSLineBreakByTruncatingTail;
        [t setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        return t;
    };
    static const char* const kKinds[] = {"Tab", "Action", "Bookmark", "History", "Web"};
    NSStackView* rowView = [[NSStackView alloc] initWithFrame:NSZeroRect];
    rowView.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    rowView.spacing = 10;
    rowView.edgeInsets = NSEdgeInsetsMake(0, 10, 0, 10);
    NSTextField* title = label(r.label, horeyeus::hy_color(p.fg), 14);
    [title setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [rowView addArrangedSubview:title];
    if (!r.shortcut.empty()) [rowView addArrangedSubview:label(r.shortcut, horeyeus::hy_color(p.muted), 12)];
    else if (r.kind == 0 || r.kind == 2) {  // the address, muted, between the title and the kind
        std::string d = r.detail;
        if (horeyeus::is_history_web_url(d)) {
            d = horeyeus::suggest_url_key(d);
            if (!d.empty() && d.back() == '/') d.pop_back();
        }
        NSTextField* url = label(d, horeyeus::hy_color(p.muted), 12);
        [url.widthAnchor constraintLessThanOrEqualToConstant:230].active = YES;
        [rowView addArrangedSubview:url];
    }
    [rowView addArrangedSubview:label(kKinds[std::clamp(r.kind, 0, 4)], horeyeus::hy_color(p.muted), 12)];
    return rowView;
}
- (void)onPaletteClick:(id)sender { [self paletteRun:self.paletteTable.clickedRow newTab:NO]; }

// Keys of the open palette. YES = handled here; everything else (typing, Cmd+A, ...) reaches the field.
- (BOOL)control:(NSControl*)control textView:(NSTextView*)textView doCommandBySelector:(SEL)command {
    if (control != self.paletteField) return NO;
    NSTableView* t = self.paletteTable;
    const NSInteger n = t.numberOfRows;
    auto select = [&](NSInteger i) {
        if (n == 0) return;
        i = std::clamp<NSInteger>(i, 0, n - 1);
        [t selectRowIndexes:[NSIndexSet indexSetWithIndex:i] byExtendingSelection:NO];
        [t scrollRowToVisible:i];
    };
    auto step = [&](NSInteger d) {  // wraps at both ends
        if (n == 0) return;
        select(((t.selectedRow + d) % n + n) % n);
    };
    if (command == @selector(cancelOperation:)) { [self closePalette]; return YES; }
    if (command == @selector(moveDown:) || command == @selector(insertTab:)) { step(1); return YES; }
    if (command == @selector(moveUp:) || command == @selector(insertBacktab:)) { step(-1); return YES; }
    if (command == @selector(scrollPageDown:) || command == @selector(pageDown:)) { select(t.selectedRow + 9); return YES; }
    if (command == @selector(scrollPageUp:) || command == @selector(pageUp:)) { select(t.selectedRow - 9); return YES; }
    if (command == @selector(insertNewline:)) {
        const BOOL newTab = (NSApp.currentEvent.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0;
        [self paletteRun:t.selectedRow newTab:newTab];
        return YES;
    }
    return NO;
}

// Runs a row: the sheet closes first, then the action starts on the next turn so the window is key again.
- (void)paletteRun:(NSInteger)row newTab:(BOOL)newTab {
    auto* impl = self.impl;
    if (row < 0 || static_cast<size_t>(row) >= impl->palette_rows.size()) return;
    const horeyeus::BrowserApp::Impl::PaletteRow r = impl->palette_rows[static_cast<size_t>(row)];  // copy: closing clears the list
    [self closePalette];
    dispatch_async(dispatch_get_main_queue(), ^{
        auto* im = self.impl;
        switch (r.kind) {
            case 0: {
                const NSInteger at = [self indexOfTabView:r.view];
                if (at >= 0) [self selectTabAtIndex:at];
                break;
            }
            case 1: {
                if (r.action.rfind("page:", 0) == 0) {
                    [self openPageTab:[NSString stringWithUTF8String:r.action.substr(5).c_str()] reusing:nil];
                } else if (r.action == "x:reader") im->toggle_reader_mode();
                else if (r.action == "x:duplicate") [self duplicateTabAtIndex:static_cast<NSInteger>(im->active_index())];
                else if (r.action == "x:share") im->share_current_url();
                else if (r.action == "x:updates") im->check_for_updates();
                else if (!r.action.empty()) [self runAction:r.action];
                break;
            }
            case 2: case 3:
                if (newTab) [self createTabWithUrl:[NSString stringWithUTF8String:r.detail.c_str()] isolated:NO tor:NO];
                else im->navigate_typed(r.detail);
                break;
            case 4:
                if (newTab) [self createTabWithUrl:[NSString stringWithUTF8String:horeyeus::normalize_browser_input(r.detail, im->config).c_str()] isolated:NO tor:NO];
                else im->navigate_typed(r.detail);
                break;
        }
    });
}

// ==================== CONTROLLER: OPTIONS AND EXTENSIONS MENUS ====================
// Menu button: same groups, order and sentence-case labels as the Linux menu (New / Tabs / Page / Library / Privacy /
// Appearance / Settings and help). Items the Mac port has no action for are left out, not stubbed: Duplicate tab,
// Passwords, Open PDF, Privacy panel. On/off settings show a check mark. macOS 14+ uses real section
// headers, older systems a disabled title.
- (void)onMenu:(NSButton*)sender {
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Options"];
    m.autoenablesItems = NO;
    m.font = [NSFont fontWithName:@"Inter" size:13] ?: [NSFont systemFontOfSize:13];
    auto header = [&](NSString* title) {
        NSMenuItem* h = nil;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
        if (@available(macOS 14.0, *)) h = [NSMenuItem sectionHeaderWithTitle:title];
#endif
        if (!h) {
            if (m.numberOfItems > 0) [m addItem:[NSMenuItem separatorItem]];
            h = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
            h.enabled = NO;
        }
        [m addItem:h];
    };
    // state: -1 = plain item, 0 = switch off, 1 = switch on. symbol may be nil (Linux leaves those rows without an icon).
    auto addItem = [&](NSString* title, NSString* symbol, SEL act, int state) -> NSMenuItem* {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:act keyEquivalent:@""];
        it.target = self;
        NSImage* img = horeyeus::hy_symbol(symbol, title, 14);
        if (img) it.image = img;
        if (state >= 0) it.state = state ? NSControlStateValueOn : NSControlStateValueOff;
        [m addItem:it];
        return it;
    };
    // Item that opens a page in a new tab (or reuses an open settings tab) via -onOpenPage:.
    auto addPage = [&](NSString* title, NSString* symbol, NSString* url) {
        addItem(title, symbol, @selector(onOpenPage:), -1).representedObject = url;
    };
    auto addSettings = [&](NSString* title, NSString* symbol, NSString* tab) {
        addPage(title, symbol, [@"perow://settings/?tab=" stringByAppendingString:tab]);
    };
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    const std::string cur_url = (wv && wv.URL.absoluteString) ? std::string(wv.URL.absoluteString.UTF8String ?: "") : std::string();
    const std::string cur_host = horeyeus::PrivacyManager::extract_site_host(cur_url);

    auto addAction = [&](NSString* title, NSString* symbol, NSString* action, int state) {
        addItem(title, symbol, @selector(onAction:), state).representedObject = action;
    };
    header(@"New");
    addItem(@"New tab", @"plus", @selector(onNewTab:), -1);
    addItem(@"New isolated tab", @"shield", @selector(onNewIsoTab:), -1);
    addItem(@"New Tor tab", @"globe", @selector(onNewTorTab:), -1);
    addAction(@"Reopen closed tab", @"arrow.uturn.backward", @"reopen_tab", -1);
#define HY_P0_SECTION 5
#include "port_mac_part0.inc"
#undef HY_P0_SECTION

    header(@"Tabs");
    addAction(@"Tab switcher", @"rectangle.stack", @"tab_switcher", -1);
    addAction(@"Split screen", @"rectangle.split.2x1", @"split", impl->split_view ? 1 : 0);
    addAction(@"Mute tab", @"speaker.slash", @"mute", (wv && [impl->muted_views containsObject:wv]) ? 1 : 0);
    addItem(@"Close tab", @"xmark", @selector(onCloseActiveTab:), -1);

    header(@"Page");
    {
        // Buttons a narrow window detached from the bar stay one click away here.
        NSStackView* bar = (NSStackView*)impl->top_bar;
        const auto& bb = impl->bar_buttons;
        auto gone = [&](size_t i) { return i < bb.size() && (bb[i].superview == nil || [bar.detachedViews containsObject:bb[i]]); };
        if (gone(1)) addItem(@"Forward", @"arrow.right", @selector(onFwd:), -1);
        if (gone(3)) addItem(@"Home", @"house", @selector(onHome:), -1);
    }
    addItem(@"Bookmark this page", @"bookmark", @selector(onToggleBookmark:),
            (!cur_url.empty() && impl->bookmarks.is_bookmarked(cur_url)) ? 1 : 0);
    addItem(cur_host.empty() ? @"Save site data (open a site first)"
                             : [NSString stringWithFormat:@"Always save data for %s", cur_host.c_str()],
            @"lock", @selector(onSaveSite:), (!cur_host.empty() && impl->privacy.is_site_saved(cur_host)) ? 1 : 0);
    addItem(@"Reader mode", @"doc.plaintext", @selector(onReader:), (wv && [impl->reader_views containsObject:wv]) ? 1 : 0);
    addAction(@"Save to reading list", @"text.badge.plus", @"read_later", -1);
    addAction(@"Find in page", @"magnifyingglass", @"find", -1);
    addAction(@"Quick find", @"magnifyingglass", @"palette", -1);
    addItem(@"Zoom in", @"plus.magnifyingglass", @selector(onZoomIn:), -1);
    addItem(@"Zoom out", nil, @selector(onZoomOut:), -1);
    addItem(@"Reset zoom", nil, @selector(onZoomReset:), -1);
    addItem(@"Print or save as PDF", @"printer", @selector(onPrint:), -1);
#define HY_P0_SECTION 6
#include "port_mac_part0.inc"
#undef HY_P0_SECTION
    addAction(@"Screenshot\xE2\x80\xA6", @"camera", @"screenshot_full", -1);
    addItem(@"Share page\xE2\x80\xA6", @"square.and.arrow.up", @selector(onShare:), -1);
    if (impl->config.password_manager_enabled && impl->vault_available()) {
        // Password fill is user-initiated only; several accounts for this host get one item each (as on Linux).
        std::vector<horeyeus::VaultEntry> fills;
        if (impl->vault_unlocked() && cur_url.rfind("https://", 0) == 0)
            fills = impl->vault->for_host(horeyeus::Vault::normalize_host(cur_url));
        if (fills.size() < 2) {
            addItem(@"Fill password on this page", @"key", @selector(onFillPassword:), -1).representedObject = @"";
        } else {
            for (const auto& e : fills) {
                const std::string who = e.username.empty() ? std::string("(no username)") : horeyeus::passkeys::sanitize_display_text(e.username, 40);
                NSString* shownName = [NSString stringWithUTF8String:who.c_str()];  // UTF-8; "%s" would read it as MacRoman
                NSString* title = shownName ? [NSString stringWithFormat:@"Fill password: %@", shownName] : @"Fill password";
                addItem(title, @"key", @selector(onFillPassword:), -1).representedObject = [NSString stringWithUTF8String:e.id.c_str()] ?: @"";
            }
        }
        horeyeus::Vault::wipe(fills);
        if (impl->vault_unlocked()) addItem(@"Lock passwords", @"lock", @selector(onLockPasswords:), -1);
    }
    [self p1MenuPageItems:m];  // autoplay, address form, offline copy, hide element, text link, print selection, Markdown, keyword

    header(@"Library");
    addPage(@"Bookmarks", @"bookmark", @"perow://bookmarks/");
    addPage(@"History", @"clock", @"perow://history/");
    addPage(@"Downloads", @"arrow.down.circle", @"perow://downloads/");
    addPage(@"Reading list", @"book", @"perow://reading/");
    addPage(@"Import data", @"square.and.arrow.down", @"perow://import/");
    addPage(@"Set up PEROW\xE2\x80\xA6", @"checklist", @"perow://onboarding/");
    addPage(@"Notes", @"doc.text", @"perow://notes/");
    addAction(@"PEROW AI", @"sparkles", @"ai_panel", -1);
    addPage(@"Extensions", @"square.grid.2x2", @"perow://extensions/");
    addPage(@"Market", @"bag", @"perow://market/");
    addPage(@"Forum", @"bubble.left.and.bubble.right", @"perow://forum/");
    addPage(@"Passkeys", @"key", @"perow://passkeys/");
    if (impl->config.password_manager_enabled && impl->vault_available()) addPage(@"Passwords", @"key", @"perow://passwords/");
    addSettings(impl->account.is_signed_in()
                    ? [NSString stringWithFormat:@"Account (@%s)", impl->account.username.c_str()]
                    : @"Account (sign in)",
                nil, @"account");

    header(@"Privacy");
    addItem(@"Tor for the whole browser", @"globe", @selector(onTor:), impl->config.tor_whole_browser ? 1 : 0);
    addItem(@"Isolate every new tab", @"shield", @selector(onIso:), impl->config.isolate_tabs ? 1 : 0);
    addItem(@"JavaScript blocker", @"terminal", @selector(onJs:), impl->config.js_blocker_enabled ? 1 : 0);
    addSettings(@"Site modes (isolated, Tor, standard)\xE2\x80\xA6", nil, @"privacy");
    [self p1MenuPrivacyItems:m];  // site settings, cookie manager, privacy report, forget this site, delete browsing data

    header(@"Appearance");
    addSettings(@"Themes and corners", @"circle.lefthalf.filled", @"appearance");
    {
        const auto& list = horeyeus::beta::presets();
        for (size_t i = 0; i < list.size(); ++i) {
            const std::string id = list[i].id;
            if (!impl->config.beta.is_installed(id)) continue;
            const bool on = impl->config.beta.preset == id || (id == "classic" && !impl->config.beta.active());
            NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:horeyeus::reskin::display_name(id).c_str()]
                                                        action:@selector(onReskin:) keyEquivalent:@""];
            it.target = self;
            it.tag = static_cast<NSInteger>(i);
            it.state = on ? NSControlStateValueOn : NSControlStateValueOff;
            [m addItem:it];
        }
    }
    addPage(@"Choose reskins\xE2\x80\xA6", nil, @"perow://reskins/");
    addItem([NSString stringWithFormat:@"Interface size (%d%%)", static_cast<int>(std::round(impl->config.ui_scale * 100.0))],
            nil, @selector(onScale:), -1);
    addSettings(@"Language", nil, @"general");
    if (horeyeus::beta::dev_enabled()) addItem(@"Developer beta layouts", nil, @selector(onOpenBeta:), impl->config.beta.active() ? 1 : 0);

    header(@"Settings and help");
    addSettings(@"All settings", @"slider.horizontal.3", @"general");
    addSettings(@"View or edit config", nil, @"advanced");
    addSettings(@"Extensions (.pext)", nil, @"extensions");
    [self p1MenuHelpItems:m];  // saved sessions, restore previous session, keyboard shortcuts
    addPage(@"Documentation", @"questionmark.circle", @"https://horeyeus.com/#docs");
    addPage(@"Contact and support", nil, @"https://horeyeus.com/contact.html");
    addItem(@"Check for updates", @"arrow.triangle.2.circlepath", @selector(onCheckUpdates:), -1);
    addAction(@"Developer tools", @"hammer", @"devtools", -1);
    addItem([NSString stringWithFormat:@"About PEROW %s", horeyeus::updater::kHorEyeUsVersion], nil, @selector(onAbout:), -1);
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, sender.bounds.size.height + 2) inView:sender];
}
// Puzzle-piece button: one on/off row per installed extension, then Manage extensions (the Linux popover).
- (void)onExtensionsMenu:(NSButton*)sender {
    auto* impl = self.impl;
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Extensions"];
    m.autoenablesItems = NO;
    m.font = [NSFont fontWithName:@"Inter" size:13] ?: [NSFont systemFontOfSize:13];
    NSMenuItem* head = [[NSMenuItem alloc] initWithTitle:@"Extensions" action:nil keyEquivalent:@""];
    head.enabled = NO;
    [m addItem:head];
    const auto& exts = impl->extensions.all();
    for (const auto& ex : exts) {
        NSString* title = horeyeus::passkeys::mac::ns_utf8(ex.name.empty() ? ex.id : ex.name);
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:(title.length ? title : @"Extension") action:@selector(onToggleExtension:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = horeyeus::passkeys::mac::ns_utf8(ex.id);
        it.state = ex.enabled ? NSControlStateValueOn : NSControlStateValueOff;
        [m addItem:it];
    }
    if (exts.empty()) {
        NSMenuItem* none = [[NSMenuItem alloc] initWithTitle:@"No extensions installed" action:nil keyEquivalent:@""];
        none.enabled = NO;
        [m addItem:none];
    }
    [m addItem:[NSMenuItem separatorItem]];
    NSMenuItem* manage = [[NSMenuItem alloc] initWithTitle:@"Manage extensions" action:@selector(onOpenPage:) keyEquivalent:@""];
    manage.target = self;
    manage.representedObject = @"perow://extensions/";
    NSImage* img = horeyeus::hy_symbol(@"slider.horizontal.3", @"Manage extensions", 14);
    if (img) manage.image = img;
    [m addItem:manage];
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, sender.bounds.size.height + 2) inView:sender];
}
- (void)onToggleExtension:(NSMenuItem*)sender {
    auto* impl = self.impl;
    if (![sender.representedObject isKindOfClass:[NSString class]]) return;
    const std::string id = [(NSString*)sender.representedObject UTF8String] ?: "";
    const auto* ex = impl->extensions.find(id);
    if (!ex) return;
    if (!impl->extensions.set_enabled(id, !ex->enabled)) { impl->show_toast("Extension save failed"); return; }
    if (const auto* up = impl->extensions.find(id)) {
        NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(*up).c_str()];
        if (njs) for (WKWebView* wv : impl->web_tabs()) [wv evaluateJavaScript:njs completionHandler:nil];
    }
    WKWebView* cur = impl->active_view();
    NSString* at = cur.URL.absoluteString ?: @"";
    if ([at hasPrefix:@"perow://settings"] || [at hasPrefix:@"perow://extensions"]) impl->navigate("perow://extensions/");
}
- (void)onOpenBeta:(id)sender { [self openPageTab:@"perow://settings/?tab=beta" reusing:@[@"perow://settings", @"perow://extensions"]]; }
// ==================== CONTROLLER: ADDRESS FIELD AND SUGGESTIONS ====================
- (void)onUrlEnter:(NSTextField*)sender {
    [self showSuggestions:NO];
    self.impl->navigate_typed(std::string([[sender stringValue] UTF8String] ?: ""));
}

// Suggestions: the address field is an NSComboBox whose list holds up to 8 rows that match what is typed
// (history_suggest.hpp); it follows the window appearance, which follows the theme. Picking one (click, or arrows + Return) sends the
// field's action, which opens it.
- (void)showSuggestions:(BOOL)show {
    NSTextField* field = self.impl->url_field;
    if (![field isKindOfClass:[NSComboBox class]]) return;
    NSComboBox* box = (NSComboBox*)field;
    if (!show) [box removeAllItems];
    if (show == [box.cell isAccessibilityExpanded]) return;
    [box.cell setAccessibilityExpanded:show];
}

- (void)controlTextDidChange:(NSNotification*)note {
    if (self.paletteField && note.object == self.paletteField) { [self paletteRefill]; return; }
    NSTextField* field = self.impl->url_field;
    if (note.object != field || ![field isKindOfClass:[NSComboBox class]]) return;
    NSComboBox* box = (NSComboBox*)field;
    const std::string typed = field.stringValue.UTF8String ?: "";
    // Past searches, pages, bookmarks and starters in one ranked list (suggest_combined: the same rule as the
    // start page and Linux). The combo box puts the chosen row into the field, so a search row is the plain
    // search words: Enter runs them through the normal search handling.
    std::vector<horeyeus::SuggestBookmark> marks;
    for (const auto& b : self.impl->bookmarks.page_bookmarks()) marks.push_back(horeyeus::SuggestBookmark{b.url, b.title});
    const auto rows = horeyeus::suggest_combined(self.impl->privacy.history(), marks, typed, 8);
    NSMutableArray<NSString*>* items = [NSMutableArray arrayWithCapacity:rows.size()];
    for (const auto& r : rows) {
        NSString* s = [NSString stringWithUTF8String:r.value.c_str()];
        if (s && ![items containsObject:s]) [items addObject:s];
    }
    self.impl->suggest_local = rows;
    const unsigned long long gen = ++self.impl->suggest_gen;
    [self startWebSuggestions:typed generation:gen];
    if (items.count == 0) { [self showSuggestions:NO]; return; }
    if ([box.objectValues isEqualToArray:items]) { [self showSuggestions:YES]; return; }
    [self showSuggestions:NO];  // the open list does not follow item changes: close, refill, reopen
    [box addItemsWithObjectValues:items];
    [self showSuggestions:YES];
}

// Live suggestions from the search provider (setting on, never in Tor mode): fetched off the main thread and
// merged in (suggest_merge_web) only if this is still the newest text and the field is still being edited.
- (void)startWebSuggestions:(const std::string&)typedRef generation:(unsigned long long)gen {
    const size_t ai = self.impl->tabs.empty() ? 0 : self.impl->active_index();
    const bool tabTor = ai < self.impl->tab_tor.size() && self.impl->tab_tor[ai];
    const bool tabPriv = ai < self.impl->tab_isolated.size() && self.impl->tab_isolated[ai];
    if (!horeyeus::web_suggest_wanted(self.impl->config, typedRef, tabTor) || !horeyeus::should_query_web_suggest(typedRef, tabTor || tabPriv)) return;
    const std::string typed = typedRef, engine = self.impl->config.search_engine;
    auto guard = self.impl->alive;
    __weak __typeof(self) weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const std::vector<std::string> web = horeyeus::fetch_web_suggestions(engine, typed, 8);
        if (web.empty()) return;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!guard || !guard->load()) return;
            __strong __typeof(weakSelf) me = weakSelf;
            if (!me || !me.impl || gen != me.impl->suggest_gen) return;
            NSTextField* field = me.impl->url_field;
            if (![field isKindOfClass:[NSComboBox class]] || field.currentEditor == nil) return;  // no longer focused
            NSComboBox* box = (NSComboBox*)field;
            if (typed != std::string(field.stringValue.UTF8String ?: "")) return;
            if (box.indexOfSelectedItem >= 0) return;  // a row is highlighted: do not move the list under it
            const size_t idx = me.impl->tabs.empty() ? 0 : me.impl->active_index();
            const bool nowTor = idx < me.impl->tab_tor.size() && me.impl->tab_tor[idx];
            const bool nowIso = idx < me.impl->tab_isolated.size() && me.impl->tab_isolated[idx];
            if (!horeyeus::web_suggest_wanted(me.impl->config, typed, nowTor) || !horeyeus::should_query_web_suggest(typed, nowTor || nowIso)) return;
            const auto merged = horeyeus::suggest_merge_web(me.impl->suggest_local, web, typed, 8);
            NSMutableArray<NSString*>* items = [NSMutableArray arrayWithCapacity:merged.size()];
            for (const auto& r : merged) {
                NSString* str = [NSString stringWithUTF8String:r.value.c_str()];
                if (str && ![items containsObject:str]) [items addObject:str];
            }
            if (items.count == 0 || [box.objectValues isEqualToArray:items]) return;
            [me showSuggestions:NO];
            [box addItemsWithObjectValues:items];
            [me showSuggestions:YES];
        });
    });
}

- (void)controlTextDidBeginEditing:(NSNotification*)note {
    if (note.object == self.impl->url_field) self.impl->apply_url_box_style(true);
}
- (void)controlTextDidEndEditing:(NSNotification*)note {
    if (note.object == self.impl->url_field) { ++self.impl->suggest_gen; [self showSuggestions:NO]; }
    self.impl->apply_url_box_style(false);
}
- (void)onCmdEnter:(NSTextField*)sender {
    std::string raw([[sender stringValue] UTF8String]);
    [sender setStringValue:@""];
    self.impl->execute_command(raw);
}

// ==================== CONTROLLER: WEBSITE ICONS ====================
// WKWebView has no icon API: the page's <link rel=icon> (else /favicon.ico) is fetched without cookies or cache and
// kept in memory for the tab. Isolated, Tor and goudp tabs never fetch one (nothing may leave outside their mode).
- (void)refreshFaviconFor:(WKWebView*)wv {
    auto* impl = self.impl;
    const NSInteger idx = [self indexOfTabView:wv];
    if (idx < 0) return;
    const size_t i = static_cast<size_t>(idx);
    const bool priv = (i < impl->tab_isolated.size() && impl->tab_isolated[i]) || (i < impl->tab_tor.size() && impl->tab_tor[i]) ||
                      (i < impl->tab_goudp.size() && impl->tab_goudp[i]) || impl->config.tor_whole_browser;
    NSString* host = wv.URL.host;
    const BOOL web = [wv.URL.scheme isEqualToString:@"https"] || [wv.URL.scheme isEqualToString:@"http"];
    if (priv || !web || !host.length) {
        [impl->tab_icons removeObjectForKey:wv];
        [impl->tab_icon_hosts removeObjectForKey:wv];
        return;
    }
    if (![[impl->tab_icon_hosts objectForKey:wv] isEqualToString:host]) [impl->tab_icons removeObjectForKey:wv];
    [impl->tab_icon_hosts setObject:host forKey:wv];
    __weak WKWebView* weakView = wv;
    __weak HoreyeusBaseMacController* weakSelf = self;
    NSString* js = @"(function(){var l=document.querySelector('link[rel~=\"icon\"]');return l&&l.href?String(l.href):'';})()";
    [wv evaluateJavaScript:js completionHandler:^(id result, NSError* error) {
        WKWebView* v = weakView;
        HoreyeusBaseMacController* me = weakSelf;
        if (!v || !me || !v.URL) return;
        NSURL* icon = nil;
        if ([result isKindOfClass:[NSString class]] && [(NSString*)result length]) icon = [NSURL URLWithString:(NSString*)result];
        if (!icon || !([icon.scheme isEqualToString:@"https"] || [icon.scheme isEqualToString:@"http"]))
            icon = [NSURL URLWithString:@"/favicon.ico" relativeToURL:v.URL].absoluteURL;
        if (icon) [me fetchFavicon:icon forView:v host:v.URL.host];
    }];
}

- (void)fetchFavicon:(NSURL*)icon forView:(WKWebView*)wv host:(NSString*)host {
    static NSURLSession* session = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSURLSessionConfiguration* c = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        c.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
        c.HTTPShouldSetCookies = NO;
        c.URLCache = nil;
        c.timeoutIntervalForRequest = 10;
        session = [NSURLSession sessionWithConfiguration:c];
    });
    __weak WKWebView* weakView = wv;
    __weak HoreyeusBaseMacController* weakSelf = self;
    NSURLSessionDataTask* task = [session dataTaskWithURL:icon completionHandler:^(NSData* data, NSURLResponse* resp, NSError* err) {
        if (err || data.length == 0 || data.length > 512 * 1024) return;
        if ([resp isKindOfClass:[NSHTTPURLResponse class]] && ((NSHTTPURLResponse*)resp).statusCode >= 400) return;
        dispatch_async(dispatch_get_main_queue(), ^{
            WKWebView* v = weakView;
            HoreyeusBaseMacController* me = weakSelf;
            if (!v || !me || ![v.URL.host isEqualToString:host]) return;  // the tab moved on meanwhile
            NSImage* img = [[NSImage alloc] initWithData:data];
            if (!img || img.size.width < 1 || img.size.height < 1) return;
            img.size = NSMakeSize(16, 16);
            [me.impl->tab_icons setObject:img forKey:v];
            [me rebuildTabStrip];
            [me saveBookmarkIconData:data forUrl:v.URL.absoluteString];  // kept for the bookmarks bar when the site is bookmarked
        });
    }];
    [task resume];
}

// ==================== CONTROLLER: PAGE LOAD HOOK ====================
- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    [self.impl->playing_views removeObject:webView];  // a new document starts silent; its script reports sound
    [self refreshFaviconFor:webView];
    [self rebuildTabStrip];  // page title -> tab pill
    self.impl->update_toolbar_state();
    horeyeus::p3::on_finish(self, webView);  // port part 3: history title, dark mode, scroll position, reader by site
    NSString* nsUrl = webView.URL.absoluteString;
    if (!nsUrl) return;
    std::string u([nsUrl UTF8String]);
    // History (address-bar recommendations, perow://history): web pages of normal tabs only.
    {
        auto it = std::find(self.impl->tabs.begin(), self.impl->tabs.end(), webView);
        const size_t i = static_cast<size_t>(it - self.impl->tabs.begin());
        const bool private_tab = it == self.impl->tabs.end() || (i < self.impl->tab_isolated.size() && self.impl->tab_isolated[i]) ||
                                 (i < self.impl->tab_tor.size() && self.impl->tab_tor[i]) || self.impl->config.tor_whole_browser;
        if (!private_tab && horeyeus::is_history_web_url(u)) self.impl->privacy.record_history(u);
        if (!private_tab) horeyeus::engagement_note_page(self.impl->config, u);
    }
    if (horeyeus::BrowserApp::Impl::is_web_view(webView)) {
        self.impl->last_web_view = webView;
        horeyeus::BrowserApp::Impl::run_js(webView, self.impl->extensions.build_all_active_script());  // each script checks the address itself
        if ([self.impl->muted_views containsObject:webView]) horeyeus::BrowserApp::Impl::run_js(webView, horeyeus::BrowserApp::Impl::mute_script(true));
    }
    [webView evaluateJavaScript:[NSString stringWithUTF8String:horeyeus::reskin::build_skin_broadcast_js(self.impl->config).c_str()]
              completionHandler:nil];
    if (self.impl->privacy.is_site_saved(u)) {
        std::string restore = self.impl->privacy.build_site_storage_restore_script(u);
        if (!restore.empty()) {
            [webView evaluateJavaScript:[NSString stringWithUTF8String:restore.c_str()] completionHandler:nil];
        }
    }
    if (self.impl->account.is_signed_in()) {
        std::string allowed = horeyeus::origin_of(self.impl->account.api_origin);
        if (!allowed.empty() && horeyeus::origin_of(u) == allowed) {
            std::string sync = "try{localStorage.setItem('horeyeus_comm_token'," +
                               horeyeus::ExtensionsManager::js_string_literal(self.impl->account.token) + ");}catch(_){}";
            [webView evaluateJavaScript:[NSString stringWithUTF8String:sync.c_str()] completionHandler:nil];
        }
    }
}

// ==================== CONTROLLER: PAGE-TO-BROWSER MESSAGES ====================
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)message {
    if ([message.name isEqualToString:@"horeyeuslink"]) { [self p0LinkHover:message]; return; }
    if (![message.body isKindOfClass:[NSString class]]) return;
    std::string msg([(NSString*)message.body UTF8String]);
    if(msg.size()>24*1024*1024)return;
    const std::string prefix="@internal:"+self.impl->config.bridge_token+":";
    NSString* source=message.frameInfo.request.URL.absoluteString;
    std::string srcStr = source ? std::string([source UTF8String]) : "";
    std::string allowedProj = horeyeus::origin_of(self.impl->account.api_origin.empty() ? "https://horeyeus.com" : self.impl->account.api_origin);
    bool trusted=message.frameInfo.mainFrame && [source hasPrefix:@"perow://"] && [message.webView.URL.scheme isEqualToString:@"perow"] && msg.rfind(prefix,0)==0;
    // The AI drop-down speaks only the AI bridge: nothing else it posts is looked at.
    if(self.aiPanelView && message.webView==self.aiPanelView && msg.rfind(prefix+"ai_",0)!=0)return;
    if(trusted)msg.erase(0,prefix.size());
    else if(msg=="open_cmd") {if(self.impl->config.vim_mode_enabled)[self.impl->window makeFirstResponder:self.impl->cmd_field];return;}
    else if(msg=="media_fs:enter") {
        if(self.impl->config.auto_fullscreen_videos && message.webView == self.impl->active_view() && ![message.webView.URL.scheme isEqualToString:@"perow"]) {
            self.impl->set_media_fullscreen(true);
        }
        return;
    } else if(msg=="media_fs:exit") {
        if(message.webView == self.impl->active_view()) self.impl->set_media_fullscreen(false);
        return;
    } else if(msg=="audio:1" || msg=="audio:0") {  // any page: only drives the tab's speaker button
        WKWebView* page=message.webView;
        if(!message.frameInfo.mainFrame || [self indexOfTabView:page]<0) return;
        const BOOL on=msg=="audio:1";
        if(on==[self.impl->playing_views containsObject:page]) return;
        if(on) [self.impl->playing_views addObject:page]; else [self.impl->playing_views removeObject:page];
        [self rebuildTabStrip];
        return;
    }
    else if(msg.rfind("resources:",0)==0) {
        const auto hosts=horeyeus::port::parse_resource_hosts(msg);
        if(!hosts.empty()) {self.impl->privacy.observe_third_party_hosts(hosts);self.impl->update_toolbar_state();horeyeus::p3::blocked_resources(self.impl,message.webView,hosts);}
        return;
    }
    else if(msg.rfind("scroll-pos:",0)==0 || msg.rfind("hide-element:",0)==0 || msg.rfind("password-generate:",0)==0) {}  // port part 3: checked in p3::handle_page_message
    else if(msg.rfind("ext_install:",0)==0 && msg.size()<=1024*1024 && [source hasPrefix:@"https://"]) {}
    else if(msg.rfind("theme_install:",0)==0 && msg.size()<=65536 && [source hasPrefix:@"https://"]) {}
    else if((msg.rfind("account_sync:",0)==0 || msg=="account_signout:") && msg.size()<=8192 && !allowedProj.empty() && horeyeus::origin_of(srcStr)==allowedProj) {}
    else return;
    if(trusted && msg=="ai_open_tab" && [source hasPrefix:@"perow://ai"]) {  // "Open in a tab" of the AI drop-down
        [self closeAiPanel];
        [self openPageTab:@"perow://ai/" reusing:@[@"perow://ai"]];
        return;
    }
    if(trusted && horeyeus::ai::AiBridge::wants(msg, srcStr)) {  // AI page: all logic is in ai_bridge.hpp
        if(self.impl->ai_bridge) {
            const std::string js = self.impl->ai_bridge->handle(std::move(msg));
            if(!js.empty()) [message.webView evaluateJavaScript:[NSString stringWithUTF8String:js.c_str()] completionHandler:nil];
        }
        return;
    }
    if(msg=="tor_retry") {self.impl->show_toast("Tor still blocked: no verified WKWebView SOCKS routing in this build");return;}
    if(msg=="tor_direct") {
        auto it=std::find(self.impl->tabs.begin(),self.impl->tabs.end(),message.webView);
        if(it==self.impl->tabs.end())return;
        auto index=static_cast<size_t>(it-self.impl->tabs.begin());
        self.impl->config.tor_whole_browser=false;self.impl->tab_tor[index]=false;
        auto target=self.impl->pending_tor_urls[index];self.impl->pending_tor_urls[index].clear();
        if(!target.empty()) [message.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithUTF8String:target.c_str()]]]];
        return;
    }
    if (horeyeus::p3::handle_page_message(self, message, msg, trusted, srcStr)) return;  // port part 3: 2.7.0 page messages
    // Split screen: the half that sent the message is not always the active view. Replies load where it came from.
    WKWebView* from=message.webView;
    auto reply=[&](const char* page) { self.impl->navigate_in(from, page); };
    if (msg == "open_cmd") {if(self.impl->config.vim_mode_enabled)[self.impl->window makeFirstResponder:self.impl->cmd_field];}
    else if (msg == "priv_isolate_toggle") self.impl->execute_command("isolate");
    else if (msg == "priv_new_iso_tab") [self createTabWithUrl:@"perow://home/" isolated:YES tor:NO];
    else if (msg == "priv_tor_browser_toggle") self.impl->execute_command("tor");
    else if (msg == "priv_new_tor_tab") [self createTabWithUrl:@"perow://home/" isolated:YES tor:YES];
    else if (msg == "priv_js_toggle") self.impl->execute_command("js");
    else if (trusted && !horeyeus::page_messages::data_command(msg).empty()) self.impl->execute_command(horeyeus::page_messages::data_command(msg));
    else if (const horeyeus::port::SettingResult set = trusted ? horeyeus::port::apply_setting(msg, self.impl->config, self.impl->keymap, self.impl->site_rules, horeyeus::UserConfig::data_root_dir())
                                                               : horeyeus::port::SettingResult{}; set.handled) {
        if (msg.rfind("kb_", 0) == 0) [self buildMainMenu];
        if (msg.rfind("cfg_restore_tabs:", 0) == 0) horeyeus::closed_tabs_save();  // port part 3: the closed list follows the setting
        if (set.layout_changed) self.impl->apply_layout();  // Settings -> Layout
        if (set.pages_changed) self.impl->reload_reskin_pages();
        else if (msg.rfind("cfg_", 0) != 0) [message.webView reload];  // a settings switch is saved in place: the page keeps its section and scroll
        if (!set.toast.empty()) self.impl->show_toast(set.toast);
    }
    else if (msg.rfind("kb_record:", 0) == 0) {
        if (const auto* a = horeyeus::keybinds::find_action(msg.substr(10))) {
            self.impl->kb_recording = a->id;
            self.impl->show_toast(std::string("Press the new shortcut for \"") + a->label + "\" (Esc cancels). Cmd counts as Ctrl.");
        }
    }
    else if (msg.rfind("cfg_popups:", 0) == 0) {
        self.impl->config.allow_popups = msg.substr(11) == "1";
        self.impl->config.save();
        self.impl->apply_popup_setting();
    }
    else if (msg == "check_updates") self.impl->check_for_updates();
    else if (msg == "split_toggle") self.impl->toggle_split();
    else if (msg == "devtools") [self runAction:"devtools"];
    else if (msg == "bm_export") {
        const std::string path = horeyeus::port::export_bookmarks_file(self.impl->bookmarks);
        self.impl->show_toast(path.empty() ? std::string("Bookmark export failed") : "Bookmarks exported: " + path);
    }
    else if (trusted && msg.rfind("ext_action:", 0) == 0) self.impl->run_extension_action(msg.substr(11));
    else if (trusted && msg.rfind("dl_cancel:", 0) == 0) self.impl->cancel_download(msg.substr(10));
    else if (msg.rfind("priv_scale:", 0) == 0) self.impl->execute_command("scale " + msg.substr(11));
    else if (msg.rfind("cfg_theme:", 0) == 0) {
        auto& cfg = self.impl->config;
        const std::string want = msg.substr(10);
        cfg.theme_follows_reskin = want == "reskin";
        if (want == "reskin") {
            const std::string code = horeyeus::beta::preset_theme_code(cfg.beta.preset);
            if (code.empty() || !cfg.import_shared_theme(code, true)) cfg.set_theme_by_name("obsidian");
        } else if (want == "cycle") {
            cfg.cycle_theme();
        } else {
            cfg.set_theme_by_name(want);
        }
        cfg.save();
        self.impl->sync_theme_to_tabs();
        // The reskins chooser also sends this; only Settings should jump to its Themes tab.
        if ([source hasPrefix:@"perow://settings"]) reply("perow://settings/?tab=themes");
    } else if (msg.rfind("theme_import:", 0) == 0 || msg.rfind("theme_install:", 0) == 0) {
        size_t off = (msg.rfind("theme_install:", 0) == 0) ? 14 : 13;
        if (self.impl->config.import_shared_theme(msg.substr(off), true)) {
            self.impl->config.save();
            self.impl->sync_theme_to_tabs();
            if (off == 13) reply("perow://settings/?tab=themes");
            self.impl->show_toast("Shared theme applied -> " + self.impl->config.custom_theme_label);
        }
    } else if(msg.rfind("cfg_hardware:",0)==0) {
        self.impl->config.hardware_acceleration=msg.substr(13)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_autofs:",0)==0) {
        self.impl->config.auto_fullscreen_videos=msg.substr(11)=="1";self.impl->config.save();self.impl->sync_theme_to_tabs();
    } else if(msg.rfind("cfg_smooth_media:",0)==0) {
        self.impl->config.smooth_media_playback=msg.substr(17)=="1";self.impl->config.save();self.impl->sync_theme_to_tabs();
    } else if(msg.rfind("cfg_cleantrack:",0)==0) {
        self.impl->config.strip_tracking_params=msg.substr(15)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_debuglogs:",0)==0) {
        if(self.impl->ai_bridge) self.impl->ai_bridge->set_debug_logs(msg.substr(14)=="1");
    } else if(msg.rfind("cfg_engage:",0)==0) {
        self.impl->config.engagement_badges_enabled=msg.substr(11)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_suganim:",0)==0) {
        self.impl->config.suggestion_animation_enabled=msg.substr(12)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_websug:",0)==0) {
        self.impl->config.web_suggestions_enabled=msg.substr(11)=="1";self.impl->config.save();
    } else if(msg.rfind("cfg_tab_min:",0)==0 || msg.rfind("cfg_tab_close:",0)==0) {
        const bool size=msg.rfind("cfg_tab_min:",0)==0;
        const std::string value=msg.substr(msg.find(':')+1);
        if(!(size?self.impl->config.set_tab_min_size(value):self.impl->config.set_tab_close_button(value)))return;
        self.impl->config.save();
        [self fitTabs];
        self.impl->show_toast(size?"Smallest tab size changed.":"Close button on tabs changed.");
    } else if(msg.rfind("cfg_tab_drag:",0)==0) {
        if(!self.impl->config.set_tab_drag_mode(msg.substr(13)))return;
        self.impl->config.save();
        self.impl->show_toast(self.impl->config.tab_drag_mode=="off"?"Tabs now stay in place when dragged.":"Rearranging tabs by dragging changed.");
    } else if(msg.rfind("cfg_bmbar:",0)==0) {
        self.impl->config.bookmarks_bar_enabled=msg.substr(10)=="1";self.impl->config.save();
        self.impl->apply_bookmarks_bar();
        self.impl->show_toast(std::string("BOOKMARKS BAR -> ")+(self.impl->config.bookmarks_bar_enabled?"ON":"OFF"));
    } else if(msg.rfind("websug:",0)==0) {
        // Start page search box: same live suggestions as the address bar. Trusted perow:// page with the
        // bridge token only (checked above); refused when the setting is off or Tor mode is on.
        if(!trusted)return;
        WKWebView* page=message.webView;
        auto it=std::find(self.impl->tabs.begin(),self.impl->tabs.end(),page);
        if(!page || it==self.impl->tabs.end())return;
        const size_t ti=static_cast<size_t>(it-self.impl->tabs.begin());
        const std::string typed=msg.substr(7), engine=self.impl->config.search_engine;
        if(!horeyeus::web_suggest_wanted(self.impl->config,typed,ti<self.impl->tab_tor.size()&&self.impl->tab_tor[ti]) ||
           !horeyeus::should_query_web_suggest(typed,(ti<self.impl->tab_tor.size()&&self.impl->tab_tor[ti])||(ti<self.impl->tab_isolated.size()&&self.impl->tab_isolated[ti])))return;
        auto guard=self.impl->alive;
        __weak __typeof(self) weakSelf=self;
        __weak WKWebView* weakPage=page;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            const std::vector<std::string> web=horeyeus::fetch_web_suggestions(engine,typed,8);
            if(web.empty())return;
            dispatch_async(dispatch_get_main_queue(),^{
                if(!guard||!guard->load())return;
                __strong __typeof(weakSelf) me=weakSelf;
                WKWebView* wv=weakPage;
                if(!me||!me.impl||!wv)return;
                auto at=std::find(me.impl->tabs.begin(),me.impl->tabs.end(),wv);
                if(at==me.impl->tabs.end()||![wv.URL.scheme isEqualToString:@"perow"])return;
                const size_t wi=static_cast<size_t>(at-me.impl->tabs.begin());
                if(!horeyeus::web_suggest_wanted(me.impl->config,typed,wi<me.impl->tab_tor.size()&&me.impl->tab_tor[wi]) ||
                   !horeyeus::should_query_web_suggest(typed,(wi<me.impl->tab_tor.size()&&me.impl->tab_tor[wi])||(wi<me.impl->tab_isolated.size()&&me.impl->tab_isolated[wi])))return;
                NSString* js=[NSString stringWithUTF8String:horeyeus::home_web_suggest_reply_js(typed,web).c_str()];
                if(js)[wv evaluateJavaScript:js completionHandler:nil];
            });
        });
    } else if(msg.rfind("cfg_tor_port:",0)==0) {
        try{int port=std::stoi(msg.substr(13));if(port>0&&port<=65535){self.impl->config.tor_socks_port=port;self.impl->config.save();}}catch(...) {}
    } else if(msg.rfind("cfg_vim_mode:",0)==0) {
        self.impl->config.vim_mode_enabled=msg.substr(13)=="1";
        [self.impl->cmd_field setHidden:!self.impl->config.vim_mode_enabled];self.impl->config.save();
    } else if(msg.rfind("cfg_homepage:",0)==0) {
        self.impl->config.homepage=horeyeus::normalize_browser_input(msg.substr(13),self.impl->config);self.impl->config.save();
    } else if(msg.rfind("cfg_zoom:",0)==0) {
        try{double z=std::stod(msg.substr(9))/100;if(std::isfinite(z))self.impl->config.default_zoom=std::clamp(z,0.5,2.5);self.impl->config.save();self.impl->apply_scale();}catch(...) {}
    } else if (msg == "cfg_export") {
        self.impl->show_toast("Exported config -> " + self.impl->config.export_config_to_file());
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        if (!horeyeus::ai::save_notes_store_keep_ai(msg.substr(11))) self.impl->show_toast("Notes save failed");
        else horeyeus::p3::notes_synced(self, from);  // port part 3: the page learns the stored revision
    } else if (msg.rfind("notes_save:", 0) == 0) {
        std::string saved = horeyeus::handle_notes_save_file_message(msg.substr(11));
        if (!saved.empty()) self.impl->show_toast("Saved note file -> " + saved);
    } else if (msg.rfind("cfg_import:", 0) == 0) {
        self.impl->config.import_config_text(msg.substr(11));
        self.impl->config.save();
        self.impl->sync_theme_to_tabs();
        reply("perow://settings/");
    } else if (msg.rfind("ext_install:", 0) == 0) {
        horeyeus::HoreyeusExtension ext = horeyeus::ExtensionsManager::parse_json_payload(msg.substr(12));
        {   // port part 3: advice only, the reason is shown so the author can fix the file
            const std::string pext_why = horeyeus::validate_pext(ext);
            if (!pext_why.empty()) self.impl->show_toast("Extension: " + pext_why);
        }
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = [NSString stringWithUTF8String:("Install extension: " + ext.name).c_str()];
        alert.informativeText = @"Use this extension on all websites, or only on its target website? It is applied automatically next session.";
        [alert addButtonWithTitle:@"Apply to all sites"];
        [alert addButtonWithTitle:@"Only this site"];
        [alert addButtonWithTitle:@"Cancel"];
        NSModalResponse resp = [alert runModal];
        if (resp != NSAlertThirdButtonReturn) {
            ext.global = (resp == NSAlertFirstButtonReturn);
            ext.enabled = true;
            if (ext.global) ext.site_pattern = "*";
            auto saved = self.impl->extensions.install_or_update(ext);
            NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(saved).c_str()];
            for (WKWebView* wv : self.impl->web_tabs()) [wv evaluateJavaScript:njs completionHandler:nil];
            self.impl->show_toast("Installed live extension: " + saved.name);
        }
    } else if (msg.rfind("ext_save:", 0) == 0) {
        auto saved = self.impl->extensions.install_or_update(horeyeus::ExtensionsManager::parse_json_payload(msg.substr(9)));
        NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(saved).c_str()];
        for (WKWebView* wv : self.impl->web_tabs()) [wv evaluateJavaScript:njs completionHandler:nil];
        reply("perow://extensions/");
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        if (const auto* ex = self.impl->extensions.find(id)) {
            self.impl->extensions.set_enabled(id, !ex->enabled);
            if (const auto* up = self.impl->extensions.find(id)) {
                NSString* njs = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_apply_script(*up).c_str()];
                for (WKWebView* wv : self.impl->web_tabs()) [wv evaluateJavaScript:njs completionHandler:nil];
            }
            reply("perow://extensions/");
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        self.impl->extensions.remove(id);
        NSString* rm = [NSString stringWithUTF8String:horeyeus::ExtensionsManager::build_live_remove_script(id).c_str()];
        for (WKWebView* wv : self.impl->web_tabs()) [wv evaluateJavaScript:rm completionHandler:nil];
        reply("perow://extensions/");
    } else if (msg == "share_url") {
        self.impl->share_current_url();
    } else if (msg == "dl_clear_done:") {
        horeyeus::port::drop_finished_downloads(self.impl->downloads);
        self.impl->downloads_changed();
    } else if (msg.rfind("site_save:", 0) == 0) {
        self.impl->privacy.save_site_data(msg.substr(10), "{}");
        reply("perow://settings/?tab=privacy");
    } else if (msg.rfind("site_remove:", 0) == 0) {
        self.impl->privacy.remove_saved_site(msg.substr(12));
        reply("perow://settings/?tab=privacy");
    } else if (msg == "site_clear_all:") {
        self.impl->privacy.clear_all_saved_sites();
        reply("perow://settings/?tab=privacy");
    } else if (msg == "history_clear:") {
        self.impl->privacy.clear_history();
        horeyeus::p3::history_cleared(self.impl);  // port part 3: the title memory follows
        reply("perow://history/");
    } else if (trusted && msg.rfind("import_run:", 0) == 0 && srcStr.rfind("perow://import", 0) == 0) {
        const std::string payload = msg.substr(11);
        const size_t amp = payload.find('&');
        if (amp != std::string::npos) {
            const int index = std::atoi(payload.substr(0, amp).c_str());
            const std::string flags = payload.substr(amp + 1);
            auto profiles = horeyeus::data_import::detect_profiles();
            if (index >= 0 && index < (int)profiles.size()) {
                auto res = horeyeus::data_import::apply_import(
                    profiles[index], flags.find('b') != std::string::npos, flags.find('h') != std::string::npos,
                    flags.find('p') != std::string::npos, self.impl->bookmarks, self.impl->privacy,
                    self.impl->vault_available() ? self.impl->vault.get() : nullptr);
                const std::string result = horeyeus::data_import::summarize(res);  // counts, passwords included, then any note
                self.impl->show_toast(result);
                self.impl->pending_import_status = result;  // the import page shows it once after the reload below
            }
        }
        reply(("perow://import/" + horeyeus::safe_page_query(srcStr)).c_str());  // keeps ?from=setup: "Continue setup" stays
    } else if (trusted && msg.rfind("import_csv:", 0) == 0 && srcStr.rfind("perow://import", 0) == 0) {
        // A passwords CSV (pasted or loaded by the page itself, URL-encoded) goes into the unlocked vault.
        std::string csv = horeyeus::page_actions::url_decode(msg.substr(11));
        horeyeus::data_import::ImportResult res = horeyeus::data_import::apply_passwords_csv(
            csv, self.impl->vault_available() ? self.impl->vault.get() : nullptr);
        horeyeus::Vault::wipe(csv);
        horeyeus::Vault::wipe(msg);
        const std::string result = horeyeus::data_import::summarize(res);
        self.impl->show_toast(result);
        self.impl->pending_import_status = result;  // the import page shows it once after the reload below
        reply(("perow://import/" + horeyeus::safe_page_query(srcStr)).c_str());
    } else if (trusted && msg.rfind("vault_", 0) == 0 && srcStr.rfind("perow://passwords", 0) == 0) {
        self.impl->handle_vault_message(msg);
        horeyeus::Vault::wipe(msg);
    } else if (trusted && (msg.rfind("totp-refresh:", 0) == 0 || msg.rfind("totp-set:", 0) == 0 || msg == "vault-export") &&
               srcStr.rfind("perow://passwords", 0) == 0) {
        self.impl->handle_vault_secret_message(std::move(msg), from);
        msg.clear();
    } else if (trusted && msg == "pwm_toggle" && (srcStr.rfind("perow://extensions", 0) == 0 ||
                                                  srcStr.rfind("perow://settings", 0) == 0)) {
        self.impl->toggle_password_manager();
    } else if (trusted && msg == "set-default-browser") {
        // Settings / start page: make this app the handler of http and https. macOS asks the user to confirm.
        NSURL* appUrl = [NSBundle mainBundle].bundleURL;
        if (![appUrl.pathExtension isEqualToString:@"app"]) {
            self.impl->show_toast("PEROW is not running from an installed app, so the system default was not changed.");
        } else if (@available(macOS 12.0, *)) {
            auto guard = self.impl->alive;
            __weak HoreyeusBaseMacController* weakSelf = self;
            __block int waiting = 2;
            __block BOOL allOk = YES;
            for (NSString* scheme in @[@"http", @"https"]) {
                [[NSWorkspace sharedWorkspace] setDefaultApplicationAtURL:appUrl toOpenURLsWithScheme:scheme
                                                        completionHandler:^(NSError* error) {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (error) allOk = NO;
                        if (--waiting > 0) return;
                        HoreyeusBaseMacController* me = weakSelf;
                        if (!guard->load() || !me) return;
                        me.impl->show_toast(allOk ? "PEROW is now your default browser"
                                                  : "macOS did not accept the change. Choose PEROW under System Settings > Desktop & Dock > Default web browser.");
                    });
                }];
            }
            self.impl->show_toast("Confirm the question from macOS to make PEROW your default browser.");
        } else {
            [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.general"]];
            self.impl->show_toast("Choose PEROW as the default web browser in System Preferences > General.");
        }
    } else if (msg == "driftline_local_start" && srcStr.rfind("perow://home", 0) == 0) {
        self.impl->local_chatd_start();
    } else if (msg == "driftline_local_stop" && srcStr.rfind("perow://home", 0) == 0) {
        self.impl->local_chatd_stop(false);
        self.impl->show_toast("Your Driftline server is stopped.");
    } else if (msg.rfind("account_sync:", 0) == 0) {
        std::string payload = msg.substr(13);
        std::string u = horeyeus::extract_json_str(payload, "username");
        std::string tok = horeyeus::extract_json_str(payload, "token");
        int k = horeyeus::extract_json_num(payload, "karma", self.impl->account.karma);
        if (!u.empty() && !tok.empty()) {
            self.impl->account.username = u; self.impl->account.token = tok; self.impl->account.karma = k;
            horeyeus::save_account_session(self.impl->account, horeyeus::UserConfig::data_root_dir());
            if (self.impl->ai_bridge) self.impl->ai_bridge->apply();
            if ([source hasPrefix:@"perow://"]) reply("perow://account/");
            self.impl->show_toast("Signed in unified account -> @" + u);
        }
    } else if (msg == "account_signout:") {
        self.impl->account = horeyeus::AccountSession{};
        if (self.impl->ai_bridge) self.impl->ai_bridge->apply();
        horeyeus::clear_account_session(horeyeus::UserConfig::data_root_dir());
        if ([source hasPrefix:@"perow://"]) reply("perow://account/");
        self.impl->show_toast("Signed out of unified account");
    } else if (msg.rfind("cfg_auto_update:", 0) == 0) {
        self.impl->config.auto_update_enabled = (msg.substr(16) == "1");
        self.impl->config.save();
    } else if (msg.rfind("cfg_strict_trk:", 0) == 0) {
        self.impl->config.strict_tracker_block_on_start = (msg.substr(15) == "1");
        self.impl->config.save();
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        self.impl->config.search_engine = msg.substr(11);
        self.impl->config.save();
    } else if (trusted && msg.rfind("reskins_install:", 0) == 0) {
        std::vector<std::string> ids;
        if (!horeyeus::reskin::parse_ids_csv(msg.substr(16), ids)) { self.impl->show_toast("Unknown reskin selection."); return; }
        const std::string before = self.impl->config.beta.preset;
        self.impl->config.beta.set_installed(ids);
        self.impl->config.beta.prompted = true;
        self.impl->config.save();
        if (self.impl->config.beta.preset != before) self.impl->switch_reskin("classic");
        self.impl->show_toast("RESKINS INSTALLED -> " + std::to_string(self.impl->config.beta.installed.size()) + " (Original always included)");
    } else if (trusted && msg.rfind("reskin_switch:", 0) == 0) {
        self.impl->switch_reskin(msg.substr(14));
    } else if (trusted && msg.rfind("reskin_vote:", 0) == 0) {
        self.impl->send_reskin_vote(msg.substr(12));
    } else if (trusted && msg == "reskins_done") {
        self.impl->config.beta.prompted = true;
        self.impl->config.save();
        if ([message.webView.URL.host isEqualToString:@"reskins"]) {
            NSURL* home = [NSURL URLWithString:[NSString stringWithUTF8String:horeyeus::normalize_input_url(self.impl->config.homepage, self.impl->config).c_str()]];
            if (home) [message.webView loadRequest:[NSURLRequest requestWithURL:home]];
        }
    } else if (trusted && msg.rfind("passkey_delete:", 0) == 0 && [source hasPrefix:@"perow://passkeys"]) {
        const std::string credId = msg.substr(15);
        std::string err;
        bool ok = !credId.empty() && credId.size() <= 200 && self.impl->passkey_bridge && self.impl->passkey_bridge->remove(credId, &err);
        self.impl->show_toast(ok ? "PASSKEY DELETED" : ("PASSKEY NOT DELETED: " + (err.empty() ? std::string("unknown error") : err)));
        reply("perow://passkeys/");
    } else if (msg.rfind("bm_del_page:", 0) == 0) {
        const std::string gone = msg.substr(12);
        self.impl->bookmarks.remove_page(gone);
        [self forgetBookmarkIconForUrl:gone];
        self.impl->bookmarks_changed();
        {  // [data] B94: removing from the bookmarks page offers the same Undo as the star button
            auto* im = self.impl;
            auto guard = im->alive;
            im->show_toast_action("REMOVED BOOKMARK: " + gone, "Undo", [im, guard]() { if (guard && guard->load()) im->undo_bookmark_removal(); });
        }
        reply("perow://bookmarks/");
    } else if (trusted && msg.rfind("reading_", 0) == 0 && [source hasPrefix:@"perow://reading"]) {
        // Reading-list buttons: only the internal page, through the privileged bridge, may change the list.
        const size_t colon = msg.find(':');
        const std::string verb = colon == std::string::npos ? msg : msg.substr(0, colon);
        const std::string url = colon == std::string::npos ? std::string() : msg.substr(colon + 1);
        if (url.size() > horeyeus::ReadingList::kMaxUrl) return;
        bool changed = false;
        if (verb == "reading_toggle") changed = self.impl->reading.toggle_read(url);
        else if (verb == "reading_remove") {
            std::string offline;
            changed = self.impl->reading.remove(url, offline);
            horeyeus::p3::delete_offline_copy(self.impl, offline);  // port part 3: the saved copy goes with the entry
        }
        else if (verb == "reading_open") self.impl->reading.set_read(url, true);  // the link itself navigates; no reload
        if (changed) reply("perow://reading/");
    }
}

// ==================== CONTROLLER: SHORTCUTS ====================
- (void)runAction:(const std::string&)action {
    auto* impl = self.impl;
    WKWebView* wv = impl->active_view();
    const NSInteger n = static_cast<NSInteger>(impl->tabs.size()), cur = static_cast<NSInteger>(impl->active_index());
    // the 2.7.0 actions, handled in port_mac_part2.inc (-p2RunAction:)
    if (action == "tab_search" || action == "new_window" || action == "reopen_window" || action == "close_window" || action == "quit_app" ||
        action == "move_tab_left" || action == "move_tab_right" || action == "hard_reload" || action == "clear_data" ||
        action == "save_offline" || action == "hide_element" || action == "copy_text_link" || action == "print_selection" ||
        action == "copy_markdown" || action == "fill_address" || action == "caret_browsing") {
        if ([self p2RunAction:action]) return;
    }
    if (action == "tab_switcher") [self showTabSwitcher];
    else if (action == "new_tab") [self onNewTab:nil];
    else if (action == "new_iso_tab") [self onNewIsoTab:nil];
    else if (action == "new_tor_tab") [self onNewTorTab:nil];
    else if (action == "reopen_tab") [self p1ReopenClosedTab];  // persisted closed-tabs list (port_mac_part1.inc)
    else if (action == "close_tab") [self closeActiveTabGuarded];
    else if (action == "next_tab" && n > 1) [self selectTabAtIndex:(cur + 1) % n];
    else if (action == "prev_tab" && n > 1) [self selectTabAtIndex:(cur + n - 1) % n];
    else if (action == "focus_url") { [impl->window makeFirstResponder:impl->url_field]; [impl->url_field selectText:nil]; }
    else if (action == "reload") [self onReload:nil];
    else if (action == "back") [self onBack:nil];
    else if (action == "forward") [self onFwd:nil];
    else if (action == "find") [self showFind:YES];
    else if (action == "find_next") [self findStep:NO];
    else if (action == "find_prev") [self findStep:YES];
    else if (action == "open_file") [self openFileDialog];
    else if (action == "reader") [self onReader:nil];
    else if (action == "home") [self onHome:nil];
    else if (action == "bookmarks_page") [self openPageTab:@"perow://bookmarks/" reusing:@[@"perow://bookmarks"]];
    else if (action == "notes") [self openPageTab:@"perow://notes/" reusing:@[@"perow://notes"]];
    else if (action == "reading_list") [self openPageTab:@"perow://reading/" reusing:@[@"perow://reading"]];
    else if (action == "close_other_tabs") [self closeTabsOtherThan:cur rightOnly:NO];
    else if (action == "close_tabs_right") [self closeTabsOtherThan:cur rightOnly:YES];
    else if (action == "duplicate_tab") [self duplicateTabAtIndex:cur];
    else if (action == "copy_address" || action == "copy_clean_address") { const std::string url = wv.URL.absoluteString.UTF8String ?: ""; const auto copy = action == "copy_address" ? horeyeus::copy_address::plain(url) : horeyeus::copy_address::clean(url); if (!copy.text.empty()) impl->copy_to_clipboard(copy.text); impl->show_toast(copy.message); }
    else if (action == "recently_closed") [self openPageTab:@"perow://recently-closed/" reusing:@[@"perow://recently-closed"]];
    else if (action == "tabs_page") [self openPageTab:@"perow://tabs/" reusing:@[@"perow://tabs"]];
    else if (action == "bookmark") [self onToggleBookmark:nil];
    else if (action == "downloads") [self openPageTab:@"perow://downloads/" reusing:@[@"perow://downloads"]];
    else if (action == "history") [self openPageTab:@"perow://history/" reusing:@[@"perow://history"]];
    else if (action == "mute") impl->toggle_mute();
    else if (action == "print") [self printPage];
    else if (action == "settings") [self openPageTab:@"perow://settings/" reusing:@[@"perow://settings", @"perow://extensions"]];
    else if (action == "menu") { if (!impl->bar_buttons.empty()) [self onMenu:impl->bar_buttons.back()]; }
    else if (action == "split") impl->toggle_split();
    else if (action == "zoom_in") [self applyZoomDelta:0.1];
    else if (action == "zoom_out") [self applyZoomDelta:-0.1];
    else if (action == "zoom_reset") [self applyZoomDelta:0];
    else if (action == "fullscreen") {
        const bool entering = (impl->window.styleMask & NSWindowStyleMaskFullScreen) == 0;
        [impl->window toggleFullScreen:nil];
        if (entering) impl->p0_fullscreen_hint();
    }
    else if (action == "devtools" && wv) impl->show_toast("Right-click the page and choose Inspect Element.");
    else if (action == "palette") [self togglePalette];
    else if (action == "bookmarks_bar") impl->toggle_bookmarks_bar();
    else if (action == "pin_tab") [self togglePinAtIndex:static_cast<NSInteger>(cur)];
    else if (action == "read_later") [self saveCurrentToReadingList];
    else if (action == "screenshot") [self takeScreenshotFull:NO];
    else if (action == "screenshot_full") [self takeScreenshotFull:YES];
    else if (action == "ai_panel") [self toggleAiPanel];
    else if (action == "fill_password") impl->fill_password("");
    else if (action == "save_page" || action == "save_pdf" || action == "view_source" || action == "add_search_keyword" ||
             action == "page_info" || action == "zoom_text_only") [self p0RunAction:action];  // port_mac_part0.inc (named here so the port checker sees them)
    else [self p0RunAction:action];  // save_page_as, autoplay_site (port_mac_part0.inc)
}
// Menu items carry the action name in representedObject.
- (void)onAction:(NSMenuItem*)sender {
    if ([sender.representedObject isKindOfClass:[NSString class]]) [self runAction:std::string([(NSString*)sender.representedObject UTF8String])];
}

// Every key press in the browser window passes here before the page and the menus see it. Cmd counts as Ctrl, so the
// shortcuts saved on the other systems work unchanged; the ones macOS itself needs stay free (port_common.hpp).
- (NSEvent*)handleKey:(NSEvent*)event {
    auto* impl = self.impl;
    // The palette sheet and the AI drop-down are windows of their own: their own shortcut closes them again.
    if (event.type == NSEventTypeKeyDown && event.window &&
        ((self.palettePanel && event.window == self.palettePanel) ||
         (self.aiPopover.shown && event.window == self.aiPopover.contentViewController.view.window))) {
        const NSEventModifierFlags pf = event.modifierFlags;
        const std::string pk = horeyeus::port::key_name_from_mac(event.keyCode, std::string(event.charactersIgnoringModifiers.UTF8String ?: ""));
        if (!pk.empty() && impl->kb_recording.empty() &&
            !horeyeus::port::mac_key_is_reserved(pf & NSEventModifierFlagCommand, pf & NSEventModifierFlagControl, pf & NSEventModifierFlagOption, pk)) {
            const std::string pa = impl->keymap.match((pf & NSEventModifierFlagCommand) || (pf & NSEventModifierFlagControl),
                                                      pf & NSEventModifierFlagOption, pf & NSEventModifierFlagShift, false, pk);
            if (pa == "palette" && self.palettePanel) { [self closePalette]; return nil; }
            if (pa == "ai_panel" && self.aiPopover.shown) { [self closeAiPanel]; return nil; }
        }
        return event;
    }
    if (event.window != impl->window || impl->window.attachedSheet) return event;
    if ([self p2HandleUrlKey:event]) return nil;  // Cmd+Enter / Option+Enter in the address field
    const NSEventModifierFlags f = event.modifierFlags;
    const bool cmd = f & NSEventModifierFlagCommand, ctl = f & NSEventModifierFlagControl;
    const bool opt = f & NSEventModifierFlagOption, shift = f & NSEventModifierFlagShift;
    std::string key;
    if (event.type == NSEventTypeFlagsChanged) {
        // A single modifier pressed and released on its own is a shortcut too ("Right Shift").
        NSString* name = nil;
        bool down = false;
        switch (event.keyCode) {
            case 56: name = @"shift_l"; down = shift; break;
            case 60: name = @"shift_r"; down = shift; break;
            case 59: name = @"control_l"; down = ctl; break;
            case 62: name = @"control_r"; down = ctl; break;
            case 58: name = @"alt_l"; down = opt; break;
            case 61: name = @"alt_r"; down = opt; break;
            default: break;
        }
        const int held = int(cmd) + int(ctl) + int(opt) + int(shift);
        if (down) { self.pendingTap = held == 1 ? name : nil; return event; }
        if (!name || ![name isEqualToString:self.pendingTap ?: @""]) { self.pendingTap = nil; return event; }
        self.pendingTap = nil;
        key = name.UTF8String;
        if (!impl->kb_recording.empty()) { [self recordShortcut:key]; return event; }
        const std::string tap = impl->keymap.action_for(key);
        if (!tap.empty()) [self runAction:tap];
        return event;
    }
    self.pendingTap = nil;
    key = horeyeus::port::key_name_from_mac(event.keyCode, std::string(event.charactersIgnoringModifiers.UTF8String ?: ""));
    if (key.empty()) return event;
    if (!impl->kb_recording.empty()) {
        if (key == "escape") { impl->kb_recording.clear(); impl->show_toast("Shortcut not changed."); return nil; }
        if (horeyeus::port::mac_key_is_reserved(cmd, ctl, opt, key)) { impl->show_toast("macOS uses that key itself. Press another one."); return nil; }
        [self recordShortcut:std::string(cmd || ctl ? "ctrl+" : "") + (opt ? "alt+" : "") + (shift ? "shift+" : "") + key];
        return nil;
    }
    if (key == "escape" && impl->find_h.constant > 0 && !cmd && !ctl && !opt) { [self showFind:NO]; return nil; }
    if (horeyeus::port::mac_key_is_reserved(cmd, ctl, opt, key)) return event;
    const std::string action = impl->keymap.match(cmd || ctl, opt, shift, false, key);
    if (action.empty()) return event;
    [self runAction:action];
    return nil;
}

- (void)recordShortcut:(const std::string&)combo {
    auto* impl = self.impl;
    const std::string action = impl->kb_recording;
    impl->kb_recording.clear();
    const std::string note = horeyeus::port::save_recorded_shortcut(action, combo, impl->keymap, horeyeus::UserConfig::data_root_dir());
    if (!note.empty()) impl->show_toast(note);
    [self buildMainMenu];
    for (WKWebView* wv : impl->tabs)
        if ([wv.URL.scheme isEqualToString:@"perow"] && [wv.URL.host isEqualToString:@"settings"]) [wv reload];
}

// ==================== CONTROLLER: TAB SWITCHER, FIND IN PAGE, PRINT ====================
- (void)showTabSwitcher {
    auto* impl = self.impl;
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Tabs"];
    NSMenuItem* current = nil;
    for (size_t i = 0; i < impl->tabs.size(); ++i) {
        NSString* title = impl->tabs[i].title.length ? impl->tabs[i].title : (impl->tabs[i].URL.absoluteString ?: @"Tab");
        if (title.length > 70) title = [[title substringToIndex:70] stringByAppendingString:@"\u2026"];
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:@selector(onPickTab:) keyEquivalent:@""];
        it.target = self;
        it.tag = static_cast<NSInteger>(i);
        if (i == impl->active_index()) { it.state = NSControlStateValueOn; current = it; }
        [m addItem:it];
    }
    NSView* page = impl->tab_view;
    [m popUpMenuPositioningItem:current atLocation:NSMakePoint(page.bounds.size.width / 2 - 160, page.bounds.size.height / 2) inView:page];
}
- (void)onPickTab:(NSMenuItem*)sender { [self selectTabAtIndex:sender.tag]; }

// ==================== CONTROLLER: PART 0 (Linux 2.7.0) ====================
#define HY_P0_SECTION 4
#include "port_mac_part0.inc"
#undef HY_P0_SECTION

- (void)showFind:(BOOL)show {
    auto* impl = self.impl;
    impl->find_h.constant = show ? 28 : 0;
    impl->p0_find_show(show);
    impl->find_field.hidden = !show;
    if (show) {
        [impl->window makeFirstResponder:impl->find_field];
        [impl->find_field selectText:nil];
    } else {
        [impl->window makeFirstResponder:impl->active_view()];
    }
}
- (void)openFileDialog {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = NO;
    NSMutableArray<NSString*>* types = [NSMutableArray array];
    for (const auto& ending : horeyeus::open_file::patterns())
        [types addObject:[NSString stringWithUTF8String:ending.c_str()]];
    panel.allowedFileTypes = types;
    [panel beginSheetModalForWindow:self.impl->window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK || panel.URL == nil) return;
        const std::string path = panel.URL.path.UTF8String ?: "";
        if (!horeyeus::open_file::showable(path)) {
            self.impl->show_toast("PEROW cannot show this kind of file.");
            return;
        }
        [self p2OpenTab:panel.URL.absoluteString select:YES];
    }];
}
- (void)findStep:(BOOL)backwards {
    if (self.impl->find_h.constant <= 0) { [self showFind:YES]; return; }
    self.impl->p0_find_run(self.impl->find_field, backwards);
}
- (void)onFind:(NSSearchField*)sender {
    // Count ("3 of 12"), match case and the "No match" toast live in port_mac_part0.inc.
    self.impl->p0_find_run(sender, (NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift) != 0);
}

// window.print() does nothing in a WKWebView: use its own print operation.
- (void)printPage {
    WKWebView* wv = self.impl->active_view();
    if (!wv) return;
    NSPrintInfo* info = [NSPrintInfo sharedPrintInfo];
    info.horizontalPagination = NSPrintingPaginationModeFit;
    info.verticallyCentered = NO;
    NSPrintOperation* op = [wv printOperationWithPrintInfo:info];
    op.view.frame = wv.bounds;
    [op runOperationModalForWindow:self.impl->window delegate:nil didRunSelector:nil contextInfo:nil];
}

// ==================== CONTROLLER: MAIN MENU ====================
// Without a main menu macOS sends no Cut / Copy / Paste / Select all keys to text fields and pages. Items with a
// changeable shortcut show the current one; -handleKey: acts on it before the menu does.
- (void)buildMainMenu {
    auto* impl = self.impl;
    NSMenu* bar = [[NSMenu alloc] initWithTitle:@"Main"];
    auto menu = [&](NSString* title) -> NSMenu* {
        NSMenuItem* holder = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
        NSMenu* m = [[NSMenu alloc] initWithTitle:title];
        holder.submenu = m;
        [bar addItem:holder];
        return m;
    };
    auto fixed = [&](NSMenu* m, NSString* title, SEL sel, NSString* key, NSEventModifierFlags mods = NSEventModifierFlagCommand) {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:sel keyEquivalent:key];
        it.keyEquivalentModifierMask = mods;
        [m addItem:it];
    };
    auto action = [&](NSMenu* m, NSString* title, const char* id) {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:@selector(onAction:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = [NSString stringWithUTF8String:id];
        for (const std::string& combo : impl->keymap.combos(id)) {
            const std::string key = combo.substr(combo.rfind('+') == std::string::npos ? 0 : combo.rfind('+') + 1);
            if (key.size() != 1 || combo.find("ctrl+") == std::string::npos || horeyeus::port::mac_key_is_reserved(true, false, false, key)) continue;
            it.keyEquivalent = [NSString stringWithUTF8String:key.c_str()];
            it.keyEquivalentModifierMask = NSEventModifierFlagCommand | (combo.find("alt+") != std::string::npos ? NSEventModifierFlagOption : 0) |
                                           (combo.find("shift+") != std::string::npos ? NSEventModifierFlagShift : 0);
            break;
        }
        [m addItem:it];
    };
    auto page = [&](NSMenu* m, NSString* title, NSString* url) {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle:title action:@selector(onOpenPage:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = url;
        [m addItem:it];
    };
    auto line = [&](NSMenu* m) { [m addItem:[NSMenuItem separatorItem]]; };

    NSMenu* app = menu(@"PEROW");
    fixed(app, @"About PEROW", @selector(onAbout:), @"");
    fixed(app, @"Check for updates", @selector(onCheckUpdates:), @"");
    line(app);
    fixed(app, @"Settings\u2026", @selector(onSettingsTab:), @",");
    line(app);
    fixed(app, @"Hide PEROW", @selector(hide:), @"h");
    fixed(app, @"Hide others", @selector(hideOtherApplications:), @"h", NSEventModifierFlagCommand | NSEventModifierFlagOption);
    fixed(app, @"Show all", @selector(unhideAllApplications:), @"");
    line(app);
    fixed(app, @"Quit PEROW", @selector(terminate:), @"q");

    NSMenu* file = menu(@"File");
    action(file, @"New tab", "new_tab");
    action(file, @"New isolated tab", "new_iso_tab");
    action(file, @"New Tor tab", "new_tor_tab");
    action(file, @"Reopen closed tab", "reopen_tab");
    line(file);
    action(file, @"Close tab", "close_tab");
    action(file, @"Pin or unpin tab", "pin_tab");
    line(file);
    action(file, @"Save page to reading list", "read_later");
    action(file, @"Screenshot of the visible page", "screenshot");
    action(file, @"Screenshot of the whole page", "screenshot_full");
    action(file, @"Print or save as PDF", "print");
    line(file);
    action(file, @"Fill password on this page", "fill_password");

    NSMenu* edit = menu(@"Edit");
    fixed(edit, @"Undo", @selector(undo:), @"z");
    fixed(edit, @"Redo", @selector(redo:), @"z", NSEventModifierFlagCommand | NSEventModifierFlagShift);
    line(edit);
    fixed(edit, @"Cut", @selector(cut:), @"x");
    fixed(edit, @"Copy", @selector(copy:), @"c");
    fixed(edit, @"Paste", @selector(paste:), @"v");
    fixed(edit, @"Select all", @selector(selectAll:), @"a");
    line(edit);
    action(edit, @"Find in page", "find");
    action(edit, @"Quick find", "palette");

    NSMenu* view = menu(@"View");
    action(view, @"Reload", "reload");
    action(view, @"Zoom in", "zoom_in");
    action(view, @"Zoom out", "zoom_out");
    action(view, @"Reset zoom", "zoom_reset");
    line(view);
    fixed(view, @"Reader mode", @selector(onReader:), @"");
    action(view, @"Split screen", "split");
    action(view, @"Bookmarks bar", "bookmarks_bar");
    action(view, @"PEROW AI", "ai_panel");
    action(view, @"Mute tab", "mute");
    fixed(view, @"Full screen", @selector(toggleFullScreen:), @"f", NSEventModifierFlagCommand | NSEventModifierFlagControl);

    NSMenu* history = menu(@"History");
    fixed(history, @"Back", @selector(onBack:), @"[");
    fixed(history, @"Forward", @selector(onFwd:), @"]");
    fixed(history, @"Home", @selector(onHome:), @"h", NSEventModifierFlagCommand | NSEventModifierFlagShift);
    line(history);
    fixed(history, @"Show history", @selector(onHistoryTab:), @"y");
    page(history, @"Bookmarks", @"perow://bookmarks/");
    action(history, @"Downloads", "downloads");

    NSMenu* win = menu(@"Window");
    fixed(win, @"Minimise", @selector(performMiniaturize:), @"m");
    fixed(win, @"Zoom", @selector(performZoom:), @"");
    line(win);
    action(win, @"Next tab", "next_tab");
    action(win, @"Previous tab", "prev_tab");
    action(win, @"Tab switcher", "tab_switcher");
    [NSApp setMainMenu:bar];
    [NSApp setWindowsMenu:win];
}
- (void)onCheckUpdates:(id)sender { self.impl->check_for_updates(); }
- (void)onFillPassword:(NSMenuItem*)sender {
    NSString* entry = [sender.representedObject isKindOfClass:[NSString class]] ? (NSString*)sender.representedObject : @"";
    self.impl->fill_password(std::string(entry.UTF8String ?: ""));
}
- (void)onLockPasswords:(id)sender { self.impl->handle_vault_message("vault_lock:"); }
- (void)onReader:(id)sender { self.impl->toggle_reader_mode(); }
- (void)onSettingsTab:(id)sender { [self runAction:"settings"]; }
- (void)onHistoryTab:(id)sender { [self runAction:"history"]; }

// ==================== CONTROLLER: APP LIFECYCLE ====================
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app { return YES; }
// Default browser: links from other apps (and .html files) arrive here. Only web and file links are opened.
- (void)application:(NSApplication*)application openURLs:(NSArray<NSURL*>*)urls { [self openExternalUrls:urls]; }
- (void)openExternalUrls:(NSArray<NSURL*>*)urls {
    for (NSURL* u in urls) {
        NSString* scheme = u.scheme.lowercaseString;
        if (!([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"] || [scheme isEqualToString:@"file"])) continue;
        NSString* str = u.absoluteString;
        if (str.length == 0 || str.length > 8192) continue;
        if (!self.impl || self.impl->tabs.empty()) {  // no window yet: the link waits for it
            if (!self.pendingOpenUrls) self.pendingOpenUrls = [NSMutableArray array];
            [self.pendingOpenUrls addObject:str];
            continue;
        }
        [self createTabWithUrl:str isolated:NO tor:NO];
    }
    if (self.impl && !self.impl->tabs.empty()) {
        [NSApp activateIgnoringOtherApps:YES];
        [self.impl->window makeKeyAndOrderFront:nil];
    }
}
- (void)flushPendingOpenUrls {
    if (self.pendingOpenUrls.count == 0 || !self.impl || self.impl->tabs.empty()) return;
    NSArray<NSString*>* held = [self.pendingOpenUrls copy];
    [self.pendingOpenUrls removeAllObjects];
    for (NSString* str in held) {
        NSURL* u = [NSURL URLWithString:str];
        if (u) [self openExternalUrls:@[u]];
    }
}
- (void)applicationWillTerminate:(NSNotification*)notification {
    self.impl->p0_closed_window_push();  // part 0: closing the window with tabs in it -> "Reopen closed window"
    [self p1SaveSessionAtExit];  // open tabs (unloaded ones too), selected tab, crash lock; never Tor, isolated or goudp:// tabs
    self.impl->tab_groups_save();  // tab groups (A55) next to the session file, by position (port_mac_part2.inc)
    if (self.keyMonitor) [NSEvent removeMonitor:self.keyMonitor];
    self.keyMonitor = nil;
    if (self.impl->vault) self.impl->vault->lock();  // the master key never outlives the app
    self.impl->local_chatd_stop(true);
    self.impl->privacy.shutdown_and_delete_cache();
}
@end

// ==================== PART 1 OF THE 2.7.0 PORT ====================
#define PORT_MAC_P0_DEPS 1  // closed tabs, site prefs and the memory saver come from port_mac_part0.inc
#define PORT_MAC_P2_DEPS 1  // tab groups are saved next to the session by port_mac_part2.inc
#include "port_mac_part1.inc"
// ==================== PORT PART 3 (page messages, built-in pages, load hooks) ====================
#include "port_mac_part3.inc"
#define PORT_MAC_P2_SECTION 4
#include "port_mac_part2.inc"
#undef PORT_MAC_P2_SECTION

// ==================== BROWSERAPP: CONSTRUCTION AND WINDOW SETUP ====================
namespace horeyeus {

BrowserApp::BrowserApp(PrivacyManager& privacy, BookmarkManager& bookmarks, UserConfig& config)
    : impl_(std::make_unique<Impl>(privacy, bookmarks, config)) {}

BrowserApp::~BrowserApp() {
    if (impl_->alive) impl_->alive->store(false);
    if (impl_->vault) impl_->vault->lock();
    impl_->passkey_bridge.reset();  // answers any open passkey request, closes its sheet
    impl_->ai_bridge.reset();       // then the AI service (joins its threads) and its secret store
    impl_->ai_service.reset();
    impl_->ai_secrets.reset();
    impl_->privacy.shutdown_and_delete_cache();
}

void BrowserApp::init_ui(const std::string& initial_url) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        static HoreyeusBaseMacController* ctrl = [[HoreyeusBaseMacController alloc] init];
        ctrl.impl = impl_.get();
        ctrl.schemeHandler = [[HoreyeusBaseSchemeHandler alloc] init];
        ctrl.schemeHandler.impl = impl_.get();
        ctrl.passkeyHandler = [[HoreyeusPasskeyHandler alloc] init];
        ctrl.passkeyHandler.impl = impl_.get();
        [NSApp setDelegate:ctrl];

        NSWindow* win = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(90, 90, 1340, 860)
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                 NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.title = @"PEROW // by roman a. s. arco";
        win.titlebarAppearsTransparent = YES; win.titleVisibility = NSWindowTitleHidden;
        win.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
        // Reopen at the last size and place (set before the window is shown). A window of a second browser process
        // (Open in new window) reads the saved frame but does not write it, and sits a step down and right of it.
        {
            static NSString* const kFrameName = @"HoreyeusBaseMainWindow";
            NSUInteger others = 0;
            NSString* bundleId = [NSBundle mainBundle].bundleIdentifier;
            const int me = [NSProcessInfo processInfo].processIdentifier;
            if (bundleId.length)
                for (NSRunningApplication* app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId])
                    if (app.processIdentifier != me) ++others;
            if (others == 0) {
                [win setFrameAutosaveName:kFrameName];
            } else {
                [win setFrameUsingName:kFrameName];
                const CGFloat step = 28.0 * static_cast<CGFloat>(std::min<NSUInteger>(others, 8));
                NSRect f = win.frame;
                f.origin.x += step;
                f.origin.y -= step;
                [win setFrame:f display:NO];
            }
        }
        impl_->window = win;
        NSView* root = win.contentView;

        NSStackView* bar = [[NSStackView alloc] initWithFrame:NSZeroRect];
        bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        bar.spacing = 4;
        bar.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->top_bar = bar;
        bar.edgeInsets = NSEdgeInsetsMake(0, 8, 0, 8);
        // Toolbar buttons: borderless SF Symbol (macOS 11+, 18pt medium) with the old glyph as the text fallback,
        // 44pt hit area, one neutral tint (apply_toolbar_colors). Symbol / description / fallback glyph / action.
        auto addBtn = [&](NSString* symbol, NSString* desc, NSString* fallback, SEL sel) -> NSButton* {
            NSImage* img = horeyeus::hy_symbol(symbol, desc, 18);
            NSButton* b = img ? [NSButton buttonWithImage:img target:ctrl action:sel]
                              : [NSButton buttonWithTitle:fallback target:ctrl action:sel];
            b.bordered = NO;
            [b setButtonType:NSButtonTypeMomentaryChange];
            if (img) b.imagePosition = NSImageOnly;
            b.font = [NSFont systemFontOfSize:19];  // text fallback only
            b.toolTip = desc;
            NSLayoutConstraint* bw = [b.widthAnchor constraintGreaterThanOrEqualToConstant:44];
            NSLayoutConstraint* bh = [b.heightAnchor constraintEqualToConstant:44];
            bw.active = YES;
            bh.active = YES;
            impl_->btn_size.push_back(bw);
            impl_->btn_size.push_back(bh);
            [bar addArrangedSubview:b];
            impl_->bar_buttons.push_back(b);
            return b;
        };
        addBtn(@"arrow.left", @"Back", @"\xE2\x86\x90", @selector(onBack:));
        addBtn(@"arrow.right", @"Forward", @"\xE2\x86\x92", @selector(onFwd:));
        addBtn(@"arrow.clockwise", @"Reload", @"\xE2\x86\xBB", @selector(onReload:));
        impl_->bar_buttons.back().toolTip = @"Reload (Cmd+R), Shift+click to bypass cache";
        addBtn(@"house", @"Home", @"\xE2\x8C\x82", @selector(onHome:));
        HoreyeusUrlCombo* urlField = [[HoreyeusUrlCombo alloc] initWithFrame:NSZeroRect];
        urlField.onFocus = ^(BOOL focused) {  // ctrl is a static local: referenced, not captured
            if (ctrl.impl) ctrl.impl->apply_url_box_style(focused);
        };
        urlField.usesDataSource = NO;
        urlField.completes = NO;
        urlField.hasVerticalScroller = NO;
        urlField.numberOfVisibleItems = 8;
        urlField.delegate = ctrl;
        urlField.target = ctrl; urlField.action = @selector(onUrlEnter:);
        urlField.translatesAutoresizingMaskIntoConstraints = NO;
        urlField.controlSize = NSControlSizeRegular;
        urlField.bezeled = NO;
        urlField.drawsBackground = NO;
        urlField.buttonBordered = NO;
        urlField.focusRingType = NSFocusRingTypeNone;
        // Address text: the same face as the rest of the chrome (Inter when installed, else the system font).
        urlField.font = [NSFont fontWithName:@"Inter-Medium" size:15]
                            ?: [NSFont fontWithName:@"Inter" size:15]
                            ?: [NSFont systemFontOfSize:15 weight:NSFontWeightMedium];
        impl_->url_field = urlField;
        // Address field box: the combo sits inside a 36pt pill (fill and border from apply_url_box_style).
        NSView* urlBox = [[NSView alloc] initWithFrame:NSZeroRect];
        urlBox.wantsLayer = YES;
        urlBox.translatesAutoresizingMaskIntoConstraints = NO;
        [urlBox addSubview:urlField];
        [NSLayoutConstraint activateConstraints:@[
            [urlBox.heightAnchor constraintEqualToConstant:36],
            [urlField.leadingAnchor constraintEqualToAnchor:urlBox.leadingAnchor constant:12],
            [urlField.trailingAnchor constraintEqualToAnchor:urlBox.trailingAnchor constant:-8],
            [urlField.centerYAnchor constraintEqualToAnchor:urlBox.centerYAnchor],
        ]];
        impl_->url_box = urlBox;
        [bar addArrangedSubview:urlBox];
        bar.alignment = NSLayoutAttributeCenterY;
        impl_->bookmark_btn = addBtn(@"star", @"Add bookmark", @"\xE2\x98\x86", @selector(onToggleBookmark:));
        impl_->privacy_btn = addBtn(@"shield", @"Privacy", @"\xE2\x98\xA5", @selector(onPrivacy:));
        impl_->privacy_btn.imagePosition = NSImageLeft;  // shield + tracker count
        impl_->downloads_btn = addBtn(@"arrow.down.circle", @"Downloads", @"\xE2\x86\x93", @selector(onDownloads:));
        impl_->downloads_btn.hidden = YES;               // shown once a download exists (update_toolbar_state)
        addBtn(@"plus", @"New tab", @"+", @selector(onNewTab:));  // only placed when Reskins -> New tab button is "toolbar"
        addBtn(@"puzzlepiece", @"Extensions", @"Ext", @selector(onExtensionsMenu:));
        addBtn(@"sparkles", @"PEROW AI", @"AI", @selector(onAi:));
        addBtn(@"gearshape", @"Settings", @"\xE2\x9A\x99", @selector(onSettings:));
        addBtn(@"ellipsis", @"Menu", @"\xE2\x8B\xAE", @selector(onMenu:));
        // Narrow windows: the stack view detaches the least-used buttons first (they stay in the ⋮ menu).
        // Order of bar_buttons: back, forward, reload, home, bookmark, privacy, downloads, new tab, extensions, AI, settings, menu.
        // (Share lives in the menu; onMenu's detached-button check uses indices 1 = forward, 3 = home.)
        bar.detachesHiddenViews = YES;
        [bar setClippingResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        {
            auto& bb = impl_->bar_buttons;
            const float prio[] = {NSStackViewVisibilityPriorityMustHold, 500, NSStackViewVisibilityPriorityMustHold, 300,
                                  400, 350, 450, 250, 200, 225, NSStackViewVisibilityPriorityMustHold, NSStackViewVisibilityPriorityMustHold};
            impl_->bar_prio.assign(prio, prio + sizeof(prio) / sizeof(prio[0]));
            for (size_t i = 0; i < bb.size() && i < sizeof(prio) / sizeof(prio[0]); ++i)
                [bar setVisibilityPriority:prio[i] forView:bb[i]];
            [urlBox setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                             forOrientation:NSLayoutConstraintOrientationHorizontal];
            // urlBox has no intrinsic width; the combo inside does, so it must give way too, and the box
            // must not hug, or the field would keep its width and the stack view would drop buttons first.
            [urlBox setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
            [urlField setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                               forOrientation:NSLayoutConstraintOrientationHorizontal];
            [urlBox.widthAnchor constraintGreaterThanOrEqualToConstant:120].active = YES;
        }
        impl_->apply_corner_style();

        NSTabView* tv = [[NSTabView alloc] initWithFrame:NSZeroRect];
        tv.translatesAutoresizingMaskIntoConstraints = NO;
        tv.tabViewType = NSNoTabsNoBorder;  // pages only: the pill tab strip below the toolbar replaces the native tabs
        tv.delegate = ctrl;
        impl_->tab_view = tv;
        // Pages sit in a split view: the right half is hidden until split screen is used.
        NSView* pane = [[NSView alloc] initWithFrame:NSZeroRect];
        pane.hidden = YES;
        impl_->split_pane = pane;
        NSSplitView* pages = [[NSSplitView alloc] initWithFrame:NSZeroRect];
        pages.vertical = YES;
        pages.dividerStyle = NSSplitViewDividerStyleThin;
        pages.translatesAutoresizingMaskIntoConstraints = NO;
        [pages addArrangedSubview:tv];
        [pages addArrangedSubview:pane];
        NSSearchField* find = [[NSSearchField alloc] initWithFrame:NSZeroRect];
        find.placeholderString = @"Find in page (Return = next, Shift+Return = previous, Esc = close)";
        find.sendsWholeSearchString = YES;
        find.target = ctrl; find.action = @selector(onFind:);
        find.translatesAutoresizingMaskIntoConstraints = NO;
        find.hidden = YES;
        impl_->find_field = find;
        impl_->find_h = [find.heightAnchor constraintEqualToConstant:0];
        HoreyeusTabStrip* strip = [[HoreyeusTabStrip alloc] initWithFrame:NSZeroRect];
        strip.controller = ctrl;
        [strip registerForDraggedTypes:@[kHoreyeusTabPasteboardType, NSPasteboardTypeURL, NSPasteboardTypeString]];
        strip.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        strip.alignment = NSLayoutAttributeCenterY;
        strip.spacing = 4;
        strip.edgeInsets = NSEdgeInsetsMake(0, 8, 0, 8);
        strip.translatesAutoresizingMaskIntoConstraints = NO;
        [strip setClippingResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        impl_->tab_strip = strip;
        NSTextField* toast = [NSTextField labelWithString:@"PEROW // 100% Free Native Browser (All Privacy Controls Opt-In)"];
        toast.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->toast_label = toast;
        NSTextField* cmd = [[NSTextField alloc] initWithFrame:NSZeroRect];
        cmd.placeholderString = @":isolate | :tor | :js | :scale 125 | :s | :rt | :rc | :theme | :q";
        cmd.target = ctrl; cmd.action = @selector(onCmdEnter:);
        cmd.translatesAutoresizingMaskIntoConstraints = NO;
        impl_->cmd_field = cmd;
        [cmd setHidden:!impl_->config.vim_mode_enabled];

        impl_->bar_h = [bar.heightAnchor constraintEqualToConstant:52];
        impl_->toast_h = [toast.heightAnchor constraintEqualToConstant:18];
        impl_->cmd_h = [cmd.heightAnchor constraintEqualToConstant:(impl_->config.vim_mode_enabled ? 26 : 0)];
        NSView* spl = [[NSView alloc] initWithFrame:NSZeroRect];
        NSView* spr = [[NSView alloc] initWithFrame:NSZeroRect];
        for (NSView* sp in @[spl, spr]) {
            sp.translatesAutoresizingMaskIntoConstraints = NO;
            [sp setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
        }
        impl_->spacer_l = spl;
        impl_->spacer_r = spr;
        impl_->root_view = root;
        impl_->pages_view = pages;
        impl_->find_view = find;
        [root addSubview:bar]; [root addSubview:strip]; [root addSubview:pages]; [root addSubview:find]; [root addSubview:toast]; [root addSubview:cmd];
        // 1pt separators: along the tab strip and under the toolbar (colour from apply_toolbar_colors, position
        // from apply_layout, which follows the tab placement).
        NSView* strip_sep = [[NSView alloc] initWithFrame:NSZeroRect];
        NSView* bar_sep = [[NSView alloc] initWithFrame:NSZeroRect];
        for (NSView* line in @[strip_sep, bar_sep]) {
            line.wantsLayer = YES;
            line.translatesAutoresizingMaskIntoConstraints = NO;
            [root addSubview:line];
        }
        impl_->strip_line = strip_sep;
        impl_->bar_line = bar_sep;
        // Bookmarks bar: a row under the toolbar (apply_layout places it, apply_bookmarks_bar sizes it). Its buttons are
        // arranged in a stack view that drops the last ones when the window is narrow.
        NSView* bmbar = [[NSView alloc] initWithFrame:NSZeroRect];
        bmbar.translatesAutoresizingMaskIntoConstraints = NO;
        bmbar.wantsLayer = YES;
        bmbar.layer.masksToBounds = YES;
        NSStackView* bmstack = [[NSStackView alloc] initWithFrame:NSZeroRect];
        bmstack.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        bmstack.alignment = NSLayoutAttributeCenterY;
        bmstack.spacing = 2;
        bmstack.edgeInsets = NSEdgeInsetsMake(0, 8, 0, 8);
        bmstack.detachesHiddenViews = YES;
        bmstack.translatesAutoresizingMaskIntoConstraints = NO;
        [bmstack setClippingResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        [bmbar addSubview:bmstack];
        [NSLayoutConstraint activateConstraints:@[
            [bmstack.leadingAnchor constraintEqualToAnchor:bmbar.leadingAnchor],
            [bmstack.trailingAnchor constraintEqualToAnchor:bmbar.trailingAnchor],
            [bmstack.topAnchor constraintEqualToAnchor:bmbar.topAnchor],
            [bmstack.bottomAnchor constraintEqualToAnchor:bmbar.bottomAnchor],
        ]];
        [root addSubview:bmbar];
        impl_->bm_bar = bmbar;
        impl_->bm_stack = bmstack;
        impl_->bm_h = [bmbar.heightAnchor constraintEqualToConstant:0];
        [NSLayoutConstraint activateConstraints:@[
            [bar.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [bar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            impl_->bar_h,
            [bar_sep.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
            [bar_sep.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            [bar_sep.bottomAnchor constraintEqualToAnchor:bar.bottomAnchor],
            [bar_sep.heightAnchor constraintEqualToConstant:1],
            [pages.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
            [find.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:6],
            [find.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-140],  // room for the count and "Aa" (port_mac_part0.inc)
            [find.bottomAnchor constraintEqualToAnchor:toast.topAnchor],
            impl_->find_h,
            [toast.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:6],
            [toast.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-6],
            [toast.bottomAnchor constraintEqualToAnchor:cmd.topAnchor constant:-2],
            impl_->toast_h,
            [cmd.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:4],
            [cmd.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-4],
            [cmd.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-4],
            impl_->cmd_h,
        ]];

        std::string start_url = initial_url.empty() ? impl_->config.homepage : normalize_input_url(initial_url, impl_->config);
        HoreyeusBaseMacController* controller = ctrl;
        impl_->create_tab = [controller](const std::string& u, bool iso, bool tor) {
            [controller createTabWithUrl:[NSString stringWithUTF8String:u.c_str()] isolated:iso tor:tor];
        };
        impl_->replace_view = [controller](size_t i, const std::string& u) { [controller replaceViewAt:i withUrl:u]; };
        impl_->refresh_tabs = [controller]() { [controller rebuildTabStrip]; };
        impl_->rebuild_bm_bar = [controller]() { [controller rebuildBookmarksBar]; };
        impl_->refresh_ai_panel = [controller]() { [controller refreshAiPanelIfStale]; };
        impl_->close_ai_panel = [controller]() { [controller closeAiPanel]; };
        impl_->wake_view = [controller](WKWebView* v) { [controller p1TabShown:v]; };
        std::vector<std::string> reopen;
        // restored tabs (and their tab groups), start page, first run (part 1)
        [ctrl p1OpenInitialTabs:initial_url start:start_url reopen:&reopen];
        impl_->init_ai();
        // Linux 2.7.0 part 0 widgets: match-case and count in the find row, zoom chip, memory saver timer.
        impl_->p0_find_install(root, find, ctrl, @selector(onFindCase:));
        impl_->p0_install_zoom_chip(impl_->url_box);
        impl_->p0_zoom_chip_set(impl_->config.default_zoom, impl_->config.default_zoom);
        impl_->p0_start_timers();  // memory saver
        [ctrl p1MaybeAiOnboarding:reopen];  // the AI choice opens by itself once per options revision
        impl_->apply_layout();          // tab placement and toolbar order; also palette tint + tab strip (needs the first tab)
        impl_->apply_bookmarks_bar();
        impl_->update_toolbar_state();
        // Icons of bookmarks that have none yet are fetched a few seconds after start, off the main thread.
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [controller fetchMissingBookmarkIcons]; });
        [ctrl buildMainMenu];
        win.delegate = ctrl;  // windowShouldClose: asks before closing several tabs
        [ctrl p1AddLinkBar];
        [ctrl p1StartTimers];  // crash lock, autosave (the memory saver timer is part 0's)
        ctrl.keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:(NSEventMaskKeyDown | NSEventMaskFlagsChanged)
                                                                handler:^NSEvent*(NSEvent* e) { return [controller handleKey:e]; }];
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        [ctrl flushPendingOpenUrls];
    }
}

void BrowserApp::run() { @autoreleasepool { [NSApp run]; } }

} // namespace horeyeus

#endif // defined(__APPLE__)
