// Prowseir for Android — find in page: takes the toolbar's place while it is open. by roman a. s. arco
package com.prowseir.browser.ui

import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import com.prowseir.browser.MainActivity

class FindBar(private val act: MainActivity, private val p: Palette, onTop: Boolean) : FrameLayout(act) {
    val field: EditText = Ui.input(act, p, "Find in page")
    private val counter: TextView = Ui.text(act, "", 13f, p.muted, Ui.regular, 1)

    init {
        setBackgroundColor(p.bar)
        isClickable = true
        field.imeOptions = EditorInfo.IME_ACTION_SEARCH or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        field.minHeight = dp(44)
        field.background = Ui.rect(p.card, context.dpf(22f))
        field.onFocusChangeListener = null
        field.setPadding(dp(16), 0, dp(16), 0)
        val row = LinearLayout(act).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(8), 0, dp(4), 0)
        }
        row.addView(field, lin(0, dp(44), 1f))
        row.addView(counter, lin(WRAP, WRAP, l = dp(10), r = dp(2)))
        row.addView(Ui.iconButton(act, "chevron-up", p.fg, p, "Previous match") { act.findNext(false) }, lin(dp(44), dp(44)))
        row.addView(Ui.iconButton(act, "chevron-down", p.fg, p, "Next match") { act.findNext(true) }, lin(dp(44), dp(44)))
        row.addView(Ui.iconButton(act, "x", p.fg, p, "Close find") { act.closeFind() }, lin(dp(44), dp(44)))
        addView(row, frame(MATCH, MATCH))
        addView(View(act).apply { setBackgroundColor(p.border) }, frame(MATCH, dp(1), if (onTop) Gravity.BOTTOM else Gravity.TOP))
        field.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun afterTextChanged(s: Editable?) = act.findText(s?.toString() ?: "")
        })
        field.setOnEditorActionListener { _, _, _ -> act.findNext(true); true }
    }

    fun setCount(active: Int, total: Int) {
        counter.text = if (field.text.isEmpty()) "" else if (total == 0) "0/0" else "${active + 1}/$total"
    }
}
