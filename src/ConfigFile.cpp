#include "ConfigFile.h"
#include "Config.h"
#include "Debug.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <thread>

#ifdef _WIN32
#include "WideText.h"
#include <windows.h>
#include <shlobj.h>
#else
#include <cstdlib>
#endif

namespace fs = std::filesystem;

#ifdef __ANDROID__
static std::string g_androidDataDir;

void ConfigFile::SetAndroidDataDir(const std::string& dir) {
    g_androidDataDir = dir;
}
#endif

static fs::path ToPath(const std::string& text) {
#ifdef _WIN32
    return WideText::FromUtf8(text);
#else
    return text;
#endif
}

static std::string ToText(const fs::path& path) {
#ifdef _WIN32
    return WideText::ToUtf8(path.wstring());
#else
    return path.string();
#endif
}

// The folder that holds the settings folder of every program.
static fs::path GetPlatformConfigDir() {
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, path))) return path;
    return {};
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') return xdg;
    const char* home = std::getenv("HOME");
    return home ? fs::path(home) / ".config" : fs::path();
#endif
}

static constexpr const char* CONFIG_FILENAME = "remotecompanion.json";
static constexpr int CURRENT_SCHEMA_VERSION = 1;

template<typename T>
static void ReadJson(const nlohmann::json& j, const char* key, std::optional<T>& out) {
    if (j.contains(key)) {
        try { out = j[key].get<T>(); }
        catch (const std::exception& e) {
            DEBUG_WARN_F("CONFIG", "Failed to read field '{}': {}", key, e.what());
        }
    }
}

template<typename T>
static void ReadJson(const nlohmann::json& j, const char* key, T& out) {
    if (j.contains(key)) {
        try { out = j[key].get<T>(); }
        catch (const std::exception& e) {
            DEBUG_WARN_F("CONFIG", "Failed to read field '{}': {}", key, e.what());
        }
    }
}

std::string ConfigFile::DefaultPath() {
#ifdef __ANDROID__
    return ToText(fs::path(g_androidDataDir) / CONFIG_FILENAME);
#else
    return ToText(GetPlatformConfigDir() / "RemoteCompanion" / CONFIG_FILENAME);
#endif
}

// The program was called NVDARemoteCompanion before. Its settings are copied, and the old file stays as it is.
// Returns the file to use, or nothing when there is no old one.
static std::string TakeOver(const fs::path& oldFile, const fs::path& newFile) {
    std::error_code error;
    if (!fs::exists(oldFile, error)) return "";
    if (newFile.has_parent_path()) fs::create_directories(newFile.parent_path(), error);
    return ToText(fs::copy_file(oldFile, newFile, error) ? newFile : oldFile);
}

bool ConfigFile::Exists(const std::string& path) {
    std::error_code error;
    return fs::exists(ToPath(path), error);
}

std::string ConfigFile::FindConfigFile(const std::string& explicitPath) {
    if (!explicitPath.empty()) return Exists(explicitPath) ? explicitPath : "";
    if (Exists(CONFIG_FILENAME)) return CONFIG_FILENAME;
    static constexpr const char* OLD_FILENAME = "nvdaremote.json";
    std::string path = TakeOver(OLD_FILENAME, CONFIG_FILENAME);
    if (!path.empty()) return path;
    path = DefaultPath();
    if (Exists(path)) return path;
    return TakeOver(GetPlatformConfigDir() / "NVDARemoteCompanion" / OLD_FILENAME, ToPath(path));
}

static nlohmann::ordered_json SerializeProfile(const ProfileConfig& p) {
    nlohmann::ordered_json j;
    j[ProfileFields::NAME]                  = p.name;
    j[ProfileFields::HOST]                  = p.host;
    j[ProfileFields::PORT]                  = p.port;
    j[ProfileFields::KEY]                   = p.key;
    j[ProfileFields::SHORTCUT]              = p.shortcut;
    j[ProfileFields::AUTO_CONNECT]          = p.autoConnect;
    j[ProfileFields::SPEECH]               = p.speech;
    j[ProfileFields::MUTE_ON_LOCAL_CONTROL] = p.muteOnLocalControl;
    j[ProfileFields::FORWARD_AUDIO]         = p.forwardAudio;
    return j;
}

static ProfileConfig ParseProfile(const nlohmann::json& j) {
    ProfileConfig p;
    ReadJson(j, ProfileFields::NAME,                 p.name);
    ReadJson(j, ProfileFields::HOST,                 p.host);
    ReadJson(j, ProfileFields::PORT,                 p.port);
    ReadJson(j, ProfileFields::KEY,                  p.key);
    ReadJson(j, ProfileFields::SHORTCUT,             p.shortcut);
    ReadJson(j, ProfileFields::AUTO_CONNECT,         p.autoConnect);
    ReadJson(j, ProfileFields::SPEECH,               p.speech);
    ReadJson(j, ProfileFields::MUTE_ON_LOCAL_CONTROL, p.muteOnLocalControl);
    ReadJson(j, ProfileFields::FORWARD_AUDIO,         p.forwardAudio);
    return p;
}

static void Migrate_0_to_1(nlohmann::json& j) {
    nlohmann::json sc = nlohmann::json::object();
    auto move = [&](const char* oldKey, const char* newKey) {
        if (j.contains(oldKey)) {
            sc[newKey] = j[oldKey];
            j.erase(oldKey);
        }
    };
    move("cycle_shortcut",          "cycle");
    move("exit_shortcut",           "exit");
    move("reinstall_hook_shortcut", "reinstall_hook");
    move("local_shortcut",          "local");
    move("reconnect_shortcut",      "reconnect");
    if (!sc.empty() || !j.contains("shortcuts")) {
        j["shortcuts"] = std::move(sc);
    }
}

// Text that is not UTF-8 has to be replaced: otherwise it ends the program.
template<typename Json>
static std::string ToFileText(const Json& j) {
    return j.dump(4, ' ', false, Json::error_handler_t::replace) + "\n";
}

static bool WriteFile(const std::string& path, const std::string& text) {
    std::error_code error;
    fs::path target = ToPath(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), error);

    const bool replaces = fs::exists(target, error);
    if (replaces) {
        // A link to the file stays a link.
        const fs::path real = fs::canonical(target, error);
        if (!error) target = real;
    }

    fs::path fresh = target;
    fresh += ".new";
    {
        std::ofstream file(fresh);
        file << text;
        file.close();
        if (!file) {
            fs::remove(fresh, error);
            return false;
        }
    }
    // The keys are in it, so whoever could not read the old file cannot read the new one either.
    if (replaces) fs::permissions(fresh, fs::status(target, error).permissions(), error);

    // Windows refuses it while another program, a virus scanner for example, reads the old file.
    constexpr int TRIES = 25;
    for (int i = 0; i < TRIES; i++) {
        if (i > 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        fs::rename(fresh, target, error);
        if (!error) return true;
    }
    DEBUG_ERROR("CONFIG", "Could not replace the settings file: " + error.message());
    fs::remove(fresh, error);
    return false;
}

static bool Migrate(const std::string& path, nlohmann::json& j) {
    if (j.contains("schema_version") && j["schema_version"].is_number_integer() &&
        j["schema_version"].get<int>() >= CURRENT_SCHEMA_VERSION) {
        return false;
    }
    Migrate_0_to_1(j);
    j["schema_version"] = CURRENT_SCHEMA_VERSION;
    DEBUG_INFO_F("CONFIG", "Config migrated to schema v{}", CURRENT_SCHEMA_VERSION);
    return WriteFile(path, ToFileText(j));
}

static ConfigFileData ParseConfigJson(const nlohmann::json& j) {
    ConfigFileData data;

    ReadJson(j, "debug_level", data.debugLevel);
    ReadJson(j, "background",  data.background);
    ReadJson(j, "audio",       data.audio);
    ReadJson(j, "speak_through",      data.speakThrough);
    ReadJson(j, "direct_nvda_speech", data.directNvdaSpeech);

    if (j.contains("voice") && j["voice"].is_object()) {
        const auto& voice = j["voice"];
        ReadJson(voice, "name",   data.voice.name);
        ReadJson(voice, "speed",  data.voice.speed);
        ReadJson(voice, "pitch",  data.voice.pitch);
        ReadJson(voice, "volume", data.voice.volume);
        data.voice.KeepInRange();
    }

    if (j.contains("shortcuts") && j["shortcuts"].is_object()) {
        const auto& sc = j["shortcuts"];
        ReadJson(sc, "cycle",          data.cycleShortcut);
        ReadJson(sc, "cycle_previous", data.cyclePreviousShortcut);
        ReadJson(sc, "exit",           data.exitShortcut);
        ReadJson(sc, "reinstall_hook", data.reinstallHookShortcut);
        ReadJson(sc, "reconnect",      data.reconnectShortcut);
        ReadJson(sc, "clipboard",      data.clipboardShortcut);
        ReadJson(sc, "forward_keys",   data.forwardKeysShortcut);
    }

    if (j.contains("profiles") && j["profiles"].is_array()) {
        for (const auto& pj : j["profiles"]) {
            if (pj.is_object()) {
                // One without a host or a key is kept too: leaving it out here would delete it at the next save.
                auto profile = ParseProfile(pj);
                if (profile.name.empty()) profile.name = profile.host;
                data.profiles.push_back(std::move(profile));
            }
        }
        ConfigFile::StripBlankProfiles(data.profiles);
    }

    ReadJson(j, "host",     data.host);
    ReadJson(j, "port",     data.port);
    ReadJson(j, "key",      data.key);
    ReadJson(j, "shortcut", data.shortcut);

    return data;
}

// The reason as the library gives it, without the name and number it puts in front: "parse error at line 5, ..."
static std::string Reason(const nlohmann::json::exception& e) {
    const std::string text = e.what();
    const auto end = text.find("] ");
    return end == std::string::npos ? text : text.substr(end + 2);
}

std::optional<ConfigFileData> ConfigFile::Load(const std::string& path, std::string& problem) {
    std::ifstream file(ToPath(path));
    if (!file.is_open()) {
        problem = "The file could not be opened.";
        return std::nullopt;
    }
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    file.close();

    // There is nothing to lose in an empty file.
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return ConfigFileData{};

    try {
        auto j = nlohmann::json::parse(text);
        if (!j.is_object()) {
            problem = "The settings have to be between { and }.";
            return std::nullopt;
        }
        Migrate(path, j);
        DEBUG_INFO("CONFIG", "Loaded config from: " + path);
        return ParseConfigJson(j);
    } catch (const nlohmann::json::exception& e) {
        problem = Reason(e);
        return std::nullopt;
    }
}

ConfigFileData ConfigFile::LoadFromString(const std::string& jsonStr) {
    try {
        return ParseConfigJson(nlohmann::json::parse(jsonStr));
    } catch (const nlohmann::json::exception& e) {
        DEBUG_WARN("CONFIG", "Failed to parse config string: " + std::string(e.what()));
        return {};
    }
}

bool ConfigFile::CreateDefault(const std::string& path) {
    ConfigFileData data;
    data.profiles.emplace_back();
    return Save(path, data);
}

bool ConfigFile::Save(const std::string& path, const ConfigFileData& data) {
    nlohmann::ordered_json j;

    j["schema_version"] = CURRENT_SCHEMA_VERSION;
    j["debug_level"] = data.debugLevel.value_or("warning");
    j["background"] = data.background.value_or(false);
    j["audio"] = data.audio.value_or(true);
    j["speak_through"] = data.speakThrough.value_or("automatic");
    j["direct_nvda_speech"] = data.directNvdaSpeech.value_or(false);
    j["voice"] = {
        {"name",   data.voice.name},
        {"speed",  data.voice.speed},
        {"pitch",  data.voice.pitch},
        {"volume", data.voice.volume}
    };
    // Every shortcut is written, the ones that aren't set too, so that the file shows all there are.
    j["shortcuts"] = {
        {"cycle",          data.cycleShortcut.value_or(Config::DEFAULT_CYCLE_SHORTCUT)},
        {"cycle_previous", data.cyclePreviousShortcut.value_or(Config::DEFAULT_CYCLE_PREVIOUS_SHORTCUT)},
        {"forward_keys",   data.forwardKeysShortcut.value_or(Config::DEFAULT_FORWARD_KEYS_SHORTCUT)},
        {"clipboard",      data.clipboardShortcut.value_or("")},
        {"reconnect",      data.reconnectShortcut.value_or("")},
        {"reinstall_hook", data.reinstallHookShortcut.value_or("")},
        {"exit",           data.exitShortcut.value_or("")}
    };

    auto profilesArr = nlohmann::ordered_json::array();
    for (const auto& p : data.profiles) {
        profilesArr.push_back(SerializeProfile(p));
    }
    j["profiles"] = std::move(profilesArr);

    return WriteFile(path, ToFileText(j));
}

bool ConfigFile::SetAside(const std::string& path) {
    const fs::path source = ToPath(path);
    fs::path target = source;
    target += ".unreadable";
    std::error_code error;
    fs::rename(source, target, error);
    return !error;
}

void ConfigFile::StripBlankProfiles(std::vector<ProfileConfig>& profiles) {
    std::erase_if(profiles, [](const ProfileConfig& p) {
        return p.name.empty() && p.host.empty() && p.key.empty();
    });
}

std::string ConfigFile::ProfileToJsonString(const ProfileConfig& p) {
    return SerializeProfile(p).dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}
