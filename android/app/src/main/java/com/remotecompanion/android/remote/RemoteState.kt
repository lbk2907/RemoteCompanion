package com.remotecompanion.android.remote

/** The index is what the native code knows the profile by, not its place in the list. */
data class RemoteProfile(
    val index: Int,
    val name: String,
    val connected: Boolean,
    val retrying: Boolean,
)

/** What came of an attempt to connect. AndroidBridge.cpp has the same order. */
enum class ConnectResult {
    FAILED,
    CONNECTED,
    RETRYING,
}

enum class ClipboardResult {
    SENT,
    EMPTY,
    NOT_CONNECTED,
}

/** The profiles are in the order of the list. */
data class RemoteState(
    val profiles: List<RemoteProfile> = emptyList(),
    val activeIndex: Int = -1,
    val sendingKeys: Boolean = false,
) {
    val activeProfile: RemoteProfile?
        get() = profiles.firstOrNull { it.index == activeIndex }

    val connectedCount: Int
        get() = profiles.count { it.connected }
}
