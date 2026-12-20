// Prowseir for Android — unit tests for the shield: host walk, first-party rules, https upgrade and tracking-parameter stripping. by roman a. s. arco
package com.prowseir.browser.shield

import com.prowseir.browser.shield.Shield.Level
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayInputStream

class ShieldTest {

    private val shield = Shield(
        setOf("doubleclick.net", "tracker.example.com", "ads.example.co.uk", "metrics.cdn.org", "pixel.site.github.io")
    )

    // ---- subdomain walk ----

    @Test
    fun listedHostAndAllItsSubdomainsAreBlocked() {
        assertTrue(shield.blocks("doubleclick.net", "news.com", Level.STANDARD))
        assertTrue(shield.blocks("ad.doubleclick.net", "news.com", Level.STANDARD))
        assertTrue(shield.blocks("stats.g.doubleclick.net", "news.com", Level.STANDARD))
        assertTrue(shield.blocks("a.b.c.d.doubleclick.net", "news.com", Level.STRICT))
    }

    @Test
    fun lookalikeAndParentHostsAreNotBlocked() {
        assertFalse(shield.blocks("notdoubleclick.net", "news.com", Level.STRICT))
        assertFalse(shield.blocks("doubleclick.net.evil.com", "news.com", Level.STRICT))
        assertFalse(shield.blocks("net", "news.com", Level.STRICT))
        assertFalse(shield.blocks("example.com", "news.com", Level.STRICT))
        assertFalse(shield.blocks("www.example.com", "news.com", Level.STRICT))
        assertFalse(shield.blocks("cdn.org", "news.com", Level.STRICT))
        assertTrue(shield.blocks("a.tracker.example.com", "news.com", Level.STANDARD))
        assertTrue(shield.blocks("tracker.example.com", "news.com", Level.STANDARD))
    }

    @Test
    fun hostsAreNormalisedBeforeTheLookup() {
        assertTrue(shield.blocks("STATS.DoubleClick.NET", "news.com", Level.STANDARD))
        assertTrue(shield.blocks("stats.doubleclick.net.", "news.com", Level.STANDARD))
        assertFalse(shield.blocks("", "news.com", Level.STRICT))
        assertFalse(shield.blocks(".", "news.com", Level.STRICT))
        assertFalse(shield.blocks("localhost", "localhost", Level.STRICT))
        assertFalse(shield.blocks("192.168.1.1", "news.com", Level.STRICT))
        assertFalse(shield.blocks("[::1]", "news.com", Level.STRICT))
    }

    @Test
    fun offNeverBlocks() {
        assertFalse(shield.blocks("doubleclick.net", "news.com", Level.OFF))
        assertFalse(shield.blocks("doubleclick.net", "", Level.OFF))
    }

    @Test
    fun isListedWalksParentsToo() {
        assertTrue(shield.isListed("x.y.doubleclick.net"))
        assertFalse(shield.isListed("example.com"))
        assertFalse(shield.isListed(""))
        assertEquals(5, shield.size)
    }

    // ---- first-party exemption ----

    @Test
    fun standardSkipsRequestsToTheSameSite() {
        // the page itself lives on a listed host
        assertFalse(shield.blocks("ad.doubleclick.net", "www.doubleclick.net", Level.STANDARD))
        assertFalse(shield.blocks("doubleclick.net", "doubleclick.net", Level.STANDARD))
        // first-party analytics sub-domain of the page's own site
        assertFalse(shield.blocks("tracker.example.com", "www.example.com", Level.STANDARD))
        assertFalse(shield.blocks("tracker.example.com", "example.com", Level.STANDARD))
        assertFalse(shield.blocks("a.tracker.example.com", "sub.example.com", Level.STANDARD))
        // but another site is third-party
        assertTrue(shield.blocks("tracker.example.com", "www.example.org", Level.STANDARD))
        assertTrue(shield.blocks("tracker.example.com", "notexample.com", Level.STANDARD))
    }

    @Test
    fun strictBlocksListedHostsEvenOnTheirOwnSite() {
        assertTrue(shield.blocks("ad.doubleclick.net", "www.doubleclick.net", Level.STRICT))
        assertTrue(shield.blocks("tracker.example.com", "www.example.com", Level.STRICT))
        assertTrue(shield.blocks("tracker.example.com", "", Level.STRICT))
    }

    @Test
    fun unknownPageHostCountsAsThirdParty() {
        assertTrue(shield.blocks("doubleclick.net", "", Level.STANDARD))
        assertTrue(shield.blocks("doubleclick.net", ".", Level.STANDARD))
    }

    @Test
    fun unlistedHostsAreNeverBlockedWhoeverAsks() {
        assertFalse(shield.blocks("cdn.news.com", "www.news.com", Level.STANDARD))
        assertFalse(shield.blocks("images.other.org", "www.news.com", Level.STRICT))
    }

    // ---- public suffixes ----

    @Test
    fun multiPartSuffixesKeepSitesApart() {
        // example.co.uk and other.co.uk are different sites even though both end in co.uk
        assertFalse(shield.blocks("ads.example.co.uk", "www.example.co.uk", Level.STANDARD))
        assertFalse(shield.blocks("ads.example.co.uk", "example.co.uk", Level.STANDARD))
        assertTrue(shield.blocks("ads.example.co.uk", "www.other.co.uk", Level.STANDARD))
        assertTrue(shield.blocks("ads.example.co.uk", "co.uk", Level.STANDARD))
        assertTrue(shield.blocks("ads.example.co.uk", "www.example.uk", Level.STANDARD))
        // hosts that share a suffix are separate sites on shared hosting names
        assertFalse(shield.blocks("pixel.site.github.io", "www.site.github.io", Level.STANDARD))
        assertTrue(shield.blocks("pixel.site.github.io", "other.github.io", Level.STANDARD))
    }

    @Test
    fun registrableDomainExamples() {
        assertEquals("example.com", Shield.registrableDomain("example.com"))
        assertEquals("example.com", Shield.registrableDomain("www.example.com"))
        assertEquals("example.com", Shield.registrableDomain("a.b.c.d.example.com"))
        assertEquals("example.co.uk", Shield.registrableDomain("a.b.example.co.uk"))
        assertEquals("example.co.uk", Shield.registrableDomain("example.co.uk"))
        assertEquals("co.uk", Shield.registrableDomain("co.uk"))
        assertEquals("example.com.au", Shield.registrableDomain("www.example.com.au"))
        assertEquals("example.co.jp", Shield.registrableDomain("m.example.co.jp"))
        assertEquals("example.com.br", Shield.registrableDomain("shop.example.com.br"))
        assertEquals("example.co.in", Shield.registrableDomain("www.example.co.in"))
        assertEquals("example.co.za", Shield.registrableDomain("www.example.co.za"))
        assertEquals("site.github.io", Shield.registrableDomain("pixel.site.github.io"))
        assertEquals("site.github.io", Shield.registrableDomain("site.github.io"))
        assertEquals("localhost", Shield.registrableDomain("localhost"))
        assertEquals("10.0.0.7", Shield.registrableDomain("10.0.0.7"))
        assertEquals("[::1]", Shield.registrableDomain("[::1]"))
        assertEquals("", Shield.registrableDomain(""))
    }

    // ---- loading ----

    @Test
    fun loadReadsOneHostPerLine() {
        val text = "# Prowseir list\n" +
            "\n" +
            "Tracker.Example.com   # trailing comment\n" +
            "  ads.test.org  \n" +
            "*.wild.net\n" +
            ".dotted.io\n" +
            "0.0.0.0 hostsfile.biz\n" +
            "127.0.0.1\tloop.biz\n" +
            "trailing.dot.com.\n" +
            "http://scheme.com/path\n" +
            "path.com/x\n" +
            "two words.com\n" +
            "nodot\n" +
            "under_score.com\n" +
            "-bad.com\n" +
            "bad-.com\n" +
            "a..b.com\n" +
            "1.2.3.4 5.6.7.8\n" +
            "\r\n" +
            "crlf.org\r\n"
        val s = Shield.load(ByteArrayInputStream(text.toByteArray(Charsets.UTF_8)))
        for (h in listOf(
            "tracker.example.com", "ads.test.org", "wild.net", "dotted.io", "hostsfile.biz", "loop.biz",
            "trailing.dot.com", "crlf.org"
        )) {
            assertTrue(h, s.isListed(h))
        }
        assertEquals(8, s.size)
        assertFalse(s.isListed("scheme.com"))
        assertFalse(s.isListed("path.com"))
        assertFalse(s.isListed("nodot"))
    }

    @Test
    fun parseLineHandlesCommentsAndGarbage() {
        assertNull(Shield.parseLine("# only a comment"))
        assertNull(Shield.parseLine("   "))
        assertNull(Shield.parseLine(""))
        assertEquals("a.com", Shield.parseLine("A.com # note"))
        assertNull(Shield.parseLine("https://a.com"))
        assertNull(Shield.parseLine("a.com/path"))
        assertNull(Shield.parseLine("a.com:8080"))
        assertNull(Shield.parseLine("1.1.1.1 a.com"))
    }

    // ---- https upgrade ----

    @Test
    fun upgradesPlainHttp() {
        assertEquals("https://example.com/a?b=1#c", Shield.upgradeToHttps("http://example.com/a?b=1#c"))
        assertEquals("https://example.com", Shield.upgradeToHttps("http://example.com"))
        assertEquals("https://example.com?x=1", Shield.upgradeToHttps("http://example.com?x=1"))
        assertEquals("https://Example.com/Path", Shield.upgradeToHttps("HTTP://Example.com/Path"))
        assertEquals("https://example.com/x", Shield.upgradeToHttps("http://example.com:80/x"))
        assertEquals("https://example.com", Shield.upgradeToHttps("http://example.com:"))
        assertEquals("https://user:pw@example.com/p", Shield.upgradeToHttps("http://user:pw@example.com/p"))
        assertEquals("https://1.2.3.4.nip.io/", Shield.upgradeToHttps("http://1.2.3.4.nip.io/"))
        assertEquals("https://shop.example.co.uk/cart", shield.upgradeToHttps("http://shop.example.co.uk/cart"))
    }

    @Test
    fun leavesAddressesThatCannotBeUpgraded() {
        val keep = listOf(
            "https://example.com/", "ftp://example.com/", "file:///sdcard/a.html", "about:blank",
            "horeyeus://home/", "", "http://", "example.com",
            "http://localhost/", "http://localhost:3000/", "http://LOCALHOST/", "http://app.localhost/",
            "http://127.0.0.1/", "http://127.0.0.1:8080/x", "http://192.168.1.10/", "http://10.0.0.1:80/",
            "http://[::1]/", "http://[2001:db8::1]:8080/", "http://printer.local/", "http://nas.lan/",
            "http://host.internal/", "http://abcdefghij234567.onion/", "http://router/",
            "http://example.com:8080/", "http://example.com:443/", "http://@/"
        )
        for (u in keep) assertNull(u, Shield.upgradeToHttps(u))
    }

    // ---- tracking parameters ----

    @Test
    fun stripsTheDesktopParameterList() {
        assertEquals("https://a.com/p?id=5", Shield.stripTrackingParams("https://a.com/p?utm_source=x&id=5&fbclid=abc"))
        assertEquals("https://a.com/p", Shield.stripTrackingParams("https://a.com/p?utm_source=x&gclid=1"))
        assertEquals(
            "https://a.com/p",
            Shield.stripTrackingParams("https://a.com/p?dclid=1&msclkid=2&igshid=3&yclid=4&mc_cid=5&mc_eid=6")
        )
        assertEquals("https://a.com/p?keep=1", Shield.stripTrackingParams("https://a.com/p?mc_cid=1&keep=1&utm_campaign=z"))
        assertEquals("https://a.com/p?a=1&b=2", Shield.stripTrackingParams("https://a.com/p?a=1&utm_source=x&b=2"))
        assertEquals("https://a.com/p?Q=1", Shield.stripTrackingParams("https://a.com/p?UTM_Source=Foo&Q=1"))
        assertEquals("https://a.com/p?a=1", Shield.stripTrackingParams("https://a.com/p?gclid=&a=1"))
    }

    @Test
    fun keepsEverythingElseExactly() {
        assertEquals("https://a.com/p", Shield.stripTrackingParams("https://a.com/p"))
        assertEquals("https://a.com/p?id=5#top", Shield.stripTrackingParams("https://a.com/p?id=5#top"))
        assertEquals("https://a.com/p?utmx=1&xutm_source=2", Shield.stripTrackingParams("https://a.com/p?utmx=1&xutm_source=2"))
        assertEquals("https://a.com/p?q=a%26utm_source%3Dx", Shield.stripTrackingParams("https://a.com/p?q=a%26utm_source%3Dx"))
        assertEquals("https://a.com/p?a=1&b=%20x+y", Shield.stripTrackingParams("https://a.com/p?a=1&b=%20x+y"))
    }

    @Test
    fun handlesParametersWithoutValues() {
        assertEquals("https://a.com/p?flag&x=1", Shield.stripTrackingParams("https://a.com/p?fbclid&flag&x=1"))
        assertEquals("https://a.com/p?flag", Shield.stripTrackingParams("https://a.com/p?flag&gclid"))
        assertEquals("https://a.com/p?a=1&b=2", Shield.stripTrackingParams("https://a.com/p?a=1&&b=2"))
        assertEquals("https://a.com/p", Shield.stripTrackingParams("https://a.com/p?"))
        assertEquals("https://a.com/p?=x&y", Shield.stripTrackingParams("https://a.com/p?=x&y"))
    }

    @Test
    fun keepsFragmentsAndIgnoresQuestionMarksInsideThem() {
        assertEquals("https://a.com/p#frag", Shield.stripTrackingParams("https://a.com/p?utm_a=1#frag"))
        assertEquals("https://a.com/p?id=5#top?x=1", Shield.stripTrackingParams("https://a.com/p?utm_medium=m&id=5#top?x=1"))
        assertEquals("https://a.com/p?id=5#a#b", Shield.stripTrackingParams("https://a.com/p?id=5&fbclid=1#a#b"))
        // a '?' that only exists inside the fragment is not a query
        assertEquals("https://a.com/#/route?utm_source=x", Shield.stripTrackingParams("https://a.com/#/route?utm_source=x"))
        assertEquals("https://a.com/p?id=1#", Shield.stripTrackingParams("https://a.com/p?id=1&utm_x=2#"))
    }

    @Test
    fun instanceMethodsDelegate() {
        assertEquals("https://a.com/", shield.upgradeToHttps("http://a.com/"))
        assertEquals("https://a.com/?x=1", shield.stripTrackingParams("https://a.com/?x=1&utm_source=y"))
    }
}
