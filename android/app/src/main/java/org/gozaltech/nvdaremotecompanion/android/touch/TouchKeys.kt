package org.gozaltech.nvdaremotecompanion.android.touch

import android.view.KeyEvent
import androidx.annotation.StringRes
import org.gozaltech.nvdaremotecompanion.android.R
import org.gozaltech.nvdaremotecompanion.android.input.KeyMapper
import org.gozaltech.nvdaremotecompanion.android.input.WinKey

/** What the swipes and double taps of one finger do. */
enum class TouchMode(@param:StringRes val label: Int) {
    Text(R.string.touch_mode_text),
    Object(R.string.touch_mode_object);

    val next: TouchMode
        get() = if (this == Text) Object else Text
}

/** The keys that can be held, in their order along the bottom of the screen. */
enum class TouchModifier(@param:StringRes val label: Int, keyCode: Int) {
    Control(R.string.touch_modifier_control, KeyEvent.KEYCODE_CTRL_LEFT),
    Shift(R.string.touch_modifier_shift, KeyEvent.KEYCODE_SHIFT_LEFT),
    Alt(R.string.touch_modifier_alt, KeyEvent.KEYCODE_ALT_LEFT),
    Windows(R.string.touch_modifier_windows, KeyEvent.KEYCODE_META_LEFT),
    Nvda(R.string.touch_modifier_nvda, KeyEvent.KEYCODE_INSERT);

    val key: WinKey = winKey(keyCode)
}

internal object TouchKeys {

    private val nvda = TouchModifier.Nvda.key

    private val common =
        mapOf(
            TouchGesture(TouchMove.Right, 2) to listOf(winKey(KeyEvent.KEYCODE_TAB)),
            TouchGesture(TouchMove.Left, 2) to
                listOf(TouchModifier.Shift.key, winKey(KeyEvent.KEYCODE_TAB)),
            TouchGesture(TouchMove.DoubleTap, 2) to listOf(winKey(KeyEvent.KEYCODE_ESCAPE)),
        )

    private val text =
        mapOf(
            TouchGesture(TouchMove.Left, 1) to listOf(winKey(KeyEvent.KEYCODE_DPAD_LEFT)),
            TouchGesture(TouchMove.Right, 1) to listOf(winKey(KeyEvent.KEYCODE_DPAD_RIGHT)),
            TouchGesture(TouchMove.Up, 1) to listOf(winKey(KeyEvent.KEYCODE_DPAD_UP)),
            TouchGesture(TouchMove.Down, 1) to listOf(winKey(KeyEvent.KEYCODE_DPAD_DOWN)),
            TouchGesture(TouchMove.DoubleTap, 1) to listOf(winKey(KeyEvent.KEYCODE_ENTER)),
        )

    // NVDA's own commands: previous, next, containing and first contained object, and activate.
    private val objects =
        mapOf(
            TouchGesture(TouchMove.Left, 1) to listOf(nvda, winKey(KeyEvent.KEYCODE_NUMPAD_4)),
            TouchGesture(TouchMove.Right, 1) to listOf(nvda, winKey(KeyEvent.KEYCODE_NUMPAD_6)),
            TouchGesture(TouchMove.Up, 1) to listOf(nvda, winKey(KeyEvent.KEYCODE_NUMPAD_8)),
            TouchGesture(TouchMove.Down, 1) to listOf(nvda, winKey(KeyEvent.KEYCODE_NUMPAD_2)),
            TouchGesture(TouchMove.DoubleTap, 1) to
                listOf(nvda, winKey(KeyEvent.KEYCODE_NUMPAD_ENTER)),
        )

    /** The keys to press together, in the order they go down. */
    fun of(gesture: TouchGesture, mode: TouchMode): List<WinKey> =
        common[gesture]
            ?: when (mode) {
                TouchMode.Text -> text[gesture]
                TouchMode.Object -> objects[gesture]
            }
            ?: emptyList()
}

private fun winKey(keyCode: Int): WinKey = checkNotNull(KeyMapper.map(keyCode, numLockOn = false))
