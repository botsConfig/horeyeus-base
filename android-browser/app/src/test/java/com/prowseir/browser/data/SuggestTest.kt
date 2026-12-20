// Prowseir for Android — tests for the address-bar suggestion ranking (ported from the desktop suite). by roman a. s. arco
package com.prowseir.browser.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class SuggestTest {
    private val now = 1_700_000_000_000L
    private val hour = 60L * 60L * 1000L
    private val day = 24L * hour

    private fun page(url: String, visits: Int = 1, age: Long = hour, title: String = ""): SuggestEntry =
        SuggestEntry(url, title, visits, now - age, Kind.HISTORY)

    private fun bm(url: String, title: String, age: Long = 0L): SuggestEntry =
        SuggestEntry(url, title, 0, if (age == 0L) 0L else now - age, Kind.BOOKMARK)

    private fun past(q: String, visits: Int = 1, age: Long = hour): SuggestEntry =
        SuggestEntry("", q, visits, now - age, Kind.SEARCH)

    private fun rank(q: String, local: List<SuggestEntry>, remote: List<String> = emptyList(), limit: Int = 8): List<SuggestEntry> =
        Suggest.rank(q, local, remote, now, limit)

    private fun urls(l: List<SuggestEntry>): List<String> = l.map { it.url }
    private fun titles(l: List<SuggestEntry>): List<String> = l.map { it.title }

    /** The desktop "git" history from tests/test_suite.cpp. */
    private val gitHistory: List<SuggestEntry> = listOf(
        page("https://www.github.com/foo", visits = 2, age = hour),
        page("https://news.ycombinator.com/", age = 6 * hour),
        page("horeyeus://settings/"),
        page("https://docs.github.com/en/get-started", age = 5 * day),
        page("http://example.org/git-guide", age = 2 * hour),
        page("about:blank"),
        page("goudp://127.0.0.1:1/AAAA"),
        page("https://gitlab.com/", age = hour)
    )

    // ---- history (suggest_from_history) --------------------------------------------------------

    @Test
    fun prefixAndMostVisitedFirst() {
        val r = rank("git", gitHistory)
        assertEquals(4, r.size)
        assertEquals(
            listOf(
                "https://www.github.com/foo",
                "https://gitlab.com/",
                "http://example.org/git-guide",
                "https://docs.github.com/en/get-started"
            ),
            urls(r)
        )
    }

    @Test
    fun onlyHttpPagesAreSuggested() {
        val r = rank("git", gitHistory + listOf(
            page("goudp://127.0.0.1:1/git"),
            page("horeyeus://git/"),
            page("javascript:git()"),
            page("file:///git"),
            page("about:git"),
            page("data:text/html,git")
        ))
        assertEquals(4, r.size)
        for (e in r) assertTrue(e.url.startsWith("http"))
    }

    @Test
    fun wordStartBeatsSubstring() {
        val r = rank("git", listOf(page("https://a.org/legit"), page("https://b.org/x-git")))
        assertEquals(listOf("https://b.org/x-git", "https://a.org/legit"), urls(r))
    }

    @Test
    fun noJunk() {
        assertTrue(rank("  ", gitHistory).isEmpty())
        assertTrue(rank("", gitHistory).isEmpty())
        assertTrue(rank("zzz", gitHistory).isEmpty())
        assertTrue(rank("a".repeat(300), listOf(page("https://" + "a".repeat(300) + ".com/"))).isEmpty())
        assertTrue(rank("git", gitHistory, limit = 0).isEmpty())
        assertTrue(rank("git", emptyList()).isEmpty())
        assertTrue(rank("https://", gitHistory).isEmpty())
    }

    @Test
    fun schemeWwwAndCaseAreIgnored() {
        val r = rank("HTTPS://WWW.GitHub", gitHistory)
        assertEquals(2, r.size)
        assertEquals("https://www.github.com/foo", r[0].url)
        assertEquals("https://docs.github.com/en/get-started", r[1].url)
        assertEquals("https://www.github.com/foo", rank("www.github", gitHistory)[0].url)
        assertEquals("https://www.github.com/foo", rank("  GITHUB.com/f ", gitHistory)[0].url)
    }

    @Test
    fun limitIsHonoured() {
        assertEquals(2, rank("g", gitHistory, limit = 2).size)
        assertEquals(1, rank("g", gitHistory, limit = 1).size)
        assertEquals(4, rank("git", gitHistory, limit = 50).size)
    }

    @Test
    fun overlongAddressesAndTitlesAreIgnored() {
        assertTrue(rank("a.org", listOf(page("https://a.org/" + "x".repeat(3000)))).isEmpty())
        assertTrue(rank("a.org", listOf(page("https://a.org/", title = "t".repeat(600)))).isEmpty())
    }

    @Test
    fun titleCountsForPages() {
        val r = rank("build", listOf(page("https://github.com/", title = "GitHub: Let's build")))
        assertEquals(1, r.size)
        assertEquals("GitHub: Let's build", r[0].title)
    }

    @Test
    fun moreVisitedBeatsLessVisitedAtTheSameRank() {
        val r = rank("shop", listOf(page("https://shop.org/a", visits = 1), page("https://shop.com/b", visits = 9)))
        assertEquals("https://shop.com/b", r[0].url)
    }

    @Test
    fun recentBeatsOldEvenWhenLessVisited() {
        val r = rank("shop", listOf(
            page("https://shop.org/a", visits = 5, age = 200 * day),
            page("https://shop.com/b", visits = 1, age = 12 * hour)
        ))
        assertEquals("https://shop.com/b", r[0].url)
    }

    @Test
    fun equalScoreNewestFirst() {
        val r = rank("zed", listOf(page("https://zed.org/old", age = 3 * hour), page("https://zed.org/new", age = hour)))
        assertEquals("https://zed.org/new", r[0].url)
    }

    // ---- de-duplication ------------------------------------------------------------------------

    @Test
    fun duplicatesIgnoreSchemeWwwAndTrailingSlash() {
        val r = rank("a.org", listOf(
            page("http://www.a.org/", visits = 2, age = 2 * hour),
            page("https://a.org", visits = 3, age = hour),
            page("https://a.org/", visits = 1, age = 3 * hour)
        ))
        assertEquals(1, r.size)
        assertEquals(6, r[0].visits)
        assertEquals("https://a.org", r[0].url)
        assertEquals(Kind.HISTORY, r[0].kind)
    }

    @Test
    fun differentPathsAreNotDuplicates() {
        val r = rank("a.org", listOf(page("https://a.org/x"), page("https://a.org/y")))
        assertEquals(2, r.size)
    }

    @Test
    fun bookmarkAbsorbsTheHistoryEntryOfTheSamePage() {
        val r = rank("rust", listOf(page("https://crates.io/", visits = 3), bm("https://crates.io", "Rust crates")))
        assertEquals(1, r.size)
        assertEquals(Kind.BOOKMARK, r[0].kind)
        assertEquals("Rust crates", r[0].title)
        assertEquals(3, r[0].visits)
    }

    // ---- bookmarks -----------------------------------------------------------------------------

    @Test
    fun bookmarkMatchedByTitleAndByAddress() {
        val marks = listOf(bm("https://crates.io/", "Rust crates"), bm("https://example.net/x", "Cooking"))
        val cook = rank("cook", marks)
        assertEquals(1, cook.size)
        assertEquals(Kind.BOOKMARK, cook[0].kind)
        assertEquals("https://example.net/x", cook[0].url)
        assertEquals("https://crates.io/", rank("https://www.crates", marks)[0].url)
        assertEquals("https://example.net/x", rank("example.net", marks)[0].url)
    }

    @Test
    fun historyPageComesBeforeBookmarkAtTheSameRank() {
        val r = rank("rust", listOf(bm("https://crates.io/", "Rust crates"), page("https://rust-lang.org/")))
        assertEquals(listOf(Kind.HISTORY, Kind.BOOKMARK), r.map { it.kind })
    }

    @Test
    fun betterRankBeatsKindOrder() {
        // The page only contains "rust" (rank 1); the bookmark starts with it (rank 3).
        val r = rank("rust", listOf(page("https://example.com/trust"), bm("https://x.org/", "Rust notes")))
        assertEquals(listOf(Kind.BOOKMARK, Kind.HISTORY), r.map { it.kind })
    }

    // ---- past searches -------------------------------------------------------------------------

    @Test
    fun pastSearchesPrefixFirstThenSubstring() {
        val local = listOf(
            past("rust async book", visits = 2),
            past("rust borrow checker"),
            past("trust issues"),
            past("gardening tips")
        )
        val r = rank("rust", local)
        assertEquals(listOf("rust async book", "rust borrow checker", "trust issues"), titles(r))
        for (e in r) {
            assertEquals(Kind.SEARCH, e.kind)
            assertEquals("", e.url)
        }
    }

    @Test
    fun repeatedPastSearchesFoldAndKeepTheNewestSpelling() {
        val r = rank("rust", listOf(
            past("rust async book", visits = 1, age = 5 * hour),
            past("Rust Async Book", visits = 2, age = hour)
        ))
        assertEquals(1, r.size)
        assertEquals("Rust Async Book", r[0].title)
        assertEquals(3, r[0].visits)
    }

    @Test
    fun theTypedSearchIsNotRepeatedBack() {
        val local = listOf(past("rust async book"))
        assertTrue(rank("Rust Async Book", local).isEmpty())
        assertTrue(rank("  rust   async  book ", local).isEmpty())
        assertEquals(1, rank("rust async", local).size)
        assertEquals(1, rank("  RUST   Async ", local).size)
    }

    @Test
    fun blankPastSearchesAreIgnored() {
        assertTrue(rank("a", listOf(past("   "), past(""))).isEmpty())
    }

    // ---- engine suggestions --------------------------------------------------------------------

    @Test
    fun remoteOnlyKeepsEngineOrderAndDropsTheTypedText() {
        val r = rank("weather", emptyList(), listOf("weather today", "Weather", "weather tomorrow", "weather radar"))
        assertEquals(listOf("weather today", "weather tomorrow", "weather radar"), titles(r))
        for (e in r) {
            assertEquals(Kind.SEARCH, e.kind)
            assertEquals("", e.url)
            assertEquals(0, e.visits)
        }
    }

    @Test
    fun remoteWithoutAnyWordMatchIsKeptAtLowRank() {
        val r = rank("teh", emptyList(), listOf("the", "ten"))
        assertEquals(listOf("the", "ten"), titles(r))
    }

    @Test
    fun remoteIsDeduplicatedAndCleaned() {
        val r = rank("a", emptyList(), listOf("alpha", "ALPHA", "  ", "", "alpha  beta", "a\u0000b"))
        assertEquals(listOf("alpha", "alpha beta", "a b"), titles(r))
    }

    @Test
    fun remoteDuplicateOfAPastSearchIsDropped() {
        val r = rank("rust", listOf(past("rust book")), listOf("Rust Book", "rust tips"))
        assertEquals(listOf("rust book", "rust tips"), titles(r))
        assertEquals(1, r[0].visits)
        assertEquals(0, r[1].visits)
    }

    @Test
    fun historyAndSearchSuggestionsAreMixed() {
        val local = listOf(
            page("https://www.rust-lang.org/learn", visits = 3, title = "Learn Rust"),
            past("rust async book", visits = 2),
            bm("https://crates.io/", "Rust crates")
        )
        val r = rank("rust", local, listOf("rust", "rust book", "rustup", "trust fall"))
        assertEquals(
            listOf("rust async book", "Learn Rust", "Rust crates", "rust book", "rustup", "trust fall"),
            titles(r)
        )
        assertEquals(
            listOf(Kind.SEARCH, Kind.HISTORY, Kind.BOOKMARK, Kind.SEARCH, Kind.SEARCH, Kind.SEARCH),
            r.map { it.kind }
        )
    }

    @Test
    fun hostPrefixBeatsEngineSuggestionOfLowerRank() {
        val r = rank("face", listOf(page("https://www.facebook.com/")), listOf("surface pro", "facebook login"))
        assertEquals("https://www.facebook.com/", r[0].url)
        assertEquals("facebook login", r[1].title)
        assertEquals("surface pro", r[2].title)
    }

    // ---- cap -----------------------------------------------------------------------------------

    @Test
    fun capOfEightWithPerKindLimits() {
        val local = ArrayList<SuggestEntry>()
        for (i in 0 until 20) local.add(past("alpha $i", age = (i + 1) * hour))
        for (i in 0 until 20) local.add(page("https://site$i.org/alpha", age = (i + 1) * hour))
        for (i in 0 until 20) local.add(bm("https://b$i.org/", "alpha $i", age = (i + 1) * hour))
        val remote = ArrayList<String>()
        for (i in 0 until 20) remote.add("alpha beta $i")
        val r = rank("alpha", local, remote)
        assertEquals(8, r.size)
        assertEquals("alpha 0", r[0].title)
        assertEquals(Kind.SEARCH, r[0].kind)
        assertEquals(3, r.count { it.kind == Kind.BOOKMARK })
        assertEquals(5, r.count { it.kind == Kind.SEARCH })
        assertEquals(0, r.count { it.kind == Kind.HISTORY })
    }

    @Test
    fun unusedShareGoesToTheOtherKinds() {
        val pages = ArrayList<SuggestEntry>()
        for (i in 1..9) pages.add(page("https://a.org/zeta$i"))
        assertEquals(8, rank("a.org", pages).size)
        assertEquals(9, rank("a.org", pages, limit = 20).size)
    }

    @Test
    fun smallLimitStillFillsUp() {
        val local = ArrayList<SuggestEntry>()
        for (i in 0 until 20) local.add(past("alpha $i"))
        assertEquals(4, rank("alpha", local, limit = 4).size)
        assertEquals(1, rank("alpha", local, limit = 1).size)
    }

    // ---- parseRemote ---------------------------------------------------------------------------

    @Test
    fun parseOpenSearch() {
        assertEquals(
            listOf("rust book", "rustup", "rust lang"),
            Suggest.parseRemote("""["rust",["rust book","rustup","rust lang"],[],[]]""")
        )
    }

    @Test
    fun parseDuckDuckGoListAndPhraseObjects() {
        assertEquals(listOf("rust", "rust book"), Suggest.parseRemote("""["rust",["rust","rust book"]]"""))
        assertEquals(listOf("cats", "cat food"), Suggest.parseRemote("""[{"phrase":"cats"},{"phrase":"cat food"}]"""))
    }

    @Test
    fun parsePlainList() {
        assertEquals(listOf("a", "b"), Suggest.parseRemote("""["a","b"]"""))
        assertEquals(listOf("a", "b"), Suggest.parseRemote("  \n[\"a\",\"b\"]\n "))
        assertEquals(listOf("a"), Suggest.parseRemote("\uFEFF[\"a\"]"))
    }

    @Test
    fun parseCleansAndDeduplicates() {
        assertEquals(
            listOf("A", "b c", "a b", "line break"),
            Suggest.parseRemote("""["q",["A","a"," ","","b   c","a\u0000b","line\nbreak"]]""")
        )
    }

    @Test
    fun parseSkipsNonStringsAndOverlongEntries() {
        assertEquals(listOf("ok"), Suggest.parseRemote("""["q",["ok",1,null,true,["x"],{"y":1},"${"z".repeat(201)}"]]"""))
    }

    @Test
    fun parseCapsTheCount() {
        val sb = StringBuilder("[\"q\",[")
        for (i in 0 until 50) {
            if (i > 0) sb.append(',')
            sb.append("\"item").append(i).append('"')
        }
        sb.append("]]")
        val r = Suggest.parseRemote(sb.toString())
        assertEquals(20, r.size)
        assertEquals("item0", r[0])
        assertEquals("item19", r[19])
    }

    @Test
    fun parseGarbageGivesEmpty() {
        for (bad in listOf("", "   ", "not json", "{}", """{"a":["b"]}""", "[", "[1,2,3]", """["q",[]]""", """[["x"]]""", "null", "\"str\"", "<html>")) {
            assertTrue("<$bad>", Suggest.parseRemote(bad).isEmpty())
        }
    }
}
