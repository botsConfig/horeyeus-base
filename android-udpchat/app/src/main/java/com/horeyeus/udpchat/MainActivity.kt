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
import android.webkit.PermissionRequest
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.webkit.WebViewClient
import org.json.JSONArray
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.InetAddress
import java.net.URL
import java.net.URLEncoder
import org.json.JSONObject

// The chat page's origin; see openApp.
private const val APP_ORIGIN = "https://app.goudp.invalid/"
private const val REQUEST_MEDIA = 41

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
    private var relayAddress: String? = null   // ip:port of the HorEYEuS relay for this chat, null = direct
    private var dmName = ""                    // "#dm=" chat to open once signed in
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
        web.webChromeClient = object : WebChromeClient() {
            override fun onPermissionRequest(request: PermissionRequest) = runOnUiThread { askMedia(request) }
            override fun onPermissionRequestCanceled(request: PermissionRequest) {
                if (pendingMedia === request) pendingMedia = null
            }
        }
        web.addJavascriptInterface(Bridge(), "HoreyeusAndroid")
        web.setOnApplyWindowInsetsListener { v, insets -> applyInsets(v, insets) }
        setContentView(web)
        if (!openFromIntent(intent)) showConnect(null)
        updater.checkInBackground()
    }

    private val updater by lazy { Updater(this) }

    override fun onResume() {
        super.onResume()
        updater.onResume()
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

    private fun resolve(host: String, port: Int): String? = try {
        val ip = InetAddress.getAllByName(host.removePrefix("[").removeSuffix("]")).firstOrNull()?.hostAddress
        if (ip == null) null else if (ip.contains(':')) "[$ip]:$port" else "$ip:$port"
    } catch (_: Exception) {
        null
    }

    private fun httpGet(url: String): Pair<Int, String>? = try {
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 6000
        c.readTimeout = 6000
        c.setRequestProperty("Accept", "application/json")
        val code = c.responseCode
        val body = (if (code in 200..299) c.inputStream else c.errorStream)?.use { it.readBytes().toString(Charsets.UTF_8) } ?: ""
        code to body.take(64 * 1024)
    } catch (_: Exception) {
        null
    }

    // The relay horeyeus.com publishes, resolved to ip:port; cached for 6 hours. Every chat goes through
    // it, so chat servers never see this phone's IP. Null while none is published (then: direct).
    private fun relay(): String? {
        val prefs = getSharedPreferences("relay", MODE_PRIVATE)
        var addr = prefs.getString("addr", "") ?: ""
        if (System.currentTimeMillis() - prefs.getLong("fetched", 0) > 6 * 3600_000L) {
            val r = httpGet("https://horeyeus.com/api/driftline?action=relay")
            if (r != null && r.first == 200) {
                addr = try { JSONObject(r.second).optString("relay", "").takeIf { it != "null" } ?: "" } catch (_: Exception) { "" }
                prefs.edit().putString("addr", addr).putLong("fetched", System.currentTimeMillis()).apply()
            }
        }
        val colon = addr.lastIndexOf(':')
        if (colon <= 0) return null
        val port = addr.substring(colon + 1).toIntOrNull() ?: return null
        return resolve(addr.substring(0, colon), port)
    }

    // Validates, resolves the host with the system resolver (Go without cgo has none on Android), looks
    // up the relay, then opens the chat app. The helper accepts the server only with the key pinned in
    // the address.
    private fun connect(raw: String) {
        val url = raw.trim()
        if (!GoUdp.isValidUrl(url)) {
            connectAddress = url
            showConnect("That is not a goudp://host:port/fingerprint address.")
            return
        }
        val (host, port) = GoUdp.hostPort(url)
        Thread({
            val dial = resolve(host, port)
            val relay = if (dial != null) relay() else null
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                if (dial == null) {
                    connectAddress = url
                    showConnect("Cannot find $host. Check the address and your connection.")
                } else {
                    openApp(GoUdp.base(url), dial, relay, GoUdp.dm(url))
                }
            }
        }, "goudp-resolve").start()
    }

    // "Find someone": a public Driftline profile by HorEYEuS account name.
    private fun find(name: String) {
        val n = name.trim().removePrefix("@")
        if (!Regex("^[A-Za-z0-9_.-]{1,40}$").matches(n)) {
            js("window.showFound(null,'Type an account name.')")
            return
        }
        Thread({
            val r = httpGet("https://horeyeus.com/api/driftline?action=find&name=" + URLEncoder.encode(n, "UTF-8"))
            val profile = if (r != null && r.first == 200) try { JSONObject(r.second).toString() } catch (_: Exception) { null } else null
            val msg = when {
                r == null -> "Could not reach horeyeus.com."
                profile == null -> "No public Driftline profile for “$n”."
                else -> ""
            }
            runOnUiThread {
                if (mode == Mode.CONNECT && !isDestroyed) js("window.showFound(" + (profile ?: "null") + ",'" + GoUdp.jsEscape(msg) + "')")
            }
        }, "driftline-find").start()
    }

    // Calls: the server ships the chat page, so every microphone/camera use is confirmed by the user.
    private var pendingMedia: PermissionRequest? = null

    private fun askMedia(request: PermissionRequest) {
        val wanted = request.resources.filter {
            it == PermissionRequest.RESOURCE_AUDIO_CAPTURE || it == PermissionRequest.RESOURCE_VIDEO_CAPTURE
        }
        if (mode != Mode.APP || wanted.isEmpty() || request.origin.toString().trimEnd('/') != APP_ORIGIN.trimEnd('/')) {
            request.deny(); return
        }
        val video = PermissionRequest.RESOURCE_VIDEO_CAPTURE in wanted
        val audio = PermissionRequest.RESOURCE_AUDIO_CAPTURE in wanted
        val what = if (audio && video) "your microphone and camera" else if (video) "your camera" else "your microphone"
        val host = GoUdp.hostPort(appUrl).let { "${it.first}:${it.second}" }
        android.app.AlertDialog.Builder(this)
            .setTitle("Allow for this call?")
            .setMessage("The Driftline chat at $host wants to use $what for a call.\n\nAllow only if you just started or answered a call.")
            .setPositiveButton("Allow") { _, _ ->
                val perms = buildList {
                    if (audio) add(android.Manifest.permission.RECORD_AUDIO)
                    if (video) add(android.Manifest.permission.CAMERA)
                }.filter { checkSelfPermission(it) != android.content.pm.PackageManager.PERMISSION_GRANTED }
                if (perms.isEmpty()) request.grant(wanted.toTypedArray())
                else { pendingMedia = request; requestPermissions(perms.toTypedArray(), REQUEST_MEDIA) }
            }
            .setNegativeButton("Block") { _, _ -> request.deny() }
            .setOnCancelListener { request.deny() }
            .show()
    }

    override fun onRequestPermissionsResult(code: Int, permissions: Array<String>, results: IntArray) {
        super.onRequestPermissionsResult(code, permissions, results)
        val request = pendingMedia ?: return
        if (code != REQUEST_MEDIA) return
        pendingMedia = null
        val granted = permissions.zip(results.toList()).filter { it.second == android.content.pm.PackageManager.PERMISSION_GRANTED }.map { it.first }
        val ok = request.resources.filter {
            (it == PermissionRequest.RESOURCE_AUDIO_CAPTURE && android.Manifest.permission.RECORD_AUDIO in granted) ||
                (it == PermissionRequest.RESOURCE_VIDEO_CAPTURE && android.Manifest.permission.CAMERA in granted) ||
                (it == PermissionRequest.RESOURCE_AUDIO_CAPTURE && checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == android.content.pm.PackageManager.PERMISSION_GRANTED) ||
                (it == PermissionRequest.RESOURCE_VIDEO_CAPTURE && checkSelfPermission(android.Manifest.permission.CAMERA) == android.content.pm.PackageManager.PERMISSION_GRANTED)
        }
        if (ok.isEmpty()) request.deny() else request.grant(ok.toTypedArray())
    }

    // No server: start the mesh node (a foreground service) and open the chat app on it.
    private fun startMesh(name: String) {
        getSharedPreferences("mesh", MODE_PRIVATE).edit().putString("name", name.take(40)).apply()
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(android.Manifest.permission.POST_NOTIFICATIONS), 42)
        }
        MeshService.url?.let { openApp(it, "", null, "", remember = false); return }
        MeshService.listener = { url ->
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                if (url != null && mode == Mode.CONNECT) openApp(url, "", null, "", remember = false)
                else if (url == null && mode == Mode.CONNECT) js("window.showError&&window.showError('The mesh node stopped.')")
            }
        }
        startForegroundService(Intent(this, MeshService::class.java).putExtra(MeshService.EXTRA_NAME, name.take(40)))
    }

    private fun openApp(url: String, dial: String, relay: String?, dm: String, remember: Boolean = true) {
        stopSession()
        if (remember) remember(url)
        mode = Mode.APP
        appUrl = url
        dialAddress = dial
        relayAddress = relay
        dmName = dm
        failed = false
        sessionId++
        // An https:// origin makes the page a secure context (calls need getUserMedia). It never loads:
        // .invalid does not resolve, network loads are blocked and every request is refused above.
        web.loadDataWithBaseURL(APP_ORIGIN, asset("shell.html"), "text/html", "utf-8", null)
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
            HelperSession(binary, appUrl, state, dialAddress, relayAddress,
                onLine = { line -> runOnUiThread { helperLine(id, line) } },
                onExit = { runOnUiThread { helperExit(id) } })
        } catch (e: IOException) {
            feed("ERR", "Cannot start the chat helper: ${e.message}")
            null
        }
        if (session != null && dmName.isNotEmpty()) feed("OPEN", dmName)  // before the helper's first line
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
                message.startsWith("find ") -> find(message.substring(5))
                message.startsWith("mesh ") -> startMesh(message.substring(5))
                message == "hosted" -> try {
                    startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://horeyeus.com/#dl-hub")))
                } catch (_: Exception) {
                }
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
