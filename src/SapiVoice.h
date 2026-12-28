#pragma once
#ifdef _WIN32

#include "VoiceEngine.h"
#include "WavePlayer.h"
#include <memory>

// SAPI 5, heard as it speaks: each piece of the sound is played as soon as SAPI has made it, instead of the whole
// text being made first, and the silence the voices put around every text is left out.
class SapiVoice : public VoiceEngine {
public:
    SapiVoice();
    ~SapiVoice() override;

    // Whether there is a SAPI 5 with a voice in it.
    bool IsAvailable() const;

    std::vector<std::string> Names() override;
    void Use(const VoiceSettings& settings) override;
    bool Speak(const std::string& text, bool interrupt) override;
    void Stop() override;

private:
    struct Sapi;
    class Output;

    bool Load(const std::string& name);

    WavePlayer m_player;  // the last to go, as the rest writes into it
    std::unique_ptr<Sapi> m_sapi;
    VoiceSettings m_settings;
    bool m_loaded = false;
    bool m_warming = false;  // a text nobody is to hear is being spoken, to have the voice loaded
};

#endif
