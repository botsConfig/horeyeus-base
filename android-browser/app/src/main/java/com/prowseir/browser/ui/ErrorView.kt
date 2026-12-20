// Prowseir for Android — the page shown instead of a site that could not be loaded. by roman a. s. arco
package com.prowseir.browser.ui

import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.PageError
import com.prowseir.browser.core.UrlInput

object ErrorView {
    fun build(act: MainActivity, p: Palette, e: PageError): View {
        val (icon, title, hint) = when (e.kind) {
            PageError.Kind.OFFLINE -> Triple("wifi-off", "No connection", "Check Wi-Fi or mobile data, then try again.")
            PageError.Kind.CERT -> Triple("lock-open", "Certificate problem",
                "The connection to this site is not private, so it was not opened.")
            PageError.Kind.TOR -> Triple("onion", "Waiting for Tor", "Tor mode is on. Pages open once Tor is connected.")
            PageError.Kind.UNREACHABLE -> Triple("alert", "Can't reach site", "The site did not answer. It may be down or the address may be wrong.")
        }
        val col = LinearLayout(act).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(p.bg)
            isClickable = true
            setPadding(act.dp(32), act.dp(32), act.dp(32), act.dp(32))
        }
        col.addView(Ui.icon(act, icon, if (e.kind == PageError.Kind.TOR) p.tor else p.muted), lin(act.dp(64), act.dp(64)))
        col.addView(Ui.text(act, title, 18f, p.fg, Ui.title).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(16)))
        col.addView(Ui.text(act, UrlInput.hostOf(e.url), 14f, p.fg).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(8)))
        col.addView(Ui.text(act, hint, 14f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = act.dp(8)))
        val detail = Ui.text(act, e.detail, 12f, p.muted).apply { gravity = Gravity.CENTER; visibility = View.GONE }
        val row = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER }
        row.addView(Ui.button(act, "Retry", Btn.PRIMARY, p) { act.retryCurrent() })
        if (e.detail.isNotBlank()) row.addView(Ui.button(act, "Details", Btn.GHOST, p) {
            detail.visibility = if (detail.visibility == View.VISIBLE) View.GONE else View.VISIBLE
        }, lin(WRAP, WRAP, l = act.dp(8)))
        col.addView(row, lin(MATCH, WRAP, t = act.dp(24)))
        col.addView(detail, lin(MATCH, WRAP, t = act.dp(16)))
        return col
    }
}
