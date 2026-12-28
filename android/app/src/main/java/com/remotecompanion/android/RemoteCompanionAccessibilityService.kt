package com.remotecompanion.android

import android.accessibilityservice.AccessibilityService
import android.content.Intent
import android.view.KeyEvent
import android.view.accessibility.AccessibilityEvent
import com.remotecompanion.android.data.SettingsRepository
import com.remotecompanion.android.input.KeyEventRouter
import com.remotecompanion.android.service.ConnectionService
import com.remotecompanion.android.touch.TouchPassthrough
import org.koin.android.ext.android.inject

class RemoteCompanionAccessibilityService : AccessibilityService() {

    private val router: KeyEventRouter by inject()
    private val settingsRepository: SettingsRepository by inject()
    private val passthrough: TouchPassthrough by inject()

    override fun onServiceConnected() {
        super.onServiceConnected()
        passthrough.attach(this)
        if (!settingsRepository.hasExitedBlocking()) {
            startService(ConnectionService.startedFromBackground(this))
        }
    }

    override fun onAccessibilityEvent(event: AccessibilityEvent) = Unit

    override fun onInterrupt() = router.cancelRepeat()

    override fun onUnbind(intent: Intent?): Boolean {
        passthrough.detach()
        router.cancelRepeat()
        return super.onUnbind(intent)
    }

    override fun onKeyEvent(event: KeyEvent): Boolean = router.handle(event)
}
