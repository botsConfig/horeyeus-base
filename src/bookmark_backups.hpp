#pragma once
// Daily copies of the bookmarks: <data root>/bookmark-backups/bookmarks-YYYYMMDD-HHMMSS.tsv (local time, the format of
// bookmarks.tsv), the whole-file read and write both use, and the "Backups" section of the bookmarks page.
// by roman a. s. arco

#include "platform.hpp"

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace horeyeus::bookmark_backups {

// Automatic copies and the page section: Linux only for now.
#if defined(__linux__) && !defined(__APPLE__)
inline constexpr bool kAutomatic = true;
#else
inline constexpr bool kAutomatic = false;
#endif
inline constexpr size_t kKeep = 10;

inline std::filesystem::path folder(const std::string& data_root) {
    return std::filesystem::path(data_root) / "bookmark-backups";
}

// ==================== FILES ====================
// "Missing" and "Failed" are kept apart: a file that cannot be read never counts as an empty one.
enum class Read { Ok, Missing, Failed };

inline Read read_file(const std::filesystem::path& file, std::string& out) {
    out.clear();
    std::error_code ec;
    const auto st = std::filesystem::status(file, ec);
    if (st.type() == std::filesystem::file_type::not_found) return Read::Missing;
    if (ec || !std::filesystem::is_regular_file(st)) return Read::Failed;
    std::ifstream in(file, std::ios::binary);
    if (!in) return Read::Failed;
    char buf[65536];
    while (in.read(buf, sizeof buf), in.gcount() > 0) out.append(buf, static_cast<size_t>(in.gcount()));
    if (in.bad() || !in.eof()) {
        out.clear();
        return Read::Failed;
    }
    return Read::Ok;
}

// Owner-only, through a temp file and a rename, on every system. The temp name carries the process id, so two windows
// never write into the same one.
inline bool write_whole(const std::filesystem::path& target, const std::string& content) {
    std::filesystem::path part = target;
    part += "." + std::to_string(platform::current_pid()) + ".new";
    std::error_code ec;
    bool ok = platform::write_private_file(part, content);
    if (ok) {
        platform::atomic_replace_file(part, target, ec);
        ok = !ec;
    }
    if (!ok) std::filesystem::remove(part, ec);
    return ok;
}

// ==================== NAMES ====================
// Exactly bookmarks-YYYYMMDD-HHMMSS.tsv and nothing else, so a page can never name another file.
inline bool valid_name(const std::string& name) {
    static const char kForm[] = "bookmarks-########-######.tsv";
    if (name.size() != sizeof kForm - 1) return false;
    for (size_t i = 0; i < name.size(); ++i) {
        if (kForm[i] == '#') {
            if (name[i] < '0' || name[i] > '9') return false;
        } else if (name[i] != kForm[i]) {
            return false;
        }
    }
    return true;
}

inline std::string name_for(std::time_t now) {
    std::tm tm_buf{};
    platform::local_time_safe(now, tm_buf);
    char buf[64] = {0};
    std::strftime(buf, sizeof buf, "bookmarks-%Y%m%d-%H%M%S.tsv", &tm_buf);
    return buf;
}

// "24 December 2026, 09:00"; "" for a name of another form.
inline std::string when_text(const std::string& name) {
    static const char* const kMonths[] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
    if (!valid_name(name)) return "";
    const auto two = [&](size_t at) { return (name[at] - '0') * 10 + (name[at + 1] - '0'); };
    const int month = two(14), day = two(16);
    if (month < 1 || month > 12) return name;
    return std::to_string(day) + " " + kMonths[month - 1] + " " + name.substr(10, 4) + ", " + name.substr(19, 2) + ":" +
           name.substr(21, 2);
}

// ==================== CONTENT ====================
// How many bookmarks a list holds (a line needs three columns). 0 = nothing that can be restored: empty, not text, or
// cut off before the last line ended.
inline size_t count_bookmarks(const std::string& text) {
    if (text.empty() || text.back() != '\n' || text.find('\0') != std::string::npos) return 0;
    size_t n = 0, tabs = 0;
    for (char c : text) {
        if (c == '\t') ++tabs;
        else if (c == '\n') {
            if (tabs >= 2) ++n;
            tabs = 0;
        }
    }
    return n;
}

// True when a line that is not empty holds no bookmark.
inline bool has_damaged_lines(const std::string& text) {
    if (text.find('\0') != std::string::npos) return true;
    size_t tabs = 0, length = 0;
    for (char c : text) {
        if (c == '\n') {
            if (length > 0 && tabs < 2) return true;
            tabs = length = 0;
        } else if (c != '\r') {
            ++length;
            if (c == '\t') ++tabs;
        }
    }
    return length > 0 && tabs < 2;
}

// ==================== BACKUPS ====================
struct Entry {
    std::string name;
    size_t count = 0;  // 0 = cannot be read
};

// The file name as bytes: does not throw on Windows for a name outside the ANSI code page.
inline std::string file_name(const std::filesystem::path& p) {
    const auto u = p.filename().u8string();
    return std::string(u.begin(), u.end());
}

inline std::vector<std::string> names(const std::filesystem::path& dir) {  // newest first
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = file_name(it->path());
        if (valid_name(name)) out.push_back(name);
    }
    std::sort(out.rbegin(), out.rend());
    return out;
}

// The bookmarks of one backup; 0 when it is not a plain file or cannot be read.
inline size_t count_of(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file, ec))) return 0;
    std::string text;
    return read_file(file, text) == Read::Ok ? count_bookmarks(text) : 0;
}

inline std::vector<Entry> list(const std::filesystem::path& dir) {
    std::vector<Entry> out;
    for (const std::string& n : names(dir)) out.push_back({n, count_of(dir / n)});
    return out;
}

// Copies `text` as a backup made at `now`, never over another one (a taken second moves to the next). Returns the
// name, "" when there is nothing to copy or it could not be written.
inline std::string keep(const std::filesystem::path& dir, std::string text, std::time_t now) {
    if (!text.empty() && text.back() != '\n') text.push_back('\n');
    if (count_bookmarks(text) == 0 || !platform::ensure_private_dir(dir)) return "";
    for (int i = 0; i < 120; ++i) {
        const std::string name = name_for(now + i);
        std::string there;
        const Read state = read_file(dir / name, there);
        if (state == Read::Missing) return write_whole(dir / name, text) ? name : std::string();
        if (state == Read::Ok && there == text) return name;
    }
    return "";
}

// Before the first change of a day: the list as it was. Returns the new name, "" when none was made.
inline std::string before_change(const std::filesystem::path& dir, const std::string& current_text, std::time_t now) {
    const std::string today = name_for(now).substr(0, 18);  // "bookmarks-YYYYMMDD"
    for (const std::string& n : names(dir)) {
        std::error_code ec;
        if (n.compare(0, today.size(), today) == 0 && std::filesystem::file_size(dir / n, ec) > 0 && !ec) return "";
    }
    return keep(dir, current_text, now);
}

// Keeps the `newest` readable backups (`also_keep`, the one just made, is among them whatever its date).
inline void prune(const std::filesystem::path& dir, size_t newest, const std::string& also_keep = "") {
    size_t kept = also_keep.empty() ? 0 : 1;
    for (const std::string& n : names(dir)) {
        if (n == also_keep) continue;
        if (kept >= newest) {
            std::error_code ec;
            std::filesystem::remove(dir / n, ec);
        } else if (count_of(dir / n) > 0) {
            ++kept;
        }
    }
}

// Every backup and any half-made one. Returns how many backups went.
inline size_t remove_all(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (file_name(it->path()).rfind("bookmarks-", 0) == 0) files.push_back(it->path());
    size_t removed = 0;
    for (const auto& f : files) {
        const bool backup = valid_name(file_name(f));
        if (std::filesystem::remove(f, ec) && backup) ++removed;
    }
    return removed;
}

// ==================== PAGE SECTION ====================
// The end of the bookmarks page. Nothing here comes from a web page or a bookmark: names are checked, the rest is
// numbers and dates. `current` is the number of bookmarks now.
inline std::string section_html(const std::filesystem::path& dir, size_t current) {
    const std::vector<Entry> all = list(dir);
    std::string s =
        "<style>#bm-backups .btn-row{margin-top:12px}.bk-ask{display:flex;flex-wrap:wrap;align-items:center;gap:8px;padding:12px 0}"
        ".bk-ask[hidden]{display:none}.bk-ask p{flex:1 1 320px;margin:0}"
        "@media(max-width:640px){#bm-backups .row{flex-wrap:wrap}#bm-backups .row>div{flex-basis:100%}}</style>"
        "<details class=\"card\" id=\"bm-backups\" style=\"margin-top:24px\" data-cur=\"" + std::to_string(current) +
        "\"><summary>Backups" + (all.empty() ? std::string() : " (" + std::to_string(all.size()) + ")") + "</summary>";
    if (all.empty()) {
        s += "<p class=\"muted\">The first backup is made with your next change.</p>";
    } else {
        s += "<p class=\"muted\">PEROW copies your bookmarks before the first change of each day and keeps the newest 10 copies. "
             "Bookmarks you delete stay in these backups until newer ones replace them.</p>";
        for (const Entry& e : all) {
            const std::string when = when_text(e.name);
            const std::string count = std::to_string(e.count);
            s += "<div class=\"row\" data-backup=\"" + e.name + "\" data-n=\"" + count + "\" data-when=\"" + when +
                 "\"><div><span class=\"row-title\">" + when + "</span><span class=\"row-desc\">" +
                 (e.count == 0 ? std::string("Cannot be read") : count + (e.count == 1 ? " bookmark" : " bookmarks")) +
                 "</span></div>";
            if (e.count) s += "<button type=\"button\" class=\"btn btn-sm\" aria-label=\"Restore the backup from " + when + "\">Restore</button>";
            s += "</div>";
        }
        s += "<div class=\"btn-row\"><button type=\"button\" class=\"btn btn-sm btn-del\" id=\"bk-all\">Delete all backups</button></div>"
             "<div class=\"bk-ask\" id=\"bk-ask\" role=\"group\" aria-labelledby=\"bk-q\" hidden><p id=\"bk-q\"></p>"
             "<button type=\"button\" class=\"btn btn-sm\" id=\"bk-yes\"></button>"
             "<button type=\"button\" class=\"btn btn-sm\" id=\"bk-no\">Cancel</button></div>";
    }
    s += "</details>";
    s += R"BK(<script>(function(){
const BK_MSG='bookmarks-bulk';
const box=document.getElementById('bm-backups');
function reveal(){if(location.hash!=='#bm-backups')return;box.open=true;box.scrollIntoView({block:'start'});}
window.addEventListener('hashchange',reveal);
reveal();
window.addEventListener('load',reveal);
const ask=document.getElementById('bk-ask');
if(!ask)return;
const q=document.getElementById('bk-q'),yes=document.getElementById('bk-yes'),no=document.getElementById('bk-no');
let from=null,request=null,sent=false;
function close(focus){if(ask.hidden)return;ask.hidden=true;from.disabled=false;if(focus)from.focus();from=null;request=null;}
function open(btn,after,text,label,kind,req){
 close(false);from=btn;request=req;btn.disabled=true;q.textContent=text;yes.textContent=label;yes.className='btn btn-sm '+kind;
 after.after(ask);ask.hidden=false;no.focus();
}
box.addEventListener('click',e=>{
 const b=e.target.closest('button');if(!b||sent)return;
 if(b===no){close(true);return;}
 if(b===yes){sent=true;yes.disabled=no.disabled=true;post(BK_MSG+':'+JSON.stringify(request));return;}
 if(b.id==='bk-all'){
  const n=box.querySelectorAll('[data-backup]').length;
  open(b,b.parentElement,'Delete '+(n===1?'1 backup':'all '+n+' backups')+'? This cannot be undone. Your bookmarks stay.',
   n===1?'Delete the backup':'Delete the backups','btn-del',{op:'delete-backups'});
  return;
 }
 const row=b.closest('[data-backup]');if(!row)return;
 const n=Number(row.dataset.n),cur=Number(box.dataset.cur),when=row.dataset.when;
 const them='the '+n;
 const text=cur===0?'Bring back '+them+(n===1?' bookmark':' bookmarks')+' from '+when+'?'
  :'Replace your '+cur+(cur===1?' bookmark':' bookmarks')+' with '+them+' from '+when+'? Your current bookmarks are backed up first.';
 open(b,row,text,'Restore this backup','btn-primary',{op:'restore',backup:row.dataset.backup});
});
document.addEventListener('keydown',e=>{if(e.key!=='Escape'||ask.hidden)return;e.preventDefault();if(!sent)close(true);},true);
})();</script>)BK";
    return s;
}

}  // namespace horeyeus::bookmark_backups
