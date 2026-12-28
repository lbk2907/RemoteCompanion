#ifdef _WIN32

#include "ProfileDialog.h"
#include "DialogTools.h"
#include <charconv>

namespace {
    struct Contents {
        const std::string& title;
        ProfileConfig profile;
        const std::vector<ShortcutDialog::Used>& used;
    };

    void ShowShortcut(HWND window, const std::string& shortcut) {
        DialogTools::SetText(window, IDC_PROFILE_SHORTCUT, "S&hortcut to this computer: " +
                                                           ShortcutDialog::Shown(shortcut));
    }

    void Fill(HWND window, const Contents& contents) {
        const auto& p = contents.profile;
        SetWindowTextW(window, WideText::FromUtf8(contents.title).c_str());
        SendDlgItemMessageW(window, IDC_PROFILE_KEY, EM_SETLIMITTEXT, Config::MAX_KEY_LENGTH, 0);
        SendDlgItemMessageW(window, IDC_PROFILE_HOST, EM_SETLIMITTEXT, Config::MAX_HOST_LENGTH, 0);
        DialogTools::SetText(window, IDC_PROFILE_NAME, p.name);
        DialogTools::SetText(window, IDC_PROFILE_HOST, p.host);
        DialogTools::SetText(window, IDC_PROFILE_PORT, std::to_string(p.port));
        DialogTools::SetText(window, IDC_PROFILE_KEY, p.key);
        ShowShortcut(window, p.shortcut);
        DialogTools::SetChecked(window, IDC_PROFILE_AUTO_CONNECT, p.autoConnect);
        DialogTools::SetChecked(window, IDC_PROFILE_SPEECH, p.speech);
        DialogTools::SetChecked(window, IDC_PROFILE_MUTE, p.muteOnLocalControl);
        DialogTools::SetChecked(window, IDC_PROFILE_SOUNDS, p.forwardAudio);
    }

    // False when something is wrong; the user has heard what, and is in the field with it.
    bool Read(HWND window, ProfileConfig& p) {
        const auto accept = [window](int control, const Config::ValidationResult& result) {
            if (result) return true;
            DialogTools::ShowMessage(window, result.errorMessage, MB_OK | MB_ICONWARNING);
            SendMessageW(window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(GetDlgItem(window, control)), TRUE);
            return false;
        };
        const auto text = [window](int control) {
            return Config::TrimWhitespace(DialogTools::GetText(window, control));
        };

        p.name = text(IDC_PROFILE_NAME);
        p.host = text(IDC_PROFILE_HOST);
        if (!accept(IDC_PROFILE_HOST, Config::Validator::ValidateHost(p.host))) return false;

        const std::string port = text(IDC_PROFILE_PORT);
        const auto [stop, error] = std::from_chars(port.data(), port.data() + port.size(), p.port);
        const bool isNumber = error == std::errc() && stop == port.data() + port.size();
        if (!accept(IDC_PROFILE_PORT, isNumber ? Config::Validator::ValidatePort(p.port)
                                               : Config::ValidationResult{false, Config::ERROR_PORT_INVALID})) {
            return false;
        }

        p.key = text(IDC_PROFILE_KEY);
        if (!accept(IDC_PROFILE_KEY, Config::Validator::ValidateKey(p.key))) return false;

        p.autoConnect = DialogTools::IsChecked(window, IDC_PROFILE_AUTO_CONNECT);
        p.speech = DialogTools::IsChecked(window, IDC_PROFILE_SPEECH);
        p.muteOnLocalControl = DialogTools::IsChecked(window, IDC_PROFILE_MUTE);
        p.forwardAudio = DialogTools::IsChecked(window, IDC_PROFILE_SOUNDS);
        return true;
    }

    INT_PTR CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        const auto contents = DialogTools::Contents<Contents>(window, message, lParam);
        if (message == WM_INITDIALOG) {
            Fill(window, *contents);
            return TRUE;
        }
        if (message != WM_COMMAND) return FALSE;

        switch (LOWORD(wParam)) {
        case IDC_PROFILE_SHORTCUT:
            ShortcutDialog::Show(window, "Shortcut to this computer", contents->profile.shortcut, true,
                                 contents->used, [&](const std::string& shortcut) {
                contents->profile.shortcut = shortcut;
                ShowShortcut(window, shortcut);
            });
            return TRUE;
        case IDOK:
            if (Read(window, contents->profile)) EndDialog(window, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }
}

std::optional<ProfileConfig> ProfileDialog::Show(HWND owner, const std::string& title, const ProfileConfig& profile,
                                                 const std::vector<ShortcutDialog::Used>& used) {
    Contents contents{title, profile, used};
    if (DialogTools::Run(owner, IDD_PROFILE, Procedure, &contents) != IDOK) return std::nullopt;
    return contents.profile;
}

#endif
