package com.horeyeus.udpchat

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GoUdpTest {
    private val print = "A".repeat(43)

    @Test fun validAddresses() {
        assertTrue(GoUdp.isValidUrl("goudp://127.0.0.1:4433/$print"))
        assertTrue(GoUdp.isValidUrl("GOUDP://chat.example.org:1/$print"))
        assertTrue(GoUdp.isValidUrl("goudp://[::1]:1/$print"))
        for (bad in listOf("goudp://", "goudp://host/$print", "goudp://host:1/", "goudp://a@host:1/$print",
                "goudp://host:1/$print?x", "goudp://host:x/$print", "https://host:1/$print", "goudp://hóst:1/$print")) {
            assertFalse(bad, GoUdp.isValidUrl(bad))
        }
    }

    @Test fun directChatLinks() {
        val base = "goudp://203.0.113.5:20001/$print"
        assertTrue(GoUdp.isValidUrl("$base#dm=alice.b_1"))
        assertEquals("alice", GoUdp.dm("$base#dm=alice"))
        assertEquals(base, GoUdp.base("$base#dm=alice"))
        for (bad in listOf("$base#dm=", "$base#dm=Alice", "$base#x=a", "$base#dm=" + "a".repeat(33))) assertFalse(bad, GoUdp.isValidUrl(bad))
        assertEquals("" , GoUdp.dm(base))
        assertEquals("203.0.113.5" to 20001, GoUdp.hostPort("$base#dm=alice"))
    }

    @Test fun hostPort() {
        assertEquals("chat.example.org" to 4433, GoUdp.hostPort("goudp://chat.example.org:4433/$print"))
        assertEquals("::1" to 9, GoUdp.hostPort("goudp://[::1]:9/$print"))
    }

    @Test fun helperLines() {
        assertEquals(GoUdp.Line("ID", "QUJD+/=", false), GoUdp.filterLine("ID QUJD+/="))
        assertNull(GoUdp.filterLine("APP not base64!"))
        assertNull(GoUdp.filterLine("EVAL x"))
        assertEquals(GoUdp.Line("STATE", "disconnected a b", false), GoUdp.filterLine("STATE disconnected a\u0001b\r"))
        assertTrue(GoUdp.filterLine("ERR bad key")!!.fatal)
    }

    @Test fun pageCommands() {
        assertEquals("READY", GoUdp.commandFor("ready", 0))
        assertEquals("MSG aGk=\n", GoUdp.commandFor("send aGk=", 0))
        assertEquals("SAVE aGk=\n", GoUdp.commandFor("save aGk=", 0))
        assertEquals("DGRAM aGk=\n", GoUdp.commandFor("dgram aGk=", 0))
        assertNull(GoUdp.commandFor("dgram " + "A".repeat(1_540), 0))
        assertNotNull(GoUdp.filterLine("DGRAM aGk="))
        assertNull(GoUdp.commandFor("send a\nSAVE x", 0))
        assertNull(GoUdp.commandFor("send ", 0))
        assertNull(GoUdp.commandFor("send " + "A".repeat(87_401), 0))
        assertNull(GoUdp.commandFor("send aGk=", GoUdp.MAX_QUEUED + 1))
        assertEquals("a\\'b\\\\c ", GoUdp.jsEscape("a'b\\c\n"))
    }
}
