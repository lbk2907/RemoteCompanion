#include "Speech.h"
#include "Debug.h"
#include "NvdaController.h"
#include "PrismVoice.h"
#include "SapiVoice.h"
#include <prism.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>

bool Speech::s_initialized = false;
bool Speech::s_enabled = true;

namespace {
    using Clock = std::chrono::steady_clock;

    // How often a look is taken at which screen reader is running, at the most, and only when there is something
    // to say. One look for all of them takes some 30 ms.
    constexpr auto LOOK_INTERVAL = std::chrono::seconds(2);

    struct Known {
        PrismBackendId backend;
        Speech::Reader reader;
        bool isVoice = false;
    };

    // In the order in which "automatic" looks for them: a voice speaks only when no screen reader is running.
    const Known KNOWN[] = {
#ifdef _WIN32
        {PRISM_BACKEND_NVDA,              {"nvda",              "NVDA"}},
        {PRISM_BACKEND_JAWS,              {"jaws",              "JAWS"}},
        {PRISM_BACKEND_ZOOM_TEXT,         {"zoomtext",          "ZoomText"}},
        {PRISM_BACKEND_ZDSR,              {"zdsr",              "ZDSR"}},
        {PRISM_BACKEND_PC_TALKER,         {"pc_talker",         "PC-Talker"}},
        {PRISM_BACKEND_BOY_PC_READER,     {"boy_pc_reader",     "Boy PC Reader"}},
        {PRISM_BACKEND_SENSE_READER,      {"sense_reader",      "Sense Reader"}},
        {PRISM_BACKEND_SYSTEM_ACCESS,     {"system_access",     "System Access"}},
        {PRISM_BACKEND_WINDOW_EYES,       {"window_eyes",       "Window-Eyes"}},
        {PRISM_BACKEND_SAPI,              {"sapi5",             "SAPI 5"},            true},
        {PRISM_BACKEND_ONE_CORE,          {"one_core",          "Windows OneCore"},   true},
#else
        {PRISM_BACKEND_ORCA,              {"orca",              "Orca"}},
        {PRISM_BACKEND_SPEECH_DISPATCHER, {"speech_dispatcher", "Speech Dispatcher"}, true},
        {PRISM_BACKEND_SPIEL,             {"spiel",             "Spiel"},             true},
#endif
    };

    struct ContextDeleter {
        void operator()(PrismContext* context) const { prism_shutdown(context); }
    };
    using ContextPtr = std::unique_ptr<PrismContext, ContextDeleter>;

    struct Request {
        std::string text;  // empty: only stop
        bool interrupt = false;
    };

    // While a voice speaks and not a screen reader.
    std::atomic<bool> g_plainVoice{false};

    bool IsRunning(PrismBackend* backend) {
        return (prism_backend_get_features(backend) & PRISM_BACKEND_IS_SUPPORTED_AT_RUNTIME) != 0;
    }

    // Everything that talks to a screen reader or a voice, all of it on one thread. A reader that is slow to
    // answer then holds up neither the connection nor the keyboard.
    class Speaker {
    public:
        void Choose(const std::string& reader, bool direct) {
            StopSpeaking();
            Release();
            m_direct = direct;
            const auto known = std::find_if(std::begin(KNOWN), std::end(KNOWN),
                                            [&](const Known& k) { return reader == k.reader.id; });
            m_wanted = known == std::end(KNOWN) ? nullptr : known;
            // Now and not at the first text, which would have to wait for a voice to load.
            Find(true);
        }

        void SetVoice(const VoiceSettings& settings) {
            m_settings = settings;
            if (g_plainVoice) m_voice->Use(settings);
            else if (m_voice) m_voice->Stop();
        }

        void TryVoice(const VoiceSettings& settings) {
            if (!HaveVoice()) return;
            m_voice->Use(settings);
            m_voice->Speak(TRY_TEXT, true);
        }

        Speech::Voices GetVoices() {
            if (!HaveVoice()) return {};
            return {m_voiceKind->reader.name, m_voice->Names()};
        }

        void Handle(const Request& request) {
            if (request.text.empty()) {
                StopSpeaking();
                return;
            }
            // The second attempt is for a reader that ended, or ended and started again, since the last look.
            for (int attempt = 0; attempt < 2; attempt++) {
                if (!Find(attempt > 0)) return;
                if (Say(request)) {
                    LookBehindVoice(request);
                    return;
                }
                DEBUG_INFO("SPEECH", "The text could not be spoken, looking for the reader again");
                Release();
            }
        }

    private:
        bool Say(const Request& request) {
            if (m_direct) return NvdaController::Speak(request.text, request.interrupt);
            if (g_plainVoice) return m_voice->Speak(request.text, request.interrupt);
            return prism_backend_speak(m_reader.get(), request.text.c_str(), request.interrupt) == PRISM_OK;
        }

        void StopSpeaking() {
            if (m_direct) NvdaController::Cancel();
            else if (g_plainVoice) m_voice->Stop();
            else if (m_reader) (void)prism_backend_stop(m_reader.get());
        }

        // The voice is kept: it can take a second to load again.
        void Release() {
            m_reader.reset();
            g_plainVoice = false;
            m_nextLook = {};
        }

        // A voice does not wait for the look: it is taken once the voice speaks. A screen reader that was started
        // since the last one then says the text from its beginning.
        void LookBehindVoice(const Request& request) {
            if (!g_plainVoice || m_wanted || Clock::now() < m_nextLook) return;
            if (FindReader()) Say(request);
            m_nextLook = Clock::now() + LOOK_INTERVAL;
        }

        // Whether there is something to speak through. What was found is kept until the next look.
        bool Find(bool lookNow) {
            const auto now = Clock::now();
            if (!lookNow && (g_plainVoice || now < m_nextLook)) return m_found;
            if (m_direct) m_found = NvdaController::IsRunning();
            else if (m_wanted && m_wanted->isVoice) m_found = UseVoice();
            else m_found = FindReader() || (!m_wanted && UseVoice());
            m_nextLook = now + LOOK_INTERVAL;
            return m_found;
        }

        bool FindReader() {
            if (m_reader && IsRunning(m_reader.get())) return true;
            if (m_reader) {
                DEBUG_INFO("SPEECH", "The screen reader is no longer running");
                Release();
            }
            for (const auto& known : KNOWN) {
                if (known.isVoice || (m_wanted && m_wanted != &known)) continue;
                auto backend = Open(known);
                if (!backend) continue;
                StopSpeaking();
                g_plainVoice = false;
                m_reader = std::move(backend);
                DEBUG_INFO_F("SPEECH", "Speaking through {}", known.reader.name);
                return true;
            }
            return false;
        }

        bool UseVoice() {
            if (g_plainVoice) return true;
            if (!HaveVoice()) return false;
            m_voice->Use(m_settings);
            g_plainVoice = true;
            DEBUG_INFO_F("SPEECH", "Speaking with {}", m_voiceKind->reader.name);
            return true;
        }

        // Has m_voice be the chosen voice, or with a screen reader or none chosen, the first one there is.
        bool HaveVoice() {
            for (const auto& known : KNOWN) {
                if (!known.isVoice || (m_wanted && m_wanted->isVoice && m_wanted != &known)) continue;
                if (m_voice && m_voiceKind == &known) return true;
                auto voice = MakeVoice(known);
                if (!voice) continue;
                m_voice = std::move(voice);
                m_voiceKind = &known;
                return true;
            }
            return false;
        }

        std::unique_ptr<VoiceEngine> MakeVoice(const Known& known) {
#ifdef _WIN32
            if (known.backend == PRISM_BACKEND_SAPI) {
                auto sapi = std::make_unique<SapiVoice>();
                return sapi->IsAvailable() ? std::move(sapi) : nullptr;
            }
#endif
            auto backend = Open(known);
            return backend ? std::make_unique<PrismVoice>(std::move(backend)) : nullptr;
        }

        // Empty when it is not running, or not there at all.
        PrismBackendPtr Open(const Known& known) {
            if (!m_context) {
                PrismConfig config = prism_config_init();
                m_context.reset(prism_init(&config));
                if (!m_context) {
                    DEBUG_ERROR("SPEECH", "Failed to initialize Prism");
                    return nullptr;
                }
            }
            if (!prism_registry_exists(m_context.get(), known.backend)) return nullptr;
            PrismBackendPtr backend(prism_registry_create(m_context.get(), known.backend));
            if (!backend || !IsRunning(backend.get())) return nullptr;
            const PrismError error = prism_backend_initialize(backend.get());
            if (error == PRISM_OK || error == PRISM_ERROR_ALREADY_INITIALIZED) return backend;
            DEBUG_WARN_F("SPEECH", "{} could not be used: error {}", known.reader.name, static_cast<int>(error));
            return nullptr;
        }

        static constexpr const char* TRY_TEXT = "This is how the remote computer will sound.";

        ContextPtr m_context;  // before what is made with it, so that it goes last
        PrismBackendPtr m_reader;
        std::unique_ptr<VoiceEngine> m_voice;  // speaks while g_plainVoice is set
        const Known* m_voiceKind = nullptr;
        const Known* m_wanted = nullptr;  // null: automatic
        VoiceSettings m_settings;
        bool m_direct = false;
        bool m_found = false;
        Clock::time_point m_nextLook{};
    };

    std::mutex g_mutex;  // for everything down to g_ending
    std::condition_variable g_wake;
    std::deque<Request> g_requests;
    std::deque<std::function<void(Speaker&)>> g_tasks;
    std::string g_reader = Speech::AUTOMATIC;
    VoiceSettings g_voice;
    bool g_direct = false;
    bool g_choiceChanged = false;
    bool g_ending = true;
    std::thread g_thread;

    void Run() {
        Speaker speaker;
        std::unique_lock<std::mutex> lock(g_mutex);
        speaker.SetVoice(g_voice);
        while (true) {
            g_wake.wait(lock, [] {
                return g_ending || g_choiceChanged || !g_tasks.empty() || !g_requests.empty();
            });
            if (g_ending) return;

            if (g_choiceChanged) {
                g_choiceChanged = false;
                const std::string reader = g_reader;
                const bool direct = g_direct;
                lock.unlock();
                speaker.Choose(reader, direct);
            } else if (!g_tasks.empty()) {
                const auto task = std::move(g_tasks.front());
                g_tasks.pop_front();
                lock.unlock();
                task(speaker);
            } else {
                const Request request = std::move(g_requests.front());
                g_requests.pop_front();
                lock.unlock();
                speaker.Handle(request);
            }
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

    // Has the speech thread do something else than speak. Nothing happens when there is no such thread.
    void PostTask(std::function<void(Speaker&)> task) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_ending) return;
            g_tasks.push_back(std::move(task));
        }
        g_wake.notify_one();
    }
}

bool Speech::Initialize() {
    if (s_initialized) return true;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ending = false;
        g_choiceChanged = true;
        g_requests.clear();
    }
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
    g_tasks.clear();  // whoever waits for one of these gets no answer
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
        for (const auto& known : KNOWN) all.push_back(known.reader);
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

void Speech::SetVoice(const VoiceSettings& voice) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_voice = voice;
        g_voice.KeepInRange();
    }
    PostTask([settings = GetVoice()](Speaker& speaker) { speaker.SetVoice(settings); });
}

VoiceSettings Speech::GetVoice() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_voice;
}

Speech::Voices Speech::GetVoices() {
    auto answer = std::make_shared<std::promise<Voices>>();
    auto voices = answer->get_future();
    PostTask([answer = std::move(answer)](Speaker& speaker) { answer->set_value(speaker.GetVoices()); });
    try {
        return voices.get();
    } catch (const std::future_error&) {
        return {};  // there is no speech, or it ended
    }
}

void Speech::TryVoice(const VoiceSettings& voice) {
    VoiceSettings settings = voice;
    settings.KeepInRange();
    PostTask([settings](Speaker& speaker) { speaker.TryVoice(settings); });
}
