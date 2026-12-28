#include "AndroidClipboard.h"
#include "Clipboard.h"
#include "JniEnv.h"
#include <android/log.h>
#include <string>

#define TAG "RemoteCompanion/Clipboard"

static jclass    g_bridgeClass         = nullptr;
static jmethodID g_onClipboardReceived = nullptr;

namespace AndroidClipboard {
    void Initialize(JNIEnv* env, jclass bridgeClass) {
        g_bridgeClass = bridgeClass;
        g_onClipboardReceived = env->GetStaticMethodID(
            bridgeClass, "onClipboardTextReceived", "(Ljava/lang/String;)V");
        if (!g_onClipboardReceived)
            __android_log_print(ANDROID_LOG_ERROR, TAG,
                                "onClipboardTextReceived method not found");
    }
}

// The app reads the clipboard itself.
std::optional<std::string> Clipboard::GetText() {
    return "";
}

bool Clipboard::SetText(const std::string& text) {
    if (!g_bridgeClass || !g_onClipboardReceived) return false;
    ScopedJniEnv env;
    if (!env) return false;

    jstring jtext = env->NewStringUTF(text.c_str());
    env->CallStaticVoidMethod(g_bridgeClass, g_onClipboardReceived, jtext);
    env->DeleteLocalRef(jtext);
    return true;
}
