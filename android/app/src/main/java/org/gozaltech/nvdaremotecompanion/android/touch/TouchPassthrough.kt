package org.gozaltech.nvdaremotecompanion.android.touch

import android.accessibilityservice.AccessibilityService
import android.graphics.Rect
import android.graphics.Region
import android.view.Display

/** The part of the screen whose touches a screen reader leaves to this app. */
class TouchPassthrough {

    private var service: AccessibilityService? = null
    private var displayId = Display.DEFAULT_DISPLAY
    private var area = Rect()

    /** Also clears what is left of an earlier run of the app that ended without doing so. */
    fun attach(service: AccessibilityService) {
        this.service = service
        apply()
    }

    fun detach() {
        service = null
    }

    fun set(displayId: Int, area: Rect) {
        this.displayId = displayId
        this.area = area
        apply()
    }

    fun clear() {
        if (area.isEmpty) return
        area = Rect()
        apply()
    }

    private fun apply() {
        service?.setTouchExplorationPassthroughRegion(displayId, Region(area))
    }
}
