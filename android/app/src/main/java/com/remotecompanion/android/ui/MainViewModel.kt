package com.remotecompanion.android.ui

import android.net.Uri
import androidx.annotation.StringRes
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.remotecompanion.android.R
import com.remotecompanion.android.data.ConfigTransfer
import com.remotecompanion.android.remote.ClipboardResult
import com.remotecompanion.android.remote.ConnectResult
import com.remotecompanion.android.remote.RemoteRepository
import com.remotecompanion.android.remote.RemoteState
import com.remotecompanion.android.remote.moveProfile
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.launch

class MainViewModel(
    private val repository: RemoteRepository,
    private val configTransfer: ConfigTransfer,
) : ViewModel() {

    val state: StateFlow<RemoteState> = repository.state

    private val messageChannel = Channel<UiMessage>(Channel.BUFFERED)
    val messages: Flow<UiMessage> = messageChannel.receiveAsFlow()

    fun connect(index: Int) {
        viewModelScope.launch {
            when (repository.connect(index)) {
                ConnectResult.CONNECTED -> Unit
                ConnectResult.RETRYING -> notify(R.string.error_connect_retrying)
                ConnectResult.FAILED -> notify(R.string.error_connect_failed_generic)
            }
        }
    }

    fun disconnect(index: Int) {
        viewModelScope.launch { repository.disconnect(index) }
    }

    fun setActiveProfile(index: Int) = repository.setActiveProfile(index)

    fun toggleForwarding() = repository.toggleForwarding()

    fun reportNotConnected() = notify(R.string.clipboard_not_connected)

    fun deleteProfile(index: Int) {
        viewModelScope.launch {
            repository.deleteProfile(index)
            notify(R.string.profile_deleted)
        }
    }

    /** Moves a profile this many places down the list, or up, and says where it is then. */
    fun moveProfile(index: Int, step: Int) {
        viewModelScope.launch {
            repository.moveProfile(index, step)
            val profiles = state.value.profiles
            val place = profiles.indexOfFirst { it.index == index }
            if (place >= 0) {
                notify(R.string.profile_moved, profiles[place].name, place + 1, profiles.size)
            }
        }
    }

    fun sendClipboard(profileIndex: Int? = null) {
        when (repository.sendClipboard(profileIndex ?: repository.activeIndex)) {
            ClipboardResult.SENT -> notify(R.string.clipboard_sent)
            ClipboardResult.EMPTY -> notify(R.string.clipboard_empty)
            ClipboardResult.NOT_CONNECTED -> notify(R.string.clipboard_not_connected)
        }
    }

    fun exportConfig(uri: Uri) {
        viewModelScope.launch {
            configTransfer
                .export(uri)
                .onSuccess { notify(R.string.export_success) }
                .onFailure { notify(R.string.export_failed) }
        }
    }

    fun importConfig(uri: Uri) {
        viewModelScope.launch {
            configTransfer
                .import(uri)
                .onSuccess { added ->
                    repository.refreshState()
                    notify(
                        if (added > 0) R.string.import_success else R.string.import_no_new_profiles
                    )
                }
                .onFailure { notify(R.string.import_failed) }
        }
    }

    private fun notify(@StringRes textRes: Int, vararg args: Any) {
        messageChannel.trySend(UiMessage(textRes, args.toList()))
    }
}
