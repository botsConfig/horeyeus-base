// Prowseir for Android — unit tests for the .pext codec, id sanitizing and site-pattern matching (desktop 2.4.0 behaviour). by roman a. s. arco
package com.prowseir.browser.ext

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PextCodecTest {

    /** A file exactly as the desktop `save_pext_file` writes it. */
    private val desktopFile = "id=wiki-booster\n" +
        "name=Wiki Booster\n" +
        "version=1.0.0\n" +
        "author=local\n" +
        "description=Enhances Wikipedia articles live\n" +
        "site_pattern=wikipedia.org\n" +
        "global=0\n" +
        "enabled=1\n" +
        "installed_at=2026-12-16 10:00 UTC\n" +
        "---CODE---\n" +
        "console.log('wiki live');\n" +
        "---CSS---\n" +
        "p { line-height: 1.7; }"

    @Test
    fun parsesLiteralDesktopFile() {
        val p = PextCodec.parse(desktopFile)
        assertNotNull(p)
        p!!
        assertEquals("wiki-booster", p.id)
        assertEquals("Wiki Booster", p.name)
        assertEquals("1.0.0", p.version)
        assertEquals("local", p.author)
        assertEquals("Enhances Wikipedia articles live", p.description)
        assertEquals("wikipedia.org", p.sitePattern)
        assertFalse(p.global)
        assertTrue(p.enabled)
        assertEquals("2026-12-16 10:00 UTC", p.installedAt)
        assertEquals("console.log('wiki live');", p.jsCode)
        assertEquals("p { line-height: 1.7; }", p.cssCode)
    }

    @Test
    fun serializeMatchesDesktopLayoutByteForByte() {
        val p = PextCodec.parse(desktopFile)!!
        assertEquals(desktopFile, PextCodec.serialize(p))
    }

    @Test
    fun roundTripKeepsEveryField() {
        val p = Pext(
            id = "dock_demo-1",
            name = "Dock demo",
            version = "2.3.4",
            author = "roman",
            description = "A = B, with equals and ---CODE--- inside the text",
            sitePattern = "*.example.com, https://other.org/app",
            jsCode = "var a = 1;\n// ---\nwindow.x = \"é€\";\n",
            cssCode = "body { color: red }\n\n.a::after { content: \"=\" }\n",
            global = false,
            enabled = false,
            installedAt = "2026-12-20 08:15 UTC",
            dockIcon = "shield",
            dockSubtitle = "Guards pages",
            dockActions = "scan:Scan page|clear:Clear"
        )
        val text = PextCodec.serialize(p)
        assertEquals(p, PextCodec.parse(text))
        assertEquals(text, PextCodec.serialize(PextCodec.parse(text)!!))
    }

    @Test
    fun dockLinesAreOnlyWrittenWhenSet() {
        val plain = PextCodec.serialize(Pext(id = "a", name = "A"))
        assertFalse(plain.contains("dock_"))
        val docked = PextCodec.serialize(Pext(id = "a", name = "A", dockIcon = "eye"))
        assertTrue(docked.contains("dock_icon=eye\n"))
        assertFalse(docked.contains("dock_subtitle"))
    }

    @Test
    fun newlinesInHeaderValuesBecomeSpaces() {
        val text = PextCodec.serialize(Pext(id = "a", name = "Line one\nline two\r\nthree", description = "x\ny"))
        assertTrue(text.contains("name=Line one line two  three\n"))
        assertTrue(text.contains("description=x y\n"))
        assertEquals("Line one line two  three", PextCodec.parse(text)!!.name)
    }

    @Test
    fun headerOnlyFileHasNoCode() {
        val p = PextCodec.parse("id=just-header\nname=Just header\nglobal=1\nenabled=true")!!
        assertEquals("just-header", p.id)
        assertEquals("", p.jsCode)
        assertEquals("", p.cssCode)
        assertTrue(p.global)
        assertTrue(p.enabled)
    }

    @Test
    fun missingCssMarkerPutsEverythingInJs() {
        val p = PextCodec.parse("id=a\nname=A\n---CODE---\nvar a = 1;\nvar b = 2;\n")!!
        assertEquals("var a = 1;\nvar b = 2;\n", p.jsCode)
        assertEquals("", p.cssCode)
    }

    @Test
    fun missingValuesGetDesktopDefaults() {
        val p = PextCodec.parse("id=a\n---CODE---\n\n---CSS---\n")!!
        assertEquals("a", p.name)
        assertEquals("1.0.0", p.version)
        assertEquals("local", p.author)
        assertEquals("*", p.sitePattern)
        assertTrue(p.global)
        assertTrue(p.enabled)
    }

    @Test
    fun booleansAcceptOneAndTrueOnly() {
        val p = PextCodec.parse("id=a\nglobal=yes\nenabled=0\n")!!
        assertFalse(p.global)
        assertFalse(p.enabled)
        val q = PextCodec.parse("id=a\nglobal=true\nenabled=1\n")!!
        assertTrue(q.global)
        assertTrue(q.enabled)
    }

    @Test
    fun linesWithoutEqualsAndUnknownKeysAreIgnored() {
        val p = PextCodec.parse("id=a\nthis line has no separator\nfuture_key=whatever\nname=N\n---CODE---\nx\n---CSS---\ny")!!
        assertEquals("N", p.name)
        assertEquals("x", p.jsCode)
        assertEquals("y", p.cssCode)
    }

    @Test
    fun idFallsBackToTheFileNameAndMustBeClean() {
        assertEquals("from-file", PextCodec.parse("name=No id here\n", "from-file")!!.id)
        assertNull(PextCodec.parse("name=No id here\n"))
        assertNull(PextCodec.parse("id=Not Clean\nname=x\n"))
        assertNull(PextCodec.parse("id=../escape\nname=x\n"))
        assertNull(PextCodec.parse("name=x\n", "Bad Name"))
    }

    @Test
    fun crlfFilesAreAccepted() {
        val crlf = desktopFile.replace("\n", "\r\n")
        val p = PextCodec.parse(crlf)
        assertNotNull(p)
        p!!
        assertEquals("wiki-booster", p.id)
        assertEquals("wikipedia.org", p.sitePattern)
        assertEquals("console.log('wiki live');", p.jsCode)
        assertEquals("p { line-height: 1.7; }", p.cssCode)
    }

    @Test
    fun crlfInsideCodeOfAnLfFileIsKept() {
        val text = "id=a\nname=A\n---CODE---\nline1\r\nline2\n---CSS---\n"
        assertEquals("line1\r\nline2", PextCodec.parse(text)!!.jsCode)
    }

    @Test
    fun byteOrderMarkIsIgnored() {
        assertEquals("a", PextCodec.parse("\uFEFFid=a\nname=A\n")!!.id)
    }

    @Test
    fun sanitizeIdMatchesDesktop() {
        assertEquals("wiki-booster", PextCodec.sanitizeId("Wiki Booster"))
        assertEquals("hello-world", PextCodec.sanitizeId(" ..Hello.World.. "))
        assertEquals("a-b", PextCodec.sanitizeId("a. b"))
        assertEquals("a-b", PextCodec.sanitizeId("a  b"))
        assertEquals("my_ext-1", PextCodec.sanitizeId("My_Ext-1"))
        assertEquals("a", PextCodec.sanitizeId("--a--"))
        assertEquals("x", PextCodec.sanitizeId("\u00c4\u00d6x"))
        assertEquals("abc", PextCodec.sanitizeId("a/b\\c"))
        assertEquals("", PextCodec.sanitizeId(""))
        assertEquals("", PextCodec.sanitizeId("***"))
        assertEquals("", PextCodec.sanitizeId(" . "))
        assertEquals(48, PextCodec.sanitizeId("a".repeat(80)).length)
        // already clean ids are fixed points
        assertEquals("all-seeing-eye-x1y2z", PextCodec.sanitizeId("all-seeing-eye-x1y2z"))
    }

    // ---- matchesSite (cases taken from the desktop tests and the matches_url rules) ----

    @Test
    fun bareHostCoversSubdomains() {
        assertTrue(PextCodec.matchesSite("wikipedia.org", "https://en.wikipedia.org/wiki/Test"))
        assertTrue(PextCodec.matchesSite("wikipedia.org", "https://wikipedia.org/"))
        assertTrue(PextCodec.matchesSite("wikipedia.org", "http://wikipedia.org/x?y=1#z"))
        assertFalse(PextCodec.matchesSite("wikipedia.org", "https://example.com/"))
        assertFalse(PextCodec.matchesSite("wikipedia.org", "https://wikipedia.org.evil.com/"))
        assertFalse(PextCodec.matchesSite("wikipedia.org", "https://notwikipedia.org/"))
    }

    @Test
    fun internalPagesNeverMatch() {
        assertFalse(PextCodec.matchesSite("*", "horeyeus://settings/"))
        assertFalse(PextCodec.matchesSite("<all_urls>", "about:blank"))
        assertFalse(PextCodec.matchesSite("*", "file:///sdcard/a.html"))
        assertFalse(PextCodec.matchesSite("*", "javascript:alert(1)"))
        assertFalse(PextCodec.matchesSite("*", ""))
        assertFalse(PextCodec.matchesSite("wikipedia.org", "horeyeus://settings/"))
    }

    @Test
    fun starAndAllUrlsMatchAnyWebAddress() {
        assertTrue(PextCodec.matchesSite("*", "https://any-site.org/page"))
        assertTrue(PextCodec.matchesSite("<all_urls>", "http://localhost:3000/"))
        assertTrue(PextCodec.matchesSite("*", "https://[2001:db8::1]/"))
    }

    @Test
    fun wildcardPrefixCoversTheDomainAndItsSubdomains() {
        assertTrue(PextCodec.matchesSite("*.example.com", "https://a.example.com/"))
        assertTrue(PextCodec.matchesSite("*.example.com", "https://a.b.example.com/x"))
        assertTrue(PextCodec.matchesSite("*.example.com", "https://example.com/"))
        assertFalse(PextCodec.matchesSite("*.example.com", "https://notexample.com/"))
    }

    @Test
    fun hostWithPathDoesNotCoverSubdomainsButCoversThePathPrefix() {
        assertTrue(PextCodec.matchesSite("example.com/docs", "https://example.com/docs"))
        assertTrue(PextCodec.matchesSite("example.com/docs", "https://example.com/docs/a/b"))
        assertFalse(PextCodec.matchesSite("example.com/docs", "https://example.com/docsx"))
        assertFalse(PextCodec.matchesSite("example.com/docs", "https://example.com/"))
        assertFalse(PextCodec.matchesSite("example.com/docs", "https://sub.example.com/docs"))
    }

    @Test
    fun absolutePatternPinsSchemePortAndPath() {
        val pattern = "https://trusted.example/private"
        assertTrue(PextCodec.matchesSite(pattern, "https://trusted.example/private"))
        assertTrue(PextCodec.matchesSite(pattern, "https://trusted.example/private/deeper?x=1"))
        assertFalse(PextCodec.matchesSite(pattern, "https://trusted.example/privateer"))
        assertFalse(PextCodec.matchesSite(pattern, "https://trusted.example/"))
        assertFalse(PextCodec.matchesSite(pattern, "http://trusted.example/private"))
        assertFalse(PextCodec.matchesSite(pattern, "https://trusted.example:8443/private"))
        assertFalse(PextCodec.matchesSite(pattern, "https://sub.trusted.example/private"))
    }

    @Test
    fun portsMustAgreeAfterDefaultPortsAreDropped() {
        assertTrue(PextCodec.matchesSite("example.com:8080", "http://example.com:8080/"))
        assertFalse(PextCodec.matchesSite("example.com:8080", "https://example.com/"))
        assertTrue(PextCodec.matchesSite("example.com", "https://example.com:443/"))
        assertTrue(PextCodec.matchesSite("example.com", "http://example.com:80/"))
        assertFalse(PextCodec.matchesSite("example.com", "https://example.com:8443/"))
    }

    @Test
    fun severalTokensAreSeparatedByCommaSemicolonOrSpace() {
        val pattern = "a.com, b.org;c.net  d.io\te.dev"
        for (host in listOf("a.com", "b.org", "c.net", "d.io", "e.dev", "www.c.net")) {
            assertTrue(host, PextCodec.matchesSite(pattern, "https://$host/"))
        }
        assertFalse(PextCodec.matchesSite(pattern, "https://f.com/"))
        assertFalse(PextCodec.matchesSite("", "https://a.com/"))
        assertFalse(PextCodec.matchesSite(" , ;", "https://a.com/"))
    }

    @Test
    fun invalidTokensAreSkippedAndHostsAreCaseInsensitive() {
        assertTrue(PextCodec.matchesSite("not a pattern!!, EXAMPLE.com", "https://Example.COM/Path"))
        assertFalse(PextCodec.matchesSite("exa_mple.com", "https://exa_mple.com/"))
        assertFalse(PextCodec.matchesSite("example", "https://example/"))
        assertTrue(PextCodec.matchesSite("localhost:3000", "http://localhost:3000/app"))
    }

    @Test
    fun matchesUrlHonoursEnabledGlobalAndPattern() {
        val scoped = Pext(id = "s", name = "S", global = false, sitePattern = "wikipedia.org")
        assertTrue(PextCodec.matchesUrl(scoped, "https://en.wikipedia.org/wiki/Test"))
        assertFalse(PextCodec.matchesUrl(scoped, "https://example.com/"))
        assertFalse(PextCodec.matchesUrl(scoped.copy(enabled = false), "https://en.wikipedia.org/"))
        val global = Pext(id = "g", name = "G", global = true)
        assertTrue(PextCodec.matchesUrl(global, "https://any-site.org/page"))
        assertFalse(PextCodec.matchesUrl(global, "horeyeus://settings/"))
        assertFalse(PextCodec.matchesUrl(global, "about:blank"))
        // global wins over a stale pattern, like the desktop
        assertTrue(PextCodec.matchesUrl(global.copy(sitePattern = "other.org"), "https://any-site.org/"))
    }
}
