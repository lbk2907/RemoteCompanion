#include <algorithm>
#include <cstdio>
#include <iostream>
#include <cstdlib>
#include <csignal>
#include <atomic>
#include <unordered_map>
#include <vector>
#include <functional>
#include <optional>
#include "CommandHandler.h"
#include "ConfigFile.h"
#include "Debug.h"
#include "Audio.h"
#include "Speech.h"
#include "Config.h"

#include "KeyboardState.h"
#include "KeyboardHandler.h"
#include "ProfileList.h"
#include "SingleInstance.h"
#ifdef _WIN32
    #include "KeyboardHook.h"
    #include "MainWindow.h"
    #include "TrayIcon.h"
    #include "VoiceDialog.h"
    #include "WideText.h"
    #include <windows.h>
    #include <shellapi.h>
    #include <io.h>
    #include <fcntl.h>
#else
    #include "LinuxKeyboardGrab.h"
    #include <unistd.h>
#endif

std::atomic<bool> g_shutdown(false);

#ifdef _WIN32
DWORD g_mainThreadId = 0;
BOOL WINAPI consoleHandler(DWORD signal) {
    if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT || signal == CTRL_CLOSE_EVENT) {
        DEBUG_INFO("MAIN", "Received shutdown signal, initiating graceful shutdown...");
        g_shutdown = true;
        if (g_mainThreadId != 0) {
            PostThreadMessage(g_mainThreadId, WM_QUIT, 0, 0);
        }
        return TRUE;
    }
    return FALSE;
}
#endif

enum class Command { Connect, CreateConfig, AddProfile, Help };

struct CommandLineArgs {
    Command command = Command::Connect;
    std::string helpTopic;

    std::string host;
    int port = Config::DEFAULT_PORT;
    std::string key;
    std::string shortcut;
    std::string cycleShortcut;
    std::string cyclePreviousShortcut;
    bool speechEnabled = true;
    bool audioEnabled = true;
    bool console = false;
    bool backgroundMode = false;
    bool noBackground = false;
    bool hasConnectionParams = false;
    bool portSet = false;
    Debug::Level debugLevel = Debug::LEVEL_WARNING;
    bool debugEnabled = false;

    std::string configPath;

    ProfileConfig newProfile;

    std::vector<std::string> errors;

    void addError(const std::string& e) { errors.push_back(e); }
    bool hasErrors() const { return !errors.empty(); }
    std::string errorString() const {
        std::string out;
        for (const auto& e : errors) out += "Error: " + e + "\n";
        out += "Use 'help' for usage information\n";
        return out;
    }
};

using OptHandler = std::function<bool(CommandLineArgs&, int&, int, char**)>;
using OptMap     = std::unordered_map<std::string, OptHandler>;

static bool requireNext(int& i, int argc, char** argv,
                         const std::string& flag, std::string& out) {
    if (i + 1 >= argc) { std::cerr << flag << " requires an argument\n"; return false; }
    out = argv[++i];
    return true;
}

static OptHandler stringOpt(std::string CommandLineArgs::* m, const std::string& flag,
                             std::function<Config::ValidationResult(const std::string&)> validator = nullptr,
                             bool marksConnection = false) {
    return [m, flag, validator, marksConnection](CommandLineArgs& a, int& i, int argc, char** argv) {
        std::string v;
        if (!requireNext(i, argc, argv, flag, v)) { a.addError(flag + " requires an argument"); return false; }
        if (validator) { auto r = validator(v); if (!r) { a.addError(r.errorMessage); return false; } }
        a.*m = std::move(v);
        if (marksConnection) a.hasConnectionParams = true;
        return true;
    };
}

static OptHandler profileStringOpt(std::string ProfileConfig::* m, const std::string& flag) {
    return [m, flag](CommandLineArgs& a, int& i, int argc, char** argv) {
        std::string v;
        if (!requireNext(i, argc, argv, flag, v)) { a.addError(flag + " requires an argument"); return false; }
        a.newProfile.*m = std::move(v);
        return true;
    };
}

static OptHandler portOpt(bool marksConnection) {
    return [marksConnection](CommandLineArgs& a, int& i, int argc, char** argv) {
        std::string v;
        if (!requireNext(i, argc, argv, "--port", v)) { a.addError("--port requires a number"); return false; }
        try {
            int port = std::stoi(v);
            auto r = Config::Validator::ValidatePort(port);
            if (!r) { a.addError(r.errorMessage); return false; }
            a.port = port;
            a.portSet = true;
            if (marksConnection) a.hasConnectionParams = true;
            return true;
        } catch (...) { a.addError("Invalid port: " + v); return false; }
    };
}

static OptHandler profilePortOpt() {
    return [](CommandLineArgs& a, int& i, int argc, char** argv) {
        std::string v;
        if (!requireNext(i, argc, argv, "--port", v)) { a.addError("--port requires a number"); return false; }
        try {
            int port = std::stoi(v);
            auto r = Config::Validator::ValidatePort(port);
            if (!r) { a.addError(r.errorMessage); return false; }
            a.newProfile.port = port;
            return true;
        } catch (...) { a.addError("Invalid port: " + v); return false; }
    };
}

static OptHandler boolOpt(bool CommandLineArgs::* m, bool val) {
    return [m, val](CommandLineArgs& a, int&, int, char**) { a.*m = val; return true; };
}

static OptHandler debugOpt(Debug::Level level) {
    return [level](CommandLineArgs& a, int&, int, char**) {
        a.debugEnabled = true; a.debugLevel = level; return true;
    };
}

static OptHandler profileBoolOpt(bool ProfileConfig::* m, bool val) {
    return [m, val](CommandLineArgs& a, int&, int, char**) { a.newProfile.*m = val; return true; };
}

static void parseOpts(CommandLineArgs& args, int& i, int argc, char** argv, const OptMap& opts) {
    for (; i < argc; ++i) {
        std::string arg(argv[i]);
        auto it = opts.find(arg);
        if (it != opts.end()) it->second(args, i, argc, argv);
        else args.addError("Unknown option: " + arg);
    }
}

static void parseCreateConfig(CommandLineArgs& args, int startIdx, int argc, char** argv) {
    args.command = Command::CreateConfig;
    OptMap opts = {
        {"-c",       stringOpt(&CommandLineArgs::configPath, "-c")},
        {"--config", stringOpt(&CommandLineArgs::configPath, "--config")},
    };
    int i = startIdx;
    parseOpts(args, i, argc, argv, opts);
}

static void parseAddProfile(CommandLineArgs& args, int startIdx, int argc, char** argv) {
    args.command = Command::AddProfile;
    OptMap opts = {
        {"-c",         stringOpt(&CommandLineArgs::configPath, "-c")},
        {"--config",   stringOpt(&CommandLineArgs::configPath, "--config")},
        {"-n",         profileStringOpt(&ProfileConfig::name,     "-n")},
        {"--name",     profileStringOpt(&ProfileConfig::name,     "--name")},
        {"-h",         profileStringOpt(&ProfileConfig::host,     "-h")},
        {"--host",     profileStringOpt(&ProfileConfig::host,     "--host")},
        {"-p",         profilePortOpt()},
        {"--port",     profilePortOpt()},
        {"-k",         profileStringOpt(&ProfileConfig::key,      "-k")},
        {"--key",      profileStringOpt(&ProfileConfig::key,      "--key")},
        {"-s",            profileStringOpt(&ProfileConfig::shortcut, "-s")},
        {"--shortcut",    profileStringOpt(&ProfileConfig::shortcut, "--shortcut")},
        {"--auto-connect",    profileBoolOpt(&ProfileConfig::autoConnect,       true)},
        {"--no-auto-connect", profileBoolOpt(&ProfileConfig::autoConnect,       false)},
        {"--speech",          profileBoolOpt(&ProfileConfig::speech,            true)},
        {"--no-speech",       profileBoolOpt(&ProfileConfig::speech,            false)},
        {"--mute",            profileBoolOpt(&ProfileConfig::muteOnLocalControl, true)},
        {"--no-mute",         profileBoolOpt(&ProfileConfig::muteOnLocalControl, false)},
        {"--sounds",          profileBoolOpt(&ProfileConfig::forwardAudio,      true)},
        {"--no-sounds",       profileBoolOpt(&ProfileConfig::forwardAudio,      false)},
    };
    int i = startIdx;
    parseOpts(args, i, argc, argv, opts);
}

static void parseConnect(CommandLineArgs& args, int startIdx, int argc, char** argv) {
    args.command = Command::Connect;
    OptMap opts = {
        {"-h",              stringOpt(&CommandLineArgs::host, "-h", Config::Validator::ValidateHost, true)},
        {"--host",          stringOpt(&CommandLineArgs::host, "--host", Config::Validator::ValidateHost, true)},
        {"-p",              portOpt(true)},
        {"--port",          portOpt(true)},
        {"-k",              stringOpt(&CommandLineArgs::key, "-k", Config::Validator::ValidateKey, true)},
        {"--key",           stringOpt(&CommandLineArgs::key, "--key", Config::Validator::ValidateKey, true)},
        {"-s",              stringOpt(&CommandLineArgs::shortcut, "-s", nullptr, true)},
        {"--shortcut",      stringOpt(&CommandLineArgs::shortcut, "--shortcut", nullptr, true)},
        {"--cycle-shortcut",stringOpt(&CommandLineArgs::cycleShortcut, "--cycle-shortcut")},
        {"--cycle-previous-shortcut",
                            stringOpt(&CommandLineArgs::cyclePreviousShortcut, "--cycle-previous-shortcut")},
        {"-c",              stringOpt(&CommandLineArgs::configPath, "-c")},
        {"--config",        stringOpt(&CommandLineArgs::configPath, "--config")},
        {"-d",              debugOpt(Debug::LEVEL_INFO)},
        {"--debug",         debugOpt(Debug::LEVEL_INFO)},
        {"-v",              debugOpt(Debug::LEVEL_VERBOSE)},
        {"--verbose",       debugOpt(Debug::LEVEL_VERBOSE)},
        {"-t",              debugOpt(Debug::LEVEL_TRACE)},
        {"--trace",         debugOpt(Debug::LEVEL_TRACE)},
        {"--no-speech",     boolOpt(&CommandLineArgs::speechEnabled, false)},
        {"--no-audio",      boolOpt(&CommandLineArgs::audioEnabled,  false)},
        {"--console",       boolOpt(&CommandLineArgs::console, true)},
        {"-b",              boolOpt(&CommandLineArgs::backgroundMode, true)},
        {"--background",    boolOpt(&CommandLineArgs::backgroundMode, true)},
        {"--no-background", boolOpt(&CommandLineArgs::noBackground,  true)},
    };
    int i = startIdx;
    parseOpts(args, i, argc, argv, opts);

    if (args.hasConnectionParams) {
        if (args.host.empty())
            args.addError("--host is required when using connection options");
        if (args.key.empty())
            args.addError("--key is required when using connection options");
    }
}

CommandLineArgs parseArguments(int argc, char* argv[]) {
    CommandLineArgs args;
    if (argc < 2) { parseConnect(args, 1, argc, argv); return args; }

    std::string first(argv[1]);
    if      (first == "connect")       parseConnect(args, 2, argc, argv);
    else if (first == "create-config") parseCreateConfig(args, 2, argc, argv);
    else if (first == "add-profile")   parseAddProfile(args, 2, argc, argv);
    else if (first == "help") {
        args.command = Command::Help;
        if (argc > 2) args.helpTopic = argv[2];
    }
    else                               parseConnect(args, 1, argc, argv);

    return args;
}

static void printHelpRun(const char* prog) {
    std::cout << "Usage: " << prog << " connect [OPTIONS]\n\n";
    std::cout << "Connection Options:\n";
    std::cout << "  -h, --host HOST           Server hostname or IP address\n";
    std::cout << "  -p, --port PORT           Server port (default: " << Config::DEFAULT_PORT << ")\n";
    std::cout << "  -k, --key KEY             Connection key/channel\n";
    std::cout << "  -s, --shortcut KEY        Per-profile toggle shortcut\n";
    std::cout << "      --cycle-shortcut KEY  Shortcut for the next computer (default: "
              << Config::DEFAULT_CYCLE_SHORTCUT << ")\n";
    std::cout << "      --cycle-previous-shortcut KEY\n";
    std::cout << "                            Shortcut for the previous computer (default: "
              << Config::DEFAULT_CYCLE_PREVIOUS_SHORTCUT << ")\n\n";
    std::cout << "Config:\n";
    std::cout << "  -c, --config PATH         Path to config file (default: auto-detect)\n\n";
    std::cout << "Output:\n";
    std::cout << "      --no-speech           Disable speech synthesis\n";
    std::cout << "      --no-audio            Disable audio feedback\n";
#ifdef _WIN32
    std::cout << "\nWindow:\n";
    std::cout << "      --console             Use the program in a console, without its window and icon\n";
    std::cout << "  -b, --background          Start minimized to the system tray\n";
    std::cout << "      --no-background       Start with the window, whatever the settings say\n\n";
    std::cout << "Debug (what it shows needs --console):\n";
#else
    std::cout << "\nDebug:\n";
#endif
    std::cout << "  -d, --debug               INFO level logging\n";
    std::cout << "  -v, --verbose             VERBOSE level logging\n";
    std::cout << "  -t, --trace               TRACE level logging\n\n";
    std::cout << "Config file locations (in order):\n";
    std::cout << "  1. Current directory\n";
#ifdef _WIN32
    std::cout << "  2. %APPDATA%\\RemoteCompanion\\\n";
#else
    std::cout << "  2. ~/.config/RemoteCompanion/\n";
#endif
#ifdef _WIN32
    std::cout << "\nCommands to type with --console:\n";
#else
    std::cout << "\nCommands to type while it runs:\n";
#endif
    std::cout << "  help, status, connect, disconnect, add, edit, move, delete, quit\n";
}

static void printHelpCreateConfig(const char* prog) {
    std::cout << "Usage: " << prog << " create-config [-c PATH]\n\n";
    std::cout << "Creates a config file with every setting in it and exits. It never replaces a file.\n\n";
    std::cout << "Options:\n";
    std::cout << "  -c, --config PATH  Where to write the file (default: remotecompanion.json)\n";
}

static void printHelpAddProfile(const char* prog) {
    std::cout << "Usage: " << prog << " add-profile [OPTIONS]\n\n";
    std::cout << "Adds a new profile to the config file and exits.\n";
    std::cout << "Any option not supplied is prompted interactively.\n\n";
    std::cout << "Options:\n";
    std::cout << "  -c, --config PATH         Config file to modify (default: auto-detect)\n";
    std::cout << "  -n, --name NAME           Profile display name (default: host)\n";
    std::cout << "  -h, --host HOST           Server hostname or IP address\n";
    std::cout << "  -p, --port PORT           Server port (default: " << Config::DEFAULT_PORT << ")\n";
    std::cout << "  -k, --key KEY             Connection key\n";
    std::cout << "  -s, --shortcut KEY        Per-profile toggle shortcut\n";
    std::cout << "      --auto-connect        Auto-connect on startup (default)\n";
    std::cout << "      --no-auto-connect     Disable auto-connect\n";
    std::cout << "      --speech              Forward speech (default)\n";
    std::cout << "      --no-speech           Disable speech forwarding\n";
    std::cout << "      --mute                Mute while your keys are not sent to it\n";
    std::cout << "      --no-mute             Don't mute (default)\n";
    std::cout << "      --sounds              Forward NVDA sounds (default)\n";
    std::cout << "      --no-sounds           Disable sound forwarding\n";
}

void printHelp(const char* prog, const std::string& topic = "") {
    std::cout << Config::APP_NAME << " - " << Config::APP_DESCRIPTION << "\n\n";
    if (topic == "connect")        { printHelpRun(prog);          return; }
    if (topic == "create-config")  { printHelpCreateConfig(prog); return; }
    if (topic == "add-profile")    { printHelpAddProfile(prog);   return; }

    std::cout << "Usage: " << prog << " [COMMAND] [OPTIONS]\n\n";
    std::cout << "Commands:\n";
    std::cout << "  connect         Start and connect (default when no command given)\n";
    std::cout << "  create-config   Create a default config file and exit\n";
    std::cout << "  add-profile     Add a profile to the config and exit\n";
    std::cout << "  help [COMMAND]  Show help for a command\n\n";
    std::cout << "Run '" << prog << " help <command>' for command-specific options.\n\n";
    printHelpRun(prog);
}

static std::optional<ProfileConfig> ProfileFromLegacyConfig(const ConfigFileData& cfg) {
    if (!cfg.profiles.empty()) return std::nullopt;
    if (!cfg.host || cfg.host->empty() || !cfg.key || cfg.key->empty()) return std::nullopt;
    ProfileConfig p;
    p.name = "default";
    p.host = *cfg.host;
    p.port = cfg.port.value_or(Config::DEFAULT_PORT);
    p.key = *cfg.key;
    if (cfg.shortcut) p.shortcut = *cfg.shortcut;
    p.autoConnect = true;
    return p;
}

void signalHandler(int signal) {
    if (signal == SIGINT) {
        DEBUG_INFO("MAIN", "Received SIGINT, initiating graceful shutdown...");
        g_shutdown = true;
#ifdef _WIN32
        PostQuitMessage(0);
#endif
    }
}

#ifdef _WIN32
// Windows 11 slows down programs that have no window in front, and with this one the speech and the keys too.
static void KeepFullSpeed() {
    // The program is built with the Windows 7 headers, which do not have this function yet.
    using SetInformation = BOOL(WINAPI*)(HANDLE process, int kind, void* information, DWORD size);
    constexpr int POWER_THROTTLING = 4;
    struct { ULONG version; ULONG controlled; ULONG state; } throttling = {1, 1, 0};  // of the speed: off
    const auto set = reinterpret_cast<SetInformation>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation"));
    if (set) set(GetCurrentProcess(), POWER_THROTTLING, &throttling, sizeof(throttling));
}

// The arguments in UTF-8. main gets them in the code page of the system, which does not have every letter.
static std::vector<std::string> ReadArguments() {
    std::vector<std::string> arguments;
    int count = 0;
    if (wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 0; i < count; i++) arguments.push_back(WideText::ToUtf8(wide[i]));
        LocalFree(wide);
    }
    return arguments;
}

static bool HasConsole() {
    DWORD process;
    return GetConsoleProcessList(&process, 1) > 0;
}

// For everything that is typed or shown in a console. The program does not always get one from Windows.
static void OpenConsole() {
    const DWORD output = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (!HasConsole() && output != FILE_TYPE_DISK && output != FILE_TYPE_PIPE && AllocConsole()) {
        FILE* stream;
        freopen_s(&stream, "CONIN$", "r", stdin);
        freopen_s(&stream, "CONOUT$", "w", stdout);
        freopen_s(&stream, "CONOUT$", "w", stderr);
        std::cout.clear();
        std::cerr.clear();
    }
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(consoleHandler, TRUE);
}

// Starts the program again with the same options, but without the console that it was started in. The console is
// free again then, and one that Windows made only for this program goes away.
static bool StartWithoutConsole() {
    std::wstring program(MAX_PATH, L'\0');
    DWORD length;
    while ((length = GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size()))) ==
           program.size()) {
        program.resize(program.size() * 2);
    }
    program.resize(length);

    STARTUPINFOW own = {};
    GetStartupInfoW(&own);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = own.dwFlags & STARTF_USESHOWWINDOW;
    si.wShowWindow = own.wShowWindow;
    PROCESS_INFORMATION pi = {};
    std::wstring commandLine = GetCommandLineW();
    if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr,
                        nullptr, &si, &pi)) {
        return false;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
#endif

// Says why the program does not go on. In a message box when there is no console, or one that is the program's own:
// that closes together with it, before anyone can read it.
static void ReportProblem(const std::string& text) {
    std::cerr << text << std::endl;
#ifdef _WIN32
    const DWORD output = GetFileType(GetStdHandle(STD_ERROR_HANDLE));
    DWORD processes[2];
    if (output == FILE_TYPE_DISK || output == FILE_TYPE_PIPE || GetConsoleProcessList(processes, 2) > 1) return;
    MessageBoxW(nullptr, WideText::FromUtf8(text).c_str(), WideText::FromUtf8(Config::APP_NAME).c_str(),
                MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
#endif
}

static std::optional<ConfigFileData> LoadConfig(const std::string& path) {
    std::string problem;
    auto cfg = ConfigFile::Load(path, problem);
    if (!cfg) {
        ReportProblem("The settings file cannot be read: " + path + "\n" + problem +
                      "\nNothing in it was changed. Correct it, then start the program again.");
    }
    return cfg;
}

static size_t CountConnected(const std::vector<ProfileStatus>& status) {
    return std::count_if(status.begin(), status.end(), [](const ProfileStatus& p) { return p.IsConnected(); });
}

static void SayHowManyConnected(const ProfileList& profiles) {
    const auto status = profiles.GetStatus();
    const auto connected = CountConnected(status);
    const bool none = std::none_of(status.begin(), status.end(),
                                   [](const ProfileStatus& p) { return p.CanDisconnect(); });
    if (status.empty()) Speech::Speak("There are no connections yet");
    else if (connected == status.size()) Speech::Speak("All connected");
    else if (none) Speech::Speak("All disconnected");
    else Speech::Speak(std::to_string(connected) + " of " + std::to_string(status.size()) + " connected");
}

static void ReconnectAll(ProfileList& profiles) {
    if (!profiles.ReconnectAll()) SayHowManyConnected(profiles);
}

#ifdef _WIN32
static void ConnectAll(ProfileList& profiles) {
    const bool started = profiles.StartConnectingAll([&profiles](const std::vector<std::string>& failures) {
        std::string problems;
        for (const auto& failure : failures) problems += (problems.empty() ? "" : "\n") + failure;
        if (!problems.empty()) MainWindow::ShowProblem(problems);
        // Every connection says "Connected" itself. With only one there is nothing to add to that.
        else if (profiles.GetStatus().size() > 1) SayHowManyConnected(profiles);
    });
    if (!started) SayHowManyConnected(profiles);
}

static void DisconnectAll(ProfileList& profiles) {
    if (!profiles.StartDisconnectingAll([&profiles] { SayHowManyConnected(profiles); })) SayHowManyConnected(profiles);
}

// The icon in the system tray and the window behind it.
static void StartWindow(ProfileList& profiles, KeyboardHandler& keyboard, bool minimized) {
    const auto openVoiceSettings = [&profiles] {
        VoiceDialog::Open([&profiles](const VoiceSettings& voice) { profiles.SetVoice(voice); });
    };
    const auto connectAll = [&profiles] { ConnectAll(profiles); };
    const auto disconnectAll = [&profiles] { DisconnectAll(profiles); };
    const auto reconnectAll = [&profiles] { ReconnectAll(profiles); };
    const auto reinstallHook = [&keyboard] { keyboard.RequestReinstall(); };
    profiles.SetProblemCallback(MainWindow::ShowProblem);

    // The keys, the speech and the shortcuts work without the icon too.
    if (!TrayIcon::Create()) DEBUG_ERROR("MAIN", "Failed to create tray icon");
    TrayIcon::SetShowWindowCallback(MainWindow::Show);
    TrayIcon::SetProfileProvider([&profiles] {
        std::vector<TrayProfile> list;
        for (const auto& p : profiles.GetStatus()) {
            list.push_back({p.id, p.config.name, p.IsConnected(), p.CanConnect(), p.CanDisconnect()});
        }
        return list;
    });
    TrayIcon::SetProfileToggleCallback([&profiles](int id) {
        profiles.ToggleProfile(id, MainWindow::ShowConnectionFailure);
    });
    TrayIcon::SetConnectAllCallback(connectAll);
    TrayIcon::SetDisconnectAllCallback(disconnectAll);
    TrayIcon::SetReconnectAllCallback(reconnectAll);
    TrayIcon::SetReinstallHookCallback(reinstallHook);
    TrayIcon::SetSpeechProvider([] {
        TraySpeech speech;
        for (const auto& reader : Speech::Readers()) speech.readers.push_back({reader.id, reader.name});
        speech.chosenId = Speech::GetReader();
        speech.directNvda = Speech::IsDirectNvda();
        return speech;
    });
    TrayIcon::SetReaderCallback([&profiles](const std::string& id) { profiles.SetSpeechReader(id); });
    TrayIcon::SetDirectNvdaCallback([&profiles](bool direct) { profiles.SetDirectNvda(direct); });
    TrayIcon::SetVoiceSettingsCallback(openVoiceSettings);

    const auto exit = [] {
        g_shutdown = true;
        PostThreadMessageW(g_mainThreadId, WM_NULL, 0, 0);
    };
    MainWindow::Start(profiles, {connectAll, disconnectAll, reconnectAll, reinstallHook, openVoiceSettings, exit},
                      !minimized);
}
#endif

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signalHandler);

#ifdef _WIN32
    g_mainThreadId = GetCurrentThreadId();
    KeepFullSpeed();

    std::vector<std::string> arguments = ReadArguments();
    std::vector<char*> argumentPointers;
    for (auto& argument : arguments) argumentPointers.push_back(argument.data());
    if (!arguments.empty()) {
        argc = static_cast<int>(arguments.size());
        argv = argumentPointers.data();
    }
#endif

    auto args = parseArguments(argc, argv);

    if (args.hasErrors()) {
        ReportProblem(args.errorString());
        return 1;
    }

#ifdef _WIN32
    const bool usesConsole = args.console || args.command != Command::Connect;
    if (usesConsole) OpenConsole();
    else if (HasConsole() && StartWithoutConsole()) return 0;
#else
    const bool usesConsole = true;
#endif

    if (args.command == Command::Help) {
        printHelp(argv[0], args.helpTopic);
        return 0;
    }

    if (args.command == Command::CreateConfig) {
        std::string path = args.configPath.empty() ? "remotecompanion.json" : args.configPath;
        if (ConfigFile::Exists(path)) {
            std::cerr << "Error: This file already exists, and was not changed: " << path << std::endl;
            return 1;
        }
        if (ConfigFile::CreateDefault(path)) {
            std::cout << "Config file created: " << path << std::endl;
            return 0;
        }
        std::cerr << "Error: Failed to create config file: " << path << std::endl;
        return 1;
    }

    if (args.command == Command::AddProfile) {
        std::string configPath = ConfigFile::FindConfigFile(args.configPath);
        if (configPath.empty()) {
            configPath = args.configPath.empty() ? ConfigFile::DefaultPath() : args.configPath;
            ConfigFile::CreateDefault(configPath);
        }
        auto cfg = LoadConfig(configPath);
        if (!cfg) return 1;
        return CommandHandler::AddProfileInteractive(configPath, *cfg, args.newProfile) ? 0 : 1;
    }

    ConfigFileData cfg;
    std::string configPath = ConfigFile::FindConfigFile(args.configPath);
    if (!configPath.empty()) {
        auto loaded = LoadConfig(configPath);
        if (!loaded) return 1;
        cfg = std::move(*loaded);
        if (cfg.background.value_or(false) && !args.noBackground && !usesConsole) args.backgroundMode = true;
        if (cfg.debugLevel && !args.debugEnabled) {
            static const std::unordered_map<std::string, Debug::Level> debugLevelMap = {
                {"info",    Debug::LEVEL_INFO},
                {"verbose", Debug::LEVEL_VERBOSE},
                {"trace",   Debug::LEVEL_TRACE},
            };
            auto it = debugLevelMap.find(*cfg.debugLevel);
            if (it != debugLevelMap.end()) {
                args.debugEnabled = true;
                args.debugLevel = it->second;
            }
        }
    } else if (!args.configPath.empty()) {
        std::cerr << "Warning: Config file not found: " << args.configPath << std::endl;
        configPath = args.configPath;  // where a connection is saved, and not in the usual file
    }

    if (auto legacy = ProfileFromLegacyConfig(cfg)) {
        cfg.profiles.push_back(std::move(*legacy));
    }

#ifdef _WIN32
    if (!usesConsole && TrayIcon::ShowOtherCopy()) return 0;
#endif
    const SingleInstance instance;
    if (!instance.IsOnly()) {
        ReportProblem(std::string(Config::APP_NAME) + " is already running.");
        return 1;
    }
    if (args.backgroundMode && usesConsole) {
        std::cerr << "Warning: --background is not for a console, ignoring it" << std::endl;
    }

    Debug::SetEnabled(args.debugEnabled);
    Debug::SetLevel(args.debugLevel);

    if (args.debugEnabled) {
        DEBUG_INFO("MAIN", "Debug system initialized");
        DEBUG_INFO_F("MAIN", "Debug level set to: {}", static_cast<int>(args.debugLevel));
        DEBUG_INFO_F("MAIN", "Number of profiles: {}", cfg.profiles.size());
    }

    if (cfg.audio.has_value() && !*cfg.audio) args.audioEnabled = false;
    Audio::SetEnabled(args.audioEnabled);

    Speech::SetEnabled(args.speechEnabled);
    Speech::SetDirectNvda(cfg.directNvdaSpeech.value_or(false));
    Speech::SetVoice(cfg.voice);
    if (cfg.speakThrough && !Speech::SetReader(*cfg.speakThrough)) {
        std::cerr << "Warning: Unknown speak_through '" << *cfg.speakThrough << "', using automatic. It can be:";
        for (const auto& reader : Speech::Readers()) std::cerr << " " << reader.id;
        std::cerr << std::endl;
    }
    if (args.speechEnabled) {
        if (!Speech::Initialize()) {
            DEBUG_WARN("MAIN", "Failed to initialize speech system - continuing without speech");
            Speech::SetEnabled(false);
        } else {
            DEBUG_INFO("MAIN", "Speech system initialized successfully");
        }
    } else {
        DEBUG_INFO("MAIN", "Speech system disabled by command line option");
    }

    ProfileList profiles(configPath, cfg);

    KeyboardState::ApplyGlobalShortcuts(cfg);
    if (!args.cycleShortcut.empty())
        KeyboardState::SetCycleShortcut(args.cycleShortcut);
    if (!args.cyclePreviousShortcut.empty())
        KeyboardState::SetCyclePreviousShortcut(args.cyclePreviousShortcut);

#ifdef _WIN32
    auto keyboard = std::make_unique<KeyboardHook>();
#else
    auto keyboard = std::make_unique<LinuxKeyboardGrab>();
#endif

    profiles.SetSessionsChangedCallback([&keyboard]() { keyboard->NotifySessionsChanged(); });
    keyboard->SetReconnectCallback([&profiles]() {
        DEBUG_INFO("MAIN", "Reconnect all shortcut triggered");
        ReconnectAll(profiles);
    });
    keyboard->SetSessionsChangedCallback([&profiles]() {
        profiles.ApplySessions();
#ifdef _WIN32
        MainWindow::Refresh();
        const auto status = profiles.GetStatus();
        TrayIcon::SetTooltip(std::string(Config::APP_NAME) + " - " + std::to_string(CountConnected(status)) + "/" +
                             std::to_string(status.size()) + " connected");
#endif
    });

    ProfileConfig given;
    given.host = args.host;
    given.port = args.port;
    given.key = args.key;
    given.shortcut = args.shortcut;
    given.speech = args.speechEnabled;

    int exitCode = 0;
    std::optional<CommandHandler> commands;
    if (usesConsole) {
        commands.emplace(profiles);
        commands->SetReinstallHookCallback([&keyboard]() { keyboard->RequestReinstall(); });
        // Several threads report at the same time, so every line is written in one piece.
        profiles.SetReportCallback([](const std::string& line) { std::cout << line + "\n" << std::flush; });
        profiles.SetProblemCallback([](const std::string& line) { std::cerr << "Warning: " + line + "\n"; });

        bool connected = true;
        if (args.hasConnectionParams) connected = profiles.ConnectNew(given);
        else if (cfg.profiles.empty()) connected = commands->ConnectInteractive();
        else profiles.ConnectAutoProfiles();
        if (!connected) exitCode = 1;
    }
#ifdef _WIN32
    else {
        StartWindow(profiles, *keyboard, args.backgroundMode);
        if (args.hasConnectionParams) profiles.StartConnectingNew(given, MainWindow::ShowConnectionFailure);
        else profiles.ConnectAutoProfiles();
    }
#endif

    std::thread cmdThread;
    if (exitCode == 0 && !g_shutdown) {
        if (commands) {
            std::cout << "Type 'help' for interactive commands." << std::endl;
            cmdThread = std::thread([&commands]() { commands->RunCommandLoop(); });
        }

        keyboard->NotifySessionsChanged();
        if (keyboard->Install()) {
            keyboard->RunMessageLoop();
            keyboard->Uninstall();
        } else {
            DEBUG_ERROR("MAIN", "Failed to install keyboard handler");
            exitCode = 1;
        }
    }

    g_shutdown = true;
#ifdef _WIN32
    // First of all, because their OK buttons save the settings, and after the shutdown there are no profiles in them.
    VoiceDialog::Close();
    MainWindow::Close();
#endif
    profiles.CancelConnections();
    if (cmdThread.joinable()) cmdThread.join();
    profiles.Shutdown();

#ifdef _WIN32
    TrayIcon::Destroy();
#endif

    DEBUG_VERBOSE("MAIN", "Cleaning up speech system");
    Speech::Cleanup();
    DEBUG_VERBOSE("MAIN", "Speech system cleanup completed");

    DEBUG_INFO("MAIN", "Application shutdown completed successfully");
    return exitCode;
}
