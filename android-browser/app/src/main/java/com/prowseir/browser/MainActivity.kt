// Prowseir for Android — the one activity: tabs, toolbar, start page, sheets and screens, and the glue
// to the shield, extensions, Tor, updates and sync. by roman a. s. arco
package com.prowseir.browser

import android.Manifest
import android.app.Activity
import android.app.DownloadManager
import android.app.KeyguardManager
import android.app.SearchManager
import android.app.role.RoleManager
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.drawable.ColorDrawable
import android.hardware.biometrics.BiometricManager
import android.hardware.biometrics.BiometricPrompt
import android.net.ConnectivityManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.CancellationSignal
import android.os.Environment
import android.os.Handler
import android.os.Looper
import android.os.Message
import android.os.PersistableBundle
import android.os.SystemClock
import android.provider.Settings
import android.text.format.Formatter
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.InputMethodManager
import android.webkit.CookieManager
import android.webkit.PermissionRequest
import android.webkit.URLUtil
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebStorage
import android.webkit.WebView
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.dynamicanimation.animation.DynamicAnimation
import androidx.webkit.ProfileStore
import androidx.webkit.WebSettingsCompat
import androidx.webkit.WebViewFeature
import com.prowseir.browser.account.SyncManager
import com.prowseir.browser.core.ClosedTab
import com.prowseir.browser.core.LoginCapture
import com.prowseir.browser.core.LoginScript
import com.prowseir.browser.core.Net
import com.prowseir.browser.core.PageError
import com.prowseir.browser.core.SearchEngine
import com.prowseir.browser.core.Tab
import com.prowseir.browser.core.TabManager
import com.prowseir.browser.core.UrlInput
import com.prowseir.browser.core.Web
import com.prowseir.browser.data.Kind
import com.prowseir.browser.data.Login
import com.prowseir.browser.data.LoginBook
import com.prowseir.browser.data.Prefs
import com.prowseir.browser.data.Suggest
import com.prowseir.browser.data.SuggestEntry
import com.prowseir.browser.ext.PextCodec
import com.prowseir.browser.shield.Shield
import com.prowseir.browser.tor.TorController
import com.prowseir.browser.ui.Btn
import com.prowseir.browser.ui.BrowserBar
import com.prowseir.browser.ui.ErrorView
import com.prowseir.browser.ui.FindBar
import com.prowseir.browser.ui.HomeView
import com.prowseir.browser.ui.MATCH
import com.prowseir.browser.ui.Menus
import com.prowseir.browser.ui.Motion
import com.prowseir.browser.ui.Onboarding
import com.prowseir.browser.ui.Palette
import com.prowseir.browser.ui.PasswordsScreen
import com.prowseir.browser.ui.Screen
import com.prowseir.browser.ui.Sheet
import com.prowseir.browser.ui.Sheets
import com.prowseir.browser.ui.SuggestPanel
import com.prowseir.browser.ui.T
import com.prowseir.browser.ui.TabSwitcher
import com.prowseir.browser.ui.Themes
import com.prowseir.browser.ui.TorScreen
import com.prowseir.browser.ui.Ui
import com.prowseir.browser.ui.WRAP
import com.prowseir.browser.ui.dp
import com.prowseir.browser.ui.dpf
import com.prowseir.browser.ui.frame
import com.prowseir.browser.ui.lin
import com.prowseir.browser.update.UpdateManifest
import com.prowseir.browser.update.Updater
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.atomic.AtomicLong
import org.json.JSONObject

class MainActivity : Activity(), TabManager.Host, Updater.Listener {
    val prefs: Prefs get() = App.i.prefs
    lateinit var tabs: TabManager
        private set
    val sync: SyncManager by lazy { SyncManager(App.i) }

    /** Whole-browser Tor mode. Off again at every start, like the desktop privacy toggles. */
    @Volatile var torMode: Boolean = false
        private set
    @Volatile var shieldLevel: Shield.Level = Shield.Level.STANDARD
        private set

    // Views
    private lateinit var root: FrameLayout
    private lateinit var stage: FrameLayout
    private lateinit var content: FrameLayout
    private lateinit var webHost: FrameLayout
    private lateinit var barHolder: FrameLayout
    private lateinit var bar: BrowserBar
    private lateinit var suggest: SuggestPanel
    private lateinit var editScrim: View
    private lateinit var screenHost: FrameLayout
    lateinit var overlay: FrameLayout
        private set
    val sheets = ArrayList<Sheet>()
    private val screens = ArrayList<Pair<Screen, View>>()
    private var homeView: HomeView? = null
    private var errorView: View? = null
    private var findBar: FindBar? = null
    private var switcher: TabSwitcher? = null
    private var onboarding: Onboarding? = null
    private var toastView: TextView? = null
    private var updateCard: LinearLayout? = null
    private var updateText: TextView? = null
    private var fullscreenView: View? = null
    private var fullscreenCallback: WebChromeClient.CustomViewCallback? = null
    private var uiReady = false
    private var shownHome = false
    private var shownError: PageError? = null

    // Toolbar hide/show
    private var barOffset = 0f
    private var ignoreScrollUntil = 0L
    private val snapBar = Runnable { settleBar() }

    // Misc state
    private var suggestSeq = 0
    private var updater: Updater? = null
    private var pendingUpdate: UpdateManifest? = null
    private var fileCallback: ValueCallback<Array<Uri>>? = null
    private var pendingPermission: PermissionRequest? = null
    private var unlockedAt = 0L
    private var pendingUnlock: (() -> Unit)? = null
    private var loginNavTab: Tab? = null
    private var loginNavAt = 0L
    private var defaultSeen = false
    private val blockedPending = AtomicLong(0)
    private var blockedFlushPosted = false
    private val saveSession = Runnable { tabs.saveSession(sessionFile()) }
    private val hideToast = Runnable { toastView?.let { v -> Motion.fadeOut(v, Motion.FADE) { root.removeView(v) }; toastView = null } }

    private fun sessionFile() = File(filesDir, "session.json")
    private val barH: Int get() = dp(56)
    private fun io(work: () -> Unit) = App.i.io.execute(work)

    // ─────────────────────────────────────────────────────────── lifecycle ──
    override fun onCreate(savedInstanceState: Bundle?) {
        setTheme(R.style.Theme_Prowseir)
        super.onCreate(savedInstanceState)
        T.p = Themes.byKey(prefs.theme)
        Net.theme = T.p.key
        Net.torMode = false
        Motion.refresh(this, prefs.reducedMotion)
        shieldLevel = levelOf(prefs.shieldLevel)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.setBackgroundDrawable(ColorDrawable(T.p.bg))

        root = FrameLayout(this)
        stage = FrameLayout(this)
        webHost = FrameLayout(this)
        screenHost = FrameLayout(this)
        overlay = FrameLayout(this)
        root.addView(stage, frame(MATCH, MATCH))
        root.addView(screenHost, frame(MATCH, MATCH))
        root.addView(overlay, frame(MATCH, MATCH))
        setContentView(root)
        ViewCompat.setOnApplyWindowInsetsListener(root) { v, insets ->
            if (fullscreenView != null) v.setPadding(0, 0, 0, 0)
            else {
                val sys = insets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
                val ime = insets.getInsets(WindowInsetsCompat.Type.ime())
                v.setPadding(sys.left, sys.top, sys.right, maxOf(sys.bottom, ime.bottom))
            }
            WindowInsetsCompat.CONSUMED
        }

        tabs = TabManager(this)
        if (prefs.clearOnExit) {
            clearBrowsingData()
            sessionFile().delete()
        }
        if (!tabs.restoreSession(sessionFile())) tabs.newTab(false)
        uiReady = true
        buildStage(enter = true)
        applySystemBars()
        handleIntent(intent)
        if (!prefs.onboarded) showOnboarding()

        // After the first frame, when the UI is idle: extensions list, update check, WebView warm-up.
        Looper.myQueue().addIdleHandler {
            io { try { App.i.exts.all() } catch (e: Exception) { } }
            App.i.main.postDelayed({
                if (!isFinishing && !isDestroyed) {
                    try { Web.userAgent(this, false) } catch (e: Exception) { }
                    if (prefs.autoUpdateCheck) checkForUpdate(false)
                }
            }, 1200)
            false
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleIntent(intent)
    }

    private fun handleIntent(intent: Intent?) {
        intent ?: return
        val target: String? = when (intent.action) {
            Intent.ACTION_VIEW -> intent.dataString
            Intent.ACTION_WEB_SEARCH -> intent.getStringExtra(SearchManager.QUERY)
            Intent.ACTION_SEND -> intent.getStringExtra(Intent.EXTRA_TEXT)
            else -> null
        }
        if (target.isNullOrBlank()) return
        if (intent.action == Intent.ACTION_VIEW && !UrlInput.isHttp(target)) return
        closeScreens()
        switcher?.let { closeTabSwitcher(null) }
        val cur = tabs.current
        val tab = if (cur != null && cur.showHome && !cur.incognito) cur else tabs.newTab(false).also { it.closeOnBack = true; it.external = true }
        navigate(target, tab)
        intent.action = Intent.ACTION_MAIN
    }

    override fun onResume() {
        super.onResume()
        Motion.refresh(this, prefs.reducedMotion)
        tabs.current?.web?.let { it.onResume(); it.resumeTimers() }
        updater?.onResume()
        // A browser stays open for days: look for an update whenever it comes back (the updater itself
        // asks the server at most every six hours).
        if (uiReady && prefs.autoUpdateCheck && updater != null) checkForUpdate(false)
        sync.onForeground()
        // Coming back from the phone's default-apps page: the "set as default" card may no longer apply.
        val before = defaultSeen
        if (uiReady && isDefaultBrowser() != before) screens.lastOrNull()?.first?.reload()
    }

    override fun onPause() {
        tabs.current?.web?.let { it.onPause(); it.pauseTimers() }
        App.i.main.removeCallbacks(saveSession)
        tabs.saveSession(sessionFile())
        flushBlocked()
        sync.onBackground()
        super.onPause()
    }

    override fun onStop() {
        super.onStop()
        // Saved passwords are locked again as soon as Prowseir leaves the screen.
        unlockedAt = 0
        if (isChangingConfigurations || screens.none { it.first.secure }) return
        for (s in sheets.toList()) s.dismiss()
        val it = screens.iterator()
        while (it.hasNext()) {
            val (screen, v) = it.next()
            if (screen.secure) { screen.onRemoved(); screenHost.removeView(v); it.remove() }
        }
        applySystemBars()
    }

    override fun onDestroy() {
        App.i.main.removeCallbacks(snapBar)
        App.i.main.removeCallbacks(hideToast)
        updater?.dispose()
        if (torMode) { App.i.tor.listener = null; App.i.tor.stop(); Net.torMode = false }
        for (t in tabs.tabs) if (t.web != null) { destroyWebView(t); t.web = null }
        super.onDestroy()
    }

    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (!uiReady) return
        tabs.dropThumbnails()
        if (level >= TRIM_MEMORY_RUNNING_LOW && level != TRIM_MEMORY_UI_HIDDEN) tabs.trim(1)
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        showBar()
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        when {
            fullscreenView != null -> exitFullscreen()
            sheets.isNotEmpty() -> sheets.last().dismiss()
            onboarding != null -> finishOnboarding()
            screens.isNotEmpty() -> popScreen()
            switcher != null -> closeTabSwitcher(null)
            bar.isEditing -> bar.stopEditing()
            findBar != null -> closeFind()
            canGoBack() -> goBack()
            else -> {
                val tab = tabs.current
                if (tab != null && tab.closeOnBack && tabs.tabs.size > 1) {
                    val leave = tab.external
                    closeTab(tab)
                    if (leave) moveTaskToBack(true)
                } else moveTaskToBack(true)
            }
        }
    }

    // ───────────────────────────────────────────────────────────── chrome ──
    private fun chromePalette(): Palette = if (tabs.current?.incognito == true) T.p.incognito() else T.p

    /** Builds the toolbar, suggestion panel and page area for the current palette and toolbar position. */
    private fun buildStage(enter: Boolean) {
        val cp = chromePalette()
        val top = prefs.toolbarTop
        stage.removeAllViews()
        (webHost.parent as? ViewGroup)?.removeView(webHost)
        root.setBackgroundColor(cp.bar)
        content = FrameLayout(this)
        content.setBackgroundColor(cp.bg)
        content.addView(webHost, frame(MATCH, MATCH))
        stage.addView(content, frame(MATCH, MATCH))
        editScrim = View(this)
        editScrim.setBackgroundColor(Palette.alpha(0xFF000000.toInt(), if (cp.isLight) 0.32f else 0.40f))
        editScrim.visibility = View.GONE
        editScrim.setOnClickListener { bar.stopEditing() }
        stage.addView(editScrim, frame(MATCH, MATCH))
        suggest = SuggestPanel(this, cp, top)
        stage.addView(suggest, frame(MATCH, WRAP, if (top) Gravity.TOP else Gravity.BOTTOM, t = if (top) barH else 0, b = if (top) 0 else barH))
        barHolder = FrameLayout(this)
        bar = BrowserBar(this, cp, top, tabs.current?.incognito == true)
        barHolder.addView(bar, frame(MATCH, MATCH))
        stage.addView(barHolder, frame(MATCH, barH, if (top) Gravity.TOP else Gravity.BOTTOM))
        homeView = null
        errorView = null
        findBar = null
        updateCard = null
        barOffset = 0f
        setContentInset(true, compensate = false)
        renderContent(enter)
        refreshBar()
        pendingUpdate?.let { showUpdateCard(it) }
    }

    /** Rebuilds everything that carries colours. With `crossfade`, the old look fades out above the new one. */
    fun rebuildChrome(crossfade: Boolean) {
        val snap = if (crossfade && !Motion.reduced) snapshot() else null
        window.setBackgroundDrawable(ColorDrawable(T.p.bg))
        buildStage(enter = false)
        for (i in screens.indices) {
            val (screen, old) = screens[i]
            val v = screen.create()
            val at = screenHost.indexOfChild(old)
            screenHost.removeView(old)
            screenHost.addView(v, at.coerceAtLeast(0), frame(MATCH, MATCH))
            screens[i] = screen to v
        }
        switcher?.let { old ->
            val at = root.indexOfChild(old)
            root.removeView(old)
            val s = TabSwitcher(this, T.p, tabs.current?.incognito == true)
            switcher = s
            root.addView(s, at, frame(MATCH, MATCH))
        }
        onboarding?.retheme()
        applySystemBars()
        if (snap != null) {
            val img = ImageView(this)
            img.setImageBitmap(snap)
            img.scaleType = ImageView.ScaleType.FIT_XY
            val decor = window.decorView as ViewGroup
            decor.addView(img, ViewGroup.LayoutParams(MATCH, MATCH))
            img.animate().alpha(0f).setDuration(Motion.THEME).withLayer().withEndAction {
                decor.removeView(img)
                snap.recycle()
            }.start()
        }
    }

    private fun snapshot(): Bitmap? = try {
        val decor = window.decorView
        if (decor.width <= 0 || decor.height <= 0) null
        else Bitmap.createBitmap(decor.width, decor.height, Bitmap.Config.RGB_565).also { decor.draw(Canvas(it)) }
    } catch (e: Throwable) { null }

    private fun applySystemBars() {
        val light = (if (screens.isNotEmpty() || switcher != null || onboarding != null) T.p else chromePalette()).isLight
        val c = WindowInsetsControllerCompat(window, root)
        c.isAppearanceLightStatusBars = light
        c.isAppearanceLightNavigationBars = light
        if (tabs.current?.incognito == true || screens.any { it.first.secure }) window.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
        else window.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
    }

    fun applyTheme(key: String) {
        prefs.theme = key
        T.p = Themes.byKey(key)
        Net.theme = key
        rebuildChrome(true)
    }

    private fun refreshBar() {
        if (!uiReady) return
        val tab = tabs.current ?: return
        bar.show(tab, tabs.count(tab.incognito), torMode)
        bar.setProgress(tab.progress, tab.loading && !tab.showHome)
    }

    // ───────────────────────────────────────────────────────── page area ──
    private fun renderContent(enter: Boolean) {
        val tab = tabs.current ?: return
        val cp = chromePalette()
        homeView?.let { content.removeView(it) }
        homeView = null
        errorView?.let { content.removeView(it) }
        errorView = null
        val waitingForTor = !tab.showHome && !networkAllowed()
        val err = if (waitingForTor) PageError(PageError.Kind.TOR, "", tab.pendingUrl ?: tab.url) else tab.error
        if (tab.showHome) {
            detachWebs()
            val h = HomeView(this, cp, tab)
            homeView = h
            content.addView(h, frame(MATCH, MATCH))
            if (enter) h.playEnter()
        } else {
            if (waitingForTor) detachWebs() else attachWeb(tabs.webFor(tab), tab)
            if (err != null) {
                val v = ErrorView.build(this, cp, err)
                errorView = v
                content.addView(v, frame(MATCH, MATCH))
            }
        }
        shownHome = tab.showHome
        shownError = err
    }

    private fun detachWebs() {
        for (i in 0 until webHost.childCount) (webHost.getChildAt(i) as? WebView)?.onPause()
        webHost.removeAllViews()
    }

    private fun attachWeb(w: WebView, tab: Tab) {
        if (w.parent !== webHost) {
            detachWebs()
            (w.parent as? ViewGroup)?.removeView(w)
            webHost.addView(w, frame(MATCH, MATCH))
        }
        w.onResume()
        w.animate().cancel()
        w.translationX = 0f
        if (tab.awaitingFirstPaint) {
            // Stays invisible until the page has painted, so a dark theme never flashes white.
            w.alpha = 0f
            App.i.main.postDelayed({ if (tab.web === w) onPagePainted(tab) }, 3000)
        } else w.alpha = 1f
    }

    fun onPagePainted(tab: Tab) {
        if (!tab.awaitingFirstPaint) return
        tab.awaitingFirstPaint = false
        val w = tab.web ?: return
        if (Motion.reduced) { w.alpha = 1f; return }
        w.translationY = dpf(8f)
        w.animate().alpha(1f).translationY(0f).setDuration(Motion.PAGE).setInterpolator(Motion.emphasized).withLayer().start()
    }

    // TabManager.Host
    override fun createWebView(tab: Tab): WebView = Web.create(this, tab)

    override fun destroyWebView(tab: Tab) {
        val w = tab.web ?: return
        (w.parent as? ViewGroup)?.removeView(w)
        w.stopLoading()
        w.webChromeClient = null
        w.destroy()
    }

    override fun onCurrentChanged(previous: Tab?, current: Tab) {
        if (!uiReady) return
        closeFindQuietly()
        if (bar.isEditing) bar.stopEditing()
        if (previous == null || previous.incognito != current.incognito) buildStage(enter = current.showHome)
        else {
            showBar()
            renderContent(current.showHome)
            refreshBar()
        }
        applySystemBars()
        if (previous != null && previous.incognito && tabs.count(true) == 0) dropPrivateData()
    }

    override fun onTabsChanged() {
        if (!uiReady) return
        refreshBar()
        App.i.main.removeCallbacks(saveSession)
        App.i.main.postDelayed(saveSession, 2000)
    }

    /** Cookies, storage and cache of private tabs go when the last one is closed. */
    private fun dropPrivateData() {
        if (!Web.privateProfileSupported()) return
        App.i.main.postDelayed({
            if (tabs.count(true) == 0) try { ProfileStore.getInstance().deleteProfile(Web.INCOGNITO_PROFILE) } catch (e: RuntimeException) { }
        }, 600)
    }

    private fun captureThumb(tab: Tab) {
        if (!uiReady || content.width <= 0 || content.height <= 0) return
        try {
            val w = content.width / 3
            val h = minOf(content.height / 3, (w * 1.4f).toInt())
            val b = Bitmap.createBitmap(w, h, Bitmap.Config.RGB_565)
            val c = Canvas(b)
            c.scale(1f / 3f, 1f / 3f)
            content.draw(c)
            tab.thumb = b
        } catch (e: Throwable) { tab.thumb = null }
    }

    // ────────────────────────────────────────────────────── page events ──
    fun onTabUpdated(tab: Tab) {
        if (!uiReady || tab !== tabs.current) return
        refreshBar()
        if (tab.showHome != shownHome || tab.error !== shownError && !(tab.error == null && shownError?.kind == PageError.Kind.TOR)) renderContent(false)
        App.i.main.removeCallbacks(saveSession)
        App.i.main.postDelayed(saveSession, 2000)
    }

    fun onProgress(tab: Tab) {
        if (uiReady && tab === tabs.current) bar.setProgress(tab.progress, tab.progress < 100 && !tab.showHome)
    }

    fun onPageFinished(tab: Tab, url: String) {
        if (tab.incognito || tab.error != null || !UrlInput.isHttp(url)) return
        val title = tab.title
        io { try { App.i.db.addVisit(url, title) } catch (e: Exception) { } }
    }

    fun injectExtensions(tab: Tab, view: WebView, url: String) {
        if (!UrlInput.isHttp(url)) return
        val list = try { App.i.exts.forUrl(url) } catch (e: Exception) { return }
        for (e in list) view.evaluateJavascript(App.i.exts.injectionJs(e), null)
    }

    /** Called on WebView worker threads. */
    fun onRequestBlocked(tab: Tab) {
        blockedPending.incrementAndGet()
        if (!blockedFlushPosted) {
            blockedFlushPosted = true
            App.i.main.postDelayed({
                blockedFlushPosted = false
                if (uiReady && tab === tabs.current) refreshBar()
            }, 500)
        }
    }

    private fun flushBlocked() {
        val n = blockedPending.getAndSet(0)
        if (n > 0) prefs.blockedTotal = prefs.blockedTotal + n
    }

    fun blockedTotal(): Long = prefs.blockedTotal + blockedPending.get()

    fun onRendererGone(tab: Tab) {
        val w = tab.web ?: return
        (w.parent as? ViewGroup)?.removeView(w)
        try { w.destroy() } catch (e: Exception) { }
        tab.web = null
        tab.loading = false
        tab.pendingUrl = tab.url
        if (tab === tabs.current) {
            tab.error = PageError(PageError.Kind.UNREACHABLE, "The page used too much memory and was closed.", tab.url)
            renderContent(false)
            refreshBar()
        }
    }

    fun isOnline(): Boolean = try {
        (getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager).activeNetwork != null
    } catch (e: Exception) { true }

    // ──────────────────────────────────────────────────────── navigation ──
    fun currentTab(): Tab? = tabs.current
    fun tabList(): List<Tab> = tabs.tabs
    fun tabCount(incognito: Boolean): Int = tabs.count(incognito)
    fun recentlyClosed(): List<ClosedTab> = tabs.closed.toList()

    fun navigate(input: String, tab: Tab? = tabs.current) {
        tab ?: return
        if (bar.isEditing) bar.stopEditing()
        hideKeyboard()
        var url = UrlInput.toUrl(input.trim(), SearchEngine.fromKey(prefs.engine))
        if (!UrlInput.isHttp(url)) {
            if (!tab.showHome) { tab.showHome = true; if (tab === tabs.current) { renderContent(true); refreshBar() } }
            return
        }
        if (prefs.httpsOnly) url = Shield.upgradeToHttps(url) ?: url
        if (prefs.stripTracking) url = Shield.stripTrackingParams(url)
        tab.showHome = false
        tab.error = null
        tab.url = url
        tab.title = ""
        tab.pageHost = UrlInput.hostOf(url)
        if (!networkAllowed()) {
            showTorBlocked(tab, url)
            return
        }
        tab.loading = true
        tab.progress = 5
        tab.saved = null
        tab.pendingUrl = null
        tabs.webFor(tab).loadUrl(url)
        if (tab === tabs.current) { showBar(); renderContent(false); refreshBar() }
    }

    fun showTorBlocked(tab: Tab, url: String) {
        tab.showHome = false
        tab.pendingUrl = url
        tab.url = url
        tab.loading = false
        if (tab === tabs.current) { renderContent(false); refreshBar() }
    }

    fun retryCurrent() {
        val tab = tabs.current ?: return
        val url = tab.error?.url ?: tab.pendingUrl ?: tab.url
        tab.error = null
        if (!networkAllowed()) { toast("Tor is not connected yet."); return }
        val w = tab.web
        if (w != null && w.url != null && tab.pendingUrl == null) { w.reload(); renderContent(false) } else navigate(url, tab)
    }

    fun canGoBack(): Boolean {
        val tab = tabs.current ?: return false
        if (tab.showHome) return false
        return true.takeIf { tab.web?.canGoBack() == true } ?: !tab.closeOnBack
    }

    fun canGoForward(): Boolean {
        val tab = tabs.current ?: return false
        val w = tab.web ?: return false
        return if (tab.showHome) w.copyBackForwardList().size > 0 else w.canGoForward()
    }

    fun goBack() {
        val tab = tabs.current ?: return
        val w = tab.web
        if (tab.error != null && w != null && w.canGoBack()) { tab.error = null; w.goBack(); renderContent(false); return }
        if (w != null && w.canGoBack()) { w.goBack(); return }
        // First page of the tab: back leads to the start page.
        w?.stopLoading()
        tab.showHome = true
        tab.error = null
        tab.loading = false
        renderContent(false)
        refreshBar()
    }

    fun goForward() {
        val tab = tabs.current ?: return
        val w = tab.web ?: return
        if (tab.showHome) {
            tab.showHome = false
            w.url?.let { if (UrlInput.isHttp(it)) tab.url = it }
            renderContent(false)
            refreshBar()
        } else if (w.canGoForward()) w.goForward()
    }

    fun reloadOrStop() {
        val tab = tabs.current ?: return
        if (tab.showHome) return
        val w = tab.web
        if (tab.loading && w != null) { w.stopLoading(); tab.loading = false; refreshBar(); return }
        if (tab.error != null || w == null) retryCurrent() else w.reload()
    }

    fun newTab(incognito: Boolean): Tab {
        closeScreens()
        return tabs.newTab(incognito)
    }

    fun openInNewTab(url: String, incognito: Boolean, background: Boolean = false) {
        val from = tabs.current
        val t = tabs.newTab(incognito, select = !background, after = from)
        t.closeOnBack = true
        if (background) {
            t.showHome = false
            t.url = url
            t.pendingUrl = url
            tabs.trim()
            refreshBar()
            toast("Opened in a new tab")
        } else navigate(url, t)
    }

    /** A page asked for a new window (target=_blank, window.open after a tap). */
    fun openChildTab(parent: Tab): WebView {
        val t = tabs.newTab(parent.incognito, select = false, after = parent)
        t.showHome = false
        t.closeOnBack = true
        val w = tabs.webFor(t)
        tabs.select(t)
        return w
    }

    fun closeTab(tab: Tab) = tabs.close(tab)
    fun closeAllTabs(incognito: Boolean) = tabs.closeAll(incognito)

    fun reopenClosed(c: ClosedTab) {
        tabs.closed.remove(c)
        navigate(c.url)
    }

    fun switchTabBy(dir: Int) {
        val cur = tabs.current ?: return
        val same = tabs.tabs.filter { it.incognito == cur.incognito }
        if (same.size < 2) return
        val next = same[(same.indexOf(cur) + dir + same.size) % same.size]
        captureThumb(cur)
        if (Motion.reduced) { tabs.select(next); return }
        val shift = content.width * 0.2f * dir
        content.animate().translationX(-shift).alpha(0f).setDuration(110).setInterpolator(Motion.accelerate).withLayer().withEndAction {
            tabs.select(next)
            content.translationX = shift
            content.animate().alpha(1f).setDuration(Motion.FADE).start()
            Motion.spring(content, DynamicAnimation.TRANSLATION_X, 0f, 600f, 0.9f)
        }.start()
    }

    // ──────────────────────────────────────────────── address bar events ──
    fun onBarSubmit(text: String) = navigate(text)
    fun fillBar(text: String) = bar.fill(text)
    fun focusAddressBar() = bar.startEditing()

    fun onBarEditing(on: Boolean) {
        if (on) {
            showBar()
            Motion.fadeIn(editScrim, Motion.FADE)
            if (tabs.current?.showHome == true) onBarTextChanged("")
        } else {
            suggestSeq++
            suggest.hide()
            Motion.fadeOut(editScrim, Motion.FADE)
            hideKeyboard()
        }
    }

    fun onBarTextChanged(text: String) {
        val q = text.trim()
        val seq = ++suggestSeq
        val private = tabs.current?.incognito == true
        if (q.isEmpty()) {
            // Nothing typed yet: the most visited sites (never in a private tab).
            if (private) { suggest.hide(); return }
            io {
                val top = try { App.i.db.topSites(6).map { SuggestEntry(it.url, it.title, it.visits, it.last, Kind.HISTORY) } }
                catch (e: Exception) { emptyList() }
                App.i.ui { if (seq == suggestSeq && bar.isEditing) suggest.showSites(top) }
            }
            return
        }
        val engine = SearchEngine.fromKey(prefs.engine)
        // The search engine is asked only for words, never for an address being typed.
        val address = q.contains("://") || q.contains('/') || (q.contains('.') && !q.contains(' '))
        val remoteOk = prefs.searchSuggestions && !private && !torMode && q.length >= 2 && !address
        io {
            val now = System.currentTimeMillis()
            val local = try { App.i.db.suggest(q, 24) } catch (e: Exception) { emptyList() }
            val ranked = Suggest.rank(q, local, emptyList(), now, 7)
            App.i.ui { if (seq == suggestSeq && bar.isEditing) suggest.update(q, engine.label, ranked) }
            if (!remoteOk) return@io
            // Engines without a suggestion service borrow DuckDuckGo's.
            val url = engine.suggestUrl(q) ?: SearchEngine.DDG.suggestUrl(q) ?: return@io
            try { Thread.sleep(180) } catch (e: InterruptedException) { return@io }
            if (seq != suggestSeq) return@io
            val body = Net.getText(url, 64 * 1024) ?: return@io
            val both = Suggest.rank(q, local, Suggest.parseRemote(body), now, 7)
            App.i.ui { if (seq == suggestSeq && bar.isEditing) suggest.update(q, engine.label, both) }
        }
    }

    // ─────────────────────────────────────────── toolbar hide/show on scroll ──
    fun onPageScroll(tab: Tab, dy: Int) {
        if (!prefs.hideBarOnScroll || tab !== tabs.current || dy == 0 || bar.isEditing || findBar != null) return
        if (SystemClock.uptimeMillis() < ignoreScrollUntil) return
        barOffset = (barOffset + dy).coerceIn(0f, barH.toFloat())
        barHolder.translationY = if (prefs.toolbarTop) -barOffset else barOffset
        App.i.main.removeCallbacks(snapBar)
        App.i.main.postDelayed(snapBar, 140)
    }

    private fun settleBar() {
        val w = tabs.current?.web
        val atEnd = w != null && !w.canScrollVertically(1)
        val hide = barOffset > barH / 2f && !atEnd
        barOffset = if (hide) barH.toFloat() else 0f
        val to = if (prefs.toolbarTop) -barOffset else barOffset
        Motion.spring(barHolder, DynamicAnimation.TRANSLATION_Y, to, 1000f, 1f) { setContentInset(!hide, compensate = true) }
    }

    /** Brings the toolbar back at once (new page, tab change, editing). */
    fun showBar() {
        if (!uiReady) return
        App.i.main.removeCallbacks(snapBar)
        barOffset = 0f
        barHolder.animate().cancel()
        barHolder.translationY = 0f
        setContentInset(true, compensate = false)
    }

    /** The page area ends at the toolbar while it is shown and fills the screen while it is hidden. */
    private fun setContentInset(barShown: Boolean, compensate: Boolean) {
        val lp = content.layoutParams as FrameLayout.LayoutParams
        val want = if (barShown) barH else 0
        val top = prefs.toolbarTop
        val have = if (top) lp.topMargin else lp.bottomMargin
        if (have == want && (if (top) lp.bottomMargin else lp.topMargin) == 0) return
        ignoreScrollUntil = SystemClock.uptimeMillis() + 300
        lp.topMargin = if (top) want else 0
        lp.bottomMargin = if (top) 0 else want
        content.layoutParams = lp
        val slp = editScrim.layoutParams as FrameLayout.LayoutParams
        slp.topMargin = lp.topMargin
        slp.bottomMargin = lp.bottomMargin
        editScrim.layoutParams = slp
        // With the toolbar on top the page would jump by its height: scroll the page by the same amount.
        if (top && compensate) tabs.current?.web?.scrollBy(0, want - have)
    }

    // ───────────────────────────────────────────────────── find in page ──
    fun openFind() {
        val tab = tabs.current ?: return
        if (tab.showHome || tab.web == null || findBar != null) return
        showBar()
        val f = FindBar(this, chromePalette(), prefs.toolbarTop)
        findBar = f
        bar.visibility = View.INVISIBLE
        barHolder.addView(f, frame(MATCH, MATCH))
        Motion.fadeIn(f, Motion.FADE)
        f.field.requestFocus()
        showKeyboard(f.field)
    }

    fun findText(text: String) {
        val w = tabs.current?.web ?: return
        if (text.isEmpty()) { w.clearMatches(); findBar?.setCount(0, 0) } else w.findAllAsync(text)
    }

    fun findNext(forward: Boolean) { tabs.current?.web?.findNext(forward) }
    fun onFindResult(tab: Tab, active: Int, count: Int) { if (tab === tabs.current) findBar?.setCount(active, count) }

    fun closeFind() {
        closeFindQuietly()
        hideKeyboard()
    }

    private fun closeFindQuietly() {
        val f = findBar ?: return
        findBar = null
        tabs.current?.web?.clearMatches()
        barHolder.removeView(f)
        bar.visibility = View.VISIBLE
    }

    // ───────────────────────────────────────────── screens, sheets, switcher ──
    fun pushScreen(screen: Screen) {
        if (bar.isEditing) bar.stopEditing()
        val v = screen.create()
        screens.add(screen to v)
        screenHost.addView(v, frame(MATCH, MATCH))
        applySystemBars()
        if (!Motion.reduced) {
            v.translationX = screenHost.width * 0.25f
            v.alpha = 0f
            v.animate().translationX(0f).alpha(1f).setDuration(Motion.TAB).setInterpolator(Motion.emphasized).withLayer().start()
        }
    }

    fun popScreen() {
        val (screen, v) = screens.removeLastOrNull() ?: return
        hideKeyboard()
        screen.onRemoved()
        val done = Runnable { screenHost.removeView(v) }
        if (Motion.reduced) done.run()
        else v.animate().translationX(screenHost.width * 0.25f).alpha(0f).setDuration(Motion.FADE).setInterpolator(Motion.accelerate)
            .withLayer().withEndAction(done).start()
        screens.lastOrNull()?.first?.reload()
        applySystemBars()
        if (screens.isEmpty()) { homeView?.let { renderContent(false) }; refreshBar() }
    }

    fun closeScreens() {
        if (screens.isEmpty()) return
        hideKeyboard()
        for ((s, v) in screens) { s.onRemoved(); screenHost.removeView(v) }
        screens.clear()
        applySystemBars()
        refreshBar()
    }

    fun openMenu() { tabs.current?.let { Menus.main(this, it) } }
    fun openShieldSheet() { tabs.current?.let { Menus.shield(this, it) } }

    fun openTabSwitcher() {
        if (switcher != null) return
        val cur = tabs.current ?: return
        if (bar.isEditing) bar.stopEditing()
        captureThumb(cur)
        val s = TabSwitcher(this, T.p, cur.incognito)
        switcher = s
        root.addView(s, root.indexOfChild(screenHost), frame(MATCH, MATCH))
        applySystemBars()
        if (!Motion.reduced) {
            s.alpha = 0f; s.scaleX = 1.06f; s.scaleY = 1.06f
            s.animate().alpha(1f).scaleX(1f).scaleY(1f).setDuration(Motion.SWITCHER).setInterpolator(Motion.emphasized).withLayer().start()
        }
    }

    /** Closes the switcher, moving to `select` when given. */
    fun closeTabSwitcher(select: Tab?) {
        val s = switcher ?: return
        switcher = null
        if (select != null && tabs.tabs.contains(select)) tabs.select(select)
        applySystemBars()
        refreshBar()
        if (Motion.reduced) { root.removeView(s); return }
        s.animate().alpha(0f).scaleX(1.06f).scaleY(1.06f).setDuration(Motion.FADE).setInterpolator(Motion.accelerate).withLayer()
            .withEndAction { root.removeView(s) }.start()
        if (select != null) {
            content.scaleX = 0.92f; content.scaleY = 0.92f; content.alpha = 0f
            content.animate().scaleX(1f).scaleY(1f).alpha(1f).setDuration(Motion.TAB).setInterpolator(Motion.emphasized).withLayer().start()
        }
    }

    fun showOnboarding() {
        if (onboarding != null) return
        val o = Onboarding(this)
        onboarding = o
        root.addView(o, root.indexOfChild(overlay), frame(MATCH, MATCH))
        applySystemBars()
    }

    fun finishOnboarding() {
        val o = onboarding ?: return
        onboarding = null
        prefs.onboarded = true
        Motion.fadeOut(o, Motion.TAB) { root.removeView(o) }
        applySystemBars()
        homeView?.playEnter()
    }

    fun toast(message: String) {
        App.i.main.removeCallbacks(hideToast)
        toastView?.let { root.removeView(it) }
        val p = T.p
        val t = Ui.text(this, message, 14f, p.bg, Ui.medium, 3)
        t.background = Ui.rect(p.fg, dpf(12f))
        t.setPadding(dp(16), dp(12), dp(16), dp(12))
        t.contentDescription = message
        val top = prefs.toolbarTop
        root.addView(t, frame(WRAP, WRAP, (if (top) Gravity.TOP else Gravity.BOTTOM) or Gravity.CENTER_HORIZONTAL,
            l = dp(24), r = dp(24), t = if (top) barH + dp(16) else 0, b = if (top) 0 else barH + dp(16)))
        toastView = t
        Motion.fadeIn(t, Motion.FADE, dpf(if (top) -8f else 8f))
        t.announceForAccessibility(message)
        App.i.main.postDelayed(hideToast, 2800)
    }

    fun showKeyboard(v: View) {
        v.requestFocus()
        (getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).showSoftInput(v, InputMethodManager.SHOW_IMPLICIT)
    }

    fun hideKeyboard() {
        (getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).hideSoftInputFromWindow(root.windowToken, 0)
    }

    // ─────────────────────────────────────────────────── page actions ──
    fun isBookmarked(): Boolean {
        val tab = tabs.current ?: return false
        return !tab.showHome && try { App.i.db.isBookmarked(tab.url) } catch (e: Exception) { false }
    }

    fun toggleBookmark() {
        val tab = tabs.current ?: return
        if (tab.showHome || !UrlInput.isHttp(tab.url)) return
        val url = tab.url
        val title = tab.label
        io {
            val had = App.i.db.isBookmarked(url)
            if (had) App.i.db.removeBookmark(url)
            else App.i.db.addBookmark(url, title, SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(Date()))
            App.i.ui { toast(if (had) "Bookmark removed" else "Bookmarked"); bookmarksChanged() }
        }
    }

    fun bookmarksChanged() = sync.bookmarksChanged()

    fun sharePage() { tabs.current?.let { if (!it.showHome) shareText(it.url) } }

    fun shareText(text: String) {
        try {
            startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text), null))
        } catch (e: Exception) { toast("No app to share with.") }
    }

    fun copyText(text: String) {
        (getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("link", text))
        toast("Copied")
    }

    fun toggleDesktop() {
        val tab = tabs.current ?: return
        val w = tab.web ?: return
        tab.desktop = !tab.desktop
        w.settings.userAgentString = Web.userAgent(this, tab.desktop)
        w.reload()
    }

    fun onPageLongPress(tab: Tab, hit: WebView.HitTestResult): Boolean {
        val extra = hit.extra
        when (hit.type) {
            WebView.HitTestResult.SRC_ANCHOR_TYPE -> if (extra != null && UrlInput.isHttp(extra)) { Menus.link(this, tab, extra, null); return true }
            WebView.HitTestResult.IMAGE_TYPE -> if (extra != null && UrlInput.isHttp(extra)) { Menus.link(this, tab, null, extra); return true }
            WebView.HitTestResult.SRC_IMAGE_ANCHOR_TYPE -> {
                val w = tab.web ?: return false
                val image = extra?.takeIf { UrlInput.isHttp(it) }
                val handler = object : Handler(Looper.getMainLooper()) {
                    override fun handleMessage(m: Message) {
                        val link = m.data?.getString("url")?.takeIf { UrlInput.isHttp(it) }
                        if (link != null || image != null) Menus.link(this@MainActivity, tab, link, image)
                    }
                }
                w.requestFocusNodeHref(handler.obtainMessage())
                return true
            }
        }
        return false
    }

    fun askOpenExternal(tab: Tab, uri: Uri) {
        val intent = try {
            if (uri.scheme == "intent") Intent.parseUri(uri.toString(), Intent.URI_INTENT_SCHEME) else Intent(Intent.ACTION_VIEW, uri)
        } catch (e: Exception) { return }
        intent.addCategory(Intent.CATEGORY_BROWSABLE)
        intent.component = null
        intent.selector = null
        val fallback = intent.getStringExtra("browser_fallback_url")?.takeIf { UrlInput.isHttp(it) }
        Sheets.confirm(this, "Open in another app?", "This page wants to open ${uri.scheme}: in an app outside Prowseir.", "Open") {
            try { startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
            catch (e: Exception) { if (fallback != null) navigate(fallback, tab) else toast("No app on this phone can open that.") }
        }
    }

    // ─────────────────────────────────────────────────────── downloads ──
    fun downloadUrl(tab: Tab, url: String) = startDownload(tab, url, Web.userAgent(this, tab.desktop), null, null, -1)

    fun startDownload(tab: Tab, url: String, ua: String?, disposition: String?, mime: String?, length: Long) {
        if (torMode) { toast("Downloads are off in Tor mode so they cannot bypass Tor."); return }
        if (!UrlInput.isHttp(url)) { toast("This kind of download is not supported."); return }
        val name = URLUtil.guessFileName(url, disposition, mime)
        val size = if (length > 0) Formatter.formatShortFileSize(this, length) + " · " else ""
        // A tab that was opened only to start the download has nothing to show.
        if (!tab.showHome && tab.web?.copyBackForwardList()?.size == 0) {
            if (tab.closeOnBack && tabs.tabs.size > 1) closeTab(tab) else { tab.showHome = true; tab.loading = false; if (tab === tabs.current) { renderContent(false); refreshBar() } }
        }
        Sheets.confirm(this, "Download file?", "$name\n$size${UrlInput.hostOf(url)}", "Download") {
            try {
                val req = DownloadManager.Request(Uri.parse(url))
                if (!mime.isNullOrBlank()) req.setMimeType(mime)
                if (!ua.isNullOrBlank()) req.addRequestHeader("User-Agent", ua)
                if (!tab.incognito) CookieManager.getInstance().getCookie(url)?.let { req.addRequestHeader("Cookie", it) }
                req.setTitle(name)
                req.setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED)
                if (Build.VERSION.SDK_INT >= 29) req.setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS, name)
                else req.setDestinationInExternalFilesDir(this, Environment.DIRECTORY_DOWNLOADS, name)
                val id = (getSystemService(Context.DOWNLOAD_SERVICE) as DownloadManager).enqueue(req)
                io { App.i.db.addDownload(id, url, name, mime ?: "") }
                toast("Downloading $name")
            } catch (e: Exception) { toast("The download could not be started.") }
        }
    }

    // ─────────────────────────────── file chooser, permissions, fullscreen ──
    fun chooseFiles(callback: ValueCallback<Array<Uri>>, params: WebChromeClient.FileChooserParams): Boolean {
        fileCallback?.onReceiveValue(null)
        fileCallback = callback
        return try {
            @Suppress("DEPRECATION")
            startActivityForResult(params.createIntent(), REQ_FILE)
            true
        } catch (e: Exception) {
            fileCallback = null
            false
        }
    }

    fun pickExtensionFile() {
        try {
            @Suppress("DEPRECATION")
            startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), REQ_PEXT)
        } catch (e: Exception) { toast("No file picker on this phone.") }
    }

    fun isDefaultBrowser(): Boolean {
        val held = try {
            val rm = if (Build.VERSION.SDK_INT >= 29) getSystemService(RoleManager::class.java) else null
            if (rm != null && Build.VERSION.SDK_INT >= 29 && rm.isRoleAvailable(RoleManager.ROLE_BROWSER)) rm.isRoleHeld(RoleManager.ROLE_BROWSER)
            else packageManager.resolveActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://example.com/"))
                .addCategory(Intent.CATEGORY_BROWSABLE), PackageManager.MATCH_DEFAULT_ONLY)?.activityInfo?.packageName == packageName
        } catch (e: Exception) { false }
        defaultSeen = held
        return held
    }

    /** Opens Android's own "set as default browser" prompt, or its default-apps page where there is no prompt. */
    fun requestDefaultBrowser() {
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                val rm = getSystemService(RoleManager::class.java)
                if (rm != null && rm.isRoleAvailable(RoleManager.ROLE_BROWSER)) {
                    if (rm.isRoleHeld(RoleManager.ROLE_BROWSER)) { toast("Prowseir is already the default browser."); return }
                    @Suppress("DEPRECATION")
                    startActivityForResult(rm.createRequestRoleIntent(RoleManager.ROLE_BROWSER), REQ_ROLE)
                    return
                }
            }
            startActivity(Intent(Settings.ACTION_MANAGE_DEFAULT_APPS_SETTINGS))
        } catch (e: Exception) { toast("Open the phone's settings and pick Prowseir under default apps.") }
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        @Suppress("DEPRECATION")
        super.onActivityResult(requestCode, resultCode, data)
        when (requestCode) {
            REQ_FILE -> {
                fileCallback?.onReceiveValue(WebChromeClient.FileChooserParams.parseResult(resultCode, data))
                fileCallback = null
            }
            REQ_PEXT -> data?.data?.takeIf { resultCode == RESULT_OK }?.let { installExtensionFile(it) }
            REQ_ROLE -> {
                if (isDefaultBrowser()) toast("Prowseir is now the default browser.")
                screens.lastOrNull()?.first?.reload()
            }
            REQ_UNLOCK -> {
                val ok = pendingUnlock
                pendingUnlock = null
                if (resultCode == RESULT_OK) ok?.invoke()
            }
        }
    }

    private fun installExtensionFile(uri: Uri) {
        io {
            val text = try {
                contentResolver.openInputStream(uri)?.use { inp ->
                    val bytes = inp.readBytes()
                    if (bytes.size > 600 * 1024) null else String(bytes, Charsets.UTF_8)
                }
            } catch (e: Exception) { null }
            val stem = (uri.lastPathSegment ?: "").substringAfterLast('/').substringAfterLast(':').substringBeforeLast('.')
            val ext = if (text == null) null else try { PextCodec.parse(text, PextCodec.sanitizeId(stem)) } catch (e: Exception) { null }
            App.i.ui {
                if (ext == null) { toast("That is not a Prowseir .pext extension file."); return@ui }
                Sheets.confirm(this, "Install ${ext.name}?", "Version ${ext.version} by ${ext.author}. Runs on: " +
                    (if (ext.global) "all sites" else ext.sitePattern) + ".\n\nAn extension can read and change the pages it runs on. " +
                    "Install only what you trust.", "Install") {
                    io {
                        val msg = try { App.i.exts.installOrUpdate(ext); "${ext.name} installed" } catch (e: Exception) { e.message ?: "Install failed." }
                        App.i.ui { toast(msg); screens.lastOrNull()?.first?.reload() }
                    }
                }
            }
        }
    }

    fun askSitePermission(tab: Tab, request: PermissionRequest) {
        val wanted = request.resources.filter { it == PermissionRequest.RESOURCE_VIDEO_CAPTURE || it == PermissionRequest.RESOURCE_AUDIO_CAPTURE }
        if (wanted.isEmpty() || torMode || tab !== tabs.current) { request.deny(); return }
        val what = wanted.joinToString(" and ") { if (it == PermissionRequest.RESOURCE_VIDEO_CAPTURE) "camera" else "microphone" }
        val host = request.origin?.host ?: "This site"
        val s = Sheet(this).title("Allow the $what?").message("$host wants to use the $what. It is allowed until you leave the page.")
        var answered = false
        s.buttons(
            Ui.button(this, "Block", Btn.GHOST, s.p) { s.dismiss() },
            Ui.button(this, "Allow", Btn.PRIMARY, s.p) {
                answered = true
                s.dismiss()
                val need = wanted.map { if (it == PermissionRequest.RESOURCE_VIDEO_CAPTURE) Manifest.permission.CAMERA else Manifest.permission.RECORD_AUDIO }
                    .filter { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }
                if (need.isEmpty()) request.grant(wanted.toTypedArray())
                else {
                    pendingPermission?.deny()
                    pendingPermission = request
                    requestPermissions(need.toTypedArray(), REQ_PERM)
                }
            })
        s.onDismiss = { if (!answered) request.deny() }
        s.show()
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode != REQ_PERM) return
        val req = pendingPermission ?: return
        pendingPermission = null
        val ok = ArrayList<String>()
        for (r in req.resources) {
            val perm = when (r) {
                PermissionRequest.RESOURCE_VIDEO_CAPTURE -> Manifest.permission.CAMERA
                PermissionRequest.RESOURCE_AUDIO_CAPTURE -> Manifest.permission.RECORD_AUDIO
                else -> null
            } ?: continue
            if (checkSelfPermission(perm) == PackageManager.PERMISSION_GRANTED) ok.add(r)
        }
        if (ok.isEmpty()) req.deny() else req.grant(ok.toTypedArray())
    }

    fun enterFullscreen(view: View, callback: WebChromeClient.CustomViewCallback) {
        if (fullscreenView != null) { callback.onCustomViewHidden(); return }
        fullscreenView = view
        fullscreenCallback = callback
        view.setBackgroundColor(0xFF000000.toInt())
        (window.decorView as ViewGroup).addView(view, ViewGroup.LayoutParams(MATCH, MATCH))
        val c = WindowInsetsControllerCompat(window, root)
        c.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        c.hide(WindowInsetsCompat.Type.systemBars())
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        root.requestApplyInsets()
    }

    fun exitFullscreen() {
        val v = fullscreenView ?: return
        fullscreenView = null
        (window.decorView as ViewGroup).removeView(v)
        fullscreenCallback?.onCustomViewHidden()
        fullscreenCallback = null
        WindowInsetsControllerCompat(window, root).show(WindowInsetsCompat.Type.systemBars())
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        root.requestApplyInsets()
    }

    // ────────────────────────────────────────────────── shield, settings ──
    private fun levelOf(s: String): Shield.Level = try { Shield.Level.valueOf(s) } catch (e: Exception) { Shield.Level.STANDARD }

    fun shieldEnabled(): Boolean = shieldLevel != Shield.Level.OFF

    fun shieldSettingsChanged() {
        shieldLevel = levelOf(prefs.shieldLevel)
        refreshBar()
    }

    fun setShieldForSite(host: String, on: Boolean) {
        val set = HashSet(prefs.shieldAllow)
        if (on) set.remove(host) else set.add(host)
        prefs.shieldAllow = set
        tabs.current?.let { if (it.pageHost == host) { it.shieldOff = !on; it.web?.reload() } }
        refreshBar()
    }

    /** Pushes changed settings into the WebViews that are alive. */
    fun applyWebSettings() {
        for (t in tabs.tabs) {
            val w = t.web ?: continue
            val s = w.settings
            s.javaScriptEnabled = prefs.javascript
            s.textZoom = prefs.textZoom
            s.safeBrowsingEnabled = prefs.safeBrowsing
            if (!t.incognito) CookieManager.getInstance().setAcceptThirdPartyCookies(w, !prefs.blockThirdPartyCookies)
            if (WebViewFeature.isFeatureSupported(WebViewFeature.ALGORITHMIC_DARKENING)) {
                WebSettingsCompat.setAlgorithmicDarkeningAllowed(s, prefs.darkPages && !(T.p.isLight && !t.incognito))
            }
        }
        tabs.current?.let { if (!it.showHome) it.web?.reload() }
    }

    fun clearBrowsingData() {
        io { try { App.i.db.clearHistory(0) } catch (e: Exception) { } }
        try {
            CookieManager.getInstance().removeAllCookies(null)
            CookieManager.getInstance().flush()
            WebStorage.getInstance().deleteAllData()
            val any = tabs.tabs.firstOrNull { it.web != null }?.web
            if (any != null) { any.clearCache(true); any.clearFormData() }
            else io { try { File(cacheDir, "WebView").deleteRecursively() } catch (e: Exception) { } }
        } catch (e: Exception) { }
        tabs.closed.clear()
        tabs.dropThumbnails()
    }

    // ─────────────────────────────────────────────────────── passwords ──
    /** Asks for the phone's screen lock (fingerprint, face, PIN …) before `ok` runs. Valid for one minute. */
    fun unlock(title: String, ok: () -> Unit) {
        val km = getSystemService(Context.KEYGUARD_SERVICE) as? KeyguardManager
        if (km == null || !km.isDeviceSecure || SystemClock.elapsedRealtime() - unlockedAt < 60_000) { ok(); return }
        val pass = { unlockedAt = SystemClock.elapsedRealtime(); ok() }
        try {
            if (Build.VERSION.SDK_INT >= 30) {
                BiometricPrompt.Builder(this).setTitle(title)
                    .setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_WEAK or BiometricManager.Authenticators.DEVICE_CREDENTIAL)
                    .build().authenticate(CancellationSignal(), mainExecutor, object : BiometricPrompt.AuthenticationCallback() {
                        override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult?) = pass()
                    })
            } else {
                @Suppress("DEPRECATION")
                val intent = km.createConfirmDeviceCredentialIntent(title, null)
                if (intent == null) { pass(); return }
                pendingUnlock = pass
                @Suppress("DEPRECATION")
                startActivityForResult(intent, REQ_UNLOCK)
            }
        } catch (e: Exception) { toast("The screen lock could not be checked.") }
    }

    fun openPasswords() = unlock("Unlock your passwords") {
        io {
            App.i.vault.read { it.size }
            App.i.ui { if (!isFinishing && !isDestroyed) pushScreen(PasswordsScreen(this)) }
        }
    }

    /** Copies without the text showing up in the keyboard's clipboard preview. */
    fun copySecret(text: String) {
        val clip = ClipData.newPlainText("password", text)
        clip.description.extras = PersistableBundle().apply { putBoolean("android.content.extra.IS_SENSITIVE", true) }
        (getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(clip)
        toast("Password copied")
    }

    /**
     * A message from the sign-in watcher on a page. Only the top frame is heard, and the site is taken from what
     * WebView reports about the sender, never from the message.
     */
    fun onLoginMessage(tab: Tab, view: WebView, data: String, source: Uri, mainFrame: Boolean) {
        if (!mainFrame || tab.web !== view || data.length > 4096) return
        val origin = LoginBook.originOf(source.toString()) ?: return
        val o = try { JSONObject(data) } catch (e: Exception) { return }
        when (o.optString("t")) {
            "form" -> offerFill(tab, view, origin)
            "save" -> {
                if (tab.incognito || !prefs.savePasswords) return
                val password = o.optString("p")
                if (password.isEmpty() || password.length > LoginBook.MAX_FIELD) return
                val old = tab.loginCapture
                val submitted = o.optInt("s") == 1 || (old != null && old.origin == origin && old.submitted)
                val now = SystemClock.elapsedRealtime()
                tab.loginCapture = LoginCapture(origin, o.optString("u").trim().take(256), password, submitted, now)
                // The page can already be on its way to the next one when its last message arrives.
                if (submitted && loginNavTab === tab && now - loginNavAt < 1500) onLoginNavigated(tab)
            }
            "gone" -> onLoginNavigated(tab)
        }
    }

    /** The page moved on (new load, in-page navigation, or the form vanished): time to offer saving. */
    fun onLoginNavigated(tab: Tab) {
        val now = SystemClock.elapsedRealtime()
        loginNavTab = tab
        loginNavAt = now
        val c = tab.loginCapture ?: return
        tab.loginCapture = null
        if (!c.submitted || now - c.at > 120_000 || tab.incognito || !prefs.savePasswords) return
        io {
            val (never, existing) = App.i.vault.read { it.isNever(c.origin) to it.find(c.origin, c.username) }
            if (never) return@io
            if (existing != null && existing.password == c.password) {
                App.i.vault.write { it.touch(existing.id, System.currentTimeMillis()) }
                return@io
            }
            App.i.ui { if (!isFinishing && !isDestroyed && tab === tabs.current) askSaveLogin(c, existing != null) }
        }
    }

    private fun askSaveLogin(c: LoginCapture, update: Boolean) {
        if (sheets.isNotEmpty()) return
        val host = c.origin.substringAfter("://")
        val s = Sheet(this).title(if (update) "Update password?" else "Save password?")
        s.message((if (c.username.isEmpty()) "For $host." else "${c.username} on $host.") +
            " It is stored encrypted on this phone" + (if (update) " in place of the old one." else "."))
        s.buttons(
            Ui.button(this, "Never here", Btn.GHOST, s.p) {
                s.dismiss()
                io { App.i.vault.write { it.setNever(c.origin, true) } }
            },
            Ui.button(this, "Not now", Btn.GHOST, s.p) { s.dismiss() },
            Ui.button(this, if (update) "Update" else "Save", Btn.PRIMARY, s.p) {
                s.dismiss()
                io {
                    val ok = App.i.vault.write { it.save(c.origin, c.username, c.password, System.currentTimeMillis()) }
                    App.i.ui { toast(if (ok) "Password saved" else "The password could not be saved.") }
                }
            })
        s.show()
    }

    private fun offerFill(tab: Tab, view: WebView, origin: String) {
        if (!prefs.autofillLogins || tab !== tabs.current) return
        io {
            val list = App.i.vault.read { it.forOrigin(origin) }
            if (list.isEmpty()) return@io
            App.i.ui {
                if (isFinishing || isDestroyed || tab.web !== view || tab !== tabs.current) return@ui
                // One sign-in on an encrypted page is filled at once; anything else asks first.
                if (list.size == 1 && list[0].secure) { fillLogin(tab, view, list[0]); return@ui }
                if (sheets.isNotEmpty() || screens.isNotEmpty() || switcher != null) return@ui
                val s = Sheet(this).title("Sign in to ${list[0].host}")
                if (!list[0].secure) s.message("This page is not encrypted. Others on the network could read what you send.")
                for (l in list) s.action("key", l.username.ifEmpty { "No user name" }) { fillLogin(tab, view, l) }
                s.show()
            }
        }
    }

    /** Fills only while the tab still shows the site the sign-in was saved for; the script checks it again. */
    private fun fillLogin(tab: Tab, view: WebView, l: Login) {
        if (tab.web !== view || LoginBook.originOf(view.url ?: "") != l.origin) return
        view.evaluateJavascript(LoginScript.fill(l.origin, l.username, l.password)) { result ->
            if (result == "\"ok\"") io { App.i.vault.write { it.touch(l.id, System.currentTimeMillis()) } }
        }
    }

    // ───────────────────────────────────────────────────────────── Tor ──
    fun networkAllowed(): Boolean = !torMode || App.i.tor.state == TorController.State.READY
    fun torState(): TorController.State = if (torMode) App.i.tor.state else TorController.State.OFF
    fun torPercent(): Int = if (torMode) App.i.tor.bootstrapPercent else 0
    fun torError(): String? = if (torMode) App.i.tor.lastError else null
    fun torNewIdentity() { if (torMode) io { try { App.i.tor.newIdentity() } catch (e: Exception) { } } }

    fun setTorMode(on: Boolean) {
        if (on == torMode) return
        val tor = App.i.tor
        // Pages loaded before the switch must not keep their connections or cache.
        tabs.tabs.firstOrNull { it.web != null }?.web?.clearCache(true)
        torMode = on
        Net.torMode = on
        tabs.freezeAll(includeCurrent = true)
        if (on) {
            Net.torProxy = { tor.javaProxy() }
            tor.listener = { state, _, _ -> onTorChanged(state) }
            tor.start()
        } else {
            tor.listener = null
            tor.stop()
        }
        renderContent(false)
        refreshBar()
    }

    private fun onTorChanged(state: TorController.State) {
        if (!torMode || !uiReady) return
        homeView?.updateTor(state, App.i.tor.bootstrapPercent, App.i.tor.lastError)
        (screens.lastOrNull()?.first as? TorScreen)?.torChanged()
        val tab = tabs.current ?: return
        val waiting = shownError?.kind == PageError.Kind.TOR
        if (state == TorController.State.READY && waiting) {
            val url = tab.pendingUrl ?: tab.url
            if (tab.saved != null) { renderContent(false); refreshBar() } else navigate(url, tab)
        } else if (state != TorController.State.READY && !tab.showHome && !waiting) {
            renderContent(false)
        }
    }

    // ───────────────────────────────────────────────────────── updates ──
    fun checkForUpdate(force: Boolean) {
        val u = updater ?: Updater(this, { Net.open(it) }, this).also { updater = it }
        if (force) toast("Checking for updates…")
        u.checkInBackground(force)
    }

    fun pendingUpdateLabel(): String? = pendingUpdate?.let { "Prowseir ${it.version} is available" }
    fun startPendingUpdate() { pendingUpdate?.let { updater?.start(it) } }

    private fun showUpdateCard(m: UpdateManifest) {
        updateCard?.let { stage.removeView(it) }
        val p = chromePalette()
        val text = Ui.text(this, "Prowseir ${m.version} is available", 14f, p.fg, Ui.medium, 2)
        updateText = text
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = Ui.rect(p.panel, dpf(12f), p.info, dp(1))
            setPadding(dp(16), dp(8), dp(8), dp(8))
            isClickable = true
        }
        card.addView(text, lin(0, WRAP, 1f))
        if (m.notes.isNotBlank()) card.addView(Ui.button(this, "What's new", Btn.GHOST, p) {
            Sheet(this).title("Prowseir ${m.version}").message(m.notes).show()
        })
        card.addView(Ui.button(this, "Update", Btn.PRIMARY, p) { updater?.start(m) }, lin(WRAP, WRAP, l = dp(4)))
        card.addView(Ui.iconButton(this, "x", p.muted, p, "Later") {
            updateCard?.let { c -> Motion.fadeOut(c, Motion.FADE) { stage.removeView(c) } }
            updateCard = null
        }, lin(dp(44), dp(44)))
        val top = prefs.toolbarTop
        stage.addView(card, stage.indexOfChild(barHolder), frame(MATCH, WRAP, if (top) Gravity.TOP else Gravity.BOTTOM,
            l = dp(12), r = dp(12), t = if (top) barH + dp(12) else 0, b = if (top) 0 else barH + dp(12)))
        updateCard = card
        Motion.fadeIn(card, Motion.TAB, dpf(if (top) -24f else 24f))
    }

    override fun onUpdateAvailable(m: UpdateManifest) {
        pendingUpdate = m
        if (uiReady) showUpdateCard(m)
    }

    override fun onProgress(done: Long, total: Long) {
        updateText?.text = if (total > 0) "Downloading the update… ${done * 100 / total} %" else "Downloading the update…"
    }

    override fun onInstalling() { updateText?.text = "Installing… Android may ask you to confirm." }
    override fun onError(message: String) = toast(message)
    override fun onNeedsInstallPermission() = toast("Allow Prowseir to install updates, then come back.")
    override fun onUpToDate() = toast("Prowseir is up to date.")

    companion object {
        private const val REQ_FILE = 11
        private const val REQ_PEXT = 12
        private const val REQ_ROLE = 13
        private const val REQ_PERM = 14
        private const val REQ_UNLOCK = 15
    }
}
