// Prowseir for Android — client for the extensions store API (/api/extensions): browse and download .pext extensions. by roman a. s. arco
package com.prowseir.browser.ext

import org.json.JSONException
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URLEncoder
import java.nio.charset.StandardCharsets

/** One row of the store list (the code itself is not kept; use [ExtStoreApi.download]). */
data class ExtStoreItem(
    val id: String,
    val name: String,
    val author: String,
    val version: String,
    val description: String,
    val downloads: Int,
    val rating: Double,
    val ratingCount: Int,
    val category: String,
    val sitePattern: String
)

/**
 * Talks to `<origin>/api/extensions`. [open] must return a connection for the given URL that already carries the
 * client headers the server gate expects (and the Tor proxy when Tor mode is on). All methods block and must be
 * called off the main thread. Nothing here opens a socket by itself.
 *
 * Server contract (site `functions/api/extensions.js`):
 *  - `GET ?q=&category=all|extension|theme&sort=downloads|rating|newest` returns
 *    `{"extensions":[{id,category,name,version,author,description,site_pattern,downloads,ratingAvg,ratingCount,...}],"total":n}`.
 *  - `POST {"action":"download","id":"..."}` returns `{"ok":true,"extension":{... "js_code":"...","css_code":"..."}}`.
 *    Downloading needs no account; an optional `Authorization: Bearer <token>` is sent when a token is given.
 *    (Publishing and rating are the calls that need the account token; they are not part of this class.)
 *  - Errors come as `{"error":"..."}` with a 4xx/5xx status.
 */
class ExtStoreApi(origin: String, private val open: (String) -> HttpURLConnection) {

    /** Outcome of [list]. [error] is null on success. */
    data class Result(
        val items: List<ExtStoreItem>,
        val total: Int,
        val error: String?
    ) {
        val ok: Boolean get() = error == null
    }

    private val base: String = origin.trim().trimEnd('/')

    /** Message of the last failed [download], or null. */
    @Volatile
    var lastError: String? = null
        private set

    fun list(q: String, category: String, sort: String): Result {
        val url = base + "/api/extensions?q=" + enc(q.trim()) +
            "&category=" + enc(category.ifEmpty { "all" }) +
            "&sort=" + enc(sort.ifEmpty { "downloads" })
        var conn: HttpURLConnection? = null
        try {
            conn = open(url)
            prepare(conn)
            conn.requestMethod = "GET"
            conn.setRequestProperty("Accept", "application/json")
            val status = conn.responseCode
            val body = readBody(if (status in 200..299) conn.inputStream else conn.errorStream)
            val root = JSONObject(body)
            if (status !in 200..299) {
                return Result(emptyList(), 0, root.optString("error", "HTTP " + status))
            }
            val arr = root.optJSONArray("extensions")
            val items = ArrayList<ExtStoreItem>()
            if (arr != null) {
                for (i in 0 until arr.length()) {
                    val o = arr.optJSONObject(i) ?: continue
                    val id = o.optString("id", "")
                    if (id.isEmpty()) continue
                    items.add(
                        ExtStoreItem(
                            id = id,
                            name = o.optString("name", id),
                            author = o.optString("author", "anonymous"),
                            version = o.optString("version", "1.0.0"),
                            description = o.optString("description", ""),
                            downloads = o.optInt("downloads", 0),
                            rating = o.optDouble("ratingAvg", 0.0),
                            ratingCount = o.optInt("ratingCount", 0),
                            category = o.optString("category", "extension"),
                            sitePattern = o.optString("site_pattern", "*")
                        )
                    )
                }
            }
            return Result(items, root.optInt("total", items.size), null)
        } catch (e: IOException) {
            return Result(emptyList(), 0, e.message ?: "Network error")
        } catch (e: JSONException) {
            return Result(emptyList(), 0, "Unexpected answer from the store")
        } finally {
            conn?.disconnect()
        }
    }

    /**
     * Fetches the extension [id] with its code. Returns null when it does not exist, is a shared theme (no
     * code), the answer is malformed or the request fails; [lastError] then says why. The result is not saved:
     * hand it to [ExtensionStore.installOrUpdate].
     */
    fun download(id: String, token: String?): Pext? {
        lastError = null
        if (id.isBlank()) {
            lastError = "Missing id"
            return null
        }
        var conn: HttpURLConnection? = null
        try {
            conn = open(base + "/api/extensions")
            prepare(conn)
            conn.requestMethod = "POST"
            conn.doOutput = true
            conn.setRequestProperty("Content-Type", "application/json; charset=utf-8")
            conn.setRequestProperty("Accept", "application/json")
            if (token != null && token.isNotBlank()) {
                conn.setRequestProperty("Authorization", "Bearer " + token.trim())
            }
            val payload = JSONObject()
            payload.put("action", "download")
            payload.put("id", id.trim())
            val bytes = payload.toString().toByteArray(StandardCharsets.UTF_8)
            conn.setFixedLengthStreamingMode(bytes.size)
            val out = conn.outputStream
            try {
                out.write(bytes)
                out.flush()
            } finally {
                out.close()
            }
            val status = conn.responseCode
            val body = readBody(if (status in 200..299) conn.inputStream else conn.errorStream)
            val root = JSONObject(body)
            if (status !in 200..299) {
                lastError = root.optString("error", "HTTP " + status)
                return null
            }
            val ext = root.optJSONObject("extension")
            if (ext == null) {
                lastError = "Unexpected answer from the store"
                return null
            }
            if (ext.optString("category", "extension") == "theme") {
                lastError = "This item is a shared theme, not an extension"
                return null
            }
            val js = ext.optString("js_code", "")
            val css = ext.optString("css_code", "")
            if (js.isBlank() && css.isBlank()) {
                lastError = "The extension has no code"
                return null
            }
            val cleanId = PextCodec.sanitizeId(ext.optString("id", id))
            if (cleanId.isEmpty()) {
                lastError = "The extension has no usable id"
                return null
            }
            val pattern = ext.optString("site_pattern", "*").ifBlank { "*" }
            val name = ext.optString("name", "").ifEmpty { cleanId }
            return Pext(
                id = cleanId,
                name = name,
                version = ext.optString("version", "").ifEmpty { "1.0.0" },
                author = ext.optString("author", "").ifEmpty { "local" },
                description = ext.optString("description", ""),
                sitePattern = pattern,
                jsCode = js,
                cssCode = css,
                global = pattern == "*",
                enabled = true,
                installedAt = ""
            )
        } catch (e: IOException) {
            lastError = e.message ?: "Network error"
            return null
        } catch (e: JSONException) {
            lastError = "Unexpected answer from the store"
            return null
        } finally {
            conn?.disconnect()
        }
    }

    private fun prepare(conn: HttpURLConnection) {
        if (conn.connectTimeout == 0) conn.connectTimeout = 20000
        if (conn.readTimeout == 0) conn.readTimeout = 30000
        conn.useCaches = false
    }

    private fun enc(s: String): String = URLEncoder.encode(s, "UTF-8")

    private fun readBody(stream: InputStream?): String {
        if (stream == null) return "{}"
        val text = stream.use { input ->
            val out = ByteArrayOutputStream(8192)
            val buf = ByteArray(8192)
            var total = 0
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                total += n
                if (total > MAX_BODY_BYTES) throw IOException("Answer from the store is too large")
                out.write(buf, 0, n)
            }
            String(out.toByteArray(), StandardCharsets.UTF_8)
        }
        return if (text.isBlank()) "{}" else text
    }

    private companion object {
        const val MAX_BODY_BYTES = 8 * 1024 * 1024
    }
}
