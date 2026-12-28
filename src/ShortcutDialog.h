#pragma once
#ifdef _WIN32

#include "Config.h"
#include "ConfigFile.h"
#include "DialogIds.h"
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

// The small window that waits for the keys of a shortcut.
namespace ShortcutDialog {
    // The shortcuts that are for the whole program.
    struct GlobalShortcut {
        int button;  // in the window of ShortcutListDialog
        const char* what;
        std::optional<std::string> ConfigFileData::* setting;
        const char* preset;
        bool canBeNone;
    };

    inline const std::vector<GlobalShortcut> GLOBAL_SHORTCUTS = {
        // Without this one there would be no way back to this computer's own keyboard.
        {IDC_SHORTCUT_SEND_KEYS, "Start and stop sending keys", &ConfigFileData::forwardKeysShortcut,
         Config::DEFAULT_FORWARD_KEYS_SHORTCUT, false},
        {IDC_SHORTCUT_NEXT, "Next computer", &ConfigFileData::cycleShortcut, Config::DEFAULT_CYCLE_SHORTCUT, true},
        {IDC_SHORTCUT_PREVIOUS, "Previous computer", &ConfigFileData::cyclePreviousShortcut,
         Config::DEFAULT_CYCLE_PREVIOUS_SHORTCUT, true},
        {IDC_SHORTCUT_CLIPBOARD, "Send the clipboard", &ConfigFileData::clipboardShortcut, "", true},
        {IDC_SHORTCUT_RECONNECT, "Reconnect all", &ConfigFileData::reconnectShortcut, "", true},
        {IDC_SHORTCUT_HOOK, "Reinstall the keyboard hook", &ConfigFileData::reinstallHookShortcut, "", true},
        {IDC_SHORTCUT_EXIT, "Exit", &ConfigFileData::exitShortcut, "", true},
    };

    struct Used {
        std::string what;
        std::string shortcut;
    };

    // What the program and the connections in these settings use already.
    std::vector<Used> UsedShortcuts(const ConfigFileData& settings);

    // The keys as they are shown, such as "Ctrl+Alt+F11", or "none".
    std::string Shown(const std::string& shortcut);

    // Calls onChosen with the new shortcut, blank for none, just before the window closes. It is not called when the
    // user leaves the shortcut as it is.
    void Show(HWND owner, const std::string& what, const std::string& current, bool canBeNone,
              const std::vector<Used>& used, const std::function<void(const std::string& shortcut)>& onChosen);
}

#endif
