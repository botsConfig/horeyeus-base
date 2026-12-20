// Prowseir for Android — the saved sign-ins on disk: one file, encrypted with the Keystore key from
// Secrets.kt, rewritten atomically. by roman a. s. arco
package com.prowseir.browser.data

import java.io.File

class Vault(private val file: File, private val secrets: Secrets) {
    private var book: LoginBook? = null

    private fun loaded(): LoginBook {
        book?.let { return it }
        var b = LoginBook()
        if (file.exists()) {
            val json = try { secrets.open(file.readText()) } catch (e: Exception) { null }
            val parsed = if (json == null) null else try { LoginBook.fromJson(json) } catch (e: Exception) { null }
            // A file this phone can no longer decrypt (its key is gone) is kept aside, never overwritten.
            if (parsed == null) file.renameTo(File(file.parentFile, file.name + ".unreadable")) else b = parsed
        }
        book = b
        return b
    }

    @Synchronized fun <T> read(f: (LoginBook) -> T): T = f(loaded())

    /** Changes the list and stores it. Returns false when it could not be written; the change is then undone. */
    @Synchronized fun write(f: (LoginBook) -> Unit): Boolean {
        val b = loaded()
        val before = b.toJson()
        f(b)
        val ok = try {
            val sealed = secrets.seal(b.toJson())
            if (sealed == null) false else {
                val tmp = File(file.parentFile, file.name + ".tmp")
                tmp.writeText(sealed)
                tmp.renameTo(file)
            }
        } catch (e: Exception) { false }
        if (!ok) book = try { LoginBook.fromJson(before) } catch (e: Exception) { b }
        return ok
    }
}
