package com.remotecompanion.android.remote

import android.content.Context
import com.remotecompanion.android.NativeBridge
import com.remotecompanion.android.NativeEvents
import com.remotecompanion.android.R
import com.remotecompanion.android.audio.SoundBridge
import com.remotecompanion.android.data.ClipboardRelay
import com.remotecompanion.android.data.Profile
import com.remotecompanion.android.speech.SpeechBridge
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json

class RemoteRepository(
    private val context: Context,
    private val speech: SpeechBridge,
    private val sound: SoundBridge,
    private val clipboard: ClipboardRelay,
) : NativeEvents {

    private val json = Json { ignoreUnknownKeys = true }
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mainScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    private val desired = MutableStateFlow<Set<Int>>(emptySet())

    val state: StateFlow<RemoteState>
        field = MutableStateFlow(RemoteState())

    private var started = false

    val activeIndex: Int
        get() = NativeBridge.nativeGetActiveProfile()

    val isSendingKeys: Boolean
        get() = NativeBridge.nativeIsSendingKeys()

    @Synchronized
    fun start() {
        if (started) return
        NativeBridge.events = this
        NativeBridge.nativeInit(speech, sound, context.filesDir.absolutePath)
        started = true
        refresh()
    }

    @Synchronized
    fun shutdown() {
        if (!started) return
        desired.value = emptySet()
        NativeBridge.nativeShutdown()
        NativeBridge.events = null
        state.value = RemoteState()
        started = false
    }

    /** A profile that connects by itself is tried again when this fails, until it succeeds. */
    suspend fun connect(index: Int): ConnectResult =
        withContext(Dispatchers.IO) {
            attempt(index, keepTrying = NativeBridge.nativeGetAutoConnect(index))
        }

    private fun attempt(index: Int, keepTrying: Boolean): ConnectResult {
        desired.update { it + index }
        val result = ConnectResult.entries[NativeBridge.nativeConnect(index, keepTrying)]
        if (result == ConnectResult.FAILED) desired.update { it - index }
        refresh()
        return result
    }

    suspend fun disconnect(index: Int) =
        withContext(Dispatchers.IO) {
            desired.update { it - index }
            NativeBridge.nativeDisconnect(index)
            refresh()
        }

    fun setActiveProfile(index: Int) {
        scope.launch {
            NativeBridge.nativeSetActiveProfile(index)
            refresh()
        }
    }

    fun toggleForwarding() {
        scope.launch {
            NativeBridge.nativeToggleForwarding()
            refresh()
        }
    }

    fun autoConnectAll() {
        scope.launch {
            for (index in NativeBridge.nativeGetProfileOrder()) {
                if (NativeBridge.nativeGetAutoConnect(index)) connect(index)
            }
        }
    }

    fun reconnectDesired() {
        scope.launch {
            desired.value.forEach { index ->
                if (!NativeBridge.nativeIsConnected(index)) attempt(index, keepTrying = true)
            }
        }
    }

    fun suspendConnections() {
        scope.launch {
            desired.value.forEach { index ->
                if (NativeBridge.nativeIsConnected(index)) NativeBridge.nativeDisconnect(index)
            }
            refresh()
        }
    }

    suspend fun profile(index: Int): Profile =
        withContext(Dispatchers.IO) {
            json.decodeFromString(NativeBridge.nativeGetProfileJson(index))
        }

    suspend fun saveProfile(index: Int, profile: Profile) =
        withContext(Dispatchers.IO) {
            NativeBridge.nativeSaveProfile(
                index,
                profile.name,
                profile.host,
                profile.port,
                profile.key,
                profile.speech,
                profile.sounds,
                profile.mute,
                profile.autoConnect,
            )
            refresh()
            // The attempts under way still use the old server and key.
            if (NativeBridge.nativeIsRetrying(index)) {
                scope.launch { attempt(index, keepTrying = true) }
            }
        }

    suspend fun deleteProfile(index: Int) =
        withContext(Dispatchers.IO) {
            NativeBridge.nativeDeleteProfile(index)
            desired.update { set ->
                set.filterNot { it == index }.map { if (it > index) it - 1 else it }.toSet()
            }
            refresh()
        }

    fun sendClipboard(index: Int): ClipboardResult {
        val text = clipboard.read() ?: return ClipboardResult.EMPTY
        return if (NativeBridge.nativeSendClipboardText(text, index)) {
            ClipboardResult.SENT
        } else {
            ClipboardResult.NOT_CONNECTED
        }
    }

    fun refreshState() = refresh()

    private fun refresh() {
        val fallbackName = context.getString(R.string.app_name)
        val profiles =
            NativeBridge.nativeGetProfileOrder().map { index ->
                RemoteProfile(
                    index = index,
                    name = NativeBridge.nativeGetProfileName(index).ifBlank { fallbackName },
                    connected = NativeBridge.nativeIsConnected(index),
                    retrying = NativeBridge.nativeIsRetrying(index),
                )
            }
        state.value =
            RemoteState(
                profiles = profiles,
                activeIndex = NativeBridge.nativeGetActiveProfile(),
                sendingKeys = NativeBridge.nativeIsSendingKeys(),
            )
    }

    override fun onConnectionStateChanged(profileIndex: Int, connected: Boolean) = refresh()

    override fun onForwardingStateChanged(forwarding: Boolean) = refresh()

    override fun onClipboardShortcutTriggered() {
        mainScope.launch {
            val active = activeIndex
            if (active >= 0) sendClipboard(active)
        }
    }

    override fun onClipboardTextReceived(text: String) {
        mainScope.launch { clipboard.write(text) }
    }
}

/** Moves a profile this many places down the list, or up when it is negative. */
suspend fun RemoteRepository.moveProfile(index: Int, step: Int) =
    withContext(Dispatchers.IO) {
        NativeBridge.nativeMoveProfile(index, step)
        refreshState()
    }

/** Turns the sending of keys on; false when it already was, or nothing is connected. */
suspend fun RemoteRepository.startForwarding(): Boolean =
    withContext(Dispatchers.IO) {
        if (isSendingKeys) return@withContext false
        NativeBridge.nativeToggleForwarding()
        refreshState()
        isSendingKeys
    }
