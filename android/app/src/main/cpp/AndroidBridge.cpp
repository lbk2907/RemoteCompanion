#include <jni.h>
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>
#include "AndroidAudio.h"
#include "AndroidClipboard.h"
#include "AndroidSpeech.h"
#include "JniEnv.h"
#include "AppState.h"
#include "Clipboard.h"
#include "ConfigFile.h"
#include "ConnectionManager.h"
#include "Debug.h"
#include "KeyEvent.h"
#include "KeyboardState.h"
#include "MessageSender.h"

#define TAG "RemoteCompanion/Bridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

#define NVDA_JNI(ret, name) \
    JNIEXPORT ret JNICALL Java_com_remotecompanion_android_NativeBridge_##name

JavaVM* g_jvm = nullptr;

static std::vector<std::unique_ptr<ConnectionManager>> g_managers;
static ConfigFileData g_config;
// The list: the places of the profiles in g_config, from the top to the bottom. Moving a profile changes only this. Its
// place in g_config is the index that the app and its connection know it by, and stays the same.
static std::vector<int> g_order;
static std::string g_configPath;
static std::mutex g_managersMutex;
static std::mutex g_managerOperationsMutex;
static std::mutex g_profileShortcutsMutex;
static std::atomic<bool> g_started{false};

// What nativeConnect returns. ConnectResult, in RemoteState.kt, has the same order.
enum ConnectResult : jint { CONNECT_FAILED, CONNECT_DONE, CONNECT_RETRYING };

static jclass    g_bridgeClass         = nullptr;
static jmethodID g_onConnStateChanged  = nullptr;
static jmethodID g_onForwardingChanged = nullptr;
static jmethodID g_onClipShortcut     = nullptr;

static bool IsValidProfileIdx(int idx) {
    return idx >= 0 && idx < static_cast<int>(g_config.profiles.size());
}

void NotifyForwardingState(bool forwarding) {
    if (!g_bridgeClass || !g_onForwardingChanged) return;
    ScopedJniEnv env;
    if (!env) return;
    env->CallStaticVoidMethod(g_bridgeClass, g_onForwardingChanged,
                              static_cast<jboolean>(forwarding));
}

static void NotifyConnectionState(int profileIndex, bool connected) {
    if (!g_bridgeClass || !g_onConnStateChanged) return;
    ScopedJniEnv env;
    if (!env) return;
    env->CallStaticVoidMethod(g_bridgeClass, g_onConnStateChanged,
                              static_cast<jint>(profileIndex),
                              static_cast<jboolean>(connected));
}

static void NotifyClipboardShortcut() {
    if (!g_bridgeClass || !g_onClipShortcut) return;
    ScopedJniEnv env;
    if (!env) return;
    env->CallStaticVoidMethod(g_bridgeClass, g_onClipShortcut);
}

static void NotifyForwardingChanged() {
    NotifyForwardingState(AppState::IsSendingKeys());
}

// Saves the profiles in the order of the list. Called with g_managersMutex held, as the next one is.
static void SaveConfig() {
    ConfigFileData ordered = g_config;
    for (size_t i = 0; i < g_order.size(); i++) ordered.profiles[i] = g_config.profiles[g_order[i]];
    ConfigFile::Save(g_configPath, ordered);
}

// Puts the profiles that are not in the list yet at its bottom.
static void CompleteOrder() {
    while (g_order.size() < g_config.profiles.size()) g_order.push_back(static_cast<int>(g_order.size()));
}

static ConnectionManager* ManagerAt(int idx) {
    if (idx < 0 || idx >= static_cast<int>(g_managers.size())) return nullptr;
    return g_managers[idx].get();
}

static bool IsManagerConnected(int idx) {
    const ConnectionManager* manager = ManagerAt(idx);
    return manager && manager->IsConnected();
}

static std::unique_ptr<ConnectionManager> TakeManager(int idx) {
    std::lock_guard<std::mutex> lock(g_managersMutex);
    if (!ManagerAt(idx)) return nullptr;
    return std::move(g_managers[idx]);
}

static void SyncConnectedProfiles() {
    std::lock_guard<std::mutex> lock(g_managersMutex);
    std::vector<int> indices;
    std::vector<std::string> names;
    for (const int i : g_order) {
        if (IsManagerConnected(i)) {
            indices.push_back(i);
            names.push_back(g_config.profiles[i].name);
        }
    }
    AppState::SetConnectedProfiles(indices, names);
}

static void PublishConnectionState(int profileIndex, bool connected) {
    SyncConnectedProfiles();
    NotifyConnectionState(profileIndex, connected);
    if (!connected) NotifyForwardingChanged();
}

// Ends the connection of a profile, or its attempts to get one. Called with g_managerOperationsMutex held.
static void DisconnectProfile(int idx) {
    std::unique_ptr<ConnectionManager> manager = TakeManager(idx);
    if (!manager) return;

    manager->Disconnect();
    LOGI("Profile %d disconnected by request", idx);
    PublishConnectionState(idx, false);
}

static void ApplyProfileShortcuts() {
    std::lock_guard<std::mutex> lock(g_profileShortcutsMutex);
    KeyboardState::ClearShortcuts();
    for (int i = 0; i < static_cast<int>(g_config.profiles.size()); i++) {
        if (!g_config.profiles[i].shortcut.empty())
            KeyboardState::SetToggleShortcutAt(i, g_config.profiles[i].shortcut);
    }
}

template <typename Change>
static void UpdateConfig(Change&& change) {
    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);
    std::vector<std::unique_ptr<ConnectionManager>> retired;
    std::lock_guard<std::mutex> lock(g_managersMutex);

    const bool changed = change();
    CompleteOrder();
    if (changed) SaveConfig();

    const size_t count = g_config.profiles.size();
    if (g_managers.size() > count) {
        retired.assign(std::make_move_iterator(g_managers.begin() + count),
                       std::make_move_iterator(g_managers.end()));
    }
    g_managers.resize(count);
}

JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
    g_jvm = vm;
    Debug::SetEnabled(true);
    Debug::SetLevel(Debug::LEVEL_INFO);
    LOGI("Native library loaded");
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNI_OnUnload(JavaVM*, void*) {
    if (g_bridgeClass) {
        JNIEnv* env = nullptr;
        if (g_jvm) g_jvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (env) env->DeleteGlobalRef(g_bridgeClass);
        g_bridgeClass = nullptr;
    }
    g_jvm = nullptr;
}

extern "C" {

NVDA_JNI(void, nativeInit)(
        JNIEnv* env, jobject,
        jobject ttsManager,
        jobject audioManager,
        jstring configDirPath) {

    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);
    env->GetJavaVM(&g_jvm);

    AndroidSpeech::Initialize(env, ttsManager);
    AndroidAudio::Initialize(env, audioManager);

    std::string configDir = JniToString(env, configDirPath);
    ConfigFile::SetAndroidDataDir(configDir);
    g_configPath = ConfigFile::DefaultPath();
    LOGI("Config path: %s", g_configPath.c_str());

    g_config = {};
    if (ConfigFile::Exists(g_configPath)) {
        std::string problem;
        if (auto config = ConfigFile::Load(g_configPath, problem)) {
            g_config = std::move(*config);
        } else {
            // It is kept beside the new one that the next change makes.
            LOGE("The settings cannot be read: %s", problem.c_str());
            ConfigFile::SetAside(g_configPath);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_managersMutex);
        g_managers.resize(g_config.profiles.size());
        g_order.clear();
        CompleteOrder();
    }

    jclass localCls = env->FindClass("com/remotecompanion/android/NativeBridge");
    if (localCls) {
        g_bridgeClass = reinterpret_cast<jclass>(env->NewGlobalRef(localCls));
        env->DeleteLocalRef(localCls);

        g_onConnStateChanged = env->GetStaticMethodID(g_bridgeClass, "onConnectionStateChanged", "(IZ)V");
        if (!g_onConnStateChanged) LOGE("onConnectionStateChanged method not found");

        g_onForwardingChanged = env->GetStaticMethodID(g_bridgeClass, "onForwardingStateChanged", "(Z)V");
        if (!g_onForwardingChanged) LOGE("onForwardingStateChanged method not found");

        g_onClipShortcut = env->GetStaticMethodID(g_bridgeClass, "onClipboardShortcutTriggered", "()V");
        if (!g_onClipShortcut) LOGE("onClipboardShortcutTriggered method not found");

        AndroidClipboard::Initialize(env, g_bridgeClass);
    }

    KeyboardState::ApplyGlobalShortcuts(g_config);
    ApplyProfileShortcuts();
    g_started = true;

    LOGI("nativeInit complete — %d profile(s) loaded", static_cast<int>(g_config.profiles.size()));
}

NVDA_JNI(void, nativeShutdown)(
        JNIEnv* env, jobject) {

    {
        // An attempt to connect that is still running is ended here; it holds the other lock until then.
        std::lock_guard<std::mutex> lock(g_managersMutex);
        g_started = false;
        for (const auto& manager : g_managers) {
            if (manager) manager->Abort();
        }
    }

    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);
    AppState::SetConnectedProfiles({}, {});
    std::vector<std::unique_ptr<ConnectionManager>> retired;
    {
        std::lock_guard<std::mutex> lock(g_managersMutex);
        retired.swap(g_managers);
        g_order.clear();
        g_config = {};
    }
    retired.clear();

    AndroidSpeech::Cleanup(env);
    AndroidAudio::Cleanup(env);

    if (g_bridgeClass) {
        env->DeleteGlobalRef(g_bridgeClass);
        g_bridgeClass = nullptr;
    }

    LOGI("nativeShutdown complete");
}

// With keepTrying, a failed attempt is repeated in the background until it succeeds or the server refuses the key. A
// connection that is lost later always comes back that way.
NVDA_JNI(jint, nativeConnect)(
        JNIEnv*, jobject,
        jint profileIndex, jboolean keepTrying) {

    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);

    int idx = static_cast<int>(profileIndex);
    if (!IsValidProfileIdx(idx)) {
        LOGE("nativeConnect: invalid profile index %d", idx);
        return CONNECT_FAILED;
    }

    if (IsManagerConnected(idx)) return CONNECT_DONE;

    TakeManager(idx);

    auto manager = std::make_unique<ConnectionManager>();

    const auto& p = g_config.profiles[idx];
    manager->ApplyProfileConfig(p);
    manager->SetProfileIndex(idx);

    // The profile moves up when one before it is deleted, so its index is asked for each time.
    ConnectionManager* current = manager.get();
    manager->SetDisconnectCallback([current]() {
        LOGI("Profile %d disconnected", current->GetProfileIndex());
        PublishConnectionState(current->GetProfileIndex(), false);
    });

    manager->SetReconnectCallback([current]() {
        LOGI("Profile %d reconnected", current->GetProfileIndex());
        PublishConnectionState(current->GetProfileIndex(), true);
    });

    MessageSender::SetNetworkClient(idx, manager->GetClient());

    {
        std::lock_guard<std::mutex> lock(g_managersMutex);
        if (!g_started) return CONNECT_FAILED;
        g_managers[idx] = std::move(manager);
    }

    ConnectResult result = CONNECT_FAILED;
    if (current->EstablishConnection(p.host, p.port, p.key, "", keepTrying)) {
        LOGI("Profile %d connected to %s", idx, p.host.c_str());
        result = CONNECT_DONE;
    } else {
        LOGE("Profile %d failed to connect to %s", idx, p.host.c_str());
        if (keepTrying && current->IsRetrying()) result = CONNECT_RETRYING;
        else TakeManager(idx);
    }
    PublishConnectionState(idx, result == CONNECT_DONE);
    return result;
}

NVDA_JNI(void, nativeDisconnect)(
        JNIEnv*, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);
    DisconnectProfile(static_cast<int>(profileIndex));
}

NVDA_JNI(jboolean, nativeIsConnected)(
        JNIEnv*, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> lock(g_managersMutex);
    return IsManagerConnected(static_cast<int>(profileIndex)) ? JNI_TRUE : JNI_FALSE;
}

NVDA_JNI(jboolean, nativeIsRetrying)(
        JNIEnv*, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> lock(g_managersMutex);
    const ConnectionManager* manager = ManagerAt(static_cast<int>(profileIndex));
    return manager && manager->IsRetrying() ? JNI_TRUE : JNI_FALSE;
}

NVDA_JNI(jintArray, nativeGetProfileOrder)(
        JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_managersMutex);
    const jsize count = static_cast<jsize>(g_order.size());
    jintArray order = env->NewIntArray(count);
    if (order) env->SetIntArrayRegion(order, 0, count, g_order.data());
    return order;
}

// Moves a profile this many places down the list, or up when it is negative, as far as the list goes.
NVDA_JNI(void, nativeMoveProfile)(
        JNIEnv*, jobject,
        jint profileIndex, jint step) {
    {
        std::lock_guard<std::mutex> lock(g_managersMutex);
        const auto found = std::find(g_order.begin(), g_order.end(), static_cast<int>(profileIndex));
        if (found == g_order.end()) return;
        const int from = static_cast<int>(found - g_order.begin());
        const int to = std::clamp(from + static_cast<int>(step), 0, static_cast<int>(g_order.size()) - 1);
        if (to == from) return;
        g_order.erase(found);
        g_order.insert(g_order.begin() + to, static_cast<int>(profileIndex));
        SaveConfig();
    }
    SyncConnectedProfiles();  // the shortcut for the next computer follows the list
}

NVDA_JNI(jstring, nativeGetProfileName)(
        JNIEnv* env, jobject,
        jint profileIndex) {
    std::lock_guard<std::mutex> lock(g_managersMutex);
    int idx = static_cast<int>(profileIndex);
    if (!IsValidProfileIdx(idx)) return env->NewStringUTF("");
    return env->NewStringUTF(g_config.profiles[idx].name.c_str());
}

NVDA_JNI(jboolean, nativeGetAutoConnect)(
        JNIEnv*, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> lock(g_managersMutex);
    int idx = static_cast<int>(profileIndex);
    if (!IsValidProfileIdx(idx)) return JNI_FALSE;
    return g_config.profiles[idx].autoConnect ? JNI_TRUE : JNI_FALSE;
}

NVDA_JNI(jstring, nativeGetProfileJson)(
        JNIEnv* env, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> lock(g_managersMutex);
    int idx = static_cast<int>(profileIndex);
    if (!IsValidProfileIdx(idx)) return env->NewStringUTF("{}");
    return env->NewStringUTF(ConfigFile::ProfileToJsonString(g_config.profiles[idx]).c_str());
}

NVDA_JNI(void, nativeSaveProfile)(
        JNIEnv* env, jobject,
        jint profileIndex,
        jstring name, jstring host, jint port, jstring key,
        jboolean speech, jboolean sounds, jboolean mute, jboolean autoConnect) {

    ProfileConfig p;
    p.host = JniToString(env, host);
    p.key  = JniToString(env, key);
    if (p.host.empty() || p.key.empty()) return;
    std::string nameStr = JniToString(env, name);
    p.name             = nameStr.empty() ? p.host : nameStr;
    p.port             = static_cast<int>(port);
    p.speech           = static_cast<bool>(speech);
    p.forwardAudio     = static_cast<bool>(sounds);
    p.muteOnLocalControl = static_cast<bool>(mute);
    p.autoConnect      = static_cast<bool>(autoConnect);

    int idx = static_cast<int>(profileIndex);
    UpdateConfig([&] {
        if (IsValidProfileIdx(idx))
            g_config.profiles[idx] = std::move(p);
        else
            g_config.profiles.push_back(std::move(p));
        LOGI("Profile saved — %d profile(s)", static_cast<int>(g_config.profiles.size()));
        return true;
    });
}

NVDA_JNI(void, nativeDeleteProfile)(
        JNIEnv*, jobject,
        jint profileIndex) {

    std::lock_guard<std::mutex> operationLock(g_managerOperationsMutex);
    const int idx = static_cast<int>(profileIndex);
    if (!IsValidProfileIdx(idx)) return;
    DisconnectProfile(idx);
    {
        std::lock_guard<std::mutex> lock(g_managersMutex);
        g_config.profiles.erase(g_config.profiles.begin() + idx);
        g_managers.erase(g_managers.begin() + idx);
        std::erase(g_order, idx);
        for (int& place : g_order) {
            if (place > idx) place--;
        }

        // The profiles after it have moved up by one, and the last place is empty now.
        const int count = static_cast<int>(g_managers.size());
        for (int i = idx; i < count; i++) {
            if (g_managers[i]) g_managers[i]->SetProfileIndex(i);
            MessageSender::SetNetworkClient(i, g_managers[i] ? g_managers[i]->GetClient() : nullptr);
        }
        MessageSender::SetNetworkClient(count, nullptr);
        AppState::ProfileRemoved(idx);

        ApplyProfileShortcuts();
        SaveConfig();
        LOGI("Profile deleted — %d profile(s)", count);
    }
    SyncConnectedProfiles();
}

NVDA_JNI(jint, nativeMergeConfig)(
        JNIEnv* env, jobject,
        jstring configJson) {

    ConfigFileData imported = ConfigFile::LoadFromString(JniToString(env, configJson));

    int added = 0;
    UpdateConfig([&] {
        for (const auto& incoming : imported.profiles) {
            if (incoming.host.empty() || incoming.key.empty()) continue;
            bool exists = std::any_of(g_config.profiles.begin(), g_config.profiles.end(),
                [&](const ProfileConfig& e) {
                    return e.host == incoming.host && e.key == incoming.key;
                });
            if (!exists) {
                g_config.profiles.push_back(incoming);
                ++added;
            }
        }
        return added > 0;
    });
    if (added > 0) LOGI("Merged config — added %d profile(s)", added);
    return static_cast<jint>(added);
}

NVDA_JNI(jstring, nativeGetConfigJson)(
        JNIEnv* env, jobject) {
    std::ifstream in(g_configPath);
    if (!in.is_open()) return env->NewStringUTF("{}");
    std::string content((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
    return env->NewStringUTF(content.c_str());
}

NVDA_JNI(void, nativeSendKeyEvent)(
        JNIEnv*, jobject,
        jint vkCode, jint scanCode,
        jboolean pressed, jboolean extended,
        jint profileIndex) {

    if (AppState::GetActiveProfile() != static_cast<int>(profileIndex)) return;

    uint32_t vk  = static_cast<uint32_t>(vkCode);
    uint16_t sc  = static_cast<uint16_t>(scanCode);
    bool     prs = static_cast<bool>(pressed);
    bool     ext = static_cast<bool>(extended);

    if (prs) KeyboardState::TrackKeyPress(vk, sc, ext);
    else     KeyboardState::TrackKeyRelease(vk);

    MessageSender::SendKeyEvent(KeyEvent(vk, prs, sc, ext));
}

NVDA_JNI(jboolean, nativeProcessModifiersAndShortcuts)(
        JNIEnv*, jobject,
        jint vkCode, jboolean pressed) {

    // The accessibility service goes on after the app was exited; the keys are the phone's own then.
    if (!g_started) return JNI_FALSE;

    uint32_t vk  = static_cast<uint32_t>(vkCode);
    bool     prs = static_cast<bool>(pressed);

    KeyboardState::UpdateModifierState(vk, prs);
    if (!prs) return JNI_FALSE;

    const auto consume = [](auto&& action) -> jboolean {
        action();
        NotifyForwardingChanged();
        return JNI_TRUE;
    };

    if (KeyboardState::CheckForwardKeysShortcut(vk))
        return consume([] { AppState::ToggleForwarding(); });

    if (AppState::IsSendingKeys()) return JNI_FALSE;

    if (KeyboardState::CheckCycleShortcut(vk))
        return consume([] { AppState::CycleProfile(1); });

    int toggleIdx;
    {
        std::lock_guard<std::mutex> lock(g_profileShortcutsMutex);
        toggleIdx = KeyboardState::CheckToggleShortcut(vk);
    }
    if (toggleIdx >= 0)
        return consume([toggleIdx] { AppState::SetActiveProfile(toggleIdx); });

    if (KeyboardState::CheckClipboardShortcut(vk)) {
        NotifyClipboardShortcut();
        return JNI_TRUE;
    }

    // The last one: a settings file from before it existed can have these keys for something else.
    if (KeyboardState::CheckCyclePreviousShortcut(vk))
        return consume([] { AppState::CycleProfile(-1); });

    return JNI_FALSE;
}

NVDA_JNI(void, nativeSetActiveProfile)(
        JNIEnv*, jobject,
        jint profileIndex) {

    AppState::SetActiveProfile(static_cast<int>(profileIndex));
    NotifyForwardingChanged();
}

NVDA_JNI(void, nativeToggleForwarding)(
        JNIEnv*, jobject) {

    AppState::ToggleForwarding();
    NotifyForwardingChanged();
}

NVDA_JNI(jint, nativeGetActiveProfile)(
        JNIEnv*, jobject) {
    return static_cast<jint>(AppState::GetActiveProfile());
}

NVDA_JNI(jboolean, nativeIsSendingKeys)(
        JNIEnv*, jobject) {
    return AppState::IsSendingKeys() ? JNI_TRUE : JNI_FALSE;
}

NVDA_JNI(jboolean, nativeSendClipboardText)(
        JNIEnv* env, jobject,
        jstring text,
        jint profileIndex) {

    const bool sent = MessageSender::SendClipboardText(JniToString(env, text), static_cast<int>(profileIndex));
    return sent ? JNI_TRUE : JNI_FALSE;
}
}
