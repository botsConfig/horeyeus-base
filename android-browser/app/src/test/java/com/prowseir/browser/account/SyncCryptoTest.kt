// Prowseir for Android — tests for the HYSYNC1 sealer, incl. vectors made by an independent implementation. by roman a. s. arco
package com.prowseir.browser.account

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SyncCryptoTest {
    private val pass = "orange kettle seventeen"

    private fun unhex(h: String): ByteArray {
        val out = ByteArray(h.length / 2)
        for (i in out.indices) out[i] = h.substring(i * 2, i * 2 + 2).toInt(16).toByte()
        return out
    }

    // Python hashlib.pbkdf2_hmac("sha256", pass, salt=10..1f, 600000) + cryptography AESGCM, iv=a0..ab, AAD="HYSYNC1"+salt.
    private val vectorBlob = unhex(
        "485953594e4331101112131415161718191a1b1c1d1e1fa0a1a2a3a4a5a6a7a8a9aaab51927087e5cbda3eeff661b37d65508fc45ff99a4f0a92c804edb14545d7d85d530184b99c2e9ab4684b99c2337cc8c76a2523688386c4917052d08193ad55a874fa78dfd07bafcfc19dcd3ecdffd384ae38151249ddd016d49c8c186efe49724b8aabf5047267a7b0",
    )
    private val vectorPlain = unhex(
        "68747470733a2f2f6f6e652e6578616d706c65094f6e6509323032362d31322d31392030393a30300a68747470733a2f2f7a7765692e6578616d706c65095a77c3a46920e2988309323032362d31322d31392030393a30310a",
    )

    // Same salt/iv, passphrase "p\u00e4ssw\u00f6rd \u2603 lang genug" (UTF-8 key input), plaintext "hello".
    private val unicodeBlob = unhex(
        "485953594e4331101112131415161718191a1b1c1d1e1fa0a1a2a3a4a5a6a7a8a9aaab4ceef02c6e6c319ca8984a55e0327902d898849f77",
    )

    @Test
    fun opensBlobFromIndependentImplementation() {
        val s = Sealer(pass)
        val plain = s.open(vectorBlob)
        assertNotNull(plain)
        assertArrayEquals(vectorPlain, plain)
        assertEquals("https://one.example\tOne\t2026-12-19 09:00\nhttps://zwei.example\tZw\u00e4i \u2603\t2026-12-19 09:01\n", String(plain!!, Charsets.UTF_8))
        s.wipe()
    }

    @Test
    fun opensVectorWithNonAsciiPassphrase() {
        val s = Sealer("p\u00e4ssw\u00f6rd \u2603 lang genug")
        val plain = s.open(unicodeBlob)
        assertNotNull(plain)
        assertEquals("hello", String(plain!!, Charsets.UTF_8))
    }

    @Test
    fun roundTripAndLayout() {
        val s = Sealer(pass)
        val plain = "secret notes".toByteArray(Charsets.UTF_8)
        val a = s.seal(plain)
        val b = s.seal(plain)
        assertEquals("HYSYNC1", String(a, 0, 7, Charsets.US_ASCII))
        assertEquals(7 + 16 + 12 + plain.size + 16, a.size)
        assertFalse("a fresh IV per seal", a.contentEquals(b))
        assertFalse(String(a, Charsets.ISO_8859_1).contains("secret"))
        assertArrayEquals(plain, s.open(a))
        assertArrayEquals(plain, s.open(b))
        // same salt for the whole Sealer session (key cache), like desktop
        assertArrayEquals(a.copyOfRange(7, 23), b.copyOfRange(7, 23))
        // a second Sealer opens it (new key derivation)
        assertArrayEquals(plain, Sealer(pass).open(a))
    }

    @Test
    fun emptyPayloadRoundTrips() {
        val s = Sealer(pass)
        val blob = s.seal(ByteArray(0))
        assertEquals(Sealer.MIN_BLOB_BYTES, blob.size)
        assertArrayEquals(ByteArray(0), s.open(blob))
    }

    @Test
    fun wrongPassphraseIsRefused() {
        val a = Sealer(pass).seal("secret".toByteArray())
        assertNull(Sealer("a different passphrase").open(a))
    }

    @Test
    fun tamperedDataIsRefused() {
        val s = Sealer(pass)
        val a = s.seal("secret notes".toByteArray())
        val ct = a.copyOf()
        ct[ct.size - 20] = (ct[ct.size - 20].toInt() xor 1).toByte()
        assertNull(s.open(ct))
        val tag = a.copyOf()
        tag[tag.size - 1] = (tag[tag.size - 1].toInt() xor 1).toByte()
        assertNull(s.open(tag))
        val salt = a.copyOf()
        salt[8] = (salt[8].toInt() xor 1).toByte()
        assertNull("tampered salt (AAD / key)", s.open(salt))
        val iv = a.copyOf()
        iv[7 + 16 + 2] = (iv[7 + 16 + 2].toInt() xor 1).toByte()
        assertNull(s.open(iv))
        val magic = a.copyOf()
        magic[6] = '2'.code.toByte()
        assertNull(s.open(magic))
        assertNotNull(s.open(a))
    }

    @Test
    fun shortAndPlainBlobsAreRefused() {
        val s = Sealer(pass)
        assertNull(s.open(ByteArray(0)))
        assertNull(s.open("HYSYNC1".toByteArray()))
        assertNull(s.open(vectorBlob.copyOf(Sealer.MIN_BLOB_BYTES - 1)))
        assertNull(s.open("{\"plain\":true, \"padding\":\"..............................................\"}".toByteArray()))
        assertFalse(Sealer.isContainer(ByteArray(80)))
        assertTrue(Sealer.isContainer(vectorBlob))
    }

    @Test
    fun passphraseRulesAndWipe() {
        assertTrue(Sealer.passphraseLongEnough("0123456789"))
        assertFalse(Sealer.passphraseLongEnough("012345678"))
        assertFalse(Sealer("short").isUsable())
        val s = Sealer(pass)
        assertTrue(s.isUsable())
        val blob = s.seal("x".toByteArray())
        s.wipe()
        assertFalse(s.isUsable())
        assertNull(s.open(blob))
        try {
            s.seal("x".toByteArray())
            assertTrue("seal after wipe must fail", false)
        } catch (e: IllegalStateException) {
            // expected
        }
    }
}
