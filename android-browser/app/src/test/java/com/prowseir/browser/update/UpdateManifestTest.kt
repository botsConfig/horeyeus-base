// Prowseir for Android — tests for the update manifest parser. by roman a. s. arco
package com.prowseir.browser.update

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class UpdateManifestTest {
    private val sha = "a".repeat(64)
    private val shaArm = "b".repeat(64)
    private val shaV7 = "c".repeat(64)
    private val base = UpdateManifests.MANIFEST_URL

    private fun top(extra: String = ""): String =
        """{"version":"1.0.1","versionCode":2,"notes":"Faster tabs","sha256":"$sha","size":1234,"url":"prowseir.apk"$extra}"""

    @Test
    fun parsesTopLevelManifest() {
        val m = UpdateManifests.parse(top(), listOf("arm64-v8a"))
        assertNotNull(m)
        assertEquals("1.0.1", m!!.version)
        assertEquals(2L, m.versionCode)
        assertEquals(sha, m.sha256)
        assertEquals(1234L, m.size)
        assertEquals("https://horeyeus.com/prowseir/android/prowseir.apk", m.url)
        assertEquals("Faster tabs", m.notes)
    }

    @Test
    fun manifestUrlIsTheProwseirOne() {
        assertEquals("https://horeyeus.com/prowseir/android/manifest.json", UpdateManifests.MANIFEST_URL)
    }

    @Test
    fun shaIsLowerCased() {
        val m = UpdateManifests.parse(top().replace(sha, sha.uppercase()), emptyList())
        assertEquals(sha, m!!.sha256)
    }

    @Test
    fun perAbiEntryWins() {
        val abis = ""","abis":{"arm64-v8a":{"sha256":"$shaArm","size":999,"url":"prowseir-arm64.apk"},"armeabi-v7a":{"sha256":"$shaV7","size":888,"url":"prowseir-v7.apk"}}"""
        val m = UpdateManifests.parse(top(abis), listOf("arm64-v8a", "armeabi-v7a"))!!
        assertEquals(shaArm, m.sha256)
        assertEquals(999L, m.size)
        assertEquals("https://horeyeus.com/prowseir/android/prowseir-arm64.apk", m.url)
        assertEquals("1.0.1", m.version)
    }

    @Test
    fun firstMatchingAbiInPhoneOrderWins() {
        val abis = ""","abis":{"arm64-v8a":{"sha256":"$shaArm","size":999,"url":"a.apk"},"armeabi-v7a":{"sha256":"$shaV7","size":888,"url":"b.apk"}}"""
        val m = UpdateManifests.parse(top(abis), listOf("x86_64", "armeabi-v7a", "arm64-v8a"))!!
        assertEquals(shaV7, m.sha256)
        assertEquals(888L, m.size)
        assertEquals("https://horeyeus.com/prowseir/android/b.apk", m.url)
    }

    @Test
    fun noMatchingAbiFallsBackToTopLevel() {
        val abis = ""","abis":{"arm64-v8a":{"sha256":"$shaArm","size":999,"url":"a.apk"}}"""
        val m = UpdateManifests.parse(top(abis), listOf("x86_64"))!!
        assertEquals(sha, m.sha256)
        assertEquals(1234L, m.size)
        assertEquals("https://horeyeus.com/prowseir/android/prowseir.apk", m.url)
    }

    @Test
    fun topLevelMayBeMissingWhenAbiMatches() {
        val json = """{"version":"2.0","versionCode":5,"abis":{"arm64-v8a":{"sha256":"$shaArm","size":10,"url":"p.apk"}}}"""
        val m = UpdateManifests.parse(json, listOf("arm64-v8a"))!!
        assertEquals(shaArm, m.sha256)
        assertEquals("", m.notes)
        assertNull(UpdateManifests.parse(json, listOf("x86_64")))
    }

    @Test
    fun abiEntryWithoutUrlUsesTopLevelUrl() {
        val abis = ""","abis":{"arm64-v8a":{"sha256":"$shaArm","size":999}}"""
        val m = UpdateManifests.parse(top(abis), listOf("arm64-v8a"))!!
        assertEquals(shaArm, m.sha256)
        assertEquals("https://horeyeus.com/prowseir/android/prowseir.apk", m.url)
    }

    @Test
    fun defaultsForOptionalFields() {
        val m = UpdateManifests.parse("""{"versionCode":7,"sha256":"$sha"}""", emptyList())!!
        assertEquals("7", m.version)
        assertEquals(0L, m.size)
        assertEquals("", m.notes)
        assertEquals("https://horeyeus.com/prowseir/android/prowseir.apk", m.url)
    }

    @Test
    fun absoluteAndRootRelativeUrlsResolve() {
        val a = UpdateManifests.parse(top().replace("\"prowseir.apk\"", "\"/dl/p.apk\""), emptyList())!!
        assertEquals("https://horeyeus.com/dl/p.apk", a.url)
        val b = UpdateManifests.parse(top().replace("\"prowseir.apk\"", "\"https://cdn.example.com/p.apk\""), emptyList())!!
        assertEquals("https://cdn.example.com/p.apk", b.url)
    }

    @Test
    fun rejectsPlainHttpUrl() {
        assertNull(UpdateManifests.parse(top().replace("\"prowseir.apk\"", "\"http://horeyeus.com/p.apk\""), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"prowseir.apk\"", "\"javascript:alert(1)\""), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"prowseir.apk\"", "\"file:///sdcard/p.apk\""), emptyList()))
    }

    @Test
    fun rejectsHttpBase() {
        assertNull(UpdateManifests.parse(top(), emptyList(), "http://horeyeus.com/prowseir/android/manifest.json"))
    }

    @Test
    fun rejectsBadSha() {
        assertNull(UpdateManifests.parse(top().replace(sha, "abc"), emptyList()))
        assertNull(UpdateManifests.parse(top().replace(sha, "g".repeat(64)), emptyList()))
        assertNull(UpdateManifests.parse(top().replace(sha, "a".repeat(65)), emptyList()))
        assertNull(UpdateManifests.parse("""{"versionCode":2,"url":"p.apk"}""", emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"$sha\"", "null"), emptyList()))
    }

    @Test
    fun rejectsBadVersionCode() {
        assertNull(UpdateManifests.parse(top().replace("\"versionCode\":2", "\"versionCode\":0"), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"versionCode\":2", "\"versionCode\":-3"), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"versionCode\":2,", ""), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("\"versionCode\":2", "\"versionCode\":\"two\""), emptyList()))
    }

    @Test
    fun rejectsBadSize() {
        assertNull(UpdateManifests.parse(top().replace("1234", "-1"), emptyList()))
        assertNull(UpdateManifests.parse(top().replace("1234", "209715201"), emptyList()))
        assertNotNull(UpdateManifests.parse(top().replace("1234", "209715200"), emptyList()))
        assertNotNull(UpdateManifests.parse(top().replace("1234", "0"), emptyList()))
    }

    @Test
    fun rejectsGarbage() {
        assertNull(UpdateManifests.parse("", emptyList()))
        assertNull(UpdateManifests.parse("not json", emptyList()))
        assertNull(UpdateManifests.parse("[]", emptyList()))
        assertNull(UpdateManifests.parse("{", emptyList()))
        assertNull(UpdateManifests.parse("null", emptyList()))
    }

    @Test
    fun badAbiEntryIsNotSilentlyIgnored() {
        val abis = ""","abis":{"arm64-v8a":{"sha256":"nothex","size":999,"url":"a.apk"}}"""
        assertNull(UpdateManifests.parse(top(abis), listOf("arm64-v8a")))
    }

    @Test
    fun controlCharactersAreRemovedFromTexts() {
        val m = UpdateManifests.parse(top().replace("Faster tabs", "Line1\\nLine2\\u0007"), emptyList())!!
        assertEquals("Line1\nLine2", m.notes)
    }
}
