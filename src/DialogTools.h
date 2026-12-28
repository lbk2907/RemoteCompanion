#pragma once
#ifdef _WIN32

#include "Config.h"
#include "WideText.h"
#include <windows.h>
#include <string>

// What the program's windows have in common. All text is UTF-8.
namespace DialogTools {
    inline void SetText(HWND window, int control, const std::string& text) {
        SetDlgItemTextW(window, control, WideText::FromUtf8(text).c_str());
    }

    inline std::string GetText(HWND window, int control) {
        const HWND item = GetDlgItem(window, control);
        std::wstring text(GetWindowTextLengthW(item) + 1, L'\0');
        text.resize(GetWindowTextW(item, text.data(), static_cast<int>(text.size())));
        return WideText::ToUtf8(text);
    }

    inline void SetChecked(HWND window, int control, bool checked) {
        CheckDlgButton(window, control, checked ? BST_CHECKED : BST_UNCHECKED);
    }

    inline bool IsChecked(HWND window, int control) {
        return IsDlgButtonChecked(window, control) == BST_CHECKED;
    }

    inline int ShowMessage(HWND owner, const std::string& text, UINT flags) {
        return MessageBoxW(owner, WideText::FromUtf8(text).c_str(), WideText::FromUtf8(Config::APP_NAME).c_str(),
                           flags);
    }

    // Shows a window of Dialogs.rc until it is closed. Its procedure gets the contents from Contents below.
    inline INT_PTR Run(HWND owner, int id, DLGPROC procedure, void* contents) {
        return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), owner, procedure,
                               reinterpret_cast<LPARAM>(contents));
    }

    // Null for the few messages that come before WM_INITDIALOG.
    template<typename T>
    T* Contents(HWND window, UINT message, LPARAM lParam) {
        if (message == WM_INITDIALOG) SetWindowLongPtrW(window, DWLP_USER, lParam);
        return reinterpret_cast<T*>(GetWindowLongPtrW(window, DWLP_USER));
    }
}

#endif
