#pragma once
#include "BackgroundWorker.h"
#include "ConnectionManager.h"
#include "ConfigFile.h"
#include "Config.h"
#include <vector>
#include <memory>
#include <mutex>
#include <string>
#include <functional>
#include <atomic>

extern std::atomic<bool> g_shutdown;

struct ProfileSession {
    ProfileConfig config;
    std::shared_ptr<ConnectionManager> connection;
    bool unsaved = false;
};

struct ProfileStatus {
    std::string name;
    bool connected;
};

// Connecting takes seconds, so it happens on the console's thread or in the background, never on the thread
// that has the keyboard hook. That thread only calls ApplySessions, after every change.
class CommandHandler {
public:
    CommandHandler(std::string configPath, ConfigFileData configData);
    ~CommandHandler();

    bool ConnectInteractive();
    bool ConnectFromParams(const ProfileConfig& p);
    void RunCommandLoop();

    static bool AddProfileInteractive(const std::string& configPath, ConfigFileData& cfg,
                                      ProfileConfig partial = {});

    // These three return at once and do their work in the background.
    void ConnectAutoProfiles();
    void ReconnectAll();
    void ToggleProfile(int index);

    // What the program speaks through. The choice is saved.
    void SetSpeechReader(const std::string& id);
    void SetDirectNvda(bool direct);

    // Gives the shortcuts, the key sending and the profile list the connections there are now.
    void ApplySessions();

    // Called from any thread when a profile connects, disconnects or changes.
    void SetSessionsChangedCallback(std::function<void()> callback);
    void SetReinstallHookCallback(std::function<void()> callback);

    std::vector<ProfileStatus> GetProfileStatus() const;

    // Ends the attempts that are under way, so that the threads waiting for them can end.
    void CancelConnections();
    void Shutdown();

private:
    void HandleCommand(const std::string& line);

    void CmdStatus();
    void CmdList();
    void CmdConnect(const std::string& args);
    void CmdDisconnect(const std::string& args);
    void CmdAdd(const std::string& args);
    void CmdEdit(const std::string& args);
    void CmdDelete(const std::string& args);
    void CmdHelp();
    void CmdSave(const std::string& args);
    void CmdClip();
    void CmdReinstallHook();

    int FindProfileIndex(const std::string& nameOrIndex);
    bool PromptLine(const std::string& prompt, std::string& out, const std::string& defaultValue = "");
    bool IsValidSessionIndex(int index) const { return index >= 0 && index < Config::isize(m_sessions); }

    void AppendProfile(const ProfileConfig& p);
    void SaveConfig();
    void NotifySessionsChanged();

    // The caller holds m_operationMutex. A profile that connects by itself is tried again after a failure;
    // alwaysRetry does that for the others too.
    bool ConnectNewSession(const ProfileConfig& p);
    bool ConnectSession(int index, bool alwaysRetry = false);
    void ConnectSessions(const std::vector<int>& indices, bool alwaysRetry = false);
    void DisconnectSession(int index);
    std::vector<int> FindSessions(const std::function<bool(const ProfileSession&)>& wanted) const;

    std::string m_configPath;
    ConfigFileData m_configData;
    std::vector<ProfileSession> m_sessions;
    std::function<void()> m_sessionsChangedCallback;
    std::function<void()> m_reinstallHookCallback;

    // Held for as long as a connection is being made or closed, and for every change to the list itself.
    std::mutex m_operationMutex;
    // Held for a moment only, around every use of m_sessions and m_configData.
    mutable std::mutex m_sessionsMutex;
    std::atomic<bool> m_shuttingDown{false};
    std::atomic<bool> m_reconnectAllPending{false};
    BackgroundWorker m_worker;
};
