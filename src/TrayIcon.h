#pragma once
#ifdef _WIN32

#include <windows.h>
#include <shellapi.h>
#include <atomic>
#include <string>
#include <vector>
#include <functional>
#include <memory>

extern std::atomic<bool> g_shutdown;

struct HMenuDeleter {
    using pointer = HMENU;
    void operator()(HMENU h) const noexcept { if (h) DestroyMenu(h); }
};
using UniqueMenu = std::unique_ptr<HMENU, HMenuDeleter>;

struct TrayProfile {
    int id;
    std::string name;
    bool connected;
    bool canConnect;
    bool canDisconnect;  // choosing it ends the connection, or the attempt to make one
};

struct TrayReader {
    std::string id;
    std::string name;
};

struct TraySpeech {
    std::vector<TrayReader> readers;
    std::string chosenId;
    bool directNvda;
};

// Enter on the icon, or a click, shows the program's window. The Applications key or a right click opens its menu.
class TrayIcon {
public:
    // The icon appears as soon as there is a taskbar, and comes back when the taskbar is started again.
    static bool Create();
    static void Destroy();
    static void SetTooltip(const std::string& text);
    static bool IsThere() { return s_added; }

    // Asks the copy of the program that has the icon to show its window. False when there is none that can.
    static bool ShowOtherCopy();

    static void SetShowWindowCallback(std::function<void()> callback);
    static void SetProfileProvider(std::function<std::vector<TrayProfile>()> provider);
    static void SetProfileToggleCallback(std::function<void(int id)> callback);
    static void SetConnectAllCallback(std::function<void()> callback);
    static void SetDisconnectAllCallback(std::function<void()> callback);
    static void SetReconnectAllCallback(std::function<void()> callback);
    static void SetReinstallHookCallback(std::function<void()> callback);
    static void SetSpeechProvider(std::function<TraySpeech()> provider);
    static void SetReaderCallback(std::function<void(const std::string& id)> callback);
    static void SetDirectNvdaCallback(std::function<void(bool direct)> callback);
    static void SetVoiceSettingsCallback(std::function<void()> callback);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void RebuildMenu();
    static void ShowMenu(int x, int y);
    static void AddIcon();

    static HWND s_hwnd;
    static NOTIFYICONDATAW s_nid;
    static std::atomic<bool> s_added;
    static UINT s_taskbarCreated;  // the message that tells every window about a new taskbar
    static UniqueMenu s_menu;

    static std::function<void()>                     s_showWindowCallback;
    static std::function<std::vector<TrayProfile>()> s_profileProvider;
    static std::function<void(int)>                  s_profileToggleCallback;
    static std::function<void()>                     s_connectAllCallback;
    static std::function<void()>                     s_disconnectAllCallback;
    static std::function<void()>                     s_reconnectAllCallback;
    static std::function<void()>                     s_reinstallHookCallback;
    static std::function<TraySpeech()>               s_speechProvider;
    static std::function<void(const std::string&)>   s_readerCallback;
    static std::function<void(bool)>                 s_directNvdaCallback;
    static std::function<void()>                     s_voiceSettingsCallback;
    // As the menu on screen shows them.
    static std::vector<TrayProfile>                  s_profiles;
    static TraySpeech                                s_speech;

    static constexpr const wchar_t* CLASS_NAME  = L"RemoteCompanionTray";
    static constexpr UINT_PTR TRY_AGAIN_TIMER   = 1;
    static constexpr UINT TRY_AGAIN_MS          = 2000;
    static constexpr UINT WM_TRAYICON           = WM_USER + 100;
    static constexpr UINT WM_SHOW_MAIN_WINDOW   = WM_USER + 101;
    static constexpr UINT SHOW_TIMEOUT_MS       = 500;
    static constexpr UINT ID_TRAY_EXIT          = 1001;
    static constexpr UINT ID_TRAY_REINSTALL_HOOK = 1002;
    static constexpr UINT ID_TRAY_RECONNECT_ALL = 1003;
    static constexpr UINT ID_TRAY_DIRECT_NVDA   = 1004;
    static constexpr UINT ID_TRAY_VOICE_SETTINGS = 1005;
    static constexpr UINT ID_TRAY_SHOW_WINDOW   = 1006;
    static constexpr UINT ID_TRAY_CONNECT_ALL   = 1007;
    static constexpr UINT ID_TRAY_DISCONNECT_ALL = 1008;
    static constexpr UINT ID_TRAY_READER_BASE   = 1100;
    static constexpr UINT ID_TRAY_PROFILE_BASE  = 2000;
};

#endif
