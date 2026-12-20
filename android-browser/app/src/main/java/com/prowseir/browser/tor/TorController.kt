// Prowseir for Android — whole-browser Tor mode: embedded Tor, bootstrap tracking and the fail-closed WebView proxy. by roman a. s. arco
// LocalBroadcastManager is deprecated but it is the channel tor-android reports start errors on.
@file:Suppress("DEPRECATION")

package com.prowseir.browser.tor

import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.ServiceConnection
import android.net.LocalSocket
import android.net.LocalSocketAddress
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.localbroadcastmanager.content.LocalBroadcastManager
import androidx.webkit.ProxyConfig
import androidx.webkit.ProxyController
import androidx.webkit.WebViewFeature
import org.torproject.jni.TorService
import java.io.BufferedReader
import java.io.File
import java.io.IOException
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.io.Writer
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.Proxy
import java.security.SecureRandom
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/**
 * Runs Tor inside the app (Guardian Project tor-android, bound TorService) and routes every
 * WebView in the process through its SOCKS5 port with androidx.webkit ProxyController.
 *
 * Fail-closed contract: [state] is READY only after Tor reports 100 % bootstrap AND the proxy
 * override callback has run. Every error path leaves the override pointing at the (now dead) Tor
 * port or leaves the state not READY; only [stop] clears the override. The browser must block
 * every load while Tor mode is on and the state is not READY.
 *
 * Threads: one daemon worker per run (control socket, torrc write, bind); the main thread only
 * for ProxyController calls and [listener] callbacks. No busy loops: a 500 ms poll while
 * starting, a 30 s health check while READY.
 */
class TorController(private val app: Context) {

    enum class State { OFF, STARTING, READY, FAILED }

    @Volatile var state: State = State.OFF
        private set
    @Volatile var bootstrapPercent: Int = 0
        private set
    @Volatile var socksPort: Int = 0
        private set
    @Volatile var lastError: String? = null
        private set

    /** Always invoked on the main thread with (state, bootstrapPercent, lastError). */
    @Volatile var listener: ((State, Int, String?) -> Unit)? = null

    private val main = Handler(Looper.getMainLooper())
    private val mainExecutor = Executor { r -> main.post(r) }
    private val lock = Any()
    private val random = SecureRandom()

    // Guarded by [lock].
    private var epoch = 0
    private var run: Run? = null
    private var proxyMaySet = false

    /** Everything belonging to one start(); a stale run can only ever clean up itself. */
    private inner class Run(val e: Int) {
        val worker: ScheduledExecutorService = Executors.newSingleThreadScheduledExecutor { r ->
            Thread(r, "prowseir-tor").apply { isDaemon = true }
        }
        val timeout = Runnable { fail(e, "Tor did not connect within ${TorBootstrap.START_TIMEOUT_MS / 1000} seconds") }

        // Guarded by [lock].
        var bound = false
        var receiverRegistered = false
        var pollTask: ScheduledFuture<*>? = null
        var watchdogTask: ScheduledFuture<*>? = null

        // Worker thread only.
        var nickname = ""
        var link: ControlLink? = null

        val connection = object : ServiceConnection {
            override fun onServiceConnected(name: ComponentName?, service: IBinder?) { /* the binding keeps Tor alive; we talk to it over the control socket */ }
            override fun onServiceDisconnected(name: ComponentName?) { fail(e, "Tor service stopped") }
            override fun onBindingDied(name: ComponentName?) { fail(e, "Tor service stopped") }
            override fun onNullBinding(name: ComponentName?) { fail(e, "Tor service refused to start") }
        }

        val errorReceiver = object : BroadcastReceiver() {
            override fun onReceive(context: Context?, intent: Intent?) {
                if (intent?.action != TorService.ACTION_ERROR || state != State.STARTING) return
                val text = intent.getStringExtra(Intent.EXTRA_TEXT)
                fail(e, if (text.isNullOrBlank()) "Tor could not start" else "Tor could not start: $text")
            }
        }

        fun closeLink() {
            link?.close()
            link = null
        }

        /** Stops polling, closes the control socket, unbinds Tor. Caller holds [lock]. Never touches the proxy override. */
        fun releaseLocked() {
            main.removeCallbacks(timeout)
            pollTask?.cancel(false)
            pollTask = null
            watchdogTask?.cancel(false)
            watchdogTask = null
            try {
                worker.execute { closeLink() }
            } catch (ignored: Exception) {
            }
            worker.shutdown()
            if (receiverRegistered) {
                receiverRegistered = false
                try {
                    LocalBroadcastManager.getInstance(app).unregisterReceiver(errorReceiver)
                } catch (ignored: Exception) {
                }
            }
            if (bound) {
                bound = false
                try {
                    app.unbindService(connection)
                } catch (ignored: Exception) {
                }
            }
        }
    }

    /** Idempotent: does nothing while STARTING or READY. From OFF or FAILED it (re)starts Tor. */
    fun start() {
        val e: Int
        synchronized(lock) {
            if (state == State.STARTING || state == State.READY) return
            run?.releaseLocked()
            run = null
            epoch++
            e = epoch
            lastError = null
            bootstrapPercent = 0
            socksPort = 0
            state = State.STARTING
        }
        notifyListener()

        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            // tor-android 0.4.9.18.1 calls FileObserver(File), which exists only from Android 10.
            fail(e, "Tor mode needs Android 10 or newer")
            return
        }
        val proxySupported = try {
            WebViewFeature.isFeatureSupported(WebViewFeature.PROXY_OVERRIDE)
        } catch (ignored: Throwable) {
            false
        }
        if (!proxySupported) {
            fail(e, "Tor mode needs a newer Android System WebView (proxy override is not supported). Update WebView and try again.")
            return
        }

        synchronized(lock) {
            if (e != epoch) return
            val r = Run(e)
            run = r
            main.postDelayed(r.timeout, TorBootstrap.START_TIMEOUT_MS)
            r.worker.execute { launch(r) }
        }
    }

    /** Clears the proxy override, stops Tor, state OFF. Safe from any state and any thread. */
    fun stop() {
        val hadProxy: Boolean
        synchronized(lock) {
            epoch++
            run?.releaseLocked()
            run = null
            hadProxy = proxyMaySet
            proxyMaySet = false
            state = State.OFF
            bootstrapPercent = 0
            socksPort = 0
            lastError = null
        }
        notifyListener()
        if (hadProxy) {
            onMain {
                try {
                    ProxyController.getInstance().clearProxyOverride(mainExecutor) { }
                } catch (ignored: Throwable) {
                }
            }
        }
    }

    /** SOCKS proxy for the app's own HttpURLConnection traffic while READY, else null (the caller must then not connect). */
    fun javaProxy(): Proxy? {
        val port = socksPort
        if (state != State.READY || port <= 0) return null
        return Proxy(Proxy.Type.SOCKS, InetSocketAddress(InetAddress.getByAddress(byteArrayOf(127, 0, 0, 1)), port))
    }

    /** Asks Tor for fresh circuits (SIGNAL NEWNYM). Already-open WebView connections keep their old circuit. */
    fun newIdentity() {
        val r = synchronized(lock) { if (state == State.READY) run else null } ?: return
        try {
            r.worker.execute {
                if (!isCurrent(r)) return@execute
                try {
                    controlLink(r)?.command("SIGNAL NEWNYM")
                } catch (ignored: IOException) {
                    r.closeLink()
                }
            }
        } catch (ignored: Exception) {
            // worker already shut down: the run ended meanwhile
        }
    }

    // ---- worker thread -------------------------------------------------------------------

    private fun launch(r: Run) {
        try {
            r.nickname = TorBootstrap.newNickname(random)
            TorService.getTorrc(app).writeText(TorBootstrap.torrc(r.nickname))
            if (!isCurrent(r)) return
            val ok = app.bindService(Intent(app, TorService::class.java), r.connection, Context.BIND_AUTO_CREATE)
            synchronized(lock) {
                if (r.e != epoch) {
                    // Stopped while binding: this run was already released, undo our own bind only.
                    try {
                        app.unbindService(r.connection)
                    } catch (ignored: Exception) {
                    }
                    return
                }
                r.bound = true // also when bindService returned false, so release always unbinds
                LocalBroadcastManager.getInstance(app).registerReceiver(r.errorReceiver, IntentFilter(TorService.ACTION_ERROR))
                r.receiverRegistered = true
            }
            if (!ok) {
                fail(r.e, "Could not start the Tor service")
                return
            }
            synchronized(lock) {
                if (r.e != epoch) return
                r.pollTask = r.worker.scheduleWithFixedDelay({ poll(r) },
                    TorBootstrap.POLL_INTERVAL_MS, TorBootstrap.POLL_INTERVAL_MS, TimeUnit.MILLISECONDS)
            }
        } catch (t: Throwable) {
            fail(r.e, "Could not start Tor: ${t.message ?: t.javaClass.simpleName}")
        }
    }

    private fun poll(r: Run) {
        if (!isCurrent(r)) return
        val l = controlLink(r) ?: return // Tor not listening yet (or still the previous run): try next tick
        try {
            var port = socksPort
            if (port <= 0) {
                port = TorBootstrap.parseSocksPort(
                    TorBootstrap.valueOf(l.command("GETINFO net/listeners/socks"), "net/listeners/socks"))
            }
            val pct = TorBootstrap.parseBootstrapProgress(
                TorBootstrap.valueOf(l.command("GETINFO status/bootstrap-phase"), "status/bootstrap-phase"))
            var changed = false
            var done = false
            synchronized(lock) {
                if (r.e != epoch || state != State.STARTING) return
                if (port > 0) socksPort = port
                if (pct >= 0 && pct != bootstrapPercent) {
                    bootstrapPercent = pct
                    changed = true
                }
                if (pct >= 100 && port > 0) {
                    r.pollTask?.cancel(false)
                    r.pollTask = null
                    done = true
                }
            }
            if (changed) notifyListener()
            if (done) main.post { applyProxy(r, port) }
        } catch (ignored: IOException) {
            r.closeLink() // reconnect on the next tick; the start timeout bounds this
        }
    }

    private fun watchdog(r: Run) {
        if (!isCurrent(r)) return
        repeat(2) {
            val l = controlLink(r)
            if (l != null) {
                try {
                    val pct = TorBootstrap.parseBootstrapProgress(
                        TorBootstrap.valueOf(l.command("GETINFO status/bootstrap-phase"), "status/bootstrap-phase"))
                    if (pct >= 100) return
                } catch (ignored: IOException) {
                    r.closeLink()
                }
            }
        }
        fail(r.e, "Tor stopped responding")
    }

    /** The authenticated control connection of run [r], or null if this run's Tor is not listening yet. */
    private fun controlLink(r: Run): ControlLink? {
        r.link?.let { return it }
        val l = try {
            ControlLink.open(controlSocketFile())
        } catch (ignored: IOException) {
            return null
        }
        try {
            l.command("AUTHENTICATE")
            val nick = TorBootstrap.valueOf(l.command("GETCONF Nickname"), "Nickname")
            if (nick != r.nickname) {
                l.close() // a previous Tor still shutting down on the same socket path
                return null
            }
        } catch (ignored: IOException) {
            l.close()
            return null
        }
        r.link = l
        return l
    }

    // ---- main thread ---------------------------------------------------------------------

    private fun applyProxy(r: Run, port: Int) {
        synchronized(lock) {
            if (r.e != epoch || state != State.STARTING) return
            proxyMaySet = true
        }
        try {
            val config = ProxyConfig.Builder()
                .addProxyRule(TorBootstrap.proxyRule(port)) // all schemes; no addDirect(): no direct fallback
                .removeImplicitRules()                      // proxy localhost too (adds the "<-loopback>" bypass rule)
                .build()
            ProxyController.getInstance().setProxyOverride(config, mainExecutor) { onProxyApplied(r) }
        } catch (t: Throwable) {
            fail(r.e, "Could not route the browser through Tor: ${t.message ?: t.javaClass.simpleName}")
        }
    }

    private fun onProxyApplied(r: Run) {
        synchronized(lock) {
            if (r.e != epoch || state != State.STARTING) return
            main.removeCallbacks(r.timeout)
            state = State.READY
            bootstrapPercent = 100
            try {
                r.watchdogTask = r.worker.scheduleWithFixedDelay({ watchdog(r) },
                    TorBootstrap.WATCHDOG_INTERVAL_MS, TorBootstrap.WATCHDOG_INTERVAL_MS, TimeUnit.MILLISECONDS)
            } catch (ignored: Exception) {
            }
        }
        notifyListener()
    }

    // ---- shared --------------------------------------------------------------------------

    private fun isCurrent(r: Run): Boolean = synchronized(lock) { r.e == epoch }

    /** Moves run [e] to FAILED and stops its Tor. Leaves any proxy override in place (it now points at a dead port). */
    private fun fail(e: Int, message: String) {
        synchronized(lock) {
            if (e != epoch || (state != State.STARTING && state != State.READY)) return
            lastError = message
            state = State.FAILED
            run?.releaseLocked()
            run = null
        }
        notifyListener()
    }

    // Path the library passes as --ControlSocket: getDir("TorService")/data/ControlSocket (verified in 0.4.9.18.1 bytecode).
    private fun controlSocketFile(): File =
        File(File(app.getDir("TorService", Context.MODE_PRIVATE), "data"), "ControlSocket")

    private fun notifyListener() {
        main.post {
            val l = listener ?: return@post
            l(state, bootstrapPercent, lastError)
        }
    }

    private fun onMain(block: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) block() else main.post(block)
    }

    /** Our own control connection (the library's TorControlConnection keeps listeners in a plain ArrayList, unsafe to share). */
    private class ControlLink(private val socket: LocalSocket) {
        private val reader = BufferedReader(InputStreamReader(socket.inputStream, Charsets.US_ASCII))
        private val writer: Writer = OutputStreamWriter(socket.outputStream, Charsets.US_ASCII)

        @Throws(IOException::class)
        fun command(line: String): List<String> = TorBootstrap.command(reader, writer, line)

        fun close() {
            try {
                socket.close()
            } catch (ignored: IOException) {
            }
        }

        companion object {
            @Throws(IOException::class)
            fun open(file: File): ControlLink {
                val s = LocalSocket()
                try {
                    s.connect(LocalSocketAddress(file.absolutePath, LocalSocketAddress.Namespace.FILESYSTEM))
                    s.soTimeout = TorBootstrap.CONTROL_READ_TIMEOUT_MS
                } catch (ex: IOException) {
                    try {
                        s.close()
                    } catch (ignored: IOException) {
                    }
                    throw ex
                }
                return ControlLink(s)
            }
        }
    }
}
