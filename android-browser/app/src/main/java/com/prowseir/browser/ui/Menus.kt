// Prowseir for Android — the main menu sheet, the shield sheet and the link/image long-press menu.
// by roman a. s. arco
package com.prowseir.browser.ui

import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.Tab
import com.prowseir.browser.core.UrlInput

object Menus {
    private fun round(act: MainActivity, p: Palette, icon: String, desc: String, enabled: Boolean, color: Int, run: () -> Unit): View {
        val b = FrameLayout(act)
        b.background = Ui.ripple(p, Ui.rect(p.card, act.dpf(24f), p.border, act.dp(1)), act.dpf(24f))
        b.addView(Ui.icon(act, icon, if (enabled) color else p.border, filled = icon == "star" && color == p.accent), frame(act.dp(22), act.dp(22), Gravity.CENTER))
        b.contentDescription = desc
        b.isEnabled = enabled
        if (enabled) { b.setOnClickListener { run() }; Motion.press(b) }
        return b
    }

    private fun cell(act: MainActivity, p: Palette, icon: String, label: String, color: Int, run: () -> Unit): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER }
        col.addView(Ui.icon(act, icon, color), lin(act.dp(24), act.dp(24)))
        col.addView(Ui.text(act, label, 12f, p.fg, Ui.regular, 1).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(8)))
        col.background = Ui.ripple(p, null, act.dpf(12f))
        col.contentDescription = label
        col.setOnClickListener { run() }
        Motion.press(col)
        return col
    }

    fun main(act: MainActivity, tab: Tab) {
        val s = Sheet(act)
        val p = s.p
        val onPage = !tab.showHome && UrlInput.isHttp(tab.url)
        val top = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER }
        fun addRound(v: View) { top.addView(View(act), lin(0, 1, 1f)); top.addView(v, lin(act.dp(48), act.dp(48))) }
        addRound(round(act, p, "arrow-left", "Back", act.canGoBack(), p.fg) { s.dismiss(); act.goBack() })
        addRound(round(act, p, "arrow-right", "Forward", act.canGoForward(), p.fg) { s.dismiss(); act.goForward() })
        addRound(round(act, p, "share", "Share", onPage, p.fg) { s.dismiss(); act.sharePage() })
        val marked = act.isBookmarked()
        addRound(round(act, p, "star", if (marked) "Remove bookmark" else "Bookmark this page", onPage, if (marked) p.accent else p.fg) {
            s.dismiss(); act.toggleBookmark()
        })
        addRound(round(act, p, if (tab.loading) "x" else "rotate-cw", if (tab.loading) "Stop" else "Reload", onPage, p.fg) { s.dismiss(); act.reloadOrStop() })
        top.addView(View(act), lin(0, 1, 1f))
        s.body.addView(top, lin(MATCH, WRAP, t = act.dp(4), b = act.dp(16)))
        s.body.addView(Ui.hline(act, p))

        val items = listOf(
            Triple("plus", "New tab") { act.newTab(false); Unit },
            Triple("incognito", "Private tab") { act.newTab(true); Unit },
            Triple("bookmark", "Bookmarks") { act.pushScreen(BookmarksScreen(act)) },
            Triple("clock", "History") { act.pushScreen(HistoryScreen(act)) },
            Triple("download", "Downloads") { act.pushScreen(DownloadsScreen(act)) },
            Triple("search", "Find") { act.openFind() },
            Triple("monitor", if (tab.desktop) "Mobile site" else "Desktop site") { act.toggleDesktop() },
            Triple("puzzle", "Extensions") { act.pushScreen(ExtensionsScreen(act)) },
            Triple("contrast", "Theme") { act.pushScreen(AppearanceScreen(act)) },
            Triple("onion", "Tor") { act.pushScreen(TorScreen(act)) },
            Triple("sliders", "Settings") { act.pushScreen(SettingsScreen(act)) },
            Triple("user", "Account") { act.pushScreen(AccountScreen(act)) })
        var row: LinearLayout? = null
        items.forEachIndexed { i, (icon, label, run) ->
            if (i % 4 == 0) {
                row = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
                s.body.addView(row, lin(MATCH, act.dp(72), t = if (i == 0) act.dp(8) else 0))
            }
            val color = when {
                icon == "onion" && act.torMode -> p.tor
                icon == "monitor" && tab.desktop -> p.accent
                else -> p.fg
            }
            val disabled = (icon == "search" || icon == "monitor") && !onPage
            val v = cell(act, p, icon, label, if (disabled) p.border else color) { if (!disabled) { s.dismiss(); run() } }
            row!!.addView(v, lin(0, MATCH, 1f))
        }
        val update = act.pendingUpdateLabel()
        if (update != null) {
            val r = Ui.row(act, Ui.icon(act, "download", p.info).apply { layoutParams = lin(act.dp(20), act.dp(20), r = act.dp(12)) },
                Ui.text(act, update, 14f, p.fg, Ui.medium, 1).apply { layoutParams = lin(0, WRAP, 1f) },
                Ui.pill(act, "Update", p.info))
            r.minimumHeight = act.dp(48)
            r.setPadding(act.dp(12), 0, act.dp(12), 0)
            r.background = Ui.ripple(p, Ui.rect(p.card, act.dpf(12f), p.border, act.dp(1)), act.dpf(12f))
            r.setOnClickListener { s.dismiss(); act.startPendingUpdate() }
            s.body.addView(r, lin(MATCH, WRAP, t = act.dp(8)))
        }
        s.show()
    }

    fun shield(act: MainActivity, tab: Tab) {
        val s = Sheet(act)
        val p = s.p
        s.title("Shield")
        val host = tab.pageHost
        if (tab.showHome || host.isEmpty()) {
            s.message("Blocks trackers and ads before they load. Level: ${act.prefs.shieldLevel.lowercase()}.")
        } else {
            val on = act.shieldEnabled() && !tab.shieldOff
            s.message(if (!act.shieldEnabled()) "The shield is switched off in settings."
            else if (on) "${tab.blocked} ${if (tab.blocked == 1) "request" else "requests"} blocked on this page."
            else "The shield is off for $host.")
            if (act.shieldEnabled()) {
                val sw = PSwitch(act, p, on) { act.setShieldForSite(host, it); s.dismiss() }
                sw.contentDescription = "Shield on $host"
                val r = Ui.row(act, Ui.column(act, Ui.text(act, "Shield on this site", 16f, p.fg),
                    Ui.text(act, host, 13f, p.muted, Ui.regular, 1)).apply { layoutParams = lin(0, WRAP, 1f) }, sw)
                r.minimumHeight = act.dp(56)
                s.body.addView(r, lin(MATCH, WRAP))
            }
            val secure = tab.url.startsWith("https://")
            s.body.addView(Ui.row(act,
                Ui.icon(act, if (secure) "lock" else "lock-open", if (secure) p.ok else p.danger).apply { layoutParams = lin(act.dp(20), act.dp(20), r = act.dp(12)) },
                Ui.text(act, if (secure) "Connection is encrypted (HTTPS)" else "Connection is not encrypted (HTTP)", 14f, p.fg)
            ).apply { minimumHeight = act.dp(44) }, lin(MATCH, WRAP))
        }
        s.action("sliders", "Privacy and shield settings") { act.pushScreen(PrivacyScreen(act)) }
        s.show()
    }

    fun link(act: MainActivity, tab: Tab, link: String?, image: String?) {
        val s = Sheet(act)
        s.title(UrlInput.hostOf(link ?: image ?: "").ifBlank { "Link" })
        s.message((link ?: image ?: "").take(200))
        if (link != null) {
            s.action("plus", "Open in new tab") { act.openInNewTab(link, tab.incognito, background = true) }
            if (!tab.incognito) s.action("incognito", "Open in private tab") { act.openInNewTab(link, true) }
            s.action("copy", "Copy link") { act.copyText(link) }
            s.action("share", "Share link") { act.shareText(link) }
        }
        if (image != null) {
            s.action("external", "Open image") { act.openInNewTab(image, tab.incognito) }
            s.action("download", "Save image") { act.downloadUrl(tab, image) }
        }
        s.show()
    }
}
