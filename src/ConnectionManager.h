#pragma once
#include "ConfigFile.h"
#include "NetworkClient.h"
#include <string>
#include <string_view>
#include <memory>
#include <optional>
#include <functional>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>

struct ConnectionParams {
    std::string host;
    int port;
    std::string key;
    std::string shortcut;
};

class ConnectionManager {
private:
    std::shared_ptr<NetworkClient> m_client;
    ConnectionParams m_params;
    std::atomic<bool> m_protocolHandshakeComplete{false};
    std::atomic<bool> m_keyRefused{false};
    std::function<void()> m_disconnectCallback;
    std::function<void()> m_reconnectCallback;
    std::atomic<bool> m_speechEnabled{false};
    std::atomic<bool> m_muteOnLocalControl{false};
    std::atomic<bool> m_forwardAudio{true};
    std::atomic<int> m_profileIndex{-1};
    std::string m_lastError;
    mutable std::mutex m_lastErrorMutex;

    std::atomic<bool> m_wantsConnection{true};
    std::thread m_reconnectThread;
    std::mutex m_attemptMutex;
    std::mutex m_reconnectMutex;
    std::condition_variable m_reconnectCv;
    bool m_reconnectPending = false;

    void HandleIncomingMessage(std::string_view message);
    void HandleConnectionLost();
    bool PerformHandshake();
    bool EstablishConnectionInternal();
    bool FailAttempt(const std::string& reason);
    void SetLastError(const std::string& reason);
    bool IsControlled() const;
    bool ShouldPlay() const;
    bool ShouldPlaySpeech() const;
    bool ShouldPlaySounds() const;
    void StopWanting();
    void TriggerReconnect();
    void ReconnectLoop();

public:
    ConnectionManager();
    ~ConnectionManager();

    // With keepTrying, a first attempt that fails is repeated in the background, like a lost connection.
    bool EstablishConnection(std::string_view host, int port, std::string_view key, std::string_view shortcut = "",
                             bool keepTrying = false);
    void Disconnect();
    // Ends the connection attempts for good, from any thread, without waiting for the one under way.
    void Abort() { StopWanting(); }
    bool WasAborted() const { return !m_wantsConnection; }
    // Called when a connection is lost, not when it is closed on request, and when the attempts to get it back end.
    void SetDisconnectCallback(std::function<void()> callback) { m_disconnectCallback = std::move(callback); }
    void SetReconnectCallback(std::function<void()> callback) { m_reconnectCallback = std::move(callback); }
    std::shared_ptr<NetworkClient> GetClient() { return m_client; }
    std::string GetShortcut() const { return m_params.shortcut; }
    bool IsConnected() const;
    bool IsRetrying() const {
        return m_reconnectThread.joinable() && m_wantsConnection && !m_keyRefused && !IsConnected();
    }
    std::string LastError() const;
    void SetSpeechEnabled(bool enabled) { m_speechEnabled = enabled; }
    void SetMuteOnLocalControl(bool enabled) { m_muteOnLocalControl = enabled; }
    void SetForwardAudioEnabled(bool enabled) { m_forwardAudio = enabled; }
    void SetProfileIndex(int index) { m_profileIndex = index; }
    int GetProfileIndex() const { return m_profileIndex; }
    void ApplyProfileConfig(const ProfileConfig& p) {
        SetSpeechEnabled(p.speech);
        SetMuteOnLocalControl(p.muteOnLocalControl);
        SetForwardAudioEnabled(p.forwardAudio);
    }
};
