#include "ConnectionManager.h"
#include "Debug.h"
#include "Speech.h"
#include "Audio.h"
#include "Clipboard.h"
#include "Config.h"
#include "AppState.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <functional>
#include <unordered_map>

ConnectionManager::ConnectionManager() {
    m_client = std::make_shared<NetworkClient>();
    m_client->SetMessageHandler([this](const std::string& msg) { HandleIncomingMessage(msg); });
    m_client->SetDisconnectCallback([this]() { HandleConnectionLost(); });
}

ConnectionManager::~ConnectionManager() {
    DEBUG_INFO("CONN", "ConnectionManager destructor called");
    StopWanting();
    if (m_reconnectThread.joinable()) m_reconnectThread.join();

    if (IsConnected()) Audio::PlayWave("disconnected");
    m_client->Disconnect();
    DEBUG_INFO("CONN", "ConnectionManager destructor completed");
}

bool ConnectionManager::IsControlled() const {
    const int index = m_profileIndex;
    return index >= 0 && AppState::IsSendingKeys() && AppState::GetActiveProfile() == index;
}

bool ConnectionManager::ShouldPlay() const {
    return !m_muteOnLocalControl || IsControlled();
}

bool ConnectionManager::ShouldPlaySpeech() const {
    return m_speechEnabled && ShouldPlay();
}

bool ConnectionManager::ShouldPlaySounds() const {
    return m_forwardAudio && ShouldPlay();
}

void ConnectionManager::HandleConnectionLost() {
    // A connection that ends before the server has accepted it is a failed attempt, not a loss.
    if (!m_protocolHandshakeComplete.exchange(false)) return;

    DEBUG_INFO_F("CONN", "Connection of profile {} lost", m_profileIndex.load());
    Audio::PlayWave("disconnected");
    if (m_disconnectCallback) m_disconnectCallback();
    TriggerReconnect();
}

void ConnectionManager::HandleIncomingMessage(std::string_view message) {
    json j = json::parse(message, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        DEBUG_ERROR("CONN", "Failed to parse incoming message as JSON");
        return;
    }

    using Handler = std::function<void(ConnectionManager&, const json&)>;
    static const std::unordered_map<std::string, Handler> dispatch = {
        {Config::MSG_TYPE_CHANNEL_JOINED, [](ConnectionManager& self, const json& msg) {
            DEBUG_INFO("CONN", "Successfully joined channel");
            DEBUG_VERBOSE_F("CONN", "Channel details: {}", msg.dump());
            self.m_client->SendBrailleInfo();
            Audio::PlayWave("connected");
            Speech::Speak("Connected", false);
            // Last, so that what is said about all connections comes after it.
            self.m_protocolHandshakeComplete = true;
            DEBUG_INFO("CONN", "Protocol handshake complete");
        }},
        {Config::MSG_TYPE_CANCEL, [](ConnectionManager& self, const json&) {
            DEBUG_VERBOSE("CONN", "Received speech cancel request");
            if (!self.ShouldPlaySpeech()) return;
            // While the user works on this computer, its screen reader may be reading something of its own.
            if (self.IsControlled() || !Speech::UsesScreenReader()) Speech::Stop();
        }},
        {Config::MSG_TYPE_TONE, [](ConnectionManager& self, const json& msg) {
            if (self.ShouldPlaySounds())
                Audio::PlayTone(msg.value("hz", 440), msg.value("length", 100));
        }},
        {Config::MSG_TYPE_WAVE, [](ConnectionManager& self, const json& msg) {
            if (!self.ShouldPlaySounds()) return;
            std::string fileName = msg.value("fileName", "");
            if (!fileName.empty()) Audio::PlayWave(fileName);
        }},
        {Config::MSG_TYPE_SPEAK, [](ConnectionManager& self, const json& msg) {
            if (!msg.contains("sequence") || !msg["sequence"].is_array()) {
                DEBUG_VERBOSE("CONN", "Speech message missing or invalid sequence field");
                return;
            }
            std::string speechText;
            for (const auto& item : msg["sequence"]) {
                if (item.is_string()) {
                    auto text = item.get<std::string>();
                    if (!text.empty()) speechText += text + " ";
                }
            }
            if (speechText.empty()) {
                DEBUG_VERBOSE("CONN", "Received empty speech sequence");
                return;
            }
            speechText.pop_back();
            DEBUG_VERBOSE_F("CONN", "Received speech: {}", speechText);
            if (self.ShouldPlaySpeech()) Speech::Speak(speechText, false);
        }},
        {Config::MSG_TYPE_SET_CLIPBOARD_TEXT, [](ConnectionManager& self, const json& msg) {
            std::string text = msg.value("text", "");
            if (text.empty()) return;
            DEBUG_INFO("CONN", "Received clipboard text from remote");
            const bool received = Clipboard::SetText(text);
            if (!self.ShouldPlaySpeech()) return;
            Speech::Speak(received ? "Clipboard received" : "The clipboard could not be changed", false);
        }},
        {Config::MSG_TYPE_NVDA_NOT_CONNECTED, [](ConnectionManager& self, const json&) {
            DEBUG_INFO("CONN", "Remote NVDA is not connected");
            if (self.ShouldPlaySpeech()) Speech::Speak("Remote NVDA is not connected", self.IsControlled());
        }},
        {Config::MSG_TYPE_ERROR, [](ConnectionManager& self, const json& msg) {
            const std::string error = msg.value("message", msg.value("error", std::string()));
            DEBUG_ERROR_F("CONN", "The server reported an error: {}", error);
            if (error != Config::SERVER_ERROR_WRONG_KEY) return;
            self.m_keyRefused = true;
            Speech::Speak("The server refused the connection key", false);
        }},
    };

    try {
        auto messageType = j.value("type", "");
        auto it = dispatch.find(messageType);
        if (it != dispatch.end()) {
            it->second(*this, j);
        } else if (!messageType.empty()) {
            DEBUG_VERBOSE_F("CONN", "Unhandled message type: {}", messageType);
        }
    } catch (const json::exception& e) {
        DEBUG_ERROR_F("CONN", "Skipping a malformed message: {}", e.what());
    }
}

bool ConnectionManager::PerformHandshake() {
    if (!m_client->IsConnected()) {
        return false;
    }

    
    if (!m_client->SendProtocolVersion()) {
        return false;
    }
    
    std::this_thread::sleep_for(std::chrono::milliseconds(Config::HANDSHAKE_RETRY_INTERVAL_MS));
    
    if (!m_client->IsConnected()) {
        return false;
    }
    
    if (!m_client->SendJoinChannel(m_params.key)) {
        return false;
    }
    
    return true;
}

bool ConnectionManager::EstablishConnection(std::string_view host, int port, std::string_view key,
                                            std::string_view shortcut, bool keepTrying) {
    auto sanitizedHost = Config::TrimWhitespace(std::string(host));
    auto sanitizedKey = Config::TrimWhitespace(std::string(key));
    auto sanitizedShortcut = Config::TrimWhitespace(std::string(shortcut));

    auto validation = Config::Validator::ValidateConnectionParams(sanitizedHost, port, sanitizedKey);
    if (!validation) {
        DEBUG_ERROR_F("CONN", "Connection parameter validation failed: {}", validation.errorMessage);
        SetLastError(validation.errorMessage);
        return false;
    }

    DEBUG_INFO_F("CONN", "Using validated connection parameters: {}:{}", sanitizedHost, port);
    m_params.host = std::move(sanitizedHost);
    m_params.port = port;
    m_params.key = std::move(sanitizedKey);
    m_params.shortcut = std::move(sanitizedShortcut);

    if (!m_reconnectThread.joinable()) {
        m_reconnectThread = std::thread(&ConnectionManager::ReconnectLoop, this);
    }

    const bool ok = EstablishConnectionInternal();
    if (!ok && keepTrying) TriggerReconnect();
    return ok;
}

void ConnectionManager::StopWanting() {
    std::lock_guard<std::mutex> lock(m_reconnectMutex);
    m_wantsConnection = false;
    m_reconnectCv.notify_all();
}

void ConnectionManager::Disconnect() {
    DEBUG_INFO("CONN", "Disconnecting...");
    StopWanting();
    m_client->Disconnect();
    m_protocolHandshakeComplete = false;
}

bool ConnectionManager::FailAttempt(const std::string& reason) {
    DEBUG_ERROR_F("CONN", "Failed to connect: {}", reason);
    m_client->Disconnect();
    m_protocolHandshakeComplete = false;
    SetLastError(reason);
    return false;
}

void ConnectionManager::SetLastError(const std::string& reason) {
    std::lock_guard<std::mutex> lock(m_lastErrorMutex);
    m_lastError = reason;
}

std::string ConnectionManager::LastError() const {
    std::lock_guard<std::mutex> lock(m_lastErrorMutex);
    return m_lastError;
}

bool ConnectionManager::EstablishConnectionInternal() {
    std::lock_guard<std::mutex> attemptLock(m_attemptMutex);
    if (IsConnected()) return true;

    DEBUG_INFO_F("CONN", "Attempting to connect to {}:{}", m_params.host, m_params.port);

    // What is left of a lost connection has to be freed before a new one can start.
    m_client->Disconnect();
    m_protocolHandshakeComplete = false;
    m_keyRefused = false;
    SetLastError("");

    if (!m_client->Connect(m_params.host, m_params.port, [this] { return !m_wantsConnection; })) {
        return FailAttempt(m_client->LastError());
    }

    m_client->StartReceiving();

    DEBUG_VERBOSE("CONN", "Performing protocol handshake");
    if (!PerformHandshake()) {
        return FailAttempt("the server closed the connection");
    }

    DEBUG_VERBOSE("CONN", "Waiting for handshake to complete");
    for (int i = 0; i < Config::HANDSHAKE_MAX_ATTEMPTS; ++i) {
        if (m_protocolHandshakeComplete) {
            DEBUG_INFO("CONN", "Connection established successfully");
            return true;
        }
        if (m_keyRefused) return FailAttempt("the server refused the connection key");
        if (!m_client->IsConnected()) return FailAttempt("the server closed the connection");
        if (!m_wantsConnection) return FailAttempt("cancelled");
        std::this_thread::sleep_for(std::chrono::milliseconds(Config::HANDSHAKE_RETRY_INTERVAL_MS));
    }

    return FailAttempt("the server did not answer in time");
}

bool ConnectionManager::IsConnected() const {
    return m_client->IsConnected() && m_protocolHandshakeComplete;
}

void ConnectionManager::TriggerReconnect() {
    // Trying again with a key the server refuses would only fail again.
    if (!m_wantsConnection || m_keyRefused) return;
    std::lock_guard<std::mutex> lock(m_reconnectMutex);
    m_reconnectPending = true;
    m_reconnectCv.notify_all();
}

void ConnectionManager::ReconnectLoop() {
    std::unique_lock<std::mutex> lock(m_reconnectMutex);
    while (true) {
        m_reconnectCv.wait(lock, [this] { return m_reconnectPending || !m_wantsConnection; });
        if (!m_wantsConnection) break;
        m_reconnectPending = false;

        m_reconnectCv.wait_for(lock, std::chrono::seconds(Config::RECONNECT_DELAY_SECONDS),
                               [this] { return !m_wantsConnection; });
        if (!m_wantsConnection) break;

        lock.unlock();
        const int profile = m_profileIndex;
        DEBUG_INFO_F("CONN", "Auto-reconnect: attempting to reconnect profile {}", profile);
        if (EstablishConnectionInternal()) {
            DEBUG_INFO_F("CONN", "Auto-reconnect: profile {} reconnected", profile);
            if (m_reconnectCallback) m_reconnectCallback();
        } else {
            DEBUG_INFO_F("CONN", "Auto-reconnect: profile {} failed", profile);
            if (m_keyRefused && m_disconnectCallback) m_disconnectCallback();
            TriggerReconnect();
        }
        lock.lock();
    }
    DEBUG_INFO("CONN", "ReconnectLoop exiting");
}
