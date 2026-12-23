#pragma once
// Declares the page bookmark record and BookmarkManager.

#include <string>
#include <vector>

namespace horeyeus {

// ==================== BOOKMARK TYPES ====================
struct PageBookmark {
    std::string url;
    std::string title;
    std::string added_at;
};

class BookmarkManager {
public:
    bool init(const std::string& custom_dir = "");

    bool add_or_update_page(const std::string& url, const std::string& title);
    bool remove_page(const std::string& url);
    bool is_bookmarked(const std::string& url) const;
    const std::vector<PageBookmark>& page_bookmarks() const { return pages_; }

    std::string export_all_text() const;
    const std::string& storage_dir() const { return storage_dir_; }

private:
    void load();
    void save_pages() const;
    static std::string sanitize_field(const std::string& s);
    static std::string now_timestamp();

    std::string storage_dir_;
    std::vector<PageBookmark> pages_;
};

} // namespace horeyeus
