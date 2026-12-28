#pragma once
#ifdef _WIN32

#include "ProfileList.h"
#include <windows.h>
#include <functional>

// The window with the settings of the whole program, except the voice, which has a window of its own.
namespace SettingsDialog {
    void Show(HWND owner, ProfileList& profiles, const std::function<void()>& openVoiceSettings);
}

#endif
