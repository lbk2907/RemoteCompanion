#pragma once
#ifdef _WIN32

#include "ProfileList.h"
#include <windows.h>

// The window with the shortcuts of the whole program. Each has a button, which opens the window of ShortcutDialog.
namespace ShortcutListDialog {
    void Show(HWND owner, ProfileList& profiles);
}

#endif
