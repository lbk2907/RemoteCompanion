#pragma once
#include "BackgroundWorker.h"
#include <functional>
#include <atomic>
#include <cstdint>

extern std::atomic<bool> g_shutdown;

class KeyboardHandler {
public:
    virtual ~KeyboardHandler() = default;

    virtual bool Install() = 0;
    virtual void Uninstall() = 0;
    virtual void Reinstall();

    // Runs until g_shutdown is set. A lost connection does not end it: the keyboard stays with the program.
    virtual void RunMessageLoop() = 0;

    // Both can be called from any thread. The work is done by the thread that runs the message loop.
    void NotifySessionsChanged();
    void RequestReinstall();

    void SetSessionsChangedCallback(std::function<void()> callback);
    // Called inside the keyboard hook, so it has to return at once.
    void SetReconnectCallback(std::function<void()> callback);

    // Both are true for a key that belongs to a shortcut. Neither computer gets it then: not when it goes down, not
    // when it repeats because it is held, and not when it is let go.
    bool HandleShortcut(uint32_t vkCode);
    bool ReleaseShortcutKey(uint32_t vkCode);

    // While the program itself waits for the keys of a shortcut, they do nothing else.
    static void SetShortcutsPaused(bool paused) { s_shortcutsPaused = paused; }

protected:
    void RunPendingRequests();
    virtual void WakeMessageLoop() = 0;

    virtual void OnExit() = 0;
    virtual void OnReinstallHook() {}

private:
    bool RunShortcut(uint32_t vkCode);
    void SendClipboard();

    inline static std::atomic<bool> s_shortcutsPaused{false};
    uint32_t m_shortcutKey = 0;  // the key of the last shortcut, for as long as it is held down
    uint32_t m_pausedKey = 0;    // the last key that went down while the shortcuts were paused, also until it is up
    // For the clipboard: another program can keep it for a while, and the keys must not wait for that.
    BackgroundWorker m_worker;
    std::function<void()> m_sessionsChangedCallback;
    std::function<void()> m_reconnectCallback;
    std::atomic<bool> m_sessionsChanged{false};
    std::atomic<bool> m_reinstallRequested{false};
};
