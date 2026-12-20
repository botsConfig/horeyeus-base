// Prowseir for Android — every duration, curve and spring in one place. Only translation, alpha and scale
// are animated, on a hardware layer that is released when the animation ends. by roman a. s. arco
package com.prowseir.browser.ui

import android.content.Context
import android.provider.Settings
import android.view.MotionEvent
import android.view.View
import android.view.animation.Interpolator
import android.view.animation.PathInterpolator
import androidx.dynamicanimation.animation.DynamicAnimation
import androidx.dynamicanimation.animation.SpringAnimation
import androidx.dynamicanimation.animation.SpringForce

object Motion {
    /** True when the system animation scale is 0 or the in-app switch is on: springs snap, durations are 0. */
    @Volatile var reduced = false

    val emphasized: Interpolator = PathInterpolator(0.05f, 0.7f, 0.1f, 1f)
    val standard: Interpolator = PathInterpolator(0.4f, 0f, 0.2f, 1f)
    val accelerate: Interpolator = PathInterpolator(0.4f, 0f, 1f, 1f)

    const val PRESS_DOWN = 80L
    const val PRESS_UP = 120L
    const val FADE = 160L
    const val PAGE = 180L
    const val TAB = 220L
    const val SWITCHER = 260L
    const val THEME = 240L
    const val REDUCED_FADE = 100L

    fun refresh(ctx: Context, userReduced: Boolean) {
        val scale = try {
            Settings.Global.getFloat(ctx.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f)
        } catch (e: Exception) { 1f }
        reduced = userReduced || scale == 0f
    }

    fun d(ms: Long): Long = if (reduced) 0L else ms

    /** Spring a view property to `to`; snaps when motion is reduced. Returns the animation (null when snapped). */
    fun spring(v: View, prop: DynamicAnimation.ViewProperty, to: Float, stiffness: Float, damping: Float,
               velocity: Float = 0f, end: (() -> Unit)? = null): SpringAnimation? {
        if (reduced || !v.isAttachedToWindow) {
            prop.setValue(v, to)
            end?.invoke()
            return null
        }
        v.setLayerType(View.LAYER_TYPE_HARDWARE, null)
        val a = SpringAnimation(v, prop, to)
        a.spring.stiffness = stiffness
        a.spring.dampingRatio = damping
        if (velocity != 0f) a.setStartVelocity(velocity)
        a.addEndListener { _, _, _, _ ->
            v.setLayerType(View.LAYER_TYPE_NONE, null)
            end?.invoke()
        }
        a.start()
        return a
    }

    fun fadeIn(v: View, ms: Long = FADE, rise: Float = 0f, delay: Long = 0, end: (() -> Unit)? = null) {
        v.animate().cancel()
        v.visibility = View.VISIBLE
        if (reduced) { v.alpha = 1f; v.translationY = 0f; end?.invoke(); return }
        v.alpha = 0f
        v.translationY = rise
        v.animate().alpha(1f).translationY(0f).setDuration(ms).setStartDelay(delay).setInterpolator(emphasized)
            .withLayer().withEndAction { end?.invoke() }.start()
    }

    fun fadeOut(v: View, ms: Long = FADE, gone: Boolean = true, end: (() -> Unit)? = null) {
        v.animate().cancel()
        val done = Runnable {
            if (gone) v.visibility = View.GONE
            v.alpha = 1f
            end?.invoke()
        }
        if (reduced || v.visibility != View.VISIBLE) { done.run(); return }
        v.animate().alpha(0f).setDuration(ms).setStartDelay(0).setInterpolator(accelerate).withLayer().withEndAction(done).start()
    }

    /** Press feedback: scale to 0.96 while the finger is down. Does not consume the touch. */
    fun press(v: View, scale: Float = 0.96f) {
        v.setOnTouchListener { view, e ->
            if (!reduced) when (e.actionMasked) {
                MotionEvent.ACTION_DOWN ->
                    view.animate().scaleX(scale).scaleY(scale).setDuration(PRESS_DOWN).setStartDelay(0).setInterpolator(standard).start()
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL ->
                    view.animate().scaleX(1f).scaleY(1f).setDuration(PRESS_UP).setStartDelay(0).setInterpolator(standard).start()
            }
            false
        }
    }
}
