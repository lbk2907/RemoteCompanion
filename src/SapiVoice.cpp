#ifdef _WIN32

#include "SapiVoice.h"
#include "Debug.h"
#include "WideText.h"
#include <objbase.h>
#include <sapi.h>
#include <wrl/client.h>
#include <atomic>

using Microsoft::WRL::ComPtr;

// What SAPI takes for a sound card. It always has room, so SAPI makes the sound as fast as it can.
class SapiVoice::Output : public ISpAudio, public ISpEventSource, public ISpEventSink {
public:
    explicit Output(WavePlayer& player)
        : m_player(player), m_ready(CreateEventW(nullptr, TRUE, TRUE, nullptr)) {
        SetPcm(22050, 1);
    }

    void SetPcm(DWORD rate, WORD channels) {
        const WORD frame = static_cast<WORD>(channels * sizeof(int16_t));
        m_format = {WAVE_FORMAT_PCM, channels, rate, rate * frame, frame, 8 * sizeof(int16_t), 0};
        m_playable = true;
    }

    const WAVEFORMATEX& Format() const { return m_format; }

    // False for a voice that makes sound the player cannot take.
    bool IsPlayable() const { return m_playable; }

    // While it is set, what SAPI writes goes nowhere.
    void SetSilent(bool silent) { m_silent = silent; }

    // The sound.
    STDMETHODIMP Write(const void* data, ULONG size, ULONG* written) override {
        if (written) *written = size;
        m_written += size;
        if (m_silent) return S_OK;
        auto samples = static_cast<const int16_t*>(data);
        size_t count = size / sizeof(int16_t);
        if (m_atStart) {
            const size_t silent = WavePlayer::SilentStart(samples, count) / m_format.nChannels * m_format.nChannels;
            if (silent >= count) return S_OK;
            samples += silent;
            count -= silent;
            m_atStart = false;
        }
        m_player.Play(samples, count);
        return S_OK;
    }

    // SAPI tells it where each text begins and ends.
    STDMETHODIMP AddEvents(const SPEVENT* events, ULONG count) override {
        for (ULONG i = 0; i < count; i++) {
            if (events[i].eEventId == SPEI_START_INPUT_STREAM) m_atStart = true;
            else if (events[i].eEventId == SPEI_END_INPUT_STREAM && !m_silent) m_player.TrimEnd();
        }
        return S_OK;
    }

    // What it is like.
    STDMETHODIMP GetFormat(GUID* id, WAVEFORMATEX** format) override {
        if (!id || !format) return E_POINTER;
        *format = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
        if (!*format) return E_OUTOFMEMORY;
        **format = m_format;
        *id = SPDFID_WaveFormatEx;
        return S_OK;
    }
    STDMETHODIMP GetDefaultFormat(GUID* id, WAVEFORMATEX** format) override { return GetFormat(id, format); }
    STDMETHODIMP SetFormat(REFGUID, const WAVEFORMATEX* format) override {
        if (!format) return E_POINTER;
        m_format = *format;
        m_format.cbSize = 0;
        m_playable = format->wFormatTag == WAVE_FORMAT_PCM && format->wBitsPerSample == 8 * sizeof(int16_t);
        return S_OK;
    }
    STDMETHODIMP GetStatus(SPAUDIOSTATUS* status) override {
        if (!status) return E_POINTER;
        *status = {};
        status->cbFreeBuffSpace = status->cbNonBlockingIO = PLENTY;
        status->State = SPAS_RUN;
        status->CurSeekPos = status->CurDevicePos = m_written;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER* position) override {
        if (position) position->QuadPart = m_written;
        return S_OK;
    }
    // Set for good: SAPI waits for it when it wants to know that everything was played.
    STDMETHODIMP_(HANDLE) EventHandle() override { return m_ready; }
    STDMETHODIMP_(HANDLE) GetNotifyEventHandle() override { return m_ready; }
    STDMETHODIMP GetVolumeLevel(ULONG* level) override { return Give(level, 100ul); }
    STDMETHODIMP GetBufferNotifySize(ULONG* size) override { return Give(size, 0ul); }
    STDMETHODIMP GetBufferInfo(SPAUDIOBUFFERINFO* info) override { return Give(info, {25, 500, 0}); }
    STDMETHODIMP GetEventInterest(ULONGLONG* interest) override { return Give(interest, 0ull); }
    STDMETHODIMP GetInfo(SPEVENTSOURCEINFO* info) override { return Give(info, {}); }
    STDMETHODIMP GetEvents(ULONG, SPEVENT*, ULONG* fetched) override {
        if (fetched) *fetched = 0;
        return S_FALSE;
    }

    // What makes no difference here.
    STDMETHODIMP SetState(SPAUDIOSTATE, ULONGLONG) override { return S_OK; }
    STDMETHODIMP SetBufferInfo(const SPAUDIOBUFFERINFO*) override { return S_OK; }
    STDMETHODIMP SetVolumeLevel(ULONG) override { return S_OK; }
    STDMETHODIMP SetBufferNotifySize(ULONG) override { return S_OK; }
    STDMETHODIMP Commit(DWORD) override { return S_OK; }
    STDMETHODIMP Revert() override { return S_OK; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return S_OK; }
    STDMETHODIMP SetInterest(ULONGLONG, ULONGLONG) override { return S_OK; }
    STDMETHODIMP SetNotifySink(ISpNotifySink*) override { return S_OK; }
    STDMETHODIMP SetNotifyWin32Event() override { return S_OK; }
    STDMETHODIMP WaitForNotifyEvent(DWORD) override { return S_OK; }
    STDMETHODIMP Read(void*, ULONG, ULONG*) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG*, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream**) override { return E_NOTIMPL; }
    STDMETHODIMP SetNotifyWindowMessage(HWND, UINT, WPARAM, LPARAM) override { return E_NOTIMPL; }
    STDMETHODIMP SetNotifyCallbackFunction(SPNOTIFYCALLBACK*, WPARAM, LPARAM) override { return E_NOTIMPL; }
    STDMETHODIMP SetNotifyCallbackInterface(ISpNotifyCallback*, WPARAM, LPARAM) override { return E_NOTIMPL; }

    STDMETHODIMP QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(ISequentialStream) || iid == __uuidof(IStream) ||
            iid == __uuidof(ISpStreamFormat) || iid == __uuidof(ISpAudio)) {
            *object = static_cast<ISpAudio*>(this);
        } else if (iid == __uuidof(ISpNotifySource) || iid == __uuidof(ISpEventSource)) {
            *object = static_cast<ISpEventSource*>(this);
        } else if (iid == __uuidof(ISpEventSink)) {
            *object = static_cast<ISpEventSink*>(this);
        } else {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_references; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG left = --m_references;
        if (left == 0) delete this;
        return left;
    }

private:
    static constexpr ULONG PLENTY = 1 << 20;

    virtual ~Output() { CloseHandle(m_ready); }

    template <typename T>
    static HRESULT Give(T* place, const T& value) {
        if (!place) return E_POINTER;
        *place = value;
        return S_OK;
    }

    WavePlayer& m_player;
    HANDLE m_ready;
    WAVEFORMATEX m_format{};
    bool m_playable = true;
    bool m_atStart = true;  // of a text, where the voices put silence
    std::atomic<bool> m_silent{true};
    std::atomic<ULONGLONG> m_written{0};
    std::atomic<ULONG> m_references{1};
};

struct SapiVoice::Sapi {
    bool haveCom = false;
    ComPtr<ISpVoice> voice;
    ComPtr<Output> output;

    ComPtr<IEnumSpObjectTokens> Tokens() const {
        ComPtr<ISpObjectTokenCategory> voices;
        ComPtr<IEnumSpObjectTokens> tokens;
        HRESULT hr = CoCreateInstance(__uuidof(SpObjectTokenCategory), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voices));
        if (SUCCEEDED(hr)) hr = voices->SetId(SPCAT_VOICES, FALSE);
        if (SUCCEEDED(hr)) voices->EnumTokens(nullptr, nullptr, &tokens);
        return tokens;
    }

    static std::string NameOf(ISpObjectToken* token) {
        LPWSTR text = nullptr;
        if (FAILED(token->GetStringValue(nullptr, &text))) return {};
        const std::string name = WideText::ToUtf8(text);
        CoTaskMemFree(text);
        return name;
    }

    // Empty for a name no voice has.
    ComPtr<ISpObjectToken> Find(const std::string& name) const {
        ComPtr<ISpObjectToken> token;
        if (const auto tokens = Tokens()) {
            while (tokens->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
                if (NameOf(token.Get()) == name) return token;
            }
        }
        return nullptr;
    }

    // Returns when SAPI is done with what it was speaking.
    void Stop(WavePlayer& player) const {
        output->SetSilent(true);
        player.Clear();
        voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        player.Clear();  // of a piece that was on its way
    }
};

namespace {
    std::wstring ToSapiXml(const std::wstring& text, int pitch) {
        std::wstring xml = L"<pitch absmiddle=\"" + std::to_wstring(pitch) + L"\">";
        for (const wchar_t c : text) {
            switch (c) {
                case L'&': xml += L"&amp;"; break;
                case L'<': xml += L"&lt;"; break;
                case L'>': xml += L"&gt;"; break;
                default: xml += c >= 0x20 ? c : L' ';
            }
        }
        return xml + L"</pitch>";
    }
}

SapiVoice::SapiVoice() : m_sapi(std::make_unique<Sapi>()) {
    m_sapi->haveCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const HRESULT hr = CoCreateInstance(__uuidof(SpVoice), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&m_sapi->voice));
    if (FAILED(hr)) {
        DEBUG_WARN_F("SPEECH", "There is no SAPI 5: {:#x}", static_cast<unsigned>(hr));
        return;
    }
    m_sapi->output.Attach(new Output(m_player));
}

SapiVoice::~SapiVoice() {
    if (m_loaded) {
        m_sapi->Stop(m_player);
        m_sapi->voice->SetOutput(nullptr, FALSE);
    }
    const bool haveCom = m_sapi->haveCom;
    m_sapi.reset();
    if (haveCom) CoUninitialize();
}

bool SapiVoice::IsAvailable() const {
    if (!m_sapi->voice) return false;
    ULONG count = 0;
    const auto tokens = m_sapi->Tokens();
    return tokens && SUCCEEDED(tokens->GetCount(&count)) && count > 0;
}

std::vector<std::string> SapiVoice::Names() {
    std::vector<std::string> names;
    if (const auto tokens = m_sapi->Tokens()) {
        ComPtr<ISpObjectToken> token;
        while (tokens->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
            names.push_back(Sapi::NameOf(token.Get()));
        }
    }
    return names;
}

void SapiVoice::Use(const VoiceSettings& settings) {
    if (!m_sapi->voice) return;
    if (!m_loaded || settings.name != m_settings.name) m_loaded = Load(settings.name);
    m_settings = settings;
    m_sapi->voice->SetRate(settings.speed);
    m_sapi->voice->SetVolume(static_cast<USHORT>(settings.volume));
}

bool SapiVoice::Load(const std::string& name) {
    const auto& voice = m_sapi->voice;
    const auto& output = m_sapi->output;
    if (m_loaded) m_sapi->Stop(m_player);

    ComPtr<ISpObjectToken> token;
    if (!name.empty()) {
        token = m_sapi->Find(name);
        if (!token) DEBUG_WARN_F("SPEECH", "There is no voice {}: the system's own is used", name);
    }
    HRESULT hr = voice->SetVoice(token.Get());
    if (FAILED(hr) && token) {
        DEBUG_WARN_F("SPEECH", "The voice {} does not load: {:#x}", name, static_cast<unsigned>(hr));
        hr = voice->SetVoice(nullptr);
    }

    // It is given again with every voice: only then does SAPI ask for the sound as this voice makes it.
    if (SUCCEEDED(hr)) hr = voice->SetOutput(static_cast<ISpAudio*>(output.Get()), TRUE);
    if (SUCCEEDED(hr) && !output->IsPlayable()) {
        output->SetPcm(22050, 1);
        hr = voice->SetOutput(static_cast<ISpAudio*>(output.Get()), FALSE);
    }
    if (FAILED(hr)) {
        DEBUG_ERROR_F("SPEECH", "SAPI 5 could not be used: {:#x}", static_cast<unsigned>(hr));
        return false;
    }
    m_player.SetFormat(output->Format());

    output->SetSilent(true);
    voice->Speak(L"a", SPF_ASYNC | SPF_IS_NOT_XML, nullptr);
    m_warming = true;
    return true;
}

bool SapiVoice::Speak(const std::string& text, bool interrupt) {
    if (!m_loaded) return false;
    if (interrupt || m_warming) m_sapi->Stop(m_player);
    m_warming = false;
    m_sapi->output->SetSilent(false);

    const std::wstring wide = WideText::FromUtf8(text);
    const HRESULT hr = m_settings.pitch == 0
        ? m_sapi->voice->Speak(wide.c_str(), SPF_ASYNC | SPF_IS_NOT_XML, nullptr)
        : m_sapi->voice->Speak(ToSapiXml(wide, m_settings.pitch).c_str(), SPF_ASYNC | SPF_IS_XML | SPF_PARSE_SAPI,
                               nullptr);
    if (FAILED(hr)) DEBUG_WARN_F("SPEECH", "SAPI 5 did not take the text: {:#x}", static_cast<unsigned>(hr));
    return SUCCEEDED(hr);
}

void SapiVoice::Stop() {
    if (!m_loaded) return;
    m_sapi->Stop(m_player);
    m_warming = false;
}

#endif
