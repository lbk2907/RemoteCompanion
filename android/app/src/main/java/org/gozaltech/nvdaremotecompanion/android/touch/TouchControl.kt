package org.gozaltech.nvdaremotecompanion.android.touch

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import org.gozaltech.nvdaremotecompanion.android.input.WinKey

/** The part of the height, from the bottom, that the modifier keys take. */
const val MODIFIER_BAND = 0.2f

private val SwitchMode = TouchGesture(TouchMove.Tap, 3)
private val Leave = TouchGesture(TouchMove.DoubleTap, 4)

data class TouchState(
    val mode: TouchMode = TouchMode.Text,
    val held: Set<TouchModifier> = emptySet(),
)

/** Turns touches into key presses for the remote computer. */
class TouchControl(swipeDistance: Float, private val listener: Listener) {

    interface Listener {
        fun onKey(key: WinKey, pressed: Boolean)

        fun onModeChanged(mode: TouchMode)

        /** A finger came to a modifier key; it is not pressed by that. */
        fun onModifierTouched(modifier: TouchModifier, held: Boolean)

        fun onModifierChanged(modifier: TouchModifier, held: Boolean)

        fun onLeave()
    }

    val state: StateFlow<TouchState>
        field = MutableStateFlow(TouchState())

    private val detector = TouchGestureDetector(swipeDistance)
    private var left = 0f
    private var top = 0f
    private var width = 0f
    private var height = 0f

    private var fingers = 0
    private var onModifiers = false
    private var touched: TouchModifier? = null

    fun setArea(left: Float, top: Float, width: Float, height: Float) {
        this.left = left
        this.top = top
        this.width = width
        this.height = height
    }

    fun down(id: Int, x: Float, y: Float, time: Long) {
        detector.down(id, x, y, time)
        fingers++
        if (fingers == 1) {
            touched = null
            onModifiers = modifierAt(x, y) != null
            touch(x, y)
        } else {
            onModifiers = false
        }
    }

    fun move(id: Int, x: Float, y: Float) {
        detector.move(id, x, y)
        touch(x, y)
    }

    fun up(id: Int, x: Float, y: Float, time: Long) {
        if (fingers > 0) fingers--
        val gesture = detector.up(id, x, y, time) ?: return
        if (!onModifiers) {
            perform(gesture)
        } else if (gesture.move == TouchMove.DoubleTap) {
            modifierAt(x, y)?.let(::toggle)
        }
    }

    fun cancel() {
        detector.cancel()
        fingers = 0
        onModifiers = false
    }

    /** Forgets the touches so far and lets go of the keys that are held. */
    fun reset() {
        cancel()
        state.value.held.forEach { listener.onKey(it.key, false) }
        state.update { it.copy(held = emptySet()) }
    }

    private fun touch(x: Float, y: Float) {
        if (!onModifiers) return
        val modifier = modifierAt(x, y)
        if (modifier != null && modifier != touched) {
            listener.onModifierTouched(modifier, modifier in state.value.held)
        }
        touched = modifier
    }

    private fun modifierAt(x: Float, y: Float): TouchModifier? {
        if (width <= 0 || y < top + height * (1 - MODIFIER_BAND)) return null
        val count = TouchModifier.entries.size
        val index = ((x - left) / width * count).toInt().coerceIn(0, count - 1)
        return TouchModifier.entries[index]
    }

    private fun toggle(modifier: TouchModifier) {
        val hold = modifier !in state.value.held
        listener.onKey(modifier.key, hold)
        state.update { it.copy(held = if (hold) it.held + modifier else it.held - modifier) }
        listener.onModifierChanged(modifier, hold)
    }

    private fun perform(gesture: TouchGesture) {
        when (gesture) {
            SwitchMode -> {
                state.update { it.copy(mode = it.mode.next) }
                listener.onModeChanged(state.value.mode)
            }
            Leave -> listener.onLeave()
            else -> press(TouchKeys.of(gesture, state.value.mode))
        }
    }

    private fun press(keys: List<WinKey>) {
        val held = state.value.held.map { it.key }
        val needed = keys - held.toSet()
        needed.forEach { listener.onKey(it, true) }
        needed.reversed().forEach { listener.onKey(it, false) }
    }
}
