// Prowseir for Android — encrypted sync engine (Plus three-way sync + free backup), port of the desktop sync.hpp. by roman a. s. arco
package com.prowseir.browser.account

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.TreeMap

// ── Transport ───────────────────────────────────────────────────────────────

/** One answer from /api/sync. status 0 = no answer. */
class Reply(
    val status: Int = 0,
    /** The blob (GET of a kind) or JSON. */
    val body: ByteArray = ByteArray(0),
    /** Revision of the stored blob. */
    val rev: String = "",
    /** Human-readable reason when the request failed. */
    val error: String = "",
)

interface SyncTransport {
    fun get(kind: String): Reply
    /** [ifMatch] empty = first upload (the blob must not exist yet); else replace exactly that revision. */
    fun put(kind: String, blob: ByteArray, ifMatch: String): Reply
    /** GET /api/sync without a kind: JSON { plus, used, limit, items }. Optional. */
    fun list(): Reply {
        return Reply(error = "Not supported.")
    }
}

/** HTTPS to <origin>/api/sync with the account token as Bearer. Blocking; connections come from [open]. */
class HttpSyncTransport(origin: String, private val token: String, private val open: (String) -> HttpURLConnection) : SyncTransport {
    private val base: String = origin.trim().trimEnd('/')

    override fun get(kind: String): Reply {
        return call(kind, null, "")
    }

    override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply {
        return call(kind, blob, ifMatch)
    }

    override fun list(): Reply {
        return call("", null, "")
    }

    private fun call(kind: String, upload: ByteArray?, ifMatch: String): Reply {
        var kindOk = true
        for (c in kind) {
            if (c !in 'a'..'z') kindOk = false
        }
        if (!kindOk || token.isEmpty() || !Http.isSafeOrigin(base) || (kind.isEmpty() && upload != null)) {
            return Reply(error = "Sync is not set up correctly.")
        }
        val url = if (kind.isEmpty()) "$base/api/sync" else "$base/api/sync?kind=$kind"
        val r = Http.request(
            open, url, if (upload != null) "POST" else "GET", token,
            upload, if (upload != null) "application/octet-stream" else null, if (upload != null) ifMatch else null,
        )
        if (r.status == 0) return Reply(status = 0, error = r.error)
        return Reply(status = r.status, body = r.body, rev = r.rev, error = r.error)
    }
}

// ── Files and state ─────────────────────────────────────────────────────────

/** The synced files and the folder that holds the sync state (base copies, revisions). */
data class SyncPaths(val bookmarks: File, val notes: File, val vault: File, val stateDir: File)

/** What a run did. Mirrors the desktop Report. */
class Report {
    var ok: Boolean = false
    /** 402: device-to-device sync needs HOR EYE US Plus. */
    var plusRequired: Boolean = false
    /** The account's data was sealed with another passphrase. */
    var wrongPassphrase: Boolean = false
    /** 401: the saved sign-in is no longer valid. */
    var authRequired: Boolean = false
    var message: String = ""
    /** Kinds rewritten on this device ("bookmarks", "notes", "vault"). */
    val changed: MutableList<String> = ArrayList()
    /** File names for which a .sync-conflict copy was kept. */
    val conflicts: MutableList<String> = ArrayList()
}

internal object SyncFiles {
    val EMPTY: ByteArray = ByteArray(0)

    /** Missing file = empty. Null when unreadable or larger than the 20 MB limit. */
    fun read(f: File): ByteArray? {
        try {
            if (!f.exists()) return EMPTY
            val size = f.length()
            if (size > Sealer.MAX_BLOB_BYTES) return null
            val input = FileInputStream(f)
            try {
                val out = ByteArrayOutputStream(if (size > 0L) size.toInt() else 16)
                val buf = ByteArray(32 * 1024)
                while (true) {
                    val n = input.read(buf)
                    if (n < 0) break
                    out.write(buf, 0, n)
                    if (out.size() > Sealer.MAX_BLOB_BYTES) return null
                }
                return out.toByteArray()
            } finally {
                input.close()
            }
        } catch (e: Exception) {
            return null
        }
    }

    /** Temp file + rename; private files are readable by the owner only. */
    fun writeAtomic(p: File, data: ByteArray, privateFile: Boolean): Boolean {
        val tmp = File(p.path + ".sync-tmp")
        try {
            val parent = p.parentFile
            if (parent != null) parent.mkdirs()
            FileOutputStream(tmp).use { out ->
                out.write(data)
                out.flush()
                try {
                    out.fd.sync()
                } catch (e: Exception) {
                    // not every file system supports it
                }
            }
            if (privateFile) {
                tmp.setReadable(false, false)
                tmp.setReadable(true, true)
                tmp.setWritable(false, false)
                tmp.setWritable(true, true)
            }
            try {
                Files.move(tmp.toPath(), p.toPath(), StandardCopyOption.ATOMIC_MOVE)
            } catch (e: Exception) {
                Files.move(tmp.toPath(), p.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
            return true
        } catch (e: Exception) {
            try {
                tmp.delete()
            } catch (e2: Exception) {
                // nothing to do
            }
            return false
        }
    }

    fun stamp(): String {
        val f = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US)
        f.timeZone = TimeZone.getTimeZone("UTC")
        return f.format(Date())
    }

    fun hashHex(b: ByteArray): String {
        val h = MessageDigest.getInstance("SHA-256").digest(b)
        val digits = "0123456789abcdef"
        val sb = StringBuilder(h.size * 2)
        for (x in h) {
            val v = x.toInt() and 0xff
            sb.append(digits[v ushr 4])
            sb.append(digits[v and 15])
        }
        return sb.toString()
    }

    /** Byte-exact String view (ISO-8859-1): merging works on '\n' and '\t' only, so no byte is ever changed. */
    fun latin1(b: ByteArray): String = String(b, Charsets.ISO_8859_1)

    fun fromLatin1(s: String): ByteArray = s.toByteArray(Charsets.ISO_8859_1)
}

/** Small "key=value" file per account: revisions, base hashes, last sync time. Same file name as the desktop. */
internal class SyncState(private val dir: File) {
    private val kv = TreeMap<String, String>()

    init {
        val raw = SyncFiles.read(File(dir, "state.ini"))
        if (raw != null) {
            for (line in String(raw, Charsets.UTF_8).split('\n')) {
                val eq = line.indexOf('=')
                if (eq > 0) kv[line.substring(0, eq)] = line.substring(eq + 1).trimEnd('\r')
            }
        }
    }

    fun directory(): File = dir

    fun get(k: String): String = kv[k] ?: ""

    fun set(k: String, v: String) {
        kv[k] = v
    }

    fun save(): Boolean {
        val sb = StringBuilder()
        for ((k, v) in kv) sb.append(k).append('=').append(v).append('\n')
        return SyncFiles.writeAtomic(File(dir, "state.ini"), sb.toString().toByteArray(Charsets.UTF_8), true)
    }
}

// ── Whole-file merge ────────────────────────────────────────────────────────

internal class WholeMerge(
    /** Content both sides should hold afterwards. */
    val result: ByteArray,
    /** Result differs from the remote copy. */
    val upload: Boolean,
    val writeLocal: Boolean,
    /** Non-empty: the other side's copy, to keep next to the file. */
    val loser: ByteArray,
)

/**
 * Whole-file three-way merge by content hash. [baseHash] is empty before the first sync: then an existing
 * account copy wins (joining a synced set must not overwrite it) and the local copy is kept.
 */
internal fun mergeWhole(
    baseHash: String,
    local: ByteArray,
    localHash: String,
    hasRemote: Boolean,
    remote: ByteArray,
    remoteHash: String,
): WholeMerge {
    val none = SyncFiles.EMPTY
    if (!hasRemote) return WholeMerge(local, local.isNotEmpty(), false, none)
    if (local.isEmpty() || localHash == remoteHash) return WholeMerge(remote, false, localHash != remoteHash, none)
    if (baseHash.isNotEmpty() && localHash == baseHash) return WholeMerge(remote, false, true, none)
    if (baseHash.isNotEmpty() && remoteHash == baseHash) return WholeMerge(local, true, false, none)
    return if (baseHash.isEmpty()) WholeMerge(remote, false, true, local) else WholeMerge(local, true, false, remote)
}

// ── Engine ──────────────────────────────────────────────────────────────────

/**
 * Plus: three-way sync of bookmarks, notes and the vault file against horeyeus.com/api/sync.
 * Free: one encrypted "backup" bundle of the same three files (kind "backup").
 * Everything is blocking; run it off the UI thread. The caller owns the [Sealer] and wipes it afterwards.
 * Notes and vault are opaque files here (the phone has no UI for them); bookmarks.tsv is
 * "url \t title \t added_at" per line.
 */
class SyncEngine(private val paths: SyncPaths, private val net: SyncTransport) {
    private val state = SyncState(paths.stateDir)

    /** UTC "yyyyMMdd-HHmmss" of the last full Plus sync, "" if never. */
    @Synchronized
    fun lastSync(): String = state.get("last_sync")

    /** UTC "yyyyMMdd-HHmmss" of the last free backup, "" if never. */
    @Synchronized
    fun lastBackup(): String = state.get("last_backup")

    @Synchronized
    fun syncPlus(sealer: Sealer): Report {
        val rep = Report()
        if (!sealer.isUsable()) {
            rep.message = passphraseText()
            return rep
        }
        for (kind in KINDS) {
            if (!syncKind(kind, sealer, rep)) return rep
        }
        state.set("last_sync", SyncFiles.stamp())
        state.save()
        rep.ok = true
        rep.message = if (rep.changed.isEmpty()) "Everything is up to date." else "Synced."
        return rep
    }

    /** Free accounts: one sealed bundle of all three files, uploaded as kind "backup". */
    @Synchronized
    fun backupFree(sealer: Sealer): Report {
        val rep = Report()
        if (!sealer.isUsable()) {
            rep.message = passphraseText()
            return rep
        }
        val bundle = ByteArrayOutputStream()
        bundle.write(BUNDLE_HEAD)
        for (kind in KINDS) {
            val data = SyncFiles.read(fileFor(kind))
            if (data == null) {
                rep.message = "Cannot read $kind."
                return rep
            }
            bundle.write(kind.toByteArray(Charsets.US_ASCII))
            bundle.write('\n'.code)
            bundle.write(data.size.toString().toByteArray(Charsets.US_ASCII))
            bundle.write('\n'.code)
            bundle.write(data)
        }
        val plain = bundle.toByteArray()
        val blob: ByteArray = try {
            sealer.seal(plain)
        } catch (e: Exception) {
            rep.message = "Cannot encrypt the backup."
            return rep
        } finally {
            java.util.Arrays.fill(plain, 0.toByte())
        }
        for (attempt in 0 until 2) {
            val head = net.get("backup")
            if (head.status != 200 && head.status != 404) return fail(rep, head)
            val put = net.put("backup", blob, if (head.status == 200) head.rev else "")
            if (put.status == 409) continue
            if (put.status != 200) return fail(rep, put)
            state.set("last_backup", SyncFiles.stamp())
            state.save()
            rep.ok = true
            rep.message = "Encrypted backup saved."
            return rep
        }
        rep.message = "Another device was saving a backup at the same time. Try again."
        return rep
    }

    /** Restores the backup; the current files are kept as "<name>.before-restore-<time>". */
    @Synchronized
    fun restoreFree(sealer: Sealer): Report {
        val rep = Report()
        if (!sealer.isUsable()) {
            rep.message = passphraseText()
            return rep
        }
        val got = net.get("backup")
        if (got.status == 404) {
            rep.message = "There is no backup on your account yet."
            return rep
        }
        if (got.status != 200) return fail(rep, got)
        val bundle = sealer.open(got.body)
        if (bundle == null) {
            rep.wrongPassphrase = true
            rep.message = "This sync passphrase does not open your backup."
            return rep
        }
        val parts = parseBundle(bundle)
        java.util.Arrays.fill(bundle, 0.toByte())
        if (parts == null) {
            rep.message = "The backup is damaged."
            return rep
        }
        val stamp = SyncFiles.stamp()
        for (kind in KINDS) {
            val data = parts[kind] ?: continue
            val path = fileFor(kind)
            val current = SyncFiles.read(path) ?: SyncFiles.EMPTY
            if (current.contentEquals(data)) continue
            if (current.isNotEmpty()) SyncFiles.writeAtomic(File(path.path + ".before-restore-" + stamp), current, true)
            if (!SyncFiles.writeAtomic(path, data, kind != "bookmarks")) {
                rep.message = "Cannot write $kind."
                return rep
            }
            rep.changed.add(kind)
        }
        rep.ok = true
        rep.message = if (rep.changed.isEmpty()) "This device already matches the backup." else "Backup restored."
        return rep
    }

    // ── internals ──

    private fun fileFor(kind: String): File {
        return when (kind) {
            "bookmarks" -> paths.bookmarks
            "notes" -> paths.notes
            else -> paths.vault
        }
    }

    private fun passphraseText(): String {
        return "The sync passphrase needs at least " + Sealer.MIN_PASSPHRASE_CHARS + " characters."
    }

    private fun failText(r: Reply): String {
        if (r.error.isNotEmpty()) return r.error
        return "horeyeus.com answered HTTP " + r.status + "."
    }

    private fun fail(rep: Report, r: Reply): Report {
        rep.message = failText(r)
        if (r.status == 401) rep.authRequired = true
        return rep
    }

    private fun syncKind(kind: String, sealer: Sealer, rep: Report): Boolean {
        val path = fileFor(kind)
        val privateFile = kind != "bookmarks"
        for (attempt in 0 until 3) {
            val got = net.get(kind)
            val hasRemote = got.status == 200
            if (!hasRemote && got.status != 404) {
                fail(rep, got)
                return false
            }
            var remote = SyncFiles.EMPTY
            if (hasRemote) {
                val opened = sealer.open(got.body)
                if (opened == null) {
                    rep.wrongPassphrase = true
                    rep.message = "Your account's $kind were sealed with a different sync passphrase."
                    return false
                }
                remote = opened
            }
            val local = SyncFiles.read(path)
            if (local == null) {
                rep.message = "Cannot read $kind on this device."
                return false
            }

            val result: ByteArray
            var loser = SyncFiles.EMPTY
            val upload: Boolean
            val writeLocal: Boolean
            if (kind == "bookmarks") {
                val base = SyncFiles.read(File(state.directory(), "base_bookmarks.tsv")) ?: SyncFiles.EMPTY
                result = SyncFiles.fromLatin1(
                    BookmarksMerge.merge(SyncFiles.latin1(base), SyncFiles.latin1(local), SyncFiles.latin1(remote)),
                )
                upload = if (!hasRemote) result.isNotEmpty() else !result.contentEquals(remote)
                writeLocal = !result.contentEquals(local)
            } else {
                val m = mergeWhole(
                    state.get("hash.$kind"), local, SyncFiles.hashHex(local), hasRemote, remote,
                    if (hasRemote) SyncFiles.hashHex(remote) else "",
                )
                result = m.result
                upload = m.upload
                writeLocal = m.writeLocal
                loser = m.loser
            }

            var rev = got.rev
            if (upload) {
                val blob: ByteArray = try {
                    sealer.seal(result)
                } catch (e: Exception) {
                    rep.message = "Cannot encrypt $kind."
                    return false
                }
                val put = net.put(kind, blob, if (hasRemote) got.rev else "")
                if (put.status == 409) continue // another device synced in between: merge again
                if (put.status == 402) {
                    rep.plusRequired = true
                    rep.message = "Syncing between devices is part of HOR EYE US Plus. Free accounts keep one encrypted backup."
                    return false
                }
                if (put.status != 200) {
                    fail(rep, put)
                    return false
                }
                rev = put.rev
            }
            if (writeLocal) {
                // The user may have edited the file while we were talking to the server: then leave it,
                // the next sync merges that edit.
                val again = SyncFiles.read(path)
                if (again == null || !again.contentEquals(local)) {
                    rep.message = "Changes were made during sync; they will sync next time."
                    return true
                }
                if (loser.isNotEmpty()) {
                    SyncFiles.writeAtomic(File(path.path + ".sync-conflict-" + SyncFiles.stamp()), loser, privateFile)
                    rep.conflicts.add(path.name)
                }
                if (!SyncFiles.writeAtomic(path, result, privateFile)) {
                    rep.message = "Cannot write $kind."
                    return false
                }
                rep.changed.add(kind)
            } else if (loser.isNotEmpty()) {
                SyncFiles.writeAtomic(File(path.path + ".sync-conflict-" + SyncFiles.stamp()), loser, privateFile)
                rep.conflicts.add(path.name)
            }
            state.set("rev.$kind", rev)
            if (kind == "bookmarks") SyncFiles.writeAtomic(File(state.directory(), "base_bookmarks.tsv"), result, true)
            else state.set("hash.$kind", SyncFiles.hashHex(result))
            state.save()
            return true
        }
        rep.message = "Other devices kept syncing at the same time. Try again in a moment."
        return false
    }

    private fun indexOfByte(b: ByteArray, value: Int, from: Int): Int {
        var i = from
        while (i < b.size) {
            if (b[i].toInt() == value) return i
            i++
        }
        return -1
    }

    /** "HYBUNDLE1\n" then per file: name \n size \n data. Null when damaged. */
    private fun parseBundle(b: ByteArray): Map<String, ByteArray>? {
        if (b.size < BUNDLE_HEAD.size) return null
        for (i in BUNDLE_HEAD.indices) {
            if (b[i] != BUNDLE_HEAD[i]) return null
        }
        val parts = HashMap<String, ByteArray>()
        var p = BUNDLE_HEAD.size
        while (p < b.size) {
            val nl1 = indexOfByte(b, '\n'.code, p)
            if (nl1 < 0) return null
            val name = String(b, p, nl1 - p, Charsets.US_ASCII)
            val nl2 = indexOfByte(b, '\n'.code, nl1 + 1)
            if (nl2 < 0) return null
            val len = String(b, nl1 + 1, nl2 - nl1 - 1, Charsets.US_ASCII).toLongOrNull() ?: return null
            if (len < 0L || nl2 + 1L + len > b.size.toLong()) return null
            if (name != "bookmarks" && name != "notes" && name != "vault") return null
            val end = nl2 + 1 + len.toInt()
            parts[name] = b.copyOfRange(nl2 + 1, end)
            p = end
        }
        return parts
    }

    companion object {
        private val KINDS: List<String> = listOf("bookmarks", "notes", "vault")
        private val BUNDLE_HEAD: ByteArray = "HYBUNDLE1\n".toByteArray(Charsets.US_ASCII)
    }
}
