#pragma once
#include "VoiceSettings.h"
#include <string>
#include <optional>
#include <vector>

namespace ProfileFields {
    constexpr const char* NAME                  = "name";
    constexpr const char* HOST                  = "host";
    constexpr const char* PORT                  = "port";
    constexpr const char* KEY                   = "key";
    constexpr const char* SHORTCUT              = "shortcut";
    constexpr const char* AUTO_CONNECT          = "auto_connect";
    constexpr const char* SPEECH                = "speech";
    constexpr const char* MUTE_ON_LOCAL_CONTROL = "mute_on_local_control";
    constexpr const char* FORWARD_AUDIO         = "forward_nvda_sounds";
}

struct ProfileConfig {
    std::string name;
    std::string host;
    int port = 6837;
    std::string key;
    std::string shortcut;
    bool autoConnect = true;
    bool speech = true;
    bool muteOnLocalControl = false;
    bool forwardAudio = true;
};

struct ConfigFileData {
    std::optional<std::string> debugLevel;
    std::optional<bool> background;
    std::optional<bool> audio;
    std::optional<std::string> speakThrough;
    std::optional<bool> directNvdaSpeech;
    VoiceSettings voice;
    std::optional<std::string> cycleShortcut;
    std::optional<std::string> cyclePreviousShortcut;
    std::optional<std::string> exitShortcut;
    std::optional<std::string> reinstallHookShortcut;
    std::optional<std::string> reconnectShortcut;
    std::optional<std::string> clipboardShortcut;
    std::optional<std::string> forwardKeysShortcut;

    std::vector<ProfileConfig> profiles;

    std::optional<std::string> host;
    std::optional<int> port;
    std::optional<std::string> key;
    std::optional<std::string> shortcut;
};

namespace ConfigFile {
    // Paths are UTF-8, like all text in the program.
    std::string DefaultPath();
    std::string FindConfigFile(const std::string& explicitPath = "");
    bool Exists(const std::string& path);

    // Reads the file and brings an old one up to date. No settings, and a problem for the user to read, when the
    // file is there but cannot be read: it must not be saved over then, or everything in it is lost.
    std::optional<ConfigFileData> Load(const std::string& path, std::string& problem);
    ConfigFileData LoadFromString(const std::string& jsonStr);
    bool CreateDefault(const std::string& path);
    // The old file stays as it is until the new one is written completely.
    bool Save(const std::string& path, const ConfigFileData& data);
    // Gives a file that cannot be read another name, out of the way of a new one.
    bool SetAside(const std::string& path);
    void StripBlankProfiles(std::vector<ProfileConfig>& profiles);
    std::string ProfileToJsonString(const ProfileConfig& p);

#ifdef __ANDROID__
    void SetAndroidDataDir(const std::string& dir);
#endif
}
