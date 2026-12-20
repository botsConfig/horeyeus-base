#pragma once
// AI companion core: secret redaction, sandbox file tools, onboarding flag, hardware tier choice.
// Header-only, no UI and no network, so it can be unit tested. Secrets themselves live in ai_secrets.hpp.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

namespace horeyeus::ai {

namespace fs = std::filesystem;

// Bump when a release adds a new AI mode option; users who answered an older revision are asked once more.
constexpr int kOnboardingRevision = 1;
constexpr char kGatewayTokenPrefix[] = "hya_"; // per-user gateway token prefix (never stored in files)
constexpr std::size_t kMaxFileBytes = 512 * 1024;
constexpr std::size_t kMaxSandboxEntries = 2000;

// ---------- Redaction ----------------------------------------------------------------------------------------
inline bool is_token_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '=' || c == '+' || c == '/';
}

// Replaces secrets with [redacted]: Anthropic keys (sk-ant-...), other sk- keys, gateway tokens (hya_...),
// and the value after "Bearer ", "x-api-key:" or "authorization:". Run on EVERYTHING written to history,
// notes, files, logs and uploads.
inline std::string redact(const std::string& in) {
    static const char* const kPrefixes[] = {"sk-ant-", "sk-", kGatewayTokenPrefix};
    static const char* const kLabels[] = {"bearer ", "x-api-key:", "x-api-key=", "authorization:", "api_key=", "apikey="};
    std::string lower(in.size(), ' ');
    for (std::size_t i = 0; i < in.size(); ++i) lower[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(in[i])));
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;
    while (i < in.size()) {
        bool hit = false;
        for (const char* label : kLabels) {
            const std::size_t n = std::char_traits<char>::length(label);
            if (lower.compare(i, n, label) == 0) {
                std::size_t j = i + n;
                while (j < in.size() && (in[j] == ' ' || in[j] == '\t')) ++j;
                if (lower.compare(j, 7, "bearer ") == 0) j += 7; // "authorization: Bearer xyz"
                std::size_t k = j;
                while (k < in.size() && is_token_char(in[k])) ++k;
                if (k - j >= 8) { // ignore ordinary words after "Bearer "
                    out.append(in, i, j - i);
                    out += "[redacted]";
                    i = k;
                    hit = true;
                }
                break;
            }
        }
        if (hit) continue;
        const bool boundary = i == 0 || !is_token_char(in[i - 1]);
        if (boundary) {
            for (const char* pre : kPrefixes) {
                const std::size_t n = std::char_traits<char>::length(pre);
                if (in.compare(i, n, pre) != 0) continue;
                std::size_t k = i + n;
                while (k < in.size() && is_token_char(in[k])) ++k;
                if (k - (i + n) >= 8) {
                    out += "[redacted]";
                    i = k;
                    hit = true;
                }
                break;
            }
        }
        if (hit) continue;
        out.push_back(in[i++]);
    }
    return out;
}

// ---------- Onboarding flag ----------------------------------------------------------------------------------
// `onboarded` is cfg.ai_onboarded_version: empty on first run, else the revision the user last answered.
inline bool needs_onboarding(const std::string& onboarded) {
    if (onboarded.empty()) return true;
    try { return std::stoi(onboarded) < kOnboardingRevision; } catch (...) { return true; }
}
inline std::string onboarding_done_value() { return std::to_string(kOnboardingRevision); }

// The paid Claude subscription needs the gateway on horeyeus.com, which is not live yet: the option is shown as
// "coming soon" and every path that would use it is refused. Flip this when the gateway ships.
inline constexpr bool kSubscriptionAvailable = false;

// ---------- Hardware and local-model tiers -------------------------------------------------------------------
struct Hardware {
    std::uint64_t ram_total_mb = 0;
    std::uint64_t ram_free_mb = 0; // available, not just unused
    unsigned cores = 0;
    std::uint64_t disk_free_mb = 0;
};

struct Tier {
    std::string name;  // tiny | small | medium
    std::string model; // Ollama model tag (Apache-2.0 Qwen2.5 family, redistribution allowed)
    std::uint64_t need_mb = 0; // RAM the model needs when loaded
    std::uint64_t disk_mb = 0; // download size
};

inline const std::vector<Tier>& tiers() {
    static const std::vector<Tier> kTiers = {
        {"tiny", "qwen2.5:1.5b", 2000, 1000},
        {"light", "qwen2.5:3b", 3500, 1900},
        {"small", "qwen2.5:7b", 6000, 4700},
        {"medium", "qwen2.5:14b", 11000, 9000},
    };
    return kTiers;
}

struct TierChoice {
    bool ok = false;
    Tier tier;
    std::string reason; // why the free option is disabled, shown in onboarding
};

// Largest tier whose RAM need fits in 50% of FREE RAM, so the browser keeps room; disk must also fit.
inline TierChoice pick_tier(const Hardware& hw) {
    TierChoice c;
    const std::uint64_t budget = hw.ram_free_mb / 2;
    for (const Tier& t : tiers()) {
        if (t.need_mb <= budget && (hw.disk_free_mb == 0 || t.disk_mb + 512 <= hw.disk_free_mb)) {
            c.ok = true;
            c.tier = t;
        }
    }
    if (!c.ok) {
        const Tier& min = tiers().front();
        std::ostringstream o;
        if (budget < min.need_mb) {
            o << "needs about " << (min.need_mb * 2 / 1024) << " GB free RAM, you have "
              << (hw.ram_free_mb / 1024) << "." << ((hw.ram_free_mb % 1024) * 10 / 1024) << " GB";
        } else {
            o << "needs about " << ((min.disk_mb + 512) / 1024 + 1) << " GB free disk space";
        }
        c.reason = o.str();
    }
    return c;
}

inline Hardware scan_hardware(const std::string& disk_path) {
    Hardware hw;
    hw.cores = std::max(1u, std::thread::hardware_concurrency());
#if defined(_WIN32)
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (GlobalMemoryStatusEx(&m)) {
        hw.ram_total_mb = m.ullTotalPhys / (1024 * 1024);
        hw.ram_free_mb = m.ullAvailPhys / (1024 * 1024);
    }
#elif defined(__APPLE__)
    std::uint64_t mem = 0;
    std::size_t len = sizeof(mem);
    if (sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0) {
        hw.ram_total_mb = mem / (1024 * 1024);
        // Available = free + inactive + speculative pages (what the system hands out without swapping).
        vm_statistics64_data_t vm{};
        mach_msg_type_number_t cnt = HOST_VM_INFO64_COUNT;
        if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &cnt) == KERN_SUCCESS) {
            const std::uint64_t pages = static_cast<std::uint64_t>(vm.free_count) + vm.inactive_count + vm.speculative_count;
            hw.ram_free_mb = pages * static_cast<std::uint64_t>(vm_page_size) / (1024 * 1024);
        } else {
            hw.ram_free_mb = hw.ram_total_mb / 2;
        }
    }
#else
    std::ifstream in("/proc/meminfo");
    std::string key;
    std::uint64_t kb = 0;
    std::string unit;
    while (in >> key >> kb >> unit) {
        if (key == "MemTotal:") hw.ram_total_mb = kb / 1024;
        if (key == "MemAvailable:") hw.ram_free_mb = kb / 1024;
    }
#endif
    std::error_code ec;
    const auto sp = fs::space(disk_path.empty() ? fs::path(".") : fs::path(disk_path), ec);
    if (!ec) hw.disk_free_mb = sp.available / (1024 * 1024);
    return hw;
}

// ---------- Sandbox ------------------------------------------------------------------------------------------
struct ToolResult {
    bool ok = false;
    std::string data; // file text, listing or created path
    std::string error;
};
inline ToolResult tool_ok(std::string data = "") { return {true, std::move(data), ""}; }
inline ToolResult tool_err(std::string e) { return {false, "", std::move(e)}; }

inline const char* default_claude_md(bool short_version) {
    if (short_version) {
        return "# Prowseir AI house rules (short)\n"
               "- Work only inside this folder: notes/, research/, docs/.\n"
               "- Answer briefly. Cite source URLs for facts.\n"
               "- Save research as Markdown in research/. Never write secrets or keys.\n";
    }
    return "# Prowseir AI house rules\n\n"
           "You are the assistant built into the Prowseir browser. You work only inside this sandbox folder.\n\n"
           "## Folders\n- notes/ one Markdown file per day or topic, each entry with source URL and date\n"
           "- research/ sourced answers with numbered links\n- docs/ documents the user asks for\n\n"
           "## Rules\n- Never read or write outside this folder. Never run programs.\n"
           "- Cite a source link for every web fact. Say when you are unsure.\n"
           "- Organise only by proposing a list of moves; the user presses Apply.\n"
           "- Never write API keys, tokens or passwords into any file or reply.\n"
           "- Keep answers short and in the user's language.\n";
}

class Sandbox {
public:
    explicit Sandbox(fs::path root) : root_(std::move(root)) {}
    const fs::path& root() const { return root_; }

    // Creates the layout on first run. Existing files (including an edited claude.md) are kept.
    bool ensure_layout() const {
        std::error_code ec;
        for (const char* d : {"", "notes", "research", "docs", ".ai", ".ai/undo"}) fs::create_directories(root_ / d, ec);
        if (ec) return false;
        const fs::path md = root_ / "claude.md";
        if (!fs::exists(md, ec)) {
            std::ofstream out(md, std::ios::binary);
            out << default_claude_md(false);
            if (!out) return false;
        }
        const fs::path md_short = root_ / ".ai" / "claude.short.md";
        if (!fs::exists(md_short, ec)) {
            std::ofstream out(md_short, std::ios::binary);
            out << default_claude_md(true);
        }
        return true;
    }

    // Maps a model-supplied relative path to a real path inside the sandbox, or nullopt. Refuses absolute paths,
    // "..", drive letters, NUL bytes, the internal ".ai" folder and any symlink that leads out of the sandbox.
    std::optional<fs::path> resolve(const std::string& rel, bool allow_internal = false) const {
        if (rel.find('\0') != std::string::npos || rel.size() > 400) return std::nullopt;
        if (!rel.empty() && (rel[0] == '/' || rel[0] == '\\' || rel[0] == '~')) return std::nullopt;
        if (rel.size() >= 2 && rel[1] == ':') return std::nullopt;
        std::string norm = rel;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        std::vector<std::string> parts;
        std::stringstream ss(norm);
        std::string part;
        while (std::getline(ss, part, '/')) {
            if (part.empty() || part == ".") continue;
            if (part == "..") return std::nullopt;
            if (!allow_internal && part == ".ai") return std::nullopt;
            parts.push_back(part);
        }
        std::error_code ec;
        const fs::path real_root = fs::weakly_canonical(root_, ec);
        if (ec) return std::nullopt;
        fs::path p = real_root;
        for (const auto& s : parts) p /= s;
        const fs::path real = fs::weakly_canonical(p, ec); // follows symlinks in the part that exists
        if (ec || !inside(real_root, real)) return std::nullopt;
        return real;
    }

    ToolResult read_file(const std::string& rel) const {
        auto p = resolve(rel);
        if (!p) return tool_err("path not allowed");
        std::error_code ec;
        if (!fs::is_regular_file(*p, ec)) return tool_err("not a file");
        if (fs::file_size(*p, ec) > kMaxFileBytes) return tool_err("file too large");
        std::ifstream in(*p, std::ios::binary);
        std::stringstream buf;
        buf << in.rdbuf();
        return tool_ok(buf.str());
    }

    ToolResult write_file(const std::string& rel, const std::string& text) const {
        auto p = resolve(rel);
        if (!p || *p == fs::weakly_canonical(root_)) return tool_err("path not allowed");
        const std::string clean = redact(text); // secrets never reach a file
        if (clean.size() > kMaxFileBytes) return tool_err("file too large");
        std::error_code ec;
        const bool existed = fs::is_regular_file(*p, ec);
        if (!existed && count_entries() >= kMaxSandboxEntries) return tool_err("too many files in sandbox");
        if (fs::is_directory(*p, ec)) return tool_err("is a directory");
        std::string backup;
        if (existed) backup = save_backup(*p);
        fs::create_directories(p->parent_path(), ec);
        const fs::path tmp = p->string() + ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << clean;
            if (!out) { fs::remove(tmp, ec); return tool_err("write failed"); }
        }
        fs::rename(tmp, *p, ec);
        if (ec) { fs::remove(tmp, ec); return tool_err("write failed"); }
        journal("write", rel, existed ? "" : "new", backup);
        return tool_ok(rel);
    }

    ToolResult make_dir(const std::string& rel) const {
        auto p = resolve(rel);
        if (!p) return tool_err("path not allowed");
        std::error_code ec;
        if (fs::exists(*p, ec)) return tool_err("already exists");
        fs::create_directories(*p, ec);
        if (ec) return tool_err("cannot create folder");
        journal("mkdir", rel, "", "");
        return tool_ok(rel);
    }

    ToolResult move_file(const std::string& from, const std::string& to) const {
        auto a = resolve(from);
        auto b = resolve(to);
        if (!a || !b) return tool_err("path not allowed");
        std::error_code ec;
        if (!fs::exists(*a, ec)) return tool_err("source missing");
        if (fs::exists(*b, ec)) return tool_err("target exists");
        fs::create_directories(b->parent_path(), ec);
        fs::rename(*a, *b, ec);
        if (ec) return tool_err("move failed");
        journal("move", from, to, "");
        return tool_ok(to);
    }

    ToolResult list_dir(const std::string& rel) const {
        auto p = resolve(rel);
        if (!p) return tool_err("path not allowed");
        std::error_code ec;
        if (!fs::is_directory(*p, ec)) return tool_err("not a folder");
        std::vector<std::string> names;
        for (const auto& e : fs::directory_iterator(*p, ec)) {
            const std::string n = e.path().filename().string();
            if (n == ".ai" || (n.size() > 4 && n.compare(n.size() - 4, 4, ".tmp") == 0)) continue;
            names.push_back(e.is_directory(ec) ? n + "/" : n);
            if (names.size() >= 500) break;
        }
        std::sort(names.begin(), names.end());
        std::string out;
        for (const auto& n : names) out += n + "\n";
        return tool_ok(out);
    }

    // Undoes the newest journal entry (write, mkdir or move). Returns what was undone.
    ToolResult undo_last() const {
        const fs::path jp = root_ / ".ai" / "journal.tsv";
        std::ifstream in(jp, std::ios::binary);
        std::vector<std::string> lines;
        for (std::string l; std::getline(in, l);) if (!l.empty()) lines.push_back(l);
        in.close();
        if (lines.empty()) return tool_err("nothing to undo");
        std::vector<std::string> f;
        std::stringstream ss(lines.back());
        for (std::string x; std::getline(ss, x, '\t');) f.push_back(x);
        while (f.size() < 5) f.push_back("");
        const std::string &op = f[1], a = unesc(f[2]), b = unesc(f[3]), backup = f[4];
        ToolResult r = tool_err("cannot undo");
        std::error_code ec;
        if (op == "move") {
            auto pa = resolve(a), pb = resolve(b);
            if (pa && pb && fs::exists(*pb, ec) && !fs::exists(*pa, ec)) {
                fs::rename(*pb, *pa, ec);
                if (!ec) r = tool_ok("moved back " + a);
            }
        } else if (op == "write") {
            auto pa = resolve(a);
            if (pa) {
                if (b == "new") { fs::remove(*pa, ec); if (!ec) r = tool_ok("removed " + a); }
                else if (!backup.empty()) {
                    fs::copy_file(root_ / ".ai" / "undo" / backup, *pa, fs::copy_options::overwrite_existing, ec);
                    if (!ec) r = tool_ok("restored " + a);
                }
            }
        } else if (op == "mkdir") {
            auto pa = resolve(a);
            if (pa && fs::is_empty(*pa, ec)) { fs::remove(*pa, ec); if (!ec) r = tool_ok("removed folder " + a); }
        }
        if (r.ok) { // drop the undone line
            lines.pop_back();
            std::ofstream out(jp, std::ios::binary | std::ios::trunc);
            for (const auto& l : lines) out << l << "\n";
        }
        return r;
    }

    std::size_t count_entries() const {
        std::error_code ec;
        std::size_t n = 0;
        for (auto it = fs::recursive_directory_iterator(root_, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (it->path().filename() == ".ai") { it.disable_recursion_pending(); continue; }
            ++n;
        }
        return n;
    }

    // Removes everything the AI made. claude.md and the layout come back through ensure_layout().
    bool clear() const {
        std::error_code ec;
        fs::remove_all(root_, ec);
        return !ec && ensure_layout();
    }

private:
    fs::path root_;

    static bool inside(const fs::path& root, const fs::path& p) {
        auto r = root.begin();
        auto q = p.begin();
        for (; r != root.end(); ++r, ++q) {
            if (q == p.end() || *q != *r) return false;
        }
        return true;
    }
    static std::string esc(const std::string& s) {
        std::string o;
        for (char c : s) { if (c == '\t' || c == '\n' || c == '\r' || c == '\\') o += '\\', o += (c == '\t' ? 't' : c == '\n' ? 'n' : c == '\r' ? 'r' : '\\'); else o += c; }
        return o;
    }
    static std::string unesc(const std::string& s) {
        std::string o;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) { char n = s[++i]; o += n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n; }
            else o += s[i];
        }
        return o;
    }
    std::string save_backup(const fs::path& file) const {
        std::error_code ec;
        const std::string id = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        fs::create_directories(root_ / ".ai" / "undo", ec);
        fs::copy_file(file, root_ / ".ai" / "undo" / id, fs::copy_options::overwrite_existing, ec);
        return ec ? std::string() : id;
    }
    void journal(const std::string& op, const std::string& a, const std::string& b, const std::string& backup) const {
        std::error_code ec;
        fs::create_directories(root_ / ".ai", ec);
        std::ofstream out(root_ / ".ai" / "journal.tsv", std::ios::binary | std::ios::app);
        out << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count()
            << "\t" << op << "\t" << esc(redact(a)) << "\t" << esc(redact(b)) << "\t" << backup << "\n";
    }
};

} // namespace horeyeus::ai
