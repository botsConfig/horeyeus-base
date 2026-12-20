// Prowseir for Android — tabs. A tab only owns a WebView while it is in use: at most a few stay alive,
// older ones are saved and destroyed, and a tab showing the start page has none at all. by roman a. s. arco
package com.prowseir.browser.core

import android.graphics.Bitmap
import android.os.Bundle
import android.webkit.WebView
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

const val HOME_URL = "prowseir://home"

class PageError(val kind: Kind, val detail: String, val url: String) {
    enum class Kind { OFFLINE, UNREACHABLE, CERT, TOR }
}

class LoginCapture(val origin: String, val username: String, val password: String, val submitted: Boolean, val at: Long)

class Tab(val id: Long, val incognito: Boolean) {
    var url: String = HOME_URL
    var title: String = ""
    var favicon: Bitmap? = null
    var web: WebView? = null
    /** The native start page is shown instead of the WebView. */
    var showHome: Boolean = true
    var loading: Boolean = false
    var progress: Int = 0
    var error: PageError? = null
    var thumb: Bitmap? = null
    var lastActive: Long = 0
    var desktop: Boolean = false
    /** Set when the WebView was dropped to save memory; restored when the tab is shown again. */
    var saved: Bundle? = null
    var pendingUrl: String? = null
    /** True until the first page of a new WebView has painted (the WebView fades in then). */
    var awaitingFirstPaint: Boolean = false
    /** Opened by a link or another app: Back on its first page closes it. */
    var closeOnBack: Boolean = false
    /** Opened by another app: after closing it, Back returns to that app. */
    var external: Boolean = false
    /** A password typed on the page, kept until the page moves on and saving can be offered. */
    var loginCapture: LoginCapture? = null

    // Read on WebView worker threads by the request filter.
    @Volatile var pageHost: String = ""
    @Volatile var blocked: Int = 0
    @Volatile var shieldOff: Boolean = false

    val label: String
        get() = when {
            showHome -> if (incognito) "Private tab" else "New tab"
            title.isNotBlank() -> title
            else -> UrlInput.hostOf(url).ifBlank { url }
        }
}

class ClosedTab(val url: String, val title: String)

class TabManager(private val host: Host) {
    interface Host {
        fun createWebView(tab: Tab): WebView
        fun destroyWebView(tab: Tab)
        fun onCurrentChanged(previous: Tab?, current: Tab)
        fun onTabsChanged()
    }

    val tabs = ArrayList<Tab>()
    val closed = ArrayDeque<ClosedTab>()
    var current: Tab? = null
        private set
    private var nextId = 1L

    fun count(incognito: Boolean): Int = tabs.count { it.incognito == incognito }

    fun newTab(incognito: Boolean, select: Boolean = true, after: Tab? = null): Tab {
        val t = Tab(nextId++, incognito)
        val at = after?.let { tabs.indexOf(it) + 1 } ?: tabs.size
        tabs.add(at.coerceIn(0, tabs.size), t)
        if (select) select(t) else host.onTabsChanged()
        return t
    }

    fun select(tab: Tab) {
        val prev = current
        if (prev === tab) return
        current = tab
        tab.lastActive = System.currentTimeMillis()
        host.onCurrentChanged(prev, tab)
        host.onTabsChanged()
        trim()
    }

    fun close(tab: Tab) {
        val i = tabs.indexOf(tab)
        if (i < 0) return
        if (!tab.incognito && !tab.showHome && UrlInput.isHttp(tab.url)) {
            closed.addFirst(ClosedTab(tab.url, tab.label))
            while (closed.size > 8) closed.removeLast()
        }
        tabs.removeAt(i)
        val wasCurrent = current === tab
        if (wasCurrent) {
            val same = tabs.filter { it.incognito == tab.incognito }
            val next = same.minByOrNull { kotlin.math.abs(tabs.indexOf(it) - i) + if (tabs.indexOf(it) >= i) 0 else 1 }
                ?: tabs.lastOrNull()
            if (next != null) {
                current = null
                select(next)
            } else {
                current = null
                newTab(false)
            }
        }
        dispose(tab)
        host.onTabsChanged()
    }

    fun closeAll(incognito: Boolean) {
        for (t in tabs.filter { it.incognito == incognito }) close(t)
    }

    private fun dispose(tab: Tab) {
        if (tab.web != null) host.destroyWebView(tab)
        tab.web = null
        tab.saved = null
        tab.thumb = null
        tab.favicon = null
    }

    /** The tab's WebView, created (and its saved page restored) on first use. */
    fun webFor(tab: Tab): WebView {
        tab.web?.let { return it }
        val w = host.createWebView(tab)
        tab.web = w
        tab.awaitingFirstPaint = true
        val saved = tab.saved
        val pending = tab.pendingUrl
        tab.saved = null
        tab.pendingUrl = null
        if (saved != null && w.restoreState(saved) != null) return w
        if (pending != null && UrlInput.isHttp(pending)) w.loadUrl(pending)
        return w
    }

    /** Saves the page position/history of a background tab and frees its WebView. */
    fun freeze(tab: Tab) {
        val w = tab.web ?: return
        if (!tab.showHome || w.copyBackForwardList().size > 0) {
            val b = Bundle()
            if (w.saveState(b) != null) tab.saved = b
            tab.pendingUrl = tab.url
        }
        host.destroyWebView(tab)
        tab.web = null
        tab.loading = false
    }

    /** Keeps the WebViews of the `maxLive` most recently used tabs. */
    fun trim(maxLive: Int = MAX_LIVE) {
        val live = tabs.filter { it.web != null && it !== current }.sortedByDescending { it.lastActive }
        val keep = (maxLive - 1).coerceAtLeast(0)
        for (t in live.drop(keep)) freeze(t)
    }

    fun freezeAll(includeCurrent: Boolean) {
        for (t in tabs) if (t.web != null && (includeCurrent || t !== current)) freeze(t)
    }

    fun dropThumbnails() {
        for (t in tabs) if (t !== current) t.thumb = null
    }

    // ── Session (normal tabs only; private tabs are never written anywhere) ───────────────────
    fun saveSession(file: File) {
        val arr = JSONArray()
        for (t in tabs) {
            if (t.incognito) continue
            val o = JSONObject()
            o.put("url", if (t.showHome) HOME_URL else t.url)
            o.put("title", t.title)
            o.put("current", t === current)
            o.put("desktop", t.desktop)
            arr.put(o)
        }
        try {
            val tmp = File(file.parentFile, file.name + ".tmp")
            tmp.writeText(arr.toString())
            tmp.renameTo(file)
        } catch (e: Exception) { /* the session is a convenience; ignore */ }
    }

    fun restoreSession(file: File): Boolean {
        val arr = try { JSONArray(file.readText()) } catch (e: Exception) { return false }
        var cur: Tab? = null
        for (i in 0 until minOf(arr.length(), 200)) {
            val o = arr.optJSONObject(i) ?: continue
            val url = o.optString("url", HOME_URL)
            val t = Tab(nextId++, false)
            t.title = o.optString("title", "")
            t.desktop = o.optBoolean("desktop", false)
            if (UrlInput.isHttp(url)) {
                t.url = url
                t.showHome = false
                t.pendingUrl = url
            }
            tabs.add(t)
            if (o.optBoolean("current", false)) cur = t
        }
        if (tabs.isEmpty()) return false
        select(cur ?: tabs.last())
        return true
    }

    companion object {
        const val MAX_LIVE = 3
    }
}
