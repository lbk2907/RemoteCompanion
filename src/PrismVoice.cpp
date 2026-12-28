#include "PrismVoice.h"
#include "Debug.h"
#include <algorithm>

namespace {
    // From LOWEST..HIGHEST to Prism's 0..1, with zero staying where the voice has it.
    float Scale(int value, float own) {
        const float part = static_cast<float>(value) / VoiceSettings::HIGHEST;
        return part < 0 ? own * (1 + part) : own + (1 - own) * part;
    }
}

PrismVoice::PrismVoice(PrismBackendPtr backend) : m_backend(std::move(backend)) {
    // What a speech system cannot tell stays as it is above.
    size_t voice = 0;
    if (prism_backend_get_voice(m_backend.get(), &voice) == PRISM_OK) m_voice = voice;
    (void)prism_backend_get_rate(m_backend.get(), &m_rate);
    (void)prism_backend_get_pitch(m_backend.get(), &m_pitch);
    (void)prism_backend_get_volume(m_backend.get(), &m_volume);
}

std::vector<std::string> PrismVoice::Names() {
    std::vector<std::string> names;
    size_t count = 0;
    if (prism_backend_count_voices(m_backend.get(), &count) != PRISM_OK || count == 0) {
        (void)prism_backend_refresh_voices(m_backend.get());
        (void)prism_backend_count_voices(m_backend.get(), &count);
    }
    for (size_t i = 0; i < count; i++) {
        const char* name = nullptr;
        const bool named = prism_backend_get_voice_name(m_backend.get(), i, &name) == PRISM_OK && name;
        names.emplace_back(named ? name : "");
    }
    return names;
}

void PrismVoice::Use(const VoiceSettings& settings) {
    const auto names = settings.name.empty() ? std::vector<std::string>{} : Names();
    const auto found = std::find(names.begin(), names.end(), settings.name);
    if (found != names.end()) {
        const auto voice = static_cast<size_t>(found - names.begin());
        m_changedVoice |= prism_backend_set_voice(m_backend.get(), voice) == PRISM_OK;
    } else {
        if (!settings.name.empty()) {
            DEBUG_WARN_F("SPEECH", "There is no voice {}: the system's own is used", settings.name);
        }
        // Left alone when it was never changed: not every speech system can tell which voice it began with.
        if (m_changedVoice && m_voice) (void)prism_backend_set_voice(m_backend.get(), *m_voice);
        m_changedVoice = false;
    }
    (void)prism_backend_set_rate(m_backend.get(), Scale(settings.speed, m_rate));
    (void)prism_backend_set_pitch(m_backend.get(), Scale(settings.pitch, m_pitch));
    (void)prism_backend_set_volume(m_backend.get(), m_volume * settings.volume / VoiceSettings::LOUDEST);
}

bool PrismVoice::Speak(const std::string& text, bool interrupt) {
    return prism_backend_speak(m_backend.get(), text.c_str(), interrupt) == PRISM_OK;
}

void PrismVoice::Stop() {
    (void)prism_backend_stop(m_backend.get());
}
