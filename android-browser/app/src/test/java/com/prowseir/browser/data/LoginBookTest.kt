// by roman a. s. arco
package com.prowseir.browser.data

import com.prowseir.browser.core.LoginScript
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LoginBookTest {
    @Test fun originMatchesWhatBrowsersReport() {
        assertEquals("https://example.com", LoginBook.originOf("https://Example.COM/login?x=1#top"))
        assertEquals("https://example.com", LoginBook.originOf("https://example.com:443/"))
        assertEquals("http://example.com", LoginBook.originOf("http://example.com:80"))
        assertEquals("https://example.com:8443", LoginBook.originOf("https://example.com:8443/a"))
        assertEquals("http://192.168.1.1:8080", LoginBook.originOf("http://192.168.1.1:8080/admin"))
        assertEquals("https://example.com", LoginBook.originOf("example.com"))
        assertEquals("https://example.com", LoginBook.originOf("  example.com/path  "))
        assertEquals("https://xn--bcher-kva.example", LoginBook.originOf("https://bücher.example/"))
        assertEquals("http://[::1]:3000", LoginBook.originOf("http://[::1]:3000/"))
    }

    @Test fun originIgnoresUserInfoSoLookalikesDoNotMatch() {
        assertEquals("https://evil.test", LoginBook.originOf("https://bank.example@evil.test/login"))
        assertEquals("https://evil.test", LoginBook.originOf("https://bank.example:pw@evil.test"))
        assertEquals("https://bank.example", LoginBook.originOf("https://bank.example\\@evil.test/"))
    }

    @Test fun originRejectsWhatIsNotAWebAddress() {
        for (bad in listOf("", "   ", "file:///sdcard/a.html", "javascript:alert(1)", "data:text/html,x", "prowseir://home",
            "https://", "https:///path", "https://exa mple.com", "https://example.com:99999", "https://example.com:abc",
            "https://a..b", "https://[::1", "about:blank")) {
            assertNull(bad, LoginBook.originOf(bad))
        }
    }

    @Test fun subdomainsAndSchemesAreDifferentSites() {
        val b = LoginBook()
        b.save("https://example.com", "ann", "pw1", 10)
        assertTrue(b.forOrigin("https://login.example.com").isEmpty())
        assertTrue(b.forOrigin("http://example.com").isEmpty())
        assertTrue(b.forOrigin("https://example.com:8443").isEmpty())
        assertEquals(1, b.forOrigin("https://example.com").size)
    }

    @Test fun saveAddsOrReplacesThePassword() {
        val b = LoginBook()
        val a = b.save("https://example.com", "ann", "pw1", 10)
        val a2 = b.save("https://example.com", "ann", "pw2", 20)
        b.save("https://example.com", "bob", "pw3", 30)
        assertEquals(a.id, a2.id)
        assertEquals(2, b.size)
        assertEquals("pw2", b.find("https://example.com", "ann")!!.password)
        assertEquals(10, b.find("https://example.com", "ann")!!.created)
        assertEquals(listOf("bob", "ann"), b.forOrigin("https://example.com").map { it.username })
        b.touch(a.id, 40)
        assertEquals(listOf("ann", "bob"), b.forOrigin("https://example.com").map { it.username })
    }

    @Test fun updateReplacesADuplicateAndRemoveWorks() {
        val b = LoginBook()
        val a = b.save("https://example.com", "ann", "pw1", 10)
        val c = b.save("https://example.com", "bob", "pw3", 30)
        assertNotNull(b.update(c.id, "https://example.com", "ann", "new"))
        assertEquals(1, b.size)
        assertNull(b.get(a.id))
        assertEquals("new", b.get(c.id)!!.password)
        assertNull(b.update(999, "https://x.test", "u", "p"))
        assertTrue(b.remove(c.id))
        assertFalse(b.remove(c.id))
    }

    @Test fun listIsSortedBySiteAndSearchable() {
        val b = LoginBook()
        b.save("https://www.zeta.test", "z", "p", 1)
        b.save("https://alpha.test", "Bob", "p", 1)
        b.save("https://alpha.test", "ann", "p", 1)
        assertEquals(listOf("ann", "Bob", "z"), b.all().map { it.username })
        assertEquals(listOf("z"), b.search("ZETA").map { it.username })
        assertEquals(listOf("Bob"), b.search(" bob ").map { it.username })
        assertEquals(3, b.search("").size)
    }

    @Test fun jsonRoundTripKeepsEverything() {
        val b = LoginBook()
        b.save("https://example.com", "ann \"q\" \\ \u00e9", "p\u2028w\n<", 10)
        b.save("http://192.168.1.1:8080", "", "admin", 20)
        b.setNever("https://bank.example", true)
        val c = LoginBook.fromJson(b.toJson())
        assertEquals(b.all(), c.all())
        assertTrue(c.isNever("https://bank.example"))
        assertFalse(c.isNever("https://example.com"))
        // ids keep counting after a reload
        val next = c.save("https://new.test", "n", "p", 30)
        assertTrue(b.all().none { it.id == next.id })
        c.setNever("https://bank.example", false)
        assertTrue(c.neverList().isEmpty())
    }

    @Test fun damagedEntriesAreSkipped() {
        val json = """{"v":1,"next":1,"logins":[{"id":1,"o":"https://ok.test","u":"a","p":"x"},
            {"id":2,"o":"javascript:alert(1)","u":"a","p":"x"},{"id":3,"o":"https://nopw.test","u":"a","p":""},
            {"id":1,"o":"https://dup.test","u":"a","p":"x"},"junk"],"never":["https://n.test","nope://x"]}"""
        val b = LoginBook.fromJson(json)
        assertEquals(listOf("https://ok.test"), b.all().map { it.origin })
        assertEquals(listOf("https://n.test"), b.neverList())
        assertEquals(2L, b.save("https://b.test", "u", "p", 1).id)
    }

    @Test fun jsStringCannotBreakOutOfTheScript() {
        assertEquals("\"a\\\\b\\\"c\"", LoginScript.js("a\\b\"c"))
        val s = LoginScript.js("</script>\u2028\u2029\n\r\u0000'`\${x}")
        assertFalse(s.contains("</"))
        assertFalse(s.contains("\u2028"))
        assertFalse(s.contains("\u2029"))
        assertFalse(s.contains("\n"))
        assertFalse(s.contains("\u0000"))
        assertTrue(s.startsWith("\"") && s.endsWith("\""))
        val fill = LoginScript.fill("https://example.com", "ann\"); alert(1); (\"", "p\\")
        assertTrue(fill.contains("\"ann\\\"); alert(1); (\\\"\""))
        assertTrue(fill.endsWith("(\"https://example.com\",\"ann\\\"); alert(1); (\\\"\",\"p\\\\\");"))
    }
}
