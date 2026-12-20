// Prowseir for Android — Tor control-protocol helpers, reply parsing and torrc builder (pure JVM). by roman a. s. arco
package com.prowseir.browser.tor

import java.io.BufferedReader
import java.io.IOException
import java.io.Writer
import java.util.Random

/** A non-2xx reply from Tor's control socket, or a reply we could not parse. */
class TorControlException(message: String) : IOException(message)

/**
 * Everything in Tor mode that does not need Android: the torrc we hand to the embedded Tor,
 * a tiny blocking client for the control protocol (control-spec.txt) and the parsers for the
 * GETINFO / GETCONF values we read. Kept free of android.* so it runs in plain JUnit.
 */
object TorBootstrap {
    const val START_TIMEOUT_MS = 120_000L
    const val POLL_INTERVAL_MS = 500L
    const val WATCHDOG_INTERVAL_MS = 30_000L
    const val CONTROL_READ_TIMEOUT_MS = 5_000

    private val PROGRESS = Regex("""PROGRESS=(\d{1,3})""")
    private const val NICK_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"

    /**
     * torrc for one run. It overrides the library's torrc-defaults (SOCKSPort 9050, HTTPTunnelPort 8118):
     * a random free SOCKS port so we never clash with Orbot, no HTTP tunnel, fewer flash writes.
     * [nickname] is a per-run marker we read back with GETCONF, so we never mistake a Tor that is
     * still shutting down from the previous run for the one we just started.
     */
    fun torrc(nickname: String): String = buildString {
        append("SOCKSPort auto\n")
        append("HTTPTunnelPort 0\n")
        append("AvoidDiskWrites 1\n")
        append("Nickname ").append(nickname).append('\n')
    }

    /** 18 alphanumerics: a valid Tor nickname (1..19 chars, [A-Za-z0-9]). */
    fun newNickname(random: Random): String {
        val sb = StringBuilder("Pw")
        repeat(16) { sb.append(NICK_CHARS[random.nextInt(NICK_CHARS.length)]) }
        return sb.toString()
    }

    /** Every scheme through Tor's SOCKS5 listener (SOCKS5 lets Chromium hand the host name to Tor, so DNS goes through Tor too). */
    fun proxyRule(port: Int): String = "socks5://127.0.0.1:$port"

    /** Sends one command line and returns the reply bodies (status code and separator removed). */
    @Throws(IOException::class)
    fun command(reader: BufferedReader, writer: Writer, line: String): List<String> {
        writer.write(line)
        writer.write("\r\n")
        writer.flush()
        return readReply(reader)
    }

    /**
     * Reads one complete reply: "250-key=value" mid lines, "250+key=" data blocks ending with ".",
     * then the "250 OK" end line. Throws [TorControlException] if any line is not 2xx.
     */
    @Throws(IOException::class)
    fun readReply(reader: BufferedReader): List<String> {
        val bodies = ArrayList<String>()
        var error: String? = null
        while (true) {
            val raw = reader.readLine() ?: throw IOException("Tor control connection closed")
            if (raw.length < 4 || !raw[0].isDigit() || !raw[1].isDigit() || !raw[2].isDigit()) {
                throw TorControlException("Malformed control reply: $raw")
            }
            val sep = raw[3]
            var body = raw.substring(4)
            if (sep == '+') {
                val data = StringBuilder(body)
                while (true) {
                    val d = reader.readLine() ?: throw IOException("Tor control connection closed")
                    if (d == ".") break
                    data.append('\n').append(if (d.startsWith("..")) d.substring(1) else d)
                }
                body = data.toString()
            }
            if (raw[0] != '2' && error == null) error = raw
            bodies.add(body)
            if (sep == ' ') break
            if (sep != '-' && sep != '+') throw TorControlException("Malformed control reply: $raw")
        }
        if (error != null) throw TorControlException("Tor refused: $error")
        return bodies
    }

    /** Value of `key=value` in a GETINFO/GETCONF reply, or null (also null for a bare `key`, i.e. unset). */
    fun valueOf(bodies: List<String>, key: String): String? {
        val prefix = "$key="
        for (b in bodies) if (b.startsWith(prefix)) return b.substring(prefix.length)
        return null
    }

    /** Percent from `NOTICE BOOTSTRAP PROGRESS=85 TAG=ap_conn SUMMARY="..."`, or -1. */
    fun parseBootstrapProgress(value: String?): Int {
        if (value == null) return -1
        val m = PROGRESS.find(value) ?: return -1
        return m.groupValues[1].toInt().coerceIn(0, 100)
    }

    /** Port from GETINFO net/listeners/socks (`"127.0.0.1:41234"` or several quoted entries), or 0. */
    fun parseSocksPort(value: String?): Int {
        if (value == null) return 0
        val first = value.trim().split(' ', '\t').firstOrNull { it.isNotBlank() } ?: return 0
        val addr = first.trim('"')
        val colon = addr.lastIndexOf(':')
        if (colon < 0 || colon == addr.length - 1) return 0
        val port = addr.substring(colon + 1).toIntOrNull() ?: return 0
        return if (port in 1..65535) port else 0
    }
}
