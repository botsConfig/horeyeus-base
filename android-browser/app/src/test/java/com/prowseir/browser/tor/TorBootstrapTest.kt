// Prowseir for Android — unit tests for the Tor control-protocol helpers and torrc builder. by roman a. s. arco
package com.prowseir.browser.tor

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.io.BufferedReader
import java.io.IOException
import java.io.StringReader
import java.io.StringWriter
import java.util.Random

class TorBootstrapTest {

    private fun reader(s: String) = BufferedReader(StringReader(s))

    @Test fun torrcOverridesDefaultPortsAndCarriesNickname() {
        val t = TorBootstrap.torrc("PwAbc123")
        assertTrue(t.contains("SOCKSPort auto\n"))
        assertTrue(t.contains("HTTPTunnelPort 0\n"))
        assertTrue(t.contains("Nickname PwAbc123\n"))
        assertFalse(t.contains("9050"))
    }

    @Test fun nicknameIsValidTorNickname() {
        val r = Random(42)
        repeat(50) {
            val n = TorBootstrap.newNickname(r)
            assertTrue(n, n.matches(Regex("[A-Za-z0-9]{1,19}")))
        }
        assertFalse(TorBootstrap.newNickname(Random(1)) == TorBootstrap.newNickname(Random(2)))
    }

    @Test fun proxyRuleIsSocks5OnLoopback() {
        assertEquals("socks5://127.0.0.1:41234", TorBootstrap.proxyRule(41234))
    }

    @Test fun commandWritesCrlfAndReadsMultiLineReply() {
        val out = StringWriter()
        val bodies = TorBootstrap.command(
            reader("250-status/bootstrap-phase=NOTICE BOOTSTRAP PROGRESS=85 TAG=ap_conn SUMMARY=\"Connecting\"\r\n250 OK\r\n"),
            out, "GETINFO status/bootstrap-phase")
        assertEquals("GETINFO status/bootstrap-phase\r\n", out.toString())
        assertEquals(85, TorBootstrap.parseBootstrapProgress(TorBootstrap.valueOf(bodies, "status/bootstrap-phase")))
    }

    @Test fun readsDataBlockReplies() {
        val bodies = TorBootstrap.readReply(reader("250+config-text=\r\nSOCKSPort auto\r\n..dot\r\n.\r\n250 OK\r\n"))
        assertEquals("config-text=\nSOCKSPort auto\n.dot", bodies[0])
        assertEquals("OK", bodies[1])
    }

    @Test fun errorReplyThrows() {
        try {
            TorBootstrap.readReply(reader("552 Unrecognized key \"nope\"\r\n"))
            fail("expected TorControlException")
        } catch (e: TorControlException) {
            assertTrue(e.message!!.contains("552"))
        }
    }

    @Test fun closedConnectionThrowsIOException() {
        try {
            TorBootstrap.readReply(reader("250-net/listeners/socks=\"127.0.0.1:9050\"\r\n"))
            fail("expected IOException")
        } catch (e: IOException) {
            assertFalse(e is TorControlException)
        }
    }

    @Test fun malformedReplyThrows() {
        try {
            TorBootstrap.readReply(reader("hello\r\n"))
            fail("expected TorControlException")
        } catch (e: TorControlException) {
            // expected
        }
    }

    @Test fun getconfValue() {
        val bodies = TorBootstrap.readReply(reader("250 Nickname=PwXyz\r\n"))
        assertEquals("PwXyz", TorBootstrap.valueOf(bodies, "Nickname"))
        assertNull(TorBootstrap.valueOf(TorBootstrap.readReply(reader("250 Nickname\r\n")), "Nickname"))
    }

    @Test fun bootstrapProgressParsing() {
        assertEquals(100, TorBootstrap.parseBootstrapProgress("NOTICE BOOTSTRAP PROGRESS=100 TAG=done SUMMARY=\"Done\""))
        assertEquals(0, TorBootstrap.parseBootstrapProgress("NOTICE BOOTSTRAP PROGRESS=0 TAG=starting"))
        assertEquals(-1, TorBootstrap.parseBootstrapProgress("NOTICE BOOTSTRAP TAG=x"))
        assertEquals(-1, TorBootstrap.parseBootstrapProgress(null))
    }

    @Test fun socksPortParsing() {
        assertEquals(41234, TorBootstrap.parseSocksPort("\"127.0.0.1:41234\""))
        assertEquals(9050, TorBootstrap.parseSocksPort("\"127.0.0.1:9050\" \"[::1]:9051\""))
        assertEquals(9051, TorBootstrap.parseSocksPort("\"[::1]:9051\""))
        assertEquals(0, TorBootstrap.parseSocksPort(""))
        assertEquals(0, TorBootstrap.parseSocksPort(null))
        assertEquals(0, TorBootstrap.parseSocksPort("\"127.0.0.1:\""))
        assertEquals(0, TorBootstrap.parseSocksPort("\"127.0.0.1:99999\""))
    }
}
