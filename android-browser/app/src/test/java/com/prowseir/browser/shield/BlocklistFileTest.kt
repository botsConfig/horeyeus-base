// Prowseir for Android — checks that the bundled blocklist.txt asset parses cleanly and does not list hosts that sign-in or video need. by roman a. s. arco
package com.prowseir.browser.shield

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.io.FileInputStream

class BlocklistFileTest {

    private fun blocklistFile(): File {
        // Gradle runs unit tests with the module directory (app/) as working directory.
        val candidates = listOf(
            "src/main/assets/blocklist.txt",
            "app/src/main/assets/blocklist.txt",
            "android-browser/app/src/main/assets/blocklist.txt"
        )
        val found = candidates.map { File(it) }.firstOrNull { it.isFile }
        assertNotNull("blocklist.txt not found relative to " + File(".").absolutePath, found)
        return found!!
    }

    private fun entryLines(): List<String> =
        blocklistFile().readLines(Charsets.UTF_8).filter { it.isNotBlank() && !it.startsWith("#") }

    private val hostShape = Regex("^[a-z0-9]([a-z0-9-]*[a-z0-9])?(\\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)+$")

    @Test
    fun everyEntryIsAPlainLowercaseHost() {
        val bad = entryLines().filter { !hostShape.matches(it) }
        assertTrue("not plain hosts: $bad", bad.isEmpty())
    }

    @Test
    fun noSchemesPathsPortsOrBlankGarbage() {
        val text = blocklistFile().readText(Charsets.UTF_8)
        assertFalse(text.contains("://"))
        assertFalse(text.contains('\r'))
        assertFalse(text.contains('\t'))
        for (line in text.split('\n')) {
            if (line.startsWith("#")) continue
            assertEquals("stray whitespace in '$line'", line.trim(), line)
            assertFalse("path in '$line'", line.contains('/'))
            assertFalse("port in '$line'", line.contains(':'))
            assertFalse("wildcard in '$line'", line.contains('*'))
        }
    }

    @Test
    fun hasEnoughUniqueHosts() {
        val lines = entryLines()
        assertTrue("only ${lines.size} entries", lines.size >= 300)
        assertEquals("duplicate entries", lines.size, lines.toSet().size)
    }

    @Test
    fun startsWithTheBrandLine() {
        val first = blocklistFile().readLines(Charsets.UTF_8).first()
        assertTrue(first.startsWith("# Prowseir for Android"))
        assertTrue(first.endsWith("by roman a. s. arco"))
    }

    @Test
    fun loaderReadsTheRealFile() {
        val lines = entryLines()
        val shield = FileInputStream(blocklistFile()).use { Shield.load(it) }
        assertEquals(lines.size, shield.size)
        for (h in listOf(
            "doubleclick.net", "google-analytics.com", "googletagmanager.com", "googlesyndication.com",
            "adservice.google.com", "pixel.facebook.com", "scorecardresearch.com", "criteo.com", "taboola.com",
            "hotjar.com", "mixpanel.com", "amplitude.com", "clarity.ms", "bat.bing.com", "amazon-adsystem.com",
            "adnxs.com", "rubiconproject.com", "pubmatic.com", "openx.net", "demdex.net", "bluekai.com"
        )) {
            assertTrue("missing $h", shield.isListed(h))
        }
        assertTrue(shield.blocks("www.google-analytics.com", "news.example", Shield.Level.STANDARD))
        assertTrue(shield.blocks("securepubads.g.doubleclick.net", "news.example", Shield.Level.STANDARD))
        assertFalse(shield.blocks("www.google-analytics.com", "www.google-analytics.com", Shield.Level.STANDARD))
    }

    @Test
    fun hostsThatSignInVideoAndSiteAssetsNeedAreNotListed() {
        val shield = FileInputStream(blocklistFile()).use { Shield.load(it) }
        val mustWork = listOf(
            "accounts.google.com", "www.google.com", "google.com", "www.gstatic.com", "fonts.gstatic.com",
            "fonts.googleapis.com", "ajax.googleapis.com", "maps.googleapis.com", "apis.google.com",
            "www.youtube.com", "youtube.com", "i.ytimg.com", "rr1---sn-4g5e6nzs.googlevideo.com", "googlevideo.com",
            "www.recaptcha.net", "challenges.cloudflare.com", "hcaptcha.com", "js.stripe.com", "www.paypal.com",
            "cdnjs.cloudflare.com", "cdn.jsdelivr.net", "unpkg.com", "d111111abcdef8.cloudfront.net",
            "static.akamaized.net", "a.fastly.net",
            "www.facebook.com", "facebook.com", "connect.facebook.net", "static.xx.fbcdn.net",
            "twitter.com", "x.com", "platform.twitter.com", "pbs.twimg.com", "t.co",
            "www.linkedin.com", "media.licdn.com", "static.licdn.com",
            "www.pinterest.com", "www.reddit.com", "www.tiktok.com", "www.instagram.com",
            "login.microsoftonline.com", "www.bing.com", "www.microsoft.com", "appleid.apple.com", "www.apple.com",
            "github.com", "avatars.githubusercontent.com", "www.amazon.com", "m.media-amazon.com",
            "mail.yahoo.com", "www.yahoo.com", "mail.ru", "yandex.ru", "www.baidu.com",
            "www.hubspot.com", "branch.io", "intercom.io", "www.newrelic.com", "sentry.io",
            "www.twitch.tv", "discord.com", "wordpress.com", "www.tumblr.com", "line.me", "www.xiaomi.com"
        )
        for (h in mustWork) assertFalse("must not be listed: $h", shield.isListed(h))
    }
}
