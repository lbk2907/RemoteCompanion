#include "AppState.h"
#include "Audio.h"
#include "Config.h"
#include "KeyEvent.h"
#include "KeyboardState.h"
#include "MessageSender.h"
#include "Speech.h"
#include <algorithm>

std::atomic<int> AppState::g_activeProfile{-1};
std::atomic<bool> AppState::g_forwardingKeys{false};
std::atomic<bool> AppState::g_releasingKeys{false};
std::vector<int> AppState::g_connectedProfiles;
std::vector<std::string> AppState::g_profileNames;
std::recursive_mutex AppState::g_mutex;

using StateLock = std::lock_guard<std::recursive_mutex>;

bool AppState::IsSendingKeys() {
    return g_forwardingKeys && g_activeProfile >= 0;
}

void AppState::ActivateProfile(int profileIndex) {
    g_activeProfile = profileIndex;
    MessageSender::SetActiveProfile(profileIndex);
}

void AppState::StopForwarding() {
    if (!g_forwardingKeys) return;
    ReleaseAllKeys();
    g_forwardingKeys = false;
}

void AppState::ReleaseAllKeys() {
    g_releasingKeys = true;
    for (const auto& key : KeyboardState::TakePressedKeys()) {
        MessageSender::SendKeyEvent(KeyEvent(key.vkCode, false, key.scanCode, key.extended));
    }
    g_releasingKeys = false;
}

std::string AppState::ProfileName(int profileIndex) {
    for (int i = 0; i < Config::isize(g_connectedProfiles) && i < Config::isize(g_profileNames); i++) {
        if (g_connectedProfiles[i] == profileIndex) return g_profileNames[i];
    }
    return "";
}

void AppState::AnnounceProfile(int profileIndex) {
    Audio::PlayTone(880, 100);
    Speech::Speak(ProfileName(profileIndex), true);
}

void AppState::SetActiveProfile(int profileIndex) {
    StateLock lock(g_mutex);
    StopForwarding();
    ActivateProfile(profileIndex);
    AnnounceProfile(profileIndex);
}

void AppState::ToggleForwarding() {
    StateLock lock(g_mutex);
    if (g_activeProfile < 0) {
        if (g_connectedProfiles.empty()) return;
        ActivateProfile(g_connectedProfiles[0]);
    }

    if (g_forwardingKeys) {
        StopForwarding();
        Audio::PlayTone(440, 100);
        Speech::Speak("Local", true);
    } else {
        g_forwardingKeys = true;
        AnnounceProfile(g_activeProfile);
    }
}

void AppState::CycleProfile(int step) {
    StateLock lock(g_mutex);
    if (g_connectedProfiles.empty()) return;

    StopForwarding();

    int currentIdx = -1;
    for (int i = 0; i < Config::isize(g_connectedProfiles); i++) {
        if (g_connectedProfiles[i] == g_activeProfile) {
            currentIdx = i;
            break;
        }
    }

    const int count = Config::isize(g_connectedProfiles);
    if (currentIdx < 0 && step < 0) currentIdx = 0;  // when none is active, the previous one is the last
    ActivateProfile(g_connectedProfiles[(currentIdx + step + count) % count]);
    AnnounceProfile(g_activeProfile);
}

void AppState::SetConnectedProfiles(const std::vector<int>& indices, const std::vector<std::string>& names) {
    StateLock lock(g_mutex);
    const std::string activeName = ProfileName(g_activeProfile);
    g_connectedProfiles = indices;
    g_profileNames = names;

    const bool activeLost = g_activeProfile >= 0 &&
                            std::find(indices.begin(), indices.end(), g_activeProfile) == indices.end();
    if (activeLost) {
        const bool wasControlled = g_forwardingKeys;
        StopForwarding();
        ActivateProfile(-1);
        // From here on the keys act on this computer, so the user has to hear it.
        if (wasControlled) Speech::Speak(activeName + " disconnected, local", true);
    }

    if (g_activeProfile < 0 && !indices.empty()) {
        ActivateProfile(indices[0]);
    }
}

void AppState::ProfileRemoved(int profileIndex) {
    StateLock lock(g_mutex);
    if (g_activeProfile == profileIndex) {
        StopForwarding();
        ActivateProfile(-1);
    } else if (g_activeProfile > profileIndex) {
        ActivateProfile(g_activeProfile - 1);
    }
}

void AppState::ProfilesSwapped(int a, int b) {
    StateLock lock(g_mutex);
    const auto newPlace = [a, b](int index) { return index == a ? b : index == b ? a : index; };
    MessageSender::SwapProfiles(a, b);
    g_activeProfile = newPlace(g_activeProfile);
    for (int& index : g_connectedProfiles) index = newPlace(index);
}

bool AppState::IsReleasingKeys() {
    return g_releasingKeys;
}

int AppState::GetActiveProfile() {
    return g_activeProfile;
}
