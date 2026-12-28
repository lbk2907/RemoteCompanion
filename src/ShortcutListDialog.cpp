#ifdef _WIN32

#include "ShortcutListDialog.h"
#include "DialogTools.h"
#include "ShortcutDialog.h"

namespace {
    struct Contents {
        ProfileList& profiles;
        ConfigFileData settings;
    };

    void ShowShortcut(HWND window, const ShortcutDialog::GlobalShortcut& s, const ConfigFileData& settings) {
        const std::string shortcut = (settings.*s.setting).value_or(s.preset);
        DialogTools::SetText(window, s.button, std::string(s.what) + ": " + ShortcutDialog::Shown(shortcut));
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        const auto contents = DialogTools::Contents<Contents>(window, message, lParam);
        if (message == WM_INITDIALOG) {
            for (const auto& s : ShortcutDialog::GLOBAL_SHORTCUTS) ShowShortcut(window, s, contents->settings);
            return TRUE;
        }
        if (message != WM_COMMAND) return FALSE;

        switch (const int id = LOWORD(wParam)) {
        case IDOK:
            contents->profiles.ChangeSettings([&](ConfigFileData& settings) {
                for (const auto& s : ShortcutDialog::GLOBAL_SHORTCUTS) {
                    settings.*s.setting = contents->settings.*s.setting;
                }
            });
            EndDialog(window, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        default:
            for (const auto& s : ShortcutDialog::GLOBAL_SHORTCUTS) {
                if (s.button != id) continue;
                auto& setting = contents->settings.*s.setting;
                ShortcutDialog::Show(window, s.what, setting.value_or(s.preset), s.canBeNone,
                                     ShortcutDialog::UsedShortcuts(contents->settings),
                                     [&](const std::string& shortcut) {
                    setting = shortcut;
                    ShowShortcut(window, s, contents->settings);
                });
                return TRUE;
            }
        }
        return FALSE;
    }
}

void ShortcutListDialog::Show(HWND owner, ProfileList& profiles) {
    Contents contents{profiles, profiles.GetSettings()};
    DialogTools::Run(owner, IDD_SHORTCUTS, Procedure, &contents);
}

#endif
