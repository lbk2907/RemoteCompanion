#include "CommandHandler.h"
#include "Config.h"
#include "Debug.h"
#include "Input.h"
#include "Clipboard.h"
#include "MessageSender.h"
#include "Speech.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <unordered_map>
#ifdef _WIN32
#include <windows.h>
extern DWORD g_mainThreadId;
#endif

namespace {
    constexpr const char* NO_VOICES = "This computer has no voices the program can use, or the speech is off.";

    std::string Lowered(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    bool SameText(const std::string& a, const std::string& b) {
        return Lowered(a) == Lowered(b);
    }

    std::optional<int> ToNumber(const std::string& text) {
        int number = 0;
        const char* end = text.data() + text.size();
        const auto [stop, error] = std::from_chars(text.data(), end, number);
        if (error != std::errc() || stop != end) return std::nullopt;
        return number;
    }

    Config::ValidationResult CheckPort(const std::string& text) {
        const auto port = ToNumber(text);
        if (!port) return {false, Config::ERROR_PORT_INVALID};
        return Config::Validator::ValidatePort(*port);
    }

    // Says what is wrong with a value that was typed, if anything is.
    bool Accept(const Config::ValidationResult& result) {
        if (!result) std::cout << result.errorMessage << std::endl;
        return result;
    }
}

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
            return s.empty() ? Config::ValidationResult{true} : CheckPort(s);
        };
        while (true) {
            if (!GetValidatedInput(prompt, input, validator, Config::TrimWhitespace)) return false;
            if (input.empty()) {
                result = defaultValue;
                std::cout << "Using default port: " << defaultValue << "\n\n";
                return true;
            }
            result = *ToNumber(input);
            std::cout << "Port: " << result << "\n\n";
            return true;
        }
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

CommandHandler::CommandHandler(ProfileList& profiles) : m_profiles(profiles) {}

void CommandHandler::SetReinstallHookCallback(std::function<void()> callback) {
    m_reinstallHookCallback = std::move(callback);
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

    return m_profiles.ConnectNew(p);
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
        {{"move", "mv"},                [](CommandHandler& h, const std::string& a){ h.CmdMove(a); }},
        {{"delete", "rm"},              [](CommandHandler& h, const std::string& a){ h.CmdDelete(a); }},
        {{"save"},                      [](CommandHandler& h, const std::string& a){ h.CmdSave(a); }},
        {{"clip"},                      [](CommandHandler& h, const std::string&)  { h.CmdClip(); }},
        {{"speak-through"},             [](CommandHandler& h, const std::string& a){ h.CmdSpeakThrough(a); }},
        {{"voices"},                    [](CommandHandler& h, const std::string&)  { h.CmdVoices(); }},
        {{"voice"},                     [](CommandHandler& h, const std::string& a){ h.CmdVoice(a); }},
        {{"speed"},                     [](CommandHandler& h, const std::string& a) {
            h.CmdVoiceNumber("Speed", &VoiceSettings::speed, a);
        }},
        {{"pitch"},                     [](CommandHandler& h, const std::string& a) {
            h.CmdVoiceNumber("Pitch", &VoiceSettings::pitch, a);
        }},
        {{"volume"},                    [](CommandHandler& h, const std::string& a) {
            h.CmdVoiceNumber("Volume", &VoiceSettings::volume, a);
        }},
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
    const auto profiles = m_profiles.GetStatus();
    const auto connected = std::count_if(profiles.begin(), profiles.end(),
                                         [](const ProfileStatus& p) { return p.IsConnected(); });
    std::cout << "Profiles: " << profiles.size() << " total, " << connected << " connected" << std::endl;
    if (const std::string path = m_profiles.GetConfigPath(); !path.empty()) {
        std::cout << "Config: " << path << std::endl;
    }
    for (int i = 0; i < Config::isize(profiles); i++) {
        const auto& [id, p, state, unsaved, problem] = profiles[i];
        std::cout << "  [" << i << "] " << p.name
                  << " - " << p.host << ":" << p.port
                  << " - " << (state == ProfileState::Connected  ? "CONNECTED" :
                               state == ProfileState::Connecting ? "CONNECTING" :
                               state == ProfileState::Retrying   ? "RECONNECTING" : "DISCONNECTED")
                  << (p.autoConnect ? "" : " (manual)")
                  << std::endl;
    }
}

void CommandHandler::CmdList() {
    const auto profiles = m_profiles.GetStatus();
    if (profiles.empty()) {
        std::cout << "No profiles configured" << std::endl;
        return;
    }
    for (int i = 0; i < Config::isize(profiles); i++) {
        const auto& p = profiles[i].config;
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
    if (args.empty()) {
        m_profiles.ConnectAll();
    } else if (const auto profile = FindProfileOrSay(args)) {
        m_profiles.Connect(profile->id);
    }
}

void CommandHandler::CmdDisconnect(const std::string& args) {
    if (args.empty()) {
        std::cout << "Usage: disconnect <name or index>" << std::endl;
    } else if (const auto profile = FindProfileOrSay(args)) {
        m_profiles.Disconnect(profile->id);
    }
}

static bool PromptLine(const std::string& prompt, std::string& out, const std::string& defaultValue) {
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
        ProfileConfig& p) {
    std::string input;

    if (!prompt("Name (optional)", input, "")) return false;
    p.name = input;

    if (!prompt("Host", input, "")) return false;
    if (input.empty()) { std::cout << "Host is required." << std::endl; return false; }
    p.host = input;

    do {
        if (!prompt("Port", input, std::to_string(p.port))) return false;
        input = Config::TrimWhitespace(input);
    } while (!Accept(CheckPort(input)));
    p.port = *ToNumber(input);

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
    ConfigFile::StripBlankProfiles(cfg.profiles);

    ProfileConfig p = partial;

    if (!p.host.empty() && !p.key.empty()) {
        // Everything that is needed was given.
    } else {
        std::cout << "Adding new profile (press Escape to cancel)" << std::endl;
        auto promptWithDefaults = [&p](const std::string& label, std::string& out, const std::string& def) {
            const std::string& effective =
                (label == "Host"   && !p.host.empty())  ? p.host :
                (label == "Key"    && !p.key.empty())   ? p.key  :
                def;
            return PromptLine(label, out, effective);
        };
        if (!PromptProfileInteractive(promptWithDefaults, p)) {
            std::cout << "Cancelled." << std::endl;
            return false;
        }
    }

    p.name = MakeUniqueName(p.name.empty() ? p.host : p.name, cfg.profiles);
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
        p.name = name;

        std::string token;
        if (ss >> token) {
            if (!Accept(CheckPort(token))) return;
            p.port = *ToNumber(token);
        }
        if (ss >> token) p.shortcut = token;
        if (ss >> token) p.autoConnect = Config::StringToBool(token);

        AppendProfile(p);
        return;
    }

    std::cout << "Adding new profile (press Escape to cancel)" << std::endl;

    ProfileConfig p;
    if (!PromptProfileInteractive(PromptLine, p)) {
        std::cout << "Cancelled." << std::endl;
        return;
    }

    AppendProfile(p);
}

// The words of a line, each with the place where it starts.
static std::vector<std::pair<std::string, size_t>> SplitWords(const std::string& line) {
    std::vector<std::pair<std::string, size_t>> words;
    size_t start = line.find_first_not_of(" \t");
    while (start != std::string::npos) {
        const size_t end = std::min(line.find_first_of(" \t", start), line.size());
        words.push_back({line.substr(start, end - start), start});
        start = line.find_first_not_of(" \t", end);
    }
    return words;
}

void CommandHandler::CmdEdit(const std::string& args) {
    using FieldApplier = std::function<bool(ProfileConfig&, const std::string&)>;
    static const std::unordered_map<std::string, FieldApplier> fieldAppliers = {
        {"name",    [](ProfileConfig& p, const std::string& v) { p.name = v; return true; }},
        {"host",    [](ProfileConfig& p, const std::string& v) {
            if (!Accept(Config::Validator::ValidateHost(v))) return false;
            p.host = v;
            return true;
        }},
        {"port",    [](ProfileConfig& p, const std::string& v) {
            if (!Accept(CheckPort(v))) return false;
            p.port = *ToNumber(v);
            return true;
        }},
        {"key",      [](ProfileConfig& p, const std::string& v) {
            if (!Accept(Config::Validator::ValidateKey(v))) return false;
            p.key = v;
            return true;
        }},
        {"shortcut", [](ProfileConfig& p, const std::string& v) {
            p.shortcut = SameText(v, "none") ? "" : v;
            return true;
        }},
        {"auto_connect", [](ProfileConfig& p, const std::string& v) {
            p.autoConnect = Config::StringToBool(v); return true;
        }},
        {"speech", [](ProfileConfig& p, const std::string& v) {
            p.speech = Config::StringToBool(v);
            return true;
        }},
        {"mute_on_local_control", [](ProfileConfig& p, const std::string& v) {
            p.muteOnLocalControl = Config::StringToBool(v);
            return true;
        }},
        {"forward_nvda_sounds", [](ProfileConfig& p, const std::string& v) {
            p.forwardAudio = Config::StringToBool(v);
            return true;
        }},
    };

    const auto words = SplitWords(args);
    if (words.size() < 3) {
        std::cout << "Usage: edit <name or index> <field> <value>" << std::endl;
        std::cout << "Fields: name, host, port, key, shortcut (none for no shortcut), auto_connect, speech, "
                     "mute_on_local_control, forward_nvda_sounds" << std::endl;
        return;
    }

    // The name of the profile and the value can have spaces. The field is the first word that is one and that has
    // the name of a profile in front of it.
    std::optional<ProfileStatus> profile;
    std::string field, value, notFound;
    for (size_t i = 1; i + 1 < words.size() && !profile; i++) {
        field = Lowered(words[i].first);
        if (!fieldAppliers.count(field)) continue;
        const std::string target = Config::TrimWhitespace(args.substr(0, words[i].second));
        profile = FindProfile(target);
        value = args.substr(words[i + 1].second);
        if (notFound.empty()) notFound = target;
    }
    if (!profile) {
        std::cout << (notFound.empty() ? "Unknown field: " + words[1].first : "Profile not found: " + notFound)
                  << std::endl;
        return;
    }
    ProfileConfig changed = profile->config;
    if (!fieldAppliers.at(field)(changed, value)) return;
    const bool otherServer = m_profiles.Edit(profile->id, changed);
    std::cout << "Profile " << profile->config.name << " updated: " << field << " = " << value
              << (otherServer && profile->CanDisconnect() ? ". It is used the next time you connect." : "")
              << std::endl;
}

void CommandHandler::CmdMove(const std::string& args) {
    constexpr int WHOLE_LIST = 1'000'000;  // Move stops at the end of the list
    static const std::unordered_map<std::string, int> steps = {
        {"up", -1}, {"down", 1}, {"top", -WHOLE_LIST}, {"bottom", WHOLE_LIST},
    };
    // The last word says where to. What is before it is the profile, whose name can have spaces.
    const auto words = SplitWords(args);
    const auto step = words.size() < 2 ? steps.end() : steps.find(Lowered(words.back().first));
    if (step == steps.end()) {
        std::cout << "Usage: move <name or index> <up, down, top or bottom>" << std::endl;
        return;
    }
    const auto profile = FindProfileOrSay(Config::TrimWhitespace(args.substr(0, words.back().second)));
    if (!profile) return;
    if (m_profiles.Move(profile->id, step->second)) {
        SayPlace("Profile moved", profile->id);
    } else {
        std::cout << "Profile '" << profile->config.name << "' is already at the "
                  << (step->second < 0 ? "top" : "bottom") << std::endl;
    }
}

void CommandHandler::CmdDelete(const std::string& args) {
    if (args.empty()) {
        std::cout << "Usage: delete <name or index>" << std::endl;
        return;
    }
    if (const auto profile = FindProfileOrSay(args)) {
        m_profiles.Delete(profile->id);
        std::cout << "Profile '" << profile->config.name << "' deleted" << std::endl;
    }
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
    std::cout << "                      Edit a profile field (shortcut none: no shortcut)" << std::endl;
    std::cout << "  move (mv) <name|idx> <up|down|top|bottom>" << std::endl;
    std::cout << "                      Move a profile in the list" << std::endl;
    std::cout << "  delete (rm) <name|idx>  Delete a profile" << std::endl;
    std::cout << "  save [name|idx]         Save current interactive connection as a profile" << std::endl;
    std::cout << "  clip                    Send local clipboard text to the active remote" << std::endl;
    std::cout << "  speak-through [name]    What speaks: a screen reader, or a voice of this computer" << std::endl;
    std::cout << "  voices                  List the voices to choose from" << std::endl;
    std::cout << "  voice [name|idx|default]  Choose the voice" << std::endl;
    std::cout << "  speed [-10 to 10]       Set the speed of the voice" << std::endl;
    std::cout << "  pitch [-10 to 10]       Set the pitch of the voice" << std::endl;
    std::cout << "  volume [0 to 100]       Set the volume of the voice" << std::endl;
#ifdef _WIN32
    std::cout << "  reinstall-hook (hook)  Reinstall keyboard hook (fixes NVDA modifier after NVDA restart)" << std::endl;
#endif
    std::cout << "  help (?)            Show this help" << std::endl;
    std::cout << "  quit (exit)         Exit the application" << std::endl;
}

void CommandHandler::CmdSave(const std::string& args) {
    std::optional<ProfileStatus> profile;
    if (!args.empty()) {
        profile = FindProfileOrSay(args);
        if (!profile) return;
    } else {
        for (const auto& p : m_profiles.GetStatus()) {
            if (p.unsaved && !profile) profile = p;
        }
        if (!profile) {
            std::cout << "No unsaved connection found. Use: save <name or index>" << std::endl;
            return;
        }
    }
    if (!profile->unsaved) {
        std::cout << "'" << profile->config.name << "' is already saved as a profile." << std::endl;
        return;
    }

    std::string name;
    if (!PromptLine("Profile name", name, profile->config.host)) return;
    m_profiles.Keep(profile->id, name);
    std::cout << "Saved as profile '" << name << "'" << std::endl;
}

void CommandHandler::CmdClip() {
    const auto text = Clipboard::GetText();
    if (!text) {
        std::cout << "Another program is using the clipboard. Try again." << std::endl;
        return;
    }
    if (text->empty()) {
        std::cout << "Clipboard is empty." << std::endl;
        return;
    }
    std::cout << (MessageSender::SendClipboardText(*text) ? "Clipboard sent to remote."
                                                          : "Not connected to any profile.") << std::endl;
}

void CommandHandler::CmdReinstallHook() {
    if (!m_reinstallHookCallback) return;
    std::cout << "Reinstalling keyboard hook..." << std::endl;
    m_reinstallHookCallback();
}

std::optional<ProfileStatus> CommandHandler::FindProfile(const std::string& nameOrIndex) const {
    const auto profiles = m_profiles.GetStatus();
    const auto number = ToNumber(nameOrIndex);
    if (number && *number >= 0 && *number < Config::isize(profiles)) return profiles[*number];
    for (const auto& profile : profiles) {
        if (SameText(profile.config.name, nameOrIndex)) return profile;
    }
    return std::nullopt;
}

std::optional<ProfileStatus> CommandHandler::FindProfileOrSay(const std::string& nameOrIndex) const {
    auto profile = FindProfile(nameOrIndex);
    if (!profile) std::cout << "Profile not found: " << nameOrIndex << std::endl;
    return profile;
}

void CommandHandler::AppendProfile(const ProfileConfig& p) {
    SayPlace("Profile added", m_profiles.Add(p));
}

void CommandHandler::SayPlace(const std::string& what, int id) const {
    const auto profiles = m_profiles.GetStatus();
    for (int i = 0; i < Config::isize(profiles); i++) {
        if (profiles[i].id == id) std::cout << what << ": [" << i << "] " << profiles[i].config.name << std::endl;
    }
}

void CommandHandler::CmdSpeakThrough(const std::string& args) {
    const auto& readers = Speech::Readers();
    if (args.empty()) {
        const std::string chosen = Speech::GetReader();
        for (const auto& reader : readers) {
            std::cout << "  " << reader.id << " - " << reader.name << (chosen == reader.id ? " (chosen)" : "")
                      << std::endl;
        }
        return;
    }
    const auto found = std::find_if(readers.begin(), readers.end(), [&](const Speech::Reader& r) {
        return SameText(r.id, args) || SameText(r.name, args);
    });
    if (found == readers.end()) {
        std::cout << "There is no '" << args << "'. Type 'speak-through' for the list." << std::endl;
        return;
    }
    m_profiles.SetSpeechReader(found->id);
    std::cout << "Speaking through: " << found->name << std::endl;
}

void CommandHandler::CmdVoices() {
    const auto voices = Speech::GetVoices();
    if (voices.system.empty()) {
        std::cout << NO_VOICES << std::endl;
        return;
    }
    const std::string chosen = Speech::GetVoice().name;
    std::cout << voices.system << " voices:" << std::endl;
    std::cout << "  default - the one the system uses" << (chosen.empty() ? " (chosen)" : "") << std::endl;
    for (int i = 0; i < Config::isize(voices.names); i++) {
        std::cout << "  [" << i << "] " << voices.names[i] << (chosen == voices.names[i] ? " (chosen)" : "")
                  << std::endl;
    }
}

void CommandHandler::CmdVoice(const std::string& args) {
    VoiceSettings voice = Speech::GetVoice();
    if (args.empty()) {
        std::cout << "Voice: " << (voice.name.empty() ? "default" : voice.name) << std::endl;
        return;
    }
    if (SameText(args, "default")) {
        voice.name.clear();
    } else {
        const auto voices = Speech::GetVoices();
        if (voices.system.empty()) {
            std::cout << NO_VOICES << std::endl;
            return;
        }
        // A number, a whole name, or a part of a name that only one voice has.
        std::vector<std::string> matches;
        const auto number = ToNumber(args);
        if (number && *number >= 0 && *number < Config::isize(voices.names)) {
            matches = {voices.names[*number]};
        } else {
            for (const auto& name : voices.names) {
                if (SameText(name, args)) {
                    matches = {name};
                    break;
                }
                if (Lowered(name).find(Lowered(args)) != std::string::npos) matches.push_back(name);
            }
        }
        if (matches.empty()) {
            std::cout << "There is no voice '" << args << "'. Type 'voices' for the list." << std::endl;
            return;
        }
        if (matches.size() > 1) {
            std::cout << "More than one voice has '" << args << "' in its name:" << std::endl;
            for (const auto& name : matches) std::cout << "  " << name << std::endl;
            return;
        }
        voice.name = matches.front();
    }
    m_profiles.SetVoice(voice);
    std::cout << "Voice: " << (voice.name.empty() ? "default" : voice.name) << std::endl;
}

void CommandHandler::CmdVoiceNumber(const char* what, int VoiceSettings::* setting, const std::string& args) {
    VoiceSettings voice = Speech::GetVoice();
    if (!args.empty()) {
        const auto number = ToNumber(args);
        VoiceSettings wanted = voice;
        if (number) wanted.*setting = *number;
        wanted.KeepInRange();
        if (!number || wanted.*setting != *number) {
            const bool isVolume = setting == &VoiceSettings::volume;
            std::cout << what << " is a whole number from " << (isVolume ? 0 : VoiceSettings::LOWEST) << " to "
                      << (isVolume ? VoiceSettings::LOUDEST : VoiceSettings::HIGHEST) << "." << std::endl;
            return;
        }
        voice = wanted;
        m_profiles.SetVoice(voice);
    }
    std::cout << what << ": " << voice.*setting << std::endl;
}
