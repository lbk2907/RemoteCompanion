package org.gozaltech.nvdaremotecompanion.android.touch

import kotlin.math.abs
import kotlin.math.hypot

private const val TAP_TIME_MS = 500L
private const val DOUBLE_TAP_TIME_MS = 400L

enum class TouchMove {
    Tap,
    DoubleTap,
    Left,
    Right,
    Up,
    Down,
}

data class TouchGesture(val move: TouchMove, val fingers: Int)

/**
 * Recognises taps and swipes made with one or more fingers. A gesture is complete when its last
 * finger is lifted. Distances are in pixels, times in milliseconds.
 */
class TouchGestureDetector(private val swipeDistance: Float) {

    private class Finger(private val startX: Float, private val startY: Float) {
        var dx = 0f
            private set

        var dy = 0f
            private set

        fun moveTo(x: Float, y: Float) {
            dx = x - startX
            dy = y - startY
        }
    }

    private val fingers = mutableMapOf<Int, Finger>()
    private val touching = mutableSetOf<Int>()
    private var startTime = 0L
    private var lastTapFingers = 0
    private var lastTapTime = 0L

    fun down(id: Int, x: Float, y: Float, time: Long) {
        if (touching.isEmpty()) {
            fingers.clear()
            startTime = time
        }
        touching += id
        fingers[id] = Finger(x, y)
    }

    fun move(id: Int, x: Float, y: Float) {
        fingers[id]?.moveTo(x, y)
    }

    fun up(id: Int, x: Float, y: Float, time: Long): TouchGesture? {
        move(id, x, y)
        if (!touching.remove(id) || touching.isNotEmpty()) return null
        val swipe = swipe()
        val move = swipe ?: tap(time)
        if (swipe != null || move == null) lastTapFingers = 0
        return move?.let { TouchGesture(it, fingers.size) }
    }

    fun cancel() {
        fingers.clear()
        touching.clear()
        lastTapFingers = 0
    }

    private fun swipe(): TouchMove? {
        val dx = fingers.values.map { it.dx }.average()
        val dy = fingers.values.map { it.dy }.average()
        return when {
            maxOf(abs(dx), abs(dy)) < swipeDistance -> null
            abs(dx) > abs(dy) -> if (dx > 0) TouchMove.Right else TouchMove.Left
            else -> if (dy > 0) TouchMove.Down else TouchMove.Up
        }
    }

    private fun tap(time: Long): TouchMove? {
        val moved = fingers.values.any { hypot(it.dx, it.dy) >= swipeDistance }
        if (moved || time - startTime > TAP_TIME_MS) return null

        val second = lastTapFingers == fingers.size && startTime - lastTapTime <= DOUBLE_TAP_TIME_MS
        lastTapFingers = if (second) 0 else fingers.size
        lastTapTime = time
        return if (second) TouchMove.DoubleTap else TouchMove.Tap
    }
}
