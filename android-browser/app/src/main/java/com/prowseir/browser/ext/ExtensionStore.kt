// Prowseir for Android — on-disk extension store (.pext files) and the script that injects one extension into a page. by roman a. s. arco
package com.prowseir.browser.ext

import java.io.File
import java.io.IOException
import java.nio.charset.StandardCharsets
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.time.ZoneOffset
import java.time.ZonedDateTime
import java.time.format.DateTimeFormatter

/**
 * Keeps one `<id>.pext` file per extension in [dir], in the same format as the desktop browser. The list is read
 * once and then served from memory, so [forUrl] is cheap enough to call on every navigation. All methods are
 * thread safe. File writes go to a temporary file first and are renamed into place.
 */
class ExtensionStore(private val dir: File) {

    private val lock = Any()
    private var cache: MutableList<Pext>? = null

    /** All installed extensions, ordered by file name like the desktop list. */
    fun all(): List<Pext> = synchronized(lock) { ensureLoaded().toList() }

    fun find(id: String): Pext? {
        synchronized(lock) {
            for (e in ensureLoaded()) if (e.id == id) return e
        }
        return null
    }

    /**
     * Saves [p] (new or replacing the one with the same id) and returns what was stored. Applies the desktop
     * defaults: id from the name, name from the id, version 1.0.0, author "local", site pattern rules, install time.
     * Throws [IllegalArgumentException] when the code is larger than [MAX_CODE_CHARS] and [IOException] when the
     * file cannot be written.
     */
    fun installOrUpdate(p: Pext): Pext {
        synchronized(lock) {
            return installLocked(p)
        }
    }

    private fun installLocked(p: Pext): Pext {
        val list = ensureLoaded()
        var id = PextCodec.sanitizeId(if (p.id.isEmpty()) p.name else p.id)
        if (id.isEmpty()) id = "ext-" + (System.currentTimeMillis() / 1000L).toString()
        if (p.jsCode.length + p.cssCode.length > MAX_CODE_CHARS) {
            throw IllegalArgumentException("Extension code is larger than " + MAX_CODE_CHARS + " characters")
        }
        val name = clip(if (p.name.isEmpty()) id else p.name, MAX_NAME)
        val version = clip(if (p.version.isEmpty()) "1.0.0" else p.version, MAX_VERSION)
        val author = if (p.author.isEmpty()) "local" else p.author
        val description = clip(p.description, MAX_DESCRIPTION)
        var pattern = clip(p.sitePattern, MAX_PATTERN)
        if (p.global) {
            if (pattern.isEmpty()) pattern = "*"
        } else {
            if (pattern.isEmpty() || pattern == "*") pattern = "example.com"
        }
        val installedAt = if (p.installedAt.isEmpty()) timestamp() else p.installedAt
        val saved = p.copy(
            id = id,
            name = name,
            version = version,
            author = author,
            description = description,
            sitePattern = pattern,
            installedAt = installedAt
        )
        writeFile(saved)
        var replaced = false
        for (i in list.indices) {
            if (list[i].id == id) {
                list[i] = saved
                replaced = true
                break
            }
        }
        if (!replaced) {
            list.add(saved)
            list.sortBy { it.id + EXT }
        }
        return saved
    }

    /** Deletes the extension; false when it is not installed or the file could not be deleted. */
    fun remove(id: String): Boolean {
        synchronized(lock) {
            return removeLocked(id)
        }
    }

    private fun removeLocked(id: String): Boolean {
        if (id.isEmpty() || PextCodec.sanitizeId(id) != id) return false
        val list = ensureLoaded()
        var index = -1
        for (i in list.indices) {
            if (list[i].id == id) {
                index = i
                break
            }
        }
        if (index < 0) return false
        val f = File(dir, id + EXT)
        if (f.exists() && !f.delete()) return false
        list.removeAt(index)
        return true
    }

    /** Switches an extension on or off and saves the file; false when it is unknown or the save failed. */
    fun setEnabled(id: String, on: Boolean): Boolean {
        synchronized(lock) {
            return setEnabledLocked(id, on)
        }
    }

    private fun setEnabledLocked(id: String, on: Boolean): Boolean {
        val list = ensureLoaded()
        for (i in list.indices) {
            if (list[i].id == id) {
                val updated = list[i].copy(enabled = on)
                try {
                    writeFile(updated)
                } catch (e: IOException) {
                    return false
                }
                list[i] = updated
                return true
            }
        }
        return false
    }

    /** Enabled extensions that apply to [url] (global ones, or the site pattern matches). Web addresses only. */
    fun forUrl(url: String): List<Pext> {
        val snapshot = synchronized(lock) { ensureLoaded().toList() }
        if (snapshot.isEmpty()) return emptyList()
        val out = ArrayList<Pext>(snapshot.size)
        for (e in snapshot) if (PextCodec.matchesUrl(e, url)) out.add(e)
        return out
    }

    /** Same script as [Companion.injectionJs]; convenient when you only hold the store. */
    fun injectionJs(p: Pext): String = Companion.injectionJs(p)

    // ---- internals (call with the lock held) ----

    private fun ensureLoaded(): MutableList<Pext> {
        val existing = cache
        if (existing != null) return existing
        val loaded = ArrayList<Pext>()
        dir.mkdirs()
        val files = dir.listFiles()
        if (files != null) {
            val sorted = files.filter { it.isFile && it.name.endsWith(EXT) }.sortedBy { it.name }
            for (f in sorted) {
                if (f.length() > MAX_FILE_BYTES) continue
                try {
                    val text = String(f.readBytes(), StandardCharsets.UTF_8)
                    val p = PextCodec.parse(text, f.name.substring(0, f.name.length - EXT.length))
                    if (p != null) loaded.add(p)
                } catch (e: IOException) {
                    // unreadable file: skip it like the desktop does
                } catch (e: SecurityException) {
                    // same
                }
            }
        }
        cache = loaded
        return loaded
    }

    private fun writeFile(p: Pext) {
        if (!dir.isDirectory && !dir.mkdirs() && !dir.isDirectory) {
            throw IOException("Cannot create " + dir.path)
        }
        val target = File(dir, p.id + EXT)
        val tmp = File(dir, p.id + EXT + ".tmp" + System.nanoTime().toString())
        try {
            tmp.writeBytes(PextCodec.serialize(p).toByteArray(StandardCharsets.UTF_8))
            try {
                Files.move(
                    tmp.toPath(), target.toPath(),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING
                )
            } catch (e: AtomicMoveNotSupportedException) {
                Files.move(tmp.toPath(), target.toPath(), StandardCopyOption.REPLACE_EXISTING)
            }
        } finally {
            if (tmp.exists()) tmp.delete()
        }
    }

    private fun clip(s: String, max: Int): String = if (s.length > max) s.substring(0, max) else s

    private fun timestamp(): String =
        ZonedDateTime.now(ZoneOffset.UTC).format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm 'UTC'"))

    companion object {
        private const val EXT = ".pext"
        private const val MAX_FILE_BYTES = 1024L * 1024L
        /** JS plus CSS, in characters. The store site allows 64000; local files may be larger. */
        const val MAX_CODE_CHARS = 262144
        private const val MAX_NAME = 80
        private const val MAX_VERSION = 24
        private const val MAX_DESCRIPTION = 1200
        private const val MAX_PATTERN = 200

        /**
         * One self-contained script that applies [p] to the page it runs in. Safe to run twice (the style element
         * is created once, the JS runs once) and safe to run at document start: it waits for
         * `document.documentElement` before adding CSS and for the DOM to be parsed before running the JS.
         * The JS is placed inline inside an IIFE (no eval, so page CSP does not block it) and receives the desktop
         * helper object as `horeyeusExt` / `prowseirExt`. An exception thrown by the extension is caught and logged.
         * A syntax error in the extension code makes the whole script fail to parse, CSS included.
         */
        fun injectionJs(p: Pext): String {
            val hasCode = p.jsCode.isNotBlank()
            val sb = StringBuilder(1400 + p.jsCode.length + p.cssCode.length)
            sb.append("(function () {\n")
            sb.append("  try {\n")
            sb.append("    if (!/^https?:\$/.test(String(location.protocol))) return;\n")
            sb.append("    var id = ").append(jsString(p.id)).append(";\n")
            sb.append("    var reg = window.__prowseirExt = window.__prowseirExt || {};\n")
            sb.append("    var cleanups = window.__prowseirExtCleanup = window.__prowseirExtCleanup || {};\n")
            sb.append("    var state = reg[id] = reg[id] || {};\n")
            sb.append("    function applyCss() {\n")
            sb.append("      try {\n")
            sb.append("        var css = ").append(jsString(p.cssCode)).append(";\n")
            sb.append("        if (!css || !css.trim()) return;\n")
            sb.append("        if (document.getElementById('pext-' + id)) return;\n")
            sb.append("        var st = document.createElement('style');\n")
            sb.append("        st.id = 'pext-' + id;\n")
            sb.append("        st.setAttribute('data-horeyeus-ext', id);\n")
            sb.append("        st.textContent = css;\n")
            sb.append("        (document.head || document.documentElement).appendChild(st);\n")
            sb.append("      } catch (_) {}\n")
            sb.append("    }\n")
            if (hasCode) {
                sb.append("    function runJs() {\n")
                sb.append("      if (state.ran) return;\n")
                sb.append("      state.ran = true;\n")
                sb.append("      var ext = {\n")
                sb.append("        id: id,\n")
                sb.append("        name: ").append(jsString(p.name)).append(",\n")
                sb.append("        version: ").append(jsString(p.version)).append(",\n")
                sb.append("        appendCSS: function (c) {\n")
                sb.append("          var s = document.createElement('style');\n")
                sb.append("          s.setAttribute('data-horeyeus-ext', id);\n")
                sb.append("          s.textContent = String(c || '');\n")
                sb.append("          (document.head || document.documentElement).appendChild(s);\n")
                sb.append("          return s;\n")
                sb.append("        },\n")
                sb.append("        appendHTML: function (sel, html) {\n")
                sb.append("          var target = sel ? document.querySelector(sel) : document.body;\n")
                sb.append("          if (!target) return null;\n")
                sb.append("          var wrap = document.createElement('div');\n")
                sb.append("          wrap.setAttribute('data-horeyeus-ext', id);\n")
                sb.append("          wrap.innerHTML = String(html || '');\n")
                sb.append("          target.appendChild(wrap);\n")
                sb.append("          return wrap;\n")
                sb.append("        },\n")
                sb.append("        onCleanup: function (fn) { if (typeof fn === 'function') cleanups[id] = fn; }\n")
                sb.append("      };\n")
                sb.append("      try {\n")
                sb.append("        (function (horeyeusExt, prowseirExt) {\n")
                sb.append(p.jsCode).append("\n")
                sb.append("        }).call(window, ext, ext);\n")
                sb.append("      } catch (err) {\n")
                sb.append("        try { console.error('[Prowseir Ext Error]', id, err); } catch (_) {}\n")
                sb.append("      }\n")
                sb.append("    }\n")
            }
            sb.append("    function start() {\n")
            sb.append("      applyCss();\n")
            if (hasCode) {
                sb.append("      if (document.readyState === 'loading') {\n")
                sb.append("        document.addEventListener('DOMContentLoaded', runJs, { once: true });\n")
                sb.append("      } else {\n")
                sb.append("        runJs();\n")
                sb.append("      }\n")
            }
            sb.append("    }\n")
            sb.append("    if (document.documentElement) {\n")
            sb.append("      start();\n")
            sb.append("    } else {\n")
            sb.append("      var begun = false;\n")
            sb.append("      var mo = null;\n")
            sb.append("      var go = function () {\n")
            sb.append("        if (begun || !document.documentElement) return;\n")
            sb.append("        begun = true;\n")
            sb.append("        try { if (mo) mo.disconnect(); } catch (_) {}\n")
            sb.append("        start();\n")
            sb.append("      };\n")
            sb.append("      try { mo = new MutationObserver(go); mo.observe(document, { childList: true }); } catch (_) {}\n")
            sb.append("      document.addEventListener('DOMContentLoaded', go);\n")
            sb.append("    }\n")
            sb.append("  } catch (err) {\n")
            sb.append("    try { console.error('[Prowseir Ext Error]', err); } catch (_) {}\n")
            sb.append("  }\n")
            sb.append("})();\n")
            return sb.toString()
        }

        /** Script that undoes [injectionJs] for the extension [id] on the current page (style, cleanup hook, markers). */
        fun removalJs(id: String): String {
            val sb = StringBuilder(600)
            sb.append("(function () {\n")
            sb.append("  try {\n")
            sb.append("    var id = ").append(jsString(id)).append(";\n")
            sb.append("    var cleanups = window.__prowseirExtCleanup;\n")
            sb.append("    if (cleanups && typeof cleanups[id] === 'function') {\n")
            sb.append("      try { cleanups[id](); } catch (_) {}\n")
            sb.append("      delete cleanups[id];\n")
            sb.append("    }\n")
            sb.append("    var st = document.getElementById('pext-' + id);\n")
            sb.append("    if (st) st.remove();\n")
            sb.append("    var marked = document.querySelectorAll('[data-horeyeus-ext]');\n")
            sb.append("    for (var i = 0; i < marked.length; i++) {\n")
            sb.append("      if (marked[i].getAttribute('data-horeyeus-ext') === id) marked[i].remove();\n")
            sb.append("    }\n")
            sb.append("    if (window.__prowseirExt) delete window.__prowseirExt[id];\n")
            sb.append("  } catch (_) {}\n")
            sb.append("})();\n")
            return sb.toString()
        }

        /** JS string literal, escaped like the desktop `js_string_literal` (also safe inside HTML and for U+2028/9). */
        fun jsString(s: String): String {
            val out = StringBuilder(s.length + 16)
            out.append('"')
            for (c in s) {
                when {
                    c == '\\' -> out.append("\\\\")
                    c == '"' -> out.append("\\\"")
                    c == '\n' -> out.append("\\n")
                    c == '\r' -> out.append("\\r")
                    c == '\t' -> out.append("\\t")
                    c == '<' -> out.append("\\u003c")
                    c == '>' -> out.append("\\u003e")
                    c == '&' -> out.append("\\u0026")
                    c == '\u2028' -> out.append("\\u2028")
                    c == '\u2029' -> out.append("\\u2029")
                    c.code < 0x20 || c.code == 0x7f -> {
                        out.append("\\u")
                        out.append(String.format("%04x", c.code))
                    }
                    else -> out.append(c)
                }
            }
            out.append('"')
            return out.toString()
        }
    }
}
