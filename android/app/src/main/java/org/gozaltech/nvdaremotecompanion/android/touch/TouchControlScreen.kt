package org.gozaltech.nvdaremotecompanion.android.touch

import android.graphics.Rect
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.mandatorySystemGestures
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.systemGestureExclusion
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.boundsInWindow
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/** Only shows what the touches do; the activity handles them for the whole area at once. */
@Composable
fun TouchControlScreen(state: TouchState, onAreaChanged: (Rect) -> Unit) {
    Surface(modifier = Modifier.fillMaxSize()) {
        Column(
            modifier =
                Modifier.windowInsetsPadding(
                        WindowInsets.safeDrawing.union(WindowInsets.mandatorySystemGestures)
                    )
                    .fillMaxSize()
                    .systemGestureExclusion()
                    .onGloballyPositioned { coordinates ->
                        val bounds = coordinates.boundsInWindow()
                        onAreaChanged(
                            Rect(
                                bounds.left.roundToInt(),
                                bounds.top.roundToInt(),
                                bounds.right.roundToInt(),
                                bounds.bottom.roundToInt(),
                            )
                        )
                    }
                    .clearAndSetSemantics {}
        ) {
            Box(
                modifier = Modifier.weight(1f - MODIFIER_BAND).fillMaxWidth(),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    text = stringResource(state.mode.label),
                    style = MaterialTheme.typography.headlineMedium,
                )
            }
            Row(modifier = Modifier.weight(MODIFIER_BAND).fillMaxWidth()) {
                TouchModifier.entries.forEach { ModifierKey(it, held = it in state.held) }
            }
        }
    }
}

@Composable
private fun RowScope.ModifierKey(
    modifier: TouchModifier,
    held: Boolean,
) {
    val colors = MaterialTheme.colorScheme
    Box(
        modifier =
            Modifier.weight(1f)
                .fillMaxHeight()
                .background(if (held) colors.primary else colors.surfaceVariant)
                .border(1.dp, colors.outline),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = stringResource(modifier.label),
            color = if (held) colors.onPrimary else colors.onSurfaceVariant,
            style = MaterialTheme.typography.labelLarge,
        )
    }
}
