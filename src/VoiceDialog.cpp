#ifdef _WIN32

#include "VoiceDialog.h"
#include "DialogIds.h"
#include "Debug.h"
#include "Speech.h"
#include "WideText.h"
#include <windows.h>
#include <commctrl.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace {
    constexpr int SYSTEM_VOICE = 0;  // its place in the list, before all the others

    std::mutex g_mutex;  // for g_thread
    std::thread g_thread;
    std::atomic<bool> g_open{false};
    std::atomic<bool> g_closing{false};
    std::atomic<HWND> g_window{nullptr};

    struct Contents {
        Speech::Voices voices;
        VoiceSettings settings;
        bool accepted = false;
    };

    void SetNumber(HWND window, int upDown, int lowest, int highest, int step, int value) {
        SendDlgItemMessageW(window, upDown, UDM_SETRANGE32, lowest, highest);
        UDACCEL accel = {0, static_cast<UINT>(step)};
        SendDlgItemMessageW(window, upDown, UDM_SETACCEL, 1, reinterpret_cast<LPARAM>(&accel));
        SendDlgItemMessageW(window, upDown, UDM_SETPOS32, 0, value);
    }

    // As it is typed. What is no number leaves the setting as it was.
    void ReadNumber(HWND window, int edit, int& value) {
        BOOL isNumber = FALSE;
        const int typed = static_cast<int>(GetDlgItemInt(window, edit, &isNumber, TRUE));
        if (isNumber) value = typed;
    }

    VoiceSettings ReadSettings(HWND window, const Contents& contents) {
        VoiceSettings settings = contents.settings;
        const LRESULT chosen = SendDlgItemMessageW(window, IDC_VOICE_NAME, CB_GETCURSEL, 0, 0);
        const auto index = static_cast<size_t>(chosen - SYSTEM_VOICE - 1);
        if (chosen == SYSTEM_VOICE) settings.name.clear();
        else if (index < contents.voices.names.size()) settings.name = contents.voices.names[index];
        ReadNumber(window, IDC_VOICE_SPEED, settings.speed);
        ReadNumber(window, IDC_VOICE_PITCH, settings.pitch);
        ReadNumber(window, IDC_VOICE_VOLUME, settings.volume);
        settings.KeepInRange();
        return settings;
    }

    void Fill(HWND window, const Contents& contents) {
        const auto& [voices, settings, accepted] = contents;
        const std::string about = voices.system.empty()
            ? "This computer has no voices the program can use."
            : "These are for " + voices.system + ", which speaks when no screen reader is running, or when it is "
              "chosen in Speak through.";
        SetDlgItemTextW(window, IDC_VOICE_ABOUT, WideText::FromUtf8(about).c_str());

        const auto add = [window](const std::wstring& name) {
            return SendDlgItemMessageW(window, IDC_VOICE_NAME, CB_ADDSTRING, 0,
                                       reinterpret_cast<LPARAM>(name.c_str()));
        };
        add(L"Default (the one the system uses)");
        LRESULT chosen = SYSTEM_VOICE;
        for (const auto& name : voices.names) {
            const LRESULT place = add(WideText::FromUtf8(name));
            if (name == settings.name) chosen = place;
        }
        SendDlgItemMessageW(window, IDC_VOICE_NAME, CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);

        SetNumber(window, IDC_VOICE_SPEED_UD, VoiceSettings::LOWEST, VoiceSettings::HIGHEST, 1, settings.speed);
        SetNumber(window, IDC_VOICE_PITCH_UD, VoiceSettings::LOWEST, VoiceSettings::HIGHEST, 1, settings.pitch);
        SetNumber(window, IDC_VOICE_VOLUME_UD, 0, VoiceSettings::LOUDEST, 5, settings.volume);
        EnableWindow(GetDlgItem(window, IDC_VOICE_TRY), !voices.system.empty());
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        auto contents = reinterpret_cast<Contents*>(GetWindowLongPtrW(window, DWLP_USER));
        switch (message) {
        case WM_INITDIALOG:
            SetWindowLongPtrW(window, DWLP_USER, lParam);
            Fill(window, *reinterpret_cast<Contents*>(lParam));
            g_window = window;
            if (g_closing) PostMessageW(window, WM_CLOSE, 0, 0);
            SetForegroundWindow(window);
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
            case IDC_VOICE_TRY:
                Speech::TryVoice(ReadSettings(window, *contents));
                return TRUE;
            case IDOK:
                contents->settings = ReadSettings(window, *contents);
                contents->accepted = true;
                EndDialog(window, IDOK);
                return TRUE;
            case IDCANCEL:
                EndDialog(window, IDCANCEL);
                return TRUE;
            }
            return FALSE;

        case WM_CLOSE:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }

    void Run(const std::function<void(const VoiceSettings&)>& onOk) {
        const INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_UPDOWN_CLASS};
        InitCommonControlsEx(&controls);

        Contents contents;
        contents.voices = Speech::GetVoices();
        contents.settings = Speech::GetVoice();
        const INT_PTR result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_VOICE), nullptr,
                                               Procedure, reinterpret_cast<LPARAM>(&contents));
        g_window = nullptr;
        if (result == -1) DEBUG_ERROR_F("TRAY", "The voice settings could not be shown: error {}", GetLastError());

        if (contents.accepted) onOk(contents.settings);
        else Speech::SetVoice(Speech::GetVoice());  // ends what Listen started
    }
}

void VoiceDialog::Open(std::function<void(const VoiceSettings&)> onOk) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_open) {
        if (const HWND window = g_window) SetForegroundWindow(window);
        return;
    }
    if (g_thread.joinable()) g_thread.join();
    g_open = true;
    g_thread = std::thread([onOk = std::move(onOk)] {
        Run(onOk);
        g_open = false;
    });
}

void VoiceDialog::Close() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_closing = true;
    if (const HWND window = g_window) PostMessageW(window, WM_CLOSE, 0, 0);
    if (g_thread.joinable()) g_thread.join();
    g_closing = false;
}

#endif
