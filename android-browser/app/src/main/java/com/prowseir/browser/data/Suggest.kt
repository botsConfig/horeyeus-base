// Prowseir for Android — address-bar suggestion ranking (history, bookmarks, searches), pure JVM. by roman a. s. arco
package com.prowseir.browser.data

import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale

/** What a suggestion row is: a visited page, a bookmark, or a search phrase (past or from the engine). */
enum class Kind { HISTORY, BOOKMARK, SEARCH }

/**
 * One candidate or result row. A SEARCH row has the search words in [title] and an empty [url].
 * [visits] and [lastVisitMs] feed the ordering (0 when unknown).
 */
data class SuggestEntry(
    val url: String,
    val title: String,
    val visits: Int,
    val lastVisitMs: Long,
    val kind: Kind
)

/**
 * The desktop ranking (history_suggest.hpp suggest_combined), one rule for every kind:
 *   needle = typed text, trimmed, whitespace collapsed, lower-case (over 256 characters: nothing).
 *   rank   = 3 when the text starts with the needle, 2 when it occurs at the start of a word (the
 *            character before is not a letter or digit), 1 when it occurs anywhere, 0 when it does not.
 *   page / bookmark: the better of rank(title, needle) and rank(address without scheme and "www.", needle
 *            without scheme and "www."). So a host that starts with the needle beats a substring.
 *   past search: rank(words, needle); the exact typed search is never repeated back.
 *   engine suggestion: rank(words, needle), at least 1 (engines also correct typos).
 *   Order: rank first; at the same rank past searches, then pages, then bookmarks, then engine
 *   suggestions; then the busier and more recent first (visits weighted by how recent). Engine
 *   suggestions keep the engine's own order.
 *   Cap: [limit] rows (8). On the first pass a kind is taken 3 / 4 / 3 / 4 times (scaled to the limit),
 *   rows left over are then filled from what was skipped, best first.
 * Pages and bookmarks are one list de-duplicated by address ignoring scheme, "www." and a trailing slash
 * (visits add up, a bookmark stays a bookmark). Only http(s) pages are suggested. Nothing here talks to
 * the network; [remote] is whatever the caller fetched.
 */
object Suggest {
    private const val MAX_QUERY = 256
    private const val MAX_URL = 2048
    private const val MAX_TITLE = 512
    private const val MAX_REMOTE = 20
    private const val MAX_REMOTE_LEN = 200
    private const val DAY_MS = 24L * 60L * 60L * 1000L

    private const val G_SEARCH = 0
    private const val G_PAGE = 1
    private const val G_BOOKMARK = 2
    private const val G_REMOTE = 3
    private val CAPS = intArrayOf(3, 4, 3, 4)

    private class Cand(
        val entry: SuggestEntry,
        val rank: Int,
        val group: Int,
        val frecency: Double,
        val order: Int
    )

    private class Page(
        var url: String,
        var title: String,
        var visits: Int,
        var last: Long,
        var bookmark: Boolean
    )

    fun rank(query: String, local: List<SuggestEntry>, remote: List<String>, nowMs: Long, limit: Int = 8): List<SuggestEntry> {
        val max = if (limit > 1000) 1000 else limit
        val needle = normalize(query)
        if (needle.isEmpty() || needle.length > MAX_QUERY || max <= 0) return emptyList()
        val urlNeedle = urlKey(needle)

        val cands = ArrayList<Cand>()
        var order = 0

        // Pages and bookmarks, merged by address.
        val pages = LinkedHashMap<String, Page>()
        // Past searches, merged by lower-case words.
        val searches = LinkedHashMap<String, Page>()
        for (e in local) {
            when (e.kind) {
                Kind.SEARCH -> {
                    val words = collapse(e.title)
                    if (words.isEmpty() || words.length > MAX_REMOTE_LEN) continue
                    val key = words.lowercase(Locale.ROOT)
                    val p = searches[key]
                    if (p == null) {
                        searches[key] = Page("", words, maxOf(e.visits, 1), e.lastVisitMs, false)
                    } else {
                        p.visits += maxOf(e.visits, 1)
                        if (e.lastVisitMs >= p.last) {
                            p.last = e.lastVisitMs
                            p.title = words
                        }
                    }
                }
                Kind.HISTORY, Kind.BOOKMARK -> {
                    val url = e.url.trim()
                    if (!isWeb(url) || url.length > MAX_URL || e.title.length > MAX_TITLE) continue
                    val key = pageKey(url)
                    if (key.isEmpty()) continue
                    val isBm = e.kind == Kind.BOOKMARK
                    val p = pages[key]
                    if (p == null) {
                        pages[key] = Page(url, e.title.trim(), maxOf(e.visits, 0), e.lastVisitMs, isBm)
                    } else {
                        p.visits += maxOf(e.visits, 0)
                        if (e.lastVisitMs > p.last) {
                            p.last = e.lastVisitMs
                            p.url = url
                        }
                        if (p.title.isEmpty() || (isBm && e.title.isNotBlank())) p.title = e.title.trim()
                        if (isBm) p.bookmark = true
                    }
                }
            }
        }

        val seenSearch = HashSet<String>()
        for ((key, p) in searches) {
            seenSearch.add(key)
            if (key == needle) continue  // the typed search is not repeated back
            val r = rankOf(key, needle)
            if (r == 0) continue
            cands.add(Cand(SuggestEntry("", p.title, p.visits, p.last, Kind.SEARCH), r, G_SEARCH, frecency(p.visits, p.last, nowMs), order++))
        }
        for ((_, p) in pages) {
            val r = maxOf(
                rankOf(p.title.lowercase(Locale.ROOT), needle),
                if (urlNeedle.isEmpty()) 0 else rankOf(urlKey(p.url), urlNeedle)
            )
            if (r == 0) continue
            val kind = if (p.bookmark) Kind.BOOKMARK else Kind.HISTORY
            val group = if (p.bookmark) G_BOOKMARK else G_PAGE
            cands.add(Cand(SuggestEntry(p.url, p.title, p.visits, p.last, kind), r, group, frecency(p.visits, p.last, nowMs), order++))
        }
        for (raw in remote) {
            val words = collapse(raw)
            if (words.isEmpty() || words.length > MAX_REMOTE_LEN) continue
            val key = words.lowercase(Locale.ROOT)
            if (key == needle || !seenSearch.add(key)) continue
            val r = maxOf(1, rankOf(key, needle))
            cands.add(Cand(SuggestEntry("", words, 0, 0L, Kind.SEARCH), r, G_REMOTE, 0.0, order++))
        }
        if (cands.isEmpty()) return emptyList()

        val sorted = cands.sortedWith(Comparator<Cand> { a, b ->
            if (a.rank != b.rank) return@Comparator b.rank - a.rank
            if (a.group != b.group) return@Comparator a.group - b.group
            val f = b.frecency.compareTo(a.frecency)
            if (f != 0) return@Comparator f
            val t = b.entry.lastVisitMs.compareTo(a.entry.lastVisitMs)
            if (t != 0) return@Comparator t
            a.order - b.order
        })

        val taken = IntArray(4)
        val pick = BooleanArray(sorted.size)
        var used = 0
        for (i in sorted.indices) {
            if (used >= max) break
            val g = sorted[i].group
            val cap = maxOf(1, (CAPS[g] * max + 7) / 8)
            if (taken[g] >= cap) continue
            taken[g]++
            pick[i] = true
            used++
        }
        for (i in sorted.indices) {
            if (used >= max) break
            if (!pick[i]) {
                pick[i] = true
                used++
            }
        }
        val out = ArrayList<SuggestEntry>(used)
        for (i in sorted.indices) {
            if (pick[i]) out.add(sorted[i].entry)
        }
        return out
    }

    /**
     * Reads an engine's suggestion answer: OpenSearch ["query",["a","b",...],...] (DuckDuckGo with
     * type=list, Wikipedia, Brave), a plain ["a","b"] list, or [{"phrase":"a"},...] (DuckDuckGo's
     * default). Anything else gives an empty list. Entries are cleaned, de-duplicated and capped.
     */
    fun parseRemote(body: String): List<String> {
        val text = body.trim().trimStart('\uFEFF')
        if (text.isEmpty() || text[0] != '[') return emptyList()
        val out = ArrayList<String>()
        val seen = HashSet<String>()
        try {
            val arr = JSONArray(text)
            var list: JSONArray = arr
            if (arr.length() >= 2 && arr.opt(0) is String && arr.opt(1) is JSONArray) {
                list = arr.getJSONArray(1)
            }
            for (i in 0 until list.length()) {
                val v: Any? = list.opt(i)
                val raw: String? = when (v) {
                    is String -> v
                    is JSONObject -> if (v.has("phrase")) v.optString("phrase", "") else null
                    else -> null
                }
                if (raw == null) continue
                val s = collapse(raw)
                if (s.isEmpty() || s.length > MAX_REMOTE_LEN) continue
                if (!seen.add(s.lowercase(Locale.ROOT))) continue
                out.add(s)
                if (out.size >= MAX_REMOTE) break
            }
        } catch (e: Exception) {
            return emptyList()
        }
        return out
    }

    // ---- helpers -------------------------------------------------------------------------------

    private fun isWeb(url: String): Boolean {
        return url.regionMatches(0, "https://", 0, 8, ignoreCase = true) ||
            url.regionMatches(0, "http://", 0, 7, ignoreCase = true)
    }

    /** Trimmed, whitespace collapsed, control characters dropped. */
    private fun collapse(s: String): String {
        val b = StringBuilder(s.length)
        var space = false
        for (c in s) {
            if (c.isWhitespace() || Character.isSpaceChar(c) || Character.isISOControl(c)) {
                space = b.isNotEmpty()
                continue
            }
            if (space) {
                b.append(' ')
                space = false
            }
            b.append(c)
        }
        return b.toString()
    }

    private fun normalize(typed: String): String = collapse(typed).lowercase(Locale.ROOT)

    /** "https://www.Example.org/a" -> "example.org/a": what the user would type. */
    private fun urlKey(s: String): String {
        var k = s.trim().lowercase(Locale.ROOT)
        if (k.startsWith("https://")) k = k.substring(8)
        else if (k.startsWith("http://")) k = k.substring(7)
        if (k.startsWith("www.")) k = k.substring(4)
        return k
    }

    /** The de-duplication key of a page address: [urlKey] without a trailing slash. */
    private fun pageKey(url: String): String = urlKey(url).trimEnd('/')

    /** 3 = starts with, 2 = starts a word, 1 = contains, 0 = no match. */
    private fun rankOf(hay: String, needle: String): Int {
        if (needle.isEmpty()) return 0
        var p = hay.indexOf(needle)
        if (p < 0) return 0
        if (p == 0) return 3
        while (p >= 0) {
            if (!Character.isLetterOrDigit(hay.codePointBefore(p))) return 2
            p = hay.indexOf(needle, p + 1)
        }
        return 1
    }

    /** Visits weighted by how recent the last one was (busier and more recent = higher). */
    private fun frecency(visits: Int, last: Long, now: Long): Double {
        val weight: Double = if (last <= 0L) {
            10.0
        } else {
            val days = maxOf(0L, now - last) / DAY_MS
            if (days < 1L) 100.0 else if (days < 4L) 80.0 else if (days < 14L) 60.0 else if (days < 31L) 40.0 else if (days < 90L) 20.0 else 10.0
        }
        return weight * (1.0 + Math.log(maxOf(visits, 1).toDouble()))
    }
}
