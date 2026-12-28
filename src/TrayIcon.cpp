#ifdef _WIN32

#include "TrayIcon.h"
#include "Debug.h"
#include "Config.h"

HWND TrayIcon::s_hwnd = nullptr;
NOTIFYICONDATAA TrayIcon::s_nid = {};
UniqueMenu TrayIcon::s_menu;
std::function<std::vector<TrayProfile>()> TrayIcon::s_profileProvider;
std::function<void(int)>                  TrayIcon::s_profileToggleCallback;
std::function<void()>                     TrayIcon::s_reconnectAllCallback;
std::function<void()>                     TrayIcon::s_reinstallHookCallback;
std::function<TraySpeech()>               TrayIcon::s_speechProvider;
std::function<void(const std::string&)>   TrayIcon::s_readerCallback;
std::function<void(bool)>                 TrayIcon::s_directNvdaCallback;
TraySpeech                                TrayIcon::s_speech;

void TrayIcon::SetProfileProvider(std::function<std::vector<TrayProfile>()> provider) {
    s_profileProvider = std::move(provider);
}

void TrayIcon::SetProfileToggleCallback(std::function<void(int index)> callback) {
    s_profileToggleCallback = std::move(callback);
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

void TrayIcon::RebuildMenu() {
    s_menu.reset(CreatePopupMenu());

    if (s_profileProvider) {
        auto profiles = s_profileProvider();

        AppendMenuA(s_menu.get(), MF_STRING, ID_TRAY_RECONNECT_ALL, "Reconnect all");

        HMENU sub = CreatePopupMenu();
        for (int i = 0; i < Config::isize(profiles); i++) {
            std::string label = (profiles[i].connected ? "Disconnect: " : "Connect: ") + profiles[i].name;
            UINT flags = MF_STRING | (profiles[i].connected ? MF_CHECKED : MF_UNCHECKED);
            AppendMenuA(sub, flags, ID_TRAY_PROFILE_BASE + i, label.c_str());
        }
        AppendMenuA(s_menu.get(), MF_POPUP, reinterpret_cast<UINT_PTR>(sub), "Profiles");

        AppendMenuA(s_menu.get(), MF_SEPARATOR, 0, nullptr);
    }

    if (s_speechProvider) {
        s_speech = s_speechProvider();

        HMENU sub = CreatePopupMenu();
        const int count = Config::isize(s_speech.readers);
        for (int i = 0; i < count; i++) {
            AppendMenuA(sub, MF_STRING, ID_TRAY_READER_BASE + i, s_speech.readers[i].name.c_str());
            if (s_speech.readers[i].id == s_speech.chosenId) {
                CheckMenuRadioItem(sub, ID_TRAY_READER_BASE, ID_TRAY_READER_BASE + i, ID_TRAY_READER_BASE + i,
                                   MF_BYCOMMAND);
            }
        }
        // Direct speech goes to NVDA whatever the list says.
        AppendMenuA(s_menu.get(), MF_POPUP | (s_speech.directNvda ? MF_GRAYED : MF_ENABLED),
                    reinterpret_cast<UINT_PTR>(sub), "Speak through");
        AppendMenuA(s_menu.get(), MF_STRING | (s_speech.directNvda ? MF_CHECKED : MF_UNCHECKED),
                    ID_TRAY_DIRECT_NVDA, "Use direct speech for NVDA");
        AppendMenuA(s_menu.get(), MF_SEPARATOR, 0, nullptr);
    }

    AppendMenuA(s_menu.get(), MF_STRING, ID_TRAY_REINSTALL_HOOK, "Reinstall keyboard hook");
    AppendMenuA(s_menu.get(), MF_SEPARATOR, 0, nullptr);
    AppendMenuA(s_menu.get(), MF_STRING, ID_TRAY_EXIT, "Exit");
}

LRESULT CALLBACK TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TRAYICON:
        if (lParam == WM_RBUTTONUP || lParam == WM_LBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            RebuildMenu();
            TrackPopupMenu(s_menu.get(), TPM_RIGHTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
            PostMessage(hwnd, WM_NULL, 0, 0);
        }
        return 0;

    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        if (id == ID_TRAY_EXIT) {
            DEBUG_INFO("TRAY", "Exit requested from tray menu");
            g_shutdown = true;
            PostQuitMessage(0);
        } else if (id == ID_TRAY_REINSTALL_HOOK) {
            DEBUG_INFO("TRAY", "Reinstall keyboard hook requested from tray menu");
            if (s_reinstallHookCallback) s_reinstallHookCallback();
        } else if (id == ID_TRAY_RECONNECT_ALL) {
            DEBUG_INFO("TRAY", "Reconnect all requested from tray menu");
            if (s_reconnectAllCallback) s_reconnectAllCallback();
        } else if (id == ID_TRAY_DIRECT_NVDA) {
            if (s_directNvdaCallback) s_directNvdaCallback(!s_speech.directNvda);
        } else if (id >= ID_TRAY_READER_BASE && id < ID_TRAY_READER_BASE + s_speech.readers.size()) {
            if (s_readerCallback) s_readerCallback(s_speech.readers[id - ID_TRAY_READER_BASE].id);
        } else if (id >= ID_TRAY_PROFILE_BASE) {
            int profileIdx = static_cast<int>(id - ID_TRAY_PROFILE_BASE);
            DEBUG_INFO_F("TRAY", "Profile toggle requested for index {}", profileIdx);
            if (s_profileToggleCallback) s_profileToggleCallback(profileIdx);
        }
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

bool TrayIcon::Create() {
    WNDCLASSEXA wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = "NVDARemoteCompanionTray";

    if (!RegisterClassExA(&wc)) {
        DEBUG_ERROR("TRAY", "Failed to register window class");
        return false;
    }

    s_hwnd = CreateWindowExA(0, wc.lpszClassName, Config::APP_NAME,
                             0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!s_hwnd) {
        DEBUG_ERROR("TRAY", "Failed to create message window");
        return false;
    }

    s_menu.reset(CreatePopupMenu());

    s_nid.cbSize = sizeof(s_nid);
    s_nid.hWnd = s_hwnd;
    s_nid.uID = 1;
    s_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    s_nid.uCallbackMessage = WM_TRAYICON;
    s_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    strncpy_s(s_nid.szTip, Config::APP_NAME, _TRUNCATE);

    if (!Shell_NotifyIconA(NIM_ADD, &s_nid)) {
        DEBUG_ERROR("TRAY", "Failed to add tray icon");
        DestroyWindow(s_hwnd);
        s_hwnd = nullptr;
        return false;
    }

    DEBUG_INFO("TRAY", "System tray icon created");
    return true;
}

void TrayIcon::Destroy() {
    if (s_nid.hWnd) {
        Shell_NotifyIconA(NIM_DELETE, &s_nid);
        s_nid.hWnd = nullptr;
    }
    s_menu.reset();
    if (s_hwnd) {
        DestroyWindow(s_hwnd);
        s_hwnd = nullptr;
    }
    DEBUG_INFO("TRAY", "System tray icon destroyed");
}

void TrayIcon::SetTooltip(const std::string& text) {
    if (!s_nid.hWnd) return;
    strncpy_s(s_nid.szTip, text.c_str(), _TRUNCATE);
    Shell_NotifyIconA(NIM_MODIFY, &s_nid);
}

#endif
