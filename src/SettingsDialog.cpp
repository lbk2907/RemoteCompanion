#ifdef _WIN32

#include "SettingsDialog.h"
#include "Audio.h"
#include "DialogTools.h"
#include "ShortcutDialog.h"
#include "Speech.h"

namespace {
    struct Contents {
        ProfileList& profiles;
        const std::function<void()>& openVoiceSettings;
        ConfigFileData settings;
    };

    void ShowShortcut(HWND window, const ShortcutDialog::GlobalShortcut& s, const ConfigFileData& settings) {
        const std::string shortcut = (settings.*s.setting).value_or(s.preset);
        DialogTools::SetText(window, s.button, std::string(s.what) + ": " + ShortcutDialog::Shown(shortcut));
    }

    // Direct speech goes to NVDA whatever the list says.
    void UpdateReaders(HWND window) {
        EnableWindow(GetDlgItem(window, IDC_SETTINGS_READER), !DialogTools::IsChecked(window, IDC_SETTINGS_DIRECT));
    }

    void Fill(HWND window, const ConfigFileData& settings) {
        const std::string chosen = Speech::GetReader();
        for (const auto& reader : Speech::Readers()) {
            const LRESULT place = SendDlgItemMessageW(window, IDC_SETTINGS_READER, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(WideText::FromUtf8(reader.name).c_str()));
            if (chosen == reader.id) SendDlgItemMessageW(window, IDC_SETTINGS_READER, CB_SETCURSEL, place, 0);
        }
        DialogTools::SetChecked(window, IDC_SETTINGS_DIRECT, Speech::IsDirectNvda());
        DialogTools::SetChecked(window, IDC_SETTINGS_AUDIO, settings.audio.value_or(true));
        DialogTools::SetChecked(window, IDC_SETTINGS_MINIMIZED, settings.background.value_or(false));
        UpdateReaders(window);
        for (const auto& s : ShortcutDialog::GLOBAL_SHORTCUTS) ShowShortcut(window, s, settings);
    }

    // Only what the user changed: an option on the command line can have set something else for now.
    void Apply(HWND window, const Contents& contents) {
        const auto& readers = Speech::Readers();
        const auto place = static_cast<size_t>(SendDlgItemMessageW(window, IDC_SETTINGS_READER, CB_GETCURSEL, 0, 0));
        if (place < readers.size() && Speech::GetReader() != readers[place].id) {
            contents.profiles.SetSpeechReader(readers[place].id);
        }
        const bool direct = DialogTools::IsChecked(window, IDC_SETTINGS_DIRECT);
        if (direct != Speech::IsDirectNvda()) contents.profiles.SetDirectNvda(direct);

        const bool audio = DialogTools::IsChecked(window, IDC_SETTINGS_AUDIO);
        if (audio != contents.settings.audio.value_or(true)) Audio::SetEnabled(audio);

        contents.profiles.ChangeSettings([&](ConfigFileData& settings) {
            settings.audio = audio;
            settings.background = DialogTools::IsChecked(window, IDC_SETTINGS_MINIMIZED);
            for (const auto& s : ShortcutDialog::GLOBAL_SHORTCUTS) settings.*s.setting = contents.settings.*s.setting;
        });
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        const auto contents = DialogTools::Contents<Contents>(window, message, lParam);
        if (message == WM_INITDIALOG) {
            Fill(window, contents->settings);
            if (IsWindowEnabled(GetDlgItem(window, IDC_SETTINGS_READER))) return TRUE;
            SetFocus(GetDlgItem(window, IDC_SETTINGS_DIRECT));
            return FALSE;
        }
        if (message != WM_COMMAND) return FALSE;

        switch (const int id = LOWORD(wParam)) {
        case IDC_SETTINGS_DIRECT:
            UpdateReaders(window);
            return TRUE;
        case IDC_SETTINGS_VOICE:
            contents->openVoiceSettings();
            return TRUE;
        case IDOK:
            Apply(window, *contents);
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

void SettingsDialog::Show(HWND owner, ProfileList& profiles, const std::function<void()>& openVoiceSettings) {
    Contents contents{profiles, openVoiceSettings, profiles.GetSettings()};
    DialogTools::Run(owner, IDD_SETTINGS, Procedure, &contents);
}

#endif
