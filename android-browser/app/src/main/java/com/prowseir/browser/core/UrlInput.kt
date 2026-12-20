// Prowseir for Android — address-bar routing: typed text becomes a page or a search (pure JVM). by roman a. s. arco
package com.prowseir.browser.core

import java.util.Locale

/**
 * The desktop address-bar rules (navigation.hpp normalize_browser_input), for Android.
 *
 *  - an explicit http(s) address with a valid host is kept as typed
 *  - bare hosts, host:port, localhost and IPv4/IPv6 literals get https:// (http:// for localhost,
 *    127.0.0.1 and [::1], like desktop)
 *  - anything with spaces or odd characters, or without a valid dotted host, is a search
 *  - javascript:, data:, file:, intent:, content:, view-source: and every other scheme typed into the bar
 *    are searched, never navigated
 *  - "?w", "?s", "?b", "?ddg", "?sp" followed by a space search one specific engine
 *
 * Two things are passed through untouched for the app to handle itself: "about:blank" and the
 * browser's own pages ("prowseir://..." and "horeyeus://..."). Empty input gives "about:blank".
 */
object UrlInput {
    const val BLANK = "about:blank"

    private val SHORTCUTS: List<Pair<String, SearchEngine>> = listOf(
        Pair("?w", SearchEngine.WIKIPEDIA),
        Pair("?s", SearchEngine.SCHOLAR),
        Pair("?b", SearchEngine.BRAVE),
        Pair("?ddg", SearchEngine.DDG),
        Pair("?sp", SearchEngine.STARTPAGE)
    )

    private val WEB_ADDRESS = Regex(
        """^(https?)://(\[[0-9a-fA-F:.]+\]|[\p{L}\p{N}.\-]+)(?::([0-9]{1,5}))?([^\s\\]*)$""",
        RegexOption.IGNORE_CASE
    )

    fun toUrl(input: String, engine: SearchEngine): String {
        val s = input.trim()
        if (s.isEmpty()) return BLANK
        val lower = s.lowercase(Locale.ROOT)

        if (lower == BLANK) return BLANK
        if (lower.startsWith("prowseir://") || lower.startsWith("horeyeus://")) return s

        for (sc in SHORTCUTS) {
            val key = sc.first
            if (s.length > key.length && s.regionMatches(0, key, 0, key.length, ignoreCase = true) &&
                isSpace(s[key.length])
            ) {
                val q = s.substring(key.length).trim()
                if (q.isNotEmpty()) return sc.second.searchUrl(q)
            }
        }

        if (lower.startsWith("http://") || lower.startsWith("https://")) {
            return if (hasForbidden(s) || !isValidWebAddress(s)) engine.searchUrl(s) else s
        }

        // host[:port] up to the first / ? #
        var end = lower.length
        for (i in lower.indices) {
            val c = lower[i]
            if (c == '/' || c == '?' || c == '#') {
                end = i
                break
            }
        }
        var host = lower.substring(0, end)
        if (host.isEmpty()) return engine.searchUrl(s)

        var validPort = true
        val colon = host.lastIndexOf(':')
        val bracketed = host.startsWith("[") && host.indexOf(']') >= 0
        if (colon >= 0 && (!bracketed || colon > host.indexOf(']'))) {
            validPort = isPort(host.substring(colon + 1))
            host = host.substring(0, colon)
        }
        val local = host == "localhost" || host == "[::1]" || host == "127.0.0.1"
        if (validPort && !hasForbidden(s) && (local || isIpv6Host(host) || isDomain(host))) {
            return (if (local) "http://" else "https://") + s
        }
        // Unknown protocols (including javascript:/data:/file:) are search text, never executable URLs.
        return engine.searchUrl(s)
    }

    /** True for http:// and https:// addresses (any letter case). */
    fun isHttp(url: String): Boolean {
        return url.regionMatches(0, "http://", 0, 7, ignoreCase = true) ||
            url.regionMatches(0, "https://", 0, 8, ignoreCase = true)
    }

    /** The host of [url] (lower case, no user info, no port; IPv6 keeps its brackets), "" when there is none. */
    fun hostOf(url: String): String {
        val auth = authorityOf(url) ?: return ""
        return stripPort(dropUserInfo(auth)).lowercase(Locale.ROOT)
    }

    /**
     * What the address bar shows when it is not being edited: the host without "www." (with its port)
     * and the rest (path and query, no fragment; a bare "/" is empty). A URL without "://" comes back whole.
     */
    fun splitForDisplay(url: String): Pair<String, String> {
        val auth = authorityOf(url) ?: return Pair(url, "")
        val schemeEnd = url.indexOf("://") + 3
        var host = dropUserInfo(auth).lowercase(Locale.ROOT)
        if (host.startsWith("www.") && host.length > 4) host = host.substring(4)
        var rest = url.substring(schemeEnd + auth.length)
        val hash = rest.indexOf('#')
        if (hash >= 0) rest = rest.substring(0, hash)
        if (rest == "/") rest = ""
        return Pair(host, rest)
    }

    // ---- helpers -------------------------------------------------------------------------------

    /** The authority part of "scheme://authority/..." or null when [url] has no such form. */
    private fun authorityOf(url: String): String? {
        val i = url.indexOf("://")
        if (i < 1 || i > 24) return null
        for (k in 0 until i) {
            val c = url[k]
            if (!(c.isLetterOrDigit() || c == '+' || c == '-' || c == '.')) return null
        }
        val start = i + 3
        var end = url.length
        for (k in start until url.length) {
            val c = url[k]
            if (c == '/' || c == '?' || c == '#') {
                end = k
                break
            }
        }
        return url.substring(start, end)
    }

    private fun dropUserInfo(authority: String): String {
        val at = authority.lastIndexOf('@')
        return if (at >= 0) authority.substring(at + 1) else authority
    }

    private fun stripPort(hostPort: String): String {
        if (hostPort.startsWith("[")) {
            val close = hostPort.indexOf(']')
            return if (close >= 0) hostPort.substring(0, close + 1) else hostPort
        }
        val colon = hostPort.lastIndexOf(':')
        if (colon < 0) return hostPort
        val tail = hostPort.substring(colon + 1)
        for (ch in tail) {
            if (ch < '0' || ch > '9') return hostPort
        }
        return hostPort.substring(0, colon)
    }

    private fun isSpace(c: Char): Boolean = c.isWhitespace() || Character.isSpaceChar(c)

    /** Whitespace (also Unicode spaces), control characters, quotes, angle brackets, backslash. */
    private fun hasForbidden(s: String): Boolean {
        for (c in s) {
            if (isSpace(c) || Character.isISOControl(c) || c == '<' || c == '>' || c == '"' || c == '\'' || c == '\\') {
                return true
            }
        }
        return false
    }

    private fun isPort(p: String): Boolean {
        if (p.isEmpty() || p.length > 5) return false
        for (c in p) {
            if (c < '0' || c > '9') return false
        }
        val n = p.toInt()
        return n in 1..65535
    }

    private fun isValidWebAddress(s: String): Boolean {
        val m = WEB_ADDRESS.matchEntire(s) ?: return false
        val host = m.groupValues[2].lowercase(Locale.ROOT)
        val port = m.groupValues[3]
        val path = m.groupValues[4]
        if (port.isNotEmpty() && !isPort(port)) return false
        if (host.startsWith("[")) {
            if (!isIpv6Host(host)) return false
        } else if (host != "localhost" && !isDomain(host)) {
            return false
        }
        if (path.isNotEmpty() && path[0] != '/' && path[0] != '?' && path[0] != '#') return false
        return true
    }

    /** A dotted host name: valid labels, no trailing dot, and a last label that is not all digits unless it is an IPv4 address. */
    private fun isDomain(host: String): Boolean {
        if (host.isEmpty() || host.length > 253 || host.indexOf('.') < 0 || host.endsWith(".")) return false
        val labels = host.split('.')
        for (label in labels) {
            if (label.isEmpty() || label.length > 63 || label.startsWith("-") || label.endsWith("-")) return false
            var i = 0
            while (i < label.length) {
                val cp = label.codePointAt(i)
                val ok = cp == '-'.code || (cp < 128 && (cp >= '0'.code && cp <= '9'.code ||
                    cp >= 'a'.code && cp <= 'z'.code || cp >= 'A'.code && cp <= 'Z'.code)) ||
                    (cp >= 128 && Character.isLetterOrDigit(cp))
                if (!ok) return false
                i += Character.charCount(cp)
            }
        }
        val last = labels[labels.size - 1]
        if (isAllDigits(last)) return isIpv4(host)
        return true
    }

    private fun isAllDigits(s: String): Boolean {
        if (s.isEmpty()) return false
        for (c in s) {
            if (c < '0' || c > '9') return false
        }
        return true
    }

    private fun isIpv4(s: String): Boolean {
        val parts = s.split('.')
        if (parts.size != 4) return false
        for (p in parts) {
            if (p.isEmpty() || p.length > 3 || !isAllDigits(p)) return false
            if (p.toInt() > 255) return false
        }
        return true
    }

    /** "[...]" with a valid IPv6 address inside (compressed "::" at most once, an IPv4 tail allowed). */
    private fun isIpv6Host(host: String): Boolean {
        if (host.length < 4 || host[0] != '[' || host[host.length - 1] != ']') return false
        val a = host.substring(1, host.length - 1)
        val comp = a.indexOf("::")
        if (comp >= 0 && a.indexOf("::", comp + 2) >= 0) return false
        if (a.indexOf(":::") >= 0) return false
        val head: String
        val tail: String
        if (comp >= 0) {
            head = a.substring(0, comp)
            tail = a.substring(comp + 2)
        } else {
            head = a
            tail = ""
        }
        val headGroups = ipv6Groups(head, comp < 0) ?: return false
        val tailGroups = if (comp >= 0) (ipv6Groups(tail, true) ?: return false) else 0
        val total = headGroups + tailGroups
        return if (comp < 0) total == 8 else total <= 7
    }

    /** Counts the groups of one side of an IPv6 address, null when invalid. [lastSide] may end in an IPv4 address. */
    private fun ipv6Groups(side: String, lastSide: Boolean): Int? {
        if (side.isEmpty()) return 0
        val groups = side.split(':')
        var count = 0
        for (i in groups.indices) {
            val g = groups[i]
            if (g.isEmpty()) return null
            if (g.indexOf('.') >= 0) {
                if (!lastSide || i != groups.size - 1 || !isIpv4Strict(g)) return null
                count += 2
            } else {
                if (g.length > 4) return null
                for (c in g) {
                    val hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')
                    if (!hex) return null
                }
                count += 1
            }
        }
        return count
    }

    /** Dotted quad without leading zeros (as desktop requires inside IPv6). */
    private fun isIpv4Strict(s: String): Boolean {
        val parts = s.split('.')
        if (parts.size != 4) return false
        for (p in parts) {
            if (p.isEmpty() || p.length > 3 || !isAllDigits(p)) return false
            if (p.length > 1 && p[0] == '0') return false
            if (p.toInt() > 255) return false
        }
        return true
    }
}
