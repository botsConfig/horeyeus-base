// Prowseir for Android — the suggestion list that opens next to the address bar while typing: the search
// row, matches from history and bookmarks, and the search engine's suggestions. by roman a. s. arco
package com.prowseir.browser.ui

import android.graphics.drawable.GradientDrawable
import android.text.SpannableString
import android.text.Spanned
import android.text.style.ForegroundColorSpan
import android.view.View
import android.widget.LinearLayout
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.UrlInput
import com.prowseir.browser.data.Kind
import com.prowseir.browser.data.SuggestEntry

class SuggestPanel(private val act: MainActivity, private val p: Palette, private val barOnTop: Boolean) : LinearLayout(act) {
    private var shown = false

    init {
        orientation = VERTICAL
        // Same surface as the sheets: `panel`, 16dp corners on the side away from the toolbar.
        val r = act.dpf(16f)
        background = GradientDrawable().apply {
            setColor(p.panel)
            cornerRadii = if (barOnTop) floatArrayOf(0f, 0f, 0f, 0f, r, r, r, r) else floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f)
        }
        setPadding(0, if (barOnTop) 0 else dp(8), 0, if (barOnTop) dp(8) else 0)
        isClickable = true
        visibility = View.GONE
    }

    /** `query` is what the user typed; `items` are ranked, best first. The best row sits next to the toolbar. */
    fun update(query: String, engineLabel: String, items: List<SuggestEntry>) {
        if (query.isBlank()) { hide(); return }
        val rows = ArrayList<View>()
        rows.add(row("search", query, "Search with $engineLabel", query, highlight = true) { act.onBarSubmit(query) })
        for (e in items.take(7)) rows.add(entryRow(e, query))
        present(rows, null)
    }

    /** Shown before anything is typed: the most visited sites. */
    fun showSites(items: List<SuggestEntry>) {
        if (items.isEmpty()) { hide(); return }
        present(items.take(6).map { entryRow(it, "") }, "Most visited")
    }

    private fun entryRow(e: SuggestEntry, query: String): View = when (e.kind) {
        Kind.SEARCH -> row("search", completion(e.title, query), "", e.title, false) { act.onBarSubmit(e.title) }
        else -> {
            val (host, rest) = UrlInput.splitForDisplay(e.url)
            row(if (e.kind == Kind.BOOKMARK) "bookmark" else "clock", e.title.ifBlank { host }, host + rest, e.url, false) { act.onBarSubmit(e.url) }
        }
    }

    /** The typed part is dimmed so the part the engine adds stands out. */
    private fun completion(text: String, query: String): CharSequence {
        val q = query.trim()
        if (q.isEmpty() || !text.startsWith(q, ignoreCase = true) || text.length == q.length) return text
        return SpannableString(text).apply { setSpan(ForegroundColorSpan(p.muted), 0, q.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE) }
    }

    private fun present(rows: List<View>, label: String?) {
        removeAllViews()
        // Bottom toolbar: the list grows upward, so the best row comes last. A label always heads the list.
        if (label != null) addView(Ui.text(act, label, 12f, p.muted, Ui.medium, 1).apply {
            setPadding(dp(16), dp(8), dp(16), dp(4))
        }, lin(MATCH, WRAP))
        for (v in if (barOnTop) rows else rows.reversed()) addView(v, lin(MATCH, dp(52)))
        if (!shown) {
            shown = true
            Motion.fadeIn(this, Motion.FADE, rise = if (barOnTop) -dp(4).toFloat() else dp(4).toFloat())
        }
    }

    fun hide() {
        if (!shown && visibility == View.GONE) return
        shown = false
        animate().cancel()
        visibility = View.GONE
        removeAllViews()
    }

    private fun row(icon: String, title: CharSequence, sub: String, fill: String, highlight: Boolean, run: () -> Unit): View {
        val texts = Ui.column(act, Ui.text(act, title, 16f, p.fg, Ui.regular, 1))
        if (sub.isNotEmpty()) texts.addView(Ui.text(act, sub, 13f, p.muted, Ui.regular, 1), lin(MATCH, WRAP, t = dp(2)))
        val r = Ui.row(act,
            Ui.icon(act, icon, if (highlight) p.accent else p.muted).apply { layoutParams = lin(dp(20), dp(20), l = dp(16), r = dp(16)) },
            texts.apply { layoutParams = lin(0, WRAP, 1f) },
            Ui.iconButton(act, "arrow-up-left", p.muted, p, "Put in the address bar") { act.fillBar(fill) }
                .apply { layoutParams = lin(dp(44), dp(44), r = dp(4)) })
        r.background = Ui.ripple(p, if (highlight) Ui.rect(Palette.alpha(p.accent, 0.12f), 0f) else null, 0f)
        r.setOnClickListener { run() }
        return r
    }
}
