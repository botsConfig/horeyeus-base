// Prowseir for Android — connects the account and the end-to-end encrypted sync engine to the app:
// where the token and passphrase live, when a sync runs, and how bookmarks move in and out of the
// database. by roman a. s. arco
package com.prowseir.browser.account

import com.prowseir.browser.App
import com.prowseir.browser.core.Net
import com.prowseir.browser.data.Secrets
import java.io.File

class SyncManager(private val app: App) {
    private val api = AccountApi(Net.ORIGIN) { Net.open(it) }
    private val dir = File(app.filesDir, "sync")
    private val paths = SyncPaths(File(dir, "bookmarks.tsv"), File(dir, "notes.txt"), File(dir, "vault.bin"), File(dir, "state"))
    @Volatile private var busy = false
    private val autoSync = Runnable { if (app.prefs.syncBookmarks) syncBookmarks { _, _ -> } }

    val signedIn: Boolean get() = app.prefs.accountName.isNotEmpty() && token() != null
    private fun token(): String? = app.secrets.get(Secrets.TOKEN)
    fun hasPassphrase(): Boolean = app.secrets.get(Secrets.PASSPHRASE) != null
    fun passphraseOk(p: String): Boolean = Sealer.passphraseLongEnough(p)
    fun setPassphrase(p: String) = app.secrets.put(Secrets.PASSPHRASE, p)

    /** Signs in or creates the account. `done(error, recoveryKey)`: error is null on success. */
    fun signIn(username: String, password: String, create: Boolean, done: (String?, String) -> Unit) {
        val local = if (create) AccountApi.checkSignup(username, password) else AccountApi.checkLogin(username, password)
        if (local != null) { done(local, ""); return }
        app.io.execute {
            val r = if (create) api.signup(username, password) else api.login(username, password)
            var plus = false
            if (r.ok) {
                app.secrets.put(Secrets.TOKEN, r.token)
                val st = api.status(r.token)
                plus = st.ok && st.plus
            }
            app.ui {
                if (r.ok) {
                    app.prefs.accountName = r.username
                    app.prefs.accountPlus = plus
                    done(null, r.recoveryKey)
                } else done(r.error.ifBlank { "Sign-in failed." }, "")
            }
        }
    }

    fun signOut() {
        app.secrets.remove(Secrets.TOKEN)
        app.secrets.remove(Secrets.PASSPHRASE)
        app.prefs.accountName = ""
        app.prefs.accountPlus = false
        app.prefs.syncBookmarks = false
    }

    /** Asks the server whether the account has Plus. `done(plus, error)`. */
    fun refreshStatus(done: (Boolean, String?) -> Unit) {
        val t = token() ?: run { done(false, "Not signed in."); return }
        app.io.execute {
            val st = api.status(t)
            app.ui {
                if (st.ok) app.prefs.accountPlus = st.plus
                if (st.signedOut) signOut()
                done(st.ok && st.plus, if (st.ok) null else st.error.ifBlank { "Could not reach the account server." })
            }
        }
    }

    private fun exec(done: (Boolean, String) -> Unit, work: (SyncEngine, Sealer) -> Report, after: (Report) -> Unit) {
        val t = token()
        val pass = app.secrets.get(Secrets.PASSPHRASE)
        if (t == null) { done(false, "Sign in first."); return }
        if (pass == null) { done(false, "Set a sync passphrase first."); return }
        if (busy) { done(false, "A sync is already running."); return }
        busy = true
        app.io.execute {
            var rep: Report? = null
            var error = ""
            val sealer = Sealer(pass)
            try {
                dir.mkdirs()
                paths.stateDir.mkdirs()
                paths.bookmarks.writeText(app.db.exportBookmarksTsv())
                val r = work(SyncEngine(paths, HttpSyncTransport(Net.ORIGIN, t, { Net.open(it) })), sealer)
                rep = r
                if (r.ok) after(r)
            } catch (e: Exception) {
                error = e.message ?: "Sync failed."
            } finally {
                sealer.wipe()
                busy = false
            }
            app.ui {
                val r = rep
                when {
                    r == null -> done(false, error)
                    r.authRequired -> { signOut(); done(false, "Signed out: sign in again to sync.") }
                    r.plusRequired -> { app.prefs.accountPlus = false; done(false, r.message.ifBlank { "Bookmark sync needs Prowseir Plus." }) }
                    r.wrongPassphrase -> done(false, "The sync passphrase does not match the one used on your other devices.")
                    else -> done(r.ok, r.message)
                }
            }
        }
    }

    /** Plus: three-way merge of bookmarks with the account. Notes and vault copies are passed through untouched. */
    fun syncBookmarks(done: (Boolean, String) -> Unit) = exec(done, { e, s -> e.syncPlus(s) }) {
        if (paths.bookmarks.isFile) app.db.importBookmarksTsv(paths.bookmarks.readText())
        app.prefs.lastSync = System.currentTimeMillis()
    }

    /** Free: one sealed copy of the bookmarks on the account. */
    fun backup(done: (Boolean, String) -> Unit) = exec(done, { e, s -> e.backupFree(s) }) {
        app.prefs.lastBackup = System.currentTimeMillis()
    }

    fun restore(done: (Boolean, String) -> Unit) = exec(done, { e, s -> e.restoreFree(s) }) {
        if (paths.bookmarks.isFile) app.db.importBookmarksTsv(paths.bookmarks.readText())
    }

    /** Called after a bookmark was added, edited or removed: syncs a little later, once. */
    fun bookmarksChanged() {
        if (!app.prefs.syncBookmarks || !signedIn) return
        app.main.removeCallbacks(autoSync)
        app.main.postDelayed(autoSync, 20000)
    }

    /** Called when the app comes to the front: syncs if the last one is older than 15 minutes. */
    fun onForeground() {
        if (!app.prefs.syncBookmarks || !signedIn || !hasPassphrase()) return
        if (System.currentTimeMillis() - app.prefs.lastSync < 15 * 60 * 1000L) return
        app.main.removeCallbacks(autoSync)
        app.main.postDelayed(autoSync, 3000)
    }

    fun onBackground() = app.main.removeCallbacks(autoSync)
}
