// Prowseir for Android — bottom sheets (menus, confirmations, small forms). One spring in, 160 ms out,
// a plain scrim behind; no blur. by roman a. s. arco
package com.prowseir.browser.ui

import android.content.Context
import android.text.InputType
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import androidx.dynamicanimation.animation.DynamicAnimation
import com.prowseir.browser.MainActivity

/** A FrameLayout that never grows taller than `maxH` pixels (0 = no limit). */
class MaxHeightFrame(ctx: Context) : FrameLayout(ctx) {
    var maxH = 0
    override fun onMeasure(w: Int, h: Int) {
        if (maxH > 0) super.onMeasure(w, MeasureSpec.makeMeasureSpec(maxH, MeasureSpec.AT_MOST))
        else super.onMeasure(w, h)
    }
}

class Sheet(private val act: MainActivity, val p: Palette = T.p) {
    private val ctx: Context = act
    val body: LinearLayout = LinearLayout(ctx).apply {
        orientation = LinearLayout.VERTICAL
        setPadding(ctx.dp(16), 0, ctx.dp(16), ctx.dp(16))
    }
    private val scrim = View(ctx)
    private val panel = LinearLayout(ctx)
    private val holder = MaxHeightFrame(ctx)
    var onDismiss: (() -> Unit)? = null
    var isShowing = false
        private set
    private var closing = false

    init {
        scrim.setBackgroundColor(Palette.alpha(0xFF000000.toInt(), if (p.isLight) 0.32f else 0.40f))
        scrim.setOnClickListener { dismiss() }
        scrim.contentDescription = "Close"
        panel.orientation = LinearLayout.VERTICAL
        panel.background = Ui.rectTop(p.panel, ctx.dpf(16f))
        panel.isClickable = true
        val handle = FrameLayout(ctx)
        handle.addView(View(ctx).apply { background = Ui.rect(p.border, ctx.dpf(2f)) },
            frame(ctx.dp(36), ctx.dp(4), Gravity.CENTER))
        panel.addView(handle, lin(MATCH, ctx.dp(24)))
        val scroll = ScrollView(ctx).apply {
            isVerticalScrollBarEnabled = false
            overScrollMode = View.OVER_SCROLL_NEVER
            addView(body, FrameLayout.LayoutParams(MATCH, WRAP))
        }
        panel.addView(scroll, lin(MATCH, WRAP))
        holder.addView(panel, frame(MATCH, WRAP, Gravity.BOTTOM))
        var downY = 0f
        handle.setOnTouchListener { _, e ->
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> downY = e.rawY
                MotionEvent.ACTION_MOVE -> panel.translationY = (e.rawY - downY).coerceAtLeast(0f)
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL ->
                    if (panel.translationY > panel.height / 4f) dismiss()
                    else Motion.spring(panel, DynamicAnimation.TRANSLATION_Y, 0f, 700f, 0.85f)
            }
            true
        }
    }

    fun show(): Sheet {
        if (isShowing) return this
        isShowing = true
        act.hideKeyboard()
        val overlay = act.overlay
        holder.maxH = (overlay.height * 0.88f).toInt()
        overlay.addView(scrim, frame(MATCH, MATCH))
        overlay.addView(holder, frame(MATCH, WRAP, Gravity.BOTTOM))
        act.sheets.add(this)
        if (Motion.reduced) {
            Motion.fadeIn(scrim, Motion.REDUCED_FADE)
            Motion.fadeIn(panel, Motion.REDUCED_FADE)
            scrim.animate().alpha(1f).setDuration(Motion.REDUCED_FADE).start()
            return this
        }
        scrim.alpha = 0f
        scrim.animate().alpha(1f).setDuration(Motion.FADE).start()
        panel.visibility = View.INVISIBLE
        panel.post {
            panel.translationY = panel.height.toFloat()
            panel.visibility = View.VISIBLE
            Motion.spring(panel, DynamicAnimation.TRANSLATION_Y, 0f, 700f, 0.85f)
        }
        return this
    }

    fun dismiss() {
        if (!isShowing || closing) return
        closing = true
        act.sheets.remove(this)
        act.hideKeyboard()
        val done = Runnable {
            act.overlay.removeView(scrim)
            act.overlay.removeView(holder)
            isShowing = false
            closing = false
            onDismiss?.invoke()
        }
        if (Motion.reduced) { done.run(); return }
        scrim.animate().alpha(0f).setDuration(Motion.FADE).start()
        panel.animate().translationY(panel.height.toFloat()).setDuration(Motion.FADE).setInterpolator(Motion.accelerate)
            .withLayer().withEndAction(done).start()
    }

    fun title(text: String): Sheet {
        body.addView(Ui.text(ctx, text, 18f, p.fg, Ui.title), lin(MATCH, WRAP, b = ctx.dp(8)))
        return this
    }

    fun message(text: CharSequence): Sheet {
        body.addView(Ui.text(ctx, text, 14f, p.muted), lin(MATCH, WRAP, b = ctx.dp(16)))
        return this
    }

    /** A 52dp row with an icon and a label; closes the sheet, then runs the action. */
    fun action(icon: String, label: String, color: Int = p.fg, run: () -> Unit): Sheet {
        val row = Ui.row(ctx,
            Ui.icon(ctx, icon, color).apply { layoutParams = lin(ctx.dp(24), ctx.dp(24), r = ctx.dp(16)) },
            Ui.text(ctx, label, 16f, color, Ui.regular, 1))
        row.minimumHeight = ctx.dp(52)
        row.background = Ui.ripple(p, null, ctx.dpf(8f))
        row.setPadding(ctx.dp(4), 0, ctx.dp(4), 0)
        row.setOnClickListener { dismiss(); run() }
        body.addView(row, lin(MATCH, WRAP))
        return this
    }

    fun buttons(vararg views: View): Sheet {
        val row = LinearLayout(ctx).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.END }
        views.forEachIndexed { i, v -> row.addView(v, lin(WRAP, WRAP, l = if (i == 0) 0 else ctx.dp(8))) }
        body.addView(row, lin(MATCH, WRAP, t = ctx.dp(8)))
        return this
    }
}

object Sheets {
    fun confirm(act: MainActivity, title: String, message: String, action: String, danger: Boolean = false, yes: () -> Unit) {
        val s = Sheet(act)
        s.title(title).message(message)
        s.buttons(
            Ui.button(act, "Cancel", Btn.GHOST, s.p) { s.dismiss() },
            Ui.button(act, action, if (danger) Btn.DANGER else Btn.PRIMARY, s.p) { s.dismiss(); yes() })
        s.show()
    }

    fun choice(act: MainActivity, title: String, labels: List<String>, selected: Int, pick: (Int) -> Unit) {
        val s = Sheet(act)
        s.title(title)
        labels.forEachIndexed { i, label ->
            val on = i == selected
            val row = Ui.row(act,
                Ui.text(act, label, 16f, if (on) s.p.accent else s.p.fg, if (on) Ui.medium else Ui.regular, 1)
                    .apply { layoutParams = lin(0, WRAP, 1f) },
                Ui.icon(act, "check", if (on) s.p.accent else 0).apply { layoutParams = lin(act.dp(20), act.dp(20)) })
            row.minimumHeight = act.dp(52)
            row.background = Ui.ripple(s.p, null, act.dpf(8f))
            row.setPadding(act.dp(4), 0, act.dp(4), 0)
            row.setOnClickListener { s.dismiss(); pick(i) }
            s.body.addView(row, lin(MATCH, WRAP))
        }
        s.show()
    }

    fun input(act: MainActivity, title: String, hint: String, initial: String = "", password: Boolean = false,
              action: String = "Save", message: String = "", uri: Boolean = false, done: (String) -> Unit) {
        val s = Sheet(act)
        s.title(title)
        if (message.isNotEmpty()) s.message(message)
        val field = Ui.input(act, s.p, hint, password)
        if (uri) field.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI
        field.setText(initial)
        field.setSelection(field.text.length)
        field.imeOptions = EditorInfo.IME_ACTION_DONE
        val submit = {
            val v = field.text.toString()
            s.dismiss()
            done(v)
        }
        field.setOnEditorActionListener { _, id, _ -> if (id == EditorInfo.IME_ACTION_DONE) { submit(); true } else false }
        s.body.addView(field, lin(MATCH, WRAP))
        s.buttons(
            Ui.button(act, "Cancel", Btn.GHOST, s.p) { s.dismiss() },
            Ui.button(act, action, Btn.PRIMARY, s.p) { submit() })
        s.show()
        field.postDelayed({ if (s.isShowing) act.showKeyboard(field) }, 220)
    }
}
