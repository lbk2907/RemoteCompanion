#pragma once
#include <algorithm>
#include <string>

// How the computer's own voice speaks. Zero is the voice's own speed and pitch, and 100 its own volume.
struct VoiceSettings {
    static constexpr int LOWEST = -10;   // of speed and pitch
    static constexpr int HIGHEST = 10;
    static constexpr int LOUDEST = 100;

    std::string name;  // blank: the one the system uses
    int speed = 0;
    int pitch = 0;
    int volume = LOUDEST;

    void KeepInRange() {
        speed = std::clamp(speed, LOWEST, HIGHEST);
        pitch = std::clamp(pitch, LOWEST, HIGHEST);
        volume = std::clamp(volume, 0, LOUDEST);
    }
};
