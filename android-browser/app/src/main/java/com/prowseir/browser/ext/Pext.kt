// Prowseir for Android — the .pext extension file model and its codec, byte-compatible with the desktop 2.4.0 format. by roman a. s. arco
package com.prowseir.browser.ext

import java.util.Locale

/**
 * One extension. Field names follow the desktop `HoreyeusExtension`; the dock_* fields are kept as the raw
 * strings found in the file so a file written on the desktop survives a round trip through the phone unchanged.
 */
data class Pext(
    val id: String,
    val name: String,
    val version: String = "1.0.0",
    val author: String = "local",
    val description: String = "",
    val sitePattern: String = "*",
    val jsCode: String = "",
    val cssCode: String = "",
    val global: Boolean = true,
    val enabled: Boolean = true,
    val installedAt: String = "",
    val dockIcon: String = "",
    val dockSubtitle: String = "",
    val dockActions: String = ""
)

/** Parsed http(s) address, same shape as the desktop `WebAddress`. */
internal class WebAddr(
    val scheme: String,
    val host: String,
    val port: String,
    val path: String
)

object PextCodec {
    private const val CODE_MARKER = "\n---CODE---\n"
    private const val CSS_MARKER = "\n---CSS---\n"
    private const val MAX_ID_LEN = 48

    private val ADDRESS_RE = Regex(
        "^(https?)://(\\[[0-9a-fA-F:.]+\\]|[A-Za-z0-9.-]+)(?::([0-9]{1,5}))?([^\\s\\\\]*)$",
        RegexOption.IGNORE_CASE
    )

    /**
     * Parses the text of a .pext file. Port of desktop `load_pext_file`: key=value header lines, then
     * `\n---CODE---\n` JS, then `\n---CSS---\n` CSS. [fallbackId] plays the role of the desktop file stem and is
     * used when the header has no id. Returns null when the id is not a clean id (desktop rejects those too).
     * Files saved with CRLF line endings are accepted as well.
     */
    fun parse(text: String, fallbackId: String = ""): Pext? {
        var content = text
        if (content.isNotEmpty() && content[0] == '\uFEFF') content = content.substring(1)
        if (content.indexOf(CODE_MARKER) < 0 && content.indexOf("---CODE---\r\n") >= 0) {
            content = content.replace("\r\n", "\n")
        }
        val codePos = content.indexOf(CODE_MARKER)
        val header = if (codePos < 0) content else content.substring(0, codePos)
        var js = ""
        var css = ""
        if (codePos >= 0) {
            val rest = content.substring(codePos + CODE_MARKER.length)
            val cssPos = rest.indexOf(CSS_MARKER)
            if (cssPos < 0) {
                js = rest
            } else {
                js = rest.substring(0, cssPos)
                css = rest.substring(cssPos + CSS_MARKER.length)
            }
        }

        var id = ""
        var name = ""
        var version = "1.0.0"
        var author = "local"
        var description = ""
        var sitePattern = "*"
        var global = true
        var enabled = true
        var installedAt = ""
        var dockIcon = ""
        var dockSubtitle = ""
        var dockActions = ""

        for (rawLine in header.split('\n')) {
            val line = if (rawLine.endsWith("\r")) rawLine.substring(0, rawLine.length - 1) else rawLine
            val eq = line.indexOf('=')
            if (eq < 0) continue
            val k = line.substring(0, eq)
            val v = line.substring(eq + 1)
            when (k) {
                "id" -> id = v
                "name" -> name = v
                "version" -> version = v
                "author" -> author = v
                "description" -> description = v
                "site_pattern" -> sitePattern = v
                "global" -> global = (v == "1" || v == "true")
                "enabled" -> enabled = (v == "1" || v == "true")
                "installed_at" -> installedAt = v
                "dock_icon" -> dockIcon = v
                "dock_subtitle" -> dockSubtitle = v
                "dock_actions" -> dockActions = v
            }
        }
        if (id.isEmpty()) id = fallbackId
        if (id != sanitizeId(id)) return null
        if (id.isEmpty()) return null
        if (name.isEmpty()) name = id
        return Pext(
            id = id,
            name = name,
            version = version,
            author = author,
            description = description,
            sitePattern = sitePattern,
            jsCode = js,
            cssCode = css,
            global = global,
            enabled = enabled,
            installedAt = installedAt,
            dockIcon = dockIcon,
            dockSubtitle = dockSubtitle,
            dockActions = dockActions
        )
    }

    /** Port of desktop `save_pext_file` body: same key order, newlines in header values become spaces. */
    fun serialize(p: Pext): String {
        val sb = StringBuilder(256 + p.jsCode.length + p.cssCode.length)
        sb.append("id=").append(stripNewlines(p.id)).append('\n')
        sb.append("name=").append(stripNewlines(p.name)).append('\n')
        sb.append("version=").append(stripNewlines(p.version)).append('\n')
        sb.append("author=").append(stripNewlines(p.author)).append('\n')
        sb.append("description=").append(stripNewlines(p.description)).append('\n')
        sb.append("site_pattern=").append(stripNewlines(p.sitePattern)).append('\n')
        sb.append("global=").append(if (p.global) "1" else "0").append('\n')
        sb.append("enabled=").append(if (p.enabled) "1" else "0").append('\n')
        sb.append("installed_at=").append(stripNewlines(p.installedAt)).append('\n')
        if (p.dockIcon.isNotEmpty()) sb.append("dock_icon=").append(stripNewlines(p.dockIcon)).append('\n')
        if (p.dockSubtitle.isNotEmpty()) sb.append("dock_subtitle=").append(stripNewlines(p.dockSubtitle)).append('\n')
        if (p.dockActions.isNotEmpty()) sb.append("dock_actions=").append(stripNewlines(p.dockActions)).append('\n')
        sb.append("---CODE---\n")
        sb.append(p.jsCode).append('\n')
        sb.append("---CSS---\n")
        sb.append(p.cssCode)
        return sb.toString()
    }

    private fun stripNewlines(s: String): String {
        if (s.indexOf('\n') < 0 && s.indexOf('\r') < 0) return s
        val out = StringBuilder(s.length)
        for (c in s) out.append(if (c == '\r' || c == '\n') ' ' else c)
        return out.toString()
    }

    /**
     * Port of desktop `sanitize_id`: keeps ASCII letters, digits, '-' and '_' (lower-cased), turns a space or '.'
     * into a single '-' (never first, never doubled), drops everything else, trims '-' at both ends, max 48.
     */
    fun sanitizeId(raw: String): String {
        val out = StringBuilder(raw.length)
        for (c in raw) {
            val alnum = (c in 'a'..'z') || (c in 'A'..'Z') || (c in '0'..'9')
            if (alnum || c == '-' || c == '_') {
                out.append(if (c in 'A'..'Z') (c + 32) else c)
            } else if (c == ' ' || c == '.') {
                if (out.isNotEmpty() && out[out.length - 1] != '-') out.append('-')
            }
        }
        var start = 0
        while (start < out.length && out[start] == '-') start++
        var end = out.length
        while (end > start && out[end - 1] == '-') end--
        var result = out.substring(start, end)
        if (result.length > MAX_ID_LEN) result = result.substring(0, MAX_ID_LEN)
        return result
    }

    /**
     * True when [url] is a valid http(s) address that one of the comma/semicolon/space separated tokens of
     * [pattern] matches. Port of the pattern loop of desktop `ExtensionsManager::matches_url`:
     * `*` and `<all_urls>` match every web address; `*.example.com` and a bare host (no path) cover subdomains;
     * `https://host/path` pins scheme, port and path prefix. Never true for horeyeus://, about: or file: pages.
     */
    fun matchesSite(pattern: String, url: String): Boolean {
        val u = parseWebAddress(url) ?: return false
        val tokens = pattern.replace(';', ',').replace(Regex("\\s"), ",")
        for (token in tokens.split(',')) {
            var t = token
            if (t.isEmpty()) continue
            if (t == "*" || t == "<all_urls>") return true
            val absolute = t.indexOf("://") >= 0
            val wildcard = t.startsWith("*.")
            if (wildcard) t = t.substring(2)
            val p = parseWebAddress(if (absolute) t else "https://$t") ?: continue
            val allowSubdomains = wildcard || (!absolute && p.path == "/")
            val hostOk = (u.host == p.host) ||
                (allowSubdomains && u.host.length > p.host.length + 1 &&
                    u.host.endsWith(p.host) &&
                    u.host[u.host.length - p.host.length - 1] == '.')
            if (!hostOk) continue
            if (absolute && u.scheme != p.scheme) continue
            if (u.port != p.port) continue
            val prefix = if (p.path.endsWith("/")) p.path else p.path + "/"
            val pathOk = (p.path == "/") || (u.path == p.path) || u.path.startsWith(prefix)
            if (pathOk) return true
        }
        return false
    }

    /** Desktop `matches_url`: enabled, a valid web address, and global or matching the site pattern. */
    fun matchesUrl(p: Pext, url: String): Boolean {
        if (!p.enabled) return false
        if (parseWebAddress(url) == null) return false
        if (p.global) return true
        return matchesSite(p.sitePattern, url)
    }

    // ---- port of navigation.hpp parse_web_address and its helpers ----

    internal fun parseWebAddress(raw: String): WebAddr? {
        val m = ADDRESS_RE.matchEntire(raw) ?: return null
        val scheme = m.groupValues[1].lowercase(Locale.ROOT)
        val host = m.groupValues[2].lowercase(Locale.ROOT)
        var port = m.groupValues[3]
        var path = m.groupValues[4]
        if (port.isNotEmpty()) {
            val n = port.toIntOrNull() ?: return null
            if (n < 1 || n > 65535) return null
        }
        if (host.isEmpty()) return null
        if (host[0] == '[') {
            if (!isIpv6Host(host)) return null
        } else if (host != "localhost" && host != "127.0.0.1" && !isBrowserDomain(host)) {
            return null
        }
        if (path.isNotEmpty() && path[0] != '/' && path[0] != '?' && path[0] != '#') return null
        var cut = -1
        for (i in path.indices) {
            if (path[i] == '?' || path[i] == '#') {
                cut = i
                break
            }
        }
        if (cut >= 0) path = path.substring(0, cut)
        if (path.isEmpty()) path = "/"
        if ((port == "80" && scheme == "http") || (port == "443" && scheme == "https")) port = ""
        return WebAddr(scheme, host, port, path)
    }

    private fun isBrowserDomain(host: String): Boolean {
        if (host.isEmpty() || host.length > 253 || host.indexOf('.') < 0 || host[host.length - 1] == '.') return false
        var start = 0
        while (start <= host.length) {
            val end = host.indexOf('.', start)
            val label = if (end < 0) host.substring(start) else host.substring(start, end)
            if (label.isEmpty() || label.length > 63 || label[0] == '-' || label[label.length - 1] == '-') return false
            for (c in label) {
                val ok = (c in 'a'..'z') || (c in 'A'..'Z') || (c in '0'..'9') || c == '-'
                if (!ok) return false
            }
            if (end < 0) break
            start = end + 1
        }
        return true
    }

    private fun isHexDigit(c: Char): Boolean = (c in '0'..'9') || (c in 'a'..'f') || (c in 'A'..'F')

    private fun isIpv6Host(host: String): Boolean {
        if (host.length < 4 || host[0] != '[' || host[host.length - 1] != ']') return false
        val address = host.substring(1, host.length - 1)
        val compressed = address.indexOf("::")
        if (address.indexOf(":::") >= 0 || (compressed >= 0 && address.indexOf("::", compressed + 2) >= 0)) return false
        if (compressed < 0 && (address[0] == ':' || address[address.length - 1] == ':')) return false
        var groups = 0
        var start = 0
        while (start < address.length) {
            val end = address.indexOf(':', start)
            val group = if (end < 0) address.substring(start) else address.substring(start, end)
            if (group.isNotEmpty()) {
                if (group.indexOf('.') >= 0) {
                    if (end >= 0 || group[group.length - 1] == '.') return false
                    var octets = 0
                    var offset = 0
                    while (offset < group.length) {
                        val dot = group.indexOf('.', offset)
                        val octet = if (dot < 0) group.substring(offset) else group.substring(offset, dot)
                        if (octet.isEmpty() || octet.length > 3 || (octet.length > 1 && octet[0] == '0')) return false
                        for (c in octet) if (c !in '0'..'9') return false
                        if (octet.toInt() > 255) return false
                        octets++
                        if (dot < 0) break
                        offset = dot + 1
                    }
                    if (octets != 4) return false
                    groups += 2
                    break
                }
                if (group.length > 4) return false
                for (c in group) if (!isHexDigit(c)) return false
                groups++
            }
            if (end < 0) break
            start = end + 1
        }
        return if (compressed < 0) groups == 8 else groups < 8
    }
}
