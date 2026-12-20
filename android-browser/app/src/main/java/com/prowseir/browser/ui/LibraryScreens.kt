// Prowseir for Android — bookmarks, history and downloads. One list layout for all three.
// by roman a. s. arco
package com.prowseir.browser.ui

import android.app.DownloadManager
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.text.Editable
import android.text.TextWatcher
import android.text.format.DateUtils
import android.text.format.Formatter
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import androidx.recyclerview.widget.ItemTouchHelper
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.prowseir.browser.App
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.UrlInput
import com.prowseir.browser.data.BookmarkRow
import com.prowseir.browser.data.DownloadRow
import com.prowseir.browser.data.HistoryRow
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale

/** Shared frame: optional search field above a RecyclerView, with an empty state. */
abstract class ListScreen(act: MainActivity) : Screen(act) {
    protected var query = ""
    private var searchOpen = false
    protected var list: RecyclerView? = null
    private var holder: FrameLayout? = null
    protected abstract val emptyIcon: String
    protected abstract val emptyText: String
    protected open val searchable = true

    override fun actions(bar: LinearLayout) {
        if (searchable) action(bar, "search", "Search") { searchOpen = !searchOpen; if (!searchOpen) query = ""; reload() }
    }

    protected abstract fun adapter(): RecyclerView.Adapter<*>
    protected abstract fun isEmpty(): Boolean
    protected abstract fun load(done: () -> Unit)

    override fun content(): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        if (searchOpen) {
            val field: EditText = Ui.input(act, p, "Search")
            field.setText(query)
            field.addTextChangedListener(object : TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                override fun afterTextChanged(s: Editable?) { query = s?.toString() ?: ""; refresh() }
            })
            col.addView(field, lin(MATCH, WRAP, l = act.dp(16), t = act.dp(12), r = act.dp(16), b = act.dp(4)))
            field.post { act.showKeyboard(field) }
        }
        val h = FrameLayout(act)
        holder = h
        val rv = RecyclerView(act)
        rv.layoutManager = LinearLayoutManager(act)
        rv.adapter = adapter()
        rv.overScrollMode = View.OVER_SCROLL_NEVER
        list = rv
        attach(rv)
        h.addView(rv, frame(MATCH, MATCH))
        col.addView(h, lin(MATCH, 0, 1f))
        refresh()
        return col
    }

    protected open fun attach(rv: RecyclerView) {}

    fun refresh() {
        load {
            val h = holder ?: return@load
            list?.adapter?.notifyDataSetChanged()
            if (h.childCount > 1) h.removeViewAt(1)
            if (isEmpty()) h.addView(emptyState(emptyIcon, if (query.isBlank()) emptyText else "Nothing matches \"$query\"."), frame(MATCH, MATCH))
        }
    }

    protected fun copy(text: String) {
        val cm = act.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        cm.setPrimaryClip(ClipData.newPlainText("link", text))
        act.toast("Copied")
    }

    protected fun bg(work: () -> Unit) = App.i.io.execute(work)
}

class BookmarksScreen(act: MainActivity) : ListScreen(act) {
    override val title = "Bookmarks"
    override val emptyIcon = "bookmark"
    override val emptyText = "No bookmarks yet. Use the star in the menu to save a page."
    private var rows: List<BookmarkRow> = emptyList()
    private val ad = RowAdapter<BookmarkRow>(emptyList(), { 0 }, { _, _ -> ListRow(act, p) }) { v, b ->
        v as ListRow
        v.icon.setImageDrawable(IconDrawable("bookmark", p.accent))
        v.title.text = b.title.ifBlank { UrlInput.hostOf(b.url) }
        v.sub.text = UrlInput.hostOf(b.url)
        v.setOnClickListener { act.closeScreens(); act.navigate(b.url) }
        v.setOnLongClickListener { menu(b); true }
    }

    override fun adapter() = ad
    override fun isEmpty() = rows.isEmpty()
    override fun load(done: () -> Unit) {
        val q = query
        bg {
            val r = App.i.db.bookmarks(q)
            App.i.ui { rows = r; ad.items = r; done() }
        }
    }

    private fun menu(b: BookmarkRow) {
        Sheet(act).title(b.title.ifBlank { b.url })
            .action("plus", "Open in new tab") { act.closeScreens(); act.openInNewTab(b.url, false) }
            .action("incognito", "Open in private tab") { act.closeScreens(); act.openInNewTab(b.url, true) }
            .action("pencil", "Edit") { edit(b) }
            .action("copy", "Copy link") { copy(b.url) }
            .action("trash", "Delete", p.danger) { bg { App.i.db.removeBookmark(b.url); act.bookmarksChanged(); App.i.ui { refresh() } } }
            .show()
    }

    private fun edit(b: BookmarkRow) {
        Sheets.input(act, "Edit bookmark", "Name", b.title) { name ->
            Sheets.input(act, "Edit bookmark", "Address", b.url, uri = true) { url ->
                val u = url.trim()
                if (!UrlInput.isHttp(u)) { act.toast("That is not a web address."); return@input }
                bg { App.i.db.updateBookmark(b.url, u, name.trim()); act.bookmarksChanged(); App.i.ui { refresh() } }
            }
        }
    }
}

class HistoryScreen(act: MainActivity) : ListScreen(act) {
    override val title = "History"
    override val emptyIcon = "clock"
    override val emptyText = "Pages you visit show up here. Private tabs are never listed."
    private var rows: List<Any> = emptyList()   // String = date header, HistoryRow = entry
    private val time = SimpleDateFormat("HH:mm", Locale.getDefault())
    private val ad = RowAdapter<Any>(emptyList(), { if (it is String) 1 else 0 }, { _, type ->
        if (type == 1) Ui.text(act, "", 12f, p.muted, Ui.medium, 1).apply {
            setPadding(act.dp(16), act.dp(16), act.dp(16), act.dp(6))
            setBackgroundColor(p.bg)
            layoutParams = RecyclerView.LayoutParams(MATCH, WRAP)
        } else ListRow(act, p)
    }) { v, item ->
        if (item is String) (v as android.widget.TextView).text = item.uppercase(Locale.getDefault())
        else {
            val h = item as HistoryRow
            v as ListRow
            v.icon.setImageDrawable(IconDrawable("globe", p.muted))
            v.title.text = h.title.ifBlank { UrlInput.hostOf(h.url) }
            v.sub.text = UrlInput.hostOf(h.url)
            v.trailing.text = time.format(Date(h.last))
            v.setOnClickListener { act.closeScreens(); act.navigate(h.url) }
            v.setOnLongClickListener { menu(h); true }
        }
    }

    override fun actions(bar: LinearLayout) {
        super.actions(bar)
        action(bar, "trash", "Clear history") { clearSheet() }
    }

    override fun adapter() = ad
    override fun isEmpty() = rows.isEmpty()

    override fun attach(rv: RecyclerView) {
        ItemTouchHelper(object : ItemTouchHelper.SimpleCallback(0, ItemTouchHelper.LEFT or ItemTouchHelper.RIGHT) {
            override fun getSwipeDirs(rv: RecyclerView, h: RecyclerView.ViewHolder): Int =
                if (rows.getOrNull(h.bindingAdapterPosition) is HistoryRow) super.getSwipeDirs(rv, h) else 0
            override fun onMove(rv: RecyclerView, a: RecyclerView.ViewHolder, b: RecyclerView.ViewHolder) = false
            override fun onSwiped(h: RecyclerView.ViewHolder, dir: Int) {
                val item = rows.getOrNull(h.bindingAdapterPosition) as? HistoryRow ?: return
                bg { App.i.db.deleteHistory(item.url); App.i.ui { refresh() } }
            }
        }).attachToRecyclerView(rv)
    }

    override fun load(done: () -> Unit) {
        val q = query
        bg {
            val r = App.i.db.history(q, 600)
            val out = ArrayList<Any>(r.size + 16)
            var lastDay = ""
            for (h in r) {
                val day = dayLabel(h.last)
                if (day != lastDay) { out.add(day); lastDay = day }
                out.add(h)
            }
            App.i.ui { rows = out; ad.items = out; done() }
        }
    }

    private fun dayLabel(ms: Long): String = when {
        DateUtils.isToday(ms) -> "Today"
        DateUtils.isToday(ms + DateUtils.DAY_IN_MILLIS) -> "Yesterday"
        else -> DateUtils.formatDateTime(act, ms, DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_SHOW_YEAR or DateUtils.FORMAT_ABBREV_MONTH)
    }

    private fun menu(h: HistoryRow) {
        Sheet(act).title(h.title.ifBlank { h.url })
            .action("plus", "Open in new tab") { act.closeScreens(); act.openInNewTab(h.url, false) }
            .action("incognito", "Open in private tab") { act.closeScreens(); act.openInNewTab(h.url, true) }
            .action("copy", "Copy link") { copy(h.url) }
            .action("trash", "Delete from history", p.danger) { bg { App.i.db.deleteHistory(h.url); App.i.ui { refresh() } } }
            .show()
    }

    private fun clearSheet() {
        val now = System.currentTimeMillis()
        val midnight = Calendar.getInstance().apply {
            set(Calendar.HOUR_OF_DAY, 0); set(Calendar.MINUTE, 0); set(Calendar.SECOND, 0); set(Calendar.MILLISECOND, 0)
        }.timeInMillis
        val clear = { since: Long -> bg { App.i.db.clearHistory(since); App.i.ui { refresh(); act.toast("History cleared") } } }
        Sheet(act).title("Clear history")
            .action("clock", "Last hour") { clear(now - DateUtils.HOUR_IN_MILLIS) }
            .action("clock", "Today") { clear(midnight) }
            .action("trash", "Everything", p.danger) { clear(0L) }
            .show()
    }
}

class DownloadsScreen(act: MainActivity) : ListScreen(act) {
    override val title = "Downloads"
    override val emptyIcon = "download"
    override val emptyText = "Files you download are listed here and saved in the phone's Downloads folder."
    override val searchable = false

    class Item(val row: DownloadRow, val status: Int, val done: Long, val total: Long)

    private var rows: List<Item> = emptyList()
    private val dm = act.getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager
    private var alive = true
    private val tick = Runnable { if (alive) refresh() }
    private val ad = RowAdapter<Item>(emptyList(), { 0 }, { _, _ -> ListRow(act, p) }) { v, it ->
        v as ListRow
        v.icon.setImageDrawable(IconDrawable(if (it.status == DownloadManager.STATUS_SUCCESSFUL) "file-text" else "download",
            if (it.status == DownloadManager.STATUS_FAILED) p.danger else p.muted))
        v.title.text = it.row.name
        v.sub.text = when (it.status) {
            DownloadManager.STATUS_SUCCESSFUL -> Formatter.formatShortFileSize(act, it.total.coerceAtLeast(0)) + " · " + UrlInput.hostOf(it.row.url)
            DownloadManager.STATUS_FAILED -> "Failed"
            DownloadManager.STATUS_PAUSED -> "Waiting for network"
            DownloadManager.STATUS_RUNNING, DownloadManager.STATUS_PENDING ->
                if (it.total > 0) "${it.done * 100 / it.total} % of ${Formatter.formatShortFileSize(act, it.total)}"
                else Formatter.formatShortFileSize(act, it.done.coerceAtLeast(0))
            else -> "Removed"
        }
        v.setOnClickListener { _ -> open(it) }
        v.setOnLongClickListener { _ -> menu(it); true }
    }

    override fun actions(bar: LinearLayout) {
        action(bar, "trash", "Clear list") {
            Sheets.confirm(act, "Clear the download list?", "The files stay in the Downloads folder.", "Clear") {
                bg { App.i.db.clearDownloads(); App.i.ui { refresh() } }
            }
        }
    }

    override fun adapter() = ad
    override fun isEmpty() = rows.isEmpty()

    override fun load(done: () -> Unit) {
        bg {
            val list = App.i.db.downloads()
            val out = ArrayList<Item>(list.size)
            var active = false
            for (d in list) {
                var status = -1
                var got = 0L
                var total = 0L
                try {
                    dm.query(DownloadManager.Query().setFilterById(d.dm))?.use { c ->
                        if (c.moveToFirst()) {
                            status = c.getInt(c.getColumnIndexOrThrow(DownloadManager.COLUMN_STATUS))
                            got = c.getLong(c.getColumnIndexOrThrow(DownloadManager.COLUMN_BYTES_DOWNLOADED_SO_FAR))
                            total = c.getLong(c.getColumnIndexOrThrow(DownloadManager.COLUMN_TOTAL_SIZE_BYTES))
                        }
                    }
                } catch (e: Exception) { }
                if (status == DownloadManager.STATUS_RUNNING || status == DownloadManager.STATUS_PENDING || status == DownloadManager.STATUS_PAUSED) active = true
                out.add(Item(d, status, got, total))
            }
            App.i.ui {
                rows = out; ad.items = out; done()
                App.i.main.removeCallbacks(tick)
                if (alive && active) App.i.main.postDelayed(tick, 1000)
            }
        }
    }

    override fun onRemoved() {
        alive = false
        App.i.main.removeCallbacks(tick)
    }

    private fun open(it: Item) {
        if (it.status != DownloadManager.STATUS_SUCCESSFUL) return
        try {
            val uri = dm.getUriForDownloadedFile(it.row.dm) ?: throw IllegalStateException()
            val mime = dm.getMimeTypeForDownloadedFile(it.row.dm) ?: it.row.mime
            act.startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(uri, mime).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION))
        } catch (e: Exception) { act.toast("No app on this phone can open that file.") }
    }

    private fun menu(it: Item) {
        val s = Sheet(act).title(it.row.name)
        if (it.status == DownloadManager.STATUS_SUCCESSFUL) s.action("external", "Open") { open(it) }
        val running = it.status == DownloadManager.STATUS_RUNNING || it.status == DownloadManager.STATUS_PENDING || it.status == DownloadManager.STATUS_PAUSED
        if (running) s.action("x", "Cancel download", p.danger) { bg { dm.remove(it.row.dm); App.i.db.removeDownload(it.row.id); App.i.ui { refresh() } } }
        s.action("copy", "Copy download link") { copy(it.row.url) }
        if (!running) s.action("trash", "Remove from list") { bg { App.i.db.removeDownload(it.row.id); App.i.ui { refresh() } } }
        s.show()
    }
}
