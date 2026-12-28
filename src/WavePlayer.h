#pragma once
#ifdef _WIN32

#include <windows.h>
#include <mmreg.h>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Plays 16-bit sound on the default output while it is still being made: the first piece handed over is heard at
// once, however long the rest takes. It moves along when the default output changes.
class WavePlayer {
public:
    WavePlayer();
    ~WavePlayer();
    WavePlayer(const WavePlayer&) = delete;
    WavePlayer& operator=(const WavePlayer&) = delete;

    // What waits to be played in another format is dropped.
    void SetFormat(const WAVEFORMATEX& format);

    void Play(const int16_t* samples, size_t count);

    // Leaves no more than a short pause of the silence at the end of what waits to be played.
    void TrimEnd();

    // Drops what waits to be played, with a fade too short to hear in place of a click.
    void Clear();

    // The number of samples at the start of these that are silence.
    static size_t SilentStart(const int16_t* samples, size_t count);

private:
    struct Device;
    class DefaultWatcher;

    void Run();
    void Feed();
    bool HasSound() const { return m_position < m_samples.size(); }

    std::mutex m_mutex;  // for the four below
    WAVEFORMATEX m_format{};
    std::vector<int16_t> m_samples;
    size_t m_position = 0;
    bool m_openAhead = false;

    std::atomic<bool> m_reopen{false};
    std::atomic<bool> m_ending{false};
    HANDLE m_wake;

    // The player's own thread only.
    std::unique_ptr<Device> m_device;
    std::chrono::steady_clock::time_point m_lastSound{};
    int m_failures = 0;

    std::thread m_thread;
};

#endif
