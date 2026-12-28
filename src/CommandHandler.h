#pragma once
#include "ConfigFile.h"
#include "ProfileList.h"
#include <atomic>
#include <functional>
#include <optional>
#include <string>

extern std::atomic<bool> g_shutdown;

// The commands that are typed in the console.
class CommandHandler {
public:
    explicit CommandHandler(ProfileList& profiles);

    // Asks for a server and a key, and connects.
    bool ConnectInteractive();
    void RunCommandLoop();

    static bool AddProfileInteractive(const std::string& configPath, ConfigFileData& cfg,
                                      ProfileConfig partial = {});

    void SetReinstallHookCallback(std::function<void()> callback);

private:
    void HandleCommand(const std::string& line);

    void CmdStatus();
    void CmdList();
    void CmdConnect(const std::string& args);
    void CmdDisconnect(const std::string& args);
    void CmdAdd(const std::string& args);
    void CmdEdit(const std::string& args);
    void CmdMove(const std::string& args);
    void CmdDelete(const std::string& args);
    void CmdHelp();
    void CmdSave(const std::string& args);
    void CmdClip();
    void CmdSpeakThrough(const std::string& args);
    void CmdVoices();
    void CmdVoice(const std::string& args);
    void CmdVoiceNumber(const char* what, int VoiceSettings::* setting, const std::string& args);
    void CmdReinstallHook();

    // By the number in the list or the whole name. A number is only one without anything after it.
    std::optional<ProfileStatus> FindProfile(const std::string& nameOrIndex) const;
    // Also says so when there is none.
    std::optional<ProfileStatus> FindProfileOrSay(const std::string& nameOrIndex) const;
    void AppendProfile(const ProfileConfig& p);
    // Says what was done with a profile, and its number in the list.
    void SayPlace(const std::string& what, int id) const;

    ProfileList& m_profiles;
    std::function<void()> m_reinstallHookCallback;
};
