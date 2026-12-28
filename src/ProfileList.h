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

enum class ProfileState { NotConnected, Connecting, Connected, Retrying, Disconnecting, Deleting };

struct ProfileStatus {
    int id;
    ProfileConfig config;
    ProfileState state;
    bool unsaved;
    std::string problem;  // why it is not connected, when something went wrong

    bool IsConnected() const { return state == ProfileState::Connected; }
    // There is no connection now. One that is tried again by itself can be tried at once.
    bool CanConnect() const { return state == ProfileState::NotConnected || state == ProfileState::Retrying; }
    // There is a connection, or one is being made: what can be done with it is to end it.
    bool CanDisconnect() const {
        return state == ProfileState::Connected || state == ProfileState::Connecting || state == ProfileState::Retrying;
    }
};

// The profiles, their connections and the settings, with everything that can be done to them. The window, the icon
// and the console all work through this class.
//
// Connecting takes seconds, so it happens on the console's thread or in the background, never on the thread
// that has the keyboard hook. That thread only calls ApplySessions, after every change.
//
// A profile is named by its id, which it keeps when others are deleted. NO_PROFILE is none.
class ProfileList {
public:
    static constexpr int NO_PROFILE = -1;

    ProfileList(std::string configPath, ConfigFileData configData);
    ~ProfileList();

    // Both can be called from any thread. The first gets a line of text about everything that happens to a
    // connection, the second one about settings that could not be saved.
    void SetReportCallback(std::function<void(const std::string& line)> callback);
    void SetProblemCallback(std::function<void(const std::string& line)> callback);
    // Called from any thread when a profile connects, disconnects or changes.
    void SetSessionsChangedCallback(std::function<void()> callback);

    std::vector<ProfileStatus> GetStatus() const;
    ConfigFileData GetSettings() const;
    std::string GetConfigPath() const;

    // These return at once and do their work in the background, one after another.
    using FailureCallback = std::function<void(const std::string& name, const std::string& problem)>;
    // "Failed to connect to ...", for the user.
    static std::string FailureText(const std::string& name, const std::string& problem);
    void ConnectAutoProfiles();
    // Ends the connections there are, and makes them again. False when there is none.
    bool ReconnectAll();
    void ToggleProfile(int id, FailureCallback onFailure = nullptr);
    void StartConnectingNew(const ProfileConfig& p, FailureCallback onFailure = nullptr);
    void StartConnecting(int id, FailureCallback onFailure = nullptr);
    void StartDisconnecting(int id);
    void StartDeleting(int id);
    // The callbacks are called when it is done, the first one with a line about every failure. False, and no callback,
    // when there is nothing to connect or to disconnect.
    bool StartConnectingAll(std::function<void(const std::vector<std::string>& failures)> onDone);
    bool StartDisconnectingAll(std::function<void()> onDone);

    // These wait until it is done. A new profile is not saved until Keep is called.
    bool ConnectNew(const ProfileConfig& p);
    bool Connect(int id);
    void ConnectAll();
    void Disconnect(int id);
    void Delete(int id);

    // Adds a profile and saves it. It is called by its server when it has no name, and gets a number behind its name
    // when there is one with that name. Returns its id.
    int Add(ProfileConfig p);
    // Changes a profile and saves it. True when the server, the port or the key is another one: a connection there
    // is keeps the old ones, and takes over everything else.
    bool Edit(int id, ProfileConfig p);
    // Moves a profile this many places down the list, or up when it is negative, as far as the list goes. Saves the new
    // order. False when it stays where it is.
    bool Move(int id, int step);
    // Makes a profile of a connection that was given on the command line.
    void Keep(int id, const std::string& name);

    // What the program speaks through. The choice is saved.
    void SetSpeechReader(const std::string& readerId);
    void SetDirectNvda(bool direct);
    void SetVoice(const VoiceSettings& voice);
    // Any other setting. Changed shortcuts work at once.
    void ChangeSettings(const std::function<void(ConfigFileData& settings)>& change);

    // Gives the shortcuts, the key sending and the profile list the connections there are now.
    void ApplySessions();

    // Ends the attempts that are under way, so that the threads waiting for them can end.
    void CancelConnections();
    void Shutdown();

private:
    struct Session {
        int id;
        ProfileConfig config;
        std::shared_ptr<ConnectionManager> connection;
        bool unsaved = false;
        std::string problem{};
        // The last thing that was asked for, until it is done; NotConnected when there is nothing to do.
        ProfileState busy = ProfileState::NotConnected;
    };

    void Report(const std::string& line);
    void NotifySessionsChanged();
    void Save();
    int AddUnsaved(ProfileConfig p);
    // Also ends an attempt that is under way when the state is not Connecting: it could take seconds.
    void SetBusy(int id, ProfileState state);

    // The caller holds m_sessionsMutex.
    std::string FreeName(const std::string& wanted, int ownId) const;
    int IndexOf(int id) const;
    ProfileState StateOf(const Session& session) const;

    // The caller holds m_operationMutex. A profile that connects by itself is tried again after a failure;
    // alwaysRetry does that for the others too.
    bool ConnectSession(int id, bool alwaysRetry = false, const FailureCallback& onFailure = nullptr);
    void ConnectSessions(const std::vector<int>& ids, bool alwaysRetry = false,
                         const FailureCallback& onFailure = nullptr);
    void DisconnectSession(int id);
    std::vector<int> FindSessions(const std::function<bool(const Session&)>& wanted) const;

    std::string m_configPath;
    ConfigFileData m_configData;
    std::vector<Session> m_sessions;
    int m_nextId = 0;
    std::function<void(const std::string&)> m_reportCallback;
    std::function<void(const std::string&)> m_problemCallback;
    std::function<void()> m_sessionsChangedCallback;

    // Held for as long as a connection is being made or closed, and when a profile is deleted.
    std::mutex m_operationMutex;
    // Held for a moment only, around every use of m_sessions and m_configData.
    mutable std::mutex m_sessionsMutex;
    std::atomic<bool> m_shuttingDown{false};
    std::atomic<bool> m_settingsChanged{false};
    std::atomic<bool> m_reconnectAllPending{false};
    BackgroundWorker m_worker;
};
