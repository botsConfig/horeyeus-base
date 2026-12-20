// Prowseir for Android — HYSYNC1 sealing (PBKDF2 + AES-256-GCM), byte-compatible with the desktop browser. by roman a. s. arco
package com.prowseir.browser.account

import java.security.SecureRandom
import javax.crypto.Cipher
import javax.crypto.SecretKeyFactory
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.PBEKeySpec
import javax.crypto.spec.SecretKeySpec

/**
 * Container: "HYSYNC1" | salt(16) | iv(12) | AES-256-GCM(payload) + tag(16).
 * Key = PBKDF2-HMAC-SHA256(passphrase as UTF-8, salt, 600000). AAD = magic + salt. Fresh IV per seal.
 *
 * Like the desktop Sealer: one random salt per Sealer (so a whole sync costs one PBKDF2 run for uploads plus
 * one per distinct salt it downloads), keys cached per salt. Blocking and slow (PBKDF2): call off the UI thread.
 */
class Sealer(passphrase: String) {
    companion object {
        val MAGIC: ByteArray = "HYSYNC1".toByteArray(Charsets.US_ASCII)
        const val SALT_BYTES = 16
        const val IV_BYTES = 12
        const val TAG_BYTES = 16
        const val ITERATIONS = 600000
        const val MIN_PASSPHRASE_CHARS = 10
        const val MAX_BLOB_BYTES = 20 * 1024 * 1024
        val HEADER_BYTES: Int = MAGIC.size + SALT_BYTES + IV_BYTES
        val MIN_BLOB_BYTES: Int = HEADER_BYTES + TAG_BYTES

        /** True when the bytes look like a HYSYNC1 container (magic and minimum length only). */
        fun isContainer(blob: ByteArray): Boolean {
            if (blob.size < MIN_BLOB_BYTES) return false
            for (i in MAGIC.indices) {
                if (blob[i] != MAGIC[i]) return false
            }
            return true
        }

        /** Minimum length rule for the sync passphrase (counted in characters). */
        fun passphraseLongEnough(passphrase: String): Boolean {
            return passphrase.codePointCount(0, passphrase.length) >= MIN_PASSPHRASE_CHARS
        }

        private fun aadFor(salt: ByteArray): ByteArray {
            val a = ByteArray(MAGIC.size + salt.size)
            System.arraycopy(MAGIC, 0, a, 0, MAGIC.size)
            System.arraycopy(salt, 0, a, MAGIC.size, salt.size)
            return a
        }

        private fun hex(b: ByteArray): String {
            val digits = "0123456789abcdef"
            val sb = StringBuilder(b.size * 2)
            for (x in b) {
                val v = x.toInt() and 0xff
                sb.append(digits[v ushr 4])
                sb.append(digits[v and 15])
            }
            return sb.toString()
        }
    }

    private var pass: CharArray? = passphrase.toCharArray()
    private var sealSalt: ByteArray? = null
    private val keys = HashMap<String, ByteArray>()
    private val random = SecureRandom()

    /** False after [wipe] or when the passphrase is shorter than the minimum. */
    @Synchronized
    fun isUsable(): Boolean {
        val p = pass ?: return false
        return Character.codePointCount(p, 0, p.size) >= MIN_PASSPHRASE_CHARS
    }

    /** Seals [plain]. Throws IllegalStateException when the passphrase is wiped or the key cannot be derived. */
    @Synchronized
    fun seal(plain: ByteArray): ByteArray {
        var salt = sealSalt
        if (salt == null) {
            salt = ByteArray(SALT_BYTES)
            random.nextBytes(salt)
            sealSalt = salt
        }
        val key = keyFor(salt)
        val iv = ByteArray(IV_BYTES)
        random.nextBytes(iv)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(key, "AES"), GCMParameterSpec(TAG_BYTES * 8, iv))
        cipher.updateAAD(aadFor(salt))
        val ct = cipher.doFinal(plain)
        val out = ByteArray(HEADER_BYTES + ct.size)
        System.arraycopy(MAGIC, 0, out, 0, MAGIC.size)
        System.arraycopy(salt, 0, out, MAGIC.size, SALT_BYTES)
        System.arraycopy(iv, 0, out, MAGIC.size + SALT_BYTES, IV_BYTES)
        System.arraycopy(ct, 0, out, HEADER_BYTES, ct.size)
        return out
    }

    /** Opens a container. Null for anything that is not one, a wrong passphrase or tampered data (GCM cannot tell). */
    @Synchronized
    fun open(blob: ByteArray): ByteArray? {
        if (!isContainer(blob)) return null
        try {
            val salt = blob.copyOfRange(MAGIC.size, MAGIC.size + SALT_BYTES)
            val iv = blob.copyOfRange(MAGIC.size + SALT_BYTES, HEADER_BYTES)
            val key = keyFor(salt)
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(key, "AES"), GCMParameterSpec(TAG_BYTES * 8, iv))
            cipher.updateAAD(aadFor(salt))
            return cipher.doFinal(blob, HEADER_BYTES, blob.size - HEADER_BYTES)
        } catch (e: Exception) {
            return null
        }
    }

    /** Forgets the passphrase and every derived key. The Sealer is unusable afterwards. */
    @Synchronized
    fun wipe() {
        val p = pass
        if (p != null) java.util.Arrays.fill(p, '\u0000')
        pass = null
        for (k in keys.values) java.util.Arrays.fill(k, 0.toByte())
        keys.clear()
        sealSalt = null
    }

    private fun keyFor(salt: ByteArray): ByteArray {
        val id = hex(salt)
        val cached = keys[id]
        if (cached != null) return cached
        val p = pass ?: throw IllegalStateException("The sync passphrase is not available.")
        val spec = PBEKeySpec(p, salt, ITERATIONS, 256)
        try {
            val key = SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(spec).encoded
            keys[id] = key
            return key
        } finally {
            spec.clearPassword()
        }
    }
}
