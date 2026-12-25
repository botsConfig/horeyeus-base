#pragma once
// Local-AI model tiers and the ONE place that states how much memory they need. Everything that shows a RAM or disk
// figure for the free local AI (the tier choice reason, the AI page text and model list, the hardware status the page
// polls) takes the number and the wording from here, so two places can no longer disagree.
//
// Units: "GB" in the user interface means 1024 MB (what the system monitor shows). The tiers store megabytes (MB).
// A requirement is rounded UP and an amount the user has is rounded DOWN, so "needs 3.9 GB, you have 3.9 GB" cannot
// be shown for a computer that was refused.
// Header-only, no platform includes, so pages and tests can use it.
#include <cstdint>
#include <string>
#include <vector>

namespace horeyeus::ai {

struct Tier {
    std::string name;  // tiny | light | small | medium
    std::string model; // Ollama model tag (Apache-2.0 Qwen2.5 family, redistribution allowed)
    std::uint64_t need_mb = 0; // RAM the model itself uses once loaded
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

// A tier is only chosen when its need_mb fits in 1/kFreeRamHeadroomFactor of the FREE RAM, so the browser keeps room.
inline constexpr std::uint64_t kFreeRamHeadroomFactor = 2;

// Free RAM (MB) a computer must have for the tier to be chosen automatically.
inline std::uint64_t free_ram_needed_mb(const Tier& t) { return t.need_mb * kFreeRamHeadroomFactor; }

inline std::string tenths_text(std::uint64_t tenths) { return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10); }
// MB -> "3.9" (GB, one decimal). Up for requirements, down for what the user has, nearest for totals and sizes.
inline std::string gb_text_up(std::uint64_t mb) { return tenths_text((mb * 10 + 1023) / 1024); }
inline std::string gb_text_down(std::uint64_t mb) { return tenths_text(mb * 10 / 1024); }
inline std::string gb_text_near(std::uint64_t mb) { return tenths_text((mb * 10 + 512) / 1024); }

// "3.9 GB" of free RAM the tier needs before it is picked, e.g. for a refusal reason or the model list.
inline std::string free_ram_needed_text(const Tier& t) { return gb_text_up(free_ram_needed_mb(t)) + " GB"; }
// Download size of the tier, e.g. "1.0 GB".
inline std::string download_size_text(const Tier& t) { return gb_text_up(t.disk_mb) + " GB"; }

// Label of a tier in the model list: "Tiny: qwen2.5 1.5B (needs about 3.9 GB free RAM)".
inline std::string tier_model_label(const Tier& t) {
    std::string name = t.name;
    if (!name.empty()) name[0] = static_cast<char>(name[0] >= 'a' && name[0] <= 'z' ? name[0] - 'a' + 'A' : name[0]);
    std::string model = t.model;
    for (char& c : model) if (c == ':') c = ' ';
    if (!model.empty() && model.back() == 'b') model.back() = 'B';
    return name + ": " + model + " (needs about " + free_ram_needed_text(t) + " free RAM)";
}

// The one sentence on the AI page about memory, built from the smallest tier.
inline std::string local_ram_note() {
    const Tier& t = tiers().front();
    return "The smallest model (" + t.model + ") uses about " + gb_text_up(t.need_mb) + " GB of RAM, so Prowseir only picks it when about " +
           free_ram_needed_text(t) + " of RAM is free; the rest stays free for the browser. Bigger models need more.";
}

} // namespace horeyeus::ai
