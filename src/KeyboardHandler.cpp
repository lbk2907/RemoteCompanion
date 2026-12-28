#include "KeyboardHandler.h"
#include "KeyboardState.h"
#include "AppState.h"
#include "Clipboard.h"
#include "MessageSender.h"
#include "Speech.h"

void KeyboardHandler::Reinstall() {
    Uninstall();
    Install();
}

void KeyboardHandler::NotifySessionsChanged() {
    m_sessionsChanged = true;
    WakeMessageLoop();
}

void KeyboardHandler::RequestReinstall() {
    m_reinstallRequested = true;
    WakeMessageLoop();
}

void KeyboardHandler::RunPendingRequests() {
    if (m_reinstallRequested.exchange(false)) {
        Reinstall();
        KeyboardState::ResetModifiers();  // one that was let go in the meantime was not seen
    }
    if (m_sessionsChanged.exchange(false) && m_sessionsChangedCallback) m_sessionsChangedCallback();
}

void KeyboardHandler::SetSessionsChangedCallback(std::function<void()> callback) {
    m_sessionsChangedCallback = std::move(callback);
}

void KeyboardHandler::SetReconnectCallback(std::function<void()> callback) {
    m_reconnectCallback = std::move(callback);
}

bool KeyboardHandler::HandleShortcut(uint32_t vkCode) {
    if (s_shortcutsPaused && !AppState::IsSendingKeys()) m_pausedKey = vkCode;
    if (vkCode == m_pausedKey) return false;
    if (vkCode == m_shortcutKey) return true;
    if (!RunShortcut(vkCode)) return false;
    m_shortcutKey = vkCode;
    return true;
}

bool KeyboardHandler::ReleaseShortcutKey(uint32_t vkCode) {
    if (vkCode == m_pausedKey) m_pausedKey = 0;
    if (vkCode != m_shortcutKey) return false;
    m_shortcutKey = 0;
    return true;
}

bool KeyboardHandler::RunShortcut(uint32_t vkCode) {
    if (KeyboardState::CheckForwardKeysShortcut(vkCode)) {
        AppState::ToggleForwarding();
        return true;
    }

    if (AppState::IsSendingKeys()) return false;

    if (KeyboardState::CheckExitShortcut(vkCode)) {
        OnExit();
        return true;
    }
    if (KeyboardState::CheckReinstallHookShortcut(vkCode)) {
        OnReinstallHook();
        return true;
    }
    if (KeyboardState::CheckClipboardShortcut(vkCode)) {
        SendClipboard();
        return true;
    }
    if (KeyboardState::CheckReconnectShortcut(vkCode)) {
        if (m_reconnectCallback) m_reconnectCallback();
        return true;
    }
    if (KeyboardState::CheckCycleShortcut(vkCode)) {
        AppState::CycleProfile(1);
        return true;
    }
    int profileIndex = KeyboardState::CheckToggleShortcut(vkCode);
    if (profileIndex >= 0) {
        AppState::SetActiveProfile(profileIndex);
        return true;
    }
    // The last one: a settings file from before it existed can have these keys for something else.
    if (KeyboardState::CheckCyclePreviousShortcut(vkCode)) {
        AppState::CycleProfile(-1);
        return true;
    }
    return false;
}

void KeyboardHandler::SendClipboard() {
    m_worker.Post([] {
        const auto text = Clipboard::GetText();
        const char* result = "Clipboard sent";
        if (!text) result = "Another program is using the clipboard";
        else if (text->empty()) result = "Clipboard is empty";
        else if (!MessageSender::SendClipboardText(*text)) result = "Not connected";
        Speech::Speak(result, false);
    });
}
