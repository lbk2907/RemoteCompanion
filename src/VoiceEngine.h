#pragma once
#include "VoiceSettings.h"
#include <string>
#include <vector>

// A speech system with voices of its own, which speaks when no screen reader does. It is used on one thread.
class VoiceEngine {
public:
    virtual ~VoiceEngine() = default;

    virtual std::vector<std::string> Names() = 0;

    // Gets the voice ready, so that the first text is not the one that waits for it. A name that is not in Names
    // gives the system's voice.
    virtual void Use(const VoiceSettings& settings) = 0;

    // False when the text was not taken. Both return before anything is heard.
    virtual bool Speak(const std::string& text, bool interrupt) = 0;
    virtual void Stop() = 0;
};
