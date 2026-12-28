#pragma once
#ifdef _WIN32
#include <windows.h>
#else
#include <cstddef>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

// Only one copy of the program can run at a time: two would both take the keys, and both speak. The copy that has the
// place keeps it for as long as this object lives.
class SingleInstance {
public:
    // Waits a moment for a copy that is just ending.
    SingleInstance();
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    bool IsOnly() const { return m_only; }

private:
    static constexpr int WAIT_MS = 2000;
    bool m_only = false;
#ifdef _WIN32
    HANDLE m_mutex;
#else
    static constexpr int TRY_EVERY_MS = 100;
    int m_socket;
#endif
};

#ifdef _WIN32

inline SingleInstance::SingleInstance() : m_mutex(CreateMutexW(nullptr, FALSE, L"Local\\RemoteCompanion")) {
    // There is none when a copy that runs as administrator has it.
    if (!m_mutex) return;
    const DWORD result = WaitForSingleObject(m_mutex, WAIT_MS);
    m_only = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
}

inline SingleInstance::~SingleInstance() {
    if (m_only) ReleaseMutex(m_mutex);
    if (m_mutex) CloseHandle(m_mutex);
}

#else

// The name starts with a zero, so it is no file and disappears with the program.
inline SingleInstance::SingleInstance() : m_socket(socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0)) {
    constexpr char name[] = "remotecompanion";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path + 1, name, sizeof(name) - 1);
    const auto size = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + sizeof(name));

    for (int waited = 0; !m_only; waited += TRY_EVERY_MS) {
        m_only = bind(m_socket, reinterpret_cast<const sockaddr*>(&address), size) == 0;
        if (m_only || waited >= WAIT_MS) break;
        usleep(TRY_EVERY_MS * 1000);
    }
}

inline SingleInstance::~SingleInstance() {
    if (m_socket >= 0) close(m_socket);
}

#endif
