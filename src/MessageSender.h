#pragma once
#include "KeyEvent.h"
#include <string>
#include <memory>
#include <mutex>
#include <vector>

class NetworkClient;

class MessageSender {
private:
    static std::vector<std::weak_ptr<NetworkClient>> s_clients;
    static int s_activeProfile;
    static std::mutex s_mutex;

    static std::shared_ptr<NetworkClient> ClientOf(int profile);

public:
    static constexpr int ACTIVE_PROFILE = -1;

    static void SetNetworkClient(int index, std::shared_ptr<NetworkClient> client);
    static void SetActiveProfile(int index);
    // Two profiles take each other's place. The keys go on to the same computer, without one going astray in between.
    static void SwapProfiles(int a, int b);
    static void SendKeyEvent(const KeyEvent& keyEvent);
    // False when the profile is not connected, or there is no active one.
    static bool SendClipboardText(const std::string& text, int profile = ACTIVE_PROFILE);
};
