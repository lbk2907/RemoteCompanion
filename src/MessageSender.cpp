#include "MessageSender.h"
#include "NetworkClient.h"
#include "Config.h"
#include "Debug.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <utility>

std::vector<std::weak_ptr<NetworkClient>> MessageSender::s_clients;
int MessageSender::s_activeProfile = -1;
std::mutex MessageSender::s_mutex;

void MessageSender::SetNetworkClient(int index, std::shared_ptr<NetworkClient> client) {
    std::lock_guard<std::mutex> lock(s_mutex);
    while (static_cast<int>(s_clients.size()) <= index) {
        s_clients.push_back({});
    }
    s_clients[index] = client;
}

void MessageSender::SetActiveProfile(int index) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_activeProfile = index;
}

void MessageSender::SwapProfiles(int a, int b) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const size_t needed = static_cast<size_t>(std::max(a, b)) + 1;
    if (s_clients.size() < needed) s_clients.resize(needed);
    std::swap(s_clients[a], s_clients[b]);
    if (s_activeProfile == a) s_activeProfile = b;
    else if (s_activeProfile == b) s_activeProfile = a;
}

std::shared_ptr<NetworkClient> MessageSender::ClientOf(int profile) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const int index = profile == ACTIVE_PROFILE ? s_activeProfile : profile;
    if (index < 0 || index >= static_cast<int>(s_clients.size())) return nullptr;
    return s_clients[index].lock();
}

bool MessageSender::SendClipboardText(const std::string& text, int profile) {
    auto client = ClientOf(profile);
    if (!client) return false;

    nlohmann::ordered_json msg;
    msg["type"] = Config::MSG_TYPE_SET_CLIPBOARD_TEXT;
    msg["text"] = text;
    if (!client->SendJsonMessage(msg)) return false;
    DEBUG_INFO("CLIP", "Clipboard text sent to remote");
    return true;
}

void MessageSender::SendKeyEvent(const KeyEvent& keyEvent) {
    if (auto client = ClientOf(ACTIVE_PROFILE)) {
        DEBUG_VERBOSE_F("KEYS", "Sending key: VK={}, pressed={}, scan={}, extended={}",
                       keyEvent.vk_code, keyEvent.pressed, keyEvent.scan_code, keyEvent.extended);
        client->SendKeyEvent(keyEvent.ToJson());
    }
}
