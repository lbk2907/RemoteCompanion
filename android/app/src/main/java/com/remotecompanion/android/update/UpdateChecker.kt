package com.remotecompanion.android.update

import java.net.HttpURLConnection
import java.net.URL
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

private const val API_URL = "https://api.github.com/repos/lbk2907/RemoteCompanion/releases/latest"
private const val TIMEOUT_MS = 10_000
private const val HTTP_OK = 200
private const val HTTP_NOT_FOUND = 404

data class UpdateInfo(
    val version: String,
    val downloadUrl: String,
    val releaseNotes: String,
)

@Serializable
private data class Release(
    @SerialName("tag_name") val tagName: String,
    val body: String = "",
    val assets: List<ReleaseAsset> = emptyList(),
)

@Serializable
private data class ReleaseAsset(
    val name: String,
    @SerialName("browser_download_url") val downloadUrl: String,
)

object UpdateChecker {

    private val json = Json { ignoreUnknownKeys = true }

    suspend fun check(currentVersion: String): Result<UpdateInfo?> =
        withContext(Dispatchers.IO) {
            runCatching {
                val answer = fetchLatestRelease() ?: return@runCatching null
                val release = json.decodeFromString<Release>(answer)
                val latest = release.tagName.removePrefix("v")
                if (!isNewer(latest, currentVersion)) return@runCatching null
                val apk =
                    release.assets.firstOrNull { it.name.endsWith(".apk") }
                        ?: return@runCatching null
                UpdateInfo(latest, apk.downloadUrl, release.body)
            }
        }

    fun isNewer(candidate: String, current: String): Boolean {
        val candidateParts = parseVersion(candidate)
        val currentParts = parseVersion(current)
        repeat(maxOf(candidateParts.size, currentParts.size)) { index ->
            val left = candidateParts.getOrElse(index) { 0 }
            val right = currentParts.getOrElse(index) { 0 }
            if (left != right) return left > right
        }
        return false
    }

    /** The numbers in it, whatever is between them: 26.12.28-1 is 26, 12, 28 and 1. */
    private fun parseVersion(version: String): List<Int> =
        Regex("\\d+").findAll(version).map { it.value.toIntOrNull() ?: 0 }.toList()

    /** Null when there is no release yet. */
    private fun fetchLatestRelease(): String? {
        val connection =
            (URL(API_URL).openConnection() as HttpURLConnection).apply {
                connectTimeout = TIMEOUT_MS
                readTimeout = TIMEOUT_MS
                setRequestProperty("Accept", "application/vnd.github+json")
            }
        try {
            if (connection.responseCode == HTTP_NOT_FOUND) return null
            check(connection.responseCode == HTTP_OK) { "HTTP ${connection.responseCode}" }
            return connection.inputStream.bufferedReader().use { it.readText() }
        } finally {
            connection.disconnect()
        }
    }
}
