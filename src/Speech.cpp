#include "Speech.h"
#include "Debug.h"
#include "NvdaController.h"
#include <prism.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

bool Speech::s_initialized = false;
bool Speech::s_enabled = true;

namespace {
    using Clock = std::chrono::steady_clock;

    // How often a look is taken at which screen reader is running, at the most, and only when there is something
    // to say.
    constexpr auto LOOK_INTERVAL = std::chrono::seconds(2);

    struct KnownReader {
        PrismBackendId backend;
        Speech::Reader reader;
    };

    // In the order in which "automatic" looks for them.
    const KnownReader KNOWN_READERS[] = {
#ifdef _WIN32
        {PRISM_BACKEND_NVDA,          {"nvda",          "NVDA"}},
        {PRISM_BACKEND_JAWS,          {"jaws",          "JAWS"}},
        {PRISM_BACKEND_ZOOM_TEXT,     {"zoomtext",      "ZoomText"}},
        {PRISM_BACKEND_ZDSR,          {"zdsr",          "ZDSR"}},
        {PRISM_BACKEND_PC_TALKER,     {"pc_talker",     "PC-Talker"}},
        {PRISM_BACKEND_BOY_PC_READER, {"boy_pc_reader", "Boy PC Reader"}},
        {PRISM_BACKEND_SENSE_READER,  {"sense_reader",  "Sense Reader"}},
        {PRISM_BACKEND_SYSTEM_ACCESS, {"system_access", "System Access"}},
        {PRISM_BACKEND_WINDOW_EYES,   {"window_eyes",   "Window-Eyes"}},
#else
        {PRISM_BACKEND_ORCA,          {"orca",          "Orca"}},
#endif
    };

    // The voices "automatic" speaks with when no screen reader is running.
    const PrismBackendId VOICES[] = {
#ifdef _WIN32
        PRISM_BACKEND_SAPI,
        PRISM_BACKEND_ONE_CORE,
#else
        PRISM_BACKEND_SPEECH_DISPATCHER,
        PRISM_BACKEND_SPIEL,
#endif
    };

    struct BackendDeleter {
        void operator()(PrismBackend* backend) const { prism_backend_free(backend); }
    };
    using BackendPtr = std::unique_ptr<PrismBackend, BackendDeleter>;

    struct ContextDeleter {
        void operator()(PrismContext* context) const { prism_shutdown(context); }
    };
    using ContextPtr = std::unique_ptr<PrismContext, ContextDeleter>;

    struct Request {
        std::string text;  // empty: only stop
        bool interrupt = false;
    };

    std::mutex g_mutex;  // for everything down to g_plainVoice
    std::condition_variable g_wake;
    std::deque<Request> g_requests;
    std::string g_reader = Speech::AUTOMATIC;
    bool g_direct = false;
    bool g_choiceChanged = false;
    bool g_ending = false;
    std::atomic<bool> g_plainVoice{false};
    std::thread g_thread;

    bool IsRunning(PrismBackend* backend) {
        return (prism_backend_get_features(backend) & PRISM_BACKEND_IS_SUPPORTED_AT_RUNTIME) != 0;
    }

    // Everything that talks to a screen reader or a voice, all of it on one thread. A reader that is slow to
    // answer then holds up neither the connection nor the keyboard.
    class Speaker {
    public:
        ~Speaker() {
            Release();
        }

        void Choose(const std::string& reader, bool direct) {
            StopSpeaking();
            Release();
            m_direct = direct;
            m_wanted = PRISM_BACKEND_INVALID;
            for (const auto& known : KNOWN_READERS) {
                if (reader == known.reader.id) m_wanted = known.backend;
            }
        }

        void Handle(const Request& request) {
            if (request.text.empty()) {
                StopSpeaking();
                return;
            }
            // The second attempt is for a reader that ended, or ended and started again, since the last look.
            for (int attempt = 0; attempt < 2; attempt++) {
                if (!Find(attempt > 0)) return;
                if (Say(request)) return;
                DEBUG_INFO("SPEECH", "The text could not be spoken, looking for the reader again");
                Release();
            }
        }

    private:
        bool Say(const Request& request) {
            if (m_direct) return NvdaController::Speak(request.text, request.interrupt);
            return prism_backend_speak(m_backend.get(), request.text.c_str(), request.interrupt) == PRISM_OK;
        }

        void StopSpeaking() {
            if (m_direct) NvdaController::Cancel();
            else if (m_backend) (void)prism_backend_stop(m_backend.get());
        }

        void Release() {
            m_backend.reset();
            m_backendId = PRISM_BACKEND_INVALID;
            g_plainVoice = false;
            m_nextLook = {};
        }

        // Whether there is something to speak through. What was found is kept until the next look.
        bool Find(bool lookNow) {
            const auto now = Clock::now();
            if (!lookNow && now < m_nextLook) return m_found;
            m_found = m_direct ? NvdaController::IsRunning() : FindBackend();
            m_nextLook = now + LOOK_INTERVAL;
            return m_found;
        }

        bool FindBackend() {
            if (!m_context) {
                PrismConfig config = prism_config_init();
                m_context.reset(prism_init(&config));
                if (!m_context) {
                    DEBUG_ERROR("SPEECH", "Failed to initialize Prism");
                    return false;
                }
            }

            const bool haveReader = m_backend && !g_plainVoice;
            if (haveReader && IsRunning(m_backend.get())) return true;
            if (haveReader) {
                DEBUG_INFO_F("SPEECH", "{} is no longer running", prism_registry_name(m_context.get(), m_backendId));
                Release();
            }

            for (const auto& known : KNOWN_READERS) {
                if (m_wanted != PRISM_BACKEND_INVALID && m_wanted != known.backend) continue;
                if (Use(known.backend, false)) return true;
            }
            if (m_wanted != PRISM_BACKEND_INVALID) return false;

            if (m_backend) return true;
            for (const auto voice : VOICES) {
                if (Use(voice, true)) return true;
            }
            return false;
        }

        bool Use(PrismBackendId id, bool isVoice) {
            if (!prism_registry_exists(m_context.get(), id)) return false;
            BackendPtr backend(prism_registry_create(m_context.get(), id));
            if (!backend || !IsRunning(backend.get())) return false;
            const PrismError error = prism_backend_initialize(backend.get());
            if (error != PRISM_OK && error != PRISM_ERROR_ALREADY_INITIALIZED) {
                DEBUG_WARN_F("SPEECH", "{} could not be used: error {}",
                             prism_registry_name(m_context.get(), id), static_cast<int>(error));
                return false;
            }
            StopSpeaking();
            m_backend = std::move(backend);
            m_backendId = id;
            g_plainVoice = isVoice;
            DEBUG_INFO_F("SPEECH", "Speaking through {}", prism_registry_name(m_context.get(), id));
            return true;
        }

        ContextPtr m_context;
        BackendPtr m_backend;  // after m_context, so that it goes first
        PrismBackendId m_backendId = PRISM_BACKEND_INVALID;
        PrismBackendId m_wanted = PRISM_BACKEND_INVALID;  // invalid: any
        bool m_direct = false;
        bool m_found = false;
        Clock::time_point m_nextLook{};
    };

    void Run() {
        Speaker speaker;
        std::unique_lock<std::mutex> lock(g_mutex);
        g_choiceChanged = true;
        while (true) {
            g_wake.wait(lock, [] { return g_ending || g_choiceChanged || !g_requests.empty(); });
            if (g_ending) return;

            if (g_choiceChanged) {
                g_choiceChanged = false;
                const std::string reader = g_reader;
                const bool direct = g_direct;
                lock.unlock();
                speaker.Choose(reader, direct);
                lock.lock();
                continue;
            }

            const Request request = std::move(g_requests.front());
            g_requests.pop_front();
            lock.unlock();
            speaker.Handle(request);
            lock.lock();
        }
    }

    void Post(Request request) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (request.interrupt || request.text.empty()) g_requests.clear();
            g_requests.push_back(std::move(request));
        }
        g_wake.notify_one();
    }
}

bool Speech::Initialize() {
    if (s_initialized) return true;
    g_ending = false;
    g_requests.clear();
    g_thread = std::thread(Run);
    s_initialized = true;
    DEBUG_INFO("SPEECH", "Speech started");
    return true;
}

void Speech::Cleanup() {
    if (!s_initialized) return;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ending = true;
    }
    g_wake.notify_one();
    g_thread.join();
    s_initialized = false;
    DEBUG_INFO("SPEECH", "Speech ended");
}

void Speech::Speak(std::string_view text, bool interrupt) {
    if (!s_initialized || !s_enabled || text.empty()) return;
    DEBUG_VERBOSE_F("SPEECH", "Speaking: {}", text);
    Post({std::string(text), interrupt});
}

void Speech::Stop() {
    if (!s_initialized) return;
    Post({});
    DEBUG_VERBOSE("SPEECH", "Speech stopped");
}

bool Speech::UsesScreenReader() {
    return !g_plainVoice;
}

const std::vector<Speech::Reader>& Speech::Readers() {
    static const std::vector<Reader> readers = [] {
        std::vector<Reader> all = {{AUTOMATIC, "Automatic"}};
        for (const auto& known : KNOWN_READERS) all.push_back(known.reader);
        return all;
    }();
    return readers;
}

bool Speech::SetReader(std::string_view id) {
    const auto& readers = Readers();
    if (std::none_of(readers.begin(), readers.end(), [&](const Reader& r) { return id == r.id; })) return false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_reader == id) return true;
        g_reader = id;
        g_choiceChanged = true;
    }
    g_wake.notify_one();
    return true;
}

std::string Speech::GetReader() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_reader;
}

void Speech::SetDirectNvda(bool direct) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_direct == direct) return;
        g_direct = direct;
        g_choiceChanged = true;
    }
    g_wake.notify_one();
}

bool Speech::IsDirectNvda() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_direct;
}
