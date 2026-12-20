// Prowseir for Android — the update manifest and its strict parser (pure JVM). by roman a. s. arco
package com.prowseir.browser.update

import org.json.JSONObject
import java.net.URL

/** One downloadable build: what the server offers and what the APK must match before it is installed. */
data class UpdateManifest(
    val version: String,
    val versionCode: Long,
    val sha256: String,
    val size: Long,
    val url: String,
    val notes: String
)

object UpdateManifests {
    const val MANIFEST_URL = "https://horeyeus.com/prowseir/android/manifest.json"
    const val MAX_APK: Long = 200L * 1024L * 1024L
    private const val DEFAULT_APK = "prowseir.apk"
    private const val MAX_NOTES = 4000
    private const val MAX_VERSION = 40
    private val SHA256 = Regex("[0-9a-f]{64}")

    /**
     * Parses and checks a manifest; null when it is unusable.
     *
     * {"version":"1.0.1","versionCode":2,"notes":"...","sha256":"<hex>","size":N,"url":"prowseir.apk",
     *  "abis":{"arm64-v8a":{"sha256":"...","size":N,"url":"..."}}}
     *
     * The first ABI of [abis] (the phone's preference order) that has an entry in "abis" wins and its
     * sha256/size/url replace the top-level ones. Without a matching entry the top-level ones are used.
     * The resolved URL (relative to [base]) must be https.
     */
    fun parse(json: String, abis: List<String>, base: String = MANIFEST_URL): UpdateManifest? {
        try {
            val o = JSONObject(json)
            val code = o.getLong("versionCode")
            if (code <= 0L) return null

            var sha = str(o, "sha256")
            var size = o.optLong("size", 0L)
            var rel = str(o, "url")

            val perAbi = o.optJSONObject("abis")
            if (perAbi != null) {
                for (abi in abis) {
                    val e = perAbi.optJSONObject(abi)
                    if (e == null) continue
                    sha = str(e, "sha256") ?: sha
                    size = e.optLong("size", 0L)
                    rel = str(e, "url") ?: rel
                    break
                }
            }

            val hash = (sha ?: return null).trim().lowercase()
            if (!SHA256.matches(hash)) return null
            if (size < 0L || size > MAX_APK) return null

            val resolved = URL(URL(base), (rel ?: DEFAULT_APK).trim()).toString()
            if (!resolved.startsWith("https://")) return null

            val version = clean(str(o, "version") ?: code.toString(), MAX_VERSION)
            val notes = clean(str(o, "notes") ?: "", MAX_NOTES)
            return UpdateManifest(if (version.isEmpty()) code.toString() else version, code, hash, size, resolved, notes)
        } catch (e: Exception) {
            return null
        }
    }

    /** A string field, or null when it is missing or JSON null. */
    private fun str(o: JSONObject, key: String): String? {
        if (o.isNull(key)) return null
        val v = o.optString(key, "").trim()
        return if (v.isEmpty()) null else v
    }

    /** Drops control characters (keeps newlines in notes) and caps the length. */
    private fun clean(s: String, max: Int): String {
        val b = StringBuilder()
        for (ch in s) {
            if (ch == '\n' || ch >= ' ' && ch != '\u007f') b.append(ch)
            if (b.length >= max) break
        }
        return b.toString().trim()
    }
}
