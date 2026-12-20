// Prowseir for Android — tests for the three-way bookmarks merge (ported from the desktop suite). by roman a. s. arco
package com.prowseir.browser.account

import org.junit.Assert.assertEquals
import org.junit.Test

class BookmarksMergeTest {
    private val a = "https://a.example\tA\t2026-12-01 10:00\n"
    private val b = "https://b.example\tB\t2026-12-01 10:01\n"
    private val c = "https://c.example\tC\t2026-12-01 10:02\n"
    private val a2 = "https://a.example\tA renamed\t2026-12-01 10:00\n"

    @Test
    fun firstSyncIsAUnion() {
        assertEquals(a + b + c, BookmarksMerge.merge("", a + b, b + c))
    }

    @Test
    fun localDeleteWinsOverUnchangedRemote() {
        assertEquals(a, BookmarksMerge.merge(a + b, a, a + b))
    }

    @Test
    fun remoteDeleteIsApplied() {
        assertEquals(b, BookmarksMerge.merge(a + b, a + b, b))
    }

    @Test
    fun remoteEditIsApplied() {
        assertEquals(a2 + b, BookmarksMerge.merge(a + b, a + b, a2 + b))
    }

    @Test
    fun editSurvivesADelete() {
        assertEquals(b + a2, BookmarksMerge.merge(a + b, b, a2 + b))
    }

    @Test
    fun bothSidesAdd() {
        assertEquals(a + b + c, BookmarksMerge.merge(a, a + b, a + c))
    }

    @Test
    fun localEditBeatsUnchangedRemote() {
        assertEquals(a2 + b, BookmarksMerge.merge(a + b, a2 + b, a + b))
    }

    @Test
    fun bothEditedKeepsLocal() {
        val a3 = "https://a.example\tA again\t2026-12-01 10:00\n"
        assertEquals(a2, BookmarksMerge.merge(a, a2, a3))
    }

    @Test
    fun parsingMatchesDesktopQuirks() {
        // CRLF is normalised to LF, a missing final newline is added, blank lines and duplicate URLs are dropped,
        // a line without a tab is a URL-only entry.
        val local = "https://a.example\tA\t1\r\n\r\nhttps://a.example\tdup\t2\nhttps://b.example"
        assertEquals("https://a.example\tA\t1\nhttps://b.example\n", BookmarksMerge.merge("", local, ""))
        assertEquals("", BookmarksMerge.merge("", "", ""))
        assertEquals("", BookmarksMerge.merge("", "\n\n\tno url\n", ""))
    }

    @Test
    fun emptyLocalTakesRemote() {
        assertEquals(a + b, BookmarksMerge.merge("", "", a + b))
    }
}
