// Prowseir for Android — settings kept in SharedPreferences. by roman a. s. arco
package com.prowseir.browser.data

import android.content.Context
import android.content.SharedPreferences
import kotlin.reflect.KProperty

class Prefs(ctx: Context) {
    val sp: SharedPreferences = ctx.getSharedPreferences("prowseir", Context.MODE_PRIVATE)

    private inner class B(val key: String, val def: Boolean) {
        operator fun getValue(t: Prefs, p: KProperty<*>): Boolean = sp.getBoolean(key, def)
        operator fun setValue(t: Prefs, p: KProperty<*>, v: Boolean) = sp.edit().putBoolean(key, v).apply()
    }
    private inner class S(val key: String, val def: String) {
        operator fun getValue(t: Prefs, p: KProperty<*>): String = sp.getString(key, def) ?: def
        operator fun setValue(t: Prefs, p: KProperty<*>, v: String) = sp.edit().putString(key, v).apply()
    }
    private inner class I(val key: String, val def: Int) {
        operator fun getValue(t: Prefs, p: KProperty<*>): Int = sp.getInt(key, def)
        operator fun setValue(t: Prefs, p: KProperty<*>, v: Int) = sp.edit().putInt(key, v).apply()
    }
    private inner class L(val key: String, val def: Long) {
        operator fun getValue(t: Prefs, p: KProperty<*>): Long = sp.getLong(key, def)
        operator fun setValue(t: Prefs, p: KProperty<*>, v: Long) = sp.edit().putLong(key, v).apply()
    }

    // Appearance
    var theme by S("theme", "obsidian")
    var toolbarTop by B("toolbar_top", false)
    var hideBarOnScroll by B("hide_bar", true)
    var reducedMotion by B("reduced_motion", false)
    var darkPages by B("dark_pages", false)
    var textZoom by I("text_zoom", 100)
    var onboarded by B("onboarded", false)
    var shortcuts by S("shortcuts", "")

    // Search
    var engine by S("engine", "ddg")
    var searchSuggestions by B("search_suggestions", true)

    // Privacy. Defaults match the desktop build: tracking-parameter stripping is off until the user turns it on.
    var shieldLevel by S("shield", "STANDARD")
    var httpsOnly by B("https_only", false)
    var stripTracking by B("strip_tracking", false)
    var blockThirdPartyCookies by B("block_3p_cookies", true)
    var javascript by B("javascript", true)
    var clearOnExit by B("clear_on_exit", false)
    var safeBrowsing by B("safe_browsing", false)
    var blockedTotal by L("blocked_total", 0)
    var shieldAllow: Set<String>
        get() = sp.getStringSet("shield_allow", emptySet()) ?: emptySet()
        set(v) = sp.edit().putStringSet("shield_allow", HashSet(v)).apply()

    // Passwords
    var savePasswords by B("save_passwords", true)
    var autofillLogins by B("autofill_logins", true)

    // Account and sync
    var accountName by S("account_name", "")
    var accountPlus by B("account_plus", false)
    var syncBookmarks by B("sync_bookmarks", false)
    var lastSync by L("last_sync", 0)
    var lastBackup by L("last_backup", 0)

    // Updates
    var autoUpdateCheck by B("auto_update", true)
}
