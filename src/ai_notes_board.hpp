#pragma once
// Adds AI research notes to the built-in Notes board (perow://notes, notes_boards.json) so the companion's
// findings show up as note cards next to the user's own. Native side only; the page re-reads the file when opened.
// Besides the single research card (add_note_to_board) the companion can build whole boards: mind-map topics,
// checklists, notes, clips and the lines between them (apply_board_plan). It gives no coordinates; notes_layout places
// everything without overlap.
#include "ai_agent.hpp"
#include "notes_page.hpp"
#include "passkeys.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace horeyeus::ai {

inline constexpr const char* kAiBoardId = "brd-perow-ai";  // older files: migrate_legacy_board_ids
inline constexpr std::size_t kAiBoardMaxCards = 200;

inline std::mutex& notes_board_mutex() { static std::mutex m; return m; }

// ---------- Revisions, modification times and tombstones (stale-tab safe saves) -----------------------------------
// The stored document carries "rev" (a counter the host raises on every write), "tomb" (id -> deletion time in ms) and,
// on every board, card and line, "mt" (time of its last change in ms). Old files have none of these: a missing mt is 0,
// a missing rev is 0, a missing tomb is empty, so old notes load unchanged and nothing is rewritten until the next save.
// notes_merge_stores() is the one merge rule, mirrored in the page's mergeNotesStores() (src/notes_page.hpp):
//  - boards, cards and lines are matched by id; an item that exists in only one copy is kept;
//  - when both copies have the item, the one with the newer mt wins (a tie goes to `local`);
//  - an id in the tombstones is gone unless the item was changed after the deletion;
//  - a board is dropped only when its tombstone is newer than the board AND everything on it, and the last board is
//    never dropped. Lines whose card is gone are dropped.
inline constexpr double kNotesTombMaxAgeMs = 180.0 * 24 * 3600 * 1000;
inline constexpr std::size_t kNotesTombMax = 5000;

inline double notes_now_ms() {
    return static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::system_clock::now().time_since_epoch()).count());
}

inline std::map<std::string, double> notes_read_tombs(const passkeys::Json& root) {
    std::map<std::string, double> out;
    if (const passkeys::Json* t = root.find("tomb"); t && t->is_object())
        for (const auto& m : t->members)
            if (m.second.is_number() && m.second.number > 0) out[m.first] = m.second.number;
    return out;
}

inline passkeys::Json notes_merge_list(const passkeys::Json* la, const passkeys::Json* lb,
                                       const std::map<std::string, double>& tomb) {
    using passkeys::Json;
    std::vector<Json> out;
    std::map<std::string, std::size_t> at;
    bool a_noid = false;
    for (const Json* l : {la, lb}) {
        if (!l || !l->is_array()) continue;
        const bool is_b = (l == lb && l != la);
        for (const Json& o : l->items) {
            if (!o.is_object()) continue;
            const std::string id = o.get_string("id");
            if (id.empty()) {  // cannot be matched: take the local ones, the stored ones only when local has none
                if (!is_b) { out.push_back(o); a_noid = true; }
                else if (!a_noid) out.push_back(o);
                continue;
            }
            const auto it = at.find(id);
            if (it == at.end()) { at[id] = out.size(); out.push_back(o); }
            else if (is_b && o.get_number("mt") > out[it->second].get_number("mt")) out[it->second] = o;
        }
    }
    Json res = Json::array();
    for (Json& o : out) {
        const std::string id = o.get_string("id");
        const auto t = tomb.find(id);
        if (!id.empty() && t != tomb.end() && t->second >= o.get_number("mt")) continue;
        res.push(std::move(o));
    }
    return res;
}

// Pure: merges two whole store documents. `local` is the copy being saved, `remote` the stored one.
inline passkeys::Json notes_merge_stores(const passkeys::Json& local, const passkeys::Json& remote,
                                         double now_ms = 0) {
    using passkeys::Json;
    std::map<std::string, double> tomb = notes_read_tombs(remote);
    for (const auto& kv : notes_read_tombs(local)) {
        double& t = tomb[kv.first];
        t = std::max(t, kv.second);
    }
    if (now_ms > 0)
        for (auto it = tomb.begin(); it != tomb.end();) it = (it->second < now_ms - kNotesTombMaxAgeMs) ? tomb.erase(it) : std::next(it);
    if (tomb.size() > kNotesTombMax) {  // keep the newest
        std::vector<std::pair<double, std::string>> by_age;
        for (const auto& kv : tomb) by_age.emplace_back(kv.second, kv.first);
        std::sort(by_age.begin(), by_age.end());
        for (std::size_t i = 0; i + kNotesTombMax < by_age.size(); ++i) tomb.erase(by_age[i].second);
    }
    const Json* ba = local.find("boards");
    const Json* bb = remote.find("boards");
    std::vector<std::string> order;
    std::map<std::string, std::pair<const Json*, const Json*>> sides;
    for (int side = 0; side < 2; ++side) {
        const Json* l = side == 0 ? ba : bb;
        if (!l || !l->is_array()) continue;
        for (const Json& b : l->items) {
            if (!b.is_object()) continue;
            const std::string id = b.get_string("id");
            if (id.empty()) continue;
            auto it = sides.find(id);
            if (it == sides.end()) { order.push_back(id); it = sides.emplace(id, std::make_pair(nullptr, nullptr)).first; }
            (side == 0 ? it->second.first : it->second.second) = &b;
        }
    }
    auto activity = [](const Json& b) {
        double a = b.get_number("mt");
        for (const char* k : {"elements", "links"})
            if (const Json* l = b.find(k); l && l->is_array())
                for (const Json& o : l->items) a = std::max(a, o.get_number("mt"));
        return a;
    };
    std::vector<Json> kept, dropped;
    for (const std::string& id : order) {
        const auto& pr = sides[id];
        const Json* pa = pr.first;
        const Json* pb = pr.second;
        const Json* base = pa ? pa : pb;
        if (pa && pb && pb->get_number("mt") > pa->get_number("mt")) base = pb;
        Json merged = *base;
        const Json* ea = pa ? pa->find("elements") : nullptr;
        const Json* eb = pb ? pb->find("elements") : nullptr;
        const Json* la = pa ? pa->find("links") : nullptr;
        const Json* lb = pb ? pb->find("links") : nullptr;
        Json els = notes_merge_list(ea, eb, tomb);
        Json lks = notes_merge_list(la, lb, tomb);
        std::set<std::string> have;
        for (const Json& e : els.items) have.insert(e.get_string("id"));
        Json lks2 = Json::array();
        for (Json& l : lks.items)
            if (have.count(l.get_string("from")) && have.count(l.get_string("to"))) lks2.push(std::move(l));
        merged.set("elements", std::move(els));
        merged.set("links", std::move(lks2));
        const auto t = tomb.find(id);
        if (t != tomb.end() && t->second >= activity(merged)) dropped.push_back(std::move(merged));
        else kept.push_back(std::move(merged));
    }
    if (kept.empty() && !dropped.empty()) {  // never lose the last board
        std::size_t best = 0;
        for (std::size_t i = 1; i < dropped.size(); ++i)
            if (activity(dropped[i]) > activity(dropped[best])) best = i;
        tomb.erase(dropped[best].get_string("id"));
        kept.push_back(std::move(dropped[best]));
    }
    Json boards = Json::array();
    for (Json& b : kept) boards.push(std::move(b));
    Json out = Json::object();
    for (const Json* src : {&local, &remote})
        for (const auto& m : src->members)
            if (m.first != "boards" && m.first != "tomb" && m.first != "rev" && m.first != "activeBoardId" && !out.find(m.first))
                out.set(m.first, m.second);
    std::string active = local.get_string("activeBoardId");
    auto has_board = [&](const std::string& id) {
        for (const Json& b : boards.items) if (b.get_string("id") == id) return true;
        return false;
    };
    if (!has_board(active)) active = remote.get_string("activeBoardId");
    if (!has_board(active) && !boards.items.empty()) active = boards.items[0].get_string("id");
    out.set("activeBoardId", active);
    out.set("rev", std::max(local.get_number("rev"), remote.get_number("rev")));
    Json tj = Json::object();
    for (const auto& kv : tomb) tj.set(kv.first, kv.second);
    out.set("tomb", std::move(tj));
    out.set("boards", std::move(boards));
    return out;
}

// Ids of every board, card and line in a store (what existed before the companion changed it).
inline std::set<std::string> notes_collect_ids(const passkeys::Json& store) {
    std::set<std::string> ids;
    if (const passkeys::Json* b = store.find("boards"); b && b->is_array())
        for (const auto& board : b->items) {
            ids.insert(board.get_string("id"));
            for (const char* k : {"elements", "links"})
                if (const passkeys::Json* l = board.find(k); l && l->is_array())
                    for (const auto& o : l->items) ids.insert(o.get_string("id"));
        }
    return ids;
}

// Called by the companion's writers right before saving: every board, card and line that is new gets mt = now and
// the revision goes up by one, so an open Notes page sees that the stored copy is newer than its own.
inline void notes_stamp_companion_write(passkeys::Json& store, const std::set<std::string>& before) {
    using passkeys::Json;
    const double now = notes_now_ms();
    auto stamp = [&](Json& o) { if (!before.count(o.get_string("id"))) o.set("mt", now); };
    for (auto& m : store.members) {
        if (m.first != "boards" || !m.second.is_array()) continue;
        for (Json& b : m.second.items) {
            stamp(b);
            for (auto& bm : b.members)
                if ((bm.first == "elements" || bm.first == "links") && bm.second.is_array())
                    for (Json& o : bm.second.items) stamp(o);
        }
    }
    store.set("rev", store.get_number("rev") + 1);
}

// Appends one card (a clip card when source_url is an http(s) link) to the board "PEROW AI research".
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
    const std::set<std::string> ids_before = notes_collect_ids(store);
    Json boards = Json::array();
    if (const Json* b = store.find("boards"); b && b->is_array()) boards = *b;
    Json* board = nullptr;
    for (auto& b : boards.items)
        if (b.is_object() && b.get_string("id") == kAiBoardId) { board = &b; break; }
    if (!board) {
        Json nb = Json::object();
        nb.set("id", kAiBoardId).set("name", "PEROW AI research");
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
    notes_stamp_companion_write(store, ids_before);
    if (!save_notes_store_json(store.dump(), store_file)) return "could not save the notes board";
    return "";
}


// ---------- What the open Notes page has not seen yet -------------------------------------------------------------
// The page keeps the whole store in memory and saves all of it, so anything the companion wrote after the page loaded
// would vanish on the page's next save. The companion therefore remembers (in memory only) the board, card and line
// ids it wrote that the page has not saved yet. A page save that lacks such an id gets the item put back from the
// file; a page save that has the id proves the page saw it, and from then on the page owns it: the user can move,
// edit or delete it like any of their own cards. Opening the Notes page loads the file, so it forgets everything
// (notes_page_opened). A user board is never touched beyond adding these items.
struct AiUnseen {
    std::set<std::string> boards;                          // boards created by the companion, not yet in a page save
    std::map<std::string, std::set<std::string>> elements; // board id -> card ids
    std::map<std::string, std::set<std::string>> links;    // board id -> line ids
    std::string active_board;                              // board the next page open should show
};
inline AiUnseen& ai_unseen() { static AiUnseen u; return u; }

// Call whenever the Notes page is built from the file (a page opened or reloaded).
inline void notes_page_opened() {
    std::lock_guard<std::mutex> lock(notes_board_mutex());
    ai_unseen() = AiUnseen{};
}

// Puts companion items the page lacks back into `boards` (the page's boards). Returns true when it changed anything.
// Caller holds notes_board_mutex.
inline bool merge_unseen_ai(const passkeys::Json& disk_boards, passkeys::Json& boards, passkeys::Json& page_root) {
    using passkeys::Json;
    AiUnseen& u = ai_unseen();
    bool changed = false;
    for (const auto& d : disk_boards.items) {
        if (!d.is_object()) continue;
        const std::string id = d.get_string("id");
        if (id == kAiBoardId) continue;  // that board has its own rule above
        const bool unseen_board = u.boards.count(id) > 0;
        const auto eit = u.elements.find(id);
        const auto lit = u.links.find(id);
        if (!unseen_board && eit == u.elements.end() && lit == u.links.end()) continue;
        Json* p = nullptr;
        for (auto& b : boards.items)
            if (b.is_object() && b.get_string("id") == id) { p = &b; break; }
        if (!p) {
            if (unseen_board) { boards.push(d); changed = true; }  // the page never knew the board
            else { u.elements.erase(id); u.links.erase(id); }      // the user deleted it
            continue;
        }
        u.boards.erase(id);  // the page has the board, so it saw it
        Json els = Json::array();
        if (const Json* pe = p->find("elements"); pe && pe->is_array()) els = *pe;
        std::set<std::string> have;
        for (const auto& e : els.items) have.insert(e.get_string("id"));
        bool board_changed = false;
        if (eit != u.elements.end()) {
            std::set<std::string>& want = u.elements[id];
            const Json* de = d.find("elements");
            for (auto it = want.begin(); it != want.end();) {
                if (have.count(*it)) { it = want.erase(it); continue; }  // the page saved it: the user's now
                ++it;
            }
            if (de && de->is_array())
                for (const auto& e : de->items)
                    if (want.count(e.get_string("id")) && !have.count(e.get_string("id"))) {
                        els.push(e);
                        have.insert(e.get_string("id"));
                        board_changed = true;
                    }
        }
        Json lks = Json::array();
        if (const Json* pl = p->find("links"); pl && pl->is_array()) lks = *pl;
        std::set<std::string> have_links;
        for (const auto& l : lks.items) have_links.insert(l.get_string("id"));
        if (lit != u.links.end()) {
            std::set<std::string>& want = u.links[id];
            for (auto it = want.begin(); it != want.end();) {
                if (have_links.count(*it)) { it = want.erase(it); continue; }
                ++it;
            }
            const Json* dl = d.find("links");
            if (dl && dl->is_array())
                for (const auto& l : dl->items)
                    if (want.count(l.get_string("id")) && !have_links.count(l.get_string("id")) &&
                        have.count(l.get_string("from")) && have.count(l.get_string("to"))) {
                        lks.push(l);
                        have_links.insert(l.get_string("id"));
                        board_changed = true;
                    }
        }
        if (board_changed) {
            p->set("elements", std::move(els));
            p->set("links", std::move(lks));
            changed = true;
        }
    }
    if (!u.active_board.empty()) {
        for (const auto& b : boards.items)
            if (b.is_object() && b.get_string("id") == u.active_board && page_root.get_string("activeBoardId") != u.active_board) {
                page_root.set("activeBoardId", u.active_board);
                changed = true;
                break;
            }
    }
    return changed;
}

// The Notes page saves its whole in-memory store, which would drop cards the companion wrote while the page was open
// (the page never saw them). Every UI therefore saves through this. The research board "PEROW AI research": the
// companion's own cards (ids starting "ai") always stay as they are on disk, the user's cards there come from the page.
// Everything else comes from the page, except the items the companion wrote that the page has not saved yet
// (merge_unseen_ai above), so the user's edits to their own notes are untouched.
//
// Stale tabs: a page that sends "rev" (the stored revision it last merged with) is saved conditionally. When that is the
// stored revision, the page is newer than or equal to the file and is written as it is. When the file is newer (another
// tab or the companion wrote since), the page copy and the file are merged per board, card and line by notes_merge_stores
// first, so nothing the page never saw is lost. A page without "rev" (an old page) keeps the previous behaviour.
// Caller holds notes_board_mutex.
inline bool save_notes_store_keep_ai_locked(const std::string& page_json, const std::filesystem::path& file) {
    using passkeys::Json;
    Json disk, page;
    const std::string raw = load_notes_store_json(file);
    if (raw.empty() || !passkeys::json_parse(raw, disk) || !passkeys::json_parse(page_json, page) || !page.is_object())
        return save_notes_store_json(page_json, file);
    const Json* db = disk.find("boards");
    const Json* pb = page.find("boards");
    if (!db || !db->is_array() || !pb || !pb->is_array()) return save_notes_store_json(page_json, file);
    const Json* ai_disk = nullptr;
    for (const auto& b : db->items)
        if (b.is_object() && b.get_string("id") == kAiBoardId) { ai_disk = &b; break; }
    Json boards = Json::array();
    bool changed = false;
    if (ai_disk) {
        changed = true;
        bool placed = false;
        for (const auto& b : pb->items) {
            if (!(b.is_object() && b.get_string("id") == kAiBoardId)) { boards.push(b); continue; }
            Json merged = b;  // the page's version: user-added cards and layout of the board
            Json els = Json::array();
            if (const Json* de = ai_disk->find("elements"); de && de->is_array()) els = *de;
            std::set<std::string> have;
            for (const auto& e : els.items) have.insert(e.get_string("id"));
            if (const Json* pe = b.find("elements"); pe && pe->is_array())
                for (const auto& e : pe->items) {
                    const std::string id = e.get_string("id");
                    if (id.rfind("ai", 0) == 0 && have.count(id)) continue;  // companion cards: disk wins
                    if (!have.count(id)) { els.push(e); have.insert(id); }   // cards the user added to that board
                }
            merged.set("elements", std::move(els));
            boards.push(std::move(merged));
            placed = true;
        }
        if (!placed) boards.push(*ai_disk);  // the page never knew the board
    } else {
        boards = *pb;
    }
    if (merge_unseen_ai(*db, boards, page)) changed = true;
    if (!changed) return save_notes_store_json(page_json, file);
    page.set("boards", std::move(boards));
    return save_notes_store_json(page.dump(), file);
}

// The merged document that a save from `page_json` should store, or "" when the page is an old one (no "rev") or the
// file cannot be merged with. Pure apart from reading the file. `unchanged` is set when the result equals what the file
// already holds (a page that only asks for the latest data), so the caller can skip the write and the revision bump.
// Caller holds notes_board_mutex.
inline std::string notes_prepare_save(const std::string& page_json, const std::filesystem::path& file, bool* unchanged = nullptr) {
    using passkeys::Json;
    Json page, disk;
    if (!passkeys::json_parse(page_json, page) || !page.is_object() || !page.find("rev") || !page.find("rev")->is_number())
        return {};
    const std::string raw = load_notes_store_json(file);
    double disk_rev = 0;
    Json merged = page;
    if (!raw.empty() && passkeys::json_parse(raw, disk) && disk.is_object() && disk.find("boards")) {
        disk_rev = disk.get_number("rev");
        if (page.get_number("rev") != disk_rev) merged = notes_merge_stores(page, disk, notes_now_ms());
        else merged = notes_merge_stores(page, Json::object(), notes_now_ms());  // only prunes old tombstones
    }
    merged.set("rev", disk_rev);
    if (unchanged && disk.is_object() && merged.dump() == notes_merge_stores(disk, passkeys::Json::object(), notes_now_ms()).dump())
        *unchanged = true;
    merged.set("rev", disk_rev + 1);
    return merged.dump();
}

inline bool save_notes_store_keep_ai(const std::string& page_json, const std::filesystem::path& store_file = {}) {
    const std::filesystem::path file = store_file.empty() ? notes_store_file_path() : store_file;
    std::lock_guard<std::mutex> lock(notes_board_mutex());
    bool unchanged = false;
    const std::string prepared = notes_prepare_save(page_json, file, &unchanged);
    if (unchanged) return true;  // the file already holds exactly this
    return save_notes_store_keep_ai_locked(prepared.empty() ? page_json : prepared, file);
}

// The JavaScript that hands the stored document to an open Notes page (window.horeyeusNotesAdopt in notes_page.hpp),
// which merges it into what it shows. Run it in the sending tab after every "notes_sync:" save (the page also saves
// when it is shown or focused, which makes this its refresh), and in the other open Notes tabs. page_rev "" always
// answers; otherwise it returns "" when the page's revision is already the newest.
inline std::string notes_adopt_script(const std::string& page_rev = {}, const std::filesystem::path& store_file = {}) {
    const std::filesystem::path file = store_file.empty() ? notes_store_file_path() : store_file;
    std::lock_guard<std::mutex> lock(notes_board_mutex());
    const std::string raw = load_notes_store_json(file);
    if (raw.empty()) return {};
    if (!page_rev.empty()) {
        passkeys::Json disk;
        char* end = nullptr;
        const double pr = std::strtod(page_rev.c_str(), &end);
        if (end != page_rev.c_str() && passkeys::json_parse(raw, disk) && disk.is_object() && disk.get_number("rev") <= pr) return {};
    }
    return "window.horeyeusNotesAdopt&&window.horeyeusNotesAdopt(JSON.parse(" + passkeys::json_quote(raw) + "));";
}

// ---------- Board plans: what the companion may build ------------------------------------------------------------
inline constexpr std::size_t kPlanMaxItems = 40;
inline constexpr std::size_t kPlanMaxLinks = 60;
inline constexpr std::size_t kPlanMaxTasks = 30;
inline constexpr std::size_t kPlanMaxTitle = 120;
inline constexpr std::size_t kPlanMaxText = 4000;
inline constexpr std::size_t kPlanMaxTask = 200;
inline constexpr std::size_t kPlanMaxBoardName = 60;
inline constexpr std::size_t kPlanMaxLabel = 80;
inline constexpr std::size_t kPlanMaxAiBoards = 20;
inline constexpr const char* kAiBoardPrefix = "brd-ai-";  // boards the companion created (the page keeps ids as they are)

struct PlanTask { std::string text; bool done = false; };
struct PlanItem {
    std::string ref;     // short id the model invents, used by links and parents
    std::string kind;    // "note" | "topic" | "checklist" | "clip"
    std::string title, text, url, colour, parent;
    std::vector<PlanTask> tasks;
};
struct PlanLink { std::string from, to, label; };
struct BoardPlan {
    std::string board;
    std::vector<PlanItem> items;
    std::vector<PlanLink> links;
};

// Cuts at a UTF-8 character boundary.
inline std::string plan_utf8_cut(std::string s, std::size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    s.resize(n);
    return s;
}

// Model text -> safe store text: valid UTF-8, no control characters (newlines kept when asked), trimmed, capped.
inline std::string plan_clean(const std::string& in, std::size_t max_bytes, bool keep_newlines) {
    const std::string s = passkeys::sanitize_utf8(in);
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '\n') out.push_back(keep_newlines ? '\n' : ' ');
        else if (c == '\t') out.push_back(' ');
        else if (c < 0x20 || c == 0x7f) continue;
        else out.push_back(ch);
    }
    const auto b = out.find_first_not_of(" \n");
    if (b == std::string::npos) return "";
    out = out.substr(b, out.find_last_not_of(" \n") - b + 1);
    return plan_utf8_cut(std::move(out), max_bytes);
}

// The page takes #rgb..#rrggbbaa; the companion may only use #rgb and #rrggbb, or a swatch name from the page's palette.
inline bool plan_colour(const std::string& in, std::string& bg, std::string& fg) {
    struct Sw { const char* name; const char* bg; const char* fg; };
    static const Sw kSwatches[] = {
        {"slate", "#1e2432", "#eaf0fb"}, {"amber", "#2b2416", "#f7e7be"}, {"yellow", "#fef3c7", "#1f2937"},
        {"paper", "#f5efe6", "#1f1b16"}, {"red", "#331a1f", "#fde2e4"},   {"green", "#162b26", "#d1fae5"},
        {"blue", "#18243a", "#dbeafe"},  {"violet", "#2c1e38", "#f3e8ff"}, {"purple", "#2c1e38", "#f3e8ff"},
    };
    const std::string c = passkeys::to_lower_ascii(plan_clean(in, 20, false));
    for (const Sw& s : kSwatches)
        if (c == s.name) { bg = s.bg; fg = s.fg; return true; }
    if ((c.size() != 4 && c.size() != 7) || c[0] != '#') return false;
    for (std::size_t i = 1; i < c.size(); ++i)
        if (!std::isxdigit(static_cast<unsigned char>(c[i]))) return false;
    auto hex = [](char ch) { return ch <= '9' ? ch - '0' : ch - 'a' + 10; };
    int rgb[3];
    for (int k = 0; k < 3; ++k)
        rgb[k] = c.size() == 4 ? hex(c[1 + k]) * 17 : hex(c[1 + 2 * k]) * 16 + hex(c[2 + 2 * k]);
    const double lum = (0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]) / 255.0;
    bg = c;
    fg = lum > 0.55 ? "#1f1b16" : "#eaf0fb";  // readable text on whatever colour was picked
    return true;
}

// A model may hand an array over as a JSON string; accept both.
inline bool plan_array_arg(const passkeys::Json* v, passkeys::Json& out) {
    if (!v) return false;
    if (v->is_array()) { out = *v; return true; }
    if (v->is_string()) {
        passkeys::Json j;
        if (passkeys::json_parse(v->string, j) && j.is_array()) { out = std::move(j); return true; }
    }
    return false;
}

inline bool plan_flag(const passkeys::Json* v) {
    if (!v) return false;
    if (v->is_bool()) return v->boolean;
    if (v->is_string()) {
        const std::string s = passkeys::to_lower_ascii(v->string);
        return s == "true" || s == "done" || s == "yes" || s == "x" || s == "1";
    }
    return v->is_number() && v->number != 0;
}

// Checklist tasks written as lines ("- [x] buy milk") when the model used the text field.
inline void plan_tasks_from_text(const std::string& text, std::vector<PlanTask>& out) {
    std::size_t pos = 0;
    while (pos <= text.size() && out.size() < kPlanMaxTasks) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        bool done = false;
        std::size_t i = line.find_first_not_of(" -*");
        if (i == std::string::npos) continue;
        line = line.substr(i);
        if (line.rfind("[x]", 0) == 0 || line.rfind("[X]", 0) == 0) { done = true; line = line.substr(3); }
        else if (line.rfind("[ ]", 0) == 0) line = line.substr(3);
        line = plan_clean(line, kPlanMaxTask, false);
        if (!line.empty()) out.push_back({line, done});
    }
}

// Reads the tool arguments into a plan. Bad entries are skipped and described in `warn`; returns "" or a fatal error.
inline std::string parse_board_plan(const passkeys::Json& args, BoardPlan& plan, std::vector<std::string>& warn) {
    using passkeys::Json;
    plan = BoardPlan{};
    plan.board = plan_clean(args.get_string("board"), kPlanMaxBoardName, false);
    if (plan.board.empty()) plan.board = "AI notes";
    Json items;
    if (!plan_array_arg(args.find("items"), items) || items.items.empty()) return "items must be a non-empty list";
    std::set<std::string> refs;
    int auto_ref = 0;
    for (const Json& it : items.items) {
        if (plan.items.size() >= kPlanMaxItems) { warn.push_back("only the first 40 items were used"); break; }
        if (!it.is_object()) { warn.push_back("an item that is not an object was skipped"); continue; }
        PlanItem p;
        std::string kind = passkeys::to_lower_ascii(plan_clean(it.get_string("kind", "note"), 20, false));
        if (kind == "topic" || kind == "mindmap" || kind == "branch" || kind == "node") p.kind = "topic";
        else if (kind == "note" || kind == "card" || kind == "text") p.kind = "note";
        else if (kind == "checklist" || kind == "todo" || kind == "tasks" || kind == "list") p.kind = "checklist";
        else if (kind == "clip" || kind == "link" || kind == "source") p.kind = "clip";
        p.ref = plan_clean(it.get_string("ref"), 40, false);
        if (p.kind.empty()) { warn.push_back("item '" + p.ref + "': unknown kind '" + kind + "' skipped"); continue; }
        if (p.ref.empty()) p.ref = "item" + std::to_string(++auto_ref);
        if (refs.count(p.ref)) { warn.push_back("item '" + p.ref + "': duplicate ref skipped"); continue; }
        p.title = plan_clean(it.get_string("title"), kPlanMaxTitle, false);
        p.text = plan_clean(it.get_string("text"), kPlanMaxText, true);
        p.colour = it.get_string("colour", it.get_string("color"));
        p.parent = plan_clean(it.get_string("parent"), 40, false);
        p.url = plan_clean(it.get_string("url"), 2000, false);
        if (p.kind == "checklist") {
            Json tasks;
            if (plan_array_arg(it.find("tasks"), tasks))
                for (const Json& t : tasks.items) {
                    if (p.tasks.size() >= kPlanMaxTasks) { warn.push_back("item '" + p.ref + "': only the first 30 tasks were used"); break; }
                    std::string text;
                    bool done = false;
                    if (t.is_string()) text = t.string;
                    else if (t.is_object()) { text = t.get_string("text"); done = plan_flag(t.find("done")); }
                    text = plan_clean(text, kPlanMaxTask, false);
                    if (!text.empty()) p.tasks.push_back({text, done});
                }
            if (p.tasks.empty() && !p.text.empty()) { plan_tasks_from_text(p.text, p.tasks); p.text.clear(); }
            else p.text.clear();  // a checklist card shows its tasks only
            if (p.title.empty()) p.title = "Checklist";
        }
        if (p.title.empty() && !p.text.empty() && p.kind != "checklist") {
            p.title = plan_clean(p.text.substr(0, p.text.find('\n')), kPlanMaxTitle, false);
        }
        if (p.title.empty() && p.text.empty() && p.tasks.empty()) { warn.push_back("item '" + p.ref + "': empty, skipped"); continue; }
        refs.insert(p.ref);
        plan.items.push_back(std::move(p));
    }
    if (plan.items.empty()) return "no usable items" + (warn.empty() ? std::string() : " (" + warn.front() + ")");
    Json links;
    if (plan_array_arg(args.find("links"), links))
        for (const Json& l : links.items) {
            if (plan.links.size() >= kPlanMaxLinks) { warn.push_back("only the first 60 links were used"); break; }
            if (!l.is_object()) continue;
            plan.links.push_back({plan_clean(l.get_string("from"), 40, false), plan_clean(l.get_string("to"), 40, false),
                                  plan_clean(l.get_string("label"), kPlanMaxLabel, false)});
        }
    return "";
}

// ---------- Auto-layout (pure: same input, same output; nothing overlaps) ------------------------------------------
namespace notes_layout {

struct Rect { double x = 0, y = 0, w = 0, h = 0; };
struct Node {
    double w = 0, h = 0;
    int parent = -1;      // index of the parent topic, -1 for none
    bool topic = false;   // topics form mind-map trees; everything else goes into a grid
};
struct Pos { double x = 0, y = 0; };

inline constexpr double kTopicW = 220, kCardW = 240, kClipW = 275;
inline constexpr double kGapX = 70, kGapY = 26, kBlockGap = 70, kShelfMax = 2600, kBelowGap = 90;
inline constexpr int kGridCols = 4;

// Lines the text needs at about 7.4 px a character (14 px sans) inside a card of width `w`.
inline int text_lines(const std::string& s, double w) {
    const int per = std::max(8, static_cast<int>((w - 28) / 7.4));
    int lines = 0, run = 0;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '\n') { lines += std::max(1, (run + per - 1) / per); run = 0; }
        else if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) ++run;
    }
    return s.empty() ? 0 : lines;
}

inline double card_width(const std::string& kind) {
    return kind == "topic" ? kTopicW : kind == "clip" ? kClipW : kCardW;
}

// Heights follow what the page draws: a title row, then the body lines or one row per task.
inline double card_height(const std::string& kind, const std::string& title, const std::string& text, std::size_t tasks) {
    const double w = card_width(kind);
    const double tl = text_lines(title, w - 10);
    if (kind == "topic") return std::clamp(40.0 + 20.0 * (tl + text_lines(text, w)), 86.0, 300.0);
    if (kind == "checklist") return std::clamp(60.0 + 20.0 * (tl - 1) + 34.0 * tasks + 40.0, 165.0, 1300.0);
    if (kind == "clip") return std::clamp(64.0 + 20.0 * (tl - 1) + 20.0 * text_lines(text, w) + 30.0, 145.0, 520.0);
    return std::clamp(48.0 + 20.0 * (tl - 1) + 20.0 * text_lines(text, w) + 24.0, 155.0, 520.0);
}

namespace detail {
struct Block { std::vector<std::pair<int, Pos>> at; double w = 0, h = 0; };

inline double subtree_h(const std::vector<std::vector<int>>& kids, const std::vector<Node>& n, int i) {
    double sum = 0;
    for (int k : kids[i]) sum += subtree_h(kids, n, k);
    if (!kids[i].empty()) sum += kGapY * (kids[i].size() - 1);
    return std::max(n[i].h, sum);
}

// Stacks the children of `i` in a column next to it, each centred on its own band, then recurses.
// dir > 0 grows to the right (edge = left edge of the node), dir < 0 to the left (edge = right edge).
inline void place_children(const std::vector<std::vector<int>>& kids, const std::vector<Node>& n, const std::vector<int>& group,
                           double edge, double yc, int dir, std::vector<Pos>& loc) {
    double total = 0;
    for (int k : group) total += subtree_h(kids, n, k);
    if (!group.empty()) total += kGapY * (group.size() - 1);
    double y = yc - total / 2;
    for (int k : group) {
        const double sh = subtree_h(kids, n, k);
        const double cy = y + sh / 2;
        const double x = dir > 0 ? edge : edge - n[k].w;
        loc[k] = {x, cy - n[k].h / 2};
        place_children(kids, n, kids[k], dir > 0 ? x + n[k].w + kGapX : x - kGapX, cy, dir, loc);
        y += sh + kGapY;
    }
}
}  // namespace detail

// Parent indices -> a forest: a walk up that does not end within n steps is inside a cycle, which is cut there.
inline void break_cycles(std::vector<int>& parent) {
    const int n = static_cast<int>(parent.size());
    for (int i = 0; i < n; ++i) {
        for (;;) {
            int cur = i, steps = 0;
            while (cur >= 0 && steps <= n) { cur = parent[cur]; ++steps; }
            if (cur < 0) break;
            parent[cur] = -1;
        }
    }
}

// Places every node. Mind-map trees (root in the middle, branches left and right alternately) first, then all other
// cards in a grid, blocks packed in rows. With no existing cards the result is centred on (0,0); otherwise it sits
// below everything that is already there, so it can never overlap.
inline std::vector<Pos> place(const std::vector<Node>& nodes, const std::vector<Rect>& existing) {
    const int n = static_cast<int>(nodes.size());
    std::vector<Pos> result(nodes.size());
    std::vector<int> parent(nodes.size(), -1);
    for (int i = 0; i < n; ++i) {
        const int p = nodes[i].parent;
        if (nodes[i].topic && p >= 0 && p < n && p != i && nodes[p].topic) parent[i] = p;
    }
    break_cycles(parent);
    std::vector<std::vector<int>> kids(nodes.size());
    for (int i = 0; i < n; ++i)
        if (parent[i] >= 0) kids[parent[i]].push_back(i);

    std::vector<detail::Block> blocks;
    std::vector<int> cards;
    for (int r = 0; r < n; ++r) {
        if (!nodes[r].topic) { cards.push_back(r); continue; }
        if (parent[r] >= 0) continue;
        std::vector<Pos> loc(nodes.size());
        loc[r] = {0, -nodes[r].h / 2};
        std::vector<int> right, left;
        for (std::size_t k = 0; k < kids[r].size(); ++k) (k % 2 == 0 ? right : left).push_back(kids[r][k]);
        detail::place_children(kids, nodes, right, nodes[r].w + kGapX, 0, +1, loc);
        detail::place_children(kids, nodes, left, -kGapX, 0, -1, loc);
        // members of this tree
        std::vector<int> members{r}, stack{r};
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            for (int k : kids[c]) { members.push_back(k); stack.push_back(k); }
        }
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
        for (int m : members) {
            x0 = std::min(x0, loc[m].x); y0 = std::min(y0, loc[m].y);
            x1 = std::max(x1, loc[m].x + nodes[m].w); y1 = std::max(y1, loc[m].y + nodes[m].h);
        }
        detail::Block b;
        b.w = x1 - x0;
        b.h = y1 - y0;
        std::sort(members.begin(), members.end());
        for (int m : members) b.at.push_back({m, {loc[m].x - x0, loc[m].y - y0}});
        blocks.push_back(std::move(b));
    }
    if (!cards.empty()) {
        detail::Block b;
        std::vector<double> colw(kGridCols, 0);
        for (std::size_t k = 0; k < cards.size(); ++k) colw[k % kGridCols] = std::max(colw[k % kGridCols], nodes[cards[k]].w);
        double y = 0;
        for (std::size_t row = 0; row * kGridCols < cards.size(); ++row) {
            double rh = 0, x = 0;
            for (int c = 0; c < kGridCols && row * kGridCols + c < cards.size(); ++c) {
                const int idx = cards[row * kGridCols + c];
                b.at.push_back({idx, {x, y}});
                x += colw[c] + kGapX / 2;
                rh = std::max(rh, nodes[idx].h);
                b.w = std::max(b.w, x - kGapX / 2);
            }
            y += rh + kGapY;
            b.h = y - kGapY;
        }
        blocks.push_back(std::move(b));
    }
    // shelf packing
    double cx = 0, cy = 0, row_h = 0, ext_w = 0;
    std::vector<Pos> origin(blocks.size());
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (cx > 0 && cx + blocks[i].w > kShelfMax) { cx = 0; cy += row_h + kBlockGap; row_h = 0; }
        origin[i] = {cx, cy};
        cx += blocks[i].w + kBlockGap;
        row_h = std::max(row_h, blocks[i].h);
        ext_w = std::max(ext_w, origin[i].x + blocks[i].w);
    }
    const double ext_h = cy + row_h;
    double ox = -ext_w / 2, oy = -ext_h / 2;
    if (!existing.empty()) {
        double left = 1e18, bottom = -1e18;
        for (const Rect& r : existing) { left = std::min(left, r.x); bottom = std::max(bottom, r.y + r.h); }
        ox = left;
        oy = bottom + kBelowGap;
    }
    for (std::size_t i = 0; i < blocks.size(); ++i)
        for (const auto& m : blocks[i].at)
            result[m.first] = {std::round(ox + origin[i].x + m.second.x), std::round(oy + origin[i].y + m.second.y)};
    return result;
}

}  // namespace notes_layout

// ---------- Writing a plan into the store ------------------------------------------------------------------------
inline std::string plan_new_id(const char* prefix) {
    static std::atomic<unsigned> seq{0};
    return std::string(prefix) + std::to_string(static_cast<long long>(std::time(nullptr))) + "x" + std::to_string(++seq);
}

inline bool plan_same_name(const std::string& a, const std::string& b) {
    return passkeys::to_lower_ascii(a) == passkeys::to_lower_ascii(b);
}

inline std::string plan_count(std::size_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// Creates (or extends) the board named in `plan`. Returns a message for the model: "error: ..." when nothing was
// written, otherwise what was created plus what was skipped. Existing items are never changed or removed.
inline std::string apply_board_plan(const std::filesystem::path& store_file, BoardPlan plan) {
    using passkeys::Json;
    std::vector<std::string> warn;
    plan.board = plan_clean(plan.board, kPlanMaxBoardName, false);
    if (plan.board.empty()) plan.board = "AI notes";
    // re-check every cap here too, so a plan built in code is held to the same rules as one parsed from a model
    if (plan.items.size() > kPlanMaxItems) { plan.items.resize(kPlanMaxItems); warn.push_back("only the first 40 items were used"); }
    if (plan.links.size() > kPlanMaxLinks) { plan.links.resize(kPlanMaxLinks); warn.push_back("only the first 60 links were used"); }

    std::lock_guard<std::mutex> lock(notes_board_mutex());
    Json store = Json::object();
    const std::string raw = load_notes_store_json(store_file);
    if (!raw.empty()) {
        Json parsed;
        if (passkeys::json_parse(raw, parsed) && parsed.is_object()) store = parsed;
        else return "error: notes store is unreadable";
    }
    const std::set<std::string> ids_before = notes_collect_ids(store);
    Json boards = Json::array();
    if (const Json* b = store.find("boards"); b && b->is_array()) boards = *b;
    Json* board = nullptr;
    for (auto& b : boards.items)
        if (b.is_object() && plan_same_name(b.get_string("name"), plan.board)) { board = &b; break; }
    bool created = false;
    std::string board_id;
    if (!board) {
        std::size_t ai_boards = 0;
        for (const auto& b : boards.items)
            if (b.get_string("id").rfind(kAiBoardPrefix, 0) == 0) ++ai_boards;
        if (ai_boards >= kPlanMaxAiBoards)
            return "error: " + std::to_string(kPlanMaxAiBoards) + " boards made by the AI already exist; add to one of them (see notes_list)";
        Json nb = Json::object();
        board_id = plan_new_id(kAiBoardPrefix);
        nb.set("id", board_id).set("name", plan.board);
        nb.set("bgPreset", "soft-grid").set("bgColor", "#14171f").set("bgPattern", "grid").set("gridOpacity", 7);
        nb.set("snapGrid", false).set("defaultFont", "sans");
        nb.set("elements", Json::array()).set("links", Json::array());
        boards.push(std::move(nb));
        board = &boards.items.back();
        created = true;
    } else {
        board_id = board->get_string("id");
    }
    Json elements = Json::array(), links = Json::array();
    if (const Json* e = board->find("elements"); e && e->is_array()) elements = *e;
    if (const Json* l = board->find("links"); l && l->is_array()) links = *l;
    std::set<std::string> taken_ids;
    std::vector<notes_layout::Rect> existing;
    for (const auto& e : elements.items) {
        taken_ids.insert(e.get_string("id"));
        existing.push_back({e.get_number("x"), e.get_number("y"), e.get_number("w", 240), e.get_number("h", 140)});
    }
    for (const auto& l : links.items) taken_ids.insert(l.get_string("id"));

    // Keep the valid items within the board's card cap.
    std::vector<PlanItem> items;
    std::map<std::string, int> index;  // ref -> position in `items`
    const std::size_t room = elements.items.size() >= kAiBoardMaxCards ? 0 : kAiBoardMaxCards - elements.items.size();
    for (PlanItem& it : plan.items) {
        if (it.kind != "note" && it.kind != "topic" && it.kind != "checklist" && it.kind != "clip") {
            warn.push_back("item '" + it.ref + "': unknown kind '" + it.kind + "' skipped");
            continue;
        }
        it.ref = plan_clean(it.ref, 40, false);
        if (it.ref.empty() || index.count(it.ref)) { warn.push_back("an item without a unique ref was skipped"); continue; }
        it.title = plan_clean(it.title, kPlanMaxTitle, false);
        it.text = plan_clean(it.text, kPlanMaxText, true);
        if (it.tasks.size() > kPlanMaxTasks) it.tasks.resize(kPlanMaxTasks);
        for (auto& t : it.tasks) t.text = plan_clean(t.text, kPlanMaxTask, false);
        if (it.title.empty() && it.text.empty() && it.tasks.empty()) { warn.push_back("item '" + it.ref + "': empty, skipped"); continue; }
        if (items.size() >= room) { warn.push_back("item '" + it.ref + "': the board is full (200 cards), skipped"); continue; }
        index[it.ref] = static_cast<int>(items.size());
        items.push_back(std::move(it));
    }
    if (items.empty()) {
        return "error: nothing was added" + (warn.empty() ? std::string() : ": " + warn.front());
    }

    // Resolve parents (topics only) and build layout nodes.
    std::vector<notes_layout::Node> nodes;
    for (std::size_t i = 0; i < items.size(); ++i) {
        PlanItem& it = items[i];
        notes_layout::Node nd;
        nd.topic = it.kind == "topic";
        nd.w = notes_layout::card_width(it.kind);
        nd.h = notes_layout::card_height(it.kind, it.title, it.text, it.tasks.size());
        if (!it.parent.empty()) {
            const auto p = index.find(it.parent);
            if (!nd.topic) warn.push_back("item '" + it.ref + "': only topics can have a parent");
            else if (p == index.end() || items[p->second].kind != "topic" || p->second == static_cast<int>(i))
                warn.push_back("item '" + it.ref + "': parent '" + it.parent + "' is not a topic in this plan");
            else nd.parent = p->second;
        }
        nodes.push_back(nd);
    }
    // a parent cycle (a under b under a) is cut here, so place() and the lines agree on the tree
    {
        std::vector<int> par;
        for (const auto& nd : nodes) par.push_back(nd.parent);
        notes_layout::break_cycles(par);
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].parent >= 0 && par[i] < 0) warn.push_back("item '" + items[i].ref + "': parent loop cut");
            nodes[i].parent = par[i];
        }
    }
    const std::vector<notes_layout::Pos> pos = notes_layout::place(nodes, existing);

    // Build the cards exactly as the page serialises them (see serializeBoardSparse / sanitizeStore in notes_page.hpp).
    std::vector<std::string> ids;
    std::size_t n_topics = 0, n_roots = 0, n_checklists = 0, n_notes = 0, n_clips = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const PlanItem& it = items[i];
        std::string id = plan_new_id("ai");
        while (taken_ids.count(id)) id = plan_new_id("ai");
        taken_ids.insert(id);
        ids.push_back(id);
        std::string bg, fg;
        const bool custom = !it.colour.empty() && plan_colour(it.colour, bg, fg);
        if (!it.colour.empty() && !custom) warn.push_back("item '" + it.ref + "': colour '" + it.colour + "' not understood, default used");
        if (!custom) {
            if (it.kind == "topic") { bg = "#18243a"; fg = "#dbeafe"; }
            else if (it.kind == "clip") { bg = "#331a1f"; fg = "#fde2e4"; }
            else { bg = "#1e2432"; fg = "#eaf0fb"; }
        }
        Json el = Json::object();
        el.set("id", id).set("type", it.kind == "topic" ? "mindmap" : it.kind);
        el.set("x", pos[i].x).set("y", pos[i].y).set("w", nodes[i].w).set("h", nodes[i].h);
        el.set("title", it.title);
        if (it.kind == "checklist") {
            Json tasks = Json::array();
            for (const auto& t : it.tasks) {
                Json o = Json::object();
                o.set("text", t.text).set("done", t.done);
                tasks.push(std::move(o));
            }
            el.set("items", std::move(tasks));
        } else {
            el.set("body", it.text);
        }
        const bool root_topic = it.kind == "topic" && nodes[i].parent < 0;
        el.set("font", "sans").set("fontSize", 14).set("shape", it.kind == "clip" ? "banner" : it.kind == "topic" ? "pill" : "box");
        el.set("bg", bg).set("fg", fg).set("z", root_topic ? 2 : 1).set("locked", false);
        if (it.kind == "clip") {
            const bool ok = (it.url.rfind("http://", 0) == 0 || it.url.rfind("https://", 0) == 0) && it.url.find(' ') == std::string::npos &&
                            is_public_http_url(it.url, false);
            if (ok) el.set("url", it.url);
            else if (!it.url.empty()) warn.push_back("item '" + it.ref + "': link refused (needs a public http or https address)");
        }
        elements.push(std::move(el));
        if (it.kind == "topic") { ++n_topics; if (root_topic) ++n_roots; }
        else if (it.kind == "checklist") ++n_checklists;
        else if (it.kind == "clip") ++n_clips;
        else ++n_notes;
    }
    // Lines: one per topic parent, then the model's own.
    std::set<std::string> link_keys;
    std::vector<std::string> new_link_ids;
    auto add_link = [&](int from, int to, const std::string& label, const char* style, const char* colour) {
        const std::string key = std::to_string(from) + ">" + std::to_string(to);
        if (from == to || !link_keys.insert(key).second) return false;
        std::string id = plan_new_id("ailk");
        while (taken_ids.count(id)) id = plan_new_id("ailk");
        taken_ids.insert(id);
        Json l = Json::object();
        l.set("id", id).set("from", ids[from]).set("to", ids[to]).set("style", style).set("color", colour).set("label", label);
        links.push(std::move(l));
        new_link_ids.push_back(id);
        return true;
    };
    std::size_t n_links = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (nodes[i].parent >= 0 && add_link(nodes[i].parent, static_cast<int>(i), "", "mindmap", "#d4af37")) ++n_links;
    for (const PlanLink& l : plan.links) {
        const auto a = index.find(l.from), b = index.find(l.to);
        if (a == index.end() || b == index.end()) { warn.push_back("link " + l.from + " -> " + l.to + ": unknown ref, skipped"); continue; }
        if (a->second == b->second) { warn.push_back("link " + l.from + " -> " + l.to + ": links an item to itself, skipped"); continue; }
        if (add_link(a->second, b->second, plan_clean(l.label, kPlanMaxLabel, false), "arrow", "#38bdf8")) ++n_links;
    }
    board->set("elements", std::move(elements));
    board->set("links", std::move(links));
    store.set("boards", std::move(boards));
    store.set("activeBoardId", board_id);  // Notes opens on the new content next time
    notes_stamp_companion_write(store, ids_before);
    if (!save_notes_store_json(store.dump(), store_file)) return "error: could not save the notes board";

    AiUnseen& u = ai_unseen();
    if (created) u.boards.insert(board_id);
    for (const std::string& id : ids) u.elements[board_id].insert(id);
    for (const std::string& id : new_link_ids) u.links[board_id].insert(id);
    u.active_board = board_id;

    std::vector<std::string> parts;
    if (n_topics) parts.push_back(plan_count(n_roots, "topic tree", "topic trees") + " with " + plan_count(n_topics, "topic", "topics"));
    if (n_checklists) parts.push_back(plan_count(n_checklists, "checklist", "checklists"));
    if (n_notes) parts.push_back(plan_count(n_notes, "note", "notes"));
    if (n_clips) parts.push_back(plan_count(n_clips, "clip", "clips"));
    if (n_links) parts.push_back(plan_count(n_links, "link", "links"));
    std::string msg = std::string(created ? "Created board '" : "Added to board '") + plan.board + "': ";
    for (std::size_t i = 0; i < parts.size(); ++i) msg += (i ? ", " : "") + parts[i];
    if (!existing.empty()) msg += " (placed below the cards already there)";
    msg += ". The user finds it in Notes (perow://notes/); tell them the board name.";
    if (!warn.empty()) {
        msg += " Skipped: ";
        for (std::size_t i = 0; i < warn.size() && i < 5; ++i) msg += (i ? "; " : "") + warn[i];
        if (warn.size() > 5) msg += "; and " + std::to_string(warn.size() - 5) + " more";
        msg += ".";
    }
    return msg;
}

// Tool entry: arguments straight from the model.
inline std::string notes_create_from_args(const std::filesystem::path& store_file, const passkeys::Json& args) {
    BoardPlan plan;
    std::vector<std::string> warn;
    const std::string err = parse_board_plan(args, plan, warn);
    if (!err.empty()) return "error: " + err;
    std::string out = apply_board_plan(store_file, std::move(plan));
    // warnings found while parsing are reported too
    if (out.rfind("error:", 0) != 0 && !warn.empty()) {
        out += " Also skipped: ";
        for (std::size_t i = 0; i < warn.size() && i < 5; ++i) out += (i ? "; " : "") + warn[i];
        out += ".";
    }
    return out;
}

// Board names with card counts, plus the card titles of one board, so the model can add to what exists.
inline std::string notes_list_text(const std::filesystem::path& store_file, const std::string& board_name) {
    using passkeys::Json;
    std::lock_guard<std::mutex> lock(notes_board_mutex());
    const std::string raw = load_notes_store_json(store_file);
    Json store;
    if (raw.empty()) return "No boards yet.";
    if (!passkeys::json_parse(raw, store) || !store.is_object()) return "error: notes store is unreadable";
    const Json* boards = store.find("boards");
    if (!boards || !boards->is_array() || boards->items.empty()) return "No boards yet.";
    const std::string want = plan_clean(board_name, kPlanMaxBoardName, false);
    std::string out = "Boards:\n";
    std::size_t shown = 0;
    const Json* chosen = nullptr;
    for (const auto& b : boards->items) {
        if (!b.is_object()) continue;
        if (!want.empty() && plan_same_name(b.get_string("name"), want)) chosen = &b;
        if (shown++ >= 30) continue;
        const Json* e = b.find("elements");
        out += "- " + plan_clean(b.get_string("name"), kPlanMaxBoardName, false) + " (" +
               std::to_string(e && e->is_array() ? e->items.size() : 0) + " items)\n";
    }
    if (shown > 30) out += "(" + std::to_string(shown - 30) + " more boards not shown)\n";
    if (!want.empty()) {
        if (!chosen) return out + "No board named '" + want + "'; notes_create makes it.";
        out += "\nItems on '" + want + "':\n";
        const Json* e = chosen->find("elements");
        std::size_t n = 0;
        if (e && e->is_array())
            for (const auto& el : e->items) {
                if (n++ >= 40) break;
                std::string kind = el.get_string("type");
                if (kind == "mindmap") kind = "topic";
                out += "- " + kind + ": " + plan_clean(el.get_string("title"), 60, false) + "\n";
            }
        if (e && e->is_array() && e->items.size() > 40) out += "(" + std::to_string(e->items.size() - 40) + " more not shown)\n";
    }
    return out;
}

}  // namespace horeyeus::ai
