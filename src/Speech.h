#pragma once
#include <string>
#include <string_view>
#include <vector>

class Speech {
private:
    static bool s_initialized;
    static bool s_enabled;

public:
    static bool Initialize();
    static void Cleanup();
    static bool IsInitialized() { return s_initialized; }

    static void SetEnabled(bool enabled) { s_enabled = enabled; }
    static bool IsEnabled() { return s_enabled; }

    // Both return at once; the text is spoken after what is already waiting, or instead of it with interrupt.
    static void Speak(std::string_view text, bool interrupt = false);
    static void Stop();

    // False while the speech goes to a voice of its own, which has nothing else to say that Stop could cut off.
    static bool UsesScreenReader();

#ifndef __ANDROID__
    struct Reader {
        const char* id;    // as it is written in the config file
        const char* name;  // as it is shown
    };

    static constexpr const char* AUTOMATIC = "automatic";

    // What "speak_through" can be on this system, "automatic" first.
    static const std::vector<Reader>& Readers();

    // These can change at any time. A reader that isn't running is waited for: nothing else speaks for it.
    // False, and nothing changes, for a name that is not in Readers.
    static bool SetReader(std::string_view id);
    static std::string GetReader();

    // Straight to NVDA, with its symbol level left out of it, instead of through Prism.
    static void SetDirectNvda(bool direct);
    static bool IsDirectNvda();
#endif
};
