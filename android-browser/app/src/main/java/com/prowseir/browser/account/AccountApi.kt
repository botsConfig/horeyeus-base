// Prowseir for Android — horeyeus.com account sign-in / sign-up and sync status (JSON over the app's connection factory). by roman a. s. arco
package com.prowseir.browser.account

import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.SocketTimeoutException
import java.net.UnknownHostException
import org.json.JSONObject

/** Result of login / signup / recovery sign-in / token check. [token] is empty unless the call signed in. */
data class AccountResult(
    val ok: Boolean,
    val error: String = "",
    val token: String = "",
    val username: String = "",
    val karma: Int = 0,
    /** Plus is not part of the sign-in reply; call [AccountApi.status] to learn it. */
    val plus: Boolean = false,
    /** Only set by signup: shown once, the user must keep it. */
    val recoveryKey: String = "",
)

data class SyncItem(val kind: String, val rev: String, val size: Long, val uploaded: String)

/** GET /api/sync: whether the account has Plus, how much of the 20 MB it uses, what is stored. */
data class AccountStatus(
    val ok: Boolean,
    val error: String = "",
    val plus: Boolean = false,
    val used: Long = 0L,
    val limit: Long = 0L,
    val items: List<SyncItem> = emptyList(),
    /** True when the server answered 401: the saved token is no longer valid. */
    val signedOut: Boolean = false,
)

/** One finished HTTP exchange. status 0 = no answer (see [error]). */
internal class HttpResult(val status: Int, val body: ByteArray, val rev: String, val error: String)

/** Shared blocking HTTP helper. Never opens a connection except through the caller's factory. */
internal object Http {
    const val MAX_BODY: Int = 21 * 1024 * 1024
    const val CONNECT_TIMEOUT_MS: Int = 8000
    const val READ_TIMEOUT_MS: Int = 120000

    /** https only; plain http is allowed for a local dev server. */
    fun isSafeOrigin(origin: String): Boolean {
        if (origin.startsWith("https://")) return origin.length > 8
        return origin.startsWith("http://localhost") || origin.startsWith("http://127.0.0.1")
    }

    fun safeRev(rev: String): Boolean {
        if (rev.isEmpty() || rev.length > 128) return false
        for (c in rev) {
            val ok = (c in 'a'..'z') || (c in 'A'..'Z') || (c in '0'..'9') || c == '-' || c == '_'
            if (!ok) return false
        }
        return true
    }

    /** Plain string field from a flat JSON reply; "" when absent, not a string or not JSON. */
    fun jsonField(body: ByteArray, key: String): String {
        if (body.isEmpty() || body.size > 64 * 1024) return ""
        return try {
            val o = JSONObject(String(body, Charsets.UTF_8))
            val v = o.opt(key)
            if (v is String) v else ""
        } catch (e: Exception) {
            ""
        }
    }

    private fun readLimited(stream: InputStream?): ByteArray {
        if (stream == null) return ByteArray(0)
        return stream.use { input ->
            val out = ByteArrayOutputStream()
            val buf = ByteArray(16 * 1024)
            while (true) {
                val n = input.read(buf)
                if (n < 0) break
                out.write(buf, 0, n)
                if (out.size() > MAX_BODY) throw IOException("The answer is too large.")
            }
            out.toByteArray()
        }
    }

    fun request(
        open: (String) -> HttpURLConnection,
        url: String,
        method: String,
        token: String?,
        body: ByteArray?,
        contentType: String?,
        ifMatch: String?,
    ): HttpResult {
        var conn: HttpURLConnection? = null
        try {
            val c = open(url)
            conn = c
            c.requestMethod = method
            c.connectTimeout = CONNECT_TIMEOUT_MS
            c.readTimeout = READ_TIMEOUT_MS
            c.useCaches = false
            if (token != null && token.isNotEmpty()) c.setRequestProperty("Authorization", "Bearer " + token)
            if (body != null) {
                c.doOutput = true
                if (contentType != null) c.setRequestProperty("Content-Type", contentType)
                if (ifMatch != null && safeRev(ifMatch)) c.setRequestProperty("If-Match", "\"" + ifMatch + "\"")
                c.setFixedLengthStreamingMode(body.size)
                c.outputStream.use { it.write(body) }
            }
            val status = c.responseCode
            val data = readLimited(if (status >= 400) c.errorStream else c.inputStream)
            var rev = c.getHeaderField("X-Sync-Rev") ?: ""
            if (rev.isEmpty() && body != null) rev = jsonField(data, "rev")
            if (!safeRev(rev)) rev = ""
            var error = ""
            if (status >= 400) {
                error = jsonField(data, "message")
                if (error.isEmpty()) error = jsonField(data, "error")
            }
            return HttpResult(status, data, rev, error)
        } catch (e: UnknownHostException) {
            return HttpResult(0, ByteArray(0), "", "Can't reach horeyeus.com (offline?)")
        } catch (e: SocketTimeoutException) {
            return HttpResult(0, ByteArray(0), "", "Can't reach horeyeus.com (offline?)")
        } catch (e: java.net.ConnectException) {
            return HttpResult(0, ByteArray(0), "", "Can't reach horeyeus.com (offline?)")
        } catch (e: Exception) {
            return HttpResult(0, ByteArray(0), "", "The request failed.")
        } finally {
            try {
                conn?.disconnect()
            } catch (e: Exception) {
                // nothing to do
            }
        }
    }
}

/**
 * Account calls against horeyeus.com. Blocking: run off the UI thread. [open] makes the connection (it already
 * carries the client headers and the Tor proxy); this class sets method, auth, body and timeouts only.
 * The username/password rules are the server's own (functions/api/auth.js), checked before anything is sent.
 */
class AccountApi(origin: String, private val open: (String) -> HttpURLConnection) {
    companion object {
        private val USERNAME_RE = Regex("^[a-zA-Z0-9_-]{3,24}$")
        private val RESERVED = setOf("owner", "admin", "root", "horeyeus", "support")
        const val USERNAME_RULE = "Username must be 3-24 characters (letters, numbers, _ or - only)."
        const val SIGNUP_PASSWORD_RULE = "Password must be between 6 and 128 characters."
        const val BAD_LOGIN = "Invalid username or password."
        const val RESERVED_NAME = "That username is reserved."
        private const val OFFLINE_FALLBACK = "horeyeus.com did not answer as expected."

        /** The server accepts "name@horeyeus.com" and trims blanks. */
        fun normalizeUsername(raw: String): String {
            return raw.trim().replace(Regex("@horeyeus\\.com$", RegexOption.IGNORE_CASE), "")
        }

        /** Null when fine, else the message to show. */
        fun checkUsername(username: String): String? {
            return if (USERNAME_RE.matches(username)) null else USERNAME_RULE
        }

        /** Null when fine for sign-up, else the message to show. */
        fun checkSignup(username: String, password: String): String? {
            val u = normalizeUsername(username)
            if (!USERNAME_RE.matches(u)) return USERNAME_RULE
            if (password.length < 6 || password.length > 128) return SIGNUP_PASSWORD_RULE
            if (RESERVED.contains(u.lowercase())) return RESERVED_NAME
            return null
        }

        /** Null when fine for sign-in, else the message to show. */
        fun checkLogin(username: String, password: String): String? {
            val u = normalizeUsername(username)
            if (!USERNAME_RE.matches(u)) return USERNAME_RULE
            if (password.isEmpty() || password.length > 128) return BAD_LOGIN
            return null
        }
    }

    private val base: String = origin.trim().trimEnd('/')

    fun login(username: String, password: String): AccountResult {
        val problem = checkLogin(username, password)
        if (problem != null) return AccountResult(ok = false, error = problem)
        return postAuth(authBody("login", normalizeUsername(username), password))
    }

    fun signup(username: String, password: String): AccountResult {
        val problem = checkSignup(username, password)
        if (problem != null) return AccountResult(ok = false, error = problem)
        return postAuth(authBody("signup", normalizeUsername(username), password))
    }

    /** Sign in with the account's recovery key ("HYR-XXXXX-..."), no username needed. */
    fun recoveryLogin(recoveryKey: String): AccountResult {
        val key = recoveryKey.trim()
        if (key.isEmpty() || key.length > 128) return AccountResult(ok = false, error = "Invalid recovery key.")
        val o = JSONObject()
        o.put("action", "recovery_login")
        o.put("key", key)
        return postAuth(o)
    }

    /** Is [token] still valid? Fills username/karma when it is. */
    fun check(token: String): AccountResult {
        if (!Http.isSafeOrigin(base) || token.isEmpty()) return AccountResult(ok = false, error = "Sign in first.")
        val r = Http.request(open, "$base/api/auth", "GET", token, null, null, null)
        if (r.status == 0) return AccountResult(ok = false, error = r.error)
        return try {
            val o = JSONObject(String(r.body, Charsets.UTF_8))
            val user = o.optJSONObject("user")
            if (r.status == 200 && o.optBoolean("authenticated", false) && user != null) {
                AccountResult(ok = true, token = token, username = user.optString("username", ""), karma = user.optInt("karma", 0))
            } else {
                AccountResult(ok = false, error = "Your sign-in has expired. Sign in again.")
            }
        } catch (e: Exception) {
            AccountResult(ok = false, error = OFFLINE_FALLBACK)
        }
    }

    /** GET /api/sync: Plus flag, bytes used, limit, stored items. */
    fun status(token: String): AccountStatus {
        if (!Http.isSafeOrigin(base) || token.isEmpty()) return AccountStatus(ok = false, error = "Sign in first.", signedOut = true)
        val r = Http.request(open, "$base/api/sync", "GET", token, null, null, null)
        if (r.status == 0) return AccountStatus(ok = false, error = r.error)
        if (r.status == 401) {
            return AccountStatus(ok = false, error = if (r.error.isEmpty()) "Sign in first." else r.error, signedOut = true)
        }
        if (r.status != 200) {
            return AccountStatus(ok = false, error = if (r.error.isEmpty()) "horeyeus.com answered HTTP " + r.status + "." else r.error)
        }
        return try {
            val o = JSONObject(String(r.body, Charsets.UTF_8))
            val items = ArrayList<SyncItem>()
            val arr = o.optJSONArray("items")
            if (arr != null) {
                for (i in 0 until arr.length()) {
                    val row = arr.optJSONObject(i) ?: continue
                    items.add(SyncItem(row.optString("kind", ""), row.optString("rev", ""), row.optLong("size", 0L), row.optString("uploaded", "")))
                }
            }
            AccountStatus(ok = true, plus = o.optBoolean("plus", false), used = o.optLong("used", 0L), limit = o.optLong("limit", 0L), items = items)
        } catch (e: Exception) {
            AccountStatus(ok = false, error = OFFLINE_FALLBACK)
        }
    }

    private fun authBody(action: String, username: String, password: String): JSONObject {
        val o = JSONObject()
        o.put("action", action)
        o.put("username", username)
        o.put("password", password)
        return o
    }

    private fun postAuth(body: JSONObject): AccountResult {
        if (!Http.isSafeOrigin(base)) return AccountResult(ok = false, error = "Sign-in is not set up correctly.")
        val bytes = body.toString().toByteArray(Charsets.UTF_8)
        val r = Http.request(open, "$base/api/auth", "POST", null, bytes, "application/json; charset=utf-8", null)
        if (r.status == 0) return AccountResult(ok = false, error = r.error)
        if (r.status >= 400) {
            return AccountResult(ok = false, error = if (r.error.isEmpty()) "horeyeus.com answered HTTP " + r.status + "." else r.error)
        }
        return try {
            val o = JSONObject(String(r.body, Charsets.UTF_8))
            val token = o.optString("token", "")
            val user = o.optJSONObject("user")
            if (!o.optBoolean("ok", false) || token.isEmpty() || user == null) {
                AccountResult(ok = false, error = OFFLINE_FALLBACK)
            } else {
                AccountResult(
                    ok = true,
                    token = token,
                    username = user.optString("username", ""),
                    karma = user.optInt("karma", 0),
                    recoveryKey = o.optString("recovery_key", ""),
                )
            }
        } catch (e: Exception) {
            AccountResult(ok = false, error = OFFLINE_FALLBACK)
        }
    }
}
