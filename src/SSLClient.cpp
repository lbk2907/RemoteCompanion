#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "SSLClient.h"
#include "Debug.h"
#include "Config.h"
#include <chrono>
#include <cstring>
#include <thread>

namespace {
    using Clock = std::chrono::steady_clock;

    // Mbed TLS has one store of keys for all connections, and is built without locks of its own: connections that were
    // made at the same time made each other fail. So only one of them is in it at a time. Nothing waits in there: the
    // sockets do not block.
    std::mutex g_tlsMutex;

#ifdef _WIN32
    using SocketHandle = SOCKET;
    constexpr SocketHandle NO_SOCKET = INVALID_SOCKET;

    void PrepareSockets() {
        static const bool started = [] {
            WSADATA data;
            return WSAStartup(MAKEWORD(2, 2), &data) == 0;
        }();
        (void)started;
    }

    void CloseSocket(SocketHandle s) { closesocket(s); }

    bool SetNonBlocking(SocketHandle s) {
        u_long on = 1;
        return ioctlsocket(s, FIONBIO, &on) == 0;
    }

    bool ConnectInProgress() { return WSAGetLastError() == WSAEWOULDBLOCK; }

    int PollWritable(SocketHandle s, int timeoutMs) {
        fd_set writable, failed;
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        FD_SET(s, &writable);
        FD_SET(s, &failed);
        timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        return select(0, nullptr, &writable, &failed, &tv);
    }

    void EnableKeepAlive(SocketHandle s) {
        tcp_keepalive settings{1, Config::KEEPALIVE_IDLE_SECONDS * 1000,
                               Config::KEEPALIVE_INTERVAL_SECONDS * 1000};
        DWORD returned = 0;
        WSAIoctl(s, SIO_KEEPALIVE_VALS, &settings, sizeof(settings), nullptr, 0, &returned, nullptr, nullptr);
    }
#else
    using SocketHandle = int;
    constexpr SocketHandle NO_SOCKET = -1;

    void PrepareSockets() {
        // A write to a connection the server has closed must be an error, not the end of the program.
        static const bool ignored = signal(SIGPIPE, SIG_IGN) != SIG_ERR;
        (void)ignored;
    }

    void CloseSocket(SocketHandle s) { close(s); }

    bool SetNonBlocking(SocketHandle s) {
        const int flags = fcntl(s, F_GETFL, 0);
        return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
    }

    bool ConnectInProgress() { return errno == EINPROGRESS; }

    int PollWritable(SocketHandle s, int timeoutMs) {
        pollfd p{s, POLLOUT, 0};
        const int ready = poll(&p, 1, timeoutMs);
        return (ready < 0 && errno == EINTR) ? 0 : ready;
    }

    void EnableKeepAlive(SocketHandle s) {
        const int on = 1;
        setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
        const int idle = Config::KEEPALIVE_IDLE_SECONDS;
        const int interval = Config::KEEPALIVE_INTERVAL_SECONDS;
        const int probes = Config::KEEPALIVE_PROBES;
        setsockopt(s, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
        setsockopt(s, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
        setsockopt(s, IPPROTO_TCP, TCP_KEEPCNT, &probes, sizeof(probes));
    }
#endif

    bool IsCancelled(const SSLClient::CancelCheck& cancelled) {
        return cancelled && cancelled();
    }

    bool WaitUntilConnected(SocketHandle s, const SSLClient::CancelCheck& cancelled) {
        const auto deadline = Clock::now() + std::chrono::milliseconds(Config::CONNECT_TIMEOUT_MS);
        while (Clock::now() < deadline && !IsCancelled(cancelled)) {
            const int ready = PollWritable(s, Config::CONNECT_POLL_MS);
            if (ready < 0) return false;
            if (ready == 0) continue;

            int error = 0;
            socklen_t length = sizeof(error);
            getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
            return error == 0;
        }
        return false;
    }

    // Does what mbedtls_net_connect does, but gives up after a time limit or when the
    // connection is no longer wanted, instead of waiting as long as the system does.
    SocketHandle ConnectTcp(const std::string& host, int port, const SSLClient::CancelCheck& cancelled,
                            std::string& error) {
        PrepareSockets();

        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        addrinfo* addresses = nullptr;
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &addresses) != 0) {
            error = "the server's address was not found";
            return NO_SOCKET;
        }

        SocketHandle connected = NO_SOCKET;
        for (const addrinfo* a = addresses; a && connected == NO_SOCKET && !IsCancelled(cancelled); a = a->ai_next) {
            const SocketHandle s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (s == NO_SOCKET) continue;

            const bool ok = SetNonBlocking(s) &&
                            (connect(s, a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) == 0 ||
                             (ConnectInProgress() && WaitUntilConnected(s, cancelled)));
            if (ok) {
                connected = s;
            } else {
                CloseSocket(s);
            }
        }
        freeaddrinfo(addresses);

        if (connected == NO_SOCKET) {
            error = "the server did not answer";
        } else {
            EnableKeepAlive(connected);
        }
        return connected;
    }

    std::string DescribeSslError(const std::string& operation, int ret) {
        char error_buf[Config::SSL_ERROR_BUFFER_SIZE];
        mbedtls_strerror(ret, error_buf, sizeof(error_buf));
        return operation + ": " + error_buf;
    }
}

SSLClient::SSLClient() {
    InitContexts();
}

SSLClient::~SSLClient() {
    Disconnect();
}

void SSLClient::InitContexts() {
    mbedtls_net_init(&m_net_ctx);
    mbedtls_ssl_init(&m_ssl_ctx);
    mbedtls_ssl_config_init(&m_ssl_conf);
    mbedtls_entropy_init(&m_entropy);
    mbedtls_ctr_drbg_init(&m_ctr_drbg);
}

bool SSLClient::InitializeSSL() {
    std::lock_guard<std::mutex> tls(g_tlsMutex);
    const char* pers = "ssl_client";
    int ret = mbedtls_ctr_drbg_seed(&m_ctr_drbg, mbedtls_entropy_func, &m_entropy,
                                    (const unsigned char*)pers, strlen(pers));
    if (ret != 0) return Fail(DescribeSslError("Failed to seed RNG", ret));

    ret = mbedtls_ssl_config_defaults(&m_ssl_conf,
                                      MBEDTLS_SSL_IS_CLIENT,
                                      MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) return Fail(DescribeSslError("Failed to set SSL config defaults", ret));

    mbedtls_ssl_conf_authmode(&m_ssl_conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&m_ssl_conf, mbedtls_ctr_drbg_random, &m_ctr_drbg);

    ret = mbedtls_ssl_setup(&m_ssl_ctx, &m_ssl_conf);
    if (ret != 0) return Fail(DescribeSslError("Failed to setup SSL context", ret));

    ret = mbedtls_ssl_set_hostname(&m_ssl_ctx, m_serverName.c_str());
    if (ret != 0) return Fail(DescribeSslError("Failed to set hostname", ret));

    mbedtls_ssl_set_bio(&m_ssl_ctx, &m_net_ctx, mbedtls_net_send, mbedtls_net_recv, nullptr);

    return true;
}

bool SSLClient::Handshake(const CancelCheck& cancelled) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(Config::CONNECT_TIMEOUT_MS);
    const auto goOn = [this] {
        std::lock_guard<std::mutex> tls(g_tlsMutex);
        return mbedtls_ssl_handshake(&m_ssl_ctx);
    };
    int ret;
    while ((ret = goOn()) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            return Fail(DescribeSslError("SSL handshake failed", ret));
        }
        if (IsCancelled(cancelled)) return Fail("cancelled");
        if (Clock::now() >= deadline) return Fail("the server did not finish the secure connection");

        mbedtls_net_poll(&m_net_ctx,
                         ret == MBEDTLS_ERR_SSL_WANT_READ ? MBEDTLS_NET_POLL_READ : MBEDTLS_NET_POLL_WRITE,
                         Config::CONNECT_POLL_MS);
    }
    return true;
}

void SSLClient::CleanupSSL() {
    std::lock_guard<std::mutex> tls(g_tlsMutex);
    mbedtls_ssl_free(&m_ssl_ctx);
    mbedtls_ssl_config_free(&m_ssl_conf);
    mbedtls_ctr_drbg_free(&m_ctr_drbg);
    mbedtls_entropy_free(&m_entropy);
    mbedtls_net_free(&m_net_ctx);
}

bool SSLClient::Fail(const std::string& reason) {
    m_lastError = reason;
    DEBUG_ERROR("SSL", reason);
    return false;
}

bool SSLClient::Connect(const std::string& host, int port, const CancelCheck& cancelled) {
    if (!m_connectionState.AttemptTransition(ConnectionState::Status::Disconnected, ConnectionState::Status::Connecting)) {
        return Fail("already connecting");
    }

    m_serverName = host;
    m_lastError.clear();

    std::string error;
    const SocketHandle s = ConnectTcp(host, port, cancelled, error);
    if (s == NO_SOCKET) {
        Fail(error);
        m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
        return false;
    }
    m_net_ctx.fd = static_cast<int>(s);

    DEBUG_INFO_F("SSL", "TCP connection established to {}:{}", host, port);

    if (!InitializeSSL() || !Handshake(cancelled)) {
        CleanupSSL();
        InitContexts();
        m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
        return false;
    }

    DEBUG_INFO("SSL", "SSL handshake completed successfully");
    m_connectionState.TransitionTo(ConnectionState::Status::Connected);
    return true;
}

void SSLClient::Disconnect() {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    DEBUG_VERBOSE("SSL", "Starting SSL disconnect");
    const bool wasConnected = m_connectionState.IsConnected();
    m_connectionState.TransitionTo(ConnectionState::Status::Disconnecting);

    if (wasConnected && m_net_ctx.fd != -1) {
        DEBUG_VERBOSE("SSL", "Sending close notify");
        std::lock_guard<std::mutex> tls(g_tlsMutex);
        mbedtls_ssl_close_notify(&m_ssl_ctx);
    }

    DEBUG_VERBOSE("SSL", "Cleaning up SSL resources");
    CleanupSSL();
    InitContexts();

    m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
    DEBUG_VERBOSE("SSL", "SSL disconnect completed");
}

bool SSLClient::IsConnected() const {
    return m_connectionState.IsConnected();
}

int SSLClient::Send(const char* data, int length) {
    int sent = 0;
    while (sent < length) {
        {
            std::lock_guard<std::mutex> lock(m_ioMutex);
            if (!IsConnected()) return -1;

            std::lock_guard<std::mutex> tls(g_tlsMutex);
            const int ret = mbedtls_ssl_write(&m_ssl_ctx, (const unsigned char*)data + sent, length - sent);
            if (ret >= 0) {
                sent += ret;
                continue;
            }
            if (ret != MBEDTLS_ERR_SSL_WANT_WRITE && ret != MBEDTLS_ERR_SSL_WANT_READ) {
                Fail(DescribeSslError("SSL send failed", ret));
                m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
                return -1;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(Config::SENDER_SLEEP_MS));
    }
    return sent;
}

int SSLClient::Receive(char* buffer, int bufferSize) {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    if (!IsConnected()) {
        return -1;
    }

    std::lock_guard<std::mutex> tls(g_tlsMutex);
    const int ret = mbedtls_ssl_read(&m_ssl_ctx, (unsigned char*)buffer, bufferSize);
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE ||
        ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
        return -2;
    }
    if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0) {
        m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
        return 0;
    }
    if (ret < 0) {
        m_connectionState.TransitionTo(ConnectionState::Status::Disconnected);
        return -1;
    }

    return ret;
}
