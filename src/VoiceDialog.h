#pragma once
#ifdef _WIN32

#include "VoiceSettings.h"
#include <functional>

// The window with the voice, its speed, its pitch and its volume. It runs on a thread of its own, because the
// tray icon's thread also has the keyboard hook.
namespace VoiceDialog {
    // Returns at once. A window that is open already comes to the front instead.
    void Open(std::function<void(const VoiceSettings& voice)> onOk);

    // Closes the window if it is open, without saving, and waits until it is gone.
    void Close();
}

#endif
