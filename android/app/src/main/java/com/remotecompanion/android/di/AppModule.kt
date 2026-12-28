package com.remotecompanion.android.di

import com.remotecompanion.android.audio.SoundBridge
import com.remotecompanion.android.data.AppVersion
import com.remotecompanion.android.data.ClipboardRelay
import com.remotecompanion.android.data.ConfigTransfer
import com.remotecompanion.android.data.SettingsRepository
import com.remotecompanion.android.input.KeyEventRouter
import com.remotecompanion.android.input.KeyForwarder
import com.remotecompanion.android.remote.RemoteRepository
import com.remotecompanion.android.service.AccessibilityServiceStatus
import com.remotecompanion.android.speech.SpeechBridge
import com.remotecompanion.android.speech.TtsEngineCatalog
import com.remotecompanion.android.touch.TouchPassthrough
import com.remotecompanion.android.ui.MainViewModel
import com.remotecompanion.android.ui.profileedit.ProfileEditViewModel
import com.remotecompanion.android.ui.settings.SettingsViewModel
import com.remotecompanion.android.ui.update.UpdateViewModel
import com.remotecompanion.android.update.UpdateInstaller
import org.koin.android.ext.koin.androidContext
import org.koin.core.module.dsl.viewModelOf
import org.koin.dsl.module

val appModule = module {
    single { SettingsRepository(androidContext()) }
    single { ClipboardRelay(androidContext()) }
    single { ConfigTransfer(androidContext()) }
    single { AppVersion(androidContext()) }
    single { SpeechBridge(androidContext()) }
    single { SoundBridge(androidContext()) }
    single { TtsEngineCatalog(androidContext()) }
    single { TouchPassthrough() }
    single { KeyForwarder() }
    single { KeyEventRouter(get()) }
    single { AccessibilityServiceStatus(androidContext()) }
    single { UpdateInstaller(androidContext()) }
    single { RemoteRepository(androidContext(), get(), get(), get()) }

    viewModelOf(::MainViewModel)
    viewModelOf(::SettingsViewModel)
    viewModelOf(::ProfileEditViewModel)
    viewModelOf(::UpdateViewModel)
}
