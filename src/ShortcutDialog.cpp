#ifdef _WIN32

#include "ShortcutDialog.h"
#include "DialogTools.h"
#include "KeyboardHandler.h"
#include "KeyboardState.h"
#include <commctrl.h>
#include <algorithm>
#include <cctype>

namespace {
    struct Contents {
        const std::string& what;
        const std::string& current;
        bool canBeNone;
        const std::vector<ShortcutDialog::Used>& used;
        const std::function<void(const std::string&)>& onChosen;
    };

    bool IsDown(int key) {
        return GetKeyState(key) < 0;
    }

    ShortcutConfig PressedKeys(WPARAM key) {
        ShortcutConfig keys;
        keys.ctrl = IsDown(VK_CONTROL);
        keys.win = IsDown(VK_LWIN) || IsDown(VK_RWIN);
        keys.alt = IsDown(VK_MENU);
        keys.shift = IsDown(VK_SHIFT);
        keys.key = static_cast<NativeKeyType>(key);
        return keys;
    }

    // Keys without Control, Alt or Windows have their usual meaning in the window: Tab, Enter and Escape for example.
    // Only a function key can be a shortcut alone.
    bool IsShortcut(const ShortcutConfig& keys) {
        const auto key = keys.key;
        if (KeyboardState::IsControlKey(key) || KeyboardState::IsAltKey(key) || KeyboardState::IsShiftKey(key) ||
            KeyboardState::IsWinKey(key)) {
            return false;
        }
        if (keys.alt && !keys.ctrl && !keys.win && (key == VK_F4 || key == VK_SPACE)) return false;
        return keys.ctrl || keys.alt || keys.win || (key >= VK_F1 && key <= VK_F24);
    }

    void Choose(HWND window, const Contents& contents, const std::string& shortcut) {
        contents.onChosen(shortcut);
        EndDialog(window, IDOK);
    }

    void Take(HWND window, const Contents& contents, const ShortcutConfig& keys) {
        std::string shortcut = KeyboardState::ShortcutToString(keys);
        std::transform(shortcut.begin(), shortcut.end(), shortcut.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const std::string shown = ShortcutDialog::Shown(shortcut);
        if (KeyboardState::ParseShortcutString(shortcut).key != keys.key) {
            DialogTools::ShowMessage(window, "This key cannot be used in a shortcut.", MB_OK | MB_ICONINFORMATION);
            return;
        }
        for (const auto& [what, other] : contents.used) {
            if (what == contents.what || ShortcutDialog::Shown(other) != shown) continue;
            DialogTools::ShowMessage(window, shown + " is already used for: " + what + ".\nChoose other keys.",
                                     MB_OK | MB_ICONINFORMATION);
            return;
        }
        Choose(window, contents, shortcut);
    }

    LRESULT CALLBACK ButtonProcedure(HWND button, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                     DWORD_PTR data) {
        constexpr LPARAM IS_REPEAT = 1 << 30;
        const HWND window = GetParent(button);
        const auto& contents = *reinterpret_cast<const Contents*>(data);
        const auto isOurs = [&contents](WPARAM key, LPARAM flags) {
            // The Enter key that opened this window can still be down, and must not close it.
            if (flags & IS_REPEAT) return true;
            const auto keys = PressedKeys(key);
            return IsShortcut(keys) || (contents.canBeNone && !keys.shift && (key == VK_DELETE || key == VK_BACK));
        };

        switch (message) {
        case WM_GETDLGCODE: {
            const auto next = reinterpret_cast<const MSG*>(lParam);
            if (next && next->message == WM_KEYDOWN && isOurs(next->wParam, next->lParam)) return DLGC_WANTMESSAGE;
            break;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (!isOurs(wParam, lParam)) break;
            if (lParam & IS_REPEAT) return 0;
            if (const auto keys = PressedKeys(wParam); IsShortcut(keys)) Take(window, contents, keys);
            else Choose(window, contents, "");
            return 0;
        case WM_NCDESTROY:
            RemoveWindowSubclass(button, ButtonProcedure, 0);
            break;
        }
        return DefSubclassProc(button, message, wParam, lParam);
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        const auto contents = DialogTools::Contents<Contents>(window, message, lParam);
        switch (message) {
        case WM_INITDIALOG: {
            const std::string current = ShortcutDialog::Shown(contents->current);
            std::string text = "Press the keys for: " + contents->what + ".\nNow: " + current + ".\n\n";
            if (contents->canBeNone) text += "Press Delete for no shortcut. ";
            text += "Press Escape to leave it as it is.";
            DialogTools::SetText(window, IDC_SHORTCUT_TEXT, text);
            for (const int id : {IDC_SHORTCUT_NONE, IDCANCEL}) {
                SetWindowSubclass(GetDlgItem(window, id), ButtonProcedure, 0, reinterpret_cast<DWORD_PTR>(contents));
            }
            ShowWindow(GetDlgItem(window, IDC_SHORTCUT_NONE), contents->canBeNone ? SW_SHOW : SW_HIDE);
            SetFocus(GetDlgItem(window, IDCANCEL));
            return FALSE;
        }

        case WM_ACTIVATE:
            // The keys that are shortcuts now have to arrive here too.
            KeyboardHandler::SetShortcutsPaused(LOWORD(wParam) != WA_INACTIVE);
            return FALSE;

        case WM_DESTROY:
            KeyboardHandler::SetShortcutsPaused(false);
            return FALSE;

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_SHORTCUT_NONE) Choose(window, *contents, "");
            else if (LOWORD(wParam) == IDCANCEL) EndDialog(window, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }
}

std::vector<ShortcutDialog::Used> ShortcutDialog::UsedShortcuts(const ConfigFileData& settings) {
    std::vector<Used> used;
    for (const auto& s : GLOBAL_SHORTCUTS) used.push_back({s.what, (settings.*s.setting).value_or(s.preset)});
    for (const auto& profile : settings.profiles) used.push_back({profile.name, profile.shortcut});
    std::erase_if(used, [](const Used& u) { return u.shortcut.empty(); });
    return used;
}

std::string ShortcutDialog::Shown(const std::string& shortcut) {
    const auto keys = KeyboardState::ParseShortcutString(shortcut);
    return keys.key == 0 ? "none" : KeyboardState::ShortcutToString(keys);
}

void ShortcutDialog::Show(HWND owner, const std::string& what, const std::string& current, bool canBeNone,
                          const std::vector<Used>& used, const std::function<void(const std::string&)>& onChosen) {
    Contents contents{what, current, canBeNone, used, onChosen};
    DialogTools::Run(owner, IDD_SHORTCUT, Procedure, &contents);
}

#endif
