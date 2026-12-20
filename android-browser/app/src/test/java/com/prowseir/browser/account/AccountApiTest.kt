// Prowseir for Android — tests for the account sign-in client (local validation + reply parsing). by roman a. s. arco
package com.prowseir.browser.account

import java.net.UnknownHostException
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AccountApiTest {
    private val loginOk = "{\"ok\":true,\"token\":\"abc.def\",\"user\":{\"username\":\"Alice_1\",\"karma\":3}}"

    @Test
    fun loginSendsTheServerShape() {
        val f = FakeFactory(200, loginOk)
        val r = AccountApi("https://horeyeus.com/", f::open).login("  alice_1@horeyeus.com ", "hunter22")
        assertTrue(r.error, r.ok)
        assertEquals("abc.def", r.token)
        assertEquals("Alice_1", r.username)
        assertEquals(3, r.karma)
        assertFalse(r.plus)
        val c = f.made[0]
        assertEquals("https://horeyeus.com/api/auth", c.url.toString())
        assertEquals("POST", c.requestMethod)
        assertTrue(c.getRequestProperty("Content-Type").startsWith("application/json"))
        val body = org.json.JSONObject(String(c.sent.toByteArray(), Charsets.UTF_8))
        assertEquals("login", body.getString("action"))
        assertEquals("alice_1", body.getString("username"))
        assertEquals("hunter22", body.getString("password"))
    }

    @Test
    fun signupReturnsTheRecoveryKey() {
        val f = FakeFactory(201, "{\"ok\":true,\"token\":\"t.t\",\"user\":{\"username\":\"newbie\",\"karma\":1},\"recovery_key\":\"HYR-AAAAA-BBBBB\"}")
        val r = AccountApi("https://horeyeus.com", f::open).signup("newbie", "secret1")
        assertTrue(r.error, r.ok)
        assertEquals("HYR-AAAAA-BBBBB", r.recoveryKey)
        assertEquals("signup", org.json.JSONObject(String(f.made[0].sent.toByteArray())).getString("action"))
    }

    @Test
    fun serverErrorsComeThrough() {
        val f = FakeFactory(401, "{\"error\":\"Invalid username or password.\"}")
        val r = AccountApi("https://horeyeus.com", f::open).login("alice", "wrong")
        assertFalse(r.ok)
        assertEquals("Invalid username or password.", r.error)
        assertEquals("", r.token)
        val taken = FakeFactory(409, "{\"error\":\"Username is already taken. Choose another or sign in.\"}")
        assertEquals("Username is already taken. Choose another or sign in.", AccountApi("https://horeyeus.com", taken::open).signup("alice", "secret1").error)
    }

    @Test
    fun validatesLocallyBeforeSending() {
        val f = FakeFactory(200, loginOk)
        val api = AccountApi("https://horeyeus.com", f::open)
        assertEquals(AccountApi.USERNAME_RULE, api.login("ab", "x").error)
        assertEquals(AccountApi.USERNAME_RULE, api.login("has space", "x").error)
        assertEquals(AccountApi.USERNAME_RULE, api.login("a".repeat(25), "x").error)
        assertEquals(AccountApi.BAD_LOGIN, api.login("alice", "").error)
        assertEquals(AccountApi.BAD_LOGIN, api.login("alice", "p".repeat(129)).error)
        assertEquals(AccountApi.SIGNUP_PASSWORD_RULE, api.signup("alice", "12345").error)
        assertEquals(AccountApi.SIGNUP_PASSWORD_RULE, api.signup("alice", "p".repeat(129)).error)
        assertEquals(AccountApi.RESERVED_NAME, api.signup("Admin", "secret1").error)
        assertEquals(AccountApi.RESERVED_NAME, api.signup("horeyeus@horeyeus.com", "secret1").error)
        assertTrue(f.made.isEmpty())
        assertNull(AccountApi.checkSignup("alice-1", "secret1"))
        assertNull(AccountApi.checkLogin("A_b", "x"))
    }

    @Test
    fun statusParsesPlusAndUsage() {
        val f = FakeFactory(
            200,
            "{\"ok\":true,\"plus\":true,\"used\":1234,\"limit\":20971520,\"items\":[{\"kind\":\"bookmarks\",\"rev\":\"e1\",\"size\":1234,\"uploaded\":\"2026-12-19T09:00:00.000Z\"}]}",
        )
        val s = AccountApi("https://horeyeus.com", f::open).status("tok")
        assertTrue(s.error, s.ok)
        assertTrue(s.plus)
        assertEquals(1234L, s.used)
        assertEquals(20971520L, s.limit)
        assertEquals(1, s.items.size)
        assertEquals("bookmarks", s.items[0].kind)
        assertEquals("e1", s.items[0].rev)
        assertEquals("Bearer tok", f.made[0].getRequestProperty("Authorization"))
        assertEquals("https://horeyeus.com/api/sync", f.made[0].url.toString())

        val out = AccountApi("https://horeyeus.com", FakeFactory(401, "{\"error\":\"Sign in to your HoreYeuS account first.\"}")::open).status("old")
        assertFalse(out.ok)
        assertTrue(out.signedOut)
        assertFalse(AccountApi("https://horeyeus.com", f::open).status("").ok)
    }

    @Test
    fun offlineGivesAReadableError() {
        val api = AccountApi("https://horeyeus.com") { throw UnknownHostException("horeyeus.com") }
        assertEquals("Can't reach horeyeus.com (offline?)", api.login("alice", "secret1").error)
        assertEquals("Can't reach horeyeus.com (offline?)", api.status("tok").error)
    }

    @Test
    fun rejectsPlainHttpOrigins() {
        val f = FakeFactory(200, loginOk)
        assertFalse(AccountApi("http://horeyeus.com", f::open).login("alice", "secret1").ok)
        assertTrue(f.made.isEmpty())
    }
}
