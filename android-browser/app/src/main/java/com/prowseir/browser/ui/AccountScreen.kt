// Prowseir for Android — account sign-in, bookmark sync (Plus) and the free encrypted backup.
// by roman a. s. arco
package com.prowseir.browser.ui

import android.text.format.DateUtils
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import com.prowseir.browser.MainActivity
import com.prowseir.browser.R

class AccountScreen(act: MainActivity) : Screen(act) {
    override val title = "Account and sync"
    private var busy = false
    private var statusChecked = false

    override fun content(): View = scroll { col ->
        if (act.sync.signedIn) signedIn(col) else signedOut(col)
    }

    private fun signedOut(col: LinearLayout) {
        val card = Ui.card(act, p)
        val logo = ImageView(act).apply { setImageResource(R.drawable.logo); scaleType = ImageView.ScaleType.FIT_CENTER }
        card.addView(Ui.row(act, logo.apply { layoutParams = lin(act.dp(40), act.dp(40), r = act.dp(12)) },
            Ui.text(act, "Prowseir account", 18f, p.fg, Ui.title, 1).apply { layoutParams = lin(0, WRAP, 1f) },
            Ui.pill(act, "Plus", p.accent)))
        card.addView(Ui.text(act, "One account for this browser, the desktop browser, the extension store and the forum. " +
            "A username and a password, no email or phone number.", 14f, p.muted), lin(MATCH, WRAP, t = act.dp(12), b = act.dp(16)))
        val user = Ui.input(act, p, "Username")
        val pass = Ui.input(act, p, "Password", password = true)
        card.addView(user, lin(MATCH, WRAP))
        card.addView(pass, lin(MATCH, WRAP, t = act.dp(8)))
        val go = { create: Boolean ->
            if (!busy) {
                busy = true
                act.hideKeyboard()
                act.toast(if (create) "Creating account…" else "Signing in…")
                act.sync.signIn(user.text.toString().trim(), pass.text.toString(), create) { error, recovery ->
                    busy = false
                    if (error != null) act.toast(error)
                    else {
                        reload()
                        if (recovery.isNotEmpty()) Sheets.confirm(act, "Save your recovery key",
                            "This key is the only way back into the account if you forget the password. It is shown once:\n\n$recovery",
                            "I saved it") {}
                    }
                }
            }
        }
        val buttons = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
        buttons.addView(Ui.button(act, "Sign in", Btn.PRIMARY, p) { go(false) })
        buttons.addView(Ui.button(act, "Create account", Btn.DEFAULT, p) { go(true) }, lin(WRAP, WRAP, l = act.dp(8)))
        card.addView(buttons, lin(MATCH, WRAP, t = act.dp(16)))
        col.addView(card, lin(MATCH, WRAP))
    }

    private fun signedIn(col: LinearLayout) {
        val prefs = act.prefs
        val avatar = FrameLayout(act)
        avatar.background = Ui.rect(p.accent, act.dpf(24f))
        avatar.addView(Ui.text(act, prefs.accountName.take(1).uppercase(), 20f, p.accentFg, Ui.title, 1), frame(WRAP, WRAP, Gravity.CENTER))
        val head = Ui.row(act, avatar.apply { layoutParams = lin(act.dp(48), act.dp(48), r = act.dp(16)) },
            Ui.column(act, Ui.text(act, "@" + prefs.accountName, 18f, p.fg, Ui.title, 1),
                Ui.text(act, "Signed in", 13f, p.muted, Ui.regular, 1)).apply { layoutParams = lin(0, WRAP, 1f) },
            Ui.pill(act, if (prefs.accountPlus) "Plus" else "Free", if (prefs.accountPlus) p.accent else p.muted))
        col.addView(head, lin(MATCH, WRAP, b = act.dp(24)))

        if (!statusChecked) {
            statusChecked = true
            val before = prefs.accountPlus
            act.sync.refreshStatus { plus, _ -> if (plus != before || !act.sync.signedIn) reload() }
        }

        section(col, "Sync")
        val hasPass = act.sync.hasPassphrase()
        group(col,
            row(null, "Bookmark sync", if (prefs.syncBookmarks && prefs.lastSync > 0) "Last synced " + ago(prefs.lastSync)
            else "Keeps bookmarks the same on your phone and desktop.",
                Ui.row(act, Ui.pill(act, "Plus", p.accent).apply { layoutParams = lin(WRAP, WRAP, r = act.dp(8)) },
                    PSwitch(act, p, prefs.syncBookmarks && prefs.accountPlus) { on -> toggleSync(on) }.apply {
                        isEnabled = prefs.accountPlus
                        contentDescription = "Bookmark sync"
                    })) {
                if (!prefs.accountPlus) plusSheet()
            },
            row(null, "Encrypted backup", "End-to-end encrypted · " +
                (if (prefs.lastBackup > 0) "last backup " + ago(prefs.lastBackup) else "no backup yet")),
            nav(null, "Sync passphrase", if (hasPass) "Set on this phone" else "Not set") { askPassphrase { reload() } })

        val buttons = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
        if (prefs.syncBookmarks && prefs.accountPlus) buttons.addView(Ui.button(act, "Sync now", Btn.PRIMARY, p) {
            work("Syncing…") { done -> act.sync.syncBookmarks(done) }
        }, lin(WRAP, WRAP, r = act.dp(8)))
        buttons.addView(Ui.button(act, "Back up now", if (prefs.syncBookmarks && prefs.accountPlus) Btn.DEFAULT else Btn.PRIMARY, p) {
            withPassphrase { work("Backing up…") { done -> act.sync.backup(done) } }
        })
        buttons.addView(Ui.button(act, "Restore", Btn.DEFAULT, p) {
            Sheets.confirm(act, "Restore the backup?", "Bookmarks on this phone are replaced by the ones in your backup.", "Restore") {
                withPassphrase { work("Restoring…") { done -> act.sync.restore(done) } }
            }
        }, lin(WRAP, WRAP, l = act.dp(8)))
        col.addView(buttons, lin(MATCH, WRAP, t = act.dp(16)))

        col.addView(Ui.text(act, "Everything is encrypted on this phone with your sync passphrase before it is uploaded. " +
            "The server cannot read it, and nobody can recover it without the passphrase. Use the same passphrase on every device.",
            13f, p.muted), lin(MATCH, WRAP, t = act.dp(16)))

        col.addView(Ui.button(act, "Sign out", Btn.DANGER, p) {
            Sheets.confirm(act, "Sign out?", "Sync stops and the passphrase is removed from this phone. Bookmarks stay.", "Sign out", true) {
                act.sync.signOut()
                reload()
            }
        }, lin(WRAP, WRAP, t = act.dp(32)))
    }

    private fun ago(ms: Long): String =
        DateUtils.getRelativeTimeSpanString(ms, System.currentTimeMillis(), DateUtils.MINUTE_IN_MILLIS).toString()

    private fun plusSheet() {
        val s = Sheet(act).title("Bookmark sync needs Plus")
        s.message("Prowseir Plus syncs bookmarks between your devices. The free account keeps one encrypted backup you can " +
            "restore on any device.")
        s.buttons(Ui.button(act, "Not now", Btn.GHOST, p) { s.dismiss() },
            Ui.button(act, "See Plus", Btn.PRIMARY, p) { s.dismiss(); act.closeScreens(); act.navigate("https://horeyeus.com/#plus") })
        s.show()
    }

    private fun toggleSync(on: Boolean) {
        if (!on) { act.prefs.syncBookmarks = false; reload(); return }
        withPassphrase {
            act.prefs.syncBookmarks = true
            work("Syncing…") { done -> act.sync.syncBookmarks(done) }
        }
    }

    private fun withPassphrase(then: () -> Unit) {
        if (act.sync.hasPassphrase()) then() else askPassphrase(then)
    }

    private fun askPassphrase(then: () -> Unit) {
        Sheets.input(act, "Sync passphrase", "At least 10 characters", password = true, action = "Save",
            message = "Use the same passphrase as on your other devices. It never leaves this phone and cannot be reset.") { value ->
            if (!act.sync.passphraseOk(value)) { act.toast("The passphrase needs at least 10 characters."); reload(); return@input }
            act.sync.setPassphrase(value)
            then()
        }
    }

    private fun work(label: String, start: ((Boolean, String) -> Unit) -> Unit) {
        act.toast(label)
        start { ok, message ->
            act.toast(message.ifBlank { if (ok) "Done" else "That did not work." })
            reload()
        }
    }
}
