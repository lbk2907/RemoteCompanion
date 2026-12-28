package org.gozaltech.nvdaremotecompanion.android

import android.content.Context
import android.view.KeyEvent
import androidx.activity.ComponentActivity
import org.gozaltech.nvdaremotecompanion.android.data.AppLocales
import org.gozaltech.nvdaremotecompanion.android.input.KeyEventRouter
import org.gozaltech.nvdaremotecompanion.android.service.AccessibilityServiceStatus
import org.koin.android.ext.android.inject

/** A screen that sends on the keys of a keyboard itself while the accessibility service is off. */
abstract class KeyForwardingActivity : ComponentActivity() {

    private val router: KeyEventRouter by inject()
    private val accessibilityStatus: AccessibilityServiceStatus by inject()

    private var accessibilityCapturesKeys = false

    override fun attachBaseContext(newBase: Context) {
        super.attachBaseContext(AppLocales.wrap(newBase))
    }

    override fun onResume() {
        super.onResume()
        accessibilityCapturesKeys = accessibilityStatus.isEnabled()
    }

    override fun onPause() {
        router.cancelRepeat()
        super.onPause()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean =
        forwardKey(event) || super.onKeyDown(keyCode, event)

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean =
        forwardKey(event) || super.onKeyUp(keyCode, event)

    private fun forwardKey(event: KeyEvent): Boolean =
        !accessibilityCapturesKeys && router.handle(event)
}
