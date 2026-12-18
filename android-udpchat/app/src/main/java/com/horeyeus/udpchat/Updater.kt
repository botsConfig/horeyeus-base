package com.horeyeus.udpchat

import android.app.Activity
import android.app.AlertDialog
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageInstaller
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.util.Log
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

/**
 * Self-updater for the APK downloaded from horeyeus.com.
 *
 * Reads https://horeyeus.com/driftline/android/manifest.json
 *   {"version":"1.2.0","versionCode":3,"sha256":"<hex>","size":N,"url":"/driftline/android/driftline.apk"}
 * and, when versionCode is newer, offers to download and install it. The APK is checked against the
 * manifest's SHA-256, and Android itself refuses an update that is not signed with the same key as the
 * installed app, so a changed server can not push a foreign APK.
 *
 * Installs that came from an app store (F-Droid client etc.) are left to that store.
 */
class Updater(private val activity: Activity) {
    companion object {
        const val MANIFEST_URL = "https://horeyeus.com/driftline/android/manifest.json"
        private const val PREFS = "updater"
        private const val CHECK_EVERY_MS = 6L * 60 * 60 * 1000
        private const val ACTION_STATUS = "com.horeyeus.udpchat.UPDATE_STATUS"
        private const val MAX_APK = 200L * 1024 * 1024

        data class Manifest(val version: String, val versionCode: Long, val sha256: String, val size: Long, val url: String)

        /** Parses and checks a manifest; null when it is unusable. */
        fun parse(json: String, base: String = MANIFEST_URL): Manifest? = try {
            val o = JSONObject(json)
            val sha = o.getString("sha256").lowercase()
            val code = o.getLong("versionCode")
            val size = o.optLong("size", 0)
            val url = URL(URL(base), o.optString("url", "driftline.apk")).toString()
            if (!sha.matches(Regex("[0-9a-f]{64}")) || code <= 0 || size < 0 || size > MAX_APK || !url.startsWith("https://")) null
            else Manifest(o.optString("version", code.toString()), code, sha, size, url)
        } catch (e: Exception) { null }

        fun hex(b: ByteArray) = b.joinToString("") { "%02x".format(it) }
    }

    private val prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
    private var waitingForPermission: Manifest? = null

    /** Back from the "install unknown apps" screen: continue the update if it was allowed. */
    fun onResume() {
        val m = waitingForPermission ?: return
        if (Build.VERSION.SDK_INT >= 26 && !activity.packageManager.canRequestPackageInstalls()) return
        waitingForPermission = null
        start(m)
    }

    private fun installedCode(): Long {
        val pi = activity.packageManager.getPackageInfo(activity.packageName, 0)
        return if (Build.VERSION.SDK_INT >= 28) pi.longVersionCode else @Suppress("DEPRECATION") pi.versionCode.toLong()
    }

    private fun fromStore(): Boolean = try {
        val src = if (Build.VERSION.SDK_INT >= 30)
            activity.packageManager.getInstallSourceInfo(activity.packageName).installingPackageName
        else @Suppress("DEPRECATION") activity.packageManager.getInstallerPackageName(activity.packageName)
        // null / the package installer / ourselves = sideloaded from the website
        !(src == null || src == activity.packageName || src.startsWith("com.android.") || src.startsWith("com.google.android.packageinstaller"))
    } catch (e: Exception) { false }

    /** Called on start: checks at most every 6 hours, quietly. */
    fun checkInBackground() {
        if (fromStore()) return
        val now = System.currentTimeMillis()
        if (now - prefs.getLong("last", 0) < CHECK_EVERY_MS) return
        prefs.edit().putLong("last", now).apply()
        Thread {
            val m = fetch() ?: return@Thread
            if (m.versionCode <= installedCode() || prefs.getLong("skip", 0) == m.versionCode) return@Thread
            activity.runOnUiThread { offer(m) }
        }.start()
    }

    private fun fetch(): Manifest? = try {
        val c = URL(MANIFEST_URL).openConnection() as HttpURLConnection
        c.connectTimeout = 8000; c.readTimeout = 8000
        c.setRequestProperty("Cache-Control", "no-cache")
        try {
            if (c.responseCode != 200) null
            else parse(c.inputStream.use { it.readBytes().toString(Charsets.UTF_8) })
        } finally { c.disconnect() }
    } catch (e: Exception) { null }

    private fun offer(m: Manifest) {
        if (activity.isFinishing) return
        AlertDialog.Builder(activity)
            .setTitle("Driftline ${m.version} is available")
            .setMessage("Download and install the update now? Your chats and keys stay on this phone.")
            .setPositiveButton("Update") { _, _ -> start(m) }
            .setNegativeButton("Later", null)
            .setNeutralButton("Skip this version") { _, _ -> prefs.edit().putLong("skip", m.versionCode).apply() }
            .show()
    }

    private fun start(m: Manifest) {
        if (Build.VERSION.SDK_INT >= 26 && !activity.packageManager.canRequestPackageInstalls()) {
            toast("Allow Driftline to install updates, then come back.")
            prefs.edit().putLong("last", 0).apply()  // check again on the next start
            waitingForPermission = m
            activity.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${activity.packageName}")))
            return
        }
        toast("Downloading Driftline ${m.version}… It installs when the download is done.")
        Thread {
            val apk = download(m)
            Log.i("DriftlineUpdate", "download ${m.version}: ${apk?.length() ?: "failed"}")
            activity.runOnUiThread {
                if (apk == null) toast("The update could not be downloaded or did not match. Try again later.")
                else install(apk)
            }
        }.start()
    }

    private fun download(m: Manifest): File? {
        val dir = File(activity.cacheDir, "updates").apply { mkdirs() }
        dir.listFiles()?.forEach { it.delete() }
        val out = File(dir, "driftline-${m.versionCode}.apk")
        return try {
            val c = URL(m.url).openConnection() as HttpURLConnection
            c.connectTimeout = 10000; c.readTimeout = 30000
            try {
                if (c.responseCode != 200) return null
                val md = MessageDigest.getInstance("SHA-256")
                var total = 0L
                c.inputStream.use { inp ->
                    out.outputStream().use { o ->
                        val buf = ByteArray(64 * 1024)
                        while (true) {
                            val n = inp.read(buf); if (n < 0) break
                            total += n
                            if (total > MAX_APK) return null
                            md.update(buf, 0, n); o.write(buf, 0, n)
                        }
                    }
                }
                if (hex(md.digest()) != m.sha256 || (m.size > 0 && total != m.size)) { out.delete(); null } else out
            } finally { c.disconnect() }
        } catch (e: Exception) { Log.w("DriftlineUpdate", "download: $e"); out.delete(); null }
    }

    private fun install(apk: File) {
        val pi = activity.packageManager.packageInstaller
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
        params.setAppPackageName(activity.packageName)
        if (Build.VERSION.SDK_INT >= 31) params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
        val id = pi.createSession(params)
        pi.openSession(id).use { s ->
            s.openWrite("driftline.apk", 0, apk.length()).use { o -> apk.inputStream().use { it.copyTo(o) }; s.fsync(o) }
            val receiver = object : BroadcastReceiver() {
                override fun onReceive(ctx: Context, intent: Intent) {
                    val st = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
                    Log.i("DriftlineUpdate", "install status $st ${intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)}")
                    when (st) {
                        PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                            @Suppress("DEPRECATION")
                            val confirm = intent.getParcelableExtra<Intent>(Intent.EXTRA_INTENT)
                            if (confirm != null) activity.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                        }
                        PackageInstaller.STATUS_SUCCESS -> { apk.delete(); runCatching { ctx.unregisterReceiver(this) } }
                        else -> {
                            apk.delete(); runCatching { ctx.unregisterReceiver(this) }
                            toast("Update not installed: " + (intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE) ?: "cancelled"))
                        }
                    }
                }
            }
            val filter = IntentFilter(ACTION_STATUS)
            if (Build.VERSION.SDK_INT >= 33) activity.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
            else activity.registerReceiver(receiver, filter)
            val flags = PendingIntent.FLAG_UPDATE_CURRENT or (if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0)
            val status = PendingIntent.getBroadcast(activity, id, Intent(ACTION_STATUS).setPackage(activity.packageName), flags)
            s.commit(status.intentSender)
        }
    }

    private fun toast(msg: String) = android.widget.Toast.makeText(activity, msg, android.widget.Toast.LENGTH_LONG).show()
}
