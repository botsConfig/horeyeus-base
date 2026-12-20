// Prowseir for Android — saved sign-ins: the list, the "never save here" sites and their JSON form.
// Pure logic; Vault.kt encrypts and stores it. by roman a. s. arco
package com.prowseir.browser.data

import org.json.JSONArray
import org.json.JSONObject
import java.net.IDN

data class Login(val id: Long, val origin: String, val username: String, val password: String, val created: Long, val used: Long) {
    /** `example.com` or `example.com:8443`, for display. */
    val host: String get() = origin.substringAfter("://")
    val secure: Boolean get() = origin.startsWith("https://")
}

class LoginBook {
    private val items = ArrayList<Login>()
    private val never = LinkedHashSet<String>()
    private var nextId = 1L

    val size: Int get() = items.size

    /** Sorted by site (ignoring a leading www.), then user name. */
    fun all(): List<Login> = items.sortedWith(compareBy({ it.host.removePrefix("www.") }, { it.username.lowercase() }))

    fun search(query: String): List<Login> {
        val q = query.trim().lowercase()
        if (q.isEmpty()) return all()
        return all().filter { it.host.contains(q) || it.username.lowercase().contains(q) }
    }

    /** Sign-ins saved for exactly this origin, most recently used first. */
    fun forOrigin(origin: String): List<Login> = items.filter { it.origin == origin }.sortedByDescending { it.used }

    fun find(origin: String, username: String): Login? = items.firstOrNull { it.origin == origin && it.username == username }
    fun get(id: Long): Login? = items.firstOrNull { it.id == id }

    /** Adds a sign-in, or replaces the password of the one with the same site and user name. */
    fun save(origin: String, username: String, password: String, now: Long): Login {
        val i = items.indexOfFirst { it.origin == origin && it.username == username }
        val login = if (i >= 0) items[i].copy(password = password, used = now) else Login(nextId++, origin, username, password, now, now)
        if (i >= 0) items[i] = login else items.add(login)
        return login
    }

    /** Edits a sign-in in place. Another entry that ends up with the same site and user name is replaced. */
    fun update(id: Long, origin: String, username: String, password: String): Login? {
        val i = items.indexOfFirst { it.id == id }
        if (i < 0) return null
        val login = items[i].copy(origin = origin, username = username, password = password)
        items[i] = login
        items.removeAll { it.id != id && it.origin == origin && it.username == username }
        return login
    }

    fun touch(id: Long, now: Long) {
        val i = items.indexOfFirst { it.id == id }
        if (i >= 0) items[i] = items[i].copy(used = now)
    }

    fun remove(id: Long): Boolean = items.removeAll { it.id == id }

    fun isNever(origin: String): Boolean = origin in never
    fun neverList(): List<String> = never.toList()
    fun setNever(origin: String, on: Boolean) { if (on) never.add(origin) else never.remove(origin) }

    fun toJson(): String {
        val arr = JSONArray()
        for (l in items) arr.put(JSONObject().put("id", l.id).put("o", l.origin).put("u", l.username).put("p", l.password)
            .put("c", l.created).put("l", l.used))
        return JSONObject().put("v", 1).put("next", nextId).put("logins", arr).put("never", JSONArray(never.toList())).toString()
    }

    companion object {
        const val MAX_FIELD = 512

        /** Reads what `toJson` wrote. Entries that are damaged or not for a web origin are skipped. */
        fun fromJson(text: String): LoginBook {
            val book = LoginBook()
            val root = JSONObject(text)
            val arr = root.optJSONArray("logins") ?: JSONArray()
            var top = 0L
            for (i in 0 until arr.length()) {
                val o = arr.optJSONObject(i) ?: continue
                val origin = originOf(o.optString("o")) ?: continue
                val id = o.optLong("id", 0)
                val password = o.optString("p")
                if (id <= 0 || password.isEmpty() || book.items.any { it.id == id }) continue
                book.items.add(Login(id, origin, o.optString("u"), password, o.optLong("c", 0), o.optLong("l", 0)))
                if (id > top) top = id
            }
            val nv = root.optJSONArray("never") ?: JSONArray()
            for (i in 0 until nv.length()) originOf(nv.optString(i))?.let { book.never.add(it) }
            book.nextId = maxOf(root.optLong("next", 1), top + 1)
            return book
        }

        /**
         * The web origin of an address in the form browsers report it (`location.origin`): scheme, lower-case
         * ASCII host, and the port only when it is not the scheme's default. A bare `example.com` counts as https.
         * Null for anything that is not an http(s) address with a valid host.
         */
        fun originOf(address: String): String? {
            var s = address.trim()
            if (s.isEmpty() || s.length > 2048) return null
            val scheme: String
            val low = s.lowercase()
            when {
                low.startsWith("https://") -> { scheme = "https"; s = s.substring(8) }
                low.startsWith("http://") -> { scheme = "http"; s = s.substring(7) }
                s.contains("://") -> return null
                else -> scheme = "https"
            }
            var end = s.length
            for (c in charArrayOf('/', '?', '#', '\\')) { val i = s.indexOf(c); if (i in 0 until end) end = i }
            var authority = s.substring(0, end)
            val at = authority.lastIndexOf('@')
            if (at >= 0) authority = authority.substring(at + 1)
            var host = authority
            var port = -1
            if (authority.startsWith("[")) {
                val close = authority.indexOf(']')
                if (close < 0) return null
                host = authority.substring(0, close + 1)
                val rest = authority.substring(close + 1)
                if (rest.isNotEmpty()) { if (!rest.startsWith(":")) return null; port = parsePort(rest.substring(1)) ?: return null }
                if (host.length < 4 || !host.substring(1, host.length - 1).all { it.isLetterOrDigit() || it == ':' || it == '.' }) return null
                host = host.lowercase()
            } else {
                val colon = authority.lastIndexOf(':')
                if (colon >= 0) { host = authority.substring(0, colon); port = parsePort(authority.substring(colon + 1)) ?: return null }
                host = try { IDN.toASCII(host.trimEnd('.'), IDN.ALLOW_UNASSIGNED).lowercase() } catch (e: Exception) { return null }
                if (host.isEmpty() || host.length > 253 || host.startsWith(".") || host.contains("..")) return null
                if (!host.all { it in 'a'..'z' || it in '0'..'9' || it == '-' || it == '.' || it == '_' }) return null
            }
            if ((scheme == "https" && port == 443) || (scheme == "http" && port == 80)) port = -1
            return if (port >= 0) "$scheme://$host:$port" else "$scheme://$host"
        }

        private fun parsePort(s: String): Int? {
            if (s.isEmpty()) return -1
            if (s.length > 5 || !s.all { it in '0'..'9' }) return null
            val n = s.toInt()
            return if (n in 1..65535) n else null
        }
    }
}
