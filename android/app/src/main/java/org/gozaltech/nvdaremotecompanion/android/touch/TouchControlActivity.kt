package org.gozaltech.nvdaremotecompanion.android.touch

import android.graphics.Rect
import android.os.Bundle
import android.view.MotionEvent
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import org.gozaltech.nvdaremotecompanion.android.KeyForwardingActivity
import org.gozaltech.nvdaremotecompanion.android.R
import org.gozaltech.nvdaremotecompanion.android.data.AppSettings
import org.gozaltech.nvdaremotecompanion.android.data.SettingsRepository
import org.gozaltech.nvdaremotecompanion.android.input.KeyForwarder
import org.gozaltech.nvdaremotecompanion.android.input.WinKey
import org.gozaltech.nvdaremotecompanion.android.remote.NvdaRemoteRepository
import org.gozaltech.nvdaremotecompanion.android.remote.startForwarding
import org.gozaltech.nvdaremotecompanion.android.speech.SpeechBridge
import org.gozaltech.nvdaremotecompanion.android.ui.theme.NvdaRemoteTheme
import org.koin.android.ext.android.inject

private const val SWIPE_DISTANCE_DP = 32

/** The screen that is one large touch pad for the remote computer. */
class TouchControlActivity : KeyForwardingActivity(), TouchControl.Listener {

    private val repository: NvdaRemoteRepository by inject()
    private val settingsRepository: SettingsRepository by inject()
    private val forwarder: KeyForwarder by inject()
    private val speech: SpeechBridge by inject()
    private val passthrough: TouchPassthrough by inject()

    private val control by lazy {
        TouchControl(SWIPE_DISTANCE_DP * resources.displayMetrics.density, this)
    }

    private var area = Rect()
    private var startedSending = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        setContent {
            val settings by
                settingsRepository.settings.collectAsStateWithLifecycle(
                    initialValue = AppSettings()
                )
            val state by control.state.collectAsStateWithLifecycle()
            NvdaRemoteTheme(themeMode = settings.themeMode) {
                TouchControlScreen(state = state, onAreaChanged = ::onAreaChanged)
            }
        }
        lifecycleScope.launch { sendKeysWhileOpen() }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            keepBackGestureOut()
            passTouchesThrough()
        } else {
            stopTouches()
        }
    }

    override fun onPause() {
        stopTouches()
        super.onPause()
    }

    override fun onDestroy() {
        if (isFinishing && startedSending && repository.isSendingKeys) repository.toggleForwarding()
        super.onDestroy()
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        val index = event.actionIndex
        val id = event.getPointerId(index)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN,
            MotionEvent.ACTION_POINTER_DOWN ->
                control.down(id, event.getX(index), event.getY(index), event.eventTime)
            MotionEvent.ACTION_MOVE ->
                for (i in 0 until event.pointerCount) {
                    control.move(event.getPointerId(i), event.getX(i), event.getY(i))
                }
            MotionEvent.ACTION_UP,
            MotionEvent.ACTION_POINTER_UP ->
                control.up(id, event.getX(index), event.getY(index), event.eventTime)
            MotionEvent.ACTION_CANCEL -> control.cancel()
        }
        return true
    }

    override fun onKey(key: WinKey, pressed: Boolean) {
        if (forwarder.isForwarding) {
            forwarder.send(key, pressed, profileIndex = forwarder.activeProfileIndex)
        }
    }

    override fun onModeChanged(mode: TouchMode) = say(getString(mode.label))

    override fun onModifierTouched(modifier: TouchModifier, held: Boolean) {
        val name = getString(modifier.label)
        say(if (held) getString(R.string.touch_modifier_held, name) else name)
    }

    override fun onModifierChanged(modifier: TouchModifier, held: Boolean) {
        val text = if (held) R.string.touch_modifier_held else R.string.touch_modifier_released
        say(getString(text, getString(modifier.label)))
    }

    override fun onLeave() = finish()

    private fun say(text: String) = speech.speak(text, interrupt = true)

    /** Leaves as soon as the keys are no longer sent, for one when the connection is lost. */
    private suspend fun sendKeysWhileOpen() {
        startedSending = repository.startForwarding()
        if (repository.isSendingKeys) {
            val mode = getString(control.state.value.mode.label)
            speech.speak(getString(R.string.touch_started, mode), interrupt = false)
            repository.state.first { !it.sendingKeys }
        }
        finish()
    }

    private fun onAreaChanged(area: Rect) {
        this.area = area
        control.setArea(
            left = area.left.toFloat(),
            top = area.top.toFloat(),
            width = area.width().toFloat(),
            height = area.height().toFloat(),
        )
        if (hasWindowFocus()) passTouchesThrough()
    }

    private fun passTouchesThrough() {
        val window = IntArray(2).also(this.window.decorView::getLocationOnScreen)
        val onScreen = Rect(area).apply { offset(window[0], window[1]) }
        passthrough.set(display?.displayId ?: return, onScreen)
    }

    private fun stopTouches() {
        passthrough.clear()
        control.reset()
    }

    /**
     * With gesture navigation, a swipe that starts near the left or right edge means Back. The
     * system only leaves the whole edges to an app that hides the navigation bar.
     */
    private fun keepBackGestureOut() {
        val gestures =
            window.decorView.rootWindowInsets?.getInsets(WindowInsets.Type.systemGestures())
        if (gestures == null || gestures.left == 0 && gestures.right == 0) return
        window.insetsController?.apply {
            systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            hide(WindowInsets.Type.navigationBars())
        }
    }
}
