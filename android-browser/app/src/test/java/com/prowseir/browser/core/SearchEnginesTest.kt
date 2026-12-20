// Prowseir for Android — tests for the search engines. by roman a. s. arco
package com.prowseir.browser.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SearchEnginesTest {
    @Test
    fun searchUrlsMatchDesktop() {
        assertEquals("https://duckduckgo.com/?q=cats", SearchEngine.DDG.searchUrl("cats"))
        assertEquals("https://en.wikipedia.org/w/index.php?search=cats", SearchEngine.WIKIPEDIA.searchUrl("cats"))
        assertEquals("https://scholar.google.com/scholar?q=cats", SearchEngine.SCHOLAR.searchUrl("cats"))
        assertEquals("https://search.brave.com/search?q=cats", SearchEngine.BRAVE.searchUrl("cats"))
        assertEquals("https://www.startpage.com/sp/search?query=cats", SearchEngine.STARTPAGE.searchUrl("cats"))
    }

    @Test
    fun keysAndLabels() {
        val keys = SearchEngine.values().map { it.key }
        assertEquals(listOf("ddg", "wikipedia", "scholar", "brave", "startpage"), keys)
        assertEquals(keys.size, keys.toSet().size)
        for (e in SearchEngine.values()) assertTrue(e.label.isNotEmpty())
    }

    @Test
    fun fromKeyRoundTripsAndFallsBackToDdg() {
        for (e in SearchEngine.values()) assertEquals(e, SearchEngine.fromKey(e.key))
        assertEquals(SearchEngine.WIKIPEDIA, SearchEngine.fromKey("wiki"))
        assertEquals(SearchEngine.BRAVE, SearchEngine.fromKey("  Brave "))
        assertEquals(SearchEngine.DDG, SearchEngine.fromKey(""))
        assertEquals(SearchEngine.DDG, SearchEngine.fromKey("google"))
    }

    @Test
    fun encodingMatchesDesktopUrlEncode() {
        assertEquals("a%20b", SearchEngine.urlEncode("a b"))
        assertEquals("what%20is%201.5", SearchEngine.urlEncode("what is 1.5"))
        assertEquals("c%2B%2B", SearchEngine.urlEncode("c++"))
        assertEquals("100%25", SearchEngine.urlEncode("100%"))
        assertEquals("a%26b%3Dc", SearchEngine.urlEncode("a&b=c"))
        assertEquals("a-b_c.d~e", SearchEngine.urlEncode("a-b_c.d~e"))
        assertEquals("%C3%A4%C3%B6", SearchEngine.urlEncode("\u00e4\u00f6"))
        assertEquals("%E6%97%A5%E6%9C%AC", SearchEngine.urlEncode("\u65e5\u672c"))
        assertEquals("%F0%9F%98%80", SearchEngine.urlEncode("\uD83D\uDE00"))
        assertEquals("", SearchEngine.urlEncode(""))
        assertEquals("%0A%22%27%3C%3E", SearchEngine.urlEncode("\n\"'<>"))
    }

    @Test
    fun searchUrlEncodesTheQuery() {
        assertEquals("https://duckduckgo.com/?q=what%20is%201.5", SearchEngine.DDG.searchUrl("what is 1.5"))
        assertEquals("https://duckduckgo.com/?q=a%26b%3Dc%23d", SearchEngine.DDG.searchUrl("a&b=c#d"))
        assertEquals("https://duckduckgo.com/?q=javascript%3Aalert%281%29", SearchEngine.DDG.searchUrl("javascript:alert(1)"))
    }

    @Test
    fun suggestUrls() {
        assertEquals("https://duckduckgo.com/ac/?type=list&q=rust%20book", SearchEngine.DDG.suggestUrl("rust book"))
        assertEquals(
            "https://en.wikipedia.org/w/api.php?action=opensearch&limit=8&namespace=0&format=json&search=ada",
            SearchEngine.WIKIPEDIA.suggestUrl("ada")
        )
        assertEquals("https://search.brave.com/api/suggest?q=ada", SearchEngine.BRAVE.suggestUrl("ada"))
        assertNull(SearchEngine.SCHOLAR.suggestUrl("ada"))
        assertNull(SearchEngine.STARTPAGE.suggestUrl("ada"))
    }

    @Test
    fun suggestUrlIgnoresBlankAndHugeInput() {
        for (e in SearchEngine.values()) {
            assertNull(e.suggestUrl(""))
            assertNull(e.suggestUrl("   "))
            assertNull(e.suggestUrl("x".repeat(300)))
        }
        assertNotNull(SearchEngine.DDG.suggestUrl("  trim me  "))
        assertEquals("https://duckduckgo.com/ac/?type=list&q=trim%20me", SearchEngine.DDG.suggestUrl("  trim me  "))
    }
}
