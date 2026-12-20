// Prowseir for Android — three short welcome pages: the brand, a theme, the shield. Skippable.
// by roman a. s. arco
package com.prowseir.browser.ui

import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import com.prowseir.browser.MainActivity
import com.prowseir.browser.R

class Onboarding(private val act: MainActivity, start: Int = 0) : FrameLayout(act) {
    var page = start
        private set
    private val p get() = T.p

    init {
        isClickable = true
        build()
    }

    private fun build() {
        removeAllViews()
        setBackgroundColor(p.bg)
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(24), dp(16), dp(24), dp(24)) }
        col.addView(Ui.button(act, "Skip", Btn.GHOST, p) { act.finishOnboarding() }, lin(WRAP, WRAP, gravity = Gravity.END))
        // Every rebuild gets its own containers: a view can only ever sit in one parent.
        val holder = FrameLayout(act)
        col.addView(holder, lin(MATCH, 0, 1f))
        val dots = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER }
        col.addView(dots, lin(MATCH, dp(24)))
        col.addView(Ui.button(act, if (page == 2) "Start browsing" else "Continue", Btn.PRIMARY, p) {
            if (page == 2) act.finishOnboarding() else { page++; build() }
        }, lin(MATCH, dp(48), t = dp(16)))
        addView(col, frame(MATCH, MATCH))
        for (i in 0..2) dots.addView(View(act).apply { background = Ui.rect(if (i == page) p.accent else p.border, context.dpf(4f)) },
            lin(dp(if (i == page) 20 else 8), dp(8), l = dp(4), r = dp(4)))
        val v = when (page) { 0 -> brand(); 1 -> themes(); else -> shield() }
        holder.addView(v, frame(MATCH, WRAP, Gravity.CENTER))
        Motion.fadeIn(v, Motion.PAGE, dp(8).toFloat())
    }

    private fun brand(): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL }
        col.addView(ImageView(act).apply { setImageResource(R.drawable.logo); scaleType = ImageView.ScaleType.FIT_CENTER }, lin(dp(120), dp(86)))
        col.addView(Ui.text(act, "Prowseir", 28f, p.fg, Ui.title).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = dp(24)))
        col.addView(Ui.text(act, "by roman a. s. arco", 14f, p.muted).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = dp(4)))
        col.addView(Ui.text(act, "A fast, private browser that blocks trackers and ads, with the same look as Prowseir on your desktop.",
            16f, p.fg).apply { gravity = Gravity.CENTER }, lin(MATCH, WRAP, t = dp(24)))
        return col
    }

    private fun themes(): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        col.addView(Ui.text(act, "Pick a look", 24f, p.fg, Ui.title), lin(MATCH, WRAP, b = dp(16)))
        for (t in Themes.all) {
            val on = t.key == act.prefs.theme
            val swatch = LinearLayout(act).apply { orientation = LinearLayout.HORIZONTAL }
            for (c in intArrayOf(t.bg, t.card, t.accent)) swatch.addView(View(act).apply { background = Ui.rect(c, context.dpf(4f), t.border, dp(1)) },
                lin(dp(18), dp(18), r = dp(4)))
            val row = Ui.row(act, swatch.apply { layoutParams = lin(WRAP, WRAP, r = dp(12)) },
                Ui.text(act, t.label, 16f, p.fg, if (on) Ui.medium else Ui.regular, 1).apply { layoutParams = lin(0, WRAP, 1f) },
                Ui.icon(act, "check", if (on) p.accent else 0).apply { layoutParams = lin(dp(20), dp(20)) })
            row.minimumHeight = dp(48)
            row.setPadding(dp(12), 0, dp(12), 0)
            row.background = Ui.ripple(p, Ui.rect(if (on) p.card else 0, context.dpf(8f), if (on) p.accent else 0, if (on) dp(1) else 0), context.dpf(8f))
            row.setOnClickListener { if (!on) act.applyTheme(t.key) }
            col.addView(row, lin(MATCH, WRAP, b = dp(4)))
        }
        return col
    }

    private fun shield(): View {
        val col = LinearLayout(act).apply { orientation = LinearLayout.VERTICAL }
        col.addView(Ui.icon(act, "shield", p.ok), lin(dp(48), dp(48), b = dp(16)))
        col.addView(Ui.text(act, "The shield is on", 24f, p.fg, Ui.title), lin(MATCH, WRAP, b = dp(8)))
        col.addView(Ui.text(act, "Trackers and ads from other sites are blocked before they load. You can change the level or " +
            "switch it off for a site with the shield button in the toolbar.", 16f, p.fg), lin(MATCH, WRAP, b = dp(24)))
        col.addView(Ui.button(act, "Make Prowseir my default browser", Btn.DEFAULT, p) { act.requestDefaultBrowser() }, lin(MATCH, dp(48)))
        return col
    }

    /** Called after a theme change so the pages take the new colours. */
    fun retheme() = build()
}
