// Prowseir for Android — the small view kit every screen is built from: text, buttons, cards, switches,
// inputs. Tokens follow the desktop redesign (page_style.hpp) mapped to phone sizes. by roman a. s. arco
package com.prowseir.browser.ui

import android.animation.ValueAnimator
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.os.Build
import android.text.InputType
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView

/** The palette in use. Screens read it when they are built; a theme change rebuilds them. */
object T {
    @Volatile var p: Palette = Themes.all[0]
}

fun Context.dp(v: Int): Int = (v * resources.displayMetrics.density + 0.5f).toInt()
fun Context.dpf(v: Float): Float = v * resources.displayMetrics.density
fun View.dp(v: Int): Int = context.dp(v)

const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT

fun lin(w: Int, h: Int, weight: Float = 0f, l: Int = 0, t: Int = 0, r: Int = 0, b: Int = 0, gravity: Int = Gravity.NO_GRAVITY) =
    LinearLayout.LayoutParams(w, h, weight).apply {
        setMargins(l, t, r, b)
        if (gravity != Gravity.NO_GRAVITY) this.gravity = gravity
    }

fun frame(w: Int, h: Int, gravity: Int = Gravity.NO_GRAVITY, l: Int = 0, t: Int = 0, r: Int = 0, b: Int = 0) =
    FrameLayout.LayoutParams(w, h, gravity).apply { setMargins(l, t, r, b) }

enum class Btn { PRIMARY, DEFAULT, GHOST, DANGER }

object Ui {
    val regular: Typeface = Typeface.create("sans-serif", Typeface.NORMAL)
    val medium: Typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
    val title: Typeface = if (Build.VERSION.SDK_INT >= 28) Typeface.create(regular, 600, false)
    else Typeface.create("sans-serif", Typeface.BOLD)

    fun rect(color: Int, radius: Float, stroke: Int = 0, strokeW: Int = 0): GradientDrawable = GradientDrawable().apply {
        setColor(color)
        cornerRadius = radius
        if (strokeW > 0) setStroke(strokeW, stroke)
    }

    fun rectTop(color: Int, radius: Float): GradientDrawable = GradientDrawable().apply {
        setColor(color)
        cornerRadii = floatArrayOf(radius, radius, radius, radius, 0f, 0f, 0f, 0f)
    }

    /** Ripple in `fg` at 12 %; `radius` < 0 gives a borderless circle. */
    fun ripple(p: Palette, content: Drawable?, radius: Float): RippleDrawable {
        val tint = ColorStateList.valueOf(Palette.alpha(p.fg, 0.12f))
        return if (radius < 0f) RippleDrawable(tint, content, null)
        else RippleDrawable(tint, content, rect(0xFFFFFFFF.toInt(), radius))
    }

    fun text(ctx: Context, s: CharSequence, sp: Float, color: Int, tf: Typeface = regular, lines: Int = 0): TextView =
        TextView(ctx).apply {
            text = s
            setTextSize(TypedValue.COMPLEX_UNIT_SP, sp)
            setTextColor(color)
            typeface = tf
            includeFontPadding = false
            setLineSpacing(0f, 1.3f)
            if (sp >= 24f) letterSpacing = -0.01f
            if (lines > 0) {
                maxLines = lines
                ellipsize = TextUtils.TruncateAt.END
            }
        }

    fun icon(ctx: Context, name: String, color: Int, filled: Boolean = false): ImageView = ImageView(ctx).apply {
        setImageDrawable(IconDrawable(name, color, filled))
        scaleType = ImageView.ScaleType.FIT_CENTER
    }

    /** 44dp touch target with a 24dp icon. */
    fun iconButton(ctx: Context, name: String, color: Int, p: Palette, desc: String, onClick: (View) -> Unit): ImageView =
        icon(ctx, name, color).apply {
            val pad = ctx.dp(10)
            setPadding(pad, pad, pad, pad)
            background = ripple(p, null, -1f)
            contentDescription = desc
            isClickable = true
            isFocusable = true
            setOnClickListener(onClick)
        }

    fun button(ctx: Context, label: String, kind: Btn, p: Palette, onClick: (View) -> Unit): TextView {
        val r = ctx.dpf(8f)
        val (bg, fg) = when (kind) {
            Btn.PRIMARY -> rect(p.accent, r) to p.accentFg
            Btn.DEFAULT -> rect(p.card, r, p.border, ctx.dp(1)) to p.fg
            Btn.GHOST -> rect(0, r) to p.fg
            Btn.DANGER -> rect(0, r, p.danger, ctx.dp(1)) to p.danger
        }
        return text(ctx, label, 14f, fg, medium, 1).apply {
            gravity = Gravity.CENTER
            minHeight = ctx.dp(44)
            minWidth = ctx.dp(64)
            setPadding(ctx.dp(16), 0, ctx.dp(16), 0)
            background = ripple(p, bg, r)
            isClickable = true
            isFocusable = true
            setOnClickListener(onClick)
            Motion.press(this, 0.98f)
        }
    }

    fun card(ctx: Context, p: Palette, pad: Int = 16): LinearLayout = LinearLayout(ctx).apply {
        orientation = LinearLayout.VERTICAL
        background = rect(p.panel, ctx.dpf(12f), p.border, ctx.dp(1))
        val d = ctx.dp(pad)
        setPadding(d, d, d, d)
    }

    fun hline(ctx: Context, p: Palette): View = View(ctx).apply {
        setBackgroundColor(p.border)
        layoutParams = lin(MATCH, ctx.dp(1))
    }

    fun space(ctx: Context, h: Int): View = View(ctx).apply { layoutParams = lin(MATCH, ctx.dp(h)) }

    fun pill(ctx: Context, label: String, color: Int): TextView = text(ctx, label, 12f, color, medium, 1).apply {
        gravity = Gravity.CENTER
        minHeight = ctx.dp(22)
        setPadding(ctx.dp(8), 0, ctx.dp(8), 0)
        background = rect(0, ctx.dpf(11f), color, ctx.dp(1))
    }

    fun input(ctx: Context, p: Palette, hint: String, password: Boolean = false): EditText = EditText(ctx).apply {
        this.hint = hint
        setHintTextColor(p.muted)
        setTextColor(p.fg)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
        typeface = regular
        includeFontPadding = false
        isSingleLine = true
        minHeight = ctx.dp(48)
        setPadding(ctx.dp(12), 0, ctx.dp(12), 0)
        background = rect(p.bg, ctx.dpf(8f), p.border, ctx.dp(1))
        inputType = if (password) InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
        else InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        setOnFocusChangeListener { _, has ->
            background = rect(p.bg, ctx.dpf(8f), if (has) p.accent else p.border, ctx.dp(if (has) 2 else 1))
        }
    }

    fun row(ctx: Context, vararg views: View): LinearLayout = LinearLayout(ctx).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        for (v in views) addView(v)
    }

    fun column(ctx: Context, vararg views: View): LinearLayout = LinearLayout(ctx).apply {
        orientation = LinearLayout.VERTICAL
        for (v in views) addView(v)
    }
}

/** Switch: 52x32 track, 24dp knob; knob slides in 160 ms. */
class PSwitch(ctx: Context, private val p: Palette, checked: Boolean, private val onChange: (Boolean) -> Unit) : View(ctx) {
    var isChecked: Boolean = checked
        private set
    private var f = if (checked) 1f else 0f
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val box = RectF()
    private var anim: ValueAnimator? = null

    init {
        isClickable = true
        isFocusable = true
        contentDescription = "Switch"
        setOnClickListener { setChecked(!isChecked, true, true) }
    }

    fun setChecked(on: Boolean, animate: Boolean = false, notify: Boolean = false) {
        if (on == isChecked) return
        isChecked = on
        anim?.cancel()
        val to = if (on) 1f else 0f
        if (!animate || Motion.reduced) {
            f = to
            invalidate()
        } else {
            anim = ValueAnimator.ofFloat(f, to).apply {
                duration = 160
                interpolator = Motion.standard
                addUpdateListener { f = it.animatedValue as Float; invalidate() }
                start()
            }
        }
        if (notify) onChange(on)
    }

    override fun onMeasure(w: Int, h: Int) = setMeasuredDimension(dp(52), dp(44))

    override fun onDraw(c: Canvas) {
        val w = dp(52).toFloat()
        val h = dp(32).toFloat()
        val top = (height - h) / 2f
        box.set(0f, top, w, top + h)
        val a = if (isEnabled) 1f else 0.5f
        paint.style = Paint.Style.FILL
        paint.color = Palette.alpha(Palette.mix(p.border, p.accent, f), a)
        c.drawRoundRect(box, h / 2f, h / 2f, paint)
        val r = dp(12).toFloat()
        val cx = dp(16) + (w - dp(32)) * f
        paint.color = Palette.alpha(Palette.mix(p.fg, p.accentFg, f), a)
        c.drawCircle(cx, top + h / 2f, r, paint)
    }
}

/** Pill-shaped choice of a few options; the selected one is filled with the accent. */
class Segmented(ctx: Context, private val p: Palette, private val labels: List<String>, selected: Int,
                private val onPick: (Int) -> Unit) : LinearLayout(ctx) {
    var selected: Int = selected
        private set

    init {
        orientation = HORIZONTAL
        val pad = dp(2)
        setPadding(pad, pad, pad, pad)
        background = Ui.rect(p.bar, dpf(20f), p.border, dp(1))
        labels.forEachIndexed { i, s ->
            val t = Ui.text(ctx, s, 14f, p.fg, Ui.medium, 1)
            t.gravity = Gravity.CENTER
            t.minHeight = dp(36)
            t.setPadding(dp(14), 0, dp(14), 0)
            t.isClickable = true
            t.setOnClickListener { select(i, true) }
            addView(t, lin(WRAP, WRAP, 1f))
        }
        paintState()
    }

    private fun dpf(v: Float) = context.dpf(v)

    fun select(i: Int, notify: Boolean) {
        if (i == selected) return
        selected = i
        paintState()
        if (notify) onPick(i)
    }

    private fun paintState() {
        for (i in 0 until childCount) {
            val t = getChildAt(i) as TextView
            val on = i == selected
            t.background = if (on) Ui.rect(p.accent, dpf(18f)) else null
            t.setTextColor(if (on) p.accentFg else p.fg)
        }
    }
}
