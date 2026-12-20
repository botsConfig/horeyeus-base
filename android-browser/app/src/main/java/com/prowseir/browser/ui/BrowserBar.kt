// Prowseir for Android — the toolbar: shield button, address pill, tab count and menu, with the load
// progress line on its page-facing edge. Sits at the bottom by default, or on top. by roman a. s. arco
package com.prowseir.browser.ui

import android.animation.ObjectAnimator
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.text.Editable
import android.text.InputType
import android.text.SpannableString
import android.text.Spanned
import android.text.TextWatcher
import android.text.style.ForegroundColorSpan
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import com.prowseir.browser.MainActivity
import com.prowseir.browser.core.Tab
import com.prowseir.browser.core.UrlInput
import kotlin.math.abs

/** Rounded square with the number of open tabs. */
class TabCountView(ctx: Context, private val color: Int) : View(ctx) {
    var count = 1
        set(v) { if (v != field) { field = v; invalidate() } }
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val box = RectF()

    override fun onDraw(c: Canvas) {
        val s = dp(22).toFloat()
        val l = (width - s) / 2f
        val t = (height - s) / 2f
        box.set(l, t, l + s, t + s)
        paint.color = color
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = context.dpf(1.5f)
        c.drawRoundRect(box, context.dpf(6f), context.dpf(6f), paint)
        paint.style = Paint.Style.FILL
        paint.typeface = Ui.medium
        paint.textAlign = Paint.Align.CENTER
        paint.textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 11f, resources.displayMetrics)
        val label = if (count > 99) ":D" else count.toString()
        c.drawText(label, width / 2f, height / 2f - (paint.descent() + paint.ascent()) / 2f, paint)
    }
}

class BrowserBar(private val act: MainActivity, private val p: Palette, private val onTop: Boolean,
                 private val incognito: Boolean) : FrameLayout(act) {
    private val shieldIcon: ImageView
    private val shieldBadge: TextView
    private val shieldBox: FrameLayout
    private val lockIcon: ImageView
    val field: EditText
    private val reload: ImageView
    private val tabsBtn: TabCountView
    private val menuBtn: ImageView
    private val progress = View(act)
    private val torStrip = View(act)
    private var progressAnim: ObjectAnimator? = null
    var isEditing = false
        private set
    private var settingText = false
    private var shownUrl = ""
    private var loading = false

    // Swipes on the bar: sideways switches tabs, away from the screen edge opens the tab switcher.
    private val slop = ViewConfiguration.get(act).scaledTouchSlop
    private var downX = 0f
    private var downY = 0f
    private var swiping = false

    init {
        setBackgroundColor(p.bar)
        val row = LinearLayout(act).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(4), 0, dp(4), 0)
        }
        shieldIcon = Ui.icon(act, "shield", p.muted)
        shieldBadge = Ui.text(act, "", 11f, p.accentFg, Ui.medium, 1).apply {
            gravity = Gravity.CENTER
            minWidth = dp(16)
            setPadding(dp(4), 0, dp(4), 0)
            background = Ui.rect(p.accent, context.dpf(8f))
            visibility = View.GONE
        }
        shieldBox = FrameLayout(act).apply {
            addView(shieldIcon, frame(dp(24), dp(24), Gravity.CENTER))
            addView(shieldBadge, frame(WRAP, dp(16), Gravity.TOP or Gravity.END, t = dp(4), r = dp(2)))
            background = Ui.ripple(p, null, -1f)
            contentDescription = "Shield"
            setOnClickListener { act.openShieldSheet() }
        }
        row.addView(shieldBox, lin(dp(44), dp(44)))

        val pill = FrameLayout(act)
        pill.background = Ui.rect(p.card, context.dpf(22f), if (incognito) p.accent else 0, if (incognito) dp(1) else 0)
        lockIcon = Ui.icon(act, "search", p.muted)
        pill.addView(lockIcon, frame(dp(18), dp(18), Gravity.CENTER_VERTICAL or Gravity.START, l = dp(14)))
        field = EditText(act).apply {
            background = null
            setTextColor(p.fg)
            setHintTextColor(p.muted)
            hint = "Search or type address"
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
            typeface = Ui.regular
            includeFontPadding = false
            isSingleLine = true
            setSelectAllOnFocus(true)
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(40), 0, dp(42), 0)
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            imeOptions = EditorInfo.IME_ACTION_GO or EditorInfo.IME_FLAG_NO_EXTRACT_UI or
                (if (incognito) EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING else 0)
            highlightColor = Palette.alpha(p.accent, 0.35f)
        }
        pill.addView(field, frame(MATCH, MATCH))
        reload = Ui.iconButton(act, "rotate-cw", p.muted, p, "Reload") { if (isEditing) field.setText("") else act.reloadOrStop() }
        reload.setPadding(dp(9), dp(9), dp(9), dp(9))
        pill.addView(reload, frame(dp(38), dp(38), Gravity.CENTER_VERTICAL or Gravity.END, r = dp(3)))
        row.addView(pill, lin(0, dp(44), 1f, l = dp(2), r = dp(2)))

        tabsBtn = TabCountView(act, p.fg).apply {
            background = Ui.ripple(p, null, -1f)
            contentDescription = "Tabs"
            isClickable = true
            setOnClickListener { act.openTabSwitcher() }
        }
        row.addView(tabsBtn, lin(dp(44), dp(44)))
        menuBtn = Ui.iconButton(act, "ellipsis-vertical", p.fg, p, "Menu") { act.openMenu() }
        row.addView(menuBtn, lin(dp(44), dp(44)))
        addView(row, frame(MATCH, MATCH))

        val edge = if (onTop) Gravity.BOTTOM else Gravity.TOP
        addView(View(act).apply { setBackgroundColor(p.border) }, frame(MATCH, dp(1), edge))
        torStrip.setBackgroundColor(p.tor)
        torStrip.visibility = View.GONE
        addView(torStrip, frame(MATCH, dp(2), Gravity.TOP))
        progress.setBackgroundColor(p.accent)
        progress.pivotX = 0f
        progress.scaleX = 0f
        progress.visibility = View.GONE
        addView(progress, frame(MATCH, dp(2), edge))

        field.setOnFocusChangeListener { _, has -> if (has) beginEdit() else endEdit() }
        field.setOnEditorActionListener { _, id, _ ->
            if (id == EditorInfo.IME_ACTION_GO || id == EditorInfo.IME_ACTION_DONE || id == EditorInfo.IME_NULL) {
                val text = field.text.toString().trim()
                if (text.isNotEmpty()) act.onBarSubmit(text)
                true
            } else false
        }
        field.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun afterTextChanged(s: Editable?) {
                if (isEditing && !settingText) act.onBarTextChanged(s?.toString() ?: "")
            }
        })
    }

    private fun setFieldText(s: CharSequence) {
        settingText = true
        field.setText(s)
        settingText = false
    }

    private fun beginEdit() {
        if (isEditing) return
        isEditing = true
        shieldBox.visibility = View.GONE
        tabsBtn.visibility = View.GONE
        menuBtn.visibility = View.GONE
        (lockIcon.drawable as IconDrawable).let { lockIcon.setImageDrawable(IconDrawable("search", p.muted)) }
        reload.setImageDrawable(IconDrawable("x", p.muted))
        reload.contentDescription = "Clear"
        setFieldText(if (UrlInput.isHttp(shownUrl)) shownUrl else "")
        field.selectAll()
        act.onBarEditing(true)
    }

    private fun endEdit() {
        if (!isEditing) return
        isEditing = false
        shieldBox.visibility = View.VISIBLE
        tabsBtn.visibility = View.VISIBLE
        menuBtn.visibility = View.VISIBLE
        act.onBarEditing(false)
        act.currentTab()?.let { show(it, act.tabCount(it.incognito), act.torMode) }
    }

    fun startEditing() {
        field.requestFocus()
        act.showKeyboard(field)
    }

    fun stopEditing() {
        if (field.hasFocus()) field.clearFocus()
    }

    fun fill(text: String) {
        setFieldText(text)
        field.setSelection(field.text.length)
        act.onBarTextChanged(text)
    }

    /** Shows the tab's address, lock, shield state and counters (ignored for the text while typing). */
    fun show(tab: Tab, tabCount: Int, tor: Boolean) {
        tabsBtn.count = tabCount
        torStrip.visibility = if (tor) View.VISIBLE else View.GONE
        val blocked = tab.blocked
        val shieldOn = !tab.showHome && !tab.shieldOff && act.shieldEnabled()
        shieldIcon.setImageDrawable(IconDrawable(if (shieldOn || tab.showHome) "shield" else "shield-off",
            if (shieldOn && blocked > 0) p.ok else p.muted))
        if (shieldOn && blocked > 0) {
            shieldBadge.text = if (blocked > 99) "99+" else blocked.toString()
            shieldBadge.visibility = View.VISIBLE
        } else shieldBadge.visibility = View.GONE
        setLoading(tab.loading && !tab.showHome)
        if (isEditing) return
        shownUrl = if (tab.showHome) "" else tab.url
        if (tab.showHome || !UrlInput.isHttp(tab.url)) {
            setFieldText("")
            lockIcon.setImageDrawable(IconDrawable(if (tor) "onion" else "search", if (tor) p.tor else p.muted))
            reload.visibility = View.INVISIBLE
            return
        }
        reload.visibility = View.VISIBLE
        val (host, rest) = UrlInput.splitForDisplay(tab.url)
        val s = SpannableString(host + rest)
        s.setSpan(ForegroundColorSpan(p.fg), 0, host.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        if (rest.isNotEmpty()) s.setSpan(ForegroundColorSpan(p.muted), host.length, s.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        setFieldText(s)
        val secure = tab.url.startsWith("https://")
        lockIcon.setImageDrawable(when {
            tor -> IconDrawable("onion", p.tor)
            secure -> IconDrawable("lock", p.muted)
            else -> IconDrawable("lock-open", p.danger)
        })
    }

    private fun setLoading(on: Boolean) {
        if (isEditing) return
        if (on != loading || reload.drawable == null) {
            loading = on
            reload.setImageDrawable(IconDrawable(if (on) "x" else "rotate-cw", p.muted))
            reload.contentDescription = if (on) "Stop" else "Reload"
        }
    }

    /** 0..100. Jumps to 10 % at once, eases to each new value, fades out when the page is in. */
    fun setProgress(value: Int, active: Boolean) {
        progressAnim?.cancel()
        if (!active || value >= 100) {
            if (progress.visibility == View.VISIBLE) {
                progress.scaleX = 1f
                Motion.fadeOut(progress, Motion.FADE) { progress.scaleX = 0f }
            }
            return
        }
        val target = (value.coerceAtLeast(10)) / 100f
        if (progress.visibility != View.VISIBLE) {
            progress.animate().cancel()
            progress.alpha = 1f
            progress.scaleX = 0.1f
            progress.visibility = View.VISIBLE
        }
        if (Motion.reduced || target <= progress.scaleX) { progress.scaleX = target; return }
        progressAnim = ObjectAnimator.ofFloat(progress, View.SCALE_X, progress.scaleX, target).apply {
            duration = 200
            interpolator = Motion.standard
            start()
        }
    }

    override fun onInterceptTouchEvent(e: MotionEvent): Boolean {
        if (isEditing) return false
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> { downX = e.x; downY = e.y; swiping = false }
            MotionEvent.ACTION_MOVE -> if (abs(e.x - downX) > slop * 2 || abs(e.y - downY) > slop * 2) {
                swiping = true
                return true
            }
        }
        return false
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (!swiping) return super.onTouchEvent(e)
        if (e.actionMasked == MotionEvent.ACTION_UP) {
            val dx = e.x - downX
            val dy = e.y - downY
            swiping = false
            val far = dp(40)
            if (abs(dx) > abs(dy) && abs(dx) > far) act.switchTabBy(if (dx < 0) 1 else -1)
            else if (abs(dy) > far / 2 && (if (onTop) dy > 0 else dy < 0)) act.openTabSwitcher()
        } else if (e.actionMasked == MotionEvent.ACTION_CANCEL) swiping = false
        return true
    }
}
