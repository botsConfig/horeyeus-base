package com.horeyeus.udpchat

// goudp:// rules, the same as the desktop browser's (src/go_pages.hpp, src/go_udp_core.hpp):
// which addresses are valid, which helper lines reach the page, what the page may send.
object GoUdp {
    const val MAX_LINE = 96 * 1024 * 1024
    const val MAX_QUEUED = 4L * 1024 * 1024

    private fun asciiAlnum(c: Char) = c in 'a'..'z' || c in 'A'..'Z' || c in '0'..'9'

    fun isBase64(s: String) = s.all { asciiAlnum(it) || it == '+' || it == '/' || it == '=' }

    fun isGoUdpUrl(url: String) = url.length >= 8 && url.substring(0, 8).lowercase() == "goudp://"

    private val chatName = Regex("^[a-z0-9_.-]{1,32}$")

    fun isChatName(n: String) = chatName.matches(n)

    // The address without "#dm=..." (what the helper connects to).
    fun base(url: String) = url.substringBefore('#')

    // The chat name in "#dm=<name>" (open a direct chat with that user), "" if none.
    fun dm(url: String): String {
        val hash = url.indexOf('#')
        if (hash < 0 || !url.startsWith("#dm=", hash)) return ""
        val n = url.substring(hash + 4)
        return if (isChatName(n)) n else ""
    }

    // goudp://host:port/<fingerprint>, optionally "#dm=<chat name>", nothing else. The helper checks the
    // fingerprint itself.
    fun isValidUrl(full: String): Boolean {
        if (full.contains('#') && dm(full).isEmpty()) return false
        val url = base(full)
        if (!isGoUdpUrl(url) || url.length > 512) return false
        val slash = url.indexOf('/', 8)
        if (slash < 0 || slash + 1 >= url.length) return false
        val authority = url.substring(8, slash)
        val print = url.substring(slash + 1)
        val colon = authority.lastIndexOf(':')
        if (colon <= 0 || colon + 1 >= authority.length || authority.length - colon > 6) return false
        if (!authority.substring(colon + 1).all { it in '0'..'9' }) return false
        if (!authority.substring(0, colon).all { asciiAlnum(it) || it == '.' || it == '-' || it == '[' || it == ']' || it == ':' }) return false
        return print.all { asciiAlnum(it) || it == '-' || it == '_' }
    }

    // Host (without [ ] for IPv6) and port of a valid address.
    fun hostPort(full: String): Pair<String, Int> {
        val url = base(full)
        val authority = url.substring(8, url.indexOf('/', 8))
        val colon = authority.lastIndexOf(':')
        return authority.substring(0, colon).removePrefix("[").removeSuffix("]") to authority.substring(colon + 1).toInt()
    }

    data class Line(val kind: String, val value: String, val fatal: Boolean)

    // One helper stdout line -> what the page gets, or null for anything unexpected.
    fun filterLine(line: String): Line? {
        val space = line.indexOf(' ')
        val kind = if (space < 0) line else line.substring(0, space)
        var value = if (space < 0) "" else line.substring(space + 1)
        if (value.endsWith('\r')) value = value.dropLast(1)
        return when (kind) {
            "ID", "DATA", "APP", "MSG", "DGRAM" -> if (isBase64(value)) Line(kind, value, false) else null
            "STATE", "ERR" -> Line(kind, value.map { if (it.code < 0x20) ' ' else it }.joinToString(""), kind == "ERR")
            else -> null
        }
    }

    // A page message -> the helper stdin line, "READY" for "ready", null to drop it.
    fun commandFor(message: String, queued: Long): String? {
        if (message == "ready") return "READY"
        val (command, payload) = when {
            message.startsWith("send ") -> "MSG" to message.substring(5)
            message.startsWith("save ") -> "SAVE" to message.substring(5)
            message.startsWith("dgram ") -> "DGRAM" to message.substring(6)  // call media
            else -> return null
        }
        // base64 of 1 MiB, of a 1150-byte datagram, of 64 KiB
        val limit = when (command) { "SAVE" -> 1_400_000; "DGRAM" -> 1_536; else -> 87_400 }
        if (payload.isEmpty() || payload.length > limit || !isBase64(payload) || queued > MAX_QUEUED) return null
        return "$command $payload\n"
    }

    // Body of a single-quoted JavaScript string (control characters blanked).
    fun jsEscape(value: String): String {
        val sb = StringBuilder(value.length + 16)
        for (c in value) {
            if (c == '\\' || c == '\'') sb.append('\\')
            sb.append(if (c.code < 0x20) ' ' else c)
        }
        return sb.toString()
    }
}
