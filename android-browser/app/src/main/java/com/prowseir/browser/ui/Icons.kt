// Prowseir for Android — outline icons drawn from path data in the colour they are given (no bitmap, no
// vector inflation). by roman a. s. arco
package com.prowseir.browser.ui

import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.drawable.Drawable
import androidx.core.graphics.PathParser

class IconDrawable(name: String, private var color: Int, private val filled: Boolean = false) : Drawable() {
    private val path: Path? = pathFor(name)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = if (filled) Paint.Style.FILL_AND_STROKE else Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        strokeWidth = 1.75f
    }

    fun setColor(c: Int) {
        if (c != color) { color = c; invalidateSelf() }
    }

    override fun draw(canvas: Canvas) {
        val p = path ?: return
        val b = bounds
        val s = minOf(b.width(), b.height()) / 24f
        if (s <= 0f) return
        paint.color = color
        val save = canvas.save()
        canvas.translate(b.left + (b.width() - 24f * s) / 2f, b.top + (b.height() - 24f * s) / 2f)
        canvas.scale(s, s)
        canvas.drawPath(p, paint)
        canvas.restoreToCount(save)
    }

    override fun setAlpha(alpha: Int) { paint.alpha = alpha }
    override fun setColorFilter(cf: ColorFilter?) { paint.colorFilter = cf }
    @Deprecated("Deprecated in Java")
    override fun getOpacity(): Int = PixelFormat.TRANSLUCENT

    companion object {
        private val cache = HashMap<String, Path?>()

        private fun pathFor(name: String): Path? = synchronized(cache) {
            cache.getOrPut(name) {
                val d = IconData.paths[name] ?: return@getOrPut null
                try { PathParser.createPathFromPathData(d) } catch (e: RuntimeException) { null }
            }
        }
    }
}
