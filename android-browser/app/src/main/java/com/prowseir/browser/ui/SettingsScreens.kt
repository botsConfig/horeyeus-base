// Prowseir for Android — settings: a root list of sections and one detail page per section.
// by roman a. s. arco
package com.prowseir.browser.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.os.Build
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import com.prowseir.browser.App
import com.prowseir.browser.BuildConfig
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.SearchEngine
import com.prowseir.browser.tor.TorController

class SettingsScreen(act: MainActivity) : Screen(act) {
    override val title = "Settings"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        // Shown only until Prowseir is the default browser; the button opens Android's own prompt.
        if (!act.isDefaultBrowser()) {
            val card = Ui.card(act, p)
            card.addView(Ui.row(act,
                Ui.icon(act, "globe", p.accent).apply { layoutParams = lin(act.dp(24), act.dp(24), r = act.dp(16)) },
                Ui.column(act,
                    Ui.text(act, "Make Prowseir your default browser", 16f, p.fg, Ui.medium),
                    Ui.text(act, "Links from other apps then open here, with the shield on.", 13f, p.muted)
                        .apply { layoutParams = lin(MATCH, WRAP, t = act.dp(2)) }
                ).apply { layoutParams = lin(0, WRAP, 1f) }), lin(MATCH, WRAP))
            card.addView(Ui.button(act, "Set as default", Btn.PRIMARY, p) { act.requestDefaultBrowser() },
                lin(MATCH, WRAP, t = act.dp(16)))
            col.addView(card, lin(MATCH, WRAP, b = act.dp(16)))
        }
        group(col,
            nav("contrast", "Appearance", Themes.byKey(prefs.theme).label + if (prefs.toolbarTop) " · toolbar on top" else "") { act.pushScreen(AppearanceScreen(act)) },
            nav("shield", "Privacy and shield", "Shield " + prefs.shieldLevel.lowercase()) { act.pushScreen(PrivacyScreen(act)) },
            nav("onion", "Tor", if (act.torMode) "On for the whole browser" else "Off") { act.pushScreen(TorScreen(act)) },
            nav("search", "Search engine", SearchEngine.fromKey(prefs.engine).label) { act.pushScreen(SearchScreen(act)) })
        col.addView(Ui.space(act, 16))
        group(col,
            nav("key", "Passwords", (if (prefs.savePasswords) "Saving on" else "Saving off") +
                (if (prefs.autofillLogins) " · autofill on" else " · autofill off")) { act.openPasswords() },
            nav("puzzle", "Extensions", "${App.i.exts.all().size} installed") { act.pushScreen(ExtensionsScreen(act)) },
            nav("user", "Account and sync", prefs.accountName.ifEmpty { "Not signed in" }) { act.pushScreen(AccountScreen(act)) },
            nav("download", "Downloads", "Saved in the phone's Downloads folder") { act.pushScreen(DownloadsScreen(act)) })
        col.addView(Ui.space(act, 16))
        group(col,
            nav("rotate-cw", "Updates", "Version ${BuildConfig.VERSION_NAME}") { act.pushScreen(UpdatesScreen(act)) },
            nav("zoom-in", "Accessibility", "Text size ${prefs.textZoom} %") { act.pushScreen(AccessibilityScreen(act)) },
            nav("info", "About", "Prowseir by roman a. s. arco") { act.pushScreen(AboutScreen(act)) })
    }
}

/** A tiny browser drawn from a palette: page, toolbar, address pill, text line. */
private class Swatch(ctx: Context, private val t: Palette, private val selected: Boolean, private val ring: Int) : View(ctx) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val r = RectF()
    private val clip = android.graphics.Path()

    override fun onDraw(c: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        val rad = context.dpf(12f)
        val inset = context.dpf(if (selected) 2f else 1f) / 2f
        paint.style = Paint.Style.FILL
        paint.color = t.bg
        r.set(inset, inset, w - inset, h - inset)
        c.drawRoundRect(r, rad, rad, paint)
        // text lines
        paint.color = t.fg
        r.set(w * 0.12f, h * 0.18f, w * 0.62f, h * 0.18f + context.dpf(6f))
        c.drawRoundRect(r, context.dpf(3f), context.dpf(3f), paint)
        paint.color = t.muted
        r.set(w * 0.12f, h * 0.34f, w * 0.8f, h * 0.34f + context.dpf(4f))
        c.drawRoundRect(r, context.dpf(2f), context.dpf(2f), paint)
        r.set(w * 0.12f, h * 0.44f, w * 0.5f, h * 0.44f + context.dpf(4f))
        c.drawRoundRect(r, context.dpf(2f), context.dpf(2f), paint)
        // toolbar with pill and accent dot
        val save = c.save()
        clip.rewind()
        r.set(inset, inset, w - inset, h - inset)
        clip.addRoundRect(r, rad, rad, android.graphics.Path.Direction.CW)
        c.clipPath(clip)
        paint.color = t.bar
        c.drawRect(0f, h * 0.72f, w, h, paint)
        paint.color = t.card
        r.set(w * 0.1f, h * 0.79f, w * 0.7f, h * 0.93f)
        c.drawRoundRect(r, h * 0.07f, h * 0.07f, paint)
        paint.color = t.accent
        c.drawCircle(w * 0.84f, h * 0.86f, h * 0.06f, paint)
        c.restoreToCount(save)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = context.dpf(if (selected) 2f else 1f)
        paint.color = if (selected) ring else t.border
        r.set(inset, inset, w - inset, h - inset)
        c.drawRoundRect(r, rad, rad, paint)
    }
}

class AppearanceScreen(act: MainActivity) : Screen(act) {
    override val title = "Appearance"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        section(col, "Theme")
        var row: LinearLayout? = null
        Themes.all.forEachIndexed { i, t ->
            if (i % 2 == 0) {
                row = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
                col.addView(row, lin(MATCH, WRAP, t = if (i == 0) 0 else act.dp(12)))
            }
            val on = t.key == prefs.theme
            val cell = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
            val box = FrameLayout(act)
            box.addView(Swatch(act, t, on, p.accent), frame(MATCH, MATCH))
            if (on) {
                val badge = FrameLayout(act)
                badge.background = Ui.rect(p.accent, act.dpf(11f))
                badge.addView(Ui.icon(act, "check", p.accentFg), frame(act.dp(14), act.dp(14), Gravity.CENTER))
                box.addView(badge, frame(act.dp(22), act.dp(22), Gravity.TOP or Gravity.END, t = act.dp(8), r = act.dp(8)))
            }
            box.contentDescription = t.label + if (on) ", selected" else ""
            box.isClickable = true
            box.setOnClickListener { if (!on) act.applyTheme(t.key) }
            Motion.press(box, 0.98f)
            cell.addView(box, lin(MATCH, act.dp(104)))
            cell.addView(Ui.text(act, t.label, 14f, if (on) p.fg else p.muted, if (on) Ui.medium else Ui.regular, 1), lin(MATCH, WRAP, t = act.dp(8)))
            row!!.addView(cell, lin(0, WRAP, 1f, l = if (i % 2 == 0) 0 else act.dp(6), r = if (i % 2 == 0) act.dp(6) else 0))
        }
        if (Themes.all.size % 2 == 1) row!!.addView(View(act), lin(0, 1, 1f, l = act.dp(6)))

        section(col, "Toolbar")
        group(col,
            switchRow("Toolbar on top", "The address bar sits under the status bar instead of at the bottom.", prefs.toolbarTop) {
                prefs.toolbarTop = it
                act.rebuildChrome(true)
            },
            switchRow("Hide toolbar while scrolling", "It comes back when you scroll up.", prefs.hideBarOnScroll) {
                prefs.hideBarOnScroll = it
                act.showBar()
            })

        section(col, "Pages")
        group(col, switchRow("Darken web pages", if (p.isLight) "Available with a dark theme." else "Pages without their own dark mode are darkened.",
            prefs.darkPages && !p.isLight, enabled = !p.isLight) {
            prefs.darkPages = it
            act.applyWebSettings()
        })
    }
}

class PrivacyScreen(act: MainActivity) : Screen(act) {
    override val title = "Privacy and shield"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        val levels = listOf("OFF", "STANDARD", "STRICT")
        val labels = listOf("Off", "Standard: block trackers and ads from other sites", "Strict: block every listed tracker host")
        section(col, "Shield")
        group(col,
            nav(null, "Blocking level", labels[levels.indexOf(prefs.shieldLevel).coerceAtLeast(0)]) {
                Sheets.choice(act, "Shield level", labels, levels.indexOf(prefs.shieldLevel)) { i ->
                    prefs.shieldLevel = levels[i]
                    act.shieldSettingsChanged()
                    reload()
                }
            },
            switchRow("Remove tracking parameters", "Strips utm_, fbclid, gclid and similar from links you open.", prefs.stripTracking) { prefs.stripTracking = it },
            switchRow("HTTPS only", "Opens the secure version of a site and does not fall back to http.", prefs.httpsOnly) { prefs.httpsOnly = it })

        section(col, "Sites")
        group(col,
            switchRow("Block third-party cookies", "Stops sites from following you through cookies set by other sites.", prefs.blockThirdPartyCookies) {
                prefs.blockThirdPartyCookies = it; act.applyWebSettings()
            },
            switchRow("JavaScript", "Most sites need it. Turning it off breaks many pages.", prefs.javascript) {
                prefs.javascript = it; act.applyWebSettings()
            },
            switchRow("Google Safe Browsing", "Warns about dangerous sites. Sends partial address hashes to Google.", prefs.safeBrowsing) {
                prefs.safeBrowsing = it; act.applyWebSettings()
            })

        section(col, "Your data")
        group(col,
            switchRow("Clear on exit", "Starts clean every time: history, cookies, cache and open tabs are deleted when Prowseir closes.", prefs.clearOnExit) { prefs.clearOnExit = it },
            row("trash", "Delete browsing data", "History, cookies, site data and cache", titleColor = p.danger) {
                Sheets.confirm(act, "Delete browsing data?", "History, cookies, site data and the cache are deleted. " +
                    "You will be signed out of sites. Bookmarks and downloads are kept.", "Delete", true) {
                    act.clearBrowsingData()
                    act.toast("Browsing data deleted")
                }
            })
        col.addView(Ui.text(act, "%,d trackers and ads blocked so far.".format(act.blockedTotal()), 12f, p.muted), lin(MATCH, WRAP, t = act.dp(16)))
    }
}

class TorScreen(act: MainActivity) : Screen(act) {
    override val title = "Tor"
    private var status: android.widget.TextView? = null

    override fun content(): View = scroll { col ->
        val supported = Build.VERSION.SDK_INT >= 29
        val st = Ui.text(act, statusText(), 13f, p.muted)
        status = st
        group(col, switchRow("Tor mode", if (supported) "Sends every tab through the Tor network. Slower, and some sites block it."
        else "Needs Android 10 or newer.", act.torMode, enabled = supported) { on ->
            if (on) Sheets.confirm(act, "Turn on Tor mode?", "Open tabs are reloaded through Tor and pages stay blocked until Tor " +
                "is connected. Downloads are switched off in Tor mode so they cannot bypass it. Tor hides your address from sites; " +
                "it does not make you anonymous if you sign in.", "Turn on") { act.setTorMode(true); reload() }
            else { act.setTorMode(false) }
            reload()
        })
        col.addView(st, lin(MATCH, WRAP, t = act.dp(12)))
        if (act.torMode) {
            col.addView(Ui.button(act, "New identity", Btn.DEFAULT, p) {
                act.torNewIdentity()
                act.toast("New Tor circuits for new connections")
            }, lin(WRAP, WRAP, t = act.dp(16)))
        }
        col.addView(Ui.text(act, "Tor mode is a whole-browser switch on Android: it always applies to every tab. It is off " +
            "again each time Prowseir starts.", 13f, p.muted), lin(MATCH, WRAP, t = act.dp(24)))
    }

    private fun statusText(): String = if (!act.torMode) "Tor is off." else when (act.torState()) {
        TorController.State.READY -> "Connected. All tabs use Tor."
        TorController.State.FAILED -> "Tor could not start: ${act.torError() ?: "unknown error"}. Pages stay blocked."
        else -> "Connecting… ${act.torPercent()} %"
    }

    fun torChanged() { status?.text = statusText() }
}

class SearchScreen(act: MainActivity) : Screen(act) {
    override val title = "Search engine"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        val rows = SearchEngine.values().map { e ->
            val on = e.key == prefs.engine
            row(null, e.label, null, Ui.icon(act, "check", if (on) p.accent else 0).apply { layoutParams = lin(act.dp(20), act.dp(20)) },
                titleColor = if (on) p.accent else p.fg) {
                prefs.engine = e.key
                reload()
            }
        }
        group(col, *rows.toTypedArray())
        col.addView(Ui.space(act, 16))
        group(col, switchRow("Search suggestions", "Shows the search engine's suggestions while you type words (engines without " +
            "their own use DuckDuckGo's). Addresses are never sent, and nothing is sent in private tabs or Tor mode.",
            prefs.searchSuggestions) { prefs.searchSuggestions = it })
    }
}

class UpdatesScreen(act: MainActivity) : Screen(act) {
    override val title = "Updates"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        group(col,
            row("info", "Prowseir ${BuildConfig.VERSION_NAME}", "Installed version"),
            switchRow("Check for updates", "Looks for a new version a few times a day and asks before installing.", prefs.autoUpdateCheck) { prefs.autoUpdateCheck = it })
        col.addView(Ui.button(act, "Check now", Btn.PRIMARY, p) { act.checkForUpdate(true) }, lin(WRAP, WRAP, t = act.dp(16)))
        col.addView(Ui.text(act, "Updates are downloaded from horeyeus.com, checked against their published fingerprint and " +
            "must be signed with the same key as this app.", 13f, p.muted), lin(MATCH, WRAP, t = act.dp(16)))
    }
}

class AccessibilityScreen(act: MainActivity) : Screen(act) {
    override val title = "Accessibility"

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        val sizes = listOf(85, 100, 115, 130, 150, 175)
        group(col,
            nav(null, "Page text size", "${prefs.textZoom} %") {
                Sheets.choice(act, "Page text size", sizes.map { "$it %" }, sizes.indexOf(prefs.textZoom)) { i ->
                    prefs.textZoom = sizes[i]
                    act.applyWebSettings()
                    reload()
                }
            },
            switchRow("Reduce motion", "Turns off slides and springs. Also follows the phone's \"remove animations\" setting.", prefs.reducedMotion) {
                prefs.reducedMotion = it
                Motion.refresh(act, it)
            })
    }
}

class AboutScreen(act: MainActivity) : Screen(act) {
    override val title = "About"

    override fun content(): View = scroll { col ->
        col.addView(Ui.text(act, "Prowseir", 24f, p.fg, Ui.title), lin(MATCH, WRAP))
        col.addView(Ui.text(act, "Version ${BuildConfig.VERSION_NAME} for Android · by roman a. s. arco", 14f, p.muted), lin(MATCH, WRAP, t = act.dp(4), b = act.dp(24)))
        val rows = arrayListOf(nav("globe", "Website", "horeyeus.com") { act.closeScreens(); act.navigate("https://horeyeus.com/") })
        if (!act.isDefaultBrowser()) rows.add(nav("house", "Make Prowseir the default browser", "Asks Android to open links here") { act.requestDefaultBrowser() })
        rows.add(nav("book-open", "Show the welcome pages again") { act.closeScreens(); act.showOnboarding() })
        group(col, *rows.toTypedArray())
        col.addView(Ui.text(act, "Pages are drawn by Android System WebView. Tor mode uses Tor by The Tor Project, packaged by " +
            "the Guardian Project (BSD-style licences). Icons follow the Lucide outline style (ISC licence).", 13f, p.muted),
            lin(MATCH, WRAP, t = act.dp(24)))
    }
}
