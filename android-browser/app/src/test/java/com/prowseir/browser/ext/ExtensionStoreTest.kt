// Prowseir for Android — unit tests for the on-disk extension store, the injection script and the store API client. by roman a. s. arco
package com.prowseir.browser.ext

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.json.JSONObject
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.net.HttpURLConnection
import java.net.URL

class ExtensionStoreTest {

    @get:Rule
    val tmp = TemporaryFolder()

    private fun storeDir(): File = File(tmp.root, "extensions")

    private fun wiki(): Pext = Pext(
        id = "",
        name = "Wiki Booster",
        description = "Enhances Wikipedia articles live",
        sitePattern = "wikipedia.org",
        jsCode = "console.log('wiki live');",
        cssCode = "p { line-height: 1.7; }",
        global = false
    )

    @Test
    fun installAppliesDesktopDefaultsAndWritesAPextFile() {
        val store = ExtensionStore(storeDir())
        val saved = store.installOrUpdate(wiki())
        assertEquals("wiki-booster", saved.id)
        assertEquals("Wiki Booster", saved.name)
        assertEquals("1.0.0", saved.version.ifEmpty { "1.0.0" })
        assertEquals("wikipedia.org", saved.sitePattern)
        assertTrue(saved.installedAt.endsWith(" UTC"))
        val file = File(storeDir(), "wiki-booster.pext")
        assertTrue(file.isFile)
        assertEquals(saved, PextCodec.parse(file.readText(Charsets.UTF_8)))
        assertEquals(listOf("wiki-booster.pext"), storeDir().list()!!.toList())
    }

    @Test
    fun emptyFieldsGetDefaults() {
        val store = ExtensionStore(storeDir())
        val a = store.installOrUpdate(Pext(id = "", name = "", version = "", author = "", jsCode = "x", global = true))
        assertTrue(a.id.startsWith("ext-"))
        assertEquals(a.id, a.name)
        assertEquals("1.0.0", a.version)
        assertEquals("local", a.author)
        assertEquals("*", a.sitePattern)
        val b = store.installOrUpdate(Pext(id = "Scoped One", name = "S", global = false, sitePattern = "*", jsCode = "x"))
        assertEquals("scoped-one", b.id)
        assertEquals("example.com", b.sitePattern)
    }

    @Test
    fun installingTheSameIdReplacesTheExtension() {
        val store = ExtensionStore(storeDir())
        store.installOrUpdate(wiki())
        val updated = store.installOrUpdate(wiki().copy(id = "wiki-booster", version = "2.0.0", jsCode = "new();"))
        assertEquals(1, store.all().size)
        assertEquals("2.0.0", store.find("wiki-booster")!!.version)
        assertEquals("new();", store.find("wiki-booster")!!.jsCode)
        assertEquals(updated, store.find("wiki-booster"))
        assertEquals(1, storeDir().list()!!.size)
    }

    @Test
    fun extensionsSurviveANewStoreInstanceInFileNameOrder() {
        val first = ExtensionStore(storeDir())
        first.installOrUpdate(wiki())
        first.installOrUpdate(Pext(id = "alpha", name = "Alpha", jsCode = "a();", global = true))
        first.installOrUpdate(Pext(id = "zulu", name = "Zulu", cssCode = "a{}", global = true))
        assertEquals(listOf("alpha", "wiki-booster", "zulu"), first.all().map { it.id })
        val second = ExtensionStore(storeDir())
        assertEquals(listOf("alpha", "wiki-booster", "zulu"), second.all().map { it.id })
        assertEquals(first.all(), second.all())
    }

    @Test
    fun forUrlReturnsEnabledMatchingExtensionsOnly() {
        val store = ExtensionStore(storeDir())
        store.installOrUpdate(wiki())
        store.installOrUpdate(Pext(id = "dimmer", name = "Dimmer", jsCode = "dim();", global = true))
        assertEquals(setOf("wiki-booster", "dimmer"), store.forUrl("https://en.wikipedia.org/wiki/Test").map { it.id }.toSet())
        assertEquals(listOf("dimmer"), store.forUrl("https://example.com/").map { it.id })
        assertTrue(store.forUrl("horeyeus://settings/").isEmpty())
        assertTrue(store.forUrl("about:blank").isEmpty())

        assertTrue(store.setEnabled("dimmer", false))
        assertTrue(store.forUrl("https://example.com/").isEmpty())
        assertFalse(store.find("dimmer")!!.enabled)
        // the switch is saved
        assertFalse(ExtensionStore(storeDir()).find("dimmer")!!.enabled)
        assertTrue(store.setEnabled("dimmer", true))
        assertEquals(listOf("dimmer"), store.forUrl("https://example.com/").map { it.id })
        assertFalse(store.setEnabled("does-not-exist", true))
    }

    @Test
    fun removeDeletesTheFile() {
        val store = ExtensionStore(storeDir())
        store.installOrUpdate(wiki())
        assertTrue(store.remove("wiki-booster"))
        assertNull(store.find("wiki-booster"))
        assertFalse(File(storeDir(), "wiki-booster.pext").exists())
        assertFalse(store.remove("wiki-booster"))
        assertTrue(ExtensionStore(storeDir()).all().isEmpty())
    }

    @Test
    fun removeRefusesIdsThatCouldLeaveTheFolder() {
        val outside = File(tmp.root, "keep.pext")
        outside.writeText("id=keep\nname=keep\n")
        val store = ExtensionStore(storeDir())
        store.installOrUpdate(wiki())
        assertFalse(store.remove("../keep"))
        assertFalse(store.remove(""))
        assertTrue(outside.exists())
    }

    @Test
    fun brokenAndForeignFilesAreSkipped() {
        val dir = storeDir()
        dir.mkdirs()
        File(dir, "Bad Name.pext").writeText("id=Bad Name\nname=Bad\n")
        File(dir, "notes.txt").writeText("id=notes\nname=Notes\n")
        File(dir, "good.pext").writeText("name=Good one\n---CODE---\nx();\n---CSS---\n")
        File(dir, "wiki.pext.tmp123").writeText("id=wiki\nname=Half written\n")
        val store = ExtensionStore(dir)
        assertEquals(listOf("good"), store.all().map { it.id })
        assertEquals("Good one", store.find("good")!!.name)
    }

    @Test
    fun desktopFilesLoadAndSurviveAnUpdateUnchanged() {
        val dir = storeDir()
        dir.mkdirs()
        val desktop = "id=docked\nname=Docked\nversion=3.1.0\nauthor=roman\ndescription=has dock\n" +
            "site_pattern=*\nglobal=1\nenabled=1\ninstalled_at=2026-12-01 09:30 UTC\n" +
            "dock_icon=shield\ndock_subtitle=Guards pages\ndock_actions=scan:Scan page|clear:Clear\n" +
            "---CODE---\nwindow.docked = 1;\n---CSS---\nbody { margin: 0 }"
        File(dir, "docked.pext").writeText(desktop, Charsets.UTF_8)
        val store = ExtensionStore(dir)
        val p = store.find("docked")!!
        assertEquals("shield", p.dockIcon)
        assertEquals("scan:Scan page|clear:Clear", p.dockActions)
        val again = store.installOrUpdate(p)
        assertEquals(desktop, File(dir, "docked.pext").readText(Charsets.UTF_8))
        assertEquals(p, again)
    }

    @Test
    fun oversizedCodeIsRejectedAndNothingIsWritten() {
        val store = ExtensionStore(storeDir())
        val big = "a".repeat(ExtensionStore.MAX_CODE_CHARS + 1)
        try {
            store.installOrUpdate(Pext(id = "big", name = "Big", jsCode = big))
            throw AssertionError("expected IllegalArgumentException")
        } catch (e: IllegalArgumentException) {
            // expected
        }
        assertTrue(store.all().isEmpty())
        assertFalse(File(storeDir(), "big.pext").exists())
    }

    @Test
    fun metadataIsClippedLikeTheStoreLimits() {
        val store = ExtensionStore(storeDir())
        val saved = store.installOrUpdate(
            Pext(id = "long", name = "n".repeat(200), version = "v".repeat(60), description = "d".repeat(3000), jsCode = "x")
        )
        assertEquals(80, saved.name.length)
        assertEquals(24, saved.version.length)
        assertEquals(1200, saved.description.length)
    }

    // ---- injection script ----

    @Test
    fun injectionScriptCarriesCodeAndCssSafely() {
        val p = Pext(
            id = "wiki-booster",
            name = "Wiki \"Booster\"",
            jsCode = "console.log('wiki live');\n// trailing comment",
            cssCode = "a::after { content: \"</style><script>alert(1)</script>\"; }\nb { c: d }"
        )
        val js = ExtensionStore.injectionJs(p)
        assertEquals(js, ExtensionStore(storeDir()).injectionJs(p))
        assertTrue(js.startsWith("(function () {"))
        assertTrue(js.trimEnd().endsWith("})();"))
        // the extension code is inline, followed by a newline so a trailing line comment cannot eat the closing brace
        assertTrue(js.contains("console.log('wiki live');\n// trailing comment\n        }).call(window, ext, ext);"))
        // CSS goes through a string literal: no raw tag, no raw newline
        assertFalse(js.contains("</style>"))
        assertFalse(js.contains("<script>"))
        assertTrue(js.contains("\\u003c/style\\u003e"))
        assertTrue(js.contains("\\nb { c: d }"))
        // one style element per extension, created once
        assertTrue(js.contains("'pext-' + id"))
        assertTrue(js.contains("document.getElementById('pext-' + id)"))
        // runs at document start: waits for the root element and the parsed DOM
        assertTrue(js.contains("document.documentElement"))
        assertTrue(js.contains("DOMContentLoaded"))
        assertTrue(js.contains("if (state.ran) return;"))
        // the name is escaped, and the desktop helper names exist
        assertTrue(js.contains("name: \"Wiki \\\"Booster\\\"\""))
        assertTrue(js.contains("horeyeusExt, prowseirExt"))
        assertTrue(js.contains("var id = \"wiki-booster\";"))
    }

    @Test
    fun cssOnlyExtensionHasNoJsRunner() {
        val js = ExtensionStore.injectionJs(Pext(id = "dark", name = "Dark", cssCode = "body{background:#000}"))
        assertFalse(js.contains("runJs"))
        assertTrue(js.contains("applyCss();"))
    }

    @Test
    fun jsStringEscapesTheDangerousCharacters() {
        assertEquals("\"a\\\\b\\\"c\\n\\r\\t\"", ExtensionStore.jsString("a\\b\"c\n\r\t"))
        assertEquals("\"\\u003c\\u003e\\u0026\"", ExtensionStore.jsString("<>&"))
        assertEquals("\"\\u0001\\u007f\"", ExtensionStore.jsString("\u0001\u007f"))
        assertEquals("\"\\u2028\\u2029\"", ExtensionStore.jsString("\u2028\u2029"))
        assertEquals("\"\u00e9\u20ac\"", ExtensionStore.jsString("\u00e9\u20ac"))
    }

    @Test
    fun removalScriptTargetsOneExtension() {
        val js = ExtensionStore.removalJs("wiki-booster")
        assertTrue(js.contains("var id = \"wiki-booster\";"))
        assertTrue(js.contains("'pext-' + id"))
    }

    // ---- store API client against a fake connection ----

    private class FakeConn(url: URL, private val status: Int, private val body: String) : HttpURLConnection(url) {
        val sent = ByteArrayOutputStream()
        override fun disconnect() {}
        override fun usingProxy(): Boolean = false
        override fun connect() {}
        override fun getResponseCode(): Int = status
        override fun getInputStream(): InputStream = ByteArrayInputStream(body.toByteArray(Charsets.UTF_8))
        override fun getErrorStream(): InputStream = ByteArrayInputStream(body.toByteArray(Charsets.UTF_8))
        override fun getOutputStream(): OutputStream = sent
    }

    private val listBody = """{"extensions":[
        {"id":"wiki-1a2b3","category":"extension","name":"Wiki Reader","version":"1.2","author":"bob","description":"Reading column","site_pattern":"wikipedia.org","downloads":42,"ratingAvg":4.5,"ratingCount":2,"js_code":"x();","css_code":""},
        {"id":"theme-9z","category":"theme","name":"Neon","author":"amy","downloads":3,"theme_code":"PTHEME1:x"},
        {"name":"no id, skipped"}
        ],"total":3}"""

    @Test
    fun listParsesItemsAndEncodesTheQuery() {
        val seen = ArrayList<String>()
        var conn: FakeConn? = null
        val api = ExtStoreApi("https://horeyeus.com/") { u ->
            seen.add(u)
            val c = FakeConn(URL(u), 200, listBody)
            conn = c
            c
        }
        val r = api.list("wiki & co", "extension", "rating")
        assertTrue(r.ok)
        assertEquals("https://horeyeus.com/api/extensions?q=wiki+%26+co&category=extension&sort=rating", seen[0])
        assertEquals("GET", conn!!.requestMethod)
        assertEquals(2, r.items.size)
        val a = r.items[0]
        assertEquals("wiki-1a2b3", a.id)
        assertEquals("Wiki Reader", a.name)
        assertEquals("bob", a.author)
        assertEquals("1.2", a.version)
        assertEquals("Reading column", a.description)
        assertEquals(42, a.downloads)
        assertEquals(4.5, a.rating, 0.0001)
        assertEquals(2, a.ratingCount)
        assertEquals("extension", a.category)
        assertEquals("wikipedia.org", a.sitePattern)
        assertEquals("theme", r.items[1].category)
        assertEquals("1.0.0", r.items[1].version)
    }

    @Test
    fun listReportsServerAndNetworkErrors() {
        val denied = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 403, "{\"error\":\"Horeyeus only\"}") }
        val r = denied.list("", "all", "downloads")
        assertFalse(r.ok)
        assertEquals("Horeyeus only", r.error)
        assertTrue(r.items.isEmpty())

        val html = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 200, "<html>blocked</html>") }
        assertFalse(html.list("", "all", "downloads").ok)
    }

    @Test
    fun downloadBuildsAPextAndSendsTheTokenWhenGiven() {
        val body = """{"ok":true,"extension":{"id":"wiki-1a2b3","category":"extension","name":"Wiki Reader","version":"1.2","author":"bob","description":"Reading column","site_pattern":"wikipedia.org","js_code":"go();","css_code":"p{}"}}"""
        var conn: FakeConn? = null
        val api = ExtStoreApi("https://horeyeus.com") { u ->
            val c = FakeConn(URL(u), 200, body)
            conn = c
            c
        }
        val p = api.download("wiki-1a2b3", "tok123")
        assertNotNull(p)
        p!!
        assertEquals("wiki-1a2b3", p.id)
        assertEquals("Wiki Reader", p.name)
        assertEquals("1.2", p.version)
        assertEquals("bob", p.author)
        assertEquals("wikipedia.org", p.sitePattern)
        assertFalse(p.global)
        assertTrue(p.enabled)
        assertEquals("go();", p.jsCode)
        assertEquals("p{}", p.cssCode)
        assertEquals("POST", conn!!.requestMethod)
        assertEquals("Bearer tok123", conn!!.getRequestProperty("Authorization"))
        val sent = JSONObject(conn!!.sent.toString("UTF-8"))
        assertEquals("download", sent.getString("action"))
        assertEquals("wiki-1a2b3", sent.getString("id"))
        assertEquals(2, sent.length())
        assertNull(api.lastError)

        val anon = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 200, body).also { conn = it } }
        assertNotNull(anon.download("wiki-1a2b3", null))
        assertNull(conn!!.getRequestProperty("Authorization"))
    }

    @Test
    fun downloadOfEverywhereExtensionIsGlobal() {
        val body = """{"ok":true,"extension":{"id":"Dimmer X","name":"Dimmer","site_pattern":"*","js_code":"dim();"}}"""
        val api = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 200, body) }
        val p = api.download("dimmer-x", "")!!
        assertEquals("dimmer-x", p.id)
        assertTrue(p.global)
        assertEquals("*", p.sitePattern)
        assertEquals("1.0.0", p.version)
    }

    @Test
    fun downloadRefusesThemesEmptyCodeAndErrors() {
        val theme = """{"ok":true,"extension":{"id":"theme-9z","category":"theme","name":"Neon","theme_code":"PTHEME1:x"}}"""
        val a = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 200, theme) }
        assertNull(a.download("theme-9z", null))
        assertNotNull(a.lastError)

        val empty = """{"ok":true,"extension":{"id":"e","name":"E","js_code":"  ","css_code":""}}"""
        val b = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 200, empty) }
        assertNull(b.download("e", null))

        val missing = ExtStoreApi("https://horeyeus.com") { u -> FakeConn(URL(u), 404, "{\"error\":\"Item not found.\"}") }
        assertNull(missing.download("nope", null))
        assertEquals("Item not found.", missing.lastError)

        assertNull(missing.download("  ", null))
        assertEquals("Missing id", missing.lastError)
    }
}
