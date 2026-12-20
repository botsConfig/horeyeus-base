// Prowseir for Android — self-updater for the APK from horeyeus.com, reports through a Listener (no dialogs). by roman a. s. arco
package com.prowseir.browser.update

import android.app.Activity
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageInstaller
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.provider.Settings
import android.util.Log
import androidx.core.content.ContextCompat
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Self-updater for the APK downloaded from horeyeus.com.
 *
 * Reads [UpdateManifests.MANIFEST_URL]; when versionCode is newer it tells the [Listener]. The APK is
 * checked against the manifest's SHA-256 and Android itself refuses an update that is not signed with
 * the same key as the installed app, so a changed server can not push a foreign APK.
 *
 * Installs that came from an app store (F-Droid client etc.) are left to that store.
 * Every network connection comes from [open] (client headers, Tor proxy). All Listener calls are made
 * on the main thread and stop after [dispose]. Call [start] and [onResume] on the main thread.
 */
class Updater(
    private val activity: Activity,
    private val open: (String) -> HttpURLConnection,
    private val listener: Listener
) {
    interface Listener {
        fun onUpdateAvailable(m: UpdateManifest)
        /** [total] is -1 when the size is unknown. */
        fun onProgress(done: Long, total: Long)
        fun onInstalling()
        fun onError(message: String)
        /** The "install unknown apps" screen was opened; [onResume] continues once it is allowed. */
        fun onNeedsInstallPermission()
        /** Only after a forced check ([checkInBackground] with force = true) that found nothing newer. */
        fun onUpToDate() {}
    }

    private class UpdateException(message: String) : Exception(message)

    companion object {
        private const val TAG = "ProwseirUpdate"
        private const val PREFS = "updater"
        private const val KEY_LAST = "last"
        private const val KEY_SKIP = "skip"
        private const val CHECK_EVERY_MS = 6L * 60L * 60L * 1000L
        private const val ACTION_STATUS = "com.prowseir.browser.UPDATE_STATUS"
        private const val MAX_MANIFEST = 64 * 1024
        private const val PROGRESS_EVERY_MS = 100L

        fun hex(b: ByteArray): String {
            val sb = StringBuilder(b.size * 2)
            for (x in b) {
                val v = x.toInt() and 0xff
                sb.append("0123456789abcdef"[v shr 4])
                sb.append("0123456789abcdef"[v and 15])
            }
            return sb.toString()
        }
    }

    private val prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
    private val main = Handler(Looper.getMainLooper())
    @Volatile private var disposed = false
    private val checking = AtomicBoolean(false)
    private val busy = AtomicBoolean(false)
    private var waitingForPermission: UpdateManifest? = null
    @Volatile private var statusReceiver: BroadcastReceiver? = null

    private fun postMain(block: () -> Unit) {
        main.post {
            if (!disposed) block()
        }
    }

    /** Back from the "install unknown apps" screen: continue the update if it was allowed. */
    fun onResume() {
        val m = waitingForPermission ?: return
        if (Build.VERSION.SDK_INT >= 26 && !activity.packageManager.canRequestPackageInstalls()) return
        waitingForPermission = null
        start(m)
    }

    /** Stops listening: no more Listener calls, the install status receiver is unregistered. */
    fun dispose() {
        disposed = true
        main.removeCallbacksAndMessages(null)
        unregisterStatusReceiver()
    }

    /** Remembers that this version was declined; it is not offered again by a background check. */
    fun skip(m: UpdateManifest) {
        prefs.edit().putLong(KEY_SKIP, m.versionCode).apply()
    }

    /**
     * Checks at most every 6 hours, quietly, unless [force]. A forced check also reports "up to date"
     * and failures, and ignores a skipped version.
     */
    fun checkInBackground(force: Boolean = false) {
        if (disposed) return
        if (fromStore()) {
            if (force) listener.onError("Prowseir was installed from an app store, which keeps it up to date.")
            return
        }
        if (!force) {
            val since = System.currentTimeMillis() - prefs.getLong(KEY_LAST, 0L)
            if (since >= 0L && since < CHECK_EVERY_MS) return
        }
        if (!checking.compareAndSet(false, true)) return
        val t = Thread({
            try {
                runCheck(force)
            } finally {
                checking.set(false)
            }
        }, "prowseir-update-check")
        t.isDaemon = true
        t.start()
    }

    private fun runCheck(force: Boolean) {
        val m = fetch()
        if (m == null) {
            if (force) postMain { listener.onError("Could not check for updates. Try again later.") }
            return
        }
        prefs.edit().putLong(KEY_LAST, System.currentTimeMillis()).apply()
        if (m.versionCode <= installedCode()) {
            if (force) postMain { listener.onUpToDate() }
            return
        }
        if (!force && prefs.getLong(KEY_SKIP, 0L) == m.versionCode) return
        postMain { listener.onUpdateAvailable(m) }
    }

    private fun installedCode(): Long {
        return try {
            val pi = activity.packageManager.getPackageInfo(activity.packageName, 0)
            if (Build.VERSION.SDK_INT >= 28) pi.longVersionCode else @Suppress("DEPRECATION") pi.versionCode.toLong()
        } catch (e: Exception) {
            Long.MAX_VALUE
        }
    }

    @Suppress("DEPRECATION")
    private fun legacyInstaller(): String? = activity.packageManager.getInstallerPackageName(activity.packageName)

    private fun fromStore(): Boolean {
        return try {
            val src: String? = if (Build.VERSION.SDK_INT >= 30) {
                activity.packageManager.getInstallSourceInfo(activity.packageName).installingPackageName
            } else {
                legacyInstaller()
            }
            // null / the package installer / ourselves = sideloaded from the website
            !(src == null || src == activity.packageName || src.startsWith("com.android.") ||
                src.startsWith("com.google.android.packageinstaller"))
        } catch (e: Exception) {
            false
        }
    }

    private fun readLimited(inp: InputStream, max: Int): String {
        val out = ByteArrayOutputStream()
        val buf = ByteArray(4096)
        while (true) {
            val n = inp.read(buf)
            if (n < 0) break
            if (out.size() + n > max) throw IOException("manifest too large")
            out.write(buf, 0, n)
        }
        return String(out.toByteArray(), Charsets.UTF_8)
    }

    private fun fetch(): UpdateManifest? {
        val c: HttpURLConnection = try {
            open(UpdateManifests.MANIFEST_URL)
        } catch (e: Exception) {
            return null
        }
        try {
            c.connectTimeout = 8000
            c.readTimeout = 8000
            c.setRequestProperty("Cache-Control", "no-cache")
            if (c.responseCode != 200) return null
            val body = c.inputStream.use { readLimited(it, MAX_MANIFEST) }
            return UpdateManifests.parse(body, Build.SUPPORTED_ABIS.toList())
        } catch (e: Exception) {
            return null
        } finally {
            c.disconnect()
        }
    }

    /**
     * Downloads and installs [m]. Without the "install unknown apps" permission it opens that settings
     * screen first (Listener.onNeedsInstallPermission) and continues from [onResume].
     */
    fun start(m: UpdateManifest) {
        if (disposed) return
        if (Build.VERSION.SDK_INT >= 26 && !activity.packageManager.canRequestPackageInstalls()) {
            prefs.edit().putLong(KEY_LAST, 0L).apply()  // check again on the next start
            waitingForPermission = m
            listener.onNeedsInstallPermission()
            try {
                activity.startActivity(
                    Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + activity.packageName))
                )
            } catch (e: Exception) {
                waitingForPermission = null
                listener.onError("Allow Prowseir to install apps in the Android settings, then try again.")
            }
            return
        }
        if (!busy.compareAndSet(false, true)) return
        listener.onProgress(0L, if (m.size > 0L) m.size else -1L)
        val t = Thread({
            var error: String? = null
            try {
                val apk = download(m)
                Log.i(TAG, "download " + m.version + ": " + apk.length())
                install(apk)
            } catch (e: UpdateException) {
                error = e.message
            } catch (e: Exception) {
                Log.w(TAG, "update: $e")
                error = "The update could not be downloaded or installed. Try again later."
            }
            if (error != null) {
                busy.set(false)
                val msg: String = error
                postMain { listener.onError(msg) }
            }
        }, "prowseir-update")
        t.isDaemon = true
        t.start()
    }

    private fun download(m: UpdateManifest): File {
        val dir = File(activity.cacheDir, "updates")
        dir.mkdirs()
        val old = dir.listFiles()
        if (old != null) {
            for (f in old) f.delete()
        }
        val out = File(dir, "prowseir-" + m.versionCode + ".apk")
        val c = open(m.url)
        try {
            c.connectTimeout = 10000
            c.readTimeout = 30000
            if (c.responseCode != 200) throw UpdateException("The update server answered " + c.responseCode + ".")
            val total: Long = if (m.size > 0L) m.size else c.contentLengthLong
            val md = MessageDigest.getInstance("SHA-256")
            var done = 0L
            var lastPost = 0L
            c.inputStream.use { inp ->
                out.outputStream().use { o ->
                    val buf = ByteArray(64 * 1024)
                    while (true) {
                        if (disposed) throw UpdateException("The update was cancelled.")
                        val n = inp.read(buf)
                        if (n < 0) break
                        done += n.toLong()
                        if (done > UpdateManifests.MAX_APK) throw UpdateException("The update is too large.")
                        md.update(buf, 0, n)
                        o.write(buf, 0, n)
                        val now = SystemClock.elapsedRealtime()
                        if (now - lastPost >= PROGRESS_EVERY_MS) {
                            lastPost = now
                            val d = done
                            postMain { listener.onProgress(d, total) }
                        }
                    }
                }
            }
            if (hex(md.digest()) != m.sha256 || (m.size > 0L && done != m.size)) {
                throw UpdateException("The downloaded update did not match its checksum and was discarded.")
            }
            val fin = done
            postMain { listener.onProgress(fin, total) }
            return out
        } catch (e: Exception) {
            out.delete()
            throw e
        } finally {
            c.disconnect()
        }
    }

    private fun unregisterStatusReceiver() {
        val r = statusReceiver ?: return
        statusReceiver = null
        try {
            activity.applicationContext.unregisterReceiver(r)
        } catch (e: Exception) {
            // already unregistered
        }
    }

    /** Writes the APK into a PackageInstaller session and commits it. Runs on the worker thread. */
    private fun install(apk: File) {
        val ctx = activity.applicationContext
        val installer = activity.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
        params.setAppPackageName(activity.packageName)
        if (Build.VERSION.SDK_INT >= 31) {
            params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
        }
        val id = installer.createSession(params)
        val session = installer.openSession(id)
        try {
            session.openWrite("prowseir.apk", 0L, apk.length()).use { o ->
                apk.inputStream().use { i -> i.copyTo(o) }
                session.fsync(o)
            }
            val receiver = object : BroadcastReceiver() {
                override fun onReceive(context: Context, intent: Intent) {
                    val st = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
                    val statusMessage = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)
                    Log.i(TAG, "install status $st $statusMessage")
                    when (st) {
                        PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                            @Suppress("DEPRECATION")
                            val confirm = intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)
                            if (confirm != null) {
                                try {
                                    confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                                    context.startActivity(confirm)
                                } catch (e: Exception) {
                                    Log.w(TAG, "confirm: $e")
                                }
                            }
                        }
                        PackageInstaller.STATUS_SUCCESS -> {
                            apk.delete()
                            unregisterStatusReceiver()
                        }
                        else -> {
                            apk.delete()
                            unregisterStatusReceiver()
                            busy.set(false)
                            if (!disposed) {
                                listener.onError("Update not installed: " + (statusMessage ?: "cancelled"))
                            }
                        }
                    }
                }
            }
            unregisterStatusReceiver()
            statusReceiver = receiver
            val filter = IntentFilter(ACTION_STATUS)
            ContextCompat.registerReceiver(ctx, receiver, filter, ContextCompat.RECEIVER_NOT_EXPORTED)
            val flags = PendingIntent.FLAG_UPDATE_CURRENT or
                (if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0)
            val status = PendingIntent.getBroadcast(ctx, id, Intent(ACTION_STATUS).setPackage(ctx.packageName), flags)
            postMain { listener.onInstalling() }
            session.commit(status.intentSender)
        } catch (e: Exception) {
            try {
                session.abandon()
            } catch (e2: Exception) {
                // ignore
            }
            unregisterStatusReceiver()
            apk.delete()
            throw e
        } finally {
            try {
                session.close()
            } catch (e: Exception) {
                // ignore
            }
        }
    }
}
