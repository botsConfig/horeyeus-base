// Prowseir for Android — small secrets (account token, sync passphrase, saved sign-ins) encrypted with a key that never
// leaves the Android Keystore. by roman a. s. arco
package com.prowseir.browser.data

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

class Secrets(ctx: Context) {
    private val sp = ctx.getSharedPreferences("secrets", Context.MODE_PRIVATE)

    private fun key(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        val gen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        gen.init(KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256).build())
        return gen.generateKey()
    }

    /** Encrypts a text; null when the Keystore refuses. */
    fun seal(value: String): String? = try {
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.ENCRYPT_MODE, key())
        val ct = c.doFinal(value.toByteArray(Charsets.UTF_8))
        Base64.encodeToString(c.iv + ct, Base64.NO_WRAP)
    } catch (e: Exception) { null }

    /** Reverses `seal`; null when the text was not sealed with this phone's key. */
    fun open(blob: String): String? = try {
        val raw = Base64.decode(blob.trim(), Base64.NO_WRAP)
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, 12))
        String(c.doFinal(raw, 12, raw.size - 12), Charsets.UTF_8)
    } catch (e: Exception) { null }

    fun put(name: String, value: String) {
        val sealed = seal(value)
        if (sealed == null) sp.edit().remove(name).apply() else sp.edit().putString(name, sealed).apply()
    }

    fun get(name: String): String? {
        val blob = sp.getString(name, null) ?: return null
        return open(blob)
    }

    fun remove(name: String) { sp.edit().remove(name).apply() }

    companion object {
        private const val ALIAS = "prowseir_secrets"
        const val TOKEN = "account_token"
        const val PASSPHRASE = "sync_passphrase"
    }
}
