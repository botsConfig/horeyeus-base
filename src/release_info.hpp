#pragma once
// Which beta this build is, and what is new in it. This is the one place to edit for a release: the three values below
// change together with the top block of docs/BETA_RELEASES.md, and a test fails when the two differ.

#include <string>

namespace horeyeus {

// "2.8.0-1". Empty means "not a beta build": no beta line and no "What is new" anywhere.
inline constexpr const char* kBetaRelease = "2.8.0-1";
// The day of the release, YYYY-MM-DD.
inline constexpr const char* kBetaDate = "2026-12-27";
// The notes of this release as plain text, in the form of docs/BETA_RELEASES.md: a line with the name of the group
// ("New", "Easier to use", "Fixed"), then one line "- Title: sentence." per entry.
inline constexpr const char* kReleaseNotes =
    "New\n"
    "- PEROW is the new name of Prowseir: your data and old addresses carry over. Bookmarks, history, settings and saved logins move to the new name at the first start, and links that begin with horeyeus:// or prowseir:// still open.\n"
    "- Windows and macOS catch up: both now include the features that the 2.7.0 update brought to Linux, for example saved sessions, settings for single sites and the cookies page. Several of the other new things in this list are for Linux first.\n"
    "- Stay signed in on the sites you choose: \"Stay signed in on ...\" in the menu keeps the cookies of that website after closing. All other cookies are forgotten, as before.\n"
    "- Links open beside their page, and closing a tab leads back: tabs opened from a page stand right next to it. \"All open tabs\" can also be sorted by site, with one button to close a whole group.\n"
    "- Page info where you can decide: the connection in plain words, and choices for camera, microphone, location, notifications, pop-ups, zoom and reader mode of this site.\n"
    "- The shortcuts you know: Ctrl+O opens a file, Alt+Home the home page and Ctrl+Shift+O the bookmarks. More everyday commands are in Quick find and can get a key of their own.\n"
    "- Reader mode that stays the way you set it: text size, line width, font and colours, with a sample in Settings > Tabs and browsing.\n"
    "- What is stored on this computer: one page shows every kind of data and its size. The cookies page says in plain words which websites remember you.\n"
    "- Easier to find: \"Where is it?\" lists the names you know from Chrome and Firefox, and \"Settings you changed\" takes back one setting at a time.\n"
    "- A page that did not load comes back by itself: PEROW notices when the network or the website is there again and loads the page once.\n"
    "\n"
    "Easier to use\n"
    "- Extensions: a switch for each one, plain words about where it runs, and a question before one is removed. The code is in a part for developers.\n"
    "- Reading list: \"To read\" and \"Read\", one clear button for each page, and Undo after removing one.\n"
    "\n"
    "Fixed\n"
    "- Windows no longer undo each other's changes: settings, shortcuts, site settings and the reading list keep what you changed in any open window.\n"
    "- Reading list with the keyboard: Return on a title opens the page. Before, it only marked the page as read.\n";

// A release id as it is kept in config.ini: digits, dots and hyphens, at most 32 characters. Empty is allowed ("none").
inline bool valid_release_id(const std::string& id) {
    return id.size() <= 32 && id.find_first_not_of("0123456789.-") == std::string::npos;
}

}  // namespace horeyeus
