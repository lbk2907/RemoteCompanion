#ifdef _WIN32

#include "TrayIcon.h"
#include "Debug.h"
#include "Config.h"
#include "WideText.h"
#include <windowsx.h>
#include <algorithm>

HWND TrayIcon::s_hwnd = nullptr;
NOTIFYICONDATAW TrayIcon::s_nid = {};
std::atomic<bool> TrayIcon::s_added{false};
UINT TrayIcon::s_taskbarCreated = 0;
UniqueMenu TrayIcon::s_menu;
std::function<void()>                     TrayIcon::s_showWindowCallback;
std::function<std::vector<TrayProfile>()> TrayIcon::s_profileProvider;
std::function<void(int)>                  TrayIcon::s_profileToggleCallback;
std::function<void()>                     TrayIcon::s_connectAllCallback;
std::function<void()>                     TrayIcon::s_disconnectAllCallback;
std::function<void()>                     TrayIcon::s_reconnectAllCallback;
std::function<void()>                     TrayIcon::s_reinstallHookCallback;
std::function<TraySpeech()>               TrayIcon::s_speechProvider;
std::function<void(const std::string&)>   TrayIcon::s_readerCallback;
std::function<void(bool)>                 TrayIcon::s_directNvdaCallback;
std::function<void()>                     TrayIcon::s_voiceSettingsCallback;
std::vector<TrayProfile>                  TrayIcon::s_profiles;
TraySpeech                                TrayIcon::s_speech;

bool TrayIcon::ShowOtherCopy() {
    const HWND other = FindWindowW(CLASS_NAME, nullptr);
    if (!other) return false;
    // Only the program the user has just started can put a window in front.
    DWORD process = 0;
    GetWindowThreadProcessId(other, &process);
    AllowSetForegroundWindow(process);
    DWORD_PTR shown = FALSE;
    return SendMessageTimeoutW(other, WM_SHOW_MAIN_WINDOW, 0, 0, SMTO_ABORTIFHUNG, SHOW_TIMEOUT_MS, &shown) && shown;
}

void TrayIcon::SetShowWindowCallback(std::function<void()> callback) {
    s_showWindowCallback = std::move(callback);
}

void TrayIcon::SetProfileProvider(std::function<std::vector<TrayProfile>()> provider) {
    s_profileProvider = std::move(provider);
}

void TrayIcon::SetProfileToggleCallback(std::function<void(int id)> callback) {
    s_profileToggleCallback = std::move(callback);
}

void TrayIcon::SetConnectAllCallback(std::function<void()> callback) {
    s_connectAllCallback = std::move(callback);
}

void TrayIcon::SetDisconnectAllCallback(std::function<void()> callback) {
    s_disconnectAllCallback = std::move(callback);
}

void TrayIcon::SetReconnectAllCallback(std::function<void()> callback) {
    s_reconnectAllCallback = std::move(callback);
}

void TrayIcon::SetReinstallHookCallback(std::function<void()> callback) {
    s_reinstallHookCallback = std::move(callback);
}

void TrayIcon::SetSpeechProvider(std::function<TraySpeech()> provider) {
    s_speechProvider = std::move(provider);
}

void TrayIcon::SetReaderCallback(std::function<void(const std::string& id)> callback) {
    s_readerCallback = std::move(callback);
}

void TrayIcon::SetDirectNvdaCallback(std::function<void(bool direct)> callback) {
    s_directNvdaCallback = std::move(callback);
}

void TrayIcon::SetVoiceSettingsCallback(std::function<void()> callback) {
    s_voiceSettingsCallback = std::move(callback);
}

static void AppendItem(HMENU menu, UINT flags, UINT_PTR id, const std::string& text) {
    // An & in a name would mark the letter after it as the key of the item, and not be shown.
    std::wstring label;
    for (const wchar_t c : WideText::FromUtf8(text)) label.append(c == L'&' ? 2 : 1, c);
    AppendMenuW(menu, flags, id, label.c_str());
}

static void AppendSeparator(HMENU menu) {
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
}

void TrayIcon::RebuildMenu() {
    s_menu.reset(CreatePopupMenu());
    AppendItem(s_menu.get(), MF_STRING, ID_TRAY_SHOW_WINDOW, "Show main window");
    SetMenuDefaultItem(s_menu.get(), ID_TRAY_SHOW_WINDOW, FALSE);  // what Enter on the icon does
    AppendSeparator(s_menu.get());

    if (s_profileProvider) {
        s_profiles = s_profileProvider();

        HMENU sub = CreatePopupMenu();
        for (int i = 0; i < Config::isize(s_profiles); i++) {
            const auto& profile = s_profiles[i];
            AppendItem(sub, MF_STRING | (profile.connected ? MF_CHECKED : MF_UNCHECKED), ID_TRAY_PROFILE_BASE + i,
                       (profile.canDisconnect ? "Disconnect: " : "Connect: ") + profile.name);
        }
        AppendItem(s_menu.get(), MF_POPUP | (s_profiles.empty() ? MF_GRAYED : MF_ENABLED),
                   reinterpret_cast<UINT_PTR>(sub), "Connections");
        const bool canConnect = std::any_of(s_profiles.begin(), s_profiles.end(),
                                            [](const TrayProfile& p) { return p.canConnect; });
        const bool canDisconnect = std::any_of(s_profiles.begin(), s_profiles.end(),
                                               [](const TrayProfile& p) { return p.canDisconnect; });
        AppendItem(s_menu.get(), canConnect ? MF_ENABLED : MF_GRAYED, ID_TRAY_CONNECT_ALL, "Connect all");
        AppendItem(s_menu.get(), canDisconnect ? MF_ENABLED : MF_GRAYED, ID_TRAY_DISCONNECT_ALL, "Disconnect all");
        AppendItem(s_menu.get(), canDisconnect ? MF_ENABLED : MF_GRAYED, ID_TRAY_RECONNECT_ALL, "Reconnect all");

        AppendSeparator(s_menu.get());
    }

    if (s_speechProvider) {
        s_speech = s_speechProvider();

        HMENU sub = CreatePopupMenu();
        const int count = Config::isize(s_speech.readers);
        for (int i = 0; i < count; i++) {
            AppendItem(sub, MF_STRING, ID_TRAY_READER_BASE + i, s_speech.readers[i].name);
            if (s_speech.readers[i].id == s_speech.chosenId) {
                CheckMenuRadioItem(sub, ID_TRAY_READER_BASE, ID_TRAY_READER_BASE + i, ID_TRAY_READER_BASE + i,
                                   MF_BYCOMMAND);
            }
        }
        // Direct speech goes to NVDA whatever the list says.
        AppendItem(s_menu.get(), MF_POPUP | (s_speech.directNvda ? MF_GRAYED : MF_ENABLED),
                   reinterpret_cast<UINT_PTR>(sub), "Speak through");
        AppendItem(s_menu.get(), MF_STRING | (s_speech.directNvda ? MF_CHECKED : MF_UNCHECKED),
                   ID_TRAY_DIRECT_NVDA, "Use direct speech for NVDA");
        AppendItem(s_menu.get(), MF_STRING, ID_TRAY_VOICE_SETTINGS, "Voice settings...");
        AppendSeparator(s_menu.get());
    }

    AppendItem(s_menu.get(), MF_STRING, ID_TRAY_REINSTALL_HOOK, "Reinstall keyboard hook");
    AppendSeparator(s_menu.get());
    AppendItem(s_menu.get(), MF_STRING, ID_TRAY_EXIT, "Exit");
}

void TrayIcon::ShowMenu(int x, int y) {
    static bool showing = false;  // the menu that is open must not be taken away to make another
    if (showing) return;
    showing = true;
    SetForegroundWindow(s_hwnd);
    RebuildMenu();
    const int id = TrackPopupMenu(s_menu.get(), TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD, x, y, 0, s_hwnd,
                                  nullptr);
    PostMessage(s_hwnd, WM_NULL, 0, 0);
    showing = false;
    if (id != 0) SendMessage(s_hwnd, WM_COMMAND, id, 0);
    // Nothing was chosen: the focus goes back to the icon, not to a window that cannot be seen.
    else Shell_NotifyIconW(NIM_SETFOCUS, &s_nid);
}

LRESULT CALLBACK TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == s_taskbarCreated && msg != 0) {
        DEBUG_INFO("TRAY", "There is a new taskbar");
        s_added = false;
        AddIcon();
        return 0;
    }

    switch (msg) {
    case WM_TIMER:
        if (wParam == TRY_AGAIN_TIMER) AddIcon();
        return 0;

    case WM_TRAYICON:
        switch (LOWORD(lParam)) {
        case NIN_SELECT:     // a click
        case NIN_KEYSELECT:  // Enter or Space, which can come twice
            if (s_showWindowCallback) s_showWindowCallback();
            break;
        case WM_CONTEXTMENU:
            ShowMenu(GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam));
            break;
        }
        return 0;

    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        if (id == ID_TRAY_SHOW_WINDOW) {
            if (s_showWindowCallback) s_showWindowCallback();
        } else if (id == ID_TRAY_EXIT) {
            DEBUG_INFO("TRAY", "Exit requested from tray menu");
            g_shutdown = true;
            PostQuitMessage(0);
        } else if (id == ID_TRAY_REINSTALL_HOOK) {
            DEBUG_INFO("TRAY", "Reinstall keyboard hook requested from tray menu");
            if (s_reinstallHookCallback) s_reinstallHookCallback();
        } else if (id == ID_TRAY_CONNECT_ALL) {
            if (s_connectAllCallback) s_connectAllCallback();
        } else if (id == ID_TRAY_DISCONNECT_ALL) {
            if (s_disconnectAllCallback) s_disconnectAllCallback();
        } else if (id == ID_TRAY_RECONNECT_ALL) {
            DEBUG_INFO("TRAY", "Reconnect all requested from tray menu");
            if (s_reconnectAllCallback) s_reconnectAllCallback();
        } else if (id == ID_TRAY_DIRECT_NVDA) {
            if (s_directNvdaCallback) s_directNvdaCallback(!s_speech.directNvda);
        } else if (id == ID_TRAY_VOICE_SETTINGS) {
            if (s_voiceSettingsCallback) s_voiceSettingsCallback();
        } else if (id >= ID_TRAY_READER_BASE && id < ID_TRAY_READER_BASE + s_speech.readers.size()) {
            if (s_readerCallback) s_readerCallback(s_speech.readers[id - ID_TRAY_READER_BASE].id);
        } else if (id >= ID_TRAY_PROFILE_BASE && id < ID_TRAY_PROFILE_BASE + s_profiles.size()) {
            if (s_profileToggleCallback) s_profileToggleCallback(s_profiles[id - ID_TRAY_PROFILE_BASE].id);
        }
        return 0;
    }

    case WM_SHOW_MAIN_WINDOW:
        if (!s_showWindowCallback || g_shutdown) return FALSE;
        s_showWindowCallback();
        return TRUE;

    case WM_CLOSE:
        // Windows asks the program to end, not only this window.
        g_shutdown = true;
        PostQuitMessage(0);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void TrayIcon::AddIcon() {
    // The name is given afterwards: a screen reader can read it twice when the icon is added with it.
    s_nid.uFlags = NIF_ICON | NIF_MESSAGE;
    s_added = Shell_NotifyIconW(NIM_ADD, &s_nid);
    s_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    if (s_added) {
        KillTimer(s_hwnd, TRY_AGAIN_TIMER);
        s_nid.uVersion = NOTIFYICON_VERSION_4;  // it then tells Enter and the Applications key apart
        Shell_NotifyIconW(NIM_SETVERSION, &s_nid);
        Shell_NotifyIconW(NIM_MODIFY, &s_nid);
        DEBUG_INFO("TRAY", "System tray icon added");
    } else {
        SetTimer(s_hwnd, TRY_AGAIN_TIMER, TRY_AGAIN_MS, nullptr);
    }
}

bool TrayIcon::Create() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = CLASS_NAME;

    if (!RegisterClassExW(&wc)) {
        DEBUG_ERROR("TRAY", "Failed to register window class");
        return false;
    }

    // A window that is never shown. One for messages only would not be told about a new taskbar.
    const std::wstring name = WideText::FromUtf8(Config::APP_NAME);
    s_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, name.c_str(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                             wc.hInstance, nullptr);
    if (!s_hwnd) {
        DEBUG_ERROR("TRAY", "Failed to create the window of the tray icon");
        return false;
    }
    s_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    // The taskbar has fewer rights than a program that runs as administrator, which would not get its message.
    ChangeWindowMessageFilterEx(s_hwnd, s_taskbarCreated, MSGFLT_ALLOW, nullptr);

    s_menu.reset(CreatePopupMenu());

    s_nid.cbSize = sizeof(s_nid);
    s_nid.hWnd = s_hwnd;
    s_nid.uID = 1;
    s_nid.uCallbackMessage = WM_TRAYICON;
    s_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wcsncpy_s(s_nid.szTip, name.c_str(), _TRUNCATE);
    AddIcon();
    return true;
}

void TrayIcon::Destroy() {
    if (s_added) {
        Shell_NotifyIconW(NIM_DELETE, &s_nid);
        s_added = false;
    }
    s_menu.reset();
    if (s_hwnd) {
        DestroyWindow(s_hwnd);
        s_hwnd = nullptr;
    }
    DEBUG_INFO("TRAY", "System tray icon destroyed");
}

void TrayIcon::SetTooltip(const std::string& text) {
    wcsncpy_s(s_nid.szTip, WideText::FromUtf8(text).c_str(), _TRUNCATE);
    if (s_added) Shell_NotifyIconW(NIM_MODIFY, &s_nid);
}

#endif
