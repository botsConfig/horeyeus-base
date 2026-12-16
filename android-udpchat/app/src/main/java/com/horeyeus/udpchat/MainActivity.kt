package com.horeyeus.udpchat

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.view.View
import android.view.WindowInsets
import android.webkit.JavascriptInterface
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import org.json.JSONArray
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.net.InetAddress

// Driftline: the goudp:// encrypted chat of HOR EYE US as an Android app. One WebView shows either the
// connect page (assets/connect.html) or a server's chat app inside the same shell the desktop browser uses
// (assets/shell.html, generated from src/go_pages.hpp). The WebView has no network at all; the chat app
// talks only to the horeyeus-udp helper, through HoreyeusAndroid.postMessage and horeyeusUDPFeed.
class MainActivity : Activity() {
    private enum class Mode { CONNECT, APP }

    private lateinit var web: WebView
    private var mode = Mode.CONNECT
    private var appUrl = ""
    private var dialAddress: String? = null
    private var session: HelperSession? = null
    private var sessionId = 0          // lines of an older session are dropped
    private var failed = false

    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WebView.setWebContentsDebuggingEnabled(false)
        web = WebView(this)
        web.setBackgroundColor(Color.parseColor("#0f1218"))
        web.settings.apply {
            javaScriptEnabled = true
            domStorageEnabled = false
            databaseEnabled = false
            allowFileAccess = false
            allowContentAccess = false
            blockNetworkLoads = true
            setSupportMultipleWindows(false)
            javaScriptCanOpenWindowsAutomatically = false
            mediaPlaybackRequiresUserGesture = true
            setGeolocationEnabled(false)
            safeBrowsingEnabled = false  // it would send page addresses to Google
        }
        web.webViewClient = object : WebViewClient() {
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest) = true
            // Only the page itself (loaded inline by this activity) loads; every other request is refused.
            override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? {
                if (request.isForMainFrame && request.url.scheme == "data") return null
                return WebResourceResponse("text/plain", "utf-8", 403, "Forbidden", emptyMap(), ByteArrayInputStream(ByteArray(0)))
            }
        }
        web.addJavascriptInterface(Bridge(), "HoreyeusAndroid")
        web.setOnApplyWindowInsetsListener { v, insets -> applyInsets(v, insets) }
        setContentView(web)
        if (!openFromIntent(intent)) showConnect(null)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        openFromIntent(intent)
    }

    // A goudp:// link opened from another app.
    private fun openFromIntent(intent: Intent?): Boolean {
        val data: Uri = intent?.data ?: return false
        if (intent.action != Intent.ACTION_VIEW) return false
        connect(data.toString())
        return true
    }

    @Suppress("DEPRECATION")
    private fun applyInsets(v: View, insets: WindowInsets): WindowInsets {
        if (Build.VERSION.SDK_INT >= 30) {
            val i = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.ime() or WindowInsets.Type.displayCutout())
            v.setPadding(i.left, i.top, i.right, i.bottom)
        } else {
            v.setPadding(insets.systemWindowInsetLeft, insets.systemWindowInsetTop, insets.systemWindowInsetRight,
                insets.systemWindowInsetBottom)
        }
        return insets
    }

    private fun asset(name: String) = assets.open(name).use { it.readBytes().toString(Charsets.UTF_8) }

    private fun showConnect(error: String?) {
        stopSession()
        mode = Mode.CONNECT
        appUrl = ""
        web.loadDataWithBaseURL("https://connect.invalid/", asset("connect.html"), "text/html", "utf-8", null)
        connectError = error
    }

    private var connectError: String? = null
    private var connectAddress: String? = null

    private fun js(script: String) = web.evaluateJavascript(script, null)

    private fun connectPageLoaded() {
        if (mode != Mode.CONNECT) return
        js("window.setRecent(" + JSONArray(recent()).toString() + ")")
        connectAddress?.let { js("window.setAddress('" + GoUdp.jsEscape(it) + "')") }
        connectError?.let { js("window.showError('" + GoUdp.jsEscape(it) + "')") }
        connectError = null
        connectAddress = null
    }

    // Validates, resolves the host with the system resolver (Go without cgo has none on Android), then
    // opens the chat app. The helper accepts the server only with the key pinned in the address.
    private fun connect(raw: String) {
        val url = raw.trim()
        if (!GoUdp.isValidUrl(url)) {
            connectAddress = url
            showConnect("That is not a goudp://host:port/fingerprint address.")
            return
        }
        val (host, port) = GoUdp.hostPort(url)
        Thread({
            val dial = try {
                val ip = InetAddress.getAllByName(host).firstOrNull()?.hostAddress
                if (ip == null) null else if (ip.contains(':')) "[$ip]:$port" else "$ip:$port"
            } catch (_: Exception) {
                null
            }
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                if (dial == null) {
                    connectAddress = url
                    showConnect("Cannot find $host. Check the address and your connection.")
                } else {
                    openApp(url, dial)
                }
            }
        }, "goudp-resolve").start()
    }

    private fun openApp(url: String, dial: String) {
        stopSession()
        remember(url)
        mode = Mode.APP
        appUrl = url
        dialAddress = dial
        failed = false
        sessionId++
        web.loadDataWithBaseURL(url, asset("shell.html"), "text/html", "utf-8", null)
    }

    private fun startHelper() {
        if (mode != Mode.APP || session != null) return
        val binary = File(applicationInfo.nativeLibraryDir, "libhoreyeusudp.so")
        val state = File(filesDir, "udp").apply { mkdirs() }
        state.setReadable(false, false); state.setReadable(true, true)
        state.setWritable(false, false); state.setWritable(true, true)
        state.setExecutable(false, false); state.setExecutable(true, true)
        val id = sessionId
        session = try {
            HelperSession(binary, appUrl, state, dialAddress,
                onLine = { line -> runOnUiThread { helperLine(id, line) } },
                onExit = { runOnUiThread { helperExit(id) } })
        } catch (e: IOException) {
            feed("ERR", "Cannot start the chat helper: ${e.message}")
            null
        }
    }

    private fun helperLine(id: Int, line: String) {
        if (id != sessionId || mode != Mode.APP) return
        val parsed = GoUdp.filterLine(line) ?: return
        failed = failed || parsed.fatal
        feed(parsed.kind, parsed.value)
    }

    private fun helperExit(id: Int) {
        if (id != sessionId) return
        session = null
        if (mode == Mode.APP && !failed) feed("ERR", "The chat helper stopped.")
    }

    private fun feed(kind: String, value: String) {
        if (mode != Mode.APP) return
        js("window.horeyeusUDPFeed&&window.horeyeusUDPFeed('" + kind + "','" + GoUdp.jsEscape(value) + "')")
    }

    private fun stopSession() {
        sessionId++
        session?.stop()
        session = null
    }

    // Called on the UI thread with one message from the page.
    private fun pageMessage(message: String) {
        when (mode) {
            Mode.CONNECT -> when {
                message == "loaded" -> connectPageLoaded()
                message.startsWith("connect ") -> connect(message.substring(8))
            }
            Mode.APP -> {
                val line = GoUdp.commandFor(message, session?.queued() ?: 0) ?: return
                if (line == "READY") startHelper() else session?.write(line)
            }
        }
    }

    private inner class Bridge {
        @JavascriptInterface
        fun postMessage(message: String?) {
            if (message == null || message.length > 2 * 1024 * 1024) return
            runOnUiThread { if (!isDestroyed) pageMessage(message) }
        }
    }

    private fun recent(): List<String> {
        val raw = getSharedPreferences("servers", MODE_PRIVATE).getString("recent", "") ?: ""
        return raw.split('\n').filter { GoUdp.isValidUrl(it) }
    }

    private fun remember(url: String) {
        val list = (listOf(url) + recent().filter { it != url }).take(8)
        getSharedPreferences("servers", MODE_PRIVATE).edit().putString("recent", list.joinToString("\n")).apply()
    }

    @Deprecated("Back leaves a chat for the server list; on the server list it closes the app.")
    override fun onBackPressed() {
        if (mode == Mode.APP) showConnect(null) else super.onBackPressed()
    }

    override fun onDestroy() {
        stopSession()
        web.destroy()
        super.onDestroy()
    }
}
