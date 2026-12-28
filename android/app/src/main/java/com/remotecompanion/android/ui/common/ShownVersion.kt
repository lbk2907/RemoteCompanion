package com.remotecompanion.android.ui.common

import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import com.remotecompanion.android.R

/** 26.12.28-1 as "26.12.28, build 1", because speech reads the dash as "minus". */
@Composable
fun shownVersion(version: String): String {
    val build = version.substringAfter('-', "")
    if (build.isEmpty()) return version
    return stringResource(R.string.version_and_build, version.substringBefore('-'), build)
}
