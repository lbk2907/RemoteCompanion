#pragma once
#include "VoiceEngine.h"
#include <prism.h>
#include <memory>
#include <optional>

struct PrismBackendDeleter {
    void operator()(PrismBackend* backend) const { prism_backend_free(backend); }
};
using PrismBackendPtr = std::unique_ptr<PrismBackend, PrismBackendDeleter>;

// A speech system Prism speaks to: OneCore on Windows, Speech Dispatcher and Spiel on Linux.
class PrismVoice : public VoiceEngine {
public:
    // The backend is one that was initialized.
    explicit PrismVoice(PrismBackendPtr backend);

    std::vector<std::string> Names() override;
    void Use(const VoiceSettings& settings) override;
    bool Speak(const std::string& text, bool interrupt) override;
    void Stop() override;

private:
    PrismBackendPtr m_backend;
    // As it was before anything was set: what zero, and a blank name, stand for.
    std::optional<size_t> m_voice;
    float m_rate = 0.5f;
    float m_pitch = 0.5f;
    float m_volume = 1.0f;
    bool m_changedVoice = false;
};
