-keep class com.remotecompanion.android.NativeBridge { *; }

-keep @androidx.annotation.Keep class * { *; }
-keepclassmembers class * {
    @androidx.annotation.Keep *;
}

-keep class com.remotecompanion.android.speech.SpeechBridge {
    public void speak(java.lang.String, boolean);
    public void stop();
}
-keep class com.remotecompanion.android.audio.SoundBridge {
    public void playTone(int, int);
    public void playWave(java.lang.String);
}

-keep class com.remotecompanion.android.service.ConnectionService { *; }
-keep class com.remotecompanion.android.RemoteCompanionAccessibilityService { *; }
-keep class com.remotecompanion.android.service.BootReceiver { *; }
-keep class com.remotecompanion.android.update.InstallResultReceiver { *; }

-keepclassmembers class com.remotecompanion.android.** {
    *** Companion;
}
-keepclasseswithmembers class com.remotecompanion.android.** {
    kotlinx.serialization.KSerializer serializer(...);
}
-keep,includedescriptorclasses class com.remotecompanion.android.**$$serializer { *; }
