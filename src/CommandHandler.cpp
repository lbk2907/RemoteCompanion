#include "CommandHandler.h"
#include "Config.h"
#include "Debug.h"
#include "Input.h"
#include "Clipboard.h"
#include "MessageSender.h"
#include "Speech.h"
#include "KeyboardState.h"
#include "AppState.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <unordered_map>
#ifdef _WIN32
#include <windows.h>
extern DWORD g_mainThreadId;
#endif

namespace {
    using ValidatorFunc = std::function<Config::ValidationResult(const std::string&)>;
    using ProcessorFunc = std::function<std::string(const std::string&)>;

    bool GetValidatedInput(const std::string& prompt, std::string& result,
                           ValidatorFunc validator = nullptr,
                           ProcessorFunc processor = nullptr) {
        while (true) {
            std::cout << prompt << std::flush;
            std::string input;
            if (!Input::ReadLine(input)) return false;
            if (processor) input = processor(input);
            if (validator) {
                auto v = validator(input);
                if (!v) { std::cout << Config::ERROR_PREFIX << v.errorMessage << "\n\n"; continue; }
            }
            result = std::move(input);
            return true;
        }
    }

    bool GetValidatedPort(int& result, int defaultValue = Config::DEFAULT_PORT) {
        std::string prompt = "Enter server port [" + std::to_string(defaultValue) + "]: ";
        std::string input;
        auto validator = [](const std::string& s) -> Config::ValidationResult {
            if (s.empty()) return {true};
            try { return Config::Validator::ValidatePort(std::stoi(s)); }
            catch (...) { return {false, Config::ERROR_PORT_INVALID}; }
        };
        while (true) {
            if (!GetValidatedInput(prompt, input, validator, Config::TrimWhitespace)) return false;
            if (input.empty()) {
                result = defaultValue;
                std::cout << "Using default port: " << defaultValue << "\n\n";
                return true;
            }
            result = std::stoi(input);
            std::cout << "Port: " << result << "\n\n";
            return true;
        }
    }

    // Several threads report at the same time, so every line is written in one piece.
    void PrintLine(const std::string& line) {
        std::cout << line + "\n" << std::flush;
    }

    std::optional<ConnectionParams> PromptForConnectionParams() {
        ConnectionParams p;
        std::cout << "\n" << Config::APP_NAME << " - Interactive Setup\n"
                  << std::string(50, '=') << "\n\nServer Configuration:\n";
        if (!GetValidatedInput("Enter server host (IP address or domain name): ",
                               p.host, Config::Validator::ValidateHost, Config::TrimWhitespace))
            return std::nullopt;
        std::cout << "Host: " << p.host << "\n\n";
        if (!GetValidatedPort(p.port)) return std::nullopt;
        if (!GetValidatedInput("Enter connection key/channel: ",
                               p.key, Config::Validator::ValidateKey, Config::TrimWhitespace))
            return std::nullopt;
        std::cout << "Connection key: " << p.key << "\n\n";
#ifdef _WIN32
        if (!GetValidatedInput("Enter toggle shortcut (default: ctrl+win+f11): ",
                               p.shortcut, nullptr, Config::TrimWhitespace))
            return std::nullopt;
        if (p.shortcut.empty()) {
            p.shortcut = "ctrl+win+f11";
            std::cout << "Using default shortcut: " << p.shortcut << "\n\n";
        } else {
            std::cout << "Shortcut: " << p.shortcut << "\n\n";
        }
#endif
        std::cout << "Connection Summary:\n"
                  << "  Host:  " << p.host << "\n"
                  << "  Port:  " << p.port << "\n"
                  << "  Key:   " << p.key << "\n"
#ifdef _WIN32
                  << "  Shortcut: " << p.shortcut << "\n"
#endif
                  << "\nConnecting to NVDA Remote server...\n";
        return p;
    }
}

CommandHandler::CommandHandler(std::string configPath, ConfigFileData configData)
    : m_configPath(std::move(configPath)), m_configData(std::move(configData)) {
    for (auto& profile : m_configData.profiles) {
        ProfileSession session;
        session.config = profile;
        m_sessions.push_back(std::move(session));
    }
}

CommandHandler::~CommandHandler() {
    Shutdown();
}

void CommandHandler::SetSessionsChangedCallback(std::function<void()> callback) {
    m_sessionsChangedCallback = std::move(callback);
}

void CommandHandler::SetReinstallHookCallback(std::function<void()> callback) {
    m_reinstallHookCallback = std::move(callback);
}

void CommandHandler::NotifySessionsChanged() {
    if (m_sessionsChangedCallback) m_sessionsChangedCallback();
}

void CommandHandler::CancelConnections() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    m_shuttingDown = true;
    for (auto& session : m_sessions) {
        if (session.connection) session.connection->Abort();
    }
}

void CommandHandler::Shutdown() {
    CancelConnections();
    m_worker.Stop();

    std::vector<ProfileSession> sessions;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        sessions.swap(m_sessions);
    }
}

std::vector<int> CommandHandler::FindSessions(const std::function<bool(const ProfileSession&)>& wanted) const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    std::vector<int> indices;
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        if (wanted(m_sessions[i])) indices.push_back(i);
    }
    return indices;
}

std::vector<ProfileStatus> CommandHandler::GetProfileStatus() const {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    std::vector<ProfileStatus> status;
    for (const auto& s : m_sessions) {
        status.push_back({s.config.name, s.connection && s.connection->IsConnected()});
    }
    return status;
}

void CommandHandler::ConnectAutoProfiles() {
    m_worker.Post([this] {
        std::lock_guard<std::mutex> operation(m_operationMutex);
        ConnectSessions(FindSessions([](const ProfileSession& s) { return s.config.autoConnect; }));
        if (m_shuttingDown) return;

        const auto status = GetProfileStatus();
        const auto connected = std::count_if(status.begin(), status.end(),
                                             [](const ProfileStatus& s) { return s.connected; });
        PrintLine(std::to_string(connected) + " of " + std::to_string(status.size()) + " profile(s) connected");
    });
}

bool CommandHandler::ConnectNewSession(const ProfileConfig& p) {
    int index;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        index = Config::isize(m_sessions);
        m_sessions.push_back({p, nullptr, true});
    }
    return ConnectSession(index);
}

bool CommandHandler::ConnectFromParams(const ProfileConfig& p) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    ProfileConfig profile = p;
    if (profile.name.empty()) profile.name = profile.host;
    return ConnectNewSession(profile);
}

bool CommandHandler::ConnectInteractive() {
    auto params = PromptForConnectionParams();
    if (!params) return false;

    ProfileConfig p;
    p.name     = "interactive";
    p.host     = params->host;
    p.port     = params->port;
    p.key      = params->key;
    p.shortcut = params->shortcut;

    std::lock_guard<std::mutex> operation(m_operationMutex);
    return ConnectNewSession(p);
}

bool CommandHandler::ConnectSession(int index, bool alwaysRetry) {
    ProfileConfig p;
    bool keepTrying;
    std::shared_ptr<ConnectionManager> previous;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        if (!IsValidSessionIndex(index)) return false;
        auto& session = m_sessions[index];
        if (session.connection && session.connection->IsConnected()) return true;
        p = session.config;
        keepTrying = alwaysRetry || (p.autoConnect && !session.unsaved);
        previous = std::move(session.connection);
    }
    previous.reset();

    if (p.host.empty() || p.key.empty()) {
        PrintLine("Profile '" + p.name + "' has no host or key configured");
        return false;
    }

    PrintLine("Connecting to " + p.name + " (" + p.host + ":" + std::to_string(p.port) + ")...");

    auto connection = std::make_shared<ConnectionManager>();
    connection->ApplyProfileConfig(p);
    connection->SetProfileIndex(index);
    connection->SetDisconnectCallback([this] { NotifySessionsChanged(); });
    connection->SetReconnectCallback([this] { NotifySessionsChanged(); });
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        if (m_shuttingDown) return false;
        m_sessions[index].connection = connection;
    }

    const bool connected = connection->EstablishConnection(p.host, p.port, p.key, p.shortcut, keepTrying);
    if (connected) {
        PrintLine("Connected to " + p.name);
    } else if (!m_shuttingDown) {
        const bool retrying = keepTrying && connection->IsRetrying();
        PrintLine("Failed to connect to " + p.name + ": " + connection->LastError() +
                  (retrying ? ". Trying again in the background." : ""));
        if (!retrying) {
            std::lock_guard<std::mutex> lock(m_sessionsMutex);
            m_sessions[index].connection.reset();
        }
    }
    NotifySessionsChanged();
    return connected;
}

void CommandHandler::ConnectSessions(const std::vector<int>& indices, bool alwaysRetry) {
    // All at the same time: one server that does not answer must not keep the others waiting.
    std::vector<std::thread> attempts;
    for (int index : indices) {
        attempts.emplace_back([this, index, alwaysRetry] { ConnectSession(index, alwaysRetry); });
    }
    for (auto& attempt : attempts) attempt.join();
}

void CommandHandler::DisconnectSession(int index) {
    std::shared_ptr<ConnectionManager> connection;
    std::string name;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        if (!IsValidSessionIndex(index)) return;
        connection = std::move(m_sessions[index].connection);
        name = m_sessions[index].config.name;
    }
    if (!connection) return;

    PrintLine("Disconnecting " + name + "...");
    connection.reset();
    PrintLine("Disconnected " + name);
    NotifySessionsChanged();
}

void CommandHandler::ApplySessions() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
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

void CommandHandler::ToggleProfile(int index) {
    m_worker.Post([this, index] {
        std::lock_guard<std::mutex> operation(m_operationMutex);
        const auto status = GetProfileStatus();
        if (index < 0 || index >= Config::isize(status)) return;
        if (status[index].connected) {
            DisconnectSession(index);
        } else {
            ConnectSession(index);
        }
    });
}

void CommandHandler::ReconnectAll() {
    if (m_reconnectAllPending.exchange(true)) return;
    m_worker.Post([this] {
        {
            std::lock_guard<std::mutex> operation(m_operationMutex);
            // Profiles that are connected by hand stay as they are until the user connects them.
            const auto indices = FindSessions([](const ProfileSession& s) {
                return s.connection || (s.config.autoConnect && !s.unsaved);
            });
            for (int index : indices) DisconnectSession(index);
            ConnectSessions(indices, true);
        }
        m_reconnectAllPending = false;
    });
}

void CommandHandler::RunCommandLoop() {
    std::string line;
    std::cout << "> " << std::flush;
    while (Input::ReadLine(line)) {
        if (!line.empty()) HandleCommand(line);
        if (!g_shutdown) std::cout << "> " << std::flush;
    }
}

void CommandHandler::HandleCommand(const std::string& line) {
    std::string trimmed = Config::TrimWhitespace(line);
    if (trimmed.empty()) return;

    std::string cmd, args;
    auto spacePos = trimmed.find(' ');
    if (spacePos != std::string::npos) {
        cmd = trimmed.substr(0, spacePos);
        args = trimmed.substr(spacePos + 1);
        args.erase(0, args.find_first_not_of(" \t"));
    } else {
        cmd = trimmed;
    }
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::tolower);

    using CmdHandler = std::function<void(CommandHandler&, const std::string&)>;
    struct Entry { std::vector<const char*> aliases; CmdHandler handler; };
    static const std::vector<Entry> table = {
        {{"status"},                    [](CommandHandler& h, const std::string&)  { h.CmdStatus(); }},
        {{"list", "ls"},                [](CommandHandler& h, const std::string&)  { h.CmdList(); }},
        {{"connect", "c"},              [](CommandHandler& h, const std::string& a){ h.CmdConnect(a); }},
        {{"disconnect", "dc"},          [](CommandHandler& h, const std::string& a){ h.CmdDisconnect(a); }},
        {{"add"},                       [](CommandHandler& h, const std::string& a){ h.CmdAdd(a); }},
        {{"edit"},                      [](CommandHandler& h, const std::string& a){ h.CmdEdit(a); }},
        {{"delete", "rm"},              [](CommandHandler& h, const std::string& a){ h.CmdDelete(a); }},
        {{"save"},                      [](CommandHandler& h, const std::string& a){ h.CmdSave(a); }},
        {{"clip"},                      [](CommandHandler& h, const std::string&)  { h.CmdClip(); }},
        {{"help", "?"},                 [](CommandHandler& h, const std::string&)  { h.CmdHelp(); }},
#ifdef _WIN32
        {{"reinstall-hook", "hook"},    [](CommandHandler& h, const std::string&)  { h.CmdReinstallHook(); }},
#endif
        {{"quit", "exit"},              [](CommandHandler&, const std::string&) {
            g_shutdown = true;
#ifdef _WIN32
            if (g_mainThreadId != 0) PostThreadMessage(g_mainThreadId, WM_QUIT, 0, 0);
#endif
        }},
    };
    static const auto dispatch = []() {
        std::unordered_map<std::string, const CmdHandler*> map;
        for (const auto& entry : table) {
            for (const char* alias : entry.aliases) {
                map.emplace(alias, &entry.handler);
            }
        }
        return map;
    }();

    auto it = dispatch.find(cmd);
    if (it != dispatch.end()) {
        (*it->second)(*this, args);
    } else {
        std::cout << "Unknown command: " << cmd << ". Type 'help' for available commands." << std::endl;
    }
}

void CommandHandler::CmdStatus() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    const auto connected = std::count_if(m_sessions.begin(), m_sessions.end(), [](const ProfileSession& s) {
        return s.connection && s.connection->IsConnected();
    });
    std::cout << "Profiles: " << m_sessions.size() << " total, " << connected << " connected" << std::endl;
    if (!m_configPath.empty()) {
        std::cout << "Config: " << m_configPath << std::endl;
    }
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        const auto& s = m_sessions[i];
        const char* state = "DISCONNECTED";
        if (s.connection && s.connection->IsConnected()) state = "CONNECTED";
        else if (s.connection && s.connection->IsRetrying()) state = "RECONNECTING";
        std::cout << "  [" << i << "] " << s.config.name
                  << " - " << s.config.host << ":" << s.config.port
                  << " - " << state
                  << (s.config.autoConnect ? "" : " (manual)")
                  << std::endl;
    }
}

void CommandHandler::CmdList() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    if (m_sessions.empty()) {
        std::cout << "No profiles configured" << std::endl;
        return;
    }
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        const auto& p = m_sessions[i].config;
        std::cout << "  [" << i << "] " << p.name
                  << " | " << p.host << ":" << p.port
                  << " | key=" << p.key
                  << " | shortcut=" << (p.shortcut.empty() ? "none" : p.shortcut)
                  << " | auto_connect=" << (p.autoConnect ? "yes" : "no")
                  << " | speech=" << (p.speech ? "yes" : "no")
                  << " | mute_on_local_control=" << (p.muteOnLocalControl ? "yes" : "no")
                  << " | forward_nvda_sounds=" << (p.forwardAudio ? "yes" : "no")
                  << std::endl;
    }
}

void CommandHandler::CmdConnect(const std::string& args) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    if (args.empty()) {
        ConnectSessions(FindSessions([](const ProfileSession& s) {
            return !s.connection || !s.connection->IsConnected();
        }));
        return;
    }
    int idx = FindProfileIndex(args);
    if (idx < 0) {
        std::cout << "Profile not found: " << args << std::endl;
        return;
    }
    ConnectSession(idx);
}

void CommandHandler::CmdDisconnect(const std::string& args) {
    if (args.empty()) {
        std::cout << "Usage: disconnect <name or index>" << std::endl;
        return;
    }
    std::lock_guard<std::mutex> operation(m_operationMutex);
    int idx = FindProfileIndex(args);
    if (idx < 0) {
        std::cout << "Profile not found: " << args << std::endl;
        return;
    }
    DisconnectSession(idx);
}

static bool PromptLineImpl(const std::string& prompt, std::string& out, const std::string& defaultValue) {
    if (!defaultValue.empty())
        std::cout << prompt << " [" << defaultValue << "]: " << std::flush;
    else
        std::cout << prompt << ": " << std::flush;

    std::string line;
    if (!Input::ReadLineWithEscape(line)) return false;

    if (line.empty() && !defaultValue.empty())
        line = defaultValue;
    out = line;
    return true;
}

bool CommandHandler::PromptLine(const std::string& prompt, std::string& out, const std::string& defaultValue) {
    return PromptLineImpl(prompt, out, defaultValue);
}

static std::string MakeUniqueName(const std::string& base, const std::vector<ProfileConfig>& existing) {
    std::string name = base;
    int suffix = 2;
    while (std::any_of(existing.begin(), existing.end(),
            [&](const ProfileConfig& e) { return e.name == name; }))
        name = base + " " + std::to_string(suffix++);
    return name;
}

static bool PromptProfileInteractive(
        std::function<bool(const std::string&, std::string&, const std::string&)> prompt,
        ProfileConfig& p,
        const std::vector<ProfileConfig>& existing) {
    std::string input;

    if (!prompt("Name (optional)", input, "")) return false;
    std::string nameInput = input;

    if (!prompt("Host", input, "")) return false;
    if (input.empty()) { std::cout << "Host is required." << std::endl; return false; }
    p.host = input;

    if (nameInput.empty()) nameInput = p.host;
    p.name = MakeUniqueName(nameInput, existing);

    if (!prompt("Port", input, std::to_string(Config::DEFAULT_PORT))) return false;
    try { p.port = input.empty() ? Config::DEFAULT_PORT : std::stoi(input); }
    catch (...) { std::cout << "Invalid port, using default." << std::endl; p.port = Config::DEFAULT_PORT; }

    if (!prompt("Key", input, "")) return false;
    if (input.empty()) { std::cout << "Key is required." << std::endl; return false; }
    p.key = input;

#ifdef _WIN32
    if (!prompt("Shortcut (optional, e.g. ctrl+win+f12)", input, "")) return false;
    p.shortcut = input;
#endif

    if (!prompt("Auto connect (y/n)", input, "y")) return false;
    p.autoConnect = Config::StringToBool(input, true);

    if (!prompt("Speech (y/n)", input, "y")) return false;
    p.speech = Config::StringToBool(input, true);

    if (!prompt("Mute on local control (y/n)", input, "n")) return false;
    p.muteOnLocalControl = Config::StringToBool(input);

    if (!prompt("Forward NVDA sounds from remote (y/n)", input, "y")) return false;
    p.forwardAudio = Config::StringToBool(input, true);

    return true;
}

bool CommandHandler::AddProfileInteractive(const std::string& configPath, ConfigFileData& cfg,
                                           ProfileConfig partial) {
    ConfigFile::StripInvalidProfiles(cfg.profiles);

    ProfileConfig p = partial;

    if (!p.host.empty() && !p.key.empty()) {
        if (p.name.empty()) p.name = p.host;
        p.name = MakeUniqueName(p.name, cfg.profiles);
    } else {
        std::cout << "Adding new profile (press Escape to cancel)" << std::endl;
        auto promptWithDefaults = [&p](const std::string& label, std::string& out, const std::string& def) {
            const std::string& effective =
                (label == "Host"   && !p.host.empty())  ? p.host :
                (label == "Key"    && !p.key.empty())   ? p.key  :
                def;
            return PromptLineImpl(label, out, effective);
        };
        if (!PromptProfileInteractive(promptWithDefaults, p, cfg.profiles)) {
            std::cout << "Cancelled." << std::endl;
            return false;
        }
    }

    cfg.profiles.push_back(p);
    if (!ConfigFile::Save(configPath, cfg)) {
        std::cerr << "Error: Failed to save config to " << configPath << std::endl;
        return false;
    }

    std::cout << "Profile '" << p.name << "' saved to " << configPath << std::endl;
    return true;
}

void CommandHandler::CmdAdd(const std::string& args) {
    if (!args.empty()) {
        std::istringstream ss(args);
        std::string name, host, key;
        ss >> name >> host >> key;

        if (name.empty() || host.empty() || key.empty()) {
            std::cout << "Usage: add <name> <host> <key> [port] [shortcut] [auto_connect]" << std::endl;
            std::cout << "       add  (no arguments for interactive wizard)" << std::endl;
            return;
        }

        ProfileConfig p;
        p.host = host;
        p.key = key;
        p.name = MakeUniqueName(name.empty() ? host : name, m_configData.profiles);

        std::string token;
        if (ss >> token) {
            try { p.port = std::stoi(token); } catch (...) { p.port = Config::DEFAULT_PORT; }
        }
        if (ss >> token) p.shortcut = token;
        if (ss >> token) p.autoConnect = Config::StringToBool(token);

        AppendProfile(p);
        return;
    }

    std::cout << "Adding new profile (press Escape to cancel)" << std::endl;

    ProfileConfig p;
    if (!PromptProfileInteractive(PromptLineImpl, p, m_configData.profiles)) {
        std::cout << "Cancelled." << std::endl;
        return;
    }

    AppendProfile(p);
}

void CommandHandler::CmdEdit(const std::string& args) {
    std::istringstream ss(args);
    std::string target, field, value;
    ss >> target >> field >> value;

    if (target.empty() || field.empty() || value.empty()) {
        std::cout << "Usage: edit <name or index> <field> <value>" << std::endl;
        std::cout << "Fields: name, host, port, key, shortcut, auto_connect, speech, mute_on_local_control, forward_nvda_sounds" << std::endl;
        return;
    }

    std::transform(field.begin(), field.end(), field.begin(), ::tolower);

    using FieldApplier = std::function<bool(ProfileSession&, const std::string&)>;
    static const std::unordered_map<std::string, FieldApplier> fieldAppliers = {
        {"name",    [](ProfileSession& s, const std::string& v) { s.config.name = v; return true; }},
        {"host",    [](ProfileSession& s, const std::string& v) { s.config.host = v; return true; }},
        {"port",    [](ProfileSession& s, const std::string& v) {
            try { s.config.port = std::stoi(v); return true; }
            catch (...) { std::cout << "Invalid port" << std::endl; return false; }
        }},
        {"key",      [](ProfileSession& s, const std::string& v) { s.config.key = v; return true; }},
        {"shortcut", [](ProfileSession& s, const std::string& v) { s.config.shortcut = v; return true; }},
        {"auto_connect", [](ProfileSession& s, const std::string& v) {
            s.config.autoConnect = Config::StringToBool(v); return true;
        }},
        {"speech", [](ProfileSession& s, const std::string& v) {
            s.config.speech = Config::StringToBool(v);
            if (s.connection) s.connection->SetSpeechEnabled(s.config.speech);
            return true;
        }},
        {"mute_on_local_control", [](ProfileSession& s, const std::string& v) {
            s.config.muteOnLocalControl = Config::StringToBool(v);
            if (s.connection) s.connection->SetMuteOnLocalControl(s.config.muteOnLocalControl);
            return true;
        }},
        {"forward_nvda_sounds", [](ProfileSession& s, const std::string& v) {
            s.config.forwardAudio = Config::StringToBool(v);
            if (s.connection) s.connection->SetForwardAudioEnabled(s.config.forwardAudio);
            return true;
        }},
    };

    auto it = fieldAppliers.find(field);
    if (it == fieldAppliers.end()) {
        std::cout << "Unknown field: " << field << std::endl;
        return;
    }

    std::lock_guard<std::mutex> operation(m_operationMutex);
    int idx = FindProfileIndex(target);
    if (idx < 0) {
        std::cout << "Profile not found: " << target << std::endl;
        return;
    }
    std::string name;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        if (!it->second(m_sessions[idx], value)) return;
        name = m_sessions[idx].config.name;
    }
    SaveConfig();
    NotifySessionsChanged();
    std::cout << "Profile [" << idx << "] " << name << " updated: " << field << " = " << value << std::endl;
}

void CommandHandler::CmdDelete(const std::string& args) {
    if (args.empty()) {
        std::cout << "Usage: delete <name or index>" << std::endl;
        return;
    }
    std::lock_guard<std::mutex> operation(m_operationMutex);
    int idx = FindProfileIndex(args);
    if (idx < 0) {
        std::cout << "Profile not found: " << args << std::endl;
        return;
    }

    DisconnectSession(idx);
    std::string name;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        name = m_sessions[idx].config.name;
        m_sessions.erase(m_sessions.begin() + idx);

        // The profiles after it have moved up by one.
        for (int i = idx; i < Config::isize(m_sessions); i++) {
            const auto& connection = m_sessions[i].connection;
            if (connection) connection->SetProfileIndex(i);
            MessageSender::SetNetworkClient(i, connection ? connection->GetClient() : nullptr);
        }
        AppState::ProfileRemoved(idx);
    }
    SaveConfig();
    NotifySessionsChanged();
    std::cout << "Profile '" << name << "' deleted" << std::endl;
}

void CommandHandler::CmdHelp() {
    std::cout << "Available commands:" << std::endl;
    std::cout << "  status              Show connection status for all profiles" << std::endl;
    std::cout << "  list (ls)           List all profiles with details" << std::endl;
    std::cout << "  connect [name|idx]  Connect a profile (or all disconnected)" << std::endl;
    std::cout << "  disconnect (dc) <name|idx>  Disconnect a profile" << std::endl;
    std::cout << "  add                 Add a new profile (interactive wizard)" << std::endl;
    std::cout << "  add <name> <host> <key> [port]"
#ifdef _WIN32
                 " [shortcut]"
#endif
                 " [auto_connect]" << std::endl;
    std::cout << "                      Add a new profile (one-liner)" << std::endl;
    std::cout << "  edit <name|idx> <field> <value>" << std::endl;
    std::cout << "                      Edit a profile field" << std::endl;
    std::cout << "  delete (rm) <name|idx>  Delete a profile" << std::endl;
    std::cout << "  save [name|idx]         Save current interactive connection as a profile" << std::endl;
    std::cout << "  clip                    Send local clipboard text to the active remote" << std::endl;
#ifdef _WIN32
    std::cout << "  reinstall-hook (hook)  Reinstall keyboard hook (fixes NVDA modifier after NVDA restart)" << std::endl;
#endif
    std::cout << "  help (?)            Show this help" << std::endl;
    std::cout << "  quit (exit)         Exit the application" << std::endl;
}

void CommandHandler::CmdSave(const std::string& args) {
    int idx = -1;
    if (!args.empty()) {
        idx = FindProfileIndex(args);
        if (idx < 0) {
            std::cout << "Profile not found: " << args << std::endl;
            return;
        }
    } else {
        const auto unsaved = FindSessions([](const ProfileSession& s) { return s.unsaved; });
        if (unsaved.empty()) {
            std::cout << "No unsaved connection found. Use: save <name or index>" << std::endl;
            return;
        }
        idx = unsaved.front();
    }

    ProfileSession session;
    std::vector<ProfileConfig> existing;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        session = m_sessions[idx];
        existing = m_configData.profiles;
    }
    if (session.config.host.empty() || session.config.key.empty()) {
        std::cout << "Session [" << idx << "] has no host or key — cannot save." << std::endl;
        return;
    }
    if (!session.unsaved) {
        std::cout << "Session [" << idx << "] '" << session.config.name << "' is already saved as a profile." << std::endl;
        return;
    }

    std::string name;
    if (!PromptLine("Profile name", name, session.config.host)) return;
    name = MakeUniqueName(name, existing);
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        m_sessions[idx].config.name = name;
        m_sessions[idx].unsaved = false;
    }
    SaveConfig();
    NotifySessionsChanged();
    std::cout << "Session saved as profile [" << idx << "] '" << name << "'" << std::endl;
}

void CommandHandler::CmdClip() {
    std::string text = Clipboard::GetText();
    if (text.empty()) {
        std::cout << "Clipboard is empty." << std::endl;
        return;
    }
    std::cout << (MessageSender::SendClipboardText(text) ? "Clipboard sent to remote."
                                                         : "Not connected to any profile.") << std::endl;
}

void CommandHandler::CmdReinstallHook() {
    if (!m_reinstallHookCallback) return;
    std::cout << "Reinstalling keyboard hook..." << std::endl;
    m_reinstallHookCallback();
}

int CommandHandler::FindProfileIndex(const std::string& nameOrIndex) {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    try {
        int idx = std::stoi(nameOrIndex);
        if (idx >= 0 && idx < Config::isize(m_sessions)) {
            return idx;
        }
    } catch (...) {}

    std::string lower = nameOrIndex;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    for (int i = 0; i < Config::isize(m_sessions); i++) {
        std::string pname = m_sessions[i].config.name;
        std::transform(pname.begin(), pname.end(), pname.begin(), ::tolower);
        if (pname == lower) return i;
    }
    return -1;
}

void CommandHandler::AppendProfile(const ProfileConfig& p) {
    std::lock_guard<std::mutex> operation(m_operationMutex);
    int index;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        index = Config::isize(m_sessions);
        m_sessions.push_back({p, nullptr, false});
    }
    SaveConfig();
    std::cout << "Profile added: [" << index << "] " << p.name << std::endl;
}

void CommandHandler::SetSpeechReader(const std::string& id) {
    if (!Speech::SetReader(id)) return;
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        m_configData.speakThrough = id;
    }
    SaveConfig();
}

void CommandHandler::SetDirectNvda(bool direct) {
    Speech::SetDirectNvda(direct);
    {
        std::lock_guard<std::mutex> lock(m_sessionsMutex);
        m_configData.directNvdaSpeech = direct;
    }
    SaveConfig();
}

void CommandHandler::SaveConfig() {
    std::lock_guard<std::mutex> lock(m_sessionsMutex);
    m_configData.profiles.clear();
    for (const auto& session : m_sessions) {
        if (!session.unsaved) m_configData.profiles.push_back(session.config);
    }

    if (m_configPath.empty()) {
        m_configPath = ConfigFile::DefaultPath();
        std::cout << "Creating config file: " << m_configPath << std::endl;
    }
    if (ConfigFile::Save(m_configPath, m_configData)) {
        DEBUG_INFO("CONFIG", "Config saved to: " + m_configPath);
    } else {
        std::cerr << "Warning: Failed to save config to " << m_configPath << std::endl;
    }
}
