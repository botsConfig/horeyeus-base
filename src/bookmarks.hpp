#pragma once
// Declares the page bookmark record and BookmarkManager.

#include <optional>
#include <string>
#include <vector>

namespace horeyeus {

// ==================== BOOKMARK TYPES ====================
struct PageBookmark {
    std::string url;
    std::string title;
    std::string added_at;
    std::string folder;  // empty = top level; stored as an optional 4th TSV column
    std::string keyword;  // empty = none; 1..20 of a-z0-9-, unique; optional 5th TSV column
};

class BookmarkManager {
public:
    bool init(const std::string& custom_dir = "");

    bool add_or_update_page(const std::string& url, const std::string& title);
    bool remove_page(const std::string& url);
    // Undo for remove_page: the last removed bookmark (all fields and its list index) is kept in memory only.
    // restore_last_removed() puts it back at its old index (the end if the list got shorter) and returns true;
    // false when nothing is stored or a bookmark with that URL exists again (the stored one is kept then). A
    // keyword that another bookmark took meanwhile is dropped on restore. Success clears the stored bookmark.
    bool can_restore() const { return last_removed_.has_value(); }
    bool restore_last_removed();
    bool is_bookmarked(const std::string& url) const;
    const std::vector<PageBookmark>& page_bookmarks() const { return pages_; }

    // Folders: names are trimmed, at most kMaxFolderBytes bytes, without control characters.
    static constexpr size_t kMaxFolderBytes = 80;
    // Trims `in` into `out`; false (out untouched) when it has control characters or is too long. "" is valid (top level).
    static bool normalize_folder_name(const std::string& in, std::string& out);
    // Sorted, unique, non-empty folder names in use.
    std::vector<std::string> folders() const;
    // Puts the bookmark with this exact url into `folder` ("" = top level). False for an unknown url or invalid name.
    bool move_to_folder(const std::string& url, const std::string& folder);

    // Bulk edits: exact address and folder-name match, the file is saved once per call, the result is the number of
    // bookmarks concerned (0 = nothing changed). Order, title, added date and keyword stay as they are.
    // move_many counts every listed bookmark that exists, also one that already is in `folder`.
    size_t move_many(const std::vector<std::string>& urls, const std::string& folder);
    // Also forgets the bookmark kept for restore_last_removed(), so an old Undo cannot bring back the wrong one.
    size_t remove_many(const std::vector<std::string>& urls);
    // `to` "" = top level; a name already in use merges the two folders. 0 for "" or an unknown `from`, an invalid
    // `to`, or `to` equal to `from`.
    size_t rename_folder(const std::string& from, const std::string& to);

    // Edits the bookmark whose url is exactly old_url: sets the title (an empty title keeps the old one) and the url,
    // keeping its position, folder and added date. False (nothing changed) for an unknown old_url, an empty new_url
    // (after trimming), a new_url with control characters, or a new_url that another bookmark already uses.
    bool update(const std::string& old_url, const std::string& title, const std::string& new_url);

    // First bookmark whose URL equals `url` apart from: http vs https, a leading "www." on the host, host case, a
    // trailing slash on the path, and a #fragment. The query string must match exactly. An exact match wins over an
    // equivalent one. Only http(s) URLs are normalised; any other URL must match exactly. is_bookmarked() is unchanged.
    const PageBookmark* find_equivalent(const std::string& url) const;
    // The comparison key behind find_equivalent (equal keys = equivalent URLs).
    static std::string equivalence_key(const std::string& url);

    // Keywords (omnibox shortcuts). A keyword is 1..kMaxKeywordChars characters of a-z, 0-9 and '-', lower-cased on
    // input and unique across bookmarks. set_keyword("" ) clears it. False for an unknown url, an invalid keyword or
    // a keyword another bookmark already has (setting the same keyword on the same bookmark is fine).
    static constexpr size_t kMaxKeywordChars = 20;
    static bool normalize_keyword(const std::string& in, std::string& out);
    bool set_keyword(const std::string& url, const std::string& keyword);
    // "wiki rust lang" -> URL of the bookmark with keyword "wiki", every "%s" replaced by the percent-encoded rest
    // ("rust%20lang"). A keyword bookmark without "%s" opens as it is when the keyword is typed alone. nullopt when no
    // keyword matches, when a "%s" bookmark gets no query, or when a bookmark without "%s" gets extra text.
    std::optional<std::string> expand_keyword(const std::string& typed) const;

    // Puts the list of a backup (bookmark_backups.hpp) back exactly as it was, without merging it with this window's
    // list, after keeping a backup of the current one. Also forgets the bookmark kept for restore_last_removed().
    enum class RestoreStatus { Done, Missing, Unreadable, NotSaved };  // every status but Done: nothing was changed
    struct RestoreResult {
        RestoreStatus status = RestoreStatus::NotSaved;
        size_t count = 0;                  // bookmarks now
        std::vector<std::string> removed;  // addresses that are gone
    };
    RestoreResult restore_backup(const std::string& name);

    std::string export_all_text() const;
    const std::string& storage_dir() const { return storage_dir_; }

private:
    void load();
    // Writes the list without losing what other windows saved (bookmark_merge.hpp). pages_ becomes the written list,
    // so pointers and references into page_bookmarks() are invalid afterwards. False when nothing could be written:
    // the changes stay here and go out with the next save.
    bool save_pages();
    // pages_ combined with the file. `stored` = the file's bytes, `before` = the list it stands for (for a backup).
    // False when the file is there and cannot be read: it must not be written then.
    bool merge_with_file(std::vector<PageBookmark>& merged, std::string& stored, std::string& before, bool& missing) const;
    static std::string sanitize_field(const std::string& s);
    static std::string now_timestamp();

    std::string storage_dir_;
    std::vector<PageBookmark> pages_;
    std::vector<PageBookmark> base_;  // the list as this window last read or wrote it
    std::string base_text_;           // and the file's bytes then
    struct Removed {
        PageBookmark bookmark;
        size_t index = 0;
    };
    std::optional<Removed> last_removed_;
};

// ==================== DUPLICATE FINDER ====================
// Groups of two or more bookmark URLs that are equivalent under BookmarkManager::find_equivalent's rule. Each group
// lists its URLs in saved order; groups are ordered by the saved position of their first member.
std::vector<std::vector<std::string>> find_duplicate_bookmarks(const BookmarkManager& manager);

// ==================== HTML BOOKMARK IMPORT ====================
// Parses the Netscape bookmark export format written by every browser (<DT><H3>Folder</H3><DL> ... <DT><A HREF=...>).
// Returns one record per link in document order. `folder` is the name of the innermost enclosing folder ("" at top
// level); `added_at` is "YYYY-MM-DD HH:MM" (local time) from ADD_DATE, or empty when absent/invalid. Tags and
// attributes are case-insensitive, HTML entities (named basics and numeric) are decoded in titles, folder names and
// URLs, entries whose URL is not http, https or file (javascript:, data:, ...) or that contain whitespace, control
// characters or angle brackets are skipped, and broken markup (unterminated tags or quotes) loses at most the damaged entry.
// Does not de-duplicate and does not touch any BookmarkManager; the caller adds the records.
std::vector<PageBookmark> parse_netscape_bookmarks(const std::string& html);

} // namespace horeyeus
