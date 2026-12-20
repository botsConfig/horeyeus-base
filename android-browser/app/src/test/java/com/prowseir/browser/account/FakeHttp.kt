// Prowseir for Android — fake HttpURLConnection for the account / sync unit tests (no network). by roman a. s. arco
package com.prowseir.browser.account

import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.net.HttpURLConnection
import java.net.URL

/** A connection that answers with a canned reply and records what was sent. */
class FakeConn(
    target: String,
    private val code: Int,
    private val replyBody: ByteArray,
    private val replyHeaders: Map<String, String> = emptyMap(),
) : HttpURLConnection(URL(target)) {
    val sent = ByteArrayOutputStream()

    override fun connect() {}

    override fun disconnect() {}

    override fun usingProxy(): Boolean = false

    override fun getResponseCode(): Int = code

    override fun getInputStream(): InputStream {
        if (code >= 400) throw IOException("HTTP $code")
        return ByteArrayInputStream(replyBody)
    }

    override fun getErrorStream(): InputStream? {
        return if (code >= 400) ByteArrayInputStream(replyBody) else null
    }

    override fun getOutputStream(): OutputStream = sent

    override fun getHeaderField(name: String?): String? {
        if (name == null) return null
        for ((k, v) in replyHeaders) {
            if (k.equals(name, ignoreCase = true)) return v
        }
        return null
    }
}

/** Records every connection it hands out. */
class FakeFactory(private val code: Int, private val body: String, private val headers: Map<String, String> = emptyMap()) {
    val made = ArrayList<FakeConn>()

    fun open(url: String): HttpURLConnection {
        val c = FakeConn(url, code, body.toByteArray(Charsets.UTF_8), headers)
        made.add(c)
        return c
    }
}
