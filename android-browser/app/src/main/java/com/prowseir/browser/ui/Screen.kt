// Prowseir for Android — base for the full-screen pages that slide over the browser (bookmarks, history,
// downloads, settings …) and the rows they share. by roman a. s. arco
package com.prowseir.browser.ui

import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView
import com.prowseir.browser.MainActivity

abstract class Screen(val act: MainActivity) {
    val p: Palette get() = T.p
    abstract val title: String
    /** True for pages that must not appear in screenshots or the recent-apps view. */
    open val secure: Boolean = false
    private var holder: FrameLayout? = null

    /** Builds the whole page for the current palette. Called again after a theme change. */
    fun create(): View {
        val col = LinearLayout(act).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(p.bg)
            isClickable = true
        }
        val bar = LinearLayout(act).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(p.bar)
            setPadding(act.dp(4), 0, act.dp(4), 0)
        }
        bar.addView(Ui.iconButton(act, "arrow-left", p.fg, p, "Back") { act.popScreen() }, lin(act.dp(44), act.dp(44)))
        bar.addView(Ui.text(act, title, 18f, p.fg, Ui.title, 1), lin(0, WRAP, 1f, l = act.dp(8)))
        actions(bar)
        col.addView(bar, lin(MATCH, act.dp(56)))
        col.addView(Ui.hline(act, p))
        val h = FrameLayout(act)
        holder = h
        h.addView(content(), frame(MATCH, MATCH))
        col.addView(h, lin(MATCH, 0, 1f))
        return col
    }

    protected abstract fun content(): View
    protected open fun actions(bar: LinearLayout) {}
    open fun onRemoved() {}

    /** Rebuilds only the part under the top bar. */
    fun reload() {
        val h = holder ?: return
        h.removeAllViews()
        h.addView(content(), frame(MATCH, MATCH))
    }

    protected fun action(bar: LinearLayout, icon: String, desc: String, run: () -> Unit) {
        bar.addView(Ui.iconButton(act, icon, p.fg, p, desc) { run() }, lin(act.dp(44), act.dp(44)))
    }

    // ── Shared building blocks ───────────────────────────────────────────────
    protected fun scroll(build: (LinearLayout) -> Unit): View {
        val col = LinearLayout(act).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(act.dp(16), act.dp(16), act.dp(16), act.dp(32))
        }
        build(col)
        return ScrollView(act).apply {
            isVerticalScrollBarEnabled = false
            addView(col, FrameLayout.LayoutParams(MATCH, WRAP))
        }
    }

    protected fun section(col: LinearLayout, label: String) {
        col.addView(Ui.text(act, label, 18f, p.fg, Ui.title), lin(MATCH, WRAP, t = if (col.childCount == 0) 0 else act.dp(24), b = act.dp(12)))
    }

    /** A card whose children are separated by hairlines. */
    protected fun group(col: LinearLayout, vararg rows: View) {
        val card = Ui.card(act, p, 0)
        rows.forEachIndexed { i, r ->
            if (i > 0) card.addView(Ui.hline(act, p))
            card.addView(r, lin(MATCH, WRAP))
        }
        col.addView(card, lin(MATCH, WRAP))
    }

    protected fun row(icon: String?, title: String, summary: String? = null, trailing: View? = null,
                      titleColor: Int = p.fg, click: (() -> Unit)? = null): LinearLayout {
        val texts = Ui.column(act, Ui.text(act, title, 16f, titleColor, Ui.regular))
        if (!summary.isNullOrEmpty()) texts.addView(Ui.text(act, summary, 13f, p.muted), lin(MATCH, WRAP, t = act.dp(2)))
        val r = LinearLayout(act).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = act.dp(56)
            setPadding(act.dp(16), act.dp(10), act.dp(12), act.dp(10))
        }
        if (icon != null) r.addView(Ui.icon(act, icon, p.muted), lin(act.dp(22), act.dp(22), r = act.dp(16)))
        r.addView(texts, lin(0, WRAP, 1f, r = act.dp(12)))
        if (trailing != null) r.addView(trailing)
        if (click != null) {
            r.background = Ui.ripple(p, null, act.dpf(12f))
            r.setOnClickListener { click() }
        }
        return r
    }

    protected fun switchRow(title: String, summary: String?, checked: Boolean, enabled: Boolean = true,
                            change: (Boolean) -> Unit): LinearLayout {
        val sw = PSwitch(act, p, checked, change)
        sw.isEnabled = enabled
        sw.contentDescription = title
        val r = row(null, title, summary, sw)
        if (enabled) {
            r.background = Ui.ripple(p, null, act.dpf(12f))
            r.setOnClickListener { sw.setChecked(!sw.isChecked, true, true) }
        }
        return r
    }

    protected fun nav(icon: String?, title: String, summary: String? = null, click: () -> Unit): LinearLayout =
        row(icon, title, summary, Ui.icon(act, "chevron-right", p.muted).apply { layoutParams = lin(act.dp(18), act.dp(18)) }, click = click)

    protected fun emptyState(icon: String, text: String): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER }
        col.addView(Ui.icon(act, icon, p.border), lin(act.dp(56), act.dp(56)))
        col.addView(Ui.text(act, text, 14f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(12), l = act.dp(32), r = act.dp(32)))
        return col
    }
}

/** One list line: leading icon or letter, title, subtitle, optional trailing text. Reused by RecyclerViews. */
class ListRow(act: MainActivity, p: Palette) : LinearLayout(act) {
    val icon = Ui.icon(act, "globe", p.muted)
    val title: TextView = Ui.text(act, "", 16f, p.fg, Ui.regular, 1)
    val sub: TextView = Ui.text(act, "", 13f, p.muted, Ui.regular, 1)
    val trailing: TextView = Ui.text(act, "", 12f, p.muted, Ui.regular, 1)

    init {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = dp(56)
        setPadding(dp(16), dp(8), dp(16), dp(8))
        background = Ui.ripple(p, null, 0f)
        addView(icon, lin(dp(20), dp(20), r = dp(16)))
        addView(Ui.column(act, title, sub), lin(0, WRAP, 1f))
        addView(trailing, lin(WRAP, WRAP, l = dp(12)))
        layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
    }
}

class SimpleHolder(v: View) : RecyclerView.ViewHolder(v)

/** Minimal adapter: `make` builds a row for a view type, `bind` fills it. */
class RowAdapter<T>(var items: List<T>, private val typeOf: (T) -> Int, private val make: (ViewGroup, Int) -> View,
                    private val bind: (View, T) -> Unit) : RecyclerView.Adapter<SimpleHolder>() {
    override fun getItemCount() = items.size
    override fun getItemViewType(position: Int) = typeOf(items[position])
    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) = SimpleHolder(make(parent, viewType))
    override fun onBindViewHolder(holder: SimpleHolder, position: Int) = bind(holder.itemView, items[position])
}
