// Prowseir for Android — the tab switcher: a two-column grid of page cards, normal and private.
// Built when opened and thrown away when closed. by roman a. s. arco
package com.prowseir.browser.ui

import android.graphics.Bitmap
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.ItemTouchHelper
import androidx.recyclerview.widget.RecyclerView
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.Tab

class TabSwitcher(private val act: MainActivity, private val p: Palette, startIncognito: Boolean) : FrameLayout(act) {
    private var incognito = startIncognito
    private var items: List<Tab> = emptyList()
    private val list = RecyclerView(act)
    private val empty = Ui.text(act, "", 14f, p.muted).apply { gravity = Gravity.CENTER }
    private val adapter = Adapter()

    private class Card(val root: FrameLayout, val favicon: ImageView, val title: TextView, val close: ImageView,
                       val thumb: ImageView, val placeholder: ImageView) : RecyclerView.ViewHolder(root)

    init {
        setBackgroundColor(p.bg)
        isClickable = true
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        val top = LinearLayout(act).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(p.bar)
            setPadding(dp(4), 0, dp(12), 0)
        }
        top.addView(Ui.iconButton(act, "arrow-left", p.fg, p, "Back to page") { act.closeTabSwitcher(null) }, lin(dp(44), dp(44)))
        top.addView(Segmented(act, p, listOf("Tabs", "Private"), if (incognito) 1 else 0) { i ->
            incognito = i == 1
            reload()
        }, lin(WRAP, WRAP, l = dp(8)))
        top.addView(View(act), lin(0, 1, 1f))
        if (act.torMode) top.addView(Ui.pill(act, "Tor", p.tor), lin(WRAP, WRAP, r = dp(8)))
        top.addView(Ui.iconButton(act, "trash", p.fg, p, "Close all") { closeAll() }, lin(dp(44), dp(44)))
        col.addView(top, lin(MATCH, dp(56)))
        col.addView(Ui.hline(act, p))
        val holder = FrameLayout(act)
        list.layoutManager = GridLayoutManager(act, 2)
        list.adapter = adapter
        list.setHasFixedSize(true)
        list.clipToPadding = false
        list.setPadding(dp(10), dp(10), dp(10), dp(96))
        list.overScrollMode = View.OVER_SCROLL_NEVER
        holder.addView(list, frame(MATCH, MATCH))
        holder.addView(empty, frame(MATCH, WRAP, Gravity.CENTER, l = dp(32), r = dp(32)))
        col.addView(holder, lin(MATCH, 0, 1f))
        addView(col, frame(MATCH, MATCH))

        val plus = FrameLayout(act)
        plus.background = Ui.ripple(p, Ui.rect(p.accent, context.dpf(28f)), context.dpf(28f))
        plus.addView(Ui.icon(act, "plus", p.accentFg), frame(dp(24), dp(24), Gravity.CENTER))
        plus.contentDescription = "New tab"
        plus.setOnClickListener { act.closeTabSwitcher(act.newTab(incognito)) }
        Motion.press(plus)
        addView(plus, frame(dp(56), dp(56), Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL, b = dp(20)))

        ItemTouchHelper(object : ItemTouchHelper.SimpleCallback(0, ItemTouchHelper.LEFT or ItemTouchHelper.RIGHT) {
            override fun onMove(rv: RecyclerView, a: RecyclerView.ViewHolder, b: RecyclerView.ViewHolder) = false
            override fun onSwiped(h: RecyclerView.ViewHolder, dir: Int) {
                items.getOrNull(h.bindingAdapterPosition)?.let { close(it) }
            }
        }).attachToRecyclerView(list)
        reload()
    }

    private fun reload() {
        items = act.tabList().filter { it.incognito == incognito }
        adapter.notifyDataSetChanged()
        empty.text = if (items.isEmpty()) (if (incognito) "No private tabs. Tap + to open one." else "No tabs. Tap + to open one.") else ""
        val cur = items.indexOf(act.currentTab())
        if (cur > 1) list.scrollToPosition(cur)
    }

    private fun close(tab: Tab) {
        val i = items.indexOf(tab)
        act.closeTab(tab)
        items = act.tabList().filter { it.incognito == incognito }
        if (i >= 0) adapter.notifyItemRemoved(i) else adapter.notifyDataSetChanged()
        empty.text = if (items.isEmpty()) (if (incognito) "No private tabs. Tap + to open one." else "No tabs. Tap + to open one.") else ""
    }

    private fun closeAll() {
        if (items.isEmpty()) return
        Sheets.confirm(act, if (incognito) "Close all private tabs?" else "Close all tabs?",
            "${items.size} ${if (items.size == 1) "tab" else "tabs"} will be closed.", "Close all", true) {
            act.closeAllTabs(incognito)
            reload()
        }
    }

    private inner class Adapter : RecyclerView.Adapter<Card>() {
        override fun getItemCount() = items.size

        override fun onCreateViewHolder(parent: ViewGroup, type: Int): Card {
            val root = FrameLayout(act)
            val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
            val favicon = ImageView(act)
            val title = Ui.text(act, "", 13f, p.fg, Ui.medium, 1)
            val close = Ui.iconButton(act, "x", p.muted, p, "Close tab") {}
            close.setPadding(dp(13), dp(13), dp(13), dp(13))
            val head = Ui.row(act, favicon.apply { layoutParams = lin(dp(16), dp(16), l = dp(10), r = dp(8)) },
                title.apply { layoutParams = lin(0, WRAP, 1f) }, close.apply { layoutParams = lin(dp(44), dp(36)) })
            col.addView(head, lin(MATCH, dp(36)))
            val body = FrameLayout(act)
            val thumb = ImageView(act).apply { scaleType = ImageView.ScaleType.MATRIX }
            val placeholder = Ui.icon(act, "globe", p.border)
            body.addView(placeholder, frame(dp(40), dp(40), Gravity.CENTER))
            body.addView(thumb, frame(MATCH, MATCH))
            col.addView(body, lin(MATCH, dp(180), l = dp(1), r = dp(1), b = dp(1)))
            root.addView(col, frame(MATCH, WRAP))
            root.clipToOutline = true
            root.layoutParams = RecyclerView.LayoutParams(MATCH, WRAP).apply { setMargins(dp(6), dp(6), dp(6), dp(6)) }
            Motion.press(root, 0.98f)
            return Card(root, favicon, title, close, thumb, placeholder)
        }

        override fun onBindViewHolder(h: Card, pos: Int) {
            val tab = items[pos]
            val cur = tab === act.currentTab()
            h.root.background = Ui.rect(p.card, context.dpf(12f), if (cur) p.accent else p.border, dp(if (cur) 2 else 1))
            h.title.text = tab.label
            val fav = tab.favicon
            if (fav != null && !tab.showHome) h.favicon.setImageBitmap(fav)
            else h.favicon.setImageDrawable(IconDrawable(if (tab.incognito) "incognito" else if (tab.showHome) "house" else "globe", p.muted))
            setThumb(h.thumb, tab.thumb)
            h.placeholder.visibility = if (tab.thumb == null) View.VISIBLE else View.INVISIBLE
            h.root.setOnClickListener { act.closeTabSwitcher(tab) }
            h.close.setOnClickListener { close(tab) }
            h.root.contentDescription = tab.label
        }
    }

    /** Shows the top of the page snapshot, scaled to the card's width. */
    private fun setThumb(view: ImageView, bmp: Bitmap?) {
        view.setImageBitmap(bmp)
        if (bmp == null) return
        view.post {
            if (view.width > 0 && bmp.width > 0) {
                val m = android.graphics.Matrix()
                val s = view.width.toFloat() / bmp.width
                m.setScale(s, s)
                view.imageMatrix = m
            }
        }
    }
}
