package com.remotecompanion.android.ui.settings

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.remotecompanion.android.data.AppSettings
import com.remotecompanion.android.data.SettingsRepository
import com.remotecompanion.android.speech.TtsEngine
import com.remotecompanion.android.speech.TtsEngineCatalog
import com.remotecompanion.android.speech.TtsVoice
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch

class SettingsViewModel(
    private val settingsRepository: SettingsRepository,
    private val ttsEngineCatalog: TtsEngineCatalog,
) : ViewModel() {

    val settings: StateFlow<AppSettings> =
        settingsRepository.settings.stateIn(
            scope = viewModelScope,
            started = SharingStarted.WhileSubscribed(5_000),
            initialValue = AppSettings(),
        )

    val ttsEngines: List<TtsEngine> by lazy { ttsEngineCatalog.available() }

    suspend fun ttsVoices(enginePackage: String?): List<TtsVoice> =
        ttsEngineCatalog.voices(enginePackage)

    fun update(transform: (AppSettings) -> AppSettings) {
        viewModelScope.launch { settingsRepository.update(transform) }
    }
}
