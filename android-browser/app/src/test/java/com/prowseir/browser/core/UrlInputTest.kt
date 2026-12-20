// Prowseir for Android — tests for address-bar routing. by roman a. s. arco
package com.prowseir.browser.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class UrlInputTest {
    private val ddg = SearchEngine.DDG

    private fun url(s: String): String = UrlInput.toUrl(s, ddg)
    private fun searched(s: String): String = ddg.searchUrl(s)

    private fun assertSearch(s: String) {
        assertEquals("expected a search for <$s>", searched(s.trim()), url(s))
    }

    @Test
    fun bareHostsGetHttps() {
        assertEquals("https://example.com", url("example.com"))
        assertEquals("https://www.example.com/path?q=1", url("www.example.com/path?q=1"))
        assertEquals("https://sub.example.co.uk/a#frag", url("sub.example.co.uk/a#frag"))
        assertEquals("https://example.com?x=1", url("example.com?x=1"))
        assertEquals("https://example.com", url("  example.com \n"))
        assertEquals("https://Example.COM/Path", url("Example.COM/Path"))
        assertEquals("https://xn--mnchen-3ya.de", url("xn--mnchen-3ya.de"))
        assertEquals("https://a-b.example.com", url("a-b.example.com"))
    }

    @Test
    fun explicitHttpAndHttpsAreKept() {
        assertEquals("http://example.com", url("http://example.com"))
        assertEquals("https://example.com/a?b=c#d", url("https://example.com/a?b=c#d"))
        assertEquals("HTTPS://Example.com/A", url("HTTPS://Example.com/A"))
        assertEquals("https://example.com:8443/x", url("https://example.com:8443/x"))
        assertEquals("http://localhost:3000/", url("http://localhost:3000/"))
        assertEquals("http://[::1]:80/", url("http://[::1]:80/"))
        assertEquals("https://127.0.0.1", url("https://127.0.0.1"))
        assertEquals("https://example.com/ü", url("https://example.com/ü"))
    }

    @Test
    fun badExplicitAddressesAreSearched() {
        assertSearch("http://")
        assertSearch("https://")
        assertSearch("http://nodots")
        assertSearch("https://exa mple.com")
        assertSearch("https://example.com/a b")
        assertSearch("http://example.com:0/")
        assertSearch("http://example.com:99999/")
        assertSearch("http://example.com:80abc")
        assertSearch("http://user:pw@example.com")
        assertSearch("http://user@example.com")
        assertSearch("https://example.com/<script>")
        assertSearch("https://example.com/\"x\"")
        assertSearch("https://example.com/it's")
        assertSearch("https://example.com\\evil.com")
        assertSearch("http://999.1.1.1")
        assertSearch("http://-bad.com")
        assertSearch("http://bad-.com")
        assertSearch("http://a..b")
    }

    @Test
    fun portsAndLocalhost() {
        assertEquals("https://example.com:8080", url("example.com:8080"))
        assertEquals("https://example.com:8080/a", url("example.com:8080/a"))
        assertEquals("http://localhost", url("localhost"))
        assertEquals("http://localhost:3000/x", url("localhost:3000/x"))
        assertEquals("http://LOCALHOST:3000", url("LOCALHOST:3000"))
        assertEquals("http://127.0.0.1:8080", url("127.0.0.1:8080"))
        assertEquals("http://127.0.0.1", url("127.0.0.1"))
        assertSearch("example.com:0")
        assertSearch("example.com:99999")
        assertSearch("example.com:65536")
        assertEquals("https://example.com:65535", url("example.com:65535"))
        assertSearch("example.com:")
        assertSearch("example.com:abc")
        assertSearch("localhost:abc")
        assertSearch(":8080")
    }

    @Test
    fun ipv4Literals() {
        assertEquals("https://192.168.1.1", url("192.168.1.1"))
        assertEquals("https://8.8.8.8/dns", url("8.8.8.8/dns"))
        assertEquals("https://1.2.3.4:8443", url("1.2.3.4:8443"))
        assertSearch("256.1.1.1")
        assertSearch("1.2.3")
        assertSearch("1.2.3.4.5")
        assertSearch("999.999.999.999")
    }

    @Test
    fun ipv6Literals() {
        assertEquals("http://[::1]", url("[::1]"))
        assertEquals("http://[::1]:8080/a", url("[::1]:8080/a"))
        assertEquals("https://[2001:db8::1]", url("[2001:db8::1]"))
        assertEquals("https://[2001:db8::1]:8443/x", url("[2001:db8::1]:8443/x"))
        assertEquals("https://[fe80:0:0:0:1:2:3:4]", url("[fe80:0:0:0:1:2:3:4]"))
        assertEquals("https://[::ffff:192.0.2.1]", url("[::ffff:192.0.2.1]"))
        assertEquals("https://[::]", url("[::]"))
        assertSearch("[::1")
        assertSearch("::1")
        assertSearch("[]")
        assertSearch("[1:2:3]")
        assertSearch("[1:2:3:4:5:6:7:8:9]")
        assertSearch("[1::2::3]")
        assertSearch("[:::]")
        assertSearch("[12345::1]")
        assertSearch("[g::1]")
        assertSearch("[::1]:99999")
        assertSearch("[fe80::1%25eth0]")
    }

    @Test
    fun spacesAndPlainWordsAreSearched() {
        assertSearch("cats")
        assertSearch("hello world")
        assertSearch("what is 1.5")
        assertSearch("example.com is down")
        assertSearch("a b.c")
        assertSearch("localhost is home")
        assertSearch("site:example.com cats")
        assertSearch("1.5")
        assertSearch("3.14159")
        assertSearch("10.0.0")
        assertSearch("v2.0")
        assertEquals("https://duckduckgo.com/?q=what%20is%201.5", url("what is 1.5"))
        assertEquals("https://duckduckgo.com/?q=cats", url("cats"))
    }

    @Test
    fun tabsAndControlCharactersAreSearched() {
        assertSearch("example.com\tx")
        assertSearch("exam\u0000ple.com")
        assertSearch("example.com\u0007")
        assertSearch("example.com/a\u000bb")
        assertSearch("example.com\u00a0x")
        assertSearch("example.com\u3000x")
    }

    @Test
    fun trailingAndLeadingDots() {
        assertSearch("example.com.")
        assertSearch("example.com./path")
        assertSearch(".com")
        assertSearch("..")
        assertSearch(".")
        assertSearch("a.")
        assertSearch(".example.com")
        assertSearch("example..com")
        assertSearch("end of sentence.")
        assertEquals("https://example.com/path.", url("example.com/path."))
    }

    @Test
    fun dangerousSchemesAreSearchedNeverNavigated() {
        val bad = listOf(
            "javascript:alert(1)",
            "JavaScript:alert(document.cookie)",
            "  javascript:void(0)",
            "javascript://%0aalert(1)",
            "javascript:1",
            "data:text/html,<h1>x</h1>",
            "data:text/html;base64,PGgxPng8L2gxPg==",
            "data:,hello",
            "file:///etc/passwd",
            "FILE:///sdcard/Download/x.html",
            "file://localhost/etc/hosts",
            "intent://scan/#Intent;scheme=zxing;package=com.google.zxing.client.android;end",
            "intent:#Intent;action=android.intent.action.VIEW;end",
            "content://media/external/images/media/1",
            "content:///x",
            "view-source:https://example.com",
            "blob:https://example.com/1234",
            "ftp://example.com/file",
            "mailto:someone@example.com",
            "tel:+15551234",
            "sms:123",
            "market://details?id=com.example",
            "android-app://com.example",
            "chrome://settings",
            "about:config",
            "ws://example.com",
            "vbscript:msgbox(1)",
            "jar:file:///x.jar!/a",
            "javascript:alert(1)//http://example.com",
            "j\u0061vascript:alert(1)"
        )
        for (b in bad) {
            val r = url(b)
            assertEquals("<$b> must be searched", searched(b.trim()), r)
            assertTrue(r.startsWith("https://duckduckgo.com/?q="))
        }
    }

    @Test
    fun schemeLikeHostTricksAreSearched() {
        assertSearch("example.com@evil.com")
        assertSearch("user:pass@example.com")
        assertSearch("example.com\\@evil.com")
        assertSearch("https:/example.com")
        assertSearch("https:example.com")
        assertSearch("//example.com")
        assertSearch("/example.com")
        assertSearch("#frag")
        assertSearch("?q=1")
        assertSearch("/etc/passwd")
    }

    @Test
    fun unicodeHostsAndText() {
        assertEquals("https://münchen.de", url("münchen.de"))
        assertEquals("https://münchen.de/straße", url("münchen.de/straße"))
        assertEquals("https://日本語.jp", url("日本語.jp"))
        assertEquals("https://пример.рф", url("пример.рф"))
        assertEquals("https://\uD840\uDC00.com", url("\uD840\uDC00.com"))
        assertSearch("ñandú recetas")
        assertSearch("日本語")
        assertSearch("emoji \uD83D\uDE00")
        assertSearch("\uD83D\uDE00.com")
        assertSearch("exa\u200Bmple.com")
        assertEquals("https://duckduckgo.com/?q=%C3%BCber%20uns", url("über uns"))
    }

    @Test
    fun emptyAndSpecialPages() {
        assertEquals("about:blank", url(""))
        assertEquals("about:blank", url("   "))
        assertEquals("about:blank", url("\n\t"))
        assertEquals("about:blank", url("about:blank"))
        assertEquals("about:blank", url("ABOUT:BLANK"))
        assertEquals("prowseir://settings/", url("prowseir://settings/"))
        assertEquals("horeyeus://home/", url("horeyeus://home/"))
    }

    @Test
    fun searchShortcuts() {
        assertEquals("https://en.wikipedia.org/w/index.php?search=ada%20lovelace", url("?w ada lovelace"))
        assertEquals("https://scholar.google.com/scholar?q=quic", url("?s quic"))
        assertEquals("https://search.brave.com/search?q=cats", url("?b cats"))
        assertEquals("https://duckduckgo.com/?q=cats%20dogs", url("?ddg cats dogs"))
        assertEquals("https://www.startpage.com/sp/search?query=x", url("?sp x"))
        assertEquals("https://search.brave.com/search?q=x", url("?B   x  "))
        assertEquals("https://search.brave.com/search?q=x", UrlInput.toUrl("?b x", SearchEngine.WIKIPEDIA))
        assertSearch("?w")
        assertSearch("?wiki ada")
        assertSearch("?x cats")
    }

    @Test
    fun otherEnginesBuildTheirSearchUrls() {
        assertEquals("https://search.brave.com/search?q=hello%20world", UrlInput.toUrl("hello world", SearchEngine.BRAVE))
        assertEquals("https://www.startpage.com/sp/search?query=cats", UrlInput.toUrl("cats", SearchEngine.STARTPAGE))
        assertEquals("https://example.com", UrlInput.toUrl("example.com", SearchEngine.BRAVE))
    }

    @Test
    fun veryLongInputDoesNotThrow() {
        val long = "a".repeat(5000)
        assertEquals(searched(long), url(long))
        val longHost = "a".repeat(70) + ".com"
        assertEquals(searched(longHost), url(longHost))
        val longUrl = "https://example.com/" + "x".repeat(5000)
        assertEquals(longUrl, url(longUrl))
    }

    // ---- isHttp / hostOf / splitForDisplay ---------------------------------------------------

    @Test
    fun isHttp() {
        assertTrue(UrlInput.isHttp("http://a.com"))
        assertTrue(UrlInput.isHttp("https://a.com"))
        assertTrue(UrlInput.isHttp("HTTPS://A.COM"))
        assertFalse(UrlInput.isHttp(""))
        assertFalse(UrlInput.isHttp("http:/a"))
        assertFalse(UrlInput.isHttp("httpx://a.com"))
        assertFalse(UrlInput.isHttp("javascript:alert(1)"))
        assertFalse(UrlInput.isHttp("about:blank"))
        assertFalse(UrlInput.isHttp("file:///a"))
        assertFalse(UrlInput.isHttp(" https://a.com"))
        assertFalse(UrlInput.isHttp("http"))
    }

    @Test
    fun hostOf() {
        assertEquals("example.com", UrlInput.hostOf("https://example.com/a"))
        assertEquals("www.example.com", UrlInput.hostOf("https://www.example.com:8443/a?b#c"))
        assertEquals("example.com", UrlInput.hostOf("HTTPS://Example.COM"))
        assertEquals("example.com", UrlInput.hostOf("https://user:pw@example.com/"))
        assertEquals("example.com", UrlInput.hostOf("https://example.com?x=1"))
        assertEquals("localhost", UrlInput.hostOf("http://localhost:3000/"))
        assertEquals("[::1]", UrlInput.hostOf("http://[::1]:8080/p"))
        assertEquals("192.168.1.1", UrlInput.hostOf("http://192.168.1.1/"))
        assertEquals("home", UrlInput.hostOf("prowseir://home/"))
        assertEquals("", UrlInput.hostOf(""))
        assertEquals("", UrlInput.hostOf("about:blank"))
        assertEquals("", UrlInput.hostOf("example.com"))
        assertEquals("", UrlInput.hostOf("javascript:alert(1)"))
        assertEquals("", UrlInput.hostOf("://x"))
        assertEquals("", UrlInput.hostOf("https:///path"))
    }

    @Test
    fun splitForDisplay() {
        assertEquals(Pair("example.com", "/a/b?x=1"), UrlInput.splitForDisplay("https://www.example.com/a/b?x=1#frag"))
        assertEquals(Pair("example.com", ""), UrlInput.splitForDisplay("https://example.com/"))
        assertEquals(Pair("example.com", ""), UrlInput.splitForDisplay("https://example.com"))
        assertEquals(Pair("example.com", "?q=1"), UrlInput.splitForDisplay("https://example.com?q=1"))
        assertEquals(Pair("example.com", "/Path"), UrlInput.splitForDisplay("https://WWW.Example.COM/Path"))
        assertEquals(Pair("localhost:3000", "/x"), UrlInput.splitForDisplay("http://localhost:3000/x"))
        assertEquals(Pair("example.com", ""), UrlInput.splitForDisplay("https://user:pw@www.example.com/"))
        assertEquals(Pair("[::1]:8080", "/p"), UrlInput.splitForDisplay("https://[::1]:8080/p"))
        assertEquals(Pair("www.", ""), UrlInput.splitForDisplay("https://www./"))
        assertEquals(Pair("docs.example.com", "/en/"), UrlInput.splitForDisplay("https://docs.example.com/en/#top"))
        assertEquals(Pair("about:blank", ""), UrlInput.splitForDisplay("about:blank"))
        assertEquals(Pair("", ""), UrlInput.splitForDisplay(""))
        assertEquals(Pair("data:text/html,x", ""), UrlInput.splitForDisplay("data:text/html,x"))
    }

    @Test
    fun displayHelpersNeverThrow() {
        val odd = listOf("://", "http://", "https://[", "https://@", "https://:", "https://a@", "%%%", "\u0000", "x://", "a b://c")
        for (o in odd) {
            UrlInput.hostOf(o)
            UrlInput.splitForDisplay(o)
            UrlInput.isHttp(o)
            url(o)
        }
    }
}
