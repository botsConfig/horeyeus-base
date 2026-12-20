// Prowseir for Android — process-wide state: settings, database, the tracker list, extensions, Tor.
// by roman a. s. arco
package com.prowseir.browser

import android.app.Application
import android.os.Handler
import android.os.Looper
import com.prowseir.browser.data.Db
import com.prowseir.browser.data.Prefs
import com.prowseir.browser.data.Secrets
import com.prowseir.browser.data.Vault
import com.prowseir.browser.ext.ExtensionStore
import com.prowseir.browser.shield.Shield
import com.prowseir.browser.tor.TorController
import java.io.File
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

class App : Application() {
    lateinit var prefs: Prefs
        private set
    lateinit var db: Db
        private set
    val secrets: Secrets by lazy { Secrets(this) }
    val vault: Vault by lazy { Vault(File(filesDir, "logins.bin"), secrets) }
    val exts: ExtensionStore by lazy { ExtensionStore(File(filesDir, "extensions")) }
    val tor: TorController by lazy { TorController(this) }
    val main = Handler(Looper.getMainLooper())
    val io: ExecutorService = Executors.newFixedThreadPool(3) { r ->
        Thread(r, "prowseir-io").apply { isDaemon = true; priority = Thread.NORM_PRIORITY - 1 }
    }

    /** Null until the list has been read (a few milliseconds after start, off the UI thread). */
    @Volatile var shield: Shield? = null
        private set

    override fun onCreate() {
        super.onCreate()
        i = this
        prefs = Prefs(this)
        db = Db(this)
        io.execute {
            shield = try { assets.open("blocklist.txt").use { Shield.load(it) } } catch (e: Exception) { null }
        }
    }

    fun ui(block: () -> Unit) { main.post(block) }

    companion object {
        lateinit var i: App
            private set
    }
}
