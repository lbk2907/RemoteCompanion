#ifdef _WIN32

#include "MainWindow.h"
#include "Audio.h"
#include "Debug.h"
#include "DialogIds.h"
#include "DialogTools.h"
#include "ProfileDialog.h"
#include "ShortcutDialog.h"
#include "ShortcutListDialog.h"
#include "Speech.h"
#include "TrayIcon.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <initguid.h>  // makes the next one define PROPID_ACC_ROLE
#include <oleacc.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <future>
#include <iterator>
#include <mutex>
#include <optional>
#include <queue>
#include <thread>
#include <vector>

namespace {
    constexpr const wchar_t* CLASS_NAME = L"RemoteCompanionWindow";  // also in Dialogs.rc

    constexpr UINT WM_SHOW = WM_APP + 1;
    constexpr UINT WM_REFRESH = WM_APP + 2;
    constexpr UINT WM_PROBLEM = WM_APP + 3;
    constexpr UINT WM_END = WM_APP + 4;

    struct Column {
        const char* title;
        int width;  // in dialog units
    };
    constexpr Column COLUMNS[] = {{"Name", 90}, {"Status", 150}, {"Shortcut", 80}};
    using Cells = std::array<std::string, std::size(COLUMNS)>;

    // Places in the menu bar and in its Options.
    constexpr int OPTIONS_MENU = 1;
    constexpr int SPEAK_THROUGH_MENU = 0;

    struct Row {
        ProfileStatus profile;
        Cells cells;
    };

    struct Contents {
        ProfileList& profiles;
        MainWindow::Actions actions;
        std::vector<Row> rows{};  // as they are in the list on screen
    };

    std::thread g_thread;
    std::atomic<HWND> g_window{nullptr};
    std::mutex g_problemsMutex;
    std::queue<std::string> g_problems;

    HWND List(HWND window) {
        return GetDlgItem(window, IDC_MAIN_LIST);
    }

    // Into the system tray. Without an icon there the window goes to the taskbar, where the user can find it.
    void Hide(HWND window) {
        ShowWindow(window, TrayIcon::IsThere() ? SW_HIDE : SW_MINIMIZE);
    }

    std::string StatusText(const ProfileStatus& p) {
        const std::string why = p.problem.empty() ? "" : ": " + p.problem;
        std::string text;
        switch (p.state) {
        case ProfileState::Connected:     text = "Connected"; break;
        case ProfileState::Connecting:    text = "Connecting"; break;
        case ProfileState::Disconnecting: text = "Disconnecting"; break;
        case ProfileState::Deleting:      text = "Deleting"; break;
        case ProfileState::Retrying:      text = "Trying again" + why; break;
        case ProfileState::NotConnected:  text = "Not connected" + why; break;
        }
        return p.unsaved ? text + ", not saved" : text;
    }

    int SelectedRow(HWND window) {
        return static_cast<int>(SendMessageW(List(window), LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED));
    }

    const ProfileStatus* Selected(HWND window, const Contents& contents) {
        const int row = SelectedRow(window);
        return row >= 0 && row < Config::isize(contents.rows) ? &contents.rows[row].profile : nullptr;
    }

    void Select(HWND window, int row) {
        LVITEMW item = {};
        item.state = item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(List(window), LVM_SETITEMSTATE, row, reinterpret_cast<LPARAM>(&item));
        SendMessageW(List(window), LVM_ENSUREVISIBLE, row, FALSE);
    }

    // Whether a command of the menu of a connection can be used on the one in this row now.
    bool IsPossible(int command, const Contents& contents, int row) {
        const auto& profile = contents.rows[row].profile;
        switch (command) {
        case IDM_CONNECT:     return profile.state == ProfileState::NotConnected;
        case IDM_DISCONNECT:  return profile.CanDisconnect();
        case IDM_MOVE_UP:
        case IDM_MOVE_TOP:    return row > 0;
        case IDM_MOVE_DOWN:
        case IDM_MOVE_BOTTOM: return row + 1 < Config::isize(contents.rows);
        default:              return profile.state != ProfileState::Deleting;
        }
    }

    HMENU OptionsMenu(HWND window) {
        return GetSubMenu(GetMenu(window), OPTIONS_MENU);
    }

    // Speak through, with what this system can speak through.
    void AddReaders(HWND window) {
        const HMENU menu = CreatePopupMenu();
        UINT id = IDM_READER_BASE;
        for (const auto& reader : Speech::Readers()) {
            AppendMenuW(menu, MF_STRING, id++, WideText::FromUtf8(reader.name).c_str());
        }
        InsertMenuW(OptionsMenu(window), SPEAK_THROUGH_MENU, MF_BYPOSITION | MF_POPUP,
                    reinterpret_cast<UINT_PTR>(menu), L"Speak &through");
    }

    // The menu bar as things are now, just before it is shown.
    void UpdateMenu(HWND window, const Contents& contents) {
        const HMENU menu = GetMenu(window);
        const auto& rows = contents.rows;
        const auto enable = [menu](UINT item, bool enabled) {
            EnableMenuItem(menu, item, enabled ? MF_ENABLED : MF_GRAYED);
        };
        const auto tick = [menu](UINT item, bool on) { CheckMenuItem(menu, item, on ? MF_CHECKED : MF_UNCHECKED); };

        enable(IDM_CONNECT_ALL, std::any_of(rows.begin(), rows.end(),
                                            [](const Row& row) { return row.profile.CanConnect(); }));
        const bool canDisconnect = std::any_of(rows.begin(), rows.end(),
                                               [](const Row& row) { return row.profile.CanDisconnect(); });
        enable(IDM_DISCONNECT_ALL, canDisconnect);
        enable(IDM_RECONNECT_ALL, canDisconnect);

        const bool direct = Speech::IsDirectNvda();
        tick(IDM_DIRECT_NVDA, direct);
        tick(IDM_SOUNDS, Audio::IsEnabled());
        tick(IDM_START_MINIMIZED, contents.profiles.GetSettings().background.value_or(false));

        // Direct speech goes to NVDA whatever is chosen here.
        EnableMenuItem(OptionsMenu(window), SPEAK_THROUGH_MENU, MF_BYPOSITION | (direct ? MF_GRAYED : MF_ENABLED));
        const auto& readers = Speech::Readers();
        const std::string chosen = Speech::GetReader();
        const UINT last = IDM_READER_BASE + static_cast<UINT>(readers.size()) - 1;
        for (UINT id = IDM_READER_BASE; id <= last; id++) {
            if (chosen != readers[id - IDM_READER_BASE].id) continue;
            CheckMenuRadioItem(menu, IDM_READER_BASE, last, id, MF_BYCOMMAND);
        }
    }

    // Changes only what is different, so that a screen reader reads that and nothing else.
    void Refresh(HWND window, Contents& contents) {
        const auto profiles = contents.profiles.GetStatus();
        auto& rows = contents.rows;
        const int selected = SelectedRow(window);

        for (int row = Config::isize(rows) - 1; row >= 0; row--) {
            const int id = rows[row].profile.id;
            if (std::any_of(profiles.begin(), profiles.end(), [id](const auto& p) { return p.id == id; })) continue;
            SendMessageW(List(window), LVM_DELETEITEM, row, 0);
            rows.erase(rows.begin() + row);
        }

        // The ones that are left have kept their order, and new ones come after them.
        for (int row = 0; row < Config::isize(profiles); row++) {
            const auto& p = profiles[row];
            if (row == Config::isize(rows)) {
                LVITEMW item = {};
                item.iItem = row;
                SendMessageW(List(window), LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item));
                rows.push_back({p, {}});
            }
            const Cells cells = {p.config.name, StatusText(p),
                                 p.config.shortcut.empty() ? "" : ShortcutDialog::Shown(p.config.shortcut)};
            for (int column = 0; column < Config::isize(cells); column++) {
                if (cells[column] == rows[row].cells[column]) continue;
                std::wstring text = WideText::FromUtf8(cells[column]);
                LVITEMW item = {};
                item.iSubItem = column;
                item.pszText = text.data();
                SendMessageW(List(window), LVM_SETITEMTEXTW, row, reinterpret_cast<LPARAM>(&item));
            }
            rows[row] = {p, cells};
        }

        if (!rows.empty() && SelectedRow(window) < 0) {
            Select(window, std::clamp(selected, 0, Config::isize(rows) - 1));
        }
        DialogTools::SetText(window, IDC_MAIN_LABEL,
                             rows.empty() ? "There are no connections yet. Press Control+N to add one."
                                          : "Connections:");
        // Windows says nothing to a screen reader when the last one goes: the list itself has the focus from then on.
        if (rows.empty() && selected >= 0 && GetFocus() == List(window)) {
            NotifyWinEvent(EVENT_OBJECT_FOCUS, List(window), OBJID_CLIENT, CHILDID_SELF);
        }
    }

    void SelectConnection(HWND window, const Contents& contents, int id) {
        for (int row = 0; row < Config::isize(contents.rows); row++) {
            if (contents.rows[row].profile.id == id) Select(window, row);
        }
    }

    void Add(HWND window, Contents& contents) {
        const auto added = ProfileDialog::Show(window, "Add a connection", {},
                                               ShortcutDialog::UsedShortcuts(contents.profiles.GetSettings()));
        if (!added) return;
        const int id = contents.profiles.Add(*added);
        if (added->autoConnect) contents.profiles.StartConnecting(id, MainWindow::ShowConnectionFailure);
        Refresh(window, contents);
        SelectConnection(window, contents, id);
    }

    void Edit(HWND window, Contents& contents, const ProfileStatus& profile) {
        auto settings = contents.profiles.GetSettings();
        std::erase_if(settings.profiles, [&](const ProfileConfig& p) { return p.name == profile.config.name; });
        const auto changed = ProfileDialog::Show(window, "Edit " + profile.config.name, profile.config,
                                                 ShortcutDialog::UsedShortcuts(settings));
        if (!changed) return;
        const bool otherServer = contents.profiles.Edit(profile.id, *changed);
        if (profile.unsaved) contents.profiles.Keep(profile.id, changed->name);
        if (otherServer && (profile.CanDisconnect() || changed->autoConnect)) {
            contents.profiles.StartDisconnecting(profile.id);
            contents.profiles.StartConnecting(profile.id, MainWindow::ShowConnectionFailure);
        }
    }

    void Delete(HWND window, Contents& contents, const ProfileStatus& profile) {
        const int answer = DialogTools::ShowMessage(window, "Delete the connection " + profile.config.name + "?",
                                                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (answer == IDYES) contents.profiles.StartDeleting(profile.id);
    }

    void Move(HWND window, Contents& contents, const ProfileStatus& profile, int step) {
        const int row = std::clamp(SelectedRow(window) + step, 0, Config::isize(contents.rows) - 1);
        if (!contents.profiles.Move(profile.id, step)) return;
        // Its new place is selected before the rows change. A screen reader then reads this connection there, and not
        // the one that comes to its old place.
        Select(window, row);
        Refresh(window, contents);
        SelectConnection(window, contents, profile.id);
    }

    void Toggle(Contents& contents, const ProfileStatus& profile) {
        if (profile.CanDisconnect()) contents.profiles.StartDisconnecting(profile.id);
        else if (profile.state == ProfileState::NotConnected) {
            contents.profiles.StartConnecting(profile.id, MainWindow::ShowConnectionFailure);
        }
    }

    void ShowAbout(HWND window) {
        std::string version = APP_VERSION;
        // Speech reads the dash as "minus".
        if (const auto dash = version.find('-'); dash != std::string::npos) version.replace(dash, 1, ", build ");
        DialogTools::ShowMessage(window, std::string(Config::APP_NAME) + "\nVersion " + version +
                                 "\n\nA modified copy of NVDARemoteCompanion by Beka Gozalishvili (gozaltech).",
                                 MB_OK | MB_ICONINFORMATION);
    }

    // The menu bar. False for a command that is not in it.
    bool RunMenuCommand(HWND window, Contents& contents, int command) {
        auto& profiles = contents.profiles;
        switch (command) {
        case IDM_ADD:
            Add(window, contents);
            return true;
        case IDM_CONNECT_ALL:
        case IDM_CONNECT_ALL_KEY:
            contents.actions.connectAll();
            return true;
        case IDM_DISCONNECT_ALL:
        case IDM_DISCONNECT_ALL_KEY:
            contents.actions.disconnectAll();
            return true;
        case IDM_RECONNECT_ALL:
        case IDM_RECONNECT_ALL_KEY:
            contents.actions.reconnectAll();
            return true;
        case IDM_REINSTALL_HOOK:
            contents.actions.reinstallHook();
            return true;
        case IDM_MINIMIZE:
        case IDCANCEL:  // Escape
            Hide(window);
            return true;
        case IDM_EXIT:
            contents.actions.exit();
            return true;

        case IDM_DIRECT_NVDA:
            profiles.SetDirectNvda(!Speech::IsDirectNvda());
            return true;
        case IDM_VOICE:
            contents.actions.openVoiceSettings();
            return true;
        case IDM_SOUNDS: {
            const bool on = !Audio::IsEnabled();
            Audio::SetEnabled(on);
            profiles.ChangeSettings([on](ConfigFileData& settings) { settings.audio = on; });
            return true;
        }
        case IDM_START_MINIMIZED:
            profiles.ChangeSettings([](ConfigFileData& settings) {
                settings.background = !settings.background.value_or(false);
            });
            return true;
        case IDM_SHORTCUTS:
            ShortcutListDialog::Show(window, profiles);
            return true;

        case IDM_ABOUT:
            ShowAbout(window);
            return true;
        }

        const auto& readers = Speech::Readers();
        const int reader = command - IDM_READER_BASE;
        if (reader < 0 || reader >= Config::isize(readers)) return false;
        profiles.SetSpeechReader(readers[reader].id);
        return true;
    }

    void RunCommand(HWND window, Contents& contents, int command) {
        if (RunMenuCommand(window, contents, command)) return;
        const auto selected = Selected(window, contents);
        // Its key does not know what is possible, and a menu that was open longer may not know it any more.
        if (!selected || !IsPossible(command, contents, SelectedRow(window))) return;
        const ProfileStatus profile = *selected;  // the list goes on changing while a window is open
        switch (command) {
        case IDM_CONNECT:
        case IDM_DISCONNECT:
        case IDOK:  // Enter
            Toggle(contents, profile);
            break;
        case IDM_EDIT:
            Edit(window, contents, profile);
            break;
        case IDM_MOVE_UP:
            Move(window, contents, profile, -1);
            break;
        case IDM_MOVE_DOWN:
            Move(window, contents, profile, 1);
            break;
        case IDM_MOVE_TOP:
            Move(window, contents, profile, -Config::isize(contents.rows));
            break;
        case IDM_MOVE_BOTTOM:
            Move(window, contents, profile, Config::isize(contents.rows));
            break;
        case IDM_DELETE:
            Delete(window, contents, profile);
            break;
        }
    }

    void HandleList(HWND window, Contents& contents, const NMHDR& notification) {
        switch (notification.code) {
        case LVN_KEYDOWN:
            if (reinterpret_cast<const NMLVKEYDOWN&>(notification).wVKey == VK_DELETE) {
                PostMessageW(window, WM_COMMAND, IDM_DELETE, 0);
            }
            break;
        case NM_DBLCLK:
            if (const auto selected = Selected(window, contents)) Toggle(contents, *selected);
            break;
        }
    }

    // Where the menu of the selected connection opens when no mouse asked for it: below its name.
    POINT BelowSelected(HWND window) {
        RECT name = {};
        name.left = LVIR_LABEL;
        SendMessageW(List(window), LVM_GETITEMRECT, std::max(SelectedRow(window), 0), reinterpret_cast<LPARAM>(&name));
        POINT place = {name.left, name.bottom};
        ClientToScreen(List(window), &place);
        return place;
    }

    void ShowConnectionMenu(HWND window, const Contents& contents, POINT place) {
        const UniqueMenu menu(CreatePopupMenu());
        if (const auto selected = Selected(window, contents)) {
            const auto add = [&](int command, const wchar_t* text) {
                const bool possible = IsPossible(command, contents, SelectedRow(window));
                AppendMenuW(menu.get(), possible ? MF_ENABLED : MF_GRAYED, command, text);
            };
            if (selected->CanDisconnect()) add(IDM_DISCONNECT, L"&Disconnect\tEnter");
            else add(IDM_CONNECT, L"&Connect\tEnter");
            add(IDM_EDIT, L"&Edit...\tCtrl+E");
            add(IDM_MOVE_UP, L"Move &up\tCtrl+Up");
            add(IDM_MOVE_DOWN, L"Move do&wn\tCtrl+Down");
            add(IDM_MOVE_TOP, L"Move to the &top\tCtrl+Home");
            add(IDM_MOVE_BOTTOM, L"Move to the &bottom\tCtrl+End");
            add(IDM_DELETE, L"De&lete\tDel");
            SetMenuDefaultItem(menu.get(), 0, TRUE);
        } else {
            // There is no connection yet: a menu that does not open would tell a screen reader user nothing.
            AppendMenuW(menu.get(), MF_STRING, IDM_ADD, L"&Add a connection...\tCtrl+N");
        }
        TrackPopupMenu(menu.get(), TPM_RIGHTBUTTON, place.x, place.y, 0, window, nullptr);
    }

    std::optional<std::string> TakeProblem() {
        std::lock_guard<std::mutex> lock(g_problemsMutex);
        if (g_problems.empty()) return std::nullopt;
        std::string problem = std::move(g_problems.front());
        g_problems.pop();
        return problem;
    }

    void ShowProblems(HWND window) {
        static bool showing = false;  // the message box below also lets the next request in here
        if (showing) return;
        showing = true;
        while (const auto problem = TakeProblem()) {
            const HWND owner = IsWindowVisible(window) ? GetLastActivePopup(window) : nullptr;
            DialogTools::ShowMessage(owner, *problem, MB_OK | MB_ICONWARNING | (owner ? 0 : MB_SETFOREGROUND));
        }
        showing = false;
    }

    void Prepare(HWND window, Contents& contents) {
        const HWND list = List(window);
        SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
        for (int i = 0; i < static_cast<int>(std::size(COLUMNS)); i++) {
            RECT size = {0, 0, COLUMNS[i].width, 0};
            MapDialogRect(window, &size);
            std::wstring title = WideText::FromUtf8(COLUMNS[i].title);
            LVCOLUMNW column = {};
            column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            column.pszText = title.data();
            column.cx = size.right;
            column.iSubItem = i;
            SendMessageW(list, LVM_INSERTCOLUMNW, i, reinterpret_cast<LPARAM>(&column));
        }
        AddReaders(window);
        Refresh(window, contents);
        SetFocus(list);
    }

    // In front of everything else, and with the focus on the list when it was not on screen.
    void ShowInFront(HWND window) {
        const bool wasHidden = !IsWindowVisible(window) || IsIconic(window);
        ShowWindow(window, SW_SHOW);
        if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(GetLastActivePopup(window));
        if (wasHidden && IsWindowEnabled(window)) {
            SendMessageW(window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(List(window)), TRUE);
        }
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        const auto contents = DialogTools::Contents<Contents>(window, message, lParam);
        if (!contents) return FALSE;

        switch (message) {
        case WM_INITDIALOG:
            Prepare(window, *contents);
            return FALSE;

        case WM_COMMAND:
            RunCommand(window, *contents, LOWORD(wParam));
            return TRUE;

        case WM_NOTIFY:
            if (wParam == IDC_MAIN_LIST) HandleList(window, *contents, *reinterpret_cast<const NMHDR*>(lParam));
            return FALSE;

        case WM_INITMENU:
            if (reinterpret_cast<HMENU>(wParam) == GetMenu(window)) UpdateMenu(window, *contents);
            return TRUE;

        case WM_CONTEXTMENU: {
            if (reinterpret_cast<HWND>(wParam) != List(window)) return FALSE;
            const POINT mouse = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool byKeyboard = mouse.x == -1 && mouse.y == -1;
            ShowConnectionMenu(window, *contents, byKeyboard ? BelowSelected(window) : mouse);
            return TRUE;
        }

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED && TrayIcon::IsThere()) ShowWindow(window, SW_HIDE);
            return FALSE;

        case WM_CLOSE:
            contents->actions.exit();
            return TRUE;

        case WM_SHOW:
            ShowInFront(window);
            return TRUE;

        case WM_REFRESH:
            Refresh(window, *contents);
            return TRUE;

        case WM_PROBLEM:
            ShowProblems(window);
            return TRUE;

        case WM_END:
            // Also ends the windows that are open in front of this one, as if they were cancelled.
            PostQuitMessage(0);
            return TRUE;
        }
        return FALSE;
    }

    void RegisterWindowClass() {
        WNDCLASSEXW wc = {sizeof(wc)};
        wc.lpfnWndProc = DefDlgProcW;  // for Tab, Enter and Escape
        wc.cbWndExtra = DLGWINDOWEXTRA;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = CLASS_NAME;
        RegisterClassExW(&wc);
    }

    // Whatever its class is, Windows tells screen readers that a window from Dialogs.rc is a dialog. They then say so,
    // and read every text in it when it opens. While this exists, Windows calls it a plain window.
    class PlainWindowRole {
    public:
        explicit PlainWindowRole(HWND window) : m_window(window) {
            if (FAILED(CoCreateInstance(__uuidof(CAccPropServices), nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&m_properties)))) {
                return;
            }
            VARIANT role = {};
            role.vt = VT_I4;
            role.lVal = ROLE_SYSTEM_CLIENT;
            m_properties->SetHwndProp(m_window, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, PROPID_ACC_ROLE, role);
        }

        ~PlainWindowRole() {
            if (!m_properties) return;
            MSAAPROPID role = PROPID_ACC_ROLE;
            m_properties->ClearHwndProps(m_window, static_cast<DWORD>(OBJID_CLIENT), CHILDID_SELF, &role, 1);
        }

        PlainWindowRole(const PlainWindowRole&) = delete;
        PlainWindowRole& operator=(const PlainWindowRole&) = delete;

    private:
        HWND m_window;
        Microsoft::WRL::ComPtr<IAccPropServices> m_properties;
    };

    void RunMessages(HWND window, bool visible) {
        const PlainWindowRole role(window);
        // The way a Windows shortcut asks for, which can be minimized.
        if (visible) ShowWindow(window, SW_SHOWDEFAULT);

        const HACCEL keys = LoadAcceleratorsW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_MAIN_KEYS));
        constexpr LPARAM IS_REPEAT = 1 << 30;
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            // Holding a key down does no more than pressing it once, but goes on moving a connection.
            const bool isArrow = message.wParam == VK_UP || message.wParam == VK_DOWN;
            const bool held = message.message == WM_KEYDOWN && (message.lParam & IS_REPEAT) && !isArrow;
            const bool isOurs = message.hwnd == window || IsChild(window, message.hwnd);
            if (isOurs && !held && TranslateAcceleratorW(window, keys, &message)) continue;
            if (IsDialogMessageW(window, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        g_window = nullptr;
    }

    void Run(Contents contents, bool visible, std::promise<void> ready) {
        const bool haveCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        const INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&controls);
        RegisterWindowClass();

        const HWND window = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_MAIN), nullptr,
                                               Procedure, reinterpret_cast<LPARAM>(&contents));
        if (!window) DEBUG_ERROR_F("WINDOW", "The window could not be made: error {}", GetLastError());
        g_window = window;
        ready.set_value();
        if (window) {
            RunMessages(window, visible);
            DestroyWindow(window);
        }
        if (haveCom) CoUninitialize();
    }

    void Post(UINT message) {
        if (const HWND window = g_window) PostMessageW(window, message, 0, 0);
    }
}

void MainWindow::Start(ProfileList& profiles, Actions actions, bool visible) {
    std::promise<void> ready;
    auto isReady = ready.get_future();
    g_thread = std::thread(Run, Contents{profiles, std::move(actions)}, visible, std::move(ready));
    isReady.wait();
}

void MainWindow::Close() {
    Post(WM_END);
    if (g_thread.joinable()) g_thread.join();
}

void MainWindow::Show() {
    Post(WM_SHOW);
}

void MainWindow::Refresh() {
    Post(WM_REFRESH);
}

void MainWindow::ShowProblem(const std::string& text) {
    {
        std::lock_guard<std::mutex> lock(g_problemsMutex);
        g_problems.push(text);
    }
    Post(WM_PROBLEM);
}

void MainWindow::ShowConnectionFailure(const std::string& name, const std::string& problem) {
    ShowProblem(ProfileList::FailureText(name, problem));
}

#endif
