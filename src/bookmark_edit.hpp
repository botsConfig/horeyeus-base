#pragma once
// Pure parts of the small "Bookmark added" / "Edit bookmark" window: the folder list, the start selection, the edit
// written to the store and the name shown in messages. No GTK here, so it compiles on every system.

#include "bookmarks.hpp"
#include "favicon_cache.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace horeyeus::bookmark_edit {

inline constexpr const char* kNoFolder = "No folder";
inline constexpr const char* kNewFolder = "New folder...";
inline constexpr size_t kMaxLabelChars = 40;        // a longer folder name is shortened in the list only
inline constexpr size_t kMaxMessageNameChars = 60;  // the bookmark's name inside a message

// One line of the "Folder" list. `is_new` marks "New folder...": a folder that really has that name is not marked.
struct Choice {
    std::string label, folder;
    bool is_new = false;
};

struct Edit {
    std::string url, name, folder;  // a blank name keeps the old one; folder "" = no folder
};

enum class Result { Unchanged, Saved, BadFolder, Gone };

inline bool blank(const std::string& s) { return s.find_first_not_of(" \t\r\n\v\f") == std::string::npos; }

// The first `max_chars` characters of UTF-8 text (never half a character).
inline std::string first_chars(const std::string& s, size_t max_chars) {
    size_t chars = 0, i = 0;
    for (; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (chars == max_chars) break;
        ++chars;
    }
    return s.substr(0, i);
}

// "No folder", the folders in name order, "New folder..." last.
inline std::vector<Choice> folder_choices(const std::vector<std::string>& folders) {
    std::vector<std::string> names;
    for (const auto& f : folders) {
        if (!f.empty()) names.push_back(f);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    std::vector<Choice> out{{kNoFolder, "", false}};
    for (const auto& n : names) {
        const std::string cut = first_chars(n, kMaxLabelChars);
        out.push_back({cut.size() < n.size() ? cut + "\xE2\x80\xA6" : n, n, false});
    }
    out.push_back({kNewFolder, "", true});
    return out;
}

// A new bookmark starts in the folder chosen last, a saved one in its own; "No folder" when that one is not listed.
inline int start_index(const std::vector<Choice>& choices, const std::string& saved_folder, const std::string& last_folder,
                       bool just_added) {
    const std::string& want = just_added ? last_folder : saved_folder;
    for (size_t i = 0; i < choices.size(); ++i) {
        if (!choices[i].is_new && choices[i].folder == want) return static_cast<int>(i);
    }
    return 0;
}

// The folder the list and the "New folder name" field stand for. An empty new name is "nothing chosen": the bookmark
// stays in `current`. A name that breaks the folder rules is passed on as typed, so that apply() refuses it.
inline std::string picked_folder(const Choice& choice, const std::string& typed, const std::string& current) {
    if (!choice.is_new) return choice.folder;
    if (blank(typed)) return current;
    std::string name;
    return BookmarkManager::normalize_folder_name(typed, name) ? name : typed;
}

// Writes `e` into the bookmark saved as e.url (or an equivalent address). Writes only what changed, and nothing at all
// for a folder name that breaks the rules.
inline Result apply(BookmarkManager& bookmarks, const Edit& e) {
    const PageBookmark* found = bookmarks.find_equivalent(e.url);
    if (!found) return Result::Gone;
    std::string folder;
    if (!BookmarkManager::normalize_folder_name(e.folder, folder)) return Result::BadFolder;
    // Copies: the edits below change the list that `found` points into.
    const std::string url = found->url, old_name = found->title, old_folder = found->folder;
    bool changed = false;
    if (!blank(e.name) && e.name != old_name) changed = bookmarks.update(url, e.name, url);
    if (folder != old_folder) changed = bookmarks.move_to_folder(url, folder) || changed;
    return changed ? Result::Saved : Result::Unchanged;
}

// For a window closed without "Done": a refused folder name leaves the bookmark in its folder, the name is still kept.
inline Result apply_closing(BookmarkManager& bookmarks, Edit e) {
    const Result r = apply(bookmarks, e);
    if (r != Result::BadFolder) return r;
    const PageBookmark* found = bookmarks.find_equivalent(e.url);
    if (!found) return Result::Gone;
    e.folder = found->folder;
    return apply(bookmarks, e);
}

// How a message names a bookmark: the title, without one the website. Never the address.
inline std::string message_name(const std::string& title, const std::string& url) {
    std::string name = title;
    if (blank(name) || name == url) name = favicon_cache::host_of(url);
    if (name.empty()) name = "this page";
    return first_chars(name, kMaxMessageNameChars);
}

}  // namespace horeyeus::bookmark_edit
