// Prowseir for Android — the start page, built from native views (no WebView is created for it).
// by roman a. s. arco
package com.prowseir.browser.ui

import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.prowseir.browser.MainActivity
import com.prowseir.browser.R
import com.prowseir.browser.core.Tab
import com.prowseir.browser.core.UrlInput
import com.prowseir.browser.core.Web
import com.prowseir.browser.tor.TorController
import org.json.JSONArray
import org.json.JSONObject
import java.util.Calendar

class Shortcut(val title: String, val url: String)

object Shortcuts {
    private val defaults = listOf(
        Shortcut("DuckDuckGo", "https://duckduckgo.com/"),
        Shortcut("Wikipedia", "https://www.wikipedia.org/"),
        Shortcut("YouTube", "https://m.youtube.com/"),
        Shortcut("GitHub", "https://github.com/"),
        Shortcut("Reddit", "https://www.reddit.com/"),
        Shortcut("Prowseir", "https://horeyeus.com/"),
    )

    fun load(raw: String): MutableList<Shortcut> {
        if (raw.isBlank()) return defaults.toMutableList()
        val out = ArrayList<Shortcut>()
        try {
            val arr = JSONArray(raw)
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                out.add(Shortcut(o.optString("t"), o.optString("u")))
            }
        } catch (e: Exception) { return defaults.toMutableList() }
        return out
    }

    fun save(list: List<Shortcut>): String {
        val arr = JSONArray()
        for (s in list) arr.put(JSONObject().put("t", s.title).put("u", s.url))
        return arr.toString()
    }
}

class HomeView(private val act: MainActivity, private val p: Palette, private val tab: Tab) : ScrollView(act) {
    private val col = LinearLayout(act)
    private var torCard: LinearLayout? = null
    private var torBar: View? = null
    private var torText: TextView? = null

    init {
        setBackgroundColor(p.bg)
        isFillViewport = true
        isVerticalScrollBarEnabled = false
        col.orientation = LinearLayout.VERTICAL
        col.setPadding(dp(16), dp(28), dp(16), dp(24))
        addView(col, FrameLayout.LayoutParams(MATCH, WRAP))
        build()
    }

    private fun build() {
        col.removeAllViews()
        val logo = ImageView(act).apply { setImageResource(R.drawable.logo); scaleType = ImageView.ScaleType.FIT_CENTER }
        val brand = Ui.row(act, logo.apply { layoutParams = lin(dp(40), dp(40), r = dp(12)) },
            Ui.text(act, "Prowseir", 18f, p.fg, Ui.title, 1))
        col.addView(brand, lin(WRAP, WRAP))

        if (act.torMode) addTorCard()

        if (tab.incognito) {
            col.addView(Ui.text(act, "Private tab", 28f, p.fg, Ui.title), lin(MATCH, WRAP, t = dp(28)))
            col.addView(searchPill(), lin(MATCH, dp(52), t = dp(16)))
            val card = Ui.card(act, p)
            card.addView(Ui.icon(act, "incognito", p.accent), lin(dp(40), dp(40), b = dp(12)))
            card.addView(Ui.text(act, "Pages you open here are not saved in history, and their cookies and site data " +
                "are deleted when you close the last private tab. Downloads and bookmarks are kept. Sites and your " +
                "network can still see what you do.", 14f, p.muted))
            if (!Web.privateProfileSupported()) {
                card.addView(Ui.text(act, "This phone's WebView is too old to keep private cookies apart from " +
                    "normal tabs. Update Android System WebView for full separation.", 14f, p.danger), lin(MATCH, WRAP, t = dp(12)))
            }
            col.addView(card, lin(MATCH, WRAP, t = dp(24)))
            return
        }

        col.addView(Ui.text(act, greeting(), 28f, p.fg, Ui.title), lin(MATCH, WRAP, t = dp(28)))
        col.addView(searchPill(), lin(MATCH, dp(52), t = dp(16)))
        col.addView(tiles(), lin(MATCH, WRAP, t = dp(24)))

        val closed = act.recentlyClosed()
        if (closed.isNotEmpty()) {
            col.addView(Ui.text(act, "Recently closed", 18f, p.fg, Ui.title), lin(MATCH, WRAP, t = dp(24), b = dp(12)))
            val card = Ui.card(act, p, 0)
            closed.take(4).forEachIndexed { i, c ->
                if (i > 0) card.addView(Ui.hline(act, p))
                val texts = Ui.column(act, Ui.text(act, c.title, 16f, p.fg, Ui.regular, 1),
                    Ui.text(act, UrlInput.hostOf(c.url), 13f, p.muted, Ui.regular, 1))
                val row = Ui.row(act,
                    Ui.icon(act, "clock", p.muted).apply { layoutParams = lin(dp(20), dp(20), l = dp(16), r = dp(16)) },
                    texts.apply { layoutParams = lin(0, WRAP, 1f, r = dp(16)) })
                row.minimumHeight = dp(56)
                row.background = Ui.ripple(p, null, context.dpf(12f))
                row.setOnClickListener { act.reopenClosed(c) }
                card.addView(row, lin(MATCH, WRAP))
            }
            col.addView(card, lin(MATCH, WRAP))
        }

        val blocked = act.blockedTotal()
        val stat = Ui.row(act,
            Ui.icon(act, "shield", p.ok).apply { layoutParams = lin(dp(20), dp(20), r = dp(12)) },
            Ui.text(act, if (blocked > 0) "%,d trackers and ads blocked".format(blocked) else "Shield is on: trackers and ads are blocked",
                14f, p.fg, Ui.regular, 2).apply { layoutParams = lin(0, WRAP, 1f) })
        stat.background = Ui.rect(p.panel, context.dpf(12f), p.border, dp(1))
        stat.setPadding(dp(16), dp(14), dp(16), dp(14))
        col.addView(stat, lin(MATCH, WRAP, t = dp(24)))

        col.addView(Ui.text(act, "by roman a. s. arco", 12f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = dp(24)))
    }

    private fun greeting(): String = when (Calendar.getInstance().get(Calendar.HOUR_OF_DAY)) {
        in 5..11 -> "Good morning"
        in 12..17 -> "Good afternoon"
        else -> "Good evening"
    }

    private fun searchPill(): View {
        val row = Ui.row(act,
            Ui.icon(act, "search", p.muted).apply { layoutParams = lin(dp(20), dp(20), l = dp(16), r = dp(12)) },
            Ui.text(act, "Search or type address", 16f, p.muted, Ui.regular, 1))
        row.background = Ui.ripple(p, Ui.rect(p.card, context.dpf(26f), p.border, dp(1)), context.dpf(26f))
        row.contentDescription = "Search or type address"
        row.setOnClickListener { act.focusAddressBar() }
        return row
    }

    private fun tiles(): View {
        val list = Shortcuts.load(act.prefs.shortcuts)
        val grid = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        val items = ArrayList<View>()
        for (s in list.take(11)) items.add(tile(s.title.take(1).uppercase().ifBlank { "•" }, s.title, null, {
            act.navigate(s.url)
        }, { edit(list, s) }))
        items.add(tile("", "Add", "plus", { add(list) }, null))
        var row: LinearLayout? = null
        items.forEachIndexed { i, v ->
            if (i % 4 == 0) {
                row = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
                grid.addView(row, lin(MATCH, WRAP, t = if (i == 0) 0 else dp(16)))
            }
            row!!.addView(v, lin(0, WRAP, 1f))
        }
        val last = row
        if (last != null) for (i in last.childCount until 4) last.addView(View(act), lin(0, 1, 1f))
        return grid
    }

    private fun tile(letter: String, label: String, icon: String?, click: () -> Unit, long: (() -> Unit)?): View {
        val box = FrameLayout(act)
        box.background = Ui.ripple(p, Ui.rect(p.panel, context.dpf(12f), p.border, dp(1)), context.dpf(12f))
        if (icon != null) box.addView(Ui.icon(act, icon, p.muted), frame(dp(24), dp(24), Gravity.CENTER))
        else box.addView(Ui.text(act, letter, 24f, p.accent, Ui.title, 1), frame(WRAP, WRAP, Gravity.CENTER))
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL }
        col.addView(box, lin(dp(64), dp(64)))
        col.addView(Ui.text(act, label, 12f, p.muted, Ui.regular, 1).apply { gravity = Gravity.CENTER }, lin(dp(76), WRAP, t = dp(8)))
        box.contentDescription = label
        box.setOnClickListener { click() }
        if (long != null) box.setOnLongClickListener { long(); true }
        Motion.press(box)
        return col
    }

    private fun add(list: MutableList<Shortcut>) {
        Sheets.input(act, "Add shortcut", "Address, e.g. example.com", action = "Add", uri = true) { raw ->
            val text = raw.trim()
            if (text.isEmpty()) return@input
            val url = if (text.contains("://")) text else "https://$text"
            if (!UrlInput.isHttp(url)) { act.toast("That is not a web address."); return@input }
            list.add(Shortcut(UrlInput.hostOf(url).removePrefix("www.").ifBlank { url }, url))
            act.prefs.shortcuts = Shortcuts.save(list)
            build()
        }
    }

    private fun edit(list: MutableList<Shortcut>, s: Shortcut) {
        Sheet(act).title(s.title)
            .action("pencil", "Rename") {
                Sheets.input(act, "Rename shortcut", "Name", s.title) { name ->
                    val i = list.indexOf(s)
                    if (i >= 0 && name.isNotBlank()) {
                        list[i] = Shortcut(name.trim(), s.url)
                        act.prefs.shortcuts = Shortcuts.save(list)
                        build()
                    }
                }
            }
            .action("trash", "Remove", p.danger) {
                list.remove(s)
                act.prefs.shortcuts = Shortcuts.save(list)
                build()
            }.show()
    }

    // ── Tor ──────────────────────────────────────────────────────────────────
    private fun addTorCard() {
        val card = Ui.card(act, p)
        val text = Ui.text(act, "", 14f, p.fg)
        val track = FrameLayout(act)
        track.background = Ui.rect(p.bg, context.dpf(4f), p.border, dp(1))
        val fill = View(act)
        fill.background = Ui.rect(p.tor, context.dpf(4f))
        fill.pivotX = 0f
        track.addView(fill, frame(MATCH, MATCH))
        card.addView(Ui.row(act, Ui.icon(act, "onion", p.tor).apply { layoutParams = lin(dp(20), dp(20), r = dp(12)) },
            text.apply { layoutParams = lin(0, WRAP, 1f) }))
        card.addView(track, lin(MATCH, dp(8), t = dp(12)))
        col.addView(card, lin(MATCH, WRAP, t = dp(16)))
        torCard = card; torBar = fill; torText = text
        updateTor(act.torState(), act.torPercent(), act.torError())
    }

    fun updateTor(state: TorController.State, percent: Int, error: String?) {
        val text = torText ?: return
        val bar = torBar ?: return
        when (state) {
            TorController.State.READY -> { text.text = "Connected to Tor. Every tab uses it."; bar.scaleX = 1f }
            TorController.State.FAILED -> { text.text = "Tor could not start: ${error ?: "unknown error"}. Pages stay blocked."; bar.scaleX = 0f }
            else -> { text.text = "Connecting to Tor… $percent %. Pages are blocked until it is ready."; bar.scaleX = percent / 100f }
        }
    }

    /** Fade + 8dp rise for each block, 30 ms apart. Only for a cold start or a new tab. */
    fun playEnter() {
        if (Motion.reduced) return
        for (i in 0 until col.childCount) Motion.fadeIn(col.getChildAt(i), Motion.PAGE, dp(8).toFloat(), i * 30L)
    }
}
