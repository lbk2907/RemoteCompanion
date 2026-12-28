package com.remotecompanion.android.ui

import androidx.annotation.StringRes
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.remember
import androidx.compose.ui.res.stringResource
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.flow.Flow

private val messageIds = AtomicLong()

data class UiMessage(
    @param:StringRes val textRes: Int,
    val args: List<Any> = emptyList(),
    val id: Long = messageIds.incrementAndGet(),
)

@Composable
fun UiMessageHost(messages: Flow<UiMessage>, snackbarHostState: SnackbarHostState) {
    val queue = remember { mutableStateListOf<UiMessage>() }

    LaunchedEffect(messages) {
        messages.collect { message ->
            // Takes the place of an older one of its kind: only the last of several moves counts.
            queue.removeAll { it.textRes == message.textRes }
            queue.add(message)
        }
    }

    queue.firstOrNull()?.let { message ->
        @Suppress("SpreadOperator")
        val text = stringResource(message.textRes, *message.args.toTypedArray())
        LaunchedEffect(message.id) {
            snackbarHostState.showSnackbar(text)
            queue.remove(message)
        }
    }
}
