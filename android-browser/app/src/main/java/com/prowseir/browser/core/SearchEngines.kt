// Prowseir for Android — the search engines and their URLs, same as the desktop browser (pure JVM). by roman a. s. arco
package com.prowseir.browser.core

import java.util.Locale

/**
 * The engines the desktop browser offers. [searchUrl] is identical to the desktop config
 * (config.hpp search_url_for with url_encode).
 */
enum class SearchEngine(val key: String, val label: String) {
    DDG("ddg", "DuckDuckGo"),
    WIKIPEDIA("wikipedia", "Wikipedia"),
    SCHOLAR("scholar", "Google Scholar"),
    BRAVE("brave", "Brave Search"),
    STARTPAGE("startpage", "Startpage");

    /** The results page for [query] (any text; it is percent-encoded here). */
    fun searchUrl(query: String): String {
        val q = urlEncode(query)
        return when (this) {
            WIKIPEDIA -> "https://en.wikipedia.org/w/index.php?search=$q"
            SCHOLAR -> "https://scholar.google.com/scholar?q=$q"
            BRAVE -> "https://search.brave.com/search?q=$q"
            STARTPAGE -> "https://www.startpage.com/sp/search?query=$q"
            DDG -> "https://duckduckgo.com/?q=$q"
        }
    }

    /**
     * The engine's typing-suggestion endpoint (a JSON answer for Suggest.parseRemote), or null when the
     * engine has no public one or [query] is blank. The desktop browser never asks the network for
     * suggestions (history and bookmarks only), so a caller should make this opt-in.
     */
    fun suggestUrl(query: String): String? {
        val trimmed = query.trim()
        if (trimmed.isEmpty() || trimmed.length > 256) return null
        val q = urlEncode(trimmed)
        return when (this) {
            DDG -> "https://duckduckgo.com/ac/?type=list&q=$q"
            WIKIPEDIA -> "https://en.wikipedia.org/w/api.php?action=opensearch&limit=8&namespace=0&format=json&search=$q"
            BRAVE -> "https://search.brave.com/api/suggest?q=$q"
            SCHOLAR -> null
            STARTPAGE -> null
        }
    }

    companion object {
        /** The engine for a stored key; "wiki" is the old alias, anything unknown is DuckDuckGo (like desktop). */
        fun fromKey(key: String): SearchEngine {
            val k = key.trim().lowercase(Locale.ROOT)
            if (k == "wiki") return WIKIPEDIA
            for (e in values()) {
                if (e.key == k) return e
            }
            return DDG
        }

        /**
         * Percent-encodes UTF-8 bytes like desktop url_encode: ASCII letters, digits and - _ . ~ stay,
         * a space becomes %20, everything else %XX (upper-case hex).
         */
        fun urlEncode(raw: String): String {
            val bytes = raw.toByteArray(Charsets.UTF_8)
            val sb = StringBuilder(bytes.size * 2)
            val hexDigits = "0123456789ABCDEF"
            for (b in bytes) {
                val c = b.toInt() and 0xff
                val keep = (c >= 'a'.code && c <= 'z'.code) || (c >= 'A'.code && c <= 'Z'.code) ||
                    (c >= '0'.code && c <= '9'.code) || c == '-'.code || c == '_'.code || c == '.'.code || c == '~'.code
                if (keep) {
                    sb.append(c.toChar())
                } else {
                    sb.append('%')
                    sb.append(hexDigits[c shr 4])
                    sb.append(hexDigits[c and 15])
                }
            }
            return sb.toString()
        }
    }
}
