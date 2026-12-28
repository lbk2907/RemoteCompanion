#pragma once
#include "KeyboardHandler.h"
#include <windows.h>

class KeyboardHook : public KeyboardHandler {
public:
    bool Install() override;
    void Uninstall() override;
    void Reinstall() override;
    void RunMessageLoop() override;

protected:
    void WakeMessageLoop() override;
    void OnExit() override;
    void OnReinstallHook() override;
    void OnClipboardShortcut() override;

private:
    static HHOOK s_hook;
    static KeyboardHook* s_instance;

    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT ProcessKeyEvent(WPARAM wParam, DWORD vkCode, WORD scanCode, bool isExtended);
};
