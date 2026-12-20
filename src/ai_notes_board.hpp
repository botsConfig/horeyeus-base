#pragma once
// Adds AI research notes to the built-in Notes board (horeyeus://notes, notes_boards.json) so the companion's
// findings show up as note cards next to the user's own. Native side only; the page re-reads the file when opened.
#include "notes_page.hpp"
#include "passkeys.hpp"

#include <filesystem>
#include <mutex>
#include <string>

namespace horeyeus::ai {

inline constexpr const char* kAiBoardId = "brd-prowseir-ai";
inline constexpr std::size_t kAiBoardMaxCards = 200;

inline std::mutex& notes_board_mutex() { static std::mutex m; return m; }

// Appends one card (a clip card when source_url is an http(s) link) to the board "Prowseir AI research".
// Returns "" on success or a short error.
inline std::string add_note_to_board(const std::filesystem::path& store_file, std::string title, std::string text,
                                     const std::string& source_url) {
    using passkeys::Json;
    if (title.size() > 120) title.resize(120);
    if (text.size() > 4000) text.resize(4000);
    if (title.empty() && text.empty()) return "empty note";
    std::lock_guard<std::mutex> lock(notes_board_mutex());
    Json store = Json::object();
    const std::string raw = load_notes_store_json(store_file);
    if (!raw.empty()) {
        Json parsed;
        if (passkeys::json_parse(raw, parsed) && parsed.is_object()) store = parsed;
        else return "notes store is unreadable";
    }
    Json boards = Json::array();
    if (const Json* b = store.find("boards"); b && b->is_array()) boards = *b;
    Json* board = nullptr;
    for (auto& b : boards.items)
        if (b.is_object() && b.get_string("id") == kAiBoardId) { board = &b; break; }
    if (!board) {
        Json nb = Json::object();
        nb.set("id", kAiBoardId).set("name", "Prowseir AI research");
        nb.set("elements", Json::array()).set("links", Json::array());
        boards.push(std::move(nb));
        board = &boards.items.back();
    }
    Json elements = Json::array();
    if (const Json* e = board->find("elements"); e && e->is_array()) elements = *e;
    if (elements.items.size() >= kAiBoardMaxCards) return "the AI board is full (200 cards)";
    const std::size_t n = elements.items.size();
    const bool link = source_url.rfind("http://", 0) == 0 || source_url.rfind("https://", 0) == 0;
    Json el = Json::object();
    el.set("id", "ai" + std::to_string(static_cast<long long>(std::time(nullptr))) + "n" + std::to_string(n));
    el.set("type", link ? "clip" : "note");
    el.set("x", static_cast<double>((n % 4) * 280)).set("y", static_cast<double>((n / 4) * 200));
    el.set("w", 250.0).set("h", 170.0);
    el.set("title", title).set("body", text);
    el.set("font", "sans").set("fontSize", 14).set("shape", "box");
    el.set("bg", "#1e2432").set("fg", "#eaf0fb").set("z", 1).set("locked", false);
    if (link && source_url.size() <= 2000) el.set("url", source_url);
    elements.push(std::move(el));
    board->set("elements", std::move(elements));
    store.set("boards", std::move(boards));
    if (!store.find("activeBoardId")) store.set("activeBoardId", kAiBoardId);
    if (!save_notes_store_json(store.dump(), store_file)) return "could not save the notes board";
    return "";
}

}  // namespace horeyeus::ai
