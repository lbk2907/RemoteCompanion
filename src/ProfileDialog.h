#pragma once
#ifdef _WIN32

#include "ShortcutDialog.h"
#include <windows.h>
#include <optional>
#include <string>
#include <vector>

// The window to add or to change a connection.
namespace ProfileDialog {
    // Returns the connection as the user left it, or nothing when the window was cancelled.
    std::optional<ProfileConfig> Show(HWND owner, const std::string& title, const ProfileConfig& profile,
                                      const std::vector<ShortcutDialog::Used>& used);
}

#endif
