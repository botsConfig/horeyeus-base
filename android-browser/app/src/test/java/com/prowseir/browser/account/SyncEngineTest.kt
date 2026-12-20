// Prowseir for Android — tests for the sync engine against an in-memory server (ported from the desktop suite). by roman a. s. arco
package com.prowseir.browser.account

import java.io.ByteArrayOutputStream
import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

/** In-memory /api/sync: revisions, compare-and-swap, Plus gate, optional one-shot interference. */
class FakeServer {
    class Obj(val blob: ByteArray, val rev: String)

    val objs = LinkedHashMap<String, Obj>()
    var counter = 0
    var plus = true
    var beforeNextPut: (() -> Unit)? = null
}

class FakeTransport(private val s: FakeServer) : SyncTransport {
    override fun get(kind: String): Reply {
        val o = s.objs[kind] ?: return Reply(status = 404)
        return Reply(status = 200, body = o.blob, rev = o.rev)
    }

    override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply {
        val hook = s.beforeNextPut
        if (hook != null) {
            s.beforeNextPut = null
            hook()
        }
        if (kind != "backup" && !s.plus) return Reply(status = 402)
        if (!Sealer.isContainer(blob)) return Reply(status = 415)
        val cur = s.objs[kind]
        val conflict = if (ifMatch.isEmpty()) cur != null else (cur == null || cur.rev != ifMatch)
        if (conflict) return Reply(status = 409, rev = if (cur != null) cur.rev else "")
        s.counter++
        val rev = "r" + s.counter
        s.objs[kind] = FakeServer.Obj(blob, rev)
        return Reply(status = 200, rev = rev)
    }
}

class SyncEngineTest {
    @get:Rule
    val tmp = TemporaryFolder()

    private val pass = "orange kettle seventeen"
    private val bm1 = "https://one.example\tOne\t2026-12-19 09:00\n"
    private val bm2 = "https://two.example\tTwo\t2026-12-19 09:01\n"
    private val bm3 = "https://three.example\tThree\t2026-12-19 09:02\n"

    private fun dev(root: File, name: String): File {
        val d = File(root, name)
        d.mkdirs()
        return d
    }

    private fun paths(root: File, name: String): SyncPaths {
        val d = dev(root, name)
        return SyncPaths(File(d, "bookmarks.tsv"), File(d, "notes_boards.json"), File(d, "vault.bin"), File(d, "state"))
    }

    private fun engine(root: File, name: String, net: SyncTransport, stateName: String = "state"): SyncEngine {
        val p = paths(root, name)
        return SyncEngine(SyncPaths(p.bookmarks, p.notes, p.vault, File(File(root, name), stateName)), net)
    }

    private fun slurp(f: File): ByteArray = if (f.exists()) f.readBytes() else ByteArray(0)

    private fun slurpText(f: File): String = String(slurp(f), Charsets.UTF_8)

    private fun put(f: File, s: String) {
        f.parentFile.mkdirs()
        f.writeBytes(s.toByteArray(Charsets.UTF_8))
    }

    private fun countWith(dir: File, part: String): Int {
        val list = dir.listFiles() ?: return 0
        var n = 0
        for (f in list) if (f.name.contains(part)) n++
        return n
    }

    private fun sync(e: SyncEngine, passphrase: String = pass): Report {
        val s = Sealer(passphrase)
        try {
            return e.syncPlus(s)
        } finally {
            s.wipe()
        }
    }

    private fun vaultBytes(): ByteArray {
        val b = ByteArray(68)
        val head = "HYVAULT1".toByteArray(Charsets.US_ASCII)
        for (i in b.indices) b[i] = if (i < head.size) head[i] else (i * 7 + 200).toByte()
        return b
    }

    @Test
    fun twoDevicesAgainstOneAccount() {
        val root = tmp.newFolder("two")
        val server = FakeServer()
        val net = FakeTransport(server)
        val devA = engine(root, "A", net)
        val devB = engine(root, "B", net)
        put(File(root, "A/bookmarks.tsv"), bm1 + bm2)
        put(File(root, "A/notes_boards.json"), "{\"boards\":[\"A\"]}")
        File(root, "A/vault.bin").writeBytes(vaultBytes())

        // first upload
        var r = sync(devA)
        assertTrue(r.message, r.ok)
        assertEquals(3, server.objs.size)
        for ((_, obj) in server.objs) {
            assertTrue(Sealer.isContainer(obj.blob))
            assertFalse("server holds no plaintext", String(obj.blob, Charsets.ISO_8859_1).contains("one.example"))
        }
        assertTrue(devA.lastSync().isNotEmpty())

        // second device receives everything
        r = sync(devB)
        assertTrue(r.message, r.ok)
        assertEquals(3, r.changed.size)
        assertEquals(bm1 + bm2, slurpText(File(root, "B/bookmarks.tsv")))
        assertArrayEquals(vaultBytes(), slurp(File(root, "B/vault.bin")))

        // nothing changed: nothing happens
        r = sync(devB)
        assertTrue(r.ok)
        assertTrue(r.changed.isEmpty())
        assertEquals("Everything is up to date.", r.message)

        // delete on B reaches A
        put(File(root, "B/bookmarks.tsv"), bm2)
        assertTrue(sync(devB).ok)
        r = sync(devA)
        assertTrue(r.ok)
        assertEquals(bm2, slurpText(File(root, "A/bookmarks.tsv")))

        // both edit notes: the device that syncs second wins, the other copy is kept beside it
        put(File(root, "A/notes_boards.json"), "{\"boards\":[\"A edit\"]}")
        put(File(root, "B/notes_boards.json"), "{\"boards\":[\"B edit\"]}")
        assertTrue(sync(devA).ok)
        r = sync(devB)
        assertTrue(r.message, r.ok)
        assertEquals(1, r.conflicts.size)
        assertEquals(1, countWith(File(root, "B"), "notes_boards.json.sync-conflict-"))
        assertEquals("{\"boards\":[\"B edit\"]}", slurpText(File(root, "B/notes_boards.json")))
        assertTrue(sync(devA).ok)
        assertEquals("{\"boards\":[\"B edit\"]}", slurpText(File(root, "A/notes_boards.json")))

        // another device writes between our download and upload: retry and merge (If-Match conflict)
        put(File(root, "A/bookmarks.tsv"), bm2 + bm3)
        server.beforeNextPut = {
            val s = Sealer(pass)
            server.counter++
            server.objs["bookmarks"] = FakeServer.Obj(s.seal((bm2 + bm1).toByteArray(Charsets.UTF_8)), "r" + server.counter)
        }
        r = sync(devA)
        assertTrue(r.message, r.ok)
        assertEquals(bm2 + bm3 + bm1, slurpText(File(root, "A/bookmarks.tsv")))
        assertNull(server.beforeNextPut)

        // wrong passphrase changes nothing
        val devC = engine(root, "C", net)
        r = sync(devC, "not the right passphrase")
        assertFalse(r.ok)
        assertTrue(r.wrongPassphrase)
        assertFalse(File(root, "C/bookmarks.tsv").exists())
    }

    @Test
    fun joiningASyncedAccountKeepsItsDataAndTheLocalCopy() {
        val root = tmp.newFolder("join")
        val server = FakeServer()
        val net = FakeTransport(server)
        val devA = engine(root, "A", net)
        put(File(root, "A/notes_boards.json"), "{\"boards\":[\"A\"]}")
        assertTrue(sync(devA).ok)
        val devB = engine(root, "B", net)
        put(File(root, "B/notes_boards.json"), "{\"boards\":[\"B own\"]}")
        put(File(root, "B/bookmarks.tsv"), bm3)
        val r = sync(devB)
        assertTrue(r.message, r.ok)
        // account copy wins on a first sync, B's own notes are kept beside it, B's bookmark is added (union)
        assertEquals("{\"boards\":[\"A\"]}", slurpText(File(root, "B/notes_boards.json")))
        assertEquals(1, countWith(File(root, "B"), "notes_boards.json.sync-conflict-"))
        assertEquals(bm3, slurpText(File(root, "B/bookmarks.tsv")))
        assertTrue(sync(devA).ok)
        assertEquals(bm3, slurpText(File(root, "A/bookmarks.tsv")))
    }

    @Test
    fun freeAccountCannotSyncButBacksUpAndRestores() {
        val root = tmp.newFolder("free")
        val server = FakeServer()
        server.plus = false
        val net = FakeTransport(server)
        put(File(root, "A/bookmarks.tsv"), bm1 + bm2)
        put(File(root, "A/notes_boards.json"), "{\"boards\":[\"A\"]}")
        File(root, "A/vault.bin").writeBytes(vaultBytes())
        val freeA = engine(root, "A", net, "state-free")

        var r = sync(freeA)
        assertFalse(r.ok)
        assertTrue(r.plusRequired)

        val sa = Sealer(pass)
        r = freeA.backupFree(sa)
        assertTrue(r.message, r.ok)
        assertEquals(1, server.objs.size)
        assertTrue(server.objs.containsKey("backup"))
        assertTrue(freeA.lastBackup().isNotEmpty())
        assertTrue("second backup replaces the first", freeA.backupFree(sa).ok)
        assertEquals("r2", server.objs["backup"]!!.rev)

        val freeD = engine(root, "D", net)
        put(File(root, "D/notes_boards.json"), "{\"boards\":[\"D\"]}")
        val sd = Sealer(pass)
        r = freeD.restoreFree(sd)
        assertTrue(r.message, r.ok)
        assertEquals(3, r.changed.size)
        assertEquals(bm1 + bm2, slurpText(File(root, "D/bookmarks.tsv")))
        assertEquals("{\"boards\":[\"A\"]}", slurpText(File(root, "D/notes_boards.json")))
        assertArrayEquals(vaultBytes(), slurp(File(root, "D/vault.bin")))
        assertEquals(1, countWith(File(root, "D"), "notes_boards.json.before-restore-"))
        // restoring again: already matches
        r = freeD.restoreFree(sd)
        assertTrue(r.ok)
        assertTrue(r.changed.isEmpty())
        // wrong passphrase
        r = freeD.restoreFree(Sealer("wrong passphrase here"))
        assertFalse(r.ok)
        assertTrue(r.wrongPassphrase)
        sa.wipe()
        sd.wipe()
    }

    @Test
    fun noBackupYet() {
        val root = tmp.newFolder("nobackup")
        val e = engine(root, "A", FakeTransport(FakeServer()))
        val r = e.restoreFree(Sealer(pass))
        assertFalse(r.ok)
        assertEquals("There is no backup on your account yet.", r.message)
    }

    private fun bundlePart(out: ByteArrayOutputStream, name: String, data: ByteArray) {
        out.write((name + "\n" + data.size + "\n").toByteArray(Charsets.US_ASCII))
        out.write(data)
    }

    @Test
    fun backupBundleLayoutIsTheDesktopOne() {
        val root = tmp.newFolder("bundle")
        val server = FakeServer()
        val net = FakeTransport(server)
        put(File(root, "A/bookmarks.tsv"), bm1)
        File(root, "A/vault.bin").writeBytes(vaultBytes())
        // notes missing on purpose: desktop writes a zero-length part
        val s = Sealer(pass)
        assertTrue(engine(root, "A", net).backupFree(s).ok)

        val expected = ByteArrayOutputStream()
        expected.write("HYBUNDLE1\n".toByteArray(Charsets.US_ASCII))
        bundlePart(expected, "bookmarks", bm1.toByteArray(Charsets.UTF_8))
        bundlePart(expected, "notes", ByteArray(0))
        bundlePart(expected, "vault", vaultBytes())
        assertArrayEquals(expected.toByteArray(), s.open(server.objs["backup"]!!.blob))

        // a bundle built by "desktop" restores on the phone
        val desktop = FakeServer()
        val dBundle = ByteArrayOutputStream()
        dBundle.write("HYBUNDLE1\n".toByteArray(Charsets.US_ASCII))
        bundlePart(dBundle, "bookmarks", (bm2 + bm3).toByteArray(Charsets.UTF_8))
        bundlePart(dBundle, "notes", "{\"boards\":[\"from desktop\"]}".toByteArray(Charsets.UTF_8))
        bundlePart(dBundle, "vault", vaultBytes())
        desktop.objs["backup"] = FakeServer.Obj(Sealer(pass).seal(dBundle.toByteArray()), "d1")
        val phone = engine(root, "P", FakeTransport(desktop))
        val r = phone.restoreFree(s)
        assertTrue(r.message, r.ok)
        assertEquals(bm2 + bm3, slurpText(File(root, "P/bookmarks.tsv")))
        assertEquals("{\"boards\":[\"from desktop\"]}", slurpText(File(root, "P/notes_boards.json")))
        assertArrayEquals(vaultBytes(), slurp(File(root, "P/vault.bin")))
    }

    @Test
    fun damagedBundleIsRefused() {
        val root = tmp.newFolder("damaged")
        val server = FakeServer()
        val s = Sealer(pass)
        server.objs["backup"] = FakeServer.Obj(s.seal("not a bundle at all".toByteArray()), "r1")
        val r = engine(root, "A", FakeTransport(server)).restoreFree(s)
        assertFalse(r.ok)
        assertEquals("The backup is damaged.", r.message)
        val over = FakeServer()
        over.objs["backup"] = FakeServer.Obj(s.seal("HYBUNDLE1\nnotes\n999\nshort".toByteArray()), "r1")
        assertFalse(engine(root, "B", FakeTransport(over)).restoreFree(s).ok)
    }

    @Test
    fun shortPassphraseIsRefusedBeforeAnyRequest() {
        val root = tmp.newFolder("short")
        val server = FakeServer()
        val e = engine(root, "A", FakeTransport(server))
        val s = Sealer("short")
        assertFalse(e.syncPlus(s).ok)
        assertFalse(e.backupFree(s).ok)
        assertFalse(e.restoreFree(s).ok)
        assertTrue(server.objs.isEmpty())
    }

    @Test
    fun serverErrorsAreReported() {
        val root = tmp.newFolder("errors")
        val signedOut = object : SyncTransport {
            override fun get(kind: String): Reply = Reply(status = 401, error = "Sign in to your HoreYeuS account first.")
            override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply = Reply(status = 401)
        }
        val r = sync(engine(root, "A", signedOut))
        assertFalse(r.ok)
        assertTrue(r.authRequired)
        assertEquals("Sign in to your HoreYeuS account first.", r.message)
        val offline = object : SyncTransport {
            override fun get(kind: String): Reply = Reply(status = 0, error = "Can't reach horeyeus.com (offline?)")
            override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply = Reply(status = 0)
        }
        val r2 = sync(engine(root, "B", offline))
        assertFalse(r2.ok)
        assertEquals("Can't reach horeyeus.com (offline?)", r2.message)
        val odd = object : SyncTransport {
            override fun get(kind: String): Reply = Reply(status = 500)
            override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply = Reply(status = 500)
        }
        assertEquals("horeyeus.com answered HTTP 500.", sync(engine(root, "C", odd)).message)
    }

    @Test
    fun keepsTryingThenGivesUpOnEndlessConflicts() {
        val root = tmp.newFolder("race")
        val server = FakeServer()
        val net = object : SyncTransport {
            val inner = FakeTransport(server)
            override fun get(kind: String): Reply = inner.get(kind)
            override fun put(kind: String, blob: ByteArray, ifMatch: String): Reply = Reply(status = 409)
        }
        put(File(root, "A/bookmarks.tsv"), bm1)
        val r = sync(engine(root, "A", net))
        assertFalse(r.ok)
        assertTrue(r.message.startsWith("Other devices kept syncing"))
        assertNotNull(r.message)
    }

    @Test
    fun mergeWholeMatchesDesktop() {
        val none = ByteArray(0)
        val l = "local".toByteArray()
        val rm = "remote".toByteArray()
        var m = mergeWhole("", l, "hl", false, none, "")
        assertTrue(m.upload && !m.writeLocal && m.result.contentEquals(l))
        m = mergeWhole("hb", l, "hb", true, rm, "hr")
        assertTrue(!m.upload && m.writeLocal && m.result.contentEquals(rm) && m.loser.isEmpty())
        m = mergeWhole("hb", l, "hl", true, rm, "hb")
        assertTrue(m.upload && !m.writeLocal && m.result.contentEquals(l))
        m = mergeWhole("hb", l, "hl", true, rm, "hr")
        assertTrue(m.upload && m.result.contentEquals(l) && m.loser.contentEquals(rm))
        m = mergeWhole("", l, "hl", true, rm, "hr")
        assertTrue(m.writeLocal && m.result.contentEquals(rm) && m.loser.contentEquals(l))
        m = mergeWhole("", none, "he", true, rm, "hr")
        assertTrue(m.writeLocal && m.result.contentEquals(rm) && m.loser.isEmpty())
    }

    // ── HttpSyncTransport / AccountApi over a fake connection ──

    @Test
    fun httpTransportSendsDesktopRequests() {
        val f = FakeFactory(200, "{\"ok\":true,\"rev\":\"e12\"}")
        val t = HttpSyncTransport("https://horeyeus.com/", "tok123", f::open)
        val blob = ByteArray(60) { it.toByte() }
        val r = t.put("notes", blob, "abc-1")
        assertEquals(200, r.status)
        assertEquals("e12", r.rev)
        val c = f.made[0]
        assertEquals("https://horeyeus.com/api/sync?kind=notes", c.url.toString())
        assertEquals("POST", c.requestMethod)
        assertEquals("Bearer tok123", c.getRequestProperty("Authorization"))
        assertEquals("\"abc-1\"", c.getRequestProperty("If-Match"))
        assertEquals("application/octet-stream", c.getRequestProperty("Content-Type"))
        assertArrayEquals(blob, c.sent.toByteArray())

        // first upload: no If-Match header
        t.put("notes", blob, "")
        assertNull(f.made[1].getRequestProperty("If-Match"))
    }

    @Test
    fun httpTransportReadsRevisionHeaderAndErrors() {
        val ok = FakeFactory(200, "BLOB", mapOf("x-sync-rev" to "etag9"))
        val g = HttpSyncTransport("https://horeyeus.com", "tok", ok::open).get("backup")
        assertEquals(200, g.status)
        assertEquals("etag9", g.rev)
        assertEquals("BLOB", String(g.body))
        assertEquals("GET", ok.made[0].requestMethod)
        assertNull(ok.made[0].getRequestProperty("If-Match"))

        val missing = FakeFactory(404, "{\"error\":\"NOT_FOUND\"}")
        val m = HttpSyncTransport("https://horeyeus.com", "tok", missing::open).get("backup")
        assertEquals(404, m.status)
        assertEquals("NOT_FOUND", m.error)

        val plusReq = FakeFactory(402, "{\"error\":\"PLUS_REQUIRED\",\"message\":\"Syncing between devices is part of HOR EYE US Plus.\"}")
        val p = HttpSyncTransport("https://horeyeus.com", "tok", plusReq::open).put("notes", ByteArray(60), "")
        assertEquals(402, p.status)
        assertEquals("Syncing between devices is part of HOR EYE US Plus.", p.error)

        val conflict = FakeFactory(409, "{\"error\":\"CONFLICT\",\"rev\":\"cur-1\"}")
        val c = HttpSyncTransport("https://horeyeus.com", "tok", conflict::open).put("notes", ByteArray(60), "old")
        assertEquals(409, c.status)
        assertEquals("cur-1", c.rev)
    }

    @Test
    fun httpTransportRefusesBadSetup() {
        val f = FakeFactory(200, "")
        assertEquals(0, HttpSyncTransport("https://horeyeus.com", "", f::open).get("notes").status)
        assertEquals(0, HttpSyncTransport("http://evil.example", "tok", f::open).get("notes").status)
        assertEquals(0, HttpSyncTransport("https://horeyeus.com", "tok", f::open).get("../x").status)
        assertTrue(f.made.isEmpty())
    }
}
