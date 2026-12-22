#pragma once

// Prowseir Passkeys — OS secret for the PIN KEK on Linux (Secret Service: GNOME Keyring, KWallet...).
//
// A random 32-byte secret is stored in the user's default keyring collection and mixed into the KEK
// (Authenticator::derive_kek), so a copied passkeys.json alone is not enough for an offline PIN guess.
// libsecret is loaded at runtime (dlopen "libsecret-1.so.0"): it is not a build dependency, and without
// it (or without a Secret Service on the session bus) new stores are unbound and the core asks for the
// stricter PIN (at least 8 characters, not only digits). Only called on the ceremony worker thread; the
// sync calls may block while the keyring shows its own unlock prompt.

#if defined(__linux__)

#include "passkeys.hpp"

#include <dlfcn.h>

#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>

namespace horeyeus {
namespace passkeys {

class LibsecretOsSecretStore final : public OsSecretStore {
public:
    // ==================== OSSECRETSTORE API ====================
    std::string provider() const override { return "secret-service"; }

    bool available() override {
        if (!api().ok) return false;
        const char* bus = std::getenv("DBUS_SESSION_BUS_ADDRESS");
        if (bus && *bus) return true;
        const char* rt = std::getenv("XDG_RUNTIME_DIR");
        if (!rt || !*rt) return false;
        std::error_code ec;
        return std::filesystem::exists(std::filesystem::path(rt) / "bus", ec);
    }

    bool store(const std::string& id, const Bytes& secret) override {
        if (!available() || id.empty() || secret.empty()) return false;
        const Api& a = api();
        std::string text = b64url_encode(secret);
        void* err = nullptr;
        const int ok = a.store(&schema(), nullptr /* default collection */, "HorEYEuS Passkeys key protection",
                               text.c_str(), nullptr, &err, "application", kApplication, "store-id", id.c_str(),
                               static_cast<const char*>(nullptr));
        secure_wipe(text);
        if (err && a.error_free) a.error_free(err);
        return ok != 0 && !err;
    }

    bool load(const std::string& id, Bytes& secret) override {
        secure_wipe(secret);
        if (!available() || id.empty()) return false;
        const Api& a = api();
        void* err = nullptr;
        char* pw = a.lookup(&schema(), nullptr, &err, "application", kApplication, "store-id", id.c_str(),
                            static_cast<const char*>(nullptr));
        if (err && a.error_free) a.error_free(err);
        if (!pw) return false;
        const bool ok = b64url_decode(std::string(pw), secret);
        a.password_free(pw);  // libsecret wipes it
        if (!ok) secure_wipe(secret);
        return ok && !secret.empty();
    }

private:
    // ==================== LIBSECRET ABI AND RUNTIME BINDING ====================
    // Mirrors the libsecret structures by hand and loads the library with dlopen.
    static constexpr const char* kApplication = "org.horeyeus.passkeys";

    // ABI of libsecret's SecretSchema (secret-schema.h): stable since libsecret 0.7.
    struct SchemaAttribute {
        const char* name;
        int type;  // SECRET_SCHEMA_ATTRIBUTE_STRING = 0
    };
    struct Schema {
        const char* name;
        int flags;  // SECRET_SCHEMA_NONE = 0
        SchemaAttribute attributes[32];
        int reserved;
        void* reserved1;
        void* reserved2;
        void* reserved3;
        void* reserved4;
        void* reserved5;
        void* reserved6;
        void* reserved7;
    };
    using StoreFn = int (*)(const Schema*, const char*, const char*, const char*, void*, void**, ...);
    using LookupFn = char* (*)(const Schema*, void*, void**, ...);
    using PasswordFreeFn = void (*)(char*);
    using ErrorFreeFn = void (*)(void*);

    struct Api {
        bool ok = false;
        StoreFn store = nullptr;
        LookupFn lookup = nullptr;
        PasswordFreeFn password_free = nullptr;
        ErrorFreeFn error_free = nullptr;
    };

    static const Api& api() {
        static const Api a = [] {
            Api r;
            void* h = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
            if (!h) return r;  // intentionally never dlclose'd
            r.store = reinterpret_cast<StoreFn>(dlsym(h, "secret_password_store_sync"));
            r.lookup = reinterpret_cast<LookupFn>(dlsym(h, "secret_password_lookup_sync"));
            r.password_free = reinterpret_cast<PasswordFreeFn>(dlsym(h, "secret_password_free"));
            r.error_free = reinterpret_cast<ErrorFreeFn>(dlsym(RTLD_DEFAULT, "g_error_free"));
            if (!r.error_free) r.error_free = reinterpret_cast<ErrorFreeFn>(dlsym(h, "g_error_free"));
            r.ok = r.store && r.lookup && r.password_free;
            return r;
        }();
        return a;
    }

    static const Schema& schema() {
        static const Schema s = [] {
            Schema x{};
            x.name = "org.horeyeus.Passkeys";
            x.flags = 0;
            x.attributes[0] = {"application", 0};
            x.attributes[1] = {"store-id", 0};
            x.attributes[2] = {nullptr, 0};
            return x;
        }();
        return s;
    }
};

}  // namespace passkeys
}  // namespace horeyeus

#endif  // __linux__
