// Prowseir for Android — the password manager page: saving and autofill switches, the saved sign-ins,
// and the sites where saving is switched off. Opened only after the phone's screen lock. by roman a. s. arco
package com.prowseir.browser.ui

import android.graphics.Typeface
import android.text.Editable
import android.text.TextWatcher
import android.view.View
import android.widget.LinearLayout
import com.prowseir.browser.App
import com.prowseir.browser.MainActivity
import com.prowseir.browser.data.Login
import com.prowseir.browser.data.LoginBook

class PasswordsScreen(act: MainActivity) : Screen(act) {
    override val title = "Passwords"
    override val secure = true
    private var filter = ""
    private var list: LinearLayout? = null
    private val vault get() = App.i.vault

    override fun actions(bar: LinearLayout) = action(bar, "plus", "Add a password") { edit(null) }

    override fun content(): View = scroll { col ->
        val prefs = act.prefs
        group(col,
            switchRow("Offer to save passwords", "Asks after you sign in to a site. Never in private tabs.", prefs.savePasswords) { prefs.savePasswords = it },
            switchRow("Fill sign-ins automatically", "Fills a saved sign-in on the site it was saved for. With several " +
                "accounts, or on a page that is not encrypted, Prowseir asks first.", prefs.autofillLogins) { prefs.autofillLogins = it })

        val count = vault.read { it.size }
        section(col, if (count == 0) "Saved passwords" else "Saved passwords ($count)")
        if (count == 0) {
            list = null
            val card = Ui.card(act, p)
            card.addView(Ui.text(act, "No passwords yet. Prowseir offers to save one after you sign in to a site, or add one with +.", 14f, p.muted))
            col.addView(card, lin(MATCH, WRAP))
        } else {
            if (count > 6) {
                val field = Ui.input(act, p, "Search passwords")
                field.setText(filter)
                field.addTextChangedListener(object : TextWatcher {
                    override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                    override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                    override fun afterTextChanged(s: Editable?) { filter = s?.toString() ?: ""; fillList() }
                })
                col.addView(field, lin(MATCH, WRAP, b = act.dp(12)))
            } else filter = ""
            val box = Ui.card(act, p, 0)
            list = box
            col.addView(box, lin(MATCH, WRAP))
            fillList()
        }

        val never = vault.read { it.neverList() }
        if (never.isNotEmpty()) {
            section(col, "Never saved")
            group(col, *never.map { origin ->
                row("shield-off", origin.substringAfter("://"), null, Ui.iconButton(act, "x", p.muted, p, "Offer to save here again") {
                    vault.write { it.setNever(origin, false) }
                    reload()
                }.apply { layoutParams = lin(act.dp(44), act.dp(44)) })
            }.toTypedArray())
        }
        col.addView(Ui.text(act, "Passwords are encrypted on this phone with a key kept in the Android Keystore. They are not " +
            "synced or backed up, and \"Delete browsing data\" does not remove them.", 13f, p.muted), lin(MATCH, WRAP, t = act.dp(24)))
    }

    private fun fillList() {
        val box = list ?: return
        box.removeAllViews()
        val items = vault.read { it.search(filter) }
        if (items.isEmpty()) {
            box.addView(Ui.text(act, "Nothing matches.", 14f, p.muted).apply { setPadding(dp(16), dp(16), dp(16), dp(16)) })
            return
        }
        items.forEachIndexed { i, l ->
            if (i > 0) box.addView(Ui.hline(act, p))
            box.addView(row(if (l.secure) "key" else "lock-open", l.host, l.username.ifEmpty { "No user name" },
                Ui.icon(act, "chevron-right", p.muted).apply { layoutParams = lin(act.dp(18), act.dp(18)) }) { detail(l) }, lin(MATCH, WRAP))
        }
    }

    private fun detail(l: Login) {
        val s = Sheet(act)
        val sp = s.p
        s.title(l.host)
        if (!l.secure) s.message("Saved for a page that is not encrypted (http).")
        fun line(label: String, value: View, vararg buttons: View): View {
            val r = Ui.row(act, Ui.column(act, Ui.text(act, label, 12f, sp.muted, Ui.medium, 1), value)
                .apply { layoutParams = lin(0, WRAP, 1f) }, *buttons)
            r.minimumHeight = act.dp(56)
            return r
        }
        s.body.addView(line("User name", Ui.text(act, l.username.ifEmpty { "None" }, 16f, if (l.username.isEmpty()) sp.muted else sp.fg, Ui.regular, 1),
            Ui.button(act, "Copy", Btn.GHOST, sp) { if (l.username.isNotEmpty()) act.copyText(l.username) }), lin(MATCH, WRAP))
        val dots = "\u2022".repeat(l.password.length.coerceIn(6, 12))
        val pw = Ui.text(act, dots, 16f, sp.fg, Typeface.MONOSPACE, 2)
        var shown = false
        val show = Ui.button(act, "Show", Btn.GHOST, sp) { v ->
            shown = !shown
            pw.text = if (shown) l.password else dots
            (v as android.widget.TextView).text = if (shown) "Hide" else "Show"
        }
        s.body.addView(line("Password", pw, show, Ui.button(act, "Copy", Btn.GHOST, sp) { act.copySecret(l.password) }), lin(MATCH, WRAP))
        s.body.addView(Ui.hline(act, sp), lin(MATCH, WRAP, t = act.dp(8), b = act.dp(4)))
        s.action("external", "Open ${l.host}") { act.closeScreens(); act.navigate(l.origin + "/") }
        s.action("pencil", "Edit") { edit(l) }
        s.action("trash", "Delete", sp.danger) {
            Sheets.confirm(act, "Delete this password?", "${l.username.ifEmpty { "The sign-in" }} for ${l.host} is removed from this phone.", "Delete", true) {
                vault.write { it.remove(l.id) }
                reload()
            }
        }
        s.show()
    }

    /** Add (`l` null) or edit a sign-in. */
    private fun edit(l: Login?) {
        val s = Sheet(act)
        val sp = s.p
        s.title(if (l == null) "Add a password" else "Edit password")
        val site = Ui.input(act, sp, "Site, for example example.com")
        site.inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
        val user = Ui.input(act, sp, "User name or email")
        val pass = Ui.input(act, sp, "Password", password = true)
        if (l != null) { site.setText(l.origin); user.setText(l.username); pass.setText(l.password) }
        s.body.addView(site, lin(MATCH, WRAP))
        s.body.addView(user, lin(MATCH, WRAP, t = act.dp(8)))
        s.body.addView(pass, lin(MATCH, WRAP, t = act.dp(8)))
        val error = Ui.text(act, "", 13f, sp.danger)
        error.visibility = View.GONE
        s.body.addView(error, lin(MATCH, WRAP, t = act.dp(8)))
        s.buttons(
            Ui.button(act, "Cancel", Btn.GHOST, sp) { s.dismiss() },
            Ui.button(act, "Save", Btn.PRIMARY, sp) {
                val origin = LoginBook.originOf(site.text.toString())
                val u = user.text.toString().trim()
                val pw = pass.text.toString()
                val problem = when {
                    origin == null -> "Enter the site's address, for example example.com."
                    pw.isEmpty() -> "Enter the password."
                    pw.length > LoginBook.MAX_FIELD || u.length > LoginBook.MAX_FIELD -> "That is too long."
                    else -> null
                }
                if (problem != null || origin == null) {
                    error.text = problem
                    error.visibility = View.VISIBLE
                } else {
                    val ok = vault.write { if (l == null) it.save(origin, u, pw, System.currentTimeMillis()) else it.update(l.id, origin, u, pw) }
                    s.dismiss()
                    if (!ok) act.toast("The password could not be saved.")
                    reload()
                }
            })
        s.show()
        if (l == null) site.postDelayed({ if (s.isShowing) act.showKeyboard(site) }, 220)
    }

    private fun dp(v: Int) = act.dp(v)
}
