#ifdef _WIN32

#include "WavePlayer.h"
#include "Debug.h"
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdlib>

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

namespace {
    // The output is left running this long after the last sound: starting it again costs time, and some headphones
    // and speakers swallow the first word while they wake up.
    constexpr auto KEEP_RUNNING = std::chrono::seconds(10);

    constexpr int MOST_FAILURES = 3;
    constexpr int FADE_MS = 5;
    constexpr int PAUSE_MS = 80;
    constexpr int SILENCE = 100;  // of 32768: nobody hears this

    size_t SamplesIn(const WAVEFORMATEX& format, int milliseconds) {
        return static_cast<size_t>(format.nSamplesPerSec) * milliseconds / 1000 * format.nChannels;
    }
}

struct WavePlayer::Device {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 frames = 0;
    bool running = false;

    bool Open(IMMDeviceEnumerator* devices, const WAVEFORMATEX& format, HANDLE wake) {
        ComPtr<IMMDevice> device;
        HRESULT hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        if (SUCCEEDED(hr)) {
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(client.GetAddressOf()));
        }
        // With no length asked for, the buffer is the shortest one the output can do.
        constexpr DWORD FLAGS = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, FLAGS, 0, 0, &format, nullptr);
        if (SUCCEEDED(hr)) hr = client->SetEventHandle(wake);
        if (SUCCEEDED(hr)) hr = client->GetBufferSize(&frames);
        if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&render));
        if (FAILED(hr)) {
            DEBUG_WARN_F("SPEECH", "The sound output could not be opened: {:#x}", static_cast<unsigned>(hr));
        }
        return SUCCEEDED(hr);
    }

    void Stop() {
        client->Stop();
        client->Reset();
        running = false;
    }
};

// Windows tells it when another output becomes the default one.
class WavePlayer::DefaultWatcher : public IMMNotificationClient {
public:
    explicit DefaultWatcher(WavePlayer& player) : m_player(player) {}

    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) {
            m_player.m_reopen = true;
            SetEvent(m_player.m_wake);
        }
        return S_OK;
    }
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

    STDMETHODIMP QueryInterface(REFIID iid, void** object) override {
        if (iid != __uuidof(IUnknown) && iid != __uuidof(IMMNotificationClient)) {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        *object = this;
        return S_OK;
    }
    // It lives on the stack of the thread that registers and unregisters it.
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

private:
    WavePlayer& m_player;
};

WavePlayer::WavePlayer()
    : m_wake(CreateEventW(nullptr, FALSE, FALSE, nullptr)), m_thread(&WavePlayer::Run, this) {}

WavePlayer::~WavePlayer() {
    m_ending = true;
    SetEvent(m_wake);
    m_thread.join();
    CloseHandle(m_wake);
}

void WavePlayer::SetFormat(const WAVEFORMATEX& format) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const bool same = format.nSamplesPerSec == m_format.nSamplesPerSec && format.nChannels == m_format.nChannels;
        if (same) return;
        m_format = format;
        m_samples.clear();
        m_position = 0;
        m_openAhead = true;
        m_reopen = true;
    }
    SetEvent(m_wake);
}

void WavePlayer::Play(const int16_t* samples, size_t count) {
    if (count == 0) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_position > m_samples.size() / 2) {
            m_samples.erase(m_samples.begin(), m_samples.begin() + static_cast<ptrdiff_t>(m_position));
            m_position = 0;
        }
        m_samples.insert(m_samples.end(), samples, samples + count);
    }
    SetEvent(m_wake);
}

void WavePlayer::TrimEnd() {
    std::lock_guard<std::mutex> lock(m_mutex);
    size_t end = m_samples.size();
    while (end > m_position && std::abs(m_samples[end - 1]) < SILENCE) end--;
    const size_t channels = std::max<size_t>(m_format.nChannels, 1);
    end = (end + channels - 1) / channels * channels + SamplesIn(m_format, PAUSE_MS);
    if (end < m_samples.size()) m_samples.resize(end);
}

void WavePlayer::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    const size_t kept = std::min(m_samples.size() - m_position, SamplesIn(m_format, FADE_MS));
    m_samples.resize(m_position + kept);
    for (size_t i = 0; i < kept; i++) {
        auto& sample = m_samples[m_position + i];
        sample = static_cast<int16_t>(sample * static_cast<int>(kept - i) / static_cast<int>(kept));
    }
}

size_t WavePlayer::SilentStart(const int16_t* samples, size_t count) {
    return static_cast<size_t>(std::find_if(samples, samples + count, [](int16_t s) {
        return std::abs(s) >= SILENCE;
    }) - samples);
}

void WavePlayer::Run() {
    const bool haveCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    DWORD task = 0;
    const HANDLE priority = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    {
        ComPtr<IMMDeviceEnumerator> devices;
        DefaultWatcher watcher(*this);
        const HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                            IID_PPV_ARGS(&devices));
        if (SUCCEEDED(hr)) devices->RegisterEndpointNotificationCallback(&watcher);
        else DEBUG_ERROR_F("SPEECH", "Windows has no sound outputs: {:#x}", static_cast<unsigned>(hr));

        while (true) {
            WaitForSingleObject(m_wake, INFINITE);  // the output wakes it too, for as long as it is running
            if (m_ending) break;
            if (m_reopen.exchange(false)) m_device.reset();
            if (!devices) {
                Clear();
                continue;
            }

            WAVEFORMATEX format;
            bool open;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                format = m_format;
                open = m_openAhead || HasSound();
                m_openAhead = false;
            }
            if (!m_device && open) {
                auto device = std::make_unique<Device>();
                if (device->Open(devices.Get(), format, m_wake)) {
                    m_device = std::move(device);
                } else {
                    // Nothing to play it on. It is not kept for later, when nobody would know what it is about.
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_samples.clear();
                    m_position = 0;
                }
            }
            if (m_device) Feed();
        }

        if (m_device) m_device->Stop();
        m_device.reset();
        if (devices) devices->UnregisterEndpointNotificationCallback(&watcher);
    }
    if (priority) AvRevertMmThreadCharacteristics(priority);
    if (haveCom) CoUninitialize();
}

void WavePlayer::Feed() {
    Device& device = *m_device;
    UINT32 waiting = 0;
    BYTE* buffer = nullptr;
    HRESULT hr = device.client->GetCurrentPadding(&waiting);
    bool played = false;

    if (SUCCEEDED(hr) && waiting < device.frames) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const size_t channels = m_format.nChannels;
        const UINT32 frames = static_cast<UINT32>(
            std::min<size_t>(device.frames - waiting, (m_samples.size() - m_position) / channels));
        if (frames > 0 && !m_reopen) {
            hr = device.render->GetBuffer(frames, &buffer);
            if (SUCCEEDED(hr)) {
                std::copy_n(m_samples.begin() + static_cast<ptrdiff_t>(m_position), frames * channels,
                            reinterpret_cast<int16_t*>(buffer));
                hr = device.render->ReleaseBuffer(frames, 0);
            }
            if (SUCCEEDED(hr)) {
                m_position += frames * channels;
                played = true;
            }
        }
    }

    const auto now = Clock::now();
    if (played) m_lastSound = now;
    if (SUCCEEDED(hr) && played && !device.running) {
        hr = device.client->Start();
        device.running = SUCCEEDED(hr);
    }
    if (FAILED(hr)) {
        // The output went away, mostly by being unplugged. What is left is played on the one that is there now,
        // unless that one fails too.
        DEBUG_INFO_F("SPEECH", "The sound output is opened again: {:#x}", static_cast<unsigned>(hr));
        if (++m_failures >= MOST_FAILURES) {
            m_failures = 0;
            Clear();
            return;
        }
        m_reopen = true;
        SetEvent(m_wake);
        return;
    }
    if (played) m_failures = 0;
    // Nothing is written in between sounds: the output plays silence by itself, and the next sound has no silence
    // to wait behind.
    if (device.running && !played && waiting == 0 && now - m_lastSound > KEEP_RUNNING) device.Stop();
}

#endif
