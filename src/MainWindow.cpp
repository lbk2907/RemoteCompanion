#ifdef _WIN32

#include "MainWindow.h"
#include "Debug.h"
#include "DialogIds.h"
#include "DialogTools.h"
#include "ProfileDialog.h"
#include "SettingsDialog.h"
#include "ShortcutDialog.h"
#include "TrayIcon.h"
#include <windows.h>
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

    struct Row {
        ProfileStatus profile;
        Cells cells;
    };

    struct Contents {
        ProfileList& profiles;
        MainWindow::Actions actions;
        std::vector<Row> rows{};  // as they are in the list on screen
        bool refreshing = false;
    };

    std::thread g_thread;
    std::atomic<HWND> g_window{nullptr};
    std::mutex g_problemsMutex;
    std::queue<std::string> g_problems;

    HWND List(HWND window) {
        return GetDlgItem(window, IDC_MAIN_LIST);
    }

    void SetFocusTo(HWND window, HWND control) {
        SendMessageW(window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(control), TRUE);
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

    void UpdateButtons(HWND window, const Contents& contents) {
        const auto selected = Selected(window, contents);
        const bool canChange = selected && selected->state != ProfileState::Deleting;
        const std::pair<int, bool> buttons[] = {
            {IDC_MAIN_CONNECT, selected && selected->state == ProfileState::NotConnected},
            {IDC_MAIN_DISCONNECT, selected && selected->CanDisconnect()},
            {IDC_MAIN_EDIT, canChange},
            {IDC_MAIN_DELETE, canChange},
        };
        const HWND focus = GetFocus();
        const HWND next = contents.rows.empty() ? GetDlgItem(window, IDC_MAIN_ADD) : List(window);
        if (contents.rows.empty() && focus == List(window)) SetFocusTo(window, next);
        for (const auto& [id, enabled] : buttons) {
            const HWND button = GetDlgItem(window, id);
            // A button that is switched off while it has the focus would leave the keyboard nowhere.
            if (!enabled && focus == button) SetFocusTo(window, next);
            EnableWindow(button, enabled);
        }
    }

    // Changes only what is different, so that a screen reader reads that and nothing else.
    void Refresh(HWND window, Contents& contents) {
        const auto profiles = contents.profiles.GetStatus();
        auto& rows = contents.rows;
        const int selected = SelectedRow(window);
        contents.refreshing = true;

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
        contents.refreshing = false;
        DialogTools::SetText(window, IDC_MAIN_LABEL, rows.empty() ? "There are no &connections yet. Choose Add."
                                                                  : "&Connections:");
        UpdateButtons(window, contents);
    }

    void Add(HWND window, Contents& contents) {
        const auto added = ProfileDialog::Show(window, "Add a connection", {},
                                               ShortcutDialog::UsedShortcuts(contents.profiles.GetSettings()));
        if (!added) return;
        const int id = contents.profiles.Add(*added);
        if (added->autoConnect) contents.profiles.StartConnecting(id, MainWindow::ShowConnectionFailure);
        Refresh(window, contents);
        for (int row = 0; row < Config::isize(contents.rows); row++) {
            if (contents.rows[row].profile.id == id) Select(window, row);
        }
        SetFocusTo(window, List(window));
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

    void Toggle(Contents& contents, const ProfileStatus& profile) {
        if (profile.CanDisconnect()) contents.profiles.StartDisconnecting(profile.id);
        else if (profile.state == ProfileState::NotConnected) {
            contents.profiles.StartConnecting(profile.id, MainWindow::ShowConnectionFailure);
        }
    }

    void RunCommand(HWND window, Contents& contents, int command) {
        switch (command) {
        case IDC_MAIN_ADD:
            Add(window, contents);
            return;
        case IDC_MAIN_SETTINGS:
            SettingsDialog::Show(window, contents.profiles, contents.actions.openVoiceSettings);
            return;
        case IDC_MAIN_MINIMIZE:
        case IDCANCEL:  // Escape
            Hide(window);
            return;
        case IDC_MAIN_EXIT:
            contents.actions.exit();
            return;
        }

        const auto selected = Selected(window, contents);
        if (!selected) return;
        const ProfileStatus profile = *selected;  // the list goes on changing while a window is open
        switch (command) {
        case IDC_MAIN_CONNECT:
        case IDC_MAIN_DISCONNECT:
            Toggle(contents, profile);
            break;
        case IDOK:  // Enter
            if (GetFocus() == List(window)) Toggle(contents, profile);
            break;
        case IDC_MAIN_EDIT:
            Edit(window, contents, profile);
            break;
        case IDC_MAIN_DELETE:
            Delete(window, contents, profile);
            break;
        }
    }

    void HandleList(HWND window, Contents& contents, const NMHDR& notification) {
        switch (notification.code) {
        case LVN_ITEMCHANGED:
            if (!contents.refreshing) UpdateButtons(window, contents);
            break;
        case LVN_KEYDOWN:
            if (reinterpret_cast<const NMLVKEYDOWN&>(notification).wVKey == VK_DELETE &&
                IsWindowEnabled(GetDlgItem(window, IDC_MAIN_DELETE))) {
                PostMessageW(window, WM_COMMAND, IDC_MAIN_DELETE, 0);
            }
            break;
        case NM_DBLCLK:
            if (const auto selected = Selected(window, contents)) Toggle(contents, *selected);
            break;
        }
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
        Refresh(window, contents);
        SetFocus(contents.rows.empty() ? GetDlgItem(window, IDC_MAIN_ADD) : list);
    }

    // In front of everything else, and with the focus on the list when it was not on screen.
    void ShowInFront(HWND window, const Contents& contents) {
        const bool wasHidden = !IsWindowVisible(window) || IsIconic(window);
        ShowWindow(window, SW_SHOW);
        if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(GetLastActivePopup(window));
        if (wasHidden && IsWindowEnabled(window)) {
            SetFocusTo(window, contents.rows.empty() ? GetDlgItem(window, IDC_MAIN_ADD) : List(window));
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

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED && TrayIcon::IsThere()) ShowWindow(window, SW_HIDE);
            return FALSE;

        case WM_CLOSE:
            Hide(window);
            return TRUE;

        case WM_SHOW:
            ShowInFront(window, *contents);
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

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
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
    ShowProblem("Failed to connect to " + name + ": " + problem + ".");
}

#endif
