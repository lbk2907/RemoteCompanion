#include "NetworkClient.h"
#include "Debug.h"
#include "Config.h"
#include <iostream>
#include <thread>
#include <chrono>

NetworkClient::NetworkClient() {
}

NetworkClient::~NetworkClient() {
    Disconnect();
}

bool NetworkClient::Connect(const std::string& host, int port, const SSLClient::CancelCheck& cancelled) {
    if (m_connectionState.IsConnected()) {
        return true;
    }

    if (m_sslClient.Connect(host, port, cancelled)) {
        m_connectionState.TransitionTo(ConnectionState::Status::Connected);
        return true;
    }

    return false;
}

void NetworkClient::MarkDisconnected() {
    {
        std::lock_guard<std::mutex> lock(m_sendMutex);
        m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
    }
    m_sendCondition.notify_all();
}

void NetworkClient::Disconnect() {
    std::lock_guard<std::mutex> disconnectLock(m_disconnectMutex);
    DEBUG_INFO("NETWORK", "Starting disconnect sequence");

    m_closing = true;
    MarkDisconnected();

    DEBUG_VERBOSE("NETWORK", "Stopping worker threads");
    m_threadPool.StopAll();

    DEBUG_VERBOSE("NETWORK", "Closing SSL connection");
    m_sslClient.Disconnect();

    {
        std::lock_guard<std::mutex> lock(m_sendMutex);
        m_sendQueue = {};
    }
    m_closing = false;

    DEBUG_INFO("NETWORK", "Disconnect sequence completed successfully");
}

bool NetworkClient::SendRawMessage(const std::string& message) {
    if (!m_connectionState.IsConnected()) {
        DEBUG_ERROR("NETWORK", "Cannot send - not connected");
        return false;
    }

    {
        std::string framed;
        framed.reserve(message.size() + 1);
        framed.append(message);
        framed += '\n';
        std::lock_guard<std::mutex> lock(m_sendMutex);
        m_sendQueue.push(std::move(framed));
    }
    m_sendCondition.notify_one();
    
    DEBUG_VERBOSE_F("NETWORK", "Queued message for sending: {}", message);
    return true;
}

bool NetworkClient::SendJsonMessage(const json& message) {
    // Text that is not UTF-8 has to be replaced: otherwise it ends the program.
    return SendRawMessage(message.dump(-1, ' ', false, json::error_handler_t::replace));
}

void NetworkClient::SetMessageHandler(std::function<void(const std::string&)> handler) {
    m_messageHandler = handler;
}

void NetworkClient::SetDisconnectCallback(std::function<void()> callback) {
    m_disconnectCallback = callback;
}

void NetworkClient::SenderThreadLoop() {
    DEBUG_INFO("NETWORK", "Sender thread started");

    while (true) {
        std::string message;
        {
            std::unique_lock<std::mutex> lock(m_sendMutex);
            m_sendCondition.wait(lock, [this] {
                return !m_connectionState.IsConnected() || !m_sendQueue.empty();
            });
            if (!m_connectionState.IsConnected()) break;
            message = std::move(m_sendQueue.front());
            m_sendQueue.pop();
        }

        if (m_sslClient.Send(message.c_str(), static_cast<int>(message.length())) < 0) {
            DEBUG_ERROR("NETWORK", "SSL send failed");
            MarkDisconnected();
            break;
        }

        DEBUG_VERBOSE_F("NETWORK", "Actually sent: {}", message.substr(0, message.length() - 1));
    }

    DEBUG_INFO("NETWORK", "Sender thread terminated");
}

void NetworkClient::ReceiverThreadLoop() {
    char buffer[Config::RECEIVER_BUFFER_SIZE];
    std::string receivedData;
    DEBUG_INFO("NETWORK", "Receiver thread started");

    while (m_connectionState.IsConnected()) {
        int bytesReceived = m_sslClient.Receive(buffer, sizeof(buffer) - 1);
        
        if (bytesReceived > 0) {
            DEBUG_TRACE_F("NETWORK", "Raw SSL received ({} bytes): {}", bytesReceived, std::string(buffer, bytesReceived));
            receivedData.append(buffer, bytesReceived);

            size_t searchFrom = 0;
            size_t pos;
            while ((pos = receivedData.find('\n', searchFrom)) != std::string::npos) {
                size_t msgLen = pos - searchFrom;
                if (msgLen > 0 && receivedData[searchFrom + msgLen - 1] == '\r') --msgLen;

                if (msgLen > 0) {
                    std::string message(receivedData.data() + searchFrom, msgLen);
                    DEBUG_VERBOSE_F("NETWORK", "Received message: {}", message);
                    if (m_messageHandler) {
                        m_messageHandler(message);
                    }
                }
                searchFrom = pos + 1;
            }
            if (searchFrom > 0) {
                receivedData.erase(0, searchFrom);
            }
        } else if (bytesReceived == -2) {
            std::this_thread::sleep_for(std::chrono::milliseconds(Config::SENDER_SLEEP_MS));
            continue;
        } else {
            if (bytesReceived == 0) {
                 DEBUG_INFO("NETWORK", "SSL connection closed by peer");
            } else {
                 DEBUG_ERROR("NETWORK", "SSL receive failed");
            }
            break;
        }
    }

    // Whichever thread noticed the end, a lost connection is reported here, once.
    MarkDisconnected();
    if (!m_closing && m_disconnectCallback) m_disconnectCallback();

    DEBUG_INFO("NETWORK", "Receiver thread terminated");
}

void NetworkClient::StartReceiving() {
    if (!m_connectionState.IsConnected()) {
        return;
    }
    
    m_threadPool.AddWorker("Sender", [this](const std::atomic<bool>& shouldStop) {
        SenderThreadLoop();
    });
    m_threadPool.AddWorker("Receiver", [this](const std::atomic<bool>& shouldStop) {
        ReceiverThreadLoop();
    });
}

bool NetworkClient::SendProtocolVersion() {
    json message = {
        {"version", 2},
        {"type", Config::MSG_TYPE_PROTOCOL_VERSION}
    };
    return SendJsonMessage(message);
}

bool NetworkClient::SendJoinChannel(const std::string& channel, const std::string& connectionType) {
    json message = {
        {"channel", channel},
        {"connection_type", connectionType},
        {"type", Config::MSG_TYPE_JOIN}
    };
    return SendJsonMessage(message);
}

bool NetworkClient::SendBrailleInfo() {
    json message = {
        {"name", "noBraille"},
        {"numCells", 0},
        {"type", Config::MSG_TYPE_SET_BRAILLE_INFO}
    };
    return SendJsonMessage(message);
}

bool NetworkClient::SendKeyEvent(const json& keyEvent) {
    return SendJsonMessage(keyEvent);
}