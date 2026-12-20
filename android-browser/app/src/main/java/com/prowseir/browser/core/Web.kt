// Prowseir for Android — builds the WebView of a tab and connects its page events to the browser.
// by roman a. s. arco
package com.prowseir.browser.core

import android.annotation.SuppressLint
import android.graphics.Bitmap
import android.net.Uri
import android.net.http.SslError
import android.os.Message
import android.view.ContextThemeWrapper
import android.view.View
import android.webkit.CookieManager
import android.webkit.GeolocationPermissions
import android.webkit.PermissionRequest
import android.webkit.RenderProcessGoneDetail
import android.webkit.SslErrorHandler
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.webkit.WebSettingsCompat
import androidx.webkit.WebViewCompat
import androidx.webkit.WebViewFeature
import com.prowseir.browser.App
import com.prowseir.browser.MainActivity
import com.prowseir.browser.R
import com.prowseir.browser.shield.Shield
import com.prowseir.browser.ui.T
import java.io.ByteArrayInputStream

object Web {
    const val INCOGNITO_PROFILE = "incognito"

    /** Runs before any page script in Tor mode: WebRTC could otherwise send UDP around the proxy. */
    private const val NO_WEBRTC_JS = "(function(){try{var n=['RTCPeerConnection','webkitRTCPeerConnection','RTCDataChannel'," +
        "'RTCSessionDescription','RTCIceCandidate'];for(var i=0;i<n.length;i++){try{Object.defineProperty(window,n[i]," +
        "{value:undefined,configurable:false,writable:false});}catch(e){}}}catch(e){}})();"

    private var defaultUa: String? = null

    fun userAgent(act: MainActivity, desktop: Boolean): String {
        val base = defaultUa ?: WebSettings.getDefaultUserAgent(act).replace("; wv", "").replace("Version/4.0 ", "")
            .also { defaultUa = it }
        if (!desktop) return base
        val close = base.indexOf(')')
        val rest = if (close > 0) base.substring(close + 1) else " AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36"
        return "Mozilla/5.0 (X11; Linux x86_64)" + rest.replace(" Mobile", "")
    }

    fun privateProfileSupported(): Boolean = WebViewFeature.isFeatureSupported(WebViewFeature.MULTI_PROFILE)

    @SuppressLint("SetJavaScriptEnabled")
    fun create(act: MainActivity, tab: Tab): WebView {
        val prefs = App.i.prefs
        val light = T.p.isLight && !tab.incognito
        val w = WebView(ContextThemeWrapper(act, if (light) R.style.Web_Light else R.style.Web_Dark))
        var cookies = CookieManager.getInstance()
        if (tab.incognito && privateProfileSupported()) {
            try {
                WebViewCompat.setProfile(w, INCOGNITO_PROFILE)
                cookies = WebViewCompat.getProfile(w).cookieManager
            } catch (e: RuntimeException) { /* falls back to the shared profile; history is still not kept */ }
        }
        val s = w.settings
        s.javaScriptEnabled = prefs.javascript
        s.domStorageEnabled = true
        s.databaseEnabled = true
        s.setSupportMultipleWindows(true)
        s.javaScriptCanOpenWindowsAutomatically = false
        s.builtInZoomControls = true
        s.displayZoomControls = false
        s.loadWithOverviewMode = true
        s.useWideViewPort = true
        s.mediaPlaybackRequiresUserGesture = true
        s.mixedContentMode = WebSettings.MIXED_CONTENT_COMPATIBILITY_MODE
        s.textZoom = prefs.textZoom
        s.allowFileAccess = false
        s.allowContentAccess = false
        s.setGeolocationEnabled(false)
        s.safeBrowsingEnabled = prefs.safeBrowsing
        s.userAgentString = userAgent(act, tab.desktop)
        if (tab.incognito) s.saveFormData = false
        cookies.setAcceptCookie(true)
        cookies.setAcceptThirdPartyCookies(w, !prefs.blockThirdPartyCookies)
        if (WebViewFeature.isFeatureSupported(WebViewFeature.ALGORITHMIC_DARKENING)) {
            WebSettingsCompat.setAlgorithmicDarkeningAllowed(s, prefs.darkPages && !light)
        }
        if (act.torMode && WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)) {
            try { WebViewCompat.addDocumentStartJavaScript(w, NO_WEBRTC_JS, setOf("*")) } catch (e: RuntimeException) { }
        }
        // Password manager channel. The browser trusts only the sender data WebView itself reports.
        if (WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
            try {
                WebViewCompat.addWebMessageListener(w, LoginScript.BRIDGE, setOf("*")) { view, message, source, mainFrame, _ ->
                    act.onLoginMessage(tab, view, message.data ?: "", source, mainFrame)
                }
            } catch (e: RuntimeException) { }
        }
        // Lets Android reclaim the page's renderer first when this tab is not on screen.
        w.setRendererPriorityPolicy(WebView.RENDERER_PRIORITY_BOUND, true)
        w.webViewClient = PageClient(act, tab)
        w.webChromeClient = ChromeClient(act, tab)
        w.setDownloadListener { url, ua, disposition, mime, length -> act.startDownload(tab, url, ua, disposition, mime, length) }
        w.setFindListener { active, count, done -> if (done) act.onFindResult(tab, active, count) }
        w.setOnScrollChangeListener { _, _, y, _, oldY -> act.onPageScroll(tab, y - oldY) }
        w.setOnLongClickListener { act.onPageLongPress(tab, w.hitTestResult) }
        return w
    }

    /** Starts the sign-in watcher on the page (once per page; the script guards itself). */
    fun watchLogins(view: WebView, url: String) {
        if (UrlInput.isHttp(url) && WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
            view.evaluateJavascript(LoginScript.WATCH, null)
        }
    }

    fun empty(): WebResourceResponse = WebResourceResponse("text/plain", "utf-8", ByteArrayInputStream(ByteArray(0)))
}

private class PageClient(private val act: MainActivity, private val tab: Tab) : WebViewClient() {

    override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
        val uri = request.url
        val scheme = uri.scheme?.lowercase() ?: ""
        if (scheme == "http" || scheme == "https") {
            if (!act.networkAllowed()) {
                act.showTorBlocked(tab, uri.toString())
                return true
            }
            if (request.isForMainFrame && request.method.equals("GET", true)) {
                val url = uri.toString()
                var next = url
                if (scheme == "http" && App.i.prefs.httpsOnly) next = Shield.upgradeToHttps(next) ?: next
                if (App.i.prefs.stripTracking) next = Shield.stripTrackingParams(next)
                if (next != url) {
                    view.loadUrl(next)
                    return true
                }
            }
            return false
        }
        if (scheme == "about" || scheme == "blob" || scheme == "data") return false
        // Anything else (intent:, market:, tel:, mailto: …) leaves the browser only after the user agrees.
        if (request.isForMainFrame && request.hasGesture()) act.askOpenExternal(tab, uri)
        return true
    }

    override fun onPageStarted(view: WebView, url: String, favicon: Bitmap?) {
        act.onLoginNavigated(tab)
        tab.loading = true
        tab.error = null
        tab.blocked = 0
        tab.favicon = null
        if (UrlInput.isHttp(url)) {
            tab.url = url
            tab.pageHost = UrlInput.hostOf(url)
            tab.shieldOff = App.i.prefs.shieldAllow.contains(tab.pageHost)
        }
        act.onTabUpdated(tab)
    }

    override fun onPageCommitVisible(view: WebView, url: String) {
        act.injectExtensions(tab, view, url)
        Web.watchLogins(view, url)
        act.onPagePainted(tab)
    }

    override fun onPageFinished(view: WebView, url: String) {
        tab.loading = false
        val title = view.title ?: ""
        if (title.isNotBlank() && title != url) tab.title = title
        act.injectExtensions(tab, view, url)
        Web.watchLogins(view, url)
        act.onPagePainted(tab)
        act.onPageFinished(tab, url)
        act.onTabUpdated(tab)
    }

    override fun doUpdateVisitedHistory(view: WebView, url: String, isReload: Boolean) {
        if (UrlInput.isHttp(url) && url != tab.url) {
            tab.url = url
            tab.pageHost = UrlInput.hostOf(url)
            if (!isReload) act.onLoginNavigated(tab)
        }
        act.onTabUpdated(tab)
    }

    override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? {
        val uri = request.url
        val scheme = uri.scheme ?: return null
        if (scheme != "http" && scheme != "https") return null
        if (!act.networkAllowed()) return Web.empty()
        if (request.isForMainFrame || tab.shieldOff) return null
        val level = act.shieldLevel
        if (level == Shield.Level.OFF) return null
        val shield = App.i.shield ?: return null
        val host = uri.host ?: return null
        if (shield.blocks(host, tab.pageHost, level)) {
            tab.blocked = tab.blocked + 1
            act.onRequestBlocked(tab)
            return Web.empty()
        }
        return null
    }

    override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) {
        if (!request.isForMainFrame) return
        val kind = when (error.errorCode) {
            ERROR_HOST_LOOKUP, ERROR_CONNECT, ERROR_TIMEOUT, ERROR_IO, ERROR_PROXY_AUTHENTICATION ->
                if (act.isOnline()) PageError.Kind.UNREACHABLE else PageError.Kind.OFFLINE
            ERROR_FAILED_SSL_HANDSHAKE -> PageError.Kind.CERT
            else -> PageError.Kind.UNREACHABLE
        }
        tab.error = PageError(kind, error.description?.toString() ?: "", request.url.toString())
        tab.loading = false
        act.onTabUpdated(tab)
    }

    override fun onReceivedSslError(view: WebView, handler: SslErrorHandler, error: SslError) {
        handler.cancel()
        val url = error.url ?: ""
        if (url == view.url || url == tab.url || tab.loading) {
            val what = when (error.primaryError) {
                SslError.SSL_EXPIRED -> "The site's certificate has expired."
                SslError.SSL_IDMISMATCH -> "The certificate belongs to a different site."
                SslError.SSL_NOTYETVALID -> "The site's certificate is not valid yet."
                SslError.SSL_UNTRUSTED -> "The certificate is not from a trusted authority."
                SslError.SSL_DATE_INVALID -> "The certificate date is wrong. Check the phone's clock."
                else -> "The secure connection could not be verified."
            }
            tab.error = PageError(PageError.Kind.CERT, what, url)
            tab.loading = false
            act.onTabUpdated(tab)
        }
    }

    override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
        act.onRendererGone(tab)
        return true
    }
}

private class ChromeClient(private val act: MainActivity, private val tab: Tab) : WebChromeClient() {
    override fun onProgressChanged(view: WebView, newProgress: Int) {
        tab.progress = newProgress
        act.onProgress(tab)
    }

    override fun onReceivedTitle(view: WebView, title: String?) {
        if (!title.isNullOrBlank() && !title.startsWith("http")) tab.title = title
        act.onTabUpdated(tab)
    }

    override fun onReceivedIcon(view: WebView, icon: Bitmap?) {
        tab.favicon = icon
        act.onTabUpdated(tab)
    }

    override fun onCreateWindow(view: WebView, isDialog: Boolean, isUserGesture: Boolean, resultMsg: Message): Boolean {
        if (!isUserGesture) return false
        val transport = resultMsg.obj as? WebView.WebViewTransport ?: return false
        transport.webView = act.openChildTab(tab)
        resultMsg.sendToTarget()
        return true
    }

    override fun onCloseWindow(window: WebView) = act.closeTab(tab)

    override fun onShowCustomView(view: View, callback: CustomViewCallback) = act.enterFullscreen(view, callback)
    override fun onHideCustomView() = act.exitFullscreen()

    override fun onShowFileChooser(webView: WebView, callback: ValueCallback<Array<Uri>>, params: FileChooserParams): Boolean =
        act.chooseFiles(callback, params)

    override fun onPermissionRequest(request: PermissionRequest) = act.askSitePermission(tab, request)

    override fun onGeolocationPermissionsShowPrompt(origin: String, callback: GeolocationPermissions.Callback) =
        callback.invoke(origin, false, false)

    override fun getDefaultVideoPoster(): Bitmap = Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888)
}
