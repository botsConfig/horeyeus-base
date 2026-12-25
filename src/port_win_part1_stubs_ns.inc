// ==================== PART 0 STUBS (namespace scope) ====================
// Windows port 2.7.0, part 1. TEMPORARY: part 0 of the port (Windows) defines these names; they are here only so that
// this branch type-checks and works alone. The merger deletes this file and its #include (in browser_ui_windows.cpp, next
// to port_win_part1_ns.inc) once part 0 is merged. Names and signatures follow src/browser_ui.cpp (Linux), where they are
// local helpers; part 0 may place them elsewhere (then adapt the calls in port_win_part1*.inc, nothing else).
//
// Expected from part 0 (namespace scope, anonymous namespace):
//   ClosedTabsStore g_closed_tabs;  void closed_tabs_save();  void closed_tabs_load(root, cfg);  bool closed_tab_storable(uri, isolated, tor);
//   SitePrefs g_site_prefs;  void site_prefs_save();  void site_prefs_load(root);
//   ui_fix4::HistoryTitles g_history_titles;
//   std::string sessions_dir();  bool session_url_ok(uri);  bool is_web_uri(uri);  const char* memory_saver_unsaved_js();
//   bool g_restore_defer_shown;  struct TabExtra { bool lazy, sleeping; int64_t last_active; };

ClosedTabsStore g_closed_tabs;
bool closed_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ui_life::closed_tab_address_ok(uri);  // http, https and file only
}
void closed_tabs_save() {}  // stub: memory only (part 0 writes <data_root>/closed_tabs.txt while restore_tabs is on)

SitePrefs g_site_prefs;
void site_prefs_save() {}  // stub: memory only

ui_fix4::HistoryTitles g_history_titles;

std::string sessions_dir() { return (std::filesystem::path(UserConfig::data_root_dir()) / "sessions").string(); }
bool session_url_ok(const std::string& u) { return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0); }
bool is_web_uri(const std::string& uri) { return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0; }

// A page with typed-in text (fields changed from their defaults, editable areas) stays loaded (same script as Linux).
const char* memory_saver_unsaved_js() {
    return "(function(){try{var e=document.querySelectorAll('input,textarea,[contenteditable]');for(var i=0;i<e.length;i++){var x=e[i];"
           "if(x.tagName==='INPUT'){var t=(x.type||'text').toLowerCase();if(t==='checkbox'||t==='radio'){if(x.checked!==x.defaultChecked)return true;}"
           "else if(t!=='hidden'&&t!=='submit'&&t!=='button'&&t!=='reset'&&t!=='image'&&x.value!==x.defaultValue)return true;}"
           "else if(x.tagName==='TEXTAREA'){if(x.value!==x.defaultValue)return true;}"
           "else if(x.isContentEditable&&(x.textContent||'').trim().length>0)return true;}return false;}catch(_){return true;}})()";
}

// [fix3] 4: true while a session is restored with a selected tab other than the first: no tab counts as the shown one yet.
bool g_restore_defer_shown = false;

struct TabExtra {
    bool lazy = false;      // restored tab that has not loaded its page yet
    bool sleeping = false;  // unloaded (memory saver / "Unload tab"): shows nothing until selected
    int64_t last_active = 0;
};
int64_t memory_saver_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void closed_tabs_load(const std::string& /*root*/, const UserConfig& /*cfg*/) {}  // stub: part 0 reads closed_tabs.txt
void site_prefs_load(const std::string& /*root*/) {}                              // stub: part 0 reads the site settings file
std::function<void(bool, const std::string&)> g_filter_loaded;                    // part 0: called when a filter list finished loading
void filter_list_reload(const UserConfig& /*cfg*/) {}                             // stub: part 0 (re)loads the filter lists
