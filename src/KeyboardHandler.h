#pragma once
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

    bool HandleShortcut(uint32_t vkCode);

protected:
    void RunPendingRequests();
    virtual void WakeMessageLoop() = 0;

    virtual void OnExit() = 0;
    virtual void OnReinstallHook() {}
    virtual void OnClipboardShortcut() {}

private:
    std::function<void()> m_sessionsChangedCallback;
    std::function<void()> m_reconnectCallback;
    std::atomic<bool> m_sessionsChanged{false};
    std::atomic<bool> m_reinstallRequested{false};
};
