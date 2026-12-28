package com.remotecompanion.android.speech

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.speech.tts.TextToSpeech
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

private const val ENGINE_START_TIMEOUT_MS = 10_000L

data class TtsEngine(val packageName: String, val label: String)

data class TtsVoice(val name: String, val language: String)

class TtsEngineCatalog(private val context: Context) {

    fun available(): List<TtsEngine> = runCatching {
        val manager = context.packageManager
        manager
            .queryIntentServices(
                Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE),
                PackageManager.MATCH_ALL,
            )
            .map { TtsEngine(it.serviceInfo.packageName, it.loadLabel(manager).toString()) }
    }
        .getOrDefault(emptyList())

    // Only a running engine knows its voices, so one is started for as long as it takes to ask.
    suspend fun voices(enginePackage: String?): List<TtsVoice> {
        val started = CompletableDeferred<Boolean>()
        val engine =
            TextToSpeech(
                context,
                { status -> started.complete(status == TextToSpeech.SUCCESS) },
                enginePackage,
            )
        return try {
            if (withTimeoutOrNull(ENGINE_START_TIMEOUT_MS) { started.await() } == true) {
                withContext(Dispatchers.IO) { installedVoices(engine) }
            } else {
                emptyList()
            }
        } finally {
            engine.shutdown()
        }
    }

    // A voice that needs the internet for every text answers too late to work with.
    private fun installedVoices(engine: TextToSpeech): List<TtsVoice> = runCatching {
        engine.voices.orEmpty()
    }
        .getOrDefault(emptySet())
        .filterNot {
            it.isNetworkConnectionRequired ||
                TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED in it.features.orEmpty()
        }
        .map { TtsVoice(it.name, it.locale.displayName) }
        .sortedWith(compareBy({ it.language }, { it.name }))
}
