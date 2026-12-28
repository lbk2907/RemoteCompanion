#include "ProfileList.h"
#include "AppState.h"
#include "Debug.h"
#include "KeyboardState.h"
#include "MessageSender.h"
#include "Speech.h"
#include <algorithm>
#include <thread>
#include <utility>

ProfileList::ProfileList(std::string configPath, ConfigFileData configData)
    : m_configPath(std::move(configPath)), m_configData(std::move(configData)) {
    for (const auto& profile : m_configData.profiles) m_sessions.push_back({m_nextId++, profile});
}

ProfileList::~ProfileList() {
    Shutdown();
}

void ProfileList::SetReportCallback(std::function<void(const std::string&)> callback) {
    m_reportCallback = std::move(callback);
}

void ProfileList::SetProblemCallback(std::function<void(const std::string&)> callback) {
    m_problemCallback = std::move(callback);
}

void ProfileList::SetSessionsChangedCallback(std::function<void()> callback) {
    m_sessionsChangedCallback = std::move(callback);
}

std::string ProfileList::FailureText(const std::string& name, const std::string& problem) {
    return "Failed to connect to " + name + ": " + problem + ".";
}

void ProfileList::Report(const std::string& line) {
    if (m_reportCallback) m_reportCallback(line);
}

void ProfileList::NotifySessionsChanged() {
    if (m_sessionsChangedCallback) m_sessionsChangedCallback();
}

void ProfileList::CancelConnections() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    m_shuttingDown = true;
    for (auto& session : m_sessions) {
        if (session.connection) session.connection->Abort();
    }
}

void ProfileList::Shutdown() {
    CancelConnections();
    m_worker.Stop();

    std::vector<Session> sessions;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        sessions.swap(m_sessions);
    }
}

int ProfileList::IndexOf(int id) const {
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        if (m_sessions[i].id == id) return i;
    }
    return -1;
}

std::vector<int> ProfileList::FindSessions(const std::function<bool(const Session&)>& wanted) const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    std::vector<int> ids;
    for (const auto& session : m_sessions) {
        if (wanted(session)) ids.push_back(session.id);
    }
    return ids;
}

ProfileState ProfileList::StateOf(const Session& session) const {
    if (session.busy != ProfileState::NotConnected) return session.busy;
    if (!session.connection) return ProfileState::NotConnected;
    if (session.connection->IsConnected()) return ProfileState::Connected;
    return session.connection->IsRetrying() ? ProfileState::Retrying : ProfileState::NotConnected;
}

std::vector<ProfileStatus> ProfileList::GetStatus() const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    std::vector<ProfileStatus> status;
    for (const auto& s : m_sessions) {
        const ProfileState state = StateOf(s);
        std::string problem;
        if (state == ProfileState::Retrying || state == ProfileState::NotConnected) {
            problem = s.connection ? s.connection->LastError() : s.problem;
        }
        status.push_back({s.id, s.config, state, s.unsaved, std::move(problem)});
    }
    return status;
}

ConfigFileData ProfileList::GetSettings() const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    return m_configData;
}

std::string ProfileList::GetConfigPath() const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    return m_configPath;
}

void ProfileList::SetBusy(int id, ProfileState state) {
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int index = IndexOf(id);
        if (index < 0) return;
        auto& session = m_sessions[index];
        session.busy = state;
        if (state != ProfileState::Connecting && session.connection && !session.connection->IsConnected()) {
            session.connection->Abort();
        }
    }
    NotifySessionsChanged();
}

void ProfileList::ConnectAutoProfiles() {
    m_worker.Post([this] {
        std::lock_guard<std::mutex> operation(m_operationMutex);
        ConnectSessions(FindSessions([](const Session& s) { return s.config.autoConnect; }));
        if (m_shuttingDown) return;

        const auto status = GetStatus();
        const auto connected = std::count_if(status.begin(), status.end(),
                                             [](const ProfileStatus& s) { return s.IsConnected(); });
        Report(std::to_string(connected) + " of " + std::to_string(status.size()) + " profile(s) connected");
    });
}

bool ProfileList::ReconnectAll() {
    if (m_reconnectAllPending.exchange(true)) return true;
    const auto status = GetStatus();
    if (std::none_of(status.begin(), status.end(), [](const ProfileStatus& p) { return p.CanDisconnect(); })) {
        m_reconnectAllPending = false;
        return false;
    }
    m_worker.Post([this] {
        {
            std::lock_guard<std::mutex> operation(m_operationMutex);
            // The others stay as they are until the user connects them.
            const auto ids = FindSessions([this](const Session& s) {
                const ProfileState state = StateOf(s);
                return state == ProfileState::Connected || state == ProfileState::Retrying;
            });
            for (int id : ids) DisconnectSession(id);
            ConnectSessions(ids, true);
        }
        m_reconnectAllPending = false;
    });
    return true;
}

void ProfileList::ToggleProfile(int id, FailureCallback onFailure) {
    const auto status = GetStatus();
    const auto found = std::find_if(status.begin(), status.end(), [id](const ProfileStatus& s) { return s.id == id; });
    if (found == status.end()) return;
    if (found->CanDisconnect()) StartDisconnecting(id);
    else StartConnecting(id, std::move(onFailure));
}

void ProfileList::StartConnectingNew(const ProfileConfig& p, FailureCallback onFailure) {
    StartConnecting(AddUnsaved(p), std::move(onFailure));
}

void ProfileList::StartConnecting(int id, FailureCallback onFailure) {
    SetBusy(id, ProfileState::Connecting);
    m_worker.Post([this, id, onFailure = std::move(onFailure)] {
        std::lock_guard<std::mutex> operation(m_operationMutex);
        ConnectSession(id, false, onFailure);
    });
}

void ProfileList::StartDisconnecting(int id) {
    SetBusy(id, ProfileState::Disconnecting);
    m_worker.Post([this, id] { Disconnect(id); });
}

void ProfileList::StartDeleting(int id) {
    SetBusy(id, ProfileState::Deleting);
    m_worker.Post([this, id] { Delete(id); });
}

bool ProfileList::StartConnectingAll(std::function<void(const std::vector<std::string>&)> onDone) {
    std::vector<int> ids;
    for (const auto& p : GetStatus()) {
        if (p.CanConnect()) ids.push_back(p.id);
    }
    if (ids.empty()) return false;

    for (int id : ids) SetBusy(id, ProfileState::Connecting);
    m_worker.Post([this, ids = std::move(ids), onDone = std::move(onDone)] {
        std::mutex failuresMutex;  // several fail at the same time
        std::vector<std::string> failures;
        {
            std::lock_guard<std::mutex> operation(m_operationMutex);
            ConnectSessions(ids, false, [&](const std::string& name, const std::string& problem) {
                std::lock_guard<std::mutex> lock(failuresMutex);
                failures.push_back(FailureText(name, problem));
            });
        }
        if (!m_shuttingDown) onDone(failures);
    });
    return true;
}

bool ProfileList::StartDisconnectingAll(std::function<void()> onDone) {
    bool any = false;
    for (const auto& p : GetStatus()) {
        if (!p.CanDisconnect()) continue;
        StartDisconnecting(p.id);
        any = true;
    }
    if (any) {
        m_worker.Post([this, onDone = std::move(onDone)] {
            if (!m_shuttingDown) onDone();
        });
    }
    return any;
}

int ProfileList::AddUnsaved(ProfileConfig p) {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    const int id = m_nextId++;
    p.name = FreeName(p.name.empty() ? p.host : p.name, id);
    m_sessions.push_back({id, std::move(p), nullptr, true});
    return id;
}

bool ProfileList::ConnectNew(const ProfileConfig& p) {
    return Connect(AddUnsaved(p));
}

bool ProfileList::Connect(int id) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    return ConnectSession(id);
}

void ProfileList::ConnectAll() {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    ConnectSessions(FindSessions([](const Session& s) { return !s.connection || !s.connection->IsConnected(); }));
}

void ProfileList::Disconnect(int id) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    DisconnectSession(id);
}

bool ProfileList::ConnectSession(int id, bool alwaysRetry, const FailureCallback& onFailure) {
    ProfileConfig p;
    bool keepTrying;
    std::shared_ptr<ConnectionManager> previous;
    const auto connection = std::make_shared<ConnectionManager>();
    bool connected = false;
    bool started = false;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int profileIndex = IndexOf(id);
        if (profileIndex < 0) return false;
        auto& session = m_sessions[profileIndex];
        connected = session.connection && session.connection->IsConnected();
        p = session.config;
        keepTrying = alwaysRetry || (p.autoConnect && !session.unsaved);
        // When the user has asked for something else in the meantime, there is nothing to connect.
        const bool wanted = session.busy == ProfileState::NotConnected || session.busy == ProfileState::Connecting;
        if (!connected && wanted && !m_shuttingDown && !p.host.empty() && !p.key.empty()) {
            previous = std::exchange(session.connection, connection);
            connection->SetProfileIndex(profileIndex);  // together with the line above: Move can change it from here on
            session.busy = ProfileState::Connecting;
            session.problem.clear();
            started = true;
        }
    }
    previous.reset();

    std::string problem;
    if (started) {
        NotifySessionsChanged();
        Report("Connecting to " + p.name + " (" + p.host + ":" + std::to_string(p.port) + ")...");
        connection->ApplyProfileConfig(p);
        connection->SetDisconnectCallback([this] { NotifySessionsChanged(); });
        connection->SetReconnectCallback([this] { NotifySessionsChanged(); });
        connected = connection->EstablishConnection(p.host, p.port, p.key, p.shortcut, keepTrying);
        if (connected) Report("Connected to " + p.name);
        else problem = connection->LastError();
    } else if (!connected && (p.host.empty() || p.key.empty())) {
        problem = "it has no server or no key";
    }

    const bool goesOn = keepTrying && connection->IsRetrying();
    std::shared_ptr<ConnectionManager> failed;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        auto& session = m_sessions[IndexOf(id)];  // only Delete removes one, and that waits for this
        if (session.busy == ProfileState::Connecting) session.busy = ProfileState::NotConnected;
        if (started && !connected && !goesOn) failed = std::move(session.connection);
        if (!connection->WasAborted()) session.problem = problem;
    }
    if (!problem.empty() && !connection->WasAborted() && !m_shuttingDown) {
        if (goesOn) problem += ". Trying again in the background";
        Report(FailureText(p.name, problem));
        if (onFailure) onFailure(p.name, problem);
    }
    failed.reset();
    NotifySessionsChanged();
    return connected;
}

void ProfileList::ConnectSessions(const std::vector<int>& ids, bool alwaysRetry, const FailureCallback& onFailure) {
    // All at the same time: one server that does not answer must not keep the others waiting.
    std::vector<std::thread> attempts;
    for (int id : ids) {
        attempts.emplace_back([this, id, alwaysRetry, &onFailure] { ConnectSession(id, alwaysRetry, onFailure); });
    }
    for (auto& attempt : attempts) attempt.join();
}

void ProfileList::DisconnectSession(int id) {
    std::shared_ptr<ConnectionManager> connection;
    std::string name;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int index = IndexOf(id);
        if (index < 0) return;
        connection = std::move(m_sessions[index].connection);
        m_sessions[index].problem.clear();
        name = m_sessions[index].config.name;
    }
    if (connection) {
        Report("Disconnecting " + name + "...");
        connection.reset();
        Report("Disconnected " + name);
    }
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        auto& session = m_sessions[IndexOf(id)];
        if (session.busy == ProfileState::Disconnecting) session.busy = ProfileState::NotConnected;
    }
    NotifySessionsChanged();
}

void ProfileList::Delete(int id) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    DisconnectSession(id);
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int index = IndexOf(id);
        if (index < 0) return;
        m_sessions.erase(m_sessions.begin() + index);

        // The profiles after it have moved up by one.
        for (int i = index; i < Config::isize(m_sessions); i++) {
            const auto& connection = m_sessions[i].connection;
            if (connection) connection->SetProfileIndex(i);
            MessageSender::SetNetworkClient(i, connection ? connection->GetClient() : nullptr);
        }
        AppState::ProfileRemoved(index);
    }
    Save();
    NotifySessionsChanged();
}

std::string ProfileList::FreeName(const std::string& wanted, int ownId) const {
    std::string name = wanted;
    int number = 2;
    while (std::any_of(m_sessions.begin(), m_sessions.end(),
                       [&](const Session& s) { return s.id != ownId && s.config.name == name; })) {
        name = wanted + " " + std::to_string(number++);
    }
    return name;
}

int ProfileList::Add(ProfileConfig p) {
    int id;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        id = m_nextId++;
        p.name = FreeName(p.name.empty() ? p.host : p.name, id);
        m_sessions.push_back({id, std::move(p)});
    }
    Save();
    NotifySessionsChanged();
    return id;
}

bool ProfileList::Edit(int id, ProfileConfig p) {
    bool otherServer = false;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int index = IndexOf(id);
        if (index < 0) return false;
        auto& session = m_sessions[index];
        p.name = FreeName(p.name.empty() ? p.host : p.name, id);
        const auto& old = session.config;
        otherServer = old.host != p.host || old.port != p.port || old.key != p.key;
        if (otherServer) session.problem.clear();
        if (session.connection) session.connection->ApplyProfileConfig(p);
        session.config = std::move(p);
    }
    Save();
    NotifySessionsChanged();
    return otherServer;
}

bool ProfileList::Move(int id, int step) {
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int from = IndexOf(id);
        if (from < 0) return false;
        const int to = std::clamp(from + step, 0, Config::isize(m_sessions) - 1);
        if (to == from) return false;
        // One place at a time, so that the others keep their order.
        const int one = to < from ? -1 : 1;
        for (int i = from; i != to; i += one) {
            std::swap(m_sessions[i], m_sessions[i + one]);
            AppState::ProfilesSwapped(i, i + one);
        }
        for (int i = std::min(from, to); i <= std::max(from, to); i++) {
            if (m_sessions[i].connection) m_sessions[i].connection->SetProfileIndex(i);
        }
    }
    Save();
    NotifySessionsChanged();
    return true;
}

void ProfileList::Keep(int id, const std::string& name) {
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const int index = IndexOf(id);
        if (index < 0) return;
        m_sessions[index].config.name = FreeName(name.empty() ? m_sessions[index].config.host : name, id);
        m_sessions[index].unsaved = false;
    }
    Save();
    NotifySessionsChanged();
}

void ProfileList::SetSpeechReader(const std::string& readerId) {
    if (!Speech::SetReader(readerId)) return;
    ChangeSettings([&](ConfigFileData& settings) { settings.speakThrough = readerId; });
}

void ProfileList::SetDirectNvda(bool direct) {
    Speech::SetDirectNvda(direct);
    ChangeSettings([&](ConfigFileData& settings) { settings.directNvdaSpeech = direct; });
}

void ProfileList::SetVoice(const VoiceSettings& voice) {
    Speech::SetVoice(voice);
    ChangeSettings([](ConfigFileData& settings) { settings.voice = Speech::GetVoice(); });
}

void ProfileList::ChangeSettings(const std::function<void(ConfigFileData&)>& change) {
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        const auto shortcuts = [this] {
            const auto& c = m_configData;
            return std::vector{c.cycleShortcut, c.cyclePreviousShortcut, c.exitShortcut, c.reinstallHookShortcut,
                               c.reconnectShortcut, c.clipboardShortcut, c.forwardKeysShortcut};
        };
        const auto before = shortcuts();
        change(m_configData);
        if (shortcuts() != before) m_settingsChanged = true;
    }
    Save();
    if (m_settingsChanged) NotifySessionsChanged();
}

void ProfileList::ApplySessions() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    if (m_settingsChanged.exchange(false)) KeyboardState::ApplyGlobalShortcuts(m_configData);
    KeyboardState::ClearShortcuts();
    std::vector<int> connectedIndices;
    std::vector<std::string> connectedNames;

    // A profile keeps its own number whichever others are connected, so that a lost connection
    // can never turn the keys towards another computer.
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        auto& session = m_sessions[i];
        if (!session.connection || !session.connection->IsConnected()) continue;

        if (!session.config.shortcut.empty()) {
            KeyboardState::SetToggleShortcutAt(i, session.config.shortcut);
        }
        MessageSender::SetNetworkClient(i, session.connection->GetClient());
        connectedIndices.push_back(i);
        connectedNames.push_back(session.config.name);
    }

    AppState::SetConnectedProfiles(connectedIndices, connectedNames);
}

void ProfileList::Save() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    m_configData.profiles.clear();
    for (const auto& session : m_sessions) {
        if (!session.unsaved) m_configData.profiles.push_back(session.config);
    }

    if (m_configPath.empty()) {
        m_configPath = ConfigFile::DefaultPath();
        Report("Creating config file: " + m_configPath);
    }
    if (ConfigFile::Save(m_configPath, m_configData)) {
        DEBUG_INFO("CONFIG", "Config saved to: " + m_configPath);
    } else if (m_problemCallback) {
        m_problemCallback("The settings could not be saved: " + m_configPath);
    }
}
