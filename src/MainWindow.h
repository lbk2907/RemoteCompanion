#pragma once
#ifdef _WIN32

#include "ProfileList.h"
#include <functional>
#include <string>

// The program's window, with the connections and a menu bar. It runs on a thread of its own, because the main thread
// has the keyboard hook. Minimizing it and Escape only hide it: the icon in the system tray shows it again. Closing it
// ends the program.
//
// Everything here can be called from any thread. Only Start and Close wait, until the window is there or gone.
namespace MainWindow {
    struct Actions {
        std::function<void()> connectAll;
        std::function<void()> disconnectAll;
        std::function<void()> reconnectAll;
        std::function<void()> reinstallHook;
        std::function<void()> openVoiceSettings;
        std::function<void()> exit;
    };

    void Start(ProfileList& profiles, Actions actions, bool visible);
    void Close();

    void Show();
    // The connections have changed.
    void Refresh();
    // Tells the user about something that went wrong, also when the window is hidden.
    void ShowProblem(const std::string& text);
    void ShowConnectionFailure(const std::string& name, const std::string& problem);
}

#endif
