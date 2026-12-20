// Prowseir for Android — the one place the app's own HTTP requests are opened (updates, account, sync,
// extension store, search suggestions). Adds the client headers the site expects and, in Tor mode, sends
// everything through Tor or fails. by roman a. s. arco
package com.prowseir.browser.core

import com.prowseir.browser.BuildConfig
import java.io.IOException
import java.net.HttpURLConnection
import java.net.Proxy
import java.net.URL

object Net {
    const val ORIGIN = "https://horeyeus.com"

    /** True while Tor mode is switched on. Requests then need `torProxy()` to return a proxy. */
    @Volatile var torMode: Boolean = false
    @Volatile var torProxy: () -> Proxy? = { null }
    @Volatile var theme: String = "obsidian"

    fun clientToken(): String = "Horeyeus/${BuildConfig.VERSION_NAME} (Base; Theme/$theme; Android)"

    @Throws(IOException::class)
    fun open(url: String): HttpURLConnection {
        val u = URL(url)
        if (u.protocol != "https") throw IOException("Only https is allowed")
        val c = if (torMode) {
            val proxy = torProxy() ?: throw IOException("Tor is not connected")
            u.openConnection(proxy)
        } else u.openConnection()
        c as HttpURLConnection
        c.connectTimeout = 10000
        c.readTimeout = 30000
        c.instanceFollowRedirects = true
        if (u.host == "horeyeus.com" || u.host.endsWith(".horeyeus.com")) {
            val token = clientToken()
            c.setRequestProperty("User-Agent", token)
            c.setRequestProperty("X-Horeyeus-Client", token)
        }
        return c
    }

    /** Small GET helper; null on any failure. */
    fun getText(url: String, maxBytes: Int = 512 * 1024): String? = try {
        val c = open(url)
        try {
            if (c.responseCode != 200) null
            else c.inputStream.use { inp ->
                val buf = java.io.ByteArrayOutputStream()
                val chunk = ByteArray(16 * 1024)
                while (true) {
                    val n = inp.read(chunk)
                    if (n < 0) break
                    buf.write(chunk, 0, n)
                    if (buf.size() > maxBytes) return null
                }
                buf.toString("UTF-8")
            }
        } finally { c.disconnect() }
    } catch (e: Exception) { null }
}
